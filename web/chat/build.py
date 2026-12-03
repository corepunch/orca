"""Copy the Chat landing page and prepare its existing iPhone captures."""

import argparse
from pathlib import Path
import shutil

from PIL import Image


ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "web/chat"
CAPTURES = ROOT / "marketing/chat/app-store/captures"
SCREENSHOTS = {
    "contacts": "01-contacts",
    "people-wide": "02-contacts-wide",
    "inbox": "03-inbox",
    "messages": "04-messages",
    "photos": "05-photos",
    "groups": "06-groups",
}


def build(destination):
    assets = destination / "assets"
    assets.mkdir(parents=True, exist_ok=True)
    for name in ("index.html", "style.css", "downloads.js"):
        shutil.copyfile(SOURCE / name, destination / name)
    for name, capture in SCREENSHOTS.items():
        with Image.open(CAPTURES / f"{capture}.png") as screenshot:
            screenshot.thumbnail((640, 1385), Image.Resampling.LANCZOS)
            screenshot.save(assets / f"{name}.webp", quality=86, method=6)
    with Image.open(ROOT / "apps/chat/assets/app-icon.png") as icon:
        icon.thumbnail((96, 96), Image.Resampling.LANCZOS)
        icon.save(assets / "icon.png", optimize=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path)
    build(parser.parse_args().destination)
