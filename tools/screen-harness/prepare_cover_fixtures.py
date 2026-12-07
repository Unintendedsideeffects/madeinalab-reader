"""Prepare the public preview covers at the sizes used by the home themes."""

import argparse
from pathlib import Path

from PIL import Image, ImageOps

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("out_dir", type=Path)
args = parser.parse_args()
args.out_dir.mkdir(parents=True, exist_ok=True)

source = Path(__file__).with_name("fixtures") / "covers"
for path in sorted(source.glob("*.bmp")):
    with Image.open(path) as bitmap:
        cover = bitmap.convert("L")
    cover.convert("1").save(args.out_dir / path.name)
    for width, height in ((56, 56), (296, 468)):
        cover_variant = ImageOps.pad(cover, (width, height), Image.Resampling.LANCZOS, color=255)
        cover_variant.convert("1").save(args.out_dir / f"{path.stem}-W{width}_H{height}.bmp")
    side_variant = ImageOps.pad(cover, (136, 226), Image.Resampling.LANCZOS, color=255)
    side_variant.convert("1").save(args.out_dir / f"{path.stem}-226.bmp")
