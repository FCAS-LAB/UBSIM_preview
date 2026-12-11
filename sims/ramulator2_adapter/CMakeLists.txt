# UBSIM Adapter CMakeLists.txt
message(STATUS "Configuring UBSIM adapter in ${CMAKE_CURRENT_SOURCE_DIR}")

# 1. 环境检查与路径初始化 (利用 FetchContent 或简单的定义检查)
set(ROOT_PATH "$ENV{ROOT_PATH}" CACHE PATH "UBSIM 根目录路径")
if(NOT ROOT_PATH)
    message(FATAL_ERROR "未定义 ROOT_PATH！请设置环境变量 ROOT_PATH")
endif()

# 2. 依赖项 (合并查找，现代 CMake 倾向于使用 target 链接)
find_package(PkgConfig REQUIRED)
pkg_check_modules(ZMQ REQUIRED IMPORTED_TARGET libzmq) # 使用 IMPORTED_TARGET 简化链接
find_package(spdlog REQUIRED)
find_package(fmt REQUIRED)
find_package(Threads REQUIRED)

# 3. 定义 ubsim 库 (合并条件逻辑)
set(UBSIM_LIB_PATH "${ROOT_PATH}/bin/libubsim.a")

if(EXISTS "${UBSIM_LIB_PATH}")
    add_library(ubsim STATIC IMPORTED GLOBAL)
    set_target_properties(ubsim PROPERTIES IMPORTED_LOCATION "${UBSIM_LIB_PATH}")
else()
    file(GLOB_RECURSE UBSIM_SOURCES "${ROOT_PATH}/src/adapter/*.cc") # 自动收集源文件更简洁
    add_library(ubsim STATIC ${UBSIM_SOURCES})
endif()

# 4. 配置接口属性 (替代 include_directories，将包含路径绑定到 target)
target_include_directories(ubsim INTERFACE
    ${CMAKE_SOURCE_DIR}
    ${ROOT_PATH}/sims/common
    ${ROOT_PATH}/src
)

# 5. 构建主程序
add_executable(ramulator2_adapter ramulator2_adapter.cc)

target_link_libraries(ramulator2_adapter
    PRIVATE
        ramulator
        ubsim
        spdlog::spdlog
        fmt::fmt
        PkgConfig::ZMQ
        Threads::Threads
)

# 6. RPATH 与其他属性
set_target_properties(ramulator2_adapter PROPERTIES
    BUILD_RPATH "${CMAKE_BINARY_DIR}"
    INSTALL_RPATH "/usr/lib/aarch64-linux-gnu"
    RPATH_USE_LINK_PATH TRUE
)

message(STATUS "UBSIM adapter configured: ROOT_PATH=${ROOT_PATH}")
