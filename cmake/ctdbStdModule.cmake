# CMake's std module must include the reflection declarations in <meta>.
# Configure its source files without imposing global compiler flags on consumers.
if(NOT 26 IN_LIST CMAKE_CXX_COMPILER_IMPORT_STD)
  message(FATAL_ERROR "CTDB_BUILD_MODULES needs a C++26 std module. Enable CMake's import-std experiment before project(); if this build predates that setting, configure again with cmake --fresh.")
endif()
file(READ "${CMAKE_CXX_STDLIB_MODULES_JSON}" _ctdb_std_json)
cmake_path(GET CMAKE_CXX_STDLIB_MODULES_JSON PARENT_PATH _ctdb_std_dir)
string(JSON _ctdb_std_count LENGTH "${_ctdb_std_json}" modules)
math(EXPR _ctdb_std_last "${_ctdb_std_count}-1")
foreach(index RANGE ${_ctdb_std_last})
  string(JSON _ctdb_std_source GET "${_ctdb_std_json}" modules ${index} source-path)
  cmake_path(ABSOLUTE_PATH _ctdb_std_source BASE_DIRECTORY "${_ctdb_std_dir}")
  # CMake creates its standard-library target in the consuming top-level scope,
  # including when CTDB is brought in with add_subdirectory/FetchContent.
  set_property(SOURCE "${_ctdb_std_source}" DIRECTORY "${CMAKE_SOURCE_DIR}"
    APPEND PROPERTY COMPILE_OPTIONS -freflection)
endforeach()
