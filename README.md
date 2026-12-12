# UBSIM_Preview

UBSIM_Preview 是一个独立的 UBSIM TQ 预览库，保留一阶段的 10 个 benchmark 和大规模参数化入口。

## 范围

- 5 个计算型 benchmark，弱扩展支持 H32。
- 5 个通信型 benchmark，多 round 支持 H128。
- TQ 是唯一同步模式，OD 和 SST 不属于本库。
- 当前阶段保持可运行结构，后续再进行模块重构。

## 目录

- `benchmark/` 通信型 H128 入口和运行器。
- `benchmarks/compute_weak_h32_20261123/` 计算型 H32 入口。
- `benchmark/collectives/`、`benchmark/runtime/` 通信型多 round 用例。
- `sims/` gem5、NS-3-UB、Ramulator2 和 UBSIM 适配器源码。
- `example/` 配置模板。
- `docs/` 构建说明。

## 快速开始

完整环境需要 Ubuntu、GCC、Python、gem5、NS-3-UB 和 Ramulator2。

```bash
./script/build_sims.sh
HOSTS="4 8 16 32 64 128" bash benchmark/collectives/build_collective_scale.sh
HOSTS="4 8 16 32 64 128" bash benchmark/build_scale.sh
HOSTS="4 8 16 32 64 128" bash benchmark/build_combine_scale.sh
```

计算型 benchmark 的运行说明见 `benchmarks/compute_weak_h32_20261123`。

## 复现记录

每次实验记录 Git commit、H、TQ、round 数、组件版本和运行环境。H128 需要足够的文件描述符限制以及匹配的 gem5、NS-3-UB 和 Ramulator2 运行时。
