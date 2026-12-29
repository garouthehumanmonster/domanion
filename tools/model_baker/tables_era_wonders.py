"""tables_era_wonders.py - Sprint 5 Era Progression Buildings, Wonders, Scaffolding,
Specialists, and Naval Craft (model slots 71..103, keeping 0..70 locked in place).
"""

import math
import numpy as np

import params
from prims import box, taper_box, cylinder, sphere, wedge, prism, Piece
from meshbuilder import Part
from rig import Rig
from anim import sway, bob, pulse, kick, tip, sink, spin
from model import Model, Hardpoint, P
from gen_humanoid import HumanoidSpec, make_humanoid
from gen_ground import make_mounted, make_siege


def _add_colonnade(parts: list[Part], p_idx: int, xs: tuple[float, ...], z: float, y_center: float, h: float, r: float = 0.42, trim: str = "stone_smooth") -> None:
    for x in xs:
        parts.append(P(cylinder, r, r * 0.9, h, part=p_idx, at=(x, y_center, z), trim=trim, keep=False, name="col"))


def _make_era_building(id_str: str, target_dim: float) -> Model:
    rig = Rig()
    parts: list[Part] = []
    hardpoints: list[Hardpoint] = []
    p_main = rig.add_part("main", (0.0, 0.0, 0.0), parent=-1)

    if id_str == "bld_barracks_gunpowder":
        h = 13.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        parts.append(P(box, 23.0, 2.0, 15.0, part=p_main, at=(0.0, 1.0, 0.0), trim="stone_block", keep=True, name="plinth"))
        parts.append(P(box, 20.0, 7.2, 12.0, part=p_main, at=(0.0, 5.6, 0.0), trim="brick", keep=True, name="hall"))
        parts.append(P(box, 20.4, 1.8, 12.4, part=p_main, at=(0.0, 8.2, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_band"))
        parts.append(P(taper_box, 21.8, 13.8, 18.0, 2.6, 4.0, part=p_main, at=(0.0, 11.2, 0.0), trim="roof_tile", keep=True, name="roof"))
        parts.append(P(box, 5.2, 5.8, 2.4, part=p_main, at=(0.0, 4.9, 6.4), trim="stone_smooth", keep=True, name="gate"))
        # Corner bastions + ornamental finials (drop on LOD2)
        for cx, cz in ((-9.2, -5.2), (9.2, -5.2), (-9.2, 5.2), (9.2, 5.2)):
            parts.append(P(box, 3.4, 9.2, 3.4, part=p_main, at=(cx, 6.6, cz), trim="stone_smooth", keep=False, name="bastion"))
            parts.append(P(cylinder, 1.5, 0.2, 2.6, part=p_main, at=(cx, 12.6, cz), trim="roof_metal", keep=False, name="cap"))
        _add_colonnade(parts, p_main, (-6.5, -3.5, 3.5, 6.5), 6.2, 4.0, 3.8, 0.4)
        for mx in (-7.5, -4.5, -1.5, 1.5, 4.5, 7.5):
            parts.append(P(cylinder, 0.45, 0.40, 2.2, part=p_main, at=(mx, 10.2, 6.2), trim="stone_smooth", keep=False, name="merlon"))
        for gx in (-6.0, -3.0, 3.0, 6.0):
            parts.append(P(box, 1.2, 2.0, 0.3, part=p_main, at=(gx, 6.2, -6.1), trim="glass_window", keep=False, name="win"))
        hardpoints.append(Hardpoint(params.HP_HATCH, p_main, (10.5, 0.0, 0.0)))

    elif id_str == "bld_barracks_modern":
        h = 14.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        p_radar = rig.add_part("radar", (7.0, 12.2, -3.0), parent=p_main)
        rig.set_ops(p_radar, "Idle", [spin(1, 1)])
        parts.append(P(box, 23.0, 1.6, 15.0, part=p_main, at=(0.0, 0.8, 0.0), trim="concrete", keep=True, name="pad"))
        parts.append(P(box, 20.4, 7.0, 12.4, part=p_main, at=(0.0, 5.1, 0.0), trim="concrete_panel", keep=True, name="hq"))
        parts.append(P(box, 18.0, 2.4, 12.6, part=p_main, at=(0.0, 5.8, 0.0), trim="glass_window", keep=True, name="windows"))
        parts.append(P(box, 20.6, 1.6, 12.6, part=p_main, at=(0.0, 8.2, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_band"))
        parts.append(P(box, 5.0, 10.4, 5.0, part=p_main, at=(7.0, 6.0, -3.0), trim="concrete", keep=True, name="tower"))
        parts.append(P(box, 0.8, 1.8, 3.6, part=p_radar, at=(7.0, 12.6, -3.0), trim="steel_plain", keep=True, name="dish"))
        # Roof HVAC cylinders + perimeter bollards (LOD0/LOD1 detail)
        for ax in (-7.5, -4.5, -1.5, 1.5):
            parts.append(P(cylinder, 1.1, 1.1, 1.6, part=p_main, at=(ax, 9.5, 0.0), trim="steel_worn", keep=False, name="hvac"))
        for bx in (-9.0, -4.5, 0.0, 4.5, 9.0):
            parts.append(P(cylinder, 0.35, 0.35, 1.8, part=p_main, at=(bx, 2.5, 6.9), trim="steel_plain", keep=False, name="bollard"))
        hardpoints.append(Hardpoint(params.HP_HATCH, p_main, (10.5, 0.0, 0.0)))

    elif id_str == "bld_market_gunpowder":
        h = 12.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        parts.append(P(box, 19.0, 1.6, 19.0, part=p_main, at=(0.0, 0.8, 0.0), trim="stone_smooth", keep=True, name="plaza"))
        parts.append(P(box, 14.0, 6.2, 11.0, part=p_main, at=(0.0, 4.7, 0.0), trim="brick", keep=True, name="arcade"))
        parts.append(P(taper_box, 15.6, 12.6, 13.0, 2.0, 3.8, part=p_main, at=(0.0, 9.7, 0.0), trim="roof_tile", keep=True, name="roof"))
        parts.append(P(box, 4.2, 10.5, 4.2, part=p_main, at=(0.0, 6.85, 0.0), trim="stone_block", keep=True, name="clocktower"))
        parts.append(P(taper_box, 4.6, 4.6, 0.4, 0.4, 2.8, part=p_main, at=(0.0, 13.6, 0.0), trim="roof_metal", keep=True, name="spire"))
        for sx in (-6.5, 6.5):
            parts.append(P(box, 3.4, 2.6, 10.0, part=p_main, at=(sx, 2.9, 0.0), trim="cloth_tunic", team=True, keep=True, name="awning"))
        _add_colonnade(parts, p_main, (-6.5, -3.2, 0.0, 3.2, 6.5), 7.6, 3.6, 4.0, 0.35)
        _add_colonnade(parts, p_main, (-6.5, -3.2, 0.0, 3.2, 6.5), -7.6, 3.6, 4.0, 0.35)

    elif id_str == "bld_market_modern":
        h = 15.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        parts.append(P(box, 19.2, 1.4, 19.2, part=p_main, at=(0.0, 0.7, 0.0), trim="concrete", keep=True, name="plaza"))
        parts.append(P(box, 14.0, 10.5, 13.0, part=p_main, at=(0.0, 6.65, 0.0), trim="glass_window", keep=True, name="atrium"))
        parts.append(P(box, 14.6, 2.0, 13.6, part=p_main, at=(0.0, 11.4, 0.0), trim="cloth_tunic", team=True, keep=True, name="crown"))
        parts.append(P(box, 15.2, 1.0, 14.2, part=p_main, at=(0.0, 12.9, 0.0), trim="steel_plain", keep=True, name="roof"))
        for cx, cz in ((-6.8, -6.2), (6.8, -6.2), (-6.8, 6.2), (6.8, 6.2), (0.0, 6.6), (0.0, -6.6)):
            parts.append(P(cylinder, 0.55, 0.55, 11.5, part=p_main, at=(cx, 7.1, cz), trim="steel_plain", keep=False, name="pillar"))
        parts.append(P(sphere, 2.4, part=p_main, at=(0.0, 15.8, 0.0), trim="glass_window", keep=False, name="skylight"))

    elif id_str == "bld_library_gunpowder":
        h = 19.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        parts.append(P(box, 24.0, 2.0, 19.0, part=p_main, at=(0.0, 1.0, 0.0), trim="stone_smooth", keep=True, name="plinth"))
        parts.append(P(box, 20.0, 8.5, 15.5, part=p_main, at=(0.0, 6.25, 0.0), trim="brick", keep=True, name="hall"))
        parts.append(P(cylinder, 5.2, 5.0, 4.0, part=p_main, at=(0.0, 12.5, 0.0), trim="stone_smooth", keep=True, name="drum"))
        parts.append(P(sphere, 5.0, part=p_main, at=(0.0, 15.2, 0.0), trim="roof_metal", keep=True, name="dome"))
        parts.append(P(box, 20.4, 1.8, 15.9, part=p_main, at=(0.0, 9.6, 0.0), trim="cloth_tunic", team=True, keep=True, name="frieze"))
        for cz in (-6.0, -2.0, 2.0, 6.0):
            parts.append(P(cylinder, 0.45, 0.42, 8.2, part=p_main, at=(10.4, 6.1, cz), trim="stone_smooth", keep=False, name="col"))

    elif id_str == "bld_library_modern":
        h = 18.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        p_dish = rig.add_part("dish", (-6.0, 14.5, 0.0), parent=p_main)
        rig.set_ops(p_dish, "Idle", [spin(1, 1)])
        parts.append(P(box, 24.0, 1.4, 19.0, part=p_main, at=(0.0, 0.7, 0.0), trim="concrete", keep=True, name="plaza"))
        parts.append(P(box, 21.0, 9.0, 15.0, part=p_main, at=(0.0, 5.9, 0.0), trim="concrete_panel", keep=True, name="campus"))
        parts.append(P(box, 18.0, 7.0, 15.4, part=p_main, at=(0.0, 6.0, 0.0), trim="glass_window", keep=True, name="glass"))
        parts.append(P(box, 21.4, 1.8, 15.4, part=p_main, at=(0.0, 10.0, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_trim"))
        parts.append(P(sphere, 4.2, part=p_main, at=(5.0, 12.2, 0.0), trim="stone_smooth", keep=True, name="observatory"))
        parts.append(P(cylinder, 1.8, 1.8, 0.5, part=p_dish, at=(-6.0, 14.5, 0.0), trim="steel_plain", keep=True, name="dish"))

    elif id_str == "bld_tower_gunpowder":
        h = 15.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        parts.append(P(taper_box, 13.0, 13.0, 10.5, 10.5, 6.5, part=p_main, at=(0.0, 3.25, 0.0), trim="stone_block", keep=True, name="star_base"))
        parts.append(P(box, 9.6, 6.2, 9.6, part=p_main, at=(0.0, 9.6, 0.0), trim="brick", keep=True, name="keep"))
        parts.append(P(box, 10.2, 1.6, 10.2, part=p_main, at=(0.0, 12.2, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_band"))
        for cx, cz in ((-4.6, -4.6), (4.6, -4.6), (-4.6, 4.6), (4.6, 4.6)):
            parts.append(P(cylinder, 1.2, 1.0, 8.0, part=p_main, at=(cx, 9.0, cz), trim="stone_smooth", keep=False, name="turret"))
        parts.append(P(cylinder, 0.45, 0.35, 4.2, part=p_main, at=(3.5, 11.0, 0.0), rot=(0.0, 0.0, -90.0), trim="steel_worn", keep=True, name="cannon"))
        hardpoints.append(Hardpoint(params.HP_MUZZLE, p_main, (5.6, 11.0, 0.0)))

    elif id_str == "bld_tower_modern":
        h = 14.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        p_turret = rig.add_part("turret", (0.0, 10.5, 0.0), parent=p_main)
        rig.set_ops(p_turret, "Idle", [sway(1, 20.0, 1)])
        parts.append(P(taper_box, 14.0, 14.0, 11.0, 11.0, 5.5, part=p_main, at=(0.0, 2.75, 0.0), trim="concrete", keep=True, name="bunker"))
        parts.append(P(box, 8.6, 4.5, 8.6, part=p_main, at=(0.0, 7.75, 0.0), trim="concrete_panel", keep=True, name="core"))
        parts.append(P(box, 9.0, 1.5, 9.0, part=p_main, at=(0.0, 8.8, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_band"))
        parts.append(P(box, 4.4, 2.2, 4.0, part=p_turret, at=(0.0, 11.1, 0.0), trim="armor_grey", keep=True, name="turret_box"))
        parts.append(P(cylinder, 0.32, 0.26, 4.5, part=p_turret, at=(3.2, 11.2, 0.0), rot=(0.0, 0.0, -90.0), trim="steel_plain", keep=True, name="barrel"))
        for cx, cz in ((-5.4, -5.4), (5.4, -5.4), (-5.4, 5.4), (5.4, 5.4)):
            parts.append(P(cylinder, 0.9, 0.8, 4.2, part=p_main, at=(cx, 6.2, cz), trim="steel_worn", keep=False, name="sensor_pod"))
        hardpoints.append(Hardpoint(params.HP_MUZZLE, p_turret, (5.5, 11.2, 0.0)))

    elif id_str == "bld_farm_gunpowder":
        h = 17.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        p_blades = rig.add_part("blades", (-6.0, 12.5, 4.0), parent=p_main)
        rig.set_ops(p_blades, "Idle", [spin(0, 1)])
        rig.set_ops(p_blades, "Move", [spin(0, 1)])
        parts.append(P(box, 23.0, 1.4, 17.5, part=p_main, at=(0.0, 0.7, 0.0), trim="stone_block", keep=True, name="plinth"))
        parts.append(P(cylinder, 3.6, 2.2, 12.0, part=p_main, at=(-6.0, 7.4, 0.0), trim="stone_smooth", keep=True, name="mill_tower"))
        parts.append(P(taper_box, 4.8, 4.8, 0.6, 0.6, 3.0, part=p_main, at=(-6.0, 15.0, 0.0), trim="roof_tile", keep=True, name="mill_cap"))
        parts.append(P(box, 10.5, 0.4, 15.5, part=p_main, at=(5.5, 1.6, 0.0), trim="gold", keep=True, name="wheat"))
        parts.append(P(box, 6.2, 1.6, 6.2, part=p_main, at=(-6.0, 5.2, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_band"))
        parts.append(P(box, 0.16, 9.0, 0.9, part=p_blades, at=(-6.0, 12.5, 4.0), trim="wood_planks", keep=True, name="sail1"))
        parts.append(P(box, 0.16, 0.9, 9.0, part=p_blades, at=(-6.0, 12.5, 4.0), trim="wood_planks", keep=True, name="sail2"))
        # Haystacks + wooden fence posts
        for hz in (-5.0, 0.0, 5.0):
            parts.append(P(cylinder, 1.4, 1.2, 1.6, part=p_main, at=(0.5, 2.2, hz), trim="gold", keep=False, name="hay"))
        for fx in (1.5, 5.5, 9.5):
            parts.append(P(cylinder, 0.2, 0.2, 1.8, part=p_main, at=(fx, 2.3, 8.2), trim="wood_log", keep=False, name="fence"))

    elif id_str == "bld_farm_modern":
        h = 15.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        parts.append(P(box, 23.5, 1.2, 17.5, part=p_main, at=(0.0, 0.6, 0.0), trim="concrete", keep=True, name="pad"))
        parts.append(P(box, 11.0, 6.5, 8.5, part=p_main, at=(-4.5, 4.45, 0.0), trim="roof_metal", keep=True, name="barn"))
        parts.append(P(box, 11.4, 1.8, 8.9, part=p_main, at=(-4.5, 5.5, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_band"))
        parts.append(P(box, 10.5, 0.35, 15.5, part=p_main, at=(6.0, 1.4, 0.0), trim="grass_tuft", keep=True, name="field"))
        for sz in (-4.5, 4.5):
            parts.append(P(cylinder, 2.4, 2.4, 11.0, part=p_main, at=(-9.0, 6.7, sz), trim="steel_plain", keep=True, name="silo"))
            parts.append(P(sphere, 2.4, part=p_main, at=(-9.0, 12.6, sz), trim="steel_worn", keep=False, name="dome"))

    elif id_str == "bld_house_gunpowder":
        h = 8.5
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        parts.append(P(box, 8.2, 1.0, 6.8, part=p_main, at=(0.0, 0.5, 0.0), trim="stone_block", keep=True, name="base"))
        parts.append(P(box, 7.6, 5.2, 6.2, part=p_main, at=(0.0, 3.6, 0.0), trim="brick", keep=True, name="walls"))
        parts.append(P(taper_box, 8.6, 7.2, 7.2, 1.2, 2.8, part=p_main, at=(0.0, 7.6, 0.0), trim="roof_metal", keep=True, name="roof"))
        parts.append(P(box, 7.8, 1.2, 6.4, part=p_main, at=(0.0, 4.4, 0.0), trim="cloth_tunic", team=True, keep=True, name="trim"))
        parts.append(P(box, 0.9, 2.8, 0.9, part=p_main, at=(-2.2, 7.5, 1.4), trim="brick", keep=False, name="chimney"))
        for cx, cz in ((-3.5, 3.3), (-1.2, 3.3), (1.2, 3.3), (3.5, 3.3), (-3.5, -3.3), (3.5, -3.3)):
            parts.append(P(cylinder, 0.24, 0.22, 4.8, part=p_main, at=(cx, 3.4, cz), trim="stone_smooth", keep=False, name="pilaster"))

    elif id_str == "bld_house_modern":
        h = 9.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        parts.append(P(box, 8.4, 7.6, 6.6, part=p_main, at=(0.0, 3.8, 0.0), trim="concrete_panel", keep=True, name="block"))
        parts.append(P(box, 8.6, 4.8, 5.2, part=p_main, at=(0.0, 4.2, 0.0), trim="glass_window", keep=True, name="windows"))
        parts.append(P(box, 8.8, 1.2, 6.9, part=p_main, at=(0.0, 7.2, 0.0), trim="cloth_tunic", team=True, keep=True, name="band"))
        for ax in (-2.6, 0.0, 2.6):
            parts.append(P(cylinder, 0.55, 0.55, 1.1, part=p_main, at=(ax, 8.2, 0.0), trim="steel_worn", keep=False, name="ac_unit"))
        for px, pz in ((-3.9, 3.1), (3.9, 3.1), (-3.9, -3.1), (3.9, -3.1)):
            parts.append(P(cylinder, 0.30, 0.30, 7.6, part=p_main, at=(px, 3.8, pz), trim="steel_plain", keep=False, name="corner"))

    elif id_str == "bld_dock_gunpowder":
        h = 16.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        p_crane = rig.add_part("crane", (10.0, 2.0, 4.0), parent=p_main)
        rig.set_ops(p_crane, "Idle", [sway(1, 12.0, 1)])
        parts.append(P(box, 36.0, 2.2, 16.0, part=p_main, at=(0.0, 1.1, 0.0), trim="stone_block", keep=True, name="pier"))
        parts.append(P(box, 18.0, 7.5, 11.0, part=p_main, at=(-8.0, 5.95, 0.0), trim="brick", keep=True, name="warehouse"))
        parts.append(P(taper_box, 19.2, 12.2, 16.0, 2.0, 3.6, part=p_main, at=(-8.0, 11.6, 0.0), trim="roof_tile", keep=True, name="roof"))
        parts.append(P(box, 18.4, 1.8, 11.4, part=p_main, at=(-8.0, 6.2, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_band"))
        parts.append(P(cylinder, 0.7, 0.5, 7.0, part=p_crane, at=(10.0, 5.5, 4.0), trim="wood_log", keep=True, name="crane_mast"))
        parts.append(P(box, 8.5, 0.6, 0.6, part=p_crane, at=(12.5, 8.8, 4.0), trim="wood_planks", keep=True, name="crane_boom"))
        for px in (-16.0, -8.0, 0.0, 8.0, 16.0):
            parts.append(P(cylinder, 0.55, 0.50, 3.8, part=p_main, at=(px, 1.9, 8.4), trim="wood_log", keep=False, name="piling"))
        hardpoints.append(Hardpoint(params.HP_HATCH, p_main, (18.0, 0.0, 0.0)))

    elif id_str == "bld_dock_modern":
        h = 20.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        p_crane = rig.add_part("crane", (10.0, 2.0, 0.0), parent=p_main)
        rig.set_ops(p_crane, "Idle", [sway(1, 10.0, 1)])
        parts.append(P(box, 38.0, 2.2, 17.0, part=p_main, at=(0.0, 1.1, 0.0), trim="concrete", keep=True, name="pier"))
        parts.append(P(box, 18.0, 8.0, 12.0, part=p_main, at=(-9.0, 6.2, 0.0), trim="concrete_panel", keep=True, name="terminal"))
        parts.append(P(box, 18.4, 2.0, 12.4, part=p_main, at=(-9.0, 7.2, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_band"))
        parts.append(P(box, 2.0, 14.0, 8.0, part=p_crane, at=(10.0, 9.2, 0.0), trim="steel_plain", keep=True, name="gantry"))
        parts.append(P(box, 14.0, 1.4, 2.0, part=p_crane, at=(12.0, 16.3, 0.0), trim="hazard_stripe", keep=True, name="jib"))
        for px in (-16.0, -8.0, 0.0, 8.0, 16.0):
            parts.append(P(cylinder, 0.65, 0.65, 3.6, part=p_main, at=(px, 1.8, 8.8), trim="steel_worn", keep=False, name="bollard"))
            parts.append(P(cylinder, 0.65, 0.65, 3.6, part=p_main, at=(px, 1.8, -8.8), trim="steel_worn", keep=False, name="bollard_b"))
        hardpoints.append(Hardpoint(params.HP_HATCH, p_main, (19.0, 0.0, 0.0)))

    elif id_str == "bld_senate":
        h = 22.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        parts.append(P(box, 26.0, 2.4, 20.0, part=p_main, at=(0.0, 1.2, 0.0), trim="stone_smooth", keep=True, name="steps"))
        parts.append(P(box, 22.0, 8.5, 16.0, part=p_main, at=(0.0, 6.65, 0.0), trim="stone_smooth", keep=True, name="hall"))
        parts.append(P(cylinder, 6.0, 5.6, 4.5, part=p_main, at=(0.0, 13.15, 0.0), trim="stone_block", keep=True, name="drum"))
        parts.append(P(sphere, 5.6, part=p_main, at=(0.0, 16.0, 0.0), trim="gold", keep=True, name="capitol_dome"))
        parts.append(P(box, 22.4, 2.0, 16.4, part=p_main, at=(0.0, 9.8, 0.0), trim="cloth_tunic", team=True, keep=True, name="frieze"))
        _add_colonnade(parts, p_main, (-8.5, -5.0, -1.7, 1.7, 5.0, 8.5), 8.8, 6.6, 8.4, 0.52)

    elif id_str == "bld_scaffold":
        h = 16.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        parts.append(P(box, 18.0, 0.6, 18.0, part=p_main, at=(0.0, 0.3, 0.0), trim="wood_planks", keep=True, name="base_deck"))
        parts.append(P(box, 16.0, 0.5, 16.0, part=p_main, at=(0.0, 6.0, 0.0), trim="wood_planks", keep=True, name="mid_deck"))
        parts.append(P(box, 14.0, 0.5, 14.0, part=p_main, at=(0.0, 11.5, 0.0), trim="wood_planks", keep=True, name="top_deck"))
        for cx, cz in ((-8.2, -8.2), (8.2, -8.2), (-8.2, 8.2), (8.2, 8.2), (0.0, -8.2), (0.0, 8.2)):
            parts.append(P(cylinder, 0.38, 0.35, 14.0, part=p_main, at=(cx, 7.0, cz), trim="wood_log", keep=True, name="post"))
        parts.append(P(box, 16.4, 2.2, 0.3, part=p_main, at=(0.0, 8.5, 8.3), trim="cloth_tunic", team=True, keep=True, name="tarp_f"))
        parts.append(P(box, 16.4, 2.2, 0.3, part=p_main, at=(0.0, 8.5, -8.3), trim="cloth_tunic", team=True, keep=True, name="tarp_b"))
        parts.append(P(cylinder, 0.45, 0.35, 5.0, part=p_main, at=(5.0, 14.0, 0.0), trim="steel_worn", keep=False, name="crane_post"))
        parts.append(P(box, 9.0, 0.5, 0.5, part=p_main, at=(7.0, 16.0, 0.0), rot=(0.0, 0.0, 18.0), trim="hazard_stripe", keep=False, name="crane_arm"))

    elif id_str == "bld_wonder_pyramids":
        h = 28.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        parts.append(P(box, 40.0, 2.0, 40.0, part=p_main, at=(0.0, 1.0, 0.0), trim="stone_block", keep=True, name="plaza"))
        parts.append(P(taper_box, 36.0, 36.0, 6.0, 6.0, 22.0, part=p_main, at=(0.0, 13.0, 0.0), trim="armor_desert", keep=True, name="pyramid"))
        parts.append(P(taper_box, 6.2, 6.2, 0.4, 0.4, 4.8, part=p_main, at=(0.0, 26.5, 0.0), trim="gold", keep=True, name="capstone"))
        parts.append(P(box, 36.4, 2.4, 36.4, part=p_main, at=(0.0, 3.2, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_trim"))
        for ox, oz in ((-15.0, 16.0), (15.0, 16.0), (-15.0, -16.0), (15.0, -16.0)):
            parts.append(P(cylinder, 1.2, 0.4, 12.0, part=p_main, at=(ox, 8.0, oz), trim="stone_smooth", keep=False, name="obelisk"))
            parts.append(P(sphere, 0.9, part=p_main, at=(ox, 14.8, oz), trim="gold", keep=False, name="orb"))

    elif id_str == "bld_wonder_colossus":
        h = 36.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        # Twin stepped marble harbor pedestals + bronze titan with radiant Helios crown & torch
        parts.append(P(box, 28.0, 2.6, 22.0, part=p_main, at=(0.0, 1.3, 0.0), trim="stone_block", keep=True, name="harbor_base"))
        parts.append(P(taper_box, 9.0, 9.0, 7.2, 7.2, 4.4, part=p_main, at=(-5.8, 4.8, 0.0), trim="stone_smooth", keep=True, name="pedestal_l"))
        parts.append(P(taper_box, 9.0, 9.0, 7.2, 7.2, 4.4, part=p_main, at=(5.8, 4.8, 0.0), trim="stone_smooth", keep=True, name="pedestal_r"))
        parts.append(P(box, 28.4, 1.8, 22.4, part=p_main, at=(0.0, 2.2, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_trim"))
        parts.append(P(cylinder, 2.1, 1.6, 11.5, part=p_main, at=(-4.8, 12.6, 0.0), rot=(0.0, 0.0, -8.0), trim="gold", keep=True, name="leg_l"))
        parts.append(P(cylinder, 2.1, 1.6, 11.5, part=p_main, at=(4.8, 12.6, 0.0), rot=(0.0, 0.0, 8.0), trim="gold", keep=True, name="leg_r"))
        parts.append(P(taper_box, 8.2, 4.6, 10.6, 5.6, 9.2, part=p_main, at=(0.0, 22.4, 0.0), trim="gold", keep=True, name="torso"))
        parts.append(P(taper_box, 6.0, 1.4, 9.6, 1.8, 12.0, part=p_main, at=(0.0, 20.0, -3.2), rot=(12.0, 0.0, 0.0), trim="cloth_tunic", team=True, keep=False, name="draped_cloak"))
        parts.append(P(sphere, 2.4, part=p_main, at=(0.0, 29.4, 0.0), trim="gold", keep=True, name="head"))
        for ang in (-50.0, -25.0, 0.0, 25.0, 50.0):
            parts.append(P(cylinder, 0.45, 0.05, 3.6, part=p_main, at=(0.0, 31.8, 0.0), rot=(0.0, 0.0, ang), trim="gold", keep=False, name="crown_ray"))
        parts.append(P(cylinder, 1.1, 0.85, 8.5, part=p_main, at=(6.6, 29.5, 0.0), rot=(0.0, 0.0, -14.0), trim="gold", keep=True, name="torch_arm"))
        parts.append(P(cylinder, 1.1, 0.85, 7.2, part=p_main, at=(-6.0, 23.0, 0.0), rot=(0.0, 0.0, 18.0), trim="gold", keep=False, name="left_arm"))
        parts.append(P(cylinder, 1.8, 0.9, 2.2, part=p_main, at=(7.6, 34.0, 0.0), trim="steel_worn", keep=False, name="brazier"))
        parts.append(P(sphere, 1.9, part=p_main, at=(7.6, 36.2, 0.0), trim="glow_emissive", emissive=True, keep=False, name="flame"))

    elif id_str == "bld_wonder_gardens":
        h = 24.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        parts.append(P(box, 36.0, 5.0, 36.0, part=p_main, at=(0.0, 2.5, 0.0), trim="stone_block", keep=True, name="tier1"))
        parts.append(P(box, 27.0, 5.0, 27.0, part=p_main, at=(0.0, 7.5, 0.0), trim="stone_smooth", keep=True, name="tier2"))
        parts.append(P(box, 18.0, 5.0, 18.0, part=p_main, at=(0.0, 12.5, 0.0), trim="stone_smooth", keep=True, name="tier3"))
        parts.append(P(box, 10.0, 4.5, 10.0, part=p_main, at=(0.0, 17.25, 0.0), trim="gold", keep=True, name="pavilion"))
        parts.append(P(box, 36.4, 2.0, 36.4, part=p_main, at=(0.0, 4.2, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_band"))
        for gx, gz in ((-14.0, -14.0), (14.0, -14.0), (-14.0, 14.0), (14.0, 14.0)):
            parts.append(P(sphere, 3.4, part=p_main, at=(gx, 6.8, gz), trim="foliage_leaf", keep=True, name="bush1"))
        for gx, gz in ((-9.5, 0.0), (9.5, 0.0), (0.0, -9.5), (0.0, 9.5)):
            parts.append(P(sphere, 2.8, part=p_main, at=(gx, 11.8, gz), trim="foliage_leaf", keep=False, name="bush2"))

    elif id_str == "bld_wonder_taj":
        h = 34.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        parts.append(P(box, 40.0, 2.4, 40.0, part=p_main, at=(0.0, 1.2, 0.0), trim="stone_smooth", keep=True, name="plinth"))
        parts.append(P(box, 22.0, 13.0, 22.0, part=p_main, at=(0.0, 8.9, 0.0), trim="stone_smooth", keep=True, name="mausoleum"))
        parts.append(P(box, 22.4, 2.2, 22.4, part=p_main, at=(0.0, 14.2, 0.0), trim="cloth_tunic", team=True, keep=True, name="frieze"))
        parts.append(P(cylinder, 7.2, 7.0, 5.0, part=p_main, at=(0.0, 17.9, 0.0), trim="stone_smooth", keep=True, name="drum"))
        parts.append(P(sphere, 7.8, part=p_main, at=(0.0, 23.2, 0.0), trim="stone_smooth", keep=True, name="onion_dome"))
        parts.append(P(cylinder, 0.6, 0.1, 5.0, part=p_main, at=(0.0, 32.8, 0.0), trim="gold", keep=True, name="finial"))
        for mx, mz in ((-16.0, -16.0), (16.0, -16.0), (-16.0, 16.0), (16.0, 16.0)):
            parts.append(P(cylinder, 1.6, 1.1, 22.0, part=p_main, at=(mx, 13.4, mz), trim="stone_smooth", keep=True, name="minaret"))
            parts.append(P(sphere, 1.4, part=p_main, at=(mx, 25.2, mz), trim="gold", keep=False, name="min_cap"))

    elif id_str == "bld_wonder_eiffel":
        h = 44.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        parts.append(P(box, 28.0, 1.8, 28.0, part=p_main, at=(0.0, 0.9, 0.0), trim="stone_smooth", keep=True, name="plaza"))
        for lx, lz in ((-8.0, -8.0), (8.0, -8.0), (-8.0, 8.0), (8.0, 8.0)):
            parts.append(P(taper_box, 4.5, 4.5, 2.4, 2.4, 14.0, part=p_main, at=(lx, 8.8, lz), trim="steel_worn", keep=True, name="leg"))
            parts.append(P(cylinder, 0.9, 0.7, 13.5, part=p_main, at=(lx * 0.72, 8.6, lz * 0.72), trim="steel_plain", keep=False, name="brace"))
        parts.append(P(box, 18.0, 2.2, 18.0, part=p_main, at=(0.0, 16.2, 0.0), trim="steel_plain", keep=True, name="deck1"))
        parts.append(P(box, 18.4, 1.6, 18.4, part=p_main, at=(0.0, 16.6, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_deck"))
        parts.append(P(taper_box, 11.6, 11.6, 4.4, 4.4, 11.8, part=p_main, at=(0.0, 23.4, 0.0), trim="steel_worn", keep=True, name="mid_shaft"))
        parts.append(P(taper_box, 4.2, 4.2, 1.0, 1.0, 14.6, part=p_main, at=(0.0, 36.8, 0.0), trim="steel_plain", keep=True, name="spire"))
        parts.append(P(sphere, 1.4, part=p_main, at=(0.0, 44.6, 0.0), trim="gold", keep=False, name="beacon"))

    elif id_str == "bld_wonder_kremlin":
        h = 34.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        parts.append(P(box, 38.0, 6.0, 34.0, part=p_main, at=(0.0, 3.0, 0.0), trim="brick", keep=True, name="fort_wall"))
        parts.append(P(box, 38.4, 2.2, 34.4, part=p_main, at=(0.0, 5.2, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_band"))
        parts.append(P(box, 20.0, 14.0, 18.0, part=p_main, at=(0.0, 13.0, 0.0), trim="stone_smooth", keep=True, name="palace"))
        parts.append(P(cylinder, 4.2, 3.6, 10.0, part=p_main, at=(0.0, 25.0, 0.0), trim="brick", keep=True, name="main_tower"))
        parts.append(P(sphere, 4.2, part=p_main, at=(0.0, 31.4, 0.0), trim="gold", keep=True, name="main_dome"))
        for tx, tz in ((-10.0, -8.0), (10.0, -8.0), (-10.0, 8.0), (10.0, 8.0)):
            parts.append(P(cylinder, 2.4, 2.0, 14.0, part=p_main, at=(tx, 13.0, tz), trim="brick", keep=True, name="spire_tower"))
            parts.append(P(sphere, 2.5, part=p_main, at=(tx, 21.4, tz), trim="roof_tile", keep=False, name="dome"))

    elif id_str == "bld_wonder_space":
        h = 44.0
        rig.set_ops(p_main, "Die", [sink(1, -0.45 * h), tip(2, 3.0)])
        parts.append(P(box, 38.0, 2.6, 32.0, part=p_main, at=(0.0, 1.3, 0.0), trim="concrete", keep=True, name="launchpad"))
        parts.append(P(box, 38.4, 1.8, 32.4, part=p_main, at=(0.0, 2.0, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_trim"))
        parts.append(P(box, 7.0, 34.0, 7.0, part=p_main, at=(-8.0, 19.8, 0.0), trim="brick", keep=True, name="gantry"))
        parts.append(P(cylinder, 3.2, 2.6, 25.6, part=p_main, at=(4.0, 15.6, 0.0), trim="stone_smooth", keep=True, name="stage1"))
        parts.append(P(cylinder, 2.4, 0.3, 9.8, part=p_main, at=(4.0, 33.8, 0.0), trim="steel_plain", keep=True, name="nosecone"))
        # Twin strap-on boosters + tracking dishes
        for bz in (-4.4, 4.4):
            parts.append(P(cylinder, 1.2, 1.0, 18.0, part=p_main, at=(4.0, 11.8, bz), trim="steel_worn", keep=False, name="booster"))
        for dx in (-15.0, 15.0):
            parts.append(P(sphere, 2.2, part=p_main, at=(dx, 5.2, 11.0), trim="steel_plain", keep=False, name="radome"))
        parts.append(P(box, 12.0, 6.0, 10.0, part=p_main, at=(13.0, 5.6, -9.0), trim="concrete_panel", keep=False, name="control"))

    return Model(id_str, category=params.CAT_BUILDING, target_dim_m=target_dim, parts=parts, rig=rig, hardpoints=hardpoints)


def _make_extra_naval(id_str: str, target_dim: float, kind: str, draft: float) -> Model:
    rig = Rig()
    s = target_dim
    p_hull = rig.add_part("hull", (0.0, 0.0, 0.0), parent=-1)
    rig.set_ops(p_hull, "Idle", [bob(1, 0.10, 1), sway(2, 0.8, 1)])
    rig.set_ops(p_hull, "Move", [bob(1, 0.22, 2), sway(2, 1.4, 2)])
    rig.set_ops(p_hull, "Die", [tip(2, -18.0), sink(1, -0.6 * draft)])

    parts: list[Part] = []
    hardpoints: list[Hardpoint] = []

    length = s * 0.94
    beam = s * (0.28 if kind == "fishing" else 0.30)
    freeboard = 1.4 if kind == "fishing" else 2.8
    h = draft + freeboard
    y_mid = (-draft + freeboard) * 0.5
    x0, x1, b = -length * 0.5, length * 0.5, beam * 0.5
    xb = x1 - 0.25 * length
    poly = [(x0, -0.85 * b), (xb, -b), (x1, 0.0), (xb, b), (x0, 0.85 * b)]
    hull_trim = "wood_log" if kind == "fishing" else "steel_worn"
    parts.append(P(prism, poly, h, part=p_hull, at=(0.0, y_mid, 0.0), trim=hull_trim, keep=True, name="hull"))
    parts.append(P(box, length * 0.78, 0.45, beam * 1.03, part=p_hull, at=(0.0, freeboard - 0.15, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_band"))

    if kind == "fishing":
        parts.append(P(box, length * 0.30, 1.8, beam * 0.65, part=p_hull, at=(-length * 0.20, freeboard + 0.9, 0.0), trim="wood_planks", keep=True, name="cabin"))
        parts.append(P(cylinder, 0.16, 0.12, 5.5, part=p_hull, at=(length * 0.10, freeboard + 2.75, 0.0), trim="wood_log", keep=True, name="mast"))
        parts.append(P(box, 0.15, 3.2, 2.8, part=p_hull, at=(length * 0.12, freeboard + 3.2, 0.0), trim="cloth_tunic", team=True, keep=True, name="sail"))
        # Fish barrels & net floats (LOD0/LOD1 detail)
        for bx in (-0.8, 0.4, 1.6, 2.8):
            parts.append(P(cylinder, 0.32, 0.32, 0.75, part=p_hull, at=(bx, freeboard + 0.4, 0.7), trim="wood_planks", keep=False, name="barrel"))
            parts.append(P(cylinder, 0.25, 0.25, 0.65, part=p_hull, at=(bx, freeboard + 0.35, -0.7), trim="wood_log", keep=False, name="buoy"))
    else:
        parts.append(P(box, length * 0.68, 0.35, beam * 0.86, part=p_hull, at=(length * 0.04, freeboard + 0.1, 0.0), trim="concrete_panel", keep=True, name="cargo_deck"))
        parts.append(P(box, length * 0.20, 4.6, beam * 0.78, part=p_hull, at=(-length * 0.32, freeboard + 2.3, 0.0), trim="steel_plain", keep=True, name="bridge"))
        parts.append(P(box, length * 0.16, 1.2, beam * 0.80, part=p_hull, at=(-length * 0.32, freeboard + 3.8, 0.0), trim="glass_window", keep=False, name="bridge_win"))
        parts.append(P(box, 1.6, 3.2, beam * 0.72, part=p_hull, at=(x1 - 0.4, freeboard + 0.8, 0.0), rot=(0.0, 0.0, -20.0), trim="hazard_stripe", keep=True, name="bow_ramp"))
        # Lifeboats, radar mast & deck bollards (LOD0/LOD1 detail)
        parts.append(P(cylinder, 0.35, 0.2, 5.2, part=p_hull, at=(-length * 0.32, freeboard + 7.2, 0.0), trim="steel_plain", keep=False, name="mast"))
        for lx in (-4.0, 2.0, 8.0):
            parts.append(P(cylinder, 0.6, 0.6, 2.4, part=p_hull, at=(lx, freeboard + 0.9, b * 0.82), rot=(0.0, 0.0, 90.0), trim="steel_worn", keep=False, name="lifeboat_l"))
            parts.append(P(cylinder, 0.6, 0.6, 2.4, part=p_hull, at=(lx, freeboard + 0.9, -b * 0.82), rot=(0.0, 0.0, 90.0), trim="steel_worn", keep=False, name="lifeboat_r"))

    hardpoints.append(Hardpoint(params.HP_MUZZLE, p_hull, (x1, freeboard, 0.0)))
    return Model(id_str, category=params.CAT_NAVAL, target_dim_m=target_dim, parts=parts, rig=rig, hardpoints=hardpoints)


def _make_prop_ruins(id_str: str, target_dim: float) -> Model:
    rig = Rig()
    p_main = rig.add_part("main", (0.0, 0.0, 0.0), parent=-1)
    parts = [
        P(box, 5.8, 0.7, 5.2, part=p_main, at=(0.0, 0.35, 0.0), trim="stone_block", keep=True, name="base"),
        P(cylinder, 0.42, 0.38, 4.2, part=p_main, at=(-1.8, 2.8, -1.6), trim="stone_smooth", keep=True, name="col1"),
        P(cylinder, 0.42, 0.38, 3.6, part=p_main, at=(1.8, 2.5, -1.6), trim="stone_smooth", keep=True, name="col2"),
        P(cylinder, 0.42, 0.38, 2.2, part=p_main, at=(-1.8, 1.8, 1.6), trim="stone_smooth", keep=True, name="col3"),
        P(box, 4.4, 0.65, 1.1, part=p_main, at=(0.0, 4.6, -1.6), trim="stone_block", keep=True, name="lintel"),
        P(sphere, 0.9, part=p_main, at=(1.5, 1.2, 1.4), trim="foliage_leaf", keep=False, name="moss"),
    ]
    return Model(id_str, category=params.CAT_PROP, target_dim_m=target_dim, parts=parts, rig=rig, hardpoints=[])


def _make_res_rare_crate(id_str: str, target_dim: float) -> Model:
    rig = Rig()
    p_main = rig.add_part("main", (0.0, 0.0, 0.0), parent=-1)
    p_gem = rig.add_part("gem", (0.0, 2.2, 0.0), parent=p_main)
    rig.set_ops(p_gem, "Idle", [spin(1, 1), bob(1, 0.15, 1)])
    parts = [
        P(taper_box, 3.2, 3.2, 2.2, 2.2, 1.0, part=p_main, at=(0.0, 0.5, 0.0), trim="stone_smooth", keep=True, name="plinth"),
        P(box, 1.4, 1.1, 1.4, part=p_main, at=(0.0, 1.55, 0.0), trim="wood_planks", keep=True, name="crate"),
        P(cylinder, 0.85, 0.1, 1.6, part=p_gem, at=(0.0, 2.6, 0.0), trim="gold", keep=True, name="crystal"),
        P(cylinder, 0.35, 0.05, 1.1, part=p_gem, at=(0.65, 2.3, 0.4), rot=(18.0, 0.0, -22.0), trim="ice_crystal", keep=False, name="shard1"),
        P(cylinder, 0.35, 0.05, 1.1, part=p_gem, at=(-0.65, 2.3, -0.4), rot=(-18.0, 0.0, 22.0), trim="ice_crystal", keep=False, name="shard2"),
    ]
    return Model(id_str, category=params.CAT_RESOURCE, target_dim_m=target_dim, parts=parts, rig=rig, hardpoints=[])


def build_era_wonder_models() -> list[Model]:
    """Build models 71..103 (33 models), total catalog = 104 <= MAX_MODELS (128)."""
    buildings = [
        _make_era_building("bld_barracks_gunpowder", 24.0),  # 71
        _make_era_building("bld_barracks_modern", 24.0),     # 72
        _make_era_building("bld_market_gunpowder", 20.0),    # 73
        _make_era_building("bld_market_modern", 20.0),       # 74
        _make_era_building("bld_library_gunpowder", 26.0),   # 75
        _make_era_building("bld_library_modern", 26.0),      # 76
        _make_era_building("bld_tower_gunpowder", 16.0),     # 77
        _make_era_building("bld_tower_modern", 16.0),        # 78
        _make_era_building("bld_farm_gunpowder", 24.0),      # 79
        _make_era_building("bld_farm_modern", 24.0),         # 80
        _make_era_building("bld_house_gunpowder", 9.0),      # 81
        _make_era_building("bld_house_modern", 9.0),         # 82
        _make_era_building("bld_dock_gunpowder", 40.0),      # 83
        _make_era_building("bld_dock_modern", 40.0),         # 84
        _make_era_building("bld_senate", 28.0),              # 85
        _make_era_building("bld_scaffold", 20.0),            # 86
        _make_era_building("bld_wonder_pyramids", 42.0),     # 87
        _make_era_building("bld_wonder_colossus", 38.0),     # 88
        _make_era_building("bld_wonder_gardens", 40.0),      # 89
        _make_era_building("bld_wonder_taj", 44.0),          # 90
        _make_era_building("bld_wonder_eiffel", 44.0),       # 91
        _make_era_building("bld_wonder_kremlin", 42.0),      # 92
        _make_era_building("bld_wonder_space", 44.0),        # 93
    ]

    units_and_props = [
        make_humanoid(HumanoidSpec("inf_merchant", 2.0, "tool_pick", "hat_straw", "pack", "cloth_tunic", limbs_trim="leather", helmet_trim="wood_planks", weapon_trim="wood_log")),   # 94
        make_humanoid(HumanoidSpec("inf_patriot", 2.2, "sword", "hat_tricorn", "shield_kite", "cloth_tunic", limbs_trim="cloth_dark", helmet_trim="gold", weapon_trim="gold")),  # 95
        make_humanoid(HumanoidSpec("inf_general", 2.2, "sword", "helmet_crest", "shield_round", "steel_plain", limbs_trim="leather", helmet_trim="gold", weapon_trim="gold")),   # 96
        make_humanoid(HumanoidSpec("inf_pikeman", 2.8, "spear", "helmet_crest", "shield_round", "steel_worn", limbs_trim="leather", helmet_trim="steel_plain", weapon_trim="steel_plain")),  # 97
        make_mounted("cav_chariot", 3.6, kind="lance"),      # 98
        make_siege("veh_howitzer", 6.8, kind="cannon"),      # 99
        _make_extra_naval("nav_fishing", 14.0, "fishing", draft=0.8),       # 100
        _make_extra_naval("nav_transport", 36.0, "transport", draft=2.5),   # 101
        _make_prop_ruins("prop_ruins", 6.0),                 # 102
        _make_res_rare_crate("res_rare_crate", 3.5),         # 103
    ]
    return buildings + units_and_props


MODELS = build_era_wonder_models()
