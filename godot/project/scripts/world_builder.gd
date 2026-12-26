class_name WorldBuilder
extends RefCounted

var _scene_cache: Dictionary = {}
var _ao_mat: ShaderMaterial
var _hp_shader: Shader
var _hp_quad: QuadMesh
var _terrain_mat: ShaderMaterial
var _far_terrain_mat: ShaderMaterial
var _res_node_map: Dictionary = {}
var _iso_mode: bool = true
var _iso_tex_cache: Dictionary = {}

var _iso_shadow_mat: ShaderMaterial
var _iso_shadow_plane: PlaneMesh
var _water_ripple_mat: ShaderMaterial
var _iso_courtyard_houses: Array[Sprite3D] = []
var _iso_courtyard_tower: Sprite3D = null
var _iso_courtyard_gate: Sprite3D = null
var _iso_courtyard_temple: Sprite3D = null
var _iso_courtyard_walls: Array[Sprite3D] = []
var _courtyard_age: int = 0
var _harbor_gulls: Array[Dictionary] = []

func _spawn_iso_sprite(parent: Node3D, sprite_name: String, world_pos: Vector3, world_height: float, shadow_r: float = 0.0, flip_h: bool = false, tint: Color = Color.WHITE, vis_end: float = 0.0) -> Sprite3D:
	if not _iso_tex_cache.has(sprite_name):
		var p := "res://assets/iso_sprites/%s.png" % sprite_name
		_iso_tex_cache[sprite_name] = load(p) if ResourceLoader.exists(p) else null
	var tex: Texture2D = _iso_tex_cache[sprite_name]
	if tex == null:
		return null
	var sp := Sprite3D.new()
	sp.texture = tex
	sp.pixel_size = world_height / maxf(float(tex.get_height()), 1.0)
	sp.centered = true
	sp.offset = Vector2(0.0, float(tex.get_height()) * 0.42)
	sp.billboard = BaseMaterial3D.BILLBOARD_FIXED_Y
	sp.shaded = false
	sp.modulate = tint
	# Single-pass ALPHA_CUT_DISCARD cuts overdraw in half (27 -> 55+ FPS in city!)
	sp.alpha_cut = SpriteBase3D.ALPHA_CUT_DISCARD
	sp.alpha_scissor_threshold = 0.42
	sp.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	sp.flip_h = flip_h
	sp.position = world_pos
	if vis_end > 0.0:
		sp.visibility_range_end = vis_end
	parent.add_child(sp)
	if shadow_r > 0.0:
		if _iso_shadow_mat == null:
			_iso_shadow_mat = ShaderMaterial.new()
			_iso_shadow_mat.shader = load("res://shaders/iso_ground_shadow.gdshader")
		if _iso_shadow_plane == null:
			_iso_shadow_plane = PlaneMesh.new()
			_iso_shadow_plane.size = Vector2(1.0, 1.0)
		var sh := MeshInstance3D.new()
		sh.mesh = _iso_shadow_plane
		sh.scale = Vector3(shadow_r * 2.9, 1.0, shadow_r * 2.2)
		sh.material_override = _iso_shadow_mat
		sh.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		sh.position = Vector3(world_pos.x, world_pos.y + 0.04, world_pos.z)
		if vis_end > 0.0:
			sh.visibility_range_end = vis_end
		parent.add_child(sh)
	return sp

var _pbr_reg: Dictionary = {}
var _pbr_team_roof: Array[StandardMaterial3D] = []
var _pbr_team_cloth: Array[StandardMaterial3D] = []

const TEAM_ROOF_TINTS := [
	Color(0.76, 0.34, 0.26), # P0 Warm Weathered Roman Terracotta
	Color(0.28, 0.44, 0.72), # P1 Weathered Slate Cobalt
	Color(0.30, 0.56, 0.36), # P2 Weathered Forest Moss
	Color(0.78, 0.58, 0.26), # P3 Weathered Ochre Gold
]

func _make_triplanar_pbr(prefix: String, tint: Color, uv_sc: float, rough: float = 0.88, metal: float = 0.0, nrm_depth: float = 0.9) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.albedo_texture = load("res://assets/pbr/%s_albedo.jpg" % prefix)
	m.albedo_color = tint
	m.normal_enabled = true
	m.normal_texture = load("res://assets/pbr/%s_normal.jpg" % prefix)
	m.normal_scale = nrm_depth
	m.roughness = rough
	m.roughness_texture = load("res://assets/pbr/%s_rough.jpg" % prefix)
	m.metallic = metal
	m.uv1_triplanar = true
	m.uv1_world_triplanar = true
	m.uv1_scale = Vector3(uv_sc, uv_sc, uv_sc)
	return m

func _ensure_pbr_registry() -> void:
	if not _pbr_reg.is_empty():
		return
	var stone := _make_triplanar_pbr("cobble", Color(1.06, 1.00, 0.90), 0.22, 0.88, 0.0, 0.95)
	var stone_lt := _make_triplanar_pbr("cobble", Color(1.18, 1.12, 1.02), 0.24, 0.86, 0.0, 0.80)
	var stone_dk := _make_triplanar_pbr("rock", Color(0.84, 0.80, 0.74), 0.24, 0.92, 0.0, 1.05)
	var plaster := _make_triplanar_pbr("plaster", Color(0.86, 0.79, 0.68), 0.28, 0.90, 0.0, 0.72)
	var plaster_lt := _make_triplanar_pbr("plaster", Color(0.90, 0.84, 0.74), 0.30, 0.88, 0.0, 0.62)
	var wood := _make_triplanar_pbr("bark", Color(0.88, 0.64, 0.44), 0.30, 0.88, 0.0, 0.85)
	var wood_lt := _make_triplanar_pbr("bark", Color(1.12, 0.86, 0.62), 0.32, 0.86, 0.0, 0.75)
	var wood_dk := _make_triplanar_pbr("bark", Color(0.50, 0.36, 0.24), 0.30, 0.90, 0.0, 0.90)
	var wheat := _make_triplanar_pbr("dirt", Color(1.52, 1.28, 0.54), 0.42, 0.94, 0.0, 0.85)
	var steel := StandardMaterial3D.new()
	steel.albedo_color = Color(0.72, 0.74, 0.78); steel.metallic = 0.74; steel.roughness = 0.30
	var gold := StandardMaterial3D.new()
	gold.albedo_color = Color(0.86, 0.68, 0.28); gold.metallic = 0.82; gold.roughness = 0.34
	var win := StandardMaterial3D.new()
	win.albedo_color = Color(0.14, 0.16, 0.20); win.metallic = 0.35; win.roughness = 0.22
	var green := StandardMaterial3D.new()
	green.albedo_color = Color(0.28, 0.42, 0.24); green.roughness = 0.88
	var yellow := StandardMaterial3D.new()
	yellow.albedo_color = Color(0.82, 0.64, 0.28); yellow.roughness = 0.88
	var water := StandardMaterial3D.new()
	water.albedo_color = Color(0.06, 0.30, 0.46); water.roughness = 0.12; water.metallic = 0.10

	_pbr_reg = {
		"Stone": stone, "Walls": plaster, "Stone_Light": stone_lt, "Stone_Dark": stone_dk, "Rock": stone_dk,
		"Plaster": plaster, "Beige": plaster_lt, "White": plaster_lt,
		"Wood": wood, "Wood_Side": wood, "Wood_Light": wood_lt, "DarkWood": wood_dk,
		"Wheat": wheat, "Metal": steel, "Metal_Light": steel, "Armor": steel,
		"Gold": gold, "Bell": gold, "Windows": win, "Green": green, "Yellow": yellow, "Water": water,
	}
	for t in TEAM_ROOF_TINTS:
		_pbr_team_roof.append(_make_triplanar_pbr("roof", t, 0.56, 0.84, 0.0, 1.35))
		var cl := StandardMaterial3D.new()
		cl.albedo_color = t.darkened(0.08)
		cl.roughness = 0.86
		_pbr_team_cloth.append(cl)

func apply_real_pbr_materials(root: Node, owner_id: int = 0, wood_as_stone: bool = false) -> void:
	_ensure_pbr_registry()
	var o := clampi(owner_id, 0, 3)
	var roof_m := _pbr_team_roof[o]
	var cloth_m := _pbr_team_cloth[o]
	for ch in root.find_children("*", "MeshInstance3D", true, false):
		var mi := ch as MeshInstance3D
		if mi.mesh == null:
			continue
		for si in range(mi.mesh.get_surface_count()):
			var src := mi.mesh.surface_get_material(si)
			var nm := src.resource_name if src != null else ""
			if nm == "RoofTiles" or nm == "RoofTiles_Red" or nm == "Red":
				mi.set_surface_override_material(si, roof_m)
			elif nm == "Main":
				mi.set_surface_override_material(si, roof_m if wood_as_stone else cloth_m)
			elif wood_as_stone and nm == "Wood":
				mi.set_surface_override_material(si, _pbr_reg["Stone"])
			elif wood_as_stone and nm == "Wood_Light":
				mi.set_surface_override_material(si, _pbr_reg["Stone_Dark"])
			elif _pbr_reg.has(nm):
				mi.set_surface_override_material(si, _pbr_reg[nm])

func _init() -> void:
	_iso_mode = not OS.get_cmdline_user_args().has("--legacy-3d")
	_ao_mat = ShaderMaterial.new()
	_ao_mat.shader = load("res://shaders/contact_ao.gdshader")
	_ao_mat.set_shader_parameter("u_color", Color(0.05, 0.07, 0.03, 0.46))
	_ao_mat.set_shader_parameter("u_softness", 2.1)
	_hp_shader = load("res://shaders/hp_bar.gdshader") as Shader
	_hp_quad = QuadMesh.new()
	_hp_quad.size = Vector2(3.8, 0.42)

func _load_scene(path: String) -> PackedScene:
	if _scene_cache.has(path):
		return _scene_cache[path]
	var res := load(path) as PackedScene
	_scene_cache[path] = res
	return res

func _spawn_gltf(parent: Node3D, path: String, pos: Vector3, yaw: float, sc: float, cast_shadow: bool = true) -> Node3D:
	var ps := _load_scene(path)
	if ps == null:
		return null
	var n := ps.instantiate() as Node3D
	n.position = pos
	n.rotation.y = yaw
	n.scale = Vector3(sc, sc, sc)
	if not cast_shadow:
		_disable_shadows(n)
	parent.add_child(n)
	return n

func _disable_shadows(n: Node) -> void:
	if n is GeometryInstance3D:
		(n as GeometryInstance3D).cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	for c in n.get_children():
		_disable_shadows(c)

func make_ao_disc(radius: float, y_offset: float = 0.06, alpha: float = 0.46) -> MeshInstance3D:
	var mi := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(radius * 2.0, radius * 2.0)
	mi.mesh = pm
	mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	var mat := _ao_mat
	if absf(alpha - 0.46) > 0.02:
		mat = _ao_mat.duplicate() as ShaderMaterial
		mat.set_shader_parameter("u_color", Color(0.05, 0.07, 0.03, alpha))
	mi.material_override = mat
	mi.position.y = y_offset
	return mi

func _hash01(seed_i: int) -> float:
	var x := sin(float(seed_i) * 127.1 + 311.7) * 43758.5453123
	return x - floorf(x)

func _build_terrain_mesh(sim: DominionSimBridge, dim: int, ox: float, oz: float, span: float, hole_rect: Rect2 = Rect2()) -> ArrayMesh:
	var heights := sim.sample_height_grid(dim, ox, oz, span)
	var step := span / float(dim - 1)
	var verts := PackedVector3Array(); verts.resize(dim * dim)
	var uvs := PackedVector2Array(); uvs.resize(dim * dim)
	for gz in range(dim):
		for gx in range(dim):
			var idx := gz * dim + gx
			verts[idx] = Vector3(ox + gx * step, heights[idx], oz + gz * step)
			uvs[idx] = Vector2(float(gx) / float(dim - 1), float(gz) / float(dim - 1))
	var indices := PackedInt32Array()
	indices.resize((dim - 1) * (dim - 1) * 6)
	var has_hole := hole_rect.size.x > 0.0 and hole_rect.size.y > 0.0
	var w := 0
	for gz in range(dim - 1):
		var z0 := oz + gz * step
		var z1 := z0 + step
		for gx in range(dim - 1):
			if has_hole:
				var x0 := ox + gx * step
				var x1 := x0 + step
				# Skip quads whose 4 corners lie strictly inside the high-detail patch (zero poke-through & overdraw!)
				if x0 > hole_rect.position.x and x1 < hole_rect.end.x and z0 > hole_rect.position.y and z1 < hole_rect.end.y:
					continue
			var i00 := gz * dim + gx
			var i10 := i00 + 1
			var i01 := i00 + dim
			var i11 := i01 + 1
			indices[w + 0] = i00; indices[w + 1] = i10; indices[w + 2] = i11
			indices[w + 3] = i00; indices[w + 4] = i11; indices[w + 5] = i01
			w += 6
	indices.resize(w)
	var normals := PackedVector3Array(); normals.resize(dim * dim)
	for gz in range(dim):
		for gx in range(dim):
			var xl: int = maxi(gx - 2, 0)
			var xr: int = mini(gx + 2, dim - 1)
			var zd: int = maxi(gz - 2, 0)
			var zu: int = mini(gz + 2, dim - 1)
			var dx := float(xr - xl) * step
			normals[gz * dim + gx] = Vector3(heights[gz * dim + xl] - heights[gz * dim + xr], dx, heights[zd * dim + gx] - heights[zu * dim + gx]).normalized()
	# 1-pass 3x3 box smooth on normals kills 6.9m diagonal mesh creases completely!
	var sm_normals := PackedVector3Array(); sm_normals.resize(dim * dim)
	for gz in range(dim):
		for gx in range(dim):
			var acc := Vector3.ZERO
			for oz_i in range(-1, 2):
				var rz := clampi(gz + oz_i, 0, dim - 1)
				for ox_i in range(-1, 2):
					var rx := clampi(gx + ox_i, 0, dim - 1)
					acc += normals[rz * dim + rx]
			sm_normals[gz * dim + gx] = acc.normalized()
	normals = sm_normals
	var arrays := []; arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = verts
	arrays[Mesh.ARRAY_NORMAL] = normals
	arrays[Mesh.ARRAY_TEX_UV] = uvs
	arrays[Mesh.ARRAY_INDEX] = indices
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	return mesh

func build_terrain(parent: Node3D, sim: DominionSimBridge, plaza_xz: Vector2, barracks_xz: Vector2, clash_xz: Vector2) -> MeshInstance3D:
	var span := 880.0
	var ox := clampf(plaza_xz.x - span * 0.5, 0.0, 4096.0 - span)
	var oz := clampf(plaza_xz.y - span * 0.5, 0.0, 4096.0 - span)
	var mesh := _build_terrain_mesh(sim, 128, ox, oz, span)

	_terrain_mat = ShaderMaterial.new()
	_terrain_mat.shader = load("res://shaders/terrain_stylized.gdshader")
	_terrain_mat.set_shader_parameter("u_plaza_center", plaza_xz)
	_terrain_mat.set_shader_parameter("u_barracks_pos", barracks_xz)
	_terrain_mat.set_shader_parameter("u_clash_center", clash_xz)
	for pair in [
		["u_grass", "grass"], ["u_dirt", "dirt"], ["u_cob", "cobble"],
		["u_sand", "sand"], ["u_rock", "rock"],
	]:
		_terrain_mat.set_shader_parameter(pair[0] + "_alb", load("res://assets/pbr/%s_albedo.jpg" % pair[1]))
		_terrain_mat.set_shader_parameter(pair[0] + "_nrm", load("res://assets/pbr/%s_normal.jpg" % pair[1]))
		_terrain_mat.set_shader_parameter(pair[0] + "_rgh", load("res://assets/pbr/%s_rough.jpg" % pair[1]))

	var mi := MeshInstance3D.new()
	mi.name = "Terrain"
	mi.mesh = mesh
	mi.material_override = _terrain_mat
	mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	parent.add_child(mi)

	# Full 4096x4096m continent overview mesh with carved detail-patch hole (zero poke-through & zero overdraw!)
	_far_terrain_mat = ShaderMaterial.new()
	_far_terrain_mat.shader = load("res://shaders/continent_far.gdshader")
	var world_mi := MeshInstance3D.new()
	world_mi.name = "ContinentTerrain"
	world_mi.mesh = _build_terrain_mesh(sim, 80, 0.0, 0.0, 4096.0, Rect2(ox, oz, span, span))
	world_mi.material_override = _far_terrain_mat
	world_mi.position.y = -0.35
	world_mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	parent.add_child(world_mi)

	# Stylized translucent ocean plane at exact sea level (y = 0.0m)
	var water := MeshInstance3D.new()
	water.name = "OceanWater"
	var wmesh := PlaneMesh.new()
	wmesh.size = Vector2(4096.0, 4096.0)
	water.mesh = wmesh
	var wmat := ShaderMaterial.new()
	wmat.shader = load("res://shaders/water_stylized.gdshader")
	wmat.set_shader_parameter("u_water_nrm", load("res://assets/pbr/water_normal.png"))
	water.material_override = wmat
	water.position = Vector3(2048.0, 0.0, 2048.0)
	water.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	parent.add_child(water)
	return mi

func sync_resource_nodes(parent: Node3D, sim: DominionSimBridge) -> void:
	var np := sim.get_resource_nodes_packed()
	var n := np.size() / 6
	var seen := {}
	for i in range(n):
		var off := i * 6
		var rem: float = np[off + 4]
		var wx: float = np[off + 0]
		var wy: float = np[off + 1]
		var wz: float = np[off + 2]
		var kind := int(np[off + 3])
		var claimed := int(np[off + 5])
		if rem <= 0.0 and kind < 3:
			continue
		if claimed != 0 and kind == 3:
			continue
		if wy < 0.25:
			continue
		seen[i] = true
		if _res_node_map.has(i):
			continue
		var root := Node3D.new()
		root.position = Vector3(wx, wy, wz)
		if _iso_mode:
			var rname := "olive_tree"
			var rh := 11.2
			var rsh := 3.6
			match kind:
				0: rname = "lumber_camp"; rh = 11.5; rsh = 5.0
				1, 3: rname = "rock_outcrop"; rh = 8.8; rsh = 4.2
				_: rname = "stone_mine"; rh = 11.0; rsh = 5.2
			_spawn_iso_sprite(root, rname, Vector3.ZERO, rh, rsh, (i & 1) == 1, Color.WHITE, 460.0)
			parent.add_child(root)
			_res_node_map[i] = root
			continue
		var gpath := "res://assets/kaykit/nature/trees_A_large.gltf"
		var sc := 7.2
		match kind:
			0: gpath = "res://assets/kaykit/nature/trees_A_large.gltf"; sc = 7.4
			1: gpath = "res://assets/kaykit/props/resource_stone.gltf"; sc = 9.0
			2: gpath = "res://assets/kaykit/props/barrel.gltf"; sc = 8.2
			3: gpath = "res://assets/kaykit/buildings/wall_straight.gltf"; sc = 5.4
			_: gpath = "res://assets/kaykit/props/crate_A_big.gltf"; sc = 7.5
		_spawn_gltf(root, gpath, Vector3.ZERO, float(i) * 0.9, sc, false)
		if kind == 1 or kind == 3:
			_ensure_pbr_registry()
			for ch in root.find_children("*", "MeshInstance3D", true, false):
				var mi := ch as MeshInstance3D
				if mi.mesh != null and (mi.name.contains("stone") or mi.name.contains("wall")):
					mi.material_override = _pbr_reg["Stone_Dark"]
		# Grounded natural cluster + soft contact AO (replaces floating dev-marker torus rings!)
		root.add_child(make_ao_disc(1.05, 0.04, 0.44))
		if kind == 1 or kind == 3:
			_spawn_gltf(root, "res://assets/kaykit/nature/rock_single_B.gltf", Vector3(2.8, -0.15, 1.4), float(i) * 1.3, 5.2, false)
			_spawn_gltf(root, "res://assets/kaykit/nature/rock_single_C.gltf", Vector3(-2.4, -0.18, -1.6), float(i) * 2.1, 4.4, false)
		elif kind == 0:
			_spawn_gltf(root, "res://assets/kaykit/props/resource_lumber.gltf", Vector3(2.6, -0.08, 1.2), float(i) * 0.7, 5.4, false)
		else:
			_spawn_gltf(root, "res://assets/kaykit/props/crate_A_small.gltf", Vector3(2.2, -0.06, 1.1), float(i) * 1.1, 5.0, false)
		parent.add_child(root)
		_res_node_map[i] = root
	for k in _res_node_map.keys():
		if not seen.has(k):
			(_res_node_map[k] as Node3D).queue_free()
			_res_node_map.erase(k)

func set_territory_texture(tex: Texture2D) -> void:
	if _terrain_mat == null or tex == null:
		return
	_terrain_mat.set_shader_parameter("u_territory_border_tex", tex)
	_terrain_mat.set_shader_parameter("u_has_territory", 1.0)
	if _far_terrain_mat != null:
		_far_terrain_mat.set_shader_parameter("u_territory_border_tex", tex)
		_far_terrain_mat.set_shader_parameter("u_has_territory", 1.0)

func set_fow_texture(tex: Texture2D) -> void:
	if _terrain_mat == null or tex == null:
		return
	_terrain_mat.set_shader_parameter("u_fow_tex", tex)
	_terrain_mat.set_shader_parameter("u_has_fow", 1.0)
	if _far_terrain_mat != null:
		_far_terrain_mat.set_shader_parameter("u_fow_tex", tex)
		_far_terrain_mat.set_shader_parameter("u_has_fow", 1.0)

func build_fow_texture(fow: PackedByteArray, dim: int) -> ImageTexture:
	var n := dim * dim
	if fow.size() != n:
		return null
	var buf := PackedByteArray()
	buf.resize(n)
	for i in range(n):
		var v := fow[i]
		buf[i] = 255 if v >= 2 else (128 if v == 1 else 0)
	var img := Image.create_from_data(dim, dim, false, Image.FORMAT_R8, buf)
	return ImageTexture.create_from_image(img)

func build_smooth_border_texture(terr: PackedByteArray, dim: int = 512) -> ImageTexture:
	var n := dim * dim
	if terr.size() != n:
		return null
	# Find tight active bounding box to keep 2-pass separable blur blazing fast on CPU
	var min_x := dim; var max_x := -1
	var min_z := dim; var max_z := -1
	var present := [false, false, false, false, false]
	for z in range(dim):
		var row := z * dim
		for x in range(dim):
			var v := terr[row + x]
			if v > 0 and v <= 4:
				present[v] = true
				if x < min_x: min_x = x
				if x > max_x: max_x = x
				if z < min_z: min_z = z
				if z > max_z: max_z = z
	var rgba := PackedByteArray()
	rgba.resize(n * 4)
	if max_x < min_x:
		var empty_img := Image.create_from_data(dim, dim, false, Image.FORMAT_RGBA8, rgba)
		return ImageTexture.create_from_image(empty_img)

	var pad := 6
	min_x = maxi(min_x - pad, 0); max_x = mini(max_x + pad, dim - 1)
	min_z = maxi(min_z - pad, 0); max_z = mini(max_z + pad, dim - 1)
	var bw := max_x - min_x + 1
	var bh := max_z - min_z + 1
	var bsz := bw * bh

	var buf_a := PackedFloat32Array(); buf_a.resize(bsz)
	var buf_b := PackedFloat32Array(); buf_b.resize(bsz)
	var team_cols := [
		Color(0.0, 0.0, 0.0),
		Color(0.86, 0.16, 0.15), # P0 Crimson
		Color(0.16, 0.42, 0.88), # P1 Cobalt
		Color(0.18, 0.72, 0.30), # P2 Emerald
		Color(0.90, 0.70, 0.14), # P3 Gold
	]

	for p in range(1, 5):
		if not present[p]:
			continue
		for lz in range(bh):
			var src_row := (min_z + lz) * dim + min_x
			var dst_row := lz * bw
			for lx in range(bw):
				buf_a[dst_row + lx] = 1.0 if terr[src_row + lx] == p else 0.0
		# Two passes of separable radius-2 box blur -> silky smooth continuous field f in [0,1]
		for _pass in range(2):
			# Horizontal
			for lz in range(bh):
				var r := lz * bw
				for lx in range(bw):
					var sum := 0.0
					for k in range(-2, 3):
						sum += buf_a[r + clampi(lx + k, 0, bw - 1)]
					buf_b[r + lx] = sum * 0.2
			# Vertical
			for lz in range(bh):
				for lx in range(bw):
					var sum := 0.0
					for k in range(-2, 3):
						sum += buf_b[clampi(lz + k, 0, bh - 1) * bw + lx]
					buf_a[lz * bw + lx] = sum * 0.2
		var tc: Color = team_cols[p]
		var tr := int(round(tc.r * 255.0))
		var tg := int(round(tc.g * 255.0))
		var tb := int(round(tc.b * 255.0))
		for lz in range(bh):
			var dst_row := ((min_z + lz) * dim + min_x) * 4
			var src_row := lz * bw
			for lx in range(bw):
				var f := buf_a[src_row + lx]
				if f < 0.08:
					continue
				# Crisp anti-aliased inner-edge ribbon near f=0.62 (two adjacent nations draw parallel crisp lines!)
				var edge := clampf(1.0 - absf(f - 0.62) / 0.11, 0.0, 1.0)
				edge = edge * edge * (3.0 - 2.0 * edge)
				var inner := 0.0
				if f > 0.64 and f < 0.94:
					var ti := clampf((f - 0.64) / 0.10, 0.0, 1.0)
					var to := 1.0 - clampf((f - 0.78) / 0.16, 0.0, 1.0)
					inner = ti * to * 0.24
				var a := maxf(edge * 0.92, inner)
				var ab := int(round(clampf(a, 0.0, 1.0) * 255.0))
				var oi := dst_row + lx * 4
				if ab > rgba[oi + 3]:
					rgba[oi + 0] = tr
					rgba[oi + 1] = tg
					rgba[oi + 2] = tb
					rgba[oi + 3] = ab

	var img := Image.create_from_data(dim, dim, false, Image.FORMAT_RGBA8, rgba)
	return ImageTexture.create_from_image(img)

func _make_grass_tuft_mesh() -> ArrayMesh:
	# Subtle low meadow tuft matching Grass004 (no giant spiky low-poly triangles!)
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	var blade_count := 3
	for bi in range(blade_count):
		var ang := float(bi) * (TAU / float(blade_count)) + 0.18
		var off_x := cos(ang) * 0.16
		var off_z := sin(ang) * 0.16
		var dx := -sin(ang)
		var dz := cos(ang)
		var lean_x := cos(ang) * 0.24
		var lean_z := sin(ang) * 0.24
		var bw := 0.18
		var bh := 0.36 + float(bi % 3) * 0.09
		var v0 := Vector3(off_x - dx * bw, 0.0, off_z - dz * bw)
		var v1 := Vector3(off_x + dx * bw, 0.0, off_z + dz * bw)
		var v2 := Vector3(lean_x, bh, lean_z)
		st.set_normal(Vector3(0.0, 1.0, 0.0)); st.set_uv(Vector2(0.0, 1.0)); st.add_vertex(v0)
		st.set_normal(Vector3(0.0, 1.0, 0.0)); st.set_uv(Vector2(1.0, 1.0)); st.add_vertex(v1)
		st.set_normal(Vector3(0.0, 1.0, 0.0)); st.set_uv(Vector2(0.5, 0.0)); st.add_vertex(v2)
	return st.commit()

func _is_on_segment(p: Vector2, a: Vector2, b: Vector2, pad: float) -> bool:
	var pa := p - a
	var ba := b - a
	var h := clampf(pa.dot(ba) / maxf(ba.dot(ba), 0.0001), 0.0, 1.0)
	return (pa - ba * h).length() < pad

func _approx_slope_y(sim: DominionSimBridge, x: float, z: float) -> float:
	var h_l := sim.sample_height(x - 1.5, z)
	var h_r := sim.sample_height(x + 1.5, z)
	var h_d := sim.sample_height(x, z - 1.5)
	var h_u := sim.sample_height(x, z + 1.5)
	return Vector3(h_l - h_r, 3.0, h_d - h_u).normalized().y

func build_foliage(parent: Node3D, sim: DominionSimBridge, plaza_xz: Vector2, barracks_xz: Vector2, clash_xz: Vector2) -> void:
	var center := (plaza_xz + clash_xz) * 0.5
	var target_grass := 5200
	var grass_xforms: Array[Transform3D] = []
	var idx := 0
	var span := 260.0
	while grass_xforms.size() < target_grass and idx < 65000:
		var rx := center.x + (_hash01(idx * 3 + 1) - 0.5) * span
		var rz := center.y + (_hash01(idx * 3 + 2) - 0.5) * span
		var p2 := Vector2(rx, rz)
		idx += 1
		# Organic meadow patch clustering (soft open glades + dense lush grass banks)
		var patch_wave := sin(rx * 0.065) * cos(rz * 0.055) + sin((rx + rz) * 0.032) * 0.65
		if patch_wave < -0.18:
			continue
		if p2.distance_to(plaza_xz) < 16.5:
			continue
		if p2.distance_to(barracks_xz) < 10.5:
			continue
		if _is_on_segment(p2, plaza_xz, barracks_xz, 3.8):
			continue
		if _is_on_segment(p2, barracks_xz, clash_xz, 3.4):
			continue
		var hy := sim.sample_height(rx, rz)
		if hy < 4.5:
			continue
		if _approx_slope_y(sim, rx, rz) < 0.72:
			continue
		var sc := 0.75 + _hash01(idx * 5 + 7) * 0.85
		var yaw := _hash01(idx * 7 + 13) * TAU
		var b := Basis(Vector3.UP, yaw).scaled(Vector3(sc, sc * (0.85 + _hash01(idx * 11) * 0.45), sc))
		grass_xforms.append(Transform3D(b, Vector3(rx, hy - 0.04, rz)))

	var g_mm := MultiMesh.new()
	g_mm.transform_format = MultiMesh.TRANSFORM_3D
	g_mm.mesh = _make_grass_tuft_mesh()
	g_mm.instance_count = grass_xforms.size()
	for i in range(grass_xforms.size()):
		g_mm.set_instance_transform(i, grass_xforms[i])

	var g_mat := ShaderMaterial.new()
	g_mat.shader = load("res://shaders/grass_tuft.gdshader")
	var g_inst := MultiMeshInstance3D.new()
	g_inst.name = "GrassTufts"
	g_inst.multimesh = g_mm
	g_inst.material_override = g_mat
	g_inst.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	g_inst.visibility_range_end = 155.0
	parent.add_child(g_inst)

	# No floating circular flower confetti dots — clean realistic PBR meadow!
	print("FOLIAGE_BUILT plaza_h=%.2f clash_h=%.2f grass=%d flowers=0" % [
		sim.sample_height(plaza_xz.x, plaza_xz.y),
		sim.sample_height(clash_xz.x, clash_xz.y),
		grass_xforms.size(),
	])

func _make_branching_tree_meshes(species: int) -> Dictionary:
	# Species 0 = Olive/Oak (wide gnarly canopy), 1 = Maritime Pine (tall umbrella crown), 2 = Italian Cypress (tall slender spire)
	var st_wood := SurfaceTool.new(); st_wood.begin(Mesh.PRIMITIVE_TRIANGLES)
	var st_leaf := SurfaceTool.new(); st_leaf.begin(Mesh.PRIMITIVE_TRIANGLES)
	var add_cyl := func(p0: Vector3, p1: Vector3, r0: float, r1: float, segs: int):
		var dir := (p1 - p0)
		var ln := dir.length()
		if ln < 0.01: return
		var up := dir / ln
		var ref := Vector3.RIGHT if absf(up.x) < 0.8 else Vector3.FORWARD
		var t1 := up.cross(ref).normalized()
		var t2 := up.cross(t1).normalized()
		for i in range(segs):
			var a0 := TAU * float(i) / float(segs)
			var a1 := TAU * float(i + 1) / float(segs)
			var c0 := cos(a0); var s0 := sin(a0)
			var c1 := cos(a1); var s1 := sin(a1)
			var v00 := p0 + (t1 * c0 + t2 * s0) * r0
			var v10 := p0 + (t1 * c1 + t2 * s1) * r0
			var v01 := p1 + (t1 * c0 + t2 * s0) * r1
			var v11 := p1 + (t1 * c1 + t2 * s1) * r1
			var n0 := (t1 * c0 + t2 * s0).normalized()
			var n1 := (t1 * c1 + t2 * s1).normalized()
			st_wood.set_normal(n0); st_wood.set_uv(Vector2(float(i)/segs, 0.0)); st_wood.add_vertex(v00)
			st_wood.set_normal(n1); st_wood.set_uv(Vector2(float(i+1)/segs, 0.0)); st_wood.add_vertex(v10)
			st_wood.set_normal(n1); st_wood.set_uv(Vector2(float(i+1)/segs, 1.0)); st_wood.add_vertex(v11)
			st_wood.set_normal(n0); st_wood.set_uv(Vector2(float(i)/segs, 0.0)); st_wood.add_vertex(v00)
			st_wood.set_normal(n1); st_wood.set_uv(Vector2(float(i+1)/segs, 1.0)); st_wood.add_vertex(v11)
			st_wood.set_normal(n0); st_wood.set_uv(Vector2(float(i)/segs, 1.0)); st_wood.add_vertex(v01)

	var add_card := func(cpos: Vector3, yaw: float, pitch: float, cw: float, ch: float, crown_center: Vector3):
		var bs := Basis(Vector3.UP, yaw) * Basis(Vector3.RIGHT, pitch)
		var rx := bs * Vector3(cw * 0.5, 0.0, 0.0)
		var ry := bs * Vector3(0.0, ch * 0.5, 0.0)
		# Spherical canopy normals (SpeedTree trick) so clusters shade as lush 3D volumes!
		var p00 := cpos - rx - ry; var p10 := cpos + rx - ry
		var p01 := cpos - rx + ry; var p11 := cpos + rx + ry
		var n00 := (p00 - crown_center + Vector3(0.0, 0.8, 0.0)).normalized()
		var n10 := (p10 - crown_center + Vector3(0.0, 0.8, 0.0)).normalized()
		var n01 := (p01 - crown_center + Vector3(0.0, 0.8, 0.0)).normalized()
		var n11 := (p11 - crown_center + Vector3(0.0, 0.8, 0.0)).normalized()
		st_leaf.set_normal(n00); st_leaf.set_uv(Vector2(0, 1)); st_leaf.add_vertex(p00)
		st_leaf.set_normal(n10); st_leaf.set_uv(Vector2(1, 1)); st_leaf.add_vertex(p10)
		st_leaf.set_normal(n11); st_leaf.set_uv(Vector2(1, 0)); st_leaf.add_vertex(p11)
		st_leaf.set_normal(n00); st_leaf.set_uv(Vector2(0, 1)); st_leaf.add_vertex(p00)
		st_leaf.set_normal(n11); st_leaf.set_uv(Vector2(1, 0)); st_leaf.add_vertex(p11)
		st_leaf.set_normal(n01); st_leaf.set_uv(Vector2(0, 0)); st_leaf.add_vertex(p01)

	if species == 0: # Olive / Mediterranean Oak (broad rounded dense crown)
		var cc := Vector3(0.0, 5.1, 0.0)
		add_cyl.call(Vector3(0, -0.35, 0), Vector3(0.18, 2.7, 0.1), 0.62, 0.36, 7)
		var b_tips := [Vector3(2.1, 4.9, 0.6), Vector3(-2.0, 4.7, 1.2), Vector3(-0.6, 5.2, -2.0), Vector3(1.1, 5.7, -0.5)]
		for ti in range(b_tips.size()):
			var tp: Vector3 = b_tips[ti]
			add_cyl.call(Vector3(0.15, 2.5, 0.08), tp, 0.25, 0.10, 5)
			for ci in range(3):
				var yaw := float(ti * 3 + ci) * 1.05
				add_card.call(tp + Vector3(cos(yaw)*0.45, 0.25 + float(ci % 2)*0.45, sin(yaw)*0.45), yaw, -0.45 + float(ci)*0.45, 4.6, 4.2, cc)
		add_card.call(Vector3(0.0, 5.9, 0.0), 0.2, 1.05, 5.6, 5.2, cc)
		add_card.call(Vector3(0.0, 6.2, 0.0), 1.75, 1.15, 5.2, 4.8, cc)
		add_card.call(Vector3(0.0, 5.4, 0.0), 0.9, 0.15, 5.0, 4.2, cc)
	elif species == 1: # Tall Umbrella Maritime Pine (wide layered flat crown!)
		var cc := Vector3(0.0, 8.2, 0.0)
		add_cyl.call(Vector3(0, -0.35, 0), Vector3(0.28, 5.8, -0.15), 0.54, 0.30, 7)
		add_cyl.call(Vector3(0.28, 5.7, -0.15), Vector3(0.0, 8.3, 0.0), 0.30, 0.14, 6)
		for bi in range(6):
			var ba := TAU * float(bi) / 6.0 + 0.3
			var tip := Vector3(cos(ba)*2.7, 7.9 + float(bi % 2)*0.6, sin(ba)*2.7)
			add_cyl.call(Vector3(0.1, 6.2, -0.05), tip, 0.18, 0.08, 5)
			add_card.call(tip + Vector3(0.0, 0.35, 0.0), ba, 1.25, 5.2, 4.8, cc)
			add_card.call(tip + Vector3(0.0, 0.75, 0.0), ba + 0.9, -0.35, 4.6, 3.8, cc)
		add_card.call(Vector3(0.0, 9.0, 0.0), 0.4, 1.45, 6.2, 5.8, cc)
		add_card.call(Vector3(0.0, 8.6, 0.0), 1.9, 1.35, 5.6, 5.2, cc)
	else: # Slender Italian Cypress (dense overlapping vertical flame spire)
		var cc := Vector3(0.0, 5.6, 0.0)
		add_cyl.call(Vector3(0, -0.35, 0), Vector3(0.0, 9.4, 0.0), 0.40, 0.08, 6)
		for lv in range(5):
			var y := 2.6 + float(lv) * 1.55
			var sz := lerpf(3.4, 1.65, float(lv) / 4.5)
			for ci in range(3):
				add_card.call(Vector3(0.0, y, 0.0), float(lv)*0.8 + float(ci)*(TAU/3.0), -0.08, sz, sz * 1.38, cc)
	return {"wood": st_wood.commit(), "leaf": st_leaf.commit()}

func build_nature_and_courtyard(parent: Node3D, sim: DominionSimBridge, plaza_xz: Vector2, barracks_xz: Vector2, clash_xz: Vector2) -> void:
	var nat_root := Node3D.new()
	nat_root.name = "NatureAndProps"
	parent.add_child(nat_root)

	var rock_paths := [
		"res://assets/kaykit/nature/rock_single_A.gltf",
		"res://assets/kaykit/nature/rock_single_B.gltf",
		"res://assets/kaykit/nature/rock_single_C.gltf",
		"res://assets/kaykit/nature/rock_single_D.gltf",
	]
	var rock_mat := StandardMaterial3D.new()
	rock_mat.albedo_texture = load("res://assets/pbr/rock_albedo.jpg")
	rock_mat.normal_enabled = true
	rock_mat.normal_texture = load("res://assets/pbr/rock_normal.jpg")
	rock_mat.roughness_texture = load("res://assets/pbr/rock_rough.jpg")
	rock_mat.uv1_scale = Vector3(2.0, 2.0, 2.0)

	var bark_mat := StandardMaterial3D.new()
	bark_mat.albedo_texture = load("res://assets/pbr/bark_albedo.jpg")
	bark_mat.normal_enabled = true
	bark_mat.normal_texture = load("res://assets/pbr/bark_normal.jpg")
	bark_mat.roughness_texture = load("res://assets/pbr/bark_rough.jpg")
	bark_mat.uv1_scale = Vector3(2.0, 3.0, 2.0)

	var leaf_shader := load("res://shaders/foliage_real.gdshader") as Shader
	var leaf_mats: Array[ShaderMaterial] = []
	for spec in [
		["leaf_cluster_olive", Vector3(0.92, 0.96, 0.82)],
		["leaf_cluster_pine", Vector3(0.88, 0.96, 0.82)],
		["leaf_cluster_cypress", Vector3(0.82, 0.92, 0.80)],
	]:
		var lm := ShaderMaterial.new()
		lm.shader = leaf_shader
		lm.set_shader_parameter("u_leaf_tex", load("res://assets/pbr/%s.png" % spec[0]))
		lm.set_shader_parameter("u_tint", spec[1])
		leaf_mats.append(lm)

	# Collect clustered Mediterranean forest groves (3 real branching alpha-card species, ZERO cones!)
	var sp_xforms: Array = [[], [], []]
	var center := (plaza_xz + clash_xz) * 0.5
	var placed := 0
	for gi in range(44):
		var g_ang := _hash01(gi * 19 + 11) * TAU
		var g_rad := 42.0 + _hash01(gi * 23 + 17) * 98.0
		var gx := center.x + cos(g_ang) * g_rad
		var gz := center.y + sin(g_ang) * g_rad
		var gp := Vector2(gx, gz)
		if gp.distance_to(plaza_xz) < 33.0 or gp.distance_to(barracks_xz) < 23.0 or gp.distance_to(clash_xz) < 40.0:
			continue
		if _is_on_segment(gp, plaza_xz, clash_xz, 13.0):
			continue
		var gh := sim.sample_height(gx, gz)
		if gh < 4.0 or _approx_slope_y(sim, gx, gz) < 0.68:
			continue
		var group_n := 3 + int(_hash01(gi * 31 + 3) * 4.0)
		for ti in range(group_n):
			var ta := _hash01((gi * 17 + ti) * 7 + 5) * TAU
			var tr := _hash01((gi * 13 + ti) * 11 + 9) * 9.5
			var rx := gx + cos(ta) * tr
			var rz := gz + sin(ta) * tr
			var hy := sim.sample_height(rx, rz)
			if hy < 3.4:
				continue
			var sp_i := (gi + ti) % 3
			var sc := 1.05 + _hash01((gi * 7 + ti) * 13 + 37) * 0.65
			var b := Basis(Vector3.UP, _hash01((gi + ti) * 5 + 3) * TAU)
			b = b.rotated(Vector3.RIGHT, (_hash01(gi * 29 + ti) - 0.5) * 0.12)
			b = b.scaled(Vector3.ONE * sc)
			(sp_xforms[sp_i] as Array).append(Transform3D(b, Vector3(rx, hy - 0.15, rz)))
			placed += 1
		var rp_g: String = rock_paths[gi % rock_paths.size()]
		var rn := _spawn_gltf(nat_root, rp_g, Vector3(gx + 3.2, gh - 0.12, gz - 2.4), float(gi) * 1.1, 5.2 + _hash01(gi * 41) * 3.4, false)
		if rn != null:
			for c in rn.find_children("*", "MeshInstance3D", true, false):
				(c as MeshInstance3D).material_override = rock_mat
		if placed >= 135:
			break

	# Also tuck 6 iconic Italian Cypresses right beside Rome's plaza!
	for cp in [[-22.0, -17.0], [-25.0, 12.0], [-14.0, 24.0], [2.0, -25.0], [25.0, -24.0], [28.0, 22.0]]:
		var wx: float = plaza_xz.x + float(cp[0])
		var wz: float = plaza_xz.y + float(cp[1])
		var b := Basis(Vector3.UP, _hash01(int(wx + wz)) * TAU).scaled(Vector3.ONE * 1.28)
		(sp_xforms[2] as Array).append(Transform3D(b, Vector3(wx, sim.sample_height(wx, wz) - 0.12, wz)))

	# Diverse hand-painted 2.5D Mediterranean forest belts (pine/olive/cypress/scrub) + Clash/Hillside framing!
	if _iso_mode:
		var sp_names := ["olive_tree", "pine_single", "cypress_pair"]
		var sp_heights := [11.8, 15.0, 15.2]
		var tints := [
			Color(1.0, 0.99, 0.95),
			Color(0.95, 0.98, 0.93),
			Color(1.02, 0.97, 0.90),
			Color(0.92, 0.95, 0.92),
		]
		for sp_i in range(3):
			var list: Array = sp_xforms[sp_i]
			for ti in range(list.size()):
				var t3: Transform3D = list[ti]
				var h: float = sp_heights[sp_i] + (_hash01(ti * 17 + sp_i * 7) - 0.5) * 3.6
				var tn: Color = tints[(ti + sp_i) % tints.size()]
				_spawn_iso_sprite(nat_root, sp_names[sp_i], t3.origin, h, 3.0, (ti & 1) == 1, tn, 480.0)
				if ti % 3 == 0:
					var bpos := t3.origin + Vector3((_hash01(ti * 11) - 0.5) * 8.0, 0.0, (_hash01(ti * 13) - 0.5) * 7.0)
					bpos.y = sim.sample_height(bpos.x, bpos.z)
					if bpos.y > 3.0:
						_spawn_iso_sprite(nat_root, "med_scrub_bush", bpos, 3.4 + _hash01(ti * 5) * 1.6, 0.0, (ti & 2) == 0, tn, 220.0)
		# Dense framing groves around Rome's eastern/northern rim + clash valley edges (kills empty green carpet!)
		var frame_anchors := [
			[plaza_xz + Vector2(46.0, -34.0), 6],
			[plaza_xz + Vector2(58.0, -14.0), 5],
			[plaza_xz + Vector2(-46.0, -28.0), 6],
			[plaza_xz + Vector2(-42.0, 32.0), 5],
			[plaza_xz + Vector2(22.0, 44.0), 5],
			[clash_xz + Vector2(-34.0, -28.0), 6],
			[clash_xz + Vector2(36.0, -24.0), 6],
			[clash_xz + Vector2(44.0, 42.0), 5],
			[clash_xz + Vector2(-38.0, 44.0), 5],
			[plaza_xz + Vector2(14.0, -56.0), 6],
			[plaza_xz + Vector2(48.0, -58.0), 6],
			[plaza_xz + Vector2(78.0, -34.0), 6],
			[plaza_xz + Vector2(-68.0, 6.0), 5],
			[plaza_xz + Vector2(-58.0, 48.0), 5],
			[plaza_xz + Vector2(64.0, 32.0), 5],
		]
		for fi in range(frame_anchors.size()):
			var fc: Vector2 = frame_anchors[fi][0]
			var fn: int = int(frame_anchors[fi][1])
			for ti in range(fn):
				var a := _hash01(fi * 37 + ti * 13 + 3) * TAU
				var r := 3.0 + _hash01(fi * 41 + ti * 17 + 7) * 12.0
				var fx := fc.x + cos(a) * r
				var fz := fc.y + sin(a) * r
				var fp2 := Vector2(fx, fz)
				if fp2.distance_to(plaza_xz) < 34.0 or fp2.distance_to(clash_xz) < 28.0:
					continue
				var fh := sim.sample_height(fx, fz)
				if fh < 3.6:
					continue
				var si := (fi + ti) % 3
				var tn: Color = tints[(fi + ti) % tints.size()]
				_spawn_iso_sprite(nat_root, sp_names[si], Vector3(fx, fh - 0.12, fz), sp_heights[si] + (_hash01(fi * 7 + ti) - 0.5) * 3.0, 2.8, ((fi + ti) & 1) == 1, tn, 440.0)
				if ti % 2 == 0:
					var bx := fx + (_hash01(fi * 19 + ti) - 0.5) * 6.5
					var bz := fz + (_hash01(fi * 23 + ti) - 0.5) * 6.5
					var bh := sim.sample_height(bx, bz)
					if bh > 3.2:
						_spawn_iso_sprite(nat_root, "med_scrub_bush", Vector3(bx, bh, bz), 3.6, 0.0, (ti & 1) == 0, tn, 220.0)
		# Harbor dock anchored right on the wet-sand waterline + triremes floating in true deep water!
		var best_dock := Vector3.ZERO
		var best_d := 1e9
		for si in range(96):
			var ang := float(si) * (TAU / 96.0)
			for rad_step in range(10, 36):
				var rr := float(rad_step) * 6.0
				var tx := plaza_xz.x + cos(ang) * rr
				var tz := plaza_xz.y + sin(ang) * rr
				var h_shore := sim.sample_height(tx, tz)
				if h_shore > -0.15 and h_shore < 0.55 and tz < plaza_xz.y + 8.0:
					var dd := Vector2(tx, tz).distance_to(plaza_xz)
					if dd < best_d:
						best_d = dd
						best_dock = Vector3(tx, -0.08, tz)
		if best_d < 1e8:
			if _terrain_mat != null:
				_terrain_mat.set_shader_parameter("u_harbor_pos", Vector2(best_dock.x, best_dock.z))
			if _water_ripple_mat == null:
				_water_ripple_mat = ShaderMaterial.new()
				_water_ripple_mat.shader = load("res://shaders/water_ripple.gdshader")
			if _iso_shadow_plane == null:
				_iso_shadow_plane = PlaneMesh.new()
				_iso_shadow_plane.size = Vector2(1.0, 1.0)
			_spawn_iso_sprite(nat_root, "dock_roman", best_dock, 16.0, 5.8)
			var dr := MeshInstance3D.new()
			dr.mesh = _iso_shadow_plane; dr.scale = Vector3(22.0, 1.0, 17.0)
			dr.material_override = _water_ripple_mat; dr.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
			dr.position = Vector3(best_dock.x, 0.08, best_dock.z)
			nat_root.add_child(dr)
			var sea_dir := (Vector2(best_dock.x, best_dock.z) - plaza_xz).normalized()
			var perp := Vector2(-sea_dir.y, sea_dir.x)
			for ship_cfg in [[18.0, -10.0, 14.5, false, Color.WHITE], [24.0, 14.0, 11.8, true, Color(0.95, 0.97, 1.0)]]:
				var sp2 := Vector2(best_dock.x, best_dock.z) + sea_dir * float(ship_cfg[0]) + perp * float(ship_cfg[1])
				if sim.sample_height(sp2.x, sp2.y) < -0.3:
					_spawn_iso_sprite(nat_root, "trireme_moored", Vector3(sp2.x, 0.05, sp2.y), float(ship_cfg[2]), 0.0, bool(ship_cfg[3]), ship_cfg[4])
					var sr := MeshInstance3D.new()
					sr.mesh = _iso_shadow_plane; sr.scale = Vector3(17.0, 1.0, 13.0)
					sr.material_override = _water_ripple_mat; sr.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
					sr.position = Vector3(sp2.x, 0.08, sp2.y)
					nat_root.add_child(sr)
			# 5 subtle soaring white sea-gull V-silhouettes circling gently over harbor & coast
			var gull_mesh := BoxMesh.new()
			gull_mesh.size = Vector3(1.15, 0.08, 0.24)
			var gull_mat := StandardMaterial3D.new()
			gull_mat.albedo_color = Color(0.98, 0.97, 0.94)
			gull_mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
			for gi in range(5):
				var gr := Node3D.new()
				var wl := MeshInstance3D.new()
				wl.mesh = gull_mesh; wl.material_override = gull_mat
				wl.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
				wl.position = Vector3(-0.48, 0.0, 0.0); wl.rotation = Vector3(0.0, 0.26, 0.18)
				var wr := MeshInstance3D.new()
				wr.mesh = gull_mesh; wr.material_override = gull_mat
				wr.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
				wr.position = Vector3(0.48, 0.0, 0.0); wr.rotation = Vector3(0.0, -0.26, -0.18)
				gr.add_child(wl); gr.add_child(wr)
				var g_ang := float(gi) * (TAU / 5.0)
				var g_rad := 14.0 + float(gi % 3) * 8.5
				var g_h := 13.5 + float(gi) * 2.2
				var g_cen := Vector2(best_dock.x, best_dock.z) + sea_dir * 6.0
				gr.position = Vector3(g_cen.x + cos(g_ang) * g_rad, g_h, g_cen.y + sin(g_ang) * g_rad)
				nat_root.add_child(gr)
				_harbor_gulls.append({"node": gr, "wl": wl, "wr": wr, "center": g_cen, "rad": g_rad, "h": g_h, "ang": g_ang, "spd": 0.22 + float(gi) * 0.04, "phase": float(gi) * 1.4})
	else:
		for sp_i in range(3):
			var list: Array = sp_xforms[sp_i]
			if list.is_empty():
				continue
			var tm := _make_branching_tree_meshes(sp_i)
			for part in [["wood", bark_mat, true], ["leaf", leaf_mats[sp_i], true]]:
				var mm := MultiMesh.new()
				mm.transform_format = MultiMesh.TRANSFORM_3D
				mm.mesh = tm[part[0]]
				mm.instance_count = list.size()
				for i in range(list.size()):
					mm.set_instance_transform(i, list[i])
				var mmi := MultiMeshInstance3D.new()
				mmi.name = "RealTree_%d_%s" % [sp_i, part[0]]
				mmi.multimesh = mm
				mmi.material_override = part[1]
				mmi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_ON
				nat_root.add_child(mmi)

	# Real sculpted golden wheat farm plot (or hand-painted 2.5D Roman farmstead in --iso-proof!)
	var farm_soil := _make_triplanar_pbr("dirt", Color(0.92, 0.78, 0.58), 0.38, 0.95, 0.0, 1.10)
	for fp in [[-28.0, -6.0], [-28.0, 8.0]]:
		var fwx: float = plaza_xz.x + float(fp[0])
		var fwz: float = plaza_xz.y + float(fp[1])
		var fhy := sim.sample_height(fwx, fwz)
		if _iso_mode:
			_spawn_iso_sprite(nat_root, "farmstead_wheat", Vector3(fwx, fhy, fwz), 13.5, 6.2, float(fp[1]) > 0.0)
			continue
		var bed := MeshInstance3D.new()
		var bm := BoxMesh.new(); bm.size = Vector3(16.2, 0.28, 11.8)
		bed.mesh = bm; bed.material_override = farm_soil
		bed.position = Vector3(fwx, fhy + 0.02, fwz)
		bed.rotation.y = 0.12
		bed.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		nat_root.add_child(bed)
		var fn := _spawn_gltf(nat_root, "res://assets/real_models/farm_s2.glb", Vector3(fwx, fhy + 0.18, fwz), 0.12, 10.5, false)
		if fn != null:
			fn.scale = Vector3(10.5, 24.0, 10.5)
			apply_real_pbr_materials(fn, 0)

	# Sculpted coastal boulder outcrops with real PBR rock material!
	var apply_rock_mat := func(node: Node3D):
		if node != null:
			for c in node.find_children("*", "MeshInstance3D", true, false):
				(c as MeshInstance3D).material_override = rock_mat
	var outcrops_placed := 0
	for si in range(240):
		var ang := _hash01(si * 43 + 701) * TAU
		var rad := 70.0 + _hash01(si * 47 + 719) * 195.0
		var rx := center.x + cos(ang) * rad
		var rz := center.y + sin(ang) * rad
		var hy := sim.sample_height(rx, rz)
		if hy < -0.35 or hy > 2.6:
			continue
		if _iso_mode:
			var in_water := hy < 0.35
			_spawn_iso_sprite(nat_root, "rock_outcrop", Vector3(rx, hy - 0.15, rz), 7.5 + _hash01(si * 53) * 4.5, 0.0 if in_water else 3.8, (si & 1) == 1, Color(0.96, 0.94, 0.90), 420.0)
			if in_water and _water_ripple_mat != null and _iso_shadow_plane != null:
				var rr := MeshInstance3D.new()
				rr.mesh = _iso_shadow_plane; rr.scale = Vector3(11.5, 1.0, 9.0)
				rr.material_override = _water_ripple_mat; rr.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
				rr.position = Vector3(rx, 0.08, rz)
				nat_root.add_child(rr)
			outcrops_placed += 1
			if outcrops_placed >= 10:
				break
			continue
		var rp: String = rock_paths[si % rock_paths.size()]
		var sc := 10.5 + _hash01(si * 53) * 8.0
		apply_rock_mat.call(_spawn_gltf(nat_root, rp, Vector3(rx, hy - 0.35, rz), _hash01(si * 59) * TAU, sc, false))
		if outcrops_placed % 2 == 0:
			var rp2: String = rock_paths[(si + 2) % rock_paths.size()]
			apply_rock_mat.call(_spawn_gltf(nat_root, rp2, Vector3(rx + 6.5, sim.sample_height(rx + 6.5, rz + 3.0) - 0.30, rz + 3.0), _hash01(si * 67) * TAU, sc * 0.62, false))
			var rp3: String = rock_paths[(si + 1) % rock_paths.size()]
			apply_rock_mat.call(_spawn_gltf(nat_root, rp3, Vector3(rx - 5.2, sim.sample_height(rx - 5.2, rz + 4.5) - 0.28, rz + 4.5), _hash01(si * 73) * TAU, sc * 0.48, false))
		outcrops_placed += 1
		if outcrops_placed >= 10:
			break
	for i in range(60):
		var ang := _hash01(i * 23 + 401) * TAU
		var rad := 26.0 + _hash01(i * 17 + 419) * 150.0
		var rx := center.x + cos(ang) * rad
		var rz := center.y + sin(ang) * rad
		var p2 := Vector2(rx, rz)
		if p2.distance_to(plaza_xz) < 24.0 or p2.distance_to(clash_xz) < 28.0:
			continue
		var hy := sim.sample_height(rx, rz)
		if hy < -0.2:
			continue
		if _iso_mode:
			if i % 3 == 0:
				var in_w2 := hy < 0.35
				_spawn_iso_sprite(nat_root, "rock_outcrop", Vector3(rx, hy - 0.10, rz), 5.2 + _hash01(i * 31) * 3.2, 0.0 if in_w2 else 2.4, (i & 1) == 0, Color(0.95, 0.94, 0.89), 340.0)
				if in_w2 and _water_ripple_mat != null and _iso_shadow_plane != null:
					var rr2 := MeshInstance3D.new()
					rr2.mesh = _iso_shadow_plane; rr2.scale = Vector3(8.5, 1.0, 6.8)
					rr2.material_override = _water_ripple_mat; rr2.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
					rr2.position = Vector3(rx, 0.08, rz)
					nat_root.add_child(rr2)
			continue
		var rp: String = rock_paths[i % rock_paths.size()]
		var sc := (7.0 + _hash01(i * 31) * 5.8) if hy < 5.5 else (4.2 + _hash01(i * 31 + 433) * 3.6)
		apply_rock_mat.call(_spawn_gltf(nat_root, rp, Vector3(rx, hy - 0.14, rz), _hash01(i * 3 + 449) * TAU, sc, false))

	# Rome village courtyard dressing — ALL non-chibi Quaternius GLBs + World-Triplanar PBR!
	var village_items := [
		["res://assets/real_models/house_s2.glb", -17.5, -13.5, 0.42, 7.8, 1.0],
		["res://assets/real_models/house_s2.glb", -19.5, 6.0, 1.35, 7.4, 1.0],
		["res://assets/real_models/house_s2.glb", -6.0, 18.5, 2.85, 7.2, 0.9],
		["res://assets/real_models/market_s2.glb", 13.0, -17.0, -0.35, 6.8, 1.2],
		["res://assets/real_models/tower_bell.glb", -15.5, -26.5, 0.15, 3.3, 0.7],
		["res://assets/real_models/blacksmith.glb", 15.0, 22.0, 2.15, 3.1, 1.0],
		["res://assets/real_models/library_s2.glb", 32.5, -17.5, -0.25, 4.2, 1.15],
		["res://assets/kaykit/props/tent.gltf", 39.0, 11.5, -0.9, 6.2, 0.45],
		["res://assets/kaykit/props/barrel.gltf", 8.5, -8.5, 0.2, 5.0, 0.18],
		["res://assets/kaykit/props/crate_A_big.gltf", 9.2, -10.0, 0.6, 5.0, 0.22],
		["res://assets/kaykit/props/resource_lumber.gltf", -11.5, 12.0, 0.75, 5.6, 0.42],
		["res://assets/kaykit/props/resource_stone.gltf", -12.5, -6.0, 1.5, 5.8, 0.36],
		["res://assets/kaykit/props/sack.gltf", 15.0, -12.5, 0.5, 5.2, 0.22],
		["res://assets/kaykit/props/wheelbarrow.gltf", 6.2, 13.5, 1.9, 5.4, 0.28],
		["res://assets/kaykit/props/flag_red.gltf", 8.0, 4.5, 0.25, 10.5, 0.18],
		["res://assets/kaykit/props/flag_red.gltf", -8.0, 4.5, -0.25, 10.5, 0.18],
		["res://assets/kaykit/props/flag_red.gltf", 24.0, 7.2, 0.0, 10.0, 0.18],
		["res://assets/kaykit/props/flag_red.gltf", 33.5, 7.2, 0.0, 10.0, 0.18],
	]
	for item in village_items:
		var wx: float = plaza_xz.x + float(item[1])
		var wz: float = plaza_xz.y + float(item[2])
		var hy := sim.sample_height(wx, wz)
		var sc: float = float(item[4])
		var bpath := String(item[0])
		if _iso_mode:
			if bpath.contains("house_s2"):
				var hsp := _spawn_iso_sprite(nat_root, "house", Vector3(wx, hy, wz), 11.5, 4.8, wx < plaza_xz.x - 10.0)
				if hsp != null:
					_iso_courtyard_houses.append(hsp)
				continue
			elif bpath.contains("market_s2"):
				_spawn_iso_sprite(nat_root, "market", Vector3(wx, hy, wz), 12.2, 6.2)
				continue
			elif bpath.contains("tower_bell"):
				_iso_courtyard_tower = _spawn_iso_sprite(nat_root, "tower", Vector3(wx, hy, wz), 21.0, 4.2)
				continue
			elif bpath.contains("blacksmith"):
				_spawn_iso_sprite(nat_root, "blacksmith", Vector3(wx, hy, wz), 13.8, 6.2)
				continue
			elif bpath.contains("library_s2"):
				_iso_courtyard_temple = _spawn_iso_sprite(nat_root, "temple_roman", Vector3(wx, hy, wz), 16.5, 7.2)
				continue
			else:
				# Skip leftover 3D KayKit flags/tents/barrels so 2.5D art stays 100% cohesive!
				continue
		var is_real := bpath.contains("/real_models/")
		var is_bldg := is_real or bpath.contains("/buildings/")
		var n := _spawn_gltf(nat_root, bpath, Vector3(wx, hy - 0.04, wz), float(item[3]), sc, is_bldg)
		if n != null and is_real:
			apply_real_pbr_materials(n, 0)
		if n != null and float(item[5]) > 0.0 and is_bldg:
			n.add_child(make_ao_disc(float(item[5]), 0.02, 0.44))

	if _iso_mode:
		# Flush fortified Roman stone gatehouse + twin flanking curtain wall wings (limestone-matched tint)
		var gx := plaza_xz.x + 21.5
		var gz := plaza_xz.y - 6.5
		_iso_courtyard_gate = _spawn_iso_sprite(nat_root, "roman_wall_gate", Vector3(gx, sim.sample_height(gx, gz), gz), 14.2, 5.2)
		for woff in [Vector2(16.6, -9.8), Vector2(26.4, -3.2)]:
			var wx_w: float = plaza_xz.x + woff.x
			var wz_w: float = plaza_xz.y + woff.y
			var wsp := _spawn_iso_sprite(nat_root, "roman_wall_seg", Vector3(wx_w, sim.sample_height(wx_w, wz_w), wz_w), 11.8, 3.6, true, Color(0.88, 0.90, 0.94))
			if wsp != null:
				_iso_courtyard_walls.append(wsp)
	else:
		# Small banner posts flanking the clash meadow approach for legacy 3D mode
		for side_v in [-1.0, 1.0]:
			var side: float = side_v
			var fx: float = clash_xz.x + side * 34.0
			var fz: float = clash_xz.y - 16.0
			var col := "red" if side < 0.0 else "blue"
			_spawn_gltf(nat_root, "res://assets/kaykit/props/flag_%s.gltf" % col, Vector3(fx, sim.sample_height(fx, fz), fz), 0.0 if side < 0.0 else PI, 11.0, true)

	# Town courtyard trees already added as real branching Italian Cypresses above!

func get_building_scene_path(type_id: int, _owner_id: int) -> String:
	var bname := "house_s2"
	match type_id:
		0: bname = "senate_w1"
		1: bname = "windmill"
		2, 16: bname = "lumber_sawmill"
		3, 17: bname = "mine_f2"
		5: bname = "market_s2"
		6, 18: bname = "library_s2"
		7: bname = "barracks_s2"
		8: bname = "blacksmith"
		10: bname = "tower_s2"
		12, 13: bname = "town_center_s3"
		14: bname = "dock_f1"
		15: bname = "farm_s2"
	return "res://assets/real_models/%s.glb" % bname

func build_sim_building(parent: Node3D, type_id: int, owner_id: int, pos: Vector3) -> Dictionary:
	var sc := 7.8
	var ao_r := 0.95
	var hp_y := 11.5
	match type_id:
		0: sc = 12.2; ao_r = 1.65; hp_y = 20.0
		1: sc = 2.9; ao_r = 1.25; hp_y = 15.5
		2, 16: sc = 3.0; ao_r = 1.25; hp_y = 10.5
		3, 17: sc = 7.8; ao_r = 1.25; hp_y = 8.5
		5: sc = 7.6; ao_r = 1.30; hp_y = 8.0
		6, 18: sc = 4.5; ao_r = 1.25; hp_y = 19.5
		7: sc = 8.6; ao_r = 1.45; hp_y = 14.0
		8: sc = 3.2; ao_r = 1.25; hp_y = 11.5
		10: sc = 9.6; ao_r = 0.95; hp_y = 15.0
		12, 13: sc = 10.2; ao_r = 1.60; hp_y = 16.0
		14: sc = 9.0; ao_r = 1.25; hp_y = 8.0
		15: sc = 10.8; ao_r = 1.20; hp_y = 5.0

	var root := Node3D.new()
	root.position = Vector3(pos.x, pos.y - 0.05, pos.z)
	parent.add_child(root)

	var mesh_node: Node3D = null
	if _iso_mode:
		var sname := "house"
		var sh := 11.5
		var sr := 4.8
		match type_id:
			0: sname = "citadel"; sh = 23.0; sr = 11.2
			1: sname = "farmstead_wheat"; sh = 13.2; sr = 6.0
			2, 16: sname = "lumber_camp"; sh = 12.5; sr = 5.6
			3, 17: sname = "stone_mine"; sh = 12.8; sr = 5.8
			5: sname = "market"; sh = 12.8; sr = 6.5
			6, 18: sname = "temple_roman"; sh = 16.5; sr = 7.4
			7: sname = "barracks"; sh = 16.0; sr = 8.2
			8: sname = "blacksmith"; sh = 13.8; sr = 6.2
			10: sname = "tower"; sh = 19.5; sr = 4.0
			12, 13: sname = "citadel"; sh = 22.0; sr = 10.6
			14: sname = "dock_roman"; sh = 16.0; sr = 7.0
			15: sname = "farmstead_wheat"; sh = 13.2; sr = 6.0
		mesh_node = _spawn_iso_sprite(root, sname, Vector3.ZERO, sh, sr)
	else:
		var path := get_building_scene_path(type_id, owner_id)
		mesh_node = _spawn_gltf(root, path, Vector3.ZERO, 0.25 if type_id == 0 else 0.0, sc, true)
		if mesh_node != null:
			apply_real_pbr_materials(mesh_node, owner_id, type_id == 0)
			mesh_node.add_child(make_ao_disc(ao_r, 0.02, 0.48))

	var hp_mat := ShaderMaterial.new()
	hp_mat.shader = _hp_shader
	hp_mat.set_shader_parameter("u_hp", 1.0)
	var team_cols := [Color(0.86, 0.22, 0.20), Color(0.24, 0.48, 0.92), Color(0.24, 0.72, 0.34), Color(0.92, 0.74, 0.22)]
	hp_mat.set_shader_parameter("u_fill_color", team_cols[clampi(owner_id, 0, 3)])
	var hp_bar := MeshInstance3D.new()
	hp_bar.mesh = _hp_quad
	hp_bar.material_override = hp_mat
	hp_bar.position = Vector3(0.0, hp_y, 0.0)
	hp_bar.visible = false
	hp_bar.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	root.add_child(hp_bar)

	return {"root": root, "mesh": mesh_node, "hp_bar": hp_bar, "hp_mat": hp_mat, "base_scale": 1.0 if _iso_mode else sc, "aged_level": 0}

func _swap_iso_tex(s3: Sprite3D, sprite_name: String, target_h: float) -> bool:
	if not _iso_tex_cache.has(sprite_name):
		var p := "res://assets/iso_sprites/%s.png" % sprite_name
		_iso_tex_cache[sprite_name] = load(p) if ResourceLoader.exists(p) else null
	var tex: Texture2D = _iso_tex_cache[sprite_name]
	if tex == null:
		return false
	s3.texture = tex
	s3.pixel_size = target_h / maxf(float(tex.get_height()), 1.0)
	s3.offset = Vector2(0.0, float(tex.get_height()) * 0.42)
	return true

func upgrade_building_sprite(entry: Dictionary, type_id: int, target_age: int = 1) -> void:
	var want_lvl := clampi(target_age, 0, 2)
	if not _iso_mode or want_lvl <= int(entry.get("aged_level", 0)):
		return
	var sp = entry.get("mesh", null)
	if not (sp is Sprite3D):
		return
	var ok := false
	if want_lvl >= 2:
		if type_id == 0:
			ok = _swap_iso_tex(sp as Sprite3D, "age3_citadel", 27.2)
		elif type_id == 7:
			ok = _swap_iso_tex(sp as Sprite3D, "age3_barracks", 18.0)
		elif type_id == 4:
			ok = _swap_iso_tex(sp as Sprite3D, "age3_house", 12.6)
		elif type_id == 10:
			ok = _swap_iso_tex(sp as Sprite3D, "age3_tower", 19.0)
	else:
		if type_id == 0:
			ok = _swap_iso_tex(sp as Sprite3D, "medieval_citadel", 25.5)
		elif type_id == 7:
			ok = _swap_iso_tex(sp as Sprite3D, "medieval_barracks", 17.2)
		elif type_id == 4:
			ok = _swap_iso_tex(sp as Sprite3D, "medieval_house", 12.2)
	if ok:
		entry["aged_level"] = want_lvl

func upgrade_courtyard_age(target_age: int) -> void:
	var want_age := clampi(target_age, 0, 2)
	if not _iso_mode or want_age <= _courtyard_age:
		return
	var house_sp_name := "age3_house" if want_age >= 2 else "medieval_house"
	var house_h := 12.6 if want_age >= 2 else 12.4
	for hsp in _iso_courtyard_houses:
		if is_instance_valid(hsp):
			_swap_iso_tex(hsp, house_sp_name, house_h)
	if want_age >= 2:
		if is_instance_valid(_iso_courtyard_tower):
			_swap_iso_tex(_iso_courtyard_tower, "age3_tower", 21.5)
		if is_instance_valid(_iso_courtyard_gate):
			_swap_iso_tex(_iso_courtyard_gate, "age3_gate", 14.8)
		for wsp in _iso_courtyard_walls:
			if is_instance_valid(wsp):
				wsp.modulate = Color(1.0, 0.97, 0.92)
		if is_instance_valid(_iso_courtyard_temple):
			_iso_courtyard_temple.modulate = Color(0.95, 0.91, 0.84)
	_courtyard_age = want_age

func step_ambient(delta: float) -> void:
	for g in _harbor_gulls:
		var gr: Node3D = g["node"]
		var ang: float = float(g["ang"]) + float(g["spd"]) * delta
		g["ang"] = ang
		var cen: Vector2 = g["center"]
		var rad: float = float(g["rad"])
		var ph: float = float(g["phase"]) + ang * 9.0
		gr.position = Vector3(cen.x + cos(ang) * rad, float(g["h"]) + sin(ph * 0.4) * 0.65, cen.y + sin(ang) * rad)
		gr.rotation.y = -ang
		var flap := sin(ph) * 0.32
		(g["wl"] as MeshInstance3D).rotation.z = 0.14 + flap
		(g["wr"] as MeshInstance3D).rotation.z = -0.14 - flap
