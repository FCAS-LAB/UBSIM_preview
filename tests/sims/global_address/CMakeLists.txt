add_ubsim_test(ga_tests ga_adapter_tests.cc)
target_include_directories(ga_tests
    PRIVATE
        ${PROJECT_SOURCE_DIR}/sims/global_address
)
target_link_libraries(ga_tests PRIVATE ubsim_ga)