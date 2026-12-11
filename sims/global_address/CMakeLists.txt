# GA Module - Global Address for UBSIM

add_library(ubsim_ga STATIC
    global_address.cc
    global_address_adapter.cc
)

target_include_directories(ubsim_ga PUBLIC
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(ubsim_ga PUBLIC
    ubsim
    ubsim_ummu_decoder
    spdlog::spdlog
    fmt::fmt
)

# Main executable (standalone GA adapter)
add_executable(global_address main.cc)
target_link_libraries(global_address ubsim_ga ubsim)
