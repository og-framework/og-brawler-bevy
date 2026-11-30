// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCapi-rationale.md

#include <catch_amalgamated.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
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
	CHECK(refused([](ogb_peer_config& c) { c.max_players = OGB_MAX_BRAWLERS; }) == OGB_OK);
	CHECK(refused([](ogb_peer_config& c) { c.max_players = 5u; }) == OGB_NOT_IMPLEMENTED);
	CHECK(refused([](ogb_peer_config& c) { c.max_local_players_per_connection = OGB_MAX_LOCAL_PLAYERS; }) == OGB_OK);
	CHECK(refused([](ogb_peer_config& c) { c.max_local_players_per_connection = 2u; }) == OGB_NOT_IMPLEMENTED);
	CHECK(refused([](ogb_peer_config& c) { c.seat_primary_on_connect = 1u; }) == OGB_OK);
	CHECK(refused([](ogb_peer_config& c) { c.seat_primary_on_connect = 2u; }) == OGB_NOT_IMPLEMENTED);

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
	CHECK((ogb_peer_set_scripted_input(peer, 1u, &input)) == OGB_INVALID_ARGUMENT);
	ogb_scripted_input inputNaN = input;
	inputNaN.move_stick[1] = kNaN;
	CHECK((ogb_peer_set_scripted_input(peer, 0u, &inputNaN)) == OGB_INVALID_ARGUMENT);
	ogb_scripted_input inputBool = input;
	inputBool.attack_right = 2u;
	CHECK((ogb_peer_set_scripted_input(peer, 0u, &inputBool)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_set_scripted_input(peer, 0u, &input)) == OGB_WRONG_ROLE);

	const ogb_controls controls = prefixed<ogb_controls>();
	const ogb_controls controlsBadSize = badSize<ogb_controls>();
	const ogb_controls controlsBadVersion = badVersion<ogb_controls>();
	CHECK((ogb_peer_set_controls(nullptr, 0u, &controls)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_set_controls(peer, 0u, nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_set_controls(peer, 0u, &controlsBadSize)) == OGB_BAD_SIZE);
	CHECK((ogb_peer_set_controls(peer, 0u, &controlsBadVersion)) == OGB_BAD_VERSION);
	CHECK((ogb_peer_set_controls(peer, 2u, &controls)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_set_controls(peer, 0u, &controls)) == OGB_WRONG_ROLE);

	ogb_present present = prefixed<ogb_present>();
	ogb_present presentBadSize = badSize<ogb_present>();
	ogb_present presentBadVersion = badVersion<ogb_present>();
	CHECK((ogb_peer_present(nullptr, &present)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_present(peer, nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_present(peer, &presentBadSize)) == OGB_BAD_SIZE);
	CHECK((ogb_peer_present(peer, &presentBadVersion)) == OGB_BAD_VERSION);
	CHECK((ogb_peer_present(peer, &present)) == OGB_NOT_IMPLEMENTED);

	ogb_world_wanted wanted = prefixed<ogb_world_wanted>();
	ogb_world_wanted wantedBadSize = badSize<ogb_world_wanted>();
	ogb_world_wanted wantedBadVersion = badVersion<ogb_world_wanted>();
	CHECK((ogb_peer_world_wanted(nullptr, &wanted)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_world_wanted(peer, nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_world_wanted(peer, &wantedBadSize)) == OGB_BAD_SIZE);
	CHECK((ogb_peer_world_wanted(peer, &wantedBadVersion)) == OGB_BAD_VERSION);
	CHECK((ogb_peer_world_wanted(peer, &wanted)) == OGB_NOT_IMPLEMENTED);

	const ogb_world_offer offer = prefixed<ogb_world_offer>();
	const ogb_world_offer offerBadSize = badSize<ogb_world_offer>();
	const ogb_world_offer offerBadVersion = badVersion<ogb_world_offer>();
	CHECK((ogb_peer_world_offer(nullptr, &offer)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_world_offer(peer, nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_world_offer(peer, &offerBadSize)) == OGB_BAD_SIZE);
	CHECK((ogb_peer_world_offer(peer, &offerBadVersion)) == OGB_BAD_VERSION);
	CHECK((ogb_peer_world_offer(peer, &offer)) == OGB_NOT_IMPLEMENTED);

	ogb_humanoid_model_data model = prefixed<ogb_humanoid_model_data>();
	ogb_humanoid_model_data modelBadSize = badSize<ogb_humanoid_model_data>();
	ogb_humanoid_model_data modelBadVersion = badVersion<ogb_humanoid_model_data>();
	CHECK((ogb_humanoid_model(nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_humanoid_model(&modelBadSize)) == OGB_BAD_SIZE);
	CHECK((ogb_humanoid_model(&modelBadVersion)) == OGB_BAD_VERSION);
	CHECK((ogb_humanoid_model(&model)) == OGB_NOT_IMPLEMENTED);

	ogb_palette_data palette = prefixed<ogb_palette_data>();
	ogb_palette_data paletteBadSize = badSize<ogb_palette_data>();
	ogb_palette_data paletteBadVersion = badVersion<ogb_palette_data>();
	CHECK((ogb_palette(nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_palette(&paletteBadSize)) == OGB_BAD_SIZE);
	CHECK((ogb_palette(&paletteBadVersion)) == OGB_BAD_VERSION);
	CHECK((ogb_palette(&palette)) == OGB_NOT_IMPLEMENTED);

	std::uint8_t localIndex = 0u;
	ogb_local_player players[8] = {};
	char notice[16] = {};
	std::uint32_t length = 0u;
	CHECK((ogb_peer_local_player_join(nullptr, &localIndex)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_local_player_join(peer, &localIndex)) == OGB_WRONG_ROLE);
	CHECK((ogb_peer_local_player_leave(nullptr, &localIndex)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_local_player_leave(peer, &localIndex)) == OGB_WRONG_ROLE);
	CHECK((ogb_peer_local_player_request(nullptr, 0u, 0u)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_local_player_request(peer, 0u, 0u)) == OGB_WRONG_ROLE);
	CHECK((ogb_peer_local_players(nullptr, players, sizeof(ogb_local_player), &count)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_local_players(peer, players, sizeof(ogb_local_player), &count)) == OGB_WRONG_ROLE);
	CHECK((ogb_peer_local_player_notice(nullptr, notice, sizeof(notice), &length)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_local_player_notice(peer, notice, sizeof(notice), &length)) == OGB_WRONG_ROLE);
	const char* add = nullptr;
	const char* remove = nullptr;
	CHECK((ogb_local_coop_key_names(nullptr, &remove)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_local_coop_key_names(&add, nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_local_coop_key_names(&add, &remove)) == OGB_NOT_IMPLEMENTED);

	PeerHandle client(clientConfig(1u));
	ogb_peer* const clientPeer = client.peer;
	CHECK((ogb_peer_set_scripted_input(clientPeer, 0u, &input)) == OGB_BAD_STATE);
	CHECK((ogb_peer_set_controls(clientPeer, 0u, &controls)) == OGB_NOT_IMPLEMENTED);
	CHECK((ogb_peer_local_player_join(clientPeer, nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_local_player_join(clientPeer, &localIndex)) == OGB_NOT_IMPLEMENTED);
	CHECK((ogb_peer_local_player_leave(clientPeer, nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_local_player_leave(clientPeer, &localIndex)) == OGB_NOT_IMPLEMENTED);
	CHECK((ogb_peer_local_player_request(clientPeer, 0u, OGB_MAX_LOCAL_PLAYERS)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_local_player_request(clientPeer, 0u, 1u)) == OGB_NOT_IMPLEMENTED);
	CHECK((ogb_peer_local_players(clientPeer, nullptr, sizeof(ogb_local_player), &count)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_local_players(clientPeer, players, sizeof(ogb_local_player), nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_local_players(clientPeer, players, sizeof(ogb_local_player), &count)) == OGB_NOT_IMPLEMENTED);
	CHECK((ogb_peer_local_player_notice(clientPeer, notice, sizeof(notice), nullptr)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_local_player_notice(clientPeer, nullptr, 4u, &length)) == OGB_INVALID_ARGUMENT);
	CHECK((ogb_peer_local_player_notice(clientPeer, nullptr, 0u, &length)) == OGB_NOT_IMPLEMENTED);
	CHECK((ogb_peer_open(clientPeer)) == OGB_OK);
	CHECK((ogb_peer_open(clientPeer)) == OGB_BAD_STATE);
	CHECK((ogb_peer_set_scripted_input(clientPeer, 0u, &input)) == OGB_NOT_READY);
	CHECK((ogb_peer_start_session(clientPeer)) == OGB_NOT_READY);
	CHECK((ogb_peer_frame(clientPeer, 0.01)) == OGB_OK);
	CHECK(infoOf(clientPeer).link_state != OGB_LINK_CONNECTED);
	CHECK(infoOf(clientPeer).link_state != OGB_LINK_NONE);
	CHECK((ogb_peer_stop(clientPeer)) == OGB_OK);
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
		ogb_world_wanted wanted = prefixed<ogb_world_wanted>();
		const ogb_world_offer offer = prefixed<ogb_world_offer>();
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
		statuses.push_back(ogb_peer_world_wanted(peer, &wanted));
		statuses.push_back(ogb_peer_world_offer(peer, &offer));
		statuses.push_back(ogb_peer_local_player_join(peer, &localIndex));
		statuses.push_back(ogb_peer_local_player_leave(peer, &localIndex));
		statuses.push_back(ogb_peer_local_player_request(peer, 0u, 0u));
		statuses.push_back(ogb_peer_local_players(peer, players, sizeof(ogb_local_player), &count));
		statuses.push_back(ogb_peer_local_player_notice(peer, notice, sizeof(notice), &count));
		statuses.push_back(ogb_peer_destroy(peer));
	});
	other.join();
	REQUIRE(statuses.size() == 20u);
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
	CHECK(ogb_peer_local_players(client.peer, players, sizeof(ogb_local_player), &count) == OGB_NOT_IMPLEMENTED);
	CHECK(ogb_peer_local_players(server.peer, players, sizeof(ogb_local_player), &count) == OGB_WRONG_ROLE);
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
	ogb_peer_config coopConfig = authorityConfig();
	coopConfig.max_players = 5u;
	seen.insert(ogb_peer_config_identity(&coopConfig, identity));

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

	const std::set<ogb_status> expected{ OGB_OK, OGB_INVALID_ARGUMENT, OGB_BAD_SIZE, OGB_BAD_VERSION, OGB_WRONG_THREAD, OGB_BAD_STATE,
		OGB_ALREADY_STARTED, OGB_NOT_READY, OGB_WRONG_ROLE, OGB_OPEN_FAILED, OGB_NOT_IMPLEMENTED };
	INFO("seen " << seen.size() << " codes");
	CHECK(seen == expected);
}
