/*
  模型車（ESP32 版）：左右雙馬達差速遙控（Bluepad32 手把／Wi-Fi 網頁）＋無線更新（OTA）
  ---------------------------------------------------------------
  給「後左右雙馬達・前滾珠輪版」用：沒有舵機，靠左右兩顆 TT 馬達的轉速差轉彎，可以原地轉圈。
  由「手把／Wi-Fi 模式切換（Bluepad32）1.4」改來，連線、換模式、無線更新的用法都相同。

  手把操作（手把模式；開機預設）
    第一次配對：按住 SHARE 再按住 PS（約 3～5 秒，燈條快速雙閃）；之後只按 PS 就會回連
    左搖桿上下：油門（往上推前進、往下拉倒車，推越多越快）
    右搖桿左右：轉向
      有推油門：內側輪減速，推到底時內側輪停住；倒車時方向和一般車子相同
      沒推油門：原地轉圈（左右輪一前一後）
    方向鍵 ← →：直走修正。車子直走會偏左就按 →、偏右就按 ←，一次 1%，停車後自動存起來
    R1／L1    ：換速度檔（燈條顏色：綠＝1、黃＝2、紅＝3）
    ✕         ：緊急停車，手把震一下；兩支搖桿放回中間後才會再動
    OPTIONS   ：換成 Wi-Fi 模式（車子重新開機約 3 秒，手把會斷線）
    燈條恆亮＝可以開車；閃爍＝鎖住中（剛連線或急停之後）

  手機網頁操作（Wi-Fi 模式）
    手機連 Wi-Fi「Car-01」（密碼 12345678），瀏覽器開 http://192.168.4.1
    左邊直條＝油門、右邊橫條＝轉向、1～3＝換檔、急停、右上「換手把模式」
    「馬達校正」：試轉左輪／右輪、方向反過來、左右對調、直走修正、起步速度，按了就存進車子
    同一時間只讓一支手機連上

  換模式
    手把模式 → Wi-Fi 模式：手把按 OPTIONS；或 PAD_IDLE_MS 都沒有手把連線（只帶手機也能開）
    Wi-Fi 模式 → 手把模式：網頁右上按「換手把模式」；或 WEB_IDLE_MS 都沒有手機連線
    關電再開一定是手把模式；換模式時檔位會保留

  無線更新（OTA，只在 Wi-Fi 模式）
    方法一：連上車子的 Wi-Fi，瀏覽器開 http://192.168.4.1/update
            （帳號 OTA_USER、密碼 OTA_PASS）→ 選 .bin → Update，寫完自動重新開機。
    方法二：電腦連上車子的 Wi-Fi，Arduino IDE 連接埠選網路連接埠 HOSTNAME → 上傳（密碼 OTA_PASS）。
    更新時馬達停；上傳失敗或 OTA_STALL_MS 沒進度 → 重新開機回到原本的程式。

  序列埠指令（選用；115200，一行一個，@ 開頭）
      @get              讀目前設定（回 @cfg {JSON}）
      @set 名稱 值      改設定並存起來（熱點名稱等 Wi-Fi 設定要重新開機才生效）
                        名稱：ssid pass name host revL revR swap trim spin gears g1 g2 g3 minSpd
      @motor L 1        試轉：L 或 R、1 前進／-1 倒退，轉 0.6 秒（先把車架高）
      @defaults         改回出廠值並存起來；@reboot 重新開機
    設定存在 NVS 的 "diffcar"，和有舵機的那支程式（"car"）分開，互相不影響。

  安全設計
    1. 控制中的那一方斷線，或超過 SIGNAL_TIMEOUT_MS 沒收到資料 → 兩個馬達停、鎖住。
    2. 開機、剛連線、急停、試轉馬達之後先「鎖住」，油門和轉向都回到中間才解鎖。
    3. 加速用斜坡（ACCEL_STEP），換方向時該輪先停 REVERSE_PAUSE_MS，保護馬達與齒輪。
    4. 手機超過 RELEASE_MS 沒送資料（關螢幕、切 App）就讓出連線。
    5. 換模式前先停車，再重新開機。

  硬體：這台沒有舵機，控制訊號全部是 3.3 V，不用電位轉換板
    ESP32 DevKit（ESP32-WROOM-32，30 pin）直接接 TB6612FNG
      左輪（A 通道）D25 → PWMA、D26 → AIN1、D33 → AIN2；AO1、AO2 → 左邊 TT 馬達
      右輪（B 通道）D27 → PWMB、D32 → BIN1、D13 → BIN2；BO1、BO2 → 右邊 TT 馬達
      VCC、STBY → ESP32 的 3V3（VCC 一定要 3.3 V：接 5 V 時 3.3 V 訊號不夠高，會判讀不到）
      VM → 馬達電源 5 V；GND 全部共地
    ESP32 由 VIN 腳接控制電源 5 V。馬達電源和控制電源分開，只共 GND。
    OLED 顯示器（選用；0.96 吋 128×64，SSD1306，I2C）：沒接也能照常運作
      VCC → 3V3、GND → GND、SCL → D4（GPIO4）、SDA → RX2（GPIO16）

  需要（Partition Scheme 一定要選 Minimal SPIFFS，見第 5 點）
    1. Bluepad32 開發板套件 4.1.0：檔案 → 偏好設定 → 額外的開發板管理員網址加上
       https://raw.githubusercontent.com/ricardoquesada/esp32-arduino-lib-builder/master/bluepad32_files/package_esp32_bluepad32_index.json
       再到開發板管理員搜尋「esp32_bluepad32」安裝（約 810 MB）。
    2. 開發板選「esp32_bluepad32 → ESP32 Dev Module」（不是一般的 esp32 → ESP32 Dev Module）。
    3. 程式庫「WebSockets」（Markus Sattler）。
    4. 程式庫「U8g2」（oliver）：OLED 顯示用，沒接 OLED 也要裝。
    5. 工具 → Partition Scheme 選「Minimal SPIFFS (1.9MB APP with OTA)」。
*/

#include <Bluepad32.h>   // 只有 esp32_bluepad32 開發板套件有；「找不到 Bluepad32.h」＝開發板選錯
#include <WiFi.h>
#include <esp_coexist.h>  // Wi-Fi／藍牙共用天線的優先順序
#include <ESPmDNS.h>
#include <WebServer.h>
#include <WebSocketsServer.h>
#include <HTTPUpdateServer.h>
#include <Update.h>
#include <ArduinoOTA.h>
#include <Wire.h>
#include <U8g2lib.h>   // 程式庫「U8g2」：OLED 顯示
#include <Preferences.h>  // 校正與設定存在 NVS（開發板套件內建）

// ---------- 手把（Bluepad32） ----------
const bool ALLOW_NEW_PADS = true;  // true＝手把模式時接受新手把配對（SHARE＋PS）；
                                   // 配對完想鎖定只讓認識的手把連，改成 false
const bool FORGET_PADS    = false; // true＝開機時忘記所有配對過的手把（換手把時用一次，再改回 false）

// ---------- Wi-Fi 與無線更新（OTA） ----------
const char *FW_NAME    = "左右雙馬達差速遙控（Bluepad32）";  // 顯示在序列埠
const char *FW_VERSION = "1.0";            // 程式版本：每次改程式順便改，網頁右上角會顯示
// 下面四個是出廠預設值；用 @set 改過之後，改用 NVS 裡的（見 Config）
const char *DEF_SSID   = "Car-01";         // 車子的 Wi-Fi 名稱（和其他版本相同，換程式後手機不用重設）
const char *DEF_PASS   = "12345678";       // Wi-Fi 密碼（至少 8 個字）
const uint8_t AP_CHANNEL = 6;              // Wi-Fi 頻道 1～13
const char *DEF_HOST   = "car01";          // Arduino IDE 網路連接埠名稱（每台車不同）
const char *DEF_NAME   = "Car-01";         // 網頁上顯示的車名
const char *OTA_USER   = "admin";          // 瀏覽器更新的帳號
const char *OTA_PASS   = "car12345";       // 更新密碼（瀏覽器與 Arduino IDE 共用，請改成自己的）
const unsigned long OTA_STALL_MS = 15000;  // 更新中這麼久沒進度就當作中斷（重新開機回原程式）

// ---------- 換模式 ----------
const unsigned long PAD_IDLE_MS = 30000;   // 手把模式：這麼久都沒有手把連線 → 自動換 Wi-Fi 模式
const unsigned long WEB_IDLE_MS = 60000;   // Wi-Fi 模式：這麼久都沒有手機連線 → 自動換手把模式

// ---------- 腳位（直接接 TB6612，不經電位轉換板） ----------
const uint8_t PIN_PWMA = 25;  // D25 左輪速度
const uint8_t PIN_AIN1 = 26;  // D26 左輪方向 1
const uint8_t PIN_AIN2 = 33;  // D33 左輪方向 2
const uint8_t PIN_PWMB = 27;  // D27 右輪速度
const uint8_t PIN_BIN1 = 32;  // D32 右輪方向 1
const uint8_t PIN_BIN2 = 13;  // D13 右輪方向 2

// ---------- LEDC 硬體 PWM ----------
const uint8_t  CH_A        = 0;     // A 通道（左輪）用的 LEDC 通道
const uint8_t  CH_B        = 1;     // B 通道（右輪）用的 LEDC 通道（和 CH_A 共用計時器，頻率相同）
const uint32_t MOTOR_FREQ  = 1000;  // 馬達 PWM 頻率 1 kHz
const uint8_t  MOTOR_BITS  = 8;     // 8 位元：0～255

// ---------- 可調參數（出廠預設值；校正與設定見 Config） ----------
const int     PAD_FULL     = 508;          // 手把搖桿推到底的值（Bluepad32：約 -508～512）
const int     PAD_DEADZONE = 48;           // 手把搖桿死區（±48 當作沒推，約滿格的 1/10）
const int     WEB_DEADZONE = 8;            // 網頁油門、轉向死區（-100～100 中的 ±8 當作沒推）
const uint8_t DEF_MIN_SPEED = 80;          // 剛推出死區時的速度（太小馬達轉不動）
const int     DEF_SPIN     = 60;           // 原地轉圈推到底時，用到該檔速度範圍的百分之幾
const int     TRIM_LIMIT   = 30;           // 直走修正最多 ±30%
const uint8_t DEF_GEAR_MAX[] = { 130, 190, 255 };  // 1～3 檔的最高速度（0～255）
const uint8_t MAX_GEARS = sizeof(DEF_GEAR_MAX) / sizeof(DEF_GEAR_MAX[0]);  // 最多 3 檔（燈條三色）
const uint8_t START_GEAR = 0;              // 開機時的檔位（0＝1 檔）

// ---------- 設定（存在 NVS；網頁「馬達校正」、手把方向鍵或序列埠 @set 改） ----------
const char *NVS_NAME = "diffcar";   // 和有舵機的程式（"car"）分開，換程式時兩邊設定都還在
struct Config {
  char ssid[33];       // 熱點名稱（1～32 字元）
  char pass[64];       // 熱點密碼（8～63 字元）
  char name[33];       // 網頁上的車名
  char host[32];       // Arduino IDE 網路連接埠名稱（小寫英數與 -）
  bool revL, revR;     // true＝那一輪的方向反過來
  bool swapLR;         // true＝左右馬達接反了，對調
  int  trim;           // 直走修正 %：正＝往右修（右輪慢一點）、負＝往左修
  int  spin;           // 原地轉圈的速度 %（10～100）
  uint8_t gears;       // 檔數 1～3
  uint8_t gearMax[MAX_GEARS];  // 各檔最高速度 0～255
  uint8_t minSpd;      // 起步速度 0～200
};
Config cfg;
Preferences prefs;
#define AP_SSID   cfg.ssid
#define AP_PASS   cfg.pass
#define HOSTNAME  cfg.host
#define CAR_NAME  cfg.name
#define GEAR_MAX  cfg.gearMax
#define MIN_SPEED cfg.minSpd
#define GEAR_COUNT cfg.gears

// 各檔燈條顏色（紅, 綠, 藍；0～255）
const uint8_t GEAR_COLOR[][3] = {
  {   0, 160,   0 },  // 1 檔：綠
  { 160, 110,   0 },  // 2 檔：黃
  { 200,   0,   0 },  // 3 檔：紅
};

const uint8_t RUMBLE_LEVEL = 150;     // 震動強度 0～255
const unsigned long RUMBLE_MS = 200;  // 震動時間（ms）
const unsigned long FLASH_MS = 250;   // 鎖住時燈條閃爍：亮 250 ms、暗 250 ms

const unsigned long SIGNAL_TIMEOUT_MS = 500;  // 控制中的一方超過這麼久沒資料就停車
const unsigned long RELEASE_MS        = 3000; // 手機超過這麼久沒送資料，就讓出連線
const unsigned long REVERSE_PAUSE_MS  = 100;  // 一個輪子換方向時先停的時間
const unsigned long TEST_MS           = 600;  // 試轉一個輪子的時間
const int           ACCEL_STEP        = 10;   // 加速斜坡：每 10 ms 最多變 10（0→255 約 0.2 秒）
const unsigned long LOOP_MS           = 10;   // 每 10 ms 更新一次馬達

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
  #cal { position:fixed; inset:0; z-index:9; display:grid; place-items:center; background:rgba(3,8,16,.8); padding:10px; }
  #cal[hidden] { display:none; }
  #cal .box { width:min(560px,100%); max-height:100%; overflow:auto; touch-action:pan-y; background:var(--panel); border:1px solid var(--line); border-radius:16px; padding:12px 14px; }
  #cal h2 { display:flex; justify-content:space-between; align-items:center; margin:0; font-size:17px; }
  #cal h2 button { padding:6px 14px; font-size:14px; }
  #cal p { margin:8px 0 6px; color:var(--muted); font-size:13px; }
  #cal .row { display:flex; gap:8px; align-items:center; }
  #cal .row button { flex:1; padding:10px 4px; font-size:15px; background:#0b1624; }
  #cal .row button.on { background:var(--accent); }
  #cal .num span { flex:2; text-align:center; font-size:15px; }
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
  <button class="pill" id="calb" type="button">馬達校正</button>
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
  <div class="pad h" id="str"><div class="track"></div><div class="mark"></div><div class="knob"></div><span class="lbl">轉向</span><span class="val" id="sv">0</span><span class="hint">有油門＝轉彎．沒油門＝原地轉</span></div>
</main>
<div id="cal" hidden>
  <div class="box">
    <h2>馬達校正 <button type="button" id="calx">關閉</button></h2>
    <p>先把車子架高，輪子離地。按了就存進車子。</p>
    <div class="row"><button type="button" data-m="L">試轉左輪</button><button type="button" data-m="R">試轉右輪</button></div>
    <p>轉到另一邊的輪子 → 按「左右對調」。輪子往後轉 → 把那一輪「反過來」。</p>
    <div class="row"><button type="button" data-k="swap">左右對調</button><button type="button" data-k="revL">左輪反過來</button><button type="button" data-k="revR">右輪反過來</button></div>
    <p>直走會偏左按 →，偏右按 ←（放到地上開）</p>
    <div class="row num"><button type="button" data-d="trim,-1">←</button><span>直走修正 <b id="ctrim">0</b>%</span><button type="button" data-d="trim,1">→</button></div>
    <p>輕推油門輪子不動就加大</p>
    <div class="row num"><button type="button" data-d="minSpd,-5">−</button><span>起步速度 <b id="cmin">80</b></span><button type="button" data-d="minSpd,5">＋</button></div>
  </div>
</div>
<footer>電腦鍵盤：W／S 或 ↑／↓ 油門、A／D 或 ←／→ 轉向、空白鍵 急停、數字鍵 換檔．右上「換手把模式」讓車子重新開機、改用手把</footer>
<script>
(function () {
  "use strict";
  var DEMO = location.protocol !== "http:";        // 不是從車子開的（例如網站上的預覽）→ 示範模式
  var $ = function (id) { return document.getElementById(id); };
  var touch = { t: null, s: null }, key = { t: 0, s: 0 }, thr = 0, str = 0;
  var ws = null, live = false, gear = 1, gearCount = 3, gearMax = [130, 190, 255], locked = true;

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
    if (live || DEMO) banner(locked ? "鎖住中：油門和轉向放回中間就解鎖" : "");
  }
  function setGear(g) { send("G," + g); if (DEMO) { gear = g; showGear(); } }
  function send(msg) { if (ws && ws.readyState === 1) ws.send(msg); }

  // ---------- 馬達校正：C,名稱,值 改設定；M,L／M,R 試轉 ----------
  var cal = { revL: 0, revR: 0, swap: 0, trim: 0, minSpd: 80 };
  function showCal() {
    ["revL", "revR", "swap"].forEach(function (k) { document.querySelector('[data-k="' + k + '"]').classList.toggle("on", !!cal[k]); });
    $("ctrim").textContent = (cal.trim > 0 ? "+" : "") + cal.trim; $("cmin").textContent = cal.minSpd;
  }
  function setCal(k, v) { send("C," + k + "," + v); if (DEMO) { cal[k] = v; showCal(); } }
  $("calb").addEventListener("click", function () { $("cal").hidden = false; showCal(); });
  $("calx").addEventListener("click", function () { $("cal").hidden = true; });
  document.querySelectorAll("[data-m]").forEach(function (b) { b.addEventListener("click", function () { send("M," + b.dataset.m); }); });
  document.querySelectorAll("[data-k]").forEach(function (b) { b.addEventListener("click", function () { setCal(b.dataset.k, cal[b.dataset.k] ? 0 : 1); }); });
  document.querySelectorAll("[data-d]").forEach(function (b) {
    b.addEventListener("click", function () {
      var p = b.dataset.d.split(","), k = p[0], v = cal[k] + (+p[1]);
      setCal(k, k === "trim" ? Math.max(-30, Math.min(30, v)) : Math.max(0, Math.min(200, v)));
    });
  });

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
      } else if (p[0] === "C") {                   // C,左反轉,右反轉,左右對調,直走修正,起步速度
        cal = { revL: +p[1], revR: +p[2], swap: +p[3], trim: +p[4], minSpd: +p[5] }; showCal();
      } else if (p[0] === "R") {                   // R：車子要重新開機切成手把模式
        live = false; ws.onclose = null; setConn("切換成手把模式", "bad");
        banner("車子重新開機、改用手把（Wi-Fi 會中斷）。要再用手機：手把按 OPTIONS，或等 30 秒沒有手把連線");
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
    push();
  }
  // 手指一動就送（最快每 40 ms 一次），不用等下一次 0.1 秒心跳 → 手感比較跟手
  var sentT = 0, sentS = 0, sentMs = 0, pushTimer = null;
  function push() {
    if (thr === sentT && str === sentS) return;
    var wait = 40 - (Date.now() - sentMs);
    if (wait > 0) { if (!pushTimer) pushTimer = setTimeout(function () { pushTimer = null; push(); }, wait); return; }
    sendDrive();
  }
  function sendDrive() {
    send("D," + thr + "," + str);
    sentT = thr; sentS = str; sentMs = Date.now();
  }

  $("stop").addEventListener("click", function () { send("X"); if (DEMO) { locked = true; showLock(); } });
  // 按兩下才切換（不用 confirm()：跳出確認框時網頁會暫停送指令，車子以為手機斷線）
  var armTimer = null;
  $("tomode").addEventListener("click", function () {
    var b = this;
    if (DEMO) { banner("示範模式：在車上按這裡，車子會重新開機改用手把"); return; }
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
    sendDrive();
    if (DEMO && locked && Math.abs(thr) <= 8 && Math.abs(str) <= 8) { locked = false; showLock(); }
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

ControllerPtr padCtl = nullptr;           // 連線中的手把（Bluepad32），nullptr＝沒有
uint16_t padPrevBtn  = 0;                 // 上一次的按鍵（用來判斷「剛按下」）
uint16_t padPrevMisc = 0;
uint8_t  padPrevDpad = 0;
unsigned long lastReportMs = 0;           // 最後一次收到手把資料的時間
bool reqGearUp   = false;                 // 手把按了 R1
bool reqGearDown = false;                 // 手把按了 L1
bool reqStop     = false;                 // 手把按了 ✕
bool reqConnect  = false;                 // 手把剛連線
bool reqToWeb    = false;                 // 手把按了 OPTIONS：換 Wi-Fi 模式
bool reqToPad = false;                    // 手機按了「換手把模式」

int     owner       = -1;   // 連線中的手機（WebSocket 編號），-1＝沒有
int     cmdThrottle = 0;    // 網頁油門 -100～100，正＝前進
int     cmdSteer    = 0;    // 網頁轉向 -100～100，正＝往右
unsigned long lastCmdMs = 0;   // 最後一次收到手機指令的時間
unsigned long idleSinceMs = 0; // 從什麼時候開始沒有手把（手把模式）／沒有手機（Wi-Fi 模式）

uint8_t gear     = START_GEAR;
bool    locked   = true;   // true＝鎖住：油門和轉向都回中間才解鎖
bool    failSafe = true;   // true＝目前因斷線／逾時而停車
int     curL = 0, curR = 0;    // 目前左右輪 PWM（-255～255，正＝前進）
int     wantL = 0, wantR = 0;  // 要達到的左右輪 PWM（混控算出來的）
unsigned long lastMoveMs = 0;  // 上次由 stopAll() 停下來的時間
bool    testing = false;       // true＝正在試轉一個輪子
unsigned long testUntil = 0;   // 試轉到這個時間停
bool    cfgDirty = false;      // 設定改過、還沒寫進 NVS
bool    flashOn  = true;   // 鎖住閃爍：目前是亮的那半拍
unsigned long flashMs = 0;
bool    padDirty = false;  // 燈條顏色要重送給手把
bool    updating = false;  // true＝正在無線更新，不動馬達
unsigned long otaLastMs = 0;   // 最後一次收到更新資料的時間
size_t  otaShownKB = 0;        // 序列埠已印到的進度（KB）
unsigned long lastLoopMs = 0;

// ---------- OLED 顯示（選用：沒接 OLED 也照常運作） ----------
// 0.96 吋 128×64 OLED（SSD1306，I2C）：VCC→3V3、GND→GND、SCL→D4、SDA→RX2
// OLED 用 3.3 V 就能工作，直接接 ESP32。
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

// 一個輪子的速度條：中線往右＝前進、往左＝倒退
void oledWheel(int y, const char *name, int v) {
  char s[8];
  oled.drawStr(40, y + 7, name);
  oled.drawFrame(48, y, 56, 8);
  int w = 26L * abs(v) / 255;
  if (v > 0) oled.drawBox(76, y + 2, w, 4);
  if (v < 0) oled.drawBox(76 - w, y + 2, w, 4);
  oled.drawVLine(76, y - 1, 10);
  snprintf(s, sizeof(s), "%d", v);
  oled.drawStr(128 - oled.getStrWidth(s), y + 7, s);
}

// 行車畫面：左邊檔位大數字、右邊左右輪 PWM 與直走修正；status＝最下面一行（最多 21 個字）
void oledDrive(const char *title, const char *tag, const char *status) {
  char s[24];
  oled.clearBuffer();
  oledTitle(title, tag);
  oled.drawStr(0, 23, "GEAR");
  oled.setFont(u8g2_font_logisoso20_tn);  // 大數字
  snprintf(s, sizeof(s), "%d", gear + 1);
  oled.drawStr(0, 48, s);
  int w = oled.getStrWidth(s);
  oled.setFont(u8g2_font_6x10_tf);
  snprintf(s, sizeof(s), "/%d", GEAR_COUNT);
  oled.drawStr(w + 2, 48, s);
  oledWheel(16, "L", curL);
  oledWheel(29, "R", curR);
  snprintf(s, sizeof(s), "TRIM %+d%%", cfg.trim);
  oled.drawStr(40, 51, s);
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
  const char *status = testing         ? "MOTOR TEST"
                     : src == SRC_NONE ? wait
                     : failSafe        ? "NO SIGNAL: stop"
                     : locked          ? (src == SRC_PAD ? "LOCK: center sticks" : "LOCK: center both")
                     :                   "READY";
  oledDrive(mode == MODE_PAD ? "PAD MODE" : "WIFI MODE", mode == MODE_PAD ? "DIFF" : AP_SSID, status);
}

// ---------- 混控：搖桿 → 左右輪速度（純計算，不碰硬體） ----------
// 搖桿原始值 → -1～1；死區內＝0，出了死區從 0 開始
float stickNorm(int v, int dz, int full) {
  if (abs(v) <= dz) return 0;
  float x = (float)(abs(v) - dz) / (full - dz);
  if (x > 1) x = 1;
  return v > 0 ? x : -x;
}

// 一個輪子的比例 -1～1 → PWM -255～255（剛動就給 lo，最大到 top；slow＝這一輪要慢百分之幾）
int wheelPwm(float x, int lo, int top, int slow) {
  float m = fabsf(x);
  if (m < 0.02f) return 0;
  if (top < lo) top = lo;
  int p = lroundf((lo + m * (top - lo)) * (100 - slow) / 100.0f);
  return x > 0 ? p : -p;
}

// t＝油門、s＝轉向（-1～1，正＝前進／往右），結果放在 wantL、wantR
//   有油門：外側輪照油門轉，內側輪依轉向量減速（推到底＝0），倒車時同樣是內側輪慢
//   沒油門：左右輪一前一後，原地轉；spin＝原地轉用到最高速的百分之幾
//   trim：正＝往右修（右輪慢 trim%）、負＝往左修（左輪慢）
void mix(float t, float s, int lo, int top, int spin, int trim) {
  float l, r;
  if (t == 0) {
    l = s * spin / 100.0f;
    r = -l;
  } else {
    l = s < 0 ? t * (1 + s) : t;
    r = s > 0 ? t * (1 - s) : t;
  }
  wantL = wheelPwm(l, lo, top, trim < 0 ? -trim : 0);
  wantR = wheelPwm(r, lo, top, trim > 0 ? trim : 0);
}

// 加速斜坡：每次最多變 step；放開（want＝0）立刻停；換方向要先降到 0
int slew(int cur, int want, int step, int lo) {
  if (want == 0 || cur == want) return want;
  if (cur == 0) {                              // 起步：直接給起步速度，不浪費時間在推不動的 PWM
    int m = min(abs(want), lo);
    return want > 0 ? m : -m;
  }
  if ((cur > 0) != (want > 0)) return cur > 0 ? max(cur - step, 0) : min(cur + step, 0);
  return cur < want ? min(cur + step, want) : max(cur - step, want);
}
// ---------- 混控結束 ----------

// ---------- 馬達（TB6612 兩個通道） ----------
// 把 PWM -255～255 送到一個通道：正＝IN1 高、負＝IN2 高；0＝兩支都低（斷電滑行）
void channelWrite(uint8_t ch, uint8_t in1, uint8_t in2, int v) {
  if (v == 0) ledcWrite(ch, 0);
  digitalWrite(in1, v > 0 ? HIGH : LOW);
  digitalWrite(in2, v < 0 ? HIGH : LOW);
  if (v != 0) ledcWrite(ch, abs(v));          // 2.0 版核心：ledcWrite 用通道編號
}

// 左右輪速度 → 兩個通道（校正：左右對調、各自反轉）
void motorsWrite(int l, int r) {
  curL = l;
  curR = r;
  if (cfg.revL) l = -l;
  if (cfg.revR) r = -r;
  channelWrite(CH_A, PIN_AIN1, PIN_AIN2, cfg.swapLR ? r : l);
  channelWrite(CH_B, PIN_BIN1, PIN_BIN2, cfg.swapLR ? l : r);
}

// 立刻停車（兩輪斷電滑行）
void stopAll() {
  wantL = wantR = 0;
  if (curL != 0 || curR != 0) lastMoveMs = millis();
  motorsWrite(0, 0);
}

// 一個輪子這一輪迴圈的新速度：斜坡＋換方向先停 REVERSE_PAUSE_MS
int wheelStep(int cur, int want, int8_t &dir, unsigned long &stopMs) {
  if (cur == 0 && want != 0 && dir != 0 && (want > 0) != (dir > 0)
      && millis() - max(stopMs, lastMoveMs) < REVERSE_PAUSE_MS) return 0;
  int v = slew(cur, want, ACCEL_STEP, MIN_SPEED);
  if (v != 0) dir = v > 0 ? 1 : -1;
  else if (cur != 0) stopMs = millis();
  return v;
}

// 每 LOOP_MS 呼叫一次：讓目前速度往 wantL、wantR 靠近
void motorsUpdate() {
  static int8_t dirL = 0, dirR = 0;
  static unsigned long stopL = 0, stopR = 0;
  int l = wheelStep(curL, wantL, dirL, stopL);
  int r = wheelStep(curR, wantR, dirR, stopR);
  if (l != curL || r != curR) motorsWrite(l, r);
}

void setLocked(bool v);   // 定義在下面

// 試轉一個輪子 0.6 秒（1 檔最高速）；先停車、鎖住
void startTest(char which, int dir) {
  stopAll();
  setLocked(true);
  int v = max(GEAR_MAX[0], MIN_SPEED) * (dir < 0 ? -1 : 1);
  motorsWrite(which == 'L' ? v : 0, which == 'L' ? 0 : v);
  testUntil = millis() + TEST_MS;
  testing = true;
  Serial.printf("試轉%s輪：%s\n", which == 'L' ? "左" : "右", dir < 0 ? "倒退" : "前進");
}

// ---------- 告訴手機目前狀態（只在 Wi-Fi 模式有手機連著時） ----------
// S,檔位,鎖住,檔數,各檔最高速…
void sendStatus() {
  if (owner < 0) return;
  String s = "S," + String(gear + 1) + "," + (locked ? "1" : "0") + "," + String(GEAR_COUNT);
  for (uint8_t i = 0; i < GEAR_COUNT; i++) s += "," + String(GEAR_MAX[i]);
  ws.sendTXT(owner, s);
}

// C,左反轉,右反轉,左右對調,直走修正,起步速度
void sendCal() {
  if (owner < 0) return;
  String s = String("C,") + (cfg.revL ? 1 : 0) + "," + (cfg.revR ? 1 : 0) + "," + (cfg.swapLR ? 1 : 0)
           + "," + cfg.trim + "," + cfg.minSpd;
  ws.sendTXT(owner, s);
}

// 鎖住（有變化才通知手機與手把）
void setLocked(bool v) {
  if (locked == v) return;
  locked = v;
  sendStatus();
  padDirty = true;
}

// ---------- 設定：預設值、讀寫 NVS、檢查範圍 ----------
void cfgDefaults() {
  strlcpy(cfg.ssid, DEF_SSID, sizeof(cfg.ssid));
  strlcpy(cfg.pass, DEF_PASS, sizeof(cfg.pass));
  strlcpy(cfg.name, DEF_NAME, sizeof(cfg.name));
  strlcpy(cfg.host, DEF_HOST, sizeof(cfg.host));
  cfg.revL = cfg.revR = cfg.swapLR = false;
  cfg.trim = 0;
  cfg.spin = DEF_SPIN;
  cfg.gears = MAX_GEARS;
  for (uint8_t i = 0; i < MAX_GEARS; i++) cfg.gearMax[i] = DEF_GEAR_MAX[i];
  cfg.minSpd = DEF_MIN_SPEED;
}

bool validHost(const char *s) {
  size_t n = strlen(s);
  if (n < 1 || n > 31) return false;
  for (size_t i = 0; i < n; i++)
    if (!(islower(s[i]) || isdigit(s[i]) || s[i] == '-')) return false;
  return true;
}

// 改一項設定；錯了回傳原因（nullptr＝成功）
const char *cfgSet(const char *key, const char *val) {
  long v = atol(val);
  size_t n = strlen(val);
  if (!strcmp(key, "ssid")) {
    if (n < 1 || n > 32) return "length 1-32";
    strlcpy(cfg.ssid, val, sizeof(cfg.ssid));
  } else if (!strcmp(key, "pass")) {
    if (n < 8 || n > 63) return "length 8-63";
    strlcpy(cfg.pass, val, sizeof(cfg.pass));
  } else if (!strcmp(key, "name")) {
    if (n < 1 || n > 32) return "length 1-32";
    strlcpy(cfg.name, val, sizeof(cfg.name));
  } else if (!strcmp(key, "host")) {
    if (!validHost(val)) return "a-z 0-9 - only, 1-31";
    strlcpy(cfg.host, val, sizeof(cfg.host));
  } else if (!strcmp(key, "revL")) {
    cfg.revL = v != 0;
  } else if (!strcmp(key, "revR")) {
    cfg.revR = v != 0;
  } else if (!strcmp(key, "swap")) {
    cfg.swapLR = v != 0;
  } else if (!strcmp(key, "trim")) {
    if (v < -TRIM_LIMIT || v > TRIM_LIMIT) return "range -30..30";
    cfg.trim = v;
  } else if (!strcmp(key, "spin")) {
    if (v < 10 || v > 100) return "range 10-100";
    cfg.spin = v;
  } else if (!strcmp(key, "gears")) {
    if (v < 1 || v > MAX_GEARS) return "range 1-3";
    cfg.gears = v;
  } else if (key[0] == 'g' && key[1] >= '1' && key[1] < '1' + MAX_GEARS && key[2] == '\0') {
    if (v < 0 || v > 255) return "range 0-255";
    cfg.gearMax[key[1] - '1'] = v;
  } else if (!strcmp(key, "minSpd")) {
    if (v < 0 || v > 200) return "range 0-200";
    cfg.minSpd = v;
  } else {
    return "unknown key";
  }
  if (gear >= GEAR_COUNT) gear = GEAR_COUNT - 1;
  cfgDirty = true;             // 停車時才寫進 NVS（寫入會卡住幾毫秒，不在行進中做）
  return nullptr;
}

void cfgLoad() {
  cfgDefaults();
  prefs.begin(NVS_NAME, true);    // 唯讀打開；沒存過就全部用預設
  if (prefs.isKey("ssid")) {
    prefs.getString("ssid", cfg.ssid, sizeof(cfg.ssid));
    prefs.getString("pass", cfg.pass, sizeof(cfg.pass));
    prefs.getString("name", cfg.name, sizeof(cfg.name));
    prefs.getString("host", cfg.host, sizeof(cfg.host));
    cfg.revL   = prefs.getBool("revL", false);
    cfg.revR   = prefs.getBool("revR", false);
    cfg.swapLR = prefs.getBool("swap", false);
    cfg.trim   = prefs.getInt("trim", 0);
    cfg.spin   = prefs.getInt("spin", DEF_SPIN);
    cfg.gears  = prefs.getUChar("gears", MAX_GEARS);
    prefs.getBytes("gearMax", cfg.gearMax, sizeof(cfg.gearMax));
    cfg.minSpd = prefs.getUChar("minSpd", DEF_MIN_SPEED);
  }
  prefs.end();
  // 存的值壞掉（或超出範圍）就改回預設
  if (cfg.trim < -TRIM_LIMIT || cfg.trim > TRIM_LIMIT) cfg.trim = 0;
  if (cfg.spin < 10 || cfg.spin > 100) cfg.spin = DEF_SPIN;
  if (cfg.gears < 1 || cfg.gears > MAX_GEARS) cfg.gears = MAX_GEARS;
  if (strlen(cfg.ssid) < 1) strlcpy(cfg.ssid, DEF_SSID, sizeof(cfg.ssid));
  if (strlen(cfg.pass) < 8) strlcpy(cfg.pass, DEF_PASS, sizeof(cfg.pass));
  if (!validHost(cfg.host)) strlcpy(cfg.host, DEF_HOST, sizeof(cfg.host));
}

void cfgSave() {
  cfgDirty = false;
  prefs.begin(NVS_NAME, false);
  prefs.putString("ssid", cfg.ssid);
  prefs.putString("pass", cfg.pass);
  prefs.putString("name", cfg.name);
  prefs.putString("host", cfg.host);
  prefs.putBool("revL", cfg.revL);
  prefs.putBool("revR", cfg.revR);
  prefs.putBool("swap", cfg.swapLR);
  prefs.putInt("trim", cfg.trim);
  prefs.putInt("spin", cfg.spin);
  prefs.putUChar("gears", cfg.gears);
  prefs.putBytes("gearMax", cfg.gearMax, sizeof(cfg.gearMax));
  prefs.putUChar("minSpd", cfg.minSpd);
  prefs.end();
  Serial.println("設定已存");
}

// JSON 字串（跳脫 " 和 \，控制字元略過）
String jsonStr(const char *s) {
  String o = "\"";
  for (; *s; s++) {
    if (*s == '"' || *s == '\\') { o += '\\'; o += *s; }
    else if ((uint8_t)*s >= 0x20) o += *s;
  }
  return o + "\"";
}

// @cfg {JSON}：目前設定
void printCfg() {
  String s = "@cfg {\"fw\":" + jsonStr(FW_VERSION) + ",\"drive\":\"diff\",\"mode\":\"" + (mode == MODE_PAD ? "pad" : "wifi") +
             "\",\"ssid\":" + jsonStr(cfg.ssid) + ",\"name\":" + jsonStr(cfg.name) + ",\"host\":" + jsonStr(cfg.host) +
             ",\"revL\":" + (cfg.revL ? 1 : 0) + ",\"revR\":" + (cfg.revR ? 1 : 0) + ",\"swap\":" + (cfg.swapLR ? 1 : 0) +
             ",\"trim\":" + cfg.trim + ",\"spin\":" + cfg.spin + ",\"gears\":" + cfg.gears + ",\"g\":[";
  for (uint8_t i = 0; i < MAX_GEARS; i++) s += String(i ? "," : "") + cfg.gearMax[i];
  s += "],\"minSpd\":" + String(cfg.minSpd) + "}";
  Serial.println(s);
}

// 直走修正 ±1%（手把方向鍵）
void nudgeTrim(int d) {
  cfg.trim = constrain(cfg.trim + d, -TRIM_LIMIT, TRIM_LIMIT);
  cfgDirty = true;
  sendCal();
  Serial.printf("直走修正 %+d%%\n", cfg.trim);
}

// 一行序列埠指令（@ 開頭）
void handleCommand(char *line) {
  char *cmd = strtok(line, " ");
  char *arg = strtok(nullptr, "");          // 其餘整段（ssid、name 可以有空白）
  if (!cmd) return;
  if (!strcmp(cmd, "@get")) {
    printCfg();
  } else if (!strcmp(cmd, "@set")) {
    char *key = arg ? strtok(arg, " ") : nullptr;
    char *val = key ? strtok(nullptr, "") : nullptr;
    if (!key || !val) { Serial.println("@err set usage: @set key value"); return; }
    const char *e = cfgSet(key, val);
    if (e) Serial.printf("@err %s %s\n", key, e);
    else { Serial.printf("@ok %s\n", key); sendStatus(); sendCal(); }
  } else if (!strcmp(cmd, "@motor")) {
    char which = arg ? toupper(arg[0]) : 0;
    if (which != 'L' && which != 'R') { Serial.println("@err motor usage: @motor L 1"); return; }
    startTest(which, atoi(arg + 1) < 0 ? -1 : 1);
    Serial.printf("@ok motor %c\n", which);
  } else if (!strcmp(cmd, "@defaults")) {
    stopAll();
    cfgDefaults();
    if (gear >= GEAR_COUNT) gear = GEAR_COUNT - 1;
    cfgSave();
    printCfg();
  } else if (!strcmp(cmd, "@reboot")) {
    Serial.println("@ok reboot");
    stopAll();
    if (cfgDirty) cfgSave();
    delay(200);
    ESP.restart();
  } else {
    Serial.printf("@err %s unknown command\n", cmd);
  }
}

// 收序列埠資料，湊滿一行就執行（不是 @ 開頭的行不理）
void serialPoll() {
  static char buf[128];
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

// ---------- 換模式：停車 → 記下模式和檔位 → 重新開機 ----------
void switchMode(Mode to) {
  stopAll();
  if (cfgDirty) cfgSave();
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

// ---------- 手把回呼（Bluepad32 在 BP32.update() 裡呼叫，也就是在 loop() 裡） ----------
void onPadConnect(ControllerPtr c) {
  if (mode != MODE_PAD || padCtl != nullptr) {   // Wi-Fi 模式不接手把；已經有一支就拒絕第二支
    Serial.println(mode != MODE_PAD ? "Wi-Fi 模式不接手把：斷開" : "已經有一支手把：斷開新的這支");
    c->disconnect();
    return;
  }
  padCtl = c;
  padPrevBtn = padPrevMisc = padPrevDpad = 0;
  lastReportMs = millis();
  reqConnect = true;
  ControllerProperties p = c->getProperties();
  Serial.printf("手把已連線：%s（%02x:%02x:%02x:%02x:%02x:%02x）\n", c->getModelName().c_str(),
                p.btaddr[0], p.btaddr[1], p.btaddr[2], p.btaddr[3], p.btaddr[4], p.btaddr[5]);
}

void onPadDisconnect(ControllerPtr c) {
  if (c != padCtl) return;
  padCtl = nullptr;
  Serial.println("手把已斷線");
}

// 讀手把：記下收到資料的時間，按鍵「剛按下」時設定要求（換檔、急停、換模式）
void readPad() {
  if (padCtl == nullptr || !padCtl->isConnected() || !padCtl->hasData()) return;
  lastReportMs = millis();
  uint16_t btn  = padCtl->buttons();
  uint16_t misc = padCtl->miscButtons();
  uint16_t down = btn & ~padPrevBtn;
  uint16_t mdown = misc & ~padPrevMisc;
  padPrevBtn = btn;
  padPrevMisc = misc;
  uint8_t dpad  = padCtl->dpad();
  uint8_t ddown = dpad & ~padPrevDpad;
  padPrevDpad = dpad;
  if (ddown & DPAD_RIGHT) nudgeTrim(1);                // 方向鍵 →：往右修
  if (ddown & DPAD_LEFT)  nudgeTrim(-1);               // 方向鍵 ←：往左修
  if (down & BUTTON_SHOULDER_R)  reqGearUp   = true;   // R1
  if (down & BUTTON_SHOULDER_L)  reqGearDown = true;   // L1
  if (down & BUTTON_A)           reqStop     = true;   // ✕（Bluepad32 把 ✕ 對應到 A）
  if (mdown & MISC_BUTTON_START) reqToWeb    = true;   // OPTIONS
}

// ---------- 手把燈條：檔位顏色；鎖住時亮暗交替（Bluepad32 沒有閃爍指令，自己切） ----------
void sendOutput() {
  const uint8_t *c = GEAR_COLOR[gear];
  if (locked && !flashOn) padCtl->setColorLED(0, 0, 0);
  else                    padCtl->setColorLED(c[0], c[1], c[2]);
}

// 手把震一下（Bluepad32 自己計時停止）
void buzz() {
  if (padCtl) padCtl->playDualRumble(0, RUMBLE_MS, RUMBLE_LEVEL / 2, RUMBLE_LEVEL);
}

void showGear() {
  Serial.printf("速度 %u 檔（最高 %u）\n", gear + 1, GEAR_MAX[gear]);
  sendStatus();
  padDirty = true;
}

// 急停：鎖住，油門和轉向放回中間後才會再動
void emergencyStop(const char *who) {
  locked = true;
  cmdThrottle = cmdSteer = 0;
  stopAll();
  sendStatus();
  buzz();
  Serial.printf("緊急停車（%s）：搖桿放回中間後才會再動\n", who);
}

// ---------- 無線更新（Wi-Fi 模式） ----------
// 更新開始：停車、鎖住、斷開手機（第一次收到更新進度時執行）
void otaBegin() {
  updating = true;
  testing = false;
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
        sendCal();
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
      char msg[32] = "";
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
      } else if (msg[0] == 'M') {      // M,L／M,R：試轉一個輪子
        if (!testing && (msg[2] == 'L' || msg[2] == 'R')) startTest(msg[2], 1);
      } else if (msg[0] == 'C') {      // C,名稱,值：馬達校正（只開放這幾項）
        char *key = strtok(msg + 2, ",");
        char *val = key ? strtok(nullptr, ",") : nullptr;
        if (key && val && (!strcmp(key, "revL") || !strcmp(key, "revR") || !strcmp(key, "swap")
                           || !strcmp(key, "trim") || !strcmp(key, "minSpd"))) {
          if (key[0] == 'r' || key[0] == 's') { stopAll(); setLocked(true); }   // 改方向前先停車
          cfgSet(key, val);
          sendCal();
        }
      } else if (msg[0] == 'P') {      // 換手把模式（在 loop() 裡執行）
        reqToPad = true;
      }
      break;
    }

    default:
      break;
  }
}

// ---------- 開機：手把模式 ----------
void startPadMode() {
  BP32.enableNewBluetoothConnections(ALLOW_NEW_PADS);
  const uint8_t *a = BP32.localBdAddress();
  Serial.printf("ESP32 藍牙位址：%02x:%02x:%02x:%02x:%02x:%02x\n", a[0], a[1], a[2], a[3], a[4], a[5]);
  Serial.println("手把模式：按 PS 鍵連線（第一次配對：按住 SHARE 再按住 PS，燈條快速雙閃）；OPTIONS 換 Wi-Fi 模式");
  Serial.printf("%lu 秒沒有手把連線，會自動換成 Wi-Fi 模式\n", PAD_IDLE_MS / 1000);
}

// ---------- 開機：Wi-Fi 模式（藍牙仍在背景，但不接受新手把） ----------
void startWebMode() {
  BP32.enableNewBluetoothConnections(false);

  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS, AP_CHANNEL);
  // 藍牙和 Wi-Fi 共用天線時，Wi-Fi 一定要保留省電模式（setSleep(false) 會讓系統當掉）
  // Wi-Fi 模式不用手把：天線時間優先給 Wi-Fi，手機指令延遲比較小
  esp_coex_preference_set(ESP_COEX_PREFER_WIFI);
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
  // 最先把 6 支控制腳設成 LOW，馬達確定停住
  for (uint8_t p : { PIN_PWMA, PIN_AIN1, PIN_AIN2, PIN_PWMB, PIN_BIN1, PIN_BIN2 }) {
    pinMode(p, OUTPUT);
    digitalWrite(p, LOW);
  }

  // 2.0 版核心的 LEDC 寫法：先設定通道（頻率、解析度），再把腳位接到通道
  ledcSetup(CH_A, MOTOR_FREQ, MOTOR_BITS);
  ledcAttachPin(PIN_PWMA, CH_A);
  ledcSetup(CH_B, MOTOR_FREQ, MOTOR_BITS);
  ledcAttachPin(PIN_PWMB, CH_B);
  cfgLoad();                    // 校正與設定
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
  BP32.setup(&onPadConnect, &onPadDisconnect);
  BP32.enableVirtualDevice(false);   // 不要把觸控板當成滑鼠
  if (FORGET_PADS) {
    BP32.forgetBluetoothKeys();
    Serial.println("已忘記所有配對過的手把（FORGET_PADS）");
  }
  if (mode == MODE_PAD) startPadMode();
  else                  startWebMode();
  printCfg();
  idleSinceMs = millis();
}

void loop() {
  if (BP32.update()) readPad();   // 手把資料、連線／斷線回呼（兩種模式都要呼叫）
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

  serialPoll();             // 序列埠 @ 指令
  oledTick();               // 更新 OLED 畫面

  if (testing) {            // 試轉一個輪子：時間到就停，這段時間不接受遙控
    if ((long)(millis() - testUntil) < 0) return;
    testing = false;
    stopAll();
  }
  if (cfgDirty && curL == 0 && curR == 0) cfgSave();   // 車子停著才寫 NVS

  unsigned long now = millis();
  if (now - lastLoopMs < LOOP_MS) return;
  lastLoopMs = now;

  bool pad = padCtl != nullptr && padCtl->isConnected();   // Wi-Fi 模式不接手把，一定是 false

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
    Serial.println(src == SRC_PAD ? "控制：手把" : src == SRC_WEB ? "控制：手機網頁" : "沒有遙控：停車");
  }

  // 4. 手把按鍵（換檔、急停）
  if (reqConnect)  { reqConnect = false; showGear(); buzz(); }
  if (reqGearUp)   { reqGearUp = false;   if (gear < GEAR_COUNT - 1) gear++; showGear(); }
  if (reqGearDown) { reqGearDown = false; if (gear > 0) gear--;              showGear(); }
  if (reqStop)     { reqStop = false; emergencyStop("手把"); }

  // 5. 控制中的一方斷線或太久沒資料 → 停車、鎖住
  unsigned long last = src == SRC_PAD ? lastReportMs : lastCmdMs;
  now = millis();                     // 先讀最後收到的時間，再讀現在時間
  if (src == SRC_NONE || now - last > SIGNAL_TIMEOUT_MS) {
    if (!failSafe && src != SRC_NONE) Serial.println("沒有遙控訊號：停車");
    failSafe = true;
    setLocked(true);
    stopAll();
  } else {
    failSafe = false;

    // 6. 讀輸入：手把搖桿約 -508～512、網頁 -100～100（都換成正＝前進／往右）
    int throttle, steer, dz, full;
    if (src == SRC_PAD) {
      throttle = -padCtl->axisY();      // Bluepad32 的 Y 軸往上推是負值，反號
      steer = padCtl->axisRX();
      dz = PAD_DEADZONE; full = PAD_FULL;
    } else {
      throttle = cmdThrottle;
      steer = cmdSteer;
      dz = WEB_DEADZONE; full = 100;
    }
    float t = stickNorm(throttle, dz, full), s = stickNorm(steer, dz, full);

    // 7. 鎖住時油門和轉向都要先回中間（只推轉向也會原地轉，所以兩個都要看）
    if (locked) {
      if (t == 0 && s == 0) {
        setLocked(false);
        Serial.println("已解鎖，可以開車");
      }
      stopAll();
    } else {
      // 8. 混控：算出左右輪速度，再用斜坡慢慢靠過去
      mix(t, s, MIN_SPEED, GEAR_MAX[gear], cfg.spin, cfg.trim);
      motorsUpdate();
    }
  }

  // 9. 燈條：鎖住時每 FLASH_MS 亮暗切換；有變化才送給手把
  if (locked && pad && now - flashMs >= FLASH_MS) {
    flashMs = now;
    flashOn = !flashOn;
    padDirty = true;
  } else if (!locked && !flashOn) {
    flashOn = true;
    padDirty = true;
  }
  if (padDirty && pad) {
    padDirty = false;
    sendOutput();
  }
}
