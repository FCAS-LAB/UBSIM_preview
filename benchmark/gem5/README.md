# gem5 联合仿真 Benchmark

原有 MoE Dispatch、MoE Combine、AllGather、AllReduce、All-to-All 与共享的 Guest、配置模板、构建脚本和运行器均在本目录。当前默认使用 [独立 NS-3-UB](../ns3ub/README.md)。需要运行 Guest 应用、模拟 CPU 指令或生成计算负载时，可按需构建联合仿真组件。

在项目根目录的 Linux 开发环境中执行双节点 AllReduce。

```bash
git submodule update --init --recursive
bash script/build_and_test.sh
JOBS=8 bash script/build_sims.sh build ramulator2_adapter ns3ub_adapter gem5_adapter
HOSTS_LIST=2 bash benchmark/gem5/all_reduce/build.sh
python3 benchmark/gem5/all_reduce/run.py --hosts 2
```

运行入口继续接受 `--help`，工作目录和环境变量沿用联合仿真约定。完整用法见 [联合仿真使用说明](../../docs/benchmark.md)、[自定义 Benchmark](../../docs/adding_benchmark.md) 和 [测试操作](../../docs/testing.md)。
