#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_BME680.h>

const int SDA_PIN    = 8;
const int SCL_PIN    = 9;
const int BUTTON_PIN = 11; // Change to 4 if your button is on GP4

// =========================================================================
// CALIBRATION THRESHOLDS (Adjust after testing your 3 demo books)
// vocRatio = empty-chamber baseline / book gas resistance
// 1.00 = identical to empty box; higher number = stronger smell
// =========================================================================
const float THRESH_NEW_MAX   = 1.15f; // Below this -> BRAND NEW / MODERN
const float THRESH_RETRO_MAX = 1.45f; // Between NEW and RETRO -> RETRO / DATED
                                      // Above RETRO -> ANCIENT / MUSTY

Adafruit_BME680 bme(&Wire);
float baseGas = 0.0f; // Empty-chamber baseline in Ohms

bool readGas(float &gasOhms) {
  bme.setGasHeater(320, 150); // Proven setting from burn-in
  if (!bme.performReading()) {
    Serial.println("  [Debug] performReading() returned false");
    return false;
  }
  gasOhms = bme.gas_resistance;
  if (gasOhms <= 0.0f) {
    Serial.println("  [Debug] gas_resistance is 0 (heater warming up)");
    return false;
  }
  return true;
}

bool calibrateBaseline() {
  Serial.println("\nZeroing empty chamber baseline (~10 seconds)...");
  float sum = 0.0f;
  int count = 0;

  // Discard first 2 readings while hotplate stabilizes
  float g = 0.0f;
  for (int i = 0; i < 2; i++) {
    readGas(g);
    delay(500);
  }

  for (int i = 0; i < 6; i++) {
    if (readGas(g)) {
      sum += g;
      count++;
      Serial.printf("  Baseline %d/6 | Gas: %.2f kOhms\n", i + 1, g / 1000.0f);
    }
    delay(800);
  }

  if (count == 0) {
    Serial.println("ERROR: Baseline failed (0 valid readings). Send 'z' + Enter to retry.");
    return false;
  }

  baseGas = sum / count;
  Serial.printf("Baseline locked! Empty chamber: %.2f kOhms\n", baseGas / 1000.0f);
  return true;
}

const char* classifyBook(float vocRatio) {
  if (vocRatio < THRESH_NEW_MAX)   return "BRAND NEW / MODERN";
  if (vocRatio < THRESH_RETRO_MAX) return "RETRO / DATED";
  return "ANCIENT / MUSTY";
}

void printStage(const char* label, int confidencePct, float avgGas) {
  float vocRatio = (avgGas > 0.0f) ? (baseGas / avgGas) : 1.0f;
  float score10  = constrain(((vocRatio - 1.0f) / 0.8f) * 9.0f + 1.0f, 1.0f, 10.0f);

  Serial.println("==================================================");
  Serial.printf("STAGE : %s (Confidence: %d%%)\n", label, confidencePct);
  Serial.printf("RESULT: %s  |  Score: %.1f / 10.0\n", classifyBook(vocRatio), score10);
  Serial.printf("DATA  : vocRatio=%.2f | Avg=%.2f kOhms (Base=%.2f kOhms)\n",
                vocRatio, avgGas / 1000.0f, baseGas / 1000.0f);
  Serial.println("==================================================");
}

void runBookScan() {
  if (baseGas <= 0.0f) {
    Serial.println("Cannot scan yet — baseline is 0. Empty the chamber and send 'z' + Enter first.");
    return;
  }

  Serial.println("\n>>> SCAN STARTED! Keep book in chamber for 60 seconds...");
  unsigned long startMs = millis();

  bool r15 = false, r30 = false, r60 = false;
  float wSum = 0.0f, wTotal = 0.0f;

  while (!r60) {
    float g = 0.0f;
    if (readGas(g)) {
      float elapsedSec = (millis() - startMs) / 1000.0f;
      // Weight later readings more heavily as chamber VOCs build up
      float w = 1.0f + (elapsedSec / 30.0f);
      wSum   += g * w;
      wTotal += w;

      Serial.printf("  [%2.0fs] Gas: %6.2f kOhms (ratio: %.2fx)\n",
                    elapsedSec, g / 1000.0f, baseGas / g);
    }

    unsigned long elapsed = millis() - startMs;
    if (!r15 && elapsed >= 15000 && wTotal > 0.0f) {
      r15 = true;
      printStage("15s Preview", 60, wSum / wTotal);
    }
    if (!r30 && elapsed >= 30000 && wTotal > 0.0f) {
      r30 = true;
      printStage("30s Stabilizing", 82, wSum / wTotal);
    }
    if (!r60 && elapsed >= 60000 && wTotal > 0.0f) {
      r60 = true;
      printStage("60s Final Reading", 96, wSum / wTotal);
    }

    delay(1000);
  }

  Serial.println("Scan complete. Remove book, air out chamber, then press button (or send 's') for next book.");
  Serial.println("(Send 'z' + Enter in Serial Monitor to re-zero baseline in empty chamber.)\n");
}

void setup() {
  Serial.begin(115200);
  delay(1500);

  pinMode(BUTTON_PIN, INPUT_PULLUP);
  Wire.begin(SDA_PIN, SCL_PIN);

  while (true) {
    Serial.println("Scanning I2C (GP8=SDA, GP9=SCL)...");
    bool found77 = false, found76 = false;
    for (byte addr = 1; addr < 127; addr++) {
      Wire.beginTransmission(addr);
      if (Wire.endTransmission() == 0) {
        Serial.printf("  Found device at 0x%02X\n", addr);
        if (addr == 0x77) found77 = true;
        if (addr == 0x76) found76 = true;
      }
    }

    if (found77 && bme.begin(0x77)) {
      Serial.println("BME688 OK at 0x77!");
      break;
    } else if (found76 && bme.begin(0x76)) {
      Serial.println("BME688 OK at 0x76!");
      break;
    }

    Serial.println("BME688 not found — retrying in 2s...");
    delay(2000);
  }

  bme.setTemperatureOversampling(BME680_OS_8X);
  bme.setHumidityOversampling(BME680_OS_2X);
  bme.setPressureOversampling(BME680_OS_4X);
  bme.setIIRFilterSize(BME680_FILTER_SIZE_3);

  calibrateBaseline();
  Serial.println("\nREADY: Place book in chamber and press button (or type 's' + Enter to scan).");
}

void loop() {
  if (digitalRead(BUTTON_PIN) == LOW) {
    delay(50);
    if (digitalRead(BUTTON_PIN) == LOW) {
      runBookScan();
    }
  }

  if (Serial.available()) {
    char c = Serial.read();
    if (c == 's' || c == 'S') {
      runBookScan();
    } else if (c == 'z' || c == 'Z') {
      calibrateBaseline();
    }
  }
}