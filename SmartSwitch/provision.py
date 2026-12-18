"""Copy provision.example.json outside the repository, fill it, then run:
python provision.py COM5 C:\\path\\private.json
Requires pyserial. Credentials are not printed or passed via the command line.
"""
import argparse
import json
import time
from pathlib import Path
import serial

parser=argparse.ArgumentParser(description="Provision ESP32 Smart Switch over USB")
parser.add_argument("port")
parser.add_argument("config",type=Path)
args=parser.parse_args()
data=json.loads(args.config.read_text(encoding="utf-8"))
line=json.dumps(data,ensure_ascii=False,separators=(",",":")).encode("utf-8")
if len(line)>18000 or b"REPLACE_WITH" in line or b"YOUR_" in line:
    parser.error("Fill the local configuration (including the trusted broker CA).")
with serial.Serial(args.port,115200,timeout=1,write_timeout=10) as ser:
    time.sleep(3)
    ser.reset_input_buffer()
    ser.write(line+b"\n")
    ser.flush()
    end=time.monotonic()+12
    while time.monotonic()<end:
        reply=ser.readline().decode("utf-8",errors="replace").strip()
        if reply.startswith("SAVED"):
            print("Configuration saved; ESP32 is restarting.")
            break
        if "Invalid configuration" in reply or "Already provisioned" in reply:
            raise SystemExit(reply)
    else:
        raise SystemExit("No confirmation. Check USB port, firmware, and serial monitor.")
