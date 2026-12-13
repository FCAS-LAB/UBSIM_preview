# UBSIM Docker 环境

使用 Docker 构建开发环境，在容器中编译仿真器并运行通信测试。以下主机命令在项目根目录执行。

---

## 快速开始 (Quick Start)

### 1. 构建镜像

```bash
bash script/build_docker.sh
```

默认镜像名称为 `ubsim-preview:dev`。

### 2. 启动开发容器

在 Linux 普通用户终端执行：

```bash
mkdir -p "${UBSIM_WORKSPACE:-$HOME/UBSIM_Workspace}"
docker compose run --rm --user "$(id -u):$(id -g)" \
  --env USER="$(id -un)" \
  --env GIT_CONFIG_GLOBAL=/tmp/ubsim-gitconfig \
  --env XDG_CACHE_HOME=/tmp/ubsim-cache ubsim-preview
```

### 3. 编译与测试

在容器的 `/workspace` 目录执行 [组件构建](build_sims.md) 和 [测试操作](testing.md) 中的命令。

---

## 镜像构建参数

| 参数名 | 默认值 | 说明 |
| --- | --- | --- |
| `--tag` | `ubsim-preview:dev` | 输出镜像名称 |
| `--base` | `ubuntu:24.04` | Ubuntu 基础镜像 |

指定镜像名称：

```bash
bash script/build_docker.sh --tag ubsim-preview:dev --base ubuntu:24.04
```

通过 Compose 构建：

```bash
docker compose build ubsim-preview
```

## 目录挂载

| 宿主机路径 | 容器路径 | 用途 |
| --- | --- | --- |
| 项目根目录 | `/workspace` | 编辑源码、编译核心库与仿真器 |
| `${UBSIM_WORKSPACE:-$HOME/UBSIM_Workspace}` | `/workspace-output` | 保存日志和 benchmark 产物 |

容器内使用 `UBSIM_WORKSPACE=/workspace-output`。在容器中编辑 `/workspace` 下的文件后，宿主机对应文件同步修改。

指定宿主机工作目录：

```bash
export UBSIM_WORKSPACE="$HOME/UBSIM_Workspace"
mkdir -p "$UBSIM_WORKSPACE"
```

## 修改后重新构建

修改核心库代码后执行：

```bash
bash script/build_and_test.sh
```

修改适配器后，使用 `bash script/build_sims.sh build <组件名称>` 重新构建，具体命令见 [组件构建](build_sims.md)。修改镜像依赖后，重新执行 `bash script/build_docker.sh` 并启动容器。

## 网络代理

在主机设置 `HTTP_PROXY`、`HTTPS_PROXY` 后构建镜像。运行时传入代理：

```bash
docker compose run --rm --user "$(id -u):$(id -g)" \
  --env USER="$(id -un)" \
  --env GIT_CONFIG_GLOBAL=/tmp/ubsim-gitconfig \
  --env XDG_CACHE_HOME=/tmp/ubsim-cache \
  --env HTTP_PROXY --env HTTPS_PROXY --env http_proxy --env https_proxy \
  ubsim-preview
```

代理监听 Linux 主机回环地址时，使用 host 网络启动：

```bash
docker run --rm -it --network host \
  --user "$(id -u):$(id -g)" --env USER="$(id -un)" \
  --env GIT_CONFIG_GLOBAL=/tmp/ubsim-gitconfig \
  --env XDG_CACHE_HOME=/tmp/ubsim-cache \
  --env HTTP_PROXY --env HTTPS_PROXY --env http_proxy --env https_proxy \
  --env UBSIM_WORKSPACE=/workspace-output \
  --mount "type=bind,src=$PWD,dst=/workspace" \
  --mount "type=bind,src=${UBSIM_WORKSPACE:-$HOME/UBSIM_Workspace},dst=/workspace-output" \
  --workdir /workspace --entrypoint bash ubsim-preview:dev
```
