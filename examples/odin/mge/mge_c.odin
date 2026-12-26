package mge

import "core:c"

when ODIN_OS == .Windows {
	foreign import lib "mge_c.lib"
} else {
	foreign import lib "system:mge_c"
}

/* --- Versioning --- */
C_API_VERSION_MAJOR :: 1
C_API_VERSION_MINOR :: 0
C_API_VERSION :: (C_API_VERSION_MAJOR << 16) | C_API_VERSION_MINOR

/* --- Error Codes --- */
Result :: enum c.int {
	OK                     = 0,
	ERROR                  = -1,
	ERROR_INVALID_ARGUMENT = -2,
	ERROR_INVALID_HANDLE   = -3,
	ERROR_NOT_INITIALIZED  = -4,
	ERROR_GPU              = -5,
	ERROR_NOT_FOUND        = -6,
	ERROR_UNSUPPORTED      = -7,
}

/* --- Math Types (POD) --- */
Vec2 :: struct {
	x, y: f32,
}

Vec3 :: struct {
	x, y, z: f32,
}

Vec4 :: struct {
	x, y, z, w: f32,
}

/* --- Opaque Handles --- */
App :: struct {}
Mesh :: struct {}
Texture :: struct {}
Audio_Sample :: struct {}
Block_Registry :: struct {}
Voxel_World :: struct {}

Entity :: u64
NULL_ENTITY :: Entity(0xFFFFFFFFFFFFFFFF)

Component_Id :: u32
INVALID_COMPONENT_ID :: Component_Id(0xFFFFFFFF)

/* Field types for component_add_field (scenes and saves, #208). ENTITY is an Entity (remapped on load). */
Field_Type :: enum c.int {
	BOOL = 0,
	I32,
	U32,
	I64,
	F32,
	F64,
	VEC2, /* [2]f32 */
	VEC3, /* [3]f32 */
	VEC4, /* [4]f32 */
	QUAT, /* [4]f32: x, y, z, w */
	ENTITY,
}

Block_Id :: u16
BLOCK_AIR :: Block_Id(0)

Sound_Instance :: u64

/* --- Application Lifecycle --- */
Module_Flag :: enum u32 {
	NONE     = 0,
	PLATFORM = 1 << 0,
	GPU      = 1 << 1,
	GRAPHICS = 1 << 2,
	AUDIO    = 1 << 3,
	DEFAULT  = (1 << 0) | (1 << 1) | (1 << 2) | (1 << 3),
}

App_Config :: struct {
	struct_size: c.size_t,
	title:       cstring,
	width:       i32,
	height:      i32,
	headless:    bool,
	vsync:       bool,
	tick_rate:   i32,
	max_frames:  i32,
	modules:     u32,
}

App_Callbacks :: struct {
	struct_size:     c.size_t,
	on_init:         proc "c" (app: ^App, user_data: rawptr) -> bool,
	on_fixed_update: proc "c" (app: ^App, dt: f32, user_data: rawptr),
	on_update:       proc "c" (app: ^App, dt: f32, user_data: rawptr),
	on_render:       proc "c" (app: ^App, user_data: rawptr),
	on_shutdown:     proc "c" (app: ^App, user_data: rawptr),
	user_data:       rawptr,
}

/* --- ECS --- */
Transform :: struct {
	position: [3]f32,
	rotation: [4]f32, // xyzw quaternion
	scale:    [3]f32,
}

Camera :: struct {
	fov_y:           f32,
	near_plane:      f32,
	far_plane:       f32,
	is_orthographic: bool,
	ortho_size:      f32,
}

Character_Controller :: struct {
	mode:        i32, // 0 = walk, 1 = fly
	speed:       f32,
	jump_speed:  f32,
	gravity:     f32,
	is_grounded: bool,
}

Rigid_Body :: struct {
	velocity:      [3]f32,
	mass:          f32,
	restitution:   f32,
	gravity_scale: f32,
	use_gravity:   bool,
	is_kinematic:  bool,
}

/* Rigid bodies that rotate (#507) */
Physics_World :: struct {}
Collision_Mesh :: struct {}

Body_Shape :: enum c.int {
	BOX     = 0,
	SPHERE  = 1,
	CAPSULE = 2,
	MESH    = 3,
}

Rigid_Body_Desc :: struct {
	struct_size:      c.size_t,
	shape:            Body_Shape,
	half_extents:     [3]f32,
	radius:           f32,
	height:           f32,
	mesh:             ^Collision_Mesh,
	mass:             f32,
	friction:         f32,
	restitution:      f32,
	gravity_scale:    f32,
	linear_damping:   f32,
	angular_damping:  f32,
	rotates:          bool,
	velocity:         [3]f32,
	angular_velocity: [3]f32,
	grounded:         bool,
	can_sleep:        bool,
	sleeping:         bool, // Only read
}

/* Joints between them (#509) */
Joint :: distinct u32
JOINT_INVALID :: Joint(0xFFFFFFFF)

Joint_Type :: enum c.int {
	FIXED    = 0,
	HINGE    = 1, // Around axis through anchor; limits in radians
	SLIDER   = 2, // Along axis; limits in metres
	BALL     = 3,
	DISTANCE = 4, // Between anchor (on a) and anchor_b (on b); limits in metres, < 0 = as now
	CONE     = 5, // A ball that leans up to cone_angle from axis; the limits are of its twist
}

Body_Raycast_Hit :: struct {
	entity:   Entity, /* NULL_ENTITY = the voxels */
	distance: f32,
	point:    [3]f32,
	normal:   [3]f32,
}

/* Vehicles (#511) */
Vehicle_Drive :: enum c.int {
	REAR  = 0,
	FRONT = 1,
	ALL   = 2,
}

Vehicle_Wheel :: struct {
	struct_size:       c.size_t,
	attach:            [3]f32,
	radius:            f32,
	suspension_length: f32,
	steering:          f32,
	driven:            bool,
	handbrake:         bool,
	grip:              f32,
}

Vehicle_Desc :: struct {
	struct_size:          c.size_t,
	acceleration:         f32,
	top_speed:            f32,
	reverse_speed:        f32,
	braking:              f32,
	coasting:             f32,
	traction_control:     bool,
	anti_lock:            bool,
	auto_hold:            bool,
	max_steer:            f32,
	steer_speed:          f32,
	steer_assist:         bool,
	suspension_frequency: f32,
	suspension_damping:   f32,
	peak_slip:            f32,
	slide_grip:           f32,
	stability:            f32,
	downforce:            f32,
}

Vehicle_State :: struct {
	struct_size:     c.size_t,
	speed:           f32,
	wheel_count:     i32,
	grounded_wheels: i32,
}

Vehicle_Wheel_State :: struct {
	struct_size:    c.size_t,
	position:       [3]f32,
	rotation:       [4]f32,
	grounded:       bool,
	ground:         Entity, /* NULL_ENTITY = voxels, or nothing */
	contact_point:  [3]f32,
	contact_normal: [3]f32,
	length:         f32,
	steer_angle:    f32,
	spin:           f32,
	load:           f32,
	skid:           f32,
}

Chase_Camera :: struct {}

Chase_Config :: struct {
	struct_size:      c.size_t,
	distance:         f32,
	height:           f32,
	look_height:      f32,
	look_ahead:       f32,
	turn_smoothing:   f32,
	height_smoothing: f32,
	follow_velocity:  f32,
	slope:            f32,
	fov:              f32,
	fast_fov:         f32,
	fast_distance:    f32,
	fast_speed:       f32,
	speed_smoothing:  f32,
}

/* Ropes and cloths (#512) */
Soft_Body_Desc :: struct {
	struct_size:   c.size_t,
	radius:        f32,
	mass:          f32,
	friction:      f32,
	gravity_scale: f32,
	damping:       f32,
	drag:          f32,
	stretch:       f32,
	shear:         f32,
	stiffness:     f32,
	can_sleep:     bool,
}

Modifier_Op :: enum c.int {
	ADD       = 0,
	PERCENT   = 1,
	MULTIPLY  = 2,
	OVERRIDE  = 3,
}

Modifier_Id :: distinct u32
INVALID_MODIFIER :: Modifier_Id(0)

Attribute :: struct {
	struct_size: c.size_t,
	name:        cstring,
	base:        f32,
	min:         f32,
	max:         f32,
	max_from:    cstring,
}

Modifier :: struct {
	struct_size: c.size_t,
	attribute:   cstring,
	op:          Modifier_Op,
	value:       f32,
	duration:    f32,
	source:      cstring,
	priority:    i32,
	remaining:   f32,
	id:          Modifier_Id,
}

Attribute_Proc :: #type proc "c" (entity: Entity, attribute: cstring, before, after: f32, user_data: rawptr)

Ability_Check :: enum c.int {
	OK        = 0,
	UNKNOWN   = 1,
	NOT_KNOWN = 2,
	CASTING   = 3,
	COOLDOWN  = 4,
	TAGS      = 5,
	COST      = 6,
	NO_TARGET = 7,
}

Ability_Status :: struct {
	struct_size: c.size_t,
	check:       Ability_Check,
	charges:     i32,
	max_charges: i32,
	recharge:    f32,
	cooldown:    f32,
}

Active_Effect :: struct {
	struct_size: c.size_t,
	id:          u32,
	effect:      cstring,
	source:      Entity,
	stacks:      i32,
	duration:    f32,
	remaining:   f32,
}

Ability_Event_Kind :: enum c.int {
	CAST_STARTED   = 0,
	USED           = 1,
	CAST_CANCELLED = 2,
	EFFECT_STARTED = 3,
	EFFECT_AGAIN   = 4,
	EFFECT_ENDED   = 5,
}

Ability_Event :: struct {
	kind:   Ability_Event_Kind,
	entity: Entity,
	other:  Entity,
	name:   cstring,
	stacks: i32,
	reason: Ability_Check,
}

Ability_Proc :: #type proc "c" (event: ^Ability_Event, user_data: rawptr)

ALL_ITEMS :: max(i32)

Item_Info :: struct {
	struct_size: c.size_t,
	title:       cstring,
	description: cstring,
	max_stack:   i32,
	weight:      f32,
	data:        cstring,
}

Inventory_Slot :: struct {
	struct_size: c.size_t,
	item:        cstring,
	count:       i32,
	instance:    Entity,
	name:        cstring,
	accepts:     cstring,
	equips:      bool,
}

Item_Event_Kind :: enum c.int {
	ADDED      = 0,
	REMOVED    = 1,
	EQUIPPED   = 2,
	UNEQUIPPED = 3,
	USED       = 4,
}

Item_Event :: struct {
	kind:     Item_Event_Kind,
	entity:   Entity,
	item:     cstring,
	count:    i32,
	slot:     i32,
	instance: Entity,
}

Item_Proc :: #type proc "c" (event: ^Item_Event, user_data: rawptr)

Quest_State :: enum c.int {
	INACTIVE = 0,
	ACTIVE   = 1,
	DONE     = 2,
	FAILED   = 3,
	SKIPPED  = 4,
}

Quest_Info :: struct {
	struct_size:     c.size_t,
	title:           cstring,
	description:     cstring,
	data:            cstring,
	state:           Quest_State,
	objective_count: i32,
}

Quest_Objective :: struct {
	struct_size: c.size_t,
	name:        cstring,
	title:       cstring,
	description: cstring,
	data:        cstring,
	state:       Quest_State,
	count:       i32,
	times:       i32,
	left:        f32,
	optional:    bool,
}

Quest_Event_Kind :: enum c.int {
	STARTED  = 0,
	PROGRESS = 1,
	DONE     = 2,
	FAILED   = 3,
	SKIPPED  = 4,
}

Quest_Event :: struct {
	kind:      Quest_Event_Kind,
	quest:     cstring,
	objective: cstring,
	count:     i32,
	times:     i32,
}

Quest_Proc :: #type proc "c" (event: ^Quest_Event, user_data: rawptr)

FOG_WALL :: 3.0e38 /* A height that nobody sees over */

Fog :: struct {}
Selection :: struct {}
Group_Orders :: struct {}

Grid_Mapping :: struct {
	origin_x, origin_z: f32,
	cell_size:          f32,
}

Fog_State :: enum c.int {
	HIDDEN   = 0,
	EXPLORED = 1,
	VISIBLE  = 2,
}

Fog_Viewer :: struct {
	radius:     f32,
	team:       i32,
	eye_height: f32,
}

Selectable :: struct {
	radius:   f32,
	team:     i32,
	kind:     i32,
	priority: i32,
	selected: bool,
}

Screen_View :: struct {
	view_projection: [16]f32,
	width, height:   f32,
}

Select_Mode :: enum c.int {
	REPLACE = 0,
	ADD     = 1,
	TOGGLE  = 2,
}

Nav_Agent :: struct {
	max_speed:  f32,
	max_accel:  f32,
	radius:     f32,
	separation: f32,
	velocity:   [2]f32,
}

Formation :: enum c.int {
	BOX    = 0,
	LINE   = 1,
	COLUMN = 2,
	WEDGE  = 3,
	CIRCLE = 4,
}

Move_Options :: struct {
	struct_size:   c.size_t,
	formation:     Formation,
	spacing:       f32,
	facing:        [2]f32,
	queue:         bool,
	keep_together: bool,
}

Soft_Body_State :: struct {
	struct_size: c.size_t,
	columns:     i32,
	rows:        i32,
	pins:        i32,
	sleeping:    bool,
}

Soft_Mesh_Options :: struct {
	struct_size: c.size_t,
	sides:       i32,
	smoothing:   i32,
	color:       [4]f32,
	uv_scale:    [2]f32,
}

Joint_Desc :: struct {
	struct_size:       c.size_t,
	type:              Joint_Type,
	anchor:            [3]f32, // World space
	axis:              [3]f32,
	anchor_b:          [3]f32,
	min_limit:         f32,
	max_limit:         f32,
	motor:             bool,
	motor_speed:       f32, // rad/s or m/s
	max_motor_force:   f32, // N·m or N
	break_force:       f32, // 0 = unbreakable
	cone_angle:        f32,
	frequency:         f32, // Distance: > 0 makes a spring of it
	damping:           f32,
	collide_connected: bool,
}

System_Phase :: enum c.int {
	FIXED  = 0,
	UPDATE = 1,
	RENDER = 2,
}

/* --- Rendering --- */
Lighting :: struct {
	sun_dir:        [3]f32,
	sun_color:      [3]f32,
	sun_intensity:  f32,
	sky_ambient:    [3]f32,
	ground_ambient: [3]f32,
	fog_color:      [3]f32,
	fog_density:    f32,
}

/* --- Audio --- */
Sfx_Preset :: enum c.int {
	JUMP      = 0,
	COIN      = 1,
	HURT      = 2,
	EXPLOSION = 3,
	POWER_UP  = 4,
	CLICK     = 5,
}

Sfx_Params :: struct {
	wave_type:           i32, // 0: Square, 1: Saw, 2: Sine, 3: Noise, 4: Triangle
	attack_time:         f32,
	sustain_time:        f32,
	sustain_punch:       f32,
	decay_time:          f32,
	start_frequency:     f32,
	min_frequency:       f32,
	slide:               f32,
	delta_slide:         f32,
	square_duty:         f32,
	duty_sweep:          f32,
	vibrato_depth:       f32,
	vibrato_speed:       f32,
	change_amount:       f32,
	change_speed:        f32,
	lp_filter_cutoff:    f32,
	lp_filter_sweep:     f32,
	lp_filter_resonance: f32,
	hp_filter_cutoff:    f32,
	hp_filter_sweep:     f32,
	phaser_offset:       f32,
	phaser_sweep:        f32,
	repeat_speed:        f32,
}

/* --- Voxel & Physics --- */
Block_Desc :: struct {
	name:      cstring,
	is_solid:  bool,
	is_opaque: bool,
	color:     [4]f32,
}

Voxel_Generator_Fn :: proc "c" (x, y, z: i32, user_data: rawptr) -> Block_Id

Voxel_Raycast_Hit :: struct {
	block:    [3]i32,
	normal:   [3]i32,
	distance: f32,
	block_id: Block_Id,
	point:    [3]f32,
}

/* --- 2D rigid bodies (#510) --- */
Physics2D_World :: struct {}

Shape2D :: enum c.int {
	BOX     = 0,
	CIRCLE  = 1,
	CAPSULE = 2,
	POLYGON = 3,
}

Body2D_Desc :: struct {
	struct_size:      c.size_t,
	shape:            Shape2D,
	half_extents:     [2]f32,
	radius:           f32,
	height:           f32,
	corners:          [8][2]f32,
	corner_count:     i32,
	offset:           [2]f32,
	layer:            u32,
	mask:             u32,
	is_trigger:       bool,
	one_way:          bool,
	rotates:          bool,
	mass:             f32, // 0 = only the game moves it
	friction:         f32,
	restitution:      f32,
	gravity_scale:    f32,
	linear_damping:   f32,
	angular_damping:  f32,
	velocity:         [2]f32,
	angular_velocity: f32,
	grounded:         bool, // Only read
	can_sleep:        bool,
	sleeping:         bool, // Only read
}

Tile2D :: enum u8 {
	EMPTY           = 0,
	SOLID           = 1,
	ONE_WAY         = 2,
	SLOPE_UP        = 3,
	SLOPE_DOWN      = 4,
	SLOPE_UP_LOW    = 5,
	SLOPE_UP_HIGH   = 6,
	SLOPE_DOWN_HIGH = 7,
	SLOPE_DOWN_LOW  = 8,
}

Raycast2D_Hit :: struct {
	entity:   Entity, // Null: a tile
	point:    [2]f32,
	normal:   [2]f32,
	distance: f32,
}

Trigger2D_Event :: struct {
	trigger: Entity,
	other:   Entity,
	entered: bool, // false: it left
}

Joint2D_Type :: enum c.int {
	WELD     = 0,
	REVOLUTE = 1,
	DISTANCE = 2,
}

Joint2D_Desc :: struct {
	struct_size:       c.size_t,
	type:              Joint2D_Type,
	anchor:            [2]f32,
	anchor_b:          [2]f32,
	min_limit:         f32,
	max_limit:         f32,
	motor:             bool,
	motor_speed:       f32,
	max_motor_torque:  f32,
	break_force:       f32,
	frequency:         f32,
	damping:           f32,
	collide_connected: bool,
}

/* --- Navigation (#380) --- */
Grid_Path_Options :: struct {
	struct_size:    c.size_t,
	allow_diagonal: bool, // default true
	cut_corners:    bool, // Diagonals need one free orthogonal neighbour instead of two (default false)
	max_expanded:   i32, // default 100000
	uniform_cost:   bool, // Free cells all cost 1: Jump Point Search (default false)
}

Nav_Query_Options :: struct {
	struct_size:       c.size_t,
	max_snap_distance: f32, // default 2
	max_expanded:      i32, // default 65536
	shortcut:          bool, // default true
}

/* A camera of the frame (#528): split screen, minimaps, mirrors. Fill it with view_default. */
View :: struct {
	struct_size: c.size_t,
	target:      ^Texture, // From render_texture_create; nil = the window
	rect:        [4]f32, // x, y, width, height, as fractions from the top left
	view:        [16]f32,
	proj:        [16]f32,
	layers:      u32, // Shows the draws that have one of these bits
	mirrored:    bool,
	sky:         bool,
	shadows:     bool,
}

/* --- Navigation on large maps and in the air (#518) --- */
Grid_Hierarchy :: struct {}
Nav_Volume :: struct {}

Grid_Hierarchy_Options :: struct {
	struct_size:    c.size_t,
	chunk_size:     i32, // Cells along each side of a chunk, 8 to 64 (default 32)
	allow_diagonal: bool, // default true
	cut_corners:    bool, // default false
}

Nav_Volume_Settings :: struct {
	struct_size:  c.size_t,
	origin:       [3]f32, // The corner of the first cell
	cell_size:    f32, // default 1
	agent_radius: f32, // Keeps at least this far away from everything solid
}

@(default_calling_convention = "c", link_prefix = "mge_")
foreign lib {
	/* Versioning & Logging */
	c_api_version :: proc() -> u32 ---
	version_string :: proc() -> cstring ---
	last_error :: proc() -> cstring ---
	log_info :: proc(category, message: cstring) ---
	log_warn :: proc(category, message: cstring) ---
	log_error :: proc(category, message: cstring) ---

	/* Application Lifecycle */
	app_run :: proc(config: ^App_Config, callbacks: ^App_Callbacks) -> c.int ---
	app_request_stop :: proc(app: ^App) ---

	/* Time */
	time_delta :: proc(app: ^App) -> f32 ---
	time_fixed_delta :: proc(app: ^App) -> f32 ---
	time_alpha :: proc(app: ^App) -> f32 ---
	time_elapsed :: proc(app: ^App) -> f64 ---
	time_frame_count :: proc(app: ^App) -> u64 ---
	time_set_scale :: proc(app: ^App, scale: f32) ---

	/* Input */
	input_bind_action :: proc(app: ^App, action, key_name: cstring) -> Result ---
	input_bind_axis :: proc(app: ^App, axis, negative_key, positive_key: cstring) -> Result ---
	input_is_action_pressed :: proc(app: ^App, action: cstring) -> bool ---
	input_is_action_down :: proc(app: ^App, action: cstring) -> bool ---
	input_is_action_released :: proc(app: ^App, action: cstring) -> bool ---
	input_get_axis :: proc(app: ^App, axis: cstring) -> f32 ---
	input_mouse_delta :: proc(app: ^App, dx, dy: ^f32) ---
	input_set_cursor_lock :: proc(app: ^App, locked: bool) ---
	test_inject_key :: proc(app: ^App, key_name: cstring, down: bool) ---

	/* ECS */
	entity_create :: proc(app: ^App) -> Entity ---
	entity_destroy :: proc(app: ^App, entity: Entity) ---
	entity_is_valid :: proc(app: ^App, entity: Entity) -> bool ---

	transform_set :: proc(app: ^App, entity: Entity, transform: ^Transform) -> Result ---
	transform_get :: proc(app: ^App, entity: Entity, out_transform: ^Transform) -> Result ---
	transform_has :: proc(app: ^App, entity: Entity) -> bool ---
	transform_remove :: proc(app: ^App, entity: Entity) ---

	camera_set :: proc(app: ^App, entity: Entity, camera: ^Camera) -> Result ---
	camera_get :: proc(app: ^App, entity: Entity, out_camera: ^Camera) -> Result ---
	camera_has :: proc(app: ^App, entity: Entity) -> bool ---
	camera_remove :: proc(app: ^App, entity: Entity) ---

	character_controller_set :: proc(app: ^App, entity: Entity, controller: ^Character_Controller) -> Result ---
	character_controller_get :: proc(app: ^App, entity: Entity, out_controller: ^Character_Controller) -> Result ---
	character_controller_has :: proc(app: ^App, entity: Entity) -> bool ---
	character_controller_remove :: proc(app: ^App, entity: Entity) ---

	rigid_body_set :: proc(app: ^App, entity: Entity, body: ^Rigid_Body) -> Result ---
	rigid_body_get :: proc(app: ^App, entity: Entity, out_body: ^Rigid_Body) -> Result ---
	rigid_body_has :: proc(app: ^App, entity: Entity) -> bool ---
	rigid_body_remove :: proc(app: ^App, entity: Entity) ---

	component_register :: proc(app: ^App, name: cstring, size, align: c.size_t) -> Component_Id ---
	component_add :: proc(app: ^App, entity: Entity, comp_id: Component_Id) -> rawptr ---
	component_get :: proc(app: ^App, entity: Entity, comp_id: Component_Id) -> rawptr ---
	component_has :: proc(app: ^App, entity: Entity, comp_id: Component_Id) -> bool ---
	component_remove :: proc(app: ^App, entity: Entity, comp_id: Component_Id) ---
	component_each :: proc(app: ^App, comp_ids: [^]Component_Id, comp_count: c.size_t, callback: proc "c" (entity: Entity, components: [^]rawptr, user_data: rawptr), user_data: rawptr) ---
	component_group :: proc(app: ^App, comp_ids: [^]Component_Id, comp_count: c.size_t) -> Result ---

	/* Scenes and saves with runtime components (#208) */
	component_add_field :: proc(app: ^App, comp_id: Component_Id, name: cstring, type: Field_Type, offset: c.size_t) -> bool ---
	scene_save :: proc(app: ^App, path: cstring) -> Result ---
	scene_load :: proc(app: ^App, path: cstring) -> c.int --- /* Entities created, -1 on error */

	system_add :: proc(app: ^App, phase: System_Phase, name: cstring, fn: proc "c" (app: ^App, dt: f32, user_data: rawptr), user_data: rawptr) -> Result ---

	/* Procgen & Meshes */
	mesh_create_cube :: proc(app: ^App, size: f32) -> ^Mesh ---
	mesh_create_sphere :: proc(app: ^App, radius: f32, rings, sectors: c.int) -> ^Mesh ---
	mesh_create_plane :: proc(app: ^App, width, depth: f32) -> ^Mesh ---
	mesh_create_cylinder :: proc(app: ^App, radius, height: f32, sectors: c.int) -> ^Mesh ---
	mesh_upload :: proc(app: ^App, vertices: [^]f32, vertex_count: c.size_t, indices: [^]u32, index_count: c.size_t) -> ^Mesh ---
	mesh_destroy :: proc(mesh: ^Mesh) ---

	/* Rendering */
	renderer_draw_mesh :: proc(app: ^App, mesh: ^Mesh, model: ^[16]f32, color: ^[4]f32) ---
	renderer_set_lighting :: proc(app: ^App, lighting: ^Lighting) ---
	renderer_set_camera :: proc(app: ^App, view: ^[16]f32, proj: ^[16]f32) ---
	sky_set_time_of_day :: proc(app: ^App, hour: f32) ---
	sky_advance_time :: proc(app: ^App, hours: f32) ---

	/* 2D UI & Text */
	ui_rect :: proc(app: ^App, x, y, w, h: f32, color: ^[4]f32) ---
	ui_rect_outline :: proc(app: ^App, x, y, w, h: f32, color: ^[4]f32, thickness: f32) ---
	ui_line :: proc(app: ^App, x0, y0, x1, y1: f32, color: ^[4]f32, thickness: f32) ---
	ui_text :: proc(app: ^App, x, y: f32, text: cstring, scale: f32, color: ^[4]f32) ---
	texture_create_rgba :: proc(app: ^App, width, height: c.int, pixels: [^]u8) -> ^Texture ---
	texture_destroy :: proc(texture: ^Texture) ---
	ui_image :: proc(app: ^App, texture: ^Texture, x, y, w, h: f32, color: ^[4]f32) ---

	/* Views (#528): on_render's draws, once for each one added in it. Without any for the window, the camera of
	 * renderer_set_camera fills it. */
	render_texture_create :: proc(app: ^App, width, height: c.int, mipmaps: bool) -> ^Texture ---
	view_default :: proc(view: ^View) ---
	view_set_split :: proc(view: ^View, count, index: c.int, rows: bool) ---
	view_size :: proc(app: ^App, view: ^View, out_width, out_height: ^i32) ---
	view_set_entity :: proc(app: ^App, view: ^View, camera: Entity) -> Result ---
	view_set_mirror :: proc(view: ^View, eye, center, right, up: ^[3]f32, far_plane: f32) -> bool ---
	/* The GPU culls the recorded draws, for thousands of them */
	renderer_set_gpu_driven :: proc(app: ^App, enabled: bool) -> Result ---
	renderer_add_view :: proc(app: ^App, view: ^View) -> Result ---
	renderer_set_draw_layers :: proc(app: ^App, layers: u32) ---

	/* Audio */
	audio_sfx_create_preset :: proc(app: ^App, preset: Sfx_Preset, seed: u32) -> ^Audio_Sample ---
	audio_sfx_create_custom :: proc(app: ^App, params: ^Sfx_Params) -> ^Audio_Sample ---
	audio_sample_load_wav :: proc(app: ^App, file_path: cstring) -> ^Audio_Sample ---
	audio_sample_destroy :: proc(sample: ^Audio_Sample) ---
	audio_sample_frame_count :: proc(sample: ^Audio_Sample) -> c.size_t ---
	audio_sample_rms :: proc(sample: ^Audio_Sample) -> f32 ---
	audio_play :: proc(app: ^App, sample: ^Audio_Sample, gain, pan: f32) -> Sound_Instance ---
	audio_song_play :: proc(app: ^App, song_name: cstring, fade_seconds: f32) ---
	audio_song_stop :: proc(app: ^App, fade_seconds: f32) ---
	audio_set_master_volume :: proc(app: ^App, volume: f32) ---
	audio_set_sfx_volume :: proc(app: ^App, volume: f32) ---
	audio_set_music_volume :: proc(app: ^App, volume: f32) ---
	audio_set_mute :: proc(app: ^App, mute: bool) ---

	/* Voxel & Physics */
	block_registry_create :: proc(app: ^App) -> ^Block_Registry ---
	block_register :: proc(reg: ^Block_Registry, desc: ^Block_Desc) -> Block_Id ---
	block_registry_destroy :: proc(reg: ^Block_Registry) ---
	voxel_world_create :: proc(app: ^App, reg: ^Block_Registry, generator: Voxel_Generator_Fn, user_data: rawptr) -> ^Voxel_World ---
	voxel_world_destroy :: proc(world: ^Voxel_World) ---
	voxel_world_get_block :: proc(world: ^Voxel_World, x, y, z: i32) -> Block_Id ---
	voxel_world_set_block :: proc(world: ^Voxel_World, x, y, z: i32, block: Block_Id) -> bool ---
	voxel_world_raycast :: proc(world: ^Voxel_World, origin, dir: ^[3]f32, max_dist: f32, out_hit: ^Voxel_Raycast_Hit) -> bool ---

	/* Rigid bodies (#507): mass 0 = static, mesh bodies always are; nil gravity = (0, -28, 0); voxels may be nil */
	rigid_body_desc_default :: proc(desc: ^Rigid_Body_Desc, shape: Body_Shape) ---
	rigid_body_set_desc :: proc(app: ^App, entity: Entity, desc: ^Rigid_Body_Desc) -> Result ---
	rigid_body_get_desc :: proc(app: ^App, entity: Entity, out_desc: ^Rigid_Body_Desc) -> Result ---
	rigid_body_set_velocity :: proc(app: ^App, entity: Entity, linear, angular: ^[3]f32) -> Result ---
	rigid_body_apply_impulse :: proc(app: ^App, entity: Entity, impulse, point: ^[3]f32) -> Result ---
	rigid_body_wake :: proc(app: ^App, entity: Entity) -> Result ---
	rigid_body_add_force :: proc(app: ^App, entity: Entity, force, point: ^[3]f32) -> Result ---
	collision_mesh_create :: proc(positions: [^]f32, vertex_count: c.size_t, indices: [^]u32, index_count: c.size_t) -> ^Collision_Mesh ---
	collision_mesh_destroy :: proc(mesh: ^Collision_Mesh) ---
	physics_world_create :: proc(gravity: ^[3]f32) -> ^Physics_World ---
	physics_world_destroy :: proc(world: ^Physics_World) ---
	physics_world_set_substeps :: proc(world: ^Physics_World, substeps: i32) -> Result ---
	physics_world_set_sleep :: proc(world: ^Physics_World, velocity, delay: f32) -> Result ---
	physics_world_sleeping_count :: proc(world: ^Physics_World) -> i32 ---
	physics_world_step :: proc(world: ^Physics_World, app: ^App, voxels: ^Voxel_World, dt: f32) -> Result ---
	physics_world_raycast :: proc(world: ^Physics_World, app: ^App, voxels: ^Voxel_World, origin, direction: ^[3]f32, max_distance: f32, ignore: Entity, out_hit: ^Body_Raycast_Hit) -> bool ---

	/* Vehicles (#511): nil wheels = the ones it has; wheel -1 = all */
	vehicle_desc_default :: proc(desc: ^Vehicle_Desc) ---
	vehicle_wheel_default :: proc(wheel: ^Vehicle_Wheel) ---
	vehicle_car_wheels :: proc(track, wheelbase, height, wheel_radius: f32, drive: Vehicle_Drive, out_wheels: ^[4]Vehicle_Wheel) ---
	vehicle_set :: proc(app: ^App, entity: Entity, desc: ^Vehicle_Desc, wheels: [^]Vehicle_Wheel, wheel_count: c.size_t) -> Result ---
	vehicle_has :: proc(app: ^App, entity: Entity) -> bool ---
	vehicle_remove :: proc(app: ^App, entity: Entity) ---
	vehicle_set_input :: proc(app: ^App, entity: Entity, throttle, brake, steer, handbrake: f32) -> Result ---
	vehicle_set_grip :: proc(app: ^App, entity: Entity, wheel: i32, grip: f32) -> Result ---
	vehicle_get_state :: proc(app: ^App, entity: Entity, out_state: ^Vehicle_State) -> Result ---
	vehicle_get_wheel :: proc(app: ^App, entity: Entity, wheel: i32, out_state: ^Vehicle_Wheel_State) -> Result ---
	chase_config_default :: proc(config: ^Chase_Config) ---
	chase_camera_create :: proc(config: ^Chase_Config) -> ^Chase_Camera ---
	chase_camera_destroy :: proc(camera: ^Chase_Camera) ---
	chase_camera_update :: proc(camera: ^Chase_Camera, dt: f32, position: ^[3]f32, rotation: ^[4]f32, velocity: ^[3]f32) ---
	chase_camera_snap :: proc(camera: ^Chase_Camera, position: ^[3]f32, rotation: ^[4]f32) ---
	chase_camera_set_look_back :: proc(camera: ^Chase_Camera, look_back: bool) ---
	chase_camera_position :: proc(camera: ^Chase_Camera, out_position: ^[3]f32) ---
	chase_camera_view :: proc(camera: ^Chase_Camera, out_view: ^[16]f32) ---
	chase_camera_fov :: proc(camera: ^Chase_Camera) -> f32 ---
	chase_camera_apply :: proc(camera: ^Chase_Camera, app: ^App, entity: Entity) ---

	/* Ropes and cloths (#512): to = NULL_ENTITY pins to the world; nil descs and options = defaults */
	physics_world_set_wind :: proc(world: ^Physics_World, wind: ^[3]f32) -> Result ---
	physics_world_set_soft_substeps :: proc(world: ^Physics_World, substeps: i32) -> Result ---
	soft_body_desc_default :: proc(desc: ^Soft_Body_Desc) ---
	soft_body_set_rope :: proc(app: ^App, entity: Entity, from, to: ^[3]f32, particles: i32, length: f32, desc: ^Soft_Body_Desc) -> Result ---
	soft_body_set_cloth :: proc(app: ^App, entity: Entity, corner, right, down: ^[3]f32, columns, rows: i32, desc: ^Soft_Body_Desc) -> Result ---
	soft_body_set_desc :: proc(app: ^App, entity: Entity, desc: ^Soft_Body_Desc) -> Result ---
	soft_body_has :: proc(app: ^App, entity: Entity) -> bool ---
	soft_body_remove :: proc(app: ^App, entity: Entity) ---
	soft_body_pin :: proc(app: ^App, entity: Entity, particle: u32, to: Entity) -> Result ---
	soft_body_unpin :: proc(app: ^App, entity: Entity, particle: u32) -> Result ---
	soft_body_wake :: proc(app: ^App, entity: Entity) -> Result ---
	soft_body_shift :: proc(app: ^App, entity: Entity, offset: ^[3]f32) -> Result ---
	soft_body_get_state :: proc(app: ^App, entity: Entity, out_state: ^Soft_Body_State) -> Result ---
	soft_body_positions :: proc(app: ^App, entity: Entity, out_positions: [^]f32, max_particles: i32) -> i32 ---
	soft_mesh_options_default :: proc(options: ^Soft_Mesh_Options) ---
	soft_body_update_mesh :: proc(app: ^App, entity: Entity, mesh: ^Mesh, alpha: f32, options: ^Soft_Mesh_Options) -> Result ---

	/* --- Attributes and modifiers --- */
	attribute_default :: proc(attribute: ^Attribute) ---
	modifier_default :: proc(modifier: ^Modifier) ---
	attributes_define :: proc(app: ^App, entity: Entity, attribute: ^Attribute) -> Result ---
	attributes_remove :: proc(app: ^App, entity: Entity, name: cstring) -> Result ---
	attributes_count :: proc(app: ^App, entity: Entity) -> i32 ---
	attributes_get :: proc(app: ^App, entity: Entity, index: i32, out_attribute: ^Attribute) -> Result ---
	attributes_value :: proc(app: ^App, entity: Entity, name: cstring, missing: f32) -> f32 ---
	attributes_base :: proc(app: ^App, entity: Entity, name: cstring, missing: f32) -> f32 ---
	attributes_set_base :: proc(app: ^App, entity: Entity, name: cstring, base: f32) -> Result ---
	attributes_change :: proc(app: ^App, entity: Entity, name: cstring, by: f32, out_changed: ^f32) -> Result ---
	attributes_add_modifier :: proc(app: ^App, entity: Entity, modifier: ^Modifier) -> Modifier_Id ---
	attributes_remove_modifier :: proc(app: ^App, entity: Entity, id: Modifier_Id) -> Result ---
	attributes_remove_modifiers :: proc(app: ^App, entity: Entity, source: cstring) -> i32 ---
	attributes_update_modifier :: proc(app: ^App, entity: Entity, id: Modifier_Id, value, remaining: f32) -> Result ---
	attributes_modifier_count :: proc(app: ^App, entity: Entity) -> i32 ---
	attributes_get_modifier :: proc(app: ^App, entity: Entity, index: i32, out_modifier: ^Modifier) -> Result ---
	attributes_on_change :: proc(app: ^App, fn: Attribute_Proc, user_data: rawptr) -> u64 ---

	/* --- Abilities and effects --- */
	abilities_load :: proc(app: ^App, path: cstring) -> Result ---
	abilities_add :: proc(app: ^App, json: cstring) -> Result ---
	ability_grant :: proc(app: ^App, entity: Entity, ability: cstring) -> Result ---
	ability_revoke :: proc(app: ^App, entity: Entity, ability: cstring) -> Result ---
	ability_count :: proc(app: ^App, entity: Entity) -> i32 ---
	ability_name :: proc(app: ^App, entity: Entity, index: i32) -> cstring ---
	ability_cast :: proc(app: ^App, entity: Entity, ability: cstring, target: Entity) -> Ability_Check ---
	ability_can_cast :: proc(app: ^App, entity: Entity, ability: cstring, target: Entity) -> Ability_Check ---
	ability_cancel :: proc(app: ^App, entity: Entity) -> bool ---
	ability_casting :: proc(app: ^App, entity: Entity, out_time: ^f32, out_left: ^f32) -> cstring ---
	ability_get_status :: proc(app: ^App, entity: Entity, ability: cstring, out_status: ^Ability_Status) -> Result ---
	effect_apply :: proc(app: ^App, target: Entity, effect: cstring, source: Entity) -> bool ---
	effect_remove :: proc(app: ^App, entity: Entity, effect: cstring) -> i32 ---
	effect_remove_tagged :: proc(app: ^App, entity: Entity, tag: cstring) -> i32 ---
	effect_remove_id :: proc(app: ^App, entity: Entity, id: u32) -> bool ---
	effect_count :: proc(app: ^App, entity: Entity) -> i32 ---
	effect_get :: proc(app: ^App, entity: Entity, index: i32, out_effect: ^Active_Effect) -> Result ---
	tag_add :: proc(app: ^App, entity: Entity, tag: cstring) -> Result ---
	tag_remove :: proc(app: ^App, entity: Entity, tag: cstring) -> bool ---
	tag_has :: proc(app: ^App, entity: Entity, tag: cstring) -> bool ---
	abilities_on_event :: proc(app: ^App, fn: Ability_Proc, user_data: rawptr) -> u64 ---

	/* --- Items and inventories --- */
	items_load :: proc(app: ^App, path: cstring) -> Result ---
	items_add :: proc(app: ^App, json: cstring) -> Result ---
	item_get_info :: proc(app: ^App, item: cstring, out_info: ^Item_Info) -> Result ---
	inventory_add_slots :: proc(app: ^App, entity: Entity, count: i32, accepts: cstring) -> i32 ---
	inventory_add_equipment :: proc(app: ^App, entity: Entity, name: cstring, accepts: cstring) -> i32 ---
	inventory_slot_count :: proc(app: ^App, entity: Entity) -> i32 ---
	inventory_get_slot :: proc(app: ^App, entity: Entity, slot: i32, out_slot: ^Inventory_Slot) -> Result ---
	inventory_find :: proc(app: ^App, entity: Entity, name: cstring) -> i32 ---
	inventory_count :: proc(app: ^App, entity: Entity, item: cstring) -> i32 ---
	inventory_room :: proc(app: ^App, entity: Entity, item: cstring) -> i32 ---
	inventory_give :: proc(app: ^App, entity: Entity, item: cstring, count: i32) -> i32 ---
	inventory_take :: proc(app: ^App, entity: Entity, item: cstring, count: i32) -> i32 ---
	inventory_discard :: proc(app: ^App, entity: Entity, slot: i32, count: i32) -> i32 ---
	inventory_give_instance :: proc(app: ^App, entity: Entity, item: cstring, instance: Entity) -> bool ---
	inventory_move :: proc(app: ^App, from: Entity, from_slot: i32, to: Entity, to_slot: i32, count: i32) -> i32 ---
	inventory_split :: proc(app: ^App, entity: Entity, slot: i32, count: i32) -> i32 ---
	inventory_equip :: proc(app: ^App, entity: Entity, slot: i32) -> i32 ---
	inventory_unequip :: proc(app: ^App, entity: Entity, slot: i32) -> i32 ---
	inventory_use :: proc(app: ^App, entity: Entity, slot: i32, target: Entity) -> bool ---
	inventory_sort :: proc(app: ^App, entity: Entity) ---
	inventory_weight :: proc(app: ^App, entity: Entity) -> f32 ---
	items_on_event :: proc(app: ^App, fn: Item_Proc, user_data: rawptr) -> u64 ---

	/* --- Quests --- */
	quests_load :: proc(app: ^App, path: cstring) -> Result ---
	quests_add :: proc(app: ^App, json: cstring) -> Result ---
	quest_can_start :: proc(app: ^App, quest: cstring) -> bool ---
	quest_start :: proc(app: ^App, quest: cstring) -> bool ---
	quest_complete :: proc(app: ^App, quest: cstring, objective: cstring) -> bool ---
	quest_fail :: proc(app: ^App, quest: cstring, objective: cstring) -> bool ---
	quest_reset :: proc(app: ^App, quest: cstring) -> bool ---
	quests_report :: proc(app: ^App, event: cstring, subject: cstring, times: i32) -> i32 ---
	quests_set_number :: proc(app: ^App, variable: cstring, value: f64) ---
	quests_set_bool :: proc(app: ^App, variable: cstring, value: bool) ---
	quests_set_string :: proc(app: ^App, variable: cstring, value: cstring) ---
	quests_get_number :: proc(app: ^App, variable: cstring) -> f64 ---
	quests_get_bool :: proc(app: ^App, variable: cstring) -> bool ---
	quests_get_string :: proc(app: ^App, variable: cstring) -> cstring ---
	quest_get_state :: proc(app: ^App, quest: cstring, objective: cstring) -> Quest_State ---
	quests_count :: proc(app: ^App) -> i32 ---
	quests_name :: proc(app: ^App, index: i32) -> cstring ---
	quest_get_info :: proc(app: ^App, quest: cstring, out_info: ^Quest_Info) -> Result ---
	quest_get_objective :: proc(app: ^App, quest: cstring, index: i32, out_objective: ^Quest_Objective) -> Result ---
	quests_save :: proc(app: ^App) -> cstring ---
	quests_restore :: proc(app: ^App, json: cstring) -> bool ---
	quests_on_event :: proc(app: ^App, fn: Quest_Proc, user_data: rawptr) -> u64 ---

	/* --- Strategy toolkit --- */
	fog_create :: proc(width, height: i32) -> ^Fog ---
	fog_destroy :: proc(fog: ^Fog) ---
	fog_set_height :: proc(fog: ^Fog, x, y: i32, height: f32) ---
	fog_share_sight :: proc(fog: ^Fog, team, for_team: i32, on: bool) ---
	fog_get_state :: proc(fog: ^Fog, x, y, team: i32) -> Fog_State ---
	fog_look :: proc(fog: ^Fog, viewer: u32, x, y: i32, how: ^Fog_Viewer) -> bool ---
	fog_forget :: proc(fog: ^Fog, viewer: u32) ---
	fog_viewer_set :: proc(app: ^App, entity: Entity, viewer: ^Fog_Viewer) -> Result ---
	fog_update :: proc(fog: ^Fog, app: ^App, mapping: ^Grid_Mapping) ---
	fog_explore :: proc(fog: ^Fog, x, y, team: i32) ---
	fog_explore_all :: proc(fog: ^Fog, team: i32) ---
	fog_save :: proc(fog: ^Fog) -> cstring ---
	fog_load :: proc(fog: ^Fog, json: cstring) -> bool ---
	fog_update_picture :: proc(fog: ^Fog, team: i32, dt: f32) -> bool ---
	fog_pixels :: proc(fog: ^Fog, team: i32) -> [^]u8 ---
	selectable_set :: proc(app: ^App, entity: Entity, selectable: ^Selectable) -> Result ---
	selectable_get :: proc(app: ^App, entity: Entity, out_selectable: ^Selectable) -> bool ---
	screen_view_get :: proc(app: ^App, out_view: ^Screen_View) -> bool ---
	screen_view_project :: proc(view: ^Screen_View, position: ^[3]f32, radius: f32, out_point: ^[2]f32, out_radius: ^f32) -> bool ---
	screen_view_ground :: proc(view: ^Screen_View, point: ^[2]f32, y: f32, out_position: ^[3]f32) -> bool ---
	screen_view_entity_at :: proc(view: ^Screen_View, app: ^App, point: ^[2]f32, slop: f32) -> Entity ---
	selection_create :: proc(team: i32) -> ^Selection ---
	selection_destroy :: proc(selection: ^Selection) ---
	selection_click :: proc(selection: ^Selection, app: ^App, view: ^Screen_View, point: ^[2]f32, mode: Select_Mode) -> i32 ---
	selection_box :: proc(selection: ^Selection, app: ^App, view: ^Screen_View, from, to: ^[2]f32, mode: Select_Mode) -> i32 ---
	selection_kind_at :: proc(selection: ^Selection, app: ^App, view: ^Screen_View, point: ^[2]f32, mode: Select_Mode) -> i32 ---
	selection_set :: proc(selection: ^Selection, app: ^App, entities: [^]Entity, count: c.size_t, mode: Select_Mode) -> i32 ---
	selection_entities :: proc(selection: ^Selection, app: ^App, out_entities: [^]Entity, capacity: c.size_t) -> i32 ---
	selection_store :: proc(selection: ^Selection, app: ^App, group: i32) ---
	selection_recall :: proc(selection: ^Selection, app: ^App, group: i32, mode: Select_Mode) -> i32 ---
	nav_agent_default :: proc(agent: ^Nav_Agent) ---
	nav_agent_set :: proc(app: ^App, entity: Entity, agent: ^Nav_Agent) -> Result ---
	nav_agent_get :: proc(app: ^App, entity: Entity, out_agent: ^Nav_Agent) -> bool ---
	formation_offsets :: proc(formation: Formation, count: c.size_t, spacing: f32, out_offsets: [^][2]f32) -> Result ---
	move_options_default :: proc(options: ^Move_Options) ---
	group_orders_create :: proc(width, height: i32, costs: [^]f32, mapping: ^Grid_Mapping) -> ^Group_Orders ---
	group_orders_destroy :: proc(orders: ^Group_Orders) ---
	group_orders_set_cost :: proc(orders: ^Group_Orders, x, y: i32, cost: f32) ---
	group_orders_move :: proc(orders: ^Group_Orders, app: ^App, units: [^]Entity, count: c.size_t, target: ^[3]f32, options: ^Move_Options) -> i32 ---
	group_orders_stop :: proc(orders: ^Group_Orders, app: ^App, units: [^]Entity, count: c.size_t) ---
	group_orders_step :: proc(orders: ^Group_Orders, app: ^App, dt: f32) ---
	unit_moves :: proc(app: ^App, entity: Entity, out_place: ^[2]f32) -> i32 ---
	unit_set_hold :: proc(app: ^App, entity: Entity, hold: bool) -> bool ---
	mesh_create_dynamic :: proc(app: ^App) -> ^Mesh ---

	/* Joints (#509): b = NULL_ENTITY attaches a to the world */
	joint_desc_default :: proc(desc: ^Joint_Desc, type: Joint_Type) ---
	joint_add :: proc(world: ^Physics_World, app: ^App, a, b: Entity, desc: ^Joint_Desc) -> Joint ---
	joint_remove :: proc(world: ^Physics_World, joint: Joint) ---
	joint_exists :: proc(world: ^Physics_World, joint: Joint) -> bool ---
	joint_set_motor :: proc(world: ^Physics_World, joint: Joint, enabled: bool, speed: f32) -> Result ---
	joint_position :: proc(world: ^Physics_World, joint: Joint) -> f32 ---
	physics_world_broken_joints :: proc(world: ^Physics_World, out_joints: [^]Joint, capacity: i32) -> i32 ---
	physics_world_shift_origin :: proc(world: ^Physics_World, shift: ^[3]f32) ---

	/* 2D rigid bodies (#510) */
	body2d_desc_default :: proc(desc: ^Body2D_Desc, shape: Shape2D) ---
	body2d_set_desc :: proc(app: ^App, entity: Entity, desc: ^Body2D_Desc) -> Result ---
	body2d_get_desc :: proc(app: ^App, entity: Entity, out_desc: ^Body2D_Desc) -> Result ---
	body2d_remove :: proc(app: ^App, entity: Entity) ---
	body2d_set_velocity :: proc(app: ^App, entity: Entity, linear: ^[2]f32, angular: ^f32) -> Result ---
	body2d_apply_impulse :: proc(app: ^App, entity: Entity, impulse, point: ^[2]f32) -> Result ---
	body2d_wake :: proc(app: ^App, entity: Entity) -> Result ---
	physics2d_world_create :: proc(gravity: ^[2]f32) -> ^Physics2D_World ---
	physics2d_world_destroy :: proc(world: ^Physics2D_World) ---
	physics2d_world_set_substeps :: proc(world: ^Physics2D_World, substeps: i32) -> Result ---
	physics2d_world_set_unit :: proc(world: ^Physics2D_World, unit: f32) -> Result ---
	physics2d_world_set_sleep :: proc(world: ^Physics2D_World, velocity, delay: f32) -> Result ---
	physics2d_world_sleeping_count :: proc(world: ^Physics2D_World) -> i32 ---
	physics2d_world_set_tiles :: proc(world: ^Physics2D_World, tiles: [^]Tile2D, width, height: i32, tile_size: ^[2]f32) -> Result ---
	physics2d_world_step :: proc(world: ^Physics2D_World, app: ^App, dt: f32) -> Result ---
	physics2d_world_raycast :: proc(world: ^Physics2D_World, origin, direction: ^[2]f32, max_distance: f32, mask: u32, out_hit: ^Raycast2D_Hit) -> bool ---
	physics2d_world_trigger_events :: proc(world: ^Physics2D_World, out_events: [^]Trigger2D_Event, capacity: i32) -> i32 ---
	physics2d_world_broken_joints :: proc(world: ^Physics2D_World, out_joints: [^]Joint, capacity: i32) -> i32 ---
	joint2d_desc_default :: proc(desc: ^Joint2D_Desc, type: Joint2D_Type) ---
	joint2d_add :: proc(world: ^Physics2D_World, app: ^App, a, b: Entity, desc: ^Joint2D_Desc) -> Joint ---
	joint2d_remove :: proc(world: ^Physics2D_World, joint: Joint) ---
	joint2d_exists :: proc(world: ^Physics2D_World, joint: Joint) -> bool ---
	joint2d_set_motor :: proc(world: ^Physics2D_World, joint: Joint, enabled: bool, speed: f32) -> Result ---
	joint2d_angle :: proc(world: ^Physics2D_World, joint: Joint) -> f32 ---

	/* Navigation (#380): A* on width × height costs (row-major, <= 0 blocked). out_cells gets x, y per cell,
	 * start and goal included (capacity × 2 ints). Returns the cell count (only `capacity` written when it is
	 * larger), 0 when there is no path, -1 on invalid arguments. options may be nil (defaults). */
	grid_path_options_default :: proc(options: ^Grid_Path_Options) ---
	grid_find_path :: proc(width, height: i32, costs: [^]f32, start_x, start_y, goal_x, goal_y: i32, options: ^Grid_Path_Options, out_cells: [^]i32, capacity: c.size_t) -> i32 ---

	/* Large grids (#518): costs as for grid_find_path, but free cells cost 1 or more; copied. Changes take
	 * effect with the next update. */
	grid_hierarchy_options_default :: proc(options: ^Grid_Hierarchy_Options) ---
	grid_hierarchy_create :: proc(width, height: i32, costs: [^]f32, options: ^Grid_Hierarchy_Options) -> ^Grid_Hierarchy ---
	grid_hierarchy_destroy :: proc(grid: ^Grid_Hierarchy) ---
	grid_hierarchy_set_cost :: proc(grid: ^Grid_Hierarchy, x, y: i32, cost: f32) ---
	grid_hierarchy_update :: proc(grid: ^Grid_Hierarchy) ---
	grid_hierarchy_find_path :: proc(grid: ^Grid_Hierarchy, start_x, start_y, goal_x, goal_y: i32, out_cells: [^]i32, capacity: c.size_t) -> i32 ---
	grid_hierarchy_connected :: proc(grid: ^Grid_Hierarchy, ax, ay, bx, by: i32) -> bool ---

	/* The free space of a box of cells (#518), for what flies or swims. solid[(z * size_y + y) * size_x + x],
	 * not 0 = solid; nil = all free. */
	nav_query_options_default :: proc(options: ^Nav_Query_Options) ---
	nav_volume_settings_default :: proc(settings: ^Nav_Volume_Settings) ---
	nav_volume_create :: proc(size_x, size_y, size_z: i32, solid: [^]u8, settings: ^Nav_Volume_Settings) -> ^Nav_Volume ---
	nav_volume_create_from_triangles :: proc(size_x, size_y, size_z: i32, positions: [^]f32, vertex_count: c.size_t, indices: [^]u32, index_count: c.size_t, settings: ^Nav_Volume_Settings) -> ^Nav_Volume ---
	nav_volume_destroy :: proc(volume: ^Nav_Volume) ---
	nav_volume_set_solid :: proc(volume: ^Nav_Volume, x, y, z: i32, solid: bool) ---
	nav_volume_update :: proc(volume: ^Nav_Volume) ---
	nav_volume_is_free :: proc(volume: ^Nav_Volume, point: ^[3]f32) -> bool ---
	nav_volume_find_path :: proc(volume: ^Nav_Volume, start, end: ^[3]f32, options: ^Nav_Query_Options, out_points: [^]f32, capacity: c.size_t) -> i32 ---
	nav_volume_raycast :: proc(volume: ^Nav_Volume, start, end: ^[3]f32, out_fraction: ^f32, out_position: ^[3]f32) -> bool ---
}
