## description  
The device is a clear acrylic enclosure, that measures a book’s age by sensing the colour of the pages (white for fresh, new books and yellowed for old ones) with a DFROBOT TCS3200, and the VOCs and VSCs with a Bosch BME688 which used Bosch’s Ai studio software to take sample readings of real books of various ages. As paper breaks down it releases chemicals that cause the musty or woody old smell that the BME gas sensor picks up on. Its also sensitive to VSCs – gases linked to dampness, mould, bacteria, and organic decay.

By using both sensors the device can relatively accurately distinguish a fresh smelling (fairly pungent) white book being newer than a pungent, musty old yellow one.

A JMDO 96c LCD screen shows progress and a classification by decade, such as “BRAND NEW” (2020S), “VINTAGE” (1970s), “ANCIENT” (50s or older), and more. 

---

## video demo  
[![Demo Video](https://www.youtube.com/watch?v=ICjffOOV-yk)](https://www.youtube.com/watch?v=ICjffOOV-yk)

https://youtu.be/ICjffOOV-yk
---

## install libs:  
arduino-cli lib install "BME68x Sensor library"
arduino-cli lib install "BSEC2 Software Library"
arduino-cli lib install "Adafruit SSD1306"
arduino-cli lib install "Adafruit GFX Library"
  
[arduino-cli and esp32 library need to be installed]  

---  
  
## compile and run on esp32:
[plug in to COM3 port with arduino-cli and esp32 library installed]
cd firmware
arduino-cli compile --upload -p COM3 --fqbn esp32:esp32:waveshare_esp32_s3_zero .
arduino-cli monitor -p COM3 -c baudrate=115200
  
---
  
## bill of materials    
- DFRobot Breakout (TCS3200 / SEN0101)  
- acrylic pieces in /hardware/laser cutting/ , assembled airtight with glue  
- (optional) sensor housing in /hardware  
- Bosch BME688  
- Waveshare ESP32 Zero  
- jmdo 96c screen
- jumper wires
