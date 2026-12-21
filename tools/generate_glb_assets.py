#!/usr/bin/env python3
"""Generate real, spec-compliant glTF 2.0 binary (.glb) 3D assets for the
four bundled Nyx themes with zero external dependencies.

Outputs:
  themes/retro-deck/assets/deck_reel.glb
  themes/holo-bloom/assets/crystal_bloom.glb
  themes/ecosystem/assets/aether_relic.glb
  themes/starship/assets/starfarer_core.glb
"""

from __future__ import annotations

import json
import math
import pathlib
import struct
from typing import List, Tuple

Vec3 = Tuple[float, float, float]


def v_sub(a: Vec3, b: Vec3) -> Vec3:
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def v_cross(a: Vec3, b: Vec3) -> Vec3:
    return (
        a[1] * b[2] - a[2] * b[1],
        a[2] * b[0] - a[0] * b[2],
        a[0] * b[1] - a[1] * b[0],
    )


def v_norm(a: Vec3) -> Vec3:
    l = math.sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2])
    if l < 1e-8:
        return (0.0, 1.0, 0.0)
    return (a[0] / l, a[1] / l, a[2] / l)


def v_add(a: Vec3, b: Vec3) -> Vec3:
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def rot_x(p: Vec3, deg: float) -> Vec3:
    r = math.radians(deg)
    c, s = math.cos(r), math.sin(r)
    return (p[0], p[1] * c - p[2] * s, p[1] * s + p[2] * c)


def rot_y(p: Vec3, deg: float) -> Vec3:
    r = math.radians(deg)
    c, s = math.cos(r), math.sin(r)
    return (p[0] * c + p[2] * s, p[1], -p[0] * s + p[2] * c)


def rot_z(p: Vec3, deg: float) -> Vec3:
    r = math.radians(deg)
    c, s = math.cos(r), math.sin(r)
    return (p[0] * c - p[1] * s, p[0] * s + p[1] * c, p[2])


class MeshBuilder:
    def __init__(self) -> None:
        self.positions: List[Vec3] = []
        self.normals: List[Vec3] = []
        self.indices: List[int] = []

    def add_tri(self, a: Vec3, b: Vec3, c: Vec3, smooth_n: Tuple[Vec3, Vec3, Vec3] | None = None) -> None:
        base = len(self.positions)
        if smooth_n is None:
            n = v_norm(v_cross(v_sub(b, a), v_sub(c, a)))
            ns = (n, n, n)
        else:
            ns = smooth_n
        self.positions.extend([a, b, c])
        self.normals.extend(ns)
        self.indices.extend([base, base + 1, base + 2])

    def add_quad(self, a: Vec3, b: Vec3, c: Vec3, d: Vec3) -> None:
        self.add_tri(a, b, c)
        self.add_tri(a, c, d)

    def transform(self, fn) -> None:
        self.positions = [fn(p) for p in self.positions]
        # Recompute flat normals cleanly for non-uniform transforms by pairing tris
        new_normals: List[Vec3] = []
        for i in range(0, len(self.positions), 3):
            a, b, c = self.positions[i], self.positions[i + 1], self.positions[i + 2]
            n = v_norm(v_cross(v_sub(b, a), v_sub(c, a)))
            new_normals.extend([n, n, n])
        self.normals = new_normals

    def add_box(self, sx: float, sy: float, sz: float, center: Vec3 = (0, 0, 0)) -> None:
        hx, hy, hz = sx * 0.5, sy * 0.5, sz * 0.5
        cx, cy, cz = center
        p = [
            (cx - hx, cy - hy, cz - hz),  # 0
            (cx + hx, cy - hy, cz - hz),  # 1
            (cx + hx, cy + hy, cz - hz),  # 2
            (cx - hx, cy + hy, cz - hz),  # 3
            (cx - hx, cy - hy, cz + hz),  # 4
            (cx + hx, cy - hy, cz + hz),  # 5
            (cx + hx, cy + hy, cz + hz),  # 6
            (cx - hx, cy + hy, cz + hz),  # 7
        ]
        self.add_quad(p[4], p[5], p[6], p[7])  # +Z
        self.add_quad(p[1], p[0], p[3], p[2])  # -Z
        self.add_quad(p[5], p[1], p[2], p[6])  # +X
        self.add_quad(p[0], p[4], p[7], p[3])  # -X
        self.add_quad(p[7], p[6], p[2], p[3])  # +Y
        self.add_quad(p[0], p[1], p[5], p[4])  # -Y

    def add_cylinder(self, r_bot: float, r_top: float, height: float, segs: int = 24, y0: float = 0.0, capped: bool = True) -> None:
        y1 = y0 + height
        for i in range(segs):
            a0 = 2.0 * math.pi * i / segs
            a1 = 2.0 * math.pi * (i + 1) / segs
            c0, s0 = math.cos(a0), math.sin(a0)
            c1, s1 = math.cos(a1), math.sin(a1)
            b0 = (r_bot * c0, y0, r_bot * s0)
            b1 = (r_bot * c1, y0, r_bot * s1)
            t1 = (r_top * c1, y1, r_top * s1)
            t0 = (r_top * c0, y1, r_top * s0)
            self.add_quad(b0, t0, t1, b1)
            if capped:
                if r_top > 1e-5:
                    self.add_tri((0.0, y1, 0.0), t1, t0)
                if r_bot > 1e-5:
                    self.add_tri((0.0, y0, 0.0), b0, b1)

    def add_torus(self, major_r: float, minor_r: float, segs_u: int = 36, segs_v: int = 12,
                  tilt_x: float = 0.0, tilt_z: float = 0.0, offset: Vec3 = (0, 0, 0)) -> None:
        def pt(u: float, v: float) -> Vec3:
            cu, su = math.cos(u), math.sin(u)
            cv, sv = math.cos(v), math.sin(v)
            r = major_r + minor_r * cv
            p = (r * cu, minor_r * sv, r * su)
            if tilt_x:
                p = rot_x(p, tilt_x)
            if tilt_z:
                p = rot_z(p, tilt_z)
            return v_add(p, offset)

        for i in range(segs_u):
            u0 = 2.0 * math.pi * i / segs_u
            u1 = 2.0 * math.pi * (i + 1) / segs_u
            for j in range(segs_v):
                v0 = 2.0 * math.pi * j / segs_v
                v1 = 2.0 * math.pi * (j + 1) / segs_v
                self.add_quad(pt(u0, v0), pt(u1, v0), pt(u1, v1), pt(u0, v1))

    def add_octahedron(self, r: float, sy: float = 1.0, offset: Vec3 = (0, 0, 0)) -> None:
        top = v_add((0, r * sy, 0), offset)
        bot = v_add((0, -r * sy, 0), offset)
        ring = [
            v_add((r, 0, 0), offset),
            v_add((0, 0, r), offset),
            v_add((-r, 0, 0), offset),
            v_add((0, 0, -r), offset),
        ]
        for i in range(4):
            a = ring[i]
            b = ring[(i + 1) % 4]
            self.add_tri(top, b, a)
            self.add_tri(bot, a, b)

    def add_sphere(self, r: float, segs_u: int = 20, segs_v: int = 12, offset: Vec3 = (0, 0, 0), sy: float = 1.0) -> None:
        def pt(i: int, j: int) -> Vec3:
            phi = math.pi * j / segs_v
            theta = 2.0 * math.pi * i / segs_u
            x = r * math.sin(phi) * math.cos(theta)
            y = r * math.cos(phi) * sy
            z = r * math.sin(phi) * math.sin(theta)
            return v_add((x, y, z), offset)

        for j in range(segs_v):
            for i in range(segs_u):
                a = pt(i, j)
                b = pt(i + 1, j)
                c = pt(i + 1, j + 1)
                d = pt(i, j + 1)
                if j > 0:
                    self.add_tri(a, b, c)
                if j < segs_v - 1:
                    self.add_tri(a, c, d)


def write_glb(path: pathlib.Path, primitives: List[Tuple[str, MeshBuilder, dict]]) -> None:
    """Write a list of (name, MeshBuilder, pbr_material_dict) into one valid .glb."""
    bin_chunks = bytearray()
    buffer_views = []
    accessors = []
    materials = []
    meshes = []
    nodes = []

    def append_bytes(data: bytes, target: int) -> int:
        # 4-byte align
        while len(bin_chunks) % 4 != 0:
            bin_chunks.append(0)
        offset = len(bin_chunks)
        bin_chunks.extend(data)
        idx = len(buffer_views)
        buffer_views.append({
            "buffer": 0,
            "byteOffset": offset,
            "byteLength": len(data),
            "target": target,
        })
        return idx

    for idx, (name, mb, mat) in enumerate(primitives):
        pos_data = bytearray()
        mn = [1e9, 1e9, 1e9]
        mx = [-1e9, -1e9, -1e9]
        for x, y, z in mb.positions:
            pos_data.extend(struct.pack("<fff", x, y, z))
            mn[0], mx[0] = min(mn[0], x), max(mx[0], x)
            mn[1], mx[1] = min(mn[1], y), max(mx[1], y)
            mn[2], mx[2] = min(mn[2], z), max(mx[2], z)
        bv_pos = append_bytes(bytes(pos_data), 34962)  # ARRAY_BUFFER
        acc_pos = len(accessors)
        accessors.append({
            "bufferView": bv_pos,
            "componentType": 5126,  # FLOAT
            "count": len(mb.positions),
            "type": "VEC3",
            "min": mn,
            "max": mx,
        })

        norm_data = bytearray()
        for nx, ny, nz in mb.normals:
            norm_data.extend(struct.pack("<fff", nx, ny, nz))
        bv_norm = append_bytes(bytes(norm_data), 34962)
        acc_norm = len(accessors)
        accessors.append({
            "bufferView": bv_norm,
            "componentType": 5126,
            "count": len(mb.normals),
            "type": "VEC3",
        })

        use_u32 = len(mb.positions) > 65535
        idx_data = bytearray()
        fmt = "<I" if use_u32 else "<H"
        for i in mb.indices:
            idx_data.extend(struct.pack(fmt, i))
        bv_idx = append_bytes(bytes(idx_data), 34963)  # ELEMENT_ARRAY_BUFFER
        acc_idx = len(accessors)
        accessors.append({
            "bufferView": bv_idx,
            "componentType": 5125 if use_u32 else 5123,
            "count": len(mb.indices),
            "type": "SCALAR",
        })

        mat_idx = len(materials)
        materials.append({"name": f"{name}_mat", **mat})

        meshes.append({
            "name": name,
            "primitives": [{
                "attributes": {"POSITION": acc_pos, "NORMAL": acc_norm},
                "indices": acc_idx,
                "material": mat_idx,
            }],
        })
        nodes.append({"name": name, "mesh": idx})

    while len(bin_chunks) % 4 != 0:
        bin_chunks.append(0)

    gltf = {
        "asset": {"version": "2.0", "generator": "Nyx generate_glb_assets.py"},
        "scene": 0,
        "scenes": [{"nodes": list(range(len(nodes)))}],
        "nodes": nodes,
        "meshes": meshes,
        "materials": materials,
        "accessors": accessors,
        "bufferViews": buffer_views,
        "buffers": [{"byteLength": len(bin_chunks)}],
    }

    json_bytes = json.dumps(gltf, separators=(",", ":")).encode("utf-8")
    while len(json_bytes) % 4 != 0:
        json_bytes += b" "

    total_len = 12 + 8 + len(json_bytes) + 8 + len(bin_chunks)
    out = bytearray()
    out.extend(struct.pack("<III", 0x46546C67, 2, total_len))  # glTF v2 magic
    out.extend(struct.pack("<II", len(json_bytes), 0x4E4F534A))  # JSON chunk
    out.extend(json_bytes)
    out.extend(struct.pack("<II", len(bin_chunks), 0x004E4942))  # BIN chunk
    out.extend(bin_chunks)

    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(bytes(out))
    print(f"Wrote {path} ({len(out):,} bytes, {len(primitives)} meshes)")


def build_retro_deck() -> List[Tuple[str, MeshBuilder, dict]]:
    # Brass cassette reel with spokes, outer rim, steel hub teeth, glowing amber core
    rim = MeshBuilder()
    rim.add_torus(0.78, 0.10, segs_u=36, segs_v=12, tilt_x=90.0)
    rim.add_torus(0.42, 0.05, segs_u=28, segs_v=10, tilt_x=90.0)
    for k in range(3):
        ang = k * 120.0
        spoke = MeshBuilder()
        spoke.add_box(0.11, 0.62, 0.09, center=(0.0, 0.44, 0.0))
        spoke.transform(lambda p, a=ang: rot_z(p, a))
        rim.positions.extend(spoke.positions)
        rim.normals.extend(spoke.normals)
        base = len(rim.indices)
        rim.indices.extend(i + base for i in spoke.indices)

    body = MeshBuilder()
    body.add_cylinder(0.72, 0.72, 0.16, segs=32, y0=-0.08)
    body.transform(lambda p: rot_x(p, 90.0))

    teeth = MeshBuilder()
    for k in range(6):
        ang = k * 60.0
        t = MeshBuilder()
        t.add_box(0.08, 0.13, 0.24, center=(0.0, 0.25, 0.0))
        t.transform(lambda p, a=ang: rot_z(p, a))
        teeth.positions.extend(t.positions)
        teeth.normals.extend(t.normals)
        base = len(teeth.indices)
        teeth.indices.extend(i + base for i in t.indices)

    core = MeshBuilder()
    core.add_torus(0.19, 0.045, segs_u=24, segs_v=10, tilt_x=90.0)

    brass = {"pbrMetallicRoughness": {"baseColorFactor": [0.85, 0.62, 0.28, 1.0], "metallicFactor": 0.85, "roughnessFactor": 0.28}}
    slate = {"pbrMetallicRoughness": {"baseColorFactor": [0.16, 0.15, 0.14, 1.0], "metallicFactor": 0.35, "roughnessFactor": 0.55}}
    steel = {"pbrMetallicRoughness": {"baseColorFactor": [0.78, 0.80, 0.82, 1.0], "metallicFactor": 0.90, "roughnessFactor": 0.25}}
    amber = {
        "pbrMetallicRoughness": {"baseColorFactor": [1.0, 0.70, 0.22, 1.0], "metallicFactor": 0.1, "roughnessFactor": 0.3},
        "emissiveFactor": [1.0, 0.58, 0.12],
    }
    return [("reel_rim", rim, brass), ("tape_pack", body, slate), ("hub_teeth", teeth, steel), ("amber_core", core, amber)]


def build_holo_bloom() -> List[Tuple[str, MeshBuilder, dict]]:
    # 8-petal crystal lotus blossom with orbital halo ring and glowing core
    petals = MeshBuilder()
    for k in range(8):
        ang = k * 45.0
        p = MeshBuilder()
        p.add_octahedron(0.32, sy=1.75, offset=(0.0, 0.52, 0.0))
        p.transform(lambda v: (v[0] * 0.72, v[1], v[2] * 0.35))
        p.transform(lambda v: rot_x(v, 52.0))
        p.transform(lambda v, a=ang: rot_y(v, a))
        petals.positions.extend(p.positions)
        petals.normals.extend(p.normals)
        base = len(petals.indices)
        petals.indices.extend(i + base for i in p.indices)

    inner = MeshBuilder()
    for k in range(4):
        ang = k * 90.0 + 22.5
        p = MeshBuilder()
        p.add_octahedron(0.24, sy=1.55, offset=(0.0, 0.38, 0.0))
        p.transform(lambda v: (v[0] * 0.65, v[1], v[2] * 0.42))
        p.transform(lambda v: rot_x(v, 28.0))
        p.transform(lambda v, a=ang: rot_y(v, a))
        inner.positions.extend(p.positions)
        inner.normals.extend(p.normals)
        base = len(inner.indices)
        inner.indices.extend(i + base for i in p.indices)

    halo = MeshBuilder()
    halo.add_torus(0.95, 0.032, segs_u=44, segs_v=10, tilt_x=18.0, tilt_z=14.0)

    core = MeshBuilder()
    core.add_sphere(0.24, segs_u=20, segs_v=12)

    crystal_cyan = {
        "pbrMetallicRoughness": {"baseColorFactor": [0.36, 0.88, 0.96, 1.0], "metallicFactor": 0.4, "roughnessFactor": 0.14},
        "emissiveFactor": [0.10, 0.38, 0.50],
    }
    crystal_violet = {
        "pbrMetallicRoughness": {"baseColorFactor": [0.74, 0.48, 1.0, 1.0], "metallicFactor": 0.45, "roughnessFactor": 0.18},
        "emissiveFactor": [0.32, 0.14, 0.55],
    }
    ring_mat = {
        "pbrMetallicRoughness": {"baseColorFactor": [0.82, 0.95, 1.0, 1.0], "metallicFactor": 0.9, "roughnessFactor": 0.12},
        "emissiveFactor": [0.22, 0.62, 0.78],
    }
    core_mat = {
        "pbrMetallicRoughness": {"baseColorFactor": [1.0, 0.85, 1.0, 1.0], "metallicFactor": 0.1, "roughnessFactor": 0.1},
        "emissiveFactor": [0.85, 0.55, 1.0],
    }
    return [("outer_petals", petals, crystal_cyan), ("inner_petals", inner, crystal_violet), ("halo_ring", halo, ring_mat), ("bloom_core", core, core_mat)]


def build_ecosystem() -> List[Tuple[str, MeshBuilder, dict]]:
    # Chrome-violet aether relic with twin gyroscopic rings and floating shards
    gem = MeshBuilder()
    gem.add_octahedron(0.46, sy=1.45)

    rings = MeshBuilder()
    rings.add_torus(0.76, 0.045, segs_u=40, segs_v=10, tilt_x=28.0, tilt_z=20.0)
    rings.add_torus(0.92, 0.032, segs_u=44, segs_v=10, tilt_x=-58.0, tilt_z=12.0)

    shards = MeshBuilder()
    for k in range(6):
        ang = k * 60.0
        r = 0.82
        y = 0.25 if k % 2 == 0 else -0.25
        off = (r * math.cos(math.radians(ang)), y, r * math.sin(math.radians(ang)))
        shards.add_octahedron(0.11, sy=1.6, offset=off)

    chrome = {"pbrMetallicRoughness": {"baseColorFactor": [0.76, 0.68, 0.96, 1.0], "metallicFactor": 0.92, "roughnessFactor": 0.15}}
    violet_glow = {
        "pbrMetallicRoughness": {"baseColorFactor": [0.58, 0.34, 0.98, 1.0], "metallicFactor": 0.55, "roughnessFactor": 0.22},
        "emissiveFactor": [0.35, 0.14, 0.72],
    }
    teal_shard = {
        "pbrMetallicRoughness": {"baseColorFactor": [0.36, 0.92, 0.86, 1.0], "metallicFactor": 0.4, "roughnessFactor": 0.18},
        "emissiveFactor": [0.14, 0.55, 0.52],
    }
    return [("relic_gem", gem, violet_glow), ("gyro_rings", rings, chrome), ("aether_shards", shards, teal_shard)]


def build_starship() -> List[Tuple[str, MeshBuilder, dict]]:
    # Sideways retro rocket / starfarer hull with nose, fins, canopy, glowing engine
    hull = MeshBuilder()
    hull.add_cylinder(0.30, 0.30, 0.92, segs=24, y0=-0.42)
    hull.add_cylinder(0.30, 0.02, 0.58, segs=24, y0=0.50)
    hull.transform(lambda p: rot_z(p, -90.0))

    fins = MeshBuilder()
    for k in range(4):
        ang = k * 90.0
        f = MeshBuilder()
        f.add_box(0.42, 0.34, 0.06, center=(-0.34, 0.36, 0.0))
        f.transform(lambda v, a=ang: rot_x(v, a))
        fins.positions.extend(f.positions)
        fins.normals.extend(f.normals)
        base = len(fins.indices)
        fins.indices.extend(i + base for i in f.indices)

    canopy = MeshBuilder()
    canopy.add_sphere(0.18, segs_u=18, segs_v=10, offset=(0.24, 0.22, 0.0), sy=0.72)

    engine = MeshBuilder()
    engine.add_cylinder(0.24, 0.18, 0.22, segs=20, y0=-0.62)
    engine.transform(lambda p: rot_z(p, -90.0))

    steel = {"pbrMetallicRoughness": {"baseColorFactor": [0.76, 0.80, 0.86, 1.0], "metallicFactor": 0.88, "roughnessFactor": 0.24}}
    orange = {"pbrMetallicRoughness": {"baseColorFactor": [0.96, 0.44, 0.14, 1.0], "metallicFactor": 0.25, "roughnessFactor": 0.35}}
    glass = {
        "pbrMetallicRoughness": {"baseColorFactor": [0.35, 0.88, 1.0, 1.0], "metallicFactor": 0.2, "roughnessFactor": 0.08},
        "emissiveFactor": [0.16, 0.52, 0.72],
    }
    thruster = {
        "pbrMetallicRoughness": {"baseColorFactor": [1.0, 0.62, 0.18, 1.0], "metallicFactor": 0.4, "roughnessFactor": 0.2},
        "emissiveFactor": [1.0, 0.45, 0.10],
    }
    return [("hull", hull, steel), ("fins", fins, orange), ("canopy", canopy, glass), ("engine_bell", engine, thruster)]


def build_samurai() -> List[Tuple[str, MeshBuilder, dict]]:
    # Cyberpunk 2077 / Samurai electric guitar + floating oni-crest rings
    body = MeshBuilder()
    body.add_octahedron(0.46, sy=1.1, offset=(-0.18, 0.0, 0.0))
    body.transform(lambda p: (p[0] * 1.15, p[1] * 0.72, p[2] * 0.24))
    neck = MeshBuilder()
    neck.add_box(1.12, 0.14, 0.09, center=(0.42, 0.0, 0.0))
    head = MeshBuilder()
    head.add_box(0.32, 0.22, 0.10, center=(1.04, 0.04, 0.0))
    head.transform(lambda p: rot_z(p, 10.0))
    for mb in (neck, head):
        body.positions.extend(mb.positions)
        body.normals.extend(mb.normals)
        base = len(body.indices)
        body.indices.extend(i + base for i in mb.indices)

    horns = MeshBuilder()
    upper = MeshBuilder()
    upper.add_box(0.56, 0.20, 0.13, center=(0.06, 0.30, 0.0))
    upper.transform(lambda p: rot_z(p, 24.0))
    lower = MeshBuilder()
    lower.add_box(0.44, 0.18, 0.13, center=(-0.02, -0.28, 0.0))
    lower.transform(lambda p: rot_z(p, -28.0))
    for mb in (upper, lower):
        horns.positions.extend(mb.positions)
        horns.normals.extend(mb.normals)
        base = len(horns.indices)
        horns.indices.extend(i + base for i in mb.indices)

    ring = MeshBuilder()
    ring.add_torus(0.78, 0.036, segs_u=44, segs_v=10, tilt_x=26.0, tilt_z=12.0)

    pickups = MeshBuilder()
    pickups.add_box(0.11, 0.34, 0.18, center=(-0.12, 0.0, 0.06))
    pickups.add_box(0.11, 0.34, 0.18, center=(-0.34, 0.0, 0.06))

    obsidian = {"pbrMetallicRoughness": {"baseColorFactor": [0.10, 0.10, 0.13, 1.0], "metallicFactor": 0.78, "roughnessFactor": 0.24}}
    crimson = {
        "pbrMetallicRoughness": {"baseColorFactor": [0.96, 0.12, 0.24, 1.0], "metallicFactor": 0.52, "roughnessFactor": 0.20},
        "emissiveFactor": [0.85, 0.06, 0.14],
    }
    cyber_yellow = {
        "pbrMetallicRoughness": {"baseColorFactor": [0.99, 0.90, 0.08, 1.0], "metallicFactor": 0.35, "roughnessFactor": 0.18},
        "emissiveFactor": [0.90, 0.76, 0.04],
    }
    chrome = {"pbrMetallicRoughness": {"baseColorFactor": [0.86, 0.88, 0.92, 1.0], "metallicFactor": 0.95, "roughnessFactor": 0.16}}
    return [("axe_body", body, obsidian), ("axe_horns", horns, crimson), ("cyber_halo", ring, cyber_yellow), ("pickups", pickups, chrome)]


def main() -> None:
    root = pathlib.Path(__file__).resolve().parent.parent / "themes"
    write_glb(root / "retro-deck" / "assets" / "deck_reel.glb", build_retro_deck())
    write_glb(root / "holo-bloom" / "assets" / "crystal_bloom.glb", build_holo_bloom())
    write_glb(root / "ecosystem" / "assets" / "aether_relic.glb", build_ecosystem())
    write_glb(root / "starship" / "assets" / "starfarer_core.glb", build_starship())
    write_glb(root / "samurai" / "assets" / "samurai_axe.glb", build_samurai())


if __name__ == "__main__":
    main()
