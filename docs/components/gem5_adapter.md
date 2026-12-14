# UBSIM gem5 适配器

使用 gem5 执行 guest 程序，并通过 UBSIM 连接内存和网络仿真器。以下命令在项目根目录执行。

---

## 快速开始 (Quick Start)

### 1. 编译适配器

按照 [组件构建说明](../build_sims.md) 完成核心库构建后执行：

```bash
JOBS=8 bash script/build_sims.sh build gem5_adapter
```

### 2. 检查程序

```bash
test -x sims/gem5/build/X86/gem5.opt
test -x sims/gem5_adapter/bin/gem5_hello
```

### 3. 运行通信测试

完成 NS-3-UB 与 Ramulator2 构建后执行：

```bash
HOSTS_LIST="2" bash benchmark/gem5/all_reduce/build.sh
python3 benchmark/gem5/all_reduce/run.py --hosts 2
```

---

## 构建命令

| 命令 | 操作 |
| --- | --- |
| `JOBS=8 bash script/build_sims.sh build gem5_adapter` | 构建 gem5 和示例 guest 程序 |
| `bash script/build_sims.sh menu` | 交互选择构建组件 |
| `bash script/build_sims.sh help` | 查看构建参数和组件名称 |

使用 `JOBS` 设置编译并行度。

## 启动参数

在联合仿真配置的 `simulators` 字段中设置 gem5 实例：

```json
{
  "gem5-0": {
    "host": "local",
    "binary": "./sims/gem5/build/X86/gem5.opt",
    "args": "--outdir=/tmp/ubsim-gem5-0 ./sims/gem5_adapter/run_ubsim_se.py --binary=./sims/gem5_adapter/bin/gem5_hello --cpu-type=timing",
    "is_master": true
  }
}
```

通过 `--outdir` 指定 gem5 统计输出目录。完整连接配置见 [联合仿真配置](config_manager.md)。

| 参数名 | 默认值 | 说明 |
| --- | --- | --- |
| `--binary` | 必填 | guest 可执行文件路径 |
| `--isa` | `auto` | 指定 `auto`、`x86`、`arm` 或 `riscv` |
| `--num-cores` | `1` | CPU 核心数 |
| `--cpu-freq` | `2GHz` | CPU 频率 |
| `--cpu-type` | `timing` | 指定 `timing`、`atomic` 或 `o3` |
| `--l1i-size` | `32kB` | L1 指令缓存容量 |
| `--l1d-size` | `32kB` | L1 数据缓存容量 |
| `--l2-size` | `2MB` | L2 缓存容量 |
| `--ubsim-port` | `mem-0` | UBSIM 内存端口名称 |
| `--ubsim-source-id` | `0` | 请求源节点编号 |
| `--ubsim-default-target-id` | `1` | 默认目标节点编号 |

将 guest 参数放在 `--` 后，例如：

```text
--binary=/path/to/program -- --count 10
```

## 地址映射参数

| 参数名 | 说明 |
| --- | --- |
| `--ubsim-map-vaddr` | 映射窗口的 guest 虚拟地址 |
| `--ubsim-map-paddr` | 映射窗口的物理地址 |
| `--ubsim-map-size` | 映射窗口大小 |
| `--ubsim-map-uncacheable` | 使用不可缓存映射 |
| `--ubsim-remote-route-base` | 远端路由窗口起始地址 |
| `--ubsim-remote-route-size` | 远端路由窗口大小 |
| `--ubsim-remote-route-target-id` | 窗口目标节点编号 |
| `--ubsim-remote-payload-base` | 远端返回数据窗口起始地址 |
| `--ubsim-remote-payload-size` | 远端返回数据窗口大小 |

运行 benchmark 时，按 [Benchmark 配置说明](../benchmark.md) 设置地址和页大小。

## 回环模式

在 gem5 Python 配置中设置：

```python
system.ubsim_mem = UbsimAdapter(
    port_name=args.ubsim_port,
    range=system.mem_ranges[0],
    enable_loopback=True,
)
```
