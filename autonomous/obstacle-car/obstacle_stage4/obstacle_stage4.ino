/*
  超音波避障車 第 4 階段：停車掃描＋倒車換向（ESP32）
  ---------------------------------------------------------------
  按 BOOT（或手機網頁「開始」）→ 倒數 3 秒 → 直走（同第 3 階段：接近牆減速、離牆約 STOP_CM 停下）
  → 停車掃描：轉台轉到 30／60／90／120／150°，每個角度量 3 次取中位數
  → 選比較空的一邊 → 倒車換向：方向盤打「反邊」倒車 → 打「正邊」前進
  → 量正前方：大於淨空距離（出廠 60 cm）→ 回正繼續直走；不夠空 → 同一邊再迴轉一次（最多 4 回）
  → 4 回還不夠空 → 重新掃描；5 個方向都小於困住距離（出廠 35 cm）→ 直線倒車後重掃
  → 重掃 3 次仍不行 → 困住：停車、OLED 顯示 TRAPPED，按 BOOT 回待機
  ・驗收：正對牆、牆角都能自己轉開（手機網頁與 OLED 標題列會算「轉開」幾次）
  ・一趟最多跑 RUN_SEC（出廠 60 秒）就自動停車

  ⚠ 第一次先把車子架高（輪子離地）試一次：確認倒車時方向盤打的是「反邊」、前進時打「正邊」，
    按 BOOT 會停，再放到地上。
  ⚠ 倒車時超音波看不到後面，倒車時間有上限；車子後面要留空間。
  ・沒有編碼器，倒車／轉向前進的時間決定車頭轉多少，要依地板和電池實測調（手機網頁可改）。
    規劃時估 0.8／1.2 秒，但這台車最高速只有約 12 cm/s，0.8 秒只退 10 cm、車頭轉不到 15°，
    所以出廠改成 1.5／2.0 秒。
  ・0.7 版：馬達軟起步（約 0.3 秒加到目標速度）。0.6 版直接給 255，起步／倒轉瞬間電流把電池電壓
    拉低，ESP32 低電壓重開機（OLED 熄掉）。手機網頁標題列會顯示「電壓不足重開機 N 次」。
  ・0.8 版：超音波轉台平滑轉動（慢起步、慢停，平均 120°/s，TURRET_DPS 可改），不再全速甩過去。
  ・0.9 版：0.8 實測掃描中（馬達沒轉）也電壓不足重開機，而且開機時轉台甩回正前方＋Wi-Fi 啟動又再重開。
    → 伺服到位後停止送脈波（放鬆）、車子停著時方向盤也放鬆、Wi-Fi 發射功率降到 8.5 dBm、開機分段啟動。
    根本解法是硬體：伺服改用獨立 5 V 降壓模組（≥ 2 A），或 5 V／GND 跨接 470 µF 電容。
  ・1.0 版：0.8／0.9 的電壓不足重開機全部發生在「停在 9～15 cm（或量不到）之後掃描」，
    停在 23 cm 以上的掃描都正常 → 推斷太近時轉台轉到側面卡到牆、伺服堵轉。
    → 停住距離 < 18 cm 先直線倒退再掃描；牆前讀數突然沒回音／變很遠時改用速度推算距離停車；
      讀數 < 0.6 倍停車距離直接停（不等第二次確認）。
  ・1.1 版：掃描再平順：轉台平均 60°/s（原 120）、改 smootherstep 曲線（起停加速度也為 0）、
    每 20 ms 一個新角度、掃描中轉台不放鬆（放鬆後重新出力舵臂會頓一下）。掃描一輪約 5 秒。
  ・1.2 版：1.1 實測（3 趟 180 秒，電壓不足重開只 1 次，轉開 9／9）抓到兩個問題：
    ① 左前方有東西時「掃描說正前方空、直走又量到 22 cm」停停走走 4 次（齒輪背隙：90° 從左右兩邊轉回來差幾度）
      → 掃描完轉台回正後再量一次，兩次都大於淨空距離才直走；車子在動時轉台不放鬆。
    ② 一次雜訊近讀數＋下一次遠讀數被當成斜牆，在 85 cm 處誤停 → 要連續 2 次在牆前才啟用推算。
  ・1.3 版：1.2 實測（轉開 5／5，但電壓不足重開 5 次）：左前方 27 cm 有東西、正前方 3 m 時又停走循環 3 次
    → 「正前方空」還要左右斜 30° 都大於困住距離；轉台只在掃描、直走時出力撐住，其他時候放鬆。
  ・1.4 版：5V 加 470 µF 電容後實測 4 趟 0 次電壓不足重開、換向 6／6 轉開。修：迴轉後檢查前方 3 次只回 1 次近讀數
    時，不再當「沒回音＝很遠」出發。
  ・1.5 版：使用者回報「面對斜牆會撞牆」（超音波打到斜面被反射走，正前方收不到回音）
    → 直走時轉台在正前方 ±20° 來回擺，讀數乘 cos(偏角) 換成前方距離再判斷停車；
      斜方向讀數停的車，掃描後不走「正前方空就直走」的捷徑、也不學滑行；
      加推不動偵測：全速直走 2 秒正前方讀數變化不到 4 cm → 先直線倒退再掃描。
  ・1.6 版：電壓不足重開機後自動接著跑（重開機前正在跑才會；等 2 秒讓電壓回穩＋倒數 3 秒；60 秒計時延續；
    一趟最多自動 3 次，第 4 次就停下等充電）。急停、跑滿時間、困住、開電、更新程式後都不會自動跑。
  ・1.7 版：使用者要取消「跑滿 60 秒停車」→ 跑幾秒可設 0＝不限時間（出廠改 0），要停就按 BOOT 或手機「停止」。
  ・1.8 版：ESP32 改用 3 顆 AA 供電後 4 分半 0 次電壓不足重開；但轉台擺動讓車子 5 次在 94～172 cm 就停
    → 斜方向讀數只採用前進路線（中線左右 16 cm）內的，旁邊的東西不再觸發停車。
  ・1.9 版：改兩個行動電源（馬達只剩 5 V）後換 TB6612 驅動板（壓降小，速度約多 15～20%）。
    TB6612 要三支腳：PWMA＝D25（速度）、AIN1＝D26、AIN2＝D33（新增，經轉換板 ① 第 3 路）。
    前進 AIN1/AIN2＝H/L、倒車 L/H；停車兩支都 L＝馬達斷電滑行（和舊驅動模組 PWM 0 一樣，滑行補償照用）。
    舊驅動模組照樣能用（D33 沒接也沒關係）。
  ・2.0 版：行動電源 B（單顆 18650 升壓盒，沒有電源鍵）只供馬達和伺服，車子停著時幾乎不吃電，
    約 30 秒後自動關機、要重新插拔才會再送電 → 待機時每 8 秒給 TT 馬達 0.3 秒低 PWM（出廠 30，
    低於車子會走的起步速度），前進、倒車輪流給，讓 B 以為還有人在用。跑的時候馬達本來就在吃電，不做。
    手機網頁可調 PWM（0＝關閉）和每次幾毫秒；B 已經關掉的話這招叫不醒，要重新插拔。
  ・2.1 版：2.0 實測（PWM 30／0.3 秒、PWM 50／2 秒）B 還是會關 → 間歇電流不夠，要一直有負載。
    待機時伺服也吃 B 的電，加三段選擇（手機網頁、@set sv）：0＝和以前一樣放鬆、1＝方向盤和轉台都鎖住、
    2＝鎖住＋轉台在正前方 ±3° 慢慢來回擺（出廠；伺服內部馬達一直在動，持續吃電）。
    兩顆伺服和馬達都吃 B，ESP32 吃 A，所以不會像 0.8 版那樣讓 ESP32 電壓不足重開。
  ・2.2 版：實測「鎖住＋轉台小擺」單獨開、馬達那招關掉，B 放 2 分鐘以上都沒關 → 馬達那招出廠改 0（關閉），
    要用再從手機網頁或 @set ka 打開。
  ・2.3 版：控制頁加 no-store，手機不會再用快取的舊頁面（2.1 版新增的「待機伺服」選項手機看不到）。

  序列埠（115200）
    @go  開始（同按 BOOT）   @stop  急停
    @set stop 公分     停車距離（15～60，出廠 25）
    @set clear 公分    淨空距離（30～150，出廠 60）
    @set trap 公分     困住距離（15～60，出廠 35）
    @set back 毫秒     倒車時間（300～3000，出廠 1500）
    @set turn 毫秒     轉向前進時間（300～4000，出廠 2000）
    @set runs 秒       一趟最多跑幾秒（0＝不限時間，或 10～3600；出廠 0）
    @set spd PWM      速度（起步速度～255）     @set coast 公分  重設滑行補償（0～20）
    @set sonarC 度／@set sonarDir 1／-1   和第 1～3 階段相同
    @set ka PWM       待機保持行動電源 B 開著的馬達 PWM（0＝關閉，0～120，出廠 0；2.0～2.1 版出廠 30）
    @set kams 毫秒     每次給幾毫秒（100～2000，出廠 300；每 8 秒一次）
    @set sv 0／1／2    待機伺服：0 放鬆、1 鎖住、2 鎖住＋轉台 ±3° 來回擺（出廠 2）
    @save             存進 NVS "car" 區         @get  讀目前設定
  手機網頁（車子熱點）：http://192.168.4.1/  開始、急停、掃描圖、改參數、每次換向結果
                       http://192.168.4.1/update  無線更新

  硬體與第 1～3 階段相同；需要：開發板套件「esp32」3.x、程式庫「U8g2」、Partition Scheme「Minimal SPIFFS」
*/

#include <Wire.h>
#include <U8g2lib.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WebServer.h>
#include <HTTPUpdateServer.h>
#include <Update.h>
#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <esp_system.h>

#if ESP_ARDUINO_VERSION_MAJOR < 3
#error "需要 esp32 開發板套件 3.x 以上（工具 → 開發板 → esp32 → ESP32 Dev Module）"
#endif

const char *FW_NAME    = "超音波避障車 第 4 階段：停車掃描＋倒車換向";
const char *FW_VERSION = "2.4";
// 2.4 版：超音波診斷計數（說明見 pingMm）
uint32_t pkHi = 0, pkTo = 0, pkRg = 0, pkOk = 0;
unsigned long pkUs = 0;        // 最後一次的脈衝寬度（µs）
bool trigHold = false;         // 量線測試：D22（Trig）一直高電位
unsigned long trigHoldMs = 0;

// 重開機原因：電壓不足（brownout）重開幾次，存在 RTC 記憶體（重開機不清，斷電才清）
RTC_NOINIT_ATTR uint32_t rtcMagic;
RTC_NOINIT_ATTR uint32_t rtcBrownouts;
// 1.6 版：電壓不足重開機後自動接著跑。RTC 記憶體重開機（非斷電）時保留：
RTC_NOINIT_ATTR uint32_t rtcRunFlag;      // RUN_FLAG＝重開機前正在跑（按了開始、還沒停）
RTC_NOINIT_ATTR uint32_t rtcRunUsedMs;    // 這一趟已經跑了幾毫秒（接著跑時計時延續）
RTC_NOINIT_ATTR uint32_t rtcRunAvoid;     // 這一趟已經轉開幾次
RTC_NOINIT_ATTR uint32_t rtcAutoRestarts; // 這一趟已經自動接著跑幾次
const uint32_t RUN_FLAG = 0x52554E21;
const uint8_t  MAX_AUTO_RESTART = 3;      // 一趟最多自動接著跑 3 次（再多表示電池真的不行了，停下來比較安全）
const unsigned long RESUME_WAIT_MS = 2000; // 重開機後先等 2 秒讓電壓回穩，再倒數 3 秒出發
bool resumeRun = false;                   // 這次開機是「自動接著跑」
int resetReason = 0;

// ---------- Wi-Fi 與無線更新 ----------
const bool WIFI_OTA = true;
const uint8_t AP_CHANNEL = 6;
const char *OTA_USER = "admin";
const char *OTA_PASS = "car12345";
const unsigned long OTA_STALL_MS = 15000;
char apSsid[33] = "Car-01";
char apPass[64] = "12345678";
char apHost[32] = "car01";

// ---------- 腳位 ----------
const uint8_t PIN_PWM1   = 25;
const uint8_t PIN_DIR1   = 26;   // 舊驅動模組 DIR1；TB6612 的 AIN1
const uint8_t PIN_AIN2   = 33;   // 1.9 版：TB6612 的 AIN2（永遠和 AIN1 相反；停車時兩支都 LOW）
const uint8_t PIN_STEER  = 27;
const uint8_t PIN_TURRET = 21;
const uint8_t PIN_TRIG   = 22;
const uint8_t PIN_ECHO   = 23;
const uint8_t PIN_BOOT   = 0;
const uint8_t PIN_SDA    = 16;
const uint8_t PIN_SCL    = 4;

// ---------- 馬達與伺服 ----------
const uint32_t MOTOR_FREQ = 1000;    // 馬達 PWM 1 kHz、8 位元（和遙控版相同）
const uint8_t  MOTOR_BITS = 8;
const uint8_t  FORWARD_DIR = HIGH;   // 前進時 DIR1 的電位（客製化頁勾「馬達反轉」會反過來）
const uint32_t SERVO_FREQ = 50;
const uint8_t  SERVO_BITS = 16;
const uint16_t SERVO_MIN_US = 500;
const uint16_t SERVO_MAX_US = 2400;
const int TURRET_MIN = 15;
const int TURRET_MAX = 165;
const int TURRET_DPS = 60;                     // 轉台平均轉速 60°/s（1.0 版 120°/s；越小越平滑、掃描越久）
const unsigned long TURRET_TICK_MS = 20;       // 每 20 ms 更新一次角度（＝伺服 50 Hz 一個脈波，每個脈波都是新角度）
const unsigned long TURRET_SETTLE_MS = 100;    // 轉到後再等 0.1 秒才量
const unsigned long SERVO_HOLD_MS = 250;       // 轉台停穩後再撐 0.25 秒（量距離）就放鬆（停止送脈波）
// 1.5 版：斜牆對策
const int SWAY_DEG = 20;                        // 直走時轉台在正前方左右 ±20° 來回擺（斜牆總有一個角度收得到回音）
const int CORRIDOR_MM = 160;                    // 1.8 版：前進路線半寬 16 cm（車身半寬約 9 cm＋7 cm 餘裕）；斜方向讀數橫向超過就忽略
const int CENTER_DEG = 8;                     // 偏離正前方 8° 以內的讀數才算「正前方」（學滑行、推不動偵測用）
const unsigned long STUCK_MS = 2000;            // 直走中正前方讀數 2 秒變化不到 4 cm → 推不動（撞到了）
const int STUCK_DELTA_MM = 40;
const unsigned long STEER_HOLD_MS = 400;       // 車子停著時方向盤打好 0.4 秒後放鬆
const wifi_power_t WIFI_TX_POWER = WIFI_POWER_8_5dBm;   // Wi-Fi 發射功率調低（出廠 19.5 dBm）：減少電流尖峰，幾公尺內夠用
const uint8_t RAMP_STEP = 8;              // 軟起步：每 12 ms 加 8（70→255 約 0.3 秒）
const unsigned long RAMP_GAP_MS = 12;
const unsigned long KA_EVERY_MS = 8000;   // 2.0 版：待機每 8 秒給馬達一下小電流（行動電源 B 約 30 秒沒負載就關機）
const int DEF_KA_PWM = 0;                // 2.2 版出廠 0＝關閉（待機伺服小擺就夠讓 B 不關）；要用設 30～50（低於起步速度 70）
const int DEF_KA_MS  = 300;              // 每次 0.3 秒
const int DEF_SV_MODE = 2;               // 2.1 版：待機伺服 0 放鬆／1 鎖住／2 鎖住＋轉台小擺
const int SV_SWAY_DEG = 3;               // 轉台小擺 ±3°
const unsigned long SV_SWAY_PAUSE_MS = 150;   // 擺到一邊停 0.15 秒再擺回來
const int STEER_LIMIT = 175;        // 轉向左右各最多 17.5°（超過約 22° 連桿會翻過死點卡住）

// ---------- 避障參數（手機網頁、序列埠可改，「存進車子」寫進 NVS） ----------
const int DEF_STOP_CM  = 25;         // 前方小於這個值 → 停車掃描
const int DEF_CLEAR_CM = 60;         // 大於這個值才算「空」，可以回正直走
const int DEF_TRAP_CM  = 35;         // 5 個方向都小於這個值 → 直線倒車重掃
const int DEF_BACK_MS  = 1500;       // 倒車時間
const int DEF_TURN_MS  = 2000;       // 轉向前進時間
const int DEF_RUN_SEC  = 0;          // 一趟最多跑幾秒；0＝不限時間（1.7 版起出廠不限，按 BOOT 才停）
const int DEF_COAST_MM = 30;         // 滑行補償起始值（第 3 階段的自動補滑行）
const int SLOW_EXTRA_MM = 250;       // 觸發點前 25 cm 開始減速
const uint8_t SLOW_PCT = 85;         // 接近時降到原速度的 85%
const unsigned long COUNTDOWN_MS    = 3000;
const unsigned long SETTLE_MS       = 500;   // 停車後等這麼久才量、才掃
const unsigned long STEER_SETTLE_MS = 250;   // 方向盤打好再出力
const uint8_t MAX_CYCLES = 4;        // 一次掃描後最多倒車迴轉幾回
const uint8_t MAX_SCANS  = 3;        // 掃描 3 次還轉不開 → 困住
const int MIN_SCAN_MM = 180;         // 停住距離小於 18 cm（或量不到）→ 先直線倒退再掃描
const int GHOST_JUMP_MM = 400;       // 牆前讀數突然變遠超過 40 cm → 當作假讀數
const int DEF_V_MM_S = 120;          // 推算距離用的起始接近速度（這台車最高速約 12 cm/s）
const int NOECHO_MM = 1200;         // 掃描沒回音當作 1.2 m（斜牆會把聲波反射走，不能當無限遠）
const uint8_t SCAN_N = 5;
const int SCAN_ANG[SCAN_N] = { 30, 60, 90, 120, 150 };   // 轉台邏輯角度，90＝正前方
const uint8_t HIST_N = 10;

// ---------- 測距 ----------
const unsigned long PING_GAP_MS = 60;
const unsigned long ECHO_TIMEOUT_US = 30000;
const uint16_t SOUND_MPS = 346;
const int MIN_MM = 20;
const int MAX_MM = 4000;

// ---------- 設定（NVS "car" 區） ----------
Preferences prefs;
int     steerCenter = 900;
int     steerLeftLim  = 175;   // 0.1°（客製化燒錄頁的左右上限）
int     steerRightLim = 175;
int     sonarCenter = 90;
int8_t  sonarDir    = 1;
bool    motorRev    = false;
uint8_t minSpd      = 70;
uint8_t gear1       = 120;
int     stopCm      = DEF_STOP_CM;
int     clearCm     = DEF_CLEAR_CM;
int     trapCm      = DEF_TRAP_CM;
int     backMs      = DEF_BACK_MS;
int     turnMs      = DEF_TURN_MS;
int     runSec      = DEF_RUN_SEC;
int     runSpd      = 120;
int     coastMm     = DEF_COAST_MM;
int     kaPwm       = DEF_KA_PWM;
int     kaMs        = DEF_KA_MS;
int     svMode      = DEF_SV_MODE;

void cfgLoad() {
  if (prefs.begin("car", true)) {
    steerCenter   = prefs.getInt("center", 900);
    steerLeftLim  = prefs.getInt("left", 175);
    steerRightLim = prefs.getInt("right", 175);
    sonarCenter   = prefs.getInt("sonarC", 90);
    sonarDir      = prefs.getChar("sonarDir", 1);
    motorRev      = prefs.getBool("motorRev", false);
    minSpd        = prefs.getUChar("minSpd", 70);
    uint8_t g[3] = { 120, 180, 255 };
    if (prefs.isKey("gearMax")) prefs.getBytes("gearMax", g, sizeof(g));
    gear1   = g[0];
    stopCm  = prefs.getInt("stopCm", DEF_STOP_CM);
    runSpd  = prefs.getInt("runSpd", gear1);
    clearCm = prefs.getInt("clearCm", DEF_CLEAR_CM);
    trapCm  = prefs.getInt("trapCm", DEF_TRAP_CM);
    backMs  = prefs.getInt("backMs", DEF_BACK_MS);
    turnMs  = prefs.getInt("turnMs", DEF_TURN_MS);
    runSec  = prefs.getInt("runSec", DEF_RUN_SEC);
    kaPwm   = prefs.getInt("kaPwm", DEF_KA_PWM);
    kaMs    = prefs.getInt("kaMs", DEF_KA_MS);
    svMode  = prefs.getInt("svMode", DEF_SV_MODE);
    if (prefs.isKey("ssid")) {
      char b[64];
      if (prefs.getString("ssid", b, 33) && strlen(b) >= 1) strlcpy(apSsid, b, sizeof(apSsid));
      if (prefs.getString("pass", b, 64) && strlen(b) >= 8) strlcpy(apPass, b, sizeof(apPass));
      if (prefs.getString("host", b, 32) && strlen(b) >= 1) strlcpy(apHost, b, sizeof(apHost));
    }
    prefs.end();
  }
  if (steerCenter < 800 || steerCenter > 1000) steerCenter = 900;
  steerLeftLim  = constrain(steerLeftLim, 0, STEER_LIMIT);
  steerRightLim = constrain(steerRightLim, 0, STEER_LIMIT);
  if (sonarCenter < 60 || sonarCenter > 120) sonarCenter = 90;
  if (sonarDir != 1 && sonarDir != -1) sonarDir = 1;
  if (stopCm < 15 || stopCm > 60) stopCm = DEF_STOP_CM;
  if (clearCm < 30 || clearCm > 150) clearCm = DEF_CLEAR_CM;
  if (trapCm < 15 || trapCm > 60) trapCm = DEF_TRAP_CM;
  if (backMs < 300 || backMs > 3000) backMs = DEF_BACK_MS;
  if (turnMs < 300 || turnMs > 4000) turnMs = DEF_TURN_MS;
  if (runSec != 0 && (runSec < 10 || runSec > 3600)) runSec = DEF_RUN_SEC;
  if (runSpd < minSpd || runSpd > 255) runSpd = max<int>(gear1, minSpd);
  if (kaPwm < 0 || kaPwm > 120) kaPwm = DEF_KA_PWM;
  if (kaMs < 100 || kaMs > 2000) kaMs = DEF_KA_MS;
  if (svMode < 0 || svMode > 2) svMode = DEF_SV_MODE;
}

void cfgSave() {
  prefs.begin("car", false);
  prefs.putInt("sonarC", sonarCenter);
  prefs.putChar("sonarDir", sonarDir);
  prefs.putInt("stopCm", stopCm);
  prefs.putInt("runSpd", runSpd);
  prefs.putInt("clearCm", clearCm);
  prefs.putInt("trapCm", trapCm);
  prefs.putInt("backMs", backMs);
  prefs.putInt("turnMs", turnMs);
  prefs.putInt("runSec", runSec);
  prefs.putInt("kaPwm", kaPwm);
  prefs.putInt("kaMs", kaMs);
  prefs.putInt("svMode", svMode);
  prefs.end();
}

// ---------- 狀態 ----------
enum State : uint8_t { ST_IDLE, ST_COUNT, ST_RUN, ST_SETTLE, ST_SCAN, ST_BACK, ST_TURN, ST_CHECK, ST_TRAPPED };
const char *ST_NAME[] = { "idle", "count", "run", "settle", "scan", "back", "turn", "check", "trapped" };
State st = ST_IDLE;
unsigned long stMs = 0;        // 進入這個狀態的時間
unsigned long runStartMs = 0;  // 這一趟出發的時間
unsigned long phaseMs = 0;     // 倒車／前進開始出力的時間
bool motorPhase = false;       // 倒車／前進：方向盤打好、已經出力
int  dMm = -1;                 // 最近一次測距（正前方）
int  prevMm = -1;
unsigned long prevMs = 0;
int  trigMm = -1;              // 觸發停車時的距離
bool slowed = false;
int  vEst = DEF_V_MM_S;        // 平滑後的接近速度（mm/s）
int  nearCnt = 0;              // 連續幾次有效讀數在牆前（觸發點＋減速區內）
bool learnCoast = true;        // 這次停車要不要學滑行補償（出發時就太近的不學）
bool allowStraight = true;     // 掃描後可以「正前方空就直走」（因斜方向讀數停車的不行：正前方本來就看不到那面斜牆）
int  stuckRefMm = -1;          // 推不動偵測：參考讀數與時間
unsigned long stuckRefMs = 0;
int  scanMm[SCAN_N];           // 掃描結果（邏輯角度順序）；-1＝沒回音、-2＝還沒量
int8_t scanIdx = -1;           // 正在量第幾個角度
int  scanFrontNow = -1;        // 掃描完轉台回正後再量的正前方（直走時的實際方向）
int8_t side = 0;               // 1＝往左轉開、-1＝往右、0＝直線倒車
uint8_t cycles = 0;            // 這次掃描後倒車迴轉幾回了
uint8_t scans = 0;             // 這次停車掃描了幾次
uint16_t runAvoid = 0;         // 這一趟轉開幾次
char msg[48] = "BOOT or phone: start";   // OLED 最下面一行（只放英數）
char msgZh[96] = "按 BOOT 或手機「開始」";

// 一次「停車 → 轉開」的紀錄
struct Ep { int16_t trig, fin; int16_t d[SCAN_N]; int8_t side; uint8_t cyc, scans, res; };   // res 1＝轉開 2＝困住 3＝中斷
Ep hist[HIST_N];
uint8_t histLen = 0;
uint32_t epCount = 0;
Ep cur;
bool epOpen = false;

int triggerMm() { return stopCm * 10 + coastMm; }
uint8_t okCount() { uint8_t n = 0; for (uint8_t i = 0; i < histLen; i++) if (hist[i].res == 1) n++; return n; }
// 畫面第 k 欄（由左到右）對應的掃描編號：左邊＝車子左邊
uint8_t colIdx(uint8_t k) { return sonarDir > 0 ? SCAN_N - 1 - k : k; }
bool isLeft(int a) { return (a > 90) == (sonarDir > 0); }
int steerLeft()  { return steerCenter - steerLeftLim; }
int steerRight() { return steerCenter + steerRightLim; }

void setMsg(const char *en, const char *zh) {
  strlcpy(msg, en, sizeof(msg));
  strlcpy(msgZh, zh, sizeof(msgZh));
  Serial.println(zh);
}

void epBegin(int fin) {
  memset(&cur, 0, sizeof(cur));
  cur.trig = learnCoast ? trigMm : -1;
  cur.fin = fin;
  for (uint8_t i = 0; i < SCAN_N; i++) cur.d[i] = -2;
  epOpen = true;
}

void epEnd(uint8_t res) {
  if (!epOpen) return;
  epOpen = false;
  cur.res = res;
  cur.cyc = cycles;
  cur.scans = scans;
  if (histLen == HIST_N) { memmove(hist, hist + 1, sizeof(Ep) * (HIST_N - 1)); histLen--; }
  hist[histLen++] = cur;
  epCount++;
  Serial.printf("@ep {\"n\":%lu,\"fin\":%d,\"d\":[%d,%d,%d,%d,%d],\"side\":%d,\"cyc\":%u,\"scans\":%u,\"res\":%u}\n",
                (unsigned long)epCount, cur.fin, cur.d[0], cur.d[1], cur.d[2], cur.d[3], cur.d[4],
                cur.side, cur.cyc, cur.scans, cur.res);
}

// ---------- OLED（選用） ----------
U8G2_SSD1306_128X64_NONAME_F_HW_I2C oled(U8G2_R0, U8X8_PIN_NONE);
bool oledOk = false;
unsigned long oledLastMs = 0;

void oledBegin() {
  Wire.begin(PIN_SDA, PIN_SCL);
  const uint8_t addrs[] = { 0x3C, 0x3D };
  for (uint8_t a : addrs) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) {
      oled.setI2CAddress(a * 2);
      oled.setBusClock(400000);
      oled.begin();
      oledOk = true;
      Serial.printf("OLED 位址 0x%02X\n", a);
      return;
    }
  }
  Serial.println("沒有找到 OLED（看手機網頁或序列埠）");
}

void oledTitle(const char *title, const char *tag) {
  oled.setFont(u8g2_font_6x10_tf);
  oled.drawBox(0, 0, 128, 11);
  oled.setDrawColor(0);
  oled.drawStr(2, 9, title);
  oled.drawStr(126 - oled.getStrWidth(tag), 9, tag);
  oled.setDrawColor(1);
}

const char *cmStr(int mm, char *buf, size_t n) {
  if (mm <= 0) snprintf(buf, n, "----");
  else snprintf(buf, n, "%d.%d", mm / 10, mm % 10);
  return buf;
}

// 掃描扇形：上排 5 個距離（cm，左→右），下面是 5 條射線（1 m 滿格；虛線＝沒回音）
void drawFan() {
  const int ox = 64, oy = 63, R = 40;
  oled.setFont(u8g2_font_5x7_tf);
  for (uint8_t k = 0; k < SCAN_N; k++) {
    uint8_t i = colIdx(k);
    int mm = scanMm[i];
    char s[8];
    if (mm == -2) snprintf(s, sizeof(s), "..");
    else if (mm < 0) snprintf(s, sizeof(s), "--");
    else snprintf(s, sizeof(s), "%d", (mm + 5) / 10);
    int cx = 13 + k * 26;
    oled.drawStr(cx - oled.getStrWidth(s) / 2, 20, s);
    if (i == scanIdx) oled.drawHLine(cx - 6, 22, 12);
    if (mm == -2) continue;
    float rad = (150 - 30 * k) * PI / 180.0f;
    if (mm < 0) {
      for (int q = 4; q <= R; q += 4) oled.drawPixel(ox + q * cosf(rad), oy - q * sinf(rad));
    } else {
      int r = min(mm, 1000) * R / 1000;
      int x = ox + r * cosf(rad), y = oy - r * sinf(rad);
      oled.drawLine(ox, oy, x, y);
      oled.drawBox(x - 1, y - 1, 3, 3);
    }
  }
}

void drawScreen() {
  if (!oledOk) return;
  char t[24], s[32], c[12];
  oled.clearBuffer();
  if (st == ST_COUNT) {
    unsigned long left = COUNTDOWN_MS - min(COUNTDOWN_MS, millis() - stMs);
    oledTitle("GET READY", "BOOT=cancel");
    oled.setFont(u8g2_font_logisoso32_tn);
    snprintf(s, sizeof(s), "%lu", (left + 999) / 1000);
    oled.drawStr(64 - oled.getStrWidth(s) / 2, 48, s);
    oled.setFont(u8g2_font_6x10_tf);
    oled.drawStr(0, 63, "hands off the car");
    oled.sendBuffer();
    return;
  }
  if (st >= ST_SCAN) {     // 掃描、倒車、轉向、量前方、困住：畫掃描扇形
    const char *sd = side > 0 ? "<LEFT" : side < 0 ? "RIGHT>" : "STRAIGHT";
    if (st == ST_SCAN)         { snprintf(t, sizeof(t), "SCAN %u/%u", scans + 1, MAX_SCANS); oledTitle(t, "BOOT=STOP"); }
    else if (st == ST_BACK)    { snprintf(t, sizeof(t), "BACK %u/%u", cycles + 1, MAX_CYCLES); oledTitle(t, sd); }
    else if (st == ST_TURN)    { snprintf(t, sizeof(t), "TURN %u/%u", cycles + 1, MAX_CYCLES); oledTitle(t, sd); }
    else if (st == ST_CHECK)   { oledTitle("CHECK FRONT", sd); }
    else                       { oledTitle("TRAPPED!", "BOOT=reset"); }
    drawFan();
    oled.sendBuffer();
    return;
  }
  snprintf(t, sizeof(t), "ok %u/%u", okCount(), histLen);
  oledTitle(st == ST_RUN ? "RUNNING" : st == ST_SETTLE ? "STOPPING" : "4 SCAN+TURN", t);
  oled.setFont(u8g2_font_logisoso20_tn);
  cmStr(dMm, c, sizeof(c));
  oled.drawStr(0, 37, c);
  int w = oled.getStrWidth(c);
  oled.setFont(u8g2_font_6x10_tf);
  oled.drawStr(w + 3, 37, "cm");
  if (st == ST_RUN) {
    snprintf(s, sizeof(s), "%lus avoid %u BOOT=STOP", (millis() - runStartMs) / 1000, runAvoid);
  } else {
    snprintf(s, sizeof(s), "stop%d clr%d trap%d", stopCm, clearCm, trapCm);
  }
  oled.drawStr(0, 50, s);
  oled.drawStr(0, 63, msg);
  oled.sendBuffer();
}

void oledTick() {
  unsigned long gap = (st == ST_RUN || st == ST_TURN) ? 200 : 100;   // 跑的時候少畫一點，測距反應比較快
  if (!oledOk || millis() - oledLastMs < gap) return;
  oledLastMs = millis();
  drawScreen();
}

// ---------- 馬達與伺服 ----------
int8_t curDir = 0;
int turretAt = -1;             // 轉台目前的邏輯角度（-1＝剛開機不知道）
uint8_t motorTarget = 0;       // 目標 PWM
int motorApplied = 0;          // 目前實際輸出的 PWM（軟起步慢慢加上去）
unsigned long rampMs = 0;

void motorStop() {
  ledcWrite(PIN_PWM1, 0);      // PWM＝0：馬達斷電滑行
  digitalWrite(PIN_DIR1, LOW); // TB6612：AIN1＝AIN2＝LOW 才是斷電滑行（PWM 0 而 AIN 一高一低會變短路煞車）
  digitalWrite(PIN_AIN2, LOW);
  motorTarget = 0;
  motorApplied = 0;
  curDir = 0;
}

// 0.6 版直接給 255：TT 馬達起步／倒轉的瞬間電流把電池電壓拉低，ESP32 低電壓重開機（OLED 熄掉）
// → 從起步速度開始，每 RAMP_GAP_MS 加 RAMP_STEP，約 0.3 秒加到目標速度
void motorRun(int8_t dir, uint8_t spd) {
  if (curDir != 0 && dir != curDir) { motorStop(); delay(150); }
  bool fwd = (dir > 0) != motorRev;
  uint8_t in1 = fwd ? FORWARD_DIR : !FORWARD_DIR;
  digitalWrite(PIN_DIR1, in1);
  digitalWrite(PIN_AIN2, !in1);
  curDir = dir;
  motorTarget = spd;
  if (motorApplied >= spd) {                 // 減速：馬上降
    motorApplied = spd;
  } else if (motorApplied == 0) {            // 從停止起步：先給起步速度
    motorApplied = min<int>(spd, minSpd);
    rampMs = millis();
  }
  ledcWrite(PIN_PWM1, motorApplied);
}

void motorTick() {
  if (motorApplied >= motorTarget || millis() - rampMs < RAMP_GAP_MS) return;
  rampMs = millis();
  motorApplied = min<int>(motorTarget, motorApplied + RAMP_STEP);
  ledcWrite(PIN_PWM1, motorApplied);
}

// 2.0 版：待機保持行動電源 B 開著。直接寫腳位（不經 motorRun 的軟起步），前進、倒車輪流給
bool kaOn = false;
int8_t kaDir = 1;
unsigned long kaLastMs = 0;
uint32_t kaCount = 0;

void kaEnd() {
  if (!kaOn) return;
  ledcWrite(PIN_PWM1, 0);
  digitalWrite(PIN_DIR1, LOW);
  digitalWrite(PIN_AIN2, LOW);
  kaOn = false;
  kaDir = -kaDir;
  kaLastMs = millis();
}

void keepAliveTick(bool idle) {
  if (!idle || kaPwm <= 0) { kaEnd(); if (!idle) kaLastMs = millis(); return; }
  unsigned long now = millis();
  if (kaOn) { if (now - kaLastMs >= (unsigned long)kaMs) kaEnd(); return; }
  if (now - kaLastMs < KA_EVERY_MS) return;
  bool fwd = (kaDir > 0) != motorRev;
  uint8_t in1 = fwd ? FORWARD_DIR : !FORWARD_DIR;
  digitalWrite(PIN_DIR1, in1);
  digitalWrite(PIN_AIN2, !in1);
  ledcWrite(PIN_PWM1, kaPwm);
  kaOn = true;
  kaLastMs = now;
  kaCount++;
}

void servoWrite10(uint8_t pin, int deg10) {
  uint32_t us = map(constrain(deg10, 0, 1800), 0, 1800, SERVO_MIN_US, SERVO_MAX_US);
  ledcWrite(pin, us * ((1UL << SERVO_BITS) - 1) / 20000UL);
}

// ---------- 轉台平滑移動 ----------
// 0.7 版以前直接把目標角度寫給伺服，MG90S 全速甩過去（約 0.1 秒轉 60°）會抖、停下時晃。
// 0.8 版：從目前角度到目標角度用 smoothstep 曲線（慢起步 → 中段快 → 慢慢停）每 TURRET_TICK_MS 更新一次，
// 平均轉速 TURRET_DPS；轉完再等 TURRET_SETTLE_MS 才量距離。
// 0.9 版：轉到位、停穩後停止送脈波（伺服放鬆、不再出力撐住），要轉時再送。
//   0.8 版實測掃描中（馬達沒轉）也電壓不足重開機：兩顆伺服＋ESP32＋馬達都吃麵包板電源模組，
//   伺服一直出力撐住加上 Wi-Fi 發射的尖峰，5 V 撐不住。
int turretFrom10 = -1, turretGoal10 = -1, turretPos10 = -1;   // 伺服角度（0.1°）
unsigned long turretT0 = 0, turretDur = 0, turretLastMs = 0;
bool turretLimp = false;                      // true＝已停止送脈波

unsigned long turretTo(int a) {
  int goal = constrain(sonarCenter + (a - 90), TURRET_MIN, TURRET_MAX) * 10;
  turretAt = a;
  if (turretPos10 < 0) {                      // 剛開機：不知道舵臂在哪，只能直接寫
    turretFrom10 = turretGoal10 = turretPos10 = goal;
    turretT0 = millis();
    turretDur = 0;
    turretLimp = false;
    servoWrite10(PIN_TURRET, goal);
    return 400;
  }
  if (goal == turretGoal10) {                 // 目標沒變：還在轉就回傳剩下的時間
    unsigned long done = millis() - turretT0;
    return done >= turretDur ? 0 : turretDur - done + TURRET_SETTLE_MS;
  }
  turretFrom10 = turretPos10;
  turretGoal10 = goal;
  turretT0 = millis();
  turretDur = (unsigned long)abs(goal - turretFrom10) * 100UL / TURRET_DPS;   // 0.1° ÷ (°/s) → ms
  turretLastMs = 0;
  turretLimp = false;
  return turretDur + TURRET_SETTLE_MS;
}

void turretTick() {
  if (turretPos10 < 0) return;
  unsigned long now = millis();
  // 到位了：停穩後放鬆。只有掃描中（放鬆再出力舵臂會頓一下）和直走中（震動可能讓轉台偏掉、看錯方向）出力撐住。
  // 1.2 版除了待機都撐住，實測電壓不足重開變多（倒車、轉向時也撐著），1.3 改成只在這兩個狀態撐住
  bool idle = st == ST_IDLE || st == ST_TRAPPED;
  bool hold = st == ST_SCAN || st == ST_RUN || (idle && svMode >= 1);   // 2.1 版：待機也可以鎖住
  if (turretPos10 == turretGoal10) {
    if (idle && svMode == 2 && now - turretT0 > turretDur + SV_SWAY_PAUSE_MS) {   // 2.1 版：待機小擺，讓 B 一直有負載
      turretTo(turretAt > 90 ? 90 - SV_SWAY_DEG : 90 + SV_SWAY_DEG);
      return;
    }
    if (st == ST_RUN) {                         // 1.5 版：直走中到一邊就往另一邊擺
      turretTo(turretAt > 90 ? 90 - SWAY_DEG : 90 + SWAY_DEG);
      return;
    }
    if (turretLimp) {
      if (hold) { servoWrite10(PIN_TURRET, turretPos10); turretLimp = false; }
    } else if (!hold && now - turretT0 > turretDur + TURRET_SETTLE_MS + SERVO_HOLD_MS) {
      ledcWrite(PIN_TURRET, 0);
      turretLimp = true;
    }
    return;
  }
  if (now - turretLastMs < TURRET_TICK_MS) return;
  turretLastMs = now;
  unsigned long t = now - turretT0;
  if (t >= turretDur) {
    turretPos10 = turretGoal10;
  } else {
    float x = (float)t / turretDur;
    float e = x * x * x * (x * (x * 6.0f - 15.0f) + 10.0f);   // smootherstep：頭尾速度、加速度都是 0（比 1.0 版的 smoothstep 起停更柔）
    turretPos10 = turretFrom10 + (int)lroundf((turretGoal10 - turretFrom10) * e);
  }
  servoWrite10(PIN_TURRET, turretPos10);
}

// ---------- 方向盤：車子停著時放鬆 ----------
unsigned long steerMs = 0;
bool steerLimp = false;
int steerLast10 = 900;

void steerWrite(int deg10) {
  servoWrite10(PIN_STEER, deg10);
  steerLast10 = deg10;
  steerMs = millis();
  steerLimp = false;
}

void steerTick() {
  bool holdIdle = svMode >= 1 && (st == ST_IDLE || st == ST_TRAPPED);   // 2.1 版：待機也可以鎖住
  if (steerLimp) { if (holdIdle) steerWrite(steerLast10); return; }
  if (holdIdle || millis() - steerMs < STEER_HOLD_MS) return;
  if (st == ST_RUN || st == ST_BACK || st == ST_TURN) return;   // 車子在動：方向盤要出力撐住
  ledcWrite(PIN_STEER, 0);
  steerLimp = true;
}

// ---------- 狀態切換 ----------
void startCountdown() {
  if (st != ST_IDLE) return;
  kaEnd();
  turretTo(90);                                 // 2.1 版：待機小擺停在 ±3°，出發前回正
  resumeRun = false;
  rtcRunFlag = RUN_FLAG;                        // 從這裡開始，電壓不足重開機就自動接著跑
  rtcRunUsedMs = 0;
  rtcRunAvoid = 0;
  rtcAutoRestarts = 0;
  st = ST_COUNT;
  stMs = millis();
  oledLastMs = 0;
  setMsg("countdown 3 s", "倒數 3 秒後出發（再按一次取消）");
}

// 中止（急停、跑滿時間、困住後按 BOOT）：馬上停車、方向盤和轉台回正
void abortRun(const char *en, const char *zh) {
  motorStop();
  steerWrite(steerCenter);
  turretTo(90);
  scanIdx = -1;
  rtcRunFlag = 0;                               // 正常停下（急停、跑滿時間、取消）：重開機不再自動跑
  resumeRun = false;
  if (st == ST_IDLE) return;
  epEnd(3);
  st = ST_IDLE;
  oledLastMs = 0;
  setMsg(en, zh);
}

void beginRun(int mm) {
  steerWrite(steerCenter);
  turretTo(90);
  st = ST_RUN;
  stMs = millis();
  prevMm = mm;
  prevMs = stMs;
  vEst = DEF_V_MM_S;
  nearCnt = 0;
  slowed = false;
  trigMm = -1;
  stuckRefMm = -1;
  stuckRefMs = 0;
  motorRun(1, runSpd);
  oledLastMs = 0;
}

void stopNow(int mm) {
  motorStop();
  turretTo(90);                                 // 1.5 版：直走時轉台在擺，停車後回正前方再量
  trigMm = mm;
  st = ST_SETTLE;
  stMs = millis();
  oledLastMs = 0;
}

void enterScan() {
  motorStop();
  steerWrite(steerCenter);
  for (uint8_t i = 0; i < SCAN_N; i++) scanMm[i] = -2;
  st = ST_SCAN;
  stMs = millis();
  oledLastMs = 0;
}

// 倒車：方向盤打「反邊」（要往左轉開 → 打右），side＝0 直線倒車
void startBack() {
  motorStop();
  steerWrite(side > 0 ? steerRight() : side < 0 ? steerLeft() : steerCenter);
  turretTo(90);
  st = ST_BACK;
  stMs = millis();
  motorPhase = false;
  oledLastMs = 0;
}

// 前進：方向盤打「正邊」
void startTurn() {
  motorStop();
  steerWrite(side > 0 ? steerLeft() : steerRight());
  st = ST_TURN;
  stMs = millis();
  motorPhase = false;
  prevMm = -1;
  oledLastMs = 0;
}

void goTrapped() {
  motorStop();
  steerWrite(steerCenter);
  turretTo(90);
  rtcRunFlag = 0;
  epEnd(2);
  st = ST_TRAPPED;
  oledLastMs = 0;
  setMsg("TRAPPED  BOOT=reset", "困住了：5 個方向都太近，重掃 3 次仍轉不開。把車子移開後按 BOOT 回待機");
}

// ---------- 無線更新與網頁 ----------
WebServer        server(80);
HTTPUpdateServer httpUpdater;
bool netOn = false;
bool updating = false;
unsigned long otaLastMs = 0;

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
  oled.sendBuffer();
}

void otaProgress(size_t done, size_t total) {
  static int shownPct = -1;
  if (!updating) {
    updating = true;
    shownPct = -1;
    motorStop();
    steerWrite(steerCenter);
    st = ST_IDLE;
    Serial.println("開始無線更新：停車");
  }
  otaLastMs = millis();
  int pct = total ? done * 100 / total : 0;
  if (pct >= shownPct + 2 || (pct == 100 && shownPct != 100)) {
    shownPct = pct;
    oledProgress(pct);
  }
}

const char PAGE[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="zh-Hant">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">
<title>停車掃描＋倒車換向</title>
<style>
  :root { --bg:#0b1220; --panel:#131f2e; --line:#26364a; --fg:#e2e8f0; --muted:#94a3b8; --accent:#3b82f6; --red:#ef4444; --green:#22c55e; --amber:#f59e0b; }
  * { box-sizing:border-box; }
  body { margin:0; background:var(--bg); color:var(--fg); font-family:system-ui,-apple-system,"Noto Sans TC","Microsoft JhengHei",sans-serif; padding:12px 16px; max-width:640px; }
  header { display:flex; flex-wrap:wrap; gap:8px; align-items:center; margin-bottom:10px; }
  header b { font-size:18px; }
  .pill { padding:3px 10px; border-radius:999px; border:1px solid var(--line); background:var(--panel); color:var(--muted); font-size:13px; }
  .pill.ok { color:#86efac; border-color:rgba(34,197,94,.5); }
  .pill.bad { color:#fca5a5; border-color:rgba(239,68,68,.5); }
  .sp { flex:1; }
  a { color:#93c5fd; }
  .card { background:var(--panel); border:1px solid var(--line); border-radius:14px; padding:12px; margin-bottom:12px; }
  .top { display:flex; gap:12px; align-items:baseline; flex-wrap:wrap; }
  #dist { font-size:40px; font-weight:800; font-variant-numeric:tabular-nums; }
  #state { font-size:16px; }
  #msg { color:var(--amber); min-height:22px; }
  canvas { width:100%; max-width:420px; display:block; margin:4px auto 0; }
  .btns { display:grid; grid-template-columns:1fr 1fr; gap:10px; }
  button { font:inherit; color:var(--fg); background:var(--panel); border:1px solid var(--line); border-radius:12px; padding:14px 0; font-size:18px; font-weight:700; }
  #go { background:var(--accent); border-color:var(--accent); }
  #stop { background:var(--red); border-color:var(--red); }
  label { display:flex; align-items:center; gap:8px; margin:6px 0; flex-wrap:wrap; }
  input[type=range] { flex:1; min-width:140px; }
  input[type=number] { width:76px; font:inherit; background:var(--bg); color:var(--fg); border:1px solid var(--line); border-radius:8px; padding:4px 6px; }
  .grid { display:grid; grid-template-columns:repeat(auto-fill,minmax(180px,1fr)); gap:0 12px; }
  .small { padding:6px 12px; font-size:14px; font-weight:600; white-space:nowrap; }
  .row { display:flex; gap:8px; margin-top:6px; flex-wrap:wrap; }
  .tw { overflow-x:auto; }
  table { width:100%; border-collapse:collapse; font-size:14px; font-variant-numeric:tabular-nums; }
  th, td { padding:5px 6px; text-align:right; border-bottom:1px solid var(--line); white-space:nowrap; }
  th { color:var(--muted); font-weight:600; }
  td.ok { color:#86efac; } td.ng { color:#fca5a5; } td.mu { color:var(--muted); }
  .muted { color:var(--muted); font-size:13px; }
</style>
</head>
<body>
<header><b id="name">停車掃描＋倒車換向</b><span class="pill" id="conn">連線中…</span><span class="pill bad" id="bo" style="display:none"></span><span class="sp"></span><span class="pill" id="ver"></span><a class="pill" href="/update">更新程式</a></header>
<div class="card">
  <div class="top"><div><div class="muted">前方距離</div><div id="dist">--</div></div><div class="sp"></div><div id="timer" class="muted"></div></div>
  <div id="state">--</div>
  <div id="msg"></div>
  <canvas id="fan" width="420" height="230"></canvas>
  <div class="muted" style="text-align:center">最近一次停車掃描（cm；紅＝小於停車距離、橘＝小於淨空距離、綠＝空；虛線＝沒回音）</div>
</div>
<div class="btns"><button id="go" type="button">開始</button><button id="stop" type="button">急停</button></div>
<div class="card" style="margin-top:12px">
  <label>速度 <input type="range" id="spd" min="0" max="255"><b id="spdv"></b></label>
  <div class="grid">
    <label>停車距離 <input type="number" id="stopcm" min="15" max="60"> cm</label>
    <label>淨空距離 <input type="number" id="clr" min="30" max="150"> cm</label>
    <label>困住距離 <input type="number" id="trap" min="15" max="60"> cm</label>
    <label>倒車時間 <input type="number" id="bk" min="0.3" max="3" step="0.1"> 秒</label>
    <label>轉向前進 <input type="number" id="tn" min="0.3" max="4" step="0.1"> 秒</label>
    <label>一趟最多 <input type="number" id="rs" min="0" max="3600" step="10"> 秒（0＝不限）</label>
    <label>保持 B 開著 PWM <input type="number" id="ka" min="0" max="120" step="5">（0＝關）</label>
    <label>每次 <input type="number" id="kams" min="100" max="2000" step="100"> 毫秒</label>
    <label>待機伺服 <select id="sv" style="font:inherit;background:var(--bg);color:var(--fg);border:1px solid var(--line);border-radius:8px;padding:4px 6px"><option value="0">放鬆</option><option value="1">鎖住</option><option value="2">鎖住＋轉台小擺</option></select></label>
  </div>
  <div class="row"><button class="small" id="apply" type="button">套用</button><button class="small" id="save" type="button">存進車子</button><button class="small" id="rcoast" type="button">重設滑行補償</button></div>
  <p class="muted">倒車時間、轉向前進時間決定車頭一次轉多少：轉不夠就加長，倒車會撞到後面就縮短。跑的時候不能改。</p>
  <p class="muted">保持 B 開著：待機時每 8 秒給馬達一下小電流（前進、倒車輪流），行動電源 B 才不會自己關機。輪子會動就調小；B 還是會關就把 PWM 或毫秒調大。待機伺服：鎖住＝方向盤和轉台一直出力；小擺＝轉台在正前方 ±3° 慢慢來回擺，伺服持續吃電（B 要一直有負載才不關時用）。<span id="kan"></span></p>
</div>
<div class="card">
  <div style="display:flex;align-items:baseline"><b>最近 10 次停車換向</b><span class="sp"></span><span id="okc" class="muted"></span></div>
  <div class="tw"><table><thead><tr><th>#</th><th>停在</th><th>左外</th><th>左</th><th>前</th><th>右</th><th>右外</th><th>選</th><th>迴轉</th><th>掃描</th><th>結果</th></tr></thead><tbody id="rows"></tbody></table></div>
  <p class="muted">距離單位 cm（左外／右外＝斜 60°，左／右＝斜 30°）；迴轉＝倒車＋轉向前進幾回；轉開＝前方超過淨空距離、回正繼續直走。</p>
</div>
<p class="muted">第一次先把車子架高（輪子離地）試：倒車時方向盤要打「反邊」、前進時打「正邊」，急停有效。空白鍵＝急停。</p>
<script>
(function () {
  "use strict";
  var $ = function (id) { return document.getElementById(id); };
  var fails = 0, edited = false;
  var ST = { idle: "待機", count: "倒數中…", run: "直走中", settle: "停車中，等停穩", scan: "停車掃描中", back: "倒車中", turn: "轉向前進中", check: "量前方夠不夠空", trapped: "困住了（按 BOOT 或急停回待機）" };
  var SIDE = { "1": "左", "-1": "右", "0": "直退" };
  var RES = ["", "轉開", "困住", "中斷"];
  var cv = $("fan"), ctx = cv.getContext("2d");
  function conn(t, c) { var e = $("conn"); e.textContent = t; e.className = "pill" + (c ? " " + c : ""); }
  function cm(mm) { return mm > 0 ? (mm / 10).toFixed(1) : "--"; }
  function cm0(mm) { return mm > 0 ? (mm / 10).toFixed(0) : (mm === -1 ? "無" : ""); }
  function col(mm, j) { return mm < j.stop * 10 ? "#ef4444" : mm < j.clr * 10 ? "#f59e0b" : "#22c55e"; }
  function req(u) { return fetch(u, { cache: "no-store" }).then(function (r) { return r.json(); }).then(show); }
  function drawFan(j) {
    var W = cv.width, H = cv.height, ox = W / 2, oy = H - 14, R = H - 44, FULL = 1500;
    ctx.clearRect(0, 0, W, H);
    ctx.font = "13px system-ui, sans-serif"; ctx.textAlign = "center"; ctx.lineWidth = 1;
    [[j.stop * 10, "#ef4444"], [j.clr * 10, "#22c55e"], [1000, "#334155"]].forEach(function (a) {
      ctx.strokeStyle = a[1]; ctx.setLineDash([4, 4]);
      ctx.beginPath(); ctx.arc(ox, oy, a[0] / FULL * R, Math.PI, 2 * Math.PI); ctx.stroke();
    });
    ctx.setLineDash([]);
    ctx.fillStyle = "#94a3b8"; ctx.fillText("左", 12, oy + 4); ctx.fillText("右", W - 12, oy + 4);
    ctx.fillText("1 m", ox + 1000 / FULL * R - 14, oy + 12);
    for (var k = 0; k < 5; k++) {
      var mm = j.scan[k];
      if (mm === -2) continue;
      var a = (150 - 30 * k) * Math.PI / 180, r = mm > 0 ? Math.min(mm, FULL) / FULL * R : R;
      var c = mm > 0 ? col(mm, j) : "#64748b";
      ctx.strokeStyle = c; ctx.lineWidth = k === j.si ? 4 : 2;
      ctx.setLineDash(mm > 0 ? [] : [5, 5]);
      ctx.beginPath(); ctx.moveTo(ox, oy); ctx.lineTo(ox + r * Math.cos(a), oy - r * Math.sin(a)); ctx.stroke();
      ctx.setLineDash([]); ctx.lineWidth = 1;
      ctx.fillStyle = c;
      var lx = ox + (r + 16) * Math.cos(a), ly = oy - (r + 16) * Math.sin(a);
      ctx.fillText(mm > 0 ? (mm / 10).toFixed(0) : "無回音", Math.max(26, Math.min(W - 26, lx)), Math.max(14, ly + 4));
    }
    ctx.fillStyle = "#3b82f6"; ctx.fillRect(ox - 9, oy - 2, 18, 14);
    if (j.side !== 0 && ["back", "turn", "check"].indexOf(j.st) >= 0) {
      ctx.fillStyle = "#c4b5fd"; ctx.font = "bold 16px system-ui, sans-serif";
      ctx.fillText(j.side > 0 ? "← 往左轉開" : "往右轉開 →", ox, 18);
    }
  }
  function show(j) {
    fails = 0; conn("已連線", "ok");
    $("ver").textContent = "v" + j.v; $("name").textContent = j.n + " 停車掃描＋倒車換向";
    $("dist").textContent = cm(j.d) + " cm";
    $("bo").style.display = j.bo > 0 ? "" : "none";
    $("bo").textContent = "電壓不足重開機 " + j.bo + " 次" + (j.rr === 9 ? "（剛發生）" : "");
    var s = ST[j.st] || j.st;
    if (j.st === "count") s += " " + j.cd + " 秒";
    if (j.st === "back" || j.st === "turn") s += "（第 " + (j.cyc + 1) + " 回，往" + SIDE[j.side] + "）";
    if (j.st === "scan") s += "（第 " + (j.sc + 1) + " 次）";
    $("state").textContent = s;
    $("msg").textContent = j.msg;
    $("timer").textContent = j.st === "idle" || j.st === "count" || j.st === "trapped" ? "這趟轉開 " + j.ok + " 次" : j.t + (j.rs > 0 ? "／" + j.rs : "") + " 秒・轉開 " + j.ok + " 次";
    if (!edited) {
      $("spd").min = j.min; $("spd").value = j.spd; $("spdv").textContent = j.spd;
      $("stopcm").value = j.stop; $("clr").value = j.clr; $("trap").value = j.trap;
      $("bk").value = (j.bk / 1000).toFixed(1); $("tn").value = (j.tn / 1000).toFixed(1); $("rs").value = j.rs;
      $("ka").value = j.ka; $("kams").value = j.kams; $("sv").value = j.sv;
    }
    $("kan").textContent = j.ka > 0 ? "（開機後已給 " + j.kan + " 次）" : "（已關閉）";
    drawFan(j);
    var h = "", ok = 0;
    j.eps.forEach(function (r) {
      if (r[11] === 1) ok++;
      h += "<tr><td>" + r[0] + "</td><td>" + cm(r[2]) + "</td>";
      for (var k = 3; k < 8; k++) h += "<td>" + cm0(r[k]) + "</td>";
      h += "<td>" + SIDE[r[8]] + "</td><td>" + r[9] + "</td><td>" + r[10] + "</td><td class=" + (r[11] === 1 ? "ok" : r[11] === 2 ? "ng" : "mu") + ">" + RES[r[11]] + "</td></tr>";
    });
    $("rows").innerHTML = h || "<tr><td colspan=11 style='text-align:center' class=muted>還沒有紀錄</td></tr>";
    $("okc").textContent = j.eps.length ? "轉開 " + ok + "／" + j.eps.length : "";
  }
  function poll() {
    req("/status").catch(function () { if (++fails > 2) conn("沒有連線", "bad"); }).then(function () { setTimeout(poll, 300); });
  }
  function q() {
    return "spd=" + $("spd").value + "&stop=" + $("stopcm").value + "&clear=" + $("clr").value + "&trap=" + $("trap").value +
      "&back=" + Math.round($("bk").value * 1000) + "&turn=" + Math.round($("tn").value * 1000) + "&runs=" + $("rs").value +
      "&ka=" + $("ka").value + "&kams=" + $("kams").value + "&sv=" + $("sv").value;
  }
  $("go").addEventListener("click", function () { req("/go"); });
  $("stop").addEventListener("click", function () { req("/stop"); });
  $("spd").addEventListener("input", function () { edited = true; $("spdv").textContent = this.value; });
  ["stopcm", "clr", "trap", "bk", "tn", "rs", "ka", "kams", "sv"].forEach(function (id) { $(id).addEventListener(id === "sv" ? "change" : "input", function () { edited = true; }); });
  $("apply").addEventListener("click", function () { edited = false; req("/set?" + q()); });
  $("save").addEventListener("click", function () { edited = false; req("/set?" + q() + "&save=1"); });
  $("rcoast").addEventListener("click", function () { req("/set?coast=3"); });
  addEventListener("keydown", function (e) { if (e.code === "Space") { e.preventDefault(); req("/stop"); } });
  poll();
})();
</script>
</body>
</html>
)rawliteral";

void sendStatus() {
  String s;
  s.reserve(1500);
  s = "{\"n\":\"";
  for (const char *c = apSsid; *c; c++) if (*c != '"' && *c != '\\' && (uint8_t)*c >= 0x20) s += *c;
  unsigned long cd = st == ST_COUNT ? (COUNTDOWN_MS - min(COUNTDOWN_MS, millis() - stMs) + 999) / 1000 : 0;
  unsigned long t = (st >= ST_RUN && st != ST_TRAPPED) ? (millis() - runStartMs) / 1000 : 0;
  int si = scanIdx < 0 ? -1 : colIdx(scanIdx);   // colIdx 自己是自己的反函數
  s += "\",\"v\":\"" + String(FW_VERSION) + "\",\"st\":\"" + ST_NAME[st] + "\",\"cd\":" + String(cd) +
       ",\"t\":" + String(t) + ",\"rs\":" + String(runSec) +
       ",\"d\":" + String(dMm) + ",\"stop\":" + String(stopCm) + ",\"coast\":" + String(coastMm) +
       ",\"clr\":" + String(clearCm) + ",\"trap\":" + String(trapCm) + ",\"bk\":" + String(backMs) + ",\"tn\":" + String(turnMs) +
       ",\"spd\":" + String(runSpd) + ",\"min\":" + String(minSpd) + ",\"pwm\":" + String(ledcRead(PIN_PWM1)) +
       ",\"side\":" + String(side) + ",\"cyc\":" + String(cycles) + ",\"sc\":" + String(scans) + ",\"ok\":" + String(runAvoid) +
       ",\"si\":" + String(si) + ",\"rr\":" + String(resetReason) + ",\"bo\":" + String(rtcBrownouts) + ",\"ar\":" + String(rtcRunFlag == RUN_FLAG ? rtcAutoRestarts : 0) +
       ",\"up\":" + String(millis() / 1000) + ",\"ka\":" + String(kaPwm) + ",\"kams\":" + String(kaMs) + ",\"kan\":" + String(kaCount) + ",\"sv\":" + String(svMode) +
       ",\"pk\":[" + String(pkOk) + "," + String(pkHi) + "," + String(pkTo) + "," + String(pkRg) + "," + String(pkUs) + "," + String(digitalRead(PIN_ECHO)) + "]" +
       ",\"th\":" + String(trigHold ? 1 : 0) +
       ",\"scan\":[";
  for (uint8_t k = 0; k < SCAN_N; k++) { if (k) s += ','; s += String(scanMm[colIdx(k)]); }
  s += "],\"msg\":\"" + String(msgZh) + "\",\"eps\":[";
  // 最新的在最前面：[編號, 觸發mm, 停住mm, 左外, 左, 前, 右, 右外, 選邊, 迴轉, 掃描次數, 結果]
  for (uint8_t m = 0; m < histLen; m++) {
    const Ep &e = hist[histLen - 1 - m];
    if (m) s += ',';
    s += "[" + String(epCount - m) + "," + String(e.trig) + "," + String(e.fin);
    for (uint8_t k = 0; k < SCAN_N; k++) s += "," + String(e.d[colIdx(k)]);
    s += "," + String(e.side) + "," + String(e.cyc) + "," + String(e.scans) + "," + String(e.res) + "]";
  }
  s += "]}";
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", s);
}

void netBegin() {
  if (!WIFI_OTA) return;
  WiFi.mode(WIFI_AP);
  WiFi.softAP(apSsid, apPass, AP_CHANNEL);
  WiFi.setTxPower(WIFI_TX_POWER);
  WiFi.setSleep(false);
  ArduinoOTA.setHostname(apHost);
  ArduinoOTA.setPassword(OTA_PASS);
  ArduinoOTA.onEnd([]() { Serial.println("更新完成，重新開機"); });
  ArduinoOTA.onError([](ota_error_t e) { Serial.printf("無線更新失敗（錯誤 %u）\n", (unsigned)e); updating = false; });
  ArduinoOTA.begin();
  MDNS.addService("http", "tcp", 80);
  server.on("/", []() { server.sendHeader("Cache-Control", "no-store"); server.send_P(200, "text/html; charset=utf-8", PAGE, sizeof(PAGE) - 1); });
  server.on("/status", sendStatus);
  server.on("/trig", []() {       // 2.4 版：量線測試，/trig?on=1 讓 D22 常高（待機才行，5 分鐘自動關）
    bool on = server.arg("on") == "1" && st == ST_IDLE;
    trigHold = on;
    trigHoldMs = millis();
    if (on) digitalWrite(PIN_TRIG, HIGH); else digitalWrite(PIN_TRIG, LOW);
    sendStatus();
  });
  server.on("/go", []() { startCountdown(); sendStatus(); });
  server.on("/stop", []() {
    if (st == ST_IDLE) motorStop();
    else abortRun(st == ST_TRAPPED ? "reset" : "STOP (phone)", st == ST_TRAPPED ? "回待機" : "手機急停");
    sendStatus();
  });
  server.on("/set", []() {
    if (st == ST_IDLE) {          // 跑的時候不改
      if (server.hasArg("spd"))   runSpd  = constrain(server.arg("spd").toInt(), (int)minSpd, 255);
      if (server.hasArg("stop"))  stopCm  = constrain(server.arg("stop").toInt(), 15, 60);
      if (server.hasArg("clear")) clearCm = constrain(server.arg("clear").toInt(), 30, 150);
      if (server.hasArg("trap"))  trapCm  = constrain(server.arg("trap").toInt(), 15, 60);
      if (server.hasArg("back"))  backMs  = constrain(server.arg("back").toInt(), 300, 3000);
      if (server.hasArg("turn"))  turnMs  = constrain(server.arg("turn").toInt(), 300, 4000);
      if (server.hasArg("runs"))  { int r = server.arg("runs").toInt(); runSec = r <= 0 ? 0 : constrain(r, 10, 3600); }
      if (server.hasArg("coast")) coastMm = constrain(server.arg("coast").toInt() * 10, 0, 200);
      if (server.hasArg("ka"))    kaPwm   = constrain(server.arg("ka").toInt(), 0, 120);
      if (server.hasArg("kams"))  kaMs    = constrain(server.arg("kams").toInt(), 100, 2000);
      if (server.hasArg("sv"))    svMode  = constrain(server.arg("sv").toInt(), 0, 2);
      if (server.hasArg("save")) { cfgSave(); setMsg("saved", "已存進車子（NVS）"); }
      else setMsg("set", "已套用（沒有存，關電後還原）");
    } else {
      setMsg("busy", "跑的時候不能改設定");
    }
    sendStatus();
  });
  httpUpdater.setup(&server, "/update", OTA_USER, OTA_PASS);
  Update.onProgress(otaProgress);
  server.begin();
  netOn = true;
  Serial.printf("Wi-Fi 熱點 %s（密碼 %s）：控制頁 http://192.168.4.1；無線更新 /update（帳號 %s）\n", apSsid, apPass, OTA_USER);
}

void netPoll() {
  if (!netOn) return;
  server.handleClient();
  ArduinoOTA.handle();
  if (updating && millis() - otaLastMs > OTA_STALL_MS) {
    Serial.println("更新中斷，重新開機回到原本的程式");
    delay(200);
    ESP.restart();
  }
}

// ---------- BOOT 鍵、序列埠 ----------
void buttonPoll() {
  static bool down = false;
  static unsigned long edgeMs = 0;
  bool now = digitalRead(PIN_BOOT) == LOW;
  if (now != down && millis() - edgeMs > 30) {
    edgeMs = millis();
    down = now;
    if (down) {                          // 按下就反應（急停要快）
      if (st == ST_IDLE) startCountdown();
      else if (st == ST_COUNT) abortRun("cancelled", "取消出發");
      else if (st == ST_TRAPPED) abortRun("reset", "回待機");
      else abortRun("STOP (BOOT)", "BOOT 急停");
    }
  }
}

void printCfg() {
  Serial.printf("@cfg {\"fw\":\"%s\",\"stage\":4,\"stop\":%d,\"clear\":%d,\"trap\":%d,\"back\":%d,\"turn\":%d,\"runs\":%d,\"spd\":%d,\"coast\":%d,"
                "\"minSpd\":%u,\"gear1\":%u,\"motorRev\":%d,\"center\":%d,\"left\":%d,\"right\":%d,\"sonarC\":%d,\"sonarDir\":%d,\"ka\":%d,\"kams\":%d,\"sv\":%d}\n",
                FW_VERSION, stopCm, clearCm, trapCm, backMs, turnMs, runSec, runSpd, coastMm,
                minSpd, gear1, motorRev ? 1 : 0, steerCenter, steerLeftLim, steerRightLim, sonarCenter, sonarDir, kaPwm, kaMs, svMode);
}

// 檢查範圍並設定；回傳 false＝超出範圍
bool setRange(int &var, int v, int lo, int hi, const char *name) {
  if (v < lo || v > hi) { Serial.printf("@err %s %d-%d\n", name, lo, hi); return false; }
  var = v;
  return true;
}

void handleCommand(char *line) {
  char *cmd = strtok(line, " ");
  char *a1 = strtok(nullptr, " ");
  char *a2 = strtok(nullptr, " ");
  if (!cmd) return;
  if (!strcmp(cmd, "@get")) {
    printCfg();
  } else if (!strcmp(cmd, "@go")) {
    startCountdown();
    Serial.println("@ok go");
  } else if (!strcmp(cmd, "@stop")) {
    abortRun("STOP (serial)", "序列埠急停");
    Serial.println("@ok stop");
  } else if (!strcmp(cmd, "@set") && a1 && a2) {
    if (st != ST_IDLE) { Serial.println("@err busy"); return; }
    int v = atoi(a2);
    bool ok;
    if (!strcmp(a1, "stop"))       ok = setRange(stopCm, v, 15, 60, "stop");
    else if (!strcmp(a1, "clear")) ok = setRange(clearCm, v, 30, 150, "clear");
    else if (!strcmp(a1, "trap"))  ok = setRange(trapCm, v, 15, 60, "trap");
    else if (!strcmp(a1, "back"))  ok = setRange(backMs, v, 300, 3000, "back");
    else if (!strcmp(a1, "turn"))  ok = setRange(turnMs, v, 300, 4000, "turn");
    else if (!strcmp(a1, "runs"))  ok = v == 0 ? (runSec = 0, true) : setRange(runSec, v, 10, 3600, "runs");
    else if (!strcmp(a1, "spd"))   ok = setRange(runSpd, v, minSpd, 255, "spd");
    else if (!strcmp(a1, "ka"))    ok = setRange(kaPwm, v, 0, 120, "ka");
    else if (!strcmp(a1, "kams"))  ok = setRange(kaMs, v, 100, 2000, "kams");
    else if (!strcmp(a1, "sv"))    ok = setRange(svMode, v, 0, 2, "sv");
    else if (!strcmp(a1, "coast")) { ok = v >= 0 && v <= 20; if (ok) coastMm = v * 10; else Serial.println("@err coast 0-20"); }
    else if (!strcmp(a1, "sonarC")) {
      ok = setRange(sonarCenter, v, 60, 120, "sonarC");
      if (ok) turretTo(90);
    } else if (!strcmp(a1, "sonarDir")) {
      ok = v == 1 || v == -1;
      if (ok) sonarDir = v; else Serial.println("@err sonarDir 1/-1");
    } else {
      Serial.printf("@err %s unknown key\n", a1);
      return;
    }
    if (ok) Serial.printf("@ok %s %d（@save 才會存）\n", a1, v);
  } else if (!strcmp(cmd, "@save")) {
    cfgSave();
    Serial.println("@ok save");
  } else {
    Serial.printf("@err %s unknown command\n", cmd);
  }
}

void serialPoll() {
  static char buf[64];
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

void waitMs(unsigned long ms) {
  unsigned long t0 = millis();
  do {
    netPoll();
    if (updating) return;
    motorTick();
    turretTick();
    steerTick();
    buttonPoll();
    serialPoll();
    oledTick();
    delay(1);
  } while (millis() - t0 < ms);
}

// ---------- HC-SR04 ----------
unsigned long lastPingMs = 0;
// 2.4 版：超音波診斷計數（/status 的 pk）。GimBo 實測一直沒回音，要分出是哪一種沒回音：
// hi＝量之前 Echo 就卡在高電位（模組沒電、Echo 線斷被轉換板上拉、或山寨模組卡死）
// to＝送了 Trig 但 Echo 一直沒拉高（Trig 沒送到、模組沒電或壞了）
// rg＝有脈衝但超出 2～400 cm；ok＝正常
//（變數宣告在檔案前面 FW_VERSION 旁，因為 sendStatus 在這之前）

int pingMm() {
  unsigned long gap = millis() - lastPingMs;
  if (gap < PING_GAP_MS) waitMs(PING_GAP_MS - gap);
  lastPingMs = millis();
  // 2.4 版：量線測試。/trig?on=1 讓 D22 一直輸出高電位（只在待機時），用電錶量轉換板 HV 側 Trig 有沒有 5V。
  // 5 分鐘自動關，出發或 /trig?on=0 也會關
  if (trigHold && (st != ST_IDLE || millis() - trigHoldMs > 300000UL)) trigHold = false;
  if (trigHold) { digitalWrite(PIN_TRIG, HIGH); return -1; }
  if (digitalRead(PIN_ECHO) == HIGH) { pkHi++; return -1; }
  digitalWrite(PIN_TRIG, LOW);
  delayMicroseconds(4);
  digitalWrite(PIN_TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(PIN_TRIG, LOW);
  unsigned long us = pulseIn(PIN_ECHO, HIGH, ECHO_TIMEOUT_US);
  pkUs = us;
  if (!us) { pkTo++; return -1; }
  int mm = (int)(us * SOUND_MPS / 2000UL);
  if (mm < MIN_MM || mm > MAX_MM) { pkRg++; return -1; }
  pkOk++;
  return mm;
}

int medianInt(int *v, uint8_t n) {
  for (uint8_t i = 1; i < n; i++)
    for (uint8_t j = i; j > 0 && v[j - 1] > v[j]; j--) { int t = v[j]; v[j] = v[j - 1]; v[j - 1] = t; }
  return v[n / 2];
}

// 量 n 次（最多 5）取中位數；有效次數不到一半回傳 -1（沒回音）
int measureMinMm = -1;         // 上一次 measureN 裡最近的有效讀數（沒有就 -1）

int measureN(uint8_t n) {
  int v[5];
  uint8_t k = 0;
  n = min<uint8_t>(n, 5);
  measureMinMm = -1;
  for (uint8_t i = 0; i < n; i++) {
    int mm = pingMm();
    if (updating) return -1;
    if (mm > 0) {
      v[k++] = mm;
      if (measureMinMm < 0 || mm < measureMinMm) measureMinMm = mm;
    }
  }
  return k >= (n + 1) / 2 ? medianInt(v, k) : -1;
}

// 停車掃描：5 個角度各量 3 次取中位數。中途被急停 → 回傳 false
bool doScan() {
  for (uint8_t i = 0; i < SCAN_N; i++) {
    scanIdx = i;
    oledLastMs = 0;
    waitMs(turretTo(SCAN_ANG[i]));
    if (updating || st != ST_SCAN) return false;
    scanMm[i] = measureN(3);
    if (updating || st != ST_SCAN) return false;
  }
  scanIdx = -1;
  waitMs(turretTo(90));
  if (updating || st != ST_SCAN) return false;
  // 1.2 版：轉台回到正前方後再量一次。掃描時 90° 是從右邊（60°）轉過來量的，直走時是從左邊（150°）轉回來，
  // 齒輪背隙讓兩個方向差 1～3°；1.1 實測左前方有東西時，掃描量到 118 cm、直走時量到 22 cm，停停走走循環 4 次
  scanFrontNow = measureN(3);
  return !updating && st == ST_SCAN;
}

// 掃描完：決定往哪邊轉開
void decide() {
  scans++;
  for (uint8_t i = 0; i < SCAN_N; i++) cur.d[i] = scanMm[i];
  long leftScore = 0, rightScore = 0;
  bool trapped = true;
  for (uint8_t i = 0; i < SCAN_N; i++) {
    int e = scanMm[i] > 0 ? scanMm[i] : NOECHO_MM;
    if (e >= trapCm * 10) trapped = false;
    if (SCAN_ANG[i] == 90) continue;
    if (isLeft(SCAN_ANG[i])) leftScore += e; else rightScore += e;
  }
  char zh[96], a[8], b[8];
  // 正前方真的空了（障礙物移走了）→ 直接走。1.3 版：左右斜 30°（60°、120°）也要大於困住距離，
  // 1.2 實測左前方 27 cm 有東西、正前方 3 m：直走一下就被波束邊緣掃到又停，循環 3 次
  int e60 = scanMm[1] > 0 ? scanMm[1] : NOECHO_MM, e120 = scanMm[3] > 0 ? scanMm[3] : NOECHO_MM;
  if (allowStraight && scanMm[2] > clearCm * 10 && scanFrontNow > clearCm * 10 && e60 > trapCm * 10 && e120 > trapCm * 10) {
    side = 0;
    cur.side = 0;
    epEnd(1);
    runAvoid++;
    setMsg("front clear, go", "掃描發現正前方是空的：繼續直走");
    beginRun(scanFrontNow);
    return;
  }
  if (trapped) {
    if (scans >= MAX_SCANS) { goTrapped(); return; }
    side = 0;
    cur.side = 0;
    snprintf(zh, sizeof(zh), "5 個方向都小於 %d cm：直線倒車後重掃（第 %u 次）", trapCm, scans);
    setMsg("all blocked: back", zh);
    startBack();
    return;
  }
  side = leftScore >= rightScore ? 1 : -1;
  cur.side = side;
  cycles = 0;
  snprintf(a, sizeof(a), "%ld", (leftScore + 5) / 10);
  snprintf(b, sizeof(b), "%ld", (rightScore + 5) / 10);
  snprintf(zh, sizeof(zh), "往%s轉開（左邊合計 %s cm、右邊 %s cm）：倒車打%s", side > 0 ? "左" : "右", a, b, side > 0 ? "右" : "左");
  setMsg(side > 0 ? "turn LEFT" : "turn RIGHT", zh);
  startBack();
}

// ---------- 每次測距後推進狀態 ----------
void stepState(int mm) {
  unsigned long now = millis();
  if (runSec > 0 && st >= ST_RUN && st != ST_TRAPPED && now - runStartMs > (unsigned long)runSec * 1000UL) {
    char zh[80];
    snprintf(zh, sizeof(zh), "跑滿 %d 秒，停車（這趟轉開 %u 次）", runSec, runAvoid);
    abortRun("time up", zh);
    return;
  }
  switch (st) {
    case ST_IDLE:
    case ST_TRAPPED:
      break;

    case ST_COUNT:
      if (now - stMs < COUNTDOWN_MS + (resumeRun ? RESUME_WAIT_MS : 0)) break;
      runStartMs = resumeRun ? now - rtcRunUsedMs : now;   // 接著跑：60 秒計時延續重開機前的
      runAvoid = resumeRun ? rtcRunAvoid : 0;
      cycles = 0;
      side = 0;
      if (mm > 0 && mm <= triggerMm() + 50) {   // 一開始就正對牆：直接停車掃描（這次不學滑行）
        learnCoast = false;
        allowStraight = true;
        stopNow(mm);
        stMs = now - SETTLE_MS;
        setMsg("close: scan now", "前方已經很近：直接停車掃描");
        break;
      }
      beginRun(mm);
      setMsg("running", "出發：直走中");
      break;

    case ST_RUN: {
      int trig = triggerMm();
      // 1.5 版：轉台在 ±20° 擺動。讀數乘 cos(偏角) 換成「車頭前方的距離」再判斷：
      // 正對的牆每個角度換算後都一樣；斜牆只在接近正對它的角度有回音，換算後略小於實際（偏保守、早一點停）
      float offDeg = fabsf(turretPos10 / 10.0f - sonarCenter);
      bool centerRead = offDeg <= CENTER_DEG;
      // 1.8 版：斜方向讀到的東西，橫向偏離車子中線超過 CORRIDOR_MM 就不在前進路線上，忽略
      // （1.7 實測 4 分半有 5 次在 94～172 cm 就停：轉台擺到 ±20° 量到旁邊的東西，被當成前面有牆）
      if (mm > 0 && !centerRead && mm * sinf(offDeg * (float)PI / 180.0f) > CORRIDOR_MM) break;
      if (mm > 0) mm = (int)(mm * cosf(offDeg * (float)PI / 180.0f));
      // 推不動偵測：全速直走 2 秒，正前方讀數卻幾乎沒變 → 撞到斜牆或矮東西被卡住（1.3 實測推了 2.4 秒讀數停在 55 cm）
      if (mm > 0 && centerRead && now - stMs > 1000) {
        if (stuckRefMm < 0 || abs(mm - stuckRefMm) > STUCK_DELTA_MM) {
          stuckRefMm = mm;
          stuckRefMs = now;
        } else if (now - stuckRefMs > STUCK_MS && motorApplied >= minSpd + 15) {
          motorStop();
          turretTo(90);
          epBegin(-1);
          scans = 0;
          cycles = 0;
          side = 0;
          allowStraight = false;
          setMsg("stuck: back first", "前進 2 秒距離都沒變（推不動，可能撞到斜牆）：先直線倒退再掃描");
          startBack();
          break;
        }
      }
      // 1.0 版：已經在牆前（上一次有效讀數 < 觸發點＋減速區）卻讀到「沒回音」或突然變遠 40 cm 以上
      // → 多半是斜牆把聲波反射走（0.9 實測 35 cm 和 3.2 m 交替亂跳，車子多衝了一段）。
      // 這種讀數不採用，改用最近的接近速度推算現在距離，推算值到觸發點就停。
      // 1.2 版：要連續 2 次有效讀數都在牆前才算（1.1 實測一次雜訊近讀數＋下一次遠讀數，在 85 cm 處誤停）
      bool nearWall = nearCnt >= 2 && prevMm > 0 && prevMm < trig + SLOW_EXTRA_MM && now - prevMs < 1500;
      bool ghost = mm <= 0 || (nearWall && mm > prevMm + GHOST_JUMP_MM);
      if (ghost) {
        if (nearWall) {
          int est = prevMm - (int)((long)vEst * (long)(now - prevMs) / 1000L);
          if (est < trig) {
            learnCoast = false;
            allowStraight = false;
            stopNow(est);
            char zh[80], c[12];
            snprintf(zh, sizeof(zh), "牆前讀數亂跳（斜牆？）：用速度推算約 %s cm，先停車", cmStr(est, c, sizeof(c)));
            setMsg("ghost echo: stop", zh);
          }
        }
        break;                                  // 遠處沒回音：當作前面還很空
      }
      if (prevMm > 0 && now > prevMs) {         // 接近速度（平滑），推算用
        long v = (long)(prevMm - mm) * 1000L / (long)(now - prevMs);
        if (v > 20 && v < 400) vEst = (vEst * 3 + (int)v) / 4;
      }
      // 停車：這次和上一次都接近觸發點（避免單次雜訊誤停）；小於 0.6 倍停車距離就直接停
      if (mm < trig && ((prevMm > 0 && prevMm < trig + 150) || mm < stopCm * 6)) {
        learnCoast = centerRead;                // 斜方向讀數停的不學滑行（停車後回正前方量到的不是同一面）
        allowStraight = centerRead;
        stopNow(mm);
        break;
      }
      if (!slowed && mm < trig + SLOW_EXTRA_MM) {   // 接近了：減速
        slowed = true;
        uint8_t slow = max<int>(minSpd + 15, runSpd * SLOW_PCT / 100);
        if (slow < runSpd) motorRun(1, slow);
      }
      nearCnt = mm < trig + SLOW_EXTRA_MM ? min(nearCnt + 1, 10) : 0;
      prevMm = mm;
      prevMs = now;
      break;
    }

    case ST_SETTLE: {
      if (now - stMs < SETTLE_MS) break;
      int fin = measureN(3);
      if (updating || st != ST_SETTLE) return;
      dMm = fin;
      if (learnCoast && fin > 0 && trigMm > 0) {
        coastMm = constrain((coastMm + (trigMm - fin)) / 2, 0, 200);   // 和第 3 階段一樣自動補滑行
      }
      epBegin(fin);
      scans = 0;
      cycles = 0;
      char zh[96], c[12];
      if (fin < MIN_SCAN_MM) {                  // 1.0 版：太近（或量不到）先直線倒退，轉台才轉得開
        side = 0;                               // 0.8／0.9 實測：停在 9～15 cm 掃描時轉台卡到牆、電壓不足重開機
        snprintf(zh, sizeof(zh), "停在 %s cm 太近：先直線倒退再掃描", cmStr(fin, c, sizeof(c)));
        setMsg("too close: back first", zh);
        startBack();
        break;
      }
      snprintf(zh, sizeof(zh), "停在 %s cm：掃描左右", cmStr(fin, c, sizeof(c)));
      setMsg("stopped: scanning", zh);
      enterScan();
      break;
    }

    case ST_SCAN:
      if (!doScan()) return;                    // 被急停或開始無線更新
      decide();
      break;

    case ST_BACK:
      if (!motorPhase) {
        if (now - stMs >= STEER_SETTLE_MS) { motorRun(-1, runSpd); motorPhase = true; phaseMs = now; }
        break;
      }
      if (now - phaseMs < (unsigned long)backMs) break;
      motorStop();
      if (side == 0) { st = ST_CHECK; stMs = now; oledLastMs = 0; }   // 直線倒車完：停穩後重掃
      else startTurn();
      break;

    case ST_TURN:
      if (!motorPhase) {
        if (now - stMs >= STEER_SETTLE_MS) { motorRun(1, runSpd); motorPhase = true; phaseMs = now; prevMm = -1; }
        break;
      }
      if (mm > 0) {
        bool blocked = mm < stopCm * 10 && prevMm > 0 && prevMm < stopCm * 10 + 150;
        prevMm = mm;
        if (blocked) { motorStop(); st = ST_CHECK; stMs = now; oledLastMs = 0; break; }
      }
      if (now - phaseMs < (unsigned long)turnMs) break;
      motorStop();
      st = ST_CHECK;
      stMs = now;
      oledLastMs = 0;
      break;

    case ST_CHECK: {
      if (now - stMs < SETTLE_MS) break;
      int f = measureN(3);
      if (updating || st != ST_CHECK) return;
      // 1.4 版：多數沒回音、但有一次量到近距離 → 當作前方有東西，不當「很遠」。
      // 1.3 實測車頭貼近斜面時 3 次只回 1 次 5.8 cm，被當成前方很遠出發，0.2 秒後停在 7 cm
      if (f < 0 && measureMinMm > 0 && measureMinMm < clearCm * 10) f = measureMinMm;
      dMm = f;
      if (side == 0) { enterScan(); break; }
      cycles++;
      char zh[96], c[12];
      if (f < 0 || f > clearCm * 10) {          // 前方夠空（沒回音也當作空）→ 回正直走
        epEnd(1);
        runAvoid++;
        snprintf(zh, sizeof(zh), "轉開了：往%s，倒車迴轉 %u 回，前方 %s cm", side > 0 ? "左" : "右", cycles, f < 0 ? "很遠" : cmStr(f, c, sizeof(c)));
        setMsg("clear: go", zh);
        beginRun(f);
        break;
      }
      if (cycles < MAX_CYCLES) {
        snprintf(zh, sizeof(zh), "前方 %s cm 還不夠空：同一邊再迴轉一次（第 %u 回）", cmStr(f, c, sizeof(c)), cycles + 1);
        setMsg("not clear: again", zh);
        startBack();
      } else if (scans >= MAX_SCANS) {
        goTrapped();
      } else {
        snprintf(zh, sizeof(zh), "迴轉 %u 回前方還是只有 %s cm：重新掃描", cycles, cmStr(f, c, sizeof(c)));
        setMsg("rescan", zh);
        cycles = 0;
        enterScan();
      }
      break;
    }
  }
}

// ---------- 主程式 ----------
void setup() {
  pinMode(PIN_PWM1, OUTPUT);
  digitalWrite(PIN_PWM1, LOW);
  pinMode(PIN_DIR1, OUTPUT);
  digitalWrite(PIN_DIR1, LOW);
  pinMode(PIN_AIN2, OUTPUT);
  digitalWrite(PIN_AIN2, LOW);
  pinMode(PIN_TRIG, OUTPUT);
  digitalWrite(PIN_TRIG, LOW);
  pinMode(PIN_ECHO, INPUT);
  pinMode(PIN_BOOT, INPUT_PULLUP);

  Serial.begin(115200);
  delay(200);
  Serial.printf("\n%s  v%s\n", FW_NAME, FW_VERSION);

  resetReason = (int)esp_reset_reason();
  if (rtcMagic != 0x0BA77E21 || resetReason == ESP_RST_POWERON) {
    rtcMagic = 0x0BA77E21;
    rtcBrownouts = 0;
    rtcRunFlag = 0;
    rtcAutoRestarts = 0;
  }
  if (resetReason == ESP_RST_BROWNOUT) {
    rtcBrownouts++;
    snprintf(msg, sizeof(msg), "LOW BATT reset x%lu", (unsigned long)rtcBrownouts);
    snprintf(msgZh, sizeof(msgZh), "剛才電壓不足重開機（開電後第 %lu 次）：電池快沒電或 5 V 電源供不上", (unsigned long)rtcBrownouts);
    // 1.6 版：重開機前正在跑 → 自動接著跑（一趟最多 3 次、時間還沒跑滿）
    if (rtcRunFlag == RUN_FLAG) {
      if (rtcAutoRestarts < MAX_AUTO_RESTART) {   // 時間跑滿的話，出發後 stepState 會照常「跑滿 60 秒」停車
        rtcAutoRestarts++;
        resumeRun = true;
        snprintf(msg, sizeof(msg), "LOW BATT: resume %lu/%u", (unsigned long)rtcAutoRestarts, MAX_AUTO_RESTART);
        snprintf(msgZh, sizeof(msgZh), "電壓不足重開機：5 秒後自動接著跑（這趟第 %lu 次，最多 %u 次）",
                 (unsigned long)rtcAutoRestarts, MAX_AUTO_RESTART);
      } else {
        rtcRunFlag = 0;
        snprintf(msg, sizeof(msg), "LOW BATT x%u: stopped", MAX_AUTO_RESTART);
        snprintf(msgZh, sizeof(msgZh), "這趟已經電壓不足重開 %u 次，不再自動出發：請充電後按 BOOT", MAX_AUTO_RESTART + 1);
      }
    }
  } else {
    rtcRunFlag = 0;                             // 其他原因重開機（開電、更新程式、按 EN）都不自動跑
  }
  Serial.printf("重開機原因 %d（1＝開電、3＝軟體、9＝電壓不足）；開電後電壓不足重開 %lu 次\n", resetReason, (unsigned long)rtcBrownouts);

  cfgLoad();
  for (uint8_t i = 0; i < SCAN_N; i++) scanMm[i] = -2;
  ledcAttach(PIN_PWM1, MOTOR_FREQ, MOTOR_BITS);
  motorStop();
  ledcAttach(PIN_STEER, SERVO_FREQ, SERVO_BITS);
  ledcAttach(PIN_TURRET, SERVO_FREQ, SERVO_BITS);
  // 開機分段：方向盤、轉台不知道停在哪，只能直接寫（會全速甩一下），
  // 各等它轉完再做下一件事，最後才開 Wi-Fi，避免幾個電流尖峰疊在一起又電壓不足重開機
  steerWrite(steerCenter);
  delay(350);
  turretTo(90);
  delay(450);
  printCfg();
  Serial.printf("停車 %d cm、淨空 %d cm、困住 %d cm；倒車 %d ms、轉向前進 %d ms；速度 %d；按 BOOT 開始\n",
                stopCm, clearCm, trapCm, backMs, turnMs, runSpd);

  oledBegin();
  netBegin();
  kaLastMs = millis() - KA_EVERY_MS + 1000;     // 2.0 版：開機 1 秒後先給一下，之後每 8 秒
  if (resumeRun) {                              // 自動接著跑：等 2 秒＋倒數 3 秒（倒數中按 BOOT 可取消）
    st = ST_COUNT;
    stMs = millis();
    oledLastMs = 0;
    Serial.println("電壓不足重開機前正在跑：5 秒後自動接著跑");
  }
}

void loop() {
  netPoll();
  if (updating) return;
  motorTick();
  keepAliveTick(st == ST_IDLE || st == ST_TRAPPED);
  turretTick();
  steerTick();
  buttonPoll();
  serialPoll();
  oledTick();
  int mm = pingMm();
  if (updating) return;
  if (st >= ST_RUN && st != ST_TRAPPED && rtcRunFlag == RUN_FLAG) {   // 隨時記下這一趟的進度，重開機後接著跑用
    rtcRunUsedMs = millis() - runStartMs;
    rtcRunAvoid = runAvoid;
  }
  if (st == ST_IDLE || st == ST_COUNT || st == ST_RUN || st == ST_TURN || st == ST_BACK) dMm = mm;
  stepState(mm);
}
