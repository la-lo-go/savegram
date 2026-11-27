#!/bin/sh
# Builds and runs all host tests. Run it from any folder: sh tests/run.sh
# Needs: g++, zlib (-lz), python3, and the Info-ZIP "zip" tool. No libnx, no Docker.
# Temporary files go to a temp folder that the script removes at the end.
cd "$(dirname "$0")/.." || exit 2
T=$(mktemp -d) || exit 2
trap 'rm -rf "$T"' EXIT
export T
export CXX="g++ -std=gnu++17 -Wall -Wextra -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined -Isource"

failed=""
for t in zip unzip restore json web; do
    echo "== $t"
    if ! sh "tests/$t/run.sh"; then
        failed="$failed $t"
    fi
done
if [ -n "$failed" ]; then
    echo "FAILED:$failed"
    exit 1
fi
echo "ALL TESTS PASSED"
