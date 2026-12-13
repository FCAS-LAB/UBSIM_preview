# Docker 环境

Docker 环境用于提供一致的 Ubuntu 24.04、编译器、CMake、ZeroMQ 和 Python 依赖。cppzmq 的头文件随仓库提供，因此镜像构建阶段不需要访问 GitHub。镜像会在构建阶段编译 UBSIM 核心库，外部仿真器按需构建。

## 前置条件

- Docker Engine
- Docker Compose v2
- 可以访问 Ubuntu 镜像和 Ubuntu 软件源
- 如果所在网络需要代理，设置 `HTTP_PROXY` 和 `HTTPS_PROXY`

## 构建镜像

在仓库根目录执行：

```bash
./script/build_docker.sh
```

也可以指定镜像标签：

```bash
./script/build_docker.sh --tag ubsim-preview:test
```

如果 Docker Hub 在当前网络不可用，可以把 `--base` 指向本机已有的 Ubuntu 基础镜像或可访问的镜像源。

```bash
./script/build_docker.sh --base ubuntu:22.04 --tag ubsim-preview:test
```

脚本完成后，镜像中应包含 `/workspace/bin/libubsim.a`。

## 启动开发容器

```bash
docker compose run --rm ubsim-preview
```

Compose 会把当前仓库挂载到 `/workspace`，容器中的构建产物和日志会保留在当前目录。

## 验证安装

容器内执行：

```bash
test -f bin/libubsim.a
test -x script/build_sims.sh
python3 benchmark/collectives/run_ubsim_collective_scale.py --help
```

三个命令都成功返回，说明核心库、构建脚本和 benchmark 运行器已准备好。完整 benchmark 还需要构建 gem5、NS-3-UB 和 Ramulator2 适配器。

## 构建外部仿真器

在容器内执行：

```bash
./script/build_sims.sh build gem5_adapter ramulator2_adapter ns3ub_adapter
```

这些组件需要下载第三方源码并进行本地编译，耗时和磁盘占用明显高于核心库构建。
