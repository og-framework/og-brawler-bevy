// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCrates-rationale.md

pub type ogb_status = i32;
pub type ogb_log_fn = ::core::option::Option<
    unsafe extern "C" fn(
        ctx: *mut ::core::ffi::c_void,
        level: u32,
        line: *const ::core::ffi::c_char,
    ),
>;
#[repr(C)]
#[derive(Debug)]
pub struct ogb_peer {
    _unused: [u8; 0],
}
#[repr(C)]
#[derive(Debug)]
pub struct ogb_hud {
    _unused: [u8; 0],
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_peer_config {
    pub struct_size: u32,
    pub abi_version: u32,
    pub role: u32,
    pub bind_port: u16,
    pub server_port: u16,
    pub bind_address: [u8; 4usize],
    pub server_address: [u8; 4usize],
    pub build_identity_seed: [u8; 32usize],
    pub floor_half_extents: [f32; 3usize],
    pub floor_center: [f32; 3usize],
    pub spawn_point_count: u32,
    pub spawn_points: [[f32; 3usize]; 8usize],
    pub has_kill_plane: u32,
    pub kill_plane_height: f32,
    pub max_players: u32,
    pub max_local_players_per_connection: u32,
    pub seat_primary_on_connect: u32,
    pub reserved0: u32,
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_peer_info {
    pub struct_size: u32,
    pub abi_version: u32,
    pub role: u32,
    pub phase: u32,
    pub link_state: u32,
    pub disconnect_reason: u32,
    pub bound_port: u16,
    pub reserved0: u16,
    pub own_sim_id: u32,
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_counters {
    pub struct_size: u32,
    pub abi_version: u32,
    pub frames: u64,
    pub brawlers_registered: u32,
    pub registration_refusals: u32,
    pub connections_joined: u32,
    pub connections_left: u32,
    pub prediction_tick: u32,
    pub authority_tick: u32,
    pub clock_stalls: u32,
    pub clock_skips: u32,
    pub clock_hard_resyncs: u32,
    pub reserved0: u32,
    pub local_player_requests: u32,
    pub local_player_refusals: u32,
    pub local_player_refusals_dropped: u32,
    pub local_inputs_dropped: u32,
    pub seats_free: u32,
    pub reserved1: u32,
    pub chunks_added: u32,
    pub chunks_removed: u32,
    pub chunks_loaded: u32,
    pub chunks_late: u32,
    pub slot_collisions: u32,
    pub offers_refused: u32,
    pub anchor_range_crossings: u32,
    pub reserved2: u32,
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_brawler {
    pub sim_id: u32,
    pub local_index: u8,
    pub is_local: u8,
    pub reserved0: u8,
    pub reserved1: u8,
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_pose {
    pub sim_id: u32,
    pub flags: u32,
    pub local: [f32; 3usize],
    pub rotation: [f32; 4usize],
    pub reserved0: u32,
    pub world: [f64; 3usize],
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_scripted_input {
    pub struct_size: u32,
    pub abi_version: u32,
    pub aim_direction: [f32; 3usize],
    pub move_stick: [f32; 2usize],
    pub move_direction_world: [f32; 3usize],
    pub triggered_action_id: u32,
    pub attack_left: u8,
    pub attack_right: u8,
    pub flags: u8,
    pub reserved0: u8,
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_controls {
    pub struct_size: u32,
    pub abi_version: u32,
    pub flags: u32,
    pub scheme: u32,
    pub move_keys: [f32; 2usize],
    pub left_stick: [f32; 2usize],
    pub right_stick: [f32; 2usize],
    pub look: [f32; 2usize],
    pub cursor_position: [f32; 2usize],
    pub cursor_ray_origin: [f32; 3usize],
    pub cursor_ray_direction: [f32; 3usize],
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_pose_frame {
    pub sim_id: u32,
    pub tint_index: i32,
    pub flags: u32,
    pub machine_state: u32,
    pub active_attack_sequence: u32,
    pub root: [f32; 3usize],
    pub facing: [f32; 4usize],
    pub guard_up: [f32; 3usize],
    pub reserved0: u32,
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_viz_command {
    pub op: u32,
    pub owner: u32,
    pub index: u32,
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_viz_vertex {
    pub position: [f32; 3usize],
    pub rgba: [u8; 4usize],
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_viz_line {
    pub start: [f32; 3usize],
    pub end: [f32; 3usize],
    pub thickness: f32,
    pub color_id: u32,
    pub rgba: [u8; 4usize],
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_viz_arc {
    pub center: [f32; 3usize],
    pub direction: [f32; 3usize],
    pub radius: f32,
    pub half_angle: f32,
    pub thickness: f32,
    pub color_id: u32,
    pub rgba: [u8; 4usize],
    pub first_line: u32,
    pub line_count: u32,
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_viz_batch {
    pub first_vertex: u32,
    pub vertex_count: u32,
    pub first_index: u32,
    pub index_count: u32,
    pub color_id: u32,
    pub rgba: [u8; 4usize],
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_viz_sphere {
    pub center: [f32; 3usize],
    pub radius: f32,
    pub color_id: u32,
    pub lifetime: f32,
    pub rgba: [u8; 4usize],
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_viz_point {
    pub position: [f32; 3usize],
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_viz_box {
    pub position: [f32; 3usize],
    pub rotation: [f32; 9usize],
    pub extents: [f32; 3usize],
    pub color_id: u32,
    pub rgba: [u8; 4usize],
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_viz_timed_sphere {
    pub center: [f32; 3usize],
    pub radius: f32,
    pub color_id: u32,
    pub rgba: [u8; 4usize],
    pub owner: u32,
    pub remaining_seconds: f32,
}
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct ogb_present {
    pub struct_size: u32,
    pub abi_version: u32,
    pub poses: *const ogb_pose_frame,
    pub element_size: u32,
    pub pose_count: u32,
    pub commands: *const ogb_viz_command,
    pub vertices: *const ogb_viz_vertex,
    pub indices: *const u32,
    pub lines: *const ogb_viz_line,
    pub arcs: *const ogb_viz_arc,
    pub batches: *const ogb_viz_batch,
    pub spheres: *const ogb_viz_sphere,
    pub points: *const ogb_viz_point,
    pub boxes: *const ogb_viz_box,
    pub timed_spheres: *const ogb_viz_timed_sphere,
    pub command_count: u32,
    pub vertex_count: u32,
    pub index_count: u32,
    pub line_count: u32,
    pub arc_count: u32,
    pub batch_count: u32,
    pub sphere_count: u32,
    pub point_count: u32,
    pub box_count: u32,
    pub timed_sphere_count: u32,
    pub overflow_count: u32,
    pub viz_brawler_count: u32,
    pub viz_frame: u64,
    pub overflow_total: u64,
}
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct ogb_humanoid_model_data {
    pub struct_size: u32,
    pub abi_version: u32,
    pub positions: *const f32,
    pub normals: *const f32,
    pub uvs: *const f32,
    pub tangents: *const f32,
    pub indices: *const u32,
    pub vertex_count: u32,
    pub index_count: u32,
    pub root_to_model_offset: [f32; 3usize],
    pub reserved0: u32,
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_palette_data {
    pub struct_size: u32,
    pub abi_version: u32,
    pub tint_count: u32,
    pub viz_color_count: u32,
    pub tints: [[f32; 4usize]; 10usize],
    pub viz_colors: [[u8; 4usize]; 15usize],
    pub reserved0: u32,
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_camera_settings {
    pub struct_size: u32,
    pub abi_version: u32,
    pub iso_pitch_deg: f32,
    pub iso_yaw_deg: f32,
    pub mouse_degrees_per_unit: f32,
    pub stick_deadzone: f32,
    pub stick_exponent: f32,
    pub stick_yaw_deg_per_sec: f32,
    pub stick_pitch_deg_per_sec: f32,
    pub pitch_min_deg: f32,
    pub pitch_max_deg: f32,
    pub pull_yaw_degrees_per_e_fold: f32,
    pub pull_max_deg_per_sec: f32,
    pub dominance_ratio: f32,
    pub vertical_intent_deg_per_sec: f32,
    pub vertical_holdoff_seconds: f32,
    pub invert_mouse_x: u32,
    pub invert_mouse_y: u32,
    pub invert_stick_y: u32,
    pub mouse_sens: f32,
    pub stick_sens: f32,
    pub boom_length_at_target_pitch_cm: f32,
    pub boom_length_at_horizon_cm: f32,
    pub fov_deg: f32,
    pub fov_axis: u32,
    pub fov_deg_at_horizon: f32,
    pub return_deg_per_sec: f32,
    pub slope_pitch_min_deg: f32,
    pub slope_pitch_max_deg: f32,
    pub slope_yaw_deg_per_sec: f32,
    pub slope_yaw_dwell_seconds: f32,
    pub slope_yaw_ease_seconds: f32,
    pub slope_yaw_accel_deg_per_sec2: f32,
    pub probe_radius_metres: f32,
    pub collision_test: u32,
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_camera_view {
    pub struct_size: u32,
    pub abi_version: u32,
    pub mode: u32,
    pub flags: u32,
    pub sim_id: u32,
    pub vertical_fov: f32,
    pub horizontal_fov_deg: f32,
    pub boom_length_metres: f32,
    pub view_pitch_deg: f32,
    pub view_yaw_deg: f32,
    pub pivot: [f32; 3usize],
    pub eye: [f32; 3usize],
    pub desired_eye: [f32; 3usize],
    pub rotation: [f32; 4usize],
    pub reserved0: u32,
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_world_chunk {
    pub cx: i32,
    pub cz: i32,
    pub i0: i64,
    pub j0: i64,
    pub cols: u32,
    pub rows: u32,
}
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct ogb_world_wanted {
    pub struct_size: u32,
    pub abi_version: u32,
    pub chunks: *mut ogb_world_chunk,
    pub element_size: u32,
    pub capacity: u32,
    pub count: u32,
    pub reserved0: u32,
}
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct ogb_world_offer {
    pub struct_size: u32,
    pub abi_version: u32,
    pub cx: i32,
    pub cz: i32,
    pub cells: u32,
    pub height_encoding: u32,
    pub spacing: f32,
    pub sample_count: u32,
    pub heights_f32: *const f32,
    pub heights_u16: *const u16,
    pub u16_scale: f64,
    pub u16_offset: f64,
    pub holes: *const u8,
    pub content_hash: u64,
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_world_manifest {
    pub struct_size: u32,
    pub abi_version: u32,
    pub anchor: [f64; 3usize],
    pub lattice_origin_x: f64,
    pub lattice_origin_z: f64,
    pub u16_scale: f64,
    pub u16_offset: f64,
    pub spacing: f32,
    pub cells_per_chunk: u32,
    pub min_height: f32,
    pub max_height: f32,
    pub height_encoding: u32,
    pub grid_k: u32,
    pub bodies_per_slot: u32,
    pub kill_plane_margin: f32,
    pub client_lead_ticks: u32,
    pub input_delay_ticks: u32,
    pub margin_ticks: u32,
    pub anchor_range_metres: f32,
    pub provider_identity: [u8; 32usize],
}
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct ogb_world_released {
    pub struct_size: u32,
    pub abi_version: u32,
    pub chunks: *mut ogb_world_chunk,
    pub element_size: u32,
    pub capacity: u32,
    pub count: u32,
    pub reserved0: u32,
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_local_player {
    pub state: u32,
    pub sim_id: u32,
    pub last_refusal: u32,
    pub refusal_serial: u32,
}
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct ogb_text_measure {
    pub ctx: *mut ::core::ffi::c_void,
    pub measure: ::core::option::Option<
        unsafe extern "C" fn(
            ctx: *mut ::core::ffi::c_void,
            text: *const ::core::ffi::c_char,
            len: u32,
            font: u32,
            scale: f32,
            out: *mut f32,
        ),
    >,
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_hud_color {
    pub r: f32,
    pub g: f32,
    pub b: f32,
    pub a: f32,
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_hud_command {
    pub kind: u8,
    pub reserved0: [u8; 3usize],
    pub index: u32,
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_hud_rect {
    pub x: f32,
    pub y: f32,
    pub width: f32,
    pub height: f32,
    pub color: ogb_hud_color,
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_hud_line {
    pub start_x: f32,
    pub start_y: f32,
    pub end_x: f32,
    pub end_y: f32,
    pub thickness: f32,
    pub color: ogb_hud_color,
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_hud_text {
    pub x: f32,
    pub y: f32,
    pub scale: f32,
    pub color: ogb_hud_color,
    pub font: u32,
    pub text_offset: u32,
    pub text_length: u32,
}
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct ogb_hud_list {
    pub struct_size: u32,
    pub abi_version: u32,
    pub commands: *const ogb_hud_command,
    pub rects: *const ogb_hud_rect,
    pub lines: *const ogb_hud_line,
    pub texts: *const ogb_hud_text,
    pub text_bytes: *const ::core::ffi::c_char,
    pub command_count: u32,
    pub rect_count: u32,
    pub line_count: u32,
    pub text_count: u32,
    pub text_byte_count: u32,
    pub measure_calls: u32,
    pub hash: u64,
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_hud_row {
    pub sim_id: u32,
    pub score: u32,
    pub ticks_until_respawn: u32,
    pub is_dead: u8,
    pub reserved0: [u8; 3usize],
    pub swatch: [f32; 3usize],
}
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct ogb_match_hud {
    pub struct_size: u32,
    pub abi_version: u32,
    pub flags: u32,
    pub scheme: u32,
    pub camera_mode: u32,
    pub canvas_width: f32,
    pub canvas_height: f32,
    pub join_screen_scale: f32,
    pub scoreboard_scale: f32,
    pub scoreboard_background_alpha: f32,
    pub controls_scale: f32,
    pub controls_background_alpha: f32,
    pub rows: *const ogb_hud_row,
    pub row_element_size: u32,
    pub row_count: u32,
    pub notice: *const ::core::ffi::c_char,
    pub notice_length: u32,
    pub hint_length: u32,
    pub hint: *const ::core::ffi::c_char,
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_hud_settings {
    pub struct_size: u32,
    pub abi_version: u32,
    pub flags: u32,
    pub canvas_width: f32,
    pub canvas_height: f32,
    pub join_screen_scale: f32,
    pub scoreboard_scale: f32,
    pub scoreboard_background_alpha: f32,
    pub controls_scale: f32,
    pub controls_background_alpha: f32,
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_event {
    pub tick: u32,
    pub kind: u32,
    pub sim_id: u32,
    pub other_id: u32,
    pub confirmed: u32,
    pub flags: u32,
    pub local: [f32; 3usize],
    pub observed_tick: u32,
    pub world: [f64; 3usize],
}
#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ogb_command {
    pub struct_size: u32,
    pub abi_version: u32,
    pub kind: u32,
    pub connection: u32,
    pub local_index: u8,
    pub reserved0: [u8; 3usize],
    pub reserved1: u32,
}
pub const OGB_ABI_VERSION: u32 = 0;
pub const OGB_MAX_SPAWN_POINTS: u32 = 8;
pub const OGB_MAX_LOCAL_PLAYERS: u32 = 4;
pub const OGB_MAX_BRAWLERS: u32 = 8;
pub const OGB_WORLD_IDENTITY_BYTES: u32 = 32;
pub const OGB_NO_LOCAL_INDEX: u32 = 255;
pub const OGB_OK: u32 = 0;
pub const OGB_INVALID_ARGUMENT: u32 = 1;
pub const OGB_BAD_SIZE: u32 = 2;
pub const OGB_BAD_VERSION: u32 = 3;
pub const OGB_WRONG_THREAD: u32 = 4;
pub const OGB_BAD_STATE: u32 = 5;
pub const OGB_ALREADY_STARTED: u32 = 6;
pub const OGB_NOT_READY: u32 = 7;
pub const OGB_WRONG_ROLE: u32 = 8;
pub const OGB_OPEN_FAILED: u32 = 9;
pub const OGB_NOT_IMPLEMENTED: u32 = 10;
pub const OGB_LOCAL_PLAYER_LIMIT: u32 = 11;
pub const OGB_NOT_CONNECTED: u32 = 12;
pub const OGB_NO_LOCAL_PLAYER: u32 = 13;
pub const OGB_HASH_MISMATCH: u32 = 14;
pub const OGB_NOT_WANTED: u32 = 15;
pub const OGB_BAD_ANCHOR: u32 = 16;
pub const OGB_WORLD_TOO_DEEP: u32 = 17;
pub const OGB_BEYOND_ANCHOR_RANGE: u32 = 18;
pub const OGB_ROLE_AUTHORITY: u32 = 1;
pub const OGB_ROLE_CLIENT: u32 = 2;
pub const OGB_LOG_INFO: u32 = 0;
pub const OGB_LOG_WARNING: u32 = 1;
pub const OGB_LOG_ERROR: u32 = 2;
pub const OGB_PHASE_CREATED: u32 = 0;
pub const OGB_PHASE_OPENED: u32 = 1;
pub const OGB_PHASE_STARTED: u32 = 2;
pub const OGB_PHASE_STOPPED: u32 = 3;
pub const OGB_LINK_NONE: u32 = 0;
pub const OGB_LINK_CONNECTING: u32 = 1;
pub const OGB_LINK_CONNECTED: u32 = 2;
pub const OGB_LINK_DISCONNECTED: u32 = 3;
pub const OGB_DISCONNECT_NONE: u32 = 0;
pub const OGB_DISCONNECT_TIMEOUT: u32 = 1;
pub const OGB_DISCONNECT_CLOSED_BY_PEER: u32 = 2;
pub const OGB_DISCONNECT_LOCAL_CLOSE: u32 = 3;
pub const OGB_DISCONNECT_RESUME_FAILED: u32 = 4;
pub const OGB_DISCONNECT_PROTOCOL_ERROR: u32 = 5;
pub const OGB_DISCONNECT_REJECTED: u32 = 6;
pub const OGB_DISCONNECT_CONNECT_FAILED: u32 = 7;
pub const OGB_DISCONNECT_SERVER_KEY_MISMATCH: u32 = 8;
pub const OGB_POSE_APPLIED: u32 = 1;
pub const OGB_POSE_HAS_ROTATION: u32 = 2;
pub const OGB_LOCAL_PLAYER_ABSENT: u32 = 0;
pub const OGB_LOCAL_PLAYER_REQUESTED: u32 = 1;
pub const OGB_LOCAL_PLAYER_LIVE: u32 = 2;
pub const OGB_LOCAL_PLAYER_LEAVING: u32 = 3;
pub const OGB_LOCAL_PLAYER_JOIN: u32 = 1;
pub const OGB_LOCAL_PLAYER_LEAVE: u32 = 2;
pub const OGB_REFUSAL_NONE: u32 = 0;
pub const OGB_REFUSAL_NOT_SUPPORTED: u32 = 1;
pub const OGB_REFUSAL_INDEX_OUT_OF_RANGE: u32 = 2;
pub const OGB_REFUSAL_ALREADY_SEATED: u32 = 3;
pub const OGB_REFUSAL_NOT_SEATED: u32 = 4;
pub const OGB_REFUSAL_SESSION_FULL: u32 = 5;
pub const OGB_REFUSAL_PRIMARY_STAYS: u32 = 6;
pub const OGB_REFUSAL_SPAWN_FAILED: u32 = 8;
pub const OGB_HEIGHTS_F32: u32 = 1;
pub const OGB_HEIGHTS_U16: u32 = 2;
pub const OGB_MAX_TERRAIN_CELLS: u32 = 4096;
pub const OGB_MAX_GRID_K: u32 = 16;
pub const OGB_MAX_BODIES_PER_SLOT: u32 = 4;
pub const OGB_PALETTE_TINT_COUNT: u32 = 10;
pub const OGB_PALETTE_VIZ_COLOR_COUNT: u32 = 15;
pub const OGB_POSE_FRAME_LOCAL: u32 = 1;
pub const OGB_POSE_FRAME_SUPPORTED: u32 = 2;
pub const OGB_POSE_FRAME_FROZEN: u32 = 4;
pub const OGB_VIZ_OP_LINE: u32 = 1;
pub const OGB_VIZ_OP_CIRCLE_ARC: u32 = 2;
pub const OGB_VIZ_OP_TRIANGLE: u32 = 3;
pub const OGB_VIZ_OP_MESH: u32 = 4;
pub const OGB_VIZ_OP_SPHERE: u32 = 5;
pub const OGB_VIZ_OP_POINT: u32 = 6;
pub const OGB_VIZ_OP_SOLID_BOX: u32 = 7;
pub const OGB_CAMERA_NONE: u32 = 0;
pub const OGB_CAMERA_SOLO: u32 = 1;
pub const OGB_CAMERA_SHARED: u32 = 2;
pub const OGB_CAMERA_COLLIDED: u32 = 1;
pub const OGB_CAMERA_RESEEDED: u32 = 2;
pub const OGB_CAMERA_BLENDING: u32 = 4;
pub const OGB_FOV_AXIS_HORIZONTAL: u32 = 0;
pub const OGB_FOV_AXIS_SHORTER: u32 = 1;
pub const OGB_CONTROLS_BOUND: u32 = 1;
pub const OGB_CONTROLS_PRIMARY: u32 = 2;
pub const OGB_CONTROLS_CURSOR: u32 = 4;
pub const OGB_CONTROLS_DPAD_HELD: u32 = 8;
pub const OGB_CONTROLS_LEFT_ATTACK: u32 = 16;
pub const OGB_CONTROLS_RIGHT_ATTACK: u32 = 32;
pub const OGB_CONTROLS_HOLD_GUARD: u32 = 64;
pub const OGB_CONTROLS_TOGGLE_BLOCK_LOOK: u32 = 128;
pub const OGB_SCHEME_KEEP: u32 = 0;
pub const OGB_SCHEME_CAMERA_RELATIVE: u32 = 1;
pub const OGB_SCHEME_AIM_RELATIVE: u32 = 2;
pub const OGB_SCHEME_MOVE_RELATIVE_AIM: u32 = 3;
pub const OGB_SCHEME_AIM_RELATIVE_SWAPPED: u32 = 4;
pub const OGB_HUD_COMMAND_RECT: u32 = 1;
pub const OGB_HUD_COMMAND_LINE: u32 = 2;
pub const OGB_HUD_COMMAND_TEXT: u32 = 3;
pub const OGB_HUD_SMALL_FONT: u32 = 0;
pub const OGB_HUD_SCOREBOARD: u32 = 1;
pub const OGB_HUD_CONTROLS: u32 = 2;
pub const OGB_HUD_NOTICE: u32 = 4;
pub const OGB_HUD_COOP_HINT: u32 = 8;
pub const OGB_HUD_LEGEND_OPEN: u32 = 16;
pub const OGB_HUD_CAMERA_LOOK_ON: u32 = 32;
pub const OGB_HUD_LEGACY_STICK_SWAP: u32 = 64;
pub const OGB_HUD_STRING_LOCAL_PLAYER_LIMIT: u32 = 1;
pub const OGB_HUD_STRING_SESSION_FULL: u32 = 2;
pub const OGB_HUD_STRING_LOCAL_COOP_HINT: u32 = 3;
pub const OGB_EVENT_RINGOUT_DEATH: u32 = 1;
pub const OGB_EVENT_RESPAWN: u32 = 2;
pub const OGB_EVENT_HIT: u32 = 3;
pub const OGB_EVENT_PREDICTED: u32 = 0;
pub const OGB_EVENT_CONFIRMED: u32 = 1;
pub const OGB_EVENT_NEVER_CONFIRMED: u32 = 2;
pub const OGB_EVENT_WAS_PREDICTED: u32 = 1;
pub const OGB_COMMAND_START_MATCH: u32 = 1;
pub const OGB_COMMAND_STOP_MATCH: u32 = 2;
pub const OGB_COMMAND_SPAWN: u32 = 3;
pub const OGB_COMMAND_DESPAWN: u32 = 4;
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_peer_config"][::core::mem::size_of::<ogb_peer_config>() - 204usize];
    ["Alignment of ogb_peer_config"][::core::mem::align_of::<ogb_peer_config>() - 4usize];
    ["Offset of field: ogb_peer_config::struct_size"]
        [::core::mem::offset_of!(ogb_peer_config, struct_size) - 0usize];
    ["Offset of field: ogb_peer_config::abi_version"]
        [::core::mem::offset_of!(ogb_peer_config, abi_version) - 4usize];
    ["Offset of field: ogb_peer_config::role"]
        [::core::mem::offset_of!(ogb_peer_config, role) - 8usize];
    ["Offset of field: ogb_peer_config::bind_port"]
        [::core::mem::offset_of!(ogb_peer_config, bind_port) - 12usize];
    ["Offset of field: ogb_peer_config::server_port"]
        [::core::mem::offset_of!(ogb_peer_config, server_port) - 14usize];
    ["Offset of field: ogb_peer_config::bind_address"]
        [::core::mem::offset_of!(ogb_peer_config, bind_address) - 16usize];
    ["Offset of field: ogb_peer_config::server_address"]
        [::core::mem::offset_of!(ogb_peer_config, server_address) - 20usize];
    ["Offset of field: ogb_peer_config::build_identity_seed"]
        [::core::mem::offset_of!(ogb_peer_config, build_identity_seed) - 24usize];
    ["Offset of field: ogb_peer_config::floor_half_extents"]
        [::core::mem::offset_of!(ogb_peer_config, floor_half_extents) - 56usize];
    ["Offset of field: ogb_peer_config::floor_center"]
        [::core::mem::offset_of!(ogb_peer_config, floor_center) - 68usize];
    ["Offset of field: ogb_peer_config::spawn_point_count"]
        [::core::mem::offset_of!(ogb_peer_config, spawn_point_count) - 80usize];
    ["Offset of field: ogb_peer_config::spawn_points"]
        [::core::mem::offset_of!(ogb_peer_config, spawn_points) - 84usize];
    ["Offset of field: ogb_peer_config::has_kill_plane"]
        [::core::mem::offset_of!(ogb_peer_config, has_kill_plane) - 180usize];
    ["Offset of field: ogb_peer_config::kill_plane_height"]
        [::core::mem::offset_of!(ogb_peer_config, kill_plane_height) - 184usize];
    ["Offset of field: ogb_peer_config::max_players"]
        [::core::mem::offset_of!(ogb_peer_config, max_players) - 188usize];
    ["Offset of field: ogb_peer_config::max_local_players_per_connection"]
        [::core::mem::offset_of!(ogb_peer_config, max_local_players_per_connection) - 192usize];
    ["Offset of field: ogb_peer_config::seat_primary_on_connect"]
        [::core::mem::offset_of!(ogb_peer_config, seat_primary_on_connect) - 196usize];
    ["Offset of field: ogb_peer_config::reserved0"]
        [::core::mem::offset_of!(ogb_peer_config, reserved0) - 200usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_peer_info"][::core::mem::size_of::<ogb_peer_info>() - 32usize];
    ["Alignment of ogb_peer_info"][::core::mem::align_of::<ogb_peer_info>() - 4usize];
    ["Offset of field: ogb_peer_info::struct_size"]
        [::core::mem::offset_of!(ogb_peer_info, struct_size) - 0usize];
    ["Offset of field: ogb_peer_info::abi_version"]
        [::core::mem::offset_of!(ogb_peer_info, abi_version) - 4usize];
    ["Offset of field: ogb_peer_info::role"][::core::mem::offset_of!(ogb_peer_info, role) - 8usize];
    ["Offset of field: ogb_peer_info::phase"]
        [::core::mem::offset_of!(ogb_peer_info, phase) - 12usize];
    ["Offset of field: ogb_peer_info::link_state"]
        [::core::mem::offset_of!(ogb_peer_info, link_state) - 16usize];
    ["Offset of field: ogb_peer_info::disconnect_reason"]
        [::core::mem::offset_of!(ogb_peer_info, disconnect_reason) - 20usize];
    ["Offset of field: ogb_peer_info::bound_port"]
        [::core::mem::offset_of!(ogb_peer_info, bound_port) - 24usize];
    ["Offset of field: ogb_peer_info::reserved0"]
        [::core::mem::offset_of!(ogb_peer_info, reserved0) - 26usize];
    ["Offset of field: ogb_peer_info::own_sim_id"]
        [::core::mem::offset_of!(ogb_peer_info, own_sim_id) - 28usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_counters"][::core::mem::size_of::<ogb_counters>() - 112usize];
    ["Alignment of ogb_counters"][::core::mem::align_of::<ogb_counters>() - 8usize];
    ["Offset of field: ogb_counters::struct_size"]
        [::core::mem::offset_of!(ogb_counters, struct_size) - 0usize];
    ["Offset of field: ogb_counters::abi_version"]
        [::core::mem::offset_of!(ogb_counters, abi_version) - 4usize];
    ["Offset of field: ogb_counters::frames"]
        [::core::mem::offset_of!(ogb_counters, frames) - 8usize];
    ["Offset of field: ogb_counters::brawlers_registered"]
        [::core::mem::offset_of!(ogb_counters, brawlers_registered) - 16usize];
    ["Offset of field: ogb_counters::registration_refusals"]
        [::core::mem::offset_of!(ogb_counters, registration_refusals) - 20usize];
    ["Offset of field: ogb_counters::connections_joined"]
        [::core::mem::offset_of!(ogb_counters, connections_joined) - 24usize];
    ["Offset of field: ogb_counters::connections_left"]
        [::core::mem::offset_of!(ogb_counters, connections_left) - 28usize];
    ["Offset of field: ogb_counters::prediction_tick"]
        [::core::mem::offset_of!(ogb_counters, prediction_tick) - 32usize];
    ["Offset of field: ogb_counters::authority_tick"]
        [::core::mem::offset_of!(ogb_counters, authority_tick) - 36usize];
    ["Offset of field: ogb_counters::clock_stalls"]
        [::core::mem::offset_of!(ogb_counters, clock_stalls) - 40usize];
    ["Offset of field: ogb_counters::clock_skips"]
        [::core::mem::offset_of!(ogb_counters, clock_skips) - 44usize];
    ["Offset of field: ogb_counters::clock_hard_resyncs"]
        [::core::mem::offset_of!(ogb_counters, clock_hard_resyncs) - 48usize];
    ["Offset of field: ogb_counters::reserved0"]
        [::core::mem::offset_of!(ogb_counters, reserved0) - 52usize];
    ["Offset of field: ogb_counters::local_player_requests"]
        [::core::mem::offset_of!(ogb_counters, local_player_requests) - 56usize];
    ["Offset of field: ogb_counters::local_player_refusals"]
        [::core::mem::offset_of!(ogb_counters, local_player_refusals) - 60usize];
    ["Offset of field: ogb_counters::local_player_refusals_dropped"]
        [::core::mem::offset_of!(ogb_counters, local_player_refusals_dropped) - 64usize];
    ["Offset of field: ogb_counters::local_inputs_dropped"]
        [::core::mem::offset_of!(ogb_counters, local_inputs_dropped) - 68usize];
    ["Offset of field: ogb_counters::seats_free"]
        [::core::mem::offset_of!(ogb_counters, seats_free) - 72usize];
    ["Offset of field: ogb_counters::reserved1"]
        [::core::mem::offset_of!(ogb_counters, reserved1) - 76usize];
    ["Offset of field: ogb_counters::chunks_added"]
        [::core::mem::offset_of!(ogb_counters, chunks_added) - 80usize];
    ["Offset of field: ogb_counters::chunks_removed"]
        [::core::mem::offset_of!(ogb_counters, chunks_removed) - 84usize];
    ["Offset of field: ogb_counters::chunks_loaded"]
        [::core::mem::offset_of!(ogb_counters, chunks_loaded) - 88usize];
    ["Offset of field: ogb_counters::chunks_late"]
        [::core::mem::offset_of!(ogb_counters, chunks_late) - 92usize];
    ["Offset of field: ogb_counters::slot_collisions"]
        [::core::mem::offset_of!(ogb_counters, slot_collisions) - 96usize];
    ["Offset of field: ogb_counters::offers_refused"]
        [::core::mem::offset_of!(ogb_counters, offers_refused) - 100usize];
    ["Offset of field: ogb_counters::anchor_range_crossings"]
        [::core::mem::offset_of!(ogb_counters, anchor_range_crossings) - 104usize];
    ["Offset of field: ogb_counters::reserved2"]
        [::core::mem::offset_of!(ogb_counters, reserved2) - 108usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_brawler"][::core::mem::size_of::<ogb_brawler>() - 8usize];
    ["Alignment of ogb_brawler"][::core::mem::align_of::<ogb_brawler>() - 4usize];
    ["Offset of field: ogb_brawler::sim_id"][::core::mem::offset_of!(ogb_brawler, sim_id) - 0usize];
    ["Offset of field: ogb_brawler::local_index"]
        [::core::mem::offset_of!(ogb_brawler, local_index) - 4usize];
    ["Offset of field: ogb_brawler::is_local"]
        [::core::mem::offset_of!(ogb_brawler, is_local) - 5usize];
    ["Offset of field: ogb_brawler::reserved0"]
        [::core::mem::offset_of!(ogb_brawler, reserved0) - 6usize];
    ["Offset of field: ogb_brawler::reserved1"]
        [::core::mem::offset_of!(ogb_brawler, reserved1) - 7usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_pose"][::core::mem::size_of::<ogb_pose>() - 64usize];
    ["Alignment of ogb_pose"][::core::mem::align_of::<ogb_pose>() - 8usize];
    ["Offset of field: ogb_pose::sim_id"][::core::mem::offset_of!(ogb_pose, sim_id) - 0usize];
    ["Offset of field: ogb_pose::flags"][::core::mem::offset_of!(ogb_pose, flags) - 4usize];
    ["Offset of field: ogb_pose::local"][::core::mem::offset_of!(ogb_pose, local) - 8usize];
    ["Offset of field: ogb_pose::rotation"][::core::mem::offset_of!(ogb_pose, rotation) - 20usize];
    ["Offset of field: ogb_pose::reserved0"]
        [::core::mem::offset_of!(ogb_pose, reserved0) - 36usize];
    ["Offset of field: ogb_pose::world"][::core::mem::offset_of!(ogb_pose, world) - 40usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_scripted_input"][::core::mem::size_of::<ogb_scripted_input>() - 48usize];
    ["Alignment of ogb_scripted_input"][::core::mem::align_of::<ogb_scripted_input>() - 4usize];
    ["Offset of field: ogb_scripted_input::struct_size"]
        [::core::mem::offset_of!(ogb_scripted_input, struct_size) - 0usize];
    ["Offset of field: ogb_scripted_input::abi_version"]
        [::core::mem::offset_of!(ogb_scripted_input, abi_version) - 4usize];
    ["Offset of field: ogb_scripted_input::aim_direction"]
        [::core::mem::offset_of!(ogb_scripted_input, aim_direction) - 8usize];
    ["Offset of field: ogb_scripted_input::move_stick"]
        [::core::mem::offset_of!(ogb_scripted_input, move_stick) - 20usize];
    ["Offset of field: ogb_scripted_input::move_direction_world"]
        [::core::mem::offset_of!(ogb_scripted_input, move_direction_world) - 28usize];
    ["Offset of field: ogb_scripted_input::triggered_action_id"]
        [::core::mem::offset_of!(ogb_scripted_input, triggered_action_id) - 40usize];
    ["Offset of field: ogb_scripted_input::attack_left"]
        [::core::mem::offset_of!(ogb_scripted_input, attack_left) - 44usize];
    ["Offset of field: ogb_scripted_input::attack_right"]
        [::core::mem::offset_of!(ogb_scripted_input, attack_right) - 45usize];
    ["Offset of field: ogb_scripted_input::flags"]
        [::core::mem::offset_of!(ogb_scripted_input, flags) - 46usize];
    ["Offset of field: ogb_scripted_input::reserved0"]
        [::core::mem::offset_of!(ogb_scripted_input, reserved0) - 47usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_controls"][::core::mem::size_of::<ogb_controls>() - 80usize];
    ["Alignment of ogb_controls"][::core::mem::align_of::<ogb_controls>() - 4usize];
    ["Offset of field: ogb_controls::struct_size"]
        [::core::mem::offset_of!(ogb_controls, struct_size) - 0usize];
    ["Offset of field: ogb_controls::abi_version"]
        [::core::mem::offset_of!(ogb_controls, abi_version) - 4usize];
    ["Offset of field: ogb_controls::flags"][::core::mem::offset_of!(ogb_controls, flags) - 8usize];
    ["Offset of field: ogb_controls::scheme"]
        [::core::mem::offset_of!(ogb_controls, scheme) - 12usize];
    ["Offset of field: ogb_controls::move_keys"]
        [::core::mem::offset_of!(ogb_controls, move_keys) - 16usize];
    ["Offset of field: ogb_controls::left_stick"]
        [::core::mem::offset_of!(ogb_controls, left_stick) - 24usize];
    ["Offset of field: ogb_controls::right_stick"]
        [::core::mem::offset_of!(ogb_controls, right_stick) - 32usize];
    ["Offset of field: ogb_controls::look"][::core::mem::offset_of!(ogb_controls, look) - 40usize];
    ["Offset of field: ogb_controls::cursor_position"]
        [::core::mem::offset_of!(ogb_controls, cursor_position) - 48usize];
    ["Offset of field: ogb_controls::cursor_ray_origin"]
        [::core::mem::offset_of!(ogb_controls, cursor_ray_origin) - 56usize];
    ["Offset of field: ogb_controls::cursor_ray_direction"]
        [::core::mem::offset_of!(ogb_controls, cursor_ray_direction) - 68usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_pose_frame"][::core::mem::size_of::<ogb_pose_frame>() - 64usize];
    ["Alignment of ogb_pose_frame"][::core::mem::align_of::<ogb_pose_frame>() - 4usize];
    ["Offset of field: ogb_pose_frame::sim_id"]
        [::core::mem::offset_of!(ogb_pose_frame, sim_id) - 0usize];
    ["Offset of field: ogb_pose_frame::tint_index"]
        [::core::mem::offset_of!(ogb_pose_frame, tint_index) - 4usize];
    ["Offset of field: ogb_pose_frame::flags"]
        [::core::mem::offset_of!(ogb_pose_frame, flags) - 8usize];
    ["Offset of field: ogb_pose_frame::machine_state"]
        [::core::mem::offset_of!(ogb_pose_frame, machine_state) - 12usize];
    ["Offset of field: ogb_pose_frame::active_attack_sequence"]
        [::core::mem::offset_of!(ogb_pose_frame, active_attack_sequence) - 16usize];
    ["Offset of field: ogb_pose_frame::root"]
        [::core::mem::offset_of!(ogb_pose_frame, root) - 20usize];
    ["Offset of field: ogb_pose_frame::facing"]
        [::core::mem::offset_of!(ogb_pose_frame, facing) - 32usize];
    ["Offset of field: ogb_pose_frame::guard_up"]
        [::core::mem::offset_of!(ogb_pose_frame, guard_up) - 48usize];
    ["Offset of field: ogb_pose_frame::reserved0"]
        [::core::mem::offset_of!(ogb_pose_frame, reserved0) - 60usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_viz_command"][::core::mem::size_of::<ogb_viz_command>() - 12usize];
    ["Alignment of ogb_viz_command"][::core::mem::align_of::<ogb_viz_command>() - 4usize];
    ["Offset of field: ogb_viz_command::op"][::core::mem::offset_of!(ogb_viz_command, op) - 0usize];
    ["Offset of field: ogb_viz_command::owner"]
        [::core::mem::offset_of!(ogb_viz_command, owner) - 4usize];
    ["Offset of field: ogb_viz_command::index"]
        [::core::mem::offset_of!(ogb_viz_command, index) - 8usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_viz_vertex"][::core::mem::size_of::<ogb_viz_vertex>() - 16usize];
    ["Alignment of ogb_viz_vertex"][::core::mem::align_of::<ogb_viz_vertex>() - 4usize];
    ["Offset of field: ogb_viz_vertex::position"]
        [::core::mem::offset_of!(ogb_viz_vertex, position) - 0usize];
    ["Offset of field: ogb_viz_vertex::rgba"]
        [::core::mem::offset_of!(ogb_viz_vertex, rgba) - 12usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_viz_line"][::core::mem::size_of::<ogb_viz_line>() - 36usize];
    ["Alignment of ogb_viz_line"][::core::mem::align_of::<ogb_viz_line>() - 4usize];
    ["Offset of field: ogb_viz_line::start"][::core::mem::offset_of!(ogb_viz_line, start) - 0usize];
    ["Offset of field: ogb_viz_line::end"][::core::mem::offset_of!(ogb_viz_line, end) - 12usize];
    ["Offset of field: ogb_viz_line::thickness"]
        [::core::mem::offset_of!(ogb_viz_line, thickness) - 24usize];
    ["Offset of field: ogb_viz_line::color_id"]
        [::core::mem::offset_of!(ogb_viz_line, color_id) - 28usize];
    ["Offset of field: ogb_viz_line::rgba"][::core::mem::offset_of!(ogb_viz_line, rgba) - 32usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_viz_arc"][::core::mem::size_of::<ogb_viz_arc>() - 52usize];
    ["Alignment of ogb_viz_arc"][::core::mem::align_of::<ogb_viz_arc>() - 4usize];
    ["Offset of field: ogb_viz_arc::center"][::core::mem::offset_of!(ogb_viz_arc, center) - 0usize];
    ["Offset of field: ogb_viz_arc::direction"]
        [::core::mem::offset_of!(ogb_viz_arc, direction) - 12usize];
    ["Offset of field: ogb_viz_arc::radius"]
        [::core::mem::offset_of!(ogb_viz_arc, radius) - 24usize];
    ["Offset of field: ogb_viz_arc::half_angle"]
        [::core::mem::offset_of!(ogb_viz_arc, half_angle) - 28usize];
    ["Offset of field: ogb_viz_arc::thickness"]
        [::core::mem::offset_of!(ogb_viz_arc, thickness) - 32usize];
    ["Offset of field: ogb_viz_arc::color_id"]
        [::core::mem::offset_of!(ogb_viz_arc, color_id) - 36usize];
    ["Offset of field: ogb_viz_arc::rgba"][::core::mem::offset_of!(ogb_viz_arc, rgba) - 40usize];
    ["Offset of field: ogb_viz_arc::first_line"]
        [::core::mem::offset_of!(ogb_viz_arc, first_line) - 44usize];
    ["Offset of field: ogb_viz_arc::line_count"]
        [::core::mem::offset_of!(ogb_viz_arc, line_count) - 48usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_viz_batch"][::core::mem::size_of::<ogb_viz_batch>() - 24usize];
    ["Alignment of ogb_viz_batch"][::core::mem::align_of::<ogb_viz_batch>() - 4usize];
    ["Offset of field: ogb_viz_batch::first_vertex"]
        [::core::mem::offset_of!(ogb_viz_batch, first_vertex) - 0usize];
    ["Offset of field: ogb_viz_batch::vertex_count"]
        [::core::mem::offset_of!(ogb_viz_batch, vertex_count) - 4usize];
    ["Offset of field: ogb_viz_batch::first_index"]
        [::core::mem::offset_of!(ogb_viz_batch, first_index) - 8usize];
    ["Offset of field: ogb_viz_batch::index_count"]
        [::core::mem::offset_of!(ogb_viz_batch, index_count) - 12usize];
    ["Offset of field: ogb_viz_batch::color_id"]
        [::core::mem::offset_of!(ogb_viz_batch, color_id) - 16usize];
    ["Offset of field: ogb_viz_batch::rgba"]
        [::core::mem::offset_of!(ogb_viz_batch, rgba) - 20usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_viz_sphere"][::core::mem::size_of::<ogb_viz_sphere>() - 28usize];
    ["Alignment of ogb_viz_sphere"][::core::mem::align_of::<ogb_viz_sphere>() - 4usize];
    ["Offset of field: ogb_viz_sphere::center"]
        [::core::mem::offset_of!(ogb_viz_sphere, center) - 0usize];
    ["Offset of field: ogb_viz_sphere::radius"]
        [::core::mem::offset_of!(ogb_viz_sphere, radius) - 12usize];
    ["Offset of field: ogb_viz_sphere::color_id"]
        [::core::mem::offset_of!(ogb_viz_sphere, color_id) - 16usize];
    ["Offset of field: ogb_viz_sphere::lifetime"]
        [::core::mem::offset_of!(ogb_viz_sphere, lifetime) - 20usize];
    ["Offset of field: ogb_viz_sphere::rgba"]
        [::core::mem::offset_of!(ogb_viz_sphere, rgba) - 24usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_viz_point"][::core::mem::size_of::<ogb_viz_point>() - 12usize];
    ["Alignment of ogb_viz_point"][::core::mem::align_of::<ogb_viz_point>() - 4usize];
    ["Offset of field: ogb_viz_point::position"]
        [::core::mem::offset_of!(ogb_viz_point, position) - 0usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_viz_box"][::core::mem::size_of::<ogb_viz_box>() - 68usize];
    ["Alignment of ogb_viz_box"][::core::mem::align_of::<ogb_viz_box>() - 4usize];
    ["Offset of field: ogb_viz_box::position"]
        [::core::mem::offset_of!(ogb_viz_box, position) - 0usize];
    ["Offset of field: ogb_viz_box::rotation"]
        [::core::mem::offset_of!(ogb_viz_box, rotation) - 12usize];
    ["Offset of field: ogb_viz_box::extents"]
        [::core::mem::offset_of!(ogb_viz_box, extents) - 48usize];
    ["Offset of field: ogb_viz_box::color_id"]
        [::core::mem::offset_of!(ogb_viz_box, color_id) - 60usize];
    ["Offset of field: ogb_viz_box::rgba"][::core::mem::offset_of!(ogb_viz_box, rgba) - 64usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_viz_timed_sphere"][::core::mem::size_of::<ogb_viz_timed_sphere>() - 32usize];
    ["Alignment of ogb_viz_timed_sphere"][::core::mem::align_of::<ogb_viz_timed_sphere>() - 4usize];
    ["Offset of field: ogb_viz_timed_sphere::center"]
        [::core::mem::offset_of!(ogb_viz_timed_sphere, center) - 0usize];
    ["Offset of field: ogb_viz_timed_sphere::radius"]
        [::core::mem::offset_of!(ogb_viz_timed_sphere, radius) - 12usize];
    ["Offset of field: ogb_viz_timed_sphere::color_id"]
        [::core::mem::offset_of!(ogb_viz_timed_sphere, color_id) - 16usize];
    ["Offset of field: ogb_viz_timed_sphere::rgba"]
        [::core::mem::offset_of!(ogb_viz_timed_sphere, rgba) - 20usize];
    ["Offset of field: ogb_viz_timed_sphere::owner"]
        [::core::mem::offset_of!(ogb_viz_timed_sphere, owner) - 24usize];
    ["Offset of field: ogb_viz_timed_sphere::remaining_seconds"]
        [::core::mem::offset_of!(ogb_viz_timed_sphere, remaining_seconds) - 28usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_present"][::core::mem::size_of::<ogb_present>() - 168usize];
    ["Alignment of ogb_present"][::core::mem::align_of::<ogb_present>() - 8usize];
    ["Offset of field: ogb_present::struct_size"]
        [::core::mem::offset_of!(ogb_present, struct_size) - 0usize];
    ["Offset of field: ogb_present::abi_version"]
        [::core::mem::offset_of!(ogb_present, abi_version) - 4usize];
    ["Offset of field: ogb_present::poses"][::core::mem::offset_of!(ogb_present, poses) - 8usize];
    ["Offset of field: ogb_present::element_size"]
        [::core::mem::offset_of!(ogb_present, element_size) - 16usize];
    ["Offset of field: ogb_present::pose_count"]
        [::core::mem::offset_of!(ogb_present, pose_count) - 20usize];
    ["Offset of field: ogb_present::commands"]
        [::core::mem::offset_of!(ogb_present, commands) - 24usize];
    ["Offset of field: ogb_present::vertices"]
        [::core::mem::offset_of!(ogb_present, vertices) - 32usize];
    ["Offset of field: ogb_present::indices"]
        [::core::mem::offset_of!(ogb_present, indices) - 40usize];
    ["Offset of field: ogb_present::lines"][::core::mem::offset_of!(ogb_present, lines) - 48usize];
    ["Offset of field: ogb_present::arcs"][::core::mem::offset_of!(ogb_present, arcs) - 56usize];
    ["Offset of field: ogb_present::batches"]
        [::core::mem::offset_of!(ogb_present, batches) - 64usize];
    ["Offset of field: ogb_present::spheres"]
        [::core::mem::offset_of!(ogb_present, spheres) - 72usize];
    ["Offset of field: ogb_present::points"]
        [::core::mem::offset_of!(ogb_present, points) - 80usize];
    ["Offset of field: ogb_present::boxes"][::core::mem::offset_of!(ogb_present, boxes) - 88usize];
    ["Offset of field: ogb_present::timed_spheres"]
        [::core::mem::offset_of!(ogb_present, timed_spheres) - 96usize];
    ["Offset of field: ogb_present::command_count"]
        [::core::mem::offset_of!(ogb_present, command_count) - 104usize];
    ["Offset of field: ogb_present::vertex_count"]
        [::core::mem::offset_of!(ogb_present, vertex_count) - 108usize];
    ["Offset of field: ogb_present::index_count"]
        [::core::mem::offset_of!(ogb_present, index_count) - 112usize];
    ["Offset of field: ogb_present::line_count"]
        [::core::mem::offset_of!(ogb_present, line_count) - 116usize];
    ["Offset of field: ogb_present::arc_count"]
        [::core::mem::offset_of!(ogb_present, arc_count) - 120usize];
    ["Offset of field: ogb_present::batch_count"]
        [::core::mem::offset_of!(ogb_present, batch_count) - 124usize];
    ["Offset of field: ogb_present::sphere_count"]
        [::core::mem::offset_of!(ogb_present, sphere_count) - 128usize];
    ["Offset of field: ogb_present::point_count"]
        [::core::mem::offset_of!(ogb_present, point_count) - 132usize];
    ["Offset of field: ogb_present::box_count"]
        [::core::mem::offset_of!(ogb_present, box_count) - 136usize];
    ["Offset of field: ogb_present::timed_sphere_count"]
        [::core::mem::offset_of!(ogb_present, timed_sphere_count) - 140usize];
    ["Offset of field: ogb_present::overflow_count"]
        [::core::mem::offset_of!(ogb_present, overflow_count) - 144usize];
    ["Offset of field: ogb_present::viz_brawler_count"]
        [::core::mem::offset_of!(ogb_present, viz_brawler_count) - 148usize];
    ["Offset of field: ogb_present::viz_frame"]
        [::core::mem::offset_of!(ogb_present, viz_frame) - 152usize];
    ["Offset of field: ogb_present::overflow_total"]
        [::core::mem::offset_of!(ogb_present, overflow_total) - 160usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_humanoid_model_data"]
        [::core::mem::size_of::<ogb_humanoid_model_data>() - 72usize];
    ["Alignment of ogb_humanoid_model_data"]
        [::core::mem::align_of::<ogb_humanoid_model_data>() - 8usize];
    ["Offset of field: ogb_humanoid_model_data::struct_size"]
        [::core::mem::offset_of!(ogb_humanoid_model_data, struct_size) - 0usize];
    ["Offset of field: ogb_humanoid_model_data::abi_version"]
        [::core::mem::offset_of!(ogb_humanoid_model_data, abi_version) - 4usize];
    ["Offset of field: ogb_humanoid_model_data::positions"]
        [::core::mem::offset_of!(ogb_humanoid_model_data, positions) - 8usize];
    ["Offset of field: ogb_humanoid_model_data::normals"]
        [::core::mem::offset_of!(ogb_humanoid_model_data, normals) - 16usize];
    ["Offset of field: ogb_humanoid_model_data::uvs"]
        [::core::mem::offset_of!(ogb_humanoid_model_data, uvs) - 24usize];
    ["Offset of field: ogb_humanoid_model_data::tangents"]
        [::core::mem::offset_of!(ogb_humanoid_model_data, tangents) - 32usize];
    ["Offset of field: ogb_humanoid_model_data::indices"]
        [::core::mem::offset_of!(ogb_humanoid_model_data, indices) - 40usize];
    ["Offset of field: ogb_humanoid_model_data::vertex_count"]
        [::core::mem::offset_of!(ogb_humanoid_model_data, vertex_count) - 48usize];
    ["Offset of field: ogb_humanoid_model_data::index_count"]
        [::core::mem::offset_of!(ogb_humanoid_model_data, index_count) - 52usize];
    ["Offset of field: ogb_humanoid_model_data::root_to_model_offset"]
        [::core::mem::offset_of!(ogb_humanoid_model_data, root_to_model_offset) - 56usize];
    ["Offset of field: ogb_humanoid_model_data::reserved0"]
        [::core::mem::offset_of!(ogb_humanoid_model_data, reserved0) - 68usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_palette_data"][::core::mem::size_of::<ogb_palette_data>() - 240usize];
    ["Alignment of ogb_palette_data"][::core::mem::align_of::<ogb_palette_data>() - 4usize];
    ["Offset of field: ogb_palette_data::struct_size"]
        [::core::mem::offset_of!(ogb_palette_data, struct_size) - 0usize];
    ["Offset of field: ogb_palette_data::abi_version"]
        [::core::mem::offset_of!(ogb_palette_data, abi_version) - 4usize];
    ["Offset of field: ogb_palette_data::tint_count"]
        [::core::mem::offset_of!(ogb_palette_data, tint_count) - 8usize];
    ["Offset of field: ogb_palette_data::viz_color_count"]
        [::core::mem::offset_of!(ogb_palette_data, viz_color_count) - 12usize];
    ["Offset of field: ogb_palette_data::tints"]
        [::core::mem::offset_of!(ogb_palette_data, tints) - 16usize];
    ["Offset of field: ogb_palette_data::viz_colors"]
        [::core::mem::offset_of!(ogb_palette_data, viz_colors) - 176usize];
    ["Offset of field: ogb_palette_data::reserved0"]
        [::core::mem::offset_of!(ogb_palette_data, reserved0) - 236usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_camera_settings"][::core::mem::size_of::<ogb_camera_settings>() - 140usize];
    ["Alignment of ogb_camera_settings"][::core::mem::align_of::<ogb_camera_settings>() - 4usize];
    ["Offset of field: ogb_camera_settings::struct_size"]
        [::core::mem::offset_of!(ogb_camera_settings, struct_size) - 0usize];
    ["Offset of field: ogb_camera_settings::abi_version"]
        [::core::mem::offset_of!(ogb_camera_settings, abi_version) - 4usize];
    ["Offset of field: ogb_camera_settings::iso_pitch_deg"]
        [::core::mem::offset_of!(ogb_camera_settings, iso_pitch_deg) - 8usize];
    ["Offset of field: ogb_camera_settings::iso_yaw_deg"]
        [::core::mem::offset_of!(ogb_camera_settings, iso_yaw_deg) - 12usize];
    ["Offset of field: ogb_camera_settings::mouse_degrees_per_unit"]
        [::core::mem::offset_of!(ogb_camera_settings, mouse_degrees_per_unit) - 16usize];
    ["Offset of field: ogb_camera_settings::stick_deadzone"]
        [::core::mem::offset_of!(ogb_camera_settings, stick_deadzone) - 20usize];
    ["Offset of field: ogb_camera_settings::stick_exponent"]
        [::core::mem::offset_of!(ogb_camera_settings, stick_exponent) - 24usize];
    ["Offset of field: ogb_camera_settings::stick_yaw_deg_per_sec"]
        [::core::mem::offset_of!(ogb_camera_settings, stick_yaw_deg_per_sec) - 28usize];
    ["Offset of field: ogb_camera_settings::stick_pitch_deg_per_sec"]
        [::core::mem::offset_of!(ogb_camera_settings, stick_pitch_deg_per_sec) - 32usize];
    ["Offset of field: ogb_camera_settings::pitch_min_deg"]
        [::core::mem::offset_of!(ogb_camera_settings, pitch_min_deg) - 36usize];
    ["Offset of field: ogb_camera_settings::pitch_max_deg"]
        [::core::mem::offset_of!(ogb_camera_settings, pitch_max_deg) - 40usize];
    ["Offset of field: ogb_camera_settings::pull_yaw_degrees_per_e_fold"]
        [::core::mem::offset_of!(ogb_camera_settings, pull_yaw_degrees_per_e_fold) - 44usize];
    ["Offset of field: ogb_camera_settings::pull_max_deg_per_sec"]
        [::core::mem::offset_of!(ogb_camera_settings, pull_max_deg_per_sec) - 48usize];
    ["Offset of field: ogb_camera_settings::dominance_ratio"]
        [::core::mem::offset_of!(ogb_camera_settings, dominance_ratio) - 52usize];
    ["Offset of field: ogb_camera_settings::vertical_intent_deg_per_sec"]
        [::core::mem::offset_of!(ogb_camera_settings, vertical_intent_deg_per_sec) - 56usize];
    ["Offset of field: ogb_camera_settings::vertical_holdoff_seconds"]
        [::core::mem::offset_of!(ogb_camera_settings, vertical_holdoff_seconds) - 60usize];
    ["Offset of field: ogb_camera_settings::invert_mouse_x"]
        [::core::mem::offset_of!(ogb_camera_settings, invert_mouse_x) - 64usize];
    ["Offset of field: ogb_camera_settings::invert_mouse_y"]
        [::core::mem::offset_of!(ogb_camera_settings, invert_mouse_y) - 68usize];
    ["Offset of field: ogb_camera_settings::invert_stick_y"]
        [::core::mem::offset_of!(ogb_camera_settings, invert_stick_y) - 72usize];
    ["Offset of field: ogb_camera_settings::mouse_sens"]
        [::core::mem::offset_of!(ogb_camera_settings, mouse_sens) - 76usize];
    ["Offset of field: ogb_camera_settings::stick_sens"]
        [::core::mem::offset_of!(ogb_camera_settings, stick_sens) - 80usize];
    ["Offset of field: ogb_camera_settings::boom_length_at_target_pitch_cm"]
        [::core::mem::offset_of!(ogb_camera_settings, boom_length_at_target_pitch_cm) - 84usize];
    ["Offset of field: ogb_camera_settings::boom_length_at_horizon_cm"]
        [::core::mem::offset_of!(ogb_camera_settings, boom_length_at_horizon_cm) - 88usize];
    ["Offset of field: ogb_camera_settings::fov_deg"]
        [::core::mem::offset_of!(ogb_camera_settings, fov_deg) - 92usize];
    ["Offset of field: ogb_camera_settings::fov_axis"]
        [::core::mem::offset_of!(ogb_camera_settings, fov_axis) - 96usize];
    ["Offset of field: ogb_camera_settings::fov_deg_at_horizon"]
        [::core::mem::offset_of!(ogb_camera_settings, fov_deg_at_horizon) - 100usize];
    ["Offset of field: ogb_camera_settings::return_deg_per_sec"]
        [::core::mem::offset_of!(ogb_camera_settings, return_deg_per_sec) - 104usize];
    ["Offset of field: ogb_camera_settings::slope_pitch_min_deg"]
        [::core::mem::offset_of!(ogb_camera_settings, slope_pitch_min_deg) - 108usize];
    ["Offset of field: ogb_camera_settings::slope_pitch_max_deg"]
        [::core::mem::offset_of!(ogb_camera_settings, slope_pitch_max_deg) - 112usize];
    ["Offset of field: ogb_camera_settings::slope_yaw_deg_per_sec"]
        [::core::mem::offset_of!(ogb_camera_settings, slope_yaw_deg_per_sec) - 116usize];
    ["Offset of field: ogb_camera_settings::slope_yaw_dwell_seconds"]
        [::core::mem::offset_of!(ogb_camera_settings, slope_yaw_dwell_seconds) - 120usize];
    ["Offset of field: ogb_camera_settings::slope_yaw_ease_seconds"]
        [::core::mem::offset_of!(ogb_camera_settings, slope_yaw_ease_seconds) - 124usize];
    ["Offset of field: ogb_camera_settings::slope_yaw_accel_deg_per_sec2"]
        [::core::mem::offset_of!(ogb_camera_settings, slope_yaw_accel_deg_per_sec2) - 128usize];
    ["Offset of field: ogb_camera_settings::probe_radius_metres"]
        [::core::mem::offset_of!(ogb_camera_settings, probe_radius_metres) - 132usize];
    ["Offset of field: ogb_camera_settings::collision_test"]
        [::core::mem::offset_of!(ogb_camera_settings, collision_test) - 136usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_camera_view"][::core::mem::size_of::<ogb_camera_view>() - 96usize];
    ["Alignment of ogb_camera_view"][::core::mem::align_of::<ogb_camera_view>() - 4usize];
    ["Offset of field: ogb_camera_view::struct_size"]
        [::core::mem::offset_of!(ogb_camera_view, struct_size) - 0usize];
    ["Offset of field: ogb_camera_view::abi_version"]
        [::core::mem::offset_of!(ogb_camera_view, abi_version) - 4usize];
    ["Offset of field: ogb_camera_view::mode"]
        [::core::mem::offset_of!(ogb_camera_view, mode) - 8usize];
    ["Offset of field: ogb_camera_view::flags"]
        [::core::mem::offset_of!(ogb_camera_view, flags) - 12usize];
    ["Offset of field: ogb_camera_view::sim_id"]
        [::core::mem::offset_of!(ogb_camera_view, sim_id) - 16usize];
    ["Offset of field: ogb_camera_view::vertical_fov"]
        [::core::mem::offset_of!(ogb_camera_view, vertical_fov) - 20usize];
    ["Offset of field: ogb_camera_view::horizontal_fov_deg"]
        [::core::mem::offset_of!(ogb_camera_view, horizontal_fov_deg) - 24usize];
    ["Offset of field: ogb_camera_view::boom_length_metres"]
        [::core::mem::offset_of!(ogb_camera_view, boom_length_metres) - 28usize];
    ["Offset of field: ogb_camera_view::view_pitch_deg"]
        [::core::mem::offset_of!(ogb_camera_view, view_pitch_deg) - 32usize];
    ["Offset of field: ogb_camera_view::view_yaw_deg"]
        [::core::mem::offset_of!(ogb_camera_view, view_yaw_deg) - 36usize];
    ["Offset of field: ogb_camera_view::pivot"]
        [::core::mem::offset_of!(ogb_camera_view, pivot) - 40usize];
    ["Offset of field: ogb_camera_view::eye"]
        [::core::mem::offset_of!(ogb_camera_view, eye) - 52usize];
    ["Offset of field: ogb_camera_view::desired_eye"]
        [::core::mem::offset_of!(ogb_camera_view, desired_eye) - 64usize];
    ["Offset of field: ogb_camera_view::rotation"]
        [::core::mem::offset_of!(ogb_camera_view, rotation) - 76usize];
    ["Offset of field: ogb_camera_view::reserved0"]
        [::core::mem::offset_of!(ogb_camera_view, reserved0) - 92usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_world_chunk"][::core::mem::size_of::<ogb_world_chunk>() - 32usize];
    ["Alignment of ogb_world_chunk"][::core::mem::align_of::<ogb_world_chunk>() - 8usize];
    ["Offset of field: ogb_world_chunk::cx"][::core::mem::offset_of!(ogb_world_chunk, cx) - 0usize];
    ["Offset of field: ogb_world_chunk::cz"][::core::mem::offset_of!(ogb_world_chunk, cz) - 4usize];
    ["Offset of field: ogb_world_chunk::i0"][::core::mem::offset_of!(ogb_world_chunk, i0) - 8usize];
    ["Offset of field: ogb_world_chunk::j0"]
        [::core::mem::offset_of!(ogb_world_chunk, j0) - 16usize];
    ["Offset of field: ogb_world_chunk::cols"]
        [::core::mem::offset_of!(ogb_world_chunk, cols) - 24usize];
    ["Offset of field: ogb_world_chunk::rows"]
        [::core::mem::offset_of!(ogb_world_chunk, rows) - 28usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_world_wanted"][::core::mem::size_of::<ogb_world_wanted>() - 32usize];
    ["Alignment of ogb_world_wanted"][::core::mem::align_of::<ogb_world_wanted>() - 8usize];
    ["Offset of field: ogb_world_wanted::struct_size"]
        [::core::mem::offset_of!(ogb_world_wanted, struct_size) - 0usize];
    ["Offset of field: ogb_world_wanted::abi_version"]
        [::core::mem::offset_of!(ogb_world_wanted, abi_version) - 4usize];
    ["Offset of field: ogb_world_wanted::chunks"]
        [::core::mem::offset_of!(ogb_world_wanted, chunks) - 8usize];
    ["Offset of field: ogb_world_wanted::element_size"]
        [::core::mem::offset_of!(ogb_world_wanted, element_size) - 16usize];
    ["Offset of field: ogb_world_wanted::capacity"]
        [::core::mem::offset_of!(ogb_world_wanted, capacity) - 20usize];
    ["Offset of field: ogb_world_wanted::count"]
        [::core::mem::offset_of!(ogb_world_wanted, count) - 24usize];
    ["Offset of field: ogb_world_wanted::reserved0"]
        [::core::mem::offset_of!(ogb_world_wanted, reserved0) - 28usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_world_offer"][::core::mem::size_of::<ogb_world_offer>() - 80usize];
    ["Alignment of ogb_world_offer"][::core::mem::align_of::<ogb_world_offer>() - 8usize];
    ["Offset of field: ogb_world_offer::struct_size"]
        [::core::mem::offset_of!(ogb_world_offer, struct_size) - 0usize];
    ["Offset of field: ogb_world_offer::abi_version"]
        [::core::mem::offset_of!(ogb_world_offer, abi_version) - 4usize];
    ["Offset of field: ogb_world_offer::cx"][::core::mem::offset_of!(ogb_world_offer, cx) - 8usize];
    ["Offset of field: ogb_world_offer::cz"]
        [::core::mem::offset_of!(ogb_world_offer, cz) - 12usize];
    ["Offset of field: ogb_world_offer::cells"]
        [::core::mem::offset_of!(ogb_world_offer, cells) - 16usize];
    ["Offset of field: ogb_world_offer::height_encoding"]
        [::core::mem::offset_of!(ogb_world_offer, height_encoding) - 20usize];
    ["Offset of field: ogb_world_offer::spacing"]
        [::core::mem::offset_of!(ogb_world_offer, spacing) - 24usize];
    ["Offset of field: ogb_world_offer::sample_count"]
        [::core::mem::offset_of!(ogb_world_offer, sample_count) - 28usize];
    ["Offset of field: ogb_world_offer::heights_f32"]
        [::core::mem::offset_of!(ogb_world_offer, heights_f32) - 32usize];
    ["Offset of field: ogb_world_offer::heights_u16"]
        [::core::mem::offset_of!(ogb_world_offer, heights_u16) - 40usize];
    ["Offset of field: ogb_world_offer::u16_scale"]
        [::core::mem::offset_of!(ogb_world_offer, u16_scale) - 48usize];
    ["Offset of field: ogb_world_offer::u16_offset"]
        [::core::mem::offset_of!(ogb_world_offer, u16_offset) - 56usize];
    ["Offset of field: ogb_world_offer::holes"]
        [::core::mem::offset_of!(ogb_world_offer, holes) - 64usize];
    ["Offset of field: ogb_world_offer::content_hash"]
        [::core::mem::offset_of!(ogb_world_offer, content_hash) - 72usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_world_manifest"][::core::mem::size_of::<ogb_world_manifest>() - 144usize];
    ["Alignment of ogb_world_manifest"][::core::mem::align_of::<ogb_world_manifest>() - 8usize];
    ["Offset of field: ogb_world_manifest::struct_size"]
        [::core::mem::offset_of!(ogb_world_manifest, struct_size) - 0usize];
    ["Offset of field: ogb_world_manifest::abi_version"]
        [::core::mem::offset_of!(ogb_world_manifest, abi_version) - 4usize];
    ["Offset of field: ogb_world_manifest::anchor"]
        [::core::mem::offset_of!(ogb_world_manifest, anchor) - 8usize];
    ["Offset of field: ogb_world_manifest::lattice_origin_x"]
        [::core::mem::offset_of!(ogb_world_manifest, lattice_origin_x) - 32usize];
    ["Offset of field: ogb_world_manifest::lattice_origin_z"]
        [::core::mem::offset_of!(ogb_world_manifest, lattice_origin_z) - 40usize];
    ["Offset of field: ogb_world_manifest::u16_scale"]
        [::core::mem::offset_of!(ogb_world_manifest, u16_scale) - 48usize];
    ["Offset of field: ogb_world_manifest::u16_offset"]
        [::core::mem::offset_of!(ogb_world_manifest, u16_offset) - 56usize];
    ["Offset of field: ogb_world_manifest::spacing"]
        [::core::mem::offset_of!(ogb_world_manifest, spacing) - 64usize];
    ["Offset of field: ogb_world_manifest::cells_per_chunk"]
        [::core::mem::offset_of!(ogb_world_manifest, cells_per_chunk) - 68usize];
    ["Offset of field: ogb_world_manifest::min_height"]
        [::core::mem::offset_of!(ogb_world_manifest, min_height) - 72usize];
    ["Offset of field: ogb_world_manifest::max_height"]
        [::core::mem::offset_of!(ogb_world_manifest, max_height) - 76usize];
    ["Offset of field: ogb_world_manifest::height_encoding"]
        [::core::mem::offset_of!(ogb_world_manifest, height_encoding) - 80usize];
    ["Offset of field: ogb_world_manifest::grid_k"]
        [::core::mem::offset_of!(ogb_world_manifest, grid_k) - 84usize];
    ["Offset of field: ogb_world_manifest::bodies_per_slot"]
        [::core::mem::offset_of!(ogb_world_manifest, bodies_per_slot) - 88usize];
    ["Offset of field: ogb_world_manifest::kill_plane_margin"]
        [::core::mem::offset_of!(ogb_world_manifest, kill_plane_margin) - 92usize];
    ["Offset of field: ogb_world_manifest::client_lead_ticks"]
        [::core::mem::offset_of!(ogb_world_manifest, client_lead_ticks) - 96usize];
    ["Offset of field: ogb_world_manifest::input_delay_ticks"]
        [::core::mem::offset_of!(ogb_world_manifest, input_delay_ticks) - 100usize];
    ["Offset of field: ogb_world_manifest::margin_ticks"]
        [::core::mem::offset_of!(ogb_world_manifest, margin_ticks) - 104usize];
    ["Offset of field: ogb_world_manifest::anchor_range_metres"]
        [::core::mem::offset_of!(ogb_world_manifest, anchor_range_metres) - 108usize];
    ["Offset of field: ogb_world_manifest::provider_identity"]
        [::core::mem::offset_of!(ogb_world_manifest, provider_identity) - 112usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_world_released"][::core::mem::size_of::<ogb_world_released>() - 32usize];
    ["Alignment of ogb_world_released"][::core::mem::align_of::<ogb_world_released>() - 8usize];
    ["Offset of field: ogb_world_released::struct_size"]
        [::core::mem::offset_of!(ogb_world_released, struct_size) - 0usize];
    ["Offset of field: ogb_world_released::abi_version"]
        [::core::mem::offset_of!(ogb_world_released, abi_version) - 4usize];
    ["Offset of field: ogb_world_released::chunks"]
        [::core::mem::offset_of!(ogb_world_released, chunks) - 8usize];
    ["Offset of field: ogb_world_released::element_size"]
        [::core::mem::offset_of!(ogb_world_released, element_size) - 16usize];
    ["Offset of field: ogb_world_released::capacity"]
        [::core::mem::offset_of!(ogb_world_released, capacity) - 20usize];
    ["Offset of field: ogb_world_released::count"]
        [::core::mem::offset_of!(ogb_world_released, count) - 24usize];
    ["Offset of field: ogb_world_released::reserved0"]
        [::core::mem::offset_of!(ogb_world_released, reserved0) - 28usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_local_player"][::core::mem::size_of::<ogb_local_player>() - 16usize];
    ["Alignment of ogb_local_player"][::core::mem::align_of::<ogb_local_player>() - 4usize];
    ["Offset of field: ogb_local_player::state"]
        [::core::mem::offset_of!(ogb_local_player, state) - 0usize];
    ["Offset of field: ogb_local_player::sim_id"]
        [::core::mem::offset_of!(ogb_local_player, sim_id) - 4usize];
    ["Offset of field: ogb_local_player::last_refusal"]
        [::core::mem::offset_of!(ogb_local_player, last_refusal) - 8usize];
    ["Offset of field: ogb_local_player::refusal_serial"]
        [::core::mem::offset_of!(ogb_local_player, refusal_serial) - 12usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_text_measure"][::core::mem::size_of::<ogb_text_measure>() - 16usize];
    ["Alignment of ogb_text_measure"][::core::mem::align_of::<ogb_text_measure>() - 8usize];
    ["Offset of field: ogb_text_measure::ctx"]
        [::core::mem::offset_of!(ogb_text_measure, ctx) - 0usize];
    ["Offset of field: ogb_text_measure::measure"]
        [::core::mem::offset_of!(ogb_text_measure, measure) - 8usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_hud_color"][::core::mem::size_of::<ogb_hud_color>() - 16usize];
    ["Alignment of ogb_hud_color"][::core::mem::align_of::<ogb_hud_color>() - 4usize];
    ["Offset of field: ogb_hud_color::r"][::core::mem::offset_of!(ogb_hud_color, r) - 0usize];
    ["Offset of field: ogb_hud_color::g"][::core::mem::offset_of!(ogb_hud_color, g) - 4usize];
    ["Offset of field: ogb_hud_color::b"][::core::mem::offset_of!(ogb_hud_color, b) - 8usize];
    ["Offset of field: ogb_hud_color::a"][::core::mem::offset_of!(ogb_hud_color, a) - 12usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_hud_command"][::core::mem::size_of::<ogb_hud_command>() - 8usize];
    ["Alignment of ogb_hud_command"][::core::mem::align_of::<ogb_hud_command>() - 4usize];
    ["Offset of field: ogb_hud_command::kind"]
        [::core::mem::offset_of!(ogb_hud_command, kind) - 0usize];
    ["Offset of field: ogb_hud_command::reserved0"]
        [::core::mem::offset_of!(ogb_hud_command, reserved0) - 1usize];
    ["Offset of field: ogb_hud_command::index"]
        [::core::mem::offset_of!(ogb_hud_command, index) - 4usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_hud_rect"][::core::mem::size_of::<ogb_hud_rect>() - 32usize];
    ["Alignment of ogb_hud_rect"][::core::mem::align_of::<ogb_hud_rect>() - 4usize];
    ["Offset of field: ogb_hud_rect::x"][::core::mem::offset_of!(ogb_hud_rect, x) - 0usize];
    ["Offset of field: ogb_hud_rect::y"][::core::mem::offset_of!(ogb_hud_rect, y) - 4usize];
    ["Offset of field: ogb_hud_rect::width"][::core::mem::offset_of!(ogb_hud_rect, width) - 8usize];
    ["Offset of field: ogb_hud_rect::height"]
        [::core::mem::offset_of!(ogb_hud_rect, height) - 12usize];
    ["Offset of field: ogb_hud_rect::color"]
        [::core::mem::offset_of!(ogb_hud_rect, color) - 16usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_hud_line"][::core::mem::size_of::<ogb_hud_line>() - 36usize];
    ["Alignment of ogb_hud_line"][::core::mem::align_of::<ogb_hud_line>() - 4usize];
    ["Offset of field: ogb_hud_line::start_x"]
        [::core::mem::offset_of!(ogb_hud_line, start_x) - 0usize];
    ["Offset of field: ogb_hud_line::start_y"]
        [::core::mem::offset_of!(ogb_hud_line, start_y) - 4usize];
    ["Offset of field: ogb_hud_line::end_x"][::core::mem::offset_of!(ogb_hud_line, end_x) - 8usize];
    ["Offset of field: ogb_hud_line::end_y"]
        [::core::mem::offset_of!(ogb_hud_line, end_y) - 12usize];
    ["Offset of field: ogb_hud_line::thickness"]
        [::core::mem::offset_of!(ogb_hud_line, thickness) - 16usize];
    ["Offset of field: ogb_hud_line::color"]
        [::core::mem::offset_of!(ogb_hud_line, color) - 20usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_hud_text"][::core::mem::size_of::<ogb_hud_text>() - 40usize];
    ["Alignment of ogb_hud_text"][::core::mem::align_of::<ogb_hud_text>() - 4usize];
    ["Offset of field: ogb_hud_text::x"][::core::mem::offset_of!(ogb_hud_text, x) - 0usize];
    ["Offset of field: ogb_hud_text::y"][::core::mem::offset_of!(ogb_hud_text, y) - 4usize];
    ["Offset of field: ogb_hud_text::scale"][::core::mem::offset_of!(ogb_hud_text, scale) - 8usize];
    ["Offset of field: ogb_hud_text::color"]
        [::core::mem::offset_of!(ogb_hud_text, color) - 12usize];
    ["Offset of field: ogb_hud_text::font"][::core::mem::offset_of!(ogb_hud_text, font) - 28usize];
    ["Offset of field: ogb_hud_text::text_offset"]
        [::core::mem::offset_of!(ogb_hud_text, text_offset) - 32usize];
    ["Offset of field: ogb_hud_text::text_length"]
        [::core::mem::offset_of!(ogb_hud_text, text_length) - 36usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_hud_list"][::core::mem::size_of::<ogb_hud_list>() - 80usize];
    ["Alignment of ogb_hud_list"][::core::mem::align_of::<ogb_hud_list>() - 8usize];
    ["Offset of field: ogb_hud_list::struct_size"]
        [::core::mem::offset_of!(ogb_hud_list, struct_size) - 0usize];
    ["Offset of field: ogb_hud_list::abi_version"]
        [::core::mem::offset_of!(ogb_hud_list, abi_version) - 4usize];
    ["Offset of field: ogb_hud_list::commands"]
        [::core::mem::offset_of!(ogb_hud_list, commands) - 8usize];
    ["Offset of field: ogb_hud_list::rects"]
        [::core::mem::offset_of!(ogb_hud_list, rects) - 16usize];
    ["Offset of field: ogb_hud_list::lines"]
        [::core::mem::offset_of!(ogb_hud_list, lines) - 24usize];
    ["Offset of field: ogb_hud_list::texts"]
        [::core::mem::offset_of!(ogb_hud_list, texts) - 32usize];
    ["Offset of field: ogb_hud_list::text_bytes"]
        [::core::mem::offset_of!(ogb_hud_list, text_bytes) - 40usize];
    ["Offset of field: ogb_hud_list::command_count"]
        [::core::mem::offset_of!(ogb_hud_list, command_count) - 48usize];
    ["Offset of field: ogb_hud_list::rect_count"]
        [::core::mem::offset_of!(ogb_hud_list, rect_count) - 52usize];
    ["Offset of field: ogb_hud_list::line_count"]
        [::core::mem::offset_of!(ogb_hud_list, line_count) - 56usize];
    ["Offset of field: ogb_hud_list::text_count"]
        [::core::mem::offset_of!(ogb_hud_list, text_count) - 60usize];
    ["Offset of field: ogb_hud_list::text_byte_count"]
        [::core::mem::offset_of!(ogb_hud_list, text_byte_count) - 64usize];
    ["Offset of field: ogb_hud_list::measure_calls"]
        [::core::mem::offset_of!(ogb_hud_list, measure_calls) - 68usize];
    ["Offset of field: ogb_hud_list::hash"][::core::mem::offset_of!(ogb_hud_list, hash) - 72usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_hud_row"][::core::mem::size_of::<ogb_hud_row>() - 28usize];
    ["Alignment of ogb_hud_row"][::core::mem::align_of::<ogb_hud_row>() - 4usize];
    ["Offset of field: ogb_hud_row::sim_id"][::core::mem::offset_of!(ogb_hud_row, sim_id) - 0usize];
    ["Offset of field: ogb_hud_row::score"][::core::mem::offset_of!(ogb_hud_row, score) - 4usize];
    ["Offset of field: ogb_hud_row::ticks_until_respawn"]
        [::core::mem::offset_of!(ogb_hud_row, ticks_until_respawn) - 8usize];
    ["Offset of field: ogb_hud_row::is_dead"]
        [::core::mem::offset_of!(ogb_hud_row, is_dead) - 12usize];
    ["Offset of field: ogb_hud_row::reserved0"]
        [::core::mem::offset_of!(ogb_hud_row, reserved0) - 13usize];
    ["Offset of field: ogb_hud_row::swatch"]
        [::core::mem::offset_of!(ogb_hud_row, swatch) - 16usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_match_hud"][::core::mem::size_of::<ogb_match_hud>() - 88usize];
    ["Alignment of ogb_match_hud"][::core::mem::align_of::<ogb_match_hud>() - 8usize];
    ["Offset of field: ogb_match_hud::struct_size"]
        [::core::mem::offset_of!(ogb_match_hud, struct_size) - 0usize];
    ["Offset of field: ogb_match_hud::abi_version"]
        [::core::mem::offset_of!(ogb_match_hud, abi_version) - 4usize];
    ["Offset of field: ogb_match_hud::flags"]
        [::core::mem::offset_of!(ogb_match_hud, flags) - 8usize];
    ["Offset of field: ogb_match_hud::scheme"]
        [::core::mem::offset_of!(ogb_match_hud, scheme) - 12usize];
    ["Offset of field: ogb_match_hud::camera_mode"]
        [::core::mem::offset_of!(ogb_match_hud, camera_mode) - 16usize];
    ["Offset of field: ogb_match_hud::canvas_width"]
        [::core::mem::offset_of!(ogb_match_hud, canvas_width) - 20usize];
    ["Offset of field: ogb_match_hud::canvas_height"]
        [::core::mem::offset_of!(ogb_match_hud, canvas_height) - 24usize];
    ["Offset of field: ogb_match_hud::join_screen_scale"]
        [::core::mem::offset_of!(ogb_match_hud, join_screen_scale) - 28usize];
    ["Offset of field: ogb_match_hud::scoreboard_scale"]
        [::core::mem::offset_of!(ogb_match_hud, scoreboard_scale) - 32usize];
    ["Offset of field: ogb_match_hud::scoreboard_background_alpha"]
        [::core::mem::offset_of!(ogb_match_hud, scoreboard_background_alpha) - 36usize];
    ["Offset of field: ogb_match_hud::controls_scale"]
        [::core::mem::offset_of!(ogb_match_hud, controls_scale) - 40usize];
    ["Offset of field: ogb_match_hud::controls_background_alpha"]
        [::core::mem::offset_of!(ogb_match_hud, controls_background_alpha) - 44usize];
    ["Offset of field: ogb_match_hud::rows"]
        [::core::mem::offset_of!(ogb_match_hud, rows) - 48usize];
    ["Offset of field: ogb_match_hud::row_element_size"]
        [::core::mem::offset_of!(ogb_match_hud, row_element_size) - 56usize];
    ["Offset of field: ogb_match_hud::row_count"]
        [::core::mem::offset_of!(ogb_match_hud, row_count) - 60usize];
    ["Offset of field: ogb_match_hud::notice"]
        [::core::mem::offset_of!(ogb_match_hud, notice) - 64usize];
    ["Offset of field: ogb_match_hud::notice_length"]
        [::core::mem::offset_of!(ogb_match_hud, notice_length) - 72usize];
    ["Offset of field: ogb_match_hud::hint_length"]
        [::core::mem::offset_of!(ogb_match_hud, hint_length) - 76usize];
    ["Offset of field: ogb_match_hud::hint"]
        [::core::mem::offset_of!(ogb_match_hud, hint) - 80usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_hud_settings"][::core::mem::size_of::<ogb_hud_settings>() - 40usize];
    ["Alignment of ogb_hud_settings"][::core::mem::align_of::<ogb_hud_settings>() - 4usize];
    ["Offset of field: ogb_hud_settings::struct_size"]
        [::core::mem::offset_of!(ogb_hud_settings, struct_size) - 0usize];
    ["Offset of field: ogb_hud_settings::abi_version"]
        [::core::mem::offset_of!(ogb_hud_settings, abi_version) - 4usize];
    ["Offset of field: ogb_hud_settings::flags"]
        [::core::mem::offset_of!(ogb_hud_settings, flags) - 8usize];
    ["Offset of field: ogb_hud_settings::canvas_width"]
        [::core::mem::offset_of!(ogb_hud_settings, canvas_width) - 12usize];
    ["Offset of field: ogb_hud_settings::canvas_height"]
        [::core::mem::offset_of!(ogb_hud_settings, canvas_height) - 16usize];
    ["Offset of field: ogb_hud_settings::join_screen_scale"]
        [::core::mem::offset_of!(ogb_hud_settings, join_screen_scale) - 20usize];
    ["Offset of field: ogb_hud_settings::scoreboard_scale"]
        [::core::mem::offset_of!(ogb_hud_settings, scoreboard_scale) - 24usize];
    ["Offset of field: ogb_hud_settings::scoreboard_background_alpha"]
        [::core::mem::offset_of!(ogb_hud_settings, scoreboard_background_alpha) - 28usize];
    ["Offset of field: ogb_hud_settings::controls_scale"]
        [::core::mem::offset_of!(ogb_hud_settings, controls_scale) - 32usize];
    ["Offset of field: ogb_hud_settings::controls_background_alpha"]
        [::core::mem::offset_of!(ogb_hud_settings, controls_background_alpha) - 36usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_event"][::core::mem::size_of::<ogb_event>() - 64usize];
    ["Alignment of ogb_event"][::core::mem::align_of::<ogb_event>() - 8usize];
    ["Offset of field: ogb_event::tick"][::core::mem::offset_of!(ogb_event, tick) - 0usize];
    ["Offset of field: ogb_event::kind"][::core::mem::offset_of!(ogb_event, kind) - 4usize];
    ["Offset of field: ogb_event::sim_id"][::core::mem::offset_of!(ogb_event, sim_id) - 8usize];
    ["Offset of field: ogb_event::other_id"]
        [::core::mem::offset_of!(ogb_event, other_id) - 12usize];
    ["Offset of field: ogb_event::confirmed"]
        [::core::mem::offset_of!(ogb_event, confirmed) - 16usize];
    ["Offset of field: ogb_event::flags"][::core::mem::offset_of!(ogb_event, flags) - 20usize];
    ["Offset of field: ogb_event::local"][::core::mem::offset_of!(ogb_event, local) - 24usize];
    ["Offset of field: ogb_event::observed_tick"]
        [::core::mem::offset_of!(ogb_event, observed_tick) - 36usize];
    ["Offset of field: ogb_event::world"][::core::mem::offset_of!(ogb_event, world) - 40usize];
};
#[allow(clippy::unnecessary_operation, clippy::identity_op)]
const _: () = {
    ["Size of ogb_command"][::core::mem::size_of::<ogb_command>() - 24usize];
    ["Alignment of ogb_command"][::core::mem::align_of::<ogb_command>() - 4usize];
    ["Offset of field: ogb_command::struct_size"]
        [::core::mem::offset_of!(ogb_command, struct_size) - 0usize];
    ["Offset of field: ogb_command::abi_version"]
        [::core::mem::offset_of!(ogb_command, abi_version) - 4usize];
    ["Offset of field: ogb_command::kind"][::core::mem::offset_of!(ogb_command, kind) - 8usize];
    ["Offset of field: ogb_command::connection"]
        [::core::mem::offset_of!(ogb_command, connection) - 12usize];
    ["Offset of field: ogb_command::local_index"]
        [::core::mem::offset_of!(ogb_command, local_index) - 16usize];
    ["Offset of field: ogb_command::reserved0"]
        [::core::mem::offset_of!(ogb_command, reserved0) - 17usize];
    ["Offset of field: ogb_command::reserved1"]
        [::core::mem::offset_of!(ogb_command, reserved1) - 20usize];
};
impl Default for ogb_present {
    fn default() -> Self {
        let mut s = ::core::mem::MaybeUninit::<Self>::uninit();
        unsafe {
            ::core::ptr::write_bytes(s.as_mut_ptr(), 0, 1);
            s.assume_init()
        }
    }
}
impl Default for ogb_humanoid_model_data {
    fn default() -> Self {
        let mut s = ::core::mem::MaybeUninit::<Self>::uninit();
        unsafe {
            ::core::ptr::write_bytes(s.as_mut_ptr(), 0, 1);
            s.assume_init()
        }
    }
}
impl Default for ogb_world_wanted {
    fn default() -> Self {
        let mut s = ::core::mem::MaybeUninit::<Self>::uninit();
        unsafe {
            ::core::ptr::write_bytes(s.as_mut_ptr(), 0, 1);
            s.assume_init()
        }
    }
}
impl Default for ogb_world_offer {
    fn default() -> Self {
        let mut s = ::core::mem::MaybeUninit::<Self>::uninit();
        unsafe {
            ::core::ptr::write_bytes(s.as_mut_ptr(), 0, 1);
            s.assume_init()
        }
    }
}
impl Default for ogb_world_released {
    fn default() -> Self {
        let mut s = ::core::mem::MaybeUninit::<Self>::uninit();
        unsafe {
            ::core::ptr::write_bytes(s.as_mut_ptr(), 0, 1);
            s.assume_init()
        }
    }
}
impl Default for ogb_text_measure {
    fn default() -> Self {
        let mut s = ::core::mem::MaybeUninit::<Self>::uninit();
        unsafe {
            ::core::ptr::write_bytes(s.as_mut_ptr(), 0, 1);
            s.assume_init()
        }
    }
}
impl Default for ogb_hud_list {
    fn default() -> Self {
        let mut s = ::core::mem::MaybeUninit::<Self>::uninit();
        unsafe {
            ::core::ptr::write_bytes(s.as_mut_ptr(), 0, 1);
            s.assume_init()
        }
    }
}
impl Default for ogb_match_hud {
    fn default() -> Self {
        let mut s = ::core::mem::MaybeUninit::<Self>::uninit();
        unsafe {
            ::core::ptr::write_bytes(s.as_mut_ptr(), 0, 1);
            s.assume_init()
        }
    }
}
unsafe extern "C" {
    pub fn ogb_abi_version() -> u32;
    pub fn ogb_backend_token(out: *mut ::core::ffi::c_char, capacity: u32) -> u32;
    pub fn ogb_set_log_sink(fn_: ogb_log_fn, ctx: *mut ::core::ffi::c_void);
    pub fn ogb_peer_config_init(config: *mut ogb_peer_config, role: u32) -> ogb_status;
    pub fn ogb_peer_config_identity(
        config: *const ogb_peer_config,
        out_identity: *mut u8,
    ) -> ogb_status;
    pub fn ogb_peer_create(
        config: *const ogb_peer_config,
        out_peer: *mut *mut ogb_peer,
    ) -> ogb_status;
    pub fn ogb_peer_open(peer: *mut ogb_peer) -> ogb_status;
    pub fn ogb_peer_start_session(peer: *mut ogb_peer) -> ogb_status;
    pub fn ogb_peer_frame(peer: *mut ogb_peer, frame_delta_seconds: f64) -> ogb_status;
    pub fn ogb_peer_stop(peer: *mut ogb_peer) -> ogb_status;
    pub fn ogb_peer_destroy(peer: *mut ogb_peer) -> ogb_status;
    pub fn ogb_peer_info_get(peer: *mut ogb_peer, out_info: *mut ogb_peer_info) -> ogb_status;
    pub fn ogb_peer_counters(peer: *mut ogb_peer, out_counters: *mut ogb_counters) -> ogb_status;
    pub fn ogb_peer_brawlers(
        peer: *mut ogb_peer,
        out: *mut ogb_brawler,
        element_size: u32,
        capacity: u32,
        out_count: *mut u32,
    ) -> ogb_status;
    pub fn ogb_peer_poses(
        peer: *mut ogb_peer,
        out: *mut ogb_pose,
        element_size: u32,
        capacity: u32,
        out_count: *mut u32,
    ) -> ogb_status;
    pub fn ogb_peer_anchor(peer: *mut ogb_peer, out_anchor: *mut f64) -> ogb_status;
    pub fn ogb_peer_set_scripted_input(
        peer: *mut ogb_peer,
        local_index: u32,
        input: *const ogb_scripted_input,
    ) -> ogb_status;
    pub fn ogb_peer_set_controls(
        peer: *mut ogb_peer,
        local_index: u32,
        controls: *const ogb_controls,
    ) -> ogb_status;
    pub fn ogb_peer_present(peer: *mut ogb_peer, out_present: *mut ogb_present) -> ogb_status;
    pub fn ogb_humanoid_model(out_model: *mut ogb_humanoid_model_data) -> ogb_status;
    pub fn ogb_palette(out_palette: *mut ogb_palette_data) -> ogb_status;
    pub fn ogb_peer_world_wanted(
        peer: *mut ogb_peer,
        out_wanted: *mut ogb_world_wanted,
    ) -> ogb_status;
    pub fn ogb_peer_world_offer(peer: *mut ogb_peer, offer: *const ogb_world_offer) -> ogb_status;
    pub fn ogb_peer_local_player_join(peer: *mut ogb_peer, out_local_index: *mut u8) -> ogb_status;
    pub fn ogb_peer_local_player_leave(peer: *mut ogb_peer, out_local_index: *mut u8)
    -> ogb_status;
    pub fn ogb_peer_local_player_request(
        peer: *mut ogb_peer,
        op: u8,
        local_index: u8,
    ) -> ogb_status;
    pub fn ogb_peer_local_players(
        peer: *mut ogb_peer,
        out: *mut ogb_local_player,
        element_size: u32,
        out_count: *mut u32,
    ) -> ogb_status;
    pub fn ogb_peer_local_player_notice(
        peer: *mut ogb_peer,
        out: *mut ::core::ffi::c_char,
        capacity: u32,
        out_length: *mut u32,
    ) -> ogb_status;
    pub fn ogb_local_coop_key_names(
        out_add: *mut *const ::core::ffi::c_char,
        out_remove: *mut *const ::core::ffi::c_char,
    ) -> ogb_status;
    pub fn ogb_world_manifest_init(manifest: *mut ogb_world_manifest) -> ogb_status;
    pub fn ogb_world_identity(
        manifest: *const ogb_world_manifest,
        out_identity: *mut u8,
    ) -> ogb_status;
    pub fn ogb_peer_config_world_identity(
        config: *const ogb_peer_config,
        manifest: *const ogb_world_manifest,
        out_identity: *mut u8,
    ) -> ogb_status;
    pub fn ogb_peer_create_world(
        config: *const ogb_peer_config,
        manifest: *const ogb_world_manifest,
        out_peer: *mut *mut ogb_peer,
    ) -> ogb_status;
    pub fn ogb_peer_world_released(
        peer: *mut ogb_peer,
        out_released: *mut ogb_world_released,
    ) -> ogb_status;
    pub fn ogb_world_chunk_hash(offer: *const ogb_world_offer, out_hash: *mut u64) -> ogb_status;
    pub fn ogb_camera_settings_init(settings: *mut ogb_camera_settings) -> ogb_status;
    pub fn ogb_peer_set_camera_settings(
        peer: *mut ogb_peer,
        settings: *const ogb_camera_settings,
    ) -> ogb_status;
    pub fn ogb_peer_camera(
        peer: *mut ogb_peer,
        local_index: u32,
        aspect: f32,
        out_view: *mut ogb_camera_view,
    ) -> ogb_status;
    pub fn ogb_hud_create(out_hud: *mut *mut ogb_hud) -> ogb_status;
    pub fn ogb_hud_destroy(hud: *mut ogb_hud) -> ogb_status;
    pub fn ogb_match_hud_init(state: *mut ogb_match_hud) -> ogb_status;
    pub fn ogb_hud_settings_init(settings: *mut ogb_hud_settings) -> ogb_status;
    pub fn ogb_hud_string(
        which: u32,
        out_text: *mut *const ::core::ffi::c_char,
        out_length: *mut u32,
    ) -> ogb_status;
    pub fn ogb_hud_build(
        hud: *mut ogb_hud,
        state: *const ogb_match_hud,
        measure: *const ogb_text_measure,
        out_list: *mut ogb_hud_list,
    ) -> ogb_status;
    pub fn ogb_peer_hud(
        peer: *mut ogb_peer,
        settings: *const ogb_hud_settings,
        measure: *const ogb_text_measure,
        out_list: *mut ogb_hud_list,
    ) -> ogb_status;
    pub fn ogb_peer_poll_events(
        peer: *mut ogb_peer,
        out: *mut ogb_event,
        element_size: u32,
        capacity: u32,
        out_count: *mut u32,
    ) -> ogb_status;
    pub fn ogb_command_init(command: *mut ogb_command, kind: u32) -> ogb_status;
    pub fn ogb_peer_command(peer: *mut ogb_peer, command: *const ogb_command) -> ogb_status;
    pub fn ogb_peer_connections(
        peer: *mut ogb_peer,
        out: *mut u32,
        capacity: u32,
        out_count: *mut u32,
    ) -> ogb_status;
}
