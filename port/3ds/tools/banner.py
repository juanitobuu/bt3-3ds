#!/usr/bin/env python3
"""Makes the animated 3D banner of the HOME menu, art/banner.cgfx, and the icon, art/icon.png. Needs numpy.

    python port/3ds/tools/banner.py port/build/3ds/flat.bnr port/3ds/art/banner.cgfx port/3ds/art/icon.png

Letters on a six-sided stand, with crystals going round: all of it is made here, from numbers.
The first file is a flat banner (left there by cia.py): its material, texture entry and model entry are the template,
and what is new is appended. The HOME menu of a console may freeze on a file that emulators accept, so the scene keeps to
little: a model and an animation called COMMON, whole parts with one bone each, one-byte indices, linear keys, less than
512 KiB. The menu turns the banner all the way round, so every part is closed."""
import math
import struct
import sys
import zlib

import numpy as np

SIZE, WIDE = 16, 64                 # Height and width of the texture: a color in every 8 pixels across, from dark to light upwards
LIMIT = 0x80000                     # The largest CGFX the HOME menu takes
FRAMES, KEY = 240, 6                # The loop, in sixtieths of a second, and the distance of its keys
MIDDLE = -1.0                       # The height of the scene's middle; a flat banner is 26 x 13 around (0, -1)

# Places in the template (bannertool 1.2)
DATA_SIZE, FILE_SIZE, ANIMATIONS = 0x18, 0x0C, 0x64
MODEL, GROUPS, MESHES, SHAPES, SKELETON = 0xEC, 0x114, 0x1A0, 0x1B0, 0xED4
MATERIAL_GROUP, MATERIAL, TEXTURE, IMAGE, IMAG = 0x394, 0x8B8, 0x100C, 0x1048, 0x14F8


# ---------------------------------------------------------------------------------------------------------- Scene

class Part:
    """What moves as one. Triangles are seen counter-clockwise."""

    def __init__(self, name, parent=None, at=(0, 0, 0), rotation=(0, 0, 0)):
        self.name, self.parent, self.at, self.rotation = name, parent, at, rotation
        self.vertices, self.triangles, self.motion = [], [], {}

    def add(self, points, uv, triangles):
        first = len(self.vertices)
        self.vertices += [(*map(float, p), *map(float, t)) for p, t in zip(points, uv)]
        self.triangles += [tuple(first + int(i) for i in t) for t in triangles]

    def pieces(self):
        """Its triangles in groups of at most 256 vertices, for one-byte indices. Each group grows from neighbor to
        neighbor, so few vertices are needed twice."""
        around = {}
        for k, t in enumerate(self.triangles):
            for i in t:
                around.setdefault(i, []).append(k)
        left, out = dict.fromkeys(range(len(self.triangles))), []
        while left:
            known, indices, edge = {}, [], {next(iter(left)): 3}
            while edge:
                k = min(edge, key=lambda k: (edge[k], k))
                t = self.triangles[k]
                if len(known) + sum(i not in known for i in t) > 256:
                    break
                del edge[k], left[k]
                for i in t:
                    known.setdefault(i, len(known))
                    indices.append(known[i])
                for i in t:
                    for q in around[i]:
                        if q in left:
                            edge[q] = sum(j not in known for j in self.triangles[q])
                if not edge and left and len(known) < 200:          # (loose pieces, such as the stars, go together)
                    edge[next(iter(left))] = 3
            out.append(([self.vertices[i] for i in known], indices))
        return out


LETTERS = {"B": "111110 110011 110011 111110 110011 110011 111110", "T": "111111 111111 001100 001100 001100 001100 001100",
           "3": "111110 000011 000011 011110 000011 000011 111110"}
COLORS = {"face": ((196, 40, 84), (255, 196, 92)), "side": ((66, 14, 70), (190, 50, 120)), "stand": ((14, 20, 48), (76, 104, 168)),
          "edge": ((8, 90, 110), (110, 240, 240)), "ring": ((60, 70, 110), (200, 214, 245)), "crystal": ((70, 20, 120), (226, 150, 255))}
LIGHT = np.array((-.35, .75, .56))


def atlas():
    """The colors, one beside the other; the texture's rows from above."""
    a = np.zeros((SIZE, WIDE, 3))
    for k, (dark, light) in enumerate(COLORS.values()):
        up = np.linspace(1, 0, SIZE)[:, None, None]
        a[:, 8 * k:8 * k + 8] = np.array(dark) * (1 - up) + np.array(light) * up
    return a


def polygon(part, points, color, extra=0.0, tall=None):
    """A flat face, seen from where its corners run counter-clockwise; its light depends on where it looks, and on height
    (within the face, or within tall = foot, head)."""
    p = np.array(points, float)
    n = np.cross(p[1] - p[0], p[2] - p[0])
    n /= np.linalg.norm(n)
    glow = .46 + .44 * float(n @ LIGHT) + extra
    foot, head = tall or (p[:, 1].min(), p[:, 1].max())
    light = [min(max(glow + (.5 if tall else .12) * ((y - foot) / ((head - foot) or 1) - .5), .04), .96) for y in p[:, 1]]
    u = (8 * list(COLORS).index(color) + 4) / WIDE
    part.add(p, [(u, v) for v in light], [(0, i, i + 1) for i in range(1, len(p) - 1)])


def block(part, x0, x1, y0, y1, z, sides, tall):
    """A bar of a letter. sides: which of left, right, foot and head are not against another bar."""
    polygon(part, [(x0, y0, z), (x1, y0, z), (x1, y1, z), (x0, y1, z)], "face", -.2, tall)
    polygon(part, [(x1, y0, -z), (x0, y0, -z), (x0, y1, -z), (x1, y1, -z)], "face", .28, tall)
    faces = ([(x0, y0, -z), (x0, y0, z), (x0, y1, z), (x0, y1, -z)], [(x1, y0, z), (x1, y0, -z), (x1, y1, -z), (x1, y1, z)],
             [(x0, y0, -z), (x1, y0, -z), (x1, y0, z), (x0, y0, z)], [(x0, y1, z), (x1, y1, z), (x1, y1, -z), (x0, y1, -z)])
    for show, face in zip(sides, faces):
        if show:
            polygon(part, face, "side", 0, tall)


def letter(part, text, cell, z):
    rows = text.split()
    on = lambda r, c: 0 <= r < 7 and 0 <= c < 6 and rows[r][c] == "1"
    for r in range(7):
        for c in range(6):
            if on(r, c):
                x, y = (c - 3) * cell, (2.5 - r) * cell
                block(part, x, x + cell, y, y + cell, z, (not on(r, c - 1), not on(r, c + 1), not on(r + 1, c), not on(r - 1, c)), (-3.5 * cell, 3.5 * cell))


def prism(part, levels, n, colors, turn=0.0):
    """A closed solid of n sides; levels: (radius, height) from the foot to the head; radius 0 is a tip."""
    at = lambda r, y, k: (r * math.cos(turn + 2 * math.pi * k / n), y, -r * math.sin(turn + 2 * math.pi * k / n))
    for (r0, y0), (r1, y1), color in zip(levels, levels[1:], colors):
        for k in range(n):
            face = [at(r0, y0, k), at(r0, y0, k + 1), at(r1, y1, k + 1), at(r1, y1, k)]
            polygon(part, face[1:] if not r0 else face[:3] if not r1 else face, color)
    if levels[0][0]:
        polygon(part, [at(*levels[0], k) for k in reversed(range(n))], colors[0], .2)
    if levels[-1][0]:
        polygon(part, [at(*levels[-1], k) for k in range(n)], colors[-1])


def torus(part, radius, thick, around, across, color):
    at = lambda i, k: np.array(((radius + thick * math.cos(k)) * math.cos(i), thick * math.sin(k), -(radius + thick * math.cos(k)) * math.sin(i)))
    for i in range(around):
        for k in range(across):
            a, b, c, d = 2 * math.pi * i / around, 2 * math.pi * (i + 1) / around, 2 * math.pi * k / across, 2 * math.pi * (k + 1) / across
            polygon(part, [at(a, c), at(b, c), at(b, d), at(a, d)], color, .1)


def build():
    wave = lambda size, phase, rest=0.0, turns=1: (lambda t: rest + size * math.sin(2 * math.pi * (turns * t + phase)))
    still = lambda v: (lambda t: v)
    world, sway = Part("world"), Part("sway", "world", (0, MIDDLE, 0))
    sway.motion = {"tx": still(0.0), "ty": wave(.2, 0, MIDDLE), "tz": still(0.0), "rx": still(math.radians(7)), "ry": wave(math.radians(14), .1), "rz": wave(math.radians(1), .4)}
    stand = Part("stand", "sway", (0, -4.6, 0))
    prism(stand, [(5.2, -1.3), (7.6, -.5), (7.9, .1), (7.2, .6)], 6, ["stand", "edge", "stand"])
    parts = [world, sway, stand]
    for k, c in enumerate("BT3"):
        x, y = (k - 1) * 6.5, .9
        p = Part(f"letter{k}", "sway", (x, y, 0))
        letter(p, LETTERS[c], .95, 1.2)
        p.motion = {"tx": still(x), "ty": wave(.28, -.14 * k, y), "tz": still(0.0)}
        parts.append(p)
    lean = Part("lean", "sway", (0, .2, 0), (math.radians(14), 0, math.radians(-9)))
    ring = Part("ring", "lean")
    torus(ring, 11.4, .17, 30, 5, "ring")
    orbit = Part("orbit", "lean")
    orbit.motion = {"tx": still(0.0), "ty": still(0.0), "tz": still(0.0), "rx": still(0.0), "ry": lambda t: 2 * math.pi * t, "rz": still(0.0)}
    parts += [lean, ring, orbit]
    for k in range(3):
        a = 2 * math.pi * k / 3 + .5
        at = (11.4 * math.cos(a), 0.0, -11.4 * math.sin(a))
        p = Part(f"crystal{k}", "orbit", at)
        prism(p, [(0, -1.35), (.72, .15), (0, 1.35)], 6, ["crystal", "crystal"])
        p.motion = {"tx": still(at[0]), "ty": still(0.0), "tz": still(at[2]), "rx": still(0.0), "ry": lambda t: -4 * math.pi * t, "rz": still(0.0)}
        parts.append(p)
    return parts, atlas()


def icon(path):
    """The icon: a six-sided plate with the three letters, 48 x 48, each pixel from 64 samples."""
    n = 48 * 8
    y, x = np.mgrid[0:n, 0:n] / 8 + 1 / 16
    u, v = np.abs(x - 24), np.abs(y - 24)
    six = np.maximum(u * .866 + v * .5, v)                          # Distance to the plate's sides
    a = np.array((20, 28, 62)) * (1 - y / 48)[..., None] + np.array((8, 12, 30)) * (y / 48)[..., None]
    a[six < 22.5] = COLORS["edge"][1]
    plate = six < 20.5
    a[plate] = (np.array((30, 128, 170)) * (1 - y / 48)[..., None] + np.array((60, 36, 130)) * (y / 48)[..., None])[plate]
    for shift, color in ((1.0, (12, 30, 66)), (0.0, (255, 255, 255))):
        for k, c in enumerate("BT3"):
            col, row = (x - shift - 6.5) / 1.8 - 6.8 * k, (y - shift - 16.5) / 2.15
            rows = np.array([[ch == "1" for ch in r] for r in LETTERS[c].split()])
            inside = (col >= 0) & (col < 6) & (row >= 0) & (row < 7)
            hit = np.zeros_like(inside)
            hit[inside] = rows[row[inside].astype(int), col[inside].astype(int)]
            a[hit] = color
    small = a.reshape(48, 8, 48, 8, 3).mean((1, 3)).round().astype("u1")
    chunk = lambda kind, data: struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    raw = b"".join(b"\0" + r.tobytes() for r in small)
    open(path, "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 48, 48, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def lz11(data):
    """Unpacks Nintendo's LZ11."""
    if data[0] != 0x11:
        raise SystemExit("not LZ11")
    size, at, out = int.from_bytes(data[1:4], "little"), 4, bytearray()
    while len(out) < size:
        flags = data[at]
        at += 1
        for bit in range(7, -1, -1):
            if len(out) >= size:
                break
            if not flags >> bit & 1:
                out.append(data[at])
                at += 1
                continue
            a, b = data[at], data[at + 1]
            if a >> 4 == 0:
                c = data[at + 2]
                count, back, at = ((a & 15) << 4 | b >> 4) + 0x11, (b & 15) << 8 | c, at + 3
            elif a >> 4 == 1:
                c, d = data[at + 2], data[at + 3]
                count, back, at = ((a & 15) << 12 | b << 4 | c >> 4) + 0x111, (c & 15) << 8 | d, at + 4
            else:
                count, back, at = (a >> 4) + 1, (a & 15) << 8 | b, at + 2
            for _ in range(count):
                out.append(out[-back - 1])
    return out


def texture(atlas):
    """RGBA4 in the order of the PICA200: 8x8 tiles, Morton order."""
    four = np.floor(atlas / 17 + .5).clip(0, 15).astype(int)
    word = four[..., 0] << 12 | four[..., 1] << 8 | four[..., 2] << 4 | 15
    i = np.arange(SIZE * WIDE)
    x = (i & 1) | (i >> 1 & 2) | (i >> 2 & 4)
    y = (i >> 1 & 1) | (i >> 2 & 2) | (i >> 3 & 4)
    cell = i >> 6
    return word[cell // (WIDE // 8) * 8 + y, cell % (WIDE // 8) * 8 + x].astype("<u2").tobytes()


# ------------------------------------------------------------------------------------------------------------ File

def tree(names):
    """The search tree of a DICT: for the root and every name (bit, left, right)."""
    length = max(map(len, names))
    text = [b"\0" * length] + [n.encode().ljust(length, b"\0") for n in names]
    bit = lambda n, b: text[n][b >> 3] >> (b & 7) & 1
    nodes = {0: [length * 8 - 1, 0, 0]}

    def walk(n, least=-1):
        above, here = 0, nodes[0][1]
        while nodes[above][0] > nodes[here][0] > least:
            above, here = here, nodes[here][1 + bit(n, nodes[here][0])]
        return above, here

    for n in sorted(range(1, len(text)), key=lambda i: -len(names[i - 1])):
        near = walk(n)[1]
        b = length * 8 - 1
        while bit(near, b) == bit(n, b):
            b -= 1
        above, here = walk(n, b)
        nodes[n] = [b, here, n] if bit(n, b) else [b, n, here]
        nodes[above][1 + bit(n, nodes[above][0])] = n
    nodes[0][0] = 0xFFFFFFFF
    return [nodes[i] for i in range(len(text))]


class File:
    def __init__(self, start):
        self.bytes, self.names, self.data = bytearray(start), [], []

    def add(self, content):
        at = len(self.bytes)
        self.bytes += content
        return at

    def words(self, *values):
        return self.add(b"".join(struct.pack("<f", v) if isinstance(v, float) else v if isinstance(v, bytes) else struct.pack("<I", v & 0xFFFFFFFF) for v in values))

    def put(self, at, value):
        struct.pack_into("<I", self.bytes, at, value & 0xFFFFFFFF)

    def point(self, at, target):
        self.put(at, target - at)

    def name(self, at, text):
        self.names.append((at, text))

    def buffer(self, at, content, align=16):                # Its size at `at`, its pointer behind
        self.put(at, len(content))
        self.data.append((at + 4, content, align))

    def dictionary(self, at, entries):
        """Its count at `at`, its pointer behind."""
        nodes = tree([n for n, _ in entries])
        here = self.words(b"DICT", 0x1C + 16 * len(entries), len(entries))
        for k, (b, left, right) in enumerate(nodes):
            node = self.words(b, left | right << 16, 0, 0)
            if k:
                self.name(node + 8, entries[k - 1][0])
                self.point(node + 12, entries[k - 1][1])
        self.put(at, len(entries))
        self.point(at + 4, here)

    def pointers(self, at, targets):
        """A list of pointers: its count at `at`, its place behind."""
        here = self.words(*[0] * len(targets))
        for k, target in enumerate(targets):
            self.point(here + 4 * k, target)
        self.put(at, len(targets))
        self.point(at + 4, here)

    def finish(self):
        strings = {}
        for at, text in self.names:
            if text not in strings:
                strings[text] = self.add(text.encode() + b"\0")
            self.point(at, strings[text])
        self.bytes += bytes((8 - len(self.bytes)) % 16)
        start = self.words(b"IMAG", 0)
        self.put(DATA_SIZE, start - 0x14)
        for at, content, align in self.data:
            self.bytes += bytes(-len(self.bytes) % align)
            self.point(at, self.add(content))
        self.put(start + 4, len(self.bytes) - start)
        self.put(FILE_SIZE, len(self.bytes))
        return bytes(self.bytes)


def matrix(at, rotation):
    (cx, sx), (cy, sy), (cz, sz) = ((math.cos(a), math.sin(a)) for a in rotation)
    turn = np.array([[cz, -sz, 0], [sz, cz, 0], [0, 0, 1]]) @ np.array([[cy, 0, sy], [0, 1, 0], [-sy, 0, cy]]) @ np.array([[1, 0, 0], [0, cx, -sx], [0, sx, cx]])
    out = np.eye(4)
    out[:3, :3], out[:3, 3] = turn, at
    return out


def shape(file, name, vertices, indices, bone):
    xyz = np.array([v[:3] for v in vertices])
    low, high = xyz.min(0), xyz.max(0)
    at = file.words(0x10000001, b"SOBJ", 0, 0, 0, 0, 0, 0, 0.0, 0.0, 0.0, 0, 0, 0, 0, 0, 0)
    file.name(at + 12, name)
    box = file.words(0x80000000, *map(float, (low + high) / 2), 1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, *map(float, high - low))
    file.point(at + 28, box)
    group = file.words(0, 0, 0, 0, 0)
    file.pointers(at + 44, [group])
    file.put(group, 1)
    file.point(group + 4, file.words(bone))
    primitive = file.words(0, 0, 0, 0, 0, 0)
    file.pointers(group + 12, [primitive])
    stream = file.words(0x1401, 0x100, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    file.pointers(primitive, [stream])
    file.buffer(stream + 8, bytes(indices))
    file.put(primitive + 8, 1)
    file.point(primitive + 12, file.words(0))
    vertex = file.words(0x40000002, 21, 2, 0, 0, 0, 0, 0, 0, 20, 0, 0)
    file.pointers(at + 56, [vertex])
    file.buffer(vertex + 20, b"".join(struct.pack("<5f", *v) for v in vertices))
    parts = [file.words(0x40000001, use, 0, 0, 0, 0, 0, 0, 0, 0x1406, count, 1.0, offset) for use, count, offset in ((0, 3, 0), (4, 2, 12))]
    file.pointers(vertex + 40, parts)
    return at


def skeleton(file, parts):
    names = ["scene"] + [p.name for p in parts]
    above = [-1] + [names.index(p.parent) if p.parent else 0 for p in parts]
    local = [np.eye(4)] + [matrix(p.at, p.rotation) for p in parts]
    world = []
    for k, m in enumerate(local):
        world.append(m if above[k] < 0 else world[above[k]] @ m)
    bones = [file.add(bytes(224)) for _ in names]
    for k, at in enumerate(bones):
        file.name(at, names[k])
        moved = k and parts[k - 1].motion
        still = 0x1 | 0x2 | 0x4 | 0x8 | 0x10 if not moved and np.allclose(local[k], np.eye(4)) else 0x8 | 0x10
        file.put(at + 4, still | 0x40 | (0x180 if k else 0))
        file.put(at + 8, k)
        file.put(at + 12, above[k])
        family = [i for i in range(len(names)) if above[i] == above[k] and k]
        children = [i for i in range(len(names)) if above[i] == k]
        for slot, other in ((16, above[k] if k else None), (20, children[0] if children else None),
                            (24, family[family.index(k) - 1] if k and family.index(k) else None),
                            (28, family[family.index(k) + 1] if k and family.index(k) + 1 < len(family) else None)):
            if other is not None:
                file.point(at + slot, bones[other])
        part = parts[k - 1] if k else Part("scene")
        struct.pack_into("<9f", file.bytes, at + 32, 1, 1, 1, *part.rotation, *part.at)
        struct.pack_into("<36f", file.bytes, at + 68, *local[k][:3].ravel(), *world[k][:3].ravel(), *np.linalg.inv(world[k])[:3].ravel())
    file.dictionary(SKELETON + 24, list(zip(names, bones)))
    file.point(SKELETON + 32, bones[0])
    return names


def animation(file, parts):
    at = file.words(b"CANM", 0x05000000, 0, 0, 1, float(FRAMES), 0, 0, 0, 0)
    file.name(at + 8, "COMMON")
    file.name(at + 12, "SkeletalAnimation")
    members = []
    for part in parts:
        if not part.motion:
            continue
        turns = "rx" in part.motion
        member = file.words(0x70000 | (0 if turns else 0x380000), 0, 0, 0, 5, *[0] * 10)
        for slot, text in ((4, part.name), (8, ""), (12, "")):
            file.name(member + slot, text)
        for k, channel in enumerate(("sx", "sy", "sz", "rx", "ry", "rz", None, "tx", "ty", "tz")):
            if channel not in part.motion:
                continue
            value = part.motion[channel]
            frames = range(0, FRAMES + 1, KEY)
            keys = [(float(f), float(value(f / FRAMES))) for f in frames]
            if max(v for _, v in keys) - min(v for _, v in keys) < 1e-7:
                keys = [keys[0], keys[-1]]
            curve = file.words(0.0, float(FRAMES), 0, 0, 1, 0)
            segment = file.words(0.0, float(FRAMES), 1 << 2 | 6 << 5, len(keys), 1 / FRAMES, *[v for key in keys for v in key])
            file.point(curve + 20, segment)
            file.point(member + 20 + 4 * k, curve)
        members.append((part.name, member))
    file.dictionary(at + 24, members)
    file.dictionary(ANIMATIONS, [("COMMON", at)])


def groups(file, bones, meshes):
    """What animations can reach: every bone, the visibility of every mesh, and the material as before."""
    bone = file.words(0x80000000, 1, 0, 1, 0, 0, 1, 0, 1)
    file.name(bone + 8, "SkeletalAnimation")
    file.point(bone + 28, file.words(8))
    members = []
    for name in bones:
        m = file.words(0x40000000, *[0] * 11)
        for slot in (4, 8, 40):
            file.name(m + slot, name)
        members.append((name, m))
    file.dictionary(bone + 16, members)

    seen = file.words(0x80000000, 0, 0, 3, 0, 0, 1, 0, 0)
    file.name(seen + 8, "VisibilityAnimation")
    file.point(seen + 28, file.words(0))
    m = file.words(0x10000000, 0, 0, 0, 0xD4, 1, 0, 6, 1, 0, 0)
    file.name(m + 4, "IsVisible")
    members = [("IsVisible", m)]
    for k in range(meshes):
        m = file.words(0x01000000, 0, 0, 0, 0x24, 1, 0, 7, 0, 0, k)
        file.name(m + 4, f"Meshes[{k}].IsVisible")
        file.name(m + 8, str(k))
        members.append((f"Meshes[{k}].IsVisible", m))
    file.dictionary(seen + 16, members)
    file.dictionary(GROUPS, [("SkeletalAnimation", bone), ("VisibilityAnimation", seen), ("MaterialAnimation", MATERIAL_GROUP)])


def opaque(file):
    """The template's material is that of one flat picture: clear in places, so it is drawn in the order of distance and
    leaves no depth behind. Of a solid scene, parts would then vanish behind others from some sides. This makes it
    opaque (the fields are those SPICA and pycgfx describe)."""
    def change(at, old, new):
        if struct.unpack_from("<I", file.bytes, MATERIAL + at)[0] != old:
            raise SystemExit(f"the template's material is another one (at {at:#x})")
        file.put(MATERIAL + at, new)
    change(0x20, 1, 0)                                              # Layer: opaque, not translucent
    change(0x118, 1, 3)                                             # Depth: compared and also written
    change(0x148, 0x76760000, 0x01010000)                           # Color: the new one, not a mixture by alpha
    change(0x2D0, 0xCDF201A2, 0)                                    # The sum of these settings: none, as pycgfx leaves it


def main(static, result, small):
    banner = open(static, "rb").read()
    if banner[:4] != b"CBMD":
        raise SystemExit("the first file must be a banner of bannertool")
    old = lz11(banner[struct.unpack_from("<I", banner, 8)[0]:])
    if old[IMAG:IMAG + 4] != b"IMAG" or old[MODEL + 4:MODEL + 8] != b"CMDL" or old[SKELETON + 4:SKELETON + 8] != b"SOBJ":
        raise SystemExit("bannertool's template is not the one this script knows")
    parts, atlas = build()
    file = File(old[:IMAG])
    opaque(file)
    bones = skeleton(file, parts)
    meshes, shapes, vertices, triangles = [], [], 0, 0
    for part in parts:
        for points, indices in part.pieces():
            name = f"{part.name}_{len(meshes)}"
            at = file.words(0x01000000, b"SOBJ", 0, 0, 0, 0, len(shapes), 0, 0, 0xFFFF0001, *[0] * 19)
            file.name(at + 12, name)
            file.point(at + 32, MODEL)
            file.name(at + 112, part.name)
            meshes.append(at)
            shapes.append(shape(file, name, points, indices, bones.index(part.name)))
            vertices, triangles = vertices + len(points), triangles + len(indices) // 3
    file.pointers(MESHES, meshes)
    file.pointers(SHAPES, shapes)
    groups(file, bones, len(meshes))
    animation(file, parts)
    pixels = texture(atlas)
    file.put(TEXTURE + 0x18, SIZE)
    file.put(TEXTURE + 0x1C, WIDE)
    file.put(IMAGE, SIZE)
    file.put(IMAGE + 4, WIDE)
    file.buffer(IMAGE + 8, pixels, 0x80)
    new = file.finish()
    if len(new) > LIMIT:
        raise SystemExit("too large for the HOME menu")
    open(result, "wb").write(new)
    icon(small)
    print(f"{len(bones)} bones, {len(meshes)} meshes, {vertices} vertices, {triangles} triangles, {len(new)} bytes")


if __name__ == "__main__":
    main(*sys.argv[1:])
