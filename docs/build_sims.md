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