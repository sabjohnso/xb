#!/bin/sh
# Run the same FIXML round trip twice. Stand in for the compiler so each
# invocation gets a distinguishable executable and both outputs coexist.
set -eu
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT
export TMPDIR="$root/xb's scratch"
mkdir "$TMPDIR"
export PATH="$root:$PATH"

cat > "$root/c++" <<'COMPILER'
#!/bin/sh
set -eu
while [ "$1" != -o ]; do shift; done
output=$2
dir=$(dirname "$output")
test "$(dirname "$dir")" = "$TMPDIR"
test -f "$dir/main.cpp"
printf '#!/bin/sh\ntest "$RUN" = "%s" && touch "$TMPDIR/read-$RUN"\n' "$RUN" > "$output"
chmod +x "$output"
printf '%s\n' "$dir" > "$TMPDIR/ready-$RUN"
while [ ! -f "$TMPDIR/ready-$PEER" ]; do sleep 0.05; done
COMPILER
chmod +x "$root/c++"

RUN=one PEER=two "$1" '[roundtrip]' &
first=$!
RUN=two PEER=one "$1" '[roundtrip]' &
second=$!
status=0
wait "$first" || status=1
wait "$second" || status=1
test -f "$TMPDIR/read-one"
test -f "$TMPDIR/read-two"
first_dir=$(cat "$TMPDIR/ready-one")
second_dir=$(cat "$TMPDIR/ready-two")
test "$first_dir" != "$second_dir"
test ! -e "$first_dir"
test ! -e "$second_dir"
exit "$status"
