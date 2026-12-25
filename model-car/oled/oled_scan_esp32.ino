/*
  模型車（ESP32 版）：I2C 掃描
  ---------------------------------------------------------------
  列出 SDA＝RX2、SCL＝D4 這組 I2C 線上所有裝置的位址。
  0.96 吋 OLED 通常是 0x3C（少數是 0x3D）。
  打開序列埠監控視窗（115200），每 3 秒掃一次，可以一邊插拔線一邊看。

  接線：OLED VCC → 3V3、GND → GND、SCL → D4、SDA → RX2
  不必另裝程式庫（Wire 是 ESP32 開發板套件內建的）。
*/

#include <Wire.h>

const uint8_t PIN_SDA = 16;  // RX2（GPIO16）
const uint8_t PIN_SCL = 4;   // D4（GPIO4）

void setup() {
  Serial.begin(115200);
  delay(200);
  Wire.begin(PIN_SDA, PIN_SCL);
}

void loop() {
  uint8_t found = 0;
  Serial.println("掃描 I2C 位址 0x01～0x7E ...");
  for (uint8_t a = 1; a < 0x7F; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) {
      Serial.printf("  找到裝置：0x%02X%s\n", a, (a == 0x3C || a == 0x3D) ? "（OLED）" : "");
      found++;
    }
  }
  if (found == 0) {
    Serial.println("  沒有找到任何裝置：檢查 VCC／GND 有沒有接反、SDA／SCL 有沒有對調、杜邦線有沒有鬆");
  }
  Serial.println();
  delay(3000);
}
