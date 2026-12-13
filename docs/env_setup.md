# UBSIM 环境安装

安装 UBSIM 编译与运行所需的系统工具、开发库和 Python 依赖。使用 Docker 时，请按照 [Docker 使用说明](build_docker_usage.md) 准备环境。

---

## 快速开始 (Quick Start)

### 1. 安装系统依赖

在 Ubuntu 24.04 中执行：

```bash
sudo apt-get update
sudo apt-get install -y \
  build-essential cmake ninja-build pkg-config git patch curl \
  python3 python3-pip python3-venv python3-dev m4 scons \
  libzmq3-dev cppzmq-dev libspdlog-dev libfmt-dev \
  libgtest-dev libyaml-cpp-dev zlib1g-dev
```

### 2. 创建 Python 环境

在项目根目录执行：

```bash
python3 -m venv .venv
source .venv/bin/activate
python3 -m pip install -r requirements.txt
```

### 3. 设置工作目录

```bash
export UBSIM_WORKSPACE="$HOME/UBSIM_Workspace"
mkdir -p "$UBSIM_WORKSPACE"
```

### 4. 检查环境

```bash
gcc --version
cmake --version
python3 --version
scons --version
pkg-config --modversion libzmq spdlog fmt yaml-cpp
python3 -c "import paramiko, rich, zmq"
```

完成后，按照 [组件构建说明](build_sims.md) 编译 UBSIM 和外部仿真器。

---

## 工作目录参数

请使用绝对路径，并在构建、运行和分析时使用同一组配置。

| 参数名 | 默认值 | 说明 |
| --- | --- | --- |
| `UBSIM_WORKSPACE` | `~/UBSIM_Workspace` | 日志和 benchmark 产物的工作目录 |
| `UBSIM_LOG_ROOT` | `$UBSIM_WORKSPACE/logs` | 单独设置日志根目录 |
| `UBSIM_BENCHMARK_OUTPUT_ROOT` | `$UBSIM_WORKSPACE/benchmarks` | 单独设置 benchmark 输出根目录 |

## 网络代理

根据网络环境设置代理后，再执行依赖安装和子模块拉取：

```bash
export HTTP_PROXY="http://proxy.example.com:8080"
export HTTPS_PROXY="$HTTP_PROXY"
export http_proxy="$HTTP_PROXY"
export https_proxy="$HTTPS_PROXY"
```
