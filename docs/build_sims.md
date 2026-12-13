# UBSIM Sim 组件编译指南

本文档介绍如何编译 UBSIM 项目中的 Sim 组件。

## 概述

UBSIM Sim 组件包括以下模块：

| 组件 | 说明 | 依赖 |
|------|------|------|
| `ummu_decoder` | 统一内存管理单元解码器 | 无 |
| `global_address` | 全局地址适配器 | 无 |
| `basicmem` | 基础内存模拟器 | 无 |
| `memstim` | 内存激励生成器 | 无 |
| `ns3ub_adapter` | NS3-UB 适配器 | 无 |
| `ramulator2_adapter` | Ramulator2 适配器 | 无 |
| `gem5_adapter` | Gem5 适配器 | 无 |

## 外部仿真器组件（子模块）

`gem5_adapter`、`ns3ub_adapter`、`ramulator2_adapter` 编译时需要对应的仿真器源码。这三个组件以 git submodule 固定在**已验证的版本**上，各组件 `build.sh` 会在源码上自动打适配器补丁，因此**不要随意更换版本**：

| 组件 | 版本 | 固定 commit | 子模块路径 | 补丁文件 |
| --- | --- | --- | --- | --- |
| gem5 | v24.1.0.3 | `b9da2bfe1e21f6efa2730edd4e80e58c5d965458` | `sims/gem5` | `sims/gem5_adapter/gem5_adapter.patch` |
| NS-3-UB | v1.0.0（基于 ns-3.44） | `6c22f20731bb7b0c82f817223c84a69017dd1945` | `sims/ns-3-ub` | `sims/ns3ub_adapter/ns3ub.patch`、`ns3ub-tools.patch` |
| Ramulator2 | 2.0（V2.0a） | `5e58d25f1a6efbbe6a4dceb42025d4af43fc75c6` | `sims/ramulator2` | `sims/ramulator2_adapter/*.patch` |

### 初始化子模块

```bash
# 克隆时直接带子模块
git clone --recursive <repo-url>

# 已经 clone 过或子模块目录为空时
git submodule update --init --recursive
```

> NS-3-UB 还内嵌了 `scratch/ns-3-ub-tools`，必须使用 `--recursive`；`ns3ub_adapter/build.sh` 会把该子模块切到固定 commit `b8667a65b71fd33b948a160226db93d130d2201d`。

### gem5 国内镜像

Gem5 官方仓库访问较慢时可临时切换镜像（`v24.1.0.3` 的 commit 与官方完全一致）：

```bash
git config submodule.sims/gem5.url https://gitee.com/mirrors/gem5.git
git submodule update --init --recursive
```

### 版本校验

各组件目录的 `.git` 中可核对实际版本：

```bash
git -C sims/gem5 describe --tags --always     # 期望 v24.1.0.3-0-gb9da2bf
git -C sims/ns-3-ub describe --tags --always  # 期望 v1.0.0
git -C sims/ramulator2 rev-parse HEAD         # 期望 5e58d25f1a6efbbe6a4dceb42025d4af43fc75c6
```

## 编译方式

### 方式一：使用统一编译脚本（推荐）

统一编译脚本位于 `script/build_sims.sh`，支持交互式菜单和命令行参数。

#### 交互式菜单

```bash
./script/build_sims.sh
```

默认启动交互式菜单，可以：
- 输入编号选择组件（多个用空格分隔）
- 输入 `a` 编译全部
- 输入 `q` 退出

#### 命令行编译

```bash
# 编译单个组件
./script/build_sims.sh build ummu_decoder

# 编译多个组件
./script/build_sims.sh build ummu_decoder global_address

# 编译全部组件
./script/build_sims.sh build all

# 显示帮助
./script/build_sims.sh help
```

### 方式二：使用各组件独立编译脚本

每个组件目录下都有独立的 `build.sh` 脚本：

```bash
# 编译 ummu_decoder
./sims/ummu_decoder/build.sh

# 编译 global_address
./sims/global_address/build.sh

# 编译 basicmem
./sims/basicmem/build.sh

# 编译 memstim
./sims/memstim/build.sh

# 编译 ramulator2_adapter
./sims/ramulator2_adapter/build.sh
```

各脚本支持相同的命令：
- `build` - 配置并编译（默认）
- `clean` - 清理构建目录
- `rebuild` - 清理后重新编译
- `help` - 显示帮助

## 编译产物

编译产物默认输出到 `bin/` 目录，部分组件输出在`sims/`目录下(例如gem5, ns-3-ub)：

```
bin/
├── ummu_decoder
├── global_address
├── basicmem
├── memstim
├── ramulator2_adapter
└── libubsim.a
```

## 编译日志

每次编译的日志文件存放在 `logs/build_YYYYMMDD_HHMMSS/` 目录下，按组件名命名：

```
logs/
├── build_20260421_110000/
│   ├── ummu_decoder.log
│   ├── global_address.log
│   ├── basicmem.log
│   └── memstim.log
├── build_20260420_150000/
│   ├── ummu_decoder.log
│   └── global_address.log
```

日志目录在首次编译时自动创建，包含时间戳便于追溯历史编译记录。

## 依赖要求

编译前请确保已安装所有依赖。详细安装说明请参考 [环境配置指南](./env_setup.md#安装依赖包)。
