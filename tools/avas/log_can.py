# -*- coding: utf-8 -*-
"""
現場 CAN 紀錄工具 —— 自動找板子、同時顯示與存檔
用法：  雙擊 log_can.bat   或   python log_can.py [COMx]
停止：  Ctrl+C
"""
import sys, time, io, os
import serial
import serial.tools.list_ports as lp

try:
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')
except Exception:
    pass

def find_port():
    for p in lp.comports():
        if '303A' in (p.hwid or '').upper():      # Espressif VID
            return p.device
    return None

port = sys.argv[1] if len(sys.argv) > 1 else find_port()
if not port:
    print("找不到板子。請確認 USB 已接好，或手動指定：python log_can.py COM14")
    sys.exit(1)

fn = time.strftime("canlog_%Y%m%d_%H%M%S.txt")
print(f"=== 板子: {port}   紀錄檔: {fn} ===")
print("=== Ctrl+C 停止 ===\n")

s = serial.Serial()
s.port = port; s.baudrate = 115200; s.timeout = 0.2
s.dtr = False; s.rts = False          # 避免觸發 reset
s.open()

f = io.open(fn, 'w', encoding='utf-8')
buf = b''
t0 = time.time()
try:
    while True:
        d = s.read(4096)
        if not d:
            continue
        buf += d
        while b'\n' in buf:
            line, buf = buf.split(b'\n', 1)
            txt = line.decode('utf-8', errors='replace').rstrip('\r')
            stamp = f"[{time.time()-t0:8.2f}] "
            f.write(stamp + txt + "\n"); f.flush()
            print(stamp + txt)
except KeyboardInterrupt:
    pass
finally:
    s.close(); f.close()
    print(f"\n=== 已停止。紀錄檔：{os.path.abspath(fn)} ===")
