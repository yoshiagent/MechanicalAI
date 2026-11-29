/*
  模型車：直線 3 秒 → 走 S 形 → 直線 3 秒 → 停 2 秒 → 原路倒車返回 → 停止
  ---------------------------------------------------------------
  硬體（ATmega328，16 MHz，燒錄時板子選 Arduino Uno）
    PWM 雙馬達驅動模組（只用 M1，L9110）
      D9  → DIR1  方向：HIGH／LOW 決定正轉或反轉
      D10 → PWM1  速度：analogWrite 0～255，數值越大越快
    MG90S 伺服馬達（轉向）
      D6  → 訊號線（橘）；紅接 5V、棕接 GND，GND 要和 Arduino 共地

  為什麼不用 Servo.h？
    Servo 函式庫在 ATmega328 會占用 Timer1，D9、D10 的 analogWrite 就不能用了，
    而 PWM1 正好接在 D10。所以本程式自己產生伺服脈波（每 20 ms 送一次），
    D10 仍可正常 analogWrite。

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

// ---------- 腳位 ----------
const uint8_t PIN_DIR1  = 9;
const uint8_t PIN_PWM1  = 10;
const uint8_t PIN_SERVO = 6;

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

// ---------- 伺服：自己產生 50 Hz 脈波 ----------
uint8_t currentAngle = STEER_CENTER;

// 送一個脈波並補滿 20 ms 週期
void servoPulse(uint8_t angle) {
  uint16_t us = map(angle, 0, 180, SERVO_MIN_US, SERVO_MAX_US);
  unsigned long t0 = micros();
  digitalWrite(PIN_SERVO, HIGH);
  delayMicroseconds(us);
  digitalWrite(PIN_SERVO, LOW);
  while (micros() - t0 < 20000UL) { }  // 等到滿 20 ms
}

// 持續 ms 毫秒：一直送伺服脈波（伺服才會保持角度）
void holdSteer(uint8_t angle, unsigned long ms) {
  currentAngle = angle;
  unsigned long t0 = millis();
  do {
    servoPulse(angle);
  } while (millis() - t0 < ms);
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
  holdSteer(currentAngle, ms);
}

// 執行一步：先停車轉好方向，再行駛
void doStep(const Step &s, bool forward) {
  motorStop();
  holdSteer(s.angle, STEER_SETTLE_MS);  // 先轉向（停著轉，路徑較準）
  motorRun(forward, SPEED);
  holdSteer(s.angle, s.ms);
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
  pinMode(PIN_DIR1, OUTPUT);
  pinMode(PIN_PWM1, OUTPUT);
  pinMode(PIN_SERVO, OUTPUT);
  motorStop();

  holdSteer(STEER_CENTER, 2000);  // 開機：回正並等 2 秒，方便放好車子

  for (uint8_t r = 0; r < ROUNDS; r++) {
    runPathForward();              // 直線 → S 形 → 直線
    stopFor(PAUSE_AT_END_MS);      // 停 2 秒
    runPathBackward();             // 原路倒車返回，回到起點停車
    if (r < ROUNDS - 1) {
      holdSteer(STEER_CENTER, PAUSE_ROUND_MS);  // 回正，稍停再跑下一輪
    }
  }
  motorStop();
}

void loop() {
  // 全部跑完：停車，方向盤保持回正
  servoPulse(STEER_CENTER);
}
