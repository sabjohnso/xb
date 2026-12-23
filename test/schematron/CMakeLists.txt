add_executable(xb_schematron_conformance conformance.cpp)
target_compile_features(xb_schematron_conformance PRIVATE cxx_std_${xb_CXX_STANDARD})
target_link_libraries(xb_schematron_conformance PRIVATE xb::library Catch2::Catch2WithMain)
target_compile_definitions(xb_schematron_conformance PRIVATE
  SCHEMATRON_DATA="${CMAKE_CURRENT_SOURCE_DIR}")
add_test(NAME xb_schematron_conformance COMMAND xb_schematron_conformance)
set_tests_properties(xb_schematron_conformance PROPERTIES
  LABELS "schematron-conformance;fn:read;fn:validate")
