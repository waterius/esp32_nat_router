#!/bin/sh
# Host tests for the pure-C parts of components/ntp_server (no ESP-IDF needed).
set -eu

root=$(cd "$(dirname "$0")/../.." && pwd)
src="$root/components/ntp_server"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

extra=""
[ -f "$src/ntp_state.c" ] && extra="$src/ntp_state.c"

n=0
for t in "$root"/test/host/test_*.c; do
    [ -e "$t" ] || continue
    bin="$out/$(basename "$t" .c)"
    # -UNDEBUG: the tests are plain assert()s and must never compile away
    cc -std=c11 -Wall -Wextra -Werror -UNDEBUG -I "$src" "$t" $extra -o "$bin"
    "$bin"
    n=$((n + 1))
done

if [ "$n" -eq 0 ]; then
    echo "host tests: none found" >&2
    exit 1
fi
echo "host tests: $n passed"
