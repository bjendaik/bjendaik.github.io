"""Generate a standalone Arduino IDE sketch from the PlatformIO firmware."""
from pathlib import Path
import argparse
import re
import shutil

root=Path(__file__).resolve().parent
parser=argparse.ArgumentParser()
parser.add_argument("destination", nargs="?", type=Path, default=root/"ArduinoIDE")
args=parser.parse_args()
dest=args.destination/"SmartSwitch"
dest.mkdir(parents=True,exist_ok=True)
if (dest/"partitions.csv").exists():
    parser.error("Export into a fresh directory; a legacy partitions.csv is present.")
main=(root/"src/main.cpp").read_text(encoding="utf-8")
schedule=(root/"src/schedule.h").read_text(encoding="utf-8").replace("#pragma once\n","",1)
schedule=schedule.replace("};\ninline bool matchesSchedule","};\ninline bool matchesSchedule(const ScheduleEvent &s, int weekday, int minute);\ninline bool allowedPin(int pin);\ninline bool relayOutputLevel(bool on, bool activeLow);\ninline bool overlap(const ScheduleEvent &a, const ScheduleEvent &b);\ninline bool advanceMinute(int64_t &highWater, int64_t now);\n\ninline bool matchesSchedule",1)
assert '#include "schedule.h"' in main
main=main.replace('#include "schedule.h"', '#include <esp_arduino_version.h>\n#if !defined(CONFIG_IDF_TARGET_ESP32)\n#error "Select ESP32 Dev Module (Classic), not ESP32-S3/C3."\n#endif\n#if ESP_ARDUINO_VERSION_MAJOR != 2 && ESP_ARDUINO_VERSION_MAJOR != 3\n#error "Use Arduino ESP32 core 2.0.17 or 3.3.0."\n#endif\n\n'+schedule)
ap=(root/"src/ap_dashboard.h").read_text(encoding="utf-8").replace("#pragma once\n","",1)
main=main.replace('#include "ap_dashboard.h"',ap)
# Supply all top-level prototypes explicitly; this avoids Arduino's automatic
# prototype insertion before the custom Relay/ScheduleEvent types.
sigs=re.findall(r"^(?:bool|void|String) \w+\([^\n]*?\)\s*\{",main,re.M)
protos="\n".join(re.sub(r"\s*\{$",";",sig) for sig in sigs)
marker="bool validId(const String &s, size_t max=80) {"
assert marker in main and len(sigs)>=20
main=main.replace(marker,protos+"\n\n"+marker,1)
main=main.replace("bool validId(const String &s, size_t max=80) {","bool validId(const String &s, size_t max) {",1)
main=main.replace("void publish(const String &topic, const String &payload, bool retain=false){","void publish(const String &topic, const String &payload, bool retain){",1)
header="""/*
 * Solar Cloud Smart Switch 0.1.0-dev.5 — ESP32 Classic 4 MB
 * Arduino IDE: esp32 3.3.0 + ArduinoJson 7.4.1 (also 2.0.17 + 6.21.5)
 * Uses standard ESP32 NVS. No custom partitions.csv required.
 * Generated from SmartSwitch/src/main.cpp and schedule.h; same MQTT protocol and relay configuration.
 * AP: connect to SmartSwitch-xxxxxx, password on Serial Monitor (115200), open http://192.168.4.1/.
 */
"""
(dest/"SmartSwitch.ino").write_text(header+main,encoding="utf-8")
for name in ("provision.py","provision.example.json","README.md"):
    shutil.copyfile(root/name,dest/name)
print(dest.resolve())
