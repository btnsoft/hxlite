#!/bin/bash
# macOS Guard Malloc. Pass language test IDs to limit the runnable cases.
set -eu
cd "$(dirname "$0")/../.."
[ "$(uname)" = Darwin ] || { echo "Guard Malloc needs macOS"; exit 2; }
dir=build/guard
cmake -S . -B "$dir" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON \
    -DCMAKE_C_FLAGS=-DMEM_IDLE=0 -DHXL_GUARD_MALLOC=ON >/dev/null
cmake --build "$dir" --parallel 6 > "$dir/log.txt" 2>&1 || { tail "$dir/log.txt"; exit 1; }
for name in safety random api reload; do
    DYLD_INSERT_LIBRARIES=/usr/lib/libgmalloc.dylib "$dir/test_$name" > "$dir/$name.log" 2>&1 || {
        tail "$dir/$name.log"; exit 1
    }
done
# Bash 3.2 treats an empty array as unbound under set -u. "$@" also works with zero IDs.
if [ "$#" -gt 0 ]; then
    for id in "$@"; do
        [[ "$id" =~ ^[a-z][a-z0-9_]*$ ]] || { echo "Invalid case: $id"; exit 2; }
    done
    pattern=$(IFS='|'; echo "$*")
    set -- -R "[.]($pattern)$"
fi
ctest --test-dir "$dir" --no-tests=error -j 6 -L runnable --output-on-failure "$@"
