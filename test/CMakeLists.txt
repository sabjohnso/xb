find_package(Catch2 REQUIRED)

include(${PROJECT_SOURCE_DIR}/cmake/xb_fetch_rapidcheck.cmake)
xb_fetch_rapidcheck()

add_subdirectory(unit)
add_subdirectory(feature)

if(xb_BUILD_INTEGRATION_TESTS)
  add_subdirectory(integration)
endif()

if(xb_BUILD_FUZZERS)
  add_subdirectory(fuzz)
endif()

if(xb_BUILD_XSTS)
  add_subdirectory(xsts)
endif()
