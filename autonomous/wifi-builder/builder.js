/* Wi-Fi 遙控程式產生器：設定、檢查、產生遙控頁與 ESP32 程式（純函式，瀏覽器與 node 共用） */
(function (root) {
  "use strict";

  var DEFAULT_CFG = {
    mode: "dual",                          // dual 雙搖桿｜single 單搖桿｜buttons 方向按鈕
    wifiMode: "ap",                        // ap 車子自己開基地台｜sta 連到現有的 Wi-Fi
    ssid: "Car-01", pass: "12345678", channel: 6,
    hostname: "car01",                     // 連現有 Wi-Fi 時的網址名稱（http://car01.local）
    title: "Car-01",                       // 遙控頁上顯示的車名
    color: "blue",                         // 遙控頁主題色
    keyboard: true,                        // 電腦鍵盤也能開
    gears: "120, 180, 255", startGear: 1,
    pinPwm: 25, pinDir: 26, pinServo: 27, pinAin2: 33,  // pinAin2＝TB6612 AIN2
    forwardDir: "HIGH",
    center: 90, left: 60, right: 120,
    servoMinUs: 500, servoMaxUs: 2400,
    minSpeed: 70, deadzone: 8,
    timeoutMs: 500, reversePauseMs: 100,
    aux1On: false, aux1Name: "車燈", aux1Pin: 4, aux1Type: "toggle",
    aux2On: false, aux2Name: "喇叭", aux2Pin: 13, aux2Type: "hold",
    aux3On: false, aux3Name: "A", aux3Pin: 14, aux3Type: "toggle",
    aux4On: false, aux4Name: "B", aux4Pin: 32, aux4Type: "toggle",
    ota: false,                            // 無線更新程式（OTA）
    otaIde: true,                          // 也讓 Arduino IDE 直接從網路連接埠上傳（ArduinoOTA）
    otaPass: "car12345",                   // 更新密碼（瀏覽器 /update 帳號 admin，IDE 上傳也用這組）
    fwVersion: "1.0",                      // 程式版本，顯示在遙控頁上
    oled: false, oledChip: "ssd1306",     // OLED 顯示（選用）：ssd1306 0.96 吋｜sh1106 1.3 吋
    pinSda: 16, pinScl: 4,                // OLED 的 I2C 腳位
    sketch: "wifi_car"
  };

  var MODES = {
    dual:    { name: "雙搖桿", en: "Dual Slider", desc: "左邊直條控制油門、右邊橫條控制轉向，兩根拇指同時操作（推越多越快、彎越大）。" },
    single:  { name: "單搖桿", en: "Single Stick", desc: "一個圓形搖桿：上下是油門、左右是轉向，一根手指就能開，另一手按換檔、急停。" },
    buttons: { name: "方向按鈕", en: "Arrow Buttons", desc: "▲ 前進、▼ 倒車、◀ ▶ 左右轉，按住才動，速度固定為目前檔位的最高速，適合初學者。" }
  };

  var THEMES = {
    blue:   { name: "藍", accent: "#3b82f6", k1: "#60a5fa", k2: "#1d4ed8" },
    green:  { name: "綠", accent: "#22c55e", k1: "#4ade80", k2: "#15803d" },
    orange: { name: "橘", accent: "#f97316", k1: "#fb923c", k2: "#c2410c" },
    purple: { name: "紫", accent: "#a855f7", k1: "#c084fc", k2: "#7e22ce" },
    teal:   { name: "青", accent: "#14b8a6", k1: "#2dd4bf", k2: "#0f766e" }
  };

  var AUX_N = 4;

  // ESP32 DevKit（30 pin）建議可用的輸出腳
  var PINS = [4, 13, 14, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33];
  var PIN_LABEL = { 16: "RX2", 17: "TX2" };
  var BAD_PIN = {
    0: "開機設定腳", 2: "開機設定腳", 5: "開機設定腳", 12: "開機設定腳（被上拉會開不了機）", 15: "開機設定腳",
    1: "USB 序列埠", 3: "USB 序列埠", 6: "內部快閃記憶體", 7: "內部快閃記憶體", 8: "內部快閃記憶體",
    9: "內部快閃記憶體", 10: "內部快閃記憶體", 11: "內部快閃記憶體",
    34: "只能輸入", 35: "只能輸入", 36: "只能輸入", 39: "只能輸入"
  };
  function pinLabel(n) { n = Number(n); return PIN_LABEL[n] || ("D" + n); }

  function num(v, d) { var n = Number(v); return isFinite(n) ? n : d; }
  function int(v, d) { return Math.round(num(v, d)); }
  function parseGears(s) { return String(s == null ? "" : s).split(/[\s,，、]+/).filter(Boolean).map(Number); }

  function sanitizeName(s) {
    var n = String(s || "").trim().replace(/[^A-Za-z0-9_]/g, "_").replace(/_+/g, "_").slice(0, 60);
    if (!/^[A-Za-z]/.test(n)) n = "wifi_" + n;
    return n.replace(/_$/, "") || "wifi_car";
  }

  function utf8Len(s) { var n = 0; for (var i = 0; i < s.length; i++) { var k = s.charCodeAt(i); n += k < 0x80 ? 1 : k < 0x800 ? 2 : (k >= 0xD800 && k <= 0xDBFF) ? (i++, 4) : 3; } return n; }
  function hasCtrl(s) { return /[\u0000-\u001f\u007f]/.test(s); }
  function cstr(s) { return String(s).replace(/[\u0000-\u001f\u007f]/g, "").replace(/\\/g, "\\\\").replace(/"/g, "\\\""); }
  function cmt(s) { return String(s).replace(/[\u0000-\u001f\u007f]/g, " ").replace(/\*\//g, "* /"); }
  function esc(s) { return String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;"); }

  // 整理設定：補預設、轉型（validate、genPage、genCode 都先呼叫）
  function norm(cfg) {
    var c = Object.assign({}, DEFAULT_CFG, cfg || {});
    if (!MODES[c.mode]) c.mode = "dual";
    c.wifiMode = c.wifiMode === "sta" ? "sta" : "ap";
    if (!THEMES[c.color]) c.color = "blue";
    ["channel", "startGear", "pinPwm", "pinDir", "pinServo", "pinAin2", "center", "left", "right", "servoMinUs", "servoMaxUs",
     "minSpeed", "deadzone", "timeoutMs", "reversePauseMs"].forEach(function (k) { c[k] = int(c[k], DEFAULT_CFG[k]); });
    c.ssid = String(c.ssid == null ? "" : c.ssid);
    c.pass = String(c.pass == null ? "" : c.pass);
    c.hostname = String(c.hostname || "").trim().toLowerCase();
    c.title = String(c.title == null ? "" : c.title).trim();
    c.forwardDir = c.forwardDir === "LOW" ? "LOW" : "HIGH";
    c.keyboard = !!c.keyboard;
    c.gearList = parseGears(c.gears).map(function (v) { return Math.round(v); });
    c.hasGears = c.gearList.length > 1;
    c.sketch = sanitizeName(c.sketch);
    oledNorm(c);
    c.releaseMs = Math.max(3000, c.timeoutMs + 1000);
    c.ota = !!c.ota;
    c.otaIde = c.ota && !!c.otaIde;
    c.otaPass = String(c.otaPass == null ? "" : c.otaPass);
    c.fwVersion = String(c.fwVersion == null ? "" : c.fwVersion).trim();
    c.useHost = c.wifiMode === "sta" || c.otaIde;   // 需要網址名稱（mDNS）
    c.aux = [];
    for (var i = 1; i <= AUX_N; i++) {
      if (!c["aux" + i + "On"]) continue;
      c.aux.push({ slot: i, name: String(c["aux" + i + "Name"] == null ? "" : c["aux" + i + "Name"]).trim(),
                   pin: int(c["aux" + i + "Pin"], DEFAULT_CFG["aux" + i + "Pin"]), hold: c["aux" + i + "Type"] === "hold" });
    }
    return c;
  }

  function validate(cfg) {
    var c = norm(cfg), w = [];
    var ap = c.wifiMode === "ap";
    var nm = ap ? "Wi-Fi 名稱" : "要連的 Wi-Fi 名稱";
    if (!c.ssid.length) w.push(nm + "不能空白。");
    else if (utf8Len(c.ssid) > 32) w.push(nm + "太長（最多 32 個位元組，中文一個字算 3 個）。");
    if (hasCtrl(c.ssid)) w.push(nm + "不能有換行等控制字元。");
    if (ap) {
      if (c.pass.length < 8 || c.pass.length > 63) w.push("Wi-Fi 密碼要 8～63 個字（少於 8 個字基地台開不起來）。");
      if (c.channel < 1 || c.channel > 13) w.push("Wi-Fi 頻道要在 1～13。");
    } else {
      if (c.pass.length && (c.pass.length < 8 || c.pass.length > 63)) w.push("Wi-Fi 密碼要 8～63 個字（沒有密碼的網路就留空白）。");
    }
    if (c.useHost && !/^[a-z0-9]([a-z0-9-]{0,22}[a-z0-9])?$/.test(c.hostname)) w.push("網址名稱只能用英文小寫、數字和 -（1～24 個字，頭尾不能是 -），例如 car01。");
    if (c.ota) {
      if (!/^[\x21-\x7e]{8,32}$/.test(c.otaPass)) w.push("更新密碼要 8～32 個英文、數字或半形符號（不能有空白）。");
      if (!/^[A-Za-z0-9._-]{1,12}$/.test(c.fwVersion)) w.push("程式版本只能用英文、數字和 . _ -（1～12 個字），例如 1.0。");
    }
    if (/[^\x20-\x7e]/.test(c.pass)) w.push("Wi-Fi 密碼只能用英文、數字和半形符號。");
    if (!c.title.length || c.title.length > 20) w.push("車名要 1～20 個字。");
    if (hasCtrl(c.title)) w.push("車名不能有換行等控制字元。");

    var pins = [["PWM1", c.pinPwm], ["DIR1", c.pinDir], ["伺服", c.pinServo], ["AIN2", c.pinAin2]];
    c.aux.forEach(function (a) { pins.push(["自訂按鈕「" + (a.name || a.slot) + "」", a.pin]); });
    pins.forEach(function (p) {
      if (BAD_PIN[p[1]]) w.push(p[0] + "：GPIO" + p[1] + "（" + BAD_PIN[p[1]] + "）不能當輸出。");
      else if (PINS.indexOf(p[1]) < 0) w.push(p[0] + "：GPIO" + p[1] + " 不在 ESP32 DevKit 建議可用的腳位清單裡。");
    });
    for (var i = 0; i < pins.length; i++) for (var j = i + 1; j < pins.length; j++)
      if (pins[i][1] === pins[j][1]) w.push(pins[i][0] + "和" + pins[j][0] + "不能用同一個腳位（GPIO" + pins[i][1] + "）。");

    oledValidate(c, w, pins);

    ["center", "left", "right"].forEach(function (k) { if (c[k] < 0 || c[k] > 180) w.push("伺服角度要在 0～180。"); });
    if (c.servoMinUs >= c.servoMaxUs) w.push("伺服脈寬：0° 的脈寬要小於 180° 的脈寬。");
    if (c.servoMinUs < 300 || c.servoMaxUs > 2800) w.push("伺服脈寬請設在 300～2800 µs 之間。");

    var g = c.gearList;
    if (g.length < 1 || g.length > 5) w.push("檔位最高速度要填 1～5 個數字，用逗號隔開（例如 120, 180, 255）。");
    if (g.some(function (v) { return !(v >= 1 && v <= 255); })) w.push("各檔最高速度要是 1～255 的數字。");
    if (c.mode !== "buttons" && g.some(function (v) { return v < c.minSpeed; })) w.push("各檔最高速度不能小於最低速度 MIN_SPEED（" + c.minSpeed + "）。");
    if (c.startGear < 1 || c.startGear > Math.max(1, g.length)) w.push("開機檔位要在 1～" + Math.max(1, g.length) + " 之間。");
    if (c.mode !== "buttons") {
      if (c.minSpeed < 0 || c.minSpeed > 255) w.push("最低速度要在 0～255。");
      if (c.deadzone < 0 || c.deadzone > 50) w.push("死區要在 0～50。");
    }
    if (c.timeoutMs < 300 || c.timeoutMs > 5000) w.push("斷訊停車時間請設在 300～5000 ms（遙控頁每 100 ms 送一次指令）。");
    if (c.reversePauseMs < 0 || c.reversePauseMs > 2000) w.push("換向停頓請設在 0～2000 ms。");

    c.aux.forEach(function (a) {
      if (!a.name.length || a.name.length > 8) w.push("自訂按鈕 " + a.slot + " 的名稱要 1～8 個字。");
      if (hasCtrl(a.name)) w.push("自訂按鈕 " + a.slot + " 的名稱不能有換行等控制字元。");
    });
    return w.filter(function (v, k, a) { return a.indexOf(v) === k; });
  }

  function speedText(c) { return c.gearList.join("／"); }
  function neutralText(c) { return c.mode === "buttons" ? "放開 ▲▼" : c.mode === "single" ? "搖桿放回中間" : "油門放回中間"; }
  function url(c) { return c.wifiMode === "ap" ? "http://192.168.4.1" : "http://" + c.hostname + ".local"; }

  // 遙控頁操作對照（產生器頁面與程式註解共用）
  function keyMap(cfg) {
    var c = norm(cfg), rows = [];
    if (c.mode === "dual") { rows.push(["左邊直條", "油門：往上推前進、往下拉倒車，推越多越快；放開回中間＝停"]); rows.push(["右邊橫條", "轉向：推越多彎越大，放開回正"]); }
    if (c.mode === "single") { rows.push(["搖桿 上／下", "油門：往上推前進、往下拉倒車，推越多越快"]); rows.push(["搖桿 左／右", "轉向：推越多彎越大；放開回中間＝停車、回正"]); }
    if (c.mode === "buttons") { rows.push(["▲／▼", "按住前進／倒車，速度＝目前檔位的最高速"]); rows.push(["◀／▶", "按住左轉／右轉（轉到設定的最大角度），放開回正"]); }
    if (c.hasGears) rows.push(["1～" + c.gearList.length, "換速度檔（最高速 " + speedText(c) + "）"]);
    rows.push(["急停", "馬上停車、方向盤回正；" + neutralText(c) + "後才會再動"]);
    c.aux.forEach(function (a) { rows.push([a.name || ("按鈕 " + a.slot), (a.hold ? "按住時" : "按一下切換") + " " + pinLabel(a.pin) + "（GPIO" + a.pin + "）" + (a.hold ? "輸出 HIGH，放開變 LOW" : "HIGH／LOW")]); });
    if (c.keyboard) rows.push(["電腦鍵盤", "W／S 或 ↑／↓ 油門、A／D 或 ←／→ 轉向、空白鍵 急停" + (c.hasGears ? "、數字鍵 換檔" : "")]);
    if (c.ota) rows.push(["更新程式", "右上角連結開 " + url(c) + "/update，上傳 .bin 就能無線更新（帳號 admin）" + (c.otaIde ? "；Arduino IDE 也能選網路連接埠 " + c.hostname + " 直接上傳" : "") + "；更新時車子自動停住"]);
    return rows;
  }

  // ---------- 遙控頁（手機打開的那一頁） ----------
  function genPage(cfg) {
    var c = norm(cfg), L = [];
    function p(s) { L.push(s); }
    var m = c.mode, th = THEMES[c.color], n = c.gearList.length;
    var start = Math.min(Math.max(1, c.startGear), Math.max(1, n));
    var aux = c.aux.map(function (a) { return { n: a.name, h: a.hold ? 1 : 0 }; });
    var auxJson = JSON.stringify(aux).replace(/</g, "\\u003c");
    var title = esc(c.title || "Wi-Fi 遙控車");

    p("<!DOCTYPE html>");
    p("<html lang=\"zh-Hant\">");
    p("<head>");
    p("<meta charset=\"UTF-8\">");
    p("<meta name=\"viewport\" content=\"width=device-width, initial-scale=1, maximum-scale=1, user-scalable=no, viewport-fit=cover\">");
    p("<title>" + title + " 遙控</title>");
    p("<style>");
    p("  :root { --bg:#0b1220; --panel:#131f2e; --line:#26364a; --fg:#e2e8f0; --muted:#94a3b8; --accent:" + th.accent + "; --red:#ef4444; --amber:#f59e0b; }");
    p("  * { box-sizing:border-box; -webkit-tap-highlight-color:transparent; }");
    p("  html, body { margin:0; height:100%; background:var(--bg); color:var(--fg); font-family:system-ui,-apple-system,\"Noto Sans TC\",\"Microsoft JhengHei\",sans-serif; overscroll-behavior:none; }");
    p("  body { display:flex; flex-direction:column; padding:max(10px, env(safe-area-inset-top)) 12px max(10px, env(safe-area-inset-bottom)); gap:10px; user-select:none; -webkit-user-select:none; touch-action:none; }");
    p("  header { display:flex; align-items:center; gap:10px; flex-wrap:wrap; font-size:15px; }");
    p("  header b.name { font-size:17px; }");
    p("  .pill { padding:3px 10px; border-radius:999px; border:1px solid var(--line); background:var(--panel); color:var(--muted); font-size:13px; }");
    p("  .pill.ok { color:#86efac; border-color:rgba(34,197,94,.5); }");
    p("  .pill.bad { color:#fca5a5; border-color:rgba(239,68,68,.5); }");
    p("  .spacer { flex:1; }");
    if (c.ota) p("  a.pill { color:var(--fg); text-decoration:none; }");
    p("  #banner { min-height:22px; font-size:14px; color:var(--amber); text-align:center; }");
    p("  main { flex:1; display:grid; gap:12px; min-height:0; }");
    p("  .pad { position:relative; background:var(--panel); border:1px solid var(--line); border-radius:18px; touch-action:none; overflow:hidden; }");
    p("  .pad .track { position:absolute; background:#0b1624; border:1px solid var(--line); border-radius:999px; }");
    p("  .pad .mark { position:absolute; background:var(--line); }");
    p("  .pad .knob { position:absolute; left:50%; top:50%; width:74px; height:74px; margin:-37px 0 0 -37px; border-radius:50%; background:radial-gradient(circle at 35% 30%, " + th.k1 + ", " + th.k2 + "); box-shadow:0 4px 14px rgba(0,0,0,.5); }");
    p("  .pad.active { border-color:var(--accent); }");
    p("  .pad .lbl { position:absolute; left:12px; top:10px; color:var(--muted); font-size:14px; }");
    p("  .pad .val { position:absolute; right:12px; top:10px; font-variant-numeric:tabular-nums; font-size:14px; }");
    p("  .pad .hint { position:absolute; left:0; right:0; bottom:8px; text-align:center; color:#64748b; font-size:12px; }");
    if (m === "dual") {
      p("  main { grid-template-columns:1fr minmax(120px, 170px) 1fr; }");
      p("  .pad.v .track { left:50%; top:8%; bottom:8%; width:56px; transform:translateX(-50%); }");
      p("  .pad.h .track { top:50%; left:8%; right:8%; height:56px; transform:translateY(-50%); }");
      p("  .pad.v .mark { left:50%; top:50%; width:80px; height:2px; transform:translate(-50%,-50%); }");
      p("  .pad.h .mark { left:50%; top:50%; width:2px; height:80px; transform:translate(-50%,-50%); }");
    } else if (m === "single") {
      p("  main { grid-template-columns:minmax(0, 1fr) minmax(120px, 190px); }");
      p("  .pad.xy .track { left:7%; right:7%; top:7%; bottom:7%; border-radius:22px; }");
      p("  .pad.xy .mark.mx { left:7%; right:7%; top:50%; height:2px; }");
      p("  .pad.xy .mark.my { top:7%; bottom:7%; left:50%; width:2px; }");
    } else {
      p("  main { grid-template-columns:1fr minmax(120px, 170px) 1fr; }");
      p("  .bpad { display:flex; gap:12px; min-height:0; }");
      p("  .bpad.v { flex-direction:column; }");
      p("  .bpad button { flex:1; font-size:40px; border-radius:18px; padding:0; touch-action:none; }");
      p("  .bpad button.on { background:var(--accent); border-color:var(--accent); }");
    }
    p("  .mid { display:flex; flex-direction:column; gap:10px; justify-content:center; }");
    p("  .gears { display:grid; grid-template-columns:repeat(auto-fit, minmax(44px, 1fr)); gap:8px; }");
    p("  button { font:inherit; color:var(--fg); background:var(--panel); border:1px solid var(--line); border-radius:12px; padding:12px 0; font-size:18px; font-weight:700; touch-action:manipulation; }");
    p("  button.on { background:var(--accent); border-color:var(--accent); }");
    p("  #stop { background:var(--red); border-color:var(--red); font-size:22px; padding:22px 0; border-radius:16px; }");
    p("  #stop:active { filter:brightness(.85); }");
    p("  .gearlbl { text-align:center; color:var(--muted); font-size:13px; }");
    if (aux.length) {
      p("  .aux { display:flex; flex-wrap:wrap; gap:8px; justify-content:center; }");
      p("  .aux button { padding:8px 16px; font-size:15px; min-width:72px; touch-action:none; }");
      p("  .aux button.on { background:var(--amber); border-color:var(--amber); color:#111827; }");
    }
    if (c.keyboard) p("  footer { color:#64748b; font-size:12px; text-align:center; }");
    if (m !== "single") p("  .rotate { display:none; text-align:center; color:var(--muted); font-size:13px; }");
    p("  @media (orientation:portrait) {");
    if (m !== "single") p("    .rotate { display:block; }");
    if (c.keyboard) p("    footer { display:none; }");
    if (m === "single") {
      p("    main { grid-template-columns:1fr; grid-template-rows:1fr auto; }");
      p("    .mid { flex-direction:row; align-items:stretch; }");
    } else {
      p("    main { grid-template-columns:1fr 1fr; grid-template-rows:1fr auto; }");
      p("    .mid { grid-column:1 / -1; grid-row:2; flex-direction:row; align-items:stretch; }");
    }
    p("    .mid .gearwrap { flex:1; }");
    p("    #stop { flex:1; padding:14px 0; }");
    p("  }");
    p("</style>");
    p("</head>");
    p("<body>");
    p("<header>");
    p("  <b class=\"name\" id=\"name\">" + title + "</b>");
    p("  <span class=\"pill\" id=\"conn\">連線中…</span>");
    p("  <span class=\"spacer\"></span>");
    p("  <span class=\"pill\" id=\"gearinfo\"></span>");
    if (c.ota) {
      p("  <span class=\"pill\" id=\"ver\">v" + esc(c.fwVersion) + "</span>");
      p("  <a class=\"pill\" id=\"upd\" href=\"/update\">更新程式</a>");
    }
    p("</header>");
    p("<div id=\"banner\"></div>");
    if (m !== "single") p("<div class=\"rotate\">把手機橫放比較好操作</div>");
    if (aux.length) p("<div class=\"aux\" id=\"aux\"></div>");
    p("<main>");
    var mid = "  <div class=\"mid\">\n" +
      (n > 1 ? "    <div class=\"gearwrap\"><div class=\"gearlbl\">速度檔</div><div class=\"gears\" id=\"gears\"></div></div>\n" : "") +
      "    <button id=\"stop\" type=\"button\">急停</button>\n  </div>";
    if (m === "dual") {
      p("  <div class=\"pad v\" id=\"thr\"><div class=\"track\"></div><div class=\"mark\"></div><div class=\"knob\"></div><span class=\"lbl\">油門</span><span class=\"val\" id=\"tv\">0</span><span class=\"hint\">上推前進．下拉倒車</span></div>");
      p(mid);
      p("  <div class=\"pad h\" id=\"str\"><div class=\"track\"></div><div class=\"mark\"></div><div class=\"knob\"></div><span class=\"lbl\">轉向</span><span class=\"val\" id=\"sv\">0</span><span class=\"hint\">左右推．放開回正</span></div>");
    } else if (m === "single") {
      p("  <div class=\"pad xy\" id=\"xy\"><div class=\"track\"></div><div class=\"mark mx\"></div><div class=\"mark my\"></div><div class=\"knob\"></div><span class=\"lbl\">搖桿</span><span class=\"val\" id=\"xv\">油門 0．轉向 0</span><span class=\"hint\">上下＝油門．左右＝轉向．放開＝停</span></div>");
      p(mid);
    } else {
      p("  <div class=\"bpad v\"><button type=\"button\" id=\"b_up\" aria-label=\"前進\">▲</button><button type=\"button\" id=\"b_down\" aria-label=\"倒車\">▼</button></div>");
      p(mid);
      p("  <div class=\"bpad\"><button type=\"button\" id=\"b_left\" aria-label=\"左轉\">◀</button><button type=\"button\" id=\"b_right\" aria-label=\"右轉\">▶</button></div>");
    }
    p("</main>");
    if (c.keyboard) p("<footer>電腦鍵盤：W／S 或 ↑／↓ 油門、A／D 或 ←／→ 轉向、空白鍵 急停" + (n > 1 ? "、數字鍵 換檔" : "") + "</footer>");
    p("<script>");
    p("(function () {");
    p("  \"use strict\";");
    p("  var DEMO = location.protocol !== \"http:\";        // 不是從車子開的（例如網站上的預覽）→ 示範模式");
    p("  var $ = function (id) { return document.getElementById(id); };");
    p("  var touch = { t: null, s: null }, key = { t: 0, s: 0 }, thr = 0, str = 0;");
    p("  var ws = null, live = false, gear = " + start + ", gearCount = " + Math.max(1, n) + ", gearMax = [" + c.gearList.join(", ") + "], locked = true;");
    if (aux.length) p("  var AUX = " + auxJson + ", auxState = 0, auxHeld = [];");
    p("");
    p("  function setConn(text, cls) { var e = $(\"conn\"); e.textContent = text; e.className = \"pill\" + (cls ? \" \" + cls : \"\"); }");
    p("  function banner(t) { $(\"banner\").textContent = t || \"\"; }");
    p("  function showGear() {");
    p("    var g = $(\"gears\");");
    p("    if (g && g.children.length !== gearCount) {");
    p("      g.innerHTML = \"\";");
    p("      for (var i = 1; i <= gearCount; i++) {");
    p("        var b = document.createElement(\"button\");");
    p("        b.type = \"button\"; b.textContent = i; b.dataset.g = i;");
    p("        b.addEventListener(\"click\", function () { setGear(+this.dataset.g); });");
    p("        g.appendChild(b);");
    p("      }");
    p("    }");
    p("    if (g) for (var k = 0; k < g.children.length; k++) g.children[k].classList.toggle(\"on\", k + 1 === gear);");
    p("    $(\"gearinfo\").textContent = (gearCount > 1 ? gear + \" 檔（最高 \" : \"最高速 \") + (gearMax[gear - 1] || \"\") + (gearCount > 1 ? \"）\" : \"\");");
    p("  }");
    p("  function setGear(g) { send(\"G,\" + g); if (DEMO) { gear = g; showGear(); } }");
    p("  function showLock() { if (live || DEMO) banner(locked ? \"鎖住中：" + neutralText(c) + "就解鎖\" : \"\"); }");
    p("  function send(msg) { if (ws && ws.readyState === 1) ws.send(msg); }");
    p("");
    p("  function connect() {");
    p("    if (DEMO) { setConn(\"示範模式（沒有連到車子）\", \"bad\"); banner(\"這是預覽：手機連上車子的 Wi-Fi 後開 " + url(c) + " 才能開車\"); return; }");
    p("    setConn(\"連線中…\");");
    p("    ws = new WebSocket(\"ws://\" + location.hostname + \":81/\");");
    p("    ws.onopen = function () { live = true; setConn(\"已連線\", \"ok\"); };");
    p("    ws.onclose = function () { live = false; setConn(\"沒有連線，重新連線中…\", \"bad\"); banner(\"沒有連線：車子已自動停車\"); setTimeout(connect, 1000); };");
    p("    ws.onerror = function () { try { ws.close(); } catch (e) {} };");
    p("    ws.onmessage = function (ev) {");
    p("      var p = String(ev.data).split(\",\");");
    p("      if (p[0] === \"S\") {                          // S,檔位,鎖住,檔數,各檔最高速…");
    p("        gear = +p[1]; locked = p[2] === \"1\"; gearCount = +p[3]; gearMax = p.slice(4).map(Number);");
    p("        showGear(); showLock();");
    if (aux.length) p("      } else if (p[0] === \"A\") {                   // A,自訂按鈕狀態（每個位元一個按鈕）\n        auxState = +p[1]; showAux();");
    if (c.ota) p("      } else if (p[0] === \"V\") {                   // V,程式版本\n        $(\"ver\").textContent = \"v\" + p[1];");
    p("      } else if (p[0] === \"N\") {");
    p("        $(\"name\").textContent = p.slice(1).join(\",\"); document.title = $(\"name\").textContent + \" 遙控\";");
    p("      } else if (p[0] === \"B\") {");
    p("        live = false; ws.onclose = null; setConn(\"無法控制\", \"bad\");");
    p("        banner(\"另一支手機正在控制這台車；等它離開後重新整理本頁\");");
    p("      }");
    p("    };");
    p("  }");
    p("");
    p("  // ---------- 觸控（每根手指各自追蹤，同時支援觸控與滑鼠） ----------");
    p("  function track(el, fn) {");
    p("    var id = null;");
    p("    el.addEventListener(\"pointerdown\", function (e) { if (id !== null) return; id = e.pointerId; try { el.setPointerCapture(id); } catch (err) {} el.classList.add(\"active\"); fn(e); e.preventDefault(); });");
    p("    el.addEventListener(\"pointermove\", function (e) { if (e.pointerId === id) fn(e); });");
    p("    function end(e) { if (e.pointerId !== id) return; id = null; el.classList.remove(\"active\"); fn(null); }");
    p("    el.addEventListener(\"pointerup\", end);");
    p("    el.addEventListener(\"pointercancel\", end);");
    p("    el.addEventListener(\"lostpointercapture\", end);");
    p("  }");
    if (m !== "buttons") {
      p("  // 手指位置 → -100～100（vertical：往上為正；否則往右為正）");
      p("  function travel(el, vertical) { var r = el.getBoundingClientRect(); return (vertical ? r.height : r.width) * 0.42 - 37; }");
      p("  function axis(el, e, vertical) {");
      p("    var r = el.getBoundingClientRect();");
      p("    var v = vertical ? (r.top + r.height / 2 - e.clientY) / travel(el, true) : (e.clientX - (r.left + r.width / 2)) / travel(el, false);");
      p("    return Math.round(Math.max(-1, Math.min(1, v)) * 100);");
      p("  }");
    }
    if (m === "dual") {
      p("  var thrEl = $(\"thr\"), strEl = $(\"str\");");
      p("  track(thrEl, function (e) { touch.t = e ? axis(thrEl, e, true) : null; recompute(); });");
      p("  track(strEl, function (e) { touch.s = e ? axis(strEl, e, false) : null; recompute(); });");
      p("  function draw() {");
      p("    thrEl.querySelector(\".knob\").style.transform = \"translateY(\" + (-thr / 100 * travel(thrEl, true)) + \"px)\";");
      p("    strEl.querySelector(\".knob\").style.transform = \"translateX(\" + (str / 100 * travel(strEl, false)) + \"px)\";");
      p("    $(\"tv\").textContent = thr; $(\"sv\").textContent = str;");
      p("  }");
    } else if (m === "single") {
      p("  var xy = $(\"xy\");");
      p("  track(xy, function (e) {");
      p("    if (e) { touch.t = axis(xy, e, true); touch.s = axis(xy, e, false); } else { touch.t = touch.s = null; }");
      p("    recompute();");
      p("  });");
      p("  function draw() {");
      p("    xy.querySelector(\".knob\").style.transform = \"translate(\" + (str / 100 * travel(xy, false)) + \"px,\" + (-thr / 100 * travel(xy, true)) + \"px)\";");
      p("    $(\"xv\").textContent = \"油門 \" + thr + \"．轉向 \" + str;");
      p("  }");
    } else {
      p("  var hold = { up: 0, down: 0, left: 0, right: 0 };");
      p("  [\"up\", \"down\", \"left\", \"right\"].forEach(function (k) {");
      p("    track($(\"b_\" + k), function (e) {");
      p("      hold[k] = e ? 1 : 0;");
      p("      touch.t = hold.up || hold.down ? (hold.up - hold.down) * 100 : null;");
      p("      touch.s = hold.left || hold.right ? (hold.right - hold.left) * 100 : null;");
      p("      recompute();");
      p("    });");
      p("  });");
      p("  function draw() {");
      p("    $(\"b_up\").classList.toggle(\"on\", thr > 0); $(\"b_down\").classList.toggle(\"on\", thr < 0);");
      p("    $(\"b_left\").classList.toggle(\"on\", str < 0); $(\"b_right\").classList.toggle(\"on\", str > 0);");
      p("  }");
    }
    p("  function recompute() {");
    p("    thr = touch.t !== null ? touch.t : key.t;");
    p("    str = touch.s !== null ? touch.s : key.s;");
    p("    draw();");
    p("  }");
    p("");
    p("  $(\"stop\").addEventListener(\"click\", function () { send(\"X\"); if (DEMO) { locked = true; showLock(); } });");
    if (c.ota) {
      p("  $(\"upd\").addEventListener(\"click\", function (e) {    // 離開遙控頁＝WebSocket 斷線，車子會自動停");
      p("    if (DEMO) { e.preventDefault(); banner(\"示範模式：在車上會開啟無線更新頁 /update\"); }");
      p("  });");
    }
    if (aux.length) {
      p("");
      p("  // ---------- 自訂按鈕 ----------");
      p("  function setAux(i, v) {");
      p("    send(\"K,\" + i + \",\" + v);");
      p("    if (DEMO) { auxState = v ? auxState | (1 << i) : auxState & ~(1 << i); showAux(); }");
      p("  }");
      p("  function showAux() { var b = $(\"aux\").children; for (var i = 0; i < b.length; i++) b[i].classList.toggle(\"on\", !!(auxState >> i & 1)); }");
      p("  AUX.forEach(function (a, i) {");
      p("    var b = document.createElement(\"button\");");
      p("    b.type = \"button\"; b.textContent = a.n;");
      p("    $(\"aux\").appendChild(b);");
      p("    if (a.h) track(b, function (e) { var v = e ? 1 : 0; if (auxHeld[i] !== v) { auxHeld[i] = v; setAux(i, v); } });  // 按住才 ON");
      p("    else b.addEventListener(\"click\", function () { setAux(i, auxState >> i & 1 ? 0 : 1); });         // 按一下切換");
      p("  });");
    }
    if (c.keyboard) {
      p("");
      p("  // ---------- 電腦鍵盤 ----------");
      p("  var keys = {};");
      p("  var MAP = { ArrowUp: \"up\", KeyW: \"up\", ArrowDown: \"down\", KeyS: \"down\", ArrowLeft: \"left\", KeyA: \"left\", ArrowRight: \"right\", KeyD: \"right\" };");
      p("  function keyUpdate() {");
      p("    key.t = (keys.up ? 100 : 0) - (keys.down ? 100 : 0);");
      p("    key.s = (keys.right ? 100 : 0) - (keys.left ? 100 : 0);");
      p("    recompute();");
      p("  }");
      p("  addEventListener(\"keydown\", function (e) {");
      p("    if (MAP[e.code]) { keys[MAP[e.code]] = true; keyUpdate(); e.preventDefault(); }");
      p("    else if (e.code === \"Space\") { $(\"stop\").click(); e.preventDefault(); }");
      p("    else if (/^Digit[1-9]$/.test(e.code) && +e.code.slice(5) <= gearCount) setGear(+e.code.slice(5));");
      p("  });");
      p("  addEventListener(\"keyup\", function (e) { if (MAP[e.code]) { keys[MAP[e.code]] = false; keyUpdate(); } });");
      p("  addEventListener(\"blur\", function () { keys = {}; keyUpdate(); });");
    }
    p("");
    p("  // ---------- 每 0.1 秒送一次指令（也是心跳：停送一段時間車子就停） ----------");
    p("  setInterval(function () {");
    p("    if (document.hidden) return;");
    p("    send(\"D,\" + thr + \",\" + str);");
    p("    if (DEMO && locked && Math.abs(thr) <= " + (m === "buttons" ? 0 : c.deadzone) + ") { locked = false; showLock(); }");
    p("  }, 100);");
    p("");
    p("  addEventListener(\"resize\", draw);");
    p("  showGear();");
    p("  connect();");
    p("})();");
    p("</script>");
    p("</body>");
    p("</html>");
    return L.join("\n") + "\n";
  }

  // 補空白到指定寬度（全形字算 2 格，讓註解對齊）
  function dispWidth(s) {
    var w = 0;
    for (var i = 0; i < s.length; i++) { var k = s.charCodeAt(i); w += (k >= 0x2E80 && k <= 0x9FFF) || (k >= 0xFF00 && k <= 0xFF60) || (k >= 0x3000 && k <= 0x303F) || (k >= 0x25A0 && k <= 0x25FF) ? 2 : 1; }
    return w;
  }
  function pad(s, n) { s = String(s); var w = dispWidth(s); while (w < n) { s += " "; w++; } return s; }

  // ---------- ESP32 程式 ----------

  // ---------- OLED 顯示（選用）：寫法和「OLED 顯示」頁的範例相同 ----------
  var OLED_CORE = [
    "// ---------- OLED 顯示（選用：沒接 OLED 也照常運作） ----------",
    "// 0.96 吋 128×64 OLED（SSD1306，I2C）：VCC→3V3、GND→GND、SCL→D22、SDA→D21",
    "// OLED 用 3.3 V 就能工作，直接接 ESP32，不經電位轉換板。",
    "const uint8_t PIN_SDA = 21;              // D21 → OLED SDA",
    "const uint8_t PIN_SCL = 22;              // D22 → OLED SCL",
    "const unsigned long OLED_MS = 200;       // 畫面最快每 200 ms 更新一次",
    "// 1.3 吋 OLED（SH1106）畫面左右偏 2 點時，改用 U8G2_SH1106_128X64_NONAME_F_HW_I2C",
    "U8G2_SSD1306_128X64_NONAME_F_HW_I2C oled(U8G2_R0, U8X8_PIN_NONE);",
    "bool oledOk = false;                     // 開機時有找到 OLED 才畫",
    "unsigned long oledLastMs = 0;",
    "",
    "// 找 OLED（I2C 位址 0x3C 或 0x3D），找到才啟用",
    "void oledBegin() {",
    "  Wire.begin(PIN_SDA, PIN_SCL);",
    "  const uint8_t addrs[] = { 0x3C, 0x3D };",
    "  for (uint8_t a : addrs) {",
    "    Wire.beginTransmission(a);",
    "    if (Wire.endTransmission() == 0) {",
    "      oled.setI2CAddress(a * 2);         // U8g2 要的是左移一位的 8 位元位址",
    "      oled.setBusClock(400000);          // I2C 400 kHz：送一張畫面約 25 ms",
    "      oled.begin();",
    "      oledOk = true;",
    "      Serial.printf(\"OLED 位址 0x%02X\\n\", a);",
    "      return;",
    "    }",
    "  }",
    "  Serial.println(\"沒有找到 OLED（沒接也能照常使用）\");",
    "}",
    "",
    "// 畫面跟上一張一樣就不送，減少 I2C 佔用的時間",
    "void oledSend() {",
    "  static uint8_t last[1024];             // 128×64 點 ÷ 8 ＝ 1024 位元組",
    "  uint8_t *buf = oled.getBufferPtr();",
    "  if (memcmp(last, buf, sizeof(last)) == 0) return;",
    "  memcpy(last, buf, sizeof(last));",
    "  oled.sendBuffer();",
    "}",
    "",
    "// 標題列（反白）：左邊名稱、右邊小標",
    "void oledTitle(const char *title, const char *tag) {",
    "  oled.setFont(u8g2_font_6x10_tf);",
    "  oled.drawBox(0, 0, 128, 11);",
    "  oled.setDrawColor(0);",
    "  oled.drawStr(2, 9, title);",
    "  oled.drawStr(126 - oled.getStrWidth(tag), 9, tag);",
    "  oled.setDrawColor(1);",
    "}",
    "",
    "// 伺服角度 → 方向盤指示線上的 x 座標（左 42 ～ 右 125）",
    "int oledSteerX(int angle) {",
    "  if (STEER_LEFT == STEER_RIGHT) return 84;",
    "  return constrain(map(angle, STEER_LEFT, STEER_RIGHT, 42, 125), 42, 125);",
    "}",
    "",
    "// 行車畫面",
    "//   label、num、of：左邊的大數字，例如 GEAR 2/3、STEP 3/5",
    "//   dir、speed：方向（1 前進、-1 倒車、0 停止）與馬達 PWM 0～255",
    "//   angle：伺服角度（-1＝不畫）；status：最下面一行（最多 21 個字）",
    "void oledDrive(const char *title, const char *tag, const char *label, int num, int of,",
    "               int8_t dir, uint8_t speed, int angle, const char *status) {",
    "  if (!oledOk) return;",
    "  char s[24];",
    "  oled.clearBuffer();",
    "  oledTitle(title, tag);",
    "  oled.drawStr(0, 23, label);",
    "  oled.setFont(u8g2_font_logisoso20_tn);  // 大數字",
    "  snprintf(s, sizeof(s), \"%d\", num);",
    "  oled.drawStr(0, 48, s);",
    "  int w = oled.getStrWidth(s);",
    "  oled.setFont(u8g2_font_6x10_tf);",
    "  snprintf(s, sizeof(s), \"/%d\", of);",
    "  oled.drawStr(w + 2, 48, s);",
    "",
    "  if (dir == 0 || speed == 0) { speed = 0; strcpy(s, \"STOP\"); }",
    "  else snprintf(s, sizeof(s), \"%s %u\", dir > 0 ? \"FWD\" : \"REV\", speed);",
    "  oled.drawStr(40, 23, s);",
    "  oled.drawFrame(40, 27, 88, 8);                     // 速度條",
    "  oled.drawBox(42, 29, 84UL * speed / 255, 4);",
    "",
    "  oled.drawHLine(40, 44, 88);                        // 方向盤：左 L ─ 中 ─ 右 R",
    "  oled.drawVLine(oledSteerX(STEER_CENTER), 42, 5);",
    "  oled.drawStr(40, 55, \"L\");",
    "  oled.drawStr(122, 55, \"R\");",
    "  if (angle >= 0) {",
    "    int x = oledSteerX(angle);",
    "    oled.drawTriangle(x - 3, 37, x + 3, 37, x, 43);",
    "    snprintf(s, sizeof(s), \"%d\", angle);",
    "    oled.drawStr(84 - oled.getStrWidth(s) / 2, 55, s);",
    "  }",
    "  oled.drawStr(0, 63, status);",
    "  oledSend();",
    "}"
  ];
  var OLED_PROGRESS = [
    "// 無線更新進度畫面（更新時馬達已經停住）",
    "void oledProgress(int pct) {",
    "  if (!oledOk) return;",
    "  char s[8];",
    "  oled.clearBuffer();",
    "  oledTitle(\"OTA UPDATE\", FW_VERSION);",
    "  oled.setFont(u8g2_font_logisoso20_tn);",
    "  snprintf(s, sizeof(s), \"%d\", pct);",
    "  int w = oled.getStrWidth(s);",
    "  oled.drawStr(64 - w / 2 - 4, 40, s);",
    "  oled.setFont(u8g2_font_6x10_tf);",
    "  oled.drawStr(64 + w / 2 - 2, 40, \"%\");",
    "  oled.drawFrame(0, 45, 128, 8);",
    "  oled.drawBox(2, 47, 124L * constrain(pct, 0, 100) / 100, 4);",
    "  oled.drawStr(0, 63, \"Do not power off\");",
    "  oledSend();",
    "}"
  ];
  var OLED_ASCII = { cross: "X", circle: "O", square: "SQUARE", triangle: "TRIANGLE", l1: "L1", r1: "R1", l2: "L2", r2: "R2",
                     l3: "L3", r3: "R3", share: "SHARE", options: "OPTIONS", touchpad: "TOUCHPAD", select: "SELECT", start: "START",
                     up: "UP", down: "DOWN", left: "LEFT", right: "RIGHT" };

  function oledNorm(c) {
    c.oled = !!c.oled;
    c.oledChip = c.oledChip === "sh1106" ? "sh1106" : "ssd1306";
    c.pinSda = int(c.pinSda, DEFAULT_CFG.pinSda);
    c.pinScl = int(c.pinScl, DEFAULT_CFG.pinScl);
  }

  // others：[[名稱, 腳位], …] 其他已用的腳位
  function oledValidate(c, w, others) {
    if (!c.oled) return;
    if (c.pinSda === c.pinScl) w.push("OLED 的 SDA 和 SCL 不能用同一個腳位。");
    [["OLED SDA", c.pinSda], ["OLED SCL", c.pinScl]].forEach(function (o) {
      if (BAD_PIN[o[1]]) w.push(o[0] + "：GPIO" + o[1] + "（" + BAD_PIN[o[1]] + "）不能接 OLED。");
      else if (PINS.indexOf(o[1]) < 0) w.push(o[0] + "：GPIO" + o[1] + " 不在 ESP32 DevKit 建議可用的腳位清單裡。");
      others.forEach(function (q) { if (q[1] === o[1]) w.push(o[0] + "和" + q[0] + "不能用同一個腳位（GPIO" + o[1] + "）。"); });
    });
  }

  // 範本行 → 依設定換腳位、OLED 型號
  function oledLine(c, s) {
    var sh = c.oledChip === "sh1106", sda = pinLabel(c.pinSda), scl = pinLabel(c.pinScl);
    s = s.replace("SCL→D22、SDA→D21", "SCL→" + scl + "、SDA→" + sda);
    if (sh) s = s.replace("0.96 吋 128×64 OLED（SSD1306，I2C）", "1.3 吋 128×64 OLED（SH1106，I2C）");
    if (s.indexOf("const uint8_t PIN_SDA = ") === 0) return "const uint8_t PIN_SDA = " + pad(c.pinSda + ";", 17) + "// " + sda + " → OLED SDA";
    if (s.indexOf("const uint8_t PIN_SCL = ") === 0) return "const uint8_t PIN_SCL = " + pad(c.pinScl + ";", 17) + "// " + scl + " → OLED SCL";
    if (sh && s.indexOf("// 1.3 吋 OLED（SH1106）") === 0) return "// 0.96 吋 OLED（SSD1306）請改用 U8G2_SSD1306_128X64_NONAME_F_HW_I2C";
    if (sh && s.indexOf("U8G2_SSD1306_128X64_NONAME_F_HW_I2C oled(") === 0) return s.replace("U8G2_SSD1306", "U8G2_SH1106");
    return s;
  }

  // where：header｜need｜include｜block｜setup｜loop｜otaBegin｜otaProgress
  // info：{ title, tag（C 運算式）, status（算出 status 的 C 程式行）, needNo }
  function oledEmit(p, c, where, info) {
    if (!c.oled) return;
    var sh = c.oledChip === "sh1106";
    if (where === "header") {
      p("    OLED 顯示器（選用；" + (sh ? "1.3 吋 128×64，SH1106" : "0.96 吋 128×64，SSD1306") + "，I2C）：沒接也能照常運作");
      p("      VCC → 3V3、GND → GND、SCL → " + pinLabel(c.pinScl) + "（GPIO" + c.pinScl + "）、SDA → " + pinLabel(c.pinSda) + "（GPIO" + c.pinSda + "）");
      p("      OLED 用 3.3 V 就能工作，直接接 ESP32，不經電位轉換板。");
    } else if (where === "need") {
      p("    " + info.needNo + ". 程式庫「U8g2」（oliver，程式庫管理員搜尋 U8g2）：OLED 顯示用，沒接 OLED 也要裝。");
    } else if (where === "include") {
      p("#include <Wire.h>");
      p("#include <U8g2lib.h>   // 程式庫「U8g2」：OLED 顯示");
    } else if (where === "block") {
      OLED_CORE.forEach(function (s) { p(oledLine(c, s)); });
      p("");
      if (c.ota) { OLED_PROGRESS.forEach(function (s) { p(s); }); p(""); }
      p("// 每 OLED_MS 更新一次畫面（在 loop() 裡呼叫，停車時也會更新）");
      p("void oledTick() {");
      p("  if (!oledOk || millis() - oledLastMs < OLED_MS) return;");
      p("  oledLastMs = millis();");
      info.status.forEach(function (s) { p("  " + s); });
      p("  oledDrive(\"" + info.title + "\", " + info.tag + ", \"GEAR\", gear + 1, GEAR_COUNT,");
      p("            curDir, ledcRead(PIN_PWM1), curAngle, status);");
      p("}");
      p("");
    } else if (where === "setup") {
      p("  oledBegin();                  // 有接 OLED 就啟用");
    } else if (where === "loop") {
      p("  oledTick();                   // 更新 OLED 畫面");
      p("");
    } else if (where === "otaBegin") {
      p("  oledProgress(0);");
    } else if (where === "otaProgress") {
      p("  static int shownPct = -1;                  // OLED 每 2% 更新一次（畫一次約 25 ms）");
      p("  int pct = total ? done * 100 / total : 0;");
      p("  if (pct >= shownPct + 2 || pct < shownPct || (pct == 100 && shownPct != 100)) {  // 重新上傳時從頭畫");
      p("    shownPct = pct;");
      p("    oledProgress(pct);");
      p("  }");
    }
  }

  // OLED 畫面內容（標題、右上小標、最下面一行的狀態）
  function oledInfo(c) {
    var ap = c.wifiMode === "ap";
    var lock = c.mode === "buttons" ? "LOCK: release UP/DN" : c.mode === "single" ? "LOCK: stick center" : "LOCK: throttle mid";
    var st = [];
    if (ap) st.push("const char *status = owner < 0 ? \"OPEN 192.168.4.1\"");
    else {
      st.push("static char openText[24];  // 手機要開的網址（IP）");
      st.push("snprintf(openText, sizeof(openText), \"OPEN %s\", WiFi.localIP().toString().c_str());");
      st.push("const char *status = !WiFi.isConnected() ? \"WiFi reconnecting\"");
      st.push("                   : owner < 0 ? openText");
    }
    st.push("                   : failSafe  ? \"NO SIGNAL: stop\"");
    st.push("                   : locked    ? \"" + lock + "\"");
    st.push("                   :             \"READY\";");
    return { title: "WIFI", tag: ap ? "AP_SSID" : "HOSTNAME", needNo: c.ota ? 4 : 3, status: st };
  }

  function genCode(cfg) {
    var c = norm(cfg), L = [];
    function p(s) { L.push(s == null ? "" : s); }
    var ap = c.wifiMode === "ap", n = c.gearList.length, hasAux = c.aux.length > 0;
    var page = genPage(c);
    var OI = oledInfo(c);

    p("/*");
    p("  模型車（ESP32 版）：Wi-Fi 網頁遙控－" + MODES[c.mode].name);
    p("  由「Wi-Fi 遙控程式產生器」產生：");
    p("  https://yoshiagent.github.io/MechanicalAI/autonomous/wifi-builder/");
    p("  ---------------------------------------------------------------");
    if (ap) {
      p("  ESP32 自己開一個 Wi-Fi 基地台，手機（或電腦）連上後用瀏覽器開");
      p("  http://192.168.4.1 就出現遙控頁，不必上網、不必裝 App。");
    } else {
      p("  ESP32 連到現有的 Wi-Fi（教室或家裡的路由器），手機連同一個 Wi-Fi，");
      p("  用瀏覽器開 http://" + c.hostname + ".local（或序列埠印出的 IP）就出現遙控頁。");
    }
    if (c.ota) {
      p("");
      p("  無線更新（OTA）：第一次用 USB 燒錄，之後改程式不必再接線");
      p("    1. Arduino IDE「草稿碼 → 匯出已編譯的二進位檔」，在草稿碼資料夾的 build 裡找到 .ino.bin。");
      p("    2. 手機或電腦連上車子的 Wi-Fi，瀏覽器開 " + url(c) + "/update（遙控頁右上角「更新程式」），");
      p("       帳號 OTA_USER、密碼 OTA_PASS，選 .bin 按 Update，寫完會自動重新開機。");
      if (c.otaIde) p("    3. 或在 Arduino IDE 的連接埠選網路連接埠「" + c.hostname + "」直接上傳（密碼 OTA_PASS）。");
      p("    更新時車子自動停住；更新失敗或中斷，OTA_STALL_MS 後恢復遙控，原本的程式不受影響。");
    }
    p("");
    p("  遙控頁");
    keyMap(c).forEach(function (r) { p("    " + pad(cmt(r[0]), 12) + "：" + cmt(r[1])); });
    p("");
    p("  安全設計");
    p("    1. 手機每 0.1 秒送一次指令；超過 SIGNAL_TIMEOUT_MS 沒收到（手機關螢幕、");
    p("       切到別的 App、走太遠斷線）→ 馬達停、方向盤回正" + (c.aux.some(function (a) { return a.hold; }) ? "、按住型自訂按鈕關閉" : "") + "。");
    p("    2. 剛連線或按急停之後先「鎖住」，" + neutralText(c) + "才解鎖，避免一連上就暴衝。");
    p("    3. 同一時間只讓一支手機控制；第二支會看到「另一支手機正在控制」。");
    p("    4. 前進、倒車切換時先停 REVERSE_PAUSE_MS，保護馬達與齒輪。");
    p("");
    p("  硬體（和「S 形來回範例程式（ESP32 版）」相同，腳位見下方「腳位」）");
    p("    ESP32 DevKit（ESP32-WROOM-32，30 pin；燒錄時板子選 ESP32 Dev Module）");
    p("    雙向電位轉換板（LV＝3.3 V 側、HV＝5 V 側）：ESP32 3V3 → 3V3；5V → 5V；GND 相連");
    p("    PWM 雙馬達驅動模組（只用 M1，L9110），J3 邏輯電源接 5V");
    p("      " + pinLabel(c.pinPwm) + "（GPIO" + c.pinPwm + "）→ 轉換板 → PWM1  速度：0～255");
    p("      " + pinLabel(c.pinDir) + "（GPIO" + c.pinDir + "）→ 轉換板 → DIR1  方向：HIGH／LOW");
    p("      " + pinLabel(c.pinAin2) + "（GPIO" + c.pinAin2 + "）→ 轉換板 → TB6612 AIN2（換 TB6612 才要接；這時 PWM1→PWMA、DIR1→AIN1）");
    p("      " + pinLabel(c.pinPwm) + " 另接 2.2 kΩ 到 GND（下拉）：開機／燒錄時讓 PWM1 保持 LOW，馬達不會自己轉");
    p("    MG90S 伺服馬達（轉向）");
    p("      " + pinLabel(c.pinServo) + "（GPIO" + c.pinServo + "）→ 轉換板 → 訊號線（橘）；紅接 5V、棕接 GND");
    if (hasAux) {
      p("    自訂按鈕（ESP32 輸出 3.3 V、每腳最多約 12 mA）");
      c.aux.forEach(function (a) { p("      " + pinLabel(a.pin) + "（GPIO" + a.pin + "）→ " + cmt(a.name) + "：LED 要串 220 Ω～1 kΩ 電阻；5 V 的蜂鳴器、繼電器模組經轉換板第 4 路或電晶體推動"); });
    }
    p("    ESP32 由 VIN 腳接 5V 供電，全部共地。");
    oledEmit(p, c, "header", OI);
    p("");
    p("  需要");
    p("    1. ESP32 開發板套件 3.x（本程式用 3.2.1 測試）。");
    p("    2. 程式庫「WebSockets」（Markus Sattler，程式庫管理員搜尋 WebSockets）。");
    if (c.ota) {
      p("    3. 開發板選單的 Partition Scheme 保持預設「Default 4MB with spiffs」（有兩個 1.2 MB 程式區才能 OTA）；");
      p("       要和 PS3／PS4 手把 OTA 版互相切換，就改選「Minimal SPIFFS (1.9MB APP with OTA)」。");
    }
    oledEmit(p, c, "need", OI);
    p("*/");
    p("");
    p("#include <WiFi.h>");
    if (c.useHost) p("#include <ESPmDNS.h>");
    p("#include <WebServer.h>");
    p("#include <WebSocketsServer.h>");
    if (c.ota) {
      p("#include <HTTPUpdateServer.h>   // 瀏覽器 /update 上傳 .bin");
      p("#include <Update.h>");
    }
    if (c.otaIde) p("#include <ArduinoOTA.h>         // Arduino IDE 網路連接埠上傳");
    oledEmit(p, c, "include", OI);
    p("");
    p("#if !defined(ESP_ARDUINO_VERSION_MAJOR) || ESP_ARDUINO_VERSION_MAJOR < 3");
    p("#error \"請到開發板管理員把 esp32 套件更新到 3.x（建議 3.2.1）\"");
    p("#endif");
    p("");
    p("// ---------- Wi-Fi ----------");
    if (ap) {
      p("const char *AP_SSID = \"" + cstr(c.ssid) + "\";  // 這台車的 Wi-Fi 名稱（每台車不同）");
      p("const char *AP_PASS = \"" + cstr(c.pass) + "\";  // Wi-Fi 密碼（至少 8 個字）");
      p("const int   AP_CHANNEL = " + c.channel + ";  // Wi-Fi 頻道 1～13（車多時錯開 1、6、11）");
    } else {
      p("const char *WIFI_SSID = \"" + cstr(c.ssid) + "\";  // 要連的 Wi-Fi 名稱（只能連 2.4 GHz）");
      p("const char *WIFI_PASS = \"" + cstr(c.pass) + "\";  // 要連的 Wi-Fi 密碼（沒有密碼就留 \"\"）");
      p("const char *HOSTNAME  = \"" + cstr(c.hostname) + "\";  // 網址名稱：http://" + c.hostname + ".local（每台車不同）");
    }
    if (ap && c.otaIde) p("const char *HOSTNAME = \"" + cstr(c.hostname) + "\";  // Arduino IDE 網路連接埠的名稱（每台車不同）");
    p("const char *CAR_NAME = \"" + cstr(c.title) + "\";  // 遙控頁上顯示的車名");
    if (c.ota) {
      p("");
      p("// ---------- 無線更新（OTA） ----------");
      p("const char *FW_VERSION = \"" + cstr(c.fwVersion) + "\";  // 程式版本：改程式時順便改，更新後遙控頁會顯示新版本");
      p("const char *OTA_USER   = \"admin\";  // 瀏覽器 /update 的帳號");
      p("const char *OTA_PASS   = \"" + cstr(c.otaPass) + "\";  // 瀏覽器 /update 的密碼" + (c.otaIde ? "；Arduino IDE 網路上傳也用這組" : ""));
      p("const unsigned long OTA_STALL_MS = 15000;  // 更新中超過這麼久沒有進度，就當作中斷、恢復遙控");
    }
    p("");
    p("// ---------- 腳位 ----------");
    p("const uint8_t PIN_PWM1  = " + pad(c.pinPwm + ";", 4) + "  // " + pinLabel(c.pinPwm) + "，經轉換板到驅動模組 PWM1；另接 2.2 kΩ 下拉");
    p("const uint8_t PIN_DIR1  = " + pad(c.pinDir + ";", 4) + "  // " + pinLabel(c.pinDir) + "，經轉換板到驅動模組 DIR1");
    p("const uint8_t PIN_AIN2  = " + pad(c.pinAin2 + ";", 4) + "  // " + pinLabel(c.pinAin2) + "，經轉換板到 TB6612 AIN2（舊驅動模組不用接）");
    p("const uint8_t PIN_SERVO = " + pad(c.pinServo + ";", 4) + "  // " + pinLabel(c.pinServo) + "，經轉換板到伺服訊號線");
    if (hasAux) {
      p("");
      p("// 自訂按鈕（順序和遙控頁上的按鈕相同）");
      p("const uint8_t AUX_PIN[]  = { " + c.aux.map(function (a) { return a.pin; }).join(", ") + " };  // " + c.aux.map(function (a) { return cmt(a.name) + "＝" + pinLabel(a.pin); }).join("、"));
      p("const bool    AUX_HOLD[] = { " + c.aux.map(function (a) { return a.hold ? "true" : "false"; }).join(", ") + " };  // true＝按住才 HIGH；false＝按一下切換");
      p("const uint8_t AUX_COUNT  = sizeof(AUX_PIN) / sizeof(AUX_PIN[0]);");
    }
    p("");
    p("// ---------- LEDC 硬體 PWM ----------");
    p("const uint8_t  CH_MOTOR    = 0;     // 馬達用 LEDC 通道");
    p("const uint32_t MOTOR_FREQ  = 1000;  // 馬達 PWM 頻率 1 kHz");
    p("const uint8_t  MOTOR_BITS  = 8;     // 8 位元：0～255");
    p("const uint8_t  CH_SERVO    = 2;     // 伺服用 LEDC 通道（頻率不同，另用一個計時器）");
    p("const uint32_t SERVO_FREQ  = 50;    // 伺服 50 Hz（週期 20 ms）");
    p("const uint8_t  SERVO_BITS  = 16;    // 16 位元：0～65535");
    p("");
    p("// ---------- 可調參數 ----------");
    p("const uint8_t FORWARD_DIR = " + c.forwardDir + ";  // 前進時 DIR1 的電位（車子往後跑就改成 " + (c.forwardDir === "HIGH" ? "LOW" : "HIGH") + "）");
    p("");
    p("const uint8_t STEER_CENTER = " + pad(c.center + ";", 4) + "  // 伺服角度：直走");
    p("const uint8_t STEER_LEFT   = " + pad(c.left + ";", 4) + "  // 伺服角度：" + (c.mode === "buttons" ? "按 ◀" : "轉向推到最左"));
    p("const uint8_t STEER_RIGHT  = " + pad(c.right + ";", 4) + "  // 伺服角度：" + (c.mode === "buttons" ? "按 ▶" : "轉向推到最右"));
    p("");
    p("const uint16_t SERVO_MIN_US = " + c.servoMinUs + ";   // MG90S 0° 的脈寬（µs）");
    p("const uint16_t SERVO_MAX_US = " + c.servoMaxUs + ";  // MG90S 180° 的脈寬（µs）");
    p("");
    if (c.mode === "buttons") {
      p("const int     DEADZONE  = 8;     // 方向按鈕只會送 0 或 ±100，死區用不到");
      p("const uint8_t MIN_SPEED = " + pad(Math.min(c.minSpeed, Math.min.apply(null, c.gearList.length ? c.gearList : [255])) + ";", 4) + "  // 按鈕模式按住就是 100，速度＝目前檔位最高速");
    } else {
      p("const int     DEADZONE  = " + pad(c.deadzone + ";", 4) + "  // 油門、轉向中間的死區（-100～100 中的 ±" + c.deadzone + " 當作沒推）");
      p("const uint8_t MIN_SPEED = " + pad(c.minSpeed + ";", 4) + "  // 油門剛推出死區時的速度（太小馬達轉不動）");
    }
    p("const uint8_t GEAR_MAX[] = { " + c.gearList.join(", ") + " };  // " + (n > 1 ? "1～" + n + " 檔的最高速度（0～255）" : "最高速度（0～255）"));
    p("const uint8_t GEAR_COUNT = sizeof(GEAR_MAX) / sizeof(GEAR_MAX[0]);");
    p("const uint8_t START_GEAR = " + (c.startGear - 1) + ";              // 開機時的檔位（0＝1 檔）");
    p("");
    p("const unsigned long SIGNAL_TIMEOUT_MS = " + pad(c.timeoutMs + ";", 6) + "// 超過這麼久沒收到手機指令就停車");
    p("const unsigned long RELEASE_MS        = " + pad(c.releaseMs + ";", 6) + "// 控制中的手機超過這麼久沒聲音，就讓出控制權");
    p("const unsigned long REVERSE_PAUSE_MS  = " + pad(c.reversePauseMs + ";", 6) + "// 前進、倒車切換時先停的時間");
    p("const unsigned long LOOP_MS           = 10;    // 每 10 ms 更新一次馬達與伺服");
    p("");
    p("// ---------- 遙控頁（存在 ESP32 裡，手機開 " + url(c) + " 就會載入） ----------");
    p("const char PAGE[] PROGMEM = R\"rawliteral(" + page + ")rawliteral\";");
    p("");
    p("// ---------- 伺服器 ----------");
    p("WebServer        server(80);   // 送遙控頁");
    p("WebSocketsServer ws(81);       // 收遙控指令");
    if (c.ota) p("HTTPUpdateServer httpUpdater;  // 無線更新頁 /update");
    p("");
    p("// ---------- 狀態 ----------");
    p("int     owner       = -1;   // 正在控制的手機（WebSocket 編號），-1＝沒有");
    p("int     cmdThrottle = 0;    // 油門 -100～100，正＝前進");
    p("int     cmdSteer    = 0;    // 轉向 -100～100，正＝往右");
    p("unsigned long lastCmdMs = 0;   // 最後一次收到指令的時間");
    p("");
    p("uint8_t gear     = START_GEAR;");
    p("bool    locked   = true;   // true＝鎖住：" + neutralText(c) + "才解鎖");
    p("bool    failSafe = true;   // true＝目前因斷線／逾時而停車");
    p("int8_t  curDir   = 0;      // 目前方向：1 前進、-1 倒車、0 停止");
    p("int     curAngle = -1;     // 目前伺服角度（-1＝還沒送過）");
    if (hasAux) p("uint8_t auxState = 0;      // 自訂按鈕狀態（每個位元一個按鈕，1＝HIGH）");
    if (c.ota) {
      p("bool    updating = false;  // true＝正在無線更新（馬達保持停止）");
      p("unsigned long otaLastMs = 0;  // 最後一次有更新進度的時間");
      p("size_t  otaShownKB = 0;       // 序列埠已經印到幾 KB");
    }
    p("unsigned long lastLoopMs = 0;");
    p("");
    oledEmit(p, c, "block", OI);
    p("// ---------- 伺服 ----------");
    p("// 角度 → 脈寬（µs）→ 50 Hz、16 位元的責任週期；角度沒變就不重送");
    p("void servoWrite(int angle) {");
    p("  if (angle == curAngle) return;");
    p("  curAngle = angle;");
    p("  uint32_t us = map(angle, 0, 180, SERVO_MIN_US, SERVO_MAX_US);");
    p("  uint32_t duty = us * ((1UL << SERVO_BITS) - 1) / 20000UL;");
    p("  ledcWrite(PIN_SERVO, duty);");
    p("}");
    p("");
    p("// ---------- 馬達 ----------");
    p("void motorStop() {");
    p("  ledcWrite(PIN_PWM1, 0);  // PWM=0 → L9110 兩輸入都為 0，馬達滑行停止");
    p("  digitalWrite(PIN_DIR1, LOW);  // TB6612：AIN1＝AIN2＝LOW 才是斷電滑行（一高一低會變短路煞車）");
    p("  digitalWrite(PIN_AIN2, LOW);");
    p("  curDir = 0;");
    p("}");
    p("");
    p("// dir：1 前進、-1 倒車；speed：0～255");
    p("void motorRun(int8_t dir, uint8_t speed) {");
    p("  if (curDir != 0 && dir != curDir) {  // 換方向：先停一下");
    p("    motorStop();");
    p("    delay(REVERSE_PAUSE_MS);");
    p("  }");
    p("  uint8_t in1 = dir > 0 ? FORWARD_DIR : !FORWARD_DIR;");
    p("  digitalWrite(PIN_DIR1, in1);");
    p("  digitalWrite(PIN_AIN2, !in1);  // TB6612：AIN2 永遠和 AIN1 相反");
    p("  ledcWrite(PIN_PWM1, speed);");
    p("  curDir = dir;");
    p("}");
    p("");
    p("// 停車＋方向盤回正");
    p("void stopAll() {");
    p("  motorStop();");
    p("  servoWrite(STEER_CENTER);");
    p("}");
    p("");
    p("// ---------- 換算 ----------");
    p("// 轉向 -100～100 → 伺服角度");
    p("int steerToAngle(int s) {");
    p("  if (s > DEADZONE)  return map(s, DEADZONE, 100, STEER_CENTER, STEER_RIGHT);");
    p("  if (s < -DEADZONE) return map(s, -DEADZONE, -100, STEER_CENTER, STEER_LEFT);");
    p("  return STEER_CENTER;");
    p("}");
    p("");
    p("// 油門量（DEADZONE～100）→ 速度（MIN_SPEED～目前檔位最高速）");
    p("uint8_t throttleToSpeed(int t) {");
    p("  long s = map(t, DEADZONE, 100, MIN_SPEED, GEAR_MAX[gear]);");
    p("  return (uint8_t)constrain(s, 0, 255);");
    p("}");
    p("");
    p("// ---------- 把檔位、鎖住狀態告訴手機：S,檔位,鎖住,檔數,各檔最高速… ----------");
    p("void sendStatus() {");
    p("  if (owner < 0) return;");
    p("  String s = \"S,\" + String(gear + 1) + \",\" + (locked ? \"1\" : \"0\") + \",\" + String(GEAR_COUNT);");
    p("  for (uint8_t i = 0; i < GEAR_COUNT; i++) s += \",\" + String(GEAR_MAX[i]);");
    p("  ws.sendTXT(owner, s);");
    p("}");
    if (hasAux) {
      p("");
      p("// ---------- 自訂按鈕 ----------");
      p("void sendAux() {");
      p("  if (owner >= 0) ws.sendTXT(owner, \"A,\" + String(auxState));");
      p("}");
      p("");
      p("void setAux(uint8_t i, bool on) {");
      p("  if (i >= AUX_COUNT) return;");
      p("  digitalWrite(AUX_PIN[i], on ? HIGH : LOW);");
      p("  if (on) auxState |= (1 << i); else auxState &= ~(1 << i);");
      p("}");
      p("");
      p("// 斷線、逾時、急停時：按住型按鈕一律放開（切換型保持原狀，例如車燈）");
      p("void releaseHoldAux() {");
      p("  uint8_t before = auxState;");
      p("  for (uint8_t i = 0; i < AUX_COUNT; i++) if (AUX_HOLD[i]) setAux(i, false);");
      p("  if (auxState != before) sendAux();");
      p("}");
    }
    if (c.ota) {
      p("");
      p("// ---------- 無線更新 ----------");
      p("// 更新開始：停車、鎖住、斷開遙控的手機（第一次收到更新進度時執行）");
      p("void otaBegin() {");
      p("  updating = true;");
      p("  otaShownKB = 0;");
      p("  stopAll();");
      if (hasAux) p("  releaseHoldAux();");
      p("  locked = true;");
      p("  if (owner >= 0) {");
      p("    int n = owner;");
      p("    owner = -1;");
      p("    ws.disconnect(n);");
      p("  }");
      oledEmit(p, c, "otaBegin", OI);
      p("  Serial.println(\"開始無線更新：停車\");");
      p("}");
      p("");
      p("// Update 每寫入一段就呼叫一次（瀏覽器 /update" + (c.otaIde ? " 和 Arduino IDE 網路上傳" : "") + "都會）");
      p("void otaProgress(size_t done, size_t total) {");
      p("  if (!updating) otaBegin();");
      p("  otaLastMs = millis();");
      oledEmit(p, c, "otaProgress", OI);
      p("  if (done / 1024 >= otaShownKB + 100) {     // 每 100 KB 印一次");
      p("    otaShownKB = done / 1024;");
      p("    Serial.printf(\"更新中：已寫入 %u KB\\n\", (unsigned)otaShownKB);");
      p("  }");
      p("}");
    }
    p("");
    p("// ---------- WebSocket 事件（在 ws.loop() 裡執行，也就是在 loop() 裡） ----------");
    p("void onWsEvent(uint8_t num, WStype_t type, uint8_t *payload, size_t length) {");
    p("  switch (type) {");
    p("    case WStype_CONNECTED:");
    if (c.ota) {
      p("      if (updating) {                  // 更新中不接受遙控");
      p("        ws.disconnect(num);");
      p("        break;");
      p("      }");
    }
    p("      if (owner < 0) {                 // 沒人在控制 → 這支手機接手");
    p("        owner = num;");
    p("        locked = true;");
    p("        cmdThrottle = cmdSteer = 0;");
    p("        lastCmdMs = millis();");
    p("        ws.sendTXT(num, String(\"N,\") + CAR_NAME);");
    if (c.ota) p("        ws.sendTXT(num, String(\"V,\") + FW_VERSION);");
    p("        sendStatus();");
    if (hasAux) p("        sendAux();");
    p("        Serial.printf(\"手機 #%u 開始控制\\n\", num);");
    p("      } else {                         // 已經有人在控制 → 拒絕");
    p("        ws.sendTXT(num, \"B\");");
    p("        ws.disconnect(num);");
    p("        Serial.printf(\"手機 #%u 被拒絕（#%d 正在控制）\\n\", num, owner);");
    p("      }");
    p("      break;");
    p("");
    p("    case WStype_DISCONNECTED:");
    p("      if (num == owner) {");
    p("        owner = -1;");
    p("        stopAll();");
    if (hasAux) p("        releaseHoldAux();");
    p("        locked = true;");
    p("        Serial.printf(\"手機 #%u 離開：停車\\n\", num);");
    p("      }");
    p("      break;");
    p("");
    p("    case WStype_TEXT: {");
    p("      if (num != owner || length == 0) return;");
    p("      char msg[32];");
    p("      size_t n = length < sizeof(msg) - 1 ? length : sizeof(msg) - 1;");
    p("      memcpy(msg, payload, n);");
    p("      msg[n] = '\\0';");
    p("      lastCmdMs = millis();");
    p("");
    p("      if (msg[0] == 'D') {             // D,油門,轉向");
    p("        int t = 0, s = 0;");
    p("        if (sscanf(msg, \"D,%d,%d\", &t, &s) == 2) {");
    p("          cmdThrottle = constrain(t, -100, 100);");
    p("          cmdSteer    = constrain(s, -100, 100);");
    p("        }");
    p("      } else if (msg[0] == 'G') {      // G,檔位（1 起算）");
    p("        int g = atoi(msg + 2);");
    p("        if (g >= 1 && g <= GEAR_COUNT) {");
    p("          gear = g - 1;");
    p("          Serial.printf(\"速度 %u 檔（最高 %u）\\n\", gear + 1, GEAR_MAX[gear]);");
    p("          sendStatus();");
    p("        }");
    if (hasAux) {
      p("      } else if (msg[0] == 'K') {      // K,按鈕編號,0或1");
      p("        int i = 0, v = 0;");
      p("        if (sscanf(msg, \"K,%d,%d\", &i, &v) == 2 && i >= 0 && i < AUX_COUNT) {");
      p("          setAux(i, v != 0);");
      p("          sendAux();");
      p("        }");
    }
    p("      } else if (msg[0] == 'X') {      // 急停");
    p("        locked = true;");
    p("        cmdThrottle = 0;");
    p("        stopAll();");
    if (hasAux) p("        releaseHoldAux();");
    p("        sendStatus();");
    p("        Serial.println(\"緊急停車：" + neutralText(c) + "後才會再動\");");
    p("      }");
    p("      break;");
    p("    }");
    p("");
    p("    default:");
    p("      break;");
    p("  }");
    p("}");
    p("");
    p("void setup() {");
    p("  pinMode(PIN_PWM1, OUTPUT);    // 最先把 PWM1 設成 LOW，馬達確定停住");
    p("  digitalWrite(PIN_PWM1, LOW);");
    p("  pinMode(PIN_DIR1, OUTPUT);");
    p("  pinMode(PIN_AIN2, OUTPUT);");
    p("  digitalWrite(PIN_AIN2, LOW);");
    if (hasAux) {
      p("  for (uint8_t i = 0; i < AUX_COUNT; i++) {");
      p("    pinMode(AUX_PIN[i], OUTPUT);");
      p("    digitalWrite(AUX_PIN[i], LOW);");
      p("  }");
    }
    p("");
    p("  ledcAttachChannel(PIN_PWM1, MOTOR_FREQ, MOTOR_BITS, CH_MOTOR);");
    p("  ledcAttachChannel(PIN_SERVO, SERVO_FREQ, SERVO_BITS, CH_SERVO);");
    p("  stopAll();");
    p("");
    p("  Serial.begin(115200);");
    oledEmit(p, c, "setup", OI);
    p("");
    if (ap) {
      p("  WiFi.mode(WIFI_AP);");
      p("  WiFi.softAP(AP_SSID, AP_PASS, AP_CHANNEL);");
      p("  WiFi.setSleep(false);         // 關掉省電，降低遙控延遲");
    } else {
      p("  WiFi.mode(WIFI_STA);");
      p("  WiFi.setHostname(HOSTNAME);");
      p("  WiFi.begin(WIFI_SSID, WIFI_PASS);");
      p("  Serial.printf(\"連線到 Wi-Fi「%s」\", WIFI_SSID);");
      p("  unsigned long t0 = millis();");
      p("  while (WiFi.status() != WL_CONNECTED) {   // 連上之前車子不會動（馬達已停住）");
      p("    delay(500);");
      p("    Serial.print('.');");
      p("    if (millis() - t0 > 20000) {           // 20 秒連不上：多半是名稱、密碼打錯或不是 2.4 GHz");
      p("      Serial.println(\"\\n連不上 Wi-Fi，請檢查 WIFI_SSID、WIFI_PASS（ESP32 只能連 2.4 GHz）；重試中…\");");
      p("      WiFi.disconnect();");
      p("      WiFi.begin(WIFI_SSID, WIFI_PASS);");
      p("      t0 = millis();");
      p("    }");
      p("  }");
      p("  Serial.println();");
      p("  WiFi.setSleep(false);         // 關掉省電，降低遙控延遲");
      p("  WiFi.setAutoReconnect(true);  // 斷線會自己重連");
      if (!c.otaIde) p("  if (MDNS.begin(HOSTNAME)) MDNS.addService(\"http\", \"tcp\", 80);");
    }
    if (c.otaIde) {
      p("");
      p("  // Arduino IDE 網路上傳（ArduinoOTA 會一併啟動 mDNS：" + c.hostname + ".local）");
      p("  ArduinoOTA.setHostname(HOSTNAME);");
      p("  ArduinoOTA.setPassword(OTA_PASS);");
      p("  ArduinoOTA.onEnd([]() { Serial.println(\"更新完成，重新開機\"); });");
      p("  ArduinoOTA.onError([](ota_error_t e) {");
      p("    Serial.printf(\"更新失敗（錯誤 %u），恢復遙控\\n\", (unsigned)e);");
      p("    updating = false;");
      p("  });");
      p("  ArduinoOTA.begin();");
      p("  MDNS.addService(\"http\", \"tcp\", 80);");
    }
    p("");
    p("  server.on(\"/\", []() { server.send(200, \"text/html; charset=utf-8\", PAGE); });");
    p("  server.onNotFound([]() {      // 其他網址一律導回遙控頁");
    p("    server.sendHeader(\"Location\", \"/\");");
    p("    server.send(302, \"text/plain\", \"\");");
    p("  });");
    if (c.ota) {
      p("  httpUpdater.setup(&server, \"/update\", OTA_USER, OTA_PASS);  // 瀏覽器開 /update 上傳 .bin");
      p("  Update.onProgress(otaProgress);");
    }
    p("  server.begin();");
    p("");
    p("  ws.begin();");
    p("  ws.onEvent(onWsEvent);");
    p("");
    if (ap) {
      p("  Serial.printf(\"Wi-Fi：%s（密碼 %s）\\n\", AP_SSID, AP_PASS);");
      p("  Serial.print(\"手機連上後用瀏覽器開 http://\");");
      p("  Serial.println(WiFi.softAPIP());");
    } else {
      p("  Serial.print(\"已連上，手機連同一個 Wi-Fi 後用瀏覽器開 http://\");");
      p("  Serial.println(WiFi.localIP());");
      p("  Serial.printf(\"（或 http://%s.local；Android 舊手機不支援 .local 時請用上面的 IP）\\n\", HOSTNAME);");
    }
    if (c.ota) {
      p("  Serial.printf(\"程式版本 %s；無線更新：瀏覽器開 /update（帳號 %s）\\n\", FW_VERSION, OTA_USER);");
      if (c.otaIde) p("  Serial.printf(\"Arduino IDE 網路連接埠：%s\\n\", HOSTNAME);");
    }
    p("}");
    p("");
    p("void loop() {");
    p("  server.handleClient();");
    p("  ws.loop();");
    if (c.otaIde) p("  ArduinoOTA.handle();");
    p("");
    if (c.ota) {
      p("  // 0. 無線更新中：馬達保持停止；太久沒進度（上傳中斷、檔案不對）就恢復遙控");
      p("  if (updating) {");
      p("    if (millis() - otaLastMs > OTA_STALL_MS) {");
      p("      updating = false;");
      p("      Serial.println(\"更新中斷，恢復遙控（原本的程式不受影響）\");");
      p("    }");
      p("    return;");
      p("  }");
      p("");
    }
    oledEmit(p, c, "loop", OI);
    p("  unsigned long now = millis();");
    p("  if (now - lastLoopMs < LOOP_MS) return;");
    p("  lastLoopMs = now;");
    p("");
    p("  // 1. 控制中的手機太久沒聲音（例如沒關網頁就走開）→ 讓出控制權");
    p("  if (owner >= 0 && now - lastCmdMs > RELEASE_MS) {");
    p("    Serial.printf(\"手機 #%d 太久沒回應：讓出控制權\\n\", owner);");
    p("    ws.disconnect(owner);");
    p("    owner = -1;");
    p("  }");
    p("");
    p("  // 2. 沒有手機在控制，或太久沒收到指令 → 停車、回正、鎖住");
    p("  if (owner < 0 || now - lastCmdMs > SIGNAL_TIMEOUT_MS) {");
    p("    if (!failSafe) {");
    p("      Serial.println(\"沒有遙控訊號：停車\");");
    if (hasAux) p("      releaseHoldAux();");
    p("      bool wasLocked = locked;");
    p("      locked = true;");
    p("      if (!wasLocked) sendStatus();");
    p("    }");
    p("    failSafe = true;");
    p("    locked = true;");
    p("    stopAll();");
    p("    return;");
    p("  }");
    p("  failSafe = false;");
    p("");
    p("  // 3. 轉向：隨時都可以轉");
    p("  servoWrite(steerToAngle(cmdSteer));");
    p("");
    p("  // 4. 油門：鎖住時要先回中間");
    p("  int t = cmdThrottle;");
    p("  if (locked) {");
    p("    if (abs(t) <= DEADZONE) {");
    p("      locked = false;");
    p("      sendStatus();");
    p("      Serial.println(\"已解鎖，可以開車\");");
    p("    }");
    p("    motorStop();");
    p("  } else if (t > DEADZONE) {");
    p("    motorRun(1, throttleToSpeed(t));    // 前進");
    p("  } else if (t < -DEADZONE) {");
    p("    motorRun(-1, throttleToSpeed(-t));  // 倒車");
    p("  } else {");
    p("    motorStop();");
    p("  }");
    p("}");
    return L.join("\n") + "\n";
  }

  var api = { DEFAULT_CFG: DEFAULT_CFG, MODES: MODES, THEMES: THEMES, PINS: PINS, BAD_PIN: BAD_PIN, AUX_N: AUX_N,
              pinLabel: pinLabel, norm: norm, validate: validate, keyMap: keyMap, url: url,
              genPage: genPage, genCode: genCode, sanitizeName: sanitizeName };
  if (typeof module !== "undefined" && module.exports) module.exports = api;
  else root.WifiBuilder = api;
})(this);
