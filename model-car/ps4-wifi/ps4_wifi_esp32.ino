/*
  模型車（ESP32 版）：PS4 手把＋Wi-Fi 網頁 雙遙控（手把優先）＋無線更新（OTA）
  ---------------------------------------------------------------
  同一個程式同時開「藍牙（PS4 手把）」和「Wi-Fi 基地台（手機網頁）」，兩種都能開車：
    手把連線中     → 由手把開車；手機網頁只看狀態，可以換檔、急停
    手把按 OPTIONS → 把控制權交給手機（再按一次取回）；交出時燈條變暗白色
    手把關機或斷線 → 自動換成手機網頁開車（先鎖住，油門放回中間才解鎖）
    兩邊都沒有     → 停車
  換手時一律先停車、鎖住，避免交接瞬間暴衝。兩邊的「急停」隨時都有效。

  PS4 手把操作
    左搖桿上下：油門（往上推前進、往下拉倒車，推越多越快）
    右搖桿左右：轉向（推越多彎越大）
    R1／L1    ：換速度檔（燈條顏色：綠＝1、黃＝2、紅＝3）
    ✕         ：緊急停車，手把震一下；左搖桿放回中間後才會再動（交給手機時也有效）
    OPTIONS   ：交出／取回控制權（手把不必關機就能換手機開）
    燈條恆亮＝可以開車；閃爍＝鎖住中（剛連線、換手或急停之後）

  手機網頁操作
    手機連 Wi-Fi「AP_SSID」（密碼 AP_PASS），瀏覽器開 http://192.168.4.1
    左邊直條＝油門、右邊橫條＝轉向、1～3＝換檔、急停；頁首顯示目前由誰控制
    同一時間只讓一支手機連上；手把在開車時，網頁的油門與轉向不會動到車子

  無線更新（OTA）：不必接 USB 就能換程式
    方法一：手機或電腦連上 AP_SSID，瀏覽器開 http://192.168.4.1/update
            （帳號 OTA_USER、密碼 OTA_PASS）→ 選 .bin → Update，寫完自動重新開機。
    （這支程式為了省記憶體關掉 mDNS，Arduino IDE 的「網路連接埠」不會出現，請用上面的網頁更新）
    更新時馬達停、方向盤回正，並關掉藍牙讓 Wi-Fi 獨佔天線（上傳才快又穩）；
    上傳失敗或 OTA_STALL_MS 沒進度 → 重新開機回到原本的程式。

  安全設計
    1. 控制中的那一方斷線，或太久沒收到資料（手把 SIGNAL_TIMEOUT_MS、手機 WEB_TIMEOUT_MS）
       → 馬達停、方向盤回正、鎖住。手機訊號只延遲一下（不到 WEB_LOCK_MS）時只停車不鎖住，
       訊號回來就照手機目前的油門繼續開（藍牙＋Wi-Fi 搶同一組天線，手機訊號偶爾會晚到）。
    2. 剛連線、換手、急停之後先「鎖住」，油門回到中間才解鎖。
    3. 前進、倒車切換時先停 REVERSE_PAUSE_MS，保護馬達與齒輪。
    4. 手機超過 RELEASE_MS 沒送資料（關螢幕、切 App）就讓出連線，換別支手機也能接手。

  硬體（和 PS4 遙控版、Wi-Fi 遙控版完全相同，不必改線）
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

  需要（Partition Scheme 一定要選 Minimal SPIFFS，見第 6 點）
    1. ESP32 開發板套件 3.2.1（開發板管理員搜尋 esp32）。
    2. 程式庫「PS4Controller」（Juan Pablo Marquez，程式庫管理員搜尋 PS4Controller）。
    3. 程式庫「WebSockets」（Markus Sattler，程式庫管理員搜尋 WebSockets）。
    4. 程式庫「U8g2」（oliver，程式庫管理員搜尋 U8g2）：OLED 顯示用，沒接 OLED 也要裝。
    5. 手把裡記錄的主機位址要和下方 PS4_MAC 相同（用 SixaxisPairTool 讀出或改寫）。
    6. 工具 → Partition Scheme 選「Minimal SPIFFS (1.9MB APP with OTA)」：
       藍牙＋Wi-Fi 程式約 1.8 MB，預設分割區（每區 1.2 MB）放不下。
       車上已經是 PS3／PS4／Wi-Fi 的 OTA 版（Minimal SPIFFS）就能直接無線更新成本程式。
    注意：藍牙和 Wi-Fi 同時開時，ESP32 規定 Wi-Fi 要保持省電模式，
          所以本程式不能像 Wi-Fi 版那樣呼叫 WiFi.setSleep(false)（會當機重開）。
*/

#include <PS4Controller.h>
#include <esp_gap_bt_api.h>
#include <esp_bt.h>
#include <esp_bt_main.h>
#include <WiFi.h>
#include <WebServer.h>
#include <WebSocketsServer.h>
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

// ---------- Wi-Fi 與無線更新（OTA） ----------
const char *FW_NAME    = "PS4 手把＋Wi-Fi 雙遙控";  // 顯示在序列埠
const char *FW_VERSION = "1.3";            // 程式版本：每次改程式順便改，網頁右上角會顯示
const char *AP_SSID    = "Car-01";         // 車子的 Wi-Fi 名稱（和其他版本相同，換程式後手機不用重設）
const char *AP_PASS    = "12345678";       // Wi-Fi 密碼（至少 8 個字）
const uint8_t AP_CHANNEL = 6;              // Wi-Fi 頻道 1～13
const char *HOSTNAME   = "car01";          // 無線更新用的裝置名稱（每台車不同）
const char *CAR_NAME   = "Car-01";         // 網頁上顯示的車名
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
const uint8_t FORWARD_DIR = HIGH;  // 前進時 DIR1 的電位（車子往後跑就改成 LOW）

const uint8_t STEER_CENTER = 90;   // 伺服角度：直走
const uint8_t STEER_LEFT   = 60;   // 伺服角度：轉向推到最左
const uint8_t STEER_RIGHT  = 120;  // 伺服角度：轉向推到最右

const uint16_t SERVO_MIN_US = 500;   // MG90S 0° 的脈寬（µs）
const uint16_t SERVO_MAX_US = 2400;  // MG90S 180° 的脈寬（µs）

const int     PAD_DEADZONE = 12;           // 手把搖桿死區（-127～127 中的 ±12 當作沒推）
const int     WEB_DEADZONE = 8;            // 網頁油門、轉向死區（-100～100 中的 ±8 當作沒推）
const uint8_t MIN_SPEED = 70;              // 油門剛推出死區時的速度（太小馬達轉不動）
const uint8_t GEAR_MAX[] = { 120, 180, 255 };  // 1～3 檔的最高速度（0～255）
const uint8_t GEAR_COUNT = sizeof(GEAR_MAX) / sizeof(GEAR_MAX[0]);
const uint8_t START_GEAR = 0;              // 開機時的檔位（0＝1 檔）

// 各檔燈條顏色（紅, 綠, 藍；0～255）
const uint8_t GEAR_COLOR[][3] = {
  {   0, 160,   0 },  // 1 檔：綠
  { 160, 110,   0 },  // 2 檔：黃
  { 200,   0,   0 },  // 3 檔：紅
};

const uint8_t RUMBLE_LEVEL = 150;     // 震動強度 0～255
const unsigned long RUMBLE_MS = 200;  // 震動時間（ms）
const uint8_t YIELD_LED = 20;         // 手把交出控制權時燈條：暗白色
const uint8_t FLASH_MS10 = 25;        // 鎖住時燈條閃爍：亮 250 ms、暗 250 ms（單位 10 ms）

const unsigned long SIGNAL_TIMEOUT_MS = 500;  // 控制中的一方超過這麼久沒資料就停車
const unsigned long WEB_TIMEOUT_MS    = 800;  // 手機開車時超過這麼久沒資料就停車（Wi-Fi 會被藍牙擠，給寬一點）
const unsigned long WEB_LOCK_MS       = 1500; // 手機斷訊超過這麼久才鎖住；更短的只停車，訊號回來就繼續
const unsigned long RELEASE_MS        = 5000; // 手機超過這麼久沒送資料，就讓出連線
const unsigned long REVERSE_PAUSE_MS  = 100;  // 前進、倒車切換時先停的時間
const unsigned long LOOP_MS           = 10;   // 每 10 ms 更新一次馬達與伺服

// ---------- 遙控頁（存在 ESP32 裡，手機開 http://192.168.4.1 就會載入） ----------
// 遙控網頁放在同資料夾的 page.h（gzip 壓縮過，原始網頁是網站上的 remote.html）。
// 壓縮後約 5 KB（原本 12 KB）：手機開網頁時車子要暫存的資料少一半以上，
// 藍牙＋Wi-Fi 同時開、記憶體很緊時才不會因為記憶體不足而當機。
#include "page.h"

// ---------- 伺服器 ----------
WebServer        server(80);   // 遙控頁＋/update
WebSocketsServer ws(81);       // 手機指令
HTTPUpdateServer httpUpdater;

// ---------- 狀態 ----------
enum Source : uint8_t { SRC_NONE, SRC_PAD, SRC_WEB };   // 目前由誰控制
volatile Source src = SRC_NONE;

volatile unsigned long lastReportMs = 0;  // 最後一次收到手把資料的時間
volatile bool reqGearUp   = false;        // 手把按了 R1
volatile bool reqGearDown = false;        // 手把按了 L1
volatile bool reqStop     = false;        // 手把按了 ✕
volatile bool reqConnect  = false;        // 手把剛連線
volatile bool reqYield    = false;        // 手把按了 OPTIONS（交出／取回控制權）
bool padYield = false;                    // true＝手把已把控制權交給手機（手把仍連著）

// 下面這些由「網路工作」（netTask）和 loop() 共用，所以加 volatile
volatile int  owner       = -1;   // 連線中的手機（WebSocket 編號），-1＝沒有
volatile int  cmdThrottle = 0;    // 網頁油門 -100～100，正＝前進
volatile int  cmdSteer    = 0;    // 網頁轉向 -100～100，正＝往右
volatile unsigned long lastCmdMs = 0;   // 最後一次收到手機指令的時間
volatile int  reqWebGear  = 0;    // 手機要換的檔位（1 起算），0＝沒有
volatile bool reqWebStop  = false;     // 手機按了急停
volatile bool statusDirty = false;     // 要把檔位／鎖住狀態送給手機
volatile bool sourceDirty = false;     // 要把「誰在控制」送給手機

uint8_t gear     = START_GEAR;
volatile bool locked = true;   // true＝鎖住：油門回中間才解鎖
bool    failSafe = true;   // true＝目前因斷線／逾時而停車
int8_t  curDir   = 0;      // 目前方向：1 前進、-1 倒車、0 停止
int     curAngle = -1;     // 目前伺服角度（-1＝還沒送過）
bool    rumbling = false;  // 手把正在震動
unsigned long rumbleEndMs = 0;
bool    padDirty = false;  // 燈條／閃爍／震動要重送給手把
volatile bool updating = false;  // true＝正在無線更新，不動馬達
unsigned long otaLastMs = 0;   // 最後一次收到更新資料的時間
size_t  otaShownKB = 0;        // 序列埠已印到的進度（KB）
unsigned long lastLoopMs = 0;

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
//   label、num、of：左邊的大數字，例如 GEAR 2/3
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

// 每 OLED_MS 更新一次畫面（loop() 一開始就呼叫，停車時也會更新）
// 標題列：PAD＝手把開車、WEB＝手機開車、PS4+WIFI＝都還沒連
void oledTick() {
  if (!oledOk || millis() - oledLastMs < OLED_MS) return;
  oledLastMs = millis();
  const char *title  = src == SRC_PAD ? "PAD" : src == SRC_WEB ? "WEB" : "PS4+WIFI";
  const char *status = src == SRC_NONE ? "PS key / 192.168.4.1"
                     : failSafe        ? "NO SIGNAL: stop"
                     : locked          ? (src == SRC_PAD ? "LOCK: L-stick center" : "LOCK: throttle mid")
                     :                   "READY";
  oledDrive(title, AP_SSID, "GEAR", gear + 1, GEAR_COUNT,
            curDir, ledcRead(PIN_PWM1), curAngle, status);
}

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

// ---------- 換算（手把滿格 127、網頁滿格 100，死區各自不同） ----------
// 轉向量 → 伺服角度
int steerToAngle(int x, int dz, int full) {
  if (x > dz)  return map(x, dz, full, STEER_CENTER, STEER_RIGHT);
  if (x < -dz) return map(x, -dz, -full, STEER_CENTER, STEER_LEFT);
  return STEER_CENTER;
}

// 油門量（dz～full）→ 速度（MIN_SPEED～目前檔位最高速）
uint8_t throttleToSpeed(int t, int dz, int full) {
  long s = map(t, dz, full, MIN_SPEED, GEAR_MAX[gear]);
  return (uint8_t)constrain(s, 0, 255);
}

// ---------- 告訴手機目前狀態 ----------
// S,檔位,鎖住,檔數,各檔最高速…
void sendStatus() {
  if (owner < 0) return;
  String s = "S," + String(gear + 1) + "," + (locked ? "1" : "0") + "," + String(GEAR_COUNT);
  for (uint8_t i = 0; i < GEAR_COUNT; i++) s += "," + String(GEAR_MAX[i]);
  ws.sendTXT(owner, s);
}

// M,P＝手把控制中；M,W＝手機控制中
void sendSource() {
  if (owner < 0) return;
  ws.sendTXT(owner, src == SRC_PAD ? "M,P" : "M,W");
}

// 鎖住（有變化才通知手機與手把）
void setLocked(bool v) {
  if (locked == v) return;
  locked = v;
  statusDirty = true;
  padDirty = true;
}

// ---------- 手把回呼（在藍牙工作中執行，只記錄、不動馬達） ----------
void onPs4Report() {
  lastReportMs = millis();
  if (PS4.event.button_down.r1)      reqGearUp   = true;
  if (PS4.event.button_down.l1)      reqGearDown = true;
  if (PS4.event.button_down.cross)   reqStop     = true;
  if (PS4.event.button_down.options) reqYield    = true;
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
// 函式庫每送一次要借一塊約 4 KB 的連續記憶體，借不到時會直接當機重開
// （藍牙＋Wi-Fi 同時開時記憶體很緊），所以先確認借得到才送；借不到就回傳 false，下一輪再試
const size_t PAD_SEND_NEED = 4112 + 1024;   // 函式庫要 4112 位元組，再多留 1 KB 給藍牙自己用
bool sendOutput() {
  if (heap_caps_get_largest_free_block(MALLOC_CAP_DEFAULT) < PAD_SEND_NEED) return false;
  if (padYield) {                              // 已交給手機：燈條暗白色恆亮
    PS4.setLed(YIELD_LED, YIELD_LED, YIELD_LED);
    PS4.setFlashRate(0, 0);
  } else {
    const uint8_t *c = GEAR_COLOR[gear];
    PS4.setLed(c[0], c[1], c[2]);
    if (locked) PS4.setFlashRate(FLASH_MS10, FLASH_MS10);
    else        PS4.setFlashRate(0, 0);        // 0, 0＝恆亮
  }
  PS4.setRumble(0, rumbling ? RUMBLE_LEVEL : 0);  // 參數：小馬達, 大馬達
  PS4.sendToController();
  return true;
}

// 手把震一下（RUMBLE_MS 後在 loop() 裡關掉）
void buzz() {
  rumbling = true;
  rumbleEndMs = millis() + RUMBLE_MS;
  padDirty = true;
}

void showGear() {
  Serial.printf("速度 %u 檔（最高 %u）\n", gear + 1, GEAR_MAX[gear]);
  statusDirty = true;
  padDirty = true;
}

// 急停：任何一方按都有效（手把那邊震一下提醒）
void emergencyStop(const char *who) {
  locked = true;
  cmdThrottle = 0;
  stopAll();
  statusDirty = true;
  buzz();
  Serial.printf("緊急停車（%s）：油門放回中間後才會再動\n", who);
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
// 更新開始：停車、鎖住、斷開手機、關掉藍牙（第一次收到更新進度時執行）
// 藍牙和 Wi-Fi 共用一組天線，藍牙開著時 Wi-Fi 上傳會慢好幾倍、甚至斷線；
// 關掉後要重新開機才會恢復，所以更新失敗或中斷也一律重新開機（回到原本的程式）
void otaBegin() {
  updating = true;           // loop() 看到後就只停車、不再動馬達和 OLED
  delay(50);                 // 等 loop() 跑完手上這一輪
  otaShownKB = 0;
  locked = true;
  rumbling = false;
  stopAll();
  if (owner >= 0) {
    int n = owner;
    owner = -1;
    ws.disconnect(n);
  }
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

// ---------- WebSocket 事件（在網路工作 netTask 裡執行：不直接動馬達，只交給 loop() 處理） ----------
void onWsEvent(uint8_t num, WStype_t type, uint8_t *payload, size_t length) {
  switch (type) {
    case WStype_CONNECTED:
      if (updating) {                  // 更新中不接受遙控
        ws.disconnect(num);
        break;
      }
      if (owner < 0) {                 // 沒有手機連著 → 這支手機接上
        owner = num;
        cmdThrottle = 0; cmdSteer = 0;
        lastCmdMs = millis();
        ws.sendTXT(num, String("N,") + CAR_NAME);
        ws.sendTXT(num, String("V,") + FW_VERSION);
        sendStatus();
        sendSource();
        Serial.printf("手機 #%u 連上\n", num);
      } else {                         // 已經有手機連著 → 拒絕
        ws.sendTXT(num, "B");
        ws.disconnect(num);
        Serial.printf("手機 #%u 被拒絕（#%d 已經連著）\n", num, owner);
      }
      break;

    case WStype_DISCONNECTED:
      if (num == owner) {
        owner = -1;
        cmdThrottle = 0; cmdSteer = 0;
        Serial.printf("手機 #%u 離開\n", num);
      }
      break;

    case WStype_TEXT: {
      if (num != owner || length == 0) return;
      char msg[32];
      size_t n = length < sizeof(msg) - 1 ? length : sizeof(msg) - 1;
      memcpy(msg, payload, n);
      msg[n] = '\0';
      lastCmdMs = millis();

      if (msg[0] == 'D') {             // D,油門,轉向（手把控制時只當心跳，不動車子）
        int t = 0, s = 0;
        if (sscanf(msg, "D,%d,%d", &t, &s) == 2) {
          cmdThrottle = constrain(t, -100, 100);
          cmdSteer    = constrain(s, -100, 100);
        }
      } else if (msg[0] == 'G') {      // G,檔位（1 起算）：手把控制時也可以換
        int g = atoi(msg + 2);
        if (g >= 1 && g <= GEAR_COUNT) reqWebGear = g;
      } else if (msg[0] == 'X') {      // 急停：手把控制時也有效
        reqWebStop = true;
      }
      break;
    }

    default:
      break;
  }
}

// loop()（開車）只用到約 2 KB 堆疊，預設給 8 KB 太浪費：改成 5 KB，省下的 3 KB 留給藍牙和 Wi-Fi
SET_LOOP_TASK_STACK_SIZE(5 * 1024);

// ---------- 網路工作（獨立執行，不會卡住開車） ----------
const uint32_t NET_STACK = 5120;        // 網路工作的堆疊（位元組）：記憶體很緊，夠用就好
const uint32_t PAGE_MIN_HEAP = 18000;   // 剩餘記憶體少於這個數字就先不送網頁
const uint8_t  AP_MAX_CONN = 2;         // 最多同時連 2 台（手機＋1 台備用），省記憶體
// 藍牙＋Wi-Fi 同時開時，網頁／WebSocket 送資料偶爾會卡住 10 秒以上；
// 放在 loop() 裡會讓整台車跟著卡住（馬達維持最後指令、斷線保護也不會動）。
// 所以網路全部放到這個獨立工作，loop() 只管開車，兩邊用上面的旗標溝通。
void netTask(void *) {
  for (;;) {
    server.handleClient();  // 遙控頁與 /update（上傳時會在這裡把整個檔案收完）
    ws.loop();              // 手機指令
    ArduinoOTA.handle();    // Arduino IDE 網路上傳
    unsigned long now = millis();
    if (updating) {         // 更新中：太久沒進度（或上傳失敗）就重新開機
      if (now - otaLastMs > OTA_STALL_MS) {
        Serial.println("更新中斷，重新開機回到原本的程式");
        delay(200);
        ESP.restart();
      }
    } else {
      // 手機太久沒聲音（例如關螢幕、走開）→ 讓出連線
      if (owner >= 0 && now - lastCmdMs > RELEASE_MS) {
        Serial.printf("手機 #%d 太久沒回應：讓出連線\n", owner);
        int n = owner;
        owner = -1;
        cmdThrottle = 0; cmdSteer = 0;
        ws.disconnect(n);
      }
      if (statusDirty) { statusDirty = false; sendStatus(); }
      if (sourceDirty) { sourceDirty = false; sendSource(); }
    }
    vTaskDelay(2);
  }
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

  // ----- 藍牙：PS4 手把 -----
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
  // 用「傳統藍牙」模式啟動，並釋放用不到的 BLE 記憶體：
  // 藍牙＋Wi-Fi 同時開時記憶體很緊，不釋放的話手機開網頁、手把連線都可能因記憶體不足而失敗。
  // 一定要放在設定位址（上面）之後：藍牙一啟動就固定用當時的位址，手把會找不到車子
  btStartMode(BT_MODE_CLASSIC_BT);
  PS4.begin();
  clearPairedDevices();
  Serial.printf("ESP32 藍牙位址：%s\n", PS4.getAddress().c_str());

  // ----- Wi-Fi：手機網頁＋無線更新（和藍牙同時運作；不可關 Wi-Fi 省電） -----
  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS, AP_CHANNEL, 0, AP_MAX_CONN);
  ArduinoOTA.setHostname(HOSTNAME);
  // 關掉 mDNS（讓 Arduino IDE 自動找到車子的服務）：可多出約 6 KB 記憶體，
  // 藍牙＋Wi-Fi 同時開時這 6 KB 很關鍵；代價是 IDE 看不到網路連接埠，改用 /update 網頁更新
  ArduinoOTA.setMdnsEnabled(false);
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

  // 遙控頁：直接從快閃記憶體送出壓縮過的網頁（不先複製成字串）；
  // 記憶體太少時先請手機稍後再試，避免藍牙因為借不到記憶體而當機
  server.on("/", []() {
    if (ESP.getFreeHeap() < PAGE_MIN_HEAP) {
      server.send(503, "text/plain; charset=utf-8", "車子忙碌中，請 2 秒後重新整理");
      return;
    }
    server.sendHeader("Content-Encoding", "gzip");
    server.send_P(200, "text/html; charset=utf-8", (const char *)PAGE_GZ, sizeof(PAGE_GZ));
  });
  server.onNotFound([]() {      // 其他網址一律導回遙控頁
    server.sendHeader("Location", "/");
    server.send(302, "text/plain", "");
  });
  httpUpdater.setup(&server, "/update", OTA_USER, OTA_PASS);
  Update.onProgress(otaProgress);
  server.begin();
  ws.begin();
  ws.onEvent(onWsEvent);
  xTaskCreatePinnedToCore(netTask, "net", NET_STACK, nullptr, 1, nullptr, 0);  // 網路放核心 0

  Serial.printf("程式：%s %s\n", FW_NAME, FW_VERSION);
  Serial.println("手把：按中間的 PS 鍵連線（連上後由手把優先控制）");
  Serial.printf("手機：連 Wi-Fi %s（密碼 %s），瀏覽器開 http://192.168.4.1\n", AP_SSID, AP_PASS);
  Serial.printf("無線更新：瀏覽器開 http://192.168.4.1/update（帳號 %s）\n", OTA_USER);
}

void loop() {
  if (updating) {         // 無線更新中：不動馬達、不畫 OLED（網路工作負責更新）
    motorStop();
    delay(20);
    return;
  }

  unsigned long now = millis();
  if (now - lastLoopMs < LOOP_MS) { delay(1); return; }

  lastLoopMs = now;

  oledTick();             // 更新 OLED 畫面

  // 1. 手把 OPTIONS：交出／取回控制權（手把斷線就自動取消）
  bool pad = PS4.isConnected();
  if (reqYield) {
    reqYield = false;
    if (pad) {
      padYield = !padYield;
      Serial.println(padYield ? "手把按 OPTIONS：控制權交給手機" : "手把按 OPTIONS：手把取回控制權");
      buzz();
    }
  }
  if (!pad) padYield = false;

  // 2. 決定由誰控制：手把連線中就是手把，否則是手機；換手時先停車、鎖住
  Source want = (pad && !padYield) ? SRC_PAD : (owner >= 0 ? SRC_WEB : SRC_NONE);
  if (want != src) {
    src = want;
    locked = true;
    stopAll();
    statusDirty = true;
    sourceDirty = true;
    padDirty = true;
    Serial.println(src == SRC_PAD ? "控制權：PS4 手把" : src == SRC_WEB ? "控制權：手機網頁" : "沒有遙控：停車");
  }

  // 3. 手把按鍵（換檔、急停）＋手機的換檔、急停
  if (reqConnect)  { reqConnect = false; padYield = false; showGear(); buzz(); }
  if (reqGearUp)   { reqGearUp = false;   if (gear < GEAR_COUNT - 1) gear++; showGear(); }
  if (reqGearDown) { reqGearDown = false; if (gear > 0) gear--;              showGear(); }
  if (reqStop)     { reqStop = false; emergencyStop("手把"); }
  if (reqWebGear)  { gear = reqWebGear - 1; reqWebGear = 0; showGear(); }
  if (reqWebStop)  { reqWebStop = false; emergencyStop("手機"); }
  if (rumbling && (long)(now - rumbleEndMs) >= 0) { rumbling = false; padDirty = true; }  // 震動時間到

  // 4. 控制中的一方斷線或太久沒資料 → 停車、回正、鎖住
  unsigned long last  = src == SRC_PAD ? lastReportMs : lastCmdMs;
  unsigned long limit = src == SRC_PAD ? SIGNAL_TIMEOUT_MS : WEB_TIMEOUT_MS;
  now = millis();                     // 先讀最後收到的時間，再讀現在時間
  unsigned long silent = now - last;  // 多久沒收到資料
  if (src == SRC_NONE || silent > limit) {
    if (!failSafe && src != SRC_NONE) Serial.println("沒有遙控訊號：停車");
    failSafe = true;
    // 手機訊號只是晚到一下：先停車但不鎖，訊號回來就繼續開；斷太久（或手把斷訊）才鎖住
    if (src != SRC_WEB || silent > WEB_LOCK_MS) setLocked(true);
    stopAll();
  } else {
    failSafe = false;

    // 5. 讀輸入：手把搖桿 -127～127、網頁 -100～100（都是正＝前進／往右）
    int throttle, angle, dz, full;
    if (src == SRC_PAD) {
      throttle = PS4.LStickY();         // LStickY 往上推是正值
      dz = PAD_DEADZONE; full = 127;
      angle = steerToAngle(PS4.RStickX(), dz, full);
    } else {
      throttle = cmdThrottle;
      dz = WEB_DEADZONE; full = 100;
      angle = steerToAngle(cmdSteer, dz, full);
    }

    // 6. 轉向：隨時都可以轉
    servoWrite(angle);

    // 7. 油門：鎖住時要先回中間
    if (locked) {
      if (abs(throttle) <= dz) {
        setLocked(false);
        Serial.println("已解鎖，可以開車");
      }
      motorStop();
    } else if (throttle > dz) {
      motorRun(1, throttleToSpeed(throttle, dz, full));    // 前進
    } else if (throttle < -dz) {
      motorRun(-1, throttleToSpeed(-throttle, dz, full));  // 倒車
    } else {
      motorStop();
    }
  }

  // 8. 燈條／閃爍／震動有變化才送給手把
  if (padDirty && pad) {
    if (sendOutput()) padDirty = false;   // 記憶體不夠時先不送，下一輪再試
  }
}
