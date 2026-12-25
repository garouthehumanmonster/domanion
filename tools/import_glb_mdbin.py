#!/usr/bin/env python3
"""DOMINION 2026 — glTF 2.0 (.glb) -> models_2026.mdbin importer/inspector.

Replaces any model slot inside an existing MD26 (.mdbin) file with a real
sculpted .glb mesh while preserving all untouched models, hardpoints, and
exact XXH64 integrity. Zero extra dependencies beyond Python stdlib + numpy.

Usage:
  python tools/import_glb_mdbin.py --list
  python tools/import_glb_mdbin.py --verify assets/compiled/models/models_2026.mdbin
  python tools/import_glb_mdbin.py --mdbin assets/compiled/models/models_2026.mdbin \
      --slot bldg_city_center --glb path/to/roman_hall.glb --trim 10 --target-height 14.0
"""

from __future__ import annotations

import argparse
import json
import math
import struct
import sys
from pathlib import Path
from typing import List, Tuple

import numpy as np

MD26_MAGIC = 0x36324D44
MD26_VERSION = 1
SECTION_COUNT = 5
HEADER_SIZE = 64
TABLE_END = 192
FRAMES_PER_MODEL = 44
VAT_COLS = 48
MODEL_REC_FMT = "<Q3i3i3I3I3I3HHIHHHBBiI"
VERTEX_REC_FMT = "<fffhhHHBBH"
SECTION_FMT = "<IIII"

PRIME64_1 = 0x9E3779B185EBCA87
PRIME64_2 = 0xC2B2AE3D27D4EB4F
PRIME64_3 = 0x165667B19E3779F9
PRIME64_4 = 0x85EBCA77C2B2AE63
PRIME64_5 = 0x27D4EB2F165667C5
MASK64 = 0xFFFFFFFFFFFFFFFF


def _rotl64(x: int, r: int) -> int:
    return ((x << r) | (x >> (64 - r))) & MASK64


def _round64(acc: int, val: int) -> int:
    acc = (acc + val * PRIME64_2) & MASK64
    acc = _rotl64(acc, 31)
    return (acc * PRIME64_1) & MASK64


def _merge_round64(acc: int, val: int) -> int:
    val = _round64(0, val)
    acc ^= val
    return (acc * PRIME64_1 + PRIME64_4) & MASK64


def xxh64(data: bytes, seed: int = 0) -> int:
    n = len(data)
    p = 0
    if n >= 32:
        v1 = (seed + PRIME64_1 + PRIME64_2) & MASK64
        v2 = (seed + PRIME64_2) & MASK64
        v3 = seed & MASK64
        v4 = (seed - PRIME64_1) & MASK64
        limit = n - 32
        while p <= limit:
            k1, k2, k3, k4 = struct.unpack_from("<4Q", data, p)
            v1 = _round64(v1, k1)
            v2 = _round64(v2, k2)
            v3 = _round64(v3, k3)
            v4 = _round64(v4, k4)
            p += 32
        h = (_rotl64(v1, 1) + _rotl64(v2, 7) + _rotl64(v3, 12) + _rotl64(v4, 18)) & MASK64
        h = _merge_round64(h, v1)
        h = _merge_round64(h, v2)
        h = _merge_round64(h, v3)
        h = _merge_round64(h, v4)
    else:
        h = (seed + PRIME64_5) & MASK64

    h = (h + n) & MASK64
    while p + 8 <= n:
        k1 = _round64(0, struct.unpack_from("<Q", data, p)[0])
        h ^= k1
        h = (_rotl64(h, 27) * PRIME64_1 + PRIME64_4) & MASK64
        p += 8
    while p + 4 <= n:
        h ^= (struct.unpack_from("<I", data, p)[0] * PRIME64_1) & MASK64
        h = (_rotl64(h, 23) * PRIME64_2 + PRIME64_3) & MASK64
        p += 4
    while p < n:
        h ^= (data[p] * PRIME64_5) & MASK64
        h = (_rotl64(h, 11) * PRIME64_1) & MASK64
        p += 1

    h ^= h >> 33
    h = (h * PRIME64_2) & MASK64
    h ^= h >> 29
    h = (h * PRIME64_3) & MASK64
    h ^= h >> 32
    return h


def fnv1a64(name: str) -> int:
    h = 0xCBF29CE484222325
    for b in name.encode("utf-8"):
        h ^= b
        h = (h * 0x100000001B3) & MASK64
    return h


def encode_oct(nx: float, ny: float, nz: float) -> Tuple[int, int]:
    denom = abs(nx) + abs(ny) + abs(nz)
    if denom < 1e-8:
        return 0, 32767
    px, py, pz = nx / denom, ny / denom, nz / denom
    if pz < 0.0:
        sx = 1.0 if px >= 0.0 else -1.0
        sy = 1.0 if py >= 0.0 else -1.0
        px, py = (1.0 - abs(py)) * sx, (1.0 - abs(px)) * sy
    ix = max(-32767, min(32767, int(round(px * 32767.0))))
    iy = max(-32767, min(32767, int(round(py * 32767.0))))
    return ix, iy


def align64(buf: bytearray) -> int:
    rem = len(buf) & 63
    if rem:
        buf.extend(b"\x00" * (64 - rem))
    return len(buf)


def load_mdbin(path: Path):
    raw = path.read_bytes()
    hdr = struct.unpack_from("<IIIIQIIIIIII12s", raw, 0)
    magic, ver, total, sec_cnt, stored_hash, m_cnt, v_cnt, i_cnt, hp_cnt, vat_rows, vat_cols, fpm, _ = hdr
    if magic != MD26_MAGIC or ver != MD26_VERSION or total != len(raw) or sec_cnt != SECTION_COUNT:
        raise ValueError(f"Invalid MD26 header in {path}")
    calc_hash = xxh64(raw[HEADER_SIZE:], 0)
    if calc_hash != stored_hash:
        raise ValueError(f"XXH64 mismatch in {path}: stored={stored_hash:#x} calc={calc_hash:#x}")
    secs = [struct.unpack_from(SECTION_FMT, raw, HEADER_SIZE + i * 16) for i in range(SECTION_COUNT)]
    models = [list(struct.unpack_from(MODEL_REC_FMT, raw, secs[0][1] + i * 96)) for i in range(m_cnt)]
    verts = bytearray(raw[secs[1][1]:secs[1][1] + secs[1][2]])
    inds = bytearray(raw[secs[2][1]:secs[2][1] + secs[2][2]])
    hps = bytearray(raw[secs[3][1]:secs[3][1] + secs[3][2]])
    vats = bytearray(raw[secs[4][1]:secs[4][1] + secs[4][2]])
    return {
        "models": models,
        "verts": verts,
        "inds": inds,
        "hps": hps,
        "vats": vats,
        "model_count": m_cnt,
        "vertex_count": v_cnt,
        "index_count": i_cnt,
        "hardpoint_count": hp_cnt,
        "vat_rows": vat_rows,
    }


def clamp_model_hardpoints(state, rec) -> None:
    """Keep existing hardpoints inside the replaced mesh's updated [bmin, bmax]."""
    hp_first, hp_count = rec[21], rec[22]
    max_part = max(0, rec[19] - 1)
    bmin_x, bmin_y, bmin_z = rec[1], rec[2], rec[3]
    bmax_x, bmax_y, bmax_z = rec[4], rec[5], rec[6]
    for h in range(hp_first, hp_first + hp_count):
        off = h * 16
        kind, part, resv, hx, hy, hz = struct.unpack_from("<BBHiii", state["hps"], off)
        part = min(part, max_part)
        hx = max(bmin_x, min(bmax_x, hx))
        hy = max(bmin_y, min(bmax_y, hy))
        hz = max(bmin_z, min(bmax_z, hz))
        struct.pack_into("<BBHiii", state["hps"], off, kind, part, resv, hx, hy, hz)


def compact_mdbin(state) -> None:
    """Drop unreferenced vertex/index slices left behind by replaced model slots."""
    old_v = state["verts"]
    old_i = state["inds"]
    new_v = bytearray()
    new_i = bytearray()
    for rec in state["models"]:
        seen_v: dict[tuple[int, int], int] = {}
        seen_i: dict[tuple[int, int], int] = {}
        for lod in range(3):
            vb, vc = rec[7 + lod], rec[16 + lod]
            ib, ic = rec[10 + lod], rec[13 + lod]
            vk = (vb, vc)
            if vk not in seen_v:
                seen_v[vk] = len(new_v) // 24
                new_v.extend(old_v[vb * 24:(vb + vc) * 24])
            ik = (ib, ic)
            if ik not in seen_i:
                seen_i[ik] = len(new_i) // 2
                new_i.extend(old_i[ib * 2:(ib + ic) * 2])
            rec[7 + lod] = seen_v[vk]
            rec[10 + lod] = seen_i[ik]
    state["verts"] = new_v
    state["inds"] = new_i


def save_mdbin(state, out_path: Path) -> int:
    compact_mdbin(state)
    buf = bytearray(TABLE_END)
    m_cnt = len(state["models"])
    v_cnt = len(state["verts"]) // 24
    i_cnt = len(state["inds"]) // 2
    hp_cnt = len(state["hps"]) // 16
    vat_rows = m_cnt * FRAMES_PER_MODEL

    s0_off = align64(buf)
    for rec in state["models"]:
        buf.extend(struct.pack(MODEL_REC_FMT, *rec))
    s0_sz = m_cnt * 96

    s1_off = align64(buf)
    buf.extend(state["verts"])
    s1_sz = v_cnt * 24

    s2_off = align64(buf)
    buf.extend(state["inds"])
    s2_sz = i_cnt * 2

    s3_off = align64(buf)
    buf.extend(state["hps"])
    s3_sz = hp_cnt * 16

    s4_off = align64(buf)
    buf.extend(state["vats"])
    s4_sz = vat_rows * VAT_COLS * 8

    secs = [
        (1, s0_off, s0_sz, m_cnt),
        (2, s1_off, s1_sz, v_cnt),
        (3, s2_off, s2_sz, i_cnt),
        (4, s3_off, s3_sz, hp_cnt),
        (5, s4_off, s4_sz, vat_rows),
    ]
    for idx, sec in enumerate(secs):
        struct.pack_into(SECTION_FMT, buf, HEADER_SIZE + idx * 16, *sec)

    digest = xxh64(bytes(buf[HEADER_SIZE:]), 0)
    struct.pack_into(
        "<IIIIQIIIIIII12s",
        buf,
        0,
        MD26_MAGIC,
        MD26_VERSION,
        len(buf),
        SECTION_COUNT,
        digest,
        m_cnt,
        v_cnt,
        i_cnt,
        hp_cnt,
        vat_rows,
        VAT_COLS,
        FRAMES_PER_MODEL,
        b"\x00" * 12,
    )
    out_path.write_bytes(buf)
    return digest


def _read_accessor(gltf: dict, bin_blob: bytes, acc_idx: int) -> np.ndarray:
    acc = gltf["accessors"][acc_idx]
    bv = gltf["bufferViews"][acc["bufferView"]]
    comp_map = {
        5120: np.int8,
        5121: np.uint8,
        5122: np.int16,
        5123: np.uint16,
        5125: np.uint32,
        5126: np.float32,
    }
    count_map = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}
    dt = np.dtype(comp_map[acc["componentType"]])
    nc = count_map[acc["type"]]
    offset = bv.get("byteOffset", 0) + acc.get("byteOffset", 0)
    stride = bv.get("byteStride", dt.itemsize * nc)
    count = acc["count"]
    if stride == dt.itemsize * nc:
        arr = np.frombuffer(bin_blob, dtype=dt, count=count * nc, offset=offset).reshape(count, nc)
        return arr.astype(np.float32 if dt == np.float32 else np.int64, copy=True)
    out = np.empty((count, nc), dtype=np.float32 if dt == np.float32 else np.int64)
    for i in range(count):
        out[i] = np.frombuffer(bin_blob, dtype=dt, count=nc, offset=offset + i * stride)
    return out


def _linear_to_srgb(c: float) -> float:
    c = max(0.0, min(1.0, c))
    return 12.92 * c if c <= 0.0031308 else 1.055 * (c ** (1.0 / 2.4)) - 0.055


def _pick_trim_for_material(mat_name: str, bcf: Tuple[float, float, float], trims: list, fallback_id: int) -> int:
    name = mat_name.lower()
    if "wheat" in name:
        return 29  # gold
    if "gold" in name or "yellow" in name:
        return 29  # gold
    if "skin" in name:
        return 11  # skin
    if "boot" in name or "leather" in name or "hoof" in name or "hooves" in name or "muzzle" in name:
        return 10  # leather
    if "wood_light" in name:
        return 12  # wood_planks
    if "wood" in name or "bark" in name or "trunk" in name:
        return 13 if fallback_id == 27 else 12  # wood_log / wood_planks
    if "water" in name or "pool" in name:
        return 19  # glass_window blue water pool
    if "green" in name or "leaf" in name or "foliage" in name or "grass" in name:
        return 26 if fallback_id == 27 else 28  # rich leaf on trees, brighter grass/cypress on buildings
    if "stone_light" in name or "white" in name:
        return 15  # stone_smooth
    if "stone" in name or "rock" in name:
        return 14  # stone_block
    if "armor" in name or "metal" in name:
        return 1  # steel_worn
    if "red" in name or "roof" in name or "main" in name:
        if "horse" in name or bcf[0] < 0.30 and bcf[1] < 0.16:
            return 10  # leather / chestnut brown
        return 20  # roof_tile
    if "black" in name or "hair" in name:
        return 9  # cloth_dark
    sr = _linear_to_srgb(bcf[0]) * 255.0
    sg = _linear_to_srgb(bcf[1]) * 255.0
    sb = _linear_to_srgb(bcf[2]) * 255.0
    best_id, best_d = fallback_id, 1e18
    for t in trims:
        tr, tg, tb = t["preview_rgb"]
        d = (sr - tr) ** 2 + (sg - tg) ** 2 + (sb - tb) ** 2
        if d < best_d:
            best_d, best_id = d, t["id"]
    return best_id


def _quat_to_mat4(q) -> np.ndarray:
    x, y, z, w = q
    xx, yy, zz = x * x, y * y, z * z
    xy, xz, yz = x * y, x * z, y * z
    wx, wy, wz = w * x, w * y, w * z
    return np.array([
        [1 - 2 * (yy + zz), 2 * (xy - wz),     2 * (xz + wy),     0.0],
        [2 * (xy + wz),     1 - 2 * (xx + zz), 2 * (yz - wx),     0.0],
        [2 * (xz - wy),     2 * (yz + wx),     1 - 2 * (xx + yy), 0.0],
        [0.0,               0.0,               0.0,               1.0],
    ], dtype=np.float32)


def _node_local_mat4(node: dict) -> np.ndarray:
    if "matrix" in node:
        return np.array(node["matrix"], dtype=np.float32).reshape(4, 4).T
    t = node.get("translation", [0.0, 0.0, 0.0])
    r = node.get("rotation", [0.0, 0.0, 0.0, 1.0])
    s = node.get("scale", [1.0, 1.0, 1.0])
    M = _quat_to_mat4(r)
    M[:, 0] *= s[0]
    M[:, 1] *= s[1]
    M[:, 2] *= s[2]
    M[0, 3], M[1, 3], M[2, 3] = t[0], t[1], t[2]
    return M


def parse_glb(glb_path: Path, trims_json: Path, fallback_trim: int = 0) -> Tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
    data = glb_path.read_bytes()
    if len(data) < 20:
        raise ValueError(f"GLB too small: {glb_path}")
    magic, version, total = struct.unpack_from("<III", data, 0)
    if magic != 0x46546C67 or version != 2 or total > len(data):
        raise ValueError(f"Not a valid glTF 2.0 binary (.glb): {glb_path}")

    p = 12
    gltf_json = None
    bin_blob = b""
    while p + 8 <= total:
        clen, ctype = struct.unpack_from("<II", data, p)
        p += 8
        chunk = data[p:p + clen]
        p += clen
        if ctype == 0x4E4F534A:
            gltf_json = json.loads(chunk.decode("utf-8"))
        elif ctype == 0x004E4942:
            bin_blob = chunk

    if gltf_json is None:
        raise ValueError("GLB missing JSON chunk")

    trims = json.loads(trims_json.read_text(encoding="utf-8"))
    materials = gltf_json.get("materials", [])
    nodes = gltf_json.get("nodes", [])
    meshes = gltf_json.get("meshes", [])

    # Build world transforms for all scene graph nodes
    world_mats: dict[int, np.ndarray] = {}
    def walk(ni: int, parent: np.ndarray):
        wm = parent @ _node_local_mat4(nodes[ni])
        world_mats[ni] = wm
        for ch in nodes[ni].get("children", []):
            walk(ch, wm)

    scenes = gltf_json.get("scenes", [])
    if scenes:
        roots = scenes[gltf_json.get("scene", 0)].get("nodes", [])
        for r in roots:
            walk(r, np.eye(4, dtype=np.float32))
    else:
        for i in range(len(nodes)):
            if i not in world_mats:
                walk(i, np.eye(4, dtype=np.float32))

    # Map each mesh to its first referencing node's world matrix (identity if skinned)
    mesh_insts: List[Tuple[int, np.ndarray]] = []
    for ni, node in enumerate(nodes):
        if "mesh" in node:
            wm = world_mats.get(ni, np.eye(4, dtype=np.float32))
            mesh_insts.append((node["mesh"], wm))
    if not mesh_insts:
        mesh_insts = [(mi, np.eye(4, dtype=np.float32)) for mi in range(len(meshes))]

    all_pos: List[np.ndarray] = []
    all_nrm: List[np.ndarray] = []
    all_uv: List[np.ndarray] = []
    all_trim: List[np.ndarray] = []
    all_idx: List[np.ndarray] = []
    v_off = 0

    for mi, wm in mesh_insts:
        mesh = meshes[mi]
        R = wm[:3, :3]
        t = wm[:3, 3]
        # Normal matrix = inverse-transpose of upper 3x3
        try:
            nmat = np.linalg.inv(R).T.astype(np.float32)
        except np.linalg.LinAlgError:
            nmat = R
        for prim in mesh.get("primitives", []):
            attrs = prim.get("attributes", {})
            if "POSITION" not in attrs:
                continue
            pos = _read_accessor(gltf_json, bin_blob, attrs["POSITION"]).astype(np.float32)
            pos = (pos @ R.T) + t
            n = pos.shape[0]
            if "NORMAL" in attrs:
                nrm = _read_accessor(gltf_json, bin_blob, attrs["NORMAL"]).astype(np.float32)
                nrm = nrm @ nmat.T
                nl = np.linalg.norm(nrm, axis=1, keepdims=True)
                nrm = np.where(nl > 1e-8, nrm / np.maximum(nl, 1e-8), np.array([[0.0, 1.0, 0.0]], dtype=np.float32))
            else:
                nrm = np.tile(np.array([[0.0, 1.0, 0.0]], dtype=np.float32), (n, 1))
            if "TEXCOORD_0" in attrs:
                uv = _read_accessor(gltf_json, bin_blob, attrs["TEXCOORD_0"]).astype(np.float32)
                if np.ptp(uv) < 1e-4:
                    uv = np.stack([(pos[:, 0] + pos[:, 2]) * 0.25, pos[:, 1] * 0.25], axis=1).astype(np.float32)
            else:
                uv = np.stack([(pos[:, 0] + pos[:, 2]) * 0.25, pos[:, 1] * 0.25], axis=1).astype(np.float32)
            if "indices" in prim:
                idx = _read_accessor(gltf_json, bin_blob, prim["indices"]).reshape(-1).astype(np.uint32)
            else:
                idx = np.arange(n, dtype=np.uint32)
            if len(idx) % 3 != 0:
                idx = idx[: (len(idx) // 3) * 3]
            mat_idx = prim.get("material", None)
            if mat_idx is not None and 0 <= mat_idx < len(materials):
                mt = materials[mat_idx]
                bcf = tuple(mt.get("pbrMetallicRoughness", {}).get("baseColorFactor", [0.6, 0.6, 0.6, 1.0])[:3])
                tid = _pick_trim_for_material(mt.get("name", ""), bcf, trims, fallback_trim)
            else:
                tid = fallback_trim
            all_pos.append(pos)
            all_nrm.append(nrm)
            all_uv.append(uv)
            all_trim.append(np.full(n, tid, dtype=np.uint8))
            all_idx.append(idx + v_off)
            v_off += n

    if not all_pos:
        raise ValueError(f"No triangle geometry found in {glb_path}")
    return np.vstack(all_pos), np.vstack(all_nrm), np.vstack(all_uv), np.concatenate(all_idx), np.concatenate(all_trim)


def decimate_mesh_grid(
    pos: np.ndarray,
    nrm: np.ndarray,
    uv: np.ndarray,
    idx: np.ndarray,
    trim_ids: np.ndarray,
    part_ids: np.ndarray,
    cell_frac: float,
) -> Tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
    """Part/trim-preserving vertex-clustering grid decimator (pure NumPy)."""
    pmin = pos.min(axis=0)
    pmax = pos.max(axis=0)
    diag = float(np.linalg.norm(pmax - pmin))
    cell = max(diag * cell_frac, 1e-4)
    q = np.floor((pos - pmin) / cell).astype(np.int64)
    keys = np.empty((len(pos), 5), dtype=np.int64)
    keys[:, 0] = part_ids
    keys[:, 1] = trim_ids
    keys[:, 2:] = q
    _, inv = np.unique(keys, axis=0, return_inverse=True)
    m = int(inv.max()) + 1

    cnt = np.bincount(inv, minlength=m).astype(np.float32)
    inv_cnt = 1.0 / np.maximum(cnt, 1.0)
    d_pos = np.column_stack([np.bincount(inv, weights=pos[:, k], minlength=m) * inv_cnt for k in range(3)]).astype(np.float32)
    d_uv = np.column_stack([np.bincount(inv, weights=uv[:, k], minlength=m) * inv_cnt for k in range(2)]).astype(np.float32)
    d_nrm = np.column_stack([np.bincount(inv, weights=nrm[:, k], minlength=m) for k in range(3)]).astype(np.float32)
    nl = np.linalg.norm(d_nrm, axis=1, keepdims=True)
    d_nrm = np.where(nl > 1e-8, d_nrm / np.maximum(nl, 1e-8), np.array([[0.0, 1.0, 0.0]], dtype=np.float32))
    first = np.empty(m, dtype=np.int64)
    first[inv] = np.arange(len(pos), dtype=np.int64)
    d_trim = trim_ids[first].astype(np.uint8)
    d_part = part_ids[first].astype(np.uint16)

    tri = inv[idx.reshape(-1, 3)]
    valid = (tri[:, 0] != tri[:, 1]) & (tri[:, 1] != tri[:, 2]) & (tri[:, 0] != tri[:, 2])
    tri = tri[valid]
    if len(tri) == 0:
        return pos, nrm, uv, idx, trim_ids, part_ids

    used, tri_inv = np.unique(tri, return_inverse=True)
    return (
        d_pos[used],
        d_nrm[used],
        d_uv[used],
        tri_inv.reshape(-1).astype(np.uint32),
        d_trim[used],
        d_part[used],
    )


def build_lod_chain(
    pos: np.ndarray,
    nrm: np.ndarray,
    uv: np.ndarray,
    idx: np.ndarray,
    trim_ids: np.ndarray,
    part_ids: np.ndarray,
):
    """Build 3 LOD levels enforcing tri_count[0] >= tri_count[1] >= tri_count[2] > 0."""
    lod0 = (pos, nrm, uv, idx, trim_ids, part_ids)
    t0 = len(idx) // 3
    if t0 > 250:
        c1 = decimate_mesh_grid(pos, nrm, uv, idx, trim_ids, part_ids, 0.042)
        t1 = len(c1[3]) // 3
        lod1 = c1 if (24 <= t1 < t0) else lod0
    else:
        lod1 = lod0
    t1 = len(lod1[3]) // 3
    if t1 > 24:
        c2 = decimate_mesh_grid(pos, nrm, uv, idx, trim_ids, part_ids, 0.105)
        t2 = len(c2[3]) // 3
        if not (24 <= t2 < t1):
            c2b = decimate_mesh_grid(pos, nrm, uv, idx, trim_ids, part_ids, 0.075)
            t2b = len(c2b[3]) // 3
            lod2 = c2b if (24 <= t2b < t1) else lod1
        else:
            lod2 = c2
    else:
        lod2 = lod1
    return [lod0, lod1, lod2]


def pack_md26_geometry(
    state,
    pos: np.ndarray,
    nrm: np.ndarray,
    uv: np.ndarray,
    idx: np.ndarray,
    trim_ids: np.ndarray,
    part_ids: np.ndarray,
    trim_rects: dict,
    force_trim: int | None = None,
) -> Tuple[int, int, int, int]:
    """Append one LOD slice to state['verts']/state['inds'] and return (v_base, i_base, i_cnt, v_cnt)."""
    uv_mod = np.mod(uv, 1.0)
    new_verts = bytearray()
    for i in range(len(pos)):
        tid = int(force_trim if force_trim is not None else trim_ids[i])
        u0, v0, u1, v1 = trim_rects.get(tid, trim_rects[0])
        iu = max(0, min(65535, int(round((u0 + float(uv_mod[i, 0]) * (u1 - u0)) * 65535.0))))
        iv = max(0, min(65535, int(round((v0 + float(uv_mod[i, 1]) * (v1 - v0)) * 65535.0))))
        ox, oy = encode_oct(float(nrm[i, 0]), float(nrm[i, 1]), float(nrm[i, 2]))
        new_verts.extend(
            struct.pack(
                VERTEX_REC_FMT,
                float(pos[i, 0]), float(pos[i, 1]), float(pos[i, 2]),
                ox, oy, iu, iv, tid & 0xFF, 0, int(part_ids[i]),
            )
        )
    new_inds = struct.pack(f"<{len(idx)}H", *[int(k) for k in idx])
    v_base = len(state["verts"]) // 24
    i_base = len(state["inds"]) // 2
    state["verts"].extend(new_verts)
    state["inds"].extend(new_inds)
    return v_base, i_base, len(idx), len(pos)


def replace_model_slot(
    state,
    slot_name: str,
    pos: np.ndarray,
    nrm: np.ndarray,
    uv: np.ndarray,
    idx: np.ndarray,
    trim_ids: np.ndarray,
    trims_json: Path,
    target_height: float | None,
    scale_override: float,
    force_trim: int | None = None,
):
    target_hash = fnv1a64(slot_name)
    m_idx = next((i for i, r in enumerate(state["models"]) if r[0] == target_hash), -1)
    if m_idx < 0:
        raise ValueError(f"Model slot '{slot_name}' (hash {target_hash:#x}) not found in mdbin")
    if len(pos) > 65535:
        raise ValueError(f"Mesh has {len(pos)} vertices (> u16 limit 65535); decimate before import")

    # Center XZ, anchor min Y = 0, scale cleanly
    pmin = pos.min(axis=0)
    pmax = pos.max(axis=0)
    cx = float((pmin[0] + pmax[0]) * 0.5)
    cz = float((pmin[2] + pmax[2]) * 0.5)
    pos = pos.copy()
    pos[:, 0] -= cx
    pos[:, 1] -= float(pmin[1])
    pos[:, 2] -= cz

    scale = scale_override
    if target_height is not None:
        h = float(max(pmax[1] - pmin[1], 1e-4))
        scale *= target_height / h
    pos *= scale

    # Remap UVs per-vertex into each material's trim atlas cell (2048x2048 trim sheet)
    trims = json.loads(trims_json.read_text(encoding="utf-8"))
    trim_rects = {t["id"]: [c / 2048.0 for c in t["px"]] for t in trims}
    part_ids = np.zeros(len(pos), dtype=np.uint16)
    lods = build_lod_chain(pos, nrm, uv, idx, trim_ids, part_ids)

    rec = state["models"][m_idx]
    vat_row_base = rec[20]
    id_row0 = struct.pack("<4e", 1.0, 0.0, 0.0, 0.0)
    id_row1 = struct.pack("<4e", 0.0, 1.0, 0.0, 0.0)
    id_row2 = struct.pack("<4e", 0.0, 0.0, 1.0, 0.0)
    for r in range(vat_row_base, vat_row_base + FRAMES_PER_MODEL):
        off = r * VAT_COLS * 8
        state["vats"][off:off + 24] = id_row0 + id_row1 + id_row2

    pmin2 = pos.min(axis=0)
    pmax2 = pos.max(axis=0)
    to_fx = lambda v: int(round(float(v) * 65536.0))
    rxz = math.hypot(max(abs(float(pmin2[0])), abs(float(pmax2[0]))),
                     max(abs(float(pmin2[2])), abs(float(pmax2[2]))))
    rec[1], rec[2], rec[3] = to_fx(pmin2[0]), to_fx(pmin2[1]), to_fx(pmin2[2])
    rec[4], rec[5], rec[6] = to_fx(pmax2[0]), to_fx(pmax2[1]), to_fx(pmax2[2])
    lod_tris = []
    for li, (lp, ln, lu, li_idx, lt, lpt) in enumerate(lods):
        vb, ib, ic, vc = pack_md26_geometry(state, lp, ln, lu, li_idx, lt, lpt, trim_rects, force_trim)
        rec[7 + li], rec[10 + li], rec[13 + li], rec[16 + li] = vb, ib, ic, vc
        lod_tris.append(ic // 3)
    rec[19] = 1
    rec[23] = min(65535, lod_tris[0])
    rec[26] = to_fx(rxz)
    clamp_model_hardpoints(state, rec)
    print(f"Replaced slot '{slot_name}' (idx={m_idx}): verts={len(pos)}, tris={lod_tris[0]}/{lod_tris[1]}/{lod_tris[2]}, h={pmax2[1]:.2f}m, r={rxz:.2f}m")


def main() -> int:
    ap = argparse.ArgumentParser(description="Import .glb mesh into models_2026.mdbin")
    ap.add_argument("--mdbin", type=Path, default=Path("assets/compiled/models/models_2026.mdbin"))
    ap.add_argument("--manifest", type=Path, default=Path("assets/compiled/models/models_2026.manifest.json"))
    ap.add_argument("--trims", type=Path, default=Path("assets/source/trims.json"))
    ap.add_argument("--list", action="store_true", help="List model slots in manifest")
    ap.add_argument("--verify", action="store_true", help="Verify MD26 header & XXH64")
    ap.add_argument("--slot", type=str, help="Manifest slot name (e.g. bldg_city_center)")
    ap.add_argument("--glb", type=Path, help="Input glTF 2.0 binary (.glb) file")
    ap.add_argument("--out", type=Path, help="Output .mdbin path (defaults to --mdbin)")
    ap.add_argument("--trim", type=int, default=None, help="Force single trim tile ID (otherwise auto-mapped per glTF material)")
    ap.add_argument("--target-height", type=float, default=None, help="Normalize mesh height in meters")
    ap.add_argument("--scale", type=float, default=1.0, help="Extra uniform scale factor")
    ap.add_argument("--batch", type=Path, help="JSON list of {slot, glb, height, trim?} replacements")
    args = ap.parse_args()

    if args.list:
        manifest = json.loads(args.manifest.read_text(encoding="utf-8"))
        for i, (k, v) in enumerate(manifest.items()):
            print(f"{i:3d}  {k:26s}  tris={v['tris'][0]:4d}  parts={v['parts']:2d}  dim={v['target_dim_m']}")
        return 0

    if args.verify:
        st = load_mdbin(args.mdbin)
        print(f"OK: {args.mdbin} | models={st['model_count']} verts={st['vertex_count']} inds={st['index_count']} vat_rows={st['vat_rows']}")
        return 0

    if args.batch:
        st = load_mdbin(args.mdbin)
        jobs = json.loads(args.batch.read_text(encoding="utf-8"))
        for job in jobs:
            pos, nrm, uv, idx, tids = parse_glb(Path(job["glb"]), args.trims, job.get("fallback_trim", 14))
            replace_model_slot(st, job["slot"], pos, nrm, uv, idx, tids, args.trims, job.get("height"), job.get("scale", 1.0), job.get("trim"))
        out_path = args.out or args.mdbin
        digest = save_mdbin(st, out_path)
        print(f"Saved {out_path} ({out_path.stat().st_size} bytes, xxh64={digest:#018x})")
        return 0

    if not args.slot or not args.glb:
        ap.error("--slot and --glb (or --batch) are required unless using --list or --verify")

    st = load_mdbin(args.mdbin)
    pos, nrm, uv, idx, tids = parse_glb(args.glb, args.trims, args.trim if args.trim is not None else 14)
    replace_model_slot(st, args.slot, pos, nrm, uv, idx, tids, args.trims, args.target_height, args.scale, args.trim)
    out_path = args.out or args.mdbin
    digest = save_mdbin(st, out_path)
    print(f"Saved {out_path} ({out_path.stat().st_size} bytes, xxh64={digest:#018x})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
