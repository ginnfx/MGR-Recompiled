#!/usr/bin/env python3
"""Make the zoomed in-game pictures shown beside the Options rows.

usage: make_option_pictures.py [--raw-guest] <capture_dir> [out_dir]

capture_dir  frames from a hidden scripted run that steps through every value, named
             <row>_<value>[-<frame>].png (row without the mgr_ prefix), e.g.
             texture_filtering_16x-14832.png
out_dir      default assets/options
--raw-guest  the frames came from a MGR_NATIVE_CAPTURE_GUEST=1 run (internal
             resolution, no HUD scaling); they hold sRGB-encoded bytes and are
             decoded first

Each picture is a small square crop of the frame where the setting shows most,
scaled to 420x420 (mgr_pictures::kPictureSize) and saved as
mgr_<row>_<value>.jpg, the name src/mgr_options_pictures.cpp looks for. Rows
without a crop below, or without frames in capture_dir, are left as they are.
Needs Pillow.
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
# side of the height. The first group is tuned on 1280x720 prologue frames, the
# second on 2560x1440 --raw-guest frames from several spots in the same street.
CROPS = {
    "texture_filtering": (0.60, 0.50, 0.25),  # the road at a grazing angle
    "brightness": (0.50, 0.50, 0.60),
    "sharpening": (0.524, 0.38, 0.13),       # brick and windows
    "bloom": (0.70, 0.376, 0.15),            # the fire behind the palm
    "film_grain": (0.47, 0.11, 0.15),        # flat sky

    "upscaler": (0.50, 0.19, 0.13),          # the far house at the street's end
    "resolution_scale": (0.63, 0.43, 0.16),  # wreckage and grass
    "msaa": (0.512, 0.235, 0.10),            # roof edges at the street's end
    "transparency_aa": (0.735, 0.07, 0.12),  # palm leaves
    "global_illumination": (0.12, 0.34, 0.22),  # the shaded doorway on the left
    "shadow_resolution": (0.58, 0.80, 0.30), # Raiden's shadow on a wall
}

# Rows whose picture is not one square: whole boxes (left, top, right, bottom as
# fractions) stacked and fitted on a dark square.
STRIPS = {
    # The button legend under Options: SELECT CHANGE, then CONFIRM CANCEL.
    "prompt_style": ((0.073, 0.879, 0.286, 0.942), (0.294, 0.879, 0.500, 0.942)),
}
# Rows shown as the whole frame stretched to a screen shape (width / height).
SHAPES = {"aspect_ratio": {"16x9": 16 / 9, "16x10": 16 / 10}}
BACKGROUND = (8, 14, 18)


def fitted(parts):
    """The images stacked top to bottom, scaled to fit a centred dark square."""
    width = max(p.width for p in parts)
    height = sum(p.height for p in parts)
    scale = min(PICTURE_SIZE / width, PICTURE_SIZE / height)
    square = Image.new("RGB", (PICTURE_SIZE, PICTURE_SIZE), BACKGROUND)
    top = round((PICTURE_SIZE - height * scale) / 2)
    for part in parts:
        size = (round(part.width * scale), round(part.height * scale))
        square.paste(part.resize(size, Image.Resampling.LANCZOS),
                     ((PICTURE_SIZE - size[0]) // 2, top))
        top += size[1]
    return square


def crop_box(width, height, crop):
    cx, cy, side = crop
    size = round(side * height)
    left = min(max(round(cx * width - size / 2), 0), width - size)
    top = min(max(round(cy * height - size / 2), 0), height - size)
    return left, top, left + size, top + size


def srgb_decode(level):
    v = level / 255
    linear = v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4
    return round(linear * 255)


def load(frame_path, raw_guest):
    with Image.open(frame_path) as frame:
        frame = frame.convert("RGB")
    if raw_guest:
        frame = frame.point([srgb_decode(i) for i in range(256)] * 3)
    return frame


def picture(frame_path, crop, raw_guest=False):
    frame = load(frame_path, raw_guest)
    part = frame.crop(crop_box(frame.width, frame.height, crop))
    return part.resize((PICTURE_SIZE, PICTURE_SIZE), Image.Resampling.LANCZOS)


def strip_picture(frame_path, boxes, raw_guest=False):
    frame = load(frame_path, raw_guest)
    w, h = frame.width, frame.height
    return fitted([frame.crop((round(l * w), round(t * h), round(r * w), round(b * h)))
                   for l, t, r, b in boxes])


def shape_picture(frame_path, shape, raw_guest=False):
    frame = load(frame_path, raw_guest)
    return fitted([frame.resize((round(frame.height * shape), frame.height))])


def pictures(capture_dir, raw_guest):
    """(row, value, image) for every frame that has a picture to make."""
    for row in [*CROPS, *STRIPS, *SHAPES]:
        for frame_path in sorted(capture_dir.glob(f"{row}_*.png")):
            value = FRAME_SUFFIX.sub("", frame_path.stem[len(row) + 1:])
            if row in CROPS:
                yield row, value, picture(frame_path, CROPS[row], raw_guest)
            elif row in STRIPS:
                yield row, value, strip_picture(frame_path, STRIPS[row], raw_guest)
            elif value in SHAPES[row]:
                yield row, value, shape_picture(frame_path, SHAPES[row][value], raw_guest)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("capture_dir", type=Path)
    parser.add_argument("out_dir", type=Path, nargs="?",
                        default=Path(__file__).resolve().parents[2] / "assets" / "options")
    parser.add_argument("--raw-guest", action="store_true")
    args = parser.parse_args(argv)
    args.out_dir.mkdir(parents=True, exist_ok=True)
    made = 0
    for row, value, image in pictures(args.capture_dir, args.raw_guest):
        out = args.out_dir / f"mgr_{row}_{value}.jpg"
        image.save(out, quality=JPEG_QUALITY, optimize=True)
        made += 1
    print(f"{made} picture(s) in {args.out_dir}")
    return 0 if made else 1


if __name__ == "__main__":
    sys.exit(main())
