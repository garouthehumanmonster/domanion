extends Node3D

@onready var cam_pivot: Node3D = $CameraPivot
@onready var cam: Camera3D = $CameraPivot/Camera3D
@onready var status_label: Label = $HUD/StatusLabel

var sim: DominionSimBridge
var frame_num: int = 0
var shot_path: String = ""
var cam_dist: float = 82.0
var cam_yaw: float = 0.45
var focus_x: float = 2048.0
var focus_z: float = 2048.0

var unit_nodes: Dictionary = {}
var bldg_nodes: Array[Node3D] = []
var unit_mesh: CapsuleMesh
var mats_team: Array[StandardMaterial3D] = []
var mat_stone: StandardMaterial3D
var mat_roof: StandardMaterial3D
var terrain_node: MeshInstance3D

func _ready() -> void:
	sim = DominionSimBridge.new()
	var theatre_path := ProjectSettings.globalize_path("res://../../assets/compiled/theatres/continent_2026.th26")
	var ok := sim.init_skirmish(2026001, 4, 0, theatre_path)
	if not ok:
		status_label.text = "ERROR: Failed to init DominionSimBridge"
		return
	focus_x = sim.get_start_x(0) + 42.0
	focus_z = sim.get_start_z(0) + 12.0
	sim.spawn_skirmish_20v20(focus_x, focus_z)
	_init_materials()
	_build_terrain_patch()
	_sync_camera()
	_sync_world()
	var args := OS.get_cmdline_user_args()
	for ai in range(args.size() - 1):
		if args[ai] == "--shot":
			shot_path = args[ai + 1]
	if OS.get_cmdline_user_args().has("--verify"):
		var parity_ok := sim.run_parity_check()
		sim.step_ticks(20)
		_sync_world()
		print("GODOT_SMOKE_OK parity=%s tick=%d entities=%d buildings=%d hash=%s" % [
			str(parity_ok), sim.get_tick(), sim.get_entity_count(), sim.get_building_count(), sim.get_state_hash_hex()
		])
		if shot_path.is_empty():
			get_tree().quit(0 if parity_ok else 1)

func _init_materials() -> void:
	unit_mesh = CapsuleMesh.new()
	unit_mesh.radius = 0.72
	unit_mesh.height = 2.2
	var colors := [
		Color(0.76, 0.20, 0.18), # P0 Crimson
		Color(0.18, 0.36, 0.78), # P1 Cobalt
		Color(0.20, 0.62, 0.28), # P2 Emerald
		Color(0.84, 0.66, 0.18), # P3 Gold
	]
	for c in colors:
		var m := StandardMaterial3D.new()
		m.albedo_color = c
		m.roughness = 0.78
		mats_team.append(m)
	mat_stone = StandardMaterial3D.new()
	mat_stone.albedo_color = Color(0.80, 0.76, 0.68)
	mat_stone.roughness = 0.88
	mat_roof = StandardMaterial3D.new()
	mat_roof.albedo_color = Color(0.68, 0.28, 0.20)
	mat_roof.roughness = 0.76

func _build_terrain_patch() -> void:
	var dim := 96
	var span := 360.0
	var ox := focus_x - span * 0.5
	var oz := focus_z - span * 0.5
	var heights := sim.sample_height_grid(dim, ox, oz, span)
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	var step := span / float(dim - 1)
	for gz in range(dim - 1):
		for gx in range(dim - 1):
			var i00 := gz * dim + gx
			var i10 := gz * dim + gx + 1
			var i01 := (gz + 1) * dim + gx
			var i11 := (gz + 1) * dim + gx + 1
			var p00 := Vector3(ox + gx * step, heights[i00], oz + gz * step)
			var p10 := Vector3(ox + (gx + 1) * step, heights[i10], oz + gz * step)
			var p01 := Vector3(ox + gx * step, heights[i01], oz + (gz + 1) * step)
			var p11 := Vector3(ox + (gx + 1) * step, heights[i11], oz + (gz + 1) * step)
			st.add_vertex(p00); st.add_vertex(p10); st.add_vertex(p11)
			st.add_vertex(p00); st.add_vertex(p11); st.add_vertex(p01)
	st.generate_normals()
	var mat := StandardMaterial3D.new()
	mat.albedo_color = Color(0.36, 0.54, 0.28)
	mat.roughness = 0.94
	terrain_node = MeshInstance3D.new()
	terrain_node.mesh = st.commit()
	terrain_node.material_override = mat
	add_child(terrain_node)

func _process(delta: float) -> void:
	if sim == null:
		return
	_update_camera_input(delta)
	sim.step(delta)
	_sync_world()
	status_label.text = "DOMINION 2026 [Godot 4.8 + GDExtension] | FPS:%d | Tick:%d | Units:%d | Hash:%s" % [
		Engine.get_frames_per_second(), sim.get_tick(), sim.get_entity_count(), sim.get_state_hash_hex().left(12)
	]
	frame_num += 1
	if not shot_path.is_empty() and frame_num == 8:
		var img := get_viewport().get_texture().get_image()
		if img != null:
			img.save_png(shot_path)
			print("SAVED_SHOT=%s (%dx%d)" % [shot_path, img.get_width(), img.get_height()])
		get_tree().quit(0)

func _update_camera_input(delta: float) -> void:
	var dir := Vector2.ZERO
	if Input.is_key_pressed(KEY_W) or Input.is_key_pressed(KEY_UP): dir.y -= 1.0
	if Input.is_key_pressed(KEY_S) or Input.is_key_pressed(KEY_DOWN): dir.y += 1.0
	if Input.is_key_pressed(KEY_A) or Input.is_key_pressed(KEY_LEFT): dir.x -= 1.0
	if Input.is_key_pressed(KEY_D) or Input.is_key_pressed(KEY_RIGHT): dir.x += 1.0
	if dir != Vector2.ZERO:
		dir = dir.normalized() * cam_dist * 0.85 * delta
		focus_x = clampf(focus_x + dir.x * cos(cam_yaw) + dir.y * sin(cam_yaw), 64.0, 4032.0)
		focus_z = clampf(focus_z - dir.x * sin(cam_yaw) + dir.y * cos(cam_yaw), 64.0, 4032.0)
	_sync_camera()

func _unhandled_input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.pressed:
		if event.button_index == MOUSE_BUTTON_WHEEL_UP:
			cam_dist = clampf(cam_dist * 0.88, 22.0, 260.0)
		elif event.button_index == MOUSE_BUTTON_WHEEL_DOWN:
			cam_dist = clampf(cam_dist * 1.12, 22.0, 260.0)

func _sync_camera() -> void:
	var gy := sim.sample_height(focus_x, focus_z)
	cam_pivot.position = Vector3(focus_x, gy, focus_z)
	cam_pivot.rotation.y = cam_yaw
	cam.position = Vector3(0.0, cam_dist * 0.78, cam_dist * 0.68)
	cam.look_at(cam_pivot.position, Vector3.UP)

func _sync_world() -> void:
	var packed := sim.get_entities_packed()
	var handles := sim.get_entity_handles()
	var count := handles.size()
	var seen := {}
	for i in range(count):
		var h := handles[i]
		seen[h] = true
		var off := i * 10
		var pos := Vector3(packed[off], packed[off + 1] + 1.1, packed[off + 2])
		var yaw := packed[off + 3]
		var owner := clampi(int(packed[off + 6]), 0, mats_team.size() - 1)
		var mi: MeshInstance3D
		if unit_nodes.has(h):
			mi = unit_nodes[h]
		else:
			mi = MeshInstance3D.new()
			mi.mesh = unit_mesh
			mi.material_override = mats_team[owner]
			add_child(mi)
			unit_nodes[h] = mi
		mi.position = pos
		mi.rotation.y = yaw
	for h in unit_nodes.keys():
		if not seen.has(h):
			unit_nodes[h].queue_free()
			unit_nodes.erase(h)

	if bldg_nodes.is_empty():
		var bp := sim.get_buildings_packed()
		var bcount := bp.size() / 8
		var box := BoxMesh.new()
		box.size = Vector3(12.0, 9.0, 12.0)
		for bi in range(bcount):
			var bo := bi * 8
			var b := MeshInstance3D.new()
			b.mesh = box
			b.material_override = mat_stone if int(bp[bo + 3]) == 0 else mat_roof
			b.position = Vector3(bp[bo], bp[bo + 1] + 4.5, bp[bo + 2])
			add_child(b)
			bldg_nodes.append(b)
