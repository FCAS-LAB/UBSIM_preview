"""Integration tests for the native benchmark runner and fixtures."""

import csv
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

from scripts.run_ns3ub import ROOT, find_binary

SMOKE = ROOT / "benchmark/ns3ub/smoke"
RUNNER = ROOT / "scripts/run_ns3ub.py"
PREPARE = ROOT / "scripts/prepare_ns3ub_case.py"
CROSS_LEAF_TRAFFIC = (
    "taskId,sourceNode,destNode,dataSize(Byte),opType,priority,delay,phaseId,dependOnPhases\n"
    "0,0,511,64,URMA_WRITE,7,10ns,0,\n"
)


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
        attributes = case / "network_attribute.txt"
        attributes.write_text(attributes.read_text().replace(
            'MemDev "false"', 'MemDev "true"',
        ).replace('UpperDev "false"', 'UpperDev "true"'))
        run, summary, flows = self.simulate(case)
        self.assertEqual(summary["completed_flows"], 4)
        self.assertEqual(summary["critical_flow_id"], 3)
        self.assertEqual(flows[0]["start_time"], flows[1]["start_time"])
        self.assertAlmostEqual(float(flows[2]["start_time"]), float(flows[1]["completion_time"]) + 11)
        self.assertAlmostEqual(float(flows[3]["start_time"]), float(flows[2]["completion_time"]) + 13)
        self.assertLess(float(flows[3]["flow_completion_time"]), summary["makespan_ns"])
        self.assertNotIn("Initializing UbsimMemDev", (run / "stderr.log").read_text())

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
                self.assertIn(f"512..{511 + switches},SWITCH,{ports},150ns", nodes)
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
            "scratch/ns-3-ub-tools/trace_analysis/parse_trace.py", "missing-parser.py",
        ))
        run, summary, flows = self.simulate(case, exit_code=1)
        self.assertEqual(summary["simulation_status"], "failed")
        self.assertEqual(summary["completed_flows"], 1)
        self.assertEqual(summary["makespan_ns"], float(flows[0]["completion_time"]))
        self.assertIn("Trace parser failed", (run / "stderr.log").read_text())


if __name__ == "__main__":
    unittest.main()
