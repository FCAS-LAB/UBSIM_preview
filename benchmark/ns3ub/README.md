# 独立 NS-3-UB Benchmark

## 构建与运行

在仓库根目录执行。运行需要 Python 3.10 或更高版本。构建需要 CMake、C++ 工具链、libzmq、fmt 和 spdlog。也可使用项目的 [Docker 开发环境](../../docs/build_docker_usage.md)。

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

每次运行先保存输入快照，再把快照目录交给 NS-3-UB。普通 Runner 在创建网络节点之前关闭 `UseUbsimMemDev` 和 `UseUbSimUpperDev`。MEM_LOAD 和 MEM_STORE 仍通过 NS-3-UB 完成，接收端的内置内存处理对每个分段使用 **66 ns** 固定处理延迟。带 `--control-endpoint` 的入口和显式启用外部设备的旧联合仿真命令维持原模式。

## 导入赛题流量

克隆的版本只包含仓库自带的示例和联合仿真流量。下列赛题目录当前都保留空表头，收到对应正式 CSV 后可用配置生成器导入。两组 [smoke 流量](smoke/README.md) 用于功能验收。

| 目录 | 已提供的配置模板 |
| --- | --- |
| [base](base/README.md) | 32 张逻辑卡，400 Gbps |
| [P2P](cases/p2p/README.md) | 16 张逻辑卡，800 Gbps |
| [All-to-All](cases/all2all/README.md) | 64 张逻辑卡，800 Gbps |
| [All-to-Allv](cases/all2allv/README.md) | 32 张逻辑卡，800 Gbps |

例如，在正式流量到位后，生成一份 512 卡 All-to-Allv 案例。

```bash
python3 scripts/prepare_ns3ub_case.py benchmark/ns3ub/cases/all2allv \
    --cards 512 --port-rate 800 --traffic /path/to/original/traffic.csv
python3 scripts/run_ns3ub.py benchmark/ns3ub/cases/all2allv
```

生成器按流量中的 URMA 节点对和优先级配置双向 TP。它逐字节复制输入 CSV，并记录 `traffic.sha256`。Runner 对存在的校验文件进行校验，每次也把实际运行输入的 SHA256 写入结果。不同案例可从同一份原始 CSV 导入，各自修改拓扑、路由和通道。实验过程中保留原始流量及其依赖。

## 固定约束与实际模型

生成器支持 400 Gbps 和 800 Gbps 两种等速组网。单交换机模板保留部分物理端口，512 卡模板的接入及骨干交换机端口全部布线。

| 每条链路 | 交换机物理端口 | 端侧聚合端口 | 512 卡候选拓扑 |
| --- | --- | --- | --- |
| 400 Gbps | 256 × 400 Gbps = 102.4 Tbps | 32 × 400 Gbps = 12.8 Tbps | 4 台叶交换机、2 台脊交换机 |
| 800 Gbps | 128 × 800 Gbps = 102.4 Tbps | 16 × 800 Gbps = 12.8 Tbps | 8 台叶交换机、4 台脊交换机 |

- **物理链路**。每行 `topology.csv` 建立一条双向 `UbLink`。两端各由 `UbPort` 按链路速率进行序列化，`UbLink::TransmitStart` 每段每方向附加 30 ns。每条物理链路仅写一行。
- **交换机转发**。`node.csv` 的 `SWITCH` 行设置 `forwardDelay=150ns`。赛题模板启用 `UbSwitch::EnableForwardingPipeline`，让每个被转发的报文在进入 VOQ 前经过 150 ns 的独立流水时延。端口仍通过 VOQ 与 egress 仲裁，实际完成时间还含排队、序列化和协议开销。旧模型默认由 `UbSwitchAllocator::AllocationTime` 解释 `forwardDelay`。该逐包仲裁间隔会限制端口速率，赛题模板将它设为 0 ns。
- **交换容量**。所有链路按各端口真实速率发送。满配时，单方向端口序列化速率之和等于 102.4 Tbps。模型目前按出端口调度，内部共享交换结构的仲裁、带宽上限和争用尚未实现。如果赛题的 102.4 Tbps 另有共享 fabric 或双向带宽定义，最小扩展是在 `UbSwitch` 的出端口仲裁之前加入按字节计量的共享服务模块，并按官方确认的方向、突发和仲裁规则配置。
- **端侧聚合**。候选模板暂按连续的 32 张卡或 16 张卡组成一个物理聚合边界。每组在 `node.csv` 中占一行 ID 范围，每张逻辑卡占用其中一条独立仿真接入链路。组的真实链路速率之和为 12.8 Tbps。该分组是工程假设，官方的物理聚合单元、卡到端口映射和是否需要共享端侧调度均待确认。512 卡模型里，每个 `DEVICE` 当前只拥有 400 Gbps 或 800 Gbps 的一条链路。
- **VL 和 Priority**。`UB_VL_NUM=8` 用于 switch VOQ、流控和报头的 VL 数量。`UB_PRIORITY_NUM=8` 单独配置协议优先级范围。URMA 的 TP Priority 直接写入报文的 VL，并作为交换机队列索引。当前映射为 0–7 一一对应，多个 Priority 到同一 VL 的映射尚未实现。MEM 请求和响应使用 `UbApiLdstThread::QueuePriority` 和 `UbApiLdst::QueuePriority`。导入器对单一 MEM 优先级配置相同队列，混合 MEM 优先级需要扩展。

## 可配置项和待确认规则

原生 CSV/TXT 可调整拓扑、路由、通道、队列、流控、拥塞控制和重传等参数。赛题已明确的固定约束以任务书为准。正式可调整参数清单、允许的拓扑和路径优化、端侧聚合边界、交换机容量的方向口径，以及正式流量的 Priority/VL 规则均待确认。

## 结果

每次启动创建独立的 `runs/YYYYMMDD_HHMMSS_<后缀>/`。该目录包含 `stdout.log`、`stderr.log`、`summary.json` 和 `flow_results.csv`。子目录 `trace/` 保留 CSV/TXT 快照、皮秒级 `flow_events.csv`、原生 `runlog/` 及开启解析时的 `output/`。

`flow_results.csv` 的时间列单位为 ns。开始时间取 `UbApp` 实际提交任务的时刻，完成时间取应用层完成回调时刻。FCT 等于两者之差，排除 phase 依赖与流量配置中的启动延迟。Makespan 取最后一个流的绝对完成时间，同一时刻完成时选较小的任务 ID。任务未全部完成时，汇总 Makespan 为 `null`，已记录的逐流时间仍保留。

验证命令与测试结果见 [验收记录](TESTING.md)。
