"""Locate the optional Python reference for synthetic parity checks."""
import os
from pathlib import Path
import sys


def use_reference():
    default = Path(__file__).resolve().parents[2] / "elan-touch-linux"
    source = Path(os.environ.get("ELAN_TOUCH_REFERENCE_DIR", default)).expanduser()
    if not (source / "elantouch" / "match.py").is_file():
        raise SystemExit(
            "Set ELAN_TOUCH_REFERENCE_DIR to a checkout of "
            "https://github.com/Tech-Fear/elan-touch-linux"
        )
    sys.path.insert(0, str(source))
