import queue
import time
from pathlib import Path

from me8_monitor.core import DbcRegistry, ME8State, iter_can_log, parse_can_line, read_can_log
from me8_monitor.sources import ReplaySource

ROOT = Path(__file__).resolve().parents[1]


def test_parse_eyecan_line():
    line = "id = 700, len = 8, data = 0 0 0 1 21 1 0 0, flags = 0, timestamp = 96.556"
    frame = parse_can_line(line)
    assert frame is not None
    assert frame.can_id == 0x700
    assert frame.data == bytes.fromhex("00 00 00 01 21 01 00 00")


def test_decode_sample():
    registry = DbcRegistry()
    registry.load_folder(ROOT / "dbc")
    frames = read_can_log(ROOT / "samples" / "Ford_test_excerpt.log")
    assert len(frames) > 100
    state = ME8State()
    for frame in frames[:5000]:
        state.apply(registry.decode(frame))
    assert state.total_frames > 100
    assert state.decoded_frames > 50
    assert state.vehicle.values.get("speed") is not None
    assert state.object_header.values.get("Num_Of_Video_Objs") is not None
    assert len(state.raw_latest) > 10


def test_iter_can_log_streams_frames(tmp_path):
    path = tmp_path / "測試 log.log"
    path.write_text(
        "id = 700, len = 2, data = 0 1, flags = 0, timestamp = 1.0\n"
        "not a CAN line\n"
        "id = 760, len = 2, data = 2 3, flags = 0, timestamp = 2.0\n",
        encoding="utf-8",
    )
    frames = iter_can_log(path)
    assert iter(frames) is frames
    assert [frame.can_id for frame in frames] == [0x700, 0x760]


def test_replay_source_can_loop_and_stop_after_current_cycle(tmp_path):
    path = tmp_path / "loop.log"
    path.write_text(
        "id = 700, len = 1, data = 0, flags = 0, timestamp = 1.00\n"
        "id = 760, len = 1, data = 1, flags = 0, timestamp = 1.01\n",
        encoding="utf-8",
    )
    events = queue.Queue()
    source = ReplaySource(events, path, speed=1.0, loop=True)
    source.start()
    deadline = time.monotonic() + 2.0
    while source.total < 4 and time.monotonic() < deadline:
        time.sleep(0.005)
    source.set_loop(False)
    source.join(timeout=2.0)

    assert not source.is_alive()
    assert source.total >= 4
    frames = []
    statuses = []
    while not events.empty():
        event = events.get_nowait()
        if event["type"] == "frame":
            frames.append(event["frame"])
        elif event["type"] == "status":
            statuses.append(event["text"])
    assert [frame.can_id for frame in frames[:4]] == [0x700, 0x760, 0x700, 0x760]
    assert any("重新播放" in text for text in statuses)
    assert statuses[-1].startswith("重播完成")
