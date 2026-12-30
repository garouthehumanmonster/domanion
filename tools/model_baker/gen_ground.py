"""gen_ground.py - Procedural generator for 14 vehicle models (mounted, siege, tracked, wheeled)."""

from dataclasses import dataclass
import math
import numpy as np

import params
from prims import box, taper_box, cylinder, sphere, wedge, Piece
from meshbuilder import Part, place
from rig import Rig
from anim import sway, bob, pulse, kick, tip, sink, spin
from model import Model, Hardpoint, P


def _merge_pieces(pieces: list[Piece]) -> Piece:
    all_v, all_n, all_uv, all_t = [], [], [], []
    off = 0
    for p in pieces:
        all_v.append(p.pos)
        all_n.append(p.nrm)
        all_uv.append(p.uv)
        all_t.append(p.tris + off)
        off += len(p.pos)
    return Piece(np.vstack(all_v), np.vstack(all_n), np.vstack(all_uv), np.vstack(all_t))


# 1. MOUNTED GENERATOR
def make_mounted(id_str: str, target_dim: float, kind: str) -> Model:
    """Sculpted mounted cavalry (cav_light, cav_heavy) with tapered anatomy, tack, and crested rider."""
    scale = target_dim / 3.2
    s = scale

    rig = Rig()
    p_body = rig.add_part("body", (0.0, 1.2 * s, 0.0), parent=-1)
    p_legs_f = rig.add_part("legs_front", (0.7 * s, 0.85 * s, 0.0), parent=p_body)
    p_legs_b = rig.add_part("legs_back", (-0.7 * s, 0.85 * s, 0.0), parent=p_body)
    p_rider = rig.add_part("rider", (0.0, 1.45 * s, 0.0), parent=p_body)
    p_weapon = rig.add_part("weapon", (0.4 * s, 1.65 * s, -0.35 * s), parent=p_rider)
    p_head = rig.add_part("head", (0.9 * s, 1.4 * s, 0.0), parent=p_body)
    p_decor = rig.add_part("decor", (0.0, 1.2 * s, 0.0), parent=p_body)
    p_rdecor = rig.add_part("rdecor", (0.0, 1.85 * s, 0.0), parent=p_rider)

    rig.set_ops(p_body, "Idle", [bob(1, 0.02 * s, 1)])
    rig.set_ops(p_head, "Idle", [sway(2, 2.0, 1)])

    rig.set_ops(p_legs_f, "Move", [sway(2, 28.0, 1)])
    rig.set_ops(p_legs_b, "Move", [sway(2, -28.0, 1)])
    rig.set_ops(p_body, "Move", [bob(1, 0.05 * s, 2)])
    rig.set_ops(p_head, "Move", [sway(2, 6.0, 2)])

    rig.set_ops(p_weapon, "Attack", [kick(0, 0.8 * s)])
    rig.set_ops(p_rider, "Attack", [pulse(2, -10.0)])

    rig.set_ops(p_body, "Die", [tip(0, 90.0), sink(1, -0.1 * s)])

    parts: list[Part] = []
    horse_trim = "leather" if kind == "lance" else "wood_log"
    is_heavy = (kind != "lance")

    # Sculpted horse barrel + chest + muscular hindquarters
    parts.append(P(
        taper_box, 1.55 * s, 0.56 * s, 1.72 * s, 0.52 * s, 0.64 * s,
        part=p_body, at=(0.0, 1.22 * s, 0.0), trim=horse_trim, keep=True, name="horse_barrel"
    ))
    parts.append(P(
        taper_box, 0.52 * s, 0.52 * s, 0.42 * s, 0.44 * s, 0.60 * s,
        part=p_body, at=(0.76 * s, 1.24 * s, 0.0), rot=(0.0, 0.0, -10.0),
        trim=horse_trim, keep=True, name="horse_chest"
    ))
    parts.append(P(
        taper_box, 0.56 * s, 0.54 * s, 0.42 * s, 0.46 * s, 0.62 * s,
        part=p_body, at=(-0.74 * s, 1.20 * s, 0.0), rot=(0.0, 0.0, 10.0),
        trim=horse_trim, keep=True, name="horse_rump"
    ))

    # Saddlecloth / armored caparison (team-colored) + leather saddle pommel/cantle (decor)
    if is_heavy:
        parts.append(P(
            taper_box, 1.38 * s, 0.64 * s, 1.26 * s, 0.60 * s, 0.68 * s,
            part=p_body, at=(0.02 * s, 1.20 * s, 0.0), trim="cloth_tunic", team=True, keep=True, name="caparison"
        ))
        parts.append(P(
            taper_box, 0.52 * s, 0.58 * s, 0.44 * s, 0.50 * s, 0.58 * s,
            part=p_decor, at=(0.82 * s, 1.22 * s, 0.0), rot=(0.0, 0.0, -12.0),
            trim="steel_worn", keep=False, name="chest_barding"
        ))
    else:
        parts.append(P(
            taper_box, 0.96 * s, 0.62 * s, 0.88 * s, 0.58 * s, 0.56 * s,
            part=p_body, at=(-0.02 * s, 1.24 * s, 0.0), trim="cloth_tunic", team=True, keep=True, name="saddlecloth"
        ))

    parts.append(P(
        box, 0.48 * s, 0.14 * s, 0.46 * s,
        part=p_decor, at=(-0.02 * s, 1.56 * s, 0.0), trim="leather", keep=False, name="saddle"
    ))
    parts.append(P(
        box, 0.10 * s, 0.18 * s, 0.42 * s,
        part=p_decor, at=(-0.26 * s, 1.66 * s, 0.0), rot=(0.0, 0.0, 14.0), trim="leather", keep=False, name="cantle"
    ))
    parts.append(P(
        taper_box, 0.20 * s, 0.14 * s, 0.10 * s, 0.08 * s, 0.72 * s,
        part=p_decor, at=(-1.12 * s, 1.02 * s, 0.0), rot=(0.0, 0.0, 32.0),
        trim="cloth_dark", keep=False, name="horse_tail"
    ))

    # Articulated 2-segment tapered legs with dark hooves in dynamic stride
    def make_legs_f(lod: int) -> Piece:
        pieces = []
        for z_sgn, pitch in ((1.0, -10.0), (-1.0, 12.0)):
            z = z_sgn * 0.21 * s
            pieces.append(place(taper_box(0.20 * s, 0.18 * s, 0.14 * s, 0.13 * s, 0.48 * s),
                                (0.72 * s, 0.68 * s, z), rot_deg=(0.0, 0.0, pitch)))
            pieces.append(place(taper_box(0.13 * s, 0.12 * s, 0.11 * s, 0.11 * s, 0.44 * s),
                                (0.74 * s - pitch * 0.005 * s, 0.28 * s, z), rot_deg=(0.0, 0.0, -pitch * 0.5)))
        return _merge_pieces(pieces)
    parts.append(Part(part=p_legs_f, make=make_legs_f, keep=True, trim=horse_trim, name="legs_f"))

    def make_hooves_f(lod: int) -> Piece:
        pieces = []
        for z_sgn, dx in ((1.0, 0.05 * s), (-1.0, -0.05 * s)):
            pieces.append(place(box(0.15 * s, 0.12 * s, 0.13 * s), (0.74 * s + dx, 0.06 * s, z_sgn * 0.21 * s)))
        return _merge_pieces(pieces)
    parts.append(Part(part=p_legs_f, make=make_hooves_f, keep=False, trim="cloth_dark", name="hooves_f"))

    def make_legs_b(lod: int) -> Piece:
        pieces = []
        for z_sgn, pitch in ((1.0, 12.0), (-1.0, -10.0)):
            z = z_sgn * 0.21 * s
            pieces.append(place(taper_box(0.22 * s, 0.19 * s, 0.14 * s, 0.13 * s, 0.48 * s),
                                (-0.70 * s, 0.68 * s, z), rot_deg=(0.0, 0.0, pitch)))
            pieces.append(place(taper_box(0.13 * s, 0.12 * s, 0.11 * s, 0.11 * s, 0.44 * s),
                                (-0.72 * s - pitch * 0.005 * s, 0.28 * s, z), rot_deg=(0.0, 0.0, -pitch * 0.5)))
        return _merge_pieces(pieces)
    parts.append(Part(part=p_legs_b, make=make_legs_b, keep=True, trim=horse_trim, name="legs_b"))

    def make_hooves_b(lod: int) -> Piece:
        pieces = []
        for z_sgn, dx in ((1.0, -0.05 * s), (-1.0, 0.05 * s)):
            pieces.append(place(box(0.15 * s, 0.12 * s, 0.13 * s), (-0.72 * s + dx, 0.06 * s, z_sgn * 0.21 * s)))
        return _merge_pieces(pieces)
    parts.append(Part(part=p_legs_b, make=make_hooves_b, keep=False, trim="cloth_dark", name="hooves_b"))

    # Arched horse neck + tapered skull/muzzle + pointed ears & mane ridge (keep=False)
    def make_hhead(lod: int) -> Piece:
        neck_lo = place(taper_box(0.38 * s, 0.30 * s, 0.28 * s, 0.24 * s, 0.48 * s), (0.04 * s, 0.14 * s, 0.0), rot_deg=(0.0, 0.0, -30.0))
        neck_hi = place(taper_box(0.28 * s, 0.24 * s, 0.22 * s, 0.19 * s, 0.36 * s), (0.20 * s, 0.44 * s, 0.0), rot_deg=(0.0, 0.0, -18.0))
        skull = place(taper_box(0.28 * s, 0.22 * s, 0.18 * s, 0.15 * s, 0.42 * s), (0.40 * s, 0.50 * s, 0.0), rot_deg=(0.0, 0.0, -72.0))
        return _merge_pieces([neck_lo, neck_hi, skull])
    parts.append(Part(part=p_head, make=make_hhead, pos=(0.88 * s, 1.40 * s, 0.0), keep=True, trim=horse_trim, name="horse_head"))

    def make_hhead_decor(lod: int) -> Piece:
        mane = place(taper_box(0.14 * s, 0.07 * s, 0.10 * s, 0.05 * s, 0.68 * s), (0.02 * s, 0.34 * s, 0.0), rot_deg=(0.0, 0.0, -24.0))
        ear_l = place(taper_box(0.06 * s, 0.05 * s, 0.02 * s, 0.02 * s, 0.15 * s), (0.28 * s, 0.68 * s, 0.09 * s))
        ear_r = place(taper_box(0.06 * s, 0.05 * s, 0.02 * s, 0.02 * s, 0.15 * s), (0.28 * s, 0.68 * s, -0.09 * s))
        return _merge_pieces([mane, ear_l, ear_r])
    parts.append(Part(part=p_head, make=make_hhead_decor, pos=(0.88 * s, 1.40 * s, 0.0), keep=False, trim="cloth_dark", name="horse_mane_ears"))

    # Heroic Rider: tapered cuirass (team-colored) + skin head + crested helmet + shield + cloak
    rider_trim = "cloth_tunic" if kind == "lance" else "steel_worn"
    parts.append(P(
        taper_box, 0.30 * s, 0.44 * s, 0.36 * s, 0.56 * s, 0.60 * s,
        part=p_rider, at=(-0.02 * s, 1.88 * s, 0.0), trim=rider_trim, team=True, keep=True, name="rider_torso"
    ))
    parts.append(P(
        sphere, 0.135 * s,
        part=p_rider, at=(0.0, 2.30 * s, 0.0), trim="skin", keep=True, name="rider_head"
    ))

    def make_rider_helm(lod: int) -> Piece:
        dome = place(cylinder(0.155 * s, 0.125 * s, 0.14 * s, lod=lod), (0.0, 2.36 * s, 0.0))
        crest = place(taper_box(0.32 * s, 0.05 * s, 0.24 * s, 0.03 * s, 0.14 * s), (-0.02 * s, 2.49 * s, 0.0))
        return _merge_pieces([dome, crest])
    parts.append(Part(part=p_rdecor, make=make_rider_helm, keep=False, trim="steel_plain", team=is_heavy, name="rider_helm"))

    parts.append(P(
        taper_box, 0.06 * s, 0.38 * s, 0.06 * s, 0.16 * s, 0.66 * s,
        part=p_rdecor, at=(0.14 * s, 1.86 * s, 0.36 * s), rot=(0.0, 12.0, 0.0),
        trim="cloth_tunic", team=True, keep=False, name="rider_shield"
    ))
    parts.append(P(
        box, 0.05 * s, 0.14 * s, 0.14 * s,
        part=p_rdecor, at=(0.18 * s, 1.90 * s, 0.37 * s), trim="gold", keep=False, name="shield_boss"
    ))
    parts.append(P(
        taper_box, 0.12 * s, 0.44 * s, 0.08 * s, 0.54 * s, 0.70 * s,
        part=p_rdecor, at=(-0.34 * s, 1.80 * s, 0.0), rot=(0.0, 0.0, 26.0),
        trim="cloth_dark", keep=False, name="rider_cloak"
    ))
    for z_sgn in (1.0, -1.0):
        parts.append(P(
            taper_box, 0.20 * s, 0.18 * s, 0.14 * s, 0.12 * s, 0.13 * s,
            part=p_rdecor, at=(-0.02 * s, 2.12 * s, z_sgn * 0.30 * s),
            trim="steel_plain", keep=False, name="pauldron"
        ))

    def make_weapon(lod: int) -> Piece:
        if kind == "lance":
            shaft = place(cylinder(0.03 * s, 0.026 * s, 2.35 * s, lod=lod), (0.65 * s, 0.0, 0.0), rot_deg=(0, 0, 90))
            tip_c = place(cylinder(0.058 * s, 0.0, 0.34 * s, lod=lod), (1.96 * s, 0.0, 0.0), rot_deg=(0, 0, -90))
            return _merge_pieces([shaft, tip_c])
        else:
            blade = place(taper_box(0.08 * s, 0.022 * s, 0.02 * s, 0.015 * s, 1.02 * s), (0.45 * s, 0.24 * s, 0.0), rot_deg=(0, 0, -68))
            guard = place(box(0.06 * s, 0.04 * s, 0.24 * s), (0.04 * s, 0.04 * s, 0.0))
            return _merge_pieces([blade, guard])
    parts.append(Part(part=p_weapon, make=make_weapon, pos=(0.4 * s, 1.65 * s, -0.35 * s), keep=True, trim="steel_plain", name="weapon"))

    if kind == "lance":
        parts.append(P(
            wedge, 0.42 * s, 0.22 * s, 0.02 * s,
            part=p_weapon, at=(1.85 * s, 1.54 * s, -0.35 * s), rot=(0.0, 180.0, 0.0),
            trim="cloth_tunic", team=True, keep=False, name="lance_pennant"
        ))

    muzzle_x = 2.4 * s if kind == "lance" else 1.35 * s
    hardpoints = [Hardpoint(kind=params.HP_MUZZLE, part=p_weapon, pos=(muzzle_x, 1.65 * s, -0.35 * s))]

    return Model(id=id_str, category=params.CAT_VEHICLE, target_dim_m=target_dim, parts=parts, rig=rig, hardpoints=hardpoints)


# 2. SIEGE GENERATOR
def make_siege(id_str: str, target_dim: float, kind: str) -> Model:
    """Sculpted Roman onager catapult (A-frame, torsion coil, boulder, spoked wheels) and field cannon."""
    scale = target_dim / (7.0 if kind == "catapult" else 4.5)
    s = scale
    rig = Rig()

    if kind == "catapult":
        p_base = rig.add_part("base", (0.0, 0.5 * s, 0.0), parent=-1)
        p_wheels = rig.add_part("wheels", (0.0, 0.5 * s, 0.0), parent=p_base)
        p_arm = rig.add_part("arm", (-1.2 * s, 2.0 * s, 0.0), parent=p_base)
        p_bucket = rig.add_part("bucket", (2.8 * s, 2.0 * s, 0.0), parent=p_arm)
        p_decor = rig.add_part("decor", (0.0, 0.5 * s, 0.0), parent=p_base)

        rig.set_ops(p_wheels, "Move", [spin(2, 1)])
        rig.set_ops(p_arm, "Attack", [pulse(2, -85.0, peak=0.3)])
        rig.set_ops(p_base, "Die", [tip(2, 8.0), sink(1, -0.2 * s)])

        parts: list[Part] = []
        # Heavy twin longitudinal timber chassis rails + 3 crossbeams
        for z_sgn in (1.0, -1.0):
            parts.append(P(
                box, 5.8 * s, 0.56 * s, 0.44 * s,
                part=p_base, at=(0.0, 0.88 * s, z_sgn * 0.98 * s), trim="wood_log", keep=True, name="rail"
            ))
        for cx in (-2.4 * s, 0.0, 2.4 * s):
            parts.append(P(
                box, 0.46 * s, 0.44 * s, 2.36 * s,
                part=p_base, at=(cx, 0.86 * s, 0.0), trim="wood_planks", keep=True, name="crossbeam"
            ))

        # Tall Roman Onager A-frame uprights + padded top crossbar
        for z_sgn in (1.0, -1.0):
            parts.append(P(
                taper_box, 0.40 * s, 0.36 * s, 0.30 * s, 0.30 * s, 2.65 * s,
                part=p_base, at=(0.65 * s, 2.30 * s, z_sgn * 0.96 * s), rot=(0.0, 0.0, -14.0),
                trim="wood_log", keep=True, name="aframe_front"
            ))
            parts.append(P(
                taper_box, 0.34 * s, 0.32 * s, 0.26 * s, 0.26 * s, 2.65 * s,
                part=p_decor, at=(1.65 * s, 2.26 * s, z_sgn * 0.96 * s), rot=(0.0, 0.0, 18.0),
                trim="wood_log", keep=False, name="aframe_brace"
            ))
        parts.append(P(
            box, 0.44 * s, 0.40 * s, 2.52 * s,
            part=p_base, at=(1.10 * s, 3.45 * s, 0.0), trim="leather", keep=True, name="crossbar_pad"
        ))

        # Torsion rope coil drum at throwing-arm pivot + rear winch roller
        parts.append(P(
            cylinder, 0.38 * s, 0.38 * s, 2.20 * s,
            part=p_decor, at=(-1.15 * s, 1.35 * s, 0.0), rot=(90.0, 0.0, 0.0),
            trim="cloth_dark", keep=False, name="torsion_coil"
        ))
        parts.append(P(
            cylinder, 0.22 * s, 0.22 * s, 2.35 * s,
            part=p_decor, at=(-2.55 * s, 1.15 * s, 0.0), rot=(90.0, 0.0, 0.0),
            trim="steel_worn", keep=False, name="winch_drum"
        ))

        # Heraldic team-colored side panels + iron front brackets
        for z_sgn in (1.0, -1.0):
            parts.append(P(
                box, 2.6 * s, 0.62 * s, 0.14 * s,
                part=p_base, at=(0.0, 0.95 * s, z_sgn * 1.24 * s), trim="cloth_tunic", team=True, keep=True, name="team_shield"
            ))
            parts.append(P(
                box, 0.24 * s, 0.66 * s, 0.50 * s,
                part=p_decor, at=(2.65 * s, 0.90 * s, z_sgn * 0.98 * s), trim="steel_worn", keep=False, name="bracket_f"
            ))

        # 4 rimmed timber wheels + per-wheel spoke/hub clusters (individual Parts so LOD2 drops cleanly!)
        def make_wheels(lod: int) -> Piece:
            w = cylinder(0.62 * s, 0.62 * s, 0.34 * s, lod=lod)
            all_p = [
                place(w, (2.15 * s, 0.62 * s,  1.42 * s), rot_deg=(90, 0, 0)),
                place(w, (2.15 * s, 0.62 * s, -1.42 * s), rot_deg=(90, 0, 0)),
                place(w, (-2.15 * s, 0.62 * s,  1.42 * s), rot_deg=(90, 0, 0)),
                place(w, (-2.15 * s, 0.62 * s, -1.42 * s), rot_deg=(90, 0, 0)),
            ]
            return _merge_pieces(all_p)
        parts.append(Part(part=p_wheels, make=make_wheels, keep=True, trim="wood_planks", name="wheels"))

        for wi, (wx, wz) in enumerate(((2.15 * s, 1.42 * s), (2.15 * s, -1.42 * s), (-2.15 * s, 1.42 * s), (-2.15 * s, -1.42 * s))):
            z_off = 1.60 * s if wz > 0 else -1.60 * s
            def _make_one_spoke(lod: int, _wx=wx, _z=z_off) -> Piece:
                return _merge_pieces([
                    place(cylinder(0.20 * s, 0.20 * s, 0.14 * s, lod=lod), (_wx, 0.62 * s, _z), rot_deg=(90, 0, 0)),
                    place(box(1.02 * s, 0.12 * s, 0.08 * s), (_wx, 0.62 * s, _z)),
                    place(box(0.12 * s, 1.02 * s, 0.08 * s), (_wx, 0.62 * s, _z)),
                ])
            parts.append(Part(part=p_wheels, make=_make_one_spoke, keep=False, trim="steel_worn", name=f"wheel_spoke_{wi}"))

        # Angled throwing arm + cupped iron-bound sling bucket + visible stone boulder
        parts.append(P(
            taper_box, 0.34 * s, 0.34 * s, 0.22 * s, 0.22 * s, 4.9 * s,
            part=p_arm, at=(0.85 * s, 2.35 * s, 0.0), rot=(0.0, 0.0, -72.0),
            trim="wood_log", keep=True, name="arm"
        ))
        parts.append(P(
            taper_box, 0.92 * s, 0.92 * s, 0.68 * s, 0.68 * s, 0.56 * s,
            part=p_bucket, at=(3.20 * s, 2.95 * s, 0.0), trim="steel_worn", keep=True, name="bucket"
        ))
        def make_boulder(lod: int) -> Piece:
            sub_lod = min(lod + 1, len(params.SPHERE_SEGS) - 1)
            return sphere(0.46 * s, lod=sub_lod, flat=True, jitter=(0.12, 77))
        parts.append(Part(part=p_bucket, make=make_boulder, pos=(3.20 * s, 3.35 * s, 0.0), trim="stone_block", keep=False, name="boulder"))

        hardpoints = [Hardpoint(kind=params.HP_MUZZLE, part=p_bucket, pos=(3.8 * s, 3.35 * s, 0.0))]
    else:
        # Sculpted field cannon with twin-trail carriage, spoked wheels, banded barrel & cascabel
        p_base = rig.add_part("carriage", (0.0, 0.5 * s, 0.0), parent=-1)
        p_wheels = rig.add_part("wheels", (0.0, 0.5 * s, 0.0), parent=p_base)
        p_barrel = rig.add_part("barrel", (0.0, 0.9 * s, 0.0), parent=p_base)
        p_decor = rig.add_part("decor", (0.0, 0.5 * s, 0.0), parent=p_base)

        rig.set_ops(p_wheels, "Move", [spin(2, 1)])
        rig.set_ops(p_barrel, "Attack", [kick(0, -0.7 * s)])
        rig.set_ops(p_base, "Die", [tip(2, 8.0), sink(1, -0.2 * s)])

        parts = []
        for z_sgn in (1.0, -1.0):
            parts.append(P(
                taper_box, 3.0 * s, 0.24 * s, 2.7 * s, 0.18 * s, 0.44 * s,
                part=p_base, at=(-0.45 * s, 0.62 * s, z_sgn * 0.46 * s), rot=(0.0, z_sgn * -6.0, 8.0),
                trim="wood_log", keep=True, name="trail"
            ))
        parts.append(P(
            box, 0.62 * s, 0.40 * s, 1.50 * s,
            part=p_base, at=(0.15 * s, 0.62 * s, 0.0), trim="wood_planks", keep=True, name="axle_beam"
        ))
        parts.append(P(
            box, 1.30 * s, 0.46 * s, 0.88 * s,
            part=p_base, at=(-0.45 * s, 0.64 * s, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_panel"
        ))

        def make_wheels(lod: int) -> Piece:
            w = cylinder(0.60 * s, 0.60 * s, 0.24 * s, lod=lod)
            return _merge_pieces([
                place(w, (0.15 * s, 0.60 * s,  0.88 * s), rot_deg=(90, 0, 0)),
                place(w, (0.15 * s, 0.60 * s, -0.88 * s), rot_deg=(90, 0, 0)),
            ])
        parts.append(Part(part=p_wheels, make=make_wheels, keep=True, trim="wood_planks", name="wheels"))

        def make_cannon_spokes(lod: int) -> Piece:
            pieces = []
            for z_sgn in (1.0, -1.0):
                z_off = z_sgn * 1.02 * s
                pieces.append(place(cylinder(0.18 * s, 0.18 * s, 0.12 * s, lod=lod), (0.15 * s, 0.60 * s, z_off), rot_deg=(90, 0, 0)))
                pieces.append(place(box(1.06 * s, 0.10 * s, 0.06 * s), (0.15 * s, 0.60 * s, z_off)))
                pieces.append(place(box(0.10 * s, 1.06 * s, 0.06 * s), (0.15 * s, 0.60 * s, z_off)))
            return _merge_pieces(pieces)
        parts.append(Part(part=p_wheels, make=make_cannon_spokes, keep=False, trim="steel_worn", name="wheel_spokes"))

        def make_barrel(lod: int) -> Piece:
            tube = place(cylinder(0.26 * s, 0.16 * s, 2.85 * s, lod=lod), (0.65 * s, 0.98 * s, 0.0), rot_deg=(0, 0, -90))
            muzzle = place(cylinder(0.20 * s, 0.20 * s, 0.18 * s, lod=lod), (2.02 * s, 0.98 * s, 0.0), rot_deg=(0, 0, -90))
            breech = place(sphere(0.16 * s, lod=min(lod + 1, len(params.SPHERE_SEGS) - 1)), (-0.84 * s, 0.98 * s, 0.0))
            return _merge_pieces([tube, muzzle, breech])
        parts.append(Part(part=p_barrel, make=make_barrel, keep=True, trim="steel_worn", name="barrel"))

        parts.append(P(
            cylinder, 0.27 * s, 0.27 * s, 0.16 * s,
            part=p_decor, at=(0.20 * s, 0.98 * s, 0.0), rot=(0.0, 0.0, -90.0),
            trim="gold", keep=False, name="barrel_band"
        ))

        hardpoints = [Hardpoint(kind=params.HP_MUZZLE, part=p_barrel, pos=(2.1 * s, 0.98 * s, 0.0))]

    return Model(id=id_str, category=params.CAT_VEHICLE, target_dim_m=target_dim, parts=parts, rig=rig, hardpoints=hardpoints)

# 3. TRACKED GENERATOR
@dataclass
class TrackedSpec:
    id: str
    target_dim: float
    hull_dim: tuple[float, float, float]
    turret_dim: tuple[float, float, float]
    barrel_len: float
    barrel_r: float
    trim_hull: str
    has_extras: bool = False


def make_tracked(spec: TrackedSpec) -> Model:
    """Tracked vehicle (tanks, IFV, SP artillery)."""
    s = spec.target_dim / (spec.hull_dim[0] + spec.barrel_len * 0.6)
    hx, hz, hy = spec.hull_dim[0] * s, spec.hull_dim[1] * s, spec.hull_dim[2] * s
    tx, tz, ty = spec.turret_dim[0] * s, spec.turret_dim[1] * s, spec.turret_dim[2] * s

    rig = Rig()
    p_hull = rig.add_part("hull", (0.0, 0.0, 0.0), parent=-1)
    p_turret = rig.add_part("turret", (0.0, hy + 0.3 * s, 0.0), parent=p_hull)
    p_barrel = rig.add_part("barrel", (tx * 0.3, hy + 0.3 * s + ty * 0.5, 0.0), parent=p_turret)
    p_extras = rig.add_part("extras", (0.0, hy + 0.3 * s + ty * 0.5, 0.0), parent=p_turret)

    rig.set_ops(p_hull, "Idle", [bob(1, 0.01 * s, 1)])
    rig.set_ops(p_turret, "Idle", [sway(1, 4.0, 1)])

    rig.set_ops(p_hull, "Move", [bob(1, 0.03 * s, 2), sway(2, 0.6, 2)])
    rig.set_ops(p_barrel, "Attack", [kick(0, -0.5 * s)])
    rig.set_ops(p_hull, "Die", [tip(2, 6.0), sink(1, -0.25 * s)])
    rig.set_ops(p_turret, "Die", [tip(2, 18.0)])

    parts = []
    track_w = 0.55 * s

    # Main sloped armored hull + front glacis wedge + armored side skirts
    parts.append(P(
        taper_box, hx, hz - 1.6 * track_w, hx * 0.90, hz - 2.0 * track_w, hy,
        part=p_hull, at=(0.0, 0.3 * s + hy / 2.0, 0.0), trim=spec.trim_hull, keep=True, name="hull"
    ))
    parts.append(P(
        wedge, hx * 0.24, hy * 0.72, hz - 1.8 * track_w,
        part=p_hull, at=(hx * 0.56, 0.3 * s + hy * 0.36, 0.0), rot=(0.0, 180.0, 0.0),
        trim=spec.trim_hull, keep=False, name="glacis"
    ))
    parts.append(P(
        box, hx * 1.02, hy * 0.38, 0.08 * s,
        part=p_hull, at=(0.0, 0.48 * s, hz * 0.50), trim=spec.trim_hull, keep=False, name="skirt_l"
    ))
    parts.append(P(
        box, hx * 1.02, hy * 0.38, 0.08 * s,
        part=p_hull, at=(0.0, 0.48 * s, -hz * 0.50), trim=spec.trim_hull, keep=False, name="skirt_r"
    ))
    # Team stripes on flanks
    parts.append(P(
        box, hx * 0.7, hy * 0.25, hz * 0.95,
        part=p_hull, at=(0.0, 0.3 * s + hy * 0.7, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_stripe"
    ))

    # Tracks with LOD-aware road wheels
    def make_tracks(lod: int) -> Piece:
        t_box = box(hx * 1.05, 0.6 * s, track_w)
        t_l = place(t_box, (0.0, 0.3 * s, (hz - track_w) / 2.0))
        t_r = place(t_box, (0.0, 0.3 * s, -(hz - track_w) / 2.0))

        wheels = []
        for i in range(4):
            wx = -hx * 0.38 + i * (hx * 0.76 / 3.0)
            w = cylinder(0.28 * s, 0.28 * s, 0.15 * s, lod=lod)
            w_l = place(w, (wx, 0.3 * s, (hz - track_w) / 2.0 + 0.15 * s), rot_deg=(90, 0, 0))
            w_r = place(w, (wx, 0.3 * s, -(hz - track_w) / 2.0 - 0.15 * s), rot_deg=(90, 0, 0))
            wheels.extend([w_l, w_r])

        all_p = [t_l, t_r] + wheels
        pos = np.vstack([p.pos for p in all_p])
        nrm = np.vstack([p.nrm for p in all_p])
        uv = np.vstack([p.uv for p in all_p])
        all_t = []
        off = 0
        for p in all_p:
            all_t.append(p.tris + off)
            off += len(p.pos)
        return Piece(pos, nrm, uv, np.vstack(all_t))

    parts.append(Part(part=p_hull, make=make_tracks, keep=True, trim="rubber_tread", scroll=True, name="tracks"))

    # Angled composite turret + commander cupola + gun mantlet
    parts.append(P(
        taper_box, tx, tz, tx * 0.78, tz * 0.78, ty,
        part=p_turret, at=(0.0, 0.3 * s + hy + ty / 2.0, 0.0), trim=spec.trim_hull, keep=True, name="turret"
    ))
    parts.append(P(
        cylinder, tz * 0.16, tz * 0.15, ty * 0.32,
        part=p_turret, at=(-tx * 0.16, 0.3 * s + hy + ty + ty * 0.14, tz * 0.18),
        trim="steel_worn", keep=False, name="cupola"
    ))
    parts.append(P(
        box, tx * 0.18, ty * 0.46, tz * 0.44,
        part=p_turret, at=(tx * 0.46, 0.3 * s + hy + ty * 0.50, 0.0),
        trim="steel_worn", keep=False, name="mantlet"
    ))

    # Barrel
    blen = spec.barrel_len * s
    br = spec.barrel_r * s
    def make_barrel(lod: int) -> Piece:
        cyl = cylinder(br, br * 0.9, blen, lod=lod)
        return place(cyl, (tx * 0.3 + blen / 2.0, 0.3 * s + hy + ty * 0.5, 0.0), rot_deg=(0, 0, 90))
    parts.append(Part(part=p_barrel, make=make_barrel, keep=True, trim="steel_worn", name="barrel"))

    # Extras
    def make_extras(lod: int) -> Piece:
        if spec.has_extras:
            pod_l = box(0.6 * s, 0.35 * s, 0.35 * s)
            p1 = place(pod_l, (-0.2 * s, 0.3 * s + hy + ty * 0.6, tz * 0.45))
            p2 = place(pod_l, (-0.2 * s, 0.3 * s + hy + ty * 0.6, -tz * 0.45))
            return Piece(
                np.vstack([p1.pos, p2.pos]), np.vstack([p1.nrm, p2.nrm]),
                np.vstack([p1.uv, p2.uv]), np.vstack([p1.tris, p2.tris + len(p1.pos)])
            )
        else:
            hatch = cylinder(0.25 * s, 0.25 * s, 0.08 * s, lod=lod)
            return place(hatch, (0.0, 0.3 * s + hy + ty + 0.04 * s, 0.0))
    parts.append(Part(part=p_extras, make=make_extras, keep=False, trim="steel_plain", name="extras"))

    muzzle_x = tx * 0.3 + blen
    hardpoints = [
        Hardpoint(kind=params.HP_MUZZLE, part=p_barrel, pos=(muzzle_x, 0.3 * s + hy + ty * 0.5, 0.0)),
        Hardpoint(kind=params.HP_TURRET_PIVOT, part=p_turret, pos=(0.0, 0.3 * s + hy, 0.0)),
    ]

    return Model(id=spec.id, category=params.CAT_VEHICLE, target_dim_m=spec.target_dim, parts=parts, rig=rig, hardpoints=hardpoints)


# 4. WHEELED GENERATOR
@dataclass
class WheeledSpec:
    id: str
    target_dim: float
    n_axles: int
    payload_kind: str
    trim_chassis: str


def make_wheeled(spec: WheeledSpec) -> Model:
    """Wheeled military vehicle (APC, HIMARS, SAM, EW, Truck, UGV)."""
    scale = spec.target_dim / 8.0
    s = scale
    length = 6.8 * s
    width = 2.4 * s
    height = 1.3 * s

    rig = Rig()
    p_chassis = rig.add_part("chassis", (0.0, 0.0, 0.0), parent=-1)
    p_payload = rig.add_part("payload", (0.0, height + 0.4 * s, 0.0), parent=p_chassis)
    p_payload2 = rig.add_part("payload2", (0.5 * s, height + 0.8 * s, 0.0), parent=p_payload)

    axle_indices = []
    for a in range(spec.n_axles):
        idx = rig.add_part(f"axle_{a}", (0.0, 0.45 * s, 0.0), parent=p_chassis)
        axle_indices.append(idx)
        rig.set_ops(idx, "Move", [spin(2, 1)])

    pk = spec.payload_kind
    if pk == "pods":
        rig.set_ops(p_payload, "Attack", [pulse(2, 55.0)])
    elif pk == "laser_cram":
        rig.set_ops(p_payload2, "Attack", [spin(0, 6)])
    elif pk == "mast":
        rig.set_ops(p_payload, "Idle", [spin(1, 1)])

    rig.set_ops(p_chassis, "Die", [tip(2, 5.0), sink(1, -0.2 * s)])

    parts = []
    parts.append(P(
        box, length, height, width,
        part=p_chassis, at=(0.0, 0.45 * s + height / 2.0, 0.0), trim=spec.trim_chassis, keep=True, name="body"
    ))
    parts.append(P(
        box, length * 0.7, height * 0.3, width * 1.02,
        part=p_chassis, at=(0.0, 0.45 * s + height * 0.6, 0.0), trim="cloth_tunic", team=True, keep=True, name="team_stripe"
    ))

    axle_spacing = (length * 0.75) / max(1, spec.n_axles - 1)
    start_x = (length * 0.75) / 2.0

    for a, ax_part in enumerate(axle_indices):
        ax_x = start_x - a * axle_spacing
        def make_axle_wheels(lod: int, cur_x=ax_x) -> Piece:
            w = cylinder(0.45 * s, 0.45 * s, 0.32 * s, lod=lod)
            w_l = place(w, (cur_x, 0.45 * s, width / 2.0 + 0.16 * s), rot_deg=(90, 0, 0))
            w_r = place(w, (cur_x, 0.45 * s, -(width / 2.0 + 0.16 * s)), rot_deg=(90, 0, 0))
            return Piece(
                np.vstack([w_l.pos, w_r.pos]), np.vstack([w_l.nrm, w_r.nrm]),
                np.vstack([w_l.uv, w_r.uv]), np.vstack([w_l.tris, w_r.tris + len(w_l.pos)])
            )
        parts.append(Part(part=ax_part, make=make_axle_wheels, keep=True, trim="rubber_tread", name=f"wheel_{a}"))

    hardpoints = []

    if pk == "troop":
        parts.append(P(
            cylinder, 0.7 * s, 0.6 * s, 0.5 * s,
            part=p_payload, at=(0.5 * s, 0.45 * s + height + 0.25 * s, 0.0), trim=spec.trim_chassis, keep=True, name="turret"
        ))
        def make_mg(lod: int) -> Piece:
            mg = cylinder(0.04 * s, 0.04 * s, 1.2 * s, lod=lod)
            return place(mg, (1.2 * s, 0.45 * s + height + 0.35 * s, 0.0), rot_deg=(0, 0, 90))
        parts.append(Part(part=p_payload2, make=make_mg, keep=True, trim="steel_plain", name="mg"))
        hardpoints.append(Hardpoint(kind=params.HP_MUZZLE, part=p_payload2, pos=(1.8 * s, 0.45 * s + height + 0.35 * s, 0.0)))

    elif pk == "pods":
        parts.append(P(
            box, 3.2 * s, 1.1 * s, 1.6 * s,
            part=p_payload, at=(-0.5 * s, 0.45 * s + height + 0.65 * s, 0.0), trim="armor_olive", keep=True, name="pod"
        ))
        parts.append(P(
            box, 0.2 * s, 0.2 * s, 0.2 * s,
            part=p_payload2, at=(-0.5 * s, 0.45 * s + height + 1.25 * s, 0.0), trim="steel_plain", keep=False, name="pod_hinge"
        ))
        hardpoints.append(Hardpoint(kind=params.HP_MUZZLE, part=p_payload, pos=(1.2 * s, 0.45 * s + height + 0.65 * s, 0.0)))

    elif pk == "laser_cram":
        parts.append(P(
            sphere, 0.9 * s,
            part=p_payload, at=(-0.2 * s, 0.45 * s + height + 0.7 * s, 0.0), trim="armor_grey", keep=True, name="dome"
        ))
        def make_cram_barrels(lod: int) -> Piece:
            c1 = cylinder(0.04 * s, 0.04 * s, 1.4 * s, lod=lod)
            return place(c1, (0.8 * s, 0.45 * s + height + 0.7 * s, 0.0), rot_deg=(0, 0, 90))
        parts.append(Part(part=p_payload2, make=make_cram_barrels, keep=True, trim="steel_worn", name="gatling"))
        hardpoints.append(Hardpoint(kind=params.HP_MUZZLE, part=p_payload2, pos=(1.5 * s, 0.45 * s + height + 0.7 * s, 0.0)))
        hardpoints.append(Hardpoint(kind=params.HP_LASER, part=p_payload, pos=(0.7 * s, 0.45 * s + height + 0.7 * s, 0.0)))

    elif pk == "mast":
        def make_ew_mast(lod: int) -> Piece:
            mast = cylinder(0.12 * s, 0.08 * s, 2.5 * s, lod=lod)
            p1 = box(0.8 * s, 0.8 * s, 0.05 * s)
            placed_p = place(p1, (0.0, 1.8 * s, 0.0))
            return Piece(
                np.vstack([mast.pos, placed_p.pos]), np.vstack([mast.nrm, placed_p.nrm]),
                np.vstack([mast.uv, placed_p.uv]), np.vstack([mast.tris, placed_p.tris + len(mast.pos)])
            )
        parts.append(Part(part=p_payload, make=make_ew_mast, pos=(0.0, 0.45 * s + height, 0.0), keep=True, trim="steel_plain", name="mast"))
        parts.append(P(box, 0.1 * s, 0.1 * s, 0.1 * s, part=p_payload2, at=(0.0, 0.45 * s + height, 0.0), trim="steel_plain", keep=False, name="mast_base"))

    elif pk == "cargo":
        parts.append(P(
            box, 3.8 * s, 1.6 * s, width * 0.95,
            part=p_payload, at=(-1.0 * s, 0.45 * s + height + 0.85 * s, 0.0), trim="wood_planks", keep=True, name="cargo_bed"
        ))
        parts.append(P(box, 0.1 * s, 0.1 * s, 0.1 * s, part=p_payload2, at=(0.0, 0.45 * s + height, 0.0), trim="steel_plain", keep=False, name="cargo_gate"))

    elif pk == "ugv":
        parts.append(P(
            box, 1.2 * s, 0.3 * s, 0.8 * s,
            part=p_payload, at=(0.0, 0.45 * s + height + 0.15 * s, 0.0), trim="armor_desert", keep=True, name="sensor_pod"
        ))
        parts.append(P(
            cylinder, 0.02 * s, 0.02 * s, 0.6 * s,
            part=p_payload2, at=(0.4 * s, 0.45 * s + height + 0.6 * s, 0.0), trim="steel_plain", keep=False, name="antenna"
        ))

    return Model(id=spec.id, category=params.CAT_VEHICLE, target_dim_m=spec.target_dim, parts=parts, rig=rig, hardpoints=hardpoints)
