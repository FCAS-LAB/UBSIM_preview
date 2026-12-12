# 通信型 benchmark 使用说明

UBSIM_Preview 目前提供五个原生 TQ 通信型 benchmark。每个 benchmark 都支持从小规模开始逐步扩大 `HOSTS`。

## 构建五个 benchmark

```bash
HOSTS_LIST="2 4 8 16 32 64 128" bash benchmark/collectives/build_collective_scale.sh
HOSTS="2 4 8 16 32 64 128" bash benchmark/build_scale.sh
HOSTS="2 4 8 16 32 64 128" bash benchmark/build_combine_scale.sh
```

Collective 构建脚本会生成 AllGather、AllReduce 和 All-to-All 的各规模二进制。两个 MoE 脚本分别生成 Dispatch 和 Combine 的各规模二进制。

## 运行五个 benchmark

```bash
python3 benchmark/collectives/run_ubsim_collective_scale.py --op allgather --hosts 4
python3 benchmark/collectives/run_ubsim_collective_scale.py --op allreduce --hosts 4
python3 benchmark/collectives/run_ubsim_collective_scale.py --op alltoall --hosts 4
python3 benchmark/run_ubsim_scale.py --hosts 4
python3 benchmark/run_ubsim_combine_scale.py --hosts 4
```

运行器会检查 benchmark 自检结果、启动 gem5 和 NS-3-UB，并在日志中输出 `valid` 与返回码。正式运行前建议先使用 H2 或 H4 验证环境，再运行 H8、H16 和更大规模。

## TQ 配置

TQ 是 UBSIM 的原生同步路径。配置中的 `sync_mode` 应为 `required`，`sync_interval` 使用皮秒。benchmark 的规模相关配置由 `HOSTS` 派生，单节点通信负载保持不变。

## 自己构建 benchmark

新 benchmark 至少需要以下部分：

1. 一个定义消息和完成协议的 C 或 C++ 程序。
2. 一个按 `HOSTS` 生成每个 rank 二进制的构建脚本。
3. 一个生成节点、拓扑、路由、端口和 UBSIM 配置的 Python 运行器。
4. 一个明确的完成标记和结果校验规则。

建议先实现 H2 自检，再扩展到 H4、H8 和更大规模。运行器应保存实际命令、配置、源码版本和日志路径，便于复现单次运行。
