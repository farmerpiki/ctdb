include("${CMAKE_CURRENT_LIST_DIR}/ctdbStdModule.cmake")

find_package(Python3 REQUIRED COMPONENTS Interpreter)
function(ctdb_generate_module name output)
  string(REPLACE ":" "-" filename "${name}")
  set(path "${CMAKE_CURRENT_BINARY_DIR}/${filename}.cppm")
  execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/generate_module.py"
    --include "${CMAKE_CURRENT_SOURCE_DIR}/include" --output "${path}" --module "${name}" --list-dependencies
    OUTPUT_VARIABLE inputs OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
  add_custom_command(OUTPUT "${path}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/generate_module.py"
      --include "${CMAKE_CURRENT_SOURCE_DIR}/include" --output "${path}" --module "${name}" --depfile "${path}.d"
    DEPFILE "${path}.d"
    DEPENDS ${inputs} "${CMAKE_CURRENT_SOURCE_DIR}/tools/generate_module.py"
    VERBATIM)
  set(${output} "${path}" PARENT_SCOPE)
endfunction()
set(_ctdb_module_sources)
foreach(name IN ITEMS ctdb.platform ctdb.core ctdb.query
    ctdb.memory ctdb.persistence ctdb.mutation
    ctdb.storage ctdb.concurrency ctdb)
  ctdb_generate_module("${name}" path)
  list(APPEND _ctdb_module_sources "${path}")
endforeach()
add_library(modules STATIC)
add_library(ctdb::modules ALIAS modules)
target_sources(modules PUBLIC FILE_SET CXX_MODULES
  BASE_DIRS "${CMAKE_CURRENT_BINARY_DIR}" FILES ${_ctdb_module_sources})
target_link_libraries(modules PUBLIC ctdb::ctdb Threads::Threads)
set_target_properties(modules PROPERTIES CXX_MODULE_STD ON CXX_EXTENSIONS OFF)
