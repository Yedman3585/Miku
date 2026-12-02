#include <Arduino.h>
#include <avr/pgmspace.h>
#include "config.h"
#include "sound.h"

// 0 = пауза, 1 = тянуть предыдущую ноту, иначе частота в Гц. Один шаг = 1/8 такта.
#define R 0
#define H 1
// 4 такта по 8 шагов: Am - F - C - G
static const uint16_t LEAD[32] PROGMEM = {
  659, H, 523, 659, 880, H, 784, 659,     // Am
  698, H, 523, 698, 880, H, 784, 698,     // F
  659, H, 523, 659, 784, H, 659, 523,     // C
  587, H, 494, 587, 784, H, 698, 587,     // G
};
static const uint16_t BASS[32] PROGMEM = {
  220, 330, 220, 330, 220, 330, 220, 330,
  175, 262, 175, 262, 175, 262, 175, 262,
  262, 392, 262, 392, 262, 392, 262, 392,
  196, 294, 196, 294, 196, 294, 196, 294,
};
#define SONG_LEN 32

struct Tone { uint16_t hz, ms; };
static const Tone SFX_JUMP[]  PROGMEM = { {500, 35}, {750, 35}, {1000, 45} };
static const Tone SFX_DING[]  PROGMEM = { {1319, 70}, {1760, 130} };
static const Tone SFX_DEAD_A[] PROGMEM = { {330, 100}, {247, 100}, {185, 100}, {110, 300} };
static const Tone SFX_DEAD_B[] PROGMEM = { {440, 100}, {330, 100}, {247, 100}, {165, 300} };

struct Chan {
  uint8_t pin;
  uint16_t cur;                 // что сейчас звучит (0 = тишина)
  const Tone* sfx;              // активный эффект (PROGMEM) или nullptr
  uint8_t sfxLen, sfxIdx;
  uint32_t sfxUntil;
};
static Chan chA = {PIN_BUZ_A, 0, nullptr, 0, 0, 0};
static Chan chB = {PIN_BUZ_B, 0, nullptr, 0, 0, 0};

static bool musicOn = false;
static uint8_t step = 0;
static uint32_t nextStep = 0;
static uint16_t stepMs = 170;

static void play(Chan& c, uint16_t hz) {
  if (hz == c.cur) return;
  c.cur = hz;
  if (hz) tone(c.pin, hz); else noTone(c.pin);
}

static void startSfx(Chan& c, const Tone* seq, uint8_t len) {
  c.sfx = seq; c.sfxLen = len; c.sfxIdx = 0; c.sfxUntil = 0;
}

static void sfxTick(Chan& c, uint32_t now) {
  if (!c.sfx || now < c.sfxUntil) return;
  if (c.sfxIdx >= c.sfxLen) { c.sfx = nullptr; noTone(c.pin); c.cur = 0; return; }
  Tone t; memcpy_P(&t, &c.sfx[c.sfxIdx++], sizeof t);
  c.cur = t.hz;
  tone(c.pin, t.hz);
  c.sfxUntil = now + t.ms;
}

void soundInit() {
  pinMode(PIN_BUZ_A, OUTPUT);
  pinMode(PIN_BUZ_B, OUTPUT);
  noTone(PIN_BUZ_A);
  noTone(PIN_BUZ_B);
}

void soundSetSpeed(float speed) {
  float k = (speed - START_SPEED) / (MAX_SPEED - START_SPEED);
  if (k < 0) k = 0; if (k > 1) k = 1;
  stepMs = (uint16_t)(150.0f - 50.0f * k);       // 150 мс -> 100 мс на шаг
}

void soundState(GameState s) {
  if (s == ST_SPLASH) { musicOn = true; step = 0; nextStep = 0; stepMs = 170; }
  if (s == ST_PLAY)   { musicOn = true; step = 0; nextStep = 0; stepMs = 150; chA.sfx = chB.sfx = nullptr; }
  if (s == ST_OVER)   { musicOn = false; play(chA, 0); play(chB, 0); }
}

void soundEvents(uint8_t ev) {
  if (ev & EV_JUMP) startSfx(chB, SFX_JUMP, 3);
  if (ev & EV_DING) startSfx(chB, SFX_DING, 2);
  if (ev & EV_HIT) {
    musicOn = false;
    startSfx(chA, SFX_DEAD_A, 4);
    startSfx(chB, SFX_DEAD_B, 4);
  }
}

void soundTick() {
  uint32_t now = millis();

  // музыка: на новом шаге обновляем оба голоса
  if (musicOn && now >= nextStep) {
    nextStep = (nextStep == 0 || now - nextStep > 2UL * stepMs) ? now + stepMs : nextStep + stepMs;
    uint16_t l = pgm_read_word(&LEAD[step]);
    uint16_t b = pgm_read_word(&BASS[step]);
    step = (step + 1) % SONG_LEN;
    if (!chA.sfx && l != H) play(chA, l);
    if (!chB.sfx && b != H) play(chB, b);
  }

  // эффекты: перекрывают музыку на своём бузере
  bool bWas = chB.sfx != nullptr, aWas = chA.sfx != nullptr;
  sfxTick(chA, now);
  sfxTick(chB, now);
  if (bWas && !chB.sfx) chB.cur = 0;     // после эффекта бас вернётся на следующем шаге
  if (aWas && !chA.sfx) chA.cur = 0;
}
