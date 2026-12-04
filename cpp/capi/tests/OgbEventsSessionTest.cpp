// SPDX-License-Identifier: BUSL-1.1
// docs/OgbEvents-rationale.md

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include "OgbCapiTestKit.h"
#include "og_brawler.h"

namespace
{
using namespace ogbCapiTest;

constexpr double kJoinSeconds = 20.0;
constexpr double kDeathSeconds = 60.0;
constexpr float  kKillPlane = 2.5f;
constexpr double kStallSeconds = 0.7;
constexpr int    kStallAttempts = 6;
constexpr uint32_t kStallWindowTicks = 72u;

ogb_peer_config deathWorld(ogb_peer_config config)
{
	setSpawnPoints(config, { { 3.f, 4.f, -3.f }, { -3.f, 4.f, 3.f }, { 6.f, 4.f, 0.f }, { -6.f, 4.f, 0.f }, { 0.f, 4.f, 6.f },
		{ 0.f, 4.f, -6.f }, { 6.f, 4.f, 6.f }, { -6.f, 4.f, -6.f } });
	config.has_kill_plane = 1u;
	config.kill_plane_height = kKillPlane;
	config.seat_primary_on_connect = 0u;
	return config;
}

ogb_command commandOf(uint32_t kind, uint32_t connection = 0u)
{
	ogb_command command;
	ogb_command_init(&command, kind);
	command.connection = connection;
	return command;
}

class EventProbe
{
public:
	using Step = std::function<ogb_status(ogb_peer*)>;

	void onFrame(ogb_peer* peer)
	{
		std::vector<ogb_event> batch(16u);
		for (;;)
		{
			uint32_t count = 0u;
			const ogb_status polled = ogb_peer_poll_events(peer, batch.data(), sizeof(ogb_event), static_cast<uint32_t>(batch.size()), &count);
			const std::lock_guard<std::mutex> lock(m_mutex);
			if (polled != OGB_OK)
			{
				m_pollFailures.push_back(polled);
				break;
			}
			m_events.insert(m_events.end(), batch.begin(), batch.begin() + count);
			if (count < batch.size())
				break;
		}
		std::vector<uint32_t> connections(8u);
		uint32_t connectionCount = 0u;
		const bool listed = ogb_peer_connections(peer, connections.data(), static_cast<uint32_t>(connections.size()), &connectionCount) == OGB_OK;
		connections.resize(listed ? connectionCount : 0u);
		std::vector<Step> steps;
		{
			const std::lock_guard<std::mutex> lock(m_mutex);
			m_connections = connections;
			steps.swap(m_steps);
		}
		for (Step& step : steps)
		{
			const ogb_status status = step(peer);
			const std::lock_guard<std::mutex> lock(m_mutex);
			m_statuses.push_back(status);
		}
	}

	void run(Step step)
	{
		const std::lock_guard<std::mutex> lock(m_mutex);
		m_steps.push_back(std::move(step));
	}

	void command(uint32_t kind, bool toFirstConnection = false)
	{
		run([this, kind, toFirstConnection](ogb_peer* peer)
		{
			const uint32_t connection = toFirstConnection ? firstConnection() : 0u;
			const ogb_command command = commandOf(kind, connection);
			return ogb_peer_command(peer, &command);
		});
	}

	std::vector<ogb_status> statuses() const
	{
		const std::lock_guard<std::mutex> lock(m_mutex);
		return m_statuses;
	}

	std::size_t statusCount() const { return statuses().size(); }

	bool settled(std::size_t sent, double seconds) const
	{
		return waitUntil([&] { return statusCount() >= sent; }, seconds);
	}

	std::vector<ogb_event> events() const
	{
		const std::lock_guard<std::mutex> lock(m_mutex);
		return m_events;
	}

	std::vector<ogb_status> pollFailures() const
	{
		const std::lock_guard<std::mutex> lock(m_mutex);
		return m_pollFailures;
	}

	uint32_t firstConnection() const
	{
		const std::lock_guard<std::mutex> lock(m_mutex);
		return m_connections.empty() ? 0u : m_connections.front();
	}

	std::size_t connectionCount() const
	{
		const std::lock_guard<std::mutex> lock(m_mutex);
		return m_connections.size();
	}

	uint32_t count(uint32_t kind, uint32_t confirmed) const
	{
		uint32_t found = 0u;
		for (const ogb_event& event : events())
			found += event.kind == kind && event.confirmed == confirmed ? 1u : 0u;
		return found;
	}

private:
	mutable std::mutex      m_mutex;
	std::vector<ogb_event>  m_events;
	std::vector<ogb_status> m_pollFailures;
	std::vector<uint32_t>   m_connections;
	std::vector<Step>       m_steps;
	std::vector<ogb_status> m_statuses;
};

class OpenOnlyClient
{
public:
	explicit OpenOnlyClient(ogb_peer_config config) : m_config(config), m_thread([this] { run(); }) {}
	~OpenOnlyClient() { join(); }
	OpenOnlyClient(const OpenOnlyClient&) = delete;
	OpenOnlyClient& operator=(const OpenOnlyClient&) = delete;

	void join()
	{
		m_stop.store(true);
		if (m_thread.joinable())
			m_thread.join();
	}

	std::uint32_t linkState() const { return m_linkState.load(); }

private:
	void run()
	{
		ogb_peer* peer = nullptr;
		if (ogb_peer_create(&m_config, &peer) != OGB_OK || ogb_peer_open(peer) != OGB_OK)
		{
			if (peer != nullptr)
				ogb_peer_destroy(peer);
			return;
		}
		double last = nowSeconds();
		while (!m_stop.load())
		{
			std::this_thread::sleep_for(std::chrono::duration<double>(kFrameSeconds));
			const double now = nowSeconds();
			ogb_peer_frame(peer, now - last);
			last = now;
			m_linkState.store(infoOf(peer).link_state);
		}
		ogb_peer_destroy(peer);
	}

	ogb_peer_config            m_config;
	std::atomic<bool>          m_stop{ false };
	std::atomic<std::uint32_t> m_linkState{ OGB_LINK_NONE };
	std::thread                m_thread;
};

std::optional<uint32_t> fieldOf(const std::string& line, const std::string& name, std::size_t from = 0u)
{
	const std::size_t at = line.find(name, from);
	if (at == std::string::npos)
		return std::nullopt;
	return static_cast<uint32_t>(std::strtoul(line.c_str() + at + name.size(), nullptr, 10));
}

struct Logged
{
	uint32_t simId = 0u;
	uint32_t tick = 0u;
};

std::vector<Logged> logged(const LogCapture& log, const std::string& tag)
{
	std::vector<Logged> found;
	for (const std::string& line : log.matching(tag + " id="))
	{
		const std::size_t at = line.find(tag);
		const std::optional<uint32_t> simId = fieldOf(line, " id=", at);
		const std::optional<uint32_t> tick = fieldOf(line, " tick=", at);
		if (simId.has_value() && tick.has_value())
			found.push_back(Logged{ *simId, *tick });
	}
	return found;
}

uint32_t matches(const std::vector<ogb_event>& events, uint32_t kind, uint32_t tick, uint32_t simId, uint32_t confirmed)
{
	uint32_t found = 0u;
	for (const ogb_event& event : events)
		found += event.kind == kind && event.tick == tick && event.sim_id == simId && event.confirmed == confirmed ? 1u : 0u;
	return found;
}
} // namespace

TEST_CASE("OgbEvents.EveryAuthorityRingoutDeathIsOneConfirmedEventWithItsTickAndId", "[ogb]")
{
	LogCapture log;
	EventProbe host;
	PeerThread server(deathWorld(authorityConfig()), [&host](ogb_peer* peer) { host.onFrame(peer); });
	REQUIRE(server.waitOpened(kJoinSeconds));
	auto client = std::make_unique<OpenOnlyClient>(deathWorld(clientConfig(server.boundPort())));
	REQUIRE(waitUntil([&] { return host.connectionCount() == 1u; }, kJoinSeconds));
	host.command(OGB_COMMAND_SPAWN, true);
	REQUIRE(host.settled(1u, kJoinSeconds));
	CHECK(host.statuses() == std::vector<ogb_status>{ OGB_OK });
	const bool died = waitUntil([&] { return host.count(OGB_EVENT_RINGOUT_DEATH, OGB_EVENT_CONFIRMED) >= 3u; }, kDeathSeconds);
	client->join();
	const bool despawned = waitUntil([&] { return log.count("why=disconnected") == 1u; }, kJoinSeconds);
	std::this_thread::sleep_for(std::chrono::milliseconds(300));
	server.join();
	REQUIRE(died);
	REQUIRE(despawned);

	const std::vector<std::string> spawned = log.matching("[OgbCapi.Command] spawned conn=");
	REQUIRE(spawned.size() == 1u);
	const std::optional<uint32_t> simId = fieldOf(spawned.front(), " id=");
	REQUIRE(simId.has_value());
	const std::vector<ogb_event> events = host.events();
	const std::vector<Logged> deaths = logged(log, "[Ringout.death]");
	const std::vector<Logged> respawns = logged(log, "[Ringout.respawn]");
	for (const std::string& line : log.matching("[Ringout."))
		UNSCOPED_INFO(line);
	for (const std::string& line : log.matching("[OgbCapi.Event]"))
		UNSCOPED_INFO(line);
	REQUIRE(deaths.size() >= 3u);
	REQUIRE(respawns.size() >= 2u);
	for (const Logged& death : deaths)
	{
		INFO("death id " << death.simId << " tick " << death.tick);
		CHECK(death.simId == *simId);
		CHECK(matches(events, OGB_EVENT_RINGOUT_DEATH, death.tick, death.simId, OGB_EVENT_CONFIRMED) == 1u);
	}
	for (const Logged& respawn : respawns)
	{
		INFO("respawn id " << respawn.simId << " tick " << respawn.tick);
		CHECK(respawn.simId == *simId);
		CHECK(matches(events, OGB_EVENT_RESPAWN, respawn.tick, respawn.simId, OGB_EVENT_CONFIRMED) == 1u);
	}
	CHECK(host.count(OGB_EVENT_RINGOUT_DEATH, OGB_EVENT_CONFIRMED) == deaths.size());
	CHECK(host.count(OGB_EVENT_RESPAWN, OGB_EVENT_CONFIRMED) == respawns.size());
	for (const ogb_event& event : events)
	{
		CHECK(event.confirmed == OGB_EVENT_CONFIRMED);
		CHECK(event.flags == 0u);
		CHECK(event.other_id == 0u);
		CHECK(event.observed_tick >= event.tick);
		for (std::size_t axis = 0u; axis < 3u; ++axis)
			CHECK(event.world[axis] == static_cast<double>(event.local[axis]));
		if (event.kind == OGB_EVENT_RINGOUT_DEATH)
		{
			CHECK(event.observed_tick == event.tick);
			CHECK(event.local[1] < kKillPlane);
			CHECK(event.local[1] > kKillPlane - 0.5f);
		}
	}
	CHECK(host.pollFailures().empty());
	CHECK(log.count("[Warning][OgbCapi.Event]") == 0u);
	CHECK(log.count("OG_CHECK") == 0u);
}

TEST_CASE("OgbCapi.AHostStartsStopsAndRestartsAMatchAndAClientConfirmsItsPredictedDeaths", "[ogb]")
{
	LogCapture log;
	EventProbe host;
	EventProbe player;
	PeerThread server(deathWorld(authorityConfig()), [&host](ogb_peer* peer) { host.onFrame(peer); });
	REQUIRE(server.waitOpened(kJoinSeconds));
	PeerThread client(deathWorld(clientConfig(server.boundPort())), [&player](ogb_peer* peer) { player.onFrame(peer); });
	REQUIRE(waitUntil([&] { return host.connectionCount() == 1u; }, kJoinSeconds));
	CHECK_FALSE(client.started());

	host.command(OGB_COMMAND_DESPAWN, true);
	host.run([](ogb_peer* peer)
	{
		const ogb_command command = commandOf(OGB_COMMAND_SPAWN, 999u);
		return ogb_peer_command(peer, &command);
	});
	host.run([&host](ogb_peer* peer)
	{
		ogb_command command = commandOf(OGB_COMMAND_SPAWN, host.firstConnection());
		command.local_index = 1u;
		return ogb_peer_command(peer, &command);
	});
	host.run([](ogb_peer* peer)
	{
		const ogb_command command = commandOf(9u);
		return ogb_peer_command(peer, &command);
	});
	host.command(OGB_COMMAND_START_MATCH);
	REQUIRE(host.settled(5u, kJoinSeconds));
	CHECK(host.statuses() == std::vector<ogb_status>{ OGB_BAD_STATE, OGB_NOT_CONNECTED, OGB_INVALID_ARGUMENT, OGB_INVALID_ARGUMENT, OGB_OK });

	REQUIRE(client.waitStarted(kJoinSeconds * 3.0));
	const uint32_t first = client.ownSimId();
	REQUIRE(first != 0u);
	player.command(OGB_COMMAND_START_MATCH);
	REQUIRE(player.settled(1u, kJoinSeconds));
	CHECK(player.statuses() == std::vector<ogb_status>{ OGB_WRONG_ROLE });
	const bool confirmedOnClient = waitUntil([&]
	{
		uint32_t found = 0u;
		for (const ogb_event& event : player.events())
			found += event.kind == OGB_EVENT_RINGOUT_DEATH && event.confirmed == OGB_EVENT_CONFIRMED && event.sim_id == first ? 1u : 0u;
		return found >= 2u;
	}, kDeathSeconds);
	REQUIRE(confirmedOnClient);

	host.command(OGB_COMMAND_STOP_MATCH);
	REQUIRE(host.settled(6u, kJoinSeconds));
	const bool emptied = waitUntil([&] { return server.registeredMask() == 0u && (client.registeredMask() & (1u << first)) == 0u; },
		kJoinSeconds);
	host.command(OGB_COMMAND_START_MATCH);
	REQUIRE(host.settled(7u, kJoinSeconds));
	const bool reseated = waitUntil([&]
	{
		return server.registeredMask() != 0u && client.registeredMask() != 0u;
	}, kJoinSeconds * 3.0);
	const bool ownMoved = waitUntil([&] { return client.ownSimId() != first && (client.registeredMask() & (1u << client.ownSimId())) != 0u; },
		kJoinSeconds);
	const std::uint32_t serverMask = server.registeredMask();
	const std::uint32_t clientMask = client.registeredMask();
	const std::uint32_t second = client.ownSimId();
	std::this_thread::sleep_for(std::chrono::milliseconds(500));
	client.join();
	server.join();
	for (const std::string& line : log.matching("[OgbCapi.Command]"))
		UNSCOPED_INFO(line);
	for (const std::string& line : log.matching("[OgbCapi.Event]"))
		UNSCOPED_INFO(line);
	CHECK(emptied);
	CHECK(reseated);
	CHECK(ownMoved);
	CHECK(serverMask == clientMask);
	CHECK((serverMask & (1u << second)) != 0u);
	CHECK(log.count("[OgbCapi.Own] own_sim_id " + std::to_string(first) + " -> " + std::to_string(second)) == 1u);
	CHECK(host.statuses() == std::vector<ogb_status>{ OGB_BAD_STATE, OGB_NOT_CONNECTED, OGB_INVALID_ARGUMENT, OGB_INVALID_ARGUMENT, OGB_OK,
		OGB_OK, OGB_OK });
	CHECK(log.count("[OgbCapi.Command] start_match connected=1") == 2u);
	CHECK(log.count("[OgbCapi.Command] stop_match spawned=1") == 1u);
	CHECK(log.count("[OgbCapi.Command] spawned conn=") == 2u);
	CHECK(log.count("why=stop_match") == 1u);
	CHECK(log.count("[SimHost.Seat] granted") == 0u);

	std::set<std::tuple<uint32_t, uint32_t>> serverDeaths;
	for (const ogb_event& event : host.events())
	{
		CHECK(event.confirmed == OGB_EVENT_CONFIRMED);
		if (event.kind == OGB_EVENT_RINGOUT_DEATH)
			serverDeaths.emplace(event.tick, event.sim_id);
	}
	std::map<std::tuple<uint32_t, uint32_t>, uint32_t> clientConfirmed;
	uint32_t confirmedAfterPrediction = 0u;
	for (const ogb_event& event : player.events())
	{
		if (event.kind != OGB_EVENT_RINGOUT_DEATH)
			continue;
		const std::tuple<uint32_t, uint32_t> key{ event.tick, event.sim_id };
		if (event.confirmed == OGB_EVENT_CONFIRMED)
		{
			++clientConfirmed[key];
			CHECK(serverDeaths.contains(key));
			confirmedAfterPrediction += (event.flags & OGB_EVENT_WAS_PREDICTED) != 0u ? 1u : 0u;
		}
		if (event.confirmed == OGB_EVENT_NEVER_CONFIRMED)
			CHECK_FALSE(serverDeaths.contains(key));
	}
	for (const auto& [key, times] : clientConfirmed)
		CHECK(times == 1u);
	CHECK(clientConfirmed.size() >= 2u);
	CHECK(confirmedAfterPrediction >= 1u);
	CHECK(log.count("OG_CHECK") == 0u);
}

TEST_CASE("OgbCapi.ACommandIsRefusedOffTheAuthorityBeforeItsStartAndWhileTheDeskSeatsPrimaries", "[ogb]")
{
	ogb_command start = commandOf(OGB_COMMAND_START_MATCH);
	CHECK(ogb_command_init(nullptr, OGB_COMMAND_START_MATCH) == OGB_INVALID_ARGUMENT);
	CHECK(start.struct_size == sizeof(ogb_command));
	CHECK(start.abi_version == OGB_ABI_VERSION);

	ogb_peer_config seating = authorityConfig();
	ogb_peer* peer = nullptr;
	REQUIRE(ogb_peer_create(&seating, &peer) == OGB_OK);
	CHECK(ogb_peer_command(peer, nullptr) == OGB_INVALID_ARGUMENT);
	CHECK(ogb_peer_command(peer, &start) == OGB_BAD_STATE);
	REQUIRE(ogb_peer_open(peer) == OGB_OK);
	REQUIRE(ogb_peer_start_session(peer) == OGB_OK);
	CHECK(ogb_peer_command(peer, &start) == OGB_BAD_STATE);
	ogb_command small = start;
	small.struct_size = 8u;
	CHECK(ogb_peer_command(peer, &small) != OGB_OK);
	uint32_t count = 7u;
	CHECK(ogb_peer_poll_events(peer, nullptr, sizeof(ogb_event), 0u, &count) == OGB_OK);
	CHECK(count == 0u);
	ogb_event event{};
	CHECK(ogb_peer_poll_events(peer, &event, sizeof(ogb_event) - 8u, 1u, &count) == OGB_BAD_SIZE);
	CHECK(ogb_peer_poll_events(peer, nullptr, sizeof(ogb_event), 1u, &count) == OGB_INVALID_ARGUMENT);
	CHECK(ogb_peer_poll_events(peer, &event, sizeof(ogb_event), 1u, nullptr) == OGB_INVALID_ARGUMENT);
	CHECK(ogb_peer_connections(peer, nullptr, 0u, &count) == OGB_OK);
	CHECK(count == 0u);
	CHECK(ogb_peer_destroy(peer) == OGB_OK);

	const ogb_peer_config client = clientConfig(7777u);
	REQUIRE(ogb_peer_create(&client, &peer) == OGB_OK);
	CHECK(ogb_peer_command(peer, &start) == OGB_WRONG_ROLE);
	CHECK(ogb_peer_connections(peer, nullptr, 0u, &count) == OGB_WRONG_ROLE);
	CHECK(ogb_peer_destroy(peer) == OGB_OK);
}

TEST_CASE("OgbEvents.AStalledClientsPredictionTheServerNeverHadIsFlaggedByTheStreamAndADespawnFreesTheSeat", "[ogb]")
{
	LogCapture log;
	EventProbe host;
	EventProbe player;
	ogb_peer_config serverConfig = deathWorld(authorityConfig());
	serverConfig.max_players = 1u;
	PeerThread server(serverConfig, [&host](ogb_peer* peer) { host.onFrame(peer); });
	REQUIRE(server.waitOpened(kJoinSeconds));
	ogb_peer_config playerConfig = deathWorld(clientConfig(server.boundPort()));
	playerConfig.max_players = 1u;
	PeerThread client(playerConfig, [&player](ogb_peer* peer) { player.onFrame(peer); });
	REQUIRE(waitUntil([&] { return host.connectionCount() == 1u; }, kJoinSeconds));
	host.command(OGB_COMMAND_SPAWN, true);
	REQUIRE(host.settled(1u, kJoinSeconds));
	REQUIRE(client.waitStarted(kJoinSeconds * 3.0));
	const uint32_t own = client.ownSimId();
	REQUIRE(own != 0u);

	const auto newestPredictedRespawn = [&]
	{
		std::optional<uint32_t> newest;
		for (const ogb_event& event : player.events())
		{
			if (event.kind == OGB_EVENT_RESPAWN && event.confirmed == OGB_EVENT_PREDICTED && event.sim_id == own)
				newest = std::max(newest.value_or(0u), event.tick);
		}
		return newest;
	};
	const auto flaggedDeathAfter = [&](uint32_t tick)
	{
		uint32_t found = 0u;
		for (const ogb_event& event : player.events())
		{
			found += event.kind == OGB_EVENT_RINGOUT_DEATH && event.confirmed == OGB_EVENT_NEVER_CONFIRMED && event.sim_id == own
					&& event.tick > tick
				? 1u
				: 0u;
		}
		return found;
	};
	std::vector<uint32_t> stalledFrom;
	bool flaggedAfterStall = false;
	bool registeredWhileFlagged = false;
	for (int attempt = 0; attempt < kStallAttempts && !flaggedAfterStall; ++attempt)
	{
		const std::optional<uint32_t> before = newestPredictedRespawn();
		if (!waitUntil([&] { return newestPredictedRespawn() != before; }, kDeathSeconds))
			break;
		const uint32_t respawnTick = newestPredictedRespawn().value_or(0u);
		player.run([](ogb_peer*)
		{
			std::this_thread::sleep_for(std::chrono::duration<double>(kStallSeconds));
			return OGB_OK;
		});
		stalledFrom.push_back(respawnTick);
		flaggedAfterStall = waitUntil([&] { return flaggedDeathAfter(respawnTick) > 0u; }, kStallSeconds + 5.0);
		registeredWhileFlagged = (client.registeredMask() & (1u << own)) != 0u && (server.registeredMask() & (1u << own)) != 0u;
	}
	const std::size_t resyncs = log.count("[TimeResync.Wipe]");

	const std::size_t sent = host.statusCount();
	host.command(OGB_COMMAND_DESPAWN, true);
	REQUIRE(host.settled(sent + 1u, kJoinSeconds));
	const bool gone = waitUntil([&] { return server.registeredMask() == 0u && (client.registeredMask() & (1u << own)) == 0u; },
		kJoinSeconds);
	host.command(OGB_COMMAND_SPAWN, true);
	REQUIRE(host.settled(sent + 2u, kJoinSeconds));
	const bool back = waitUntil([&]
	{
		const uint32_t again = client.ownSimId();
		return again != 0u && (client.registeredMask() & (1u << again)) != 0u && (server.registeredMask() & (1u << again)) != 0u;
	}, kJoinSeconds * 3.0);
	std::this_thread::sleep_for(std::chrono::milliseconds(300));
	client.join();
	server.join();
	for (const std::string& line : log.matching("[OgbCapi.Command]"))
		UNSCOPED_INFO(line);
	for (const std::string& line : log.matching("[TimeResync.Wipe]"))
		UNSCOPED_INFO(line);
	for (const std::string& line : log.matching("[OgbCapi.Event]"))
		UNSCOPED_INFO(line);
	INFO("stalls " << stalledFrom.size() << " resyncs " << resyncs);

	CHECK(!stalledFrom.empty());
	CHECK(resyncs >= 1u);
	CHECK(flaggedAfterStall);
	CHECK(registeredWhileFlagged);
	std::set<std::tuple<uint32_t, uint32_t, uint32_t>> serverKeys;
	for (const ogb_event& event : host.events())
	{
		CHECK(event.confirmed == OGB_EVENT_CONFIRMED);
		serverKeys.emplace(event.kind, event.tick, event.sim_id);
	}
	std::map<std::tuple<uint32_t, uint32_t, uint32_t, uint32_t>, uint32_t> records;
	for (const ogb_event& event : player.events())
	{
		const std::tuple<uint32_t, uint32_t, uint32_t> key{ event.kind, event.tick, event.sim_id };
		++records[{ event.kind, event.tick, event.sim_id, event.confirmed }];
		if (event.confirmed == OGB_EVENT_CONFIRMED)
			CHECK(serverKeys.contains(key));
		if (event.confirmed != OGB_EVENT_NEVER_CONFIRMED)
			continue;
		CHECK(event.flags == OGB_EVENT_WAS_PREDICTED);
		if (!serverKeys.contains(key))
			continue;
		INFO("never confirmed though the server had it: kind " << event.kind << " tick " << event.tick);
		CHECK(std::any_of(stalledFrom.begin(), stalledFrom.end(),
			[&](uint32_t from) { return event.tick >= from && event.tick <= from + kStallWindowTicks; }));
	}
	for (const auto& [key, times] : records)
		CHECK(times == 1u);
	CHECK(log.count("[Warning][OgbCapi.Event]") == 0u);

	const std::vector<ogb_status> statuses = host.statuses();
	REQUIRE(statuses.size() == sent + 2u);
	CHECK(statuses[0] == OGB_OK);
	CHECK(statuses[sent] == OGB_OK);
	CHECK(statuses[sent + 1u] == OGB_OK);
	CHECK(gone);
	CHECK(back);
	CHECK(log.count("[OgbCapi.Command] despawned conn=") >= 1u);
	CHECK(log.count(" id=" + std::to_string(own) + " why=despawn") == 1u);
	CHECK(log.count("[OgbCapi.Command] spawned conn=") == 2u);
	CHECK(log.count("refused: no seat is free") == 0u);
	CHECK(log.count("OG_CHECK") == 0u);
}
