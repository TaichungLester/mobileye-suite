"""Copy files from shared/ into every firmware folder that compiles them.

Arduino IDE and PlatformIO only compile files inside the sketch / src folder,
so each project needs its own copy. The file under shared/ is the single source
of truth: edit that one, then run this script.

  python tools/sync_shared.py          # copy to all targets
  python tools/sync_shared.py --check  # exit 1 if any copy differs
"""
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]

# shared source -> folders that need a copy of it
SHARED = {
    "shared/me6_frames.h": [
        "firmware/fisheye-kit/esp32_kit",
        "firmware/fisheye-kit/esp32_vehicle",
        "firmware/fisheye-kit/esp32_canbridge",
        "firmware/fisheye-kit/esp32_canbridge2",
    ],
    "shared/mois/mois.h": ["tools/mois_capture", "archive/antipinch-prototype/src"],
    "shared/mois/mois.cpp": ["tools/mois_capture", "archive/antipinch-prototype/src"],
}


def pairs():
    for source, folders in SHARED.items():
        src = ROOT / source
        for folder in folders:
            yield src, ROOT / folder / src.name


def main() -> int:
    stale = [(s, t) for s, t in pairs() if not t.exists() or t.read_bytes() != s.read_bytes()]
    if "--check" in sys.argv:
        for _, t in stale:
            print(f"out of date: {t.relative_to(ROOT)}")
        return 1 if stale else 0
    for s, t in stale:
        t.write_bytes(s.read_bytes())
        print(f"updated {t.relative_to(ROOT)}")
    print(f"{sum(len(v) for v in SHARED.values())} copies in sync with shared/")
    return 0


if __name__ == "__main__":
    sys.exit(main())
