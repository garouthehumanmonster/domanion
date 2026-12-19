"""import_glb.py - Zero-dependency glTF 2.0 (.glb) mesh importer for DOMINION 2026 model_baker.

Drop any .glb file (e.g. from Kenney Medieval Kit, Quaternius, or Blender) into:
    assets/custom_glb/<model_id>.glb
with an optional hardpoint sidecar:
    assets/custom_glb/<model_id>.json
and run:
    python tools/model_baker/bake_models.py --no-preview

Features:
- Pure Python + NumPy glTF 2.0 JSON + BIN chunk parser (zero external runtime deps).
- PBR `baseColorFactor` + `metallicFactor`/`roughnessFactor` -> closest trim material ID mapping.
- Team-color material detection (`*team*`, `*banner*`, `*flag*`, `*crest*` -> FLAG_TEAM_COLOR / OWNER_MASK).
- Automatic LOD1 (~45%) and LOD2 (~18%) decimation via deterministic 3D spatial vertex clustering.
- Grounding & pivot normalization (`Y_min == 0.0` for ground categories, XZ centered, scaled to `target_dim_m`).
- Optional `.json` hardpoint sidecar support (muzzles, smoke stacks, banner poles, hatches, sensors).
"""

from __future__ import annotations

import json
import os
import re
import struct
import numpy as np

import params
import trims
from prims import Piece
from meshbuilder import Part
from rig import Rig
from model import Model, Hardpoint


_COMP_DTYPE = {
    5120: np.int8,
    5121: np.uint8,
    5122: np.int16,
    5123: np.uint16,
    5125: np.uint32,
    5126: np.float32,
}

_TYPE_COUNT = {
    "SCALAR": 1,
    "VEC2": 2,
    "VEC3": 3,
    "VEC4": 4,
    "MAT4": 16,
}

_TEAM_NAME_RE = re.compile(r"(team|banner|flag|crest|emblem|faction)", re.IGNORECASE)

_HP_KIND_MAP = {
    "muzzle": params.HP_MUZZLE,
    "turret": params.HP_TURRET_PIVOT,
    "turret_pivot": params.HP_TURRET_PIVOT,
    "exhaust": params.HP_EXHAUST,
    "smoke": params.HP_EXHAUST,
    "chimney": params.HP_EXHAUST,
    "sensor": params.HP_SENSOR,
    "radar": params.HP_SENSOR,
    "hatch": params.HP_HATCH,
    "spawn": params.HP_HATCH,
    "engine": params.HP_ENGINE,
    "laser": params.HP_LASER,
    "banner": params.HP_MISC,
    "banner_pole": params.HP_MISC,
    "misc": params.HP_MISC,
}


def _read_accessor(gltf: dict, bin_blob: bytes, acc_idx: int) -> np.ndarray:
    acc = gltf["accessors"][acc_idx]
    bv = gltf["bufferViews"][acc["bufferView"]]
    comp_dt = _COMP_DTYPE[acc["componentType"]]
    n_comp = _TYPE_COUNT[acc["type"]]
    count = int(acc["count"])
    offset = int(bv.get("byteOffset", 0)) + int(acc.get("byteOffset", 0))
    stride = int(bv.get("byteStride", 0))
    item_bytes = np.dtype(comp_dt).itemsize * n_comp

    if stride == 0 or stride == item_bytes:
        arr = np.frombuffer(bin_blob, dtype=comp_dt, count=count * n_comp, offset=offset)
        arr = arr.reshape((count, n_comp)) if n_comp > 1 else arr
    else:
        raw = np.frombuffer(bin_blob, dtype=np.uint8, count=count * stride, offset=offset)
        raw = raw.reshape((count, stride))[:, :item_bytes].copy()
        arr = raw.view(comp_dt).reshape((count, n_comp)) if n_comp > 1 else raw.view(comp_dt).reshape((count,))
    return arr.astype(np.float32) if comp_dt == np.float32 else arr


def _compute_normals(pos: np.ndarray, tris: np.ndarray) -> np.ndarray:
    nrm = np.zeros_like(pos, dtype=np.float32)
    if len(tris) == 0:
        return nrm
    v0 = pos[tris[:, 0]]
    v1 = pos[tris[:, 1]]
    v2 = pos[tris[:, 2]]
    fn = np.cross(v1 - v0, v2 - v0)
    for k in range(3):
        np.add.at(nrm, tris[:, k], fn)
    lens = np.linalg.norm(nrm, axis=1, keepdims=True)
    nrm = np.where(lens > 1e-6, nrm / np.maximum(lens, 1e-6), np.array([0.0, 1.0, 0.0], dtype=np.float32))
    return nrm.astype(np.float32)


def map_pbr_to_trim(
    base_color_factor: list[float] | tuple[float, ...] | None,
    metallic: float = 0.0,
    roughness: float = 0.8,
    mat_name: str = "",
) -> tuple[str, bool, bool]:
    """Map glTF PBR material properties to (trim_name, is_team, is_emissive)."""
    is_team = bool(_TEAM_NAME_RE.search(mat_name or ""))
    is_emissive = "emissive" in (mat_name or "").lower() or "glow" in (mat_name or "").lower()
    if is_team:
        return ("cloth_tunic", True, False)
    if is_emissive:
        return ("glow_emissive", False, True)

    if not base_color_factor or len(base_color_factor) < 3:
        rgb = np.array([150.0, 150.0, 150.0], dtype=np.float32)
    else:
        # Linear-to-sRGB approx for matching PREVIEW_RGB
        lin = np.clip(np.array(base_color_factor[:3], dtype=np.float32), 0.0, 1.0)
        rgb = np.power(lin, 1.0 / 2.2) * 255.0

    # Heuristic boost for glass / metal / gold
    if roughness < 0.25 and metallic < 0.3 and rgb[2] > rgb[0] + 20.0:
        return ("glass_window", False, False)
    if metallic >= 0.7:
        if rgb[0] > 170.0 and rgb[1] > 140.0 and rgb[2] < 145.0:
            return ("gold", False, False)
        return ("steel_plain" if roughness < 0.5 else "steel_worn", False, False)

    palette = np.array(trims.PREVIEW_RGB, dtype=np.float32)
    # Exclude special trims (glow_emissive=24, hazard_stripe=23, ice_crystal=31) from generic RGB match
    dists = np.sum((palette - rgb[None, :]) ** 2, axis=1)
    dists[23] += 1e9
    dists[24] += 1e9
    dists[31] += 1e9
    best_idx = int(np.argmin(dists))
    return (trims.TRIM_NAMES[best_idx], False, False)


def decimate_piece(piece: Piece, target_ratio: float) -> Piece:
    """Deterministic 3D spatial grid vertex-clustering decimation to target triangle ratio."""
    n_tris = len(piece.tris)
    if n_tris <= 12 or target_ratio >= 0.98:
        return piece

    target_tris = max(8, int(round(n_tris * target_ratio)))
    pos = piece.pos
    uv = piece.uv
    tris = piece.tris
    bmin = np.min(pos, axis=0)
    bmax = np.max(pos, axis=0)
    ext = np.maximum(bmax - bmin, 1e-4)

    # Binary search grid resolution so clustered triangle count hits ~target_tris
    lo_g, hi_g = 2, 96
    best_piece = piece
    best_err = abs(n_tris - target_tris)

    for _ in range(9):
        mid = (lo_g + hi_g) // 2
        cell_coords = np.floor(((pos - bmin) / ext) * float(mid)).astype(np.int32)
        cell_coords = np.clip(cell_coords, 0, mid)
        keys = (
            cell_coords[:, 0].astype(np.int64) * 1000000
            + cell_coords[:, 1].astype(np.int64) * 1000
            + cell_coords[:, 2].astype(np.int64)
        )
        uniq_keys, inv = np.unique(keys, return_inverse=True)
        n_new = len(uniq_keys)

        new_tris = inv[tris]
        # Drop degenerate triangles (where any two vertices collapsed to same cluster)
        valid = (new_tris[:, 0] != new_tris[:, 1]) & (new_tris[:, 1] != new_tris[:, 2]) & (new_tris[:, 0] != new_tris[:, 2])
        new_tris = new_tris[valid]
        if len(new_tris) > 0:
            # Deduplicate identical vertex-index triples
            tri_keys = (
                new_tris[:, 0].astype(np.int64) * (n_new * n_new)
                + new_tris[:, 1].astype(np.int64) * n_new
                + new_tris[:, 2].astype(np.int64)
            )
            _, uniq_ti = np.unique(tri_keys, return_index=True)
            new_tris = new_tris[np.sort(uniq_ti)]

        cand_tris = len(new_tris)
        if cand_tris >= 4:
            err = abs(cand_tris - target_tris)
            if err < best_err and cand_tris <= n_tris:
                counts = np.bincount(inv, minlength=n_new).astype(np.float32)[:, None]
                counts = np.maximum(counts, 1.0)
                new_pos = np.zeros((n_new, 3), dtype=np.float32)
                new_uv = np.zeros((n_new, 2), dtype=np.float32)
                for c in range(3):
                    np.add.at(new_pos[:, c], inv, pos[:, c])
                for c in range(2):
                    np.add.at(new_uv[:, c], inv, uv[:, c])
                new_pos /= counts
                new_uv /= counts
                new_nrm = _compute_normals(new_pos, new_tris.astype(np.uint32))
                best_piece = Piece(new_pos, new_nrm, new_uv, new_tris.astype(np.uint32))
                best_err = err

        if cand_tris > target_tris:
            hi_g = mid - 1
        else:
            lo_g = mid + 1
        if lo_g > hi_g:
            break

    return best_piece


def load_hardpoint_sidecar(json_path: str, part_idx: int = 0) -> list[Hardpoint]:
    """Load optional assets/custom_glb/<model_id>.json hardpoints."""
    if not os.path.isfile(json_path):
        return []
    with open(json_path, "r", encoding="utf-8") as f:
        doc = json.load(f)
    out: list[Hardpoint] = []
    entries = doc.get("hardpoints", doc if isinstance(doc, list) else [])
    for item in entries:
        if not isinstance(item, dict):
            continue
        kind_raw = item.get("kind", "misc")
        if isinstance(kind_raw, int):
            kind = int(kind_raw)
        else:
            kind = _HP_KIND_MAP.get(str(kind_raw).lower(), params.HP_MISC)
        pos = item.get("pos", [0.0, 0.0, 0.0])
        if len(pos) == 3:
            out.append(Hardpoint(kind, int(item.get("part", part_idx)), (float(pos[0]), float(pos[1]), float(pos[2]))))
    return out


def load_glb_primitives(
    glb_path: str,
    target_dim_m: float,
    ground_min_y: bool = True,
) -> list[tuple[Piece, str, bool, bool]]:
    """Parse a .glb into normalized (Piece, trim_name, is_team, is_emissive) tuples."""
    with open(glb_path, "rb") as f:
        data = f.read()
    if len(data) < 20 or data[:4] != b"glTF":
        raise ValueError(f"{glb_path}: not a valid GLB file")
    _ver, _total_len = struct.unpack_from("<II", data, 4)

    offset = 12
    gltf_json = None
    bin_blob = b""
    while offset + 8 <= len(data):
        chunk_len, chunk_type = struct.unpack_from("<II", data, offset)
        offset += 8
        chunk = data[offset : offset + chunk_len]
        offset += chunk_len
        if chunk_type == 0x4E4F534A:  # JSON
            gltf_json = json.loads(chunk.decode("utf-8"))
        elif chunk_type == 0x004E4942:  # BIN
            bin_blob = chunk

    if gltf_json is None:
        raise ValueError(f"{glb_path}: missing JSON chunk")

    materials = gltf_json.get("materials", [])
    raw_prims: list[tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray, str, bool, bool]] = []

    for mesh in gltf_json.get("meshes", []):
        for prim in mesh.get("primitives", []):
            if prim.get("mode", 4) != 4:  # TRIANGLES only
                continue
            attrs = prim["attributes"]
            if "POSITION" not in attrs:
                continue
            p = _read_accessor(gltf_json, bin_blob, attrs["POSITION"]).astype(np.float32)
            n_v = len(p)
            if "TEXCOORD_0" in attrs:
                uv = np.mod(_read_accessor(gltf_json, bin_blob, attrs["TEXCOORD_0"]).astype(np.float32), 1.0)
            else:
                uv = np.zeros((n_v, 2), dtype=np.float32)

            if "indices" in prim:
                idx = _read_accessor(gltf_json, bin_blob, prim["indices"]).astype(np.uint32).reshape(-1, 3)
            else:
                idx = np.arange((n_v // 3) * 3, dtype=np.uint32).reshape(-1, 3)

            if "NORMAL" in attrs:
                n = _read_accessor(gltf_json, bin_blob, attrs["NORMAL"]).astype(np.float32)
            else:
                n = _compute_normals(p, idx)

            mat_idx = prim.get("material", None)
            trim_name, is_team, is_emissive = "stone_block", False, False
            if mat_idx is not None and 0 <= int(mat_idx) < len(materials):
                mat = materials[int(mat_idx)]
                pbr = mat.get("pbrMetallicRoughness", {})
                trim_name, is_team, is_emissive = map_pbr_to_trim(
                    pbr.get("baseColorFactor"),
                    float(pbr.get("metallicFactor", 0.0)),
                    float(pbr.get("roughnessFactor", 0.8)),
                    str(mat.get("name", "")),
                )

            raw_prims.append((p, n, uv, idx, trim_name, is_team, is_emissive))

    if not raw_prims:
        raise ValueError(f"{glb_path}: no triangulated mesh primitives found")

    all_p = np.concatenate([rp[0] for rp in raw_prims], axis=0)
    bmin = np.min(all_p, axis=0)
    bmax = np.max(all_p, axis=0)
    ext = bmax - bmin
    largest = float(np.max(ext))
    scale = (target_dim_m / largest) if largest > 1e-5 else 1.0
    cx = 0.5 * (bmin[0] + bmax[0])
    cz = 0.5 * (bmin[2] + bmax[2])
    y_ref = bmin[1] if ground_min_y else 0.5 * (bmin[1] + bmax[1])

    out: list[tuple[Piece, str, bool, bool]] = []
    for p, n, uv, idx, trim_name, is_team, is_emissive in raw_prims:
        p_norm = np.empty_like(p)
        p_norm[:, 0] = (p[:, 0] - cx) * scale
        p_norm[:, 1] = (p[:, 1] - y_ref) * scale
        p_norm[:, 2] = (p[:, 2] - cz) * scale
        out.append((Piece(p_norm, n, uv, idx), trim_name, is_team, is_emissive))
    return out


def load_glb_piece(glb_path: str, target_dim_m: float) -> Piece:
    """Backward-compatible helper returning a single merged normalized Piece."""
    prims = load_glb_primitives(glb_path, target_dim_m, ground_min_y=True)
    all_pos, all_nrm, all_uv, all_tris = [], [], [], []
    v_off = 0
    for pc, _tr, _tm, _em in prims:
        all_pos.append(pc.pos)
        all_nrm.append(pc.nrm)
        all_uv.append(pc.uv)
        all_tris.append(pc.tris + v_off)
        v_off += len(pc.pos)
    return Piece(
        np.concatenate(all_pos, axis=0).astype(np.float32),
        np.concatenate(all_nrm, axis=0).astype(np.float32),
        np.concatenate(all_uv, axis=0).astype(np.float32),
        np.concatenate(all_tris, axis=0).astype(np.uint32),
    )


def maybe_override_from_glb(model: Model, custom_dir: str = "assets/custom_glb") -> Model:
    glb_path = os.path.join(custom_dir, f"{model.id}.glb")
    if not os.path.isfile(glb_path):
        return model

    ground_min_y = model.category in (
        params.CAT_INFANTRY,
        params.CAT_VEHICLE,
        params.CAT_BUILDING,
        params.CAT_PROP,
        params.CAT_RESOURCE,
    )
    prim_list = load_glb_primitives(glb_path, model.target_dim_m, ground_min_y=ground_min_y)
    rig = Rig()
    p_main = rig.add_part("main", (0.0, 0.0, 0.0), parent=-1)

    parts: list[Part] = []
    total_lod0_tris = 0
    for idx_p, (pc0, trim_name, is_team, is_emissive) in enumerate(prim_list):
        pc1 = decimate_piece(pc0, 0.45)
        pc2 = decimate_piece(pc0, 0.18)
        lod_chain = (pc0, pc1, pc2)
        total_lod0_tris += len(pc0.tris)

        def _make_piece(lod: int, chain=lod_chain) -> Piece:
            return chain[min(max(lod, 0), 2)]

        parts.append(
            Part(
                part=p_main,
                make=_make_piece,
                pos=(0.0, 0.0, 0.0),
                rot_deg=(0.0, 0.0, 0.0),
                mirror_z=False,
                trim=trim_name,
                team=is_team,
                emissive=is_emissive,
                keep=True,
                name=f"glb_prim_{idx_p}",
            )
        )

    sidecar_path = os.path.join(custom_dir, f"{model.id}.json")
    sidecar_hps = load_hardpoint_sidecar(sidecar_path, part_idx=p_main)
    hardpoints = sidecar_hps if sidecar_hps else list(model.hardpoints)

    print(f"[glb] Overrode {model.id} from {glb_path} ({total_lod0_tris} tris, {len(parts)} prims, {len(hardpoints)} hps)")
    return Model(
        model.id,
        category=model.category,
        target_dim_m=model.target_dim_m,
        parts=parts,
        rig=rig,
        hardpoints=hardpoints,
    )
