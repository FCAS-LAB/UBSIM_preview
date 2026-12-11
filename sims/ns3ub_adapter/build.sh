#!/bin/bash

# 设置严格模式
set -euo pipefail

# --- 1. 路径环境准备 ---
SCRIPT_DIR=$(cd "$(dirname "$0")"; pwd)
SIMS_DIR=$(cd "$SCRIPT_DIR/.."; pwd)
REPO_ROOT=$(cd "$SIMS_DIR/.."; pwd)

DEFAULT_TARGET_DIR="$SIMS_DIR/ns-3-ub"
LEGACY_TARGET_DIR="$REPO_ROOT/ns-3-ub"
TARGET_DIR="${NS3UB_DIR:-}"
if [ -z "$TARGET_DIR" ]; then
    if [ -d "$LEGACY_TARGET_DIR" ] && [ ! -d "$DEFAULT_TARGET_DIR" ]; then
        TARGET_DIR="$LEGACY_TARGET_DIR"
    else
        TARGET_DIR="$DEFAULT_TARGET_DIR"
    fi
fi
PATCH_FILE="$SCRIPT_DIR/ns3ub.patch"
TARGET_TAG="v1.0.0"
NS3UBTOOLS_DIR="$TARGET_DIR/scratch/ns-3-ub-tools"
NS3UBTOOLS_PATCH_FILE="$SCRIPT_DIR/ns3ub-tools.patch"
MLP_OVERLAY_DIR="$REPO_ROOT/repro/on_demand_shard_mlp/ns3ub_overlay"

echo "==== 正在初始化环境 ===="
echo "仓库根路径: $REPO_ROOT"
echo "ns-3-ub 路径: $TARGET_DIR"
export UBSIM_PATH="$REPO_ROOT"

function ensure_ubsim_core() {
    local lib_path="$REPO_ROOT/bin/libubsim.a"
    if [ -f "$lib_path" ]; then
        echo "检测到 UBSIM core library: $lib_path"
        return
    fi

    echo "未检测到 $lib_path，先构建 UBSIM core library..."
    cmake -S "$REPO_ROOT" -B "$REPO_ROOT/build" \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_RUNTIME_OUTPUT_DIRECTORY="$REPO_ROOT/bin" \
        -DCMAKE_ARCHIVE_OUTPUT_DIRECTORY="$REPO_ROOT/bin" \
        -DCMAKE_LIBRARY_OUTPUT_DIRECTORY="$REPO_ROOT/bin"
    cmake --build "$REPO_ROOT/build" --target ubsim --parallel "$(nproc)"
}

ensure_ubsim_core

# --- 2. 拉取代码并切换 Tag ---
if [ -d "$TARGET_DIR" ]; then
    echo "检测到目标目录已存在，跳过代码拉取步骤..."
else
    echo "正在克隆 ns-3-ub 仓库..."
    git clone --recursive --branch "$TARGET_TAG" https://gitcode.com/open-usim/ns-3-ub.git "$TARGET_DIR"
    git -C "$TARGET_DIR" submodule update --init --recursive
fi

if [ -d "$TARGET_DIR/.git" ]; then
    echo "==== Resetting ns-3-ub to $TARGET_TAG before applying UBSIM patch ===="
    git -C "$TARGET_DIR" config --global --add safe.directory "$TARGET_DIR" || true
    git -C "$TARGET_DIR" checkout "$TARGET_TAG"
    git -C "$TARGET_DIR" reset --hard "$TARGET_TAG"
    git -C "$TARGET_DIR" clean -fd
    git -C "$TARGET_DIR" submodule update --init --recursive
fi

# --- 3. 应用 Patch ---
echo "==== 正在应用补丁 ===="
cd "$TARGET_DIR"
git config --global --add safe.directory "$TARGET_DIR" || true
if [ -f "$PATCH_FILE" ]; then
    # 尝试应用补丁
    if git apply --check "$PATCH_FILE" > /dev/null 2>&1; then
        git apply "$PATCH_FILE"
        echo "补丁应用成功。"
    else
        echo "提示：补丁可能已经应用过，跳过此步。"
    fi
else
    echo "警告：未找到补丁文件 $PATCH_FILE"
fi

echo "==== 正在应用NS3UB TOOLS补丁 ===="
cd "$NS3UBTOOLS_DIR"
git config --global --add safe.directory "$NS3UBTOOLS_DIR" || true

# 默认版本较老，切换到 b8667，与ZJ代码仓保持一致
git checkout b8667a65b71fd33b948a160226db93d130d2201d
git reset --hard b8667a65b71fd33b948a160226db93d130d2201d
git clean -fd
if [ -f "$NS3UBTOOLS_PATCH_FILE" ]; then
    # 尝试应用补丁
    if git apply --check "$NS3UBTOOLS_PATCH_FILE" > /dev/null 2>&1; then
        git apply "$NS3UBTOOLS_PATCH_FILE"
        echo "补丁应用成功。"
    else
        echo "提示：补丁可能已经应用过，跳过此步。"
    fi
else
    echo "警告：未找到补丁文件 $NS3UBTOOLS_PATCH_FILE"
fi

# --- 4. 迁移适配器文件 ---
echo "==== 正在迁移适配器文件 ===="
DEST_SRC_DIR="$TARGET_DIR/src/ubsim"
mkdir -p "$DEST_SRC_DIR" || { echo "错误：无法创建目标目录 $DEST_SRC_DIR"; exit 1; }

FILES_TO_COPY=("ubsim-memdev.cc" "ubsim-memdev.h" "ubsim-gm-gw-control.cc" "ubsim-gm-gw-control.h" "CMakeLists.txt")
for file in "${FILES_TO_COPY[@]}"; do
    if [ -f "$SCRIPT_DIR/$file" ]; then
        cp -f "$SCRIPT_DIR/$file" "$DEST_SRC_DIR/" || {
            echo "错误：无法复制文件 $file 到 $DEST_SRC_DIR (检查权限或磁盘空间)"
            exit 1
        }
        echo "已同步: $file -> $DEST_SRC_DIR/"
    else
        echo "错误：找不到源文件 $SCRIPT_DIR/$file"
        exit 1
    fi
done

echo "==== 正在同步 UBSIM adapter 公共头文件 ===="
rm -rf "$DEST_SRC_DIR/adapter"
mkdir -p "$DEST_SRC_DIR/adapter"
for dir in channel logging message port timing utils; do
    if [ -d "$REPO_ROOT/src/adapter/$dir" ]; then
        cp -a "$REPO_ROOT/src/adapter/$dir" "$DEST_SRC_DIR/adapter/"
        echo "已同步: src/adapter/$dir -> $DEST_SRC_DIR/adapter/$dir"
    else
        echo "错误：找不到 adapter 目录 $REPO_ROOT/src/adapter/$dir"
        exit 1
    fi
done

echo "adapter overlay 文件检查:"
find "$DEST_SRC_DIR/adapter" -maxdepth 3 -type f | sort | sed "s#^$DEST_SRC_DIR/##" | head -50

for required in \
    "$DEST_SRC_DIR/ubsim-gm-gw-control.h" \
    "$DEST_SRC_DIR/adapter/port/memory_port.h" \
    "$DEST_SRC_DIR/adapter/message/memory_message.h" \
    "$DEST_SRC_DIR/adapter/utils/port_params_loader.h"; do
    if [ ! -f "$required" ]; then
        echo "错误：overlay 缺少必要文件 $required"
        exit 1
    fi
done

if [ -f "$SCRIPT_DIR/ub-ubsim-host.cc" ]; then
    cp -f "$SCRIPT_DIR/ub-ubsim-host.cc" "$TARGET_DIR/scratch/ub-ubsim-host.cc" || {
        echo "错误：无法复制 ub-ubsim-host.cc 到 $TARGET_DIR/scratch/"
        exit 1
    }
    echo "已同步: ub-ubsim-host.cc -> $TARGET_DIR/scratch/"
fi

UB_MEMORY_MANAGER_DST="$TARGET_DIR/src/unified-bus/model/protocol/ub-memory-manager.cc"
if [ -f "$SCRIPT_DIR/ub-memory-manager.cc" ]; then
    cp -f "$SCRIPT_DIR/ub-memory-manager.cc" "$UB_MEMORY_MANAGER_DST" || {
        echo "错误：无法复制 ub-memory-manager.cc 到 $UB_MEMORY_MANAGER_DST"
        exit 1
    }
    echo "已同步: ub-memory-manager.cc -> $UB_MEMORY_MANAGER_DST"
fi

UB_MEMORY_MANAGER_HEADER_DST="$TARGET_DIR/src/unified-bus/model/protocol/ub-memory-manager.h"
if [ -f "$SCRIPT_DIR/ub-memory-manager.h" ]; then
    cp -f "$SCRIPT_DIR/ub-memory-manager.h" "$UB_MEMORY_MANAGER_HEADER_DST" || {
        echo "错误：无法复制 ub-memory-manager.h 到 $UB_MEMORY_MANAGER_HEADER_DST"
        exit 1
    }
    echo "已同步: ub-memory-manager.h -> $UB_MEMORY_MANAGER_HEADER_DST"
fi

UB_CMAKE="$TARGET_DIR/src/unified-bus/CMakeLists.txt"
if [ -f "$UB_CMAKE" ]; then
    if ! grep -q 'model/protocol/ub-memory-manager.cc' "$UB_CMAKE"; then
        perl -0pi -e 's!(\n\tmodel/protocol/ub-flow-control\.cc\n)!\1\tmodel/protocol/ub-memory-manager.cc\n!' "$UB_CMAKE"
        echo "Added ub-memory-manager.cc to unified-bus SOURCE_FILES"
    fi
    if ! grep -q 'model/protocol/ub-memory-manager.h' "$UB_CMAKE"; then
        perl -0pi -e 's!(\n\tmodel/protocol/ub-flow-control\.h\n)!\1\tmodel/protocol/ub-memory-manager.h\n!' "$UB_CMAKE"
        echo "Added ub-memory-manager.h to unified-bus HEADER_FILES"
    fi
    if ! grep -q 'ns3ubsim' "$UB_CMAKE"; then
        perl -0pi -e 's!(\n\s*\$\{mpi_libraries\}\n)!\1                    \${libpoint-to-point}\n                    \${libconfig-store}\n                    ns3ubsim\n!' "$UB_CMAKE"
        echo "Added ns3ubsim link dependency to unified-bus"
    fi
fi

if [ -d "$MLP_OVERLAY_DIR/tools/mlp_sync_sweep" ]; then
    echo "==== 正在同步 MLP shard-reduce demo overlay ===="
    mkdir -p "$TARGET_DIR/tools"
    rm -rf "$TARGET_DIR/tools/mlp_sync_sweep/scripts" "$TARGET_DIR/tools/mlp_sync_sweep/mlp_bench_bins"
    mkdir -p "$TARGET_DIR/tools/mlp_sync_sweep"
    cp -a "$MLP_OVERLAY_DIR/tools/mlp_sync_sweep/scripts" "$TARGET_DIR/tools/mlp_sync_sweep/"
    cp -a "$MLP_OVERLAY_DIR/tools/mlp_sync_sweep/mlp_bench_bins" "$TARGET_DIR/tools/mlp_sync_sweep/"
    echo "已同步: MLP demo scripts and benchmark sources -> $TARGET_DIR/tools/mlp_sync_sweep/"
fi

# --- 5. 编译构建 ---
echo "==== 正在配置与构建 ns-3-ub (Tag: $TARGET_TAG) ===="
cd "$TARGET_DIR"

# 赋予 ns3 脚本执行权限（防止拉下来的代码权限不对）
chmod +x ./ns3

rm -rf cmake-cache build
./ns3 configure -- -DCMAKE_EXE_LINKER_FLAGS=-pthread -DCMAKE_SHARED_LINKER_FLAGS=-pthread
./ns3 build

echo "==== 构建完成！ ===="
