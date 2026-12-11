#!/bin/bash

# 遇到任何错误立即退出脚本
set -e

# ==========================================
# 1. 路径与变量定义
# ==========================================
ADAPTER_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${ADAPTER_DIR}/../.." && pwd)"
GEM5_DIR="$(cd "${ADAPTER_DIR}/.." && pwd)/gem5"
REPO="https://github.com/gem5/gem5.git"

# 示例程序路径
SAMPLE_SRC="${ADAPTER_DIR}/gem5_hello.c"
SAMPLE_BIN_DIR="${ADAPTER_DIR}/bin"
SAMPLE_OUT="${SAMPLE_BIN_DIR}/gem5_hello"
COMPUTE_COMM_SRC="${ADAPTER_DIR}/gem5_compute_comm.c"
COMPUTE_COMM_OUT="${SAMPLE_BIN_DIR}/gem5_compute_comm"
PINGPONG_SRC="${ADAPTER_DIR}/gem5_pingpong.c"
PINGPONG_OUT="${SAMPLE_BIN_DIR}/gem5_pingpong"
MLP_MAILBOX_SRC="${ADAPTER_DIR}/gem5_mlp_mailbox.c"
MLP_MAILBOX_OUT="${SAMPLE_BIN_DIR}/gem5_mlp_mailbox"
MLP_PRODUCER_OUT="${SAMPLE_BIN_DIR}/gem5_mlp_producer"
MLP_CONSUMER_OUT="${SAMPLE_BIN_DIR}/gem5_mlp_consumer"

# gem5 编译配置
GEM5_TAG="v24.1.0.3"
TARGET_ARCH="X86"
NPROC=$(nproc)

# ==========================================
# 2. 功能函数定义
# ==========================================
function sync_files() {
    echo "--- 同步适配器文件 ---"

    if [ ! -f "$GEM5_DIR/SConstruct" ]; then
        rm -rf "$GEM5_DIR"
        echo "正在克隆 gem5 ${GEM5_TAG}..."
        if ! git clone --branch "$GEM5_TAG" --depth 1 "$REPO" "$GEM5_DIR"; then
            echo "网络克隆失败，尝试使用容器内置 gem5 源码..."
            for candidate in /workspace/gem5 /root/Projects/gem5; do
                if [ -f "$candidate/SConstruct" ]; then
                    cp -a "$candidate" "$GEM5_DIR"
                    echo "已复制内置 gem5: $candidate"
                    break
                fi
            done
        fi

        if [ ! -f "$GEM5_DIR/SConstruct" ]; then
            echo "错误: 未能获取 gem5 源码。"
            exit 1
        fi
    fi

    # 应用 gem5 适配器补丁。内置镜像可能是新版 gem5，所以允许带 offset/fuzz 应用。
    PATCH_FILE="${ADAPTER_DIR}/gem5_adapter.patch"
    if [ ! -f "$PATCH_FILE" ]; then
        echo "警告: 未找到补丁文件 $PATCH_FILE。"
        exit 1
    fi
    if ! grep -q "ubsimAdapter" "$GEM5_DIR/src/sim/system.hh"; then
        echo "正在应用 gem5 适配器补丁..."
        cd "$GEM5_DIR"
        set +e
        patch -p1 < "$PATCH_FILE"
        PATCH_EXIT_CODE=$?
        set -e

        if [ $PATCH_EXIT_CODE -ne 0 ]; then
            echo "错误: 补丁应用失败！退出码: $PATCH_EXIT_CODE"
            echo "请检查补丁文件: $PATCH_FILE"
            exit 1
        fi
        cd "$ADAPTER_DIR"
        echo "补丁应用完成。"
    else
        echo "gem5 适配器补丁已存在，跳过。"
    fi

    # 创建一个完全独立的ubsim目录
    UBSIM_TARGET_DIR="$GEM5_DIR/src/ubsim"
    mkdir -p "$UBSIM_TARGET_DIR"

    # 将运行脚本放在 gem5 根目录，方便调用
    cp -v "$ADAPTER_DIR/run_ubsim_se.py"  "$GEM5_DIR/"

    # 将所有的 C++ 源码、Python SimObject 定义、以及刚才精简的 SConscript
    # 全部丢进这个专属目录里
    cp -v "$ADAPTER_DIR/SConscript"       "$UBSIM_TARGET_DIR/"
    cp -v "$ADAPTER_DIR/ubsim_adapter.cc" "$UBSIM_TARGET_DIR/"
    cp -v "$ADAPTER_DIR/ubsim_adapter.hh" "$UBSIM_TARGET_DIR/"
    cp -v "$ADAPTER_DIR/UbsimAdapter.py"  "$UBSIM_TARGET_DIR/"
}

function build_samples() {
    echo "--- 编译示例程序 ---"

    # 1. 检查 gcc 是否存在
    if ! command -v gcc >/dev/null 2>&1; then
        echo "错误: 未检测到 gcc 编译器，无法编译示例程序。"
        return 1
    fi

    # 2. 检查源文件是否存在
    if [ ! -f "$SAMPLE_SRC" ]; then
        echo "错误: 找不到源文件 $SAMPLE_SRC"
        return 1
    fi

    # 3. 创建输出目录并编译
    mkdir -p "$SAMPLE_BIN_DIR"
    echo "正在使用 gcc 编译最小静态程序 $SAMPLE_SRC -> $SAMPLE_OUT"
    gcc -static -nostdlib -fno-stack-protector -no-pie "$SAMPLE_SRC" -o "$SAMPLE_OUT"

    if [ -f "$COMPUTE_COMM_SRC" ]; then
        echo "正在使用 gcc 编译计算+通信示例 $COMPUTE_COMM_SRC -> $COMPUTE_COMM_OUT"
        gcc -O2 -static -nostdlib -fno-stack-protector -no-pie "$COMPUTE_COMM_SRC" -o "$COMPUTE_COMM_OUT"
    else
        echo "警告: 找不到计算+通信示例源文件 $COMPUTE_COMM_SRC，跳过。"
    fi

    if [ -f "$PINGPONG_SRC" ]; then
        echo "正在使用 gcc 编译双 gem5 ping-pong 示例 $PINGPONG_SRC -> $PINGPONG_OUT"
        gcc -O2 -static -nostdlib -fno-stack-protector -no-pie "$PINGPONG_SRC" -o "$PINGPONG_OUT"
    else
        echo "警告: 找不到双 gem5 ping-pong 示例源文件 $PINGPONG_SRC，跳过。"
    fi

    if [ -f "$MLP_MAILBOX_SRC" ]; then
        echo "正在使用 gcc 编译 MLP mailbox 示例 $MLP_MAILBOX_SRC -> $MLP_MAILBOX_OUT"
        gcc -O2 -static -nostdlib -fno-stack-protector -no-pie "$MLP_MAILBOX_SRC" -o "$MLP_MAILBOX_OUT"
        gcc -O2 -static -nostdlib -fno-stack-protector -no-pie "$MLP_MAILBOX_SRC" -o "$MLP_PRODUCER_OUT"
        gcc -O2 -DDEFAULT_ROLE_CONSUMER -static -nostdlib -fno-stack-protector -no-pie "$MLP_MAILBOX_SRC" -o "$MLP_CONSUMER_OUT"
    else
        echo "警告: 找不到 MLP mailbox 示例源文件 $MLP_MAILBOX_SRC，跳过。"
    fi

    echo "示例程序编译成功！路径: $SAMPLE_BIN_DIR"
}

function build_gem5() {
    echo "--- 编译 gem5.$TARGET_ARCH ---"
    cd "$GEM5_DIR"
    # 注入 UBSIM_PATH 并开始编译
    echo "y" | UBSIM_PATH="$ROOT_DIR" scons build/$TARGET_ARCH/gem5.opt -j$NPROC
}

function clean_build() {
    echo "--- 清理生成文件 ---"
    if [ -d "$GEM5_DIR" ]; then
        cd "$GEM5_DIR"
        scons --clean build/$TARGET_ARCH/gem5.opt
    fi
    # 同时清理示例程序
    rm -rf "$SAMPLE_BIN_DIR"
    echo "清理完毕。"
}

# ==========================================
# 3. 命令行参数解析 (路由)
# ==========================================
ACTION=${1:-build}

case "$ACTION" in
    build)
        sync_files
        build_gem5
        build_samples
        ;;
    build_samples)
        build_samples
        ;;
    clean)
        clean_build
        ;;
    *)
        echo "用法: $0 {build|build_samples|clean}"
        exit 1
        ;;
esac
