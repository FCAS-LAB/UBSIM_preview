# P2P 案例模板

此目录保留原有小规模拓扑和时延配置。512 节点赛题案例使用 [共用拓扑](../README.md)。

用于观察单个或多个点到点流的完成时间。当前模板用 16 条 800 Gbps 接入链路连接一台 128 端口交换机，共一个端侧聚合组。流量表待导入。路径跨交换机的 512 卡工程候选使用 8 台叶交换机、4 台脊交换机。

```bash
python3 scripts/prepare_ns3ub_case.py benchmark/ns3ub/cases/topoexample/p2p_16 \
    --cards 16 --port-rate 800 --traffic /path/to/original/p2p/traffic.csv
python3 scripts/run_ns3ub.py benchmark/ns3ub/cases/topoexample/p2p_16
```

[参数与结果说明](../../../README.md)
