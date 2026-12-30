"""gen_props.py - Procedural generators for Props (4), Resources (7), and Projectiles (6).

Props (Cat 5):
  prop_tree_oak (9m), prop_tree_pine (12m), prop_tree_palm (10m), prop_rock (3.5m)

Resources (Cat 6):
  res_berry_bush (1.6m), res_herd (2.0m), res_gold (3.0m), res_iron (3.2m),
  res_oil (6.0m), res_silicon (3.0m), res_relic (4.0m)

Projectiles (Cat 7):
  proj_arrow (0.9m), proj_shell (0.8m), proj_rocket (2.0m), proj_missile (4.5m),
  proj_hypersonic (6.0m), proj_bomb (2.2m)
"""

import math
import numpy as np

import params
from prims import box, taper_box, cylinder, sphere, wedge, prism, Piece
from meshbuilder import Part, place
from rig import Rig
from anim import sway, bob, pulse, kick, tip, sink, spin
from model import Model, Hardpoint, P


def make_prop(id_str: str, target_dim: float) -> Model:
    rig = Rig()
    s = target_dim
    parts: list[Part] = []
    p_main = rig.add_part("main", (0.0, 0.0, 0.0), parent=-1)

    if id_str == "prop_tree_oak":
        p_foliage = rig.add_part("foliage", (0.0, 4.0, 0.0), parent=p_main)
        rig.set_ops(p_foliage, "Idle", [sway(2, 1.5, 1)])

        # Flared root collar + tapered dark trunk + 3 forked lower boughs visible beneath crown
        parts.append(P(cylinder, 0.84, 0.54, 1.1, part=p_main, at=(0.0, 0.55, 0.0), trim="bark", keep=True, name="roots"))
        parts.append(P(cylinder, 0.54, 0.30, 4.2, part=p_main, at=(0.0, 2.6, 0.0), trim="wood_log", keep=True, name="trunk"))
        for b_idx, (bx, bz, rx, ry, rz) in enumerate((
            (0.65, 0.25, 14.0, 0.0, -32.0),
            (-0.58, 0.48, 22.0, 120.0, 28.0),
            (-0.18, -0.68, -26.0, 240.0, 20.0),
        )):
            parts.append(P(cylinder, 0.22, 0.12, 2.1, part=p_main, at=(bx, 4.25, bz), rot=(rx, ry, rz), trim="bark", keep=True, name=f"bough_{b_idx}"))

        # Faceted, asymmetric multi-clump canopy using sub_lod so LOD0 <= 900 & LOD2 <= 0.60
        def _oak_clump(rx: float, ry: float, rz: float, seed: int):
            def _make(lod: int) -> Piece:
                sub_lod = min(lod + 1, len(params.SPHERE_SEGS) - 1)
                base = sphere(1.0, lod=sub_lod, flat=True, jitter=(0.14, seed))
                pos = base.pos.copy()
                pos[:, 0] *= rx
                pos[:, 1] *= ry
                pos[:, 2] *= rz
                return Piece(pos, base.nrm.copy(), base.uv.copy(), base.tris.copy())
            return _make

        # 4 core crown lobes (keep=True)
        for ci, (cx, cy, cz, rx, ry, rz, tr, sd) in enumerate((
            (0.0,  6.2,  0.0,  2.45, 1.95, 2.35, "foliage_leaf", 101),
            (1.65, 5.2,  0.90, 1.85, 1.45, 1.75, "foliage_leaf", 102),
            (-1.55, 5.3, -0.85, 1.80, 1.45, 1.70, "foliage_leaf", 103),
            (-0.20, 5.6,  1.55, 1.65, 1.35, 1.60, "foliage_leaf", 104),
        )):
            parts.append(Part(part=p_foliage, make=_oak_clump(rx, ry, rz, sd), pos=(cx, cy, cz), trim=tr, keep=True, name=f"oak_core_{ci}"))

        # 4 outer sunlit/dappled crown tufts (keep=False -> culled at LOD2)
        for ci, (cx, cy, cz, rx, ry, rz, tr, sd) in enumerate((
            (1.15, 6.7, -1.15, 1.55, 1.20, 1.45, "grass_tuft",   201),
            (-1.10, 6.8, 1.10, 1.50, 1.15, 1.45, "grass_tuft",   202),
            (0.25, 7.3,  0.20, 1.55, 1.15, 1.50, "grass_tuft",   203),
            (-1.75, 5.7, 0.95, 1.45, 1.15, 1.35, "foliage_leaf", 205),
        )):
            parts.append(Part(part=p_foliage, make=_oak_clump(rx, ry, rz, sd), pos=(cx, cy, cz), trim=tr, keep=False, name=f"oak_tuft_{ci}"))

    elif id_str == "prop_tree_pine":
        p_foliage = rig.add_part("foliage", (0.0, 3.0, 0.0), parent=p_main)
        rig.set_ops(p_foliage, "Idle", [sway(2, 1.5, 1)])

        # Flared root collar + tall dark evergreen trunk
        parts.append(P(cylinder, 0.68, 0.44, 0.9, part=p_main, at=(0.0, 0.45, 0.0), trim="bark", keep=True, name="roots"))
        parts.append(P(cylinder, 0.44, 0.14, 7.8, part=p_main, at=(0.0, 4.3, 0.0), trim="wood_log", keep=True, name="trunk"))

        # Narrow core cones (keep=True on lower 4) + staggered jagged radial bough wedges (keep=False)
        for ti, (ty, cr, ch, tr) in enumerate((
            (3.9, 2.35, 2.8, "foliage_leaf"),
            (5.7, 1.95, 2.6, "foliage_leaf"),
            (7.4, 1.50, 2.4, "foliage_leaf"),
            (9.1, 1.05, 2.3, "grass_tuft"),
            (10.6, 0.65, 2.0, "grass_tuft"),
        )):
            parts.append(P(cylinder, cr, 0.0, ch, part=p_foliage, at=(0.0, ty, 0.0), trim=tr, keep=(ti < 4), name=f"pine_core_{ti}"))

        # 16 staggered drooping radial boughs across 4 tiers (crisp jagged evergreen silhouette)
        bough_tiers = (
            (3.3, 2.75, 1.15, 0.55, 0.0,  "foliage_leaf"),
            (5.0, 2.35, 1.00, 0.50, 45.0, "foliage_leaf"),
            (6.7, 1.90, 0.85, 0.44, 22.0, "foliage_leaf"),
            (8.3, 1.40, 0.72, 0.38, 67.0, "grass_tuft"),
        )
        for ti, (by, blen, bwid, bh, a0, tr) in enumerate(bough_tiers):
            for bi in range(4):
                ang = a0 + bi * 90.0
                rad = math.radians(ang)
                dist = blen * 0.48
                bx = math.cos(rad) * dist
                bz = math.sin(rad) * dist
                parts.append(P(
                    wedge, blen, bh, bwid,
                    part=p_foliage, at=(bx, by, bz), rot=(0.0, -ang, -16.0),
                    trim=tr, keep=False, name=f"bough_t{ti}_{bi}"
                ))

    elif id_str == "prop_tree_palm":
        p_foliage = rig.add_part("foliage", (0.85, 8.3, 0.0), parent=p_main)
        rig.set_ops(p_foliage, "Idle", [sway(2, 1.5, 1)])

        # 3-segment gracefully curved coastal palm trunk
        parts.append(P(cylinder, 0.44, 0.34, 3.0, part=p_main, at=(0.10, 1.50, 0.0), rot=(0.0, 0.0, -3.0), trim="bark", keep=True, name="trunk_0"))
        parts.append(P(cylinder, 0.34, 0.27, 3.0, part=p_main, at=(0.35, 4.40, 0.0), rot=(0.0, 0.0, -7.0), trim="bark", keep=True, name="trunk_1"))
        parts.append(P(cylinder, 0.27, 0.22, 2.7, part=p_main, at=(0.72, 7.10, 0.0), rot=(0.0, 0.0, -10.0), trim="bark", keep=True, name="trunk_2"))

        # 8 arched two-segment fronds (4 primary keep=True, 4 secondary keep=False) + 3 coconuts
        for fi in range(8):
            ang = fi * 45.0
            rad = math.radians(ang)
            is_prim = (fi % 2 == 0)
            tr = "foliage_leaf" if is_prim else "grass_tuft"
            ix = 0.85 + math.cos(rad) * 0.95
            iz = math.sin(rad) * 0.95
            parts.append(P(wedge, 1.65, 0.10, 0.46, part=p_foliage, at=(ix, 8.55, iz), rot=(0.0, -ang, 18.0), trim=tr, keep=is_prim, name=f"frond_in_{fi}"))
            ox = 0.85 + math.cos(rad) * 2.25
            oz = math.sin(rad) * 2.25
            parts.append(P(wedge, 1.45, 0.08, 0.36, part=p_foliage, at=(ox, 8.15, oz), rot=(0.0, -ang, -26.0), trim=tr, keep=False, name=f"frond_out_{fi}"))
        for ci, (cx, cz) in enumerate(((1.05, 0.18), (0.72, -0.22), (0.68, 0.20))):
            parts.append(P(box, 0.22, 0.22, 0.22, part=p_foliage, at=(cx, 8.05, cz), trim="wood_log", keep=False, name=f"coconut_{ci}"))

    elif id_str == "prop_rock":
        def make_rock(lod: int) -> Piece:
            base = sphere(1.5, lod=lod, flat=True, jitter=(0.22, 1337))
            pos = base.pos.copy()
            pos[:, 1] *= 0.65
            # Shift so ground min y is exactly around 0.0
            pos[:, 1] -= np.min(pos[:, 1])
            return Piece(pos, base.nrm.copy(), base.uv.copy(), base.tris.copy())

        parts.append(Part(part=p_main, make=make_rock, pos=(0.0, 0.0, 0.0), rot_deg=(0.0, 0.0, 0.0), mirror_z=False, trim="stone_smooth", keep=True, name="rock"))

    return Model(id_str, category=5, target_dim_m=target_dim, parts=parts, rig=rig, hardpoints=[])


def make_resource(id_str: str, target_dim: float) -> Model:
    rig = Rig()
    s = target_dim
    parts: list[Part] = []
    p_main = rig.add_part("main", (0.0, 0.0, 0.0), parent=-1)

    if id_str == "res_berry_bush":
        parts.append(P(sphere, 0.60, part=p_main, at=(0.0, 0.60, 0.0), trim="foliage_leaf", keep=True, name="center"))
        parts.append(P(sphere, 0.42, part=p_main, at=(0.35, 0.45, 0.25), trim="foliage_leaf", keep=False, name="lobe1"))
        parts.append(P(sphere, 0.42, part=p_main, at=(-0.30, 0.45, -0.25), trim="foliage_leaf", keep=False, name="lobe2"))
        # Berries as small boxes
        for bx, by, bz in ((0.2, 0.7, 0.4), (-0.2, 0.6, 0.4), (0.0, 0.8, -0.3)):
            parts.append(P(box, 0.12, 0.12, 0.12, part=p_main, at=(bx, by, bz), trim="cloth_dark", keep=False, name="berry"))

    elif id_str == "res_herd":
        # Deer: body, 4 legs, head
        p_head = rig.add_part("head", (0.75, 1.4, 0.0), parent=p_main)
        rig.set_ops(p_head, "Idle", [sway(2, 8.0, 1)])

        parts.append(P(box, 1.5, 0.65, 0.55, part=p_main, at=(0.0, 1.15, 0.0), trim="leather", keep=True, name="body"))
        # 4 Legs
        for lx, lz in ((-0.55, -0.20), (-0.55, 0.20), (0.55, -0.20), (0.55, 0.20)):
            parts.append(P(box, 0.15, 0.85, 0.15, part=p_main, at=(lx, 0.425, lz), trim="leather", keep=True, name="leg"))
        # Head & neck
        parts.append(P(taper_box, 0.45, 0.30, 0.28, 0.22, 0.70, part=p_head, at=(0.75, 1.45, 0.0), dx=0.20, trim="leather", keep=True, name="head"))

    elif id_str == "res_gold":
        # Rock with gold ingots / crystals
        parts.append(P(sphere, 1.2, part=p_main, at=(0.0, 1.2, 0.0), trim="stone_smooth", keep=True, name="rock_base"))
        parts.append(P(sphere, 0.85, part=p_main, at=(-0.95, 0.85, 0.55), trim="stone_block", keep=False, name="boulder_l"))
        parts.append(P(sphere, 0.75, part=p_main, at=(0.90, 0.75, -0.50), trim="stone_block", keep=False, name="boulder_r"))
        for gx, gy, gz in ((0.5, 1.4, 0.4), (-0.4, 1.3, -0.3), (0.1, 1.8, 0.1)):
            parts.append(P(box, 0.45, 0.35, 0.45, part=p_main, at=(gx, gy, gz), rot=(15.0, 30.0, 10.0), trim="gold", keep=True, name="nugget"))

    elif id_str == "res_iron":
        # Rock with iron / steel crystals
        parts.append(P(sphere, 1.3, part=p_main, at=(0.0, 1.3, 0.0), trim="stone_block", keep=True, name="rock_base"))
        parts.append(P(sphere, 0.90, part=p_main, at=(1.0, 0.90, 0.55), trim="stone_smooth", keep=False, name="outcrop_a"))
        parts.append(P(sphere, 0.80, part=p_main, at=(-0.95, 0.80, -0.55), trim="stone_smooth", keep=False, name="outcrop_b"))
        for ix, iy, iz in ((0.6, 1.5, -0.3), (-0.5, 1.4, 0.4), (0.0, 1.9, 0.0)):
            parts.append(P(cylinder, 0.25, 0.0, 0.8, part=p_main, at=(ix, iy, iz), rot=(20.0, 45.0, 0.0), trim="steel_worn", keep=True, name="spike"))

    elif id_str == "res_oil":
        # Oil seep: dark flat cylinder + derrick + animated pumpjack (part 1)
        p_pump = rig.add_part("pumpjack", (0.0, 1.5, 0.0), parent=p_main)
        rig.set_ops(p_pump, "Idle", [sway(2, 20.0, 1)])

        parts.append(P(cylinder, 2.8, 2.8, 0.2, part=p_main, at=(0.0, 0.1, 0.0), trim="oil_dark", keep=True, name="slick"))
        parts.append(P(taper_box, 2.2, 2.2, 1.0, 1.0, 3.8, part=p_main, at=(0.0, 2.0, 0.0), trim="steel_plain", keep=True, name="derrick"))
        parts.append(P(box, 2.4, 0.4, 0.4, part=p_pump, at=(0.0, 3.6, 0.0), trim="steel_worn", keep=True, name="pump_beam"))

    elif id_str == "res_silicon":
        # Cluster of crystals in ice_crystal trim
        parts.append(P(box, 1.6, 0.3, 1.6, part=p_main, at=(0.0, 0.15, 0.0), trim="stone_smooth", keep=True, name="ground"))
        for cx, cz, h, r in ((0.0, 0.0, 2.6, 0.35), (0.5, 0.4, 2.0, 0.28), (-0.4, 0.5, 1.8, 0.25), (0.3, -0.5, 2.2, 0.30)):
            parts.append(P(cylinder, r, 0.0, h, part=p_main, at=(cx, h * 0.5, cz), rot=(cx * 8.0, 0.0, cz * 8.0), trim="ice_crystal", keep=True, name="crystal"))

    elif id_str == "res_relic":
        # Ancient obelisk + floating emissive sphere
        p_orb = rig.add_part("orb", (0.0, 3.6, 0.0), parent=p_main)
        rig.set_ops(p_orb, "Idle", [bob(1, 0.1, 1)])

        parts.append(P(box, 2.0, 0.6, 2.0, part=p_main, at=(0.0, 0.3, 0.0), trim="stone_smooth", keep=True, name="pedestal"))
        poly = [(-0.4, -0.4), (0.4, -0.4), (0.4, 0.4), (-0.4, 0.4)]
        parts.append(P(prism, poly, 2.6, part=p_main, at=(0.0, 1.9, 0.0), trim="stone_smooth", keep=True, name="obelisk"))
        parts.append(P(sphere, 0.35, part=p_orb, at=(0.0, 3.6, 0.0), trim="glow_emissive", emissive=True, keep=True, name="floating_orb"))

    return Model(id_str, category=6, target_dim_m=target_dim, parts=parts, rig=rig, hardpoints=[])


def make_projectile(id_str: str, target_dim: float) -> Model:
    rig = Rig()
    s = target_dim
    parts: list[Part] = []
    p_main = rig.add_part("main", (0.0, 0.0, 0.0), parent=-1)

    if id_str == "proj_arrow":
        # Slim dark-wood shaft + subtle dark-iron tip + compact fletching (no glowing silver rod)
        length = s * 0.90
        r = 0.013
        parts.append(P(cylinder, r, r, length * 0.84, part=p_main, at=(-length * 0.05, 0.0, 0.0), rot=(0.0, 0.0, -90.0), trim="bark", keep=True, name="shaft"))
        parts.append(P(cylinder, r * 1.35, 0.0, length * 0.14, part=p_main, at=(length * 0.41, 0.0, 0.0), rot=(0.0, 0.0, -90.0), trim="steel_worn", keep=True, name="tip"))
        parts.append(P(box, length * 0.14, 0.044, 0.005, part=p_main, at=(-length * 0.39, 0.0, 0.0), trim="cloth_dark", keep=True, name="fin1"))
        parts.append(P(box, length * 0.14, 0.005, 0.044, part=p_main, at=(-length * 0.39, 0.0, 0.0), trim="cloth_dark", keep=True, name="fin2"))

    elif id_str == "proj_shell":
        # Artillery shell: cylinder + cone nose
        length = s * 0.95
        r = length * 0.16
        parts.append(P(cylinder, r, r, length * 0.65, part=p_main, at=(-length * 0.15, 0.0, 0.0), rot=(0.0, 0.0, -90.0), trim="steel_worn", keep=True, name="body"))
        parts.append(P(cylinder, r, 0.0, length * 0.35, part=p_main, at=(length * 0.32, 0.0, 0.0), rot=(0.0, 0.0, -90.0), trim="steel_worn", keep=True, name="nose"))

    elif id_str == "proj_rocket":
        length = s * 0.95
        r = length * 0.06
        parts.append(P(cylinder, r, r, length * 0.75, part=p_main, at=(-length * 0.10, 0.0, 0.0), rot=(0.0, 0.0, -90.0), trim="steel_plain", keep=True, name="body"))
        parts.append(P(cylinder, r, 0.0, length * 0.25, part=p_main, at=(length * 0.37, 0.0, 0.0), rot=(0.0, 0.0, -90.0), trim="steel_plain", keep=True, name="nose"))
        parts.append(P(box, length * 0.18, length * 0.22, 0.01, part=p_main, at=(-length * 0.38, 0.0, 0.0), trim="steel_plain", keep=True, name="fin1"))
        parts.append(P(box, length * 0.18, 0.01, length * 0.22, part=p_main, at=(-length * 0.38, 0.0, 0.0), trim="steel_plain", keep=True, name="fin2"))

    elif id_str == "proj_missile":
        length = s * 0.95
        r = length * 0.05
        parts.append(P(cylinder, r, r, length * 0.75, part=p_main, at=(-length * 0.10, 0.0, 0.0), rot=(0.0, 0.0, -90.0), trim="armor_grey", keep=True, name="body"))
        parts.append(P(cylinder, r, 0.0, length * 0.25, part=p_main, at=(length * 0.37, 0.0, 0.0), rot=(0.0, 0.0, -90.0), trim="armor_grey", keep=True, name="radome"))
        parts.append(P(box, length * 0.16, length * 0.20, 0.015, part=p_main, at=(-length * 0.38, 0.0, 0.0), trim="armor_grey", keep=True, name="fin1"))
        parts.append(P(box, length * 0.16, 0.015, length * 0.20, part=p_main, at=(-length * 0.38, 0.0, 0.0), trim="armor_grey", keep=True, name="fin2"))
        # Emissive exhaust
        parts.append(P(cylinder, r * 0.8, r * 0.8, length * 0.05, part=p_main, at=(-length * 0.48, 0.0, 0.0), rot=(0.0, 0.0, -90.0), trim="glow_emissive", emissive=True, keep=True, name="exhaust"))

    elif id_str == "proj_hypersonic":
        length = s * 0.98
        r = length * 0.04
        # Slender cone-cylinder waverider
        parts.append(P(cylinder, r * 0.5, r, length * 0.50, part=p_main, at=(-length * 0.20, 0.0, 0.0), rot=(0.0, 0.0, -90.0), trim="armor_grey", keep=True, name="body"))
        parts.append(P(cylinder, r, 0.0, length * 0.48, part=p_main, at=(length * 0.25, 0.0, 0.0), rot=(0.0, 0.0, -90.0), trim="armor_grey", keep=True, name="nose"))
        parts.append(P(wedge, length * 0.22, 0.02, length * 0.16, part=p_main, at=(-length * 0.25, 0.0, 0.0), rot=(0.0, 0.0, 180.0), trim="steel_worn", keep=True, name="wings"))

    elif id_str == "proj_bomb":
        length = s * 0.95
        r = length * 0.14
        parts.append(P(cylinder, r, r, length * 0.65, part=p_main, at=(-length * 0.05, 0.0, 0.0), rot=(0.0, 0.0, -90.0), trim="armor_olive", keep=True, name="body"))
        parts.append(P(cylinder, r, 0.0, length * 0.25, part=p_main, at=(length * 0.35, 0.0, 0.0), rot=(0.0, 0.0, -90.0), trim="armor_olive", keep=True, name="nose"))
        parts.append(P(box, length * 0.20, length * 0.28, 0.02, part=p_main, at=(-length * 0.35, 0.0, 0.0), trim="steel_worn", keep=True, name="fin1"))
        parts.append(P(box, length * 0.20, 0.02, length * 0.28, part=p_main, at=(-length * 0.35, 0.0, 0.0), trim="steel_worn", keep=True, name="fin2"))

    return Model(id_str, category=7, target_dim_m=target_dim, parts=parts, rig=rig, hardpoints=[])
