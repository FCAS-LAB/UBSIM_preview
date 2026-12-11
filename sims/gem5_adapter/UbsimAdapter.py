from m5.params import Param, ResponsePort
from m5.SimObject import PyBindMethod
from m5.objects.AbstractMemory import AbstractMemory  # 引入基类


# 继承 AbstractMemory
class UbsimAdapter(AbstractMemory):
    type = 'UbsimAdapter'
    cxx_header = "ubsim/ubsim_adapter.hh"
    cxx_class = 'gem5::memory::UbsimAdapter'
    cxx_exports = [
        PyBindMethod("releaseRecvWait"),
    ]

    # 声明端口，名称必须与 C++ 构造函数里的 ".cpu_side" 匹配
    cpu_side = ResponsePort("CPU side port, receives requests from the bus")

    port_name = Param.String("mem-0", "UBSIM port name")

    source_id = Param.UInt64(0, "UBSIM source node id for generated memory messages")

    default_target_id = Param.UInt64(1, "Default UBSIM target node id")

    remote_route_base = Param.UInt64(0, "Base address for the explicit remote routing window")

    remote_route_size = Param.UInt64(0, "Size of the explicit remote routing window; 0 disables it")

    remote_route_target_id = Param.UInt64(1, "Target node id used for the explicit remote routing window")

    remote_route_page_size = Param.UInt64(
        0,
        "Page size for address-derived multi-target routing; 0 keeps the legacy fixed target",
    )

    remote_route_target_count = Param.UInt64(
        0,
        "Number of address-derived route targets; 0 keeps the legacy fixed target",
    )

    remote_route_page_count = Param.UInt64(
        0,
        "Number of pages in the address-derived route window; 0 derives it from the window",
    )

    remote_route_target_table = Param.String(
        "",
        "Comma-separated target IDs indexed by route page",
    )

    remote_payload_base = Param.UInt64(0, "Base address for accepting remote read payloads")

    remote_payload_size = Param.UInt64(0, "Size of remote read payload window; 0 disables it")

    recv_wait_base = Param.UInt64(0, "Base address for loads that model an explicit blocking receive")

    recv_wait_size = Param.UInt64(0, "Size of explicit receive-wait window; 0 disables it")

    # 是否开启回环，默认关闭，即默认走真实 ZMQ 发送
    enable_loopback = Param.Bool(False, "Enable internal mock loopback for testing without ZMQ")

    # GM/GW 模式下，向 UBSIM 发出请求后主动让出控制权给 GM。
    yield_on_request = Param.Bool(False, "Exit current gem5 quantum after issuing a UBSIM request")

    # gem5 输出目录，用于日志和统计信息
    outdir = Param.String("", "gem5 output directory for logs and stats")
