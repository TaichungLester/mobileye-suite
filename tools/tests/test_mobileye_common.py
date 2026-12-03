import subprocess
import sys
from pathlib import Path

TOOLS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))

from mobileye_common.can_log import parse_can_line  # noqa: E402
from mobileye_common.gcan import build_can_obj  # noqa: E402


def test_eyecan_line_keeps_flags():
    f = parse_can_line("id = 700, len = 8, data = 0 0 0 1 21 1 0 0, flags = 1, timestamp = 96.556")
    assert (f.can_id, f.timestamp, f.flags) == (0x700, 96.556, 1)
    assert f.hex_data == "00 00 00 01 21 01 00 00"


def test_eyecan_line_short_dlc_and_rx_flag():
    f = parse_can_line("id = 760, len = 3, data = 0 af 19, flags = 0, timestamp = 1.0")
    assert f.data == bytes([0, 0xAF, 0x19]) and f.flags == 0


def test_other_formats_and_comments():
    assert parse_can_line("(1.5) can0 700#0000000121010000").can_id == 0x700
    assert parse_can_line("can0 760 [2] AA BB").data == b"\xAA\xBB"
    assert parse_can_line("96.556,703,2,01 02").data == b"\x01\x02"
    assert parse_can_line("# comment") is None
    assert parse_can_line("") is None


def test_build_can_obj_extended_and_standard():
    m = build_can_obj(0x0CFF0C22, [1, 2, 3, 4, 5, 6, 7, 8], extended=True)
    assert m.ExternFlag == 1 and m.DataLen == 8 and list(m.Data) == [1, 2, 3, 4, 5, 6, 7, 8]
    m = build_can_obj(0x700, b"\x01\x02")
    assert m.ExternFlag == 0 and m.DataLen == 2


def test_build_can_obj_rejects_bad_input():
    for args in [(0x800, [0]), (0x700, [0] * 9)]:
        try:
            build_can_obj(*args)
        except ValueError:
            continue
        raise AssertionError(f"accepted {args}")


def test_me6_frames_copies_in_sync():
    result = subprocess.run([sys.executable, str(TOOLS / "fisheye" / "sync_me6_frames.py"), "--check"])
    assert result.returncode == 0, "run: python tools/fisheye/sync_me6_frames.py"
