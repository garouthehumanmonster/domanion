#!/usr/bin/env python3
"""render_hud_icons.py - Renders 3D model catalogue entries directly into 128x128 HUD icons.

Reuses preview.py's orthographic 3/4 studio camera (yaw=35 deg, pitch=30 deg, upper-left key light)
so every 3D unit, building, or Wonder automatically produces a 1:1 matching HUD icon on #0c0e13.
"""

from __future__ import annotations

import argparse
import os
import sys
import numpy as np

THIS_DIR = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, THIS_DIR)
sys.path.insert(0, os.path.dirname(THIS_DIR))

from asset_common.pngio import write_png
import preview
from catalogue import build_catalogue

STUDIO_BG = np.array([12, 14, 19], dtype=np.uint8)  # #0c0e13


def render_model_icon_rgb(model, size_px: int = 128) -> np.ndarray:
    """Render a single 3D Model to a square RGB image on #0c0e13."""
    tile = preview.TILE_SIZE
    canvas = np.zeros((tile, tile, 3), dtype=np.uint8)
    canvas[:, :] = STUDIO_BG
    zbuf = np.full((tile, tile), -1e9, dtype=np.float32)
    preview._render_tile(model, canvas, zbuf, 0, 0)
    if size_px == tile:
        return canvas
    from PIL import Image
    return np.asarray(Image.fromarray(canvas).resize((size_px, size_px), Image.Resampling.LANCZOS), dtype=np.uint8)


def main() -> int:
    ap = argparse.ArgumentParser(description="Bake 3D models into 128x128 studio HUD icons.")
    ap.add_argument("--out-dir", default="build-icons", help="Output directory for rendered PNG icons")
    ap.add_argument("--limit", type=int, default=8, help="Max models to render (0 = all)")
    ap.add_argument("--selftest", action="store_true", help="Render 4 representative 3D models and verify non-empty silhouettes")
    args = ap.parse_args()

    models = build_catalogue()
    if args.selftest:
        sample_ids = [0, 1, 2, 7]
        chosen = [models[i] for i in sample_ids if i < len(models)]
        for idx, m in enumerate(chosen):
            rgb = render_model_icon_rgb(m, 128)
            non_bg = int((np.abs(rgb.astype(np.int16) - STUDIO_BG.astype(np.int16)).max(axis=2) > 8).sum())
            assert rgb.shape == (128, 128, 3), f"Bad icon shape: {rgb.shape}"
            assert non_bg > 200, f"Model {idx} ({m.name}) rendered blank ({non_bg} fg px)"
        print(f"render_hud_icons selftest OK ({len(chosen)} 3D models verified at 128x128)")
        return 0

    os.makedirs(args.out_dir, exist_ok=True)
    count = len(models) if args.limit <= 0 else min(args.limit, len(models))
    for i in range(count):
        m = models[i]
        rgb = render_model_icon_rgb(m, 128)
        out_path = os.path.join(args.out_dir, f"{i:03d}_{m.name}.png")
        write_png(out_path, rgb)
    print(f"Rendered {count} 3D model HUD icons -> {args.out_dir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
