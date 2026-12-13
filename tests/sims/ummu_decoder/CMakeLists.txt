add_ubsim_test(ummu_decoder_tests ummu_decoder_tests.cc)
target_include_directories(ummu_decoder_tests
    PRIVATE
        ${PROJECT_SOURCE_DIR}/sims/ummu_decoder
)
target_link_libraries(ummu_decoder_tests PRIVATE ubsim_ummu_decoder)