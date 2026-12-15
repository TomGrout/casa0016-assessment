#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_BME680.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Fonts/FreeSansBold9pt7b.h>
#include <Fonts/FreeSans9pt7b.h>

// =========================================================================
// 1. PINOUT & HARDWARE ADDRESSES (ESP32-S3-Zero Stripboard Build)
// =========================================================================
const int SDA_PIN    = 8;
const int SCL_PIN    = 9;
const int BUTTON_PIN = 11; // Optional manual trigger / reset (wired to GND)
const int LED_PIN    = 21; // Onboard WS2812 RGB LED

const int TCS_S0     = 1;
const int TCS_S1     = 2;
const int TCS_S2     = 4;
const int TCS_S3     = 5;
const int TCS_OUT    = 6;
const int TCS_LED    = 7;

const int SCREEN_WIDTH  = 128;
const int SCREEN_HEIGHT = 64;
const uint8_t OLED_ADDR = 0x3C;

// =========================================================================
// 2. CALIBRATION & 50/50 WEIGHTING CONSTANTS
// =========================================================================
const float WEIGHT_TCS = 0.50f;
const float WEIGHT_BME = 0.50f;

// TCS3200 yellowing index = ((R + G) / 2) / B (distance-invariant ratio)
// Higher value = less blue reflected = more yellowed paper
const float TCS_YB_NEW = 1.05f; // Bright white modern paper -> 0 / 100
const float TCS_YB_OLD = 1.65f; // Deeply yellowed antique paper -> 100 / 100

// BME688 VOC ratio = empty-chamber baseline Ohms / book reading Ohms
// Higher value = stronger paper/lignin VOC concentration
const float BME_RATIO_NEW = 1.02f; // Near room air -> 0 / 100
const float BME_RATIO_OLD = 1.65f; // Strong musty spike -> 100 / 100

// Book presence auto-detection (TCS3200 Clear channel)
const float TRIGGER_MULT      = 1.80f; // >= 1.8x empty box starts scan
const float CLEAR_MULT        = 1.40f; // <= 1.4x empty box clears result
const float STABLE_PCT        = 0.15f; // Reading steady within 15%
const unsigned long SETTLE_MS = 1000;  // Book held steady 1.0s to start
const unsigned long CLEAR_MS  = 800;   // Empty box seen 0.8s to clear

// =========================================================================
// 3. AGE BANDS & LAST-RESORT DEMO FALLBACK
// =========================================================================
struct AgeBand {
  const char* label;
  const char* decade;
  float fallbackScore; // 0..100 score used only if BOTH sensors fail
};

const AgeBand AGE_BANDS[6] = {
  { "BRAND NEW", "Est. 2020s",  8.0f }, //  0 - 15
  { "MODERN",    "Est. 2010s", 24.0f }, // 16 - 33
  { "DATED",     "Est. 1990s", 42.0f }, // 34 - 50
  { "RETRO",     "Est. 1980s", 59.0f }, // 51 - 67
  { "ANTIQUE",   "Est. 1960s", 76.0f }, // 68 - 84
  { "ANCIENT",   "Pre-1950s",  92.0f }  // 85 - 100
};

// Last-resort deterministic sequence (used ONLY if both TCS and BME fail)
const AgeBand DEMO_FALLBACK[4] = {
  { "BRAND NEW", "Est. 2020s", 10.0f },
  { "RETRO",     "Est. 1990s", 58.0f },
  { "ANTIQUE",   "Est. 1970s", 78.0f },
  { "QUITE NEW", "Est. 2010s", 22.0f }
};
const int DEMO_LAST_IDX = 3;

const char* RANDOM_WORDS[] = {
  "Estimating...",
  "Assessing...",
  "Dating...",
  "Ascertaining...",
  "Determining..."
};
const int NUM_RANDOM_WORDS = sizeof(RANDOM_WORDS) / sizeof(RANDOM_WORDS[0]);

// =========================================================================
// 4. HARDWARE OBJECTS & RUNTIME STATE
// =========================================================================
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1, 50000UL, 50000UL);
Adafruit_BME680  bme(&Wire);

bool oledOk = false;
bool bmeOk  = false;
bool tcsOk  = false;

float baselineC   = 175.0f;
float prevC       = 175.0f;
float baselineGas = 0.0f;

enum State { STATE_IDLE, STATE_SCANNING, STATE_RESULT };
State currentState = STATE_IDLE;

int demoFallbackIdx = 0;
int lastWordIndex   = -1;
const char* activeThirdWord = "Estimating...";

unsigned long detectStartMs = 0;
unsigned long clearStartMs  = 0;
unsigned long scanStartMs   = 0;
unsigned long lastSampleMs  = 0;
unsigned long lastDrawMs    = 0;
int displayedStageSec       = 0;

// Non-blocking BME688 state
bool          bmePending  = false;
unsigned long bmeStartMs  = 0;
int           bmeFailStreak = 0;

// Per-scan accumulators
float tcsYbWeightedSum  = 0.0f;
float tcsWeightTotal    = 0.0f;
int   tcsScanSamples    = 0;

float bmeGasWeightedSum = 0.0f;
float bmeWeightTotal    = 0.0f;
int   bmeScanSamples    = 0;

struct RGBC {
  float r, g, b, c;
  bool valid;
};

struct GradeResult {
  const char* label;
  const char* decade;
  const char* modeTag; // "50/50", "TCS*", "BME*", or "EST*"
  float score100;
  float score10;
  float tcsScore;
  float bmeScore;
  bool  usedTcs;
  bool  usedBme;
};

// =========================================================================
// 5. LOW-LEVEL HARDWARE HELPERS
// =========================================================================
void setLed(uint8_t r, uint8_t g, uint8_t b) {
  rgbLedWrite(LED_PIN, r, g, b);
}

bool i2cPing(uint8_t addr) {
  Wire.beginTransmission(addr);
  return (Wire.endTransmission() == 0);
}

bool initBME688() {
  uint8_t addr = 0;
  if (i2cPing(0x77))      addr = 0x77;
  else if (i2cPing(0x76)) addr = 0x76;
  else return false;

  if (!bme.begin(addr)) return false;

  bme.setTemperatureOversampling(BME680_OS_8X);
  bme.setHumidityOversampling(BME680_OS_2X);
  bme.setPressureOversampling(BME680_OS_4X);
  bme.setIIRFilterSize(BME680_FILTER_SIZE_3);
  bme.setGasHeater(320, 150); // Proven stable heater profile
  bmeFailStreak = 0;
  Serial.printf("BME688 initialized at 0x%02X\n", addr);
  return true;
}

bool readBMEBlocking(float &gasOhms) {
  if (!bmeOk) return false;
  if (!bme.setGasHeater(320, 150)) return false;
  if (bme.beginReading() == 0)     return false;
  delay(350);
  if (!bme.endReading() || bme.gas_resistance <= 0.0f) return false;
  gasOhms = bme.gas_resistance;
  return true;
}

// Non-blocking BME688 poller so OLED animations never freeze
void pollBMENonBlocking(unsigned long now, float elapsedSec) {
  if (!bmeOk) return;

  if (!bmePending) {
    if (bme.setGasHeater(320, 150) && bme.beginReading() != 0) {
      bmePending = true;
      bmeStartMs = now;
    } else {
      bmeFailStreak++;
      if (bmeFailStreak >= 3) {
        Serial.println("[BME] I2C write failed 3x -> falling back for this scan.");
        bmeOk = false;
      }
    }
    return;
  }

  if (now - bmeStartMs >= 350UL) {
    bmePending = false;
    if (bme.endReading() && bme.gas_resistance > 0.0f) {
      bmeFailStreak = 0;
      float w = 1.0f + (elapsedSec / 30.0f); // Weight later headspace higher
      bmeGasWeightedSum += bme.gas_resistance * w;
      bmeWeightTotal    += w;
      bmeScanSamples++;
      Serial.printf("  [%2.0fs] BME Gas: %.2f kOhms (Base: %.2f kOhms)\n",
                    elapsedSec, bme.gas_resistance / 1000.0f, baselineGas / 1000.0f);
    } else {
      bmeFailStreak++;
      Serial.printf("  [BME warn] Read failed (%d/3)\n", bmeFailStreak);
      if (bmeFailStreak >= 3) bmeOk = false;
    }
  }
}

float readTCSChannel(bool s2, bool s3) {
  digitalWrite(TCS_S2, s2 ? HIGH : LOW);
  digitalWrite(TCS_S3, s3 ? HIGH : LOW);
  delayMicroseconds(500);

  unsigned long sumUs = 0;
  int valid = 0;
  int timeouts = 0;
  for (int i = 0; i < 4; i++) {
    unsigned long us = pulseIn(TCS_OUT, LOW, 25000);
    if (us > 0) {
      sumUs += us;
      valid++;
    } else {
      timeouts++;
      if (timeouts >= 2) break; // Bail fast if TCS3200 is disconnected
    }
  }
  if (valid == 0) return 0.0f;
  return 100000.0f / ((float)sumUs / valid);
}

float readTCSClear() {
  return readTCSChannel(true, false);
}

RGBC readTCSRGBC() {
  RGBC out;
  out.r = readTCSChannel(false, false);
  out.g = readTCSChannel(true,  true);
  out.b = readTCSChannel(false, true);
  out.c = readTCSChannel(true,  false);
  out.valid = (out.r > 0.0f && out.g > 0.0f && out.b > 0.0f && out.c > 0.0f);
  return out;
}

// =========================================================================
// 6. OLED RENDERING (Gracefully skipped if OLED is disconnected)
// =========================================================================
void drawTopBar(const char* leftLabel, const char* rightLabel) {
  display.setFont(NULL);
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(2, 3);
  display.print(leftLabel);

  if (rightLabel != nullptr && rightLabel[0] != '\0') {
    int16_t x1, y1;
    uint16_t w, h;
    display.getTextBounds(rightLabel, 0, 0, &x1, &y1, &w, &h);
    display.setCursor(SCREEN_WIDTH - w - 2, 3);
    display.print(rightLabel);
  }
  display.drawFastHLine(0, 14, SCREEN_WIDTH, SSD1306_WHITE);
}

void drawCenteredFont(const char* text, int baselineY, const GFXfont* font) {
  display.setFont(font);
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  int16_t x1, y1;
  uint16_t w, h;
  display.getTextBounds(text, 0, baselineY, &x1, &y1, &w, &h);
  int16_t x = (SCREEN_WIDTH - (int16_t)w) / 2 - x1;
  display.setCursor(x, baselineY);
  display.print(text);
}

void drawCenteredSmall(const char* text, int topY) {
  display.setFont(NULL);
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  int16_t x1, y1;
  uint16_t w, h;
  display.getTextBounds(text, 0, 0, &x1, &y1, &w, &h);
  display.setCursor((SCREEN_WIDTH - (int16_t)w) / 2, topY);
  display.print(text);
}

void drawProgressBar(float progress) {
  progress = constrain(progress, 0.0f, 1.0f);
  const int barX = 8, barY = 47, barW = 112, barH = 11;
  display.drawRoundRect(barX, barY, barW, barH, 3, SSD1306_WHITE);
  int fillW = (int)(progress * (barW - 4));
  if (fillW > 0) {
    display.fillRoundRect(barX + 2, barY + 2, fillW, barH - 4, 2, SSD1306_WHITE);
  }
}

void drawIdleScreen() {
  setLed(0, 15, 0); // Dim green = ready
  if (!oledOk) return;

  const char* statusTag = (tcsOk && bmeOk) ? "50/50"
                        : (tcsOk)          ? "TCS*"
                        : (bmeOk)          ? "BME*"
                                           : "EST*";
  display.clearDisplay();
  drawTopBar("BOOK GRADER", statusTag);
  drawCenteredFont("Ready", 36, &FreeSansBold9pt7b);
  drawCenteredSmall(tcsOk ? "Insert book..." : "Press btn / 's'", 51);
  display.display();
}

void drawScanScreen(const char* phaseWord, float progress) {
  if (!oledOk) return;
  display.clearDisplay();
  drawTopBar("SCANNING", nullptr);
  drawCenteredFont(phaseWord, 36, &FreeSansBold9pt7b);
  drawProgressBar(progress);
  display.display();
}

void drawResultScreen(const GradeResult &res, int secondsTag) {
  // LED tint: green (new) -> amber (mid) -> red (ancient)
  uint8_t r = (uint8_t)(res.score100 * 0.40f);
  uint8_t g = (uint8_t)((100.0f - res.score100) * 0.35f);
  setLed(r, g, 0);

  if (!oledOk) return;

  char topLeft[16];
  char topRight[8];
  char bottomLine[24];
  snprintf(topLeft, sizeof(topLeft), "RES %s", res.modeTag);
  snprintf(topRight, sizeof(topRight), "%ds", secondsTag);
  snprintf(bottomLine, sizeof(bottomLine), "%s | %.1f/10", res.decade, res.score10);

  display.clearDisplay();
  drawTopBar(topLeft, topRight);
  drawCenteredFont(res.label, 36, &FreeSansBold9pt7b);
  drawCenteredSmall(bottomLine, 51);
  display.display();
}

// =========================================================================
// 7. 50/50 SENSOR FUSION & TIERED FALLBACK GRADING
// =========================================================================
const AgeBand& scoreToAgeBand(float score100) {
  if (score100 <= 15.0f) return AGE_BANDS[0]; // BRAND NEW
  if (score100 <= 33.0f) return AGE_BANDS[1]; // MODERN
  if (score100 <= 50.0f) return AGE_BANDS[2]; // DATED
  if (score100 <= 67.0f) return AGE_BANDS[3]; // RETRO
  if (score100 <= 84.0f) return AGE_BANDS[4]; // ANTIQUE
  return AGE_BANDS[5];                        // ANCIENT
}

GradeResult computeGrade() {
  GradeResult res;
  res.usedTcs  = (tcsScanSamples > 0 && tcsWeightTotal > 0.0f);
  res.usedBme  = (bmeScanSamples > 0 && bmeWeightTotal > 0.0f && baselineGas > 0.0f);
  res.tcsScore = 0.0f;
  res.bmeScore = 0.0f;

  if (res.usedTcs) {
    float avgYb = tcsYbWeightedSum / tcsWeightTotal;
    res.tcsScore = constrain(
      ((avgYb - TCS_YB_NEW) / (TCS_YB_OLD - TCS_YB_NEW)) * 100.0f,
      0.0f, 100.0f
    );
  }

  if (res.usedBme) {
    float avgGas   = bmeGasWeightedSum / bmeWeightTotal;
    float vocRatio = baselineGas / max(avgGas, 1.0f);
    res.bmeScore = constrain(
      ((vocRatio - BME_RATIO_NEW) / (BME_RATIO_OLD - BME_RATIO_NEW)) * 100.0f,
      0.0f, 100.0f
    );
  }

  // Tier 1: Both sensors working -> 50/50 weighted average
  if (res.usedTcs && res.usedBme) {
    res.score100 = (WEIGHT_TCS * res.tcsScore) + (WEIGHT_BME * res.bmeScore);
    res.modeTag  = "50/50";
    const AgeBand &band = scoreToAgeBand(res.score100);
    res.label  = band.label;
    res.decade = band.decade;
  }
  // Tier 2A: BME688 failed -> 100% TCS3200 yellowing estimate
  else if (res.usedTcs) {
    res.score100 = res.tcsScore;
    res.modeTag  = "TCS*";
    const AgeBand &band = scoreToAgeBand(res.score100);
    res.label  = band.label;
    res.decade = band.decade;
  }
  // Tier 2B: TCS3200 failed -> 100% BME688 VOC estimate
  else if (res.usedBme) {
    res.score100 = res.bmeScore;
    res.modeTag  = "BME*";
    const AgeBand &band = scoreToAgeBand(res.score100);
    res.label  = band.label;
    res.decade = band.decade;
  }
  // Tier 3: Last-resort demo fallback (both sensors failed or missing)
  else {
    const AgeBand &fb = DEMO_FALLBACK[demoFallbackIdx];
    res.score100 = fb.fallbackScore;
    res.modeTag  = "EST*";
    res.label    = fb.label;
    res.decade   = fb.decade;
  }

  res.score10 = constrain(1.0f + (res.score100 / 100.0f) * 9.0f, 1.0f, 10.0f);
  return res;
}

void printGradeToSerial(const GradeResult &res, int stageSec) {
  Serial.println("==================================================");
  Serial.printf("STAGE : %ds | MODE: %s\n", stageSec, res.modeTag);
  Serial.printf("RESULT: %s (%s) | Mustiness: %.1f / 10.0 (%.0f%%)\n",
                res.label, res.decade, res.score10, res.score100);
  Serial.printf("TCS3200: %s (%.1f/100, n=%d) | BME688: %s (%.1f/100, n=%d)\n",
                res.usedTcs ? "OK" : "FAIL", res.tcsScore, tcsScanSamples,
                res.usedBme ? "OK" : "FAIL", res.bmeScore, bmeScanSamples);
  Serial.println("==================================================");
}

// =========================================================================
// 8. CALIBRATION & SCAN CONTROL
// =========================================================================
void calibrateEmptyBox() {
  Serial.println("\nZeroing empty chamber baselines (TCS3200 + BME688)...");
  setLed(0, 0, 30);

  // Re-check BME688 in case a wire was re-seated
  if (!bmeOk) bmeOk = initBME688();

  float sumC = 0.0f;
  int   cntC = 0;
  float sumG = 0.0f;
  int   cntG = 0;

  // Discard 1 warm-up reading on BME688 if present
  float dummyGas = 0.0f;
  if (bmeOk) readBMEBlocking(dummyGas);

  const int steps = 5;
  for (int i = 0; i < steps; i++) {
    if (oledOk) {
      display.clearDisplay();
      drawTopBar("ZEROING", nullptr);
      drawCenteredFont("Empty box...", 36, &FreeSans9pt7b);
      drawProgressBar((float)(i + 1) / steps);
      display.display();
    }

    float cVal = readTCSClear();
    if (cVal > 0.0f) {
      sumC += cVal;
      cntC++;
    }

    float gVal = 0.0f;
    if (bmeOk && readBMEBlocking(gVal)) {
      sumG += gVal;
      cntG++;
      Serial.printf("  Base %d/%d | Clear: %.1f | Gas: %.2f kOhms\n",
                    i + 1, steps, cVal, gVal / 1000.0f);
    } else {
      Serial.printf("  Base %d/%d | Clear: %.1f | Gas: N/A\n", i + 1, steps, cVal);
      delay(200);
    }
  }

  tcsOk = (cntC > 0);
  baselineC = tcsOk ? max(sumC / cntC, 10.0f) : 175.0f;
  prevC = baselineC;

  if (cntG > 0) {
    baselineGas = sumG / cntG;
    bmeOk = true;
  } else {
    baselineGas = 0.0f;
    bmeOk = false;
  }

  Serial.printf("Baselines locked -> TCS:%s (C=%.1f) | BME:%s (Gas=%.2f kOhms)\n",
                tcsOk ? "OK" : "OFFLINE", baselineC,
                bmeOk ? "OK" : "OFFLINE", baselineGas / 1000.0f);
}

void startScan() {
  // Retry BME688 once if it previously dropped out
  if (!bmeOk && baselineGas > 0.0f) bmeOk = initBME688();

  int pick = random(NUM_RANDOM_WORDS);
  if (pick == lastWordIndex) pick = (pick + 1) % NUM_RANDOM_WORDS;
  lastWordIndex   = pick;
  activeThirdWord = RANDOM_WORDS[pick];

  currentState      = STATE_SCANNING;
  scanStartMs       = millis();
  lastSampleMs      = 0;
  lastDrawMs        = 0;
  detectStartMs     = 0;
  clearStartMs      = 0;
  displayedStageSec = 0;

  bmePending        = false;
  bmeFailStreak     = 0;
  tcsYbWeightedSum  = 0.0f;
  tcsWeightTotal    = 0.0f;
  tcsScanSamples    = 0;
  bmeGasWeightedSum = 0.0f;
  bmeWeightTotal    = 0.0f;
  bmeScanSamples    = 0;

  setLed(0, 0, 35); // Blue = scanning
  Serial.printf("\n>>> SCAN STARTED (%s)\n", activeThirdWord);
}

void sampleTCSDuringScan(float elapsedSec) {
  RGBC rgbc = readTCSRGBC();
  if (!rgbc.valid) return;

  float ybRatio = ((rgbc.r + rgbc.g) * 0.5f) / max(rgbc.b, 0.1f);
  tcsYbWeightedSum += ybRatio;
  tcsWeightTotal   += 1.0f;
  tcsScanSamples++;

  Serial.printf("  [%2.0fs] TCS R:%.0f G:%.0f B:%.0f C:%.0f -> Y/B:%.2f\n",
                elapsedSec, rgbc.r, rgbc.g, rgbc.b, rgbc.c, ybRatio);
}

void finishResultAndResetToIdle() {
  if (tcsScanSamples == 0 && bmeScanSamples == 0 && demoFallbackIdx < DEMO_LAST_IDX) {
    demoFallbackIdx++;
  }
  currentState  = STATE_IDLE;
  detectStartMs = 0;
  clearStartMs  = 0;
  bmePending    = false;
  drawIdleScreen();
  Serial.println("Returned to IDLE. Ready for next book.\n");
}

// =========================================================================
// 9. SETUP & MAIN LOOP
// =========================================================================
void setup() {
  Serial.begin(115200);
  delay(800);
  randomSeed(esp_random());

  pinMode(BUTTON_PIN, INPUT_PULLUP);
  pinMode(TCS_S0,  OUTPUT);
  pinMode(TCS_S1,  OUTPUT);
  pinMode(TCS_S2,  OUTPUT);
  pinMode(TCS_S3,  OUTPUT);
  pinMode(TCS_LED, OUTPUT);
  pinMode(TCS_OUT, INPUT);

  digitalWrite(TCS_S0,  HIGH); // 20% frequency scaling
  digitalWrite(TCS_S1,  LOW);
  digitalWrite(TCS_LED, HIGH); // Turn on TCS3200 white LEDs

  Wire.begin(SDA_PIN, SCL_PIN);
  Wire.setClock(50000); // 50 kHz for stable shared stripboard I2C bus

  Serial.println("\n=== BOOK MUSTINESS GRADER (FINAL 50/50 FUSION) ===");
  for (uint8_t addr = 1; addr < 127; addr++) {
    if (i2cPing(addr)) Serial.printf("  I2C device found at 0x%02X\n", addr);
  }

  if (i2cPing(OLED_ADDR) && display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)) {
    oledOk = true;
    display.clearDisplay();
    display.display();
    Serial.println("OLED SSD1306 OK at 0x3C");
  } else {
    Serial.println("OLED not detected -> running in Serial + LED mode.");
  }

  bmeOk = initBME688();
  if (!bmeOk) Serial.println("BME688 not detected -> TCS/demo fallbacks active.");

  calibrateEmptyBox();
  currentState = STATE_IDLE;
  drawIdleScreen();
  Serial.println("READY. Commands: 's'=scan, 'z'=re-zero, 'r'=reset idle/demo\n");
}

void loop() {
  unsigned long now = millis();

  // Manual button trigger (GP11 -> GND)
  if (digitalRead(BUTTON_PIN) == LOW) {
    delay(50);
    if (digitalRead(BUTTON_PIN) == LOW) {
      while (digitalRead(BUTTON_PIN) == LOW) delay(10);
      if (currentState == STATE_IDLE)        startScan();
      else if (currentState == STATE_RESULT) finishResultAndResetToIdle();
    }
  }

  // Serial commands ('s'/'t' = force scan, 'z' = re-zero, 'r' = reset)
  if (Serial.available()) {
    char cmd = Serial.read();
    if (cmd == 's' || cmd == 'S' || cmd == 't' || cmd == 'T') {
      startScan();
    } else if (cmd == 'z' || cmd == 'Z') {
      calibrateEmptyBox();
      currentState = STATE_IDLE;
      drawIdleScreen();
    } else if (cmd == 'r' || cmd == 'R') {
      demoFallbackIdx = 0;
      finishResultAndResetToIdle();
      Serial.println("Demo fallback index reset to Book #1.");
    }
  }

  // ----------------------- STATE: IDLE -----------------------------------
  if (currentState == STATE_IDLE) {
    if (tcsOk && (now - lastSampleMs >= 250UL)) {
      lastSampleMs = now;
      float curC  = readTCSClear();
      if (curC <= 0.0f) return;

      float ratio = curC / baselineC;
      float delta = fabsf(curC - prevC) / max(curC, 10.0f);
      prevC = curC;

      if (ratio >= TRIGGER_MULT && delta <= STABLE_PCT) {
        if (detectStartMs == 0) detectStartMs = now;
        if (now - detectStartMs >= SETTLE_MS) startScan();
      } else {
        detectStartMs = 0;
      }
    }
    return;
  }

  // ----------------------- STATE: SCANNING (0..15s) ----------------------
  if (currentState == STATE_SCANNING) {
    unsigned long elapsed = now - scanStartMs;
    float elapsedSec = elapsed / 1000.0f;

    // Sample BME688 non-blockingly and TCS3200 once per second
    pollBMENonBlocking(now, elapsedSec);
    if (now - lastSampleMs >= 1000UL) {
      lastSampleMs = now;
      sampleTCSDuringScan(elapsedSec);
    }

    // Complete 15-second primary scan
    if (elapsed >= 15000UL) {
      currentState      = STATE_RESULT;
      displayedStageSec = 15;
      clearStartMs      = 0;
      lastSampleMs      = now;

      GradeResult res = computeGrade();
      drawResultScreen(res, 15);
      printGradeToSerial(res, 15);
      return;
    }

    // Smooth OLED progress animation
    if (now - lastDrawMs >= 80UL) {
      lastDrawMs = now;
      const char* word = "Looking...";
      if (elapsed >= 10000UL)     word = activeThirdWord;
      else if (elapsed >= 5000UL) word = "Smelling...";
      drawScanScreen(word, (float)elapsed / 15000.0f);
    }
    return;
  }

  // ----------------------- STATE: RESULT (refines at 30s & 60s) ----------
  if (currentState == STATE_RESULT) {
    unsigned long elapsed = now - scanStartMs;
    float elapsedSec = elapsed / 1000.0f;

    // Continue refining gas & colour readings up to 60s while book stays in
    if (elapsed <= 60500UL) {
      pollBMENonBlocking(now, elapsedSec);
      if (now - lastSampleMs >= 1500UL) {
        lastSampleMs = now;
        sampleTCSDuringScan(elapsedSec);
      }
    }

    if (displayedStageSec == 15 && elapsed >= 30000UL) {
      displayedStageSec = 30;
      GradeResult res = computeGrade();
      drawResultScreen(res, 30);
      printGradeToSerial(res, 30);
    } else if (displayedStageSec == 30 && elapsed >= 60000UL) {
      displayedStageSec = 60;
      GradeResult res = computeGrade();
      drawResultScreen(res, 60);
      printGradeToSerial(res, 60);
    }

    // Auto-clear when book is removed (when TCS3200 is active)
    if (tcsOk && (now - lastSampleMs >= 300UL)) {
      float curC  = readTCSClear();
      float ratio = (curC > 0.0f) ? (curC / baselineC) : 99.0f;
      if (ratio <= CLEAR_MULT) {
        if (clearStartMs == 0) clearStartMs = now;
        if (now - clearStartMs >= CLEAR_MS) {
          prevC = curC;
          finishResultAndResetToIdle();
        }
      } else {
        clearStartMs = 0;
      }
    }
  }
}