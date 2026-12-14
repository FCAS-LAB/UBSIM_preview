# 灵衢赛题流量案例

30 个案例默认链接 [512 节点 800G 拓扑](../topoexample/lingqu_512_800g/README.md)。每个目录有独立生成的流量表和传输通道。仿真指标为最后一条流的完成时间 Makespan。

仓库内的 CSV 由脚本按案例配置生成，容量按二进制单位换算。独立流量使用随机种子 0，混合场景的三种目标分布分别使用种子 1、2、3。正式流量以原始文件为准。参见 [生成和导入方法](../../README.md#生成与导入赛题流量)。

| 编号 | 流量类型 | 配置参数 | 数据量 |
| --- | --- | --- | --- |
| [01](p2p/01_512mb/README.md) | 点对点单流 | 512 节点，随机一对一配对，每对一条单向流 | 512 MiB/流 |
| [02](p2p/02_20mb/README.md) | 点对点单流 | 512 节点，随机一对一配对，每对一条单向流 | 20 MiB/流 |
| [03](p2p/03_1mb/README.md) | 点对点单流 | 512 节点，随机一对一配对，每对一条单向流 | 1 MiB/流 |
| [04](all2all/04_1gb_total/README.md) | All-to-All | Pairwise，均分给 511 个远端节点，单阶段 | 1 GiB/发送端 |
| [05](all2all/05_128mb_total/README.md) | All-to-All | Pairwise，均分给 511 个远端节点，单阶段 | 128 MiB/发送端 |
| [06](all2all/06_16mb_total/README.md) | All-to-All | Pairwise，均分给 511 个远端节点，单阶段 | 16 MiB/发送端 |
| [07](all2allv/sender_split/07_64k_ep128/README.md) | All-to-Allv type1 | 并发 64K，EP 128，每个发送端的 token 共用随机 top-8 | 3.5 GiB/发送端 |
| [08](all2allv/sender_split/08_64k_ep256/README.md) | All-to-Allv type1 | 并发 64K，EP 256，每个发送端的 token 共用随机 top-8 | 3.5 GiB/发送端 |
| [09](all2allv/sender_split/09_64k_ep512/README.md) | All-to-Allv type1 | 并发 64K，EP 512，每个发送端的 token 共用随机 top-8 | 3.5 GiB/发送端 |
| [10](all2allv/sender_split/10_128k_ep128/README.md) | All-to-Allv type2 | 并发 128K，EP 128，每个发送端的 token 共用随机 top-8 | 7 GiB/发送端 |
| [11](all2allv/sender_split/11_128k_ep256/README.md) | All-to-Allv type2 | 并发 128K，EP 256，每个发送端的 token 共用随机 top-8 | 7 GiB/发送端 |
| [12](all2allv/sender_split/12_128k_ep512/README.md) | All-to-Allv type2 | 并发 128K，EP 512，每个发送端的 token 共用随机 top-8 | 7 GiB/发送端 |
| [13](all2allv/sender_split/13_256k_ep128/README.md) | All-to-Allv type3 | 并发 256K，EP 128，每个发送端的 token 共用随机 top-8 | 14 GiB/发送端 |
| [14](all2allv/sender_split/14_256k_ep256/README.md) | All-to-Allv type3 | 并发 256K，EP 256，每个发送端的 token 共用随机 top-8 | 14 GiB/发送端 |
| [15](all2allv/sender_split/15_256k_ep512/README.md) | All-to-Allv type3 | 并发 256K，EP 512，每个发送端的 token 共用随机 top-8 | 14 GiB/发送端 |
| [16](all2allv/token_routing/16_bs256_ep128/README.md) | All-to-Allv type1 | bs 256，EP 128，每个 token 独立随机选择 top-8 | 14 MiB/发送端 |
| [17](all2allv/token_routing/17_bs256_ep256/README.md) | All-to-Allv type1 | bs 256，EP 256，每个 token 独立随机选择 top-8 | 14 MiB/发送端 |
| [18](all2allv/token_routing/18_bs256_ep512/README.md) | All-to-Allv type1 | bs 256，EP 512，每个 token 独立随机选择 top-8 | 14 MiB/发送端 |
| [19](all2allv/token_routing/19_bs128_ep128/README.md) | All-to-Allv type2 | bs 128，EP 128，每个 token 独立随机选择 top-8 | 7 MiB/发送端 |
| [20](all2allv/token_routing/20_bs128_ep256/README.md) | All-to-Allv type2 | bs 128，EP 256，每个 token 独立随机选择 top-8 | 7 MiB/发送端 |
| [21](all2allv/token_routing/21_bs128_ep512/README.md) | All-to-Allv type2 | bs 128，EP 512，每个 token 独立随机选择 top-8 | 7 MiB/发送端 |
| [22](all2allv/token_routing/22_bs64_ep128/README.md) | All-to-Allv type3 | bs 64，EP 128，每个 token 独立随机选择 top-8 | 3.5 MiB/发送端 |
| [23](all2allv/token_routing/23_bs64_ep256/README.md) | All-to-Allv type3 | bs 64，EP 256，每个 token 独立随机选择 top-8 | 3.5 MiB/发送端 |
| [24](all2allv/token_routing/24_bs64_ep512/README.md) | All-to-Allv type3 | bs 64，EP 512，每个 token 独立随机选择 top-8 | 3.5 MiB/发送端 |
| [25](mixed/25_64k_kv_1g/README.md) | 混合流量 type1 | 并发 64K，EP 256，按发送端选 top-8（随机 1），KV 读取均分给 8 个目标 | 3.5 GiB + 1 GiB |
| [26](mixed/26_64k_kv_512m/README.md) | 混合流量 type1 | 并发 64K，EP 256，按发送端选 top-8（随机 2），KV 读取均分给 8 个目标 | 3.5 GiB + 512 MiB |
| [27](mixed/27_64k_kv_16k_dsa/README.md) | 混合流量 type2 | 并发 64K，EP 256，按发送端选 top-8（随机 3），DSA KV 读取均分给 8 个目标 | 3.5 GiB + 16 KiB |
| [28](mixed/28_bs256_kv_1g/README.md) | 混合流量 type3 | bs 256，EP 256，逐 token 选 top-8（随机 1），KV 读取均分给 8 个目标 | 14 MiB + 1 GiB |
| [29](mixed/29_bs256_kv_512m/README.md) | 混合流量 type3 | bs 256，EP 256，逐 token 选 top-8（随机 2），KV 读取均分给 8 个目标 | 14 MiB + 512 MiB |
| [30](mixed/30_bs256_kv_16k_dsa/README.md) | 混合流量 type4 | bs 256，EP 256，逐 token 选 top-8（随机 3），DSA KV 读取均分给 8 个目标 | 14 MiB + 16 KiB |

- 01–03 的发送端为前 256 个节点，接收端为后 256 个节点。04–06 使用 `ub_tools.py` 的 `peers-per-phase=511`，均分并向下取整后，每个发送端分别有 8、1、64 B 留在本地。
- MoE 数据量是发往本地和远端专家的总预算，并发指 `bs × seq`。EP 专家部署在前 EP 个节点。按发送端拆分的 8 份数据大小不同，逐 token 模式每次选中远端专家生成一条 7 KiB 流。
- 混合流量的数据量分别表示每个 MoE 发送端和每个 KV 发起端的预算。前 256 个节点从后 256 个节点随机选择 KV 目标，`MEM_LOAD` 与 MoE 流在同一阶段启动。27、30 的 `MEM_LOAD` 近似 DSA 的网络负载，DSA 设备队列和卸载时延待建模。
