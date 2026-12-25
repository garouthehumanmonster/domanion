class_name WorldBuilder
extends RefCounted

const TEAM_DIRS := ["red", "blue", "green", "yellow"]

var _scene_cache: Dictionary = {}
var _ao_mat: ShaderMaterial
var _hp_shader: Shader
var _hp_quad: QuadMesh
var _terrain_mat: ShaderMaterial
var _far_terrain_mat: ShaderMaterial
var _res_node_map: Dictionary = {}

func _init() -> void:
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
		var gpath := "res://assets/kaykit/nature/trees_A_large.gltf"
		var sc := 7.2
		match kind:
			0: gpath = "res://assets/kaykit/nature/trees_A_large.gltf"; sc = 7.4
			1: gpath = "res://assets/kaykit/props/resource_stone.gltf"; sc = 9.0
			2: gpath = "res://assets/kaykit/props/barrel.gltf"; sc = 8.2
			3: gpath = "res://assets/kaykit/buildings/wall_straight.gltf"; sc = 5.4
			_: gpath = "res://assets/kaykit/props/crate_A_big.gltf"; sc = 7.5
		_spawn_gltf(root, gpath, Vector3.ZERO, float(i) * 0.9, sc, false)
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
	# Lush 5-blade broad meadow clump (replaces tiny confetti blades!)
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	var blade_count := 3
	for bi in range(blade_count):
		var ang := float(bi) * (TAU / float(blade_count)) + 0.18
		var off_x := cos(ang) * 0.22
		var off_z := sin(ang) * 0.22
		var dx := -sin(ang)
		var dz := cos(ang)
		var lean_x := cos(ang) * 0.36
		var lean_z := sin(ang) * 0.36
		var bw := 0.34
		var bh := 0.72 + float(bi % 3) * 0.14
		var v0 := Vector3(off_x - dx * bw, 0.0, off_z - dz * bw)
		var v1 := Vector3(off_x + dx * bw, 0.0, off_z + dz * bw)
		var v2 := Vector3(lean_x, bh, lean_z)
		st.set_normal(Vector3(0.0, 1.0, 0.0)); st.set_uv(Vector2(0.0, 1.0)); st.add_vertex(v0)
		st.set_normal(Vector3(0.0, 1.0, 0.0)); st.set_uv(Vector2(1.0, 1.0)); st.add_vertex(v1)
		st.set_normal(Vector3(0.0, 1.0, 0.0)); st.set_uv(Vector2(0.5, 0.0)); st.add_vertex(v2)
	return st.commit()

func _make_flower_mesh() -> ArrayMesh:
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	var r := 0.19
	var y := 0.42
	for bi in range(2):
		var ang := float(bi) * (PI * 0.5)
		var dx := cos(ang) * r
		var dz := sin(ang) * r
		st.set_normal(Vector3.UP); st.add_vertex(Vector3(-dx, y - 0.14, -dz))
		st.set_normal(Vector3.UP); st.add_vertex(Vector3(dx, y - 0.14, dz))
		st.set_normal(Vector3.UP); st.add_vertex(Vector3(dx * 0.7, y + 0.08, dz * 0.7))
		st.set_normal(Vector3.UP); st.add_vertex(Vector3(-dx, y - 0.14, -dz))
		st.set_normal(Vector3.UP); st.add_vertex(Vector3(dx * 0.7, y + 0.08, dz * 0.7))
		st.set_normal(Vector3.UP); st.add_vertex(Vector3(-dx * 0.7, y + 0.08, -dz * 0.7))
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

	# Wildflower clusters
	var flower_colors := [
		Color(0.98, 0.96, 0.84), # cream daisy
		Color(0.96, 0.78, 0.22), # buttercup gold
		Color(0.88, 0.34, 0.26), # poppy red
		Color(0.86, 0.80, 0.96), # pale lavender
	]
	var target_flowers := 1100
	var f_xforms: Array[Transform3D] = []
	var f_cols: Array[Color] = []
	var fi := 0
	while f_xforms.size() < target_flowers and fi < 18000:
		var rx := center.x + (_hash01(fi * 13 + 901) - 0.5) * 240.0
		var rz := center.y + (_hash01(fi * 17 + 907) - 0.5) * 240.0
		var p2 := Vector2(rx, rz)
		fi += 1
		if p2.distance_to(plaza_xz) < 18.0 or p2.distance_to(barracks_xz) < 12.0:
			continue
		if _is_on_segment(p2, plaza_xz, clash_xz, 4.2):
			continue
		var hy := sim.sample_height(rx, rz)
		if hy < 4.5 or _approx_slope_y(sim, rx, rz) < 0.74:
			continue
		var sc := 0.80 + _hash01(fi * 19 + 31) * 0.75
		var yaw := _hash01(fi * 23 + 41) * TAU
		f_xforms.append(Transform3D(Basis(Vector3.UP, yaw).scaled(Vector3.ONE * sc), Vector3(rx, hy, rz)))
		f_cols.append(flower_colors[int(_hash01(fi * 29 + 53) * float(flower_colors.size())) % flower_colors.size()])

	var f_mm := MultiMesh.new()
	f_mm.transform_format = MultiMesh.TRANSFORM_3D
	f_mm.use_colors = true
	f_mm.mesh = _make_flower_mesh()
	f_mm.instance_count = f_xforms.size()
	for i in range(f_xforms.size()):
		f_mm.set_instance_transform(i, f_xforms[i])
		f_mm.set_instance_color(i, f_cols[i])

	var f_mat := StandardMaterial3D.new()
	f_mat.vertex_color_use_as_albedo = true
	f_mat.roughness = 0.88
	f_mat.cull_mode = BaseMaterial3D.CULL_DISABLED
	var f_inst := MultiMeshInstance3D.new()
	f_inst.name = "Wildflowers"
	f_inst.multimesh = f_mm
	f_inst.material_override = f_mat
	f_inst.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	parent.add_child(f_inst)
	print("FOLIAGE_BUILT plaza_h=%.2f clash_h=%.2f grass=%d flowers=%d" % [
		sim.sample_height(plaza_xz.x, plaza_xz.y),
		sim.sample_height(clash_xz.x, clash_xz.y),
		grass_xforms.size(),
		f_xforms.size(),
	])

func build_nature_and_courtyard(parent: Node3D, sim: DominionSimBridge, plaza_xz: Vector2, barracks_xz: Vector2, clash_xz: Vector2) -> void:
	var nat_root := Node3D.new()
	nat_root.name = "NatureAndProps"
	parent.add_child(nat_root)

	var tree_paths := [
		"res://assets/kaykit/nature/tree_single_A.gltf",
		"res://assets/kaykit/nature/tree_single_B.gltf",
		"res://assets/kaykit/nature/trees_A_medium.gltf",
		"res://assets/kaykit/nature/trees_B_medium.gltf",
		"res://assets/kaykit/nature/trees_A_large.gltf",
		"res://assets/kaykit/nature/trees_B_large.gltf",
	]
	var rock_paths := [
		"res://assets/kaykit/nature/rock_single_A.gltf",
		"res://assets/kaykit/nature/rock_single_B.gltf",
		"res://assets/kaykit/nature/rock_single_C.gltf",
		"res://assets/kaykit/nature/rock_single_D.gltf",
	]

	# Clustered Mediterranean forest groves (3-6 overlapping trees, ±5 deg lean, 3 canopy hue tints + root boulders!)
	var canopy_tints := [
		Color(0.24, 0.44, 0.24), # deep cypress pine
		Color(0.38, 0.50, 0.22), # sunlit Mediterranean olive
		Color(0.50, 0.48, 0.20), # warm golden-sage oak
	]
	var center := (plaza_xz + clash_xz) * 0.5
	var placed := 0
	for gi in range(38):
		var g_ang := _hash01(gi * 19 + 11) * TAU
		var g_rad := 44.0 + _hash01(gi * 23 + 17) * 92.0
		var gx := center.x + cos(g_ang) * g_rad
		var gz := center.y + sin(g_ang) * g_rad
		var gp := Vector2(gx, gz)
		if gp.distance_to(plaza_xz) < 34.0 or gp.distance_to(barracks_xz) < 24.0 or gp.distance_to(clash_xz) < 42.0:
			continue
		if _is_on_segment(gp, plaza_xz, clash_xz, 13.0):
			continue
		var gh := sim.sample_height(gx, gz)
		if gh < 4.0 or _approx_slope_y(sim, gx, gz) < 0.68:
			continue
		var group_n := 3 + int(_hash01(gi * 31 + 3) * 4.0)
		var g_tint: Color = canopy_tints[gi % canopy_tints.size()]
		for ti in range(group_n):
			var ta := _hash01((gi * 17 + ti) * 7 + 5) * TAU
			var tr := _hash01((gi * 13 + ti) * 11 + 9) * 8.5
			var rx := gx + cos(ta) * tr
			var rz := gz + sin(ta) * tr
			var hy := sim.sample_height(rx, rz)
			if hy < 3.4:
				continue
			var tp: String = tree_paths[(gi + ti) % tree_paths.size()]
			var sc := 6.6 + _hash01((gi * 7 + ti) * 13 + 37) * 5.8
			if tp.contains("trees_"):
				sc *= 0.88
			var tnode := _spawn_gltf(nat_root, tp, Vector3(rx, hy - 0.18, rz), _hash01((gi + ti) * 5 + 3) * TAU, sc, (placed % 2) == 0)
			if tnode != null:
				tnode.rotation.x = (_hash01(gi * 29 + ti) - 0.5) * 0.16
				tnode.rotation.z = (_hash01(gi * 37 + ti) - 0.5) * 0.16
				# Tint foliage subtly per grove for rich painterly depth instead of identical teal cones!
				for c in tnode.find_children("*", "MeshInstance3D", true, false):
					var mi := c as MeshInstance3D
					if mi.material_override == null and mi.mesh != null:
						var sm := mi.get_active_material(0)
						if sm is StandardMaterial3D:
							var dup := (sm as StandardMaterial3D).duplicate() as StandardMaterial3D
							dup.albedo_color = dup.albedo_color.lerp(g_tint, 0.42)
							dup.roughness = 0.88
							mi.material_override = dup
				tnode.add_child(make_ao_disc(0.72, 0.05, 0.46))
			placed += 1
		# Drop 1-2 KayKit boulders tucked around each grove root
		var rp_g: String = rock_paths[gi % rock_paths.size()]
		_spawn_gltf(nat_root, rp_g, Vector3(gx + 3.2, gh - 0.12, gz - 2.4), float(gi) * 1.1, 5.2 + _hash01(gi * 41) * 3.4, false)
		if placed >= 115:
			break

	# Sculpted coastal boulder outcrops along the sweeping beach arc (breaks up compass-smooth shore!)
	var outcrops_placed := 0
	for si in range(240):
		var ang := _hash01(si * 43 + 701) * TAU
		var rad := 70.0 + _hash01(si * 47 + 719) * 195.0
		var rx := center.x + cos(ang) * rad
		var rz := center.y + sin(ang) * rad
		var hy := sim.sample_height(rx, rz)
		if hy < -0.35 or hy > 2.6:
			continue
		var rp: String = rock_paths[si % rock_paths.size()]
		var sc := 10.5 + _hash01(si * 53) * 8.0
		_spawn_gltf(nat_root, rp, Vector3(rx, hy - 0.35, rz), _hash01(si * 59) * TAU, sc, false)
		if outcrops_placed % 2 == 0:
			var rp2: String = rock_paths[(si + 2) % rock_paths.size()]
			_spawn_gltf(nat_root, rp2, Vector3(rx + 6.5, sim.sample_height(rx + 6.5, rz + 3.0) - 0.30, rz + 3.0), _hash01(si * 67) * TAU, sc * 0.62, false)
			var rp3: String = rock_paths[(si + 1) % rock_paths.size()]
			_spawn_gltf(nat_root, rp3, Vector3(rx - 5.2, sim.sample_height(rx - 5.2, rz + 4.5) - 0.28, rz + 4.5), _hash01(si * 73) * TAU, sc * 0.48, false)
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
		var rp: String = rock_paths[i % rock_paths.size()]
		var sc := (7.0 + _hash01(i * 31) * 5.8) if hy < 5.5 else (4.2 + _hash01(i * 31 + 433) * 3.6)
		_spawn_gltf(nat_root, rp, Vector3(rx, hy - 0.14, rz), _hash01(i * 3 + 449) * TAU, sc, false)

	# Rome village courtyard dressing (houses, well, market, tower, props, banners)
	var village_items := [
		["res://assets/kaykit/buildings/red/building_home_A_red.gltf", -17.0, -13.0, 0.42, 6.4, 1.0],
		["res://assets/kaykit/buildings/red/building_home_B_red.gltf", -19.5, 5.5, 1.35, 6.2, 1.0],
		["res://assets/kaykit/buildings/red/building_home_A_red.gltf", -6.0, 18.0, 2.85, 6.0, 0.9],
		["res://assets/kaykit/buildings/red/building_market_red.gltf", 12.5, -16.5, -0.35, 5.8, 1.2],
		["res://assets/kaykit/buildings/red/building_well_red.gltf", 11.5, 10.5, 0.25, 5.6, 0.55],
		["res://assets/kaykit/buildings/red/building_tower_A_red.gltf", -13.0, -24.5, 0.15, 5.8, 0.7],
		["res://assets/kaykit/buildings/red/building_blacksmith_red.gltf", 14.5, 22.0, 2.15, 5.8, 1.0],
		["res://assets/kaykit/buildings/red/building_archeryrange_red.gltf", 32.0, -17.0, -0.25, 5.6, 1.15],
		["res://assets/kaykit/props/tent.gltf", 39.0, 11.5, -0.9, 6.2, 0.45],
		["res://assets/kaykit/props/target.gltf", 41.0, -12.5, 1.4, 5.5, 0.25],
		["res://assets/kaykit/props/weaponrack.gltf", 22.0, -6.5, 0.4, 5.8, 0.25],
		["res://assets/kaykit/props/barrel.gltf", 8.5, -8.5, 0.2, 5.0, 0.18],
		["res://assets/kaykit/props/barrel.gltf", 9.6, -7.8, 1.1, 4.6, 0.16],
		["res://assets/kaykit/props/crate_A_big.gltf", 9.2, -10.0, 0.6, 5.0, 0.22],
		["res://assets/kaykit/props/crate_A_small.gltf", 10.6, -9.2, -0.3, 5.0, 0.18],
		["res://assets/kaykit/props/resource_lumber.gltf", -11.5, 12.0, 0.75, 5.6, 0.42],
		["res://assets/kaykit/props/resource_stone.gltf", -12.5, -6.0, 1.5, 5.8, 0.36],
		["res://assets/kaykit/props/sack.gltf", 15.0, -12.5, 0.5, 5.2, 0.22],
		["res://assets/kaykit/props/wheelbarrow.gltf", 6.2, 13.5, 1.9, 5.4, 0.28],
		["res://assets/kaykit/buildings/fence_stone_straight.gltf", -14.0, -2.0, 1.55, 5.2, 0.0],
		["res://assets/kaykit/buildings/fence_stone_straight.gltf", -14.0, 4.5, 1.55, 5.2, 0.0],
		["res://assets/kaykit/buildings/fence_wood_straight.gltf", 22.0, 18.0, 0.45, 5.2, 0.0],
		["res://assets/kaykit/buildings/fence_wood_straight.gltf", 26.5, 16.0, 0.45, 5.2, 0.0],
		["res://assets/kaykit/props/bucket_arrows.gltf", 36.0, -13.0, 0.2, 5.4, 0.16],
		["res://assets/kaykit/props/bucket_water.gltf", 13.0, 11.2, 0.6, 5.2, 0.16],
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
		var is_bldg := bpath.contains("/buildings/")
		var n := _spawn_gltf(nat_root, bpath, Vector3(wx, hy - 0.04, wz), float(item[3]), sc, is_bldg)
		if n != null and float(item[5]) > 0.0 and is_bldg:
			n.add_child(make_ao_disc(float(item[5]), 0.02, 0.44))

	# Small banner posts flanking the clash meadow approach for instant visual framing
	for side_v in [-1.0, 1.0]:
		var side: float = side_v
		var fx: float = clash_xz.x + side * 34.0
		var fz: float = clash_xz.y - 16.0
		var col := "red" if side < 0.0 else "blue"
		_spawn_gltf(nat_root, "res://assets/kaykit/props/flag_%s.gltf" % col, Vector3(fx, sim.sample_height(fx, fz), fz), 0.0 if side < 0.0 else PI, 11.0, true)

	# Courtyard trees right around outer ring of Rome village for cozy diorama silhouette
	var town_trees := [
		[-25.0, -18.0, 8.2], [-27.0, 14.0, 7.6], [-16.0, 26.0, 8.8],
		[3.0, -27.0, 7.8], [26.0, -27.0, 8.4], [27.0, 24.0, 7.4],
	]
	for ti in range(town_trees.size()):
		var tt: Array = town_trees[ti]
		var wx: float = plaza_xz.x + float(tt[0])
		var wz: float = plaza_xz.y + float(tt[1])
		var hy := sim.sample_height(wx, wz)
		var tn := _spawn_gltf(nat_root, tree_paths[ti % 2], Vector3(wx, hy - 0.12, wz), float(ti) * 1.4, float(tt[2]), true)
		if tn != null:
			tn.add_child(make_ao_disc(0.55, 0.03, 0.36))

func get_building_scene_path(type_id: int, owner_id: int) -> String:
	var tcol: String = TEAM_DIRS[clampi(owner_id, 0, 3)]
	var bname := "building_home_B"
	match type_id:
		0: bname = "building_castle"
		1: bname = "building_windmill"
		2, 16: bname = "building_lumbermill"
		3, 17: bname = "building_mine"
		5: bname = "building_market"
		6, 18: bname = "building_church"
		7: bname = "building_barracks"
		8: bname = "building_blacksmith"
		10: bname = "building_tower_A"
		12, 13: bname = "building_castle"
		14: bname = "building_market"
		15: bname = "building_windmill"
	return "res://assets/kaykit/buildings/%s/%s_%s.gltf" % [tcol, bname, tcol]

func build_sim_building(parent: Node3D, type_id: int, owner_id: int, pos: Vector3) -> Dictionary:
	var sc := 6.0
	var ao_r := 0.95
	var hp_y := 10.5
	match type_id:
		0: sc = 7.2; ao_r = 1.45; hp_y = 26.0
		1: sc = 6.2; ao_r = 0.95; hp_y = 10.0
		2, 16: sc = 6.0; ao_r = 1.0; hp_y = 9.0
		3, 17: sc = 5.8; ao_r = 1.15; hp_y = 9.0
		5: sc = 6.0; ao_r = 1.1; hp_y = 8.5
		6, 18: sc = 6.2; ao_r = 1.1; hp_y = 12.0
		7: sc = 6.6; ao_r = 1.15; hp_y = 12.5
		8: sc = 6.2; ao_r = 1.0; hp_y = 8.5
		10: sc = 6.4; ao_r = 0.85; hp_y = 14.0

	var root := Node3D.new()
	root.position = Vector3(pos.x, pos.y - 0.05, pos.z)
	parent.add_child(root)

	var path := get_building_scene_path(type_id, owner_id)
	var mesh_node := _spawn_gltf(root, path, Vector3.ZERO, 0.25 if type_id == 0 else 0.0, sc, true)
	if mesh_node != null:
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

	return {"root": root, "mesh": mesh_node, "hp_bar": hp_bar, "hp_mat": hp_mat, "base_scale": sc}
