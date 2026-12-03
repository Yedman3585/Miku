// Режим "трансляция с ПК": ПК (miku_runner.py --mega) крутит игру и ~30 раз в секунду шлёт по USB
// короткий пакет с состоянием; Mega рисует сцену своими спрайтами. Картинку целиком передавать нельзя:
// кадр 480x320 это 300 КБ, а USB даёт ~50 КБ/с.
// Файл не зависит от Arduino.h, поэтому разбор пакетов проверяется на ПК (tools/test_link_host.cpp).
//
// Пакет (33 байта):  A5 5A | 30 байт данных | XOR всех 30 байт данных
//   0      состояние: 0 заставка, 1 игра, 2 проигрыш
//   1      флаги: бит0 на земле, бит1 присел, бит2 вспышка (каждые 100 очков)
//   2      события для звука: бит0 прыжок, бит1 удар, бит2 звонок
//   3      скорость мира (ед./с)
//   4-5    счёт (u16)    6-7   рекорд (u16)
//   8-9    высота Miku над землёй * 8 (u16)
//   10-13  пройденный путь * 4 (u32)
//   14-29  4 препятствия по 4 байта: вид|(штук<<4), x*8 (i16), высота над землёй (только для летающего)
#pragma once
#include <stdint.h>
#include "game.h"

#define LINK_BAUD        500000UL
#define LINK_PAYLOAD     30
#define LINK_LEN         (2 + LINK_PAYLOAD + 1)
#define LINK_TIMEOUT_MS  1500          // нет пакетов столько времени -> возвращаемся к локальной игре

static_assert(MAX_OBS == 4, "пакет рассчитан на 4 препятствия");

struct LinkParser {
  uint8_t buf[LINK_LEN];
  uint8_t pkt[LINK_PAYLOAD];
  uint8_t n = 0;
  bool pending = false;       // есть непринятый пакет
  uint8_t evAcc = 0;          // события из всех пакетов с прошлого применения (чтобы не потерять звук)

  // Кормим байтами из Serial. Можно вызывать когда угодно (в том числе во время отрисовки):
  // игру он не трогает, только запоминает последний целый пакет.
  void feed(uint8_t c) {
    if (n == 0) { if (c == 0xA5) buf[n++] = c; return; }
    if (n == 1) { if (c == 0x5A) buf[n++] = c; else if (c != 0xA5) n = 0; return; }
    buf[n++] = c;
    if (n < LINK_LEN) return;
    n = 0;
    uint8_t x = 0;
    for (uint8_t i = 0; i < LINK_PAYLOAD; i++) x ^= buf[2 + i];
    if (x != buf[LINK_LEN - 1]) {                            // побитый пакет — выбрасываем,
      for (uint8_t i = 1; i < LINK_LEN; i++) {               // но ищем в нём начало следующего (перепосадка по синхробайтам)
        if (buf[i] != 0xA5 || (i + 1 < LINK_LEN && buf[i + 1] != 0x5A)) continue;
        n = LINK_LEN - i;
        for (uint8_t k = 0; k < n; k++) buf[k] = buf[i + k];
        break;
      }
      return;
    }
    for (uint8_t i = 0; i < LINK_PAYLOAD; i++) pkt[i] = buf[2 + i];
    evAcc |= pkt[2] & 7;
    pending = true;
  }

  // Переносит последний пакет в игру.
  void take(Game& g) {
    pending = false;
    const uint8_t* p = pkt;
    g.state    = p[0] == 1 ? ST_PLAY : p[0] == 2 ? ST_OVER : ST_SPLASH;
    g.onGround = p[1] & 1;
    g.ducking  = (p[1] & 2) != 0;
    g.flash    = (p[1] & 4) ? 1.0f : 0.0f;
    g.events  |= evAcc; evAcc = 0;
    g.speed    = p[3];
    g.score    = rd16(p + 4);
    g.hi       = rd16(p + 6);
    g.py       = GROUND - rd16(p + 8) / 8.0f;
    g.dist     = (rd16(p + 10) | ((uint32_t)rd16(p + 12) << 16)) / 4.0f;
    for (uint8_t i = 0; i < MAX_OBS; i++) {
      const uint8_t* q = p + 14 + 4 * i;
      Obstacle& o = g.obs[i];
      o.kind = q[0] & 15;
      o.n = q[0] >> 4;
      o.x = (int16_t)rd16(q + 1) / 8.0f;
      if (o.kind == OBS_FLY) {
        o.w = FLY_W; o.h = FLY_H; o.n = 1; o.top = GROUND - (float)q[3];
      } else if (o.kind == OBS_LEEK_S || o.kind == OBS_LEEK_L) {
        bool l = o.kind == OBS_LEEK_L;
        if (o.n < 1) o.n = 1;
        o.w = (l ? LEEK_L_W : LEEK_S_W) * o.n + (o.n - 1);
        o.h = l ? LEEK_L_H : LEEK_S_H;
        o.top = GROUND - o.h;
      } else {
        o.kind = OBS_NONE;
      }
    }
  }

 private:
  static uint16_t rd16(const uint8_t* p) { return p[0] | ((uint16_t)p[1] << 8); }
};
