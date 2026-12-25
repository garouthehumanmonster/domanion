class_name UnitView
extends RefCounted

const TEAM_COLORS := [
	Color(0.78, 0.16, 0.15), # P0 Imperial Crimson
	Color(0.16, 0.38, 0.82), # P1 Cobalt Blue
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
var _ring_mats: Array[StandardMaterial3D] = []
var _sel_ring_mat: StandardMaterial3D
var _ring_mesh: TorusMesh
var _sel_ring_mesh: TorusMesh
var _ao_mat: ShaderMaterial
var _ao_mesh: PlaneMesh
var _hp_shader: Shader
var _hp_quad: QuadMesh
var _wheel_mesh: CylinderMesh
var _wood_mat: StandardMaterial3D
var _iron_mat: StandardMaterial3D
var _arrow_mesh: BoxMesh
var _arrow_mat: StandardMaterial3D
var _boulder_scene: PackedScene

var _units: Dictionary = {} # handle -> Dict{root, model, ap, cur_anim, hp_bar, hp_mat, sel_ring, arch, owner, cat_arm}
var _proj_nodes: Array[MeshInstance3D] = []

func _init() -> void:
	for k in CHAR_PATHS.keys():
		_scenes[k] = load(CHAR_PATHS[k]) as PackedScene
	_boulder_scene = load("res://assets/kaykit/buildings/projectile_catapult.gltf") as PackedScene

	for c in TEAM_COLORS:
		var tm := StandardMaterial3D.new()
		tm.albedo_color = c
		tm.roughness = 0.62
		tm.metallic = 0.08
		_team_mats.append(tm)

		var rm := StandardMaterial3D.new()
		rm.albedo_color = Color(c.r, c.g, c.b, 0.78)
		rm.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
		rm.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
		rm.emission_enabled = true
		rm.emission = c
		rm.emission_energy_multiplier = 0.35
		_ring_mats.append(rm)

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

	_sel_ring_mat = StandardMaterial3D.new()
	_sel_ring_mat.albedo_color = Color(0.98, 0.85, 0.32, 0.92)
	_sel_ring_mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	_sel_ring_mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED

	_ring_mesh = TorusMesh.new()
	_ring_mesh.inner_radius = 0.92
	_ring_mesh.outer_radius = 1.12
	_ring_mesh.rings = 24
	_ring_mesh.ring_segments = 6

	_sel_ring_mesh = TorusMesh.new()
	_sel_ring_mesh.inner_radius = 1.24
	_sel_ring_mesh.outer_radius = 1.44
	_sel_ring_mesh.rings = 24
	_sel_ring_mesh.ring_segments = 6

	_ao_mat = ShaderMaterial.new()
	_ao_mat.shader = load("res://shaders/contact_ao.gdshader")
	_ao_mat.set_shader_parameter("u_color", Color(0.04, 0.06, 0.02, 0.54))
	_ao_mat.set_shader_parameter("u_softness", 2.0)
	_ao_mesh = PlaneMesh.new()
	_ao_mesh.size = Vector2(2.7, 2.7)

	_hp_quad = QuadMesh.new()
	_hp_quad.size = Vector2(2.15, 0.28)

	_arrow_mesh = BoxMesh.new()
	_arrow_mesh.size = Vector3(0.09, 0.09, 1.35)
	_arrow_mat = StandardMaterial3D.new()
	_arrow_mat.albedo_color = Color(0.98, 0.88, 0.58)
	_arrow_mat.emission_enabled = true
	_arrow_mat.emission = Color(0.98, 0.78, 0.36)
	_arrow_mat.emission_energy_multiplier = 1.4
	_arrow_mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED

func _set_parts(root: Node, keep: Array[String], hide_list: Array[String], tint_list: Array[String], team_mat: Material) -> void:
	for child in root.find_children("*", "MeshInstance3D", true, false):
		var mi := child as MeshInstance3D
		var nm := mi.name
		if hide_list.has(nm):
			mi.visible = false
		elif keep.has(nm):
			mi.visible = true
		if tint_list.has(nm):
			mi.material_override = team_mat

func _find_anim_player(n: Node) -> AnimationPlayer:
	var found := n.find_children("*", "AnimationPlayer", true, false)
	if not found.is_empty():
		return found[0] as AnimationPlayer
	return null

func _create_unit(parent: Node3D, handle: int, arch: int, owner_id: int) -> Dictionary:
	var o := clampi(owner_id, 0, 3)
	var team_mat := _team_mats[o]
	var tdir: String = TEAM_DIRS[o]

	var root := Node3D.new()
	parent.add_child(root)

	# Ground contact AO + crisp faction ring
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
	var ap: AnimationPlayer = null
	var cat_arm: Node3D = null
	var sc := 1.40

	if arch == 2:
		# Mobile wooden field catapult extracted from KayKit turret + arm (stone tower hidden!)
		var cat_ps := load("res://assets/kaykit/buildings/%s/building_tower_catapult_%s.gltf" % [tdir, tdir]) as PackedScene
		model = cat_ps.instantiate() as Node3D
		sc = 4.6
		for child in model.find_children("*", "MeshInstance3D", true, false):
			var mi := child as MeshInstance3D
			if mi.name.begins_with("building_tower_catapult"):
				# Clear only the stone tower mesh so child turret/arm stay visible
				mi.mesh = null
			elif mi.name.begins_with("catapult_turret"):
				mi.position = Vector3(0.0, 0.19, 0.0)
			elif mi.name.begins_with("catapult_arm"):
				cat_arm = mi
		ring.scale = Vector3(1.95, 0.35, 1.95)
		ao.scale = Vector3(2.1, 1.0, 2.1)
		model.position.y = 0.0
		model.scale = Vector3.ONE * sc
		root.add_child(model)
		# Chunky oak wheels + chassis beam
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
				if arch == 1 or arch == 10:
					# Cavalry champion / General hero: heavier scale, 2H sword + badge shield
					sc = 1.78 if arch == 10 else 1.60
					_set_parts(model,
						["2H_Sword", "Badge_Shield", "Knight_Cape", "Knight_Helmet"],
						["1H_Sword", "1H_Sword_Offhand", "Rectangle_Shield", "Round_Shield", "Spike_Shield"],
						["Knight_Cape", "Badge_Shield"],
						team_mat)
					if arch == 10:
						var flag_ps := load("res://assets/kaykit/props/flag_%s.gltf" % tdir) as PackedScene
						if flag_ps != null:
							var fl := flag_ps.instantiate() as Node3D
							fl.position = Vector3(0.45, 0.0, -0.55)
							fl.scale = Vector3.ONE * 7.5
							root.add_child(fl)
				else:
					# Standard line Infantry: 1H sword + rectangle shield + team cape
					sc = 1.38
					_set_parts(model,
						["1H_Sword", "Rectangle_Shield", "Knight_Cape", "Knight_Helmet"],
						["1H_Sword_Offhand", "2H_Sword", "Badge_Shield", "Round_Shield", "Spike_Shield"],
						["Knight_Cape", "Rectangle_Shield"],
						team_mat)
			"rogue":
				sc = 1.34
				if arch == 3:
					_set_parts(model,
						["2H_Crossbow", "Rogue_Cape"],
						["Knife", "Knife_Offhand", "1H_Crossbow", "Throwable"],
						["Rogue_Cape"],
						team_mat)
				else:
					_set_parts(model,
						["Knife", "Rogue_Cape"],
						["Knife_Offhand", "1H_Crossbow", "2H_Crossbow", "Throwable"],
						["Rogue_Cape"],
						team_mat)
			"barbarian":
				if arch == 8:
					# Worker/Citizen: simple axe, no hat/shield, team cape
					sc = 1.24
					_set_parts(model,
						["1H_Axe", "Barbarian_Cape"],
						["1H_Axe_Offhand", "2H_Axe", "Barbarian_Round_Shield", "Mug", "Barbarian_Hat"],
						["Barbarian_Cape"],
						team_mat)
				else:
					sc = 1.56 if arch == 11 else 1.46
					_set_parts(model,
						["2H_Axe" if arch == 11 else "1H_Axe", "Barbarian_Cape", "Barbarian_Hat"],
						["1H_Axe_Offhand", "Mug", "1H_Axe" if arch == 11 else "2H_Axe"],
						["Barbarian_Cape", "Barbarian_Round_Shield"],
						team_mat)
			"mage":
				sc = 1.34
				_set_parts(model,
					["2H_Staff", "Mage_Cape"],
					["Spellbook", "Spellbook_open", "1H_Wand", "Mage_Hat"],
					["Mage_Cape"],
					team_mat)

		if arch == 1 or arch == 10:
			ring.scale = Vector3(1.22, 0.35, 1.22)
		model.scale = Vector3.ONE * sc
		root.add_child(model)
		ap = _find_anim_player(model)
		if ap != null:
			# Ensure Idle & locomotion loop cleanly
			for lname in ["Idle", "Running_A", "Walking_A", "1H_Melee_Attack_Slice_Diagonal", "2H_Melee_Attack_Chop", "2H_Ranged_Shooting", "Interact"]:
				if ap.has_animation(lname):
					ap.get_animation(lname).loop_mode = Animation.LOOP_LINEAR
			if ap.has_animation("Death_A"):
				ap.get_animation("Death_A").loop_mode = Animation.LOOP_NONE
			var phase := fmod(absf(float(handle) * 0.371), 1.0)
			if ap.has_animation("Idle"):
				ap.play("Idle")
				ap.seek(phase * ap.get_animation("Idle").length, true)

	# Crisp single-quad billboard HP bar (zero z-fighting, hidden at full health)
	var hp_mat := ShaderMaterial.new()
	hp_mat.shader = _hp_shader
	hp_mat.set_shader_parameter("u_hp", 1.0)
	hp_mat.set_shader_parameter("u_fill_color", TEAM_COLORS[o].lightened(0.22))
	var hp_bar := MeshInstance3D.new()
	hp_bar.mesh = _hp_quad
	hp_bar.material_override = hp_mat
	hp_bar.position = Vector3(0.0, 4.1 if arch == 2 else (sc * 2.55 + 0.55), 0.0)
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
		"sel_ring": sel_ring,
		"arch": arch,
		"owner": o,
		"cat_arm": cat_arm,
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

func sync_units(parent: Node3D, sim: DominionSimBridge, selected: Dictionary) -> void:
	var packed := sim.get_entities_packed()
	var handles := sim.get_entity_handles()
	var count := handles.size()
	var seen := {}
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
			_units[h] = entry

		var root: Node3D = entry["root"]
		root.position = pos
		# KayKit characters face +Z by default; align with sim yaw
		root.rotation.y = yaw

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

		var ap: AnimationPlayer = entry["ap"]
		if ap != null:
			var want := _pick_anim(arch, clip)
			if not ap.has_animation(want):
				want = "Idle"
			if entry["cur_anim"] != want:
				entry["cur_anim"] = want
				ap.play(want, 0.14)

	for h in _units.keys():
		if not seen.has(h):
			(_units[h]["root"] as Node3D).queue_free()
			_units.erase(h)

func sync_projectiles(parent: Node3D, sim: DominionSimBridge) -> void:
	var pp := sim.get_projectiles_packed()
	var n := pp.size() / 8
	while _proj_nodes.size() < n:
		var mi := MeshInstance3D.new()
		mi.mesh = _arrow_mesh
		mi.material_override = _arrow_mat
		mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		parent.add_child(mi)
		_proj_nodes.append(mi)
	for i in range(_proj_nodes.size()):
		var mi := _proj_nodes[i]
		if i >= n:
			mi.visible = false
			continue
		var off := i * 8
		var prev := Vector3(pp[off], pp[off + 1], pp[off + 2])
		var curr := Vector3(pp[off + 3], pp[off + 4], pp[off + 5])
		mi.visible = true
		mi.position = curr
		var dir := curr - prev
		if dir.length_squared() > 0.001:
			mi.look_at(curr + dir, Vector3.UP)
