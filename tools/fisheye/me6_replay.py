"""Replay the ME6 burst on CAN-A with python-can. Usage:
   python me6_replay.py --channel PCAN_USBBUS1 --interface pcan --speed 25 --yaw 0
   (any python-can interface works: socketcan, slcan, pcan, kvaser ...)"""
import can, time, argparse
BURST = [
    (0x700, [16, 32, 0, 1, 1, 128, 0, 0]),
    (0x760, [0, 175, 0, 0, 0, 0, 0, 9]),
    (0x727, [254, 0, 254, 0, 254, 0, 254, 0]),
    (0x703, [128, 0, 72, 0, 14, 0, 0]),
    (0x400, [72, 10, 91, 2, 2, 0, 10, 5]),
    (0x401, [69, 5, 5, 33, 10, 5, 90, 6]),
    (0x402, [15, 0, 15, 0, 6, 16, 4, 3]),
    (0x403, [79, 0, 255, 3, 0, 0, 0, 0]),
    (0x410, [103, 39, 4, 0, 0, 0, 0, 0]),
    (0x411, [128, 220, 24, 93, 0, 0, 0, 0]),
    (0x412, [2, 10, 2, 6, 5, 3, 0, 0]),
    (0x669, [32, 32, 250, 0, 0, 32, 224, 5]),
    (0x650, [0, 0, 0, 0, 0, 0, 0, 0]),
    (0x737, [0, 128, 0, 8, 255, 127, 255, 127]),
    (0x738, [0, 177, 0, 2, 3, 0]),
    (0x766, [194, 32, 254, 255, 127, 255, 127, 0]),
    (0x767, [255, 127, 0, 128]),
    (0x768, [194, 224, 1, 255, 127, 255, 127, 0]),
    (0x769, [255, 127, 0, 128]),
    (0x76A, [255, 127, 0, 0, 0, 0, 0, 0]),
    (0x76B, [2, 0, 0, 0, 0, 0, 0, 0]),
    (0x76C, [194, 38, 253, 255, 127, 255, 127, 12]),
    (0x76D, [244, 127, 0, 128]),
    (0x76E, [194, 24, 4, 255, 127, 255, 127, 15]),
    (0x76F, [244, 127, 0, 128]),
    (0x728, [1, 5, 0]),
]
ap = argparse.ArgumentParser()
ap.add_argument("--interface", default="pcan"); ap.add_argument("--channel", default="PCAN_USBBUS1")
ap.add_argument("--speed", type=float, default=0.0, help="km/h"); ap.add_argument("--yaw", type=float, default=0.0, help="deg/s")
ap.add_argument("--skip", default="", help="comma list of hex IDs to omit, e.g. 123,124")
a = ap.parse_args()
skip = {int(x, 16) for x in a.skip.split(",") if x}
bus = can.Bus(interface=a.interface, channel=a.channel, bitrate=500000)
raw = int(a.yaw / -0.00875) & 0xFFFF
while True:
    t = time.perf_counter()
    for i, d in BURST:
        if i in skip: continue
        d = list(d)
        if i == 0x760: d[2] = max(0, min(255, int(a.speed)))
        if i == 0x703: d[1], d[2] = raw >> 8, raw & 0xFF
        bus.send(can.Message(arbitration_id=i, data=d, is_extended_id=False))
    time.sleep(max(0, 0.074 - (time.perf_counter() - t)))
