set(ubsim_path $ENV{UBSIM_PATH})

include_directories(${CMAKE_CURRENT_SOURCE_DIR})
include_directories(${ubsim_path}/src)

find_package(fmt REQUIRED)
find_package(spdlog REQUIRED)

find_library(ZMQ_LIB NAMES zmq libzmq REQUIRED)

build_lib(
  LIBNAME ns3ubsim
  SOURCE_FILES
    ubsim-memdev.cc
    ubsim-network-control.cc
  HEADER_FILES
    ubsim-memdev.h
    ubsim-network-control.h
  LIBRARIES_TO_LINK ${libinternet}
                    ${libnetwork}
                    ${ubsim_path}/bin/libubsim.a
                    ${ZMQ_LIB}
                    spdlog::spdlog
                    fmt::fmt
)
