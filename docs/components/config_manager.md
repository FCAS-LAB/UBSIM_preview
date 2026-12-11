# UB-SIM Configuration Manager

UB-SIM Config Manager，旨在将简化版拓扑定义 (`topology.json`)，自动编译并转换为下游组件所需的标准全量系统配置 (`ubsim_config.json`)。

---

## 快速开始 (Quick Start)

### 1. 命令行工具 (`cli.py`)
工具提供了交互式与静默式两种执行方式：

```bash
# 交互模式：引导输入配置路径
python3 simulate.py
```

---

## 配置文件详解 (`topology.json`)

配置文件为标准 JSON 格式，主要分为四部分：`global_defaults`, `hosts`, `simulators`, `connections`。

### 1. 全局默认配置 (`global_defaults`)

定义仿真通道的默认参数及主机的默认 SSH 凭证。如果在具体连接中未覆盖，将使用此处的默认值。

| 字段名 | 类型 | 说明 | 示例 |
| --- | --- | --- | --- |
| `username` | String | 物理机的默认 SSH 用户名 | `"root"` |
| `password` | String | 物理机的默认 SSH 密码 | `"root"` |
| `queue_entry_bytes` | Int | 队列条目大小 (Bytes) | `2048` |
| `queue_entries` | Int | 队列深度 | `8192` |
| `link_latency` | Int | **链路延迟** (ps) | `500000` |
| `sync_interval` | Int | 同步间隔 (ps) | `500000` |
| `sync_mode` | String | 同步模式 | `"required"` |
| `log_to_console` | Bool | 全局日志开关 | `false` |
| `socket_tmp_dir` | String | socket文件存放目录（默认存放在/tmp/ubsim-socket下） | `./sock_tmp` |

### 2. 主机列表 (`hosts`)

定义仿真器将要运行的物理节点 IP。使用别名（Alias）进行管理。

* **注意：** 工具会对 IP 格式进行严格校验，并对重复 IP 发出警告。
* 若希望通过本地启动，那么配置ip为空即可

```json
"hosts": {
    "node_A": {
      "ip": "10.175.40.123",
      "username": "root",
      "password": "pass"
    },
    "local": {
      "ip": ""
    }
  }

```

### 3. 仿真器实例 (`simulators`)

定义拓扑中的每一个仿真组件及其运行环境。

| 字段名 | 类型     | 必填 | 说明 |
| --- |--------| --- | --- |
| `host` | String | **是** | 引用 `hosts` 中的别名。 |
| `binary` | String | **是** | 仿真器二进制文件的执行路径。 |
| `args` | String | 否 | 启动仿真器的命令行参数。 |
| `is_master` | Bool   | 否 | 标记该节点为主控节点（Master）。默认为 `false`。 |
| `log_to_console` | Bool   | 否 | 覆盖全局设置，单独控制该实例的日志输出。 |
| `env` | String | 否 | **自定义环境变量**（详见下方说明）。 |

**环境变量 (`env`) 配置规范：**

* **Key 的约束**：不能为空。
* **保留字**：严禁手动配置 `UBSIM_PORTS`，该变量由系统根据拓扑自动生成。
* **拼接逻辑**：编译后，所有环境变量将被扁平化为 `KEY1=VAL1:KEY2=VAL2` 的字符串格式下发。

**示例：**

```json
"gem5-0": {
  "host": "node_A",
  "binary": "/bin/gem5",
  "is_master": true,
  "env": "DEBUG_LEVEL=3:LOG_PATH=/tmp/gem5_logs"
}

```

### 4. 拓扑连接 (`connections`)

定义仿真器之间的点对点连线。这是一个二维数组。
**格式：** `[ "组件A", 端口A, "组件B", 端口B, {可选覆盖参数} ]`

* **组件A / 组件B**: `simulators` 中定义的名称。
* **端口A / 端口B**: 必须是**非负整数**。系统将自动生成如 `mem-{端口号}` 的端点标识。
* **覆盖参数**: (可选) 用于覆盖该条特定链路的电气参数（如单独设置 `link_latency`）。

**配置示例：**

```json
"connections": [
  // 基础连接：gem5 的 0 号端口 连接 ns3 的 8 号端口
  ["gem5-0", 0, "ns3-ub-0", 8],
  
  // 覆盖参数：连接并在该链路上将延迟设置为 1000ps
  ["ns3-ub-0", 0, "ga", 0, {"link_latency": 1000}]
]

```
