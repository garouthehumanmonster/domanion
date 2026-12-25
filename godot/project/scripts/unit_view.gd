class_name UnitView
extends RefCounted

const TEAM_COLORS := [
	Color(0.80, 0.17, 0.16), # P0 Imperial Crimson
	Color(0.17, 0.40, 0.85), # P1 Cobalt Blue
	Color(0.18, 0.62, 0.28), # P2 Emerald
	Color(0.86, 0.66, 0.16), # P3 Gold
]
const TEAM_DIRS := ["red", "blue", "green", "yellow"]

const CHAR_PATHS := {
	"knight": "res://assets/kaykit/characters/Knight.glb",
	"barbarian": "res://assets/kaykit/characters/Barbarian.glb",
	"rogue": "res://assets/kaykit/characters/Rogue_Hooded.glb",
	"mage": "res://assets/kaykit/characters/Mage.glb",
}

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
var _rogue_leather_mat: StandardMaterial3D
var _flash_mat: StandardMaterial3D
var _arrow_mesh: CylinderMesh
var _arrow_mat: StandardMaterial3D
var _arrow_trail_mesh: CylinderMesh
var _arrow_trail_mat: StandardMaterial3D
var _boulder_scene: PackedScene

var _units: Dictionary = {} # handle -> Dict
var _dying: Array[Dictionary] = []
var _proj_arrows: Array[MeshInstance3D] = []
var _proj_boulders: Array[Node3D] = []
var _prev_boulder_pos: Array[Vector3] = []

func _init() -> void:
	for k in CHAR_PATHS.keys():
		_scenes[k] = load(CHAR_PATHS[k]) as PackedScene
	_boulder_scene = load("res://assets/kaykit/buildings/projectile_catapult.gltf") as PackedScene

	var rogue_tex := load("res://assets/kaykit/characters/rogue_leather_texture.png") as Texture2D
	if rogue_tex != null:
		_rogue_leather_mat = StandardMaterial3D.new()
		_rogue_leather_mat.albedo_texture = rogue_tex
		_rogue_leather_mat.roughness = 0.82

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
	_wood_mat.albedo_color = Color(0.36, 0.23, 0.13)
	_wood_mat.roughness = 0.88
	_iron_mat = StandardMaterial3D.new()
	_iron_mat.albedo_color = Color(0.24, 0.24, 0.26)
	_iron_mat.roughness = 0.55
	_iron_mat.metallic = 0.65
	_horse_coat_mat = StandardMaterial3D.new()
	_horse_coat_mat.albedo_color = Color(0.42, 0.24, 0.13)
	_horse_coat_mat.roughness = 0.82
	_horse_mane_mat = StandardMaterial3D.new()
	_horse_mane_mat.albedo_color = Color(0.14, 0.09, 0.06)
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

func _set_parts(root: Node, keep: Array[String], hide_list: Array[String], tint_list: Array[String], team_mat: Material, alt_hood_mat: Material = null) -> Array[MeshInstance3D]:
	var body_meshes: Array[MeshInstance3D] = []
	for child in root.find_children("*", "MeshInstance3D", true, false):
		var mi := child as MeshInstance3D
		var nm := mi.name
		if hide_list.has(nm):
			mi.visible = false
			continue
		elif keep.has(nm):
			mi.visible = true
		if tint_list.has(nm):
			mi.material_override = team_mat
		elif alt_hood_mat != null and nm == "Rogue_Head_Hooded":
			mi.material_override = alt_hood_mat
		elif nm.contains("Helmet") or nm.contains("Sword") or nm.contains("Armor") or nm.contains("Shield"):
			mi.material_override = _steel_mat
		if mi.visible:
			body_meshes.append(mi)
	return body_meshes

func _find_anim_player(n: Node) -> AnimationPlayer:
	var found := n.find_children("*", "AnimationPlayer", true, false)
	if not found.is_empty():
		return found[0] as AnimationPlayer
	return null

func _build_stylized_horse(team_mat: Material) -> Node3D:
	var h := Node3D.new()
	# Sculpted rounded chestnut torso (CapsuleMesh matching KayKit aesthetic)
	var body := MeshInstance3D.new()
	var bcap := CapsuleMesh.new(); bcap.radius = 0.62; bcap.height = 2.65; bcap.radial_segments = 14
	body.mesh = bcap; body.material_override = _horse_coat_mat
	body.position = Vector3(0.0, 1.56, 0.0); body.rotation.x = PI * 0.5
	h.add_child(body)
	# Draped rounded team saddlecloth
	var cloth := MeshInstance3D.new()
	var ccap := CapsuleMesh.new(); ccap.radius = 0.67; ccap.height = 1.60; ccap.radial_segments = 14
	cloth.mesh = ccap; cloth.material_override = team_mat
	cloth.position = Vector3(0.0, 1.60, -0.05); cloth.rotation.x = PI * 0.5
	h.add_child(cloth)
	# Arched muscular neck
	var neck := MeshInstance3D.new()
	var ncap := CapsuleMesh.new(); ncap.radius = 0.36; ncap.height = 1.42; ncap.radial_segments = 12
	neck.mesh = ncap; neck.material_override = _horse_coat_mat
	neck.position = Vector3(0.0, 2.18, 1.04); neck.rotation.x = 0.46
	h.add_child(neck)
	# Rounded horse head & snout
	var head := MeshInstance3D.new()
	var hcap := CapsuleMesh.new(); hcap.radius = 0.30; hcap.height = 1.15; hcap.radial_segments = 12
	head.mesh = hcap; head.material_override = _horse_coat_mat
	head.position = Vector3(0.0, 2.68, 1.56); head.rotation.x = 1.28
	h.add_child(head)
	# Pointed ears
	var ear_mesh := CylinderMesh.new(); ear_mesh.top_radius = 0.02; ear_mesh.bottom_radius = 0.09; ear_mesh.height = 0.28; ear_mesh.radial_segments = 6
	for ex in [-0.15, 0.15]:
		var ear := MeshInstance3D.new()
		ear.mesh = ear_mesh; ear.material_override = _horse_coat_mat
		ear.position = Vector3(ex, 3.06, 1.28); ear.rotation.x = 0.2
		h.add_child(ear)
	# Flowing dark mane & tail
	var mane := MeshInstance3D.new()
	var mcap := CapsuleMesh.new(); mcap.radius = 0.16; mcap.height = 1.10; mcap.radial_segments = 8
	mane.mesh = mcap; mane.material_override = _horse_mane_mat
	mane.position = Vector3(0.0, 2.40, 0.72); mane.rotation.x = 0.46
	h.add_child(mane)
	var tail := MeshInstance3D.new()
	var tcap := CapsuleMesh.new(); tcap.radius = 0.16; tcap.height = 1.18; tcap.radial_segments = 8
	tail.mesh = tcap; tail.material_override = _horse_mane_mat
	tail.position = Vector3(0.0, 1.38, -1.38); tail.rotation.x = -0.34
	h.add_child(tail)
	# 4 tapered legs with dark iron/charcoal hooves
	var leg_mesh := CylinderMesh.new(); leg_mesh.top_radius = 0.16; leg_mesh.bottom_radius = 0.11; leg_mesh.height = 1.18; leg_mesh.radial_segments = 10
	var hoof_mesh := CylinderMesh.new(); hoof_mesh.top_radius = 0.12; hoof_mesh.bottom_radius = 0.14; hoof_mesh.height = 0.18; hoof_mesh.radial_segments = 10
	for lx in [-0.36, 0.36]:
		for lz in [-0.82, 0.82]:
			var leg := MeshInstance3D.new()
			leg.mesh = leg_mesh; leg.material_override = _horse_coat_mat
			leg.position = Vector3(lx, 0.68, lz)
			h.add_child(leg)
			var hoof := MeshInstance3D.new()
			hoof.mesh = hoof_mesh; hoof.material_override = _iron_mat
			hoof.position = Vector3(lx, 0.09, lz)
			h.add_child(hoof)
	# Upright angled cavalry lance + fluttering team pennant in rider's right hand
	var lance := MeshInstance3D.new()
	var lc := CylinderMesh.new(); lc.top_radius = 0.035; lc.bottom_radius = 0.075; lc.height = 4.5; lc.radial_segments = 8
	lance.mesh = lc; lance.material_override = _wood_mat
	lance.position = Vector3(0.92, 3.65, 0.72); lance.rotation.x = 0.42
	h.add_child(lance)
	var pen := MeshInstance3D.new()
	var pb := BoxMesh.new(); pb.size = Vector3(0.05, 0.50, 1.05)
	pen.mesh = pb; pen.material_override = team_mat
	pen.position = Vector3(0.92, 5.20, 0.92); pen.rotation.x = -0.18
	h.add_child(pen)
	return h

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
	var ap: AnimationPlayer = null
	var cat_arm: Node3D = null
	var body_meshes: Array[MeshInstance3D] = []
	var sc := 1.40

	if arch == 2:
		var cat_ps := load("res://assets/kaykit/buildings/%s/building_tower_catapult_%s.gltf" % [tdir, tdir]) as PackedScene
		model = cat_ps.instantiate() as Node3D
		sc = 4.6
		for child in model.find_children("*", "MeshInstance3D", true, false):
			var mi := child as MeshInstance3D
			if mi.name.begins_with("building_tower_catapult"):
				mi.mesh = null
			elif mi.name.begins_with("catapult_turret"):
				mi.position = Vector3(0.0, 0.19, 0.0)
				body_meshes.append(mi)
			elif mi.name.begins_with("catapult_arm"):
				cat_arm = mi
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
		var kind := "knight"
		if arch == 3 or arch == 13:
			kind = "rogue"
		elif arch == 8 or arch == 11 or arch == 17:
			kind = "barbarian"
		elif arch == 6 or arch == 21:
			kind = "mage"

		model = (_scenes[kind] as PackedScene).instantiate() as Node3D
		match kind:
			"knight":
				if arch == 1:
					# Mounted cavalry knight on stylized warhorse + lance pennant!
					sc = 1.24
					body_meshes = _set_parts(model,
						["1H_Sword", "Badge_Shield", "Knight_Cape", "Knight_Helmet"],
						["2H_Sword", "1H_Sword_Offhand", "Rectangle_Shield", "Round_Shield", "Spike_Shield"],
						["Knight_Cape", "Badge_Shield"],
						team_mat)
					horse_node = _build_stylized_horse(team_mat)
					root.add_child(horse_node)
					model.position = Vector3(0.0, 1.68, -0.05)
					ring.scale = Vector3(1.58, 0.35, 1.58)
					ao.scale = Vector3(1.75, 1.0, 1.75)
				elif arch == 10:
					sc = 1.78
					body_meshes = _set_parts(model,
						["2H_Sword", "Badge_Shield", "Knight_Cape", "Knight_Helmet"],
						["1H_Sword", "1H_Sword_Offhand", "Rectangle_Shield", "Round_Shield", "Spike_Shield"],
						["Knight_Cape", "Badge_Shield"],
						team_mat)
					var flag_ps := load("res://assets/kaykit/props/flag_%s.gltf" % tdir) as PackedScene
					if flag_ps != null:
						var fl := flag_ps.instantiate() as Node3D
						fl.position = Vector3(0.45, 0.0, -0.55)
						fl.scale = Vector3.ONE * 7.8
						root.add_child(fl)
					ring.scale = Vector3(1.30, 0.35, 1.30)
				else:
					sc = 1.38
					body_meshes = _set_parts(model,
						["1H_Sword", "Rectangle_Shield", "Knight_Cape", "Knight_Helmet"],
						["1H_Sword_Offhand", "2H_Sword", "Badge_Shield", "Round_Shield", "Spike_Shield"],
						["Knight_Cape", "Rectangle_Shield"],
						team_mat)
			"rogue":
				sc = 1.34
				if arch == 3:
					body_meshes = _set_parts(model,
						["2H_Crossbow", "Rogue_Cape"],
						["Knife", "Knife_Offhand", "1H_Crossbow", "Throwable"],
						["Rogue_Cape"],
						team_mat,
						_rogue_leather_mat)
				else:
					body_meshes = _set_parts(model,
						["Knife", "Rogue_Cape"],
						["Knife_Offhand", "1H_Crossbow", "2H_Crossbow", "Throwable"],
						["Rogue_Cape"],
						team_mat,
						_rogue_leather_mat)
			"barbarian":
				if arch == 8:
					sc = 1.24
					body_meshes = _set_parts(model,
						["1H_Axe", "Barbarian_Cape"],
						["1H_Axe_Offhand", "2H_Axe", "Barbarian_Round_Shield", "Mug", "Barbarian_Hat"],
						["Barbarian_Cape"],
						team_mat)
				else:
					sc = 1.56 if arch == 11 else 1.46
					body_meshes = _set_parts(model,
						["2H_Axe" if arch == 11 else "1H_Axe", "Barbarian_Cape", "Barbarian_Hat"],
						["1H_Axe_Offhand", "Mug", "1H_Axe" if arch == 11 else "2H_Axe"],
						["Barbarian_Cape", "Barbarian_Round_Shield"],
						team_mat)
			"mage":
				sc = 1.34
				body_meshes = _set_parts(model,
					["2H_Staff", "Mage_Cape"],
					["Spellbook", "Spellbook_open", "1H_Wand", "Mage_Hat"],
					["Mage_Cape"],
					team_mat)

		model.scale = Vector3.ONE * sc
		root.add_child(model)
		ap = _find_anim_player(model)
		if ap != null:
			for lname in ["Idle", "Running_A", "Walking_A", "1H_Melee_Attack_Slice_Diagonal", "2H_Melee_Attack_Chop", "2H_Ranged_Shooting", "Interact"]:
				if ap.has_animation(lname):
					ap.get_animation(lname).loop_mode = Animation.LOOP_LINEAR
			if ap.has_animation("Death_A"):
				ap.get_animation("Death_A").loop_mode = Animation.LOOP_NONE
			var phase := fmod(absf(float(handle) * 0.371), 1.0)
			if ap.has_animation("Idle"):
				ap.play("Idle")
				ap.seek(phase * ap.get_animation("Idle").length, true)

	var hp_mat := ShaderMaterial.new()
	hp_mat.shader = _hp_shader
	hp_mat.set_shader_parameter("u_hp", 1.0)
	hp_mat.set_shader_parameter("u_fill_color", TEAM_COLORS[o].lightened(0.22))
	var hp_bar := MeshInstance3D.new()
	hp_bar.mesh = _hp_quad
	hp_bar.material_override = hp_mat
	var bar_y := 4.3 if arch == 2 else (5.2 if arch == 1 else (sc * 2.55 + 0.55))
	hp_bar.position = Vector3(0.0, bar_y, 0.0)
	hp_bar.visible = false
	hp_bar.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	root.add_child(hp_bar)

	return {
		"root": root,
		"model": model,
		"ap": ap,
		"cur_anim": "Idle",
		"hp_bar": hp_bar,
		"hp_mat": hp_mat,
		"ring": ring,
		"sel_ring": sel_ring,
		"ao": ao,
		"arch": arch,
		"owner": o,
		"cat_arm": cat_arm,
		"horse": horse_node,
		"body_meshes": body_meshes,
		"prev_hp": 1.0,
		"flash_t": 0.0,
		"last_pos": Vector3.ZERO,
	}

func _pick_anim(arch: int, clip: int) -> String:
	match clip:
		1:
			return "Walking_A" if arch == 8 else "Running_A"
		2:
			if arch == 3:
				return "2H_Ranged_Shooting"
			if arch == 8:
				return "Interact"
			if arch == 1 or arch == 10 or arch == 11:
				return "2H_Melee_Attack_Chop"
			return "1H_Melee_Attack_Slice_Diagonal"
		3:
			return "Death_A"
		_:
			return "Idle"

func sync_units(parent: Node3D, sim: DominionSimBridge, selected: Dictionary, vfx: VfxPool, delta: float, sfx: SfxManager = null, fow_bytes: PackedByteArray = PackedByteArray(), fow_dim: int = 0) -> int:
	var packed := sim.get_entities_packed()
	var handles := sim.get_entity_handles()
	var count := handles.size()
	var seen := {}
	var hidden_enemies := 0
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
				vfx.emit_sparks(pos + Vector3(0.0, 1.6, 0.0), 8)
			if sfx != null:
				sfx.play_world("clang", pos, 110)
		entry["prev_hp"] = hp

		var flash_t: float = float(entry["flash_t"])
		if flash_t > 0.0:
			flash_t = maxf(0.0, flash_t - delta)
			entry["flash_t"] = flash_t
			var overlay: Material = _flash_mat if flash_t > 0.0 else null
			for mi in entry["body_meshes"]:
				(mi as MeshInstance3D).material_overlay = overlay

		var sel_ring: MeshInstance3D = entry["sel_ring"]
		sel_ring.visible = selected.has(h)

		var hp_bar: MeshInstance3D = entry["hp_bar"]
		if hp < 0.985 and hp > 0.001:
			hp_bar.visible = true
			(entry["hp_mat"] as ShaderMaterial).set_shader_parameter("u_hp", hp)
		else:
			hp_bar.visible = false

		var cat_arm = entry["cat_arm"]
		if cat_arm != null:
			var arm_n: Node3D = cat_arm
			arm_n.rotation.x = sin(Time.get_ticks_msec() * 0.008 + float(h)) * 0.55 if clip == 2 else -0.22

		var horse = entry["horse"]
		if horse != null:
			var hn: Node3D = horse
			var mn: Node3D = entry["model"]
			if clip == 1:
				var bob := sin(Time.get_ticks_msec() * 0.012 + float(h))
				hn.rotation.x = bob * 0.08
				hn.position.y = absf(bob) * 0.22
				mn.position.y = 1.68 + absf(bob) * 0.22
			else:
				hn.rotation.x = 0.0
				hn.position.y = 0.0
				mn.position.y = 1.68

		var ap: AnimationPlayer = entry["ap"]
		if ap != null:
			var want := _pick_anim(arch, clip)
			if not ap.has_animation(want):
				want = "Idle"
			if entry["cur_anim"] != want:
				entry["cur_anim"] = want
				ap.play(want, 0.14)

	# Move dead units into death-linger pool (Death_A -> hold 0.8s -> sink 0.6s -> free)
	for h in _units.keys():
		if not seen.has(h):
			var e: Dictionary = _units[h]
			_units.erase(h)
			(e["hp_bar"] as MeshInstance3D).visible = false
			(e["ring"] as MeshInstance3D).visible = false
			(e["sel_ring"] as MeshInstance3D).visible = false
			var ap: AnimationPlayer = e["ap"]
			if ap != null and ap.has_animation("Death_A"):
				ap.play("Death_A", 0.08)
			if vfx != null:
				vfx.emit_dust(e["last_pos"], 4, 0.85)
			_dying.append({"root": e["root"], "timer": 0.0, "base_y": (e["root"] as Node3D).position.y})

	var di := _dying.size() - 1
	while di >= 0:
		var d: Dictionary = _dying[di]
		var t: float = float(d["timer"]) + delta
		d["timer"] = t
		var r: Node3D = d["root"]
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
