# 拓扑示例

| 目录 | 用途 |
| --- | --- |
| [lingqu_512_800g](lingqu_512_800g/README.md) | 30 个流量案例的默认拓扑。8 台叶交换机、4 台脊交换机 |
| [lingqu_512_400g](lingqu_512_400g/README.md) | 同一约束下的 400G 方案。4 台叶交换机、2 台脊交换机 |
| [base_32](base_32/README.md) | 原 32 节点基础模板 |
| [p2p_16](p2p_16/README.md) | 原 P2P 小规模拓扑 |
| [all2all_64](all2all_64/README.md) | 原 All-to-All 小规模拓扑 |
| [all2allv_32](all2allv_32/README.md) | 原 All-to-Allv 小规模拓扑 |

512 节点拓扑使用原生 CSV/TXT。[流量案例](../集合通信/README.md) 链接公共的节点、链路、路由和网络属性，维护一份拓扑即可覆盖所有默认案例。改动公共文件会影响引用该文件的后续运行，已生成的运行快照可用于复现。

在新目录生成同一拓扑可用以下命令，将端口速率换为 `400` 即生成另一套方案。

```bash
python3 scripts/prepare_ns3ub_case.py /path/to/new_topology --cards 512 --port-rate 800 --competition-timing
```
