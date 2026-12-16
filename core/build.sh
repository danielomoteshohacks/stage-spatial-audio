#!/bin/sh
# Builds the SoundStage core to WebAssembly (web/src/lib/core/soundstage.wasm).
#
# Freestanding C++: no C library, no exceptions, no runtime type information, so the module is
# small and needs no JavaScript glue beyond instantiating it. Needs clang with the wasm32 target
# and wasm-ld (both in LLVM 15 or later).
set -eu
here=$(cd "$(dirname "$0")" && pwd)
out="$here/../web/src/lib/core/soundstage.wasm"
mkdir -p "$(dirname "$out")"
${CLANG:-clang++} --target=wasm32 -std=c++17 -O3 -flto -nostdlib -ffreestanding \
  -fno-exceptions -fno-rtti -fno-builtin-memset -fno-builtin-memcpy \
  -mbulk-memory -msimd128 -fno-math-errno \
  -Wall -Wextra -Werror \
  -Wl,--no-entry -Wl,--export-dynamic -Wl,--strip-all -Wl,--lto-O3 \
  -Wl,-z,stack-size=1048576 -Wl,--initial-memory=4194304 -Wl,--max-memory=4294967296 \
  -o "$out" "$here/src/api.cpp"
ls -l "$out"
