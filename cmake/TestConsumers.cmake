cmake_minimum_required(VERSION 4.3)
function(run_checked)
  execute_process(COMMAND ${ARGV} RESULT_VARIABLE result
    OUTPUT_VARIABLE output ERROR_VARIABLE diagnostic)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "Command failed: ${ARGV}\n${output}\n${diagnostic}")
  endif()
endfunction()

# Build package rules independently: this also works when CTDB_INSTALL is OFF
# in the outer build. No system-wide installation or network access is used.
run_checked("${CMAKE_COMMAND}" -S "${SOURCE_ROOT}" -B "${TEST_ROOT}/producer" -G Ninja
  "-DCMAKE_CXX_COMPILER=${COMPILER}" -DCTDB_BUILD_TESTS=OFF
  -DCTDB_BUILD_EXAMPLES=OFF -DCTDB_INSTALL=ON -DCMAKE_INSTALL_LIBDIR=lib
  -DCTDB_BUILD_MODULES=ON -DCMAKE_BUILD_TYPE=Release
  "-DCTDB_ENABLE_IO_URING=${TEST_IO_URING}")
run_checked("${CMAKE_COMMAND}" --build "${TEST_ROOT}/producer" -j2)
file(REMOVE_RECURSE "${TEST_ROOT}/stage" "${TEST_ROOT}/relocated")
run_checked("${CMAKE_COMMAND}" --install "${TEST_ROOT}/producer" --prefix "${TEST_ROOT}/stage")
file(RENAME "${TEST_ROOT}/stage" "${TEST_ROOT}/relocated")
file(GLOB package_files "${TEST_ROOT}/relocated/lib/cmake/ctdb/*.cmake")
foreach(path IN LISTS package_files)
  file(READ "${path}" contents)
  string(FIND "${contents}" "${SOURCE_ROOT}" source_reference)
  if(NOT source_reference EQUAL -1)
    message(FATAL_ERROR "Installed package contains a source-tree dependency: ${path}")
  endif()
endforeach()
foreach(mode subdirectory fetchcontent installed)
 foreach(api headers modules)
  set(use_modules OFF)
  if(api STREQUAL "modules")
    set(use_modules ON)
  endif()
  run_checked("${CMAKE_COMMAND}" -S "${SOURCE_ROOT}/tests/consumer"
    -B "${TEST_ROOT}/${mode}-${api}" -G Ninja "-DCMAKE_CXX_COMPILER=${COMPILER}"
    -DCMAKE_BUILD_TYPE=Release "-DCTDB_MODE=${mode}"
    "-DCTDB_TEST_MODULES=${use_modules}" "-DCTDB_BUILD_MODULES=${use_modules}"
    "-DCTDB_ENABLE_IO_URING=${TEST_IO_URING}"
    "-DCTDB_SOURCE=${SOURCE_ROOT}" "-DCMAKE_PREFIX_PATH=${TEST_ROOT}/relocated"
    -DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF -DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF)
  run_checked("${CMAKE_COMMAND}" --build "${TEST_ROOT}/${mode}-${api}" -j2)
  run_checked("${CMAKE_CTEST_COMMAND}" --test-dir "${TEST_ROOT}/${mode}-${api}" --output-on-failure)
 endforeach()
endforeach()
