# UBSIM 与 ns-3-ub 连接使用指南

本指南介绍了如何构建并运行基于 `ns-3-ub` 的联合仿真环境。该环境支持将 ns-3-ub 实现的网络拓扑使用 ubsim adapter 与第三方仿真器进行连接。

## 1. 环境准备

在开始构建适配器之前，必须确保 **UBSIM 核心库** 已正确编译。

* **编译核心库：**
    ```bash
    ./script/build_and_test.sh
    ```
    *请确保编译过程无错误输出，核心库生成的二进制文件位于项目预设的 `bin/` 目录下。*

---

## 2. 构建 ns-3-ub 适配器

执行自动化构建脚本。该脚本会自动处理代码拉取、版本切换（Tag v1.0.0）、补丁应用及文件迁移。

* **运行构建脚本：**
    ```bash
    bash ./sims/ns3ub_adapter/build.sh
    ```

### 脚本内部逻辑概览：
1.  **自动设置变量**：导出 `UBSIM_PATH` 为项目根目录。
2.  **代码同步**：拉取 `ns-3-ub` 并递归初始化子模块。
3.  **版本控制**：强制切换至 `v1.0.0` Tag 以保证兼容性。
4.  **适配器集成**：将 `ubsim-memdev` 系列文件及 `CMakeLists.txt` 迁移至 `src/ubsim` 目录。
5.  **编译**：调用 `ns3 configure` 与 `ns3 build` 完成构建。

---

## 3. 运行仿真测试

构建完成后，使用项目根目录下的 `simulate.py` 启动联合仿真示例。

* **启动命令：**
    ```bash
    python3 simulate.py -i example/gem5-ns3ub-ramulator/ubsim_config.json
    ```

### 拓扑配置说明 (`gem5-ns3ub-ramulator.json`)
该示例配置了一个典型的异构仿真场景：
* **ns3ub-0**: 作为网络中心节点，运行 `ns-3-ub`。
* **ramulator-0/1**: 下游内存仿真器。
* **gem5-0**: 上游指令级仿真器，已开启 `UbsimAdapter` 调试标志。

---

## 4. 关键约定：端口连接映射

在 `ns-3-ub` 的节点配置中，端口的挂载顺序遵循以下严格约定，请在编写 `connections` 配置文件时务必遵守：

| 端口范围 | 挂载目标类型 | 示例说明 |
| :--- | :--- | :--- |
| **$0 \dots (nodeNum - 1)$** | **下游仿真器** | 用于连接内存仿真器（如 Ramulator）。 |
| **$nodeNum \dots (2 \cdot nodeNum - 1)$** | **上游仿真器** | 用于连接处理器仿真器（如 gem5）。 |

> **注意：** 当前的实现中，这种映射方式确保了网络拓扑能够正确区分数据请求的来源（上游）与响应的目的地（下游）。在示例配置中，`ramulator-0` 与 `ramulator-1` 占用了起始端口，而 `gem5-0` 挂载在后续端口上。

---

## 5. 常见问题排查

1.  **权限问题**：如果脚本提示无法执行，请运行 `chmod +x ./sims/ns3ub_adapter/build.sh`， 如果编译 ns3ub 时 ns3 默认禁止使用 root 编译导致编译失败，请使用非 root 用户或提前修改用户名环境变量 `export USER=develop` 暂时规避。
2.  **Patch 冲突**：如果手动修改过 `ns-3-ub` 源码，补丁可能会应用失败。建议清空 `sims/ns-3-ub` 目录后让脚本重新拉取。
3.  **路径错误**：确保在项目根目录下运行脚本，否则 `REPO_ROOT` 的自动推导可能会偏离预期。

---