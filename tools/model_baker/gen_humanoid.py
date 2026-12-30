"""gen_humanoid.py - High-readability procedural generator for RTS infantry models."""

from dataclasses import dataclass
import numpy as np

import params
from prims import box, taper_box, cylinder, sphere, wedge, Piece
from meshbuilder import Part, place
from rig import Rig
from anim import sway, bob, pulse, kick, tip, sink
from model import Model, Hardpoint, P


@dataclass
class HumanoidSpec:
    id: str
    target_dim_m: float
    weapon_kind: str
    headgear: str
    extra: str
    torso_trim: str
    limbs_trim: str = "cloth_dark"
    skin_trim: str = "skin"
    helmet_trim: str = "steel_plain"
    weapon_trim: str = "steel_plain"


def _merge(pieces: list[Piece]) -> Piece:
    all_v = [p.pos for p in pieces]
    all_n = [p.nrm for p in pieces]
    all_uv = [p.uv for p in pieces]
    all_t = []
    off = 0
    for p in pieces:
        all_t.append(p.tris + off)
        off += len(p.pos)
    return Piece(np.vstack(all_v), np.vstack(all_n), np.vstack(all_uv), np.vstack(all_t))


def make_humanoid(spec: HumanoidSpec) -> Model:
    """Build an articulated RTS humanoid character with distinct armor, headgear, and weapons."""
    s = 1.0
    rig = Rig()
    p_torso = rig.add_part("torso", (0.0, 0.86 * s, 0.0), parent=-1)
    p_leg_l = rig.add_part("leg_l", (0.0, 0.84 * s, 0.14 * s), parent=p_torso)
    p_leg_r = rig.add_part("leg_r", (0.0, 0.84 * s, -0.14 * s), parent=p_torso)
    p_arm_l = rig.add_part("arm_l", (0.0, 1.44 * s, 0.30 * s), parent=p_torso)
    p_arm_r = rig.add_part("arm_r", (0.0, 1.44 * s, -0.30 * s), parent=p_torso)
    p_weapon = rig.add_part("weapon", (0.24 * s, 1.15 * s, -0.30 * s), parent=p_arm_r)
    p_head = rig.add_part("head", (0.0, 1.54 * s, 0.0), parent=p_torso)

    has_extra = spec.extra != "none"
    p_extra = -1
    if has_extra:
        parent_extra = p_arm_l if "shield" in spec.extra else p_torso
        p_extra = rig.add_part("extra", (0.0, 1.24 * s, 0.0), parent=parent_extra)

    # Smooth RTS combat-stance animations
    rig.set_ops(p_torso, "Idle", [bob(1, 0.014 * s, 1)])
    rig.set_ops(p_arm_l, "Idle", [sway(2, 2.5, 1)])
    rig.set_ops(p_arm_r, "Idle", [sway(2, -2.5, 1)])
    rig.set_ops(p_head, "Idle", [sway(1, 4.0, 1)])

    rig.set_ops(p_leg_l, "Move", [sway(2, 36.0, 1)])
    rig.set_ops(p_leg_r, "Move", [sway(2, -36.0, 1)])
    rig.set_ops(p_arm_l, "Move", [sway(2, -26.0, 1)])
    rig.set_ops(p_arm_r, "Move", [sway(2, 26.0, 1)])
    rig.set_ops(p_torso, "Move", [bob(1, 0.045 * s, 2)])

    wk = spec.weapon_kind
    if wk == "spear":
        rig.set_ops(p_weapon, "Attack", [kick(0, 0.65 * s)])
        rig.set_ops(p_arm_r, "Attack", [pulse(2, -25.0)])
    elif wk == "sword":
        rig.set_ops(p_arm_r, "Attack", [pulse(2, -85.0)])
    elif wk in ("bow", "musket", "rifle", "rifle_short"):
        rig.set_ops(p_weapon, "Attack", [kick(0, -0.06 * s)])
        rig.set_ops(p_arm_r, "Attack", [pulse(2, 6.0)])
    elif wk == "launcher":
        rig.set_ops(p_weapon, "Attack", [kick(0, -0.12 * s)])
    elif wk == "tool_pick":
        rig.set_ops(p_arm_r, "Attack", [pulse(2, -75.0)])

    rig.set_ops(p_torso, "Die", [tip(2, 88.0), sink(1, -0.08 * s)])

    parts: list[Part] = []

    # 1. Heroic tapered chest / cuirass (team-colored core) + tunic skirt & leather belt
    parts.append(P(
        taper_box, 0.28 * s, 0.42 * s, 0.34 * s, 0.56 * s, 0.58 * s,
        part=p_torso, at=(0.0, 1.19 * s, 0.0), trim=spec.torso_trim, team=True, keep=True, name="torso"
    ))
    parts.append(P(
        taper_box, 0.32 * s, 0.48 * s, 0.28 * s, 0.42 * s, 0.22 * s,
        part=p_torso, at=(0.0, 0.80 * s, 0.0), trim=spec.torso_trim, team=True, keep=False, name="tunic_skirt"
    ))
    parts.append(P(
        box, 0.31 * s, 0.07 * s, 0.45 * s,
        part=p_torso, at=(0.0, 0.91 * s, 0.0), trim="leather", keep=False, name="belt"
    ))

    # Shoulder pauldrons (distinct silhouette at RTS zoom)
    parts.append(P(
        taper_box, 0.22 * s, 0.20 * s, 0.16 * s, 0.14 * s, 0.13 * s,
        part=p_arm_l, at=(0.0, 1.44 * s, 0.31 * s), trim=spec.helmet_trim, keep=False, name="pauldron_l"
    ))
    parts.append(P(
        taper_box, 0.22 * s, 0.20 * s, 0.16 * s, 0.14 * s, 0.13 * s,
        part=p_arm_r, at=(0.0, 1.44 * s, -0.31 * s), trim=spec.helmet_trim, keep=False, name="pauldron_r"
    ))

    # 2. Separated, naturally proportioned legs + boots (no Minecraft fused pillar)
    parts.append(P(
        taper_box, 0.15 * s, 0.15 * s, 0.18 * s, 0.18 * s, 0.62 * s,
        part=p_leg_l, at=(0.02 * s, 0.50 * s, 0.14 * s), trim=spec.limbs_trim, keep=True, name="leg_l"
    ))
    parts.append(P(
        taper_box, 0.15 * s, 0.15 * s, 0.18 * s, 0.18 * s, 0.62 * s,
        part=p_leg_r, at=(-0.02 * s, 0.50 * s, -0.14 * s), trim=spec.limbs_trim, keep=True, name="leg_r"
    ))
    parts.append(P(
        box, 0.24 * s, 0.20 * s, 0.16 * s,
        part=p_leg_l, at=(0.05 * s, 0.10 * s, 0.14 * s), trim="leather", keep=True, name="boot_l"
    ))
    parts.append(P(
        box, 0.24 * s, 0.20 * s, 0.16 * s,
        part=p_leg_r, at=(0.01 * s, 0.10 * s, -0.14 * s), trim="leather", keep=True, name="boot_r"
    ))

    # 3. Articulated arms angled forward in combat readiness
    parts.append(P(
        taper_box, 0.13 * s, 0.13 * s, 0.15 * s, 0.15 * s, 0.56 * s,
        part=p_arm_l, at=(0.08 * s, 1.16 * s, 0.31 * s), rot=(0.0, 0.0, 16.0),
        trim=spec.limbs_trim, keep=True, name="arm_l"
    ))
    parts.append(P(
        taper_box, 0.13 * s, 0.13 * s, 0.15 * s, 0.15 * s, 0.56 * s,
        part=p_arm_r, at=(0.10 * s, 1.16 * s, -0.31 * s), rot=(0.0, 0.0, 22.0),
        trim=spec.limbs_trim, keep=True, name="arm_r"
    ))

    # 4. Head (skin) + separate Headgear (metallic / cloth trim, NOT skin-colored!)
    parts.append(P(
        sphere, 0.135 * s,
        part=p_head, at=(0.02 * s, 1.63 * s, 0.0), trim=spec.skin_trim, keep=True, name="head"
    ))

    hg = spec.headgear
    if hg != "none":
        def make_headgear(lod: int) -> Piece:
            pieces = []
            if hg == "helmet_bronze":
                pieces.append(place(cylinder(0.155 * s, 0.12 * s, 0.12 * s, lod=lod), (0.0, 0.05 * s, 0.0)))
                pieces.append(place(cylinder(0.12 * s, 0.0, 0.13 * s, lod=lod), (0.0, 0.17 * s, 0.0)))
            elif hg == "hood":
                pieces.append(place(taper_box(0.28 * s, 0.28 * s, 0.18 * s, 0.22 * s, 0.26 * s), (-0.02 * s, 0.04 * s, 0.0)))
            elif hg == "helmet_crest":
                pieces.append(place(cylinder(0.155 * s, 0.13 * s, 0.14 * s, lod=lod), (0.0, 0.05 * s, 0.0)))
            elif hg == "hat_tricorn":
                pieces.append(place(cylinder(0.14 * s, 0.12 * s, 0.11 * s, lod=lod), (0.0, 0.07 * s, 0.0)))
                pieces.append(place(taper_box(0.38 * s, 0.38 * s, 0.30 * s, 0.30 * s, 0.045 * s), (0.0, 0.06 * s, 0.0)))
            elif hg in ("helmet_modern", "helmet_nvg"):
                pieces.append(place(cylinder(0.16 * s, 0.13 * s, 0.14 * s, lod=lod), (0.0, 0.05 * s, 0.0)))
                pieces.append(place(box(0.12 * s, 0.04 * s, 0.22 * s), (0.09 * s, 0.04 * s, 0.0)))
                if hg == "helmet_nvg":
                    pieces.append(place(box(0.09 * s, 0.05 * s, 0.11 * s), (0.16 * s, 0.03 * s, 0.0)))
            elif hg == "hat_straw":
                pieces.append(place(cylinder(0.30 * s, 0.06 * s, 0.12 * s, lod=lod), (0.0, 0.09 * s, 0.0)))
            else:
                pieces.append(place(cylinder(0.15 * s, 0.12 * s, 0.12 * s, lod=lod), (0.0, 0.06 * s, 0.0)))
            return _merge(pieces)

        parts.append(Part(
            part=p_head,
            make=make_headgear,
            pos=(0.02 * s, 1.63 * s, 0.0),
            trim=spec.helmet_trim,
            team=(hg == "helmet_crest"),
            keep=True,
            name="headgear"
        ))
        if hg == "helmet_crest":
            parts.append(Part(
                part=p_head,
                make=lambda lod: place(taper_box(0.34 * s, 0.055 * s, 0.26 * s, 0.035 * s, 0.16 * s), (-0.02 * s, 0.19 * s, 0.0)),
                pos=(0.02 * s, 1.63 * s, 0.0),
                trim="cloth_tunic",
                team=True,
                keep=False,
                name="helmet_plume"
            ))

    # 5. Detailed Weapon & Muzzle Hardpoint
    hardpoints: list[Hardpoint] = []
    muzzle_pos = None

    def make_weapon(lod: int) -> Piece:
        pieces = []
        if wk == "spear":
            pieces.append(place(cylinder(0.024 * s, 0.024 * s, 2.25 * s, lod=lod), (0.85 * s, 0.06 * s, 0.0), rot_deg=(0.0, 0.0, 90.0)))
            pieces.append(place(cylinder(0.062 * s, 0.0, 0.30 * s, lod=lod), (2.07 * s, 0.06 * s, 0.0), rot_deg=(0.0, 0.0, -90.0)))
        elif wk == "bow":
            pieces.append(box(0.045 * s, 0.34 * s, 0.035 * s))
            pieces.append(place(box(0.035 * s, 0.30 * s, 0.03 * s), (0.07 * s, 0.28 * s, 0.0), rot_deg=(0, 0, -24)))
            pieces.append(place(box(0.035 * s, 0.30 * s, 0.03 * s), (0.07 * s, -0.28 * s, 0.0), rot_deg=(0, 0, 24)))
        elif wk == "sword":
            pieces.append(place(taper_box(0.055 * s, 0.018 * s, 0.015 * s, 0.012 * s, 0.78 * s), (0.14 * s, 0.34 * s, 0.0), rot_deg=(0, 0, -58)))
            pieces.append(box(0.06 * s, 0.035 * s, 0.20 * s))
            pieces.append(place(cylinder(0.025 * s, 0.025 * s, 0.16 * s, lod=lod), (-0.04 * s, -0.06 * s, 0.0), rot_deg=(0, 0, -58)))
        elif wk in ("musket", "rifle", "rifle_short"):
            stock_len = 0.52 * s if wk != "rifle_short" else 0.38 * s
            barrel_len = 0.65 * s if wk == "rifle_short" else (0.92 * s if wk == "rifle" else 1.18 * s)
            pieces.append(box(stock_len, 0.09 * s, 0.05 * s))
            pieces.append(place(cylinder(0.026 * s, 0.022 * s, barrel_len, lod=lod),
                                (stock_len * 0.5 + barrel_len * 0.5, 0.035 * s, 0.0), rot_deg=(0, 0, 90)))
            if wk in ("rifle", "rifle_short"):
                pieces.append(place(box(0.05 * s, 0.14 * s, 0.035 * s), (0.18 * s, -0.09 * s, 0.0), rot_deg=(0, 0, 12)))
        elif wk == "launcher":
            pieces.append(place(cylinder(0.085 * s, 0.085 * s, 1.10 * s, lod=lod), (0.20 * s, 0.20 * s, 0.0), rot_deg=(0, 0, 90)))
            pieces.append(place(cylinder(0.11 * s, 0.09 * s, 0.16 * s, lod=lod), (-0.36 * s, 0.20 * s, 0.0), rot_deg=(0, 0, 90)))
        elif wk == "tool_pick":
            pieces.append(cylinder(0.03 * s, 0.03 * s, 0.85 * s, lod=lod))
            pieces.append(place(taper_box(0.38 * s, 0.06 * s, 0.22 * s, 0.04 * s, 0.08 * s), (0.0, 0.36 * s, 0.0)))
        elif wk == "controller":
            pieces.append(box(0.20 * s, 0.06 * s, 0.14 * s))
            pieces.append(place(cylinder(0.012 * s, 0.012 * s, 0.28 * s, lod=lod), (0.06 * s, 0.14 * s, 0.0)))
        return _merge(pieces)

    parts.append(Part(
        part=p_weapon,
        make=make_weapon,
        pos=(0.24 * s, 1.15 * s, -0.30 * s),
        trim=spec.weapon_trim,
        keep=True,
        name="weapon"
    ))

    if wk == "spear":
        muzzle_pos = (2.30 * s, 1.21 * s, -0.30 * s)
    elif wk == "bow":
        muzzle_pos = (0.40 * s, 1.15 * s, -0.30 * s)
    elif wk == "sword":
        muzzle_pos = (0.76 * s, 1.48 * s, -0.30 * s)
    elif wk in ("musket", "rifle", "rifle_short"):
        x_front = 1.38 * s if wk == "musket" else (1.16 * s if wk == "rifle" else 0.90 * s)
        muzzle_pos = (x_front, 1.18 * s, -0.30 * s)
    elif wk == "launcher":
        muzzle_pos = (0.95 * s, 1.35 * s, -0.30 * s)

    if muzzle_pos is not None:
        hardpoints.append(Hardpoint(kind=params.HP_MUZZLE, part=p_weapon, pos=muzzle_pos))

    # 6. Extra (Heroic Shield with metallic boss, Quiver, or Tactical Pack)
    if has_extra:
        def make_extra(lod: int) -> Piece:
            if spec.extra == "shield_round":
                disc = cylinder(0.28 * s, 0.28 * s, 0.045 * s, lod=lod)
                boss = place(cylinder(0.08 * s, 0.04 * s, 0.05 * s, lod=lod), (0.0, 0.04 * s, 0.0))
                return _merge([disc, boss])
            elif spec.extra == "shield_kite":
                body = taper_box(0.06 * s, 0.38 * s, 0.06 * s, 0.16 * s, 0.66 * s)
                boss = place(box(0.05 * s, 0.13 * s, 0.13 * s), (0.04 * s, 0.04 * s, 0.0))
                return _merge([body, boss])
            elif spec.extra == "pack":
                return box(0.20 * s, 0.34 * s, 0.30 * s)
            elif spec.extra == "quiver":
                return cylinder(0.07 * s, 0.06 * s, 0.48 * s, lod=lod)
            return box(0.1 * s, 0.1 * s, 0.1 * s)

        extra_pos = (0.14 * s, 1.15 * s, 0.40 * s) if "shield" in spec.extra else (-0.22 * s, 1.24 * s, 0.0)
        extra_rot = (90, 0, 0) if spec.extra == "shield_round" else (0, 0, 0)
        parts.append(Part(
            part=p_extra,
            make=make_extra,
            pos=extra_pos,
            rot_deg=extra_rot,
            trim="cloth_tunic" if "shield" in spec.extra else "leather",
            team=("shield" in spec.extra),
            keep=False,
            name="extra"
        ))

    return Model(
        id=spec.id,
        category=params.CAT_INFANTRY,
        target_dim_m=spec.target_dim_m,
        parts=parts,
        rig=rig,
        hardpoints=hardpoints,
    )
