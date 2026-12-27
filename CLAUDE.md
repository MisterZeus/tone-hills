# Notes for Claude

- Plain English and British spelling.
- The page's Content Security Policy forbids inline scripts, `<style>` blocks and `style` attributes. Set styles from script through `element.style`.
- After changing `tone-hills.c`, run `sh build.sh` and commit `tone-hills.wasm` with it.
- After changing the CSS, scripts or engine, run `python3 stamp.py`, which updates the `?v=` marks in `index.html`.
- Slow work must not block the page: the tune is made in a worker, and the opening still is worked out in slices.
- Keep "Your sounds stay on this device." followed by "They're never uploaded or kept."
- Before pushing, run `node --test tests/engine.test.js` and `python3 tests/check.py`. Push to `main`.
