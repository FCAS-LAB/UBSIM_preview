# UBSIM Ramulator2 适配器

使用 Ramulator2 设置 DRAM 类型、控制器和地址映射，并接收 UBSIM 内存访问请求。以下命令在项目根目录执行。

---

## 快速开始 (Quick Start)

### 1. 编译适配器

完成 [核心库构建](../build_sims.md) 后执行：

```bash
JOBS=8 bash script/build_sims.sh build ramulator2_adapter
```

### 2. 检查程序

```bash
test -x bin/ramulator2_adapter
bin/ramulator2_adapter --help
```

### 3. 运行通信测试

完成 gem5 和 NS-3-UB 构建后执行：

```bash
HOSTS_LIST="2" bash benchmark/gem5/all_reduce/build.sh
python3 benchmark/gem5/all_reduce/run.py --hosts 2
```

---

## 启动参数

在联合仿真配置的 `simulators` 字段中设置：

```json
{
  "ramulator-0": {
    "host": "local",
    "binary": "./bin/ramulator2_adapter",
    "args": "--config-file ./sims/ramulator2_adapter/example_config.yaml --ports mem-0,mem-1"
  }
}
```

| 参数名 | 默认值 | 说明 |
| --- | --- | --- |
| `--config-file` | 必填 | Ramulator YAML 配置路径 |
| `--ports` | `mem-0` | 服务端口名称，多个端口使用逗号分隔 |
| `--help`、`-h` | 无 | 显示帮助 |

将 `--ports` 中的端口与 [连接配置](config_manager.md#设置端口连接) 中的索引一一对应。

## 内存配置

按以下格式设置 YAML 文件：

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
  AddrMapper:
    impl: RoBaRaCoCh
```

| 配置项 | 设置内容 |
| --- | --- |
| `DRAM.impl` | DRAM 类型 |
| `DRAM.org` | 容量组织、channel 数和 rank 数 |
| `DRAM.timing` | DRAM 时序参数 |
| `Controller.Scheduler` | 调度器 |
| `Controller.RefreshManager` | 刷新方式 |
| `Controller.RowPolicy` | 行策略 |
| `AddrMapper` | 地址映射方式 |

自定义 benchmark 的内存参数时，将完整 YAML 文件放入 `benchmark/gem5/<name>/config/ramulator_config.yaml`，再运行对应入口。

## 重新构建

```bash
JOBS=8 bash script/build_sims.sh build ramulator2_adapter
```
