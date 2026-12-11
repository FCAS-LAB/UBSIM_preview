# Ramulator2 适配器

本目录包含将 Ramulator2 内存仿真器接入 UBSIM 内存仿真框架的适配器组件。通过该适配器，UBSIM 可以将内存访问请求转发给 Ramulator2 进行精确的内存时序仿真。

## 文件说明

| 文件                      | 说明                              |
|-------------------------|---------------------------------|
| `build.sh`              | 构建自动化脚本，提供一键构建功能            |
| `ramulator2_adapter.cc` | 适配器 C++ 实现                    |
| `ramulator2_adapter.h`  | 适配器 C++ 头文件                   |
| `example_config.yaml`   | Ramulator2 示例配置文件             |
| `fix_hbm3_diff.patch`   | 补丁文件，用于修复兼容性问题             |
| `CMakeLists.txt`        | CMake 构建配置                     |

## 环境依赖



### UBSIM 依赖

确保 UBSIM 项目已正确编译：

```bash
./script/build_and_test.sh
```

构建时会自动从项目根目录查找：
- 头文件：`$ROOT_PATH/src`, `$ROOT_PATH/sims/common`
- 静态库：`$ROOT_PATH/bin/libubsim.a`

## 快速开始

### 步骤 1：一键构建

在项目根目录下执行：

```bash
bash sims/ramulator2_adapter/build.sh
```

`build.sh` 包含以下步骤：
1. **clone_ramulator2**: 从 GitHub 克隆 Ramulator2 仓库并 checkout 到指定版本
2. **sync_adapter_files**: 同步适配器源文件到 Ramulator2 源码树
3. **apply_patch**: 应用补丁文件修复兼容性问题
4. **build_ramulator2**: 编译 Ramulator2 核心库
5. **build_ramulator2_adapter**: 编译 UBSIM 适配器并复制到 bin 目录

### 步骤 2：运行仿真

构建完成后，使用示例配置启动仿真：

```bash
python3 simulate.py -i example/ns3ub-ramulator/ubsim_config.json
```

### 步骤 3：清理构建产物

清理 Ramulator2 构建目录：

```bash
bash sims/ramulator2_adapter/build.sh clean
```

或者手动清理：

```bash
rm -rf sims/ramulator2/build
```

## 配置说明

### 启动参数

Ramulator2 适配器支持以下参数：

| 参数              | 说明                |
|-----------------|-------------------|
| `--config-file` | (必填) 配置文件路径     |
| `--help`        | 显示帮助信息           |
| `-h`            | 显示帮助信息（简写）     |

### 配置文件格式

Ramulator2 使用 YAML 格式的配置文件，示例：

```yaml
Frontend:
  impl: GEM5

MemorySystem:
  impl: GenericDRAM
  clock_ratio: 3

  DRAM:
    impl: DDR4
    org:
      preset: DDR4_8Gb_x8
      channel: 1
      rank: 2
    timing:
      preset: DDR4_2400R

  Controller:
    impl: Generic
    Scheduler:
      impl: FRFCFS
    RefreshManager:
      impl: AllBank
    RowPolicy:
      impl: ClosedRowPolicy
      cap: 4
    plugins:

  AddrMapper:
    impl: RoBaRaCoCh

```



## 常用命令

| 命令                                   | 说明                           |
|--------------------------------------|------------------------------|
| `bash sims/ramulator2_adapter/build.sh` | 一键构建（默认）                    |
| `bash sims/ramulator2_adapter/build.sh build` | 完整构建（克隆、编译、复制）           |
| `bash sims/ramulator2_adapter/build.sh clean` | 清理构建产物                      |