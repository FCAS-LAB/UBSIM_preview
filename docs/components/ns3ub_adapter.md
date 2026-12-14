# UBSIM NS-3-UB 适配器

独立运行方式见 [NS-3-UB Benchmark](../../benchmark/ns3ub/README.md)。

使用 NS-3-UB 配置网络节点、链路和路由，并连接 gem5 与内存仿真器。以下命令在项目根目录执行。

---

## 快速开始 (Quick Start)

### 1. 编译适配器

完成 [核心库构建](../build_sims.md) 后执行：

```bash
bash script/build_sims.sh build ns3ub_adapter
```

使用 Docker 时，按照 [启动开发容器](../build_docker_usage.md#2-启动开发容器) 中的用户参数启动容器。

### 2. 检查程序

```bash
test -x sims/ns-3-ub/build/scratch/ns3.44-ub-ubsim-host-default
```

### 3. 运行通信测试

完成 gem5 和 Ramulator2 构建后执行：

```bash
HOSTS_LIST="2" bash benchmark/gem5/all_reduce/build.sh
python3 benchmark/gem5/all_reduce/run.py --hosts 2
```

---

## 设置网络配置

准备以下文件，并将配置目录作为 NS-3-UB 的启动参数：

| 文件名 | 配置内容 |
| --- | --- |
| `node.csv` | 节点编号、类型和端口数 |
| `topology.csv` | 链路端口、带宽和延迟 |
| `routing_table.csv` | 目的节点与出口路由 |
| `transport_channel.csv` | 传输通道和优先级 |
| `traffic.csv` | 流量任务 |
| `network_attribute.txt` | 网络组件属性 |

在联合仿真配置的 `simulators` 字段中设置：

```json
{
  "ns3ub-0": {
    "host": "local",
    "binary": "./sims/ns-3-ub/build/scratch/ns3.44-ub-ubsim-host-default",
    "args": "example/gem5-ns3ub-ramulator/ns3ub_config",
    "log_to_console": true
  }
}
```

运行 benchmark 时，使用 [Benchmark 专属配置](../benchmark.md#自定义运行配置) 设置网络参数。

## 设置端口连接

对于 N 个网络节点，按下表填写 `connections`：

| NS-3-UB 端口范围 | 连接目标 |
| --- | --- |
| `0` 至 `N-1` | 各节点对应的内存端口 |
| `N` 至 `2N-1` | 各节点对应的 gem5 端口 |

双节点、单 Ramulator 实例的连接示例：

```json
{
  "connections": [
    ["ramulator-0", 0, "ns3ub-0", 0],
    ["ramulator-0", 1, "ns3ub-0", 1],
    ["gem5-0", 0, "ns3ub-0", 2],
    ["gem5-1", 0, "ns3ub-0", 3]
  ]
}
```

在 Ramulator 实例的启动参数中设置 `--ports mem-0,mem-1`。完整配置字段见 [联合仿真配置](config_manager.md)。
