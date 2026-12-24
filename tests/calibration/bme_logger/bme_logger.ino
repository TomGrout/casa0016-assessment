#include <Arduino.h>
#include <Wire.h>
#include "bme68xLibrary.h"

const int SDA_PIN = 8;
const int SCL_PIN = 9;

Bme68x bme;

// Bosch HP-354 temperatures (C) and durations (ms) for Sequential Mode
uint16_t tempProf[10] = {320, 100, 100, 100, 200, 200, 200, 320, 320, 320};
uint16_t durProf[10]  = {700, 280, 1400, 4000, 700, 700, 700, 700, 700, 700};

unsigned long lastDataTime = 0;

void setup() {
  Serial.begin(115200);
  delay(1500);

  Wire.begin(SDA_PIN, SCL_PIN);
  Wire.setClock(100000);

  bme.begin(0x77, Wire);
  if (bme.checkStatus() == BME68X_ERROR) {
    Serial.println("ERROR: BME688 not found at 0x77");
    while (1) delay(1000);
  }

  bme.setTPH();
  bme.setSeqSleep(BME68X_ODR_NONE);
  bme.setHeaterProf(tempProf, durProf, 10);
  bme.setOpMode(BME68X_SEQUENTIAL_MODE);

  Serial.println("READY");
  lastDataTime = millis();
}

void loop() {
  bme68xData data;
  uint8_t nFieldsLeft = 0;

  delay(100);
  if (bme.fetchData()) {
    do {
      nFieldsLeft = bme.getData(data);
      if (data.status & BME68X_NEW_DATA_MSK) {
        lastDataTime = millis();
        Serial.printf("%lu,%.2f,%.2f,%.2f,%.2f,%u\n",
                      millis(),
                      data.temperature,
                      data.pressure / 100.0f,
                      data.humidity,
                      data.gas_resistance,
                      data.gas_index);
      }
    } while (nFieldsLeft);
  } else if (millis() - lastDataTime > 5000) {
    Serial.printf("Waiting... bme.status=%d\n", bme.status);
    lastDataTime = millis();
  }
}