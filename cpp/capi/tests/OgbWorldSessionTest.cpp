// SPDX-License-Identifier: BUSL-1.1
// docs/OgbWorld-rationale.md

#include <catch_amalgamated.hpp>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <mutex>
#include <regex>
#include <string>
#include <vector>

#include "OgbCapiTestKit.h"
#include "og_brawler.h"

namespace
{
using namespace ogbCapiTest;

constexpr std::uint32_t kSeed = 1u;
constexpr float kSpawnX = 20.f;
constexpr float kSpawnZ = 20.f;
constexpr float kDropMetres = 2.f;
constexpr float kRestAboveGround = 1.2f;

struct WorldPair
{
	ogb_world_manifest manifest = terrainManifest();
	TerrainHost        serverTerrain{ manifest, kSeed };
	TerrainHost        clientTerrain{ manifest, kSeed };
	float              spawnX = kSpawnX;
	float              spawnY = 0.f;
	float              spawnZ = kSpawnZ;

	ogb_peer_config serverConfig() const
	{
		ogb_peer_config config = authorityConfig();
		setSpawnPoints(config, { { spawnX, spawnY, spawnZ } });
		return config;
	}

	ogb_peer_config clientConfigFor(std::uint16_t port) const
	{
		ogb_peer_config config = clientConfig(port);
		setSpawnPoints(config, { { spawnX, spawnY, spawnZ } });
		return config;
	}

	WorldPair() : WorldPair(0.0, 0.0, 0.0) {}

	WorldPair(double anchorX, double anchorY, double anchorZ)
	{
		manifest.anchor[0] = anchorX;
		manifest.anchor[1] = anchorY;
		manifest.anchor[2] = anchorZ;
		spawnX = static_cast<float>(anchorX + kSpawnX);
		spawnZ = static_cast<float>(anchorZ + kSpawnZ);
		spawnY = serverTerrain.heightAt(spawnX, spawnZ) + kRestAboveGround + kDropMetres;
	}
};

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

TEST_CASE("OgbWorld.Survey.RestHeightOnTerrain", "[.][ogbWorldSurvey]")
{
	LogCapture log;
	WorldPair world;
	PeerThread server(world.serverConfig(), world.manifest, world.serverTerrain);
	REQUIRE(server.waitStarted(10.0));
	PeerThread client(world.clientConfigFor(server.boundPort()), world.manifest, world.clientTerrain);
	REQUIRE(client.waitStarted(15.0));
	for (int sample = 0; sample < 40; ++sample)
	{
		REQUIRE(client.capture(5.0));
		REQUIRE(server.capture(5.0));
		const ogb_pose* own = poseOf(client.capturedPoses(), client.ownSimId());
		const ogb_pose* authority = poseOf(server.capturedPoses(), client.ownSimId());
		if (own != nullptr && authority != nullptr)
		{
			const float ground = world.serverTerrain.heightAt(own->local[0], own->local[2]);
			std::printf("[ogbWorldSurvey] t=%d client y=%.5f above=%.5f server y=%.5f above=%.5f\n", sample, own->local[1],
				own->local[1] - ground, authority->local[1], authority->local[1] - world.serverTerrain.heightAt(authority->local[0],
					authority->local[2]));
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
	}
	for (const std::string& line : log.matching("[Terrain."))
		std::printf("[ogbWorldSurvey] %s\n", line.c_str());
	for (const std::string& line : log.matching("[StaticStream.Guard]"))
		std::printf("[ogbWorldSurvey] %s\n", line.c_str());
	for (const std::string& line : log.matching("[SimHost.Stream]"))
		std::printf("[ogbWorldSurvey] %s\n", line.c_str());
}

TEST_CASE("OgbWorld.Session.AClientDropsOntoTheStreamedTerrainAndBothPeersLoadTheSameChunks", "[ogb]")
{
	LogCapture log;
	WorldPair world;
	PeerThread server(world.serverConfig(), world.manifest, world.serverTerrain);
	REQUIRE(server.waitStarted(10.0));
	PeerThread client(world.clientConfigFor(server.boundPort()), world.manifest, world.clientTerrain);
	REQUIRE(client.waitStarted(15.0));
	const std::uint32_t own = client.ownSimId();
	REQUIRE(own != 0u);
	const float ground = world.serverTerrain.heightAt(kSpawnX, kSpawnZ);
	const auto atRest = [&](const ogb_pose* pose)
	{
		return pose != nullptr && std::fabs(pose->local[0] - kSpawnX) < 0.01f && std::fabs(pose->local[2] - kSpawnZ) < 0.01f
			&& std::fabs(pose->local[1] - ground - 1.06f) < 0.02f;
	};
	constexpr int kSettledPolls = 30;
	int settledPolls = 0;
	const bool settled = waitUntil([&]
	{
		if (!client.capture(5.0) || !server.capture(5.0))
			return false;
		const bool counted = log.count("[Terrain.Body] simId=") >= 2u;
		const bool both = atRest(poseOf(client.capturedPoses(), own)) && atRest(poseOf(server.capturedPoses(), own));
		settledPolls = counted && both ? settledPolls + 1 : 0;
		return settledPolls >= kSettledPolls;
	}, 20.0);
	CHECK(settled);
	std::this_thread::sleep_for(std::chrono::milliseconds(500));
	REQUIRE(client.capture(5.0));
	const std::vector<ogb_pose> clientPoses = client.capturedPoses();
	const ogb_pose* mine = poseOf(clientPoses, own);
	REQUIRE(mine != nullptr);
	CHECK(std::fabs(mine->local[0] - kSpawnX) < 0.01f);
	CHECK(std::fabs(mine->local[2] - kSpawnZ) < 0.01f);
	CHECK(std::fabs(mine->local[1] - ground - 1.06f) < 0.01f);
	client.join();
	server.join();
	CHECK(client.worstFrameStatus() == OGB_OK);
	CHECK(server.worstFrameStatus() == OGB_OK);

	const std::vector<std::string> worlds = log.matching("[Terrain.World]");
	REQUIRE(worlds.size() == 2u);
	std::map<std::string, std::string> byCoord;
	std::uint32_t compared = 0u;
	std::uint32_t differing = 0u;
	const std::regex add(R"(\[Terrain\.Chunk\] op=add coord=(-?\d+,-?\d+) slot=\d+ hash=(0x[0-9a-f]+))");
	for (const std::string& line : log.matching("[Terrain.Chunk] op=add"))
	{
		std::smatch match;
		REQUIRE(std::regex_search(line, match, add));
		const auto [found, inserted] = byCoord.emplace(match[1].str(), match[2].str());
		if (!inserted)
		{
			++compared;
			differing += found->second != match[2].str() ? 1u : 0u;
		}
	}
	INFO(byCoord.size() << " coordinates, " << compared << " loaded twice");
	CHECK(compared >= 9u);
	CHECK(differing == 0u);
	CHECK(log.count("[Terrain.Late]") == 0u);
	CHECK(log.count("[Terrain.SlotCollision]") == 0u);
	CHECK(log.count("[Terrain.Body] simId=") >= 2u);
	CHECK(log.count("op=refused") == 0u);
	CHECK(log.count("OG_CHECK") == 0u);
}

TEST_CASE("OgbWorld.Session.AClientWhoseWorldDiffersByOneIdentityBitIsRefusedWithBuildMismatch", "[ogb]")
{
	LogCapture log;
	WorldPair world;
	PeerThread server(world.serverConfig(), world.manifest, world.serverTerrain);
	REQUIRE(server.waitStarted(10.0));
	ogb_world_manifest other = world.manifest;
	other.provider_identity[0] ^= 1u;
	TerrainHost otherTerrain(other, kSeed);
	PeerThread client(world.clientConfigFor(server.boundPort()), other, otherTerrain);
	const bool refused = waitUntil([&] { return client.linkState() == OGB_LINK_DISCONNECTED; }, 10.0);
	CHECK(refused);
	CHECK(client.disconnectReason() == OGB_DISCONNECT_REJECTED);
	CHECK(!client.started());
	client.join();
	server.join();
	CHECK(log.count("reject=BuildMismatch") >= 1u);
}

TEST_CASE("OgbWorld.Session.TheWorldsKillPlaneMarginReachesTheGame", "[ogb]")
{
	LogCapture log;
	ogb_world_manifest manifest = terrainManifest(32u, -1.f, 4.f);
	manifest.kill_plane_margin = 0.5f;
	TerrainHost terrain(manifest, kSeed);
	ogb_peer_config config = authorityConfig();
	setSpawnPoints(config, { { kSpawnX, -0.75f, kSpawnZ } });
	PeerThread server(config, manifest, terrain);
	REQUIRE(server.waitStarted(10.0));
	std::this_thread::sleep_for(std::chrono::milliseconds(200));
	server.join();
	for (const std::string& line : log.matching("[Ringout.spawnPoints]"))
		UNSCOPED_INFO(line);
	const std::vector<std::string> rejected = log.matching("[Ringout.spawnPoints] REJECTED spawn_00");
	REQUIRE(rejected.size() == 1u);
	CHECK(rejected.front().find("at or below the kill plane (-1.5000 m) plus the 1.00 m margin") != std::string::npos);
}

namespace
{
constexpr float kFarX = 400.f;
constexpr float kFarZ = 400.f;

struct FarRun
{
	double                   framesPerSecond = 0.0;
	std::uint32_t            late = 0u;
	std::vector<std::string> bodies;
	std::vector<std::string> guard;
	ogb_status               joinStatus = -1;
};

bool isClientBody(const std::string& line)
{
	return line.find("[Terrain.Body] simId=") != std::string::npos && line.find("agreed=none") == std::string::npos;
}

std::uint32_t clientBodies(const LogCapture& log)
{
	std::uint32_t found = 0u;
	for (const std::string& line : log.matching("[Terrain.Body] simId="))
		found += isClientBody(line) ? 1u : 0u;
	return found;
}

FarRun runFarSpawn(double frameSeconds, bool joinLocal = false)
{
	LogCapture log;
	const ogb_world_manifest manifest = terrainManifest();
	TerrainHost serverTerrain{ manifest, kSeed };
	TerrainHost clientTerrain{ manifest, kSeed };
	const float spawnY = serverTerrain.heightAt(kFarX, kFarZ) + kRestAboveGround + kDropMetres;
	ogb_peer_config serverConfig = authorityConfig();
	setSpawnPoints(serverConfig, { { kFarX, spawnY, kFarZ } });
	PeerThread server(serverConfig, manifest, serverTerrain, frameSeconds);
	REQUIRE(server.waitStarted(10.0));
	ogb_peer_config clientConfigured = clientConfig(server.boundPort());
	setSpawnPoints(clientConfigured, { { kFarX, spawnY, kFarZ } });
	CHECK(serverConfig.max_local_players_per_connection >= 2u);
	std::atomic<bool> joined{ false };
	std::atomic<ogb_status> joinStatus{ -1 };
	const auto joinOnceCounted = [&](ogb_peer* peer)
	{
		if (!joinLocal || joined.load() || clientBodies(log) < 1u)
			return;
		std::uint8_t index = 0u;
		joinStatus.store(ogb_peer_local_player_join(peer, &index));
		joined.store(true);
	};
	PeerThread client(clientConfigured, manifest, clientTerrain, frameSeconds, joinOnceCounted);
	REQUIRE(client.waitStarted(15.0));
	const double started = nowSeconds();
	const std::uint64_t framesAtStart = client.frames();
	const std::uint32_t clientCounts = joinLocal ? 2u : 1u;
	CHECK(waitUntil([&] { return log.count("[Terrain.Body] simId=") >= 2u * clientCounts && clientBodies(log) >= clientCounts; },
		joinLocal ? 20.0 : 10.0));
	std::this_thread::sleep_for(std::chrono::seconds(2));
	FarRun run;
	run.joinStatus = joinStatus.load();
	run.framesPerSecond = static_cast<double>(client.frames() - framesAtStart) / (nowSeconds() - started);
	client.join();
	server.join();
	run.late = log.count("[Terrain.Late]");
	run.bodies = log.matching("[Terrain.Body] simId=");
	run.guard = log.matching("[StaticStream.Guard]");
	return run;
}
} // namespace

TEST_CASE("OgbWorld.Session.AClientCountsItsBrawlerAtAFarSpawnAtHighFrameRates", "[ogb]")
{
	const std::regex counted(R"(\[Terrain\.Body\] simId=\d+ counted tick=\d+ x=(-?[\d.]+) y=(-?[\d.]+) z=(-?[\d.]+))");
	const std::regex load(R"( load=([\d.]+) evict=([\d.]+))");
	for (const double hz : { 100.0, 144.0 })
	{
		for (int repeat = 0; repeat < 2; ++repeat)
		{
			const FarRun run = runFarSpawn(1.0 / hz);
			INFO(hz << " Hz target, run " << repeat << ": " << run.framesPerSecond << " client frames per second");
			CHECK(run.framesPerSecond > 0.8 * hz);
			REQUIRE(!run.guard.empty());
			std::smatch radii;
			REQUIRE(std::regex_search(run.guard.front(), radii, load));
			const double span = 32.0;
			CHECK(std::hypot(kFarX, kFarZ) - span * std::sqrt(2.0) > std::stod(radii[1].str()) + span);
			CHECK(run.late == 0u);
			REQUIRE(run.bodies.size() >= 2u);
			for (const std::string& line : run.bodies)
			{
				INFO(line);
				std::smatch match;
				REQUIRE(std::regex_search(line, match, counted));
				CHECK(std::fabs(std::stof(match[1].str()) - kFarX) < 1.f);
				CHECK(std::fabs(std::stof(match[3].str()) - kFarZ) < 1.f);
			}
		}
	}
}

TEST_CASE("OgbWorld.Session.AClientCountsTwoLocalBrawlersAtAFarSpawnAtHighFrameRates", "[ogb]")
{
	const std::regex counted(R"(\[Terrain\.Body\] simId=\d+ counted tick=\d+ x=(-?[\d.]+) y=(-?[\d.]+) z=(-?[\d.]+))");
	for (int repeat = 0; repeat < 2; ++repeat)
	{
		const FarRun run = runFarSpawn(1.0 / 144.0, true);
		INFO("144 Hz target, run " << repeat << ": " << run.framesPerSecond << " client frames per second");
		CHECK(run.framesPerSecond > 0.8 * 144.0);
		CHECK(run.joinStatus == OGB_OK);
		CHECK(run.late == 0u);
		std::uint32_t clientLines = 0u;
		for (const std::string& line : run.bodies)
		{
			INFO(line);
			clientLines += isClientBody(line) ? 1u : 0u;
			std::smatch match;
			REQUIRE(std::regex_search(line, match, counted));
			CHECK(std::hypot(std::stof(match[1].str()) - kFarX, std::stof(match[3].str()) - kFarZ) < 2.5f);
		}
		CHECK(clientLines >= 2u);
	}
}

namespace
{
constexpr double kTestAnchor = 29952.0;

std::string anchorLineOf(double x, double y, double z, const char* role)
{
	char line[128] = {};
	std::snprintf(line, sizeof(line), "[Anchor] world=(%.3f,%.3f,%.3f) role=%s range=4000.000", x, y, z, role);
	return line;
}

ogb_scripted_input walkingInput(float x)
{
	ogb_scripted_input input{};
	input.struct_size = sizeof(ogb_scripted_input);
	input.abi_version = OGB_ABI_VERSION;
	input.move_stick[0] = x;
	input.move_direction_world[0] = x;
	input.aim_direction[0] = x;
	return input;
}
} // namespace

TEST_CASE("OgbWorld.Session.AtAnAnchorAClientDropsOntoTheTerrainAndPosesComeOutInWorldMetres", "[ogb]")
{
	const double anchorY = GENERATE(0.0, 3.0);
	const double anchorX = anchorY == 0.0 ? kTestAnchor : -99968.0;
	const double anchorZ = anchorY == 0.0 ? kTestAnchor : 99968.0;
	INFO("anchor " << anchorX << "," << anchorY << "," << anchorZ);
	LogCapture log;
	WorldPair world(anchorX, anchorY, anchorZ);
	PeerThread server(world.serverConfig(), world.manifest, world.serverTerrain);
	REQUIRE(server.waitStarted(10.0));
	PeerThread client(world.clientConfigFor(server.boundPort()), world.manifest, world.clientTerrain);
	REQUIRE(client.waitStarted(15.0));
	const std::uint32_t own = client.ownSimId();
	REQUIRE(own != 0u);
	const float groundSim = static_cast<float>(static_cast<double>(world.serverTerrain.heightAt(world.spawnX, world.spawnZ)) - anchorY);
	const auto atRest = [&](const ogb_pose* pose)
	{
		return pose != nullptr && std::fabs(pose->local[0] - kSpawnX) < 0.01f && std::fabs(pose->local[2] - kSpawnZ) < 0.01f
			&& std::fabs(pose->local[1] - groundSim - 1.06f) < 0.02f;
	};
	int settledPolls = 0;
	std::string lastPoses;
	const bool settled = waitUntil([&]
	{
		if (!client.capture(5.0) || !server.capture(5.0))
			return false;
		const std::vector<ogb_pose> clientPoses = client.capturedPoses();
		const std::vector<ogb_pose> serverPoses = server.capturedPoses();
		const ogb_pose* mine = poseOf(clientPoses, own);
		const ogb_pose* theirs = poseOf(serverPoses, own);
		char text[192] = "missing";
		if (mine != nullptr && theirs != nullptr)
			std::snprintf(text, sizeof(text), "client (%.4f, %.4f, %.4f) server (%.4f, %.4f, %.4f) ground %.4f", mine->local[0],
				mine->local[1], mine->local[2], theirs->local[0], theirs->local[1], theirs->local[2], groundSim);
		lastPoses = text;
		const bool both = atRest(mine) && atRest(theirs);
		settledPolls = both ? settledPolls + 1 : 0;
		return settledPolls >= 30;
	}, 20.0);
	INFO("last poses " << lastPoses);
	CHECK(settled);
	const double anchor[3] = { anchorX, anchorY, anchorZ };
	for (PeerThread* peer : { &client, &server })
	{
		REQUIRE(peer->capture(5.0));
		const std::vector<ogb_pose> poses = peer->capturedPoses();
		const ogb_pose* pose = poseOf(poses, own);
		REQUIRE(pose != nullptr);
		for (int axis = 0; axis < 3; ++axis)
		{
			INFO("axis " << axis << " local " << pose->local[axis] << " world " << pose->world[axis]);
			CHECK(pose->world[axis] == anchor[axis] + static_cast<double>(pose->local[axis]));
		}
		CHECK(std::fabs(pose->world[0] - (anchorX + kSpawnX)) < 0.01);
		CHECK(std::fabs(pose->world[2] - (anchorZ + kSpawnZ)) < 0.01);
	}
	client.join();
	server.join();
	CHECK(client.worstFrameStatus() == OGB_OK);
	CHECK(server.worstFrameStatus() == OGB_OK);
	CHECK(log.count(anchorLineOf(anchorX, anchorY, anchorZ, "authority")) == 1u);
	CHECK(log.count(anchorLineOf(anchorX, anchorY, anchorZ, "client")) == 1u);
	CHECK(log.count("[Terrain.Body] simId=") >= 2u);
	CHECK(log.count("[Terrain.Late]") == 0u);
	CHECK(log.count("[Anchor.Range]") == 0u);
	CHECK(log.count("OG_CHECK") == 0u);
}

TEST_CASE("OgbWorld.Session.ThePeerReportsItsAnchor", "[ogb]")
{
	const ogb_world_manifest manifest = WorldPair(kTestAnchor, 2.0, -kTestAnchor).manifest;
	const ogb_peer_config config = authorityConfig();
	ogb_peer* peer = nullptr;
	REQUIRE(ogb_peer_create_world(&config, &manifest, &peer) == OGB_OK);
	double anchor[3] = { 1.0, 1.0, 1.0 };
	CHECK(ogb_peer_anchor(peer, anchor) == OGB_OK);
	CHECK(anchor[0] == kTestAnchor);
	CHECK(anchor[1] == 2.0);
	CHECK(anchor[2] == -kTestAnchor);
	CHECK(ogb_peer_destroy(peer) == OGB_OK);
}

TEST_CASE("OgbWorld.Session.AClientWithADifferentAnchorIsRefusedAtTheHandshake", "[ogb]")
{
	LogCapture log;
	WorldPair world(kTestAnchor, 0.0, kTestAnchor);
	PeerThread server(world.serverConfig(), world.manifest, world.serverTerrain);
	REQUIRE(server.waitStarted(10.0));
	ogb_world_manifest other = world.manifest;
	other.anchor[0] = kTestAnchor + 64.0;
	TerrainHost otherTerrain(other, kSeed);
	PeerThread client(world.clientConfigFor(server.boundPort()), other, otherTerrain);
	const bool refused = waitUntil([&] { return client.linkState() == OGB_LINK_DISCONNECTED; }, 10.0);
	CHECK(refused);
	CHECK(client.createStatus() == OGB_OK);
	CHECK(client.disconnectReason() == OGB_DISCONNECT_REJECTED);
	CHECK(!client.started());
	client.join();
	server.join();
	CHECK(log.count("reject=BuildMismatch") >= 1u);
	CHECK(log.count(anchorLineOf(kTestAnchor, 0.0, kTestAnchor, "authority")) == 1u);
	CHECK(log.count(anchorLineOf(kTestAnchor + 64.0, 0.0, kTestAnchor, "client")) == 1u);
	CHECK(log.count(anchorLineOf(kTestAnchor, 0.0, kTestAnchor, "client")) == 0u);
}

TEST_CASE("OgbWorld.Session.ABrawlerThatRoamsBeyondTheAnchorRangeIsCountedAndLoggedOncePerCrossing", "[ogb]")
{
	LogCapture log;
	WorldPair world(kTestAnchor, 0.0, kTestAnchor);
	world.manifest.anchor_range_metres = 30.f;
	PeerThread server(world.serverConfig(), world.manifest, world.serverTerrain);
	REQUIRE(server.waitStarted(10.0));
	std::atomic<std::uint32_t> clientCrossings{ 0u };
	std::atomic<float> clientX{ 0.f };
	const ogb_scripted_input walk = walkingInput(1.f);
	const auto walkOut = [&](ogb_peer* peer)
	{
		ogb_peer_set_scripted_input(peer, 0u, &walk);
		clientCrossings.store(countersOf(peer).anchor_range_crossings);
		for (const ogb_pose& pose : posesOf(peer))
		{
			if (pose.sim_id == infoOf(peer).own_sim_id)
				clientX.store(pose.local[0]);
		}
	};
	PeerThread client(world.clientConfigFor(server.boundPort()), world.manifest, world.clientTerrain, walkOut);
	REQUIRE(client.waitStarted(15.0));
	const bool crossed = waitUntil([&] { return clientCrossings.load() >= 1u && log.count("[Anchor.Range]") >= 2u; }, 20.0);
	CHECK(crossed);
	std::this_thread::sleep_for(std::chrono::milliseconds(500));
	const float walkedTo = clientX.load();
	client.join();
	server.join();
	INFO("walked to sim x " << walkedTo);
	CHECK(std::hypot(walkedTo, kSpawnZ) > 30.f);
	CHECK(clientCrossings.load() == 1u);
	const std::regex crossing(R"(\[Warning\]\[Anchor\.Range\] simId=(\d+) distance=([\d.]+) limit=30\.000 tick=\d+)");
	const std::vector<std::string> lines = log.matching("[Anchor.Range]");
	CHECK(lines.size() == 2u);
	for (const std::string& line : lines)
	{
		INFO(line);
		std::smatch match;
		REQUIRE(std::regex_search(line, match, crossing));
		CHECK(std::stoul(match[1].str()) == client.ownSimId());
		CHECK(std::stod(match[2].str()) >= 30.0);
		CHECK(std::stod(match[2].str()) < 31.0);
	}
}

TEST_CASE("OgbWorld.Session.AWalkingBrawlersWorldPositionIsItsLocalOnePlusTheAnchorInDouble", "[ogb]")
{
	const double anchor[3] = { -99968.0, 3.0, 99968.0 };
	WorldPair world(anchor[0], anchor[1], anchor[2]);
	PeerThread server(world.serverConfig(), world.manifest, world.serverTerrain);
	REQUIRE(server.waitStarted(10.0));
	std::atomic<std::uint32_t> checked{ 0u };
	std::atomic<std::uint32_t> mismatched{ 0u };
	std::atomic<std::uint32_t> fineX{ 0u };
	std::mutex firstMutex;
	std::string firstMismatch;
	const ogb_scripted_input walk = walkingInput(1.f);
	const auto walkAndCheck = [&](ogb_peer* peer)
	{
		ogb_peer_set_scripted_input(peer, 0u, &walk);
		const std::uint32_t own = infoOf(peer).own_sim_id;
		for (const ogb_pose& pose : posesOf(peer))
		{
			if (own == 0u || pose.sim_id != own || (pose.flags & OGB_POSE_APPLIED) == 0u)
				continue;
			bool exact = true;
			for (int axis = 0; axis < 3; ++axis)
			{
				exact = exact && pose.world[axis] == anchor[axis] + static_cast<double>(pose.local[axis]);
			}
			const float onWorldGrid = static_cast<float>(static_cast<double>(static_cast<float>(anchor[0] + pose.local[0])) - anchor[0]);
			fineX.fetch_add(onWorldGrid != pose.local[0] ? 1u : 0u);
			mismatched.fetch_add(exact ? 0u : 1u);
			if (!exact)
			{
				char text[256] = {};
				std::snprintf(text, sizeof(text), "local (%.9g, %.9g, %.9g) world (%.17g, %.17g, %.17g)", pose.local[0], pose.local[1],
					pose.local[2], pose.world[0], pose.world[1], pose.world[2]);
				const std::lock_guard<std::mutex> lock(firstMutex);
				if (firstMismatch.empty())
					firstMismatch = text;
			}
			checked.fetch_add(1u);
		}
	};
	PeerThread client(world.clientConfigFor(server.boundPort()), world.manifest, world.clientTerrain, walkAndCheck);
	REQUIRE(client.waitStarted(15.0));
	CHECK(waitUntil([&] { return fineX.load() >= 60u; }, 20.0));
	client.join();
	server.join();
	INFO(checked.load() << " poses checked, " << fineX.load() << " with an x below the world f32 step; first mismatch "
		<< firstMismatch);
	CHECK(checked.load() >= 60u);
	CHECK(mismatched.load() == 0u);
}
