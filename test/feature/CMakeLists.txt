add_executable(xb_any_element_round_trip_test any_element_round_trip_test.cpp)
target_link_libraries(xb_any_element_round_trip_test PRIVATE Catch2::Catch2WithMain xb::library)
target_compile_features(xb_any_element_round_trip_test PRIVATE cxx_std_${xb_CXX_STANDARD})
ctest_deps_add_test(NAME xb_any_element_round_trip_test TARGET xb_any_element_round_trip_test)

add_executable(xb_xml_round_trip_test xml_round_trip_test.cpp)
target_link_libraries(xb_xml_round_trip_test PRIVATE Catch2::Catch2WithMain xb::library)
target_compile_features(xb_xml_round_trip_test PRIVATE cxx_std_${xb_CXX_STANDARD})
ctest_deps_add_test(NAME xb_xml_round_trip_test TARGET xb_xml_round_trip_test)

add_executable(xb_codegen_compile_test codegen_compile_test.cpp)
target_link_libraries(xb_codegen_compile_test PRIVATE Catch2::Catch2WithMain xb::library)
target_compile_features(xb_codegen_compile_test PRIVATE cxx_std_${xb_CXX_STANDARD})
target_compile_definitions(xb_codegen_compile_test PRIVATE
  XB_SCHEMA_DIR=${PROJECT_SOURCE_DIR}/schema
  XB_INCLUDE_DIR=${PROJECT_SOURCE_DIR}/src/include
  XB_LIB_FILE=$<TARGET_FILE:xb::library>
  XB_SANITIZERS=$<IF:$<CONFIG:RelWithDebInfo>,1,0>)
# The compile-and-run tests of the RE2 engine link the generated program with
# -lre2.  That flag is valid only for a system RE2, not for RE2 built from
# source.
if(xb_HAVE_RE2 AND NOT xb_RE2_FROM_SOURCE)
  target_compile_definitions(xb_codegen_compile_test PRIVATE XB_TEST_RE2_RUN)
endif()
xb_add_test(NAME xb_codegen_compile_test TARGET xb_codegen_compile_test FUNCTIONS codegen)

add_executable(xb_serialization_test serialization_test.cpp)
target_link_libraries(xb_serialization_test PRIVATE Catch2::Catch2WithMain xb::library)
target_compile_features(xb_serialization_test PRIVATE cxx_std_${xb_CXX_STANDARD})
target_compile_definitions(xb_serialization_test PRIVATE
  XB_SCHEMA_DIR=${PROJECT_SOURCE_DIR}/schema
  XB_INCLUDE_DIR=${PROJECT_SOURCE_DIR}/src/include
  XB_LIB_FILE=$<TARGET_FILE:xb::library>
  XB_SANITIZERS=$<IF:$<CONFIG:RelWithDebInfo>,1,0>)
xb_add_test(NAME xb_serialization_test TARGET xb_serialization_test FUNCTIONS codegen)

add_executable(xb_cli_test cli_test.cpp)
target_link_libraries(xb_cli_test PRIVATE Catch2::Catch2WithMain)
target_compile_features(xb_cli_test PRIVATE cxx_std_${xb_CXX_STANDARD})
target_compile_definitions(xb_cli_test PRIVATE
  XB_CLI=$<TARGET_FILE:xb::cli>
  XB_CXX_COMPILER="${CMAKE_CXX_COMPILER}"
  XB_SCHEMA_DIR=${PROJECT_SOURCE_DIR}/schema)
# The test invokes the xb CLI at runtime — ensure it is built first.
if(xb_HAVE_RE2)
  target_compile_definitions(xb_cli_test PRIVATE XB_TEST_HAS_RE2)
endif()
add_dependencies(xb_cli_test xb)
xb_add_test(NAME xb_cli_test TARGET xb_cli_test FUNCTIONS codegen validate)

xb_generate_cpp(
  TARGET xb_cmake_gen_test_types
  SCHEMAS ${PROJECT_SOURCE_DIR}/schema/xb-typemap.xsd
  OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/xb_cmake_gen
  MODE HEADER_ONLY)

add_executable(xb_cmake_gen_test cmake_integration_test.cpp)
target_link_libraries(xb_cmake_gen_test
  PRIVATE Catch2::Catch2WithMain xb_cmake_gen_test_types xb::library)
target_compile_features(xb_cmake_gen_test PRIVATE cxx_std_${xb_CXX_STANDARD})
ctest_deps_add_test(NAME xb_cmake_gen_test TARGET xb_cmake_gen_test)

xb_generate_cpp(
  TARGET xb_cmake_gen_split_test_types
  SCHEMAS ${PROJECT_SOURCE_DIR}/schema/xb-typemap.xsd
  OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/xb_cmake_gen_split
  MODE SPLIT)

add_executable(xb_cmake_gen_split_test cmake_split_integration_test.cpp)
target_link_libraries(xb_cmake_gen_split_test
  PRIVATE Catch2::Catch2WithMain xb_cmake_gen_split_test_types xb::library)
target_compile_features(xb_cmake_gen_split_test PRIVATE cxx_std_${xb_CXX_STANDARD})
ctest_deps_add_test(NAME xb_cmake_gen_split_test TARGET xb_cmake_gen_split_test)

xb_add_library(
  TARGET xb_cmake_add_lib_test_types
  SCHEMAS ${PROJECT_SOURCE_DIR}/schema/xb-typemap.xsd
  OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/xb_cmake_add_lib
  MODE HEADER_ONLY)

add_executable(xb_cmake_add_lib_test cmake_add_library_test.cpp)
target_link_libraries(xb_cmake_add_lib_test
  PRIVATE Catch2::Catch2WithMain xb_cmake_add_lib_test_types)
target_compile_features(xb_cmake_add_lib_test PRIVATE cxx_std_${xb_CXX_STANDARD})
ctest_deps_add_test(NAME xb_cmake_add_lib_test TARGET xb_cmake_add_lib_test)

xb_add_library(
  TARGET xb_tv_test_types
  SCHEMAS ${CMAKE_CURRENT_SOURCE_DIR}/test_vectors_schema.xsd
  OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/xb_tv_test_types
  MODE HEADER_ONLY
  NAMESPACE_MAP "http://example.com/tvtest=tvtest")

xb_generate_test_vectors(
  TARGET xb_auto_test_vectors
  SCHEMAS ${CMAKE_CURRENT_SOURCE_DIR}/test_vectors_schema.xsd
  ELEMENTS measurement
  NAMESPACE "http://example.com/tvtest"
  LINK xb_tv_test_types)

add_executable(xb_json_round_trip_test json_round_trip_test.cpp)
target_link_libraries(xb_json_round_trip_test PRIVATE Catch2::Catch2WithMain xb::library nlohmann_json::nlohmann_json)
target_compile_features(xb_json_round_trip_test PRIVATE cxx_std_${xb_CXX_STANDARD})
target_compile_definitions(xb_json_round_trip_test PRIVATE
  XB_INCLUDE_DIR=${PROJECT_SOURCE_DIR}/src/include
  XB_LIB_FILE=$<TARGET_FILE:xb::library>
  XB_JSON_INCLUDE_DIR=$<TARGET_PROPERTY:nlohmann_json::nlohmann_json,INTERFACE_INCLUDE_DIRECTORIES>
  XB_SANITIZERS=$<IF:$<CONFIG:RelWithDebInfo>,1,0>)
ctest_deps_add_test(NAME xb_json_round_trip_test TARGET xb_json_round_trip_test)

# xeag-lexer IR tests (schema parsing, codegen IR inspection — no compilation)
add_executable(xb_xeag_lexer_test xeag_lexer_test.cpp)
target_link_libraries(xb_xeag_lexer_test PRIVATE Catch2::Catch2WithMain xb::library)
target_compile_features(xb_xeag_lexer_test PRIVATE cxx_std_${xb_CXX_STANDARD})
target_compile_definitions(xb_xeag_lexer_test PRIVATE
  XB_SCHEMA_DIR=${PROJECT_SOURCE_DIR}/schema)
xb_add_test(NAME xb_xeag_lexer_test TARGET xb_xeag_lexer_test FUNCTIONS codegen)

# xeag-lexer: wrapped header-only generated types
xb_add_library(
  TARGET xb_xeag_wrapped_types
  SCHEMAS ${PROJECT_SOURCE_DIR}/schema/xeag-lexer.xsd
  OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/xb_xeag_wrapped
  MODE HEADER_ONLY
  ENCAPSULATION wrapped)

add_executable(xb_xeag_lexer_wrapped_test xeag_lexer_wrapped_test.cpp)
target_link_libraries(xb_xeag_lexer_wrapped_test
  PRIVATE Catch2::Catch2WithMain xb_xeag_wrapped_types)
target_compile_features(xb_xeag_lexer_wrapped_test PRIVATE cxx_std_${xb_CXX_STANDARD})
ctest_deps_add_test(NAME xb_xeag_lexer_wrapped_test TARGET xb_xeag_lexer_wrapped_test)

# xeag-lexer: header-only generated types
xb_add_library(
  TARGET xb_xeag_header_only_types
  SCHEMAS ${PROJECT_SOURCE_DIR}/schema/xeag-lexer.xsd
  OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/xb_xeag_header_only
  MODE HEADER_ONLY)

add_executable(xb_xeag_lexer_header_only_test xeag_lexer_header_only_test.cpp)
target_link_libraries(xb_xeag_lexer_header_only_test
  PRIVATE Catch2::Catch2WithMain xb_xeag_header_only_types)
target_compile_features(xb_xeag_lexer_header_only_test PRIVATE cxx_std_${xb_CXX_STANDARD})
ctest_deps_add_test(NAME xb_xeag_lexer_header_only_test TARGET xb_xeag_lexer_header_only_test)

# xeag-lexer: pascal naming style generated types
xb_add_library(
  TARGET xb_xeag_pascal_types
  SCHEMAS ${PROJECT_SOURCE_DIR}/schema/xeag-lexer.xsd
  OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/xb_xeag_pascal
  MODE HEADER_ONLY
  TYPE_STYLE pascal)

add_executable(xb_xeag_lexer_pascal_test xeag_lexer_pascal_test.cpp)
target_link_libraries(xb_xeag_lexer_pascal_test
  PRIVATE Catch2::Catch2WithMain xb_xeag_pascal_types)
target_compile_features(xb_xeag_lexer_pascal_test PRIVATE cxx_std_${xb_CXX_STANDARD})
ctest_deps_add_test(NAME xb_xeag_lexer_pascal_test TARGET xb_xeag_lexer_pascal_test)

# --- BES-only code generation test (no XSD) ---
xb_generate_cpp(
  TARGET xb_bes_only_types
  ENCODING ${PROJECT_SOURCE_DIR}/test/feature/itch/itch.bes.xml
  OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/xb_bes_only_gen
  MODE HEADER_ONLY
  BINARY_ONLY)

add_executable(xb_bes_only_test bes_only_test.cpp)
target_link_libraries(xb_bes_only_test
  PRIVATE Catch2::Catch2WithMain xb_bes_only_types xb::header)
target_compile_features(xb_bes_only_test PRIVATE cxx_std_${xb_CXX_STANDARD})
ctest_deps_add_test(NAME xb_bes_only_test TARGET xb_bes_only_test)

# --- BES backward-compatibility test: no namespace ---
xb_generate_cpp(
  TARGET xb_bes_global_ns_types
  ENCODING ${PROJECT_SOURCE_DIR}/test/feature/itch/itch-nonamespace.bes.xml
  OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/xb_bes_global_ns_gen
  MODE HEADER_ONLY
  BINARY_ONLY)

add_executable(xb_bes_global_ns_test bes_global_ns_test.cpp)
target_link_libraries(xb_bes_global_ns_test
  PRIVATE Catch2::Catch2WithMain xb_bes_global_ns_types xb::header)
target_compile_features(xb_bes_global_ns_test PRIVATE cxx_std_${xb_CXX_STANDARD})
ctest_deps_add_test(NAME xb_bes_global_ns_test TARGET xb_bes_global_ns_test)

# --- ITCH binary encoding integration test ---
xb_generate_cpp(
  TARGET xb_itch_binary_types
  SCHEMAS ${PROJECT_SOURCE_DIR}/test/feature/itch/itch.xsd
  ENCODING ${PROJECT_SOURCE_DIR}/test/feature/itch/itch.bes.xml
  OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/xb_itch_gen
  MODE HEADER_ONLY
  BINARY_ONLY)

add_executable(xb_itch_binary_test itch_binary_test.cpp)
target_link_libraries(xb_itch_binary_test
  PRIVATE Catch2::Catch2WithMain xb_itch_binary_types xb::header)
target_compile_features(xb_itch_binary_test PRIVATE cxx_std_${xb_CXX_STANDARD})
ctest_deps_add_test(NAME xb_itch_binary_test TARGET xb_itch_binary_test)

add_executable(xb_itch_benchmark_test itch_benchmark_test.cpp)
target_link_libraries(xb_itch_benchmark_test
  PRIVATE Catch2::Catch2WithMain xb_itch_binary_types xb::header)
target_compile_features(xb_itch_benchmark_test PRIVATE cxx_std_${xb_CXX_STANDARD})
ctest_deps_add_test(NAME xb_itch_benchmark_test TARGET xb_itch_benchmark_test)

# --- xb_add_library with BES-only mode ---
xb_add_library(
  TARGET xb_bes_add_library_types
  ENCODING ${PROJECT_SOURCE_DIR}/test/feature/itch/itch.bes.xml
  OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/xb_bes_add_library_gen
  MODE HEADER_ONLY
  BINARY_ONLY)

add_executable(xb_bes_add_library_test bes_add_library_test.cpp)
target_link_libraries(xb_bes_add_library_test
  PRIVATE Catch2::Catch2WithMain xb_bes_add_library_types)
target_compile_features(xb_bes_add_library_test PRIVATE cxx_std_${xb_CXX_STANDARD})
ctest_deps_add_test(NAME xb_bes_add_library_test TARGET xb_bes_add_library_test)

# --- BES self-delimiting repeat test ---
xb_add_library(
  TARGET xb_self_delimit_types
  ENCODING ${PROJECT_SOURCE_DIR}/test/feature/self_delimit/self_delimit.bes.xml
  OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/xb_self_delimit_gen
  MODE HEADER_ONLY
  BINARY_ONLY)

add_executable(xb_self_delimit_test self_delimit_test.cpp)
target_link_libraries(xb_self_delimit_test
  PRIVATE Catch2::Catch2WithMain xb_self_delimit_types)
target_compile_features(xb_self_delimit_test PRIVATE cxx_std_${xb_CXX_STANDARD})
ctest_deps_add_test(NAME xb_self_delimit_test TARGET xb_self_delimit_test)

# --- BES element-type repeat test ---
xb_add_library(
  TARGET xb_element_type_types
  ENCODING ${PROJECT_SOURCE_DIR}/test/feature/element_type/element_type.bes.xml
  OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/xb_element_type_gen
  MODE HEADER_ONLY
  BINARY_ONLY)

add_executable(xb_element_type_test element_type_test.cpp)
target_link_libraries(xb_element_type_test
  PRIVATE Catch2::Catch2WithMain xb_element_type_types)
target_compile_features(xb_element_type_test PRIVATE cxx_std_${xb_CXX_STANDARD})
ctest_deps_add_test(NAME xb_element_type_test TARGET xb_element_type_test)

# --- BES discriminated choice test ---
xb_add_library(
  TARGET xb_choice_types
  ENCODING ${PROJECT_SOURCE_DIR}/test/feature/choice/choice.bes.xml
  OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/xb_choice_gen
  MODE HEADER_ONLY
  BINARY_ONLY)

add_executable(xb_choice_test choice_test.cpp)
target_link_libraries(xb_choice_test
  PRIVATE Catch2::Catch2WithMain xb_choice_types)
target_compile_features(xb_choice_test PRIVATE cxx_std_${xb_CXX_STANDARD})
ctest_deps_add_test(NAME xb_choice_test TARGET xb_choice_test)

# --- BSON BES test ---
xb_add_library(
  TARGET xb_bson_types
  ENCODING ${PROJECT_SOURCE_DIR}/test/feature/bson/bson.bes.xml
  OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/xb_bson_gen
  MODE HEADER_ONLY
  BINARY_ONLY)

add_executable(xb_bson_test bson_test.cpp)
target_link_libraries(xb_bson_test
  PRIVATE Catch2::Catch2WithMain xb_bson_types)
target_compile_features(xb_bson_test PRIVATE cxx_std_${xb_CXX_STANDARD})
ctest_deps_add_test(NAME xb_bson_test TARGET xb_bson_test)

# --- MessagePack BES test ---
xb_add_library(
  TARGET xb_msgpack_types
  ENCODING ${PROJECT_SOURCE_DIR}/test/feature/msgpack/msgpack.bes.xml
  OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/xb_msgpack_gen
  MODE HEADER_ONLY
  BINARY_ONLY)

add_executable(xb_msgpack_test msgpack_test.cpp)
target_link_libraries(xb_msgpack_test
  PRIVATE Catch2::Catch2WithMain xb_msgpack_types)
target_compile_features(xb_msgpack_test PRIVATE cxx_std_${xb_CXX_STANDARD})
ctest_deps_add_test(NAME xb_msgpack_test TARGET xb_msgpack_test)

# --- CBOR (RFC 8949) BES test ---
xb_add_library(
  TARGET xb_cbor_types
  ENCODING ${PROJECT_SOURCE_DIR}/test/feature/cbor/cbor.bes.xml
  OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/xb_cbor_gen
  MODE HEADER_ONLY
  BINARY_ONLY)

add_executable(xb_cbor_test cbor_test.cpp)
target_link_libraries(xb_cbor_test
  PRIVATE Catch2::Catch2WithMain xb_cbor_types)
target_compile_features(xb_cbor_test PRIVATE cxx_std_${xb_CXX_STANDARD})
ctest_deps_add_test(NAME xb_cbor_test TARGET xb_cbor_test)

# --- FXT (Fuchsia Trace Format) BES test ---
xb_add_library(
  TARGET xb_fxt_types
  ENCODING ${PROJECT_SOURCE_DIR}/test/feature/fxt/fxt.bes.xml
  OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/xb_fxt_gen
  MODE HEADER_ONLY
  BINARY_ONLY)

add_executable(xb_fxt_test fxt_test.cpp)
target_link_libraries(xb_fxt_test
  PRIVATE Catch2::Catch2WithMain xb_fxt_types)
target_compile_features(xb_fxt_test PRIVATE cxx_std_${xb_CXX_STANDARD})
ctest_deps_add_test(NAME xb_fxt_test TARGET xb_fxt_test)

# The RE2 source-fetch fallback is exercised by a full out-of-tree configure
# of xb itself, which clones Abseil and RE2.  That is too slow and too
# network-dependent for the default suite, so it is opt-in.
option(xb_TEST_RE2_FETCH
  "Enable the test that configures xb with no system RE2 (clones RE2/Abseil)"
  OFF)
if(xb_TEST_RE2_FETCH)
  add_executable(xb_cmake_re2_fetch_test cmake_re2_fetch_test.cpp)
  target_link_libraries(xb_cmake_re2_fetch_test PRIVATE Catch2::Catch2WithMain)
  target_compile_features(xb_cmake_re2_fetch_test
    PRIVATE cxx_std_${xb_CXX_STANDARD})
  target_compile_definitions(xb_cmake_re2_fetch_test PRIVATE
    XB_SOURCE_DIR=${PROJECT_SOURCE_DIR})
  ctest_deps_add_test(NAME xb_cmake_re2_fetch_test
    TARGET xb_cmake_re2_fetch_test)
endif()

# Objects in the installed archive carry whatever sanitizer instrumentation
# the configuration was built with, and the __asan_*/__ubsan_* symbols they
# reference are resolved by the runtime the sanitizer flags pull in.  A
# consumer compiled without those flags cannot link them, so the test's
# mini-project has to be configured with the same set.  Collect them per
# configuration; the genex picks the right one at build time.
set(xb_test_configs ${CMAKE_CONFIGURATION_TYPES})
if(NOT xb_test_configs)
  set(xb_test_configs ${CMAKE_BUILD_TYPE})
endif()
set(xb_test_sanitizer_flags "")
foreach(cfg IN LISTS xb_test_configs)
  string(TOUPPER ${cfg} cfg_upper)
  string(REGEX MATCHALL "-fsanitize=[^ ;]+"
    cfg_flags "${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${cfg_upper}}")
  string(REPLACE ";" " " cfg_flags "${cfg_flags}")
  string(APPEND xb_test_sanitizer_flags "$<$<CONFIG:${cfg}>:${cfg_flags}>")
endforeach()

add_executable(xb_cmake_fetch_install_test cmake_fetch_install_test.cpp)
target_link_libraries(xb_cmake_fetch_install_test PRIVATE Catch2::Catch2WithMain)
target_compile_features(xb_cmake_fetch_install_test PRIVATE cxx_std_${xb_CXX_STANDARD})
target_compile_definitions(xb_cmake_fetch_install_test PRIVATE
  XB_BUILD_DIR=${CMAKE_BINARY_DIR}
  XB_SCHEMA_DIR=${PROJECT_SOURCE_DIR}/schema
  XB_BUILD_CONFIG=$<CONFIG>
  XB_SANITIZER_FLAGS="${xb_test_sanitizer_flags}")
# The test runs cmake --install which needs all targets (including the xb
# CLI) to be built before the install step can rewrite RPATHs.
add_dependencies(xb_cmake_fetch_install_test xb xb_library)
ctest_deps_add_test(NAME xb_cmake_fetch_install_test TARGET xb_cmake_fetch_install_test)

# --- Generated code with the validator (xb::validation) ---
# The generated read_ functions read from a validating_reader without a change.
xb_generate_cpp(
  TARGET xb_generated_order_types
  SCHEMAS ${CMAKE_CURRENT_SOURCE_DIR}/validation/order.xsd
  OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/xb_generated_order
  MODE HEADER_ONLY
  NAMESPACE_MAP "http://example.com/vorder=vorder")

add_executable(xb_generated_validation_test generated_validation_test.cpp)
target_link_libraries(xb_generated_validation_test
  PRIVATE Catch2::Catch2WithMain rapidcheck xb_generated_order_types xb::library)
target_compile_features(xb_generated_validation_test PRIVATE cxx_std_${xb_CXX_STANDARD})
target_compile_definitions(xb_generated_validation_test PRIVATE
  XB_VALIDATION_SCHEMA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/validation")
ctest_deps_add_test(NAME xb_generated_validation_test TARGET xb_generated_validation_test)

# --- Generated code for local elements: elementFormDefault (issue 13) ---
xb_generate_cpp(
  TARGET xb_generated_form_unqualified_types
  SCHEMAS ${CMAKE_CURRENT_SOURCE_DIR}/validation/forms_unqualified.xsd
  OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/xb_generated_form_unqualified
  MODE HEADER_ONLY
  NAMESPACE_MAP "http://example.com/vform=vform")

xb_generate_cpp(
  TARGET xb_generated_form_qualified_types
  SCHEMAS ${CMAKE_CURRENT_SOURCE_DIR}/validation/forms_qualified.xsd
  OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/xb_generated_form_qualified
  MODE HEADER_ONLY
  NAMESPACE_MAP "http://example.com/vformq=vformq")

xb_generate_cpp(
  TARGET xb_generated_form_mixed_types
  SCHEMAS ${CMAKE_CURRENT_SOURCE_DIR}/validation/forms_mixed.xsd
  OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/xb_generated_form_mixed
  MODE HEADER_ONLY
  NAMESPACE_MAP "http://example.com/vformm=vformm")

add_executable(xb_generated_form_default_test generated_form_default_test.cpp)
target_link_libraries(xb_generated_form_default_test
  PRIVATE Catch2::Catch2WithMain rapidcheck
  xb_generated_form_unqualified_types xb_generated_form_qualified_types
  xb_generated_form_mixed_types
  xb::library)
target_compile_features(xb_generated_form_default_test PRIVATE cxx_std_${xb_CXX_STANDARD})
target_compile_definitions(xb_generated_form_default_test PRIVATE
  XB_VALIDATION_SCHEMA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/validation")
ctest_deps_add_test(NAME xb_generated_form_default_test TARGET xb_generated_form_default_test)
