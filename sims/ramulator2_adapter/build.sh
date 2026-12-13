#!/bin/bash

# 设置严格模式：遇到任何错误立即退出
set -e

# ==========================================
# 1. 路径定义
# ==========================================
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_PATH="$(cd "$SCRIPT_DIR/../.." && pwd)"
RAMULATOR2_DIR="${ROOT_PATH}/sims/ramulator2"
RAMULATOR2_SRC="${RAMULATOR2_DIR}/src"
UBSIM_TARGET_DIR="${RAMULATOR2_SRC}/ubsim"
PATCH_FILE="${SCRIPT_DIR}/fix_hbm3_diff.patch"
FMT_COMPAT_PATCH_FILE="${SCRIPT_DIR}/fmt_compat.patch"
COMPILER_COMPAT_PATCH_FILE="${SCRIPT_DIR}/compiler_compat.patch"
BIN_DIR="${ROOT_PATH}/bin"

# Ramulator2 仓库配置
RAMULATOR2_REPO="https://github.com/CMU-SAFARI/ramulator2.git"
RAMULATOR2_TAG="5e58d25f1a6efbbe6a4dceb42025d4af43fc75c6"

# 编译选项
NPROC="${JOBS:-$(nproc)}"

function ensure_system_deps() {
    local missing=()

    ldconfig -p 2>/dev/null | grep -q "libyaml-cpp" || missing+=("libyaml-cpp-dev")
    ldconfig -p 2>/dev/null | grep -q "libzmq" || missing+=("libzmq3-dev")
    ldconfig -p 2>/dev/null | grep -q "libspdlog" || missing+=("libspdlog-dev")
    ldconfig -p 2>/dev/null | grep -q "libfmt" || missing+=("libfmt-dev")

    if [ "${#missing[@]}" -eq 0 ]; then
        return
    fi

    if [ "$(id -u)" -ne 0 ]; then
        echo "Missing runtime/build packages: ${missing[*]}"
        echo "Please install them first, or run this script as root inside the container."
        exit 1
    fi

    echo "Installing missing runtime/build packages: ${missing[*]}"
    export DEBIAN_FRONTEND=noninteractive
    apt-get update
    apt-get install -y "${missing[@]}"
}

# ==========================================
# 2. 功能函数定义
# ==========================================
function cleanup() {
    echo "--- 清理 ramulator2 目录 ---"
    rm -rf "$RAMULATOR2_DIR"
    echo "清理完毕。"
}

function checkout_pinned_commit() {
    local dir="$1"
    local rev="$2"
    local cur

    cur=$(git -C "$dir" rev-parse HEAD 2>/dev/null || true)
    if [ "$cur" = "$rev" ]; then
        return 0
    fi

    echo "现有检出不在目标版本（当前: ${cur:-未知}），切换到 ${rev} ..."
    git -C "$dir" fetch --all --tags >/dev/null 2>&1 || true
    git -C "$dir" checkout -q "$rev"
}

function clone_ramulator2() {
    echo "==== 准备 Ramulator2 仓库 ===="
    echo "根目录：$ROOT_PATH"
    echo "目标目录：$RAMULATOR2_DIR"

    # 优先复用已有检出（例如 git submodule 拉下来的源码），避免重复克隆。
    if [ -e "$RAMULATOR2_DIR/.git" ]; then
        if checkout_pinned_commit "$RAMULATOR2_DIR" "$RAMULATOR2_TAG"; then
            echo "复用已有 ramulator2 检出，当前 commit: ${RAMULATOR2_TAG}"
            return
        fi
        echo "无法复用已有检出，清理后重新克隆..."
        cleanup
    elif [ -d "$RAMULATOR2_DIR" ]; then
        echo "检测到非 git 的 ramulator2 目录，清理后重新克隆..."
        cleanup
    fi

    echo "正在克隆 ${RAMULATOR2_REPO}..."
    git clone "$RAMULATOR2_REPO" "$RAMULATOR2_DIR"

    cd "$RAMULATOR2_DIR"
    echo "checkout 到指定 commit ${RAMULATOR2_TAG}..."
    git checkout "$RAMULATOR2_TAG"

    cd "$ROOT_PATH"
    echo "Ramulator2 克隆完成。"
}

function sync_adapter_files() {
    echo "==== 同步适配器文件 ===="

    # 创建 ubsim 目录
    mkdir -p "$UBSIM_TARGET_DIR"

    # 复制必要的文件
    for file in "ramulator2_adapter.cc" "ramulator2_adapter.h" "CMakeLists.txt"; do
        if [ -f "${SCRIPT_DIR}/${file}" ]; then
            cp -f "${SCRIPT_DIR}/${file}" "${UBSIM_TARGET_DIR}/"
            echo "已复制：${file}"
        else
            echo "错误：找不到源文件 ${SCRIPT_DIR}/${file}"
            exit 1
        fi
    done
}

function apply_patch() {
    echo "==== 应用补丁 ===="

    cd "$RAMULATOR2_DIR"

    if [ ! -f "$PATCH_FILE" ]; then
        echo "错误：找不到补丁文件 $PATCH_FILE"
        exit 1
    fi

    if git apply --ignore-space-change --ignore-whitespace --check "$PATCH_FILE" 2>/dev/null; then
        echo "补丁检查通过，开始应用..."
        git apply --ignore-space-change --ignore-whitespace "$PATCH_FILE"
        echo "补丁应用成功。"
    # 后续 adapter 目标配置会改写这两个 CMake 文件，不能用其旧上下文
    # 反向检查。检查其接入标记，其余源码仍须完整通过反向补丁检查。
    elif git apply --ignore-space-change --ignore-whitespace --reverse --check \
            --exclude=CMakeLists.txt --exclude=src/CMakeLists.txt "$PATCH_FILE" 2>/dev/null \
        && grep -Fq 'find_package(spdlog REQUIRED)' CMakeLists.txt \
        && grep -Fq 'PUBLIC fmt' CMakeLists.txt \
        && grep -Fq 'PUBLIC spdlog::spdlog' CMakeLists.txt \
        && grep -Fq 'ENV{ROOT_PATH}' CMakeLists.txt \
        && grep -Fq 'add_subdirectory(ubsim)' src/CMakeLists.txt; then
        echo "补丁已应用，跳过。"
    else
        echo "错误：补丁与当前源码冲突，请检查固定版本和本地变更。"
        exit 1
    fi

    cd "$ROOT_PATH"
}

function apply_fmt_compat_patch() {
    echo "==== 应用 fmt/spdlog 兼容补丁 ===="

    cd "$RAMULATOR2_DIR"

    if [ ! -f "$FMT_COMPAT_PATCH_FILE" ]; then
        echo "错误：找不到补丁文件 $FMT_COMPAT_PATCH_FILE"
        exit 1
    fi

    if git apply --ignore-space-change --ignore-whitespace --check "$FMT_COMPAT_PATCH_FILE" 2>/dev/null; then
        git apply --ignore-space-change --ignore-whitespace "$FMT_COMPAT_PATCH_FILE"
        echo "fmt/spdlog 兼容补丁应用成功。"
    else
        echo "fmt/spdlog 兼容补丁可能已经应用过，跳过此步。"
    fi

    cd "$ROOT_PATH"
}

function apply_compiler_compat_patch() {
    echo "==== 应用编译器兼容补丁 ===="

    cd "$RAMULATOR2_DIR"

    if [ ! -f "$COMPILER_COMPAT_PATCH_FILE" ]; then
        echo "错误：找不到补丁文件 $COMPILER_COMPAT_PATCH_FILE"
        exit 1
    fi

    if git apply --ignore-space-change --ignore-whitespace --check "$COMPILER_COMPAT_PATCH_FILE" 2>/dev/null; then
        git apply --ignore-space-change --ignore-whitespace "$COMPILER_COMPAT_PATCH_FILE"
        echo "编译器兼容补丁应用成功。"
    else
        echo "编译器兼容补丁可能已经应用过，跳过此步。"
    fi

    cd "$ROOT_PATH"
}

function apply_adapter_build_target_patch() {
    echo "==== 应用 adapter 构建目标补丁 ===="

    cd "$RAMULATOR2_DIR"

    python3 - <<'PY'
from pathlib import Path

root = Path.cwd()
cmake = root / "CMakeLists.txt"
text = cmake.read_text()

text = text.replace('''message("Configuring yaml-cpp...")
option(YAML_CPP_BUILD_CONTRIB "Enable yaml-cpp contrib in library" OFF)
option(YAML_CPP_BUILD_TOOLS "Enable parse tools" OFF)
option(YAML_BUILD_SHARED_LIBS "Build yaml-cpp as a shared library" OFF)
FetchContent_Declare(
  yaml-cpp                             
  GIT_REPOSITORY https://github.com/jbeder/yaml-cpp.git
  GIT_TAG        yaml-cpp-0.7.0                        
  SOURCE_DIR     ${CMAKE_SOURCE_DIR}/ext/yaml-cpp
)
FetchContent_MakeAvailable(yaml-cpp)
include_directories(${yaml-cpp_SOURCE_DIR}/include)
message("Done configuring yaml-cpp.")''', '''message("Configuring system yaml-cpp...")
find_package(yaml-cpp REQUIRED)
message("Done configuring system yaml-cpp.")''')

text = text.replace('''message("Configuring argparse...")
FetchContent_Declare(
    argparse
    GIT_REPOSITORY https://github.com/p-ranav/argparse.git
    GIT_TAG        v2.9     
    SOURCE_DIR     ${CMAKE_SOURCE_DIR}/ext/argparse
)
FetchContent_MakeAvailable(argparse)
include_directories(${argparse_SOURCE_DIR}/include)
message("Done configuring argparse.")''', '''option(BUILD_RAMULATOR_EXE "Build Ramulator2 CLI executable" ON)
if(BUILD_RAMULATOR_EXE)
  message("Configuring argparse...")
  FetchContent_Declare(
      argparse
      GIT_REPOSITORY https://github.com/p-ranav/argparse.git
      GIT_TAG        v2.9
      SOURCE_DIR     ${CMAKE_SOURCE_DIR}/ext/argparse
  )
  FetchContent_MakeAvailable(argparse)
  include_directories(${argparse_SOURCE_DIR}/include)
  message("Done configuring argparse.")
endif()''')

text = text.replace('''add_executable(ramulator-exe)
target_link_libraries(
  ramulator-exe 
  # PRIVATE -Wl,--whole-archive ramulator -Wl,--no-whole-archive 
  PRIVATE ramulator
  PRIVATE argparse
)

set_target_properties(
  ramulator-exe
  PROPERTIES 
  OUTPUT_NAME ramulator2
)''', '''if(BUILD_RAMULATOR_EXE)
  add_executable(ramulator-exe)
  target_link_libraries(
    ramulator-exe
    # PRIVATE -Wl,--whole-archive ramulator -Wl,--no-whole-archive
    PRIVATE ramulator
    PRIVATE argparse
  )

  set_target_properties(
    ramulator-exe
    PROPERTIES
    OUTPUT_NAME ramulator2
  )
endif()''')

cmake.write_text(text)

src_cmake = root / "src" / "CMakeLists.txt"
src_text = src_cmake.read_text()
src_text = src_text.replace('''target_sources(
  ramulator-exe
  PRIVATE 
  main.cpp
)''', '''if(BUILD_RAMULATOR_EXE)
  target_sources(
    ramulator-exe
    PRIVATE
    main.cpp
  )
endif()''')
src_cmake.write_text(src_text)
PY

    echo "adapter 构建目标补丁应用成功。"

    cd "$ROOT_PATH"
}

function build_ramulator2() {
    echo "==== 编译 Ramulator2 ===="

    cd "$RAMULATOR2_DIR"

    # 使用 ramulator2 目录下的 build 目录
    mkdir -p build
    cd build

    # 配置 CMake
    echo "正在配置 CMake..."
    ROOT_PATH="$ROOT_PATH" cmake .. \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX="${BIN_DIR}" \
        -DBUILD_RAMULATOR_EXE=OFF \
        -DBUILD_TESTING=OFF

    echo "CMake 配置完成。"

    cd "$ROOT_PATH"
}

function build_ramulator2_adapter() {
    echo "==== 编译 Ramulator2 Adapter ===="

    cd "$RAMULATOR2_DIR/build"

    # 使用同一 cmake 构建，添加适配器目标
    echo "正在编译适配器..."
    make -j"$NPROC" ramulator2_adapter

    # 复制可执行文件到 bin 目录
    echo "复制可执行文件到 ${BIN_DIR}..."
    mkdir -p "$BIN_DIR"

    # 优先使用 src/ubsim/ramulator2_adapter（UBSIM 适配器）
    if [ -f "src/ubsim/ramulator2_adapter" ]; then
        cp -f "src/ubsim/ramulator2_adapter" "${BIN_DIR}/"
        echo "已复制：src/ubsim/ramulator2_adapter"
    elif [ -f "ramulator2_adapter" ]; then
        cp -f "ramulator2_adapter" "${BIN_DIR}/"
        echo "已复制：ramulator2_adapter"
    else
        echo "错误：未找到 ramulator2_adapter 可执行文件"
        exit 1
    fi

    install_adapter_wrapper

    cd "$ROOT_PATH"
}

function install_adapter_wrapper() {
    local real_bin="${BIN_DIR}/ramulator2_adapter.real"
    mv -f "${BIN_DIR}/ramulator2_adapter" "$real_bin"

    find "$RAMULATOR2_DIR/build" -name 'libramulator.so*' -exec cp -P {} "$BIN_DIR/" \;

    cat > "${BIN_DIR}/ramulator2_adapter" <<EOF
#!/usr/bin/env bash
SCRIPT_DIR="\$(cd "\$(dirname "\${BASH_SOURCE[0]}")" && pwd)"
ROOT_PATH="\$(cd "\$SCRIPT_DIR/.." && pwd)"
export LD_LIBRARY_PATH="\$SCRIPT_DIR:\$ROOT_PATH/sims/ramulator2/build:\$ROOT_PATH/sims/ramulator2/build/src:\$ROOT_PATH/sims/ramulator2:\${LD_LIBRARY_PATH:-}"
exec "\$SCRIPT_DIR/ramulator2_adapter.real" "\$@"
EOF
    chmod +x "${BIN_DIR}/ramulator2_adapter" "$real_bin"

    local runtime_ld="${BIN_DIR}:${RAMULATOR2_DIR}/build:${RAMULATOR2_DIR}/build/src:${RAMULATOR2_DIR}:${LD_LIBRARY_PATH:-}"
    if LD_LIBRARY_PATH="$runtime_ld" ldd "$real_bin" | grep -q "not found"; then
        echo "ERROR: ramulator2_adapter still has missing shared libraries:"
        LD_LIBRARY_PATH="$runtime_ld" ldd "$real_bin" | grep "not found" || true
        exit 1
    fi
}

function clean_build() {
    echo "--- 清理构建文件 ---"
    if [ -d "${SCRIPT_DIR}/build" ]; then
        rm -rf "${SCRIPT_DIR}/build"
    fi
    if [ -d "$RAMULATOR2_DIR/build" ]; then
        rm -rf "$RAMULATOR2_DIR/build"
    fi
    echo "清理完毕。"
}

# ==========================================
# 3. 命令行参数解析
# ==========================================
ACTION="${1:-build}"

case "$ACTION" in
    build)
        echo "=========================================="
        echo "开始构建 Ramulator2 Adapter"
        echo "根目录：$ROOT_PATH"
        echo "=========================================="
        ensure_system_deps
        clone_ramulator2
        sync_adapter_files
        apply_patch
        apply_fmt_compat_patch
        apply_compiler_compat_patch
        apply_adapter_build_target_patch
        build_ramulator2
        build_ramulator2_adapter
        echo "=========================================="
        echo "构建完成！"
        echo "可执行文件位置：${BIN_DIR}/ramulator2_adapter"
        ls -la "${BIN_DIR}/ramulator2_adapter"
        echo "=========================================="
        ;;
    clean)
        clean_build
        ;;
    *)
        echo "用法：$0 {build|clean}"
        exit 1
        ;;
esac
