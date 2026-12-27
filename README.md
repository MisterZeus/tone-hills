# Tone Hills

See sound as you hear it: a real-time sound visualiser for the browser, with a small C engine compiled to WebAssembly.

**[Try it at greeky.org/tone-hills](https://greeky.org/tone-hills/)**. Nothing needs installing, and no sound leaves your device.

- `tone-hills.c`: the engine. One file, no libraries, no allocation, with all state in one block.
- `tone-hills.wasm`: the compiled engine. After changing the C, run `sh build.sh` to remake it (needs clang with the wasm32 target, and wasm-ld).
- `js/page.js`: sound input, controls and drawing to the screen.
- `sounds/`: the built-in music, the last 98 seconds of Beethoven's *Egmont* overture, streamed when someone plays it, and a 4-second clip for the opening still. Each is there as Opus, and as AAC for older iPhones and Safari.
- `js/tap.js`: passes the sound being played to the page.
- `tools/diagrams.py`: draws the two hearing diagrams from published figures and writes them into `index.html`.
- `stamp.py`: run it after changing the CSS, scripts or engine. It marks each file in `index.html`, so browsers never mix old and new ones.
- `js/csp-report.js`: reports anything the page's security policy blocks.

## Running it yourself

Browsers won't load the engine from a file on disk, so serve the folder: `python3 -m http.server 8000`, then open <http://localhost:8000/>. The microphone needs `https://` or `localhost`.

## Using the engine in your own project

`tone-hills.c` works by itself. Its opening comment explains how it works and what each word means, and the settings are named at the top.

From JavaScript:

```js
const { instance } = await WebAssembly.instantiateStreaming(fetch('tone-hills.wasm'));
const engine = instance.exports;
engine.th_init(48000);                               // your sample rate

// as sound arrives, up to 8192 samples at a time, from -1 to 1
const left  = new Float32Array(engine.memory.buffer, engine.th_input(0), 8192);
const right = new Float32Array(engine.memory.buffer, engine.th_input(1), 8192);
left.set(leftSamples); right.set(rightSamples);
engine.th_feed(leftSamples.length);

// whenever you want a picture: 800 x 600, from 55 to 8,000 Hz, everything on, 3 seconds of history
engine.th_render(800, 600, 55, 8000, 255, 3);
const pixels = new Uint8ClampedArray(engine.memory.buffer, engine.th_pixels(), 800 * 600 * 4);
canvas.getContext('2d').putImageData(new ImageData(pixels, 800, 600), 0, 0);
```

From C, with GCC or Clang, put `#include "tone-hills.c"` in one of your files and call the same functions.

| Function | What it does |
|---|---|
| `th_init(sample_rate)` | Starts, or starts afresh |
| `th_input(ear)` | Where to write samples: 0 is left, 1 is right |
| `th_feed(count)` | Listens to them |
| `th_render(width, height, lowest_hz, highest_hz, features, seconds)` | Draws the picture |
| `th_pixels()` | The picture, as RGBA |
| `th_set_hearing_match(amount)` | How closely to match hearing, 0 to 1 |
| `th_set_hue(degrees)` | Turns the colours |
| `th_heights()`, `th_sides()` | The height and side of each of the 768 bands |
| `th_notes()`, `th_expected_notes()` | The strength of each of 128 semitones, heard and expected |
| `th_note_steps()` | Goes up when `th_notes()` is new |
| `th_pulse(treble)` | The strength of the beat: 0 for bass, 1 for treble |
| `th_harmony_count()` | How many notes are harmonising |

## Is it running smoothly?

Add `#timing` to the address to see how many pictures a second it draws, how long each takes, and whether the sound is arriving late.

## Tests

- `node --test tests/engine.test.js` checks pitch accuracy, stereo, silence and harmony.
- `python3 tests/check.py` checks the page in a real browser (needs Playwright for Python). Set `AXE=/path/to/axe.min.js` to include the accessibility checks.

## Credit

Inspired by the README and 2022 conference demo of [LibQuincy](https://github.com/demetri/libquincy) by Demetri Spanos. The code here was written from scratch.

The orchestra is the Czech National Symphony Orchestra, recorded for [Musopen](https://musopen.org/) and released into the public domain. The music runs from 443 s to the end, starting and ending in near silence so that it loops gently. Both copies were made with FFmpeg from the 24-bit FLAC: `sounds/orchestra.opus` with libopus at 192 kb/s, and `sounds/orchestra.m4a` as AAC at 256 kb/s, each with `-ss 443 -t 97.8 -af afade=t=in:d=0.05,afade=t=out:st=97.3:d=0.5`. If the length changes, update `data-length` in `index.html`. The still uses 4.25 s from 451.9 s, at 96 and 160 kb/s, as it is only looked at. Don't go lower: at 128 kb/s, FFmpeg's AAC cuts off everything above about 17,500 Hz. At these rates, the level of every part of the range up to 20,000 Hz stays within 0.2 dB.

Licence: [Mozilla Public License 2.0](LICENSE).
