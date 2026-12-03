#pragma once
// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCapi-rationale.md

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "og_brawler.h"

namespace ogbCapiTest
{
class LogCapture
{
public:
	LogCapture() { ogb_set_log_sink(&LogCapture::sink, this); }
	~LogCapture() { ogb_set_log_sink(nullptr, nullptr); }
	LogCapture(const LogCapture&) = delete;
	LogCapture& operator=(const LogCapture&) = delete;

	std::uint32_t count(const std::string& text) const
	{
		const std::lock_guard<std::mutex> lock(m_mutex);
		std::uint32_t found = 0u;
		for (const std::string& line : m_lines)
			found += line.find(text) != std::string::npos ? 1u : 0u;
		return found;
	}

	std::vector<std::string> matching(const std::string& text) const
	{
		const std::lock_guard<std::mutex> lock(m_mutex);
		std::vector<std::string> found;
		for (const std::string& line : m_lines)
		{
			if (line.find(text) != std::string::npos)
				found.push_back(line);
		}
		return found;
	}

	std::size_t size() const
	{
		const std::lock_guard<std::mutex> lock(m_mutex);
		return m_lines.size();
	}

	std::uint32_t levelCount(std::uint32_t level) const
	{
		const std::lock_guard<std::mutex> lock(m_mutex);
		std::uint32_t found = 0u;
		for (const std::uint32_t seen : m_levels)
			found += seen == level ? 1u : 0u;
		return found;
	}

private:
	static void sink(void* ctx, std::uint32_t level, const char* line)
	{
		LogCapture& self = *static_cast<LogCapture*>(ctx);
		const std::lock_guard<std::mutex> lock(self.m_mutex);
		self.m_lines.emplace_back(line);
		self.m_levels.push_back(level);
	}

	mutable std::mutex         m_mutex;
	std::vector<std::string>   m_lines;
	std::vector<std::uint32_t> m_levels;
};

inline ogb_peer_config authorityConfig()
{
	ogb_peer_config config;
	ogb_peer_config_init(&config, OGB_ROLE_AUTHORITY);
	config.bind_port = 0u;
	config.bind_address[0] = 127u;
	config.bind_address[3] = 1u;
	return config;
}

inline ogb_peer_config clientConfig(std::uint16_t serverPort)
{
	ogb_peer_config config;
	ogb_peer_config_init(&config, OGB_ROLE_CLIENT);
	config.server_port = serverPort;
	config.bind_address[0] = 127u;
	config.bind_address[3] = 1u;
	return config;
}

inline void setSpawnPoints(ogb_peer_config& config, const std::vector<std::vector<float>>& points)
{
	config.spawn_point_count = static_cast<std::uint32_t>(points.size());
	for (std::size_t index = 0u; index < points.size(); ++index)
	{
		for (std::size_t axis = 0u; axis < 3u; ++axis)
			config.spawn_points[index][axis] = points[index][axis];
	}
}

inline ogb_peer_info infoOf(ogb_peer* peer)
{
	ogb_peer_info info{};
	info.struct_size = sizeof(ogb_peer_info);
	info.abi_version = OGB_ABI_VERSION;
	ogb_peer_info_get(peer, &info);
	return info;
}

inline ogb_counters countersOf(ogb_peer* peer)
{
	ogb_counters counters{};
	counters.struct_size = sizeof(ogb_counters);
	counters.abi_version = OGB_ABI_VERSION;
	ogb_peer_counters(peer, &counters);
	return counters;
}

inline std::vector<ogb_brawler> brawlersOf(ogb_peer* peer)
{
	std::vector<ogb_brawler> brawlers(OGB_MAX_BRAWLERS);
	std::uint32_t count = 0u;
	ogb_peer_brawlers(peer, brawlers.data(), sizeof(ogb_brawler), static_cast<std::uint32_t>(brawlers.size()), &count);
	brawlers.resize(count < brawlers.size() ? count : brawlers.size());
	return brawlers;
}

inline std::vector<ogb_pose> posesOf(ogb_peer* peer)
{
	std::vector<ogb_pose> poses(OGB_MAX_BRAWLERS);
	std::uint32_t count = 0u;
	ogb_peer_poses(peer, poses.data(), sizeof(ogb_pose), static_cast<std::uint32_t>(poses.size()), &count);
	poses.resize(count < poses.size() ? count : poses.size());
	return poses;
}

inline double nowSeconds()
{
	return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

template <typename PredicateF>
bool waitUntil(PredicateF&& predicate, double seconds)
{
	const double giveUp = nowSeconds() + seconds;
	while (!predicate())
	{
		if (nowSeconds() > giveUp)
			return false;
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
	return true;
}

constexpr double kFrameSeconds = 0.01;

inline ogb_world_manifest terrainManifest(std::uint32_t cells = 32u, float minHeight = -1.f, float maxHeight = 4.f)
{
	ogb_world_manifest manifest;
	ogb_world_manifest_init(&manifest);
	manifest.cells_per_chunk = cells;
	manifest.min_height = minHeight;
	manifest.max_height = maxHeight;
	return manifest;
}

inline double triangleWave(double x)
{
	const double fraction = x - std::floor(x);
	return 2.0 * std::fabs(fraction - 0.5);
}

inline float latticeHeight(std::int64_t i, std::int64_t j, std::uint32_t seed)
{
	const double u = (static_cast<double>(i) + 13.0 * static_cast<double>(seed)) / 48.0;
	const double v = (static_cast<double>(j) + 7.0 * static_cast<double>(seed)) / 40.0;
	return static_cast<float>(1.5 * triangleWave(u) + 1.0 * triangleWave(v));
}

class TerrainHost
{
public:
	using HeightFunction = std::function<float(std::int64_t, std::int64_t)>;

	TerrainHost(const ogb_world_manifest& manifest, std::uint32_t seed)
		: m_manifest(manifest)
		, m_height([seed](std::int64_t i, std::int64_t j) { return latticeHeight(i, j, seed); })
	{
	}

	TerrainHost(const ogb_world_manifest& manifest, HeightFunction height) : m_manifest(manifest), m_height(std::move(height)) {}

	ogb_world_offer offerOf(std::int32_t cx, std::int32_t cz, std::vector<float>& heights) const
	{
		const std::uint32_t side = m_manifest.cells_per_chunk + 1u;
		heights.assign(static_cast<std::size_t>(side) * side, 0.f);
		const std::int64_t i0 = static_cast<std::int64_t>(cx) * m_manifest.cells_per_chunk;
		const std::int64_t j0 = static_cast<std::int64_t>(cz) * m_manifest.cells_per_chunk;
		for (std::uint32_t row = 0u; row < side; ++row)
		{
			for (std::uint32_t column = 0u; column < side; ++column)
				heights[static_cast<std::size_t>(row) * side + column] = m_height(i0 + column, j0 + row);
		}
		ogb_world_offer offer{};
		offer.struct_size = sizeof(ogb_world_offer);
		offer.abi_version = OGB_ABI_VERSION;
		offer.cx = cx;
		offer.cz = cz;
		offer.cells = m_manifest.cells_per_chunk;
		offer.height_encoding = OGB_HEIGHTS_F32;
		offer.spacing = m_manifest.spacing;
		offer.sample_count = side * side;
		offer.heights_f32 = heights.data();
		ogb_world_chunk_hash(&offer, &offer.content_hash);
		return offer;
	}

	void serve(ogb_peer* peer)
	{
		std::vector<ogb_world_chunk> chunks(64u);
		ogb_world_wanted wanted{};
		wanted.struct_size = sizeof(ogb_world_wanted);
		wanted.abi_version = OGB_ABI_VERSION;
		wanted.chunks = chunks.data();
		wanted.element_size = sizeof(ogb_world_chunk);
		wanted.capacity = static_cast<std::uint32_t>(chunks.size());
		if (ogb_peer_world_wanted(peer, &wanted) != OGB_OK)
			return;
		std::vector<float> heights;
		for (std::uint32_t index = 0u; index < wanted.count && index < wanted.capacity; ++index)
		{
			const ogb_world_offer offer = offerOf(chunks[index].cx, chunks[index].cz, heights);
			const ogb_status status = ogb_peer_world_offer(peer, &offer);
			const std::lock_guard<std::mutex> lock(m_mutex);
			++m_statuses[status];
		}
	}

	std::uint32_t offered(ogb_status status) const
	{
		const std::lock_guard<std::mutex> lock(m_mutex);
		const auto found = m_statuses.find(status);
		return found == m_statuses.end() ? 0u : found->second;
	}

	float heightAt(double x, double z) const
	{
		const double s = m_manifest.spacing;
		const double gx = (x - m_manifest.lattice_origin_x) / s;
		const double gz = (z - m_manifest.lattice_origin_z) / s;
		const std::int64_t i = static_cast<std::int64_t>(std::floor(gx));
		const std::int64_t j = static_cast<std::int64_t>(std::floor(gz));
		const double fx = gx - static_cast<double>(i);
		const double fz = gz - static_cast<double>(j);
		const double h00 = m_height(i, j);
		const double h10 = m_height(i + 1, j);
		const double h01 = m_height(i, j + 1);
		const double h11 = m_height(i + 1, j + 1);
		const double h = fz >= fx ? h00 + fz * (h01 - h00) + fx * (h11 - h01) : h00 + fz * (h11 - h10) + fx * (h10 - h00);
		return static_cast<float>(h);
	}

private:
	ogb_world_manifest                m_manifest;
	HeightFunction                    m_height;
	mutable std::mutex                m_mutex;
	std::map<ogb_status, std::uint32_t> m_statuses;
};

class PeerThread
{
public:
	using FrameHook = std::function<void(ogb_peer*)>;

	PeerThread(ogb_peer_config config, FrameHook onFrame = {})
		: m_config(config)
		, m_onFrame(std::move(onFrame))
		, m_thread([this] { run(); })
	{
	}

	PeerThread(ogb_peer_config config, const ogb_world_manifest& manifest, TerrainHost& terrain, FrameHook onFrame = {})
		: m_config(config)
		, m_manifest(manifest)
		, m_terrain(&terrain)
		, m_onFrame(std::move(onFrame))
		, m_thread([this] { run(); })
	{
	}

	PeerThread(ogb_peer_config config, const ogb_world_manifest& manifest, TerrainHost& terrain, double pacedFrameSeconds)
		: m_config(config)
		, m_manifest(manifest)
		, m_terrain(&terrain)
		, m_pacedFrameSeconds(pacedFrameSeconds)
		, m_thread([this] { run(); })
	{
	}

	PeerThread(ogb_peer_config config, const ogb_world_manifest& manifest, TerrainHost& terrain, double pacedFrameSeconds,
		FrameHook onFrame)
		: m_config(config)
		, m_manifest(manifest)
		, m_terrain(&terrain)
		, m_pacedFrameSeconds(pacedFrameSeconds)
		, m_onFrame(std::move(onFrame))
		, m_thread([this] { run(); })
	{
	}

	~PeerThread() { join(); }
	PeerThread(const PeerThread&) = delete;
	PeerThread& operator=(const PeerThread&) = delete;

	void requestStop() { m_stop.store(true); }

	void join()
	{
		m_stop.store(true);
		if (m_thread.joinable())
			m_thread.join();
	}

	bool waitOpened(double seconds) { return waitUntil([this] { return m_opened.load() || m_done.load(); }, seconds) && m_opened.load(); }
	bool waitStarted(double seconds) { return waitUntil([this] { return m_started.load() || m_done.load(); }, seconds) && m_started.load(); }

	std::uint16_t boundPort() const { return m_boundPort.load(); }
	bool          started() const { return m_started.load(); }
	std::uint32_t ownSimId() const { return m_ownSimId.load(); }
	std::uint32_t registeredMask() const { return m_registeredMask.load(); }
	std::uint32_t linkState() const { return m_linkState.load(); }
	std::uint32_t disconnectReason() const { return m_disconnectReason.load(); }
	std::uint64_t frames() const { return m_frames.load(); }
	ogb_status    createStatus() const { return m_createStatus.load(); }
	ogb_status    openStatus() const { return m_openStatus.load(); }
	ogb_status    lastStartStatus() const { return m_lastStartStatus.load(); }
	ogb_status    worstFrameStatus() const { return m_worstFrameStatus.load(); }
	ogb_status    stopStatus() const { return m_stopStatus.load(); }
	ogb_status    destroyStatus() const { return m_destroyStatus.load(); }

	bool capture(double seconds)
	{
		const int request = m_captureRequest.load() + 1;
		m_captureRequest.store(request);
		return waitUntil([&] { return m_captured.load() >= request || m_done.load(); }, seconds) && m_captured.load() >= request;
	}

	std::vector<ogb_pose> capturedPoses() const
	{
		const std::lock_guard<std::mutex> lock(m_mutex);
		return m_poses;
	}

	std::vector<ogb_brawler> capturedBrawlers() const
	{
		const std::lock_guard<std::mutex> lock(m_mutex);
		return m_brawlers;
	}

private:
	void run()
	{
		ogb_peer* peer = nullptr;
		m_createStatus.store(m_manifest.has_value() ? ogb_peer_create_world(&m_config, &*m_manifest, &peer)
		                                            : ogb_peer_create(&m_config, &peer));
		if (peer == nullptr)
		{
			m_done.store(true);
			return;
		}
		m_openStatus.store(ogb_peer_open(peer));
		m_boundPort.store(infoOf(peer).bound_port);
		m_opened.store(m_openStatus.load() == OGB_OK);
		double last = nowSeconds();
		while (m_openStatus.load() == OGB_OK && !m_stop.load())
		{
			if (m_terrain != nullptr)
				m_terrain->serve(peer);
			if (!m_started.load())
			{
				const ogb_status start = ogb_peer_start_session(peer);
				m_lastStartStatus.store(start);
				m_started.store(start == OGB_OK);
			}
			if (m_pacedFrameSeconds > 0.0)
			{
				const double deadline = last + m_pacedFrameSeconds;
				while (nowSeconds() < deadline)
					std::this_thread::yield();
			}
			else
			{
				std::this_thread::sleep_for(std::chrono::duration<double>(kFrameSeconds));
			}
			const double now = nowSeconds();
			const ogb_status frame = ogb_peer_frame(peer, now - last);
			last = now;
			if (frame != OGB_OK)
				m_worstFrameStatus.store(frame);
			serviceFrame(peer);
			if (m_onFrame)
				m_onFrame(peer);
		}
		m_stopStatus.store(ogb_peer_stop(peer));
		m_destroyStatus.store(ogb_peer_destroy(peer));
		m_done.store(true);
	}

	void serviceFrame(ogb_peer* peer)
	{
		const ogb_peer_info info = infoOf(peer);
		m_ownSimId.store(info.own_sim_id);
		m_linkState.store(info.link_state);
		m_disconnectReason.store(info.disconnect_reason);
		std::uint32_t mask = 0u;
		const std::vector<ogb_brawler> brawlers = brawlersOf(peer);
		for (const ogb_brawler& brawler : brawlers)
			mask |= brawler.sim_id < 32u ? (1u << brawler.sim_id) : 0u;
		m_registeredMask.store(mask);
		const int request = m_captureRequest.load();
		if (request > m_captured.load())
		{
			const std::lock_guard<std::mutex> lock(m_mutex);
			m_poses = posesOf(peer);
			m_brawlers = brawlers;
			m_captured.store(request);
		}
		++m_frames;
	}

	ogb_peer_config            m_config;
	std::optional<ogb_world_manifest> m_manifest;
	TerrainHost*               m_terrain = nullptr;
	double                     m_pacedFrameSeconds = 0.0;
	FrameHook                  m_onFrame;
	std::atomic<bool>          m_stop{ false };
	std::atomic<bool>          m_opened{ false };
	std::atomic<bool>          m_started{ false };
	std::atomic<bool>          m_done{ false };
	std::atomic<std::uint16_t> m_boundPort{ 0u };
	std::atomic<std::uint32_t> m_ownSimId{ 0u };
	std::atomic<std::uint32_t> m_registeredMask{ 0u };
	std::atomic<std::uint32_t> m_linkState{ OGB_LINK_NONE };
	std::atomic<std::uint32_t> m_disconnectReason{ OGB_DISCONNECT_NONE };
	std::atomic<std::uint64_t> m_frames{ 0u };
	std::atomic<ogb_status>    m_createStatus{ -1 };
	std::atomic<ogb_status>    m_openStatus{ -1 };
	std::atomic<ogb_status>    m_lastStartStatus{ -1 };
	std::atomic<ogb_status>    m_worstFrameStatus{ OGB_OK };
	std::atomic<ogb_status>    m_stopStatus{ -1 };
	std::atomic<ogb_status>    m_destroyStatus{ -1 };
	std::atomic<int>           m_captureRequest{ 0 };
	std::atomic<int>           m_captured{ 0 };
	mutable std::mutex         m_mutex;
	std::vector<ogb_pose>      m_poses;
	std::vector<ogb_brawler>   m_brawlers;
	std::thread                m_thread;
};
} // namespace ogbCapiTest
