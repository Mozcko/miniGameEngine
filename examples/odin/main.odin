package main

import "core:math"
import "core:os"
import "mge"

// A runtime component saved in scenes: its fields are described with mge.component_add_field
Spin :: struct {
	speed: f32, // Radians per second
	angle: f32,
}

SCENE_PATH :: "odin_scene.json"

// A small maze behind the cube, solved with grid A* (#380): '#' walls, 'S' start, 'G' goal
GRID_W :: 10
GRID_H :: 6
GRID_CELL :: f32(0.32)
GRID := [GRID_H]string{
	"S...#.....",
	"..#.#.##..",
	"..#...#...",
	"..####..#.",
	"......#.#.",
	"####....#G",
}

Game_State :: struct {
	cube:       ^mge.Mesh,
	coin_sound: ^mge.Audio_Sample,
	spin_id:    mge.Component_Id,
	spinner:    mge.Entity,
	headless:   bool,
	path:       [GRID_W * GRID_H][2]i32,
	path_len:   i32,
}

// Finds the maze path once at start-up; the cells are drawn as small cubes every frame
solve_maze :: proc "c" (state: ^Game_State) {
	costs: [GRID_W * GRID_H]f32
	start, goal: [2]i32
	for row, y in GRID {
		for x in 0 ..< GRID_W {
			ch := row[x]
			costs[y * GRID_W + x] = ch == '#' ? 0.0 : 1.0
			switch ch {
			case 'S':
				start = {i32(x), i32(y)}
			case 'G':
				goal = {i32(x), i32(y)}
			}
		}
	}
	options := grid_options_default()
	options.allow_diagonal = false // Walk like a board game piece
	state.path_len = mge.grid_find_path(
		GRID_W,
		GRID_H,
		&costs[0],
		start.x,
		start.y,
		goal.x,
		goal.y,
		&options,
		&state.path[0][0],
		len(state.path),
	)
}

grid_options_default :: proc "c" () -> mge.Grid_Path_Options {
	options := mge.Grid_Path_Options {
		struct_size = size_of(mge.Grid_Path_Options),
	}
	mge.grid_path_options_default(&options)
	return options
}

// World position of a maze cell: the maze stands upright behind the cube like a board, row 0 at the top
cell_position :: proc "c" (x, y: i32) -> [3]f32 {
	return {
		(f32(x) - f32(GRID_W - 1) * 0.5) * GRID_CELL,
		(f32(GRID_H - 1) * 0.5 - f32(y)) * GRID_CELL + 3.4,
		-3.0,
	}
}

draw_cell :: proc "c" (app: ^mge.App, cube: ^mge.Mesh, x, y: i32, size: f32, color: [4]f32) {
	p := cell_position(x, y)
	model := [16]f32{
		size, 0.0,  0.0,  0.0,
		0.0,  size, 0.0,  0.0,
		0.0,  0.0,  size, 0.0,
		p.x,  p.y,  p.z,  1.0,
	}
	color := color
	mge.renderer_draw_mesh(app, cube, &model, &color)
}

find_spinner :: proc "c" (entity: mge.Entity, components: [^]rawptr, user_data: rawptr) {
	(^Game_State)(user_data).spinner = entity
}

spin_of :: proc "c" (app: ^mge.App, state: ^Game_State) -> ^Spin {
	return (^Spin)(mge.component_get(app, state.spinner, state.spin_id))
}

save_scene :: proc "c" (app: ^mge.App) {
	if mge.scene_save(app, SCENE_PATH) == .OK {
		mge.log_info("OdinExample", "Saved " + SCENE_PATH)
	} else {
		mge.log_error("OdinExample", mge.last_error())
	}
}

on_init :: proc "c" (app: ^mge.App, user_data: rawptr) -> bool {
	if user_data == nil {
		return false
	}
	state := (^Game_State)(user_data)

	mge.log_info("OdinExample", mge.version_string())

	// Procedural unit cube
	state.cube = mge.mesh_create_cube(app, 1.0)
	if state.cube == nil {
		return false
	}

	// Procedural coin sound effect
	state.coin_sound = mge.audio_sfx_create_preset(app, .COIN, 0)

	// Spin component: described field by field so scene_save / scene_load include it
	state.spin_id = mge.component_register(app, "Spin", size_of(Spin), align_of(Spin))
	if state.spin_id == mge.INVALID_COMPONENT_ID ||
	   !mge.component_add_field(app, state.spin_id, "speed", .F32, uint(offset_of(Spin, speed))) ||
	   !mge.component_add_field(app, state.spin_id, "angle", .F32, uint(offset_of(Spin, angle))) {
		return false
	}

	// Load the saved spinner, or create one
	state.spinner = mge.NULL_ENTITY
	if mge.scene_load(app, SCENE_PATH) > 0 {
		ids := [1]mge.Component_Id{state.spin_id}
		mge.component_each(app, &ids[0], 1, find_spinner, state)
	}
	if spin_of(app, state) != nil {
		mge.log_info("OdinExample", "Loaded the spinner from " + SCENE_PATH)
	} else {
		state.spinner = mge.entity_create(app)
		spin := (^Spin)(mge.component_add(app, state.spinner, state.spin_id))
		if spin == nil {
			return false
		}
		spin^ = Spin{speed = 1.5, angle = 0.0}
	}

	// Input actions
	mge.input_bind_action(app, "Quit", "Escape")
	mge.input_bind_action(app, "Coin", "Space")
	mge.input_bind_action(app, "Save", "S")

	// View matrix looking at the origin from (0, 2, 4)
	view := [16]f32{
		1.0,  0.0,         0.0,         0.0,
		0.0,  0.89442719, -0.44721360,  0.0,
		0.0,  0.44721360,  0.89442719,  0.0,
		0.0, -0.89442719, -4.47213595,  1.0,
	}

	// Perspective projection with Z in [0, 1]
	fov_rad :: f32(1.04719755) // 60 degrees
	aspect :: f32(800.0 / 600.0)
	f := 1.0 / math.tan_f32(fov_rad * 0.5)
	near_plane :: f32(0.1)
	far_plane :: f32(100.0)

	proj: [16]f32
	proj[0] = f / aspect
	proj[5] = f
	proj[10] = far_plane / (near_plane - far_plane)
	proj[11] = -1.0
	proj[14] = (near_plane * far_plane) / (near_plane - far_plane)

	mge.renderer_set_camera(app, &view, &proj)

	solve_maze(state)
	if state.path_len <= 0 {
		mge.log_error("OdinExample", "The maze has no path")
		return false
	}
	return true
}

on_update :: proc "c" (app: ^mge.App, dt: f32, user_data: rawptr) {
	if user_data == nil {
		return
	}
	state := (^Game_State)(user_data)

	if mge.input_is_action_pressed(app, "Quit") {
		mge.app_request_stop(app)
	}

	if mge.input_is_action_pressed(app, "Coin") {
		if state.coin_sound != nil {
			mge.audio_play(app, state.coin_sound, 1.0, 0.0)
		}
	}

	if mge.input_is_action_pressed(app, "Save") {
		save_scene(app)
	}

	if spin := spin_of(app, state); spin != nil {
		spin.angle += dt * spin.speed
	}
	mge.sky_advance_time(app, dt * 0.1)
}

on_render :: proc "c" (app: ^mge.App, user_data: rawptr) {
	if user_data == nil {
		return
	}
	state := (^Game_State)(user_data)

	angle: f32 = 0.0
	if spin := spin_of(app, state); spin != nil {
		angle = spin.angle
	}
	cos_y := math.cos_f32(angle)
	sin_y := math.sin_f32(angle)
	model := [16]f32{
		cos_y, 0.0, -sin_y, 0.0,
		0.0,   1.0,  0.0,   0.0,
		sin_y, 0.0,  cos_y, 0.0,
		0.0,   0.0,  0.0,   1.0,
	}

	color := [4]f32{0.2, 0.8, 0.5, 1.0}
	mge.renderer_draw_mesh(app, state.cube, &model, &color)

	// The maze: walls, then the A* path from S to G
	for row, y in GRID {
		for x in 0 ..< GRID_W {
			if row[x] == '#' {
				draw_cell(app, state.cube, i32(x), i32(y), GRID_CELL, {0.35, 0.3, 0.45, 1.0})
			}
		}
	}
	for i in 0 ..< int(state.path_len) {
		cell := state.path[i]
		draw_cell(app, state.cube, cell.x, cell.y, GRID_CELL * 0.4, {1.0, 0.8, 0.2, 1.0})
	}

	text_color := [4]f32{1.0, 1.0, 1.0, 1.0}
	mge.ui_text(app, 20.0, 20.0, "Hello from Odin", 2.0, &text_color)

	hint_color := [4]f32{0.8, 0.8, 0.8, 1.0}
	mge.ui_text(app, 20.0, 60.0, "Space: Coin sound | S: Save | Esc: Quit", 1.0, &hint_color)
}

on_shutdown :: proc "c" (app: ^mge.App, user_data: rawptr) {
	if user_data == nil {
		return
	}
	state := (^Game_State)(user_data)

	// Headless runs have no keyboard: save at the end, so the next run loads the spinner
	if state.headless {
		save_scene(app)
	}

	if state.coin_sound != nil {
		mge.audio_sample_destroy(state.coin_sound)
		state.coin_sound = nil
	}
	if state.cube != nil {
		mge.mesh_destroy(state.cube)
		state.cube = nil
	}
}

main :: proc() {
	headless := false
	for arg in os.args[1:] {
		if arg == "--headless" {
			headless = true
		}
	}

	config := mge.App_Config{
		struct_size = size_of(mge.App_Config),
		title       = "miniGameEngine - Hello Odin",
		width       = 800,
		height      = 600,
		headless    = headless,
	}
	if headless {
		config.max_frames = 60
		config.modules = u32(mge.Module_Flag.NONE)
	}

	state := Game_State{
		headless = headless,
	}

	callbacks := mge.App_Callbacks{
		struct_size = size_of(mge.App_Callbacks),
		on_init     = on_init,
		on_update   = on_update,
		on_render   = on_render,
		on_shutdown = on_shutdown,
		user_data   = &state,
	}

	rc := mge.app_run(&config, &callbacks)
	if rc != 0 {
		os.exit(int(rc))
	}
}
