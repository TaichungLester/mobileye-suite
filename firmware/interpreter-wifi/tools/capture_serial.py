"""Bounded USB serial log capture; releases COM port when done."""
import argparse
import time
import serial

parser = argparse.ArgumentParser()
parser.add_argument('--port', required=True)
parser.add_argument('--seconds', type=float, default=20)
parser.add_argument('--reset', action='store_true')
args = parser.parse_args()
port = serial.Serial()
port.port = args.port
port.baudrate = 115200
port.timeout = 0.25
# Native USB serial/JTAG interprets DTR/RTS combinations as reset commands.
# Set inactive levels before opening instead of the pyserial True defaults.
port.dtr = False
port.rts = False
with port:
    if args.reset:
        from esptool.reset import HardReset
        port.dtr = False
        HardReset(port, uses_usb=True)()
    deadline = time.monotonic() + args.seconds
    while time.monotonic() < deadline:
        data = port.read(port.in_waiting or 1)
        if data:
            print(data.decode('utf-8', errors='replace'), end='', flush=True)
