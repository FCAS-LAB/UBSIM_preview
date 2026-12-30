# UBSIM_Preview

本分支提供独立运行的 NS-3-UB v2.1.0 网络仿真案例，包括双节点验证样例和灵衢 512 节点 benchmark。

## 灵衢赛题二 · 赛事提交

请按[选手提交指南](benchmark/ns3ub/SUBMISSION.md)准备、打包和自检。仅修改网络配置时无需编译仿真器。提交自定义程序时，请使用指南中的静态编译命令。

## 快速开始（本地运行）

准备好 Git、Python 3.10 或更高版本、CMake、支持 C++20 的编译器和 Make 或 Ninja 后，在终端执行以下命令，构建 NS-3-UB 并运行双节点点对点样例。

```bash
git clone https://github.com/FCAS-LAB/UBSIM_preview.git
cd UBSIM_preview
git submodule update --init --recursive sims/ns-3-ub
JOBS=8 bash sims/ns3ub_adapter/build.sh --host-only
python3 scripts/run_ns3ub.py benchmark/ns3ub/smoke/p2p
```

已经构建过的仓库可以直接执行最后一条命令。运行结果保存在案例目录的 `runs/` 下，`summary.json` 记录完成流数和 Makespan。

[灵衢赛题流量表](benchmark/ns3ub/cases/集合通信/README.md)列出 15 个公开用例和 15 个扩展用例的配置、流数与理论时延。其他案例和配置方法见 [NS-3-UB Benchmark](benchmark/ns3ub/README.md)。
