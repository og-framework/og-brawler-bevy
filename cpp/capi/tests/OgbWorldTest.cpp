// SPDX-License-Identifier: BUSL-1.1
// docs/OgbWorld-rationale.md

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <chrono>
#include <cstdio>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "../OgbWorldStream.h"
#include "OgbCapiTestKit.h"
#include "og_brawler.h"
#include "OGSimulation/WorldAnchorRange.h"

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
	CHECK(manifest.anchor_range_metres == 4000.f);
	CHECK(manifest.anchor[0] == 0.0);
	CHECK(manifest.anchor[1] == 0.0);
	CHECK(manifest.anchor[2] == 0.0);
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
	refuses("anchor x", OGB_BAD_ANCHOR, [](ogb_world_manifest& m) { m.anchor[0] = 32.0; });
	refuses("anchor y", OGB_BAD_ANCHOR, [](ogb_world_manifest& m) { m.anchor[1] = 0.5; });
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
	refuses("anchor range NaN", OGB_INVALID_ARGUMENT, [](ogb_world_manifest& m) { m.anchor_range_metres = std::numeric_limits<float>::quiet_NaN(); });
	refuses("anchor range negative", OGB_INVALID_ARGUMENT, [](ogb_world_manifest& m) { m.anchor_range_metres = -1.f; });
	refuses("too deep", OGB_WORLD_TOO_DEEP, [](ogb_world_manifest& m) { m.min_height = -600.f; });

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
	const auto negativeZeroIsZero = [](const char* what, auto&& field)
	{
		ogb_world_manifest positiveZero = terrainManifest();
		field(positiveZero) = 0.f;
		ogb_world_manifest negativeZero = positiveZero;
		field(negativeZero) = -0.f;
		INFO(what);
		CHECK(std::signbit(field(negativeZero)));
		CHECK(identityOf(negativeZero) == identityOf(positiveZero));
	};
	negativeZeroIsZero("min height -0", [](ogb_world_manifest& m) -> float& { return m.min_height; });
	negativeZeroIsZero("max height -0", [](ogb_world_manifest& m) -> float& { return m.max_height; });
	negativeZeroIsZero("kill margin -0", [](ogb_world_manifest& m) -> float& { return m.kill_plane_margin; });
	changes("anchor x", true, [](ogb_world_manifest& m) { m.anchor[0] = 64.0; });
	changes("anchor y", true, [](ogb_world_manifest& m) { m.anchor[1] = 1.0; });
	changes("anchor z", true, [](ogb_world_manifest& m) { m.anchor[2] = -64.0; });
	changes("anchor range", false, [](ogb_world_manifest& m) { m.anchor_range_metres = 50.f; });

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
	const std::set<std::pair<int, int>> expected{ { -2, -1 }, { -2, 0 }, { -1, -2 }, { -1, -1 }, { -1, 0 }, { -1, 1 }, { 0, -2 },
		{ 0, -1 }, { 0, 0 }, { 0, 1 }, { 1, -2 }, { 1, -1 }, { 1, 0 }, { 1, 1 } };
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
	CHECK(counters.chunks_added == 14u);
	CHECK(counters.chunks_loaded == 14u);
	CHECK(log.count("[Terrain.Chunk] op=add") == 14u);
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
	CHECK(log.count("heights=-1.000..4.000 encoding=f32 K=5 slots=39 bodiesPerSlot=1 targets=8 startSet=14 killPlane=-8.500 reserved=14")
		== 1u);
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

TEST_CASE("OgbWorld.TheStreamerHoldsTargetsInReservedSlotsAndNeverRefusesThem", "[ogb]")
{
	ogbWorld::Streamer targets(unitSetup(2u, { glm::vec3(8.f, 0.f, 8.f) }));
	CHECK(targets.reservedCount() == 9u);
	CHECK(targets.slotCount() == 13u);
	std::set<std::pair<int, int>> startSet;
	for (const StaticStreamBatch& batch : targets.wanted())
		startSet.emplace(gridBatchX(batch.key), gridBatchZ(batch.key));
	const std::set<std::pair<int, int>> around{ { -1, -1 }, { 0, -1 }, { 1, -1 }, { -1, 0 }, { 0, 0 }, { 1, 0 }, { -1, 1 }, { 0, 1 },
		{ 1, 1 } };
	CHECK(startSet == around);
	CHECK(!targets.startReady());
	offerAllWanted(targets);
	CHECK(targets.startReady());
	const ogbWorld::FrameReport started = targets.start(0u);
	CHECK(started.collisionOnsets.empty());
	CHECK(addedOf(started) == around);
	std::set<std::uint32_t> slots;
	for (const ogbWorld::Change& change : started.changes)
		slots.insert(change.batch.slot);
	CHECK(slots == std::set<std::uint32_t>{ 4u, 5u, 6u, 7u, 8u, 9u, 10u, 11u, 12u });
	const ogbWorld::FrameReport again = targets.frame(1u, {});
	CHECK(again.collisionOnsets.empty());
	CHECK(again.changes.empty());
	CHECK(targets.counts().collisions == 0u);
}

TEST_CASE("OgbWorld.AGridSlotCollisionBetweenBodiesIsStillRefusedAndCounted", "[ogb]")
{
	ogbWorld::Streamer streamer(unitSetup(2u, {}));
	CHECK(streamer.reservedCount() == 0u);
	CHECK(streamer.slotCount() == 4u);
	REQUIRE(streamer.start(0u).changes.empty());
	const glm::vec3 body(8.f, 0.f, 8.f);
	const ogbWorld::FrameReport first = streamer.frame(1u, std::span<const glm::vec3>(&body, 1u));
	CHECK(first.collisionOnsets.size() >= 1u);
	CHECK(streamer.counts().collisions >= 1u);
}

TEST_CASE("OgbWorld.TheCombinedIdentityTakesTheReservedSetAndNotTicksWithinOneRing", "[ogb]")
{
	LogCapture log;
	ogb_peer_config config = authorityConfig();
	setSpawnPoints(config, { { 20.f, 3.f, 20.f } });
	std::map<std::uint32_t, std::array<std::uint8_t, 32>> combined;
	std::map<std::uint32_t, std::array<std::uint8_t, 32>> world;
	for (const std::uint32_t margin : { 4u, 81u, 82u })
	{
		ogb_world_manifest manifest = terrainManifest(64u);
		manifest.margin_ticks = margin;
		REQUIRE(ogb_peer_config_world_identity(&config, &manifest, combined[margin].data()) == OGB_OK);
		world[margin] = identityOf(manifest);
		ogb_peer* peer = nullptr;
		REQUIRE(ogb_peer_create_world(&config, &manifest, &peer) == OGB_OK);
		CHECK(ogb_peer_destroy(peer) == OGB_OK);
	}
	CHECK(combined[4u] == combined[81u]);
	CHECK(combined[81u] != combined[82u]);
	CHECK(world[4u] == world[81u]);
	CHECK(world[81u] == world[82u]);
	const std::vector<std::string> guards = log.matching("[StaticStream.Guard]");
	const std::vector<std::string> worlds = log.matching("[Terrain.World]");
	REQUIRE(guards.size() == 3u);
	REQUIRE(worlds.size() == 3u);
	CHECK(guards[0].find(" G=27.359 ") != std::string::npos);
	CHECK(guards[0].find(" target=64.000 ") != std::string::npos);
	CHECK(guards[1].find(" G=63.657 ") != std::string::npos);
	CHECK(guards[1].find(" target=64.000 ") != std::string::npos);
	CHECK(guards[2].find(" G=64.128 ") != std::string::npos);
	CHECK(guards[2].find(" target=128.000 ") != std::string::npos);
	CHECK(worlds[0].ends_with(" reserved=14"));
	CHECK(worlds[1].ends_with(" reserved=14"));
	CHECK(worlds[2].ends_with(" reserved=28"));
}

namespace
{
ogbWorld::Chunk flatChunkOf(std::int32_t cx, std::int32_t cz, std::uint32_t cells)
{
	ogbWorld::Chunk chunk;
	chunk.cx = cx;
	chunk.cz = cz;
	chunk.heights.assign(static_cast<std::size_t>(cells + 1u) * (cells + 1u), 0.f);
	return chunk;
}

ogbWorld::StreamerSetup chunkSetup(std::uint32_t cells, std::vector<glm::vec3> targets)
{
	ogbWorld::StreamerSetup setup = unitSetup(8u, std::move(targets));
	setup.lattice.cells = cells;
	const double span = static_cast<double>(cells);
	const double relief = static_cast<double>(setup.lattice.maxY) - static_cast<double>(setup.lattice.minY);
	setup.config = staticStreamConfig(setup.guard, static_cast<float>(std::sqrt(2.0 * span * span + relief * relief)),
		static_cast<float>(span), setup.ringDepthTicks);
	return setup;
}

std::vector<StaticStreamBatch> discOf(const ogbWorld::StreamerSetup& setup, const glm::vec3& centre)
{
	return gridBatchesNear(setup.lattice.grid(), GridSlotAssigner{ setup.gridK, 0u }, std::span<const glm::vec3>(&centre, 1u),
		setup.config.teleportTargetRadiusMetres);
}

std::set<std::uint32_t> slotsOf(const std::vector<StaticStreamBatch>& batches)
{
	std::set<std::uint32_t> slots;
	for (const StaticStreamBatch& batch : batches)
		slots.insert(batch.slot);
	return slots;
}

void offerAllWantedOf(ogbWorld::Streamer& streamer, std::uint32_t cells)
{
	for (const StaticStreamBatch& batch : streamer.wanted())
		REQUIRE(streamer.offer(flatChunkOf(gridBatchX(batch.key), gridBatchZ(batch.key), cells)) == ogbWorld::OfferOutcome::Accepted);
}

ogbWorld::StreamerSetup shippedGuardSetup(double chunkMetres, float bodyRadiusMetres)
{
	ogbWorld::StreamerSetup setup;
	StaticStreamGuardInputs inputs;
	inputs.velocityWriters.push_back(StaticStreamVelocityBound{ 20.f, 20.f });
	inputs.tickSeconds = 1.0 / 60.0;
	inputs.rollbackWindowTicks = 20u;
	inputs.clientLeadTicks = 6u;
	inputs.inputDelayTicks = 7u;
	inputs.marginTicks = 4u;
	inputs.bodyRadiusMetres = bodyRadiusMetres;
	setup.guard = staticStreamGuard(inputs);
	setup.ringDepthTicks = 22u;
	const double relief = 5.0;
	setup.config = staticStreamConfig(setup.guard, static_cast<float>(std::sqrt(2.0 * chunkMetres * chunkMetres + relief * relief)),
		static_cast<float>(chunkMetres), setup.ringDepthTicks);
	return setup;
}
} // namespace

namespace
{
ogbWorld::StreamerSetup roamingSetup(std::vector<glm::vec3> targets)
{
	ogbWorld::StreamerSetup setup;
	setup.lattice.cells = 64u;
	setup.lattice.minY = -6.f;
	setup.lattice.maxY = 6.f;
	setup.gridK = 8u;
	StaticStreamGuardInputs inputs;
	inputs.velocityWriters.push_back(StaticStreamVelocityBound{ 20.f, 0.f });
	inputs.velocityWriters.push_back(StaticStreamVelocityBound{ 0.f, 20.f });
	inputs.tickSeconds = 1.0 / 60.0;
	inputs.rollbackWindowTicks = 20u;
	inputs.clientLeadTicks = 6u;
	inputs.inputDelayTicks = 7u;
	inputs.marginTicks = 4u;
	inputs.bodyRadiusMetres = 0.96f;
	setup.guard = staticStreamGuard(inputs);
	setup.ringDepthTicks = 22u;
	const double span = setup.lattice.chunkMetres();
	const double relief = static_cast<double>(setup.lattice.maxY) - static_cast<double>(setup.lattice.minY);
	setup.config = staticStreamConfig(setup.guard, static_cast<float>(std::sqrt(2.0 * span * span + relief * relief)),
		static_cast<float>(span), setup.ringDepthTicks);
	setup.targets = std::move(targets);
	setup.categories = CollisionCategories::single(0u);
	setup.blocking = CollisionCategories{ 1u };
	return setup;
}
} // namespace

TEST_CASE("OgbWorld.ARoamingBodyCrossesTheImagesOfTheSpawnRingsCellsWithNoRefusal", "[ogb]")
{
	constexpr std::uint32_t kCells = 64u;
	const glm::vec3 centre(55.f, 0.f, 58.f);
	std::vector<glm::vec3> ring;
	for (std::uint32_t index = 0u; index < 8u; ++index)
	{
		const float angle = 6.28318530717958647692f * static_cast<float>(index) / 8.f;
		ring.push_back(centre + glm::vec3(3.f * std::cos(angle), 0.f, 3.f * std::sin(angle)));
	}
	ogbWorld::Streamer streamer(roamingSetup(ring));
	const ogbWorld::StreamerSetup& setup = streamer.setup();
	REQUIRE(setup.guard.guardMetres == Catch::Approx(27.359).margin(0.001));
	REQUIRE(setup.config.loadRadiusMetres == Catch::Approx(118.660).margin(0.001));
	REQUIRE(setup.config.teleportTargetRadiusMetres == 64.f);
	CHECK(streamer.reservedCount() == 8u);
	CHECK(streamer.slotCount() == 72u);

	std::map<std::uint64_t, std::uint32_t> loaded;
	const auto apply = [&loaded](const ogbWorld::FrameReport& report)
	{
		for (const ogbWorld::Change& change : report.changes)
		{
			if (change.op == ogbWorld::ChangeOp::Add)
				loaded[change.batch.key.value] = change.batch.slot;
			else
				loaded.erase(change.batch.key.value);
		}
	};
	offerAllWantedOf(streamer, kCells);
	const ogbWorld::FrameReport started = streamer.start(0u);
	CHECK(started.collisionOnsets.empty());
	apply(started);

	const StaticBatchGrid grid = setup.lattice.grid();
	const ReservedGridSlotAssigner slots = ogbWorld::targetSlotsOf(setup);
	std::uint32_t onsets = 0u;
	std::uint32_t missingTicks = 0u;
	std::optional<float> firstOnsetX;
	std::optional<float> firstMissingX;
	glm::vec3 body = centre;
	for (std::uint32_t tick = 1u; body.x < 700.f; ++tick)
	{
		body.x = static_cast<float>(55.0 + static_cast<double>(tick) * 8.0 / 60.0);
		const ogbWorld::FrameReport report = streamer.frame(tick, std::span<const glm::vec3>(&body, 1u));
		apply(report);
		if (!report.collisionOnsets.empty() && !firstOnsetX.has_value())
			firstOnsetX = body.x;
		onsets += static_cast<std::uint32_t>(report.collisionOnsets.size());
		bool missing = false;
		for (const StaticStreamBatch& batch : gridBatchesNear(grid, slots, std::span<const glm::vec3>(&body, 1u), setup.guard.guardMetres))
			missing = missing || !loaded.contains(batch.key.value);
		if (missing && !firstMissingX.has_value())
			firstMissingX = body.x;
		missingTicks += missing ? 1u : 0u;
		offerAllWantedOf(streamer, kCells);
	}
	INFO("first onset at x " << firstOnsetX.value_or(-1.f) << ", first tick with a cell within G unloaded at x "
		<< firstMissingX.value_or(-1.f));
	CHECK(onsets == 0u);
	CHECK(missingTicks == 0u);
	CHECK(streamer.counts().collisions == 0u);
	REQUIRE(slots.reserved().size() == 8u);
	for (std::size_t index = 0u; index < slots.reserved().size(); ++index)
	{
		const auto found = loaded.find(slots.reserved()[index].value);
		REQUIRE(found != loaded.end());
		CHECK(found->second == 64u + index);
	}
}

TEST_CASE("OgbWorld.TheStartGroundIsTheTargetDiscAndCountsOnlyAppliedAdds", "[ogb]")
{
	const glm::vec3 spawn(8.f, 0.f, 8.f);
	ogbWorld::Streamer streamer(unitSetup(8u, { spawn }));
	offerAllWanted(streamer);
	const ogbWorld::FrameReport started = streamer.start(0u);
	REQUIRE(started.collisionOnsets.empty());
	std::uint64_t lastIndex = 0u;
	for (const ogbWorld::Change& change : started.changes)
		CHECK(change.index == ++lastIndex);
	REQUIRE(lastIndex > 0u);

	const ogbWorld::StreamerSetup& setup = streamer.setup();
	const float radius = setup.config.teleportTargetRadiusMetres;
	const glm::vec3 start(198.f, 0.f, 198.f);
	std::vector<StaticStreamBatch> disc = discOf(setup, start);
	REQUIRE(disc.size() == 9u);
	for (const std::uint32_t slot : slotsOf(disc))
		REQUIRE(!slotsOf(discOf(setup, spawn)).contains(slot));
	const auto centreDistance = [&setup](const StaticStreamBatch& batch, const glm::vec3& point)
	{
		const double half = setup.lattice.chunkMetres() / 2.0;
		const double x = static_cast<double>(gridBatchX(batch.key)) * setup.lattice.chunkMetres() + half - static_cast<double>(point.x);
		const double z = static_cast<double>(gridBatchZ(batch.key)) * setup.lattice.chunkMetres() + half - static_cast<double>(point.z);
		return std::sqrt(x * x + z * z);
	};
	std::stable_partition(disc.begin(), disc.end(),
		[&](const StaticStreamBatch& batch) { return centreDistance(batch, start) <= static_cast<double>(radius); });
	REQUIRE(centreDistance(disc.back(), start) > static_cast<double>(radius));

	streamer.setStartTargets({ start });
	std::uint32_t tick = 1u;
	CHECK(streamer.frame(tick++, {}).changes.empty());
	CHECK(streamer.wanted().size() == disc.size());
	for (std::size_t index = 0u; index < disc.size(); ++index)
	{
		const StaticStreamBatch& batch = disc[index];
		INFO("offer " << index << ": chunk " << gridBatchX(batch.key) << "," << gridBatchZ(batch.key) << ", centre "
			<< centreDistance(batch, start) << " m from the start");
		const ogbWorld::GroundCheck missing = streamer.groundApplied(start, std::numeric_limits<std::uint64_t>::max());
		CHECK(!missing.applied);
		CHECK(missing.collided.empty());
		REQUIRE(streamer.offer(flatChunk(gridBatchX(batch.key), gridBatchZ(batch.key))) == ogbWorld::OfferOutcome::Accepted);
		const ogbWorld::FrameReport report = streamer.frame(tick++, {});
		REQUIRE(report.changes.size() == 1u);
		CHECK(report.changes.front().op == ogbWorld::ChangeOp::Add);
		CHECK(report.changes.front().index == lastIndex + 1u);
		CHECK(report.collisionOnsets.empty());
		lastIndex = report.changes.front().index;
	}
	const ogbWorld::GroundCheck applied = streamer.groundApplied(start, lastIndex);
	CHECK(applied.applied);
	CHECK(applied.collided.empty());
	CHECK(!streamer.groundApplied(start, lastIndex - 1u).applied);
	CHECK(!streamer.groundApplied(start, 0u).applied);
}

TEST_CASE("OgbWorld.AStartDiscBatchRefusedForASlotCollisionIsListedAndSkipped", "[ogb]")
{
	constexpr std::uint32_t kCells = 64u;
	const glm::vec3 spawn(0.f, 0.f, 0.f);
	ogbWorld::Streamer streamer(chunkSetup(kCells, { spawn }));
	const ogbWorld::StreamerSetup& setup = streamer.setup();
	REQUIRE(setup.gridK == 8u);
	REQUIRE(setup.lattice.chunkMetres() == 64.0);
	offerAllWantedOf(streamer, kCells);
	std::uint64_t lastIndex = 0u;
	const auto record = [&lastIndex](const ogbWorld::FrameReport& report)
	{
		for (const ogbWorld::Change& change : report.changes)
			lastIndex = std::max(lastIndex, change.index);
	};
	const ogbWorld::FrameReport started = streamer.start(0u);
	REQUIRE(started.collisionOnsets.empty());
	record(started);

	const auto sharingOneSlot = [&setup](const std::vector<StaticStreamBatch>& heldDisc)
	{
		std::set<std::uint64_t> heldKeys;
		for (const StaticStreamBatch& batch : heldDisc)
			heldKeys.insert(batch.key.value);
		const std::set<std::uint32_t> heldSlots = slotsOf(heldDisc);
		for (int cx = 9; cx < 16; ++cx)
		{
			for (int cz = 9; cz < 16; ++cz)
			{
				for (const float offset : { 0.f, 16.f, 32.f, 48.f })
				{
					const glm::vec3 candidate(static_cast<float>(cx) * 64.f + offset, 0.f, static_cast<float>(cz) * 64.f + offset);
					std::vector<StaticBatchKey> sharing;
					for (const StaticStreamBatch& batch : discOf(setup, candidate))
					{
						if (heldSlots.contains(batch.slot) && !heldKeys.contains(batch.key.value))
							sharing.push_back(batch.key);
					}
					if (sharing.size() == 1u)
						return std::optional<std::pair<glm::vec3, StaticBatchKey>>{ std::pair{ candidate, sharing.front() } };
				}
			}
		}
		return std::optional<std::pair<glm::vec3, StaticBatchKey>>{};
	};

	std::uint32_t tick = 1u;
	const auto image = sharingOneSlot(discOf(setup, spawn));
	REQUIRE(image.has_value());
	streamer.setStartTargets({ image->first });
	const ogbWorld::FrameReport reserved = streamer.frame(tick++, {});
	record(reserved);
	CHECK(reserved.collisionOnsets.empty());
	CHECK(streamer.groundApplied(image->first, std::numeric_limits<std::uint64_t>::max()).collided.empty());

	const glm::vec3 holder(-288.f, 0.f, -288.f);
	const std::vector<StaticStreamBatch> holderDisc = discOf(setup, holder);
	const ReservedGridSlotAssigner spawnSlots = ogbWorld::targetSlotsOf(setup);
	for (const StaticStreamBatch& batch : holderDisc)
		REQUIRE(!std::binary_search(spawnSlots.reserved().begin(), spawnSlots.reserved().end(), batch.key));
	streamer.setStartTargets({ holder });
	record(streamer.frame(tick++, {}));
	offerAllWantedOf(streamer, kCells);
	const ogbWorld::FrameReport held = streamer.frame(tick++, {});
	record(held);
	REQUIRE(held.collisionOnsets.empty());
	REQUIRE(addedOf(held).size() == holderDisc.size());

	const auto found = sharingOneSlot(holderDisc);
	REQUIRE(found.has_value());
	const std::optional<glm::vec3> start = found->first;
	const StaticBatchKey refused = found->second;
	INFO("start (" << start->x << ", " << start->z << "), refused chunk " << gridBatchX(refused) << "," << gridBatchZ(refused));

	streamer.setStartTargets({ holder, *start });
	const ogbWorld::FrameReport first = streamer.frame(tick++, {});
	record(first);
	REQUIRE(first.collisionOnsets.size() == 1u);
	CHECK(first.collisionOnsets.front().refused.key == refused);
	const ogbWorld::GroundCheck waiting = streamer.groundApplied(*start, std::numeric_limits<std::uint64_t>::max());
	CHECK(!waiting.applied);
	REQUIRE(waiting.collided.size() == 1u);
	CHECK(waiting.collided.front() == refused);

	std::size_t offered = 0u;
	for (const StaticStreamBatch& batch : streamer.wanted())
	{
		if (batch.key == refused)
			continue;
		REQUIRE(streamer.offer(flatChunkOf(gridBatchX(batch.key), gridBatchZ(batch.key), kCells)) == ogbWorld::OfferOutcome::Accepted);
		++offered;
	}
	CHECK(offered == discOf(setup, *start).size() - 1u);
	record(streamer.frame(tick++, {}));

	const ogbWorld::GroundCheck ground = streamer.groundApplied(*start, lastIndex);
	CHECK(ground.applied);
	REQUIRE(ground.collided.size() == 1u);
	CHECK(ground.collided.front() == refused);
	CHECK(ground.needed > 0u);
	CHECK(ground.needed <= lastIndex);
	CHECK(!streamer.groundApplied(*start, ground.needed - 1u).applied);
	CHECK(streamer.groundApplied(*start, ground.needed).applied);
}

TEST_CASE("OgbWorld.AStartTargetHoldsItsDiscUntilTheBrawlerIsCounted", "[ogb]")
{
	constexpr std::uint32_t kCells = 64u;
	constexpr std::uint32_t kSimId = 3u;
	const glm::vec3 spawn(0.f, 0.f, 0.f);
	ogbWorld::Streamer streamer(chunkSetup(kCells, { spawn }));
	const ogbWorld::StreamerSetup& setup = streamer.setup();
	REQUIRE(setup.lattice.chunkMetres() == 64.0);
	REQUIRE(setup.config.teleportTargetRadiusMetres == 64.f);
	offerAllWantedOf(streamer, kCells);

	const glm::vec3 start(736.f, 0.f, 736.f);
	const std::vector<StaticStreamBatch> disc = discOf(setup, start);
	std::set<std::pair<int, int>> discKeys;
	std::set<int> columns;
	for (const StaticStreamBatch& batch : disc)
	{
		discKeys.emplace(gridBatchX(batch.key), gridBatchZ(batch.key));
		columns.insert(gridBatchX(batch.key));
	}
	CHECK(columns == std::set<int>{ 10, 11, 12 });
	for (const std::uint32_t slot : slotsOf(disc))
		REQUIRE(!slotsOf(discOf(setup, spawn)).contains(slot));
	const auto held = std::find_if(disc.begin(), disc.end(), [&start](const StaticStreamBatch& batch)
	{
		const float nearest = std::sqrt(staticStreamNearestSquared(std::span<const glm::vec3>(&start, 1u), batch));
		return nearest >= 40.f && nearest <= 64.f;
	});
	REQUIRE(held != disc.end());
	const std::pair<int, int> heldKey{ gridBatchX(held->key), gridBatchZ(held->key) };

	ogbWorld::StartTargets starts;
	std::uint32_t tick = 0u;
	std::uint64_t lastIndex = 0u;
	std::uint32_t discRemoves = 0u;
	std::uint32_t lates = 0u;
	std::uint32_t collisions = 0u;
	const auto record = [&](const ogbWorld::FrameReport& report)
	{
		for (const ogbWorld::Change& change : report.changes)
		{
			lastIndex = std::max(lastIndex, change.index);
			if (change.op == ogbWorld::ChangeOp::Remove && discKeys.contains({ gridBatchX(change.batch.key), gridBatchZ(change.batch.key) }))
			{
				UNSCOPED_INFO("tick " << tick << ": removed " << gridBatchX(change.batch.key) << "," << gridBatchZ(change.batch.key));
				++discRemoves;
			}
		}
		for (const ogbWorld::Late& late : report.lateOnsets)
			UNSCOPED_INFO("tick " << tick << ": late " << gridBatchX(late.batch.key) << "," << gridBatchZ(late.batch.key));
		lates += static_cast<std::uint32_t>(report.lateOnsets.size());
		collisions += static_cast<std::uint32_t>(report.collisionOnsets.size());
	};
	const auto frameWith = [&](std::span<const glm::vec3> bodies)
	{
		starts.keepListed([](std::uint32_t) { return true; });
		streamer.setStartTargets(starts.targets());
		record(streamer.frame(++tick, bodies));
	};
	record(streamer.start(0u));

	starts.noteWaiting(kSimId, start);
	frameWith({});
	for (const StaticStreamBatch& batch : streamer.wanted())
	{
		if (std::pair<int, int>{ gridBatchX(batch.key), gridBatchZ(batch.key) } != heldKey)
			REQUIRE(streamer.offer(flatChunkOf(gridBatchX(batch.key), gridBatchZ(batch.key), kCells)) == ogbWorld::OfferOutcome::Accepted);
	}
	const std::uint32_t firstAdds = tick + 1u;
	while (tick < firstAdds + setup.config.evictDelayTicks + 8u)
	{
		starts.noteWaiting(kSimId, start);
		frameWith({});
		CHECK(!streamer.groundApplied(start, lastIndex).applied);
	}
	REQUIRE(streamer.offer(flatChunkOf(heldKey.first, heldKey.second, kCells)) == ogbWorld::OfferOutcome::Accepted);
	bool applied = false;
	for (int frame = 0; frame < 8 && !applied; ++frame)
	{
		starts.noteWaiting(kSimId, start);
		frameWith({});
		applied = streamer.groundApplied(start, lastIndex).applied;
	}
	REQUIRE(applied);

	starts.approve(kSimId, start);
	for (int frame = 0; frame < 3; ++frame)
		frameWith({});
	CHECK(starts.contains(kSimId));
	frameWith(std::span<const glm::vec3>(&start, 1u));
	CHECK(starts.counted(kSimId));
	CHECK(!starts.contains(kSimId));
	CHECK_FALSE(starts.counted(kSimId));
	for (int frame = 0; frame < 3; ++frame)
		frameWith(std::span<const glm::vec3>(&start, 1u));
	CHECK(starts.targets().empty());

	CHECK(discRemoves == 0u);
	CHECK(lates == 0u);
	CHECK(collisions == 0u);
}

TEST_CASE("OgbWorld.TheStartBudgetIsComputedFromTheStreamersSetup", "[ogb]")
{
	const ogbWorld::StreamerSetup shipped = shippedGuardSetup(64.0, 0.96f);
	INFO("G " << shipped.guard.guardMetres << " m, vMax " << shipped.guard.vMax << " m/s");
	CHECK(std::fabs(shipped.guard.guardMetres - 27.359f) < 0.001f);
	CHECK(shipped.config.teleportTargetRadiusMetres == 64.f);
	CHECK(ogbWorld::startBudgetTicks(shipped.guard, shipped.config) == 77u);

	const ogbWorld::StreamerSetup testKit = shippedGuardSetup(32.0, 0.96f);
	CHECK(testKit.config.teleportTargetRadiusMetres == 32.f);
	CHECK(ogbWorld::startBudgetTicks(testKit.guard, testKit.config) == 9u);

	const float withoutBody = shippedGuardSetup(64.0, 0.f).guard.guardMetres;
	const ogbWorld::StreamerSetup wide = shippedGuardSetup(64.0, 63.f - withoutBody);
	CHECK(std::fabs(wide.guard.guardMetres - 63.f) < 0.001f);
	CHECK(wide.config.teleportTargetRadiusMetres == 64.f);
	CHECK(ogbWorld::startBudgetTicks(wide.guard, wide.config) == 2u);
}

TEST_CASE("OgbWorld.ARegisteredBrawlerIsForgottenOnlyOnceTheSnapshotDropsIt", "[ogb]")
{
	constexpr uint32_t kId = 5u;
	constexpr uint32_t kOther = 6u;
	const auto none = [](uint32_t) { return false; };
	const auto only = [](uint32_t id) { return [id](uint32_t simId) { return simId == id; }; };
	const auto startedAt = [](const ogbWorld::Appearance& appearance, uint32_t tick)
	{ return appearance.first && appearance.startTick == std::optional<uint32_t>{ tick }; };
	ogbWorld::ClientStarts starts;

	const ogbWorld::StartWait first = starts.noteWaiting(kId, ogbWorld::StartWait{ 10u, 1.0 });
	CHECK(starts.noteWaiting(kId, ogbWorld::StartWait{ 11u, 2.0 }).frames == first.frames);
	CHECK(starts.noteUnder(kId, gridBatchKey(3, 4)));
	CHECK_FALSE(starts.noteUnder(kId, gridBatchKey(3, 4)));
	starts.approve(kId, 88u, glm::vec3(1.f, 2.f, 3.f));
	CHECK_FALSE(starts.waiting(kId));
	(void)starts.noteWaiting(kOther, ogbWorld::StartWait{ 12u, 3.0 });

	SECTION("the roster leave a frame before the snapshot's absence")
	{
		starts.keepListed(only(kId));
		CHECK(startedAt(starts.appeared(kId), 88u));
		starts.keepPresent(only(kId));
		CHECK_FALSE(starts.waiting(kOther));

		starts.keepListed(none);
		CHECK(starts.noteUnder(kId, gridBatchKey(3, 4)));
		CHECK_FALSE(starts.appeared(kId).first);
		starts.keepPresent(only(kId));
		CHECK(starts.seen(kId));
		CHECK(starts.started(kId));

		starts.keepListed(none);
		starts.keepPresent(none);
		CHECK_FALSE(starts.seen(kId));
		CHECK_FALSE(starts.started(kId));

		starts.approve(kId, 200u, glm::vec3(1.f, 2.f, 3.f));
		CHECK(startedAt(starts.appeared(kId), 200u));
	}
	SECTION("the roster leave and the snapshot's absence in one frame")
	{
		starts.keepListed(only(kId));
		CHECK(startedAt(starts.appeared(kId), 88u));
		starts.keepPresent(only(kId));

		starts.keepListed(none);
		starts.keepPresent(none);
		CHECK_FALSE(starts.seen(kId));
		CHECK_FALSE(starts.started(kId));
	}
	SECTION("an approved brawler not yet in the snapshot keeps its start through a frame without it")
	{
		starts.keepPresent(none);
		CHECK(starts.started(kId));
		CHECK(startedAt(starts.appeared(kId), 88u));
	}
	SECTION("a brawler the gate never started appears without a start")
	{
		const ogbWorld::Appearance unstarted = starts.appeared(kOther);
		CHECK(unstarted.first);
		CHECK_FALSE(unstarted.startTick.has_value());
	}
}

TEST_CASE("OgbWorld.AStartedBrawlerWhoseFirstDisplayedStateIsTheEmptySlotIsCountedAtItsStart", "[ogb]")
{
	const ogbWorld::StreamerSetup shipped = shippedGuardSetup(64.0, 0.96f);
	const ogbWorld::StartReach reach = ogbWorld::startReachOf(shipped.guard, shipped.config);
	CHECK(std::fabs(reach.metresPerTick - 28.284 / 60.0) < 0.0001);
	CHECK(reach.budgetTicks == 77u);
	const auto closeTo = [](const glm::vec3& a, const glm::vec3& b) { return glm::length(a - b) < 0.0005f; };
	ogbWorld::ClientStarts starts;

	SECTION("lc_coop_duel_2: a resimulation in the start's step restored the empty slot, so the first state read the origin")
	{
		constexpr uint32_t kId = 8u;
		const glm::vec3 start(164.172f, 2.141f, 94.821f);
		const glm::vec3 emptySlot(0.f, -0.003f, 0.f);
		starts.approve(kId, 8608u, start);
		REQUIRE(starts.appeared(kId).startTick == std::optional<uint32_t>{ 8608u });

		const ogbWorld::Placement first = starts.place(kId, emptySlot, 8613u, reach);
		INFO("distance " << first.distance << " reach " << first.reach);
		CHECK(closeTo(first.position, start));
		CHECK(first.kind == ogbWorld::StartPlacement::FirstHeld);
		CHECK(std::fabs(first.distance - 189.600) < 0.001);
		CHECK(std::fabs(first.reach - 6.0 * reach.metresPerTick) < 1e-9);

		const ogbWorld::Placement second = starts.place(kId, glm::vec3(0.f, -0.012f, 0.f), 8615u, reach);
		CHECK(closeTo(second.position, start));
		CHECK(second.kind == ogbWorld::StartPlacement::Held);
		CHECK(second.heldTicks == 2u);

		const glm::vec3 own(164.180f, 2.139f, 94.822f);
		const ogbWorld::Placement owned = starts.place(kId, own, 8617u, reach);
		CHECK(closeTo(owned.position, own));
		CHECK(owned.kind == ogbWorld::StartPlacement::OwnedAfterHold);
		CHECK(owned.heldTicks == 4u);

		const glm::vec3 later(0.f, 1.f, 0.f);
		const ogbWorld::Placement latched = starts.place(kId, later, 8618u, reach);
		CHECK(closeTo(latched.position, later));
		CHECK(latched.kind == ogbWorld::StartPlacement::Displayed);
	}
	SECTION("a brawler whose first state is its own is counted where it is displayed, from its first appearance")
	{
		const glm::vec3 start(57.121f, 3.553f, 60.121f);
		const glm::vec3 own(57.121f, 3.536f, 60.121f);
		starts.approve(2u, 134u, start);
		const ogbWorld::Placement first = starts.place(2u, own, 139u, reach);
		CHECK(closeTo(first.position, own));
		CHECK(first.kind == ogbWorld::StartPlacement::Displayed);
		const glm::vec3 teleported(400.f, 0.f, 400.f);
		CHECK(closeTo(starts.place(2u, teleported, 140u, reach).position, teleported));
	}
	SECTION("the reach is the start's travel at v_max for one tick more than its age")
	{
		const glm::vec3 start(100.f, 0.f, 100.f);
		starts.approve(3u, 1000u, start);
		const float limit = static_cast<float>(reach.metresPerTick * 6.0);
		CHECK(starts.place(3u, start + glm::vec3(limit * 1.001f, 0.f, 0.f), 1005u, reach).kind == ogbWorld::StartPlacement::FirstHeld);
		CHECK(starts.place(3u, start + glm::vec3(0.f, 0.f, -limit * 0.999f), 1005u, reach).kind
			== ogbWorld::StartPlacement::OwnedAfterHold);
	}
	SECTION("a hold ends at the start budget, so a state that stays away is counted where it is displayed")
	{
		const glm::vec3 start(164.172f, 2.141f, 94.821f);
		const glm::vec3 away(0.f, -0.003f, 0.f);
		starts.approve(4u, 100u, start);
		CHECK(starts.place(4u, away, 105u, reach).kind == ogbWorld::StartPlacement::FirstHeld);
		CHECK(closeTo(starts.place(4u, away, 100u + reach.budgetTicks, reach).position, start));
		const ogbWorld::Placement expired = starts.place(4u, away, 101u + reach.budgetTicks, reach);
		CHECK(closeTo(expired.position, away));
		CHECK(expired.kind == ogbWorld::StartPlacement::ExpiredHold);
		CHECK(expired.heldTicks == reach.budgetTicks - 4u);
	}
	SECTION("a start within reach of the sim origin counts the origin")
	{
		const glm::vec3 start(1.f, 0.f, 1.f);
		const glm::vec3 emptySlot(0.f, -0.003f, 0.f);
		starts.approve(5u, 100u, start);
		CHECK(starts.place(5u, emptySlot, 105u, reach).kind == ogbWorld::StartPlacement::Displayed);
	}
	SECTION("an id without a start, or whose start the snapshot's absence dropped, is counted where it is displayed")
	{
		const glm::vec3 origin(0.f, 0.f, 0.f);
		CHECK(starts.place(6u, origin, 10u, reach).kind == ogbWorld::StartPlacement::Displayed);
		starts.approve(7u, 100u, glm::vec3(164.f, 2.f, 94.f));
		CHECK(starts.appeared(7u).first);
		starts.keepPresent([](uint32_t) { return false; });
		CHECK_FALSE(starts.started(7u));
		CHECK(starts.place(7u, origin, 105u, reach).kind == ogbWorld::StartPlacement::Displayed);
	}
}

namespace
{
constexpr double kTestAnchor = 29952.0;
constexpr double kAnchorsUpTo100Km[] = { 0.0, kTestAnchor, -kTestAnchor, 99968.0, -99968.0 };

ogb_world_manifest anchoredManifest(double x, double y, double z)
{
	ogb_world_manifest manifest = terrainManifest(64u);
	manifest.anchor[0] = x;
	manifest.anchor[1] = y;
	manifest.anchor[2] = z;
	return manifest;
}

ogb_status worldIdentityStatus(const ogb_world_manifest& manifest)
{
	std::uint8_t identity[32] = {};
	return ogb_world_identity(&manifest, identity);
}

ogb_status configWorldIdentityStatus(const ogb_peer_config& config, const ogb_world_manifest& manifest)
{
	std::uint8_t identity[32] = {};
	return ogb_peer_config_world_identity(&config, &manifest, identity);
}

ogb_status createWorldStatus(const ogb_peer_config& config, const ogb_world_manifest& manifest)
{
	ogb_peer* peer = nullptr;
	const ogb_status status = ogb_peer_create_world(&config, &manifest, &peer);
	if (peer != nullptr)
		CHECK(ogb_peer_destroy(peer) == OGB_OK);
	return status;
}
} // namespace

TEST_CASE("OgbWorld.AnAnchorThatIsNotChunkAlignedIntegerMetresIsRefusedWithBadAnchor", "[ogb]")
{
	const ogb_peer_config config = authorityConfig();
	for (const double x : kAnchorsUpTo100Km)
	{
		for (const double y : { 0.0, -3.0, 250.0 })
		{
			INFO("anchor " << x << "," << y << "," << -x);
			const ogb_world_manifest manifest = anchoredManifest(x, y, -x);
			CHECK(worldIdentityStatus(manifest) == OGB_OK);
			CHECK(configWorldIdentityStatus(config, manifest) == OGB_OK);
			CHECK(createWorldStatus(config, manifest) == OGB_OK);
		}
	}
	const double nan = std::numeric_limits<double>::quiet_NaN();
	const double infinity = std::numeric_limits<double>::infinity();
	const struct
	{
		const char* what;
		double      x;
		double      y;
		double      z;
	} refused[] = {
		{ "x off the chunk grid", kTestAnchor + 32.0, 0.0, kTestAnchor },
		{ "z off the chunk grid", kTestAnchor, 0.0, kTestAnchor + 1.0 },
		{ "x not integer", kTestAnchor + 0.5, 0.0, kTestAnchor },
		{ "y not integer", kTestAnchor, 0.25, kTestAnchor },
		{ "x NaN", nan, 0.0, 0.0 },
		{ "y infinite", 0.0, infinity, 0.0 },
		{ "z infinite", 0.0, 0.0, -infinity },
		{ "x beyond 2^24 m", 16777216.0 + 64.0, 0.0, 0.0 },
		{ "y beyond 2^24 m", 0.0, 16777217.0, 0.0 },
	};
	for (const auto& bad : refused)
	{
		INFO(bad.what);
		const ogb_world_manifest manifest = anchoredManifest(bad.x, bad.y, bad.z);
		CHECK(worldIdentityStatus(manifest) == OGB_BAD_ANCHOR);
		CHECK(configWorldIdentityStatus(config, manifest) == OGB_BAD_ANCHOR);
		ogb_peer* peer = reinterpret_cast<ogb_peer*>(0x1);
		CHECK(ogb_peer_create_world(&config, &manifest, &peer) == OGB_BAD_ANCHOR);
		CHECK(peer == nullptr);
	}

	ogb_world_manifest offsetLattice = anchoredManifest(32.0, 0.0, 0.0);
	CHECK(worldIdentityStatus(offsetLattice) == OGB_BAD_ANCHOR);
	offsetLattice.lattice_origin_x = 32.0;
	CHECK(worldIdentityStatus(offsetLattice) == OGB_OK);
	offsetLattice.anchor[0] = 64.0;
	CHECK(worldIdentityStatus(offsetLattice) == OGB_BAD_ANCHOR);

	ogb_world_manifest farOrigin = anchoredManifest(0.0, 0.0, 0.0);
	farOrigin.lattice_origin_x = -16777216.0;
	CHECK(worldIdentityStatus(farOrigin) == OGB_OK);
	farOrigin.lattice_origin_x = -(16777216.0 + 64.0);
	CHECK(worldIdentityStatus(farOrigin) == OGB_BAD_ANCHOR);
	CHECK(configWorldIdentityStatus(config, farOrigin) == OGB_BAD_ANCHOR);
	CHECK(createWorldStatus(config, farOrigin) == OGB_BAD_ANCHOR);

	ogb_world_manifest halfSpacing = anchoredManifest(32.0, 0.0, -96.0);
	halfSpacing.spacing = 0.5f;
	CHECK(worldIdentityStatus(halfSpacing) == OGB_OK);
	halfSpacing.anchor[2] = -16.0;
	CHECK(worldIdentityStatus(halfSpacing) == OGB_BAD_ANCHOR);
}

TEST_CASE("OgbWorld.AWorldWhoseMinimumHeightLiesMoreThan500MetresBelowTheAnchorsDatumIsRefused", "[ogb]")
{
	const ogb_peer_config config = authorityConfig();
	const auto statusOf = [&](float minHeight, double anchorY)
	{
		ogb_world_manifest manifest = anchoredManifest(kTestAnchor, anchorY, kTestAnchor);
		manifest.min_height = minHeight;
		manifest.max_height = std::max(minHeight, 8.f);
		const ogb_status identity = worldIdentityStatus(manifest);
		CHECK(configWorldIdentityStatus(config, manifest) == identity);
		CHECK(createWorldStatus(config, manifest) == identity);
		return identity;
	};
	CHECK(statusOf(-500.f, 0.0) == OGB_OK);
	CHECK(statusOf(-500.25f, 0.0) == OGB_WORLD_TOO_DEEP);
	CHECK(statusOf(-8.f, 492.0) == OGB_OK);
	CHECK(statusOf(-8.f, 493.0) == OGB_WORLD_TOO_DEEP);
	CHECK(statusOf(-1000.f, -500.0) == OGB_OK);
	CHECK(statusOf(-1001.f, -500.0) == OGB_WORLD_TOO_DEEP);
}

TEST_CASE("OgbWorld.ASpawnPointBeyondTheAnchorRangeIsRefusedAtStart", "[ogb]")
{
	ogb_world_manifest farAnchor = anchoredManifest(kTestAnchor, 0.0, kTestAnchor);
	ogb_peer_config atTheOrigin = authorityConfig();
	setSpawnPoints(atTheOrigin, { { 20.f, 3.f, 20.f } });
	CHECK(worldIdentityStatus(farAnchor) == OGB_OK);
	CHECK(configWorldIdentityStatus(atTheOrigin, farAnchor) == OGB_BEYOND_ANCHOR_RANGE);
	ogb_peer* peer = reinterpret_cast<ogb_peer*>(0x1);
	CHECK(ogb_peer_create_world(&atTheOrigin, &farAnchor, &peer) == OGB_BEYOND_ANCHOR_RANGE);
	CHECK(peer == nullptr);

	const float x = static_cast<float>(kTestAnchor);
	const auto statusOf = [&](float range, float offsetX)
	{
		ogb_world_manifest manifest = farAnchor;
		manifest.anchor_range_metres = range;
		ogb_peer_config config = authorityConfig();
		setSpawnPoints(config, { { x + 20.f, 3.f, x + 20.f }, { x + offsetX, 0.f, x } });
		const ogb_status identity = configWorldIdentityStatus(config, manifest);
		CHECK(createWorldStatus(config, manifest) == identity);
		return identity;
	};
	CHECK(statusOf(0.f, 3999.f) == OGB_OK);
	CHECK(statusOf(0.f, 4001.f) == OGB_BEYOND_ANCHOR_RANGE);
	CHECK(statusOf(4000.f, -4001.f) == OGB_BEYOND_ANCHOR_RANGE);
	CHECK(statusOf(100.f, 99.f) == OGB_OK);
	CHECK(statusOf(100.f, 101.f) == OGB_BEYOND_ANCHOR_RANGE);
	CHECK(statusOf(20000.f, 15000.f) == OGB_OK);
}

TEST_CASE("OgbWorld.ChunkOffsetsAreExactInFloatWithin64ChunksOfAnAnchorUpTo100Km", "[ogb]")
{
	for (const double spacing : { 1.0, 1.0 + 1.0 / 65536.0 })
	{
		for (const double anchorX : kAnchorsUpTo100Km)
		{
			const double anchorZ = -anchorX;
			ogbWorld::Lattice lattice;
			lattice.cells = 64u;
			lattice.spacing = static_cast<float>(spacing);
			REQUIRE(static_cast<double>(lattice.spacing) == spacing);
			const double chunk = lattice.chunkMetres();
			const std::int32_t anchorCx = static_cast<std::int32_t>(std::round(anchorX / 64.0));
			const std::int32_t anchorCz = static_cast<std::int32_t>(std::round(anchorZ / 64.0));
			lattice.originX = anchorX - static_cast<double>(anchorCx) * chunk;
			lattice.originZ = anchorZ - static_cast<double>(anchorCz) * chunk;
			lattice.anchor = WorldAnchor{ glm::dvec3(anchorX, 0.0, anchorZ) };
			const StaticBatchGrid grid = lattice.grid();
			std::uint32_t inexact = 0u;
			std::uint32_t inexactBounds = 0u;
			for (std::int32_t dx = -64; dx <= 64; ++dx)
			{
				for (std::int32_t dz = -64; dz <= 64; ++dz)
				{
					const glm::vec3 corner = lattice.chunkCorner(anchorCx + dx, anchorCz + dz);
					inexact += static_cast<double>(corner.x) != static_cast<double>(dx) * chunk ? 1u : 0u;
					inexact += static_cast<double>(corner.z) != static_cast<double>(dz) * chunk ? 1u : 0u;
					inexact += corner.y != 0.f ? 1u : 0u;
					if (spacing == 1.0)
					{
						const StaticStreamBatch batch = grid.batch(anchorCx + dx, anchorCz + dz, GridSlotAssigner{ 8u });
						inexactBounds += batch.boundsMin.x != corner.x || batch.boundsMin.z != corner.z ? 1u : 0u;
					}
				}
			}
			INFO("spacing " << spacing << " anchor " << anchorX << ",0," << anchorZ);
			CHECK(inexact == 0u);
			CHECK(inexactBounds == 0u);
		}
	}
}

TEST_CASE("OgbWorld.APoseRoundTripsWorldToSimToWorldWithinOneUlpOfTheSimValue", "[ogb]")
{
	std::uint32_t simRoundTrips = 0u;
	std::uint32_t worldRoundTrips = 0u;
	std::uint32_t samples = 0u;
	for (const double anchorX : kAnchorsUpTo100Km)
	{
		const WorldAnchor anchor{ glm::dvec3(anchorX, 17.0, -anchorX) };
		for (std::int32_t step = -4000; step <= 4000; ++step)
		{
			const float sim = static_cast<float>(step) * 1.0001f + 0.123456f;
			const glm::vec3 local(sim, -0.5f * sim, 0.25f * sim);
			const glm::dvec3 world = anchor.toWorld(local);
			simRoundTrips += anchor.toSim(world) == local ? 1u : 0u;
			const glm::dvec3 worldIn = world + glm::dvec3(1.0e-4 * static_cast<double>(step % 7), 0.0, -3.0e-5);
			const glm::vec3 simOfWorld = anchor.toSim(worldIn);
			const glm::dvec3 back = anchor.toWorld(simOfWorld);
			bool within = true;
			for (int axis = 0; axis < 3; ++axis)
			{
				const float s = simOfWorld[axis];
				const double ulp = static_cast<double>(std::nextafter(std::fabs(s), std::numeric_limits<float>::infinity()) - std::fabs(s));
				within = within && std::fabs(back[axis] - worldIn[axis]) <= ulp;
			}
			worldRoundTrips += within ? 1u : 0u;
			++samples;
		}
	}
	CHECK(simRoundTrips == samples);
	CHECK(worldRoundTrips == samples);
}

TEST_CASE("OgbWorld.HeightsAndTheGridAreRebasedOnTheAnchorsDatum", "[ogb]")
{
	ogbWorld::Lattice lattice;
	lattice.cells = 16u;
	lattice.minY = -2.f;
	lattice.maxY = 2.f;
	lattice.anchor = WorldAnchor{ glm::dvec3(kTestAnchor, 250.0, -kTestAnchor) };
	CHECK(lattice.simHeight(251.5f) == 1.5f);
	CHECK(lattice.simHeight(-2.f) == -252.f);
	const StaticBatchGrid grid = lattice.grid();
	CHECK(grid.minY == -252.f);
	CHECK(grid.maxY == -248.f);
	CHECK(grid.originX == -static_cast<float>(kTestAnchor));
	CHECK(grid.originZ == static_cast<float>(kTestAnchor));
	ogbWorld::Chunk chunk = flatChunk(1875, -1870);
	chunk.heights.assign(17u * 17u, 251.25f);
	chunk.heights.back() = -1.75f;
	const StaticWorldDescription batch = ogbWorld::heightFieldBatch(lattice, chunk, CollisionCategories::single(0u), CollisionCategories{ 1u });
	REQUIRE(batch.shapes.size() == 1u);
	const StaticShapeDescriptor& descriptor = batch.shapes.front();
	const StaticHeightField& field = std::get<StaticHeightField>(descriptor.shape);
	CHECK(field.heights.front() == 1.25f);
	CHECK(field.heights.back() == -251.75f);
	CHECK(descriptor.localToWorld[3][0] == 48.f);
	CHECK(descriptor.localToWorld[3][1] == 0.f);
	CHECK(descriptor.localToWorld[3][2] == 32.f);
}

TEST_CASE("OgbWorld.TheAnchorRangeCountsEachOutwardCrossingOnce", "[ogb]")
{
	worldAnchorRange::Crossings range(100.0);
	const auto at = [](std::uint32_t simId, float x) { return worldAnchorRange::CountedBody{ simId, glm::vec3(x, 0.f, 0.f) }; };
	const auto crossings = [&](std::vector<worldAnchorRange::CountedBody> bodies)
	{
		std::vector<std::uint32_t> ids;
		for (const worldAnchorRange::RangeCrossing& crossing : range.frame(bodies))
			ids.push_back(crossing.simId);
		return ids;
	};
	using Ids = std::vector<std::uint32_t>;
	CHECK(crossings({ at(1u, 10.f), at(2u, -100.f) }) == Ids{});
	CHECK(crossings({ at(1u, 100.5f), at(2u, -100.f) }) == Ids{ 1u });
	CHECK(crossings({ at(1u, 300.f), at(2u, -100.f) }) == Ids{});
	CHECK(crossings({ at(1u, 50.f), at(2u, -101.f) }) == Ids{ 2u });
	CHECK(crossings({ at(1u, 150.f), at(2u, -101.f) }) == Ids{ 1u });
	CHECK(crossings({ at(2u, -101.f) }) == Ids{});
	CHECK(crossings({ at(1u, 150.f), at(2u, -101.f), at(3u, 0.f) }) == Ids{ 1u });
	const std::vector<worldAnchorRange::CountedBody> diagonal{ worldAnchorRange::CountedBody{ 4u, glm::vec3(60.f, 80.f, 1.f) } };
	const std::vector<worldAnchorRange::RangeCrossing> distance = range.frame(diagonal);
	REQUIRE(distance.size() == 1u);
	CHECK(std::fabs(distance.front().distance - std::sqrt(60.0 * 60.0 + 80.0 * 80.0 + 1.0)) < 1e-9);
	CHECK(range.beyond(glm::vec3(100.f, 0.f, 0.f)) == false);
	CHECK(range.beyond(glm::vec3(0.f, 0.f, -100.01f)) == true);
}

TEST_CASE("OgbWorld.AtTheAnchorRangeBoundaryThePointAtTheLimitIsInsideAndOneMetreFartherIsBeyond", "[ogb]")
{
	using BoundaryRange = worldAnchorRange::Crossings;
	using BoundaryBody = worldAnchorRange::CountedBody;
	const ogb_world_manifest farAnchor = anchoredManifest(kTestAnchor, 0.0, kTestAnchor);
	const float anchor = static_cast<float>(kTestAnchor);
	const auto startStatus = [&](float range, const glm::vec3& offset)
	{
		ogb_world_manifest manifest = farAnchor;
		manifest.anchor_range_metres = range;
		ogb_peer_config config = authorityConfig();
		setSpawnPoints(config, { { anchor + 20.f, 3.f, anchor + 20.f }, { anchor + offset.x, offset.y, anchor + offset.z } });
		const ogb_status identity = configWorldIdentityStatus(config, manifest);
		CHECK(createWorldStatus(config, manifest) == identity);
		return identity;
	};
	for (const float range : { 0.f, 4000.f, 100.f })
	{
		const float limit = range == 0.f ? 4000.f : range;
		INFO("range " << range << ", limit " << limit);
		const glm::vec3 diagonal(limit * 3.f / 5.f, 0.f, limit * 4.f / 5.f);
		for (const glm::vec3& axis : { glm::vec3(1.f, 0.f, 0.f), glm::vec3(0.f, 0.f, -1.f), glm::vec3(0.f, 1.f, 0.f) })
		{
			INFO("axis (" << axis.x << ", " << axis.y << ", " << axis.z << ")");
			CHECK(startStatus(range, axis * (limit - 1.f)) == OGB_OK);
			CHECK(startStatus(range, axis * limit) == OGB_OK);
			CHECK(startStatus(range, axis * (limit + 1.f)) == OGB_BEYOND_ANCHOR_RANGE);
		}
		CHECK(startStatus(range, diagonal) == OGB_OK);

		BoundaryRange running(static_cast<double>(limit));
		CHECK(running.beyond(glm::vec3(limit - 1.f, 0.f, 0.f)) == false);
		CHECK(running.beyond(glm::vec3(0.f, 0.f, -limit)) == false);
		CHECK(running.beyond(diagonal) == false);
		CHECK(running.beyond(glm::vec3(0.f, limit + 1.f, 0.f)) == true);
		const std::vector<BoundaryBody> atTheLimit{ BoundaryBody{ 1u, glm::vec3(limit, 0.f, 0.f) },
			BoundaryBody{ 2u, glm::vec3(0.f, 0.f, -(limit - 1.f)) }, BoundaryBody{ 3u, diagonal } };
		CHECK(running.frame(atTheLimit).empty());
		const std::vector<BoundaryBody> oneMetreOut{ BoundaryBody{ 1u, glm::vec3(limit + 1.f, 0.f, 0.f) },
			BoundaryBody{ 2u, glm::vec3(0.f, 0.f, -limit) }, BoundaryBody{ 3u, glm::vec3(0.f, limit + 1.f, 0.f) } };
		const auto crossings = running.frame(oneMetreOut);
		REQUIRE(crossings.size() == 2u);
		CHECK(crossings[0].simId == 1u);
		CHECK(crossings[0].distance == static_cast<double>(limit) + 1.0);
		CHECK(crossings[1].simId == 3u);
		CHECK(crossings[1].distance == static_cast<double>(limit) + 1.0);
	}
}

TEST_CASE("OgbWorld.AWorldOfMoreThan4096SlotsIsRefused", "[ogb]")
{
	LogCapture log;
	ogb_peer_config config = authorityConfig();
	setSpawnPoints(config, { { 20.f, 3.f, 20.f } });
	ogb_world_manifest manifest = terrainManifest(5u);
	manifest.spacing = 0.25f;
	manifest.margin_ticks = 5u;
	manifest.grid_k = 7u;
	CHECK(configWorldIdentityStatus(config, manifest) == OGB_OK);
	CHECK(createWorldStatus(config, manifest) == OGB_OK);
	const std::vector<std::string> worlds = log.matching("[Terrain.World]");
	REQUIRE(worlds.size() == 1u);
	CHECK(worlds.front().find(" K=7 slots=4082 ") != std::string::npos);
	CHECK(worlds.front().ends_with(" reserved=4033"));
	CHECK(log.count("[StaticStream.Guard]") == 1u);
	CHECK(log.matching("[StaticStream.Guard]").front().find(" G=27.830 ") != std::string::npos);
	CHECK(log.matching("[StaticStream.Guard]").front().find(" target=28.750 ") != std::string::npos);

	manifest.grid_k = 8u;
	CHECK(configWorldIdentityStatus(config, manifest) == OGB_INVALID_ARGUMENT);
	CHECK(createWorldStatus(config, manifest) == OGB_INVALID_ARGUMENT);
	CHECK(log.count("[Terrain.World]") == 1u);

	ogb_world_manifest extreme = terrainManifest(1u);
	extreme.spacing = 0.25f;
	extreme.client_lead_ticks = 600u;
	extreme.input_delay_ticks = 600u;
	extreme.margin_ticks = 600u;
	const auto t0 = std::chrono::steady_clock::now();
	CHECK(configWorldIdentityStatus(config, extreme) == OGB_INVALID_ARGUMENT);
	const auto t1 = std::chrono::steady_clock::now();
	CHECK(createWorldStatus(config, extreme) == OGB_INVALID_ARGUMENT);
	const auto t2 = std::chrono::steady_clock::now();
	std::printf("[ogbWorldSlots] extreme manifest refused: ogb_peer_config_world_identity %.3f ms, ogb_peer_create_world %.3f ms\n",
		std::chrono::duration<double, std::milli>(t1 - t0).count(), std::chrono::duration<double, std::milli>(t2 - t1).count());
}
