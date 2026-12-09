## install libs:  
arduino-cli lib install "BME68x Sensor library"
arduino-cli lib install "BSEC2 Software Library"
arduino-cli lib install "Adafruit SSD1306"
arduino-cli lib install "Adafruit GFX Library"
  
---  
  
## compile and run on esp32:
arduino-cli compile --fqbn esp32:esp32:waveshare_esp32_s3_zero .  
  
---
  
## bill of materials    
- DFRobot Breakout (TCS3200 / SEN0101)  
- acrylic pieces in hardware/laser cutting/ , assembled airtight with glue  
- Bosch BME688  
- Waveshare ESP32 Zero  
- jmdo 96c screen
- jumper wires
