#!/usr/bin/env python3
"""Shrinks SVG icons: drops editor leftovers and rounds coordinates.

Comments, titles, metadata, unused ids and clip paths that do not cut the
picture go away. Numbers are rounded so a thumbnail (a few hundred pixels)
still lands on the same pixel. What is already smaller is left as it is.

usage: scripts/shrink-svgs.py [file.svg ...]
       with no files, every SVG in data/services/
"""
import math
import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

SVG = "http://www.w3.org/2000/svg"
# A thumbnail is drawn around this size. Rounding stays inside a fraction of a pixel there.
RENDER_PX = 256
MAX_PX_ERROR = 0.08
# Half a pixel of slack when deciding a clip covers the whole picture.
CLIP_SLOP_PX = 0.5
# How far a number may be shortened.
MAX_DECIMALS = 6

NUMBER = re.compile(r"[-+]?(?:\d*\.\d+|\d+)(?:[eE][-+]?\d+)?")
CLASS_RULE = re.compile(r"\.([A-Za-z0-9_-]+)\s*\{([^}]*)\}")
URL_ID = re.compile(r"url\(\s*#([^)]+?)\s*\)")
HASH_ID = re.compile(r"^#(.+)$")

# Kept when they change the picture. Everything else on an element is leftover.
KEEP = {
    "id", "viewBox", "fill", "fill-rule", "fill-opacity", "stroke", "stroke-width",
    "stroke-linecap", "stroke-linejoin", "stroke-miterlimit", "opacity",
    "clip-path", "mask", "transform", "cx", "cy", "r", "rx", "ry", "x", "y",
    "x1", "y1", "x2", "y2", "width", "height", "d", "points", "offset",
    "stop-color", "stop-opacity",
}
# From a style="" attribute. The rest (flex, line-height, a class's width) is for a page.
PRESENTATION = {
    "fill", "fill-rule", "fill-opacity", "stroke", "stroke-width", "stroke-linecap",
    "stroke-linejoin", "stroke-miterlimit", "opacity", "clip-path", "mask",
    "clip-rule",
}
BLACK = {"#000", "#000000", "black"}
DROP_TAGS = {"title", "desc", "metadata", "style"}


def local(tag):
    return tag.split("}", 1)[-1] if "}" in tag else tag


def decimals_for(span):
    if span <= 0:
        return 2
    room = MAX_PX_ERROR * span / (0.5 * RENDER_PX)
    if room >= 1:
        return 0
    return min(MAX_DECIMALS, math.ceil(-math.log10(room)))


def format_num(value, decimals):
    if decimals <= 0:
        text = str(int(round(value)))
    else:
        text = f"{value:.{decimals}f}".rstrip("0").rstrip(".")
    if text.startswith("0."):
        text = text[1:]
    elif text.startswith("-0."):
        text = "-" + text[2:]
    if text in ("", "-", "-0"):
        return "0"
    return text


def shrink_numbers(text, decimals):
    return NUMBER.sub(lambda match: format_num(float(match.group(0)), decimals), text)


# Arguments a command takes. An arc's 4th and 5th are flags, one character each, not numbers.
ARITY = {"M": 2, "L": 2, "H": 1, "V": 1, "C": 6, "S": 4, "Q": 4, "T": 2, "A": 7, "Z": 0}
IMPLICIT = {"M": "L", "m": "l"}


def read_number(path, index):
    start = index
    if index < len(path) and path[index] in "+-":
        index += 1
    saw_digit = False
    while index < len(path) and path[index].isdigit():
        saw_digit = True
        index += 1
    if index < len(path) and path[index] == ".":
        index += 1
        while index < len(path) and path[index].isdigit():
            saw_digit = True
            index += 1
    if index < len(path) and path[index] in "eE":
        exponent = index + 1
        if exponent < len(path) and path[exponent] in "+-":
            exponent += 1
        if exponent < len(path) and path[exponent].isdigit():
            index = exponent
            while index < len(path) and path[index].isdigit():
                index += 1
    if not saw_digit:
        raise ValueError(path[start:start + 12])
    return float(path[start:index]), index


def compact_path(path, decimals):
    commands = []
    index = 0
    command = ""
    while index < len(path):
        while index < len(path) and path[index] in " \t\r\n,":
            index += 1
        if index >= len(path):
            break
        if path[index].isalpha():
            command = path[index]
            index += 1
            if command.upper() not in ARITY:
                raise ValueError(command)
        if not command or ARITY[command.upper()] == 0:
            commands.append((command, []))
            command = ""
            continue
        count = ARITY[command.upper()]
        args = []
        for slot in range(count):
            while index < len(path) and path[index] in " \t\r\n,":
                index += 1
            flag = command in "Aa" and slot in (3, 4)
            if flag:
                if index >= len(path) or path[index] not in "01":
                    raise ValueError(path[max(0, index - 4):index + 8])
                args.append(int(path[index]))
                index += 1
            else:
                value, index = read_number(path, index)
                args.append(value)
        commands.append((command, args))
        command = IMPLICIT.get(command, command)

    parts = []
    previous = ""
    for command, args in commands:
        omitted = previous == command or (previous in IMPLICIT and IMPLICIT[previous] == command)
        if not omitted:
            parts.append(("cmd", command))
        for slot, value in enumerate(args):
            if command in "Aa" and slot in (3, 4):
                parts.append(("num", "0" if value < 0.5 else "1"))
            else:
                parts.append(("num", format_num(value, decimals)))
        previous = command

    out = []
    previous_number = None
    for kind, text in parts:
        if kind == "cmd":
            out.append(text)
            previous_number = None
            continue
        if previous_number is not None and not (
            text[0] == "-" or (text[0] == "." and "." in previous_number)
        ):
            out.append(" ")
        out.append(text)
        previous_number = text
    return "".join(out)


def parse_style(style):
    found = {}
    for part in style.split(";"):
        if ":" not in part:
            continue
        key, value = part.split(":", 1)
        key = key.strip()
        value = value.strip()
        if key in PRESENTATION and value:
            found[key] = value
    return found


def class_rules(text):
    rules = {}
    for name, body in CLASS_RULE.findall(text):
        rules.setdefault(name, {}).update(parse_style(body))
    return rules


def normalize_color(value):
    text = value.strip().lower()
    if text in BLACK:
        return "#000"
    if text in ("#fff", "#ffffff", "white"):
        return "#fff"
    if re.fullmatch(r"#[0-9a-f]{6}", text) and text[1] == text[2] and text[3] == text[4] and text[5] == text[6]:
        return "#" + text[1] + text[3] + text[5]
    return value.strip()


def view_box(root):
    raw = root.attrib.get("viewBox")
    if not raw:
        return None
    nums = [float(item) for item in NUMBER.findall(raw)]
    if len(nums) != 4:
        return None
    return nums


def ensure_view_box(root):
    if view_box(root) is not None:
        return
    width = root.attrib.get("width", "")
    height = root.attrib.get("height", "")
    nums_w = NUMBER.findall(width)
    nums_h = NUMBER.findall(height)
    width_unit = width.strip()[len(nums_w[0]):].strip() if len(nums_w) == 1 and width.strip().startswith(nums_w[0]) else None
    height_unit = height.strip()[len(nums_h[0]):].strip() if len(nums_h) == 1 and height.strip().startswith(nums_h[0]) else None
    if width_unit in ("", "px") and height_unit in ("", "px"):
        root.attrib["viewBox"] = f"0 0 {nums_w[0]} {nums_h[0]}"


def referenced_ids(root):
    found = set()
    for element in root.iter():
        for value in element.attrib.values():
            found.update(URL_ID.findall(value))
            matched = HASH_ID.match(value.strip())
            if matched:
                found.add(matched.group(1))
    return found


def rect_of(element):
    if local(element.tag) != "rect":
        return None
    try:
        return (
            float(element.attrib.get("x", "0")),
            float(element.attrib.get("y", "0")),
            float(element.attrib["width"]),
            float(element.attrib["height"]),
        )
    except (KeyError, ValueError):
        return None


def covers(rect, box, slop):
    x, y, w, h = rect
    vx, vy, vw, vh = box
    return x <= vx + slop and y <= vy + slop and x + w >= vx + vw - slop and y + h >= vy + vh - slop


def drop_useless_clips(root, box):
    if box is None:
        return
    span = max(abs(box[2]), abs(box[3]), 1.0)
    slop = span / RENDER_PX * CLIP_SLOP_PX
    covering = set()
    for element in root.iter():
        if local(element.tag) != "clipPath":
            continue
        children = [child for child in element if local(child.tag) != "title"]
        if len(children) == 1:
            rect = rect_of(children[0])
            if rect is not None and covers(rect, box, slop):
                name = element.attrib.get("id")
                if name:
                    covering.add(name)
    if not covering:
        return
    for element in root.iter():
        clip = element.attrib.get("clip-path", "")
        matched = URL_ID.search(clip)
        if matched and matched.group(1) in covering:
            del element.attrib["clip-path"]


def inline_classes(root):
    rules = {}
    for element in list(root.iter()):
        if local(element.tag) == "style" and element.text:
            rules.update(class_rules(element.text))
    for element in root.iter():
        classes = element.attrib.get("class", "").split()
        for name in classes:
            for key, value in rules.get(name, {}).items():
                element.attrib.setdefault(key, value)
        style = element.attrib.get("style")
        if style:
            declared = parse_style(style)
            if element is root:
                for key in ("width", "height"):
                    raw = ""
                    for part in style.split(";"):
                        if ":" in part and part.split(":", 1)[0].strip() == key:
                            raw = part.split(":", 1)[1].strip()
                    if raw:
                        element.attrib.setdefault(key, raw)
            for key, value in declared.items():
                element.attrib.setdefault(key, value)
            del element.attrib["style"]
        if "class" in element.attrib:
            del element.attrib["class"]


def drop_noise(element):
    if local(element.tag) in DROP_TAGS or not local(element.tag) or element.tag.startswith("{") and not element.tag.startswith("{" + SVG + "}"):
        return None
    kept = []
    for child in list(element):
        cleaned = drop_noise(child)
        if cleaned is not None:
            kept.append(cleaned)
    element[:] = kept
    return element


def drop_unreferenced(root):
    used = referenced_ids(root)
    for element in root.iter():
        name = element.attrib.get("id")
        if name and name not in used:
            del element.attrib["id"]
    def prune(element):
        children = []
        for child in list(element):
            if local(child.tag) == "clipPath" and child.attrib.get("id") not in used:
                continue
            if local(child.tag) in ("defs", "g") and len(child) == 0 and not child.attrib:
                continue
            prune(child)
            if local(child.tag) == "defs" and len(child) == 0:
                continue
            children.append(child)
        element[:] = children
    prune(root)


def unwrap_groups(element):
    children = []
    for child in list(element):
        unwrap_groups(child)
        if local(child.tag) == "g" and not child.attrib:
            children.extend(list(child))
        else:
            children.append(child)
    element[:] = children


def shorten_colors(element, inherited):
    fill = element.attrib.get("fill")
    if fill is not None:
        fill = normalize_color(fill)
        if fill == inherited or (inherited in BLACK and fill == "#000"):
            del element.attrib["fill"]
            fill = inherited
        else:
            element.attrib["fill"] = fill
    else:
        fill = inherited
    for key in ("fill-opacity", "opacity", "stroke-opacity"):
        if element.attrib.get(key) in ("1", "1.0"):
            del element.attrib[key]
    if element.attrib.get("fill-rule") == "nonzero":
        del element.attrib["fill-rule"]
    if element.attrib.get("stroke") in ("none",) and "stroke-width" not in element.attrib:
        del element.attrib["stroke"]
    for child in element:
        shorten_colors(child, fill)


def round_geometry(element, decimals):
    for key, value in list(element.attrib.items()):
        if key == "d":
            element.attrib[key] = compact_path(value, decimals)
        elif key == "viewBox":
            continue
        elif key in ("points", "transform") or NUMBER.fullmatch(value.strip()):
            element.attrib[key] = shrink_numbers(value, decimals)
    for child in element:
        round_geometry(child, decimals)


def trim_root(root):
    for key in ("x", "y"):
        if root.attrib.get(key) in ("0", "0px"):
            del root.attrib[key]
    box = view_box(root)
    span = max(abs(box[2]), abs(box[3]), 1.0) if box is not None else 1.0
    return decimals_for(span)


def serialize(element):
    name = local(element.tag)
    attrs = []
    keys = list(element.attrib)
    if name == "svg":
        keys = [key for key in keys if key != "xmlns"]
    for key in keys:
        if name != "svg" and key not in KEEP:
            continue
        if name == "svg" and key not in KEEP and not key.startswith("xmlns"):
            continue
        value = element.attrib[key].replace("&", "&amp;").replace('"', "&quot;").replace("<", "&lt;")
        attrs.append(f'{key}="{value}"')
    if name == "svg":
        attrs.insert(0, 'xmlns="http://www.w3.org/2000/svg"')
    body = "".join(serialize(child) for child in element)
    if body:
        return f"<{name}{(' ' + ' '.join(attrs)) if attrs else ''}>{body}</{name}>"
    return f"<{name}{(' ' + ' '.join(attrs)) if attrs else ''}/>"


def shrink(text):
    stripped = re.sub(r"<\?xml[^>]*\?>", "", text)
    stripped = re.sub(r"<!DOCTYPE[^>]*>", "", stripped, flags=re.IGNORECASE)
    root = ET.fromstring(stripped)
    if local(root.tag) != "svg":
        raise ValueError("not an svg")
    inline_classes(root)
    ensure_view_box(root)
    drop_useless_clips(root, view_box(root))
    cleaned = drop_noise(root)
    drop_unreferenced(cleaned)
    unwrap_groups(cleaned)
    shorten_colors(cleaned, "#000")
    decimals = trim_root(cleaned)
    round_geometry(cleaned, decimals)
    return serialize(cleaned) + "\n"


def main(argv):
    if argv:
        paths = [Path(item) for item in argv]
    else:
        paths = sorted((Path(__file__).resolve().parents[1] / "data" / "services").glob("*.svg"))
    if not paths:
        print("no svg files", file=sys.stderr)
        return 1
    for path in paths:
        original = path.read_text()
        try:
            reduced = shrink(original)
        except (ET.ParseError, ValueError) as error:
            print(f"{path}: kept ({error})")
            continue
        if len(reduced.encode()) < len(original.encode()):
            path.write_text(reduced)
            print(f"{path}: {len(original.encode())} -> {len(reduced.encode())}")
        else:
            print(f"{path}: {len(original.encode())} unchanged")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
