#!/bin/bash

# 遇到任何错误立即退出脚本
set -e

# ==========================================
# 1. 路径与变量定义
# ==========================================
ADAPTER_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${ADAPTER_DIR}/../.." && pwd)"
GEM5_DIR="$(cd "${ADAPTER_DIR}/.." && pwd)/gem5"

# 示例程序路径
SAMPLE_SRC="${ADAPTER_DIR}/gem5_hello.c"
SAMPLE_BIN_DIR="${ADAPTER_DIR}/bin"
SAMPLE_OUT="${SAMPLE_BIN_DIR}/gem5_hello"

# gem5 编译配置
TARGET_ARCH="X86"
NPROC="${JOBS:-$(nproc)}"

# ==========================================
# 2. 功能函数定义
# ==========================================
function sync_files() {
    echo "--- 同步适配器文件 ---"

    if [ ! -f "$GEM5_DIR/SConstruct" ]; then
        echo "正在从网络初始化固定版本的 gem5 子模块..."
        git -C "$ROOT_DIR" -c protocol.file.allow=never \
            submodule update --init --recursive -- sims/gem5

        if [ ! -f "$GEM5_DIR/SConstruct" ]; then
            echo "错误: 未能获取 gem5 源码。"
            exit 1
        fi
    fi

    # 应用固定版本 gem5 的 UBSIM 适配器补丁。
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

    # cache-clean 使用读权限检查，但完成回调须保留 CPU 发起时的访问类型。
    local compat_patch="${ADAPTER_DIR}/cache_clean_translation.patch"
    if git -C "$GEM5_DIR" apply --check "$compat_patch" 2>/dev/null; then
        git -C "$GEM5_DIR" apply "$compat_patch"
    elif git -C "$GEM5_DIR" apply --reverse --check "$compat_patch" 2>/dev/null; then
        echo "CLFLUSH 翻译兼容补丁已存在，跳过。"
    else
        echo "错误: CLFLUSH 翻译兼容补丁无法应用，请检查 gem5 版本与本地变更。"
        exit 1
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
