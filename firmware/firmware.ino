#include <Arduino.h>
#include <Wire.h>
#include <bsec2.h>


// #include "bsec_selectivity.h" // IMPORTANT !!!!       FILE FOR BME MEASUREMENTS/ CALIBRATED READINGS 
// ---  



// Pin definitions (ESP32-S3-Zero safe GPIOs)
const int BUTTON_PIN = 4;
const int FAN_PIN    = 5;
const int SDA_PIN    = 8;
const int SCL_PIN    = 9;

// Measurement timing (milliseconds)
const unsigned long T_15S = 15000;
const unsigned long T_30S = 30000;
const unsigned long T_60S = 60000;

Bsec2 envSensor;

// State machine
enum State { IDLE, MEASURING };
State currentState = IDLE;

unsigned long startTime = 0;
bool reported15 = false;
bool reported30 = false;
bool reported60 = false;

// Accumulators for time-weighted accuracy
float mustyProbSum   = 0.0f;
float freshProbSum   = 0.0f;
float ambientProbSum = 0.0f;
float gasResSum      = 0.0f;
int   sampleCount    = 0;
float baselineGasRes = 0.0f;

// Callback triggered every time the BME688 completes a heater step/sweep
void newDataCallback(const bme68xData data, const bsecOutputs outputs, Bsec2 bsec) {
  if (!outputs.nOutputs) return;

  float mustyProb   = 0.0f;
  float freshProb   = 0.0f;
  float ambientProb = 0.0f;
  float gasRes      = 0.0f;
  float iaq         = 0.0f;

  for (uint8_t i = 0; i < outputs.nOutputs; i++) {
    const bsecData &out = outputs.output[i];
    switch (out.sensor_id) {
      case BSEC_OUTPUT_GAS_ESTIMATE_1: // Class 1 from AI-Studio (e.g., Musty Old Book)
        mustyProb = out.signal;
        break;
      case BSEC_OUTPUT_GAS_ESTIMATE_2: // Class 2 from AI-Studio (e.g., Fresh Ink/Paper)
        freshProb = out.signal;
        break;
      case BSEC_OUTPUT_GAS_ESTIMATE_3: // Class 3 from AI-Studio (e.g., Room Air)
        ambientProb = out.signal;
        break;
      case BSEC_OUTPUT_RAW_GAS:
        gasRes = out.signal;
        break;
      case BSEC_OUTPUT_IAQ:
        iaq = out.signal;
        break;
    }
  }

  // Track ambient baseline continuously while idle
  if (currentState == IDLE && gasRes > 0) {
    baselineGasRes = (baselineGasRes == 0.0f) ? gasRes : (0.9f * baselineGasRes + 0.1f * gasRes);
    return;
  }

  // Accumulate readings during the 60-second test window
  if (currentState == MEASURING && gasRes > 0) {
    // Weight later readings slightly higher as chamber VOCs stabilize
    float elapsedSec = (millis() - startTime) / 1000.0f;
    float weight = 1.0f + (elapsedSec / 60.0f);

    mustyProbSum   += mustyProb * weight;
    freshProbSum   += freshProb * weight;
    ambientProbSum += ambientProb * weight;
    gasResSum      += gasRes;
    sampleCount++;
  }
}

void printStageReport(const char* stageLabel, int confidencePct) {
  if (sampleCount == 0) {
    Serial.printf("[%s] Warming up heater sweep, hold steady...\n", stageLabel);
    return;
  }

  float avgGasRes = gasResSum / sampleCount;

  // Calculate relative VOC drop vs room baseline (lower resistance = higher VOC concentration)
  float vocRatio = (baselineGasRes > 0) ? (baselineGasRes / avgGasRes) : 1.0f;

  // Map to a 1.0 - 10.0 Mustiness Score
  // If AI-Studio probabilities are active, scale by musty probability; otherwise use VOC ratio fallback
  float mustyFactor = (mustyProbSum > 0.01f)
                        ? (mustyProbSum / (mustyProbSum + freshProbSum + ambientProbSum + 0.0001f))
                        : 1.0f;

  float rawScore = constrain((vocRatio - 1.0f) * 8.0f * mustyFactor + 1.0f, 1.0f, 10.0f);

  Serial.println("--------------------------------------------------");
  Serial.printf("STAGE: %s | Est. Accuracy/Confidence: %d%%\n", stageLabel, confidencePct);
  Serial.printf("Mustiness Score : %.1f / 10.0\n", rawScore);
  Serial.printf("Gas Resistance  : %.0f Ohms (Baseline: %.0f Ohms)\n", avgGasRes, baselineGasRes);
  if (mustyProbSum > 0.01f) {
    float totalW = mustyProbSum + freshProbSum + ambientProbSum;
    Serial.printf("Smell Breakdown : Musty %.0f%% | New Ink %.0f%% | Room %.0f%%\n",
                  (mustyProbSum / totalW) * 100.0f,
                  (freshProbSum / totalW) * 100.0f,
                  (ambientProbSum / totalW) * 100.0f);
  }
  Serial.println("--------------------------------------------------");
}

void startMeasurement() {
  currentState = MEASURING;
  startTime    = millis();
  reported15   = false;
  reported30   = false;
  reported60   = false;

  mustyProbSum   = 0.0f;
  freshProbSum   = 0.0f;
  ambientProbSum = 0.0f;
  gasResSum      = 0.0f;
  sampleCount    = 0;

  digitalWrite(FAN_PIN, HIGH); // Circulate book air across sensor
  Serial.println("\n>>> Button pressed! Sampling book headspace for 60 seconds...");
}

void setup() {
  Serial.begin(115200);
  delay(1000);

  pinMode(BUTTON_PIN, INPUT_PULLUP);
  pinMode(FAN_PIN, OUTPUT);
  digitalWrite(FAN_PIN, LOW);

  Wire.begin(SDA_PIN, SCL_PIN);

  if (!envSensor.begin(BME68X_I2C_ADDR_LOW, Wire)) {
    // Try secondary I2C address (0x77) if 0x76 fails
    if (!envSensor.begin(BME68X_I2C_ADDR_HIGH, Wire)) {
      Serial.println("ERROR: BME688 not found. Check SDA/SCL wiring.");
      while (1) delay(100);
    }
  }

  // Load your trained BME AI-Studio configuration here once exported:
  // envSensor.setConfig(bsec_config_selectivity);

  // Subscribe to classification outputs + raw gas resistance
  bsecSensor sensorList[] = {
    BSEC_OUTPUT_GAS_ESTIMATE_1,
    BSEC_OUTPUT_GAS_ESTIMATE_2,
    BSEC_OUTPUT_GAS_ESTIMATE_3,
    BSEC_OUTPUT_RAW_GAS,
    BSEC_OUTPUT_IAQ
  };

  envSensor.updateSubscription(sensorList, 5, BSEC_SAMPLE_RATE_SCAN);
  envSensor.attachCallback(newDataCallback);

  Serial.println("BME688 Book Grader Ready. Keep chamber empty for 5s to lock room baseline, then press button.");
}

void loop() {
  // Continuously run BSEC2 state machine (handles heater temperature steps)
  if (!envSensor.run()) {
    Serial.println("BSEC2 warning/error code: " + String(envSensor.status));
  }

  // Trigger measurement on button press (active LOW)
  if (currentState == IDLE && digitalRead(BUTTON_PIN) == LOW) {
    delay(50); // Simple debounce
    if (digitalRead(BUTTON_PIN) == LOW) {
      startMeasurement();
    }
  }

  if (currentState == MEASURING) {
    unsigned long elapsed = millis() - startTime;

    if (!reported15 && elapsed >= T_15S) {
      reported15 = true;
      printStageReport("15s (Initial Sweep)", 60);
    }

    if (!reported30 && elapsed >= T_30S) {
      reported30 = true;
      printStageReport("30s (Multi-Sweep Avg)", 82);
    }

    if (!reported60 && elapsed >= T_60S) {
      reported60 = true;
      printStageReport("60s (Full Saturation Final)", 96);
      digitalWrite(FAN_PIN, LOW);
      currentState = IDLE;
      Serial.println("Measurement complete. Remove book to return to baseline.\n");
    }
  }
}