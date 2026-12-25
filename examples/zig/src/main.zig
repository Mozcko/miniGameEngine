const std = @import("std");
const c = @cImport({
    @cInclude("mge/c/mge_c.h");
});

// A runtime component saved in scenes: its fields are described with mge_component_add_field
const Spin = extern struct {
    speed: f32, // Radians per second
    angle: f32,
};

const scene_path = "zig_scene.json";

const GameState = struct {
    cube: ?*c.mge_mesh = null,
    coin_sound: ?*c.mge_audio_sample = null,
    spin_id: c.mge_component_id = c.MGE_INVALID_COMPONENT_ID,
    spinner: c.mge_entity = c.MGE_NULL_ENTITY,
    headless: bool = false,
    scale: f32 = 1.0, // Driven by a tween (#379)
    pulses: u32 = 0,
};

// Tween callbacks (#379): the engine eases the value and calls back every frame
fn onScale(value: f32, user_data: ?*anyopaque) callconv(.c) void {
    const state: *GameState = @ptrCast(@alignCast(user_data orelse return));
    state.scale = value;
}

fn onPulseDone(user_data: ?*anyopaque) callconv(.c) void {
    const state: *GameState = @ptrCast(@alignCast(user_data orelse return));
    state.pulses += 1;
}

// Space: the cube pops to 1.4x and springs back (OutBack, one yoyo round trip)
fn pulse(app: ?*c.mge_app, state: *GameState) void {
    var desc = std.mem.zeroes(c.mge_tween_desc);
    desc.struct_size = @sizeOf(c.mge_tween_desc);
    desc.from = 1.0;
    desc.to = 1.4;
    desc.duration = 0.15;
    desc.ease = c.MGE_EASE_OUT_BACK;
    desc.plays = 2;
    desc.yoyo = true;
    desc.on_update = onScale;
    desc.on_complete = onPulseDone;
    desc.user_data = state;
    _ = c.mge_tween_play(app, &desc);
}

fn findSpinner(entity: c.mge_entity, components: [*c]?*anyopaque, user_data: ?*anyopaque) callconv(.c) void {
    _ = components;
    const state: *GameState = @ptrCast(@alignCast(user_data orelse return));
    state.spinner = entity;
}

fn spinOf(app: ?*c.mge_app, state: *GameState) ?*Spin {
    const ptr = c.mge_component_get(app, state.spinner, state.spin_id) orelse return null;
    return @ptrCast(@alignCast(ptr));
}

fn saveScene(app: ?*c.mge_app) void {
    if (c.mge_scene_save(app, scene_path) == c.MGE_OK) {
        c.mge_log_info("ZigExample", "Saved " ++ scene_path);
    } else {
        c.mge_log_error("ZigExample", c.mge_last_error());
    }
}

fn onInit(app: ?*c.mge_app, user_data: ?*anyopaque) callconv(.c) bool {
    const state: *GameState = @ptrCast(@alignCast(user_data orelse return false));

    c.mge_log_info("ZigExample", c.mge_version_string());

    // Procedural unit cube
    state.cube = c.mge_mesh_create_cube(app, 1.0);
    if (state.cube == null) {
        return false;
    }

    // Procedural coin sound effect
    state.coin_sound = c.mge_audio_sfx_create_preset(app, c.MGE_SFX_COIN, 0);

    // Spin component: described field by field so mge_scene_save / mge_scene_load include it
    state.spin_id = c.mge_component_register(app, "Spin", @sizeOf(Spin), @alignOf(Spin));
    if (state.spin_id == c.MGE_INVALID_COMPONENT_ID or
        !c.mge_component_add_field(app, state.spin_id, "speed", c.MGE_FIELD_F32, @offsetOf(Spin, "speed")) or
        !c.mge_component_add_field(app, state.spin_id, "angle", c.MGE_FIELD_F32, @offsetOf(Spin, "angle")))
    {
        return false;
    }

    // Load the saved spinner, or create one
    if (c.mge_scene_load(app, scene_path) > 0) {
        var ids = [_]c.mge_component_id{state.spin_id};
        c.mge_component_each(app, &ids, ids.len, findSpinner, state);
    }
    if (spinOf(app, state) != null) {
        c.mge_log_info("ZigExample", "Loaded the spinner from " ++ scene_path);
    } else {
        state.spinner = c.mge_entity_create(app);
        const spin: *Spin = @ptrCast(@alignCast(c.mge_component_add(app, state.spinner, state.spin_id) orelse return false));
        spin.* = .{ .speed = 1.5, .angle = 0.0 };
    }

    // Input actions
    _ = c.mge_input_bind_action(app, "Quit", "Escape");
    _ = c.mge_input_bind_action(app, "Coin", "Space");
    _ = c.mge_input_bind_action(app, "Save", "S");

    // View matrix looking at the origin from (0, 2, 4)
    const view = [16]f32{
        1.0, 0.0,         0.0,         0.0,
        0.0, 0.89442719,  -0.44721360, 0.0,
        0.0, 0.44721360,  0.89442719,  0.0,
        0.0, -0.89442719, -4.47213595, 1.0,
    };

    // Perspective projection with Z in [0, 1]
    const fov_rad: f32 = 1.04719755; // 60 degrees
    const aspect: f32 = 800.0 / 600.0;
    const f: f32 = 1.0 / @tan(fov_rad * 0.5);
    const near_plane: f32 = 0.1;
    const far_plane: f32 = 100.0;

    var proj = [_]f32{0.0} ** 16;
    proj[0] = f / aspect;
    proj[5] = f;
    proj[10] = far_plane / (near_plane - far_plane);
    proj[11] = -1.0;
    proj[14] = (near_plane * far_plane) / (near_plane - far_plane);

    c.mge_renderer_set_camera(app, &view, &proj);
    pulse(app, state); // A first pop on start
    return true;
}

fn onUpdate(app: ?*c.mge_app, dt: f32, user_data: ?*anyopaque) callconv(.c) void {
    const state: *GameState = @ptrCast(@alignCast(user_data orelse return));

    if (c.mge_input_is_action_pressed(app, "Quit")) {
        c.mge_app_request_stop(app);
    }

    if (c.mge_input_is_action_pressed(app, "Coin")) {
        if (state.coin_sound) |sound| {
            _ = c.mge_audio_play(app, sound, 1.0, 0.0);
        }
        pulse(app, state);
    }

    if (c.mge_input_is_action_pressed(app, "Save")) {
        saveScene(app);
    }

    if (spinOf(app, state)) |spin| {
        spin.angle += dt * spin.speed;
    }
    c.mge_sky_advance_time(app, dt * 0.1);
}

fn onRender(app: ?*c.mge_app, user_data: ?*anyopaque) callconv(.c) void {
    const state: *GameState = @ptrCast(@alignCast(user_data orelse return));

    const angle: f32 = if (spinOf(app, state)) |spin| spin.angle else 0.0;
    const k = state.scale;
    const cos_y: f32 = @cos(angle) * k;
    const sin_y: f32 = @sin(angle) * k;
    const model = [16]f32{
        cos_y, 0.0, -sin_y, 0.0,
        0.0,   k,   0.0,    0.0,
        sin_y, 0.0, cos_y,  0.0,
        0.0,   0.0, 0.0,    1.0,
    };

    const color = [4]f32{ 0.95, 0.65, 0.15, 1.0 };
    c.mge_renderer_draw_mesh(app, state.cube, &model, &color);

    const text_color = [4]f32{ 1.0, 1.0, 1.0, 1.0 };
    c.mge_ui_text(app, 20.0, 20.0, "Hello from Zig", 2.0, &text_color);

    const hint_color = [4]f32{ 0.8, 0.8, 0.8, 1.0 };
    c.mge_ui_text(app, 20.0, 60.0, "Space: Coin + pulse | S: Save | Esc: Quit", 1.0, &hint_color);

    var buf: [48]u8 = undefined;
    const pulses = std.fmt.bufPrintZ(&buf, "Pulses: {d}", .{state.pulses}) catch "Pulses: ?";
    c.mge_ui_text(app, 20.0, 80.0, pulses.ptr, 1.0, &hint_color);
}

fn onShutdown(app: ?*c.mge_app, user_data: ?*anyopaque) callconv(.c) void {
    const state: *GameState = @ptrCast(@alignCast(user_data orelse return));

    // Headless runs have no keyboard: save at the end, so the next run loads the spinner
    if (state.headless) {
        saveScene(app);
    }

    if (state.coin_sound) |sound| {
        c.mge_audio_sample_destroy(sound);
        state.coin_sound = null;
    }
    if (state.cube) |cube| {
        c.mge_mesh_destroy(cube);
        state.cube = null;
    }
}

pub fn main() u8 {
    var headless = false;
    if (std.process.argsAlloc(std.heap.c_allocator)) |args| {
        defer std.process.argsFree(std.heap.c_allocator, args);
        for (args[1..]) |arg| {
            if (std.mem.eql(u8, arg, "--headless")) {
                headless = true;
            }
        }
    } else |_| {}

    var config = std.mem.zeroes(c.mge_app_config);
    config.struct_size = @sizeOf(c.mge_app_config);
    config.title = "miniGameEngine - Hello Zig";
    config.width = 800;
    config.height = 600;
    config.headless = headless;
    if (headless) {
        config.max_frames = 60;
        config.modules = c.MGE_MODULE_NONE;
    }

    var state = GameState{ .headless = headless };

    var callbacks = std.mem.zeroes(c.mge_app_callbacks);
    callbacks.struct_size = @sizeOf(c.mge_app_callbacks);
    callbacks.on_init = onInit;
    callbacks.on_update = onUpdate;
    callbacks.on_render = onRender;
    callbacks.on_shutdown = onShutdown;
    callbacks.user_data = &state;

    const rc = c.mge_app_run(&config, &callbacks);
    return if (rc == 0) 0 else 1;
}
