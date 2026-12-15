// =====================================================================
// ESP32 無人機 第 1 階段：MPU6050 姿態估測＋Web Serial 即時姿態
// 版本 0.1（2026-12-15）  網頁：MechanicalAI drone/imu/
//
// 接線（GY-521 模組）：VCC→3V3、GND→GND、SCL→GPIO22、SDA→GPIO21
//                     XDA、XCL、AD0、INT 不接（AD0 不接＝位址 0x68）
// 擺法：模組上的 X 箭頭朝「機頭」、晶片面朝上。
// 角度（航空慣例）：Roll 右邊往下為正、Pitch 機頭抬起為正、Yaw 機頭往右為正。
//
// 架構：esp_timer 每 2 ms 叫醒 imuTask（core 1、高優先權）
//       → 讀 MPU6050（I2C 400 kHz，一次 14 bytes）→ 扣零點 → 互補濾波＋Madgwick 同時算
//       commTask（core 0）負責序列埠指令與資料串流。
//
// 序列埠 115200，一行一個指令（換行 NL）：
//   @get                    → @cfg {json}
//   @set 名稱 值             → filt 0互補/1Madgwick（之後飛控用哪一個）
//                              tau 0.05~5（互補濾波時間常數，秒）
//                              beta 0.005~1（Madgwick 收斂增益）
//                              dlpf 0~6（MPU6050 內建低通：0=260 1=184 2=94 3=44 4=21 5=10 6=5 Hz）
//                              rate 0~50（資料串流 Hz）
//   @calg                   → 陀螺儀零點校正（靜置 2 秒）
//   @cala                   → 水平校正（放平靜置 2 秒）
//   @yaw0                   → Yaw 歸零
//   @save / @defaults / @reboot
// 輸出：
//   @d t,rC,pC,yC,rM,pM,yM,gx,gy,gz,ax,ay,az   （角度°、角速度°/s、加速度 g；機身座標 前/右/下）
//   @s {json}   每秒一次：迴圈頻率、週期抖動、計算時間、I2C 錯誤、溫度…
//   @cal ...    校正進度
// =====================================================================
#include <Arduino.h>
#include <Wire.h>
#include <Preferences.h>
#include <esp_timer.h>
#include <math.h>

#if !defined(ESP_ARDUINO_VERSION_MAJOR) || ESP_ARDUINO_VERSION_MAJOR < 3
#error "請用 esp32 核心 3.x 以上"
#endif

#define FW_VERSION "0.1"

// ---------- 腳位與常數 ----------
const int PIN_SDA = 21;
const int PIN_SCL = 22;
const uint32_t LOOP_US = 2000;          // 500 Hz
const float ACC_LSB = 4096.0f;          // ±8 g
const float GYR_LSB = 32.8f;            // ±1000 °/s
const float D2R = 0.01745329252f;
const float R2D = 57.2957795131f;
const int CAL_N = 1000;                 // 校正取樣數（2 秒）

// MPU6050 暫存器
const uint8_t R_SMPLRT_DIV = 0x19, R_CONFIG = 0x1A, R_GYRO_CFG = 0x1B, R_ACCEL_CFG = 0x1C;
const uint8_t R_ACCEL_XOUT = 0x3B, R_PWR_MGMT_1 = 0x6B, R_WHO_AM_I = 0x75;

// ---------- 設定（NVS namespace "drone"） ----------
Preferences prefs;
int   sFilt = 1;
float sTau  = 0.5f;
float sBeta = 0.05f;
int   sDlpf = 3;
int   sRate = 50;
float gBias[3] = {0, 0, 0};   // 陀螺儀零點（感測器座標，°/s）
float aOff[3]  = {0, 0, 0};   // 加速度偏移（感測器座標，g）
bool  hasSavedBias = false;

// ---------- IMU 狀態 ----------
uint8_t mpuAddr = 0;          // 0＝找不到
uint8_t whoAmI = 0;
volatile int reqDlpf = -1;

// 互補濾波（機身座標 前/右/下，弧度）
float cPhi = 0, cTh = 0, cPsi = 0;
// Madgwick 四元數（感測器座標 前/左/上）
float q0 = 1, q1 = 0, q2 = 0, q3 = 0;
float mYawOff = 0;
volatile bool reqYaw0 = false;
volatile bool reqInit = true;

// 校正：0 無、1 陀螺儀、2 水平
volatile int calMode = 0;
volatile int calResult = 0;    // 0 進行中、1 成功、-1 有動到、-2 不夠平、-3 感測器不在
int calCount = 0;
double calSum[6], calSq[6];
volatile int calState = 0;     // 0 未校正（用存的值）、1 校正中、2 本次開機已校正

// 給 commTask 的快照
struct Snap {
  uint32_t t;
  float rC, pC, yC, rM, pM, yM;
  float gx, gy, gz, ax, ay, az;
  float temp;
};
Snap snap;
// 每秒統計
struct Stat {
  uint32_t n, pmin, pmax, cmax, miss, ovr, i2c;
  uint64_t psum, csum;
  double anSum;
};
Stat st;
uint32_t i2cTotal = 0;
portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;

TaskHandle_t imuTaskH = nullptr;
esp_timer_handle_t tickTimer = nullptr;

// ---------- 小工具 ----------
static inline float wrapPi(float a) {
  while (a > PI) a -= 2 * PI;
  while (a < -PI) a += 2 * PI;
  return a;
}
static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

// ---------- MPU6050 ----------
bool mpuWrite(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(mpuAddr);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}
int mpuRead8(uint8_t addr, uint8_t reg) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return -1;
  if (Wire.requestFrom(addr, (uint8_t)1) != 1) return -1;
  return Wire.read();
}
bool mpuInit() {
  mpuAddr = 0;
  for (uint8_t a : {(uint8_t)0x68, (uint8_t)0x69}) {
    int w = mpuRead8(a, R_WHO_AM_I);
    if (w >= 0) { mpuAddr = a; whoAmI = (uint8_t)w; break; }
  }
  if (!mpuAddr) return false;
  mpuWrite(R_PWR_MGMT_1, 0x80);              // 重置
  delay(100);
  mpuWrite(R_PWR_MGMT_1, 0x01);              // 時脈用 X 軸陀螺儀 PLL
  delay(10);
  bool ok = mpuWrite(R_SMPLRT_DIV, 0) &&     // 取樣 1 kHz
            mpuWrite(R_CONFIG, (uint8_t)sDlpf) &&
            mpuWrite(R_GYRO_CFG, 0x10) &&    // ±1000 °/s
            mpuWrite(R_ACCEL_CFG, 0x10);     // ±8 g
  delay(50);
  if (!ok) mpuAddr = 0;
  return ok;
}
// raw: ax ay az temp gx gy gz
bool mpuReadRaw(int16_t* raw) {
  Wire.beginTransmission(mpuAddr);
  Wire.write(R_ACCEL_XOUT);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(mpuAddr, (uint8_t)14) != 14) { while (Wire.available()) Wire.read(); return false; }
  for (int i = 0; i < 7; i++) {
    int hi = Wire.read(), lo = Wire.read();
    raw[i] = (int16_t)((hi << 8) | lo);
  }
  return true;
}

// ---------- 姿態初始化（用加速度） ----------
void initAttitude(float axs, float ays, float azs) {
  float roll = atan2f(ays, azs);                          // 右邊往下為正
  float pitchS = atan2f(-axs, sqrtf(ays * ays + azs * azs)); // 感測器座標：機頭往下為正
  cPhi = roll; cTh = -pitchS; cPsi = 0;
  float cr = cosf(roll / 2), sr = sinf(roll / 2);
  float cp = cosf(pitchS / 2), sp = sinf(pitchS / 2);
  q0 = cr * cp; q1 = sr * cp; q2 = cr * sp; q3 = -sr * sp;
  mYawOff = 0;
}

// ---------- Madgwick（6 軸，梯度下降；感測器座標，陀螺儀 rad/s） ----------
void madgwickUpdate(float gx, float gy, float gz, float ax, float ay, float az, bool useAcc, float dt) {
  float d0 = 0.5f * (-q1 * gx - q2 * gy - q3 * gz);
  float d1 = 0.5f * ( q0 * gx + q2 * gz - q3 * gy);
  float d2 = 0.5f * ( q0 * gy - q1 * gz + q3 * gx);
  float d3 = 0.5f * ( q0 * gz + q1 * gy - q2 * gx);
  if (useAcc) {
    float n = sqrtf(ax * ax + ay * ay + az * az);
    ax /= n; ay /= n; az /= n;
    // 目標函數 f = 估計的「上」方向 − 量到的加速度方向
    float f1 = 2.0f * (q1 * q3 - q0 * q2) - ax;
    float f2 = 2.0f * (q0 * q1 + q2 * q3) - ay;
    float f3 = 2.0f * (0.5f - q1 * q1 - q2 * q2) - az;
    // 梯度 = Jᵀ f
    float s0 = -2.0f * q2 * f1 + 2.0f * q1 * f2;
    float s1 =  2.0f * q3 * f1 + 2.0f * q0 * f2 - 4.0f * q1 * f3;
    float s2 = -2.0f * q0 * f1 + 2.0f * q3 * f2 - 4.0f * q2 * f3;
    float s3 =  2.0f * q1 * f1 + 2.0f * q2 * f2;
    float sn = sqrtf(s0 * s0 + s1 * s1 + s2 * s2 + s3 * s3);
    if (sn > 1e-9f) {
      d0 -= sBeta * s0 / sn; d1 -= sBeta * s1 / sn;
      d2 -= sBeta * s2 / sn; d3 -= sBeta * s3 / sn;
    }
  }
  q0 += d0 * dt; q1 += d1 * dt; q2 += d2 * dt; q3 += d3 * dt;
  float qn = sqrtf(q0 * q0 + q1 * q1 + q2 * q2 + q3 * q3);
  q0 /= qn; q1 /= qn; q2 /= qn; q3 /= qn;
}

// ---------- 互補濾波（機身座標 前/右/下，陀螺儀 rad/s） ----------
void complementaryUpdate(float p, float q, float r, float ax, float ay, float az, bool useAcc, float dt) {
  float sphi = sinf(cPhi), cphi = cosf(cPhi);
  float cth = cosf(cTh);
  if (fabsf(cth) < 0.05f) cth = cth < 0 ? -0.05f : 0.05f;   // 避開 ±90° 奇異點
  float tth = sinf(cTh) / cth;
  float phiDot = p + (sphi * q + cphi * r) * tth;
  float thDot  = cphi * q - sphi * r;
  float psiDot = (sphi * q + cphi * r) / cth;
  cPhi += phiDot * dt; cTh += thDot * dt; cPsi += psiDot * dt;
  if (useAcc) {
    float phiA = atan2f(-ay, -az);
    float thA  = atan2f(ax, sqrtf(ay * ay + az * az));
    float k = dt / (sTau + dt);
    cPhi += k * wrapPi(phiA - cPhi);
    cTh  += k * (thA - cTh);
  }
  cPhi = wrapPi(cPhi);
  cTh = clampf(cTh, -PI / 2, PI / 2);
  cPsi = wrapPi(cPsi);
}

// ---------- 2 ms 計時器 ----------
void onTick(void*) {
  if (imuTaskH) xTaskNotifyGive(imuTaskH);
}

// ---------- 飛控迴圈（core 1） ----------
void imuTask(void*) {
  int64_t last = esp_timer_get_time();
  int badRun = 0;
  uint32_t lastRetry = 0;
  for (;;) {
    uint32_t n = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(20));
    int64_t now = esp_timer_get_time();
    if (n == 0) continue;
    uint32_t per = (uint32_t)(now - last);
    last = now;
    float dt = per * 1e-6f;
    if (dt <= 0 || dt > 0.02f) dt = LOOP_US * 1e-6f;

    if (!mpuAddr) {                               // 感測器不在：每秒重找一次
      if (millis() - lastRetry > 1000) { lastRetry = millis(); if (mpuInit()) reqInit = true; }
      if (calMode) { calResult = -3; calMode = 0; }
      continue;
    }
    if (reqDlpf >= 0) { mpuWrite(R_CONFIG, (uint8_t)reqDlpf); reqDlpf = -1; }

    int16_t raw[7];
    if (!mpuReadRaw(raw)) {
      portENTER_CRITICAL(&mux); st.i2c++; portEXIT_CRITICAL(&mux);
      i2cTotal++;
      if (++badRun > 250) { mpuAddr = 0; badRun = 0; }  // 連續 0.5 秒讀不到＝拔掉了
      continue;
    }
    badRun = 0;

    // 感測器座標（前/左/上）
    float axr = raw[0] / ACC_LSB, ayr = raw[1] / ACC_LSB, azr = raw[2] / ACC_LSB;
    float gxr = raw[4] / GYR_LSB, gyr = raw[5] / GYR_LSB, gzr = raw[6] / GYR_LSB;
    float temp = raw[3] / 340.0f + 36.53f;

    // 校正取樣（用未扣零點的值）
    if (calMode) {
      if (calCount == 0) { for (int i = 0; i < 6; i++) { calSum[i] = 0; calSq[i] = 0; } }
      float v[6] = {gxr, gyr, gzr, axr, ayr, azr};
      for (int i = 0; i < 6; i++) { calSum[i] += v[i]; calSq[i] += (double)v[i] * v[i]; }
      if (++calCount >= CAL_N) {
        float mean[6], sd[6];
        for (int i = 0; i < 6; i++) {
          mean[i] = calSum[i] / CAL_N;
          double var = calSq[i] / CAL_N - (double)mean[i] * mean[i];
          sd[i] = var > 0 ? sqrt(var) : 0;
        }
        bool still = sd[0] < 1.0f && sd[1] < 1.0f && sd[2] < 1.0f && sd[3] < 0.02f && sd[4] < 0.02f && sd[5] < 0.02f;
        if (!still) calResult = -1;
        else if (calMode == 1) {
          gBias[0] = mean[0]; gBias[1] = mean[1]; gBias[2] = mean[2];
          calState = 2; calResult = 1;
        } else {
          if (fabsf(mean[3]) > 0.25f || fabsf(mean[4]) > 0.25f || mean[5] < 0.85f) calResult = -2;
          else {
            aOff[0] = mean[3]; aOff[1] = mean[4]; aOff[2] = mean[5] - 1.0f;
            calResult = 1; reqInit = true;
          }
        }
        calMode = 0; calCount = 0;
      }
    }

    float axs = axr - aOff[0], ays = ayr - aOff[1], azs = azr - aOff[2];
    float gxs = gxr - gBias[0], gys = gyr - gBias[1], gzs = gzr - gBias[2];

    if (reqInit) { initAttitude(axs, ays, azs); reqInit = false; }
    if (reqYaw0) {
      cPsi = 0;
      mYawOff = atan2f(2 * (q0 * q3 + q1 * q2), 1 - 2 * (q2 * q2 + q3 * q3));
      reqYaw0 = false;
    }

    // 機身座標（前/右/下）
    float ax = axs, ay = -ays, az = -azs;
    float p = gxs, q = -gys, r = -gzs;
    float an = sqrtf(ax * ax + ay * ay + az * az);
    bool useAcc = an > 0.8f && an < 1.2f;          // 加速度 ≈1 g 才信它

    complementaryUpdate(p * D2R, q * D2R, r * D2R, ax, ay, az, useAcc, dt);
    madgwickUpdate(gxs * D2R, gys * D2R, gzs * D2R, axs, ays, azs, useAcc, dt);

    float rollS  = atan2f(2 * (q0 * q1 + q2 * q3), 1 - 2 * (q1 * q1 + q2 * q2));
    float pitchS = asinf(clampf(2 * (q0 * q2 - q1 * q3), -1, 1));
    float yawS   = atan2f(2 * (q0 * q3 + q1 * q2), 1 - 2 * (q2 * q2 + q3 * q3));

    uint32_t comp = (uint32_t)(esp_timer_get_time() - now);

    portENTER_CRITICAL(&mux);
    snap.t = millis();
    snap.rC = cPhi * R2D; snap.pC = cTh * R2D; snap.yC = cPsi * R2D;
    snap.rM = rollS * R2D; snap.pM = -pitchS * R2D; snap.yM = -wrapPi(yawS - mYawOff) * R2D;
    snap.gx = p; snap.gy = q; snap.gz = r;
    snap.ax = ax; snap.ay = ay; snap.az = az;
    snap.temp = temp;
    st.n++;
    st.psum += per; st.csum += comp;
    if (per < st.pmin) st.pmin = per;
    if (per > st.pmax) st.pmax = per;
    if (comp > st.cmax) st.cmax = comp;
    if (n > 1) st.miss += n - 1;
    if (comp > LOOP_US) st.ovr++;
    st.anSum += an;
    portEXIT_CRITICAL(&mux);
  }
}

// ---------- NVS ----------
void setDefaults() {
  sFilt = 1; sTau = 0.5f; sBeta = 0.05f; sDlpf = 3; sRate = 50;
  for (int i = 0; i < 3; i++) aOff[i] = 0;
}
void loadPrefs() {
  prefs.begin("drone", true);
  sFilt = prefs.getInt("filt", sFilt);
  sTau  = prefs.getFloat("tau", sTau);
  sBeta = prefs.getFloat("beta", sBeta);
  sDlpf = prefs.getInt("dlpf", sDlpf);
  sRate = prefs.getInt("rate", sRate);
  hasSavedBias = prefs.isKey("gbx");
  gBias[0] = prefs.getFloat("gbx", 0); gBias[1] = prefs.getFloat("gby", 0); gBias[2] = prefs.getFloat("gbz", 0);
  aOff[0] = prefs.getFloat("aox", 0); aOff[1] = prefs.getFloat("aoy", 0); aOff[2] = prefs.getFloat("aoz", 0);
  prefs.end();
}
bool savePrefs() {
  if (!prefs.begin("drone", false)) return false;
  prefs.putInt("filt", sFilt); prefs.putFloat("tau", sTau); prefs.putFloat("beta", sBeta);
  prefs.putInt("dlpf", sDlpf); prefs.putInt("rate", sRate);
  prefs.putFloat("gbx", gBias[0]); prefs.putFloat("gby", gBias[1]); prefs.putFloat("gbz", gBias[2]);
  prefs.putFloat("aox", aOff[0]); prefs.putFloat("aoy", aOff[1]); prefs.putFloat("aoz", aOff[2]);
  prefs.end();
  hasSavedBias = true;
  return true;
}

// ---------- 序列埠 ----------
void printCfg() {
  uint64_t mac = ESP.getEfuseMac();
  Serial.printf("@cfg {\"fw\":\"%s\",\"chip\":\"%s\",\"mac\":\"%02x:%02x:%02x:%02x:%02x:%02x\","
                "\"imu\":%d,\"addr\":\"0x%02X\",\"who\":\"0x%02X\",\"filt\":%d,\"tau\":%.3f,\"beta\":%.3f,"
                "\"dlpf\":%d,\"rate\":%d,\"gb\":[%.3f,%.3f,%.3f],\"ao\":[%.4f,%.4f,%.4f],\"cal\":%d,\"saved\":%s}\n",
                FW_VERSION, ESP.getChipModel(),
                (int)(mac & 0xff), (int)((mac >> 8) & 0xff), (int)((mac >> 16) & 0xff),
                (int)((mac >> 24) & 0xff), (int)((mac >> 32) & 0xff), (int)((mac >> 40) & 0xff),
                mpuAddr ? 1 : 0, mpuAddr, whoAmI, sFilt, sTau, sBeta, sDlpf, sRate,
                gBias[0], gBias[1], gBias[2], aOff[0], aOff[1], aOff[2], (int)calState,
                hasSavedBias ? "true" : "false");
}

void printData();
void printStats();
uint32_t lastData = 0, lastStat = 0;
// 到時間就送資料與統計
void pump() {
  uint32_t now = millis();
  if (sRate > 0 && now - lastData >= 1000u / sRate) { lastData = now; printData(); }
  if (now - lastStat >= 1000) { lastStat = now; printStats(); }
}

// ---------- 校正（不卡住序列埠：開始後由 checkCal() 收結果） ----------
int pendCal = 0;              // 進行中的校正 1 陀螺儀、2 水平
bool pendBoot = false;        // 這次是開機自動校正
int prevCalState = 0;
uint32_t calT0 = 0;
bool bootCal = true;          // 開機自動陀螺儀校正還沒成功
int bootTries = 0;
uint32_t bootNext = 1500;
const char* calMsg(int r);
void printCfg();

void startCal(int mode, bool boot) {
  const char* name = mode == 1 ? "calg" : "cala";
  if (!mpuAddr) { Serial.printf("@err %s noimu\n", name); return; }
  if (pendCal) { Serial.printf("@err %s busy\n", name); return; }
  calResult = 0; calCount = 0;
  prevCalState = calState;
  if (mode == 1) calState = 1;
  pendCal = mode; pendBoot = boot; calT0 = millis();
  calMode = mode;
  Serial.printf("@cal start %s%s\n", mode == 1 ? "gyro" : "level", boot ? " (boot)" : "");
}
void checkCal() {
  if (!pendCal) return;
  int r = calResult;
  if (r == 0 && millis() - calT0 < 5000) return;
  if (r == 0) { calMode = 0; r = -3; }
  int mode = pendCal;
  pendCal = 0;
  if (mode == 1 && r != 1) calState = prevCalState == 2 ? 2 : 0;
  if (r == 1) {
    if (mode == 1) Serial.printf("@ok calg %.3f,%.3f,%.3f\n", gBias[0], gBias[1], gBias[2]);
    else Serial.printf("@ok cala %.4f,%.4f,%.4f\n", aOff[0], aOff[1], aOff[2]);
  } else Serial.printf("@err %s %s\n", mode == 1 ? "calg" : "cala", calMsg(r));
  if (mode == 1 && (pendBoot || r == 1)) {
    if (r == 1) bootCal = false;
    else if (bootTries >= 10) { bootCal = false; Serial.println(hasSavedBias ? "@cal use saved" : "@cal none"); }
    else bootNext = millis() + 500;
  }
  pendBoot = false;
  printCfg();
}
const char* calMsg(int r) {
  switch (r) {
    case -1: return "moved";      // 有動到
    case -2: return "notlevel";   // 不夠平或翻面
    case -3: return "noimu";      // 找不到感測器
    default: return "fail";
  }
}

bool setParam(const String& k, const String& v) {
  float f = v.toFloat();
  int i = v.toInt();
  if (k == "filt" && (v == "0" || v == "1")) { sFilt = i; return true; }
  if (k == "tau" && f >= 0.05f && f <= 5.0f) { sTau = f; return true; }
  if (k == "beta" && f >= 0.005f && f <= 1.0f) { sBeta = f; return true; }
  if (k == "dlpf" && i >= 0 && i <= 6 && v.length() == 1) { sDlpf = i; reqDlpf = i; return true; }
  if (k == "rate" && i >= 0 && i <= 50) { sRate = i; return true; }
  return false;
}

void handleLine(String line) {
  line.trim();
  if (!line.length()) return;
  if (line == "@get") { printCfg(); return; }
  if (line.startsWith("@set ")) {
    String rest = line.substring(5);
    rest.trim();
    int sp = rest.indexOf(' ');
    if (sp < 0) { Serial.println("@err set"); return; }
    String k = rest.substring(0, sp), v = rest.substring(sp + 1);
    v.trim();
    if (setParam(k, v)) Serial.printf("@ok %s %s\n", k.c_str(), v.c_str());
    else Serial.printf("@err %s\n", k.c_str());
    return;
  }
  if (line == "@calg" || line == "@cala") { startCal(line == "@calg" ? 1 : 2, false); return; }
  if (line == "@yaw0") { reqYaw0 = true; Serial.println("@ok yaw0"); return; }
  if (line == "@save") { Serial.println(savePrefs() ? "@ok save" : "@err save"); return; }
  if (line == "@defaults") { setDefaults(); reqDlpf = sDlpf; reqInit = true; printCfg(); return; }
  if (line == "@reboot") { Serial.println("@ok reboot"); Serial.flush(); delay(100); ESP.restart(); }
  Serial.printf("@err unknown %s\n", line.c_str());
}

void printStats() {
  Stat s;
  Snap sn;
  portENTER_CRITICAL(&mux);
  s = st;
  sn = snap;
  memset(&st, 0, sizeof(st));
  st.pmin = 0xffffffff;
  portEXIT_CRITICAL(&mux);
  float pavg = s.n ? (float)s.psum / s.n : 0;
  float cavg = s.n ? (float)s.csum / s.n : 0;
  Serial.printf("@s {\"imu\":%d,\"hz\":%u,\"pavg\":%.1f,\"pmin\":%u,\"pmax\":%u,\"cavg\":%.1f,\"cmax\":%u,"
                "\"miss\":%u,\"ovr\":%u,\"i2c\":%u,\"i2cAll\":%u,\"temp\":%.2f,\"an\":%.4f,\"cal\":%d,\"up\":%lu}\n",
                mpuAddr ? 1 : 0, s.n, pavg, s.n ? s.pmin : 0, s.pmax, cavg, s.cmax, s.miss, s.ovr, s.i2c, i2cTotal,
                sn.temp, s.n ? s.anSum / s.n : 0.0, (int)calState, (unsigned long)(millis() / 1000));
}

void printData() {
  Snap s;
  portENTER_CRITICAL(&mux);
  s = snap;
  portEXIT_CRITICAL(&mux);
  Serial.printf("@d %lu,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.1f,%.1f,%.1f,%.3f,%.3f,%.3f\n",
                (unsigned long)s.t, s.rC, s.pC, s.yC, s.rM, s.pM, s.yM, s.gx, s.gy, s.gz, s.ax, s.ay, s.az);
}

// ---------- 序列埠任務（core 0） ----------
void commTask(void*) {
  // 開機自動陀螺儀校正：板子沒放穩就再試，最多 10 次；都失敗就用存過的零點
  lastStat = millis();
  String buf;
  for (;;) {
    while (Serial.available()) {
      char c = (char)Serial.read();
      if (c == '\n' || c == '\r') { if (buf.length()) { handleLine(buf); buf = ""; } }
      else if (buf.length() < 120) buf += c;
    }
    if (bootCal && !pendCal && mpuAddr && (int32_t)(millis() - bootNext) >= 0) { bootTries++; startCal(1, true); }
    checkCal();
    pump();
    vTaskDelay(pdMS_TO_TICKS(2));
  }
}

void setup() {
  Serial.setTxBufferSize(2048);
  Serial.begin(115200);
  delay(200);
  loadPrefs();
  Serial.printf("\n@boot drone-imu %s\n", FW_VERSION);
  Wire.begin(PIN_SDA, PIN_SCL, 400000);
  Wire.setTimeOut(5);
  memset(&st, 0, sizeof(st));
  st.pmin = 0xffffffff;
  if (mpuInit()) Serial.printf("@imu found 0x%02X who=0x%02X\n", mpuAddr, whoAmI);
  else Serial.println("@imu notfound");
  printCfg();

  xTaskCreatePinnedToCore(imuTask, "imu", 4096, nullptr, 20, &imuTaskH, 1);
  xTaskCreatePinnedToCore(commTask, "comm", 6144, nullptr, 2, nullptr, 0);
  esp_timer_create_args_t a = {};
  a.callback = onTick;
  a.name = "tick";
  esp_timer_create(&a, &tickTimer);
  esp_timer_start_periodic(tickTimer, LOOP_US);
}

void loop() {
  vTaskDelete(nullptr);   // 不用 Arduino 的 loop：飛控在 imuTask、序列埠在 commTask
}
