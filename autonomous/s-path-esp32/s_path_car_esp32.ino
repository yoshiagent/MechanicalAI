/*
  模型車（ESP32 版）：直線 3 秒 → 走 S 形 → 直線 3 秒 → 停 2 秒 → 原路倒車返回 → 停止
  ---------------------------------------------------------------
  硬體（ESP32 DevKit，ESP32-WROOM-32，30 pin；燒錄時板子選 ESP32 Dev Module）
    雙向電位轉換板（4 路，LV＝3.3 V 側、HV＝5 V 側）
      ESP32 3V3 → 轉換板 3V3；5V → 轉換板 5V；GND 相連
    PWM 雙馬達驅動模組（只用 M1，L9110），J3 邏輯電源接 5V
      D25（GPIO25）→ LV1 → HV1 → PWM1  速度：0～255，數值越大越快
      D26（GPIO26）→ LV2 → HV2 → DIR1  方向：HIGH／LOW 決定正轉或反轉
      D33（GPIO33）→ 轉換板第 3 路 → TB6612 AIN2（換 TB6612 才要接；這時 D25→PWMA、D26→AIN1）
      D25 另接 2.2 kΩ 到 GND（下拉）：開機／燒錄時讓 PWM1 保持 LOW，馬達不會自己轉
    MG90S 伺服馬達（轉向）
      D27（GPIO27）→ LV3 → HV3 → 訊號線（橘）；紅接 5V、棕接 GND
    ESP32 由 VIN 腳接 5V 供電，全部共地。
    OLED 顯示器（選用；0.96 吋 128×64，SSD1306，I2C）：沒接也能照常運作
      需要程式庫「U8g2」（oliver，程式庫管理員搜尋 U8g2；沒接 OLED 也要裝）
      VCC → 3V3、GND → GND、SCL → D4（GPIO4）、SDA → RX2（GPIO16）
      OLED 用 3.3 V 就能工作，直接接 ESP32，不經電位轉換板。

  和 Uno 版的差別
    1. ESP32 的 GPIO 是 3.3 V，驅動模組的 74AC08 接 5V 時 3.3 V 不保證算 HIGH，
       所以經電位轉換板把訊號升到 5 V。
    2. ESP32 沒有內建 Servo.h。本程式用 ESP32 的 LEDC 硬體 PWM：
       馬達 1 kHz、8 位元（0～255，和 Uno 版的 SPEED 通用）；
       伺服 50 Hz、16 位元（脈寬 500～2400 µs 換算成責任週期），不必另裝函式庫。
       兩路用不同的 LEDC 通道（0、2），頻率不同，各用一個計時器，互不影響。
    3. 需要 ESP32 開發板套件 3.x 以上版本（Arduino IDE 開發板管理員搜尋 esp32）。

  原路返回的道理
    前進時方向盤打左走一段弧線，倒車時方向盤同樣打左、倒退同樣時間，
    就會沿同一段弧線退回來。所以返回＝路徑步驟「倒序」執行、角度不變、馬達反轉。

  第一次使用請先調整下方「可調參數」：
    1. FORWARD_DIR：車子往後跑就把 HIGH 改成 LOW
    2. STEER_LEFT／STEER_RIGHT：轉向相反就把兩個數值對調
    3. STEER_CENTER：直走會偏就微調（例如 88、92）
    4. PATH[] 的時間：決定直線長度與 S 形的大小
    5. ROUNDS：想來回多次就改大（例如 2）
*/

#include <Wire.h>
#include <U8g2lib.h>   // 程式庫「U8g2」：OLED 顯示

#if !defined(ESP_ARDUINO_VERSION_MAJOR) || ESP_ARDUINO_VERSION_MAJOR < 3
#error "請到開發板管理員把 esp32 套件更新到 3.x 以上版本"
#endif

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
const uint8_t SPEED       = 160;   // 行進速度 0～255（太小馬達可能轉不動）

const uint8_t STEER_CENTER = 90;   // 伺服角度：直走
const uint8_t STEER_LEFT   = 60;   // 伺服角度：左轉
const uint8_t STEER_RIGHT  = 120;  // 伺服角度：右轉

const uint16_t SERVO_MIN_US = 500;   // MG90S 0° 的脈寬（µs）
const uint16_t SERVO_MAX_US = 2400;  // MG90S 180° 的脈寬（µs）

const unsigned long STEER_SETTLE_MS = 300;   // 每段開始前先讓伺服轉到位
const unsigned long PAUSE_AT_END_MS = 2000;  // 走到終點後停 2 秒
const unsigned long PAUSE_ROUND_MS  = 1000;  // 回到起點後，下一輪前停 1 秒（ROUNDS > 1 才用到）
const uint8_t       ROUNDS          = 1;     // 來回次數

// 路徑：每一步＝{ 轉向角度, 行駛時間 ms }
struct Step {
  uint8_t angle;
  unsigned long ms;
};

const Step PATH[] = {
  { STEER_CENTER, 3000 },  // 先直線行駛 3 秒
  { STEER_LEFT,   3000 },  // 左彎（S 的上半）
  { STEER_CENTER, 1000 },  // S 中間的直線
  { STEER_RIGHT,  3000 },  // 右彎（S 的下半）
  { STEER_CENTER, 3000 },  // 再直線行駛 3 秒
};
const uint8_t PATH_LEN = sizeof(PATH) / sizeof(PATH[0]);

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

uint8_t curStep  = 0;  // 目前第幾步（OLED 顯示用）
uint8_t curRound = 1;  // 目前第幾輪

// 顯示目前步驟：status＝最下面一行；dir：1 前進、-1 倒車、0 停止
void oledStep(const char *status, int8_t dir, uint8_t angle) {
  char tag[16];
  snprintf(tag, sizeof(tag), "ROUND %u/%u", curRound, ROUNDS);
  oledDrive("S-PATH", tag, "STEP", curStep, PATH_LEN, dir, dir ? SPEED : 0, angle, status);
}

// ---------- 伺服 ----------
// 角度 → 脈寬（µs）→ 50 Hz、16 位元的責任週期
void servoWrite(uint8_t angle) {
  uint32_t us = map(angle, 0, 180, SERVO_MIN_US, SERVO_MAX_US);
  uint32_t duty = us * ((1UL << SERVO_BITS) - 1) / 20000UL;
  ledcWrite(PIN_SERVO, duty);
}

// 轉到指定角度並等 ms 毫秒（脈波由 LEDC 硬體持續送出）
void holdSteer(uint8_t angle, unsigned long ms) {
  servoWrite(angle);
  delay(ms);
}

// ---------- 馬達 ----------
void motorRun(bool forward, uint8_t speed) {
  uint8_t in1 = forward ? FORWARD_DIR : !FORWARD_DIR;
  digitalWrite(PIN_DIR1, in1);
  digitalWrite(PIN_AIN2, !in1);  // TB6612：AIN2 永遠和 AIN1 相反
  ledcWrite(PIN_PWM1, speed);
}

void motorStop() {
  ledcWrite(PIN_PWM1, 0);  // PWM=0 → L9110 兩輸入都為 0，馬達滑行停止
  digitalWrite(PIN_DIR1, LOW);  // TB6612：AIN1＝AIN2＝LOW 才是斷電滑行（一高一低會變短路煞車）
  digitalWrite(PIN_AIN2, LOW);
}

// 停車並保持方向盤角度 ms 毫秒
void stopFor(unsigned long ms) {
  motorStop();
  delay(ms);
}

// 執行一步：先停車轉好方向，再行駛
void doStep(const Step &s, bool forward) {
  motorStop();
  oledStep("STEER", 0, s.angle);
  holdSteer(s.angle, STEER_SETTLE_MS);  // 先轉向（停著轉，路徑較準）
  oledStep(forward ? "GO" : "RETURN (reverse)", forward ? 1 : -1, s.angle);
  motorRun(forward, SPEED);
  delay(s.ms);
  motorStop();
}

void runPathForward() {
  for (uint8_t i = 0; i < PATH_LEN; i++) {
    curStep = i + 1;
    doStep(PATH[i], true);
  }
}

void runPathBackward() {
  for (int8_t i = PATH_LEN - 1; i >= 0; i--) {  // 倒序執行
    curStep = i + 1;
    doStep(PATH[i], false);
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
  motorStop();

  Serial.begin(115200);
  oledBegin();                    // 有接 OLED 就啟用
  oledStep("START in 2 s", 0, STEER_CENTER);
  holdSteer(STEER_CENTER, 2000);  // 開機：回正並等 2 秒，方便放好車子

  for (uint8_t r = 0; r < ROUNDS; r++) {
    curRound = r + 1;
    runPathForward();              // 直線 → S 形 → 直線
    oledStep("PAUSE", 0, PATH[PATH_LEN - 1].angle);
    stopFor(PAUSE_AT_END_MS);      // 停 2 秒
    runPathBackward();             // 原路倒車返回，回到起點停車
    if (r < ROUNDS - 1) {
      oledStep("NEXT ROUND", 0, STEER_CENTER);
      holdSteer(STEER_CENTER, PAUSE_ROUND_MS);  // 回正，稍停再跑下一輪
    }
  }
  motorStop();
  servoWrite(STEER_CENTER);       // 方向盤回正
  oledStep("DONE", 0, STEER_CENTER);
}

void loop() {
  // 全部跑完：停車，方向盤保持回正（LEDC 硬體會持續送伺服脈波）
  delay(100);
}
