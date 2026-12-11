# GEM5 适配器

本目录包含将 GEM5 系统仿真器接入 UBSIM 内存仿真框架的适配器组件。通过该适配器，GEM5 可以将内存访问请求转发给 UBSIM 进行精确的内存时序仿真。

## 文件说明

| 文件                 | 说明                      |
|--------------------|-------------------------|
| `build.sh`         | 构建自动化脚本，提供一键构建功能        |
| `gem5_hello.c`     | 示例二进制程序                 |
| `ubsim_adapter.hh` | 适配器 C++ 头文件             |
| `ubsim_adapter.cc` | 适配器 C++ 实现              |
| `UbsimAdapter.py`  | 适配器 Python SimObject 定义 |
| `SConscript`       | SCons 构建配置文件            |
| `run_ubsim_se.py`  | GEM5启动脚本                |

## 环境依赖

### 系统依赖

在 Ubuntu/Debian 系统上执行以下命令安装系统依赖：

```bash
apt-get update
apt-get install -y m4 scons build-essential python3-dev
```

依赖说明：
- `m4`: GNU m4 宏处理器，GEM5 构建必需
- `scons`: GEM5 使用的构建系统
- `build-essential`: GCC 编译工具链
- `git`: 代码版本控制工具
- `python3`: GEM5 脚本运行需要

### UBSIM 依赖

确保 UBSIM 项目已正确编译

构建时 SCons 会自动从 `$UBSIM_PATH` 查找：
- 头文件：`$UBSIM_PATH/src`, `$UBSIM_PATH/include`
- 静态库：`$UBSIM_PATH/bin/libubsim.a`, `$UBSIM_PATH/lib/libubsim.a`, `$UBSIM_PATH/libubsim.a`

## 快速开始

### 步骤 1：一键构建

在项目根目录下执行：

```bash
bash sims/gem5_adapter/build.sh
```

`build` 包含三个步骤：
1. **sync_files**: 检测系统架构，克隆 gem5 指定 分支，同步适配器源文件到 gem5 源码树
2. **build_gem5**: 编译 gem5 并链接 UBSIM 适配器
3. **build_samples**: 编译示例 gem5 输入程序

### 步骤 2：运行仿真

构建完成后，使用提供的脚本启动仿真：

**X86 架构：**
```bash
python3 simulate.py -i example/gem5-basicmem/ubsim_config.json
```

### 常用命令

| 命令                                              | 说明                        |
|-------------------------------------------------|---------------------------|
| `bash sims/gem5_adapter/build.sh build`         | 同步代码、编译gem5、编译示例二进制（默认操作） |
| `bash sims/gem5_adapter/build.sh build_samples` | 仅编译示例二进制                  |
| `bash sims/gem5_adapter/build.sh clean`         | 清理编译产物                    |

## 配置说明

### 启动脚本参数

GEM5 启动脚本支持以下参数：

| 参数                   | 默认值      | 说明                                                         |
|----------------------|-----------|------------------------------------------------------------|
| `--binary`           | (必填)     | 要运行的二进制程序路径                                            |
| `--isa`              | auto      | ISA (指令集架构): auto, x86, arm, riscv                           |
| `--num-cores`        | 1         | CPU 核心数量                                                  |
| `--cpu-freq`         | 2GHz      | CPU 时钟频率                                                 |
| `--cpu-type`         | timing    | CPU 类型: timing, atomic, o3                                    |
| `--l1i-size`         | 32kB      | L1 指令缓存大小                                               |
| `--l1d-size`         | 32kB      | L1 数据缓存大小                                               |
| `--l2-size`          | 2MB       | L2 缓存大小                                                  |
| `--ubsim-port`       | mem-0     | UBSIM 端口名称(默认只mem-0，无需手动指定)                              |
| `-- -n 10 input.txt` | 无         | --后接传递给二进制的参数                                         |

### 回环测试模式

适配器支持回环模式，用于在没有 UBSIM 连接的情况下进行功能测试。在 Python 脚本中设置：

```python
system.ubsim_mem = UbsimAdapter(
    port_name=args.ubsim_port,
    range=system.mem_ranges[0],
    enable_loopback=True  # 启用回环模式
)
```

## 故障排查

### 常见问题

**1. 编译报错：找不到 libubsim.a**
- 确认 UBSIM adapter已成功编译并且libubsim.a放在项目根目录的lib下

## SE模式下的多线程支持性
1. SE模式下Gem5没有单核多线程间的调度能力，O3 CPU支持单核多线程运行多个作业，但是仅支持运行不同作业实例，无法多线程运行单个作业实例。参考链接：[link](https://old.gem5.org/Multiprogrammed_workloads.html)
2. 但是SE模式下可以通过创建多核的方式模拟多线程的能力，但是注意创建CPU内核时，需要创建线程数+1的内核数，其中一个需要运行主线程。参考链接：[link](https://www.mail-archive.com/gem5-users%40gem5.org/msg20000.html?utm_source=chatgpt.com)
3. 实测v24.1.0.3版本Gem5跑arm版本多线程应用会报错（见[issue](https://github.com/gem5/gem5/issues/2066)），此issue在v25中被修复，但是v25在我们系统上编译存在报错（见[issue](https://github.com/gem5/gem5/issues/2961)），此issue已修复但是未打tag，等待版本稳定后更新。