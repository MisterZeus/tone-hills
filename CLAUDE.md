# Notes for Claude

- Plain English and British spelling.
- The page's Content Security Policy forbids inline scripts, `<style>` blocks and `style` attributes. Set styles from script through `element.style`.
- `tone-hills.c` is also meant as a library for other people: plain names, one idea per line, and comments that say why. If a `th_` function changes, update its table in `README.md`, `js/page.js` and the tests.
- After changing `tone-hills.c`, run `sh build.sh` and commit `tone-hills.wasm` with it.
- After changing the CSS, scripts, sounds or engine, run `python3 stamp.py`, which updates the `?v=` marks in `index.html`.
- The hearing diagrams in `index.html` are written by `python3 tools/diagrams.py`. If the resonator widths or weighting in `tone-hills.c` change, update its `width` and `talking` too, and the figures quoted in the text.
- Slow work must not block the page: the opening still is worked out in slices.
- The built-in music is streamed, and only once someone plays it. The still has its own small clip. If the music's length changes, update `data-length` in `index.html`.
- Space plays or pauses only where it has no other job: never when a button, switch or menu is focused, nor once the Play button is out of sight, where it scrolls.
- A copy of the visitor's own song is kept in the browser (IndexedDB, up to 100 MB) so that it survives a reload, with a "Forget it" button. So the privacy text says "They're never uploaded.", never "or kept". The microphone is never kept.
- Before pushing, run `node --test tests/engine.test.js` and `python3 tests/check.py`. Push to `main`.
