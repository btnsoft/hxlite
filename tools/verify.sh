#!/bin/sh
# Keep the old command line on the same verifier as tools.Main.
set -eu
cd "$(dirname "$0")/.."
if [ -x build/reference/osx/haxe ]; then
    export HAXE_STD_PATH="$PWD/build/reference/osx/std"
    exec build/reference/osx/haxe --run tools.Main verify "$@"
fi
echo "Run cmake -P tests/compare/Setup.cmake first to install the pinned Haxe environment." >&2
exit 1
