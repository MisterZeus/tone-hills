# Tone Hills

See sound as you hear it: a real-time sound visualiser for the browser, with a small C engine compiled to WebAssembly.

**[Try it at greeky.org/tone-hills](https://greeky.org/tone-hills/)**. Nothing needs installing, and no sound leaves your device.

- `tone-hills.c`: the engine. One file, no libraries, no allocation, with all state in one block.
- `tone-hills.wasm`: the compiled engine. After changing the C, run `sh build.sh` to remake it (needs clang with the wasm32 target, and wasm-ld).
- `js/page.js`: sound input, controls and drawing to the screen.
- `sounds/`: the built-in clip, 8 seconds of Beethoven's *Egmont* overture, as Opus and as AAC for older iPhones and Safari.
- `js/tap.js`: passes the sound being played to the page.
- `tools/diagrams.py`: draws the two hearing diagrams from published figures and writes them into `index.html`.
- `stamp.py`: run it after changing the CSS, scripts or engine. It marks each file in `index.html`, so browsers never mix old and new ones.
- `js/csp-report.js`: reports anything the page's security policy blocks.

## Running it yourself

Browsers won't load the engine from a file on disk, so serve the folder: `python3 -m http.server 8000`, then open <http://localhost:8000/>. The microphone needs `https://` or `localhost`.

## Is it running smoothly?

Add `#timing` to the address to see how many pictures a second it draws, how long each takes, and whether the sound is arriving late.

## Tests

- `node --test tests/engine.test.js` checks pitch accuracy, stereo, silence and harmony.
- `python3 tests/check.py` checks the page in a real browser (needs Playwright for Python). Set `AXE=/path/to/axe.min.js` to include the accessibility checks.

## Credit

Inspired by the README and 2022 conference demo of [LibQuincy](https://github.com/demetri/libquincy) by Demetri Spanos. The code here was written from scratch.

The orchestra is the Czech National Symphony Orchestra, recorded for [Musopen](https://musopen.org/) and released into the public domain. The clip runs from 449.5 s, with a short fade at each end so that it loops gently. Both copies were made with FFmpeg from the 24-bit clip in [Sound, Intact](https://github.com/MisterZeus/sound-intact): `sounds/orchestra.opus` with libopus at 192 kb/s, and `sounds/orchestra.m4a` as AAC at 256 kb/s, each with `-af afade=t=in:d=0.08,afade=t=out:st=7.3:d=0.7`. Don't go lower: at 128 kb/s, FFmpeg's AAC cuts off everything above about 17,500 Hz. At these rates, the level of every part of the range up to 20,000 Hz stays within 0.2 dB.

Licence: [Mozilla Public License 2.0](LICENSE).
