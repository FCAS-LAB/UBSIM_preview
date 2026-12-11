add_executable(basicmem "${CMAKE_CURRENT_SOURCE_DIR}/basicmem.cc")
target_include_directories(basicmem PRIVATE "${PROJECT_SOURCE_DIR}/sims/common")
target_link_libraries(basicmem PRIVATE ubsim)
