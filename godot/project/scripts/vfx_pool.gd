class_name VfxPool
extends Node3D

var _spark_mesh: BoxMesh
var _dust_mesh: SphereMesh
var _spark_mat: StandardMaterial3D
var _dust_mat: StandardMaterial3D

var _active: Array[Dictionary] = []
var _free_sparks: Array[MeshInstance3D] = []
var _free_dust: Array[MeshInstance3D] = []
var _free_slashes: Array[MeshInstance3D] = []
var _slash_mesh: TorusMesh
var _slash_mat: StandardMaterial3D

func _ready() -> void:
	_spark_mesh = BoxMesh.new()
	_spark_mesh.size = Vector3(0.16, 0.16, 0.42)
	_spark_mat = StandardMaterial3D.new()
	_spark_mat.albedo_color = Color(1.0, 0.86, 0.42)
	_spark_mat.emission_enabled = true
	_spark_mat.emission = Color(1.0, 0.72, 0.25)
	_spark_mat.emission_energy_multiplier = 2.6
	_spark_mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED

	_dust_mesh = SphereMesh.new()
	_dust_mesh.radius = 0.48
	_dust_mesh.height = 0.78
	_dust_mesh.radial_segments = 8
	_dust_mesh.rings = 4
	_dust_mat = StandardMaterial3D.new()
	_dust_mat.albedo_color = Color(0.76, 0.68, 0.54, 0.68)
	_dust_mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	_dust_mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED

	for i in range(96):
		var s := MeshInstance3D.new()
		s.mesh = _spark_mesh
		s.material_override = _spark_mat
		s.visible = false
		s.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		add_child(s)
		_free_sparks.append(s)
	for i in range(48):
		var d := MeshInstance3D.new()
		d.mesh = _dust_mesh
		d.material_override = _dust_mat.duplicate() as StandardMaterial3D
		d.visible = false
		d.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		add_child(d)
		_free_dust.append(d)
	_slash_mesh = TorusMesh.new()
	_slash_mesh.inner_radius = 1.05
	_slash_mesh.outer_radius = 1.38
	_slash_mesh.rings = 10
	_slash_mesh.ring_segments = 6
	_slash_mat = StandardMaterial3D.new()
	_slash_mat.albedo_color = Color(1.0, 0.95, 0.78)
	_slash_mat.emission_enabled = true
	_slash_mat.emission = Color(1.0, 0.88, 0.56)
	_slash_mat.emission_energy_multiplier = 2.0
	_slash_mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	for i in range(8):
		var sl := MeshInstance3D.new()
		sl.mesh = _slash_mesh
		sl.material_override = _slash_mat
		sl.visible = false
		sl.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		add_child(sl)
		_free_slashes.append(sl)

func emit_sparks(pos: Vector3, count: int = 8) -> void:
	for i in range(count):
		if _free_sparks.is_empty():
			return
		var mi: MeshInstance3D = _free_sparks.pop_back()
		var ang := randf() * TAU
		var spd := 3.8 + randf() * 5.2
		var vel := Vector3(cos(ang) * spd, 2.8 + randf() * 3.8, sin(ang) * spd)
		mi.visible = true
		mi.position = pos
		mi.scale = Vector3.ONE * (0.8 + randf() * 0.6)
		mi.look_at(pos + vel, Vector3.UP)
		_active.append({"node": mi, "kind": 0, "vel": vel, "life": 0.28 + randf() * 0.14, "max_life": 0.36})

func emit_dust(pos: Vector3, count: int = 5, scale_mul: float = 1.0) -> void:
	for i in range(count):
		if _free_dust.is_empty():
			return
		var mi: MeshInstance3D = _free_dust.pop_back()
		var ang := randf() * TAU
		var spd := 1.0 + randf() * 2.4
		var vel := Vector3(cos(ang) * spd, 1.4 + randf() * 1.8, sin(ang) * spd)
		mi.visible = true
		mi.position = pos + Vector3(cos(ang) * 0.4, 0.2, sin(ang) * 0.4)
		mi.scale = Vector3.ONE * (0.55 * scale_mul)
		var mat := mi.material_override as StandardMaterial3D
		if mat != null:
			mat.albedo_color = Color(0.76, 0.68, 0.54, 0.62)
		_active.append({"node": mi, "kind": 1, "vel": vel, "life": 0.48 + randf() * 0.24, "max_life": 0.62, "s_mul": scale_mul, "base_a": 0.62})

func emit_smoke(pos: Vector3) -> void:
	if _free_dust.is_empty():
		return
	var mi: MeshInstance3D = _free_dust.pop_back()
	var vel := Vector3(randf_range(0.4, 1.1), randf_range(2.2, 3.0), randf_range(-0.3, 0.4))
	mi.visible = true
	mi.position = pos
	mi.scale = Vector3.ONE * 0.85
	var mat := mi.material_override as StandardMaterial3D
	if mat != null:
		mat.albedo_color = Color(0.84, 0.82, 0.78, 0.34)
	_active.append({"node": mi, "kind": 2, "vel": vel, "life": 3.4, "max_life": 3.4, "s_mul": 2.2, "base_a": 0.34})

func emit_ember(pos: Vector3, count: int = 2) -> void:
	for i in range(count):
		if _free_sparks.is_empty():
			return
		var mi: MeshInstance3D = _free_sparks.pop_back()
		var vel := Vector3(randf_range(-0.45, 0.75), randf_range(2.2, 3.6), randf_range(-0.45, 0.45))
		mi.visible = true
		mi.position = pos + Vector3(randf_range(-0.8, 0.8), randf_range(0.0, 0.6), randf_range(-0.8, 0.8))
		mi.scale = Vector3.ONE * randf_range(0.65, 1.05)
		mi.rotation = Vector3.ZERO
		_active.append({"node": mi, "kind": 4, "vel": vel, "life": 1.35 + randf() * 0.55, "max_life": 1.9})

func emit_slash(pos: Vector3, flip_h: bool = false) -> void:
	if _free_slashes.is_empty():
		return
	var mi: MeshInstance3D = _free_slashes.pop_back()
	mi.visible = true
	mi.position = pos + Vector3(-0.9 if flip_h else 0.9, 2.0, 0.3)
	mi.rotation = Vector3(0.45, 0.28, -0.55 if not flip_h else 0.55)
	mi.scale = Vector3(0.75, 0.22, 0.75)
	_active.append({"node": mi, "kind": 3, "vel": Vector3.ZERO, "life": 0.16, "max_life": 0.16, "flip": -1.0 if flip_h else 1.0})

func step(delta: float) -> void:
	var i := _active.size() - 1
	while i >= 0:
		var p: Dictionary = _active[i]
		var life: float = p["life"] - delta
		var mi: MeshInstance3D = p["node"]
		if life <= 0.0:
			mi.visible = false
			var pk := int(p["kind"])
			if pk == 0 or pk == 4:
				_free_sparks.append(mi)
			elif pk == 3:
				_free_slashes.append(mi)
			else:
				_free_dust.append(mi)
			_active.remove_at(i)
		else:
			p["life"] = life
			var vel: Vector3 = p["vel"]
			var t := 1.0 - (life / float(p["max_life"]))
			var kind := int(p["kind"])
			if kind == 0:
				vel.y -= 13.5 * delta
				mi.position += vel * delta
				mi.scale = Vector3.ONE * maxf(0.12, (1.0 - t) * 1.15)
			elif kind == 4:
				mi.position += vel * delta
				mi.scale = Vector3.ONE * maxf(0.08, (1.0 - t) * 0.95)
			elif kind == 3:
				var sc_s := lerpf(0.75, 1.30, t) * maxf(0.05, 1.0 - t * 0.75)
				mi.scale = Vector3(sc_s, maxf(0.04, (1.0 - t) * 0.22), sc_s)
				mi.rotation.y += float(p.get("flip", 1.0)) * 7.5 * delta
			elif kind == 2:
				mi.position += vel * delta
				mi.scale = Vector3.ONE * lerpf(0.85, 2.8, t)
				var mat := mi.material_override as StandardMaterial3D
				if mat != null:
					mat.albedo_color.a = (1.0 - t) * float(p.get("base_a", 0.34))
			else:
				vel *= maxf(0.0, 1.0 - 2.4 * delta)
				mi.position += vel * delta
				var sm: float = float(p.get("s_mul", 1.0))
				mi.scale = Vector3.ONE * (lerpf(0.55, 2.0, t) * sm)
				var mat := mi.material_override as StandardMaterial3D
				if mat != null:
					mat.albedo_color.a = (1.0 - t) * float(p.get("base_a", 0.62))
			p["vel"] = vel
		i -= 1
