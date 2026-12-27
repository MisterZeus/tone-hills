#!/bin/sh
# Compiles the sound engine. Needs clang with the wasm32 target, and wasm-ld.
cd "$(dirname "$0")" &&
clang --target=wasm32 -std=c99 -Wall -Wextra -O3 -ffast-math -msimd128 -mbulk-memory -ffreestanding -nostdlib -Wl,--no-entry -Wl,--strip-all -Wl,-z,stack-size=65536 -o tone-hills.wasm tone-hills.c && ls -l tone-hills.wasm
