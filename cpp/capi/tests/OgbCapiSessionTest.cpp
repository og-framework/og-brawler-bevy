// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCapi-rationale.md

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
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
