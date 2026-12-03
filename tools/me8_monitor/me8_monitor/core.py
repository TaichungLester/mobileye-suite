from __future__ import annotations

import csv
import json
import re
import time
from collections import deque
from dataclasses import asdict, dataclass, field
from pathlib import Path
from typing import Any, Iterable

try:
    import cantools
except ImportError:  # pragma: no cover - handled by UI
    cantools = None


@dataclass(slots=True)
class CanFrame:
    timestamp: float
    can_id: int
    data: bytes
    channel: str = ""
    source: str = ""
    is_extended: bool = False

    @property
    def dlc(self) -> int:
        return len(self.data)

    @property
    def hex_data(self) -> str:
        return " ".join(f"{b:02X}" for b in self.data)


@dataclass(slots=True)
class DecodedFrame:
    frame: CanFrame
    message_name: str = "Unknown"
    dbc_name: str = ""
    signals: dict[str, Any] = field(default_factory=dict)
    display_signals: dict[str, str] = field(default_factory=dict)
    decode_error: str = ""


EYE_RE = re.compile(
    r"id\s*=\s*([0-9A-Fa-fx]+)\s*,\s*len\s*=\s*(\d+)\s*,\s*"
    r"data\s*=\s*(.*?)\s*,\s*flags\s*=.*?timestamp\s*=\s*([-+0-9.eE]+)",
    re.IGNORECASE,
)
CANDUMP_HASH_RE = re.compile(
    r"^(?:\(([-+0-9.]+)\)\s+)?(\S+)\s+([0-9A-Fa-f]+)#([0-9A-Fa-f]*)"
)
CANDUMP_BRACKET_RE = re.compile(
    r"^(?:\(([-+0-9.]+)\)\s+)?(\S+)\s+([0-9A-Fa-f]+)\s+\[(\d+)\]\s+(.*)$"
)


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
        raw_id, raw_len, raw_data, raw_ts = match.groups()
        can_id = int(raw_id.removeprefix("0x").removeprefix("0X"), 16)
        dlc = int(raw_len)
        tokens = re.findall(r"\b[0-9A-Fa-f]{1,2}\b", raw_data)
        data = bytes(int(token, 16) for token in tokens[:dlc])
        return CanFrame(float(raw_ts), can_id, data, source="EyeCAN log")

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
        dlc = int(raw_len)
        tokens = re.findall(r"\b[0-9A-Fa-f]{1,2}\b", raw_data)
        return CanFrame(
            float(raw_ts) if raw_ts else (fallback_timestamp or time.time()),
            int(raw_id, 16),
            bytes(int(token, 16) for token in tokens[:dlc]),
            channel=channel,
            source="candump",
        )

    # Simple CSV: timestamp,id,dlc,data
    try:
        row = next(csv.reader([text]))
        if len(row) >= 4:
            timestamp = float(row[0].strip())
            id_text = row[1].strip().lower().removeprefix("0x")
            can_id = int(id_text, 16)
            dlc = int(row[2].strip())
            data_text = ",".join(row[3:])
            tokens = re.findall(r"\b[0-9A-Fa-f]{1,2}\b", data_text)
            return CanFrame(timestamp, can_id, bytes(int(x, 16) for x in tokens[:dlc]), source="CSV")
    except (ValueError, csv.Error, StopIteration):
        pass

    return None


def iter_can_log(path: str | Path) -> Iterable[CanFrame]:
    """Yield frames without loading the complete log into memory."""
    with Path(path).open(
        "r", encoding="utf-8", errors="ignore", buffering=1024 * 1024
    ) as handle:
        for line in handle:
            frame = parse_can_line(line)
            if frame is not None:
                yield frame


def read_can_log(path: str | Path) -> list[CanFrame]:
    """Read a complete log; intended for tests and callers needing random access."""
    return list(iter_can_log(path))


def _choice_text(value: Any) -> str:
    if value is None:
        return "-"
    return str(value).strip()


class DbcRegistry:
    """Loads a folder of DBC files and decodes each CAN ID with a deterministic priority."""

    DEFAULT_PRIORITY = [
        "opObjects.dbc",
        "opHazards.dbc",
        "opLanesHost.dbc",
        "opLanesAdjacent.dbc",
        "opFailsafes.dbc",
        "AfterMarket.dbc",
        "AfterMarket TSR_727only.dbc",
        "CarInfo.dbc",
        "SeeQInfo_EyeQ4.dbc",
    ]

    def __init__(self) -> None:
        self.folder = Path()
        self.databases: dict[str, Any] = {}
        self.messages: dict[int, tuple[str, Any]] = {}
        self.choice_maps: dict[int, dict[str, dict[Any, Any]]] = {}
        self.load_errors: list[str] = []

    def load_folder(self, folder: str | Path) -> None:
        if cantools is None:
            raise RuntimeError("缺少 cantools，請執行 pip install -r requirements.txt")
        self.folder = Path(folder)
        self.databases.clear()
        self.messages.clear()
        self.choice_maps.clear()
        self.load_errors.clear()

        paths = list(self.folder.glob("*.dbc"))
        priority = {name: index for index, name in enumerate(self.DEFAULT_PRIORITY)}
        paths.sort(key=lambda p: (priority.get(p.name, 999), p.name.lower()))

        for path in paths:
            try:
                db = cantools.database.load_file(path, strict=False)
                self.databases[path.name] = db
                for message in db.messages:
                    if message.frame_id not in self.messages:
                        self.messages[message.frame_id] = (path.name, message)
                        self.choice_maps[message.frame_id] = {
                            signal.name: signal.choices
                            for signal in message.signals
                            if signal.choices
                        }
            except Exception as exc:  # malformed third-party DBC should not stop all decoding
                self.load_errors.append(f"{path.name}: {exc}")

    def decode(self, frame: CanFrame) -> DecodedFrame:
        result = DecodedFrame(frame=frame)
        entry = self.messages.get(frame.can_id)
        if entry is None:
            return result
        dbc_name, message = entry
        result.message_name = message.name
        result.dbc_name = dbc_name
        try:
            result.signals = message.decode(frame.data, decode_choices=False, allow_truncated=True)
            choice_maps = self.choice_maps.get(frame.can_id, {})
            result.display_signals = {
                name: _choice_text(choice_maps.get(name, {}).get(value, value))
                for name, value in result.signals.items()
            }
        except Exception as exc:
            result.decode_error = str(exc)
        return result

    def summary(self) -> str:
        return f"{len(self.databases)} DBC / {len(self.messages)} CAN IDs"


@dataclass
class EntityState:
    values: dict[str, Any] = field(default_factory=dict)
    display: dict[str, str] = field(default_factory=dict)
    last_wall: float = 0.0
    last_timestamp: float = 0.0

    def update(self, decoded: DecodedFrame) -> None:
        self.values.update(decoded.signals)
        self.display.update(decoded.display_signals)
        self.last_wall = time.monotonic()
        self.last_timestamp = decoded.frame.timestamp


@dataclass
class RawMessageState:
    can_id: int
    name: str = "Unknown"
    data: bytes = b""
    timestamp: float = 0.0
    count: int = 0
    hz: float = 0.0
    decoded: dict[str, str] = field(default_factory=dict)
    _last_wall: float = 0.0

    def update(self, decoded: DecodedFrame) -> None:
        now = time.monotonic()
        if self._last_wall:
            delta = now - self._last_wall
            if delta > 0:
                instant = 1.0 / delta
                self.hz = instant if self.hz == 0 else self.hz * 0.85 + instant * 0.15
        self._last_wall = now
        self.name = decoded.message_name
        self.data = decoded.frame.data
        self.timestamp = decoded.frame.timestamp
        self.count += 1
        self.decoded = decoded.display_signals


class ME8State:
    """Current decoded state, independent from the GUI."""

    def __init__(self, raw_history_size: int = 3000) -> None:
        self.warnings = EntityState()
        self.vehicle = EntityState()
        self.tsr = EntityState()
        self.gyro = EntityState()
        self.system = EntityState()
        self.object_header = EntityState()
        self.hazard_header = EntityState()
        self.failsafes = EntityState()
        self.host_header = EntityState()
        self.adjacent_header = EntityState()
        self.objects = {index: EntityState() for index in range(1, 13)}
        self.hazards = {index: EntityState() for index in range(4)}
        self.host_lanes = {"left": EntityState(), "right": EntityState()}
        self.adjacent_lanes = {index: EntityState() for index in range(1, 5)}
        self.raw_latest: dict[int, RawMessageState] = {}
        self.raw_history: deque[DecodedFrame] = deque(maxlen=raw_history_size)
        self.signal_values: dict[tuple[int, str], tuple[Any, str, float]] = {}
        self.total_frames = 0
        self.decoded_frames = 0
        self.unknown_frames = 0
        self.last_frame_wall = 0.0
        self.source_name = "未連線"
        self.source_status = "停止"

    def reset(self) -> None:
        self.__init__(self.raw_history.maxlen)

    def apply(self, decoded: DecodedFrame) -> None:
        frame = decoded.frame
        self.total_frames += 1
        self.last_frame_wall = time.monotonic()
        if decoded.signals:
            self.decoded_frames += 1
        else:
            self.unknown_frames += 1

        raw = self.raw_latest.setdefault(frame.can_id, RawMessageState(frame.can_id))
        raw.update(decoded)
        self.raw_history.append(decoded)
        for name, value in decoded.signals.items():
            self.signal_values[(frame.can_id, name)] = (
                value,
                decoded.display_signals.get(name, str(value)),
                frame.timestamp,
            )

        can_id = frame.can_id
        if can_id in (0x700, 0x701):
            self.warnings.update(decoded)
        elif can_id == 0x760:
            self.vehicle.update(decoded)
        elif can_id in (0x711, 0x727):
            self.tsr.update(decoded)
        elif can_id == 0x703:
            self.gyro.update(decoded)
        elif can_id in (0x410, 0x411, 0x412, 0x413):
            self.system.update(decoded)
        elif can_id == 0x541:
            self.object_header.update(decoded)
        elif 0x500 <= can_id <= 0x523:
            slot = (can_id - 0x500) // 3 + 1
            if slot in self.objects:
                self.objects[slot].update(decoded)
        elif can_id == 0x486:
            self.hazard_header.update(decoded)
        elif can_id == 0x487:
            self.hazard_header.update(decoded)
        elif can_id in (0x488, 0x48A, 0x48C, 0x48E):
            slot = (can_id - 0x488) // 2
            self.hazards[slot].update(decoded)
        elif can_id in (0x489, 0x48B, 0x48D, 0x48F):
            slot = (can_id - 0x489) // 2
            self.hazards[slot].update(decoded)
        elif can_id == 0x690:
            self.failsafes.update(decoded)
        elif can_id == 0x76E:
            self.host_header.update(decoded)
        elif can_id in (0x770, 0x772):
            side = "left" if can_id == 0x770 else "right"
            self.host_lanes[side].update(decoded)
        elif can_id in (0x771, 0x773):
            side = "left" if can_id == 0x771 else "right"
            self.host_lanes[side].update(decoded)
        elif can_id == 0x782:
            self.adjacent_header.update(decoded)
        elif 0x784 <= can_id <= 0x78B:
            slot = (can_id - 0x784) // 2 + 1
            if slot in self.adjacent_lanes:
                self.adjacent_lanes[slot].update(decoded)

    @staticmethod
    def first(entity: EntityState, *names: str, default: Any = None) -> Any:
        for name in names:
            if name in entity.values:
                return entity.values[name]
        return default

    @staticmethod
    def text(entity: EntityState, *names: str, default: str = "-") -> str:
        for name in names:
            if name in entity.display:
                return entity.display[name]
            if name in entity.values:
                return str(entity.values[name])
        return default

    def active_objects(self, stale_seconds: float = 0.8) -> list[tuple[int, EntityState]]:
        now = time.monotonic()
        count = self.first(self.object_header, "Num_Of_Video_Objs", default=12)
        try:
            max_count = max(0, min(12, int(count)))
        except (TypeError, ValueError):
            max_count = 12
        result = []
        for slot, entity in self.objects.items():
            if slot <= max_count and entity.last_wall and now - entity.last_wall <= stale_seconds:
                result.append((slot, entity))
        return result

    def active_hazards(self, stale_seconds: float = 0.8) -> list[tuple[int, EntityState]]:
        now = time.monotonic()
        count = self.first(self.hazard_header, "Num_Hazards_Objects", default=4)
        try:
            max_count = max(0, min(4, int(count)))
        except (TypeError, ValueError):
            max_count = 4
        return [
            (slot, entity)
            for slot, entity in self.hazards.items()
            if slot < max_count and entity.last_wall and now - entity.last_wall <= stale_seconds
        ]

    def snapshot(self) -> dict[str, Any]:
        def entity(entity_state: EntityState) -> dict[str, Any]:
            return {
                "values": entity_state.values,
                "display": entity_state.display,
                "last_timestamp": entity_state.last_timestamp,
            }

        return {
            "created_at": time.strftime("%Y-%m-%d %H:%M:%S"),
            "source": self.source_name,
            "statistics": {
                "total_frames": self.total_frames,
                "decoded_frames": self.decoded_frames,
                "unknown_frames": self.unknown_frames,
            },
            "warnings": entity(self.warnings),
            "vehicle": entity(self.vehicle),
            "tsr": entity(self.tsr),
            "gyro": entity(self.gyro),
            "system": entity(self.system),
            "object_header": entity(self.object_header),
            "objects": {str(k): entity(v) for k, v in self.objects.items()},
            "hazard_header": entity(self.hazard_header),
            "hazards": {str(k): entity(v) for k, v in self.hazards.items()},
            "host_lanes": {k: entity(v) for k, v in self.host_lanes.items()},
            "adjacent_lanes": {str(k): entity(v) for k, v in self.adjacent_lanes.items()},
            "failsafes": entity(self.failsafes),
        }

    def save_snapshot(self, path: str | Path) -> None:
        Path(path).write_text(json.dumps(self.snapshot(), ensure_ascii=False, indent=2, default=str), encoding="utf-8")
