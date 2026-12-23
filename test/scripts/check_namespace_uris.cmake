cmake_minimum_required(VERSION 3.21)

set(root "${CMAKE_CURRENT_BINARY_DIR}/namespace_uri_fixture")
set(check "${CMAKE_CURRENT_LIST_DIR}/../../cmake/check_namespace_uris.cmake")
file(MAKE_DIRECTORY "${root}/src/include/xb" "${root}/src/lib" "${root}/test"
                    "${root}/build/src/include/xb/wire")
file(COPY "${CMAKE_CURRENT_LIST_DIR}/../../src/include/xb/namespace_uri.hpp"
     DESTINATION "${root}/src/include/xb")

function(run_check expected)
  execute_process(COMMAND "${CMAKE_COMMAND}" "-DROOT=${root}" -P "${check}"
                  RESULT_VARIABLE status ERROR_VARIABLE error)
  if(expected STREQUAL "pass")
    if(NOT status EQUAL 0)
      message(FATAL_ERROR "Unexpected lint failure: ${error}")
    endif()
  elseif(status EQUAL 0 OR NOT error MATCHES "src/lib/example.cpp:3:")
    message(FATAL_ERROR "Expected a diagnostic at src/lib/example.cpp:3: ${error}")
  endif()
endfunction()

set(xsd "http://www.w3.org/2001/XMLSchema")
file(WRITE "${root}/test/expected.cpp" "auto expected = \"${xsd}\";")
file(WRITE "${root}/build/src/include/xb/wire/encoding.hpp" "auto uri = \"${xsd}\";")
set(source "${root}/src/lib/example.cpp")
file(WRITE "${source}" "// \"${xsd}\"\nauto xsi = \"${xsd}-instance\";\n")
file(APPEND "${source}" "int value; // \"${xsd}\"\n/*\n\"${xsd}\"\n*/\n")
run_check(pass)

foreach(uri IN ITEMS "${xsd}" "${xsd}-datatypes"
                     "http://www.w3.org/XML/1998/namespace"
                     "http://relaxng.org/ns/structure/1.0")
  file(WRITE "${source}" "// first\n\nauto uri = \"${uri}\";\n")
  run_check(fail)
endforeach()
file(WRITE "${source}" "// first\n\nout << \"xmlns:xs=\\\"${xsd}\\\"\";\n")
run_check(fail)
file(WRITE "${source}" "auto lookup = [\n\nuri = R\"(${xsd})\"] {};\n")
run_check(fail)
