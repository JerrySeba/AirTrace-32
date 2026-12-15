#!/usr/bin/env python3
"""Build an Arduino IDE sketch folder from this PlatformIO project.

The firmware lives in PlatformIO's layout (src/, include/, lib/aq_core/). The
Arduino IDE wants every file in one folder next to a .ino file, so this script
copies them flat into arduino/AirTrace32/ and fixes the #include paths.

    python tools/make_arduino_sketch.py

Then open arduino/AirTrace32/AirTrace32.ino in the Arduino IDE. Run it again
after changing anything under src/, include/ or lib/. Uses only the Python
standard library. If include/secrets.h exists it is copied too.
"""

from __future__ import annotations

import re
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "arduino" / "AirTrace32"
SOURCES = [ROOT / "include", ROOT / "lib" / "aq_core" / "src", ROOT / "src"]
INCLUDE = re.compile(r'^(\s*#\s*include\s*)"([^"]+)"', re.MULTILINE)

INO = """\
// AirTrace 32 node, Arduino IDE version. GENERATED: don't edit the files in
// this folder; edit the PlatformIO sources (src/, include/, lib/) and run
//   python tools/make_arduino_sketch.py
// again. setup() and loop() are in main.cpp next to this file.
//
// Arduino IDE settings
//   Board:            ESP32 Dev Module   (Tools > Board > esp32)
//   Partition Scheme: leave the default, unless you add secrets.h for Wi-Fi
//                     uploads; then pick "Minimal SPIFFS (1.9MB APP with
//                     OTA/190KB SPIFFS)" or the build is too big
//   Upload Speed:     921600 (or 115200 if uploads fail)
//   Port:             /dev/ttyUSB0 (COM port on Windows)
//
// Libraries (Tools > Manage Libraries...)
//   NimBLE-Arduino by h2zero (2.x)
//   Adafruit SSD1306 + Adafruit GFX Library (+ Adafruit BusIO, offered with them)
//   TinyGPSPlus by Mikal Hart
"""


def main() -> int:
    files: dict[str, Path] = {}
    for base in SOURCES:
        for path in sorted(base.rglob("*")):
            if path.suffix not in {".h", ".cpp"}:
                continue
            if path.name in files:
                print(f"error: two files called {path.name}", file=sys.stderr)
                return 1
            files[path.name] = path
    kept_secret = None
    if (OUT / "secrets.h").exists() and "secrets.h" not in files:
        kept_secret = (OUT / "secrets.h").read_bytes()
    if OUT.exists():
        shutil.rmtree(OUT)
    OUT.mkdir(parents=True)
    if kept_secret is not None:
        (OUT / "secrets.h").write_bytes(kept_secret)
    for name, path in files.items():
        text = path.read_text(encoding="utf-8")
        # "display/oled_display.h" -> "oled_display.h" (all files sit side by side)
        text = INCLUDE.sub(
            lambda m: m.group(1) + '"' + (Path(m.group(2)).name if Path(m.group(2)).name in files
                                          else m.group(2)) + '"', text)
        (OUT / name).write_text(text, encoding="utf-8")
    (OUT / "AirTrace32.ino").write_text(INO, encoding="utf-8")
    secret = "secrets.h" in files
    print(f"Wrote {len(files) + 1} files to {OUT.relative_to(ROOT)}/"
          f"{' (including your secrets.h)' if secret else ''}")
    print("Open arduino/AirTrace32/AirTrace32.ino in the Arduino IDE.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
