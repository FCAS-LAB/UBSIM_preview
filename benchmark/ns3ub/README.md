# 独立 NS-3-UB Benchmark

## 环境要求

### 基础软件

Linux 或 macOS，Python 3.10 及以上。构建需要 Git、Bash、CMake 3.16 及以上、支持 C++20 的编译器和 Make 或 Ninja。

### 硬件

单台 CPU 主机，建议内存不低于 8 GB。

## 构建与运行

在仓库根目录执行。

```bash
git submodule update --init --recursive sims/ns-3-ub
JOBS=8 bash sims/ns3ub_adapter/build.sh --host-only
python3 scripts/run_ns3ub.py benchmark/ns3ub/smoke/p2p
python3 scripts/run_ns3ub.py --benchmark benchmark/ns3ub/smoke/mixed
```

默认构建使用 NS-3-UB v2.1.0（`c10ba71f`），在源码副本上应用 `ns3ub-v2.1.patch`。运行器使用 `build/ns3ub-v2.1/ub-ubsim-host`，可通过 `UBSIM_NS3_BINARY` 指定其他适配版本。用 `--timeout` 设置墙钟时限，超时退出码为 124。

每个案例使用原生输入。故障开关 `UB_FAULT_ENABLE` 为 `true` 时还需提供 `fault.csv`。

| 文件 | 内容 |
| --- | --- |
| `node.csv` | 节点 ID 或连续范围、`DEVICE` / `SWITCH`、物理端口数、节点时延 |
| `topology.csv` | 链路两端的节点与端口、链路速率、单向传播时延 |
| `routing_table.csv` | 各节点按目的节点和端口选择的出端口及路径度量 |
| `transport_channel.csv` | URMA 通道两端的端口、TPN、Priority 和 Metric |
| `traffic.csv` | 原始流量，兼容原生 9 列和 UBSIM 带地址的 10 列 |
| `network_attribute.txt` | NS-3-UB 的 `default` 和 `global` 属性 |

独立仿真使用原生 CSV 拓扑和 LD/ST。导入旧版 10 列流量时，运行器保存 `original_traffic.csv`，仿真输入省略物理地址列。

## 赛事单文件构建

在与评测机同架构的 Linux 上执行。静态构建使用当前源码副本，保留本地修改，无需初始化嵌套工具仓库。

```bash
git submodule update --init sims/ns-3-ub
JOBS=8 bash sims/ns3ub_adapter/build.sh --static
UBSIM_NS3_BINARY="$PWD/bin/ub-ubsim-host" python3 scripts/run_ns3ub.py benchmark/ns3ub/smoke/mixed
```

提交 `bin/ub-ubsim-host` 和网络配置文件，流量由评测端提供。静态版仅支持独立仿真，输出流事件，跳过 Python trace 后处理。

## 生成与导入赛题流量

[案例说明](cases/集合通信/README.md) 列出 15 个[公开用例](cases/集合通信/public.txt)和 15 个扩展用例，以及各自的 12.8 Tbps 理论参考时延。每个案例持有生成的 `traffic.csv`、`transport_channel.csv` 和流量 SHA256，默认链接 [512 节点 800G 拓扑](cases/topoexample/lingqu_512_800g/README.md) 的公共配置。[拓扑示例](cases/topoexample/README.md) 同时保留 400G 方案和原有小规模模板。功能验证使用独立的 [smoke 流量](smoke/README.md)。

已有案例可直接运行。RTP 模式下，超过 32 位长度上限的 URMA_WRITE 在同一 Jetty 上顺序提交多个至多 1 GiB 的 WQE，保留原任务 ID、总字节数和依赖关系，按最后一个 WQE 的完成时间计分。分段会引入额外协议开销。

```bash
python3 scripts/generate_lingqu_traffic.py
python3 scripts/run_ns3ub.py 'benchmark/ns3ub/cases/集合通信/p2p/03_1mb'
```

点对点、按流和逐 token All-to-Allv 由 [合并版生成器](../../scripts/traffic_maker_merged.py) 提供，模式分别为 `pair`、`alltoallv` 和 `alltoallv_pertoken`。混合案例沿用生成器的 KV 目标及字节数，并在案例中用 `MEM_LOAD` 表示读取。

04–06 可使用上游 `ns-3-ub-tools` 的 `ub_tools.py`（提交 `2900917`）生成。要调用该工具，在已装好其 Python 依赖的环境中为 `generate_lingqu_traffic.py` 传入 `--ub-tools /path/to/ub_tools.py`。本地默认生成方式使用同一 pairwise 排列，无需另外检出上游工具。两种方式均按节点编号模 32 分组，每组 16 个节点，在同一 phase 内向组内其余 15 个节点发送。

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
- **交换机时延**。五列 `node.csv` 的 `forwardDelay` 为 150 ns，`allocationDelay` 留空时使用 `UbSwitchAllocator::AllocationTime`，赛题设为 6.67 ns。
- **交换容量**。共用拓扑的所有交换机启用 `UbSwitch::SwitchFabricRate=102400Gbps`。转发报文在进入出端口 VOQ 前共用该交换机的按字节计量服务，双向经过同一交换机的转发报文共用预算，每个报文计一次。该服务按转发请求顺序分配发送时隙，连续报文累积亚皮秒服务量，实际放行时刻向上对齐到 ps。该时隙与 150 ns 固定流水时延独立。链路还各自按物理端口速率发送。共享服务是对交换结构容量的工程建模，具体硬件调度仍需赛题规则确认。
- **端侧时延**。发起端使用 `UbController` 的协议分发时延 628 ns 和完成可见时延 280 ns。目标端使用 `UbTransaction::TargetExecutionDelay` 480 ns。LD/ST 路径使用相同的配置。
- **端侧聚合**。候选模板暂按连续的 32 张卡或 16 张卡组成一个物理聚合边界。每组在 `node.csv` 中占一行 ID 范围，每张逻辑卡占用其中一条独立仿真接入链路。组的真实链路速率之和为 12.8 Tbps。该分组是工程假设，官方的物理聚合单元、卡到端口映射和是否需要共享端侧调度均待确认。512 卡模型里，每个 `DEVICE` 当前只拥有 400 Gbps 或 800 Gbps 的一条链路。
- **VL 和 Priority**。配置 8 个 VL 和 8 个优先级。导入器将 MEM 优先级写入 `UbLdstInstance::QueuePriority`。
- **入口缓冲**。每个入口端口的每个 VL 预留 12 MiB（`UbQueueManager::ReservePerQueueBytes`）。赛题保留 TP 连接至仿真结束，避免在加载阶段遍历已分配的连接。

## 可配置项和待确认规则

原生 CSV/TXT 可调整拓扑、路由、通道、队列、流控、拥塞控制和重传等参数。赛题已明确的固定约束以任务书为准。正式可调整参数清单、允许的拓扑和路径优化、端侧聚合边界、交换机共享容量的硬件仲裁口径，以及正式流量的 Priority/VL 规则均待确认。

## 结果

每次启动创建独立的 `runs/` 子目录，包含日志、`summary.json`、`flow_results.csv` 和 `trace/` 输入快照。赛题默认只记录 `flow_events.csv`。开启详细追踪和解析需要初始化 `scratch/ns-3-ub-tools` 子模块。

`flow_results.csv` 的时间列单位为 ns。开始时间取 `UbApp` 接纳任务的时刻，完成时间取发起端应用可见的完成时刻。FCT 等于两者之差，从 phase 依赖解除、流量配置中的启动延迟结束后开始计时。原生任务 Trace 的开始事件仍对应协议提交。Makespan 取最后一个流的绝对完成时间，同一时刻完成时选较小的任务 ID。任务未全部完成时，汇总 Makespan 为 `null`，已记录的逐流时间仍保留。
