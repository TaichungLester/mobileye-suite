"""Vehicle-speed simulator for the kit's CAN2 input, driving a GCAN (Guangcheng) USBCAN-II through ControlCAN64.dll.

  python gcan_vehicle_sim.py --fmt rac  --speed 10            # RAC-700 0x0CFF0C22, fixed 10 km/h
  python gcan_vehicle_sim.py --fmt ccvs --mode ramp           # J1939 CCVS 0x18FEF100, 0 -> 25 -> 0 km/h loop
  python gcan_vehicle_sim.py --fmt wsi  --speed 8 --left      # J1939 WSI 0x18FEBF0B (no blinker field)
  python gcan_vehicle_sim.py --fmt rac  --speed 8 --right --brake

Options: --channel 0|1 (USBCAN-II CH1/CH2), --bitrate 250000|500000, --dll <path to ControlCAN64.dll>.
Stop GCANTools / ECANTools first (only one program can open the USBCAN). Ctrl+C to stop.
Wiring: GCAN CHx H/L -> ESP32-S3-CAN-2CH CAN2 H/L, 120 R at both ends (about 60 R between H and L), common GND.
"""
import argparse, os, platform, sys, time
from ctypes import CDLL, Structure, byref, c_ubyte, c_uint

DEFAULT_DLL = r"D:\adasmobile\我的雲端硬碟\Project\Can sniffing\萬海 XCMG XPT75E3\avas_project_handoff\tools\ControlCAN64.dll"
VCI_USBCAN2 = 4
BAUD = {1000000: (0x00, 0x14), 500000: (0x00, 0x1C), 250000: (0x01, 0x1C), 125000: (0x03, 0x1C)}


class VCI_INIT_CONFIG(Structure):
    _fields_ = [("AccCode", c_uint), ("AccMask", c_uint), ("Reserved", c_uint), ("Filter", c_ubyte),
                ("Timing0", c_ubyte), ("Timing1", c_ubyte), ("Mode", c_ubyte)]


class VCI_CAN_OBJ(Structure):
    _fields_ = [("ID", c_uint), ("TimeStamp", c_uint), ("TimeFlag", c_ubyte), ("SendType", c_ubyte),
                ("RemoteFlag", c_ubyte), ("ExternFlag", c_ubyte), ("DataLen", c_ubyte),
                ("Data", c_ubyte * 8), ("Reserved", c_ubyte * 3)]


def frame(fmt, kmh, left, right, brake):
    kmh = max(0.0, min(250.0, kmh))
    if fmt == "rac":                                   # RAC-700 message for Mobileye
        raw = int(round(kmh * 100))
        on = lambda b: 0xFF if b else 0x00
        return 0x0CFF0C22, [0, on(right), on(left), 0, 0, on(brake), raw & 0xFF, raw >> 8]
    raw = int(round(kmh * 256))
    if fmt == "ccvs":                                  # J1939 PGN 65265, wheel-based speed in bytes 1-2
        return 0x18FEF100, [0xFF, raw & 0xFF, raw >> 8, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF]
    return 0x18FEBF0B, [raw & 0xFF, raw >> 8, 0x7D, 0x7D, 0x7D, 0x7D, 0xFF, 0xFF]   # J1939 PGN 65215 WSI


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--fmt", choices=["rac", "ccvs", "wsi"], default="rac")
    ap.add_argument("--mode", choices=["fixed", "ramp"], default="fixed")
    ap.add_argument("--speed", type=float, default=10)
    ap.add_argument("--left", action="store_true"); ap.add_argument("--right", action="store_true")
    ap.add_argument("--brake", action="store_true")
    ap.add_argument("--channel", type=int, default=0)
    ap.add_argument("--bitrate", type=int, default=250000, choices=sorted(BAUD))
    ap.add_argument("--dll", default=DEFAULT_DLL)
    a = ap.parse_args()
    if platform.architecture()[0] != "64bit":
        sys.exit("needs 64-bit Python (ControlCAN64.dll)")
    os.add_dll_directory(os.path.dirname(a.dll))
    dll = CDLL(a.dll)
    if dll.VCI_OpenDevice(VCI_USBCAN2, 0, 0) != 1:
        sys.exit("VCI_OpenDevice failed: USBCAN not plugged in, or GCANTools still has it open")
    t0, t1 = BAUD[a.bitrate]
    cfg = VCI_INIT_CONFIG(0, 0xFFFFFFFF, 0, 1, t0, t1, 0)
    if dll.VCI_InitCAN(VCI_USBCAN2, 0, a.channel, byref(cfg)) != 1 or dll.VCI_StartCAN(VCI_USBCAN2, 0, a.channel) != 1:
        dll.VCI_CloseDevice(VCI_USBCAN2, 0); sys.exit("VCI_InitCAN/StartCAN failed")
    print(f"GCAN CH{a.channel + 1} {a.bitrate // 1000} kbps, format {a.fmt}, mode {a.mode}. Ctrl+C to stop.")
    sent, fails, t_start, last_print = 0, 0, time.time(), 0
    try:
        while True:
            if a.mode == "ramp":                       # 0 -> 25 km/h in 10 s, hold 5 s, back to 0 in 10 s, stop 5 s
                t = (time.time() - t_start) % 30
                kmh = 2.5 * t if t < 10 else 25 if t < 15 else 25 - 2.5 * (t - 15) if t < 25 else 0
            else:
                kmh = a.speed
            cid, data = frame(a.fmt, kmh, a.left, a.right, a.brake)
            m = VCI_CAN_OBJ(); m.ID = cid; m.ExternFlag = 1; m.DataLen = 8
            for i, b in enumerate(data): m.Data[i] = b
            if dll.VCI_Transmit(VCI_USBCAN2, 0, a.channel, byref(m), 1) == 1: sent += 1
            else: fails += 1
            if time.time() - last_print > 1:
                last_print = time.time()
                print(f"  {kmh:5.1f} km/h  id 0x{cid:08X}  {' '.join(f'{b:02X}' for b in data)}  sent {sent} fail {fails}", flush=True)
            time.sleep(0.1)
    except KeyboardInterrupt:
        pass
    finally:
        dll.VCI_CloseDevice(VCI_USBCAN2, 0); print("GCAN closed")


if __name__ == "__main__":
    main()
