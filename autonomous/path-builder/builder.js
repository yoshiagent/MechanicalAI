/* 模型車動作程式產生器：路徑模擬＋Arduino 程式產生（Uno／ESP8266／ESP32；純函式，瀏覽器與 node 共用） */
(function (root) {
  "use strict";

  var DEFAULT_CFG = {
    sketch: "my_car_path",
    board: "uno",                 // "uno"｜"esp8266"（WEMOS D1 mini）｜"esp32"（ESP32 DevKit）
    pinDir: 9, pinPwm: 10, pinServo: 6,               // Uno 腳位（數字）
    espDir: "D6", espPwm: "D5", espServo: "D7",       // D1 mini 腳位（絲印名稱）
    e32Dir: 26, e32Pwm: 25, e32Servo: 27, e32Ain2: 33, // ESP32 腳位（GPIO 編號；e32Ain2＝TB6612 AIN2）
    espShifter: true,             // ESP8266／ESP32 經雙向電位轉換板升到 5 V
    forwardDir: "HIGH",
    speed: 160,
    center: 90, left: 60, right: 120,
    servoMinUs: 500, servoMaxUs: 2400,
    settleMs: 300,
    startDelayMs: 2000,
    returnHome: true,
    pauseAtEndMs: 2000,
    rounds: 1,
    pauseRoundMs: 1000,
    // 只用於預覽（示意）
    simSpeedCm: 40,      // 全速（255）時車速 cm/s
    wheelAt30: 25,       // 伺服偏 30° 時車輪轉角（度）
    wheelbaseCm: 16
  };

  // 一步：{ act: "fwd"|"back"|"stop", steer: "center"|"left"|"right"|"custom", angle, sec, speed(""=預設), note }
  var PRESETS = {
    s: { name: "S 形來回（範例）", steps: [
      { act: "fwd", steer: "center", sec: 3, note: "先直線行駛" },
      { act: "fwd", steer: "left", sec: 3, note: "左彎（S 上半）" },
      { act: "fwd", steer: "center", sec: 1, note: "S 中間直走" },
      { act: "fwd", steer: "right", sec: 3, note: "右彎（S 下半）" },
      { act: "fwd", steer: "center", sec: 3, note: "再直線行駛" }], returnHome: true },
    line: { name: "直線來回", steps: [
      { act: "fwd", steer: "center", sec: 4, note: "直線前進" }], returnHome: true },
    square: { name: "繞方形一圈", steps: [
      { act: "fwd", steer: "center", sec: 2, note: "第 1 邊" }, { act: "fwd", steer: "left", sec: 2.2, note: "左轉約 90°" },
      { act: "fwd", steer: "center", sec: 2, note: "第 2 邊" }, { act: "fwd", steer: "left", sec: 2.2, note: "左轉約 90°" },
      { act: "fwd", steer: "center", sec: 2, note: "第 3 邊" }, { act: "fwd", steer: "left", sec: 2.2, note: "左轉約 90°" },
      { act: "fwd", steer: "center", sec: 2, note: "第 4 邊" }, { act: "fwd", steer: "left", sec: 2.2, note: "左轉回到起點方向" }],
      returnHome: false },
    eight: { name: "8 字", steps: [
      { act: "fwd", steer: "left", sec: 8.6, note: "左圈" },
      { act: "fwd", steer: "right", sec: 8.6, note: "右圈" }], returnHome: false },
    park: { name: "倒車入庫", steps: [
      { act: "fwd", steer: "center", sec: 2.5, note: "開過車位" },
      { act: "stop", steer: "center", sec: 1, note: "停一下" },
      { act: "back", steer: "right", sec: 2, note: "方向盤打右倒車" },
      { act: "back", steer: "left", sec: 2, note: "方向盤打左回正" },
      { act: "back", steer: "center", sec: 1, note: "直線倒進去" }], returnHome: false }
  };

  // D1 mini 絲印 → GPIO；開機模式腳
  var ESP_GPIO = { D0: 16, D1: 5, D2: 4, D3: 0, D4: 2, D5: 14, D6: 12, D7: 13, D8: 15 };
  var ESP_BOOT = { D3: "GPIO0", D4: "GPIO2", D8: "GPIO15" };
  // ESP32 DevKit（30 pin）可選的 GPIO 與絲印；開機設定腳、只能輸入的腳
  var E32_PINS = [4, 13, 14, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33, 2, 5, 12, 15, 34, 35];
  var E32_LABEL = { 16: "RX2", 17: "TX2" };
  var E32_BOOT = { 2: 1, 5: 1, 12: 1, 15: 1 };
  var E32_INPUT = { 34: 1, 35: 1 };
  function e32Label(n) { n = Number(n); return E32_LABEL[n] || ("D" + n); }

  function clamp(v, a, b) { return Math.min(b, Math.max(a, v)); }
  function num(v, d) { var n = Number(v); return isFinite(n) ? n : d; }

  function stepAngle(cfg, s) {
    if (s.steer === "left") return cfg.left;
    if (s.steer === "right") return cfg.right;
    if (s.steer === "custom") return clamp(Math.round(num(s.angle, cfg.center)), 0, 180);
    return cfg.center;
  }
  function stepSpeed(cfg, s) {
    return (s.speed === "" || s.speed === undefined || s.speed === null) ? cfg.speed : clamp(Math.round(num(s.speed, cfg.speed)), 0, 255);
  }
  function stepMs(s) { return Math.max(0, Math.round(num(s.sec, 0) * 1000)); }

  // ---------- 路徑模擬（自行車模型，示意） ----------
  // 回傳 { segs: [{i, pts:[[x,y]...], back:bool}], end:{x,y,th}, totalMs }
  function simulate(cfg, steps) {
    var x = 0, y = 0, th = Math.PI / 2;  // 車頭朝上（+y）
    var dt = 0.02, L = Math.max(1, num(cfg.wheelbaseCm, 16));
    var segs = [], totalMs = num(cfg.startDelayMs, 0);

    function run(s, i, reverse) {
      var ms = stepMs(s), ang = stepAngle(cfg, s);
      totalMs += (s.act === "stop" ? 0 : num(cfg.settleMs, 0)) + ms;
      var pts = [[x, y]];
      if (s.act !== "stop") {
        var d = (s.act === "fwd" ? 1 : -1) * (reverse ? -1 : 1);
        var v = num(cfg.simSpeedCm, 40) * stepSpeed(cfg, s) / 255;
        var delta = (cfg.center - ang) / 30 * num(cfg.wheelAt30, 25);     // 度，正＝左
        delta = clamp(delta, -35, 35) * Math.PI / 180;
        var n = Math.max(1, Math.round(ms / 1000 / dt));
        for (var k = 0; k < n; k++) {
          x += d * v * Math.cos(th) * dt;
          y += d * v * Math.sin(th) * dt;
          th += d * v / L * Math.tan(delta) * dt;
          if (k % 3 === 2 || k === n - 1) pts.push([x, y]);
        }
      }
      segs.push({ i: i, pts: pts, back: reverse, act: s.act });
    }

    var rounds = Math.max(1, Math.round(num(cfg.rounds, 1)));
    // 預覽只畫第一輪（之後的輪重複同一路徑）
    steps.forEach(function (s, i) { run(s, i, false); });
    var endFwd = { x: x, y: y, th: th };
    if (cfg.returnHome) {
      totalMs += num(cfg.pauseAtEndMs, 0);
      for (var j = steps.length - 1; j >= 0; j--) run(steps[j], j, true);
    }
    var oneRound = totalMs - num(cfg.startDelayMs, 0);
    totalMs = num(cfg.startDelayMs, 0) + oneRound * rounds + (rounds - 1) * num(cfg.pauseRoundMs, 0);
    return { segs: segs, endFwd: endFwd, end: { x: x, y: y, th: th }, totalMs: totalMs };
  }

  // ---------- 程式產生 ----------
  var ACT_NAME = { fwd: "前進", back: "倒車", stop: "停車" };
  var STEER_NAME = { center: "直走", left: "左轉", right: "右轉", custom: "自訂角度" };

  // 放進註解的文字：避免 */ 提早結束區塊註解、\ 讓 // 註解延續到下一行
  function cmt(s) { return String(s || "").replace(/\*\//g, "* /").replace(/\\/g, "＼").replace(/[\r\n]+/g, " ").trim(); }
  function pad(s, n) { s = String(s); while (s.length < n) s += " "; return s; }
  function secText(ms) { return (ms / 1000).toString().replace(/\.0+$/, "") + " 秒"; }

  function describe(cfg, s) {
    var ang = stepAngle(cfg, s);
    var t = ACT_NAME[s.act] + "・" + (s.steer === "custom" ? "轉向 " + ang + "°" : STEER_NAME[s.steer]) + "・" + secText(stepMs(s));
    if (s.act !== "stop" && stepSpeed(cfg, s) !== cfg.speed) t += "・速度 " + stepSpeed(cfg, s);
    return t;
  }

  function sanitizeName(n) {
    n = String(n || "").replace(/[^A-Za-z0-9_]/g, "_");
    if (!/^[A-Za-z_]/.test(n)) n = "car_" + n;
    return n.slice(0, 60) || "my_car_path";
  }

  function genCode(cfg, steps, stamp) {
    var L = [];
    var p = function (s) { L.push(s === undefined ? "" : s); };
    var ret = !!cfg.returnHome, rounds = Math.max(1, Math.round(num(cfg.rounds, 1)));
    var esp = cfg.board === "esp8266", e32 = cfg.board === "esp32";
    var useLed = esp && [cfg.espDir, cfg.espPwm, cfg.espServo].indexOf("D4") < 0;
    p("/*");
    p("  模型車自訂動作（由「模型車動作程式產生器」產生" + (stamp ? "，" + stamp : "") + "）");
    p("  ---------------------------------------------------------------");
    p("  動作步驟：");
    steps.forEach(function (s, i) {
      p("    " + (i + 1) + ". " + describe(cfg, s) + (s.note ? "  （" + cmt(s.note) + "）" : ""));
    });
    if (ret) p("  走完後：停 " + secText(num(cfg.pauseAtEndMs, 0)) + " → 原路返回（步驟倒序、前進與倒車互換）");
    else p("  走完後：停止（不返回）");
    p("  重複 " + rounds + " 次" + (rounds > 1 ? "，每次之間停 " + secText(num(cfg.pauseRoundMs, 0)) : ""));
    p("");
    if (esp) {
      var sh = cfg.espShifter !== false;
      p("  硬體（WEMOS D1 mini／ESP8266，燒錄時板子選 LOLIN(WEMOS) D1 R2 & mini）");
      if (sh) {
        p("    雙向電位轉換板（LV＝3.3 V 側、HV＝5 V 側）：3V3 接 D1 mini 3V3、5V 接 5V，GND 相連");
        p("    PWM 雙馬達驅動模組（只用 M1，J3 邏輯電源接 5V）：");
        p("      " + cfg.espPwm + " → 轉換板 → PWM1；" + cfg.espDir + " → 轉換板 → DIR1");
        p("      " + cfg.espPwm + " 另接 2.2 kΩ 到 GND（下拉），開機／燒錄時 PWM1 保持 LOW，馬達不會自己轉");
        p("    MG90S 伺服機（轉向）：" + cfg.espServo + " → 轉換板 → 訊號線（橘）；紅接 5V、棕接 GND");
      } else {
        p("    PWM 雙馬達驅動模組（只用 M1）：" + cfg.espPwm + " → PWM1、" + cfg.espDir + " → DIR1");
        p("      J3 邏輯電源接 D1 mini 的 3V3（74AC08 接 5V 時，3.3 V 不保證算 HIGH）");
        p("    MG90S 伺服機（轉向）：" + cfg.espServo + " → 訊號線（橘）；紅接 5V、棕接 GND");
      }
      p("    全部共地。" + (useLed ? "板上 LED（D4，低電位亮）：跑路徑時亮，跑完熄滅。" : ""));
      p("");
      p("  ESP8266 的 Servo.h 不占用 analogWrite 的計時器，可以直接用，伺服脈波由背景持續送出。");
      p("  analogWriteRange(255) 讓速度範圍和 Uno 版一樣是 0～255。用不到 Wi-Fi，開機就關掉。");
    } else if (e32) {
      var sh2 = cfg.espShifter !== false;
      var lp = e32Label(cfg.e32Pwm), ld = e32Label(cfg.e32Dir), ls = e32Label(cfg.e32Servo);
      p("  硬體（ESP32 DevKit／ESP32-WROOM-32，燒錄時板子選 ESP32 Dev Module；需 esp32 開發板套件 3.x 以上）");
      if (sh2) {
        p("    雙向電位轉換板（LV＝3.3 V 側、HV＝5 V 側）：3V3 接 ESP32 3V3、5V 接 5V，GND 相連");
        p("    PWM 雙馬達驅動模組（只用 M1，J3 邏輯電源接 5V）：");
        p("      " + lp + " → 轉換板 → PWM1；" + ld + " → 轉換板 → DIR1");
        p("      " + e32Label(cfg.e32Ain2) + " → 轉換板 → TB6612 AIN2（換 TB6612 才要接；這時 PWM1→PWMA、DIR1→AIN1）");
        p("      " + lp + " 另接 2.2 kΩ 到 GND（下拉），開機／燒錄時 PWM1 保持 LOW，馬達不會自己轉");
        p("    MG90S 伺服機（轉向）：" + ls + " → 轉換板 → 訊號線（橘）；紅接 5V、棕接 GND");
      } else {
        p("    PWM 雙馬達驅動模組（只用 M1）：" + lp + " → PWM1、" + ld + " → DIR1");
        p("      換 TB6612 時再加 " + e32Label(cfg.e32Ain2) + " → AIN2（這時 PWM1→PWMA、DIR1→AIN1）");
        p("      J3 邏輯電源接 ESP32 的 3V3（74AC08 接 5V 時，3.3 V 不保證算 HIGH）");
        p("    MG90S 伺服機（轉向）：" + ls + " → 訊號線（橘）；紅接 5V、棕接 GND");
      }
      p("    ESP32 由 VIN 腳接 5V 供電，全部共地。");
      p("");
      p("  ESP32 沒有內建 Servo.h，馬達與伺服都用 LEDC 硬體 PWM：");
      p("    馬達 1 kHz、8 位元（0～255）；伺服 50 Hz、16 位元，兩路用不同通道（0、2）、各用一個計時器。");
    } else {
      p("  硬體（ATmega328，16 MHz，燒錄時板子選 Arduino Uno）");
      p("    PWM 雙馬達驅動模組（只用 M1）：D" + cfg.pinDir + " → DIR1、D" + cfg.pinPwm + " → PWM1");
      p("    MG90S 伺服機（轉向）：D" + cfg.pinServo + " → 訊號線（橘）；紅接 5V、棕接 GND，要共地");
      p("");
      p("  不用 Servo.h：Servo 函式庫會占用 Timer1，D9、D10 的 analogWrite 就不能用，");
      p("  所以程式自己每 20 ms 送一次伺服脈波。");
    }
    p("  第一次跑先把車架高試：方向相反改 FORWARD_DIR；左右相反把 STEER_LEFT／STEER_RIGHT 對調。");
    p("*/");
    p("");
    if (esp) {
      p("#include <ESP8266WiFi.h>");
      p("#include <Servo.h>");
      p("");
      p("// ---------- 腳位 ----------");
      p("const uint8_t PIN_DIR1  = " + pad(cfg.espDir + ";", 4) + "  // GPIO" + ESP_GPIO[cfg.espDir]);
      p("const uint8_t PIN_PWM1  = " + pad(cfg.espPwm + ";", 4) + "  // GPIO" + ESP_GPIO[cfg.espPwm]);
      p("const uint8_t PIN_SERVO = " + pad(cfg.espServo + ";", 4) + "  // GPIO" + ESP_GPIO[cfg.espServo]);
      if (useLed) p("const uint8_t PIN_LED   = D4;   // GPIO2，板上 LED，LOW 亮");
    } else if (e32) {
      p("#if !defined(ESP_ARDUINO_VERSION_MAJOR) || ESP_ARDUINO_VERSION_MAJOR < 3");
      p("#error \"請到開發板管理員把 esp32 套件更新到 3.x 以上版本\"");
      p("#endif");
      p("");
      p("// ---------- 腳位 ----------");
      p("const uint8_t PIN_DIR1  = " + pad(Number(cfg.e32Dir) + ";", 4) + "  // " + e32Label(cfg.e32Dir));
      p("const uint8_t PIN_AIN2  = " + pad(Number(cfg.e32Ain2) + ";", 4) + "  // " + e32Label(cfg.e32Ain2) + "，TB6612 AIN2（舊驅動模組不用接）");
      p("const uint8_t PIN_PWM1  = " + pad(Number(cfg.e32Pwm) + ";", 4) + "  // " + e32Label(cfg.e32Pwm));
      p("const uint8_t PIN_SERVO = " + pad(Number(cfg.e32Servo) + ";", 4) + "  // " + e32Label(cfg.e32Servo));
      p("");
      p("// ---------- LEDC 硬體 PWM ----------");
      p("const uint8_t  CH_MOTOR   = 0;     // 馬達用 LEDC 通道");
      p("const uint32_t MOTOR_FREQ = 1000;  // 馬達 PWM 1 kHz");
      p("const uint8_t  MOTOR_BITS = 8;     // 8 位元：0～255");
      p("const uint8_t  CH_SERVO   = 2;     // 伺服用 LEDC 通道（頻率不同，另用一個計時器）");
      p("const uint32_t SERVO_FREQ = 50;    // 伺服 50 Hz（週期 20 ms）");
      p("const uint8_t  SERVO_BITS = 16;    // 16 位元：0～65535");
    } else {
      p("// ---------- 腳位 ----------");
      p("const uint8_t PIN_DIR1  = " + cfg.pinDir + ";");
      p("const uint8_t PIN_PWM1  = " + cfg.pinPwm + ";");
      p("const uint8_t PIN_SERVO = " + cfg.pinServo + ";");
    }
    p("");
    p("// ---------- 可調參數 ----------");
    p("const uint8_t FORWARD_DIR = " + (cfg.forwardDir === "LOW" ? "LOW" : "HIGH") + ";  // 前進時 DIR1 的電位");
    p("const uint8_t SPEED       = " + clamp(Math.round(num(cfg.speed, 160)), 0, 255) + ";   // 預設速度 0～255");
    p("");
    p("const uint8_t STEER_CENTER = " + cfg.center + ";   // 伺服角度：直走");
    p("const uint8_t STEER_LEFT   = " + cfg.left + ";   // 伺服角度：左轉");
    p("const uint8_t STEER_RIGHT  = " + cfg.right + ";   // 伺服角度：右轉");
    p("");
    p("const uint16_t SERVO_MIN_US = " + cfg.servoMinUs + ";   // 伺服 0° 的脈寬（µs）");
    p("const uint16_t SERVO_MAX_US = " + cfg.servoMaxUs + ";  // 伺服 180° 的脈寬（µs）");
    p("");
    p("const unsigned long STEER_SETTLE_MS = " + Math.round(num(cfg.settleMs, 300)) + ";   // 每段起步前先讓伺服轉到位");
    p("const unsigned long START_DELAY_MS  = " + Math.round(num(cfg.startDelayMs, 2000)) + ";  // 開機後等多久才出發");
    p("const bool          RETURN_HOME     = " + (ret ? "true" : "false") + ";  // 走完後是否原路返回");
    p("const unsigned long PAUSE_AT_END_MS = " + Math.round(num(cfg.pauseAtEndMs, 0)) + ";  // 返回前在終點停多久");
    p("const uint8_t       ROUNDS          = " + rounds + ";     // 重複次數");
    p("const unsigned long PAUSE_ROUND_MS  = " + Math.round(num(cfg.pauseRoundMs, 0)) + ";  // 每輪之間停多久");
    p("");
    p("// ---------- 動作步驟 ----------");
    p("const int8_t DIR_STOP = 0;   // 停車");
    p("const int8_t DIR_FWD  = 1;   // 前進");
    p("const int8_t DIR_BACK = -1;  // 倒車");
    p("");
    p("struct Step {");
    p("  int8_t dir;          // DIR_FWD／DIR_BACK／DIR_STOP");
    p("  uint8_t angle;       // 伺服角度");
    p("  unsigned long ms;    // 時間（毫秒）");
    p("  uint8_t speed;       // 速度 0～255");
    p("};");
    p("");
    p("const Step PATH[] = {");
    steps.forEach(function (s, i) {
      var ang = stepAngle(cfg, s);
      var angTxt = s.steer === "custom" ? String(ang) : (s.steer === "left" ? "STEER_LEFT" : s.steer === "right" ? "STEER_RIGHT" : "STEER_CENTER");
      var spd = stepSpeed(cfg, s);
      var spdTxt = s.act === "stop" ? "0" : (spd === cfg.speed ? "SPEED" : String(spd));
      var dirTxt = s.act === "fwd" ? "DIR_FWD" : s.act === "back" ? "DIR_BACK" : "DIR_STOP";
      p("  { " + pad(dirTxt + ",", 10) + pad(angTxt + ",", 14) + pad(stepMs(s) + ",", 7) + pad(spdTxt, 5) + " },  // " +
        (i + 1) + ". " + describe(cfg, s) + (s.note ? "（" + cmt(s.note) + "）" : ""));
    });
    p("};");
    p("const uint8_t PATH_LEN = sizeof(PATH) / sizeof(PATH[0]);");
    p("");
    if (esp) {
    p("// ---------- 伺服 ----------");
    p("Servo steer;");
    p("uint8_t currentAngle = STEER_CENTER;");
    p("");
    p("// 轉到指定角度並等 ms 毫秒（脈波由 Servo 函式庫持續送出）");
    p("void holdSteer(uint8_t angle, unsigned long ms) {");
    p("  currentAngle = angle;");
    p("  steer.write(angle);");
    p("  delay(ms);  // ESP8266 的 delay() 會讓出 CPU 給系統，不會觸發看門狗");
    p("}");
    } else if (e32) {
    p("// ---------- 伺服 ----------");
    p("uint8_t currentAngle = STEER_CENTER;");
    p("");
    p("// 角度 → 脈寬（µs）→ 50 Hz、16 位元的責任週期");
    p("void servoWrite(uint8_t angle) {");
    p("  uint32_t us = map(angle, 0, 180, SERVO_MIN_US, SERVO_MAX_US);");
    p("  ledcWrite(PIN_SERVO, us * ((1UL << SERVO_BITS) - 1) / 20000UL);");
    p("}");
    p("");
    p("// 轉到指定角度並等 ms 毫秒（脈波由 LEDC 硬體持續送出）");
    p("void holdSteer(uint8_t angle, unsigned long ms) {");
    p("  currentAngle = angle;");
    p("  servoWrite(angle);");
    p("  delay(ms);");
    p("}");
    } else {
    p("// ---------- 伺服：自己產生 50 Hz 脈波 ----------");
    p("uint8_t currentAngle = STEER_CENTER;");
    p("");
    p("// 送一個脈波並補滿 20 ms 週期");
    p("void servoPulse(uint8_t angle) {");
    p("  uint16_t us = map(angle, 0, 180, SERVO_MIN_US, SERVO_MAX_US);");
    p("  unsigned long t0 = micros();");
    p("  digitalWrite(PIN_SERVO, HIGH);");
    p("  delayMicroseconds(us);");
    p("  digitalWrite(PIN_SERVO, LOW);");
    p("  while (micros() - t0 < 20000UL) { }");
    p("}");
    p("");
    p("// 持續 ms 毫秒：一直送伺服脈波（伺服才會保持角度）");
    p("void holdSteer(uint8_t angle, unsigned long ms) {");
    p("  currentAngle = angle;");
    p("  unsigned long t0 = millis();");
    p("  do {");
    p("    servoPulse(angle);");
    p("  } while (millis() - t0 < ms);");
    p("}");
    }
    p("");
    p("// ---------- 馬達 ----------");
    p("void motorRun(bool forward, uint8_t speed) {");
    if (e32) {
      p("  uint8_t in1 = forward ? FORWARD_DIR : !FORWARD_DIR;");
      p("  digitalWrite(PIN_DIR1, in1);");
      p("  digitalWrite(PIN_AIN2, !in1);  // TB6612：AIN2 永遠和 AIN1 相反");
    } else p("  digitalWrite(PIN_DIR1, forward ? FORWARD_DIR : !FORWARD_DIR);");
    p("  " + (e32 ? "ledcWrite" : "analogWrite") + "(PIN_PWM1, speed);");
    p("}");
    p("");
    p("void motorStop() {");
    p("  " + (e32 ? "ledcWrite" : "analogWrite") + "(PIN_PWM1, 0);");
    if (e32) {
      p("  digitalWrite(PIN_DIR1, LOW);  // TB6612：AIN1＝AIN2＝LOW 才是斷電滑行");
      p("  digitalWrite(PIN_AIN2, LOW);");
    }
    p("}");
    p("");
    p("void stopFor(unsigned long ms) {");
    p("  motorStop();");
    p("  holdSteer(currentAngle, ms);");
    p("}");
    p("");
    p("// 執行一步；reverse = true 表示原路返回（前進與倒車互換）");
    p("void doStep(const Step &s, bool reverse) {");
    p("  motorStop();");
    p("  if (s.dir == DIR_STOP) {           // 停車：只保持方向盤角度");
    p("    holdSteer(s.angle, s.ms);");
    p("    return;");
    p("  }");
    p("  holdSteer(s.angle, STEER_SETTLE_MS);  // 先轉向，停著轉路徑較準");
    p("  bool forward = (s.dir == DIR_FWD) != reverse;");
    p("  motorRun(forward, s.speed);");
    p("  holdSteer(s.angle, s.ms);");
    p("  motorStop();");
    p("}");
    p("");
    p("void runPath() {");
    p("  for (uint8_t i = 0; i < PATH_LEN; i++) {");
    p("    doStep(PATH[i], false);");
    p("  }");
    p("}");
    p("");
    p("void runPathBack() {");
    p("  for (int i = PATH_LEN - 1; i >= 0; i--) {  // 倒序執行");
    p("    doStep(PATH[i], true);");
    p("  }");
    p("}");
    p("");
    p("void setup() {");
    if (esp) {
      p("  pinMode(PIN_PWM1, OUTPUT);    // 最先把 PWM1 設成 LOW，馬達確定停住");
      p("  digitalWrite(PIN_PWM1, LOW);");
      p("  pinMode(PIN_DIR1, OUTPUT);");
      if (useLed) { p("  pinMode(PIN_LED, OUTPUT);"); p("  digitalWrite(PIN_LED, HIGH);  // LED 熄"); }
      p("");
      p("  WiFi.mode(WIFI_OFF);          // 用不到 Wi-Fi，關掉");
      p("  analogWriteRange(255);        // 速度範圍 0～255，和 Uno 版相同");
      p("  analogWriteFreq(1000);        // PWM 頻率 1 kHz");
      p("  motorStop();");
      p("  steer.attach(PIN_SERVO, SERVO_MIN_US, SERVO_MAX_US);");
    } else if (e32) {
      p("  pinMode(PIN_PWM1, OUTPUT);    // 最先把 PWM1 設成 LOW，馬達確定停住");
      p("  digitalWrite(PIN_PWM1, LOW);");
      p("  pinMode(PIN_DIR1, OUTPUT);");
      p("  pinMode(PIN_AIN2, OUTPUT);");
      p("  digitalWrite(PIN_AIN2, LOW);");
      p("");
      p("  ledcAttachChannel(PIN_PWM1, MOTOR_FREQ, MOTOR_BITS, CH_MOTOR);");
      p("  ledcAttachChannel(PIN_SERVO, SERVO_FREQ, SERVO_BITS, CH_SERVO);");
      p("  motorStop();");
    } else {
      p("  pinMode(PIN_DIR1, OUTPUT);");
      p("  pinMode(PIN_PWM1, OUTPUT);");
      p("  pinMode(PIN_SERVO, OUTPUT);");
      p("  motorStop();");
    }
    p("");
    p("  holdSteer(STEER_CENTER, START_DELAY_MS);  // 開機：回正並等待，方便放好車子");
    if (useLed) p("  digitalWrite(PIN_LED, LOW);   // LED 亮：開始跑");
    p("");
    p("  for (uint8_t r = 0; r < ROUNDS; r++) {");
    p("    runPath();");
    p("    if (RETURN_HOME) {");
    p("      stopFor(PAUSE_AT_END_MS);");
    p("      runPathBack();");
    p("    }");
    p("    if (r < ROUNDS - 1) {");
    p("      holdSteer(STEER_CENTER, PAUSE_ROUND_MS);");
    p("    }");
    p("  }");
    p("  motorStop();");
    if (esp) {
      p("  steer.write(STEER_CENTER);    // 方向盤回正");
      if (useLed) p("  digitalWrite(PIN_LED, HIGH);  // LED 熄：跑完");
    } else if (e32) {
      p("  servoWrite(STEER_CENTER);     // 方向盤回正");
    }
    p("}");
    p("");
    p("void loop() {");
    if (esp || e32) {
      p("  // 全部跑完：停車，方向盤保持回正（" + (e32 ? "LEDC 硬體" : "Servo 函式庫") + "會持續送脈波）");
      p("  delay(100);");
    } else {
      p("  // 全部跑完：停車，方向盤保持回正");
      p("  servoPulse(STEER_CENTER);");
    }
    p("}");
    return L.join("\n") + "\n";
  }

  function validate(cfg, steps) {
    var w = [];
    if (cfg.board === "esp8266") {
      var ep = [cfg.espDir, cfg.espPwm, cfg.espServo];
      if (ep.some(function (n) { return !(n in ESP_GPIO); })) w.push("D1 mini 腳位請選 D0～D8。");
      if (new Set(ep).size < 3) w.push("DIR1、PWM1、伺服三個腳位不能重複。");
      if (ep.indexOf("D0") >= 0) w.push("D0（GPIO16）不能 PWM、也不能接伺服，請改用 D1、D2、D5、D6、D7。");
      ep.forEach(function (n) { if (ESP_BOOT[n]) w.push(n + "（" + ESP_BOOT[n] + "）是開機模式腳，接外部電路可能開不了機，請改用 D1、D2、D5、D6、D7。"); });
    } else if (cfg.board === "esp32") {
      var e3 = [cfg.e32Dir, cfg.e32Pwm, cfg.e32Servo, cfg.e32Ain2].map(Number);
      if (e3.some(function (n) { return E32_PINS.indexOf(n) < 0; })) w.push("ESP32 腳位請從清單選。");
      if (new Set(e3).size < 4) w.push("DIR1、PWM1、伺服、AIN2 四個腳位不能重複。");
      e3.forEach(function (n) {
        if (E32_BOOT[n]) w.push("GPIO" + n + " 是開機設定腳，接轉換板（有上拉）可能開不了機，請改用 D25、D26、D27 等。");
        if (E32_INPUT[n]) w.push("GPIO" + n + " 只能輸入，不能控制馬達或伺服。");
      });
    } else {
      var pwmPins = [3, 5, 6, 9, 10, 11];
      if (pwmPins.indexOf(Number(cfg.pinPwm)) < 0) w.push("PWM1 腳位 D" + cfg.pinPwm + " 不能輸出 PWM（Uno 可用 3、5、6、9、10、11）。");
      var pins = [cfg.pinDir, cfg.pinPwm, cfg.pinServo].map(Number);
      if (new Set(pins).size < 3) w.push("DIR1、PWM1、伺服三個腳位不能重複。");
      if (pins.some(function (n) { return n < 2 || n > 19; })) w.push("腳位請用 D2～D19（D0、D1 是序列埠）。");
    }
    ["center", "left", "right"].forEach(function (k) { if (cfg[k] < 0 || cfg[k] > 180) w.push("伺服角度要在 0～180。"); });
    if (!steps.length) w.push("至少要有一個步驟。");
    steps.forEach(function (s, i) { if (!(num(s.sec, 0) > 0)) w.push("第 " + (i + 1) + " 步的時間要大於 0。"); });
    if (steps.length > 60) w.push("步驟太多（上限 60）。");
    return w.filter(function (v, i, a) { return a.indexOf(v) === i; });
  }

  var api = { DEFAULT_CFG: DEFAULT_CFG, PRESETS: PRESETS, ESP_GPIO: ESP_GPIO, E32_PINS: E32_PINS, e32Label: e32Label, simulate: simulate, genCode: genCode, validate: validate,
              describe: describe, stepAngle: stepAngle, stepSpeed: stepSpeed, stepMs: stepMs, sanitizeName: sanitizeName };
  if (typeof module !== "undefined" && module.exports) module.exports = api;
  else root.CarBuilder = api;
})(this);
