// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCapi-rationale.md · docs/OgbCapi-guards.md

#if defined(_MSC_VER) && !defined(__clang__)
#if !defined(_M_FP_PRECISE) || defined(_M_FP_CONTRACT) || defined(_M_FP_FAST) || defined(_M_FP_STRICT)
#error "og_brawler_capi must compile with /fp:precise and nothing else, as Unreal's FPSemantics = Precise does"
#endif
#endif
#if defined(__AVX__) || defined(__AVX2__) || defined(__AVX512F__)
#error "og_brawler_capi must compile with no /arch flag, as Unreal's modules do (no MinCpuArchX64)"
#endif
#if !defined(NDEBUG)
#error "og_brawler_capi builds as Release only (NDEBUG): Jolt's class layouts follow NDEBUG, and Rust links the release CRT"
#endif
#if !defined(OG_CHECKS_LIVE)
#error "og_brawler_capi defines OG_CHECKS_LIVE: a failed OG_CHECK prints and exits 3 instead of compiling out under NDEBUG"
#endif

#include "og_brawler.h"

#include <array>
#include <bit>
#include <chrono>
#include <cinttypes>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "BrawlerBevyTraits.h"
#include "OgbWorldStream.h"
#include "glm/gtc/matrix_transform.hpp"
#include "OGBrawler/BrawlerJoinScreen.h"
#include "OGBrawler/CollisionCategoryConstants.h"
#include "OGBrawler/LocalPlayers/BrawlerLocalPlayers.h"
#include "OGBrawler/SessionConstants.h"
#include "OGBrawler/SimCharacterId.h"
#include "OGNet/Backend/BsdDatagramBackend.h"
#include "OGNet/Endpoint/EndpointConfig.h"
#include "OGSimNet/SimNetLocalPlayers.h"
#include "OGSimNet/SimNetRoster.h"
#include "OGSimSession/SessionEngine.h"
#include "OGSimSession/SessionTypes.h"
#include "OGSimulation/SimulationFrame.h"
#include "OGSimulation/StaticGeometry.h"
#include "OGSimulation/StaticStreamPolicy.h"
#include "OGSimulationJolt/JoltDeterminismFingerprint.h"
#include "OGSimulationJolt/JoltRuntime.h"

#if defined(JPH_USE_AVX) || defined(JPH_USE_AVX2) || defined(JPH_USE_AVX512) || defined(JPH_USE_FMADD)
#error "Jolt is configured for AVX or FMA here; Unreal's Jolt is not"
#endif

static_assert(OGB_ABI_VERSION == 0u, "og_brawler.h is ABI version 0: og-brawler-bevy task 4 fixed its surface");
static_assert(OGB_MAX_SPAWN_POINTS == brawlerRingout::kMaxSpawnPoints,
	"ogb_peer_config holds as many spawn points as og-brawler's ring-out spawn table has slots");
static_assert(sizeof(ogb_peer_config::spawn_points) / sizeof(ogb_peer_config::spawn_points[0]) == OGB_MAX_SPAWN_POINTS,
	"ogb_peer_config::spawn_points has OGB_MAX_SPAWN_POINTS rows");
static_assert(sizeof(ogb_peer_config::build_identity_seed) == OGB_WORLD_IDENTITY_BYTES
		&& sizeof(ognet::EndpointConfig::buildIdentity) == OGB_WORLD_IDENTITY_BYTES,
	"the build-identity seed and og-net's buildIdentity are both 32 bytes");
static_assert(OGB_MAX_BRAWLERS == 8u, "a session holds at most 8 brawlers (og-brawler-bevy A26, the user's ruling)");
static_assert(static_cast<uint32_t>(ognet::DisconnectReason::ServerKeyMismatch) + 1u == OGB_DISCONNECT_SERVER_KEY_MISMATCH,
	"OGB_DISCONNECT_* is og-net's DisconnectReason plus one, so OGB_DISCONNECT_NONE can be 0");
static_assert(OGB_MAX_BRAWLERS == static_cast<uint32_t>(og::brawler::session::hardPlayerCeiling),
	"max_players ranges 1..OGB_MAX_BRAWLERS, og-brawler's hardPlayerCeiling, which BrawlerSeatPolicy checks again");
static_assert(OGB_MAX_LOCAL_PLAYERS == brawlerLocalPlayers::kLocalPlayerCount
		&& OGB_MAX_LOCAL_PLAYERS == static_cast<uint32_t>(og::brawler::session::maxLocalPlayersPerClient),
	"ogb_peer_local_players writes one entry per LocalPlayerSet index, and max_local_players_per_connection ranges "
	"1..OGB_MAX_LOCAL_PLAYERS, og-brawler's maxLocalPlayersPerClient");
static_assert(OGB_MAX_LOCAL_PLAYERS <= ogsimnet::kRosterMaxLocalIndex + 1u && OGB_MAX_BRAWLERS <= kMaxSimulatableSlots,
	"the desk's LocalPlayerAdmissionConfig accepts every max_local_players_per_connection and max_players the ABI accepts");
static_assert(OGB_LOCAL_PLAYER_ABSENT == static_cast<uint32_t>(brawlerLocalPlayers::State::Absent)
		&& OGB_LOCAL_PLAYER_REQUESTED == static_cast<uint32_t>(brawlerLocalPlayers::State::Requested)
		&& OGB_LOCAL_PLAYER_LIVE == static_cast<uint32_t>(brawlerLocalPlayers::State::Live)
		&& OGB_LOCAL_PLAYER_LEAVING == static_cast<uint32_t>(brawlerLocalPlayers::State::Leaving),
	"OGB_LOCAL_PLAYER_* states are og-brawler's LocalPlayerSet states, value for value");
static_assert(OGB_LOCAL_PLAYER_JOIN == static_cast<uint32_t>(brawlerLocalPlayers::Op::Join)
		&& OGB_LOCAL_PLAYER_LEAVE == static_cast<uint32_t>(brawlerLocalPlayers::Op::Leave),
	"OGB_LOCAL_PLAYER_JOIN and _LEAVE are og-brawler's Op values, which are the wire's");
static_assert(OGB_REFUSAL_NOT_SUPPORTED == static_cast<uint32_t>(brawlerLocalPlayers::Refusal::NotSupported)
		&& OGB_REFUSAL_INDEX_OUT_OF_RANGE == static_cast<uint32_t>(brawlerLocalPlayers::Refusal::IndexOutOfRange)
		&& OGB_REFUSAL_ALREADY_SEATED == static_cast<uint32_t>(brawlerLocalPlayers::Refusal::AlreadySeated)
		&& OGB_REFUSAL_NOT_SEATED == static_cast<uint32_t>(brawlerLocalPlayers::Refusal::NotSeated)
		&& OGB_REFUSAL_SESSION_FULL == static_cast<uint32_t>(brawlerLocalPlayers::Refusal::SessionFull)
		&& OGB_REFUSAL_PRIMARY_STAYS == static_cast<uint32_t>(brawlerLocalPlayers::Refusal::PrimaryStays)
		&& OGB_REFUSAL_SPAWN_FAILED == static_cast<uint32_t>(brawlerLocalPlayers::Refusal::SpawnFailed)
		&& OGB_REFUSAL_NONE == 0u,
	"OGB_REFUSAL_* are og-brawler's Refusal values, and 0 is no refusal yet");
static_assert(brawlerJoinScreen::kLocalCoopKeyNames.addPlayer.data()[brawlerJoinScreen::kLocalCoopKeyNames.addPlayer.size()] == '\0'
		&& brawlerJoinScreen::kLocalCoopKeyNames.removePlayer.data()[brawlerJoinScreen::kLocalCoopKeyNames.removePlayer.size()] == '\0',
	"ogb_local_coop_key_names hands out og-brawler's two key names as C strings, so each view ends at its literal's NUL");

namespace ogbLocalPlayerMap
{
constexpr brawlerLocalPlayers::Refusal refusalOf(ogsimnet::LocalPlayerRefusal reason)
{
	switch (reason)
	{
	case ogsimnet::LocalPlayerRefusal::NotSupported: return brawlerLocalPlayers::Refusal::NotSupported;
	case ogsimnet::LocalPlayerRefusal::IndexOutOfRange: return brawlerLocalPlayers::Refusal::IndexOutOfRange;
	case ogsimnet::LocalPlayerRefusal::AlreadySeated: return brawlerLocalPlayers::Refusal::AlreadySeated;
	case ogsimnet::LocalPlayerRefusal::NotSeated: return brawlerLocalPlayers::Refusal::NotSeated;
	case ogsimnet::LocalPlayerRefusal::SessionFull: return brawlerLocalPlayers::Refusal::SessionFull;
	case ogsimnet::LocalPlayerRefusal::PrimaryStays: return brawlerLocalPlayers::Refusal::PrimaryStays;
	case ogsimnet::LocalPlayerRefusal::SpawnFailed: return brawlerLocalPlayers::Refusal::SpawnFailed;
	}
	return brawlerLocalPlayers::Refusal::NotSupported;
}

constexpr brawlerLocalPlayers::Op opOf(ogsimnet::LocalPlayerOp op)
{
	return op == ogsimnet::LocalPlayerOp::Leave ? brawlerLocalPlayers::Op::Leave : brawlerLocalPlayers::Op::Join;
}

constexpr ogsimnet::LocalPlayerOp wireOpOf(brawlerLocalPlayers::Op op)
{
	return op == brawlerLocalPlayers::Op::Leave ? ogsimnet::LocalPlayerOp::Leave : ogsimnet::LocalPlayerOp::Join;
}

static_assert(refusalOf(ogsimnet::LocalPlayerRefusal::NotSupported) == brawlerLocalPlayers::Refusal::NotSupported,
	"refusalOf maps og-sim-net's NotSupported to og-brawler's NotSupported");
static_assert(refusalOf(ogsimnet::LocalPlayerRefusal::IndexOutOfRange) == brawlerLocalPlayers::Refusal::IndexOutOfRange,
	"refusalOf maps og-sim-net's IndexOutOfRange to og-brawler's IndexOutOfRange");
static_assert(refusalOf(ogsimnet::LocalPlayerRefusal::AlreadySeated) == brawlerLocalPlayers::Refusal::AlreadySeated,
	"refusalOf maps og-sim-net's AlreadySeated to og-brawler's AlreadySeated");
static_assert(refusalOf(ogsimnet::LocalPlayerRefusal::NotSeated) == brawlerLocalPlayers::Refusal::NotSeated,
	"refusalOf maps og-sim-net's NotSeated to og-brawler's NotSeated");
static_assert(refusalOf(ogsimnet::LocalPlayerRefusal::SessionFull) == brawlerLocalPlayers::Refusal::SessionFull,
	"refusalOf maps og-sim-net's SessionFull to og-brawler's SessionFull");
static_assert(refusalOf(ogsimnet::LocalPlayerRefusal::PrimaryStays) == brawlerLocalPlayers::Refusal::PrimaryStays,
	"refusalOf maps og-sim-net's PrimaryStays to og-brawler's PrimaryStays");
static_assert(refusalOf(ogsimnet::LocalPlayerRefusal::SpawnFailed) == brawlerLocalPlayers::Refusal::SpawnFailed,
	"refusalOf maps og-sim-net's SpawnFailed to og-brawler's SpawnFailed");
static_assert(opOf(ogsimnet::LocalPlayerOp::Join) == brawlerLocalPlayers::Op::Join
		&& opOf(ogsimnet::LocalPlayerOp::Leave) == brawlerLocalPlayers::Op::Leave
		&& wireOpOf(brawlerLocalPlayers::Op::Join) == ogsimnet::LocalPlayerOp::Join
		&& wireOpOf(brawlerLocalPlayers::Op::Leave) == ogsimnet::LocalPlayerOp::Leave,
	"opOf and wireOpOf map Join to Join and Leave to Leave, both ways");
} // namespace ogbLocalPlayerMap

namespace
{
using ogbCapi::Entity;
using ogbCapi::Game;
using ogbCapi::Host;
using ogbCapi::StdTraits;

struct BackendToken
{
	char     text[32];
	uint32_t length;
};

BackendToken computeBackendToken()
{
	JoltRuntime& runtime = JoltRuntime::acquire(nullptr);
	const uint64_t value = determinismFingerprint(runtime).value();
	JoltRuntime::release();

	BackendToken token{};
	const int written = std::snprintf(token.text, sizeof(token.text), "jolt:%016" PRIx64, value);
	token.length = written > 0 ? static_cast<uint32_t>(written) : 0u;
	return token;
}

const BackendToken& backendToken()
{
	static const BackendToken token = computeBackendToken();
	return token;
}

struct LogSink
{
	std::mutex mutex;
	ogb_log_fn fn = nullptr;
	void*      ctx = nullptr;
};

LogSink& logSink()
{
	static LogSink sink;
	return sink;
}

uint32_t levelOf(const char* line)
{
	if (std::strncmp(line, "[Error]", 7) == 0)
		return OGB_LOG_ERROR;
	if (std::strncmp(line, "[Warning]", 9) == 0)
		return OGB_LOG_WARNING;
	return OGB_LOG_INFO;
}

void forwardLine(const char* line)
{
	if (line == nullptr)
		return;
	LogSink& sink = logSink();
	const std::lock_guard<std::mutex> lock(sink.mutex);
	if (sink.fn != nullptr)
		sink.fn(sink.ctx, levelOf(line), line);
}

class ShippedNetcodeConfig
{
public:
	std::optional<int32_t> readInt(const char* key) const
	{
		const auto found = m_values.find(key);
		return found != m_values.end() ? std::optional<int32_t>(std::stoi(found->second)) : std::nullopt;
	}

	std::optional<double> readDouble(const char* key) const
	{
		const auto found = m_values.find(key);
		return found != m_values.end() ? std::optional<double>(std::stod(found->second)) : std::nullopt;
	}

	std::optional<std::string> readString(const char* key) const
	{
		const auto found = m_values.find(key);
		return found != m_values.end() ? std::optional<std::string>(found->second) : std::nullopt;
	}

private:
	std::map<std::string, std::string> m_values{ { "RelayDelayFloorTicks", "6" }, { "ResimTriggerPolicy", "OnDisagreement" },
		{ "RedundancyFrames", "3" }, { "RelayResendEntries", "2" }, { "ClockDilation", "On" }, { "ClockDilationSetpoint", "Common" } };
};

static_assert(ogsession::ConfigSource<ShippedNetcodeConfig>, "the ABI's netcode config is og-sim-session's ConfigSource");

constexpr uint32_t kIdentityMagic   = 0x4942474Fu;
constexpr uint32_t kIdentityVersion = 1u;
constexpr uint64_t kFnvOffset       = 0xcbf29ce484222325ull;
constexpr uint64_t kFnvPrime        = 0x100000001b3ull;

class IdentityBytes
{
public:
	void u8(uint8_t value) { m_bytes.push_back(value); }

	void u32(uint32_t value)
	{
		for (int shift = 0; shift < 32; shift += 8)
			m_bytes.push_back(static_cast<uint8_t>(value >> shift));
	}

	void f32(float value) { u32(std::bit_cast<uint32_t>(value)); }

	void raw(const uint8_t* bytes, std::size_t count) { m_bytes.insert(m_bytes.end(), bytes, bytes + count); }

	std::array<uint8_t, OGB_WORLD_IDENTITY_BYTES> identity() const
	{
		std::array<uint8_t, OGB_WORLD_IDENTITY_BYTES> out{};
		for (uint32_t lane = 0u; lane < 4u; ++lane)
		{
			uint64_t hash = (kFnvOffset ^ lane) * kFnvPrime;
			for (const uint8_t byte : m_bytes)
				hash = (hash ^ byte) * kFnvPrime;
			for (uint32_t index = 0u; index < 8u; ++index)
				out[lane * 8u + index] = static_cast<uint8_t>(hash >> (index * 8u));
		}
		return out;
	}

private:
	std::vector<uint8_t> m_bytes;
};

std::array<uint8_t, OGB_WORLD_IDENTITY_BYTES> worldIdentityOf(const ogb_peer_config& config, const ogb_world_manifest* manifest)
{
	IdentityBytes bytes;
	bytes.u32(kIdentityMagic);
	bytes.u32(kIdentityVersion);
	bytes.raw(config.build_identity_seed, sizeof(config.build_identity_seed));
	const BackendToken& token = backendToken();
	bytes.u32(token.length);
	bytes.raw(reinterpret_cast<const uint8_t*>(token.text), token.length);
	for (const float value : config.floor_half_extents)
		bytes.f32(value);
	for (const float value : config.floor_center)
		bytes.f32(value);
	bytes.u32(config.spawn_point_count);
	for (uint32_t point = 0u; point < config.spawn_point_count; ++point)
	{
		for (const float value : config.spawn_points[point])
			bytes.f32(value);
	}
	// ⛔G-02  docs/OgbCapi-guards.md
	bytes.u8(config.has_kill_plane != 0u ? 1u : 0u);
	bytes.f32(config.has_kill_plane != 0u ? config.kill_plane_height : 0.f);
	if (manifest != nullptr)
	{
		const std::array<uint8_t, OGB_WORLD_IDENTITY_BYTES> world = ogbWorld::worldIdentity(*manifest);
		bytes.u32(ogbWorld::kIdentityMagic);
		bytes.raw(world.data(), world.size());
	}
	return bytes.identity();
}

bool finite3(const float (&values)[3])
{
	return std::isfinite(values[0]) && std::isfinite(values[1]) && std::isfinite(values[2]);
}

constexpr uint32_t kCountersBeforeLocalPlayersBytes = 56u;
static_assert(offsetof(ogb_counters, local_player_requests) == kCountersBeforeLocalPlayersBytes,
	"ogb_peer_counters accepts the 56-byte ogb_counters of the B1 gate, which ends before the local-player counters, and fills "
	"its fields only");
constexpr uint32_t kCountersBeforeTerrainBytes = 80u;
static_assert(offsetof(ogb_counters, chunks_added) == kCountersBeforeTerrainBytes,
	"ogb_peer_counters accepts the 80-byte ogb_counters of the B1b gate, which ends before the terrain counters, and fills its "
	"fields only");
constexpr uint32_t kCountersBeforeAnchorBytes = 104u;
static_assert(offsetof(ogb_counters, anchor_range_crossings) == kCountersBeforeAnchorBytes,
	"ogb_peer_counters accepts the 104-byte ogb_counters of the B2 gate, which ends before the anchor counter, and fills its fields "
	"only");
constexpr uint32_t kReservedWorldListBytes = 8u;
static_assert(offsetof(ogb_world_wanted, chunks) == kReservedWorldListBytes && offsetof(ogb_world_offer, cx) == kReservedWorldListBytes,
	"ogb_world_wanted and ogb_world_offer were version 0's 8-byte reserved prefixes; a caller that passes that size still gets "
	"OGB_NOT_IMPLEMENTED");
constexpr uint32_t kMaxPolicyTicks = 600u;
constexpr uint64_t kHorizonEveryFrames = 500u;
constexpr float kSeamHeightMetres = 1024.f;
constexpr float kDefaultAnchorRangeMetres = 4000.f;
constexpr double kMaxAnchorMetres = 16777216.0;
static_assert(kMaxAnchorMetres == static_cast<double>(1u << 24u) && static_cast<double>(static_cast<float>(kMaxAnchorMetres)) == kMaxAnchorMetres,
	"an anchor component, and its offset from the lattice origin, stays within 2^24 m: every integer up to there is exact in float");
static_assert(offsetof(ogb_world_manifest, anchor_range_metres) == 108u && sizeof(ogb_world_manifest::anchor_range_metres) == 4u,
	"anchor_range_metres is version 0's reserved0 of ogb_world_manifest, same bytes; its 0, every old caller's value, means the "
	"default");

bool inRange(uint32_t value, uint32_t low, uint32_t high)
{
	return value >= low && value <= high;
}

bool finiteDouble(double value)
{
	return std::isfinite(value);
}

bool integerMetres(double value)
{
	return std::isfinite(value) && value == std::trunc(value) && std::fabs(value) <= kMaxAnchorMetres;
}

bool chunkAligned(double anchor, double origin, double chunkMetres)
{
	const double offset = anchor - origin;
	if (!(std::fabs(offset) <= kMaxAnchorMetres))
		return false;
	const double chunks = offset / chunkMetres;
	return chunks == std::trunc(chunks);
}

float anchorRangeOf(const ogb_world_manifest& manifest)
{
	return manifest.anchor_range_metres == 0.f ? kDefaultAnchorRangeMetres : manifest.anchor_range_metres;
}

ogb_status validateManifest(const ogb_world_manifest* manifest)
{
	if (manifest == nullptr)
		return OGB_INVALID_ARGUMENT;
	if (manifest->struct_size != sizeof(ogb_world_manifest))
		return OGB_BAD_SIZE;
	if (manifest->abi_version != OGB_ABI_VERSION)
		return OGB_BAD_VERSION;
	if (!finiteDouble(manifest->lattice_origin_x) || !finiteDouble(manifest->lattice_origin_z))
		return OGB_INVALID_ARGUMENT;
	if (!std::isfinite(manifest->spacing) || !(manifest->spacing > 0.f) || !inRange(manifest->cells_per_chunk, 1u, OGB_MAX_TERRAIN_CELLS))
		return OGB_INVALID_ARGUMENT;
	if (!std::isfinite(manifest->min_height) || !std::isfinite(manifest->max_height) || manifest->min_height > manifest->max_height)
		return OGB_INVALID_ARGUMENT;
	if (manifest->height_encoding == OGB_HEIGHTS_F32)
	{
		if (manifest->u16_scale != 0.0 || manifest->u16_offset != 0.0)
			return OGB_INVALID_ARGUMENT;
	}
	else if (manifest->height_encoding == OGB_HEIGHTS_U16)
	{
		if (!finiteDouble(manifest->u16_scale) || !(manifest->u16_scale > 0.0) || !finiteDouble(manifest->u16_offset))
			return OGB_INVALID_ARGUMENT;
	}
	else
	{
		return OGB_INVALID_ARGUMENT;
	}
	if (!inRange(manifest->grid_k, 1u, OGB_MAX_GRID_K) || !inRange(manifest->bodies_per_slot, 1u, OGB_MAX_BODIES_PER_SLOT))
		return OGB_INVALID_ARGUMENT;
	if (!std::isfinite(manifest->kill_plane_margin) || manifest->kill_plane_margin < 0.f)
		return OGB_INVALID_ARGUMENT;
	if (manifest->client_lead_ticks > kMaxPolicyTicks || manifest->input_delay_ticks > kMaxPolicyTicks
		|| manifest->margin_ticks > kMaxPolicyTicks)
		return OGB_INVALID_ARGUMENT;
	if (!std::isfinite(manifest->anchor_range_metres) || manifest->anchor_range_metres < 0.f)
		return OGB_INVALID_ARGUMENT;
	const double chunkMetres = static_cast<double>(manifest->cells_per_chunk) * static_cast<double>(manifest->spacing);
	if (!integerMetres(manifest->anchor[0]) || !integerMetres(manifest->anchor[1]) || !integerMetres(manifest->anchor[2])
		|| !chunkAligned(manifest->anchor[0], manifest->lattice_origin_x, chunkMetres)
		|| !chunkAligned(manifest->anchor[2], manifest->lattice_origin_z, chunkMetres))
		return OGB_BAD_ANCHOR;
	if (static_cast<double>(manifest->min_height) - manifest->anchor[1] < -static_cast<double>(Game::kParkSnap))
		return OGB_WORLD_TOO_DEEP;
	return OGB_OK;
}

ogb_status validateWorldRange(const ogb_peer_config& config, const ogb_world_manifest& manifest)
{
	const WorldAnchor anchor = ogbWorld::anchorOf(manifest);
	const double limit = static_cast<double>(anchorRangeOf(manifest));
	for (uint32_t point = 0u; point < config.spawn_point_count; ++point)
	{
		const float (&xyz)[3] = config.spawn_points[point];
		const glm::vec3 sim = anchor.toSim(glm::dvec3(xyz[0], xyz[1], xyz[2]));
		if (ogbWorld::anchorDistance(sim) > limit)
			return OGB_BEYOND_ANCHOR_RANGE;
	}
	return OGB_OK;
}

ogb_status checkReservedListPrefix(uint32_t structSize, uint32_t abiVersion, std::size_t fullSize)
{
	if (structSize == kReservedWorldListBytes && abiVersion == OGB_ABI_VERSION)
		return OGB_NOT_IMPLEMENTED;
	if (structSize != fullSize)
		return OGB_BAD_SIZE;
	if (abiVersion != OGB_ABI_VERSION)
		return OGB_BAD_VERSION;
	return OGB_OK;
}

ogb_status validateOfferShape(const ogb_world_offer& offer)
{
	if (offer.cells == 0u || offer.cells > OGB_MAX_TERRAIN_CELLS)
		return OGB_INVALID_ARGUMENT;
	const uint64_t side = static_cast<uint64_t>(offer.cells) + 1u;
	if (static_cast<uint64_t>(offer.sample_count) != side * side)
		return OGB_INVALID_ARGUMENT;
	if (!std::isfinite(offer.spacing) || !(offer.spacing > 0.f))
		return OGB_INVALID_ARGUMENT;
	if (offer.height_encoding == OGB_HEIGHTS_F32)
	{
		if (offer.heights_f32 == nullptr || offer.heights_u16 != nullptr || offer.u16_scale != 0.0 || offer.u16_offset != 0.0)
			return OGB_INVALID_ARGUMENT;
		for (uint32_t sample = 0u; sample < offer.sample_count; ++sample)
		{
			if (!std::isfinite(offer.heights_f32[sample]))
				return OGB_INVALID_ARGUMENT;
		}
	}
	else if (offer.height_encoding == OGB_HEIGHTS_U16)
	{
		if (offer.heights_u16 == nullptr || offer.heights_f32 != nullptr || !finiteDouble(offer.u16_scale) || !(offer.u16_scale > 0.0)
			|| !finiteDouble(offer.u16_offset))
			return OGB_INVALID_ARGUMENT;
	}
	else
	{
		return OGB_INVALID_ARGUMENT;
	}
	if (offer.holes != nullptr)
	{
		for (uint32_t sample = 0u; sample < offer.sample_count; ++sample)
		{
			if (offer.holes[sample] > 1u)
				return OGB_INVALID_ARGUMENT;
		}
	}
	return OGB_OK;
}

bool offerWithinBounds(const ogb_world_offer& offer, const ogb_world_manifest& manifest)
{
	for (uint32_t sample = 0u; sample < offer.sample_count; ++sample)
	{
		const float height = offer.height_encoding == OGB_HEIGHTS_U16
			? ogbWorld::decodeU16(offer.u16_scale, offer.u16_offset, offer.heights_u16[sample])
			: offer.heights_f32[sample];
		if (!(height >= manifest.min_height && height <= manifest.max_height))
			return false;
	}
	return true;
}

bool offerMatchesManifest(const ogb_world_offer& offer, const ogb_world_manifest& manifest)
{
	return offer.cells == manifest.cells_per_chunk && std::bit_cast<uint32_t>(offer.spacing) == std::bit_cast<uint32_t>(manifest.spacing)
		&& offer.height_encoding == manifest.height_encoding
		&& std::bit_cast<uint64_t>(offer.u16_scale) == std::bit_cast<uint64_t>(manifest.u16_scale)
		&& std::bit_cast<uint64_t>(offer.u16_offset) == std::bit_cast<uint64_t>(manifest.u16_offset);
}

double steadySeconds()
{
	return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

ogb_status checkPrefix(uint32_t structSize, uint32_t abiVersion, std::size_t expectedSize)
{
	if (structSize != expectedSize)
		return OGB_BAD_SIZE;
	if (abiVersion != OGB_ABI_VERSION)
		return OGB_BAD_VERSION;
	return OGB_OK;
}

ogb_status validateConfig(const ogb_peer_config* config)
{
	if (config == nullptr)
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status prefix = checkPrefix(config->struct_size, config->abi_version, sizeof(ogb_peer_config)); prefix != OGB_OK)
		return prefix;
	if (config->role != OGB_ROLE_AUTHORITY && config->role != OGB_ROLE_CLIENT)
		return OGB_INVALID_ARGUMENT;
	if (config->role == OGB_ROLE_CLIENT)
	{
		const uint8_t* const ip = config->server_address;
		if (config->server_port == 0u || (ip[0] == 0u && ip[1] == 0u && ip[2] == 0u && ip[3] == 0u))
			return OGB_INVALID_ARGUMENT;
	}
	if (!finite3(config->floor_half_extents) || !finite3(config->floor_center))
		return OGB_INVALID_ARGUMENT;
	for (const float halfExtent : config->floor_half_extents)
	{
		if (!(halfExtent > 0.f))
			return OGB_INVALID_ARGUMENT;
	}
	if (config->spawn_point_count > OGB_MAX_SPAWN_POINTS)
		return OGB_INVALID_ARGUMENT;
	for (uint32_t point = 0u; point < config->spawn_point_count; ++point)
	{
		if (!finite3(config->spawn_points[point]))
			return OGB_INVALID_ARGUMENT;
	}
	if (config->has_kill_plane > 1u || (config->has_kill_plane == 1u && !std::isfinite(config->kill_plane_height)))
		return OGB_INVALID_ARGUMENT;
	if (config->reserved0 != 0u)
		return OGB_INVALID_ARGUMENT;
	if (!inRange(config->max_players, 1u, OGB_MAX_BRAWLERS) || !inRange(config->max_local_players_per_connection, 1u, OGB_MAX_LOCAL_PLAYERS)
		|| config->seat_primary_on_connect > 1u)
		return OGB_INVALID_ARGUMENT;
	return OGB_OK;
}

std::string ipv4Text(const uint8_t (&ip)[4])
{
	char text[16] = {};
	std::snprintf(text, sizeof(text), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
	return text;
}

std::optional<ognet::Address> addressOf(const uint8_t (&ip)[4], uint16_t port)
{
	return ognet::BsdDatagramBackend::resolve(ipv4Text(ip), port);
}

WorldAnchor peerAnchorOf(const ogb_world_manifest* manifest)
{
	return manifest != nullptr ? ogbWorld::anchorOf(*manifest) : WorldAnchor{};
}

glm::vec3 simSpawnPoint(const ogb_peer_config& config, uint32_t point, const WorldAnchor& anchor)
{
	const float (&xyz)[3] = config.spawn_points[point];
	return anchor.toSim(glm::dvec3(xyz[0], xyz[1], xyz[2]));
}

std::optional<float> simKillPlaneOf(const ogb_peer_config& config, const ogb_world_manifest* manifest)
{
	const WorldAnchor anchor = peerAnchorOf(manifest);
	if (config.has_kill_plane != 0u)
		return anchor.toSim(glm::dvec3(anchor.world.x, static_cast<double>(config.kill_plane_height), anchor.world.z)).y;
	if (manifest == nullptr)
		return std::nullopt;
	const double plane = static_cast<double>(manifest->min_height) - static_cast<double>(manifest->kill_plane_margin);
	return anchor.toSim(glm::dvec3(anchor.world.x, plane, anchor.world.z)).y;
}

BrawlerStdGameConfig gameConfigOf(const ogb_peer_config& config, const ogb_world_manifest* manifest)
{
	BrawlerStdGameConfig gameConfig;
	const WorldAnchor anchor = peerAnchorOf(manifest);
	for (uint32_t point = 0u; point < config.spawn_point_count; ++point)
	{
		char name[16] = {};
		std::snprintf(name, sizeof(name), "spawn_%02u", point);
		gameConfig.spawnPlacements.push_back(brawlerRingout::LevelSpawnPoint{ name, simSpawnPoint(config, point, anchor) });
	}
	gameConfig.killPlaneHeight = simKillPlaneOf(config, manifest);
	gameConfig.maxPlayers = static_cast<int>(config.max_players);
	gameConfig.maxLocalPerConnection = static_cast<int>(config.max_local_players_per_connection);
	return gameConfig;
}

ogsession::LocalPlayerAdmissionConfig deskConfigOf(const ogb_peer_config& config)
{
	ogsession::LocalPlayerAdmissionConfig desk;
	desk.maxPerConnection = static_cast<uint8_t>(config.max_local_players_per_connection);
	desk.maxTotal = static_cast<uint8_t>(config.max_players);
	desk.seatPrimaryOnAttach = config.seat_primary_on_connect != 0u;
	return desk;
}

ognet::EndpointConfig endpointConfigOf(const ogb_peer_config& config, const ogb_world_manifest* manifest)
{
	ognet::EndpointConfig endpoint;
	endpoint.role = config.role == OGB_ROLE_AUTHORITY ? ognet::Role::Server : ognet::Role::Client;
	endpoint.bind.port = config.bind_port;
	const std::array<uint8_t, OGB_WORLD_IDENTITY_BYTES> identity = worldIdentityOf(config, manifest);
	std::memcpy(endpoint.buildIdentity.data(), identity.data(), identity.size());
	return endpoint;
}

StaticWorldDescription floorWorldOf(const ogb_peer_config& config, bool streamedTerrain)
{
	if (streamedTerrain)
		return StaticWorldDescription{};
	StaticShapeDescriptor floor;
	floor.shape = StaticBox{ glm::vec3(config.floor_half_extents[0], config.floor_half_extents[1], config.floor_half_extents[2]) };
	floor.localToWorld = glm::translate(glm::mat4(1.f), glm::vec3(config.floor_center[0], config.floor_center[1], config.floor_center[2]));
	floor.categories = CollisionCategories::single(collisionCategory::world);
	floor.blockingCategories = CollisionCategories{ StdTraits::kMappedCategories };
	floor.stableKey = 1u;
	StaticWorldDescription description;
	description.shapes.push_back(floor);
	return description;
}

CollisionCategories terrainCategories()
{
	return CollisionCategories::single(collisionCategory::world);
}

CollisionCategories terrainBlocking()
{
	return CollisionCategories{ StdTraits::kMappedCategories };
}

StaticStreamGuardInputs guardInputsOf(const StdTraits::StaticData& data, const ogb_world_manifest& manifest)
{
	const auto& movement = data.m_movementStaticData;
	StaticStreamGuardInputs inputs;
	inputs.velocityWriters.push_back(StaticStreamVelocityBound{ movement.maxWalkSpeed, 0.f });
	inputs.velocityWriters.push_back(StaticStreamVelocityBound{ movement.dashSpeed, 0.f });
	for (const auto& reaction : data.m_hitReactions)
		inputs.velocityWriters.push_back(StaticStreamVelocityBound{ reaction.knockbackSpeed, 0.f });
	inputs.velocityWriters.push_back(StaticStreamVelocityBound{ data.m_projectileHitOnFlinchReaction.knockbackSpeed, 0.f });
	inputs.velocityWriters.push_back(StaticStreamVelocityBound{ 0.f, movement.terminalFallSpeed });
	inputs.tickSeconds = 1.0 / static_cast<double>(ogbCapi::BrawlerBevyNetConfig::tickFrequencyHz);
	inputs.rollbackWindowTicks = static_cast<uint32_t>(TimeConfig{}.rollbackWindowHardCap);
	inputs.clientLeadTicks = manifest.client_lead_ticks;
	inputs.inputDelayTicks = manifest.input_delay_ticks;
	inputs.marginTicks = manifest.margin_ticks;
	inputs.bodyRadiusMetres = movement.capsuleHalfHeight;
	return inputs;
}

ogbWorld::StreamerSetup streamerSetupOf(const ogb_peer_config& config, const ogb_world_manifest& manifest,
	const StdTraits::StaticData& data)
{
	ogbWorld::StreamerSetup setup;
	setup.lattice = ogbWorld::latticeOf(manifest);
	setup.gridK = manifest.grid_k;
	setup.guard = staticStreamGuard(guardInputsOf(data, manifest));
	const double span = setup.lattice.chunkMetres();
	const double relief = static_cast<double>(manifest.max_height) - static_cast<double>(manifest.min_height);
	const float diagonal = static_cast<float>(std::sqrt(2.0 * span * span + relief * relief));
	setup.ringDepthTicks = JoltTickWorldHostConfig{}.clientRingDepthTicks;
	setup.config = staticStreamConfig(setup.guard, diagonal, static_cast<float>(span), setup.ringDepthTicks);
	for (uint32_t point = 0u; point < config.spawn_point_count; ++point)
		setup.targets.push_back(simSpawnPoint(config, point, setup.lattice.anchor));
	setup.categories = terrainCategories();
	setup.blocking = terrainBlocking();
	return setup;
}

StreamedStaticConfig streamedConfigOf(const ogb_world_manifest& manifest)
{
	StreamedStaticConfig streamed;
	streamed.slots = manifest.grid_k * manifest.grid_k;
	streamed.bodiesPerSlot = manifest.bodies_per_slot;
	streamed.layerKeys.push_back(StreamedStaticLayerKey{ terrainCategories(), terrainBlocking() });
	return streamed;
}

uint32_t disconnectReasonOf(ognet::DisconnectReason reason)
{
	return static_cast<uint32_t>(reason) + 1u;
}
} // namespace

struct ogb_peer
{
	ogsimhoststd::PeerContext                  context{ [](const char* line) { forwardLine(line); } };
	std::thread::id                            frameThread = std::this_thread::get_id();
	ogb_peer_config                            config{};
	uint32_t                                   phase = OGB_PHASE_CREATED;
	uint32_t                                   linkState = OGB_LINK_NONE;
	uint32_t                                   disconnectReason = OGB_DISCONNECT_NONE;
	uint32_t                                   ownSimId = 0u;
	uint64_t                                   frames = 0u;
	uint32_t                                   joined = 0u;
	uint32_t                                   left = 0u;
	brawlerLocalPlayers::LocalPlayerSet        localPlayers;
	std::map<uint32_t, uint8_t>                localIndexOf;
	uint32_t                                   requestsSent = 0u;
	uint32_t                                   refusalsTaken = 0u;
	uint64_t                                   refusalsDropped = 0u;
	uint32_t                                   inputsDropped = 0u;
	StdTraits::StaticData                      prototypeData = StdTraits::makeStaticData();
	std::optional<ogb_world_manifest>          manifest;
	WorldAnchor                                anchor;
	std::optional<ogbWorld::AnchorRange>       anchorRange;
	uint32_t                                   anchorRangeCrossings = 0u;
	std::optional<ogbWorld::Streamer>          world;
	uint32_t                                   offersRefused = 0u;
	std::vector<ogb_world_chunk>               released;
	double                                     worldStartSeconds = 0.0;
	std::map<uint32_t, uint32_t>               backedSince;
	uint32_t                                   horizonLead = 0u;
	uint32_t                                   horizonInputDelay = 0u;
	uint64_t                                   horizonFrames = 0u;
	ogbCapi::StreamedChanges                   streamedChanges;
	std::unique_ptr<ognet::BsdDatagramBackend> backend;
	std::optional<Host>                        host;

	bool isAuthority() const { return config.role == OGB_ROLE_AUTHORITY; }
	bool onFrameThread() const { return std::this_thread::get_id() == frameThread; }
};

namespace
{
ogb_status enter(const ogb_peer* peer)
{
	if (peer == nullptr)
		return OGB_INVALID_ARGUMENT;
	// ⛔G-03  docs/OgbCapi-guards.md
	if (!peer->onFrameThread())
		return OGB_WRONG_THREAD;
	return OGB_OK;
}

void checkMemberOrder()
{
	static_assert(__builtin_offsetof(ogb_peer, context) < __builtin_offsetof(ogb_peer, backend)
			&& __builtin_offsetof(ogb_peer, backend) < __builtin_offsetof(ogb_peer, host),
		"ogb_peer members destruct in REVERSE declaration order. The host's threads write their log lines to the peer's "
		"PeerContext and its endpoint calls the backend until it is destroyed: keep context < backend < host");
	static_assert(__builtin_offsetof(ogb_peer, streamedChanges) < __builtin_offsetof(ogb_peer, host),
		"ogb_peer members destruct in REVERSE declaration order. The host's world host holds a pointer to the peer's "
		"StreamedChanges and drains it on its step thread until it is destroyed: keep streamedChanges < host");
}

template <typename FunctionT>
void forEachListedEntry(ogb_peer& peer, FunctionT&& function)
{
	if (peer.phase == OGB_PHASE_STARTED)
	{
		peer.host->forEachRosterEntry(function);
		return;
	}
	auto* const client = peer.host->lanes().client();
	if (client == nullptr)
		return;
	for (const ogsimnet::RosterEntry& entry : client->roster().entries())
		function(entry);
}

std::optional<uint32_t> ownSimIdOf(ogb_peer& peer)
{
	std::optional<uint32_t> own;
	forEachListedEntry(peer, [&own](const ogsimnet::RosterEntry& entry)
	{
		// ⛔G-07  docs/OgbCapi-guards.md
		if (entry.localIndex == brawlerLocalPlayers::kPrimaryIndex)
			own = entry.simId;
	});
	return own;
}

template <typename... ValuesT>
void logLocalPlayerLine(const char* format, ValuesT... values)
{
	char line[192];
	std::snprintf(line, sizeof(line), format, values...);
	ogsimhoststd::logLine(line);
}

bool sendLocalPlayerRequest(ogb_peer& peer, brawlerLocalPlayers::Op op, uint8_t localIndex)
{
	const std::string_view opName = brawlerLocalPlayers::opName(op);
	if (!peer.host->lanes().sendLocalPlayerRequest(ogbLocalPlayerMap::wireOpOf(op), localIndex))
	{
		logLocalPlayerLine("[Warning][OgbCapi.LocalPlayer] request op=%.*s index=%u not sent: no server connection",
			static_cast<int>(opName.size()), opName.data(), static_cast<unsigned>(localIndex));
		return false;
	}
	++peer.requestsSent;
	logLocalPlayerLine("[OgbCapi.LocalPlayer] request op=%.*s index=%u", static_cast<int>(opName.size()), opName.data(),
		static_cast<unsigned>(localIndex));
	return true;
}

void drainClientConnectionEvents(ogb_peer& peer)
{
	for (const ognet::ConnectionEvent& event : peer.host->endpoint().takeConnectionEvents())
	{
		if (event.kind == ognet::ConnectionEventKind::Connected)
		{
			peer.linkState = OGB_LINK_CONNECTED;
			peer.disconnectReason = OGB_DISCONNECT_NONE;
			const brawlerLocalPlayers::IndexList again = peer.localPlayers.onConnected();
			for (std::size_t index = 0u; index < again.count; ++index)
				sendLocalPlayerRequest(peer, brawlerLocalPlayers::Op::Join, again.indices[index]);
		}
		else if (event.kind == ognet::ConnectionEventKind::Disconnected)
		{
			peer.linkState = OGB_LINK_DISCONNECTED;
			peer.disconnectReason = disconnectReasonOf(event.reason);
			peer.localPlayers.onDisconnected();
		}
	}
}

void countAuthorityConnections(ogb_peer& peer)
{
	for (const ognet::ConnectionEvent& event : peer.host->endpoint().takeConnectionEvents())
	{
		if (event.kind == ognet::ConnectionEventKind::Connected)
			++peer.joined;
		else if (event.kind == ognet::ConnectionEventKind::Disconnected)
			++peer.left;
	}
}

void takeLocalPlayerRefusals(ogb_peer& peer, double now)
{
	peer.host->lanes().takeLocalPlayerRefusals([&peer, now](const ogsimnet::LocalPlayerRefused& refused)
	{
		++peer.refusalsTaken;
		const brawlerLocalPlayers::Op op = ogbLocalPlayerMap::opOf(refused.op);
		const brawlerLocalPlayers::Refusal reason = ogbLocalPlayerMap::refusalOf(refused.reason);
		const std::string_view opName = brawlerLocalPlayers::opName(op);
		const std::string_view reasonName = brawlerLocalPlayers::refusalName(reason);
		logLocalPlayerLine("[OgbCapi.LocalPlayer] refused op=%.*s index=%u reason=%.*s", static_cast<int>(opName.size()), opName.data(),
			static_cast<unsigned>(refused.localIndex), static_cast<int>(reasonName.size()), reasonName.data());
		peer.localPlayers.onRefused(op, refused.localIndex, reason, now);
	});
	if (auto* const clientHost = peer.host->lanes().clientHost())
	{
		const uint64_t dropped = clientHost->localPlayerRefusalsOverflowed();
		if (dropped > peer.refusalsDropped)
		{
			logLocalPlayerLine("[Warning][OgbCapi.LocalPlayer] %llu refusal(s) dropped by the link's full queue, %llu in all",
				static_cast<unsigned long long>(dropped - peer.refusalsDropped), static_cast<unsigned long long>(dropped));
			peer.refusalsDropped = dropped;
		}
	}
}

void listLocalPlayers(ogb_peer& peer)
{
	std::map<uint32_t, uint8_t> listed;
	forEachListedEntry(peer, [&listed](const ogsimnet::RosterEntry& entry)
	{
		if (entry.isLocal())
			listed.emplace(entry.simId, entry.localIndex);
	});
	for (const auto& [simId, index] : peer.localIndexOf)
	{
		if (!listed.contains(simId))
			peer.localPlayers.onRosterRemoved(static_cast<SimCharacterId>(simId));
	}
	for (const auto& [simId, index] : listed)
		peer.localPlayers.onRosterLocal(index, static_cast<SimCharacterId>(simId));
	peer.localIndexOf = std::move(listed);
}

void logLocalPlayerChanges(const std::array<brawlerLocalPlayers::LocalPlayer, brawlerLocalPlayers::kLocalPlayerCount>& before,
	const brawlerLocalPlayers::LocalPlayerSet& set)
{
	for (std::size_t index = 0u; index < before.size(); ++index)
	{
		const brawlerLocalPlayers::LocalPlayer& now = set.players()[index];
		if (now.state == before[index].state && now.simId == before[index].simId)
			continue;
		const std::string_view stateName = brawlerLocalPlayers::stateName(now.state);
		logLocalPlayerLine("[OgbCapi.LocalPlayer] index=%u state=%.*s simId=%u", static_cast<unsigned>(index),
			static_cast<int>(stateName.size()), stateName.data(), static_cast<unsigned>(now.simId));
	}
}

void serviceClientFrame(ogb_peer& peer)
{
	const std::array<brawlerLocalPlayers::LocalPlayer, brawlerLocalPlayers::kLocalPlayerCount> before = peer.localPlayers.players();
	drainClientConnectionEvents(peer);
	takeLocalPlayerRefusals(peer, steadySeconds());
	listLocalPlayers(peer);
	logLocalPlayerChanges(before, peer.localPlayers);
	if (peer.phase == OGB_PHASE_OPENED)
	{
		if (const std::optional<uint32_t> own = ownSimIdOf(peer))
			peer.ownSimId = *own;
		return;
	}
	peer.host->adoptRoster([&peer](uint32_t) { return StdTraits::makeSimulatable(peer.prototypeData); },
		[&peer](uint32_t simId) { return peer.host->mailboxProvider(simId); });
}

void stopHost(ogb_peer& peer)
{
	peer.host->close();
	peer.host->stopSession();
	peer.phase = OGB_PHASE_STOPPED;
}

template <typename... ValuesT>
void logWorldLine(const char* format, ValuesT... values)
{
	char line[320];
	std::snprintf(line, sizeof(line), format, values...);
	ogsimhoststd::logLine(line);
}

void postWorldReport(ogb_peer& peer, const ogbWorld::FrameReport& report, uint32_t tick)
{
	for (const ogbWorld::Change& change : report.changes)
	{
		const bool add = change.op == ogbWorld::ChangeOp::Add;
		peer.streamedChanges.post(ogbCapi::StreamedChange{ add, change.batch.slot, change.shapes });
		logWorldLine("[Terrain.Chunk] op=%s coord=%d,%d slot=%u hash=0x%016llx tick=%u nearest=%.3f", add ? "add" : "remove",
			gridBatchX(change.batch.key), gridBatchZ(change.batch.key), change.batch.slot, static_cast<unsigned long long>(change.hash),
			tick, static_cast<double>(change.nearest));
	}
	for (const ogbWorld::Late& late : report.lateOnsets)
	{
		logWorldLine("[Warning][Terrain.Late] coord=%d,%d slot=%u tick=%u nearest=%.3f", gridBatchX(late.batch.key),
			gridBatchZ(late.batch.key), late.batch.slot, tick, static_cast<double>(late.nearest));
	}
	for (const StaticStreamCollision& collision : report.collisionOnsets)
	{
		logWorldLine("[Warning][Terrain.SlotCollision] coord=%d,%d slot=%u holder=%d,%d tick=%u", gridBatchX(collision.refused.key),
			gridBatchZ(collision.refused.key), collision.refused.slot, gridBatchX(collision.holder), gridBatchZ(collision.holder), tick);
	}
	peer.released.clear();
	for (const StaticStreamBatch& batch : report.released)
		peer.released.push_back(peer.world->setup().lattice.chunkOf(gridBatchX(batch.key), gridBatchZ(batch.key)));
}

uint32_t policyTickOf(ogb_peer& peer)
{
	if (peer.isAuthority())
	{
		const double elapsed = std::max(0.0, steadySeconds() - peer.worldStartSeconds);
		return static_cast<uint32_t>(elapsed * static_cast<double>(ogbCapi::BrawlerBevyNetConfig::tickFrequencyHz));
	}
	if (const auto* const snapshot = peer.host->runtime().getDisplaySnapshot())
		return snapshot->clock.predictionTick;
	return 0u;
}

template <typename SnapshotT>
std::optional<uint32_t> authorityAgreed(const SnapshotT& snapshot, uint32_t simId)
{
	const auto* const entry = snapshot.find(simId);
	if (entry == nullptr)
		return std::nullopt;
	const uint32_t newest = snapshot.clock.predictionTick;
	for (uint32_t back = 0u; back < ogsession::kSessionDisplayWindowTicks && back <= newest; ++back)
	{
		// ⛔G-11  docs/OgbCapi-guards.md
		if (entry->applied.slotProvenance(newest - back) == SlotStateProvenance::AuthorityAgreedKeptPrediction)
			return newest - back;
	}
	return std::nullopt;
}

void noteHorizon(ogb_peer& peer)
{
	const auto* const snapshot = peer.host->runtime().getDisplaySnapshot();
	if (snapshot == nullptr)
		return;
	const DisplayClockReading& clock = snapshot->clock;
	if (clock.authorityTick > 0u && clock.predictionTick >= clock.authorityTick)
		peer.horizonLead = std::max(peer.horizonLead, clock.predictionTick - clock.authorityTick);
	if (snapshot->tier.clientEffectiveInputDelayTicks > 0)
		peer.horizonInputDelay = std::max(peer.horizonInputDelay, static_cast<uint32_t>(snapshot->tier.clientEffectiveInputDelayTicks));
	if (++peer.horizonFrames % kHorizonEveryFrames == 0u)
	{
		logWorldLine("[Terrain.Horizon] lead=%u inputDelay=%u configuredLead=%u configuredInputDelay=%u tick=%u", peer.horizonLead,
			peer.horizonInputDelay, peer.manifest->client_lead_ticks, peer.manifest->input_delay_ticks, clock.predictionTick);
		peer.horizonLead = 0u;
		peer.horizonInputDelay = 0u;
	}
}

void countBody(ogb_peer& peer, std::map<uint32_t, uint32_t>& counted, uint32_t simId, const glm::vec3& position, uint32_t tick,
	std::optional<uint32_t> agreed, std::vector<ogbWorld::CountedBody>& bodies)
{
	if (const auto known = peer.backedSince.find(simId); known != peer.backedSince.end())
	{
		counted.emplace(simId, known->second);
	}
	else
	{
		counted.emplace(simId, tick);
		char agreedText[16] = "none";
		if (agreed.has_value())
			std::snprintf(agreedText, sizeof(agreedText), "%u", *agreed);
		logWorldLine("[Terrain.Body] simId=%u counted tick=%u x=%.3f y=%.3f z=%.3f agreed=%s", simId, tick,
			static_cast<double>(position.x), static_cast<double>(position.y), static_cast<double>(position.z), agreedText);
	}
	bodies.push_back(ogbWorld::CountedBody{ simId, position });
}

std::vector<ogbWorld::CountedBody> policyBodies(ogb_peer& peer, uint32_t tick)
{
	std::vector<ogbWorld::CountedBody> bodies;
	std::map<uint32_t, uint32_t> counted;
	if (peer.isAuthority())
	{
		for (const auto& [simId, pose] : peer.host->renderSink().poses())
		{
			if (pose.applied)
				countBody(peer, counted, simId, pose.position, tick, std::nullopt, bodies);
		}
	}
	// ⛔G-08  docs/OgbCapi-guards.md
	else if (const auto* const snapshot = peer.host->runtime().getDisplaySnapshot())
	{
		for (std::size_t index = 0u; index < snapshot->entryCount; ++index)
		{
			const auto& entry = snapshot->entries[index];
			const std::optional<uint32_t> agreed = authorityAgreed(*snapshot, entry.simId);
			// ⛔G-09  docs/OgbCapi-guards.md
			if (!peer.backedSince.contains(entry.simId) && !agreed.has_value())
				continue;
			const glm::vec3 position = entry.vizState.getState().template get<brawlerMovementSimulation::State>().bodyState.position;
			countBody(peer, counted, entry.simId, position, tick, agreed, bodies);
		}
	}
	peer.backedSince = std::move(counted);
	return bodies;
}

void serviceWorld(ogb_peer& peer)
{
	if (!peer.world.has_value() || !peer.world->started())
		return;
	const uint32_t tick = policyTickOf(peer);
	const std::vector<ogbWorld::CountedBody> counted = policyBodies(peer, tick);
	std::vector<glm::vec3> bodies;
	bodies.reserve(counted.size());
	for (const ogbWorld::CountedBody& body : counted)
		bodies.push_back(body.position);
	for (const ogbWorld::RangeCrossing& crossing : peer.anchorRange->frame(counted))
	{
		++peer.anchorRangeCrossings;
		logWorldLine("[Warning][Anchor.Range] simId=%u distance=%.3f limit=%.3f tick=%u", crossing.simId, crossing.distance,
			peer.anchorRange->limitMetres(), tick);
	}
	postWorldReport(peer, peer.world->frame(tick, bodies), tick);
	peer.streamedChanges.drainOnOwnerThread();
	if (!peer.isAuthority())
		noteHorizon(peer);
}

void logWorldStart(const ogb_peer& peer)
{
	const ogbWorld::StreamerSetup& setup = peer.world->setup();
	const ogb_world_manifest& manifest = *peer.manifest;
	const float killPlane = simKillPlaneOf(peer.config, &manifest).value_or(0.f);
	logWorldLine("[Terrain.World] role=%s cells=%u spacing=%.3f origin=%.3f,%.3f heights=%.3f..%.3f encoding=%s K=%u slots=%u "
		"bodiesPerSlot=%u targets=%zu startSet=%zu killPlane=%.3f",
		peer.isAuthority() ? "authority" : "client", manifest.cells_per_chunk, static_cast<double>(manifest.spacing),
		manifest.lattice_origin_x, manifest.lattice_origin_z, static_cast<double>(manifest.min_height),
		static_cast<double>(manifest.max_height), manifest.height_encoding == OGB_HEIGHTS_U16 ? "u16" : "f32", manifest.grid_k,
		peer.world->slotCount(), manifest.bodies_per_slot, setup.targets.size(), peer.world->wanted().size(),
		static_cast<double>(killPlane));
	HostLine guardLine;
	ogsimhoststd::logLine(formatStaticStreamGuardLine(guardLine, setup.guard, setup.config));
	const float reach = std::max(std::fabs(setup.lattice.simHeight(manifest.min_height)), std::fabs(setup.lattice.simHeight(manifest.max_height)));
	if (reach > kSeamHeightMetres)
	{
		logWorldLine("[Warning][Terrain.Seam] heights reach %.1f m from the anchor's datum; above %.0f m a float32 height step exceeds 0.1 mm, so "
			"neighbouring chunks' shared edges can differ by more (og-simulation-jolt's per-shape range)", static_cast<double>(reach),
			static_cast<double>(kSeamHeightMetres));
	}
}

ogb_status checkLocalIndex(uint32_t localIndex)
{
	return localIndex < OGB_MAX_LOCAL_PLAYERS ? OGB_OK : OGB_INVALID_ARGUMENT;
}

ogb_status checkInputRole(const ogb_peer& peer)
{
	// ⛔G-05  docs/OgbCapi-guards.md
	return peer.isAuthority() ? OGB_WRONG_ROLE : OGB_OK;
}

ogb_status checkClientRole(const ogb_peer& peer)
{
	return peer.isAuthority() ? OGB_WRONG_ROLE : OGB_OK;
}

ogb_status checkRequestable(const ogb_peer& peer)
{
	if (peer.phase != OGB_PHASE_OPENED && peer.phase != OGB_PHASE_STARTED)
		return OGB_BAD_STATE;
	return peer.linkState == OGB_LINK_CONNECTED ? OGB_OK : OGB_NOT_CONNECTED;
}
} // namespace

extern "C" uint32_t ogb_abi_version(void)
{
	return OGB_ABI_VERSION;
}

extern "C" uint32_t ogb_backend_token(char* out, uint32_t capacity)
{
	const BackendToken& token = backendToken();
	if (out != nullptr && capacity > 0u)
	{
		const uint32_t copied = token.length < capacity - 1u ? token.length : capacity - 1u;
		std::memcpy(out, token.text, copied);
		out[copied] = '\0';
	}
	return token.length;
}

extern "C" void ogb_set_log_sink(ogb_log_fn fn, void* ctx)
{
	LogSink& sink = logSink();
	const std::lock_guard<std::mutex> lock(sink.mutex);
	sink.fn = fn;
	sink.ctx = fn != nullptr ? ctx : nullptr;
}

extern "C" ogb_status ogb_peer_config_init(ogb_peer_config* config, uint32_t role)
{
	if (config == nullptr || (role != OGB_ROLE_AUTHORITY && role != OGB_ROLE_CLIENT))
		return OGB_INVALID_ARGUMENT;
	*config = ogb_peer_config{};
	config->struct_size = sizeof(ogb_peer_config);
	config->abi_version = OGB_ABI_VERSION;
	config->role = role;
	config->bind_port = role == OGB_ROLE_AUTHORITY ? 7777u : 0u;
	config->server_port = 7777u;
	config->server_address[0] = 127u;
	config->server_address[3] = 1u;
	config->floor_half_extents[0] = 15.f;
	config->floor_half_extents[1] = 0.5f;
	config->floor_half_extents[2] = 15.f;
	config->floor_center[1] = -0.5f;
	config->max_players = OGB_MAX_BRAWLERS;
	config->max_local_players_per_connection = OGB_MAX_LOCAL_PLAYERS;
	config->seat_primary_on_connect = 1u;
	return OGB_OK;
}

extern "C" ogb_status ogb_peer_config_identity(const ogb_peer_config* config, uint8_t out_identity[32])
{
	if (out_identity == nullptr)
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status valid = validateConfig(config); valid != OGB_OK)
		return valid;
	const std::array<uint8_t, OGB_WORLD_IDENTITY_BYTES> identity = worldIdentityOf(*config, nullptr);
	std::memcpy(out_identity, identity.data(), identity.size());
	return OGB_OK;
}

extern "C" ogb_status ogb_peer_config_world_identity(const ogb_peer_config* config, const ogb_world_manifest* manifest,
	uint8_t out_identity[32])
{
	if (out_identity == nullptr)
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status valid = validateConfig(config); valid != OGB_OK)
		return valid;
	if (const ogb_status valid = validateManifest(manifest); valid != OGB_OK)
		return valid;
	if (const ogb_status range = validateWorldRange(*config, *manifest); range != OGB_OK)
		return range;
	const std::array<uint8_t, OGB_WORLD_IDENTITY_BYTES> identity = worldIdentityOf(*config, manifest);
	std::memcpy(out_identity, identity.data(), identity.size());
	return OGB_OK;
}

namespace
{
ogb_status createPeer(const ogb_peer_config* config, const ogb_world_manifest* manifest, ogb_peer** out_peer)
{
	if (out_peer == nullptr)
		return OGB_INVALID_ARGUMENT;
	*out_peer = nullptr;
	if (const ogb_status valid = validateConfig(config); valid != OGB_OK)
		return valid;
	if (manifest != nullptr)
	{
		if (const ogb_status valid = validateManifest(manifest); valid != OGB_OK)
			return valid;
		if (const ogb_status range = validateWorldRange(*config, *manifest); range != OGB_OK)
			return range;
	}
	const std::optional<ognet::Address> bindAddress = addressOf(config->bind_address, 0u);
	if (!bindAddress.has_value())
		return OGB_INVALID_ARGUMENT;
	checkMemberOrder();
	ogb_peer* const peer = new (std::nothrow) ogb_peer();
	if (peer == nullptr)
		return OGB_OPEN_FAILED;
	peer->config = *config;
	peer->localPlayers = brawlerLocalPlayers::LocalPlayerSet(static_cast<int>(config->max_players));
	const ogsimhoststd::PeerScope scope(peer->context);
	peer->anchor = peerAnchorOf(manifest);
	char range[32] = "none";
	if (manifest != nullptr)
		std::snprintf(range, sizeof(range), "%.3f", static_cast<double>(anchorRangeOf(*manifest)));
	logWorldLine("[Anchor] world=(%.3f,%.3f,%.3f) role=%s range=%s", peer->anchor.world.x, peer->anchor.world.y, peer->anchor.world.z,
		peer->isAuthority() ? "authority" : "client", range);
	if (manifest != nullptr)
	{
		peer->manifest = *manifest;
		peer->anchorRange.emplace(static_cast<double>(anchorRangeOf(*manifest)));
		peer->world.emplace(streamerSetupOf(*config, *manifest, peer->prototypeData));
		peer->streamedChanges.configure(streamedConfigOf(*manifest));
	}
	const ognet::Role role = peer->isAuthority() ? ognet::Role::Server : ognet::Role::Client;
	peer->backend = std::make_unique<ognet::BsdDatagramBackend>(ogsimhoststd::udpBackendOptions(role, *bindAddress));
	ogbCapi::t_capturingChanges = &peer->streamedChanges;
	peer->host.emplace(*peer->backend, endpointConfigOf(*config, manifest), gameConfigOf(*config, manifest));
	ogbCapi::t_capturingChanges = nullptr;
	if (peer->world.has_value())
		logWorldStart(*peer);
	*out_peer = peer;
	return OGB_OK;
}
} // namespace

extern "C" ogb_status ogb_peer_create(const ogb_peer_config* config, ogb_peer** out_peer)
{
	return createPeer(config, nullptr, out_peer);
}

extern "C" ogb_status ogb_peer_create_world(const ogb_peer_config* config, const ogb_world_manifest* manifest, ogb_peer** out_peer)
{
	if (manifest == nullptr)
	{
		if (out_peer != nullptr)
			*out_peer = nullptr;
		return OGB_INVALID_ARGUMENT;
	}
	return createPeer(config, manifest, out_peer);
}

extern "C" ogb_status ogb_peer_open(ogb_peer* peer)
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	if (peer->phase != OGB_PHASE_CREATED)
		return OGB_BAD_STATE;
	const ogsimhoststd::PeerScope scope(peer->context);
	std::optional<ognet::Address> server;
	if (!peer->isAuthority())
	{
		server = addressOf(peer->config.server_address, peer->config.server_port);
		if (!server.has_value())
			return OGB_INVALID_ARGUMENT;
	}
	if (!peer->host->open(server))
		return OGB_OPEN_FAILED;
	peer->phase = OGB_PHASE_OPENED;
	peer->linkState = peer->isAuthority() ? OGB_LINK_NONE : OGB_LINK_CONNECTING;
	return OGB_OK;
}

extern "C" ogb_status ogb_peer_start_session(ogb_peer* peer)
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	if (peer->phase == OGB_PHASE_CREATED)
		return OGB_BAD_STATE;
	// ⛔G-04  docs/OgbCapi-guards.md
	if (peer->phase != OGB_PHASE_OPENED)
		return OGB_ALREADY_STARTED;
	const ogsimhoststd::PeerScope scope(peer->context);
	if (!peer->isAuthority())
	{
		const std::optional<uint32_t> own = ownSimIdOf(*peer);
		if (!own.has_value() || !peer->host->lanes().client()->heldClockSample().has_value())
			return OGB_NOT_READY;
		peer->ownSimId = *own;
	}
	if (peer->world.has_value())
	{
		if (!peer->world->startReady())
			return OGB_NOT_READY;
		peer->worldStartSeconds = steadySeconds();
		postWorldReport(*peer, peer->world->start(0u), 0u);
	}
	// ⛔G-06  docs/OgbCapi-guards.md
	peer->host->startSession(ShippedNetcodeConfig{}, floorWorldOf(peer->config, peer->world.has_value()), deskConfigOf(peer->config));
	peer->streamedChanges.drainOnOwnerThread();
	if (!peer->isAuthority())
	{
		peer->host->addEntity(Entity{ peer->ownSimId, kInvalidSimConnection, true, StdTraits::makeSimulatable(peer->prototypeData),
			peer->host->mailboxProvider(peer->ownSimId) });
	}
	peer->phase = OGB_PHASE_STARTED;
	return OGB_OK;
}

extern "C" ogb_status ogb_peer_frame(ogb_peer* peer, double frame_delta_seconds)
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	if (!std::isfinite(frame_delta_seconds) || frame_delta_seconds < 0.0)
		return OGB_INVALID_ARGUMENT;
	if (peer->phase != OGB_PHASE_OPENED && peer->phase != OGB_PHASE_STARTED)
		return OGB_BAD_STATE;
	const ogsimhoststd::PeerScope scope(peer->context);
	if (peer->isAuthority())
		countAuthorityConnections(*peer);
	peer->host->frame(frame_delta_seconds);
	if (!peer->isAuthority())
		serviceClientFrame(*peer);
	if (peer->phase == OGB_PHASE_STARTED)
		serviceWorld(*peer);
	++peer->frames;
	return OGB_OK;
}

extern "C" ogb_status ogb_peer_stop(ogb_peer* peer)
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	if (peer->phase != OGB_PHASE_OPENED && peer->phase != OGB_PHASE_STARTED)
		return OGB_BAD_STATE;
	const ogsimhoststd::PeerScope scope(peer->context);
	stopHost(*peer);
	return OGB_OK;
}

extern "C" ogb_status ogb_peer_destroy(ogb_peer* peer)
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	{
		const ogsimhoststd::PeerScope scope(peer->context);
		if (peer->phase == OGB_PHASE_OPENED || peer->phase == OGB_PHASE_STARTED)
			stopHost(*peer);
		peer->host.reset();
		peer->backend.reset();
	}
	delete peer;
	return OGB_OK;
}

extern "C" ogb_status ogb_peer_info_get(ogb_peer* peer, ogb_peer_info* out_info)
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	if (out_info == nullptr)
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status prefix = checkPrefix(out_info->struct_size, out_info->abi_version, sizeof(ogb_peer_info)); prefix != OGB_OK)
		return prefix;
	ogb_peer_info info{};
	info.struct_size = sizeof(ogb_peer_info);
	info.abi_version = OGB_ABI_VERSION;
	info.role = peer->config.role;
	info.phase = peer->phase;
	info.link_state = peer->linkState;
	info.disconnect_reason = peer->disconnectReason;
	if (peer->phase != OGB_PHASE_CREATED)
	{
		if (const std::optional<ognet::Address> local = peer->backend->localAddress())
			info.bound_port = local->port;
	}
	info.own_sim_id = peer->ownSimId;
	*out_info = info;
	return OGB_OK;
}

extern "C" ogb_status ogb_peer_counters(ogb_peer* peer, ogb_counters* out_counters)
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	if (out_counters == nullptr)
		return OGB_INVALID_ARGUMENT;
	const uint32_t size = out_counters->struct_size == kCountersBeforeLocalPlayersBytes ? kCountersBeforeLocalPlayersBytes
		: out_counters->struct_size == kCountersBeforeTerrainBytes                     ? kCountersBeforeTerrainBytes
		: out_counters->struct_size == kCountersBeforeAnchorBytes                      ? kCountersBeforeAnchorBytes
		                                                                               : static_cast<uint32_t>(sizeof(ogb_counters));
	if (const ogb_status prefix = checkPrefix(out_counters->struct_size, out_counters->abi_version, size); prefix != OGB_OK)
		return prefix;
	ogb_counters counters{};
	counters.struct_size = size;
	counters.abi_version = OGB_ABI_VERSION;
	counters.frames = peer->frames;
	peer->host->core().forEachRegisteredId([&counters](uint32_t) { ++counters.brawlers_registered; });
	counters.registration_refusals = peer->host->refusals();
	counters.connections_joined = peer->joined;
	counters.connections_left = peer->left;
	if (peer->phase == OGB_PHASE_STARTED)
	{
		if (const auto* const snapshot = peer->host->runtime().getDisplaySnapshot())
		{
			counters.prediction_tick = snapshot->clock.predictionTick;
			counters.authority_tick = snapshot->clock.authorityTick;
			counters.clock_stalls = snapshot->clock.events.stallCount;
			counters.clock_skips = snapshot->clock.events.skipCount;
			counters.clock_hard_resyncs = snapshot->clock.events.hardResyncCount;
		}
	}
	counters.local_player_requests = peer->requestsSent;
	counters.local_player_refusals = peer->refusalsTaken;
	counters.local_player_refusals_dropped = static_cast<uint32_t>(peer->refusalsDropped);
	counters.local_inputs_dropped = peer->inputsDropped;
	if (peer->isAuthority() && peer->phase == OGB_PHASE_STARTED)
	{
		if (const ogsession::SessionAuthorityPlayers* const desk = peer->host->runtime().authorityPlayers())
			counters.seats_free = desk->seatsFree();
	}
	if (peer->world.has_value())
	{
		const StaticStreamCounts& stream = peer->world->counts();
		counters.chunks_added = stream.added;
		counters.chunks_removed = stream.removed;
		counters.chunks_loaded = peer->world->loadedCount();
		counters.chunks_late = stream.late;
		counters.slot_collisions = stream.collisions;
	}
	counters.offers_refused = peer->offersRefused;
	counters.anchor_range_crossings = peer->anchorRangeCrossings;
	std::memcpy(out_counters, &counters, size);
	return OGB_OK;
}

extern "C" ogb_status ogb_peer_brawlers(ogb_peer* peer, ogb_brawler* out, uint32_t element_size, uint32_t capacity, uint32_t* out_count)
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	if (out_count == nullptr || (out == nullptr && capacity > 0u))
		return OGB_INVALID_ARGUMENT;
	if (element_size != sizeof(ogb_brawler))
		return OGB_BAD_SIZE;
	uint32_t count = 0u;
	peer->host->core().forEachRegisteredId([&](uint32_t simId)
	{
		if (count < capacity)
		{
			uint8_t localIndex = static_cast<uint8_t>(OGB_NO_LOCAL_INDEX);
			if (!peer->isAuthority())
			{
				if (const auto listed = peer->localIndexOf.find(simId); listed != peer->localIndexOf.end())
					localIndex = listed->second;
				else if (simId == peer->ownSimId)
					localIndex = brawlerLocalPlayers::kPrimaryIndex;
			}
			const bool local = localIndex != OGB_NO_LOCAL_INDEX;
			out[count] = ogb_brawler{ simId, localIndex, static_cast<uint8_t>(local ? 1u : 0u), 0u, 0u };
		}
		++count;
	});
	*out_count = count;
	return OGB_OK;
}

extern "C" ogb_status ogb_peer_poses(ogb_peer* peer, ogb_pose* out, uint32_t element_size, uint32_t capacity, uint32_t* out_count)
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	if (out_count == nullptr || (out == nullptr && capacity > 0u))
		return OGB_INVALID_ARGUMENT;
	if (element_size != sizeof(ogb_pose))
		return OGB_BAD_SIZE;
	uint32_t count = 0u;
	for (const auto& [simId, pose] : peer->host->renderSink().poses())
	{
		if (count < capacity)
		{
			ogb_pose& entry = out[count];
			entry = ogb_pose{};
			entry.sim_id = simId;
			entry.flags = (pose.applied ? OGB_POSE_APPLIED : 0u) | (pose.rotation.has_value() ? OGB_POSE_HAS_ROTATION : 0u);
			entry.local[0] = pose.position.x;
			entry.local[1] = pose.position.y;
			entry.local[2] = pose.position.z;
			const glm::quat rotation = pose.rotation.value_or(glm::quat(1.f, 0.f, 0.f, 0.f));
			entry.rotation[0] = rotation.x;
			entry.rotation[1] = rotation.y;
			entry.rotation[2] = rotation.z;
			entry.rotation[3] = rotation.w;
			// ⛔G-13  docs/OgbCapi-guards.md
			const glm::dvec3 world = peer->anchor.toWorld(pose.position);
			entry.world[0] = world.x;
			entry.world[1] = world.y;
			entry.world[2] = world.z;
		}
		++count;
	}
	*out_count = count;
	return OGB_OK;
}

extern "C" ogb_status ogb_peer_anchor(ogb_peer* peer, double out_anchor[3])
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	if (out_anchor == nullptr)
		return OGB_INVALID_ARGUMENT;
	out_anchor[0] = peer->anchor.world.x;
	out_anchor[1] = peer->anchor.world.y;
	out_anchor[2] = peer->anchor.world.z;
	return OGB_OK;
}

extern "C" ogb_status ogb_peer_set_scripted_input(ogb_peer* peer, uint32_t local_index, const ogb_scripted_input* input)
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	if (input == nullptr)
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status prefix = checkPrefix(input->struct_size, input->abi_version, sizeof(ogb_scripted_input)); prefix != OGB_OK)
		return prefix;
	if (const ogb_status index = checkLocalIndex(local_index); index != OGB_OK)
		return index;
	if (!finite3(input->aim_direction) || !finite3(input->move_direction_world) || !std::isfinite(input->move_stick[0])
		|| !std::isfinite(input->move_stick[1]) || input->attack_left > 1u || input->attack_right > 1u || input->reserved0 != 0u)
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status role = checkInputRole(*peer); role != OGB_OK)
		return role;
	if (peer->phase != OGB_PHASE_OPENED && peer->phase != OGB_PHASE_STARTED)
		return OGB_BAD_STATE;
	uint32_t simId = peer->ownSimId;
	if (local_index == brawlerLocalPlayers::kPrimaryIndex)
	{
		if (simId == 0u)
			return OGB_NOT_READY;
	}
	else
	{
		const brawlerLocalPlayers::LocalPlayer& player = peer->localPlayers.players()[local_index];
		if (player.state != brawlerLocalPlayers::State::Live)
		{
			++peer->inputsDropped;
			return OGB_OK;
		}
		simId = static_cast<uint32_t>(player.simId);
	}
	StdTraits::PlayerInput synced = StdTraits::neutralInput();
	synced.aimDirection = glm::vec3(input->aim_direction[0], input->aim_direction[1], input->aim_direction[2]);
	synced.attackLeft = input->attack_left != 0u;
	synced.attackRight = input->attack_right != 0u;
	synced.moveStick = glm::vec2(input->move_stick[0], input->move_stick[1]);
	synced.moveDirectionWorld = glm::vec3(input->move_direction_world[0], input->move_direction_world[1], input->move_direction_world[2]);
	synced.triggeredActionId = input->triggered_action_id;
	synced.flags = input->flags;
	peer->host->postInput(simId, synced);
	return OGB_OK;
}

extern "C" ogb_status ogb_peer_set_controls(ogb_peer* peer, uint32_t local_index, const ogb_controls* controls)
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	if (controls == nullptr)
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status prefix = checkPrefix(controls->struct_size, controls->abi_version, sizeof(ogb_controls)); prefix != OGB_OK)
		return prefix;
	if (const ogb_status index = checkLocalIndex(local_index); index != OGB_OK)
		return index;
	if (const ogb_status role = checkInputRole(*peer); role != OGB_OK)
		return role;
	return OGB_NOT_IMPLEMENTED;
}

extern "C" ogb_status ogb_peer_present(ogb_peer* peer, ogb_present* out_present)
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	if (out_present == nullptr)
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status prefix = checkPrefix(out_present->struct_size, out_present->abi_version, sizeof(ogb_present)); prefix != OGB_OK)
		return prefix;
	return OGB_NOT_IMPLEMENTED;
}

extern "C" ogb_status ogb_humanoid_model(ogb_humanoid_model_data* out_model)
{
	if (out_model == nullptr)
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status prefix = checkPrefix(out_model->struct_size, out_model->abi_version, sizeof(ogb_humanoid_model_data));
		prefix != OGB_OK)
		return prefix;
	return OGB_NOT_IMPLEMENTED;
}

extern "C" ogb_status ogb_palette(ogb_palette_data* out_palette)
{
	if (out_palette == nullptr)
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status prefix = checkPrefix(out_palette->struct_size, out_palette->abi_version, sizeof(ogb_palette_data));
		prefix != OGB_OK)
		return prefix;
	return OGB_NOT_IMPLEMENTED;
}

extern "C" ogb_status ogb_peer_world_wanted(ogb_peer* peer, ogb_world_wanted* out_wanted)
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	if (out_wanted == nullptr)
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status prefix = checkReservedListPrefix(out_wanted->struct_size, out_wanted->abi_version, sizeof(ogb_world_wanted));
		prefix != OGB_OK)
		return prefix;
	if (out_wanted->element_size != sizeof(ogb_world_chunk))
		return OGB_BAD_SIZE;
	if ((out_wanted->chunks == nullptr && out_wanted->capacity > 0u) || out_wanted->reserved0 != 0u)
		return OGB_INVALID_ARGUMENT;
	uint32_t count = 0u;
	if (peer->world.has_value() && peer->phase != OGB_PHASE_STOPPED)
	{
		for (const StaticStreamBatch& batch : peer->world->wanted())
		{
			if (count < out_wanted->capacity)
				out_wanted->chunks[count] = peer->world->setup().lattice.chunkOf(gridBatchX(batch.key), gridBatchZ(batch.key));
			++count;
		}
	}
	out_wanted->count = count;
	return OGB_OK;
}

extern "C" ogb_status ogb_peer_world_released(ogb_peer* peer, ogb_world_released* out_released)
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	if (out_released == nullptr)
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status prefix = checkPrefix(out_released->struct_size, out_released->abi_version, sizeof(ogb_world_released));
		prefix != OGB_OK)
		return prefix;
	if (out_released->element_size != sizeof(ogb_world_chunk))
		return OGB_BAD_SIZE;
	if ((out_released->chunks == nullptr && out_released->capacity > 0u) || out_released->reserved0 != 0u)
		return OGB_INVALID_ARGUMENT;
	const uint32_t count = static_cast<uint32_t>(peer->released.size());
	for (uint32_t index = 0u; index < count && index < out_released->capacity; ++index)
		out_released->chunks[index] = peer->released[index];
	out_released->count = count;
	return OGB_OK;
}

extern "C" ogb_status ogb_peer_world_offer(ogb_peer* peer, const ogb_world_offer* offer)
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	if (offer == nullptr)
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status prefix = checkReservedListPrefix(offer->struct_size, offer->abi_version, sizeof(ogb_world_offer)); prefix != OGB_OK)
		return prefix;
	if (const ogb_status shape = validateOfferShape(*offer); shape != OGB_OK)
		return shape;
	if (peer->phase == OGB_PHASE_STOPPED)
		return OGB_BAD_STATE;
	if (!peer->world.has_value())
		return OGB_NOT_WANTED;
	if (!offerMatchesManifest(*offer, *peer->manifest) || !offerWithinBounds(*offer, *peer->manifest))
		return OGB_INVALID_ARGUMENT;
	const ogsimhoststd::PeerScope scope(peer->context);
	const uint64_t recomputed = ogbWorld::chunkContentHash(*offer);
	if (recomputed != offer->content_hash)
	{
		++peer->offersRefused;
		logWorldLine("[Warning][Terrain.Offer] refused coord=%d,%d reason=hash offered=0x%016llx recomputed=0x%016llx", offer->cx,
			offer->cz, static_cast<unsigned long long>(offer->content_hash), static_cast<unsigned long long>(recomputed));
		return OGB_HASH_MISMATCH;
	}
	if (peer->world->offer(ogbWorld::chunkOfOffer(*offer, recomputed)) != ogbWorld::OfferOutcome::Accepted)
		return OGB_NOT_WANTED;
	return OGB_OK;
}

extern "C" ogb_status ogb_peer_local_player_join(ogb_peer* peer, uint8_t* out_local_index)
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	if (out_local_index == nullptr)
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status role = checkClientRole(*peer); role != OGB_OK)
		return role;
	if (const ogb_status requestable = checkRequestable(*peer); requestable != OGB_OK)
		return requestable;
	const ogsimhoststd::PeerScope scope(peer->context);
	const std::optional<uint8_t> index = peer->localPlayers.joinIndex(steadySeconds());
	if (!index.has_value())
	{
		logLocalPlayerLine("[OgbCapi.LocalPlayer] join not sent: this client already has %u local players",
			static_cast<unsigned>(brawlerLocalPlayers::kLocalPlayerCount));
		return OGB_LOCAL_PLAYER_LIMIT;
	}
	if (!sendLocalPlayerRequest(*peer, brawlerLocalPlayers::Op::Join, *index))
		return OGB_NOT_CONNECTED;
	peer->localPlayers.requestJoin(*index);
	*out_local_index = *index;
	return OGB_OK;
}

extern "C" ogb_status ogb_peer_local_player_leave(ogb_peer* peer, uint8_t* out_local_index)
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	if (out_local_index == nullptr)
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status role = checkClientRole(*peer); role != OGB_OK)
		return role;
	if (const ogb_status requestable = checkRequestable(*peer); requestable != OGB_OK)
		return requestable;
	const std::optional<uint8_t> index = peer->localPlayers.leaveIndex();
	if (!index.has_value())
		return OGB_NO_LOCAL_PLAYER;
	const ogsimhoststd::PeerScope scope(peer->context);
	if (!sendLocalPlayerRequest(*peer, brawlerLocalPlayers::Op::Leave, *index))
		return OGB_NOT_CONNECTED;
	peer->localPlayers.requestLeave(*index);
	*out_local_index = *index;
	return OGB_OK;
}

extern "C" ogb_status ogb_peer_local_player_request(ogb_peer* peer, uint8_t op, uint8_t local_index)
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	if ((op != OGB_LOCAL_PLAYER_JOIN && op != OGB_LOCAL_PLAYER_LEAVE) || local_index >= OGB_MAX_LOCAL_PLAYERS)
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status role = checkClientRole(*peer); role != OGB_OK)
		return role;
	if (const ogb_status requestable = checkRequestable(*peer); requestable != OGB_OK)
		return requestable;
	const ogsimhoststd::PeerScope scope(peer->context);
	const brawlerLocalPlayers::Op setOp = static_cast<brawlerLocalPlayers::Op>(op);
	if (!sendLocalPlayerRequest(*peer, setOp, local_index))
		return OGB_NOT_CONNECTED;
	if (setOp == brawlerLocalPlayers::Op::Join)
		peer->localPlayers.requestJoin(local_index);
	else
		peer->localPlayers.requestLeave(local_index);
	return OGB_OK;
}

extern "C" ogb_status ogb_peer_local_players(ogb_peer* peer, ogb_local_player out[8], uint32_t element_size, uint32_t* out_count)
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	if (out == nullptr || out_count == nullptr)
		return OGB_INVALID_ARGUMENT;
	if (element_size != sizeof(ogb_local_player))
		return OGB_BAD_SIZE;
	if (const ogb_status role = checkClientRole(*peer); role != OGB_OK)
		return role;
	const auto& players = peer->localPlayers.players();
	for (std::size_t index = 0u; index < players.size(); ++index)
	{
		const brawlerLocalPlayers::LocalPlayer& player = players[index];
		out[index] = ogb_local_player{ static_cast<uint32_t>(player.state), static_cast<uint32_t>(player.simId),
			player.lastRefusal.has_value() ? static_cast<uint32_t>(*player.lastRefusal) : OGB_REFUSAL_NONE, player.refusalSerial };
	}
	*out_count = static_cast<uint32_t>(players.size());
	return OGB_OK;
}

extern "C" ogb_status ogb_peer_local_player_notice(ogb_peer* peer, char* out, uint32_t capacity, uint32_t* out_length)
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	if (out_length == nullptr || (out == nullptr && capacity > 0u))
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status role = checkClientRole(*peer); role != OGB_OK)
		return role;
	const std::optional<std::string> notice = peer->localPlayers.notice(steadySeconds());
	const uint32_t length = notice.has_value() ? static_cast<uint32_t>(notice->size()) : 0u;
	if (capacity > 0u)
	{
		const uint32_t copied = length < capacity - 1u ? length : capacity - 1u;
		if (copied > 0u)
			std::memcpy(out, notice->data(), copied);
		out[copied] = '\0';
	}
	*out_length = length;
	return OGB_OK;
}

extern "C" ogb_status ogb_local_coop_key_names(const char** out_add, const char** out_remove)
{
	if (out_add == nullptr || out_remove == nullptr)
		return OGB_INVALID_ARGUMENT;
	*out_add = brawlerJoinScreen::kLocalCoopKeyNames.addPlayer.data();
	*out_remove = brawlerJoinScreen::kLocalCoopKeyNames.removePlayer.data();
	return OGB_OK;
}

extern "C" ogb_status ogb_world_manifest_init(ogb_world_manifest* manifest)
{
	if (manifest == nullptr)
		return OGB_INVALID_ARGUMENT;
	*manifest = ogb_world_manifest{};
	manifest->struct_size = sizeof(ogb_world_manifest);
	manifest->abi_version = OGB_ABI_VERSION;
	manifest->spacing = 1.f;
	manifest->cells_per_chunk = 64u;
	manifest->min_height = -8.f;
	manifest->max_height = 8.f;
	manifest->height_encoding = OGB_HEIGHTS_F32;
	manifest->grid_k = 8u;
	manifest->bodies_per_slot = 1u;
	manifest->kill_plane_margin = 5.f;
	manifest->client_lead_ticks = 6u;
	manifest->input_delay_ticks = 7u;
	manifest->margin_ticks = 4u;
	manifest->anchor_range_metres = kDefaultAnchorRangeMetres;
	return OGB_OK;
}

extern "C" ogb_status ogb_world_identity(const ogb_world_manifest* manifest, uint8_t out_identity[32])
{
	if (out_identity == nullptr)
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status valid = validateManifest(manifest); valid != OGB_OK)
		return valid;
	const std::array<uint8_t, OGB_WORLD_IDENTITY_BYTES> identity = ogbWorld::worldIdentity(*manifest);
	std::memcpy(out_identity, identity.data(), identity.size());
	return OGB_OK;
}

extern "C" ogb_status ogb_world_chunk_hash(const ogb_world_offer* offer, uint64_t* out_hash)
{
	if (offer == nullptr || out_hash == nullptr)
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status prefix = checkPrefix(offer->struct_size, offer->abi_version, sizeof(ogb_world_offer)); prefix != OGB_OK)
		return prefix;
	if (const ogb_status shape = validateOfferShape(*offer); shape != OGB_OK)
		return shape;
	*out_hash = ogbWorld::chunkContentHash(*offer);
	return OGB_OK;
}
