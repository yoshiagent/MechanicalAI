/*
 * ESP32 FrSky D8 transmitter - Stage 1: CC2500 SPI self test   v0.1 (2026-12-18)
 * MechanicalAI rc-transmitter  https://hwangp.asuscomm.com/MechanicalAI/rc-transmitter/stage1/
 *
 * Only reads/writes registers and the TX FIFO. It NEVER issues STX, so the
 * CC2500 never transmits: no antenna or RF concerns at this stage.
 *
 * CC2500 register values for FrSky D8 are taken from DIY-Multiprotocol-TX-Module
 * (FrSkyDVX_common.ino, FrSkyD_cc2500.ino, CC2500_SPI.ino),
 * https://github.com/pascallanger/DIY-Multiprotocol-TX-Module  (GPL-3.0).
 * This file is therefore GPL-3.0 as well.
 *
 * Wiring (classic ESP32, VSPI):
 *   CC2500 VCC  -> 3V3   (never 5V / VIN)      GND -> GND
 *   SCLK -> GPIO18   SI -> GPIO23   SO (GDO1) -> GPIO19   CSn -> GPIO27
 *   GDO0 -> GPIO4 (optional)                  GDO2 -> not connected
 *
 * Serial 115200, line ending NL:
 *   @get           -> @cfg {...}
 *   @test          -> run all tests; one "@t {...}" per item, "@info {...}", "@done {...}"
 *   @spi <hz>      -> SPI clock, 100000..6500000 (default 4000000)
 *   @reboot
 * The tests also run once automatically 1.5 s after boot (readable in the Arduino IDE serial monitor).
 */
#include <Arduino.h>
#include <SPI.h>
#include "driver/gpio.h"

static const char *FW_VERSION = "0.1";
static const int PIN_SCK = 18, PIN_MISO = 19, PIN_MOSI = 23, PIN_CSN = 27, PIN_GDO0 = 4;
static uint32_t spiHz = 4000000;

// ---- CC2500 header bits, strobes, registers ----
#define CC_READ_SINGLE 0x80
#define CC_READ_BURST  0xC0
#define CC_WRITE_BURST 0x40

#define CC_SRES  0x30
#define CC_SIDLE 0x36
#define CC_SFRX  0x3A
#define CC_SFTX  0x3B
#define CC_SNOP  0x3D

#define CC_IOCFG2   0x00
#define CC_IOCFG0   0x02
#define CC_FIFOTHR  0x03
#define CC_PKTLEN   0x06
#define CC_PKTCTRL1 0x07
#define CC_PKTCTRL0 0x08
#define CC_ADDR     0x09
#define CC_CHANNR   0x0A
#define CC_FSCTRL1  0x0B
#define CC_FSCTRL0  0x0C
#define CC_FREQ2    0x0D
#define CC_FREQ1    0x0E
#define CC_FREQ0    0x0F
#define CC_MDMCFG4  0x10
#define CC_MDMCFG3  0x11
#define CC_MDMCFG2  0x12
#define CC_MDMCFG1  0x13
#define CC_MDMCFG0  0x14
#define CC_DEVIATN  0x15
#define CC_MCSM1    0x17
#define CC_MCSM0    0x18
#define CC_FOCCFG   0x19
#define CC_BSCFG    0x1A
#define CC_AGCCTRL2 0x1B
#define CC_AGCCTRL1 0x1C
#define CC_AGCCTRL0 0x1D
#define CC_FREND1   0x21
#define CC_FREND0   0x22
#define CC_FSCAL3   0x23
#define CC_FSCAL2   0x24
#define CC_FSCAL1   0x25
#define CC_FSCAL0   0x26
#define CC_FSTEST   0x29
#define CC_TEST2    0x2C
#define CC_TEST1    0x2D
#define CC_TEST0    0x2E

#define CC_PARTNUM   0x30   // status registers: read with CC_READ_BURST
#define CC_VERSION   0x31
#define CC_MARCSTATE 0x35
#define CC_TXBYTES   0x3A
#define CC_PATABLE   0x3E
#define CC_FIFO      0x3F

// ---- FrSky D8 init, same order as Multiprotocol FRSKYD_RF_init() in bind mode ----
// start table (FRSKY_common_startreg_cc2500_conf + FRSKYD_cc2500_conf), PATABLE handled separately
static const uint8_t D8_START[][2] = {
  {CC_IOCFG0, 0x06}, {CC_IOCFG2, 0x06}, {CC_MCSM1, 0x0C}, {CC_MCSM0, 0x18},
  {CC_PKTLEN, 0x19}, {CC_PKTCTRL1, 0x04}, {CC_PKTCTRL0, 0x05},
  {CC_FSCTRL1, 0x08}, {CC_FSCTRL0, 0x00 /* option, tuned in stage 2 */},
  {CC_FREQ2, 0x5C}, {CC_FREQ1, 0x76}, {CC_FREQ0, 0x27},
  {CC_MDMCFG4, 0xAA}, {CC_MDMCFG3, 0x39}, {CC_MDMCFG2, 0x11}, {CC_MDMCFG1, 0x23}, {CC_MDMCFG0, 0x7A},
  {CC_DEVIATN, 0x42},
};
// FRSKY_common_end_cc2500_conf
static const uint8_t D8_END[][2] = {
  {CC_FOCCFG, 0x16}, {CC_BSCFG, 0x6C}, {CC_AGCCTRL2, 0x43}, {CC_AGCCTRL1, 0x40}, {CC_AGCCTRL0, 0x91},
  {CC_FREND1, 0x56}, {CC_FREND0, 0x10}, {CC_FSCAL3, 0xA9}, {CC_FSCAL2, 0x0A}, {CC_FSCAL1, 0x00},
  {CC_FSCAL0, 0x11}, {CC_FSTEST, 0x59}, {CC_TEST2, 0x88}, {CC_TEST1, 0x31}, {CC_TEST0, 0x0B},
  {CC_FIFOTHR, 0x07}, {CC_ADDR, 0x00},
};
// value every register must hold after the whole sequence (36 configuration registers)
static const uint8_t D8_EXPECT[][2] = {
  {CC_IOCFG2, 0x2F}, {CC_IOCFG0, 0x6F}, {CC_FIFOTHR, 0x07}, {CC_PKTLEN, 0x19}, {CC_PKTCTRL1, 0x05},
  {CC_PKTCTRL0, 0x05}, {CC_ADDR, 0x03}, {CC_CHANNR, 0x00}, {CC_FSCTRL1, 0x08}, {CC_FSCTRL0, 0x00},
  {CC_FREQ2, 0x5C}, {CC_FREQ1, 0x76}, {CC_FREQ0, 0x27}, {CC_MDMCFG4, 0xAA}, {CC_MDMCFG3, 0x39},
  {CC_MDMCFG2, 0x11}, {CC_MDMCFG1, 0x23}, {CC_MDMCFG0, 0x7A}, {CC_DEVIATN, 0x42}, {CC_MCSM1, 0x0C},
  {CC_MCSM0, 0x18}, {CC_FOCCFG, 0x16}, {CC_BSCFG, 0x6C}, {CC_AGCCTRL2, 0x43}, {CC_AGCCTRL1, 0x40},
  {CC_AGCCTRL0, 0x91}, {CC_FREND1, 0x56}, {CC_FREND0, 0x10}, {CC_FSCAL3, 0x89}, {CC_FSCAL2, 0x0A},
  {CC_FSCAL1, 0x00}, {CC_FSCAL0, 0x11}, {CC_FSTEST, 0x59}, {CC_TEST2, 0x88}, {CC_TEST1, 0x31},
  {CC_TEST0, 0x0B},
};
static const int N_EXPECT = sizeof(D8_EXPECT) / 2;

// ---- low level SPI ----
static uint32_t rdyTimeouts = 0;

static inline bool misoHigh() { return gpio_get_level((gpio_num_t)PIN_MISO) != 0; }

// CSn low, then wait for SO (CHIP_RDYn) to go low before clocking
static bool ccSelect() {
  SPI.beginTransaction(SPISettings(spiHz, MSBFIRST, SPI_MODE0));
  digitalWrite(PIN_CSN, LOW);
  uint32_t t0 = micros();
  while (misoHigh()) {
    if (micros() - t0 > 2000) { rdyTimeouts++; return false; }
  }
  return true;
}
static void ccDeselect() {
  digitalWrite(PIN_CSN, HIGH);
  SPI.endTransaction();
  delayMicroseconds(2);
}
static uint8_t ccStrobe(uint8_t s) {
  if (!ccSelect()) { ccDeselect(); return 0xFF; }
  uint8_t st = SPI.transfer(s);
  ccDeselect();
  return st;
}
static void ccWrite(uint8_t a, uint8_t v) {
  if (!ccSelect()) { ccDeselect(); return; }
  SPI.transfer(a);
  SPI.transfer(v);
  ccDeselect();
}
static uint8_t ccRead(uint8_t a) {          // configuration register (0x00..0x2E), PATABLE
  if (!ccSelect()) { ccDeselect(); return 0xFF; }
  SPI.transfer(CC_READ_SINGLE | a);
  uint8_t v = SPI.transfer(0);
  ccDeselect();
  return v;
}
static uint8_t ccStatus(uint8_t a) {        // status register (0x30..0x3D) needs the burst bit
  if (!ccSelect()) { ccDeselect(); return 0xFF; }
  SPI.transfer(CC_READ_BURST | a);
  uint8_t v = SPI.transfer(0);
  ccDeselect();
  return v;
}
static void ccWriteBurst(uint8_t a, const uint8_t *d, int n) {
  if (!ccSelect()) { ccDeselect(); return; }
  SPI.transfer(CC_WRITE_BURST | a);
  for (int i = 0; i < n; i++) SPI.transfer(d[i]);
  ccDeselect();
}
static void ccReadBurst(uint8_t a, uint8_t *d, int n) {
  if (!ccSelect()) { ccDeselect(); memset(d, 0xFF, n); return; }
  SPI.transfer(CC_READ_BURST | a);
  for (int i = 0; i < n; i++) d[i] = SPI.transfer(0);
  ccDeselect();
}
// SRES: wait for SO low, send strobe, keep CSn low until SO goes low again (= reset done, IDLE)
static bool ccReset() {
  if (!ccSelect()) { ccDeselect(); return false; }
  SPI.transfer(CC_SRES);
  uint32_t t0 = micros();
  bool ok = true;
  delayMicroseconds(5);
  while (misoHigh()) {
    if (micros() - t0 > 5000) { ok = false; break; }
  }
  ccDeselect();
  delay(1);
  return ok;
}

// ---- output helpers ----
static int nPass = 0, nTotal = 0;
static void result(const char *id, bool ok, bool optional, const String &msg) {
  if (!optional) { nTotal++; if (ok) nPass++; }
  Serial.printf("[%s] %s: %s\n", ok ? "PASS" : (optional ? "SKIP" : "FAIL"), id, msg.c_str());
  Serial.printf("@t {\"id\":\"%s\",\"ok\":%s,\"opt\":%s,\"msg\":\"%s\"}\n", id, ok ? "true" : "false",
                optional ? "true" : "false", msg.c_str());
}
static String hex2(uint8_t v) { char b[5]; snprintf(b, sizeof b, "0x%02X", v); return String(b); }

static String macStr() {
  uint64_t m = ESP.getEfuseMac();
  char b[18];
  snprintf(b, sizeof b, "%02X:%02X:%02X:%02X:%02X:%02X", (uint8_t)m, (uint8_t)(m >> 8), (uint8_t)(m >> 16),
           (uint8_t)(m >> 24), (uint8_t)(m >> 32), (uint8_t)(m >> 40));
  return String(b);
}
static void printCfg() {
  Serial.printf("@cfg {\"fw\":\"%s\",\"app\":\"cc2500_probe\",\"mac\":\"%s\",\"spi\":%lu,\"pins\":\"SCK18 MOSI23 MISO19 CSN27 GDO0_4\"}\n",
                FW_VERSION, macStr().c_str(), (unsigned long)spiHz);
}

// ---- the tests ----
static void runTests() {
  nPass = 0; nTotal = 0; rdyTimeouts = 0;
  Serial.printf("\n=== CC2500 self test v%s, SPI %lu Hz ===\n", FW_VERSION, (unsigned long)spiHz);
  Serial.println("@begin");

  // 1. CHIP_RDYn: after CSn goes low, SO must go low (chip powered, oscillator running, SO wired)
  ccStrobe(CC_SNOP);
  ccStrobe(CC_SNOP);
  bool rdy = (rdyTimeouts == 0);
  result("rdy", rdy, false, rdy ? String("SO goes low after CSn low (chip ready)")
                                : String("SO stays high: check VCC 3V3/GND, MISO->GPIO19, CSn->GPIO27, 26 MHz crystal"));

  // 2. reset: SRES, FREQ1 back to reset value 0xC4, MARCSTATE = IDLE (0x01)
  bool rs = ccReset();
  uint8_t f1 = ccRead(CC_FREQ1);
  uint8_t ms = ccStatus(CC_MARCSTATE) & 0x1F;
  bool rok = rs && f1 == 0xC4 && ms == 0x01;
  result("reset", rok, false, String("SRES ") + (rs ? "done" : "timeout") + ", FREQ1=" + hex2(f1) +
                                  " (expect 0xC4), MARCSTATE=" + hex2(ms) + " (expect 0x01 IDLE)");

  // 3. chip id x100
  int good = 0;
  uint8_t p0 = 0, v0 = 0;
  for (int i = 0; i < 100; i++) {
    uint8_t p = ccStatus(CC_PARTNUM), v = ccStatus(CC_VERSION);
    if (i == 0) { p0 = p; v0 = v; }
    if (p == 0x80 && v == 0x03) good++;
  }
  String idmsg = String("PARTNUM=") + hex2(p0) + " VERSION=" + hex2(v0) + " (expect 0x80 / 0x03), " + good + "/100 reads correct";
  if (good < 100) {
    if (p0 == 0xFF) idmsg += "; 0xFF = SO not driven: MISO wire or module power";
    else if (p0 == 0x00) idmsg += "; 0x00 = SO stuck low or SCLK/MOSI not reaching the chip";
    else if (good > 0) idmsg += "; intermittent: shorten wires or try @spi 1000000";
    else idmsg += "; not a CC2500 or SCLK/MOSI swapped";
  }
  result("id", good == 100, false, idmsg);

  // 4. FrSky D8 init (Multiprotocol FRSKYD_RF_init, bind mode) and read back
  ccReset();
  for (auto &r : D8_START) ccWrite(r[0], r[1]);
  for (auto &r : D8_END) ccWrite(r[0], r[1]);
  ccWrite(CC_IOCFG2, 0x2F);          // CC2500_SetTxRxMode(TX_EN)
  ccWrite(CC_IOCFG0, 0x2F | 0x40);
  ccWrite(CC_PATABLE, 0x50);         // bind power (about -30 dBm)
  ccStrobe(CC_SIDLE);
  ccWrite(CC_AGCCTRL2, 0x43);        // bind mode value
  ccWrite(CC_ADDR, 0x03);            // bind mode address
  ccWrite(CC_PKTCTRL1, 0x05);
  ccStrobe(CC_SIDLE);
  ccWrite(CC_CHANNR, 0x00);
  ccWrite(CC_FSCAL3, 0x89);
  ccStrobe(CC_SFRX);
  int bad = 0;
  String badList;
  for (int i = 0; i < N_EXPECT; i++) {
    uint8_t got = ccRead(D8_EXPECT[i][0]);
    if (got != D8_EXPECT[i][1]) {
      if (bad < 6) badList += String(" reg ") + hex2(D8_EXPECT[i][0]) + "=" + hex2(got) + "(want " + hex2(D8_EXPECT[i][1]) + ")";
      bad++;
    }
  }
  uint8_t all[0x2F];                 // burst read 0x00..0x2E must match too
  ccReadBurst(0x00, all, sizeof all);
  int badBurst = 0;
  for (int i = 0; i < N_EXPECT; i++)
    if (all[D8_EXPECT[i][0]] != D8_EXPECT[i][1]) badBurst++;
  result("regs", bad == 0 && badBurst == 0, false,
         String(N_EXPECT - bad) + "/" + N_EXPECT + " registers read back OK (single), burst read mismatches " + badBurst + badList);

  // 5. PATABLE: write and read back two power levels
  ccWrite(CC_PATABLE, 0xFF);
  uint8_t pa1 = ccRead(CC_PATABLE);
  ccWrite(CC_PATABLE, 0x50);
  uint8_t pa2 = ccRead(CC_PATABLE);
  result("patable", pa1 == 0xFF && pa2 == 0x50, false,
         String("PATABLE wrote 0xFF read ") + hex2(pa1) + ", wrote 0x50 read " + hex2(pa2));

  // 6. TX FIFO: put one 18-byte D8 bind packet in, count it, flush it (never STX)
  ccStrobe(CC_SIDLE);
  ccStrobe(CC_SFTX);
  uint8_t pkt[18] = {0x11, 0x03, 0x01, 0x12, 0x34, 0x00, 0, 30, 60, 90, 120, 0, 0, 0, 0, 0, 0, 0x01};
  ccWriteBurst(CC_FIFO, pkt, sizeof pkt);
  uint8_t tb1 = ccStatus(CC_TXBYTES);
  ccStrobe(CC_SFTX);
  uint8_t tb2 = ccStatus(CC_TXBYTES);
  uint8_t ms2 = ccStatus(CC_MARCSTATE) & 0x1F;
  bool fok = (tb1 & 0x7F) == 18 && !(tb1 & 0x80) && tb2 == 0 && ms2 == 0x01;
  result("fifo", fok, false, String("TXBYTES after write=") + (tb1 & 0x7F) + (tb1 & 0x80 ? " UNDERFLOW" : "") +
                                 " (expect 18), after SFTX=" + tb2 + " (expect 0), state " + hex2(ms2) + " (IDLE, nothing sent)");

  // 7. GDO0 wiring (optional): drive it low then high and read GPIO4
  ccWrite(CC_IOCFG0, 0x2F);          // hardwired 0
  delayMicroseconds(50);
  int g0 = digitalRead(PIN_GDO0);
  ccWrite(CC_IOCFG0, 0x6F);          // inverted -> 1
  delayMicroseconds(50);
  int g1 = digitalRead(PIN_GDO0);
  bool gok = (g0 == 0 && g1 == 1);
  result("gdo0", gok, true, gok ? String("GDO0 -> GPIO4 follows the chip (low/high)")
                                : String("GPIO4 read ") + g0 + "/" + g1 + " (expect 0/1): not wired (optional, OK for now)");

  // info computed from the registers read back
  ccReadBurst(0x00, all, sizeof all);
  uint32_t freq = ((uint32_t)all[CC_FREQ2] << 16) | ((uint32_t)all[CC_FREQ1] << 8) | all[CC_FREQ0];
  double fx = 26e6;
  double fMHz = fx * freq / 65536.0 / 1e6;
  double drate = (256.0 + all[CC_MDMCFG3]) * pow(2, all[CC_MDMCFG4] & 0x0F) * fx / pow(2, 28);
  double chsp = fx / pow(2, 18) * (256.0 + all[CC_MDMCFG0]) * pow(2, all[CC_MDMCFG1] & 0x03);
  double dev = fx / pow(2, 17) * (8.0 + (all[CC_DEVIATN] & 0x07)) * pow(2, (all[CC_DEVIATN] >> 4) & 0x07);
  double fTop = fMHz + 0xEA * chsp / 1e6;
  Serial.printf("@info {\"f0_mhz\":%.3f,\"ftop_mhz\":%.3f,\"drate_kbps\":%.2f,\"chsp_khz\":%.1f,\"dev_khz\":%.1f}\n",
                fMHz, fTop, drate / 1000.0, chsp / 1000.0, dev / 1000.0);
  Serial.printf("RF settings read back: channel 0 = %.3f MHz, channel 0xEA = %.3f MHz, %.2f kbps, spacing %.1f kHz, deviation %.1f kHz\n",
                fMHz, fTop, drate / 1000.0, chsp / 1000.0, dev / 1000.0);

  // leave the chip quiet: GDO outputs low, IDLE
  ccWrite(CC_IOCFG2, 0x2F);
  ccWrite(CC_IOCFG0, 0x2F);
  ccStrobe(CC_SIDLE);

  Serial.printf("=== %d/%d required tests passed%s ===\n", nPass, nTotal, nPass == nTotal ? "  -> Stage 1 OK" : "");
  Serial.printf("@done {\"pass\":%d,\"total\":%d,\"rdy_timeouts\":%lu}\n", nPass, nTotal, (unsigned long)rdyTimeouts);
}

// ---- serial commands ----
static String line;
static void handle(const String &s) {
  if (s == "@get") printCfg();
  else if (s == "@test") runTests();
  else if (s.startsWith("@spi ")) {
    long hz = s.substring(5).toInt();
    if (hz >= 100000 && hz <= 6500000) { spiHz = hz; Serial.printf("@ok spi %lu\n", (unsigned long)spiHz); }
    else Serial.println("@err spi range 100000..6500000");
  } else if (s == "@reboot") { Serial.println("@ok reboot"); Serial.flush(); delay(50); ESP.restart(); }
  else if (s.length()) Serial.println("@err unknown command (use @get, @test, @spi <hz>, @reboot)");
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_CSN, OUTPUT);
  digitalWrite(PIN_CSN, HIGH);
  pinMode(PIN_GDO0, INPUT_PULLDOWN);
  SPI.begin(PIN_SCK, PIN_MISO, PIN_MOSI, -1);
  gpio_pullup_en((gpio_num_t)PIN_MISO);   // unwired MISO reads 0xFF instead of noise
  delay(300);
  Serial.printf("\n@boot cc2500_probe %s\n", FW_VERSION);
  printCfg();
  delay(1200);
  runTests();
}

void loop() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n' || c == '\r') { line.trim(); if (line.length()) handle(line); line = ""; }
    else if (line.length() < 64) line += c;
  }
  delay(2);
}
