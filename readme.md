## install libs:  
arduino-cli lib install "BME68x Sensor library"
arduino-cli lib install "BSEC2 Software Library"
arduino-cli lib install "Adafruit SSD1306"
arduino-cli lib install "Adafruit GFX Library"


## compile and run on esp32:
arduino-cli compile --fqbn esp32:esp32:waveshare_esp32_s3_zero .  

