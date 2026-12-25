/*
  超音波避障車 第 1 階段：感測器測試（ESP32）
  ---------------------------------------------------------------
  目的：還沒開始避障，先確認新接的硬體都正常
    ・HC-SR04 測距準不準、穩不穩（手在前方 10～100 cm 移動，讀數誤差 < 2 cm）
    ・MG90S ② 轉台能轉 30°～150°、到位不抖
    ・確認轉台「角度變大」是往左還是往右（之後避障要靠它判斷左右）
  這支程式「不動馬達」：PWM1 一直是 0，轉向伺服停在正前方，可以放心放在桌上測。

  三種畫面，按一下 BOOT 鍵（GPIO0）切換：
    1/3 FIX    ：轉台朝正前方，每 60 ms 測一次距離，顯示目前距離、最近 20 次的中位數與跳動範圍
    2/3 SWEEP  ：轉台在 30／60／90／120／150° 來回掃，每個角度測 3 次取中位數，OLED 畫成扇形
    3/3 L/R    ：轉台輪流停在「應該是左邊」與「應該是右邊」各 2.5 秒
                 指的方向和畫面寫的相反 → 長按 BOOT 2 秒，左右對調並存進 NVS（不用接電腦）

  序列埠（115200）：每 0.25 秒印一行數據；指令一行一個，@ 開頭
    @get             讀目前設定
    @mode 1／2／3    換畫面（同按 BOOT）
    @sonar 角度      轉台轉到這個角度並停住測距（30～150，90＝正前方），會切到 FIX 畫面
    @set sonarC 度   轉台正前方的伺服角度（60～120，出廠 90）：舵臂裝歪一齒時用它補
    @set sonarDir 1／-1   1＝角度變大往左、-1＝角度變大往右
    @save            把 sonarC、sonarDir 存進 NVS（和客製化燒錄頁同一個 "car" 區，不會動到其他設定）

  硬體（腳位見避障車規劃頁）
    ESP32 DevKit 30 pin（板子選一般 esp32 的 ESP32 Dev Module，不是 esp32_bluepad32）
    MG90S ② 超音波轉台：D21 → 轉換板 ② 第 1 路 → 伺服訊號（橘）
    HC-SR04 Trig      ：D22 → 轉換板 ② 第 2 路 → Trig
    HC-SR04 Echo      ：D23 ← 轉換板 ② 第 3 路 ← Echo（5 V 轉 3.3 V）
    HC-SR04 VCC／GND  ：下軌 5 V／GND
    原本的接線不動：D25 PWM1、D26 DIR1、D27 轉向伺服、OLED SDA＝RX2（GPIO16）／SCL＝D4
    轉向伺服的正前方讀 NVS（客製化燒錄頁存的 center），沒存過用 90.0°

  無線更新（OTA，0.2 版起）：開機就開 Wi-Fi 熱點，不必接 USB 就能換程式
    熱點名稱／密碼沿用客製化燒錄頁存的設定（沒存過＝Car-01／12345678）
    方法一：連上熱點，瀏覽器開 http://192.168.4.1/update（帳號 admin、密碼 OTA_PASS）→ 選 .bin → Update
    方法二：Arduino IDE 連接埠選網路連接埠（客製化設定的 host，預設 car01），密碼 OTA_PASS
    換回遙控：一樣用 /update 上傳 car-bp32-mode.bin（Bluepad32 1.3）
    更新時 OLED 顯示進度；上傳中斷 OTA_STALL_MS 沒進度 → 重新開機回原本的程式

  需要
    1. 開發板套件「esp32」3.x（Espressif）
    2. 程式庫「U8g2」：OLED 顯示（沒接 OLED 也能跑，看序列埠）
    3. Partition Scheme 選「Minimal SPIFFS」：和遙控版相同的分割區，兩邊才能互相無線更新
*/

#include <Wire.h>
#include <U8g2lib.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WebServer.h>
#include <HTTPUpdateServer.h>
#include <Update.h>
#include <ArduinoOTA.h>
#include <ESPmDNS.h>

#if ESP_ARDUINO_VERSION_MAJOR < 3
#error "需要 esp32 開發板套件 3.x 以上（工具 → 開發板 → esp32 → ESP32 Dev Module）"
#endif

const char *FW_NAME    = "超音波避障車 第 1 階段：感測器測試";
const char *FW_VERSION = "0.2";

// ---------- Wi-Fi 與無線更新 ----------
const bool WIFI_OTA = true;              // false＝不開 Wi-Fi（之後換程式只能接 USB）
const uint8_t AP_CHANNEL = 6;
const char *OTA_USER = "admin";          // 和遙控版相同
const char *OTA_PASS = "car12345";
const unsigned long OTA_STALL_MS = 15000;
char apSsid[33] = "Car-01";              // 開機時改讀 NVS（客製化燒錄頁存的 ssid／pass／host）
char apPass[64] = "12345678";
char apHost[32] = "car01";

// ---------- 腳位 ----------
const uint8_t PIN_PWM1   = 25;  // 馬達速度（這支程式一直是 0）
const uint8_t PIN_DIR1   = 26;  // 馬達方向
const uint8_t PIN_STEER  = 27;  // 轉向伺服 MG90S ①
const uint8_t PIN_TURRET = 21;  // 超音波轉台 MG90S ②
const uint8_t PIN_TRIG   = 22;  // HC-SR04 Trig
const uint8_t PIN_ECHO   = 23;  // HC-SR04 Echo
const uint8_t PIN_BOOT   = 0;   // BOOT 鍵（按下＝LOW）
const uint8_t PIN_SDA    = 16;  // OLED SDA（RX2）
const uint8_t PIN_SCL    = 4;   // OLED SCL（D4）

// ---------- 伺服 ----------
const uint32_t SERVO_FREQ   = 50;    // 50 Hz（週期 20 ms）
const uint8_t  SERVO_BITS   = 16;    // 16 位元
const uint16_t SERVO_MIN_US = 500;   // MG90S 0° 的脈寬
const uint16_t SERVO_MAX_US = 2400;  // MG90S 180° 的脈寬
const int TURRET_MIN = 20;           // 轉台伺服最小角度（度）：再小可能撞到支架
const int TURRET_MAX = 160;          // 轉台伺服最大角度（度）

// ---------- 測距 ----------
const int SWEEP_ANG[] = { 30, 60, 90, 120, 150 };   // 掃描角度（90＝正前方）
const uint8_t SWEEP_N = sizeof(SWEEP_ANG) / sizeof(SWEEP_ANG[0]);
const unsigned long PING_GAP_MS       = 60;     // 兩次測距至少隔這麼久（避免收到上一次的回音）
const unsigned long SETTLE_MS         = 150;    // 轉台轉完再等這麼久才測
const unsigned long SETTLE_PER_DEG_MS = 2;      // 轉越多等越久：每度再加 2 ms
const unsigned long ECHO_TIMEOUT_US   = 30000;  // 等回音最多 30 ms（約 5 m）
const uint16_t SOUND_MPS = 346;                 // 音速（m/s）：25 °C 約 346
const int MIN_MM = 20;                          // 小於 2 cm 當作無效（HC-SR04 盲區）
const int MAX_MM = 4000;                        // 大於 4 m 當作沒有回音
const uint8_t SAMPLES = 3;                      // 掃描時每個角度測幾次取中位數
const uint8_t HIST_N  = 20;                     // FIX 畫面統計最近幾次
const int RADAR_CM    = 150;                    // 扇形圖最外圈代表的距離

// ---------- 其他 ----------
const unsigned long LR_HOLD_MS    = 2500;  // L/R 畫面每邊停多久
const unsigned long LONG_PRESS_MS = 2000;  // 長按 BOOT 多久算「長按」
const unsigned long PRINT_MS      = 250;   // 序列埠每 0.25 秒印一行
const unsigned long OLED_MS       = 100;   // OLED 最快每 0.1 秒更新

// ---------- 設定（NVS "car" 區） ----------
Preferences prefs;
int    steerCenter = 900;  // 轉向伺服正前方（0.1°；客製化燒錄頁的 center）
int    sonarCenter = 90;   // 轉台正前方的伺服角度（度）
int8_t sonarDir    = 1;    // 1＝角度變大往左；-1＝角度變大往右

void cfgLoad() {
  if (prefs.begin("car", true)) {   // 沒存過任何設定時打不開，就全用預設
    steerCenter = prefs.getInt("center", 900);
    sonarCenter = prefs.getInt("sonarC", 90);
    sonarDir    = prefs.getChar("sonarDir", 1);
    if (prefs.isKey("ssid")) {
      char b[64];
      if (prefs.getString("ssid", b, 33) && strlen(b) >= 1) strlcpy(apSsid, b, sizeof(apSsid));
      if (prefs.getString("pass", b, 64) && strlen(b) >= 8) strlcpy(apPass, b, sizeof(apPass));
      if (prefs.getString("host", b, 32) && strlen(b) >= 1) strlcpy(apHost, b, sizeof(apHost));
    }
    prefs.end();
  }
  if (steerCenter < 800 || steerCenter > 1000) steerCenter = 900;
  if (sonarCenter < 60 || sonarCenter > 120) sonarCenter = 90;
  if (sonarDir != 1 && sonarDir != -1) sonarDir = 1;
}

void cfgSave() {
  prefs.begin("car", false);
  prefs.putInt("sonarC", sonarCenter);
  prefs.putChar("sonarDir", sonarDir);
  prefs.end();
}

// ---------- OLED（選用） ----------
U8G2_SSD1306_128X64_NONAME_F_HW_I2C oled(U8G2_R0, U8X8_PIN_NONE);
bool oledOk = false;
unsigned long oledLastMs = 0;

void oledBegin() {
  Wire.begin(PIN_SDA, PIN_SCL);
  const uint8_t addrs[] = { 0x3C, 0x3D };
  for (uint8_t a : addrs) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) {
      oled.setI2CAddress(a * 2);
      oled.setBusClock(400000);
      oled.begin();
      oledOk = true;
      Serial.printf("OLED 位址 0x%02X\n", a);
      return;
    }
  }
  Serial.println("沒有找到 OLED（看序列埠也能測）");
}

void oledTitle(const char *title, const char *tag) {
  oled.setFont(u8g2_font_6x10_tf);
  oled.drawBox(0, 0, 128, 11);
  oled.setDrawColor(0);
  oled.drawStr(2, 9, title);
  oled.drawStr(126 - oled.getStrWidth(tag), 9, tag);
  oled.setDrawColor(1);
}

// 可以更新畫面了嗎（限制更新頻率，I2C 送一張約 25 ms）
bool oledDue() {
  if (!oledOk || millis() - oledLastMs < OLED_MS) return false;
  oledLastMs = millis();
  return true;
}

// ---------- 無線更新 ----------
WebServer        server(80);
HTTPUpdateServer httpUpdater;
bool netOn = false;
bool updating = false;
unsigned long otaLastMs = 0;
int lastMm = -1;          // 最近一次測距（狀態頁顯示）
extern uint8_t mode;      // 目前畫面（定義在下面 BOOT 鍵那段）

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
  oled.sendBuffer();
}

// Update 每寫入一段就呼叫（/update 與 Arduino IDE 網路上傳都會）
void otaProgress(size_t done, size_t total) {
  static int shownPct = -1;
  if (!updating) {
    updating = true;
    shownPct = -1;
    digitalWrite(PIN_PWM1, LOW);   // 保險：馬達關
    Serial.println("開始無線更新");
  }
  otaLastMs = millis();
  int pct = total ? done * 100 / total : 0;
  if (pct >= shownPct + 2 || (pct == 100 && shownPct != 100)) {
    shownPct = pct;
    oledProgress(pct);
  }
}

void netBegin() {
  if (!WIFI_OTA) return;
  WiFi.mode(WIFI_AP);
  WiFi.softAP(apSsid, apPass, AP_CHANNEL);
  WiFi.setSleep(false);           // 沒開藍牙，關省電讓上傳快一點
  ArduinoOTA.setHostname(apHost);
  ArduinoOTA.setPassword(OTA_PASS);
  ArduinoOTA.onEnd([]() { Serial.println("更新完成，重新開機"); });
  ArduinoOTA.onError([](ota_error_t e) { Serial.printf("無線更新失敗（錯誤 %u）\n", (unsigned)e); updating = false; });
  ArduinoOTA.begin();
  MDNS.addService("http", "tcp", 80);
  server.on("/", []() {
    char b[640], d[12];
    if (lastMm > 0) snprintf(d, sizeof(d), "%d.%d cm", lastMm / 10, lastMm % 10);
    else strcpy(d, "----");
    snprintf(b, sizeof(b),
             "<!DOCTYPE html><html lang=zh-Hant><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'>"
             "<title>%s</title><body style='font-family:system-ui;background:#0b1220;color:#e2e8f0;padding:16px'>"
             "<h2>%s</h2><p>%s v%s</p><p>畫面 %u/3．最近一次距離 <b>%s</b></p>"
             "<p><a style='color:#93c5fd' href=/update>無線更新程式</a>（帳號 %s）</p></body></html>",
             apSsid, apSsid, FW_NAME, FW_VERSION, mode + 1, d, OTA_USER);
    server.send(200, "text/html; charset=utf-8", b);
  });
  httpUpdater.setup(&server, "/update", OTA_USER, OTA_PASS);
  Update.onProgress(otaProgress);
  server.begin();
  netOn = true;
  Serial.printf("Wi-Fi 熱點 %s（密碼 %s）；無線更新 http://192.168.4.1/update（帳號 %s）；IDE 網路連接埠 %s\n",
                apSsid, apPass, OTA_USER, apHost);
}

// 處理網頁與無線更新（loop 與各種等待裡都要呼叫）
void netPoll() {
  if (!netOn) return;
  server.handleClient();
  ArduinoOTA.handle();
  if (updating && millis() - otaLastMs > OTA_STALL_MS) {
    Serial.println("更新中斷，重新開機回到原本的程式");
    delay(200);
    ESP.restart();
  }
}

// ---------- 伺服 ----------
void servoWrite10(uint8_t pin, int deg10) {   // 角度單位 0.1°
  uint32_t us = map(constrain(deg10, 0, 1800), 0, 1800, SERVO_MIN_US, SERVO_MAX_US);
  ledcWrite(pin, us * ((1UL << SERVO_BITS) - 1) / 20000UL);
}

int turretAt = -1;   // 目前轉台的「邏輯角度」（90＝正前方），-1＝還沒轉過

// 轉台轉到邏輯角度 a（90＝正前方），回傳要等多久才到位
unsigned long turretTo(int a) {
  int servo = constrain(sonarCenter + (a - 90), TURRET_MIN, TURRET_MAX);
  unsigned long wait = turretAt < 0 ? 500 : SETTLE_MS + SETTLE_PER_DEG_MS * abs(a - turretAt);
  if (a == turretAt) wait = 0;
  servoWrite10(PIN_TURRET, servo * 10);
  turretAt = a;
  return wait;
}

// 邏輯角度 → "L60"、"R30"、"F"
const char *sideName(int a, char *buf, size_t n) {
  if (a == 90) { snprintf(buf, n, "FRONT"); return buf; }
  bool left = (a > 90) == (sonarDir > 0);
  snprintf(buf, n, "%s%d", left ? "L" : "R", abs(a - 90));
  return buf;
}

// ---------- BOOT 鍵、序列埠 ----------
uint8_t mode = 0;           // 0 FIX、1 SWEEP、2 L/R
bool modeChanged = true;    // true＝剛換畫面，各畫面從頭開始
bool longPress = false;     // 長按 BOOT（L/R 畫面用來對調左右）
int  fixAngle = 90;         // FIX 畫面轉台的角度（@sonar 可改）

void setMode(uint8_t m) {
  mode = m % 3;
  modeChanged = true;
  if (mode != 0) fixAngle = 90;
  const char *names[] = { "1/3 FIX：正前方連續測距", "2/3 SWEEP：轉台掃描", "3/3 L/R：確認左右" };
  Serial.printf("\n== %s ==\n", names[mode]);
}

void buttonPoll() {
  static bool down = false;
  static bool longDone = false;
  static unsigned long downMs = 0, edgeMs = 0;
  bool now = digitalRead(PIN_BOOT) == LOW;
  if (now != down && millis() - edgeMs > 30) {   // 30 ms 消除彈跳
    edgeMs = millis();
    down = now;
    if (down) { downMs = millis(); longDone = false; }
    else if (!longDone) setMode(mode + 1);         // 放開才算「按一下」
  }
  if (down && !longDone && millis() - downMs >= LONG_PRESS_MS) {
    longDone = true;
    longPress = true;
  }
}

void printCfg() {
  Serial.printf("@cfg {\"fw\":\"%s\",\"stage\":1,\"center\":%d,\"sonarC\":%d,\"sonarDir\":%d,\"mode\":%u}\n",
                FW_VERSION, steerCenter, sonarCenter, sonarDir, mode + 1);
}

void handleCommand(char *line) {
  char *cmd = strtok(line, " ");
  char *a1 = strtok(nullptr, " ");
  char *a2 = strtok(nullptr, " ");
  if (!cmd) return;
  if (!strcmp(cmd, "@get")) {
    printCfg();
  } else if (!strcmp(cmd, "@mode")) {
    int m = a1 ? atoi(a1) : 1;
    if (m < 1 || m > 3) { Serial.println("@err mode 1-3"); return; }
    setMode(m - 1);
    Serial.printf("@ok mode %d\n", m);
  } else if (!strcmp(cmd, "@sonar")) {
    int a = a1 ? atoi(a1) : 90;
    if (a < 30 || a > 150) { Serial.println("@err sonar 30-150"); return; }
    setMode(0);
    fixAngle = a;
    Serial.printf("@ok sonar %d\n", a);
  } else if (!strcmp(cmd, "@set") && a1 && a2) {
    int v = atoi(a2);
    if (!strcmp(a1, "sonarC")) {
      if (v < 60 || v > 120) { Serial.println("@err sonarC 60-120"); return; }
      sonarCenter = v;
      turretAt = -1;          // 下一次重新轉到位
      modeChanged = true;
    } else if (!strcmp(a1, "sonarDir")) {
      if (v != 1 && v != -1) { Serial.println("@err sonarDir 1/-1"); return; }
      sonarDir = v;
    } else {
      Serial.printf("@err %s unknown key（可改 sonarC、sonarDir）\n", a1);
      return;
    }
    Serial.printf("@ok %s %d（@save 才會存）\n", a1, v);
  } else if (!strcmp(cmd, "@save")) {
    cfgSave();
    Serial.println("@ok save");
  } else {
    Serial.printf("@err %s unknown command\n", cmd);
  }
}

void serialPoll() {
  static char buf[64];
  static size_t n = 0;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      buf[n] = '\0';
      if (n && buf[0] == '@') handleCommand(buf);
      n = 0;
    } else if (n < sizeof(buf) - 1) {
      buf[n++] = c;
    }
  }
}

// 等待 ms 毫秒（期間照常讀 BOOT 鍵與序列埠）；換畫面就提早結束並回傳 false
bool waitMs(unsigned long ms) {
  unsigned long t0 = millis();
  while (millis() - t0 < ms) {
    buttonPoll();
    serialPoll();
    netPoll();
    if (modeChanged) return false;
    delay(2);
  }
  return true;
}

// ---------- HC-SR04 ----------
unsigned long lastPingMs = 0;
uint32_t pingCount = 0, missCount = 0;

// 測一次，回傳 mm；-1＝沒有回音（太遠、斜面、吸音），-2＝Echo 一直是 HIGH（接線或模組問題）
int pingMm() {
  unsigned long gap = millis() - lastPingMs;
  if (gap < PING_GAP_MS) delay(PING_GAP_MS - gap);
  lastPingMs = millis();
  pingCount++;
  if (digitalRead(PIN_ECHO) == HIGH) { missCount++; return -2; }   // 上一次的 Echo 還沒結束
  digitalWrite(PIN_TRIG, LOW);
  delayMicroseconds(4);
  digitalWrite(PIN_TRIG, HIGH);
  delayMicroseconds(10);                                         // 觸發脈波 10 µs
  digitalWrite(PIN_TRIG, LOW);
  unsigned long us = pulseIn(PIN_ECHO, HIGH, ECHO_TIMEOUT_US);
  int mm = us ? (int)(us * SOUND_MPS / 2000UL) : -1;              // 來回 ÷ 2
  if (mm < MIN_MM || mm > MAX_MM) { missCount++; lastMm = -1; return -1; }
  lastMm = mm;
  return mm;
}

int medianInt(int *v, uint8_t n) {   // 會打亂 v 的順序
  for (uint8_t i = 1; i < n; i++)
    for (uint8_t j = i; j > 0 && v[j - 1] > v[j]; j--) { int t = v[j]; v[j] = v[j - 1]; v[j - 1] = t; }
  return v[n / 2];
}

// 測 n 次取中位數；有效次數不到一半回傳 -1
int measureMm(uint8_t n) {
  int v[8];
  uint8_t k = 0;
  for (uint8_t i = 0; i < n && i < 8; i++) {
    int mm = pingMm();
    if (mm > 0) v[k++] = mm;
    buttonPoll();
    serialPoll();
    netPoll();
    if (modeChanged) return -1;
  }
  if (k * 2 < n) return -1;
  return medianInt(v, k);
}

// mm → "123.4"；沒有回音 → "----"
const char *cmStr(int mm, char *buf, size_t n) {
  if (mm == -2) snprintf(buf, n, "HIGH?");
  else if (mm < 0) snprintf(buf, n, "----");
  else snprintf(buf, n, "%d.%d", mm / 10, mm % 10);
  return buf;
}

// ---------- 1/3 FIX：正前方連續測距 ----------
int hist[HIST_N];
uint8_t histLen = 0, histPos = 0, histMiss = 0;   // histMiss：最近 HIST_N 次裡沒回音的次數
bool histMissFlag[HIST_N];
unsigned long fixPrintMs = 0;

void fixTick() {
  if (modeChanged) {
    modeChanged = false;
    histLen = histPos = histMiss = 0;
    if (!waitMs(turretTo(fixAngle))) return;
  }
  int mm = pingMm();
  // 環狀緩衝：記最近 HIST_N 次（含沒回音的）
  if (histLen == HIST_N && histMissFlag[histPos]) histMiss--;
  histMissFlag[histPos] = mm <= 0;
  if (mm <= 0) histMiss++;
  hist[histPos] = mm;
  histPos = (histPos + 1) % HIST_N;
  if (histLen < HIST_N) histLen++;

  int v[HIST_N];
  uint8_t k = 0;
  int lo = 99999, hi = -1;
  for (uint8_t i = 0; i < histLen; i++)
    if (hist[i] > 0) { v[k++] = hist[i]; lo = min(lo, hist[i]); hi = max(hi, hist[i]); }
  int med = k ? medianInt(v, k) : -1;
  int spread = k ? hi - lo : -1;

  char s1[12], s2[12], s3[12], s4[24];
  if (millis() - fixPrintMs >= PRINT_MS) {
    fixPrintMs = millis();
    Serial.printf("FIX %s  距離 %s cm  中位數 %s cm  跳動 %s cm  沒回音 %u/%u\n",
                  sideName(fixAngle, s4, sizeof(s4)), cmStr(mm, s1, sizeof(s1)), cmStr(med, s2, sizeof(s2)),
                  cmStr(spread, s3, sizeof(s3)), histMiss, histLen);
  }
  if (!oledDue()) return;
  oled.clearBuffer();
  oledTitle("1/3 FIX", sideName(fixAngle, s4, sizeof(s4)));
  oled.setFont(u8g2_font_logisoso20_tn);
  cmStr(mm > 0 ? mm : -1, s1, sizeof(s1));
  oled.drawStr(0, 38, s1);
  int w = oled.getStrWidth(s1);
  oled.setFont(u8g2_font_6x10_tf);
  oled.drawStr(w + 3, 38, "cm");
  snprintf(s4, sizeof(s4), "med %s", cmStr(med, s2, sizeof(s2)));
  oled.drawStr(0, 51, s4);
  snprintf(s4, sizeof(s4), "jit %s", cmStr(spread, s3, sizeof(s3)));
  oled.drawStr(70, 51, s4);
  if (mm == -2)                 oled.drawStr(0, 63, "ECHO stuck HIGH!");
  else if (histMiss == histLen) oled.drawStr(0, 63, "NO ECHO: check wiring");
  else { snprintf(s4, sizeof(s4), "miss %u/%u  BOOT=next", histMiss, histLen); oled.drawStr(0, 63, s4); }
  oled.sendBuffer();
}

// ---------- 2/3 SWEEP：轉台掃描 ----------
int sweepMm[SWEEP_N];
int8_t sweepIdx = 0, sweepStep = 1;

// 邏輯角度 → 螢幕上的方向（數學角度，0＝右、90＝上、180＝左）
float screenRad(int a) {
  int th = sonarDir > 0 ? a : 180 - a;
  return th * PI / 180.0f;
}

void drawRadar(const char *title, int highlight) {
  const int ox = 64, oy = 63, R = 50;
  char s[24];
  oled.clearBuffer();
  oledTitle(title, "L      R");
  oled.drawCircle(ox, oy, R * 100 / RADAR_CM, U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_UPPER_RIGHT);   // 1 m 參考圈
  oled.drawPixel(ox, oy - 1);
  for (uint8_t i = 0; i < SWEEP_N; i++) {
    float rad = screenRad(SWEEP_ANG[i]);
    int mm = sweepMm[i];
    bool far = mm <= 0 || mm >= RADAR_CM * 10;
    int r = far ? R : (long)mm * R / (RADAR_CM * 10);
    int x = ox + r * cosf(rad), y = oy - r * sinf(rad);
    oled.drawLine(ox, oy, x, y);
    if (i == highlight) oled.drawDisc(x, y, 3);
    else if (far) oled.drawCircle(x, y, 2);       // 空心＝超出 1.5 m 或沒回音
    else oled.drawDisc(x, y, 2);
  }
  oled.setFont(u8g2_font_5x7_tf);
  oled.drawStr(0, 63, "1m");
  int best = -1;
  for (uint8_t i = 0; i < SWEEP_N; i++)
    if (best < 0 || (sweepMm[i] <= 0 ? 99999 : sweepMm[i]) > (sweepMm[best] <= 0 ? 99999 : sweepMm[best])) best = i;
  char side[12];
  snprintf(s, sizeof(s), "max %s", sideName(SWEEP_ANG[best], side, sizeof(side)));
  oled.drawStr(128 - oled.getStrWidth(s), 63, s);
  oled.sendBuffer();
}

void sweepTick() {
  if (modeChanged) {
    modeChanged = false;
    for (uint8_t i = 0; i < SWEEP_N; i++) sweepMm[i] = -1;
    sweepIdx = 0;
    sweepStep = 1;
  }
  int a = SWEEP_ANG[sweepIdx];
  if (!waitMs(turretTo(a))) return;
  int mm = measureMm(SAMPLES);
  if (modeChanged) return;
  sweepMm[sweepIdx] = mm;
  if (oledOk) drawRadar("2/3 SWEEP", sweepIdx);

  // 一趟掃完（走到兩端）印一行
  bool end = (sweepStep > 0 && sweepIdx == SWEEP_N - 1) || (sweepStep < 0 && sweepIdx == 0);
  if (end) {
    char s1[12], s2[12];
    Serial.print("SWEEP");
    for (uint8_t i = 0; i < SWEEP_N; i++)
      Serial.printf("  %s:%s", sideName(SWEEP_ANG[i], s2, sizeof(s2)), cmStr(sweepMm[i], s1, sizeof(s1)));
    Serial.println("  (cm)");
    sweepStep = -sweepStep;
  }
  sweepIdx += sweepStep;
}

// ---------- 3/3 L/R：確認左右 ----------
void lrTick() {
  static bool leftSide = true;
  if (modeChanged) { modeChanged = false; leftSide = true; longPress = false; }
  int a = (leftSide == (sonarDir > 0)) ? 150 : 30;   // 「應該」指向左邊／右邊的邏輯角度
  int servo = constrain(sonarCenter + (a - 90), TURRET_MIN, TURRET_MAX);
  Serial.printf("L/R  伺服 %d°：轉台應該指向%s（指反了就長按 BOOT 2 秒）\n", servo, leftSide ? "左邊" : "右邊");
  if (!waitMs(turretTo(a))) return;
  unsigned long t0 = millis();
  while (millis() - t0 < LR_HOLD_MS) {
    int mm = pingMm();
    buttonPoll();
    serialPoll();
    netPoll();
    if (modeChanged) return;
    if (longPress) {                     // 左右對調並存起來
      longPress = false;
      sonarDir = -sonarDir;
      cfgSave();
      Serial.printf("左右已對調：sonarDir=%d（已存進 NVS）\n", sonarDir);
      if (oledOk) {
        oled.clearBuffer();
        oledTitle("3/3 L/R", "SAVED");
        oled.setFont(u8g2_font_helvB12_tr);
        oled.drawStr(0, 36, "L/R swapped");
        oled.setFont(u8g2_font_6x10_tf);
        oled.drawStr(0, 56, "saved to NVS");
        oled.sendBuffer();
      }
      waitMs(1200);
      modeChanged = true;                // 用新的方向重新開始
      return;
    }
    if (!oledDue()) continue;
    char s1[12], s2[24];
    oled.clearBuffer();
    oledTitle("3/3 L/R", "BOOT 2s=swap");
    oled.setFont(u8g2_font_helvB18_tr);
    oled.drawStr(0, 34, leftSide ? "LEFT?" : "RIGHT?");
    oled.setFont(u8g2_font_6x10_tf);
    snprintf(s2, sizeof(s2), "servo %d deg", servo);
    oled.drawStr(0, 49, s2);
    snprintf(s2, sizeof(s2), "dist %s cm", cmStr(mm, s1, sizeof(s1)));
    oled.drawStr(0, 62, s2);
    oled.sendBuffer();
  }
  leftSide = !leftSide;
}

// ---------- 主程式 ----------
void setup() {
  // 先把馬達關掉（D25 另有下拉電阻）
  pinMode(PIN_PWM1, OUTPUT);
  digitalWrite(PIN_PWM1, LOW);
  pinMode(PIN_DIR1, OUTPUT);
  digitalWrite(PIN_DIR1, LOW);
  pinMode(PIN_TRIG, OUTPUT);
  digitalWrite(PIN_TRIG, LOW);
  pinMode(PIN_ECHO, INPUT);
  pinMode(PIN_BOOT, INPUT_PULLUP);

  Serial.begin(115200);
  delay(200);
  Serial.printf("\n%s  v%s\n", FW_NAME, FW_VERSION);

  cfgLoad();
  ledcAttach(PIN_STEER, SERVO_FREQ, SERVO_BITS);
  ledcAttach(PIN_TURRET, SERVO_FREQ, SERVO_BITS);
  servoWrite10(PIN_STEER, steerCenter);   // 轉向回正，整支程式都不動
  Serial.printf("轉向正前方 %d.%d°（NVS center）；轉台正前方 %d°；sonarDir=%d（%s）\n",
                steerCenter / 10, steerCenter % 10, sonarCenter, sonarDir,
                sonarDir > 0 ? "角度變大往左" : "角度變大往右");
  if (digitalRead(PIN_ECHO) == HIGH)
    Serial.println("注意：開機時 Echo 是 HIGH，檢查 D23 → 轉換板 ② 第 3 路 → HC-SR04 Echo 的接線");

  oledBegin();
  netBegin();
  Serial.println("按 BOOT 換畫面；指令 @get @mode @sonar @set @save");
  setMode(0);
}

void loop() {
  netPoll();
  if (updating) return;   // 無線更新中：不測距、不轉轉台
  buttonPoll();
  serialPoll();
  if (mode == 0) fixTick();
  else if (mode == 1) sweepTick();
  else lrTick();
}
