# 灵衢赛题流量案例

30 个案例默认链接 [512 节点 800G 拓扑](../topoexample/lingqu_512_800g/README.md)。每个目录有独立生成的流量表和传输通道。表中的发送时间是考察参考值，仿真指标为最后一条流的完成时间 Makespan。

仓库内的 CSV 是根据提供的脚本和下表生成的合成输入，使用二进制单位，固定随机种子 0。正式流量中的字节数、端点、EP 映射、随机分布和 DSA 请求细节以原始文件为准。参见 [生成和导入方法](../../README.md#生成与导入赛题流量)。

- 01 的配对双向发送，02–03 沿用附件的一对一单向配对。04–06 每个非本地目的地各收到一条指定大小的流，全部在 phase 0 开始。
- 07–15 及 25–27 的 MoE 部分沿用发送端拆分，按每个发送端的总量 3.5、7 或 14 GiB 不均匀分成 8 份。EP 专家放在前 EP 个节点，只有这些节点发送 MoE 流量。
- 16–24 及 28–30 的 MoE 部分对每个 token 独立随机抽取 8 个不同专家，每次选择计 7 KiB。发往同一目标的字节按发送端合并，发往自身的字节在两种 MoE 模型中均留在本地。
- 25–30 的 KV 流由前 256 个节点向后 256 个节点发起一对一 `MEM_LOAD`，与 MoE 流同在 phase 0。27、30 使用 16 KiB 原生读取近似 DSA 的网络负载，当前模型没有 DSA 设备、队列或卸载时延。

| 编号 | 流量类型 | 配置参数 | 数据量 | 考察点 |
| --- | --- | --- | --- | --- |
| [01](p2p/01_512mb/README.md) | 点对点单流 | 512 节点，1 对 1，单流，两两互打 | 512 MB | 单流发送时间 560 μs，负载均衡、长流量拥塞控制 |
| [02](p2p/02_10mb/README.md) | 点对点单流 | 512 节点，1 对 1，单流 | 10 MB | 单流发送时间 10 μs，负载均衡、突发流量拥塞控制 |
| [03](p2p/03_1mb/README.md) | 点对点单流 | 512 节点，1 对 1，单流 | 1 MB | 单流发送时间 1 μs，静态时延 |
| [04](all2all/04_512mb_per_dst/README.md) | All-to-All | 每个目的节点的数据量相同，每目的地 512 MB | 512 MB | 单流发送时间 500 μs，多流间调度、拥塞控制 |
| [05](all2all/05_10mb_per_dst/README.md) | All-to-All | 每个目的节点的数据量相同，每目的地 10 MB | 10 MB | 单流发送时间 11 μs，多流间调度、拥塞控制 |
| [06](all2all/06_1mb_per_dst/README.md) | All-to-All | 每个目的节点的数据量相同，每目的地 1 MB | 1 MB | 单流发送时间 1 μs，负载均衡、静态时延 |
| [07](all2allv/sender_split/07_64k_ep128/README.md) | All-to-Allv type1（发送端拆分） | 并发 64K（bs × seq），topk=8，EP 128（随机1，1–128），每个发送端拆成 8 份，各份数据量不同 | 3.5 GB | 发送时间 3.5 ms，拥塞控制 |
| [08](all2allv/sender_split/08_64k_ep256/README.md) | All-to-Allv type1（发送端拆分） | 并发 64K（bs × seq），topk=8，EP 256（随机2，1–256），每个发送端拆成 8 份，各份数据量不同 | 3.5 GB | 发送时间 3.5 ms（原表写作 3.5m，单位待核对），拥塞控制 |
| [09](all2allv/sender_split/09_64k_ep512/README.md) | All-to-Allv type1（发送端拆分） | 并发 64K（bs × seq），topk=8，EP 512（随机3，1–512），每个发送端拆成 8 份，各份数据量不同 | 3.5 GB | 发送时间 3.5 ms（原表写作 3.5m，单位待核对），拥塞控制 |
| [10](all2allv/sender_split/10_128k_ep128/README.md) | All-to-Allv type2（发送端拆分） | 并发 128K（bs × seq），topk=8，EP 128（随机1，1–128），每个发送端拆成 8 份，各份数据量不同 | 7 GB | 发送时间 7 ms，拥塞控制 |
| [11](all2allv/sender_split/11_128k_ep256/README.md) | All-to-Allv type2（发送端拆分） | 并发 128K（bs × seq），topk=8，EP 256（随机2，1–256），每个发送端拆成 8 份，各份数据量不同 | 7 GB | 发送时间 7 ms，拥塞控制 |
| [12](all2allv/sender_split/12_128k_ep512/README.md) | All-to-Allv type2（发送端拆分） | 并发 128K（bs × seq），topk=8，EP 512（随机3，1–512），每个发送端拆成 8 份，各份数据量不同 | 7 GB | 发送时间 7 ms，拥塞控制 |
| [13](all2allv/sender_split/13_256k_ep128/README.md) | All-to-Allv type3（发送端拆分） | 并发 256K（bs × seq），topk=8，EP 128（随机1，1–128），每个发送端拆成 8 份，各份数据量不同 | 14 GB | 发送时间 14 ms，拥塞控制 |
| [14](all2allv/sender_split/14_256k_ep256/README.md) | All-to-Allv type3（发送端拆分） | 并发 256K（bs × seq），topk=8，EP 256（随机2，1–256），每个发送端拆成 8 份，各份数据量不同 | 14 GB | 发送时间 14 ms，拥塞控制 |
| [15](all2allv/sender_split/15_256k_ep512/README.md) | All-to-Allv type3（发送端拆分） | 并发 256K（bs × seq），topk=8，EP 512（随机3，1–512），每个发送端拆成 8 份，各份数据量不同 | 14 GB | 发送时间 14 ms，拥塞控制 |
| [16](all2allv/token_routing/16_bs256_ep128/README.md) | All-to-Allv type1（按 token 分发） | bs=256，topk=8，EP 128（随机1），每个 token 随机选 8 份数据 | 14 M | 发送时间 12 μs，负载均衡、拥塞控制 |
| [17](all2allv/token_routing/17_bs256_ep256/README.md) | All-to-Allv type1（按 token 分发） | bs=256，topk=8，EP 256（随机2），每个 token 随机选 8 份数据 | 14 M | 发送时间 12 μs，负载均衡、拥塞控制 |
| [18](all2allv/token_routing/18_bs256_ep512/README.md) | All-to-Allv type1（按 token 分发） | bs=256，topk=8，EP 512（随机3），每个 token 随机选 8 份数据 | 14 M | 发送时间 12 μs，负载均衡、拥塞控制 |
| [19](all2allv/token_routing/19_bs128_ep128/README.md) | All-to-Allv type2（按 token 分发） | bs=128，topk=8，EP 128（随机1），每个 token 随机选 8 份数据 | 7 M | 发送时间 6 μs，负载均衡 |
| [20](all2allv/token_routing/20_bs128_ep256/README.md) | All-to-Allv type2（按 token 分发） | bs=128，topk=8，EP 256（随机2），每个 token 随机选 8 份数据 | 7 M | 发送时间 6 μs，负载均衡 |
| [21](all2allv/token_routing/21_bs128_ep512/README.md) | All-to-Allv type2（按 token 分发） | bs=128，topk=8，EP 512（随机3），每个 token 随机选 8 份数据 | 7 M | 发送时间 6 μs，负载均衡 |
| [22](all2allv/token_routing/22_bs64_ep128/README.md) | All-to-Allv type3（按 token 分发） | bs=64，topk=8，EP 128（随机1），每个 token 随机选 8 份数据 | 3.5 M | 发送时间 3 μs，负载均衡 |
| [23](all2allv/token_routing/23_bs64_ep256/README.md) | All-to-Allv type3（按 token 分发） | bs=64，topk=8，EP 256（随机2），每个 token 随机选 8 份数据 | 3.5 M | 发送时间 3 μs，负载均衡 |
| [24](all2allv/token_routing/24_bs64_ep512/README.md) | All-to-Allv type3（按 token 分发） | bs=64，topk=8，EP 512（随机3），每个 token 随机选 8 份数据 | 3.5 M | 发送时间 3 μs，负载均衡 |
| [25](mixed/25_64k_kv_1g/README.md) | 混合流量 type1 | 并发 64K（bs × seq），topk=8，EP 256（随机1）+ KV cache 读取（1 对 1） | 3.5G + 1G | 大小流混合、多流间调度 |
| [26](mixed/26_64k_kv_512m/README.md) | 混合流量 type1 | 并发 64K（bs × seq），topk=8，EP 256（随机1）+ KV cache 读取（1 对 1） | 3.5G + 512M | 大小流混合、多流间调度 |
| [27](mixed/27_64k_kv_16k_dsa/README.md) | 混合流量 type2 | 并发 64K（bs × seq），topk=8，EP 256（随机1）+ KV cache 读取（1 对 1），DSA | 3.5G + 16K | 大小流混合、多流间调度 |
| [28](mixed/28_bs256_kv_1g/README.md) | 混合流量 type3 | bs=256，topk=8，EP 256（随机1）+ KV cache 读取（1 对 1） | 14M + 1G | 大小流混合、多流间调度 |
| [29](mixed/29_bs256_kv_512m/README.md) | 混合流量 type3 | bs=256，topk=8，EP 256（随机1）+ KV cache 读取（1 对 1） | 14M + 512M | 大小流混合、多流间调度 |
| [30](mixed/30_bs256_kv_16k_dsa/README.md) | 混合流量 type4 | bs=256，topk=8，EP 256（随机1）+ KV cache 读取（1 对 1），DSA | 14M + 16K | 大小流混合、多流间调度 |
