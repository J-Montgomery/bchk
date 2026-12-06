include(GoogleTest)
find_package(GTest REQUIRED)

function(add_bchk_test test_name)
    add_executable(${test_name} ${ARGN})
    target_compile_options(${test_name} PRIVATE -Wall -Wextra)
    target_compile_definitions(${test_name} PRIVATE
        BCHK_TEST_INCLUDE_DIR="$<TARGET_PROPERTY:bchk_headers,INTERFACE_INCLUDE_DIRECTORIES>"
        BCHK_TEST_SYSTEM_SUMMARIES_COUNT=${BCHK_SYSTEM_SUMMARIES_COUNT}
        "BCHK_TEST_SYSTEM_SUMMARIES=${BCHK_SYSTEM_SUMMARIES_QUOTED}"
    )
    target_include_directories(${test_name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${bchk_core_INCLUDE_DIRS})

    target_link_libraries(${test_name} PRIVATE
        bchk_core
        GTest::gtest
        GTest::gtest_main
    )
    gtest_discover_tests(${test_name})
endfunction()

add_bchk_test(basic_tests basic_tests.cpp)
add_bchk_test(doc_tests doc_tests.cpp)
add_bchk_test(flow_tests flow_tests.cpp)
add_bchk_test(rule_tests rule_tests.cpp)

add_test(
    NAME cli_tests
    COMMAND bash ${PROJECT_SOURCE_DIR}/testcases/run_cli_tests.sh
            $<TARGET_FILE:bchk>
)
set_tests_properties(cli_tests PROPERTIES
    WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
    TIMEOUT 300
)
