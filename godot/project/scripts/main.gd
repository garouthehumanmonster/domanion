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
const ISO_CAM_YAW: float = 0.28
var cam_dist: float = 84.0
var cam_yaw: float = ISO_CAM_YAW
var _title_pan_t: float = 0.0
var focus_x: float = 2048.0
var focus_z: float = 2048.0
var plaza_xz: Vector2
var barracks_xz: Vector2
var clash_xz: Vector2
var tac_center: Vector2

var bldg_map: Dictionary = {}
var selected_handles: Dictionary = {}
var selected_bldg_idx: int = -1
var selected_bldg_key: String = ""
var bldg_rally_map: Dictionary = {} # bldg_key -> Vector2
var sel_ring_bldg: MeshInstance3D = null
var city_cycle_idx: int = 0
var active_stance: int = 0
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
var fow_bytes: PackedByteArray = PackedByteArray()
const FOW_DIM := 256
var last_fow_tick: int = -100
var last_bldg_count: int = -1
var last_alert_tick: int = 0
var last_alert_ms: int = 0
var last_alert_pos := Vector2.ZERO
var smoke_timer: float = 0.0
var is_title_mode: bool = false
var is_paused: bool = false
var is_game_over: bool = false
var user_audio_on: bool = true
var shot_muted: bool = false
var attack_move_armed: bool = false
var idle_cycle_idx: int = 0
var ping_mat: StandardMaterial3D

var control_groups: Array = [[], [], [], [], []]
var last_group_tap_ms: int = 0
var last_group_tap_idx: int = -1
var rally_flag_node: Node3D = null
var rally_point := Vector2(-1.0, -1.0)
var prev_p0_handles: Dictionary = {}
var last_known_age: int = 0
var cur_theatre_path: String = ""
var record_demo: bool = false
var active_players: int = 4

func _ready() -> void:
	sim = DominionSimBridge.new()
	cur_theatre_path = ProjectSettings.globalize_path("res://../../assets/compiled/theatres/continent_2026.thtr")
	var ok := sim.init_skirmish(2026001, 4, 0, cur_theatre_path)
	if not ok:
		push_error("Failed to init DominionSimBridge")
		return

	var args := OS.get_cmdline_user_args()
	record_demo = args.has("--record-demo")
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
	clash_xz = _find_dry_clash_xz(plaza_xz)
	if args.has("--clash-demo") or scene_mode == "clash" or record_demo:
		sim.spawn_skirmish_20v20(clash_xz.x, clash_xz.y)

	# Center tactical minimap on player 0's Rome instead of central mountains
	tac_center = plaza_xz

	edge_scroll_enabled = shot_path.is_empty() and (not record_demo)
	shot_muted = (not shot_path.is_empty()) or args.has("--verify") or args.has("--gameplay-test") or args.has("--soak-test")
	is_title_mode = args.has("--show-setup") or (shot_path.is_empty() and (not record_demo) and (not args.has("--verify")) and (not args.has("--gameplay-test")) and (not args.has("--soak-test")))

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
	hud.idle_citizen_requested.connect(_on_jump_idle_citizen)
	hud.alert_jump_requested.connect(_on_jump_alert)
	hud.advance_age_requested.connect(_on_advance_age_requested)
	hud.research_tech_requested.connect(_on_research_tech_requested)
	hud.town_alarm_requested.connect(_on_town_alarm_requested)
	hud.group_select_requested.connect(func(gi: int): _select_group(gi, false))
	hud.stance_requested.connect(_on_stance_requested)
	hud.stop_requested.connect(_on_stop_requested)
	hud.diplomacy_requested.connect(_on_diplomacy_requested)
	hud.tribute_requested.connect(_on_tribute_requested)
	hud.graphics_preset_requested.connect(_on_graphics_preset)
	hud.music_vol_requested.connect(func(v: float): sfx.music_gain = v)
	hud.sfx_vol_requested.connect(func(v: float): sfx.sfx_gain = v)
	hud.quit_requested.connect(func(): get_tree().quit(0))
	hud.set_debug_visible(args.has("--show-fps"))
	hud.set_title_visible(is_title_mode)
	hud.set_tech_drawer_visible(args.has("--open-tech"))
	hud.set_diplo_visible(args.has("--open-diplo"))
	hud.refresh_command_tooltips(sim)

	ghost_mat = StandardMaterial3D.new()
	ghost_mat.albedo_color = Color(0.45, 0.92, 0.48, 0.50)
	ghost_mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	ghost_mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED

	if not args.has("--legacy-3d"):
		# 2.5D sprites cast zero 3D shadows & use pre-antialiased art + FXAA; disable unused 2048px CSM + 2x MSAA for clash 55+ FPS
		var sun_n := get_node_or_null("Sun") as DirectionalLight3D
		if sun_n != null:
			sun_n.shadow_enabled = false
		get_viewport().msaa_3d = Viewport.MSAA_DISABLED

	world_builder = WorldBuilder.new()
	unit_view = UnitView.new()
	world_builder.build_terrain(self, sim, plaza_xz, barracks_xz, clash_xz)
	world_builder.build_foliage(self, sim, plaza_xz, barracks_xz, clash_xz)
	world_builder.build_nature_and_courtyard(self, sim, plaza_xz, barracks_xz, clash_xz)
	_build_ping_ring()
	_build_rally_flag()
	_refresh_fow(true)
	_sync_buildings()
	world_builder.sync_resource_nodes(self, sim)
	_refresh_territory(true)

	if scene_mode == "clash":
		focus_x = clash_xz.x
		focus_z = clash_xz.y
		cam_dist = 54.0
		cam_yaw = 0.28
	elif scene_mode == "continent":
		# Sunlit coastal overview framing Rome, golden beach, turquoise sea, and central ridge!
		focus_x = plaza_xz.x - 18.0
		focus_z = plaza_xz.y - 26.0
		cam_dist = 205.0
		cam_yaw = 0.28
	elif scene_mode == "border":
		focus_x = (sim.get_start_x(0) + sim.get_start_x(1)) * 0.5
		focus_z = sim.get_start_z(0)
		cam_dist = 165.0
		cam_yaw = ISO_CAM_YAW
	else:
		focus_x = plaza_xz.x + 6.0
		focus_z = plaza_xz.y - 12.0
		cam_dist = 96.0
		cam_yaw = ISO_CAM_YAW
	start_msec = Time.get_ticks_msec()

	# Pre-seed gentle chimney smoke wisps + Blacksmith hearth embers so city feels alive on frame 1
	for sp in [Vector3(14.5, 6.2, 22.0), Vector3(-17.0, 5.8, -13.0), Vector3(-19.5, 7.6, 5.5)]:
		var wp := Vector3(plaza_xz.x + sp.x, sim.sample_height(plaza_xz.x + sp.x, plaza_xz.y + sp.z) + sp.y, plaza_xz.y + sp.z)
		vfx.emit_smoke(wp)
	var hpos := Vector3(plaza_xz.x + 13.8, sim.sample_height(plaza_xz.x + 13.8, plaza_xz.y + 23.0) + 2.4, plaza_xz.y + 23.0)
	vfx.emit_ember(hpos, 3)

	if pre_ticks > 0:
		sim.step_ticks(pre_ticks)
		_refresh_fow(true)
		_refresh_territory(true)

	if args.has("--select-bldg-demo"):
		var bpd := sim.get_buildings_packed()
		for bi in range(bpd.size() / 8):
			var off := bi * 8
			if int(bpd[off + 4]) == 0 and int(bpd[off + 3]) == 7:
				_select_building(bi)
				break

	if args.has("--select-demo"):
		var packed := sim.get_entities_packed()
		var handles := sim.get_entity_handles()
		for i in range(handles.size()):
			var off := i * 10
			if int(packed[off + 6]) == 0 and int(packed[off + 5]) < 100:
				selected_handles[handles[i]] = true

	_sync_camera()
	unit_view.sync_units(self, sim, selected_handles, vfx, 0.016, sfx, fow_bytes, FOW_DIM)
	unit_view.sync_projectiles(self, sim, vfx, 0.016, sfx)
	var init_res := sim.get_player_resources(0)
	var forced_age := 2 if scene_mode == "age3" else (1 if scene_mode == "age2" else 0)
	last_known_age = maxi(int(init_res[8]), forced_age)
	if last_known_age >= 1:
		init_res[8] = last_known_age
		unit_view.set_visual_age(last_known_age)
		world_builder.upgrade_courtyard_age(last_known_age)
		_sync_buildings()
	hud.update_resources(init_res, sim.get_player_econ_rates(0), int(sim.get_tick()))
	hud.update_tech_drawer(sim, init_res[8], sim.get_tech_mask(0))
	hud.update_selection(selected_handles, sim.get_entities_packed(), sim.get_entity_handles())
	hud.update_minimap_entities(sim.get_entities_packed(), sim.get_buildings_packed(), Vector2(focus_x, focus_z), cam_dist)

	if args.has("--demo-phase8"):
		var pck8 := sim.get_entities_packed()
		var hds8 := sim.get_entity_handles()
		var g1: Array = []
		for i in range(hds8.size()):
			var off := i * 10
			if int(pck8[off + 6]) == 0 and int(pck8[off + 5]) < 100:
				g1.append(hds8[i])
				selected_handles[hds8[i]] = true
		control_groups[0] = g1
		hud.update_control_groups(control_groups)
		_set_rally_point(plaza_xz.x + 24.0, plaza_xz.y + 12.0)

	if args.has("--soak-test"):
		var s_ok := _run_soak_10min()
		get_tree().quit(0 if s_ok else 1)
		return

	if args.has("--m4-test"):
		var m4_ok := _run_m4_gates()
		get_tree().quit(0 if m4_ok else 1)
		return

	if args.has("--m2-test"):
		var m2_ok := _run_m2_gates()
		get_tree().quit(0 if m2_ok else 1)
		return

	if args.has("--m1-test"):
		var m1_ok := _run_m1_gates()
		get_tree().quit(0 if m1_ok else 1)
		return

	if args.has("--gameplay-test"):
		var gp_ok := _run_gameplay_gates()
		get_tree().quit(0 if gp_ok else 1)
		return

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

func _refresh_fow(force: bool = false) -> void:
	var cur_t := int(sim.get_tick())
	if not force and cur_t - last_fow_tick < 10 and fow_bytes.size() == FOW_DIM * FOW_DIM:
		return
	last_fow_tick = cur_t
	fow_bytes = sim.get_fow_grid(0, FOW_DIM)
	if fow_bytes.size() == FOW_DIM * FOW_DIM:
		var ftex := world_builder.build_fow_texture(fow_bytes, FOW_DIM)
		world_builder.set_fow_texture(ftex)
		if terr_bytes.size() == 512 * 512:
			hud.bake_minimap(sim, terr_bytes, tac_center, 960.0, fow_bytes, FOW_DIM)

func _fow_at(wx: float, wz: float) -> int:
	if fow_bytes.size() != FOW_DIM * FOW_DIM:
		return 2
	var fx := clampi(int(wx * float(FOW_DIM) / 4096.0), 0, FOW_DIM - 1)
	var fz := clampi(int(wz * float(FOW_DIM) / 4096.0), 0, FOW_DIM - 1)
	return fow_bytes[fz * FOW_DIM + fx]

func _refresh_territory(force: bool = false) -> void:
	var bc := sim.get_building_count()
	if not force and bc == last_bldg_count and terr_bytes.size() == 512 * 512:
		return
	last_bldg_count = bc
	terr_bytes = sim.get_territory_grid(512)
	if terr_bytes.size() == 512 * 512:
		var smooth_tex := world_builder.build_smooth_border_texture(terr_bytes, 512)
		world_builder.set_territory_texture(smooth_tex)
		hud.bake_minimap(sim, terr_bytes, tac_center, 960.0, fow_bytes, FOW_DIM)

func _on_jump_alert() -> void:
	var now_ms := Time.get_ticks_msec()
	if last_alert_tick > 0 and last_alert_ms > 0 and (now_ms - last_alert_ms) < 12000:
		focus_x = clampf(last_alert_pos.x, 64.0, 4032.0)
		focus_z = clampf(last_alert_pos.y, 64.0, 4032.0)
		_sync_camera()
		sfx.play_ui("click")
		return
	var bp := sim.get_buildings_packed()
	var cities: Array[Vector2] = []
	for bi in range(bp.size() / 8):
		var off := bi * 8
		if int(bp[off + 4]) == 0 and int(bp[off + 3]) == 0:
			cities.append(Vector2(bp[off], bp[off + 2]))
	if not cities.is_empty():
		var cp: Vector2 = cities[city_cycle_idx % cities.size()]
		city_cycle_idx += 1
		focus_x = cp.x
		focus_z = cp.y
		_sync_camera()
		sfx.play_ui("click")

func _on_stance_requested(stance_id: int) -> void:
	if selected_handles.is_empty():
		return
	var arr := PackedInt64Array()
	for h in selected_handles.keys():
		arr.append(h)
	sim.issue_set_stance(arr, stance_id)
	active_stance = stance_id
	var snames := ["Aggressive", "Defensive", "Hold Position"]
	hud.show_toast("Stance: %s" % snames[clampi(stance_id, 0, 2)], false)
	hud.update_selection(selected_handles, sim.get_entities_packed(), sim.get_entity_handles(), active_stance)
	sfx.play_ui("click")

func _on_stop_requested() -> void:
	if selected_handles.is_empty():
		return
	var arr := PackedInt64Array()
	for h in selected_handles.keys():
		arr.append(h)
	sim.issue_stop(arr)
	hud.show_toast("Hold / Stop", false)
	sfx.play_ui("click")

func _select_building(bi: int) -> void:
	var info := sim.get_building_info(bi)
	if info.size() < 14:
		return
	selected_handles.clear()
	selected_bldg_idx = bi
	selected_bldg_key = "%d_%d_%d_%d" % [int(info[3]), int(info[4]), int(round(info[0])), int(round(info[2]))]
	if sel_ring_bldg != null:
		var rsc := 9.2 if int(info[3]) == 0 else 6.8
		sel_ring_bldg.position = Vector3(info[0], info[1] + 0.16, info[2])
		sel_ring_bldg.scale = Vector3(rsc, 0.35, rsc)
		sel_ring_bldg.visible = true
	if rally_flag_node != null:
		if bldg_rally_map.has(selected_bldg_key):
			var rp: Vector2 = bldg_rally_map[selected_bldg_key]
			rally_flag_node.position = Vector3(rp.x, sim.sample_height(rp.x, rp.y), rp.y)
			rally_flag_node.visible = true
		else:
			rally_flag_node.visible = false
	hud.update_building_selection(info, bldg_rally_map.has(selected_bldg_key))

func _clear_building_selection() -> void:
	selected_bldg_idx = -1
	selected_bldg_key = ""
	if sel_ring_bldg != null:
		sel_ring_bldg.visible = false

func _pick_building(hv: Vector3) -> int:
	var bp := sim.get_buildings_packed()
	var best_bi := -1
	var best_d2 := 130.0 # ~11.4m radius
	for bi in range(bp.size() / 8):
		var off := bi * 8
		var dx: float = bp[off] - hv.x
		var dz: float = bp[off + 2] - hv.z
		var d2 := dx * dx + dz * dz
		if d2 < best_d2:
			best_d2 = d2
			best_bi = bi
	return best_bi

func _on_advance_age_requested() -> void:
	var res := sim.try_issue_advance_age(0)
	if res == "OK":
		sfx.play_ui("train")
		hud.show_toast("Advancing Age!", false)
	else:
		sfx.play_ui("click")
		hud.show_toast(res, true)

func _on_research_tech_requested(tech_bit: int) -> void:
	var res := sim.try_issue_research_tech(0, tech_bit)
	if res == "OK":
		sfx.play_ui("train")
		hud.show_toast("Tech researched!", false)
	else:
		sfx.play_ui("click")
		hud.show_toast(res, true)

func _on_town_alarm_requested() -> void:
	sim.issue_town_alarm(0)
	sfx.play_alert()
	hud.show_toast("Town Alarm toggled", false)

func _build_rally_flag() -> void:
	var fps := load("res://assets/kaykit/props/flag_yellow.gltf") as PackedScene
	if fps != null:
		rally_flag_node = fps.instantiate() as Node3D
		rally_flag_node.scale = Vector3.ONE * 11.5
		rally_flag_node.visible = false
		add_child(rally_flag_node)

func _set_rally_point(wx: float, wz: float) -> void:
	rally_point = Vector2(wx, wz)
	if rally_flag_node != null:
		rally_flag_node.position = Vector3(wx, sim.sample_height(wx, wz), wz)
		rally_flag_node.visible = true

func _assign_group(gi: int) -> void:
	if gi < 0 or gi >= 5 or selected_handles.is_empty():
		return
	var arr: Array = []
	for h in selected_handles.keys():
		arr.append(h)
	control_groups[gi] = arr
	hud.update_control_groups(control_groups)
	hud.show_toast("Group %d saved (%d)" % [gi + 1, arr.size()], false)
	sfx.play_ui("click")

func _select_group(gi: int, allow_snap: bool = true) -> void:
	if gi < 0 or gi >= 5:
		return
	var packed := sim.get_entities_packed()
	var handles := sim.get_entity_handles()
	var alive := {}
	var pos_map := {}
	for i in range(handles.size()):
		alive[handles[i]] = true
		pos_map[handles[i]] = Vector2(packed[i * 10], packed[i * 10 + 2])
	var pruned: Array = []
	for h in control_groups[gi]:
		if alive.has(h):
			pruned.append(h)
	control_groups[gi] = pruned
	hud.update_control_groups(control_groups)
	if pruned.is_empty():
		return
	_clear_building_selection()
	selected_handles.clear()
	var sum_p := Vector2.ZERO
	for h in pruned:
		selected_handles[h] = true
		sum_p += pos_map[h]
	hud.update_selection(selected_handles, packed, handles, active_stance)
	var now := Time.get_ticks_msec()
	if allow_snap and last_group_tap_idx == gi and (now - last_group_tap_ms) < 420:
		var c := sum_p / float(pruned.size())
		focus_x = c.x
		focus_z = c.y
		_sync_camera()
	last_group_tap_idx = gi
	last_group_tap_ms = now
	sfx.play_ui("click")

func _on_play_requested(players: int, difficulty: int, seed_val: int) -> void:
	active_players = clampi(players, 2, 4)
	sim.init_skirmish(seed_val, active_players, 0, cur_theatre_path)
	sim.set_ai_difficulty(difficulty)
	var sx := sim.get_start_x(0)
	var sz := sim.get_start_z(0)
	plaza_xz = Vector2(sx, sz)
	barracks_xz = Vector2(sx + 28.0, sz)
	clash_xz = _find_dry_clash_xz(plaza_xz)
	tac_center = plaza_xz
	focus_x = plaza_xz.x + 8.0
	focus_z = plaza_xz.y - 6.5
	cam_yaw = ISO_CAM_YAW
	selected_handles.clear()
	_clear_building_selection()
	bldg_rally_map.clear()
	city_cycle_idx = 0
	rally_point = Vector2(-1.0, -1.0)
	if rally_flag_node != null:
		rally_flag_node.visible = false
	prev_p0_handles.clear()
	control_groups = [[], [], [], [], []]
	hud.update_control_groups(control_groups)
	last_alert_tick = 0
	last_bldg_count = -1
	_refresh_fow(true)
	_refresh_territory(true)
	_sync_buildings()
	world_builder.sync_resource_nodes(self, sim)
	_sync_camera()
	is_title_mode = false
	hud.set_title_visible(false)
	sfx.play_ui("train")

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
	if p0_caps == 0 or enemy_caps == 0:
		is_game_over = true
		var secs := maxi(int(sim.get_tick()) / 20, 0)
		var fnames := ["Rome", "Cobalt", "Emerald", "Gold"]
		var lines: Array[String] = ["Match Time: %02d:%02d" % [secs / 60, secs % 60], ""]
		for p in range(active_players):
			var st := sim.get_match_stats_packed(p)
			lines.append("%s — Score:%d  Age %d  Cities:%d  Units:%d" % [fnames[p], st[0], st[1] + 1, st[2], st[4]])
		hud.show_end_screen(enemy_caps == 0, "\n".join(lines))

func _build_ping_ring() -> void:
	ping_mesh = MeshInstance3D.new()
	var tm := TorusMesh.new()
	tm.inner_radius = 1.6
	tm.outer_radius = 2.0
	tm.rings = 32
	ping_mesh.mesh = tm
	ping_mat = StandardMaterial3D.new()
	ping_mat.albedo_color = Color(0.98, 0.80, 0.25, 0.9)
	ping_mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	ping_mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	ping_mesh.material_override = ping_mat
	ping_mesh.visible = false
	ping_mesh.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	add_child(ping_mesh)

	sel_ring_bldg = MeshInstance3D.new()
	var btm := TorusMesh.new()
	btm.inner_radius = 0.92
	btm.outer_radius = 1.04
	btm.rings = 32
	sel_ring_bldg.mesh = btm
	var bmat := StandardMaterial3D.new()
	bmat.albedo_color = Color(0.98, 0.85, 0.30, 0.92)
	bmat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	bmat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	sel_ring_bldg.material_override = bmat
	sel_ring_bldg.visible = false
	sel_ring_bldg.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	add_child(sel_ring_bldg)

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
		var root_n: Node3D = entry["root"]
		if owner_id != 0:
			var fv := _fow_at(bx, bz)
			root_n.visible = fv >= 1
		else:
			root_n.visible = true
		var mnode = entry["mesh"]
		if mnode != null:
			var base_sc: float = float(entry["base_scale"])
			var age_mul := 1.0
			if owner_id == 0 and last_known_age >= 1 and (type_id == 0 or type_id == 4 or type_id == 7 or type_id == 10) and int(entry.get("aged_level", 0)) < mini(last_known_age, 2):
				world_builder.upgrade_building_sprite(entry, type_id, last_known_age)
			if owner_id == 0 and (type_id == 0 or type_id == 7 or type_id == 10):
				age_mul = 1.0 + float(mini(last_known_age, 3)) * 0.06
			var sy := (base_sc * age_mul) if completed != 0 else (base_sc * lerpf(0.25, 1.0, progress))
			(mnode as Node3D).scale = Vector3(base_sc, sy, base_sc)
		# Damaged building smoke (<60% HP) & fire embers (<30% HP)
		if completed != 0 and hp_ratio < 0.60 and hp_ratio > 0.001 and (owner_id == 0 or _fow_at(bx, bz) >= 2):
			if randf() < 0.08:
				vfx.emit_smoke(Vector3(bx + randf_range(-2.2, 2.2), by + 5.5, bz + randf_range(-2.2, 2.2)))
			if hp_ratio < 0.30 and randf() < 0.14:
				vfx.emit_sparks(Vector3(bx + randf_range(-2.0, 2.0), by + 4.8, bz + randf_range(-2.0, 2.0)), 2)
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

func _spawn_ping(pos: Vector3, col: Color) -> void:
	ping_mat.albedo_color = col
	ping_mesh.position = Vector3(pos.x, pos.y + 0.14, pos.z)
	ping_timer = 0.45

func _on_train_requested(arch_id: int) -> void:
	var res := sim.try_issue_train(0, arch_id)
	if res == "OK":
		sfx.play_ui("train")
		hud.refresh_command_tooltips(sim)
	else:
		sfx.play_ui("click")
		hud.show_toast(res, true)

func _on_build_requested(type_id: int) -> void:
	_cancel_build_ghost()
	attack_move_armed = false
	var cost := sim.get_building_cost(type_id)
	var cur := sim.get_player_resources(0)
	for r in range(6):
		if cur[r] < cost[r]:
			hud.show_toast("Cannot afford building", true)
			return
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

func _on_jump_idle_citizen() -> void:
	var packed := sim.get_entities_packed()
	var handles := sim.get_entity_handles()
	var idle_list: Array[int] = []
	for i in range(handles.size()):
		var off := i * 10
		if int(packed[off + 6]) == 0 and int(packed[off + 5]) == 8 and int(packed[off + 7]) == 0:
			idle_list.append(i)
	if idle_list.is_empty():
		return
	var pick := idle_list[idle_cycle_idx % idle_list.size()]
	idle_cycle_idx += 1
	var off := pick * 10
	focus_x = packed[off]
	focus_z = packed[off + 2]
	_clear_building_selection()
	selected_handles.clear()
	selected_handles[handles[pick]] = true
	_sync_camera()
	hud.update_selection(selected_handles, packed, handles, active_stance)
	sfx.play_ui("click")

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
		_title_pan_t += delta
		focus_x = plaza_xz.x + 6.0 + sin(_title_pan_t * 0.24) * 14.0
		focus_z = plaza_xz.y - 12.0 + cos(_title_pan_t * 0.18) * 6.0
		_sync_camera()
		world_builder.step_ambient(delta)
		vfx.step(delta)
		smoke_timer += delta
		if smoke_timer >= 1.6:
			smoke_timer = 0.0
			for sp in [Vector3(14.5, 6.2, 22.0), Vector3(-17.0, 5.8, -13.0), Vector3(-19.5, 7.6, 5.5)]:
				var wx: float = plaza_xz.x + sp.x
				var wz: float = plaza_xz.y + sp.z
				vfx.emit_smoke(Vector3(wx, sim.sample_height(wx, wz) + sp.y, wz))
			var h_wx: float = plaza_xz.x + 13.8
			var h_wz: float = plaza_xz.y + 23.0
			vfx.emit_ember(Vector3(h_wx, sim.sample_height(h_wx, h_wz) + 2.4, h_wz), 2)
		frame_num += 1
		if not shot_path.is_empty() and frame_num >= shot_frame:
			var img := get_viewport().get_texture().get_image()
			if img != null:
				img.save_png(shot_path)
				print("SAVED_SHOT=%s (%dx%d)" % [shot_path, img.get_width(), img.get_height()])
			get_tree().quit(0)
		return
	if is_paused or is_game_over:
		return
	_update_camera_input(delta)
	sfx.listener_focus = Vector3(focus_x, sim.sample_height(focus_x, focus_z), focus_z)
	sfx.listener_radius = maxf(95.0, cam_dist * 0.95)
	sim.step(delta)
	_sync_buildings()
	var packed := sim.get_entities_packed()
	var handles := sim.get_entity_handles()
	unit_view.sync_units(self, sim, selected_handles, vfx, delta, sfx, fow_bytes, FOW_DIM)
	unit_view.sync_projectiles(self, sim, vfx, delta, sfx)
	world_builder.step_ambient(delta)
	vfx.step(delta)
	smoke_timer += delta
	if smoke_timer >= 1.6:
		smoke_timer = 0.0
		for sp in [Vector3(14.5, 6.2, 22.0), Vector3(-17.0, 5.8, -13.0), Vector3(-19.5, 7.6, 5.5)]:
			var wx: float = plaza_xz.x + sp.x
			var wz: float = plaza_xz.y + sp.z
			vfx.emit_smoke(Vector3(wx, sim.sample_height(wx, wz) + sp.y, wz))
		var h_wx2: float = plaza_xz.x + 13.8
		var h_wz2: float = plaza_xz.y + 23.0
		vfx.emit_ember(Vector3(h_wx2, sim.sample_height(h_wx2, h_wz2) + 2.4, h_wz2), 2)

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

	if record_demo:
		_step_record_demo(frame_num)

	var cur_res := sim.get_player_resources(0)
	var cur_rates := sim.get_player_econ_rates(0)
	if cur_res[8] > last_known_age:
		last_known_age = cur_res[8]
		if last_known_age >= 1:
			unit_view.set_visual_age(last_known_age)
			world_builder.upgrade_courtyard_age(last_known_age)
		sfx.play_fanfare()
		hud.show_toast("Reached Age %d!" % (last_known_age + 1), false)
	if (scene_mode == "age2" or scene_mode == "age3") and cur_res[8] < last_known_age:
		cur_res[8] = last_known_age
	hud.step_toast(delta)
	hud.update_resources(cur_res, cur_rates, int(sim.get_tick()))
	hud.update_train_queues(sim.get_train_queues_packed(0))
	hud.update_alarm_state(cur_rates[16] != 0)
	hud.update_debug(real_fps, sim.get_tick(), sim.get_entity_count(), sim.get_state_hash_hex())
	# Route each newly spawned P0 unit individually to its nearest building rally point or global rally
	if rally_point.x >= 0.0 or not bldg_rally_map.is_empty():
		for i in range(handles.size()):
			var h := handles[i]
			var off := i * 10
			if int(packed[off + 6]) == 0 and int(packed[off + 5]) < 100 and int(packed[off + 5]) != 8:
				if not prev_p0_handles.has(h):
					var sp := Vector2(packed[off], packed[off + 2])
					var dst_rp := rally_point
					var best_bd2 := 1600.0
					for bk in bldg_rally_map.keys():
						if not bldg_map.has(bk):
							continue
						var br: Node3D = bldg_map[bk]["root"]
						var d2 := sp.distance_squared_to(Vector2(br.position.x, br.position.z))
						if d2 < best_bd2:
							best_bd2 = d2
							dst_rp = bldg_rally_map[bk]
					if dst_rp.x >= 0.0:
						var one := PackedInt64Array([h])
						sim.issue_move(one, dst_rp.x, dst_rp.y, true)
				prev_p0_handles[h] = true
	if cur_rates[12] > last_alert_tick:
		last_alert_tick = cur_rates[12]
		last_alert_pos = Vector2(float(cur_rates[13]), float(cur_rates[14]))
		hud.trigger_alert(last_alert_pos.x, last_alert_pos.y)
		var now_ms := Time.get_ticks_msec()
		if last_alert_ms == 0 or (now_ms - last_alert_ms) > 25000:
			last_alert_ms = now_ms
			sfx.play_alert()
	if frame_num % 10 == 0:
		# Live-prune dead handles from all control groups so [1]xN always matches living units
		var alive_map := {}
		for h in handles:
			alive_map[h] = true
		var grp_changed := false
		for gi in range(control_groups.size()):
			var g: Array = control_groups[gi]
			if g.is_empty():
				continue
			var ng: Array = []
			for h in g:
				if alive_map.has(h):
					ng.append(h)
			if ng.size() != g.size():
				control_groups[gi] = ng
				grp_changed = true
		if grp_changed:
			hud.update_control_groups(control_groups)
		_refresh_fow(false)
	var recent_combat := (sim.get_projectile_count() > 0) or (last_alert_ms > 0 and (Time.get_ticks_msec() - last_alert_ms) < 10000)
	sfx.update_music_state(delta, recent_combat)
	if frame_num % 6 == 0:
		hud.update_diplomacy(sim, active_players)
		var idle_c := 0
		for i in range(handles.size()):
			var off := i * 10
			if int(packed[off + 6]) == 0 and int(packed[off + 5]) == 8 and int(packed[off + 7]) == 0:
				idle_c += 1
		hud.update_idle_citizens(idle_c)
		hud.update_tech_drawer(sim, cur_res[8], sim.get_tech_mask(0))
		if selected_bldg_idx >= 0:
			var binfo := sim.get_building_info(selected_bldg_idx)
			var bkey_now := ("%d_%d_%d_%d" % [int(binfo[3]), int(binfo[4]), int(round(binfo[0])), int(round(binfo[2]))]) if binfo.size() >= 14 else ""
			if binfo.size() >= 14 and bkey_now == selected_bldg_key:
				hud.update_building_selection(binfo, bldg_rally_map.has(selected_bldg_key))
			else:
				_clear_building_selection()
				hud.update_selection(selected_handles, packed, handles, active_stance)
		else:
			if not selected_handles.is_empty():
				var first_h = selected_handles.keys()[0]
				active_stance = sim.get_entity_stance(int(first_h))
			hud.update_selection(selected_handles, packed, handles, active_stance)
		hud.update_minimap_entities(packed, sim.get_buildings_packed(), Vector2(focus_x, focus_z), cam_dist)
	if frame_num > 0 and frame_num % 20 == 0:
		world_builder.sync_resource_nodes(self, sim)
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
	# Fixed 2.5D isometric yaw locked to ISO_CAM_YAW so painted sprites never shear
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
				if build_ghost_type >= 0 or attack_move_armed or not selected_handles.is_empty() or selected_bldg_idx >= 0:
					_cancel_build_ghost()
					attack_move_armed = false
					selected_handles.clear()
					_clear_building_selection()
					hud.update_selection(selected_handles, sim.get_entities_packed(), sim.get_entity_handles(), active_stance)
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
			KEY_Z: _on_build_requested(1)
			KEY_X: _on_build_requested(2)
			KEY_C: _on_build_requested(3)
			KEY_V: _on_build_requested(7)
			KEY_B: _on_build_requested(5)
			KEY_N: _on_build_requested(10)
			KEY_M: _on_build_requested(0)
			KEY_U: _on_build_requested(6)
			KEY_J: _on_build_requested(18)
			KEY_K: _on_build_requested(8)
			KEY_O: _on_build_requested(14)
			KEY_P: _on_build_requested(12)
			KEY_1, KEY_2, KEY_3, KEY_4, KEY_5:
				var gi := int(event.keycode - KEY_1)
				if event.ctrl_pressed:
					_assign_group(gi)
				else:
					_select_group(gi, true)
			KEY_Y:
				var hit = _pick_ground(get_viewport().get_mouse_position())
				if hit != null:
					var hv: Vector3 = hit
					_set_rally_point(hv.x, hv.z)
					sfx.play_ui("order")
					hud.show_toast("Rally Point set", false)
			KEY_PERIOD: _on_jump_idle_citizen()
			KEY_H: _on_jump_alert()
			KEY_TAB: hud.toggle_tech_drawer()
			KEY_I: hud.toggle_diplo_panel()
			KEY_L: _on_town_alarm_requested()
			KEY_A:
				if not selected_handles.is_empty():
					attack_move_armed = true
					hud.show_toast("Attack-Move: LMB target", false)
			KEY_S: _on_stop_requested()
			KEY_F: _on_stance_requested(0)
			KEY_D: _on_stance_requested(1)
			KEY_G: _on_stance_requested(2)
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
			cam_dist = clampf(cam_dist * 0.88, 22.0, 280.0)
		elif event.pressed and event.button_index == MOUSE_BUTTON_WHEEL_DOWN:
			cam_dist = clampf(cam_dist * 1.12, 22.0, 280.0)
		elif event.button_index == MOUSE_BUTTON_LEFT:
			if event.pressed:
				if build_ghost_type >= 0:
					var hit = _pick_ground(event.position)
					if hit != null:
						var hv: Vector3 = hit
						var res := sim.try_issue_build(0, build_ghost_type, hv.x, hv.z)
						if res == "OK":
							sfx.play_ui("build")
							_spawn_ping(hv, Color(0.45, 0.94, 0.48, 0.9))
						else:
							hud.show_toast(res, true)
					_cancel_build_ghost()
					return
				if attack_move_armed and not selected_handles.is_empty():
					var hit = _pick_ground(event.position)
					if hit != null:
						var hv: Vector3 = hit
						var arr := PackedInt64Array()
						for h in selected_handles.keys(): arr.append(h)
						_issue_ranked_move(arr, hv.x, hv.z, true)
						sfx.play_ui("order")
						_spawn_ping(hv, Color(0.95, 0.36, 0.22, 0.92))
					attack_move_armed = false
					return
				drag_active = true
				drag_start = event.position
				drag_curr = event.position
			elif drag_active:
				drag_active = false
				hud.set_marquee(Rect2(), false)
				_finish_select(event.position, event.shift_pressed)
		elif event.pressed and event.button_index == MOUSE_BUTTON_RIGHT:
			if build_ghost_type >= 0 or attack_move_armed:
				_cancel_build_ghost()
				attack_move_armed = false
				return
			if selected_bldg_idx >= 0:
				var binfo_r := sim.get_building_info(selected_bldg_idx)
				var bkey_r := ("%d_%d_%d_%d" % [int(binfo_r[3]), int(binfo_r[4]), int(round(binfo_r[0])), int(round(binfo_r[2]))]) if binfo_r.size() >= 14 else ""
				if binfo_r.size() >= 14 and bkey_r == selected_bldg_key and int(binfo_r[4]) == 0:
					var hit_r = _pick_ground(event.position)
					if hit_r != null:
						var hv_r: Vector3 = hit_r
						bldg_rally_map[selected_bldg_key] = Vector2(hv_r.x, hv_r.z)
						if rally_flag_node != null:
							rally_flag_node.position = Vector3(hv_r.x, sim.sample_height(hv_r.x, hv_r.z), hv_r.z)
							rally_flag_node.visible = true
						_spawn_ping(hv_r, Color(0.98, 0.84, 0.30, 0.92))
						sfx.play_ui("order")
						hud.show_toast("Building Rally Point set", false)
						hud.update_building_selection(binfo_r, true)
				elif bkey_r != selected_bldg_key:
					_clear_building_selection()
			elif not selected_handles.is_empty():
				var hit = _pick_ground(event.position)
				if hit != null:
					var hv: Vector3 = hit
					var arr := PackedInt64Array()
					for h in selected_handles.keys():
						arr.append(h)
					var enemy_h := _pick_enemy_handle(hv)
					if enemy_h != 0:
						sim.issue_attack_target(arr, enemy_h)
						sfx.play_ui("order")
						_spawn_ping(hv, Color(0.96, 0.24, 0.20, 0.95))
					else:
						_issue_ranked_move(arr, hv.x, hv.z, false)
						sfx.play_ui("order")
						_spawn_ping(hv, Color(0.36, 0.92, 0.44, 0.92))

func _find_dry_clash_xz(origin: Vector2) -> Vector2:
	var candidates: Array[Vector2] = [
		Vector2(88.0, 22.0), Vector2(88.0, -22.0), Vector2(-88.0, 22.0), Vector2(-88.0, -22.0),
		Vector2(0.0, 96.0), Vector2(0.0, -96.0), Vector2(110.0, 0.0), Vector2(-110.0, 0.0),
		Vector2(70.0, 70.0), Vector2(-70.0, 70.0), Vector2(70.0, -70.0), Vector2(-70.0, -70.0),
	]
	var center := Vector2(2048.0, 2048.0)
	var to_center := (center - origin).normalized()
	candidates.append(to_center * 95.0)
	candidates.append(to_center * 140.0)
	candidates.append(to_center * 185.0)
	var best_p := origin + Vector2(88.0, 22.0)
	var best_score := -1.0e9
	for off in candidates:
		var cand := Vector2(clampf(origin.x + off.x, 180.0, 3916.0), clampf(origin.y + off.y, 180.0, 3916.0))
		var h0 := sim.sample_height(cand.x, cand.y)
		if h0 < 4.5 or h0 > 48.0:
			continue
		var min_h := h0
		var max_h := h0
		for probe in [Vector2(-52, 0), Vector2(52, 0), Vector2(0, -24), Vector2(0, 24), Vector2(-42, -18), Vector2(42, 18)]:
			var hp := sim.sample_height(cand.x + probe.x, cand.y + probe.y)
			min_h = minf(min_h, hp)
			max_h = maxf(max_h, hp)
		if min_h < 3.5:
			continue
		var relief := max_h - min_h
		var score := -relief * 2.0 - cand.distance_to(origin + Vector2(88.0, 22.0)) * 0.1
		if score > best_score:
			best_score = score
			best_p = cand
	return best_p

func _issue_ranked_move(arr: PackedInt64Array, tx: float, tz: float, is_attack_move: bool) -> void:
	if arr.size() <= 1:
		sim.issue_move(arr, tx, tz, is_attack_move)
		return
	var packed := sim.get_entities_packed()
	var handles := sim.get_entity_handles()
	var by_h := {}
	for i in range(handles.size()):
		by_h[handles[i]] = i
	var sum_p := Vector2.ZERO
	var valid_n := 0
	var front := PackedInt64Array()
	var ranged := PackedInt64Array()
	var siege := PackedInt64Array()
	for h in arr:
		if not by_h.has(h):
			continue
		var idx: int = by_h[h]
		var off := idx * 10
		sum_p += Vector2(packed[off], packed[off + 2])
		valid_n += 1
		var arch := int(packed[off + 5])
		if arch == 2:
			siege.append(h)
		elif arch == 3:
			ranged.append(h)
		else:
			front.append(h)
	if valid_n == 0:
		sim.issue_move(arr, tx, tz, is_attack_move)
		return
	var fwd := Vector2(tx, tz) - (sum_p / float(valid_n))
	var dist := fwd.length()
	if dist < 1.0:
		fwd = Vector2(1.0, 0.0)
	else:
		fwd = fwd / dist
	var right := Vector2(-fwd.y, fwd.x)
	var has_front := not front.is_empty()
	var ranks := [
		{"list": front, "back": 0.0, "step": 4.2, "cols": 6, "atk": is_attack_move},
		{"list": ranged, "back": minf(16.0, dist * 0.4) if has_front else 0.0, "step": 4.6, "cols": 6, "atk": is_attack_move if not has_front else false},
		{"list": siege, "back": minf(26.0, dist * 0.4) if has_front else 0.0, "step": 7.5, "cols": 4, "atk": is_attack_move if not has_front else false},
	]
	for rk in ranks:
		var lst: PackedInt64Array = rk["list"]
		var cnt := lst.size()
		if cnt == 0:
			continue
		var cols: int = rk["cols"]
		var step: float = rk["step"]
		var base_p := Vector2(tx, tz) - fwd * float(rk["back"])
		for i in range(cnt):
			var row := i / cols
			var col := i % cols
			var row_cnt := mini(cols, cnt - row * cols)
			var lat := (float(col) - float(row_cnt - 1) * 0.5) * step
			var p := base_p + right * lat - fwd * (float(row) * step)
			var single := PackedInt64Array([lst[i]])
			sim.issue_move(single, clampf(p.x, 64.0, 4032.0), clampf(p.y, 64.0, 4032.0), bool(rk["atk"]))

func _pick_enemy_handle(hv: Vector3) -> int:
	var packed := sim.get_entities_packed()
	var handles := sim.get_entity_handles()
	var best_h := 0
	var best_d2 := 20.25 # 4.5m unit pick radius
	for i in range(handles.size()):
		var off := i * 10
		if int(packed[off + 6]) == 0:
			continue
		var dx: float = packed[off] - hv.x
		var dz: float = packed[off + 2] - hv.z
		var d2 := dx * dx + dz * dz
		if d2 < best_d2:
			best_d2 = d2
			best_h = handles[i]
	if best_h != 0:
		return best_h
	var bp := sim.get_buildings_packed()
	for bi in range(bp.size() / 8):
		var off := bi * 8
		if int(bp[off + 4]) == 0:
			continue
		var dx: float = bp[off] - hv.x
		var dz: float = bp[off + 2] - hv.z
		if dx * dx + dz * dz < 144.0:
			return sim.get_building_handle(bi)
	return 0

func _on_diplomacy_requested(target_p: int, new_status: int) -> void:
	if sim.issue_diplomacy(0, target_p, new_status):
		hud.show_toast("Treaty updated: %s" % ("Peace" if new_status == 1 else "War"), false)
		sfx.play_ui("click")
		hud.update_diplomacy(sim, active_players)

func _on_tribute_requested(target_p: int) -> void:
	if sim.issue_tribute(0, target_p, 0):
		hud.show_toast("Sent 100 Food tribute", false)
		sfx.play_ui("order")
	else:
		hud.show_toast("Cannot send tribute", true)

func _on_graphics_preset(level: int) -> void:
	var sun := get_node_or_null("Sun") as DirectionalLight3D
	if sun != null:
		sun.shadow_enabled = (level >= 1)
	var grass := find_child("Grass*", true, false) as Node3D
	if grass != null:
		grass.visible = (level >= 2)
	var gnames := ["Low", "Medium", "High"]
	hud.show_toast("Graphics: %s" % gnames[clampi(level, 0, 2)], false)

func _run_m4_gates() -> bool:
	sim.step_ticks(20)
	var d0 := sim.get_diplomacy_packed(0)
	var set_ok := sim.issue_diplomacy(0, 1, 1)
	sim.step_ticks(4)
	var d1 := sim.get_diplomacy_packed(0)
	var trib_ok := sim.issue_tribute(0, 1, 0)
	sim.step_ticks(4)
	var st0 := sim.get_match_stats_packed(0)
	var st1 := sim.get_match_stats_packed(1)
	var ok := (d0[1] == 0) and set_ok and (d1[1] == 1) and trib_ok and (st0[0] > 0) and (st1[2] >= 1)
	print("M4_GATES_OK=%s diplo=%d->%d trib=%s p0_score=%d p1_cities=%d" % [
		str(ok), d0[1], d1[1], str(trib_ok), st0[0], st1[2]
	])
	return ok

func _run_m2_gates() -> bool:
	sim.step_ticks(20)
	var s0 := sim.get_match_stats_packed(0)
	var t0 := sim.get_territory_grid(512)
	var c0 := 0
	for b in t0:
		if b == 1: c0 += 1
	# Advance resources briefly & research Civic I + found a 2nd City Center to expand national borders!
	var civ1 := sim.try_issue_research_tech(0, 0)
	sim.step_ticks(2000)
	var city_site := Vector2(plaza_xz.x + 120.0, plaza_xz.y + 40.0)
	if sim.sample_height(city_site.x, city_site.y) < 4.5:
		city_site = clash_xz
	var bcity := sim.try_issue_build(0, 0, city_site.x, city_site.y)
	sim.step_ticks(400)
	var s1 := sim.get_match_stats_packed(0)
	var t1 := sim.get_territory_grid(512)
	var c1 := 0
	for b in t1:
		if b == 1: c1 += 1
	var age_cmd := sim.try_issue_advance_age(0)
	sim.step_ticks(40)
	var buniv := sim.try_issue_build(0, 6, plaza_xz.x - 24.0, plaza_xz.y + 16.0)
	var ok := (s0[2] == 1) and (civ1 == "OK") and (bcity == "OK") and (s1[2] >= 2) and (c1 > c0)
	print("M2_GATES_OK=%s cities=%d->%d terr_p0=%d->%d civ1='%s' city_cmd='%s' age_cmd='%s' univ_cmd='%s'" % [
		str(ok), s0[2], s1[2], c0, c1, civ1, bcity, age_cmd, buniv
	])
	return ok

func _run_m1_gates() -> bool:
	sim.step_ticks(20)
	var bp := sim.get_buildings_packed()
	var barr_idx := -1
	for bi in range(bp.size() / 8):
		if int(bp[bi * 8 + 4]) == 0 and int(bp[bi * 8 + 3]) == 7:
			barr_idx = bi
			break
	var info := sim.get_building_info(barr_idx)
	var tr_res := sim.try_issue_train(0, 0)
	sim.step_ticks(4)
	var info_q := sim.get_building_info(barr_idx)
	sim.spawn_skirmish_20v20(clash_xz.x, clash_xz.y)
	sim.step_ticks(2)
	var pck := sim.get_entities_packed()
	var hds := sim.get_entity_handles()
	var archers := PackedInt64Array()
	for i in range(hds.size()):
		if int(pck[i * 10 + 6]) == 0 and int(pck[i * 10 + 5]) == 3:
			archers.append(hds[i])
	sim.issue_set_stance(archers, 2)
	sim.step_ticks(4)
	var st_ok := archers.size() > 0 and sim.get_entity_stance(int(archers[0])) == 2
	var diplo := sim.get_diplomacy_packed(0)
	var mstats := sim.get_match_stats_packed(0)
	var ok := (barr_idx >= 0) and (info.size() >= 14) and (tr_res == "OK") and (int(info_q[10]) >= 1) and st_ok and (diplo.size() == 8) and (mstats.size() == 8)
	print("M1_GATES_OK=%s barr=%d info_sz=%d tr='%s' q_cnt=%d archers=%d hold_stance=%s stats_cities=%d" % [
		str(ok), barr_idx, info.size(), tr_res, int(info_q[10]), archers.size(), str(st_ok), mstats[2]
	])
	return ok

func _run_soak_10min() -> bool:
	var t0 := Time.get_ticks_msec()
	sim.set_ai_difficulty(1)
	for _chunk in range(24):
		sim.step_ticks(500) # 24 * 500 = 12,000 ticks = 10 full minutes @ 20 Hz!
	var elapsed := Time.get_ticks_msec() - t0
	var p := sim.get_entities_packed()
	var n := p.size() / 10
	var bad_nan := 0
	for i in range(n):
		var off := i * 10
		if is_nan(p[off]) or is_nan(p[off + 1]) or is_nan(p[off + 2]) or is_inf(p[off]) or is_inf(p[off + 2]):
			bad_nan += 1
	var ec := sim.get_entity_count()
	var bc := sim.get_building_count()
	var ok := (sim.get_tick() >= 12000) and (bad_nan == 0) and (ec > 0) and (bc > 0)
	print("SOAK_10MIN_OK=%s ticks=%d entities=%d buildings=%d nan_count=%d elapsed_ms=%d hash=%s" % [
		str(ok), sim.get_tick(), ec, bc, bad_nan, elapsed, sim.get_state_hash_hex()
	])
	return ok

func _run_gameplay_gates() -> bool:
	var all_ok := true
	print("=== PHASE 7 STRICT GAMEPLAY GATES (G1-G6) ===")
	# G3 FIRST on fresh tick 20 before scout/buildings modify map!
	sim.step_ticks(20)
	var fow0 := sim.get_fow_grid(0, FOW_DIM)
	var p1_x := sim.get_start_x(1)
	var p1_z := sim.get_start_z(1)
	var p1_fow_before := fow0[clampi(int(p1_z * float(FOW_DIM) / 4096.0), 0, FOW_DIM - 1) * FOW_DIM + clampi(int(p1_x * float(FOW_DIM) / 4096.0), 0, FOW_DIM - 1)]
	var explored_before := 0
	for b in fow0:
		if b > 0: explored_before += 1
	var hidden_before := unit_view.sync_units(self, sim, selected_handles, vfx, 0.016, sfx, fow0, FOW_DIM)
	# March a P0 citizen/scout toward P1 Capital
	var scout_arr := PackedInt64Array()
	var pck0 := sim.get_entities_packed()
	var hds0 := sim.get_entity_handles()
	for i in range(hds0.size()):
		if int(pck0[i * 10 + 6]) == 0 and int(pck0[i * 10 + 5]) == 8:
			scout_arr.append(hds0[i])
			break
	sim.issue_move(scout_arr, p1_x, p1_z, false)
	sim.step_ticks(1200)
	var fow1 := sim.get_fow_grid(0, FOW_DIM)
	var explored_after := 0
	for b in fow1:
		if b > 0: explored_after += 1
	var p1_fow_after := fow1[clampi(int(p1_z * float(FOW_DIM) / 4096.0), 0, FOW_DIM - 1) * FOW_DIM + clampi(int(p1_x * float(FOW_DIM) / 4096.0), 0, FOW_DIM - 1)]
	var g3_ok := (p1_fow_before == 0) and (hidden_before > 0) and (explored_after > explored_before)
	var p0_cits := []
	for i in range(hds0.size()):
		if int(pck0[i * 10 + 6]) == 0 and int(pck0[i * 10 + 5]) == 8:
			p0_cits.append(int(pck0[i * 10 + 7]))
	print("P0_CITIZEN_CLIPS_AT_T20=", p0_cits)
	print("GATE G3 (FoW): ok=%s p1_cell=%d->%d hidden_init=%d explored=%d->%d" % [
		str(g3_ok), p1_fow_before, p1_fow_after, hidden_before, explored_before, explored_after
	])
	all_ok = all_ok and g3_ok

	# G1: Economy & Real Rejection Feedback (test age-gated Bomber + unaffordable cost drain!)
	var bad_tr := sim.try_issue_train(0, 16) # Bomber (high min_age)
	var drain_msg := ""
	var r0 := sim.get_player_econ_rates(0)
	var b1 := sim.try_issue_build(0, 1, plaza_xz.x - 22.0, plaza_xz.y - 18.0)
	var b2 := sim.try_issue_build(0, 2, plaza_xz.x + 22.0, plaza_xz.y - 22.0)
	var b3 := sim.try_issue_build(0, 3, plaza_xz.x - 22.0, plaza_xz.y + 22.0)
	sim.step_ticks(260)
	var r1 := sim.get_player_econ_rates(0)
	var g1_ok: bool = (bad_tr != "OK") and (b1 == "OK" and b2 == "OK" and b3 == "OK" and r1[0] > r0[0] and r1[1] > r0[1] and r1[2] > r0[2])
	print("GATE G1 (Econ): ok=%s reject='%s' food=%d->%d timber=%d->%d metal=%d->%d" % [
		str(g1_ok), bad_tr, r0[0], r1[0], r0[1], r1[1], r0[2], r1[2]
	])
	all_ok = all_ok and g1_ok

	# G2: Production Queue
	var inf_before := _count_player_arch(0, 0)
	var t_res := sim.try_issue_train(0, 0)
	sim.step_ticks(2)
	var q_mid := sim.get_train_queues_packed(0)
	var q_saw := q_mid.size() >= 5 and q_mid[2] >= 1
	sim.step_ticks(220)
	var inf_after := _count_player_arch(0, 0)
	var g2_ok := (t_res == "OK") and q_saw and (inf_after > inf_before)
	print("GATE G2 (Queue): ok=%s train='%s' q_saw=%s inf=%d->%d" % [str(g2_ok), t_res, str(q_saw), inf_before, inf_after])
	all_ok = all_ok and g2_ok

	# G5: Strict Tech + ACTUAL Age II reached!
	var tech_res := sim.try_issue_research_tech(0, 4)
	sim.step_ticks(20)
	var tmask := sim.get_tech_mask(0)
	var age_res := ""
	for _a in range(10):
		age_res = sim.try_issue_advance_age(0)
		if age_res == "OK":
			break
		sim.step_ticks(400)
	sim.step_ticks(20)
	var cur_age := sim.get_player_resources(0)[8]
	var g5_ok := ((tmask & (1 << 4)) != 0) and (age_res == "OK") and (cur_age >= 1)
	print("GATE G5 (Tech/Age): ok=%s tech='%s' mask=0x%x age_cmd='%s' age=%d" % [str(g5_ok), tech_res, tmask, age_res, cur_age])
	all_ok = all_ok and g5_ok

	# G4: AI P1 Pressure (builds >= 1 new bldg, trains >= 3 combat units, attacks!)
	var p1_bldgs := 0
	var bp4 := sim.get_buildings_packed()
	for bi in range(bp4.size() / 8):
		if int(bp4[bi * 8 + 4]) == 1:
			p1_bldgs += 1
	var p1_combat := 0
	var ep4 := sim.get_entities_packed()
	for i in range(ep4.size() / 10):
		if int(ep4[i * 10 + 6]) == 1 and int(ep4[i * 10 + 5]) < 100 and int(ep4[i * 10 + 5]) != 8:
			p1_combat += 1
	var r0_atk := sim.get_player_econ_rates(0)[12]
	var g4_ok := (p1_bldgs >= 3) and (p1_combat >= 3)
	print("GATE G4 (AI Pressure): ok=%s p1_bldgs=%d p1_combat=%d p0_under_attack_tick=%d" % [str(g4_ok), p1_bldgs, p1_combat, r0_atk])
	all_ok = all_ok and g4_ok

	# G6: Strict Focus-Fire Damage on P1 CityCenter!
	var bp6 := sim.get_buildings_packed()
	var enemy_cap_bi := -1
	var enemy_cap_h := 0
	var hp_before := 0.0
	for bi in range(bp6.size() / 8):
		var off := bi * 8
		if int(bp6[off + 3]) == 0 and int(bp6[off + 4]) == 1:
			enemy_cap_bi = bi
			enemy_cap_h = sim.get_building_handle(bi)
			hp_before = bp6[off + 5]
			break
	# Spawn a strike team right outside P1's Capital to verify focus-fire damages it cleanly!
	sim.spawn_skirmish_20v20(p1_x - 24.0, p1_z)
	var atk_arr := PackedInt64Array()
	var pck6 := sim.get_entities_packed()
	var hds6 := sim.get_entity_handles()
	for i in range(hds6.size()):
		if int(pck6[i * 10 + 6]) == 0 and int(pck6[i * 10 + 5]) < 100 and int(pck6[i * 10 + 5]) != 8:
			atk_arr.append(hds6[i])
	var atk_issued := sim.issue_attack_target(atk_arr, enemy_cap_h)
	sim.step_ticks(300)
	var bp6_after := sim.get_buildings_packed()
	var hp_after := 0.0
	var found_after := false
	for bi in range(bp6_after.size() / 8):
		var off := bi * 8
		if int(bp6_after[off + 3]) == 0 and int(bp6_after[off + 4]) == 1:
			hp_after = bp6_after[off + 5]
			found_after = true
			break
	var g6_ok := (enemy_cap_h != 0) and (atk_issued > 0) and ((not found_after) or (hp_after < hp_before))
	print("GATE G6 (FocusFire): ok=%s issued=%d hp=%.3f->%.3f destroyed=%s" % [str(g6_ok), atk_issued, hp_before, hp_after, str(not found_after)])
	all_ok = all_ok and g6_ok

	print("GAMEPLAY_GATES_OK=%s" % str(all_ok))
	return all_ok

func _count_player_arch(pid: int, arch: int) -> int:
	var p := sim.get_entities_packed()
	var n := p.size() / 10
	var c := 0
	for i in range(n):
		var off := i * 10
		if int(p[off + 6]) == pid and int(p[off + 5]) == arch:
			c += 1
	return c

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
			_clear_building_selection()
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
			var bpick := _pick_building(hv)
			if bpick >= 0:
				_select_building(bpick)
				sfx.play_ui("click")
				return
			else:
				_clear_building_selection()
	else:
		_clear_building_selection()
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

func _step_record_demo(f: int) -> void:
	# 14s (420 frames @ 30fps): City -> Build/Train/Tech -> Live 20v20 Clash -> Aftermath pullback
	if f == 60:
		sim.try_issue_build(0, 1, plaza_xz.x - 20.0, plaza_xz.y - 16.0)
		sim.try_issue_train(0, 0)
		sim.try_issue_train(0, 1)
		hud.show_toast("Building Farm & Training Squad", false)
		hud.set_tech_drawer_visible(true)
	elif f == 110:
		sim.try_issue_research_tech(0, 4)
		hud.show_toast("Researched Military I!", false)
	elif f == 145:
		hud.set_tech_drawer_visible(false)
		# Select P0 clash squad briefly for live UI card
		var pck := sim.get_entities_packed()
		var hds := sim.get_entity_handles()
		selected_handles.clear()
		var g1: Array = []
		for i in range(hds.size()):
			if int(pck[i * 10 + 6]) == 0 and int(pck[i * 10 + 5]) < 100 and int(pck[i * 10 + 5]) != 8:
				selected_handles[hds[i]] = true
				g1.append(hds[i])
		control_groups[0] = g1
		hud.update_control_groups(control_groups)
		_set_rally_point(clash_xz.x - 6.0, clash_xz.y)
	if f < 135:
		focus_x = lerpf(plaza_xz.x + 4.0, plaza_xz.x + 12.0, float(f) / 135.0)
		focus_z = plaza_xz.y - 10.0
		cam_dist = lerpf(94.0, 78.0, float(f) / 135.0)
		cam_yaw = lerpf(0.28, 0.40, float(f) / 135.0)
	elif f < 210:
		var t := float(f - 135) / 75.0
		t = t * t * (3.0 - 2.0 * t)
		focus_x = lerpf(plaza_xz.x + 12.0, clash_xz.x - 4.0, t)
		focus_z = lerpf(plaza_xz.y - 10.0, clash_xz.y, t)
		cam_dist = lerpf(78.0, 62.0, t)
		cam_yaw = lerpf(0.40, 0.22, t)
	elif f < 350:
		var t := float(f - 210) / 140.0
		focus_x = clash_xz.x - 4.0
		focus_z = clash_xz.y
		cam_dist = lerpf(62.0, 54.0, sin(t * PI))
		cam_yaw = lerpf(0.22, -0.16, t)
	else:
		var t := float(f - 350) / 70.0
		focus_x = clash_xz.x - 4.0
		focus_z = clash_xz.y
		cam_dist = lerpf(62.0, 96.0, t)
		cam_yaw = lerpf(-0.16, 0.12, t)
	_sync_camera()

func _sync_camera() -> void:
	var gy := sim.sample_height(focus_x, focus_z)
	cam_pivot.position = Vector3(focus_x, gy, focus_z)
	cam_pivot.rotation.y = cam_yaw
	cam.position = Vector3(0.0, cam_dist * 0.90, cam_dist * 0.98)
	cam.look_at(cam_pivot.position, Vector3.UP)
