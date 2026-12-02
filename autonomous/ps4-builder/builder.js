/* PS4 手把遙控程式產生器：設定、檢查、產生 ESP32 程式（純函式，瀏覽器與 node 共用） */
(function (root) {
  "use strict";

  var DEFAULT_CFG = {
    mode: "dual",                         // dual 雙搖桿｜single 單搖桿｜racing 賽車遊戲式｜dpad 十字鍵
    mac: "00:1a:7d:da:71:10",             // 手把記錄的主機位址（PS4_MAC）
    pinPwm: 25, pinDir: 26, pinServo: 27, // ESP32 GPIO
    forwardDir: "HIGH",
    center: 90, left: 60, right: 120,     // 伺服角度
    servoMinUs: 500, servoMaxUs: 2400,
    minSpeed: 70, deadzone: 12,
    gears: "120, 180, 255",               // 各檔最高速度，1～5 個
    startGear: 1,                         // 開機檔位（1 起算）
    timeoutMs: 500, reversePauseMs: 100,
    btnGearUp: "r1", btnGearDown: "l1", btnStop: "cross",
    lockFlash: true,                      // 鎖住時燈條閃爍
    rumbleConnect: true, rumbleGear: false, rumbleStop: true,
    rumblePower: 60, rumbleMs: 200,
    sketch: "ps4_car"
  };

  var MODES = {
    dual:   { name: "雙搖桿", en: "Dual Stick", desc: "左搖桿上下控制油門、右搖桿左右控制轉向（推越多越快、彎越大）。" },
    single: { name: "單搖桿", en: "Single Stick", desc: "只用左搖桿：上下是油門、左右是轉向，單手就能開。" },
    racing: { name: "賽車遊戲式", en: "Racing", desc: "R2 扳機前進、L2 扳機倒車（壓越深越快），左搖桿左右控制轉向。" },
    dpad:   { name: "十字鍵", en: "D-pad", desc: "↑ 前進、↓ 倒車、← → 左右轉，速度固定為目前檔位的最高速，適合初學者。" }
  };

  // 可指定的按鍵（PS 鍵保留給連線）
  var BUTTONS = [
    ["cross", "✕"], ["circle", "○"], ["square", "□"], ["triangle", "△"],
    ["l1", "L1"], ["r1", "R1"], ["l2", "L2"], ["r2", "R2"],
    ["l3", "L3（按下左搖桿）"], ["r3", "R3（按下右搖桿）"],
    ["share", "SHARE"], ["options", "OPTIONS"], ["touchpad", "觸控板（按下）"],
    ["up", "↑"], ["down", "↓"], ["left", "←"], ["right", "→"]
  ];
  var BTN_LABEL = {};
  BUTTONS.forEach(function (b) { BTN_LABEL[b[0]] = b[1]; });
  function btnShort(k) { return k === "none" ? "（不使用）" : (BTN_LABEL[k] || k).replace(/（.*）/, ""); }

  // 各操控方式已佔用的按鍵
  var RESERVED = { dual: [], single: [], racing: ["l2", "r2"], dpad: ["up", "down", "left", "right"] };

  // 燈條顏色：依檔位數自動配色（慢→快）
  var COLORS = {
    blue:   { name: "藍", rgb: [0, 0, 200], css: "#3b82f6" },
    green:  { name: "綠", rgb: [0, 160, 0], css: "#22c55e" },
    yellow: { name: "黃", rgb: [160, 110, 0], css: "#eab308" },
    orange: { name: "橘", rgb: [200, 50, 0], css: "#f97316" },
    red:    { name: "紅", rgb: [200, 0, 0], css: "#ef4444" }
  };
  var GEAR_COLORS = {
    1: ["green"], 2: ["green", "red"], 3: ["green", "yellow", "red"],
    4: ["blue", "green", "yellow", "red"], 5: ["blue", "green", "yellow", "orange", "red"]
  };
  function gearColors(n) { return (GEAR_COLORS[Math.min(5, Math.max(1, n))] || GEAR_COLORS[1]).map(function (k) { return COLORS[k]; }); }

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

  function parseGears(s) {
    return String(s == null ? "" : s).split(/[\s,，、]+/).filter(Boolean).map(Number);
  }

  function sanitizeName(s) {
    var n = String(s || "").trim().replace(/[^A-Za-z0-9_]/g, "_").replace(/_+/g, "_").slice(0, 60);
    if (!/^[A-Za-z]/.test(n)) n = "ps4_" + n;
    return n.replace(/_$/, "") || "ps4_car";
  }

  function normMac(s) { return String(s || "").trim().toLowerCase().replace(/-/g, ":"); }

  // 整理設定：補預設、轉型（validate 與 genCode 都先呼叫）
  function norm(cfg) {
    var c = Object.assign({}, DEFAULT_CFG, cfg || {});
    if (!MODES[c.mode]) c.mode = "dual";
    c.mac = normMac(c.mac);
    ["pinPwm", "pinDir", "pinServo", "center", "left", "right", "servoMinUs", "servoMaxUs",
     "minSpeed", "deadzone", "startGear", "timeoutMs", "reversePauseMs", "rumblePower", "rumbleMs"].forEach(function (k) {
      c[k] = int(c[k], DEFAULT_CFG[k]);
    });
    c.forwardDir = c.forwardDir === "LOW" ? "LOW" : "HIGH";
    c.gearList = parseGears(c.gears).map(function (v) { return Math.round(v); });
    c.lockFlash = !!c.lockFlash;
    c.rumbleConnect = !!c.rumbleConnect; c.rumbleGear = !!c.rumbleGear; c.rumbleStop = !!c.rumbleStop;
    c.sketch = sanitizeName(c.sketch);
    c.hasGears = c.gearList.length > 1;
    c.useUp = c.hasGears && c.btnGearUp !== "none";
    c.useDown = c.hasGears && c.btnGearDown !== "none";
    c.anyRumble = c.rumbleConnect || (c.rumbleGear && (c.useUp || c.useDown)) || c.rumbleStop;
    c.rumbleLevel = Math.max(0, Math.min(255, Math.round(c.rumblePower * 255 / 100)));
    return c;
  }

  function validate(cfg) {
    var c = norm(cfg), w = [];
    if (!/^([0-9a-f]{2}:){5}[0-9a-f]{2}$/.test(c.mac)) w.push("PS4_MAC 格式要像 00:1a:7d:da:71:10（6 組兩位 16 進位數字，用冒號隔開）。");
    else if (parseInt(c.mac.slice(0, 2), 16) % 2 === 1) w.push("PS4_MAC 第一組數字要是偶數（奇數是群播位址，ESP32 不接受），例如改成 " + ("0" + (parseInt(c.mac.slice(0, 2), 16) - 1).toString(16)).slice(-2) + c.mac.slice(2) + "。");

    var pins = [c.pinPwm, c.pinDir, c.pinServo];
    if (new Set(pins).size < 3) w.push("PWM1、DIR1、伺服三個腳位不能重複。");
    pins.forEach(function (n) {
      if (BAD_PIN[n]) w.push("GPIO" + n + "（" + BAD_PIN[n] + "）不能用來控制馬達或伺服。");
      else if (PINS.indexOf(n) < 0) w.push("GPIO" + n + " 不在 ESP32 DevKit 建議可用的腳位清單裡。");
    });

    ["center", "left", "right"].forEach(function (k) { if (c[k] < 0 || c[k] > 180) w.push("伺服角度要在 0～180。"); });
    if (c.servoMinUs >= c.servoMaxUs) w.push("伺服脈寬：0° 的脈寬要小於 180° 的脈寬。");
    if (c.servoMinUs < 300 || c.servoMaxUs > 2800) w.push("伺服脈寬請設在 300～2800 µs 之間。");

    var g = c.gearList;
    if (g.length < 1 || g.length > 5) w.push("檔位最高速度要填 1～5 個數字，用逗號隔開（例如 120, 180, 255）。");
    if (g.some(function (v) { return !(v >= 1 && v <= 255); })) w.push("各檔最高速度要是 1～255 的數字。");
    if (c.mode !== "dpad" && g.some(function (v) { return v < c.minSpeed; })) w.push("各檔最高速度不能小於最低速度 MIN_SPEED（" + c.minSpeed + "）。");
    if (c.startGear < 1 || c.startGear > Math.max(1, g.length)) w.push("開機檔位要在 1～" + Math.max(1, g.length) + " 之間。");
    if (c.mode !== "dpad") {
      if (c.minSpeed < 0 || c.minSpeed > 255) w.push("最低速度要在 0～255。");
      if (c.deadzone < 0 || c.deadzone > 100) w.push("死區要在 0～100。");
    }
    if (c.timeoutMs < 100 || c.timeoutMs > 5000) w.push("斷訊停車時間請設在 100～5000 ms。");
    if (c.reversePauseMs < 0 || c.reversePauseMs > 2000) w.push("換向停頓請設在 0～2000 ms。");

    // 按鍵
    var used = [];
    if (!BTN_LABEL[c.btnStop]) w.push("一定要指定急停鍵。");
    else used.push(["急停", c.btnStop]);
    if (c.useUp) used.push(["升檔", c.btnGearUp]);
    if (c.useDown) used.push(["降檔", c.btnGearDown]);
    used.forEach(function (u) {
      if (!BTN_LABEL[u[1]]) w.push(u[0] + "鍵不是可用的按鍵。");
      else if (RESERVED[c.mode].indexOf(u[1]) >= 0) w.push(u[0] + "鍵 " + btnShort(u[1]) + " 已經被「" + MODES[c.mode].name + "」拿來開車，請換一個鍵。");
    });
    for (var i = 0; i < used.length; i++) for (var j = i + 1; j < used.length; j++)
      if (used[i][1] === used[j][1]) w.push(used[i][0] + "和" + used[j][0] + "不能用同一個鍵（" + btnShort(used[i][1]) + "）。");

    if (c.anyRumble) {
      if (c.rumblePower < 1 || c.rumblePower > 100) w.push("震動強度要在 1～100。");
      if (c.rumbleMs < 50 || c.rumbleMs > 2000) w.push("震動時間請設在 50～2000 ms。");
    }
    return w.filter(function (v, k, a) { return a.indexOf(v) === k; });
  }

  // 燈條說明文字，例如「綠＝1 檔、黃＝2 檔、紅＝3 檔」
  function colorText(c) {
    return gearColors(c.gearList.length).map(function (col, i) { return col.name + "＝" + (i + 1) + " 檔"; }).join("、");
  }

  // 按鍵對照表（頁面與程式註解共用）
  function keyMap(cfg) {
    var c = norm(cfg), rows = [];
    var m = c.mode;
    if (m === "dual") { rows.push(["左搖桿 上／下", "油門：往上推前進、往下拉倒車，推越多越快"]); rows.push(["右搖桿 左／右", "轉向：推越多彎越大，放開回正"]); }
    if (m === "single") { rows.push(["左搖桿 上／下", "油門：往上推前進、往下拉倒車，推越多越快"]); rows.push(["左搖桿 左／右", "轉向：推越多彎越大，放開回正"]); }
    if (m === "racing") { rows.push(["R2 扳機", "前進，壓越深越快"]); rows.push(["L2 扳機", "倒車，壓越深越快（兩個一起壓會互相抵銷）"]); rows.push(["左搖桿 左／右", "轉向：推越多彎越大，放開回正"]); }
    if (m === "dpad") { rows.push(["↑／↓", "按住前進／倒車，速度＝目前檔位的最高速"]); rows.push(["←／→", "按住左轉／右轉（轉到設定的最大角度），放開回正"]); }
    if (c.hasGears) {
      if (c.useUp || c.useDown) rows.push([[c.useUp ? btnShort(c.btnGearUp) : "", c.useDown ? btnShort(c.btnGearDown) : ""].filter(Boolean).join("／"),
        (c.useUp && c.useDown ? "升檔／降檔" : c.useUp ? "升檔" : "降檔") + "（1～" + c.gearList.length + " 檔，最高速 " + c.gearList.join("／") + "）；燈條顏色：" + colorText(c) + (c.rumbleGear ? "；換檔時震一下" : "")]);
      else rows.push(["（無換檔鍵）", "固定在 " + c.startGear + " 檔（最高速 " + c.gearList[c.startGear - 1] + "，燈條" + (gearColors(c.gearList.length)[c.startGear - 1] || COLORS.green).name + "色）"]);
    }
    rows.push([btnShort(c.btnStop), "緊急停車，方向盤回正" + (c.rumbleStop ? "，手把震一下" : "") + "；" + neutralText(c) + "後才會再動" + (c.lockFlash ? "（鎖住時燈條閃爍）" : "")]);
    rows.push(["PS", "開機後按一下，手把連上 ESP32" + (c.rumbleConnect ? "（連上時震一下）" : "")]);
    return rows;
  }
  function neutralText(c) {
    return c.mode === "racing" ? "R2、L2 都放開" : c.mode === "dpad" ? "放開 ↑↓ 鍵" : "左搖桿放回中間";
  }

  // 補空白到指定寬度（全形字算 2 格，讓註解對齊）
  function dispWidth(s) {
    var w = 0;
    for (var i = 0; i < s.length; i++) { var k = s.charCodeAt(i); w += (k >= 0x2E80 && k <= 0x9FFF) || (k >= 0xFF00 && k <= 0xFF60) || (k >= 0x3000 && k <= 0x303F) ? 2 : 1; }
    return w;
  }
  function pad(s, n) { s = String(s); var w = dispWidth(s); while (w < n) { s += " "; w++; } return s; }
  function pad3(v) { return ("   " + v).slice(-3); }

  function genCode(cfg) {
    var c = norm(cfg), L = [];
    function p(s) { L.push(s == null ? "" : s); }
    var m = c.mode, stick = m === "dual" || m === "single" || m === "racing";
    var gearN = c.gearList.length;
    var cols = gearColors(gearN);

    // ---------- 開頭說明 ----------
    p("/*");
    p("  模型車（ESP32 版）：PS4 藍牙手把遙控－" + MODES[m].name + "操控");
    p("  由「PS4 遙控程式產生器」產生：");
    p("  https://yoshiagent.github.io/MechanicalAI/autonomous/ps4-builder/");
    p("  ---------------------------------------------------------------");
    p("  操作");
    keyMap(c).forEach(function (r) { p("    " + pad(r[0], 16) + "：" + r[1]); });
    p("");
    p("  燈條");
    p("    顏色＝目前檔位（" + colorText(c) + "）。");
    if (c.lockFlash) p("    恆亮＝可以開車；閃爍＝鎖住中（剛連線或按急停鍵之後），" + neutralText(c) + "就恢復恆亮。");
    p("");
    p("  安全設計");
    p("    1. 手把斷線，或超過 SIGNAL_TIMEOUT_MS 沒收到手把資料 → 馬達停、方向盤回正。");
    p("    2. 剛連線或按急停鍵之後先「鎖住」，" + neutralText(c) + "才解鎖，避免一連上就暴衝。");
    p("    3. 前進、倒車切換時先停 REVERSE_PAUSE_MS，保護馬達與齒輪。");
    p("");
    p("  硬體（和「S 形來回範例程式（ESP32 版）」相同，腳位見下方「腳位」）");
    p("    ESP32 DevKit（ESP32-WROOM-32，30 pin；燒錄時板子選 ESP32 Dev Module）");
    p("    雙向電位轉換板（LV＝3.3 V 側、HV＝5 V 側）：ESP32 3V3 → 3V3；5V → 5V；GND 相連");
    p("    PWM 雙馬達驅動模組（只用 M1，L9110），J3 邏輯電源接 5V");
    p("      " + pinLabel(c.pinPwm) + "（GPIO" + c.pinPwm + "）→ 轉換板 → PWM1  速度：0～255");
    p("      " + pinLabel(c.pinDir) + "（GPIO" + c.pinDir + "）→ 轉換板 → DIR1  方向：HIGH／LOW");
    p("      " + pinLabel(c.pinPwm) + " 另接 2.2 kΩ 到 GND（下拉）：開機／燒錄時讓 PWM1 保持 LOW，馬達不會自己轉");
    p("    MG90S 伺服馬達（轉向）");
    p("      " + pinLabel(c.pinServo) + "（GPIO" + c.pinServo + "）→ 轉換板 → 訊號線（橘）；紅接 5V、棕接 GND");
    p("    ESP32 由 VIN 腳接 5V 供電，全部共地。");
    p("");
    p("  需要");
    p("    1. ESP32 開發板套件 3.2.1（開發板管理員搜尋 esp32）。");
    p("    2. 程式庫「PS4Controller」（Juan Pablo Marquez，程式庫管理員搜尋 PS4Controller）。");
    p("    3. 手把裡記錄的主機位址要和下方 PS4_MAC 相同（用 SixaxisPairTool 讀出或改寫）。");
    p("*/");
    p("");
    p("#include <PS4Controller.h>");
    p("#include <esp_gap_bt_api.h>");
    p("");
    p("#if !defined(ESP_ARDUINO_VERSION_MAJOR) || ESP_ARDUINO_VERSION_MAJOR < 3");
    p("#error \"請到開發板管理員把 esp32 套件換成 3.2.1 版\"");
    p("#endif");
    p("");
    p("// ---------- 手把 ----------");
    p("const char *PS4_MAC = \"" + c.mac.replace(/[^0-9a-f:]/g, "") + "\";  // 手把裡記錄的主機位址（用 SixaxisPairTool 查）");
    p("");
    p("// ---------- 腳位 ----------");
    p("const uint8_t PIN_PWM1  = " + pad(c.pinPwm + ";", 4) + "  // " + pinLabel(c.pinPwm) + "，經轉換板到驅動模組 PWM1；另接 2.2 kΩ 下拉");
    p("const uint8_t PIN_DIR1  = " + pad(c.pinDir + ";", 4) + "  // " + pinLabel(c.pinDir) + "，經轉換板到驅動模組 DIR1");
    p("const uint8_t PIN_SERVO = " + pad(c.pinServo + ";", 4) + "  // " + pinLabel(c.pinServo) + "，經轉換板到伺服訊號線");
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
    p("const uint8_t STEER_LEFT   = " + pad(c.left + ";", 4) + "  // 伺服角度：" + (m === "dpad" ? "按 ←" : "推到最左"));
    p("const uint8_t STEER_RIGHT  = " + pad(c.right + ";", 4) + "  // 伺服角度：" + (m === "dpad" ? "按 →" : "推到最右"));
    p("");
    p("const uint16_t SERVO_MIN_US = " + c.servoMinUs + ";   // MG90S 0° 的脈寬（µs）");
    p("const uint16_t SERVO_MAX_US = " + c.servoMaxUs + ";  // MG90S 180° 的脈寬（µs）");
    p("");
    if (stick) {
      p("const int     DEADZONE  = " + pad(c.deadzone + ";", 4) + "  // " + (m === "racing" ? "扳機與搖桿的死區（扳機 0～255、搖桿 -127～127 都換算成 ±127）" : "搖桿中間的死區（-127～127 中的 ±" + c.deadzone + " 當作沒推）"));
      p("const uint8_t MIN_SPEED = " + pad(c.minSpeed + ";", 4) + "  // " + (m === "racing" ? "扳機剛壓下時的速度" : "搖桿剛推出死區時的速度") + "（太小馬達轉不動）");
    }
    p("const uint8_t GEAR_MAX[] = { " + c.gearList.join(", ") + " };  // " + (gearN > 1 ? "1～" + gearN + " 檔的最高速度（0～255）" : "最高速度（0～255）"));
    p("const uint8_t GEAR_COUNT = sizeof(GEAR_MAX) / sizeof(GEAR_MAX[0]);");
    p("const uint8_t START_GEAR = " + (c.startGear - 1) + ";              // 開機時的檔位（0＝1 檔）");
    p("");
    p("// " + (gearN > 1 ? "各檔" : "") + "燈條顏色（紅, 綠, 藍；0～255）" + (gearN > 1 ? "，筆數要和 GEAR_MAX 一樣" : ""));
    p("const uint8_t GEAR_COLOR[][3] = {");
    c.gearList.forEach(function (v, i) {
      var col = cols[i] || COLORS.green;
      p("  { " + col.rgb.map(pad3).join(", ") + " },  // " + (gearN > 1 ? (i + 1) + " 檔：" : "") + col.name);
    });
    p("};");
    if (c.lockFlash) p("const uint8_t FLASH_MS10 = 25;  // 鎖住時燈條閃爍：亮 250 ms、暗 250 ms（單位 10 ms）");
    if (c.anyRumble) {
      p("");
      p("const uint8_t RUMBLE_LEVEL = " + pad(c.rumbleLevel + ";", 4) + "      // 震動強度 0～255（產生器設定 " + c.rumblePower + "%）");
      p("const unsigned long RUMBLE_MS = " + c.rumbleMs + ";  // 震動時間（ms）");
    }
    p("");
    p("const unsigned long SIGNAL_TIMEOUT_MS = " + pad(c.timeoutMs + ";", 5) + " // 超過這麼久沒收到手把資料就停車");
    p("const unsigned long REVERSE_PAUSE_MS  = " + pad(c.reversePauseMs + ";", 5) + " // 前進、倒車切換時先停的時間");
    p("const unsigned long LOOP_MS           = 10;    // 每 10 ms 更新一次馬達與伺服");
    p("");
    p("// ---------- 狀態 ----------");
    p("volatile unsigned long lastReportMs = 0;  // 最後一次收到手把資料的時間");
    if (c.useUp) p("volatile bool reqGearUp   = false;        // 按了升檔鍵 " + btnShort(c.btnGearUp));
    if (c.useDown) p("volatile bool reqGearDown = false;        // 按了降檔鍵 " + btnShort(c.btnGearDown));
    p("volatile bool reqStop     = false;        // 按了急停鍵 " + btnShort(c.btnStop));
    p("volatile bool reqConnect  = false;        // 剛連線，要設定燈條");
    p("");
    p("uint8_t gear     = START_GEAR;");
    p("bool    locked   = true;   // true＝鎖住：" + neutralText(c) + "才解鎖");
    p("bool    failSafe = true;   // true＝目前因斷線／逾時而停車");
    p("int8_t  curDir   = 0;      // 目前方向：1 前進、-1 倒車、0 停止");
    p("int     curAngle = -1;     // 目前伺服角度（-1＝還沒送過）");
    if (c.anyRumble) {
      p("bool    rumbling = false;  // 手把正在震動");
      p("unsigned long rumbleEndMs = 0;");
    }
    p("");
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
    p("  curDir = 0;");
    p("}");
    p("");
    p("// dir：1 前進、-1 倒車；speed：0～255");
    p("void motorRun(int8_t dir, uint8_t speed) {");
    p("  if (curDir != 0 && dir != curDir) {  // 換方向：先停一下");
    p("    motorStop();");
    p("    delay(REVERSE_PAUSE_MS);");
    p("  }");
    p("  digitalWrite(PIN_DIR1, dir > 0 ? FORWARD_DIR : !FORWARD_DIR);");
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
    p("// ---------- 手把回呼（在藍牙工作中執行，只記錄、不動馬達） ----------");
    p("void onPs4Report() {");
    p("  lastReportMs = millis();");
    if (c.useUp) p("  if (PS4.event.button_down." + c.btnGearUp + ") reqGearUp = true;");
    if (c.useDown) p("  if (PS4.event.button_down." + c.btnGearDown + ") reqGearDown = true;");
    p("  if (PS4.event.button_down." + c.btnStop + ") reqStop = true;");
    p("}");
    p("");
    p("void onPs4Connect() {");
    p("  lastReportMs = millis();");
    p("  reqConnect = true;");
    p("  Serial.println(\"手把已連線\");");
    p("}");
    p("");
    p("void onPs4Disconnect() {");
    p("  Serial.println(\"手把已斷線\");");
    p("}");
    p("");
    p("// ---------- 手把輸出（燈條" + (c.lockFlash ? "＋閃爍" : "") + (c.anyRumble ? "＋震動" : "") + "一起送；只在狀態改變時送，送太頻繁會塞爆） ----------");
    p("void sendOutput() {");
    p("  const uint8_t *c = GEAR_COLOR[gear];");
    p("  PS4.setLed(c[0], c[1], c[2]);");
    if (c.lockFlash) {
      p("  if (locked) PS4.setFlashRate(FLASH_MS10, FLASH_MS10);");
      p("  else        PS4.setFlashRate(0, 0);          // 0, 0＝恆亮");
    }
    if (c.anyRumble) p("  PS4.setRumble(0, rumbling ? RUMBLE_LEVEL : 0);  // 參數：小馬達, 大馬達");
    p("  PS4.sendToController();");
    p("}");
    if (c.anyRumble) {
      p("");
      p("// 手把震一下（RUMBLE_MS 後在 loop() 裡關掉）");
      p("void buzz() {");
      p("  rumbling = true;");
      p("  rumbleEndMs = millis() + RUMBLE_MS;");
      p("}");
    }
    p("");
    p("void showGear() {");
    p("  Serial.printf(\"速度 %u 檔（最高 %u）\\n\", gear + 1, GEAR_MAX[gear]);");
    p("}");
    p("");
    p("// ESP32 記住的舊藍牙配對有時會讓手把連不上，開機先清掉");
    p("void clearPairedDevices() {");
    p("  int n = esp_bt_gap_get_bond_device_num();");
    p("  if (n <= 0) return;");
    p("  esp_bd_addr_t list[20];");
    p("  if (n > 20) n = 20;");
    p("  if (esp_bt_gap_get_bond_device_list(&n, list) == ESP_OK) {");
    p("    for (int i = 0; i < n; i++) esp_bt_gap_remove_bond_device(list[i]);");
    p("  }");
    p("}");
    if (stick) {
      p("");
      p("// ---------- 輸入換算 ----------");
      p("// 搖桿 X（-127～127）→ 伺服角度");
      p("int stickToAngle(int x) {");
      p("  if (x > DEADZONE)  return map(x, DEADZONE, 127, STEER_CENTER, STEER_RIGHT);");
      p("  if (x < -DEADZONE) return map(x, -DEADZONE, -127, STEER_CENTER, STEER_LEFT);");
      p("  return STEER_CENTER;");
      p("}");
      p("");
      p("// 油門量（DEADZONE～127）→ 速度（MIN_SPEED～目前檔位最高速）");
      p("uint8_t throttleToSpeed(int t) {");
      p("  long s = map(t, DEADZONE, 127, MIN_SPEED, GEAR_MAX[gear]);");
      p("  return (uint8_t)constrain(s, 0, 255);");
      p("}");
    }
    p("");
    p("void setup() {");
    p("  pinMode(PIN_PWM1, OUTPUT);    // 最先把 PWM1 設成 LOW，馬達確定停住");
    p("  digitalWrite(PIN_PWM1, LOW);");
    p("  pinMode(PIN_DIR1, OUTPUT);");
    p("");
    p("  ledcAttachChannel(PIN_PWM1, MOTOR_FREQ, MOTOR_BITS, CH_MOTOR);");
    p("  ledcAttachChannel(PIN_SERVO, SERVO_FREQ, SERVO_BITS, CH_SERVO);");
    p("  stopAll();");
    p("");
    p("  Serial.begin(115200);");
    p("  PS4.attach(onPs4Report);");
    p("  PS4.attachOnConnect(onPs4Connect);");
    p("  PS4.attachOnDisconnect(onPs4Disconnect);");
    p("");
    p("  // 自己把 PS4_MAC 轉成 6 個位元組再交給函式庫");
    p("  // （函式庫的 PS4.begin(PS4_MAC) 解析位址時會寫出陣列範圍，所以不用它）");
    p("  uint8_t mac[6];");
    p("  if (sscanf(PS4_MAC, \"%hhx:%hhx:%hhx:%hhx:%hhx:%hhx\",");
    p("             &mac[0], &mac[1], &mac[2], &mac[3], &mac[4], &mac[5]) == 6) {");
    p("    ps4SetBluetoothMacAddress(mac);");
    p("  } else {");
    p("    Serial.println(\"PS4_MAC 格式錯誤，請改成像 00:1a:7d:da:71:10 的寫法\");");
    p("  }");
    p("  PS4.begin();");
    p("  clearPairedDevices();");
    p("  Serial.printf(\"ESP32 藍牙位址：%s\\n\", PS4.getAddress().c_str());");
    p("  Serial.println(\"等待手把連線：按手把中間的 PS 鍵\");");
    p("}");
    p("");
    p("void loop() {");
    p("  unsigned long last = lastReportMs;  // 先讀最後收到的時間，再讀現在時間");
    p("  unsigned long now  = millis();");
    p("");
    p("  // 1. 斷線或太久沒收到資料 → 停車、回正、鎖住");
    p("  if (!PS4.isConnected() || now - last > SIGNAL_TIMEOUT_MS) {");
    p("    if (!failSafe) Serial.println(\"沒有手把訊號：停車\");");
    p("    failSafe = true;");
    p("    locked = true;");
    if (c.anyRumble) p("    rumbling = false;");
    p("    stopAll();");
    p("    delay(LOOP_MS);");
    p("    return;");
    p("  }");
    p("  failSafe = false;");
    p("");
    p("  // 2. 處理按鍵（有變化才送燈條" + (c.anyRumble ? "／震動" : "") + "給手把）");
    p("  bool changed = false;");
    p("  if (reqConnect)  { reqConnect = false; showGear();" + (c.rumbleConnect ? " buzz();" : "") + " changed = true; }");
    if (c.useUp) p("  if (reqGearUp)   { reqGearUp = false;   if (gear < GEAR_COUNT - 1) gear++; showGear();" + (c.rumbleGear ? " buzz();" : "") + " changed = true; }");
    if (c.useDown) p("  if (reqGearDown) { reqGearDown = false; if (gear > 0) gear--;              showGear();" + (c.rumbleGear ? " buzz();" : "") + " changed = true; }");
    p("  if (reqStop) {");
    p("    reqStop = false;");
    p("    locked = true;");
    p("    stopAll();");
    if (c.rumbleStop) p("    buzz();");
    p("    changed = true;");
    p("    Serial.println(\"緊急停車：" + neutralText(c) + "後才會再動\");");
    p("  }");
    if (c.anyRumble) p("  if (rumbling && (long)(now - rumbleEndMs) >= 0) { rumbling = false; changed = true; }  // 震動時間到");
    p("");
    if (m === "dual" || m === "single") {
      p("  // 3. 讀搖桿（LStickY 往上推是正值）");
      p("  int throttle = PS4.LStickY();  // -127～127，正＝前進");
      p("  int steerX   = PS4." + (m === "dual" ? "RStickX" : "LStickX") + "();  // -127～127，正＝往右（" + (m === "dual" ? "右" : "左") + "搖桿）");
      p("");
      p("  // 4. 轉向：隨時都可以轉");
      p("  servoWrite(stickToAngle(steerX));");
    } else if (m === "racing") {
      p("  // 3. 讀扳機與搖桿：R2 前進、L2 倒車（0～255，壓越深越大）");
      p("  int r2 = PS4.R2Value();");
      p("  int l2 = PS4.L2Value();");
      p("  int throttle = map(r2 - l2, -255, 255, -127, 127);  // 正＝前進；兩個一起壓互相抵銷");
      p("  int steerX   = PS4.LStickX();                       // -127～127，正＝往右");
      p("");
      p("  // 4. 轉向：隨時都可以轉");
      p("  servoWrite(stickToAngle(steerX));");
    } else {
      p("  // 3. 讀十字鍵：↑ 前進、↓ 倒車（兩個一起按＝停）");
      p("  int throttle = 0;");
      p("  if (PS4.Up() && !PS4.Down()) throttle = 1;");
      p("  if (PS4.Down() && !PS4.Up()) throttle = -1;");
      p("");
      p("  // 4. 轉向：← 左轉、→ 右轉，放開回正");
      p("  int angle = STEER_CENTER;");
      p("  if (PS4.Left() && !PS4.Right()) angle = STEER_LEFT;");
      p("  if (PS4.Right() && !PS4.Left()) angle = STEER_RIGHT;");
      p("  servoWrite(angle);");
    }
    p("");
    p("  // 5. 油門：鎖住時要先" + neutralText(c));
    p("  if (locked) {");
    p("    if (" + (stick ? "abs(throttle) <= DEADZONE" : "throttle == 0") + ") {");
    p("      locked = false;");
    p("      changed = true;" + (c.lockFlash ? "  // 燈條改回恆亮" : ""));
    p("      Serial.println(\"已解鎖，可以開車\");");
    p("    }");
    p("    motorStop();");
    if (stick) {
      p("  } else if (throttle > DEADZONE) {");
      p("    motorRun(1, throttleToSpeed(throttle));    // 前進");
      p("  } else if (throttle < -DEADZONE) {");
      p("    motorRun(-1, throttleToSpeed(-throttle));  // 倒車");
    } else {
      p("  } else if (throttle > 0) {");
      p("    motorRun(1, GEAR_MAX[gear]);   // 前進：目前檔位的最高速");
      p("  } else if (throttle < 0) {");
      p("    motorRun(-1, GEAR_MAX[gear]);  // 倒車");
    }
    p("  } else {");
    p("    motorStop();");
    p("  }");
    p("");
    p("  if (changed) sendOutput();");
    p("  delay(LOOP_MS);");
    p("}");
    return L.join("\n") + "\n";
  }

  var api = { DEFAULT_CFG: DEFAULT_CFG, MODES: MODES, BUTTONS: BUTTONS, RESERVED: RESERVED, PINS: PINS, BAD_PIN: BAD_PIN,
              COLORS: COLORS, gearColors: gearColors,
              pinLabel: pinLabel, btnShort: btnShort, norm: norm, validate: validate, keyMap: keyMap, genCode: genCode, sanitizeName: sanitizeName };
  if (typeof module !== "undefined" && module.exports) module.exports = api;
  else root.PS4Builder = api;
})(this);
