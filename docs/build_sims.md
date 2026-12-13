# UBSIM 组件构建

编译 UBSIM 核心库、内置组件以及 gem5、NS-3-UB、Ramulator2 适配器。以下命令在项目根目录执行。

---

## 快速开始 (Quick Start)

### 1. 初始化子模块

```bash
git submodule update --init --recursive
```

### 2. 编译核心库、内置组件并运行单元测试

```bash
bash script/build_and_test.sh
```

确认脚本返回 0，且 CTest 输出 `100% tests passed`。测试范围与结果检查见 [测试操作](testing.md#核心库构建与测试)。

### 3. 编译外部仿真器

```bash
JOBS=8 bash script/build_sims.sh build ramulator2_adapter ns3ub_adapter gem5_adapter
```

### 4. 检查构建产物

```bash
test -f bin/libubsim.a
test -x bin/ramulator2_adapter
test -x sims/ns-3-ub/build/scratch/ns3.44-ub-ubsim-host-default
test -x sims/gem5/build/X86/gem5.opt
```

完成后，按照 [Benchmark 使用说明](benchmark.md) 构建和运行测试。

---

## 统一构建命令

先执行 `bash script/build_and_test.sh` 构建核心库、内置组件并运行单元测试，再选择需要构建的仿真器：

```bash
# 编译单个组件
bash script/build_sims.sh build basicmem

# 编译多个组件
bash script/build_sims.sh build ummu_decoder global_address

# 编译全部组件
bash script/build_sims.sh build all

# 编译单个外部仿真器
JOBS=8 bash script/build_sims.sh build gem5_adapter

# 编译多个外部仿真器
JOBS=8 bash script/build_sims.sh build ramulator2_adapter ns3ub_adapter gem5_adapter

# 打开交互菜单
bash script/build_sims.sh menu

# 查看帮助
bash script/build_sims.sh help
```

交互菜单中，输入组件编号选择构建目标，输入 `a` 构建全部组件，输入 `q` 退出。

| 组件名称 | 输出程序 |
| --- | --- |
| `ummu_decoder` | `bin/ummu_decoder` |
| `global_address` | `bin/global_address` |
| `basicmem` | `bin/basicmem` |
| `memstim` | `bin/memstim` |
| `ramulator2_adapter` | `bin/ramulator2_adapter` |
| `ns3ub_adapter` | `sims/ns-3-ub/build/scratch/ns3.44-ub-ubsim-host-default` |
| `gem5_adapter` | `sims/gem5/build/X86/gem5.opt` |

## 构建参数

| 参数名 | 默认值 | 说明 |
| --- | --- | --- |
| `JOBS` | `nproc` 输出值 | gem5、Ramulator2 编译并行度 |
| `UBSIM_LOG_ROOT` | `$UBSIM_WORKSPACE/logs` | 统一构建脚本的日志根目录 |

请根据可用 CPU 和内存设置编译并行度。

## 子模块版本核对

```bash
git -C sims/gem5 rev-parse HEAD
git -C sims/ns-3-ub rev-parse HEAD
git -C sims/ramulator2 rev-parse HEAD
```

将输出与下表核对：

| 子模块路径 | 提交 |
| --- | --- |
| `sims/gem5` | `b9da2bfe1e21f6efa2730edd4e80e58c5d965458` |
| `sims/ns-3-ub` | `6c22f20731bb7b0c82f817223c84a69017dd1945` |
| `sims/ramulator2` | `5e58d25f1a6efbbe6a4dceb42025d4af43fc75c6` |

NS-3-UB 构建后，可继续核对 tools 子模块：

```bash
git -C sims/ns-3-ub/scratch/ns-3-ub-tools rev-parse HEAD
```

对应提交为 `b8667a65b71fd33b948a160226db93d130d2201d`。

## 重新构建

修改核心库后执行：

```bash
bash script/build_and_test.sh
```

修改指定适配器后，重新构建对应组件：

```bash
JOBS=8 bash script/build_sims.sh build gem5_adapter
JOBS=8 bash script/build_sims.sh build ramulator2_adapter
bash script/build_sims.sh build ns3ub_adapter
```

## 查看构建日志

使用统一构建脚本后，在 `~/UBSIM_Workspace/logs/build_时间戳/` 下查看对应组件的 `.log` 文件。设置 `UBSIM_WORKSPACE` 或 `UBSIM_LOG_ROOT` 后，使用设置后的实际路径。
