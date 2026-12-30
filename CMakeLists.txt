cmake_minimum_required(VERSION 4.3)
set(_ctdb_modules_default OFF)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(_ctdb_modules_default ON)
endif()
option(CTDB_BUILD_MODULES "Build the ctdb and standard-library module interfaces" ${_ctdb_modules_default})
if(CTDB_BUILD_MODULES)
  set(CMAKE_EXPERIMENTAL_CXX_IMPORT_STD "451f2fe2-a8a2-47c3-bc32-94786d8fc91b")
endif()
project(ctdb VERSION 0.1.0 LANGUAGES CXX)

include(cmake/ctdbCheckCompiler.cmake)
ctdb_check_compiler(_ctdb_compiler_error)
if(_ctdb_compiler_error)
  message(FATAL_ERROR "${_ctdb_compiler_error}")
endif()

option(CTDB_BUILD_EXAMPLES "Build the ctdb demo and benchmark" ${PROJECT_IS_TOP_LEVEL})
option(CTDB_INSTALL "Generate ctdb installation and package rules" ${PROJECT_IS_TOP_LEVEL})
if(CTDB_INSTALL)
  include(GNUInstallDirs)
endif()
set(_ctdb_tests_default OFF)
if(PROJECT_IS_TOP_LEVEL)
  include(CTest)
  set(_ctdb_tests_default ${BUILD_TESTING})
endif()
option(CTDB_BUILD_TESTS "Build ctdb tests (Linux/GNU linker allocation instrumentation)" ${_ctdb_tests_default})

option(CTDB_ENABLE_IO_URING "Build optional Linux liburing transport" OFF)

add_library(ctdb INTERFACE)
add_library(ctdb::ctdb ALIAS ctdb)
target_sources(ctdb INTERFACE FILE_SET HEADERS
  BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/include"
  FILES "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/ctdb.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/api.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/query_api.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/storage_api.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/memory_api.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/persistence_api.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/sql_schema.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/sql_names.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/api_platform.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/platform.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/platform_uring.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/character.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/fixed_scalar.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/array_value.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/bit_string.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/bytea.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/time.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/date.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/timestamp.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/exact_integer.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/decimal.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/sql.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/execution.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/database.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/sequence.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/persistence.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/transactions.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/storage_io.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/group_commit.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/uring.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/uring_batch.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/sql_mutation.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/create_table_as.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/sql_mutation_parser.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/sql_parser.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/sql_scalar_kind.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/sql_scalar_components.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/input_validation.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/sql_input_source.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/sql_series.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/numeric_format.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/sql_text.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/sql_copy.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/sql_sources.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/sql_derived.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/sql_sets.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/sql_with.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/sql_plan.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/md5.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/byte_range.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/sha.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/hmac.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/string_ops.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/scalar_text.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/sql_format.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/sql_quote_keywords.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/bit_ops.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/floating_text.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/float_math.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/money.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/money_math.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/lsn_math.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/temporal_extract.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/identifier_input.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/regular_expression.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/numeric_moments.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/collection_aggregate.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/to_date.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/grouping_sets.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/utf8.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/text_ops.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/similar.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/integer_ops.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/text_input.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/time_input.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/date_input.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ctdb/detail/timestamp_input.hpp")
target_compile_options(ctdb INTERFACE -freflection)
target_compile_features(ctdb INTERFACE cxx_std_26)
find_package(Threads REQUIRED)
add_library(group_commit INTERFACE)
add_library(ctdb::group_commit ALIAS group_commit)
target_link_libraries(group_commit INTERFACE ctdb::ctdb Threads::Threads)
if(CTDB_BUILD_MODULES)
  include(cmake/ctdbModules.cmake)
endif()

# Warnings and dialect preferences belong to our executables, not consuming apps.
function(ctdb_configure_executable target)
  target_link_libraries(${target} PRIVATE ctdb::ctdb)
  if(CTDB_BUILD_MODULES)
    target_link_libraries(${target} PRIVATE ctdb::modules)
    target_compile_definitions(${target} PRIVATE CTDB_USE_MODULES)
    set_target_properties(${target} PROPERTIES CXX_MODULE_STD ON)
  endif()
  target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${target} PRIVATE -pipe)
  endif()
  set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF)
endfunction()

# Keep allocation instrumentation consistent across native and generated tests.
if(CTDB_BUILD_TESTS)
  add_library(ctdb_allocation_probe INTERFACE)
  target_sources(ctdb_allocation_probe INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/tests/allocation_probe.cpp")
  target_link_options(ctdb_allocation_probe INTERFACE
    -Wl,--wrap=malloc -Wl,--wrap=calloc -Wl,--wrap=realloc -Wl,--wrap=free
    -Wl,--wrap=aligned_alloc -Wl,--wrap=posix_memalign)
endif()

function(ctdb_add_runtime_test target)
  cmake_parse_arguments(PARSE_ARGV 1 test "ALLOCATION" "" "")
  add_executable(${target} ${test_UNPARSED_ARGUMENTS})
  ctdb_configure_executable(${target})
  if(test_ALLOCATION)
    target_link_libraries(${target} PRIVATE ctdb_allocation_probe)
  endif()
  add_test(NAME ${target} COMMAND ${target})
endfunction()

if(CTDB_BUILD_TESTS)
  ctdb_add_runtime_test(ctdb_memory_module_tests tests/memory_module_tests.cpp)
  ctdb_add_runtime_test(ctdb_persistence_module_tests tests/persistence_module_tests.cpp)
  ctdb_add_runtime_test(ctdb_scalar_component_tests ALLOCATION tests/scalar_component_tests.cpp)
endif()

if(CTDB_ENABLE_IO_URING)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(CTDB_URING REQUIRED IMPORTED_TARGET liburing>=2.0)
  add_library(uring INTERFACE)
  add_library(ctdb::uring ALIAS uring)
  target_link_libraries(uring INTERFACE ctdb::ctdb PkgConfig::CTDB_URING)
  if(CTDB_BUILD_MODULES)
    ctdb_generate_module(ctdb.uring _ctdb_uring_module)
    ctdb_generate_module(ctdb.platform.uring _ctdb_uring_platform)
    add_library(uring_modules STATIC)
    add_library(ctdb::uring_modules ALIAS uring_modules)
    target_sources(uring_modules PUBLIC FILE_SET CXX_MODULES
      BASE_DIRS "${CMAKE_CURRENT_BINARY_DIR}" FILES "${_ctdb_uring_module}" "${_ctdb_uring_platform}")
    target_link_libraries(uring_modules PUBLIC ctdb::modules PkgConfig::CTDB_URING)
    set_target_properties(uring_modules PROPERTIES CXX_MODULE_STD ON CXX_EXTENSIONS OFF)
    if(CTDB_INSTALL)
      install(TARGETS uring_modules EXPORT ctdbTargets
        FILE_SET CXX_MODULES DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/ctdb/modules")
    endif()
  endif()
  if(CTDB_INSTALL)
    install(TARGETS uring EXPORT ctdbTargets)
  endif()
  # Header and module APIs remain independent for downstream consumers.
  if(CTDB_BUILD_MODULES)
    set(_ctdb_uring_api ctdb::uring_modules)
  else()
    set(_ctdb_uring_api ctdb::uring)
  endif()
  if(CTDB_BUILD_TESTS)
    ctdb_add_runtime_test(ctdb_uring_batch_order_tests tests/uring_batch_order_tests.cpp)
    target_link_libraries(ctdb_uring_batch_order_tests PRIVATE ${_ctdb_uring_api})
    ctdb_add_runtime_test(ctdb_uring_batch_tests ALLOCATION tests/uring_batch_tests.cpp)
    target_link_libraries(ctdb_uring_batch_tests PRIVATE ${_ctdb_uring_api} ctdb::group_commit)

    ctdb_add_runtime_test(ctdb_uring_tests ALLOCATION tests/uring_tests.cpp)
    target_link_libraries(ctdb_uring_tests PRIVATE ${_ctdb_uring_api})

  endif()
endif()

if(CTDB_BUILD_EXAMPLES)
  add_executable(ctdb_demo examples/demo.cpp)
  ctdb_configure_executable(ctdb_demo)
  add_executable(ctdb_sql_demo examples/sql_demo.cpp)
  ctdb_configure_executable(ctdb_sql_demo)
  add_executable(ctdb_database_demo examples/database_demo.cpp)
  ctdb_configure_executable(ctdb_database_demo)
  add_executable(ctdb_persistence_demo examples/persistence_demo.cpp)
  ctdb_configure_executable(ctdb_persistence_demo)
  add_executable(ctdb_transaction_demo examples/transaction_demo.cpp)
  ctdb_configure_executable(ctdb_transaction_demo)
  add_executable(ctdb_sql_mutation_demo examples/sql_mutation_demo.cpp)
  ctdb_configure_executable(ctdb_sql_mutation_demo)
  add_executable(ctdb_benchmark examples/benchmark.cpp)
  ctdb_configure_executable(ctdb_benchmark)
  add_executable(ctdb_memory_persistent_benchmark research/benchmark_memory_persistent.cpp)
  ctdb_configure_executable(ctdb_memory_persistent_benchmark)
  add_executable(ctdb_strategy_benchmark research/benchmark_strategies.cpp)
  ctdb_configure_executable(ctdb_strategy_benchmark)
endif()

if(CTDB_BUILD_TESTS)
  enable_testing()
  if(CTDB_BUILD_MODULES)
    ctdb_add_runtime_test(ctdb_module_contract_tests tests/module_contract_tests.cpp)
    set_target_properties(ctdb_module_contract_tests PROPERTIES EXPORT_COMPILE_COMMANDS ON)
  endif()
  ctdb_add_runtime_test(ctdb_audit_contract_tests tests/audit_contract_tests.cpp)
  ctdb_add_runtime_test(ctdb_audit_regression_tests tests/audit_regression_tests.cpp)
  ctdb_add_runtime_test(ctdb_tests ALLOCATION tests/tests.cpp)

  target_include_directories(ctdb_tests PRIVATE examples)

  ctdb_add_runtime_test(ctdb_upsert_tests ALLOCATION tests/upsert_tests.cpp)
  target_link_libraries(ctdb_upsert_tests PRIVATE ctdb::group_commit)

  ctdb_add_runtime_test(ctdb_conflict_tests ALLOCATION tests/conflict_tests.cpp)
  target_link_libraries(ctdb_conflict_tests PRIVATE ctdb::group_commit)

  ctdb_add_runtime_test(ctdb_lookup_tests ALLOCATION tests/lookup_tests.cpp)

  ctdb_add_runtime_test(ctdb_sql_tests ALLOCATION tests/sql_tests.cpp)
  target_include_directories(ctdb_sql_tests PRIVATE examples)

  ctdb_add_runtime_test(ctdb_time_tests tests/time_tests.cpp)

  ctdb_add_runtime_test(ctdb_date_tests tests/date_tests.cpp)
  ctdb_add_runtime_test(ctdb_date_script_tests ALLOCATION tests/date_script_tests.cpp)
  ctdb_add_runtime_test(ctdb_pg_lsn_tests ALLOCATION tests/pg_lsn_tests.cpp)

  ctdb_add_runtime_test(ctdb_timestamp_tests tests/timestamp_tests.cpp)

  ctdb_add_runtime_test(ctdb_temporal_audit_tests tests/temporal_audit_tests.cpp)

  ctdb_add_runtime_test(ctdb_expression_tests ALLOCATION tests/expression_tests.cpp)

  ctdb_add_runtime_test(ctdb_arithmetic_tests ALLOCATION tests/arithmetic_tests.cpp)

  ctdb_add_runtime_test(ctdb_varchar_tests ALLOCATION tests/varchar_tests.cpp)

  ctdb_add_runtime_test(ctdb_sql_lexical_tests tests/sql_lexical_tests.cpp)
  ctdb_add_runtime_test(ctdb_bytea_tests ALLOCATION tests/bytea_tests.cpp)

  ctdb_add_runtime_test(ctdb_md5_tests ALLOCATION tests/md5_tests.cpp)

  ctdb_add_runtime_test(ctdb_sha_tests ALLOCATION tests/sha_tests.cpp)

  ctdb_add_runtime_test(ctdb_hmac_tests ALLOCATION tests/hmac_tests.cpp)

  ctdb_add_runtime_test(ctdb_empty_group_tests ALLOCATION tests/empty_group_tests.cpp)

  ctdb_add_runtime_test(ctdb_derived_values_tests ALLOCATION tests/derived_values_tests.cpp)

  ctdb_add_runtime_test(ctdb_join_tree_tests ALLOCATION tests/join_tree_tests.cpp)

  ctdb_add_runtime_test(ctdb_join_alias_tests ALLOCATION tests/join_alias_tests.cpp)

  ctdb_add_runtime_test(ctdb_having_script_tests ALLOCATION tests/having_script_tests.cpp)

  ctdb_add_runtime_test(ctdb_create_table_as_tests ALLOCATION tests/create_table_as_tests.cpp)

  ctdb_add_runtime_test(ctdb_input_validation_tests ALLOCATION tests/input_validation_tests.cpp)

  ctdb_add_runtime_test(ctdb_multiway_join_tests ALLOCATION tests/multiway_join_tests.cpp)

  ctdb_add_runtime_test(ctdb_derived_query_tests ALLOCATION tests/derived_query_tests.cpp)

  ctdb_add_runtime_test(ctdb_with_query_tests ALLOCATION tests/with_query_tests.cpp)

  ctdb_add_runtime_test(ctdb_set_operation_tests ALLOCATION tests/set_operation_tests.cpp)

  ctdb_add_runtime_test(ctdb_pattern_expression_tests ALLOCATION tests/pattern_expression_tests.cpp)

  ctdb_add_runtime_test(ctdb_similar_tests ALLOCATION tests/similar_tests.cpp)

  ctdb_add_runtime_test(ctdb_pattern_substring_tests ALLOCATION tests/pattern_substring_tests.cpp)

  ctdb_add_runtime_test(ctdb_unique_lookup_tests ALLOCATION tests/unique_lookup_tests.cpp)

  ctdb_add_runtime_test(ctdb_foreign_key_tests ALLOCATION tests/foreign_key_tests.cpp)

  ctdb_add_runtime_test(ctdb_unique_constraint_tests ALLOCATION tests/unique_constraint_tests.cpp)

  ctdb_add_runtime_test(ctdb_check_constraint_tests ALLOCATION tests/check_constraint_tests.cpp)

  ctdb_add_runtime_test(ctdb_character_tests ALLOCATION tests/character_tests.cpp)

  ctdb_add_runtime_test(ctdb_left_join_tests ALLOCATION tests/left_join_tests.cpp)

  ctdb_add_runtime_test(ctdb_string_function_tests ALLOCATION tests/string_function_tests.cpp)

  ctdb_add_runtime_test(ctdb_cast_tests ALLOCATION tests/cast_tests.cpp)

  ctdb_add_runtime_test(ctdb_text_input_tests ALLOCATION tests/text_input_tests.cpp)

  ctdb_add_runtime_test(ctdb_pagination_expression_tests ALLOCATION tests/pagination_expression_tests.cpp)

  ctdb_add_runtime_test(ctdb_source_returning_tests ALLOCATION tests/source_returning_tests.cpp)

  ctdb_add_runtime_test(ctdb_result_name_tests ALLOCATION tests/result_name_tests.cpp)

  ctdb_add_runtime_test(ctdb_query_shorthand_tests ALLOCATION tests/query_shorthand_tests.cpp)

  ctdb_add_runtime_test(ctdb_values_tests ALLOCATION tests/values_tests.cpp)

  ctdb_add_runtime_test(ctdb_row_predicate_tests ALLOCATION tests/row_predicate_tests.cpp)

  ctdb_add_runtime_test(ctdb_sql_extensions_tests ALLOCATION tests/sql_extensions_tests.cpp)

  ctdb_add_runtime_test(ctdb_update_from_tests ALLOCATION tests/update_from_tests.cpp)

  ctdb_add_runtime_test(ctdb_delete_using_tests ALLOCATION tests/delete_using_tests.cpp)

  ctdb_add_runtime_test(ctdb_fetch_tests ALLOCATION tests/fetch_tests.cpp)

  ctdb_add_runtime_test(ctdb_text_extrema_tests ALLOCATION tests/text_extrema_tests.cpp)

  ctdb_add_runtime_test(ctdb_distinct_on_tests ALLOCATION tests/distinct_on_tests.cpp)

  ctdb_add_runtime_test(ctdb_distinct_aggregate_tests ALLOCATION tests/distinct_aggregate_tests.cpp)

  ctdb_add_runtime_test(ctdb_integer_operation_tests ALLOCATION tests/integer_operation_tests.cpp)

  ctdb_add_runtime_test(ctdb_simple_case_tests ALLOCATION tests/simple_case_tests.cpp)

  ctdb_add_runtime_test(ctdb_composition_tests ALLOCATION tests/composition_tests.cpp)

  ctdb_add_runtime_test(ctdb_numeric_tests ALLOCATION tests/numeric_tests.cpp)

  ctdb_add_runtime_test(ctdb_float8_tests tests/float8_tests.cpp)

  ctdb_add_runtime_test(ctdb_float_math_tests ALLOCATION tests/float_math_tests.cpp)

  ctdb_add_runtime_test(ctdb_real_tests tests/real_tests.cpp)

  ctdb_add_runtime_test(ctdb_decimal_storage_tests tests/decimal_storage_tests.cpp)

  ctdb_add_runtime_test(ctdb_null_tests ALLOCATION tests/null_tests.cpp)

  ctdb_add_runtime_test(ctdb_text_query_tests ALLOCATION tests/text_query_tests.cpp)

  ctdb_add_runtime_test(ctdb_reporting_tests ALLOCATION tests/reporting_tests.cpp)

  ctdb_add_runtime_test(ctdb_grouping_tests ALLOCATION tests/grouping_tests.cpp)

  ctdb_add_runtime_test(ctdb_persistence_tests ALLOCATION tests/persistence_tests.cpp)
  target_link_options(ctdb_persistence_tests PRIVATE
    -Wl,--wrap=pread -Wl,--wrap=pwrite -Wl,--wrap=fsync -Wl,--wrap=renameat)

  ctdb_add_runtime_test(ctdb_group_commit_tests ALLOCATION tests/group_commit_tests.cpp)
  target_link_libraries(ctdb_group_commit_tests PRIVATE ctdb::group_commit)

  if(CTDB_ENABLE_IO_URING)
    target_link_libraries(ctdb_group_commit_tests PRIVATE ${_ctdb_uring_api})
    target_compile_definitions(ctdb_group_commit_tests PRIVATE CTDB_TEST_URING)
  endif()

  ctdb_add_runtime_test(ctdb_optimizer_tests ALLOCATION tests/optimizer_tests.cpp)

  ctdb_add_runtime_test(ctdb_execution_strategy_tests ALLOCATION tests/execution_strategy_tests.cpp)

  ctdb_add_runtime_test(ctdb_composition_strategy_tests ALLOCATION tests/composition_strategy_tests.cpp)

  ctdb_add_runtime_test(ctdb_floating_text_tests ALLOCATION tests/floating_text_tests.cpp)

  ctdb_add_runtime_test(ctdb_scalar_text_tests ALLOCATION tests/scalar_text_tests.cpp)

  ctdb_add_runtime_test(ctdb_numeric_division_tests ALLOCATION tests/numeric_division_tests.cpp)

  ctdb_add_runtime_test(ctdb_width_bucket_tests ALLOCATION tests/width_bucket_tests.cpp)

  ctdb_add_runtime_test(ctdb_grouping_sets_tests ALLOCATION tests/grouping_sets_tests.cpp)

  ctdb_add_runtime_test(ctdb_numeric_moment_tests ALLOCATION tests/numeric_moment_tests.cpp)

  ctdb_add_runtime_test(ctdb_root_function_tests ALLOCATION tests/root_function_tests.cpp)

  ctdb_add_runtime_test(ctdb_collection_tests ALLOCATION tests/collection_tests.cpp)

  ctdb_add_runtime_test(ctdb_sql_format_tests ALLOCATION tests/sql_format_tests.cpp)

  ctdb_add_runtime_test(ctdb_numeric_literal_tests ALLOCATION tests/numeric_literal_tests.cpp)
  target_include_directories(ctdb_numeric_literal_tests PRIVATE tests)

  ctdb_add_runtime_test(ctdb_bit_tests ALLOCATION tests/bit_tests.cpp)
  target_include_directories(ctdb_bit_tests PRIVATE tests)

  ctdb_add_runtime_test(ctdb_integer_series_tests ALLOCATION tests/integer_series_tests.cpp)
  target_include_directories(ctdb_integer_series_tests PRIVATE tests)

  ctdb_add_runtime_test(ctdb_name_money_tests ALLOCATION tests/name_money_tests.cpp)
  target_include_directories(ctdb_name_money_tests PRIVATE tests)

  ctdb_add_runtime_test(ctdb_fixed_scalar_tests ALLOCATION tests/fixed_scalar_tests.cpp)
  target_include_directories(ctdb_fixed_scalar_tests PRIVATE tests)

  ctdb_add_runtime_test(ctdb_numeric_function_tests ALLOCATION tests/numeric_function_tests.cpp)

  ctdb_add_runtime_test(ctdb_string_edit_tests ALLOCATION tests/string_edit_tests.cpp)

  ctdb_add_runtime_test(ctdb_validation_reuse_tests ALLOCATION tests/validation_reuse_tests.cpp)

  ctdb_add_runtime_test(ctdb_row_storage_tests ALLOCATION tests/row_storage_tests.cpp)

  ctdb_add_runtime_test(ctdb_default_tests ALLOCATION tests/default_tests.cpp)

  ctdb_add_runtime_test(ctdb_sequence_tests ALLOCATION tests/sequence_tests.cpp)
  target_link_libraries(ctdb_sequence_tests PRIVATE ctdb::group_commit)

  ctdb_add_runtime_test(ctdb_transaction_tests ALLOCATION tests/transaction_tests.cpp)
  target_link_options(ctdb_transaction_tests PRIVATE
    -Wl,--wrap=pread -Wl,--wrap=pwrite -Wl,--wrap=fsync)

  ctdb_add_runtime_test(ctdb_compaction_tests ALLOCATION tests/compaction_tests.cpp)
  target_link_options(ctdb_compaction_tests PRIVATE
    -Wl,--wrap=pwrite -Wl,--wrap=fsync -Wl,--wrap=renameat -Wl,--wrap=flock)

  ctdb_add_runtime_test(ctdb_preallocation_tests ALLOCATION tests/preallocation_tests.cpp)

  ctdb_add_runtime_test(ctdb_mutation_tests ALLOCATION tests/mutation_tests.cpp)
  target_link_options(ctdb_mutation_tests PRIVATE -Wl,--wrap=fsync)

  find_package(Python3 QUIET COMPONENTS Interpreter)
  if(Python3_FOUND)
    add_test(NAME postgres_cluster_lifecycle
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/upstream/pg_cluster_test.py)
    add_test(NAME upstream_oracle_tests
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/upstream/test_oracle.py)
    add_test(NAME upstream_generator_tests
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/upstream/generate_test.py)
    add_test(NAME upstream_float_text_bits
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/upstream/float_text_bits_test.py)
    add_test(NAME upstream_inventory
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/inventory_postgres.py --check)
    add_test(NAME sql_quote_keywords
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/generate_sql_quote_keywords.py --check)
    add_test(NAME cpp_patterns
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/check_cpp_patterns.py)
    add_test(NAME upstream_script_splitter
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/upstream/whole_script_test.py)
    add_test(NAME cpp_patterns_tests
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/check_cpp_patterns_test.py)
    add_test(NAME module_generation_tests
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/module_generation_test.py)
    add_custom_target(check_cpp_patterns
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/check_cpp_patterns.py
      VERBATIM)
    find_program(CTDB_CLANG_TIDY clang-tidy)
    if(CTDB_CLANG_TIDY)
      add_custom_target(check_cpp_semantics
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/run_clang_tidy.py
          --clang-tidy ${CTDB_CLANG_TIDY}
        VERBATIM)
    endif()
  endif()

  option(CTDB_TEST_POSTGRES "Compare SQL results with an isolated PostgreSQL cluster when tools are available" ON)
  if(CTDB_TEST_POSTGRES)
    find_program(CTDB_INITDB initdb)
    find_program(CTDB_PG_CTL pg_ctl)
    find_program(CTDB_PSQL psql)
    if(Python3_FOUND AND CTDB_INITDB AND CTDB_PG_CTL AND CTDB_PSQL)
      file(GLOB _ctdb_upstream_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/3rd_party/postgresql/source/src/test/regress/sql/*"
        "${CMAKE_CURRENT_SOURCE_DIR}/3rd_party/postgresql/SOURCE.json")
      set(_ctdb_upstream_generated "${CMAKE_CURRENT_BINARY_DIR}/upstream_cases.cpp")
      set(CTDB_UPSTREAM_CASES_PER_UNIT 32 CACHE STRING "Upstream manifest entries per translation unit (0 for monolithic comparison)")
      if(NOT CTDB_UPSTREAM_CASES_PER_UNIT MATCHES "^(0|[1-9][0-9]*)$")
        message(FATAL_ERROR "CTDB_UPSTREAM_CASES_PER_UNIT must be a nonnegative integer")
      endif()
      set(_ctdb_upstream_units "${_ctdb_upstream_generated}")
      set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/upstream/cases.json")
      if(CTDB_UPSTREAM_CASES_PER_UNIT GREATER 0)
        file(READ "${CMAKE_CURRENT_SOURCE_DIR}/tests/upstream/cases.json" _ctdb_cases)
        string(JSON _ctdb_case_count LENGTH "${_ctdb_cases}" cases)
        math(EXPR _ctdb_last_unit "(${_ctdb_case_count}+${CTDB_UPSTREAM_CASES_PER_UNIT}-1)/${CTDB_UPSTREAM_CASES_PER_UNIT}-1")
        if(_ctdb_last_unit LESS 0)
          set(_ctdb_last_unit 0)
        endif()
        foreach(index RANGE ${_ctdb_last_unit})
          list(APPEND _ctdb_upstream_units "${CMAKE_CURRENT_BINARY_DIR}/upstream_cases_${index}.cpp")
        endforeach()
      endif()
      add_custom_command(OUTPUT ${_ctdb_upstream_units}
        COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/upstream/generate.py"
          --output "${_ctdb_upstream_generated}" --cases-per-unit "${CTDB_UPSTREAM_CASES_PER_UNIT}"
        DEPENDS tests/upstream/generate.py tests/upstream/cases.json ${_ctdb_upstream_sources}
        VERBATIM)
      add_executable(ctdb_upstream_cases ${_ctdb_upstream_units})
      ctdb_configure_executable(ctdb_upstream_cases)
      target_include_directories(ctdb_upstream_cases PRIVATE tests/upstream)
      # Bound this runner's concurrent compilers even with unrestricted Ninja -j.
      set_property(GLOBAL APPEND PROPERTY JOB_POOLS ctdb_upstream_compile=2)
      set_property(TARGET ctdb_upstream_cases PROPERTY JOB_POOL_COMPILE ctdb_upstream_compile)
      set(_ctdb_whole_manifest "${CMAKE_CURRENT_SOURCE_DIR}/tests/upstream/whole_scripts.json")
      set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_ctdb_whole_manifest}")
      file(READ "${_ctdb_whole_manifest}" _ctdb_whole_scripts)
      string(JSON _ctdb_whole_count LENGTH "${_ctdb_whole_scripts}" scripts)
      math(EXPR _ctdb_whole_last "${_ctdb_whole_count}-1")
      foreach(_ctdb_script_index RANGE ${_ctdb_whole_last})
        string(JSON _ctdb_script GET "${_ctdb_whole_scripts}" scripts ${_ctdb_script_index} name)
        string(JSON _ctdb_script_root GET "${_ctdb_whole_scripts}" scripts ${_ctdb_script_index} source_root)
        string(JSON _ctdb_script_file GET "${_ctdb_whole_scripts}" scripts ${_ctdb_script_index} file)
        set(_ctdb_fixture_dependencies)
        string(JSON _ctdb_fixture_path ERROR_VARIABLE _ctdb_fixture_error GET "${_ctdb_whole_scripts}" scripts ${_ctdb_script_index} fixture path)
        if(NOT _ctdb_fixture_error)
          list(APPEND _ctdb_fixture_dependencies "${CMAKE_CURRENT_SOURCE_DIR}/3rd_party/postgresql/source/${_ctdb_fixture_path}")
        endif()
        set(_ctdb_whole_generated "${CMAKE_CURRENT_BINARY_DIR}/whole_${_ctdb_script}.cpp")
        execute_process(COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/upstream/whole_script.py"
          --script ${_ctdb_script} --output "${_ctdb_whole_generated}" --list-units
          OUTPUT_VARIABLE _ctdb_whole_units OUTPUT_STRIP_TRAILING_WHITESPACE
          COMMAND_ERROR_IS_FATAL ANY)
        execute_process(COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/upstream/whole_script.py"
          --script ${_ctdb_script} --output "${_ctdb_whole_generated}" --list-byproducts
          OUTPUT_VARIABLE _ctdb_whole_byproducts OUTPUT_STRIP_TRAILING_WHITESPACE
          COMMAND_ERROR_IS_FATAL ANY)
        add_custom_command(OUTPUT "${_ctdb_whole_generated}" "${CMAKE_CURRENT_BINARY_DIR}/whole_${_ctdb_script}.errors.json" ${_ctdb_whole_units}
          BYPRODUCTS ${_ctdb_whole_byproducts}
          COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/upstream/whole_script.py" --script ${_ctdb_script} --output "${_ctdb_whole_generated}"
          DEPENDS tests/upstream/whole_script.py tests/upstream/whole_scripts.json ${_ctdb_fixture_dependencies}
            3rd_party/postgresql/source/${_ctdb_script_root}/sql/${_ctdb_script_file}.sql
            3rd_party/postgresql/source/${_ctdb_script_root}/expected/${_ctdb_script_file}.out VERBATIM)
        add_executable(ctdb_whole_${_ctdb_script} "${_ctdb_whole_generated}" ${_ctdb_whole_units})
        ctdb_configure_executable(ctdb_whole_${_ctdb_script})
        target_include_directories(ctdb_whole_${_ctdb_script} PRIVATE tests tests/upstream)
        target_link_libraries(ctdb_whole_${_ctdb_script} PRIVATE ctdb_allocation_probe)
        set(_ctdb_rejection_module_args)
        if(CTDB_BUILD_MODULES AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_GENERATOR STREQUAL "Ninja")
          list(APPEND _ctdb_rejection_module_args
            --module-mapper "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/ctdb_whole_${_ctdb_script}.dir/whole_${_ctdb_script}.cpp.o.modmap"
            --module-dir "${CMAKE_CURRENT_BINARY_DIR}")
        endif()
        add_test(NAME upstream_whole_${_ctdb_script}
          COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/upstream/whole_script.py"
            --script ${_ctdb_script} --executable $<TARGET_FILE:ctdb_whole_${_ctdb_script}> --errors "${CMAKE_CURRENT_BINARY_DIR}/whole_${_ctdb_script}.errors.json"
            --compiler "${CMAKE_CXX_COMPILER}" --initdb ${CTDB_INITDB} --pg-ctl ${CTDB_PG_CTL} ${_ctdb_rejection_module_args})
        set_tests_properties(upstream_whole_${_ctdb_script} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      endforeach()
      add_test(NAME bit_matrix_postgres_differential
        COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/bit_matrix_differential.py"
          --executable $<TARGET_FILE:ctdb_bit_tests> --initdb ${CTDB_INITDB} --pg-ctl ${CTDB_PG_CTL})
      set_tests_properties(bit_matrix_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
      set(_ctdb_format_cases "${CMAKE_CURRENT_BINARY_DIR}/upstream_format_cases.cpp")
      add_custom_command(OUTPUT "${_ctdb_format_cases}"
        COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/upstream/generate.py"
          --output "${_ctdb_format_cases}" --cases-per-unit 0 --case-prefix text_output_
        DEPENDS tests/upstream/generate.py tests/upstream/cases.json ${_ctdb_upstream_sources}
        VERBATIM)
      add_executable(ctdb_upstream_format_cases "${_ctdb_format_cases}")
      ctdb_configure_executable(ctdb_upstream_format_cases)
      target_include_directories(ctdb_upstream_format_cases PRIVATE tests/upstream)
      add_test(NAME collection_postgres_matrix
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/upstream/collection_matrix.py
          --executable $<TARGET_FILE:ctdb_collection_tests> --initdb ${CTDB_INITDB} --pg-ctl ${CTDB_PG_CTL})
      set_tests_properties(collection_postgres_matrix PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME sql_format_postgres_matrix
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/upstream/format_matrix.py
          --executable $<TARGET_FILE:ctdb_sql_format_tests> --initdb ${CTDB_INITDB} --pg-ctl ${CTDB_PG_CTL})
      set_tests_properties(sql_format_postgres_matrix PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME upstream_format_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/upstream/run.py
          --executable $<TARGET_FILE:ctdb_upstream_format_cases> --case-prefix text_output_
          --initdb ${CTDB_INITDB} --pg-ctl ${CTDB_PG_CTL})
      set_tests_properties(upstream_format_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME upstream_postgres_differential
        COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/upstream/run.py"
          --executable $<TARGET_FILE:ctdb_upstream_cases> --initdb ${CTDB_INITDB} --pg-ctl ${CTDB_PG_CTL})
      set_tests_properties(upstream_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME empty_group_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_empty_group_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 19)
      set_tests_properties(empty_group_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
      add_test(NAME derived_values_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_derived_values_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 24)
      set_tests_properties(derived_values_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
      add_test(NAME join_tree_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_join_tree_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 33)
      set_tests_properties(join_tree_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
      add_test(NAME join_alias_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_join_alias_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 18)
      set_tests_properties(join_alias_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
      add_test(NAME multiway_join_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_multiway_join_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 30)
      set_tests_properties(multiway_join_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
      add_test(NAME derived_query_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_derived_query_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 32)
      set_tests_properties(derived_query_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
      add_test(NAME with_query_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_with_query_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 30)
      set_tests_properties(with_query_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
      add_test(NAME set_operation_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_set_operation_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 49)
      set_tests_properties(set_operation_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
      add_test(NAME bytea_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_bytea_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 18)
      set_tests_properties(bytea_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
      add_test(NAME floating_text_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_floating_text_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 509)
      set_tests_properties(floating_text_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME scalar_text_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_scalar_text_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 57)
      set_tests_properties(scalar_text_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME numeric_division_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_numeric_division_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 40)
      set_tests_properties(numeric_division_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME width_bucket_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_width_bucket_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 28)
      set_tests_properties(width_bucket_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME grouping_sets_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_grouping_sets_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 83)
      set_tests_properties(grouping_sets_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME numeric_moment_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_numeric_moment_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 111)
      set_tests_properties(numeric_moment_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME root_function_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_root_function_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 166)
      set_tests_properties(root_function_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME numeric_function_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_numeric_function_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 27)
      set_tests_properties(numeric_function_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME string_edit_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_string_edit_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 19)
      set_tests_properties(string_edit_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME string_function_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_string_function_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 76)
      set_tests_properties(string_function_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME left_join_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_left_join_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 54)
      set_tests_properties(left_join_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME pagination_expression_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_pagination_expression_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 26)
      set_tests_properties(pagination_expression_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME source_returning_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_source_returning_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 75)
      set_tests_properties(source_returning_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME query_shorthand_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_query_shorthand_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 32)
      set_tests_properties(query_shorthand_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME values_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_values_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 43)
      set_tests_properties(values_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME row_predicate_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_row_predicate_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 48)
      set_tests_properties(row_predicate_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME sql_extensions_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_sql_extensions_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 68)
      set_tests_properties(sql_extensions_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME update_from_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_update_from_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 39)
      set_tests_properties(update_from_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME delete_using_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_delete_using_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 29)
      set_tests_properties(delete_using_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME fetch_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_fetch_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 32)
      set_tests_properties(fetch_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME input_validation_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_input_validation_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 52)
      set_tests_properties(input_validation_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME temporal_audit_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_temporal_audit_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 16)
      set_tests_properties(temporal_audit_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME text_extrema_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_text_extrema_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 64)
      set_tests_properties(text_extrema_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME distinct_on_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_distinct_on_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 31)
      set_tests_properties(distinct_on_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME distinct_aggregate_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_distinct_aggregate_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 25)
      set_tests_properties(distinct_aggregate_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME integer_operation_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_integer_operation_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 28)
      set_tests_properties(integer_operation_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME varchar_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_varchar_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 52)
      set_tests_properties(varchar_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME pattern_expression_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_pattern_expression_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 44)
      set_tests_properties(pattern_expression_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME similar_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_similar_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 36)
      set_tests_properties(similar_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME similar_matrix_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/similar_matrix_differential.py
          --executable $<TARGET_FILE:ctdb_similar_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL})
      set_tests_properties(similar_matrix_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME name_money_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/name_money_matrix_differential.py
          --executable $<TARGET_FILE:ctdb_name_money_tests> --initdb ${CTDB_INITDB} --pg-ctl ${CTDB_PG_CTL})
      set_tests_properties(name_money_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME fixed_scalar_matrix_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/fixed_scalar_matrix_differential.py
          --executable $<TARGET_FILE:ctdb_fixed_scalar_tests> --initdb ${CTDB_INITDB} --pg-ctl ${CTDB_PG_CTL})
      set_tests_properties(fixed_scalar_matrix_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME pattern_substring_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_pattern_substring_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 53)
      set_tests_properties(pattern_substring_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME pattern_substring_matrix_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/pattern_substring_matrix_differential.py
          --executable $<TARGET_FILE:ctdb_pattern_substring_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL})
      set_tests_properties(pattern_substring_matrix_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 240)
      add_test(NAME unique_constraint_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_unique_constraint_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 15)
      set_tests_properties(unique_constraint_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME check_constraint_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_check_constraint_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 10)
      set_tests_properties(check_constraint_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME character_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_character_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 26)
      set_tests_properties(character_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME sql_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_sql_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 47)
      add_test(NAME grouping_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_grouping_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 22)
      set_tests_properties(grouping_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME upsert_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_upsert_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 15)
      set_tests_properties(upsert_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME conflict_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_conflict_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 12)
      set_tests_properties(conflict_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_executable(ctdb_sequence_differential tests/sequence_differential.cpp)
      ctdb_configure_executable(ctdb_sequence_differential)
      add_test(NAME defaults_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_default_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 10)
      set_tests_properties(defaults_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME arithmetic_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_arithmetic_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 16)
      set_tests_properties(arithmetic_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME simple_case_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_simple_case_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 23)
      set_tests_properties(simple_case_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME sequence_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_sequence_differential> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 23)
      set_tests_properties(sequence_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      add_test(NAME mutation_postgres_differential
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/postgres_differential.py
          --executable $<TARGET_FILE:ctdb_mutation_tests> --initdb ${CTDB_INITDB}
          --pg-ctl ${CTDB_PG_CTL} --psql ${CTDB_PSQL} --case-count 39)
      set_tests_properties(mutation_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
      set_tests_properties(sql_postgres_differential PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
    endif()
  endif()

  # Valid compositions that used to be unsupported must keep compiling.
  function(ctdb_add_module_compile_test name input)
    # PARSE_ARGV preserves semicolons inside a diagnostic as part of one argument.
    cmake_parse_arguments(PARSE_ARGV 2 fixture "" "EXPECTED" "")
    set(expected_args)
    if(DEFINED fixture_EXPECTED)
      string(REPLACE ";" "\\;" diagnostic "${fixture_EXPECTED}")
      list(APPEND expected_args --expected "${diagnostic}")
    endif()
    add_test(NAME ${name}
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_module_compile.py"
        --commands "${CMAKE_BINARY_DIR}/compile_commands.json"
        --reference "${CMAKE_CURRENT_SOURCE_DIR}/tests/module_contract_tests.cpp"
        --input "${input}" --examples "${CMAKE_CURRENT_SOURCE_DIR}/examples" ${expected_args})
  endfunction()
  foreach(composition IN ITEMS cast_target text_cast_numeric missing_key sql_text_order sql_order_text row_text_collation join_tree_alias sql_like_escape_parameter sql_varchar delete_using_source_returning update_from_returning_source delete_using_returning_star sql_duplicate_result sql_cpp_name sql_cpp_keyword expression_alias extrema_text expression_simple_case sql_sum_bigint expression_arithmetic null_assignment null_narrowing null_hidden_count sql_having_hidden_sum sql_having_filter_mismatch sql_group_missing sql_order_unselected sql_like_column)
    if(CTDB_BUILD_MODULES)
      ctdb_add_module_compile_test(compile_pass_${composition}
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/compile_pass/${composition}.cpp")
    else()
      add_test(NAME compile_pass_${composition}
        COMMAND ${CMAKE_CXX_COMPILER} -std=c++26 -freflection -fsyntax-only
          -I${CMAKE_CURRENT_SOURCE_DIR}/include -I${CMAKE_CURRENT_SOURCE_DIR}/examples
          ${CMAKE_CURRENT_SOURCE_DIR}/tests/compile_pass/${composition}.cpp)
    endif()
  endforeach()

  function(expect_compile_failure name diagnostic)
    if(CTDB_BUILD_MODULES)
      ctdb_add_module_compile_test(compile_fail_${name}
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/compile_fail/${name}.cpp" EXPECTED "${diagnostic}")
      return()
    endif()
    add_test(NAME compile_fail_${name}
      COMMAND ${CMAKE_COMMAND}
        -DCOMPILER=${CMAKE_CXX_COMPILER}
        -DSOURCE_ROOT=${CMAKE_CURRENT_SOURCE_DIR}
        -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/compile_fail/${name}.cpp
        "-DEXPECTED=${diagnostic}"
        -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/ExpectCompileFailure.cmake)
  endfunction()
  expect_compile_failure(bit_group_literal "selected nonaggregate column must occur in GROUP BY")
  expect_compile_failure(bit_zero_width "BIT length must be")
  expect_compile_failure(bit_integer_cast "BIT casts require")
  expect_compile_failure(bit_string_function "unsupported BIT string function")
  expect_compile_failure(bit_numeric_operator "conditional expression types are incompatible")
  expect_compile_failure(copy_format "COPY requires text FROM stdin")
  expect_compile_failure(copy_terminator "COPY requires rows and a terminating")
  expect_compile_failure(series_aggregate "ctdb SQL: aggregates are not allowed in table-function arguments")
  expect_compile_failure(series_numeric "ctdb SQL: GENERATE_SERIES requires integer arguments")
  expect_compile_failure(series_arity "ctdb SQL: GENERATE_SERIES requires two or three arguments")
  expect_compile_failure(number_format_float "ctdb SQL: integer TO_CHAR requires an integer argument")
  expect_compile_failure(number_format_roman_combination "ctdb SQL: unsupported Roman format combination")
  expect_compile_failure(number_format_scientific_combination "ctdb SQL: unsupported scientific format combination")
  expect_compile_failure(number_format_blank_modifier "ctdb SQL: unsupported numeric format modifier")
  expect_compile_failure(number_format_dynamic "ctdb SQL: TO_CHAR currently requires a literal format")
  expect_compile_failure(query_access_contract "ctdb SQL: composed query must declare access transparency")
  expect_compile_failure(date_extract_subday "ctdb SQL: unsupported EXTRACT field for DATE")
  expect_compile_failure(date_add_date "ctdb SQL: unsupported DATE arithmetic")
  expect_compile_failure(make_date_text "ctdb SQL: MAKE_DATE requires INTEGER arguments")
  expect_compile_failure(text_collation_alias "ctdb SQL: unknown column or relation qualifier")
  expect_compile_failure(text_extrema_sum "ctdb SQL: integer aggregates require integer columns")
  expect_compile_failure(text_extrema_mixed "ctdb SQL: conditional expression types are incompatible")
  expect_compile_failure(fetch_no_order "ctdb SQL: WITH TIES requires ORDER BY")
  expect_compile_failure(fetch_null_ties "ctdb SQL: WITH TIES count cannot be NULL")
  expect_compile_failure(fetch_duplicate "ctdb SQL: repeated LIMIT/OFFSET")
  expect_compile_failure(pagination_unknown "ctdb SQL: pagination requires an integer expression")
  expect_compile_failure(pagination_untyped_arithmetic "ctdb SQL: pagination requires an integer expression")
  expect_compile_failure(pagination_fetch_cast "ctdb SQL: expected keyword (unsupported or malformed SQL)")
  expect_compile_failure(pagination_column "ctdb SQL: pagination cannot reference row columns")
  expect_compile_failure(pagination_dead_column "ctdb SQL: pagination cannot reference row columns")
  expect_compile_failure(pagination_aggregate "ctdb SQL: pagination cannot contain aggregates")
  expect_compile_failure(pagination_boolean "ctdb SQL: pagination requires an integer expression")
  expect_compile_failure(pagination_text "ctdb SQL: pagination requires an integer expression")
  expect_compile_failure(pagination_fetch_unparenthesized "ctdb SQL: expected keyword (unsupported or malformed SQL)")
  expect_compile_failure(fetch_negative "ctdb SQL: LIMIT/OFFSET must be nonnegative")
  expect_compile_failure(order_using_invalid "ctdb SQL: ORDER BY USING supports only < or >")
  expect_compile_failure(fetch_parameter_type "ctdb SQL: parameter has conflicting inferred types")
  expect_compile_failure(integer_untyped "ctdb SQL: integer operators require an explicitly typed operand")
  expect_compile_failure(math_smallint "ctdb SQL: GCD/LCM on SMALLINT requires an explicit INTEGER or BIGINT cast")
  expect_compile_failure(bitwise_boolean "ctdb SQL: integer operators require SMALLINT, INTEGER or BIGINT")
  expect_compile_failure(bitwise_numeric "ctdb SQL: integer operators require SMALLINT, INTEGER or BIGINT")
  expect_compile_failure(shift_count_bigint "ctdb SQL: shift count requires SMALLINT or INTEGER")
  expect_compile_failure(bitwise_operator_token "ctdb SQL: unsupported operator")
  expect_compile_failure(distinct_star "ctdb SQL: DISTINCT requires an aggregate argument")
  expect_compile_failure(using_duplicate "ctdb SQL: duplicate USING column")
  expect_compile_failure(using_missing "ctdb SQL: unknown column or relation qualifier")
  expect_compile_failure(using_ambiguous "ctdb SQL: ambiguous column")
  expect_compile_failure(substring_length_type "ctdb SQL: string count argument requires SMALLINT or INTEGER")
  expect_compile_failure(split_part_index_type "ctdb SQL: string count argument requires SMALLINT or INTEGER")
  expect_compile_failure(substring_regex "ctdb SQL: string count argument requires SMALLINT or INTEGER")
  expect_compile_failure(string_argument "ctdb SQL: string function requires text")
  expect_compile_failure(string_count "ctdb SQL: string count argument requires SMALLINT or INTEGER")
  expect_compile_failure(string_trim_set "ctdb SQL: string function requires text")
  expect_compile_failure(varchar_key "ctdb SQL: primary key must be SMALLINT, INTEGER or BIGINT")
  expect_compile_failure(varchar_identity "ctdb SQL: identity requires an integer column")
  expect_compile_failure(varchar_zero "ctdb SQL: VARCHAR length must be 1..10485760")
  expect_compile_failure(varchar_large "ctdb SQL: VARCHAR length must be 1..10485760")
  expect_compile_failure(varchar_cast_zero "ctdb SQL: VARCHAR length must be 1..10485760")
  expect_compile_failure(varchar_cast_group "ctdb SQL: selected nonaggregate column must occur in GROUP BY")
  expect_compile_failure(character_key "ctdb SQL: primary key must be SMALLINT, INTEGER or BIGINT")
  expect_compile_failure(character_identity "ctdb SQL: identity requires an integer column")
  expect_compile_failure(character_width "CHAR length must be")
  expect_compile_failure(character_budget "CHAR width exceeds byte budget")
  expect_compile_failure(cast_boolean_width "BOOLEAN casts require INTEGER")
  expect_compile_failure(numeric_discard "ignoring return value")
  expect_compile_failure(div_floating "ctdb SQL: DIV requires exact numeric operands")
  expect_compile_failure(arithmetic_abs_text "arithmetic requires integer operands")
  expect_compile_failure(round_boolean "ctdb SQL: ROUND requires a numeric argument")
  expect_compile_failure(arithmetic_operator "unsupported operator")
  expect_compile_failure(case_match_type "conditional expression types are incompatible")
  expect_compile_failure(case_match_aggregate "aggregate calls cannot be nested")
  expect_compile_failure(wrong_projection "ctdb: projected field belongs to another record")
  expect_compile_failure(wrong_filter "ctdb: filter field belongs to another record")
  expect_compile_failure(unbounded_text "ctdb: borrowed text requires exactly one max_bytes annotation")
  expect_compile_failure(duplicate_projection "ctdb: duplicate projection name")
  expect_compile_failure(non_key_join "ctdb: right join key must be the primary key")
  expect_compile_failure(mismatched_join "ctdb: join key types must match")

  expect_compile_failure(sql_unknown_table "ctdb SQL: unknown table")
  expect_compile_failure(source_column_alias_without_alias "ctdb SQL: source column aliases require a table alias")
  expect_compile_failure(join_alias_eight_source_scope "ctdb SQL: unknown column or relation qualifier")
  expect_compile_failure(join_alias_hidden "ctdb SQL: unknown column or relation qualifier")
  expect_compile_failure(join_alias_old_name "ctdb SQL: unknown column or relation qualifier")
  expect_compile_failure(join_alias_own_on "ctdb SQL: unknown column or relation qualifier")
  expect_compile_failure(join_alias_nested_hidden "ctdb SQL: unknown column or relation qualifier")
  expect_compile_failure(join_alias_arity "ctdb SQL: more source column aliases than output columns")
  expect_compile_failure(join_alias_duplicate "ctdb SQL: duplicate relation alias")
  expect_compile_failure(join_alias_ambiguous "ctdb SQL: ambiguous column; qualify it with a table alias")
  expect_compile_failure(join_alias_column_duplicate "ctdb SQL: ambiguous column; qualify it with a table alias")
  expect_compile_failure(join_alias_on_scope "ctdb SQL: unknown column or relation qualifier")
  expect_compile_failure(join_tree_ambiguous_left "ctdb SQL: ambiguous column; qualify it with a table alias")
  expect_compile_failure(join_tree_ambiguous_right "ctdb SQL: ambiguous column; qualify it with a table alias")
  expect_compile_failure(join_tree_natural_ambiguous "ctdb SQL: ambiguous column; qualify it with a table alias")
  expect_compile_failure(keyless_conflict "ctdb SQL: keyless tables currently support INSERT and queries only")
  expect_compile_failure(keyless_delete "ctdb SQL: keyless tables currently support INSERT and queries only")
  expect_compile_failure(width_bucket_operand_type "ctdb SQL: WIDTH_BUCKET requires numeric operands")
  expect_compile_failure(width_bucket_count_type "ctdb SQL: WIDTH_BUCKET count requires INTEGER")
  expect_compile_failure(trunc_float8_scale "ctdb SQL: two-argument TRUNC requires NUMERIC")
  expect_compile_failure(grouping_argument "ctdb SQL: GROUPING arguments must be grouping expressions")
  expect_compile_failure(grouping_empty "ctdb SQL: GROUPING arguments must be grouping expressions")
  expect_compile_failure(grouping_where "ctdb SQL: aggregates are not allowed in WHERE")
  expect_compile_failure(grouping_nested "ctdb SQL: aggregate calls cannot be nested")
  expect_compile_failure(grouping_budget "ctdb SQL: grouping expansion exceeds 256 sets")
  expect_compile_failure(grouping_key_aggregate "ctdb SQL: GROUP BY cannot contain aggregates")
  expect_compile_failure(statistical_boolean "ctdb SQL: statistical aggregates require numeric input")
  expect_compile_failure(statistical_text "ctdb SQL: statistical aggregates require numeric input")
  expect_compile_failure(root_function_boolean "ctdb SQL: numeric function requires a numeric argument")
  expect_compile_failure(root_function_arity "ctdb SQL: expected punctuation")
  expect_compile_failure(numeric_function_boolean "ctdb SQL: numeric function requires a numeric argument")
  expect_compile_failure(numeric_function_scale "ctdb SQL: numeric function scale requires INTEGER")
  expect_compile_failure(round_float8_scale "ctdb SQL: two-argument ROUND requires NUMERIC")
  expect_compile_failure(fraction_input_validation "ctdb SQL: fractional input-validation targets are not implemented")
  expect_compile_failure(decimal_exponent "ctdb SQL: decimal exponent requires digits")
  expect_compile_failure(decimal_junk "ctdb SQL: trailing junk after numeric literal")
  expect_compile_failure(char_cast_zero "ctdb SQL: CHAR length must be 1..10485760")
  expect_compile_failure(char_cast_group "ctdb SQL: selected nonaggregate column must occur in GROUP BY")
  expect_compile_failure(internal_char_bpchar "ctdb SQL: quoted char to CHAR requires an explicit TEXT conversion")
  expect_compile_failure(internal_char_numeric "ctdb SQL: quoted char conversions currently require text")
  expect_compile_failure(oid_smallint_cast "ctdb SQL: unsupported fixed scalar conversion")
  expect_compile_failure(mac_integer_cast "ctdb SQL: unsupported fixed scalar conversion")
  expect_compile_failure(mac_shift "ctdb SQL: integer operators require SMALLINT, INTEGER or BIGINT")
  expect_compile_failure(mac_trunc_scale "ctdb SQL: MAC TRUNC accepts one argument")
  expect_compile_failure(mac_set7bit_width "ctdb SQL: MACADDR8_SET7BIT requires MACADDR8")
  expect_compile_failure(input_validation_group_types "ctdb SQL: selected nonaggregate column must occur in GROUP BY")
  expect_compile_failure(input_error_dynamic "ctdb SQL: pg_input_error_info requires literal arguments")
  expect_compile_failure(boolean_function_nonboolean "ctdb SQL: boolean function requires BOOLEAN arguments")
  expect_compile_failure(input_validation_nontext "ctdb SQL: input validation requires text")
  expect_compile_failure(input_validation_dynamic_type "ctdb SQL: input validation requires a literal type name")
  expect_compile_failure(ctas_character "ctdb SQL: CREATE TABLE AS requires CHAR/VARCHAR to be cast to TEXT")
  expect_compile_failure(ctas_existing "ctdb SQL: CREATE TABLE AS target already exists")
  expect_compile_failure(ctas_alias_count "ctdb SQL: too many CREATE TABLE AS column names")
  expect_compile_failure(ctas_duplicate "ctdb SQL: duplicate CREATE TABLE AS column name")
  expect_compile_failure(keyless_update "ctdb SQL: keyless tables currently support INSERT and queries only")
  expect_compile_failure(join_tree_missing_key "ctdb SQL: unknown column or relation qualifier")
  expect_compile_failure(join_tree_duplicate_key "ctdb SQL: duplicate USING column")
  expect_compile_failure(join_tree_scope "ctdb SQL: unknown column or relation qualifier")
  expect_compile_failure(multiway_future "ctdb SQL: unknown column or relation qualifier")
  expect_compile_failure(multiway_comma_scope "ctdb SQL: unknown column or relation qualifier")
  expect_compile_failure(multiway_scalar_scope "ctdb SQL: unknown column or relation qualifier")
  expect_compile_failure(multiway_duplicate "ctdb SQL: duplicate relation alias")
  expect_compile_failure(multiway_limit "ctdb SQL: too many relations (limit 8)")
  expect_compile_failure(multiway_aggregate "ctdb SQL: aggregates are not allowed in JOIN ON")
  expect_compile_failure(sql_unknown_column "ctdb SQL: unknown column or relation qualifier")
  expect_compile_failure(sql_ambiguous "ctdb SQL: ambiguous column")
  expect_compile_failure(sql_unsupported "ctdb SQL: unsupported syntax or multiple statements")
  expect_compile_failure(sql_parameter_conflict "ctdb SQL: parameter has conflicting inferred types")
  expect_compile_failure(sql_parameter_gap "ctdb SQL: parameter numbering must be dense")
  expect_compile_failure(sql_parameter_zero "ctdb SQL: parameter must be $1..$32")
  expect_compile_failure(sql_multiple "ctdb SQL: unsupported syntax or multiple statements")
  expect_compile_failure(sql_case_sensitive "ctdb SQL: unknown table")
  expect_compile_failure(sql_overflow "ctdb SQL: integer literal out of range")
  expect_compile_failure(sql_unterminated "ctdb SQL: unterminated block comment")
  expect_compile_failure(sql_reserved_keyword "ctdb SQL: reserved keyword used as identifier")
  expect_compile_failure(sql_composite_key "ctdb SQL: expected punctuation")
  expect_compile_failure(sql_bind_order "ctdb SQL: bound table type does not match catalog")

  expect_compile_failure(sql_negative_limit "ctdb SQL: LIMIT/OFFSET must be nonnegative")
  expect_compile_failure(sql_repeat_limit "ctdb SQL: repeated LIMIT/OFFSET")
  expect_compile_failure(sql_aggregate_mixed "ctdb SQL: selected nonaggregate column must occur in GROUP BY")
  expect_compile_failure(sql_like_integer "ctdb SQL: LIKE/ILIKE require text columns")
  expect_compile_failure(similar_integer "ctdb SQL: SIMILAR TO requires text columns")
  expect_compile_failure(similar_escape "ctdb SQL: ESCAPE must be empty or one UTF8 character")
  expect_compile_failure(similar_pattern "ctdb SQL: invalid or excessive SIMILAR TO pattern")
  expect_compile_failure(similar_capacity "ctdb SQL: invalid or excessive SIMILAR TO pattern")
  expect_compile_failure(pattern_substring_integer "ctdb SQL: string function requires text")
  expect_compile_failure(pattern_substring_escape "ctdb SQL: ESCAPE must be empty or one UTF8 character")
  expect_compile_failure(pattern_substring_pattern "ctdb SQL: invalid or excessive SUBSTRING pattern")
  expect_compile_failure(pattern_substring_capacity "ctdb SQL: invalid or excessive SUBSTRING pattern")
  expect_compile_failure(pattern_substring_separators "ctdb SQL: invalid or excessive SUBSTRING pattern")
  expect_compile_failure(sql_format_pattern "ctdb SQL: FORMAT pattern requires text")
  expect_compile_failure(sql_quote_identifier "ctdb SQL: QUOTE_IDENT requires text")
  expect_compile_failure(concat_empty "ctdb SQL: CONCAT requires at least one value")
  expect_compile_failure(concat_separator "ctdb SQL: CONCAT_WS separator requires text")
  expect_compile_failure(concat_bytea "ctdb SQL: CONCAT requires supported scalar operands")
  expect_compile_failure(array_agg_unknown "ctdb SQL: ARRAY_AGG requires a typed argument")
  expect_compile_failure(array_agg_null "ctdb SQL: ARRAY_AGG requires a typed argument")
  expect_compile_failure(array_binary "ctdb SQL: ARRAY requires supported scalar elements")
  expect_compile_failure(to_date_mixed_case "ctdb SQL: TO_DATE requires a literal numeric YYYY/MM/DD template")
  expect_compile_failure(array_empty "ctdb SQL: empty ARRAY requires an explicit element type")
  expect_compile_failure(array_dimensions "ctdb SQL: multidimensional arrays are unsupported")
  expect_compile_failure(collection_distinct "ctdb SQL: DISTINCT collection aggregates are unsupported")
  expect_compile_failure(collection_ordered "ctdb SQL: expected punctuation (unsupported or malformed SQL)")
  expect_compile_failure(to_date_template "ctdb SQL: TO_DATE requires a literal numeric YYYY/MM/DD template")
  expect_compile_failure(concat_variadic "ctdb SQL: VARIADIC requires an ARRAY argument")
  expect_compile_failure(concat_numeric "ctdb SQL: concatenation requires a text operand")
  expect_compile_failure(unique_lookup_partial "constraints not satisfied")
  expect_compile_failure(unique_lookup_repeated "constraints not satisfied")
  expect_compile_failure(unique_unknown "ctdb SQL: UNIQUE references unknown column")
  expect_compile_failure(unique_repeated "ctdb SQL: repeated UNIQUE column")
  expect_compile_failure(unique_duplicate "ctdb SQL: duplicate constraint name")
  expect_compile_failure(unique_check_name "ctdb SQL: duplicate constraint name")
  expect_compile_failure(unique_deferred "ctdb SQL: expected punctuation")
  expect_compile_failure(check_nonboolean "ctdb SQL: IS TRUE/FALSE/UNKNOWN requires a boolean expression")
  expect_compile_failure(check_aggregate "ctdb SQL: CHECK cannot contain aggregates")
  expect_compile_failure(check_parameter "ctdb SQL: CHECK cannot contain parameters")
  expect_compile_failure(check_unknown "ctdb SQL: unknown column")
  expect_compile_failure(check_duplicate "ctdb SQL: duplicate CHECK constraint name")
  expect_compile_failure(check_inactive_invalid "ctdb SQL: IS TRUE/FALSE/UNKNOWN requires a boolean expression")
  expect_compile_failure(like_escape_type "ctdb SQL: ESCAPE requires text")
  expect_compile_failure(like_escape_group "ctdb SQL: cannot mix aggregate and nonaggregate results without GROUP BY")
  expect_compile_failure(like_escape_equivalence "ctdb SQL: selected nonaggregate column must occur in GROUP BY")
  expect_compile_failure(like_escape_aggregate "ctdb SQL: aggregates are not allowed in WHERE")
  expect_compile_failure(sql_like_escape "ctdb SQL: ESCAPE must be empty or one UTF8 character")
  expect_compile_failure(sql_like_pattern "ctdb SQL: invalid LIKE pattern")
  expect_compile_failure(sql_collation "ctdb SQL: only C/POSIX collations are supported")
  expect_compile_failure(sql_collation_integer "ctdb SQL: COLLATE requires text")
  expect_compile_failure(sql_filter_parameter "ctdb SQL: parameter has conflicting inferred types")
  expect_compile_failure(sql_having_alias "ctdb SQL: unknown column or relation qualifier")
  expect_compile_failure(sql_having_ungrouped "ctdb SQL: selected nonaggregate column must occur in GROUP BY")
  expect_compile_failure(sql_having_bool_test "ctdb SQL: IS TRUE/FALSE/UNKNOWN requires a boolean expression")
  expect_compile_failure(sql_filter_nested_aggregate "ctdb SQL: aggregate calls cannot be nested")
  expect_compile_failure(sql_group_float "ctdb SQL: GROUP BY/DISTINCT keys require integer, boolean or text columns")
  expect_compile_failure(sql_distinct_float "ctdb SQL: GROUP BY/DISTINCT keys require integer, boolean or text columns")
  expect_compile_failure(sql_group_ungrouped "ctdb SQL: selected nonaggregate column must occur in GROUP BY")
  expect_compile_failure(sql_group_aggregate "ctdb SQL: GROUP BY cannot contain aggregates")
  expect_compile_failure(sql_group_ordinal "ctdb SQL: invalid GROUP BY column or ordinal")
  expect_compile_failure(sql_group_alias_precedence "ctdb SQL: selected nonaggregate column must occur in GROUP BY")
  expect_compile_failure(distinct_on_duplicate_ordinal "ctdb SQL: DISTINCT ON keys must match initial ORDER BY expressions")
  expect_compile_failure(distinct_on_prefix "ctdb SQL: DISTINCT ON keys must match initial ORDER BY expressions")
  expect_compile_failure(distinct_on_collation "ctdb SQL: DISTINCT ON keys must match initial ORDER BY expressions")
  expect_compile_failure(distinct_on_ordinal "ctdb SQL: ORDER BY must name a selected field or valid ordinal")
  expect_compile_failure(distinct_on_group "ctdb SQL: selected nonaggregate column must occur in GROUP BY")
  expect_compile_failure(sql_distinct_on "ctdb SQL: DISTINCT ON keys must match initial ORDER BY expressions")
  expect_compile_failure(sql_bare_integer "ctdb SQL: boolean literal requires a boolean column")
  expect_compile_failure(sql_is_integer "ctdb SQL: IS TRUE/FALSE/UNKNOWN requires a boolean expression")
  expect_compile_failure(sql_bool_aggregate "ctdb SQL: boolean aggregates require BOOLEAN columns")
  expect_compile_failure(sql_bit_aggregate "ctdb SQL: integer aggregates require integer columns")
  expect_compile_failure(sql_aggregate_star "ctdb SQL: only COUNT accepts star")
  expect_compile_failure(fk_table "ctdb: foreign key references unknown table")
  expect_compile_failure(fk_column "ctdb: foreign key references unknown column")
  expect_compile_failure(fk_nonkey "ctdb: foreign key target must be a complete primary or unique key")
  expect_compile_failure(md5_dynamic "ctdb SQL: digest functions currently require constant text or BYTEA input")
  expect_compile_failure(md5_integer "ctdb SQL: digest functions currently require constant text or BYTEA input")
  expect_compile_failure(md5_bad_hex "ctdb SQL: invalid BYTEA hexadecimal input")
  expect_compile_failure(md5_bad_escape "ctdb SQL: invalid BYTEA escape input")
  expect_compile_failure(hmac_dynamic_data "ctdb SQL: digest functions currently require constant text or BYTEA input")
  expect_compile_failure(hmac_dynamic_key "ctdb SQL: digest functions currently require constant text or BYTEA input")
  expect_compile_failure(hmac_dynamic_algorithm "ctdb SQL: DIGEST/HMAC requires a literal algorithm name")
  expect_compile_failure(hmac_algorithm "ctdb SQL: unsupported DIGEST/HMAC algorithm")
  expect_compile_failure(hmac_mixed_types "ctdb SQL: HMAC data and key must have matching TEXT or BYTEA types")
  expect_compile_failure(hmac_text_cast "ctdb SQL: TEXT casts require TEXT or CHAR input")
  expect_compile_failure(empty_group_column "ctdb SQL: selected nonaggregate column must occur in GROUP BY")
  expect_compile_failure(empty_group_having "ctdb SQL: HAVING references must appear in SELECT with the same aggregate and FILTER")
  expect_compile_failure(set_arity "ctdb SQL: set operands must have the same number of columns")
  expect_compile_failure(set_types "ctdb SQL: conditional expression types are incompatible")
  expect_compile_failure(with_forward "ctdb SQL: unknown table")
  expect_compile_failure(with_self "ctdb SQL: unknown table")
  expect_compile_failure(with_duplicate "ctdb SQL: duplicate CTE name in WITH clause")
  expect_compile_failure(with_nested_leak "ctdb SQL: unknown table")
  expect_compile_failure(with_recursive_query "ctdb SQL: recursive WITH is unsupported")
  expect_compile_failure(with_modifying_query "ctdb SQL: data-modifying CTE requires the top-level statement API")
  expect_compile_failure(with_alias_arity "ctdb SQL: more CTE column names than output columns")
  expect_compile_failure(with_parameter "ctdb SQL: composed query parameter has conflicting types")
  expect_compile_failure(with_unused_invalid "ctdb SQL: unknown column or relation qualifier")
  expect_compile_failure(with_hidden_column "ctdb SQL: unknown column or relation qualifier")
  expect_compile_failure(with_too_many "ctdb SQL: WITH supports at most 8 CTEs")
  expect_compile_failure(set_null_association "ctdb SQL: conditional expression types are incompatible")
  expect_compile_failure(set_order_expression "ctdb SQL: set ORDER BY requires an output name or ordinal")
  expect_compile_failure(set_grouped_order_expression "ctdb SQL: set ORDER BY requires an output name or ordinal")
  expect_compile_failure(set_branch_order "ctdb SQL: a set-operation branch with ordering or pagination requires parentheses")
  expect_compile_failure(set_parameter "ctdb SQL: composed query parameter has conflicting types")
  expect_compile_failure(set_scope "ctdb SQL: unknown column or relation qualifier")
  expect_compile_failure(derived_query_scope "ctdb SQL: unknown column or relation qualifier")
  expect_compile_failure(derived_query_aliases "ctdb SQL: more derived column names than output columns")
  expect_compile_failure(derived_query_ambiguous "ctdb SQL: ambiguous column; qualify it with a table alias")
  expect_compile_failure(derived_query_hidden_column "ctdb SQL: unknown column or relation qualifier")
  expect_compile_failure(derived_query_parameter "ctdb SQL: composed query parameter has conflicting types")
  expect_compile_failure(derived_query_group "ctdb SQL: selected nonaggregate column must occur in GROUP BY")
  expect_compile_failure(derived_values_scope "ctdb SQL: derived VALUES cannot reference outside columns")
  expect_compile_failure(derived_values_aliases "ctdb SQL: too many derived VALUES column aliases")
  expect_compile_failure(derived_values_ambiguous "ctdb SQL: ambiguous derived VALUES column")
  expect_compile_failure(derived_values_group "ctdb SQL: selected nonaggregate column must occur in GROUP BY")
  expect_compile_failure(derived_values_aggregate "ctdb SQL: aggregates are not allowed in VALUES")
  expect_compile_failure(derived_values_unused_type "ctdb SQL: conditional expression types are incompatible")
  expect_compile_failure(digest_algorithm "ctdb SQL: unsupported DIGEST/HMAC algorithm")
  expect_compile_failure(digest_algorithm_dynamic "ctdb SQL: DIGEST/HMAC requires a literal algorithm name")
  expect_compile_failure(bytea_arithmetic "ctdb SQL: arithmetic requires integer operands")
  expect_compile_failure(bytea_like "ctdb SQL: LIKE/ILIKE require text columns")
  expect_compile_failure(bytea_collation "ctdb SQL: COLLATE requires text")
  expect_compile_failure(bytea_default "ctdb SQL: BYTEA defaults currently require NULL")
  expect_compile_failure(bytea_dynamic "ctdb SQL: BYTEA casts currently require constant text or binary input")
  expect_compile_failure(bytea_text_cast "ctdb SQL: BYTEA to TEXT casts are unsupported")
  expect_compile_failure(string_edit_argument_type "ctdb SQL: string function requires text")
  expect_compile_failure(overlay_extent_type "ctdb SQL: string count argument requires SMALLINT or INTEGER")
  expect_compile_failure(repeat_count_type "ctdb SQL: string count argument requires SMALLINT or INTEGER")
  expect_compile_failure(overlay_group_extent "ctdb SQL: selected nonaggregate column must occur in GROUP BY")
  expect_compile_failure(repeat_budget "ctdb SQL: constant REPEAT exceeds 1 MiB compilation budget")
  expect_compile_failure(fk_type "ctdb: foreign key types must match exactly")
  expect_compile_failure(fk_duplicate_name "ctdb SQL: duplicate constraint name")
  expect_compile_failure(fk_column_count "ctdb SQL: foreign key column count mismatch")
  expect_compile_failure(fk_missing_source "ctdb SQL: foreign key references unknown source column")
  expect_compile_failure(fk_repeated_target "ctdb SQL: repeated foreign key target column")
  expect_compile_failure(fk_repeated_source "ctdb SQL: repeated foreign key column")
  expect_compile_failure(fk_partial_unique "ctdb: foreign key target must be a complete primary or unique key")

  expect_compile_failure(group_sql_catalog "ctdb: queued SQL catalog must match database schema")
  expect_compile_failure(mutation_alias_hidden "ctdb SQL: unknown assignment qualifier")
  expect_compile_failure(mutation_cte_no_return "ctdb SQL: data-modifying CTE requires RETURNING")
  expect_compile_failure(sql_in_empty "ctdb SQL: expected identifier")
  expect_compile_failure(sequence_always "ctdb SQL: explicit value for GENERATED ALWAYS requires OVERRIDING")
  expect_compile_failure(sequence_always_update "ctdb SQL: GENERATED ALWAYS UPDATE requires DEFAULT")
  expect_compile_failure(default_type "ctdb SQL: DEFAULT literal type mismatch")
  expect_compile_failure(default_range "ctdb SQL: DEFAULT integer exceeds column range")
  expect_compile_failure(default_duplicate "ctdb SQL: repeated DEFAULT")
  expect_compile_failure(default_identity "ctdb SQL: DEFAULT conflicts with identity or SERIAL")
  expect_compile_failure(default_text_budget "ctdb SQL: DEFAULT text exceeds byte budget")
  expect_compile_failure(default_expression "ctdb SQL: DEFAULT requires an integer, boolean or string literal")
  expect_compile_failure(composition_where_aggregate "ctdb SQL: aggregates are not allowed in WHERE")
  expect_compile_failure(composition_join_aggregate "ctdb SQL: aggregates are not allowed in JOIN ON")
  expect_compile_failure(composition_nested_aggregate "ctdb SQL: aggregate calls cannot be nested")
  expect_compile_failure(composition_group_aggregate "ctdb SQL: GROUP BY cannot contain aggregates")
  expect_compile_failure(expression_type "ctdb SQL: conditional expression types are incompatible")
  expect_compile_failure(expression_group "ctdb SQL: selected nonaggregate column must occur in GROUP BY")
  expect_compile_failure(expression_values_column "ctdb SQL: VALUES expressions cannot reference columns")
  expect_compile_failure(expression_assignment_type "ctdb SQL: assignment expression type mismatch")
  expect_compile_failure(null_conflict "ctdb SQL: conflicting NULL and NOT NULL constraints")
  expect_compile_failure(null_key "ctdb: PoC primary keys must be integral")
  expect_compile_failure(default_null "ctdb SQL: NULL default requires a nullable column")
  expect_compile_failure(sequence_default "ctdb SQL: column has no default")
  expect_compile_failure(sequence_type "ctdb SQL: identity requires an integer column")
  expect_compile_failure(sequence_range "ctdb SQL: sequence option exceeds column range")
  expect_compile_failure(sequence_cache "ctdb SQL: sequences require positive START, INCREMENT and CACHE")
  expect_compile_failure(conflict_target "ctdb SQL: ON CONFLICT target must match a primary or unique key")
  expect_compile_failure(upsert_ambiguous "ctdb SQL: ambiguous column; qualify it with a table alias")
  expect_compile_failure(upsert_alias_hidden "ctdb SQL: unknown assignment qualifier")
  expect_compile_failure(upsert_key "ctdb SQL: primary-key UPDATE is unsupported")
  expect_compile_failure(upsert_where_limit "ctdb SQL: conflict WHERE cannot use ORDER BY or LIMIT/OFFSET")
  expect_compile_failure(upsert_excluded_type "ctdb SQL: assignment column types must match")
  expect_compile_failure(upsert_parameter "ctdb SQL: statement parameter has conflicting types")
  expect_compile_failure(conflict_update "ctdb SQL: DO UPDATE requires a conflict target")
  expect_compile_failure(mutation_key "ctdb SQL: primary-key UPDATE is unsupported")
  expect_compile_failure(mutation_columns "ctdb SQL: INSERT must specify every column")
  expect_compile_failure(mutation_text_math "ctdb SQL: arithmetic requires integer operands")
  expect_compile_failure(mutation_parameter "ctdb SQL: statement parameter has conflicting types")
  expect_compile_failure(mutation_returning_distinct "ctdb SQL: RETURNING does not accept SELECT modifiers")
  expect_compile_failure(mutation_aggregate "ctdb SQL: RETURNING aggregates are unsupported")
  expect_compile_failure(mutation_recursive "ctdb SQL: recursive WITH is unsupported")

  expect_compile_failure(delete_using_returning_ambiguous "ctdb SQL: ambiguous column")
  expect_compile_failure(delete_using_returning_expression "ctdb SQL: ambiguous column")
  expect_compile_failure(update_from_ambiguous "ctdb SQL: ambiguous column")
  expect_compile_failure(update_from_alias_hidden "ctdb SQL: unknown column or relation qualifier")
  expect_compile_failure(update_from_multiple "ctdb SQL: UPDATE FROM supports one source relation")
  expect_compile_failure(source_returning_bad_star "ctdb SQL: unknown column or relation qualifier")
  expect_compile_failure(source_returning_bad_alias "ctdb SQL: unknown column or relation qualifier")
  expect_compile_failure(update_from_returning_ambiguous "ctdb SQL: ambiguous column")
  expect_compile_failure(grouped_set_duplicate "ctdb SQL: duplicate SET column")
  expect_compile_failure(grouped_set_arity "ctdb SQL: expected punctuation")
  expect_compile_failure(grouped_set_key "ctdb SQL: primary-key UPDATE is unsupported")
  expect_compile_failure(grouped_set_one "ctdb SQL: single-column grouped assignment requires ROW")
  expect_compile_failure(cte_columns_excess "ctdb SQL: more CTE column names than output columns")
  expect_compile_failure(result_cte_ambiguous "ctdb SQL: ambiguous")
  expect_compile_failure(result_group_ambiguous "ctdb SQL: ambiguous")
  expect_compile_failure(result_order_ambiguous "ctdb SQL: ambiguous")
  expect_compile_failure(cte_columns_duplicate "ctdb SQL: ambiguous column")
  expect_compile_failure(cte_columns_hidden "ctdb SQL: unknown column or relation qualifier")
  expect_compile_failure(null_count_empty "ctdb SQL: null-count functions require at least one argument")
  expect_compile_failure(nonnull_count_empty "ctdb SQL: null-count functions require at least one argument")
  expect_compile_failure(null_count_variadic "ctdb SQL: VARIADIC arrays are unsupported")
  expect_compile_failure(prefix_type "ctdb SQL: string function requires text")
  expect_compile_failure(ascii_arity "ctdb SQL: expected punctuation")
  expect_compile_failure(null_suffix "ctdb SQL:")
  expect_compile_failure(table_join "ctdb SQL:")
  expect_compile_failure(table_projection "ctdb SQL:")
  expect_compile_failure(table_alias "ctdb SQL:")
  expect_compile_failure(table_where "ctdb SQL:")
  expect_compile_failure(values_arity "ctdb SQL: VALUES rows must have equal arity")
  expect_compile_failure(values_empty "ctdb SQL: VALUES requires at least one column")
  expect_compile_failure(values_default "ctdb SQL: DEFAULT is only allowed in INSERT VALUES")
  expect_compile_failure(values_aggregate "ctdb SQL: aggregates are not allowed in VALUES")
  expect_compile_failure(values_order_aggregate "ctdb SQL: aggregates are not allowed in VALUES")
  expect_compile_failure(values_type "ctdb SQL: conditional expression types are incompatible")
  expect_compile_failure(values_column "ctdb SQL: unknown column or relation qualifier")
  expect_compile_failure(values_where "ctdb SQL:")
  expect_compile_failure(any_value_unknown_string "ctdb SQL: ANY_VALUE requires a typed argument")
  expect_compile_failure(any_value_unknown "ctdb SQL: ANY_VALUE requires a typed argument")
  expect_compile_failure(any_value_star "ctdb SQL: only COUNT accepts star")
  expect_compile_failure(row_null_collation "ctdb SQL: COLLATE requires text")
  expect_compile_failure(row_arity "ctdb SQL: row comparison arity mismatch")
  expect_compile_failure(row_empty_comparison "ctdb SQL: cannot compare rows of zero length")
  expect_compile_failure(row_scalar "ctdb SQL: row predicate requires row constructors")
  expect_compile_failure(row_projection "ctdb SQL: unsupported comparison operator")
  expect_compile_failure(row_in_arity "ctdb SQL: row comparison arity mismatch")
  expect_compile_failure(standalone_column "ctdb SQL: unknown column or relation qualifier")
  expect_compile_failure(standalone_star "ctdb SQL: unknown star qualifier")
  expect_compile_failure(between_modifier "ctdb SQL:")
  expect_compile_failure(prefix_operator_suffix "ctdb SQL: unsupported operator")
  expect_compile_failure(delete_using_empty_where "ctdb SQL: empty mutation WHERE")
  expect_compile_failure(delete_using_multiple "ctdb SQL: DELETE USING supports one source relation")
  expect_compile_failure(delete_using_ambiguous "ctdb SQL: ambiguous column")
  expect_compile_failure(delete_using_hidden_alias "ctdb SQL: unknown column or relation qualifier")
  expect_compile_failure(cross_ambiguous "ctdb SQL: ambiguous column")
  expect_compile_failure(mutation_limit "ctdb SQL: UPDATE/DELETE cannot use ORDER BY or LIMIT/OFFSET")
  expect_compile_failure(mutation_semicolon "ctdb SQL: semicolon inside CTE is unsupported")

  add_test(NAME package_consumers
    COMMAND ${CMAKE_COMMAND}
      -DSOURCE_ROOT=${CMAKE_CURRENT_SOURCE_DIR}
      -DTEST_ROOT=${CMAKE_CURRENT_BINARY_DIR}/package-test
      -DCOMPILER=${CMAKE_CXX_COMPILER}
      -DTEST_IO_URING=${CTDB_ENABLE_IO_URING}
      -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/TestConsumers.cmake)
endif()

if(CTDB_INSTALL)
  include(CMakePackageConfigHelpers)
  set(_ctdb_package_dir "${CMAKE_INSTALL_LIBDIR}/cmake/ctdb")
  install(TARGETS group_commit EXPORT ctdbTargets)
  if(CTDB_BUILD_MODULES)
    install(TARGETS modules EXPORT ctdbTargets
      FILE_SET CXX_MODULES DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/ctdb/modules")
  endif()
  install(TARGETS ctdb EXPORT ctdbTargets
    FILE_SET HEADERS DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
  install(EXPORT ctdbTargets NAMESPACE ctdb:: DESTINATION "${_ctdb_package_dir}"
    CXX_MODULES_DIRECTORY modules)
  configure_package_config_file(cmake/ctdbConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/ctdbConfig.cmake"
    INSTALL_DESTINATION "${_ctdb_package_dir}")
  write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/ctdbConfigVersion.cmake"
    VERSION ${PROJECT_VERSION} COMPATIBILITY ExactVersion ARCH_INDEPENDENT)
  install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/ctdbConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/ctdbConfigVersion.cmake"
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ctdbCheckCompiler.cmake"
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ctdbStdModule.cmake"
    DESTINATION "${_ctdb_package_dir}")
endif()
