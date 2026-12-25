#!/usr/bin/env python3
"""Bake rigged glTF 2.0 (.glb) skeletal animations into MD26 16-part x 44-frame RGBA16F VAT.

Maps dominant joint per vertex (argmax WEIGHTS_0) into <=12 rigid body buckets,
evaluates matching Idle/Move/Attack/Die glTF clips across the 44 MD26 VAT frames,
and writes 3x4 affine float16 matrices directly into models_2026.mdbin.

Usage:
  python tools/bake_glb_vat.py
"""

from __future__ import annotations

import json
import math
import struct
import sys
from pathlib import Path
from typing import Dict, List, Tuple

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import import_glb_mdbin as imp  # noqa: E402

CLIP_SPEC = [
    (0, 8),   # Idle
    (8, 16),  # Move
    (24, 8),  # Attack
    (32, 12), # Die
]


def _bucket_name_human(name: str) -> int:
    n = name.lower()
    if any(k in n for k in ("head", "neck")):
        return 1
    arm_keys = ("upperarm", "lowerarm", "palm", "hand", "finger", "thumb")
    if ".l" in n and any(k in n for k in arm_keys):
        return 2
    if (".r" in n and any(k in n for k in arm_keys)) or any(k in n for k in ("sword", "weapon", "shield")):
        return 3
    if any(k in n for k in ("upperleg.l", "lowerleg.l", "foot.l")):
        return 4
    if any(k in n for k in ("upperleg.r", "lowerleg.r", "foot.r")):
        return 5
    return 0


def _bucket_name_quadruped(name: str) -> int:
    n = name.lower()
    if any(k in n for k in ("head", "neck", "ear")):
        return 1
    if "front" in n and ".l" in n:
        return 2
    if "front" in n and ".r" in n:
        return 3
    if "back" in n and ".l" in n:
        return 4
    if "back" in n and ".r" in n:
        return 5
    if "tail" in n:
        return 6
    return 0


def _nlerp(q0: np.ndarray, q1: np.ndarray, t: float) -> np.ndarray:
    if float(np.dot(q0, q1)) < 0.0:
        q1 = -q1
    q = (1.0 - t) * q0 + t * q1
    n = float(np.linalg.norm(q))
    return q / n if n > 1e-8 else np.array([0.0, 0.0, 0.0, 1.0], dtype=np.float32)


def _sample_channel(times: np.ndarray, vals: np.ndarray, t: float, path: str) -> np.ndarray:
    if len(times) == 0:
        return vals[0]
    if t <= float(times[0]):
        return vals[0]
    if t >= float(times[-1]):
        return vals[-1]
    hi = int(np.searchsorted(times, t, side="right"))
    lo = max(0, hi - 1)
    hi = min(len(times) - 1, hi)
    dt = float(times[hi] - times[lo])
    f = (t - float(times[lo])) / dt if dt > 1e-8 else 0.0
    if path == "rotation":
        return _nlerp(vals[lo], vals[hi], f)
    return (1.0 - f) * vals[lo] + f * vals[hi]


def _trs_mat(t, r, s) -> np.ndarray:
    M = imp._quat_to_mat4(r)
    M[:, 0] *= s[0]
    M[:, 1] *= s[1]
    M[:, 2] *= s[2]
    M[0, 3], M[1, 3], M[2, 3] = t[0], t[1], t[2]
    return M


def _load_glb_chunks(path: Path) -> Tuple[dict, bytes]:
    raw = path.read_bytes()
    p = 12
    g = None
    b = b""
    while p + 8 <= len(raw):
        clen, ctype = struct.unpack_from("<II", raw, p)
        p += 8
        ch = raw[p:p + clen]
        p += clen
        if ctype == 0x4E4F534A:
            g = json.loads(ch.decode("utf-8"))
        elif ctype == 0x004E4942:
            b = ch
    assert g is not None
    return g, b


def _eval_pose_world(gltf: dict, anim_data: List[tuple], t: float) -> List[np.ndarray]:
    nodes = gltf["nodes"]
    local_trs = []
    for nd in nodes:
        if "matrix" in nd:
            local_trs.append(None)
        else:
            local_trs.append([
                np.array(nd.get("translation", [0.0, 0.0, 0.0]), dtype=np.float32),
                np.array(nd.get("rotation", [0.0, 0.0, 0.0, 1.0]), dtype=np.float32),
                np.array(nd.get("scale", [1.0, 1.0, 1.0]), dtype=np.float32),
            ])
    for ni, path, times, vals in anim_data:
        if local_trs[ni] is None:
            continue
        v = _sample_channel(times, vals, t, path)
        if path == "translation":
            local_trs[ni][0] = v
        elif path == "rotation":
            local_trs[ni][1] = v
        elif path == "scale":
            local_trs[ni][2] = v

    local_mats = [
        np.array(nodes[i]["matrix"], dtype=np.float32).reshape(4, 4).T
        if local_trs[i] is None
        else _trs_mat(*local_trs[i])
        for i in range(len(nodes))
    ]
    world: Dict[int, np.ndarray] = {}

    def walk(ni: int, parent: np.ndarray):
        wm = parent @ local_mats[ni]
        world[ni] = wm
        for ch in nodes[ni].get("children", []):
            walk(ch, wm)

    for root in gltf["scenes"][gltf.get("scene", 0)]["nodes"]:
        walk(root, np.eye(4, dtype=np.float32))
    return [world.get(i, np.eye(4, dtype=np.float32)) for i in range(len(nodes))]


def bake_rigged_slot(
    state,
    slot_name: str,
    glb_path: Path,
    trims_json: Path,
    target_height: float,
    anim_names: List[str],
    is_quadruped: bool = False,
    fallback_trim: int = 1,
    trim_overrides: Dict[str, int] | None = None,
):
    gltf, bin_blob = _load_glb_chunks(glb_path)
    trims = json.loads(trims_json.read_text(encoding="utf-8"))
    trim_rects = {t["id"]: [c / 2048.0 for c in t["px"]] for t in trims}
    materials = gltf.get("materials", [])
    nodes = gltf["nodes"]
    skin = gltf["skins"][0]
    joints: List[int] = skin["joints"]
    ibm_raw = imp._read_accessor(gltf, bin_blob, skin["inverseBindMatrices"]).astype(np.float32)
    ibms = [ibm_raw[i].reshape(4, 4).T.copy() for i in range(len(joints))]

    # Map every joint index -> bucket ID and pick representative joint per bucket
    bucket_fn = _bucket_name_quadruped if is_quadruped else _bucket_name_human
    joint_bucket = [bucket_fn(nodes[j].get("name", "")) for j in joints]
    bucket_rep: Dict[int, int] = {}
    for ji, bk in enumerate(joint_bucket):
        if bk not in bucket_rep:
            bucket_rep[bk] = ji
    part_count = max(bucket_rep.keys()) + 1

    # Pick mesh node referencing skin
    mesh_node_idx = next(i for i, nd in enumerate(nodes) if "mesh" in nd and "skin" in nd)
    mesh = gltf["meshes"][nodes[mesh_node_idx]["mesh"]]

    # Precompute bind-pose world matrices for mesh normalization
    bind_world = _eval_pose_world(gltf, [], 0.0)
    mesh_wm = bind_world[mesh_node_idx]

    # Parse animations
    anim_map = {a.get("name", ""): a for a in gltf.get("animations", [])}
    clip_channels: List[Tuple[float, List[tuple]]] = []
    for cname in anim_names:
        anim = anim_map.get(cname)
        if anim is None:
            clip_channels.append((1.0, []))
            continue
        dur = 0.0
        chans = []
        for ch in anim["channels"]:
            ni = ch["target"]["node"]
            path = ch["target"]["path"]
            samp = anim["samplers"][ch["sampler"]]
            times = imp._read_accessor(gltf, bin_blob, samp["input"]).reshape(-1).astype(np.float32)
            vals = imp._read_accessor(gltf, bin_blob, samp["output"]).astype(np.float32)
            if len(times):
                dur = max(dur, float(times[-1]))
            chans.append((ni, path, times, vals))
        clip_channels.append((max(dur, 1e-4), chans))

    # Extract vertices, indices, dominant bucket part IDs, and trim IDs
    all_pos, all_nrm, all_uv, all_part, all_trim, all_idx = [], [], [], [], [], []
    v_off = 0
    for prim in mesh["primitives"]:
        attrs = prim["attributes"]
        pos = imp._read_accessor(gltf, bin_blob, attrs["POSITION"]).astype(np.float32)
        n = len(pos)
        nrm = imp._read_accessor(gltf, bin_blob, attrs["NORMAL"]).astype(np.float32) if "NORMAL" in attrs else np.tile([0.0, 1.0, 0.0], (n, 1)).astype(np.float32)
        uv = imp._read_accessor(gltf, bin_blob, attrs["TEXCOORD_0"]).astype(np.float32) if "TEXCOORD_0" in attrs else np.zeros((n, 2), dtype=np.float32)
        if "JOINTS_0" in attrs and "WEIGHTS_0" in attrs:
            j0 = imp._read_accessor(gltf, bin_blob, attrs["JOINTS_0"])
            w0 = imp._read_accessor(gltf, bin_blob, attrs["WEIGHTS_0"]).astype(np.float32)
            dom_local = np.argmax(w0, axis=1)
            dom_joint = j0[np.arange(n), dom_local]
            parts = np.array([joint_bucket[int(dj)] if int(dj) < len(joint_bucket) else 0 for dj in dom_joint], dtype=np.uint16)
        else:
            parts = np.zeros(n, dtype=np.uint16)
        idx = imp._read_accessor(gltf, bin_blob, prim["indices"]).reshape(-1).astype(np.uint32)
        if len(idx) % 3 != 0:
            idx = idx[: (len(idx) // 3) * 3]
        mi = prim.get("material", None)
        if mi is not None and 0 <= mi < len(materials):
            mt = materials[mi]
            mname = mt.get("name", "")
            mlow = mname.lower()
            ov = next((v for k, v in (trim_overrides or {}).items() if k in mlow), None)
            if ov is not None:
                tid = ov
            else:
                bcf = tuple(mt.get("pbrMetallicRoughness", {}).get("baseColorFactor", [0.5, 0.5, 0.5, 1.0])[:3])
                tid = imp._pick_trim_for_material(mname, bcf, trims, fallback_trim)
        else:
            tid = fallback_trim
        all_pos.append(pos)
        all_nrm.append(nrm)
        all_uv.append(uv)
        all_part.append(parts)
        all_trim.append(np.full(n, tid, dtype=np.uint8))
        all_idx.append(idx + v_off)
        v_off += n

    pos_raw = np.vstack(all_pos)
    nrm_raw = np.vstack(all_nrm)
    uv_raw = np.vstack(all_uv)
    part_raw = np.concatenate(all_part)
    trim_raw = np.concatenate(all_trim)
    idx_raw = np.concatenate(all_idx)

    # Evaluate idle frame 0 to compute exact upright grounding & scale matrix M_norm
    idle_world0 = _eval_pose_world(gltf, clip_channels[0][1], 0.0)
    skin_mats0 = [idle_world0[joints[ji]] @ ibms[ji] for ji in range(len(joints))]
    # Compute upright idle-frame-0 vertex positions (so raw vertices[] match MD26 bounds AND frame 0 VAT is identity!)
    posed0 = np.empty_like(pos_raw)
    nrm0 = np.empty_like(nrm_raw)
    for bk, rep_ji in bucket_rep.items():
        mask = part_raw == bk
        if np.any(mask):
            M0 = skin_mats0[rep_ji]
            posed0[mask] = (pos_raw[mask] @ M0[:3, :3].T) + M0[:3, 3]
            n_m = nrm_raw[mask] @ M0[:3, :3].T
            nl = np.linalg.norm(n_m, axis=1, keepdims=True)
            nrm0[mask] = np.where(nl > 1e-8, n_m / np.maximum(nl, 1e-8), np.array([[0.0, 1.0, 0.0]], dtype=np.float32))
    pmin = posed0.min(axis=0)
    pmax = posed0.max(axis=0)
    cx = float((pmin[0] + pmax[0]) * 0.5)
    cz = float((pmin[2] + pmax[2]) * 0.5)
    min_y = float(pmin[1])
    s = target_height / max(float(pmax[1] - pmin[1]), 1e-4)

    M_norm = np.array([
        [s, 0.0, 0.0, -cx * s],
        [0.0, s, 0.0, -min_y * s],
        [0.0, 0.0, s, -cz * s],
        [0.0, 0.0, 0.0, 1.0],
    ], dtype=np.float32)

    posed0_md = (posed0 @ M_norm[:3, :3].T) + M_norm[:3, 3]
    if not is_quadruped:
        part_raw = np.zeros(len(pos_raw), dtype=np.uint16)
        part_count = 1
    # Precompute inverse of (M_norm @ skin_mats0[rep_ji]) so frame 0 VAT is exact Identity!
    inv_bind0: Dict[int, np.ndarray] = {}
    for bk, rep_ji in bucket_rep.items():
        inv_bind0[bk] = np.linalg.inv(M_norm @ skin_mats0[rep_ji]).astype(np.float32)

    target_hash = imp.fnv1a64(slot_name)
    m_idx = next((i for i, r in enumerate(state["models"]) if r[0] == target_hash), -1)
    if m_idx < 0:
        raise ValueError(f"Slot '{slot_name}' not found")

    lods = imp.build_lod_chain(posed0_md, nrm0, uv_raw, idx_raw, trim_raw, part_raw)

    rec = state["models"][m_idx]
    vat_row_base = rec[20]
    for ci, (start_f, count_f) in enumerate(CLIP_SPEC):
        dur, chans = clip_channels[ci]
        for fi in range(count_f):
            t = (fi / float(max(count_f - 1, 1))) * dur if ci == 3 else (fi / float(count_f)) * dur
            pose_w = _eval_pose_world(gltf, chans, t)
            row = vat_row_base + start_f + fi
            row_off = row * imp.VAT_COLS * 8
            for bk in range(16):
                if not is_quadruped:
                    M = np.eye(4, dtype=np.float32)
                    if bk == 0 and fi > 0:
                        tx, ty, tz, rx, ry, rz = 0.0, 0.0, 0.0, 0.0, 0.0, 0.0
                        if ci == 0:  # Idle breathing bob & subtle sway
                            ph = (2.0 * math.pi * fi) / float(count_f)
                            ty = 0.03 * math.sin(ph)
                            ry = math.radians(1.5) * math.sin(ph)
                        elif ci == 1:  # Energetic march stride
                            ph = (2.0 * math.pi * fi) / float(count_f)
                            ty = 0.10 * abs(math.sin(ph))
                            rz = math.radians(6.5) * math.sin(ph)
                            rx = math.radians(5.0)
                        elif ci == 2:  # Crisp forward sword lunge
                            u = fi / float(max(count_f - 1, 1))
                            w = math.sin(math.pi * u)
                            tz = 0.18 * w
                            rx = math.radians(16.0) * w
                            ry = math.radians(14.0) * math.sin(2.0 * math.pi * u)
                        elif ci == 3:  # Smooth backward fall to ground
                            u = fi / float(max(count_f - 1, 1))
                            rx = math.radians(-85.0) * (u * u)
                        cx_, sx_ = math.cos(rx), math.sin(rx)
                        cy_, sy_ = math.cos(ry), math.sin(ry)
                        cz_, sz_ = math.cos(rz), math.sin(rz)
                        Rx = np.array([[1,0,0],[0,cx_,-sx_],[0,sx_,cx_]], dtype=np.float32)
                        Ry = np.array([[cy_,0,sy_],[0,1,0],[-sy_,0,cy_]], dtype=np.float32)
                        Rz = np.array([[cz_,-sz_,0],[sz_,cz_,0],[0,0,1]], dtype=np.float32)
                        M[:3, :3] = Ry @ Rx @ Rz
                        M[:3, 3] = [tx, ty, tz]
                elif bk in bucket_rep and fi > 0:
                    ji = bucket_rep[bk]
                    M = M_norm @ pose_w[joints[ji]] @ ibms[ji] @ inv_bind0[bk]
                else:
                    M = np.eye(4, dtype=np.float32)
                off = row_off + bk * 3 * 8
                state["vats"][off:off + 24] = (
                    struct.pack("<4e", float(M[0, 0]), float(M[0, 1]), float(M[0, 2]), float(M[0, 3]))
                    + struct.pack("<4e", float(M[1, 0]), float(M[1, 1]), float(M[1, 2]), float(M[1, 3]))
                    + struct.pack("<4e", float(M[2, 0]), float(M[2, 1]), float(M[2, 2]), float(M[2, 3]))
                )

    pmin_m = (pmin - np.array([cx, min_y, cz], dtype=np.float32)) * s
    pmax_m = (pmax - np.array([cx, min_y, cz], dtype=np.float32)) * s
    to_fx = lambda v: int(round(float(v) * 65536.0))
    rxz = math.hypot(max(abs(float(pmin_m[0])), abs(float(pmax_m[0]))), max(abs(float(pmin_m[2])), abs(float(pmax_m[2]))))
    rec[1], rec[2], rec[3] = to_fx(pmin_m[0]), to_fx(pmin_m[1]), to_fx(pmin_m[2])
    rec[4], rec[5], rec[6] = to_fx(pmax_m[0]), to_fx(pmax_m[1]), to_fx(pmax_m[2])
    lod_tris = []
    for li, (lp, ln, lu, li_idx, lt, lpt) in enumerate(lods):
        vb, ib, ic, vc = imp.pack_md26_geometry(state, lp, ln, lu, li_idx, lt, lpt, trim_rects, None)
        rec[7 + li], rec[10 + li], rec[13 + li], rec[16 + li] = vb, ib, ic, vc
        lod_tris.append(ic // 3)
    rec[19] = part_count
    rec[23] = min(65535, lod_tris[0])
    rec[26] = to_fx(rxz)
    imp.clamp_model_hardpoints(state, rec)
    print(f"VAT-baked '{slot_name}' (idx={m_idx}): verts={len(pos_raw)}, tris={lod_tris[0]}/{lod_tris[1]}/{lod_tris[2]}, parts={part_count}, h={pmax_m[1]:.2f}m, r={rxz:.2f}m")


def bake_onager_catapult(state, slot_name: str, trims_json: Path) -> None:
    """Multi-part wooden wheeled Roman onager/catapult with 44-frame throwing-arm VAT."""
    trims = json.loads(trims_json.read_text(encoding="utf-8"))
    trim_rects = {t["id"]: [c / 2048.0 for c in t["px"]] for t in trims}
    P, N, U, I, T, PT = [], [], [], [], [], []
    v_off = 0

    def add_box(cx, cy, cz, sx, sy, sz, trim_id, part_id, tilt_x=0.0):
        nonlocal v_off
        hx, hy, hz = sx * 0.5, sy * 0.5, sz * 0.5
        faces = [
            ([(-hx,-hy, hz),( hx,-hy, hz),( hx, hy, hz),(-hx, hy, hz)], (0,0,1)),
            ([( hx,-hy,-hz),(-hx,-hy,-hz),(-hx, hy,-hz),( hx, hy,-hz)], (0,0,-1)),
            ([( hx,-hy, hz),( hx,-hy,-hz),( hx, hy,-hz),( hx, hy, hz)], (1,0,0)),
            ([(-hx,-hy,-hz),(-hx,-hy, hz),(-hx, hy, hz),(-hx, hy,-hz)], (-1,0,0)),
            ([(-hx, hy, hz),( hx, hy, hz),( hx, hy,-hz),(-hx, hy,-hz)], (0,1,0)),
            ([(-hx,-hy,-hz),( hx,-hy,-hz),( hx,-hy, hz),(-hx,-hy, hz)], (0,-1,0)),
        ]
        c_t, s_t = math.cos(tilt_x), math.sin(tilt_x)
        vp, vn, vu, vi = [], [], [], []
        for fi, (pts, fn) in enumerate(faces):
            b = fi * 4
            for (px, py, pz), (uvx, uvy) in zip(pts, [(0,0),(1,0),(1,1),(0,1)]):
                ry = py * c_t - pz * s_t
                rz = py * s_t + pz * c_t
                vp.append([px + cx, ry + cy, rz + cz])
                ny = fn[1] * c_t - fn[2] * s_t
                nz = fn[1] * s_t + fn[2] * c_t
                vn.append([fn[0], ny, nz])
                vu.append([uvx, uvy])
            vi.extend([b, b+1, b+2, b, b+2, b+3])
        P.append(np.array(vp, dtype=np.float32))
        N.append(np.array(vn, dtype=np.float32))
        U.append(np.array(vu, dtype=np.float32))
        I.append(np.array(vi, dtype=np.uint32) + v_off)
        T.append(np.full(len(vp), trim_id, dtype=np.uint8))
        PT.append(np.full(len(vp), part_id, dtype=np.uint16))
        v_off += len(vp)

    def add_wheel(cx, cy, cz, r, w, trim_id, rim_trim, segs=12):
        nonlocal v_off
        for side in (-1.0, 1.0):
            x = cx + side * w * 0.5
            vp = [[x, cy, cz]]
            vn = [[side, 0, 0]]
            vu = [[0.5, 0.5]]
            for s in range(segs):
                a = 2.0 * math.pi * s / segs
                vp.append([x, cy + math.sin(a) * r, cz + math.cos(a) * r])
                vn.append([side, 0, 0])
                vu.append([0.5 + 0.48 * math.cos(a), 0.5 + 0.48 * math.sin(a)])
            vi = []
            for s in range(segs):
                s2 = (s + 1) % segs
                vi.extend([0, 1 + s, 1 + s2] if side > 0 else [0, 1 + s2, 1 + s])
            P.append(np.array(vp, dtype=np.float32)); N.append(np.array(vn, dtype=np.float32))
            U.append(np.array(vu, dtype=np.float32)); I.append(np.array(vi, dtype=np.uint32) + v_off)
            T.append(np.full(len(vp), trim_id, dtype=np.uint8)); PT.append(np.zeros(len(vp), dtype=np.uint16))
            v_off += len(vp)
        vp, vn, vu, vi = [], [], [], []
        for s in range(segs):
            a = 2.0 * math.pi * s / segs
            ny, nz = math.sin(a), math.cos(a)
            for sx in (-w * 0.5, w * 0.5):
                vp.append([cx + sx, cy + ny * r, cz + nz * r])
                vn.append([0, ny, nz])
                vu.append([s / float(segs), 0.0 if sx < 0 else 1.0])
            b = s * 2; b2 = ((s + 1) % segs) * 2
            vi.extend([b, b+1, b2+1, b, b2+1, b2])
        P.append(np.array(vp, dtype=np.float32)); N.append(np.array(vn, dtype=np.float32))
        U.append(np.array(vu, dtype=np.float32)); I.append(np.array(vi, dtype=np.uint32) + v_off)
        T.append(np.full(len(vp), rim_trim, dtype=np.uint8)); PT.append(np.zeros(len(vp), dtype=np.uint16))
        v_off += len(vp)

    # Part 0: heavy timber sled chassis, upright torsion frame, rope skein, axles & 4 iron-rimmed wheels
    add_box(-1.25, 0.95, 0.0, 0.42, 0.42, 4.4, 12, 0)
    add_box( 1.25, 0.95, 0.0, 0.42, 0.42, 4.4, 12, 0)
    for zf in (-1.7, -0.5, 0.6, 1.75):
        add_box(0.0, 0.95, zf, 2.95, 0.36, 0.38, 12, 0)
    for sx in (-1.25, 1.25):
        add_box(sx, 2.05, 0.25, 0.36, 2.25, 0.38, 13, 0)
        add_box(sx, 1.70, -0.65, 0.28, 1.85, 0.28, 12, 0, tilt_x=0.68)
    add_box(0.0, 3.05, 0.25, 2.92, 0.38, 0.42, 13, 0)
    add_box(0.0, 1.48, 0.25, 2.25, 0.44, 0.44, 8, 0)   # twisted hemp torsion skein
    add_box(0.0, 0.62, -1.45, 3.3, 0.22, 0.22, 1, 0)
    add_box(0.0, 0.62,  1.45, 3.3, 0.22, 0.22, 1, 0)
    for wx in (-1.58, 1.58):
        for wz in (-1.45, 1.45):
            add_wheel(wx, 0.62, wz, 0.62, 0.26, 13, 1, segs=12)
    # Iron corner straps
    for sx in (-1.26, 1.26):
        add_box(sx, 0.96, 2.15, 0.46, 0.46, 0.14, 1, 0)
        add_box(sx, 0.96, -2.15, 0.46, 0.46, 0.14, 1, 0)
    # Part 1: hinged throwing arm, iron band, bronze spoon bucket & stone boulder
    add_box(0.0, 2.05, -1.35, 0.30, 0.30, 3.4, 12, 1, tilt_x=-0.38)
    add_box(0.0, 2.75, -2.85, 0.95, 0.42, 0.95, 29, 1)  # bronze sling cup
    add_box(0.0, 3.08, -2.85, 0.66, 0.66, 0.66, 14, 1)  # limestone boulder
    add_box(0.0, 2.35, -1.85, 0.36, 0.36, 0.18, 1, 1)

    pos = np.vstack(P); nrm = np.vstack(N); uv = np.vstack(U)
    idx = np.concatenate(I); trm = np.concatenate(T); prt = np.concatenate(PT)
    nl = np.linalg.norm(nrm, axis=1, keepdims=True)
    nrm = np.where(nl > 1e-8, nrm / np.maximum(nl, 1e-8), np.array([[0,1,0]], dtype=np.float32))

    target_hash = imp.fnv1a64(slot_name)
    m_idx = next((i for i, r in enumerate(state["models"]) if r[0] == target_hash), -1)
    if m_idx < 0:
        raise ValueError(f"Slot '{slot_name}' not found")
    lods = imp.build_lod_chain(pos, nrm, uv, idx, trm, prt)
    rec = state["models"][m_idx]
    vat_row_base = rec[20]
    pivot = np.array([0.0, 1.48, 0.25], dtype=np.float32)
    for ci, (start_f, count_f) in enumerate(CLIP_SPEC):
        for fi in range(count_f):
            row = vat_row_base + start_f + fi
            row_off = row * imp.VAT_COLS * 8
            ang = 0.0
            if ci == 2 and fi > 0:  # Attack throw whip around torsion axle
                ang = math.sin(min(1.0, fi / max(count_f - 2, 1)) * math.pi) * 1.15
            elif ci == 3 and fi > 0:  # Die sag downward
                ang = -0.35 * (fi / float(count_f - 1))
            for bk in range(16):
                M = np.eye(4, dtype=np.float32)
                if bk == 1 and abs(ang) > 1e-5:
                    ca, sa = math.cos(ang), math.sin(ang)
                    R = np.array([[1,0,0,0],[0,ca,-sa,0],[0,sa,ca,0],[0,0,0,1]], dtype=np.float32)
                    T1 = np.eye(4, dtype=np.float32); T1[:3, 3] = -pivot
                    T2 = np.eye(4, dtype=np.float32); T2[:3, 3] = pivot
                    M = T2 @ R @ T1
                off = row_off + bk * 3 * 8
                state["vats"][off:off + 24] = (
                    struct.pack("<4e", float(M[0,0]), float(M[0,1]), float(M[0,2]), float(M[0,3]))
                    + struct.pack("<4e", float(M[1,0]), float(M[1,1]), float(M[1,2]), float(M[1,3]))
                    + struct.pack("<4e", float(M[2,0]), float(M[2,1]), float(M[2,2]), float(M[2,3]))
                )
    pmin_m, pmax_m = pos.min(axis=0), pos.max(axis=0)
    to_fx = lambda v: int(round(float(v) * 65536.0))
    rxz = math.hypot(max(abs(float(pmin_m[0])), abs(float(pmax_m[0]))), max(abs(float(pmin_m[2])), abs(float(pmax_m[2]))))
    rec[1], rec[2], rec[3] = to_fx(pmin_m[0]), to_fx(pmin_m[1]), to_fx(pmin_m[2])
    rec[4], rec[5], rec[6] = to_fx(pmax_m[0]), to_fx(pmax_m[1]), to_fx(pmax_m[2])
    lod_tris = []
    for li, (lp, ln, lu, li_idx, lt, lpt) in enumerate(lods):
        vb, ib, ic, vc = imp.pack_md26_geometry(state, lp, ln, lu, li_idx, lt, lpt, trim_rects, None)
        rec[7 + li], rec[10 + li], rec[13 + li], rec[16 + li] = vb, ib, ic, vc
        lod_tris.append(ic // 3)
    rec[19] = 2
    rec[23] = min(65535, lod_tris[0])
    rec[26] = to_fx(rxz)
    imp.clamp_model_hardpoints(state, rec)
    print(f"Onager-baked '{slot_name}' (idx={m_idx}): verts={len(pos)}, tris={lod_tris[0]}/{lod_tris[1]}/{lod_tris[2]}, h={pmax_m[1]:.2f}m, r={rxz:.2f}m")


def main() -> int:
    root = Path(__file__).resolve().parent.parent
    mdbin = root / "assets/compiled/models/models_2026.mdbin"
    trims = root / "assets/source/trims.json"
    st = imp.load_mdbin(mdbin)

    knight = root / "assets/source/glb/knight.glb"
    horse = root / "assets/source/glb/horse.glb"
    k_anims = ["HumanArmature|Idle", "HumanArmature|Walking", "HumanArmature|Run_swordAttack", "HumanArmature|Death"]
    h_anims = ["AnimalArmature|Idle", "AnimalArmature|Gallop", "AnimalArmature|Attack_Headbutt", "AnimalArmature|Death"]

    bake_rigged_slot(st, "inf_spear",    knight, trims, 2.50, k_anims, is_quadruped=False, fallback_trim=1)
    bake_rigged_slot(st, "inf_sword",    knight, trims, 2.40, k_anims, is_quadruped=False, fallback_trim=1)
    bake_rigged_slot(st, "inf_bow",      knight, trims, 2.35, k_anims, is_quadruped=False, fallback_trim=10, trim_overrides={"armor": 10})
    bake_rigged_slot(st, "inf_worker",   knight, trims, 2.25, k_anims, is_quadruped=False, fallback_trim=10, trim_overrides={"armor": 10})
    bake_rigged_slot(st, "inf_pikeman",  knight, trims, 2.65, k_anims, is_quadruped=False, fallback_trim=0,  trim_overrides={"armor": 0})
    bake_rigged_slot(st, "inf_general",  knight, trims, 2.80, k_anims, is_quadruped=False, fallback_trim=29, trim_overrides={"armor": 29})
    bake_rigged_slot(st, "inf_patriot",  knight, trims, 2.90, k_anims, is_quadruped=False, fallback_trim=29, trim_overrides={"armor": 29})
    bake_rigged_slot(st, "inf_merchant", knight, trims, 2.35, k_anims, is_quadruped=False, fallback_trim=8,  trim_overrides={"armor": 8})
    bake_rigged_slot(st, "cav_light",    horse,  trims, 2.90, h_anims, is_quadruped=True,  fallback_trim=10)
    bake_rigged_slot(st, "cav_heavy",    horse,  trims, 3.20, h_anims, is_quadruped=True,  fallback_trim=10)
    bake_rigged_slot(st, "cav_chariot",  horse,  trims, 3.10, h_anims, is_quadruped=True,  fallback_trim=10)
    bake_onager_catapult(st, "siege_catapult", trims)

    digest = imp.save_mdbin(st, mdbin)
    print(f"Saved {mdbin} ({mdbin.stat().st_size} bytes, xxh64={digest:#018x})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
