#!/usr/bin/env python3
"""Draw the Shuffle button's "on" and Smart Shuffle icons and write them as an LVGL C file.

Both start from the Material shuffle icon that the SquareLine project uses for the "off" state, so
the three states share one set of arrows. "On" adds a dot under the arrows; Smart Shuffle also
swaps the upper-left tail for a sparkle. The icons are alpha-only, coloured by the style that
shows them. Needs Pillow.

Usage: tools/make_shuffle_icons.py [--preview out.png]
"""

import argparse
import pathlib

from PIL import Image, ImageChops, ImageDraw

ROOT = pathlib.Path(__file__).resolve().parent.parent
SOURCE = ROOT / "sq_studio_prj/assets/shuffle_40dp_E3E3E3_FILL0_wght400_GRAD0_opsz40.png"
OUTPUT = ROOT / "components/ui/ui_img_shuffle.c"

SIZE = 40
SCALE = 8  # Shapes are drawn this many times larger and scaled down, which smooths their edges
DOT_CENTRE = (20.0, 37.5)
DOT_RADIUS = 1.75
TAIL_BOX = (0.0, 0.0, 18.5, 17.5)  # Holds the upper-left tail and nothing else of the arrows
SPARKLE_CENTRE = (11.5, 11.5)
SPARKLE_RADIUS = 6.5
SPARKLE_POINTEDNESS = 0.62  # Exponent of the superellipse: lower gives thinner points


def scaled(*values):
    return [v * SCALE for v in values]


def sparkle_outline():
    """Points of a four-pointed star with inward-curved sides."""
    cx, cy = SPARKLE_CENTRE
    steps = 24
    quarter = []
    for i in range(steps + 1):
        x = i / steps
        y = (1 - x**SPARKLE_POINTEDNESS) ** (1 / SPARKLE_POINTEDNESS)
        quarter.append((x * SPARKLE_RADIUS, y * SPARKLE_RADIUS))
    points = []
    for sx, sy, order in ((1, 1, 1), (1, -1, -1), (-1, -1, 1), (-1, 1, -1)):
        for x, y in quarter[::order]:
            points.append(((cx + sx * x) * SCALE, (cy + sy * y) * SCALE))
    return points


def draw_icons():
    arrows = Image.open(SOURCE).convert("RGBA").getchannel("A")
    big = (SIZE * SCALE, SIZE * SCALE)

    dot = Image.new("L", big, 0)
    cx, cy = DOT_CENTRE
    ImageDraw.Draw(dot).ellipse(
        scaled(cx - DOT_RADIUS, cy - DOT_RADIUS, cx + DOT_RADIUS, cy + DOT_RADIUS), fill=255
    )
    dot = dot.resize((SIZE, SIZE), Image.LANCZOS)

    sparkle = Image.new("L", big, 0)
    ImageDraw.Draw(sparkle).polygon(sparkle_outline(), fill=255)
    sparkle = sparkle.resize((SIZE, SIZE), Image.LANCZOS)

    tailless = arrows.copy()
    ImageDraw.Draw(tailless).rectangle([int(v) for v in TAIL_BOX], fill=0)

    on = ImageChops.lighter(arrows, dot)
    smart = ImageChops.lighter(ImageChops.lighter(tailless, sparkle), dot)
    return {"ui_img_shuffle_on": on, "ui_img_shuffle_smart": smart}


def c_source(icons):
    lines = [
        "/**",
        " * @file ui_img_shuffle.c",
        ' * @brief Shuffle button icons for the "on" and Smart Shuffle states, alpha only',
        " *",
        " * Written by tools/make_shuffle_icons.py; change the icons there.",
        " */",
        "",
        '#include "lvgl.h"',
        "",
        "// clang-format off",
    ]
    for name, icon in icons.items():
        data = icon.tobytes()
        lines.append(f"static const uint8_t {name}_data[] = {{")
        for row in range(SIZE):
            chunk = data[row * SIZE : (row + 1) * SIZE]
            lines.append("    " + ",".join(f"0x{b:02x}" for b in chunk) + ",")
        lines += [
            "};",
            "",
            f"const lv_img_dsc_t {name} = {{",
            "    .header.cf          = LV_IMG_CF_ALPHA_8BIT,",
            "    .header.always_zero = 0,",
            f"    .header.w           = {SIZE},",
            f"    .header.h           = {SIZE},",
            f"    .data_size          = sizeof({name}_data),",
            f"    .data               = {name}_data,",
            "};",
            "",
        ]
    lines += ["// clang-format on", ""]
    return "\n".join(lines)


def preview(icons, path):
    """Save the off, on and Smart Shuffle icons side by side, enlarged, as the knob colours them."""
    off = Image.open(SOURCE).convert("RGBA").getchannel("A")
    states = [(off, (0xE3, 0xE3, 0xE3))] + [(icon, (0x1D, 0xDA, 0x63)) for icon in icons.values()]
    zoom = 6
    sheet = Image.new("RGB", (len(states) * 50 * zoom, 50 * zoom), "black")
    for i, (alpha, colour) in enumerate(states):
        tile = Image.new("RGB", (50, 50), "black")
        tile.paste(Image.new("RGB", (SIZE, SIZE), colour), (5, 5), alpha)
        sheet.paste(tile.resize((50 * zoom, 50 * zoom), Image.LANCZOS), (i * 50 * zoom, 0))
    sheet.save(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--preview", help="also save an enlarged picture of the three states")
    args = parser.parse_args()
    icons = draw_icons()
    OUTPUT.write_text(c_source(icons))
    if args.preview:
        preview(icons, args.preview)


if __name__ == "__main__":
    main()
