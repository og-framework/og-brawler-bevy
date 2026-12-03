// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCapi-rationale.md

#include <catch_amalgamated.hpp>

#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "OgbCapiTestKit.h"
#include "og_brawler.h"

extern "C" int ogbHeaderCompilesAsC(void);

static_assert(offsetof(ogb_pose, world) == 40u, "ogb_pose::world starts at byte 40 in C++, as in C");
static_assert(offsetof(ogb_counters, frames) == 8u, "ogb_counters::frames starts at byte 8 in C++, as in C");
static_assert(offsetof(ogb_peer_config, spawn_points) == 84u, "ogb_peer_config::spawn_points starts at byte 84 in C++, as in C");
static_assert(offsetof(ogb_counters, local_player_requests) == 56u,
	"ogb_counters' local-player counters start at byte 56, where the B1 gate's 56-byte struct ended");

namespace
{
using namespace ogbCapiTest;

const float kNaN = std::numeric_limits<float>::quiet_NaN();

ogb_status identityOf(const ogb_peer_config& config)
{
	std::uint8_t identity[32] = {};
	return ogb_peer_config_identity(&config, identity);
}

template <typename T>
T prefixed()
{
	T value{};
	value.struct_size = sizeof(T);
	value.abi_version = OGB_ABI_VERSION;
	return value;
}

template <typename T>
T badSize()
{
	T value = prefixed<T>();
	value.struct_size = sizeof(T) + 4u;
	return value;
}

template <typename T>
T badVersion()
{
	T value = prefixed<T>();
	value.abi_version = OGB_ABI_VERSION + 1u;
	return value;
}

ogb_scripted_input neutralScriptedInput()
{
	ogb_scripted_input input = prefixed<ogb_scripted_input>();
	input.aim_direction[1] = 1.f;
	return input;
}

struct PeerHandle
{
	ogb_peer* peer = nullptr;

	explicit PeerHandle(const ogb_peer_config& config) { REQUIRE(ogb_peer_create(&config, &peer) == OGB_OK); }
	~PeerHandle()
	{
		if (peer != nullptr)
			ogb_peer_destroy(peer);
	}
	PeerHandle(const PeerHandle&) = delete;
	PeerHandle& operator=(const PeerHandle&) = delete;
};
} // namespace

TEST_CASE("OgbCapi.TheHeaderCompilesAsCAndAsCpp", "[ogb]")
{
	CHECK(ogbHeaderCompilesAsC() == 1);
	CHECK(sizeof(ogb_peer_config) == 204u);
	CHECK(sizeof(ogb_pose) == 64u);
}

TEST_CASE("OgbCapi.ConfigValidationRefusesEveryBadField", "[ogb]")
{
	CHECK((ogb_peer_config_init(nullptr, OGB_ROLE_AUTHORITY)) == OGB_INVALID_ARGUMENT);
	ogb_peer_config config;
	CHECK((ogb_peer_config_init(&config, 3u)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_config_init(&config, OGB_ROLE_AUTHORITY)) == OGB_OK);
	CHECK(config.struct_size == sizeof(ogb_peer_config));
	CHECK(config.abi_version == OGB_ABI_VERSION);
	CHECK(config.bind_port == 7777u);
	CHECK(config.floor_half_extents[0] == 15.f);
	CHECK(config.floor_center[1] == -0.5f);
	CHECK(config.max_players == OGB_MAX_BRAWLERS);
	CHECK(config.max_local_players_per_connection == OGB_MAX_LOCAL_PLAYERS);
	CHECK(config.seat_primary_on_connect == 1u);

	std::uint8_t identity[32] = {};
	CHECK((ogb_peer_config_identity(nullptr, identity)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_config_identity(&config, nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK(identityOf(authorityConfig()) == OGB_OK);
	CHECK(identityOf(clientConfig(7777u)) == OGB_OK);

	const auto refused = [](auto edit) -> ogb_status
	{
		ogb_peer_config bad = authorityConfig();
		edit(bad);
		return identityOf(bad);
	};
	CHECK(refused([](ogb_peer_config& c) { c.struct_size -= 4u; }) == OGB_BAD_SIZE);
	CHECK(refused([](ogb_peer_config& c) { c.abi_version = 1u; }) == OGB_BAD_VERSION);
	CHECK(refused([](ogb_peer_config& c) { c.role = 0u; }) == OGB_INVALID_ARGUMENT);
	CHECK(refused([](ogb_peer_config& c) { c.floor_half_extents[1] = 0.f; }) == OGB_INVALID_ARGUMENT);
	CHECK(refused([](ogb_peer_config& c) { c.floor_half_extents[0] = -1.f; }) == OGB_INVALID_ARGUMENT);
	CHECK(refused([](ogb_peer_config& c) { c.floor_center[2] = kNaN; }) == OGB_INVALID_ARGUMENT);
	CHECK(refused([](ogb_peer_config& c) { c.spawn_point_count = OGB_MAX_SPAWN_POINTS + 1u; }) == OGB_INVALID_ARGUMENT);
	CHECK(refused([](ogb_peer_config& c) { c.spawn_point_count = 2u; c.spawn_points[1][0] = kNaN; }) == OGB_INVALID_ARGUMENT);
	CHECK(refused([](ogb_peer_config& c) { c.spawn_point_count = 1u; c.spawn_points[1][0] = kNaN; }) == OGB_OK);
	CHECK(refused([](ogb_peer_config& c) { c.has_kill_plane = 2u; }) == OGB_INVALID_ARGUMENT);
	CHECK(refused([](ogb_peer_config& c) { c.has_kill_plane = 1u; c.kill_plane_height = kNaN; }) == OGB_INVALID_ARGUMENT);
	CHECK(refused([](ogb_peer_config& c) { c.has_kill_plane = 0u; c.kill_plane_height = kNaN; }) == OGB_OK);
	CHECK(refused([](ogb_peer_config& c) { c.reserved0 = 1u; }) == OGB_INVALID_ARGUMENT);
	CHECK(refused([](ogb_peer_config& c) { c.max_players = 1u; }) == OGB_OK);
	CHECK(refused([](ogb_peer_config& c) { c.max_players = 5u; }) == OGB_OK);
	CHECK(refused([](ogb_peer_config& c) { c.max_players = 0u; }) == OGB_INVALID_ARGUMENT);
	CHECK(refused([](ogb_peer_config& c) { c.max_players = OGB_MAX_BRAWLERS + 1u; }) == OGB_INVALID_ARGUMENT);
	CHECK(refused([](ogb_peer_config& c) { c.max_local_players_per_connection = 1u; }) == OGB_OK);
	CHECK(refused([](ogb_peer_config& c) { c.max_local_players_per_connection = 0u; }) == OGB_INVALID_ARGUMENT);
	CHECK(refused([](ogb_peer_config& c) { c.max_local_players_per_connection = OGB_MAX_LOCAL_PLAYERS + 1u; }) == OGB_INVALID_ARGUMENT);
	CHECK(refused([](ogb_peer_config& c) { c.seat_primary_on_connect = 0u; }) == OGB_OK);
	CHECK(refused([](ogb_peer_config& c) { c.seat_primary_on_connect = 2u; }) == OGB_INVALID_ARGUMENT);

	ogb_peer_config client = clientConfig(0u);
	CHECK(identityOf(client) == OGB_INVALID_ARGUMENT);
	client = clientConfig(7777u);
	client.server_address[0] = 0u;
	client.server_address[3] = 0u;
	CHECK(identityOf(client) == OGB_INVALID_ARGUMENT);
}

TEST_CASE("OgbCapi.TheWorldIdentityTakesTheSeedTheFloorTheSpawnPointsAndTheKillPlane", "[ogb]")
{
	const auto identity = [](const ogb_peer_config& config)
	{
		std::vector<std::uint8_t> bytes(32u);
		REQUIRE(ogb_peer_config_identity(&config, bytes.data()) == OGB_OK);
		return bytes;
	};
	const ogb_peer_config base = authorityConfig();
	const std::vector<std::uint8_t> baseIdentity = identity(base);
	CHECK(identity(base) == baseIdentity);
	ogb_peer_config sameWorldOtherPorts = base;
	sameWorldOtherPorts.bind_port = 9999u;
	sameWorldOtherPorts.role = OGB_ROLE_CLIENT;
	sameWorldOtherPorts.server_port = 1234u;
	CHECK(identity(sameWorldOtherPorts) == baseIdentity);

	std::vector<ogb_peer_config> variants(6u, base);
	variants[0].build_identity_seed[31] = 1u;
	variants[1].floor_half_extents[0] = 16.f;
	variants[2].floor_center[1] = -0.25f;
	setSpawnPoints(variants[3], { { 3.f, 2.f, -3.f } });
	variants[4].has_kill_plane = 1u;
	variants[4].kill_plane_height = -5.f;
	variants[5].has_kill_plane = 1u;
	variants[5].kill_plane_height = -3.f;
	std::set<std::vector<std::uint8_t>> identities{ baseIdentity };
	for (const ogb_peer_config& variant : variants)
		identities.insert(identity(variant));
	CHECK(identities.size() == variants.size() + 1u);

	ogb_peer_config unusedRow = base;
	unusedRow.spawn_points[5][1] = 9.f;
	CHECK(identity(unusedRow) == baseIdentity);

	ogb_peer_config otherSeats = base;
	otherSeats.max_players = 2u;
	otherSeats.max_local_players_per_connection = 1u;
	otherSeats.seat_primary_on_connect = 0u;
	CHECK(identity(otherSeats) == baseIdentity);
}

TEST_CASE("OgbCapi.EveryPeerFunctionValidatesItsArguments", "[ogb]")
{
	const ogb_peer_config authority = authorityConfig();
	ogb_peer* created = nullptr;
	CHECK((ogb_peer_create(&authority, nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_create(nullptr, &created)) == OGB_INVALID_ARGUMENT);
	CHECK(created == nullptr);
	ogb_peer_config badSizeConfig = authority;
	badSizeConfig.struct_size = 0u;
	CHECK((ogb_peer_create(&badSizeConfig, &created)) == OGB_BAD_SIZE);
	CHECK(created == nullptr);

	CHECK((ogb_peer_open(nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_start_session(nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_frame(nullptr, 0.01)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_stop(nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_destroy(nullptr)) == OGB_INVALID_ARGUMENT);

	PeerHandle server(authority);
	ogb_peer* const peer = server.peer;
	CHECK((ogb_peer_start_session(peer)) == OGB_BAD_STATE);
	CHECK((ogb_peer_frame(peer, 0.01)) == OGB_BAD_STATE);
	CHECK((ogb_peer_stop(peer)) == OGB_BAD_STATE);
	CHECK((ogb_peer_frame(peer, -0.01)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_frame(peer, std::numeric_limits<double>::infinity())) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_frame(peer, std::nan(""))) == OGB_INVALID_ARGUMENT);

	ogb_peer_info info = prefixed<ogb_peer_info>();
	CHECK((ogb_peer_info_get(nullptr, &info)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_info_get(peer, nullptr)) == OGB_INVALID_ARGUMENT);
	ogb_peer_info infoBadSize = badSize<ogb_peer_info>();
	ogb_peer_info infoBadVersion = badVersion<ogb_peer_info>();
	CHECK((ogb_peer_info_get(peer, &infoBadSize)) == OGB_BAD_SIZE);
	CHECK((ogb_peer_info_get(peer, &infoBadVersion)) == OGB_BAD_VERSION);
	CHECK((ogb_peer_info_get(peer, &info)) == OGB_OK);
	CHECK(info.role == OGB_ROLE_AUTHORITY);
	CHECK(info.phase == OGB_PHASE_CREATED);
	CHECK(info.bound_port == 0u);

	ogb_counters counters = prefixed<ogb_counters>();
	CHECK((ogb_peer_counters(nullptr, &counters)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_counters(peer, nullptr)) == OGB_INVALID_ARGUMENT);
	ogb_counters countersBadSize = badSize<ogb_counters>();
	ogb_counters countersBadVersion = badVersion<ogb_counters>();
	CHECK((ogb_peer_counters(peer, &countersBadSize)) == OGB_BAD_SIZE);
	CHECK((ogb_peer_counters(peer, &countersBadVersion)) == OGB_BAD_VERSION);
	CHECK((ogb_peer_counters(peer, &counters)) == OGB_OK);
	CHECK(counters.frames == 0u);
	CHECK(counters.struct_size == sizeof(ogb_counters));
	CHECK(counters.seats_free == 0u);

	std::uint32_t count = 99u;
	ogb_brawler brawler{};
	CHECK((ogb_peer_brawlers(nullptr, &brawler, sizeof(ogb_brawler), 1u, &count)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_brawlers(peer, &brawler, sizeof(ogb_brawler), 1u, nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_brawlers(peer, nullptr, sizeof(ogb_brawler), 1u, &count)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_brawlers(peer, nullptr, sizeof(ogb_brawler), 0u, &count)) == OGB_OK);
	CHECK(count == 0u);
	ogb_pose pose{};
	count = 99u;
	CHECK((ogb_peer_poses(nullptr, &pose, sizeof(ogb_pose), 1u, &count)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_poses(peer, &pose, sizeof(ogb_pose), 1u, nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_poses(peer, nullptr, sizeof(ogb_pose), 1u, &count)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_poses(peer, nullptr, sizeof(ogb_pose), 0u, &count)) == OGB_OK);
	CHECK(count == 0u);
	double anchor[3] = { 1.0, 1.0, 1.0 };
	CHECK((ogb_peer_anchor(nullptr, anchor)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_anchor(peer, nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_anchor(peer, anchor)) == OGB_OK);
	CHECK((anchor[0] == 0.0 && anchor[1] == 0.0 && anchor[2] == 0.0));

	const ogb_scripted_input input = neutralScriptedInput();
	CHECK((ogb_peer_set_scripted_input(nullptr, 0u, &input)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_set_scripted_input(peer, 0u, nullptr)) == OGB_INVALID_ARGUMENT);
	const ogb_scripted_input inputBadSize = badSize<ogb_scripted_input>();
	const ogb_scripted_input inputBadVersion = badVersion<ogb_scripted_input>();
	CHECK((ogb_peer_set_scripted_input(peer, 0u, &inputBadSize)) == OGB_BAD_SIZE);
	CHECK((ogb_peer_set_scripted_input(peer, 0u, &inputBadVersion)) == OGB_BAD_VERSION);
	CHECK((ogb_peer_set_scripted_input(peer, OGB_MAX_LOCAL_PLAYERS, &input)) == OGB_INVALID_ARGUMENT);
	ogb_scripted_input inputNaN = input;
	inputNaN.move_stick[1] = kNaN;
	CHECK((ogb_peer_set_scripted_input(peer, 0u, &inputNaN)) == OGB_INVALID_ARGUMENT);
	ogb_scripted_input inputBool = input;
	inputBool.attack_right = 2u;
	CHECK((ogb_peer_set_scripted_input(peer, 0u, &inputBool)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_set_scripted_input(peer, 0u, &input)) == OGB_WRONG_ROLE);
	CHECK((ogb_peer_set_scripted_input(peer, OGB_MAX_LOCAL_PLAYERS - 1u, &input)) == OGB_WRONG_ROLE);

	const ogb_controls controls = prefixed<ogb_controls>();
	const ogb_controls controlsBadSize = badSize<ogb_controls>();
	const ogb_controls controlsBadVersion = badVersion<ogb_controls>();
	CHECK((ogb_peer_set_controls(nullptr, 0u, &controls)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_set_controls(peer, 0u, nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_set_controls(peer, 0u, &controlsBadSize)) == OGB_BAD_SIZE);
	CHECK((ogb_peer_set_controls(peer, 0u, &controlsBadVersion)) == OGB_BAD_VERSION);
	CHECK((ogb_peer_set_controls(peer, OGB_MAX_LOCAL_PLAYERS, &controls)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_set_controls(peer, 0u, &controls)) == OGB_WRONG_ROLE);

	ogb_present present = prefixed<ogb_present>();
	ogb_present presentBadSize = badSize<ogb_present>();
	ogb_present presentBadVersion = badVersion<ogb_present>();
	CHECK((ogb_peer_present(nullptr, &present)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_present(peer, nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_present(peer, &presentBadSize)) == OGB_BAD_SIZE);
	CHECK((ogb_peer_present(peer, &presentBadVersion)) == OGB_BAD_VERSION);
	ogb_present presentReserved = prefixed<ogb_present>();
	presentReserved.struct_size = 8u;
	CHECK((ogb_peer_present(peer, &presentReserved)) == OGB_NOT_IMPLEMENTED);
	CHECK((ogb_peer_present(peer, &present)) == OGB_BAD_SIZE);
	present.element_size = sizeof(ogb_pose_frame);
	present.pose_count = 99u;
	CHECK((ogb_peer_present(peer, &present)) == OGB_OK);
	CHECK(present.pose_count == 0u);

	ogb_world_wanted wanted = prefixed<ogb_world_wanted>();
	wanted.element_size = sizeof(ogb_world_chunk);
	ogb_world_wanted wantedBadSize = badSize<ogb_world_wanted>();
	ogb_world_wanted wantedBadVersion = badVersion<ogb_world_wanted>();
	ogb_world_wanted wantedReserved = prefixed<ogb_world_wanted>();
	wantedReserved.struct_size = 8u;
	ogb_world_wanted wantedBadElement = wanted;
	wantedBadElement.element_size = sizeof(ogb_world_chunk) + 8u;
	ogb_world_wanted wantedNoArray = wanted;
	wantedNoArray.capacity = 1u;
	CHECK((ogb_peer_world_wanted(nullptr, &wanted)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_world_wanted(peer, nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_world_wanted(peer, &wantedBadSize)) == OGB_BAD_SIZE);
	CHECK((ogb_peer_world_wanted(peer, &wantedBadVersion)) == OGB_BAD_VERSION);
	CHECK((ogb_peer_world_wanted(peer, &wantedReserved)) == OGB_NOT_IMPLEMENTED);
	CHECK((ogb_peer_world_wanted(peer, &wantedBadElement)) == OGB_BAD_SIZE);
	CHECK((ogb_peer_world_wanted(peer, &wantedNoArray)) == OGB_INVALID_ARGUMENT);
	wanted.count = 99u;
	CHECK((ogb_peer_world_wanted(peer, &wanted)) == OGB_OK);
	CHECK(wanted.count == 0u);

	ogb_world_released released = prefixed<ogb_world_released>();
	released.element_size = sizeof(ogb_world_chunk);
	ogb_world_released releasedBadSize = badSize<ogb_world_released>();
	ogb_world_released releasedBadVersion = badVersion<ogb_world_released>();
	ogb_world_released releasedBadElement = released;
	releasedBadElement.element_size = 0u;
	CHECK((ogb_peer_world_released(nullptr, &released)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_world_released(peer, nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_world_released(peer, &releasedBadSize)) == OGB_BAD_SIZE);
	CHECK((ogb_peer_world_released(peer, &releasedBadVersion)) == OGB_BAD_VERSION);
	CHECK((ogb_peer_world_released(peer, &releasedBadElement)) == OGB_BAD_SIZE);
	released.count = 99u;
	CHECK((ogb_peer_world_released(peer, &released)) == OGB_OK);
	CHECK(released.count == 0u);

	const ogb_world_offer offer = prefixed<ogb_world_offer>();
	const ogb_world_offer offerBadSize = badSize<ogb_world_offer>();
	const ogb_world_offer offerBadVersion = badVersion<ogb_world_offer>();
	ogb_world_offer offerReserved = prefixed<ogb_world_offer>();
	offerReserved.struct_size = 8u;
	CHECK((ogb_peer_world_offer(nullptr, &offer)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_world_offer(peer, nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_world_offer(peer, &offerBadSize)) == OGB_BAD_SIZE);
	CHECK((ogb_peer_world_offer(peer, &offerBadVersion)) == OGB_BAD_VERSION);
	CHECK((ogb_peer_world_offer(peer, &offerReserved)) == OGB_NOT_IMPLEMENTED);
	CHECK((ogb_peer_world_offer(peer, &offer)) == OGB_INVALID_ARGUMENT);

	ogb_humanoid_model_data model = prefixed<ogb_humanoid_model_data>();
	ogb_humanoid_model_data modelBadSize = badSize<ogb_humanoid_model_data>();
	ogb_humanoid_model_data modelBadVersion = badVersion<ogb_humanoid_model_data>();
	CHECK((ogb_humanoid_model(nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_humanoid_model(&modelBadSize)) == OGB_BAD_SIZE);
	CHECK((ogb_humanoid_model(&modelBadVersion)) == OGB_BAD_VERSION);
	ogb_humanoid_model_data modelReserved = prefixed<ogb_humanoid_model_data>();
	modelReserved.struct_size = 8u;
	CHECK((ogb_humanoid_model(&modelReserved)) == OGB_NOT_IMPLEMENTED);
	ogb_humanoid_model_data modelBadReserved = prefixed<ogb_humanoid_model_data>();
	modelBadReserved.reserved0 = 1u;
	CHECK((ogb_humanoid_model(&modelBadReserved)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_humanoid_model(&model)) == OGB_OK);
	CHECK(model.vertex_count > 0u);
	CHECK(model.index_count > 0u);
	CHECK(model.index_count % 3u == 0u);
	CHECK((model.positions != nullptr && model.normals != nullptr && model.uvs != nullptr && model.tangents != nullptr
		&& model.indices != nullptr));
	CHECK(model.root_to_model_offset[1] < 0.f);
	ogb_humanoid_model_data modelAgain = prefixed<ogb_humanoid_model_data>();
	CHECK((ogb_humanoid_model(&modelAgain)) == OGB_OK);
	CHECK((modelAgain.positions == model.positions && modelAgain.indices == model.indices));

	ogb_palette_data palette = prefixed<ogb_palette_data>();
	ogb_palette_data paletteBadSize = badSize<ogb_palette_data>();
	ogb_palette_data paletteBadVersion = badVersion<ogb_palette_data>();
	CHECK((ogb_palette(nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_palette(&paletteBadSize)) == OGB_BAD_SIZE);
	CHECK((ogb_palette(&paletteBadVersion)) == OGB_BAD_VERSION);
	ogb_palette_data paletteReserved = prefixed<ogb_palette_data>();
	paletteReserved.struct_size = 8u;
	CHECK((ogb_palette(&paletteReserved)) == OGB_NOT_IMPLEMENTED);
	ogb_palette_data paletteBadReserved = prefixed<ogb_palette_data>();
	paletteBadReserved.reserved0 = 1u;
	CHECK((ogb_palette(&paletteBadReserved)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_palette(&palette)) == OGB_OK);
	CHECK(palette.tint_count == OGB_PALETTE_TINT_COUNT);
	CHECK(palette.viz_color_count == OGB_PALETTE_VIZ_COLOR_COUNT);
	for (std::uint32_t index = 0u; index < OGB_PALETTE_TINT_COUNT; ++index)
		CHECK(palette.tints[index][3] == 1.f);
	for (std::uint32_t index = 0u; index < OGB_PALETTE_VIZ_COLOR_COUNT; ++index)
		CHECK(palette.viz_colors[index][3] == 255u);

	ogb_camera_settings cameraSettings{};
	CHECK((ogb_camera_settings_init(nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_camera_settings_init(&cameraSettings)) == OGB_OK);
	CHECK(cameraSettings.struct_size == sizeof(ogb_camera_settings));
	CHECK(cameraSettings.abi_version == OGB_ABI_VERSION);
	CHECK(cameraSettings.iso_pitch_deg == -60.f);
	CHECK(cameraSettings.iso_yaw_deg == 0.f);
	CHECK(cameraSettings.probe_radius_metres == 0.12f);
	CHECK(cameraSettings.collision_test == 1u);
	CHECK(cameraSettings.fov_axis == OGB_FOV_AXIS_SHORTER);
	ogb_camera_settings cameraBadSize = cameraSettings;
	cameraBadSize.struct_size += 4u;
	ogb_camera_settings cameraBadVersion = cameraSettings;
	cameraBadVersion.abi_version += 1u;
	ogb_camera_settings cameraNan = cameraSettings;
	cameraNan.fov_deg = std::numeric_limits<float>::quiet_NaN();
	ogb_camera_settings cameraFlag = cameraSettings;
	cameraFlag.collision_test = 2u;
	ogb_camera_settings cameraProbe = cameraSettings;
	cameraProbe.probe_radius_metres = 0.f;
	ogb_camera_settings cameraAxis = cameraSettings;
	cameraAxis.fov_axis = 2u;
	CHECK((ogb_peer_set_camera_settings(nullptr, &cameraSettings)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_set_camera_settings(peer, nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_set_camera_settings(peer, &cameraBadSize)) == OGB_BAD_SIZE);
	CHECK((ogb_peer_set_camera_settings(peer, &cameraBadVersion)) == OGB_BAD_VERSION);
	CHECK((ogb_peer_set_camera_settings(peer, &cameraNan)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_set_camera_settings(peer, &cameraFlag)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_set_camera_settings(peer, &cameraProbe)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_set_camera_settings(peer, &cameraAxis)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_set_camera_settings(peer, &cameraSettings)) == OGB_WRONG_ROLE);

	ogb_camera_view cameraView = prefixed<ogb_camera_view>();
	ogb_camera_view cameraViewBadSize = badSize<ogb_camera_view>();
	ogb_camera_view cameraViewBadVersion = badVersion<ogb_camera_view>();
	const float wide = 16.f / 9.f;
	CHECK((ogb_peer_camera(nullptr, 0u, wide, &cameraView)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_camera(peer, 0u, wide, nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_camera(peer, 0u, wide, &cameraViewBadSize)) == OGB_BAD_SIZE);
	CHECK((ogb_peer_camera(peer, 0u, wide, &cameraViewBadVersion)) == OGB_BAD_VERSION);
	CHECK((ogb_peer_camera(peer, OGB_MAX_LOCAL_PLAYERS, wide, &cameraView)) == OGB_INVALID_ARGUMENT);
	for (const float aspect : { 0.f, -1.f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity() })
	{
		INFO("aspect " << aspect);
		CHECK((ogb_peer_camera(peer, 0u, aspect, &cameraView)) == OGB_INVALID_ARGUMENT);
	}
	CHECK((ogb_peer_camera(peer, 0u, wide, &cameraView)) == OGB_WRONG_ROLE);

	std::uint8_t localIndex = 0u;
	ogb_local_player players[8] = {};
	char notice[16] = {};
	std::uint32_t length = 0u;
	CHECK((ogb_peer_local_player_join(nullptr, &localIndex)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_local_player_join(peer, nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_local_player_join(peer, &localIndex)) == OGB_WRONG_ROLE);
	CHECK((ogb_peer_local_player_leave(nullptr, &localIndex)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_local_player_leave(peer, nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_local_player_leave(peer, &localIndex)) == OGB_WRONG_ROLE);
	CHECK((ogb_peer_local_player_request(nullptr, OGB_LOCAL_PLAYER_JOIN, 0u)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_local_player_request(peer, 0u, 0u)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_local_player_request(peer, OGB_LOCAL_PLAYER_JOIN, 0u)) == OGB_WRONG_ROLE);
	CHECK((ogb_peer_local_players(nullptr, players, sizeof(ogb_local_player), &count)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_local_players(peer, players, sizeof(ogb_local_player), &count)) == OGB_WRONG_ROLE);
	CHECK((ogb_peer_local_player_notice(nullptr, notice, sizeof(notice), &length)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_local_player_notice(peer, notice, sizeof(notice), &length)) == OGB_WRONG_ROLE);
	const char* add = nullptr;
	const char* remove = nullptr;
	CHECK((ogb_local_coop_key_names(nullptr, &remove)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_local_coop_key_names(&add, nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_local_coop_key_names(&add, &remove)) == OGB_OK);
	CHECK(std::string(add) == "Tab");
	CHECK(std::string(remove) == "End");

	PeerHandle client(clientConfig(1u));
	ogb_peer* const clientPeer = client.peer;
	CHECK((ogb_peer_set_scripted_input(clientPeer, 0u, &input)) == OGB_BAD_STATE);
	CHECK((ogb_peer_set_controls(clientPeer, 0u, &controls)) == OGB_BAD_STATE);
	CHECK((ogb_peer_set_camera_settings(clientPeer, &cameraSettings)) == OGB_OK);
	CHECK((ogb_peer_camera(clientPeer, 0u, wide, &cameraView)) == OGB_BAD_STATE);
	CHECK((ogb_peer_local_player_join(clientPeer, nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_local_player_join(clientPeer, &localIndex)) == OGB_BAD_STATE);
	CHECK((ogb_peer_local_player_leave(clientPeer, nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_local_player_leave(clientPeer, &localIndex)) == OGB_BAD_STATE);
	CHECK((ogb_peer_local_player_request(clientPeer, OGB_LOCAL_PLAYER_JOIN, OGB_MAX_LOCAL_PLAYERS)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_local_player_request(clientPeer, 3u, 1u)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_local_player_request(clientPeer, OGB_LOCAL_PLAYER_JOIN, 1u)) == OGB_BAD_STATE);
	CHECK((ogb_peer_local_players(clientPeer, nullptr, sizeof(ogb_local_player), &count)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_local_players(clientPeer, players, sizeof(ogb_local_player), nullptr)) == OGB_INVALID_ARGUMENT);
	for (ogb_local_player& player : players)
		player = ogb_local_player{ 99u, 99u, 99u, 99u };
	count = 99u;
	CHECK((ogb_peer_local_players(clientPeer, players, sizeof(ogb_local_player), &count)) == OGB_OK);
	CHECK(count == OGB_MAX_LOCAL_PLAYERS);
	for (std::uint32_t index = 0u; index < OGB_MAX_LOCAL_PLAYERS; ++index)
	{
		INFO("local player " << index);
		CHECK(players[index].state == OGB_LOCAL_PLAYER_ABSENT);
		CHECK(players[index].sim_id == 0u);
		CHECK(players[index].last_refusal == OGB_REFUSAL_NONE);
		CHECK(players[index].refusal_serial == 0u);
	}
	CHECK(players[OGB_MAX_LOCAL_PLAYERS].state == 99u);
	CHECK((ogb_peer_local_player_notice(clientPeer, notice, sizeof(notice), nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_local_player_notice(clientPeer, nullptr, 4u, &length)) == OGB_INVALID_ARGUMENT);
	length = 99u;
	CHECK((ogb_peer_local_player_notice(clientPeer, nullptr, 0u, &length)) == OGB_OK);
	CHECK(length == 0u);
	notice[0] = 'x';
	CHECK((ogb_peer_local_player_notice(clientPeer, notice, sizeof(notice), &length)) == OGB_OK);
	CHECK(length == 0u);
	CHECK(notice[0] == '\0');
	CHECK((ogb_peer_open(clientPeer)) == OGB_OK);
	CHECK((ogb_peer_open(clientPeer)) == OGB_BAD_STATE);
	CHECK((ogb_peer_set_scripted_input(clientPeer, 0u, &input)) == OGB_NOT_READY);
	CHECK((ogb_peer_set_scripted_input(clientPeer, 1u, &input)) == OGB_OK);
	CHECK(countersOf(clientPeer).local_inputs_dropped == 1u);
	CHECK((ogb_peer_start_session(clientPeer)) == OGB_NOT_READY);
	CHECK((ogb_peer_frame(clientPeer, 0.01)) == OGB_OK);
	CHECK(infoOf(clientPeer).link_state != OGB_LINK_CONNECTED);
	CHECK(infoOf(clientPeer).link_state != OGB_LINK_NONE);
	CHECK((ogb_peer_local_player_join(clientPeer, &localIndex)) == OGB_NOT_CONNECTED);
	CHECK((ogb_peer_local_player_leave(clientPeer, &localIndex)) == OGB_NOT_CONNECTED);
	CHECK((ogb_peer_local_player_request(clientPeer, OGB_LOCAL_PLAYER_JOIN, 1u)) == OGB_NOT_CONNECTED);
	CHECK(countersOf(clientPeer).local_player_requests == 0u);
	CHECK((ogb_peer_stop(clientPeer)) == OGB_OK);
	CHECK((ogb_peer_local_player_join(clientPeer, &localIndex)) == OGB_BAD_STATE);
	CHECK((ogb_peer_local_player_request(clientPeer, OGB_LOCAL_PLAYER_LEAVE, 1u)) == OGB_BAD_STATE);
	CHECK((ogb_peer_stop(clientPeer)) == OGB_BAD_STATE);
	CHECK((ogb_peer_frame(clientPeer, 0.01)) == OGB_BAD_STATE);
	CHECK((ogb_peer_start_session(clientPeer)) == OGB_ALREADY_STARTED);
	CHECK(infoOf(clientPeer).phase == OGB_PHASE_STOPPED);
}

TEST_CASE("OgbCapi.OpenRefusesABoundPort", "[ogb]")
{
	PeerHandle first(authorityConfig());
	REQUIRE(ogb_peer_open(first.peer) == OGB_OK);
	const std::uint16_t port = infoOf(first.peer).bound_port;
	CHECK(port != 0u);
	ogb_peer_config second = authorityConfig();
	second.bind_port = port;
	PeerHandle taken(second);
	CHECK((ogb_peer_open(taken.peer)) == OGB_OPEN_FAILED);
	CHECK(infoOf(taken.peer).phase == OGB_PHASE_CREATED);
}

TEST_CASE("OgbCapi.EveryPeerCallFromAnotherThreadReturnsWrongThread", "[ogb]")
{
	PeerHandle handle(authorityConfig());
	ogb_peer* const peer = handle.peer;
	std::vector<ogb_status> statuses;
	std::thread other([&]
	{
		ogb_peer_info info = prefixed<ogb_peer_info>();
		ogb_counters counters = prefixed<ogb_counters>();
		ogb_brawler brawler{};
		ogb_pose pose{};
		std::uint32_t count = 0u;
		double anchor[3] = {};
		const ogb_scripted_input input = neutralScriptedInput();
		const ogb_controls controls = prefixed<ogb_controls>();
		ogb_present present = prefixed<ogb_present>();
		const ogb_camera_settings cameraSettings = prefixed<ogb_camera_settings>();
		ogb_camera_view cameraView = prefixed<ogb_camera_view>();
		ogb_world_wanted wanted = prefixed<ogb_world_wanted>();
		const ogb_world_offer offer = prefixed<ogb_world_offer>();
		ogb_world_released released = prefixed<ogb_world_released>();
		std::uint8_t localIndex = 0u;
		ogb_local_player players[8] = {};
		char notice[8] = {};
		statuses.push_back(ogb_peer_open(peer));
		statuses.push_back(ogb_peer_start_session(peer));
		statuses.push_back(ogb_peer_frame(peer, 0.01));
		statuses.push_back(ogb_peer_stop(peer));
		statuses.push_back(ogb_peer_info_get(peer, &info));
		statuses.push_back(ogb_peer_counters(peer, &counters));
		statuses.push_back(ogb_peer_brawlers(peer, &brawler, sizeof(ogb_brawler), 1u, &count));
		statuses.push_back(ogb_peer_poses(peer, &pose, sizeof(ogb_pose), 1u, &count));
		statuses.push_back(ogb_peer_anchor(peer, anchor));
		statuses.push_back(ogb_peer_set_scripted_input(peer, 0u, &input));
		statuses.push_back(ogb_peer_set_controls(peer, 0u, &controls));
		statuses.push_back(ogb_peer_present(peer, &present));
		statuses.push_back(ogb_peer_set_camera_settings(peer, &cameraSettings));
		statuses.push_back(ogb_peer_camera(peer, 0u, 1.f, &cameraView));
		statuses.push_back(ogb_peer_world_wanted(peer, &wanted));
		statuses.push_back(ogb_peer_world_offer(peer, &offer));
		statuses.push_back(ogb_peer_local_player_join(peer, &localIndex));
		statuses.push_back(ogb_peer_local_player_leave(peer, &localIndex));
		statuses.push_back(ogb_peer_local_player_request(peer, 0u, 0u));
		statuses.push_back(ogb_peer_local_players(peer, players, sizeof(ogb_local_player), &count));
		statuses.push_back(ogb_peer_local_player_notice(peer, notice, sizeof(notice), &count));
		statuses.push_back(ogb_peer_world_released(peer, &released));
		statuses.push_back(ogb_peer_destroy(peer));
	});
	other.join();
	REQUIRE(statuses.size() == 23u);
	for (std::size_t index = 0u; index < statuses.size(); ++index)
	{
		INFO("call " << index);
		CHECK((statuses[index]) == OGB_WRONG_THREAD);
	}
	if (statuses.back() != OGB_WRONG_THREAD)
	{
		handle.peer = nullptr;
		return;
	}
	CHECK(infoOf(peer).phase == OGB_PHASE_CREATED);
	CHECK(ogb_peer_open(peer) == OGB_OK);
	CHECK(ogb_peer_stop(peer) == OGB_OK);
}

TEST_CASE("OgbCapi.EveryListTakesItsVersionZeroElementSize", "[ogb]")
{
	PeerHandle server(authorityConfig());
	PeerHandle client(clientConfig(1u));
	std::vector<ogb_brawler> brawlers(2u);
	std::vector<ogb_pose> poses(2u);
	ogb_local_player players[8] = {};
	std::uint32_t count = 99u;
	for (const std::uint32_t wrong : { 0u, static_cast<std::uint32_t>(sizeof(ogb_brawler)) - 4u, static_cast<std::uint32_t>(sizeof(ogb_brawler)) + 4u })
	{
		INFO("brawler element size " << wrong);
		CHECK(ogb_peer_brawlers(server.peer, brawlers.data(), wrong, 2u, &count) == OGB_BAD_SIZE);
		CHECK(ogb_peer_brawlers(server.peer, nullptr, wrong, 0u, &count) == OGB_BAD_SIZE);
	}
	for (const std::uint32_t wrong : { 0u, static_cast<std::uint32_t>(sizeof(ogb_pose)) - 8u, static_cast<std::uint32_t>(sizeof(ogb_pose)) + 8u })
	{
		INFO("pose element size " << wrong);
		CHECK(ogb_peer_poses(server.peer, poses.data(), wrong, 2u, &count) == OGB_BAD_SIZE);
		CHECK(ogb_peer_poses(server.peer, nullptr, wrong, 0u, &count) == OGB_BAD_SIZE);
	}
	for (const std::uint32_t wrong : { 0u, static_cast<std::uint32_t>(sizeof(ogb_local_player)) - 4u,
		static_cast<std::uint32_t>(sizeof(ogb_local_player)) + 4u })
	{
		INFO("local player element size " << wrong);
		CHECK(ogb_peer_local_players(client.peer, players, wrong, &count) == OGB_BAD_SIZE);
		CHECK(ogb_peer_local_players(server.peer, players, wrong, &count) == OGB_BAD_SIZE);
	}
	count = 99u;
	CHECK(ogb_peer_brawlers(server.peer, brawlers.data(), sizeof(ogb_brawler), 2u, &count) == OGB_OK);
	CHECK(count == 0u);
	count = 99u;
	CHECK(ogb_peer_poses(server.peer, poses.data(), sizeof(ogb_pose), 2u, &count) == OGB_OK);
	CHECK(count == 0u);
	for (const std::uint32_t wrong : { 0u, static_cast<std::uint32_t>(sizeof(ogb_pose_frame)) - 4u,
		static_cast<std::uint32_t>(sizeof(ogb_pose_frame)) + 4u })
	{
		INFO("pose frame element size " << wrong);
		ogb_present present{};
		present.struct_size = sizeof(ogb_present);
		present.abi_version = OGB_ABI_VERSION;
		present.element_size = wrong;
		CHECK(ogb_peer_present(server.peer, &present) == OGB_BAD_SIZE);
		CHECK(ogb_peer_present(client.peer, &present) == OGB_BAD_SIZE);
	}
	CHECK(ogb_peer_local_players(client.peer, players, sizeof(ogb_local_player), &count) == OGB_OK);
	CHECK(count == OGB_MAX_LOCAL_PLAYERS);
	CHECK(ogb_peer_local_players(server.peer, players, sizeof(ogb_local_player), &count) == OGB_WRONG_ROLE);
}

TEST_CASE("OgbCapi.CountersTakeTheBOneGateSizeAndFillOnlyItsFields", "[ogb]")
{
	PeerHandle server(authorityConfig());
	constexpr std::uint32_t kGateBytes = 56u;
	std::vector<unsigned char> bytes(sizeof(ogb_counters), 0xABu);
	ogb_counters header{};
	header.struct_size = kGateBytes;
	header.abi_version = OGB_ABI_VERSION;
	std::memcpy(bytes.data(), &header, 8u);
	CHECK(ogb_peer_counters(server.peer, reinterpret_cast<ogb_counters*>(bytes.data())) == OGB_OK);
	ogb_counters written{};
	std::memcpy(&written, bytes.data(), sizeof(written));
	CHECK(written.struct_size == kGateBytes);
	CHECK(written.frames == 0u);
	for (std::size_t index = kGateBytes; index < bytes.size(); ++index)
	{
		INFO("byte " << index);
		CHECK(bytes[index] == 0xABu);
	}
	for (const std::uint32_t wrong : { kGateBytes - 8u, kGateBytes + 4u, static_cast<std::uint32_t>(sizeof(ogb_counters)) + 8u })
	{
		INFO("struct_size " << wrong);
		ogb_counters counters{};
		counters.struct_size = wrong;
		counters.abi_version = OGB_ABI_VERSION;
		CHECK(ogb_peer_counters(server.peer, &counters) == OGB_BAD_SIZE);
	}
}

TEST_CASE("OgbCapi.CountersTakeTheCoopGateSizeAndFillOnlyItsFields", "[ogb]")
{
	PeerHandle server(authorityConfig());
	constexpr std::uint32_t kCoopBytes = 80u;
	static_assert(offsetof(ogb_counters, chunks_added) == kCoopBytes, "the terrain counters start where task 54's 80 bytes ended");
	std::vector<unsigned char> bytes(sizeof(ogb_counters), 0xABu);
	ogb_counters header{};
	header.struct_size = kCoopBytes;
	header.abi_version = OGB_ABI_VERSION;
	std::memcpy(bytes.data(), &header, 8u);
	CHECK(ogb_peer_counters(server.peer, reinterpret_cast<ogb_counters*>(bytes.data())) == OGB_OK);
	ogb_counters written{};
	std::memcpy(&written, bytes.data(), sizeof(written));
	CHECK(written.struct_size == kCoopBytes);
	CHECK(written.seats_free == 0u);
	for (std::size_t index = kCoopBytes; index < bytes.size(); ++index)
	{
		INFO("byte " << index);
		CHECK(bytes[index] == 0xABu);
	}
	ogb_counters full = prefixed<ogb_counters>();
	CHECK(ogb_peer_counters(server.peer, &full) == OGB_OK);
	CHECK(full.struct_size == sizeof(ogb_counters));
	CHECK(full.chunks_loaded == 0u);
}

TEST_CASE("OgbCapi.CountersTakeTheTerrainGateSizeAndFillOnlyItsFields", "[ogb]")
{
	PeerHandle server(authorityConfig());
	constexpr std::uint32_t kTerrainBytes = 104u;
	static_assert(offsetof(ogb_counters, anchor_range_crossings) == kTerrainBytes,
		"the anchor counter starts where the B2 gate's 104 bytes ended");
	std::vector<unsigned char> bytes(sizeof(ogb_counters), 0xABu);
	ogb_counters header{};
	header.struct_size = kTerrainBytes;
	header.abi_version = OGB_ABI_VERSION;
	std::memcpy(bytes.data(), &header, 8u);
	CHECK(ogb_peer_counters(server.peer, reinterpret_cast<ogb_counters*>(bytes.data())) == OGB_OK);
	ogb_counters written{};
	std::memcpy(&written, bytes.data(), sizeof(written));
	CHECK(written.struct_size == kTerrainBytes);
	CHECK(written.chunks_loaded == 0u);
	for (std::size_t index = kTerrainBytes; index < bytes.size(); ++index)
	{
		INFO("byte " << index);
		CHECK(bytes[index] == 0xABu);
	}
	ogb_counters full = prefixed<ogb_counters>();
	CHECK(ogb_peer_counters(server.peer, &full) == OGB_OK);
	CHECK(full.struct_size == sizeof(ogb_counters));
	CHECK(full.anchor_range_crossings == 0u);
	CHECK(full.reserved2 == 0u);
}

namespace
{
struct ConnectedClientStatuses
{
	bool        done = false;
	ogb_status  leaveWithOnlyThePrimary = -1;
	ogb_status  joins[3] = { -1, -1, -1 };
	std::uint8_t joinIndices[3] = { 0u, 0u, 0u };
	ogb_status  fourthJoin = -1;
	ogb_status  noticeStatus = -1;
	std::string notice;
	std::uint32_t noticeLength = 0u;
	std::uint32_t requests = 0u;
};

ConnectedClientStatuses connectedClientStatuses()
{
	auto result = std::make_shared<ConnectedClientStatuses>();
	auto finished = std::make_shared<std::atomic<bool>>(false);
	PeerThread server(authorityConfig());
	REQUIRE(server.waitOpened(20.0));
	PeerThread client(clientConfig(server.boundPort()), [result, finished](ogb_peer* peer)
	{
		if (finished->load() || infoOf(peer).link_state != OGB_LINK_CONNECTED)
			return;
		std::uint8_t index = 0u;
		result->leaveWithOnlyThePrimary = ogb_peer_local_player_leave(peer, &index);
		for (int join = 0; join < 3; ++join)
		{
			result->joins[join] = ogb_peer_local_player_join(peer, &index);
			result->joinIndices[join] = index;
		}
		result->fourthJoin = ogb_peer_local_player_join(peer, &index);
		char text[128] = {};
		result->noticeStatus = ogb_peer_local_player_notice(peer, text, sizeof(text), &result->noticeLength);
		result->notice = text;
		result->requests = countersOf(peer).local_player_requests;
		result->done = true;
		finished->store(true);
	});
	waitUntil([&] { return finished->load(); }, 20.0);
	client.join();
	server.join();
	return *result;
}
} // namespace

TEST_CASE("OgbCapi.AConnectedClientRefusesALeaveWithOnlyThePrimaryAndAFifthLocalPlayerWithTheNotice", "[ogb]")
{
	const ConnectedClientStatuses statuses = connectedClientStatuses();
	REQUIRE(statuses.done);
	CHECK(statuses.leaveWithOnlyThePrimary == OGB_NO_LOCAL_PLAYER);
	for (int join = 0; join < 3; ++join)
	{
		INFO("join " << join);
		CHECK(statuses.joins[join] == OGB_OK);
		CHECK(statuses.joinIndices[join] == static_cast<std::uint8_t>(join + 1));
	}
	CHECK(statuses.fourthJoin == OGB_LOCAL_PLAYER_LIMIT);
	CHECK(statuses.requests == 3u);
	CHECK(statuses.noticeStatus == OGB_OK);
	CHECK(statuses.notice == "No local player added: this PC already has 4, the most one PC can have.");
	CHECK(statuses.noticeLength == statuses.notice.size());
}

TEST_CASE("OgbCapi.ZEveryStatusCodeOfVersionZeroWasSeen", "[ogb]")
{
	std::set<ogb_status> seen;
	ogb_peer_config config = authorityConfig();
	seen.insert(ogb_peer_config_init(&config, OGB_ROLE_AUTHORITY));
	seen.insert(ogb_peer_config_init(nullptr, OGB_ROLE_AUTHORITY));
	std::uint8_t identity[32] = {};
	ogb_peer_config badSizeConfig = authorityConfig();
	badSizeConfig.struct_size += 4u;
	seen.insert(ogb_peer_config_identity(&badSizeConfig, identity));
	ogb_peer_config badVersionConfig = authorityConfig();
	badVersionConfig.abi_version = OGB_ABI_VERSION + 1u;
	seen.insert(ogb_peer_config_identity(&badVersionConfig, identity));

	PeerHandle server(authorityConfig());
	ogb_status wrongThread = OGB_OK;
	std::thread([&] { wrongThread = ogb_peer_open(server.peer); }).join();
	seen.insert(wrongThread);
	seen.insert(ogb_peer_frame(server.peer, 0.01));
	const ogb_scripted_input input = neutralScriptedInput();
	seen.insert(ogb_peer_set_scripted_input(server.peer, 0u, &input));
	REQUIRE(ogb_peer_open(server.peer) == OGB_OK);
	ogb_peer_config taken = authorityConfig();
	taken.bind_port = infoOf(server.peer).bound_port;
	PeerHandle second(taken);
	seen.insert(ogb_peer_open(second.peer));
	REQUIRE(ogb_peer_stop(server.peer) == OGB_OK);
	seen.insert(ogb_peer_start_session(server.peer));

	PeerHandle client(clientConfig(1u));
	REQUIRE(ogb_peer_open(client.peer) == OGB_OK);
	seen.insert(ogb_peer_start_session(client.peer));
	std::uint8_t localIndex = 0u;
	seen.insert(ogb_peer_local_player_join(client.peer, &localIndex));
	{
		ogb_humanoid_model_data model{};
		model.struct_size = 8u;
		model.abi_version = OGB_ABI_VERSION;
		seen.insert(ogb_humanoid_model(&model));
	}
	const ConnectedClientStatuses connected = connectedClientStatuses();
	REQUIRE(connected.done);
	seen.insert(connected.leaveWithOnlyThePrimary);
	seen.insert(connected.fourthJoin);
	{
		const ogb_world_manifest manifest = terrainManifest(8u);
		ogb_peer_config worldConfig = authorityConfig();
		setSpawnPoints(worldConfig, { { 4.f, 3.f, 4.f } });
		ogb_peer* worldPeer = nullptr;
		REQUIRE(ogb_peer_create_world(&worldConfig, &manifest, &worldPeer) == OGB_OK);
		TerrainHost terrain(manifest, 1u);
		std::vector<float> heights;
		const ogb_world_offer far = terrain.offerOf(40, 40, heights);
		seen.insert(ogb_peer_world_offer(worldPeer, &far));
		ogb_world_offer wrong = terrain.offerOf(0, 0, heights);
		wrong.content_hash ^= 1u;
		seen.insert(ogb_peer_world_offer(worldPeer, &wrong));
		REQUIRE(ogb_peer_destroy(worldPeer) == OGB_OK);
	}

	const std::set<ogb_status> expected{ OGB_OK, OGB_INVALID_ARGUMENT, OGB_BAD_SIZE, OGB_BAD_VERSION, OGB_WRONG_THREAD, OGB_BAD_STATE,
		OGB_ALREADY_STARTED, OGB_NOT_READY, OGB_WRONG_ROLE, OGB_OPEN_FAILED, OGB_NOT_IMPLEMENTED, OGB_LOCAL_PLAYER_LIMIT, OGB_NOT_CONNECTED,
		OGB_NO_LOCAL_PLAYER, OGB_HASH_MISMATCH, OGB_NOT_WANTED };
	INFO("seen " << seen.size() << " codes");
	CHECK(seen == expected);
}
