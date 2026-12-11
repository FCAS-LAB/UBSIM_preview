# UMMU-Decoder Module - Unified Memory Management Unit with Decoder
# Provides address translation and routing for Gem5/NS3-UB/Ramulator integration
#
# Architecture:
# - UMMU-Decoder: Independent component that handles memory requests from Gem5
# - PortHandler: Pluggable port abstraction for Gem5/GA/Ramulator/NS3-UB connections
# - Address caching: Local cache of GA table entries for current node

add_library(ubsim_ummu_decoder STATIC
    ummu_decoder.cc
    port_handler.cc
)

target_include_directories(ubsim_ummu_decoder PUBLIC
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(ubsim_ummu_decoder PUBLIC
    ubsim
    spdlog::spdlog
    fmt::fmt
)

# UMMU-Decoder executable
add_executable(ummu_decoder main.cc)
target_link_libraries(ummu_decoder ubsim_ummu_decoder ubsim)
