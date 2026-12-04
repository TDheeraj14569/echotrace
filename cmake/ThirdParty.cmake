# Third-party dependencies (all vendored at pinned versions / immutable commits)

add_library(tree_sitter_core STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tree-sitter/lib/src/lib.c"
)
target_include_directories(tree_sitter_core
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tree-sitter/lib/include"
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tree-sitter/lib/src"
)
set_target_properties(tree_sitter_core PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
)
if(MSVC)
    target_compile_options(tree_sitter_core PRIVATE /W0)
else()
    target_compile_options(tree_sitter_core PRIVATE -w)
endif()

function(echotrace_add_ts_grammar TARGET_NAME SRC_DIR)
    set(GRAMMAR_SRCS "${SRC_DIR}/parser.c")
    if(EXISTS "${SRC_DIR}/scanner.c")
        list(APPEND GRAMMAR_SRCS "${SRC_DIR}/scanner.c")
    endif()
    add_library(${TARGET_NAME} STATIC ${GRAMMAR_SRCS})
    target_include_directories(${TARGET_NAME} PRIVATE
        "${SRC_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tree-sitter/lib/include"
    )
    set_target_properties(${TARGET_NAME} PROPERTIES
        C_STANDARD 11
        C_STANDARD_REQUIRED ON
        POSITION_INDEPENDENT_CODE ON
    )
    if(MSVC)
        target_compile_options(${TARGET_NAME} PRIVATE /W0)
    else()
        target_compile_options(${TARGET_NAME} PRIVATE -w)
    endif()
endfunction()

echotrace_add_ts_grammar(tree_sitter_c "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tree-sitter-c/src")
echotrace_add_ts_grammar(tree_sitter_cpp "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tree-sitter-cpp/src")
echotrace_add_ts_grammar(tree_sitter_python "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tree-sitter-python/src")
echotrace_add_ts_grammar(tree_sitter_java "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tree-sitter-java/src")
echotrace_add_ts_grammar(tree_sitter_javascript "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tree-sitter-javascript/src")
echotrace_add_ts_grammar(tree_sitter_typescript "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tree-sitter-typescript/typescript/src")
echotrace_add_ts_grammar(tree_sitter_tsx "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tree-sitter-typescript/tsx/src")

add_library(tree_sitter_grammars INTERFACE)
target_link_libraries(tree_sitter_grammars INTERFACE
    tree_sitter_c
    tree_sitter_cpp
    tree_sitter_python
    tree_sitter_java
    tree_sitter_javascript
    tree_sitter_typescript
    tree_sitter_tsx
    tree_sitter_core
)

add_library(nlohmann_json_vendor INTERFACE)
target_include_directories(nlohmann_json_vendor SYSTEM INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/nlohmann-json/include"
)
