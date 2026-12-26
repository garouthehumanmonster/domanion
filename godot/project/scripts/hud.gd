class_name RtsHud
extends CanvasLayer

signal train_requested(arch_id: int)
signal build_requested(type_id: int)
signal minimap_clicked(world_x: float, world_z: float)
signal play_requested(players: int, difficulty: int, seed_val: int)
signal resume_requested()
signal restart_requested()
signal toggle_edge_scroll_requested()
signal toggle_audio_requested()
signal quit_requested()
signal idle_citizen_requested()
signal alert_jump_requested()
signal advance_age_requested()
signal research_tech_requested(tech_bit: int)
signal town_alarm_requested()
signal group_select_requested(group_idx: int)
signal stance_requested(stance_id: int)
signal stop_requested()
signal diplomacy_requested(target_player: int, new_status: int)
signal tribute_requested(target_player: int)
signal graphics_preset_requested(level: int)
signal music_vol_requested(vol: float)
signal sfx_vol_requested(vol: float)

const WORLD_SIZE := 4096.0
const MINIMAP_PX := 204.0
const TEAM_COLORS := [
	Color(0.88, 0.24, 0.22),
	Color(0.26, 0.50, 0.94),
	Color(0.24, 0.72, 0.34),
	Color(0.92, 0.74, 0.22),
]

var _res_values: Array[Label] = []
var _age_label: Label
var _clock_label: Label
var _idle_btn: Button
var _alert_btn: Button
var _alert_timer: float = 0.0
var _alert_world_pos := Vector2.ZERO
var _alarm_btn: Button
var _group_row: HBoxContainer
var _debug_pill: PanelContainer
var _debug_label: Label

var _setup_players: int = 4
var _setup_diff: int = 1
var _setup_seed: int = 2026001
var _setup_mode_btn: Button
var _setup_diff_btn: Button
var _setup_seed_label: Label

var _tech_panel: PanelContainer
var _diplo_panel: PanelContainer
var _diplo_box: VBoxContainer
var _diplo_btn: Button
var _diplo_rows: Array[Dictionary] = []
var _diplo_status: Array[int] = [2, 0, 0, 0]
var _age_next_label: Label
var _age_btn: Button
var _tech_btns: Dictionary = {} # tech_bit -> Button
var _fow_bytes: PackedByteArray = PackedByteArray()
var _fow_dim: int = 0

var _toast_panel: PanelContainer
var _toast_label: Label
var _toast_timer: float = 0.0

var _queue_panel: PanelContainer
var _queue_box: VBoxContainer
var _train_btns: Dictionary = {} # arch_id -> Button
var _build_btns: Dictionary = {} # type_id -> Button
var _cmd_tab_btns: Array[Button] = []
var _cmd_grids: Array[GridContainer] = []
var _cmd_active_tab: int = 1

var _sel_panel: PanelContainer
var _sel_title: Label
var _sel_body: Label
var _sel_hp: ProgressBar
var _sel_hint: Label
var _sel_stance_row: HBoxContainer
var _stance_btns: Dictionary = {} # stance_id -> Button

var _title_overlay: Control
var _pause_overlay: Control
var _pause_edge_btn: Button
var _pause_audio_btn: Button
var _pause_gfx_btn: Button
var _pause_music_btn: Button
var _pause_sfx_btn: Button
var _gfx_level: int = 2
var _music_level: int = 2
var _sfx_level: int = 2
var _end_overlay: Control
var _end_title: Label
var _end_sub: Label

var _minimap_tex_full: ImageTexture
var _minimap_tex_tac: ImageTexture
var _tac_mode: bool = false
var _tac_origin := Vector2(1600.0, 1600.0)
var _tac_span: float = 960.0
var _zoom_btn: Button
var _minimap_ctrl: Control
var _marquee_ctrl: Control
var _marquee_rect := Rect2()
var _marquee_active := false
var _dragging_map := false

var _unit_dots: PackedFloat32Array = PackedFloat32Array()
var _bldg_dots: PackedFloat32Array = PackedFloat32Array()
var _cam_rect_world := Rect2(1900, 1900, 160, 160)

var _slate_style: StyleBoxFlat
var _btn_style: StyleBoxFlat
var _btn_hover: StyleBoxFlat
var _btn_pressed: StyleBoxFlat
var _serif_font: SystemFont

func _ready() -> void:
	_serif_font = SystemFont.new()
	_serif_font.font_names = PackedStringArray(["Georgia", "Palatino Linotype", "Book Antiqua", "Times New Roman"])
	_serif_font.font_weight = 700

	# Obsidian-bronze 2-tone elevated panel w/ warm antique-gold top bevel & soft drop shadow
	_slate_style = StyleBoxFlat.new()
	_slate_style.bg_color = Color(0.068, 0.075, 0.098, 0.90)
	_slate_style.border_color = Color(0.76, 0.60, 0.30, 0.92)
	_slate_style.border_width_left = 1
	_slate_style.border_width_right = 1
	_slate_style.border_width_top = 2
	_slate_style.border_width_bottom = 1
	_slate_style.set_corner_radius_all(6)
	_slate_style.shadow_color = Color(0.0, 0.0, 0.0, 0.50)
	_slate_style.shadow_size = 10
	_slate_style.shadow_offset = Vector2(0, 3)
	_slate_style.content_margin_left = 11
	_slate_style.content_margin_right = 11
	_slate_style.content_margin_top = 7
	_slate_style.content_margin_bottom = 7

	_btn_style = StyleBoxFlat.new()
	_btn_style.bg_color = Color(0.115, 0.125, 0.155, 0.94)
	_btn_style.border_color = Color(0.56, 0.44, 0.24, 0.80)
	_btn_style.border_width_left = 1
	_btn_style.border_width_right = 1
	_btn_style.border_width_top = 1
	_btn_style.border_width_bottom = 2
	_btn_style.set_corner_radius_all(4)
	_btn_style.content_margin_left = 8
	_btn_style.content_margin_right = 8
	_btn_style.content_margin_top = 5
	_btn_style.content_margin_bottom = 5

	_btn_hover = _btn_style.duplicate() as StyleBoxFlat
	_btn_hover.bg_color = Color(0.24, 0.20, 0.12, 0.98)
	_btn_hover.border_color = Color(0.96, 0.79, 0.40, 1.0)

	_btn_pressed = _btn_style.duplicate() as StyleBoxFlat
	_btn_pressed.bg_color = Color(0.075, 0.080, 0.100, 0.98)
	_btn_pressed.border_color = Color(0.86, 0.68, 0.32, 0.95)

	# Fullscreen marquee overlay
	_marquee_ctrl = _MarqueeDrawer.new(self)
	_marquee_ctrl.set_anchors_preset(Control.PRESET_FULL_RECT)
	_marquee_ctrl.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(_marquee_ctrl)

	# Tightened Top Resource Strip (hugs content, color-coded pills)
	var top_bar := PanelContainer.new()
	top_bar.add_theme_stylebox_override("panel", _slate_style)
	top_bar.position = Vector2(14, 12)
	add_child(top_bar)

	var res_row := HBoxContainer.new()
	res_row.add_theme_constant_override("separation", 12)
	top_bar.add_child(res_row)
	var res_defs := [
		["FOOD", Color(0.68, 0.88, 0.42), "food"],
		["TIMBER", Color(0.84, 0.62, 0.38), "timber"],
		["METAL", Color(0.82, 0.86, 0.92), "metal"],
		["OIL", Color(0.76, 0.70, 0.56), "oil"],
		["WEALTH", Color(0.98, 0.82, 0.32), "wealth"],
		["KNOW", Color(0.56, 0.82, 0.98), "know"],
		["POP", Color(0.95, 0.93, 0.88), "helmet"],
	]
	for rd in res_defs:
		var item_h := HBoxContainer.new()
		item_h.add_theme_constant_override("separation", 4)
		var ico := TextureRect.new()
		ico.texture = load("res://assets/icons/%s.png" % rd[2])
		ico.custom_minimum_size = Vector2(20, 20)
		ico.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
		ico.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
		item_h.add_child(ico)
		var l := Label.new()
		l.add_theme_font_size_override("font_size", 12)
		l.add_theme_color_override("font_color", rd[1])
		l.add_theme_color_override("font_shadow_color", Color(0.0, 0.0, 0.0, 0.85))
		l.text = "%s 0" % rd[0]
		item_h.add_child(l)
		res_row.add_child(item_h)
		_res_values.append(l)

	var age_bg := PanelContainer.new()
	var age_style := _btn_style.duplicate() as StyleBoxFlat
	age_style.bg_color = Color(0.24, 0.18, 0.08, 0.96)
	age_style.border_color = Color(0.92, 0.74, 0.32, 0.95)
	age_style.content_margin_left = 8; age_style.content_margin_right = 8
	age_style.content_margin_top = 2; age_style.content_margin_bottom = 2
	age_bg.add_theme_stylebox_override("panel", age_style)
	res_row.add_child(age_bg)
	_age_label = Label.new()
	_age_label.add_theme_font_size_override("font_size", 12)
	_age_label.add_theme_color_override("font_color", Color(0.98, 0.84, 0.42))
	_age_label.text = "AGE I"
	age_bg.add_child(_age_label)

	var tech_tab_btn := _make_btn("[Tab] Tech")
	tech_tab_btn.custom_minimum_size = Vector2(82, 22)
	tech_tab_btn.add_theme_font_size_override("font_size", 11)
	tech_tab_btn.pressed.connect(toggle_tech_drawer)
	res_row.add_child(tech_tab_btn)

	_clock_label = Label.new()
	_clock_label.add_theme_font_size_override("font_size", 13)
	_clock_label.add_theme_color_override("font_color", Color(0.88, 0.86, 0.78))
	_clock_label.text = "00:00"
	res_row.add_child(_clock_label)

	# Dedicated Idle Citizen Pill (below top bar — never clipped by resource row width!)
	_idle_btn = _make_btn("Idle: 0 [.]")
	_idle_btn.position = Vector2(14, 52)
	_idle_btn.custom_minimum_size = Vector2(104, 26)
	_idle_btn.add_theme_font_size_override("font_size", 12)
	_idle_btn.visible = false
	_idle_btn.pressed.connect(func(): idle_citizen_requested.emit())
	add_child(_idle_btn)

	# Under-Attack Alert Pill (crimson-gold clickable jump)
	var alert_style := _btn_style.duplicate() as StyleBoxFlat
	alert_style.bg_color = Color(0.42, 0.08, 0.08, 0.94)
	alert_style.border_color = Color(0.98, 0.72, 0.28, 0.98)
	_alert_btn = _make_btn("UNDER ATTACK! [H]")
	_alert_btn.add_theme_stylebox_override("normal", alert_style)
	_alert_btn.position = Vector2(128, 52)
	_alert_btn.custom_minimum_size = Vector2(158, 26)
	_alert_btn.add_theme_font_size_override("font_size", 12)
	_alert_btn.visible = false
	_alert_btn.pressed.connect(func(): alert_jump_requested.emit())
	add_child(_alert_btn)

	# Floating feedback / rejection toast (top center below resource bar)
	var t_style := _slate_style.duplicate() as StyleBoxFlat
	t_style.bg_color = Color(0.24, 0.08, 0.08, 0.94)
	t_style.border_color = Color(0.92, 0.42, 0.34, 0.95)
	_toast_panel = PanelContainer.new()
	_toast_panel.add_theme_stylebox_override("panel", t_style)
	_toast_panel.set_anchors_preset(Control.PRESET_CENTER_TOP)
	_toast_panel.offset_left = -210
	_toast_panel.offset_right = 210
	_toast_panel.offset_top = 56
	_toast_panel.offset_bottom = 90
	_toast_panel.visible = false
	add_child(_toast_panel)
	_toast_label = Label.new()
	_toast_label.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	_toast_label.add_theme_font_size_override("font_size", 13)
	_toast_label.add_theme_color_override("font_color", Color(1.0, 0.92, 0.86))
	_toast_panel.add_child(_toast_label)

	# Toggleable F3 Debug Pill (top-right)
	_debug_pill = PanelContainer.new()
	_debug_pill.add_theme_stylebox_override("panel", _slate_style)
	_debug_pill.set_anchors_preset(Control.PRESET_TOP_RIGHT)
	_debug_pill.offset_left = -318
	_debug_pill.offset_right = -14
	_debug_pill.offset_top = 12
	_debug_pill.offset_bottom = 46
	_debug_pill.visible = false
	add_child(_debug_pill)

	_debug_label = Label.new()
	_debug_label.add_theme_font_size_override("font_size", 12)
	_debug_label.add_theme_color_override("font_color", Color(0.84, 0.90, 0.80))
	_debug_pill.add_child(_debug_label)

	# Bottom-Left Tactical 2D Minimap panel
	var mm_style := _slate_style.duplicate() as StyleBoxFlat
	mm_style.content_margin_left = 6
	mm_style.content_margin_right = 6
	mm_style.content_margin_top = 6
	mm_style.content_margin_bottom = 6
	var mm_panel := PanelContainer.new()
	mm_panel.add_theme_stylebox_override("panel", mm_style)
	mm_panel.set_anchors_preset(Control.PRESET_BOTTOM_LEFT)
	mm_panel.offset_left = 14
	mm_panel.offset_right = 14 + MINIMAP_PX + 12
	mm_panel.offset_top = -(14 + MINIMAP_PX + 34)
	mm_panel.offset_bottom = -14
	add_child(mm_panel)

	var mm_vbox := VBoxContainer.new()
	mm_vbox.add_theme_constant_override("separation", 4)
	mm_panel.add_child(mm_vbox)

	var mm_hdr := HBoxContainer.new()
	mm_vbox.add_child(mm_hdr)
	var mm_title := Label.new()
	mm_title.text = "ATLAS MAP"
	mm_title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	mm_title.add_theme_font_override("font", _serif_font)
	mm_title.add_theme_font_size_override("font_size", 11)
	mm_title.add_theme_color_override("font_color", Color(0.95, 0.84, 0.56))
	mm_title.add_theme_color_override("font_shadow_color", Color(0.0, 0.0, 0.0, 0.85))
	mm_hdr.add_child(mm_title)
	_zoom_btn = _make_btn("Full")
	_zoom_btn.custom_minimum_size = Vector2(44, 18)
	_zoom_btn.add_theme_font_size_override("font_size", 10)
	_zoom_btn.pressed.connect(_toggle_map_zoom)
	mm_hdr.add_child(_zoom_btn)

	_minimap_ctrl = _MinimapDrawer.new(self)
	_minimap_ctrl.custom_minimum_size = Vector2(MINIMAP_PX, MINIMAP_PX)
	_minimap_ctrl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_minimap_ctrl.size_flags_vertical = Control.SIZE_EXPAND_FILL
	_minimap_ctrl.gui_input.connect(_on_minimap_input)
	mm_vbox.add_child(_minimap_ctrl)

	# Control Group Pills (above Selection Card)
	_group_row = HBoxContainer.new()
	_group_row.add_theme_constant_override("separation", 6)
	_group_row.set_anchors_preset(Control.PRESET_BOTTOM_LEFT)
	_group_row.offset_left = 244
	_group_row.offset_right = 680
	_group_row.offset_top = -138
	_group_row.offset_bottom = -112
	add_child(_group_row)

	# Bottom-Center Selection Card (cleanly positioned between minimap & command card)
	_sel_panel = PanelContainer.new()
	_sel_panel.add_theme_stylebox_override("panel", _slate_style)
	_sel_panel.set_anchors_preset(Control.PRESET_BOTTOM_LEFT)
	_sel_panel.offset_left = 244
	_sel_panel.offset_right = 796
	_sel_panel.offset_top = -108
	_sel_panel.offset_bottom = -14
	_sel_panel.visible = false
	add_child(_sel_panel)

	var sv := VBoxContainer.new()
	sv.add_theme_constant_override("separation", 3)
	_sel_panel.add_child(sv)
	_sel_title = Label.new()
	_sel_title.add_theme_font_size_override("font_size", 13)
	_sel_title.add_theme_color_override("font_color", Color(0.98, 0.86, 0.46))
	sv.add_child(_sel_title)
	_sel_body = Label.new()
	_sel_body.autowrap_mode = TextServer.AUTOWRAP_WORD
	_sel_body.add_theme_font_size_override("font_size", 11)
	_sel_body.add_theme_color_override("font_color", Color(0.90, 0.90, 0.86))
	sv.add_child(_sel_body)
	_sel_hp = ProgressBar.new()
	_sel_hp.custom_minimum_size = Vector2(0, 10)
	_sel_hp.show_percentage = false
	var hp_bg := StyleBoxFlat.new(); hp_bg.bg_color = Color(0.14, 0.12, 0.12)
	var hp_fg := StyleBoxFlat.new(); hp_fg.bg_color = Color(0.32, 0.82, 0.36)
	_sel_hp.add_theme_stylebox_override("background", hp_bg)
	_sel_hp.add_theme_stylebox_override("fill", hp_fg)
	sv.add_child(_sel_hp)
	_sel_stance_row = HBoxContainer.new()
	_sel_stance_row.add_theme_constant_override("separation", 4)
	for st in [["Aggr [F]", 0, "Pursue and engage all enemies freely"], ["Def [D]", 1, "Engage in range with short leash"], ["Hold [G]", 2, "Hold position; fire without chasing"]]:
		var sb := _make_btn(String(st[0]))
		sb.custom_minimum_size = Vector2(72, 20)
		sb.add_theme_font_size_override("font_size", 10)
		sb.tooltip_text = String(st[2])
		var sid: int = int(st[1])
		sb.pressed.connect(func(): stance_requested.emit(sid))
		_sel_stance_row.add_child(sb)
		_stance_btns[sid] = sb
	var stop_b := _make_btn("Stop [S]")
	stop_b.custom_minimum_size = Vector2(68, 20)
	stop_b.add_theme_font_size_override("font_size", 10)
	stop_b.tooltip_text = "Stop current movement or attack order"
	stop_b.pressed.connect(func(): stop_requested.emit())
	_sel_stance_row.add_child(stop_b)
	sv.add_child(_sel_stance_row)
	_sel_hint = Label.new()
	_sel_hint.text = "RMB: Move/Attack  |  A+LMB: Attack-Move  |  Esc: Clear"
	_sel_hint.add_theme_font_size_override("font_size", 10)
	_sel_hint.add_theme_color_override("font_color", Color(0.68, 0.68, 0.62))
	sv.add_child(_sel_hint)

	# Live Production Queue Strip (above command card)
	_queue_panel = PanelContainer.new()
	_queue_panel.add_theme_stylebox_override("panel", _slate_style)
	_queue_panel.set_anchors_preset(Control.PRESET_BOTTOM_RIGHT)
	_queue_panel.offset_left = -506
	_queue_panel.offset_right = -14
	_queue_panel.offset_top = -200
	_queue_panel.offset_bottom = -148
	_queue_panel.visible = false
	add_child(_queue_panel)
	_queue_box = VBoxContainer.new()
	_queue_box.add_theme_constant_override("separation", 3)
	_queue_panel.add_child(_queue_box)

	# Bottom-Right Contextual RTS Command Card (compact 2x3 grid + context tabs)
	var cmd_panel := PanelContainer.new()
	cmd_panel.add_theme_stylebox_override("panel", _slate_style)
	cmd_panel.set_anchors_preset(Control.PRESET_BOTTOM_RIGHT)
	cmd_panel.offset_left = -318
	cmd_panel.offset_right = -14
	cmd_panel.offset_top = -124
	cmd_panel.offset_bottom = -14
	add_child(cmd_panel)

	var vbox := VBoxContainer.new()
	vbox.add_theme_constant_override("separation", 5)
	cmd_panel.add_child(vbox)

	var tab_row := HBoxContainer.new()
	tab_row.add_theme_constant_override("separation", 4)
	vbox.add_child(tab_row)
	for ti in range(3):
		var tlabel: String = ["TRAIN", "BUILD", "EMPIRE"][ti]
		var tb := _make_btn(tlabel, [Color(0.84, 0.28, 0.24), Color(0.86, 0.68, 0.28), Color(0.32, 0.72, 0.86)][ti])
		tb.custom_minimum_size = Vector2(0, 22)
		tb.add_theme_font_size_override("font_size", 11)
		var idx := ti
		tb.pressed.connect(func(): _set_cmd_tab(idx))
		tab_row.add_child(tb)
		_cmd_tab_btns.append(tb)

	var train_grid := GridContainer.new()
	train_grid.columns = 3
	train_grid.add_theme_constant_override("h_separation", 5)
	train_grid.add_theme_constant_override("v_separation", 5)
	vbox.add_child(train_grid)
	for entry in [["[Q] Cit", 8, "food"], ["[W] Inf", 0, "swords"], ["[E] Cav", 1, "helmet"], ["[R] Bow", 3, "swords"], ["[T] Cat", 2, "pyramid"]]:
		var b := _make_btn(String(entry[0]), Color(0.84, 0.28, 0.24), String(entry[2]))
		var arch_id: int = int(entry[1])
		b.pressed.connect(func(): train_requested.emit(arch_id))
		train_grid.add_child(b)
		_train_btns[arch_id] = b
	_alarm_btn = _make_btn("[L] Alarm", Color(0.90, 0.56, 0.20), "helmet")
	_alarm_btn.pressed.connect(func(): town_alarm_requested.emit())
	train_grid.add_child(_alarm_btn)

	var build_grid := GridContainer.new()
	build_grid.columns = 3
	build_grid.add_theme_constant_override("h_separation", 5)
	build_grid.add_theme_constant_override("v_separation", 5)
	vbox.add_child(build_grid)
	for entry in [["[Z] Farm", 1, "food"], ["[X] Lumbr", 2, "timber"], ["[C] Mine", 3, "metal"], ["[V] Barr", 7, "barracks"], ["[B] Mkt", 5, "market"], ["[N] Towr", 10, "helmet"]]:
		var b := _make_btn(String(entry[0]), Color(0.86, 0.68, 0.28), String(entry[2]))
		var tid: int = int(entry[1])
		b.pressed.connect(func(): build_requested.emit(tid))
		build_grid.add_child(b)
		_build_btns[tid] = b

	var empire_grid := GridContainer.new()
	empire_grid.columns = 3
	empire_grid.add_theme_constant_override("h_separation", 5)
	empire_grid.add_theme_constant_override("v_separation", 5)
	vbox.add_child(empire_grid)
	for entry in [["[M] City", 0, "temple"], ["[U] Univ", 6, "university"], ["[J] Tmpl", 18, "taj"], ["[K] Smth", 8, "metal"], ["[O] Dock", 14, "galleon"], ["[P] Sen", 12, "know"]]:
		var b := _make_btn(String(entry[0]), Color(0.32, 0.72, 0.86), String(entry[2]))
		var tid: int = int(entry[1])
		b.pressed.connect(func(): build_requested.emit(tid))
		empire_grid.add_child(b)
		_build_btns[tid] = b

	_cmd_grids = [train_grid, build_grid, empire_grid]
	_set_cmd_tab(1)

	_build_tech_drawer()
	_build_diplo_panel()
	_build_overlays()

func _set_cmd_tab(tab_idx: int) -> void:
	_cmd_active_tab = clampi(tab_idx, 0, _cmd_grids.size() - 1)
	for i in range(_cmd_grids.size()):
		_cmd_grids[i].visible = (i == _cmd_active_tab)
		if i < _cmd_tab_btns.size():
			_cmd_tab_btns[i].modulate = Color(1.0, 0.92, 0.55) if i == _cmd_active_tab else Color(0.72, 0.72, 0.75)

func _build_diplo_panel() -> void:
	_diplo_btn = _make_btn("[I] Diplo")
	_diplo_btn.size_flags_horizontal = Control.SIZE_SHRINK_END
	_diplo_btn.custom_minimum_size = Vector2(78, 26)
	_diplo_btn.set_anchors_preset(Control.PRESET_TOP_RIGHT)
	_diplo_btn.offset_left = -94
	_diplo_btn.offset_right = -14
	_diplo_btn.offset_top = 12
	_diplo_btn.offset_bottom = 38
	_diplo_btn.pressed.connect(toggle_diplo_panel)
	add_child(_diplo_btn)

	_diplo_panel = PanelContainer.new()
	_diplo_panel.add_theme_stylebox_override("panel", _slate_style)
	_diplo_panel.set_anchors_preset(Control.PRESET_TOP_RIGHT)
	_diplo_panel.offset_left = -410
	_diplo_panel.offset_right = -14
	_diplo_panel.offset_top = 46
	_diplo_panel.custom_minimum_size = Vector2(396, 0)
	_diplo_panel.visible = false
	add_child(_diplo_panel)

	var vb := VBoxContainer.new()
	vb.add_theme_constant_override("separation", 5)
	_diplo_panel.add_child(vb)
	var hdr := Label.new()
	hdr.text = "SCOREBOARD & DIPLOMACY"
	hdr.add_theme_font_override("font", _serif_font)
	hdr.add_theme_font_size_override("font_size", 12)
	hdr.add_theme_color_override("font_color", Color(0.98, 0.84, 0.44))
	hdr.add_theme_color_override("font_shadow_color", Color(0.0, 0.0, 0.0, 0.85))
	vb.add_child(hdr)
	_diplo_box = VBoxContainer.new()
	_diplo_box.add_theme_constant_override("separation", 4)
	vb.add_child(_diplo_box)
	# Pre-create 4 faction rows once (zero queue_free() churn -> clicks & tooltips never drop!)
	var fnames := ["Rome (You)", "Cobalt", "Emerald", "Gold"]
	for p in range(4):
		var row := HBoxContainer.new()
		row.add_theme_constant_override("separation", 6)
		var lbl := Label.new()
		lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		lbl.add_theme_font_size_override("font_size", 10)
		lbl.add_theme_color_override("font_color", TEAM_COLORS[p].lightened(0.25))
		row.add_child(lbl)
		var d_btn: Button = null
		var t_btn: Button = null
		if p > 0:
			var target_p := p
			d_btn = _make_btn("Offer Peace")
			d_btn.size_flags_horizontal = Control.SIZE_SHRINK_END
			d_btn.custom_minimum_size = Vector2(76, 18)
			d_btn.add_theme_font_size_override("font_size", 10)
			d_btn.pressed.connect(func():
				var cur_s := _diplo_status[target_p]
				diplomacy_requested.emit(target_p, 1 if cur_s == 0 else 0)
			)
			row.add_child(d_btn)
			t_btn = _make_btn("100F")
			t_btn.size_flags_horizontal = Control.SIZE_SHRINK_END
			t_btn.custom_minimum_size = Vector2(40, 18)
			t_btn.add_theme_font_size_override("font_size", 10)
			t_btn.tooltip_text = "Send 100 Food tribute"
			t_btn.pressed.connect(func(): tribute_requested.emit(target_p))
			row.add_child(t_btn)
		_diplo_box.add_child(row)
		_diplo_rows.append({"row": row, "lbl": lbl, "d_btn": d_btn, "t_btn": t_btn, "name": fnames[p]})

func toggle_diplo_panel() -> void:
	_diplo_panel.visible = not _diplo_panel.visible

func set_diplo_visible(vis: bool) -> void:
	_diplo_panel.visible = vis

func update_diplomacy(sim: DominionSimBridge, active_players: int) -> void:
	if _diplo_panel == null or not _diplo_panel.visible:
		return
	var diplo := sim.get_diplomacy_packed(0)
	var s_tags := ["WAR", "PEACE", "ALLY"]
	for p in range(_diplo_rows.size()):
		var entry: Dictionary = _diplo_rows[p]
		var row: HBoxContainer = entry["row"]
		var active := p < mini(active_players, 4)
		row.visible = active
		if not active:
			continue
		var st := sim.get_match_stats_packed(p)
		var d_st := clampi(int(diplo[p]), 0, 2)
		_diplo_status[p] = d_st
		var lbl: Label = entry["lbl"]
		if p == 0:
			lbl.text = "%s  •  Sc:%d  A%d  C:%d  U:%d" % [entry["name"], st[0], st[1] + 1, st[2], st[4]]
		else:
			lbl.text = "%s [%s]  •  Sc:%d  A%d  C:%d" % [entry["name"], s_tags[d_st], st[0], st[1] + 1, st[2]]
			var d_btn: Button = entry["d_btn"]
			d_btn.text = "Offer Peace" if d_st == 0 else "Declare War"
			d_btn.tooltip_text = "Set treaty to %s" % ("Peace" if d_st == 0 else "War")

func _build_tech_drawer() -> void:
	_tech_panel = PanelContainer.new()
	_tech_panel.add_theme_stylebox_override("panel", _slate_style)
	_tech_panel.position = Vector2(14, 86)
	_tech_panel.custom_minimum_size = Vector2(560, 0)
	_tech_panel.visible = false
	add_child(_tech_panel)

	var vb := VBoxContainer.new()
	vb.add_theme_constant_override("separation", 6)
	_tech_panel.add_child(vb)

	var hdr := HBoxContainer.new()
	hdr.add_theme_constant_override("separation", 10)
	vb.add_child(hdr)
	_age_next_label = Label.new()
	_age_next_label.text = "AGE II — CLASSICAL"
	_age_next_label.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_age_next_label.add_theme_font_size_override("font_size", 13)
	_age_next_label.add_theme_color_override("font_color", Color(0.98, 0.84, 0.36))
	hdr.add_child(_age_next_label)
	_age_btn = _make_btn("Advance Age")
	_age_btn.pressed.connect(func(): advance_age_requested.emit())
	hdr.add_child(_age_btn)

	var tracks := [
		["CIVIC", [
			["Civic I", 0, "City limit +1, +15% border"],
			["Civic II", 1, "City limit +2, faster build"],
			["Civic III", 2, "City limit +3, +20% border"],
			["Civic IV", 3, "Empire borders max push"],
		]],
		["MILITARY", [
			["Mil I", 4, "+15% HP, stronger army"],
			["Mil II", 5, "+15% attack & armor"],
			["Mil III", 6, "+20% siege & range"],
			["Mil IV", 7, "Elite age war doctrine"],
		]],
		["COMMERCE", [
			["Com I", 8, "+50 cap, +15% wealth"],
			["Com II", 9, "+75 cap, +20% gather"],
			["Com III", 10, "+100 cap, +25% trade"],
			["Com IV", 11, "Global market dominance"],
		]],
		["SCIENCE", [
			["Sci I", 12, "-15% tech cost, +15% LoS"],
			["Sci II", 13, "-20% tech & age cost"],
			["Sci III", 14, "-25% research time"],
			["Sci IV", 15, "Enlightenment mastery"],
		]],
	]
	for tr in tracks:
		var row := HBoxContainer.new()
		row.add_theme_constant_override("separation", 6)
		vb.add_child(row)
		var lbl := Label.new()
		lbl.text = String(tr[0])
		lbl.custom_minimum_size = Vector2(84, 0)
		lbl.add_theme_font_size_override("font_size", 11)
		lbl.add_theme_color_override("font_color", Color(0.84, 0.78, 0.62))
		row.add_child(lbl)
		for td in tr[1]:
			var b := _make_btn(String(td[0]))
			var tbit: int = int(td[1])
			b.tooltip_text = "%s\nEffect: %s" % [String(td[0]), String(td[2])]
			b.pressed.connect(func(): research_tech_requested.emit(tbit))
			row.add_child(b)
			_tech_btns[tbit] = b

func toggle_tech_drawer() -> void:
	_tech_panel.visible = not _tech_panel.visible

func set_tech_drawer_visible(vis: bool) -> void:
	_tech_panel.visible = vis

func update_tech_drawer(sim: DominionSimBridge, cur_age: int, tech_mask: int) -> void:
	var age_names := ["Ancient", "Classical", "Medieval", "Gunpowder", "Enlightenment", "Industrial", "Modern", "Information"]
	if cur_age >= 7:
		_age_next_label.text = "MAX AGE REACHED"
		_age_btn.disabled = true
		_age_btn.tooltip_text = ""
	else:
		var next_name: String = age_names[cur_age + 1]
		var cost_s := _format_cost_str(sim.get_age_cost(cur_age + 1))
		_age_next_label.text = "Next: Age %d — %s" % [cur_age + 2, next_name]
		_age_btn.disabled = false
		_age_btn.text = "Advance (%s)" % cost_s
		_age_btn.tooltip_text = "Advance to %s\nCost: %s" % [next_name, cost_s]
	for tbit in _tech_btns.keys():
		var b: Button = _tech_btns[tbit]
		var done := (tech_mask & (1 << int(tbit))) != 0
		if done:
			b.modulate = Color(0.55, 0.98, 0.62)
			b.text = b.text.replace(" [DONE]", "") + " [DONE]"
			b.disabled = true
		else:
			b.modulate = Color(1.0, 1.0, 1.0)
			b.disabled = false

func trigger_alert(wx: float, wz: float) -> void:
	_alert_world_pos = Vector2(wx, wz)
	_alert_timer = 5.0
	_alert_btn.visible = true

func update_alarm_state(active: bool) -> void:
	if _alarm_btn == null:
		return
	if active:
		_alarm_btn.modulate = Color(1.0, 0.45, 0.42)
		_alarm_btn.text = "[L] ALARM!"
	else:
		_alarm_btn.modulate = Color(1.0, 1.0, 1.0)
		_alarm_btn.text = "[L] Alarm"

func _make_modal_panel(title_text: String, title_col: Color) -> Array:
	var bg := ColorRect.new()
	bg.color = Color(0.03, 0.04, 0.05, 0.56)
	bg.set_anchors_preset(Control.PRESET_FULL_RECT)
	bg.visible = false
	add_child(bg)

	var center := CenterContainer.new()
	center.set_anchors_preset(Control.PRESET_FULL_RECT)
	bg.add_child(center)

	var pstyle := _slate_style.duplicate() as StyleBoxFlat
	pstyle.content_margin_left = 28; pstyle.content_margin_right = 28
	pstyle.content_margin_top = 22; pstyle.content_margin_bottom = 22
	var panel := PanelContainer.new()
	panel.add_theme_stylebox_override("panel", pstyle)
	panel.custom_minimum_size = Vector2(320, 0)
	center.add_child(panel)

	var vb := VBoxContainer.new()
	vb.add_theme_constant_override("separation", 10)
	panel.add_child(vb)

	var tl := Label.new()
	tl.text = title_text
	tl.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	tl.add_theme_font_override("font", _serif_font)
	tl.add_theme_font_size_override("font_size", 26)
	tl.add_theme_color_override("font_color", title_col)
	tl.add_theme_color_override("font_shadow_color", Color(0.0, 0.0, 0.0, 0.88))
	vb.add_child(tl)
	return [bg, vb, tl]

func _build_overlays() -> void:
	var t_arr := _make_modal_panel("DOMINION 2026", Color(0.98, 0.84, 0.42))
	_title_overlay = t_arr[0]
	var art_bg := TextureRect.new()
	art_bg.texture = load("res://assets/icons/title_art.png")
	art_bg.set_anchors_preset(Control.PRESET_FULL_RECT)
	art_bg.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	art_bg.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_COVERED
	_title_overlay.add_child(art_bg)
	_title_overlay.move_child(art_bg, 0)
	var shade := ColorRect.new()
	shade.color = Color(0.04, 0.05, 0.07, 0.34)
	shade.set_anchors_preset(Control.PRESET_FULL_RECT)
	_title_overlay.add_child(shade)
	_title_overlay.move_child(shade, 1)
	var t_vb: VBoxContainer = t_arr[1]
	var t_sub := Label.new()
	t_sub.text = "Skirmish Setup"
	t_sub.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	t_sub.add_theme_font_size_override("font_size", 13)
	t_sub.add_theme_color_override("font_color", Color(0.86, 0.84, 0.76))
	t_vb.add_child(t_sub)
	_setup_mode_btn = _make_btn("Mode: 4-Player FFA")
	_setup_mode_btn.pressed.connect(func():
		_setup_players = 2 if _setup_players == 4 else 4
		_setup_mode_btn.text = "Mode: 1v1 Duel" if _setup_players == 2 else "Mode: 4-Player FFA"
	)
	t_vb.add_child(_setup_mode_btn)
	_setup_diff_btn = _make_btn("AI Difficulty: Normal")
	_setup_diff_btn.pressed.connect(func():
		_setup_diff = (_setup_diff + 1) % 3
		var dn := ["Easy", "Normal", "Hard"]
		_setup_diff_btn.text = "AI Difficulty: %s" % dn[_setup_diff]
	)
	t_vb.add_child(_setup_diff_btn)
	var seed_row := HBoxContainer.new()
	seed_row.add_theme_constant_override("separation", 6)
	t_vb.add_child(seed_row)
	_setup_seed_label = Label.new()
	_setup_seed_label.text = "Seed: %d" % _setup_seed
	_setup_seed_label.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_setup_seed_label.add_theme_font_size_override("font_size", 12)
	_setup_seed_label.add_theme_color_override("font_color", Color(0.88, 0.86, 0.80))
	seed_row.add_child(_setup_seed_label)
	var rand_b := _make_btn("Randomize")
	rand_b.pressed.connect(func():
		_setup_seed = 1000000 + (randi() % 8999999)
		_setup_seed_label.text = "Seed: %d" % _setup_seed
	)
	seed_row.add_child(rand_b)
	var play_b := _make_btn("Start Skirmish")
	play_b.pressed.connect(func(): play_requested.emit(_setup_players, _setup_diff, _setup_seed))
	t_vb.add_child(play_b)
	var quit_tb := _make_btn("Quit")
	quit_tb.pressed.connect(func(): quit_requested.emit())
	t_vb.add_child(quit_tb)

	var p_arr := _make_modal_panel("PAUSED", Color(0.96, 0.86, 0.56))
	_pause_overlay = p_arr[0]
	var p_vb: VBoxContainer = p_arr[1]
	var res_b := _make_btn("Resume")
	res_b.pressed.connect(func(): resume_requested.emit())
	p_vb.add_child(res_b)
	var rst_b := _make_btn("Restart Skirmish")
	rst_b.pressed.connect(func(): restart_requested.emit())
	p_vb.add_child(rst_b)
	_pause_edge_btn = _make_btn("Edge-Scroll: ON")
	_pause_edge_btn.pressed.connect(func(): toggle_edge_scroll_requested.emit())
	p_vb.add_child(_pause_edge_btn)
	_pause_audio_btn = _make_btn("Audio: ON")
	_pause_audio_btn.pressed.connect(func(): toggle_audio_requested.emit())
	p_vb.add_child(_pause_audio_btn)
	_pause_gfx_btn = _make_btn("Graphics: High")
	_pause_gfx_btn.pressed.connect(func():
		_gfx_level = (_gfx_level + 1) % 3
		var gnames := ["Low", "Medium", "High"]
		_pause_gfx_btn.text = "Graphics: %s" % gnames[_gfx_level]
		graphics_preset_requested.emit(_gfx_level)
	)
	p_vb.add_child(_pause_gfx_btn)
	_pause_music_btn = _make_btn("Music: 70%")
	_pause_music_btn.pressed.connect(func():
		_music_level = (_music_level + 1) % 3
		var mvals := [0.0, 0.35, 0.70]
		_pause_music_btn.text = "Music: %d%%" % int(round(mvals[_music_level] * 100.0))
		music_vol_requested.emit(mvals[_music_level])
	)
	p_vb.add_child(_pause_music_btn)
	_pause_sfx_btn = _make_btn("SFX: 100%")
	_pause_sfx_btn.pressed.connect(func():
		_sfx_level = (_sfx_level + 1) % 3
		var svals := [0.0, 0.50, 1.0]
		_pause_sfx_btn.text = "SFX: %d%%" % int(round(svals[_sfx_level] * 100.0))
		sfx_vol_requested.emit(svals[_sfx_level])
	)
	p_vb.add_child(_pause_sfx_btn)
	var hk := Label.new()
	hk.text = "Q-T Train • Z-P Build • F/D/G/S Stance • 1-5 Groups • Tab Tech • I Diplo • H City"
	hk.autowrap_mode = TextServer.AUTOWRAP_WORD
	hk.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	hk.add_theme_font_size_override("font_size", 10)
	hk.add_theme_color_override("font_color", Color(0.76, 0.74, 0.66))
	p_vb.add_child(hk)
	var q_pb := _make_btn("Quit")
	q_pb.pressed.connect(func(): quit_requested.emit())
	p_vb.add_child(q_pb)

	var e_arr := _make_modal_panel("VICTORY", Color(0.98, 0.84, 0.36))
	_end_overlay = e_arr[0]
	var e_vb: VBoxContainer = e_arr[1]
	_end_title = e_arr[2]
	_end_sub = Label.new()
	_end_sub.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	_end_sub.add_theme_font_size_override("font_size", 13)
	_end_sub.add_theme_color_override("font_color", Color(0.90, 0.88, 0.82))
	e_vb.add_child(_end_sub)
	var again_b := _make_btn("Play Again")
	again_b.pressed.connect(func(): restart_requested.emit())
	e_vb.add_child(again_b)
	var q_eb := _make_btn("Quit")
	q_eb.pressed.connect(func(): quit_requested.emit())
	e_vb.add_child(q_eb)

func set_title_visible(vis: bool) -> void:
	_title_overlay.visible = vis

func set_pause_visible(vis: bool, edge_on: bool, audio_on: bool) -> void:
	_pause_overlay.visible = vis
	_pause_edge_btn.text = "Edge-Scroll: %s" % ("ON" if edge_on else "OFF")
	_pause_audio_btn.text = "Audio: %s" % ("ON" if audio_on else "OFF")

func show_end_screen(victory: bool, summary_text: String = "") -> void:
	_end_overlay.visible = true
	_end_title.text = "VICTORY" if victory else "DEFEAT"
	_end_title.add_theme_color_override("font_color", Color(0.98, 0.84, 0.32) if victory else Color(0.92, 0.32, 0.28))
	if summary_text.is_empty():
		_end_sub.text = "All enemy capitals have fallen." if victory else "Your capital has fallen."
	else:
		_end_sub.text = summary_text

func hide_end_screen() -> void:
	_end_overlay.visible = false

func _make_btn(txt: String, accent_col: Color = Color(0.0, 0.0, 0.0, 0.0), icon_name: String = "") -> Button:
	var b := Button.new()
	b.text = txt
	if not icon_name.is_empty():
		b.icon = load("res://assets/icons/%s.png" % icon_name)
		b.expand_icon = true
		b.custom_minimum_size = Vector2(74, 26)
	b.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	b.add_theme_font_size_override("font_size", 11 if not icon_name.is_empty() else 12)
	var ns := _btn_style
	if accent_col.a > 0.01:
		ns = _btn_style.duplicate() as StyleBoxFlat
		ns.border_width_left = 3
		ns.border_color = accent_col
	b.add_theme_stylebox_override("normal", ns)
	b.add_theme_stylebox_override("hover", _btn_hover)
	b.add_theme_stylebox_override("pressed", _btn_pressed)
	b.add_theme_color_override("font_color", Color(0.96, 0.90, 0.74))
	b.add_theme_color_override("font_shadow_color", Color(0.0, 0.0, 0.0, 0.78))
	b.focus_mode = Control.FOCUS_NONE
	return b

func _toggle_map_zoom() -> void:
	_tac_mode = not _tac_mode
	_zoom_btn.text = "Tac" if _tac_mode else "Full"
	_minimap_ctrl.queue_redraw()

func bake_minimap(sim: DominionSimBridge, terr_bytes: PackedByteArray, tac_center: Vector2, tac_span: float = 960.0, fow_bytes: PackedByteArray = PackedByteArray(), fow_dim: int = 0) -> void:
	_fow_bytes = fow_bytes
	_fow_dim = fow_dim
	_tac_span = tac_span
	_tac_origin = Vector2(
		clampf(tac_center.x - tac_span * 0.5, 0.0, WORLD_SIZE - tac_span),
		clampf(tac_center.y - tac_span * 0.5, 0.0, WORLD_SIZE - tac_span)
	)
	var dim := 128
	var grid := sim.sample_height_grid(dim, 0.0, 0.0, WORLD_SIZE)
	var td := int(round(sqrt(float(terr_bytes.size()))))
	var img_full := Image.create(dim, dim, false, Image.FORMAT_RGBA8)
	for gz in range(dim):
		for gx in range(dim):
			var hl: float = grid[gz * dim + maxi(gx - 1, 0)]
			var hr: float = grid[gz * dim + mini(gx + 1, dim - 1)]
			var hu: float = grid[maxi(gz - 1, 0) * dim + gx]
			var hd: float = grid[mini(gz + 1, dim - 1) * dim + gx]
			var hill := clampf((hl - hr) * 0.04 + (hu - hd) * 0.04, -0.18, 0.18)
			var c := _map_pixel_color(grid[gz * dim + gx], terr_bytes, td, gx * 4096.0 / dim, gz * 4096.0 / dim, gx, gz)
			c = c.lightened(hill) if hill > 0.0 else c.darkened(-hill)
			img_full.set_pixel(gx, gz, c)
	_minimap_tex_full = ImageTexture.create_from_image(img_full)

	var grid_t := sim.sample_height_grid(dim, _tac_origin.x, _tac_origin.y, _tac_span)
	var img_tac := Image.create(dim, dim, false, Image.FORMAT_RGBA8)
	for gz in range(dim):
		for gx in range(dim):
			var wx := _tac_origin.x + gx * _tac_span / float(dim)
			var wz := _tac_origin.y + gz * _tac_span / float(dim)
			var c := _map_pixel_color(grid_t[gz * dim + gx], terr_bytes, td, wx, wz, gx, gz)
			img_tac.set_pixel(gx, gz, c)
	_minimap_tex_tac = ImageTexture.create_from_image(img_tac)
	_minimap_ctrl.queue_redraw()

func _map_pixel_color(h: float, terr: PackedByteArray, td: int, wx: float, wz: float, gx: int, gz: int) -> Color:
	# Hand-drawn Mediterranean Parchment Atlas palette + crisp sepia shoreline contour!
	var c: Color
	if h < -5.0:
		c = Color(0.08, 0.24, 0.39)
	elif h < -0.1:
		var t_sea := clampf((h + 5.0) / 4.9, 0.0, 1.0)
		c = Color(0.11, 0.31, 0.46).lerp(Color(0.24, 0.56, 0.62), t_sea)
	elif h < 0.8:
		c = Color(0.22, 0.16, 0.10) # crisp 1px dark-sepia ink coastline contour!
	elif h < 5.5:
		c = Color(0.84, 0.73, 0.50) # sunlit sandy coast
	elif h < 20.0:
		var t := clampf((h - 5.5) / 14.5, 0.0, 1.0)
		c = Color(0.46, 0.52, 0.26).lerp(Color(0.68, 0.64, 0.42), t)
	else:
		var t := clampf((h - 20.0) / 55.0, 0.0, 1.0)
		c = Color(0.68, 0.64, 0.42).lerp(Color(0.86, 0.79, 0.64), t)
	if td > 4:
		var tx := clampi(int(wx * float(td) / WORLD_SIZE), 0, td - 1)
		var tz := clampi(int(wz * float(td) / WORLD_SIZE), 0, td - 1)
		var own := terr[tz * td + tx]
		if own > 0:
			var tcol: Color = TEAM_COLORS[clampi(own - 1, 0, 3)]
			var edge := false
			for d in [Vector2i(-1, 0), Vector2i(1, 0), Vector2i(0, -1), Vector2i(0, 1)]:
				var nx := clampi(tx + d.x, 0, td - 1)
				var nz := clampi(tz + d.y, 0, td - 1)
				if terr[nz * td + nx] != own:
					edge = true
					break
			c = c.lerp(tcol, 0.92 if edge else 0.34)
	# Subtle cartographic rhumb grid lines
	if (gx % 32) == 0 or (gz % 32) == 0:
		c = c.lerp(Color(0.28, 0.22, 0.14), 0.16)
	# Soft antique-parchment FoW shroud (keeps gorgeous island atlas legible!)
	if _fow_dim > 4 and _fow_bytes.size() == _fow_dim * _fow_dim:
		var fx := clampi(int(wx * float(_fow_dim) / WORLD_SIZE), 0, _fow_dim - 1)
		var fz := clampi(int(wz * float(_fow_dim) / WORLD_SIZE), 0, _fow_dim - 1)
		var fv := _fow_bytes[fz * _fow_dim + fx]
		if fv == 0:
			c = c.lerp(Color(0.24, 0.21, 0.16), 0.24)
		elif fv == 1:
			c = c.lerp(Color(0.18, 0.16, 0.12), 0.10)
	return c

func update_resources(res: PackedInt32Array, rates: PackedInt32Array = PackedInt32Array(), tick: int = 0) -> void:
	if res.size() < 9:
		return
	var names := ["FOOD", "TIMBER", "METAL", "OIL", "WEALTH", "KNOW"]
	for r in range(6):
		if rates.size() >= 6 and rates[r] > 0:
			_res_values[r].text = "%s %d (+%d)" % [names[r], res[r], rates[r]]
		else:
			_res_values[r].text = "%s %d" % [names[r], res[r]]
	_res_values[6].text = "POP %d/%d" % [res[6], res[7]]
	var roman := ["I", "II", "III", "IV", "V", "VI", "VII", "VIII"]
	_age_label.text = "AGE %s" % roman[clampi(res[8], 0, 7)]
	if _clock_label != null:
		var secs := maxi(tick / 20, 0)
		_clock_label.text = "%02d:%02d" % [secs / 60, secs % 60]

func update_control_groups(groups: Array) -> void:
	if _group_row == null:
		return
	for c in _group_row.get_children():
		c.queue_free()
	for gi in range(groups.size()):
		var g: Array = groups[gi]
		if g.is_empty():
			continue
		var b := _make_btn("[%d]x%d" % [gi + 1, g.size()])
		b.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
		b.custom_minimum_size = Vector2(58, 22)
		b.add_theme_font_size_override("font_size", 11)
		var cap_i := gi
		b.pressed.connect(func(): group_select_requested.emit(cap_i))
		_group_row.add_child(b)

func update_idle_citizens(count: int) -> void:
	_idle_btn.visible = count > 0
	_idle_btn.text = "Idle: %d [.]" % count

func show_toast(msg: String, is_error: bool = true) -> void:
	_toast_label.text = msg
	var st := _toast_panel.get_theme_stylebox("panel") as StyleBoxFlat
	if st != null:
		if is_error:
			st.bg_color = Color(0.24, 0.08, 0.08, 0.94)
			st.border_color = Color(0.92, 0.42, 0.34, 0.95)
		else:
			st.bg_color = Color(0.09, 0.16, 0.11, 0.94)
			st.border_color = Color(0.68, 0.86, 0.42, 0.95)
	_toast_panel.visible = true
	_toast_timer = 2.5

func step_toast(delta: float) -> void:
	if _toast_timer > 0.0:
		_toast_timer = maxf(0.0, _toast_timer - delta)
		if _toast_timer <= 0.0:
			_toast_panel.visible = false
	if _alert_timer > 0.0:
		_alert_timer = maxf(0.0, _alert_timer - delta)
		if _alert_timer <= 0.0:
			_alert_btn.visible = false

func _format_cost_str(cost: PackedInt32Array) -> String:
	var rnames := ["Food", "Timber", "Metal", "Oil", "Wealth", "Know"]
	var parts: Array[String] = []
	for r in range(mini(cost.size(), 6)):
		if cost[r] > 0:
			parts.append("%d %s" % [cost[r], rnames[r]])
	return "Free" if parts.is_empty() else ", ".join(parts)

func refresh_command_tooltips(sim: DominionSimBridge) -> void:
	var req := {8: "CityCenter", 0: "Barracks", 1: "Barracks", 3: "Barracks", 2: "Barracks"}
	var uroles := {
		8: "Gathers resources & constructs buildings",
		0: "Frontline melee soldier",
		1: "Fast mounted flanker",
		3: "Ranged archer volley unit",
		2: "Long-range siege catapult",
	}
	var broles := {
		0: "Found new City Center — expands national borders & pop cap",
		1: "Steady Food income & pop",
		2: "Steady Timber income",
		3: "Steady Metal income",
		5: "Commerce cap & Wealth income",
		6: "Knowledge generation & research center",
		7: "Trains Infantry, Cavalry, Archers & Catapults",
		8: "Blacksmith / Armor Factory — heavy military tier",
		10: "Defensive fort tower & territory push",
		12: "Senate — government seat & civic power",
		14: "Coastal Dock — naval access & trade",
		18: "Temple — Taxation Wealth & border push",
	}
	for arch_id in _train_btns.keys():
		var b: Button = _train_btns[arch_id]
		var cs := _format_cost_str(sim.get_unit_cost(0, int(arch_id)))
		b.tooltip_text = "%s\nCost: %s  |  Trained at: %s" % [uroles.get(int(arch_id), ""), cs, req.get(arch_id, "Barracks")]
	for tid in _build_btns.keys():
		var b: Button = _build_btns[tid]
		var cs := _format_cost_str(sim.get_building_cost(int(tid)))
		b.tooltip_text = "%s\nBuild Cost: %s" % [broles.get(int(tid), ""), cs]

func update_train_queues(qp: PackedInt32Array) -> void:
	for c in _queue_box.get_children():
		c.queue_free()
	var n := qp.size() / 5
	if n == 0:
		_queue_panel.visible = false
		return
	_queue_panel.visible = true
	var arch_names := {0: "Infantry", 1: "Cavalry", 2: "Catapult", 3: "Archer", 8: "Citizen"}
	var shown := mini(n, 2)
	for i in range(shown):
		var off := i * 5
		var arch := qp[off + 1]
		var qcnt := qp[off + 2]
		var left := qp[off + 3]
		var total := maxi(qp[off + 4], 1)
		var row := HBoxContainer.new()
		row.add_theme_constant_override("separation", 8)
		var lbl := Label.new()
		lbl.text = "%s x%d" % [arch_names.get(arch, "Unit"), qcnt]
		lbl.custom_minimum_size = Vector2(98, 0)
		lbl.add_theme_font_size_override("font_size", 11)
		lbl.add_theme_color_override("font_color", Color(0.96, 0.88, 0.62))
		row.add_child(lbl)
		var pb := ProgressBar.new()
		pb.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		pb.custom_minimum_size = Vector2(0, 10)
		pb.show_percentage = false
		pb.value = clampf((1.0 - float(left) / float(total)) * 100.0, 0.0, 100.0)
		row.add_child(pb)
		_queue_box.add_child(row)

const BLDG_NAMES := {
	0: "City Center", 1: "Farm", 2: "Lumber Camp", 3: "Mine", 4: "Oil Well",
	5: "Market", 6: "University", 7: "Barracks", 8: "Blacksmith / Armor",
	9: "Airbase", 10: "Fort Tower", 12: "Senate", 13: "Wonder", 14: "Dock",
	15: "Granary", 16: "Lumber Mill", 17: "Smelter", 18: "Temple", 19: "Refinery",
}
const BLDG_ROLES := {
	0: "Trains Citizens • Expands national borders • Pop cap",
	1: "Generates Food income",
	2: "Generates Timber income",
	3: "Generates Metal income",
	5: "Raises Commerce cap • Generates Wealth",
	6: "Generates Knowledge • Tech center",
	7: "Trains Infantry, Cavalry, Archers & Catapults",
	8: "Heavy armor & military production",
	10: "Defensive garrison tower • Pushes borders",
	18: "Taxation Wealth • Expands borders",
}

func update_building_selection(info: PackedFloat32Array, has_rally: bool) -> void:
	if info.size() < 14:
		_sel_panel.visible = false
		return
	var type_id := int(info[3])
	var owner_id := int(info[4])
	var hp_r := clampf(info[5], 0.0, 1.0)
	var completed := int(info[6]) != 0
	var prog := clampf(info[7], 0.0, 1.0)
	var q_cnt := int(info[10])
	var q_arch := int(info[11])
	var q_left := int(info[12])
	var q_tot := maxi(int(info[13]), 1)
	var bname: String = String(BLDG_NAMES.get(type_id, "Structure"))
	var owner_s := "Rome (You)" if owner_id == 0 else ("Enemy P%d" % owner_id)
	_sel_panel.visible = true
	_sel_stance_row.visible = false
	if owner_id == 0 and (type_id == 0 or type_id == 7 or type_id == 14):
		_set_cmd_tab(0)
	_sel_title.text = "%s  —  %s" % [bname.to_upper(), owner_s]
	var arch_names := {0: "Infantry", 1: "Cavalry", 2: "Catapult", 3: "Archer", 8: "Citizen"}
	if not completed:
		_sel_body.text = "Under Construction (%d%%)  •  %s" % [int(round(prog * 100.0)), String(BLDG_ROLES.get(type_id, ""))]
		_sel_hp.value = prog * 100.0
	elif q_cnt > 0:
		var pct := int(round(clampf(1.0 - float(q_left) / float(q_tot), 0.0, 1.0) * 100.0))
		_sel_body.text = "Training: %s x%d (%d%%)  •  HP: %d%%" % [String(arch_names.get(q_arch, "Unit")), q_cnt, pct, int(round(hp_r * 100.0))]
		_sel_hp.value = hp_r * 100.0
	else:
		_sel_body.text = "%s  •  HP: %d%%" % [String(BLDG_ROLES.get(type_id, "Empire structure")), int(round(hp_r * 100.0))]
		_sel_hp.value = hp_r * 100.0
	_sel_hint.text = ("RMB Ground: Set Rally Flag%s  |  Esc: Clear" % (" (Active)" if has_rally else "")) if owner_id == 0 else "Esc: Clear Selection"

func update_selection(selected: Dictionary, packed: PackedFloat32Array, handles: PackedInt64Array, active_stance: int = -1) -> void:
	if selected.is_empty():
		_sel_panel.visible = false
		return
	var counts := {}
	var total := 0
	var hp_sum := 0.0
	var arch_names := {
		0: "Infantry", 1: "Cavalry", 2: "Catapult", 3: "Archer",
		6: "Support", 8: "Citizen", 10: "General", 11: "Patriot",
		13: "Scout", 17: "Elite",
	}
	for i in range(handles.size()):
		if not selected.has(handles[i]):
			continue
		var off := i * 10
		var arch := int(packed[off + 5])
		if arch >= 100:
			continue
		counts[arch] = int(counts.get(arch, 0)) + 1
		hp_sum += clampf(packed[off + 4], 0.0, 1.0)
		total += 1
	if total == 0:
		_sel_panel.visible = false
		return
	_sel_panel.visible = true
	_sel_stance_row.visible = true
	for sid in _stance_btns.keys():
		var sb: Button = _stance_btns[sid]
		sb.modulate = Color(1.0, 0.90, 0.45) if int(sid) == active_stance else Color(1.0, 1.0, 1.0)
	_sel_title.text = "SELECTED SQUAD (%d)" % total
	if counts.has(8) and counts.size() == 1:
		_set_cmd_tab(1)
	var parts: Array[String] = []
	for a in counts.keys():
		var nm: String = String(arch_names.get(a, "Unit"))
		parts.append("%dx %s" % [counts[a], nm])
	_sel_body.text = "  •  ".join(parts)
	_sel_hp.value = (hp_sum / float(total)) * 100.0
	_sel_hint.text = "RMB: Move/Attack  |  A+LMB: Attack-Move  |  F/D/G: Stance  |  Esc: Clear"

func set_debug_visible(vis: bool) -> void:
	_debug_pill.visible = vis

func toggle_debug() -> void:
	_debug_pill.visible = not _debug_pill.visible

func update_debug(fps: int, tick: int, units: int, hash_hex: String) -> void:
	_debug_label.text = "FPS:%d  |  Tick:%d  |  Units:%d  |  %s" % [fps, tick, units, hash_hex.left(12)]

func update_minimap_entities(units_packed: PackedFloat32Array, bldgs_packed: PackedFloat32Array, cam_center: Vector2, cam_dist: float) -> void:
	_unit_dots = units_packed
	_bldg_dots = bldgs_packed
	var half := cam_dist * 0.95
	_cam_rect_world = Rect2(cam_center.x - half, cam_center.y - half * 0.72, half * 2.0, half * 1.44)
	_minimap_ctrl.queue_redraw()

func set_marquee(rect: Rect2, active: bool) -> void:
	_marquee_rect = rect
	_marquee_active = active
	_marquee_ctrl.queue_redraw()

func _on_minimap_input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.button_index == MOUSE_BUTTON_LEFT:
		_dragging_map = event.pressed
		if event.pressed:
			_emit_map_click(event.position)
	elif event is InputEventMouseMotion and _dragging_map:
		_emit_map_click(event.position)

func _emit_map_click(local_pos: Vector2) -> void:
	var u := clampf(local_pos.x / MINIMAP_PX, 0.0, 1.0)
	var v := clampf(local_pos.y / MINIMAP_PX, 0.0, 1.0)
	if _tac_mode:
		minimap_clicked.emit(_tac_origin.x + u * _tac_span, _tac_origin.y + v * _tac_span)
	else:
		minimap_clicked.emit(u * WORLD_SIZE, v * WORLD_SIZE)

class _MinimapDrawer extends Control:
	var hud: RtsHud
	func _init(h: RtsHud) -> void:
		hud = h
	func _draw() -> void:
		var tex: Texture2D = hud._minimap_tex_tac if hud._tac_mode else hud._minimap_tex_full
		if tex != null:
			draw_texture_rect(tex, Rect2(Vector2.ZERO, size), false)
		var orig := hud._tac_origin if hud._tac_mode else Vector2.ZERO
		var span := hud._tac_span if hud._tac_mode else WORLD_SIZE
		var sx := size.x / span
		var sz := size.y / span
		var bp := hud._bldg_dots
		for i in range(bp.size() / 8):
			var off := i * 8
			var wx: float = bp[off]
			var wz: float = bp[off + 2]
			var own := clampi(int(bp[off + 4]), 0, 3)
			if own != 0 and hud._fow_dim > 4 and hud._fow_bytes.size() == hud._fow_dim * hud._fow_dim:
				var fx := clampi(int(wx * float(hud._fow_dim) / WORLD_SIZE), 0, hud._fow_dim - 1)
				var fz := clampi(int(wz * float(hud._fow_dim) / WORLD_SIZE), 0, hud._fow_dim - 1)
				if hud._fow_bytes[fz * hud._fow_dim + fx] == 0:
					continue
			var p := Vector2((wx - orig.x) * sx, (wz - orig.y) * sz)
			if p.x < -4 or p.x > size.x + 4 or p.y < -4 or p.y > size.y + 4:
				continue
			var col: Color = TEAM_COLORS[own]
			draw_rect(Rect2(p - Vector2(3, 3), Vector2(6, 6)), col)
		var up := hud._unit_dots
		for i in range(up.size() / 10):
			var off := i * 10
			var wx: float = up[off]
			var wz: float = up[off + 2]
			var own := clampi(int(up[off + 6]), 0, 3)
			if own != 0 and hud._fow_dim > 4 and hud._fow_bytes.size() == hud._fow_dim * hud._fow_dim:
				var fx := clampi(int(wx * float(hud._fow_dim) / WORLD_SIZE), 0, hud._fow_dim - 1)
				var fz := clampi(int(wz * float(hud._fow_dim) / WORLD_SIZE), 0, hud._fow_dim - 1)
				if hud._fow_bytes[fz * hud._fow_dim + fx] != 2:
					continue
			var p := Vector2((wx - orig.x) * sx, (wz - orig.y) * sz)
			if p.x < -2 or p.x > size.x + 2 or p.y < -2 or p.y > size.y + 2:
				continue
			var col: Color = TEAM_COLORS[own]
			draw_circle(p, 2.3, col)
		var r := hud._cam_rect_world
		draw_rect(
			Rect2((r.position.x - orig.x) * sx, (r.position.y - orig.y) * sz, maxf(10.0, r.size.x * sx), maxf(8.0, r.size.y * sz)),
			Color(1, 1, 1, 0.90), false, 1.4
		)
		if hud._alert_timer > 0.0:
			var ap := Vector2((hud._alert_world_pos.x - orig.x) * sx, (hud._alert_world_pos.y - orig.y) * sz)
			var pulse := fmod(5.0 - hud._alert_timer, 1.0)
			draw_arc(ap, 5.0 + pulse * 18.0, 0.0, TAU, 28, Color(1.0, 0.16, 0.14, 1.0 - pulse), 3.0)
			draw_arc(ap, 3.0 + pulse * 12.0, 0.0, TAU, 24, Color(1.0, 0.92, 0.45, (1.0 - pulse) * 0.95), 1.8)
			draw_circle(ap, 3.2, Color(1.0, 0.20, 0.16, 0.95))

class _MarqueeDrawer extends Control:
	var hud: RtsHud
	func _init(h: RtsHud) -> void:
		hud = h
	func _draw() -> void:
		if not hud._marquee_active:
			return
		draw_rect(hud._marquee_rect, Color(0.96, 0.82, 0.34, 0.16), true)
		draw_rect(hud._marquee_rect, Color(0.98, 0.84, 0.36, 0.92), false, 2.0)
