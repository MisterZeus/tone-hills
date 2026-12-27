# Tone Hills

See sound the way you hear it: a real-time sound visualiser in one web page, with a small C engine compiled to WebAssembly.

**[Try it at greeky.org/tone-hills](https://greeky.org/tone-hills/)**, or open `index.html` in a browser. Nothing needs installing, and no sound leaves the device.

- `tone-hills.c`: the engine. One file, no libraries, no allocation, with all state in one block.
- `page.html`: the page, with a placeholder for the compiled engine.
- `build.sh`: compiles the engine (needs clang with the wasm32 target, wasm-ld and Python 3) and writes `index.html`.

Edit `page.html` or `tone-hills.c`, not `index.html`, then run `sh build.sh`.

Browsers only allow the microphone on `https://` pages or `localhost`.

Inspired by the README and 2022 conference demo of [LibQuincy](https://github.com/demetri/libquincy) by Demetri Spanos. The code here was written from scratch.

Licence: [Mozilla Public License 2.0](LICENSE).
