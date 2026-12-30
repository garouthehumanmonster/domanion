"""vfx_effects.py - Procedural flipbook frame renderers for 12 VFX effects."""

import os
import sys
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from asset_common.noise import afbm, smoothstep
from asset_common.hashing import fnv1a64
from asset_common.rng import Rng

EFFECTS = [
    (0, "fire_explosion", "once"),
    (1, "smoke_puff", "once"),
    (2, "muzzle_flash", "once"),
    (3, "dust_cloud", "once"),
    (4, "spark_burst", "once"),
    (5, "shockwave_ring", "once"),
    (6, "fire_loop", "loop"),
    (7, "smoke_loop", "loop"),
    (8, "laser_impact", "once"),
    (9, "emp_pulse", "once"),
    (10, "debris_chunks", "once"),
    (11, "nuke_mushroom", "once"),
]

N = 128
_coords = ((np.arange(N, dtype=np.float32) + 0.5) / float(N)) * 2.0 - 1.0
GRID_X, GRID_Y = np.meshgrid(_coords, _coords)
GRID_R = np.sqrt(GRID_X * GRID_X + GRID_Y * GRID_Y)
GRID_A = np.arctan2(GRID_Y, GRID_X)
EDGE_MASK = 1.0 - smoothstep(0.80, 0.96, np.maximum(np.abs(GRID_X), np.abs(GRID_Y)))


def _multi_lobe_dist(x: np.ndarray, y: np.ndarray, lobes) -> np.ndarray:
    """Compute minimum normalized elliptical distance across a list of (cx, cy, rx, ry) lobes."""
    d_min = np.full(x.shape, 1e6, dtype=np.float32)
    for cx, cy, rx, ry in lobes:
        dx = (x - cx) / rx
        dy = (y - cy) / ry
        d_lobe = np.sqrt(dx * dx + dy * dy)
        d_min = np.minimum(d_min, d_lobe)
    return d_min


def render_frame(effect_id: int, t: float) -> np.ndarray:
    """Render a single 128x128 premultiplied RGBA frame for the given effect and normalized time t."""
    if effect_id < 0 or effect_id >= 12:
        return np.zeros((128, 128, 4), dtype=np.float32)

    _, name, kind = EFFECTS[effect_id]
    s = fnv1a64(name) & 0xFFFFFFFF
    t = float(np.clip(t, 0.0, 1.0))

    X, Y, R, A = GRID_X, GRID_Y, GRID_R, GRID_A

    if effect_id == 0:  # fire_explosion (warmer, grounded RoN:EE fire palette)
        fade = float((1.0 - t) ** 1.25)
        r0 = 0.22 + 0.54 * float(np.sqrt(t))
        w = afbm(X * 3.2, (Y + 0.30 * t) * 3.2, s, 3)
        d = R - (r0 + 0.14 * (w - 0.5))
        alpha = (1.0 - smoothstep(-0.08, 0.14, d)) * fade * 0.95
        c_core = np.array([1.00, 0.94, 0.74], dtype=np.float32)
        c_mid = np.array([0.94, 0.58, 0.22], dtype=np.float32)
        c_edge = np.array([0.42, 0.16, 0.07], dtype=np.float32)
        r_norm = np.clip((R + 0.08 * (w - 0.5)) / max(1e-4, r0), 0.0, 1.0)[:, :, None]
        color = np.where(
            r_norm < 0.42,
            c_core * (1.0 - r_norm / 0.42) + c_mid * (r_norm / 0.42),
            c_mid * (1.0 - (r_norm - 0.42) / 0.58) + c_edge * ((r_norm - 0.42) / 0.58),
        )

    elif effect_id == 1:  # smoke_puff (lush billowing multi-lobe plume, neutral RGB for clean tinting)
        fade = float((1.0 - t) ** 1.05)
        lobes = [
            (0.00, 0.04 - 0.08 * t, 0.48 + 0.12 * t, 0.48 + 0.12 * t),
            (-0.28 - 0.08 * t, 0.18 - 0.06 * t, 0.36 + 0.10 * t, 0.34 + 0.09 * t),
            (0.29 + 0.08 * t, 0.16 - 0.06 * t, 0.36 + 0.10 * t, 0.34 + 0.09 * t),
            (-0.22 - 0.06 * t, -0.24 - 0.08 * t, 0.35 + 0.10 * t, 0.35 + 0.10 * t),
            (0.22 + 0.06 * t, -0.22 - 0.08 * t, 0.35 + 0.10 * t, 0.35 + 0.10 * t),
        ]
        d_min = _multi_lobe_dist(X, Y, lobes)
        w = afbm(X * 3.0, (Y + 0.55 * t) * 3.0, s, 3)
        w_detail = afbm(X * 5.0 + 2.3, (Y + 0.65 * t) * 5.0 - 1.1, s ^ 0x4C2A, 2)
        d_eff = d_min + 0.28 * (w - 0.5)
        density = 1.0 - smoothstep(0.28, 1.15, d_eff)
        alpha = density * (0.76 + 0.24 * w_detail) * fade * 0.92
        shade = np.clip(0.98 - 0.06 * X - 0.07 * Y + 0.06 * (w - 0.5), 0.88, 1.05)[:, :, None]
        color = np.array([0.88, 0.88, 0.90], dtype=np.float32) * shade

    elif effect_id == 2:  # muzzle_flash
        fade = float(max(0.0, 1.0 - t / 0.5) ** 2.0)
        spikes = np.maximum(0.0, np.cos(6.0 * A)) ** 3.0
        r_star = 0.10 + 0.45 * spikes
        alpha = np.clip(1.0 - (R - r_star) / 0.06, 0.0, 1.0) * fade
        color = np.full((128, 128, 3), [1.0, 0.95, 0.5], dtype=np.float32)

    elif effect_id == 3:  # dust_cloud (billowy multi-lobe FBM cloud, full-bodied from f0-f4)
        fade = float((1.0 - t) ** 1.15)
        lobes = [
            (0.00, 0.02 - 0.05 * t, 0.50 + 0.12 * t, 0.44 + 0.11 * t),
            (-0.34 - 0.07 * t, 0.12 - 0.03 * t, 0.38 + 0.09 * t, 0.34 + 0.08 * t),
            (0.34 + 0.07 * t, 0.10 - 0.03 * t, 0.38 + 0.09 * t, 0.34 + 0.08 * t),
            (-0.21 - 0.05 * t, -0.25 - 0.05 * t, 0.35 + 0.09 * t, 0.33 + 0.08 * t),
            (0.22 + 0.05 * t, -0.23 - 0.05 * t, 0.35 + 0.09 * t, 0.33 + 0.08 * t),
        ]
        d_min = _multi_lobe_dist(X, Y, lobes)
        w = afbm(X * 2.8, (Y + 0.40 * t) * 2.8, s, 3)
        w_detail = afbm(X * 4.8 - 1.7, (Y + 0.50 * t) * 4.8 + 2.1, s ^ 0x3F1B, 2)
        d_eff = d_min + 0.28 * (w - 0.5)
        density = 1.0 - smoothstep(0.30, 1.15, d_eff)
        alpha = density * (0.76 + 0.24 * w_detail) * fade * 0.94
        shade = np.clip(0.99 - 0.05 * X - 0.06 * Y + 0.05 * (w - 0.5), 0.89, 1.05)[:, :, None]
        color = np.array([0.92, 0.89, 0.82], dtype=np.float32) * shade

    elif effect_id == 4:  # spark_burst (warmer RoN:EE ember/spark palette)
        fade = float((1.0 - t) ** 1.3)
        rng = Rng(s)
        flash = np.clip(1.0 - R / 0.35, 0.0, 1.0) * float(max(0.0, 1.0 - t * 2.0))
        alpha = flash
        for _ in range(24):
            ang = rng.uniform() * (2.0 * np.pi)
            spd = 0.45 + 0.40 * rng.uniform()
            cx = spd * t * np.cos(ang)
            cy = spd * t * np.sin(ang)
            tail_t = max(0.0, t - 0.25)
            tx = spd * tail_t * np.cos(ang)
            ty = spd * tail_t * np.sin(ang)
            vx, vy = cx - tx, cy - ty
            vlen2 = vx * vx + vy * vy
            if vlen2 > 1e-6:
                proj = np.clip(((X - tx) * vx + (Y - ty) * vy) / vlen2, 0.0, 1.0)
                px = tx + proj * vx
                py = ty + proj * vy
                d2 = (X - px) ** 2.0 + (Y - py) ** 2.0
            else:
                d2 = (X - cx) ** 2.0 + (Y - cy) ** 2.0
            alpha = np.maximum(alpha, np.clip(1.0 - np.sqrt(d2) / 0.055, 0.0, 1.0))
        alpha = alpha * fade * 0.95
        c_hot = np.array([1.00, 0.94, 0.72], dtype=np.float32)
        c_ember = np.array([0.92, 0.64, 0.30], dtype=np.float32)
        r_mix = np.clip(R / 0.85, 0.0, 1.0)[:, :, None]
        color = c_hot * (1.0 - r_mix) + c_ember * r_mix

    elif effect_id == 5:  # shockwave_ring
        fade = float((1.0 - t) ** 1.2)
        r_ring = 0.08 + 0.60 * t
        width = 0.08 + 0.10 * t
        dr = np.abs(R - r_ring)
        ring = np.clip(1.0 - dr / width, 0.0, 1.0)
        wash = np.clip(1.0 - R / max(1e-4, r_ring), 0.0, 1.0) * 0.25
        alpha = np.maximum(ring, wash) * fade * 0.95
        color = np.full((128, 128, 3), [0.85, 0.92, 1.0], dtype=np.float32)

    elif effect_id == 6:  # fire_loop
        def flame_p(st):
            y_scrolled = Y + st * 2.5
            w = afbm(X * 4.0, y_scrolled * 4.0, s, 3)
            col_w = np.clip(0.40 * (0.8 - Y * 0.5), 0.05, 0.6)
            d = np.abs(X) - col_w * (0.6 + 0.5 * w)
            a = np.clip(1.0 - d / 0.08, 0.0, 1.0) * np.clip(1.2 - Y, 0.0, 1.0) * np.clip(Y + 0.8, 0.0, 1.0)
            return a

        a0 = flame_p(t)
        a1 = flame_p(t - 1.0)
        alpha = ((1.0 - t) * a0 + t * a1) * 0.95
        c_core = np.array([1.0, 0.9, 0.4], dtype=np.float32)
        c_edge = np.array([0.9, 0.25, 0.02], dtype=np.float32)
        x_norm = np.clip(np.abs(X) / 0.3, 0.0, 1.0)[:, :, None]
        color = c_core * (1.0 - x_norm) + c_edge * x_norm

    elif effect_id == 7:  # smoke_loop (lush curling billowing plume, bright neutral RGB)
        def smoke_p(st):
            y_scrolled = Y + st * 2.2
            x_curl = X + 0.14 * np.sin(y_scrolled * 2.8)
            w = afbm(x_curl * 2.8, y_scrolled * 2.8, s, 3)
            w2 = afbm(x_curl * 5.0 + 3.1, y_scrolled * 5.0 - 1.7, s ^ 0x5A3C, 2)
            col_w = np.clip(0.56 * (1.02 - Y * 0.26), 0.36, 0.76)
            d = np.abs(x_curl) / col_w + 0.34 * (w - 0.5)
            body = 1.0 - smoothstep(0.32, 1.12, d)
            v_env = smoothstep(-0.92, -0.58, Y) * (1.0 - smoothstep(0.58, 0.92, Y))
            return body * v_env * (0.76 + 0.24 * w2)

        a0 = smoke_p(t)
        a1 = smoke_p(t - 1.0)
        alpha = ((1.0 - t) * a0 + t * a1) * 0.90
        shade = np.clip(0.98 - 0.06 * X - 0.06 * Y, 0.89, 1.05)[:, :, None]
        color = np.array([0.88, 0.88, 0.90], dtype=np.float32) * shade

    elif effect_id == 8:  # laser_impact
        fade = float((1.0 - t) ** 1.1)
        r_core = 0.18 * (1.0 - t)
        core = np.clip(1.0 - R / max(1e-4, r_core), 0.0, 1.0)
        glow = np.clip(1.0 / (1.0 + (R / 0.28) ** 2.0) - 0.15, 0.0, 1.0) * 0.65 * float(max(0.0, 1.0 - t * 2.0))
        ring_r = 0.08 + 0.65 * t
        ring = np.clip(1.0 - np.abs(R - ring_r) / (0.09 + 0.05 * t), 0.0, 1.0) * 0.85
        alpha = np.maximum(np.maximum(core, glow), ring) * fade * 0.95
        color = np.full((128, 128, 3), [0.4, 0.9, 1.0], dtype=np.float32)

    elif effect_id == 9:  # emp_pulse
        fade = float((1.0 - t) ** 1.3)
        r_ring = 0.08 + 0.55 * t
        width = 0.08 + 0.08 * t
        w = afbm(X * 8.0, Y * 8.0, s, 3)
        dr = np.abs(R - r_ring + 0.06 * (w - 0.5))
        ring = np.clip(1.0 - dr / width, 0.0, 1.0)
        glow = np.clip(1.0 - R / max(1e-4, r_ring), 0.0, 1.0) * 0.30
        alpha = np.maximum(ring, glow) * fade * 0.92
        color = np.full((128, 128, 3), [0.35, 0.65, 1.0], dtype=np.float32)

    elif effect_id == 10:  # debris_chunks
        fade = float((1.0 - t) ** 1.1)
        r_dust = 0.12 + 0.45 * t
        w = afbm(X * 3.0, Y * 3.0, s, 3)
        dust = np.clip(1.0 - (R - r_dust + 0.10 * (w - 0.5)) / 0.15, 0.0, 1.0) * 0.45
        alpha = dust
        rng = Rng(s)
        for _ in range(12):
            vx = (rng.uniform() * 2.0 - 1.0) * 0.65
            vy = -rng.uniform() * 0.7 - 0.1
            cx = vx * t
            cy = vy * t + 0.5 * 1.2 * (t * t)
            dx = np.abs(X - cx)
            dy = np.abs(Y - cy)
            box = np.maximum(dx, dy)
            alpha = np.maximum(alpha, np.clip(1.0 - box / 0.05, 0.0, 1.0))
        alpha = alpha * fade * 0.90
        color = np.full((128, 128, 3), [0.30, 0.26, 0.22], dtype=np.float32)

    elif effect_id == 11:  # nuke_mushroom
        fade = float(1.0 - t * t)
        cap_y = -0.15 - 0.15 * t
        r_cap = 0.15 + 0.40 * t
        d_cap = np.sqrt(X * X + ((Y - cap_y) / 0.6) ** 2.0)
        w_cap = afbm(X * 4.0, (Y - cap_y) * 4.0, s, 3)
        cap = np.clip(1.0 - (d_cap - r_cap + 0.08 * (w_cap - 0.5)) / 0.08, 0.0, 1.0)

        stem_w = 0.12 * (1.0 - t * 0.3)
        stem = np.clip(1.0 - np.abs(X) / stem_w, 0.0, 1.0) * np.clip((Y - cap_y) / 0.1, 0.0, 1.0) * np.clip(0.8 - Y, 0.0, 1.0)

        alpha = np.maximum(cap, stem * 0.8) * fade * 0.95
        c_cap = np.array([1.0, 0.6, 0.1], dtype=np.float32)
        c_stem = np.array([0.7, 0.3, 0.05], dtype=np.float32)
        color = np.where(Y[:, :, None] < cap_y + 0.1, c_cap, c_stem)

    else:
        alpha = np.zeros((128, 128), dtype=np.float32)
        color = np.zeros((128, 128, 3), dtype=np.float32)

    # Edge clipping & forcing outermost 2 px to 0
    alpha = alpha * EDGE_MASK
    alpha[:2, :] = 0.0
    alpha[-2:, :] = 0.0
    alpha[:, :2] = 0.0
    alpha[:, -2:] = 0.0

    # If t >= 1.0 on one-shot, force exactly 0
    if kind == "once" and t >= 0.9999:
        alpha[:, :] = 0.0

    alpha = np.clip(alpha, 0.0, 1.0)
    color = np.clip(color, 0.0, 1.0)

    # Premultiply: rgb = color * alpha
    rgb = color * alpha[:, :, None]
    rgb = np.minimum(rgb, alpha[:, :, None])  # enforce rgb <= alpha

    frame = np.concatenate([rgb, alpha[:, :, None]], axis=-1).astype(np.float32)
    return frame
