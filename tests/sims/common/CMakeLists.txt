add_ubsim_test(memory_common_tests memory_common_tests.cc)
target_include_directories(memory_common_tests
    PRIVATE
        ${PROJECT_SOURCE_DIR}/sims/common
)
