add_library(ubsim STATIC)

file(GLOB UBSIM_CHANNEL_SRC "${CMAKE_CURRENT_SOURCE_DIR}/channel/*.cc")
file(GLOB UBSIM_PORT_SRC "${CMAKE_CURRENT_SOURCE_DIR}/port/*.cc")
file(GLOB UBSIM_MESSAGE_SRC "${CMAKE_CURRENT_SOURCE_DIR}/message/*.cc")
file(GLOB UBSIM_UTILS_SRC "${CMAKE_CURRENT_SOURCE_DIR}/utils/*.cc")
file(GLOB UBSIM_TIMING_SRC "${CMAKE_CURRENT_SOURCE_DIR}/timing/*.cc")

target_sources(ubsim PRIVATE
    ${UBSIM_CHANNEL_SRC}
    ${UBSIM_PORT_SRC}
    ${UBSIM_MESSAGE_SRC}
    ${UBSIM_UTILS_SRC}
    ${UBSIM_TIMING_SRC}
)

target_include_directories(ubsim
    PUBLIC
        "${CMAKE_SOURCE_DIR}/src"
        ${ZMQ_INCLUDE_DIRS}
)

target_link_directories(ubsim PUBLIC ${ZMQ_LIBRARY_DIRS})
target_compile_options(ubsim PRIVATE ${ZMQ_CFLAGS_OTHER})

target_link_libraries(ubsim
    PUBLIC
        ${ZMQ_LIBRARIES}
        Threads::Threads
        spdlog::spdlog
        fmt::fmt
)
