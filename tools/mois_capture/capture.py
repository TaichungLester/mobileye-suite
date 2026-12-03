"""MOIS 錄製工具的筆電端：顯示並存檔序列埠輸出，每行加上電腦時間。

用法：python capture.py COM5 [情境說明]
  例：python capture.py COM5 中興EAL-1234_車頭MOIS
輸入 b / r / s 再按 Enter 會送給板子（切換鮑率 / 清除統計 / 印統計）。
輸入其他文字再按 Enter 會當成「備註」寫進紀錄檔，例如「人走進紅框」。
Ctrl+C 結束。紀錄檔存在 logs\\ 底下。
"""
import datetime
import pathlib
import sys
import threading

import serial


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 1
    port = sys.argv[1]
    label = sys.argv[2] if len(sys.argv) > 2 else "mois"
    logs = pathlib.Path(__file__).with_name("logs")
    logs.mkdir(exist_ok=True)
    path = logs / f"{datetime.datetime.now():%Y%m%d_%H%M%S}_{label}.log"
    ser = serial.Serial(port, 115200, timeout=0.2)
    log = open(path, "a", encoding="utf-8", buffering=1)
    print(f"紀錄檔：{path}")

    def write(line):
        stamped = f"{datetime.datetime.now():%H:%M:%S.%f}"[:-3] + " " + line
        print(stamped)
        log.write(stamped + "\n")

    def keyboard():
        for text in sys.stdin:
            text = text.strip()
            if text in ("b", "r", "s"):
                ser.write(text.encode())
            elif text:
                write(f"[NOTE] {text}")

    threading.Thread(target=keyboard, daemon=True).start()
    try:
        while True:
            raw = ser.readline()
            if raw:
                write(raw.decode("utf-8", errors="replace").rstrip())
    except KeyboardInterrupt:
        pass
    finally:
        ser.close()
        log.close()
        print(f"已存檔：{path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
