#!/bin/bash

# 设置严格模式：遇到任何错误立即退出
set -e
# 确保管道中任何一个命令失败都会导致整个管道返回失败状态
set -o pipefail

# ==========================================
# 1. 路径定义
# ==========================================
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_PATH="$(cd "$SCRIPT_DIR/.." && pwd)"
WORKSPACE="${UBSIM_WORKSPACE:-$HOME/UBSIM_Workspace}"
LOG_DIR="${UBSIM_LOG_ROOT:-${WORKSPACE}/logs}"

# 组件列表
COMPONENTS=(
    "ummu_decoder"
    "global_address"
    "basicmem"
    "memstim"
    "ns3ub_adapter"
    "ramulator2_adapter"
    "gem5_adapter"
)

# 组件描述
declare -A COMPONENT_DESC=(
    ["ummu_decoder"]="统一内存管理单元解码器"
    ["global_address"]="全局地址管理器"
    ["basicmem"]="基础内存模拟器"
    ["memstim"]="内存激励生成器"
    ["ns3ub_adapter"]="NS3-UB 适配器"
    ["ramulator2_adapter"]="Ramulator2 适配器"
    ["gem5_adapter"]="Gem5 适配器"
)

# 编译失败的组件列表
declare -a FAILED_COMPONENTS=()
declare -a FAILED_LOGS=()

# 编译成功的组件列表
declare -a SUCCESS_COMPONENTS=()

# 本次构建的日志目录（按时间戳创建）
BUILD_LOG_DIR=""

# ==========================================
# 2. 功能函数定义
# ==========================================

function get_component_dir() {
    local component=$1
    echo "${ROOT_PATH}/sims/${component}"
}

function get_build_script() {
    local component=$1
    echo "$(get_component_dir $component)/build.sh"
}

function init_build_log_dir() {
    if [ -z "$BUILD_LOG_DIR" ]; then
        local timestamp=$(date +%Y%m%d_%H%M%S)
        BUILD_LOG_DIR="${LOG_DIR}/build_${timestamp}"
        mkdir -p "$BUILD_LOG_DIR"
        echo "日志目录：$BUILD_LOG_DIR"
    fi
}

function build_component() {
    local component=$1
    local build_script=$(get_build_script "$component")
    
    if [ -f "$build_script" ]; then
        echo "==== 编译 ${component} ===="
        echo "使用构建脚本：$build_script"
        
        # 确保日志目录已创建
        init_build_log_dir
        
        # 生成日志文件名
        local log_file="${BUILD_LOG_DIR}/${component}.log"
        
        # 执行编译并记录日志（同时输出到终端和日志文件）
        if bash "$build_script" build 2>&1 | tee "$log_file"; then
            echo "${component} 编译完成。"
            SUCCESS_COMPONENTS+=("$component")
        else
            echo "错误：${component} 编译失败，日志已保存到：$log_file"
            FAILED_COMPONENTS+=("$component")
            FAILED_LOGS+=("$log_file")
        fi
    else
        echo "错误：${component} 的构建脚本不存在：$build_script"
        echo "请先创建构建脚本或手动编译。"
        FAILED_COMPONENTS+=("$component")
    fi
}

function print_build_summary() {
    echo ""
    echo "=========================================="
    echo "编译结果汇总"
    echo "=========================================="
    
    # 成功的组件
    if [ ${#SUCCESS_COMPONENTS[@]} -gt 0 ]; then
        echo "✓ 成功 (${#SUCCESS_COMPONENTS[@]})："
        for component in "${SUCCESS_COMPONENTS[@]}"; do
            echo "  - ${component}"
        done
    fi
    
    # 失败的组件
    if [ ${#FAILED_COMPONENTS[@]} -gt 0 ]; then
        echo ""
        echo "✗ 失败 (${#FAILED_COMPONENTS[@]})："
        for i in "${!FAILED_COMPONENTS[@]}"; do
            echo "  - ${FAILED_COMPONENTS[$i]}"
            echo "    日志：${FAILED_LOGS[$i]}"
        done
    fi
    
    echo "=========================================="
    
    if [ ${#FAILED_COMPONENTS[@]} -gt 0 ]; then
        return 1
    fi
    return 0
}

function print_log_dir() {
    if [ -n "$BUILD_LOG_DIR" ]; then
        echo ""
        echo "=========================================="
        echo "编译日志目录："
        echo "  $BUILD_LOG_DIR"
        echo "=========================================="
    fi
}

function show_help() {
    echo "用法：$0 {build|menu}"
    echo ""
    echo "命令："
    echo "  build <components>  - 编译指定组件（多个用空格分隔）"
    echo "  menu                - 交互式菜单选择组件"
    echo ""
    echo "可用组件："
    for component in "${COMPONENTS[@]}"; do
        echo "  - ${component}: ${COMPONENT_DESC[$component]}"
    done
    echo ""
    echo "示例："
    echo "  $0 build ummu_decoder              # 编译单个组件"
    echo "  $0 build ummu_decoder global_address   # 编译多个组件"
    echo "  $0 build all                       # 编译全部组件"
    echo "  $0 menu                            # 交互式选择"
}

function show_menu() {
    echo "=========================================="
    echo "     UBSIM Sim 组件编译菜单"
    echo "=========================================="
    echo ""
    echo "请选择要编译的组件（输入编号，多个用空格分隔）："
    echo ""
    
    local index=1
    for component in "${COMPONENTS[@]}"; do
        echo "  [$index] ${component} - ${COMPONENT_DESC[$component]}"
        ((index++))
    done
    echo "  [a] 全部编译"
    echo "  [q] 退出"
    echo ""
    echo -n "请输入选择: "
}

function interactive_menu() {
    while true; do
        show_menu
        
        read -e -r selection
        
        if [ -z "$selection" ]; then
            continue
        fi
        
        # 解析选择
        local selected=()
        local index=1
        for item in $selection; do
            if [ "$item" = "q" ]; then
                echo "退出"
                return
            elif [ "$item" = "a" ]; then
                selected=("${COMPONENTS[@]}")
                break
            elif [[ "$item" =~ ^[0-9]+$ ]]; then
                local idx=$((item - 1))
                if [ $idx -ge 0 ] && [ $idx -lt ${#COMPONENTS[@]} ]; then
                    selected+=("${COMPONENTS[$idx]}")
                fi
            else
                # 直接使用组件名
                for c in "${COMPONENTS[@]}"; do
                    if [ "$item" = "$c" ]; then
                        selected+=("$c")
                        break
                    fi
                done
            fi
        done
        
        if [ ${#selected[@]} -gt 0 ]; then
            # 去重
            local unique=($(printf '%s\n' "${selected[@]}" | sort -u))
            echo ""
            echo "将编译以下组件：${unique[*]}"
            echo ""
            
            for component in "${unique[@]}"; do
                build_component "$component"
            done
            
            echo "=========================================="
            echo "编译结束！"
            echo "=========================================="
            print_build_summary
            print_log_dir
            return
        fi
    done
}

# ==========================================
# 3. 命令行参数解析
# ==========================================
ACTION="${1:-menu}"
shift || true

case "$ACTION" in
    build)
        if [ $# -eq 0 ]; then
            echo "错误：请指定要编译的组件"
            echo ""
            show_help
            exit 1
        fi
        
        echo "=========================================="
        echo "开始构建 UBSIM Sim 组件"
        echo "根目录：$ROOT_PATH"
        echo "=========================================="
        
        if [ "$1" = "all" ]; then
            for component in "${COMPONENTS[@]}"; do
                build_component "$component"
            done
        else
            for component in "$@"; do
                build_component "$component"
            done
        fi
        
        echo "=========================================="
        echo "构建完成！"
        echo "=========================================="
        print_build_summary
        print_log_dir
        ;;
    menu)
        interactive_menu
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
