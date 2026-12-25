/*
  PS2 手把＋ESP-NOW 遙控模型車：第 2 階段 車端「接收測試」程式（只收、只印，不開車）
  版本 0.2（2026-12-17）：修正失效保護誤判（時間相減溢位）；ESP32 專用（車上的板子），ESP32 套件 3.2.1。

  做什麼：開 Wi-Fi 熱點（頻道 6，名稱讀 NVS「car」設定，沒有就用 Car-01）＋同時收 ESP-NOW。
          只收「車名＝自己熱點名稱」的封包，序列埠每秒印：收到幾包、掉包率、訊號強度、
          最長間隔、失效保護次數、搖桿與按鍵。不驅動馬達、不動舵機。
  可以燒在一片空的 ESP32 上測；燒在車上也可以（先拔電池，只插 USB），測完再燒回車子程式。

  驗收（第 2 階段）：序列埠每 10 秒列出還沒達成的項目，全部達成會印「★ 第 2 階段驗收通過」
    1. 累計收到 ≥ 3000 包（約 1 分鐘），掉包率 < 1%
    2. 手機連著熱點時也收得到（熱點連線裝置 ≥ 1 的期間有收到封包）
    3. 收過「別台車」的封包並且丟掉（手把按 SELECT 切到別台車）
    4. 失效保護觸發過、而且恢復（拔掉手把端 USB 或按 reset，再接回）
  序列埠指令：h 說明  s 印狀態  r 重設統計
*/
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <Preferences.h>

const char *FW_VER = "0.2";

// ===== 設定（和 bp32-mode 等車子程式相同）=====
const char    *DEF_SSID    = "Car-01";
const char    *DEF_PASS    = "12345678";
const uint8_t  AP_CHANNEL  = 6;
const uint8_t  LED_PIN     = 2;       // 板上 LED：收到封包恆亮、失效保護時快閃
const uint8_t  PIN_PWM1    = 25;      // 車上馬達 PWM：開機就拉低，確保燒在車上時馬達不動
const uint32_t FAILSAFE_MS = 300;     // 超過 300 ms 沒收到合法封包 → 失效保護（之後的車端程式＝停車）
const uint32_t PASS_PKTS   = 3000;

// ===== 封包（和手把端完全相同）=====
struct __attribute__((packed)) Ps2Pkt {
  char     magic[2];
  uint8_t  ver;
  char     car[8];
  uint16_t seq;
  uint16_t btn;
  uint8_t  lx, ly, rx, ry;
  uint8_t  flags;           // bit0＝手把有讀到；bit1＝類比模式
  uint8_t  sum;
};
static_assert(sizeof(Ps2Pkt) == 21, "Ps2Pkt 應為 21 bytes");

uint8_t pktSum(const Ps2Pkt &p) {
  const uint8_t *b = (const uint8_t *)&p;
  uint8_t s = 0;
  for (size_t i = 0; i < sizeof(Ps2Pkt) - 1; i++) s += b[i];
  return s;
}

const char *BTN_NAME[16] = {
  "SELECT", "L3", "R3", "START", "上", "右", "下", "左",
  "L2", "R2", "L1", "R1", "△", "○", "✕", "□"
};

// ===== 狀態（收封包的回呼在 Wi-Fi 工作執行緒；共用變數一律在 mux 內讀寫）=====
portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
char     apSsid[33], apPass[65];
char     myCar[8];                  // 封包要比對的車名（熱點名稱前 8 個字，不足補 0）
uint32_t nOk = 0, nLost = 0, nWrong = 0, nBad = 0, nDup = 0, nResync = 0;
uint32_t lastRxMs = 0, maxGapMs = 0, rssiSum = 0, rssiN = 0, okWithPhone = 0;
bool     haveSeq = false;
uint16_t lastSeq = 0;
uint8_t  stations = 0;
Ps2Pkt   last = {};
char     wrongName[9] = "";

bool     linkOk = false;
uint32_t nFailsafe = 0, nRecover = 0, okLastSec = 0, ratePerSec = 0;
uint32_t statStartMs = 0, tStatus = 0, tLed = 0, tCheck = 0;
uint16_t lastBtn = 0;
bool     passed = false;

// ---------------------------------------------------------------
void onRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  uint32_t now = millis();
  if (len != (int)sizeof(Ps2Pkt)) { portENTER_CRITICAL(&mux); nBad++; portEXIT_CRITICAL(&mux); return; }
  Ps2Pkt p;
  memcpy(&p, data, sizeof(p));
  if (p.magic[0] != 'P' || p.magic[1] != '2' || p.ver != 1 || pktSum(p) != p.sum) { portENTER_CRITICAL(&mux); nBad++; portEXIT_CRITICAL(&mux); return; }
  if (memcmp(p.car, myCar, sizeof(myCar)) != 0) {
    portENTER_CRITICAL(&mux);
    nWrong++;
    memcpy(wrongName, p.car, 8); wrongName[8] = 0;
    portEXIT_CRITICAL(&mux);
    return;
  }
  portENTER_CRITICAL(&mux);
  if (haveSeq) {
    uint16_t d = (uint16_t)(p.seq - lastSeq);
    if (d == 0) nDup++;
    else if (d <= 50) nLost += d - 1;   // 1 秒內的跳號才算掉包
    else nResync++;                      // 跳很多＝手把端重開機或剛切回本車，重新對齊、不算掉包
    uint32_t gap = now - lastRxMs;
    if (d >= 1 && d <= 50 && gap > maxGapMs) maxGapMs = gap;
  }
  lastSeq = p.seq;
  haveSeq = true;
  lastRxMs = now;
  last = p;
  nOk++;
  rssiSum += (uint32_t)(-info->rx_ctrl->rssi);
  rssiN++;
  if (stations > 0) okWithPhone++;
  portEXIT_CRITICAL(&mux);
}

void loadName() {
  strlcpy(apSsid, DEF_SSID, sizeof(apSsid));
  strlcpy(apPass, DEF_PASS, sizeof(apPass));
  Preferences prefs;
  prefs.begin("car", true);
  if (prefs.isKey("ssid")) {
    prefs.getString("ssid", apSsid, sizeof(apSsid));
    prefs.getString("pass", apPass, sizeof(apPass));
  }
  prefs.end();
  memset(myCar, 0, sizeof(myCar));
  strncpy(myCar, apSsid, sizeof(myCar));
}

void resetStats() {
  portENTER_CRITICAL(&mux);
  nOk = nLost = nWrong = nBad = nDup = nResync = 0;
  maxGapMs = rssiSum = rssiN = okWithPhone = 0;
  haveSeq = false;
  portEXIT_CRITICAL(&mux);
  nFailsafe = nRecover = 0;
  okLastSec = 0;
  statStartMs = millis();
  passed = false;
  Serial.println("[統計] 已重設");
}

float lossPct() {
  uint32_t ok = nOk, lost = nLost;
  return (ok + lost) ? 100.0f * lost / (ok + lost) : 0;
}

void printHelp() {
  Serial.println();
  Serial.printf("PS2 車端 第 2 階段 ESP-NOW 接收測試 v%s\n", FW_VER);
  Serial.printf("熱點：%s（頻道 %u）；只收車名「%.8s」的封包；本機熱點 MAC %s\n",
                apSsid, AP_CHANNEL, myCar, WiFi.softAPmacAddress().c_str());
  Serial.println("指令：h 說明  s 印狀態  r 重設統計");
  Serial.println("驗收：≥3000 包且掉包 <1%、手機連熱點時也收得到、別台車的封包會丟掉、失效保護觸發後能恢復");
}

void printStatus() {
  uint32_t up = (millis() - statStartMs) / 1000;
  Ps2Pkt p;
  uint32_t rssiAvg;
  portENTER_CRITICAL(&mux);
  p = last;
  rssiAvg = rssiN ? rssiSum / rssiN : 0;
  portEXIT_CRITICAL(&mux);
  int throttle = 128 - (int)p.ly, steer = (int)p.rx - 128;
  Serial.printf("[%02lu:%02lu] %s  %2lu 包/秒  累計 %lu、掉包 %lu（%.2f%%）、別台車 %lu、壞包 %lu、RSSI -%lu dBm、最長間隔 %lu ms、失效保護 %lu 次 | 手機 %u 台 | 手把%s  LY=%3u RX=%3u  鍵=0x%04X  油門%+4d 轉向%+4d\n",
                (unsigned long)(up / 60), (unsigned long)(up % 60),
                linkOk ? "收到中" : "失效保護",
                (unsigned long)ratePerSec, (unsigned long)nOk, (unsigned long)nLost, lossPct(),
                (unsigned long)nWrong, (unsigned long)nBad, (unsigned long)rssiAvg,
                (unsigned long)maxGapMs, (unsigned long)nFailsafe, stations,
                (p.flags & 1) ? ((p.flags & 2) ? "（類比）" : "（數位）") : "（手把端讀不到）",
                p.ly, p.rx, p.btn, throttle, steer);
}

void printMissing() {
  if (passed) return;
  Serial.print("        還沒達成：");
  bool any = false;
  if (nOk < PASS_PKTS || lossPct() >= 1.0f) { Serial.printf("收 %lu/%lu 包且掉包<1%% ", (unsigned long)nOk, (unsigned long)PASS_PKTS); any = true; }
  if (okWithPhone == 0) { Serial.print("手機連熱點時收得到 "); any = true; }
  if (nWrong == 0) { Serial.print("別台車封包被丟掉（手把按 SELECT） "); any = true; }
  if (nRecover == 0) { Serial.print("失效保護＋恢復（拔手把端 USB 再接回） "); any = true; }
  Serial.println(any ? "" : "（全部達成）");
}

void checkPass() {
  if (passed) return;
  if (nOk >= PASS_PKTS && lossPct() < 1.0f && okWithPhone > 0 && nWrong > 0 && nRecover > 0) {
    passed = true;
    Serial.println();
    Serial.println("★ 第 2 階段驗收通過：掉包率 < 1%、手機連熱點時正常、別台車封包被丟掉、失效保護與恢復都正常");
    Serial.printf("  收到 %lu 包、掉包 %lu（%.2f%%）、最長間隔 %lu ms、失效保護 %lu 次\n",
                  (unsigned long)nOk, (unsigned long)nLost, lossPct(), (unsigned long)maxGapMs,
                  (unsigned long)nFailsafe);
    Serial.println();
  }
}

// ---------------------------------------------------------------
void setup() {
  pinMode(PIN_PWM1, OUTPUT);
  digitalWrite(PIN_PWM1, LOW);
  pinMode(LED_PIN, OUTPUT);
  Serial.begin(115200);
  delay(300);
  loadName();
  last.lx = last.ly = last.rx = last.ry = 128;   // 還沒收到封包前顯示中立值

  WiFi.mode(WIFI_AP_STA);                         // 熱點＋ESP-NOW 同時開（之後的車端程式也是這樣）
  WiFi.softAP(apSsid, apPass, AP_CHANNEL);
  esp_wifi_set_channel(AP_CHANNEL, WIFI_SECOND_CHAN_NONE);
  if (esp_now_init() != ESP_OK) {
    Serial.println("[ESP-NOW] 初始化失敗，5 秒後重新開機");
    delay(5000);
    ESP.restart();
  }
  esp_now_register_recv_cb(onRecv);
  printHelp();
  Serial.printf("[ESP-NOW] 初始化完成，Wi-Fi 頻道 %d\n", WiFi.channel());
  resetStats();
}

void loop() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == 'h' || c == 'H') printHelp();
    else if (c == 's' || c == 'S') { printStatus(); printMissing(); }
    else if (c == 'r' || c == 'R') resetStats();
  }
  uint32_t now = millis();
  stations = WiFi.softAPgetStationNum();

  // 失效保護：超過 300 ms 沒收到本車的合法封包
  // 注意：封包可能在讀 now 之後才到，lastRxMs 會比 now 新 → 用有號數算，負的當 0
  uint32_t lastMs;
  portENTER_CRITICAL(&mux);
  lastMs = lastRxMs;
  portEXIT_CRITICAL(&mux);
  int32_t age = (int32_t)(millis() - lastMs);
  if (age < 0) age = 0;
  bool fresh = nOk > 0 && age < (int32_t)FAILSAFE_MS;
  if (linkOk && !fresh) {
    linkOk = false;
    nFailsafe++;
    Serial.printf("[失效保護] %ld ms 沒收到封包 → 停車（第 %lu 次）\n",
                  (long)age, (unsigned long)nFailsafe);
  } else if (!linkOk && fresh) {
    linkOk = true;
    if (nFailsafe > 0) {
      nRecover++;
      Serial.printf("[恢復] 又收到封包（第 %lu 次恢復）\n", (unsigned long)nRecover);
    } else {
      Serial.println("[連線] 開始收到封包");
    }
  }

  // 按鍵事件（確認每顆鍵都有傳過來）
  if (linkOk) {
    uint16_t btn;
    portENTER_CRITICAL(&mux);
    btn = last.btn;
    portEXIT_CRITICAL(&mux);
    uint16_t chg = btn ^ lastBtn;
    for (int i = 0; i < 16; i++)
      if ((chg & (1 << i)) && (btn & (1 << i))) Serial.printf("[按鍵] %s\n", BTN_NAME[i]);
    lastBtn = btn;
  }

  // LED：收到中恆亮；失效保護快閃
  if (linkOk) digitalWrite(LED_PIN, HIGH);
  else if (now - tLed >= 125) { tLed = now; digitalWrite(LED_PIN, !digitalRead(LED_PIN)); }

  if (now - tStatus >= 1000) {
    tStatus = now;
    uint32_t ok = nOk;
    ratePerSec = ok - okLastSec;
    okLastSec = ok;
    printStatus();
    static uint8_t k = 0;
    if (++k >= 10) {
      k = 0;
      printMissing();
      if (nWrong > 0) Serial.printf("        （最近丟掉的別台車封包：%s）\n", wrongName);
    }
    checkPass();
  }
}
