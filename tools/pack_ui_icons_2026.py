#!/usr/bin/env python3
"""pack_ui_icons_2026.py - Packs locked 2D icon studio sheets into a 1024x1024 8x8 HUD atlas.

Outputs:
  assets/source/ui_icons_2026.ppm (runtime P6 texture loaded into TEX_HUD_ART, 4 MiB RGBA8)
  assets/source/ui_icons_2026.png (visual inspection contact sheet)
"""

from pathlib import Path
import sys
import numpy as np
from PIL import Image

ATLAS_DIM = 1024
GRID_N = 8
CELL_PX = ATLAS_DIM // GRID_N  # 128
PAD_PX = 10
BG_RGB = np.array([12, 14, 19], dtype=np.uint8)  # #0c0e13

GEN_DIR = Path(__file__).resolve().parent.parent / "assets" / "source" / "source_sheets"

SHEETS = {
    "resources":  (GEN_DIR / "watermarked_img_14201245721530690227.png", 1, 6),
    "tactical":   (GEN_DIR / "watermarked_img_10720514227711460147.png", 1, 6),
    "weather":    (GEN_DIR / "watermarked_img_17643351885041467841.png", 1, 6),
    "commands":   (GEN_DIR / "watermarked_img_7114279645088065582.png",  1, 6),
    "ages":       (GEN_DIR / "watermarked_img_932159746919186669.png",   2, 4),
    "senate":     (GEN_DIR / "watermarked_img_5585176377132900591.png",  1, 6),
    "library":    (GEN_DIR / "watermarked_img_10244793462669846001.png", 1, 6),
    "diplomacy":  (GEN_DIR / "watermarked_img_5372970219884508237.png",  1, 6),
    "wonders":    (GEN_DIR / "watermarked_img_2851539014427723510.png",  1, 6),
    "units_a":    (GEN_DIR / "watermarked_img_11083635409765566167.png", 1, 6),
    "units_b":    (GEN_DIR / "watermarked_img_16854266965472956179.png", 1, 6),
}


def slice_sheet(path: Path, rows: int, cols: int) -> list[Image.Image]:
    """Slice a studio sheet cleanly into rows*cols tight-cropped centered icons."""
    img = Image.open(path).convert("RGB")
    arr = np.asarray(img, dtype=np.int16)
    h, w, _ = arr.shape

    # Mask out bottom-right Gemini sparkle watermark (last 10% x, last 18% y)
    bg = np.median(arr[:16, :16, :].reshape(-1, 3), axis=0)
    dist = np.abs(arr - bg).max(axis=2)
    fg = dist > 22
    fg[int(h * 0.80):, int(w * 0.88):] = False

    icons: list[Image.Image] = []
    row_h = h / rows
    for r in range(rows):
        y0 = int(round(r * row_h))
        y1 = int(round((r + 1) * row_h))
        row_fg = fg[y0:y1, :]
        # Find contiguous horizontal foreground spans (islands) in this row
        col_has = row_fg.sum(axis=0) >= 3
        spans: list[tuple[int, int]] = []
        in_span = False
        s0 = 0
        for x in range(w):
            if col_has[x] and not in_span:
                in_span = True
                s0 = x
            elif not col_has[x] and in_span:
                in_span = False
                if (x - s0) >= 16:
                    spans.append((s0, x))
        if in_span and (w - s0) >= 16:
            spans.append((s0, w))
        # Merge spans that belong to the same icon if > cols (merge closest gap)
        while len(spans) > cols:
            best_i = min(range(len(spans) - 1), key=lambda i: spans[i + 1][0] - spans[i][1])
            spans[best_i] = (spans[best_i][0], spans[best_i + 1][1])
            spans.pop(best_i + 1)
        if len(spans) != cols:
            # Fallback to uniform columns if icons touch
            col_w = w / cols
            spans = [(int(round(c * col_w)), int(round((c + 1) * col_w))) for c in range(cols)]
        for c, (x0, x1) in enumerate(spans):
            sub_fg = fg[y0:y1, x0:x1]
            ys, xs = np.nonzero(sub_fg)
            if len(xs) < 20:
                raise RuntimeError(f"Empty icon cell ({r},{c}) in {path.name}")
            bx0 = x0 + int(xs.min())
            bx1 = x0 + int(xs.max()) + 1
            by0 = y0 + int(ys.min())
            by1 = y0 + int(ys.max()) + 1
            crop = img.crop((bx0, by0, bx1, by1))

            # Fit into CELL_PX x CELL_PX with PAD_PX margin on #0c0e13
            max_side = CELL_PX - 2 * PAD_PX
            cw, ch = crop.size
            scale = min(max_side / cw, max_side / ch)
            nw = max(1, int(round(cw * scale)))
            nh = max(1, int(round(ch * scale)))
            resized = crop.resize((nw, nh), Image.Resampling.LANCZOS)

            cell = Image.new("RGB", (CELL_PX, CELL_PX), tuple(int(v) for v in BG_RGB))
            ox = (CELL_PX - nw) // 2
            oy = (CELL_PX - nh) // 2
            cell.paste(resized, (ox, oy))
            icons.append(cell)
    return icons


def main() -> int:
    sliced = {}
    for key, (path, rows, cols) in SHEETS.items():
        if not path.exists():
            print(f"ERROR: missing sheet {path}", file=sys.stderr)
            return 1
        sliced[key] = slice_sheet(path, rows, cols)

    # Exact 8x8 = 64-cell deterministic atlas layout matching HudArtCell in hud_renderer.hpp
    layout: list[Image.Image] = [
        # Row 0 (0..7): 6 Resources + TownAlarm + ArmageddonClock
        sliced["resources"][0],  # 0: Food
        sliced["resources"][1],  # 1: Timber
        sliced["resources"][2],  # 2: Metal
        sliced["resources"][3],  # 3: Oil
        sliced["resources"][4],  # 4: Wealth
        sliced["resources"][5],  # 5: Knowledge
        sliced["tactical"][3],   # 6: TownAlarm
        sliced["weather"][5],    # 7: ArmageddonClock
        # Row 1 (8..15): 5 Tactical + CarrierAir + Clear/Rain
        sliced["tactical"][0],   # 8: HighGround
        sliced["tactical"][1],   # 9: CraterCover
        sliced["tactical"][2],   # 10: Entrenched
        sliced["tactical"][4],   # 11: GeneralCmd
        sliced["tactical"][5],   # 12: SpyEspionage
        sliced["weather"][4],    # 13: CarrierAir
        sliced["weather"][0],    # 14: WeatherClear
        sliced["weather"][1],    # 15: WeatherRain
        # Row 2 (16..23): Blizzard/Fog + 6 Command Stencils
        sliced["weather"][2],    # 16: WeatherBlizzard
        sliced["weather"][3],    # 17: WeatherFog
        sliced["commands"][0],   # 18: CmdAttackMove
        sliced["commands"][1],   # 19: CmdHoldGround
        sliced["commands"][2],   # 20: CmdForcedMarch
        sliced["commands"][3],   # 21: CmdAmbush
        sliced["commands"][4],   # 22: CmdSpyBribe
        sliced["commands"][5],   # 23: CmdArmedMilitia
        # Row 3 (24..31): 8-Age Era Crests
        *sliced["ages"][0:8],
        # Row 4 (32..39): 6 Senate Ideologies + AgeAdvance + SupplyLogistics
        *sliced["senate"][0:6],
        sliced["library"][4],    # 38: AgeAdvance
        sliced["library"][5],    # 39: SupplyLogistics
        # Row 5 (40..47): 4 Library Tracks + 4 Diplomacy/CTW
        *sliced["library"][0:4],
        *sliced["diplomacy"][0:4],
        # Row 6 (48..55): 2 CTW + 6 National Wonders
        sliced["diplomacy"][4],  # 48: CtwStrategicNuke
        sliced["diplomacy"][5],  # 49: CtwRaze
        *sliced["wonders"][0:6],
        # Row 7 (56..63): 8 Signature Nation Unique Units
        *sliced["units_a"][0:6],
        sliced["units_b"][0],    # 62: AmericanMarine
        sliced["units_b"][5],    # 63: RussianKatyusha
    ]
    assert len(layout) == 64

    atlas = Image.new("RGB", (ATLAS_DIM, ATLAS_DIM), tuple(int(v) for v in BG_RGB))
    for idx, tile in enumerate(layout):
        r = idx // GRID_N
        c = idx % GRID_N
        atlas.paste(tile, (c * CELL_PX, r * CELL_PX))

    out_dir = Path("assets/source")
    out_dir.mkdir(parents=True, exist_ok=True)
    png_path = out_dir / "ui_icons_2026.png"
    ppm_path = out_dir / "ui_icons_2026.ppm"

    atlas.save(png_path)
    raw = np.asarray(atlas, dtype=np.uint8).tobytes()
    with open(ppm_path, "wb") as f:
        f.write(f"P6\n{ATLAS_DIM} {ATLAS_DIM}\n255\n".encode("ascii"))
        f.write(raw)

    print(f"Packed 64 icons -> {ppm_path} ({ppm_path.stat().st_size} bytes) & {png_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
