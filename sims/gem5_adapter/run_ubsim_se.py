import m5
from m5.objects import (
    SEWorkload, Cache, System, SrcClockDomain, VoltageDomain, AddrRange,
    SystemXBar, L2XBar, UbsimAdapter, Process, Root, SimpleMemory
)
import m5.objects as m5_objects
import argparse
import sys


def get_cpu_class(*names):
    for name in names:
        cls = getattr(m5_objects, name, None)
        if cls is not None:
            return cls
    return None


# ==========================================
# 1. 定义 Cache 类
# ==========================================
class L1Cache(Cache):
    assoc = 2
    tag_latency = 2
    data_latency = 2
    response_latency = 2
    mshrs = 4
    tgts_per_mshr = 20


class L1ICache(L1Cache):
    pass


class L1DCache(L1Cache):
    pass


class L2Cache(Cache):
    assoc = 8
    tag_latency = 20
    data_latency = 20
    response_latency = 20
    mshrs = 20
    tgts_per_mshr = 12

# ==========================================
# 2. 解析命令行参数
# ==========================================
argv = sys.argv
if "--" in argv:
    idx = argv.index("--")
    script_args = argv[1:idx]      # 脚本自身的参数
    binary_params = argv[idx + 1:] # 传给二进制的参数
else:
    script_args = argv[1:]
    binary_params = []

parser = argparse.ArgumentParser(description="Run gem5 SE simulation with UBSIM Adapter")
parser.add_argument("--binary", type=str, required=True, help="Path to the compiled binary to run")
parser.add_argument("--isa", type=str, default="auto", choices=["auto", "x86", "arm", "riscv"],
                    help="ISA (Instruction Set Architecture): auto, x86, arm, riscv")
parser.add_argument("--num-cores", type=int, default=1, help="Number of CPU cores")
parser.add_argument("--cpu-freq", type=str, default="2GHz", help="CPU Clock frequency")
parser.add_argument("--l1i-size", type=str, default="32kB", help="L1 Instruction Cache size")
parser.add_argument("--l1d-size", type=str, default="32kB", help="L1 Data Cache size")
parser.add_argument("--l2-size", type=str, default="2MB", help="L2 Cache size")
parser.add_argument("--ubsim-port", type=str, default="mem-0", help="UBSIM port name (e.g., mem-0)")
parser.add_argument("--ubsim-source-id", type=lambda x: int(x, 0), default=0,
                    help="UBSIM source node id for generated messages")
parser.add_argument("--ubsim-default-target-id", type=lambda x: int(x, 0), default=1,
                    help="Default UBSIM target node id")
parser.add_argument("--ubsim-remote-route-base", type=lambda x: int(x, 0), default=0,
                    help="Base address for explicit remote routing window")
parser.add_argument("--ubsim-remote-route-size", type=lambda x: int(x, 0), default=0,
                    help="Size of explicit remote routing window; 0 disables it")
parser.add_argument("--ubsim-remote-route-target-id", type=lambda x: int(x, 0), default=1,
                    help="Target node id for explicit remote routing window")
parser.add_argument("--ubsim-remote-route-page-size", type=lambda x: int(x, 0), default=0,
                    help="Page size for address-derived multi-target routing; 0 uses the fixed target")
parser.add_argument("--ubsim-remote-route-target-count", type=lambda x: int(x, 0), default=0,
                    help="Target count for address-derived multi-target routing; 0 uses the fixed target")
parser.add_argument("--ubsim-remote-route-page-count", type=lambda x: int(x, 0), default=0,
                    help="Page count for address-derived routing; 0 derives it from route size")
parser.add_argument("--ubsim-remote-route-target-table", type=str, default="",
                    help="Comma-separated target IDs indexed by route page")
parser.add_argument("--ubsim-remote-payload-base", type=lambda x: int(x, 0), default=0,
                    help="Base address for accepting remote read payloads")
parser.add_argument("--ubsim-remote-payload-size", type=lambda x: int(x, 0), default=0,
                    help="Size of remote read payload window; 0 disables it")
parser.add_argument("--ubsim-recv-wait-base", type=lambda x: int(x, 0), default=0,
                    help="Base address for loads that should pause gem5 as explicit receive waits")
parser.add_argument("--ubsim-recv-wait-size", type=lambda x: int(x, 0), default=0,
                    help="Size of explicit receive-wait address window; 0 disables it")
parser.add_argument("--ubsim-map-vaddr", type=lambda x: int(x, 0), default=0,
                    help="Optional SE virtual address to map before simulation")
parser.add_argument("--ubsim-map-paddr", type=lambda x: int(x, 0), default=0,
                    help="Optional SE physical address backing --ubsim-map-vaddr")
parser.add_argument("--ubsim-map-size", type=lambda x: int(x, 0), default=0,
                    help="Optional byte size for --ubsim-map-vaddr mapping")
parser.add_argument("--ubsim-map-uncacheable", action="store_true",
                    help="Map the fixed UBSIM SE page as uncacheable")
parser.add_argument("--ubsim-event-map-vaddr", type=lambda x: int(x, 0), default=0,
                    help="Optional SE virtual address for a separate uncacheable UBSIM event page")
parser.add_argument("--ubsim-event-map-paddr", type=lambda x: int(x, 0), default=0,
                    help="Optional physical address for --ubsim-event-map-vaddr")
parser.add_argument("--ubsim-event-map-size", type=lambda x: int(x, 0), default=0,
                    help="Optional byte size for the separate UBSIM event page")
parser.add_argument("--ubsim-mmio-base", type=lambda x: int(x, 0), default=0x80000000,
                    help="Default UBSIM adapter MMIO base when no SE page mapping is requested")
parser.add_argument("--ubsim-mmio-size", type=lambda x: int(x, 0), default=0x100000,
                    help="Default UBSIM adapter MMIO size when no SE page mapping is requested")
parser.add_argument("--cpu-type", type=str, default="timing",
                    choices=["timing", "atomic", "o3"],
                    help="CPU type: timing, atomic, o3")
parser.add_argument("--gm-address", type=str, default="", help="GM/GW ZMQ control address")
parser.add_argument("--name", type=str, default="gem5", help="GM/GW simulator name")
parser.add_argument("--default-quantum", type=int, default=100000, help="Default GM/GW advance quantum in gem5 ticks")
parser.add_argument("--run-until-exit", action="store_true", help="Run immediately until exit instead of waiting for GM")
args = parser.parse_args(script_args)

# ==========================================
# 3. 基础系统拓扑
# ==========================================
system = System()
system.clk_domain = SrcClockDomain()
system.clk_domain.clock = args.cpu_freq
system.clk_domain.voltage_domain = VoltageDomain()

system.mem_mode = 'timing'
system.mem_ranges = [AddrRange('2GiB')]

# ==========================================
# 4. 自动识别架构并实例化对应的 CPU
# ==========================================
system.workload = SEWorkload.init_compatible(args.binary)

workload_type = type(system.workload).__name__.lower()
print(f"m5out dir: {m5.options.outdir}")
print(f"[INFO] Parsed Workload Type: {workload_type}")

if args.isa != "auto":
    isa_type = args.isa.lower()
    print(f"[INFO] Using user-specified ISA: {isa_type}")
else:
    if 'x86' in workload_type:
        isa_type = 'x86'
    elif 'arm' in workload_type or 'aarch' in workload_type:
        isa_type = 'arm'
    elif 'riscv' in workload_type:
        isa_type = 'riscv'
    else:
        isa_type = 'unknown'
    print(f"[INFO] Auto-detected ISA: {isa_type}")

cpu_type_map = {
    'timing': {
        'x86': get_cpu_class('X86TimingSimpleCPU', 'TimingSimpleCPU'),
        'arm': get_cpu_class('ArmTimingSimpleCPU', 'TimingSimpleCPU'),
        'riscv': get_cpu_class('RiscvTimingSimpleCPU', 'TimingSimpleCPU'),
    },
    'atomic': {
        'x86': get_cpu_class('X86AtomicSimpleCPU', 'AtomicSimpleCPU'),
        'arm': get_cpu_class('ArmAtomicSimpleCPU', 'AtomicSimpleCPU'),
        'riscv': get_cpu_class('RiscvAtomicSimpleCPU', 'AtomicSimpleCPU'),
    },
    'o3': {
        'x86': get_cpu_class('X86O3CPU', 'O3CPU'),
        'arm': get_cpu_class('ArmO3CPU', 'O3CPU'),
        'riscv': get_cpu_class('RiscvO3CPU', 'O3CPU'),
    },
}

CpuClass = cpu_type_map[args.cpu_type].get(isa_type)
if CpuClass is None:
    raise ValueError(f"Unsupported ISA ({isa_type}) for CPU type ({args.cpu_type}).")

if args.cpu_type == 'atomic':
    system.mem_mode = 'atomic'
else:
    system.mem_mode = 'timing'

print(f"[INFO] Using CPU class: {CpuClass.__name__}")
print(f"[INFO] Memory mode: {system.mem_mode}")

num_cores = args.num_cores
print(f"[INFO] Creating CPU system: {num_cores} cores")

system.cpu = [CpuClass() for _ in range(num_cores)]

for cpu in system.cpu:
    cpu.createInterruptController()

# ==========================================
# 5. 定义总线系统
# ==========================================
system.membus = SystemXBar()
system.l2bus = L2XBar()  # 新增 L2 总线，用于多核 L1 汇聚

# ==========================================
# 6. x86架构需要特殊连线
# ==========================================
if isa_type == 'x86':
    print("[INFO] Wiring X86 specific interrupt ports (PIO)...")
    for i, cpu in enumerate(system.cpu):
        cpu.interrupts[0].pio = system.membus.mem_side_ports
        cpu.interrupts[0].int_requestor = system.membus.cpu_side_ports
        cpu.interrupts[0].int_responder = system.membus.mem_side_ports

# ==========================================
# 7. Cache 与 总线连线
# ==========================================
for cpu in system.cpu:
    cpu.icache = L1ICache(size=args.l1i_size)
    cpu.dcache = L1DCache(size=args.l1d_size)

    # L1 连接到 CPU
    cpu.icache.cpu_side = cpu.icache_port
    cpu.dcache.cpu_side = cpu.dcache_port

    # L1 连接到 L2 总线
    cpu.icache.mem_side = system.l2bus.cpu_side_ports
    cpu.dcache.mem_side = system.l2bus.cpu_side_ports

# 实例化并连接 L2 Cache
system.l2cache = L2Cache(size=args.l2_size)
system.l2cache.cpu_side = system.l2bus.mem_side_ports
system.l2cache.mem_side = system.membus.cpu_side_ports

system.system_port = system.membus.cpu_side_ports

# ==========================================
# 8. 接入 UbsimAdapter
# ==========================================
if args.ubsim_map_size:
    ubsim_start = args.ubsim_map_paddr
    ubsim_end = args.ubsim_map_paddr + args.ubsim_map_size
    if args.ubsim_event_map_size:
        event_start = args.ubsim_event_map_paddr
        event_end = args.ubsim_event_map_paddr + args.ubsim_event_map_size
        ubsim_start = min(ubsim_start, event_start)
        ubsim_end = max(ubsim_end, event_end)
    ubsim_range = AddrRange(ubsim_start, size=ubsim_end - ubsim_start)
else:
    ubsim_range = AddrRange(args.ubsim_mmio_base, size=args.ubsim_mmio_size)

system.ubsim_mem = UbsimAdapter(
    port_name=args.ubsim_port,
    source_id=args.ubsim_source_id,
    default_target_id=args.ubsim_default_target_id,
    remote_route_base=args.ubsim_remote_route_base,
    remote_route_size=args.ubsim_remote_route_size,
    remote_route_target_id=args.ubsim_remote_route_target_id,
    remote_route_page_size=args.ubsim_remote_route_page_size,
    remote_route_target_count=args.ubsim_remote_route_target_count,
    remote_route_page_count=args.ubsim_remote_route_page_count,
    remote_route_target_table=args.ubsim_remote_route_target_table,
    remote_payload_base=args.ubsim_remote_payload_base,
    remote_payload_size=args.ubsim_remote_payload_size,
    recv_wait_base=args.ubsim_recv_wait_base,
    recv_wait_size=args.ubsim_recv_wait_size,
    range=ubsim_range,
    enable_loopback=False,
    yield_on_request=bool(args.gm_address and not args.run_until_exit),
    outdir=m5.options.outdir
)
system.membus.mem_side_ports = system.ubsim_mem.cpu_side

local_ranges = []
if args.ubsim_map_size:
    mem_start = 0
    mem_end = 2 * 1024 * 1024 * 1024
    if mem_start < ubsim_start:
        local_ranges.append(AddrRange(mem_start, size=ubsim_start - mem_start))
    if ubsim_end < mem_end:
        local_ranges.append(AddrRange(ubsim_end, size=mem_end - ubsim_end))
else:
    local_ranges.append(system.mem_ranges[0])

system.local_mem = [SimpleMemory(range=r) for r in local_ranges]
for mem in system.local_mem:
    mem.port = system.membus.mem_side_ports

# ==========================================
# 9. 进程配置
# ==========================================
# 全局只创建一个 Process。
process = Process()
process.executable = args.binary
process.cmd = [args.binary] + binary_params


# 遍历所有物理核心
for cpu in system.cpu:
    # 将全局唯一的共享进程赋给每一个物理核心
    cpu.workload = process
    cpu.createThreads()


# ==========================================
# 10. 启动仿真
# ==========================================
root = Root(full_system=False, system=system)
m5.instantiate()

if args.ubsim_map_size:
    print(
        f"[INFO] Mapping UBSIM SE page: vaddr=0x{args.ubsim_map_vaddr:x} "
        f"paddr=0x{args.ubsim_map_paddr:x} size=0x{args.ubsim_map_size:x}"
    )
    process.map(args.ubsim_map_vaddr, args.ubsim_map_paddr, args.ubsim_map_size, not args.ubsim_map_uncacheable)
    if args.ubsim_event_map_size:
        print(
            f"[INFO] Mapping UBSIM event page: vaddr=0x{args.ubsim_event_map_vaddr:x} "
            f"paddr=0x{args.ubsim_event_map_paddr:x} size=0x{args.ubsim_event_map_size:x}"
        )
        process.map(args.ubsim_event_map_vaddr, args.ubsim_event_map_paddr, args.ubsim_event_map_size, False)

print("-" * 50)
print(f"ISA             : {isa_type}")
print(f"CPU Class       : {CpuClass.__name__}")
print(f"Num Cores       : {num_cores}")
print(f"CPU Frequency   : {args.cpu_freq}")
print(f"L1 I-Cache      : {args.l1i_size}")
print(f"L1 D-Cache      : {args.l1d_size}")
print(f"L2 Cache        : {args.l2_size}")
print(f"Binary Path     : {args.binary}")
print(f"Binary Args     : {' '.join(binary_params) if binary_params else 'None'}")
print("-" * 50)

if args.gm_address and not args.run_until_exit:
    from gm_zmq_control import Gem5ZmqControlRunner

    print(f"[INFO] GM/GW control enabled: name={args.name}, gm={args.gm_address}")
    runner = Gem5ZmqControlRunner(
        gm_address=args.gm_address,
        simulator_name=args.name,
        default_quantum=args.default_quantum,
        recv_wait_releaser=system.ubsim_mem,
    )
    runner.run()
else:
    exit_event = m5.simulate()
    print(f"Exiting @ tick {m5.curTick()} because {exit_event.getCause()}")
