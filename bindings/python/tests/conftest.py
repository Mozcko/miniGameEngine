"""The tests read the assets of the repository, also when `mge` is an installed wheel, which has none."""

import os
from pathlib import Path

os.environ.setdefault("MGE_ASSET_DIR", str(Path(__file__).resolve().parents[3] / "assets"))
