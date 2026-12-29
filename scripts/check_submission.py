"""Local v4 preflight. Never execute a submission unless --run is explicit."""
import argparse
import io
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zlib

from run_ns3ub import ROOT, REQUIRED_FILES, read_flow_events, read_traffic

MIB = 1024 ** 2
PROGRAM = "submission/ub-ubsim-host"
CONFIG = {"node.csv", "topology.csv", "routing_table.csv", "network_attribute.txt"}
PROTECTED = {"traffic.csv", "traffic.sha256", "transport_channel.csv", "fault.csv", "flow_events.csv"}
LOADER = "ld-linux-x86-64.so.2"
SYSTEM = {LOADER, "libc.so.6", "libm.so.6", "libstdc++.so.6", "libgcc_s.so.1",
          "libdl.so.2", "libpthread.so.0", "librt.so.1"}
SONAME = re.compile(r"[A-Za-z0-9_+.-]{1,72}\.so(?:\.[0-9]+)*")


def require(ok, message):
    if not ok:
        raise ValueError(message)


def unpack(archive, root):
    require(0 < archive.stat().st_size < 64*MIB, "Request must fit 64 MiB including multipart headers")
    decoder = zlib.decompressobj(31)
    data = decoder.decompress(archive.read_bytes(), 128*MIB + 1)
    require(len(data) <= 128*MIB and decoder.eof and not decoder.unused_data,
            "Invalid gzip or expanded tar exceeds 128 MiB")
    seen, files = set(), {}
    require(len(data) % 512 == 0 and data.endswith(bytes(1024)), "Invalid tar termination")
    with tarfile.open(fileobj=io.BytesIO(data), mode="r:") as tar:
        for member in tar:
            name = member.name
            while name.startswith("./"):
                name = name[2:]
            parts = name.split("/")
            require(len(seen) < 256 and name not in seen and name.isprintable()
                    and len(name.encode()) <= 100 and len(parts) <= 12
                    and parts[0] == "submission" and not {"", ".", ".."}.intersection(parts)
                    and "\\" not in name and not member.linkname and not member.mode & 0o7000
                    and set(member.pax_headers) <= {"mtime", "atime", "ctime"},
                    f"Unsafe, duplicate or excessive archive entry: {name!r}")
            seen.add(name)
            require(not PROTECTED.intersection(name.lower().split("/"))
                    and parts[1:3] != ["config", "runlog"], f"Reserved input: {name}")
            if member.isdir():
                require(name not in {PROGRAM, "submission/manifest.json"}
                        and not name.startswith("submission/lib/")
                        and name not in {"submission/config/" + f for f in CONFIG}, name)
                continue
            require(member.type in (tarfile.REGTYPE, tarfile.AREGTYPE) and not member.sparse
                    and name not in {"submission", "submission/config", "submission/lib"},
                    f"Expected regular file: {name}")
            if parts[1] == "lib":
                lib = parts[-1]
                require(len(parts) == 3 and SONAME.fullmatch(lib) and lib not in SYSTEM
                        and not lib.startswith((".", "ld-linux", "ld.so")), f"Invalid library: {lib}")
            else:
                require(not SONAME.fullmatch(parts[-1]), "Put shared libraries in submission/lib/")
            if name == PROGRAM:
                require(member.mode & 0o111, "Missing execute bit on ub-ubsim-host")
            # Only create ordinary files under a new temporary directory.
            path = root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            with path.open("xb") as dest:
                shutil.copyfileobj(tar.extractfile(member), dest)
            files[name] = path
        require(not any(memoryview(data)[tar.offset:]), "Unexpected data after archive")
    return files


def check_inputs(files):
    configs = {"submission/config/" + f for f in CONFIG} & files.keys()
    require(PROGRAM in files or configs, "Expected submission/ub-ubsim-host or submission/config/<config file>")
    for key in configs:
        require(files[key].stat().st_size, f"Empty file: {key}")
    attr = files.get("submission/config/network_attribute.txt")
    if attr:
        require(attr.stat().st_size <= 65536, "network_attribute.txt exceeds 64 KiB")
        seen = set()
        for i, line in enumerate(attr.read_text(encoding="utf-8-sig").splitlines(), 1):
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            match = re.fullmatch(r'(default|global)[ \t]+([^\s"#]+)[ \t]+"([^"]*)"[ \t]*(?:#.*)?', line)
            require(match, f"Invalid network_attribute.txt line {i}")
            kind, key, value = match.groups()
            require((kind, key) not in seen, f"Duplicate attribute: {key}")
            seen.add((kind, key))
            if key in {"UB_FAULT_ENABLE", "UB_TRACE_ENABLE", "UB_PARSE_TRACE_ENABLE", "UB_RECORD_PKT_TRACE"}:
                require(value == "false", f"Disable {key}")
        require(seen, "Missing network attributes")
    manifest = files.get("submission/manifest.json")
    if manifest:
        require(manifest.stat().st_size <= 65536, "Manifest too large")
        obj = json.loads(manifest.read_bytes())
        require(isinstance(obj, dict) and obj.get("schema_version") == 2
                and obj.get("abi") == "ns3-ub-case-v1" and isinstance(obj.get("files"), list),
                "Invalid manifest")
        print("[INFO] Full manifest validation is performed by the server")
    print(f"[PASS] Archive layout, {len(configs)} uploaded configuration files")
    print("[INFO] Topology, routes and official workload compatibility are not tested")


def check_binary(files):
    libs = {p.name: p for key, p in files.items() if key.startswith("submission/lib/")}
    require(len(libs) <= 32 and (not libs or PROGRAM in files), "Expected a program and at most 32 libraries")
    if PROGRAM not in files:
        print("[SKIP] Config only: server supplies the program")
        return
    require(shutil.which("readelf"), "Install GNU binutils (readelf)")
    for path in [files[PROGRAM], *libs.values()]:
        result = subprocess.run(["readelf", "-Whld", path], env={**os.environ, "LC_ALL": "C"},
                                capture_output=True, text=True, errors="replace", timeout=15)
        text = result.stdout
        require(not result.returncode and "ELF64" in text and "X86-64" in text
                and "little endian" in text and re.search(r"Type:\s+(EXEC|DYN)", text),
                f"Expected Linux x86_64 ELF: {path.name}")
        deps = set(re.findall(r"\(NEEDED\).*?\[(.*?)\]", text))
        missing = deps - SYSTEM - libs.keys()
        require(not missing, f"{path.name}: missing libraries {sorted(missing)}")
        interp = re.search(r"Requesting program interpreter: (.*?)\]", text)
        if path == files[PROGRAM]:
            if interp:
                require(interp[1] in {"/lib64/" + LOADER, "/lib/x86_64-linux-gnu/" + LOADER},
                        "Unsupported ELF interpreter")
            else:
                require(not deps and not libs, "Static program cannot include shared libraries")
        else:
            require(not interp and re.search(r"Type:\s+DYN", text), f"Invalid library: {path.name}")
            soname = re.search(r"\(SONAME\).*?\[(.*?)\]", text)
            require(not soname or soname[1] == path.name, f"Wrong SONAME: {path.name}")
        for entry in re.findall(r"\((?:RUNPATH|RPATH)\).*?\[(.*?)\]", text):
            require(set(entry.split(":")) <= {"$ORIGIN", "$ORIGIN/lib", "/submission/lib"},
                    f"Unsupported runtime search path: {entry}")
    print("[PASS] Linux x86_64 ELF, permissions and declared dependencies")


def smoke(root):
    case = root / "trace"
    case.mkdir()
    for name in REQUIRED_FILES:
        shutil.copyfile(ROOT / "benchmark/ns3ub/smoke/mixed" / name, case / name)
    traffic = (case / "traffic.csv").read_bytes()
    tasks = read_traffic(traffic)
    binary = root / PROGRAM
    binary.chmod(0o700)
    env = {"LC_ALL": "C", "TZ": "UTC", "LD_LIBRARY_PATH": str(binary.parent / "lib")}
    with tempfile.TemporaryFile() as log:
        proc = subprocess.run([binary, "--standalone", case, "--mtp-threads=4"], cwd=root,
                              env=env, stdin=subprocess.DEVNULL, stdout=log,
                              stderr=subprocess.STDOUT, timeout=60)
        log.seek(0)
        output = log.read(MIB).decode(errors="replace")
    require(proc.returncode == 0, f"Simulator exit {proc.returncode}: {output[:1200]}")
    if "MTP enabled with 4 threads" in output:
        print("[PASS] Simulator reported MTP with 4 threads")
    else:
        print("[WARN] No MTP confirmation in log; actual thread count unknown")
    require((case / "traffic.csv").read_bytes() == traffic, "Traffic changed")
    events = case / "flow_events.csv"
    require(not events.is_symlink() and events.is_file() and 0 < events.stat().st_size < 64*MIB,
            "Missing or invalid flow_events.csv")
    with events.open("rb") as stream:
        require(stream.readline(128).rstrip(b"\r\n") == b"event,task_id,time_ps", "Bad event header")
        for line in stream:
            match = re.fullmatch(rb"(?:(?:start|complete),(?:0|[1-9][0-9]*)|simulation_end,),(0|[1-9][0-9]{0,18})\r?\n?", line)
            require(len(line) <= 128 and match and int(match[1]) < 2**63, "Bad event record")
    _, complete, end, error = read_flow_events(events, tasks)
    require(not error and end is not None and len(complete) == len(tasks), error or "Incomplete events")
    print(f"[PASS] Mixed smoke: {len(complete)}/{len(tasks)} completed, valid simulation_end")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("--run", action="store_true",
                        help="Execute your own trusted binary locally without isolation on the mixed smoke case")
    args = parser.parse_args()
    try:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            files = unpack(args.archive, root)
            check_inputs(files)
            check_binary(files)
            if PROGRAM in files:
                if args.run:
                    smoke(root)
                else:
                    print("[SKIP] Use --run only with your own trusted binary to test startup and events")
    except (ValueError, OSError, tarfile.TarError, zlib.error, subprocess.SubprocessError) as exc:
        sys.exit(f"[FAIL] {exc}")
