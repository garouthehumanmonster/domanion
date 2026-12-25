extends Node3D

@onready var cam_pivot: Node3D = $CameraPivot
@onready var cam: Camera3D = $CameraPivot/Camera3D
@onready var status_label: Label = $HUD/TopBar/StatusLabel

var sim: DominionSimBridge
var world_builder: WorldBuilder
var unit_view: UnitView

var frame_num: int = 0
var start_msec: int = 0
var shot_path: String = ""
var shot_frame: int = 65
var scene_mode: String = "city"
var pre_ticks: int = 0
var cam_dist: float = 64.0
var cam_yaw: float = 0.42
var focus_x: float = 2048.0
var focus_z: float = 2048.0
var plaza_xz: Vector2
var barracks_xz: Vector2
var clash_xz: Vector2

var bldg_nodes: Array[Node3D] = []
var selected_handles: Dictionary = {}
var ping_mesh: MeshInstance3D
var ping_timer: float = 0.0

func _ready() -> void:
	sim = DominionSimBridge.new()
	var theatre_path := ProjectSettings.globalize_path("res://../../assets/compiled/theatres/continent_2026.th26")
	var ok := sim.init_skirmish(2026001, 4, 0, theatre_path)
	if not ok:
		status_label.text = "ERROR: Failed to init DominionSimBridge"
		return

	var args := OS.get_cmdline_user_args()
	for ai in range(args.size() - 1):
		if args[ai] == "--shot":
			shot_path = args[ai + 1]
		elif args[ai] == "--scene":
			scene_mode = args[ai + 1]
		elif args[ai] == "--ticks":
			pre_ticks = int(args[ai + 1])

	var sx := sim.get_start_x(0)
	var sz := sim.get_start_z(0)
	plaza_xz = Vector2(sx, sz)
	barracks_xz = Vector2(sx + 28.0, sz)
	clash_xz = Vector2(sx + 88.0, sz + 22.0)
	sim.spawn_skirmish_20v20(clash_xz.x, clash_xz.y)

	world_builder = WorldBuilder.new()
	unit_view = UnitView.new()
	world_builder.build_terrain(self, sim, plaza_xz, barracks_xz, clash_xz)
	world_builder.build_foliage(self, sim, plaza_xz, barracks_xz, clash_xz)
	world_builder.build_nature_and_courtyard(self, sim, plaza_xz, barracks_xz, clash_xz)
	_build_ping_ring()
	_sync_buildings()

	if scene_mode == "clash":
		focus_x = clash_xz.x
		focus_z = clash_xz.y
		cam_dist = 52.0
		cam_yaw = 0.28
	else:
		focus_x = plaza_xz.x + 8.0
		focus_z = plaza_xz.y - 6.5
		cam_dist = 84.0
		cam_yaw = 0.36
	start_msec = Time.get_ticks_msec()

	if pre_ticks > 0:
		sim.step_ticks(pre_ticks)

	_sync_camera()
	unit_view.sync_units(self, sim, selected_handles)
	unit_view.sync_projectiles(self, sim)

	if args.has("--verify"):
		var parity_ok := sim.run_parity_check()
		sim.step_ticks(20)
		unit_view.sync_units(self, sim, selected_handles)
		unit_view.sync_projectiles(self, sim)
		print("GODOT_SMOKE_OK parity=%s tick=%d entities=%d buildings=%d hash=%s" % [
			str(parity_ok), sim.get_tick(), sim.get_entity_count(), sim.get_building_count(), sim.get_state_hash_hex()
		])
		if shot_path.is_empty():
			get_tree().quit(0 if parity_ok else 1)

func _build_ping_ring() -> void:
	ping_mesh = MeshInstance3D.new()
	var tm := TorusMesh.new()
	tm.inner_radius = 1.6
	tm.outer_radius = 2.0
	tm.rings = 32
	ping_mesh.mesh = tm
	var mat := StandardMaterial3D.new()
	mat.albedo_color = Color(0.98, 0.80, 0.25, 0.9)
	mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	ping_mesh.material_override = mat
	ping_mesh.visible = false
	ping_mesh.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	add_child(ping_mesh)

func _sync_buildings() -> void:
	if not bldg_nodes.is_empty():
		return
	var bp := sim.get_buildings_packed()
	var bcount := bp.size() / 8
	for bi in range(bcount):
		var bo := bi * 8
		var pos := Vector3(bp[bo], bp[bo + 1], bp[bo + 2])
		var type_id := int(bp[bo + 3])
		var owner_id := int(bp[bo + 4])
		var b := world_builder.build_sim_building(self, type_id, owner_id, pos)
		if b != null:
			bldg_nodes.append(b)

func _process(delta: float) -> void:
	if sim == null:
		return
	_update_camera_input(delta)
	sim.step(delta)
	unit_view.sync_units(self, sim, selected_handles)
	unit_view.sync_projectiles(self, sim)
	if ping_timer > 0.0:
		ping_timer = maxf(0.0, ping_timer - delta)
		var t := ping_timer / 0.45
		ping_mesh.visible = ping_timer > 0.0
		var s := lerpf(0.35, 1.35, t)
		ping_mesh.scale = Vector3(s, 0.3, s)
	var real_fps := int(round(1000.0 * float(maxi(frame_num, 1)) / float(maxi(Time.get_ticks_msec() - start_msec, 1))))
	status_label.text = "DOMINION 2026 [Godot 4.8 Forward+] | FPS:%d | Tick:%d | Units:%d | Hash:%s" % [
		real_fps, sim.get_tick(), sim.get_entity_count(), sim.get_state_hash_hex().left(12)
	]
	frame_num += 1
	if not shot_path.is_empty() and frame_num >= shot_frame:
		var img := get_viewport().get_texture().get_image()
		if img != null:
			img.save_png(shot_path)
			print("SAVED_SHOT=%s (%dx%d) avg_fps=%d eng_fps=%d tick=%d units=%d" % [
				shot_path, img.get_width(), img.get_height(),
				real_fps, Engine.get_frames_per_second(), sim.get_tick(), sim.get_entity_count()
			])
		get_tree().quit(0)

func _update_camera_input(delta: float) -> void:
	var dir := Vector2.ZERO
	if Input.is_key_pressed(KEY_W) or Input.is_key_pressed(KEY_UP): dir.y -= 1.0
	if Input.is_key_pressed(KEY_S) or Input.is_key_pressed(KEY_DOWN): dir.y += 1.0
	if Input.is_key_pressed(KEY_A) or Input.is_key_pressed(KEY_LEFT): dir.x -= 1.0
	if Input.is_key_pressed(KEY_D) or Input.is_key_pressed(KEY_RIGHT): dir.x += 1.0
	if Input.is_key_pressed(KEY_Q): cam_yaw -= 1.15 * delta
	if Input.is_key_pressed(KEY_E): cam_yaw += 1.15 * delta
	if dir != Vector2.ZERO:
		dir = dir.normalized() * cam_dist * 0.85 * delta
		focus_x = clampf(focus_x + dir.x * cos(cam_yaw) + dir.y * sin(cam_yaw), 64.0, 4032.0)
		focus_z = clampf(focus_z - dir.x * sin(cam_yaw) + dir.y * cos(cam_yaw), 64.0, 4032.0)
	_sync_camera()

func _pick_ground(screen_pos: Vector2) -> Variant:
	var orig := cam.project_ray_origin(screen_pos)
	var dir := cam.project_ray_normal(screen_pos)
	if absf(dir.y) < 0.001:
		return null
	var gy := sim.sample_height(focus_x, focus_z)
	var t := (gy - orig.y) / dir.y
	if t <= 0.0:
		return null
	var hit := orig + dir * t
	return Vector3(hit.x, sim.sample_height(hit.x, hit.z), hit.z)

func _unhandled_input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.pressed:
		if event.button_index == MOUSE_BUTTON_WHEEL_UP:
			cam_dist = clampf(cam_dist * 0.88, 22.0, 220.0)
		elif event.button_index == MOUSE_BUTTON_WHEEL_DOWN:
			cam_dist = clampf(cam_dist * 1.12, 22.0, 220.0)
		elif event.button_index == MOUSE_BUTTON_LEFT:
			var hit = _pick_ground(event.position)
			if hit != null:
				var hv: Vector3 = hit
				selected_handles.clear()
				var packed := sim.get_entities_packed()
				var handles := sim.get_entity_handles()
				for i in range(handles.size()):
					var off := i * 10
					if int(packed[off + 6]) != 0:
						continue
					var dx: float = packed[off] - hv.x
					var dz: float = packed[off + 2] - hv.z
					if dx * dx + dz * dz < 144.0:
						selected_handles[handles[i]] = true
		elif event.button_index == MOUSE_BUTTON_RIGHT and not selected_handles.is_empty():
			var hit = _pick_ground(event.position)
			if hit != null:
				var hv: Vector3 = hit
				var arr := PackedInt64Array()
				for h in selected_handles.keys():
					arr.append(h)
				sim.issue_move(arr, hv.x, hv.z, true)
				ping_mesh.position = Vector3(hv.x, hv.y + 0.12, hv.z)
				ping_timer = 0.45

func _sync_camera() -> void:
	var gy := sim.sample_height(focus_x, focus_z)
	cam_pivot.position = Vector3(focus_x, gy, focus_z)
	cam_pivot.rotation.y = cam_yaw
	cam.position = Vector3(0.0, cam_dist * 0.68, cam_dist * 0.74)
	cam.look_at(cam_pivot.position, Vector3.UP)
