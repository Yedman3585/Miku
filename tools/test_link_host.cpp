// Проверка разбора пакетов с ПК (arduino/miku_runner_mega/link.h): читает бинарный поток из stdin,
// после каждого принятого пакета печатает состояние игры. Сравнивается с Python: tools/test_link.py
#include <stdio.h>
#include "link.h"

int32_t game_random(int32_t lo, int32_t hi) { return lo; }

int main() {
  static LinkParser rx;
  static Game g;
  g.begin(0);
  int c, k = 0;
  while ((c = getchar()) != EOF) {
    rx.feed((uint8_t)c);
    if (rx.pending) {
      rx.take(g);
      printf("%d %d %d %u %u %.3f %.3f %.3f %d %u", k++, (int)g.state, (int)g.onGround, g.score, g.hi, g.py, g.dist, g.speed, (int)g.ducking, g.events);
      g.events = 0;
      for (int i = 0; i < MAX_OBS; i++) printf(" %d,%d,%.3f,%.1f,%.1f,%.1f", g.obs[i].kind, g.obs[i].n, g.obs[i].x, g.obs[i].top, g.obs[i].w, g.obs[i].h);
      printf("\n");
    }
  }
  return 0;
}
