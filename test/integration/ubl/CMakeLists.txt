add_executable(xb_ubl_integration_test ubl_test.cpp ubl_validation_test.cpp)
target_link_libraries(xb_ubl_integration_test PRIVATE Catch2::Catch2WithMain xb::library)
target_compile_features(xb_ubl_integration_test PRIVATE cxx_std_${xb_CXX_STANDARD})
target_compile_definitions(xb_ubl_integration_test PRIVATE
  XB_UBL_SCHEMA_DIR=${CMAKE_CURRENT_SOURCE_DIR}/schema
  XB_INCLUDE_DIR=${PROJECT_SOURCE_DIR}/src/include
  XB_LIB_FILE=$<TARGET_FILE:xb::library>
  XB_SANITIZERS=$<IF:$<CONFIG:RelWithDebInfo>,1,0>)
xb_add_test(NAME xb_ubl_integration_test TARGET xb_ubl_integration_test
            FUNCTIONS read codegen validate)
