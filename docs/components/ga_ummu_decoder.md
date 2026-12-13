# UBSIM GA 与 UMMU-Decoder

配置全局地址管理和地址转换组件，并连接计算、网络与内存仿真器。以下命令在项目根目录执行。

---

## 快速开始 (Quick Start)

### 1. 编译组件

完成 [环境准备](../env_setup.md) 后执行：

```bash
bash script/build_sims.sh build global_address ummu_decoder
```

### 2. 查看启动参数

```bash
bin/global_address --help
bin/ummu_decoder --help
```

### 3. 运行配置

按下方参数填写联合仿真 JSON，然后指定配置文件启动：

```bash
python3 simulate.py -i path/to/config.json
```

---

## GA 参数

| 参数名 | 默认值 | 说明 |
| --- | --- | --- |
| `--nodes` | `2` | 节点数量 |
| `--capacity` | `1GB` | 每个节点的容量，输入单位为 Byte |
| `--threshold` | `0.8` | 内存使用率阈值 |
| `--latency` | `1000` | 访问延迟，单位 ps |

在 `simulators` 中添加 GA 实例：

```json
{
  "ga-0": {
    "host": "local",
    "binary": "./bin/global_address",
    "args": "--nodes=2 --capacity=1073741824 --threshold=0.8"
  }
}
```

## UMMU-Decoder 参数

| 参数名 | 默认值 | 说明 |
| --- | --- | --- |
| `--node-id` | `0` | 节点编号 |

在 `simulators` 中添加实例：

```json
{
  "ummu-0": {
    "host": "local",
    "binary": "./bin/ummu_decoder",
    "args": "--node-id=0"
  }
}
```

## 端口连接

| UMMU-Decoder 端口 | 连接对象 |
| --- | --- |
| `0` | gem5 |
| `1` | GA |
| `2` | 本地内存仿真器 |
| `3` | NS-3-UB |

单节点的连接设置示例：

```json
{
  "connections": [
    ["gem5-0", 0, "ummu-0", 0],
    ["ummu-0", 1, "ga-0", 0, {"sync_mode": "disabled"}],
    ["ummu-0", 2, "ramulator-0", 0],
    ["ummu-0", 3, "ns3ub-0", 0]
  ]
}
```

扩展节点时，设置对应的 `--node-id`，并连接 GA 和网络实例的相应端口。完整字段说明见 [联合仿真配置](config_manager.md)。
