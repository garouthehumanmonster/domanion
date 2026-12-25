class_name RtsHud
extends CanvasLayer

signal train_requested(arch_id: int)
signal build_requested(type_id: int)
signal minimap_clicked(world_x: float, world_z: float)

const WORLD_SIZE := 4096.0
const MINIMAP_PX := 200.0
const TEAM_COLORS := [
	Color(0.88, 0.24, 0.22),
	Color(0.26, 0.50, 0.94),
	Color(0.24, 0.72, 0.34),
	Color(0.92, 0.74, 0.22),
]

var _res_label: Label
var _debug_pill: PanelContainer
var _debug_label: Label
var _minimap_tex: ImageTexture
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

func _ready() -> void:
	_slate_style = StyleBoxFlat.new()
	_slate_style.bg_color = Color(0.075, 0.088, 0.112, 0.88)
	_slate_style.border_color = Color(0.68, 0.54, 0.28, 0.88)
	_slate_style.set_border_width_all(2)
	_slate_style.set_corner_radius_all(6)
	_slate_style.content_margin_left = 12
	_slate_style.content_margin_right = 12
	_slate_style.content_margin_top = 6
	_slate_style.content_margin_bottom = 6

	_btn_style = StyleBoxFlat.new()
	_btn_style.bg_color = Color(0.12, 0.14, 0.18, 0.92)
	_btn_style.border_color = Color(0.56, 0.45, 0.25, 0.78)
	_btn_style.set_border_width_all(1)
	_btn_style.set_corner_radius_all(4)
	_btn_style.content_margin_left = 8
	_btn_style.content_margin_right = 8
	_btn_style.content_margin_top = 5
	_btn_style.content_margin_bottom = 5

	_btn_hover = _btn_style.duplicate() as StyleBoxFlat
	_btn_hover.bg_color = Color(0.22, 0.20, 0.14, 0.96)
	_btn_hover.border_color = Color(0.92, 0.76, 0.38, 1.0)

	# Fullscreen marquee overlay (behind panels, mouse-ignore)
	_marquee_ctrl = _MarqueeDrawer.new(self)
	_marquee_ctrl.set_anchors_preset(Control.PRESET_FULL_RECT)
	_marquee_ctrl.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(_marquee_ctrl)

	# Top resource strip
	var top_bar := PanelContainer.new()
	top_bar.add_theme_stylebox_override("panel", _slate_style)
	top_bar.position = Vector2(14, 12)
	top_bar.custom_minimum_size = Vector2(740, 36)
	add_child(top_bar)

	_res_label = Label.new()
	_res_label.add_theme_font_size_override("font_size", 14)
	_res_label.add_theme_color_override("font_color", Color(0.95, 0.90, 0.78))
	_res_label.text = "DOMINION 2026  |  FOOD: 200   TIMBER: 200   METAL: 100   OIL: 0   WEALTH: 150   KNOW: 50   POP: 0/0   AGE I"
	top_bar.add_child(_res_label)

	# Toggleable F3 Debug Pill (top-right)
	_debug_pill = PanelContainer.new()
	_debug_pill.add_theme_stylebox_override("panel", _slate_style)
	_debug_pill.set_anchors_preset(Control.PRESET_TOP_RIGHT)
	_debug_pill.offset_left = -330
	_debug_pill.offset_right = -14
	_debug_pill.offset_top = 12
	_debug_pill.offset_bottom = 48
	_debug_pill.visible = false
	add_child(_debug_pill)

	_debug_label = Label.new()
	_debug_label.add_theme_font_size_override("font_size", 12)
	_debug_label.add_theme_color_override("font_color", Color(0.84, 0.90, 0.80))
	_debug_pill.add_child(_debug_label)

	# Bottom-left 2D Minimap panel (matched 6px padding so texture fills border cleanly)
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
	mm_panel.offset_top = -(14 + MINIMAP_PX + 12)
	mm_panel.offset_bottom = -14
	add_child(mm_panel)

	_minimap_ctrl = _MinimapDrawer.new(self)
	_minimap_ctrl.custom_minimum_size = Vector2(MINIMAP_PX, MINIMAP_PX)
	_minimap_ctrl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_minimap_ctrl.size_flags_vertical = Control.SIZE_EXPAND_FILL
	_minimap_ctrl.gui_input.connect(_on_minimap_input)
	mm_panel.add_child(_minimap_ctrl)

	# Bottom-right compact Command Card
	var cmd_panel := PanelContainer.new()
	cmd_panel.add_theme_stylebox_override("panel", _slate_style)
	cmd_panel.set_anchors_preset(Control.PRESET_BOTTOM_RIGHT)
	cmd_panel.offset_left = -436
	cmd_panel.offset_right = -14
	cmd_panel.offset_top = -106
	cmd_panel.offset_bottom = -14
	add_child(cmd_panel)

	var vbox := VBoxContainer.new()
	vbox.add_theme_constant_override("separation", 6)
	cmd_panel.add_child(vbox)

	var train_row := HBoxContainer.new()
	train_row.add_theme_constant_override("separation", 5)
	vbox.add_child(train_row)
	for entry in [["[Q] Cit", 8], ["[W] Inf", 0], ["[E] Cav", 1], ["[R] Bow", 3], ["[T] Cat", 2]]:
		var b := _make_btn(String(entry[0]))
		var arch_id: int = int(entry[1])
		b.pressed.connect(func(): train_requested.emit(arch_id))
		train_row.add_child(b)

	var build_row := HBoxContainer.new()
	build_row.add_theme_constant_override("separation", 5)
	vbox.add_child(build_row)
	for entry in [["[1] Farm", 1], ["[2] Barr", 7], ["[3] Mkt", 5], ["[4] Towr", 10]]:
		var b := _make_btn(String(entry[0]))
		var tid: int = int(entry[1])
		b.pressed.connect(func(): build_requested.emit(tid))
		build_row.add_child(b)

func _make_btn(txt: String) -> Button:
	var b := Button.new()
	b.text = txt
	b.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	b.add_theme_font_size_override("font_size", 12)
	b.add_theme_stylebox_override("normal", _btn_style)
	b.add_theme_stylebox_override("hover", _btn_hover)
	b.add_theme_stylebox_override("pressed", _btn_hover)
	b.add_theme_color_override("font_color", Color(0.95, 0.89, 0.72))
	b.focus_mode = Control.FOCUS_NONE
	return b

func bake_minimap(sim: DominionSimBridge) -> void:
	var dim := 128
	var grid := sim.sample_height_grid(dim, 0.0, 0.0, WORLD_SIZE)
	var img := Image.create(dim, dim, false, Image.FORMAT_RGBA8)
	for gz in range(dim):
		for gx in range(dim):
			var h: float = grid[gz * dim + gx]
			var c: Color
			if h < -0.1:
				c = Color(0.11, 0.25, 0.42)
			elif h < 18.0:
				var t := clampf(h / 18.0, 0.0, 1.0)
				c = Color(0.20, 0.36, 0.14).lerp(Color(0.32, 0.44, 0.18), t)
			else:
				var t := clampf((h - 18.0) / 60.0, 0.0, 1.0)
				c = Color(0.32, 0.44, 0.18).lerp(Color(0.55, 0.52, 0.46), t)
			img.set_pixel(gx, gz, c)
	_minimap_tex = ImageTexture.create_from_image(img)
	_minimap_ctrl.queue_redraw()

func update_resources(res: PackedInt32Array) -> void:
	if res.size() < 9:
		return
	var roman := ["I", "II", "III", "IV", "V", "VI", "VII", "VIII"]
	var age_s: String = roman[clampi(res[8], 0, 7)]
	_res_label.text = "FOOD: %d   TIMBER: %d   METAL: %d   OIL: %d   WEALTH: %d   KNOW: %d   POP: %d/%d   AGE %s" % [
		res[0], res[1], res[2], res[3], res[4], res[5], res[6], res[7], age_s
	]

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
	minimap_clicked.emit(u * WORLD_SIZE, v * WORLD_SIZE)

class _MinimapDrawer extends Control:
	var hud: RtsHud
	func _init(h: RtsHud) -> void:
		hud = h
	func _draw() -> void:
		if hud._minimap_tex != null:
			draw_texture_rect(hud._minimap_tex, Rect2(Vector2.ZERO, size), false)
		var sx := size.x / WORLD_SIZE
		var sz := size.y / WORLD_SIZE
		# Buildings (squares)
		var bp := hud._bldg_dots
		for i in range(bp.size() / 8):
			var off := i * 8
			var col: Color = TEAM_COLORS[clampi(int(bp[off + 4]), 0, 3)]
			var p := Vector2(bp[off] * sx, bp[off + 2] * sz)
			draw_rect(Rect2(p - Vector2(3, 3), Vector2(6, 6)), col)
		# Units (small dots)
		var up := hud._unit_dots
		for i in range(up.size() / 10):
			var off := i * 10
			var col: Color = TEAM_COLORS[clampi(int(up[off + 6]), 0, 3)]
			var p := Vector2(up[off] * sx, up[off + 2] * sz)
			draw_circle(p, 2.1, col)
		# Camera viewport rectangle
		var r := hud._cam_rect_world
		draw_rect(Rect2(r.position.x * sx, r.position.y * sz, maxf(8.0, r.size.x * sx), maxf(6.0, r.size.y * sz)), Color(1, 1, 1, 0.92), false, 1.5)

class _MarqueeDrawer extends Control:
	var hud: RtsHud
	func _init(h: RtsHud) -> void:
		hud = h
	func _draw() -> void:
		if not hud._marquee_active:
			return
		draw_rect(hud._marquee_rect, Color(0.96, 0.82, 0.34, 0.16), true)
		draw_rect(hud._marquee_rect, Color(0.98, 0.84, 0.36, 0.92), false, 2.0)
