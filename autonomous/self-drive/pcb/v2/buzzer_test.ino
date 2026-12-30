/*
  自駕車蜂鳴器測試 1.0（2026-12-30）
  開發板選「ESP32 Dev Module」，esp32 核心 3.x。

  接線（電路板 V2.3 的 EXT 接頭，D23 那一欄）
    模組 I/O → S（D23）　模組 VCC → V　模組 GND → G
    SERVO V 的跳線帽套在 A 和中間的 V，這樣只開 MAIN 就有 5 V。
  建議買「高電位觸發、可接 3.3 V 訊號」的模組。
  低電位觸發的模組：VCC 改接 POWER 的 3V3，並把下面 LOW_TRIGGER 改成 true。

  用法：按 ESP32 上的 BOOT 鍵換下一種聲音；或開序列埠監控視窗（115200）輸入 0 到 5。
  測試時 MOTOR 開關請關著；程式也會把六支馬達腳固定在低電位。
*/
#include <Arduino.h>
#include <driver/gpio.h>

#if !defined(ESP_ARDUINO_VERSION_MAJOR) || ESP_ARDUINO_VERSION_MAJOR < 3
#error "請用 esp32 核心 3.x"
#endif

// ---------- 依你的模組修改 ----------
#ifndef BUZZER_PASSIVE
#define BUZZER_PASSIVE false            // 有源（通電就響）＝false；無源（要給頻率）＝true
#endif
#ifndef BUZZER_LOW_TRIGGER
#define BUZZER_LOW_TRIGGER false        // 高電位觸發＝false；低電位觸發＝true
#endif
const bool PASSIVE     = BUZZER_PASSIVE;
const bool LOW_TRIGGER = BUZZER_LOW_TRIGGER;

const int PIN_BUZZER   = 23;
const int PIN_BOOT     = 0;             // 板上的 BOOT 鍵，按下＝低電位
const int MOTOR_PINS[] = {25, 26, 33, 27, 32, 13};

// ---------- 發聲 ----------
void buzz(int hz) {                     // hz＝0 靜音；有源蜂鳴器不管頻率，只有響和不響
  if (PASSIVE) {
    ledcDetach(PIN_BUZZER);
    if (hz > 0 && ledcAttach(PIN_BUZZER, hz, 10)) { ledcWrite(PIN_BUZZER, 512); return; }
    pinMode(PIN_BUZZER, OUTPUT);
    hz = 0;
  }
  digitalWrite(PIN_BUZZER, (hz > 0) != LOW_TRIGGER ? HIGH : LOW);
}

// ---------- 聲音清單：{頻率 Hz, 毫秒}，頻率 0＝靜音 ----------
struct Step { uint16_t hz, ms; };
const Step S_OFF[]   = {{0, 100}};
const Step S_START[] = {{2500, 80}, {0, 80}, {2500, 80}, {0, 100}};
const Step S_BACK[]  = {{2000, 400}, {0, 400}};
const Step S_NEAR[]  = {{2500, 60}, {0, 500}, {2500, 60}, {0, 350}, {2500, 60}, {0, 220}, {2500, 60}, {0, 120}, {2500, 60}, {0, 60}, {2500, 600}, {0, 800}};
const Step S_ERROR[] = {{1200, 500}, {0, 200}, {1200, 500}, {0, 200}, {1200, 500}, {0, 200}};
const Step S_SCALE[] = {{1047, 250}, {1175, 250}, {1319, 250}, {1397, 250}, {1568, 250}, {1760, 250}, {1976, 250}, {2093, 500}, {0, 300}};

struct Sound { const char *name; const Step *steps; uint8_t n; bool repeat; };
#define LEN(a) (uint8_t)(sizeof(a) / sizeof(a[0]))
const Sound SOUNDS[] = {
  {"靜音", S_OFF, LEN(S_OFF), false},
  {"開機提示：短響兩聲", S_START, LEN(S_START), false},
  {"倒車：一響一停，會一直重複", S_BACK, LEN(S_BACK), true},
  {"靠近障礙：越響越急，會一直重複", S_NEAR, LEN(S_NEAR), true},
  {"錯誤：長響三聲", S_ERROR, LEN(S_ERROR), false},
  {"音階（有源蜂鳴器聽起來只有一個音）", S_SCALE, LEN(S_SCALE), false},
};
const int SOUND_N = LEN(SOUNDS);

int      cur = 0;                       // 現在播哪一種
int      stepIdx = -1;                  // -1＝播完了
uint32_t stepAt = 0;

void play(int i) {
  cur = i; stepIdx = 0; stepAt = millis();
  buzz(SOUNDS[i].steps[0].hz);
  Serial.printf("%d %s\n", i, SOUNDS[i].name);
}

void updateSound() {                    // 不用 delay，之後可以直接搬進車子的程式
  if (stepIdx < 0) return;
  const Sound &s = SOUNDS[cur];
  if (millis() - stepAt < s.steps[stepIdx].ms) return;
  stepAt = millis();
  if (++stepIdx >= s.n) {
    if (!s.repeat) { stepIdx = -1; buzz(0); return; }
    stepIdx = 0;
  }
  buzz(s.steps[stepIdx].hz);
}

void setup() {
  gpio_set_level((gpio_num_t)PIN_BUZZER, LOW_TRIGGER ? 1 : 0);   // 先定好靜音的電位再設成輸出，開機才不會先叫一聲
  pinMode(PIN_BUZZER, OUTPUT);
  buzz(0);
  for (int p : MOTOR_PINS) { pinMode(p, OUTPUT); digitalWrite(p, LOW); }
  pinMode(PIN_BOOT, INPUT_PULLUP);
  Serial.begin(115200);
  delay(300);
  Serial.printf("\n蜂鳴器測試 1.0　D%d　%s　%s電位觸發\n", PIN_BUZZER, PASSIVE ? "無源" : "有源", LOW_TRIGGER ? "低" : "高");
  for (int i = 0; i < SOUND_N; i++) Serial.printf("  %d %s\n", i, SOUNDS[i].name);
  play(1);
}

void loop() {
  static bool last = true;
  static uint32_t changed = 0;
  bool up = digitalRead(PIN_BOOT);
  if (up != last && millis() - changed > 40) {            // 40 ms 去彈跳
    changed = millis(); last = up;
    if (!up) play((cur + 1) % SOUND_N);
  }
  while (Serial.available()) {
    int c = Serial.read() - '0';
    if (c >= 0 && c < SOUND_N) play(c);
  }
  updateSound();
}
