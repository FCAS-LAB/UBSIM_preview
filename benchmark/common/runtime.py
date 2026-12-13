"""Runtime paths and wrappers shared by benchmark configuration generators."""

from __future__ import annotations

import os
from pathlib import Path


class Runtime:
    MAILBOX_VADDR = 0x70000000
    MAILBOX_PADDR = 0x80000000
    MAILBOX_PAGE_SIZE = 0x1000
    MAILBOX_SIZE = 2 * MAILBOX_PAGE_SIZE
    RECV_WAIT_PADDR = MAILBOX_PADDR + MAILBOX_SIZE
    TOTAL_MAP_SIZE = MAILBOX_SIZE + 0x1000

    def __init__(self, work: Path, config_dir: Path):
        self.WORK = work
        self.UBSIM = Path(os.environ.get("UBSIM_BASELINE", str(Path(__file__).resolve().parents[2])))
        self.RUNTIME = Path(os.environ.get("UBSIM_RUNTIME", str(self.UBSIM)))
        # An explicit baseline retains the original external-template override.
        external = self.UBSIM / "example/gem5-ns3ub-ramulator"
        defaults = Path(__file__).resolve().parent / "templates"

        def template(relative: str) -> Path:
            if "UBSIM_BASELINE" in os.environ:
                return external / relative
            local = config_dir / relative
            return local if local.is_file() else defaults / relative

        self.BASE_CONFIG = template("ubsim_config_tq.json")
        self.RAMULATOR_CONFIG = template("ramulator_config.yaml")
        self.NETWORK_ATTRIBUTES = template("ns3ub_config/network_attribute.txt")

    def runtime_env(self) -> dict[str, str]:
        env = os.environ.copy()
        ns3_override = os.environ.get("UBSIM_NS3_BINARY")
        override_lib = Path(ns3_override).resolve().parent.parent / "lib" if ns3_override else None
        compat = self.UBSIM / "sims/ns-3-ub/tools/mlp_sync_sweep/runtime"
        paths = [
            override_lib,
            compat / "old_abi_devs/usr/lib/x86_64-linux-gnu",
            compat / "fmt7_runtime/usr/lib/x86_64-linux-gnu",
            compat / "ubsim_compat_libs/usr/lib/x86_64-linux-gnu",
            compat / "py39_runtime/usr/lib",
            compat / "py39_runtime/usr/lib/x86_64-linux-gnu",
            compat / "compat_devs/usr/lib/x86_64-linux-gnu",
            self.UBSIM / "sims/ns-3-ub/build-h64/lib",
            self.UBSIM / "sims/ns-3-ub/build/lib",
            self.UBSIM / "local_lib",
        ]
        old = env.get("LD_LIBRARY_PATH")
        env["LD_LIBRARY_PATH"] = ":".join(str(path) for path in paths if path and path.exists())
        if old:
            env["LD_LIBRARY_PATH"] += ":" + old
        return env

    def ns3_wrapper_path(self) -> Path:
        override = os.environ.get("UBSIM_NS3_BINARY")
        if override:
            binary = Path(override)
            if not binary.is_file():
                raise RuntimeError(f"UBSIM_NS3_BINARY does not exist: {binary}")
        else:
            binary = next(
                (
                    candidate
                    for candidate in [
                        self.UBSIM / "sims/ns-3-ub/build-h64/scratch/ns3.44-ub-ubsim-host-default",
                        self.UBSIM / "sims/ns-3-ub/build/scratch/ns3.44-ub-ubsim-host-default",
                    ]
                    if candidate.exists()
                ),
                None,
            )
        if binary is None:
            raise RuntimeError("could not locate ns3 UBSIM binary")
        library_dir = binary.parent.parent / "lib"
        wrapper = self.WORK / "runtime/ns3_h2_wrapper.sh"
        wrapper.parent.mkdir(parents=True, exist_ok=True)
        wrapper.write_text(
            "#!/usr/bin/env bash\nset -e\n"
            f"export LD_LIBRARY_PATH=\"{library_dir}:${{LD_LIBRARY_PATH:-}}\"\n"
            f"exec {binary} \"$@\"\n"
        )
        wrapper.chmod(0o755)
        return wrapper

