cmake_minimum_required(VERSION 3.21)

# Only scan source files. Generated bindings live in the binary tree.
set(header "src/include/xb/namespace_uri.hpp")
file(READ "${ROOT}/${header}" definitions)
string(REGEX MATCHALL "http://[^\" \n]+" uris "${definitions}")
if(NOT uris)
  message(FATAL_ERROR "No namespace URIs found in ${header}")
endif()
list(JOIN uris "|" alternatives)
string(REPLACE "." "[.]" alternatives "${alternatives}")
# Match standalone literals and namespace attributes in serialized XML,
# without matching longer names such as XMLSchema-instance.
set(pattern "[\"'(](${alternatives})[\\\\\"')]")

file(GLOB_RECURSE sources RELATIVE "${ROOT}"
     "${ROOT}/src/*.cpp" "${ROOT}/src/*.hpp" "${ROOT}/src/*.cc"
     "${ROOT}/src/*.h" "${ROOT}/src/*.cxx" "${ROOT}/src/*.hxx"
     "${ROOT}/src/*.inc" "${ROOT}/src/*.ipp")
list(REMOVE_ITEM sources "${header}")
foreach(source IN LISTS sources)
  file(READ "${ROOT}/${source}" text)
  if(NOT text MATCHES "${pattern}")
    continue()
  endif()
  # Consume comments before looking inside them. Exclude the // in a URI.
  # Count physical newlines directly, since CMake lists join lines between
  # unmatched square brackets (for example, in a lambda capture).
  set(comment "(^|[^:])//[^\n]*|/[*]([^*]|[*]+[^*/])*[*]+/")
  set(number 1)
  while(text MATCHES "${pattern}|${comment}")
    set(token "${CMAKE_MATCH_0}")
    set(uri "${CMAKE_MATCH_1}")
    string(FIND "${text}" "${token}" offset)
    string(LENGTH "${token}" length)
    math(EXPR end "${offset}+${length}")
    string(SUBSTRING "${text}" 0 ${end} consumed)
    string(SUBSTRING "${text}" ${end} -1 text)
    string(REGEX REPLACE "[^\n]" "" newlines "${consumed}")
    string(LENGTH "${newlines}" count)
    math(EXPR number "${number}+${count}")
    if(uri)
      message(FATAL_ERROR "${source}:${number}: use a constant from ${header} for ${uri}")
    endif()
  endwhile()
endforeach()
