# 独立仿真验证流量

以下案例是工程测试输入，可直接启动。正式赛题流量应导入 [赛题配置目录](../README.md#导入赛题流量)。

| 案例 | 验证内容 |
| --- | --- |
| `p2p/` | 两个 DEVICE 的单链路 URMA_WRITE，使用原生 9 列流量 |
| `mixed/` | 四个 DEVICE 经单交换机互通，两个 URMA_WRITE 并发，随后通过 phase 依赖执行 MEM_STORE 和 MEM_LOAD，使用带地址的 10 列流量 |

```bash
python3 scripts/run_ns3ub.py benchmark/ns3ub/smoke/p2p
python3 scripts/run_ns3ub.py benchmark/ns3ub/smoke/mixed
```
