"""Integration tests for the native benchmark runner and fixtures."""

import csv
import hashlib
import json
import os
from collections import Counter
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

from scripts.run_ns3ub import MAX_URMA_TRANSFER_BYTES, ROOT, find_binary, read_traffic

SMOKE = ROOT / "benchmark/ns3ub/smoke"
RUNNER = ROOT / "scripts/run_ns3ub.py"
PREPARE = ROOT / "scripts/prepare_ns3ub_case.py"
CASES = ROOT / "benchmark/ns3ub/cases"
LINGQU = CASES / "集合通信"
SHARED_800G = CASES / "topoexample/lingqu_512_800g"
SHARED_400G = CASES / "topoexample/lingqu_512_400g"
CROSS_LEAF_TRAFFIC = (
    "taskId,sourceNode,destNode,dataSize(Byte),opType,priority,delay,phaseId,dependOnPhases\n"
    "0,0,511,64,URMA_WRITE,7,10ns,0,\n"
)


class TestTrafficInput(unittest.TestCase):
    def test_large_urma_transfer_preserves_byte_count(self):
        size = 4 * 1024**3 + 4096
        payload = CROSS_LEAF_TRAFFIC.replace(",64,URMA_WRITE,", f",{size},URMA_WRITE,").encode()
        self.assertEqual(read_traffic(payload)[0].data_size, size)
        too_large = payload.replace(str(size).encode(), str(MAX_URMA_TRANSFER_BYTES + 1).encode())
        with self.assertRaisesRegex(ValueError, "24-bit TP packet sequence"):
            read_traffic(too_large)
        with self.assertRaisesRegex(ValueError, "MEM task size"):
            read_traffic(payload.replace(b"URMA_WRITE", b"MEM_LOAD"))

    def test_lingqu_p2p_uses_one_flow_per_random_pair(self):
        for name, mib in (("01_64mb", 64), ("02_20mb", 20), ("03_1mb", 1)):
            with self.subTest(case=name):
                tasks = read_traffic((LINGQU / "p2p" / name / "traffic.csv").read_bytes())
                endpoints = Counter(node for task in tasks.values()
                                    for node in (task.source, task.destination))
                self.assertEqual(endpoints, Counter(range(512)))
                self.assertEqual({task.data_size for task in tasks.values()}, {mib * 1024**2})
                self.assertTrue(all(task.source < 256 <= task.destination for task in tasks.values()))

    def test_lingqu_all2all_divides_total_across_remote_ranks(self):
        for name, mib in (("04_16mb_total", 16), ("05_8mb_total", 8), ("06_2mb_total", 2)):
            with self.subTest(case=name):
                tasks = read_traffic((LINGQU / "all2all" / name / "traffic.csv").read_bytes())
                self.assertTrue(all(t.source % 32 == t.destination % 32 and t.source != t.destination
                                    for t in tasks.values()))
                self.assertEqual(len({(t.source, t.destination) for t in tasks.values()}), 512 * 15)
                source_counts = Counter(task.source for task in tasks.values())
                self.assertEqual(source_counts, dict.fromkeys(range(512), 15))
                self.assertEqual({task.data_size for task in tasks.values()}, {mib * 1024**2 // 15})

    def test_lingqu_mixed_kv_reads_split_each_client_budget(self):
        for path in sorted((LINGQU / "mixed").glob("[0-9][0-9]_*/traffic.csv")):
            case_id = int(path.parent.name.split("_", 1)[0])
            size = (512 * 1024, 128 * 1024, 2 * 1024)[(case_id - 25) % 3]
            with self.subTest(case=case_id):
                tasks = read_traffic(path.read_bytes())
                reads = [task for task in tasks.values() if task.operation == "MEM_LOAD"]
                self.assertEqual(Counter(task.source for task in reads), dict.fromkeys(range(256), 8))
                self.assertEqual(len({(task.source, task.destination) for task in reads}), len(reads))
                self.assertEqual({task.data_size for task in reads}, {size})
                self.assertTrue(all(256 <= task.destination < 512 for task in reads))
                self.assertEqual({task.task_id for task in reads}, set(range(256 * 8)))

    def test_lingqu_token_routing_aggregates_by_directed_pair(self):
        traffic = LINGQU / "all2allv/token_routing/22_bs64_ep128/traffic.csv"
        tasks = read_traffic(traffic.read_bytes())
        self.assertEqual(sum(task.data_size for task in tasks.values()), 65031 * 7 * 1024)
        self.assertTrue(all(task.data_size % (7 * 1024) == 0 for task in tasks.values()))
        self.assertEqual(len({(task.source, task.destination) for task in tasks.values()}), len(tasks))
        self.assertTrue(all(0 <= task.source < 128 and 0 <= task.destination < 128
                            and task.source != task.destination for task in tasks.values()))

    def test_lingqu_catalog(self):
        public = (LINGQU / "public.txt").read_text().splitlines()
        self.assertEqual(public, "01 03 04 06 07 09 11 13 16 19 20 24 26 29 30".split())
        rows = [line.split("|") for line in (LINGQU / "README.md").read_text().splitlines()
                if line.startswith("| [")]
        self.assertEqual(len(rows), 30)
        for number, row in enumerate(rows, 1):
            label = f"{number:02}"
            self.assertTrue(row[1].strip().startswith(f"[{label}]("))
            self.assertEqual(row[2].strip(), "公开" if label in public else "扩展")
            path = LINGQU / row[1].split("(")[1].split(")")[0]
            self.assertTrue(path.is_file())
            tx, rx = Counter(), Counter()
            with path.with_name("traffic.csv").open() as stream:
                for count, task in enumerate(csv.DictReader(stream), 1):
                    src, dst = task["sourceNode"], task["destNode"]
                    if task["opType"] == "MEM_LOAD":
                        src, dst = dst, src
                    tx[src] += int(task["dataSize(Byte)"])
                    rx[dst] += int(task["dataSize(Byte)"])
            self.assertEqual(row[6].strip(), f"{sum(tx.values()) / 1024**3:.3f}")
            self.assertEqual(row[7].strip(), f"{count:,}")
            peak = max(max(tx.values()), max(rx.values()))
            self.assertEqual(row[8].strip(), f"{peak / 1_600_000 + 1.388:.3f}")


class TestNs3UbBenchmarks(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            cls.binary = find_binary()
        except ValueError as error:
            raise unittest.SkipTest(str(error)) from error

    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.tmp = Path(temporary.name)

    def fixture(self, name, target):
        return shutil.copytree(SMOKE / name, self.tmp / target, ignore=shutil.ignore_patterns("runs"))

    def simulate(self, case, *, named=False, exit_code=0):
        env = dict(os.environ, UBSIM_NS3_BINARY=str(self.binary))
        args = ["--benchmark", str(case)] if named else [str(case)]
        result = subprocess.run(
            [sys.executable, RUNNER, *args, "--timeout", "30"],
            env=env, check=False, capture_output=True, text=True, timeout=40,
        )
        self.assertEqual(result.returncode, exit_code, result.stdout + result.stderr)
        if not result.stdout:
            return None, {}, {}
        run = Path(result.stdout.split("NS-3-UB run: ", 1)[1].strip())
        summary = json.loads((run / "summary.json").read_text())
        with (run / "flow_results.csv").open(newline="") as stream:
            flows = {int(row["task_id"]): row for row in csv.DictReader(stream)}
        return run, summary, flows

    def test_p2p_rerun_uses_csv_and_preserves_trace(self):
        case = self.fixture("p2p", "case with 'quotes'")
        attrs = case / "network_attribute.txt"
        attrs.write_text(attrs.read_text().replace('UB_PARSE_TRACE_ENABLE "false"', 'UB_PARSE_TRACE_ENABLE "true"'))
        original = (case / "traffic.csv").read_bytes()
        first, summary, flow = self.simulate(case, named=True)
        self.assertEqual(summary["simulation_status"], "success")
        self.assertEqual(summary["traffic_sha256"], hashlib.sha256(original).hexdigest())
        self.assertEqual(summary["makespan_ns"], float(flow[0]["completion_time"]))
        self.assertEqual(original, (case / "traffic.csv").read_bytes())
        self.assertTrue((first / "trace/output/task_statistics.csv").is_file())
        self.assertTrue((first / "trace/output/throughput.csv").is_file())
        self.assertTrue((first / "trace/runlog").is_dir())
        (case / "traffic.csv").write_bytes(original.replace(b"10ns", b"40ns"))
        for name in ("traffic.csv", "node.csv", "topology.csv"):
            path = case / name
            path.write_bytes(path.read_bytes().replace(b"\n", b"\r\n"))
        second, changed, changed_flow = self.simulate(case)
        self.assertNotEqual(first, second)
        self.assertEqual((first / "trace/traffic.csv").read_bytes(), original)
        self.assertAlmostEqual(changed["makespan_ns"] - summary["makespan_ns"], 30)
        self.assertEqual(flow[0]["flow_completion_time"], changed_flow[0]["flow_completion_time"])

    def test_concurrent_memory_and_phase_dependencies(self):
        case = self.fixture("mixed", "mixed")
        _, summary, flows = self.simulate(case)
        self.assertEqual(summary["completed_flows"], 4)
        self.assertEqual(summary["critical_flow_id"], 3)
        self.assertEqual(flows[0]["start_time"], flows[1]["start_time"])
        self.assertAlmostEqual(float(flows[2]["start_time"]), float(flows[1]["completion_time"]) + 11)
        self.assertAlmostEqual(float(flows[3]["start_time"]), float(flows[2]["completion_time"]) + 13)
        self.assertLess(float(flows[3]["flow_completion_time"]), summary["makespan_ns"])

    def test_legacy_address_column_preserves_source(self):
        case = self.fixture("p2p", "legacy")
        path = case / "traffic.csv"
        native = path.read_bytes()
        original = native.replace(b",opType,", b",PhysicalAddress,opType,").replace(
            b",URMA_WRITE,", b",0x80000000,URMA_WRITE,"
        )
        path.write_bytes(original)
        run, summary, _ = self.simulate(case)
        self.assertEqual(summary["traffic_sha256"], hashlib.sha256(original).hexdigest())
        self.assertEqual((run / "original_traffic.csv").read_bytes(), original)
        self.assertEqual((run / "trace/traffic.csv").read_bytes(), native)
        self.assertEqual(path.read_bytes(), original)


    def test_full_fabric_and_separate_hop_delays(self):
        traffic = self.tmp / "traffic.csv"
        traffic.write_text(CROSS_LEAF_TRAFFIC)
        for rate, switches, ports in ((400, 6, 256), (800, 12, 128)):
            with self.subTest(rate=rate):
                case = self.tmp / str(rate)
                subprocess.run(
                    [sys.executable, PREPARE, case, "--port-rate", str(rate), "--traffic", traffic],
                    check=True, capture_output=True, timeout=20,
                )
                nodes = (case / "node.csv").read_text()
                self.assertIn(f"512..{511 + switches},SWITCH,{ports},,150ns", nodes)
                self.assertEqual(len((case / "topology.csv").read_text().splitlines()), 1025)
                self.assertEqual((case / "traffic.csv").read_bytes(), traffic.read_bytes())
                _, summary, _ = self.simulate(case)
                self.assertEqual(summary["completed_flows"], 1)

                if rate == 800:
                    nodetable = case / "node.csv"
                    nodetable.write_text(nodes.replace(",150ns", ",0ns"))
                    _, no_forward_delay, _ = self.simulate(case)
                    self.assertAlmostEqual(summary["makespan_ns"] - no_forward_delay["makespan_ns"], 6 * 150)

                    topology = case / "topology.csv"
                    topology.write_text(topology.read_text().replace(",30ns", ",40ns"))
                    _, longer_links, _ = self.simulate(case)
                    self.assertAlmostEqual(longer_links["makespan_ns"] - no_forward_delay["makespan_ns"], 8 * 10)

    def test_catalog_links_and_shared_case_import(self):
        entries = sorted(LINGQU.glob("**/[0-9][0-9]_*/traffic.csv"))
        self.assertEqual(sorted(int(path.parent.name.split("_")[0]) for path in entries), list(range(1, 31)))
        allowed_topologies = {SHARED_800G.resolve(), SHARED_400G.resolve()}
        for traffic in entries:
            selected = (traffic.parent / "topology.csv").resolve().parent
            self.assertIn(selected, allowed_topologies)
            payload = traffic.read_bytes()
            self.assertGreater(payload.count(b"\n"), 1)
            digest = (traffic.parent / "traffic.sha256").read_text().split()[0]
            self.assertEqual(hashlib.sha256(payload).hexdigest(), digest)
            for name in ("node.csv", "routing_table.csv"):
                self.assertTrue((traffic.parent / name).samefile(selected / name))
            self.assertTrue((traffic.parent / "network_attribute.txt").is_file())

        case = self.tmp / "共享案例"
        source = self.tmp / "engineering.csv"
        payload = (CROSS_LEAF_TRAFFIC + "1,511,0,512,MEM_LOAD,2,3ns,1,0\n").replace("\n", "\r\n").encode()
        source.write_bytes(payload)
        for topology in (SHARED_800G, SHARED_400G):
            attrs = (topology / "network_attribute.txt").read_bytes()
            with self.subTest(topology=topology.name):
                subprocess.run(
                    [sys.executable, PREPARE, case, "--topology", topology, "--traffic", source],
                    check=True, capture_output=True, text=True, timeout=20,
                )
                self.assertTrue((case / "node.csv").samefile(topology / "node.csv"))
                self.assertEqual((case / "traffic.csv").read_bytes(), payload)
                self.assertFalse((case / "network_attribute.txt").is_symlink())
                self.assertIn(b'::QueuePriority "2"', (case / "network_attribute.txt").read_bytes())
                self.assertEqual((topology / "network_attribute.txt").read_bytes(), attrs)
                run, summary, _ = self.simulate(case)
                self.assertEqual(summary["completed_flows"], 2)
                self.assertEqual(summary["traffic_sha256"], hashlib.sha256(payload).hexdigest())
                self.assertEqual((run / "trace/topology.csv").read_bytes(), (topology / "topology.csv").read_bytes())

        source.write_bytes(payload.replace(b"64,URMA_WRITE", b"65,URMA_WRITE"))
        different = subprocess.run(
            [sys.executable, PREPARE, case, "--traffic", source],
            capture_output=True, text=True, timeout=20,
        )
        self.assertEqual(different.returncode, 2, different.stderr)
        self.assertEqual((case / "traffic.csv").read_bytes(), payload)

    def test_competition_endpoint_delays_and_dependencies(self):
        case = self.fixture("mixed", "endpoint timing")
        (case / "traffic.csv").write_text(
            CROSS_LEAF_TRAFFIC.splitlines()[0] + "\n"
            "0,0,3,64,URMA_WRITE,7,10ns,0,\n"
            "1,3,0,512,MEM_STORE,1,11ns,1,0\n"
            "2,0,3,512,MEM_LOAD,1,13ns,2,1\n"
        )
        path = case / "network_attribute.txt"
        defaults = path.read_text()
        timing = {
            "ns3::UbController::InitiatorProtocolDispatchDelay": 628,
            "ns3::UbTransaction::TargetExecutionDelay": 480,
            "ns3::UbController::InitiatorProtocolCompletionVisibilityDelay": 280,
        }

        def run_with(enabled):
            # Separate the transaction response from the simultaneous transport ACK.
            # At zero target delay they serialize on the same link.
            settings = []
            for attribute, delay in timing.items():
                offset = 10 if "TargetExecutionDelay" in attribute else 0
                value = offset + (delay if attribute in enabled else 0)
                settings.append(f'default {attribute} "+{value}ns"\n')
            path.write_text(defaults + "".join(settings))
            return self.simulate(case)[2]

        base = run_with(set())
        self.assertEqual(float(base[0]["start_time"]), 10)
        for attribute, delay in timing.items():
            flows = run_with({attribute})
            for task_id in flows:
                observed = float(flows[task_id]["flow_completion_time"]) - float(base[task_id]["flow_completion_time"])
                expected = delay
                self.assertAlmostEqual(observed, expected, msg=f"{attribute}, task {task_id}")
            self.assertAlmostEqual(float(flows[1]["start_time"]), float(flows[0]["completion_time"]) + 11)
            self.assertAlmostEqual(float(flows[2]["start_time"]), float(flows[1]["completion_time"]) + 13)

    def test_switch_allocation_delay_and_shared_fabric(self):
        case = self.fixture("mixed", "switch timing")
        (case / "traffic.csv").write_text(
            CROSS_LEAF_TRAFFIC.splitlines()[0] + "\n"
            "0,0,3,64,URMA_WRITE,7,10ns,0,\n"
            "1,1,2,64,URMA_WRITE,2,10ns,0,\n"
        )
        path = case / "network_attribute.txt"
        defaults = path.read_text()
        base_run, baseline, _ = self.simulate(case)
        path.write_text(defaults.replace('AllocationTime "+0ns"', 'AllocationTime "+6670ps"'))
        allocated_run, allocated, _ = self.simulate(case)
        self.assertGreater(allocated["makespan_ns"], baseline["makespan_ns"])

        def outgoing(run, port):
            with (run / f"trace/runlog/PortTrace_node_4_port_{port}.csv").open() as stream:
                tx = next(row for row in csv.DictReader(stream) if row["event"] == "Port Tx")
            return int(tx["time_ps"]) / 1000, int(tx["packet_size_bytes"])

        self.assertAlmostEqual(outgoing(allocated_run, 3)[0] - outgoing(base_run, 3)[0], 6.67)
        path.write_text(defaults + 'default ns3::UbSwitch::SwitchFabricRate "8Gbps"\n')
        run, _, _ = self.simulate(case)
        first, second = sorted(outgoing(run, port) for port in (2, 3))
        # At 8 Gbps, forwarding one byte takes one nanosecond. Both ingress
        # packets are simultaneous and use different egress ports.
        self.assertAlmostEqual(second[0] - first[0], second[1])

    def test_backlogged_switch_port_allocation_spacing(self):
        case = self.fixture("mixed", "backlogged port")
        traffic = CROSS_LEAF_TRAFFIC.splitlines()[0] + "\n" + "".join(
            f"{task},0,3,64,URMA_WRITE,7,10ns,0,\n" for task in range(8)
        )
        (case / "traffic.csv").write_text(traffic)
        attrs = case / "network_attribute.txt"
        attrs.write_text(attrs.read_text().replace('AllocationTime "+0ns"', 'AllocationTime "+6670ps"'))
        run, summary, _ = self.simulate(case)
        self.assertEqual(summary["completed_flows"], 8)
        with (run / "trace/runlog/PortTrace_node_4_port_3.csv").open() as stream:
            times = [int(row["time_ps"]) / 1000 for row in csv.DictReader(stream) if row["event"] == "Port Tx"]
        # v2.1 sends eight requests followed by eight acknowledgement packets.
        self.assertEqual(len(times), 16)
        times = times[:8]
        for first, second in zip(times, times[1:]):
            self.assertAlmostEqual(second - first, 6.67, places=2)

    def test_required_files_fault_and_input_hash(self):
        case = self.fixture("p2p", "validate")
        traffic = case / "traffic.csv"
        original = traffic.read_bytes()
        traffic.unlink()
        self.simulate(case, exit_code=2)
        traffic.write_bytes(original)

        attributes = case / "network_attribute.txt"
        disabled = attributes.read_text()
        attributes.write_text(disabled.replace('UB_FAULT_ENABLE "false"', 'UB_FAULT_ENABLE "true"'))
        self.simulate(case, exit_code=2)
        attributes.write_text(disabled)

        expected = hashlib.sha256(original).hexdigest()
        (case / "traffic.sha256").write_text(f"{expected}  traffic.csv\n")
        traffic.write_bytes(original.replace(b"4096", b"4097"))
        self.simulate(case, exit_code=2)
        self.assertFalse((case / "runs").exists())

    def test_trace_parse_failure_is_reported(self):
        case = self.fixture("p2p", "broken parser")
        attributes = case / "network_attribute.txt"
        attributes.write_text(attributes.read_text().replace(
            'UB_PARSE_TRACE_ENABLE "false"', 'UB_PARSE_TRACE_ENABLE "true"',
        ).replace('UB_TRACE_ENABLE "true"', 'UB_TRACE_ENABLE "false"'))
        run, summary, flows = self.simulate(case, exit_code=1)
        self.assertEqual(summary["simulation_status"], "failed")
        self.assertEqual(summary["completed_flows"], 1)
        self.assertEqual(summary["makespan_ns"], float(flows[0]["completion_time"]))
        self.assertIn("Trace parser failed", (run / "stderr.log").read_text())


if __name__ == "__main__":
    unittest.main()
