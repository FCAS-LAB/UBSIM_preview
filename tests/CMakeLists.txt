find_package(GTest QUIET)

if (NOT GTest_FOUND)
    include(FetchContent)
    FetchContent_Declare(
        googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.zip
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(googletest)
endif()

function(add_ubsim_test target_name source_file)
    add_executable(${target_name}
        ${source_file}
    )

    target_link_libraries(${target_name}
        PRIVATE
            ubsim
            GTest::gtest_main
    )

    add_test(NAME ${target_name} COMMAND ${target_name})
endfunction()

add_subdirectory(adapter)
add_subdirectory(sims)
