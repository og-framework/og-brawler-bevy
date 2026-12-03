// SPDX-License-Identifier: BUSL-1.1
// docs/OgbPresent-rationale.md

#include <catch_amalgamated.hpp>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <thread>
#include <vector>

#include "../OgbPresent.h"
#include "OgbCapiTestKit.h"
#include "og_brawler.h"

#define WITH_LOW_LEVEL_TESTS 1
#include "../../../extern/og-brawler-tests/Source/OGBrawlerTests/PresentationDrawListTest.cpp"
#undef WITH_LOW_LEVEL_TESTS

namespace ogbPresentTest
{
thread_local bool tCounting = false;
std::atomic<std::uint64_t> gCountedNews{ 0u };

class NewCounter
{
public:
	NewCounter()
		: m_before(gCountedNews.load())
	{
		tCounting = true;
	}
	~NewCounter() { tCounting = false; }
	NewCounter(const NewCounter&) = delete;
	NewCounter& operator=(const NewCounter&) = delete;

	std::uint64_t count() const { return gCountedNews.load() - m_before; }

private:
	std::uint64_t m_before;
};
} // namespace ogbPresentTest

void* operator new(std::size_t size)
{
	if (ogbPresentTest::tCounting)
		ogbPresentTest::gCountedNews.fetch_add(1u);
	if (void* const memory = std::malloc(size == 0u ? 1u : size))
		return memory;
	throw std::bad_alloc();
}

void* operator new[](std::size_t size)
{
	return ::operator new(size);
}

void operator delete(void* memory) noexcept
{
	std::free(memory);
}

void operator delete[](void* memory) noexcept
{
	std::free(memory);
}

void operator delete(void* memory, std::size_t) noexcept
{
	std::free(memory);
}

void operator delete[](void* memory, std::size_t) noexcept
{
	std::free(memory);
}

namespace
{
using namespace ogbCapiTest;
using presentationDrawListTest::DrawListCountingAllocator;
using presentationDrawListTest::DrawListAllocations;

using CountingPeerViz = ogbPresent::BasicPeerViz<DrawListCountingAllocator<std::byte>>;

constexpr double kJoinSeconds = 20.0;

std::uint32_t packRgba(const std::uint8_t (&rgba)[4])
{
	return static_cast<std::uint32_t>(rgba[0]) | (static_cast<std::uint32_t>(rgba[1]) << 8u)
		| (static_cast<std::uint32_t>(rgba[2]) << 16u) | (static_cast<std::uint32_t>(rgba[3]) << 24u);
}

void mixFloats(presentationDrawListTest::FnvHash& hash, const float* values, int count)
{
	for (int index = 0; index < count; ++index)
		hash.mixFloat(values[index]);
}

std::uint64_t hashOfView(const ogb_present& view)
{
	presentationDrawListTest::FnvHash hash;
	hash.mix(view.command_count);
	for (std::uint32_t index = 0u; index < view.command_count; ++index)
	{
		hash.mix(view.commands[index].op);
		hash.mix(view.commands[index].owner);
		hash.mix(view.commands[index].index);
	}
	hash.mix(view.vertex_count);
	for (std::uint32_t index = 0u; index < view.vertex_count; ++index)
	{
		mixFloats(hash, view.vertices[index].position, 3);
		hash.mix(packRgba(view.vertices[index].rgba));
	}
	hash.mix(view.index_count);
	for (std::uint32_t index = 0u; index < view.index_count; ++index)
		hash.mix(view.indices[index]);
	hash.mix(view.line_count);
	for (std::uint32_t index = 0u; index < view.line_count; ++index)
	{
		const ogb_viz_line& line = view.lines[index];
		mixFloats(hash, line.start, 3);
		mixFloats(hash, line.end, 3);
		hash.mixFloat(line.thickness);
		hash.mix(line.color_id);
		hash.mix(packRgba(line.rgba));
	}
	hash.mix(view.arc_count);
	for (std::uint32_t index = 0u; index < view.arc_count; ++index)
	{
		const ogb_viz_arc& arc = view.arcs[index];
		mixFloats(hash, arc.center, 3);
		mixFloats(hash, arc.direction, 3);
		hash.mixFloat(arc.radius);
		hash.mixFloat(arc.half_angle);
		hash.mixFloat(arc.thickness);
		hash.mix(arc.color_id);
		hash.mix(packRgba(arc.rgba));
		hash.mix(arc.first_line);
		hash.mix(arc.line_count);
	}
	hash.mix(view.batch_count);
	for (std::uint32_t index = 0u; index < view.batch_count; ++index)
	{
		const ogb_viz_batch& batch = view.batches[index];
		hash.mix(batch.first_vertex);
		hash.mix(batch.vertex_count);
		hash.mix(batch.first_index);
		hash.mix(batch.index_count);
		hash.mix(batch.color_id);
		hash.mix(packRgba(batch.rgba));
	}
	hash.mix(view.sphere_count);
	for (std::uint32_t index = 0u; index < view.sphere_count; ++index)
	{
		const ogb_viz_sphere& sphere = view.spheres[index];
		mixFloats(hash, sphere.center, 3);
		hash.mixFloat(sphere.radius);
		hash.mix(sphere.color_id);
		hash.mixFloat(sphere.lifetime);
		hash.mix(packRgba(sphere.rgba));
	}
	hash.mix(view.point_count);
	for (std::uint32_t index = 0u; index < view.point_count; ++index)
		mixFloats(hash, view.points[index].position, 3);
	hash.mix(view.box_count);
	for (std::uint32_t index = 0u; index < view.box_count; ++index)
	{
		const ogb_viz_box& box = view.boxes[index];
		mixFloats(hash, box.position, 3);
		mixFloats(hash, box.rotation, 9);
		mixFloats(hash, box.extents, 3);
		hash.mix(box.color_id);
		hash.mix(packRgba(box.rgba));
	}
	return hash.value;
}

std::uint64_t hashOfTimed(const ogb_present& view)
{
	presentationDrawListTest::FnvHash hash;
	hash.mix(view.timed_sphere_count);
	for (std::uint32_t index = 0u; index < view.timed_sphere_count; ++index)
	{
		const ogb_viz_timed_sphere& sphere = view.timed_spheres[index];
		mixFloats(hash, sphere.center, 3);
		hash.mixFloat(sphere.radius);
		hash.mix(sphere.color_id);
		hash.mix(packRgba(sphere.rgba));
		hash.mix(sphere.owner);
		hash.mixFloat(sphere.remaining_seconds);
	}
	return hash.value;
}

template <typename PeerVizT>
std::uint64_t hashOfTimedList(const PeerVizT& viz)
{
	presentationDrawListTest::FnvHash hash;
	hash.mix(static_cast<std::uint32_t>(viz.timed().spheres().size()));
	for (const vizDrawList::TimedSphere& sphere : viz.timed().spheres())
	{
		hash.mixVec(sphere.center);
		hash.mixFloat(sphere.radius);
		hash.mix(sphere.colorId);
		hash.mix(presentationDrawListTest::packColor(sphere.color));
		hash.mix(sphere.owner);
		hash.mixFloat(sphere.remainingSeconds);
	}
	return hash.value;
}

ogb_present presentInit()
{
	ogb_present present{};
	present.struct_size = sizeof(ogb_present);
	present.abi_version = OGB_ABI_VERSION;
	present.element_size = sizeof(ogb_pose_frame);
	return present;
}

template <typename PeerVizT>
ogb_present viewOf(const PeerVizT& viz)
{
	ogb_present present = presentInit();
	viz.writeView(present);
	return present;
}

const std::vector<std::vector<float>> kSpawnPoints{ { 3.f, 2.f, -3.f }, { -3.f, 2.f, 3.f }, { 6.f, 2.f, 0.f }, { -6.f, 2.f, 0.f } };

ogb_peer_config withFloor(ogb_peer_config config)
{
	setSpawnPoints(config, kSpawnPoints);
	return config;
}

ogb_controls controlsInit()
{
	ogb_controls controls{};
	controls.struct_size = sizeof(ogb_controls);
	controls.abi_version = OGB_ABI_VERSION;
	controls.flags = OGB_CONTROLS_BOUND;
	return controls;
}

void frameOnce(ogb_peer* peer, double& last)
{
	std::this_thread::sleep_for(std::chrono::duration<double>(kFrameSeconds));
	const double now = nowSeconds();
	ogb_peer_frame(peer, now - last);
	last = now;
}

class StartedClient
{
public:
	StartedClient()
		: m_server(withFloor(authorityConfig()))
	{
		if (!m_server.waitOpened(kJoinSeconds))
			return;
		const ogb_peer_config config = withFloor(clientConfig(m_server.boundPort()));
		if (ogb_peer_create(&config, &m_client) != OGB_OK || ogb_peer_open(m_client) != OGB_OK)
			return;
		double last = nowSeconds();
		const double giveUp = nowSeconds() + kJoinSeconds;
		while (infoOf(m_client).own_sim_id == 0u && nowSeconds() < giveUp)
			frameOnce(m_client, last);
		if (infoOf(m_client).own_sim_id == 0u || ogb_peer_start_session(m_client) != OGB_OK)
			return;
		m_started = true;
	}

	~StartedClient()
	{
		if (m_client != nullptr)
			ogb_peer_destroy(m_client);
		m_server.join();
	}

	StartedClient(const StartedClient&) = delete;
	StartedClient& operator=(const StartedClient&) = delete;

	ogb_peer* peer() const { return m_client; }
	bool ready() const { return m_started; }

private:
	PeerThread m_server;
	ogb_peer*  m_client = nullptr;
	bool       m_started = false;
};

struct RunStats
{
	std::uint32_t framesWithBrawler = 0u;
	std::uint32_t peakVertices = 0u;
	std::uint32_t peakCommands = 0u;
	std::uint32_t idleCommands = 0u;
	std::uint32_t peakLines = 0u;
	std::uint32_t peakBatches = 0u;
	std::uint32_t peakSpheres = 0u;
	std::uint32_t peakTimed = 0u;
	std::uint32_t idleVertices = 0u;
	std::uint32_t mismatches = 0u;
	std::uint32_t bufferMoves = 0u;
	std::uint64_t lastVizFrame = 0u;
	std::uint32_t vizFrameSkips = 0u;
};
} // namespace

TEST_CASE("OgbPresent.TheAbiViewsHashToOgBrawlerTestsRecordedDrawListHashes", "[ogb]")
{
	using namespace presentationDrawListTest;
	const std::vector<Scenario> scenarios = allScenarios();
	REQUIRE(scenarios.size() == std::size(kRecordedListHashes));
	std::size_t matched = 0u;
	for (const Scenario& scenario : scenarios)
	{
		INFO(scenario.name);
		ogbPresent::PeerViz viz;
		DrawListSession session = sessionFor(scenario);
		brawlerPresentation::BrawlerVizStates states = freshVizStates();
		const DrawListLocalInput* local = scenario.hasInputCollection ? &scenario.local : nullptr;
		viz.begin();
		viz.visualize(session, kOwnKey, local, shippedStaticData(), states, scenario.options, presentationDrawListTest::kFrameSeconds);
		viz.end(presentationDrawListTest::kFrameSeconds);
		const ogb_present view = viewOf(viz);
		const RecordedListHash* recorded = nullptr;
		for (const RecordedListHash& row : kRecordedListHashes)
			recorded = scenario.name == row.name ? &row : recorded;
		REQUIRE(recorded != nullptr);
		CHECK(view.command_count == recorded->commands);
		CHECK(hashOfView(view) == recorded->hash);
		CHECK(hashOfList(viz.list()) == recorded->hash);
		CHECK(view.overflow_count == 0u);
		CHECK(view.viz_brawler_count == 1u);
		matched += hashOfView(view) == recorded->hash ? 1u : 0u;
	}
	std::printf("[OgbPresent.golden] scenarios=%zu matched=%zu first=%s last=%s\n", scenarios.size(), matched,
		kRecordedListHashes[0].name, kRecordedListHashes[std::size(kRecordedListHashes) - 1u].name);
	CHECK(matched == scenarios.size());
}

TEST_CASE("OgbPresent.TheDrawListAndTheAbiBuffersAllocateNothingAfterConstruction", "[ogb]")
{
	using namespace presentationDrawListTest;
	constexpr int kFrames = 120;
	std::vector<Crowd> crowds(kFrames);
	for (int frame = 0; frame < kFrames; ++frame)
		setCrowdFrame(crowds[static_cast<std::size_t>(frame)], frame);
	std::vector<brawlerPresentation::BrawlerVizStates> states;
	for (unsigned int key = 1u; key <= kCrowdSize; ++key)
		states.push_back(freshVizStates());

	DrawListAllocations::count = 0u;
	CountingPeerViz viz;
	const std::uint64_t construction = DrawListAllocations::count;
	REQUIRE(construction > 0u);
	{
		const ogbPresentTest::NewCounter control;
		std::vector<int> probe(16, 1);
		REQUIRE(control.count() >= 1u);
	}

	std::uint64_t ownAfterConstruction = 0u;
	std::uint64_t allAfterWarmUp = 0u;
	std::uint32_t peakVertices = 0u;
	std::uint32_t peakTimed = 0u;
	std::uint32_t timedFrames = 0u;
	std::uint32_t freshTimed = 0u;
	std::uint32_t freshAtFullLifetime = 0u;
	for (int frame = 0; frame < kFrames; ++frame)
	{
		Crowd& crowd = crowds[static_cast<std::size_t>(frame)];
		const std::uint64_t ownBefore = DrawListAllocations::count;
		std::uint64_t all = 0u;
		{
			const ogbPresentTest::NewCounter counter;
			viz.begin();
			for (unsigned int key = 1u; key <= kCrowdSize; ++key)
				viz.visualize(crowd.session, key, &crowd.locals[key - 1u], shippedStaticData(), states[key - 1u], crowd.options,
					presentationDrawListTest::kFrameSeconds);
			viz.end(presentationDrawListTest::kFrameSeconds);
			all = counter.count();
		}
		const ogb_present view = viewOf(viz);
		peakVertices = std::max(peakVertices, view.vertex_count);
		peakTimed = std::max(peakTimed, view.timed_sphere_count);
		timedFrames += view.timed_sphere_count > 0u ? 1u : 0u;
		for (std::uint32_t index = 0u; index < view.sphere_count; ++index)
		{
			const ogb_viz_sphere& drawn = view.spheres[index];
			if (drawn.lifetime <= 0.f)
				continue;
			++freshTimed;
			for (std::uint32_t timed = 0u; timed < view.timed_sphere_count; ++timed)
			{
				const ogb_viz_timed_sphere& kept = view.timed_spheres[timed];
				if (std::memcmp(kept.center, drawn.center, sizeof(drawn.center)) == 0 && kept.radius == drawn.radius
					&& kept.remaining_seconds >= drawn.lifetime)
				{
					++freshAtFullLifetime;
					break;
				}
			}
		}
		CHECK(view.overflow_count == 0u);
		CHECK(hashOfView(view) == hashOfList(viz.list()));
		CHECK(hashOfTimed(view) == hashOfTimedList(viz));
		ownAfterConstruction += DrawListAllocations::count - ownBefore;
		if (frame >= 1)
			allAfterWarmUp += all;
	}
	std::printf("[OgbPresent.allocations] frames=%d brawlers=%u construction=%llu drawListAndAbiAfterConstruction=%llu "
				"globalNewAfterWarmUp=%llu (visualization side; the draw list and ABI buffers use the counting allocator, not "
				"operator new) perFrame=%.1f peakVertices=%u peakTimed=%u timedFrames=%u freshTimed=%u freshAtFullLifetime=%u overflowTotal=%llu\n",
		kFrames, kCrowdSize, static_cast<unsigned long long>(construction), static_cast<unsigned long long>(ownAfterConstruction),
		static_cast<unsigned long long>(allAfterWarmUp), static_cast<double>(allAfterWarmUp) / static_cast<double>(kFrames - 1),
		peakVertices, peakTimed, timedFrames, freshTimed, freshAtFullLifetime, static_cast<unsigned long long>(viz.overflowTotal()));
	CHECK(ownAfterConstruction == 0u);
	CHECK(viz.overflowTotal() == 0u);
	CHECK(peakVertices > 0u);
	CHECK(timedFrames > 0u);
	CHECK(freshTimed > 0u);
	CHECK(freshAtFullLifetime == freshTimed);
}

TEST_CASE("OgbPresent.AListTooSmallForTheCrowdCountsEveryRefusedCommand", "[ogb]")
{
	using namespace presentationDrawListTest;
	constexpr int kFrames = 40;
	std::vector<brawlerPresentation::BrawlerVizStates> states;
	for (unsigned int key = 1u; key <= kCrowdSize; ++key)
		states.push_back(freshVizStates());
	ogbPresent::PeerViz viz(vizDrawList::kPerBrawlerCapacity);
	std::uint64_t summed = 0u;
	std::uint32_t framesOver = 0u;
	for (int frame = 0; frame < kFrames; ++frame)
	{
		Crowd crowd;
		setCrowdFrame(crowd, frame);
		viz.begin();
		for (unsigned int key = 1u; key <= kCrowdSize; ++key)
			viz.visualize(crowd.session, key, &crowd.locals[key - 1u], shippedStaticData(), states[key - 1u], crowd.options,
				presentationDrawListTest::kFrameSeconds);
		viz.end(presentationDrawListTest::kFrameSeconds);
		const ogb_present view = viewOf(viz);
		CHECK(view.overflow_count >= viz.list().overflowCount());
		CHECK(view.command_count <= vizDrawList::kPerBrawlerCapacity.commands);
		CHECK(view.vertex_count <= vizDrawList::kPerBrawlerCapacity.vertices);
		summed += view.overflow_count;
		framesOver += view.overflow_count > 0u ? 1u : 0u;
		CHECK(view.overflow_total == summed);
	}
	std::printf("[OgbPresent.overflow] frames=%d framesOver=%u overflowTotal=%llu\n", kFrames, framesOver,
		static_cast<unsigned long long>(summed));
	CHECK(framesOver == static_cast<std::uint32_t>(kFrames));
	CHECK(viz.overflowTotal() == summed);
}

TEST_CASE("OgbPresent.PresentBeforeTheFirstFrameGivesEmptyViewsAndTheTaskSixteenSizeKeepsItsTail", "[ogb]")
{
	ogb_peer* client = nullptr;
	const ogb_peer_config config = clientConfig(1u);
	REQUIRE(ogb_peer_create(&config, &client) == OGB_OK);
	std::vector<unsigned char> bytes(sizeof(ogb_present), 0xABu);
	ogb_present header = presentInit();
	std::memcpy(bytes.data(), &header, sizeof(ogb_present));
	ogb_present* const full = reinterpret_cast<ogb_present*>(bytes.data());
	full->commands = reinterpret_cast<const ogb_viz_command*>(bytes.data());
	full->vertex_count = 77u;
	full->overflow_total = 5u;
	CHECK(ogb_peer_present(client, full) == OGB_OK);
	CHECK(full->pose_count == 0u);
	CHECK(full->commands == nullptr);
	CHECK(full->vertices == nullptr);
	CHECK(full->timed_spheres == nullptr);
	CHECK(full->vertex_count == 0u);
	CHECK(full->command_count == 0u);
	CHECK(full->overflow_total == 0u);
	CHECK(full->viz_frame == 0u);

	std::vector<unsigned char> small(sizeof(ogb_present), 0xCDu);
	ogb_present smallHeader = presentInit();
	smallHeader.struct_size = 24u;
	std::memcpy(small.data(), &smallHeader, 24u);
	CHECK(ogb_peer_present(client, reinterpret_cast<ogb_present*>(small.data())) == OGB_OK);
	std::size_t untouched = 0u;
	for (std::size_t offset = 24u; offset < small.size(); ++offset)
		untouched += small[offset] == 0xCDu ? 1u : 0u;
	CHECK(untouched == sizeof(ogb_present) - 24u);
	CHECK(ogb_peer_destroy(client) == OGB_OK);
}

TEST_CASE("OgbPresent.AStartedClientDrawsItsBrawlersAttackGuardAndProjectileIntoStableBuffers", "[ogb]")
{
	LogCapture log;
	StartedClient client;
	REQUIRE(client.ready());
	ogb_peer* const peer = client.peer();
	const std::uint32_t own = infoOf(peer).own_sim_id;
	double last = nowSeconds();

	RunStats stats;
	std::vector<ogbPresent::PeerViz::BufferIdentity> buffers;
	std::uint32_t attackSequenceSeen = 0u;
	std::uint32_t frozenFrames = 0u;
	std::uint32_t hadoukenFrames = 0u;
	const auto step = [&](const ogb_controls& controls)
	{
		REQUIRE(ogb_peer_set_controls(peer, 0u, &controls) == OGB_OK);
		frameOnce(peer, last);
		ogb_present view = presentInit();
		REQUIRE(ogb_peer_present(peer, &view) == OGB_OK);
		if (stats.lastVizFrame != 0u && view.viz_frame != stats.lastVizFrame + 1u)
			++stats.vizFrameSkips;
		stats.lastVizFrame = view.viz_frame;
		const ogbPresent::PeerViz* const viz = ogbPresent::peerVizOf(peer);
		if (viz == nullptr)
			return view;
		if (hashOfView(view) != presentationDrawListTest::hashOfList(viz->list()) || hashOfTimed(view) != hashOfTimedList(*viz))
			++stats.mismatches;
		if (view.viz_brawler_count == 0u)
			return view;
		++stats.framesWithBrawler;
		if (buffers.empty())
			buffers = viz->abiBuffers();
		else if (viz->abiBuffers() != buffers)
			++stats.bufferMoves;
		stats.peakVertices = std::max(stats.peakVertices, view.vertex_count);
		stats.peakCommands = std::max(stats.peakCommands, view.command_count);
		stats.peakLines = std::max(stats.peakLines, view.line_count);
		stats.peakBatches = std::max(stats.peakBatches, view.batch_count);
		stats.peakSpheres = std::max(stats.peakSpheres, view.sphere_count);
		stats.peakTimed = std::max(stats.peakTimed, view.timed_sphere_count);
		for (std::uint32_t index = 0u; index < view.pose_count; ++index)
		{
			if (view.poses[index].sim_id != own)
				continue;
			if (view.poses[index].active_attack_sequence != 0xFFFFFFFFu)
				++attackSequenceSeen;
			if ((view.poses[index].flags & OGB_POSE_FRAME_FROZEN) != 0u)
				++frozenFrames;
		}
		return view;
	};
	const auto hold = [&](const ogb_controls& controls, double seconds)
	{
		const double end = nowSeconds() + seconds;
		while (nowSeconds() < end)
			step(controls);
	};

	ogb_controls idle = controlsInit();
	const double giveUp = nowSeconds() + kJoinSeconds;
	while (stats.framesWithBrawler < 30u && nowSeconds() < giveUp)
		step(idle);
	REQUIRE(stats.framesWithBrawler >= 30u);
	hold(idle, 0.5);
	const ogb_present settled = step(idle);
	stats.idleVertices = settled.vertex_count;
	stats.idleCommands = settled.command_count;
	stats.peakCommands = settled.command_count;

	ogb_controls attack = controlsInit();
	attack.flags |= OGB_CONTROLS_LEFT_ATTACK;
	hold(attack, 0.1);
	hold(idle, 0.8);
	ogb_controls guard = controlsInit();
	guard.flags |= OGB_CONTROLS_HOLD_GUARD;
	hold(guard, 0.8);
	hold(idle, 0.5);
	ogb_controls back = controlsInit();
	back.move_keys[1] = -1.f;
	hold(back, 0.2);
	ogb_controls backShoot = back;
	backShoot.flags |= OGB_CONTROLS_RIGHT_ATTACK;
	const std::uint32_t before = stats.framesWithBrawler;
	hold(backShoot, 0.1);
	hold(back, 0.1);
	hold(idle, 1.0);
	hadoukenFrames = stats.framesWithBrawler - before;

	std::printf("[OgbPresent.run] framesWithBrawler=%u idleVertices=%u peakVertices=%u idleCommands=%u peakCommands=%u peakLines=%u peakBatches=%u "
				"peakSpheres=%u peakTimed=%u attackFrames=%u frozenFrames=%u afterShotFrames=%u mismatches=%u bufferMoves=%u "
				"vizFrameSkips=%u vizStates=%zu vizVolumes=%zu\n",
		stats.framesWithBrawler, stats.idleVertices, stats.peakVertices, stats.idleCommands, stats.peakCommands, stats.peakLines, stats.peakBatches, stats.peakSpheres,
		stats.peakTimed, attackSequenceSeen, frozenFrames, hadoukenFrames, stats.mismatches, stats.bufferMoves,
		stats.vizFrameSkips, ogbPresent::vizStateCountOf(peer), ogbPresent::vizVolumeCountOf(peer));
	const ogb_present closing = step(idle);
	CHECK(closing.overflow_total == 0u);
	CHECK(stats.mismatches == 0u);
	CHECK(stats.bufferMoves == 0u);
	CHECK(stats.vizFrameSkips == 0u);
	CHECK(ogbPresent::vizStateCountOf(peer) == 1u);
	CHECK(ogbPresent::vizVolumeCountOf(peer) == 1u);
	const ogbPresent::VizInputCounts inputs = ogbPresent::vizInputCountsOf(peer);
	CHECK(inputs.driven >= stats.framesWithBrawler);
	CHECK(inputs.scripted == 0u);
	CHECK(inputs.none == 0u);
	CHECK(stats.idleVertices > 0u);
	CHECK(stats.peakCommands > stats.idleCommands);
	CHECK(stats.peakLines > 0u);
	CHECK(attackSequenceSeen > 0u);
	CHECK(frozenFrames > 0u);
}

TEST_CASE("OgbPresent.AScriptedClientVisualizesItsBrawlerWithItsScriptedInput", "[ogb]")
{
	StartedClient client;
	REQUIRE(client.ready());
	ogb_peer* const peer = client.peer();
	ogb_scripted_input input{};
	input.struct_size = sizeof(ogb_scripted_input);
	input.abi_version = OGB_ABI_VERSION;
	input.aim_direction[0] = 1.f;
	double last = nowSeconds();
	const double giveUp = nowSeconds() + kJoinSeconds;
	std::uint32_t drawn = 0u;
	while (drawn < 30u && nowSeconds() < giveUp)
	{
		REQUIRE(ogb_peer_set_scripted_input(peer, 0u, &input) == OGB_OK);
		frameOnce(peer, last);
		ogb_present view = presentInit();
		REQUIRE(ogb_peer_present(peer, &view) == OGB_OK);
		drawn += view.viz_brawler_count > 0u ? 1u : 0u;
	}
	const ogbPresent::VizInputCounts inputs = ogbPresent::vizInputCountsOf(peer);
	std::printf("[OgbPresent.scripted] drawn=%u driven=%llu scripted=%llu none=%llu\n", drawn,
		static_cast<unsigned long long>(inputs.driven), static_cast<unsigned long long>(inputs.scripted),
		static_cast<unsigned long long>(inputs.none));
	CHECK(drawn >= 30u);
	CHECK(inputs.scripted >= drawn);
	CHECK(inputs.driven == 0u);
}

TEST_CASE("OgbPresent.AnAuthorityDrawsNothing", "[ogb]")
{
	static std::atomic<std::uint32_t> drawn{ 0u };
	static std::atomic<std::uint32_t> presented{ 0u };
	drawn.store(0u);
	presented.store(0u);
	PeerThread server(withFloor(authorityConfig()), [](ogb_peer* peer)
	{
		ogb_present view = presentInit();
		if (ogb_peer_present(peer, &view) == OGB_OK)
			presented.fetch_add(1u);
		if (view.viz_frame != 0u || view.command_count != 0u || ogbPresent::peerVizOf(peer) != nullptr)
			drawn.fetch_add(1u);
	});
	REQUIRE(server.waitStarted(kJoinSeconds));
	std::this_thread::sleep_for(std::chrono::milliseconds(200));
	server.join();
	CHECK(server.frames() > 0u);
	CHECK(presented.load() > 0u);
	CHECK(drawn.load() == 0u);
	CHECK(server.worstFrameStatus() == OGB_OK);
}
