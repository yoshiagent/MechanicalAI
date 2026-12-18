// =====================================================================
// RQ-HUNO 換 ESP32 控制 第 1 階段：舵機匯流排（SAM-3／wCK 協定）＋Web Serial
// 版本 0.1（2026-12-17）  網頁：MechanicalAI humanoid/rqhuno/
//
// 接線：ESP32 GPIO17、GPIO16 ──（1 kΩ 串聯＋電平轉換板，視量到的訊號電壓）── 舵機線的兩條訊號線
//       哪條是 TX、哪條是 RX 不用先知道：@scan 會兩種接法都試（軟體對調腳位）。
//       舵機電源（約 11 V）直接接電池或限流電源，「不要」接到 ESP32；ESP32 先用 USB 供電，兩邊 GND 要接在一起。
//
// 協定（Robobuilder wCK 使用手冊 v1.07 附錄 A-1；SAM-3 沿用）：
//   Position Move     FF, (扭力<<5)|ID, 目標 0~254, (D1^D2)&7F        → 回 負載, 位置
//   Sync Position     FF, (扭力<<5)|31, 最後ID+1, 目標0..目標N, XOR(目標)&7F → 不回
//                     ↑ 2026-12-18 實測 SAM-3 不理這個指令（ESP32 直接接也一樣），@goto 改逐顆送 Position Move
//   Status Read       FF, (5<<5)|ID, 00, (D1^D2)&7F                   → 回 負載, 位置
//   Passive（放鬆）    FF, (6<<5)|ID, 0x10, (D1^D2)&7F                 → 回 0x10, 位置
//   Break（全部煞車）   FF, 0xDF, 0x20, 0x7F                             → 回 ID, 位置
//   扭力 0＝最大 ~ 4＝最小；位置 0~254（約 1.055°／格）。
//   這支程式「不會」送改 ID、改鮑率、改 PID 的指令。
//
// USB 序列埠 460800，一行一個指令（換行 NL）：
//   @get                      → @cfg {json}
//   @scan [full]              → 兩種接法 × 8 種鮑率 × ID 0~30 掃描（full＝全部掃完，不在第一個有回應的鮑率停）
//   @rate N                   → 連續讀取 N 次／秒（0 關、100＝能多快就多快）
//   @relax all|ID             → 放鬆（Passive，可以用手扳）
//   @hold all|ID              → 在目前位置出力固定
//   @move ID 位置 [扭力]       → 單顆移動
//   @wiggle ID                → 小幅擺動 ±8 格再回原位（找是哪個關節）
//   @goto 毫秒 扭力 p0 p1 …    → 所有舵機在指定時間內平滑移到目標（-1＝那顆不動），完成回 @ok goto
//   @stop                     → 中止 @goto（停在當下的位置）
//   @brake                    → 全部煞車（Break mode）
//   @torq N                   → 預設扭力 0~4
//   @bus 鮑率 對調(0/1)         → 手動指定匯流排設定
//   @save / @reboot
// 輸出：
//   @p 毫秒 ID:位置:負載:模式 …   每次讀完一輪（位置 x＝沒回應；模式 p放鬆 h出力 b煞車 ?未知）
//   @s {json}                  每秒統計：讀取輪數、逾時、往返時間…
//   @hit 對調 鮑率 ID 負載 位置   掃描找到
// =====================================================================
#include <Arduino.h>
#include <Preferences.h>
#include <driver/gpio.h>

#if !defined(ESP_ARDUINO_VERSION_MAJOR) || ESP_ARDUINO_VERSION_MAJOR < 3
#error "請用 esp32 核心 3.x 以上"
#endif

#define FW_VERSION "0.2"   // 0.2（2026-12-18）：@goto 改逐顆 Position Move（SAM-3 不吃 Sync）

const int PIN_A = 17;          // 預設 TX
const int PIN_B = 16;          // 預設 RX
const int MAXID = 30;
const uint32_t BAUDS[] = {115200, 57600, 38400, 9600, 4800, 230400, 460800, 921600};
const int NBAUD = sizeof(BAUDS) / sizeof(BAUDS[0]);

HardwareSerial Bus(2);
Preferences prefs;

// ---------- 設定（NVS namespace "rqhuno"） ----------
uint32_t busBaud = 115200;
bool swapPins = false;
uint32_t known = 0;            // 掃到的 ID（bit）
int torq = 2;
int rateHz = 20;

// ---------- 舵機狀態 ----------
uint8_t sPos[MAXID + 1], sLoad[MAXID + 1];
bool sOk[MAXID + 1];
char sMode[MAXID + 1];         // 'p' 放鬆、'h' 出力、'b' 煞車、'?' 未知
bool busOn = false;

// ---------- 統計 ----------
uint32_t stSweeps = 0, stReads = 0, stTimeouts = 0, stXferMax = 0, toTotal = 0;
uint64_t stXferSum = 0;

// ---------- 連續讀取（一次讀一顆，讓 @goto 可以插進來） ----------
int sweepIdx = -1;             // -1＝不在讀取中
uint32_t sweepNext = 0;

// ---------- @goto ----------
bool gotoOn = false;
uint32_t gotoT0 = 0, gotoMs = 0, gotoLastStep = 0;
int gotoTorq = 2, gotoN = 0;
float gotoFrom[MAXID + 1], gotoTo[MAXID + 1];
const uint32_t GOTO_STEP_MS = 20;

static inline uint8_t ck(uint8_t a, uint8_t b) { return (a ^ b) & 0x7F; }
static inline int lastId() { for (int i = MAXID; i >= 0; i--) if (known & (1UL << i)) return i; return -1; }
static inline int nKnown() { return __builtin_popcount(known); }

// ---------- 匯流排 ----------
int txPin() { return swapPins ? PIN_B : PIN_A; }
int rxPin() { return swapPins ? PIN_A : PIN_B; }
void busBegin() {
  if (busOn) Bus.end();
  Bus.setRxBufferSize(256);
  Bus.begin(busBaud, SERIAL_8N1, rxPin(), txPin());
  Bus.setRxFIFOFull(1);
  Bus.setRxTimeout(1);
  gpio_pullup_en((gpio_num_t)rxPin());   // 沒接或接錯時 RX 不要浮接
  busOn = true;
  delay(5);
  while (Bus.available()) Bus.read();
}

// 送 n bytes，等 want bytes 回應；回傳收到幾個
int busXfer(const uint8_t* tx, int n, uint8_t* rx, int want) {
  while (Bus.available()) Bus.read();
  uint32_t t0 = micros();
  Bus.write(tx, n);
  Bus.flush();                                   // 等送完
  if (!want) return 0;
  uint32_t tb = 10000000UL / busBaud + 1;        // 1 byte 的時間（µs）
  uint32_t to = tb * (want + 2) + 2500;
  uint32_t t1 = micros();
  int got = 0;
  while (got < want && micros() - t1 < to) {
    if (Bus.available()) rx[got++] = (uint8_t)Bus.read();
  }
  uint32_t dt = micros() - t0;
  stReads++;
  if (got < want) { stTimeouts++; toTotal++; }
  else { stXferSum += dt; if (dt > stXferMax) stXferMax = dt; }
  return got;
}

bool statusRead(int id, uint8_t& ld, uint8_t& ps) {
  uint8_t d1 = (5 << 5) | id, d2 = 0;
  uint8_t p[4] = {0xFF, d1, d2, ck(d1, d2)}, r[2];
  if (busXfer(p, 4, r, 2) != 2 || r[0] > 254 || r[1] > 254) return false;
  ld = r[0]; ps = r[1];
  return true;
}
bool posMove(int id, int t, uint8_t target, uint8_t& ld, uint8_t& ps) {
  uint8_t d1 = (t << 5) | id;
  uint8_t p[4] = {0xFF, d1, target, ck(d1, target)}, r[2];
  if (busXfer(p, 4, r, 2) != 2 || r[1] > 254) return false;
  ld = r[0]; ps = r[1];
  return true;
}
bool passiveCmd(int id, uint8_t& ps) {
  uint8_t d1 = (6 << 5) | id, d2 = 0x10;
  uint8_t p[4] = {0xFF, d1, d2, ck(d1, d2)}, r[2];
  if (busXfer(p, 4, r, 2) != 2 || r[1] > 254) return false;
  ps = r[1];
  return true;
}
void syncMove(int t, const uint8_t* tg, int n) {
  uint8_t b[40];
  b[0] = 0xFF; b[1] = (t << 5) | 31; b[2] = n;
  uint8_t x = 0;
  for (int i = 0; i < n; i++) { b[3 + i] = tg[i]; x ^= tg[i]; }
  b[3 + n] = x & 0x7F;
  busXfer(b, n + 4, nullptr, 0);
}
void brakeAll() {
  uint8_t p[4] = {0xFF, 0xDF, 0x20, ck(0xDF, 0x20)}, r[2];
  busXfer(p, 4, r, 2);
  for (int i = 0; i <= MAXID; i++) if (known & (1UL << i)) sMode[i] = 'b';
}

// 讀一顆：放鬆中的用 Passive 指令讀（才不會又出力），其他用 Status Read
bool readOne(int id) {
  uint8_t ld = 0, ps = 0;
  bool ok = sMode[id] == 'p' ? passiveCmd(id, ps) : statusRead(id, ld, ps);
  sOk[id] = ok;
  if (ok) { sPos[id] = ps; sLoad[id] = sMode[id] == 'p' ? 0 : ld; }
  return ok;
}

// ---------- 掃描 ----------
void printCfg();
void doScan(bool full) {
  bool sw0 = swapPins;
  uint32_t baud0 = busBaud;
  int bestN = 0; uint32_t bestMask = 0, bestBaud = baud0; bool bestSw = sw0;
  Serial.printf("@scan start %s\n", full ? "full" : "quick");
  for (int k = 0; k < 2 && (full || bestN == 0); k++) {
    swapPins = k == 0 ? sw0 : !sw0;
    for (int b = 0; b < NBAUD; b++) {
      busBaud = BAUDS[b];
      busBegin();
      uint32_t mask = 0;
      for (int id = 0; id <= MAXID; id++) {
        uint8_t l1, p1, l2, p2;
        if (statusRead(id, l1, p1) && statusRead(id, l2, p2) && abs((int)p1 - (int)p2) <= 3) {
          mask |= 1UL << id;
          Serial.printf("@hit %d %lu %d %u %u\n", swapPins ? 1 : 0, (unsigned long)busBaud, id, l2, p2);
        }
        if (Serial.available() && Serial.peek() == '!') { Serial.read(); Serial.println("@scan abort"); goto out; }
        delay(1);
      }
      int n = __builtin_popcount(mask);
      Serial.printf("@scanb %d %lu %d\n", swapPins ? 1 : 0, (unsigned long)busBaud, n);
      if (n > bestN) { bestN = n; bestMask = mask; bestBaud = busBaud; bestSw = swapPins; }
      if (n > 0 && !full) break;
    }
  }
out:
  if (bestN > 0) {
    swapPins = bestSw; busBaud = bestBaud; known = bestMask;
    for (int i = 0; i <= MAXID; i++) { sMode[i] = '?'; sOk[i] = false; }
  } else { swapPins = sw0; busBaud = baud0; }
  busBegin();
  Serial.printf("@scan done %d %d %lu\n", bestN, swapPins ? 1 : 0, (unsigned long)busBaud);
  printCfg();
}

// ---------- 小工具 ----------
// 讀「all」或單一 ID；回傳 bitmask（0＝格式錯）
uint32_t parseTarget(const String& s) {
  if (s == "all") return known;
  if (!s.length() || !isDigit(s[0])) return 0;
  int id = s.toInt();
  if (id < 0 || id > MAXID) return 0;
  return 1UL << id;
}
int splitInts(const String& s, long* out, int maxN) {
  int n = 0, i = 0, L = s.length();
  while (i < L && n < maxN) {
    while (i < L && s[i] == ' ') i++;
    if (i >= L) break;
    int j = i;
    while (j < L && s[j] != ' ') j++;
    String tok = s.substring(i, j);
    if (!(isDigit(tok[0]) || tok[0] == '-')) return -1;
    out[n++] = tok.toInt();
    i = j;
  }
  return n;
}

void printCfg() {
  uint64_t mac = ESP.getEfuseMac();
  String ids = "";
  for (int i = 0; i <= MAXID; i++) if (known & (1UL << i)) { if (ids.length()) ids += ","; ids += String(i); }
  Serial.printf("@cfg {\"fw\":\"%s\",\"app\":\"rqhuno-bus\",\"chip\":\"%s\",\"mac\":\"%02x:%02x:%02x:%02x:%02x:%02x\","
                "\"baud\":%lu,\"swap\":%d,\"tx\":%d,\"rx\":%d,\"ids\":[%s],\"torq\":%d,\"rate\":%d}\n",
                FW_VERSION, ESP.getChipModel(),
                (int)(mac & 0xff), (int)((mac >> 8) & 0xff), (int)((mac >> 16) & 0xff),
                (int)((mac >> 24) & 0xff), (int)((mac >> 32) & 0xff), (int)((mac >> 40) & 0xff),
                (unsigned long)busBaud, swapPins ? 1 : 0, txPin(), rxPin(), ids.c_str(), torq, rateHz);
}

void loadPrefs() {
  prefs.begin("rqhuno", true);
  busBaud = prefs.getULong("baud", busBaud);
  swapPins = prefs.getBool("swap", swapPins);
  known = prefs.getULong("ids", known);
  torq = prefs.getInt("torq", torq);
  rateHz = prefs.getInt("rate", rateHz);
  prefs.end();
  bool okBaud = false;
  for (int i = 0; i < NBAUD; i++) if (BAUDS[i] == busBaud) okBaud = true;
  if (!okBaud) busBaud = 115200;
  if (torq < 0 || torq > 4) torq = 2;
  if (rateHz < 0 || rateHz > 100) rateHz = 20;
}
bool savePrefs() {
  if (!prefs.begin("rqhuno", false)) return false;
  prefs.putULong("baud", busBaud); prefs.putBool("swap", swapPins); prefs.putULong("ids", known);
  prefs.putInt("torq", torq); prefs.putInt("rate", rateHz);
  prefs.end();
  return true;
}

// ---------- 指令 ----------
void stopGoto(const char* why) {
  if (!gotoOn) return;
  gotoOn = false;
  Serial.printf("@err goto %s\n", why);
}

void cmdRelaxHold(bool relax, const String& arg) {
  uint32_t m = parseTarget(arg) & known;
  if (!m) { Serial.printf("@err %s id\n", relax ? "relax" : "hold"); return; }
  stopGoto("stopped");
  int ok = 0, n = 0;
  for (int id = 0; id <= MAXID; id++) {
    if (!(m & (1UL << id))) continue;
    n++;
    uint8_t ps, ld;
    if (relax) {
      if (passiveCmd(id, ps)) { sMode[id] = 'p'; sPos[id] = ps; sLoad[id] = 0; sOk[id] = true; ok++; }
    } else {
      bool got = sMode[id] == 'p' ? passiveCmd(id, ps) : statusRead(id, ld, ps);
      if (got && posMove(id, torq, ps, ld, ps)) { sMode[id] = 'h'; sPos[id] = ps; sLoad[id] = ld; sOk[id] = true; ok++; }
    }
  }
  Serial.printf("@ok %s %d/%d\n", relax ? "relax" : "hold", ok, n);
}

void cmdWiggle(int id) {
  if (!(known & (1UL << id))) { Serial.println("@err wiggle id"); return; }
  stopGoto("stopped");
  char m0 = sMode[id];
  uint8_t ps, ld, p2;
  bool got = m0 == 'p' ? passiveCmd(id, ps) : statusRead(id, ld, ps);
  if (!got) { Serial.println("@err wiggle noreply"); return; }
  int lo = ps - 8 < 0 ? 0 : ps - 8, hi = ps + 8 > 254 ? 254 : ps + 8;
  const int t = 3;   // 小扭力
  posMove(id, t, hi, ld, p2); delay(250);
  posMove(id, t, lo, ld, p2); delay(250);
  posMove(id, t, ps, ld, p2); delay(250);
  if (m0 == 'p') { passiveCmd(id, p2); sMode[id] = 'p'; }
  else { posMove(id, torq, ps, ld, p2); sMode[id] = 'h'; }
  Serial.printf("@ok wiggle %d\n", id);
}

void cmdGoto(const String& rest) {
  long v[MAXID + 3];
  int n = splitInts(rest, v, MAXID + 3);
  if (n < 3) { Serial.println("@err goto args"); return; }
  int L = lastId();
  if (L < 0) { Serial.println("@err goto noservo"); return; }
  long ms = v[0], t = v[1];
  int cnt = n - 2;
  if (ms < 0 || ms > 20000 || t < 0 || t > 4 || cnt > L + 1) { Serial.println("@err goto range"); return; }
  // 起點：讀一次現在的位置
  for (int id = 0; id <= L; id++) {
    if (!(known & (1UL << id))) { gotoFrom[id] = gotoTo[id] = 127; continue; }
    if (!readOne(id)) { Serial.printf("@err goto noreply %d\n", id); return; }
    gotoFrom[id] = sPos[id];
    long tg = id < cnt ? v[2 + id] : -1;
    gotoTo[id] = tg < 0 ? sPos[id] : (tg > 254 ? 254 : tg);
  }
  gotoN = L + 1; gotoTorq = t; gotoMs = ms < GOTO_STEP_MS ? GOTO_STEP_MS : ms;
  gotoT0 = millis(); gotoLastStep = 0; gotoOn = true;
  for (int id = 0; id <= L; id++) if (known & (1UL << id)) sMode[id] = 'h';
}

void gotoStep() {
  uint32_t now = millis();
  if (now - gotoLastStep < GOTO_STEP_MS && gotoLastStep) return;
  gotoLastStep = now;
  float u = (float)(now - gotoT0) / gotoMs;
  bool done = u >= 1.0f;
  if (done) u = 1.0f;
  float s = 0.5f - 0.5f * cosf(PI * u);          // 慢起慢停
  // 2026-12-18 實測：SAM-3 不吃 Sync Position（直接接也一樣），改成逐顆 Position Move（每顆約 0.7 ms，16 顆約 11 ms）
  for (int i = 0; i < gotoN; i++) {
    if (!(known & (1UL << i))) continue;
    float p = gotoFrom[i] + (gotoTo[i] - gotoFrom[i]) * s;
    uint8_t ld, ps;
    if (posMove(i, gotoTorq, (uint8_t)constrain((int)lroundf(p), 0, 254), ld, ps)) { sPos[i] = ps; sLoad[i] = ld; sOk[i] = true; }
  }
  if (done) { gotoOn = false; Serial.println("@ok goto"); }
}

void handleLine(String line) {
  line.trim();
  if (!line.length()) return;
  int sp = line.indexOf(' ');
  String cmd = sp < 0 ? line : line.substring(0, sp);
  String rest = sp < 0 ? "" : line.substring(sp + 1);
  rest.trim();

  if (cmd == "@get") { printCfg(); return; }
  if (cmd == "@scan") { stopGoto("stopped"); sweepIdx = -1; doScan(rest == "full"); return; }
  if (cmd == "@rate") {
    int r = rest.toInt();
    if (!rest.length() || r < 0 || r > 100) { Serial.println("@err rate"); return; }
    rateHz = r; Serial.printf("@ok rate %d\n", r); return;
  }
  if (cmd == "@relax") { cmdRelaxHold(true, rest); return; }
  if (cmd == "@hold") { cmdRelaxHold(false, rest); return; }
  if (cmd == "@move") {
    long v[3];
    int n = splitInts(rest, v, 3);
    if (n < 2 || v[0] < 0 || v[0] > MAXID || v[1] < 0 || v[1] > 254) { Serial.println("@err move args"); return; }
    int t = n >= 3 ? v[2] : torq;
    if (t < 0 || t > 4) { Serial.println("@err move torq"); return; }
    stopGoto("stopped");
    uint8_t ld, ps;
    if (posMove(v[0], t, v[1], ld, ps)) { sMode[v[0]] = 'h'; Serial.printf("@ok move %ld %u %u\n", v[0], ld, ps); }
    else Serial.println("@err move noreply");
    return;
  }
  if (cmd == "@wiggle") { cmdWiggle(rest.toInt()); return; }
  if (cmd == "@goto") { cmdGoto(rest); return; }
  if (cmd == "@stop") { bool was = gotoOn; stopGoto("stopped"); Serial.printf("@ok stop %d\n", was ? 1 : 0); return; }
  if (cmd == "@brake") { stopGoto("stopped"); brakeAll(); Serial.println("@ok brake"); return; }
  if (cmd == "@torq") {
    int t = rest.toInt();
    if (!rest.length() || t < 0 || t > 4) { Serial.println("@err torq"); return; }
    torq = t; Serial.printf("@ok torq %d\n", t); return;
  }
  if (cmd == "@bus") {
    long v[2];
    int n = splitInts(rest, v, 2);
    bool okBaud = false;
    for (int i = 0; i < NBAUD; i++) if ((long)BAUDS[i] == v[0]) okBaud = true;
    if (n < 1 || !okBaud) { Serial.println("@err bus"); return; }
    stopGoto("stopped");
    busBaud = v[0];
    if (n >= 2) swapPins = v[1] != 0;
    busBegin();
    printCfg(); return;
  }
  if (cmd == "@save") { Serial.println(savePrefs() ? "@ok save" : "@err save"); return; }
  if (cmd == "@reboot") { Serial.println("@ok reboot"); Serial.flush(); delay(100); ESP.restart(); }
  Serial.printf("@err unknown %s\n", line.c_str());
}

// ---------- 連續讀取 ----------
String pLine;
void sweepStep() {
  uint32_t now = millis();
  if (sweepIdx < 0) {
    if (rateHz == 0 || !known) return;
    uint32_t period = rateHz >= 100 ? 0 : 1000 / rateHz;
    if ((int32_t)(now - sweepNext) < 0) return;
    sweepNext = now + period;
    sweepIdx = 0;
    pLine = "@p " + String(now);
  }
  while (sweepIdx <= MAXID && !(known & (1UL << sweepIdx))) sweepIdx++;
  if (sweepIdx > MAXID) {
    Serial.println(pLine);
    stSweeps++;
    sweepIdx = -1;
    return;
  }
  int id = sweepIdx++;
  bool ok = readOne(id);
  pLine += " " + String(id) + ":";
  if (ok) pLine += String(sPos[id]) + ":" + String(sLoad[id]) + ":" + sMode[id];
  else pLine += "x:0:" + String(sMode[id]);
}

uint32_t lastStat = 0;
void printStats() {
  uint32_t ok = stReads - stTimeouts;
  Serial.printf("@s {\"hz\":%lu,\"reads\":%lu,\"to\":%lu,\"toAll\":%lu,\"xavg\":%lu,\"xmax\":%lu,\"n\":%d,\"goto\":%d,\"up\":%lu}\n",
                (unsigned long)stSweeps, (unsigned long)stReads, (unsigned long)stTimeouts, (unsigned long)toTotal,
                (unsigned long)(ok ? stXferSum / ok : 0), (unsigned long)stXferMax, nKnown(), gotoOn ? 1 : 0,
                (unsigned long)(millis() / 1000));
  stSweeps = stReads = stTimeouts = stXferMax = 0;
  stXferSum = 0;
}

String inBuf;
void setup() {
  Serial.setRxBufferSize(1024);
  Serial.setTxBufferSize(4096);
  Serial.begin(460800);
  delay(200);
  loadPrefs();
  for (int i = 0; i <= MAXID; i++) { sMode[i] = '?'; sOk[i] = false; sPos[i] = 127; sLoad[i] = 0; }
  Serial.printf("\n@boot rqhuno-bus %s\n", FW_VERSION);
  busBegin();        // 只開 UART，開機時不對舵機送任何指令
  printCfg();
  lastStat = millis();
}

void loop() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '!') continue;                      // 掃描中止鍵，掃描外收到就丟掉
    if (c == '\n' || c == '\r') { if (inBuf.length()) { handleLine(inBuf); inBuf = ""; } }
    else if (inBuf.length() < 200) inBuf += c;
  }
  if (gotoOn) gotoStep();
  sweepStep();
  if (millis() - lastStat >= 1000) { lastStat = millis(); printStats(); }
  if (!gotoOn && sweepIdx < 0) delay(1);
}
