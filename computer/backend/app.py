import json
import os
import threading
import time
from pathlib import Path

import serial
from flask import Flask, jsonify, send_from_directory

# ==================================================
# CONFIGURATION
# ==================================================

BASE_DIR = Path(__file__).resolve().parent

# Expected project structure:
#
# project/
#   backend/
#     app.py
#   frontend/
#     index.html
#
# Override with FRONTEND_DIR if your structure differs.
FRONTEND_DIR = Path(
    os.getenv("FRONTEND_DIR", str(BASE_DIR.parent / "frontend"))
).resolve()

SERIAL_PORT = os.getenv("ARDUINO_PORT", "COM11")
BAUD_RATE = 9600

STALE_AFTER_SECONDS = 5
RECONNECT_DELAY_SECONDS = 3

app = Flask(__name__)

lock = threading.Lock()

latest = {
    "connected": False,
    "soil_raw": None,
    "temperature_c": None,
    "ldr_raw": None,
    "ldr_reference": None,
    "ldr_threshold": None,
    "tank_full": None,
    "over_temperature": None,
    "pump_on": None,
    "last_update": None,
    "error": "Waiting for Arduino data"
}

REQUIRED_FIELDS = (
    "soil_raw",
    "temperature_c",
    "ldr_raw",
    "ldr_reference",
    "ldr_threshold",
    "tank_full",
    "over_temperature",
    "pump_on"
)

# ==================================================
# VALIDATE ARDUINO JSON
# ==================================================

def valid_sensor_data(data):
    if not isinstance(data, dict):
        return False

    if not all(key in data for key in REQUIRED_FIELDS):
        return False

    integer_fields = (
        "soil_raw",
        "ldr_raw",
        "ldr_reference",
        "ldr_threshold"
    )

    for key in integer_fields:
        value = data[key]

        # bool is a subclass of int in Python, so reject it.
        if isinstance(value, bool) or not isinstance(value, int):
            return False

        if not 0 <= value <= 1023:
            return False

    temperature = data["temperature_c"]

    if (
        isinstance(temperature, bool)
        or not isinstance(temperature, (int, float))
    ):
        return False

    if not -50 <= temperature <= 150:
        return False

    for key in ("tank_full", "over_temperature", "pump_on"):
        if not isinstance(data[key], bool):
            return False

    return True

# ==================================================
# SERIAL READER WITH RECONNECTION
# ==================================================

def read_arduino():
    global latest

    while True:
        try:
            print(f"Connecting to Arduino on {SERIAL_PORT}...")

            with serial.Serial(
                port=SERIAL_PORT,
                baudrate=BAUD_RATE,
                timeout=2
            ) as board:

                # Opening a serial port can reset some Arduino boards.
                time.sleep(2)

                with lock:
                    latest["connected"] = False
                    latest["error"] = "Waiting for fresh Arduino data"

                print("Serial port opened. Waiting for JSON data.")

                while True:
                    raw_line = board.readline()

                    if not raw_line:
                        continue

                    line = raw_line.decode(
                        "utf-8", errors="ignore"
                    ).strip()

                    if not line:
                        continue

                    try:
                        data = json.loads(line)
                    except json.JSONDecodeError:
                        # Ignore startup messages and incomplete lines.
                        continue

                    if not valid_sensor_data(data):
                        continue

                    with lock:
                        latest = {
                            **data,
                            "connected": True,
                            "last_update": time.time(),
                            "error": None
                        }

        except (serial.SerialException, OSError) as error:
            with lock:
                latest["connected"] = False
                latest["error"] = str(error)

            print(f"Arduino serial error: {error}")
            time.sleep(RECONNECT_DELAY_SECONDS)

# ==================================================
# FRONTEND ROUTE
# ==================================================

@app.route("/")
def home():
    index_file = FRONTEND_DIR / "index.html"

    if not index_file.is_file():
        return (
            "Frontend file not found. Check FRONTEND_DIR and "
            "ensure frontend/index.html exists.",
            500
        )

    return send_from_directory(str(FRONTEND_DIR), "index.html")

# ==================================================
# LIVE STATUS API
# ==================================================

@app.route("/api/status", methods=["GET"])
def status():
    with lock:
        data = dict(latest)

    last_update = data.get("last_update")

    if last_update is None:
        data["connected"] = False
    elif time.time() - last_update > STALE_AFTER_SECONDS:
        data["connected"] = False
        data["error"] = "No recent Arduino data. Check the serial connection."

    # Do not report stale readings as current sensor values.
    if not data["connected"]:
        data["soil_raw"] = None
        data["temperature_c"] = None
        data["ldr_raw"] = None
        data["ldr_reference"] = None
        data["ldr_threshold"] = None
        data["tank_full"] = None
        data["over_temperature"] = None
        data["pump_on"] = None

    return jsonify(data)

# ==================================================
# START APPLICATION
# ==================================================

if __name__ == "__main__":
    if not FRONTEND_DIR.is_dir():
        print(f"WARNING: Frontend directory not found: {FRONTEND_DIR}")

    reader = threading.Thread(
        target=read_arduino,
        daemon=True
    )
    reader.start()

    # Local development server.
    # Keep the reloader disabled to avoid duplicate serial readers.
    app.run(
        host="127.0.0.1",
        port=5000,
        debug=False,
        threaded=True,
        use_reloader=False
    )


