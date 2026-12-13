# UBSIM_Preview

UBSIM_Preview，面向超节点的联合仿真平台，支持使用 gem5、NS-3-UB 和 Ramulator2 进行计算、网络与内存仿真，提供 MoE Dispatch、MoE Combine、AllGather、AllReduce 和 All-to-All 通信测试。

---

## 快速开始 (Quick Start)

在已安装 Git、Docker Engine 和 Docker Compose v2 的 Linux 主机上，使用普通用户终端执行。

### 1. 获取项目并启动环境

```bash
git clone https://github.com/FCAS-LAB/UBSIM_preview.git UBSIM_Preview
cd UBSIM_Preview
mkdir -p "${UBSIM_WORKSPACE:-$HOME/UBSIM_Workspace}"
bash script/build_docker.sh
docker compose run --rm --user "$(id -u):$(id -g)" \
  --env USER="$(id -un)" \
  --env GIT_CONFIG_GLOBAL=/tmp/ubsim-gitconfig \
  --env XDG_CACHE_HOME=/tmp/ubsim-cache ubsim-preview
```

### 2. 构建与测试

在容器的 `/workspace` 目录执行：

```bash
git submodule update --init --recursive
bash script/build_and_test.sh
```

确认脚本返回 0，且 CTest 输出 `100% tests passed`，再构建外部仿真器：

```bash
JOBS=8 bash script/build_sims.sh build ramulator2_adapter ns3ub_adapter gem5_adapter
```

### 3. 运行双节点测试

```bash
HOSTS_LIST="2" bash benchmark/all_reduce/build.sh
python3 benchmark/all_reduce/run.py --hosts 2
```

检查运行输出中的 `rc=0`、`valid=true`。测试结果保存至宿主机 `~/UBSIM_Workspace/benchmarks/all_reduce/artifacts/`。

---

## 使用文档

详细操作见 [文档导航](docs/README.md)：[环境安装](docs/env_setup.md)、[Docker 使用](docs/build_docker_usage.md)、[组件构建](docs/build_sims.md)、[Benchmark 使用](docs/benchmark.md)、[测试操作](docs/testing.md)、[自定义 Benchmark](docs/adding_benchmark.md)、[日志分析](docs/analyze.md)。
