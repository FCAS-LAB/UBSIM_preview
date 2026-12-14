# 灵衢赛题基础配置

此目录保留原有小规模拓扑和时延配置。512 节点赛题案例使用 [共用拓扑](../README.md)。

本目录是工程模板。32 张逻辑卡通过 32 条 400 Gbps 链路连接同一台 256 端口叶交换机。当前接入链路对应一个 12.8 Tbps 端侧聚合组，未布线的交换机端口在 512 卡方案中使用。交换机配置为 150 ns、8 VL，每段链路为 30 ns。

`traffic.csv` 当前只有表头，`transport_channel.csv` 等待正式流量中的 URMA 节点对和优先级。获得官方 CSV 后，在仓库根目录用下列命令原样导入。

```bash
python3 scripts/prepare_ns3ub_case.py benchmark/ns3ub/cases/topoexample/base_32 \
    --cards 32 --port-rate 400 --traffic /path/to/original/traffic.csv
python3 scripts/run_ns3ub.py --benchmark benchmark/ns3ub/cases/topoexample/base_32
```

按实际流量的端点规模选择卡数。硬件建模与待确认的规则见 [独立 Benchmark 说明](../../../README.md)。
