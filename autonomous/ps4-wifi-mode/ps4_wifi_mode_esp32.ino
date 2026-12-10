/*
  模型車（ESP32 版）：PS4 手把／Wi-Fi 網頁 模式切換（重新開機切換）＋無線更新（OTA）
  ---------------------------------------------------------------
  同一支程式有兩種模式，一次只開一種無線電，換模式時重新開機（約 3 秒）：
    手把模式（開機預設）：只開藍牙，用 PS4 手把開車
    Wi-Fi 模式          ：只開 Wi-Fi 基地台，用手機網頁開車，也能無線更新程式
  和「PS4＋Wi-Fi 雙遙控」（藍牙、Wi-Fi 同時開）比較：
    優點：藍牙和 Wi-Fi 不必搶天線、搶記憶體 → 手機開車和純 Wi-Fi 版一樣順，程式也簡單很多
    缺點：換手要等重新開機；手把模式時手機連不上、Wi-Fi 模式時手把連不上（不能互相急停）

  怎麼換模式
    手把模式 → Wi-Fi 模式：手把按 OPTIONS；或 PAD_IDLE_MS 都沒有手把連線（只帶手機也能開）
    Wi-Fi 模式 → 手把模式：網頁右上按「換手把模式」；或 WEB_IDLE_MS 都沒有手機連線
    關電再開一定是手把模式；換模式時檔位會保留

  PS4 手把操作（手把模式）
    左搖桿上下：油門（往上推前進、往下拉倒車，推越多越快）
    右搖桿左右：轉向（推越多彎越大）
    R1／L1    ：換速度檔（燈條顏色：綠＝1、黃＝2、紅＝3）
    ✕         ：緊急停車，手把震一下；左搖桿放回中間後才會再動
    OPTIONS   ：換成 Wi-Fi 模式（車子重新開機，手把會斷線）
    燈條恆亮＝可以開車；閃爍＝鎖住中（剛連線或急停之後）

  手機網頁操作（Wi-Fi 模式）
    手機連 Wi-Fi「AP_SSID」（密碼 AP_PASS），瀏覽器開 http://192.168.4.1
    左邊直條＝油門、右邊橫條＝轉向、1～3＝換檔、急停、右上「換手把模式」
    同一時間只讓一支手機連上

  無線更新（OTA，只在 Wi-Fi 模式）：不必接 USB 就能換程式
    方法一：手機或電腦連上 AP_SSID，瀏覽器開 http://192.168.4.1/update
            （帳號 OTA_USER、密碼 OTA_PASS）→ 選 .bin → Update，寫完自動重新開機。
    方法二：電腦連上 AP_SSID，Arduino IDE 連接埠選網路連接埠 HOSTNAME → 上傳（密碼 OTA_PASS）。
    更新時馬達停、方向盤回正；上傳失敗或 OTA_STALL_MS 沒進度 → 重新開機回到原本的程式。

  安全設計
    1. 控制中的那一方斷線，或超過 SIGNAL_TIMEOUT_MS 沒收到資料 → 馬達停、方向盤回正、鎖住。
    2. 開機、剛連線、急停之後先「鎖住」，油門回到中間才解鎖。
    3. 前進、倒車切換時先停 REVERSE_PAUSE_MS，保護馬達與齒輪。
    4. 手機超過 RELEASE_MS 沒送資料（關螢幕、切 App）就讓出連線，換別支手機也能接手。
    5. 換模式前先停車、方向盤回正，再重新開機。

  硬體（和 PS4 遙控版、Wi-Fi 遙控版完全相同，不必改線）
    ESP32 DevKit（ESP32-WROOM-32，30 pin；燒錄時板子選 ESP32 Dev Module）
    雙向電位轉換板（4 路，LV＝3.3 V 側、HV＝5 V 側）
      ESP32 3V3 → 轉換板 3V3；5V → 轉換板 5V；GND 相連
    PWM 雙馬達驅動模組（只用 M1，L9110），J3 邏輯電源接 5V
      D25（GPIO25）→ LV1 → HV1 → PWM1  速度：0～255
      D26（GPIO26）→ LV2 → HV2 → DIR1  方向：HIGH／LOW
      D33（GPIO33）→ 轉換板第 3 路 → TB6612 AIN2（換 TB6612 才要接；這時 D25→PWMA、D26→AIN1）
      D25 另接 2.2 kΩ 到 GND（下拉）：開機／燒錄時 ESP32 還沒執行程式，
        轉換板內建的上拉電阻可能把 PWM1 拉高；USB 燒錄時輪子還會轉，就改用 1 kΩ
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
*/

#include <PS4Controller.h>
#include <esp_gap_bt_api.h>
#include <esp_bt.h>
#include <WiFi.h>
#include <ESPmDNS.h>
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
const char *FW_NAME    = "PS4／Wi-Fi 模式切換";  // 顯示在序列埠
const char *FW_VERSION = "1.2";            // 程式版本：每次改程式順便改，網頁右上角會顯示
const char *AP_SSID    = "Car-01";         // 車子的 Wi-Fi 名稱（和其他版本相同，換程式後手機不用重設）
const char *AP_PASS    = "12345678";       // Wi-Fi 密碼（至少 8 個字）
const uint8_t AP_CHANNEL = 6;              // Wi-Fi 頻道 1～13
const char *HOSTNAME   = "car01";          // Arduino IDE 網路連接埠名稱（每台車不同）
const char *CAR_NAME   = "Car-01";         // 網頁上顯示的車名
const char *OTA_USER   = "admin";          // 瀏覽器更新的帳號
const char *OTA_PASS   = "car12345";       // 更新密碼（瀏覽器與 Arduino IDE 共用，請改成自己的）
const unsigned long OTA_STALL_MS = 15000;  // 更新中這麼久沒進度就當作中斷（重新開機回原程式）

// ---------- 換模式 ----------
const unsigned long PAD_IDLE_MS = 30000;   // 手把模式：這麼久都沒有手把連線 → 自動換 Wi-Fi 模式
const unsigned long WEB_IDLE_MS = 60000;   // Wi-Fi 模式：這麼久都沒有手機連線 → 自動換手把模式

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
const uint8_t FLASH_MS10 = 25;        // 鎖住時燈條閃爍：亮 250 ms、暗 250 ms（單位 10 ms）

const unsigned long SIGNAL_TIMEOUT_MS = 500;  // 控制中的一方超過這麼久沒資料就停車
const unsigned long RELEASE_MS        = 3000; // 手機超過這麼久沒送資料，就讓出連線
const unsigned long REVERSE_PAUSE_MS  = 100;  // 前進、倒車切換時先停的時間
const unsigned long LOOP_MS           = 10;   // 每 10 ms 更新一次馬達與伺服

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
  header { display:flex; align-items:center; gap:8px; flex-wrap:wrap; font-size:15px; }
  header b.name { font-size:17px; }
  .pill { padding:3px 10px; border-radius:999px; border:1px solid var(--line); background:var(--panel); color:var(--muted); font-size:13px; }
  .pill.ok { color:#86efac; border-color:rgba(34,197,94,.5); }
  .pill.bad { color:#fca5a5; border-color:rgba(239,68,68,.5); }
  .spacer { flex:1; }
  a.pill { color:var(--fg); text-decoration:none; }
  #banner { min-height:22px; font-size:14px; color:var(--amber); text-align:center; }
  main { flex:1; display:grid; gap:12px; min-height:0; grid-template-columns:1fr minmax(120px, 170px) 1fr; }
  .pad { position:relative; background:var(--panel); border:1px solid var(--line); border-radius:18px; touch-action:none; overflow:hidden; }
  .pad .track { position:absolute; background:#0b1624; border:1px solid var(--line); border-radius:999px; }
  .pad .mark { position:absolute; background:var(--line); }
  .pad .knob { position:absolute; left:50%; top:50%; width:74px; height:74px; margin:-37px 0 0 -37px; border-radius:50%; background:radial-gradient(circle at 35% 30%, #60a5fa, #1d4ed8); box-shadow:0 4px 14px rgba(0,0,0,.5); }
  .pad.active { border-color:var(--accent); }
  .pad .lbl { position:absolute; left:12px; top:10px; color:var(--muted); font-size:14px; }
  .pad .val { position:absolute; right:12px; top:10px; font-variant-numeric:tabular-nums; font-size:14px; }
  .pad .hint { position:absolute; left:0; right:0; bottom:8px; text-align:center; color:#64748b; font-size:12px; }
  .pad.v .track { left:50%; top:8%; bottom:8%; width:56px; transform:translateX(-50%); }
  .pad.h .track { top:50%; left:8%; right:8%; height:56px; transform:translateY(-50%); }
  .pad.v .mark { left:50%; top:50%; width:80px; height:2px; transform:translate(-50%,-50%); }
  .pad.h .mark { left:50%; top:50%; width:2px; height:80px; transform:translate(-50%,-50%); }
  .mid { display:flex; flex-direction:column; gap:10px; justify-content:center; }
  .gears { display:grid; grid-template-columns:repeat(auto-fit, minmax(44px, 1fr)); gap:8px; }
  button { font:inherit; color:var(--fg); background:var(--panel); border:1px solid var(--line); border-radius:12px; padding:12px 0; font-size:18px; font-weight:700; touch-action:manipulation; }
  button.on { background:var(--accent); border-color:var(--accent); }
  button.pill { padding:3px 10px; font-size:13px; font-weight:400; border-radius:999px; color:#ddd6fe; border-color:rgba(167,139,250,.6); }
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
  <button class="pill" id="tomode" type="button">換手把模式</button>
  <span class="spacer"></span>
  <span class="pill" id="gearinfo"></span>
  <span class="pill" id="ver">v1.0</span>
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
<footer>電腦鍵盤：W／S 或 ↑／↓ 油門、A／D 或 ←／→ 轉向、空白鍵 急停、數字鍵 換檔．右上「換手把模式」讓車子重新開機、改用 PS4 手把</footer>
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
  function showLock() {
    if (live || DEMO) banner(locked ? "鎖住中：油門放回中間就解鎖" : "");
  }
  function setGear(g) { send("G," + g); if (DEMO) { gear = g; showGear(); } }
  function send(msg) { if (ws && ws.readyState === 1) ws.send(msg); }

  function connect() {
    if (DEMO) { setConn("示範模式（沒有連到車子）", "bad"); banner("這是預覽：手機連上車子的 Wi-Fi 後開 http://192.168.4.1 才能開車"); return; }
    setConn("連線中…");
    ws = new WebSocket("ws://" + location.hostname + ":81/");
    ws.onopen = function () { live = true; setConn("已連線", "ok"); };
    ws.onclose = function () { live = false; setConn("沒有連線，重新連線中…", "bad"); banner("沒有連線"); setTimeout(connect, 1000); };
    ws.onerror = function () { try { ws.close(); } catch (e) {} };
    ws.onmessage = function (ev) {
      var p = String(ev.data).split(",");
      if (p[0] === "S") {                          // S,檔位,鎖住,檔數,各檔最高速…
        gear = +p[1]; locked = p[2] === "1"; gearCount = +p[3]; gearMax = p.slice(4).map(Number);
        showGear(); showLock();
      } else if (p[0] === "R") {                   // R：車子要重新開機切成手把模式
        live = false; ws.onclose = null; setConn("切換成手把模式", "bad");
        banner("車子重新開機、改用 PS4 手把（Wi-Fi 會中斷）。要再用手機：手把按 OPTIONS，或等 30 秒沒有手把連線");
      } else if (p[0] === "V") {                   // V,程式版本
        $("ver").textContent = "v" + p[1];
      } else if (p[0] === "N") {
        $("name").textContent = p.slice(1).join(","); document.title = $("name").textContent + " 遙控";
      } else if (p[0] === "B") {
        live = false; ws.onclose = null; setConn("無法控制", "bad");
        banner("另一支手機正在連線這台車；等它離開後重新整理本頁");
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
  // 按兩下才切換（不用 confirm()：跳出確認框時網頁會暫停送指令，車子以為手機斷線）
  var armTimer = null;
  $("tomode").addEventListener("click", function () {
    var b = this;
    if (DEMO) { banner("示範模式：在車上按這裡，車子會重新開機改用 PS4 手把"); return; }
    if (!armTimer) {
      b.textContent = "再按一次確認";
      banner("再按一次「換手把模式」：車子重新開機（約 3 秒），手機的 Wi-Fi 會中斷");
      armTimer = setTimeout(function () { armTimer = null; b.textContent = "換手把模式"; showLock(); }, 3000);
      return;
    }
    clearTimeout(armTimer); armTimer = null;
    b.textContent = "換手把模式";
    send("P");
  });
  $("upd").addEventListener("click", function (e) {    // 離開遙控頁＝WebSocket 斷線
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
  showLock();
  connect();
})();
</script>
</body>
</html>
)rawliteral";

// ---------- 伺服器（只在 Wi-Fi 模式啟動） ----------
WebServer        server(80);   // 遙控頁＋/update
WebSocketsServer ws(81);       // 手機指令
HTTPUpdateServer httpUpdater;

// ---------- 模式（重新開機後還記得；關電再開會回到手把模式） ----------
enum Mode : uint8_t { MODE_PAD, MODE_WEB };
// RTC_NOINIT_ATTR：放在 ESP32 的 RTC 記憶體，ESP.restart() 重新開機時內容還在，關電就消失
struct ModeMemory { uint32_t magic; uint8_t mode; uint8_t gear; };
RTC_NOINIT_ATTR ModeMemory saved;
const uint32_t SAVED_MAGIC = 0x4D4F4445;   // 用來確認 saved 是我們寫的（剛通電時是亂數）
Mode mode = MODE_PAD;

// ---------- 狀態 ----------
enum Source : uint8_t { SRC_NONE, SRC_PAD, SRC_WEB };   // 目前由誰控制
Source src = SRC_NONE;

volatile unsigned long lastReportMs = 0;  // 最後一次收到手把資料的時間
volatile bool reqGearUp   = false;        // 手把按了 R1
volatile bool reqGearDown = false;        // 手把按了 L1
volatile bool reqStop     = false;        // 手把按了 ✕
volatile bool reqConnect  = false;        // 手把剛連線
volatile bool reqToWeb    = false;        // 手把按了 OPTIONS：換 Wi-Fi 模式
bool reqToPad = false;                    // 手機按了「換手把模式」

int     owner       = -1;   // 連線中的手機（WebSocket 編號），-1＝沒有
int     cmdThrottle = 0;    // 網頁油門 -100～100，正＝前進
int     cmdSteer    = 0;    // 網頁轉向 -100～100，正＝往右
unsigned long lastCmdMs = 0;   // 最後一次收到手機指令的時間
unsigned long idleSinceMs = 0; // 從什麼時候開始沒有手把（手把模式）／沒有手機（Wi-Fi 模式）

uint8_t gear     = START_GEAR;
bool    locked   = true;   // true＝鎖住：油門回中間才解鎖
bool    failSafe = true;   // true＝目前因斷線／逾時而停車
int8_t  curDir   = 0;      // 目前方向：1 前進、-1 倒車、0 停止
int     curAngle = -1;     // 目前伺服角度（-1＝還沒送過）
bool    rumbling = false;  // 手把正在震動
unsigned long rumbleEndMs = 0;
bool    padDirty = false;  // 燈條／閃爍／震動要重送給手把
bool    updating = false;  // true＝正在無線更新，不動馬達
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

// 換模式時的畫面
void oledSwitching(const char *to) {
  if (!oledOk) return;
  oled.clearBuffer();
  oledTitle("SWITCH MODE", FW_VERSION);
  oled.drawStr(0, 30, "Restarting into");
  oled.drawStr(0, 44, to);
  oled.drawStr(0, 63, "Please wait 3 s");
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
// 標題列：PAD MODE＝手把模式、WIFI MODE＝Wi-Fi 模式；沒人連線時最下面倒數自動換模式
void oledTick() {
  if (!oledOk || millis() - oledLastMs < OLED_MS) return;
  oledLastMs = millis();
  char wait[22];
  if (src == SRC_NONE) {
    unsigned long limit = mode == MODE_PAD ? PAD_IDLE_MS : WEB_IDLE_MS;
    unsigned long idle = millis() - idleSinceMs;
    unsigned left = idle >= limit ? 0 : (limit - idle + 999) / 1000;
    snprintf(wait, sizeof(wait), mode == MODE_PAD ? "PS key | WIFI in %us" : "192.168.4.1|PAD %us", left);
  }
  const char *status = src == SRC_NONE ? wait
                     : failSafe        ? "NO SIGNAL: stop"
                     : locked          ? (src == SRC_PAD ? "LOCK: L-stick center" : "LOCK: throttle mid")
                     :                   "READY";
  oledDrive(mode == MODE_PAD ? "PAD MODE" : "WIFI MODE", mode == MODE_PAD ? "PS4" : AP_SSID,
            "GEAR", gear + 1, GEAR_COUNT, curDir, ledcRead(PIN_PWM1), curAngle, status);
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

// ---------- 告訴手機目前狀態（只在 Wi-Fi 模式有手機連著時） ----------
// S,檔位,鎖住,檔數,各檔最高速…
void sendStatus() {
  if (owner < 0) return;
  String s = "S," + String(gear + 1) + "," + (locked ? "1" : "0") + "," + String(GEAR_COUNT);
  for (uint8_t i = 0; i < GEAR_COUNT; i++) s += "," + String(GEAR_MAX[i]);
  ws.sendTXT(owner, s);
}

// 鎖住（有變化才通知手機與手把）
void setLocked(bool v) {
  if (locked == v) return;
  locked = v;
  sendStatus();
  padDirty = true;
}

// ---------- 換模式：停車 → 記下模式和檔位 → 重新開機 ----------
void switchMode(Mode to) {
  stopAll();
  saved.magic = SAVED_MAGIC;
  saved.mode  = to;
  saved.gear  = gear;
  Serial.println(to == MODE_WEB ? "換成 Wi-Fi 模式：重新開機" : "換成手把模式：重新開機");
  oledSwitching(to == MODE_WEB ? "WIFI MODE" : "PAD MODE");
  if (mode == MODE_WEB && owner >= 0) {      // 先告訴手機，網頁才知道不是斷線
    ws.sendTXT(owner, "R");
    unsigned long t = millis();
    while (millis() - t < 300) { ws.loop(); delay(5); }
  } else {
    delay(300);
  }
  ESP.restart();
}

// ---------- 手把回呼（在藍牙工作中執行，只記錄、不動馬達） ----------
void onPs4Report() {
  lastReportMs = millis();
  if (PS4.event.button_down.r1)      reqGearUp   = true;
  if (PS4.event.button_down.l1)      reqGearDown = true;
  if (PS4.event.button_down.cross)   reqStop     = true;
  if (PS4.event.button_down.options) reqToWeb    = true;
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
  else        PS4.setFlashRate(0, 0);              // 0, 0＝恆亮
  PS4.setRumble(0, rumbling ? RUMBLE_LEVEL : 0);   // 參數：小馬達, 大馬達
  PS4.sendToController();
}

// 手把震一下（RUMBLE_MS 後在 loop() 裡關掉）
void buzz() {
  rumbling = true;
  rumbleEndMs = millis() + RUMBLE_MS;
  padDirty = true;
}

void showGear() {
  Serial.printf("速度 %u 檔（最高 %u）\n", gear + 1, GEAR_MAX[gear]);
  sendStatus();
  padDirty = true;
}

// 急停：鎖住，油門放回中間後才會再動
void emergencyStop(const char *who) {
  locked = true;
  cmdThrottle = 0;
  stopAll();
  sendStatus();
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

// ---------- 無線更新（Wi-Fi 模式） ----------
// 更新開始：停車、鎖住、斷開手機（第一次收到更新進度時執行）
void otaBegin() {
  updating = true;
  otaShownKB = 0;
  locked = true;
  stopAll();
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
  if (pct >= shownPct + 2 || (pct == 100 && shownPct != 100)) {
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
      if (owner < 0) {                 // 沒有手機連著 → 這支手機接上
        owner = num;
        cmdThrottle = cmdSteer = 0;
        lastCmdMs = millis();
        ws.sendTXT(num, String("N,") + CAR_NAME);
        ws.sendTXT(num, String("V,") + FW_VERSION);
        sendStatus();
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
        cmdThrottle = cmdSteer = 0;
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
          showGear();
        }
      } else if (msg[0] == 'X') {      // 急停
        emergencyStop("手機");
      } else if (msg[0] == 'P') {      // 換手把模式（在 loop() 裡執行）
        reqToPad = true;
      }
      break;
    }

    default:
      break;
  }
}

// ---------- 開機：手把模式只開藍牙 ----------
void startPadMode() {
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
  // 只開「傳統藍牙」並釋放用不到的 BLE 記憶體；要放在設定位址之後，否則手把找不到車子
  btStartMode(BT_MODE_CLASSIC_BT);
  PS4.begin();
  clearPairedDevices();
  Serial.printf("ESP32 藍牙位址：%s\n", PS4.getAddress().c_str());
  Serial.println("手把模式：按手把中間的 PS 鍵連線；手把按 OPTIONS 換 Wi-Fi 模式");
  Serial.printf("%lu 秒沒有手把連線，會自動換成 Wi-Fi 模式\n", PAD_IDLE_MS / 1000);
}

// ---------- 開機：Wi-Fi 模式只開 Wi-Fi ----------
void startWebMode() {
  // 這次開機不會用藍牙：把藍牙預留的記憶體還給程式（要重新開機才能再用藍牙）
  esp_bt_controller_mem_release(ESP_BT_MODE_BTDM);

  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS, AP_CHANNEL);
  WiFi.setSleep(false);         // 沒開藍牙，可以關掉 Wi-Fi 省電，遙控反應比較快
  ArduinoOTA.setHostname(HOSTNAME);
  ArduinoOTA.setPassword(OTA_PASS);
  ArduinoOTA.onEnd([]() { Serial.println("更新完成，重新開機"); });
  ArduinoOTA.onError([](ota_error_t e) {
    Serial.printf("無線更新失敗（錯誤 %u）\n", (unsigned)e);
    updating = false;
  });
  ArduinoOTA.begin();
  MDNS.addService("http", "tcp", 80);

  // send_P 直接從快閃記憶體分段送出遙控頁，不先複製成字串
  server.on("/", []() { server.send_P(200, "text/html; charset=utf-8", PAGE, sizeof(PAGE) - 1); });
  server.onNotFound([]() {      // 其他網址一律導回遙控頁
    server.sendHeader("Location", "/");
    server.send(302, "text/plain", "");
  });
  httpUpdater.setup(&server, "/update", OTA_USER, OTA_PASS);
  Update.onProgress(otaProgress);
  server.begin();
  ws.begin();
  ws.onEvent(onWsEvent);

  Serial.printf("Wi-Fi 模式：手機連 Wi-Fi %s（密碼 %s），瀏覽器開 http://192.168.4.1\n", AP_SSID, AP_PASS);
  Serial.printf("無線更新：/update（帳號 %s）；Arduino IDE 網路連接埠：%s\n", OTA_USER, HOSTNAME);
  Serial.printf("%lu 秒沒有手機連線，會自動換回手把模式\n", WEB_IDLE_MS / 1000);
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

  // 這次開機用哪個模式：通電（或按 EN 重置）一律手把模式；ESP.restart() 換模式時沿用記下的模式與檔位
  esp_reset_reason_t why = esp_reset_reason();
  if (why != ESP_RST_POWERON && why != ESP_RST_BROWNOUT && saved.magic == SAVED_MAGIC
      && saved.mode <= MODE_WEB && saved.gear < GEAR_COUNT) {
    mode = (Mode)saved.mode;
    gear = saved.gear;
  }
  saved.magic = 0;              // 用過就作廢，避免之後誤用

  Serial.printf("程式：%s %s\n", FW_NAME, FW_VERSION);
  if (mode == MODE_PAD) startPadMode();
  else                  startWebMode();
  idleSinceMs = millis();
}

void loop() {
  if (mode == MODE_WEB) {
    server.handleClient();  // 遙控頁與 /update（上傳時會在這裡把整個檔案收完）
    ws.loop();              // 手機指令
    ArduinoOTA.handle();    // Arduino IDE 網路上傳
  }
  if (updating) {           // 更新中：不動馬達；太久沒進度（或上傳失敗）就重新開機
    if (millis() - otaLastMs > OTA_STALL_MS) {
      Serial.println("更新中斷，重新開機回到原本的程式");
      delay(200);
      ESP.restart();
    }
    return;
  }

  oledTick();               // 更新 OLED 畫面

  unsigned long now = millis();
  if (now - lastLoopMs < LOOP_MS) return;
  lastLoopMs = now;

  bool pad = PS4.isConnected();   // Wi-Fi 模式沒開藍牙，一定是 false

  // 1. 換模式：手把按 OPTIONS、手機按「換手把模式」，或太久沒人連線
  if (reqToWeb) { reqToWeb = false; if (mode == MODE_PAD) switchMode(MODE_WEB); }
  if (reqToPad) { reqToPad = false; if (mode == MODE_WEB) switchMode(MODE_PAD); }
  bool someone = mode == MODE_PAD ? pad : owner >= 0;
  if (someone) idleSinceMs = now;
  else if (now - idleSinceMs > (mode == MODE_PAD ? PAD_IDLE_MS : WEB_IDLE_MS)) {
    switchMode(mode == MODE_PAD ? MODE_WEB : MODE_PAD);
  }

  // 2. 手機太久沒聲音（例如關螢幕、走開）→ 讓出連線
  if (owner >= 0 && now - lastCmdMs > RELEASE_MS) {
    Serial.printf("手機 #%d 太久沒回應：讓出連線\n", owner);
    int n = owner;
    owner = -1;
    cmdThrottle = cmdSteer = 0;
    ws.disconnect(n);
  }

  // 3. 誰在控制：手把模式看手把、Wi-Fi 模式看手機；有變化就停車、鎖住
  Source want = mode == MODE_PAD ? (pad ? SRC_PAD : SRC_NONE) : (owner >= 0 ? SRC_WEB : SRC_NONE);
  if (want != src) {
    src = want;
    locked = true;
    stopAll();
    sendStatus();
    padDirty = true;
    Serial.println(src == SRC_PAD ? "控制：PS4 手把" : src == SRC_WEB ? "控制：手機網頁" : "沒有遙控：停車");
  }

  // 4. 手把按鍵（換檔、急停）
  if (reqConnect)  { reqConnect = false; showGear(); buzz(); }
  if (reqGearUp)   { reqGearUp = false;   if (gear < GEAR_COUNT - 1) gear++; showGear(); }
  if (reqGearDown) { reqGearDown = false; if (gear > 0) gear--;              showGear(); }
  if (reqStop)     { reqStop = false; emergencyStop("手把"); }
  if (rumbling && (long)(now - rumbleEndMs) >= 0) { rumbling = false; padDirty = true; }  // 震動時間到

  // 5. 控制中的一方斷線或太久沒資料 → 停車、回正、鎖住
  unsigned long last = src == SRC_PAD ? lastReportMs : lastCmdMs;
  now = millis();                     // 先讀最後收到的時間，再讀現在時間
  if (src == SRC_NONE || now - last > SIGNAL_TIMEOUT_MS) {
    if (!failSafe && src != SRC_NONE) Serial.println("沒有遙控訊號：停車");
    failSafe = true;
    setLocked(true);
    stopAll();
  } else {
    failSafe = false;

    // 6. 讀輸入：手把搖桿 -127～127、網頁 -100～100（都是正＝前進／往右）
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

    // 7. 轉向：隨時都可以轉
    servoWrite(angle);

    // 8. 油門：鎖住時要先回中間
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

  // 9. 燈條／閃爍／震動有變化才送給手把
  if (padDirty && pad) {
    padDirty = false;
    sendOutput();
  }
}
