cmake_minimum_required(VERSION 3.28)

project(tether
    VERSION 0.1.0
    DESCRIPTION "Tether compiler: TTH-017 resolved semantics lowered through LLVM 23"
    LANGUAGES CXX)

# ---------------------------------------------------------------------------
# Pinned toolchain: C++26 dialect, LLVM 23.1.x only.
# ---------------------------------------------------------------------------
set(TETHER_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD ${TETHER_CXX_STANDARD})
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(LLVM 23.1 REQUIRED CONFIG)

if(NOT LLVM_PACKAGE_VERSION MATCHES "^23\\.")
    message(FATAL_ERROR
        "LLVM 23.1.x is pinned for this repository; found ${LLVM_PACKAGE_VERSION}. "
        "Install llvm-23-dev or point CMAKE_PREFIX_PATH at the LLVM 23.1 release tree.")
endif()

message(STATUS "Tether: using LLVM ${LLVM_PACKAGE_VERSION} at ${LLVM_DIR}")

# ---------------------------------------------------------------------------
# Warning set of CEP&CC 6.3, warnings as errors.
# ---------------------------------------------------------------------------
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(
        -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion
        -Wshadow -Wnon-virtual-dtor -Wold-style-cast -Woverloaded-virtual
        -Wformat=2 -Werror)
endif()

# Deterministic builds: strip absolute source paths and non-deterministic metadata (6.5).
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options("-ffile-prefix-map=${CMAKE_SOURCE_DIR}=.")
endif()

# ---------------------------------------------------------------------------
# Sanitizer modes (6.6): -DMODE=asan|ubsan|tsan
# ---------------------------------------------------------------------------
set(MODE "" CACHE STRING "Sanitizer mode: asan, ubsan, tsan")
if(MODE STREQUAL "asan")
    add_compile_options(-fsanitize=address -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address)
elseif(MODE STREQUAL "ubsan")
    add_compile_options(-fsanitize=undefined -fno-sanitize-recover=all)
    add_link_options(-fsanitize=undefined)
elseif(MODE STREQUAL "tsan")
    add_compile_options(-fsanitize=thread)
    add_link_options(-fsanitize=thread)
endif()

include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/config)
include_directories(SYSTEM ${LLVM_INCLUDE_DIRS})
add_definitions(${LLVM_DEFINITIONS})

llvm_map_components_to_libnames(TETHER_LLVM_LIBS
    core support passes target mc native)

# ---------------------------------------------------------------------------
# Compiler library: hot (CEP-0) and cold (CEP-1) translation units.
# ---------------------------------------------------------------------------
add_library(tether_lib STATIC
    hot/parser/parser.cpp
    hot/parser/parser_closure.cpp
    hot/parser/parser_control.cpp
    hot/parser/parser_decls.cpp
    hot/parser/parser_decls_fns.cpp
    hot/parser/parser_decls_items.cpp
    hot/parser/parser_decls_types.cpp
    hot/parser/parser_diag.cpp
    hot/parser/parser_expr.cpp
    hot/parser/parser_flow.cpp
    hot/parser/parser_pattern_fields.cpp
    hot/parser/parser_patterns.cpp
    hot/parser/parser_primary.cpp
    hot/parser/parser_stmt.cpp
    hot/parser/parser_types.cpp
    hot/lexer/interner.cpp
    hot/lexer/lexer.cpp
    hot/lexer/lexer_literal.cpp
    cold/core/diag.cpp
    cold/sema/typecheck.cpp
    cold/sema/typecheck_types.cpp
    cold/sema/typecheck_expr.cpp
    cold/sema/typecheck_call.cpp
    cold/sema/typecheck_decl.cpp
    cold/sema/typecheck_pattern.cpp
    cold/sema/borrow.cpp
    cold/sema/borrow_walk.cpp
    cold/sema/borrow_walk_expr.cpp
    cold/sema/multifile.cpp
    cold/ir/tir_build.cpp
    cold/ir/tir_build_decl.cpp
    cold/ir/tir_build_expr.cpp
    cold/ir/tir_build_value.cpp
    cold/ir/tir_build_control.cpp
    cold/ir/tir_build_flow.cpp
    cold/codegen/llvm_emit.cpp
    cold/codegen/llvm_emit_module.cpp
    cold/verify/verify_build.cpp
    cold/verify/verify_encode.cpp
    cold/verify/verify_generate.cpp
    cold/verify/verify_write.cpp
    cold/driver/driver.cpp)

target_precompile_headers(tether_lib PRIVATE <cstdint> <cstddef>)

# ---------------------------------------------------------------------------
# Driver executable.
# ---------------------------------------------------------------------------
add_executable(tetherc cold/driver/main.cpp)
target_link_libraries(tetherc PRIVATE tether_lib ${TETHER_LLVM_LIBS})

# ---------------------------------------------------------------------------
# cep_lint: mechanical enforcement tool of CEP&CC chapter 50.
# ---------------------------------------------------------------------------
add_executable(cep_lint
    tools/cep_lint/src/main.cpp
    tools/cep_lint/src/config.cpp
    tools/cep_lint/src/json.cpp
    tools/cep_lint/src/checks.cpp
    tools/cep_lint/src/scan.cpp
    tools/cep_lint/src/waivers.cpp)
target_compile_options(cep_lint PRIVATE -fno-rtti)

# ---------------------------------------------------------------------------
# Tests.
# ---------------------------------------------------------------------------
enable_testing()

# Each test file is a standalone program with its own case table and main.
# Assertions are the test evidence contract (CEP&CC Law 3): they must not compile out.
foreach(UNIT_TEST IN ITEMS
        tests/unit/core/source_test.cpp
        tests/unit/core/arena_test.cpp
        tests/unit/core/diag_test.cpp
        tests/unit/lexer/lexer_test.cpp
        tests/unit/parser/parser_test.cpp
        tests/unit/parser/parser_module_test.cpp
        tests/unit/sema/typecheck_test.cpp
        tests/unit/sema/typecheck_reserved_test.cpp
        tests/unit/sema/multifile_test.cpp
        tests/unit/sema/borrow_test.cpp
        tests/unit/ir/tir_test.cpp
        tests/unit/codegen/codegen_test.cpp
        tests/unit/verify/verify_test.cpp)
    get_filename_component(test_name "${UNIT_TEST}" NAME_WE)
    add_executable(unit_${test_name} "${UNIT_TEST}")
    target_compile_options(unit_${test_name} PRIVATE -UNDEBUG)
    target_link_libraries(unit_${test_name} PRIVATE tether_lib)
    add_test(NAME unit/${test_name} COMMAND unit_${test_name})
endforeach()

# The four case-table suites share their case functions with a second
# translation unit; the driver keeps main and the table, the cases file keeps
# the per-case definitions declared in the matching *_cases.hpp header.
foreach(SPLIT_TEST IN ITEMS
        tests/unit/lexer/lexer_cases.cpp
        tests/unit/parser/parser_cases.cpp
        tests/unit/sema/borrow_cases.cpp
        tests/unit/ir/tir_cases.cpp)
    get_filename_component(test_name "${SPLIT_TEST}" NAME_WE)
    string(REPLACE "_cases" "_test" test_name "${test_name}")
    target_sources(unit_${test_name} PRIVATE "${SPLIT_TEST}")
endforeach()

set_target_properties(unit_codegen_test PROPERTIES LINK_LIBRARIES "tether_lib;${TETHER_LLVM_LIBS}")
set_target_properties(unit_tir_test PROPERTIES LINK_LIBRARIES "tether_lib;${TETHER_LLVM_LIBS}")

add_executable(tether_conformance_tests
    tests/conformance/conformance_main.cpp)
target_compile_options(tether_conformance_tests PRIVATE -UNDEBUG)
target_link_libraries(tether_conformance_tests PRIVATE tether_lib)
# The conformance suite drives the full pipeline through Invocation::run_source,
# so it needs the LLVM libraries exactly like the codegen and TIR unit tests,
# plus the on-disk golden fixture directory baked in at configure time.
set_target_properties(tether_conformance_tests PROPERTIES LINK_LIBRARIES "tether_lib;${TETHER_LLVM_LIBS}")
target_compile_definitions(tether_conformance_tests PRIVATE
    CEP_GOLDEN_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/golden/fixtures")

add_test(NAME conformance COMMAND tether_conformance_tests)

# ---------------------------------------------------------------------------
# Hot-path benches (13.1): built but not run by default; artifacts recorded.
# ---------------------------------------------------------------------------
add_executable(lexer_bench benches/hot/lexer_bench.cpp)
target_link_libraries(lexer_bench PRIVATE tether_lib)
