# UBSIM_Preview

UBSIM_Preview，面向超节点的联合仿真平台，支持使用 gem5、NS-3-UB 和 Ramulator2 进行计算、网络与内存仿真，提供 MoE Dispatch、MoE Combine、AllGather、AllReduce 和 All-to-All 通信测试。

---

## 快速开始

Benchmark 默认使用独立 NS-3-UB。准备好 CMake、C++ 工具链、libzmq、fmt 和 spdlog 后，在终端执行。

```bash
git clone https://github.com/FCAS-LAB/UBSIM_preview.git
cd UBSIM_preview
git submodule update --init --recursive sims/ns-3-ub
JOBS=8 bash sims/ns3ub_adapter/build.sh --host-only
python3 scripts/run_ns3ub.py benchmark/ns3ub/smoke/p2p
```

在 [Benchmark 导航](benchmark/README.md) 中查看案例、结果格式及灵衢 512 卡配置生成方法。

## gem5、NS-3-UB 和 Ramulator2 联合仿真

需要 CPU 指令执行、Guest 应用或外部内存模型时，使用 [gem5 联合仿真 Benchmark](benchmark/gem5/README.md)。Linux 开发环境可按 [Docker 使用说明](docs/build_docker_usage.md) 搭建。

## 使用文档

见 [文档导航](docs/README.md)。
