/*
  PS2 手把＋ESP-NOW 遙控模型車：第 1 階段 手把端讀 PS2（自我測試版）
  版本 0.4（2026-12-17）：同一支程式支援 ESP32 與 ESP8266（D1 mini），
                          編譯時依開發板自動選腳位；DATA／CMD 接反時自動偵測、換腳。
  MJKDZ「PSX 轉接板」正面有 662K（3.3 V 穩壓）＋4 路準位轉換＋10kΩ 上拉：
  印「5V」的腳接開發板 3V3 → 接收器約 3.2 V、送回開發板的訊號 ≤ 3.3 V（安全）；
  接 5V 的話，送回來的 DATA 可能是 5 V，會傷 ESP32／ESP8266。

  目的：確認 ESP32／ESP8266 不經轉換板、直接讀 PS2 手把（接收器吃 3.3 V）是否穩定。
  只插 USB，不接電池、不接車子。序列埠 115200。

  接線（PS2 訊號／PSX 轉接板印字 → 開發板）：
    PS2 訊號    轉接板印字   ESP32 經典款 30 pin   D1 mini（ESP8266）
    VCC         5V           3V3                   3V3      ← 都接 3.3 V，不要接 5V
    GND         GND          GND                   G
    DAT（DI）   MOSI(*)      GPIO23                D7（GPIO13）
    CMD（DO）   MISO(*)      GPIO19                D6（GPIO12）
    CLK         CLK          GPIO18                D5（GPIO14）
    ATT（CS）   SS           GPIO27                D0（GPIO16）
    狀態 LED（連線恆亮、斷線閃）  GPIO2（高電位亮）   D4 板上 LED（低電位亮）
  (*) MJKDZ 轉接板背面印的 MOSI 其實是 DATA（手把→開發板）、MISO 是 CMD，和一般 SPI 叫法相反；
      2026-12-17 D1 mini 實機確認。接反也沒關係，程式會自動偵測換腳。
  DAT 程式開內部上拉；轉接板上已有 10kΩ 上拉。
  D1 mini 刻意不用 D3、D4、D8（開機設定腳）；D1、D2 留給之後的 OLED（I2C）。
  麵包板接線圖：autonomous/ps2-espnow/stage1-wiring.svg（ESP32）、
                stage1-wiring-d1mini.svg（D1 mini）

  開發板選擇：ESP32 →「ESP32 Dev Module」（套件 3.2.1）
              D1 mini →「LOLIN(WEMOS) D1 R2 & mini」（esp8266 套件 3.1.2）

  程式庫：同資料夾的 PS2X_lib.h／PS2X_lib.cpp（PS2X v1.8 的 ESP32／ESP8266 移植版，
          和應用電子學課程頁附的 PS2X_ESP32.zip 相同），不用另外安裝。

  驗收（全部通過＝第 1 階段完成）：
    1. 16 顆按鍵都按過一次 → 「按鍵 16/16」
    2. 4 個搖桿軸都推到兩端（≤10 與 ≥245）→ 「搖桿 8/8」，放開後回到中間約 128
    3. 連續 10 分鐘「讀取失敗」為 0（或極少），沒有斷線
    → 三項都過，序列埠會印出「★ 第 1 階段驗收通過」

  序列埠指令：h＝說明  s＝立即印狀態  r＝重設統計  c＝重新設定手把
*/

#include "PS2X_lib.h"

// ===== 腳位（依開發板自動選）=====
#if defined(ESP8266)
const char   *BOARD   = "ESP8266（D1 mini）";
const uint8_t PS2_DAT = D7;   // GPIO13（轉接板 MOSI）
const uint8_t PS2_CMD = D6;   // GPIO12（轉接板 MISO）
const uint8_t PS2_CLK = D5;   // GPIO14
const uint8_t PS2_ATT = D0;   // GPIO16
const uint8_t LED_PIN = D4;   // GPIO2，板上藍色 LED
const bool    LED_ON  = LOW;  // D1 mini 板上 LED 低電位亮
const char   *PIN_TXT = "DAT=D7 CMD=D6 CLK=D5 ATT=D0 LED=D4";
#elif defined(ESP32)
const char   *BOARD   = "ESP32";
const uint8_t PS2_DAT = 23;   // 轉接板 MOSI
const uint8_t PS2_CMD = 19;   // 轉接板 MISO
const uint8_t PS2_CLK = 18;
const uint8_t PS2_ATT = 27;
const uint8_t LED_PIN = 2;
const bool    LED_ON  = HIGH;
const char   *PIN_TXT = "DAT=GPIO23 CMD=GPIO19 CLK=GPIO18 ATT=GPIO27 LED=GPIO2";
#else
#error "只支援 ESP32 或 ESP8266"
#endif

const char *FW_VER = "0.4";
bool swapped = false;   // true＝DATA／CMD 兩條線接反，程式自動對調腳位

void ledSet(bool on) { digitalWrite(LED_PIN, on ? LED_ON : !LED_ON); }

// ===== 參數 =====
const uint32_t READ_MS   = 20;    // 每 20 ms 讀一次（之後 ESP-NOW 也是 50 次／秒）
const uint32_t STATUS_MS = 1000;  // 每 1 秒印一行狀態
const uint32_t LOST_MS   = 300;   // 連續 300 ms 讀不到合法資料 → 判定斷線
const uint32_t PASS_MS   = 10UL * 60UL * 1000UL;  // 穩定度驗收：10 分鐘
const uint8_t  STICK_LO  = 10;
const uint8_t  STICK_HI  = 245;

PS2X ps2x;

// 按鍵名稱，順序＝PS2X 按鍵位元 0～15
const char *BTN_NAME[16] = {
  "SELECT", "L3", "R3", "START", "上", "右", "下", "左",
  "L2", "R2", "L1", "R1", "△", "○", "✕", "□"
};
const char *AXIS_NAME[4] = { "LX", "LY", "RX", "RY" };
const uint8_t AXIS_ID[4] = { PSS_LX, PSS_LY, PSS_RX, PSS_RY };

// ===== 統計 =====
uint16_t btnSeen = 0;        // 按過的按鍵（位元）
uint8_t  axisSeen = 0;       // bit 0～3＝各軸推到 ≤10；bit 4～7＝各軸推到 ≥245
uint32_t nRead = 0, nFail = 0, nLost = 0;
uint32_t statStartMs = 0;    // 統計起點（重設或重新連上時）
uint32_t lastOkMs = 0;
uint32_t maxGapMs = 0;       // 最長一段讀不到資料的時間
bool     linkOk = false;
bool     passed = false;
uint16_t lastBtn = 0;
uint8_t  lastMode = 0, lastAck = 0;

uint32_t tRead = 0, tStatus = 0, tLed = 0;

// ---------------------------------------------------------------
const char *errText(byte e) {
  switch (e) {
    case 0: return "成功";
    case 1: return "找不到手把：檢查接線、接收器電源（3V3）、手把有沒有開、是否配對（接收器燈恆亮）";
    case 2: return "找到手把但不接受指令：多半是時序或副廠相容性，再試幾次";
    case 3: return "手把不支援壓力感應模式（本程式沒開，不應出現）";
    default: return "未知錯誤";
  }
}

const char *modeText(uint8_t m) {
  switch (m) {
    case 0x41: return "數位模式（綠燈，搖桿沒有類比值）";
    case 0x73: return "類比模式（紅燈）";
    case 0x79: return "類比＋壓力模式";
    case 0xFF: return "沒有回應（0xFF）";
    default:   return "不明";
  }
}

void connectPad() {
  Serial.println();
  Serial.println("[設定] 嘗試連接 PS2 手把…（手把要開機；無線版接收器燈恆亮＝已配對）");
  uint32_t t0 = millis();
  uint8_t tries = 0, noPad = 0;
  while (true) {
    // DATA／CMD 接反自動偵測：兩條線都經轉接板，接反不會損壞，只會「找不到手把」
    uint8_t dat = swapped ? PS2_CMD : PS2_DAT;
    uint8_t cmd = swapped ? PS2_DAT : PS2_CMD;
    byte err = ps2x.config_gamepad(PS2_CLK, cmd, PS2_ATT, dat, false, false);
    tries++;
    if (err == 0) {
      Serial.printf("[設定] 成功（第 %u 次，%lu ms）\n", tries, (unsigned long)(millis() - t0));
      if (swapped) {
        Serial.println("[設定] ⚠ 偵測到 DATA／CMD 兩條線接反（轉接板 MISO、MOSI 和接線圖相反）。");
        Serial.println("        程式已自動換腳，可以照常測試；有空再照接線圖把這兩條杜邦線對調。");
      }
      byte type = ps2x.readType();   // 函式庫自己會印 Controller_type
      Serial.printf("[設定] 手把類型 %u：%s\n", type,
        type == 1 ? "DualShock" :
        type == 3 ? "2.4G 無線 DualShock" :
        type == 2 ? "GuitarHero" : "未知（副廠常見，不影響使用）");
      return;
    }
    Serial.printf("[設定] 第 %u 次失敗%s，錯誤 %u：%s\n", tries, swapped ? "（DATA／CMD 對調試）" : "", err, errText(err));
    // 原始回應：正常應為 FF 73 5A（或 FF 41 5A）；全 FF＝DATA 一直高（沒回應），全 00＝DATA 一直低
    Serial.printf("        接收器回傳：%02X %02X %02X %02X %02X（DATA 腳目前 %s）\n",
                  ps2x.Analog(0), ps2x.Analog(1), ps2x.Analog(2), ps2x.Analog(3), ps2x.Analog(4),
                  digitalRead(swapped ? PS2_CMD : PS2_DAT) ? "高" : "低");
    if (err == 1 && ++noPad >= 3) {      // 連續 3 次找不到 → 換成另一種接法再試
      noPad = 0;
      swapped = !swapped;
      Serial.printf("[設定] 改試 DATA／CMD %s\n", swapped ? "對調（懷疑 MISO、MOSI 接反）" : "照原接法");
    }
    // 等待期間 LED 快閃，0.5 秒後再試
    for (int i = 0; i < 5; i++) {
      digitalWrite(LED_PIN, !digitalRead(LED_PIN));
      delay(100);
    }
  }
}

void resetStats() {
  btnSeen = 0; axisSeen = 0;
  nRead = 0; nFail = 0; nLost = 0; maxGapMs = 0;
  statStartMs = millis();
  lastOkMs = millis();
  passed = false;
  Serial.println("[統計] 已重設：按鍵、搖桿、讀取統計歸零，10 分鐘重新計時");
}

int countBits(uint32_t v) { int n = 0; while (v) { n += v & 1; v >>= 1; } return n; }

void printMissing() {
  if (countBits(btnSeen) < 16) {
    Serial.print("        還沒按過：");
    for (int i = 0; i < 16; i++) if (!(btnSeen & (1 << i))) { Serial.print(BTN_NAME[i]); Serial.print(' '); }
    Serial.println();
  }
  if (countBits(axisSeen) < 8) {
    Serial.print("        搖桿還沒推到底：");
    for (int a = 0; a < 4; a++) {
      if (!(axisSeen & (1 << a)))       { Serial.print(AXIS_NAME[a]); Serial.print("≤10 "); }
      if (!(axisSeen & (1 << (a + 4)))) { Serial.print(AXIS_NAME[a]); Serial.print("≥245 "); }
    }
    Serial.println();
  }
}

void printStatus() {
  uint32_t now = millis();
  uint32_t upS = (now - statStartMs) / 1000;
  uint8_t lx = ps2x.Analog(PSS_LX), ly = ps2x.Analog(PSS_LY);
  uint8_t rx = ps2x.Analog(PSS_RX), ry = ps2x.Analog(PSS_RY);
  float failPct = nRead ? 100.0f * nFail / nRead : 0;
  int throttle = 128 - (int)ly;          // 第 3 階段油門：往上推為正
  int steer    = (int)rx - 128;          // 第 3 階段轉向：往右為正
  Serial.printf("[%02lu:%02lu] %s  LX=%3u LY=%3u RX=%3u RY=%3u  鍵=0x%04X  油門%+4d 轉向%+4d | "
                "按鍵 %d/16  搖桿 %d/8  讀取 %lu 次、失敗 %lu（%.2f%%）、斷線 %lu 次、最長中斷 %lu ms\n",
                (unsigned long)(upS / 60), (unsigned long)(upS % 60),
                linkOk ? "連線" : "斷線",
                lx, ly, rx, ry, ps2x.ButtonDataByte() & 0xFFFF, throttle, steer,
                countBits(btnSeen), countBits(axisSeen),
                (unsigned long)nRead, (unsigned long)nFail, failPct,
                (unsigned long)nLost, (unsigned long)maxGapMs);
  static uint8_t k = 0;
  if (++k >= 10) { k = 0; printMissing(); }   // 還沒測到的項目每 10 秒提醒一次
}

void printHelp() {
  Serial.println();
  Serial.printf("PS2 手把端 第 1 階段自我測試 v%s（%s）\n", FW_VER, BOARD);
  Serial.printf("腳位：%s；接收器 VCC（轉接板「5V」腳）接 3V3\n", PIN_TXT);
  Serial.println("指令：h 說明  s 印狀態  r 重設統計  c 重新設定手把");
  Serial.println("驗收：16 顆鍵都按一次、4 軸推到兩端、連續 10 分鐘讀取失敗≈0");
  Serial.println("提醒：無線手把要按 MODE 讓燈變紅（類比模式），搖桿才有數值");
}

void handleSerial() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == 'h' || c == 'H') printHelp();
    else if (c == 's' || c == 'S') { printStatus(); printMissing(); }
    else if (c == 'r' || c == 'R') resetStats();
    else if (c == 'c' || c == 'C') { connectPad(); resetStats(); }
  }
}

void checkPass() {
  if (passed) return;
  uint32_t runMs = millis() - statStartMs;
  float failPct = nRead ? 100.0f * nFail / nRead : 100;
  if (countBits(btnSeen) == 16 && countBits(axisSeen) == 8 &&
      runMs >= PASS_MS && nLost == 0 && failPct < 0.5f) {
    passed = true;
    Serial.println();
    Serial.println("★ 第 1 階段驗收通過：16 鍵、4 軸兩端、10 分鐘無斷線（讀取失敗 < 0.5%）");
    Serial.printf("  讀取 %lu 次、失敗 %lu 次、最長中斷 %lu ms\n",
                  (unsigned long)nRead, (unsigned long)nFail, (unsigned long)maxGapMs);
    Serial.println();
  }
}

// ---------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);
  delay(1000);   // 給無線接收器一點開機時間（函式庫範例的建議）
  printHelp();
  connectPad();
  resetStats();
}

void loop() {
  handleSerial();
  uint32_t now = millis();

  if (now - tRead >= READ_MS) {
    tRead = now;
    bool ok = ps2x.read_gamepad(false, 0);
    uint8_t mode = ps2x.Analog(1);   // 回應的模式位元組（0x73＝類比）
    uint8_t ack  = ps2x.Analog(2);   // 正常應為 0x5A
    nRead++;

    // 模式／回應碼改變時印出來（判讀副廠接收器在手把關機時回什麼）
    if (mode != lastMode || ack != lastAck) {
      Serial.printf("[回應] 模式 0x%02X（%s）、確認碼 0x%02X%s\n", mode, modeText(mode), ack,
                    ack == 0x5A ? "" : "（不是 0x5A）");
      lastMode = mode; lastAck = ack;
    }

    bool valid = ok && ack == 0x5A;
    if (valid) {
      uint32_t gap = now - lastOkMs;
      if (gap > maxGapMs && nRead > 1) maxGapMs = gap;
      lastOkMs = now;
      if (!linkOk) {
        linkOk = true;
        Serial.println("[連線] 手把資料正常");
      }

      // 按鍵事件
      uint16_t btn = ps2x.ButtonDataByte() & 0xFFFF;
      uint16_t chg = btn ^ lastBtn;
      for (int i = 0; i < 16; i++) {
        if (chg & (1 << i)) {
          bool down = btn & (1 << i);
          if (down && !(btnSeen & (1 << i))) {
            btnSeen |= (1 << i);
            Serial.printf("[按鍵] %s 按下（第一次）→ 按鍵 %d/16\n", BTN_NAME[i], countBits(btnSeen));
          } else {
            Serial.printf("[按鍵] %s %s\n", BTN_NAME[i], down ? "按下" : "放開");
          }
        }
      }
      lastBtn = btn;

      // 搖桿兩端
      for (int a = 0; a < 4; a++) {
        uint8_t v = ps2x.Analog(AXIS_ID[a]);
        if (v <= STICK_LO && !(axisSeen & (1 << a))) {
          axisSeen |= (1 << a);
          Serial.printf("[搖桿] %s 推到 %u（≤10）→ 搖桿 %d/8\n", AXIS_NAME[a], v, countBits(axisSeen));
        }
        if (v >= STICK_HI && !(axisSeen & (1 << (a + 4)))) {
          axisSeen |= (1 << (a + 4));
          Serial.printf("[搖桿] %s 推到 %u（≥245）→ 搖桿 %d/8\n", AXIS_NAME[a], v, countBits(axisSeen));
        }
      }
    } else {
      nFail++;
      if (linkOk && now - lastOkMs >= LOST_MS) {
        linkOk = false;
        nLost++;
        Serial.printf("[斷線] 已 %lu ms 讀不到合法資料（第 %lu 次斷線）\n",
                      (unsigned long)(now - lastOkMs), (unsigned long)nLost);
      }
    }
    checkPass();
  }

  // LED：連線恆亮；斷線每 250 ms 閃
  if (linkOk) ledSet(true);
  else if (now - tLed >= 250) { tLed = now; digitalWrite(LED_PIN, !digitalRead(LED_PIN)); }

  if (now - tStatus >= STATUS_MS) {
    tStatus = now;
    printStatus();
  }
}
