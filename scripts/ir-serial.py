"""Send volume commands to the IR prototype sketch over USB serial.

    uv run --with pyserial scripts/ir-serial.py + + - m
"""
import glob
import sys
import time

import serial

port = (glob.glob("/dev/cu.usbmodem*") or sys.exit("no Arduino found"))[0]
with serial.Serial(port, 115200, timeout=0.5) as s:
    time.sleep(2)  # opening the port can reset the board
    print(s.read(256).decode(errors="replace"), end="")
    for cmd in sys.argv[1:] or ["+"]:
        s.write(cmd.encode())
        time.sleep(0.3)
        print(s.read(256).decode(errors="replace"), end="")
