// =====================================================================
//  Самый простой тест экрана: заливка тёмно-синим + надпись.
//  Контроллер задан вручную (ST7796), чтение ID на этом шилде не работает.
//  Нужна библиотека MCUFRIEND_kbv с включённым режимом 16-битного Mega-шилда (см. README).
//  Каждые 4 секунды цвет сменяется: тёмно-синий -> красный -> зелёный -> синий -> ...
// =====================================================================
#include <MCUFRIEND_kbv.h>

MCUFRIEND_kbv tft;

void paint(uint16_t bg, const __FlashStringHelper* name) {
  tft.fillScreen(bg);
  tft.setTextColor(0xFFFF);
  tft.setTextSize(5);
  tft.setCursor(30, 120);
  tft.print(F("MIKU RUNNER"));
  tft.setTextSize(3);
  tft.setCursor(30, 190);
  tft.print(name);
}

void setup() {
  Serial.begin(115200);
  tft.reset();
  tft.begin(0x7796);
  tft.setRotation(3);
  Serial.println(F("экран инициализирован как ST7796"));
}

void loop() {
  paint(0x0010, F("dark blue"));  Serial.println(F("dark blue"));  delay(4000);
  paint(0xF800, F("red"));        Serial.println(F("red"));        delay(4000);
  paint(0x07E0, F("green"));      Serial.println(F("green"));      delay(4000);
  paint(0x001F, F("blue"));       Serial.println(F("blue"));       delay(4000);
}
