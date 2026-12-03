"""Parse ME6MOIS.log, extract the ME6 (master) burst and emit:
   - me6_frames.h   : C table for an ESP32 emulator (one burst every 74 ms)
   - me6_replay.py  : python-can replay for a PC + USB-CAN adapter
Speed goes into 0x760 byte2, yaw into 0x703 bytes1-2 (raw = deg/s / -0.00875).

  python tools/fisheye/build_me6_frames.py [path/to/ME6MOIS.log]

me6_frames.h is written to shared/ and then copied into each sketch folder
(see tools/sync_shared.py). The log defaults to ME6MOIS.log next to the repo.
"""
import re, sys, collections, statistics, pathlib, subprocess
HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]
LOG = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT.parent / "ME6MOIS.log"
rows = []
for line in open(LOG, encoding="utf-8", errors="ignore"):
    m = re.match(r"id = ([0-9A-Fa-f]+), len = (\d+), data = (.*?), flags = (\d+), timestamp = ([\d.]+)", line)
    if m:
        rows.append((float(m.group(5)), int(m.group(1), 16), [int(x, 16) for x in m.group(3).split()]))

by = collections.defaultdict(list)
for t, i, d in rows: by[i].append((t, d))

# classify by period: ~74 ms => ME6 burst, ~27 ms => MOIS, others => unknown timer
groups = {"ME6_74ms": [], "MOIS_27ms": [], "OTHER": []}
for i, lst in sorted(by.items()):
    ts = [t for t, _ in lst]
    per = statistics.median(b - a for a, b in zip(ts, ts[1:])) * 1000
    last = lst[-1][1]
    if 65 <= per <= 85: groups["ME6_74ms"].append((i, last))
    elif 20 <= per <= 35: groups["MOIS_27ms"].append((i, last))
    else: groups["OTHER"].append((i, last, per))

# order ME6 frames as they appear in one burst (after the first 0x700)
t0 = by[0x700][5][0]
# 0x110/0x122/0x123/0x124 are sent by the Junction Box (Shield+ Status Analyze.pdf), not by the master.
# 0x703 (gyro) is sent by the Shield+ ME6 (built-in gyro). JB only monitors it (0x123 byte6), so the emulator must send it.
JB_IDS = {0x110, 0x122, 0x123, 0x124}
burst = [(i, d) for t, i, d in rows if t0 <= t < t0 + 0.02 and i in dict(groups["ME6_74ms"]) and i not in JB_IDS]

with open(ROOT / "shared" / "me6_frames.h", "w") as h:
    h.write("// Generated from ME6MOIS.log - ME6 master burst, send every 74 ms in this order.\n")
    h.write("// Patch SPEED_IDX (0x760 byte2) and YAW_IDX (0x703 bytes1-2) before each burst.\n")
    h.write("#include <stdint.h>\ntypedef struct { uint16_t id; uint8_t len; uint8_t data[8]; } can_frame_t;\n")
    h.write(f"#define ME6_BURST_N {len(burst)}\n#define ME6_PERIOD_MS 74\n")
    h.write("static can_frame_t me6_burst[ME6_BURST_N] = {\n")
    for k, (i, d) in enumerate(burst):
        dd = d + [0] * (8 - len(d))
        h.write(f"  {{0x{i:03X}, {len(d)}, {{{', '.join(f'0x{b:02X}' for b in dd)}}}}},\n")
        if i == 0x760: h.write(f"#define SPEED_IDX {k}\n")
        if i == 0x703: h.write(f"#define YAW_IDX {k}\n")
    h.write("};\n")
    # recorded 0x703 payloads (bytes 1-6) from the real ME6, replayed cyclically when no IMU is attached
    seq = [d[1:7] for t, d in by[0x703]]
    h.write(f"#define GYRO_SEQ_N {len(seq)}\nstatic const uint8_t gyro_seq[GYRO_SEQ_N][6] = {{\n")
    for d in seq: h.write(f"  {{{', '.join(f'0x{b:02X}' for b in d)}}},\n")
    h.write("};\n")

with open(HERE / "me6_replay.py", "w") as p:
    p.write('''"""Replay the ME6 burst on CAN-A with python-can. Usage:
   python me6_replay.py --channel PCAN_USBBUS1 --interface pcan --speed 25 --yaw 0
   (any python-can interface works: socketcan, slcan, pcan, kvaser ...)"""
import can, time, argparse
BURST = [
''')
    for i, d in burst: p.write(f"    (0x{i:03X}, {d}),\n")
    p.write(''']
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
''')

print("ME6 burst order:", " ".join(f"0x{i:03X}" for i, _ in burst))
print("MOIS group     :", " ".join(f"0x{i:03X}" for i, _ in groups["MOIS_27ms"]))
print("unattributed   :", " ".join(f"0x{i:03X}({per:.0f}ms)" for i, _, per in groups["OTHER"]))
subprocess.run([sys.executable, str(ROOT / "tools" / "sync_shared.py")], check=True)
