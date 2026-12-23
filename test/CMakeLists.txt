find_package(Catch2 REQUIRED)

include(${PROJECT_SOURCE_DIR}/cmake/xbAddTest.cmake)
include(${PROJECT_SOURCE_DIR}/cmake/xb_fetch_rapidcheck.cmake)
xb_fetch_rapidcheck()

add_subdirectory(unit)
add_subdirectory(schematron)
add_subdirectory(feature)
add_subdirectory(scripts)

if(xb_BUILD_INTEGRATION_TESTS)
  add_subdirectory(integration)
endif()

if(xb_BUILD_FUZZERS)
  add_subdirectory(fuzz)
endif()

if(xb_BUILD_XSTS OR xb_BUILD_RELAX_NG_SUITE OR xb_BUILD_XML_CONFORMANCE)
  add_subdirectory(suite_common)
endif()

if(xb_BUILD_XSTS)
  add_subdirectory(xsts)
endif()

if(xb_BUILD_RELAX_NG_SUITE)
  add_subdirectory(relaxng)
endif()

if(xb_BUILD_XML_CONFORMANCE)
  add_subdirectory(xmlconf)
endif()
