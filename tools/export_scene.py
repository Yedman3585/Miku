"""
Выгружает фон из ПК-версии (силуэты города с окнами, звёзды) в arduino/miku_runner_mega/scene.h.
Берёт ТЕ ЖЕ генераторы со ВТОРЫМИ теми же зёрнами, что miku_runner.py, и пересчитывает координаты
с окна 1024x512 на экран 480x320. Запуск:  python tools/export_scene.py
"""
import os
import random

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(os.path.dirname(HERE), "arduino", "miku_runner_mega", "scene.h")

WIN_W, GH_PC = 1024, 432                 # ширина окна ПК и линия земли там (54 * 8)
GROUND_PX = 273                          # линия земли на экране Mega (int(73 * 3.75))
SX, SY = 480 / WIN_W, GROUND_PX / GH_PC


def layer(seed, hmin, hmax, p_night):
    """Тот же алгоритм, что skyline() в miku_runner.py (порядок вызовов random менять нельзя!)."""
    rnd = random.Random(seed)
    x, blds, wins = 0, [], []
    while x < WIN_W:
        w = min(rnd.randrange(48, 120, 8), WIN_W - x)
        h = rnd.randrange(hmin, hmax, 8)
        top = GH_PC - h
        ant = rnd.random() < 0.3 and w > 56
        first = len(wins)
        for wy in range(top + 12, GH_PC - 8, 16):
            for wx in range(x + 8, x + w - 10, 16):
                r = rnd.random()
                if r < p_night:      # окно горит, если r < вероятности (днём вероятность меньше)
                    wins.append((round((wx - x) * SX), round((wy - top) * SY), int(r * 256)))
        blds.append((round(x * SX), round((x + w) * SX), round((x + w // 2) * SX),
                     round(h * SY), round(24 * SY) if ant else 0, first, len(wins) - first))
        x += w + rnd.choice((0, 0, 8, 16))
    return blds, wins


def emit(name, blds, wins):
    o = [f"static const SBld {name}_B[] PROGMEM = {{\n"]
    o += [f"  {{{a},{b},{c},{d},{e},{f},{g}}},\n" for a, b, c, d, e, f, g in blds]
    o.append("};\n")
    o.append(f"static const SWin {name}_W[] PROGMEM = {{\n")
    for i in range(0, len(wins), 8):
        o.append("  " + ",".join(f"{{{a},{b},{c}}}" for a, b, c in wins[i:i + 8]) + ",\n")
    o.append("};\n")
    o.append(f"#define N{name} {len(blds)}\n\n")
    return "".join(o)


def main():
    far_b, far_w = layer(1, 80, 200, 0.22)       # дальний слой: окна днём 0.15, ночью 0.22
    near_b, near_w = layer(7, 40, 140, 0.30)     # ближний слой: окна днём 0.12, ночью 0.30
    rnd = random.Random(3)                       # звёзды: как в PCView
    stars = []
    for _ in range(70):
        x, y = rnd.randrange(WIN_W), rnd.randrange(int(GH_PC * 0.6))
        rnd.choice((2, 3, 4)); rnd.random()
        sy = round(y * SY)
        if sy < 150 and len(stars) < 40:         # только выше самых высоких домов
            stars.append((round(x * SX), sy))
    out = ["// СГЕНЕРИРОВАНО tools/export_scene.py — не правь руками.\n",
           "// Силуэты города (дальний и ближний слой) с окнами и звёзды, пересчитанные из miku_runner.py на экран 480x320.\n",
           "#pragma once\n#include <stdint.h>\n#include <avr/pgmspace.h>\n\n",
           "struct SBld { int16_t x0, x1, ax; uint8_t h, ant; uint16_t wi; uint8_t wn; };   // дом: границы, x антенны, высота, высота антенны, окна\n",
           "struct SWin { uint8_t dx, dy, thr; };     // окно: смещение от левого края/верха дома; горит, если thr < порога\n",
           "struct SStar { int16_t x, y; };\n\n",
           emit("FAR", far_b, far_w), emit("NEAR", near_b, near_w),
           "static const SStar STARS[] PROGMEM = {" + ",".join(f"{{{x},{y}}}" for x, y in stars) + "};\n",
           f"#define NSTARS {len(stars)}\n"]
    with open(OUT, "w") as f:
        f.write("".join(out))
    print(f"дальний слой: {len(far_b)} домов, {len(far_w)} окон; ближний: {len(near_b)} домов, {len(near_w)} окон; звёзд {len(stars)} -> {OUT}")


if __name__ == "__main__":
    main()
