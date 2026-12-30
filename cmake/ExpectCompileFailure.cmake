execute_process(
  COMMAND "${COMPILER}" -std=c++26 -freflection -fsyntax-only
    "-I${SOURCE_ROOT}/include" "-I${SOURCE_ROOT}/examples" "${INPUT}"
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE diagnostic)
if(result EQUAL 0)
  message(FATAL_ERROR "Invalid program unexpectedly compiled: ${INPUT}")
endif()
string(FIND "${diagnostic}" "${EXPECTED}" position)
if(position EQUAL -1)
  message(FATAL_ERROR "Expected diagnostic '${EXPECTED}' not found:\n${diagnostic}")
endif()
