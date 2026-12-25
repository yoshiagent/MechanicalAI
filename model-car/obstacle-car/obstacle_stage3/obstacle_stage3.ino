/*
  超音波避障車 第 3 階段：撞牆前停車（ESP32）
  ---------------------------------------------------------------
  按 BOOT（或手機網頁「開始」）→ 倒數 3 秒 → 方向盤回正、轉台朝正前方、1 檔直走
  → 接近牆先減速 → 離牆約 STOP_CM（出廠 25 cm）停下 → 等車子停穩再量一次「實際停在幾公分」。
  ・自動補滑行：馬達斷電後車子還會滑一段，程式記下「觸發時距離 − 停住距離」，
    下一次就提早這麼多觸發（平均最近幾次），試幾次後會越停越準。
  ・驗收：10 次都停在 20～30 cm（OLED 標題列、手機網頁會算幾次合格）。

  ⚠ 第一次先把車子架高（輪子離地）試一次，確認輪子往「前」轉、按 BOOT 會停，再放到地上。
  安全
    ・跑的時候按 BOOT，或手機按「急停」→ 馬上停
    ・最多跑 RUN_MAX_MS（10 秒）沒遇到牆也會停
    ・開始時前方已經比停車距離近 → 不出發
    ・無線更新時馬達停住
  速度用客製化燒錄頁存的 1 檔最高速、馬達方向（NVS），網頁或序列埠可以改

  序列埠（115200）
    @go               開始（同按 BOOT）      @stop     急停
    @set stop 公分     停車距離（15～60，出廠 25）
    @set spd PWM      直走速度（起步速度～255，出廠＝1 檔最高速）
    @set coast 公分    重設滑行補償（0～20）
    @set sonarC 度／@set sonarDir 1／-1   和第 1、2 階段相同
    @save             存 stop、spd、sonarC、sonarDir（NVS "car" 區）
    @get              讀目前設定
  手機網頁（車子熱點）：http://192.168.4.1/  開始、急停、改速度與停車距離、每次結果
                       http://192.168.4.1/update  無線更新

  硬體與第 1、2 階段相同；需要：開發板套件「esp32」3.x、程式庫「U8g2」、Partition Scheme「Minimal SPIFFS」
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

const char *FW_NAME    = "超音波避障車 第 3 階段：撞牆前停車";
const char *FW_VERSION = "0.6";

// ---------- Wi-Fi 與無線更新 ----------
const bool WIFI_OTA = true;
const uint8_t AP_CHANNEL = 6;
const char *OTA_USER = "admin";
const char *OTA_PASS = "car12345";
const unsigned long OTA_STALL_MS = 15000;
char apSsid[33] = "Car-01";
char apPass[64] = "12345678";
char apHost[32] = "car01";

// ---------- 腳位 ----------
const uint8_t PIN_PWM1   = 25;
const uint8_t PIN_DIR1   = 26;
const uint8_t PIN_AIN2   = 33;// D33，經轉換板第 3 路到 TB6612 AIN2（舊驅動模組不用接）
const uint8_t PIN_STEER  = 27;
const uint8_t PIN_TURRET = 21;
const uint8_t PIN_TRIG   = 22;
const uint8_t PIN_ECHO   = 23;
const uint8_t PIN_BOOT   = 0;
const uint8_t PIN_SDA    = 16;
const uint8_t PIN_SCL    = 4;

// ---------- 馬達與伺服 ----------
const uint32_t MOTOR_FREQ = 1000;    // 馬達 PWM 1 kHz、8 位元（和遙控版相同）
const uint8_t  MOTOR_BITS = 8;
const uint8_t  FORWARD_DIR = HIGH;   // 前進時 DIR1 的電位（客製化頁勾「馬達反轉」會反過來）
const uint32_t SERVO_FREQ = 50;
const uint8_t  SERVO_BITS = 16;
const uint16_t SERVO_MIN_US = 500;
const uint16_t SERVO_MAX_US = 2400;
const int TURRET_MIN = 15;
const int TURRET_MAX = 165;

// ---------- 停車測試 ----------
const int DEF_STOP_CM = 25;              // 目標：停在離牆幾公分
const int OK_RANGE_MM = 50;              // 停在目標 ±5 cm 內算合格（20～30 cm）
const int DEF_COAST_MM = 30;             // 滑行補償的起始值（3 cm），之後自動學
const int SLOW_EXTRA_MM = 250;           // 觸發點前 25 cm 開始減速
const unsigned long COUNTDOWN_MS = 3000; // 出發前倒數
const unsigned long RUN_MAX_MS   = 10000; // 最多跑 10 秒（0.4 版 5 秒：1 檔太慢，每次都逾時）
const uint8_t SLOW_PCT = 85;             // 接近時降到原速度的 85%（0.4 版 2/3：TT 馬達 PWM 120 在地上幾乎走不動）
const unsigned long SETTLE_MS    = 700;  // 停車後等這麼久才量「停在哪」
const uint8_t HIST_N = 10;               // 記最近 10 次

// ---------- 測距 ----------
const unsigned long PING_GAP_MS = 60;
const unsigned long ECHO_TIMEOUT_US = 30000;
const uint16_t SOUND_MPS = 346;
const int MIN_MM = 20;
const int MAX_MM = 4000;

const unsigned long LONG_PRESS_MS = 2000;

// ---------- 設定（NVS "car" 區） ----------
Preferences prefs;
int     steerCenter = 900;
int     sonarCenter = 90;
int8_t  sonarDir    = 1;
bool    motorRev    = false;
uint8_t minSpd      = 70;
uint8_t gear1       = 120;   // 1 檔最高速（客製化燒錄頁）
int     stopCm      = DEF_STOP_CM;
int     runSpd      = 120;
int     coastMm     = DEF_COAST_MM;

void cfgLoad() {
  if (prefs.begin("car", true)) {
    steerCenter = prefs.getInt("center", 900);
    sonarCenter = prefs.getInt("sonarC", 90);
    sonarDir    = prefs.getChar("sonarDir", 1);
    motorRev    = prefs.getBool("motorRev", false);
    minSpd      = prefs.getUChar("minSpd", 70);
    uint8_t g[3] = { 120, 180, 255 };
    if (prefs.isKey("gearMax")) prefs.getBytes("gearMax", g, sizeof(g));
    gear1       = g[0];
    stopCm      = prefs.getInt("stopCm", DEF_STOP_CM);
    runSpd      = prefs.getInt("runSpd", gear1);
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
  if (stopCm < 15 || stopCm > 60) stopCm = DEF_STOP_CM;
  if (runSpd < minSpd || runSpd > 255) runSpd = max<int>(gear1, minSpd);
}

void cfgSave() {
  prefs.begin("car", false);
  prefs.putInt("sonarC", sonarCenter);
  prefs.putChar("sonarDir", sonarDir);
  prefs.putInt("stopCm", stopCm);
  prefs.putInt("runSpd", runSpd);
  prefs.end();
}

// ---------- 狀態 ----------
enum State : uint8_t { ST_IDLE, ST_COUNT, ST_RUN, ST_SETTLE };
const char *ST_NAME[] = { "idle", "count", "run", "settle" };
State st = ST_IDLE;
unsigned long stMs = 0;        // 進入這個狀態的時間
int  dMm = -1;                 // 最近一次測距
int  prevMm = -1;              // 跑的時候上一次的有效距離
unsigned long prevMs = 0;
int  trigMm = -1;              // 觸發停車時的距離
int  maxV = 0;                 // 這一趟最快接近速度（mm/s）
bool slowed = false;
char msg[48] = "BOOT or phone: start";   // 最近一件事（OLED、網頁顯示；只放英數）
char msgZh[64] = "按 BOOT 或手機「開始」";

struct RunRec { int16_t trig, fin, v; };
RunRec hist[HIST_N];
uint8_t histLen = 0;           // 最多 HIST_N
uint32_t runCount = 0;

int triggerMm() { return stopCm * 10 + coastMm; }
// 停住的距離（mm）在目標 ±5 cm 內？（參數不用 RunRec：Arduino 自動產生的函式宣告會排在 struct 前面）
bool runOk(int finMm) { return finMm > 0 && abs(finMm - stopCm * 10) <= OK_RANGE_MM; }
uint8_t okCount() { uint8_t n = 0; for (uint8_t i = 0; i < histLen; i++) if (runOk(hist[i].fin)) n++; return n; }

void setMsg(const char *en, const char *zh) {
  strlcpy(msg, en, sizeof(msg));
  strlcpy(msgZh, zh, sizeof(msgZh));
  Serial.println(zh);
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
  Serial.println("沒有找到 OLED（看手機網頁或序列埠）");
}

void oledTitle(const char *title, const char *tag) {
  oled.setFont(u8g2_font_6x10_tf);
  oled.drawBox(0, 0, 128, 11);
  oled.setDrawColor(0);
  oled.drawStr(2, 9, title);
  oled.drawStr(126 - oled.getStrWidth(tag), 9, tag);
  oled.setDrawColor(1);
}

const char *cmStr(int mm, char *buf, size_t n) {
  if (mm <= 0) snprintf(buf, n, "----");
  else snprintf(buf, n, "%d.%d", mm / 10, mm % 10);
  return buf;
}

void drawScreen() {
  if (!oledOk) return;
  char t[24], s[24], c[12];
  oled.clearBuffer();
  if (st == ST_COUNT) {
    unsigned long left = COUNTDOWN_MS - min(COUNTDOWN_MS, millis() - stMs);
    oledTitle("GET READY", "BOOT=cancel");
    oled.setFont(u8g2_font_logisoso32_tn);
    snprintf(s, sizeof(s), "%lu", (left + 999) / 1000);
    oled.drawStr(64 - oled.getStrWidth(s) / 2, 48, s);
    oled.setFont(u8g2_font_6x10_tf);
    oled.drawStr(0, 63, "hands off the car");
    oled.sendBuffer();
    return;
  }
  snprintf(t, sizeof(t), "ok %u/%u", okCount(), histLen);
  oledTitle(st == ST_RUN ? "RUNNING" : st == ST_SETTLE ? "STOPPING" : "3 STOP TEST", t);
  oled.setFont(u8g2_font_logisoso20_tn);
  cmStr(dMm, c, sizeof(c));
  oled.drawStr(0, 37, c);
  int w = oled.getStrWidth(c);
  oled.setFont(u8g2_font_6x10_tf);
  oled.drawStr(w + 3, 37, "cm");
  if (st == ST_RUN) {
    snprintf(s, sizeof(s), "spd %u  BOOT=STOP", (unsigned)ledcRead(PIN_PWM1));
    oled.drawStr(0, 50, s);
  } else {
    snprintf(s, sizeof(s), "go %dcm trig %s", stopCm, cmStr(triggerMm(), c, sizeof(c)));
    oled.drawStr(0, 50, s);
  }
  oled.drawStr(0, 63, msg);
  oled.sendBuffer();
}

void oledTick() {
  unsigned long gap = st == ST_RUN ? 200 : 100;   // 跑的時候少畫一點，測距反應比較快
  if (!oledOk || millis() - oledLastMs < gap) return;
  oledLastMs = millis();
  drawScreen();
}

// ---------- 馬達與伺服 ----------
int8_t curDir = 0;

void motorStop() {
  ledcWrite(PIN_PWM1, 0);   // PWM＝0：馬達斷電滑行
  digitalWrite(PIN_DIR1, LOW);  // TB6612：AIN1＝AIN2＝LOW 才是斷電滑行（一高一低會變短路煞車）
  digitalWrite(PIN_AIN2, LOW);
  curDir = 0;
}

void motorRun(int8_t dir, uint8_t spd) {
  if (curDir != 0 && dir != curDir) { motorStop(); delay(100); }
  bool fwd = (dir > 0) != motorRev;
  uint8_t in1 = fwd ? FORWARD_DIR : !FORWARD_DIR;
  digitalWrite(PIN_DIR1, in1);
  digitalWrite(PIN_AIN2, !in1);  // TB6612：AIN2 永遠和 AIN1 相反
  ledcWrite(PIN_PWM1, spd);
  curDir = dir;
}

void servoWrite10(uint8_t pin, int deg10) {
  uint32_t us = map(constrain(deg10, 0, 1800), 0, 1800, SERVO_MIN_US, SERVO_MAX_US);
  ledcWrite(pin, us * ((1UL << SERVO_BITS) - 1) / 20000UL);
}

// ---------- 開始／停止 ----------
void startCountdown() {
  if (st != ST_IDLE) return;
  st = ST_COUNT;
  stMs = millis();
  oledLastMs = 0;
  setMsg("countdown 3 s", "倒數 3 秒後出發（再按一次取消）");
}

// 中止（急停、跑太久）：馬上停車
void abortRun(const char *en, const char *zh) {
  motorStop();
  if (st == ST_IDLE) return;
  st = ST_IDLE;
  oledLastMs = 0;
  setMsg(en, zh);
}

// 到了停車距離：停車，等停穩再量
void stopNow(int mm) {
  motorStop();
  trigMm = mm;
  st = ST_SETTLE;
  stMs = millis();
  oledLastMs = 0;
}

// ---------- 無線更新與網頁 ----------
WebServer        server(80);
HTTPUpdateServer httpUpdater;
bool netOn = false;
bool updating = false;
unsigned long otaLastMs = 0;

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

void otaProgress(size_t done, size_t total) {
  static int shownPct = -1;
  if (!updating) {
    updating = true;
    shownPct = -1;
    motorStop();
    st = ST_IDLE;
    Serial.println("開始無線更新：停車");
  }
  otaLastMs = millis();
  int pct = total ? done * 100 / total : 0;
  if (pct >= shownPct + 2 || (pct == 100 && shownPct != 100)) {
    shownPct = pct;
    oledProgress(pct);
  }
}

const char PAGE[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="zh-Hant">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">
<title>撞牆前停車</title>
<style>
  :root { --bg:#0b1220; --panel:#131f2e; --line:#26364a; --fg:#e2e8f0; --muted:#94a3b8; --accent:#3b82f6; --red:#ef4444; --green:#22c55e; --amber:#f59e0b; }
  * { box-sizing:border-box; }
  body { margin:0; background:var(--bg); color:var(--fg); font-family:system-ui,-apple-system,"Noto Sans TC","Microsoft JhengHei",sans-serif; padding:12px 16px; max-width:640px; }
  header { display:flex; flex-wrap:wrap; gap:8px; align-items:center; margin-bottom:10px; }
  header b { font-size:18px; }
  .pill { padding:3px 10px; border-radius:999px; border:1px solid var(--line); background:var(--panel); color:var(--muted); font-size:13px; }
  .pill.ok { color:#86efac; border-color:rgba(34,197,94,.5); }
  .pill.bad { color:#fca5a5; border-color:rgba(239,68,68,.5); }
  .sp { flex:1; }
  a { color:#93c5fd; }
  .card { background:var(--panel); border:1px solid var(--line); border-radius:14px; padding:12px; margin-bottom:12px; }
  #dist { font-size:44px; font-weight:800; font-variant-numeric:tabular-nums; }
  #state { font-size:16px; }
  #msg { color:var(--amber); min-height:22px; }
  .btns { display:grid; grid-template-columns:1fr 1fr; gap:10px; }
  button { font:inherit; color:var(--fg); background:var(--panel); border:1px solid var(--line); border-radius:12px; padding:14px 0; font-size:18px; font-weight:700; }
  #go { background:var(--accent); border-color:var(--accent); }
  #stop { background:var(--red); border-color:var(--red); }
  label { display:flex; align-items:center; gap:8px; margin:6px 0; flex-wrap:wrap; }
  input[type=range] { flex:1; min-width:140px; }
  input[type=number] { width:80px; font:inherit; background:var(--bg); color:var(--fg); border:1px solid var(--line); border-radius:8px; padding:4px 6px; }
  .small { padding:6px 12px; font-size:14px; font-weight:600; white-space:nowrap; }
  .row { display:flex; gap:8px; margin-top:6px; flex-wrap:wrap; }
  .tw { overflow-x:auto; }
  table { width:100%; border-collapse:collapse; font-size:14px; font-variant-numeric:tabular-nums; }
  th, td { padding:5px 6px; text-align:right; border-bottom:1px solid var(--line); white-space:nowrap; }
  th { color:var(--muted); font-weight:600; }
  td.ok { color:#86efac; } td.ng { color:#fca5a5; }
  .muted { color:var(--muted); font-size:13px; }
</style>
</head>
<body>
<header><b id="name">撞牆前停車</b><span class="pill" id="conn">連線中…</span><span class="sp"></span><span class="pill" id="ver"></span><a class="pill" href="/update">更新程式</a></header>
<div class="card">
  <div class="muted">前方距離</div>
  <div id="dist">--</div>
  <div id="state">--</div>
  <div id="msg"></div>
</div>
<div class="btns"><button id="go" type="button">開始</button><button id="stop" type="button">急停</button></div>
<div class="card" style="margin-top:12px">
  <label>直走速度 <input type="range" id="spd" min="0" max="255"><b id="spdv"></b></label>
  <label>停車距離 <input type="number" id="stopcm" min="15" max="60"> cm <span class="muted" id="trig"></span></label>
  <div class="row"><button class="small" id="apply" type="button">套用</button><button class="small" id="save" type="button">存進車子</button><button class="small" id="rcoast" type="button">重設滑行補償</button></div>
</div>
<div class="card">
  <div style="display:flex;align-items:baseline"><b>最近 10 次</b><span class="sp"></span><span id="okc" class="muted"></span></div>
  <div class="tw"><table><thead><tr><th>#</th><th>觸發</th><th>停在</th><th>滑行</th><th>最快</th><th>判定</th></tr></thead><tbody id="rows"></tbody></table></div>
  <p class="muted">單位 cm、最快＝cm/s。停在「停車距離 ±5 cm」內算合格。滑行＝觸發到停住又多走的距離，程式會自動提早觸發來補。</p>
</div>
<p class="muted">第一次先把車子架高（輪子離地）試，確認輪子往前轉、急停有效。空白鍵＝急停。</p>
<script>
(function () {
  "use strict";
  var $ = function (id) { return document.getElementById(id); };
  var fails = 0, edited = false, ST = { idle: "待機", count: "倒數中…", run: "直走中", settle: "停車中，等停穩量距離" };
  function conn(t, c) { var e = $("conn"); e.textContent = t; e.className = "pill" + (c ? " " + c : ""); }
  function cm(mm) { return mm > 0 ? (mm / 10).toFixed(1) : "--"; }
  function req(u) { return fetch(u, { cache: "no-store" }).then(function (r) { return r.json(); }).then(show); }
  function show(j) {
    fails = 0; conn("已連線", "ok");
    $("ver").textContent = "v" + j.v; $("name").textContent = j.n + " 撞牆前停車";
    $("dist").textContent = cm(j.d) + " cm";
    $("state").textContent = ST[j.st] + (j.st === "count" ? " " + j.cd + " 秒" : "") + (j.st === "run" ? "（速度 " + j.pwm + "）" : "");
    $("msg").textContent = j.msg;
    if (!edited) { $("spd").min = j.min; $("spd").value = j.spd; $("spdv").textContent = j.spd; $("stopcm").value = j.stop; }
    $("trig").textContent = "（觸發點 " + cm(j.stop * 10 + j.coast) + " cm＝停車距離＋滑行補償 " + cm(j.coast) + "）";
    var h = "", ok = 0;
    j.runs.forEach(function (r) {
      var good = r[2] > 0 && Math.abs(r[2] - j.stop * 10) <= 50; if (good) ok++;
      h += "<tr><td>" + r[0] + "</td><td>" + cm(r[1]) + "</td><td>" + cm(r[2]) + "</td><td>" + (r[2] > 0 ? ((r[1] - r[2]) / 10).toFixed(1) : "--") +
           "</td><td>" + (r[3] / 10).toFixed(0) + "</td><td class=" + (good ? "ok>合格" : "ng>不合格") + "</td></tr>";
    });
    $("rows").innerHTML = h || "<tr><td colspan=6 style='text-align:center' class=muted>還沒有紀錄</td></tr>";
    $("okc").textContent = j.runs.length ? "合格 " + ok + "／" + j.runs.length : "";
  }
  function poll() {
    req("/status").catch(function () { if (++fails > 2) conn("沒有連線", "bad"); }).then(function () { setTimeout(poll, 300); });
  }
  $("go").addEventListener("click", function () { req("/go"); });
  $("stop").addEventListener("click", function () { req("/stop"); });
  $("spd").addEventListener("input", function () { edited = true; $("spdv").textContent = this.value; });
  $("stopcm").addEventListener("input", function () { edited = true; });
  $("apply").addEventListener("click", function () { edited = false; req("/set?spd=" + $("spd").value + "&stop=" + $("stopcm").value); });
  $("save").addEventListener("click", function () { edited = false; req("/set?spd=" + $("spd").value + "&stop=" + $("stopcm").value + "&save=1"); });
  $("rcoast").addEventListener("click", function () { req("/set?coast=3"); });
  addEventListener("keydown", function (e) { if (e.code === "Space") { e.preventDefault(); req("/stop"); } });
  poll();
})();
</script>
</body>
</html>
)rawliteral";

void sendStatus() {
  String s;
  s.reserve(700);
  s = "{\"n\":\"";
  for (const char *c = apSsid; *c; c++) if (*c != '"' && *c != '\\' && (uint8_t)*c >= 0x20) s += *c;
  unsigned long cd = st == ST_COUNT ? (COUNTDOWN_MS - min(COUNTDOWN_MS, millis() - stMs) + 999) / 1000 : 0;
  s += "\",\"v\":\"" + String(FW_VERSION) + "\",\"st\":\"" + ST_NAME[st] + "\",\"cd\":" + String(cd) +
       ",\"d\":" + String(dMm) + ",\"stop\":" + String(stopCm) + ",\"coast\":" + String(coastMm) +
       ",\"spd\":" + String(runSpd) + ",\"min\":" + String(minSpd) + ",\"pwm\":" + String(ledcRead(PIN_PWM1)) +
       ",\"msg\":\"" + msgZh + "\",\"runs\":[";
  // 最新的在最前面：[編號, 觸發mm, 停住mm, 最快mm/s]
  for (uint8_t k = 0; k < histLen; k++) {
    uint8_t i = histLen - 1 - k;
    if (k) s += ',';
    s += "[" + String(runCount - k) + "," + String(hist[i].trig) + "," + String(hist[i].fin) + "," + String(hist[i].v) + "]";
  }
  s += "]}";
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", s);
}

void netBegin() {
  if (!WIFI_OTA) return;
  WiFi.mode(WIFI_AP);
  WiFi.softAP(apSsid, apPass, AP_CHANNEL);
  WiFi.setSleep(false);
  ArduinoOTA.setHostname(apHost);
  ArduinoOTA.setPassword(OTA_PASS);
  ArduinoOTA.onEnd([]() { Serial.println("更新完成，重新開機"); });
  ArduinoOTA.onError([](ota_error_t e) { Serial.printf("無線更新失敗（錯誤 %u）\n", (unsigned)e); updating = false; });
  ArduinoOTA.begin();
  MDNS.addService("http", "tcp", 80);
  server.on("/", []() { server.send_P(200, "text/html; charset=utf-8", PAGE, sizeof(PAGE) - 1); });
  server.on("/status", sendStatus);
  server.on("/go", []() { startCountdown(); sendStatus(); });
  server.on("/stop", []() {
    if (st == ST_IDLE) motorStop();
    else abortRun("STOP (phone)", "手機急停");
    sendStatus();
  });
  server.on("/set", []() {
    if (st == ST_IDLE) {          // 跑的時候不改
      if (server.hasArg("spd"))  runSpd = constrain(server.arg("spd").toInt(), (int)minSpd, 255);
      if (server.hasArg("stop")) stopCm = constrain(server.arg("stop").toInt(), 15, 60);
      if (server.hasArg("coast")) coastMm = constrain(server.arg("coast").toInt() * 10, 0, 200);
      if (server.hasArg("save")) { cfgSave(); setMsg("saved", "已存進車子（NVS）"); }
      else setMsg("set", "已套用（沒有存，關電後還原）");
    } else {
      setMsg("busy", "跑的時候不能改設定");
    }
    sendStatus();
  });
  httpUpdater.setup(&server, "/update", OTA_USER, OTA_PASS);
  Update.onProgress(otaProgress);
  server.begin();
  netOn = true;
  Serial.printf("Wi-Fi 熱點 %s（密碼 %s）：控制頁 http://192.168.4.1；無線更新 /update（帳號 %s）\n", apSsid, apPass, OTA_USER);
}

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

// ---------- BOOT 鍵、序列埠 ----------
void buttonPoll() {
  static bool down = false;
  static unsigned long edgeMs = 0;
  bool now = digitalRead(PIN_BOOT) == LOW;
  if (now != down && millis() - edgeMs > 30) {
    edgeMs = millis();
    down = now;
    if (down) {                          // 按下就反應（急停要快）
      if (st == ST_IDLE) startCountdown();
      else abortRun(st == ST_COUNT ? "cancelled" : "STOP (BOOT)", st == ST_COUNT ? "取消出發" : "BOOT 急停");
    }
  }
}

void printCfg() {
  Serial.printf("@cfg {\"fw\":\"%s\",\"stage\":3,\"stop\":%d,\"spd\":%d,\"coast\":%d,\"minSpd\":%u,\"gear1\":%u,\"motorRev\":%d,\"center\":%d,\"sonarC\":%d,\"sonarDir\":%d}\n",
                FW_VERSION, stopCm, runSpd, coastMm, minSpd, gear1, motorRev ? 1 : 0, steerCenter, sonarCenter, sonarDir);
}

void handleCommand(char *line) {
  char *cmd = strtok(line, " ");
  char *a1 = strtok(nullptr, " ");
  char *a2 = strtok(nullptr, " ");
  if (!cmd) return;
  if (!strcmp(cmd, "@get")) {
    printCfg();
  } else if (!strcmp(cmd, "@go")) {
    startCountdown();
    Serial.println("@ok go");
  } else if (!strcmp(cmd, "@stop")) {
    abortRun("STOP (serial)", "序列埠急停");
    motorStop();
    Serial.println("@ok stop");
  } else if (!strcmp(cmd, "@set") && a1 && a2) {
    if (st != ST_IDLE) { Serial.println("@err busy"); return; }
    int v = atoi(a2);
    if (!strcmp(a1, "stop")) {
      if (v < 15 || v > 60) { Serial.println("@err stop 15-60"); return; }
      stopCm = v;
    } else if (!strcmp(a1, "spd")) {
      if (v < minSpd || v > 255) { Serial.printf("@err spd %u-255\n", minSpd); return; }
      runSpd = v;
    } else if (!strcmp(a1, "coast")) {
      if (v < 0 || v > 20) { Serial.println("@err coast 0-20"); return; }
      coastMm = v * 10;
    } else if (!strcmp(a1, "sonarC")) {
      if (v < 60 || v > 120) { Serial.println("@err sonarC 60-120"); return; }
      sonarCenter = v;
      servoWrite10(PIN_TURRET, sonarCenter * 10);
    } else if (!strcmp(a1, "sonarDir")) {
      if (v != 1 && v != -1) { Serial.println("@err sonarDir 1/-1"); return; }
      sonarDir = v;
    } else {
      Serial.printf("@err %s unknown key\n", a1);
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

void waitMs(unsigned long ms) {
  unsigned long t0 = millis();
  do {
    netPoll();
    if (updating) return;
    buttonPoll();
    serialPoll();
    oledTick();
    delay(1);
  } while (millis() - t0 < ms);
}

// ---------- HC-SR04 ----------
unsigned long lastPingMs = 0;

int pingMm() {
  unsigned long gap = millis() - lastPingMs;
  if (gap < PING_GAP_MS) waitMs(PING_GAP_MS - gap);
  lastPingMs = millis();
  if (digitalRead(PIN_ECHO) == HIGH) return -1;
  digitalWrite(PIN_TRIG, LOW);
  delayMicroseconds(4);
  digitalWrite(PIN_TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(PIN_TRIG, LOW);
  unsigned long us = pulseIn(PIN_ECHO, HIGH, ECHO_TIMEOUT_US);
  int mm = us ? (int)(us * SOUND_MPS / 2000UL) : -1;
  return (mm < MIN_MM || mm > MAX_MM) ? -1 : mm;
}

int medianInt(int *v, uint8_t n) {
  for (uint8_t i = 1; i < n; i++)
    for (uint8_t j = i; j > 0 && v[j - 1] > v[j]; j--) { int t = v[j]; v[j] = v[j - 1]; v[j - 1] = t; }
  return v[n / 2];
}

// 停穩後量 5 次取中位數（有效次數不到 3 次回傳 -1）
int measureFinal() {
  int v[5];
  uint8_t k = 0;
  for (uint8_t i = 0; i < 5; i++) {
    int mm = pingMm();
    if (updating) return -1;
    if (mm > 0) v[k++] = mm;
  }
  return k >= 3 ? medianInt(v, k) : -1;
}

// ---------- 每次測距後推進狀態 ----------
void stepState(int mm) {
  unsigned long now = millis();
  switch (st) {
    case ST_IDLE:
      break;

    case ST_COUNT:
      if (now - stMs < COUNTDOWN_MS) break;
      if (mm > 0 && mm <= triggerMm() + 50) {
        st = ST_IDLE;
        setMsg("too close, move back", "離牆太近，先把車子往後放再開始");
        break;
      }
      servoWrite10(PIN_STEER, steerCenter);
      st = ST_RUN;
      stMs = now;
      prevMm = mm;
      prevMs = now;
      maxV = 0;
      slowed = false;
      trigMm = -1;
      motorRun(1, runSpd);
      setMsg("running", "出發：直走中");
      break;

    case ST_RUN:
      if (now - stMs > RUN_MAX_MS) {
        abortRun("timeout", "跑了 10 秒還沒遇到牆，自動停車（太慢就把速度調高）");
        break;
      }
      if (mm <= 0) break;                       // 沒有回音：當作前面還很空
      if (prevMm > 0 && now > prevMs) {
        int v = (long)(prevMm - mm) * 1000 / (long)(now - prevMs);
        if (v > maxV && v < 3000) maxV = v;     // 超過 3 m/s 當作雜訊
      }
      // 停車：這次和上一次都接近觸發點（避免單次雜訊誤停）
      if (mm < triggerMm() && prevMm > 0 && prevMm < triggerMm() + 150) {
        stopNow(mm);
        break;
      }
      if (!slowed && mm < triggerMm() + SLOW_EXTRA_MM) {   // 接近了：減速
        slowed = true;
        uint8_t slow = max<int>(minSpd + 15, runSpd * SLOW_PCT / 100);
        if (slow < runSpd) motorRun(1, slow);
      }
      prevMm = mm;
      prevMs = now;
      break;

    case ST_SETTLE: {
      if (now - stMs < SETTLE_MS) break;
      int fin = measureFinal();
      if (updating) return;
      dMm = fin;
      RunRec r = { (int16_t)trigMm, (int16_t)fin, (int16_t)maxV };
      if (histLen == HIST_N) { memmove(hist, hist + 1, sizeof(RunRec) * (HIST_N - 1)); histLen--; }
      hist[histLen++] = r;
      runCount++;
      char en[48], zh[96], a[12], b[12];
      if (fin > 0) {
        int over = trigMm - fin;                          // 觸發後又滑了多遠
        coastMm = constrain((coastMm + over) / 2, 0, 200); // 和舊值平均：慢慢收斂
        snprintf(en, sizeof(en), "#%lu stop %s %s", (unsigned long)runCount, cmStr(fin, a, sizeof(a)), runOk(fin) ? "OK" : "NG");
        snprintf(zh, sizeof(zh), "第 %lu 次：停在 %s cm（觸發 %s cm）%s；滑行補償改成 %d.%d cm",
                 (unsigned long)runCount, cmStr(fin, a, sizeof(a)), cmStr(trigMm, b, sizeof(b)),
                 runOk(fin) ? "合格" : "不合格", coastMm / 10, coastMm % 10);
      } else {
        snprintf(en, sizeof(en), "#%lu stop: no echo", (unsigned long)runCount);
        snprintf(zh, sizeof(zh), "第 %lu 次：停住了，但量不到距離", (unsigned long)runCount);
      }
      st = ST_IDLE;
      setMsg(en, zh);
      Serial.printf("  最快接近速度 %d cm/s；最近 %u 次合格 %u 次\n", maxV / 10, histLen, okCount());
      break;
    }
  }
}

// ---------- 主程式 ----------
void setup() {
  pinMode(PIN_PWM1, OUTPUT);
  digitalWrite(PIN_PWM1, LOW);
  pinMode(PIN_DIR1, OUTPUT);
  pinMode(PIN_AIN2, OUTPUT);
  digitalWrite(PIN_AIN2, LOW);
  digitalWrite(PIN_DIR1, LOW);
  pinMode(PIN_TRIG, OUTPUT);
  digitalWrite(PIN_TRIG, LOW);
  pinMode(PIN_ECHO, INPUT);
  pinMode(PIN_BOOT, INPUT_PULLUP);

  Serial.begin(115200);
  delay(200);
  Serial.printf("\n%s  v%s\n", FW_NAME, FW_VERSION);

  cfgLoad();
  ledcAttach(PIN_PWM1, MOTOR_FREQ, MOTOR_BITS);
  motorStop();
  ledcAttach(PIN_STEER, SERVO_FREQ, SERVO_BITS);
  ledcAttach(PIN_TURRET, SERVO_FREQ, SERVO_BITS);
  servoWrite10(PIN_STEER, steerCenter);
  servoWrite10(PIN_TURRET, constrain(sonarCenter, TURRET_MIN, TURRET_MAX) * 10);   // 轉台朝正前方
  printCfg();
  Serial.printf("停在 %d cm（觸發點＝停車距離＋滑行補償 %d.%d cm）；速度 %d；按 BOOT 開始\n",
                stopCm, coastMm / 10, coastMm % 10, runSpd);

  oledBegin();
  netBegin();
}

void loop() {
  netPoll();
  if (updating) return;
  buttonPoll();
  serialPoll();
  oledTick();
  int mm = pingMm();
  if (updating) return;
  if (st != ST_SETTLE) dMm = mm;
  stepState(mm);
}
