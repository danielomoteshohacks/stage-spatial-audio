#!/bin/sh
# Compiles the core natively with warnings as errors and sanitizers, then runs its unit tests.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root="$here/.."
out=$(mktemp -d)
${CXX:-g++} -std=c++17 -O2 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
  -fno-sanitize-recover=all -o "$out/test_core" "$here/tests/test_core.cpp"
ASAN_OPTIONS=detect_leaks=0:allocator_may_return_null=1 "$out/test_core" "$root/web/src/lib/core/ku100-horizontal.bin" "$@"
