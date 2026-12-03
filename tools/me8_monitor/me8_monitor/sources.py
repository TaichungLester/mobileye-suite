from __future__ import annotations

import queue
import threading
import time
from pathlib import Path
from typing import Any

from .core import CanFrame, parse_can_line


class SourceBase(threading.Thread):
    def __init__(self, output: queue.Queue, name: str) -> None:
        super().__init__(daemon=True)
        self.output = output
        self.name = name
        self.stop_event = threading.Event()
        self.pause_event = threading.Event()
        self.pause_event.set()

    def stop(self) -> None:
        self.stop_event.set()
        self.pause_event.set()

    def pause(self) -> None:
        self.pause_event.clear()

    def resume(self) -> None:
        self.pause_event.set()

    def emit_status(self, text: str, *, connected: bool = False, progress: float | None = None) -> None:
        self.output.put({"type": "status", "text": text, "connected": connected, "progress": progress, "source": self.name})

    def emit_error(self, text: str) -> None:
        self.output.put({"type": "error", "text": text, "source": self.name})

    def emit_frame(self, frame: CanFrame) -> None:
        self.output.put({"type": "frame", "frame": frame, "source": self.name})


class ReplaySource(SourceBase):
    def __init__(
        self,
        output: queue.Queue,
        path: str | Path,
        speed: float = 1.0,
        loop: bool = False,
    ) -> None:
        super().__init__(output, f"文字檔重播：{Path(path).name}")
        self.path = Path(path)
        self.speed = speed
        self.loop = loop
        self.index = 0
        self.total = 0

    def set_speed(self, speed: float) -> None:
        self.speed = speed

    def set_loop(self, loop: bool) -> None:
        self.loop = loop

    def run(self) -> None:
        try:
            file_size = self.path.stat().st_size
            self.emit_status("正在串流讀取文字檔…", connected=True, progress=0.0)
            cycle = 1
            with self.path.open(
                "r", encoding="utf-8", errors="ignore", buffering=1024 * 1024
            ) as handle:
                while not self.stop_event.is_set():
                    previous_timestamp: float | None = None
                    cycle_frames = 0
                    while not self.stop_event.is_set():
                        line = handle.readline()
                        if not line:
                            break
                        frame = parse_can_line(line)
                        if frame is None:
                            continue
                        index = self.total
                        self.total += 1
                        cycle_frames += 1
                        if previous_timestamp is not None:
                            source_delta = max(0.0, min(1.0, frame.timestamp - previous_timestamp))
                            speed = self.speed
                            if speed > 0 and source_delta:
                                deadline = time.monotonic() + source_delta / speed
                                while not self.stop_event.is_set() and time.monotonic() < deadline:
                                    self.pause_event.wait()
                                    time.sleep(min(0.01, max(0.0, deadline - time.monotonic())))
                        previous_timestamp = frame.timestamp

                        self.pause_event.wait()
                        if self.stop_event.is_set():
                            break
                        self.index = index
                        self.emit_frame(frame)
                        if cycle_frames == 1 or cycle_frames % 1000 == 0:
                            progress = min(1.0, handle.tell() / file_size) if file_size else 0.0
                            prefix = f"第 {cycle} 輪 · " if self.loop or cycle > 1 else ""
                            self.emit_status(
                                f"{prefix}重播 {cycle_frames:,} frames（{progress:.1%}）",
                                connected=True,
                                progress=progress,
                            )

                    if not cycle_frames:
                        if not self.total:
                            raise RuntimeError("檔案中找不到可辨識的 CAN 資料。")
                        break
                    if self.stop_event.is_set():
                        break
                    if not self.loop:
                        break
                    cycle += 1
                    handle.seek(0)
                    self.emit_status(
                        f"第 {cycle - 1} 輪完成，正在重新播放…",
                        connected=True,
                        progress=0.0,
                    )

            if not self.stop_event.is_set():
                self.emit_status(f"重播完成，共 {self.total:,} frames", connected=False, progress=1.0)
        except Exception as exc:
            self.emit_error(str(exc))
        finally:
            if self.stop_event.is_set():
                self.emit_status("已停止", connected=False)


class TailFileSource(SourceBase):
    def __init__(self, output: queue.Queue, path: str | Path, from_start: bool = False) -> None:
        super().__init__(output, f"即時追蹤：{Path(path).name}")
        self.path = Path(path)
        self.from_start = from_start

    def run(self) -> None:
        try:
            with self.path.open("r", encoding="utf-8", errors="ignore") as handle:
                if not self.from_start:
                    handle.seek(0, 2)
                self.emit_status("正在追蹤 EyeCAN 文字檔", connected=True)
                while not self.stop_event.is_set():
                    self.pause_event.wait()
                    line = handle.readline()
                    if not line:
                        time.sleep(0.05)
                        continue
                    frame = parse_can_line(line)
                    if frame is not None:
                        self.emit_frame(frame)
        except Exception as exc:
            self.emit_error(str(exc))
        finally:
            self.emit_status("已停止追蹤", connected=False)


class SerialTextSource(SourceBase):
    def __init__(self, output: queue.Queue, port: str, baudrate: int = 115200) -> None:
        super().__init__(output, f"序列埠文字：{port}")
        self.port = port
        self.baudrate = baudrate
        self.serial = None

    def stop(self) -> None:
        super().stop()
        if self.serial is not None:
            try:
                self.serial.close()
            except Exception:
                pass

    def run(self) -> None:
        try:
            import serial

            self.serial = serial.Serial(self.port, self.baudrate, timeout=0.2)
            self.emit_status(f"已連線 {self.port}", connected=True)
            while not self.stop_event.is_set():
                raw = self.serial.readline()
                if not raw:
                    continue
                frame = parse_can_line(raw.decode("utf-8", errors="ignore"))
                if frame is not None:
                    self.emit_frame(frame)
        except ImportError:
            self.emit_error("缺少 pyserial，請執行 pip install -r requirements.txt")
        except Exception as exc:
            self.emit_error(str(exc))
        finally:
            self.emit_status("序列埠已斷線", connected=False)


class PythonCanSource(SourceBase):
    def __init__(self, output: queue.Queue, config: dict[str, Any]) -> None:
        interface = str(config.get("interface", "slcan"))
        channel = str(config.get("channel", "COM3"))
        super().__init__(output, f"即時 CAN：{interface}/{channel}")
        self.config = config
        self.bus = None
        self.record_handle = None

    def stop(self) -> None:
        super().stop()
        if self.bus is not None:
            try:
                self.bus.shutdown()
            except Exception:
                pass
        if self.record_handle is not None:
            try:
                self.record_handle.close()
            except Exception:
                pass

    def run(self) -> None:
        try:
            import can

            interface = str(self.config.get("interface", "slcan")).strip()
            channel: Any = str(self.config.get("channel", "COM3")).strip()
            bitrate = int(self.config.get("bitrate", 500000))
            kwargs: dict[str, Any] = {"interface": interface, "channel": channel}
            if interface not in {"virtual"}:
                kwargs["bitrate"] = bitrate
            if interface == "slcan" and self.config.get("serial_baud"):
                kwargs["tty_baudrate"] = int(self.config["serial_baud"])
            if interface in {"vector", "kvaser"}:
                try:
                    kwargs["channel"] = int(channel)
                except ValueError:
                    pass

            self.bus = can.Bus(**kwargs)
            record_path = str(self.config.get("record_path", "")).strip()
            if record_path:
                self.record_handle = Path(record_path).open("a", encoding="utf-8")
            self.emit_status("CAN 已連線（唯讀監看）", connected=True)

            while not self.stop_event.is_set():
                message = self.bus.recv(timeout=0.2)
                if message is None or message.is_error_frame:
                    continue
                frame = CanFrame(
                    timestamp=float(message.timestamp or time.time()),
                    can_id=int(message.arbitration_id),
                    data=bytes(message.data),
                    channel=str(getattr(message, "channel", channel) or channel),
                    source=f"python-can/{interface}",
                    is_extended=bool(message.is_extended_id),
                )
                self.emit_frame(frame)
                if self.record_handle is not None:
                    line = (
                        f"id = {frame.can_id:X}, len = {frame.dlc}, data = {frame.hex_data}, "
                        f"flags = 0, timestamp = {frame.timestamp:.6f}\n"
                    )
                    self.record_handle.write(line)
                    self.record_handle.flush()
        except ImportError:
            self.emit_error("缺少 python-can，請執行 pip install -r requirements.txt")
        except Exception as exc:
            self.emit_error(str(exc))
        finally:
            self.emit_status("CAN 已斷線", connected=False)
