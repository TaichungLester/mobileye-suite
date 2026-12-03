"""GCAN / Guangcheng USBCAN-II driver through ControlCAN64.dll (Windows, 64-bit Python).

Previously duplicated in tools/fisheye/gcan_vehicle_sim.py and
tools/interpreter_tester/mobileye_interpreter_tester.py.

    bus = GcanBus(r"C:\\path\\ControlCAN64.dll", channel=0, bitrate=500_000)
    bus.send(0x700, [0, 0, 0, 1, 0x21, 1, 0, 0])
    bus.close()

Only one program can open the USBCAN at a time: close GCANTools / ECANTools first.
"""
from __future__ import annotations

import ctypes
import os
from pathlib import Path
from typing import Sequence

VCI_USBCAN2 = 4

# bitrate -> (Timing0, Timing1)
BAUD_TABLE = {
    1_000_000: (0x00, 0x14),
    800_000: (0x00, 0x16),
    500_000: (0x00, 0x1C),
    250_000: (0x01, 0x1C),
    125_000: (0x03, 0x1C),
}


class VciInitConfig(ctypes.Structure):
    _fields_ = [
        ("AccCode", ctypes.c_uint),
        ("AccMask", ctypes.c_uint),
        ("Reserved", ctypes.c_uint),
        ("Filter", ctypes.c_ubyte),
        ("Timing0", ctypes.c_ubyte),
        ("Timing1", ctypes.c_ubyte),
        ("Mode", ctypes.c_ubyte),
    ]


class VciCanObj(ctypes.Structure):
    _fields_ = [
        ("ID", ctypes.c_uint),
        ("TimeStamp", ctypes.c_uint),
        ("TimeFlag", ctypes.c_ubyte),
        ("SendType", ctypes.c_ubyte),
        ("RemoteFlag", ctypes.c_ubyte),
        ("ExternFlag", ctypes.c_ubyte),
        ("DataLen", ctypes.c_ubyte),
        ("Data", ctypes.c_ubyte * 8),
        ("Reserved", ctypes.c_ubyte * 3),
    ]


def build_can_obj(can_id: int, data: Sequence[int], extended: bool = False) -> VciCanObj:
    """Fill a VCI_CAN_OBJ. Kept separate from GcanBus so it can be tested without the DLL."""
    if len(data) > 8:
        raise ValueError("Classic CAN payload cannot exceed 8 bytes")
    if not 0 <= can_id <= (0x1FFFFFFF if extended else 0x7FF):
        raise ValueError(f"CAN ID out of range: 0x{can_id:X}")
    message = VciCanObj()
    message.ID = can_id
    message.SendType = 0
    message.RemoteFlag = 0
    message.ExternFlag = 1 if extended else 0
    message.DataLen = len(data)
    for index, value in enumerate(data):
        message.Data[index] = value
    return message


class GcanBus:
    """Opens one channel of a USBCAN-II in normal mode and transmits frames."""

    def __init__(self, dll_path: str | Path, channel: int = 0, bitrate: int = 500_000, device_index: int = 0) -> None:
        if bitrate not in BAUD_TABLE:
            raise ValueError(f"Unsupported bitrate: {bitrate}")
        dll_path = Path(dll_path)
        if hasattr(os, "add_dll_directory"):
            os.add_dll_directory(str(dll_path.parent))
        self.dll = ctypes.CDLL(str(dll_path))
        self.channel = channel
        self.bitrate = bitrate
        self.device_index = device_index
        self._configure_signatures()
        self._open()

    def _configure_signatures(self) -> None:
        uint = ctypes.c_uint
        self.dll.VCI_OpenDevice.argtypes = (uint, uint, uint)
        self.dll.VCI_OpenDevice.restype = uint
        self.dll.VCI_InitCAN.argtypes = (uint, uint, uint, ctypes.POINTER(VciInitConfig))
        self.dll.VCI_InitCAN.restype = uint
        self.dll.VCI_StartCAN.argtypes = (uint, uint, uint)
        self.dll.VCI_StartCAN.restype = uint
        self.dll.VCI_Transmit.argtypes = (uint, uint, uint, ctypes.POINTER(VciCanObj), uint)
        self.dll.VCI_Transmit.restype = uint
        self.dll.VCI_CloseDevice.argtypes = (uint, uint)
        self.dll.VCI_CloseDevice.restype = uint

    def _open(self) -> None:
        result = self.dll.VCI_OpenDevice(VCI_USBCAN2, self.device_index, 0)
        if result != 1:
            raise RuntimeError(
                f"VCI_OpenDevice failed ({result}): USBCAN not plugged in, or GCANTools still has it open"
            )
        timing0, timing1 = BAUD_TABLE[self.bitrate]
        config = VciInitConfig(
            AccCode=0, AccMask=0xFFFFFFFF, Reserved=0, Filter=1, Timing0=timing0, Timing1=timing1, Mode=0
        )
        result = self.dll.VCI_InitCAN(VCI_USBCAN2, self.device_index, self.channel, ctypes.byref(config))
        if result != 1:
            self.close()
            raise RuntimeError(f"VCI_InitCAN failed: {result}")
        result = self.dll.VCI_StartCAN(VCI_USBCAN2, self.device_index, self.channel)
        if result != 1:
            self.close()
            raise RuntimeError(f"VCI_StartCAN failed: {result}")

    def send(self, can_id: int, data: Sequence[int], extended: bool = False) -> bool:
        """Transmit one frame. Returns True when the DLL accepted it."""
        message = build_can_obj(can_id, data, extended)
        return self.dll.VCI_Transmit(VCI_USBCAN2, self.device_index, self.channel, ctypes.byref(message), 1) == 1

    def close(self) -> None:
        if getattr(self, "dll", None) is not None:
            self.dll.VCI_CloseDevice(VCI_USBCAN2, self.device_index)
