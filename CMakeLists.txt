cmake_minimum_required(VERSION 3.21)
project(echotrace VERSION 2.0.0 LANGUAGES C CXX)

option(ECHOTRACE_BUILD_TESTS "Build EchoTrace test executables" ON)
option(ECHOTRACE_BUILD_BENCH "Build EchoTrace benchmark executable" ON)
option(ECHOTRACE_ENABLE_SANITIZERS "Enable ASan/UBSan when supported" OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

include(cmake/ThirdParty.cmake)

find_package(Threads REQUIRED)

add_library(echotrace_lib STATIC
    src/core/language.cpp
    src/utilities/text.cpp
    src/utilities/io.cpp
    src/utilities/fs_traversal.cpp
    src/normalization/normalization.cpp
    src/fingerprint/hash.cpp
    src/fingerprint/winnow.cpp
    src/similarity/similarity.cpp
    src/similarity/indexing.cpp
    src/fragments/fragments.cpp
    src/graph/graph.cpp
    src/analysis/baseline.cpp
    src/analysis/clone_classifier.cpp
    src/analysis/function_matcher.cpp
    src/analysis/analysis.cpp
    src/analysis/benchmark.cpp
    src/parsing/ts_parser.cpp
    src/parsing/language_adapter.cpp
    src/parsing/document.cpp
    src/languages/c_adapter.cpp
    src/languages/cpp_adapter.cpp
    src/languages/python_adapter.cpp
    src/languages/java_adapter.cpp
    src/languages/javascript_adapter.cpp
    src/languages/typescript_adapter.cpp
    src/languages/adapter_registry.cpp
    src/reporting/reporting.cpp
)

target_include_directories(echotrace_lib
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_link_libraries(echotrace_lib
    PUBLIC
        tree_sitter_grammars
        nlohmann_json_vendor
        Threads::Threads
)

function(echotrace_apply_strict_warnings TARGET_NAME)
    if(MSVC)
        target_compile_options(${TARGET_NAME} PRIVATE /W4 /permissive- /utf-8)
    else()
        target_compile_options(${TARGET_NAME} PRIVATE
            -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion
            -Wnon-virtual-dtor -Wold-style-cast -Wcast-align
        )
    endif()
endfunction()

echotrace_apply_strict_warnings(echotrace_lib)

if(ECHOTRACE_ENABLE_SANITIZERS AND NOT MSVC)
    target_compile_options(echotrace_lib PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(echotrace_lib PUBLIC -fsanitize=address,undefined)
endif()

add_executable(echotrace src/cli/main.cpp)
target_link_libraries(echotrace PRIVATE echotrace_lib)
echotrace_apply_strict_warnings(echotrace)
if(MINGW AND NOT ECHOTRACE_ENABLE_SANITIZERS)
    target_link_options(echotrace PRIVATE -static)
endif()

if(ECHOTRACE_BUILD_BENCH)
    add_executable(echotrace_bench benchmarks/benchmark.cpp)
    target_link_libraries(echotrace_bench PRIVATE echotrace_lib)
    echotrace_apply_strict_warnings(echotrace_bench)
    if(MINGW AND NOT ECHOTRACE_ENABLE_SANITIZERS)
        target_link_options(echotrace_bench PRIVATE -static)
    endif()
endif()

if(ECHOTRACE_BUILD_TESTS)
    enable_testing()

    add_executable(echotrace_unit_tests
        tests/unit/test_main.cpp
        tests/unit/test_stage1_core.cpp
        tests/unit/test_stage2_parsing.cpp
        tests/unit/test_stage3_analysis.cpp
        tests/unit/test_stage4_graph.cpp
        tests/unit/test_stage5_cli_reporting.cpp
    )
    target_include_directories(echotrace_unit_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    target_link_libraries(echotrace_unit_tests PRIVATE echotrace_lib)
    echotrace_apply_strict_warnings(echotrace_unit_tests)
    if(MINGW AND NOT ECHOTRACE_ENABLE_SANITIZERS)
        target_link_options(echotrace_unit_tests PRIVATE -static)
    endif()

    add_test(NAME echotrace_unit_tests COMMAND echotrace_unit_tests)

    add_executable(echotrace_adversarial_tests
        tests/unit/test_main.cpp
        tests/adversarial/test_adversarial.cpp
    )
    target_include_directories(echotrace_adversarial_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    target_link_libraries(echotrace_adversarial_tests PRIVATE echotrace_lib)
    echotrace_apply_strict_warnings(echotrace_adversarial_tests)
    if(MINGW AND NOT ECHOTRACE_ENABLE_SANITIZERS)
        target_link_options(echotrace_adversarial_tests PRIVATE -static)
    endif()
    add_test(NAME echotrace_adversarial_tests COMMAND echotrace_adversarial_tests)

    add_executable(echotrace_integration_tests
        tests/unit/test_main.cpp
        tests/integration/test_integration.cpp
    )
    target_include_directories(echotrace_integration_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    target_link_libraries(echotrace_integration_tests PRIVATE echotrace_lib)
    echotrace_apply_strict_warnings(echotrace_integration_tests)
    if(MINGW AND NOT ECHOTRACE_ENABLE_SANITIZERS)
        target_link_options(echotrace_integration_tests PRIVATE -static)
    endif()
    add_test(NAME echotrace_integration_tests COMMAND echotrace_integration_tests)

    add_executable(echotrace_eval_tests
        tests/unit/test_main.cpp
        tests/evaluation/test_independent_eval.cpp
    )
    target_include_directories(echotrace_eval_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    target_link_libraries(echotrace_eval_tests PRIVATE echotrace_lib)
    echotrace_apply_strict_warnings(echotrace_eval_tests)
    if(MINGW AND NOT ECHOTRACE_ENABLE_SANITIZERS)
        target_link_options(echotrace_eval_tests PRIVATE -static)
    endif()
    add_test(NAME echotrace_eval_tests COMMAND echotrace_eval_tests)

    add_test(NAME echotrace_cli_version COMMAND echotrace --version)
    add_test(NAME echotrace_cli_self_test COMMAND echotrace --self-test)
    add_test(NAME echotrace_cli_samples COMMAND echotrace analyze "${CMAKE_CURRENT_SOURCE_DIR}/sample_files" --format json)
    add_test(NAME echotrace_cli_rejects_nan COMMAND echotrace analyze "${CMAKE_CURRENT_SOURCE_DIR}/sample_files" --threshold NaN)
    set_tests_properties(echotrace_cli_rejects_nan PROPERTIES WILL_FAIL TRUE)
endif()
