"""Copy shared/me6_frames.h into every Arduino sketch folder that uses it.

Arduino IDE only compiles files inside the sketch folder, so each sketch needs
its own copy. shared/me6_frames.h is the single source of truth: edit or
regenerate that file, then run this script.

  python tools/fisheye/sync_me6_frames.py          # copy to all sketches
  python tools/fisheye/sync_me6_frames.py --check  # exit 1 if any copy differs
"""
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
SOURCE = ROOT / "shared" / "me6_frames.h"
SKETCHES = ["esp32_kit", "esp32_vehicle", "esp32_canbridge", "esp32_canbridge2"]
TARGETS = [ROOT / "firmware" / "fisheye-kit" / s / "me6_frames.h" for s in SKETCHES]


def main() -> int:
    data = SOURCE.read_bytes()
    stale = [t for t in TARGETS if not t.exists() or t.read_bytes() != data]
    if "--check" in sys.argv:
        for t in stale:
            print(f"out of date: {t.relative_to(ROOT)}")
        return 1 if stale else 0
    for t in stale:
        t.write_bytes(data)
        print(f"updated {t.relative_to(ROOT)}")
    print(f"{len(TARGETS)} sketches in sync with {SOURCE.relative_to(ROOT)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
