"""Сквозная проверка трансляции: Game (Python) -> pack_mega -> link.h (C++) -> сравнение.
    python tools/test_link.py        (нужен g++, pygame/numpy/PIL как для игры)"""
import os, subprocess, sys, tempfile
os.environ.setdefault("SDL_VIDEODRIVER", "dummy"); os.environ.setdefault("SDL_AUDIODRIVER", "dummy")
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE)
sys.path.insert(0, ROOT)
import miku_runner as m

class Snd:                       # заглушка звука, запоминает события
    def __init__(s): s.ev = 0
    def play(s, n): s.ev |= {"jump": 1, "hit": 2, "ding": 4}.get(n, 0)
    def music_on(s): pass
    def open_game(s): pass

class Inp: jump_pressed = jump_held = duck_held = False; click = None

m.random.seed(5)
snd = Snd(); g = m.Game(snd); inp = Inp()
g.state = "splash"
stream = b""; expect = []
for f in range(4000):
    g.bot(inp)
    g.update(1 / 60, inp)
    if f % 2 == 0:
        pkt = m.pack_mega(g, snd.ev)
        if f == 40: pkt = b"\x12\x34\xA5" + pkt[:10] + pkt            # мусор + оборванный пакет перед целым
        if f == 80: pkt = pkt[:-1] + bytes([pkt[-1] ^ 0xFF])           # битая сумма — должен выбросить
        else: expect.append((g.state, g.on_ground, g.score, g.hi, g.py, g.dist, snd.ev, g.ducking, g.speed,
                             [(o.kind, getattr(o, "n", 1), o.x, o.top, o.w, o.h) for o in g.obs[:4]]))
        stream += pkt; snd.ev = 0
src = os.path.join(ROOT, "arduino", "miku_runner_mega")
exe = os.path.join(tempfile.mkdtemp(), "tl")
subprocess.check_call(["g++", "-O2", "-std=c++11", "-I", src, os.path.join(HERE, "test_link_host.cpp"), os.path.join(src, "game.cpp"), "-o", exe])
out = subprocess.run([exe], input=stream, capture_output=True, check=True).stdout.decode().splitlines()
assert len(out) == len(expect), (len(out), len(expect))
bad = 0
smap = {"gate": 0, "splash": 0, "play": 1, "over": 2}
for line, e in zip(out, expect):
    t = line.split()
    state, og, score, hi, py, dist, spd, duck, ev = int(t[1]), int(t[2]), int(t[3]), int(t[4]), float(t[5]), float(t[6]), float(t[7]), int(t[8]), int(t[9])
    ok = (state == smap[e[0]] and og == e[1] and score == e[2] and hi == e[3] and duck == e[7] and ev & 7 == e[6] & 7 and abs(dist - e[5]) < 0.3)
    # py в мире Mega = 73 - (54 - py_pc): проверяем высоту над землёй
    ok = ok and abs((73 - py) - (m.GROUND - e[4])) < 0.07
    for i, o in enumerate(t[10:]):
        k, n, x, top, w, h = o.split(","); k = int(k)
        if i < len(e[9]):
            ek, en, ex, etop, ew, eh = e[9][i]
            ok = ok and abs(float(x) - ex) < 0.07 and abs(float(w) - ew) < 0.01 and abs(float(h) - eh) < 0.01 and abs((73 - float(top)) - (m.GROUND - etop)) < 0.07
        else:
            ok = ok and k == 0
    bad += not ok
    if not ok and bad < 4: print("MISMATCH", line, e)
print(f"пакетов принято {len(out)}, ожидалось {len(expect)}, несовпадений {bad}")
sys.exit(1 if bad else 0)
