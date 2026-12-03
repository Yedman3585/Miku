// Отрисовка на шилд 3.2" 480x320 (MCUFRIEND_kbv). Фон не хранится в памяти:
// "стирание" = перерисовка кусочка фона из формул (градиент неба + силуэты города + земля).
#include <Arduino.h>
#include <MCUFRIEND_kbv.h>
#include <avr/pgmspace.h>
#include "config.h"
#include "render.h"
#include "sprites.h"
#include "scene.h"
#include "sound.h"

void linkPump();   // miku_runner_mega.ino: принять байты с ПК, пока рисуем

static MCUFRIEND_kbv tft;

#define GROUND_PX   ((int16_t)(GROUND * UNIT_PX))   // 273

static inline int16_t U(float u) { return (int16_t)(u * UNIT_PX + 0.5f); }

// ---------- палитра: день / ночь ----------
// На ПК фон плавно переходит из дня в ночь (раз в 1400 очков). Здесь это 4 ступени (0 день ... 3 ночь);
// на смене ступени сцена перерисовывается целиком (небольшая пауза, раз в несколько сотен очков).
#define NLEVELS     4
#define BAND_H      4                                   // небо рисуется полосами по 4 пикселя
#define NBANDS      ((GROUND_PX + BAND_H - 1) / BAND_H)
#define GND_BANDS   4
#define GND_BAND_H  12
#define GND_LINE    4                                   // тёмная линия по верху земли
#define STAR_COL    0xDF3E

struct RGB { uint8_t r, g, b; };
static RGB mixRGB(RGB a, RGB b, uint16_t t) {           // t: 0..256
  return RGB{(uint8_t)(a.r + (int32_t)(b.r - a.r) * t / 256), (uint8_t)(a.g + (int32_t)(b.g - a.g) * t / 256),
             (uint8_t)(a.b + (int32_t)(b.b - a.b) * t / 256)};
}
static uint16_t C(RGB c) { return tft.color565(c.r, c.g, c.b); }
static uint16_t C(uint8_t r, uint8_t g, uint8_t b) { return tft.color565(r, g, b); }

static uint8_t curLvl = 0;
static uint16_t skyCol[NBANDS], gndCol[GND_BANDS];
static uint16_t farBody, nearBody, farWin, nearWin, gndLine, dashCol;
static uint8_t farLim, nearLim;
static bool starsOn;

static void applyPalette(uint8_t lvl) {
  static const RGB DAY_SKY[3]   = {{255, 232, 242}, {205, 240, 244}, {160, 232, 232}};
  static const RGB NIGHT_SKY[3] = {{10, 8, 38}, {66, 30, 100}, {230, 96, 150}};
  uint16_t t = (uint16_t)lvl * 256 / (NLEVELS - 1);     // 0 .. 256
  for (uint8_t b = 0; b < NBANDS; b++) {
    uint16_t pp = (uint32_t)(b * BAND_H + BAND_H / 2) * 512 / (GROUND_PX - 1);   // 0..512 по высоте неба
    if (pp > 511) pp = 511;
    uint8_t seg = pp >> 8; uint16_t f = pp & 255;
    skyCol[b] = C(mixRGB(mixRGB(DAY_SKY[seg], DAY_SKY[seg + 1], f), mixRGB(NIGHT_SKY[seg], NIGHT_SKY[seg + 1], f), t));
  }
  RGB c1 = mixRGB({64, 150, 160}, {26, 22, 56}, t), c2 = mixRGB({36, 100, 116}, {14, 12, 36}, t);
  for (uint8_t i = 0; i < GND_BANDS; i++) gndCol[i] = C(mixRGB(c1, c2, (2 * i + 1) * 256 / (2 * GND_BANDS)));
  gndLine = C(mixRGB(c2, {0, 0, 0}, 128));
  dashCol = C(mixRGB(c2, mixRGB({150, 220, 222}, {96, 70, 150}, t), 128));
  farBody  = C(mixRGB({140, 205, 214}, {52, 36, 96}, t));
  nearBody = C(mixRGB({96, 170, 188}, {30, 20, 64}, t));
  farWin   = C(mixRGB({190, 235, 238}, {255, 150, 190}, t));
  nearWin  = C(mixRGB({170, 228, 232}, {255, 214, 120}, t));
  farLim   = 38 + (uint32_t)(56 - 38) * t / 256;        // доля горящих окон: днём меньше, ночью больше
  nearLim  = 31 + (uint32_t)(76 - 31) * t / 256;
  starsOn  = lvl >= 2;
  curLvl = lvl;
}

// 0 = день ... 3 = ночь. Как на ПК: косинус от пройденного пути, на заставке всегда ночь.
static uint8_t nightLevel(const Game& g) {
  if (g.state == ST_SPLASH) return NLEVELS - 1;
  float n = (1.0f - cosf(6.2831853f * g.dist * 0.12f / 1400.0f)) * 0.5f;
  uint8_t l = (uint8_t)(n * (NLEVELS - 1) + 0.5f);
  return l > NLEVELS - 1 ? NLEVELS - 1 : l;
}

// ---------- фон: один список прямоугольников для всего ----------
// Фон (небо полосами, звёзды, два слоя домов с окнами, земля) собирается в список закрашенных прямоугольников
// в порядке рисования. Из него и стирается кусок (fillRect), и строится строка при отрисовке Miku без мерцания,
// поэтому оба способа дают один и тот же фон.
struct Prim { int16_t x0, y0, x1, y1; uint16_t col; };
#define MAXPRIM 128
static Prim prims[MAXPRIM];
static uint8_t nprim;
static int16_t cx0, cy0, cx1, cy1;                       // рамка, которую собираем

static void addPrim(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t col) {
  if (x0 < cx0) x0 = cx0;
  if (y0 < cy0) y0 = cy0;
  if (x1 > cx1) x1 = cx1;
  if (y1 > cy1) y1 = cy1;
  if (x1 <= x0 || y1 <= y0 || nprim >= MAXPRIM) return;
  prims[nprim++] = {x0, y0, x1, y1, col};
}

static void addLayer(const SBld* B, uint8_t n, const SWin* W, uint16_t body, uint16_t win, uint8_t lim) {
  for (uint8_t i = 0; i < n; i++) {
    SBld b; memcpy_P(&b, &B[i], sizeof b);
    if (b.x1 <= cx0 || b.x0 >= cx1) continue;
    int16_t top = GROUND_PX - b.h;
    if (top - b.ant >= cy1) continue;
    addPrim(b.x0, top, b.x1, GROUND_PX, body);
    if (b.ant) addPrim(b.ax - 1, top - b.ant, b.ax + 1, top, body);
    for (uint8_t j = 0; j < b.wn; j++) {
      const SWin* w = &W[b.wi + j];
      if (pgm_read_byte(&w->thr) >= lim) continue;
      int16_t wx = b.x0 + pgm_read_byte(&w->dx), wy = top + pgm_read_byte(&w->dy);
      addPrim(wx, wy, wx + 3, wy + 5, win);
    }
  }
}

static void collectBg(int16_t x, int16_t y, int16_t w, int16_t h) {
  cx0 = x; cy0 = y; cx1 = x + w; cy1 = y + h; nprim = 0;
  if (cy0 < GROUND_PX) {
    for (uint8_t b = cy0 / BAND_H; b < NBANDS && b * BAND_H < cy1; b++) addPrim(cx0, b * BAND_H, cx1, (b + 1) * BAND_H, skyCol[b]);
    if (starsOn) {
      for (uint8_t i = 0; i < NSTARS; i++) {
        SStar s; memcpy_P(&s, &STARS[i], sizeof s);
        addPrim(s.x, s.y, s.x + 2, s.y + 2, STAR_COL);
      }
    }
    addLayer(FAR_B, NFAR, FAR_W, farBody, farWin, farLim);
    addLayer(NEAR_B, NNEAR, NEAR_W, nearBody, nearWin, nearLim);
  }
  if (cy1 > GROUND_PX) {
    for (uint8_t i = 0; i < GND_BANDS; i++) addPrim(cx0, GROUND_PX + i * GND_BAND_H, cx1, GROUND_PX + (i + 1) * GND_BAND_H, gndCol[i]);
    addPrim(cx0, GROUND_PX, cx1, GROUND_PX + GND_LINE, gndLine);
  }
}

// Перерисовать фон в прямоугольнике (x,y,w,h)
static void paintBg(int16_t x, int16_t y, int16_t w, int16_t h) {
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > SCREEN_W) w = SCREEN_W - x;
  if (y + h > SCREEN_H) h = SCREEN_H - y;
  if (w <= 0 || h <= 0) return;
  for (int16_t ys = y; ys < y + h; ys += 32) {             // кусками по 32 строки: список прямоугольников небольшой
    collectBg(x, ys, w, min((int16_t)32, (int16_t)(y + h - ys)));
    for (uint8_t i = 0; i < nprim; i++) tft.fillRect(prims[i].x0, prims[i].y0, prims[i].x1 - prims[i].x0, prims[i].y1 - prims[i].y0, prims[i].col);
  }
}

// Одна строка фона шириной n пикселей с x0 в буфер (список прямоугольников уже собран collectBg для этих строк)
static void bgRow(int16_t y, int16_t x0, int16_t n, uint16_t* buf) {
  (void)n;
  for (uint8_t i = 0; i < nprim; i++) {
    const Prim& p = prims[i];
    if (y < p.y0 || y >= p.y1) continue;
    uint16_t* d = buf + (p.x0 - x0);
    for (int16_t k = p.x1 - p.x0; k > 0; k--) *d++ = p.col;
  }
}

// ---------- спрайты с прозрачностью (по строкам, сериями непрозрачных пикселей) ----------
// Данные спрайтов лежат за границей 64 КБ флеша, поэтому читаем их pgm_read_word_far()
// и копируем серию в небольшой буфер в ОЗУ перед отправкой на экран.
#define ROWBUF 200
static uint16_t runBuf[ROWBUF];   // серия пикселей спрайта / строка при отрисовке Miku

// Отправить строку пикселей в уже заданное окно (см. PUSH_REVERSED в config.h)
static void pushRow(uint16_t* b, int16_t n) {
#if PUSH_REVERSED
  for (int16_t i = 0, j = n - 1; i < j; i++, j--) { uint16_t t = b[i]; b[i] = b[j]; b[j] = t; }
#endif
  tft.pushColors(b, n, true);
}

static void blit(const Sprite& s, int16_t x, int16_t y) {
  for (uint16_t r = 0; r < s.h; r++) {
    int16_t yy = y + r;
    if (yy < 0 || yy >= SCREEN_H) continue;
    uint_farptr_t row = s.px + (uint32_t)r * s.w * 2;
    uint16_t c = 0;
    while (c < s.w) {
      while (c < s.w && pgm_read_word_far(row + 2UL * c) == SPRITE_KEY) c++;
      uint16_t c0 = c, n = 0;
      while (c < s.w) {
        uint16_t v = pgm_read_word_far(row + 2UL * c);
        if (v == SPRITE_KEY) break;
        if (n < sizeof(runBuf) / sizeof(runBuf[0])) runBuf[n++] = v;
        c++;
      }
      if (n) {
        int16_t xx = x + c0;
        if (xx < 0 || xx + (int16_t)n > SCREEN_W) continue;
        tft.setAddrWindow(xx, yy, xx + n - 1, yy);
        pushRow(runBuf, n);
      }
    }
  }
}

// ---------- что нарисовано в прошлом кадре (чтобы стереть) ----------
struct Box { int16_t x, y, w, h; bool on; };
static Box prevPlayer, prevObs[MAX_OBS], prevDash[10];
static uint16_t lastScore = 0xFFFF, lastHi = 0xFFFF;
static bool lastShow = true;

static void eraseBox(Box& b) { if (b.on) { paintBg(b.x, b.y, b.w, b.h); b.on = false; } }

// Miku рисуется без мерцания: строки области (старое место + новое) собираются в буфере как фон + спрайт
// и уходят на экран одним куском, поэтому спрайт никогда не пропадает на время стирания.
static void drawPlayer(const Sprite& s, int16_t px, int16_t py) {
  int16_t x0 = px, y0 = py, x1 = px + s.w, y1 = py + s.h;
  if (prevPlayer.on) {
    x0 = min(x0, prevPlayer.x);               y0 = min(y0, prevPlayer.y);
    x1 = max(x1, (int16_t)(prevPlayer.x + prevPlayer.w)); y1 = max(y1, (int16_t)(prevPlayer.y + prevPlayer.h));
  }
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 > SCREEN_W) x1 = SCREEN_W;
  if (y1 > SCREEN_H) y1 = SCREEN_H;
  int16_t n = x1 - x0;
  if (n <= 0 || y1 <= y0 || n > ROWBUF || px < x0 || px + (int16_t)s.w > x1) {   // не должно случаться: старый способ
    eraseBox(prevPlayer);
    blit(s, px, py);
    prevPlayer = {px, py, (int16_t)s.w, (int16_t)s.h, true};
    return;
  }
  for (int16_t ys = y0; ys < y1; ys += 32) {
    int16_t ye = min((int16_t)(ys + 32), y1);
    collectBg(x0, ys, n, ye - ys);
    for (int16_t y = ys; y < ye; y++) {
      bgRow(y, x0, n, runBuf);
      int16_t r = y - py;
      if (r >= 0 && r < (int16_t)s.h) {
        uint_farptr_t row = s.px + (uint32_t)r * s.w * 2;
        uint16_t* d = runBuf + (px - x0);
        for (uint16_t c = 0; c < s.w; c++) {
          uint16_t v = pgm_read_word_far(row + 2UL * c);
          if (v != SPRITE_KEY) d[c] = v;
        }
      }
      tft.setAddrWindow(x0, y, x1 - 1, y);
      pushRow(runBuf, n);
    }
    soundTick(); linkPump();
  }
  prevPlayer = {px, py, (int16_t)s.w, (int16_t)s.h, true};
}

static void hud(const Game& g) {
  tft.setTextSize(3);
  char buf[20];
  if (g.hi != lastHi) {
    paintBg(12, 8, 144, 24);
    tft.setTextColor(C(170, 170, 200));
    snprintf(buf, sizeof buf, "HI %05u", g.hi); tft.setCursor(12, 8); tft.print(buf);
    lastHi = g.hi;
  }
  bool show = g.flash <= 0 || ((int)(g.flash * 8) % 2 == 0);       // счёт мигает после каждых 100 очков
  if (g.score != lastScore || show != lastShow) {
    paintBg(300, 8, 90, 24);
    if (show) { tft.setTextColor(0xFFFF); snprintf(buf, sizeof buf, "%05u", g.score); tft.setCursor(300, 8); tft.print(buf); }
    lastScore = g.score; lastShow = show;
  }
}

// Полная перерисовка сцены в текущей палитре (смена ступени дня/ночи, старт игры, заставка)
static void repaintScene() {
  for (int16_t y = 0; y < SCREEN_H; y += 32) { paintBg(0, y, SCREEN_W, 32); linkPump(); }
  // солнце днём / луна ночью (как на ПК); сюда спрайты не заходят, поэтому стирать их не надо
  uint8_t t = curLvl * 256 / (NLEVELS - 1);
  tft.fillCircle(375, 76, 22, C(mixRGB({255, 160, 175}, {238, 240, 255}, t)));
  if (curLvl >= 2) tft.fillCircle(385, 68, 18, C(66, 30, 100));
  prevPlayer.on = false;
  for (auto& b : prevObs) b.on = false;
  for (auto& b : prevDash) b.on = false;
  lastScore = lastHi = 0xFFFF;
}

void renderResetScene(const Game& g) {
  applyPalette(nightLevel(g));
  repaintScene();
}

void renderInit() {
  spritesInit();
  tft.reset();
  uint16_t id = tft.readID();
  Serial.print(F("LCD id (прочитано)=0x")); Serial.println(id, HEX);
  if (LCD_ID_FORCE) id = LCD_ID_FORCE;
  Serial.print(F("LCD id (используется)=0x")); Serial.println(id, HEX);
  tft.begin(id);
  tft.setRotation(LCD_ROTATION);
  applyPalette(NLEVELS - 1);
  repaintScene();
}

void renderSplash() {
  applyPalette(NLEVELS - 1);
  repaintScene();
  tft.setTextSize(8);
  tft.setTextColor(C(255, 90, 150)); tft.setCursor(43, 73);  tft.print(F("MIKU"));      // розовая тень, как на ПК
  tft.setTextColor(C(90, 235, 220)); tft.setCursor(40, 70);  tft.print(F("MIKU"));
  tft.setTextColor(C(255, 90, 150)); tft.setCursor(43, 143); tft.print(F("RUNNER"));
  tft.setTextColor(0xFFFF);          tft.setCursor(40, 140); tft.print(F("RUNNER"));
  tft.setTextSize(3);     tft.setTextColor(C(255, 110, 170));
  tft.setCursor(40, 230); tft.print(F("PRESS JUMP"));
  blit(spr_idle, 330, GROUND_PX - spr_idle.h);
}

void renderGameOverBox(const Game& g) {
  tft.fillRect(90, 70, 300, 120, C(12, 8, 38));
  tft.drawRect(90, 70, 300, 120, 0xFFFF);
  tft.setTextSize(4); tft.setTextColor(C(255, 110, 170), C(12, 8, 38));
  tft.setCursor(115, 90); tft.print(F("GAME OVER"));
  tft.setTextSize(2); tft.setTextColor(0xFFFF, C(12, 8, 38));
  tft.setCursor(115, 140); tft.print(F("SCORE ")); tft.print(g.score);
  tft.setCursor(115, 162); tft.print(F("BEST  ")); tft.print(g.hi);
}

void renderFrame(const Game& g) {
  // смена ступени дня/ночи -> перерисовать сцену целиком
  uint8_t lv = nightLevel(g);
  if (lv != curLvl) { applyPalette(lv); repaintScene(); }

  // 1) стираем препятствия и чёрточки земли (Miku стирать не надо — см. drawPlayer)
  for (auto& b : prevObs) eraseBox(b);
  for (auto& b : prevDash) eraseBox(b);

  soundTick(); linkPump();

  // 2) Miku: фон + спрайт одним куском
  const Sprite* s = (g.state == ST_OVER) ? &spr_idle : g.ducking ? &spr_duck : (!g.onGround) ? &spr_jump : SPR_RUN[(g.runFrame() / 2) & 3];
  drawPlayer(*s, U(PLAYER_X), U(g.py) - s->h);

  // 3) земля: бегущие чёрточки
  for (uint8_t i = 0; i < 10; i++) {
    int16_t x = (int16_t)(((i * 53 + 17) * 7 - (int32_t)(g.dist * UNIT_PX)) % (SCREEN_W + 40));
    if (x < 0) x += SCREEN_W + 40;
    x -= 20;
    Box d = {x, (int16_t)(GROUND_PX + 12 + (i * 11) % 24), 14, 3, true};
    if (d.x >= 0 && d.x + d.w <= SCREEN_W) { tft.fillRect(d.x, d.y, d.w, d.h, dashCol); prevDash[i] = d; }
  }

  // 4) препятствия (поверх Miku)
  for (uint8_t i = 0; i < MAX_OBS; i++) {
    const Obstacle& o = g.obs[i];
    if (o.kind == OBS_NONE) continue;
    if (o.kind == OBS_FLY) {
      int16_t x = U(o.x), y = U(o.top);
      if (x < 0 || x + spr_fly.w >= SCREEN_W) continue;
      blit(spr_fly, x, y);
      prevObs[i] = {x, y, (int16_t)spr_fly.w, (int16_t)spr_fly.h, true};
    } else {
      const Sprite& sp = (o.kind == OBS_LEEK_L) ? spr_leek_l : spr_leek_s;
      int16_t lw = (o.kind == OBS_LEEK_L) ? LEEK_L_W : LEEK_S_W;
      int16_t x0 = U(o.x), y = GROUND_PX - sp.h, wTot = 0;
      for (uint8_t k = 0; k < o.n; k++) {
        int16_t x = U(o.x + k * (lw + 1));
        if (x >= 0 && x + sp.w < SCREEN_W) { blit(sp, x, y); wTot = x + sp.w - x0; }
      }
      prevObs[i] = {x0, y, wTot, (int16_t)sp.h, wTot > 0};
    }
  }

  soundTick(); linkPump();
  hud(g);
}
