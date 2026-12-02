// Звук на двух пассивных бузерах (tone(), без блокировок).
//   бузер A — мелодия, бузер B — бас-арпеджио; эффекты (прыжок, рубеж, удар) перекрывают бас.
//   Темп музыки растёт вместе со скоростью игры.
#pragma once
#include <stdint.h>
#include "game.h"

void soundInit();
void soundEvents(uint8_t ev);           // события из Game (EV_JUMP / EV_DING / EV_HIT)
void soundState(GameState s);           // вызвать при смене состояния игры
void soundSetSpeed(float speed);        // скорость игры -> темп
void soundTick();                       // дёргать как можно чаще (в т.ч. из render)
