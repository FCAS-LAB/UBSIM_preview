# UB-SIM Analyzer

UB-SIM Analyzer，UBSIM 统计分析模块，用于解析仿真日志、计算性能指标并生成报告。以下命令在项目根目录执行。

---

## 快速开始 (Quick Start)

### 1. 分析最新运行

```bash
python3 analyze.py -r 1000000ps -s all
```

### 2. 指定日志目录

```bash
python3 analyze.py -r 1000000ps -s ns3ub gem5 ramulator \
  -i path/to/run-logs
```

### 3. 查看报告

在终端查看统计结果，在本次日志目录的 `reports/` 下查看 CSV 文件。

---

## 命令行参数

| 参数名 | 类型 | 必填 | 默认值 | 说明 |
| --- | --- | --- | --- | --- |
| `-s`、`--simulator` | String List | 是 | 无 | 选择 `ns3ub`、`gem5`、`ramulator`，或单独使用 `all` |
| `-r`、`--rate` | String | 否 | `1000000ps` | 统计时间窗口 |
| `-i`、`--input-dir` | String | 否 | 日志根目录下的最新运行 | 仿真日志目录 |

默认日志根目录为 `~/UBSIM_Workspace/logs`。设置 `UBSIM_WORKSPACE` 或 `UBSIM_LOG_ROOT` 后，使用对应目录；分析指定运行时通过 `-i` 传入实际路径。

## 添加自定义指标

### 1. 输出统计日志

在仿真器中输出带 `ts` 字段的统计信息，例如：

```cpp
ubsim::LogStatsInfo("memstim", "type=TX op=read reqId={} ts={} len={}",
                    request_id, timestamp, length);
```

结束时输出完成标记：

```cpp
ubsim::LogStatsCompleted("memstim");
```

### 2. 创建指标类

在 `src/core/analyzer/metrics/my_metric.py` 中添加指标：

```python
from decimal import Decimal
from src.core.analyzer.metrics.base_metric import BaseMetric, MetricResult


class RequestCount(BaseMetric):
    def metric_name(self) -> str:
        return "Request Count"

    def metric_unit(self) -> str:
        return "count"

    def supported_simulators(self) -> list[str]:
        return ["ramulator"]

    def metric_value(self, data, start_ts: Decimal, end_ts: Decimal):
        entries = data.get("stats_data", []) if isinstance(data, dict) else data
        count = sum(entry.get("type") == "TX" for entry in entries)
        return [MetricResult(
            name=self.metric_name(),
            value=count,
            unit=self.metric_unit(),
            start_time=f"{start_ts}ps",
            end_time=f"{end_ts}ps",
            sim_id="",
        )]
```

### 3. 运行分析

```bash
python3 analyze.py -s ramulator -i path/to/run-logs
```

在控制台或 CSV 报告中检查新增的指标名称和数值。

## 指标接口

| 方法 | 返回内容 |
| --- | --- |
| `metric_name()` | 指标名称 |
| `metric_unit()` | 指标单位 |
| `supported_simulators()` | 适用的仿真器名称列表 |
| `metric_value(data, start_ts, end_ts)` | `MetricResult` 列表 |

| `MetricResult` 字段 | 填写内容 |
| --- | --- |
| `name` | 指标名称 |
| `value` | 统计值 |
| `unit` | 单位 |
| `start_time`、`end_time` | 统计窗口及时间单位 |
| `sim_id` | 仿真器实例编号 |

## 内置指标

| 指标名称 | 单位 | 仿真器 |
| --- | --- | --- |
| `Memory Bandwidth` | MB/s | ramulator |
| `ns3ub_port_*_tx_bandwidth` | GB/s | ns3ub |
| `ns3ub_port_*_rx_bandwidth` | GB/s | ns3ub |
| `ns3ub_task_*_latency` | us | ns3ub |

## 报告输出

控制台报告按仿真器和时间窗口展示指标。CSV 文件保存于日志目录的 `reports/report_<实例名称>_<时间戳>.csv`，字段格式如下：

```csv
Sim ID,Metric Name,Value,Unit,Start Time,End Time
ramulator-0,Memory Bandwidth,85.5,MB/s,0ps,1000000ps
```
