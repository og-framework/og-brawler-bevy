#pragma once
// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCapi-rationale.md · docs/OgbCapi-guards.md

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OGB_ABI_VERSION 0u

#define OGB_MAX_SPAWN_POINTS 8u
#define OGB_MAX_LOCAL_PLAYERS 4u
#define OGB_MAX_BRAWLERS 8u
#define OGB_WORLD_IDENTITY_BYTES 32u
#define OGB_NO_LOCAL_INDEX 255u

typedef int32_t ogb_status;

#define OGB_OK 0
#define OGB_INVALID_ARGUMENT 1
#define OGB_BAD_SIZE 2
#define OGB_BAD_VERSION 3
#define OGB_WRONG_THREAD 4
#define OGB_BAD_STATE 5
#define OGB_ALREADY_STARTED 6
#define OGB_NOT_READY 7
#define OGB_WRONG_ROLE 8
#define OGB_OPEN_FAILED 9
#define OGB_NOT_IMPLEMENTED 10
#define OGB_LOCAL_PLAYER_LIMIT 11
#define OGB_NOT_CONNECTED 12
#define OGB_NO_LOCAL_PLAYER 13
#define OGB_HASH_MISMATCH 14
#define OGB_NOT_WANTED 15
#define OGB_BAD_ANCHOR 16
#define OGB_WORLD_TOO_DEEP 17
#define OGB_BEYOND_ANCHOR_RANGE 18

#define OGB_ROLE_AUTHORITY 1u
#define OGB_ROLE_CLIENT 2u

#define OGB_LOG_INFO 0u
#define OGB_LOG_WARNING 1u
#define OGB_LOG_ERROR 2u

#define OGB_PHASE_CREATED 0u
#define OGB_PHASE_OPENED 1u
#define OGB_PHASE_STARTED 2u
#define OGB_PHASE_STOPPED 3u

#define OGB_LINK_NONE 0u
#define OGB_LINK_CONNECTING 1u
#define OGB_LINK_CONNECTED 2u
#define OGB_LINK_DISCONNECTED 3u

#define OGB_DISCONNECT_NONE 0u
#define OGB_DISCONNECT_TIMEOUT 1u
#define OGB_DISCONNECT_CLOSED_BY_PEER 2u
#define OGB_DISCONNECT_LOCAL_CLOSE 3u
#define OGB_DISCONNECT_RESUME_FAILED 4u
#define OGB_DISCONNECT_PROTOCOL_ERROR 5u
#define OGB_DISCONNECT_REJECTED 6u
#define OGB_DISCONNECT_CONNECT_FAILED 7u
#define OGB_DISCONNECT_SERVER_KEY_MISMATCH 8u

#define OGB_POSE_APPLIED 1u
#define OGB_POSE_HAS_ROTATION 2u

#define OGB_LOCAL_PLAYER_ABSENT 0u
#define OGB_LOCAL_PLAYER_REQUESTED 1u
#define OGB_LOCAL_PLAYER_LIVE 2u
#define OGB_LOCAL_PLAYER_LEAVING 3u

#define OGB_LOCAL_PLAYER_JOIN 1u
#define OGB_LOCAL_PLAYER_LEAVE 2u

#define OGB_REFUSAL_NONE 0u
#define OGB_REFUSAL_NOT_SUPPORTED 1u
#define OGB_REFUSAL_INDEX_OUT_OF_RANGE 2u
#define OGB_REFUSAL_ALREADY_SEATED 3u
#define OGB_REFUSAL_NOT_SEATED 4u
#define OGB_REFUSAL_SESSION_FULL 5u
#define OGB_REFUSAL_PRIMARY_STAYS 6u
#define OGB_REFUSAL_SPAWN_FAILED 8u

#define OGB_HEIGHTS_F32 1u
#define OGB_HEIGHTS_U16 2u

#define OGB_MAX_TERRAIN_CELLS 4096u
#define OGB_MAX_GRID_K 16u
#define OGB_MAX_BODIES_PER_SLOT 4u

#define OGB_PALETTE_TINT_COUNT 10u
#define OGB_PALETTE_VIZ_COLOR_COUNT 15u

#define OGB_POSE_FRAME_LOCAL 1u
#define OGB_POSE_FRAME_SUPPORTED 2u
#define OGB_POSE_FRAME_FROZEN 4u

#define OGB_VIZ_OP_LINE 1u
#define OGB_VIZ_OP_CIRCLE_ARC 2u
#define OGB_VIZ_OP_TRIANGLE 3u
#define OGB_VIZ_OP_MESH 4u
#define OGB_VIZ_OP_SPHERE 5u
#define OGB_VIZ_OP_POINT 6u
#define OGB_VIZ_OP_SOLID_BOX 7u

#define OGB_CAMERA_NONE 0u
#define OGB_CAMERA_SOLO 1u
#define OGB_CAMERA_SHARED 2u

#define OGB_CAMERA_COLLIDED 1u
#define OGB_CAMERA_RESEEDED 2u
#define OGB_CAMERA_BLENDING 4u

#define OGB_FOV_AXIS_HORIZONTAL 0u
#define OGB_FOV_AXIS_SHORTER 1u

#define OGB_CONTROLS_BOUND 1u
#define OGB_CONTROLS_PRIMARY 2u
#define OGB_CONTROLS_CURSOR 4u
#define OGB_CONTROLS_DPAD_HELD 8u
#define OGB_CONTROLS_LEFT_ATTACK 16u
#define OGB_CONTROLS_RIGHT_ATTACK 32u
#define OGB_CONTROLS_HOLD_GUARD 64u
#define OGB_CONTROLS_TOGGLE_BLOCK_LOOK 128u

#define OGB_SCHEME_KEEP 0u
#define OGB_SCHEME_CAMERA_RELATIVE 1u
#define OGB_SCHEME_AIM_RELATIVE 2u
#define OGB_SCHEME_MOVE_RELATIVE_AIM 3u
#define OGB_SCHEME_AIM_RELATIVE_SWAPPED 4u

#define OGB_HUD_COMMAND_RECT 1u
#define OGB_HUD_COMMAND_LINE 2u
#define OGB_HUD_COMMAND_TEXT 3u

#define OGB_HUD_SMALL_FONT 0u

#define OGB_HUD_SCOREBOARD 1u
#define OGB_HUD_CONTROLS 2u
#define OGB_HUD_NOTICE 4u
#define OGB_HUD_COOP_HINT 8u
#define OGB_HUD_LEGEND_OPEN 16u
#define OGB_HUD_CAMERA_LOOK_ON 32u
#define OGB_HUD_LEGACY_STICK_SWAP 64u

#define OGB_HUD_STRING_LOCAL_PLAYER_LIMIT 1u
#define OGB_HUD_STRING_SESSION_FULL 2u
#define OGB_HUD_STRING_LOCAL_COOP_HINT 3u

#define OGB_EVENT_RINGOUT_DEATH 1u
#define OGB_EVENT_RESPAWN 2u
#define OGB_EVENT_HIT 3u

#define OGB_EVENT_PREDICTED 0u
#define OGB_EVENT_CONFIRMED 1u
#define OGB_EVENT_NEVER_CONFIRMED 2u

#define OGB_EVENT_WAS_PREDICTED 1u

#define OGB_COMMAND_START_MATCH 1u
#define OGB_COMMAND_STOP_MATCH 2u
#define OGB_COMMAND_SPAWN 3u
#define OGB_COMMAND_DESPAWN 4u

typedef struct ogb_peer ogb_peer;

typedef struct ogb_hud ogb_hud;

typedef void (*ogb_log_fn)(void* ctx, uint32_t level, const char* line);

typedef struct ogb_peer_config
{
	uint32_t struct_size;
	uint32_t abi_version;
	uint32_t role;
	uint16_t bind_port;
	uint16_t server_port;
	uint8_t  bind_address[4];
	uint8_t  server_address[4];
	uint8_t  build_identity_seed[32];
	float    floor_half_extents[3];
	float    floor_center[3];
	uint32_t spawn_point_count;
	float    spawn_points[8][3];
	uint32_t has_kill_plane;
	float    kill_plane_height;
	uint32_t max_players;
	uint32_t max_local_players_per_connection;
	uint32_t seat_primary_on_connect;
	uint32_t reserved0;
} ogb_peer_config;

typedef struct ogb_peer_info
{
	uint32_t struct_size;
	uint32_t abi_version;
	uint32_t role;
	uint32_t phase;
	uint32_t link_state;
	uint32_t disconnect_reason;
	uint16_t bound_port;
	uint16_t reserved0;
	uint32_t own_sim_id;
} ogb_peer_info;

typedef struct ogb_counters
{
	uint32_t struct_size;
	uint32_t abi_version;
	uint64_t frames;
	uint32_t brawlers_registered;
	uint32_t registration_refusals;
	uint32_t connections_joined;
	uint32_t connections_left;
	uint32_t prediction_tick;
	uint32_t authority_tick;
	uint32_t clock_stalls;
	uint32_t clock_skips;
	uint32_t clock_hard_resyncs;
	uint32_t reserved0;
	uint32_t local_player_requests;
	uint32_t local_player_refusals;
	uint32_t local_player_refusals_dropped;
	uint32_t local_inputs_dropped;
	uint32_t seats_free;
	uint32_t reserved1;
	uint32_t chunks_added;
	uint32_t chunks_removed;
	uint32_t chunks_loaded;
	uint32_t chunks_late;
	uint32_t slot_collisions;
	uint32_t offers_refused;
	uint32_t anchor_range_crossings;
	uint32_t reserved2;
} ogb_counters;

typedef struct ogb_brawler
{
	uint32_t sim_id;
	uint8_t  local_index;
	uint8_t  is_local;
	uint8_t  reserved0;
	uint8_t  reserved1;
} ogb_brawler;

typedef struct ogb_pose
{
	uint32_t sim_id;
	uint32_t flags;
	float    local[3];
	float    rotation[4];
	uint32_t reserved0;
	double   world[3];
} ogb_pose;

typedef struct ogb_scripted_input
{
	uint32_t struct_size;
	uint32_t abi_version;
	float    aim_direction[3];
	float    move_stick[2];
	float    move_direction_world[3];
	uint32_t triggered_action_id;
	uint8_t  attack_left;
	uint8_t  attack_right;
	uint8_t  flags;
	uint8_t  reserved0;
} ogb_scripted_input;

typedef struct ogb_controls
{
	uint32_t struct_size;
	uint32_t abi_version;
	uint32_t flags;
	uint32_t scheme;
	float    move_keys[2];
	float    left_stick[2];
	float    right_stick[2];
	float    look[2];
	float    cursor_position[2];
	float    cursor_ray_origin[3];
	float    cursor_ray_direction[3];
} ogb_controls;

typedef struct ogb_pose_frame
{
	uint32_t sim_id;
	int32_t  tint_index;
	uint32_t flags;
	uint32_t machine_state;
	uint32_t active_attack_sequence;
	float    root[3];
	float    facing[4];
	float    guard_up[3];
	uint32_t reserved0;
} ogb_pose_frame;

typedef struct ogb_viz_command
{
	uint32_t op;
	uint32_t owner;
	uint32_t index;
} ogb_viz_command;

typedef struct ogb_viz_vertex
{
	float   position[3];
	uint8_t rgba[4];
} ogb_viz_vertex;

typedef struct ogb_viz_line
{
	float    start[3];
	float    end[3];
	float    thickness;
	uint32_t color_id;
	uint8_t  rgba[4];
} ogb_viz_line;

typedef struct ogb_viz_arc
{
	float    center[3];
	float    direction[3];
	float    radius;
	float    half_angle;
	float    thickness;
	uint32_t color_id;
	uint8_t  rgba[4];
	uint32_t first_line;
	uint32_t line_count;
} ogb_viz_arc;

typedef struct ogb_viz_batch
{
	uint32_t first_vertex;
	uint32_t vertex_count;
	uint32_t first_index;
	uint32_t index_count;
	uint32_t color_id;
	uint8_t  rgba[4];
} ogb_viz_batch;

typedef struct ogb_viz_sphere
{
	float    center[3];
	float    radius;
	uint32_t color_id;
	float    lifetime;
	uint8_t  rgba[4];
} ogb_viz_sphere;

typedef struct ogb_viz_point
{
	float position[3];
} ogb_viz_point;

typedef struct ogb_viz_box
{
	float    position[3];
	float    rotation[9];
	float    extents[3];
	uint32_t color_id;
	uint8_t  rgba[4];
} ogb_viz_box;

typedef struct ogb_viz_timed_sphere
{
	float    center[3];
	float    radius;
	uint32_t color_id;
	uint8_t  rgba[4];
	uint32_t owner;
	float    remaining_seconds;
} ogb_viz_timed_sphere;

typedef struct ogb_present
{
	uint32_t                    struct_size;
	uint32_t                    abi_version;
	const ogb_pose_frame*       poses;
	uint32_t                    element_size;
	uint32_t                    pose_count;
	const ogb_viz_command*      commands;
	const ogb_viz_vertex*       vertices;
	const uint32_t*             indices;
	const ogb_viz_line*         lines;
	const ogb_viz_arc*          arcs;
	const ogb_viz_batch*        batches;
	const ogb_viz_sphere*       spheres;
	const ogb_viz_point*        points;
	const ogb_viz_box*          boxes;
	const ogb_viz_timed_sphere* timed_spheres;
	uint32_t                    command_count;
	uint32_t                    vertex_count;
	uint32_t                    index_count;
	uint32_t                    line_count;
	uint32_t                    arc_count;
	uint32_t                    batch_count;
	uint32_t                    sphere_count;
	uint32_t                    point_count;
	uint32_t                    box_count;
	uint32_t                    timed_sphere_count;
	uint32_t                    overflow_count;
	uint32_t                    viz_brawler_count;
	uint64_t                    viz_frame;
	uint64_t                    overflow_total;
} ogb_present;

typedef struct ogb_humanoid_model_data
{
	uint32_t        struct_size;
	uint32_t        abi_version;
	const float*    positions;
	const float*    normals;
	const float*    uvs;
	const float*    tangents;
	const uint32_t* indices;
	uint32_t        vertex_count;
	uint32_t        index_count;
	float           root_to_model_offset[3];
	uint32_t        reserved0;
} ogb_humanoid_model_data;

typedef struct ogb_palette_data
{
	uint32_t struct_size;
	uint32_t abi_version;
	uint32_t tint_count;
	uint32_t viz_color_count;
	float    tints[10][4];
	uint8_t  viz_colors[15][4];
	uint32_t reserved0;
} ogb_palette_data;

typedef struct ogb_camera_settings
{
	uint32_t struct_size;
	uint32_t abi_version;
	float    iso_pitch_deg;
	float    iso_yaw_deg;
	float    mouse_degrees_per_unit;
	float    stick_deadzone;
	float    stick_exponent;
	float    stick_yaw_deg_per_sec;
	float    stick_pitch_deg_per_sec;
	float    pitch_min_deg;
	float    pitch_max_deg;
	float    pull_yaw_degrees_per_e_fold;
	float    pull_max_deg_per_sec;
	float    dominance_ratio;
	float    vertical_intent_deg_per_sec;
	float    vertical_holdoff_seconds;
	uint32_t invert_mouse_x;
	uint32_t invert_mouse_y;
	uint32_t invert_stick_y;
	float    mouse_sens;
	float    stick_sens;
	float    boom_length_at_target_pitch_cm;
	float    boom_length_at_horizon_cm;
	float    fov_deg;
	uint32_t fov_axis;
	float    fov_deg_at_horizon;
	float    return_deg_per_sec;
	float    slope_pitch_min_deg;
	float    slope_pitch_max_deg;
	float    slope_yaw_deg_per_sec;
	float    slope_yaw_dwell_seconds;
	float    slope_yaw_ease_seconds;
	float    slope_yaw_accel_deg_per_sec2;
	float    probe_radius_metres;
	uint32_t collision_test;
} ogb_camera_settings;

typedef struct ogb_camera_view
{
	uint32_t struct_size;
	uint32_t abi_version;
	uint32_t mode;
	uint32_t flags;
	uint32_t sim_id;
	float    vertical_fov;
	float    horizontal_fov_deg;
	float    boom_length_metres;
	float    view_pitch_deg;
	float    view_yaw_deg;
	float    pivot[3];
	float    eye[3];
	float    desired_eye[3];
	float    rotation[4];
	uint32_t reserved0;
} ogb_camera_view;

typedef struct ogb_world_chunk
{
	int32_t  cx;
	int32_t  cz;
	int64_t  i0;
	int64_t  j0;
	uint32_t cols;
	uint32_t rows;
} ogb_world_chunk;

typedef struct ogb_world_wanted
{
	uint32_t         struct_size;
	uint32_t         abi_version;
	ogb_world_chunk* chunks;
	uint32_t         element_size;
	uint32_t         capacity;
	uint32_t         count;
	uint32_t         reserved0;
} ogb_world_wanted;

typedef struct ogb_world_offer
{
	uint32_t        struct_size;
	uint32_t        abi_version;
	int32_t         cx;
	int32_t         cz;
	uint32_t        cells;
	uint32_t        height_encoding;
	float           spacing;
	uint32_t        sample_count;
	const float*    heights_f32;
	const uint16_t* heights_u16;
	double          u16_scale;
	double          u16_offset;
	const uint8_t*  holes;
	uint64_t        content_hash;
} ogb_world_offer;

typedef struct ogb_world_manifest
{
	uint32_t struct_size;
	uint32_t abi_version;
	double   anchor[3];
	double   lattice_origin_x;
	double   lattice_origin_z;
	double   u16_scale;
	double   u16_offset;
	float    spacing;
	uint32_t cells_per_chunk;
	float    min_height;
	float    max_height;
	uint32_t height_encoding;
	uint32_t grid_k;
	uint32_t bodies_per_slot;
	float    kill_plane_margin;
	uint32_t client_lead_ticks;
	uint32_t input_delay_ticks;
	uint32_t margin_ticks;
	float    anchor_range_metres;
	uint8_t  provider_identity[32];
} ogb_world_manifest;

typedef struct ogb_world_released
{
	uint32_t         struct_size;
	uint32_t         abi_version;
	ogb_world_chunk* chunks;
	uint32_t         element_size;
	uint32_t         capacity;
	uint32_t         count;
	uint32_t         reserved0;
} ogb_world_released;

typedef struct ogb_local_player
{
	uint32_t state;
	uint32_t sim_id;
	uint32_t last_refusal;
	uint32_t refusal_serial;
} ogb_local_player;

typedef struct ogb_text_measure
{
	void* ctx;
	void (*measure)(void* ctx, const char* text, uint32_t len, uint32_t font, float scale, float out[2]);
} ogb_text_measure;

typedef struct ogb_hud_color
{
	float r;
	float g;
	float b;
	float a;
} ogb_hud_color;

typedef struct ogb_hud_command
{
	uint8_t  kind;
	uint8_t  reserved0[3];
	uint32_t index;
} ogb_hud_command;

typedef struct ogb_hud_rect
{
	float         x;
	float         y;
	float         width;
	float         height;
	ogb_hud_color color;
} ogb_hud_rect;

typedef struct ogb_hud_line
{
	float         start_x;
	float         start_y;
	float         end_x;
	float         end_y;
	float         thickness;
	ogb_hud_color color;
} ogb_hud_line;

typedef struct ogb_hud_text
{
	float         x;
	float         y;
	float         scale;
	ogb_hud_color color;
	uint32_t      font;
	uint32_t      text_offset;
	uint32_t      text_length;
} ogb_hud_text;

typedef struct ogb_hud_list
{
	uint32_t               struct_size;
	uint32_t               abi_version;
	const ogb_hud_command* commands;
	const ogb_hud_rect*    rects;
	const ogb_hud_line*    lines;
	const ogb_hud_text*    texts;
	const char*            text_bytes;
	uint32_t               command_count;
	uint32_t               rect_count;
	uint32_t               line_count;
	uint32_t               text_count;
	uint32_t               text_byte_count;
	uint32_t               measure_calls;
	uint64_t               hash;
} ogb_hud_list;

typedef struct ogb_hud_row
{
	uint32_t sim_id;
	uint32_t score;
	uint32_t ticks_until_respawn;
	uint8_t  is_dead;
	uint8_t  reserved0[3];
	float    swatch[3];
} ogb_hud_row;

typedef struct ogb_match_hud
{
	uint32_t           struct_size;
	uint32_t           abi_version;
	uint32_t           flags;
	uint32_t           scheme;
	uint32_t           camera_mode;
	float              canvas_width;
	float              canvas_height;
	float              join_screen_scale;
	float              scoreboard_scale;
	float              scoreboard_background_alpha;
	float              controls_scale;
	float              controls_background_alpha;
	const ogb_hud_row* rows;
	uint32_t           row_element_size;
	uint32_t           row_count;
	const char*        notice;
	uint32_t           notice_length;
	uint32_t           hint_length;
	const char*        hint;
} ogb_match_hud;

typedef struct ogb_hud_settings
{
	uint32_t struct_size;
	uint32_t abi_version;
	uint32_t flags;
	float    canvas_width;
	float    canvas_height;
	float    join_screen_scale;
	float    scoreboard_scale;
	float    scoreboard_background_alpha;
	float    controls_scale;
	float    controls_background_alpha;
} ogb_hud_settings;

typedef struct ogb_event
{
	uint32_t tick;
	uint32_t kind;
	uint32_t sim_id;
	uint32_t other_id;
	uint32_t confirmed;
	uint32_t flags;
	float    local[3];
	uint32_t observed_tick;
	double   world[3];
} ogb_event;

typedef struct ogb_command
{
	uint32_t struct_size;
	uint32_t abi_version;
	uint32_t kind;
	uint32_t connection;
	uint8_t  local_index;
	uint8_t  reserved0[3];
	uint32_t reserved1;
} ogb_command;

#ifdef __cplusplus
#define OGB_ABI_ASSERT(condition, message) static_assert(condition, message)
#define OGB_ALIGNOF(type) alignof(type)
#else
#define OGB_ABI_ASSERT(condition, message) _Static_assert(condition, message)
#define OGB_ALIGNOF(type) _Alignof(type)
#endif

OGB_ABI_ASSERT(sizeof(ogb_peer_config) == 204u && OGB_ALIGNOF(ogb_peer_config) == 4u, "ogb_peer_config is 204 bytes, aligned to 4");
OGB_ABI_ASSERT(sizeof(ogb_peer_info) == 32u && OGB_ALIGNOF(ogb_peer_info) == 4u, "ogb_peer_info is 32 bytes, aligned to 4");
OGB_ABI_ASSERT(sizeof(void*) == 8u, "og_brawler.h is a 64-bit ABI: ogb_world_wanted, ogb_world_offer and ogb_world_released hold pointers");
OGB_ABI_ASSERT(sizeof(ogb_counters) == 112u && OGB_ALIGNOF(ogb_counters) == 8u, "ogb_counters is 112 bytes, aligned to 8");
OGB_ABI_ASSERT(sizeof(ogb_brawler) == 8u && OGB_ALIGNOF(ogb_brawler) == 4u, "ogb_brawler is 8 bytes, aligned to 4");
OGB_ABI_ASSERT(sizeof(ogb_pose) == 64u && OGB_ALIGNOF(ogb_pose) == 8u, "ogb_pose is 64 bytes, aligned to 8");
OGB_ABI_ASSERT(sizeof(ogb_scripted_input) == 48u && OGB_ALIGNOF(ogb_scripted_input) == 4u,
	"ogb_scripted_input is 48 bytes, aligned to 4");
OGB_ABI_ASSERT(sizeof(ogb_controls) == 80u && OGB_ALIGNOF(ogb_controls) == 4u, "ogb_controls is 80 bytes, aligned to 4");
OGB_ABI_ASSERT(sizeof(ogb_pose_frame) == 64u && OGB_ALIGNOF(ogb_pose_frame) == 4u, "ogb_pose_frame is 64 bytes, aligned to 4");
OGB_ABI_ASSERT(sizeof(ogb_viz_command) == 12u && OGB_ALIGNOF(ogb_viz_command) == 4u, "ogb_viz_command is 12 bytes, aligned to 4");
OGB_ABI_ASSERT(sizeof(ogb_viz_vertex) == 16u && OGB_ALIGNOF(ogb_viz_vertex) == 4u, "ogb_viz_vertex is 16 bytes, aligned to 4");
OGB_ABI_ASSERT(sizeof(ogb_viz_line) == 36u && OGB_ALIGNOF(ogb_viz_line) == 4u, "ogb_viz_line is 36 bytes, aligned to 4");
OGB_ABI_ASSERT(sizeof(ogb_viz_arc) == 52u && OGB_ALIGNOF(ogb_viz_arc) == 4u, "ogb_viz_arc is 52 bytes, aligned to 4");
OGB_ABI_ASSERT(sizeof(ogb_viz_batch) == 24u && OGB_ALIGNOF(ogb_viz_batch) == 4u, "ogb_viz_batch is 24 bytes, aligned to 4");
OGB_ABI_ASSERT(sizeof(ogb_viz_sphere) == 28u && OGB_ALIGNOF(ogb_viz_sphere) == 4u, "ogb_viz_sphere is 28 bytes, aligned to 4");
OGB_ABI_ASSERT(sizeof(ogb_viz_point) == 12u && OGB_ALIGNOF(ogb_viz_point) == 4u, "ogb_viz_point is 12 bytes, aligned to 4");
OGB_ABI_ASSERT(sizeof(ogb_viz_box) == 68u && OGB_ALIGNOF(ogb_viz_box) == 4u, "ogb_viz_box is 68 bytes, aligned to 4");
OGB_ABI_ASSERT(sizeof(ogb_viz_timed_sphere) == 32u && OGB_ALIGNOF(ogb_viz_timed_sphere) == 4u,
	"ogb_viz_timed_sphere is 32 bytes, aligned to 4");
OGB_ABI_ASSERT(sizeof(ogb_present) == 168u && OGB_ALIGNOF(ogb_present) == 8u, "ogb_present is 168 bytes, aligned to 8");
OGB_ABI_ASSERT(sizeof(ogb_humanoid_model_data) == 72u && OGB_ALIGNOF(ogb_humanoid_model_data) == 8u,
	"ogb_humanoid_model_data is 72 bytes, aligned to 8");
OGB_ABI_ASSERT(sizeof(ogb_palette_data) == 240u && OGB_ALIGNOF(ogb_palette_data) == 4u, "ogb_palette_data is 240 bytes, aligned to 4");
OGB_ABI_ASSERT(sizeof(ogb_camera_settings) == 140u && OGB_ALIGNOF(ogb_camera_settings) == 4u,
	"ogb_camera_settings is 140 bytes, aligned to 4");
OGB_ABI_ASSERT(sizeof(ogb_camera_view) == 96u && OGB_ALIGNOF(ogb_camera_view) == 4u, "ogb_camera_view is 96 bytes, aligned to 4");
OGB_ABI_ASSERT(sizeof(ogb_world_chunk) == 32u && OGB_ALIGNOF(ogb_world_chunk) == 8u, "ogb_world_chunk is 32 bytes, aligned to 8");
OGB_ABI_ASSERT(sizeof(ogb_world_wanted) == 32u && OGB_ALIGNOF(ogb_world_wanted) == 8u, "ogb_world_wanted is 32 bytes, aligned to 8");
OGB_ABI_ASSERT(sizeof(ogb_world_offer) == 80u && OGB_ALIGNOF(ogb_world_offer) == 8u, "ogb_world_offer is 80 bytes, aligned to 8");
OGB_ABI_ASSERT(sizeof(ogb_world_manifest) == 144u && OGB_ALIGNOF(ogb_world_manifest) == 8u, "ogb_world_manifest is 144 bytes, aligned to 8");
OGB_ABI_ASSERT(sizeof(ogb_world_released) == 32u && OGB_ALIGNOF(ogb_world_released) == 8u,
	"ogb_world_released is 32 bytes, aligned to 8");
OGB_ABI_ASSERT(sizeof(ogb_local_player) == 16u && OGB_ALIGNOF(ogb_local_player) == 4u, "ogb_local_player is 16 bytes, aligned to 4");
OGB_ABI_ASSERT(sizeof(ogb_text_measure) == 16u && OGB_ALIGNOF(ogb_text_measure) == 8u, "ogb_text_measure is 16 bytes, aligned to 8");
OGB_ABI_ASSERT(sizeof(ogb_hud_color) == 16u && OGB_ALIGNOF(ogb_hud_color) == 4u, "ogb_hud_color is 16 bytes, aligned to 4");
OGB_ABI_ASSERT(sizeof(ogb_hud_command) == 8u && OGB_ALIGNOF(ogb_hud_command) == 4u, "ogb_hud_command is 8 bytes, aligned to 4");
OGB_ABI_ASSERT(sizeof(ogb_hud_rect) == 32u && OGB_ALIGNOF(ogb_hud_rect) == 4u, "ogb_hud_rect is 32 bytes, aligned to 4");
OGB_ABI_ASSERT(sizeof(ogb_hud_line) == 36u && OGB_ALIGNOF(ogb_hud_line) == 4u, "ogb_hud_line is 36 bytes, aligned to 4");
OGB_ABI_ASSERT(sizeof(ogb_hud_text) == 40u && OGB_ALIGNOF(ogb_hud_text) == 4u, "ogb_hud_text is 40 bytes, aligned to 4");
OGB_ABI_ASSERT(sizeof(ogb_hud_list) == 80u && OGB_ALIGNOF(ogb_hud_list) == 8u, "ogb_hud_list is 80 bytes, aligned to 8");
OGB_ABI_ASSERT(sizeof(ogb_hud_row) == 28u && OGB_ALIGNOF(ogb_hud_row) == 4u, "ogb_hud_row is 28 bytes, aligned to 4");
OGB_ABI_ASSERT(sizeof(ogb_match_hud) == 88u && OGB_ALIGNOF(ogb_match_hud) == 8u, "ogb_match_hud is 88 bytes, aligned to 8");
OGB_ABI_ASSERT(sizeof(ogb_hud_settings) == 40u && OGB_ALIGNOF(ogb_hud_settings) == 4u, "ogb_hud_settings is 40 bytes, aligned to 4");
OGB_ABI_ASSERT(sizeof(ogb_event) == 64u && OGB_ALIGNOF(ogb_event) == 8u, "ogb_event is 64 bytes, aligned to 8");
OGB_ABI_ASSERT(sizeof(ogb_command) == 24u && OGB_ALIGNOF(ogb_command) == 4u, "ogb_command is 24 bytes, aligned to 4");

uint32_t ogb_abi_version(void);

uint32_t ogb_backend_token(char* out, uint32_t capacity);

void ogb_set_log_sink(ogb_log_fn fn, void* ctx);

ogb_status ogb_peer_config_init(ogb_peer_config* config, uint32_t role);

ogb_status ogb_peer_config_identity(const ogb_peer_config* config, uint8_t out_identity[32]);

ogb_status ogb_peer_create(const ogb_peer_config* config, ogb_peer** out_peer);

ogb_status ogb_peer_open(ogb_peer* peer);

ogb_status ogb_peer_start_session(ogb_peer* peer);

ogb_status ogb_peer_frame(ogb_peer* peer, double frame_delta_seconds);

ogb_status ogb_peer_stop(ogb_peer* peer);

ogb_status ogb_peer_destroy(ogb_peer* peer);

ogb_status ogb_peer_info_get(ogb_peer* peer, ogb_peer_info* out_info);

ogb_status ogb_peer_counters(ogb_peer* peer, ogb_counters* out_counters);

ogb_status ogb_peer_brawlers(ogb_peer* peer, ogb_brawler* out, uint32_t element_size, uint32_t capacity, uint32_t* out_count);

ogb_status ogb_peer_poses(ogb_peer* peer, ogb_pose* out, uint32_t element_size, uint32_t capacity, uint32_t* out_count);

ogb_status ogb_peer_anchor(ogb_peer* peer, double out_anchor[3]);

ogb_status ogb_peer_set_scripted_input(ogb_peer* peer, uint32_t local_index, const ogb_scripted_input* input);

ogb_status ogb_peer_set_controls(ogb_peer* peer, uint32_t local_index, const ogb_controls* controls);

ogb_status ogb_peer_present(ogb_peer* peer, ogb_present* out_present);

ogb_status ogb_humanoid_model(ogb_humanoid_model_data* out_model);

ogb_status ogb_palette(ogb_palette_data* out_palette);

ogb_status ogb_peer_world_wanted(ogb_peer* peer, ogb_world_wanted* out_wanted);

ogb_status ogb_peer_world_offer(ogb_peer* peer, const ogb_world_offer* offer);

ogb_status ogb_peer_local_player_join(ogb_peer* peer, uint8_t* out_local_index);

ogb_status ogb_peer_local_player_leave(ogb_peer* peer, uint8_t* out_local_index);

ogb_status ogb_peer_local_player_request(ogb_peer* peer, uint8_t op, uint8_t local_index);

ogb_status ogb_peer_local_players(ogb_peer* peer, ogb_local_player out[8], uint32_t element_size, uint32_t* out_count);

ogb_status ogb_peer_local_player_notice(ogb_peer* peer, char* out, uint32_t capacity, uint32_t* out_length);

ogb_status ogb_local_coop_key_names(const char** out_add, const char** out_remove);

ogb_status ogb_world_manifest_init(ogb_world_manifest* manifest);

ogb_status ogb_world_identity(const ogb_world_manifest* manifest, uint8_t out_identity[32]);

ogb_status ogb_peer_config_world_identity(const ogb_peer_config* config, const ogb_world_manifest* manifest, uint8_t out_identity[32]);

ogb_status ogb_peer_create_world(const ogb_peer_config* config, const ogb_world_manifest* manifest, ogb_peer** out_peer);

ogb_status ogb_peer_world_released(ogb_peer* peer, ogb_world_released* out_released);

ogb_status ogb_world_chunk_hash(const ogb_world_offer* offer, uint64_t* out_hash);

ogb_status ogb_camera_settings_init(ogb_camera_settings* settings);

ogb_status ogb_peer_set_camera_settings(ogb_peer* peer, const ogb_camera_settings* settings);

ogb_status ogb_peer_camera(ogb_peer* peer, uint32_t local_index, float aspect, ogb_camera_view* out_view);

ogb_status ogb_hud_create(ogb_hud** out_hud);

ogb_status ogb_hud_destroy(ogb_hud* hud);

ogb_status ogb_match_hud_init(ogb_match_hud* state);

ogb_status ogb_hud_settings_init(ogb_hud_settings* settings);

ogb_status ogb_hud_string(uint32_t which, const char** out_text, uint32_t* out_length);

ogb_status ogb_hud_build(ogb_hud* hud, const ogb_match_hud* state, const ogb_text_measure* measure, ogb_hud_list* out_list);

ogb_status ogb_peer_hud(ogb_peer* peer, const ogb_hud_settings* settings, const ogb_text_measure* measure, ogb_hud_list* out_list);

ogb_status ogb_peer_poll_events(ogb_peer* peer, ogb_event* out, uint32_t element_size, uint32_t capacity, uint32_t* out_count);

ogb_status ogb_command_init(ogb_command* command, uint32_t kind);

ogb_status ogb_peer_command(ogb_peer* peer, const ogb_command* command);

ogb_status ogb_peer_connections(ogb_peer* peer, uint32_t* out, uint32_t capacity, uint32_t* out_count);

#ifdef __cplusplus
}
#endif
