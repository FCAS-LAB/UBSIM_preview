# UBSIM 联合仿真配置

设置仿真器、主机和端口连接，使用 `simulate.py` 启动联合仿真。以下命令在项目根目录执行。

---

## 快速开始 (Quick Start)

### 1. 准备配置文件

将联合仿真配置保存为 JSON 文件，填写 `global_defaults`、`hosts`、`simulators` 和 `connections`。

以下示例连接 gem5 与 basicmem：

```json
{
  "global_defaults": {
    "queue_entry_bytes": 1024,
    "queue_entries": 8192,
    "link_latency": 10000,
    "sync_interval": 10000,
    "sync_mode": "required",
    "log_to_console": false
  },
  "hosts": {
    "local": {"ip": ""}
  },
  "simulators": {
    "gem5-0": {
      "host": "local",
      "binary": "./sims/gem5/build/X86/gem5.opt",
      "args": "--outdir=/tmp/ubsim-gem5-0 ./sims/gem5_adapter/run_ubsim_se.py --binary=./sims/gem5_adapter/bin/gem5_hello",
      "is_master": true
    },
    "basicmem-0": {
      "host": "local",
      "binary": "./bin/basicmem",
      "args": ""
    }
  },
  "connections": [
    ["gem5-0", 0, "basicmem-0", 0]
  ]
}
```

### 2. 启动仿真

构建配置中引用的程序后，指定 JSON 文件路径：

```bash
python3 simulate.py -i path/to/config.json
```

### 3. 查看输出

根据终端中的 `Log directory:` 打开本次日志目录。统计分析操作见 [日志分析](../analyze.md)。

---

## 启动参数

| 参数名 | 类型 | 必填 | 说明 |
| --- | --- | --- | --- |
| `-i`、`--input` | String | 否 | 联合仿真 JSON 配置路径；省略时按交互提示输入 |

## 设置全局参数

在 `global_defaults` 中设置：

| 字段 | 类型 | 说明 |
| --- | --- | --- |
| `queue_entry_bytes` | Integer | 消息缓冲容量，单位 Byte |
| `queue_entries` | Integer | 队列条目数 |
| `link_latency` | Integer | 链路延迟，单位 ps |
| `sync_interval` | Integer | 同步间隔，单位 ps |
| `sync_mode` | String | 使用 `required` 或 `disabled` |
| `log_to_console` | Boolean | 向终端输出仿真器日志 |
| `socket_tmp_dir` | String | 临时 socket 目录 |
| `host_port` | Integer | SSH 端口 |
| `username` | String | SSH 用户名 |
| `password` | String | SSH 密码 |

使用 `required` 时，将 `link_latency` 设置为不小于 `sync_interval`。

## 设置主机

本地运行时将 `ip` 设置为空字符串。远端运行时填写 IP 和 SSH 凭据：

```json
{
  "hosts": {
    "local": {"ip": ""},
    "node_A": {
      "ip": "192.0.2.10",
      "username": "user",
      "password": "password"
    }
  }
}
```

## 设置仿真器

在 `simulators` 中以唯一名称添加实例：

| 字段 | 类型 | 必填 | 说明 |
| --- | --- | --- | --- |
| `host` | String | 是 | 引用 `hosts` 中的主机名称 |
| `binary` | String | 是 | 可执行文件路径 |
| `args` | String | 否 | 命令行参数 |
| `is_master` | Boolean | 否 | 设置为 `true`，将该实例列入完成等待范围 |
| `log_to_console` | Boolean | 否 | 设置该实例的终端日志输出 |
| `env` | Object | 否 | 自定义环境变量 |

配置自定义环境变量：

```json
{
  "env": {
    "DEBUG_LEVEL": "3",
    "LOG_PATH": "/tmp/ubsim-component"
  }
}
```

环境变量名使用非空字符串，值使用非空内容；`UBSIM_PORTS` 由启动器设置，请在 `env` 中填写其他变量。

## 设置端口连接

每条连接使用以下顺序：

```text
[组件A名称, 端口A索引, 组件B名称, 端口B索引, 可选链路参数]
```

使用非负整数指定端口索引。示例：

```json
{
  "connections": [
    ["gem5-0", 0, "ns3ub-0", 2],
    ["ramulator-0", 0, "ns3ub-0", 0, {"link_latency": 20000}]
  ]
}
```

各组件名称须与 `simulators` 中的实例对应。按需在第五项设置该链路的参数。
