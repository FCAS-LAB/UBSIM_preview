# Benchmark

当前默认使用 [独立 NS-3-UB](ns3ub/README.md)。在案例目录中编辑原生 CSV/TXT，即可用同一个入口运行仿真并统计每条流的完成时间。独立运行只启动 NS-3-UB，gem5 和 Ramulator2 仅用于联合仿真。

```bash
python3 scripts/run_ns3ub.py benchmark/ns3ub/smoke/p2p
```

灵衢赛题的 [拓扑示例](ns3ub/cases/topoexample/README.md) 和 [流量案例](ns3ub/cases/集合通信/README.md) 包含 512 卡拓扑生成方法及正式流量导入方法。

需要 CPU 指令执行、Guest 应用或计算负载时，使用 [gem5 联合仿真](gem5/README.md)。
