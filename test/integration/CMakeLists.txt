add_subdirectory(fixml)
add_subdirectory(ubl)
add_subdirectory(docbook)
add_subdirectory(xsd)

add_test(NAME xb_integration_isolation_test
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/isolation_test.sh
          $<TARGET_FILE:xb_fixml_integration_test>)
set_tests_properties(xb_integration_isolation_test PROPERTIES TIMEOUT 60)

if(UNIX)
  add_test(NAME xb_incremental_generation_test
    COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/incremental_generation_test.sh
            $<TARGET_FILE:xb::cli> "${CMAKE_COMMAND}" "${PROJECT_SOURCE_DIR}"
            "${CMAKE_GENERATOR}")
endif()
