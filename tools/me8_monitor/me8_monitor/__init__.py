"""Mobileye ME8 Output Monitor."""

import sys
from pathlib import Path

# Make tools/mobileye_common importable when running from a source checkout.
_TOOLS_DIR = Path(__file__).resolve().parents[2]
if (_TOOLS_DIR / "mobileye_common").is_dir() and str(_TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(_TOOLS_DIR))

__version__ = "0.3.0"
