#!/usr/bin/env python3
"""Makes assets/rigs/fox_{ske.json,tex.json,tex.png}: the paper fox of examples/paper_stage (#534).

An artist would draw it in DragonBones; this one is drawn here, so that the character has a source in the
repository, and written in the same format. Needs Pillow: python3 scripts/make-fox-rig.py
"""
import json
import math
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter

OUT = Path(__file__).resolve().parent.parent / "assets" / "rigs"
SCALE = 2  # Pixels of the texture per unit of the skeleton
SMOOTH = 4  # Drawn this much bigger, then made smaller
RATE = 30

# Units, y down, the ground at 0, looking right. A picture is drawn where it is in the character at rest.

PALETTES = {
    "default": {
        "fur": (226, 116, 52), "fur2": (188, 84, 40), "light": (250, 232, 206), "dark": (84, 44, 46),
        "coat": (52, 96, 116), "coat2": (36, 70, 92), "scarf": (240, 190, 78), "scarf2": (212, 148, 54),
    },
    "arctic": {
        "fur": (216, 228, 240), "fur2": (168, 188, 214), "light": (255, 255, 255), "dark": (74, 84, 118),
        "coat": (142, 64, 82), "coat2": (106, 44, 66), "scarf": (110, 190, 178), "scarf2": (74, 150, 146),
    },
}


def smooth(points, steps=10):
    """A closed curve through the points (Catmull-Rom). A point given twice is a corner."""
    out = []
    n = len(points)
    for i in range(n):
        a, b, c, d = (points[(i + k) % n] for k in (-1, 0, 1, 2))
        for s in range(steps):
            t = s / steps
            out.append(tuple(
                0.5 * (2 * b[k] + (c[k] - a[k]) * t + (2 * a[k] - 5 * b[k] + 4 * c[k] - d[k]) * t * t
                       + (3 * b[k] - a[k] - 3 * c[k] + d[k]) * t ** 3) for k in (0, 1)))
    return out


def ellipse(x, y, rx, ry, turn=0.0, n=36):
    c, s = math.cos(math.radians(turn)), math.sin(math.radians(turn))
    out = []
    for i in range(n):
        u, v = rx * math.cos(2 * math.pi * i / n), ry * math.sin(2 * math.pi * i / n)
        out.append((x + u * c - v * s, y + u * s + v * c))
    return out


class Picture:
    """A sheet of units [x0, x1] x [y0, y1] on which paper is glued."""

    def __init__(self, x0, y0, x1, y1):
        self.x0, self.y0, self.w, self.h = x0, y0, x1 - x0, y1 - y0
        self.zoom = SCALE * SMOOTH
        self.image = Image.new("RGBA", (int(self.w * self.zoom), int(self.h * self.zoom)))

    def mask(self, points):
        mask = Image.new("L", self.image.size)
        ImageDraw.Draw(mask).polygon([((x - self.x0) * self.zoom, (y - self.y0) * self.zoom) for x, y in points],
                                     fill=255)
        return mask

    def paper(self, points, color, inside=None, edge=0.9):
        """A cut-out: a light rim at the top left and a dark one at the bottom right, as thick paper has."""
        mask = self.mask(points)
        if inside is not None:
            mask = ImageChops.multiply(mask, inside)
        rim = int(edge * self.zoom)
        light = tuple(min(255, int(c + (255 - c) * 0.35)) for c in color)
        dark = tuple(int(c * 0.72) for c in color)
        body = ImageChops.multiply(ImageChops.offset(mask, rim, rim), ImageChops.offset(mask, -rim, -rim))
        for tone, where in ((dark, mask), (light, ImageChops.multiply(mask, ImageChops.offset(mask, -rim, -rim))),
                            (color, ImageChops.multiply(mask, body))):
            self.image.paste(tone + (255,), (0, 0), where)
        return mask

    def done(self):
        small = self.image.resize((int(self.w * SCALE), int(self.h * SCALE)), Image.LANCZOS)
        # Colour also where nothing is seen, so that filtering doesn't bring a dark line to the edges
        solid = small.copy()
        blurred = small
        for _ in range(4):
            blurred = blurred.filter(ImageFilter.BoxBlur(1))
            under = blurred.copy()
            r, g, b, a = under.split()
            under = Image.merge("RGBA", [ImageChops.multiply(c, Image.new("L", c.size, 255)) for c in (r, g, b)]
                                + [a.point(lambda v: 255 if v > 0 else 0)])
            under.paste(solid, (0, 0), solid.split()[3].point(lambda v: 255 if v > 0 else 0))
            solid = under
        solid.putalpha(small.split()[3])
        return solid


# --- What it is made of -----------------------------------------------------------------------------------

TAIL = [(-10, -50), (-26, -46), (-44, -51), (-58, -65), (-64, -84)]
TAIL_WIDTH = [4, 9, 14, 13, 1.5]
SCARF = [(-4, -88), (-18, -86), (-32, -82), (-46, -83)]
SCARF_WIDTH = [4.0, 4.5, 5.0, 5.5]


def along(points, t):
    """The point, the direction and the place among the points at t (0..1) of a line through them"""
    at = t * (len(points) - 1)
    i = min(int(at), len(points) - 2)
    f = at - i
    a, b, c, d = points[max(i - 1, 0)], points[i], points[i + 1], points[min(i + 2, len(points) - 1)]
    p, v = [], []
    for k in (0, 1):
        q = (2 * b[k], c[k] - a[k], 2 * a[k] - 5 * b[k] + 4 * c[k] - d[k], 3 * b[k] - a[k] - 3 * c[k] + d[k])
        p.append(0.5 * (q[0] + q[1] * f + q[2] * f * f + q[3] * f ** 3))
        v.append(0.5 * (q[1] + 2 * q[2] * f + 3 * q[3] * f * f))
    length = math.hypot(*v) or 1.0
    return tuple(p), (v[0] / length, v[1] / length), at


def width_at(widths, at):
    i = min(int(at), len(widths) - 2)
    f = at - i
    f = f * f * (3 - 2 * f)
    return widths[i] * (1 - f) + widths[i + 1] * f


def ribbon(points, widths, extra=0.0, first=0.0, last=1.0, steps=40):
    one, other = [], []
    for i in range(steps + 1):
        t = first + (last - first) * i / steps
        (x, y), (dx, dy), at = along(points, t)
        w = width_at(widths, at) + extra
        one.append((x - dy * w, y + dx * w))
        other.append((x + dy * w, y - dx * w))
    return one + other[::-1]


def draw(c):
    pictures = {}

    p = Picture(-86, -98, 0, -26)
    whole = p.paper(ribbon(TAIL, TAIL_WIDTH), c["fur"])
    zigzag = [(-90, -120), (-30, -120), (-38, -76), (-46, -66), (-49, -76), (-55, -62), (-59, -72), (-67, -58), (-90, -60)]
    p.paper(zigzag, c["light"], whole)
    pictures["tail"] = p

    p = Picture(-60, -98, 4, -70)
    whole = p.paper(ribbon(SCARF, SCARF_WIDTH), c["scarf"])
    for t in (0.55, 0.78):
        p.paper(ribbon(SCARF, SCARF_WIDTH, 2, t, t + 0.09, 6), c["scarf2"], whole, 0.4)
    pictures["scarf"] = p

    p = Picture(-22, -96, 22, -34)
    coat = smooth([(-7, -92), (6, -92), (12, -80), (15, -62), (17, -44), (17, -44), (6, -41), (-5, -42),
                   (-17, -46), (-17, -46), (-14, -64), (-12, -80)])
    whole = p.paper(coat, c["coat"])
    p.paper([(4, -100), (8, -78), (7, -30), (30, -30), (30, -100)], c["coat2"], whole, 0.5)
    p.paper([(-24, -52), (24, -50), (24, -46), (-24, -48)], c["scarf2"], whole, 0.4)
    for y in (-78, -68, -58):
        p.paper(ellipse(4, y, 1.5, 1.5), c["scarf"], None, 0.3)
    pictures["body"] = p

    p = Picture(-14, -98, 18, -80)
    p.paper(smooth([(-10, -92), (0, -95), (12, -93), (14, -87), (4, -83), (-9, -84)]), c["scarf"])
    pictures["collar"] = p

    p = Picture(-30, -166, 54, -84)
    p.paper([(14, -132), (17, -160), (30, -128)], c["fur2"])
    p.paper([(18, -134), (19, -152), (27, -130)], c["dark"], None, 0.4)
    whole = p.paper(smooth([(-16, -120), (-8, -136), (8, -140), (22, -132), (34, -118), (48, -108), (48, -103),
                            (34, -98), (16, -90), (0, -90), (-13, -99), (-20, -108), (-20, -108)]), c["fur"])
    p.paper([(60, -109), (34, -110), (22, -112), (10, -106), (6, -98), (0, -100), (-1, -94), (-8, -96), (-6, -80),
             (60, -80)], c["light"], whole, 0.6)
    p.paper([(-14, -126), (-16, -160), (6, -134)], c["fur"])
    p.paper([(-10, -130), (-12, -150), (1, -134)], c["dark"], None, 0.4)
    p.paper(ellipse(47, -106, 3.4, 2.8), c["dark"], None, 0.5)
    pictures["head"] = p

    p = Picture(8, -128, 26, -108)
    p.paper(ellipse(17, -118, 3.2, 4.4), (46, 30, 40), None, 0.3)
    p.paper(ellipse(18.2, -120, 1.1, 1.3), (255, 255, 255), None, 0.0)
    pictures["eye"] = p
    p = Picture(8, -128, 26, -108)
    p.paper(smooth([(12, -118.5), (17, -116), (22, -118.5), (17, -114)]), c["dark"], None, 0.2)
    pictures["eye_closed"] = p

    p = Picture(-4, -92, 12, -62)
    p.paper(smooth([(-0.5, -86), (4, -90), (8.5, -86), (8, -72), (4, -65), (0.5, -72)]), c["coat"])
    pictures["arm_upper"] = p
    p = Picture(-4, -76, 12, -46)
    p.paper(smooth([(0, -70), (4, -73), (8, -70), (8.5, -56), (8.5, -56), (-0.5, -56), (-0.5, -56)]), c["coat"])
    pictures["arm_lower"] = p
    p = Picture(-6, -60, 14, -36)
    p.paper(smooth([(0, -56), (8, -56), (9.5, -48), (4, -43), (-1.5, -48)]), c["dark"])
    pictures["hand"] = p
    p = Picture(-6, -60, 14, -36)
    p.paper(ellipse(9, -50, 5, 2.2, -50), c["dark"])
    for x, turn in ((-0.5, 12), (3.2, 2), (7, -10)):
        p.paper(ellipse(x, -44, 1.9, 5.2, turn), c["dark"], None, 0.4)
    p.paper(ellipse(4, -51, 5, 5), c["dark"], None, 0.5)
    pictures["hand_open"] = p

    p = Picture(-6, -56, 16, -18)
    p.paper(smooth([(-1, -46), (5, -52), (11, -46), (10, -30), (5, -23), (1, -30)]), c["coat2"])
    pictures["leg_upper"] = p
    p = Picture(-6, -34, 16, 2)
    p.paper(smooth([(1, -27), (5, -30), (9, -27), (8, -10), (5, -3), (2, -10)]), c["dark"])
    pictures["leg_lower"] = p
    p = Picture(-6, -16, 26, 4)
    p.paper(smooth([(0, -11), (8, -11), (12, -6), (20, -4), (21, 0), (21, 0), (-1, 0), (-1, 0)]), c["dark"])
    pictures["foot"] = p
    return pictures


def draw_lantern():
    p = Picture(-14, -4, 14, 36)
    p.paper([(-1, -2), (1, -2), (1, 6), (-1, 6)], (70, 52, 48), None, 0.2)
    p.paper([(-8, 6), (8, 6), (10, 11), (-10, 11)], (92, 66, 54))
    p.paper([(-8, 11), (8, 11), (8, 28), (-8, 28)], (255, 214, 120), None, 0.6)
    p.paper(smooth([(0, 14), (4, 21), (0, 26), (-4, 21)]), (255, 250, 214), None, 0.3)
    for x in (-8, 0, 8):
        p.paper([(x - 0.7, 11), (x + 0.7, 11), (x + 0.7, 28), (x - 0.7, 28)], (92, 66, 54), None, 0.1)
    p.paper([(-10, 28), (10, 28), (8, 32), (-8, 32)], (92, 66, 54))
    return p


# --- The skeleton -----------------------------------------------------------------------------------------

def rad(a):
    return a * math.pi / 180


class Matrix:
    def __init__(self, x=0.0, y=0.0, angle=0.0):
        self.x, self.y, self.angle = x, y, angle

    def to_local(self, x, y):
        c, s = math.cos(rad(self.angle)), math.sin(rad(self.angle))
        dx, dy = x - self.x, y - self.y
        return dx * c + dy * s, -dx * s + dy * c

    def list(self):
        c, s = math.cos(rad(self.angle)), math.sin(rad(self.angle))
        return [r(c, 6), r(s, 6), r(-s, 6), r(c, 6), r(self.x), r(self.y)]


def r(v, digits=3):
    v = round(v, digits)
    return int(v) if v == int(v) else v


BONES = {}  # name → (index, parent, Matrix, length)


def bone(name, parent, start, end):
    dx, dy = end[0] - start[0], end[1] - start[1]
    BONES[name] = (len(BONES), parent, Matrix(*start, math.degrees(math.atan2(dy, dx))), math.hypot(dx, dy))


def skeleton():
    bone("root", None, (0, 0), (1, 0))
    bone("hip", "root", (0, -48), (1, -48))
    bone("body", "hip", (0, -48), (2, -90))
    bone("head", "body", (2, -90), (12, -126))
    bone("scarf1", "body", SCARF[0], SCARF[1])
    bone("scarf2", "scarf1", SCARF[1], SCARF[2])
    bone("scarf3", "scarf2", SCARF[2], SCARF[3])
    for i in range(4):
        bone(f"tail{i + 1}", f"tail{i}" if i else "hip", TAIL[i], TAIL[i + 1])
    for side, x in (("f", 0), ("b", 4)):
        bone(f"arm_{side}1", "body", (x + 4, -86), (x + 4, -69))
        bone(f"arm_{side}2", f"arm_{side}1", (x + 4, -69), (x + 4, -52))
    bone("lantern", "arm_b2", (8, -48), (8, -20))
    for side, x in (("f", 0), ("b", -8)):
        bone(f"leg_{side}1", "hip", (x + 5, -46), (x + 6, -26))
        bone(f"leg_{side}2", f"leg_{side}1", (x + 6, -26), (x + 5, -6))
        bone(f"foot_{side}", "root", (x + 5, -6), (x + 6, -6))


def bone_json():
    out = []
    for name, (_, parent, m, length) in BONES.items():
        entry = {"name": name, "length": r(length)}
        if parent:
            pm = BONES[parent][2]
            x, y = pm.to_local(m.x, m.y)
            angle = r(math.remainder(m.angle - pm.angle, 360))
            entry["parent"] = parent
            entry["transform"] = {"x": r(x), "y": r(y), "skX": angle, "skY": angle}
        out.append(entry)
    return out


def image_display(name, path, bone_name, picture, dx=0.0, dy=0.0):
    m = BONES[bone_name][2]
    x, y = m.to_local(picture.x0 + picture.w / 2 + dx, picture.y0 + picture.h / 2 + dy)
    return {"name": name, "path": path, "transform": {"x": r(x), "y": r(y), "skX": r(-m.angle), "skY": r(-m.angle)}}


def strip_display(name, path, picture, line, widths, bones, steps):
    """A mesh along a line, bending with the bones that follow it"""
    vertices, uvs, weights, triangles = [], [], [], []
    for i in range(steps + 1):
        t = i / steps
        (x, y), (dx, dy), at = along(line, t)
        w = width_at(widths, at) + 2.5
        out = 2.5 if i == steps else (-2.5 if i == 0 else 0)
        for side in (1, -1):
            vx, vy = x - dy * w * side + dx * out, y + dx * w * side + dy * out
            vx, vy = max(vx, picture.x0), max(vy, picture.y0)
            vertices += [r(vx), r(vy)]
            uvs += [r((vx - picture.x0) / picture.w, 5), r((vy - picture.y0) / picture.h, 5)]
            # Half of each bone at the joints, all of one in the middle
            place = at - 0.5
            first = max(min(int(math.floor(place)), len(bones) - 1), 0)
            f = max(min(place - first, 1.0), 0.0) if first + 1 < len(bones) else 0.0
            pairs = [(bones[first], 1 - f)] + ([(bones[first + 1], f)] if f > 0.001 else [])
            weights.append(len(pairs))
            for which, weight in pairs:
                weights += [BONES[which][0], r(weight, 5)]
        if i:
            a = 2 * i - 2
            triangles += [a, a + 1, a + 3, a, a + 3, a + 2]
    poses = []
    for which in bones:
        poses += [BONES[which][0]] + BONES[which][2].list()
    return {"type": "mesh", "name": name, "path": path, "width": r(picture.w), "height": r(picture.h),
            "vertices": vertices, "uvs": uvs, "triangles": triangles, "weights": weights,
            "slotPose": [1, 0, 0, 1, 0, 0], "bonePose": poses}


BODY_GRID = (4, 5)


def body_display(name, path, picture):
    """A mesh on one bone, whose shape breathes"""
    m = BONES["body"][2]
    nx, ny = BODY_GRID
    vertices, uvs, triangles = [], [], []
    for j in range(ny):
        for i in range(nx):
            u, v = i / (nx - 1), j / (ny - 1)
            x, y = m.to_local(picture.x0 + u * picture.w, picture.y0 + v * picture.h)
            vertices += [r(x), r(y)]
            uvs += [r(u, 5), r(v, 5)]
            if i and j:
                a = (j - 1) * nx + i - 1
                triangles += [a, a + 1, a + nx + 1, a, a + nx + 1, a + nx]
    return {"type": "mesh", "name": name, "path": path, "width": r(picture.w), "height": r(picture.h),
            "vertices": vertices, "uvs": uvs, "triangles": triangles}


SLOTS = [  # Back to front
    ("arm_b1", "arm_b1"), ("lantern", "lantern"), ("arm_b2", "arm_b2"), ("hand_b", "arm_b2"),
    ("leg_b1", "leg_b1"), ("leg_b2", "leg_b2"), ("foot_b", "foot_b"), ("tail", "tail1"),
    ("leg_f1", "leg_f1"), ("leg_f2", "leg_f2"), ("foot_f", "foot_f"), ("body", "body"), ("scarf", "scarf1"),
    ("head", "head"), ("eye", "head"), ("collar", "body"), ("arm_f1", "arm_f1"), ("arm_f2", "arm_f2"),
    ("hand_f", "arm_f2"),
]


def slot_json():
    out = []
    for name, parent in SLOTS:
        entry = {"name": name, "parent": parent}
        if "_b" in name:  # The far side is in the shade
            entry["color"] = {"rM": 68, "gM": 66, "bM": 76}
        out.append(entry)
    return out


def skin_json(skin, pictures, lantern):
    prefix = "" if skin == "default" else skin + "/"

    def image(name, bone_name, dx=0.0, dy=0.0, base=None):
        return image_display(name, prefix + (base or name), bone_name, pictures[base or name], dx, dy)

    displays = {
        "tail": [strip_display("tail", prefix + "tail", pictures["tail"], TAIL, TAIL_WIDTH,
                               ["tail1", "tail2", "tail3", "tail4"], 12)],
        "scarf": [strip_display("scarf", prefix + "scarf", pictures["scarf"], SCARF, SCARF_WIDTH,
                                ["scarf1", "scarf2", "scarf3"], 9)],
        "body": [body_display("body", prefix + "body", pictures["body"])],
        "head": [image("head", "head")],
        "eye": [image("eye", "head"), image("eye_closed", "head")],
        "collar": [image("collar", "body")],
    }
    for side, x in (("f", 0), ("b", 4)):
        displays[f"arm_{side}1"] = [image("arm_upper", f"arm_{side}1", x)]
        displays[f"arm_{side}2"] = [image("arm_lower", f"arm_{side}2", x)]
        displays[f"hand_{side}"] = [image("hand", f"arm_{side}2", x), image("hand_open", f"arm_{side}2", x)]
    for side, x in (("f", 0), ("b", -8)):
        displays[f"leg_{side}1"] = [image("leg_upper", f"leg_{side}1", x)]
        displays[f"leg_{side}2"] = [image("leg_lower", f"leg_{side}2", x)]
        displays[f"foot_{side}"] = [image("foot", f"foot_{side}", x)]
    if skin == "default":
        displays["lantern"] = [image_display("lantern", "lantern", "lantern", lantern, 8, -48)]
    return {"name": skin, "slot": [{"name": name, "display": d} for name, d in displays.items()]}


# --- Movement ---------------------------------------------------------------------------------------------

SOFT = [0.4, 0, 0.6, 1]  # A curve that starts and ends slowly


def keys(values, field, curve=SOFT, more=None):
    """[(frame, value or (x, y)), …] → a list of frames of DragonBones"""
    out = []
    for i, (at, value) in enumerate(values):
        entry = {"duration": values[i + 1][0] - at if i + 1 < len(values) else 0}
        if field == "rotate":
            entry["rotate"] = r(value)
        else:
            entry["x"], entry["y"] = r(value[0]), r(value[1])
        if curve == "line":
            entry["tweenEasing"] = 0
        elif curve:
            entry["curve"] = curve
        out.append(entry)
    return out


def wave_keys(length, amount, middle=0.0, phase=0.0, count=8, turns=1):
    """A swing that ends as it began"""
    return [(length * i // count, middle + amount * math.sin(2 * math.pi * (turns * i / count - phase)))
            for i in range(count + 1)]


def turn(name, values, curve=SOFT):
    return {"name": name, "rotateFrame": keys(values, "rotate", curve)}


def breathe(length, amount):
    nx, ny = BODY_GRID
    offsets = []
    for j in range(ny):
        for i in range(nx):
            v = j / (ny - 1)
            # Across the body (its bone points up: y is across), most at the chest
            offsets += [r(amount * 0.4 * (1 - v)), r((i / (nx - 1) - 0.5) * 2 * amount * math.sin(math.pi * min(v * 1.2, 1)))]
    return [{"duration": length // 2, "tweenEasing": 2}, {"duration": length // 2, "tweenEasing": 2, "vertices": offsets},
            {"duration": 0}]


def idle():
    n = 90
    bones = [
        {"name": "hip", "translateFrame": keys([(0, (0, 0)), (n // 2, (0, 1.6)), (n, (0, 0))], "move")},
        turn("body", [(0, 0), (n // 2, 1.5), (n, 0)]),
        turn("head", [(0, 0), (n // 2 + 6, -3), (n, 0)]),
        turn("arm_f1", [(0, 6), (n // 2, 9), (n, 6)]), turn("arm_f2", [(0, -14), (n // 2, -18), (n, -14)]),
        turn("arm_b1", [(0, -44), (n // 2, -41), (n, -44)]), turn("arm_b2", [(0, -38), (n // 2, -42), (n, -38)]),
        turn("lantern", [(at, 82 + 4 * math.sin(2 * math.pi * at / 45)) for at in range(0, n + 1, 9)], "line"),
    ]
    bones += [turn(f"tail{i + 1}", wave_keys(n, 6 + 2 * i, 0, 0.12 * i), "line") for i in range(4)]
    bones += [turn(f"scarf{i + 1}", wave_keys(n, 4 + 3 * i, -8 if i == 0 else 0, 0.15 * i, 12, 2), "line")
              for i in range(3)]
    return {"name": "idle", "duration": n, "playTimes": 0, "fadeInTime": 0.25, "bone": bones,
            "slot": [{"name": "eye", "displayFrame": [{"duration": 60}, {"duration": 4, "value": 1}, {"duration": 26}]}],
            "ffd": [{"skin": s, "slot": "body", "name": "body", "frame": breathe(n, 0.9)} for s in PALETTES]}


def run():
    n = 18

    def foot(phase, x0):
        """On the ground it goes back in a line, then comes forward in the air"""
        moves, turns = [], []
        for i in range(n // 2 + 1):
            t = (i * 2 / n + phase) % 1.0
            if t < 0.45:
                x, y, a = 26 - 54 * t / 0.45, 0, 0
            else:
                u = (t - 0.45) / 0.55
                x, y = -28 + 54 * (3 * u * u - 2 * u ** 3), -24 * math.sin(math.pi * u) ** 0.8
                a = 62 * math.sin(math.pi * min(u * 1.35, 1)) - 14 * math.sin(math.pi * u) * u
            moves.append((i * 2, (x - x0, y)))
            turns.append((i * 2, a))
        return keys(moves, "move", "line"), keys(turns, "rotate", "line")

    bones = [
        {"name": "hip", "translateFrame": keys([(at, (3, 3 - 4.5 * math.sin(2 * math.pi * (at / 9 - 0.12))))
                                                for at in range(0, n + 1)], "move", "line")},
        turn("body", wave_keys(n, 2, 14, 0.1, 6, 2), "line"), turn("head", wave_keys(n, 2, -9, 0.3, 6, 2), "line"),
        turn("arm_f1", wave_keys(n, 48, 4, 0.02, 9), "line"), turn("arm_f2", wave_keys(n, 16, -72, 0.05, 9), "line"),
        turn("arm_b1", wave_keys(n, 8, -58, 0.5, 9), "line"), turn("arm_b2", wave_keys(n, 6, -34, 0.6, 9), "line"),
        turn("lantern", wave_keys(n, 10, 84, 0.3, 9, 2), "line"),
        turn("tail1", wave_keys(n, 7, 14, 0.0, 9, 2), "line"), turn("tail2", wave_keys(n, 9, 10, 0.15, 9, 2), "line"),
        turn("tail3", wave_keys(n, 11, -12, 0.3, 9, 2), "line"), turn("tail4", wave_keys(n, 13, -22, 0.45, 9, 2), "line"),
        turn("scarf1", wave_keys(n, 7, 4, 0.0, 9, 2), "line"), turn("scarf2", wave_keys(n, 12, 0, 0.2, 9, 2), "line"),
        turn("scarf3", wave_keys(n, 16, 0, 0.4, 9, 2), "line"),
    ]
    for side, phase, x0 in (("f", 0.0, 5), ("b", 0.5, -3)):
        moves, turns = foot(phase, x0 - 3)
        bones.append({"name": f"foot_{side}", "translateFrame": moves, "rotateFrame": turns})
    return {"name": "run", "duration": n, "playTimes": 0, "fadeInTime": 0.12, "bone": bones,
            "frame": [{"duration": n // 2, "events": [{"name": "step"}]}, {"duration": n // 2, "events": [{"name": "step"}]}]}


def pose(name, n, turns, moves, fade):
    """Goes to a pose and stays in it, not quite still"""
    bones = {}
    for which, angle in turns.items():
        bones.setdefault(which, {"name": which})["rotateFrame"] = keys([(0, angle * 0.6), (n, angle)], "rotate", [0, 0.6, 0.4, 1])
    for which, place in moves.items():
        bones.setdefault(which, {"name": which})["translateFrame"] = keys(
            [(0, (place[0] * 0.6, place[1] * 0.6)), (n, place)], "move", [0, 0.6, 0.4, 1])
    return {"name": name, "duration": n, "playTimes": 1, "fadeInTime": fade, "bone": list(bones.values())}


def jump():
    return pose("jump", 12, {"body": 8, "head": -14, "arm_f1": -70, "arm_f2": -40, "arm_b1": -80, "arm_b2": -30,
                             "lantern": 104, "foot_f": 24, "foot_b": 48, "tail1": -22, "tail2": -20, "tail3": -14,
                             "tail4": -10, "scarf1": -34, "scarf2": -14, "scarf3": -10},
                {"foot_f": (12, -20), "foot_b": (-14, -10), "hip": (0, -2)}, 0.08)


def fall():
    return pose("fall", 14, {"body": -4, "head": 8, "arm_f1": -128, "arm_f2": -26, "arm_b1": -104, "arm_b2": -14,
                             "lantern": 122, "foot_f": -12, "foot_b": 14, "tail1": 30, "tail2": 24, "tail3": 14,
                             "tail4": 10, "scarf1": 46, "scarf2": 14, "scarf3": 10},
                {"foot_f": (8, -7), "foot_b": (-6, -2)}, 0.18)


def wave():
    """Only the near arm, to play over anything else"""
    n = 48
    arm = {"name": "arm_f1", "rotateFrame": keys([(0, 0), (9, -48), (39, -48), (n, 0)], "rotate")}
    hand = {"name": "arm_f2", "rotateFrame": keys(
        [(0, 0), (9, -112), (15, -62), (21, -114), (27, -62), (33, -114), (39, -84), (n, 0)], "rotate")}
    return {"name": "wave", "duration": n, "playTimes": 1, "fadeInTime": 0.12, "bone": [arm, hand],
            "slot": [{"name": "hand_f", "displayFrame": [{"duration": 6}, {"duration": 36, "value": 1}, {"duration": 6}]},
                     {"name": "eye", "displayFrame": [{"duration": 10}, {"duration": 22, "value": 1}, {"duration": 16}]}],
            "frame": [{"duration": 9}, {"duration": 39, "events": [{"name": "hello"}]}]}


# --- The files --------------------------------------------------------------------------------------------

def pack(named):
    """Rows of pictures, tallest first. Tall ones lie down, and empty borders are cut off"""
    items = []
    for name, (picture, mesh) in named.items():
        image = picture.done()
        entry = {"name": name}
        if not mesh:
            box = image.getchannel("A").getbbox()
            box = (max(box[0] - 1, 0), max(box[1] - 1, 0), min(box[2] + 1, image.width), min(box[3] + 1, image.height))
            entry.update(frameX=-box[0], frameY=-box[1], frameWidth=image.width, frameHeight=image.height)
            image = image.crop(box)
        if image.height > image.width * 1.3:
            image = image.transpose(Image.ROTATE_270)  # Clockwise, as DragonBones does
            entry["rotated"] = "true"
        entry.update(width=image.width, height=image.height)
        items.append((entry, image))
    items.sort(key=lambda item: (-item[1].height, item[0]["name"]))
    size, gap = 512, 3
    x = y = gap
    row = 0
    places = []
    for entry, image in items:
        if x + image.width + gap > size:
            x, y, row = gap, y + row + gap, 0
        entry.update(x=x, y=y)
        places.append((entry, image))
        x += image.width + gap
        row = max(row, image.height)
    height = 1 << math.ceil(math.log2(y + row + gap))
    sheet = Image.new("RGBA", (size, height))
    for entry, image in places:
        sheet.paste(image, (entry["x"], entry["y"]))
    for entry, _ in places:
        entry["rotated"] = entry.get("rotated") == "true"
        if not entry["rotated"]:
            del entry["rotated"]
    return sheet, [entry for entry, _ in places]


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    skeleton()
    lantern = draw_lantern()
    named = {"lantern": (lantern, False)}
    skins = []
    for skin, palette in PALETTES.items():
        pictures = draw(palette)
        prefix = "" if skin == "default" else skin + "/"
        named.update({prefix + name: (picture, name in ("tail", "scarf", "body")) for name, picture in pictures.items()})
        skins.append(skin_json(skin, pictures, lantern))
    sheet, places = pack(named)
    sheet.save(OUT / "fox_tex.png")
    atlas = {"name": "fox", "imagePath": "fox_tex.png", "width": sheet.width, "height": sheet.height, "scale": SCALE,
             "SubTexture": places}
    legs = [{"name": f"leg_{s}", "bone": f"leg_{s}2", "target": f"foot_{s}", "chain": 1, "bendPositive": True}
            for s in ("f", "b")]
    armature = {"type": "Armature", "name": "fox", "frameRate": RATE, "bone": bone_json(), "ik": legs,
                "slot": slot_json(), "skin": skins, "animation": [idle(), run(), jump(), fall(), wave()],
                "defaultActions": [{"gotoAndPlay": "idle"}]}
    file = {"name": "fox", "version": "5.5", "compatibleVersion": "5.5", "frameRate": RATE, "armature": [armature]}
    for name, data in (("fox_ske.json", file), ("fox_tex.json", atlas)):
        (OUT / name).write_text(json.dumps(data, separators=(",", ":")) + "\n")


if __name__ == "__main__":
    main()
