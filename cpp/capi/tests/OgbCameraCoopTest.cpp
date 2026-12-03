// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCamera-rationale.md

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "../OgbControls.h"
#include "OgbCapiTestKit.h"
#include "glm/geometric.hpp"
#include "glm/gtc/quaternion.hpp"
#include "og_brawler.h"

namespace
{
using namespace ogbCapiTest;

constexpr float         kAspect = 16.f / 9.f;
constexpr std::uint64_t kSettleFrames = 100u;
constexpr std::uint64_t kSharedFrames = 120u;
constexpr std::uint64_t kAfterFrames = 60u;
constexpr double        kRunSeconds = 60.0;

const std::vector<std::vector<float>> kSpawnPoints{ { 3.f, 2.f, -3.f }, { -3.f, 2.f, 3.f }, { 6.f, 2.f, 0.f }, { -6.f, 2.f, 0.f },
	{ 0.f, 2.f, 6.f }, { 0.f, 2.f, -6.f }, { 6.f, 2.f, 6.f }, { -6.f, 2.f, -6.f } };

struct CameraRow
{
	std::uint64_t frame = 0u;
	std::uint32_t mode = OGB_CAMERA_NONE;
	std::uint32_t flags = 0u;
	std::uint32_t indexOneState = OGB_LOCAL_PLAYER_ABSENT;
	std::uint32_t indexOneSimId = 0u;
	std::set<std::uint32_t> presented;
	float pitchDeg = 0.f;
	float yawDeg = 0.f;
	float boomMetres = 0.f;
	float horizontalFovDeg = 0.f;
	glm::vec3 forward{ 0.f };
	std::optional<glm::vec3> indexOneStagedForward;
};

struct CoopCamera
{
	std::mutex             mutex;
	std::vector<CameraRow> rows;
	std::uint64_t          stage = 0u;
	std::uint64_t          waited = 0u;
	std::uint32_t          joinerSimId = 0u;
	ogb_status             joinStatus = -1;
	ogb_status             leaveStatus = -1;
	std::atomic<bool>      done{ false };
};

std::vector<ogb_local_player> localPlayersOf(ogb_peer* peer)
{
	std::vector<ogb_local_player> players(8u);
	std::uint32_t count = 0u;
	ogb_peer_local_players(peer, players.data(), sizeof(ogb_local_player), &count);
	players.resize(std::min<std::size_t>(count, players.size()));
	return players;
}

std::set<std::uint32_t> presentedOf(ogb_peer* peer)
{
	ogb_present present{};
	present.struct_size = sizeof(ogb_present);
	present.abi_version = OGB_ABI_VERSION;
	present.element_size = sizeof(ogb_pose_frame);
	std::set<std::uint32_t> ids;
	if (ogb_peer_present(peer, &present) != OGB_OK)
		return ids;
	for (std::uint32_t index = 0u; index < present.pose_count; ++index)
		ids.insert(present.poses[index].sim_id);
	return ids;
}

void boundControls(ogb_peer* peer, std::uint32_t localIndex)
{
	ogb_controls controls{};
	controls.struct_size = sizeof(ogb_controls);
	controls.abi_version = OGB_ABI_VERSION;
	controls.flags = OGB_CONTROLS_BOUND;
	ogb_peer_set_controls(peer, localIndex, &controls);
}

void clientFrame(CoopCamera& run, ogb_peer* peer)
{
	if (run.done.load())
		return;
	const std::vector<ogb_local_player> players = localPlayersOf(peer);
	if (players.size() < 2u)
		return;
	CameraRow row;
	row.indexOneState = players[1].state;
	row.indexOneSimId = players[1].sim_id;
	if (players[1].state == OGB_LOCAL_PLAYER_LIVE)
	{
		if (ogbControls::LocalControls* const local = ogbControls::localControlsOf(peer, 1u); local != nullptr && local->driven())
			row.indexOneStagedForward = local->liveSample().camForward;
		boundControls(peer, 1u);
	}
	row.presented = presentedOf(peer);
	ogb_camera_view view{};
	view.struct_size = sizeof(ogb_camera_view);
	view.abi_version = OGB_ABI_VERSION;
	if (ogb_peer_camera(peer, 0u, kAspect, &view) != OGB_OK)
		return;
	row.mode = view.mode;
	row.flags = view.flags;
	row.pitchDeg = view.view_pitch_deg;
	row.yawDeg = view.view_yaw_deg;
	row.boomMetres = view.boom_length_metres;
	row.horizontalFovDeg = view.horizontal_fov_deg;
	const glm::quat rotation(view.rotation[3], view.rotation[0], view.rotation[1], view.rotation[2]);
	row.forward = rotation * glm::vec3(0.f, 0.f, -1.f);
	const ogb_peer_info info = infoOf(peer);
	const std::lock_guard<std::mutex> lock(run.mutex);
	row.frame = run.rows.size();
	run.rows.push_back(row);
	const bool ownPresented = info.own_sim_id != 0u && row.presented.contains(info.own_sim_id);
	if (players[1].sim_id != 0u)
		run.joinerSimId = players[1].sim_id;
	switch (run.stage)
	{
	case 0u:
		if (ownPresented && ++run.waited >= kSettleFrames)
		{
			std::uint8_t index = 0u;
			run.joinStatus = ogb_peer_local_player_join(peer, &index);
			run.stage = 1u;
			run.waited = 0u;
		}
		break;
	case 1u:
		if (players[1].refusal_serial != 0u)
		{
			run.stage = 3u;
			run.waited = 0u;
		}
		else if (view.mode == OGB_CAMERA_SHARED && ++run.waited >= kSharedFrames)
		{
			std::uint8_t index = 0u;
			run.leaveStatus = ogb_peer_local_player_leave(peer, &index);
			run.stage = 2u;
			run.waited = 0u;
		}
		break;
	case 2u:
		if (players[1].state == OGB_LOCAL_PLAYER_ABSENT)
			run.stage = 3u;
		break;
	default:
		if (++run.waited >= kAfterFrames)
			run.done.store(true);
		break;
	}
}

void runCoopCamera(CoopCamera& run, std::uint32_t maxLocalPlayers)
{
	ogb_peer_config authority = authorityConfig();
	setSpawnPoints(authority, kSpawnPoints);
	authority.max_local_players_per_connection = maxLocalPlayers;
	PeerThread server(authority);
	REQUIRE(server.waitOpened(20.0));
	ogb_peer_config client = clientConfig(server.boundPort());
	setSpawnPoints(client, kSpawnPoints);
	PeerThread joiner(client, [&run](ogb_peer* peer) { clientFrame(run, peer); });
	waitUntil([&run] { return run.done.load(); }, kRunSeconds);
	joiner.join();
	server.join();
}

bool listedJoiner(const CameraRow& row, std::uint32_t joiner)
{
	return row.indexOneState == OGB_LOCAL_PLAYER_LIVE && row.indexOneSimId == joiner && row.presented.contains(joiner);
}

std::string describe(const CameraRow& row)
{
	char text[256] = {};
	std::snprintf(text, sizeof(text), "frame %llu mode %u flags %u index1 state %u sim %u presented %zu pitch %.4f yaw %.4f boom %.4f hfov %.4f",
		static_cast<unsigned long long>(row.frame), row.mode, row.flags, row.indexOneState, row.indexOneSimId, row.presented.size(),
		static_cast<double>(row.pitchDeg), static_cast<double>(row.yawDeg), static_cast<double>(row.boomMetres),
		static_cast<double>(row.horizontalFovDeg));
	return text;
}
} // namespace

TEST_CASE("OgbCamera.AJoinGivesSharedOnTheFrameOfTheJoinersFirstPoseAndTheLeaveReseedsSoloAtTheIsoAngle", "[ogb]")
{
	LogCapture log;
	CoopCamera run;
	runCoopCamera(run, OGB_MAX_LOCAL_PLAYERS);
	const std::lock_guard<std::mutex> lock(run.mutex);
	REQUIRE(run.done.load());
	CHECK(run.joinStatus == OGB_OK);
	CHECK(run.leaveStatus == OGB_OK);
	REQUIRE(run.joinerSimId != 0u);
	const std::vector<CameraRow>& rows = run.rows;

	const auto firstListed = std::find_if(rows.begin(), rows.end(), [&](const CameraRow& row) { return listedJoiner(row, run.joinerSimId); });
	const auto firstPresented =
		std::find_if(rows.begin(), rows.end(), [&](const CameraRow& row) { return row.presented.contains(run.joinerSimId); });
	const auto firstShared = std::find_if(rows.begin(), rows.end(), [](const CameraRow& row) { return row.mode == OGB_CAMERA_SHARED; });
	REQUIRE(firstListed != rows.end());
	REQUIRE(firstPresented != rows.end());
	REQUIRE(firstShared != rows.end());
	INFO("first presented: " << describe(*firstPresented) << "; first listed: " << describe(*firstListed) << "; first Shared: "
							 << describe(*firstShared));
	CHECK(firstShared->frame == firstListed->frame);
	CHECK(firstShared->frame == firstPresented->frame);
	REQUIRE(firstShared != rows.begin());
	CHECK(std::prev(firstShared)->mode == OGB_CAMERA_SOLO);
	CHECK((firstShared->flags & OGB_CAMERA_RESEEDED) == 0u);

	const auto backToSolo = std::find_if(firstShared, rows.end(), [](const CameraRow& row) { return row.mode != OGB_CAMERA_SHARED; });
	REQUIRE(backToSolo != rows.end());
	INFO("back to solo: " << describe(*backToSolo) << "; the frame before: " << describe(*std::prev(backToSolo)));
	CHECK(listedJoiner(*std::prev(backToSolo), run.joinerSimId));
	CHECK_FALSE(listedJoiner(*backToSolo, run.joinerSimId));
	CHECK(backToSolo->mode == OGB_CAMERA_SOLO);
	CHECK((backToSolo->flags & OGB_CAMERA_RESEEDED) != 0u);
	CHECK((backToSolo->flags & OGB_CAMERA_BLENDING) != 0u);
	CHECK(std::abs(backToSolo->pitchDeg - 60.f) <= 1.e-3f);
	CHECK(std::abs(backToSolo->yawDeg) <= 1.e-3f);
	CHECK(std::abs(backToSolo->boomMetres - 25.f) <= 1.e-3f);
	CHECK(std::count_if(rows.begin(), rows.end(), [](const CameraRow& row) { return (row.flags & OGB_CAMERA_RESEEDED) != 0u; }) == 1);
	CHECK(std::none_of(backToSolo, rows.end(), [](const CameraRow& row) { return row.mode == OGB_CAMERA_SHARED; }));
	CHECK(std::abs(rows.back().horizontalFovDeg - 65.810f) <= 1.e-3f);
	CHECK((rows.back().flags & OGB_CAMERA_BLENDING) == 0u);

	std::uint32_t stagedShared = 0u;
	for (std::size_t index = 1u; index < rows.size(); ++index)
	{
		const CameraRow& row = rows[index];
		if (row.mode != OGB_CAMERA_SHARED || rows[index - 1u].mode != OGB_CAMERA_SHARED || !row.indexOneStagedForward.has_value())
			continue;
		++stagedShared;
		INFO(describe(row));
		CHECK(glm::length(*row.indexOneStagedForward - rows[index - 1u].forward) <= 1.e-5f);
	}
	CHECK(stagedShared >= kSharedFrames / 2u);
	CHECK(log.count("OG_CHECK") == 0u);
}

TEST_CASE("OgbCamera.ARefusedJoinNeverLeavesSolo", "[ogb]")
{
	LogCapture log;
	CoopCamera run;
	runCoopCamera(run, 1u);
	const std::lock_guard<std::mutex> lock(run.mutex);
	REQUIRE(run.done.load());
	CHECK(run.joinStatus == OGB_OK);
	CHECK(log.count("[OgbCapi.LocalPlayer] refused op=Join index=1 reason=IndexOutOfRange") == 1u);
	const auto firstSolo = std::find_if(run.rows.begin(), run.rows.end(), [](const CameraRow& row) { return row.mode == OGB_CAMERA_SOLO; });
	REQUIRE(firstSolo != run.rows.end());
	CHECK(std::all_of(firstSolo, run.rows.end(), [](const CameraRow& row) { return row.mode == OGB_CAMERA_SOLO; }));
	CHECK(std::none_of(run.rows.begin(), run.rows.end(), [](const CameraRow& row) { return (row.flags & OGB_CAMERA_RESEEDED) != 0u; }));
	CHECK(log.count("OG_CHECK") == 0u);
}
