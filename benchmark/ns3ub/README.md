# 独立 NS-3-UB Benchmark

## 环境要求

### 基础软件

Linux 或 macOS，Python 3.10 及以上。从源码构建还需 Git、Bash、CMake 3.16 及以上、支持 C++20 的编译器、Make 或 Ninja、`pkg-config`，以及 `libzmq`、`fmt` 和 `spdlog` 开发库。

### 硬件

单台 CPU 主机即可运行。16 GiB 内存的 macOS arm64 主机已实测跑通 512 节点的 06、18、30 号案例，关闭详细 trace 时，三者的进程树 RSS 峰值最高约 3.40 GiB。运行输出保存在 `runs/`，开启详细 trace 会增加磁盘占用。

## 构建与运行

在仓库根目录执行。

```bash
git submodule update --init --recursive sims/ns-3-ub
JOBS=8 bash sims/ns3ub_adapter/build.sh --host-only
python3 scripts/run_ns3ub.py benchmark/ns3ub/smoke/p2p
python3 scripts/run_ns3ub.py --benchmark benchmark/ns3ub/smoke/mixed
```

Runner 在 `sims/ns-3-ub/build*/scratch/` 查找 `ub-ubsim-host`，也接受 `UBSIM_NS3_BINARY` 指定本仓库适配器构建的可执行文件。它使用构建目录下的 `lib/` 设置 `LD_LIBRARY_PATH`，并在 NS-3-UB 源码目录解析 `UB_PYTHON_SCRIPT_PATH` 等相对路径。可用 `--timeout` 设置墙钟时限，超时退出码为 124。

每个案例使用原生输入。故障开关 `UB_FAULT_ENABLE` 为 `true` 时还需提供 `fault.csv`。

| 文件 | 内容 |
| --- | --- |
| `node.csv` | 节点 ID 或连续范围、`DEVICE` / `SWITCH`、物理端口数、节点时延 |
| `topology.csv` | 链路两端的节点与端口、链路速率、单向传播时延 |
| `routing_table.csv` | 各节点按目的节点和端口选择的出端口及路径度量 |
| `transport_channel.csv` | URMA 通道两端的端口、TPN、Priority 和 Metric |
| `traffic.csv` | 原始流量，兼容原生 9 列和 UBSIM 带地址的 10 列 |
| `network_attribute.txt` | NS-3-UB 的 `default` 和 `global` 属性 |

每次运行先保存输入快照，再把快照目录交给 NS-3-UB。普通 Runner 在创建网络节点之前关闭 `UseUbsimMemDev` 和 `UseUbSimUpperDev`。MEM_LOAD 和 MEM_STORE 通过 NS-3-UB 完成。旧样例沿用每请求 **66 ns** 的内置内存处理延迟，赛题配置采用下文的端侧参数。带 `--control-endpoint` 的入口和显式启用外部设备的旧联合仿真命令维持原模式。

## 生成与导入赛题流量

[案例说明](cases/集合通信/README.md) 描述了 30 个可复现的合成流量案例。每个案例持有生成的 `traffic.csv`、`transport_channel.csv` 和流量 SHA256，默认链接 [512 节点 800G 拓扑](cases/topoexample/lingqu_512_800g/README.md) 的公共配置。[拓扑示例](cases/topoexample/README.md) 同时保留 400G 方案和原有小规模模板。功能验证使用独立的 [smoke 流量](smoke/README.md)。

生成脚本可复现仓库内的流量。已有生成数据可直接运行。运行 07–15 和 25–27 前请用上面的构建命令更新适配器，这些案例中有超过旧版单流上限的 URMA 写入。

```bash
python3 scripts/generate_lingqu_traffic.py
python3 scripts/run_ns3ub.py 'benchmark/ns3ub/cases/集合通信/p2p/03_1mb'
```

点对点、按流和逐 token All-to-Allv 由 [合并版生成器](../../scripts/traffic_maker_merged.py) 提供，模式分别为 `pair`、`alltoallv` 和 `alltoallv_pertoken`。混合案例沿用生成器的 KV 目标及字节数，并在案例中用 `MEM_LOAD` 表示读取。

04–06 由上游 `ns-3-ub-tools` 的 `ub_tools.py`（提交 `2900917`）生成。要调用该工具，在已装好其 Python 依赖的环境中为 `generate_lingqu_traffic.py` 传入 `--ub-tools /path/to/ub_tools.py`。本地默认生成方式使用同一 pairwise 排列，无需另外检出上游工具。两种方式都把 511 个远端节点放进同一 phase。

正式赛题 CSV 到位后，用同一公共拓扑，在独立案例目录原样导入。

```bash
python3 scripts/prepare_ns3ub_case.py /path/to/official-case \
    --topology benchmark/ns3ub/cases/topoexample/lingqu_512_800g \
    --traffic /path/to/original/traffic.csv
```

导入器逐字节复制流量并记录 `traffic.sha256`，按 URMA 节点对和优先级配置双向 TP。Runner 校验流量 SHA256 并将它写入结果。案例中已有流量时，导入器拒绝用另一份文件覆盖。正式输入决定 EP 映射、随机分布、数据量和 DSA 请求内容。

要为某个案例选择 400G 拓扑，可在导入命令中加 `--topology benchmark/ns3ub/cases/topoexample/lingqu_512_400g`。此选项仅改变该案例的公共配置链接。若 MEM 优先级与共用配置不同，导入器为该案例保存一份包含对应优先级的网络属性。运行快照保存每个输入文件的内容，方便复现。

## 固定约束与实际模型

生成器支持 400 Gbps 和 800 Gbps 两种等速组网。单交换机模板保留部分物理端口，512 卡模板的接入及骨干交换机端口全部布线。

| 每条链路 | 交换机物理端口 | 端侧聚合端口 | 512 卡候选拓扑 |
| --- | --- | --- | --- |
| 400 Gbps | 256 × 400 Gbps = 102.4 Tbps | 32 × 400 Gbps = 12.8 Tbps | 4 台叶交换机、2 台脊交换机 |
| 800 Gbps | 128 × 800 Gbps = 102.4 Tbps | 16 × 800 Gbps = 12.8 Tbps | 8 台叶交换机、4 台脊交换机 |

- **物理链路**。每行 `topology.csv` 建立一条双向 `UbLink`。两端各由 `UbPort` 按链路速率进行序列化，`UbLink::TransmitStart` 每段每方向附加 30 ns。每条物理链路仅写一行。
- **交换机转发**。`node.csv` 的 `SWITCH` 行设置 `forwardDelay=150ns`。赛题模板启用 `UbSwitch::EnableForwardingPipeline`，让每个被转发的报文在进入 VOQ 前经过 150 ns 的独立流水时延。端口仍通过 VOQ 与 egress 仲裁，实际完成时间还含排队、序列化和协议开销。旧模型默认由 `UbSwitchAllocator::AllocationTime` 解释 `forwardDelay`。该逐包仲裁间隔会限制端口速率，赛题拓扑设置为 **6.67 ns**（6670 ps），与转发流水时延和链路传播时延分别生效。当前仲裁器按输出端口逐包调度，分配间隔可能成为小包瓶颈。
- **交换容量**。共用拓扑的所有交换机启用 `UbSwitch::SwitchFabricRate=102400Gbps`。转发报文在进入出端口 VOQ 前共用该交换机的按字节计量服务，双向经过同一交换机的转发报文共用预算，每个报文计一次。该服务按转发请求顺序分配发送时隙，连续报文累积亚皮秒服务量，实际放行时刻向上对齐到 ps。该时隙与 150 ns 固定流水时延独立。链路还各自按物理端口速率发送。共享服务是对交换结构容量的工程建模，具体硬件调度仍需赛题规则确认。
- **端侧时延**。`UbApp::InitiatorProtocolDispatchDelay=628ns` 把任务接纳和协议提交分开。`UbTransportChannel::TargetExecutionDelay=480ns` 延后旧版 URMA 数据确认的发送，多个确认的处理时延可重叠。锁定版本把传输确认和目标执行耦合在一起，这里用确认门控近似目标执行阶段。原生 MEM 通过 `UbMemoryManager::TargetExecutionDelay=480ns` 在目标端请求处理处生效，替换赛题配置中的旧默认值 66 ns。源端确认后再经过 `UbApp::InitiatorProtocolCompletionVisibilityDelay=280ns` 才完成任务并释放依赖。
- **端侧聚合**。候选模板暂按连续的 32 张卡或 16 张卡组成一个物理聚合边界。每组在 `node.csv` 中占一行 ID 范围，每张逻辑卡占用其中一条独立仿真接入链路。组的真实链路速率之和为 12.8 Tbps。该分组是工程假设，官方的物理聚合单元、卡到端口映射和是否需要共享端侧调度均待确认。512 卡模型里，每个 `DEVICE` 当前只拥有 400 Gbps 或 800 Gbps 的一条链路。
- **VL 和 Priority**。`UB_VL_NUM=8` 用于 switch VOQ、流控和报头的 VL 数量。`UB_PRIORITY_NUM=8` 单独配置协议优先级范围。URMA 的 TP Priority 直接写入报文的 VL，并作为交换机队列索引。当前映射为 0–7 一一对应，多个 Priority 到同一 VL 的映射尚未实现。MEM 请求和响应使用 `UbApiLdstThread::QueuePriority` 和 `UbApiLdst::QueuePriority`。导入器对单一 MEM 优先级配置相同队列，混合 MEM 优先级需要扩展。
- **入口缓冲**。共用拓扑采用上游示例的 `UbQueueManager::BufferSize=12582912`，即每入口端口和 VL 的缓冲限制为 12 MiB。使用类默认的 2 MiB 时，30 号混合案例中的一部分 URMA 流未完成。缓冲属于基线配置选择，赛题固定的链路带宽、转发容量和各段时延照原值配置。

## 可配置项和待确认规则

原生 CSV/TXT 可调整拓扑、路由、通道、队列、流控、拥塞控制和重传等参数。赛题已明确的固定约束以任务书为准。正式可调整参数清单、允许的拓扑和路径优化、端侧聚合边界、交换机共享容量的硬件仲裁口径，以及正式流量的 Priority/VL 规则均待确认。

## 结果

每次启动创建独立的 `runs/YYYYMMDD_HHMMSS_<后缀>/`。该目录包含 `stdout.log`、`stderr.log`、`summary.json` 和 `flow_results.csv`。子目录 `trace/` 保留 CSV/TXT 快照、皮秒级 `flow_events.csv`、原生 `runlog/` 及开启解析时的 `output/`。

`flow_results.csv` 的时间列单位为 ns。开始时间取 `UbApp` 接纳任务的时刻，完成时间取发起端应用可见的完成时刻。FCT 等于两者之差，从 phase 依赖解除、流量配置中的启动延迟结束后开始计时。原生任务 Trace 的开始事件仍对应协议提交。Makespan 取最后一个流的绝对完成时间，同一时刻完成时选较小的任务 ID。任务未全部完成时，汇总 Makespan 为 `null`，已记录的逐流时间仍保留。
