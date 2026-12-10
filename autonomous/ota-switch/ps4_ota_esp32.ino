/*
  模型車（ESP32 版）：PS4 藍牙手把遙控＋Wi-Fi 無線更新（OTA）
  ---------------------------------------------------------------
  操作
    左搖桿上下：油門（往上推前進、往下拉倒車，推越多越快）
    右搖桿左右：轉向（推越多彎越大）
    R1／L1    ：換速度檔（1～3 檔，燈條顏色顯示目前檔位：綠＝1、黃＝2、紅＝3）
    ✕         ：緊急停車，手把震一下；左搖桿放回中間後才會再動

  燈條
    恆亮＝可以開車；閃爍＝鎖住中（剛連線或按 ✕ 之後），左搖桿放回中間就恢復恆亮。

  無線更新（OTA）：不必接 USB 就能換程式（例如換成 Wi-Fi 網頁遙控版、PS3／PS4 版）
    車子開機後同時開 Wi-Fi 基地台 AP_SSID（藍牙手把照常使用）。
    方法一：手機或電腦連上 AP_SSID，瀏覽器開 http://192.168.4.1 → 按「更新程式」
            （帳號 OTA_USER、密碼 OTA_PASS）→ 選 .bin → Update，寫完自動重新開機。
    方法二：電腦連上 AP_SSID，Arduino IDE 連接埠選網路連接埠 HOSTNAME → 上傳（密碼 OTA_PASS）。
    更新時馬達停、方向盤回正，並關掉藍牙讓 Wi-Fi 獨佔天線（上傳才快又穩）；
    寫完自動重新開機。上傳失敗或 OTA_STALL_MS 沒進度 → 重新開機回到原本的程式。
    有接 OLED 時，更新中會顯示進度百分比；標題列右邊顯示車子的 Wi-Fi 名稱。

  安全設計
    1. 手把斷線，或超過 SIGNAL_TIMEOUT_MS 沒收到手把資料 → 馬達停、方向盤回正。
    2. 剛連線或按 ✕ 之後先「鎖住」，左搖桿回到中間才解鎖，避免一連上就暴衝。
    3. 前進、倒車切換時先停 REVERSE_PAUSE_MS，保護馬達與齒輪。

  硬體（和「S 形來回範例程式（ESP32 版）」、PS3 遙控版完全相同，不必改線）
    ESP32 DevKit（ESP32-WROOM-32，30 pin；燒錄時板子選 ESP32 Dev Module）
    雙向電位轉換板（4 路，LV＝3.3 V 側、HV＝5 V 側）
      ESP32 3V3 → 轉換板 3V3；5V → 轉換板 5V；GND 相連
    PWM 雙馬達驅動模組（只用 M1，L9110），J3 邏輯電源接 5V
      D25（GPIO25）→ LV1 → HV1 → PWM1  速度：0～255
      D26（GPIO26）→ LV2 → HV2 → DIR1  方向：HIGH／LOW
      D33（GPIO33）→ 轉換板第 3 路 → TB6612 AIN2（換 TB6612 才要接；這時 D25→PWMA、D26→AIN1）
      D25 另接 2.2 kΩ 到 GND（下拉）：開機／燒錄時讓 PWM1 保持 LOW，馬達不會自己轉
    MG90S 伺服馬達（轉向）
      D27（GPIO27）→ LV3 → HV3 → 訊號線（橘）；紅接 5V、棕接 GND
    ESP32 由 VIN 腳接 5V 供電，全部共地。
    OLED 顯示器（選用；0.96 吋 128×64，SSD1306，I2C）：沒接也能照常運作
      VCC → 3V3、GND → GND、SCL → D4（GPIO4）、SDA → RX2（GPIO16）
      OLED 用 3.3 V 就能工作，直接接 ESP32，不經電位轉換板。

  需要（Partition Scheme 一定要選 Minimal SPIFFS，見第 5 點）
    1. ESP32 開發板套件 3.2.1（開發板管理員搜尋 esp32）。
    2. 程式庫「PS4Controller」（Juan Pablo Marquez，程式庫管理員搜尋 PS4Controller）。
    3. 手把裡記錄的主機位址要和下方 PS4_MAC 相同：
       用 USB 線把手把接電腦，以 SixaxisPairTool 讀出或改寫這個位址。
    4. 程式庫「U8g2」（oliver，程式庫管理員搜尋 U8g2）：OLED 顯示用，沒接 OLED 也要裝。
    5. 工具 → Partition Scheme 選「Minimal SPIFFS (1.9MB APP with OTA)」：
       藍牙＋Wi-Fi 程式約 1.7 MB，預設分割區（每區 1.2 MB）放不下。
       換分割區後第一次要用 USB 燒錄，之後才能無線更新。

  第一次使用請先調整下方「可調參數」：
    1. PS4_MAC：改成你的手把記錄的位址
    2. FORWARD_DIR：左搖桿往上推車子卻往後跑 → HIGH 改成 LOW
    3. STEER_LEFT／STEER_RIGHT：轉向相反就把兩個數值對調
    4. STEER_CENTER：直走會偏就微調（例如 88、92）
    5. MIN_SPEED：搖桿輕推時馬達轉不動就調大
*/

#include <PS4Controller.h>
#include <esp_gap_bt_api.h>
#include <esp_bt.h>
#include <esp_bt_main.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <HTTPUpdateServer.h>
#include <Update.h>
#include <ArduinoOTA.h>
#include <Wire.h>
#include <U8g2lib.h>   // 程式庫「U8g2」：OLED 顯示

#if !defined(ESP_ARDUINO_VERSION_MAJOR) || ESP_ARDUINO_VERSION_MAJOR < 3
#error "請到開發板管理員把 esp32 套件換成 3.2.1 版"
#endif

// ---------- 手把 ----------
const char *PS4_MAC = "00:1a:7d:da:71:10";  // 手把裡記錄的主機位址（用 SixaxisPairTool 查）

// ---------- 無線更新（OTA） ----------
const char *FW_NAME    = "PS4 手把遙控";  // 顯示在狀態頁
const char *FW_VERSION = "1.4";            // 程式版本：每次改程式順便改，更新後在狀態頁確認
const char *AP_SSID    = "Car-01";         // 車子的 Wi-Fi 名稱（和 Wi-Fi 遙控版相同，換程式後手機不用重設）
const char *AP_PASS    = "12345678";       // Wi-Fi 密碼（至少 8 個字）
const uint8_t AP_CHANNEL = 6;              // Wi-Fi 頻道 1～13
const char *HOSTNAME   = "car01";          // Arduino IDE 網路連接埠名稱（每台車不同）
const char *OTA_USER   = "admin";          // 瀏覽器更新的帳號
const char *OTA_PASS   = "car12345";       // 更新密碼（瀏覽器與 Arduino IDE 共用，請改成自己的）
const unsigned long OTA_STALL_MS = 15000;  // 更新中這麼久沒進度就當作中斷（重新開機回原程式）

// ---------- 腳位 ----------
const uint8_t PIN_PWM1  = 25;  // D25，經轉換板 LV1→HV1；另接 2.2 kΩ 下拉
const uint8_t PIN_DIR1  = 26;  // D26，經轉換板 LV2→HV2
const uint8_t PIN_AIN2  = 33;  // D33，經轉換板第 3 路到 TB6612 AIN2（舊驅動模組不用接）
const uint8_t PIN_SERVO = 27;  // D27，經轉換板 LV3→HV3

// ---------- LEDC 硬體 PWM ----------
const uint8_t  CH_MOTOR    = 0;     // 馬達用 LEDC 通道
const uint32_t MOTOR_FREQ  = 1000;  // 馬達 PWM 頻率 1 kHz
const uint8_t  MOTOR_BITS  = 8;     // 8 位元：0～255
const uint8_t  CH_SERVO    = 2;     // 伺服用 LEDC 通道（頻率不同，另用一個計時器）
const uint32_t SERVO_FREQ  = 50;    // 伺服 50 Hz（週期 20 ms）
const uint8_t  SERVO_BITS  = 16;    // 16 位元：0～65535

// ---------- 可調參數 ----------
const uint8_t FORWARD_DIR = HIGH;  // 前進時 DIR1 的電位

const uint8_t STEER_CENTER = 90;   // 伺服角度：直走
const uint8_t STEER_LEFT   = 60;   // 伺服角度：右搖桿推到最左
const uint8_t STEER_RIGHT  = 120;  // 伺服角度：右搖桿推到最右

const uint16_t SERVO_MIN_US = 500;   // MG90S 0° 的脈寬（µs）
const uint16_t SERVO_MAX_US = 2400;  // MG90S 180° 的脈寬（µs）

const int     DEADZONE  = 12;              // 搖桿中間的死區（-127～127 中的 ±12 當作沒推）
const uint8_t MIN_SPEED = 70;              // 搖桿剛推出死區時的速度（太小馬達轉不動）
const uint8_t GEAR_MAX[] = { 120, 180, 255 };  // 1～3 檔的最高速度（0～255）
const uint8_t GEAR_COUNT = sizeof(GEAR_MAX) / sizeof(GEAR_MAX[0]);
const uint8_t START_GEAR = 0;              // 開機時的檔位（0＝1 檔）

// 各檔燈條顏色（紅, 綠, 藍；0～255）
const uint8_t GEAR_COLOR[][3] = {
  {   0, 160,   0 },  // 1 檔：綠
  { 160, 110,   0 },  // 2 檔：黃
  { 200,   0,   0 },  // 3 檔：紅
};

const uint8_t RUMBLE_LEVEL = 150;  // 震動強度 0～255
const unsigned long RUMBLE_MS = 200;  // 震動時間（ms）
const uint8_t FLASH_MS10 = 25;     // 鎖住時燈條閃爍：亮 250 ms、暗 250 ms（單位 10 ms）

const unsigned long SIGNAL_TIMEOUT_MS = 500;  // 超過這麼久沒收到手把資料就停車
const unsigned long REVERSE_PAUSE_MS  = 100;  // 前進、倒車切換時先停的時間
const unsigned long LOOP_MS           = 10;   // 每 10 ms 更新一次馬達與伺服

// ---------- 狀態 ----------
volatile unsigned long lastReportMs = 0;  // 最後一次收到手把資料的時間
volatile bool reqGearUp   = false;        // 按了 R1
volatile bool reqGearDown = false;        // 按了 L1
volatile bool reqStop     = false;        // 按了 ✕
volatile bool reqConnect  = false;        // 剛連線，要設定燈條

uint8_t gear     = START_GEAR;
bool    locked   = true;   // true＝鎖住：左搖桿回中間才解鎖
bool    failSafe = true;   // true＝目前因斷線／逾時而停車
int8_t  curDir   = 0;      // 目前方向：1 前進、-1 倒車、0 停止
int     curAngle = -1;     // 目前伺服角度（-1＝還沒送過）
bool    rumbling = false;  // 手把正在震動
unsigned long rumbleEndMs = 0;

// ---------- OLED 顯示（選用：沒接 OLED 也照常運作） ----------
// 0.96 吋 128×64 OLED（SSD1306，I2C）：VCC→3V3、GND→GND、SCL→D4、SDA→RX2
// OLED 用 3.3 V 就能工作，直接接 ESP32，不經電位轉換板。
const uint8_t PIN_SDA = 16;              // RX2 → OLED SDA
const uint8_t PIN_SCL = 4;               // D4 → OLED SCL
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

// 每 OLED_MS 更新一次畫面（loop() 一開始就呼叫，停車時也會更新）
void oledTick() {
  if (!oledOk || millis() - oledLastMs < OLED_MS) return;
  oledLastMs = millis();
  bool pad = PS4.isConnected();
  const char *status = !pad     ? "Press PS on pad"
                     : failSafe ? "NO SIGNAL: stop"
                     : locked   ? "LOCK: L-stick center"
                     :            "READY  X = STOP";
  oledDrive("PS4 CAR", AP_SSID, "GEAR", gear + 1, GEAR_COUNT,
            curDir, ledcRead(PIN_PWM1), curAngle, status);
}

WebServer server(80);           // 狀態頁＋/update
HTTPUpdateServer httpUpdater;
bool updating = false;          // true＝正在無線更新，不動馬達
unsigned long otaLastMs = 0;    // 最後一次收到更新資料的時間
size_t otaShownKB = 0;          // 序列埠已印到的進度（KB）

// ---------- 伺服 ----------
// 角度 → 脈寬（µs）→ 50 Hz、16 位元的責任週期；角度沒變就不重送
void servoWrite(int angle) {
  if (angle == curAngle) return;
  curAngle = angle;
  uint32_t us = map(angle, 0, 180, SERVO_MIN_US, SERVO_MAX_US);
  uint32_t duty = us * ((1UL << SERVO_BITS) - 1) / 20000UL;
  ledcWrite(PIN_SERVO, duty);
}

// ---------- 馬達 ----------
void motorStop() {
  ledcWrite(PIN_PWM1, 0);  // PWM=0 → L9110 兩輸入都為 0，馬達滑行停止
  digitalWrite(PIN_DIR1, LOW);  // TB6612：AIN1＝AIN2＝LOW 才是斷電滑行（一高一低會變短路煞車）
  digitalWrite(PIN_AIN2, LOW);
  curDir = 0;
}

// dir：1 前進、-1 倒車；speed：0～255
void motorRun(int8_t dir, uint8_t speed) {
  if (curDir != 0 && dir != curDir) {  // 換方向：先停一下
    motorStop();
    delay(REVERSE_PAUSE_MS);
  }
  uint8_t in1 = dir > 0 ? FORWARD_DIR : !FORWARD_DIR;
  digitalWrite(PIN_DIR1, in1);
  digitalWrite(PIN_AIN2, !in1);  // TB6612：AIN2 永遠和 AIN1 相反
  ledcWrite(PIN_PWM1, speed);
  curDir = dir;
}

// 停車＋方向盤回正
void stopAll() {
  motorStop();
  servoWrite(STEER_CENTER);
}

// ---------- 手把回呼（在藍牙工作中執行，只記錄、不動馬達） ----------
void onPs4Report() {
  lastReportMs = millis();
  if (PS4.event.button_down.r1)    reqGearUp   = true;
  if (PS4.event.button_down.l1)    reqGearDown = true;
  if (PS4.event.button_down.cross) reqStop     = true;
}

void onPs4Connect() {
  lastReportMs = millis();
  reqConnect = true;
  Serial.println("手把已連線");
}

void onPs4Disconnect() {
  Serial.println("手把已斷線");
}

// ---------- 手把輸出（燈條＋閃爍＋震動一起送；只在狀態改變時送，送太頻繁會塞爆） ----------
void sendOutput() {
  const uint8_t *c = GEAR_COLOR[gear];
  PS4.setLed(c[0], c[1], c[2]);
  if (locked) PS4.setFlashRate(FLASH_MS10, FLASH_MS10);
  else        PS4.setFlashRate(0, 0);          // 0, 0＝恆亮
  PS4.setRumble(0, rumbling ? RUMBLE_LEVEL : 0);  // 參數：小馬達, 大馬達
  PS4.sendToController();
}

// 手把震一下（RUMBLE_MS 後在 loop() 裡關掉）
void buzz() {
  rumbling = true;
  rumbleEndMs = millis() + RUMBLE_MS;
}

void showGear() {
  Serial.printf("速度 %u 檔（最高 %u）\n", gear + 1, GEAR_MAX[gear]);
}

// ESP32 記住的舊藍牙配對有時會讓手把連不上，開機先清掉
void clearPairedDevices() {
  int n = esp_bt_gap_get_bond_device_num();
  if (n <= 0) return;
  esp_bd_addr_t list[20];
  if (n > 20) n = 20;
  if (esp_bt_gap_get_bond_device_list(&n, list) == ESP_OK) {
    for (int i = 0; i < n; i++) esp_bt_gap_remove_bond_device(list[i]);
  }
}

// ---------- 無線更新 ----------
// 無線更新進度畫面（更新時馬達已經停住）
void oledProgress(int pct) {
  if (!oledOk) return;
  char s[8];
  oled.clearBuffer();
  oledTitle("OTA UPDATE", FW_VERSION);
  oled.setFont(u8g2_font_logisoso20_tn);
  snprintf(s, sizeof(s), "%d", pct);
  int w = oled.getStrWidth(s);
  oled.drawStr(64 - w / 2 - 4, 40, s);
  oled.setFont(u8g2_font_6x10_tf);
  oled.drawStr(64 + w / 2 - 2, 40, "%");
  oled.drawFrame(0, 45, 128, 8);
  oled.drawBox(2, 47, 124L * constrain(pct, 0, 100) / 100, 4);
  oled.drawStr(0, 63, "Do not power off");
  oledSend();
}

// 更新開始：停車、鎖住、關掉藍牙（第一次收到更新進度時執行）
// 藍牙和 Wi-Fi 共用一組天線，藍牙開著時 Wi-Fi 上傳會慢好幾倍、甚至斷線；
// 關掉後要重新開機才會恢復，所以更新失敗或中斷也一律重新開機（回到原本的程式）
void otaBegin() {
  updating = true;
  otaShownKB = 0;
  locked = true;
  rumbling = false;
  stopAll();
  oledProgress(0);
  Serial.println("開始無線更新：停車、關閉藍牙");
  esp_bluedroid_disable();
  esp_bluedroid_deinit();
  esp_bt_controller_disable();
}

// Update 每寫入一段就呼叫一次（瀏覽器 /update 和 Arduino IDE 網路上傳都會）
void otaProgress(size_t done, size_t total) {
  if (!updating) otaBegin();
  otaLastMs = millis();
  static int shownPct = -1;                  // OLED 每 2% 更新一次（畫一次約 25 ms）
  int pct = total ? done * 100 / total : 0;
  if (pct >= shownPct + 2 || (pct == 100 && shownPct != 100)) {
    shownPct = pct;
    oledProgress(pct);
  }
  if (done / 1024 >= otaShownKB + 100) {     // 每 100 KB 印一次
    otaShownKB = done / 1024;
    Serial.printf("更新中：已寫入 %u KB\n", (unsigned)otaShownKB);
  }
}

// 狀態頁 http://192.168.4.1
void handleRoot() {
  String h = F("<!DOCTYPE html><html lang=\"zh-Hant\"><head><meta charset=\"utf-8\">"
               "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\"><title>");
  h += AP_SSID;
  h += F("</title><style>body{font-family:system-ui,sans-serif;background:#0b1220;color:#e2e8f0;margin:0;padding:24px;line-height:1.6}"
         "h1{font-size:1.3rem;margin:0 0 4px}.c{max-width:460px;margin:auto;background:#131f2e;border:1px solid #334155;border-radius:14px;padding:20px}"
         "p{margin:8px 0}b{color:#7dd3fc}a.b{display:block;text-align:center;margin-top:16px;padding:12px;border-radius:10px;background:#2563eb;color:#fff;text-decoration:none;font-weight:700}"
         "small{color:#94a3b8}</style></head><body><div class=\"c\"><h1>");
  h += AP_SSID;
  h += F("</h1><p>目前程式：<b>");
  h += FW_NAME;
  h += F("</b>　版本 <b>");
  h += FW_VERSION;
  h += F("</b></p><p>手把：<b>");
  h += PS4.isConnected() ? F("已連線") : F("未連線（按手把中間的 PS 鍵）");
  h += F("</b></p><a class=\"b\" href=\"/update\">更新程式（換成別的 .bin）</a>"
         "<p><small>帳號 admin；選 .bin 後按 Firmware 的 Update，寫完會自動重新開機。更新時車子會停住。</small></p></div></body></html>");
  server.send(200, "text/html; charset=utf-8", h);
}

// ---------- 搖桿換算 ----------
// 右搖桿 X（-127～127）→ 伺服角度
int stickToAngle(int x) {
  if (x > DEADZONE)  return map(x, DEADZONE, 127, STEER_CENTER, STEER_RIGHT);
  if (x < -DEADZONE) return map(x, -DEADZONE, -127, STEER_CENTER, STEER_LEFT);
  return STEER_CENTER;
}

// 推桿量（DEADZONE～127）→ 速度（MIN_SPEED～目前檔位最高速）
uint8_t throttleToSpeed(int t) {
  long s = map(t, DEADZONE, 127, MIN_SPEED, GEAR_MAX[gear]);
  return (uint8_t)constrain(s, 0, 255);
}

void setup() {
  pinMode(PIN_PWM1, OUTPUT);    // 最先把 PWM1 設成 LOW，馬達確定停住
  digitalWrite(PIN_PWM1, LOW);
  pinMode(PIN_DIR1, OUTPUT);
  pinMode(PIN_AIN2, OUTPUT);
  digitalWrite(PIN_AIN2, LOW);

  ledcAttachChannel(PIN_PWM1, MOTOR_FREQ, MOTOR_BITS, CH_MOTOR);
  ledcAttachChannel(PIN_SERVO, SERVO_FREQ, SERVO_BITS, CH_SERVO);
  stopAll();

  Serial.begin(115200);
  oledBegin();                  // 有接 OLED 就啟用
  PS4.attach(onPs4Report);
  PS4.attachOnConnect(onPs4Connect);
  PS4.attachOnDisconnect(onPs4Disconnect);
  // 自己把 PS4_MAC 轉成 6 個位元組再交給函式庫
  // （函式庫的 PS4.begin(PS4_MAC) 解析位址時會寫出陣列範圍，所以不用它）
  uint8_t mac[6];
  if (sscanf(PS4_MAC, "%hhx:%hhx:%hhx:%hhx:%hhx:%hhx",
             &mac[0], &mac[1], &mac[2], &mac[3], &mac[4], &mac[5]) == 6) {
    ps4SetBluetoothMacAddress(mac);
  } else {
    Serial.println("PS4_MAC 格式錯誤，請改成像 00:1a:7d:da:71:10 的寫法");
  }
  PS4.begin();
  clearPairedDevices();
  Serial.printf("ESP32 藍牙位址：%s\n", PS4.getAddress().c_str());
  Serial.println("等待手把連線：按手把中間的 PS 鍵");

  // Wi-Fi 基地台＋無線更新（和藍牙同時運作）
  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS, AP_CHANNEL);
  ArduinoOTA.setHostname(HOSTNAME);
  ArduinoOTA.setPassword(OTA_PASS);
  ArduinoOTA.onEnd([]() { Serial.println("更新完成，重新開機"); });
  ArduinoOTA.onError([](ota_error_t e) {
    Serial.printf("無線更新失敗（錯誤 %u）\n", (unsigned)e);
    if (updating) {         // 藍牙已關掉 → 重新開機回到原本的程式
      delay(200);
      ESP.restart();
    }
  });
  ArduinoOTA.begin();
  MDNS.addService("http", "tcp", 80);
  server.on("/", handleRoot);
  httpUpdater.setup(&server, "/update", OTA_USER, OTA_PASS);
  Update.onProgress(otaProgress);
  server.begin();
  Serial.printf("Wi-Fi：%s（密碼 %s），瀏覽器開 http://192.168.4.1\n", AP_SSID, AP_PASS);
  Serial.printf("程式：%s %s；無線更新：/update（帳號 %s）；Arduino IDE 網路連接埠：%s\n",
                FW_NAME, FW_VERSION, OTA_USER, HOSTNAME);
}

void loop() {
  server.handleClient();  // 狀態頁與 /update（上傳時會在這裡把整個檔案收完）
  ArduinoOTA.handle();    // Arduino IDE 網路上傳
  if (updating) {         // 更新中：不動馬達；太久沒進度（或上傳失敗）就重新開機
    if (millis() - otaLastMs > OTA_STALL_MS) {
      Serial.println("更新中斷，重新開機回到原本的程式");
      delay(200);
      ESP.restart();
    }
    return;
  }

  oledTick();                   // 更新 OLED 畫面

  unsigned long last = lastReportMs;  // 先讀最後收到的時間，再讀現在時間
  unsigned long now  = millis();

  // 1. 斷線或太久沒收到資料 → 停車、回正、鎖住
  if (!PS4.isConnected() || now - last > SIGNAL_TIMEOUT_MS) {
    if (!failSafe) Serial.println("沒有手把訊號：停車");
    failSafe = true;
    locked = true;
    rumbling = false;
    stopAll();
    delay(LOOP_MS);
    return;
  }
  failSafe = false;

  // 2. 處理按鍵（有變化才送燈條／震動給手把）
  bool changed = false;
  if (reqConnect)  { reqConnect = false; showGear(); buzz(); changed = true; }
  if (reqGearUp)   { reqGearUp = false;   if (gear < GEAR_COUNT - 1) gear++; showGear(); changed = true; }
  if (reqGearDown) { reqGearDown = false; if (gear > 0) gear--;              showGear(); changed = true; }
  if (reqStop) {
    reqStop = false;
    locked = true;
    stopAll();
    buzz();
    changed = true;
    Serial.println("緊急停車：左搖桿放回中間後才會再動");
  }
  if (rumbling && (long)(now - rumbleEndMs) >= 0) { rumbling = false; changed = true; }  // 震動時間到

  // 3. 讀搖桿（LStickY 往上推是正值）
  int throttle = PS4.LStickY();  // -127～127，正＝前進
  int steerX   = PS4.RStickX();  // -127～127，正＝往右

  // 4. 轉向：隨時都可以轉
  servoWrite(stickToAngle(steerX));

  // 5. 油門：鎖住時要先回中間
  if (locked) {
    if (abs(throttle) <= DEADZONE) {
      locked = false;
      changed = true;  // 燈條改回恆亮
      Serial.println("已解鎖，可以開車");
    }
    motorStop();
  } else if (throttle > DEADZONE) {
    motorRun(1, throttleToSpeed(throttle));    // 前進
  } else if (throttle < -DEADZONE) {
    motorRun(-1, throttleToSpeed(-throttle));  // 倒車
  } else {
    motorStop();
  }

  if (changed) sendOutput();
  delay(LOOP_MS);
}
