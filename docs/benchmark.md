# UBSIM 联合仿真通信测试

使用 MoE Dispatch、MoE Combine、AllGather、AllReduce 和 All-to-All 进行通信测试。以下命令在项目根目录执行。只使用 NS-3-UB 时，见 [独立运行说明](../benchmark/ns3ub/README.md)。

---

## 快速开始 (Quick Start)

### 1. 准备仿真器

使用 `script/build_and_test.sh` 构建核心库，再使用 `script/build_sims.sh` 构建 gem5、NS-3-UB 和 Ramulator2。操作步骤见 [组件构建说明](build_sims.md)。

### 2. 构建测试程序

以双节点 AllReduce 为例：

```bash
HOSTS_LIST="2" bash benchmark/gem5/all_reduce/build.sh
```

### 3. 运行测试

```bash
python3 benchmark/gem5/all_reduce/run.py --hosts 2
```

### 4. 检查结果

检查终端输出中的 `rc=0`、`valid=true`，并查看对应运行目录中的 `summary.json`。

---

## 选择测试类型

| 测试类型 | 入口目录 | 操作 |
| --- | --- | --- |
| MoE Dispatch | `benchmark/gem5/moe_dispatch` | 按 token/expert 路由分发记录 |
| MoE Combine | `benchmark/gem5/moe_combine` | 将 expert 结果回传至 token 所属 rank |
| AllGather | `benchmark/gem5/all_gather` | 收集各 rank 的数据块 |
| AllReduce | `benchmark/gem5/all_reduce` | 归约各 rank 的数据 |
| All-to-All | `benchmark/gem5/all_to_all` | 交换各源与目的 rank 的数据 |

## 构建多个规模

```bash
HOSTS="2 4 8 16 32" bash benchmark/gem5/moe_dispatch/build.sh
HOSTS="2 4 8 16 32" bash benchmark/gem5/moe_combine/build.sh
HOSTS_LIST="2 4 8 16 32" bash benchmark/gem5/all_gather/build.sh
HOSTS_LIST="2 4 8 16 32" bash benchmark/gem5/all_reduce/build.sh
HOSTS_LIST="2 4 8 16 32" bash benchmark/gem5/all_to_all/build.sh
```

| 参数名 | 适用测试 | 说明 |
| --- | --- | --- |
| `HOSTS` | MoE Dispatch、MoE Combine | 构建规模列表，使用空格分隔 |
| `MOE_HOSTS` | MoE Dispatch、MoE Combine | 未设置 `HOSTS` 时使用的规模列表 |
| `HOSTS_LIST` | AllGather、AllReduce、All-to-All | 构建规模列表，使用空格分隔 |
| `MOE_TOKENS` | MoE | token 数量，默认每个 rank 4 个 |
| `MOE_EXPERTS` | MoE | expert 数量，默认等于 rank 数量 |
| `MOE_MAILBOX_PAGE_SIZE` | MoE | mailbox 页大小，默认 `0x1000` |
| `COLLECTIVE_MAILBOX_PAGE_SIZE` | Collective | 指定 mailbox 页大小 |

规模使用不小于 2 的二次幂。更改 token、expert 数量或页大小时，使用相同参数重新构建后再运行。

## 运行命令

```bash
python3 benchmark/gem5/moe_dispatch/run.py --hosts 4
python3 benchmark/gem5/moe_combine/run.py --hosts 4
python3 benchmark/gem5/all_gather/run.py --hosts 4
python3 benchmark/gem5/all_reduce/run.py --hosts 4
python3 benchmark/gem5/all_to_all/run.py --hosts 4
```

| 参数名 | 类型 | 必填 | 说明 |
| --- | --- | --- | --- |
| `--hosts` | Integer | 是 | 本次运行的 rank 数量，须对应已构建的规模 |

查看入口帮助：

```bash
python3 benchmark/gem5/all_reduce/run.py --help
```

## 输出目录

默认工作目录为 `~/UBSIM_Workspace`。

| 路径 | 内容 |
| --- | --- |
| `benchmarks/<name>/build/` | rank 二进制、自检输出和 SHA-256 清单 |
| `benchmarks/<name>/runtime/` | 仿真器启动脚本 |
| `benchmarks/<name>/artifacts/<case>/` | 运行配置、`run.log` 和 `summary.json` |
| `logs/<run>/` | 各仿真器日志和统计文件 |

路径均相对于工作目录。使用 Compose 时，容器内通过 `/workspace-output` 访问宿主机工作目录。

### 工作目录参数

| 参数名 | 默认值 | 说明 |
| --- | --- | --- |
| `UBSIM_WORKSPACE` | `~/UBSIM_Workspace` | 工作目录 |
| `UBSIM_BENCHMARK_OUTPUT_ROOT` | `$UBSIM_WORKSPACE/benchmarks` | benchmark 输出根目录 |
| `UBSIM_LOG_ROOT` | `$UBSIM_WORKSPACE/logs` | 仿真日志根目录 |
| `MOE_DISPATCH_BUILD_ROOT` | `benchmarks/moe_dispatch/build` | 单独设置 Dispatch 构建输出目录 |
| `MOE_COMBINE_BUILD_ROOT` | `benchmarks/moe_combine/build` | 单独设置 Combine 构建输出目录 |
| `COLLECTIVE_BUILD_ROOT` | `benchmarks/<name>/build` | 单独设置 collective 构建输出目录 |

请使用绝对路径，并在构建和运行时保持一致。表中后三项的默认路径相对于工作目录。

## 自定义运行配置

在 `benchmark/gem5/<name>/config/` 中放置需要使用的模板：

| 文件 | 设置内容 |
| --- | --- |
| `ubsim_config_tq.json` | 仿真器和通道配置 |
| `ramulator_config.yaml` | Ramulator 内存配置 |
| `ns3ub_config/network_attribute.txt` | NS-3-UB 网络参数 |

例如，自定义 AllReduce 的内存配置：

```bash
mkdir -p benchmark/gem5/all_reduce/config
cp benchmark/gem5/common/templates/ramulator_config.yaml \
  benchmark/gem5/all_reduce/config/ramulator_config.yaml
```

编辑复制后的完整配置文件，再运行对应测试。

### 仿真器路径参数

| 参数名 | 说明 |
| --- | --- |
| `UBSIM_BASELINE` | 指定仿真器所在的 UBSIM 根目录，并使用该目录 `example/gem5-ns3ub-ramulator/` 下的模板 |
| `UBSIM_RUNTIME` | 指定包含 `simulate.py` 的目录 |
| `UBSIM_GEM5_BINARY` | 指定 gem5 可执行文件 |
| `UBSIM_GEM5_CONFIG` | 指定 gem5 启动配置脚本 |
| `UBSIM_NS3_BINARY` | 指定 NS-3-UB 可执行文件 |
| `UBSIM_RAMULATOR_BINARY` | 指定 Ramulator2 适配器 |
| `UBSIM_SYNC_INTERVAL_PS` | 指定同步间隔，默认 `10000` ps |
| `UBSIM_GEM5_DEBUG_FLAGS` | 指定 gem5 调试标志 |

批量测试和结果检查见 [测试操作](testing.md)。新增测试类型见 [自定义 Benchmark](adding_benchmark.md)。
