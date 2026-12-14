#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_BME680.h>

const int SDA_PIN = 8;
const int SCL_PIN = 9;

Adafruit_BME680 bme(&Wire);

void setup() {
  Serial.begin(115200);
  delay(1500);
  Wire.begin(SDA_PIN, SCL_PIN);

  Serial.println("Scanning I2C on GP8 (SDA) / GP9 (SCL)...");
  int found = 0;
  for (byte addr = 1; addr < 127; addr++) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() == 0) {
      Serial.printf("  Found device at 0x%02X\n", addr);
      found++;
    }
  }
  if (found == 0) Serial.println("  No I2C devices found.");

  if (bme.begin(0x77))      Serial.println("BME688 OK at 0x77");
  else if (bme.begin(0x76)) Serial.println("BME688 OK at 0x76 (SDO is grounded)");
  else                      Serial.println("BME688 not found at 0x77 or 0x76");
}

void loop() {}