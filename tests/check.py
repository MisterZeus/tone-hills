"""Browser checks. Run: python3 tests/check.py   (needs Playwright for Python)
Set AXE=/path/to/axe.min.js to include the accessibility checks."""
import math, mimetypes, os, pathlib, struct, wave, io
from playwright.sync_api import sync_playwright

ROOT, BASE = pathlib.Path(__file__).resolve().parent.parent, 'https://greeky.org/tone-hills/'
AXE = os.environ.get('AXE'); failed = 0
mimetypes.add_type('application/wasm', '.wasm')

def check(name, ok, detail=''):
    global failed
    if not ok: failed += 1
    print('ok  ' if ok else 'FAIL', name, '' if ok else detail)

def serve(route):
    url = route.request.url.split('?')[0]
    if not url.startswith(BASE): return route.abort()
    f = ROOT / (url[len(BASE):] or 'index.html')
    if not f.is_file(): return route.fulfill(status=404)
    route.fulfill(body=f.read_bytes(), content_type=mimetypes.guess_type(f.name)[0] or 'application/octet-stream')

def beep():
    b = io.BytesIO(); w = wave.open(b, 'wb'); w.setnchannels(1); w.setsampwidth(2); w.setframerate(44100)
    w.writeframes(b''.join(struct.pack('<h', int(9000 * math.sin(i * 440 * math.tau / 44100))) for i in range(44100 * 3))); w.close(); return b.getvalue()

WATCH = """window.CLS=0;window.LONG=[];window.CSP=[];
new PerformanceObserver(l=>l.getEntries().forEach(e=>{if(!e.hadRecentInput)CLS+=e.value})).observe({type:'layout-shift',buffered:true});
new PerformanceObserver(l=>l.getEntries().forEach(e=>LONG.push(Math.round(e.duration)))).observe({type:'longtask',buffered:true});
document.addEventListener('securitypolicyviolation',e=>CSP.push(e.violatedDirective+' '+e.blockedURI))"""
HASH = "(()=>{const c=document.getElementById('pic'),d=c.getContext('2d').getImageData(0,0,c.width,c.height).data;let h=0;for(let i=0;i<d.length;i+=41)h=(h*31+d[i])|0;return h})()"

with sync_playwright() as pw:
    b = pw.chromium.launch(args=['--autoplay-policy=no-user-gesture-required', '--use-fake-ui-for-media-stream', '--use-fake-device-for-media-stream'])
    for w, h, slow in ((390, 844, 4), (1280, 900, 1), (320, 700, 1), (844, 390, 1)):
        tag = f'{w}x{h}:'; c = b.new_context(viewport={'width': w, 'height': h}, permissions=['microphone']); p = c.new_page(); errs = []
        p.on('pageerror', lambda e: errs.append(str(e))); p.on('console', lambda m: m.type == 'error' and 'ERR_FAILED' not in m.text and errs.append(m.text))
        p.route('**/*', serve); p.add_init_script(WATCH)
        if slow > 1: c.new_cdp_session(p).send('Emulation.setCPUThrottlingRate', {'rate': slow})
        p.goto(BASE); blank = p.evaluate(HASH); p.wait_for_timeout(8000 if slow > 1 else 3000)
        long = p.evaluate('LONG'); print('    long tasks at load, slowed', slow, 'times:', long)
        check(tag + ' never freezes for long', max(long + [0]) < 400, long)
        check(tag + ' opens with a still', p.evaluate(HASH) != blank); check(tag + ' nothing jumps', p.evaluate('CLS') < .02, p.evaluate('CLS'))
        check(tag + ' no sideways scroll', p.evaluate('document.documentElement.scrollWidth') <= w)
        small = p.evaluate("[...document.querySelectorAll('button,input:not(#file),select,label.b,#src')].filter(e=>e.offsetParent&&(e.offsetHeight<24||e.offsetWidth<24)).map(e=>e.id)"); check(tag + ' targets big enough', not small, small)
        a = p.evaluate(HASH); p.click('#tune'); p.wait_for_timeout(2500); check(tag + ' tune plays', p.evaluate(HASH) != a and p.text_content('#pp') == 'Pause', p.text_content('#now'))
        p.click('#pp'); p.wait_for_timeout(700); a = p.evaluate(HASH); p.wait_for_timeout(400); check(tag + ' pause holds the picture', a == p.evaluate(HASH) and p.text_content('#pp') == 'Play')
        p.set_input_files('#file', {'name': '<b>beep.wav', 'mimeType': 'audio/wav', 'buffer': beep()}); p.wait_for_timeout(1200); check(tag + ' own file plays', p.text_content('#now') == '<b>beep.wav' and p.evaluate(HASH) != a)
        p.wait_for_timeout(2600); check(tag + ' and stops at the end', p.text_content('#pp') == 'Play')
        p.set_input_files('#file', {'name': 'bad.mp3', 'mimeType': 'audio/mpeg', 'buffer': b'not sound'}); p.wait_for_timeout(700); check(tag + ' a bad file is explained', "can't play" in p.text_content('#now'), p.text_content('#now'))
        p.click('#mic'); p.wait_for_timeout(1500); a = p.evaluate(HASH); p.wait_for_timeout(1200); check(tag + ' microphone works', p.evaluate(HASH) != a and p.get_attribute('#mic', 'aria-pressed') == 'true', p.text_content('#now'))
        p.click('#mic'); check(tag + ' microphone stops', p.get_attribute('#mic', 'aria-pressed') == 'false')
        p.focus('#p4'); p.keyboard.press('Space'); check(tag + ' switches work by keyboard', not p.is_checked('#p4'))
        hidden = p.evaluate("(()=>{const bad=[];for(const e of document.querySelectorAll('#list input,.set input,.set select')){e.focus();const r=e.getBoundingClientRect(),s=document.getElementById('stage').getBoundingClientRect();if(r.top<s.bottom-1&&r.bottom>s.top)bad.push(e.id)}return bad})()"); check(tag + ' the picture never covers the focus', not hidden, hidden)
        if AXE:
            c.new_cdp_session(p).send('Runtime.evaluate', {'expression': pathlib.Path(AXE).read_text()})
            v = p.evaluate("axe.run().then(r=>r.violations.map(v=>v.id+' x'+v.nodes.length+' '+v.nodes[0].target+' '+(v.nodes[0].any[0]?.message||'').slice(0,160)))"); check(tag + ' accessibility', not v, v)
        csp = [x for x in p.evaluate('CSP') if 'goatcounter' not in x and 'report-uri' not in x]
        check(tag + ' security policy', not csp, csp); check(tag + ' no script errors', not errs, errs)
        p.reload(); p.wait_for_timeout(1500); check(tag + ' settings are remembered', not p.is_checked('#p4')); c.close()
    c = b.new_context(); p = c.new_page(); p.route('**/*', serve); p.add_init_script('delete window.WebAssembly;delete window.Worker'); p.goto(BASE); p.wait_for_timeout(1500)
    check('blocked WebAssembly is explained', 'NoScript' in p.text_content('#now'), p.text_content('#now')); check('and the buttons are off', p.is_disabled('#tune'))
    b.close()
print('\nAll passed' if not failed else f'\n{failed} failed'); raise SystemExit(bool(failed))
