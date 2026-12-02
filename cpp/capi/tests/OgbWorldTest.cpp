// SPDX-License-Identifier: BUSL-1.1
// docs/OgbWorld-rationale.md

#include <catch_amalgamated.hpp>

#include <algorithm>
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
	ogbWorld::AnchorRange range(100.0);
	const auto at = [](std::uint32_t simId, float x) { return ogbWorld::CountedBody{ simId, glm::vec3(x, 0.f, 0.f) }; };
	const auto crossings = [&](std::vector<ogbWorld::CountedBody> bodies)
	{
		std::vector<std::uint32_t> ids;
		for (const ogbWorld::RangeCrossing& crossing : range.frame(bodies))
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
	const std::vector<ogbWorld::CountedBody> diagonal{ ogbWorld::CountedBody{ 4u, glm::vec3(60.f, 80.f, 1.f) } };
	const std::vector<ogbWorld::RangeCrossing> distance = range.frame(diagonal);
	REQUIRE(distance.size() == 1u);
	CHECK(std::fabs(distance.front().distance - std::sqrt(60.0 * 60.0 + 80.0 * 80.0 + 1.0)) < 1e-9);
	CHECK(range.beyond(glm::vec3(100.f, 0.f, 0.f)) == false);
	CHECK(range.beyond(glm::vec3(0.f, 0.f, -100.01f)) == true);
}
