#!/bin/sh
clang --target=wasm32 -std=c99 -Wall -Wextra -O3 -ffast-math -msimd128 -mbulk-memory -ffreestanding -nostdlib -Wl,--no-entry -Wl,--strip-all -Wl,-z,stack-size=65536 -o tone-hills.wasm tone-hills.c && ls -l tone-hills.wasm
python3 - <<'P'
import base64
s=open('page.html').read().replace('@@WASM@@',base64.b64encode(open('tone-hills.wasm','rb').read()).decode())
open('index.html','w').write(s);print('index.html',len(s))
P
