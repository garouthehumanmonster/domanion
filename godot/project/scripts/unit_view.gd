class_name UnitView
extends RefCounted

const TEAM_COLORS := [
	Color(0.74, 0.24, 0.20), # P0 Muted Imperial Crimson
	Color(0.22, 0.42, 0.76), # P1 Muted Cobalt Blue
	Color(0.24, 0.56, 0.32), # P2 Muted Forest Green
	Color(0.80, 0.62, 0.22), # P3 Muted Ochre Gold
]
const TEAM_DIRS := ["red", "blue", "green", "yellow"]

const REAL_KNIGHT_PATH := "res://assets/real_models/knight.glb"
const REAL_HORSE_PATH  := "res://assets/real_models/horse.glb"

var _scenes: Dictionary = {}
var _team_mats: Array[StandardMaterial3D] = []
var _ring_mats: Array[ShaderMaterial] = []
var _sel_ring_mat: ShaderMaterial
var _ring_mesh: PlaneMesh
var _sel_ring_mesh: PlaneMesh
var _steel_mat: StandardMaterial3D
var _ao_mat: ShaderMaterial
var _ao_mesh: PlaneMesh
var _hp_shader: Shader
var _hp_quad: QuadMesh
var _wheel_mesh: CylinderMesh
var _wood_mat: StandardMaterial3D
var _iron_mat: StandardMaterial3D
var _horse_coat_mat: StandardMaterial3D
var _horse_mane_mat: StandardMaterial3D
var _arrow_mesh: CylinderMesh
var _arrow_mat: StandardMaterial3D
var _arrow_trail_mesh: CylinderMesh
var _arrow_trail_mat: StandardMaterial3D
var _boulder_scene: PackedScene
# Cached shared primitive meshes (zero per-unit RID churn -> faster Forward+ batching!)
var _helm_dome_mesh: SphereMesh
var _helm_hood_mesh: SphereMesh
var _helm_brim_mesh: CylinderMesh
var _plume_mesh: BoxMesh
var _plume_tall_mesh: BoxMesh
var _cloak_mesh: BoxMesh
var _shield_mesh: BoxMesh
var _sword_mesh: BoxMesh
var _bow_mesh: CylinderMesh
var _saddle_mesh: BoxMesh
var _lance_mesh: CylinderMesh
var _pennant_mesh: BoxMesh

var _units: Dictionary = {} # handle -> Dict
var _dying: Array[Dictionary] = []
var _proj_arrows: Array[MeshInstance3D] = []
var _proj_boulders: Array[Node3D] = []
var _prev_boulder_pos: Array[Vector3] = []

var _flash_mat: StandardMaterial3D
var _skin_mat: StandardMaterial3D
var _boots_mat: StandardMaterial3D
var _archer_team_mats: Array[StandardMaterial3D] = []
var _worker_tunic_mat: StandardMaterial3D
var _gold_trim_mat: StandardMaterial3D
var _anim_frame_idx: int = 0
var _iso_mode: bool = true
var _iso_unit_tex: Dictionary = {}
var _visual_age: int = 0

func _init() -> void:
	_iso_mode = not OS.get_cmdline_user_args().has("--legacy-3d")
	_scenes["knight"] = load(REAL_KNIGHT_PATH) as PackedScene
	_scenes["horse"] = load(REAL_HORSE_PATH) as PackedScene
	_boulder_scene = load("res://assets/kaykit/buildings/projectile_catapult.gltf") as PackedScene
	if _iso_mode:
		for nm in ["unit_legionary", "unit_archer", "unit_cavalry", "unit_citizen", "unit_catapult", "unit_musketeer", "unit_cannon",
			"unit_legionary_blue", "unit_archer_blue", "unit_cavalry_blue", "unit_citizen_blue", "unit_catapult_blue", "unit_musketeer_blue", "unit_cannon_blue",
			"unit_legionary_atk", "unit_legionary_walk", "unit_archer_atk", "unit_cavalry_atk", "unit_cavalry_gallop", "unit_catapult_fire", "unit_musketeer_atk",
			"unit_legionary_atk_blue", "unit_legionary_walk_blue", "unit_archer_atk_blue", "unit_cavalry_atk_blue", "unit_cavalry_gallop_blue", "unit_catapult_fire_blue", "unit_musketeer_atk_blue"]:
			var p := "res://assets/iso_sprites/%s.png" % nm
			if ResourceLoader.exists(p):
				_iso_unit_tex[nm] = load(p)

	_skin_mat = StandardMaterial3D.new()
	_skin_mat.albedo_color = Color(0.80, 0.64, 0.50); _skin_mat.roughness = 0.78
	_boots_mat = StandardMaterial3D.new()
	_boots_mat.albedo_color = Color(0.24, 0.18, 0.13); _boots_mat.roughness = 0.88
	for c in TEAM_COLORS:
		var am := StandardMaterial3D.new()
		am.albedo_color = Color(0.24, 0.19, 0.16).lerp(c, 0.62)
		am.roughness = 0.86
		_archer_team_mats.append(am)
	_worker_tunic_mat = StandardMaterial3D.new()
	_worker_tunic_mat.albedo_color = Color(0.62, 0.54, 0.42); _worker_tunic_mat.roughness = 0.92
	_gold_trim_mat = StandardMaterial3D.new()
	_gold_trim_mat.albedo_color = Color(0.82, 0.64, 0.26); _gold_trim_mat.metallic = 0.78; _gold_trim_mat.roughness = 0.32

	_helm_dome_mesh = SphereMesh.new(); _helm_dome_mesh.radius = 0.84; _helm_dome_mesh.height = 1.24; _helm_dome_mesh.radial_segments = 10; _helm_dome_mesh.rings = 5
	_helm_hood_mesh = SphereMesh.new(); _helm_hood_mesh.radius = 0.86; _helm_hood_mesh.height = 1.28; _helm_hood_mesh.radial_segments = 10; _helm_hood_mesh.rings = 5
	_helm_brim_mesh = CylinderMesh.new(); _helm_brim_mesh.top_radius = 0.84; _helm_brim_mesh.bottom_radius = 0.98; _helm_brim_mesh.height = 0.15; _helm_brim_mesh.radial_segments = 10
	_plume_mesh = BoxMesh.new(); _plume_mesh.size = Vector3(0.18, 0.28, 1.08)
	_plume_tall_mesh = BoxMesh.new(); _plume_tall_mesh.size = Vector3(0.20, 0.42, 1.20)
	_cloak_mesh = BoxMesh.new(); _cloak_mesh.size = Vector3(1.22, 2.25, 0.14)
	_shield_mesh = BoxMesh.new(); _shield_mesh.size = Vector3(0.18, 1.88, 1.08)
	_sword_mesh = BoxMesh.new(); _sword_mesh.size = Vector3(0.10, 2.40, 0.20)
	_bow_mesh = CylinderMesh.new(); _bow_mesh.top_radius = 0.04; _bow_mesh.bottom_radius = 0.04; _bow_mesh.height = 2.6; _bow_mesh.radial_segments = 6
	_saddle_mesh = BoxMesh.new(); _saddle_mesh.size = Vector3(1.18, 0.72, 1.85)
	_lance_mesh = CylinderMesh.new(); _lance_mesh.top_radius = 0.03; _lance_mesh.bottom_radius = 0.07; _lance_mesh.height = 4.8; _lance_mesh.radial_segments = 8
	_pennant_mesh = BoxMesh.new(); _pennant_mesh.size = Vector3(0.04, 0.48, 1.15)

	_flash_mat = StandardMaterial3D.new()
	_flash_mat.albedo_color = Color(1.0, 0.90, 0.65, 0.52)
	_flash_mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	_flash_mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED

	var ring_shader := load("res://shaders/unit_ring.gdshader") as Shader
	for c in TEAM_COLORS:
		var tm := StandardMaterial3D.new()
		tm.albedo_color = c
		tm.roughness = 0.86
		tm.metallic = 0.04
		_team_mats.append(tm)

		var rm := ShaderMaterial.new()
		rm.shader = ring_shader
		rm.set_shader_parameter("u_color", Color(c.r * 0.92, c.g * 0.92, c.b * 0.92, 0.68))
		rm.set_shader_parameter("u_inner", 0.72)
		rm.set_shader_parameter("u_outer", 0.88)
		_ring_mats.append(rm)

	_steel_mat = StandardMaterial3D.new()
	_steel_mat.albedo_color = Color(0.76, 0.78, 0.82)
	_steel_mat.metallic = 0.65
	_steel_mat.roughness = 0.30

	_hp_shader = load("res://shaders/hp_bar.gdshader") as Shader
	_wheel_mesh = CylinderMesh.new()
	_wheel_mesh.top_radius = 0.62
	_wheel_mesh.bottom_radius = 0.62
	_wheel_mesh.height = 0.24
	_wheel_mesh.radial_segments = 14
	_wood_mat = StandardMaterial3D.new()
	_wood_mat.albedo_texture = load("res://assets/pbr/bark_albedo.jpg")
	_wood_mat.albedo_color = Color(0.76, 0.56, 0.38)
	_wood_mat.normal_enabled = true
	_wood_mat.normal_texture = load("res://assets/pbr/bark_normal.jpg")
	_wood_mat.roughness = 0.90
	_wood_mat.uv1_triplanar = true
	_wood_mat.uv1_world_triplanar = true
	_wood_mat.uv1_scale = Vector3(0.45, 0.45, 0.45)
	_iron_mat = StandardMaterial3D.new()
	_iron_mat.albedo_color = Color(0.26, 0.27, 0.30)
	_iron_mat.roughness = 0.44
	_iron_mat.metallic = 0.76
	_horse_coat_mat = StandardMaterial3D.new()
	_horse_coat_mat.albedo_color = Color(0.38, 0.22, 0.13)
	_horse_coat_mat.roughness = 0.80
	_horse_mane_mat = StandardMaterial3D.new()
	_horse_mane_mat.albedo_color = Color(0.14, 0.10, 0.08)
	_horse_mane_mat.roughness = 0.90

	_sel_ring_mat = ShaderMaterial.new()
	_sel_ring_mat.shader = ring_shader
	_sel_ring_mat.set_shader_parameter("u_color", Color(0.98, 0.84, 0.36, 0.88))
	_sel_ring_mat.set_shader_parameter("u_inner", 0.74)
	_sel_ring_mat.set_shader_parameter("u_outer", 0.90)

	_ring_mesh = PlaneMesh.new()
	_ring_mesh.size = Vector2(2.35, 2.35)

	_sel_ring_mesh = PlaneMesh.new()
	_sel_ring_mesh.size = Vector2(2.95, 2.95)

	_ao_mat = ShaderMaterial.new()
	_ao_mat.shader = load("res://shaders/contact_ao.gdshader")
	_ao_mat.set_shader_parameter("u_color", Color(0.04, 0.06, 0.02, 0.54))
	_ao_mat.set_shader_parameter("u_softness", 2.0)
	_ao_mesh = PlaneMesh.new()
	_ao_mesh.size = Vector2(2.7, 2.7)

	_hp_quad = QuadMesh.new()
	_hp_quad.size = Vector2(2.15, 0.28)

	# Sleek tapered dark-wood arrow + subtle alpha-faded air streak (no neon laser plank!)
	_arrow_mesh = CylinderMesh.new()
	_arrow_mesh.top_radius = 0.015
	_arrow_mesh.bottom_radius = 0.055
	_arrow_mesh.height = 1.65
	_arrow_mesh.radial_segments = 6
	_arrow_mat = StandardMaterial3D.new()
	_arrow_mat.albedo_color = Color(0.28, 0.19, 0.11)
	_arrow_mat.roughness = 0.72
	_arrow_mat.metallic = 0.25

	_arrow_trail_mesh = CylinderMesh.new()
	_arrow_trail_mesh.top_radius = 0.032
	_arrow_trail_mesh.bottom_radius = 0.008
	_arrow_trail_mesh.height = 2.4
	_arrow_trail_mesh.radial_segments = 5
	_arrow_trail_mat = StandardMaterial3D.new()
	_arrow_trail_mat.albedo_color = Color(1.0, 0.96, 0.86, 0.44)
	_arrow_trail_mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	_arrow_trail_mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED

func _find_anim_player(n: Node) -> AnimationPlayer:
	var found := n.find_children("*", "AnimationPlayer", true, false)
	if not found.is_empty():
		return found[0] as AnimationPlayer
	return null

func _apply_real_knight_mats(root: Node, armor_mat: Material, _team_mat: Material) -> Array[MeshInstance3D]:
	var body_meshes: Array[MeshInstance3D] = []
	for ch in root.find_children("*", "MeshInstance3D", true, false):
		var mi := ch as MeshInstance3D
		if mi.mesh == null:
			continue
		for si in range(mi.mesh.get_surface_count()):
			var src := mi.mesh.surface_get_material(si)
			var nm := src.resource_name if src != null else ""
			if nm == "Armor":
				mi.set_surface_override_material(si, armor_mat)
			elif nm == "Boots":
				mi.set_surface_override_material(si, _boots_mat)
			elif nm == "Skin":
				mi.set_surface_override_material(si, _skin_mat)
		body_meshes.append(mi)
	return body_meshes

func _apply_real_horse_mats(root: Node) -> Array[MeshInstance3D]:
	var out: Array[MeshInstance3D] = []
	for ch in root.find_children("*", "MeshInstance3D", true, false):
		var mi := ch as MeshInstance3D
		if mi.mesh == null:
			continue
		for si in range(mi.mesh.get_surface_count()):
			var src := mi.mesh.surface_get_material(si)
			var nm := src.resource_name if src != null else ""
			if nm == "Hair" or nm == "Main_Dark":
				mi.set_surface_override_material(si, _horse_mane_mat)
			elif nm == "Hooves":
				mi.set_surface_override_material(si, _iron_mat)
			elif nm == "Muzzle" or nm == "Main_Light":
				mi.set_surface_override_material(si, _boots_mat)
			elif nm == "Main":
				mi.set_surface_override_material(si, _horse_coat_mat)
		out.append(mi)
	return out

func _attach_bone_prop(skel: Skeleton3D, bone_name: String, prop: Node3D) -> void:
	if skel == null or skel.find_bone(bone_name) < 0:
		return
	var ba := BoneAttachment3D.new()
	ba.bone_name = bone_name
	# Quaternius knight.glb HumanArmature has pscale=100 -> wrap prop at 0.01!
	var inv := Node3D.new()
	inv.scale = Vector3.ONE * 0.01
	inv.add_child(prop)
	ba.add_child(inv)
	skel.add_child(ba)

func _build_helmet_group(arch: int, team_mat: Material) -> Node3D:
	var g := Node3D.new()
	var dome := MeshInstance3D.new()
	dome.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	if arch == 3 or arch == 13:
		# Full faction-colored archer hood cleanly covering skull (Head bone Y=4.11, top=5.60)
		dome.mesh = _helm_hood_mesh
		dome.material_override = team_mat
		dome.position = Vector3(0.0, 0.96, 0.0)
		g.add_child(dome)
	elif arch == 8:
		# Homespun linen worker cap covering crown cleanly
		dome.mesh = _helm_dome_mesh
		dome.material_override = _worker_tunic_mat
		dome.position = Vector3(0.0, 1.02, 0.0)
		g.add_child(dome)
	else:
		# Steel kettle/spangenhelm cleanly enveloping the 1.49m head + crest plume!
		var hm: Material = _gold_trim_mat if arch == 10 else _steel_mat
		dome.mesh = _helm_dome_mesh
		dome.material_override = hm
		dome.position = Vector3(0.0, 0.96, 0.0)
		g.add_child(dome)
		var brim := MeshInstance3D.new()
		brim.mesh = _helm_brim_mesh; brim.material_override = hm
		brim.position = Vector3(0.0, 0.62, 0.0)
		brim.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		g.add_child(brim)
		var plume := MeshInstance3D.new()
		plume.mesh = _plume_tall_mesh if (arch == 1 or arch == 10) else _plume_mesh
		plume.material_override = team_mat
		plume.position = Vector3(0.0, 1.56, -0.06)
		plume.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		g.add_child(plume)
	return g

func _build_real_horse(team_mat: Material) -> Dictionary:
	var hs := (_scenes["horse"] as PackedScene).instantiate() as Node3D
	hs.scale = Vector3.ONE * 0.82
	var hmeshes := _apply_real_horse_mats(hs)
	var ap := _find_anim_player(hs)
	if ap != null:
		for ln in ["AnimalArmature|Idle", "AnimalArmature|Walk", "AnimalArmature|Gallop", "AnimalArmature|Attack_Headbutt"]:
			if ap.has_animation(ln):
				ap.get_animation(ln).loop_mode = Animation.LOOP_LINEAR
		if ap.has_animation("AnimalArmature|Idle"):
			ap.play("AnimalArmature|Idle")
	# Draped faction saddlecloth & cavalry lance with fluttering pennant (cached meshes!)
	var cloth := MeshInstance3D.new()
	cloth.mesh = _saddle_mesh; cloth.material_override = team_mat
	cloth.position = Vector3(0.0, 2.55, 0.1)
	cloth.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	var lance := MeshInstance3D.new()
	lance.mesh = _lance_mesh; lance.material_override = _wood_mat
	lance.position = Vector3(0.76, 3.85, 0.92); lance.rotation.x = 0.42
	lance.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	var pen := MeshInstance3D.new()
	pen.mesh = _pennant_mesh; pen.material_override = team_mat
	pen.position = Vector3(0.76, 5.45, 1.32); pen.rotation.x = -0.18
	pen.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	var wrap := Node3D.new()
	wrap.add_child(hs)
	wrap.add_child(cloth)
	wrap.add_child(lance)
	wrap.add_child(pen)
	return {"node": wrap, "ap": ap, "meshes": hmeshes}

func _create_unit(parent: Node3D, handle: int, arch: int, owner_id: int) -> Dictionary:
	var o := clampi(owner_id, 0, 3)
	var team_mat := _team_mats[o]
	var tdir: String = TEAM_DIRS[o]

	var root := Node3D.new()
	parent.add_child(root)

	var ao := MeshInstance3D.new()
	ao.mesh = _ao_mesh
	ao.material_override = _ao_mat
	ao.position.y = 0.05
	ao.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	ao.visible = not _iso_mode
	root.add_child(ao)

	var ring := MeshInstance3D.new()
	ring.mesh = _ring_mesh
	ring.material_override = _ring_mats[o]
	ring.position.y = 0.07
	ring.scale = Vector3(1.0, 0.35, 1.0)
	ring.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	root.add_child(ring)

	var sel_ring := MeshInstance3D.new()
	sel_ring.mesh = _sel_ring_mesh
	sel_ring.material_override = _sel_ring_mat
	sel_ring.position.y = 0.09
	sel_ring.scale = Vector3(1.0, 0.35, 1.0)
	sel_ring.visible = false
	sel_ring.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	root.add_child(sel_ring)

	var model: Node3D
	var horse_node: Node3D = null
	var horse_ap: AnimationPlayer = null
	var ap: AnimationPlayer = null
	var cat_arm: Node3D = null
	var iso_sp: Sprite3D = null
	var iso_atk_sp: Sprite3D = null
	var iso_walk_sp: Sprite3D = null
	var body_meshes: Array[MeshInstance3D] = []
	var sc := 0.72

	var base_tint := Color.WHITE
	if _iso_mode and (arch != 2 or _iso_unit_tex.has("unit_catapult")):
		var base_n := "unit_legionary"
		var uh := 4.4
		if arch == 2:
			base_n = "unit_cannon" if (_visual_age >= 2 and _iso_unit_tex.has("unit_cannon")) else "unit_catapult"
			uh = 5.6
			ring.scale = Vector3(1.95, 0.35, 1.95); ao.scale = Vector3(2.15, 1.0, 2.15)
		elif arch == 1:
			base_n = "unit_cavalry"; uh = 5.9
			ring.scale = Vector3(1.55, 0.35, 1.55); ao.scale = Vector3(1.75, 1.0, 1.75)
		elif arch == 3 or arch == 13:
			base_n = "unit_musketeer" if (_visual_age >= 2 and _iso_unit_tex.has("unit_musketeer")) else "unit_archer"
			uh = 4.4 if base_n == "unit_musketeer" else 4.2
		elif arch == 8:
			base_n = "unit_citizen"; uh = 4.1
		elif arch == 10:
			base_n = "unit_legionary"; uh = 5.2
			ring.scale = Vector3(1.30, 0.35, 1.30)
		elif _visual_age >= 2 and arch == 0 and _iso_unit_tex.has("unit_musketeer"):
			base_n = "unit_musketeer"; uh = 4.5
		var key := base_n + ("_blue" if o == 1 else "")
		var tex: Texture2D = _iso_unit_tex.get(key, _iso_unit_tex.get(base_n, null))
		var atk_base := "unit_musketeer_atk" if base_n == "unit_musketeer" else ("unit_catapult_fire" if (arch == 2 and base_n != "unit_cannon") else ("unit_cavalry_atk" if arch == 1 else ("unit_archer_atk" if (arch == 3 or arch == 13) else ("unit_legionary_atk" if (arch == 0 or arch == 10 or arch == 11) else ""))))
		var atk_key := (atk_base + ("_blue" if o == 1 else "")) if not atk_base.is_empty() else ""
		var atk_tex: Texture2D = _iso_unit_tex.get(atk_key, _iso_unit_tex.get(atk_base, null)) if not atk_base.is_empty() else null
		var walk_base := "unit_cavalry_gallop" if arch == 1 else ("unit_legionary_walk" if (arch == 0 or arch == 10 or arch == 11) and base_n != "unit_musketeer" else "")
		var walk_key := (walk_base + ("_blue" if o == 1 else "")) if not walk_base.is_empty() else ""
		var walk_tex: Texture2D = _iso_unit_tex.get(walk_key, _iso_unit_tex.get(walk_base, null)) if not walk_base.is_empty() else null
		if o == 1:
			# Ground electric cobalt P1 into painterly steel-navy matching crimson ochre
			base_tint = Color(0.84, 0.87, 0.92)
		elif o == 2:
			base_tint = Color(0.84, 1.0, 0.84)
		elif o == 3:
			base_tint = Color(1.0, 0.95, 0.74)
		var iso_holder := Node3D.new()
		root.add_child(iso_holder)
		iso_sp = _make_iso_pose_sprite(tex, uh, base_tint, true)
		iso_holder.add_child(iso_sp)
		if atk_tex != null:
			iso_atk_sp = _make_iso_pose_sprite(atk_tex, uh, base_tint, false)
			iso_holder.add_child(iso_atk_sp)
		if walk_tex != null:
			iso_walk_sp = _make_iso_pose_sprite(walk_tex, uh, base_tint, false)
			iso_holder.add_child(iso_walk_sp)
		model = iso_holder
	elif arch == 2:
		var cat_ps := load("res://assets/kaykit/buildings/%s/building_tower_catapult_%s.gltf" % [tdir, tdir]) as PackedScene
		model = cat_ps.instantiate() as Node3D
		sc = 4.6
		for child in model.find_children("*", "MeshInstance3D", true, false):
			var mi := child as MeshInstance3D
			if mi.name.begins_with("building_tower_catapult"):
				mi.mesh = null
			elif mi.name.begins_with("catapult_turret"):
				mi.position = Vector3(0.0, 0.19, 0.0)
				mi.material_override = _wood_mat
				body_meshes.append(mi)
			elif mi.name.begins_with("catapult_arm"):
				cat_arm = mi
				mi.material_override = _iron_mat
				body_meshes.append(mi)
		ring.scale = Vector3(1.95, 0.35, 1.95)
		ao.scale = Vector3(2.1, 1.0, 2.1)
		model.position.y = 0.0
		model.scale = Vector3.ONE * sc
		root.add_child(model)
		var chassis := MeshInstance3D.new()
		var cbox := BoxMesh.new()
		cbox.size = Vector3(2.5, 0.42, 3.2)
		chassis.mesh = cbox
		chassis.material_override = _wood_mat
		chassis.position = Vector3(0.0, 0.72, 0.0)
		root.add_child(chassis)
		for wx in [-1.32, 1.32]:
			for wz in [-1.08, 1.08]:
				var wh := MeshInstance3D.new()
				wh.mesh = _wheel_mesh
				wh.material_override = _iron_mat
				wh.position = Vector3(wx, 0.62, wz)
				wh.rotation.z = PI * 0.5
				root.add_child(wh)
	else:
		model = (_scenes["knight"] as PackedScene).instantiate() as Node3D
		var armor_m: Material = _steel_mat
		if arch == 3 or arch == 13:
			sc = 0.66
			armor_m = _archer_team_mats[o]
		elif arch == 8:
			sc = 0.60
			armor_m = _worker_tunic_mat
		elif arch == 10:
			sc = 0.86
			armor_m = _gold_trim_mat
		elif arch == 1:
			sc = 0.60
			armor_m = _steel_mat
		elif arch == 11 or arch == 17:
			sc = 0.78
			armor_m = _steel_mat
		else:
			sc = 0.72
			armor_m = _steel_mat

		body_meshes = _apply_real_knight_mats(model, armor_m, team_mat)
		var skels := model.find_children("*", "Skeleton3D", true, false)
		var skel: Skeleton3D = skels[0] as Skeleton3D if not skels.is_empty() else null

		# Steel kettle/spangenhelm + faction plume locked to Head bone (kills bald heads!)
		var helm := _build_helmet_group(arch, team_mat)
		if skel != null:
			_attach_bone_prop(skel, "Head", helm)
		else:
			helm.position = Vector3(0.0, 4.35, 0.0)
			model.add_child(helm)

		# Crisp faction heraldic cloak locked to Torso (cached mesh)
		var cloak := MeshInstance3D.new()
		cloak.mesh = _cloak_mesh; cloak.material_override = team_mat
		cloak.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		if skel != null:
			cloak.position = Vector3(0.0, -0.35, -0.58)
			cloak.rotation.x = 0.14
			_attach_bone_prop(skel, "Torso", cloak)
		else:
			cloak.position = Vector3(0.0, 2.45, -0.58)
			cloak.rotation.x = 0.14
			model.add_child(cloak)
		body_meshes.append(cloak)

		if arch == 1:
			var hdata := _build_real_horse(team_mat)
			horse_node = hdata["node"]
			horse_ap = hdata["ap"]
			root.add_child(horse_node)
			body_meshes.append_array(hdata["meshes"])
			model.position = Vector3(0.0, 1.95, 0.05)
			ring.scale = Vector3(1.62, 0.35, 1.62)
			ao.scale = Vector3(1.80, 1.0, 1.80)
		elif arch == 10:
			var flag_ps := load("res://assets/kaykit/props/flag_%s.gltf" % tdir) as PackedScene
			if flag_ps != null:
				var fl := flag_ps.instantiate() as Node3D
				fl.position = Vector3(0.55, 0.0, -0.55)
				fl.scale = Vector3.ONE * 8.2
				root.add_child(fl)
			ring.scale = Vector3(1.30, 0.35, 1.30)
		elif arch == 3 or arch == 13:
			var bow := MeshInstance3D.new()
			bow.mesh = _bow_mesh; bow.material_override = _wood_mat
			bow.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
			if skel != null:
				bow.rotation.x = PI * 0.5
				_attach_bone_prop(skel, "Palm.L", bow)
			else:
				bow.position = Vector3(-0.72, 2.55, 0.65); bow.rotation.z = 0.18
				model.add_child(bow)
		elif arch != 8:
			# Heraldic kite shield + steel sword swinging with hands (cached meshes!)
			var shield := MeshInstance3D.new()
			shield.mesh = _shield_mesh; shield.material_override = team_mat
			shield.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
			if skel != null:
				shield.position = Vector3(-0.18, 0.0, 0.22); shield.rotation.y = 0.45
				_attach_bone_prop(skel, "Palm.L", shield)
			else:
				shield.position = Vector3(-1.05, 2.40, 0.35); shield.rotation.y = 0.55
				model.add_child(shield)
			body_meshes.append(shield)
			var sword := MeshInstance3D.new()
			sword.mesh = _sword_mesh; sword.material_override = _steel_mat
			sword.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
			if skel != null:
				sword.position = Vector3(0.0, 1.05, 0.10)
				_attach_bone_prop(skel, "Palm.R", sword)
			else:
				sword.position = Vector3(1.05, 2.55, 0.62); sword.rotation.x = 0.45
				model.add_child(sword)

		model.scale = Vector3.ONE * sc
		root.add_child(model)
		ap = _find_anim_player(model)
		if ap != null:
			for lname in ["HumanArmature|Idle", "HumanArmature|Idle_swordRight", "HumanArmature|Run", "HumanArmature|Walking", "HumanArmature|Run_swordAttack"]:
				if ap.has_animation(lname):
					ap.get_animation(lname).loop_mode = Animation.LOOP_LINEAR
			if ap.has_animation("HumanArmature|Death"):
				ap.get_animation("HumanArmature|Death").loop_mode = Animation.LOOP_NONE
			var phase := fmod(absf(float(handle) * 0.371), 1.0)
			var idle_n := "HumanArmature|Idle_swordRight" if ap.has_animation("HumanArmature|Idle_swordRight") else "HumanArmature|Idle"
			if ap.has_animation(idle_n):
				ap.play(idle_n)
				ap.seek(phase * ap.get_animation(idle_n).length, true)

	var hp_mat := ShaderMaterial.new()
	hp_mat.shader = _hp_shader
	hp_mat.set_shader_parameter("u_hp", 1.0)
	hp_mat.set_shader_parameter("u_fill_color", TEAM_COLORS[o].lightened(0.22))
	var hp_bar := MeshInstance3D.new()
	hp_bar.mesh = _hp_quad
	hp_bar.material_override = hp_mat
	var bar_y := 4.3 if arch == 2 else ((6.3 if arch == 1 else 4.9) if _iso_mode else (5.6 if arch == 1 else (sc * 5.8 + 0.55)))
	hp_bar.position = Vector3(0.0, bar_y, 0.0)
	hp_bar.visible = false
	hp_bar.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	root.add_child(hp_bar)

	return {
		"root": root,
		"model": model,
		"iso_sp": iso_sp,
		"iso_atk_sp": iso_atk_sp,
		"iso_walk_sp": iso_walk_sp,
		"iso_pose": 0,
		"base_tint": base_tint,
		"was_lunge": false,
		"last_hp_bar": 1.0,
		"ap": ap,
		"cur_anim": "HumanArmature|Idle_swordRight",
		"hp_bar": hp_bar,
		"hp_mat": hp_mat,
		"ring": ring,
		"sel_ring": sel_ring,
		"ao": ao,
		"arch": arch,
		"owner": o,
		"cat_arm": cat_arm,
		"horse": horse_node,
		"horse_ap": horse_ap,
		"horse_anim": "AnimalArmature|Idle",
		"body_meshes": body_meshes,
		"prev_hp": 1.0,
		"flash_t": 0.0,
		"last_pos": Vector3.ZERO,
	}

func _make_iso_pose_sprite(tex: Texture2D, uh: float, tint: Color, vis: bool) -> Sprite3D:
	var sp := Sprite3D.new()
	sp.texture = tex
	if tex != null:
		sp.pixel_size = uh / maxf(float(tex.get_height()), 1.0)
		sp.offset = Vector2(0.0, float(tex.get_height()) * 0.44)
	sp.billboard = BaseMaterial3D.BILLBOARD_FIXED_Y
	sp.shaded = false
	sp.alpha_cut = SpriteBase3D.ALPHA_CUT_DISCARD
	sp.alpha_scissor_threshold = 0.42
	sp.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	sp.modulate = tint
	sp.visible = vis
	return sp

func set_visual_age(age: int) -> void:
	_visual_age = age
	if not _iso_mode or age < 2:
		return
	for h in _units:
		var entry: Dictionary = _units[h]
		var arch := int(entry.get("arch", -1))
		var sp: Sprite3D = entry.get("iso_sp", null)
		if sp == null:
			continue
		var o := int(entry.get("owner", 0))
		if arch == 2 and _iso_unit_tex.has("unit_cannon"):
			var ck := "unit_cannon_blue" if o == 1 else "unit_cannon"
			var ctex: Texture2D = _iso_unit_tex.get(ck, _iso_unit_tex.get("unit_cannon", null))
			if ctex != null:
				sp.texture = ctex
				sp.pixel_size = 5.6 / maxf(float(ctex.get_height()), 1.0)
				sp.offset = Vector2(0.0, float(ctex.get_height()) * 0.44)
				sp.visible = true
				var casp: Sprite3D = entry.get("iso_atk_sp", null)
				if casp != null: casp.visible = false
				entry["iso_atk_sp"] = null
				entry["iso_pose"] = 0
			continue
		if (arch != 0 and arch != 3 and arch != 13) or not _iso_unit_tex.has("unit_musketeer"):
			continue
		var mk := "unit_musketeer_blue" if o == 1 else "unit_musketeer"
		var mtex: Texture2D = _iso_unit_tex.get(mk, _iso_unit_tex.get("unit_musketeer", null))
		if mtex == null:
			continue
		sp.texture = mtex
		sp.pixel_size = 4.5 / maxf(float(mtex.get_height()), 1.0)
		sp.offset = Vector2(0.0, float(mtex.get_height()) * 0.44)
		sp.visible = true
		var mak := "unit_musketeer_atk_blue" if o == 1 else "unit_musketeer_atk"
		var matex: Texture2D = _iso_unit_tex.get(mak, _iso_unit_tex.get("unit_musketeer_atk", null))
		var asp: Sprite3D = entry.get("iso_atk_sp", null)
		if matex != null and asp != null:
			asp.texture = matex
			asp.pixel_size = 4.5 / maxf(float(matex.get_height()), 1.0)
			asp.offset = Vector2(0.0, float(matex.get_height()) * 0.44)
			asp.visible = false
		elif asp != null:
			asp.visible = false
			entry["iso_atk_sp"] = null
		var wsp: Sprite3D = entry.get("iso_walk_sp", null)
		if wsp != null:
			wsp.visible = false
			entry["iso_walk_sp"] = null
		entry["iso_pose"] = 0

func _pick_anim(arch: int, clip: int) -> String:
	match clip:
		1:
			return "HumanArmature|Walking" if arch == 8 else "HumanArmature|Run"
		2:
			return "HumanArmature|Run_swordAttack"
		3:
			return "HumanArmature|Death"
		_:
			return "HumanArmature|Idle_swordRight"

func sync_units(parent: Node3D, sim: DominionSimBridge, selected: Dictionary, vfx: VfxPool, delta: float, sfx: SfxManager = null, fow_bytes: PackedByteArray = PackedByteArray(), fow_dim: int = 0) -> int:
	var packed := sim.get_entities_packed()
	var handles := sim.get_entity_handles()
	var count := handles.size()
	var seen := {}
	var hidden_enemies := 0
	_anim_frame_idx = (_anim_frame_idx + 1) & 1
	for i in range(count):
		var h := handles[i]
		seen[h] = true
		var off := i * 10
		var pos := Vector3(packed[off], packed[off + 1], packed[off + 2])
		var yaw := packed[off + 3]
		var hp := clampf(packed[off + 4], 0.0, 1.0)
		var arch := int(packed[off + 5])
		var owner_id := int(packed[off + 6])
		var clip := int(packed[off + 7])

		var entry: Dictionary
		if _units.has(h):
			entry = _units[h]
		else:
			entry = _create_unit(parent, h, arch, owner_id)
			entry["prev_hp"] = hp
			_units[h] = entry

		var root: Node3D = entry["root"]
		root.position = pos
		root.rotation.y = yaw
		entry["last_pos"] = pos

		# Fog of War culling for enemy units (only visible when fow_val == 2)
		var visible_in_fow := true
		if owner_id != 0 and fow_dim > 0 and fow_bytes.size() == fow_dim * fow_dim:
			var fx := clampi(int(pos.x * float(fow_dim) / 4096.0), 0, fow_dim - 1)
			var fz := clampi(int(pos.z * float(fow_dim) / 4096.0), 0, fow_dim - 1)
			if fow_bytes[fz * fow_dim + fx] != 2:
				visible_in_fow = false
				hidden_enemies += 1
		root.visible = visible_in_fow
		if not visible_in_fow:
			entry["prev_hp"] = hp
			continue

		# Hit-flash & clash spark trigger
		var prev_hp: float = float(entry["prev_hp"])
		if hp < prev_hp - 0.004:
			entry["flash_t"] = 0.14
			if vfx != null:
				vfx.emit_sparks(pos + Vector3(0.0, 1.6, 0.0), 4 if _iso_mode else 8)
			if sfx != null:
				sfx.play_world("clang", pos, 110)
		entry["prev_hp"] = hp

		var flash_t: float = float(entry["flash_t"])
		var iso_sp: Sprite3D = entry.get("iso_sp", null)
		var iso_atk_sp: Sprite3D = entry.get("iso_atk_sp", null)
		var iso_walk_sp: Sprite3D = entry.get("iso_walk_sp", null)
		if flash_t > 0.0:
			flash_t = maxf(0.0, flash_t - delta)
			entry["flash_t"] = flash_t
			if iso_sp != null:
				var bt: Color = entry.get("base_tint", Color.WHITE)
				var mc := Color(2.0, 1.85, 1.45) if flash_t > 0.0 else bt
				iso_sp.modulate = mc
				if iso_atk_sp != null: iso_atk_sp.modulate = mc
				if iso_walk_sp != null: iso_walk_sp.modulate = mc
			else:
				var overlay: Material = _flash_mat if flash_t > 0.0 else null
				for mi in entry["body_meshes"]:
					(mi as MeshInstance3D).material_overlay = overlay
		if iso_sp != null:
			var holder: Node3D = entry["model"]
			var flip := (sin(yaw - 0.28) < 0.0)
			var tm := Time.get_ticks_msec() * 0.011 + float(h)
			var want_pose := 0
			if clip == 1:
				if iso_walk_sp != null and sin(tm) > 0.0:
					want_pose = 1
				holder.position.y = absf(sin(tm)) * 0.26
				holder.rotation.z = sin(tm) * 0.045
			elif clip == 2:
				var lunge_v := sin(tm * 1.75)
				var is_lunge := lunge_v > 0.12
				if iso_atk_sp != null and is_lunge:
					want_pose = 2
				if is_lunge and not bool(entry.get("was_lunge", false)):
					if vfx != null:
						if _visual_age >= 2 and (arch == 0 or arch == 2 or arch == 3 or arch == 13) and randf() < 0.35:
							vfx.emit_dust(pos + Vector3(0.0, 2.1, 0.0), 1, 0.42)
						elif (arch == 0 or arch == 1 or arch == 10 or arch == 11) and randf() < 0.28:
							vfx.emit_slash(pos, flip)
				entry["was_lunge"] = is_lunge
				if arch == 2:
					holder.position.y = 0.16 if is_lunge else 0.0
					holder.rotation.z = (0.09 if not flip else -0.09) if is_lunge else 0.0
				else:
					holder.position.y = absf(lunge_v) * 0.14
					holder.rotation.z = (-0.14 if not flip else 0.14) * maxf(0.0, lunge_v)
			else:
				entry["was_lunge"] = false
				holder.position.y = 0.0
				holder.rotation.z = 0.0
			if int(entry["iso_pose"]) != want_pose:
				entry["iso_pose"] = want_pose
				iso_sp.visible = (want_pose == 0)
				if iso_walk_sp != null: iso_walk_sp.visible = (want_pose == 1)
				if iso_atk_sp != null: iso_atk_sp.visible = (want_pose == 2)
			var active_sp: Sprite3D = iso_walk_sp if want_pose == 1 else (iso_atk_sp if want_pose == 2 else iso_sp)
			if active_sp.flip_h != flip:
				active_sp.flip_h = flip

		var sel_ring: MeshInstance3D = entry["sel_ring"]
		sel_ring.visible = selected.has(h)

		var hp_bar: MeshInstance3D = entry["hp_bar"]
		if hp < 0.985 and hp > 0.001:
			hp_bar.visible = true
			if absf(hp - float(entry["last_hp_bar"])) > 0.004:
				entry["last_hp_bar"] = hp
				(entry["hp_mat"] as ShaderMaterial).set_shader_parameter("u_hp", hp)
		else:
			hp_bar.visible = false

		var cat_arm = entry["cat_arm"]
		if cat_arm != null:
			var arm_n: Node3D = cat_arm
			arm_n.rotation.x = sin(Time.get_ticks_msec() * 0.008 + float(h)) * 0.55 if clip == 2 else -0.22

		var stagger_on := ((i & 1) == _anim_frame_idx)
		var horse = entry["horse"]
		if horse != null:
			var hap: AnimationPlayer = entry["horse_ap"]
			var hwant := "AnimalArmature|Gallop" if clip == 1 else ("AnimalArmature|Attack_Headbutt" if clip == 2 else "AnimalArmature|Idle")
			if hap != null:
				if entry["horse_anim"] != hwant and hap.has_animation(hwant):
					entry["horse_anim"] = hwant
					hap.play(hwant, 0.14)
				hap.active = stagger_on

		var ap: AnimationPlayer = entry["ap"]
		if ap != null:
			var want := _pick_anim(arch, clip)
			if not ap.has_animation(want):
				want = "HumanArmature|Idle"
			if entry["cur_anim"] != want:
				entry["cur_anim"] = want
				ap.play(want, 0.14)
			# Stagger ALL skeleton updates at 30 Hz during clash (reclaims 45+ FPS!)
			ap.active = stagger_on

	# Move dead units into death-linger pool (re-enable active=true so ZERO corpses freeze upright!)
	for h in _units.keys():
		if not seen.has(h):
			var e: Dictionary = _units[h]
			_units.erase(h)
			(e["hp_bar"] as MeshInstance3D).visible = false
			(e["ring"] as MeshInstance3D).visible = false
			(e["sel_ring"] as MeshInstance3D).visible = false
			var ap: AnimationPlayer = e["ap"]
			if ap != null and ap.has_animation("HumanArmature|Death"):
				ap.active = true
				ap.play("HumanArmature|Death", 0.08)
			var hap: AnimationPlayer = e.get("horse_ap", null)
			if hap != null and hap.has_animation("AnimalArmature|Death"):
				hap.active = true
				hap.play("AnimalArmature|Death", 0.08)
			if vfx != null:
				vfx.emit_dust(e["last_pos"], 4, 0.85)
			var die_sp: Sprite3D = e.get("iso_sp", null)
			var fall_dir := -1.0 if (die_sp != null and die_sp.flip_h) else 1.0
			if die_sp != null:
				die_sp.visible = true
				var dasp: Sprite3D = e.get("iso_atk_sp", null)
				if dasp != null: dasp.visible = false
				var dwsp: Sprite3D = e.get("iso_walk_sp", null)
				if dwsp != null: dwsp.visible = false
				die_sp.alpha_cut = SpriteBase3D.ALPHA_CUT_DISABLED
			_dying.append({"root": e["root"], "iso_sp": die_sp, "base_tint": e.get("base_tint", Color.WHITE), "fall_dir": fall_dir, "timer": 0.0, "base_y": (e["root"] as Node3D).position.y})

	var di := _dying.size() - 1
	while di >= 0:
		var d: Dictionary = _dying[di]
		var t: float = float(d["timer"]) + delta
		d["timer"] = t
		var r: Node3D = d["root"]
		var dsp: Sprite3D = d.get("iso_sp", null)
		if dsp != null:
			var fall_p := clampf(t / 0.30, 0.0, 1.0)
			dsp.rotation.z = float(d.get("fall_dir", 1.0)) * 1.28 * (fall_p * fall_p)
			dsp.position.y = -0.35 * fall_p
			var fade_p := clampf((t - 0.45) / 0.75, 0.0, 1.0)
			var bt: Color = d.get("base_tint", Color.WHITE)
			dsp.modulate = Color(bt.r * 0.75, bt.g * 0.72, bt.b * 0.72, 1.0 - fade_p)
			if t >= 1.25:
				r.queue_free()
				_dying.remove_at(di)
		else:
			if t > 0.8:
				var sink_p := clampf((t - 0.8) / 0.6, 0.0, 1.0)
				r.position.y = float(d["base_y"]) - sink_p * 2.2
			if t >= 1.4:
				r.queue_free()
				_dying.remove_at(di)
		di -= 1
	return hidden_enemies

func sync_projectiles(parent: Node3D, sim: DominionSimBridge, vfx: VfxPool, delta: float, sfx: SfxManager = null) -> void:
	var pp := sim.get_projectiles_packed()
	var n := pp.size() / 8
	var arrow_idx := 0
	var boulder_idx := 0
	var curr_boulder_pos: Array[Vector3] = []

	for i in range(n):
		var off := i * 8
		var prev := Vector3(pp[off], pp[off + 1], pp[off + 2])
		var curr := Vector3(pp[off + 3], pp[off + 4], pp[off + 5])
		var kind := int(pp[off + 6])
		if kind == 1 or kind == 3:
			while _proj_boulders.size() <= boulder_idx:
				var bn := (_boulder_scene.instantiate() as Node3D)
				bn.scale = Vector3.ONE * 5.0
				parent.add_child(bn)
				_proj_boulders.append(bn)
			var b := _proj_boulders[boulder_idx]
			b.visible = true
			b.position = curr
			b.rotation.x += 9.0 * delta
			b.rotation.z += 5.0 * delta
			if vfx != null and randf() < 0.65:
				vfx.emit_dust(curr, 1, 0.88)
			curr_boulder_pos.append(curr)
			boulder_idx += 1
		else:
			while _proj_arrows.size() <= arrow_idx:
				var mi := MeshInstance3D.new()
				mi.mesh = _arrow_mesh
				mi.material_override = _arrow_mat
				mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
				var tr := MeshInstance3D.new()
				tr.mesh = _arrow_trail_mesh
				tr.material_override = _arrow_trail_mat
				tr.position = Vector3(0.0, 0.0, 1.45)
				tr.rotation.x = PI * 0.5
				tr.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
				mi.add_child(tr)
				var shaft := MeshInstance3D.new()
				shaft.mesh = _arrow_mesh
				shaft.material_override = _arrow_mat
				shaft.rotation.x = -PI * 0.5
				shaft.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
				mi.mesh = null
				mi.add_child(shaft)
				parent.add_child(mi)
				_proj_arrows.append(mi)
			var a := _proj_arrows[arrow_idx]
			a.visible = true
			a.position = curr
			var dir := curr - prev
			if dir.length_squared() > 0.001:
				a.look_at(curr + dir, Vector3.UP)
			if sfx != null and arrow_idx == 0:
				sfx.play_world("bow", curr, 180)
			arrow_idx += 1

	# Match previous boulders to current airborne boulders so impacts trigger at the exact landing spot
	if vfx != null and not _prev_boulder_pos.is_empty():
		var matched: Array[bool] = []
		matched.resize(curr_boulder_pos.size())
		matched.fill(false)
		for prev_p in _prev_boulder_pos:
			var best_j := -1
			var best_d2 := 324.0 # 18m max travel per frame
			for j in range(curr_boulder_pos.size()):
				if matched[j]:
					continue
				var d2 := prev_p.distance_squared_to(curr_boulder_pos[j])
				if d2 < best_d2:
					best_d2 = d2
					best_j = j
			if best_j >= 0:
				matched[best_j] = true
			else:
				vfx.emit_dust(prev_p, 10, 1.85)
				vfx.emit_sparks(prev_p, 10)
				if sfx != null:
					sfx.play_world("thud", prev_p, 160)
	_prev_boulder_pos = curr_boulder_pos

	for i in range(arrow_idx, _proj_arrows.size()):
		_proj_arrows[i].visible = false
	for i in range(boulder_idx, _proj_boulders.size()):
		_proj_boulders[i].visible = false
