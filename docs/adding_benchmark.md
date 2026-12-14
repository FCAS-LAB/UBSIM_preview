# UBSIM 自定义 Benchmark

编写独立的通信算法、构建入口和结果校验，使用公共工具生成配置并启动联合仿真。以下操作在项目根目录执行。

---

## 快速开始 (Quick Start)

### 1. 创建测试目录

选择相近的测试作为起点，例如复制 AllReduce：

```bash
cp -r benchmark/gem5/all_reduce benchmark/gem5/my_collective
```

在 `benchmark/gem5/my_collective/` 中维护以下文件：

| 文件 | 操作内容 |
| --- | --- |
| `src/collective_kernel.c` | 编写通信算法 |
| `src/collective_protocol.h` | 设置协议、输出标记和预期结果 |
| `build.sh` | 设置构建输出名称 |
| `run.py` | 设置参数、结果提取和校验公式 |

所有算法、协议、配置和启动代码均放在 `benchmark/gem5/` 下。

### 2. 设置构建入口

将 `build.sh` 设置为：

```bash
#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SUPPORT_ROOT="$ROOT/../common"
OUTPUT_NAME="my_collective"
source "$SUPPORT_ROOT/build_collective.sh"
```

### 3. 设置运行入口

在 `run.py` 中配置导入路径和二进制目录：

```python
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from common.runner import (
    BenchmarkEnvironment, finish, launch, parse_hosts, read_guest_stdout,
)

ENV = BenchmarkEnvironment(
    __file__, "COLLECTIVE_BUILD_ROOT",
    binary_subdir="ubsim/my_collective",
)
```

将运行入口中的 `operation` 设置为 `"my_collective"`，将协议头中的 `COLLECTIVE_LABEL` 设置为 `"MY_COLLECTIVE"`，并为输出目录、日志匹配规则和结果字段使用同一名称。

### 4. 构建并运行

完成算法和校验修改后执行：

```bash
HOSTS_LIST="2" bash benchmark/gem5/my_collective/build.sh
python3 benchmark/gem5/my_collective/run.py --hosts 2
```

检查 `summary.json` 中的 `rc`、`valid` 和各 rank 的结果。

---

## 选择参考测试

| 通信需求 | 参考目录 |
| --- | --- |
| token/expert 分发 | `benchmark/gem5/moe_dispatch` |
| expert 结果回传 | `benchmark/gem5/moe_combine` |
| Ring 交换 | `benchmark/gem5/all_gather` |
| Recursive doubling 归约 | `benchmark/gem5/all_reduce` |
| XOR 配对交换 | `benchmark/gem5/all_to_all` |

创建 MoE 测试时，复制对应目录，并同步调整本地构建参数与运行校验。

## 编写算法与协议

### 1. 定义协议

在本地协议头中设置：

- rank 数量与输入数据格式。
- record 布局、mailbox 地址和页大小。
- phase 标识与完成标记。
- checksum 计算和预期结果。

### 2. 编写 collective 算法

在 `src/collective_kernel.c` 中实现以下入口：

```c
int collective_run(uint64_t rank,
                   const struct collective_transport *transport,
                   struct collective_result *result);
```

使用公共传输接口进行通信：

| 接口或字段 | 用法 |
| --- | --- |
| `transport->send(...)` | 发送指定 phase、item 和 payload |
| `transport->receive(...)` | 接收并校验指定 source、phase 和 item |
| `transport->trace(...)` | 输出阶段标记 |
| `result->sent` | 累计发送记录数 |
| `result->received` | 累计接收记录数 |
| `result->checksum` | 保存最终校验值 |

接口定义见 `benchmark/gem5/common/guest/collective_kernel.h`。沿用 collective 协议时，在本地协议头中配套调整 `COLLECTIVE_LABEL`、`COLLECTIVE_OP_ID` 和预期结果函数。

## 编写结果校验

在本地 `run.py` 中按以下顺序组织运行：

1. 使用 `parse_hosts()` 读取规模。
2. 使用 `ENV.require_binaries()` 检查 rank 二进制。
3. 在 `ENV.work / "artifacts"` 下创建独立 case 目录。
4. 使用 `ENV.build_config()` 生成配置。
5. 使用 `launch()` 启动仿真。
6. 使用 `read_guest_stdout()` 收集 rank 输出。
7. 检查 rank 集合、收发次数、阶段数及 checksum。
8. 使用 `finish()` 保存结果。

| 结果字段 | 类型 | 设置要求 |
| --- | --- | --- |
| `rc` | Integer | 仿真进程返回码 |
| `valid` | Boolean | 所有校验项均通过时设置为 `true` |
| `hosts` | Integer | 本次运行规模 |
| `records` | Array | 各 rank 的结果记录 |

`ENV.work` 默认位于 `~/UBSIM_Workspace/benchmarks/<name>/`。构建和运行使用相同的输出目录设置，详见 [Benchmark 使用说明](benchmark.md)。

## 添加专属配置

根据需要，在 `benchmark/gem5/<name>/config/` 下放置完整配置文件：

| 配置文件 | 用途 |
| --- | --- |
| `ubsim_config_tq.json` | 仿真器与通道配置 |
| `ramulator_config.yaml` | DRAM 模型及控制器配置 |
| `ns3ub_config/network_attribute.txt` | 网络参数 |

例如：

```bash
mkdir -p benchmark/gem5/my_collective/config
cp benchmark/gem5/common/templates/ramulator_config.yaml \
  benchmark/gem5/my_collective/config/ramulator_config.yaml
```

编辑复制后的文件，保持构建与运行使用的地址、页大小和数据布局一致。

## 验证与添加使用说明

先执行 H2/H4，再扩展至 H8/H16/H32，按 [测试操作](testing.md) 检查完整结果。添加对应的构建命令、运行参数和配置示例，并将入口加入 [Benchmark 使用说明](benchmark.md)。
