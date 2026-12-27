"""Draws the two hearing diagrams and writes them into index.html. Run: python3 tools/diagrams.py
Bark band edges: Zwicker (1961). Equal-loudness curves: the formula and table in ISO 226:2003.
The 2023 edition differs by at most 0.6 dB (about 1 unit on this drawing), but its full table isn't openly published."""
import math, pathlib, re
PAGE = pathlib.Path(__file__).resolve().parent.parent / 'index.html'
EDGES = [20, 100, 200, 300, 400, 510, 630, 770, 920, 1080, 1270, 1480, 1720, 2000, 2320, 2700, 3150, 3700, 4400, 5300, 6400, 7700, 9500, 12000, 15500]
F = [20, 25, 31.5, 40, 50, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000, 10000, 12500]
AF = [.532, .506, .480, .455, .432, .409, .387, .367, .349, .330, .315, .301, .288, .276, .267, .259, .253, .250, .246, .244, .243, .243, .243, .242, .242, .245, .254, .271, .301]
LU = [-31.6, -27.2, -23, -19.1, -15.9, -13, -10.3, -8.1, -6.2, -4.5, -3.1, -2, -1.1, -.4, 0, .3, .5, 0, -2.7, -4.1, -1, 1.7, 2.5, 1.2, -2.1, -7.1, -11.2, -10.7, -3.1]
TF = [78.5, 68.7, 59.5, 51.1, 44, 37.5, 31.5, 26.5, 22.1, 17.9, 14.4, 11.4, 8.6, 6.2, 4.4, 3, 2.2, 2.4, 3.5, 1.7, -1.3, -4.2, -6, -5.4, -1.5, 6, 12.6, 13.9, 12.3]

def level(phon, i):                  # sound pressure (dB) that sounds as loud as `phon`
    a = 4.47e-3 * (10 ** (.025 * phon) - 1.15) + (.4 * 10 ** ((TF[i] + LU[i]) / 10 - 9)) ** AF[i]
    return 10 / AF[i] * math.log10(a) - LU[i] + 94

def width(f):                        # half-power width of one Tone Hills resonator, as in tone-hills.c
    return (.1 * f / (1 + f / 700) + .008 * f + 1.2) * math.sqrt(math.sqrt(2) - 1)

def talking():                       # the table in tone-hills.c: extra decibels needed, at the level of talking
    return [round(level(60, i) - 60, 1) for i in range(29)]

TICKS = ((50, '50'), (100, '100'), (200, '200'), (500, '500'), (1000, '1k'), (2000, '2k'), (5000, '5k'), (10000, '10k'))
def axis(X, top, base):
    return ''.join(f'<path d="M{X(f):.1f} {top}V{base}" stroke="#2a3568"/><text x="{X(f):.1f}" y="{base + 17}" text-anchor="middle">{t}</text>' for f, t in TICKS)
def svg(h, label, body):
    return f'<svg viewBox="0 0 360 {h}" role="img" aria-label="{label}">{body}</svg>'

def bark():
    X = lambda f: 6 + 348 * math.log(f / 20) / math.log(15500 / 20); o = [axis(X, 40, 112)]
    for i, (a, b) in enumerate(zip(EDGES, EDGES[1:])):
        o.append(f'<path d="M{X(a) + .7:.1f} 46H{X(b) - .7:.1f}V106H{X(a) + .7:.1f}z" fill="{"#1c3aff" if i % 2 else "#4a63ff"}"/>')
        m = math.sqrt(a * b); w = width(m); l, r = X(m - w / 2), X(m + w / 2); o.append(f'<path d="M{l:.1f} 60H{max(r, l + 1):.1f}V92H{l:.1f}z" fill="#fff"/>')
    for a, b, t, x, side in ((100, 200, 'a whole octave', 200, 'end'), (920, 1080, 'under 3 semitones', 920, 'start')):
        o.append(f'<path d="M{X(a):.1f} 40V34H{X(b):.1f}V40" fill="none" stroke="#5fe6ff" stroke-width="1.5"/><text class="k" x="{X(x):.1f}" y="25" text-anchor="{side}">{t}</text>')
    o.append('<text x="354" y="150" text-anchor="end">Pitch, in Hz</text>')
    return svg(156, 'The 24 Bark bands as blocks along the pitch range. The band from 100 to 200 hertz covers a whole octave, while the one from 920 to 1080 hertz covers under 3 semitones. A thin white mark in each band shows how much narrower one Tone Hills resonator is.', ''.join(o))

def loud():
    X = lambda f: 34 + 318 * math.log(f / 20) / math.log(12500 / 20); Y = lambda d: 240 - 1.78 * d; o = [axis(X, 20, 240)]
    for d in range(0, 121, 20): o.append(f'<path d="M34 {Y(d):.1f}H352" stroke="#2a3568"/><text x="29" y="{Y(d) + 4.5:.1f}" text-anchor="end">{d}</text>')
    talk = f' id="talk" data-flat="{Y(60):.1f}"'
    for p, c in ((20, '#4a63ff'), (40, '#8c9cff'), (60, '#fff'), (80, '#b9c2ee')):
        pts = ' '.join(f'{X(f):.1f},{Y(level(p, i)):.1f}' for i, f in enumerate(F))
        o.append(f'<polyline{talk if p == 60 else ""} points="{pts}" fill="none" stroke="{c}" stroke-width="{3 if p == 60 else 2}" stroke-linejoin="round"/>')
    for p, t in ((80, 'Loud'), (60, 'Talking'), (40, 'Quiet'), (20, 'Very quiet')): o.append(f'<text class="k h" x="{X(720):.1f}" y="{Y(level(p, 15)) - 8:.1f}" text-anchor="middle">{t}</text>')
    o.append('<polyline id="ours" points="' + ' '.join(f'{X(f):.1f},{Y(60 + .4 * t):.1f}' for f, t in zip(F, talking())) + '" fill="none" stroke="#5fe6ff" stroke-width="2.5" stroke-dasharray="6 4"/>' + f'<text class="h t" x="{X(22):.1f}" y="{Y(54):.1f}">Tone Hills</text>')
    o.append('<text x="352" y="278" text-anchor="end">Pitch, in Hz</text><text x="2" y="12">Decibels needed</text>')
    return svg(284, 'Four equal-loudness curves. Each one is high at the bass end, dips lowest around 3,000 to 4,000 hertz, and rises again in the high treble, so deep bass needs far more decibels to sound as loud. The curves are steepest for quiet sounds. A dashed line shows how far Tone Hills follows the curve for talking, as set by the Match your hearing slider.', ''.join(o))

if __name__ == '__main__':
    c = (PAGE.parent / 'tone-hills.c').read_text(); rows = re.findall(r'\{([\d.]+)f?, (-?[\d.]+)f?\}', c[c.index('HEARING_CURVE[][2]'):c.index('static float hearing_match')])
    assert [(float(f), float(v)) for f, v in rows[1:-1]] == list(zip(F, talking())), 'the table in tone-hills.c is out of step'
    s = PAGE.read_text()
    for name, art in (('bark', bark()), ('loud', loud())):
        s, n = re.subn(rf'(<!--{name}-->).*?(<!--/{name}-->)', lambda m: m[1] + art + m[2], s, flags=re.S); assert n == 1, name
    PAGE.write_text(s)
    ratio = [(b - a) / width(math.sqrt(a * b)) for a, b in zip(EDGES, EDGES[1:])]
    print('Bark band / resonator width: least', round(min(ratio), 1), 'most', round(max(ratio), 1))
    print('semitones, 920-1080:', round(12 * math.log2(1080 / 920), 2), ' share of bands at least an octave wide:', [e for e in zip(EDGES, EDGES[1:]) if e[1] / e[0] >= 2])
    for p in (20, 40, 80): print(p, 'phon: 50 Hz needs', round(level(p, 4) - level(p, 17), 1), 'dB more than 1 kHz; lowest at', F[min(range(29), key=lambda i: level(p, i))], 'Hz')
    print('Talking curve at 50 Hz', talking()[4], 'dB')
