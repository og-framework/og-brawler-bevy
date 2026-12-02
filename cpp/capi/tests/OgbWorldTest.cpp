// SPDX-License-Identifier: BUSL-1.1
// docs/OgbWorld-rationale.md

#include <catch_amalgamated.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <set>
#include <string>
#include <vector>

#include "../OgbWorldStream.h"
#include "OgbCapiTestKit.h"
#include "og_brawler.h"

static_assert(offsetof(ogb_world_manifest, provider_identity) == 112u, "ogb_world_manifest::provider_identity starts at byte 112");
static_assert(offsetof(ogb_world_offer, content_hash) == 72u, "ogb_world_offer::content_hash starts at byte 72");
static_assert(offsetof(ogb_world_wanted, count) == 24u, "ogb_world_wanted::count starts at byte 24");

namespace
{
using namespace ogbCapiTest;

std::array<std::uint8_t, 32> identityOf(const ogb_world_manifest& manifest)
{
	std::array<std::uint8_t, 32> identity{};
	REQUIRE(ogb_world_identity(&manifest, identity.data()) == OGB_OK);
	return identity;
}

ogb_world_offer offerOf(std::int32_t cx, std::int32_t cz, std::uint32_t cells, const float* heights)
{
	ogb_world_offer offer{};
	offer.struct_size = sizeof(ogb_world_offer);
	offer.abi_version = OGB_ABI_VERSION;
	offer.cx = cx;
	offer.cz = cz;
	offer.cells = cells;
	offer.height_encoding = OGB_HEIGHTS_F32;
	offer.spacing = 1.f;
	offer.sample_count = (cells + 1u) * (cells + 1u);
	offer.heights_f32 = heights;
	return offer;
}

std::vector<ogb_world_chunk> wantedOf(ogb_peer* peer)
{
	std::vector<ogb_world_chunk> chunks(128u);
	ogb_world_wanted wanted{};
	wanted.struct_size = sizeof(ogb_world_wanted);
	wanted.abi_version = OGB_ABI_VERSION;
	wanted.chunks = chunks.data();
	wanted.element_size = sizeof(ogb_world_chunk);
	wanted.capacity = static_cast<std::uint32_t>(chunks.size());
	REQUIRE(ogb_peer_world_wanted(peer, &wanted) == OGB_OK);
	chunks.resize(wanted.count);
	return chunks;
}

ogbWorld::StreamerSetup unitSetup(std::uint32_t gridK, std::vector<glm::vec3> targets)
{
	ogbWorld::StreamerSetup setup;
	setup.lattice.cells = 16u;
	setup.lattice.minY = -2.f;
	setup.lattice.maxY = 2.f;
	setup.gridK = gridK;
	StaticStreamGuardInputs inputs;
	inputs.velocityWriters.push_back(StaticStreamVelocityBound{ 6.f, 0.f });
	inputs.tickSeconds = 1.0 / 60.0;
	inputs.rollbackWindowTicks = 20u;
	inputs.bodyRadiusMetres = 1.f;
	setup.guard = staticStreamGuard(inputs);
	setup.ringDepthTicks = 22u;
	setup.config = staticStreamConfig(setup.guard, 23.f, 16.f, setup.ringDepthTicks);
	setup.targets = std::move(targets);
	setup.categories = CollisionCategories::single(0u);
	setup.blocking = CollisionCategories{ 1u };
	return setup;
}

ogbWorld::Chunk flatChunk(std::int32_t cx, std::int32_t cz)
{
	ogbWorld::Chunk chunk;
	chunk.cx = cx;
	chunk.cz = cz;
	chunk.heights.assign(17u * 17u, 0.f);
	return chunk;
}

void offerAllWanted(ogbWorld::Streamer& streamer)
{
	for (const StaticStreamBatch& batch : streamer.wanted())
		REQUIRE(streamer.offer(flatChunk(gridBatchX(batch.key), gridBatchZ(batch.key))) == ogbWorld::OfferOutcome::Accepted);
}

std::set<std::pair<int, int>> addedOf(const ogbWorld::FrameReport& report)
{
	std::set<std::pair<int, int>> added;
	for (const ogbWorld::Change& change : report.changes)
	{
		if (change.op == ogbWorld::ChangeOp::Add)
			added.emplace(gridBatchX(change.batch.key), gridBatchZ(change.batch.key));
	}
	return added;
}
} // namespace

TEST_CASE("OgbWorld.TheChunkHashIsOgTerrainsContentHash", "[ogb]")
{
	const float heights[4] = { 0.f, 1.5f, -2.25f, 3.f };
	ogb_world_offer offer = offerOf(-3, 7, 1u, heights);
	std::uint64_t hash = 0u;
	REQUIRE(ogb_world_chunk_hash(&offer, &hash) == OGB_OK);
	CHECK(hash == 0xabd8bb9f59bd2d33ull);

	const std::uint8_t noHoles[4] = { 0u, 0u, 0u, 0u };
	offer.holes = noHoles;
	std::uint64_t allClear = 0u;
	REQUIRE(ogb_world_chunk_hash(&offer, &allClear) == OGB_OK);
	CHECK(allClear == hash);
	const std::uint8_t oneHole[4] = { 0u, 1u, 0u, 0u };
	offer.holes = oneHole;
	std::uint64_t holed = 0u;
	REQUIRE(ogb_world_chunk_hash(&offer, &holed) == OGB_OK);
	CHECK(holed != hash);

	const std::uint16_t raw[4] = { 0u, 3u, 7u, 65535u };
	ogb_world_offer u16 = offerOf(-3, 7, 1u, nullptr);
	u16.height_encoding = OGB_HEIGHTS_U16;
	u16.heights_u16 = raw;
	u16.u16_scale = 0.25;
	u16.u16_offset = -1.0;
	std::uint64_t u16Hash = 0u;
	REQUIRE(ogb_world_chunk_hash(&u16, &u16Hash) == OGB_OK);
	CHECK(u16Hash != hash);
	const ogbWorld::Chunk decoded = ogbWorld::chunkOfOffer(u16, u16Hash);
	CHECK(decoded.heights == std::vector<float>{ -1.f, -0.25f, 0.75f, 16382.75f });

	float flipped[4] = { 0.f, 1.5f, -2.25f, 3.f };
	std::uint32_t bits = 0u;
	std::memcpy(&bits, &flipped[3], 4u);
	bits ^= 1u;
	std::memcpy(&flipped[3], &bits, 4u);
	const ogb_world_offer flippedOffer = offerOf(-3, 7, 1u, flipped);
	std::uint64_t flippedHash = 0u;
	REQUIRE(ogb_world_chunk_hash(&flippedOffer, &flippedHash) == OGB_OK);
	CHECK(flippedHash != hash);
}

TEST_CASE("OgbWorld.ChunkHashRefusesAMalformedOffer", "[ogb]")
{
	const float heights[4] = { 0.f, 1.f, 2.f, 3.f };
	std::uint64_t hash = 0u;
	const ogb_world_offer good = offerOf(0, 0, 1u, heights);
	CHECK(ogb_world_chunk_hash(nullptr, &hash) == OGB_INVALID_ARGUMENT);
	CHECK(ogb_world_chunk_hash(&good, nullptr) == OGB_INVALID_ARGUMENT);
	ogb_world_offer bad = good;
	bad.struct_size = 8u;
	CHECK(ogb_world_chunk_hash(&bad, &hash) == OGB_BAD_SIZE);
	bad = good;
	bad.abi_version = 1u;
	CHECK(ogb_world_chunk_hash(&bad, &hash) == OGB_BAD_VERSION);
	bad = good;
	bad.sample_count = 3u;
	CHECK(ogb_world_chunk_hash(&bad, &hash) == OGB_INVALID_ARGUMENT);
	bad = good;
	bad.cells = 0u;
	CHECK(ogb_world_chunk_hash(&bad, &hash) == OGB_INVALID_ARGUMENT);
	bad = good;
	bad.heights_f32 = nullptr;
	CHECK(ogb_world_chunk_hash(&bad, &hash) == OGB_INVALID_ARGUMENT);
	bad = good;
	bad.height_encoding = 3u;
	CHECK(ogb_world_chunk_hash(&bad, &hash) == OGB_INVALID_ARGUMENT);
	bad = good;
	bad.spacing = 0.f;
	CHECK(ogb_world_chunk_hash(&bad, &hash) == OGB_INVALID_ARGUMENT);
	const float notFinite[4] = { 0.f, std::numeric_limits<float>::infinity(), 2.f, 3.f };
	bad = offerOf(0, 0, 1u, notFinite);
	CHECK(ogb_world_chunk_hash(&bad, &hash) == OGB_INVALID_ARGUMENT);
	const std::uint8_t twoHole[4] = { 0u, 2u, 0u, 0u };
	bad = good;
	bad.holes = twoHole;
	CHECK(ogb_world_chunk_hash(&bad, &hash) == OGB_INVALID_ARGUMENT);
	bad = good;
	bad.u16_scale = 1.0;
	CHECK(ogb_world_chunk_hash(&bad, &hash) == OGB_INVALID_ARGUMENT);
	CHECK(ogb_world_chunk_hash(&good, &hash) == OGB_OK);
}

TEST_CASE("OgbWorld.ManifestValidationRefusesEveryBadField", "[ogb]")
{
	ogb_world_manifest manifest;
	CHECK(ogb_world_manifest_init(nullptr) == OGB_INVALID_ARGUMENT);
	REQUIRE(ogb_world_manifest_init(&manifest) == OGB_OK);
	CHECK(manifest.struct_size == sizeof(ogb_world_manifest));
	CHECK(manifest.cells_per_chunk == 64u);
	CHECK(manifest.grid_k == 8u);
	CHECK(manifest.bodies_per_slot == 1u);
	CHECK(manifest.height_encoding == OGB_HEIGHTS_F32);
	CHECK(manifest.client_lead_ticks == 6u);
	CHECK(manifest.input_delay_ticks == 7u);
	CHECK(manifest.margin_ticks == 4u);
	std::uint8_t identity[32] = {};
	CHECK(ogb_world_identity(&manifest, identity) == OGB_OK);
	CHECK(ogb_world_identity(&manifest, nullptr) == OGB_INVALID_ARGUMENT);
	CHECK(ogb_world_identity(nullptr, identity) == OGB_INVALID_ARGUMENT);

	const auto refuses = [&](const char* what, ogb_status expected, auto&& change)
	{
		ogb_world_manifest bad = manifest;
		change(bad);
		INFO(what);
		CHECK(ogb_world_identity(&bad, identity) == expected);
		const ogb_peer_config config = authorityConfig();
		ogb_peer* peer = reinterpret_cast<ogb_peer*>(0x1);
		CHECK(ogb_peer_create_world(&config, &bad, &peer) == expected);
		CHECK(peer == nullptr);
	};
	refuses("struct_size", OGB_BAD_SIZE, [](ogb_world_manifest& m) { m.struct_size = 8u; });
	refuses("abi_version", OGB_BAD_VERSION, [](ogb_world_manifest& m) { m.abi_version = 1u; });
	refuses("anchor x", OGB_INVALID_ARGUMENT, [](ogb_world_manifest& m) { m.anchor[0] = 64.0; });
	refuses("anchor y", OGB_INVALID_ARGUMENT, [](ogb_world_manifest& m) { m.anchor[1] = 1.0; });
	refuses("origin x", OGB_INVALID_ARGUMENT, [](ogb_world_manifest& m) { m.lattice_origin_x = std::numeric_limits<double>::infinity(); });
	refuses("origin z", OGB_INVALID_ARGUMENT, [](ogb_world_manifest& m) { m.lattice_origin_z = std::numeric_limits<double>::quiet_NaN(); });
	refuses("spacing 0", OGB_INVALID_ARGUMENT, [](ogb_world_manifest& m) { m.spacing = 0.f; });
	refuses("cells 0", OGB_INVALID_ARGUMENT, [](ogb_world_manifest& m) { m.cells_per_chunk = 0u; });
	refuses("cells 4097", OGB_INVALID_ARGUMENT, [](ogb_world_manifest& m) { m.cells_per_chunk = OGB_MAX_TERRAIN_CELLS + 1u; });
	refuses("bounds", OGB_INVALID_ARGUMENT, [](ogb_world_manifest& m) { m.min_height = 2.f; m.max_height = 1.f; });
	refuses("bounds NaN", OGB_INVALID_ARGUMENT, [](ogb_world_manifest& m) { m.max_height = std::numeric_limits<float>::quiet_NaN(); });
	refuses("encoding", OGB_INVALID_ARGUMENT, [](ogb_world_manifest& m) { m.height_encoding = 0u; });
	refuses("f32 with a scale", OGB_INVALID_ARGUMENT, [](ogb_world_manifest& m) { m.u16_scale = 0.5; });
	refuses("u16 without a scale", OGB_INVALID_ARGUMENT, [](ogb_world_manifest& m) { m.height_encoding = OGB_HEIGHTS_U16; });
	refuses("K 0", OGB_INVALID_ARGUMENT, [](ogb_world_manifest& m) { m.grid_k = 0u; });
	refuses("K 17", OGB_INVALID_ARGUMENT, [](ogb_world_manifest& m) { m.grid_k = OGB_MAX_GRID_K + 1u; });
	refuses("bodies 0", OGB_INVALID_ARGUMENT, [](ogb_world_manifest& m) { m.bodies_per_slot = 0u; });
	refuses("bodies 5", OGB_INVALID_ARGUMENT, [](ogb_world_manifest& m) { m.bodies_per_slot = OGB_MAX_BODIES_PER_SLOT + 1u; });
	refuses("kill margin", OGB_INVALID_ARGUMENT, [](ogb_world_manifest& m) { m.kill_plane_margin = -1.f; });
	refuses("lead", OGB_INVALID_ARGUMENT, [](ogb_world_manifest& m) { m.client_lead_ticks = 601u; });
	refuses("input delay", OGB_INVALID_ARGUMENT, [](ogb_world_manifest& m) { m.input_delay_ticks = 601u; });
	refuses("margin", OGB_INVALID_ARGUMENT, [](ogb_world_manifest& m) { m.margin_ticks = 601u; });
	refuses("reserved", OGB_INVALID_ARGUMENT, [](ogb_world_manifest& m) { m.reserved0 = 1u; });

	ogb_world_manifest u16 = manifest;
	u16.height_encoding = OGB_HEIGHTS_U16;
	u16.u16_scale = 0.01;
	CHECK(ogb_world_identity(&u16, identity) == OGB_OK);
	ogb_peer* peer = reinterpret_cast<ogb_peer*>(0x1);
	const ogb_peer_config config = authorityConfig();
	CHECK(ogb_peer_create_world(&config, nullptr, &peer) == OGB_INVALID_ARGUMENT);
	CHECK(peer == nullptr);
	CHECK(ogb_peer_create_world(&config, &manifest, nullptr) == OGB_INVALID_ARGUMENT);
}

TEST_CASE("OgbWorld.TheWorldIdentityTakesEveryWorldFieldAndNotThePolicyTicks", "[ogb]")
{
	const ogb_world_manifest base = terrainManifest();
	const std::array<std::uint8_t, 32> identity = identityOf(base);
	const auto changes = [&](const char* what, bool expected, auto&& change)
	{
		ogb_world_manifest changed = base;
		change(changed);
		INFO(what);
		CHECK((identityOf(changed) != identity) == expected);
	};
	changes("origin x", true, [](ogb_world_manifest& m) { m.lattice_origin_x = 64.0; });
	changes("origin z", true, [](ogb_world_manifest& m) { m.lattice_origin_z = -64.0; });
	changes("spacing", true, [](ogb_world_manifest& m) { m.spacing = 0.5f; });
	changes("cells", true, [](ogb_world_manifest& m) { m.cells_per_chunk = 33u; });
	changes("min height", true, [](ogb_world_manifest& m) { m.min_height = -1.5f; });
	changes("max height", true, [](ogb_world_manifest& m) { m.max_height = 4.5f; });
	changes("encoding", true, [](ogb_world_manifest& m) { m.height_encoding = OGB_HEIGHTS_U16; m.u16_scale = 0.01; });
	changes("K", true, [](ogb_world_manifest& m) { m.grid_k = 9u; });
	changes("bodies per slot", true, [](ogb_world_manifest& m) { m.bodies_per_slot = 2u; });
	changes("kill margin", true, [](ogb_world_manifest& m) { m.kill_plane_margin = 6.f; });
	changes("provider identity", true, [](ogb_world_manifest& m) { m.provider_identity[31] ^= 1u; });
	changes("lead", false, [](ogb_world_manifest& m) { m.client_lead_ticks = 9u; });
	changes("input delay", false, [](ogb_world_manifest& m) { m.input_delay_ticks = 9u; });
	changes("margin", false, [](ogb_world_manifest& m) { m.margin_ticks = 9u; });
	changes("anchor -0", false, [](ogb_world_manifest& m) { m.anchor[1] = -0.0; });

	ogb_world_manifest u16a = base;
	u16a.height_encoding = OGB_HEIGHTS_U16;
	u16a.u16_scale = 0.01;
	ogb_world_manifest u16b = u16a;
	u16b.u16_offset = 1.0;
	ogb_world_manifest u16c = u16a;
	u16c.u16_scale = 0.02;
	CHECK(identityOf(u16a) != identityOf(u16b));
	CHECK(identityOf(u16a) != identityOf(u16c));

	const ogb_peer_config config = authorityConfig();
	std::uint8_t plain[32] = {};
	std::uint8_t withWorld[32] = {};
	std::uint8_t withOtherWorld[32] = {};
	REQUIRE(ogb_peer_config_identity(&config, plain) == OGB_OK);
	REQUIRE(ogb_peer_config_world_identity(&config, &base, withWorld) == OGB_OK);
	ogb_world_manifest other = base;
	other.provider_identity[0] ^= 1u;
	REQUIRE(ogb_peer_config_world_identity(&config, &other, withOtherWorld) == OGB_OK);
	CHECK(std::memcmp(plain, withWorld, 32u) != 0);
	CHECK(std::memcmp(withWorld, withOtherWorld, 32u) != 0);
	CHECK(ogb_peer_config_world_identity(&config, nullptr, withWorld) == OGB_INVALID_ARGUMENT);
	CHECK(ogb_peer_config_world_identity(nullptr, &base, withWorld) == OGB_INVALID_ARGUMENT);
	CHECK(ogb_peer_config_world_identity(&config, &base, nullptr) == OGB_INVALID_ARGUMENT);
}

TEST_CASE("OgbWorld.ThePeerWantsTheTargetsChunksAndStartsOnlyWhenAllAreOffered", "[ogb]")
{
	LogCapture log;
	const ogb_world_manifest manifest = terrainManifest(32u);
	ogb_peer_config config = authorityConfig();
	setSpawnPoints(config, { { 20.f, 3.f, 20.f } });
	ogb_peer* peer = nullptr;
	REQUIRE(ogb_peer_create_world(&config, &manifest, &peer) == OGB_OK);
	REQUIRE(ogb_peer_open(peer) == OGB_OK);
	const std::vector<ogb_world_chunk> wanted = wantedOf(peer);
	std::set<std::pair<int, int>> coords;
	for (const ogb_world_chunk& chunk : wanted)
	{
		coords.emplace(chunk.cx, chunk.cz);
		CHECK(chunk.i0 == static_cast<std::int64_t>(chunk.cx) * 32);
		CHECK(chunk.j0 == static_cast<std::int64_t>(chunk.cz) * 32);
		CHECK(chunk.cols == 33u);
		CHECK(chunk.rows == 33u);
	}
	const std::set<std::pair<int, int>> expected{ { -1, -1 }, { 0, -1 }, { 1, -1 }, { -1, 0 }, { 0, 0 }, { 1, 0 }, { -1, 1 }, { 0, 1 },
		{ 1, 1 } };
	CHECK(coords == expected);

	TerrainHost terrain(manifest, 1u);
	std::vector<float> heights;
	CHECK(ogb_peer_start_session(peer) == OGB_NOT_READY);
	const ogb_world_offer notWanted = terrain.offerOf(5, 5, heights);
	CHECK(ogb_peer_world_offer(peer, &notWanted) == OGB_NOT_WANTED);
	for (std::size_t index = 0u; index + 1u < wanted.size(); ++index)
	{
		const ogb_world_offer offer = terrain.offerOf(wanted[index].cx, wanted[index].cz, heights);
		CHECK(ogb_peer_world_offer(peer, &offer) == OGB_OK);
		CHECK(ogb_peer_world_offer(peer, &offer) == OGB_NOT_WANTED);
	}
	CHECK(wantedOf(peer).size() == 1u);
	CHECK(ogb_peer_start_session(peer) == OGB_NOT_READY);

	ogb_world_offer wrong = terrain.offerOf(wanted.back().cx, wanted.back().cz, heights);
	wrong.content_hash ^= 1u;
	CHECK(ogb_peer_world_offer(peer, &wrong) == OGB_HASH_MISMATCH);
	CHECK(countersOf(peer).offers_refused == 1u);
	CHECK(log.count("[Terrain.Offer] refused coord=") == 1u);
	ogb_world_offer otherCells = terrain.offerOf(wanted.back().cx, wanted.back().cz, heights);
	std::vector<float> small(17u * 17u, 0.f);
	otherCells = offerOf(wanted.back().cx, wanted.back().cz, 16u, small.data());
	ogb_world_chunk_hash(&otherCells, &otherCells.content_hash);
	CHECK(ogb_peer_world_offer(peer, &otherCells) == OGB_INVALID_ARGUMENT);
	for (const float outside : { manifest.max_height + 0.5f, manifest.min_height - 0.5f })
	{
		std::vector<float> beyond;
		ogb_world_offer outOfBounds = terrain.offerOf(wanted.back().cx, wanted.back().cz, beyond);
		beyond[7] = outside;
		ogb_world_chunk_hash(&outOfBounds, &outOfBounds.content_hash);
		INFO("a sample at " << outside);
		CHECK(ogb_peer_world_offer(peer, &outOfBounds) == OGB_INVALID_ARGUMENT);
	}
	CHECK(countersOf(peer).offers_refused == 1u);
	CHECK(ogb_peer_start_session(peer) == OGB_NOT_READY);

	const ogb_world_offer last = terrain.offerOf(wanted.back().cx, wanted.back().cz, heights);
	CHECK(ogb_peer_world_offer(peer, &last) == OGB_OK);
	CHECK(wantedOf(peer).empty());
	CHECK(ogb_peer_start_session(peer) == OGB_OK);
	const ogb_counters counters = countersOf(peer);
	CHECK(counters.chunks_added == 9u);
	CHECK(counters.chunks_loaded == 9u);
	CHECK(log.count("[Terrain.Chunk] op=add") == 9u);
	CHECK(log.count("[Terrain.World] role=authority cells=32") == 1u);
	CHECK(log.count("[StaticStream.Guard]") == 1u);
	CHECK(ogb_peer_stop(peer) == OGB_OK);
	CHECK(ogb_peer_world_offer(peer, &last) == OGB_BAD_STATE);
	CHECK(wantedOf(peer).empty());
	CHECK(ogb_peer_destroy(peer) == OGB_OK);
}

TEST_CASE("OgbWorld.ThePolicyTicksAndKillMarginReachTheGuardAndTheWorldLines", "[ogb]")
{
	LogCapture log;
	ogb_world_manifest manifest = terrainManifest(32u);
	manifest.client_lead_ticks = 1u;
	manifest.input_delay_ticks = 2u;
	manifest.margin_ticks = 3u;
	manifest.kill_plane_margin = 7.5f;
	manifest.grid_k = 5u;
	ogb_peer_config config = authorityConfig();
	setSpawnPoints(config, { { 20.f, 3.f, 20.f } });
	ogb_peer* peer = nullptr;
	REQUIRE(ogb_peer_create_world(&config, &manifest, &peer) == OGB_OK);
	CHECK(log.count("lead=1 inputDelay=2 margin=3 remoteHorizon=3 guardTicks=30") == 1u);
	CHECK(log.count("heights=-1.000..4.000 encoding=f32 K=5 slots=25 bodiesPerSlot=1 targets=1 startSet=9 killPlane=-8.500") == 1u);
	CHECK(ogb_peer_destroy(peer) == OGB_OK);
}

TEST_CASE("OgbWorld.TheStreamerLoadsAheadOfAWalkAndEvictsBehindAfterTheDelay", "[ogb]")
{
	ogbWorld::Streamer streamer(unitSetup(8u, {}));
	CHECK(streamer.wanted().empty());
	CHECK(streamer.startReady());
	CHECK(streamer.start(0u).changes.empty());
	const ogbWorld::StreamerSetup& setup = streamer.setup();
	REQUIRE(setup.config.guardMetres > 2.f);

	glm::vec3 body(8.f, 0.f, 8.f);
	ogbWorld::FrameReport first = streamer.frame(1u, std::span<const glm::vec3>(&body, 1u));
	CHECK(first.changes.empty());
	CHECK(first.lateOnsets.size() >= 1u);
	CHECK(streamer.counts().late >= 1u);

	ogbWorld::Streamer walking(unitSetup(8u, {}));
	walking.start(0u);
	glm::vec3 far(8.f, 0.f, -200.f);
	walking.frame(1u, std::span<const glm::vec3>(&far, 1u));
	offerAllWanted(walking);
	const ogbWorld::FrameReport loaded = walking.frame(2u, std::span<const glm::vec3>(&far, 1u));
	CHECK(!addedOf(loaded).empty());
	CHECK(loaded.lateOnsets.empty());
	for (const ogbWorld::Change& change : loaded.changes)
	{
		CHECK(change.nearest > setup.config.guardMetres);
		REQUIRE(change.shapes != nullptr);
		REQUIRE(change.shapes->shapes.size() == 1u);
		const auto* field = std::get_if<StaticHeightField>(&change.shapes->shapes.front().shape);
		REQUIRE(field != nullptr);
		CHECK(field->samplesPerSide == 17u);
	}
	std::uint32_t tick = 3u;
	std::uint32_t lates = 0u;
	std::uint32_t removed = 0u;
	for (int step = 0; step < 600; ++step, ++tick)
	{
		far.z += 1.f;
		offerAllWanted(walking);
		const ogbWorld::FrameReport report = walking.frame(tick, std::span<const glm::vec3>(&far, 1u));
		lates += static_cast<std::uint32_t>(report.lateOnsets.size());
		for (const ogbWorld::Change& change : report.changes)
		{
			if (change.op == ogbWorld::ChangeOp::Add)
				CHECK(change.nearest > setup.config.guardMetres);
			else
				++removed;
		}
	}
	CHECK(lates == 0u);
	CHECK(removed > 0u);
	CHECK(walking.counts().collisions == 0u);
	CHECK(walking.loadedCount() < walking.slotCount());
}

TEST_CASE("OgbWorld.TheStreamerHoldsTargetsAndRefusesASlotCollision", "[ogb]")
{
	ogbWorld::Streamer targets(unitSetup(2u, { glm::vec3(8.f, 0.f, 8.f) }));
	const std::vector<StaticStreamBatch> startSet = targets.wanted();
	CHECK(!startSet.empty());
	CHECK(!targets.startReady());
	offerAllWanted(targets);
	CHECK(targets.startReady());
	const ogbWorld::FrameReport started = targets.start(0u);
	CHECK(addedOf(started).size() + started.collisionOnsets.size() >= startSet.size());
	CHECK(targets.counts().collisions >= 1u);
	CHECK(started.collisionOnsets.size() >= 1u);
	const ogbWorld::FrameReport again = targets.frame(1u, {});
	CHECK(again.collisionOnsets.empty());
}
