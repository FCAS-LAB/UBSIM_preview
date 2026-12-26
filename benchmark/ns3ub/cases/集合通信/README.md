# 灵衢赛题流量案例

[公开测试清单](public.txt)包含 15 例。另 15 例供扩展验证，全部保留原编号。默认使用 [512 节点 800G 拓扑](../topoexample/lingqu_512_800g/README.md)，以最后一条流的完成时间作为 Makespan。

| 编号 | 用途 | 流量类型 | 配置参数 | 每发送端预算 | 全网 GiB | 流数 | 理论时延 µs |
| --- | --- | --- | --- | --- | ---: | ---: | ---: |
| [01](p2p/01_64mb/README.md) | 公开 | 点对点 | 512 节点，随机一对一单向发送 | 64 MiB | 16.000 | 256 | 43.331 |
| [02](p2p/02_20mb/README.md) | 扩展 | 点对点 | 512 节点，随机一对一单向发送 | 20 MiB | 5.000 | 256 | 14.495 |
| [03](p2p/03_1mb/README.md) | 公开 | 点对点 | 512 节点，随机一对一单向发送 | 1 MiB | 0.250 | 256 | 2.043 |
| [04](all2all/04_16mb_total/README.md) | 公开 | 分组 All2All | 32 组 × 16 节点，单阶段 | 16 MiB | 8.000 | 7,680 | 11.874 |
| [05](all2all/05_8mb_total/README.md) | 扩展 | 分组 All2All | 32 组 × 16 节点，单阶段 | 8 MiB | 4.000 | 7,680 | 6.631 |
| [06](all2all/06_2mb_total/README.md) | 公开 | 分组 All2All | 32 组 × 16 节点，单阶段 | 2 MiB | 1.000 | 7,680 | 2.699 |
| [07](all2allv/sender_split/07_1k_ep128/README.md) | 公开 | 按流 All2Allv | 并发 1K，EP 128，共享 top-8 | 56 MiB | 6.926 | 1,015 | 82.826 |
| [08](all2allv/sender_split/08_1k_ep256/README.md) | 扩展 | 按流 All2Allv | 并发 1K，EP 256，共享 top-8 | 56 MiB | 13.968 | 2,041 | 109.938 |
| [09](all2allv/sender_split/09_1k_ep512/README.md) | 公开 | 按流 All2Allv | 并发 1K，EP 512，共享 top-8 | 56 MiB | 27.993 | 4,093 | 92.697 |
| [10](all2allv/sender_split/10_2k_ep128/README.md) | 扩展 | 按流 All2Allv | 并发 2K，EP 128，共享 top-8 | 112 MiB | 13.875 | 1,015 | 163.704 |
| [11](all2allv/sender_split/11_2k_ep256/README.md) | 公开 | 按流 All2Allv | 并发 2K，EP 256，共享 top-8 | 112 MiB | 27.893 | 2,042 | 205.797 |
| [12](all2allv/sender_split/12_2k_ep512/README.md) | 扩展 | 按流 All2Allv | 并发 2K，EP 512，共享 top-8 | 112 MiB | 55.884 | 4,085 | 223.907 |
| [13](all2allv/sender_split/13_4k_ep128/README.md) | 公开 | 按流 All2Allv | 并发 4K，EP 128，共享 top-8 | 224 MiB | 27.757 | 1,017 | 316.512 |
| [14](all2allv/sender_split/14_4k_ep256/README.md) | 扩展 | 按流 All2Allv | 并发 4K，EP 256，共享 top-8 | 224 MiB | 55.728 | 2,038 | 371.313 |
| [15](all2allv/sender_split/15_2k_ep512/README.md) | 扩展 | 按流 All2Allv | 并发 2K，EP 512，共享 top-8 | 112 MiB | 55.878 | 4,088 | 214.067 |
| [16](all2allv/token_routing/16_bs256_ep128/README.md) | 公开 | 聚合 All2Allv | BS 256，EP 128，逐 token 选 top-8 | 14 MiB | 1.736 | 16,256 | 10.899 |
| [17](all2allv/token_routing/17_bs256_ep256/README.md) | 扩展 | 聚合 All2Allv | BS 256，EP 256，逐 token 选 top-8 | 14 MiB | 3.487 | 65,260 | 10.962 |
| [18](all2allv/token_routing/18_bs256_ep512/README.md) | 扩展 | 聚合 All2Allv | BS 256，EP 512，逐 token 选 top-8 | 14 MiB | 6.986 | 256,951 | 11.087 |
| [19](all2allv/token_routing/19_bs128_ep128/README.md) | 公开 | 聚合 All2Allv | BS 128，EP 128，逐 token 选 top-8 | 7 MiB | 0.868 | 16,251 | 6.312 |
| [20](all2allv/token_routing/20_bs128_ep256/README.md) | 公开 | 聚合 All2Allv | BS 128，EP 256，逐 token 选 top-8 | 7 MiB | 1.743 | 64,192 | 6.303 |
| [21](all2allv/token_routing/21_bs128_ep512/README.md) | 扩展 | 聚合 All2Allv | BS 128，EP 512，逐 token 选 top-8 | 7 MiB | 3.493 | 226,774 | 6.356 |
| [22](all2allv/token_routing/22_bs64_ep128/README.md) | 扩展 | 聚合 All2Allv | BS 64，EP 128，逐 token 选 top-8 | 3.5 MiB | 0.434 | 15,975 | 3.852 |
| [23](all2allv/token_routing/23_bs64_ep256/README.md) | 扩展 | 聚合 All2Allv | BS 64，EP 256，逐 token 选 top-8 | 3.5 MiB | 0.872 | 56,805 | 4.009 |
| [24](all2allv/token_routing/24_bs64_ep512/README.md) | 公开 | 聚合 All2Allv | BS 64，EP 512，逐 token 选 top-8 | 3.5 MiB | 1.746 | 166,440 | 4.080 |
| [25](mixed/25_1k_kv_4m/README.md) | 扩展 | 混合流量 | 并发 1K，EP 256，KV 读 8 个目标，种子 1 | 56 MiB + 4 MiB | 14.964 | 4,090 | 112.564 |
| [26](mixed/26_1k_kv_1m/README.md) | 公开 | 混合流量 | 并发 1K，EP 256，KV 读 8 个目标，种子 2 | 56 MiB + 1 MiB | 14.224 | 4,090 | 100.322 |
| [27](mixed/27_1k_kv_16k_dsa/README.md) | 扩展 | 混合流量（DSA） | 并发 1K，EP 256，KV 读 8 个目标，种子 3 | 56 MiB + 16 KiB | 13.942 | 4,088 | 105.365 |
| [28](mixed/28_bs32_kv_4m/README.md) | 扩展 | 混合流量 | BS 32，EP 256，KV 读 8 个目标，种子 1 | 1.75 MiB + 4 MiB | 1.436 | 67,329 | 6.631 |
| [29](mixed/29_bs32_kv_1m/README.md) | 公开 | 混合流量 | BS 32，EP 256，KV 读 8 个目标，种子 2 | 1.75 MiB + 1 MiB | 0.686 | 67,307 | 3.387 |
| [30](mixed/30_bs32_kv_16k_dsa/README.md) | 公开 | 混合流量（DSA） | BS 32，EP 256，KV 读 8 个目标，种子 3 | 1.75 MiB + 16 KiB | 0.440 | 67,332 | 2.809 |

## 理论时延

按每个端点 12.8 Tbps 的理想带宽计算。分别统计各节点的总发送、总接收字节数，取所有方向的最大值 B。KV 读取按响应方向统计。表中的理论参考时延为 **B ÷ 1,600,000 + 1.388 µs**，其中固定时延为分发 628 ns、目标执行 480 ns 和完成可见 280 ns 之和。计算假设三段时延不重叠，忽略协议头、传播、转发及争用。该值用于对标，单端口 800G 基线的实测结果会有差异。

## 流量规则

- 01–03 由前 256 个节点向后 256 个节点随机配对发送。04–06 按节点编号模 32 分组，每节点均分给组内其余 15 个节点，不足 1 字节的部分向下取整。
- 07–15 每发送端的 token 共用随机 top-8，按原始分流比例缩量。07–14 每流取原字节数的 1/64，15 取 1/128。12 和 15 均为 2K / EP512，分流来源不同。
- 16–24 每 token 随机选择 8 个专家，每份 7 KiB。将同一发送端到同一目的端的远端数据合并为一条流。EP 专家部署在前 EP 个节点，本地命中不进入网络。01–24 使用种子 0。
- 25–27 的 MoE 流量按原始 64K 分流缩至 1/64。28–30 保留原始 BS256 每个发送端前 32 个 token 的逐 token 流。加号后是每个 KV 发起端的总预算，前 256 个节点向后 256 个节点中的 8 个随机目标均分读取，与 MoE 同阶段启动。27、30 只模拟 DSA 的网络负载。
- 表中预算含本地命中，全网总量按实际流量文件统计。为复现实测配置，分组 All2All 和混合流量保留原有传输通道，未使用的通道不产生流量。参见[生成与导入方法](../../README.md#生成与导入赛题流量)。
