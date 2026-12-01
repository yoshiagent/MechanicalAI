/*
  模型車（ESP8266 版）：直線 3 秒 → 走 S 形 → 直線 3 秒 → 停 2 秒 → 原路倒車返回 → 停止
  ---------------------------------------------------------------
  硬體（WEMOS D1 mini，ESP-12F，燒錄時板子選 LOLIN(WEMOS) D1 R2 & mini）
    雙向電位轉換板（4 路，LV＝3.3 V 側、HV＝5 V 側）
      D1 mini 3V3 → 轉換板 3V3；D1 mini 5V → 轉換板 5V；GND 相連
    PWM 雙馬達驅動模組（只用 M1，L9110），J3 邏輯電源接 5V
      D5（GPIO14）→ LV1 → HV1 → PWM1  速度：analogWrite 0～255，數值越大越快
      D6（GPIO12）→ LV2 → HV2 → DIR1  方向：HIGH／LOW 決定正轉或反轉
      D5 另接 2.2 kΩ 到 GND（下拉）：開機／燒錄時讓 PWM1 保持 LOW，馬達不會自己轉
    MG90S 伺服馬達（轉向）
      D7（GPIO13）→ LV3 → HV3 → 訊號線（橘）；紅接 5V、棕接 GND
    全部共地。板上 LED（D4／GPIO2，低電位亮）：跑路徑時亮，跑完熄滅

  和 Uno 版的差別
    1. ESP8266 的 GPIO 是 3.3 V，驅動模組的 74AC08 接 5V 時 3.3 V 不保證算 HIGH，
       所以經電位轉換板把訊號升到 5 V。
    2. ESP8266 的 Servo.h 不占用 analogWrite 要用的計時器，可以直接用，
       伺服脈波由背景持續送出，不必自己每 20 ms 送一次。
    3. analogWrite 範圍：舊版核心（2.x）預設 0～1023、3.x 起預設 0～255，
       本程式明寫 analogWriteRange(255)，兩種核心都一樣，SPEED 的數值和 Uno 版通用。
    4. 本範例用不到 Wi-Fi，開機就把 Wi-Fi 關掉，省電也少干擾。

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

#include <ESP8266WiFi.h>
#include <Servo.h>

// ---------- 腳位 ----------
const uint8_t PIN_PWM1  = D5;  // GPIO14，經轉換板 LV1→HV1；另接 2.2 kΩ 下拉
const uint8_t PIN_DIR1  = D6;  // GPIO12，經轉換板 LV2→HV2
const uint8_t PIN_SERVO = D7;  // GPIO13，經轉換板 LV3→HV3
const uint8_t PIN_LED   = D4;  // GPIO2，板上藍色 LED，LOW 亮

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

// ---------- 伺服 ----------
Servo steer;

// 轉到指定角度並等 ms 毫秒（脈波由 Servo 函式庫持續送出）
void holdSteer(uint8_t angle, unsigned long ms) {
  steer.write(angle);
  delay(ms);  // ESP8266 的 delay() 會讓出 CPU 給系統，不會觸發看門狗
}

// ---------- 馬達 ----------
void motorRun(bool forward, uint8_t speed) {
  digitalWrite(PIN_DIR1, forward ? FORWARD_DIR : !FORWARD_DIR);
  analogWrite(PIN_PWM1, speed);
}

void motorStop() {
  analogWrite(PIN_PWM1, 0);  // PWM=0 → L9110 兩輸入都為 0，馬達滑行停止
}

// 停車並保持方向盤角度 ms 毫秒
void stopFor(unsigned long ms) {
  motorStop();
  delay(ms);
}

// 執行一步：先停車轉好方向，再行駛
void doStep(const Step &s, bool forward) {
  motorStop();
  holdSteer(s.angle, STEER_SETTLE_MS);  // 先轉向（停著轉，路徑較準）
  motorRun(forward, SPEED);
  delay(s.ms);
  motorStop();
}

void runPathForward() {
  for (uint8_t i = 0; i < PATH_LEN; i++) {
    doStep(PATH[i], true);
  }
}

void runPathBackward() {
  for (int8_t i = PATH_LEN - 1; i >= 0; i--) {  // 倒序執行
    doStep(PATH[i], false);
  }
}

void setup() {
  pinMode(PIN_PWM1, OUTPUT);    // 最先把 PWM1 設成 LOW，馬達確定停住
  digitalWrite(PIN_PWM1, LOW);
  pinMode(PIN_DIR1, OUTPUT);
  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, HIGH);  // LED 熄

  WiFi.mode(WIFI_OFF);          // 用不到 Wi-Fi，關掉
  analogWriteRange(255);        // analogWrite 改成 0～255，和 Uno 版相同
  analogWriteFreq(1000);        // PWM 頻率 1 kHz
  motorStop();

  steer.attach(PIN_SERVO, SERVO_MIN_US, SERVO_MAX_US);
  holdSteer(STEER_CENTER, 2000);  // 開機：回正並等 2 秒，方便放好車子

  digitalWrite(PIN_LED, LOW);   // LED 亮：開始跑
  for (uint8_t r = 0; r < ROUNDS; r++) {
    runPathForward();              // 直線 → S 形 → 直線
    stopFor(PAUSE_AT_END_MS);      // 停 2 秒
    runPathBackward();             // 原路倒車返回，回到起點停車
    if (r < ROUNDS - 1) {
      holdSteer(STEER_CENTER, PAUSE_ROUND_MS);  // 回正，稍停再跑下一輪
    }
  }
  motorStop();
  steer.write(STEER_CENTER);    // 方向盤回正
  digitalWrite(PIN_LED, HIGH);  // LED 熄：跑完
}

void loop() {
  // 全部跑完：停車，方向盤保持回正（Servo 函式庫會持續送脈波）
  delay(100);
}
