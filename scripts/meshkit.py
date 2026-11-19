"""Shapes for Gibson's service models, written as vertex-colored glTF binaries (.glb).

Y up, facing +z, standing on y=0. A Mesh gathers parts, each with its own
normals and per-vertex colors; write_glb writes them as one primitive, which
is how Gibson reads a service's model (scripts/make-llama-model does the same).
Keep a model under Gibson's model triangle limit (8000) so it is not simplified.
"""
import json
import math
import struct

import numpy as np


def rotation(axis, degrees):
    a = math.radians(degrees)
    x, y, z = np.array(axis, float) / np.linalg.norm(axis)
    c, s = math.cos(a), math.sin(a)
    return np.array([[c + x * x * (1 - c), x * y * (1 - c) - z * s, x * z * (1 - c) + y * s],
                     [y * x * (1 - c) + z * s, c + y * y * (1 - c), y * z * (1 - c) - x * s],
                     [z * x * (1 - c) - y * s, z * y * (1 - c) + x * s, c + z * z * (1 - c)]])


def _colors(color, points):
    """A color for each point: one color, or a function of the points."""
    if callable(color):
        return np.asarray(color(points), float)
    return np.tile(np.asarray(color, float), (len(points), 1))


class Mesh:
    def __init__(self):
        self.parts = []  # (positions Nx3, normals Nx3, colors Nx3, triangles Mx3)

    def add(self, pts, normals, colors, tris, R=None, at=(0, 0, 0)):
        R = np.eye(3) if R is None else R
        pts = np.asarray(pts, float) @ R.T + np.asarray(at, float)
        normals = np.asarray(normals, float) @ R.T
        normals /= np.linalg.norm(normals, axis=1, keepdims=True)
        tris = np.asarray(tris, int).reshape(-1, 3)
        # Gibson culls back faces (counter-clockwise is front): turn each
        # triangle to face the way its normals do.
        a, b, c = pts[tris[:, 0]], pts[tris[:, 1]], pts[tris[:, 2]]
        facing = np.einsum("ij,ij->i", np.cross(b - a, c - a), normals[tris].sum(1))
        tris[facing < 0] = tris[facing < 0][:, [0, 2, 1]]
        self.parts.append((pts, normals, np.asarray(colors, float), tris))

    def triangles(self):
        return sum(len(t) for _, _, _, t in self.parts)

    # ---- Shapes --------------------------------------------------------------

    def box(self, center, size, color, R=None):
        """A sharp box: each face its own four corners, so it shades flat."""
        h = np.asarray(size, float) / 2
        pts, nrm, tris = [], [], []
        for axis in range(3):
            for sign in (-1, 1):
                n = np.zeros(3)
                n[axis] = sign
                u = np.zeros(3)
                u[(axis + 1) % 3] = 1
                v = np.cross(n, u)
                base = len(pts)
                for a, b in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
                    pts.append((n + a * u + b * v) * h)
                    nrm.append(n)
                tris += [(base, base + 1, base + 2), (base, base + 2, base + 3)]
        pts = np.array(pts)
        self.add(pts, nrm, _colors(color, pts), tris, R, center)

    def rounded_box(self, center, size, radius, color, R=None, band=3, keep=None):
        """A box with its edges and corners rounded by `radius`, normals exact.
        `keep(normal)` (bool) leaves out faces not wanted, by their outward direction."""
        h = np.asarray(size, float) / 2
        r = min(radius, *(h * 0.999))
        inner = h - r

        def coords(k):
            # Flat middle, then `band` steps around the rounded edge.
            edge = [inner[k] + r * math.sin(t) for t in np.linspace(0, math.pi / 4, band + 1)]
            edge = [e for e in edge]
            return np.array([-e for e in reversed(edge)] + edge)

        for axis in range(3):
            for sign in (-1, 1):
                a, b = (axis + 1) % 3, (axis + 2) % 3
                ca, cb = coords(a), coords(b)
                grid_pts, grid_n = [], []
                for x in ca:
                    for y in cb:
                        q = np.zeros(3)
                        q[axis] = sign * h[axis]
                        q[a], q[b] = x, y
                        core = np.clip(q, -inner, inner)
                        off = q - core
                        off /= np.linalg.norm(off)
                        grid_pts.append(core + r * off)
                        grid_n.append(off)
                na, nb = len(ca), len(cb)
                tris = []
                for i in range(na - 1):
                    for j in range(nb - 1):
                        p0, p1, p2, p3 = i * nb + j, (i + 1) * nb + j, (i + 1) * nb + j + 1, i * nb + j + 1
                        tris += [(p0, p1, p2), (p0, p2, p3)] if sign > 0 else [(p0, p2, p1), (p0, p3, p2)]
                n = np.zeros(3)
                n[axis] = sign
                if keep is not None and not keep(n):
                    continue
                grid_pts = np.array(grid_pts)
                self.add(grid_pts, grid_n, _colors(color, grid_pts), tris, R, center)

    def ellipsoid(self, center, radius, color, slices=16, stacks=10, R=None):
        phi = np.linspace(0, np.pi, stacks + 1)
        theta = np.linspace(0, 2 * np.pi, slices + 1)
        P, T = np.meshgrid(phi, theta, indexing="ij")
        d = np.stack([np.sin(P) * np.sin(T), np.cos(P), np.sin(P) * np.cos(T)], -1).reshape(-1, 3)
        radius = np.asarray(radius, float)
        pts = d * radius
        nrm = d / radius
        row = slices + 1
        tris = []
        for s in range(stacks):
            for k in range(slices):
                a = s * row + k
                b = a + row
                if s != 0:
                    tris.append((a, b, a + 1))
                if s != stacks - 1:
                    tris.append((a + 1, b, b + 1))
        self.add(pts, nrm, _colors(color, pts), tris, R, center)

    def cylinder(self, center, radius, height, color, sides=16, R=None, cap_color=None, top=True, bottom=True):
        """Upright (along y) from center.y - height/2 to center.y + height/2, flat capped."""
        rings, nrm, tris = [], [], []
        ang = np.linspace(0, 2 * np.pi, sides + 1)[:-1]
        ring = np.stack([np.sin(ang), np.zeros(sides), np.cos(ang)], 1)
        side_pts = np.concatenate([ring * radius + [0, -height / 2, 0], ring * radius + [0, height / 2, 0]])
        side_n = np.concatenate([ring, ring])
        for k in range(sides):
            a, b = k, (k + 1) % sides
            tris += [(a, b, sides + b), (a, sides + b, sides + a)]
        self.add(side_pts, side_n, _colors(color, side_pts), tris, R, center)
        cap = color if cap_color is None else cap_color
        for y, sign, wanted in ((height / 2, 1, top), (-height / 2, -1, bottom)):
            if not wanted:
                continue
            pts = np.concatenate([[[0, y, 0]], ring * radius + [0, y, 0]])
            n = np.tile([0, sign, 0], (len(pts), 1))
            tris = [(0, 1 + k, 1 + (k + 1) % sides) if sign > 0 else (0, 1 + (k + 1) % sides, 1 + k) for k in range(sides)]
            self.add(pts, n, _colors(cap, pts), tris, R, center)

    def lathe(self, center, profile, color, sides=24, R=None):
        """A solid of revolution about y: `profile` is (y, radius) from bottom to top,
        closing to a point where the radius is 0. Normals follow the profile's slope."""
        profile = np.asarray(profile, float)
        ys, rs = profile[:, 0], profile[:, 1]
        # The profile's direction at each point, from its neighbours.
        dy = np.gradient(ys)
        dr = np.gradient(rs)
        ang = np.linspace(0, 2 * np.pi, sides + 1)[:-1]
        pts, nrm = [], []
        for y, r, a, b in zip(ys, rs, dy, dr):
            n = np.array([a, -b])
            n /= np.linalg.norm(n)
            for t in ang:
                pts.append((r * math.sin(t), y, r * math.cos(t)))
                nrm.append((n[0] * math.sin(t), n[1], n[0] * math.cos(t)))
        tris = []
        for i in range(len(profile) - 1):
            for k in range(sides):
                a, b = i * sides + k, i * sides + (k + 1) % sides
                c, d = a + sides, b + sides
                tris += [(a, b, d), (a, d, c)]
        pts = np.array(pts)
        self.add(pts, nrm, _colors(color, pts), tris, R, center)

    def tube(self, points, r, color, sides=6, closed=False):
        """A round tube along a polyline; open ends shrink a little, a closed one joins up."""
        points = np.array(points, float)
        count = len(points)
        pts, nrm, tris = [], [], []
        for i, p in enumerate(points):
            if closed:
                t = points[(i + 1) % count] - points[(i - 1) % count]
            else:
                t = points[min(i + 1, count - 1)] - points[max(i - 1, 0)]
            t /= np.linalg.norm(t)
            u = np.cross(t, [0, 0, 1.0])
            if np.linalg.norm(u) < 1e-6:
                u = np.cross(t, [0, 1.0, 0])
            u /= np.linalg.norm(u)
            v = np.cross(t, u)
            rr = r * (0.6 if not closed and i in (0, count - 1) else 1.0)
            for s in range(sides):
                a = 2 * math.pi * s / sides
                n = math.cos(a) * u + math.sin(a) * v
                pts.append(p + rr * n)
                nrm.append(n)
        # A closed tube's frames may twist between neighbours: join each ring to
        # the nearest turn of the next.
        segments = count if closed else count - 1
        pts = np.array(pts)
        for i in range(segments):
            j = (i + 1) % count
            here, there = pts[i * sides:(i + 1) * sides], pts[j * sides:(j + 1) * sides]
            shift = min(range(sides), key=lambda k: np.linalg.norm(here - np.roll(there, -k, 0)))
            for s in range(sides):
                a = i * sides + s
                b = i * sides + (s + 1) % sides
                c = j * sides + (s + shift) % sides
                d = j * sides + (s + 1 + shift) % sides
                tris += [(a, c, b), (b, c, d)]
        self.add(pts, nrm, _colors(color, pts), tris)

    # ---- Writing -------------------------------------------------------------

    def merged(self):
        pos, nrm, col, idx = [], [], [], []
        base = 0
        for p, n, c, t in self.parts:
            pos.append(p)
            nrm.append(n)
            col.append(c)
            idx.append(t + base)
            base += len(p)
        return (np.concatenate(pos).astype(np.float32), np.concatenate(nrm).astype(np.float32),
                np.clip(np.concatenate(col), 0, 1).astype(np.float32), np.concatenate(idx).astype(np.uint32).reshape(-1))

    def write_glb(self, path, name):
        pos, nrm, col, idx = self.merged()
        col4 = np.concatenate([col, np.ones((len(col), 1), np.float32)], 1)
        blobs = [pos.tobytes(), nrm.tobytes(), col4.tobytes(), idx.tobytes()]
        views, offset, binary = [], 0, b""
        for blob, target in zip(blobs, (34962, 34962, 34962, 34963)):
            views.append({"buffer": 0, "byteOffset": offset, "byteLength": len(blob), "target": target})
            binary += blob
            offset += len(blob)
        gltf = {
            "asset": {"version": "2.0", "generator": f"gibson make-{name}-model"},
            "scene": 0,
            "scenes": [{"nodes": [0]}],
            "nodes": [{"mesh": 0, "name": name}],
            "meshes": [{"name": name, "primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1, "COLOR_0": 2}, "indices": 3}]}],
            "accessors": [
                {"bufferView": 0, "componentType": 5126, "count": len(pos), "type": "VEC3",
                 "min": pos.min(0).tolist(), "max": pos.max(0).tolist()},
                {"bufferView": 1, "componentType": 5126, "count": len(nrm), "type": "VEC3"},
                {"bufferView": 2, "componentType": 5126, "count": len(col4), "type": "VEC4"},
                {"bufferView": 3, "componentType": 5125, "count": len(idx), "type": "SCALAR"},
            ],
            "bufferViews": views,
            "buffers": [{"byteLength": len(binary)}],
        }
        text = json.dumps(gltf, separators=(",", ":")).encode()
        text += b" " * (-len(text) % 4)
        binary += b"\0" * (-len(binary) % 4)
        out = struct.pack("<III", 0x46546C67, 2, 12 + 8 + len(text) + 8 + len(binary))
        out += struct.pack("<II", len(text), 0x4E4F534A) + text
        out += struct.pack("<II", len(binary), 0x004E4942) + binary
        with open(path, "wb") as f:
            f.write(out)
        print(f"{path}: {len(pos)} vertices, {len(idx) // 3} triangles")
