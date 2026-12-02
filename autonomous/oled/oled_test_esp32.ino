/*
  模型車（ESP32 版）：OLED 顯示測試
  ---------------------------------------------------------------
  不動馬達、不動伺服，只在 OLED 上播放「行車畫面」的示範動畫：
  檔位 1→2→3、速度條前進／倒車、方向盤左右擺，最下面一行輪流顯示狀態。
  看得到動畫，就表示接線、程式庫都沒問題，可以換成有 OLED 的遙控程式。

  接線（0.96 吋 128×64 OLED，SSD1306，I2C；看清楚模組上印的腳位順序）
    OLED VCC → ESP32 3V3（不要接 5V）
    OLED GND → ESP32 GND
    OLED SCL → D22（GPIO22）
    OLED SDA → D21（GPIO21）
    OLED 直接接 ESP32，不經電位轉換板。

  需要
    1. ESP32 開發板套件 3.x（本程式用 3.2.1 測試）。
    2. 程式庫「U8g2」（oliver，程式庫管理員搜尋 U8g2）。
       已經照「應用電子」課程裝了 U8g2_TW（中文版）也可以，不必再裝。

  序列埠監控視窗（115200）會顯示找到的 OLED 位址；顯示「沒有找到 OLED」
  請先跑 I2C 掃描程式（oled_scan_esp32.ino）檢查接線。
*/

#include <Wire.h>
#include <U8g2lib.h>

// 示範畫面用到的方向盤角度（和遙控程式的可調參數相同）
const uint8_t STEER_CENTER = 90;
const uint8_t STEER_LEFT   = 60;
const uint8_t STEER_RIGHT  = 120;
const uint8_t GEAR_MAX[]   = { 120, 180, 255 };
const uint8_t GEAR_COUNT   = sizeof(GEAR_MAX) / sizeof(GEAR_MAX[0]);

// ---------- OLED 顯示（選用：沒接 OLED 也照常運作） ----------
// 0.96 吋 128×64 OLED（SSD1306，I2C）：VCC→3V3、GND→GND、SCL→D22、SDA→D21
// OLED 用 3.3 V 就能工作，直接接 ESP32，不經電位轉換板。
const uint8_t PIN_SDA = 21;              // D21 → OLED SDA
const uint8_t PIN_SCL = 22;              // D22 → OLED SCL
const unsigned long OLED_MS = 200;       // 畫面最快每 200 ms 更新一次
// 1.3 吋 OLED（SH1106）畫面左右偏 2 點時，改用 U8G2_SH1106_128X64_NONAME_F_HW_I2C
U8G2_SSD1306_128X64_NONAME_F_HW_I2C oled(U8G2_R0, U8X8_PIN_NONE);
bool oledOk = false;                     // 開機時有找到 OLED 才畫
unsigned long oledLastMs = 0;

// 找 OLED（I2C 位址 0x3C 或 0x3D），找到才啟用
void oledBegin() {
  Wire.begin(PIN_SDA, PIN_SCL);
  const uint8_t addrs[] = { 0x3C, 0x3D };
  for (uint8_t a : addrs) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) {
      oled.setI2CAddress(a * 2);         // U8g2 要的是左移一位的 8 位元位址
      oled.setBusClock(400000);          // I2C 400 kHz：送一張畫面約 25 ms
      oled.begin();
      oledOk = true;
      Serial.printf("OLED 位址 0x%02X\n", a);
      return;
    }
  }
  Serial.println("沒有找到 OLED（沒接也能照常使用）");
}

// 畫面跟上一張一樣就不送，減少 I2C 佔用的時間
void oledSend() {
  static uint8_t last[1024];             // 128×64 點 ÷ 8 ＝ 1024 位元組
  uint8_t *buf = oled.getBufferPtr();
  if (memcmp(last, buf, sizeof(last)) == 0) return;
  memcpy(last, buf, sizeof(last));
  oled.sendBuffer();
}

// 標題列（反白）：左邊名稱、右邊小標
void oledTitle(const char *title, const char *tag) {
  oled.setFont(u8g2_font_6x10_tf);
  oled.drawBox(0, 0, 128, 11);
  oled.setDrawColor(0);
  oled.drawStr(2, 9, title);
  oled.drawStr(126 - oled.getStrWidth(tag), 9, tag);
  oled.setDrawColor(1);
}

// 伺服角度 → 方向盤指示線上的 x 座標（左 42 ～ 右 125）
int oledSteerX(int angle) {
  if (STEER_LEFT == STEER_RIGHT) return 84;
  return constrain(map(angle, STEER_LEFT, STEER_RIGHT, 42, 125), 42, 125);
}

// 行車畫面
//   label、num、of：左邊的大數字，例如 GEAR 2/3、STEP 3/5
//   dir、speed：方向（1 前進、-1 倒車、0 停止）與馬達 PWM 0～255
//   angle：伺服角度（-1＝不畫）；status：最下面一行（最多 21 個字）
void oledDrive(const char *title, const char *tag, const char *label, int num, int of,
               int8_t dir, uint8_t speed, int angle, const char *status) {
  if (!oledOk) return;
  char s[24];
  oled.clearBuffer();
  oledTitle(title, tag);
  oled.drawStr(0, 23, label);
  oled.setFont(u8g2_font_logisoso20_tn);  // 大數字
  snprintf(s, sizeof(s), "%d", num);
  oled.drawStr(0, 48, s);
  int w = oled.getStrWidth(s);
  oled.setFont(u8g2_font_6x10_tf);
  snprintf(s, sizeof(s), "/%d", of);
  oled.drawStr(w + 2, 48, s);

  if (dir == 0 || speed == 0) { speed = 0; strcpy(s, "STOP"); }
  else snprintf(s, sizeof(s), "%s %u", dir > 0 ? "FWD" : "REV", speed);
  oled.drawStr(40, 23, s);
  oled.drawFrame(40, 27, 88, 8);                     // 速度條
  oled.drawBox(42, 29, 84UL * speed / 255, 4);

  oled.drawHLine(40, 44, 88);                        // 方向盤：左 L ─ 中 ─ 右 R
  oled.drawVLine(oledSteerX(STEER_CENTER), 42, 5);
  oled.drawStr(40, 55, "L");
  oled.drawStr(122, 55, "R");
  if (angle >= 0) {
    int x = oledSteerX(angle);
    oled.drawTriangle(x - 3, 37, x + 3, 37, x, 43);
    snprintf(s, sizeof(s), "%d", angle);
    oled.drawStr(84 - oled.getStrWidth(s) / 2, 55, s);
  }
  oled.drawStr(0, 63, status);
  oledSend();
}

void setup() {
  Serial.begin(115200);
  delay(200);
  oledBegin();
  if (oledOk) {                          // 開機畫面：顯示 OK 兩秒
    oled.clearBuffer();
    oledTitle("OLED TEST", "128x64");
    oled.setFont(u8g2_font_logisoso20_tr);  // 有英文字母的大字型
    oled.drawStr(48, 44, "OK");
    oled.setFont(u8g2_font_6x10_tf);
    oled.drawStr(0, 63, "SDA=D21  SCL=D22");
    oledSend();
    delay(2000);
  }
}

void loop() {
  static unsigned long t0 = millis();
  unsigned long t = millis() - t0;
  uint8_t gear = (t / 4000) % GEAR_COUNT;              // 每 4 秒換一檔
  float phase = (t % 4000) / 4000.0f * 2 * PI;
  int8_t dir = sinf(phase) >= 0 ? 1 : -1;              // 前半前進、後半倒車
  uint8_t speed = (uint8_t)(fabsf(sinf(phase)) * GEAR_MAX[gear]);
  int angle = STEER_CENTER + (int)((STEER_RIGHT - STEER_LEFT) / 2 * sinf(phase * 2));
  const char *msgs[] = { "READY", "LOCK: L-stick center", "Press PS on pad", "OPEN 192.168.4.1" };
  const char *status = msgs[(t / 2000) % 4];

  if (millis() - oledLastMs >= OLED_MS) {
    oledLastMs = millis();
    oledDrive("OLED TEST", "DEMO", "GEAR", gear + 1, GEAR_COUNT, dir, speed, angle, status);
  }
  delay(10);
}
