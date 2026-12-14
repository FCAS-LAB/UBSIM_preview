# UBSIM 使用手册

按照环境准备、组件构建、运行测试的顺序使用 UBSIM。首次使用请从项目首页的 [快速开始](../README.md#快速开始-quick-start) 开始。

---

## 环境与构建

| 文档 | 操作内容 |
| --- | --- |
| [环境安装](env_setup.md) | 安装本地系统依赖和 Python 环境 |
| [Docker 使用](build_docker_usage.md) | 构建镜像、挂载工作目录、启动开发容器 |
| [组件构建](build_sims.md) | 拉取子模块、使用 `script/` 脚本编译并测试核心库、构建仿真器、检查产物 |

## 运行与测试

| 文档 | 操作内容 |
| --- | --- |
| [Benchmark 导航](../benchmark/README.md) | 独立 NS-3-UB 与联合仿真用法 |
| [gem5 联合仿真](benchmark.md) | 构建和运行五种联合仿真通信测试 |
| [测试操作](testing.md) | 执行核心库单元测试、单组及批量通信测试，检查结果与日志 |
| [日志分析](analyze.md) | 生成统计报告、注册自定义指标 |

## 开发与组件配置

| 文档 | 操作内容 |
| --- | --- |
| [自定义 Benchmark](adding_benchmark.md) | 编写算法、配置构建入口和结果校验 |
| [联合仿真配置](components/config_manager.md) | 设置主机、仿真器和端口连接 |
| [gem5](components/gem5_adapter.md) | 构建适配器、设置 CPU 和地址映射参数 |
| [NS-3-UB](components/ns3ub_adapter.md) | 构建适配器、设置网络配置和端口映射 |
| [Ramulator2](components/ramulator2_adapter.md) | 构建适配器、设置内存配置和服务端口 |
| [GA 与 UMMU-Decoder](components/ga_ummu_decoder.md) | 设置全局地址管理和地址转换组件 |
