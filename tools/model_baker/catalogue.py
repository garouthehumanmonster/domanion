"""catalogue.py - Master registry and ordered collection of all 3D engine models.

Auto-checks `assets/custom_glb/<model_id>.glb` (+ optional `.json` hardpoint sidecar)
and seamlessly falls back to upgraded procedural kitbash models for 100% offline builds.
"""

from model import Model


def build_catalogue(apply_glb_overrides: bool = True, custom_glb_dir: str = "assets/custom_glb") -> list[Model]:
    """Collect all registered models in the locked catalogue order:

    0..70:  infantry, vehicle, air, naval, building, prop, resource, projectile (baseline)
    71..103: era buildings, senate, scaffolding, wonders, specialists, naval craft, ruins
    """
    all_models: list[Model] = []

    # Ground: Infantry + Vehicle (0..22)
    try:
        import tables_ground
        all_models.extend(tables_ground.MODELS)
    except ImportError:
        pass

    # Air + Naval (23..35)
    try:
        import tables_air_naval
        all_models.extend(tables_air_naval.MODELS)
    except ImportError:
        pass

    # Building + Prop + Resource + Projectile (36..70)
    try:
        import tables_static
        all_models.extend(tables_static.MODELS)
    except ImportError:
        pass

    # Sprint 5: Era progression, Senate, Scaffolding, Wonders, Specialists, Transports (71..103)
    try:
        import tables_era_wonders
        all_models.extend(tables_era_wonders.MODELS)
    except ImportError:
        pass

    if apply_glb_overrides:
        try:
            import import_glb
            all_models = [import_glb.maybe_override_from_glb(m, custom_dir=custom_glb_dir) for m in all_models]
        except ImportError:
            pass

    return all_models
