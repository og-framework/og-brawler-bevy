// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCapi-rationale.md

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "OgbCapiTestKit.h"
#include "og_brawler.h"

namespace
{
using namespace ogbCapiTest;

constexpr double        kJoinSeconds       = 20.0;
constexpr double        kRegisterSeconds   = 60.0;
constexpr std::uint64_t kStandingFrames    = 150u;
constexpr float         kSpawnPoseBound    = 1e-3f;
constexpr std::uint32_t kBothBrawlers      = (1u << 1u) | (1u << 2u);

const std::vector<std::vector<float>> kStandinSpawnPoints{ { 3.f, 2.f, -3.f }, { -3.f, 2.f, 3.f }, { 6.f, 2.f, 0.f },
	{ -6.f, 2.f, 0.f }, { 0.f, 2.f, 6.f }, { 0.f, 2.f, -6.f }, { 6.f, 2.f, 6.f }, { -6.f, 2.f, -6.f } };

void frameFor(ogb_peer* peer, double seconds, std::vector<ogb_status>& statuses)
{
	const double end = nowSeconds() + seconds;
	double last = nowSeconds();
	while (nowSeconds() < end)
	{
		std::this_thread::sleep_for(std::chrono::duration<double>(kFrameSeconds));
		const double now = nowSeconds();
		statuses.push_back(ogb_peer_frame(peer, now - last));
		last = now;
	}
}

std::uint32_t notOk(const std::vector<ogb_status>& statuses)
{
	return static_cast<std::uint32_t>(std::count_if(statuses.begin(), statuses.end(), [](ogb_status s) { return s != OGB_OK; }));
}

struct JoinResult
{
	bool          authorityOpened = false;
	std::uint32_t linkState = OGB_LINK_NONE;
	std::uint32_t disconnectReason = OGB_DISCONNECT_NONE;
	bool          clientStarted = false;
	std::uint32_t clientOwnSimId = 0u;
	ogb_status    clientLastStart = -1;
	std::uint32_t buildMismatchLines = 0u;
};

JoinResult joinOnce(ogb_peer_config authority, ogb_peer_config client)
{
	LogCapture log;
	JoinResult result;
	PeerThread server(authority);
	result.authorityOpened = server.waitOpened(kJoinSeconds);
	if (!result.authorityOpened)
		return result;
	client.server_port = server.boundPort();
	PeerThread joiner(client);
	waitUntil([&]
	{
		return (joiner.linkState() == OGB_LINK_CONNECTED && joiner.started()) || joiner.linkState() == OGB_LINK_DISCONNECTED;
	}, kJoinSeconds);
	std::this_thread::sleep_for(std::chrono::milliseconds(300));
	result.linkState = joiner.linkState();
	result.disconnectReason = joiner.disconnectReason();
	result.clientStarted = joiner.started();
	result.clientOwnSimId = joiner.ownSimId();
	result.clientLastStart = joiner.lastStartStatus();
	joiner.join();
	server.join();
	result.buildMismatchLines = log.count("reject=BuildMismatch");
	return result;
}

ogb_peer_config withWorld(ogb_peer_config config, const std::vector<std::vector<float>>& spawnPoints, bool killPlane, float height)
{
	setSpawnPoints(config, spawnPoints);
	config.has_kill_plane = killPlane ? 1u : 0u;
	config.kill_plane_height = killPlane ? height : 0.f;
	return config;
}

const ogb_pose* poseOf(const std::vector<ogb_pose>& poses, std::uint32_t simId)
{
	for (const ogb_pose& pose : poses)
	{
		if (pose.sim_id == simId)
			return &pose;
	}
	return nullptr;
}
} // namespace

TEST_CASE("OgbCapi.AnAuthorityAloneCreatesOpensStartsFramesTwoSecondsStopsAndIsDestroyed", "[ogb]")
{
	LogCapture log;
	const ogb_peer_config config = authorityConfig();
	ogb_peer* peer = nullptr;
	REQUIRE(ogb_peer_create(&config, &peer) == OGB_OK);
	REQUIRE(peer != nullptr);
	CHECK(infoOf(peer).phase == OGB_PHASE_CREATED);
	CHECK(ogb_peer_open(peer) == OGB_OK);
	CHECK(infoOf(peer).phase == OGB_PHASE_OPENED);
	CHECK(infoOf(peer).bound_port != 0u);
	CHECK(ogb_peer_start_session(peer) == OGB_OK);
	CHECK(infoOf(peer).phase == OGB_PHASE_STARTED);
	std::vector<ogb_status> statuses;
	frameFor(peer, 2.0, statuses);
	const ogb_counters counters = countersOf(peer);
	CHECK(statuses.size() >= 100u);
	CHECK(notOk(statuses) == 0u);
	CHECK(counters.frames == statuses.size());
	CHECK(counters.brawlers_registered == 0u);
	CHECK(counters.registration_refusals == 0u);
	CHECK(brawlersOf(peer).empty());
	CHECK(posesOf(peer).empty());
	CHECK(ogb_peer_stop(peer) == OGB_OK);
	CHECK(infoOf(peer).phase == OGB_PHASE_STOPPED);
	CHECK(ogb_peer_destroy(peer) == OGB_OK);

	INFO(log.size() << " log lines");
	CHECK(log.count("[SimHost.Backend] backend=jolt fingerprint=da3fb8fcd6728b59") == 1u);
	for (const char* tag : { "[SimHost.Mode]", "[SimNet.Host]", "[LatencyKnobs]", "[ClockSource.Config]", "[SimHost.Frame]" })
	{
		INFO(tag);
		CHECK(log.count(tag) >= 1u);
	}
	CHECK(log.count("seeded from the host: 0 placement(s) given, 0 rejected, 0 slot(s) filled, 8 left authored (isAuthority=1)") == 1u);
	CHECK(log.levelCount(OGB_LOG_INFO) > 0u);
	CHECK(log.count("OG_CHECK") == 0u);
}

TEST_CASE("OgbCapi.TheConfigsKillPlaneReachesTheGameAndRejectsASpawnPointBelowItsMargin", "[ogb]")
{
	LogCapture log;
	const ogb_peer_config config = withWorld(authorityConfig(), { { 0.f, 2.f, 0.f } }, true, 1.5f);
	ogb_peer* peer = nullptr;
	REQUIRE(ogb_peer_create(&config, &peer) == OGB_OK);
	CHECK(ogb_peer_open(peer) == OGB_OK);
	CHECK(ogb_peer_start_session(peer) == OGB_OK);
	std::vector<ogb_status> statuses;
	frameFor(peer, 0.2, statuses);
	CHECK(notOk(statuses) == 0u);
	CHECK(ogb_peer_stop(peer) == OGB_OK);
	CHECK(ogb_peer_destroy(peer) == OGB_OK);

	for (const std::string& line : log.matching("[Ringout.spawnPoints]"))
		UNSCOPED_INFO(line);
	CHECK(log.count("seeded from the host: 1 placement(s) given, 1 rejected, 0 slot(s) filled, 8 left authored (isAuthority=1)") == 1u);
	const std::vector<std::string> rejected = log.matching("[Ringout.spawnPoints] REJECTED spawn_00 at (0.0000, 2.0000, 0.0000)");
	REQUIRE(rejected.size() == 1u);
	CHECK(rejected.front().find("at or below the kill plane (1.5000 m) plus the 1.00 m margin") != std::string::npos);
	CHECK(log.count("OG_CHECK") == 0u);
}

TEST_CASE("OgbCapi.ASecondStartReturnsAlreadyStartedAndThePeerKeepsFraming", "[ogb]")
{
	const ogb_peer_config config = authorityConfig();
	ogb_peer* peer = nullptr;
	REQUIRE(ogb_peer_create(&config, &peer) == OGB_OK);
	REQUIRE(ogb_peer_open(peer) == OGB_OK);
	REQUIRE(ogb_peer_start_session(peer) == OGB_OK);
	std::vector<ogb_status> before;
	frameFor(peer, 0.3, before);
	CHECK(ogb_peer_start_session(peer) == OGB_ALREADY_STARTED);
	const std::uint64_t framesAtTheSecondStart = countersOf(peer).frames;
	std::vector<ogb_status> after;
	frameFor(peer, 0.6, after);
	CHECK(notOk(before) + notOk(after) == 0u);
	CHECK(after.size() >= 30u);
	CHECK(countersOf(peer).frames == framesAtTheSecondStart + after.size());
	CHECK(infoOf(peer).phase == OGB_PHASE_STARTED);
	CHECK(ogb_peer_stop(peer) == OGB_OK);
	CHECK(ogb_peer_start_session(peer) == OGB_ALREADY_STARTED);
	CHECK(ogb_peer_destroy(peer) == OGB_OK);
}

TEST_CASE("OgbCapi.AClientWithTheAuthoritysWorldIsAdmitted", "[ogb]")
{
	const JoinResult result = joinOnce(withWorld(authorityConfig(), kStandinSpawnPoints, true, -4.f),
		withWorld(clientConfig(0u), kStandinSpawnPoints, true, -4.f));
	REQUIRE(result.authorityOpened);
	CHECK(result.linkState == OGB_LINK_CONNECTED);
	CHECK(result.clientStarted);
	CHECK(result.clientOwnSimId == 1u);
	CHECK(result.buildMismatchLines == 0u);
}

TEST_CASE("OgbCapi.AClientGivenDifferentSpawnPointsIsRefusedAtTheHandshake", "[ogb]")
{
	std::vector<std::vector<float>> moved = kStandinSpawnPoints;
	moved[7][0] += 0.5f;
	const JoinResult result = joinOnce(withWorld(authorityConfig(), kStandinSpawnPoints, true, -4.f),
		withWorld(clientConfig(0u), moved, true, -4.f));
	REQUIRE(result.authorityOpened);
	CHECK(result.linkState == OGB_LINK_DISCONNECTED);
	CHECK(result.disconnectReason == OGB_DISCONNECT_REJECTED);
	CHECK_FALSE(result.clientStarted);
	CHECK(result.clientLastStart == OGB_NOT_READY);
	CHECK(result.buildMismatchLines >= 1u);
}

TEST_CASE("OgbCapi.AClientGivenADifferentKillPlaneIsRefusedAtTheHandshake", "[ogb]")
{
	const JoinResult result = joinOnce(withWorld(authorityConfig(), kStandinSpawnPoints, false, 0.f),
		withWorld(clientConfig(0u), kStandinSpawnPoints, true, -3.f));
	REQUIRE(result.authorityOpened);
	CHECK(result.linkState == OGB_LINK_DISCONNECTED);
	CHECK(result.disconnectReason == OGB_DISCONNECT_REJECTED);
	CHECK_FALSE(result.clientStarted);
	CHECK(result.clientLastStart == OGB_NOT_READY);
	CHECK(result.buildMismatchLines >= 1u);
}

TEST_CASE("OgbCapi.TwoClientsOverUdpStandAtTheirConfiguredSpawnPointsOnAllThreePeers", "[ogb]")
{
	LogCapture log;
	const ogb_peer_config authority = withWorld(authorityConfig(), kStandinSpawnPoints, false, 0.f);
	PeerThread server(authority);
	REQUIRE(server.waitOpened(kJoinSeconds));
	const ogb_peer_config client = withWorld(clientConfig(server.boundPort()), kStandinSpawnPoints, false, 0.f);

	auto clientA = std::make_unique<PeerThread>(client);
	const bool aRegistered = waitUntil([&] { return clientA->ownSimId() != 0u && (clientA->registeredMask() & (1u << clientA->ownSimId())) != 0u; },
		kRegisterSeconds);
	REQUIRE(aRegistered);
	auto clientB = std::make_unique<PeerThread>(client);
	const bool allRegistered = waitUntil([&]
	{
		return (server.registeredMask() & kBothBrawlers) == kBothBrawlers && (clientA->registeredMask() & kBothBrawlers) == kBothBrawlers
			&& (clientB->registeredMask() & kBothBrawlers) == kBothBrawlers;
	}, kRegisterSeconds);
	const std::uint64_t startServer = server.frames();
	const std::uint64_t startA = clientA->frames();
	const std::uint64_t startB = clientB->frames();
	const bool stood = waitUntil([&]
	{
		return server.frames() >= startServer + kStandingFrames && clientA->frames() >= startA + kStandingFrames
			&& clientB->frames() >= startB + kStandingFrames;
	}, kRegisterSeconds);
	const bool captured = server.capture(kJoinSeconds) && clientA->capture(kJoinSeconds) && clientB->capture(kJoinSeconds);
	const std::uint32_t idA = clientA->ownSimId();
	const std::uint32_t idB = clientB->ownSimId();
	const std::vector<std::vector<ogb_pose>> poses{ server.capturedPoses(), clientA->capturedPoses(), clientB->capturedPoses() };
	clientB->join();
	clientA->join();
	server.join();

	REQUIRE(allRegistered);
	REQUIRE(stood);
	REQUIRE(captured);
	CHECK(idA == 1u);
	CHECK(idB == 2u);
	const char* const peerNames[3] = { "authority", "client A", "client B" };
	float maxDeviation = 0.f;
	for (std::size_t peer = 0u; peer < poses.size(); ++peer)
	{
		for (const auto& [simId, spawn] : { std::pair<std::uint32_t, std::size_t>{ idA, 0u }, std::pair<std::uint32_t, std::size_t>{ idB, 1u } })
		{
			INFO(peerNames[peer] << ", sim id " << simId);
			const ogb_pose* const pose = poseOf(poses[peer], simId);
			REQUIRE(pose != nullptr);
			CHECK((pose->flags & OGB_POSE_APPLIED) != 0u);
			const float dx = std::fabs(pose->local[0] - kStandinSpawnPoints[spawn][0]);
			const float dz = std::fabs(pose->local[2] - kStandinSpawnPoints[spawn][2]);
			INFO("pose (" << pose->local[0] << ", " << pose->local[1] << ", " << pose->local[2] << "), dx " << dx << ", dz " << dz);
			CHECK(dx <= kSpawnPoseBound);
			CHECK(dz <= kSpawnPoseBound);
			CHECK(pose->world[0] == static_cast<double>(pose->local[0]));
			CHECK(pose->world[2] == static_cast<double>(pose->local[2]));
			maxDeviation = std::max(maxDeviation, std::max(dx, dz));
		}
	}
	std::printf("[ogb.spawnPoses] maxDeviation=%.9g bound=%.9g\n", static_cast<double>(maxDeviation), static_cast<double>(kSpawnPoseBound));
	for (const std::string& line : log.matching("tryRegister: ring-out spawnSlot="))
		std::printf("[ogb.spawnPoses] %s\n", line.c_str());
	for (const std::string& line : log.matching("left authored"))
		std::printf("[ogb.spawnPoses] %s\n", line.c_str());
	CHECK(log.count("tryRegister: ring-out spawnSlot=0 assigned to id=1") == 1u);
	CHECK(log.count("tryRegister: ring-out spawnSlot=1 assigned to id=2") == 1u);
	CHECK(log.count("OG_CHECK") == 0u);
}

namespace
{
constexpr std::uint64_t kSettleFramesBeforeJoin = 100u;
constexpr std::uint64_t kLiveFramesBeforeLeave = 120u;
constexpr double        kCoopSeconds = 60.0;
constexpr float         kBesidePrimaryBound = 2.f;

std::vector<ogb_local_player> localPlayersOf(ogb_peer* peer)
{
	std::vector<ogb_local_player> players(8u);
	std::uint32_t count = 0u;
	ogb_peer_local_players(peer, players.data(), sizeof(ogb_local_player), &count);
	players.resize(count < players.size() ? count : players.size());
	return players;
}

struct CoopRun
{
	std::mutex                 mutex;
	std::vector<std::uint32_t> statesOfIndexOne;
	ogb_status                 joinStatus = -1;
	std::uint8_t               joinIndex = 0u;
	ogb_status                 leaveStatus = -1;
	std::uint8_t               leaveIndex = 0u;
	std::uint32_t              ownSimId = 0u;
	std::uint32_t              liveSimId = 0u;
	std::vector<ogb_brawler>   brawlersAtLive;
	ogb_local_player           lastOfIndexOne{};
	ogb_counters               clientCounters{};
	bool                       joinerGone = false;
	std::atomic<bool>          done{ false };
	std::map<std::uint32_t, std::vector<ogb_pose>> serverPosesAtFirstApplied;
	std::vector<std::uint32_t> serverSeatsFree;
};

void noteIndexOne(CoopRun& run, const ogb_local_player& one)
{
	run.lastOfIndexOne = one;
	if (run.statesOfIndexOne.empty() || run.statesOfIndexOne.back() != one.state)
		run.statesOfIndexOne.push_back(one.state);
}

void clientScript(CoopRun& run, ogb_peer* peer, std::uint64_t& stage, std::uint64_t& waitFrames)
{
	if (run.done.load())
		return;
	const ogb_peer_info info = infoOf(peer);
	const std::vector<ogb_brawler> brawlers = brawlersOf(peer);
	const std::vector<ogb_local_player> players = localPlayersOf(peer);
	if (players.size() < 2u)
		return;
	const std::lock_guard<std::mutex> lock(run.mutex);
	const ogb_local_player& one = players[1];
	noteIndexOne(run, one);
	if (stage == 0u)
	{
		const bool ownRegistered = info.phase == OGB_PHASE_STARTED && info.own_sim_id != 0u
			&& std::any_of(brawlers.begin(), brawlers.end(), [&](const ogb_brawler& b) { return b.sim_id == info.own_sim_id; });
		if (!ownRegistered || ++waitFrames < kSettleFramesBeforeJoin)
			return;
		run.ownSimId = info.own_sim_id;
		run.joinStatus = ogb_peer_local_player_join(peer, &run.joinIndex);
		noteIndexOne(run, localPlayersOf(peer)[1]);
		stage = 1u;
		waitFrames = 0u;
		return;
	}
	if (one.refusal_serial != 0u)
	{
		run.clientCounters = countersOf(peer);
		run.done.store(true);
		return;
	}
	if (stage == 1u)
	{
		const auto locals = std::count_if(brawlers.begin(), brawlers.end(), [](const ogb_brawler& b) { return b.is_local != 0u; });
		if (one.state != OGB_LOCAL_PLAYER_LIVE || locals < 2)
			return;
		run.liveSimId = one.sim_id;
		run.brawlersAtLive = brawlers;
		stage = 2u;
		return;
	}
	if (stage == 2u)
	{
		if (++waitFrames < kLiveFramesBeforeLeave)
			return;
		run.leaveStatus = ogb_peer_local_player_leave(peer, &run.leaveIndex);
		noteIndexOne(run, localPlayersOf(peer)[1]);
		stage = 3u;
		return;
	}
	run.joinerGone = std::none_of(brawlers.begin(), brawlers.end(), [&](const ogb_brawler& b) { return b.sim_id == run.liveSimId; });
	if (one.state == OGB_LOCAL_PLAYER_ABSENT && run.joinerGone)
	{
		run.clientCounters = countersOf(peer);
		run.done.store(true);
	}
}

void serverRecorder(CoopRun& run, ogb_peer* peer)
{
	const std::vector<ogb_pose> poses = posesOf(peer);
	const ogb_counters counters = countersOf(peer);
	const std::lock_guard<std::mutex> lock(run.mutex);
	if (run.serverSeatsFree.empty() || run.serverSeatsFree.back() != counters.seats_free)
		run.serverSeatsFree.push_back(counters.seats_free);
	for (const ogb_pose& pose : poses)
	{
		if ((pose.flags & OGB_POSE_APPLIED) != 0u && !run.serverPosesAtFirstApplied.contains(pose.sim_id))
			run.serverPosesAtFirstApplied.emplace(pose.sim_id, poses);
	}
}

void runCoop(CoopRun& run, const ogb_peer_config& authority)
{
	PeerThread server(authority, [&run](ogb_peer* peer) { serverRecorder(run, peer); });
	REQUIRE(server.waitOpened(kJoinSeconds));
	std::uint64_t stage = 0u;
	std::uint64_t waitFrames = 0u;
	PeerThread client(withWorld(clientConfig(server.boundPort()), kStandinSpawnPoints, false, 0.f),
		[&run, &stage, &waitFrames](ogb_peer* peer) { clientScript(run, peer, stage, waitFrames); });
	waitUntil([&run] { return run.done.load(); }, kCoopSeconds);
	client.join();
	server.join();
}

float distance(const float (&a)[3], const float (&b)[3])
{
	const float dx = a[0] - b[0];
	const float dy = a[1] - b[1];
	const float dz = a[2] - b[2];
	return std::sqrt(dx * dx + dy * dy + dz * dz);
}
} // namespace

TEST_CASE("OgbCapi.ALocalPlayerJoinsBesideItsPrimaryOverUdpAndLeaves", "[ogb]")
{
	LogCapture log;
	CoopRun run;
	runCoop(run, withWorld(authorityConfig(), kStandinSpawnPoints, false, 0.f));
	const std::lock_guard<std::mutex> lock(run.mutex);
	for (const std::string& line : log.matching("[OgbCapi.LocalPlayer]"))
		UNSCOPED_INFO(line);
	for (const std::string& line : log.matching("[SimHost.Seat]"))
		UNSCOPED_INFO(line);
	REQUIRE(run.done.load());
	CHECK(run.joinStatus == OGB_OK);
	CHECK(run.joinIndex == 1u);
	CHECK(run.statesOfIndexOne
		== std::vector<std::uint32_t>{ OGB_LOCAL_PLAYER_ABSENT, OGB_LOCAL_PLAYER_REQUESTED, OGB_LOCAL_PLAYER_LIVE, OGB_LOCAL_PLAYER_LEAVING,
			OGB_LOCAL_PLAYER_ABSENT });
	CHECK(run.liveSimId != 0u);
	CHECK(run.liveSimId != run.ownSimId);
	std::set<std::uint32_t> localIndices;
	for (const ogb_brawler& brawler : run.brawlersAtLive)
	{
		if (brawler.is_local != 0u)
			localIndices.insert(brawler.local_index);
	}
	CHECK(localIndices == std::set<std::uint32_t>{ 0u, 1u });
	CHECK(run.leaveStatus == OGB_OK);
	CHECK(run.leaveIndex == 1u);
	CHECK(run.joinerGone);
	CHECK(run.lastOfIndexOne.sim_id == 0u);
	CHECK(run.lastOfIndexOne.last_refusal == OGB_REFUSAL_NONE);
	CHECK(run.lastOfIndexOne.refusal_serial == 0u);
	CHECK(run.clientCounters.local_player_requests == 2u);
	CHECK(run.clientCounters.local_player_refusals == 0u);
	CHECK(run.clientCounters.local_player_refusals_dropped == 0u);
	const std::size_t firstSeated = !run.serverSeatsFree.empty() && run.serverSeatsFree.front() == OGB_MAX_BRAWLERS ? 1u : 0u;
	REQUIRE(run.serverSeatsFree.size() >= firstSeated + 3u);
	CHECK(std::vector<std::uint32_t>(run.serverSeatsFree.begin() + firstSeated, run.serverSeatsFree.begin() + firstSeated + 3u)
		== std::vector<std::uint32_t>{ OGB_MAX_BRAWLERS - 1u, OGB_MAX_BRAWLERS - 2u, OGB_MAX_BRAWLERS - 1u });

	const auto first = run.serverPosesAtFirstApplied.find(run.liveSimId);
	REQUIRE(first != run.serverPosesAtFirstApplied.end());
	const ogb_pose* const joiner = poseOf(first->second, run.liveSimId);
	const ogb_pose* const primary = poseOf(first->second, run.ownSimId);
	REQUIRE(joiner != nullptr);
	REQUIRE(primary != nullptr);
	const float apart = distance(joiner->local, primary->local);
	std::printf("[ogb.coop] joiner id=%u first authority pose (%.4f, %.4f, %.4f), primary id=%u (%.4f, %.4f, %.4f), apart=%.4f m bound=%.1f m\n",
		run.liveSimId, joiner->local[0], joiner->local[1], joiner->local[2], run.ownSimId, primary->local[0], primary->local[1],
		primary->local[2], static_cast<double>(apart), static_cast<double>(kBesidePrimaryBound));
	CHECK(apart <= kBesidePrimaryBound);

	CHECK(log.count("[Admission] maxPlayers=8 maxLocalPerConnection=4 (SessionConstants)") == 1u);
	CHECK(log.count("[SimHost.Seat] granted") == 2u);
	CHECK(log.count("index=1 id=" + std::to_string(run.liveSimId)) == 2u);
	CHECK(log.count("[SimHost.Seat] vacated") >= 1u);
	CHECK(log.count("OG_CHECK") == 0u);
}

TEST_CASE("OgbCapi.AServerWithOneLocalPlayerPerConnectionRefusesAJoinWithIndexOutOfRange", "[ogb]")
{
	LogCapture log;
	CoopRun run;
	ogb_peer_config authority = withWorld(authorityConfig(), kStandinSpawnPoints, false, 0.f);
	authority.max_local_players_per_connection = 1u;
	runCoop(run, authority);
	const std::lock_guard<std::mutex> lock(run.mutex);
	for (const std::string& line : log.matching("[OgbCapi.LocalPlayer]"))
		UNSCOPED_INFO(line);
	REQUIRE(run.done.load());
	CHECK(run.joinStatus == OGB_OK);
	CHECK(run.joinIndex == 1u);
	CHECK(run.statesOfIndexOne == std::vector<std::uint32_t>{ OGB_LOCAL_PLAYER_ABSENT, OGB_LOCAL_PLAYER_REQUESTED, OGB_LOCAL_PLAYER_ABSENT });
	CHECK(run.lastOfIndexOne.state == OGB_LOCAL_PLAYER_ABSENT);
	CHECK(run.lastOfIndexOne.last_refusal == OGB_REFUSAL_INDEX_OUT_OF_RANGE);
	CHECK(run.lastOfIndexOne.refusal_serial == 1u);
	CHECK(run.clientCounters.local_player_requests == 1u);
	CHECK(run.clientCounters.local_player_refusals == 1u);
	CHECK(log.count("[OgbCapi.LocalPlayer] refused op=Join index=1 reason=IndexOutOfRange") == 1u);
	CHECK(log.count("[Admission] maxPlayers=8 maxLocalPerConnection=1 (config)") == 1u);
	CHECK(log.count("[SimHost.Seat] granted") == 1u);
	CHECK(log.count("OG_CHECK") == 0u);
}

TEST_CASE("OgbCapi.AClientThatJoinsBeforeItsStartKeepsIndexZeroAsItsOwnBrawler", "[ogb]")
{
	LogCapture log;
	PeerThread server(withWorld(authorityConfig(), kStandinSpawnPoints, false, 0.f));
	REQUIRE(server.waitOpened(kJoinSeconds));
	const ogb_peer_config config = withWorld(clientConfig(server.boundPort()), kStandinSpawnPoints, false, 0.f);
	ogb_peer* client = nullptr;
	REQUIRE(ogb_peer_create(&config, &client) == OGB_OK);
	REQUIRE(ogb_peer_open(client) == OGB_OK);
	std::vector<ogb_status> statuses;
	const auto frameUntil = [&](auto done)
	{
		const double giveUp = nowSeconds() + kJoinSeconds;
		while (!done() && nowSeconds() < giveUp)
			frameFor(client, kFrameSeconds, statuses);
		return done();
	};
	const bool connected = frameUntil([&] { return infoOf(client).link_state == OGB_LINK_CONNECTED; });
	std::uint8_t index = 0u;
	const ogb_status join = connected ? ogb_peer_local_player_join(client, &index) : -1;
	const bool bothLive = frameUntil([&]
	{
		const std::vector<ogb_local_player> players = localPlayersOf(client);
		return players.size() >= 2u && players[0].state == OGB_LOCAL_PLAYER_LIVE && players[1].state == OGB_LOCAL_PLAYER_LIVE;
	});
	const std::vector<ogb_local_player> players = localPlayersOf(client);
	const ogb_status start = ogb_peer_start_session(client);
	const ogb_peer_info info = infoOf(client);
	CHECK(ogb_peer_destroy(client) == OGB_OK);
	server.join();

	for (const std::string& line : log.matching("[OgbCapi.LocalPlayer]"))
		UNSCOPED_INFO(line);
	REQUIRE(connected);
	CHECK(join == OGB_OK);
	CHECK(index == 1u);
	REQUIRE(bothLive);
	CHECK(start == OGB_OK);
	CHECK(info.phase == OGB_PHASE_STARTED);
	CHECK(players[0].sim_id != 0u);
	CHECK(players[1].sim_id != 0u);
	CHECK(players[0].sim_id < players[1].sim_id);
	CHECK(info.own_sim_id == players[0].sim_id);
	CHECK(notOk(statuses) == 0u);
}

TEST_CASE("OgbCapi.RefusalsBeyondTheLinksQueueAreCountedAndWarned", "[ogb]")
{
	constexpr std::uint32_t kBurst = 24u;
	LogCapture log;
	PeerThread server(authorityConfig());
	REQUIRE(server.waitOpened(kJoinSeconds));
	std::mutex mutex;
	bool sent = false;
	std::uint32_t sendFailures = 0u;
	ogb_counters counters{};
	ogb_local_player three{};
	std::atomic<bool> settled{ false };
	PeerThread client(clientConfig(server.boundPort()), [&](ogb_peer* peer)
	{
		const std::lock_guard<std::mutex> lock(mutex);
		if (!sent)
		{
			if (infoOf(peer).link_state != OGB_LINK_CONNECTED)
				return;
			for (std::uint32_t request = 0u; request < kBurst; ++request)
				sendFailures += ogb_peer_local_player_request(peer, OGB_LOCAL_PLAYER_LEAVE, 3u) == OGB_OK ? 0u : 1u;
			sent = true;
			return;
		}
		counters = countersOf(peer);
		three = localPlayersOf(peer)[3];
		if (counters.local_player_refusals + counters.local_player_refusals_dropped >= kBurst)
			settled.store(true);
	});
	waitUntil([&] { return settled.load(); }, kJoinSeconds);
	client.join();
	server.join();

	const std::lock_guard<std::mutex> lock(mutex);
	std::printf("[ogb.refusalQueue] burst=%u taken=%u dropped=%u\n", kBurst, counters.local_player_refusals,
		counters.local_player_refusals_dropped);
	REQUIRE(sent);
	CHECK(sendFailures == 0u);
	CHECK(settled.load());
	CHECK(counters.local_player_requests == kBurst);
	CHECK(counters.local_player_refusals + counters.local_player_refusals_dropped == kBurst);
	CHECK(counters.local_player_refusals_dropped >= 1u);
	CHECK(log.count("[Warning][OgbCapi.LocalPlayer]") >= 1u);
	CHECK(log.count("refusal(s) dropped by the link's full queue") >= 1u);
	CHECK(three.state == OGB_LOCAL_PLAYER_ABSENT);
	CHECK(three.last_refusal == OGB_REFUSAL_NOT_SEATED);
	CHECK(three.refusal_serial == counters.local_player_refusals);
	CHECK(log.count("OG_CHECK") == 0u);
}
