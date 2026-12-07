// SPDX-License-Identifier: BUSL-1.1
// docs/OgbWorld-rationale.md

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <mutex>
#include <optional>
#include <regex>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../OgbWorldStream.h"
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
struct SpawnTableRun
{
	std::vector<std::string> targets;
	std::vector<std::string> slots;
	std::vector<std::string> sources;
};

SpawnTableRun spawnTableRun(const std::vector<std::vector<float>>& points)
{
	LogCapture log;
	ogb_world_manifest manifest = terrainManifest(32u, -1.f, 4.f);
	manifest.kill_plane_margin = 0.5f;
	TerrainHost terrain(manifest, kSeed);
	ogb_peer_config config = authorityConfig();
	setSpawnPoints(config, points);
	{
		PeerThread server(config, manifest, terrain);
		REQUIRE(server.waitStarted(10.0));
		std::this_thread::sleep_for(std::chrono::milliseconds(200));
		server.join();
	}
	SpawnTableRun run;
	const std::regex target(R"(\[Terrain\.Target\] index=(\d+) x=(-?[\d.]+) y=(-?[\d.]+) z=(-?[\d.]+) held=\d+)");
	for (const std::string& line : log.matching("[Terrain.Target]"))
	{
		std::smatch match;
		REQUIRE(std::regex_search(line, match, target));
		REQUIRE(std::stoul(match[1].str()) == run.targets.size());
		run.targets.push_back(match[2].str() + "," + match[3].str() + "," + match[4].str());
	}
	const std::regex slot(R"(\[Ringout\.spawnPoints\]   slot (\d+) -> \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\) \[(\w+)\])");
	for (const std::string& line : log.matching("[Ringout.spawnPoints]   slot "))
	{
		std::smatch match;
		REQUIRE(std::regex_search(line, match, slot));
		REQUIRE(std::stoul(match[1].str()) == run.slots.size());
		run.slots.push_back(match[2].str() + "," + match[3].str() + "," + match[4].str());
		run.sources.push_back(match[5].str());
	}
	return run;
}

std::string fourPlaces(const std::vector<float>& point)
{
	char text[96] = {};
	std::snprintf(text, sizeof(text), "%.4f,%.4f,%.4f", static_cast<double>(point[0]), static_cast<double>(point[1]),
		static_cast<double>(point[2]));
	return text;
}
} // namespace

TEST_CASE("OgbWorld.Session.TheStreamTargetsAreTheSimsSeededSpawnTable", "[ogb]")
{
	SECTION("one config point")
	{
		const std::vector<std::vector<float>> points{ { kSpawnX, 3.f, kSpawnZ } };
		const SpawnTableRun run = spawnTableRun(points);
		CHECK(run.targets.size() == 8u);
		CHECK(run.slots.size() == 8u);
		CHECK(run.targets == run.slots);
		REQUIRE(!run.targets.empty());
		CHECK(run.targets.front() == fourPlaces(points.front()));
	}
	SECTION("eight config points")
	{
		std::vector<std::vector<float>> points;
		for (std::uint32_t index = 0u; index < 8u; ++index)
		{
			const float angle = 6.28318530717958647692f * static_cast<float>(index) / 8.f;
			points.push_back({ kSpawnX + 3.f * std::cos(angle), 3.f, kSpawnZ + 3.f * std::sin(angle) });
		}
		const SpawnTableRun run = spawnTableRun(points);
		CHECK(run.targets.size() == 8u);
		CHECK(run.targets == run.slots);
		std::vector<std::string> configured;
		for (const std::vector<float>& point : points)
			configured.push_back(fourPlaces(point));
		CHECK(run.targets == configured);
		CHECK(run.sources == std::vector<std::string>(8u, "level"));
	}
	SECTION("a config point the kill plane rejects")
	{
		const std::vector<std::vector<float>> points{ { kSpawnX, -0.75f, kSpawnZ } };
		const SpawnTableRun run = spawnTableRun(points);
		CHECK(run.targets.size() == 8u);
		CHECK(run.targets == run.slots);
		CHECK(std::find(run.targets.begin(), run.targets.end(), fourPlaces(points.front())) == run.targets.end());
		CHECK(run.sources == std::vector<std::string>(8u, "authored"));
	}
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
	std::uint32_t            ownSimId = 0u;
	std::vector<std::string> starts;
	std::vector<std::string> registered;
	std::vector<std::string> startLimits;
	std::vector<std::string> clientStarts;
	std::uint32_t            leaverSimId = 0u;
	bool                     leaverRegistered = false;
	bool                     leaverGone = false;
	std::uint32_t            checkFailures = 0u;
	std::vector<std::string> clientLines;
	std::vector<std::string> serverLines;
};

constexpr const char* kFrameEndMark = "[ogbTest.FrameEnd]";

class ThreadLog
{
public:
	ThreadLog() { ogb_set_log_sink(&ThreadLog::sink, this); }
	~ThreadLog() { ogb_set_log_sink(nullptr, nullptr); }
	ThreadLog(const ThreadLog&) = delete;
	ThreadLog& operator=(const ThreadLog&) = delete;

	std::uint32_t count(const std::string& text) const { return static_cast<std::uint32_t>(matching(text).size()); }

	std::vector<std::string> matching(const std::string& text) const
	{
		const std::lock_guard<std::mutex> lock(m_mutex);
		std::vector<std::string> found;
		for (const auto& [thread, line] : m_lines)
		{
			if (line.find(text) != std::string::npos)
				found.push_back(line);
		}
		return found;
	}

	void markFrameEnd()
	{
		const std::lock_guard<std::mutex> lock(m_mutex);
		m_lines.emplace_back(std::this_thread::get_id(), kFrameEndMark);
	}

	std::vector<std::string> linesOn(std::thread::id thread) const { return matchingOn(thread, ""); }

	std::vector<std::string> matchingOn(std::thread::id thread, const std::string& text) const
	{
		const std::lock_guard<std::mutex> lock(m_mutex);
		std::vector<std::string> found;
		for (const auto& [from, line] : m_lines)
		{
			if (from == thread && line.find(text) != std::string::npos)
				found.push_back(line);
		}
		return found;
	}

private:
	static void sink(void* ctx, std::uint32_t, const char* line)
	{
		ThreadLog& self = *static_cast<ThreadLog*>(ctx);
		const std::lock_guard<std::mutex> lock(self.m_mutex);
		self.m_lines.emplace_back(std::this_thread::get_id(), line);
	}

	mutable std::mutex                                    m_mutex;
	std::vector<std::pair<std::thread::id, std::string>> m_lines;
};

class ThreadOf
{
public:
	void note()
	{
		const std::lock_guard<std::mutex> lock(m_mutex);
		m_thread = std::this_thread::get_id();
	}

	std::thread::id get() const
	{
		const std::lock_guard<std::mutex> lock(m_mutex);
		return m_thread;
	}

private:
	mutable std::mutex m_mutex;
	std::thread::id    m_thread;
};

bool isClientBody(const std::string& line)
{
	return line.find("[Terrain.Body] simId=") != std::string::npos && line.find(" role=client") != std::string::npos;
}

std::uint32_t clientBodies(const ThreadLog& log)
{
	std::uint32_t found = 0u;
	for (const std::string& line : log.matching("[Terrain.Body] simId="))
		found += isClientBody(line) ? 1u : 0u;
	return found;
}

std::string simIdField(std::uint32_t simId)
{
	return "simId=" + std::to_string(simId) + " ";
}

constexpr float kLeaverOffsetX = 8.f;

FarRun runFarSpawn(double frameSeconds, bool joinLocal = false, std::uint32_t cells = 32u, bool secondClientLeaves = false)
{
	ThreadLog log;
	const ogb_world_manifest manifest = terrainManifest(cells);
	TerrainHost serverTerrain{ manifest, kSeed };
	TerrainHost clientTerrain{ manifest, kSeed };
	TerrainHost leaverTerrain{ manifest, kSeed };
	const float spawnY = serverTerrain.heightAt(kFarX, kFarZ) + kRestAboveGround + kDropMetres;
	std::vector<std::vector<float>> spawns{ { kFarX, spawnY, kFarZ } };
	if (secondClientLeaves)
		spawns.push_back({ kFarX + kLeaverOffsetX, serverTerrain.heightAt(kFarX + kLeaverOffsetX, kFarZ) + kRestAboveGround + kDropMetres, kFarZ });
	ogb_peer_config serverConfig = authorityConfig();
	setSpawnPoints(serverConfig, spawns);
	ThreadOf serverThread;
	PeerThread server(serverConfig, manifest, serverTerrain, frameSeconds, [&serverThread](ogb_peer*) { serverThread.note(); });
	REQUIRE(server.waitStarted(10.0));
	ogb_peer_config clientConfigured = clientConfig(server.boundPort());
	setSpawnPoints(clientConfigured, spawns);
	CHECK(serverConfig.max_local_players_per_connection >= 2u);
	std::atomic<bool> joined{ false };
	std::atomic<ogb_status> joinStatus{ -1 };
	ThreadOf clientThread;
	const auto joinOnceCounted = [&](ogb_peer* peer)
	{
		clientThread.note();
		log.markFrameEnd();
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
	FarRun run;
	if (secondClientLeaves)
	{
		auto leaver = std::make_unique<PeerThread>(clientConfigured, manifest, leaverTerrain, frameSeconds);
		CHECK(leaver->waitStarted(15.0));
		run.leaverRegistered = waitUntil([&]
		{
			run.leaverSimId = leaver->ownSimId();
			return run.leaverSimId != 0u
				&& !log.matchingOn(clientThread.get(), "[Terrain.Registered] " + simIdField(run.leaverSimId)).empty();
		}, 15.0);
		leaver->join();
		leaver.reset();
		run.leaverGone = waitUntil([&] { return run.leaverSimId != 0u && (client.registeredMask() & (1u << run.leaverSimId)) == 0u; },
			15.0);
	}
	std::this_thread::sleep_for(std::chrono::seconds(2));
	run.joinStatus = joinStatus.load();
	run.framesPerSecond = static_cast<double>(client.frames() - framesAtStart) / (nowSeconds() - started);
	run.ownSimId = client.ownSimId();
	client.join();
	server.join();
	const std::thread::id clientId = clientThread.get();
	run.late = log.count("[Terrain.Late]");
	run.bodies = log.matching("[Terrain.Body] simId=");
	run.guard = log.matching("[StaticStream.Guard]");
	run.starts = log.matchingOn(clientId, "[Terrain.Start] ");
	run.registered = log.matchingOn(clientId, "[Terrain.Registered] ");
	run.startLimits = log.matchingOn(clientId, "[Terrain.StartLimit] ");
	run.clientStarts = log.matchingOn(clientId, "[SimHost.ClientStart] ");
	run.checkFailures = log.count("OG_CHECK");
	run.clientLines = log.linesOn(clientId);
	run.serverLines = log.linesOn(serverThread.get());
	return run;
}

std::vector<std::string> linesOf(const std::vector<std::string>& lines, std::uint32_t simId)
{
	std::vector<std::string> found;
	for (const std::string& line : lines)
	{
		if (line.find(simIdField(simId)) != std::string::npos)
			found.push_back(line);
	}
	return found;
}

double fieldOf(const std::string& line, const std::string& name)
{
	const std::regex field(" " + name + "=(-?[0-9.]+)");
	std::smatch match;
	REQUIRE(std::regex_search(line, match, field));
	return std::stod(match[1].str());
}

std::optional<std::size_t> firstIndexOf(const std::vector<std::string>& lines, const std::string& text)
{
	for (std::size_t index = 0u; index < lines.size(); ++index)
	{
		if (lines[index].find(text) != std::string::npos)
			return index;
	}
	return std::nullopt;
}

void checkStartReleased(const std::vector<std::string>& lines, std::uint32_t simId, bool mustBeCounted)
{
	INFO("sim id " << simId);
	const std::optional<std::size_t> firstCount = firstIndexOf(lines, "[Terrain.Body] " + simIdField(simId) + "counted");
	std::vector<std::size_t> releases;
	for (std::size_t index = 0u; index < lines.size(); ++index)
	{
		if (lines[index].find("[Terrain.StartReleased] " + simIdField(simId)) != std::string::npos)
			releases.push_back(index);
	}
	if (mustBeCounted)
		REQUIRE(firstCount.has_value());
	if (!firstCount.has_value())
	{
		CHECK(releases.empty());
		return;
	}
	REQUIRE(releases.size() == 1u);
	CHECK(releases.front() > *firstCount);
}

bool endsWith(const std::string& line, const std::string& suffix)
{
	return line.size() >= suffix.size() && line.compare(line.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::uint32_t checkBodyRoles(const std::vector<std::string>& lines, const std::string& role)
{
	std::uint32_t found = 0u;
	for (const std::string& line : lines)
	{
		if (line.find("[Terrain.Body] simId=") == std::string::npos)
			continue;
		INFO(line);
		CHECK(endsWith(line, " role=" + role));
		++found;
	}
	return found;
}

std::uint32_t checkCountedAtRegistration(const std::vector<std::string>& clientLines)
{
	std::uint32_t registrations = 0u;
	for (std::size_t index = 0u; index < clientLines.size(); ++index)
	{
		if (clientLines[index].find("[Terrain.Registered] simId=") == std::string::npos)
			continue;
		++registrations;
		const std::string& registered = clientLines[index];
		INFO(registered);
		const auto simId = static_cast<std::uint32_t>(fieldOf(registered, "simId"));
		const auto tick = static_cast<std::uint32_t>(fieldOf(registered, "tick"));
		std::size_t next = index + 1u;
		if (next < clientLines.size() && clientLines[next].find("[Warning][Terrain.StartBudget] " + simIdField(simId)) != std::string::npos)
			++next;
		REQUIRE(next < clientLines.size());
		const std::string& body = clientLines[next];
		INFO("next line: " << body);
		CHECK(body.find("[Terrain.Body] " + simIdField(simId) + "counted tick=" + std::to_string(tick) + " ") != std::string::npos);
		CHECK(endsWith(body, " role=client"));
	}
	CHECK(checkBodyRoles(clientLines, "client") >= registrations);
	return registrations;
}

class PoseBook
{
public:
	void note(const std::vector<ogb_pose>& poses)
	{
		const std::lock_guard<std::mutex> lock(m_mutex);
		for (const ogb_pose& pose : poses)
		{
			if ((pose.flags & OGB_POSE_APPLIED) != 0u)
				m_poses[pose.sim_id] = pose;
		}
	}

	std::optional<ogb_pose> of(std::uint32_t simId) const
	{
		const std::lock_guard<std::mutex> lock(m_mutex);
		const auto found = m_poses.find(simId);
		if (found == m_poses.end())
			return std::nullopt;
		return found->second;
	}

private:
	mutable std::mutex                   m_mutex;
	std::map<std::uint32_t, ogb_pose>    m_poses;
};

constexpr float kJoinerOffsetZ = 128.f;
constexpr float kWalkMetres = 40.f;
} // namespace

TEST_CASE("OgbWorld.Session.AClientStartsItsOwnBrawlerAtTheAuthoritysPositionOnLoadedGround", "[ogb]")
{
	const FarRun run = runFarSpawn(1.0 / 100.0, false, 64u, true);
	INFO(run.framesPerSecond << " client frames per second");
	for (const std::string& line : run.starts)
		UNSCOPED_INFO(line);
	for (const std::string& line : run.registered)
		UNSCOPED_INFO(line);
	REQUIRE(run.ownSimId != 0u);
	CHECK(run.checkFailures == 0u);
	CHECK(run.late == 0u);

	const std::vector<std::string> starts = linesOf(run.starts, run.ownSimId);
	const std::vector<std::string> clientStarts = linesOf(run.clientStarts, run.ownSimId);
	const std::vector<std::string> registered = linesOf(run.registered, run.ownSimId);
	REQUIRE(starts.size() == 1u);
	CHECK(clientStarts.size() == 1u);
	REQUIRE(registered.size() == 1u);
	CHECK(std::fabs(fieldOf(starts.front(), "x") - kFarX) < 1.0);
	CHECK(std::fabs(fieldOf(starts.front(), "z") - kFarZ) < 1.0);
	const double age = fieldOf(registered.front(), "age");
	const double budget = fieldOf(registered.front(), "budget");
	CHECK(age <= budget);
	CHECK(fieldOf(starts.front(), "budget") == budget);

	REQUIRE(run.startLimits.size() == 1u);
	REQUIRE(!run.guard.empty());
	const std::string& limit = run.startLimits.front();
	const double aMax = fieldOf(limit, "aMax");
	CHECK(budget == aMax);
	CHECK(aMax == 77.0);
	const std::string& guard = run.guard.front();
	CHECK(fieldOf(limit, "target") == fieldOf(guard, "target"));
	CHECK(fieldOf(limit, "G") == fieldOf(guard, "G"));
	const double recomputed = std::floor((fieldOf(guard, "target") - fieldOf(guard, "G"))
		/ (fieldOf(guard, "vMax") * fieldOf(guard, "tickSeconds")));
	CHECK(recomputed == aMax);

	CHECK(run.leaverSimId != 0u);
	CHECK(run.leaverSimId != run.ownSimId);
	CHECK(run.leaverRegistered);
	CHECK(run.leaverGone);
	CHECK(linesOf(run.registered, run.leaverSimId).size() == 1u);
	CHECK(linesOf(run.starts, run.leaverSimId).size() == 1u);

	checkStartReleased(run.clientLines, run.ownSimId, true);
	checkStartReleased(run.clientLines, run.leaverSimId, false);
	CHECK(checkCountedAtRegistration(run.clientLines) >= 2u);
	CHECK(checkBodyRoles(run.serverLines, "authority") >= 2u);
	CHECK(fieldOf(starts.front(), "needed") <= fieldOf(starts.front(), "applied"));
	CHECK(fieldOf(starts.front(), "applied") <= fieldOf(starts.front(), "posted"));
}

TEST_CASE("OgbWorld.Session.AClientCountsItsBrawlerAtAFarSpawnAtHighFrameRates", "[ogb]")
{
	const std::regex counted(R"(\[Terrain\.Body\] simId=\d+ counted tick=\d+ x=(-?[\d.]+) y=(-?[\d.]+) z=(-?[\d.]+) role=(client|authority)$)");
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
			CHECK(checkCountedAtRegistration(run.clientLines) >= 1u);
			CHECK(checkBodyRoles(run.serverLines, "authority") >= 1u);
		}
	}
}

TEST_CASE("OgbWorld.Session.AClientCountsTwoLocalBrawlersAtAFarSpawnAtHighFrameRates", "[ogb]")
{
	const std::regex counted(R"(\[Terrain\.Body\] simId=\d+ counted tick=\d+ x=(-?[\d.]+) y=(-?[\d.]+) z=(-?[\d.]+) role=(client|authority)$)");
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
		CHECK(checkCountedAtRegistration(run.clientLines) >= 2u);
		CHECK(checkBodyRoles(run.serverLines, "authority") >= 2u);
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

TEST_CASE("OgbWorld.Session.AClientsGateWaitsForTheGroundOfABrawlerThatWalkedOffItsSpawn", "[ogb]")
{
	ThreadLog log;
	const ogb_world_manifest manifest = terrainManifest(32u);
	TerrainHost serverTerrain{ manifest, kSeed };
	TerrainHost walkerTerrain{ manifest, kSeed };
	TerrainHost joinerTerrain{ manifest, kSeed };
	const float joinerZ = kFarZ - kJoinerOffsetZ;
	const std::vector<std::vector<float>> spawns{
		{ kFarX, serverTerrain.heightAt(kFarX, kFarZ) + kRestAboveGround + kDropMetres, kFarZ },
		{ kFarX, serverTerrain.heightAt(kFarX, joinerZ) + kRestAboveGround + kDropMetres, joinerZ } };
	ogb_peer_config serverConfig = authorityConfig();
	setSpawnPoints(serverConfig, spawns);
	PoseBook authorityPoses;
	PeerThread server(serverConfig, manifest, serverTerrain, [&authorityPoses](ogb_peer* peer) { authorityPoses.note(posesOf(peer)); });
	REQUIRE(server.waitStarted(10.0));
	ogb_peer_config clientConfigured = clientConfig(server.boundPort());
	setSpawnPoints(clientConfigured, spawns);

	std::atomic<bool> walking{ true };
	std::atomic<float> walkerX{ 0.f };
	const ogb_scripted_input walk = walkingInput(1.f);
	const ogb_scripted_input stand = walkingInput(0.f);
	PeerThread walker(clientConfigured, manifest, walkerTerrain, [&](ogb_peer* peer)
	{
		ogb_peer_set_scripted_input(peer, 0u, walking.load() ? &walk : &stand);
		const std::uint32_t own = infoOf(peer).own_sim_id;
		for (const ogb_pose& pose : posesOf(peer))
		{
			if (pose.sim_id == own && (pose.flags & OGB_POSE_APPLIED) != 0u)
				walkerX.store(pose.local[0]);
		}
	});
	REQUIRE(walker.waitStarted(15.0));
	const double walkStarted = nowSeconds();
	CHECK(waitUntil([&] { return walkerX.load() - kFarX >= kWalkMetres; }, 60.0));
	walking.store(false);
	INFO("walked " << walkerX.load() - kFarX << " m in " << nowSeconds() - walkStarted << " s");
	const std::uint32_t walkerId = walker.ownSimId();
	REQUIRE(walkerId != 0u);
	const bool still = waitUntil([&]
	{
		const std::optional<ogb_pose> before = authorityPoses.of(walkerId);
		std::this_thread::sleep_for(std::chrono::milliseconds(300));
		const std::optional<ogb_pose> after = authorityPoses.of(walkerId);
		return before.has_value() && after.has_value()
			&& std::hypot(after->local[0] - before->local[0], after->local[2] - before->local[2]) < 0.01f;
	}, 10.0);
	CHECK(still);

	ThreadOf joinerThread;
	PeerThread joiner(clientConfigured, manifest, joinerTerrain, [&joinerThread, &log](ogb_peer*)
	{
		joinerThread.note();
		log.markFrameEnd();
	});
	REQUIRE(joiner.waitStarted(15.0));
	const std::string walkerField = simIdField(walkerId);
	CHECK(waitUntil([&] { return !log.matchingOn(joinerThread.get(), "[Terrain.Start] " + walkerField).empty(); }, 20.0));
	CHECK(waitUntil([&] { return !log.matchingOn(joinerThread.get(), "[Terrain.StartReleased] " + walkerField).empty(); }, 15.0));
	const std::optional<ogb_pose> authorityAt = authorityPoses.of(walkerId);
	const std::uint32_t joinerId = joiner.ownSimId();
	joiner.join();
	walker.join();
	server.join();

	const std::vector<std::string> lines = log.linesOn(joinerThread.get());
	CHECK(log.count("OG_CHECK") == 0u);
	CHECK(log.count("[Terrain.Late]") == 0u);
	REQUIRE(joinerId != 0u);
	REQUIRE(authorityAt.has_value());
	const std::vector<std::string> joinerStarts = linesOf(log.matchingOn(joinerThread.get(), "[Terrain.Start] "), joinerId);
	REQUIRE(joinerStarts.size() == 1u);
	CHECK(std::fabs(fieldOf(joinerStarts.front(), "z") - joinerZ) < 1.0);

	const std::vector<std::string> starts = linesOf(log.matchingOn(joinerThread.get(), "[Terrain.Start] "), walkerId);
	REQUIRE(starts.size() == 1u);
	const std::string& start = starts.front();
	INFO(start);
	CHECK(fieldOf(start, "waitedFrames") > 0.0);
	CHECK(std::fabs(fieldOf(start, "x") - static_cast<double>(authorityAt->local[0])) < 0.5);
	CHECK(std::fabs(fieldOf(start, "z") - static_cast<double>(authorityAt->local[2])) < 0.5);
	CHECK(fieldOf(start, "x") - kFarX >= static_cast<double>(kWalkMetres) - 1.0);
	const double needed = fieldOf(start, "needed");
	CHECK(needed > 0.0);
	CHECK(needed <= fieldOf(start, "applied"));
	CHECK(fieldOf(start, "applied") <= fieldOf(start, "posted"));

	const std::vector<std::string> limits = log.matchingOn(joinerThread.get(), "[Terrain.StartLimit] ");
	REQUIRE(limits.size() == 1u);
	const glm::vec3 at(static_cast<float>(fieldOf(start, "x")), static_cast<float>(fieldOf(start, "y")),
		static_cast<float>(fieldOf(start, "z")));
	const float targetRadius = static_cast<float>(fieldOf(limits.front(), "target"));
	const auto discAt = [&manifest, targetRadius](const glm::vec3& centre)
	{
		return gridBatchesNear(ogbWorld::latticeOf(manifest).grid(), GridSlotAssigner{ manifest.grid_k, 0u },
			std::span<const glm::vec3>(&centre, 1u), targetRadius);
	};
	const std::vector<StaticStreamBatch> disc = discAt(at);
	REQUIRE(!disc.empty());
	std::set<std::uint64_t> spawnDiscKeys;
	for (const std::vector<float>& spawn : spawns)
	{
		for (const StaticStreamBatch& batch : discAt(glm::vec3(spawn[0], spawn[1], spawn[2])))
			spawnDiscKeys.insert(batch.key.value);
	}
	const auto beyondSpawnDiscs = std::count_if(disc.begin(), disc.end(),
		[&spawnDiscKeys](const StaticStreamBatch& batch) { return !spawnDiscKeys.contains(batch.key.value); });
	CHECK(beyondSpawnDiscs > 0);
	const std::optional<std::size_t> startIndex = firstIndexOf(lines, "[Terrain.Start] " + walkerField);
	REQUIRE(startIndex.has_value());
	std::uint32_t checked = 0u;
	std::uint32_t refused = 0u;
	for (const StaticStreamBatch& batch : disc)
	{
		const std::string coord = "coord=" + std::to_string(gridBatchX(batch.key)) + "," + std::to_string(gridBatchZ(batch.key));
		INFO(coord);
		if (firstIndexOf(lines, "[Warning][Terrain.StartUnder] " + walkerField + coord).has_value())
		{
			++refused;
			continue;
		}
		const std::optional<std::size_t> added = firstIndexOf(lines, "[Terrain.Chunk] op=add " + coord + " slot=");
		REQUIRE(added.has_value());
		CHECK(*added < *startIndex);
		++checked;
	}
	CHECK(refused == 0u);
	CHECK(checked == disc.size());

	checkStartReleased(lines, walkerId, true);
	checkStartReleased(lines, joinerId, true);
	CHECK(checkCountedAtRegistration(lines) >= 2u);
}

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
