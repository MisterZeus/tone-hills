"""Browser checks. Run: python3 tests/check.py   (needs Playwright for Python)
Set AXE=/path/to/axe.min.js to include the accessibility checks."""
import io, math, mimetypes, os, pathlib, re, struct, sys, wave
from playwright.sync_api import sync_playwright

ROOT, BASE = pathlib.Path(__file__).resolve().parent.parent, 'https://greeky.org/tone-hills/'
AXE = os.environ.get('AXE'); failed = 0
sys.path.insert(0, str(ROOT)); sys.dont_write_bytecode = True
from stamp import stamped
mimetypes.add_type('application/wasm', '.wasm'); mimetypes.add_type('audio/ogg', '.opus'); mimetypes.add_type('audio/mp4', '.m4a')

def check(name, ok, detail=''):
    global failed
    if not ok: failed += 1
    print('ok  ' if ok else 'FAIL', name, '' if ok else detail)

def serve(route):
    url = route.request.url.split('?')[0]
    if not url.startswith(BASE): return route.abort()
    f = ROOT / (url[len(BASE):] or 'index.html')
    if not f.is_file(): return route.fulfill(status=404)
    send(route, f.read_bytes(), mimetypes.guess_type(f.name)[0] or 'application/octet-stream')

def send(route, body, kind):               # in parts if asked, as GitHub Pages does, so that sound can be streamed
    m = re.match(r'bytes=(\d+)-(\d*)', route.request.headers.get('range', ''))
    if not m: return route.fulfill(body=body, content_type=kind, headers={'Accept-Ranges': 'bytes'})
    a, z = int(m[1]), min(int(m[2] or len(body)), len(body) - 1)
    route.fulfill(status=206, body=body[a:z + 1], content_type=kind, headers={'Accept-Ranges': 'bytes', 'Content-Range': f'bytes {a}-{z}/{len(body)}'})

def beep(seconds=3):
    b = io.BytesIO(); w = wave.open(b, 'wb'); w.setnchannels(1); w.setsampwidth(2); w.setframerate(44100)
    w.writeframes(b''.join(struct.pack('<h', int(9000 * math.sin(i * 440 * math.tau / 44100))) for i in range(44100 * seconds))); w.close(); return b.getvalue()

WATCH = """window.CLS=0;window.LONG=[];window.CSP=[];
new PerformanceObserver(l=>l.getEntries().forEach(e=>{if(!e.hadRecentInput)CLS+=e.value})).observe({type:'layout-shift',buffered:true});
new PerformanceObserver(l=>l.getEntries().forEach(e=>LONG.push(Math.round(e.duration)))).observe({type:'longtask',buffered:true});
document.addEventListener('securitypolicyviolation',e=>CSP.push(e.violatedDirective+' '+e.blockedURI))"""
HASH = "(()=>{const c=document.getElementById('pic'),d=c.getContext('2d').getImageData(0,0,c.width,c.height).data;let h=0;for(let i=0;i<d.length;i+=41)h=(h*31+d[i])|0;return h})()"

CLASH = """(()=>{const out=[],e=[...document.querySelectorAll('header h1,header p,#src')];
for(const font of ['','Liberation Sans Narrow, Arial Narrow, sans-serif','serif','monospace']){document.body.style.fontFamily=font;
const r=e.map(x=>{if(x.id)return x.getBoundingClientRect();const g=document.createRange();g.selectNodeContents(x);return g.getBoundingClientRect()});
for(let i=0;i<3;i++)for(let k=i+1;k<3;k++)if(r[i].left<r[k].right&&r[k].left<r[i].right&&r[i].top<r[k].bottom-6&&r[k].top<r[i].bottom-6)out.push(font+' '+i+k)}
document.body.style.fontFamily='';return out})()"""

check('file marks are up to date (python3 stamp.py)', stamped() == (ROOT / 'index.html').read_text())
with sync_playwright() as pw:
    b = pw.chromium.launch(args=['--autoplay-policy=no-user-gesture-required', '--use-fake-ui-for-media-stream', '--use-fake-device-for-media-stream'])
    for w, h, slow in ((390, 844, 4), (411, 780, 1), (1280, 900, 1), (320, 700, 1), (844, 390, 1)):
        tag = f'{w}x{h}:'; c = b.new_context(viewport={'width': w, 'height': h}, permissions=['microphone']); p = c.new_page(); errs = []
        p.on('pageerror', lambda e: errs.append(str(e))); p.on('console', lambda m: m.type == 'error' and 'ERR_FAILED' not in m.text and errs.append(m.text))
        p.route('**/*', serve); p.add_init_script(WATCH)
        if slow > 1: c.new_cdp_session(p).send('Emulation.setCPUThrottlingRate', {'rate': slow})
        p.goto(BASE); blank = p.evaluate(HASH); p.wait_for_timeout(8000 if slow > 1 else 3000)
        long = p.evaluate('LONG'); print('    long tasks at load, slowed', slow, 'times:', long)
        check(tag + ' never freezes for long', max(long + [0]) < 400, long)
        check(tag + ' opens with a still', p.evaluate(HASH) != blank); check(tag + ' nothing jumps', p.evaluate('CLS') < .02, p.evaluate('CLS'))
        check(tag + ' no sideways scroll', p.evaluate('document.documentElement.scrollWidth') <= w)
        clash = p.evaluate(CLASH); check(tag + ' nothing in the header overlaps', not clash, clash)
        clash = p.evaluate("[...document.querySelectorAll('figure svg')].flatMap(s=>{const o=s.getBoundingClientRect(),r=[...s.querySelectorAll('text')].map(t=>[t.textContent,t.getBoundingClientRect()]);return r.flatMap(([a,x],i)=>[...r.slice(i+1).filter(([b,y])=>x.left<y.right&&y.left<x.right&&x.top<y.bottom-3&&y.top<x.bottom-3).map(([b])=>a+' on '+b),...(x.left<o.left-1||x.right>o.right+1||x.top<o.top-3||x.bottom>o.bottom+1?[a+' cut off']:[])])})"); check(tag + ' diagram labels are clear', not clash, clash)
        small = p.evaluate("[...document.querySelectorAll('button,input,select,#src')].filter(e=>e.offsetParent&&(e.offsetHeight<24||e.offsetWidth<24)).map(e=>e.id)"); check(tag + ' targets big enough', not small, small)
        on = lambda: p.evaluate("[...document.querySelectorAll('#from button')].filter(b=>b.getAttribute('aria-pressed')==='true').map(b=>b.id).join()")
        pp = lambda: p.text_content('#pp'); now = lambda: p.text_content('#now')
        def moving():
            a = p.evaluate(HASH); p.wait_for_timeout(700); return p.evaluate(HASH) != a
        place = "[...document.querySelectorAll('#play button')].map(b=>{const r=b.getBoundingClientRect();return [r.x,r.y,r.width].map(Math.round)+''}).join(' ')"; p.evaluate('scrollTo(0,0)'); where = p.evaluate(place)
        check(tag + ' starts paused on the orchestra', on() == 'tune' and pp() == 'Play')
        p.click('#pp'); p.wait_for_timeout(1500); check(tag + ' orchestra plays', moving() and pp() == 'Pause', now())
        p.click('#pp'); p.wait_for_timeout(700); check(tag + ' pause holds the picture', not moving() and pp() == 'Play' and 'paused' in now(), now())
        p.click('#mic'); check(tag + ' changing source while paused stays paused', on() == 'mic' and pp() == 'Mic On' and not moving(), now())
        p.click('#pp'); p.wait_for_timeout(1000); check(tag + ' microphone plays', moving() and pp() == 'Mic Off', now())
        p.click('#tune'); p.wait_for_timeout(1000); check(tag + ' changing source while playing keeps playing', on() == 'tune' and pp() == 'Pause' and moving(), now())
        p.click('#mic'); p.click('#tune'); p.click('#mic'); p.click('#tune'); p.wait_for_timeout(1500); check(tag + ' quick changes settle on the last one', on() == 'tune' and pp() == 'Pause' and moving() and 'Egmont' in now(), now())
        spot = p.evaluate("seek.value*1")
        with p.expect_file_chooser() as fc: p.click('#own')
        check(tag + ' cancelling the file picker changes nothing', on() == 'tune' and pp() == 'Pause')
        fc.value.set_files({'name': '<b>beep.wav', 'mimeType': 'audio/wav', 'buffer': beep()}); p.wait_for_timeout(1000); check(tag + ' your music plays', on() == 'own' and '<b>beep.wav' in now() and moving(), now())
        p.wait_for_timeout(2600); check(tag + ' and stops at the end', pp() == 'Play', now())
        p.click('#pp'); p.wait_for_timeout(600); check(tag + ' and plays again', pp() == 'Pause' and moving(), now())
        p.click('#tune'); p.wait_for_timeout(500); check(tag + ' the orchestra picks up where it left off', 0 < (p.evaluate("seek.value*1") - spot) % 1000 < 400, [spot, p.evaluate("seek.value")])
        p.click('#own'); p.wait_for_timeout(300); check(tag + ' your music is remembered', on() == 'own' and 'beep' in now(), now())
        p.set_input_files('#file', {'name': 'bad.mp3', 'mimeType': 'audio/mpeg', 'buffer': b'not sound'}); p.wait_for_timeout(700); check(tag + ' a bad file is explained', "can't play" in now() and pp() == 'Play', now())
        a = p.evaluate(HASH); line = p.get_attribute('#ours', 'points'); p.focus('#hear'); p.keyboard.press('End'); p.wait_for_timeout(300)
        check(tag + ' the hearing slider redraws a paused picture and the diagram', p.evaluate(HASH) != a and p.get_attribute('#ours', 'points') != line and p.text_content('#hearv') == '100')
        a = p.evaluate(HASH); names = p.evaluate("(()=>{const h=document.getElementById('hue'),bad=[];for(let v=-180;v<=180;v+=4){h.value=v;h.oninput();const n=['mid','left','right'].map(k=>document.querySelector('#list .c-'+k).textContent);if(new Set(n).size<3)bad.push(v+' '+n)}return bad})()"); check(tag + ' the three colours always have different names', not names, names)
        p.evaluate("(()=>{const h=document.getElementById('hue');h.value=120;h.oninput()})()"); p.wait_for_timeout(300); check(tag + ' the colour slider recolours a paused picture', p.evaluate(HASH) != a and 'stays red' in p.text_content('#d32'), p.text_content('#d32'))
        p.evaluate("(()=>{const h=document.getElementById('hue');h.value=0;h.oninput()})()")
        p.click('#mic'); p.evaluate('scrollTo(0,0)'); check(tag + ' buttons stay put', p.evaluate(place) == where, [where, p.evaluate(place)])
        p.focus('#p4'); p.keyboard.press('Space'); check(tag + ' switches work by keyboard', not p.is_checked('#p4'))
        hidden = p.evaluate("(()=>{const bad=[];for(const e of document.querySelectorAll('#list input,.set input,.set select')){e.focus();const r=e.getBoundingClientRect(),s=document.getElementById('stage').getBoundingClientRect();if(r.top<s.bottom-1&&r.bottom>s.top)bad.push(e.id)}return bad})()"); check(tag + ' the picture never covers the focus', not hidden, hidden)
        if AXE:
            c.new_cdp_session(p).send('Runtime.evaluate', {'expression': pathlib.Path(AXE).read_text()})
            v = p.evaluate("axe.run().then(r=>r.violations.map(v=>v.id+' x'+v.nodes.length+' '+v.nodes[0].target+' '+(v.nodes[0].any[0]?.message||'').slice(0,160)))"); check(tag + ' accessibility', not v, v)
        csp = [x for x in p.evaluate('CSP') if 'goatcounter' not in x and 'report-uri' not in x]
        check(tag + ' security policy', not csp, csp); check(tag + ' no script errors', not errs, errs)
        p.reload(); p.wait_for_timeout(1500); check(tag + ' settings are remembered', not p.is_checked('#p4')); c.close()
    c = b.new_context(viewport={'width': 390, 'height': 844}); p = c.new_page(); errs = []; p.on('pageerror', lambda e: errs.append(str(e))); p.route('**/*', serve); p.add_init_script(WATCH)
    on = lambda: p.evaluate("[...document.querySelectorAll('#from button')].filter(b=>b.getAttribute('aria-pressed')==='true').map(b=>b.id).join()"); now = lambda: p.text_content('#now')
    def moving():
        a = p.evaluate(HASH); p.wait_for_timeout(600); return p.evaluate(HASH) != a
    song = {'name': 'song <i>.wav', 'mimeType': 'audio/wav', 'buffer': beep(12)}
    p.goto(BASE); p.wait_for_timeout(1500); check('nothing is kept to begin with', not p.is_visible('#kept'))
    p.set_input_files('#file', song); p.wait_for_timeout(600); check('a picked song is kept', p.is_visible('#kept') and 'ready' in now() and 'choose another' in now(), now())
    p.click('#pp'); p.wait_for_timeout(3000); p.reload(); p.wait_for_timeout(1500)
    check('it is back after a reload, paused where it was', on() == 'own' and 'song <i>.wav is paused' in now() and p.is_visible('#kept') and p.evaluate('seek.value*1') > 150, [on(), now(), p.evaluate('seek.value')]); check('and the page did not jump', p.evaluate('CLS') < .02, p.evaluate('CLS'))
    p.click('#pp'); p.wait_for_timeout(700); check('and it carries on playing', 'choose another' in now() and moving() and p.evaluate('seek.value*1') > 200, [now(), p.evaluate('seek.value')])
    if AXE: c.new_cdp_session(p).send('Runtime.evaluate', {'expression': pathlib.Path(AXE).read_text()}); v = p.evaluate("axe.run().then(r=>r.violations.map(v=>v.id+' '+v.nodes[0].target))"); check('accessible with a song kept', not v, v)
    p.click('#pp'); p.wait_for_timeout(200); check('the hint stays when paused', 'paused' in now() and 'choose another' in now(), now()); p.click('#pp'); p.wait_for_timeout(300)
    p.click('#tune'); p.wait_for_timeout(300); check('the note hides with other sources', not p.is_visible('#kept')); p.click('#own'); p.wait_for_timeout(400)
    p.click('#forget'); check('forgetting says so, and keeps playing', not p.is_visible('#kept') and 'forgotten' in now() and moving(), now())
    p.reload(); p.wait_for_timeout(1200); left = p.evaluate("new Promise(r=>{const q=indexedDB.open('tone-hills',1);q.onsuccess=()=>{const g=q.result.transaction('song').objectStore('song').count();g.onsuccess=()=>{q.result.close();r(g.result)}}})")
    check('and it is really gone', on() == 'tune' and left == 0, [on(), left])
    p.set_input_files('#file', song); p.wait_for_timeout(500); p.set_input_files('#file', {**song, 'name': 'second.wav'}); p.wait_for_timeout(500); p.reload(); p.wait_for_timeout(1000); check('only the latest song is kept', 'second.wav' in now(), now())
    p.evaluate("new Promise(r=>{const q=indexedDB.deleteDatabase('tone-hills');q.onsuccess=r})"); p.reload(); p.wait_for_timeout(1200); check('a missing copy is explained', on() == 'tune' and "couldn't be opened" in now(), now()); p.click('#pp'); p.wait_for_timeout(1200); check('and the tune still plays', moving())
    p.set_input_files('#file', {'name': 'bad.mp3', 'mimeType': 'audio/mpeg', 'buffer': b'not sound'}); p.wait_for_timeout(700); p.reload(); p.wait_for_timeout(1000); check('a bad file is not kept', on() == 'tune', now()); check('no errors along the way', not errs, errs); c.close()
    # every setting comes back
    c = b.new_context(viewport={'width': 390, 'height': 844}, permissions=['microphone']); p = c.new_page(); errs = []; p.on('pageerror', lambda e: errs.append(str(e))); p.route('**/*', serve); p.goto(BASE); p.wait_for_timeout(1500)
    STATE = "[...document.querySelectorAll('input[role=switch],.set input,.set select')].map(e=>e.id+'='+(e.type==='checkbox'?e.checked:e.value)).join(' ')"; seek = lambda: p.evaluate('seek.value*1')
    first = p.evaluate(STATE)
    p.evaluate("for(const e of document.querySelectorAll('input[role=switch]'))e.click();range.value='65,6000';range.onchange();for(const [k,v] of [['sens',5],['hear',75],['hue',60],['secs',4]]){const e=document.getElementById(k);e.value=v;e.oninput()}")
    want = p.evaluate(STATE); p.reload(); p.wait_for_timeout(1200); got = p.evaluate(STATE)
    check('every switch, slider and view comes back', got == want and all(x not in first.split() for x in want.split()), [first, want, got]); check('and is shown as set', p.text_content('#hearv') + p.text_content('#secsv') == '754')
    p.set_input_files('#file', song); p.wait_for_timeout(500); p.click('#pp'); p.wait_for_timeout(2500); p.click('#pp'); p.wait_for_timeout(200); mine = seek()
    p.click('#tune'); p.wait_for_timeout(200); p.click('#pp'); p.wait_for_timeout(1500); p.click('#pp'); p.wait_for_timeout(200); tune = seek()
    p.click('#own'); p.wait_for_timeout(200); check('each source keeps its own place while paused', abs(seek() - mine) < 3 and mine > 100, [mine, tune, seek()])
    p.click('#tune'); p.wait_for_timeout(200); check('and so does the tune', abs(seek() - tune) < 3 and tune > 0, [tune, seek()])
    p.reload(); p.wait_for_timeout(2500); check('the chosen source comes back, not just the song', on() == 'tune' and 'paused' in now() and abs(seek() - tune) < 3, [on(), now(), tune, seek()])
    p.focus('#seek'); p.keyboard.press('End'); p.keyboard.press('Home'); [p.keyboard.press('PageUp') for _ in range(3)]; moved = seek(); check('the slider works before playing', p.is_enabled('#seek') and moved > 100, moved)
    p.reload(); p.wait_for_timeout(2500); check('a moved slider is remembered', abs(seek() - moved) < 3, [moved, seek()]); p.click('#pp'); p.wait_for_timeout(700); check('and playing starts from there', moved <= seek() < moved + 200, [moved, seek()]); p.click('#pp')
    p.click('#own'); p.wait_for_timeout(200); check('the song is still at its place', abs(seek() - mine) < 3, [mine, seek()])
    p.click('#mic'); p.reload(); p.wait_for_timeout(1500); check('the microphone comes back chosen, but not listening', on() == 'mic' and p.text_content('#pp') == 'Mic On' and 'start listening' in now(), [on(), now()]); check('no errors with settings', not errs, errs)
    p.evaluate("localStorage.setItem('tone-hills','{\"on\":\"x\",\"range\":\"no\",\"from\":7}');addEventListener('pagehide',e=>e.stopImmediatePropagation(),true)"); p.add_init_script("if(!sessionStorage.bad){sessionStorage.bad=1;localStorage.setItem('tone-hills','{\"on\":\"x\",\"range\":\"no\",\"from\":7}')}"); p.reload(); p.wait_for_timeout(1500)
    check('damaged settings do no harm', not errs and p.evaluate('range.value') != '' and p.is_checked('#p1'), errs); c.close()
    c = b.new_context(); p = c.new_page(); p.route('**/*', serve); p.add_init_script("Object.defineProperty(window,'indexedDB',{value:{open(){throw Error('no')}}})"); p.goto(BASE); p.wait_for_timeout(1000); p.set_input_files('#file', song); p.wait_for_timeout(400); p.click('#pp'); p.wait_for_timeout(800)
    check('without storage, songs still play', p.text_content('#pp') == 'Pause' and not p.is_visible('#kept'), p.text_content('#now')); c.close()
    # Space plays and pauses, but only where it has no other job
    c = b.new_context(viewport={'width': 1280, 'height': 700}); p = c.new_page(); errs = []; p.on('pageerror', lambda e: errs.append(str(e))); p.route('**/*', serve); p.goto(BASE); p.wait_for_timeout(1500)
    pp = lambda: p.text_content('#pp'); top = lambda: p.evaluate('scrollY')
    def space(key='Space', wait=700): p.keyboard.press(key); p.wait_for_timeout(wait); return pp()
    p.evaluate("pp.scrollIntoView({block:'end'})"); y = top()
    check('space: plays, then pauses, without scrolling', [space(), space(), top()] == ['Pause', 'Play', y], [pp(), top(), y])
    p.focus('#seek'); check('space: works on the position bar', [space(), space()] == ['Pause', 'Play'])
    p.focus('#pp'); check('space: presses a focused Play button once', [space(), space()] == ['Pause', 'Play'])
    p.focus('#mic'); check('space: presses other buttons as usual', space() == 'Mic On' and p.get_attribute('#mic', 'aria-pressed') == 'true', pp()); p.click('#tune'); p.evaluate('document.activeElement.blur()')
    check('space: with Shift or Ctrl does nothing here', [space('Shift+Space'), space('Control+Space')] == ['Play', 'Play']); p.evaluate("pp.scrollIntoView({block:'end'})")
    p.keyboard.down('Space'); [p.keyboard.down('Space') for _ in range(5)]; p.keyboard.up('Space'); p.wait_for_timeout(500); check('space: holding it down counts once', pp() == 'Pause'); space()
    p.evaluate("how.scrollIntoView()"); p.wait_for_timeout(300); y = top(); check('space: still scrolls further down the page', space() == 'Play' and top() > y, [pp(), y, top()])
    p.evaluate('scrollTo(0,0)'); p.wait_for_timeout(400); p.click('#full'); p.wait_for_timeout(500)
    check('space: works in full screen, and stays there', [space(), space(), p.evaluate('!!document.fullscreenElement')] == ['Pause', 'Play', True], pp())
    check('space: is mentioned', p.is_visible('#keys')); check('space: no errors', not errs, errs); c.close()
    c = b.new_context(viewport={'width': 390, 'height': 844}, has_touch=True, is_mobile=True); p = c.new_page(); p.route('**/*', serve); p.goto(BASE); check('space: is not mentioned on a phone', not p.is_visible('#keys')); c.close()
    # the two copies of the orchestra: Opus first, AAC when Opus can't be played or read (this browser has no AAC, so a WAV stands in for it)
    for how in ('normal', 'no opus', 'broken opus', 'nothing'):
        c = b.new_context(); p = c.new_page(); asked = []; errs = []; p.on('pageerror', lambda e: errs.append(str(e)))
        def sounds(route):
            u = route.request.url.split('?')[0]
            if '/sounds/' not in u: return serve(route)
            name = u.rsplit('/', 1)[1]; name in asked or asked.append(name)
            if how == 'nothing': return route.abort()
            if u.endswith('.m4a'): return send(route, beep(8), 'audio/mp4')
            return route.fulfill(body=b'broken', content_type='audio/ogg') if how == 'broken opus' else serve(route)
        p.route('**/*', sounds)
        if how == 'no opus': p.add_init_script("HTMLMediaElement.prototype.canPlayType=t=>t.includes('ogg')?'':'maybe'")
        p.goto(BASE); p.wait_for_timeout(1500); kinds = {'normal': ['opus'], 'no opus': ['m4a'], 'broken opus': ['opus', 'm4a'], 'nothing': ['opus', 'm4a']}[how]
        check('orchestra, ' + how + ': opens with only the still', asked == ['still.' + k for k in kinds], asked); p.click('#pp'); p.wait_for_timeout(1500)
        check('orchestra, ' + how + ': then fetches the music', asked == [n + k for n in ('still.', 'orchestra.') for k in kinds], asked)
        if how == 'nothing':
            check('orchestra, nothing: says so', "couldn't be loaded" in p.text_content('#now') and p.text_content('#pp') == 'Play', p.text_content('#now')); p.unroute('**/*'); p.route('**/*', serve); p.click('#pp'); p.wait_for_timeout(900); check('and trying again works', p.text_content('#pp') == 'Pause', p.text_content('#now'))
        else:
            check('orchestra, ' + how + ': plays', p.text_content('#pp') == 'Pause' and p.evaluate('seek.value*1') > 0, p.text_content('#now'))
        if how == 'normal':
            check('the stated length is right', p.evaluate("new Promise(r=>{const a=new Audio(tune.dataset.opus);a.onloadedmetadata=()=>r(Math.abs(a.duration-tune.dataset.length))})") < .05)
            p.evaluate("seek.value=980;seek.dispatchEvent(new Event('input'));seek.dispatchEvent(new Event('change'))"); p.wait_for_timeout(4500); check('the orchestra loops', p.text_content('#pp') == 'Pause' and 0 < p.evaluate('seek.value*1') < 100, p.evaluate('seek.value'))
            p.click('#pp'); p.reload(); p.wait_for_timeout(1000); check('its place is shown before it is fetched', 0 < p.evaluate('seek.value*1') < 100 and p.is_enabled('#seek'), p.evaluate('seek.value'))
        check('orchestra, ' + how + ': no errors', not errs, errs); c.close()
    c = b.new_context(); p = c.new_page(); p.route('**/*', serve); p.add_init_script('delete window.WebAssembly;delete window.Worker'); p.goto(BASE); p.wait_for_timeout(1500)
    check('blocked WebAssembly is explained', 'NoScript' in p.text_content('#now'), p.text_content('#now')); check('and the buttons are off', p.is_disabled('#pp'))
    c = b.new_context(viewport={'width': 390, 'height': 844}); p = c.new_page(); p.route('**/*', serve); p.goto(BASE); p.wait_for_timeout(800); check('a modern browser gets no warning', not p.is_visible('#old')); c.close()
    c = b.new_context(viewport={'width': 390, 'height': 844}); p = c.new_page(); p.route('**/*', serve); p.add_init_script("WebAssembly.validate=()=>false;WebAssembly.instantiate=()=>Promise.reject(new WebAssembly.CompileError('simd'))"); p.goto(BASE); p.wait_for_timeout(1000)
    check('an old browser is asked to update', p.is_visible('#old') and not p.is_visible('#pic') and 'iOS 16.4' in p.text_content('#old') and "can't run" in p.text_content('#now') and p.is_disabled('#pp'), p.text_content('#now'))
    if AXE: c.new_cdp_session(p).send('Runtime.evaluate', {'expression': pathlib.Path(AXE).read_text()}); v = p.evaluate("axe.run().then(r=>r.violations.map(v=>v.id+' '+v.nodes[0].target))"); check('the warning is accessible', not v, v)
    c.close()
    c = b.new_context(); p = c.new_page(); p.route('**/*', lambda r: r.abort() if '.wasm' in r.request.url else serve(r)); p.goto(BASE); p.wait_for_timeout(1000); check('a lost connection is not blamed on the browser', not p.is_visible('#old') and 'connection' in p.text_content('#now'), p.text_content('#now')); c.close()
    b.close()
print('\nAll passed' if not failed else f'\n{failed} failed'); raise SystemExit(bool(failed))
