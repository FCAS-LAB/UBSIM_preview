# UBSIM 测试操作

执行核心库单元测试、入口检查、单组通信测试及 H2–H32 批量测试，并检查返回码、结果文件和仿真器统计。以下命令在项目根目录执行。

---

## 快速开始 (Quick Start)

完成 [组件构建](build_sims.md) 后，运行双节点 AllReduce：

```bash
HOSTS_LIST="2" bash benchmark/gem5/all_reduce/build.sh
python3 benchmark/gem5/all_reduce/run.py --hosts 2
```

通过条件为入口返回 0，且 `summary.json` 中 `rc=0`、`valid=true`。

---

## 入口检查

```bash
python3 simulate.py --help
python3 analyze.py --help
python3 benchmark/gem5/all_reduce/run.py --help
```

## 核心库构建与测试

```bash
bash script/build_and_test.sh
```

脚本依次执行 CMake 配置、核心库和内置组件编译，以及 `tests/` 中通过 CMake 注册的 C++ 单元测试。确认脚本返回 0，且 CTest 输出 `100% tests passed`。

| 测试范围 | CTest 名称 |
| --- | --- |
| 端口与消息 | `base_port_tests`、`message_header_tests`、`memory_message_tests`、`memory_message_names_tests`、`memory_port_tests` |
| 端口参数加载 | `port_params_loader_tests` |
| 内存公共工具 | `memory_common_tests` |
| 全局地址管理 | `ga_tests` |
| 地址转换 | `ummu_decoder_tests` |

单项失败时，查看脚本输出中的测试名称和断言信息，修复后重新执行脚本。输出 `No tests were found` 时，检查 `tests/CMakeLists.txt` 及各级 `add_subdirectory`、`add_test` 配置，确认测试已注册后重新执行。

## 构建测试矩阵

```bash
HOSTS="2 4 8 16 32" bash benchmark/gem5/moe_dispatch/build.sh
HOSTS="2 4 8 16 32" bash benchmark/gem5/moe_combine/build.sh
for name in all_gather all_reduce all_to_all; do
    HOSTS_LIST="2 4 8 16 32" bash "benchmark/gem5/$name/build.sh"
done
```

在工作目录的 `benchmarks/<name>/build/` 下查看 `selftest.txt` 和 SHA-256 清单。

## 执行批量测试

```bash
failed=0
for hosts in 2 4 8 16 32; do
    for name in moe_dispatch moe_combine all_gather all_reduce all_to_all; do
        if python3 "benchmark/gem5/$name/run.py" --hosts "$hosts"; then
            echo "$name H$hosts PASS"
        else
            echo "$name H$hosts FAIL"
            failed=$((failed + 1))
        fi
    done
done
test "$failed" -eq 0
```

## 结果检查

在 `~/UBSIM_Workspace/benchmarks/<name>/artifacts/<case>/` 下查看本次结果。自定义工作目录时，使用配置后的实际路径。

| 检查项 | 通过要求 |
| --- | --- |
| 入口返回码 | `0` |
| `summary.json` 的 `rc` | `0` |
| `summary.json` 的 `valid` | `true` |
| rank 记录 | 覆盖本次运行的全部 rank |
| 收发计数 | 与对应测试的预期计数一致 |
| checksum | 与 expected 一致 |
| 进程状态 | 全部主仿真器正常结束 |

将非零返回码、超时和缺失 `summary.json` 的运行记录为失败。单组测试超时为 900 秒。

## 日志检查

1. 打开本次 `artifacts/<case>/run.log`。
2. 根据 `Log directory:` 定位仿真器日志目录。
3. 查看 `gem5-*.stdout.log` 中的 rank 记录，以及各组件的 `*.stderr.log`。
4. 查看 `ramulator-0.stats.log` 中的读写请求和响应记录。
5. 按照 [日志分析说明](analyze.md) 生成统计报告。

批量运行时，为每组测试使用独立临时容器，并挂载项目与工作目录。测试结束或超时后清理对应容器；在开发容器中直接运行时，确认本次启动的进程已结束后再执行下一组。
