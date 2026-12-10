/*
  模型車（ESP32 版）：PS3 藍牙手把遙控
  ---------------------------------------------------------------
  操作
    左搖桿上下：油門（往上推前進、往下拉倒車，推越多越快）
    右搖桿左右：轉向（推越多彎越大）
    R1／L1    ：換速度檔（1～3 檔，手把的 LED 1～3 顯示目前檔位）
    ✕         ：緊急停車；左搖桿放回中間後才會再動

  安全設計
    1. 手把斷線，或超過 SIGNAL_TIMEOUT_MS 沒收到手把資料 → 馬達停、方向盤回正。
    2. 剛連線或按 ✕ 之後先「鎖住」，左搖桿回到中間才解鎖，避免一連上就暴衝。
    3. 前進、倒車切換時先停 REVERSE_PAUSE_MS，保護馬達與齒輪。

  硬體（和「S 形來回範例程式（ESP32 版）」完全相同，不必改線）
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
      OLED 用 3.3 V 就能工作，直接接 ESP32，不經電位轉換板。

  需要
    1. ESP32 開發板套件 3.x 以上版本（開發板管理員搜尋 esp32）。
    2. 程式庫「PS3 Controller Host」（Jeffrey van Pernis，程式庫管理員搜尋 PS3）。
    3. 手把裡記錄的主機位址要和下方 PS3_MAC 相同：
       用 USB 線把手把接電腦，以 SixaxisPairTool 讀出或改寫這個位址。
    4. 程式庫「U8g2」（oliver，程式庫管理員搜尋 U8g2）：OLED 顯示用，沒接 OLED 也要裝。

  第一次使用請先調整下方「可調參數」：
    1. PS3_MAC：改成你的手把記錄的位址
    2. FORWARD_DIR：左搖桿往上推車子卻往後跑 → HIGH 改成 LOW
    3. STEER_LEFT／STEER_RIGHT：轉向相反就把兩個數值對調
    4. STEER_CENTER：直走會偏就微調（例如 88、92）
    5. MIN_SPEED：搖桿輕推時馬達轉不動就調大
*/

#include <Ps3Controller.h>
#include <Wire.h>
#include <U8g2lib.h>   // 程式庫「U8g2」：OLED 顯示

#if !defined(ESP_ARDUINO_VERSION_MAJOR) || ESP_ARDUINO_VERSION_MAJOR < 3
#error "請到開發板管理員把 esp32 套件更新到 3.x 以上版本"
#endif

// ---------- 手把 ----------
const char *PS3_MAC = "00:1a:7d:da:71:10";  // 手把裡記錄的主機位址（用 SixaxisPairTool 查）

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
const uint8_t FORWARD_DIR = HIGH;  // 前進時 DIR1 的電位

const uint8_t STEER_CENTER = 90;   // 伺服角度：直走
const uint8_t STEER_LEFT   = 60;   // 伺服角度：右搖桿推到最左
const uint8_t STEER_RIGHT  = 120;  // 伺服角度：右搖桿推到最右

const uint16_t SERVO_MIN_US = 500;   // MG90S 0° 的脈寬（µs）
const uint16_t SERVO_MAX_US = 2400;  // MG90S 180° 的脈寬（µs）

const int     DEADZONE  = 12;              // 搖桿中間的死區（-128～127 中的 ±12 當作沒推）
const uint8_t MIN_SPEED = 70;              // 搖桿剛推出死區時的速度（太小馬達轉不動）
const uint8_t GEAR_MAX[] = { 120, 180, 255 };  // 1～3 檔的最高速度（0～255）
const uint8_t GEAR_COUNT = sizeof(GEAR_MAX) / sizeof(GEAR_MAX[0]);
const uint8_t START_GEAR = 0;              // 開機時的檔位（0＝1 檔）

const unsigned long SIGNAL_TIMEOUT_MS = 500;  // 超過這麼久沒收到手把資料就停車
const unsigned long REVERSE_PAUSE_MS  = 100;  // 前進、倒車切換時先停的時間
const unsigned long LOOP_MS           = 10;   // 每 10 ms 更新一次馬達與伺服

// ---------- 狀態 ----------
volatile unsigned long lastReportMs = 0;  // 最後一次收到手把資料的時間
volatile bool reqGearUp   = false;        // 按了 R1
volatile bool reqGearDown = false;        // 按了 L1
volatile bool reqStop     = false;        // 按了 ✕
volatile bool reqShowGear = false;        // 剛連線，要更新手把 LED

uint8_t gear     = START_GEAR;
bool    locked   = true;   // true＝鎖住：左搖桿回中間才解鎖
bool    failSafe = true;   // true＝目前因斷線／逾時而停車
int8_t  curDir   = 0;      // 目前方向：1 前進、-1 倒車、0 停止
int     curAngle = -1;     // 目前伺服角度（-1＝還沒送過）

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

// 每 OLED_MS 更新一次畫面（loop() 一開始就呼叫，停車時也會更新）
void oledTick() {
  if (!oledOk || millis() - oledLastMs < OLED_MS) return;
  oledLastMs = millis();
  bool pad = Ps3.isConnected();
  const char *status = !pad     ? "Press PS on pad"
                     : failSafe ? "NO SIGNAL: stop"
                     : locked   ? "LOCK: L-stick center"
                     :            "READY  X = STOP";
  oledDrive("PS3 CAR", pad ? "PAD OK" : "NO PAD", "GEAR", gear + 1, GEAR_COUNT,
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

// ---------- 手把回呼（在藍牙工作中執行，只記錄、不動馬達） ----------
void onPs3Report() {
  lastReportMs = millis();
  if (Ps3.event.button_down.r1)    reqGearUp   = true;
  if (Ps3.event.button_down.l1)    reqGearDown = true;
  if (Ps3.event.button_down.cross) reqStop     = true;
}

void onPs3Connect() {
  lastReportMs = millis();
  reqShowGear = true;
  Serial.println("手把已連線");
}

void onPs3Disconnect() {
  Serial.println("手把已斷線");
}

// 手把 LED 1～3 顯示檔位
void showGear() {
  Ps3.setPlayer(gear + 1);
  Serial.printf("速度 %u 檔（最高 %u）\n", gear + 1, GEAR_MAX[gear]);
}

// ---------- 搖桿換算 ----------
// 右搖桿 X（-128～127）→ 伺服角度
int stickToAngle(int x) {
  if (x > DEADZONE)  return map(x, DEADZONE, 127, STEER_CENTER, STEER_RIGHT);
  if (x < -DEADZONE) return map(x, -DEADZONE, -128, STEER_CENTER, STEER_LEFT);
  return STEER_CENTER;
}

// 推桿量（DEADZONE～128）→ 速度（MIN_SPEED～目前檔位最高速）
uint8_t throttleToSpeed(int t) {
  long s = map(t, DEADZONE, 128, MIN_SPEED, GEAR_MAX[gear]);
  return (uint8_t)constrain(s, 0, 255);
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
  Ps3.attach(onPs3Report);
  Ps3.attachOnConnect(onPs3Connect);
  Ps3.attachOnDisconnect(onPs3Disconnect);
  Ps3.begin(PS3_MAC);
  Serial.println("等待手把連線：按手把中間的 PS 鍵");
}

void loop() {
  oledTick();                   // 更新 OLED 畫面

  unsigned long last = lastReportMs;  // 先讀最後收到的時間，再讀現在時間
  unsigned long now  = millis();

  // 1. 斷線或太久沒收到資料 → 停車、回正、鎖住
  if (!Ps3.isConnected() || now - last > SIGNAL_TIMEOUT_MS) {
    if (!failSafe) Serial.println("沒有手把訊號：停車");
    failSafe = true;
    locked = true;
    stopAll();
    delay(LOOP_MS);
    return;
  }
  failSafe = false;

  // 2. 處理按鍵
  if (reqShowGear) { reqShowGear = false; showGear(); }
  if (reqGearUp)   { reqGearUp = false;   if (gear < GEAR_COUNT - 1) gear++; showGear(); }
  if (reqGearDown) { reqGearDown = false; if (gear > 0) gear--;              showGear(); }
  if (reqStop) {
    reqStop = false;
    locked = true;
    stopAll();
    Serial.println("緊急停車：左搖桿放回中間後才會再動");
  }

  // 3. 讀搖桿（往上推是負值，所以油門取負號）
  int throttle = -Ps3.data.analog.stick.ly;  // -127～128，正＝前進
  int steerX   =  Ps3.data.analog.stick.rx;  // -128～127，正＝往右

  // 4. 轉向：隨時都可以轉
  servoWrite(stickToAngle(steerX));

  // 5. 油門：鎖住時要先回中間
  if (locked) {
    if (abs(throttle) <= DEADZONE) {
      locked = false;
      Serial.println("已解鎖，可以開車");
    }
    motorStop();
  } else if (throttle > DEADZONE) {
    motorRun(1, throttleToSpeed(throttle));    // 前進
  } else if (throttle < -DEADZONE) {
    motorRun(-1, throttleToSpeed(-throttle));  // 倒車
  } else {
    motorStop();
  }

  delay(LOOP_MS);
}
