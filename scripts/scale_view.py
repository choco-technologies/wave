#!/usr/bin/env python3
"""Makes views/800x1280 of views/480x800: the same page with its pixels scaled - across by 800/480, down by 1280/800.

The rent of an application grows from 480x700 to 800x1120. Fonts, radii, shadows and everything else that has no direction take the
smaller factor; so do the rules of a square box (width equal to height), so that they stay round. translateX() moves across,
translateY() down (the hidden rows and panes go off the rent by its whole width). Run it from anywhere after a change of the 480x800
page; the icon of the screen is icons/800x1280/.
"""
import pathlib
import re

ACROSS = 800 / 480
DOWN = 1280 / 800
ROOT = pathlib.Path(__file__).resolve().parent.parent / "views"
PAGE = "index.html"
PX = re.compile(r"(-?\d*\.?\d+)px")
HORIZONTAL = {"width", "min-width", "max-width", "left", "right", "margin-left", "margin-right", "padding-left", "padding-right"}
VERTICAL = {"height", "min-height", "max-height", "top", "bottom", "margin-top", "margin-bottom", "padding-top", "padding-bottom",
            "line-height"}
SHORTHAND = {"inset", "padding", "margin"}
MAX_FONT = 127                      # the largest font of the views of dmod


def scale(value, factor):
    return PX.sub(lambda m: "%gpx" % round(float(m.group(1)) * factor), value)


def transform(value):
    value = re.sub(r"translateX\(([^)]*)\)", lambda m: "translateX(" + scale(m.group(1), ACROSS) + ")", value)
    return re.sub(r"translateY\(([^)]*)\)", lambda m: "translateY(" + scale(m.group(1), DOWN) + ")", value)


def declaration(name, value, square):
    if name in ("font-size", "font"):
        return PX.sub(lambda m: "%gpx" % min(round(float(m.group(1)) * DOWN), MAX_FONT), value)
    if name == "transform":
        return transform(value)
    if square:
        return scale(value, DOWN)
    if name in HORIZONTAL:
        return scale(value, ACROSS)
    if name in VERTICAL:
        return scale(value, DOWN)
    if name in SHORTHAND:
        parts = value.split()
        axes = {1: [DOWN], 2: [DOWN, ACROSS], 3: [DOWN, ACROSS, DOWN], 4: [DOWN, ACROSS, DOWN, ACROSS]}[len(parts)]
        return " ".join(scale(part, factor) for part, factor in zip(parts, axes))
    return scale(value, DOWN)


def declarations(body):
    pairs = [item.split(":", 1) for item in body.split(";")]
    values = {p[0].strip(): p[1].strip() for p in pairs if len(p) == 2}
    square = "width" in values and values.get("width") == values.get("height") and values["width"].endswith("px")
    return ";".join(p[0] + ":" + declaration(p[0].strip(), p[1], square) if len(p) == 2 and "url(" not in p[1] else ":".join(p)
                    for p in pairs)


def stylesheet(css):
    return re.sub(r"\{([^{}]*)\}", lambda m: "{" + declarations(m.group(1)) + "}", css)


def main():
    source = ROOT / "480x800"
    target = ROOT / "800x1280"
    target.mkdir(exist_ok=True)
    page = (source / PAGE).read_text()
    page = re.sub(r"(<style>)(.*?)(</style>)", lambda m: m.group(1) + stylesheet(m.group(2)) + m.group(3), page, flags=re.S)
    page = re.sub(r'style="([^"]*)"', lambda m: 'style="' + declarations(m.group(1)) + '"', page)
    (target / PAGE).write_text(page)
    ini = (source / (PAGE + ".ini")).read_text().replace("480 x 700", "800 x 1120").replace("480x700", "800x1120")
    (target / (PAGE + ".ini")).write_text(ini)


if __name__ == "__main__":
    main()
