import sys
import time
import json
import serial
from datetime import datetime, timezone

if len(sys.argv) < 4:
    print("Usage: python record_bmerawdata.py <COM_PORT> <OUTPUT_FILE> <MINUTES>")
    print("Example: python record_bmerawdata.py COM3 1_room_air.bmerawdata 10")
    sys.exit(1)

port = sys.argv[1]
out_file = sys.argv[2]
duration_sec = float(sys.argv[3]) * 60.0

rows = []
print(f"Connecting to {port} for {sys.argv[3]} minutes -> {out_file}")

# Prevent pyserial from asserting DTR/RTS and resetting the ESP32-S3
ser = serial.Serial()
ser.port = port
ser.baudrate = 115200
ser.timeout = 2
ser.dtr = False
ser.rts = False
ser.open()

time.sleep(1.5)
ser.reset_input_buffer()

start_wall = time.time()
start_iso = datetime.now(timezone.utc).isoformat()
non_csv_seen = 0

try:
    while (time.time() - start_wall) < duration_sec:
        raw = ser.readline()
        line = raw.decode("utf-8", errors="ignore").strip()

        if not line:
            if len(rows) == 0 and (time.time() - start_wall) > 20:
                print("\nERROR: No data received after 20 seconds. Check serial connection.")
                sys.exit(1)
            continue

        parts = line.split(",")
        if len(parts) != 6:
            non_csv_seen += 1
            if non_csv_seen <= 5:
                print(f"  [ESP32 msg] {line}")
            continue

        try:
            ms   = int(parts[0])
            temp = float(parts[1])
            pres = float(parts[2])
            hum  = float(parts[3])
            gas  = float(parts[4])
            step = int(parts[5])
        except ValueError:
            continue

        rtc = int(time.time())
        rows.append([0, 123456789, ms, rtc, temp, pres, hum, gas, step, 1, 0, 0])
        elapsed = int(time.time() - start_wall)

        if len(rows) == 1:
            print(f"  First reading received! Step {step} | Gas: {gas/1000:.1f} kOhms")
        elif step == 9:
            print(f"[{elapsed:4d}s / {int(duration_sec)}s] Sweeps: {len(rows)//10} | Gas(step 9): {gas/1000:.1f} kOhms")
except KeyboardInterrupt:
    print("\nStopped early by user—saving collected data...")
finally:
    ser.close()

bmeraw = {
    "configHeader": {
        "dateCreated": start_iso,
        "appVersion": "2.3.2",
        "boardType": "board_8",
        "boardMode": "burn_in",
        "boardLayout": "grouped"
    },
    "configBody": {
        "heaterProfiles": [{
            "id": "heater_354",
            "timeBase": 140,
            "temperatureTimeVectors": [
                [320, 5], [100, 2], [100, 10], [100, 30], [200, 5],
                [200, 5], [200, 5], [320, 5], [320, 5], [320, 5]
            ]
        }],
        "dutyCycleProfiles": [{
            "id": "duty_5_10",
            "numberScanningCycles": 5,
            "numberSleepingCycles": 10
        }],
        "sensorConfigurations": [{
            "sensorIndex": 0,
            "heaterProfile": "heater_354",
            "dutyCycleProfile": "duty_5_10"
        }]
    },
    "rawDataHeader": {
        "counterPowerOnOff": 1,
        "seedPowerOnOff": "esp32s3zero",
        "counterFileLimit": 1,
        "dateCreated": start_iso,
        "dateCreated_ISO": start_iso,
        "firmwareVersion": "1.0.0",
        "boardId": "ESP32S3ZERO"
    },
    "rawDataBody": {
        "dataColumns": [
            {"name": "Sensor Index", "unit": "", "format": "integer", "key": "sensor_index"},
            {"name": "Sensor ID", "unit": "", "format": "integer", "key": "sensor_id"},
            {"name": "Time Since PowerOn", "unit": "Milliseconds", "format": "integer", "key": "timestamp_since_poweron"},
            {"name": "Real time clock", "unit": "Unix Timestamp: seconds since Jan 01 1970. (UTC); 0 = missing", "format": "integer", "key": "real_time_clock"},
            {"name": "Temperature", "unit": "DegreesClecius", "format": "float", "key": "temperature"},
            {"name": "Pressure", "unit": "Hectopascals", "format": "float", "key": "pressure"},
            {"name": "Relative Humidity", "unit": "Percent", "format": "float", "key": "relative_humidity"},
            {"name": "Resistance Gassensor", "unit": "Ohms", "format": "float", "key": "resistance_gassensor"},
            {"name": "Heater Profile Step Index", "unit": "", "format": "integer", "key": "heater_profile_step_index"},
            {"name": "Scanning enabled", "unit": "", "format": "integer", "key": "scanning_enabled"},
            {"name": "Label Tag", "unit": "", "format": "integer", "key": "label_tag"},
            {"name": "Error Code", "unit": "", "format": "integer", "key": "error_code"}
        ],
        "dataBlock": rows
    }
}

with open(out_file, "w") as f:
    json.dump(bmeraw, f, indent=2)

print(f"Saved {len(rows)} rows ({len(rows)//10} full sweeps) to {out_file}")