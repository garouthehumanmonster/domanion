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


def save_mdbin(state, out_path: Path) -> int:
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
    count_map = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}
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


def parse_glb(glb_path: Path) -> Tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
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

    all_pos: List[np.ndarray] = []
    all_nrm: List[np.ndarray] = []
    all_uv: List[np.ndarray] = []
    all_idx: List[np.ndarray] = []
    v_off = 0

    for mesh in gltf_json.get("meshes", []):
        for prim in mesh.get("primitives", []):
            attrs = prim.get("attributes", {})
            if "POSITION" not in attrs:
                continue
            pos = _read_accessor(gltf_json, bin_blob, attrs["POSITION"]).astype(np.float32)
            n = pos.shape[0]
            if "NORMAL" in attrs:
                nrm = _read_accessor(gltf_json, bin_blob, attrs["NORMAL"]).astype(np.float32)
            else:
                nrm = np.tile(np.array([[0.0, 1.0, 0.0]], dtype=np.float32), (n, 1))
            if "TEXCOORD_0" in attrs:
                uv = _read_accessor(gltf_json, bin_blob, attrs["TEXCOORD_0"]).astype(np.float32)
            else:
                uv = np.zeros((n, 2), dtype=np.float32)
            if "indices" in prim:
                idx = _read_accessor(gltf_json, bin_blob, prim["indices"]).reshape(-1).astype(np.uint32)
            else:
                idx = np.arange(n, dtype=np.uint32)
            if len(idx) % 3 != 0:
                idx = idx[: (len(idx) // 3) * 3]
            all_pos.append(pos)
            all_nrm.append(nrm)
            all_uv.append(uv)
            all_idx.append(idx + v_off)
            v_off += n

    if not all_pos:
        raise ValueError(f"No triangle geometry found in {glb_path}")
    return np.vstack(all_pos), np.vstack(all_nrm), np.vstack(all_uv), np.concatenate(all_idx)


def replace_model_slot(
    state,
    slot_name: str,
    pos: np.ndarray,
    nrm: np.ndarray,
    uv: np.ndarray,
    idx: np.ndarray,
    trim_id: int,
    trims_json: Path,
    target_height: float | None,
    scale_override: float,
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

    # Remap UVs into the chosen trim atlas cell (assuming 2048x2048 trim sheet)
    trims = json.loads(trims_json.read_text(encoding="utf-8"))
    trim = next((t for t in trims if t["id"] == trim_id), trims[0])
    u0, v0, u1, v1 = [c / 2048.0 for c in trim["px"]]
    uv_mod = np.mod(uv, 1.0)
    uv_u = u0 + uv_mod[:, 0] * (u1 - u0)
    uv_v = v0 + uv_mod[:, 1] * (v1 - v0)

    new_verts = bytearray()
    for i in range(len(pos)):
        ox, oy = encode_oct(float(nrm[i, 0]), float(nrm[i, 1]), float(nrm[i, 2]))
        iu = max(0, min(65535, int(round(float(uv_u[i]) * 65535.0))))
        iv = max(0, min(65535, int(round(float(uv_v[i]) * 65535.0))))
        new_verts.extend(
            struct.pack(
                VERTEX_REC_FMT,
                float(pos[i, 0]),
                float(pos[i, 1]),
                float(pos[i, 2]),
                ox,
                oy,
                iu,
                iv,
                trim_id & 0xFF,
                0,
                0,  # part 0
            )
        )
    new_inds = struct.pack(f"<{len(idx)}H", *[int(k) for k in idx])

    v_base = len(state["verts"]) // 24
    i_base = len(state["inds"]) // 2
    state["verts"].extend(new_verts)
    state["inds"].extend(new_inds)

    # Write identity 3x4 affine matrices across all 44 VAT frames (part 0 = identity)
    # MODEL_REC_FMT tuple indices:
    # 0:id_hash, 1..3:bmin, 4..6:bmax, 7..9:vtx_base, 10..12:idx_first, 13..15:idx_count,
    # 16..18:vtx_count, 19:part_count, 20:vat_row_base, 21:hp_first, 22:hp_count,
    # 23:tri_count_lod0, 24:category, 25:flags, 26:radius_xz, 27:reserved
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
    for lod in range(3):
        rec[7 + lod] = v_base
        rec[10 + lod] = i_base
        rec[13 + lod] = len(idx)
        rec[16 + lod] = len(pos)
    rec[19] = 1
    rec[23] = min(65535, len(idx) // 3)
    rec[26] = to_fx(rxz)
    print(f"Replaced slot '{slot_name}' (idx={m_idx}): verts={len(pos)}, tris={len(idx)//3}, height={pmax2[1]:.2f}m, radius_xz={rxz:.2f}m")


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
    ap.add_argument("--trim", type=int, default=0, help="Trim tile ID from assets/source/trims.json")
    ap.add_argument("--target-height", type=float, default=None, help="Normalize mesh height in meters")
    ap.add_argument("--scale", type=float, default=1.0, help="Extra uniform scale factor")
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

    if not args.slot or not args.glb:
        ap.error("--slot and --glb are required unless using --list or --verify")

    st = load_mdbin(args.mdbin)
    pos, nrm, uv, idx = parse_glb(args.glb)
    replace_model_slot(st, args.slot, pos, nrm, uv, idx, args.trim, args.trims, args.target_height, args.scale)
    out_path = args.out or args.mdbin
    digest = save_mdbin(st, out_path)
    print(f"Saved {out_path} ({out_path.stat().st_size} bytes, xxh64={digest:#018x})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
