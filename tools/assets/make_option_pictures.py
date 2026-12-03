#!/usr/bin/env python3
"""Make the zoomed in-game pictures shown beside the Options rows.

usage: make_option_pictures.py <capture_dir> [out_dir]

capture_dir  frames from a hidden scripted run that steps through every value, named
             <row>_<value>[-<frame>].png (row without the mgr_ prefix), e.g.
             texture_filtering_16x-14832.png
out_dir      default assets/options

Each picture is a small square crop of the frame where the setting shows most,
scaled to 420x420 (mgr_pictures::kPictureSize) and saved as
mgr_<row>_<value>.jpg, the name src/mgr_options_pictures.cpp looks for. Rows
without a crop below keep their drawn diagram. Needs Pillow.
"""
import argparse
import re
import sys
from pathlib import Path

try:
    from PIL import Image
except ImportError:
    sys.exit("make_option_pictures.py needs Pillow (pip install pillow)")

PICTURE_SIZE = 420
JPEG_QUALITY = 88
FRAME_SUFFIX = re.compile(r"-\d+$")  # the harness appends the frame number

# Row -> (centre x, centre y, side): x as a fraction of the frame width, y and the
# side of the height. Tuned on the prologue frame the capture script stops at.
# Rows whose change does not show in a 1280x720 frame (anti-aliasing, shadows,
# transparency AA, model detail, upscaling) are left to the diagrams.
CROPS = {
    "texture_filtering": (0.60, 0.50, 0.25),  # the road at a grazing angle
    "brightness": (0.50, 0.50, 0.60),
    "sharpening": (0.524, 0.38, 0.13),       # brick and windows
    "bloom": (0.70, 0.376, 0.15),            # the fire behind the palm
    "film_grain": (0.47, 0.11, 0.15),        # flat sky
}


def crop_box(width, height, crop):
    cx, cy, side = crop
    size = round(side * height)
    left = min(max(round(cx * width - size / 2), 0), width - size)
    top = min(max(round(cy * height - size / 2), 0), height - size)
    return left, top, left + size, top + size


def picture(frame_path, crop):
    with Image.open(frame_path) as frame:
        frame = frame.convert("RGB")
        part = frame.crop(crop_box(frame.width, frame.height, crop))
        return part.resize((PICTURE_SIZE, PICTURE_SIZE), Image.Resampling.LANCZOS)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("capture_dir", type=Path)
    parser.add_argument("out_dir", type=Path, nargs="?",
                        default=Path(__file__).resolve().parents[2] / "assets" / "options")
    args = parser.parse_args(argv)
    args.out_dir.mkdir(parents=True, exist_ok=True)
    made = 0
    for row, crop in CROPS.items():
        for frame_path in sorted(args.capture_dir.glob(f"{row}_*.png")):
            value = FRAME_SUFFIX.sub("", frame_path.stem[len(row) + 1:])
            out = args.out_dir / f"mgr_{row}_{value}.jpg"
            picture(frame_path, crop).save(out, quality=JPEG_QUALITY, optimize=True)
            made += 1
    print(f"{made} picture(s) in {args.out_dir}")
    return 0 if made else 1


if __name__ == "__main__":
    sys.exit(main())
