# All-to-Allv 案例模板

此目录保留原有小规模拓扑和时延配置。512 节点赛题案例使用 [共用拓扑](../README.md)。

用于观察非均匀发送量和 phase 依赖下的长尾流。当前模板采用 32 张逻辑卡和一台 128 端口交换机，每张卡接入一条 800 Gbps 链路，形成两个端侧聚合组。流量大小、端点、优先级和依赖关系均从正式 CSV 读取。

```bash
python3 scripts/prepare_ns3ub_case.py benchmark/ns3ub/cases/topoexample/all2allv_32 \
    --cards 32 --port-rate 800 --traffic /path/to/original/all2allv/traffic.csv
python3 scripts/run_ns3ub.py benchmark/ns3ub/cases/topoexample/all2allv_32
```

[参数与结果说明](../../../README.md)
