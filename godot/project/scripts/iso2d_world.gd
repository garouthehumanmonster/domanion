extends Node2D

const WORLD_W := 2560.0
const WORLD_H := 1440.0
const SPLAT_W := 640
const SPLAT_H := 360

var sim: DominionSimBridge
var hud: RtsHud
var cam: Camera2D
var ground_rect: ColorRect
var ground_mat: ShaderMaterial
var shadow_layer: Node2D
var ysort_layer: Node2D
var vfx_layer: Node2D

var scene_mode := ""
var playable_mode := false
var shot_path := ""
var verify_mode := false
var frame_num := 0
var elapsed := 0.0
var start_msec := 0
var _sim_accum := 0.0
var _last_age := 0

var _tex_cache: Dictionary = {}
var _units: Array[Dictionary] = []
var _slashes: Array[Dictionary] = []
var _puffs: Array[Dictionary] = []
var _pings: Array[Dictionary] = []
var _gulls: Array[Dictionary] = []
var _wakes: Array[Dictionary] = []
var _ao_tex: ImageTexture
var _ring_red_tex: ImageTexture
var _ring_blue_tex: ImageTexture
var _ring_sel_tex: ImageTexture
var _ring_ping_tex: ImageTexture
var _slash_tex: ImageTexture
var _smoke_tex: ImageTexture
var _flash_tex: ImageTexture
var _hp_bg_tex: ImageTexture
var _hp_fill_tex: ImageTexture
var _wake_tex: ImageTexture
var _gull_tex: ImageTexture

# Live playable RTS state (maps exact SimWorld coords <-> 2:1 iso screen space)
var _plaza_sim := Vector2(2048.0, 2048.0)
const ISO_ORIGIN := Vector2(1280.0, 720.0)
const ISO_SCALE := 11.2
var _bldg_nodes: Dictionary = {}
var _unit_nodes: Dictionary = {}
var _dying_2d: Array[Dictionary] = []
var _selected: Dictionary = {}
var _box_start := Vector2.ZERO
var _box_curr := Vector2.ZERO
var _box_dragging := false
var _box_overlay: ColorRect
var _sfx: SfxManager
var _fow_bytes: PackedByteArray = PackedByteArray()
const FOW_DIM := 128
var _last_fow_tick := -999
var _build_ghost_type := -1
var _chimney_pos := Vector2.ZERO
var _smoke_timer := 0.0

var _cam_target := Vector2(1280.0, 720.0)
var _cam_zoom := 1.0
var _pan_vel := Vector2.ZERO
var _shake := 0.0

func _sim_to_iso(wx: float, wz: float) -> Vector2:
	var dx := wx - _plaza_sim.x
	var dz := wz - _plaza_sim.y
	return Vector2(ISO_ORIGIN.x + (dx - dz) * ISO_SCALE, ISO_ORIGIN.y + (dx + dz) * ISO_SCALE * 0.5)

func _iso_to_sim(p: Vector2) -> Vector2:
	var px := (p.x - ISO_ORIGIN.x) / ISO_SCALE
	var py := (p.y - ISO_ORIGIN.y) / (ISO_SCALE * 0.5)
	return Vector2(_plaza_sim.x + (px + py) * 0.5, _plaza_sim.y + (py - px) * 0.5)

func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	verify_mode = args.has("--verify")
	for ai in range(args.size() - 1):
		if args[ai] == "--shot":
			shot_path = args[ai + 1]
		elif args[ai] == "--scene":
			scene_mode = args[ai + 1]
	playable_mode = args.has("--play") or scene_mode.is_empty()
	if scene_mode.is_empty():
		scene_mode = "play"

	_build_helper_textures()

	# Wire real deterministic DominionSimBridge first so playable mode can sample real sim terrain!
	sim = DominionSimBridge.new()
	var thtr := ProjectSettings.globalize_path("res://../../assets/compiled/theatres/continent_2026.thtr")
	var ok := sim.init_skirmish(2026001, 4, 0, thtr)
	if ok:
		_plaza_sim = Vector2(sim.get_start_x(0), sim.get_start_z(0))
		if args.has("--clash-demo"):
			sim.spawn_skirmish_20v20(_plaza_sim.x + 42.0, _plaza_sim.y + 18.0)

	# Crisp 2D ground canvas shaded with matching hand-painted seamless terrain tiles
	ground_rect = ColorRect.new()
	ground_rect.size = Vector2(WORLD_W, WORLD_H)
	ground_rect.position = Vector2.ZERO
	ground_rect.z_index = -20
	ground_mat = ShaderMaterial.new()
	ground_mat.shader = load("res://shaders/iso2d_terrain.gdshader") as Shader
	ground_mat.set_shader_parameter("u_world_size", Vector2(WORLD_W, WORLD_H))
	ground_mat.set_shader_parameter("u_tile_px", 210.0)
	ground_mat.set_shader_parameter("u_age_warmth", 1.0 if (scene_mode == "age3" or scene_mode == "clash_age3") else 0.0)
	_bind_terrain_tiles()
	ground_rect.material = ground_mat
	add_child(ground_rect)

	shadow_layer = Node2D.new()
	shadow_layer.z_index = -5
	add_child(shadow_layer)

	ysort_layer = Node2D.new()
	ysort_layer.y_sort_enabled = true
	ysort_layer.z_index = 0
	add_child(ysort_layer)

	vfx_layer = Node2D.new()
	vfx_layer.z_index = 20
	add_child(vfx_layer)

	_sfx = SfxManager.new()
	_sfx.muted = (not shot_path.is_empty()) or verify_mode
	add_child(_sfx)

	cam = Camera2D.new()
	cam.position_smoothing_enabled = false
	cam.enabled = true
	add_child(cam)

	var shade_img := Image.create(SPLAT_W, SPLAT_H, false, Image.FORMAT_RGBA8)
	shade_img.fill(Color(1.0, 1.0, 1.0, 1.0))
	var splat_img := Image.create(SPLAT_W, SPLAT_H, false, Image.FORMAT_RGBA8)
	splat_img.fill(Color(0.0, 0.0, 0.0, 0.0))

	if playable_mode and ok:
		_build_playable_world(splat_img, shade_img)
		_cam_target = ISO_ORIGIN + Vector2(0.0, -20.0)
		_cam_zoom = 0.92
	elif scene_mode == "clash" or scene_mode == "clash_age3":
		_build_clash_scene(splat_img, shade_img, scene_mode == "clash_age3")
		_cam_target = Vector2(1280.0, 690.0)
		_cam_zoom = 1.02
	elif scene_mode == "coast":
		_build_city_scene(splat_img, shade_img, 0)
		_cam_target = Vector2(920.0, 445.0)
		_cam_zoom = 0.88
	else:
		var age_lvl := 2 if scene_mode == "age3" else 0
		_build_city_scene(splat_img, shade_img, age_lvl)
		_cam_target = Vector2(1250.0, 675.0)
		_cam_zoom = 0.90

	cam.position = _cam_target
	cam.zoom = Vector2(_cam_zoom, _cam_zoom)

	ground_mat.set_shader_parameter("u_splat", ImageTexture.create_from_image(splat_img))
	ground_mat.set_shader_parameter("u_shade", ImageTexture.create_from_image(shade_img))

	if ok and verify_mode:
		var parity_ok := sim.run_parity_check()
		sim.step_ticks(20)
		print("ISO2D_SMOKE_OK parity=%s tick=%d entities=%d hash=%s" % [
			str(parity_ok), sim.get_tick(), sim.get_entity_count(), sim.get_state_hash_hex()
		])

	# Reuse crisp hammered-bronze RTS HUD & connect live signals!
	hud = RtsHud.new()
	add_child(hud)
	if playable_mode:
		hud.train_requested.connect(_on_train_req)
		hud.build_requested.connect(_on_build_req)
		hud.advance_age_requested.connect(_on_advance_age)
		hud.research_tech_requested.connect(_on_research_tech)
		hud.minimap_clicked.connect(_on_minimap_click)
		hud.town_alarm_requested.connect(func(): if sim != null: sim.issue_town_alarm(0))
		hud.stop_requested.connect(_on_stop_req)
		_box_overlay = ColorRect.new()
		_box_overlay.color = Color(0.95, 0.84, 0.42, 0.22)
		_box_overlay.visible = false
		_box_overlay.mouse_filter = Control.MOUSE_FILTER_IGNORE
		hud.add_child(_box_overlay)
	if ok:
		var res := sim.get_player_resources(0)
		if scene_mode == "age3" or scene_mode == "clash_age3":
			res[8] = 2
		hud.update_resources(res, sim.get_player_econ_rates(0), int(sim.get_tick()))
		_fow_bytes = sim.get_fow_grid(0, FOW_DIM)
		var terr := sim.get_territory_grid(512)
		if terr.size() == 512 * 512:
			hud.bake_minimap(sim, terr, _plaza_sim, 960.0, _fow_bytes, FOW_DIM)
		hud.update_minimap_entities(sim.get_entities_packed(), sim.get_buildings_packed(), _plaza_sim, 140.0)
		if playable_mode:
			_sync_sim_buildings()
			_sync_sim_units(0.016)
			hud.update_tech_drawer(sim, int(res[8]), sim.get_tech_mask(0))

	start_msec = Time.get_ticks_msec()

func _bind_terrain_tiles() -> void:
	var slots := [
		["u_grass_a", "tile_grass_a"],
		["u_grass_b", "tile_grass_b"],
		["u_grass_lush", "tile_grass_lush"],
		["u_cobble", "tile_cobble"],
		["u_road", "tile_road_dirt"],
		["u_sand", "tile_sand"],
		["u_water", "tile_water"],
	]
	for s in slots:
		var tex := _load_tile(s[1])
		if tex != null:
			ground_mat.set_shader_parameter(s[0], tex)

func _load_tile(nm: String) -> Texture2D:
	var p := "res://assets/iso_tiles/%s.png" % nm
	if ResourceLoader.exists(p):
		return load(p) as Texture2D
	if nm == "tile_grass_lush" and ResourceLoader.exists("res://assets/iso_tiles/tile_grass_a.png"):
		return load("res://assets/iso_tiles/tile_grass_a.png") as Texture2D
	# Safe minimal neutral fallback texture so scene still boots before tiles land
	var fb := Image.create(64, 64, false, Image.FORMAT_RGB8)
	var c := Color(0.42, 0.56, 0.25)
	if nm.contains("cobble"): c = Color(0.76, 0.72, 0.62)
	elif nm.contains("road"): c = Color(0.68, 0.56, 0.38)
	elif nm.contains("sand"): c = Color(0.84, 0.76, 0.55)
	elif nm.contains("water"): c = Color(0.18, 0.54, 0.66)
	elif nm.contains("lush"): c = Color(0.28, 0.42, 0.19)
	fb.fill(c)
	return ImageTexture.create_from_image(fb)

func _load_sprite(nm: String) -> Texture2D:
	if _tex_cache.has(nm):
		return _tex_cache[nm]
	var p := "res://assets/iso_sprites/%s.png" % nm
	var t: Texture2D = load(p) as Texture2D if ResourceLoader.exists(p) else null
	_tex_cache[nm] = t
	return t

func _build_helper_textures() -> void:
	# Soft radial contact AO oval
	var ao := Image.create(64, 32, false, Image.FORMAT_RGBA8)
	for y in range(32):
		for x in range(64):
			var dx := (float(x) - 31.5) / 31.5
			var dy := (float(y) - 15.5) / 15.5
			var d := sqrt(dx * dx + dy * dy)
			var a := clampf(1.0 - d, 0.0, 1.0)
			a = a * a * 0.46
			ao.set_pixel(x, y, Color(0.06, 0.09, 0.11, a))
	_ao_tex = ImageTexture.create_from_image(ao)

	# Subtle crisp elliptical faction rings + selection / order ping rings
	_ring_red_tex = _make_ring_tex(Color(0.86, 0.24, 0.18, 0.72))
	_ring_blue_tex = _make_ring_tex(Color(0.24, 0.48, 0.82, 0.72))
	_ring_sel_tex = _make_ring_tex(Color(0.98, 0.90, 0.36, 0.95))
	_ring_ping_tex = _make_ring_tex(Color(0.46, 0.96, 0.56, 0.90))

	# Soft gunpowder / chimney smoke puff
	var sm := Image.create(48, 48, false, Image.FORMAT_RGBA8)
	for y in range(48):
		for x in range(48):
			var d := Vector2(x - 23.5, y - 23.5).length() / 22.0
			var a := clampf(1.0 - d, 0.0, 1.0)
			a = pow(a, 1.45) * 0.78
			sm.set_pixel(x, y, Color(0.92, 0.90, 0.86, a))
	_smoke_tex = ImageTexture.create_from_image(sm)

	# Warm gunpowder muzzle flash burst
	var fl := Image.create(32, 32, false, Image.FORMAT_RGBA8)
	for y in range(32):
		for x in range(32):
			var d := Vector2(x - 15.5, y - 15.5).length() / 15.0
			var a := clampf(1.0 - d, 0.0, 1.0)
			fl.set_pixel(x, y, Color(1.0, 0.86, 0.42, a * a * 0.95))
	_flash_tex = ImageTexture.create_from_image(fl)

	# Subtle water wake ellipse around ships
	_wake_tex = _make_ring_tex(Color(0.92, 0.97, 0.98, 0.58))

	# Simple crisp soaring seagull V-silhouette
	var gl := Image.create(24, 10, false, Image.FORMAT_RGBA8)
	for x in range(2, 22):
		var t := absf(float(x) - 11.5) / 10.0
		var y := int(round(6.0 - sin(t * PI) * 4.2))
		gl.set_pixel(x, clampi(y, 0, 9), Color(0.98, 0.98, 0.96, 0.88))
		gl.set_pixel(x, clampi(y + 1, 0, 9), Color(0.86, 0.89, 0.92, 0.65))
	_gull_tex = ImageTexture.create_from_image(gl)

	var hbg := Image.create(1, 1, false, Image.FORMAT_RGBA8)
	hbg.fill(Color(0.08, 0.07, 0.06, 0.78))
	_hp_bg_tex = ImageTexture.create_from_image(hbg)
	var hfl := Image.create(1, 1, false, Image.FORMAT_RGBA8)
	hfl.fill(Color.WHITE)
	_hp_fill_tex = ImageTexture.create_from_image(hfl)

	# Tapered curved crescent slash arc (NO opaque white donut!)
	var sl := Image.create(96, 64, false, Image.FORMAT_RGBA8)
	for y in range(64):
		for x in range(96):
			var u := (float(x) - 48.0) / 42.0
			var v := (float(y) - 38.0) / 28.0
			var r := sqrt(u * u + v * v)
			var ang := atan2(v, u)
			if ang < -2.65 or ang > -0.35:
				continue
			var t := clampf((ang + 2.65) / 2.30, 0.0, 1.0)
			var taper := sin(t * PI)
			var thick := 0.16 * taper
			var d := absf(r - 0.78)
			var a := clampf(1.0 - d / maxf(thick, 0.01), 0.0, 1.0) * taper * 0.85
			sl.set_pixel(x, y, Color(1.0, 0.96, 0.84, a))
	_slash_tex = ImageTexture.create_from_image(sl)

	var sp := Image.create(12, 12, false, Image.FORMAT_RGBA8)
	for y in range(12):
		for x in range(12):
			var d := Vector2(x - 5.5, y - 5.5).length() / 5.5
			var a := clampf(1.0 - d, 0.0, 1.0)
			sp.set_pixel(x, y, Color(1.0, 0.86, 0.48, a * a))
	_smoke_tex = ImageTexture.create_from_image(sp) if _smoke_tex == null else _smoke_tex

func _make_ring_tex(col: Color) -> ImageTexture:
	var img := Image.create(64, 32, false, Image.FORMAT_RGBA8)
	for y in range(32):
		for x in range(64):
			var dx := (float(x) - 31.5) / 27.0
			var dy := (float(y) - 15.5) / 12.5
			var d := absf(sqrt(dx * dx + dy * dy) - 0.96)
			var a := clampf(1.0 - d / 0.14, 0.0, 1.0) * col.a
			img.set_pixel(x, y, Color(col.r, col.g, col.b, a))
	return ImageTexture.create_from_image(img)

func _w2s(p: Vector2) -> Vector2:
	return Vector2(p.x * float(SPLAT_W) / WORLD_W, p.y * float(SPLAT_H) / WORLD_H)

func _paint_iso_diamond(img: Image, center: Vector2, rx: float, ry: float, ch: int, val: float, feather: float) -> void:
	var cs := _w2s(center)
	var rsx := rx * float(SPLAT_W) / WORLD_W
	var rsy := ry * float(SPLAT_H) / WORLD_H
	var x0 := maxi(0, int(cs.x - rsx - feather - 2))
	var x1 := mini(SPLAT_W - 1, int(cs.x + rsx + feather + 2))
	var y0 := maxi(0, int(cs.y - rsy - feather - 2))
	var y1 := mini(SPLAT_H - 1, int(cs.y + rsy + feather + 2))
	for y in range(y0, y1 + 1):
		for x in range(x0, x1 + 1):
			var d := absf(float(x) - cs.x) / maxf(rsx, 1.0) + absf(float(y) - cs.y) / maxf(rsy, 1.0)
			var w := clampf((1.0 - d) / maxf(feather / maxf(rsx, 1.0), 0.05) + 0.5, 0.0, 1.0) * val
			if w <= 0.001:
				continue
			var c := img.get_pixel(x, y)
			if ch == 0: c.r = maxf(c.r, w)
			elif ch == 1: c.g = maxf(c.g, w)
			elif ch == 2: c.b = maxf(c.b, w)
			else: c.a = maxf(c.a, w)
			img.set_pixel(x, y, c)

func _paint_segment(img: Image, a: Vector2, b: Vector2, width_px: float, ch: int, val: float) -> void:
	var sa := _w2s(a)
	var sb := _w2s(b)
	var r := width_px * float(SPLAT_W) / WORLD_W
	var ba := sb - sa
	var bb := maxf(ba.length_squared(), 0.001)
	var x0 := maxi(0, int(minf(sa.x, sb.x) - r * 2.0 - 2))
	var x1 := mini(SPLAT_W - 1, int(maxf(sa.x, sb.x) + r * 2.0 + 2))
	var y0 := maxi(0, int(minf(sa.y, sb.y) - r * 2.0 - 2))
	var y1 := mini(SPLAT_H - 1, int(maxf(sa.y, sb.y) + r * 2.0 + 2))
	for y in range(y0, y1 + 1):
		for x in range(x0, x1 + 1):
			var p := Vector2(float(x), float(y))
			var t := clampf((p - sa).dot(ba) / bb, 0.0, 1.0)
			var proj := sa + ba * t
			# Account for 2:1 iso vertical foreshortening
			var dv := Vector2(p.x - proj.x, (p.y - proj.y) * 1.95)
			var d := dv.length()
			var w := clampf(1.0 - (d - r * 0.45) / maxf(r * 0.85, 1.0), 0.0, 1.0) * val
			if w <= 0.001:
				continue
			var c := img.get_pixel(x, y)
			if ch == 0: c.r = maxf(c.r, w)
			elif ch == 1: c.g = maxf(c.g, w)
			elif ch == 2: c.b = maxf(c.b, w)
			else: c.a = maxf(c.a, w)
			img.set_pixel(x, y, c)

func _paint_shade_blob(shade_img: Image, center: Vector2, rx: float, ry: float, strength: float) -> void:
	var cs := _w2s(center)
	var rsx := rx * float(SPLAT_W) / WORLD_W
	var rsy := ry * float(SPLAT_H) / WORLD_H
	var x0 := maxi(0, int(cs.x - rsx - 1))
	var x1 := mini(SPLAT_W - 1, int(cs.x + rsx + 1))
	var y0 := maxi(0, int(cs.y - rsy - 1))
	var y1 := mini(SPLAT_H - 1, int(cs.y + rsy + 1))
	for y in range(y0, y1 + 1):
		for x in range(x0, x1 + 1):
			var dx := (float(x) - cs.x) / maxf(rsx, 1.0)
			var dy := (float(y) - cs.y) / maxf(rsy, 1.0)
			var d := sqrt(dx * dx + dy * dy)
			if d >= 1.0:
				continue
			var w := (1.0 - d) * (1.0 - d) * strength
			var c := shade_img.get_pixel(x, y)
			c.r = minf(c.r, 1.0 - w)
			shade_img.set_pixel(x, y, c)

func _spawn_prop(sprite_name: String, foot_pos: Vector2, target_h: float, flip_h: bool = false, ao_w: float = 0.0, cast_shadow: bool = true, tint: Color = Color.WHITE) -> Sprite2D:
	var tex := _load_sprite(sprite_name)
	if tex == null:
		return null
	var sc := target_h / maxf(float(tex.get_height()), 1.0)
	var sp := Sprite2D.new()
	sp.texture = tex
	sp.centered = false
	sp.flip_h = flip_h
	# Bottom-center anchor so foot_pos is the EXACT ground contact line!
	var fw := float(tex.get_width())
	var fh := float(tex.get_height())
	sp.offset = Vector2(-fw * 0.5, -fh * 0.88)
	sp.scale = Vector2(sc, sc)
	sp.position = foot_pos
	sp.modulate = tint
	ysort_layer.add_child(sp)

	if ao_w > 0.0:
		var ao := Sprite2D.new()
		ao.texture = _ao_tex
		ao.position = foot_pos + Vector2(0.0, -2.0)
		ao.scale = Vector2(ao_w / 64.0, (ao_w * 0.44) / 32.0)
		shadow_layer.add_child(ao)

	# REAL skewed directional ground shadow matching upper-left sunlight -> lower-right shadow!
	if cast_shadow:
		var sh := Sprite2D.new()
		sh.texture = tex
		sh.centered = false
		sh.flip_h = flip_h
		sh.offset = Vector2(-fw * 0.5, -fh * 0.88)
		# Negative X shear maps sprite top (-y) to +x (RIGHT) and slightly -y (down-right ground projection)
		sh.transform = Transform2D(
			Vector2(sc * 0.96, sc * 0.06),
			Vector2(-sc * 0.62, sc * 0.34),
			foot_pos + Vector2(2.0, -2.0)
		)
		sh.modulate = Color(0.03, 0.06, 0.11, 0.30)
		shadow_layer.add_child(sh)

	return sp

func _spawn_unit_2d(sprite_name: String, foot_pos: Vector2, target_h: float, team: int, flip_h: bool, pose: int = 0) -> Dictionary:
	var tex := _load_sprite(sprite_name)
	if tex == null:
		return {}
	var ring := Sprite2D.new()
	ring.texture = _ring_blue_tex if team == 1 else _ring_red_tex
	ring.position = foot_pos + Vector2(0.0, -1.0)
	ring.scale = Vector2(0.56, 0.56) if not sprite_name.contains("cavalry") and not sprite_name.contains("cannon") and not sprite_name.contains("catapult") else Vector2(0.86, 0.86)
	shadow_layer.add_child(ring)

	var sp := _spawn_prop(sprite_name, foot_pos, target_h, flip_h, 28.0 if not sprite_name.contains("cavalry") else 46.0, true)
	var d := {
		"sp": sp, "ring": ring, "base_pos": foot_pos, "team": team,
		"pose": pose, "phase": randf() * TAU, "flip": flip_h,
	}
	_units.append(d)
	return d

func _build_city_scene(splat: Image, shade: Image, age_lvl: int) -> void:
	# 1) Jagged natural NW Aegean coastline helper so dock & ships sit EXACTLY in water!
	var coast_y := func(wx: float) -> float:
		var cove := sin(wx * 0.0085 + 0.5) * 44.0 + sin(wx * 0.021 - 0.8) * 16.0
		return 560.0 - wx * 0.42 + cove
	for x in range(SPLAT_W):
		var wx := float(x) * WORLD_W / float(SPLAT_W)
		var cl: float = coast_y.call(wx)
		for y in range(SPLAT_H):
			var wy := float(y) * WORLD_H / float(SPLAT_H)
			var dist := cl - wy # >0 is sea!
			if dist > -62.0:
				var c := splat.get_pixel(x, y)
				if dist > -56.0:
					c.b = maxf(c.b, clampf((dist + 56.0) / 56.0, 0.0, 1.0))
				if dist > 0.0:
					c.a = maxf(c.a, clampf(dist / 135.0, 0.0, 1.0))
				splat.set_pixel(x, y, c)

	# 2) Clean Roman Forum flagstone plaza (exact crisp 2:1 iso diamond — ZERO stretched blur!)
	var plaza := Vector2(1240.0, 745.0)
	_paint_iso_diamond(splat, plaza, 355.0, 182.0, 0, 1.0, 5.0)
	# Small secondary stone terrace for Temple & Barracks
	_paint_iso_diamond(splat, Vector2(1590.0, 620.0), 140.0, 74.0, 0, 0.92, 6.0)
	_paint_iso_diamond(splat, Vector2(1470.0, 860.0), 155.0, 82.0, 0, 0.95, 6.0)

	# 3) Sunlit packed-ochre country roads connecting EVERY doorway cleanly (reaches dock planks!)
	var dock_pt := Vector2(735.0, coast_y.call(735.0) + 12.0)
	_paint_segment(splat, plaza + Vector2(-40.0, -40.0), dock_pt + Vector2(12.0, 8.0), 46.0, 1, 0.96) # Harbor road
	_paint_segment(splat, plaza + Vector2(120.0, -35.0), Vector2(1590.0, 620.0), 44.0, 0, 0.85) # Forum -> Temple lane
	_paint_segment(splat, plaza + Vector2(110.0, 45.0), Vector2(1980.0, 1080.0), 50.0, 1, 0.90) # East trade road
	_paint_segment(splat, plaza + Vector2(-140.0, 35.0), Vector2(755.0, 695.0), 42.0, 1, 0.88) # Farm lane
	_paint_segment(splat, plaza + Vector2(-40.0, 95.0), Vector2(1070.0, 1045.0), 40.0, 1, 0.85) # Blacksmith lane

	# 4) Choose cohesive age-matched architecture
	var sp_cit := "age3_citadel" if age_lvl >= 2 else "citadel"
	var sp_bar := "age3_barracks" if age_lvl >= 2 else "barracks"
	var sp_hou := "age3_house" if age_lvl >= 2 else "house"
	var sp_tow := "age3_tower" if age_lvl >= 2 else "tower"
	var sp_gat := "age3_gate" if age_lvl >= 2 else "roman_wall_gate"
	var wall_tint := Color(1.0, 0.98, 0.93) if age_lvl >= 2 else Color(0.88, 0.90, 0.94)
	var temple_tint := Color(0.98, 0.94, 0.87) if age_lvl >= 2 else Color.WHITE

	# 5) Deliberate non-overlapping city layout (generous breathing room around every footprint!)
	_spawn_prop(sp_cit, Vector2(1140.0, 650.0), 245.0, false, 240.0, true)
	_spawn_prop(sp_tow, Vector2(885.0, 560.0), 205.0, false, 98.0, true)
	_spawn_prop("market", Vector2(1375.0, 560.0), 148.0, false, 148.0, true, temple_tint)
	_spawn_prop("temple_roman", Vector2(1615.0, 645.0), 185.0, false, 165.0, true, temple_tint)
	_spawn_prop(sp_bar, Vector2(1475.0, 880.0), 182.0, false, 182.0, true)
	_spawn_prop("blacksmith", Vector2(1070.0, 1015.0), 142.0, false, 130.0, true, temple_tint)
	_chimney_pos = Vector2(1038.0, 912.0)

	# Spacious residential villas / cottages with clear yards
	_spawn_prop(sp_hou, Vector2(835.0, 740.0), 118.0, false, 105.0, true)
	_spawn_prop(sp_hou, Vector2(925.0, 895.0), 122.0, true, 108.0, true)
	_spawn_prop(sp_hou, Vector2(1290.0, 1045.0), 116.0, false, 102.0, true)

	# Working wheat farmsteads framed cleanly on the western meadow inside view
	_spawn_prop("farmstead_wheat", Vector2(705.0, 665.0), 138.0, false, 140.0, true)
	_spawn_prop("farmstead_wheat", Vector2(765.0, 840.0), 138.0, true, 140.0, true)

	# Resource camps tucked naturally near timber & stone hills (no wall overlap!)
	_spawn_prop("lumber_camp", Vector2(1890.0, 780.0), 122.0, false, 118.0, true)
	_spawn_prop("stone_mine", Vector2(1885.0, 435.0), 125.0, false, 125.0, true)

	# Clean flush curtain wall + gatehouse along the NE approach axis (zero gap, zero building overlap!)
	_spawn_prop(sp_gat, Vector2(1595.0, 455.0), 158.0, false, 140.0, true)
	_spawn_prop("roman_wall_seg", Vector2(1476.0, 396.0), 128.0, true, 96.0, true, wall_tint)
	_spawn_prop("roman_wall_seg", Vector2(1714.0, 514.0), 128.0, true, 96.0, true, wall_tint)

	# Natural Mediterranean harbor dock ON shoreline + moored Triremes clearly IN deep turquoise water + animated wakes & gulls!
	_spawn_prop("dock_roman", dock_pt, 138.0, false, 0.0, true)
	var ship_positions := [Vector2(530.0, coast_y.call(530.0) - 135.0), Vector2(400.0, coast_y.call(400.0) - 92.0)]
	for si in range(ship_positions.size()):
		var spos: Vector2 = ship_positions[si]
		_spawn_prop("trireme_moored", spos, 118.0 if si == 0 else 108.0, si == 1, 0.0, false)
		var wk := Sprite2D.new()
		wk.texture = _wake_tex
		wk.position = spos + Vector2(0.0, -8.0)
		wk.scale = Vector2(2.2, 1.45)
		shadow_layer.add_child(wk)
		_wakes.append({"sp": wk, "phase": float(si) * 2.1, "base_sc": Vector2(2.2, 1.45)})
	for gi in range(4):
		var gl := Sprite2D.new()
		gl.texture = _gull_tex
		gl.scale = Vector2(0.95, 0.95)
		vfx_layer.add_child(gl)
		_gulls.append({"sp": gl, "center": Vector2(560.0, 210.0), "rad": 75.0 + float(gi) * 22.0, "ang": float(gi) * 1.6, "spd": 0.55 + float(gi) * 0.08})

	# 6) Garrison squad standing cleanly on OPEN cobblestones (zero units clipping into castle doors!)
	var inf_sp := "unit_musketeer" if age_lvl >= 2 else "unit_legionary"
	var siege_sp := "unit_cannon" if age_lvl >= 2 else "unit_catapult"
	_spawn_unit_2d(inf_sp, Vector2(1175.0, 775.0), 62.0, 0, false)
	_spawn_unit_2d(inf_sp, Vector2(1222.0, 792.0), 62.0, 0, false)
	_spawn_unit_2d(inf_sp, Vector2(1268.0, 810.0), 62.0, 0, false)
	_spawn_unit_2d("unit_cavalry", Vector2(1328.0, 752.0), 82.0, 0, true)
	_spawn_unit_2d(siege_sp, Vector2(1140.0, 845.0), 76.0, 0, false)
	_spawn_unit_2d("unit_citizen", Vector2(960.0, 775.0), 56.0, 0, false)
	_spawn_unit_2d("unit_citizen", Vector2(760.0, 855.0), 56.0, 0, true)

	# 7) Clustered natural wooded groves framing the city (with dappled forest floor shade!)
	var groves := [
		Vector2(420.0, 620.0), Vector2(465.0, 675.0), Vector2(365.0, 695.0), Vector2(510.0, 585.0),
		Vector2(1890.0, 620.0), Vector2(1980.0, 690.0), Vector2(2040.0, 790.0), Vector2(1960.0, 880.0),
		Vector2(1745.0, 965.0), Vector2(1840.0, 1020.0), Vector2(1655.0, 1080.0),
		Vector2(1015.0, 420.0), Vector2(1095.0, 385.0), Vector2(1170.0, 355.0),
		Vector2(560.0, 1140.0), Vector2(660.0, 1190.0), Vector2(475.0, 1185.0),
	]
	for i in range(groves.size()):
		var gp: Vector2 = groves[i]
		_paint_shade_blob(shade, gp + Vector2(20.0, 8.0), 96.0, 48.0, 0.42)
		var tn := "pine_single" if (i % 3 == 0) else ("olive_tree" if (i % 3 == 1) else "tree")
		var th := 135.0 if tn == "pine_single" else (112.0 if tn == "olive_tree" else 128.0)
		_spawn_prop(tn, gp, th, (i & 1) == 1, 72.0, true)
	# Iconic Tuscan cypress accents tucked cleanly beside walls & villa gardens
	for cp in [Vector2(1005.0, 600.0), Vector2(1485.0, 540.0), Vector2(1755.0, 645.0), Vector2(760.0, 715.0), Vector2(1210.0, 1030.0)]:
		_spawn_prop("cypress_pair", cp, 124.0, false, 36.0, true)
	# Low scrub bushes & limestone boulders near outer edges & shoreline
	for bp in [Vector2(1855.0, 515.0), Vector2(1720.0, 420.0), Vector2(360.0, 510.0), Vector2(890.0, 365.0)]:
		_spawn_prop("rock_outcrop", bp, 66.0, bp.x > 1200.0, 58.0, true)

func _build_clash_scene(splat: Image, shade: Image, age3: bool) -> void:
	# Wide sunlit meadow valley with a gentle diagonal country road (2:1 iso flow!)
	_paint_segment(splat, Vector2(480.0, 480.0), Vector2(2040.0, 960.0), 82.0, 1, 0.78)
	# Framing forest groves + limestone boulders VISIBLE inside the top/side viewport corners (zero foreground bush!)
	var groves := [
		Vector2(760.0, 430.0), Vector2(860.0, 405.0), Vector2(960.0, 445.0),
		Vector2(1610.0, 415.0), Vector2(1725.0, 440.0), Vector2(1815.0, 405.0),
		Vector2(730.0, 905.0), Vector2(1800.0, 935.0),
	]
	for i in range(groves.size()):
		var gp: Vector2 = groves[i]
		_paint_shade_blob(shade, gp + Vector2(22.0, 8.0), 104.0, 50.0, 0.44)
		var tn := "olive_tree" if (i % 3 == 0) else ("pine_single" if (i % 3 == 1) else "tree")
		_spawn_prop(tn, gp, 128.0 if tn != "pine_single" else 138.0, (i & 1) == 1, 74.0, true)
	_spawn_prop("rock_outcrop", Vector2(1285.0, 430.0), 62.0, false, 56.0, true)
	_spawn_prop("cypress_pair", Vector2(1070.0, 435.0), 116.0, false, 36.0, true)

	# Organic angled battle line (NOT mirror-image columns!)
	var red_inf := "unit_musketeer_atk" if age3 else "unit_legionary_atk"
	var blu_inf := "unit_musketeer_atk_blue" if age3 else "unit_legionary_atk_blue"
	var red_rng := "unit_musketeer" if age3 else "unit_archer_atk"
	var blu_rng := "unit_musketeer_blue" if age3 else "unit_archer_atk_blue"
	var red_siege := "unit_cannon" if age3 else "unit_catapult_fire"
	var blu_siege := "unit_cannon_blue" if age3 else "unit_catapult"

	var red_front := [Vector2(1155.0, 625.0), Vector2(1205.0, 672.0), Vector2(1180.0, 725.0), Vector2(1235.0, 770.0), Vector2(1145.0, 815.0)]
	var blu_front := [Vector2(1265.0, 612.0), Vector2(1308.0, 668.0), Vector2(1292.0, 722.0), Vector2(1340.0, 765.0), Vector2(1260.0, 818.0)]
	var inf_h := 78.0 if age3 else 72.0
	for p in red_front:
		_spawn_unit_2d(red_inf, p, inf_h, 0, false, 2)
	for p in blu_front:
		_spawn_unit_2d(blu_inf, p, inf_h, 1, true, 2)
	for p in [Vector2(985.0, 605.0), Vector2(1015.0, 695.0), Vector2(970.0, 785.0)]:
		_spawn_unit_2d(red_rng, p, 74.0 if age3 else 68.0, 0, false, 2)
	for p in [Vector2(1495.0, 610.0), Vector2(1465.0, 700.0), Vector2(1515.0, 785.0)]:
		_spawn_unit_2d(blu_rng, p, 74.0 if age3 else 68.0, 1, true, 2)

	# Cavalry sweeping around the flanks
	_spawn_unit_2d("unit_cavalry_gallop", Vector2(1135.0, 560.0), 96.0, 0, false, 1)
	_spawn_unit_2d("unit_cavalry_atk", Vector2(1245.0, 855.0), 96.0, 0, false, 2)
	_spawn_unit_2d("unit_cavalry_gallop_blue", Vector2(1380.0, 565.0), 96.0, 1, true, 1)
	_spawn_unit_2d("unit_cavalry_atk_blue", Vector2(1370.0, 860.0), 96.0, 1, true, 2)

	# Siege engines anchored behind support lines
	_spawn_unit_2d(red_siege, Vector2(855.0, 665.0), 116.0 if age3 else 102.0, 0, false, 2)
	_spawn_unit_2d(blu_siege, Vector2(1645.0, 735.0), 116.0 if age3 else 102.0, 1, true, 2)

	if age3:
		# Gunpowder muzzle flashes + billowing smoke plumes (NO melee crescent slashes on Musketeers!)
		for mp in [Vector2(1196.0, 594.0), Vector2(1246.0, 640.0), Vector2(1222.0, 694.0), Vector2(1265.0, 582.0), Vector2(1250.0, 690.0), Vector2(905.0, 634.0), Vector2(1595.0, 704.0)]:
			_emit_puff(mp, Vector2(18.0 if mp.x < 1260.0 else -18.0, -14.0), 0.72 if mp.x > 950.0 and mp.x < 1550.0 else 1.25, true)
		_emit_puff(Vector2(912.0, 630.0), Vector2(26.0, -16.0), 1.45, true)
		_emit_puff(Vector2(1588.0, 700.0), Vector2(-26.0, -16.0), 1.45, true)
	else:
		# Crisp tapered crescent slashes strictly at melee contact zone
		for sp_pos in [Vector2(1210.0, 620.0), Vector2(1258.0, 695.0), Vector2(1285.0, 745.0), Vector2(1308.0, 845.0)]:
			var sl := Sprite2D.new()
			sl.texture = _slash_tex
			sl.position = sp_pos
			sl.scale = Vector2(0.76, 0.76)
			sl.rotation = -0.35 if sp_pos.y < 710.0 else 0.35
			vfx_layer.add_child(sl)
			_slashes.append({"sp": sl, "t": randf() * 0.4})

func _emit_puff(pos: Vector2, vel: Vector2, sc: float, with_flash: bool = false) -> void:
	var sp := Sprite2D.new()
	sp.texture = _smoke_tex
	sp.position = pos
	sp.scale = Vector2.ONE * sc * 0.55
	sp.modulate = Color(0.95, 0.94, 0.90, 0.78)
	vfx_layer.add_child(sp)
	_puffs.append({"sp": sp, "vel": vel, "life": 1.35 if not with_flash else 0.85, "max_life": 1.35 if not with_flash else 0.85, "base_sc": sc})
	if with_flash:
		var fl := Sprite2D.new()
		fl.texture = _flash_tex
		fl.position = pos
		fl.scale = Vector2.ONE * sc * 0.95
		vfx_layer.add_child(fl)
		_puffs.append({"sp": fl, "vel": Vector2.ZERO, "life": 0.16, "max_life": 0.16, "base_sc": sc * 1.15})

func _emit_ping(pos: Vector2, col: Color) -> void:
	var sp := Sprite2D.new()
	sp.texture = _ring_ping_tex
	sp.position = pos
	sp.modulate = col
	sp.scale = Vector2(0.35, 0.35)
	shadow_layer.add_child(sp)
	_pings.append({"sp": sp, "t": 0.0})

func _build_playable_world(splat: Image, shade: Image) -> void:
	# Sample REAL SimWorld heightfield into painted 2D iso splat (real coastlines, beaches, sunlit meadow!)
	for x in range(SPLAT_W):
		for y in range(SPLAT_H):
			var sp_xy := Vector2(float(x) * WORLD_W / float(SPLAT_W), float(y) * WORLD_H / float(SPLAT_H))
			var sw := _iso_to_sim(sp_xy)
			if sw.x < 8.0 or sw.x > 4088.0 or sw.y < 8.0 or sw.y > 4088.0:
				continue
			var hy := sim.sample_height(sw.x, sw.y)
			var c := Color(0.0, 0.0, 0.0, 0.0)
			if hy < 1.8:
				c.b = clampf((1.8 - hy) / 1.8, 0.0, 1.0)
			if hy < 0.0:
				c.a = clampf(-hy / 7.5, 0.0, 1.0)
			splat.set_pixel(x, y, c)
	# Crisp Roman Forum flagstone plaza centered on Player 0's real start position
	_paint_iso_diamond(splat, ISO_ORIGIN, 310.0, 158.0, 0, 1.0, 5.0)
	_paint_segment(splat, ISO_ORIGIN, _sim_to_iso(_plaza_sim.x + 28.0, _plaza_sim.y), 46.0, 1, 0.90)
	_paint_segment(splat, ISO_ORIGIN, _sim_to_iso(_plaza_sim.x - 24.0, _plaza_sim.y - 12.0), 42.0, 1, 0.85)
	_paint_segment(splat, ISO_ORIGIN, _sim_to_iso(_plaza_sim.x + 42.0, _plaza_sim.y + 18.0), 44.0, 1, 0.78)
	# Framed painted Mediterranean woodland groves around the outer town meadow
	var bpos := sim.get_buildings_packed()
	for i in range(42):
		var ang := float(i) * 2.39996
		var rad := 340.0 + fmod(float(i * 97), 410.0)
		var gp := ISO_ORIGIN + Vector2(cos(ang) * rad * 1.45, sin(ang) * rad * 0.78)
		if gp.x < 120.0 or gp.x > WORLD_W - 120.0 or gp.y < 120.0 or gp.y > WORLD_H - 120.0:
			continue
		var sw := _iso_to_sim(gp)
		if sw.x < 16.0 or sw.x > 4080.0 or sw.y < 16.0 or sw.y > 4080.0:
			continue
		if sim.sample_height(sw.x, sw.y) < 1.2:
			continue
		var too_close := false
		for bi in range(bpos.size() / 8):
			if Vector2(bpos[bi * 8], bpos[bi * 8 + 2]).distance_to(sw) < 18.0:
				too_close = true
				break
		if too_close: continue
		_paint_shade_blob(shade, gp + Vector2(20.0, 8.0), 92.0, 46.0, 0.40)
		var tn := "pine_single" if (i % 3 == 0) else ("olive_tree" if (i % 3 == 1) else "tree")
		_spawn_prop(tn, gp, 128.0 if tn != "pine_single" else 136.0, (i & 1) == 1, 68.0, true)

func _building_sprite_info(type_id: int, age_lvl: int) -> Dictionary:
	var sname := "house"
	var h := 118.0
	var ao := 105.0
	match type_id:
		0: sname = "age3_citadel" if age_lvl >= 2 else ("medieval_citadel" if age_lvl == 1 else "citadel"); h = 235.0; ao = 220.0
		1, 15: sname = "farmstead_wheat"; h = 136.0; ao = 135.0
		2, 16: sname = "lumber_camp"; h = 122.0; ao = 115.0
		3, 17: sname = "stone_mine"; h = 126.0; ao = 120.0
		4: sname = "age3_house" if age_lvl >= 2 else ("medieval_house" if age_lvl == 1 else "house"); h = 118.0; ao = 105.0
		5: sname = "market"; h = 142.0; ao = 140.0
		6, 18: sname = "temple_roman"; h = 178.0; ao = 160.0
		7: sname = "age3_barracks" if age_lvl >= 2 else ("medieval_barracks" if age_lvl == 1 else "barracks"); h = 178.0; ao = 172.0
		8: sname = "blacksmith"; h = 138.0; ao = 126.0
		10: sname = "age3_tower" if age_lvl >= 2 else "tower"; h = 198.0; ao = 95.0
		12, 13: sname = "age3_citadel" if age_lvl >= 2 else ("medieval_citadel" if age_lvl == 1 else "citadel"); h = 220.0; ao = 210.0
		14: sname = "dock_roman"; h = 136.0; ao = 0.0
	return {"name": sname, "h": h, "ao": ao}

func _sync_sim_buildings() -> void:
	var bp := sim.get_buildings_packed()
	var seen := {}
	for bi in range(bp.size() / 8):
		var bo := bi * 8
		var bx: float = bp[bo]; var bz: float = bp[bo + 2]
		var type_id := int(bp[bo + 3]); var owner_id := int(bp[bo + 4])
		var hp := clampf(bp[bo + 5], 0.0, 1.0)
		var completed := int(bp[bo + 6]); var prog := clampf(bp[bo + 7], 0.0, 1.0)
		var key := "%d_%d_%d_%d" % [type_id, owner_id, int(round(bx)), int(round(bz))]
		seen[key] = true
		var fp := _sim_to_iso(bx, bz)
		if not _bldg_nodes.has(key):
			var info := _building_sprite_info(type_id, _last_age if owner_id == 0 else 0)
			var sp := _spawn_prop(info["name"], fp, info["h"], false, info["ao"], type_id != 14)
			_bldg_nodes[key] = {"sp": sp, "type": type_id, "owner": owner_id, "h": info["h"], "age": _last_age, "pos": fp}
		var e: Dictionary = _bldg_nodes[key]
		var sp2: Sprite2D = e["sp"]
		if sp2 != null:
			var sc := float(e["h"]) / maxf(float(sp2.texture.get_height()), 1.0)
			var age_s := 1.0 if completed != 0 else lerpf(0.35, 1.0, prog)
			sp2.scale = Vector2(sc, sc * age_s)
			if owner_id == 0 and int(e["age"]) < _last_age:
				var info2 := _building_sprite_info(type_id, _last_age)
				var nt := _load_sprite(info2["name"])
				if nt != null:
					sp2.texture = nt
					sp2.offset = Vector2(-float(nt.get_width()) * 0.5, -float(nt.get_height()) * 0.88)
					e["h"] = info2["h"]
				e["age"] = _last_age
			sp2.visible = true if owner_id == 0 else (_fow_at(bx, bz) >= 1)
			if type_id == 8 and owner_id == 0:
				_chimney_pos = fp + Vector2(-28.0, -96.0)
	for k in _bldg_nodes.keys():
		if not seen.has(k):
			var s_del: Sprite2D = _bldg_nodes[k]["sp"]
			if s_del != null: s_del.queue_free()
			_bldg_nodes.erase(k)

func _fow_at(wx: float, wz: float) -> int:
	if _fow_bytes.size() != FOW_DIM * FOW_DIM: return 2
	var fx := clampi(int(wx * float(FOW_DIM) / 4096.0), 0, FOW_DIM - 1)
	var fz := clampi(int(wz * float(FOW_DIM) / 4096.0), 0, FOW_DIM - 1)
	return _fow_bytes[fz * FOW_DIM + fx]

func _sync_sim_units(delta: float) -> void:
	var packed := sim.get_entities_packed()
	var handles := sim.get_entity_handles()
	var seen := {}
	for i in range(handles.size()):
		var h: int = handles[i]
		seen[h] = true
		var off := i * 10
		var wx: float = packed[off]; var wz: float = packed[off + 2]
		var yaw: float = packed[off + 3]; var hp := clampf(packed[off + 4], 0.0, 1.0)
		var arch := int(packed[off + 5]); var owner_id := int(packed[off + 6]); var clip := int(packed[off + 7])
		var fp := _sim_to_iso(wx, wz)
		if not _unit_nodes.has(h):
			var base_n := "unit_legionary"; var uh := 64.0
			if arch == 1: base_n = "unit_cavalry"; uh = 88.0
			elif arch == 2: base_n = "unit_cannon" if _last_age >= 2 else "unit_catapult"; uh = 96.0
			elif arch == 3 or arch == 13: base_n = "unit_musketeer" if _last_age >= 2 else "unit_archer"; uh = 64.0
			elif arch == 8: base_n = "unit_citizen"; uh = 58.0
			elif arch == 10: base_n = "unit_legionary"; uh = 76.0
			var tex_n := base_n + ("_blue" if owner_id == 1 else "")
			var ring := Sprite2D.new()
			ring.texture = _ring_blue_tex if owner_id == 1 else _ring_red_tex
			shadow_layer.add_child(ring)
			var sel := Sprite2D.new()
			sel.texture = _ring_sel_tex
			sel.visible = false
			shadow_layer.add_child(sel)
			var sp := Sprite2D.new()
			var t := _load_sprite(tex_n)
			sp.texture = t; sp.centered = false
			if t != null: sp.offset = Vector2(-float(t.get_width()) * 0.5, -float(t.get_height()) * 0.88)
			ysort_layer.add_child(sp)
			var sh := Sprite2D.new()
			sh.texture = t; sh.centered = false
			if t != null: sh.offset = Vector2(-float(t.get_width()) * 0.5, -float(t.get_height()) * 0.88)
			sh.modulate = Color(0.03, 0.06, 0.11, 0.30)
			shadow_layer.add_child(sh)
			var hp_bg := Sprite2D.new(); hp_bg.texture = _hp_bg_tex; hp_bg.scale = Vector2(36.0, 5.0); hp_bg.visible = false; vfx_layer.add_child(hp_bg)
			var hp_fl := Sprite2D.new(); hp_fl.texture = _hp_fill_tex; hp_fl.scale = Vector2(34.0, 3.0); hp_fl.visible = false; hp_fl.modulate = Color(0.86, 0.24, 0.20) if owner_id == 0 else Color(0.28, 0.54, 0.88); vfx_layer.add_child(hp_fl)
			_unit_nodes[h] = {"sp": sp, "sh": sh, "ring": ring, "sel": sel, "hp_bg": hp_bg, "hp_fl": hp_fl, "base": base_n, "owner": owner_id, "arch": arch, "uh": uh, "pos": fp, "prev_hp": hp, "flash": 0.0}
		var e: Dictionary = _unit_nodes[h]
		var vis := (owner_id == 0) or (_fow_at(wx, wz) >= 2)
		var sp: Sprite2D = e["sp"]; var sh: Sprite2D = e["sh"]; var ring: Sprite2D = e["ring"]; var sel: Sprite2D = e["sel"]
		sp.visible = vis; sh.visible = vis; ring.visible = vis
		sel.visible = vis and _selected.has(h)
		if not vis: continue
		var bob := absf(sin(elapsed * 7.5 + float(h))) * 3.8 if clip == 1 else (absf(sin(elapsed * 9.0 + float(h))) * 2.5 if clip == 2 else 0.0)
		var flip := sin(yaw) < 0.0
		var sc := float(e["uh"]) / maxf(float(sp.texture.get_height()), 1.0)
		sp.position = fp + Vector2(0.0, -bob); sp.scale = Vector2(sc, sc); sp.flip_h = flip
		sh.flip_h = flip
		sh.transform = Transform2D(Vector2(sc * 0.96, sc * 0.06), Vector2(-sc * 0.62, sc * 0.34), fp + Vector2(2.0, -2.0))
		var rsc := 0.84 if (arch == 1 or arch == 2) else 0.56
		ring.position = fp + Vector2(0.0, -1.0); ring.scale = Vector2(rsc, rsc)
		sel.position = fp + Vector2(0.0, -1.0); sel.scale = Vector2(rsc * 1.18, rsc * 1.18)
		e["pos"] = fp
		if hp < float(e["prev_hp"]) - 0.004:
			e["flash"] = 0.14
			_emit_puff(fp + Vector2(0.0, -26.0), Vector2(randf_range(-10, 10), -18.0), 0.38, false)
			_sfx.play_world("clang", Vector3(wx, 0.0, wz), 90)
		e["prev_hp"] = hp
		var ft: float = maxf(0.0, float(e["flash"]) - delta)
		e["flash"] = ft
		sp.modulate = Color(1.8, 1.6, 1.3) if ft > 0.0 else Color.WHITE
		var hb: Sprite2D = e["hp_bg"]; var hf: Sprite2D = e["hp_fl"]
		var show_hp := hp < 0.985 and hp > 0.001
		hb.visible = show_hp; hf.visible = show_hp
		if show_hp:
			hb.position = fp + Vector2(0.0, -float(e["uh"]) - 8.0)
			hf.scale = Vector2(34.0 * hp, 3.0)
			hf.position = hb.position + Vector2(-17.0 * (1.0 - hp), 0.0)
	for h in _unit_nodes.keys():
		if not seen.has(h):
			var d: Dictionary = _unit_nodes[h]
			for k in ["sh", "ring", "sel", "hp_bg", "hp_fl"]:
				(d[k] as Sprite2D).queue_free()
			_dying_2d.append({"sp": d["sp"], "t": 0.0, "dir": -1.0 if (d["sp"] as Sprite2D).flip_h else 1.0})
			_unit_nodes.erase(h); _selected.erase(h)

func _on_train_req(arch_id: int) -> void:
	if sim == null: return
	var msg := sim.try_issue_train(0, arch_id)
	hud.show_toast("Training!" if msg == "OK" else msg, msg != "OK")
	_sfx.play_ui("click" if msg == "OK" else "error")

func _on_build_req(type_id: int) -> void:
	_build_ghost_type = type_id
	hud.show_toast("Click meadow to place building", false)

func _on_advance_age() -> void:
	if sim == null: return
	var msg := sim.try_issue_advance_age(0)
	hud.show_toast("Advancing Age!" if msg == "OK" else msg, msg != "OK")

func _on_research_tech(tech_bit: int) -> void:
	if sim == null: return
	var msg := sim.try_issue_research_tech(0, tech_bit)
	hud.show_toast("Researching!" if msg == "OK" else msg, msg != "OK")

func _on_minimap_click(wx: float, wz: float) -> void:
	_cam_target = _sim_to_iso(wx, wz)

func _on_stop_req() -> void:
	if sim == null or _selected.is_empty(): return
	var arr := PackedInt64Array()
	for h in _selected.keys(): arr.append(int(h))
	sim.issue_stop(arr)

func _unhandled_input(event: InputEvent) -> void:
	if event is InputEventMouseButton:
		var mb := event as InputEventMouseButton
		if mb.pressed and mb.button_index == MOUSE_BUTTON_WHEEL_UP:
			_cam_zoom = clampf(_cam_zoom * 1.12, 0.55, 2.2)
		elif mb.pressed and mb.button_index == MOUSE_BUTTON_WHEEL_DOWN:
			_cam_zoom = clampf(_cam_zoom / 1.12, 0.55, 2.2)
		elif playable_mode and mb.button_index == MOUSE_BUTTON_LEFT:
			var wp := get_global_mouse_position()
			if mb.pressed:
				if _build_ghost_type >= 0:
					var sw := _iso_to_sim(wp)
					var msg := sim.try_issue_build(0, _build_ghost_type, sw.x, sw.y)
					hud.show_toast("Placed!" if msg == "OK" else msg, msg != "OK")
					_build_ghost_type = -1
					return
				_box_start = mb.position; _box_curr = mb.position; _box_dragging = true
			else:
				_box_dragging = false
				if _box_overlay != null: _box_overlay.visible = false
				_select_by_screen_box(_box_start, mb.position)
		elif playable_mode and mb.pressed and mb.button_index == MOUSE_BUTTON_RIGHT:
			var wp := get_global_mouse_position()
			if _selected.is_empty(): return
			var arr := PackedInt64Array()
			for h in _selected.keys(): arr.append(int(h))
			# Check enemy target hit
			var enemy_h := -1
			for h in _unit_nodes.keys():
				var e: Dictionary = _unit_nodes[h]
				if int(e["owner"]) != 0 and (e["pos"] as Vector2).distance_to(wp) < 34.0:
					enemy_h = int(h); break
			if enemy_h >= 0:
				sim.issue_attack_target(arr, enemy_h)
				_emit_ping(_unit_nodes[enemy_h]["pos"], Color(0.96, 0.34, 0.24, 0.95))
			else:
				var sw := _iso_to_sim(wp)
				sim.issue_move(arr, sw.x, sw.y, false)
				_emit_ping(wp, Color(0.46, 0.96, 0.56, 0.92))
			_sfx.play_ui("order")
	elif event is InputEventMouseMotion and _box_dragging and _box_overlay != null:
		_box_curr = (event as InputEventMouseMotion).position
		var r := Rect2(_box_start, _box_curr - _box_start).abs()
		_box_overlay.visible = r.size.length() > 6.0
		_box_overlay.position = r.position; _box_overlay.size = r.size

func _select_by_screen_box(p0: Vector2, p1: Vector2) -> void:
	_selected.clear()
	var xform := get_viewport().get_canvas_transform()
	var r := Rect2(p0, p1 - p0).abs()
	if r.size.length() < 8.0:
		var wp := get_global_mouse_position()
		var best_h := -1; var best_d := 38.0
		for h in _unit_nodes.keys():
			var e: Dictionary = _unit_nodes[h]
			if int(e["owner"]) != 0: continue
			var d := (e["pos"] as Vector2).distance_to(wp)
			if d < best_d: best_d = d; best_h = int(h)
		if best_h >= 0: _selected[best_h] = true
	else:
		for h in _unit_nodes.keys():
			var e: Dictionary = _unit_nodes[h]
			if int(e["owner"]) != 0: continue
			var sp_pt := xform * (e["pos"] as Vector2)
			if r.has_point(sp_pt): _selected[int(h)] = true
	if hud != null and sim != null:
		hud.update_selection(_selected, sim.get_entities_packed(), sim.get_entity_handles())

func _process(delta: float) -> void:
	elapsed += delta
	frame_num += 1
	ground_mat.set_shader_parameter("u_time", elapsed)

	if playable_mode and sim != null:
		sim.step(minf(delta, 0.05))
		var cur_res := sim.get_player_resources(0)
		if int(cur_res[8]) > _last_age:
			_last_age = int(cur_res[8])
			ground_mat.set_shader_parameter("u_age_warmth", 1.0 if _last_age >= 2 else 0.0)
			_sfx.play_fanfare()
			hud.show_toast("Reached Age %d!" % (_last_age + 1), false)
		var ct := int(sim.get_tick())
		if ct - _last_fow_tick >= 10:
			_last_fow_tick = ct
			_fow_bytes = sim.get_fow_grid(0, FOW_DIM)
		_sync_sim_buildings()
		_sync_sim_units(delta)
		hud.step_toast(delta)
		hud.update_resources(cur_res, sim.get_player_econ_rates(0), ct)
		hud.update_minimap_entities(sim.get_entities_packed(), sim.get_buildings_packed(), _iso_to_sim(_cam_target), 140.0)

	# Smooth keyboard pan + subtle trauma shake
	var pan := Vector2.ZERO
	if Input.is_key_pressed(KEY_A) or Input.is_key_pressed(KEY_LEFT): pan.x -= 1.0
	if Input.is_key_pressed(KEY_D) or Input.is_key_pressed(KEY_RIGHT): pan.x += 1.0
	if Input.is_key_pressed(KEY_W) or Input.is_key_pressed(KEY_UP): pan.y -= 1.0
	if Input.is_key_pressed(KEY_S) or Input.is_key_pressed(KEY_DOWN): pan.y += 1.0
	_cam_target += pan.normalized() * 520.0 * delta / maxf(_cam_zoom, 0.4)
	_cam_target.x = clampf(_cam_target.x, 300.0, WORLD_W - 300.0)
	_cam_target.y = clampf(_cam_target.y, 180.0, WORLD_H - 180.0)
	_shake = maxf(0.0, _shake - delta * 2.8)
	var shake_off := Vector2(randf_range(-1, 1), randf_range(-1, 1)) * (_shake * 8.0)
	cam.position = cam.position.lerp(_cam_target, clampf(delta * 10.0, 0.0, 1.0)) + shake_off
	cam.zoom = cam.zoom.lerp(Vector2(_cam_zoom, _cam_zoom), clampf(delta * 10.0, 0.0, 1.0))

	# Gentle alive Blacksmith chimney smoke + harbor gulls + ship wakes
	if _chimney_pos != Vector2.ZERO:
		_smoke_timer += delta
		if _smoke_timer > 0.65:
			_smoke_timer = 0.0
			_emit_puff(_chimney_pos, Vector2(14.0, -34.0), 0.78, false)
	for wk in _wakes:
		var t_w := fmod(elapsed * 0.65 + float(wk["phase"]), 1.0)
		var bs: Vector2 = wk["base_sc"]
		var wsp: Sprite2D = wk["sp"]
		wsp.scale = bs * lerpf(0.75, 1.38, t_w)
		wsp.modulate.a = (1.0 - t_w) * 0.62
	for g in _gulls:
		var ga: float = float(g["ang"]) + float(g["spd"]) * delta
		g["ang"] = ga
		var gc: Vector2 = g["center"]
		var gr: float = float(g["rad"])
		var gsp: Sprite2D = g["sp"]
		gsp.position = gc + Vector2(cos(ga) * gr * 1.45, sin(ga) * gr * 0.55)
		gsp.scale.y = 0.65 + 0.35 * sin(elapsed * 8.0 + ga * 3.0)

	# Alive unit animations & VFX pools
	for u in _units:
		var sp: Sprite2D = u["sp"]
		if sp == null: continue
		var ph: float = float(u["phase"])
		var bp: Vector2 = u["base_pos"]
		var pose: int = int(u["pose"])
		if pose == 2: sp.position.y = bp.y - absf(sin(elapsed * 5.8 + ph)) * 3.2
		elif pose == 1: sp.position.y = bp.y - absf(sin(elapsed * 7.2 + ph)) * 4.8
		else: sp.position.y = bp.y - sin(elapsed * 2.2 + ph) * 1.1

	for i in range(_puffs.size() - 1, -1, -1):
		var pf: Dictionary = _puffs[i]
		pf["life"] = float(pf["life"]) - delta
		var psp: Sprite2D = pf["sp"]
		if float(pf["life"]) <= 0.0:
			psp.queue_free(); _puffs.remove_at(i); continue
		var t_p := 1.0 - float(pf["life"]) / float(pf["max_life"])
		psp.position += (pf["vel"] as Vector2) * delta
		psp.scale = Vector2.ONE * float(pf["base_sc"]) * lerpf(0.60, 1.85, t_p)
		psp.modulate.a = (1.0 - t_p) * 0.72

	for i in range(_pings.size() - 1, -1, -1):
		var pg: Dictionary = _pings[i]
		var pt: float = float(pg["t"]) + delta * 1.9
		var pgsp: Sprite2D = pg["sp"]
		if pt >= 1.0:
			pgsp.queue_free(); _pings.remove_at(i); continue
		pg["t"] = pt
		pgsp.scale = Vector2.ONE * lerpf(0.45, 1.55, pt)
		pgsp.modulate.a = (1.0 - pt) * 0.90

	for i in range(_dying_2d.size() - 1, -1, -1):
		var dy: Dictionary = _dying_2d[i]
		var dt: float = float(dy["t"]) + delta * 1.4
		var dsp: Sprite2D = dy["sp"]
		if dt >= 1.0:
			dsp.queue_free(); _dying_2d.remove_at(i); continue
		dy["t"] = dt
		dsp.rotation = float(dy["dir"]) * 1.35 * dt
		dsp.modulate.a = 1.0 - dt

	for s in _slashes:
		var sp: Sprite2D = s["sp"]
		var t: float = float(s["t"]) + delta * 3.0
		if t > 1.0: t = 0.0
		s["t"] = t
		sp.modulate.a = (1.0 - t) * 0.85
		sp.scale = Vector2.ONE * lerpf(0.75, 1.18, t)

	if not shot_path.is_empty() and frame_num >= 18:
		var img := get_viewport().get_texture().get_image()
		var save_err := img.save_png(shot_path)
		var fps := int(round(1000.0 * float(maxi(frame_num - 4, 1)) / float(maxi(Time.get_ticks_msec() - start_msec, 1))))
		print("SAVED_ISO2D_SHOT=%s (%dx%d) err=%d avg_fps=%d" % [shot_path, img.get_width(), img.get_height(), save_err, fps])
		get_tree().quit(0 if save_err == OK else 1)
