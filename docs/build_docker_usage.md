# build_docker.sh 使用说明

## 快速开始

```bash
# 构建 release 镜像（使用 Nuitka 打包）
./script/build_docker.sh

# 构建开发环境镜像（包含源码）
./script/build_docker.sh dev

# 指定版本号
./script/build_docker.sh release -t 2.0

# 使用代理
./script/build_docker.sh dev --proxy
```

## 基本用法

```bash
./script/build_docker.sh [模式] [选项]
```

### 模式

- `dev`：构建开发环境镜像（包含源码，可用于调试）
- `release`：构建发布镜像（默认，使用 Nuitka 打包）

### 选项

| 选项 | 说明 | 默认值 |
|------|------|--------|
| `-t, --tag` | 镜像版本标签 | 1.0 |
| `-p, --proxy` | 启用代理构建 | 不使用 |
| `-h, --help` | 显示帮助信息 | - |

## 特性

- **自动环境检查**：自动检查并拉取 ubuntu:24.04 基础镜像
- **任意位置执行**：从任意目录执行会自动切换到项目根目录
- **可选代理**：默认不使用代理，需要网络代理时使用 `--proxy` 参数

## Dockerfile 结构

```
script/
└── build_docker/
    ├── build_docker.sh
    └── Dockerfile           # 统一 Dockerfile，支持 dev/release 多阶段构建
```

## 输出镜像

- `ubsim-dev:<tag>`：开发环境镜像（包含源码和编译产物，可用于调试）
- `ubsim-release:<tag>`：发布镜像（包含完整编译产物，使用 Nuitka 打包，可独立运行）

## 常见场景

### 场景1：构建 release 镜像
```bash
./script/build_docker.sh
```

### 场景2：构建开发环境进行调试
```bash
./script/build_docker.sh dev

# 临时进入容器调试
docker run -it --rm --entrypoint /bin/bash ubsim-dev:1.0
```

### 场景3：使用代理构建
```bash
# 配置代理环境变量
export HTTP_PROXY="http://proxy.example.com:8080"
export HTTPS_PROXY="http://proxy.example.com:8080"

# 使用代理构建
./script/build_docker.sh dev --proxy
./script/build_docker.sh release --proxy
```

## 镜像使用

### 快速启动

在项目目录下执行：

```bash
docker run --rm \
    -v $(pwd)/example/gem5-ns3ub-ramulator/ubsim_config.json:/opt/ubsim/config.json \
    -v $(pwd)/apps:/opt/ubsim/apps \
    -v $(pwd)/logs:/opt/ubsim/logs \
    ubsim-release:1.0 -i config.json

```

也可以临时创建容器进入

```bash
docker run -it --rm --entrypoint /bin/bash \
    -v $(pwd)/apps:/opt/ubsim/apps \
    -v $(pwd)/logs:/opt/ubsim/logs \
    ubsim-release:1.0

./ubsim-release -i example/gem5-ns3ub-ramulator/ubsim_config.json
```

### 目录映射

| 宿主机路径 | 容器内路径 | 说明 |
|-----------|-------------|------|
| `$(pwd)/xxx/ubsim_config.json` | `/opt/ubsim/config.json` | 必须，仿真配置文件 |
| `$(pwd)/apps/` | `/opt/ubsim/apps/` | 可选，存放自定义二进制程序 |
| `$(pwd)/logs/` | `/opt/ubsim/logs/` | 自动生成，仿真结果输出 |

### 自定义仿真程序

将编译好的二进制文件放入宿主机的 `apps/` 目录，并修改 `ubsim_config.json`：

```json
"gem5-0": {
  "binary": "./sims/gem5/build/ALL/gem5.opt",
  "args": "--debug-flags=UbsimAdapter ./sims/gem5_adapter/run_ubsim_se.py --binary=./apps/my_custom_app -- -arg1 input.txt",
  "is_master": true
}
```

- `--binary=./apps/my_custom_app`：指向用户挂载的程序
- 之后的内容：透传给 `my_custom_app` 的命令行参数

### 结果分析

仿真结束后，结果存储在 `logs/TIMESTAMP/` 目录下。

**关键日志：**
- `ns3ub-0.stderr.log`：核心分析文件，记录读写语义的精确时间戳

**耗时计算：**
通过搜索 `Received` 和 `Complete` 关键字计算单次请求的 Latency：

```
+0.000662080s [STORE Task Received] taskid=1715, addr=0xB25C0
+0.000662351s [STORE Task Complete] taskid=1715
```

Latency = 0.000662351s - 0.000662080s = 0.271us