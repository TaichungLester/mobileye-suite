#!/usr/bin/env python3
"""Mobileye CAN simulator for the ESP32-S3 interpreter.

Supported output backends:
  - eyecan: generate an EyeCAN replay file and launch EyeCANWrite.exe
  - guangcheng: send directly through a ZLG/Guangcheng USBCAN-II
  - dry-run: print frames without opening CAN hardware
"""

from __future__ import annotations

import argparse
import ctypes
import os
import subprocess
import sys
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Iterable, Sequence


BITRATE = 500_000
DEFAULT_PERIOD_S = 0.100

CAN_ID_AWS = 0x700
CAN_ID_VEHICLE = 0x760
CAN_ID_LEFT = 0x610
CAN_ID_RIGHT = 0x620
CAN_ID_CORNER = 0x630

EVENT_NAMES = (
    "normal",
    "fcw",
    "ldw_left",
    "ldw_right",
    "ldw_both",
    "headway_06",
    "headway_09",
    "headway_14",
    "ped_dz_left",
    "pcw_left",
    "ped_dz_right",
    "pcw_right",
    "ped_dz_corner",
    "pcw_corner",
    "short_dlc",
)

SEQUENCE_EVENTS = (
    "normal",
    "fcw",
    "ldw_left",
    "ldw_right",
    "ldw_both",
    "headway_06",
    "headway_09",
    "headway_14",
    "ped_dz_left",
    "pcw_left",
    "ped_dz_right",
    "pcw_right",
    "ped_dz_corner",
    "pcw_corner",
)


@dataclass(frozen=True)
class CanFrame:
    can_id: int
    data: bytes

    def __post_init__(self) -> None:
        if not 0 <= self.can_id <= 0x7FF:
            raise ValueError(f"Only 11-bit standard IDs are supported: 0x{self.can_id:X}")
        if len(self.data) > 8:
            raise ValueError("Classic CAN payload cannot exceed 8 bytes")


def encode_headway(seconds: float) -> int:
    """Encode 0.1-second headway units with the valid bit in bit 0."""
    raw = max(0, min(0x7F, round(seconds * 10)))
    return ((raw & 0x7F) << 1) | 0x01


def build_aws(event: str) -> CanFrame:
    # Baseline copied from the Mobileye Shield recordings.
    data = bytearray((0x00, 0x00, 0x00, 0x01, 0x01, 0x00, 0x00, 0x04))

    if event == "fcw":
        data[0] = 0x06
        data[2] = encode_headway(0.8)
        data[4] |= 0x08
        data[7] = (data[7] & ~0x03) | 0x02
    elif event == "ldw_left":
        data[0] = 0x21
        data[4] |= 0x02
    elif event == "ldw_right":
        data[0] = 0x22
        data[4] |= 0x04
    elif event == "ldw_both":
        data[0] = 0x23
        data[4] |= 0x06
    elif event.startswith("headway_"):
        seconds = {
            "headway_06": 0.6,
            "headway_09": 0.9,
            "headway_14": 1.4,
        }[event]
        data[0] = 0x23
        data[2] = encode_headway(seconds)
        data[7] = (data[7] & ~0x03) | (0x02 if seconds <= 0.9 else 0x01)

    return CanFrame(CAN_ID_AWS, bytes(data))


def build_vehicle(speed_kmh: int) -> CanFrame:
    speed = max(0, min(255, int(speed_kmh)))
    # 0xBF: brake/blinker/wiper/light availability and speed availability.
    # Byte 7 = 3 follows the Shield Plus recordings.
    return CanFrame(
        CAN_ID_VEHICLE,
        bytes((0x00, 0xBF, speed, 0x00, 0x00, 0x00, 0x00, 0x03)),
    )


def build_side(can_id: int, warning: int = 0) -> CanFrame:
    # warning field PCW_PedDZ is byte 5, bits 1..2.
    data = bytearray((0x00, 0x00, 0x00, 0x01, 0x01, 0x00, 0x00, 0x00))
    if warning == 2:  # Pedestrian in danger zone
        data[5] = 0x04
    elif warning == 3:  # Pedestrian collision warning
        data[0] = 0x06
        data[5] = 0x06
    return CanFrame(can_id, bytes(data))


def frames_for_event(event: str, speed_kmh: int) -> list[CanFrame]:
    if event == "short_dlc":
        return [CanFrame(CAN_ID_AWS, bytes((0x00,)))]

    left_warning = 0
    right_warning = 0
    corner_warning = 0

    if event == "ped_dz_left":
        left_warning = 2
    elif event == "pcw_left":
        left_warning = 3
    elif event == "ped_dz_right":
        right_warning = 2
    elif event == "pcw_right":
        right_warning = 3
    elif event == "ped_dz_corner":
        corner_warning = 2
    elif event == "pcw_corner":
        corner_warning = 3

    # 0x700 and 0x760 are deliberately adjacent and form one snapshot pair.
    return [
        build_aws(event),
        build_vehicle(speed_kmh),
        build_side(CAN_ID_LEFT, left_warning),
        build_side(CAN_ID_RIGHT, right_warning),
        build_side(CAN_ID_CORNER, corner_warning),
    ]


def frame_text(frame: CanFrame) -> str:
    payload = " ".join(f"{value:02X}" for value in frame.data)
    return f"0x{frame.can_id:03X} [{len(frame.data)}] {payload}"


class DryRunBus:
    def send(self, frame: CanFrame) -> None:
        print(frame_text(frame))

    def close(self) -> None:
        pass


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


class GuangchengBus:
    VCI_USBCAN2 = 4
    BAUD_TABLE = {
        1_000_000: (0x00, 0x14),
        800_000: (0x00, 0x16),
        500_000: (0x00, 0x1C),
        250_000: (0x01, 0x1C),
        125_000: (0x03, 0x1C),
    }

    def __init__(
        self,
        dll_path: Path,
        channel: int,
        bitrate: int,
        device_index: int = 0,
    ) -> None:
        if bitrate not in self.BAUD_TABLE:
            raise ValueError(f"Unsupported bitrate: {bitrate}")
        if hasattr(os, "add_dll_directory"):
            os.add_dll_directory(str(dll_path.parent))
        self.dll = ctypes.CDLL(str(dll_path))
        self.channel = channel
        self.bitrate = bitrate
        self.device_index = device_index
        self._opened = False
        self._configure_signatures()
        self.open()

    def _configure_signatures(self) -> None:
        uint = ctypes.c_uint
        self.dll.VCI_OpenDevice.argtypes = (uint, uint, uint)
        self.dll.VCI_OpenDevice.restype = uint
        self.dll.VCI_InitCAN.argtypes = (
            uint,
            uint,
            uint,
            ctypes.POINTER(VciInitConfig),
        )
        self.dll.VCI_InitCAN.restype = uint
        self.dll.VCI_StartCAN.argtypes = (uint, uint, uint)
        self.dll.VCI_StartCAN.restype = uint
        self.dll.VCI_Transmit.argtypes = (
            uint,
            uint,
            uint,
            ctypes.POINTER(VciCanObj),
            uint,
        )
        self.dll.VCI_Transmit.restype = uint
        self.dll.VCI_CloseDevice.argtypes = (uint, uint)
        self.dll.VCI_CloseDevice.restype = uint

    def open(self) -> None:
        result = self.dll.VCI_OpenDevice(
            self.VCI_USBCAN2, self.device_index, 0
        )
        if result != 1:
            raise RuntimeError(f"VCI_OpenDevice failed: {result}")

        timing0, timing1 = self.BAUD_TABLE[self.bitrate]
        config = VciInitConfig(
            AccCode=0,
            AccMask=0xFFFFFFFF,
            Reserved=0,
            Filter=1,
            Timing0=timing0,
            Timing1=timing1,
            Mode=0,
        )
        result = self.dll.VCI_InitCAN(
            self.VCI_USBCAN2,
            self.device_index,
            self.channel,
            ctypes.byref(config),
        )
        if result != 1:
            self.close()
            raise RuntimeError(f"VCI_InitCAN failed: {result}")

        result = self.dll.VCI_StartCAN(
            self.VCI_USBCAN2, self.device_index, self.channel
        )
        if result != 1:
            self.close()
            raise RuntimeError(f"VCI_StartCAN failed: {result}")
        self._opened = True
        print(
            f"USBCAN-II CH{self.channel + 1} opened at {self.bitrate} bit/s"
        )

    def send(self, frame: CanFrame) -> None:
        message = VciCanObj()
        message.ID = frame.can_id
        message.SendType = 0
        message.RemoteFlag = 0
        message.ExternFlag = 0
        message.DataLen = len(frame.data)
        for index, value in enumerate(frame.data):
            message.Data[index] = value
        result = self.dll.VCI_Transmit(
            self.VCI_USBCAN2,
            self.device_index,
            self.channel,
            ctypes.byref(message),
            1,
        )
        if result != 1:
            raise RuntimeError(f"VCI_Transmit failed: {result}")

    def close(self) -> None:
        if getattr(self, "dll", None) is not None:
            self.dll.VCI_CloseDevice(self.VCI_USBCAN2, self.device_index)
        self._opened = False


def send_frames(bus: object, frames: Iterable[CanFrame], verbose: bool) -> None:
    for frame in frames:
        bus.send(frame)
        if verbose and not isinstance(bus, DryRunBus):
            print(frame_text(frame))


def run_fixed(
    bus: object,
    event: str,
    speed: int,
    period_s: float,
    duration_s: float,
    verbose: bool,
) -> None:
    print(f"Event: {event}; speed: {speed} km/h; period: {period_s:.3f} s")
    started = time.monotonic()
    cycle = 0
    while duration_s <= 0 or time.monotonic() - started < duration_s:
        cycle_started = time.monotonic()
        send_frames(bus, frames_for_event(event, speed), verbose)
        cycle += 1
        if verbose:
            print(f"cycle {cycle}")
        remaining = period_s - (time.monotonic() - cycle_started)
        if remaining > 0:
            time.sleep(remaining)


def run_sequence(
    bus: object,
    speed: int,
    period_s: float,
    step_duration_s: float,
    repeat: bool,
    verbose: bool,
) -> None:
    while True:
        for event in SEQUENCE_EVENTS:
            print(f"\n=== {event} ===")
            run_fixed(
                bus,
                event,
                speed,
                period_s,
                step_duration_s,
                verbose,
            )
        if not repeat:
            return


def run_dropout(
    bus: object,
    speed: int,
    period_s: float,
    verbose: bool,
) -> None:
    print("Baseline output for 3 seconds")
    run_fixed(bus, "normal", speed, period_s, 3.0, verbose)
    print("CAN dropout for 5 seconds")
    time.sleep(5)
    print("CAN output resumed for 3 seconds")
    run_fixed(bus, "normal", speed, period_s, 3.0, verbose)


def eyecan_line(frame: CanFrame, timestamp_s: float, bulk: int) -> str:
    data = " ".join(f"{value:X}" for value in frame.data)
    padded = data
    if len(frame.data) < 8:
        padded += " " + " ".join("0" for _ in range(8 - len(frame.data)))
    return (
        f"id = {frame.can_id:X}, len = {len(frame.data)}, data = {padded} , "
        f"flags = 0, timestamp = {timestamp_s:.3f} bulk: {bulk}"
    )


def create_eyecan_replay(
    output_path: Path,
    mode: str,
    event: str,
    speed: int,
    period_s: float,
    step_duration_s: float,
) -> None:
    lines: list[str] = []
    timestamp = 0.100

    if mode == "sequence":
        plan: Sequence[tuple[str | None, float]] = tuple(
            (name, step_duration_s) for name in SEQUENCE_EVENTS
        )
    elif mode == "dropout":
        plan = (("normal", 3.0), (None, 5.0), ("normal", 3.0))
    else:
        plan = ((event, max(1.0, step_duration_s)),)

    for plan_event, duration in plan:
        if plan_event is None:
            timestamp += duration
            continue
        cycles = max(1, round(duration / period_s))
        for _ in range(cycles):
            frames = frames_for_event(plan_event, speed)
            for index, frame in enumerate(frames):
                # Keep 0x700/0x760 effectively paired while preserving order.
                frame_time = timestamp + index * 0.001
                lines.append(eyecan_line(frame, frame_time, len(frames)))
            timestamp += period_s

    output_path.write_text("\n".join(lines) + "\n", encoding="ascii")
    print(f"EyeCAN replay written: {output_path}")


def run_eyecan(args: argparse.Namespace) -> None:
    replay_path = Path(args.replay_file).resolve()
    create_eyecan_replay(
        replay_path,
        args.mode,
        args.event,
        args.speed,
        args.period,
        args.step_duration,
    )
    if args.generate_only:
        return

    executable = Path(args.eyecan_exe).resolve()
    if not executable.exists():
        raise FileNotFoundError(f"EyeCANWrite.exe not found: {executable}")

    command = [
        str(executable),
        str(replay_path),
        str(BITRATE),
        str(args.channel),
        "normal",
        "1",
        "1",
        "0",
    ]
    print("Launching:", " ".join(command))
    process = subprocess.Popen(command, cwd=str(executable.parent))
    try:
        process.wait()
    except KeyboardInterrupt:
        process.terminate()
        process.wait(timeout=5)


def parse_args() -> argparse.Namespace:
    script_dir = Path(__file__).resolve().parent
    default_eyecan = script_dir / "EyeCANWrite.exe"
    parser = argparse.ArgumentParser(
        description="Mobileye 500-kbit/s CAN simulator for the interpreter"
    )
    parser.add_argument(
        "--backend",
        choices=("dry-run", "eyecan", "guangcheng"),
        default="dry-run",
    )
    parser.add_argument(
        "--mode",
        choices=("fixed", "sequence", "dropout"),
        default="fixed",
    )
    parser.add_argument("--event", choices=EVENT_NAMES, default="normal")
    parser.add_argument("--speed", type=int, default=40)
    parser.add_argument("--period", type=float, default=DEFAULT_PERIOD_S)
    parser.add_argument(
        "--duration",
        type=float,
        default=0,
        help="Fixed mode duration in seconds; 0 runs until Ctrl+C",
    )
    parser.add_argument("--step-duration", type=float, default=2.0)
    parser.add_argument(
        "--repeat",
        action="store_true",
        help="Repeat the direct-backend sequence",
    )
    parser.add_argument("--channel", type=int, default=0)
    parser.add_argument("--device-index", type=int, default=0)
    parser.add_argument("--verbose", action="store_true")
    parser.add_argument(
        "--dll",
        default=str(script_dir / "ControlCAN64.dll"),
    )
    parser.add_argument("--eyecan-exe", default=str(default_eyecan))
    parser.add_argument(
        "--replay-file",
        default=str(script_dir / "generated_mobileye_test.txt"),
    )
    parser.add_argument("--generate-only", action="store_true")
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    if args.period <= 0:
        raise ValueError("--period must be greater than zero")

    print("=" * 64)
    print("Mobileye Interpreter CAN Tester")
    print(
        f"Backend={args.backend}, bitrate={BITRATE}, "
        f"mode={args.mode}, event={args.event}"
    )
    print("=" * 64)

    if args.backend == "eyecan":
        run_eyecan(args)
        return 0

    bus: object
    if args.backend == "guangcheng":
        bus = GuangchengBus(
            Path(args.dll).resolve(),
            args.channel,
            BITRATE,
            args.device_index,
        )
    else:
        bus = DryRunBus()

    try:
        if args.mode == "sequence":
            run_sequence(
                bus,
                args.speed,
                args.period,
                args.step_duration,
                args.repeat,
                args.verbose,
            )
        elif args.mode == "dropout":
            run_dropout(bus, args.speed, args.period, args.verbose)
        else:
            run_fixed(
                bus,
                args.event,
                args.speed,
                args.period,
                args.duration,
                args.verbose,
            )
    except KeyboardInterrupt:
        print("\nStopped by user")
    finally:
        bus.close()
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Exception as error:
        print(f"ERROR: {error}", file=sys.stderr)
        raise SystemExit(1)
