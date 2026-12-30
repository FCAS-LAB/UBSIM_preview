# 灵衢赛题二 · 选手提交指南

请上传一个 `submission.tar.gz` 压缩包，包内第一层目录为 `submission/`。**只修改拓扑、路由或网络参数时，无需编译或上传仿真器。**

## 1. 选择提交内容

| 你的修改 | 需要放入包内的内容 | 打包选项 |
|---|---|---|
| 仅修改网络配置 | `config/` 下的配置文件 | `config` |
| 仅修改仿真器源码 | 编译生成的 `ub-ubsim-host` | `binary` |
| 同时修改两者 | 配置文件和编译后的程序 | `both` |

同时提交程序和配置时，推荐使用以下目录结构。只提交其中一项时，省略另一项即可。

```text
submission/
├── ub-ubsim-host
└── config/
    ├── node.csv
    ├── topology.csv
    ├── routing_table.csv
    └── network_attribute.txt
```

- 修改拓扑后，建议一起提交上述四个配置文件，确保节点编号、端口和路由相互匹配。
- `network_attribute.txt` 使用 UTF-8 编码，避免重复设置同一属性。故障注入和详细追踪选项保持关闭。
- 只打包普通文件和目录。不要包含软链接、硬链接、源码目录、日志和运行结果。
- 不要上传 `traffic.csv`、`traffic.sha256`、`transport_channel.csv`、`fault.csv` 或 `flow_events.csv`。

## 2. 编译自定义程序（仅提交配置时跳过）

请在 Linux x86_64 环境中，从仓库根目录执行。新克隆的仓库先运行一次 `git submodule update --init sims/ns-3-ub`，再修改源码。

推荐使用仓库提供的静态编译脚本，保留赛事启动参数和结果输出功能。

```bash
JOBS=8 bash sims/ns3ub_adapter/build.sh --static
```

编译产物为 `bin/ub-ubsim-host`。打包时将它直接放入 `submission/`，保留执行权限。不要直接将原生 ns-3-ub 示例程序改名提交。

如使用动态链接，请把所需的非系统共享库按 SONAME 命名，以普通文件形式放入 `submission/lib/`。下方示例适用于静态程序。

## 3. 打包

在仓库根目录用 Linux Bash 执行。将 `mode` 改为第 1 节对应的选项。提交配置时，务必将 `cfg` 指向自己的配置目录，示例路径为官方基线。

```bash
set -eu
mode=config
cfg=benchmark/ns3ub/cases/topoexample/lingqu_512_800g

stage=$(mktemp -d)
mkdir -p "$stage/submission"
if [[ "$mode" == config || "$mode" == both ]]; then
    mkdir -p "$stage/submission/config"
    for f in node.csv topology.csv routing_table.csv network_attribute.txt; do
        cp -L "$cfg/$f" "$stage/submission/config/$f"
    done
fi
if [[ "$mode" == binary || "$mode" == both ]]; then
    install -m755 bin/ub-ubsim-host "$stage/submission/ub-ubsim-host"
fi
[[ "$mode" == config || "$mode" == binary || "$mode" == both ]] || exit 1
tar --format=ustar -czf submission.tar.gz -C "$stage" submission
tar -tvzf submission.tar.gz
```

## 4. 上传前自检

检查压缩包结构和文件。含程序的包还需安装 GNU binutils（提供 `readelf`）。

```bash
bash scripts/check_submission.sh submission.tar.gz
```

如果提交了自己编译的程序，建议再运行一次小案例，验证四线程启动和流完成记录。此命令会在本机执行包内程序，仅用于自己信任的提交包。

```bash
bash scripts/check_submission.sh submission.tar.gz --run
```

如果提示无法识别 `--standalone` 或未编译 MTP，请更新仓库中的适配脚本和补丁，按第 2 节重新编译并打包。

小案例使用自带拓扑。修改过组网的选手，请另外用自己的配置跑通公开用例，再上传 `submission.tar.gz`。
