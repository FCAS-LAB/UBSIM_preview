# UBSIM benchmark 入口

## 规模基线

- 计算型 benchmark 位于 `benchmarks/compute_weak_h32_20261123`，使用 `HOSTS` 派生规模，五个算子保持每节点计算负载不变，正式扩展到 H32。
- 通信型 UBSIM benchmark 的正式扩展入口位于 `benchmark/`。MoE Dispatch/Combine 使用 `HOSTS` 或 `MOE_HOSTS`，Collective 使用 `HOSTS` 或 `COLLECTIVE_HOSTS`，默认构建范围扩展到 H128。
- 通信型的 H² mailbox、page size、event alias、receive-wait、ns-3 全互连拓扑和 gem5 rank 参数均从 H 派生。H 大于 64 时默认使用 `page % target_count` 派生 route target，避免传递 H² route table。

常用构建命令如下。

```bash
HOSTS="4 8 16 32" bash benchmark/build_scale.sh
HOSTS="4 8 16 32" bash benchmark/build_combine_scale.sh
HOSTS="4 8 16 32 64 128" bash benchmark/collectives/build_collective_scale.sh
```

运行时使用 `--hosts 32` 或 `--hosts 128`。H128 运行需要匹配的 gem5/UBSIM/NS-3 运行时、retry-fix Ramulator adapter，以及足够的文件描述符限制。

## 相关实现位置

- benchmark 参数派生：`benchmark/scale_config.py`
- MoE 构建：`benchmark/build_scale.sh`、`benchmark/build_combine_scale.sh`
- MoE 运行和 route/map 配置：`benchmark/run_ubsim_scale.py`、`benchmark/run_ubsim_combine_scale.py`
- MoE 协议和 H² mailbox：`benchmark/src/moe_dispatch_protocol.h`、`benchmark/src/moe_combine_protocol.h`
- Collective 构建：`benchmark/collectives/build_collective_scale.sh`
- Collective 运行：`benchmark/collectives/run_ubsim_collective_scale.py`
- gem5 route 派生：`sims/gem5_adapter/UbsimAdapter.py`、`sims/gem5_adapter/ubsim_adapter.cc`、`sims/gem5_adapter/run_ubsim_se.py`
- H16 到 H128 扩展记录：`benchmarks/LARGE_SCALE_LOCATIONS.md`

仓库中不再保留 SST benchmark。`benchmarks/communication_rounds` 下的多轮 UBSIM 源码作为一阶段 TQ 版本保留，SST 构建、运行器和源码已移除。
