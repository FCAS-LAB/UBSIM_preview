# Benchmark 验收记录

测试基于 `UBSIM_preview` 的 `4cac8d0` 和 NS-3-UB 子模块的 `6c22f207`。以下流量均用于工程验收，正式赛题 CSV 尚待导入。

## 独立运行

```bash
JOBS=8 bash sims/ns3ub_adapter/build.sh --host-only
python3 -m unittest tests.ns3ub.test_benchmarks -v
ctest --test-dir build --output-on-failure
```

| 验收项 | 结果 |
| --- | --- |
| 独立构建和启动 | macOS arm64 从锁定子模块构建通过，Runner 只启动 NS-3-UB |
| 双节点 URMA P2P | 1/1 流完成，Makespan **154.88 ns** |
| 多节点、并发、MEM_STORE、MEM_LOAD 和 phase | 4/4 流完成，Makespan **1726.28 ns**。两个 URMA 流同时在 10 ns 启动，MEM_STORE 和 MEM_LOAD 分别从前一阶段完成后再等待 11 ns、13 ns |
| 内置内存处理延迟 | `NS_LOG=UbMemoryManager=level_debug` 显示两个 512 B 请求各调度 66 ns 内置处理 |
| 输入修改、快照和退出 | 改动 P2P CSV 的启动延迟后，Makespan 相差 30 ns。旧快照保留原值，两次运行独立结束 |
| Trace 和失败状态 | 输出原生任务统计、吞吐表及皮秒级任务事件。故意改成无效解析路径时返回 1，保留已完成的逐流数据 |
| 512 卡，400 Gbps | 4 叶、2 脊，实际完成跨叶 URMA/LOAD/STORE 三流，Makespan **2527.08 ns** |
| 512 卡，800 Gbps | 8 叶、4 脊，实际完成同一组跨叶三流，Makespan **2480.04 ns** |
| 链路与交换机时延分离 | 在 800 Gbps 跨叶单流测试中，去掉交换机时延后往返减少 **900 ns**（6 次交换转发），将单向每段链路从 30 ns 改为 40 ns 后往返增加 **80 ns**（8 段链路） |
| 16 卡合成 All-to-All | 240/240 流完成，均匀 512 B，Makespan **608.40 ns** |
| 16 卡合成 All-to-Allv | 240/240 流完成，数据量 64–576 B，Makespan **551.30 ns** |
| 512 卡合成 All-to-All | 800 Gbps 方案，261,632/261,632 条 64 B 流完成，Makespan **3125.04 ns**。此规模测试关闭了原生详细 Trace，保留了全部逐流时间 |

512 卡密集流量的复现口径为每对不同的源、目的卡各一条 `URMA_WRITE`，`taskId = 512 × sourceNode + destNode`，Priority 7、启动延迟 10 ns，全部属于 phase 0。该输入 SHA256 为 `6f0dec117d1da85cc0c57131807fb6837f3783114f08377b46051ebf5b788b0e`。

## 联合模式与核心回归

- macOS arm64 和 Linux amd64 上，核心 CTest 均通过（9/9），独立仿真集成用例均通过（5/5）。
- 五个 gem5 Benchmark 的 `run.py --help`、构建脚本语法，以及 `simulate.py --help` 均通过。五个 H2 Guest 均在 Ubuntu 24.04 amd64 容器内构建并通过自测。
- Ubuntu 24.04 中的 gem5 X86 与 Ramulator2 适配器均构建通过。使用迁移后的 `benchmark/gem5/all_reduce/run.py --hosts 2` 实际联跑 gem5、NS-3-UB 和 Ramulator2，返回 `rc=0`、`valid=true`。两个 rank 各发送和接收 1 条逻辑记录，校验值均为 `8419190367742486443`。
- 旧 `simulate.py` 实际联跑 memstim、NS-3-UB 和 Ramulator2，外部 MemoryPort 完成写入与读取，主进程返回 0。
- 使用真实 NS-3-UB 进程验证 `--control-endpoint` 的 `CTRL_QUERY`、10,000 ps 步进和 `CTRL_SHUTDOWN`。联合模式进程返回 0，未产生独立 Runner 的 flow 事件。
- 旧 Python 测试发现运行 169 项，失败 3 项、错误 8 项。用原始 `4cac8d0` 在同一环境复跑得到完全相同的失败列表，主要涉及上游缺失的 GM/GW 接口与旧测试对其包名的断言。

## 待验收

- 导入正式 P2P、All-to-All 和 All-to-Allv 数据并核对其 SHA256、端点映射与所有任务的 Makespan。
- 用官方定义验证交换机共享容量与端侧聚合模型。未实现能力和待确认规则见 [固定约束说明](README.md#固定约束与实际模型)。
