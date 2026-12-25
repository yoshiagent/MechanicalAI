/*
  PS2 手把＋ESP-NOW 遙控模型車：第 2 階段 手把端（讀 PS2 → ESP-NOW 廣播）
  版本 0.1（2026-12-17）：同一支程式支援 ESP32 與 ESP8266（D1 mini），編譯時自動選腳位。

  做什麼：每 20 ms 讀一次 PS2 手把，打包成 21 bytes 的封包，用 ESP-NOW 廣播到頻道 6。
          封包裡帶「車名」，只有熱點名稱相同的那台車會收（車端測試程式：ps2_stage2_car_rx）。
  只插 USB，不接電池。序列埠 115200。

  接線和第 1 階段完全相同（stage1-wiring.svg／stage1-wiring-d1mini.svg）：
    PS2 訊號    轉接板印字    ESP32                 D1 mini（ESP8266）
    VCC         5V           3V3                   3V3      ← 接 3.3 V，不要接 5 V
    GND         GND          GND                   G
    DAT（DI）   MOSI(*)      GPIO23                D7（GPIO13）
    CMD（DO）   MISO(*)      GPIO19                D6（GPIO12）
    CLK         CLK          GPIO18                D5（GPIO14）
    ATT（CS）   SS           GPIO27                D0（GPIO16）
    LED         —            GPIO2（高電位亮）      D4（板上 LED，低電位亮）
  (*) MJKDZ 轉接板背面的 MOSI 其實是 DATA、MISO 是 CMD；接反時程式會自動偵測換腳。

  操作：
    SELECT  切換要控制的車（Car-01 → GimBo → Car-01…），LED 閃 1 下＝Car-01、2 下＝GimBo
    其他按鍵、搖桿全部照原樣送出，由車端決定怎麼用（✕＝緊急停車在車端處理）
  LED：恆亮＝手把有讀到；快閃＝讀不到手把（仍會送「手把沒連上」的封包，車端會停）
  序列埠指令：h 說明  s 印狀態  n 換下一台車  c 重新設定手把

  開發板：ESP32 選「ESP32 Dev Module」（套件 3.2.1）；D1 mini 選「LOLIN(WEMOS) D1 R2 & mini」（esp8266 3.1.2）
*/
#include "PS2X_lib.h"

#if defined(ESP8266)
#include <ESP8266WiFi.h>
#include <espnow.h>
const char   *BOARD   = "ESP8266（D1 mini）";
const uint8_t PS2_DAT = D7;   // GPIO13（轉接板 MOSI）
const uint8_t PS2_CMD = D6;   // GPIO12（轉接板 MISO）
const uint8_t PS2_CLK = D5;   // GPIO14
const uint8_t PS2_ATT = D0;   // GPIO16
const uint8_t LED_PIN = D4;   // GPIO2，板上藍色 LED
const bool    LED_ON  = LOW;
#elif defined(ESP32)
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_now.h>
const char   *BOARD   = "ESP32";
const uint8_t PS2_DAT = 23;   // 轉接板 MOSI
const uint8_t PS2_CMD = 19;   // 轉接板 MISO
const uint8_t PS2_CLK = 18;
const uint8_t PS2_ATT = 27;
const uint8_t LED_PIN = 2;
const bool    LED_ON  = HIGH;
#else
#error "只支援 ESP32 或 ESP8266"
#endif

const char *FW_VER = "0.1";

// ===== 設定 =====
const uint8_t  CHANNEL  = 6;                       // 一定要和車子熱點同頻道（AP_CHANNEL = 6）
const char    *CARS[]   = { "Car-01", "GimBo" };   // 車名＝車子的熱點名稱（最多 8 個字）
const uint8_t  NCARS    = sizeof(CARS) / sizeof(CARS[0]);
const uint32_t SEND_MS  = 20;                      // 每 20 ms 送一包（50 包／秒）
const uint32_t LOST_MS  = 300;                     // 連續 300 ms 讀不到手把 → 判定手把斷線
uint8_t BCAST[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };

// ===== 封包（車端程式要用完全相同的定義）=====
struct __attribute__((packed)) Ps2Pkt {
  char     magic[2];        // 'P','2'
  uint8_t  ver;             // 1
  char     car[8];          // 車名，不足補 0
  uint16_t seq;             // 流水號，車端算掉包率
  uint16_t btn;             // 16 顆按鍵，位元 1＝按下（順序同 PS2X：SELECT,L3,R3,START,上,右,下,左,L2,R2,L1,R1,△,○,✕,□）
  uint8_t  lx, ly, rx, ry;  // 搖桿 0～255，中間約 128（LY／RY 往上推是 0）
  uint8_t  flags;           // bit0＝手把有讀到；bit1＝類比模式（紅燈）
  uint8_t  sum;             // 前面 20 個 byte 加總（取低 8 位）
};
static_assert(sizeof(Ps2Pkt) == 21, "Ps2Pkt 應為 21 bytes");

uint8_t pktSum(const Ps2Pkt &p) {
  const uint8_t *b = (const uint8_t *)&p;
  uint8_t s = 0;
  for (size_t i = 0; i < sizeof(Ps2Pkt) - 1; i++) s += b[i];
  return s;
}

// ===== 狀態 =====
PS2X ps2x;
bool     swapped = false;
uint8_t  carIdx  = 0;
uint16_t seq     = 0;
bool     padOk   = false;
uint32_t lastPadOkMs = 0;
uint16_t lastBtn = 0;
uint32_t nSent = 0, nSendErr = 0, nPadLost = 0, sentThisSec = 0, ratePerSec = 0;
uint32_t tSend = 0, tStatus = 0, tLed = 0, startMs = 0;
uint8_t  blinkLeft = 0;      // 切換車子後要閃的次數×2（亮＋暗）
Ps2Pkt   pkt;

void ledSet(bool on) { digitalWrite(LED_PIN, on ? LED_ON : !LED_ON); }

// ---------------------------------------------------------------
bool espNowInit() {
#if defined(ESP8266)
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  wifi_set_channel(CHANNEL);
  if (esp_now_init() != 0) return false;
  esp_now_set_self_role(ESP_NOW_ROLE_CONTROLLER);
  return esp_now_add_peer(BCAST, ESP_NOW_ROLE_SLAVE, CHANNEL, NULL, 0) == 0;
#else
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  esp_wifi_set_channel(CHANNEL, WIFI_SECOND_CHAN_NONE);
  if (esp_now_init() != ESP_OK) return false;
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, BCAST, 6);
  peer.channel = CHANNEL;
  peer.ifidx   = WIFI_IF_STA;
  peer.encrypt = false;
  return esp_now_add_peer(&peer) == ESP_OK;
#endif
}

bool espNowSend(const Ps2Pkt &p) {
#if defined(ESP8266)
  return esp_now_send(BCAST, (uint8_t *)&p, sizeof(p)) == 0;
#else
  return esp_now_send(BCAST, (const uint8_t *)&p, sizeof(p)) == ESP_OK;
#endif
}

void connectPad() {
  Serial.println("[手把] 嘗試連接 PS2 手把…（手把要開機；接收器燈恆亮＝已配對）");
  uint8_t tries = 0, noPad = 0;
  while (true) {
    uint8_t dat = swapped ? PS2_CMD : PS2_DAT;
    uint8_t cmd = swapped ? PS2_DAT : PS2_CMD;
    byte err = ps2x.config_gamepad(PS2_CLK, cmd, PS2_ATT, dat, false, false);
    tries++;
    if (err == 0) {
      Serial.printf("[手把] 成功（第 %u 次）%s\n", tries, swapped ? "；⚠ DATA／CMD 和接線圖相反，已自動換腳" : "");
      return;
    }
    Serial.printf("[手把] 第 %u 次失敗（錯誤 %u）%s\n", tries, err, swapped ? "（DATA／CMD 對調試）" : "");
    if (err == 1 && ++noPad >= 3) { noPad = 0; swapped = !swapped; }
    for (int i = 0; i < 5; i++) { digitalWrite(LED_PIN, !digitalRead(LED_PIN)); delay(100); }
  }
}

void selectCar(uint8_t idx) {
  carIdx = idx % NCARS;
  blinkLeft = (carIdx + 1) * 2;
  tLed = millis() + 400;     // 先暗 0.4 秒再開始閃，比較好數
  ledSet(false);
  Serial.printf("[車子] 現在控制：%s（LED 閃 %u 下）\n", CARS[carIdx], carIdx + 1);
}

void printHelp() {
  Serial.println();
  Serial.printf("PS2 手把端 第 2 階段 ESP-NOW 發送 v%s（%s）\n", FW_VER, BOARD);
  Serial.printf("本機 MAC：%s；ESP-NOW 廣播，頻道 %u，每 %lu ms 一包\n",
                WiFi.macAddress().c_str(), CHANNEL, (unsigned long)SEND_MS);
  Serial.print("車子清單：");
  for (uint8_t i = 0; i < NCARS; i++) Serial.printf("%s%s", CARS[i], i + 1 < NCARS ? "、" : "\n");
  Serial.println("指令：h 說明  s 印狀態  n 換下一台車  c 重新設定手把；手把按 SELECT 也能換車");
}

void printStatus() {
  uint32_t up = (millis() - startMs) / 1000;
  Serial.printf("[%02lu:%02lu] 送給 %-6s  seq=%5u  %2lu 包/秒  累計 %lu、送出失敗 %lu | 手把 %s%s  LX=%3u LY=%3u RX=%3u RY=%3u  鍵=0x%04X  油門%+4d 轉向%+4d\n",
                (unsigned long)(up / 60), (unsigned long)(up % 60), CARS[carIdx], pkt.seq,
                (unsigned long)ratePerSec, (unsigned long)nSent, (unsigned long)nSendErr,
                padOk ? "連線" : "斷線", (pkt.flags & 2) ? "（類比）" : (padOk ? "（數位，按 MODE 變紅燈）" : ""),
                pkt.lx, pkt.ly, pkt.rx, pkt.ry, pkt.btn, 128 - (int)pkt.ly, (int)pkt.rx - 128);
}

void handleSerial() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == 'h' || c == 'H') printHelp();
    else if (c == 's' || c == 'S') printStatus();
    else if (c == 'n' || c == 'N') selectCar(carIdx + 1);
    else if (c == 'c' || c == 'C') connectPad();
  }
}

// ---------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);
  ledSet(false);
  delay(1000);   // 給無線接收器一點開機時間
  if (!espNowInit()) {
    Serial.println("[ESP-NOW] 初始化失敗，5 秒後重新開機");
    delay(5000);
    ESP.restart();
  }
  printHelp();
  Serial.printf("[ESP-NOW] 初始化完成，頻道 %d\n", WiFi.channel());
  connectPad();
  startMs = millis();
  lastPadOkMs = millis();
  memcpy(pkt.magic, "P2", 2);
  pkt.ver = 1;
  selectCar(0);
}

void loop() {
  handleSerial();
  uint32_t now = millis();

  if (now - tSend >= SEND_MS) {
    tSend = now;
    bool ok = ps2x.read_gamepad(false, 0) && ps2x.Analog(2) == 0x5A;
    if (ok) {
      lastPadOkMs = now;
      if (!padOk) { padOk = true; Serial.println("[手把] 資料正常"); }
    } else if (padOk && now - lastPadOkMs >= LOST_MS) {
      padOk = false;
      nPadLost++;
      Serial.printf("[手把] %lu ms 讀不到手把（第 %lu 次），送出「手把沒連上」封包\n",
                    (unsigned long)(now - lastPadOkMs), (unsigned long)nPadLost);
    }

    uint16_t btn = 0;
    if (ok) {
      btn = ps2x.ButtonDataByte() & 0xFFFF;
      if (btn == 0xFFFF) btn = 0;              // 16 顆全按下＝接收器剛開機的雜訊，當沒按
      // SELECT 按下的瞬間換車；開機後 1 秒內不換（剛連上時的第一筆資料可能是雜訊）
      if ((btn & 0x0001) && !(lastBtn & 0x0001) && now - startMs > 1000) selectCar(carIdx + 1);
      lastBtn = btn;
    }

    memset(pkt.car, 0, sizeof(pkt.car));
    strncpy(pkt.car, CARS[carIdx], sizeof(pkt.car));
    pkt.seq = ++seq;
    if (ok) {
      pkt.btn = btn;
      pkt.lx = ps2x.Analog(PSS_LX); pkt.ly = ps2x.Analog(PSS_LY);
      pkt.rx = ps2x.Analog(PSS_RX); pkt.ry = ps2x.Analog(PSS_RY);
      pkt.flags = 0x01 | (ps2x.Analog(1) == 0x73 ? 0x02 : 0x00);
    } else {                                   // 讀不到：送中立值＋旗標 0，車端會停
      pkt.btn = 0;
      pkt.lx = pkt.ly = pkt.rx = pkt.ry = 128;
      pkt.flags = 0;
    }
    pkt.sum = pktSum(pkt);
    if (espNowSend(pkt)) { nSent++; sentThisSec++; } else nSendErr++;
  }

  // LED：切換車子後先閃車號；平常手把正常恆亮、讀不到快閃
  if (blinkLeft) {
    if ((int32_t)(now - tLed) >= 0) {
      tLed = now + 180;
      blinkLeft--;
      ledSet(blinkLeft % 2 == 1);
    }
  } else if (padOk) {
    ledSet(true);
  } else if (now - tLed >= 125) {
    tLed = now;
    digitalWrite(LED_PIN, !digitalRead(LED_PIN));
  }

  if (now - tStatus >= 1000) {
    tStatus = now;
    ratePerSec = sentThisSec;
    sentThisSec = 0;
    printStatus();
  }
}
