// SPDX-License-Identifier: BUSL-1.1
// docs/OgbWorld-rationale.md

#include <catch_amalgamated.hpp>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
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
	float              spawnY = 0.f;

	ogb_peer_config serverConfig() const
	{
		ogb_peer_config config = authorityConfig();
		setSpawnPoints(config, { { kSpawnX, spawnY, kSpawnZ } });
		return config;
	}

	ogb_peer_config clientConfigFor(std::uint16_t port) const
	{
		ogb_peer_config config = clientConfig(port);
		setSpawnPoints(config, { { kSpawnX, spawnY, kSpawnZ } });
		return config;
	}

	WorldPair() { spawnY = serverTerrain.heightAt(kSpawnX, kSpawnZ) + kRestAboveGround + kDropMetres; }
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
	const ogb_pose* mine = poseOf(client.capturedPoses(), own);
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
