/*
  模型車（ESP32 版）：Wi-Fi 網頁遙控－雙搖桿
  由「Wi-Fi 遙控程式產生器」產生：
  https://yoshiagent.github.io/MechanicalAI/autonomous/wifi-builder/
  ---------------------------------------------------------------
  ESP32 自己開一個 Wi-Fi 基地台，手機（或電腦）連上後用瀏覽器開
  http://192.168.4.1 就出現遙控頁，不必上網、不必裝 App。

  無線更新（OTA）：第一次用 USB 燒錄，之後改程式不必再接線
    1. Arduino IDE「草稿碼 → 匯出已編譯的二進位檔」，在草稿碼資料夾的 build 裡找到 .ino.bin。
    2. 手機或電腦連上車子的 Wi-Fi，瀏覽器開 http://192.168.4.1/update（遙控頁右上角「更新程式」），
       帳號 OTA_USER、密碼 OTA_PASS，選 .bin 按 Update，寫完會自動重新開機。
    3. 或在 Arduino IDE 的連接埠選網路連接埠「car01」直接上傳（密碼 OTA_PASS）。
    更新時車子自動停住；更新失敗或中斷，OTA_STALL_MS 後恢復遙控，原本的程式不受影響。

  遙控頁
    左邊直條    ：油門：往上推前進、往下拉倒車，推越多越快；放開回中間＝停
    右邊橫條    ：轉向：推越多彎越大，放開回正
    1～3        ：換速度檔（最高速 120／180／255）
    急停        ：馬上停車、方向盤回正；油門放回中間後才會再動
    電腦鍵盤    ：W／S 或 ↑／↓ 油門、A／D 或 ←／→ 轉向、空白鍵 急停、數字鍵 換檔
    更新程式    ：右上角連結開 http://192.168.4.1/update，上傳 .bin 就能無線更新（帳號 admin）；Arduino IDE 也能選網路連接埠 car01 直接上傳；更新時車子自動停住

  安全設計
    1. 手機每 0.1 秒送一次指令；超過 SIGNAL_TIMEOUT_MS 沒收到（手機關螢幕、
       切到別的 App、走太遠斷線）→ 馬達停、方向盤回正。
    2. 剛連線或按急停之後先「鎖住」，油門放回中間才解鎖，避免一連上就暴衝。
    3. 同一時間只讓一支手機控制；第二支會看到「另一支手機正在控制」。
    4. 前進、倒車切換時先停 REVERSE_PAUSE_MS，保護馬達與齒輪。

  硬體（和「S 形來回範例程式（ESP32 版）」相同，腳位見下方「腳位」）
    ESP32 DevKit（ESP32-WROOM-32，30 pin；燒錄時板子選 ESP32 Dev Module）
    雙向電位轉換板（LV＝3.3 V 側、HV＝5 V 側）：ESP32 3V3 → 3V3；5V → 5V；GND 相連
    PWM 雙馬達驅動模組（只用 M1，L9110），J3 邏輯電源接 5V
      D25（GPIO25）→ 轉換板 → PWM1  速度：0～255
      D26（GPIO26）→ 轉換板 → DIR1  方向：HIGH／LOW
      D33（GPIO33）→ 轉換板第 3 路 → TB6612 AIN2（換 TB6612 才要接；這時 D25→PWMA、D26→AIN1）
      D25 另接 2.2 kΩ 到 GND（下拉）：開機／燒錄時讓 PWM1 保持 LOW，馬達不會自己轉
    MG90S 伺服馬達（轉向）
      D27（GPIO27）→ 轉換板 → 訊號線（橘）；紅接 5V、棕接 GND
    ESP32 由 VIN 腳接 5V 供電，全部共地。
    OLED 顯示器（選用；0.96 吋 128×64，SSD1306，I2C）：沒接也能照常運作
      VCC → 3V3、GND → GND、SCL → D4（GPIO4）、SDA → RX2（GPIO16）
      OLED 用 3.3 V 就能工作，直接接 ESP32，不經電位轉換板。

  需要
    1. ESP32 開發板套件 3.x（本程式用 3.2.1 測試）。
    2. 程式庫「WebSockets」（Markus Sattler，程式庫管理員搜尋 WebSockets）。
    3. 開發板選單的 Partition Scheme 保持預設「Default 4MB with spiffs」（有兩個 1.2 MB 程式區才能 OTA）；
       要和 PS3／PS4 手把 OTA 版互相切換，就改選「Minimal SPIFFS (1.9MB APP with OTA)」。
    4. 程式庫「U8g2」（oliver，程式庫管理員搜尋 U8g2）：OLED 顯示用，沒接 OLED 也要裝。
*/

#include <WiFi.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <WebSocketsServer.h>
#include <HTTPUpdateServer.h>   // 瀏覽器 /update 上傳 .bin
#include <Update.h>
#include <ArduinoOTA.h>         // Arduino IDE 網路連接埠上傳
#include <Wire.h>
#include <U8g2lib.h>   // 程式庫「U8g2」：OLED 顯示

#if !defined(ESP_ARDUINO_VERSION_MAJOR) || ESP_ARDUINO_VERSION_MAJOR < 3
#error "請到開發板管理員把 esp32 套件更新到 3.x（建議 3.2.1）"
#endif

// ---------- Wi-Fi ----------
const char *AP_SSID = "Car-01";  // 這台車的 Wi-Fi 名稱（每台車不同）
const char *AP_PASS = "12345678";  // Wi-Fi 密碼（至少 8 個字）
const int   AP_CHANNEL = 6;  // Wi-Fi 頻道 1～13（車多時錯開 1、6、11）
const char *HOSTNAME = "car01";  // Arduino IDE 網路連接埠的名稱（每台車不同）
const char *CAR_NAME = "Car-01";  // 遙控頁上顯示的車名

// ---------- 無線更新（OTA） ----------
const char *FW_VERSION = "1.3";  // 程式版本：改程式時順便改，更新後遙控頁會顯示新版本
const char *OTA_USER   = "admin";  // 瀏覽器 /update 的帳號
const char *OTA_PASS   = "car12345";  // 瀏覽器 /update 的密碼；Arduino IDE 網路上傳也用這組
const unsigned long OTA_STALL_MS = 15000;  // 更新中超過這麼久沒有進度，就當作中斷、恢復遙控

// ---------- 腳位 ----------
const uint8_t PIN_PWM1  = 25;   // D25，經轉換板到驅動模組 PWM1；另接 2.2 kΩ 下拉
const uint8_t PIN_DIR1  = 26;   // D26，經轉換板到驅動模組 DIR1
const uint8_t PIN_AIN2  = 33;   // D33，經轉換板第 3 路到 TB6612 AIN2（舊驅動模組不用接）
const uint8_t PIN_SERVO = 27;   // D27，經轉換板到伺服訊號線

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

const int     DEADZONE  = 8;    // 油門、轉向中間的死區（-100～100 中的 ±8 當作沒推）
const uint8_t MIN_SPEED = 70;   // 油門剛推出死區時的速度（太小馬達轉不動）
const uint8_t GEAR_MAX[] = { 120, 180, 255 };  // 1～3 檔的最高速度（0～255）
const uint8_t GEAR_COUNT = sizeof(GEAR_MAX) / sizeof(GEAR_MAX[0]);
const uint8_t START_GEAR = 0;              // 開機時的檔位（0＝1 檔）

const unsigned long SIGNAL_TIMEOUT_MS = 500;  // 超過這麼久沒收到手機指令就停車
const unsigned long RELEASE_MS        = 3000; // 控制中的手機超過這麼久沒聲音，就讓出控制權
const unsigned long REVERSE_PAUSE_MS  = 100;  // 前進、倒車切換時先停的時間
const unsigned long LOOP_MS           = 10;    // 每 10 ms 更新一次馬達與伺服

// ---------- 遙控頁（存在 ESP32 裡，手機開 http://192.168.4.1 就會載入） ----------
const char PAGE[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="zh-Hant">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1, maximum-scale=1, user-scalable=no, viewport-fit=cover">
<title>Car-01 遙控</title>
<style>
  :root { --bg:#0b1220; --panel:#131f2e; --line:#26364a; --fg:#e2e8f0; --muted:#94a3b8; --accent:#3b82f6; --red:#ef4444; --amber:#f59e0b; }
  * { box-sizing:border-box; -webkit-tap-highlight-color:transparent; }
  html, body { margin:0; height:100%; background:var(--bg); color:var(--fg); font-family:system-ui,-apple-system,"Noto Sans TC","Microsoft JhengHei",sans-serif; overscroll-behavior:none; }
  body { display:flex; flex-direction:column; padding:max(10px, env(safe-area-inset-top)) 12px max(10px, env(safe-area-inset-bottom)); gap:10px; user-select:none; -webkit-user-select:none; touch-action:none; }
  header { display:flex; align-items:center; gap:10px; flex-wrap:wrap; font-size:15px; }
  header b.name { font-size:17px; }
  .pill { padding:3px 10px; border-radius:999px; border:1px solid var(--line); background:var(--panel); color:var(--muted); font-size:13px; }
  .pill.ok { color:#86efac; border-color:rgba(34,197,94,.5); }
  .pill.bad { color:#fca5a5; border-color:rgba(239,68,68,.5); }
  .spacer { flex:1; }
  a.pill { color:var(--fg); text-decoration:none; }
  #banner { min-height:22px; font-size:14px; color:var(--amber); text-align:center; }
  main { flex:1; display:grid; gap:12px; min-height:0; }
  .pad { position:relative; background:var(--panel); border:1px solid var(--line); border-radius:18px; touch-action:none; overflow:hidden; }
  .pad .track { position:absolute; background:#0b1624; border:1px solid var(--line); border-radius:999px; }
  .pad .mark { position:absolute; background:var(--line); }
  .pad .knob { position:absolute; left:50%; top:50%; width:74px; height:74px; margin:-37px 0 0 -37px; border-radius:50%; background:radial-gradient(circle at 35% 30%, #60a5fa, #1d4ed8); box-shadow:0 4px 14px rgba(0,0,0,.5); }
  .pad.active { border-color:var(--accent); }
  .pad .lbl { position:absolute; left:12px; top:10px; color:var(--muted); font-size:14px; }
  .pad .val { position:absolute; right:12px; top:10px; font-variant-numeric:tabular-nums; font-size:14px; }
  .pad .hint { position:absolute; left:0; right:0; bottom:8px; text-align:center; color:#64748b; font-size:12px; }
  main { grid-template-columns:1fr minmax(120px, 170px) 1fr; }
  .pad.v .track { left:50%; top:8%; bottom:8%; width:56px; transform:translateX(-50%); }
  .pad.h .track { top:50%; left:8%; right:8%; height:56px; transform:translateY(-50%); }
  .pad.v .mark { left:50%; top:50%; width:80px; height:2px; transform:translate(-50%,-50%); }
  .pad.h .mark { left:50%; top:50%; width:2px; height:80px; transform:translate(-50%,-50%); }
  .mid { display:flex; flex-direction:column; gap:10px; justify-content:center; }
  .gears { display:grid; grid-template-columns:repeat(auto-fit, minmax(44px, 1fr)); gap:8px; }
  button { font:inherit; color:var(--fg); background:var(--panel); border:1px solid var(--line); border-radius:12px; padding:12px 0; font-size:18px; font-weight:700; touch-action:manipulation; }
  button.on { background:var(--accent); border-color:var(--accent); }
  #stop { background:var(--red); border-color:var(--red); font-size:22px; padding:22px 0; border-radius:16px; }
  #stop:active { filter:brightness(.85); }
  .gearlbl { text-align:center; color:var(--muted); font-size:13px; }
  footer { color:#64748b; font-size:12px; text-align:center; }
  .rotate { display:none; text-align:center; color:var(--muted); font-size:13px; }
  @media (orientation:portrait) {
    .rotate { display:block; }
    footer { display:none; }
    main { grid-template-columns:1fr 1fr; grid-template-rows:1fr auto; }
    .mid { grid-column:1 / -1; grid-row:2; flex-direction:row; align-items:stretch; }
    .mid .gearwrap { flex:1; }
    #stop { flex:1; padding:14px 0; }
  }
</style>
</head>
<body>
<header>
  <b class="name" id="name">Car-01</b>
  <span class="pill" id="conn">連線中…</span>
  <span class="spacer"></span>
  <span class="pill" id="gearinfo"></span>
  <span class="pill" id="ver">v1.1</span>
  <a class="pill" id="upd" href="/update">更新程式</a>
</header>
<div id="banner"></div>
<div class="rotate">把手機橫放比較好操作</div>
<main>
  <div class="pad v" id="thr"><div class="track"></div><div class="mark"></div><div class="knob"></div><span class="lbl">油門</span><span class="val" id="tv">0</span><span class="hint">上推前進．下拉倒車</span></div>
  <div class="mid">
    <div class="gearwrap"><div class="gearlbl">速度檔</div><div class="gears" id="gears"></div></div>
    <button id="stop" type="button">急停</button>
  </div>
  <div class="pad h" id="str"><div class="track"></div><div class="mark"></div><div class="knob"></div><span class="lbl">轉向</span><span class="val" id="sv">0</span><span class="hint">左右推．放開回正</span></div>
</main>
<footer>電腦鍵盤：W／S 或 ↑／↓ 油門、A／D 或 ←／→ 轉向、空白鍵 急停、數字鍵 換檔</footer>
<script>
(function () {
  "use strict";
  var DEMO = location.protocol !== "http:";        // 不是從車子開的（例如網站上的預覽）→ 示範模式
  var $ = function (id) { return document.getElementById(id); };
  var touch = { t: null, s: null }, key = { t: 0, s: 0 }, thr = 0, str = 0;
  var ws = null, live = false, gear = 1, gearCount = 3, gearMax = [120, 180, 255], locked = true;

  function setConn(text, cls) { var e = $("conn"); e.textContent = text; e.className = "pill" + (cls ? " " + cls : ""); }
  function banner(t) { $("banner").textContent = t || ""; }
  function showGear() {
    var g = $("gears");
    if (g && g.children.length !== gearCount) {
      g.innerHTML = "";
      for (var i = 1; i <= gearCount; i++) {
        var b = document.createElement("button");
        b.type = "button"; b.textContent = i; b.dataset.g = i;
        b.addEventListener("click", function () { setGear(+this.dataset.g); });
        g.appendChild(b);
      }
    }
    if (g) for (var k = 0; k < g.children.length; k++) g.children[k].classList.toggle("on", k + 1 === gear);
    $("gearinfo").textContent = (gearCount > 1 ? gear + " 檔（最高 " : "最高速 ") + (gearMax[gear - 1] || "") + (gearCount > 1 ? "）" : "");
  }
  function setGear(g) { send("G," + g); if (DEMO) { gear = g; showGear(); } }
  function showLock() { if (live || DEMO) banner(locked ? "鎖住中：油門放回中間就解鎖" : ""); }
  function send(msg) { if (ws && ws.readyState === 1) ws.send(msg); }

  function connect() {
    if (DEMO) { setConn("示範模式（沒有連到車子）", "bad"); banner("這是預覽：手機連上車子的 Wi-Fi 後開 http://192.168.4.1 才能開車"); return; }
    setConn("連線中…");
    ws = new WebSocket("ws://" + location.hostname + ":81/");
    ws.onopen = function () { live = true; setConn("已連線", "ok"); };
    ws.onclose = function () { live = false; setConn("沒有連線，重新連線中…", "bad"); banner("沒有連線：車子已自動停車"); setTimeout(connect, 1000); };
    ws.onerror = function () { try { ws.close(); } catch (e) {} };
    ws.onmessage = function (ev) {
      var p = String(ev.data).split(",");
      if (p[0] === "S") {                          // S,檔位,鎖住,檔數,各檔最高速…
        gear = +p[1]; locked = p[2] === "1"; gearCount = +p[3]; gearMax = p.slice(4).map(Number);
        showGear(); showLock();
      } else if (p[0] === "V") {                   // V,程式版本
        $("ver").textContent = "v" + p[1];
      } else if (p[0] === "N") {
        $("name").textContent = p.slice(1).join(","); document.title = $("name").textContent + " 遙控";
      } else if (p[0] === "B") {
        live = false; ws.onclose = null; setConn("無法控制", "bad");
        banner("另一支手機正在控制這台車；等它離開後重新整理本頁");
      }
    };
  }

  // ---------- 觸控（每根手指各自追蹤，同時支援觸控與滑鼠） ----------
  function track(el, fn) {
    var id = null;
    el.addEventListener("pointerdown", function (e) { if (id !== null) return; id = e.pointerId; try { el.setPointerCapture(id); } catch (err) {} el.classList.add("active"); fn(e); e.preventDefault(); });
    el.addEventListener("pointermove", function (e) { if (e.pointerId === id) fn(e); });
    function end(e) { if (e.pointerId !== id) return; id = null; el.classList.remove("active"); fn(null); }
    el.addEventListener("pointerup", end);
    el.addEventListener("pointercancel", end);
    el.addEventListener("lostpointercapture", end);
  }
  // 手指位置 → -100～100（vertical：往上為正；否則往右為正）
  function travel(el, vertical) { var r = el.getBoundingClientRect(); return (vertical ? r.height : r.width) * 0.42 - 37; }
  function axis(el, e, vertical) {
    var r = el.getBoundingClientRect();
    var v = vertical ? (r.top + r.height / 2 - e.clientY) / travel(el, true) : (e.clientX - (r.left + r.width / 2)) / travel(el, false);
    return Math.round(Math.max(-1, Math.min(1, v)) * 100);
  }
  var thrEl = $("thr"), strEl = $("str");
  track(thrEl, function (e) { touch.t = e ? axis(thrEl, e, true) : null; recompute(); });
  track(strEl, function (e) { touch.s = e ? axis(strEl, e, false) : null; recompute(); });
  function draw() {
    thrEl.querySelector(".knob").style.transform = "translateY(" + (-thr / 100 * travel(thrEl, true)) + "px)";
    strEl.querySelector(".knob").style.transform = "translateX(" + (str / 100 * travel(strEl, false)) + "px)";
    $("tv").textContent = thr; $("sv").textContent = str;
  }
  function recompute() {
    thr = touch.t !== null ? touch.t : key.t;
    str = touch.s !== null ? touch.s : key.s;
    draw();
  }

  $("stop").addEventListener("click", function () { send("X"); if (DEMO) { locked = true; showLock(); } });
  $("upd").addEventListener("click", function (e) {    // 離開遙控頁＝WebSocket 斷線，車子會自動停
    if (DEMO) { e.preventDefault(); banner("示範模式：在車上會開啟無線更新頁 /update"); }
  });

  // ---------- 電腦鍵盤 ----------
  var keys = {};
  var MAP = { ArrowUp: "up", KeyW: "up", ArrowDown: "down", KeyS: "down", ArrowLeft: "left", KeyA: "left", ArrowRight: "right", KeyD: "right" };
  function keyUpdate() {
    key.t = (keys.up ? 100 : 0) - (keys.down ? 100 : 0);
    key.s = (keys.right ? 100 : 0) - (keys.left ? 100 : 0);
    recompute();
  }
  addEventListener("keydown", function (e) {
    if (MAP[e.code]) { keys[MAP[e.code]] = true; keyUpdate(); e.preventDefault(); }
    else if (e.code === "Space") { $("stop").click(); e.preventDefault(); }
    else if (/^Digit[1-9]$/.test(e.code) && +e.code.slice(5) <= gearCount) setGear(+e.code.slice(5));
  });
  addEventListener("keyup", function (e) { if (MAP[e.code]) { keys[MAP[e.code]] = false; keyUpdate(); } });
  addEventListener("blur", function () { keys = {}; keyUpdate(); });

  // ---------- 每 0.1 秒送一次指令（也是心跳：停送一段時間車子就停） ----------
  setInterval(function () {
    if (document.hidden) return;
    send("D," + thr + "," + str);
    if (DEMO && locked && Math.abs(thr) <= 8) { locked = false; showLock(); }
  }, 100);

  addEventListener("resize", draw);
  showGear();
  connect();
})();
</script>
</body>
</html>
)rawliteral";

// ---------- 伺服器 ----------
WebServer        server(80);   // 送遙控頁
WebSocketsServer ws(81);       // 收遙控指令
HTTPUpdateServer httpUpdater;  // 無線更新頁 /update

// ---------- 狀態 ----------
int     owner       = -1;   // 正在控制的手機（WebSocket 編號），-1＝沒有
int     cmdThrottle = 0;    // 油門 -100～100，正＝前進
int     cmdSteer    = 0;    // 轉向 -100～100，正＝往右
unsigned long lastCmdMs = 0;   // 最後一次收到指令的時間

uint8_t gear     = START_GEAR;
bool    locked   = true;   // true＝鎖住：油門放回中間才解鎖
bool    failSafe = true;   // true＝目前因斷線／逾時而停車
int8_t  curDir   = 0;      // 目前方向：1 前進、-1 倒車、0 停止
int     curAngle = -1;     // 目前伺服角度（-1＝還沒送過）
bool    updating = false;  // true＝正在無線更新（馬達保持停止）
unsigned long otaLastMs = 0;  // 最後一次有更新進度的時間
size_t  otaShownKB = 0;       // 序列埠已經印到幾 KB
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

// 每 OLED_MS 更新一次畫面（在 loop() 裡呼叫，停車時也會更新）
void oledTick() {
  if (!oledOk || millis() - oledLastMs < OLED_MS) return;
  oledLastMs = millis();
  const char *status = owner < 0 ? "OPEN 192.168.4.1"
                     : failSafe  ? "NO SIGNAL: stop"
                     : locked    ? "LOCK: throttle mid"
                     :             "READY";
  oledDrive("WIFI", AP_SSID, "GEAR", gear + 1, GEAR_COUNT,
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

// ---------- 換算 ----------
// 轉向 -100～100 → 伺服角度
int steerToAngle(int s) {
  if (s > DEADZONE)  return map(s, DEADZONE, 100, STEER_CENTER, STEER_RIGHT);
  if (s < -DEADZONE) return map(s, -DEADZONE, -100, STEER_CENTER, STEER_LEFT);
  return STEER_CENTER;
}

// 油門量（DEADZONE～100）→ 速度（MIN_SPEED～目前檔位最高速）
uint8_t throttleToSpeed(int t) {
  long s = map(t, DEADZONE, 100, MIN_SPEED, GEAR_MAX[gear]);
  return (uint8_t)constrain(s, 0, 255);
}

// ---------- 把檔位、鎖住狀態告訴手機：S,檔位,鎖住,檔數,各檔最高速… ----------
void sendStatus() {
  if (owner < 0) return;
  String s = "S," + String(gear + 1) + "," + (locked ? "1" : "0") + "," + String(GEAR_COUNT);
  for (uint8_t i = 0; i < GEAR_COUNT; i++) s += "," + String(GEAR_MAX[i]);
  ws.sendTXT(owner, s);
}

// ---------- 無線更新 ----------
// 更新開始：停車、鎖住、斷開遙控的手機（第一次收到更新進度時執行）
void otaBegin() {
  updating = true;
  otaShownKB = 0;
  stopAll();
  locked = true;
  if (owner >= 0) {
    int n = owner;
    owner = -1;
    ws.disconnect(n);
  }
  oledProgress(0);
  Serial.println("開始無線更新：停車");
}

// Update 每寫入一段就呼叫一次（瀏覽器 /update 和 Arduino IDE 網路上傳都會）
void otaProgress(size_t done, size_t total) {
  if (!updating) otaBegin();
  otaLastMs = millis();
  static int shownPct = -1;                  // OLED 每 2% 更新一次（畫一次約 25 ms）
  int pct = total ? done * 100 / total : 0;
  if (pct >= shownPct + 2 || pct < shownPct || (pct == 100 && shownPct != 100)) {  // 重新上傳時從頭畫
    shownPct = pct;
    oledProgress(pct);
  }
  if (done / 1024 >= otaShownKB + 100) {     // 每 100 KB 印一次
    otaShownKB = done / 1024;
    Serial.printf("更新中：已寫入 %u KB\n", (unsigned)otaShownKB);
  }
}

// ---------- WebSocket 事件（在 ws.loop() 裡執行，也就是在 loop() 裡） ----------
void onWsEvent(uint8_t num, WStype_t type, uint8_t *payload, size_t length) {
  switch (type) {
    case WStype_CONNECTED:
      if (updating) {                  // 更新中不接受遙控
        ws.disconnect(num);
        break;
      }
      if (owner < 0) {                 // 沒人在控制 → 這支手機接手
        owner = num;
        locked = true;
        cmdThrottle = cmdSteer = 0;
        lastCmdMs = millis();
        ws.sendTXT(num, String("N,") + CAR_NAME);
        ws.sendTXT(num, String("V,") + FW_VERSION);
        sendStatus();
        Serial.printf("手機 #%u 開始控制\n", num);
      } else {                         // 已經有人在控制 → 拒絕
        ws.sendTXT(num, "B");
        ws.disconnect(num);
        Serial.printf("手機 #%u 被拒絕（#%d 正在控制）\n", num, owner);
      }
      break;

    case WStype_DISCONNECTED:
      if (num == owner) {
        owner = -1;
        stopAll();
        locked = true;
        Serial.printf("手機 #%u 離開：停車\n", num);
      }
      break;

    case WStype_TEXT: {
      if (num != owner || length == 0) return;
      char msg[32];
      size_t n = length < sizeof(msg) - 1 ? length : sizeof(msg) - 1;
      memcpy(msg, payload, n);
      msg[n] = '\0';
      lastCmdMs = millis();

      if (msg[0] == 'D') {             // D,油門,轉向
        int t = 0, s = 0;
        if (sscanf(msg, "D,%d,%d", &t, &s) == 2) {
          cmdThrottle = constrain(t, -100, 100);
          cmdSteer    = constrain(s, -100, 100);
        }
      } else if (msg[0] == 'G') {      // G,檔位（1 起算）
        int g = atoi(msg + 2);
        if (g >= 1 && g <= GEAR_COUNT) {
          gear = g - 1;
          Serial.printf("速度 %u 檔（最高 %u）\n", gear + 1, GEAR_MAX[gear]);
          sendStatus();
        }
      } else if (msg[0] == 'X') {      // 急停
        locked = true;
        cmdThrottle = 0;
        stopAll();
        sendStatus();
        Serial.println("緊急停車：油門放回中間後才會再動");
      }
      break;
    }

    default:
      break;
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

  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS, AP_CHANNEL);
  WiFi.setSleep(false);         // 關掉省電，降低遙控延遲

  // Arduino IDE 網路上傳（ArduinoOTA 會一併啟動 mDNS：car01.local）
  ArduinoOTA.setHostname(HOSTNAME);
  ArduinoOTA.setPassword(OTA_PASS);
  ArduinoOTA.onEnd([]() { Serial.println("更新完成，重新開機"); });
  ArduinoOTA.onError([](ota_error_t e) {
    Serial.printf("更新失敗（錯誤 %u），恢復遙控\n", (unsigned)e);
    updating = false;
  });
  ArduinoOTA.begin();
  MDNS.addService("http", "tcp", 80);

  server.on("/", []() { server.send(200, "text/html; charset=utf-8", PAGE); });
  server.onNotFound([]() {      // 其他網址一律導回遙控頁
    server.sendHeader("Location", "/");
    server.send(302, "text/plain", "");
  });
  httpUpdater.setup(&server, "/update", OTA_USER, OTA_PASS);  // 瀏覽器開 /update 上傳 .bin
  Update.onProgress(otaProgress);
  server.begin();

  ws.begin();
  ws.onEvent(onWsEvent);

  Serial.printf("Wi-Fi：%s（密碼 %s）\n", AP_SSID, AP_PASS);
  Serial.print("手機連上後用瀏覽器開 http://");
  Serial.println(WiFi.softAPIP());
  Serial.printf("程式版本 %s；無線更新：瀏覽器開 /update（帳號 %s）\n", FW_VERSION, OTA_USER);
  Serial.printf("Arduino IDE 網路連接埠：%s\n", HOSTNAME);
}

void loop() {
  server.handleClient();
  ws.loop();
  ArduinoOTA.handle();

  // 0. 無線更新中：馬達保持停止；太久沒進度（上傳中斷、檔案不對）就恢復遙控
  if (updating) {
    if (millis() - otaLastMs > OTA_STALL_MS) {
      updating = false;
      Serial.println("更新中斷，恢復遙控（原本的程式不受影響）");
    }
    return;
  }

  oledTick();                   // 更新 OLED 畫面

  unsigned long now = millis();
  if (now - lastLoopMs < LOOP_MS) return;
  lastLoopMs = now;

  // 1. 控制中的手機太久沒聲音（例如沒關網頁就走開）→ 讓出控制權
  if (owner >= 0 && now - lastCmdMs > RELEASE_MS) {
    Serial.printf("手機 #%d 太久沒回應：讓出控制權\n", owner);
    ws.disconnect(owner);
    owner = -1;
  }

  // 2. 沒有手機在控制，或太久沒收到指令 → 停車、回正、鎖住
  if (owner < 0 || now - lastCmdMs > SIGNAL_TIMEOUT_MS) {
    if (!failSafe) {
      Serial.println("沒有遙控訊號：停車");
      bool wasLocked = locked;
      locked = true;
      if (!wasLocked) sendStatus();
    }
    failSafe = true;
    locked = true;
    stopAll();
    return;
  }
  failSafe = false;

  // 3. 轉向：隨時都可以轉
  servoWrite(steerToAngle(cmdSteer));

  // 4. 油門：鎖住時要先回中間
  int t = cmdThrottle;
  if (locked) {
    if (abs(t) <= DEADZONE) {
      locked = false;
      sendStatus();
      Serial.println("已解鎖，可以開車");
    }
    motorStop();
  } else if (t > DEADZONE) {
    motorRun(1, throttleToSpeed(t));    // 前進
  } else if (t < -DEADZONE) {
    motorRun(-1, throttleToSpeed(-t));  // 倒車
  } else {
    motorStop();
  }
}
