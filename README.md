# UBSIM_Preview

本分支提供独立运行的 NS-3-UB 网络仿真案例，包括双节点验证样例和灵衢 512 节点 benchmark。

## 快速开始

准备好 Git、Python 3.10 或更高版本、CMake、C++ 工具链、pkg-config、libzmq、fmt 和 spdlog 后，在终端执行以下命令，构建 NS-3-UB 并运行双节点点对点样例。

```bash
git clone --branch codex/ns3ub-benchmark-baseline https://github.com/FCAS-LAB/UBSIM_preview.git
cd UBSIM_preview
git submodule update --init --recursive sims/ns-3-ub
JOBS=8 bash sims/ns3ub_adapter/build.sh --host-only
python3 scripts/run_ns3ub.py benchmark/ns3ub/smoke/p2p
```

已经构建过的仓库可以直接执行最后一条命令。运行结果保存在案例目录的 `runs/` 下，`summary.json` 记录完成流数和 Makespan。

其他案例和配置方法见 [NS-3-UB Benchmark](benchmark/ns3ub/README.md)。
