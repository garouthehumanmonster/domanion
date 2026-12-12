"""terrain_tiles.py - Procedural 1024x1024 high-frequency terrain tile generation (8 layers)."""

import os
import sys
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from asset_common.noise import grid, pfbm
from asset_common.hashing import fnv1a64
from trim_paint import height_to_normal

TERRAIN_TILE_SIZE = 1024
TERRAIN_TILE_MIPS = 11

TERRAIN_LAYERS = [
    # id, name, c1, c2, rough, norm_strength
    (0, "seabed", (114, 108, 86), (86, 82, 66), 0.90, 0.65),
    (1, "beach", (226, 210, 166), (192, 174, 130), 0.88, 0.95),
    (2, "grass", (82, 152, 48), (50, 114, 34), 0.84, 1.05),
    (3, "forest_floor", (52, 82, 34), (36, 52, 24), 0.88, 1.05),
    (4, "arid", (198, 166, 106), (164, 132, 78), 0.92, 1.00),
    (5, "tundra", (176, 184, 174), (136, 146, 138), 0.80, 0.95),
    (6, "rock", (124, 120, 112), (84, 80, 76), 0.84, 1.25),
    (7, "cliff", (94, 88, 80), (58, 54, 48), 0.84, 1.45),
]


def paint_terrain_layer(idx: int):
    """Paint a single 1024x1024 terrain layer: returns (albedo, normal_xy, rh)."""
    assert 0 <= idx < 8
    size = TERRAIN_TILE_SIZE
    t_id, name, c1_spec, c2_spec, rough_base, norm_str = TERRAIN_LAYERS[idx]
    seed = fnv1a64(f"terrain_{name}") & 0xFFFFFFFF

    gx4, gy4 = grid(size, 4, 4)
    gx8, gy8 = grid(size, 8, 8)
    gx16, gy16 = grid(size, 16, 16)
    gx32, gy32 = grid(size, 32, 32)
    gx64, gy64 = grid(size, 64, 64)

    n_base = pfbm(gx4, gy4, 4, 4, seed, 5)
    detail = pfbm(gx32, gy32, 32, 32, seed + 1, 3)
    micro = pfbm(gx64, gy64, 64, 64, seed + 7, 2)

    c1 = np.array(c1_spec, dtype=np.float32) / 255.0
    c2 = np.array(c2_spec, dtype=np.float32) / 255.0

    albedo = (c1[None, None, :] * (1.0 - n_base[:, :, None]) + c2[None, None, :] * n_base[:, :, None]) * (
        1.0 + 0.14 * (detail[:, :, None] - 0.5) + 0.09 * (micro[:, :, None] - 0.5)
    )

    # Feature-specific high-frequency height and albedo modulation
    if name == "seabed":
        # Current ripples + fine silt & scattered pebbles
        wave = np.sin(gx8 * (2.0 * np.pi) + 0.45 * np.sin(gy8 * (2.0 * np.pi))) * 0.35 + 0.5
        n_sub = pfbm(gx16, gy16, 16, 16, seed + 2, 3)
        pebbles = np.clip((micro - 0.62) / 0.25, 0.0, 1.0)
        albedo = albedo * (1.0 - 0.14 * pebbles[:, :, None])
        raw_h = 0.52 * wave + 0.33 * n_sub + 0.15 * pebbles

    elif name == "beach":
        # Wind-rippled sand + crisp shell/pebble speckle
        dune = pfbm(gx4, gy4, 4, 4, seed + 2, 3)
        sand = pfbm(gx32, gy32, 32, 32, seed + 3, 2)
        pebbles = np.clip((micro - 0.68) / 0.20, 0.0, 1.0)
        pebble_col = np.array([154, 142, 118], dtype=np.float32) / 255.0
        albedo = albedo * (1.0 - 0.55 * pebbles[:, :, None]) + pebble_col[None, None, :] * (0.55 * pebbles[:, :, None])
        raw_h = 0.42 * dune + 0.38 * sand + 0.20 * pebbles

    elif name == "grass":
        # Crisp directional grass blades, lush clover clusters & micro-tuft relief
        gx_clump, gy_clump = grid(size, 16, 8)
        gx_blade, gy_blade = grid(size, 64, 32)
        clumps = pfbm(gx_clump, gy_clump, 16, 8, seed + 2, 4)
        blades = pfbm(gx_blade, gy_blade, 64, 32, seed + 4, 2)
        clover = np.clip((pfbm(gx16, gy16, 16, 16, seed + 5, 3) - 0.54) / 0.28, 0.0, 1.0)
        clover_col = np.array([104, 174, 58], dtype=np.float32) / 255.0
        albedo = albedo * (1.0 - 0.38 * clover[:, :, None]) + clover_col[None, None, :] * (0.38 * clover[:, :, None])
        albedo = albedo * (0.90 + 0.22 * blades[:, :, None])
        raw_h = 0.50 * clumps + 0.35 * blades + 0.15 * micro

    elif name == "forest_floor":
        # Rich leaf litter blotches, moss beds & fine twigs/pebbles
        blotches = pfbm(gx16, gy16, 16, 16, seed + 2, 3)
        litter_col = np.array([92, 66, 38], dtype=np.float32) / 255.0
        moss_col = np.array([48, 96, 34], dtype=np.float32) / 255.0
        mask = np.clip((blotches - 0.54) / 0.20, 0.0, 1.0)[:, :, None]
        moss_mask = np.clip((0.44 - blotches) / 0.20, 0.0, 1.0)[:, :, None]
        albedo = albedo * (1.0 - mask) + litter_col[None, None, :] * mask
        albedo = albedo * (1.0 - 0.45 * moss_mask) + moss_col[None, None, :] * (0.45 * moss_mask)
        raw_h = 0.65 * blotches + 0.35 * micro

    elif name == "arid":
        # Cracked-earth polygons + fine desert gravel
        cracks = 1.0 - np.abs(2.0 * pfbm(gx8, gy8, 8, 8, seed + 2, 4) - 1.0)
        fine_cracks = 1.0 - np.abs(2.0 * pfbm(gx32, gy32, 32, 32, seed + 4, 2) - 1.0)
        albedo = albedo * (0.78 + 0.22 * cracks[:, :, None])
        raw_h = 0.68 * cracks + 0.20 * fine_cracks + 0.12 * micro

    elif name == "tundra":
        # Snow patches (235, 240, 245) + frosted lichen & pebbles
        snow_noise = pfbm(gx8, gy8, 8, 8, seed + 2, 4)
        snow_col = np.array([235, 240, 245], dtype=np.float32) / 255.0
        snow_mask = np.clip((snow_noise - 0.58) / 0.16, 0.0, 1.0)[:, :, None]
        albedo = albedo * (1.0 - snow_mask) + snow_col[None, None, :] * snow_mask
        raw_h = 0.72 * snow_noise + 0.28 * micro

    elif name == "rock":
        # Stratified slate + sharp fracture cracks + stone grain
        strata = np.sin(gy16 * (2.0 * np.pi) + 0.6 * pfbm(gx8, gy8, 8, 8, seed + 5, 2)) * 0.28 + 0.5
        cracks = 1.0 - np.abs(2.0 * pfbm(gx16, gy16, 16, 16, seed + 2, 4) - 1.0)
        albedo = albedo * (0.82 + 0.28 * strata[:, :, None])
        raw_h = 0.42 * strata + 0.40 * cracks + 0.18 * micro

    elif name == "cliff":
        # Strong horizontal sedimentary strata + vertical fracture fissures
        warp = pfbm(gx8, gy16, 8, 16, seed + 2, 3)
        strata = np.sin(gy32 * (2.0 * np.pi) + 1.8 * warp) * 0.42 + 0.5
        fissures = 1.0 - np.abs(2.0 * pfbm(gx16, gy32, 16, 32, seed + 4, 3) - 1.0)
        albedo = albedo * (0.76 + 0.34 * strata[:, :, None])
        raw_h = 0.54 * strata + 0.30 * fissures + 0.16 * micro
    else:
        raw_h = n_base

    # Normalize height so that 1st-99th percentile spans >= 0.5 of [0, 1]
    q01, q99 = np.quantile(raw_h.astype(np.float64), [0.01, 0.99])
    span = q99 - q01
    if span < 0.52:
        mid = (q01 + q99) * 0.5
        target_span = 0.56
        norm_h = (raw_h - mid) * (target_span / max(1e-6, span)) + 0.5
    else:
        norm_h = (raw_h - q01) / max(1e-6, span) * 0.6 + 0.2
    norm_h = np.clip(norm_h, 0.0, 1.0)

    # Compute normal
    normal = height_to_normal(norm_h, norm_str)
    normal_xy = np.rint(np.clip(normal[..., :2] * 0.5 + 0.5, 0.0, 1.0) * 255.0).astype(np.uint8)

    # Ensure reconstructed nz >= 0.6 - 1e-6 after uint8 quantization
    for _ in range(3):
        nx = normal_xy[..., 0].astype(float) / 255.0 * 2.0 - 1.0
        ny = normal_xy[..., 1].astype(float) / 255.0 * 2.0 - 1.0
        bad = (nx * nx + ny * ny) > 0.64
        if not np.any(bad):
            break
        normal_xy[..., 0] = np.where(bad & (normal_xy[..., 0] > 128), normal_xy[..., 0] - 1, normal_xy[..., 0])
        normal_xy[..., 0] = np.where(bad & (normal_xy[..., 0] < 128), normal_xy[..., 0] + 1, normal_xy[..., 0])
        normal_xy[..., 1] = np.where(bad & (normal_xy[..., 1] > 128), normal_xy[..., 1] - 1, normal_xy[..., 1])
        normal_xy[..., 1] = np.where(bad & (normal_xy[..., 1] < 128), normal_xy[..., 1] + 1, normal_xy[..., 1])

    # Roughness
    rough = np.clip(rough_base + 0.06 * (detail - 0.5) + 0.03 * (micro - 0.5), 0.0, 1.0)
    rough_byte = np.rint(rough * 255.0).astype(np.uint8)
    height_byte = np.rint(norm_h * 255.0).astype(np.uint8)

    albedo_byte = np.rint(np.clip(albedo, 0.0, 1.0) * 255.0).astype(np.uint8)

    rh_byte = np.zeros((size, size, 3), dtype=np.uint8)
    rh_byte[..., 0] = height_byte
    rh_byte[..., 1] = rough_byte
    rh_byte[..., 2] = 0

    return albedo_byte, normal_xy, rh_byte


def build_terrain():
    """Build all 8 terrain layers (1024x1024): returns (albedo, normal_xy, rh) stacked along axis 0."""
    albedos = []
    normals = []
    rhs = []

    for i in range(8):
        alb, nxy, rh = paint_terrain_layer(i)
        albedos.append(alb)
        normals.append(nxy)
        rhs.append(rh)

    return (
        np.stack(albedos, axis=0),
        np.stack(normals, axis=0),
        np.stack(rhs, axis=0),
    )
