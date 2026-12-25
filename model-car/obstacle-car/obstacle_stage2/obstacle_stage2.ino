/*
  超音波避障車 第 2 階段：迷你雷達（ESP32）
  ---------------------------------------------------------------
  轉台從 20° 到 160°（90＝正前方，左右各 70°）每 5° 測一次距離，來回一趟約 2 秒，
  OLED 畫成扇形雷達圖；手機連上車子熱點開 http://192.168.4.1 可以看大張的雷達圖。
  HC-SR04 的波束本身約 ±15°，所以實際看得到的範圍將近 180°。
  這支程式一樣「不動馬達」，放桌上或地上測。

  OLED 畫面
    標題列左邊：量程（0.5m／1m／2m）；右邊：最近的障礙物距離與方向（例如 34cm L40）
    兩條弧線：量程的一半與量程；點＝測到的位置；距離差不多的相鄰點連成線（牆面）
    虛線＝轉台目前的方向
  BOOT 鍵（GPIO0）
    按一下 ：換量程 0.5 m → 1 m → 2 m
    長按 2 秒：暫停／繼續掃描（暫停時畫面停住，方便看清楚）

  序列埠（115200）：每掃完一趟印一行（每 5° 一個距離，cm；-- ＝沒有回音）
    @get                 讀目前設定
    @range 50／100／200   換量程（cm）
    @pause               暫停／繼續
    @set sonarC 度        轉台正前方的伺服角度（60～120）
    @set sonarDir 1／-1   1＝角度變大往左
    @save                把 sonarC、sonarDir 存進 NVS（和第 1 階段、客製化燒錄頁同一個 "car" 區）

  手機網頁（車子的熱點）
    http://192.168.4.1/        雷達圖（每 0.25 秒更新），可切量程
    http://192.168.4.1/scan    掃描資料 JSON
    http://192.168.4.1/update  無線更新程式（帳號 admin、密碼 OTA_PASS）

  硬體與第 1 階段相同（腳位見避障車規劃頁）
  需要：開發板套件「esp32」3.x、程式庫「U8g2」、Partition Scheme 選「Minimal SPIFFS」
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

const char *FW_NAME    = "超音波避障車 第 2 階段：迷你雷達";
const char *FW_VERSION = "0.3";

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
const uint8_t PIN_STEER  = 27;
const uint8_t PIN_TURRET = 21;
const uint8_t PIN_TRIG   = 22;
const uint8_t PIN_ECHO   = 23;
const uint8_t PIN_BOOT   = 0;
const uint8_t PIN_SDA    = 16;
const uint8_t PIN_SCL    = 4;

// ---------- 伺服 ----------
const uint32_t SERVO_FREQ   = 50;
const uint8_t  SERVO_BITS   = 16;
const uint16_t SERVO_MIN_US = 500;
const uint16_t SERVO_MAX_US = 2400;
const int TURRET_MIN = 15;   // 轉台伺服角度下限（度）
const int TURRET_MAX = 165;  // 轉台伺服角度上限（度）

// ---------- 掃描 ----------
const int SWEEP_FROM = 20;   // 掃描起點（邏輯角度，90＝正前方）
const int SWEEP_TO   = 160;  // 掃描終點
const int SWEEP_STEP = 5;    // 每步幾度
const uint8_t SCAN_N = (SWEEP_TO - SWEEP_FROM) / SWEEP_STEP + 1;   // 29 個點
const unsigned long STEP_SETTLE_MS  = 35;    // 每轉一步等這麼久才測（5° 約 10 ms 到位，再等晃動停）
const unsigned long START_SETTLE_MS = 500;   // 開機第一次轉到起點
const unsigned long PING_GAP_MS     = 60;    // 兩次測距至少隔這麼久
const unsigned long ECHO_TIMEOUT_US = 30000;
const uint16_t SOUND_MPS = 346;
const int MIN_MM = 20;
const int MAX_MM = 4000;
const int LINK_MM = 150;              // 相鄰兩點距離差小於 15 cm 就連成線（看起來像同一面牆）
const int RANGES_CM[] = { 50, 100, 200 };
const uint8_t RANGE_N = sizeof(RANGES_CM) / sizeof(RANGES_CM[0]);

// ---------- 其他 ----------
const unsigned long LONG_PRESS_MS = 2000;
const unsigned long OLED_MS       = 80;

// ---------- 設定（NVS "car" 區） ----------
Preferences prefs;
int    steerCenter = 900;
int    sonarCenter = 90;
int8_t sonarDir    = 1;

void cfgLoad() {
  if (prefs.begin("car", true)) {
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

// ---------- 狀態 ----------
int  scanMm[SCAN_N];          // 各角度最近一次的距離（mm），-1＝沒有回音
int8_t scanIdx = 0;           // 目前（剛測完）的點
int8_t scanStep = 1;          // 1＝往角度大的方向掃，-1＝往小
uint8_t rangeIdx = 1;         // 量程：預設 1 m
bool paused = false;
uint32_t passCount = 0;       // 掃完幾趟

int scanAngle(uint8_t i) { return SWEEP_FROM + i * SWEEP_STEP; }

// 邏輯角度 → "L40"、"R25"、"F"
const char *sideName(int a, char *buf, size_t n) {
  if (a == 90) snprintf(buf, n, "F");
  else snprintf(buf, n, "%s%d", ((a > 90) == (sonarDir > 0)) ? "L" : "R", abs(a - 90));
  return buf;
}

// 最近的障礙物：回傳點的編號，沒有任何回音回傳 -1
int nearestIdx() {
  int best = -1;
  for (uint8_t i = 0; i < SCAN_N; i++)
    if (scanMm[i] > 0 && (best < 0 || scanMm[i] < scanMm[best])) best = i;
  return best;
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
  Serial.println("沒有找到 OLED（手機網頁也能看雷達圖）");
}

void oledTitle(const char *title, const char *tag) {
  oled.setFont(u8g2_font_6x10_tf);
  oled.drawBox(0, 0, 128, 11);
  oled.setDrawColor(0);
  oled.drawStr(2, 9, title);
  oled.drawStr(126 - oled.getStrWidth(tag), 9, tag);
  oled.setDrawColor(1);
}

// 邏輯角度 → 螢幕上的方向（數學角度：0＝右、90＝上、180＝左）
float screenRad(int a) {
  return (sonarDir > 0 ? a : 180 - a) * PI / 180.0f;
}

void drawRadar() {
  if (!oledOk) return;
  const int ox = 64, oy = 63, R = 51;
  const long rangeMm = RANGES_CM[rangeIdx] * 10L;
  char t[24], g[24], s[8];

  oled.clearBuffer();
  if (RANGES_CM[rangeIdx] % 100) snprintf(t, sizeof(t), "%s %d.%dm", paused ? "PAUSE" : "RADAR", RANGES_CM[rangeIdx] / 100, RANGES_CM[rangeIdx] % 100 / 10);
  else snprintf(t, sizeof(t), "%s %dm", paused ? "PAUSE" : "RADAR", RANGES_CM[rangeIdx] / 100);
  int n = nearestIdx();
  if (n < 0) snprintf(g, sizeof(g), "clear");
  else snprintf(g, sizeof(g), "%dcm %s", (scanMm[n] + 5) / 10, sideName(scanAngle(n), s, sizeof(s)));
  oledTitle(t, g);

  oled.drawCircle(ox, oy, R, U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_UPPER_RIGHT);
  for (int k = 0; k < 180; k += 6) {                 // 量程一半：點狀弧線
    float r = k * PI / 180.0f;
    oled.drawPixel(ox + (R / 2) * cosf(r), oy - (R / 2) * sinf(r));
  }
  oled.drawBox(ox - 1, oy - 2, 3, 3);                // 車子

  int px = 0, py = 0, pmm = -1;
  for (uint8_t i = 0; i < SCAN_N; i++) {
    int mm = scanMm[i];
    bool in = mm > 0 && mm <= rangeMm;
    if (in) {
      float rad = screenRad(scanAngle(i));
      int r = mm * R / rangeMm;
      int x = ox + r * cosf(rad), y = oy - r * sinf(rad);
      oled.drawBox(x - 1, y - 1, 2, 2);
      if (pmm > 0 && abs(mm - pmm) < LINK_MM) oled.drawLine(px, py, x, y);
      px = x; py = y; pmm = mm;
    } else {
      pmm = -1;
    }
  }

  float b = screenRad(scanAngle(scanIdx));            // 轉台目前方向：虛線
  for (int r = 6; r <= R; r += 4) oled.drawPixel(ox + r * cosf(b), oy - r * sinf(b));

  oled.setFont(u8g2_font_5x7_tf);                     // screenRad 已經把車子左邊畫在螢幕左邊
  oled.drawStr(0, 63, "L");
  oled.drawStr(123, 63, "R");
  oled.sendBuffer();
}

void oledTick() {
  if (!oledOk || millis() - oledLastMs < OLED_MS) return;
  oledLastMs = millis();
  drawRadar();
}

// ---------- 手機雷達頁 ----------
const char PAGE[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="zh-Hant">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">
<title>迷你雷達</title>
<style>
  :root { --bg:#0b1220; --panel:#131f2e; --line:#26364a; --fg:#e2e8f0; --muted:#94a3b8; --accent:#3b82f6; }
  * { box-sizing:border-box; }
  body { margin:0; background:var(--bg); color:var(--fg); font-family:system-ui,-apple-system,"Noto Sans TC","Microsoft JhengHei",sans-serif; padding:12px 16px; }
  header { display:flex; flex-wrap:wrap; gap:8px; align-items:center; margin-bottom:10px; }
  header b { font-size:18px; }
  .pill { padding:3px 10px; border-radius:999px; border:1px solid var(--line); background:var(--panel); color:var(--muted); font-size:13px; }
  .pill.ok { color:#86efac; border-color:rgba(34,197,94,.5); }
  .pill.bad { color:#fca5a5; border-color:rgba(239,68,68,.5); }
  .sp { flex:1; }
  a { color:#93c5fd; }
  #wrap { background:var(--panel); border:1px solid var(--line); border-radius:14px; padding:8px; max-width:760px; }
  canvas { display:block; width:100%; height:auto; }
  .bar { display:flex; gap:8px; flex-wrap:wrap; margin:10px 0; align-items:center; }
  button { font:inherit; color:var(--fg); background:var(--panel); border:1px solid var(--line); border-radius:10px; padding:8px 14px; }
  button.on { background:var(--accent); border-color:var(--accent); }
  #near { font-size:20px; font-weight:700; }
  .muted { color:var(--muted); font-size:13px; }
</style>
</head>
<body>
<header><b id="name">迷你雷達</b><span class="pill" id="conn">連線中…</span><span class="sp"></span><span class="pill" id="ver"></span><a class="pill" href="/update">更新程式</a></header>
<div class="bar"><span id="near">--</span><span class="sp"></span><span class="muted">量程</span><span id="ranges"></span></div>
<div id="wrap"><canvas id="cv" width="760" height="420"></canvas></div>
<p class="muted">點＝測到的位置，顏色：紅 &lt; 25 cm、橘 &lt; 50 cm、綠更遠；相鄰點距離差 &lt; 15 cm 連成線（牆面）。藍色虛線＝轉台目前方向。車上 BOOT 長按 2 秒可暫停。</p>
<script>
(function () {
  "use strict";
  var RANGES = [50, 100, 200, 300], range = 100, last = null, fails = 0;
  var cv = document.getElementById("cv"), cx = cv.getContext("2d");
  var rb = document.getElementById("ranges");
  RANGES.forEach(function (r) {
    var b = document.createElement("button"); b.type = "button"; b.textContent = (r / 100) + " m";
    b.addEventListener("click", function () { range = r; mark(); draw(); }); b.dataset.r = r; rb.appendChild(b);
  });
  function mark() { for (var i = 0; i < rb.children.length; i++) rb.children[i].classList.toggle("on", +rb.children[i].dataset.r === range); }
  function conn(t, c) { var e = document.getElementById("conn"); e.textContent = t; e.className = "pill" + (c ? " " + c : ""); }
  function side(a, dir) { if (a === 90) return "正前方"; return (((a > 90) === (dir > 0)) ? "左 " : "右 ") + Math.abs(a - 90) + "°"; }
  function th(a, dir) { return (dir > 0 ? a : 180 - a) * Math.PI / 180; }
  function draw() {
    var W = cv.width, H = cv.height, ox = W / 2, oy = H - 24, R = Math.min(ox - 24, oy - 16);
    var fs = Math.max(11, Math.round(W / 50));
    cx.clearRect(0, 0, W, H);
    cx.lineWidth = 1; cx.strokeStyle = "#26364a"; cx.fillStyle = "#64748b"; cx.font = fs + "px system-ui"; cx.textAlign = "center";
    for (var k = 1; k <= 4; k++) {                    // 量程刻度：寫在底線下方，不擋資料點
      cx.beginPath(); cx.arc(ox, oy, R * k / 4, Math.PI, 2 * Math.PI); cx.stroke();
      cx.fillText(String(range * k / 4), ox + R * k / 4, oy + fs + 4);
    }
    cx.fillText("cm", ox, oy + fs + 4);
    for (var a = 0; a <= 180; a += 30) { cx.beginPath(); cx.moveTo(ox, oy); cx.lineTo(ox + R * Math.cos(a * Math.PI / 180), oy - R * Math.sin(a * Math.PI / 180)); cx.stroke(); }
    cx.fillStyle = "#94a3b8"; cx.font = "bold " + (fs + 2) + "px system-ui"; cx.textAlign = "left"; cx.fillText("左", 2, fs + 4);
    cx.textAlign = "right"; cx.fillText("右", W - 2, fs + 4); cx.textAlign = "left";
    cx.fillStyle = "#e2e8f0"; cx.fillRect(ox - 6, oy - 4, 12, 10);
    if (!last) return;
    var d = last.d, dir = last.dir, pts = [];
    for (var i = 0; i < d.length; i++) {
      var ang = last.f + i * last.s, mm = d[i];
      if (mm > 0 && mm <= range * 10) { var t = th(ang, dir), r = mm / (range * 10) * R; pts.push({ x: ox + r * Math.cos(t), y: oy - r * Math.sin(t), mm: mm, i: i }); }
      else pts.push(null);
    }
    cx.lineWidth = 2; cx.strokeStyle = "#cbd5e1";
    for (var j = 1; j < pts.length; j++) {
      if (pts[j] && pts[j - 1] && Math.abs(pts[j].mm - pts[j - 1].mm) < 150) { cx.beginPath(); cx.moveTo(pts[j - 1].x, pts[j - 1].y); cx.lineTo(pts[j].x, pts[j].y); cx.stroke(); }
    }
    pts.forEach(function (p) { if (!p) return; cx.fillStyle = p.mm < 250 ? "#ef4444" : p.mm < 500 ? "#f59e0b" : "#22c55e"; cx.beginPath(); cx.arc(p.x, p.y, 4, 0, 2 * Math.PI); cx.fill(); });
    var b = th(last.f + last.i * last.s, dir);
    cx.setLineDash([6, 6]); cx.strokeStyle = "#3b82f6"; cx.lineWidth = 2;
    cx.beginPath(); cx.moveTo(ox, oy); cx.lineTo(ox + R * Math.cos(b), oy - R * Math.sin(b)); cx.stroke(); cx.setLineDash([]);
    var n = -1; for (var q = 0; q < d.length; q++) if (d[q] > 0 && (n < 0 || d[q] < d[n])) n = q;
    document.getElementById("near").textContent = n < 0 ? "前方都沒有回音" : "最近 " + (d[n] / 10).toFixed(1) + " cm（" + side(last.f + n * last.s, dir) + "）" + (last.p ? "．暫停中" : "");
  }
  function poll() {
    fetch("/scan", { cache: "no-store" }).then(function (r) { return r.json(); }).then(function (j) {
      last = j; fails = 0; conn("已連線", "ok");
      document.getElementById("ver").textContent = "v" + j.v; document.getElementById("name").textContent = j.n + " 迷你雷達";
      if (!poll.init) { poll.init = true; range = j.r; mark(); }
      draw();
    }).catch(function () { if (++fails > 2) conn("沒有連線", "bad"); }).then(function () { setTimeout(poll, 250); });
  }
  function fit() { var w = Math.min(760, document.getElementById("wrap").clientWidth - 16); var dpr = window.devicePixelRatio || 1; cv.width = w * dpr; cv.height = (w * 0.55) * dpr; cv.style.height = (w * 0.55) + "px"; cx.setTransform(1, 0, 0, 1, 0, 0); draw(); }
  addEventListener("resize", fit);
  mark(); fit(); poll();
})();
</script>
</body>
</html>
)rawliteral";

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
    digitalWrite(PIN_PWM1, LOW);
    Serial.println("開始無線更新");
  }
  otaLastMs = millis();
  int pct = total ? done * 100 / total : 0;
  if (pct >= shownPct + 2 || (pct == 100 && shownPct != 100)) {
    shownPct = pct;
    oledProgress(pct);
  }
}

// /scan：{"n":車名,"v":版本,"f":起點,"s":步距,"dir":左右,"i":目前點,"p":暫停,"r":量程cm,"d":[mm…]}
void sendScan() {
  String s;
  s.reserve(320);
  s = "{\"n\":\"";
  for (const char *c = apSsid; *c; c++) if (*c != '"' && *c != '\\' && (uint8_t)*c >= 0x20) s += *c;
  // int8_t 要轉 int，不然 String 會把它當成一個字元
  s += "\",\"v\":\"" + String(FW_VERSION) + "\",\"f\":" + SWEEP_FROM + ",\"s\":" + SWEEP_STEP + ",\"dir\":" + (int)sonarDir +
       ",\"i\":" + (int)scanIdx + ",\"p\":" + (paused ? 1 : 0) + ",\"r\":" + RANGES_CM[rangeIdx] + ",\"d\":[";
  for (uint8_t i = 0; i < SCAN_N; i++) { if (i) s += ','; s += scanMm[i]; }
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
  server.on("/scan", sendScan);
  httpUpdater.setup(&server, "/update", OTA_USER, OTA_PASS);
  Update.onProgress(otaProgress);
  server.begin();
  netOn = true;
  Serial.printf("Wi-Fi 熱點 %s（密碼 %s）：雷達圖 http://192.168.4.1；無線更新 /update（帳號 %s）；IDE 網路連接埠 %s\n",
                apSsid, apPass, OTA_USER, apHost);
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

// ---------- 伺服 ----------
void servoWrite10(uint8_t pin, int deg10) {
  uint32_t us = map(constrain(deg10, 0, 1800), 0, 1800, SERVO_MIN_US, SERVO_MAX_US);
  ledcWrite(pin, us * ((1UL << SERVO_BITS) - 1) / 20000UL);
}

int turretAt = -1;

// 轉台轉到邏輯角度 a（90＝正前方），回傳要等多久才到位
unsigned long turretTo(int a) {
  int servo = constrain(sonarCenter + (a - 90), TURRET_MIN, TURRET_MAX);
  unsigned long wait = turretAt < 0 ? START_SETTLE_MS : STEP_SETTLE_MS + 2UL * abs(a - turretAt);
  if (a == turretAt) wait = 0;
  servoWrite10(PIN_TURRET, servo * 10);
  turretAt = a;
  return wait;
}

// ---------- BOOT 鍵、序列埠 ----------
void setRange(uint8_t i) {
  rangeIdx = i % RANGE_N;
  oledLastMs = 0;   // 馬上重畫
  Serial.printf("量程 %d cm\n", RANGES_CM[rangeIdx]);
}

void togglePause() {
  paused = !paused;
  oledLastMs = 0;
  Serial.println(paused ? "暫停掃描" : "繼續掃描");
}

void buttonPoll() {
  static bool down = false, longDone = false;
  static unsigned long downMs = 0, edgeMs = 0;
  bool now = digitalRead(PIN_BOOT) == LOW;
  if (now != down && millis() - edgeMs > 30) {
    edgeMs = millis();
    down = now;
    if (down) { downMs = millis(); longDone = false; }
    else if (!longDone) setRange(rangeIdx + 1);
  }
  if (down && !longDone && millis() - downMs >= LONG_PRESS_MS) {
    longDone = true;
    togglePause();
  }
}

void printCfg() {
  Serial.printf("@cfg {\"fw\":\"%s\",\"stage\":2,\"center\":%d,\"sonarC\":%d,\"sonarDir\":%d,\"range\":%d,\"paused\":%d}\n",
                FW_VERSION, steerCenter, sonarCenter, sonarDir, RANGES_CM[rangeIdx], paused ? 1 : 0);
}

void handleCommand(char *line) {
  char *cmd = strtok(line, " ");
  char *a1 = strtok(nullptr, " ");
  char *a2 = strtok(nullptr, " ");
  if (!cmd) return;
  if (!strcmp(cmd, "@get")) {
    printCfg();
  } else if (!strcmp(cmd, "@range")) {
    int r = a1 ? atoi(a1) : 0;
    for (uint8_t i = 0; i < RANGE_N; i++)
      if (RANGES_CM[i] == r) { setRange(i); Serial.printf("@ok range %d\n", r); return; }
    Serial.println("@err range 50/100/200");
  } else if (!strcmp(cmd, "@pause")) {
    togglePause();
    Serial.printf("@ok pause %d\n", paused ? 1 : 0);
  } else if (!strcmp(cmd, "@set") && a1 && a2) {
    int v = atoi(a2);
    if (!strcmp(a1, "sonarC")) {
      if (v < 60 || v > 120) { Serial.println("@err sonarC 60-120"); return; }
      sonarCenter = v;
      turretAt = -1;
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

// 等待時照常處理按鍵、序列埠、網頁、OLED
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

// 測一次，回傳 mm；-1＝沒有回音
int pingMm() {
  unsigned long gap = millis() - lastPingMs;
  if (gap < PING_GAP_MS) waitMs(PING_GAP_MS - gap);
  lastPingMs = millis();
  if (digitalRead(PIN_ECHO) == HIGH) return -1;   // 上一次的 Echo 還沒結束
  digitalWrite(PIN_TRIG, LOW);
  delayMicroseconds(4);
  digitalWrite(PIN_TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(PIN_TRIG, LOW);
  unsigned long us = pulseIn(PIN_ECHO, HIGH, ECHO_TIMEOUT_US);
  int mm = us ? (int)(us * SOUND_MPS / 2000UL) : -1;
  return (mm < MIN_MM || mm > MAX_MM) ? -1 : mm;
}

// ---------- 掃描一步 ----------
void radarStep() {
  waitMs(turretTo(scanAngle(scanIdx)));
  if (updating || paused) return;
  int mm = pingMm();
  if (mm < 0 && !updating) mm = pingMm();   // 沒回音再試一次
  if (updating) return;
  scanMm[scanIdx] = mm;

  bool end = (scanStep > 0 && scanIdx == SCAN_N - 1) || (scanStep < 0 && scanIdx == 0);
  if (end) {                                // 一趟掃完：印一行（角度由小到大）
    passCount++;
    char s[8];
    Serial.printf("#%lu", (unsigned long)passCount);
    for (uint8_t i = 0; i < SCAN_N; i++) {
      if (scanMm[i] > 0) Serial.printf(" %d", (scanMm[i] + 5) / 10);
      else Serial.print(" --");
    }
    int n = nearestIdx();
    if (n >= 0) Serial.printf("  | 最近 %d cm %s\n", (scanMm[n] + 5) / 10, sideName(scanAngle(n), s, sizeof(s)));
    else Serial.println("  | 都沒有回音");
    scanStep = -scanStep;
  }
  scanIdx += scanStep;
}

// ---------- 主程式 ----------
void setup() {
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
  for (uint8_t i = 0; i < SCAN_N; i++) scanMm[i] = -1;
  ledcAttach(PIN_STEER, SERVO_FREQ, SERVO_BITS);
  ledcAttach(PIN_TURRET, SERVO_FREQ, SERVO_BITS);
  servoWrite10(PIN_STEER, steerCenter);
  Serial.printf("轉台正前方 %d°；sonarDir=%d（%s）；掃描 %d～%d°，每 %d°\n", sonarCenter, sonarDir,
                sonarDir > 0 ? "角度變大往左" : "角度變大往右", SWEEP_FROM, SWEEP_TO, SWEEP_STEP);
  Serial.println("每趟一行：角度由小到大的距離（cm）；按 BOOT 換量程、長按暫停");

  oledBegin();
  netBegin();
}

void loop() {
  netPoll();
  if (updating) return;
  buttonPoll();
  serialPoll();
  oledTick();
  if (!paused) radarStep();
}
