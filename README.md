# UBSIM_Preview

UBSIM_Preview 是一个面向超节点的仿真框架预览库。它面向第一次接触 UBSIM 的使用者，提供可以直接构建、验证和运行的仿真平台，以及五个通信型 benchmark 示例。

## 目录

- `src/`：UBSIM 核心库和适配器接口。
- `sims/`：内置组件以及 gem5、NS-3-UB、Ramulator2 适配器。
- `benchmark/`：五个通信型 benchmark 的构建和运行入口。
- `example/`：最小配置和联合仿真配置模板。
- `docs/`：安装、构建、组件和 benchmark 使用说明。
- `script/`：本地和 Docker 构建脚本。

## 外部仿真器组件

gem5、NS-3-UB、Ramulator2 以 git submodule 形式固定在**已验证的版本**上，不要改成其他版本（适配器补丁按这些版本生成）：

| 组件 | 版本 | 固定 commit | 子模块路径 |
| --- | --- | --- | --- |
| gem5 | v24.1.0.3 | `b9da2bfe1e21f6efa2730edd4e80e58c5d965458` | `sims/gem5` |
| NS-3-UB | v1.0.0（基于 ns-3.44） | `6c22f20731bb7b0c82f817223c84a69017dd1945` | `sims/ns-3-ub` |
| Ramulator2 | 2.0（V2.0a） | `5e58d25f1a6efbbe6a4dceb42025d4af43fc75c6` | `sims/ramulator2` |

克隆仓库后需要初始化子模块（含 NS-3-UB 内嵌的 `scratch/ns-3-ub-tools`）：

```bash
git clone --recursive <repo-url>
# 已经 clone 过则执行：
git submodule update --init --recursive
```

如果访问 GitHub 较慢，可把 `sims/gem5` 的 URL 临时替换为国内镜像（内容与 `v24.1.0.3` 完全一致）：

```bash
git config submodule.sims/gem5.url https://gitee.com/mirrors/gem5.git
git submodule update --init --recursive
```

## 快速开始

### 方式一：Docker

需要 Docker Engine 和 Docker Compose。

```bash
./script/build_docker.sh
docker compose run --rm ubsim-preview
```

进入容器后，可以验证核心库：

```bash
ls bin/libubsim.a
```

### 方式二：Ubuntu 本地安装

```bash
sudo apt-get update
sudo apt-get install -y build-essential cmake ninja-build pkg-config \
  python3 python3-pip python3-venv m4 scons git \
  libzmq3-dev cppzmq-dev libspdlog-dev libfmt-dev libgtest-dev
python3 -m venv .venv
source .venv/bin/activate
pip install -r requirements.txt
git submodule update --init --recursive
./script/build_sims.sh build ummu_decoder global_address basicmem memstim
```

核心库构建成功后，`bin/libubsim.a` 应存在。需要完整联合仿真时，再按照 `docs/build_sims.md` 构建外部仿真器适配器。

## 运行通信型 benchmark

五个 benchmark 如下。

| 类型 | 入口 | 支持规模 |
| --- | --- | --- |
| AllGather | `benchmark/collectives/run_ubsim_collective_scale.py --op allgather` | H2-H128 |
| AllReduce | `benchmark/collectives/run_ubsim_collective_scale.py --op allreduce` | H2-H128 |
| All-to-All | `benchmark/collectives/run_ubsim_collective_scale.py --op alltoall` | H2-H128 |
| MoE Dispatch | `benchmark/run_ubsim_scale.py` | H2-H128 |
| MoE Combine | `benchmark/run_ubsim_combine_scale.py` | H2-H128 |

先构建需要的规模：

```bash
HOSTS_LIST="2 4 8 16 32 64 128" \
  bash benchmark/collectives/build_collective_scale.sh
HOSTS="2 4 8 16 32 64 128" bash benchmark/build_scale.sh
HOSTS="2 4 8 16 32 64 128" bash benchmark/build_combine_scale.sh
```

运行示例：

```bash
python3 benchmark/collectives/run_ubsim_collective_scale.py --op allreduce --hosts 8
python3 benchmark/run_ubsim_scale.py --hosts 8
python3 benchmark/run_ubsim_combine_scale.py --hosts 8
```

运行前请确认 gem5、NS-3-UB、Ramulator2 已按文档构建，并为大规模运行设置足够的文件描述符限制。

## 自己构建 benchmark

通信型裸机 benchmark 使用 C 或 C++ 源文件、固定的启动协议和 UBSIM 配置生成器。推荐复制一个最接近的入口，然后完成以下步骤。

1. 在 `benchmark/src/` 中定义通信协议和完成标记。
2. 在对应的 `build_*.sh` 中为每个 `HOSTS` 生成二进制文件。
3. 在运行器中生成节点、路由、拓扑和 UBSIM 配置。
4. 运行 H2 小规模自检，再逐步扩大 `HOSTS`。
5. 检查结果中的 `valid`、进程返回码和完成标记。

更完整的安装、构建、验证和 benchmark 说明见 `docs/`。
