## description  
The device is a clear acrylic enclosure, that measures a book’s age by sensing the colour of the pages (white for fresh, new books and yellowed for old ones) with a DFROBOT TCS3200, and the VOCs and VSCs with a Bosch BME688 which used Bosch’s Ai studio software to take sample readings of real books of various ages. As paper breaks down it releases chemicals that cause the musty or woody old smell that the BME gas sensor picks up on. Its also sensitive to VSCs - gases linked to dampness, mould, bacteria, and organic decay.

By using both sensors the device can relatively accurately distinguish a fresh smelling (fairly pungent) white book being newer than a pungent, musty old yellow one.

A JMDO 96c LCD screen shows progress and a classification by decade, such as “BRAND NEW” (2020s), “VINTAGE” (1970s), “ANCIENT” (50s or older), and more.  

---

## video demo  
[![Demo Video](https://www.youtube.com/watch?v=ICjffOOV-yk)](https://www.youtube.com/watch?v=ICjffOOV-yk)

https://youtu.be/ICjffOOV-yk
---

## install libs:  
[arduino-cli and esp32 library need to be installed in your system]  

arduino-cli lib install "BME68x Sensor library"  
arduino-cli lib install "BSEC2 Software Library"  
arduino-cli lib install "Adafruit SSD1306"  
arduino-cli lib install "Adafruit GFX Library"  
  
---
  
## bill of materials    
- 400x600mm clear acrylic  
- 300x300mm black acrylic  
- 55g PLA (any colour)  
- Bosch BME688  
- Waveshare ESP32 Zero   
- DFRobot Breakout (TCS3200 / SEN0101)  
- jmdo 96c lcd screen  
- jumper wires  
- usb-c to usb-a or usb-c lead  
- acrylic superglue or gorilla glue  

## equipment needed  
- 3D printer, min. bed size 50x60mm  
- laser cutter, min. bed size 400x600mm  

--- 

## assembly instructions  
### step 1: Laser Cutting  
prepare your laser cutter with CLEAR acrylic and set to cut the file:  
hardware/outer enclosure (laser cut acrylic pieces)/sheet1_CLEAR_600x400_ALL-PARTS.svg

prepare your laser cutter with BLACK acrylic and set to cut the file:  
hardware/outer enclosure (laser cut acrylic pieces)/sheet2_BLACK_600x400_base.svg

glue clear pieces onto black base as shown in the images in documentation/week 3(30-11-2026), enclosure-dimensions + sketch.


### step 2: 3D Printing  
print the files in hardware/inner supports & hardware/inner enclosure (sensor housing strip), using PLA (preferably black to aid colour sensor readings)  

glue lid supports, pull tab and inner sensor housing as seen in images/entire-enclosure.jpg and images/inner-sensor-housing.jpg  


### step 3: Component Wiring  
follow the wiring diagram in resources/wiring-diagram to build the sensor system  
orient it so it fits within the 3D printed sensor housing  
plug the esp32 with the usb-c and power at a wall socket  


### step 4: Gas Sensor Burn-in  
[run in terminal]:  
cd tests/burn-in  
arduino-cli compile --upload -p COM3 --fqbn esp32:esp32:waveshare_esp32_s3_zero .  
arduino-cli monitor -p COM3 -c baudrate=115200  


wait 5-10 hours, leaving the bme688 powered, in order for it to calibrate to the surrounding air  

### step 5: Age Profiles
Run the below commands once each AFTER placing a matching book (you must know its age beforehand for calibration purposes) over the powered sensor enclosure, inside the main enclosure with the lid closed  

[bash]
cd tests/calibration  

1. Flash `bme_logger/bme_logger.ino` to the Waveshare ESP32-S3-Zero (`esp32:esp32:waveshare_esp32_s3_zero`).
2. Run `record_bmerawdata.py` once per class:  
IMPORTANT - swap books over in between running these files one at a time, wait 2 minutes each while running, and allow 30 seconds in between running each file (after removing book)  
   [bash]  
   python record_bmerawdata.py COM3 1_room_air.bmerawdata 10  
   python record_bmerawdata.py COM3 2_brand_new.bmerawdata 10  
   python record_bmerawdata.py COM3 3_retro.bmerawdata 10  
   python record_bmerawdata.py COM3 4_ancient.bmerawdata 10  


This should result in the python script creating 4 files:
1. `1_room_air.bmerawdata` - Empty sealed enclosure baseline  
2. `2_brand_new.bmerawdata` - Modern/new book  
3. `3_retro.bmerawdata` - Mid-age / retro book  
4. `4_ancient.bmerawdata` - Aged / musty book  


### step 6: Bosch AI studio  
follow step 5-8 in this tutorial, using your newly created .bmerawdata files:  
https://www.bosch-sensortec.com/software/bme/docs/overview/getting-started.html#step-5-import-label-the-data

### final step: Run the Code
compile and run on esp32:
[plug in to COM3 port with arduino-cli and esp32 library installed]
cd firmware
arduino-cli compile --upload -p COM3 --fqbn esp32:esp32:waveshare_esp32_s3_zero .
arduino-cli monitor -p COM3 -c baudrate=115200

---  