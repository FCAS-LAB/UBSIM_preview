add_executable(memstim "${CMAKE_CURRENT_SOURCE_DIR}/memstim.cc")
target_include_directories(memstim PRIVATE "${PROJECT_SOURCE_DIR}/sims/common")
target_link_libraries(memstim PRIVATE ubsim)
