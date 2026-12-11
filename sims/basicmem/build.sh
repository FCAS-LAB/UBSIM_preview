#!/bin/bash

# 设置严格模式：遇到任何错误立即退出
set -e

# ==========================================
# 1. 路径定义
# ==========================================
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_PATH="$(cd "$SCRIPT_DIR/../.." && pwd)"
BUILD_DIR="${ROOT_PATH}/build"
BIN_DIR="${ROOT_PATH}/bin"

# 编译选项
NPROC=$(nproc)

# 组件名称
COMPONENT="basicmem"

# ==========================================
# 2. 功能函数定义
# ==========================================

function check_dependencies() {
    echo "==== 检查依赖 ===="

    if ! command -v cmake &> /dev/null; then
        echo "错误：未找到 cmake，请先安装 cmake"
        exit 1
    fi

    if ! pkg-config --exists libzmq 2>/dev/null; then
        echo "错误：缺少 libzmq 依赖"
        echo "请使用包管理器安装，例如：sudo apt-get install libzmq3-dev"
        exit 1
    fi

    echo "依赖检查通过。"
}

function configure_cmake() {
    echo "==== 配置 CMake ===="

    if [ ! -d "$BUILD_DIR" ]; then
        mkdir -p "$BUILD_DIR"
    fi

    cd "$BUILD_DIR"

    echo "正在配置 CMake..."
    cmake "${ROOT_PATH}" \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_RUNTIME_OUTPUT_DIRECTORY="${BIN_DIR}" \
        -DCMAKE_ARCHIVE_OUTPUT_DIRECTORY="${BIN_DIR}" \
        -DCMAKE_LIBRARY_OUTPUT_DIRECTORY="${BIN_DIR}"

    cd "$ROOT_PATH"
    echo "CMake 配置完成。"
}

function build_component() {
    echo "==== 编译 ${COMPONENT} ===="

    cd "$BUILD_DIR"

    echo "正在编译 ${COMPONENT} (使用 ${NPROC} 个线程)..."
    make -j"$NPROC" "$COMPONENT"

    cd "$ROOT_PATH"
    echo "${COMPONENT} 编译完成。"
}

function clean_build() {
    echo "==== 清理构建文件 ===="

    if [ -d "$BUILD_DIR" ]; then
        rm -rf "$BUILD_DIR"
        echo "已清理构建目录：$BUILD_DIR"
    else
        echo "构建目录不存在，无需清理。"
    fi

    echo "清理完成。"
}

function show_help() {
    echo "用法：$0 {build|clean|rebuild}"
    echo ""
    echo "命令："
    echo "  build    - 配置并编译 ${COMPONENT} (默认)"
    echo "  clean    - 清理构建目录"
    echo "  rebuild  - 清理后重新编译"
    echo ""
    echo "示例："
    echo "  $0 build    # 编译 ${COMPONENT}"
    echo "  $0 clean    # 清理构建"
    echo "  $0 rebuild  # 重新编译"
}

# ==========================================
# 3. 命令行参数解析
# ==========================================
ACTION="${1:-build}"

case "$ACTION" in
    build)
        echo "=========================================="
        echo "开始构建 ${COMPONENT}"
        echo "根目录：$ROOT_PATH"
        echo "构建目录：$BUILD_DIR"
        echo "输出目录：$BIN_DIR"
        echo "=========================================="
        
        check_dependencies
        configure_cmake
        build_component
        
        echo "=========================================="
        echo "构建完成！"
        echo "=========================================="
        ;;
    clean)
        clean_build
        ;;
    rebuild)
        echo "=========================================="
        echo "重新构建 ${COMPONENT}"
        echo "=========================================="
        clean_build
        check_dependencies
        configure_cmake
        build_component
        echo "=========================================="
        echo "重新构建完成！"
        echo "=========================================="
        ;;
    help|--help|-h)
        show_help
        ;;
    *)
        echo "错误：未知命令 '$ACTION'"
        echo ""
        show_help
        exit 1
        ;;
esac
