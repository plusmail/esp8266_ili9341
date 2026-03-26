#include <SPI.h>
#include <Adafruit_ILI9341.h>
#include <Adafruit_GFX.h>
#include <XPT2046_Touchscreen.h>
#include <EEPROM.h>

// ── TFT 핀 ──────────────────────────────
#define TFT_CS  15  // D8
#define TFT_DC   2  // D4
#define TFT_RST -1  // 3V3 직결

// ── 터치 핀 ─────────────────────────────
#define TOUCH_CS  4  // D2
#define TOUCH_IRQ 5  // D1

// ── 모터 핀 ─────────────────────────────
#define MOTOR_PIN 3  // RX (GPIO3)

// ── LED 핀 ──────────────────────────────
#define LED_PIN  16  // D0

// ── Rotation ────────────────────────────
#define TFT_ROTATION   1
#define TOUCH_ROTATION 1

// ── 화면 크기 (가로 320x240) ──────────────
#define SCR_W 320
#define SCR_H 240

// ── EEPROM ───────────────────────────────
#define EEPROM_VALID 0
#define EEPROM_MINX  1
#define EEPROM_MAXX  3
#define EEPROM_MINY  5
#define EEPROM_MAXY  7
#define EEPROM_SIZE  10

// ── 터치 보정값 (기본값) ──────────────────
int TS_MINX = 300;
int TS_MAXX = 3800;
int TS_MINY = 300;
int TS_MAXY = 3800;

// ── 색상 ─────────────────────────────────
#define C_BG     ILI9341_BLACK
#define C_ON     0x07E0
#define C_OFF    0xF800
#define C_WHITE  ILI9341_WHITE
#define C_GRAY   0x8410
#define C_YELLOW ILI9341_YELLOW
#define C_SLIDER 0x04FF
#define C_DIM    0x4208
#define C_CYAN   ILI9341_CYAN

// ── LED 버튼 레이아웃 ────────────────────
#define BTN_X  10
#define BTN_Y  45
#define BTN_W  140
#define BTN_H  80

// ── 슬라이더 레이아웃 ────────────────────
#define SL_X      10
#define SL_Y      160
#define SL_W      300
#define SL_H      24
#define SL_KNOB_R 14

// ── 좌표 표시 ────────────────────────────
#define COORD_Y 228

Adafruit_ILI9341 tft(TFT_CS, TFT_DC, TFT_RST);
XPT2046_Touchscreen ts(TOUCH_CS, TOUCH_IRQ);

bool ledOn     = false;
int  motorSpeed = 0;

// ── EEPROM 헬퍼 ──────────────────────────
void eepromWriteInt(int addr, int val) {
  EEPROM.write(addr,     val & 0xFF);
  EEPROM.write(addr + 1, (val >> 8) & 0xFF);
  EEPROM.commit();
}
int eepromReadInt(int addr) {
  return EEPROM.read(addr) | (EEPROM.read(addr + 1) << 8);
}
void saveCalibration() {
  EEPROM.write(EEPROM_VALID, 0xAB);
  eepromWriteInt(EEPROM_MINX, TS_MINX);
  eepromWriteInt(EEPROM_MAXX, TS_MAXX);
  eepromWriteInt(EEPROM_MINY, TS_MINY);
  eepromWriteInt(EEPROM_MAXY, TS_MAXY);
  EEPROM.commit();
  Serial.print("[CAL] 저장 MINX="); Serial.print(TS_MINX);
  Serial.print(" MAXX="); Serial.print(TS_MAXX);
  Serial.print(" MINY="); Serial.print(TS_MINY);
  Serial.print(" MAXY="); Serial.println(TS_MAXY);
}
bool loadCalibration() {
  if (EEPROM.read(EEPROM_VALID) != 0xAB) return false;
  TS_MINX = eepromReadInt(EEPROM_MINX);
  TS_MAXX = eepromReadInt(EEPROM_MAXX);
  TS_MINY = eepromReadInt(EEPROM_MINY);
  TS_MAXY = eepromReadInt(EEPROM_MAXY);
  Serial.print("[CAL] 로드 MINX="); Serial.print(TS_MINX);
  Serial.print(" MAXX="); Serial.print(TS_MAXX);
  Serial.print(" MINY="); Serial.print(TS_MINY);
  Serial.print(" MAXY="); Serial.println(TS_MAXY);
  return true;
}

// ── SPI 버스 복구 ─────────────────────────
void releaseSPI() {
  pinMode(TOUCH_CS, OUTPUT); digitalWrite(TOUCH_CS, HIGH);
  pinMode(TFT_CS,   OUTPUT); digitalWrite(TFT_CS,   HIGH);
}

// ── 터치 대기 ────────────────────────────
TS_Point waitTouch() {
  while (!ts.touched()) delay(10);
  delay(50);
  TS_Point p = ts.getPoint();
  for (int i = 0; i < 5; i++) {
    delay(20);
    if (ts.touched()) {
      TS_Point p2 = ts.getPoint();
      p.x = (p.x + p2.x) / 2;
      p.y = (p.y + p2.y) / 2;
    }
  }
  while (ts.touched()) delay(10);
  delay(100);
  releaseSPI();
  return p;
}

// ── 십자선 ───────────────────────────────
void drawCrosshair(int x, int y, uint16_t color) {
  tft.drawFastHLine(x - 15, y, 30, color);
  tft.drawFastVLine(x, y - 15, 30, color);
  tft.drawCircle(x, y, 6, color);
}

// ── 캘리브레이션 ─────────────────────────
void runCalibration() {
  tft.fillScreen(C_BG);
  tft.setTextColor(C_WHITE);
  tft.setTextSize(2);
  tft.setCursor(30, 100);
  tft.print("Touch Calibration");
  tft.setTextSize(1);
  tft.setTextColor(C_GRAY);
  tft.setCursor(50, 130);
  tft.print("4 corners in order");
  delay(1500);

  int rawX[4], rawY[4];
  int corners[4][2] = {
    {20,        20       },
    {SCR_W - 20, 20      },
    {SCR_W - 20, SCR_H-20},
    {20,        SCR_H - 20}
  };
  const char* labels[4] = {
    "1. Top-Left",
    "2. Top-Right",
    "3. Bottom-Right",
    "4. Bottom-Left"
  };

  for (int i = 0; i < 4; i++) {
    tft.fillScreen(C_BG);
    tft.setTextColor(C_WHITE);
    tft.setTextSize(2);
    tft.setCursor(50, SCR_H / 2 - 10);
    tft.print(labels[i]);
    drawCrosshair(corners[i][0], corners[i][1], C_CYAN);

    TS_Point p = waitTouch();
    rawX[i] = p.x;
    rawY[i] = p.y;

    drawCrosshair(corners[i][0], corners[i][1], C_ON);
    Serial.print(labels[i]);
    Serial.print(" raw X="); Serial.print(rawX[i]);
    Serial.print(" Y="); Serial.println(rawY[i]);
    delay(400);
  }

  TS_MINX = min({rawX[0], rawX[1], rawX[2], rawX[3]});
  TS_MAXX = max({rawX[0], rawX[1], rawX[2], rawX[3]});
  TS_MINY = min({rawY[0], rawY[1], rawY[2], rawY[3]});
  TS_MAXY = max({rawY[0], rawY[1], rawY[2], rawY[3]});

  saveCalibration();

  tft.fillScreen(C_BG);
  tft.setTextColor(C_ON);
  tft.setTextSize(2);
  tft.setCursor(70, 100);
  tft.print("Complete!");
  delay(1500);
}

// ── LED 버튼 ─────────────────────────────
void drawLedButton() {
  // 버튼 전체 영역 먼저 지우기
  tft.fillRect(BTN_X, BTN_Y, BTN_W, BTN_H, C_BG);

  uint16_t color = ledOn ? C_ON : C_OFF;
  tft.fillRoundRect(BTN_X, BTN_Y, BTN_W, BTN_H, 10, color);
  tft.drawRoundRect(BTN_X, BTN_Y, BTN_W, BTN_H, 10, C_WHITE);

  tft.setTextColor(C_WHITE);
  tft.setTextSize(3);
  int lx = BTN_X + (ledOn ? 38 : 28);
  int ly = BTN_Y + BTN_H / 2 - 12;
  tft.setCursor(lx, ly);
  tft.print(ledOn ? "ON" : "OFF");

  // 상태 표시 원
  tft.fillCircle(BTN_X + BTN_W - 20, BTN_Y + 18,
                 10, ledOn ? C_YELLOW : C_GRAY);
}

// ── 속도 표시 ────────────────────────────
void drawSpeedBar() {
  tft.fillRect(SL_X, SL_Y + SL_H + SL_KNOB_R + 4,
               SL_W, 20, C_BG);

  int pct = (int)((float)motorSpeed / 255.0f * 100.0f);

  tft.setTextSize(2);
  tft.setTextColor(C_WHITE);
  tft.setCursor(SL_X, SL_Y + SL_H + SL_KNOB_R + 4);
  tft.print("Speed: ");
  tft.print(pct);
  tft.print("%");

  // STOP / RUN 뱃지
  tft.fillRoundRect(260, SL_Y + SL_H + SL_KNOB_R + 2,
                    50, 20, 4, motorSpeed == 0 ? C_OFF : C_ON);
  tft.setTextSize(1);
  tft.setTextColor(C_WHITE);
  tft.setCursor(268, SL_Y + SL_H + SL_KNOB_R + 8);
  tft.print(motorSpeed == 0 ? "STOP" : " RUN");
}

// ── 슬라이더 ─────────────────────────────
void drawMotorPanel() {
  // ★ 잔상 방지 — 슬라이더 전체 영역 지우기
  tft.fillRect(SL_X - SL_KNOB_R, SL_Y - SL_KNOB_R,
               SL_W + SL_KNOB_R * 2, SL_H + SL_KNOB_R * 2, C_BG);

  // 트랙
  tft.fillRoundRect(SL_X, SL_Y, SL_W, SL_H, SL_H / 2, C_GRAY);

  // ★ 방향 수정 — 왼쪽→오른쪽이 0→255
  int filled = (int)((float)motorSpeed / 255.0f * SL_W);
  if (filled > 0)
    tft.fillRoundRect(SL_X, SL_Y, filled, SL_H, SL_H / 2, C_SLIDER);

  // 노브
  int knobX = constrain(
    SL_X + filled,
    SL_X + SL_KNOB_R,
    SL_X + SL_W - SL_KNOB_R);
  tft.fillCircle(knobX, SL_Y + SL_H / 2, SL_KNOB_R, C_WHITE);
  tft.drawCircle(knobX, SL_Y + SL_H / 2, SL_KNOB_R, C_SLIDER);

  drawSpeedBar();
}

// ── 좌표 표시 ────────────────────────────
void drawCoords(int tx, int ty, int rawX, int rawY) {
  tft.fillRect(52, COORD_Y - 1, 260, 10, C_BG);
  tft.setTextSize(1);
  tft.setTextColor(C_DIM);
  tft.setCursor(52, COORD_Y);
  tft.print("X:"); tft.print(tx);
  tft.print(" Y:"); tft.print(ty);
  tft.print(" raw("); tft.print(rawX);
  tft.print(","); tft.print(rawY); tft.print(")");
}

// ── 전체 UI ──────────────────────────────
void drawUI() {
  tft.fillScreen(C_BG);

  // 타이틀
  tft.setTextColor(C_WHITE);
  tft.setTextSize(2);
  tft.setCursor(10, 10);
  tft.print("ESP8266 Control");
  tft.drawFastHLine(0, 36, SCR_W, C_GRAY);

  // 섹션 라벨
  tft.setTextSize(1);
  tft.setTextColor(C_GRAY);
  tft.setCursor(BTN_X, BTN_Y - 10);
  tft.print("LED");
  tft.setCursor(SL_X, SL_Y - 12);
  tft.print("MOTOR SPEED");

  // 캘리브레이션 버튼 (우상단)
  tft.fillRoundRect(240, 5, 75, 24, 4, C_GRAY);
  tft.setTextColor(C_WHITE);
  tft.setTextSize(1);
  tft.setCursor(248, 13);
  tft.print("CALIBRATE");

  // 하단 구분선
  tft.drawFastHLine(0, SCR_H - 14, SCR_W, C_GRAY);
  tft.setTextColor(C_DIM);
  tft.setCursor(8, COORD_Y);
  tft.print("Touch:");

  drawLedButton();
  drawMotorPanel();
}

// ── 좌표 변환 ────────────────────────────
int mapTouchX(int raw) { return map(raw, TS_MAXX, TS_MINX, 0, SCR_W); }
int mapTouchY(int raw) { return map(raw, TS_MINY, TS_MAXY, 0, SCR_H); }

// ── 터치 처리 ─────────────────────────────
void handleTouch() {
  if (!ts.touched()) return;

  TS_Point p = ts.getPoint();
  releaseSPI();

  int tx = constrain(mapTouchX(p.x), 0, SCR_W);
  int ty = constrain(mapTouchY(p.y), 0, SCR_H);

  drawCoords(tx, ty, p.x, p.y);
  Serial.print("[Touch] X="); Serial.print(tx);
  Serial.print(" Y="); Serial.print(ty);
  Serial.print("  raw("); Serial.print(p.x);
  Serial.print(","); Serial.print(p.y);
  Serial.print(") Z="); Serial.println(p.z);

  // 캘리브레이션 버튼
  if (tx >= 240 && tx <= 315 && ty >= 5 && ty <= 29) {
    Serial.println("[CAL] 시작");
    runCalibration();
    drawUI();
    return;
  }

  // LED 버튼
  if (tx >= BTN_X && tx <= BTN_X + BTN_W &&
      ty >= BTN_Y && ty <= BTN_Y + BTN_H) {
    ledOn = !ledOn;
    digitalWrite(LED_PIN, ledOn ? HIGH : LOW);
    drawLedButton();
    Serial.print("[LED] "); Serial.println(ledOn ? "ON" : "OFF");
    delay(200);
    return;
  }

  // 슬라이더
  if (tx >= SL_X && tx <= SL_X + SL_W &&
      ty >= SL_Y - SL_KNOB_R && ty <= SL_Y + SL_H + SL_KNOB_R) {
    motorSpeed = constrain(
      (int)((float)(tx - SL_X) / SL_W * 255.0f), 0, 255);
    analogWrite(MOTOR_PIN, motorSpeed);
    drawMotorPanel();
    Serial.print("[MOTOR] Speed="); Serial.print(motorSpeed);
    Serial.print(" (");
    Serial.print((int)(motorSpeed / 255.0f * 100));
    Serial.println("%)");
  }
}

// ════════════════════════════════════════
void setup() {
  pinMode(15, OUTPUT); digitalWrite(15, LOW);
  pinMode(2,  OUTPUT); digitalWrite(2,  HIGH);

  Serial.begin(115200);
  delay(200);
  Serial.println("\n===== ESP8266 Control Start =====");

  EEPROM.begin(EEPROM_SIZE);
  SPI.begin();

  tft.begin();
  tft.setRotation(TFT_ROTATION);
  Serial.println("TFT 초기화 완료");

  tft.fillScreen(ILI9341_RED);   delay(300);
  tft.fillScreen(ILI9341_GREEN); delay(300);
  tft.fillScreen(ILI9341_BLUE);  delay(300);

  ts.begin();
  ts.setRotation(TOUCH_ROTATION);
  Serial.println("터치 초기화 완료");

  pinMode(LED_PIN,   OUTPUT); digitalWrite(LED_PIN, LOW);
  pinMode(MOTOR_PIN, OUTPUT); analogWrite(MOTOR_PIN, 0);

  if (!loadCalibration()) {
    Serial.println("[CAL] 저장값 없음 → 캘리브레이션 시작");
    runCalibration();
  }

  drawUI();
  Serial.println("UI 완료 — 준비됨");
}

void loop() {
  handleTouch();
  delay(30);
}