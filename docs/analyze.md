# UB-SIM Analyzer

UB-SIM Analyzer，UBSIM 统计分析模块，负责解析仿真日志、计算性能指标并生成多种格式的报告。

---

## 快速开始 (Quick Start)

### 1. 命令行工具

使用 analyzer 模块进行日志分析：

```bash
# 基本用法
python analyze.py -r 1000000ps -s ns3ub gem5 ramulator [-i 日志目录]

```

### 2. 命令行参数说明

| 参数名              | 类型 | 必填 | 默认值 | 说明 |
|------------------| --- | --- | --- | --- |
| `-s --simulator` | String | **是** | - | 要分析的仿真器名称（支持多个，用空格分隔），可用 "all" 分析所有仿真器 |
| `-r --rate`      | String | 否 | 1000000ps | 统计时间窗口大小 |
| `-i --input-dir` | String | 否 | logs 下最新目录 | 日志文件目录 |

---

## 工作原理

### 1. 模块架构

Analyzer 模块主要由以下组件构成：

| 组件 | 文件路径 | 说明 |
| --- | --- | --- |
| `Analyzer` | `src/core/analyzer/analyzer.py` | 主协调器，负责解析日志、计算指标、生成报告 |
| `ParserRegistry` | `src/core/analyzer/parsers/registry.py` | Parser 注册中心，支持按组件名称获取 Parser 实例 |
| `BaseParser` | `src/core/analyzer/parsers/base_parser.py` | Parser 基类，定义解析器接口 |
| `Ns3ubParser` | `src/core/analyzer/parsers/ns3ub_parser.py` | ns3ub 网络仿真器解析器 |
| `Gem5Parser` | `src/core/analyzer/parsers/gem5_parser.py` | gem5 CPU仿真器解析器 |
| `RamulatorParser` | `src/core/analyzer/parsers/ramulator_parser.py` | Ramulator 内存仿真器解析器 |
| `StatsLogParser` | `src/core/analyzer/parsers/stats_log_parser.py` | 通用 stats 日志解析器，支持增量读取 |
| `MetricsEngine` | `src/core/analyzer/metrics_engine.py` | 指标计算引擎，自动发现并加载所有注册的指标 |
| `ReportsEngine` | `src/core/analyzer/reports_engine.py` | 报告生成引擎，支持多种输出格式 |
| `BaseMetric` | `src/core/analyzer/metrics/base_metric.py` | 指标基类，所有自定义指标需继承此类 |

### 2. 数据流

```
日志文件 (stats.log + 组件日志)
       ↓
   Parser (根据仿真器类型选择对应 Parser)
       ├→ StatsLogParser (解析通用 stats 日志)
       └→ ComponentParser (解析组件特有日志)
       ↓
   MetricsEngine (计算各类性能指标)
       ↓
   ReportsEngine (生成控制台/CSV 报告)
       ↓
   输出报告
```

### 3. Parser 组件说明

UBSIM 支持组件化 Parser 架构：

| Parser | 支持的仿真器 | 说明 |
| --- | --- | --- |
| `Ns3ubParser` | ns3ub | 解析网络仿真器的 stats、port_trace、packet_trace 数据 |
| `Gem5Parser` | gem5 | 解析 gem5 仿真器的 stats 数据 |
| `RamulatorParser` | ramulator | 解析 Ramulator 内存仿真器的 stats 数据 |

每个 Parser 实现以下方法：
- `parse_realtime(start_ts, end_ts)`: 流式解析指定时间范围内的实时数据
- `parse_final()`: 解析仿真结束后的最终指标

---

## 开发者如何注册指标

UBSIM 采用插件化的指标扩展机制，开发者可以通过继承 `BaseMetric` 基类来注册自定义指标。

### 1. 确保仿真器已打印 statistics 信息

使用 `ubsim::LogStatsInfo` 打印，格式为 key=value 形式，例如：
```cpp
ubsim::LogStatsInfo("memstim", "type=RX op=read_resp reqId={} ts={} len={}", ...);
```

必须包含 `ts=` 字段表示当前仿真器时间。

仿真器结束时打印：
```cpp
ubsim::LogStatsCompleted("memstim");
```

### 2. 创建自定义指标类

在 `src/core/analyzer/metrics/` 目录下创建新的指标文件，继承 `BaseMetric` 抽象基类：

```python
from src.core.analyzer.metrics.base_metric import BaseMetric, MetricResult

class MyMetric(BaseMetric):
    """自定义指标说明"""

    def metric_name(self) -> str:
        """返回指标名称"""
        return "My Metric"

    def metric_unit(self) -> str:
        """返回指标单位"""
        return "%"

    def supported_simulators(self) -> Optional[List[str]]:
        """返回支持的仿真器列表，如 ["ramulator", "ns3ub"]"""
        return ["ramulator"]

    def metric_value(self, data: dict, start_ts: Decimal, end_ts: Decimal) -> List[MetricResult]:
        """实现具体的指标计算逻辑"""
        # 计算逻辑...
        return [MetricResult(
            name=self.metric_name(),
            value=calculated_value,
            unit=self.metric_unit(),
            start_time=f"{start_ts}ps",
            end_time=f"{end_ts}ps",
            sim_id=""
        )]
```

### 3. 指标注册机制

系统通过 `load_all_subclasses` 函数自动发现并加载所有继承自 `BaseMetric` 的类。开发者只需：

- **继承 BaseMetric**：确保自定义类继承自 `BaseMetric` 抽象基类
- **实现抽象方法**：
   - `metric_name()`: 返回指标名称
   - `metric_unit()`: 返回指标单位（如 "%", "MB/s", "GB/s" 等）
   - `metric_value()`: 实现具体的指标计算逻辑
   - `supported_simulators()`: 当前指标可以应用在哪些仿真器上
- **放置在正确位置**：将指标类放在 `src/core/analyzer/metrics/` 目录下
- **打印日志中应打印 'ts='**: 即打印当前仿真器时间，如 ubsim::LogStatsInfo("xxx", "ts={}, ...", ts)
- **仿真器结束时打印 ubsim::LogStatsCompleted**

### 4. 数据结构说明

#### 日志条目 (dict)

解析后的日志数据为字典列表，每个字典包含的键值对，来自日志文件中 key=value 形式的字段。

#### MetricResult

指标计算结果使用 `MetricResult` 数据类封装：

```python
from src.core.analyzer.metrics.base_metric import MetricResult

result = MetricResult(
    name="Memory Bandwidth",
    value=85.5,
    unit="MB/S",
    start_time="0ps",
    end_time="1000000ps",
    sim_id="ramulator-0"
)
```

---

## 已有内置指标

UBSIM 默认提供以下内置指标：

### 内存指标

| 指标名称 | 单位 | 说明 | 支持的仿真器 |
| --- | --- | --- | --- |
| Memory Bandwidth | MB/s | 内存带宽统计 | ramulator |

### 网络指标

| 指标名称 | 单位 | 说明 | 支持的仿真器 |
| --- | --- | --- | --- |
| ns3ub_port_*_tx_bandwidth | GB/s | 端口发送带宽 | ns3ub |
| ns3ub_port_*_rx_bandwidth | GB/s | 端口接收带宽 | ns3ub |
| ns3ub_task_*_latency | us | 任务延迟 | ns3ub |

---

## 报告输出

### 1. 控制台报告 (console)

在终端直接打印指标结果，示例：

```
====================================================================================================
                                       UBSIM Analysis Report                                        
====================================================================================================
Sim ID       Metric Name                                    Value    Unit   Start Time     End Time
----------------------------------------------------------------------------------------------------
ns3ub-0      ns3ub_port_1_tx_bandwidth                        0.1234   GB/s          0ps   1000000ps
ns3ub-0      ns3ub_port_1_rx_bandwidth                        0.0987   GB/s          0ps   1000000ps
==============================================ns3ub-0 Analysis complete!==========================================
```

### 2. CSV 报告 (csv)

生成 CSV 格式的报告文件，保存在 `reports/` 目录下，示例：

```csv
Sim ID,Metric Name,Value,Unit,Start Time,End Time
ns3ub-0,ns3ub_port_1_tx_bandwidth,0.1234,GB/s,0ps,1000000ps
ramulator-0,Memory Bandwidth,85.5,MB/s,0ps,1000000ps
```
