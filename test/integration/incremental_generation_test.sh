#!/bin/sh
# Replace only the generator in a private consumer build. Count commands
# because copy_if_different can hide a redundant run from output mtimes.
set -eu
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT
export XB_CLI="$1" XB_LOG="$root/calls"
cmake=$2
source_dir=$3
generator=$4

cat > "$root/xb" <<'CLI'
#!/bin/sh
echo "$1" >> "$XB_LOG"
exec "$XB_CLI" "$@"
CLI
chmod +x "$root/xb"
cat > "$root/CMakeLists.txt" <<'CMAKE'
cmake_minimum_required(VERSION 3.21)
project(incremental LANGUAGES CXX)
set(xb_CXX_STANDARD 20)
add_library(Catch2::Catch2WithMain INTERFACE IMPORTED)
include("${XB_SOURCE}/cmake/xbGenerateTestVectors.cmake")
include("${XB_SOURCE}/cmake/xbGenerateCpp.cmake")
add_executable(xb::cli IMPORTED)
set_property(TARGET xb::cli PROPERTY IMPORTED_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/xb")
xb_generate_cpp(TARGET heartbeat
  ENCODING "${XB_SOURCE}/examples/bes-hello/heartbeat.bes.xml"
  XSD_OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/heartbeat.xsd"
  BINARY_ONLY NO_FORMAT)
xb_generate_test_vectors(TARGET vectors
  SCHEMAS "${XB_SOURCE}/test/feature/test_vectors_schema.xsd"
  ELEMENTS measurement NAMESPACE "http://example.com/tvtest")
# Exercise the TARGET_FILE dependency that CTestDeps evaluates at configure time.
add_custom_target(check_vectors DEPENDS "$<TARGET_FILE:vectors>")
add_custom_target(check_generation DEPENDS heartbeat_generate heartbeat_xsd vectors_generate)
CMAKE

"$cmake" -S "$root" -B "$root/build" -G "$generator" -DXB_SOURCE="$source_dir"
check_build() {
  : > "$XB_LOG"
  "$cmake" --build "$root/build" --config Release --target check_generation
  sort "$XB_LOG" > "$root/actual"
  diff -u "$root/expected" "$root/actual"
}

printf 'generate\ngenerate-xsd\ntest-vectors\n' > "$root/expected"
check_build
# Allow for filesystems with second-resolution timestamps.
sleep 1
cp "$root/xb" "$root/new-xb"
echo '# new version' >> "$root/new-xb"
mv "$root/new-xb" "$root/xb"
check_build
: > "$root/expected"
check_build
