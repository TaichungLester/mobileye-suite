"""Parse CAN text log lines into CanFrame objects (standard library only).

Moved here from tools/me8_monitor/me8_monitor/core.py so that every tool
reads logs the same way. me8_monitor.core re-exports these names.
"""
from __future__ import annotations

import csv
import re
import time
from dataclasses import dataclass

__all__ = [
    "CanFrame",
    "EYE_RE",
    "CANDUMP_HASH_RE",
    "CANDUMP_BRACKET_RE",
    "parse_can_line",
]


@dataclass(slots=True)
class CanFrame:
    timestamp: float
    can_id: int
    data: bytes
    channel: str = ""
    source: str = ""
    is_extended: bool = False
    flags: int = 0  # EyeCAN "flags" field: 1 = transmitted by the logger, 0 = received

    @property
    def dlc(self) -> int:
        return len(self.data)

    @property
    def hex_data(self) -> str:
        return " ".join(f"{b:02X}" for b in self.data)


EYE_RE = re.compile(
    r"id\s*=\s*([0-9A-Fa-fx]+)\s*,\s*len\s*=\s*(\d+)\s*,\s*"
    r"data\s*=\s*(.*?)\s*,\s*flags\s*=\s*([0-9A-Fa-fx]*).*?timestamp\s*=\s*([-+0-9.eE]+)",
    re.IGNORECASE,
)
CANDUMP_HASH_RE = re.compile(
    r"^(?:\(([-+0-9.]+)\)\s+)?(\S+)\s+([0-9A-Fa-f]+)#([0-9A-Fa-f]*)"
)
CANDUMP_BRACKET_RE = re.compile(
    r"^(?:\(([-+0-9.]+)\)\s+)?(\S+)\s+([0-9A-Fa-f]+)\s+\[(\d+)\]\s+(.*)$"
)
_BYTE_RE = re.compile(r"\b[0-9A-Fa-f]{1,2}\b")


def _bytes(text: str, dlc: int) -> bytes:
    return bytes(int(token, 16) for token in _BYTE_RE.findall(text)[:dlc])


def parse_can_line(line: str, fallback_timestamp: float | None = None) -> CanFrame | None:
    """Parse EyeCAN text, candump, or simple CSV-style CAN lines.

    Supported examples:
      id = 700, len = 8, data = 0 0 0 1 21 1 0 0, flags = 0, timestamp = 96.556
      (1710000000.12) can0 700#0000000121010000
      can0 700 [8] 00 00 00 01 21 01 00 00
      96.556,700,8,00 00 00 01 21 01 00 00
    """
    text = line.strip()
    if not text or text.startswith(("#", ";", "//")):
        return None

    match = EYE_RE.search(text)
    if match:
        raw_id, raw_len, raw_data, raw_flags, raw_ts = match.groups()
        can_id = int(raw_id.removeprefix("0x").removeprefix("0X"), 16)
        flags = int(raw_flags, 0) if raw_flags else 0
        return CanFrame(float(raw_ts), can_id, _bytes(raw_data, int(raw_len)), source="EyeCAN log", flags=flags)

    match = CANDUMP_HASH_RE.search(text)
    if match:
        raw_ts, channel, raw_id, raw_data = match.groups()
        if len(raw_data) % 2:
            raw_data = "0" + raw_data
        data = bytes.fromhex(raw_data) if raw_data else b""
        return CanFrame(
            float(raw_ts) if raw_ts else (fallback_timestamp or time.time()),
            int(raw_id, 16),
            data,
            channel=channel,
            source="candump",
        )

    match = CANDUMP_BRACKET_RE.search(text)
    if match:
        raw_ts, channel, raw_id, raw_len, raw_data = match.groups()
        return CanFrame(
            float(raw_ts) if raw_ts else (fallback_timestamp or time.time()),
            int(raw_id, 16),
            _bytes(raw_data, int(raw_len)),
            channel=channel,
            source="candump",
        )

    # Simple CSV: timestamp,id,dlc,data
    try:
        row = next(csv.reader([text]))
        if len(row) >= 4:
            timestamp = float(row[0].strip())
            can_id = int(row[1].strip().lower().removeprefix("0x"), 16)
            dlc = int(row[2].strip())
            return CanFrame(timestamp, can_id, _bytes(",".join(row[3:]), dlc), source="CSV")
    except (ValueError, csv.Error, StopIteration):
        pass

    return None
