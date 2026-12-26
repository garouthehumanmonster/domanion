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

var scene_mode := "city"
var shot_path := ""
var verify_mode := false
var frame_num := 0
var elapsed := 0.0
var start_msec := 0

var _tex_cache: Dictionary = {}
var _units: Array[Dictionary] = []
var _slashes: Array[Dictionary] = []
var _ao_tex: ImageTexture
var _ring_red_tex: ImageTexture
var _ring_blue_tex: ImageTexture
var _slash_tex: ImageTexture
var _spark_tex: ImageTexture

var _cam_target := Vector2(1280.0, 720.0)
var _cam_zoom := 1.0
var _pan_vel := Vector2.ZERO

func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	verify_mode = args.has("--verify")
	for ai in range(args.size() - 1):
		if args[ai] == "--shot":
			shot_path = args[ai + 1]
		elif args[ai] == "--scene":
			scene_mode = args[ai + 1]

	_build_helper_textures()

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

	cam = Camera2D.new()
	cam.position_smoothing_enabled = false
	cam.enabled = true
	add_child(cam)

	var shade_img := Image.create(SPLAT_W, SPLAT_H, false, Image.FORMAT_RGBA8)
	shade_img.fill(Color(1.0, 1.0, 1.0, 1.0))
	var splat_img := Image.create(SPLAT_W, SPLAT_H, false, Image.FORMAT_RGBA8)
	splat_img.fill(Color(0.0, 0.0, 0.0, 0.0))

	if scene_mode == "clash" or scene_mode == "clash_age3":
		_build_clash_scene(splat_img, shade_img, scene_mode == "clash_age3")
		_cam_target = Vector2(1280.0, 690.0)
		_cam_zoom = 1.02
	elif scene_mode == "coast":
		_build_city_scene(splat_img, shade_img, 0)
		_cam_target = Vector2(960.0, 480.0)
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

	# Wire real deterministic DominionSimBridge (0 src/ edits)
	sim = DominionSimBridge.new()
	var thtr := ProjectSettings.globalize_path("res://../../assets/compiled/theatres/continent_2026.thtr")
	var ok := sim.init_skirmish(2026001, 4, 0, thtr)
	if ok and verify_mode:
		var parity_ok := sim.run_parity_check()
		sim.step_ticks(20)
		print("ISO2D_SMOKE_OK parity=%s tick=%d entities=%d hash=%s" % [
			str(parity_ok), sim.get_tick(), sim.get_entity_count(), sim.get_state_hash_hex()
		])

	# Reuse crisp hammered-bronze RTS HUD
	hud = RtsHud.new()
	add_child(hud)
	if ok:
		var res := sim.get_player_resources(0)
		if scene_mode == "age3" or scene_mode == "clash_age3":
			res[8] = 2
		hud.update_resources(res, sim.get_player_econ_rates(0), int(sim.get_tick()))
		var terr := sim.get_territory_grid(512)
		var fow := sim.get_fow_grid(0, 128)
		var px := Vector2(sim.get_start_x(0), sim.get_start_z(0))
		if terr.size() == 512 * 512:
			hud.bake_minimap(sim, terr, px, 960.0, fow, 128)
		hud.update_minimap_entities(sim.get_entities_packed(), sim.get_buildings_packed(), px, 140.0)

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

	# Subtle crisp elliptical faction rings (NOT thick neon rings)
	_ring_red_tex = _make_ring_tex(Color(0.86, 0.24, 0.18, 0.72))
	_ring_blue_tex = _make_ring_tex(Color(0.24, 0.48, 0.82, 0.72))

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
	_spark_tex = ImageTexture.create_from_image(sp)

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

	# 3) Sunlit packed-ochre country roads connecting EVERY doorway cleanly (reaches dock shoreline!)
	var dock_pt := Vector2(735.0, coast_y.call(735.0) + 18.0)
	_paint_segment(splat, plaza + Vector2(-40.0, -40.0), dock_pt + Vector2(36.0, 32.0), 46.0, 1, 0.95) # Harbor road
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

	# Natural Mediterranean harbor dock ON shoreline + moored Triremes IN deep turquoise water (no cast shadows on water!)
	_spawn_prop("dock_roman", dock_pt, 138.0, false, 0.0, true)
	_spawn_prop("trireme_moored", Vector2(560.0, coast_y.call(560.0) - 96.0), 118.0, false, 0.0, false)
	_spawn_prop("trireme_moored", Vector2(445.0, coast_y.call(445.0) - 48.0), 108.0, true, 0.0, false)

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
	for p in red_front:
		_spawn_unit_2d(red_inf, p, 72.0, 0, false, 2)
	for p in blu_front:
		_spawn_unit_2d(blu_inf, p, 72.0, 1, true, 2)
	for p in [Vector2(985.0, 605.0), Vector2(1015.0, 695.0), Vector2(970.0, 785.0)]:
		_spawn_unit_2d(red_rng, p, 68.0, 0, false, 2)
	for p in [Vector2(1495.0, 610.0), Vector2(1465.0, 700.0), Vector2(1515.0, 785.0)]:
		_spawn_unit_2d(blu_rng, p, 68.0, 1, true, 2)

	# Cavalry sweeping around the flanks
	_spawn_unit_2d("unit_cavalry_gallop", Vector2(1135.0, 560.0), 96.0, 0, false, 1)
	_spawn_unit_2d("unit_cavalry_atk", Vector2(1245.0, 855.0), 96.0, 0, false, 2)
	_spawn_unit_2d("unit_cavalry_gallop_blue", Vector2(1380.0, 565.0), 96.0, 1, true, 1)
	_spawn_unit_2d("unit_cavalry_atk_blue", Vector2(1370.0, 860.0), 96.0, 1, true, 2)

	# Siege engines anchored behind support lines
	_spawn_unit_2d(red_siege, Vector2(855.0, 665.0), 98.0, 0, false, 2)
	_spawn_unit_2d(blu_siege, Vector2(1645.0, 735.0), 98.0, 1, true, 2)

	# Crisp tapered crescent slashes right at the melee contact zone
	for sp_pos in [Vector2(1210.0, 620.0), Vector2(1258.0, 695.0), Vector2(1285.0, 745.0), Vector2(1308.0, 845.0)]:
		var sl := Sprite2D.new()
		sl.texture = _slash_tex
		sl.position = sp_pos
		sl.scale = Vector2(0.76, 0.76)
		sl.rotation = -0.35 if sp_pos.y < 710.0 else 0.35
		vfx_layer.add_child(sl)
		_slashes.append({"sp": sl, "t": randf() * 0.4})

func _unhandled_input(event: InputEvent) -> void:
	if event is InputEventMouseButton:
		var mb := event as InputEventMouseButton
		if mb.pressed and mb.button_index == MOUSE_BUTTON_WHEEL_UP:
			_cam_zoom = clampf(_cam_zoom * 1.12, 0.65, 2.2)
		elif mb.pressed and mb.button_index == MOUSE_BUTTON_WHEEL_DOWN:
			_cam_zoom = clampf(_cam_zoom / 1.12, 0.65, 2.2)

func _process(delta: float) -> void:
	elapsed += delta
	frame_num += 1
	ground_mat.set_shader_parameter("u_time", elapsed)

	# Smooth keyboard pan for live inspection
	var pan := Vector2.ZERO
	if Input.is_key_pressed(KEY_A) or Input.is_key_pressed(KEY_LEFT): pan.x -= 1.0
	if Input.is_key_pressed(KEY_D) or Input.is_key_pressed(KEY_RIGHT): pan.x += 1.0
	if Input.is_key_pressed(KEY_W) or Input.is_key_pressed(KEY_UP): pan.y -= 1.0
	if Input.is_key_pressed(KEY_S) or Input.is_key_pressed(KEY_DOWN): pan.y += 1.0
	_cam_target += pan.normalized() * 480.0 * delta / maxf(_cam_zoom, 0.4)
	_cam_target.x = clampf(_cam_target.x, 300.0, WORLD_W - 300.0)
	_cam_target.y = clampf(_cam_target.y, 180.0, WORLD_H - 180.0)
	cam.position = cam.position.lerp(_cam_target, clampf(delta * 10.0, 0.0, 1.0))
	cam.zoom = cam.zoom.lerp(Vector2(_cam_zoom, _cam_zoom), clampf(delta * 10.0, 0.0, 1.0))

	# Gentle alive breathing / melee lunge animation on 2D units
	for u in _units:
		var sp: Sprite2D = u["sp"]
		if sp == null: continue
		var ph: float = float(u["phase"])
		var bp: Vector2 = u["base_pos"]
		var pose: int = int(u["pose"])
		if pose == 2:
			sp.position.y = bp.y - absf(sin(elapsed * 5.8 + ph)) * 3.5
		elif pose == 1:
			sp.position.y = bp.y - absf(sin(elapsed * 7.2 + ph)) * 5.0
		else:
			sp.position.y = bp.y - sin(elapsed * 2.2 + ph) * 1.1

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
