"""gen_building.py - Procedural generators for 18 building models.

Models (Category 4):
  bld_city_center_a (30m), bld_city_center_b (36m), bld_city_center_c (44m),
  bld_house (9m), bld_farm (24m), bld_lumber (14m), bld_mine (14m),
  bld_market (20m), bld_barracks (24m), bld_factory (40m), bld_airfield (90m),
  bld_dock (40m), bld_library (26m), bld_tower (16m), bld_sam_site (20m),
  bld_radar (18m), bld_silo (16m), bld_refinery (36m)
"""

import math
import numpy as np

import params
from prims import box, taper_box, cylinder, sphere, wedge, prism, Piece
from meshbuilder import Part, place
from rig import Rig
from anim import sway, bob, pulse, kick, tip, sink, spin
from model import Model, Hardpoint, P


def make_building(id_str: str, target_dim: float) -> Model:
    rig = Rig()
    s = target_dim
    parts: list[Part] = []
    hardpoints: list[Hardpoint] = []

    p_main = rig.add_part("main", (0.0, 0.0, 0.0), parent=-1)

    if id_str == "bld_city_center_a":
        h = 18.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        p_flag = rig.add_part("flagpole", (0.0, 18.0, 0.0), parent=p_main)
        p_decor = rig.add_part("decor", (0.0, 0.0, 0.0), parent=p_main)
        rig.set_ops(p_flag, "Idle", [sway(2, 3.0, 1)])
        rig.set_ops(p_flag, "Move", [sway(2, 3.0, 1)])

        # Raised stone masonry plinth & courtyard steps (anchors into slopes with zero clipping)
        parts.append(P(box, 27.0, 2.2, 23.0, part=p_main, at=(0.0, 1.1, 0.0), trim="stone_block", keep=True, name="plinth"))
        parts.append(P(box, 8.4, 1.2, 3.4, part=p_decor, at=(0.0, 0.6, 12.2), trim="stone_smooth", keep=False, name="steps"))
        # Main stone citadel hall + recessed timber-framed upper clerestory (zero roof/bastion clipping)
        parts.append(P(box, 21.0, 6.8, 17.0, part=p_main, at=(0.0, 5.6, 0.0), trim="stone_smooth", keep=True, name="walls"))
        parts.append(P(box, 14.2, 2.8, 11.0, part=p_main, at=(0.0, 10.2, 0.0), trim="wood_planks", keep=True, name="clerestory"))
        # Overhanging pitched terracotta roof + upper lantern roof
        parts.append(P(taper_box, 22.8, 18.8, 15.8, 12.2, 3.4, part=p_main, at=(0.0, 10.5, 0.0), trim="roof_tile", keep=True, name="lower_roof"))
        parts.append(P(taper_box, 18.2, 14.4, 12.0, 1.4, 4.4, part=p_main, at=(0.0, 14.4, 0.0), trim="roof_tile", keep=True, name="upper_roof"))
        # Heraldic team-colored frieze + front/back banners (readable at RTS distance)
        parts.append(P(box, 21.3, 1.6, 17.3, part=p_main, at=(0.0, 8.2, 0.0), trim="cloth_tunic", team=True, keep=True, name="frieze"))
        parts.append(P(box, 2.2, 5.2, 0.3, part=p_decor, at=(-5.8, 5.6, 8.7), trim="cloth_tunic", team=True, keep=False, name="banner_l"))
        parts.append(P(box, 2.2, 5.2, 0.3, part=p_decor, at=(5.8, 5.6, 8.7), trim="cloth_tunic", team=True, keep=False, name="banner_r"))
        # Grand recessed front gatehouse, colonnade pillars & timber doorway (LOD detail)
        parts.append(P(box, 7.6, 6.6, 3.0, part=p_main, at=(0.0, 5.5, 9.2), trim="stone_block", keep=True, name="gatehouse"))
        parts.append(P(box, 3.8, 4.2, 0.8, part=p_main, at=(0.0, 4.3, 10.6), trim="wood_log", keep=False, name="door"))
        for px in (-6.5, -3.2, 3.2, 6.5):
            parts.append(P(cylinder, 0.42, 0.38, 6.2, part=p_decor, at=(px, 5.3, 9.6), trim="stone_smooth", keep=False, name="col"))
            parts.append(P(box, 1.4, 2.0, 0.3, part=p_decor, at=(px, 5.8, -8.6), trim="glass_window", keep=False, name="win"))
        # 4 Square crenellated stone corner bastions with pitched pyramid roofs
        for cx, cz in ((-11.2, -9.2), (-11.2, 9.2), (11.2, -9.2), (11.2, 9.2)):
            parts.append(P(box, 3.6, 9.6, 3.6, part=p_main, at=(cx, 6.8, cz), trim="stone_block", keep=True, name="bastion"))
            parts.append(P(taper_box, 4.4, 4.4, 0.4, 0.4, 3.0, part=p_decor, at=(cx, 13.1, cz), trim="roof_tile", keep=False, name="bastion_cap"))
        # Tall flagpole + waving team banner
        parts.append(P(cylinder, 0.18, 0.12, 6.5, part=p_flag, at=(0.0, 19.2, 0.0), trim="steel_plain", keep=True, name="mast"))
        parts.append(P(box, 3.6, 2.0, 0.10, part=p_flag, at=(1.8, 21.0, 0.0), trim="cloth_tunic", team=True, keep=True, name="flag"))
        # Slice C: Asymmetric classical east portico wing, side windows, courtyard plinth & eagle finial
        parts.append(P(box, 6.2, 5.2, 9.6, part=p_main, at=(13.2, 4.8, 0.0), trim="stone_smooth", keep=True, name="east_wing"))
        parts.append(P(taper_box, 7.2, 10.6, 5.2, 7.6, 2.6, part=p_main, at=(13.2, 8.7, 0.0), trim="roof_tile", keep=True, name="east_wing_roof"))
        for wz in (-3.2, 0.0, 3.2):
            parts.append(P(cylinder, 0.34, 0.30, 5.0, part=p_decor, at=(16.4, 4.7, wz), trim="stone_smooth", keep=False, name="wing_col"))
        for wz in (-4.4, 0.0, 4.4):
            parts.append(P(box, 0.35, 2.2, 1.5, part=p_decor, at=(-10.65, 5.8, wz), trim="glass_window", keep=False, name="win_w"))
            parts.append(P(box, 0.50, 0.45, 2.0, part=p_decor, at=(-10.70, 7.1, wz), trim="stone_block", keep=False, name="lintel_w"))
        parts.append(P(box, 2.4, 1.6, 2.4, part=p_decor, at=(-5.2, 1.8, 12.2), trim="stone_block", keep=False, name="courtyard_plinth"))
        parts.append(P(box, 1.2, 0.8, 1.2, part=p_decor, at=(-5.2, 3.0, 12.2), trim="gold", keep=False, name="brazier"))
        parts.append(P(sphere, 0.48, part=p_flag, at=(0.0, 22.8, 0.0), trim="gold", keep=False, name="eagle_body"))
        parts.append(P(wedge, 0.25, 0.55, 1.2, part=p_flag, at=(0.0, 22.9, 0.65), rot=(0.0, 0.0, 20.0), trim="gold", keep=False, name="eagle_wing_l"))
        parts.append(P(wedge, 0.25, 0.55, 1.2, part=p_flag, at=(0.0, 22.9, -0.65), rot=(0.0, 180.0, 20.0), trim="gold", keep=False, name="eagle_wing_r"))
        hardpoints.append(Hardpoint(4, p_main, (12.0, 0.0, 0.0)))

    elif id_str == "bld_city_center_b":
        h = 28.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        p_flag = rig.add_part("flagpole", (0.0, 28.0, 0.0), parent=p_main)
        rig.set_ops(p_flag, "Idle", [sway(2, 3.0, 1)])
        rig.set_ops(p_flag, "Move", [sway(2, 3.0, 1)])

        parts.append(P(box, 30.0, 1.8, 26.0, part=p_main, at=(0.0, 0.9, 0.0), trim="stone_block", keep=True, name="plinth"))
        parts.append(P(box, 28.0, 11.0, 24.0, part=p_main, at=(0.0, 6.5, 0.0), trim="brick", keep=True, name="base"))
        for px in (-9.0, -4.5, 4.5, 9.0):
            parts.append(P(cylinder, 0.55, 0.48, 9.5, part=p_main, at=(px, 6.5, 12.4), trim="stone_smooth", keep=False, name="portico_col"))
        for cx, cz in ((-13.0, -11.0), (13.0, -11.0), (-13.0, 11.0), (13.0, 11.0)):
            parts.append(P(cylinder, 1.8, 1.6, 13.5, part=p_main, at=(cx, 7.6, cz), trim="stone_block", keep=False, name="corner_turret"))
        parts.append(P(cylinder, 4.5, 4.0, 11.2, part=p_main, at=(0.0, 17.6, 0.0), trim="stone_smooth", keep=True, name="tower"))
        # Lift sphere by 0.5m so it doesn't touch cylinder top seam
        parts.append(P(sphere, 4.0, part=p_main, at=(0.0, 24.2, 0.0), trim="roof_metal", keep=True, name="dome"))
        parts.append(P(box, 28.2, 2.2, 24.2, part=p_main, at=(0.0, 11.0, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_band"))
        parts.append(P(cylinder, 0.15, 0.10, 5.0, part=p_flag, at=(0.0, 28.5, 0.0), trim="steel_plain", keep=True, name="mast"))
        parts.append(P(box, 2.2, 1.2, 0.05, part=p_flag, at=(1.1, 29.5, 0.0), trim="cloth_tunic", team=True, keep=True, name="flag"))
        hardpoints.append(Hardpoint(4, p_main, (14.0, 0.0, 0.0)))

    elif id_str == "bld_city_center_c":
        h = 42.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        p_dish = rig.add_part("dish", (4.0, 36.0, 4.0), parent=p_main)
        rig.set_ops(p_dish, "Idle", [spin(1, 1)])
        rig.set_ops(p_dish, "Move", [spin(1, 1)])

        # Stepped granite civic plaza + modern twin-wing podium + glass curtain skyscraper + spire
        parts.append(P(box, 36.0, 2.4, 32.0, part=p_main, at=(0.0, 1.2, 0.0), trim="stone_smooth", keep=True, name="plaza"))
        parts.append(P(box, 30.0, 7.2, 24.0, part=p_main, at=(0.0, 6.0, 0.0), trim="concrete_panel", keep=True, name="podium"))
        parts.append(P(box, 30.4, 4.4, 20.0, part=p_main, at=(0.0, 6.2, 0.0), trim="glass_window", keep=False, name="podium_glass"))
        parts.append(P(taper_box, 20.0, 18.0, 15.0, 14.0, 22.0, part=p_main, at=(0.0, 20.6, 0.0), trim="glass_window", keep=True, name="tower"))
        parts.append(P(taper_box, 14.0, 13.0, 10.0, 9.0, 7.5, part=p_main, at=(0.0, 35.3, 0.0), trim="concrete_panel", keep=True, name="crown"))
        parts.append(P(box, 20.6, 2.8, 18.6, part=p_main, at=(0.0, 11.2, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_band"))
        parts.append(P(box, 14.6, 2.2, 13.6, part=p_main, at=(0.0, 32.6, 0.0), trim="cloth_tunic", team=True, keep=False, name="team_crown"))
        for cx, cz in ((-9.2, -8.2), (-9.2, 8.2), (9.2, -8.2), (9.2, 8.2)):
            parts.append(P(cylinder, 0.85, 0.65, 29.0, part=p_main, at=(cx, 17.0, cz), trim="steel_plain", keep=False, name="col"))
        parts.append(P(cylinder, 0.55, 0.10, 9.5, part=p_main, at=(0.0, 43.5, 0.0), trim="gold", keep=True, name="spire"))
        parts.append(P(cylinder, 2.0, 2.0, 0.5, part=p_dish, at=(4.0, 39.2, 4.0), trim="hazard_stripe", keep=False, name="dish"))
        hardpoints.append(Hardpoint(4, p_main, (11.0, 0.0, 0.0)))

    elif id_str == "bld_house":
        h = 7.5
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        parts.append(P(box, 8.2, 1.4, 6.8, part=p_main, at=(0.0, 0.7, 0.0), trim="stone_block", keep=True, name="plinth"))
        parts.append(P(box, 7.2, 3.6, 5.8, part=p_main, at=(0.0, 3.2, 0.0), trim="wood_planks", keep=True, name="walls"))
        parts.append(P(taper_box, 8.6, 7.2, 6.8, 1.0, 3.0, part=p_main, at=(0.0, 6.5, 0.0), trim="roof_tile", keep=True, name="roof"))
        parts.append(P(box, 0.8, 2.5, 0.8, part=p_main, at=(-2.0, 5.5, 1.5), trim="brick", keep=False, name="chimney"))
        parts.append(P(box, 1.8, 2.2, 6.1, part=p_main, at=(1.5, 1.5, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_door"))
        # 4 Porch columns
        for px, pz in ((2.5, 2.5), (2.5, -2.5), (3.6, 2.5), (3.6, -2.5)):
            parts.append(P(cylinder, 0.15, 0.15, 3.0, part=p_main, at=(px, 1.5, pz), trim="wood_log", keep=True, name="porch_col"))

    elif id_str == "bld_farm":
        h = 15.5
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        p_blades = rig.add_part("blades", (-4.0, 13.6, 4.6), parent=p_main)
        rig.set_ops(p_blades, "Idle", [spin(0, 1)])
        rig.set_ops(p_blades, "Move", [spin(0, 1)])

        # Raised stone & earthen terrace plinth so barn, silo & wheat plot anchor cleanly on hills
        parts.append(P(box, 25.0, 1.8, 18.4, part=p_main, at=(-0.5, 0.9, 0.0), trim="stone_block", keep=True, name="plinth"))
        parts.append(P(box, 12.0, 7.0, 9.0, part=p_main, at=(-4.0, 5.2, 0.0), trim="wood_planks", keep=True, name="barn"))
        parts.append(P(taper_box, 12.6, 9.6, 12.6, 2.0, 4.5, part=p_main, at=(-4.0, 10.95, 0.0), trim="roof_tile", keep=True, name="roof"))
        parts.append(P(box, 10.2, 0.35, 16.8, part=p_main, at=(6.4, 1.98, 0.0), trim="grass_tuft", keep=True, name="field"))
        parts.append(P(box, 12.2, 1.6, 9.2, part=p_main, at=(-4.0, 5.2, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_stripe"))
        # Grain silo on raised plinth
        parts.append(P(cylinder, 2.0, 2.0, 9.0, part=p_main, at=(-11.0, 6.2, -2.0), trim="concrete", keep=True, name="silo"))
        parts.append(P(sphere, 2.0, part=p_main, at=(-11.0, 10.9, -2.0), trim="roof_metal", keep=True, name="silo_dome"))
        parts.append(P(box, 0.1, 8.0, 0.6, part=p_blades, at=(-4.0, 13.6, 4.6), trim="steel_plain", keep=True, name="blade1"))
        parts.append(P(box, 0.1, 0.6, 8.0, part=p_blades, at=(-4.0, 13.6, 4.6), trim="steel_plain", keep=True, name="blade2"))

    elif id_str == "bld_lumber":
        h = 9.5
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        parts.append(P(box, 13.4, 1.8, 8.8, part=p_main, at=(0.5, 0.9, 0.0), trim="stone_block", keep=True, name="plinth"))
        parts.append(P(box, 9.0, 4.5, 7.0, part=p_main, at=(-1.5, 4.05, 0.0), trim="wood_planks", keep=True, name="mill"))
        parts.append(P(wedge, 7.5, 2.8, 9.5, part=p_main, at=(-1.5, 7.7, 0.0), rot=(0.0, 90.0, 0.0), trim="roof_tile", keep=True, name="roof"))
        parts.append(P(box, 9.2, 1.3, 4.2, part=p_main, at=(-1.5, 4.8, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_stripe"))
        # 4 Log piles on timber yard plinth
        for ly, lz in ((2.2, -1.5), (2.2, 1.5), (3.1, 0.0), (2.2, 0.0)):
            parts.append(P(cylinder, 0.4, 0.4, 5.0, part=p_main, at=(4.2, ly, lz), rot=(90.0, 0.0, 0.0), trim="wood_log", keep=False, name="logs"))

    elif id_str == "bld_mine":
        h = 14.5
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        parts.append(P(box, 11.4, 1.8, 9.6, part=p_main, at=(0.6, 0.9, 0.0), trim="stone_block", keep=True, name="plinth"))
        parts.append(P(taper_box, 7.5, 7.5, 3.5, 3.5, 11.0, part=p_main, at=(0.0, 7.2, 0.0), trim="steel_plain", keep=True, name="headframe"))
        parts.append(P(cylinder, 1.8, 1.8, 0.5, part=p_main, at=(0.0, 13.2, 0.0), trim="steel_worn", keep=True, name="wheel"))
        parts.append(P(box, 5.0, 3.5, 4.0, part=p_main, at=(2.5, 3.55, 0.0), trim="stone_block", keep=True, name="shed"))
        parts.append(P(box, 7.7, 1.4, 7.7, part=p_main, at=(0.0, 5.8, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_stripe"))
        # 4 Support legs
        for cx, cz in ((-3.2, -3.2), (-3.2, 3.2), (3.2, -3.2), (3.2, 3.2)):
            parts.append(P(cylinder, 0.35, 0.25, 11.0, part=p_main, at=(cx, 7.2, cz), trim="steel_worn", keep=True, name="pillar"))

    elif id_str == "bld_market":
        h = 8.5
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        p_decor = rig.add_part("decor", (0.0, 0.0, 0.0), parent=p_main)

        parts.append(P(box, 19.6, 1.8, 19.6, part=p_main, at=(0.0, 0.9, 0.0), trim="stone_block", keep=True, name="plaza"))
        # Central timber-framed guild exchange hall with pitched terracotta roof
        parts.append(P(box, 11.4, 4.8, 7.6, part=p_main, at=(0.0, 4.2, -3.4), trim="wood_planks", keep=True, name="guild_hall"))
        parts.append(P(taper_box, 12.6, 8.8, 10.0, 1.4, 3.6, part=p_main, at=(0.0, 8.4, -3.4), trim="roof_tile", keep=True, name="guild_roof"))
        parts.append(P(box, 11.6, 1.2, 7.8, part=p_main, at=(0.0, 5.8, -3.4), trim="cloth_tunic", team=True, keep=True, name="guild_banner"))
        # 3 Front merchant stalls with pitched awnings & cargo crates
        for sx, sz in ((-5.8, 4.8), (0.0, 5.4), (5.8, 4.8)):
            parts.append(P(box, 4.2, 2.2, 3.2, part=p_main, at=(sx, 2.9, sz), trim="wood_planks", keep=True, name="stall"))
            parts.append(P(wedge, 3.6, 1.5, 4.6, part=p_main, at=(sx, 4.75, sz), rot=(0.0, 90.0, 0.0), trim="cloth_tunic", team=True, keep=True, name="awning"))
        # Central market fountain & cargo barrels (LOD0 detail)
        parts.append(P(cylinder, 1.8, 1.6, 1.1, part=p_decor, at=(0.0, 2.35, 1.4), trim="stone_smooth", keep=False, name="fountain_basin"))
        parts.append(P(cylinder, 0.45, 0.30, 2.6, part=p_decor, at=(0.0, 3.4, 1.4), trim="stone_smooth", keep=False, name="fountain_spire"))
        for cx, cz in ((-8.4, -8.4), (8.4, -8.4), (-8.4, 8.4), (8.4, 8.4)):
            parts.append(P(cylinder, 0.45, 0.38, 3.2, part=p_decor, at=(cx, 3.4, cz), trim="stone_block", keep=False, name="plaza_post"))

    elif id_str == "bld_barracks":
        h = 10.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        p_decor = rig.add_part("decor", (0.0, 0.0, 0.0), parent=p_main)
        # NO Idle animation ops (bld_barracks has no Idle motion)
        # Stone masonry foundation plinth
        parts.append(P(box, 22.0, 2.0, 14.4, part=p_main, at=(0.0, 1.0, 0.0), trim="stone_block", keep=True, name="plinth"))
        # Fortified barracks hall + overhanging pitched slate roof + team frieze
        parts.append(P(box, 19.2, 6.0, 11.4, part=p_main, at=(0.0, 5.0, 0.0), trim="brick", keep=True, name="dorm"))
        parts.append(P(box, 19.5, 1.5, 11.7, part=p_main, at=(0.0, 7.2, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_frieze"))
        parts.append(P(taper_box, 21.4, 13.6, 17.5, 2.4, 4.2, part=p_main, at=(0.0, 10.1, 0.0), trim="roof_tile", keep=True, name="roof"))
        parts.append(P(box, 17.8, 0.55, 0.85, part=p_decor, at=(0.0, 12.35, 0.0), trim="stone_smooth", keep=False, name="roof_ridge"))
        # Arched timber entrance + side watchtower
        parts.append(P(box, 4.6, 5.2, 2.0, part=p_main, at=(0.0, 4.6, 6.0), trim="stone_smooth", keep=True, name="gate"))
        parts.append(P(box, 2.6, 3.4, 0.6, part=p_decor, at=(0.0, 3.7, 6.9), trim="wood_log", keep=False, name="door"))
        parts.append(P(box, 4.2, 9.6, 4.2, part=p_main, at=(-8.4, 6.8, -4.0), trim="stone_block", keep=True, name="watchtower"))
        parts.append(P(taper_box, 5.0, 5.0, 0.5, 0.5, 2.8, part=p_decor, at=(-8.4, 13.0, -4.0), trim="roof_tile", keep=False, name="wt_cap"))
        # Colonnade defense pillars & shields along front facade (LOD0 detail)
        for bx in (-7.2, -4.0, 4.0, 7.2):
            parts.append(P(cylinder, 0.45, 0.40, 5.8, part=p_decor, at=(bx, 4.9, 6.1), trim="stone_smooth", keep=False, name="pillar"))
            parts.append(P(cylinder, 0.75, 0.75, 0.2, part=p_decor, at=(bx, 5.0, 6.55), rot=(90.0, 0.0, 0.0), trim="cloth_tunic", team=True, keep=False, name="shield"))
        # Team war banners
        parts.append(P(box, 1.8, 4.0, 0.25, part=p_decor, at=(-2.6, 5.2, 6.1), trim="cloth_tunic", team=True, keep=False, name="banner_l"))
        parts.append(P(box, 1.8, 4.0, 0.25, part=p_decor, at=(2.6, 5.2, 6.1), trim="cloth_tunic", team=True, keep=False, name="banner_r"))
        # Slice C: Side armory lean-to wing + framed windows + courtyard crates + watchtower banner
        parts.append(P(box, 5.2, 4.4, 7.6, part=p_main, at=(11.6, 4.2, -1.2), trim="stone_block", keep=True, name="armory_wing"))
        parts.append(P(taper_box, 6.0, 8.4, 4.0, 6.2, 2.2, part=p_main, at=(11.6, 7.5, -1.2), trim="roof_tile", keep=True, name="armory_roof"))
        for wx in (-5.6, 0.0, 5.6):
            parts.append(P(box, 1.3, 1.8, 0.35, part=p_decor, at=(wx, 5.2, -5.85), trim="glass_window", keep=False, name="bwin"))
            parts.append(P(box, 1.7, 0.38, 0.48, part=p_decor, at=(wx, 6.3, -5.90), trim="stone_smooth", keep=False, name="blintel"))
        parts.append(P(box, 1.8, 1.4, 1.6, part=p_decor, at=(6.2, 2.7, 7.4), trim="wood_planks", keep=False, name="crate_a"))
        parts.append(P(box, 1.3, 1.1, 1.3, part=p_decor, at=(7.9, 2.55, 7.2), trim="wood_log", keep=False, name="crate_b"))
        parts.append(P(cylinder, 0.14, 0.10, 4.2, part=p_decor, at=(-8.4, 16.2, -4.0), trim="steel_plain", keep=False, name="wt_mast"))
        parts.append(P(box, 2.4, 1.3, 0.10, part=p_decor, at=(-7.2, 17.4, -4.0), trim="cloth_tunic", team=True, keep=False, name="wt_flag"))
        hardpoints.append(Hardpoint(4, p_main, (10.0, 0.0, 0.0)))

    elif id_str == "bld_factory":
        h = 24.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        parts.append(P(box, 32.0, 11.0, 18.0, part=p_main, at=(0.0, 5.5, 0.0), trim="brick", keep=True, name="hall"))
        parts.append(P(box, 32.8, 2.5, 18.8, part=p_main, at=(0.0, 12.25, 0.0), trim="roof_metal", keep=True, name="roof"))
        parts.append(P(cylinder, 1.6, 1.1, 22.0, part=p_main, at=(-11.0, 11.0, 5.0), trim="concrete", keep=True, name="stack"))
        parts.append(P(box, 32.2, 2.2, 7.0, part=p_main, at=(0.0, 6.0, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_stripe"))
        # 3 Roof ventilation cylinders
        for vx in (-5.0, 0.0, 5.0):
            parts.append(P(cylinder, 1.0, 1.0, 2.5, part=p_main, at=(vx, 14.75, 0.0), trim="steel_worn", keep=False, name="vent"))
        hardpoints.append(Hardpoint(4, p_main, (16.0, 0.0, 0.0)))

    elif id_str == "bld_airfield":
        h = 22.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        parts.append(P(box, 82.0, 0.3, 24.0, part=p_main, at=(0.0, 0.15, 0.0), trim="concrete_panel", keep=True, name="runway"))
        parts.append(P(box, 70.0, 0.35, 4.0, part=p_main, at=(0.0, 0.18, 0.0), trim="cloth_tunic", team=True, keep=True, name="runway_team"))
        parts.append(P(taper_box, 24.0, 18.0, 22.0, 16.0, 9.0, part=p_main, at=(-16.0, 4.5, 16.0), trim="roof_metal", keep=True, name="hangar"))
        parts.append(P(box, 6.0, 20.0, 6.0, part=p_main, at=(20.0, 10.0, 16.0), trim="concrete", keep=True, name="tower"))
        parts.append(P(box, 7.2, 3.5, 7.2, part=p_main, at=(20.0, 20.0, 16.0), trim="glass_window", keep=True, name="cab"))
        # 4 Fuel storage tanks
        for tx in (-26.0, -22.0, -18.0, -14.0):
            parts.append(P(cylinder, 1.8, 1.8, 5.0, part=p_main, at=(tx, 2.5, 26.0), trim="steel_plain", keep=False, name="tank"))
        hardpoints.append(Hardpoint(4, p_main, (41.0, 0.0, 0.0)))

    elif id_str == "bld_dock":
        h = 16.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        p_crane = rig.add_part("crane", (10.0, 2.0, 4.0), parent=p_main)
        rig.set_ops(p_crane, "Idle", [sway(1, 15.0, 1)])
        rig.set_ops(p_crane, "Move", [sway(1, 15.0, 1)])

        parts.append(P(box, 36.0, 2.0, 16.0, part=p_main, at=(0.0, 1.0, 0.0), trim="concrete", keep=True, name="pier"))
        parts.append(P(box, 18.0, 7.5, 11.0, part=p_main, at=(-8.0, 5.75, 0.0), trim="roof_metal", keep=True, name="warehouse"))
        parts.append(P(box, 18.2, 1.6, 11.2, part=p_main, at=(-8.0, 5.5, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_stripe"))
        parts.append(P(cylinder, 0.8, 0.6, 6.0, part=p_crane, at=(10.0, 5.0, 4.0), trim="steel_plain", keep=True, name="crane_body"))
        parts.append(P(box, 8.0, 0.6, 0.6, part=p_crane, at=(12.0, 8.0, 4.0), trim="hazard_stripe", keep=True, name="crane_arm"))
        # 4 Mooring pilings
        for px, pz in ((-16.0, 8.5), (-6.0, 8.5), (6.0, 8.5), (16.0, 8.5)):
            parts.append(P(cylinder, 0.5, 0.5, 3.5, part=p_main, at=(px, 1.75, pz), trim="wood_log", keep=False, name="piling"))
        hardpoints.append(Hardpoint(4, p_main, (18.0, 0.0, 0.0)))

    elif id_str == "bld_library":
        h = 17.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        parts.append(P(box, 22.0, 2.0, 18.0, part=p_main, at=(0.0, 1.0, 0.0), trim="stone_smooth", keep=True, name="base"))
        parts.append(P(box, 18.0, 8.0, 15.0, part=p_main, at=(0.0, 6.0, 0.0), trim="stone_block", keep=True, name="hall"))
        parts.append(P(sphere, 5.5, part=p_main, at=(0.0, 12.0, 0.0), trim="roof_metal", keep=True, name="dome"))
        # Columns
        for cz in (-6.0, -2.0, 2.0, 6.0):
            parts.append(P(cylinder, 0.45, 0.45, 7.5, part=p_main, at=(9.5, 5.75, cz), trim="stone_smooth", keep=False, name="col"))
        parts.append(P(box, 18.2, 1.8, 4.0, part=p_main, at=(0.0, 8.5, 5.5), trim="cloth_tunic", team=True, keep=True, name="team_frieze"))

    elif id_str == "bld_tower":
        h = 16.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        parts.append(P(cylinder, 2.5, 2.0, 14.5, part=p_main, at=(0.0, 7.25, 0.0), trim="stone_block", keep=True, name="tower_body"))
        p_decor = rig.add_part("decor", (0.0, 0.0, 0.0), parent=p_main)
        parts.append(P(cylinder, 2.7, 2.7, 1.5, part=p_main, at=(0.0, 15.25, 0.0), trim="stone_smooth", keep=True, name="battlement"))
        for ang in (0.0, 45.0, 90.0, 135.0, 180.0, 225.0, 270.0, 315.0):
            rr = math.radians(ang)
            parts.append(P(box, 0.75, 1.0, 0.75, part=p_decor, at=(2.35 * math.cos(rr), 16.5, 2.35 * math.sin(rr)), trim="stone_block", keep=False, name="merlon"))
        parts.append(P(box, 1.4, 5.0, 0.1, part=p_main, at=(0.0, 8.5, 2.2), trim="cloth_tunic", team=True, keep=True, name="banner"))
        # 3 Buttress pillars offset radially
        for rot_y in (0.0, 120.0, 240.0):
            rad = math.radians(rot_y)
            bx = 2.4 * math.cos(rad)
            bz = 2.4 * math.sin(rad)
            parts.append(P(cylinder, 0.6, 0.4, 8.0, part=p_main, at=(bx, 4.0, bz), trim="stone_smooth", keep=False, name="buttress"))
        hardpoints.append(Hardpoint(0, p_main, (0.0, 16.0, 0.0)))

    elif id_str == "bld_sam_site":
        h = 6.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        parts.append(P(box, 16.0, 2.0, 16.0, part=p_main, at=(0.0, 1.0, 0.0), trim="concrete", keep=True, name="bunker"))
        parts.append(P(box, 16.2, 0.8, 16.2, part=p_main, at=(0.0, 1.4, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_stripe"))
        # Radar dome on bunker
        parts.append(P(sphere, 2.5, part=p_main, at=(0.0, 3.5, 0.0), trim="roof_metal", keep=True, name="radar_dome"))
        for sx, sz in ((-4.0, 0.0), (0.0, -4.0), (4.0, 2.0)):
            parts.append(P(box, 1.2, 1.2, 5.5, part=p_main, at=(sx, 3.2, sz), rot=(-35.0, 0.0, 0.0), trim="armor_grey", keep=True, name="launcher"))
        hardpoints.append(Hardpoint(0, p_main, (2.0, 4.0, 0.0)))

    elif id_str == "bld_radar":
        h = 16.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        p_dish = rig.add_part("dish", (0.0, 12.5, 0.0), parent=p_main)
        rig.set_ops(p_dish, "Idle", [spin(1, 1)])
        rig.set_ops(p_dish, "Move", [spin(1, 1)])

        parts.append(P(box, 14.0, 4.0, 14.0, part=p_main, at=(0.0, 2.0, 0.0), trim="concrete", keep=True, name="base"))
        parts.append(P(box, 14.2, 1.2, 14.2, part=p_main, at=(0.0, 3.0, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_stripe"))
        parts.append(P(cylinder, 1.2, 0.8, 7.0, part=p_main, at=(0.0, 7.5, 0.0), trim="steel_plain", keep=True, name="mast"))
        parts.append(P(box, 1.2, 2.5, 6.0, part=p_dish, at=(0.0, 12.5, 0.0), trim="hazard_stripe", keep=True, name="dish"))
        # 3 Corner generator cylinders
        for gx, gz in ((-5.0, -5.0), (-5.0, 5.0), (5.0, -5.0)):
            parts.append(P(cylinder, 0.8, 0.8, 2.0, part=p_main, at=(gx, 5.0, gz), trim="steel_worn", keep=False, name="gen"))

    elif id_str == "bld_silo":
        h = 15.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        parts.append(P(cylinder, 3.5, 3.5, 11.2, part=p_main, at=(-3.8, 5.6, 0.0), trim="concrete", keep=True, name="silo1"))
        parts.append(P(cylinder, 3.5, 3.5, 11.2, part=p_main, at=(3.8, 5.6, 0.0), trim="concrete", keep=True, name="silo2"))
        # Lift domes so they do not share circular seam
        parts.append(P(sphere, 3.5, part=p_main, at=(-3.8, 12.2, 0.0), trim="roof_metal", keep=True, name="dome1"))
        parts.append(P(sphere, 3.5, part=p_main, at=(3.8, 12.2, 0.0), trim="roof_metal", keep=True, name="dome2"))
        parts.append(P(box, 14.5, 1.6, 7.2, part=p_main, at=(0.0, 6.0, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_band"))
        parts.append(P(box, 2.0, 0.4, 2.0, part=p_main, at=(0.0, 12.5, 0.0), trim="hazard_stripe", keep=True, name="hatch"))

    elif id_str == "bld_refinery":
        h = 32.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        p_pump = rig.add_part("pumpjack", (-6.0, 1.0, 0.0), parent=p_main)
        rig.set_ops(p_pump, "Idle", [sway(2, 20.0, 1)])
        rig.set_ops(p_pump, "Move", [sway(2, 20.0, 1)])

        # Tanks
        parts.append(P(cylinder, 4.5, 4.5, 7.5, part=p_main, at=(8.0, 3.75, -6.5), trim="steel_plain", keep=True, name="tank1"))
        parts.append(P(cylinder, 4.5, 4.5, 7.5, part=p_main, at=(8.0, 3.75, 6.5), trim="steel_plain", keep=True, name="tank2"))
        parts.append(P(cylinder, 1.5, 1.3, 26.0, part=p_main, at=(-8.0, 13.0, -6.0), trim="steel_plain", keep=True, name="column"))
        parts.append(P(cylinder, 1.1, 0.8, 30.0, part=p_main, at=(-8.0, 15.0, 6.0), trim="brick", keep=True, name="stack"))
        parts.append(P(box, 9.2, 1.8, 4.0, part=p_main, at=(8.0, 4.0, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_band"))
        parts.append(P(box, 5.0, 0.8, 0.8, part=p_pump, at=(-6.0, 4.0, 0.0), trim="steel_worn", keep=True, name="beam"))

    return Model(id_str, category=4, target_dim_m=target_dim, parts=parts, rig=rig, hardpoints=hardpoints)
