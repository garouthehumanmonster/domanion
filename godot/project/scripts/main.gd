extends Node3D

@onready var cam_pivot: Node3D = $CameraPivot
@onready var cam: Camera3D = $CameraPivot/Camera3D

var sim: DominionSimBridge
var world_builder: WorldBuilder
var unit_view: UnitView
var vfx: VfxPool
var sfx: SfxManager
var hud: RtsHud

var frame_num: int = 0
var start_msec: int = 0
var shot_path: String = ""
var shot_frame: int = 65
var scene_mode: String = "city"
var pre_ticks: int = 0
var edge_scroll_enabled: bool = true
var cam_dist: float = 84.0
var cam_yaw: float = 0.36
var focus_x: float = 2048.0
var focus_z: float = 2048.0
var plaza_xz: Vector2
var barracks_xz: Vector2
var clash_xz: Vector2
var tac_center: Vector2

var bldg_map: Dictionary = {}
var selected_handles: Dictionary = {}
var drag_active: bool = false
var drag_start: Vector2 = Vector2.ZERO
var drag_curr: Vector2 = Vector2.ZERO
var mmb_dragging: bool = false
var mmb_last: Vector2 = Vector2.ZERO
var last_click_ms: int = 0
var last_click_arch: int = -1

var ping_mesh: MeshInstance3D
var ping_timer: float = 0.0
var build_ghost_type: int = -1
var build_ghost_node: Node3D = null
var ghost_mat: StandardMaterial3D
var terr_bytes: PackedByteArray = PackedByteArray()
var last_bldg_count: int = -1
var smoke_timer: float = 0.0
var is_title_mode: bool = false
var is_paused: bool = false
var is_game_over: bool = false
var user_audio_on: bool = true
var shot_muted: bool = false

func _ready() -> void:
	sim = DominionSimBridge.new()
	var theatre_path := ProjectSettings.globalize_path("res://../../assets/compiled/theatres/continent_2026.th26")
	var ok := sim.init_skirmish(2026001, 4, 0, theatre_path)
	if not ok:
		push_error("Failed to init DominionSimBridge")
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

	# Compute tactical minimap center across active starts
	var sum_p := Vector2.ZERO
	for p in range(4):
		sum_p += Vector2(sim.get_start_x(p), sim.get_start_z(p))
	tac_center = sum_p * 0.25

	edge_scroll_enabled = shot_path.is_empty()
	shot_muted = (not shot_path.is_empty()) or args.has("--verify")
	is_title_mode = shot_path.is_empty() and (not args.has("--verify"))

	vfx = VfxPool.new()
	add_child(vfx)
	sfx = SfxManager.new()
	sfx.muted = shot_muted
	add_child(sfx)

	hud = RtsHud.new()
	add_child(hud)
	hud.train_requested.connect(_on_train_requested)
	hud.build_requested.connect(_on_build_requested)
	hud.minimap_clicked.connect(_on_minimap_clicked)
	hud.play_requested.connect(_on_play_requested)
	hud.resume_requested.connect(_on_resume_requested)
	hud.restart_requested.connect(_on_restart_requested)
	hud.toggle_edge_scroll_requested.connect(_on_toggle_edge_scroll)
	hud.toggle_audio_requested.connect(_on_toggle_audio)
	hud.quit_requested.connect(func(): get_tree().quit(0))
	hud.set_debug_visible(args.has("--show-fps"))
	hud.set_title_visible(is_title_mode)

	ghost_mat = StandardMaterial3D.new()
	ghost_mat.albedo_color = Color(0.45, 0.92, 0.48, 0.50)
	ghost_mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	ghost_mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED

	world_builder = WorldBuilder.new()
	unit_view = UnitView.new()
	world_builder.build_terrain(self, sim, plaza_xz, barracks_xz, clash_xz)
	world_builder.build_foliage(self, sim, plaza_xz, barracks_xz, clash_xz)
	world_builder.build_nature_and_courtyard(self, sim, plaza_xz, barracks_xz, clash_xz)
	_build_ping_ring()
	_sync_buildings()
	_refresh_territory()

	if scene_mode == "clash":
		focus_x = clash_xz.x
		focus_z = clash_xz.y
		cam_dist = 52.0
		cam_yaw = 0.28
	elif scene_mode == "border":
		focus_x = (sim.get_start_x(0) + sim.get_start_x(1)) * 0.5
		focus_z = sim.get_start_z(0)
		cam_dist = 165.0
		cam_yaw = 0.12
	else:
		focus_x = plaza_xz.x + 8.0
		focus_z = plaza_xz.y - 6.5
		cam_dist = 84.0
		cam_yaw = 0.36
	start_msec = Time.get_ticks_msec()

	# Pre-seed gentle chimney smoke wisps so city feels alive on frame 1
	for sp in [Vector3(14.5, 6.2, 22.0), Vector3(-17.0, 5.8, -13.0), Vector3(-19.5, 7.6, 5.5)]:
		var wp := Vector3(plaza_xz.x + sp.x, sim.sample_height(plaza_xz.x + sp.x, plaza_xz.y + sp.z) + sp.y, plaza_xz.y + sp.z)
		vfx.emit_smoke(wp)

	if pre_ticks > 0:
		sim.step_ticks(pre_ticks)
		_refresh_territory(true)

	if args.has("--select-demo"):
		var packed := sim.get_entities_packed()
		var handles := sim.get_entity_handles()
		for i in range(handles.size()):
			var off := i * 10
			if int(packed[off + 6]) == 0 and int(packed[off + 5]) < 100:
				selected_handles[handles[i]] = true

	_sync_camera()
	unit_view.sync_units(self, sim, selected_handles, vfx, 0.016, sfx)
	unit_view.sync_projectiles(self, sim, vfx, 0.016, sfx)
	hud.update_resources(sim.get_player_resources(0))
	hud.update_selection(selected_handles, sim.get_entities_packed(), sim.get_entity_handles())
	hud.update_minimap_entities(sim.get_entities_packed(), sim.get_buildings_packed(), Vector2(focus_x, focus_z), cam_dist)

	if args.has("--verify"):
		var parity_ok := sim.run_parity_check()
		sim.step_ticks(20)
		_sync_buildings()
		_refresh_territory()
		var owned_cells := 0
		for b in terr_bytes:
			if b > 0:
				owned_cells += 1
		unit_view.sync_units(self, sim, selected_handles, vfx, 0.016, sfx)
		unit_view.sync_projectiles(self, sim, vfx, 0.016, sfx)
		print("GODOT_SMOKE_OK parity=%s tick=%d entities=%d buildings=%d terr_cells=%d hash=%s" % [
			str(parity_ok), sim.get_tick(), sim.get_entity_count(), sim.get_building_count(), owned_cells, sim.get_state_hash_hex()
		])
		if shot_path.is_empty():
			get_tree().quit(0 if parity_ok else 1)

func _refresh_territory(force: bool = false) -> void:
	var bc := sim.get_building_count()
	if not force and bc == last_bldg_count and terr_bytes.size() == 512 * 512:
		return
	last_bldg_count = bc
	terr_bytes = sim.get_territory_grid(512)
	if terr_bytes.size() == 512 * 512:
		var smooth_tex := world_builder.build_smooth_border_texture(terr_bytes, 512)
		world_builder.set_territory_texture(smooth_tex)
		hud.bake_minimap(sim, terr_bytes, tac_center, 960.0)

func _on_play_requested() -> void:
	is_title_mode = false
	hud.set_title_visible(false)
	sfx.play_ui("click")

func _on_resume_requested() -> void:
	is_paused = false
	hud.set_pause_visible(false, edge_scroll_enabled, user_audio_on)
	sfx.play_ui("click")

func _on_restart_requested() -> void:
	get_tree().reload_current_scene()

func _on_toggle_edge_scroll() -> void:
	edge_scroll_enabled = not edge_scroll_enabled
	hud.set_pause_visible(is_paused, edge_scroll_enabled, user_audio_on)
	sfx.play_ui("click")

func _on_toggle_audio() -> void:
	user_audio_on = not user_audio_on
	sfx.muted = shot_muted or (not user_audio_on)
	hud.set_pause_visible(is_paused, edge_scroll_enabled, user_audio_on)
	sfx.play_ui("click")

func _check_victory_defeat() -> void:
	if is_title_mode or is_game_over:
		return
	var bp := sim.get_buildings_packed()
	var p0_caps := 0
	var enemy_caps := 0
	for i in range(bp.size() / 8):
		var off := i * 8
		if int(bp[off + 3]) == 0:
			if int(bp[off + 4]) == 0:
				p0_caps += 1
			else:
				enemy_caps += 1
	if p0_caps == 0:
		is_game_over = true
		hud.show_end_screen(false)
	elif enemy_caps == 0:
		is_game_over = true
		hud.show_end_screen(true)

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
	var bp := sim.get_buildings_packed()
	var bcount := bp.size() / 8
	var seen := {}
	for bi in range(bcount):
		var bo := bi * 8
		var bx: float = bp[bo]
		var by: float = bp[bo + 1]
		var bz: float = bp[bo + 2]
		var type_id := int(bp[bo + 3])
		var owner_id := int(bp[bo + 4])
		var hp_ratio := clampf(bp[bo + 5], 0.0, 1.0)
		var completed := int(bp[bo + 6])
		var progress := clampf(bp[bo + 7], 0.0, 1.0)
		var key := "%d_%d_%d_%d" % [type_id, owner_id, int(round(bx)), int(round(bz))]
		seen[key] = true
		var entry: Dictionary
		if bldg_map.has(key):
			entry = bldg_map[key]
		else:
			entry = world_builder.build_sim_building(self, type_id, owner_id, Vector3(bx, by, bz))
			bldg_map[key] = entry
		var mnode = entry["mesh"]
		if mnode != null:
			var base_sc: float = float(entry["base_scale"])
			var sy := base_sc if completed != 0 else (base_sc * lerpf(0.25, 1.0, progress))
			(mnode as Node3D).scale = Vector3(base_sc, sy, base_sc)
		var hp_bar: MeshInstance3D = entry["hp_bar"]
		if hp_ratio < 0.985 and hp_ratio > 0.001:
			hp_bar.visible = true
			(entry["hp_mat"] as ShaderMaterial).set_shader_parameter("u_hp", hp_ratio)
		else:
			hp_bar.visible = false
	for k in bldg_map.keys():
		if not seen.has(k):
			(bldg_map[k]["root"] as Node3D).queue_free()
			bldg_map.erase(k)

func _on_train_requested(arch_id: int) -> void:
	sim.issue_train(0, arch_id)
	sfx.play_ui("train")

func _on_build_requested(type_id: int) -> void:
	_cancel_build_ghost()
	sfx.play_ui("click")
	build_ghost_type = type_id
	var path := world_builder.get_building_scene_path(type_id, 0)
	var ps := load(path) as PackedScene
	if ps != null:
		build_ghost_node = ps.instantiate() as Node3D
		build_ghost_node.scale = Vector3.ONE * 6.2
		for c in build_ghost_node.find_children("*", "MeshInstance3D", true, false):
			var mi := c as MeshInstance3D
			mi.material_override = ghost_mat
			mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		add_child(build_ghost_node)

func _cancel_build_ghost() -> void:
	build_ghost_type = -1
	if build_ghost_node != null:
		build_ghost_node.queue_free()
		build_ghost_node = null

func _on_minimap_clicked(wx: float, wz: float) -> void:
	focus_x = clampf(wx, 64.0, 4032.0)
	focus_z = clampf(wz, 64.0, 4032.0)
	_sync_camera()

func _process(delta: float) -> void:
	if sim == null:
		return
	if is_title_mode:
		cam_yaw += 0.14 * delta
		_sync_camera()
		vfx.step(delta)
		smoke_timer += delta
		if smoke_timer >= 1.6:
			smoke_timer = 0.0
			for sp in [Vector3(14.5, 6.2, 22.0), Vector3(-17.0, 5.8, -13.0), Vector3(-19.5, 7.6, 5.5)]:
				var wx: float = plaza_xz.x + sp.x
				var wz: float = plaza_xz.y + sp.z
				vfx.emit_smoke(Vector3(wx, sim.sample_height(wx, wz) + sp.y, wz))
		return
	if is_paused or is_game_over:
		return
	_update_camera_input(delta)
	sim.step(delta)
	_sync_buildings()
	var packed := sim.get_entities_packed()
	var handles := sim.get_entity_handles()
	unit_view.sync_units(self, sim, selected_handles, vfx, delta, sfx)
	unit_view.sync_projectiles(self, sim, vfx, delta, sfx)
	vfx.step(delta)
	smoke_timer += delta
	if smoke_timer >= 1.6:
		smoke_timer = 0.0
		for sp in [Vector3(14.5, 6.2, 22.0), Vector3(-17.0, 5.8, -13.0), Vector3(-19.5, 7.6, 5.5)]:
			var wx: float = plaza_xz.x + sp.x
			var wz: float = plaza_xz.y + sp.z
			vfx.emit_smoke(Vector3(wx, sim.sample_height(wx, wz) + sp.y, wz))

	if build_ghost_node != null:
		var mpos := get_viewport().get_mouse_position()
		var hit = _pick_ground(mpos)
		if hit != null:
			var hv: Vector3 = hit
			build_ghost_node.position = Vector3(hv.x, hv.y, hv.z)
			build_ghost_node.visible = true
		else:
			build_ghost_node.visible = false

	if ping_timer > 0.0:
		ping_timer = maxf(0.0, ping_timer - delta)
		var t := ping_timer / 0.45
		ping_mesh.visible = ping_timer > 0.0
		var s := lerpf(0.35, 1.35, t)
		ping_mesh.scale = Vector3(s, 0.3, s)

	if frame_num == 15:
		start_msec = Time.get_ticks_msec()
	var steady_frames := maxi(frame_num - 15, 1) if frame_num > 15 else maxi(frame_num, 1)
	var real_fps := int(round(1000.0 * float(steady_frames) / float(maxi(Time.get_ticks_msec() - start_msec, 1))))

	hud.update_resources(sim.get_player_resources(0))
	hud.update_debug(real_fps, sim.get_tick(), sim.get_entity_count(), sim.get_state_hash_hex())
	if frame_num % 6 == 0:
		hud.update_selection(selected_handles, packed, handles)
		hud.update_minimap_entities(packed, sim.get_buildings_packed(), Vector2(focus_x, focus_z), cam_dist)
	if frame_num > 0 and frame_num % 20 == 0:
		_refresh_territory(false)
		_check_victory_defeat()

	frame_num += 1
	if not shot_path.is_empty() and frame_num >= shot_frame:
		var img := get_viewport().get_texture().get_image()
		if img != null:
			img.save_png(shot_path)
			print("SAVED_SHOT=%s (%dx%d) avg_fps=%d tick=%d units=%d" % [
				shot_path, img.get_width(), img.get_height(),
				real_fps, sim.get_tick(), sim.get_entity_count()
			])
		get_tree().quit(0)

func _update_camera_input(delta: float) -> void:
	var dir := Vector2.ZERO
	if Input.is_key_pressed(KEY_UP): dir.y -= 1.0
	if Input.is_key_pressed(KEY_DOWN): dir.y += 1.0
	if Input.is_key_pressed(KEY_LEFT): dir.x -= 1.0
	if Input.is_key_pressed(KEY_RIGHT): dir.x += 1.0
	if Input.is_key_pressed(KEY_Z): cam_yaw -= 1.15 * delta
	if Input.is_key_pressed(KEY_C): cam_yaw += 1.15 * delta
	# Edge-scroll (auto-disabled during screenshot capture)
	if edge_scroll_enabled and not mmb_dragging:
		var vp := get_viewport().get_visible_rect().size
		var mp := get_viewport().get_mouse_position()
		var margin := 14.0
		if mp.x >= 0.0 and mp.y >= 0.0 and mp.x <= vp.x and mp.y <= vp.y:
			if mp.x < margin: dir.x -= 1.0
			elif mp.x > vp.x - margin: dir.x += 1.0
			if mp.y < margin: dir.y -= 1.0
			elif mp.y > vp.y - margin: dir.y += 1.0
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
	if event is InputEventKey and event.pressed and not event.echo:
		match event.keycode:
			KEY_F3: hud.toggle_debug()
			KEY_SPACE:
				focus_x = plaza_xz.x + 8.0
				focus_z = plaza_xz.y - 6.5
				_sync_camera()
			KEY_ESCAPE:
				if is_title_mode or is_game_over:
					return
				if build_ghost_type >= 0 or not selected_handles.is_empty():
					_cancel_build_ghost()
					selected_handles.clear()
					hud.update_selection(selected_handles, sim.get_entities_packed(), sim.get_entity_handles())
				else:
					is_paused = not is_paused
					hud.set_pause_visible(is_paused, edge_scroll_enabled, user_audio_on)
				return
		if is_title_mode or is_paused or is_game_over:
			return
		match event.keycode:
			KEY_Q: _on_train_requested(8)
			KEY_W: _on_train_requested(0)
			KEY_E: _on_train_requested(1)
			KEY_R: _on_train_requested(3)
			KEY_T: _on_train_requested(2)
			KEY_1: _on_build_requested(1)
			KEY_2: _on_build_requested(7)
			KEY_3: _on_build_requested(5)
			KEY_4: _on_build_requested(10)
		return

	if is_title_mode or is_paused or is_game_over:
		return

	if event is InputEventMouseMotion:
		if mmb_dragging:
			var d: Vector2 = event.position - mmb_last
			mmb_last = event.position
			var pan_s := cam_dist * 0.0022
			focus_x = clampf(focus_x - (d.x * cos(cam_yaw) + d.y * sin(cam_yaw)) * pan_s, 64.0, 4032.0)
			focus_z = clampf(focus_z - (-d.x * sin(cam_yaw) + d.y * cos(cam_yaw)) * pan_s, 64.0, 4032.0)
			_sync_camera()
			return
		if drag_active:
			drag_curr = event.position
			if drag_start.distance_to(drag_curr) >= 6.0:
				var tl := Vector2(minf(drag_start.x, drag_curr.x), minf(drag_start.y, drag_curr.y))
				var sz := Vector2(absf(drag_curr.x - drag_start.x), absf(drag_curr.y - drag_start.y))
				hud.set_marquee(Rect2(tl, sz), true)
		return

	if event is InputEventMouseButton:
		if event.button_index == MOUSE_BUTTON_MIDDLE:
			mmb_dragging = event.pressed
			mmb_last = event.position
			return
		if event.pressed and event.button_index == MOUSE_BUTTON_WHEEL_UP:
			cam_dist = clampf(cam_dist * 0.88, 22.0, 220.0)
		elif event.pressed and event.button_index == MOUSE_BUTTON_WHEEL_DOWN:
			cam_dist = clampf(cam_dist * 1.12, 22.0, 220.0)
		elif event.button_index == MOUSE_BUTTON_LEFT:
			if event.pressed:
				if build_ghost_type >= 0:
					var hit = _pick_ground(event.position)
					if hit != null:
						var hv: Vector3 = hit
						sim.issue_build(0, build_ghost_type, hv.x, hv.z)
						sfx.play_ui("build")
						ping_mesh.position = Vector3(hv.x, hv.y + 0.14, hv.z)
						ping_timer = 0.45
					_cancel_build_ghost()
					return
				drag_active = true
				drag_start = event.position
				drag_curr = event.position
			elif drag_active:
				drag_active = false
				hud.set_marquee(Rect2(), false)
				_finish_select(event.position, event.shift_pressed)
		elif event.pressed and event.button_index == MOUSE_BUTTON_RIGHT:
			if build_ghost_type >= 0:
				_cancel_build_ghost()
				return
			if not selected_handles.is_empty():
				var hit = _pick_ground(event.position)
				if hit != null:
					var hv: Vector3 = hit
					var arr := PackedInt64Array()
					for h in selected_handles.keys():
						arr.append(h)
					sim.issue_move(arr, hv.x, hv.z, true)
					sfx.play_ui("order")
					ping_mesh.position = Vector3(hv.x, hv.y + 0.12, hv.z)
					ping_timer = 0.45

func _finish_select(end_pos: Vector2, additive: bool) -> void:
	if not additive:
		selected_handles.clear()
	var packed := sim.get_entities_packed()
	var handles := sim.get_entity_handles()
	var vp := get_viewport().get_visible_rect()
	if drag_start.distance_to(end_pos) < 6.0:
		var hit = _pick_ground(end_pos)
		if hit == null:
			hud.update_selection(selected_handles, packed, handles)
			return
		var hv: Vector3 = hit
		var best_h := -1
		var best_arch := -1
		var best_d2 := 12.25
		for i in range(handles.size()):
			var off := i * 10
			if int(packed[off + 6]) != 0 or int(packed[off + 5]) >= 100:
				continue
			var dx: float = packed[off] - hv.x
			var dz: float = packed[off + 2] - hv.z
			var d2 := dx * dx + dz * dz
			if d2 < best_d2:
				best_d2 = d2
				best_h = handles[i]
				best_arch = int(packed[off + 5])
		if best_h >= 0:
			var now := Time.get_ticks_msec()
			if now - last_click_ms < 360 and best_arch == last_click_arch:
				# Double-click: select all on-screen P0 units of same archetype!
				for i in range(handles.size()):
					var off := i * 10
					if int(packed[off + 6]) != 0 or int(packed[off + 5]) != best_arch:
						continue
					var wp := Vector3(packed[off], packed[off + 1] + 1.0, packed[off + 2])
					if not cam.is_position_behind(wp) and vp.has_point(cam.unproject_position(wp)):
						selected_handles[handles[i]] = true
			else:
				selected_handles[best_h] = true
			last_click_ms = now
			last_click_arch = best_arch
			sfx.play_ui("click")
	else:
		var tl := Vector2(minf(drag_start.x, end_pos.x), minf(drag_start.y, end_pos.y))
		var sz := Vector2(absf(end_pos.x - drag_start.x), absf(end_pos.y - drag_start.y))
		var box := Rect2(tl, sz)
		for i in range(handles.size()):
			var off := i * 10
			if int(packed[off + 6]) != 0 or int(packed[off + 5]) >= 100:
				continue
			var wp := Vector3(packed[off], packed[off + 1] + 1.0, packed[off + 2])
			if not cam.is_position_behind(wp) and box.has_point(cam.unproject_position(wp)):
				selected_handles[handles[i]] = true
		if not selected_handles.is_empty():
			sfx.play_ui("click")
	hud.update_selection(selected_handles, packed, handles)

func _sync_camera() -> void:
	var gy := sim.sample_height(focus_x, focus_z)
	cam_pivot.position = Vector3(focus_x, gy, focus_z)
	cam_pivot.rotation.y = cam_yaw
	cam.position = Vector3(0.0, cam_dist * 0.68, cam_dist * 0.74)
	cam.look_at(cam_pivot.position, Vector3.UP)
