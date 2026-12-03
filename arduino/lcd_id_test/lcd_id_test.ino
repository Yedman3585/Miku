// =====================================================================
//  Подбор контроллера экрана для 16-битного Mega-шилда (чтение ID не работает).
//  Скетч по очереди инициализирует экран под разные контроллеры (по 5 секунд на каждый)
//  и рисует цветные полосы с подписью "ID 9481". Смотри на экран: нужный вариант —
//  тот, где картинка целая, полосы идут красная-зелёная-синяя-..., текст читается.
//  Запомни/сфотографируй ID и впиши его в config.h как LCD_ID_FORCE.
//  Требуется: библиотека MCUFRIEND_kbv с включённым USE_MEGA_16BIT_SHIELD (см. README).
// =====================================================================
#include <MCUFRIEND_kbv.h>

MCUFRIEND_kbv tft;

static const uint16_t IDS[] = {0x9481, 0x9486, 0x9488, 0x1581, 0x7796, 0x5310, 0x6814, 0x9090, 0x8357, 0x9327};
static const uint8_t NIDS = sizeof(IDS) / sizeof(IDS[0]);

void showId(uint16_t id) {
  tft.reset();
  tft.begin(id);
  tft.setRotation(1);
  int16_t w = tft.width(), h = tft.height();
  tft.fillScreen(0x0000);
  // 8 цветных полос: красная, зелёная, синяя, белая, жёлтая, голубая, пурпурная, серая
  static const uint16_t col[8] = {0xF800, 0x07E0, 0x001F, 0xFFFF, 0xFFE0, 0x07FF, 0xF81F, 0x8410};
  for (uint8_t i = 0; i < 8; i++) tft.fillRect(i * (w / 8), h / 2, w / 8, h / 2, col[i]);
  tft.drawRect(0, 0, w, h, 0xFFFF);                 // рамка по краю экрана
  tft.drawRect(1, 1, w - 2, h - 2, 0xF800);
  tft.setTextColor(0xFFFF);
  tft.setTextSize(6);  tft.setCursor(20, 30);  tft.print(F("ID "));  tft.print(id, HEX);
  tft.setTextSize(2);  tft.setCursor(20, 110); tft.print(w); tft.print('x'); tft.print(h);
  tft.setCursor(20, 140); tft.print(F("TL                    TR"));
  Serial.print(F("pokazan ID 0x")); Serial.println(id, HEX);
}

void setup() { Serial.begin(115200); }

void loop() {
  for (uint8_t i = 0; i < NIDS; i++) {
    showId(IDS[i]);
    delay(5000);
  }
}
