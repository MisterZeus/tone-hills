# Notes for Claude

- Plain English and British spelling.
- The page's Content Security Policy forbids inline scripts, `<style>` blocks and `style` attributes. Set styles from script through `element.style`.
- After changing `tone-hills.c`, run `sh build.sh` and commit `tone-hills.wasm` with it.
- After changing the CSS, scripts or engine, run `python3 stamp.py`, which updates the `?v=` marks in `index.html`.
- The hearing diagrams in `index.html` are written by `python3 tools/diagrams.py`. If the resonator widths or weighting in `tone-hills.c` change, update its `width` and `talking` too, and the figures quoted in the text.
- Slow work must not block the page: the tune is made in a worker, and the opening still is worked out in slices.
- A copy of the visitor's own song is kept in the browser (IndexedDB, up to 100 MB) so that it survives a reload, with a "Forget it" button. So the privacy text says "They're never uploaded.", never "or kept". The microphone is never kept.
- Before pushing, run `node --test tests/engine.test.js` and `python3 tests/check.py`. Push to `main`.
