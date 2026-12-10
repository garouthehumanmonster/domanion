"""import_glb.py - Zero-dependency glTF 2.0 (.glb) mesh importer for DOMINION 2026 model_baker.

Drop any .glb file (e.g. from Kenney Medieval Kit, Quaternius, or Blender) into:
    assets/custom_glb/<model_id>.glb
(for example: assets/custom_glb/bld_city_center_a.glb)
and run:
    python tools/model_baker/bake_models.py --no-preview

The importer parses the glTF 2.0 JSON + BIN chunks, triangulates all mesh primitives,
normalizes scale and grounding to match the model's target_dim_m (min_y = 0.0), and
packs it directly into models_2026.mdbin for GPU-instanced rendering.
"""

from __future__ import annotations

import json
import os
import struct
import numpy as np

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
    v0 = pos[tris[:, 0]]
    v1 = pos[tris[:, 1]]
    v2 = pos[tris[:, 2]]
    fn = np.cross(v1 - v0, v2 - v0)
    for k in range(3):
        np.add.at(nrm, tris[:, k], fn)
    lens = np.linalg.norm(nrm, axis=1, keepdims=True)
    nrm = np.where(lens > 1e-6, nrm / np.maximum(lens, 1e-6), np.array([0.0, 1.0, 0.0], dtype=np.float32))
    return nrm.astype(np.float32)


def load_glb_piece(glb_path: str, target_dim_m: float) -> Piece:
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

    all_pos, all_nrm, all_uv, all_tris = [], [], [], []
    v_offset = 0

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

            all_pos.append(p)
            all_nrm.append(n)
            all_uv.append(uv)
            all_tris.append(idx + v_offset)
            v_offset += n_v

    if not all_pos:
        raise ValueError(f"{glb_path}: no triangulated mesh primitives found")

    pos = np.concatenate(all_pos, axis=0)
    nrm = np.concatenate(all_nrm, axis=0)
    uv = np.concatenate(all_uv, axis=0)
    tris = np.concatenate(all_tris, axis=0).astype(np.uint32)

    # Normalize center in XZ, ground min_y = 0.0, and scale largest extent to target_dim_m
    bmin = np.min(pos, axis=0)
    bmax = np.max(pos, axis=0)
    ext = bmax - bmin
    largest = float(np.max(ext))
    scale = (target_dim_m / largest) if largest > 1e-5 else 1.0

    pos[:, 0] = (pos[:, 0] - 0.5 * (bmin[0] + bmax[0])) * scale
    pos[:, 1] = (pos[:, 1] - bmin[1]) * scale
    pos[:, 2] = (pos[:, 2] - 0.5 * (bmin[2] + bmax[2])) * scale
    return Piece(pos.astype(np.float32), nrm.astype(np.float32), uv.astype(np.float32), tris)


def maybe_override_from_glb(model: Model, custom_dir: str = "assets/custom_glb") -> Model:
    glb_path = os.path.join(custom_dir, f"{model.id}.glb")
    if not os.path.isfile(glb_path):
        return model
    piece = load_glb_piece(glb_path, model.target_dim_m)
    rig = Rig()
    p_main = rig.add_part("main", (0.0, 0.0, 0.0), parent=-1)

    def _make_piece(_lod: int) -> Piece:
        return piece

    parts = [Part(part=p_main, make=_make_piece, pos=(0.0, 0.0, 0.0), rot_deg=(0.0, 0.0, 0.0),
                  mirror_z=False, trim="stone_block", keep=True, name="glb_mesh")]
    print(f"[glb] Overrode {model.id} from {glb_path} ({len(piece.tris)} tris)")
    return Model(model.id, category=model.category, target_dim_m=model.target_dim_m,
                 parts=parts, rig=rig, hardpoints=list(model.hardpoints))
