"""Marks each file in index.html with its contents, so that browsers never mix an old file with a new page.
Run after changing any of them: python3 stamp.py"""
import hashlib, pathlib, re
ROOT = pathlib.Path(__file__).resolve().parent

def stamped():
    page = (ROOT / 'index.html').read_text()
    return re.sub(r'"([\w./-]+)\?v=\w+"', lambda m: f'"{m[1]}?v={hashlib.sha256((ROOT / m[1]).read_bytes()).hexdigest()[:8]}"', page)

if __name__ == '__main__':
    (ROOT / 'index.html').write_text(stamped())
