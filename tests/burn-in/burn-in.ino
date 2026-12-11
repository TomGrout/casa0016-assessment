#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_BME680.h>

const int SDA_PIN = 8;
const int SCL_PIN = 9;
const int LED_PIN = 21; // Built-in WS2812 RGB LED on ESP32-S3-Zero

Adafruit_BME680 bme(&Wire);
bool sensorReady = false;

void flashLED(uint8_t r, uint8_t g, uint8_t b, int ms = 120) {
  rgbLedWrite(LED_PIN, r, g, b);
  delay(ms);
  rgbLedWrite(LED_PIN, 0, 0, 0);
}

bool initSensor() {
  if (!bme.begin(0x77)) return false;
  bme.setTemperatureOversampling(BME680_OS_8X);
  bme.setHumidityOversampling(BME680_OS_2X);
  bme.setPressureOversampling(BME680_OS_4X);
  bme.setIIRFilterSize(BME680_FILTER_SIZE_3);
  bme.setGasHeater(320, 150);
  return true;
}

void setup() {
  Serial.begin(115200);
  Wire.begin(SDA_PIN, SCL_PIN);
  sensorReady = initSensor();
}

void loop() {
  // Auto-retry if BME688 wasn't found or lost contact
  if (!sensorReady) {
    flashLED(40, 0, 0, 300); // Red blink = loose wire, retrying
    Serial.println("BME688 not found — retrying...");
    sensorReady = initSensor();
    delay(1700);
    return;
  }

  if (!bme.performReading()) {
    flashLED(40, 0, 0, 300); // Red blink = read failed, re-init
    Serial.println("Reading failed — reconnecting...");
    sensorReady = false;
    delay(1000);
    return;
  }

  // Green blink = heater ran & reading succeeded
  flashLED(0, 30, 0, 100);

  unsigned long mins = millis() / 60000;
  Serial.printf("[%lu min] Temp: %.1f C | Hum: %.1f %% | Gas: %.2f kOhms\n",
                mins, bme.temperature, bme.humidity, bme.gas_resistance / 1000.0);

  delay(3000);
}