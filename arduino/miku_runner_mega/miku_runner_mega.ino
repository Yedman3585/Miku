// =====================================================================
//  Miku Runner — самостоятельная версия для Arduino Mega 2560
//  Экран: шилд 3.2" TFT 480x320 (MCUFRIEND_kbv).
//  Управление: левая кнопка — прыжок / старт, правая — присесть.
//  Звук: два пассивных бузера (мелодия + бас/эффекты).
//  Режим "трансляция": если по USB идёт miku_runner.py --mega, игру крутит ПК, а Mega только рисует.
//  Нет пакетов с ПК — играет сама (демо-бот, см. AUTOPLAY в config.h). Serial: 500000 бод.
//
//  Библиотеки (Инструменты -> Управлять библиотеками):
//    "MCUFRIEND_kbv"  (и "Adafruit GFX Library")
//  Плата: Arduino Mega or Mega 2560.
//
//  Спрайты лежат в sprites.h (генерируется: python tools/export_sprites.py).
// =====================================================================
#include <EEPROM.h>
#include "config.h"
#include "game.h"
#include "link.h"
#include "render.h"
#include "sound.h"

Game game;

int32_t game_random(int32_t lo, int32_t hi) { return random(lo, hi); }

static bool prevJump = false;
static LinkParser linkRx;
static bool remote = false;            // true, пока игру крутит ПК
static uint32_t lastPkt = 0;

// Дёргается и из отрисовки: USB-буфер всего 64 байта, пока рисуем кадр, пакеты не должны теряться.
void linkPump() { while (Serial.available()) linkRx.feed((uint8_t)Serial.read()); }

// Кнопки -> ПК в формате джойстика ("J x y кнопка"): левая = кнопка, правая = "вниз". Шлём при изменении и раз в 0.5 с.
static void sendButtons(bool j, bool d, uint32_t ms) {
  static uint8_t last = 255; static uint32_t lastMs = 0;
  uint8_t s = (j ? 1 : 0) | (d ? 2 : 0);
  if (s == last && ms - lastMs < 500) return;
  last = s; lastMs = ms;
  Serial.println(F("MEGA"));                          // ПК по этой строке понимает, что подключена Mega
  Serial.print(F("J 512 ")); Serial.print(d ? 1023 : 512); Serial.print(' '); Serial.println(j ? 1 : 0);
}
static uint32_t lastMicros = 0;

static uint16_t loadHi() {
  uint16_t v = 0;
  EEPROM.get(EEPROM_HI_ADDR, v);
  return v == 0xFFFF ? 0 : v;
}

// Антидребезг: состояние принимаем, только если оно держится >= 12 мс
struct Button {
  uint8_t pin; bool stable, raw; uint32_t since;
  bool read(uint32_t ms) {
    bool r = digitalRead(pin) == LOW;
    if (r != raw) { raw = r; since = ms; }
    if (ms - since >= 12) stable = raw;
    return stable;
  }
};
static Button btnJump = {PIN_BTN_JUMP, false, false, 0};
static Button btnDuck = {PIN_BTN_DUCK, false, false, 0};

#if AUTOPLAY
// Бот (проверен на ПК: tools/test_game_host.cpp): прыгает за ~0.37 с до препятствия, приседает под высоким летящим луком.
static void autoPlay(bool& jumpPressed, bool& jumpHeld, bool& duckHeld) {
  if ((game.state == ST_SPLASH || game.state == ST_OVER) && game.stateT > 2.5f) { jumpPressed = true; return; }
  if (game.state != ST_PLAY) return;
  bool jump = false, duck = false, jumped = false;
  Rect pr = game.playerRect();
  float pc = pr.x + pr.w / 2;
  for (uint8_t i = 0; i < MAX_OBS; i++) {
    const Obstacle& o = game.obs[i];
    if (o.kind == OBS_NONE || o.x + o.w < pr.x - 1) continue;
    float oc = o.x + o.w / 2;
    if (o.kind == OBS_FLY && o.top < GROUND - 20) { if (oc - pc < 30) duck = true; }
    else if (!jumped && game.onGround && oc - pc < game.speed * 0.37f + (o.kind != OBS_FLY ? 4 : 0)) { jump = jumped = true; }
  }
  if (jump) jumpPressed = true;
  jumpHeld = jumpHeld || jump || !game.onGround;
  duckHeld = duckHeld || duck;
}
#endif

void setup() {
  Serial.begin(LINK_BAUD);
  pinMode(PIN_BTN_JUMP, INPUT_PULLUP);
  pinMode(PIN_BTN_DUCK, INPUT_PULLUP);
  randomSeed(analogRead(A15) ^ micros());
  soundInit();
  renderInit();
  game.begin(loadHi());
  renderSplash();
  soundState(ST_SPLASH);
  lastMicros = micros();
}

void loop() {
  uint32_t now = micros();
  float dt = (now - lastMicros) / 1e6f;
  lastMicros = now;
  if (dt > 0.05f) dt = 0.05f;

  uint32_t ms = millis();
  bool rawJump = btnJump.read(ms);
  bool rawDuck = btnDuck.read(ms);
  sendButtons(rawJump, rawDuck, ms);
  linkPump();

  GameState before = game.state;
  bool newFrame = true;
  if (linkRx.pending) {                              // пришло состояние с ПК
    if (!remote) { remote = true; before = (GameState)0xFF; }   // первый пакет: перерисовать всё
    lastPkt = ms;
    linkRx.take(game);
  } else if (remote) {
    newFrame = false;                                // новых данных нет — ничего не рисуем
    if (ms - lastPkt > LINK_TIMEOUT_MS) {            // ПК пропал: возвращаемся к локальной игре
      remote = false;
      game.begin(game.hi);
      before = (GameState)0xFF;
      newFrame = true;
    }
  }
  if (!remote) {
    bool jumpHeld = rawJump;
    bool duckHeld = rawDuck;
    bool jumpPressed = jumpHeld && !prevJump;
    prevJump = jumpHeld;
#if AUTOPLAY
    autoPlay(jumpPressed, jumpHeld, duckHeld);
#endif
    game.update(dt, jumpPressed, jumpHeld, duckHeld);
  }

  if (before != game.state) {
    if (game.state == ST_PLAY) renderResetScene(game);
    if (game.state == ST_SPLASH) renderSplash();
    if (game.state == ST_OVER) {
      if (!remote) EEPROM.put(EEPROM_HI_ADDR, game.hi);   // рекорд сохраняем при проигрыше (рекорд ПК не трогаем)
      renderFrame(game);
      renderGameOverBox(game);
    }
    soundState(game.state);
  }
  if (game.state == ST_PLAY && newFrame) {
    soundSetSpeed(game.speed);
    renderFrame(game);                               // внутри дёргает soundTick() и linkPump()
  }

  soundEvents(game.events);
  game.events = 0;
  soundTick();
}
