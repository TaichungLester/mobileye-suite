"""PC side for esp32_canbridge: logs frames to a file (same format as ME6MOIS.log),
shows live per-ID stats, and forwards typed commands to the ESP32.

  python can_logger.py COM20 out.log            # log + live table
  python can_logger.py COM20 out.log --quiet    # log only
Type commands (S 25, Y 3, N, T 1, K 727, ?, ...) and press Enter. Ctrl+C to stop.
"""
import sys, time, threading, collections, pathlib, serial
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))  # tools/
from mobileye_common.can_log import parse_can_line

port = sys.argv[1] if len(sys.argv) > 1 else "COM20"
path = sys.argv[2] if len(sys.argv) > 2 else time.strftime("can_%Y%m%d_%H%M%S.log")
quiet = "--quiet" in sys.argv
ser = serial.Serial(port, 115200, timeout=0.2)
log = open(path, "w", encoding="utf-8")
stats = collections.OrderedDict()  # id -> [count, last_ts, period, data, flags]
lock = threading.Lock()

def reader():
    while True:
        line = ser.readline().decode("utf-8", "ignore").rstrip()
        if not line: continue
        if line.startswith("#"): print("\r" + line); continue
        log.write(line + "\n")
        f = parse_can_line(line)
        if f is None: continue
        i, ts = f.can_id, f.timestamp
        with lock:
            s = stats.setdefault(i, [0, ts, 0.0, "", "0"])
            s[2] = (ts - s[1]) * 1000 if s[0] else 0.0
            s[0] += 1; s[1] = ts; s[3] = f.hex_data; s[4] = str(f.flags)

def display():
    while True:
        time.sleep(1.0)
        if quiet: continue
        with lock:
            rows = sorted(stats.items())
            out = ["\033[2J\033[H  ID   n      per(ms)  dir  data   (log: %s)" % path]
            for i, s in rows:
                out.append("0x%03X %6d %8.1f   %s   %s" % (i, s[0], s[2], "TX" if s[4] == "1" else "RX", s[3]))
        print("\n".join(out), flush=True)

threading.Thread(target=reader, daemon=True).start()
threading.Thread(target=display, daemon=True).start()
try:
    while True:
        cmd = sys.stdin.readline()
        if not cmd: break
        ser.write((cmd.strip() + "\n").encode())
except KeyboardInterrupt:
    pass
finally:
    log.close(); ser.close(); print("saved", path)
