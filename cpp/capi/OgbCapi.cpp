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

#include <algorithm>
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
#include <numbers>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "BrawlerBevyTraits.h"
#include "OgbCamera.h"
#include "OgbControls.h"
#include "OgbHud.h"
#include "OgbPresent.h"
#include "OgbWorldStream.h"
#include "glm/gtc/matrix_transform.hpp"
#include "OGBrawler/BrawlerJoinScreen.h"
#include "OGBrawler/CharacterVisualizationData.h"
#include "OGBrawler/Presentation/BrawlerModel.h"
#include "OGBrawler/Presentation/BrawlerPresentation.h"
#include "OGBrawler/Presentation/VizPalette.h"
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
#include "OGSimulation/WorldAnchorRange.h"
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
static_assert(OGB_PALETTE_TINT_COUNT == static_cast<uint32_t>(vizPalette::kBrawlerPaletteCount)
		&& OGB_PALETTE_VIZ_COLOR_COUNT == vizPalette::kVizColorCount
		&& sizeof(ogb_palette_data::tints) / sizeof(ogb_palette_data::tints[0]) == OGB_PALETTE_TINT_COUNT
		&& sizeof(ogb_palette_data::viz_colors) / sizeof(ogb_palette_data::viz_colors[0]) == OGB_PALETTE_VIZ_COLOR_COUNT,
	"ogb_palette_data holds og-brawler's whole vizPalette: the 10 linear tints and the 15 sRGB8 visualization colours");
static_assert(OGB_POSE_FRAME_LOCAL == brawlerPresentation::kPoseFlagLocal
		&& OGB_POSE_FRAME_SUPPORTED == brawlerPresentation::kPoseFlagSupported
		&& OGB_POSE_FRAME_FROZEN == brawlerPresentation::kPoseFlagFrozen,
	"OGB_POSE_FRAME_* are og-brawler's BrawlerPoseFrame flags, bit for bit");
static_assert(OGB_CAMERA_SOLO == static_cast<uint32_t>(brawlerControlsHud::CameraView::Solo) + 1u
		&& OGB_CAMERA_SHARED == static_cast<uint32_t>(brawlerControlsHud::CameraView::Shared) + 1u,
	"OGB_CAMERA_SOLO and OGB_CAMERA_SHARED are og-brawler's CameraView values plus one; OGB_CAMERA_NONE is no view");
static_assert(OGB_FOV_AXIS_HORIZONTAL == static_cast<uint32_t>(dAttackCameraBehaviour::FovAxis::Horizontal)
		&& OGB_FOV_AXIS_SHORTER == static_cast<uint32_t>(dAttackCameraBehaviour::FovAxis::Shorter),
	"OGB_FOV_AXIS_* are og-brawler's FovAxis values, the og.cam.fovAxis console values");
static_assert(offsetof(ogb_present, poses) == 8u && offsetof(ogb_humanoid_model_data, positions) == 8u
		&& offsetof(ogb_palette_data, tint_count) == 8u,
	"task 16 appended each reserved struct's first field at byte 8, after the version-0 prefix; a caller that passes the "
	"8-byte prefix still gets OGB_NOT_IMPLEMENTED");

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
constexpr uint32_t kIdentityVersion = 2u;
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

	void u64(uint64_t value)
	{
		for (int shift = 0; shift < 64; shift += 8)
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

ogbWorld::StreamerSetup streamerSetupOf(const ogb_peer_config& config, const ogb_world_manifest& manifest,
	const StdTraits::StaticData& data);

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
		const ReservedGridSlotAssigner slots = ogbWorld::targetSlotsOf(streamerSetupOf(config, *manifest, StdTraits::makeStaticData()));
		bytes.u32(static_cast<uint32_t>(slots.reserved().size()));
		for (const StaticBatchKey key : slots.reserved())
			bytes.u64(key.value);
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
static_assert(offsetof(ogb_controls, flags) == kReservedWorldListBytes,
	"ogb_controls was version 0's 8-byte reserved prefix; task 17b appended its fields at byte 8, and a caller that passes that "
	"size still gets OGB_NOT_IMPLEMENTED");
constexpr std::size_t kPresentBeforeDrawListBytes = 24u;
static_assert(offsetof(ogb_present, commands) == kPresentBeforeDrawListBytes,
	"ogb_peer_present accepts the 24-byte ogb_present of task 16, which ends before the draw list, and fills its poses only; "
	"task 19 appended the draw list at byte 24");
constexpr uint32_t kMaxPolicyTicks = 600u;
constexpr uint32_t kMaxStreamSlots = 4096u;
constexpr uint64_t kHorizonEveryFrames = 500u;
constexpr float kSeamHeightMetres = 1024.f;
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

float anchorRangeOf(const ogb_world_manifest& manifest)
{
	return manifest.anchor_range_metres == 0.f ? worldAnchorRange::kDefaultRangeMetres : manifest.anchor_range_metres;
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
	const glm::dvec3 anchor(manifest->anchor[0], manifest->anchor[1], manifest->anchor[2]);
	if (worldAnchorRange::checkAnchor(anchor, manifest->lattice_origin_x, manifest->lattice_origin_z, chunkMetres)
		!= worldAnchorRange::AnchorFault::None)
		return OGB_BAD_ANCHOR;
	if (static_cast<double>(manifest->min_height) - manifest->anchor[1] < -static_cast<double>(Game::kParkSnap))
		return OGB_WORLD_TOO_DEEP;
	return OGB_OK;
}

ogb_status validateWorldRange(const ogb_peer_config& config, const ogb_world_manifest& manifest)
{
	std::vector<glm::dvec3> spawnPoints;
	spawnPoints.reserve(config.spawn_point_count);
	for (uint32_t point = 0u; point < config.spawn_point_count; ++point)
	{
		const float (&xyz)[3] = config.spawn_points[point];
		spawnPoints.emplace_back(xyz[0], xyz[1], xyz[2]);
	}
	if (worldAnchorRange::firstBeyond(ogbWorld::anchorOf(manifest), spawnPoints, static_cast<double>(anchorRangeOf(manifest))))
		return OGB_BEYOND_ANCHOR_RANGE;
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

std::array<glm::vec3, brawlerRingout::kMaxSpawnPoints> spawnTableOf(const ogb_peer_config& config,
	const ogb_world_manifest& manifest, const StdTraits::StaticData& data)
{
	const BrawlerStdGameConfig game = gameConfigOf(config, &manifest);
	const brawlerRingout::StaticData& ringout = data.m_ringoutStaticData;
	const float killPlane = game.killPlaneHeight.value_or(ringout.killPlaneHeight);
	return brawlerRingout::seedFromLevelPlacements(game.spawnPlacements, ringout.spawnPoints, killPlane).spawnPoints;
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
	for (const glm::vec3& point : spawnTableOf(config, manifest, data))
		setup.targets.push_back(point);
	setup.categories = terrainCategories();
	setup.blocking = terrainBlocking();
	return setup;
}

ogb_status validateWorldSlots(const ogb_peer_config& config, const ogb_world_manifest& manifest)
{
	const ogbWorld::StreamerSetup setup = streamerSetupOf(config, manifest, StdTraits::makeStaticData());
	const StaticBatchGrid grid = setup.lattice.grid();
	const float r = setup.config.teleportTargetRadiusMetres;
	const double span = setup.lattice.chunkMetres();
	const double unreserved = static_cast<double>(kMaxStreamSlots) - static_cast<double>(setup.gridK) * static_cast<double>(setup.gridK);
	for (const glm::vec3& target : setup.targets)
	{
		const float dy = std::max({ grid.minY - target.y, 0.f, target.y - grid.maxY });
		if (dy * dy > r * r)
			continue;
		const double rh = std::sqrt(static_cast<double>(r * r - dy * dy));
		if (std::numbers::pi * (rh / span) * (rh / span) > unreserved)
			return OGB_INVALID_ARGUMENT;
	}
	return ogbWorld::targetSlotsOf(setup).slotCount() > kMaxStreamSlots ? OGB_INVALID_ARGUMENT : OGB_OK;
}

StreamedStaticConfig streamedConfigOf(const ogb_world_manifest& manifest, uint32_t slots)
{
	StreamedStaticConfig streamed;
	streamed.slots = slots;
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
	std::optional<worldAnchorRange::Crossings> anchorRange;
	uint32_t                                   anchorRangeCrossings = 0u;
	std::optional<ogbWorld::Streamer>          world;
	uint32_t                                   offersRefused = 0u;
	std::vector<ogb_world_chunk>               released;
	double                                     worldStartSeconds = 0.0;
	std::map<uint32_t, uint32_t>               backedSince;
	uint32_t                                   startBudgetTicks = 0u;
	ogbWorld::StartReach                       startReach;
	ogbWorld::StartTargets                     startTargets;
	ogbWorld::ClientStarts                     clientStarts;
	uint32_t                                   horizonLead = 0u;
	uint32_t                                   horizonInputDelay = 0u;
	uint64_t                                   horizonFrames = 0u;
	ogbCapi::StreamedChanges                   streamedChanges;
	ogbEvents::StepTap                         stepTap;
	ogbEvents::DeriveConfig                    deriveConfig;
	ogbEvents::StepBatch                       stepBatch;
	std::map<uint32_t, uint32_t>               streamRead;
	ogbEvents::Inbox                           eventInbox;
	ogbEvents::Ledger                          events;
	uint64_t                                   inboxDropsLogged = 0u;
	uint64_t                                   queueDropsLogged = 0u;
	uint64_t                                   lateConfirmationsLogged = 0u;
	bool                                       matchRunning = false;
	std::set<uint32_t>                         connected;
	std::set<uint32_t>                         connectionsLeft;
	std::set<uint32_t>                         matchSpawned;
	std::map<std::pair<uint32_t, uint8_t>, uint32_t> commanded;
	std::unique_ptr<ognet::BsdDatagramBackend> backend;
	std::optional<Host>                        host;
	double                                     lastFrameSeconds = 0.0;
	std::array<std::optional<glm::vec3>, OGB_MAX_LOCAL_PLAYERS> scriptedAim{};
	std::array<std::optional<simulatableBrawler::PlayerInput>, OGB_MAX_LOCAL_PLAYERS> scriptedInput{};
	std::map<uint32_t, std::shared_ptr<ogbControls::LocalControls>> controls;
	std::vector<ogb_pose_frame>                poseFrames;
	std::unique_ptr<ogbPresent::PeerViz>       viz;
	std::map<uint32_t, brawlerPresentation::BrawlerVizStates> vizStates;
	std::size_t                                vizVolumes = 0u;
	ogbPresent::VizInputCounts                 vizInputs;
	ogbCamera::Settings                        cameraSettings;
	ogbCamera::Camera                          camera;
	uint64_t                                   cameraFrame = 0u;
	ogb_camera_view                            cameraView{};
	std::vector<ogbCamera::LocalBrawler>       cameraBrawlers;
	std::array<std::optional<glm::vec3>, OGB_MAX_LOCAL_PLAYERS> cameraForward{};
	std::optional<QueryVolumeId>               cameraProbe;
	float                                      cameraProbeRadius = 0.f;
	ogbHud::PublishedHud                       hud;

	bool isAuthority() const { return config.role == OGB_ROLE_AUTHORITY; }
	bool onFrameThread() const { return std::this_thread::get_id() == frameThread; }
};

struct ogb_hud
{
	ogbHud::PublishedHud published;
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
	static_assert(__builtin_offsetof(ogb_peer, stepTap) < __builtin_offsetof(ogb_peer, host)
			&& __builtin_offsetof(ogb_peer, deriveConfig) < __builtin_offsetof(ogb_peer, host)
			&& __builtin_offsetof(ogb_peer, stepBatch) < __builtin_offsetof(ogb_peer, host)
			&& __builtin_offsetof(ogb_peer, streamRead) < __builtin_offsetof(ogb_peer, host)
			&& __builtin_offsetof(ogb_peer, eventInbox) < __builtin_offsetof(ogb_peer, host),
		"ogb_peer members destruct in REVERSE declaration order. The host's world host calls the peer's StepTap after each "
		"step, and the tap reads deriveConfig and writes stepBatch, streamRead and eventInbox on the step thread until the "
		"host is destroyed: keep them < host");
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
		{
			++peer.joined;
			peer.connected.insert(event.id);
		}
		else if (event.kind == ognet::ConnectionEventKind::Disconnected)
		{
			++peer.left;
			peer.connected.erase(event.id);
			peer.matchSpawned.erase(event.id);
			peer.connectionsLeft.insert(event.id);
		}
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

template <typename... ValuesT>
void logWorldLine(const char* format, ValuesT... values)
{
	char line[320];
	std::snprintf(line, sizeof(line), format, values...);
	ogsimhoststd::logLine(line);
}

bool gateClientStart(ogb_peer& peer, uint32_t simId, const ogbCapi::Game::StateType& state, uint32_t authorityTick)
{
	if (!peer.world.has_value())
		return true;
	const glm::vec3 at = ogbCapi::Game::authorityStartOf(state);
	peer.startTargets.noteWaiting(simId, at);
	const ogbWorld::StartWait wait = peer.clientStarts.noteWaiting(simId, ogbWorld::StartWait{ peer.frames, steadySeconds() });
	const uint64_t applied = peer.streamedChanges.appliedPosts();
	const ogbWorld::GroundCheck ground = peer.world->groundApplied(at, applied);
	for (const StaticBatchKey key : ground.collided)
	{
		if (peer.clientStarts.noteUnder(simId, key))
			logWorldLine("[Warning][Terrain.StartUnder] simId=%u coord=%d,%d", simId, gridBatchX(key), gridBatchZ(key));
	}
	// ⛔G-16  docs/OgbCapi-guards.md
	if (!ground.applied)
		return false;
	peer.startTargets.approve(simId, at);
	peer.clientStarts.approve(simId, authorityTick, at);
	const auto* const snapshot = peer.host->runtime().getDisplaySnapshot();
	const uint32_t predictionTick = snapshot != nullptr ? snapshot->clock.predictionTick : 0u;
	const uint32_t ageAtGate = predictionTick > authorityTick ? predictionTick - authorityTick : 0u;
	logWorldLine("[Terrain.Start] simId=%u authorityTick=%u predictionTick=%u ageAtGate=%u budget=%u x=%.3f y=%.3f z=%.3f "
		"waitedFrames=%u waitedSeconds=%.3f applied=%llu needed=%llu posted=%llu", simId, authorityTick, predictionTick, ageAtGate,
		peer.startBudgetTicks, static_cast<double>(at.x), static_cast<double>(at.y), static_cast<double>(at.z),
		static_cast<unsigned>(peer.frames - wait.frames), steadySeconds() - wait.seconds, static_cast<unsigned long long>(applied),
		static_cast<unsigned long long>(ground.needed), static_cast<unsigned long long>(peer.streamedChanges.posts()));
	return true;
}

void keepListedStarts(ogb_peer& peer)
{
	std::set<uint32_t> listed;
	forEachListedEntry(peer, [&listed](const ogsimnet::RosterEntry& entry) { listed.insert(entry.simId); });
	const auto isListed = [&listed](uint32_t simId) { return listed.contains(simId); };
	peer.startTargets.keepListed(isListed);
	peer.clientStarts.keepListed(isListed);
	peer.world->setStartTargets(peer.startTargets.targets());
}

std::shared_ptr<ogbControls::LocalControls> controlsOf(ogb_peer& peer, uint32_t simId)
{
	std::shared_ptr<ogbControls::LocalControls>& controls = peer.controls[simId];
	if (!controls)
		controls = std::make_shared<ogbControls::LocalControls>();
	return controls;
}

const ogbControls::LocalControls* drivenControlsOf(const ogb_peer& peer, uint32_t simId)
{
	const auto controls = peer.controls.find(simId);
	return controls != peer.controls.end() && controls->second->driven() ? controls->second.get() : nullptr;
}

Host::InputProvider localProviderOf(ogb_peer& peer, uint32_t simId)
{
	// ⛔G-19  docs/OgbCapi-guards.md
	return [controls = controlsOf(peer, simId), mailbox = peer.host->mailboxProvider(simId)](const SimulationTimeStep& step,
			   const LocalInputCache<StdTraits::PlayerInput>& localInputCache)
	{
		if (controls->driven())
			return controls->stepInput(step.getTick(), localInputCache);
		return mailbox(step, localInputCache);
	};
}

void sweepControls(ogb_peer& peer)
{
	std::set<uint32_t> listed;
	forEachListedEntry(peer, [&listed](const ogsimnet::RosterEntry& entry)
	{
		if (entry.isLocal())
			listed.insert(entry.simId);
	});
	std::erase_if(peer.controls, [&listed](const auto& controls) { return listed.count(controls.first) == 0u; });
}

void clearDepartedLocalInput(ogb_peer& peer,
	const std::array<brawlerLocalPlayers::LocalPlayer, brawlerLocalPlayers::kLocalPlayerCount>& before)
{
	for (std::size_t index = 0u; index < before.size() && index < OGB_MAX_LOCAL_PLAYERS; ++index)
	{
		if (before[index].state == brawlerLocalPlayers::State::Live
			&& peer.localPlayers.players()[index].state != brawlerLocalPlayers::State::Live)
		{
			peer.scriptedAim[index].reset();
			peer.scriptedInput[index].reset();
		}
	}
}

void serviceClientFrame(ogb_peer& peer)
{
	const std::array<brawlerLocalPlayers::LocalPlayer, brawlerLocalPlayers::kLocalPlayerCount> before = peer.localPlayers.players();
	drainClientConnectionEvents(peer);
	takeLocalPlayerRefusals(peer, steadySeconds());
	listLocalPlayers(peer);
	logLocalPlayerChanges(before, peer.localPlayers);
	clearDepartedLocalInput(peer, before);
	sweepControls(peer);
	if (peer.phase == OGB_PHASE_OPENED)
	{
		if (const std::optional<uint32_t> own = ownSimIdOf(peer))
			peer.ownSimId = *own;
		return;
	}
	// ⛔G-29  docs/OgbCapi-guards.md
	if (const std::optional<uint32_t> own = ownSimIdOf(peer); own.has_value() && *own != peer.ownSimId)
	{
		logLocalPlayerLine("[OgbCapi.Own] own_sim_id %u -> %u: the authority seated this client's primary again", peer.ownSimId, *own);
		peer.ownSimId = *own;
	}
	peer.host->adoptRoster([&peer](uint32_t) { return StdTraits::makeSimulatable(peer.prototypeData); },
		[&peer](uint32_t simId) { return localProviderOf(peer, simId); },
		[&peer](uint32_t simId, const ogbCapi::Game::StateType& state, uint32_t authorityTick) -> bool
		{ return gateClientStart(peer, simId, state, authorityTick); });
	if (peer.world.has_value())
		keepListedStarts(peer);
}

void serviceEvents(ogb_peer& peer, bool forgetLeavers);

void stopHost(ogb_peer& peer)
{
	const bool started = peer.phase == OGB_PHASE_STARTED;
	peer.host->close();
	peer.host->stopSession();
	peer.phase = OGB_PHASE_STOPPED;
	peer.matchRunning = false;
	if (started)
		serviceEvents(peer, false);
}

void postWorldReport(ogb_peer& peer, const ogbWorld::FrameReport& report, uint32_t tick)
{
	for (const ogbWorld::Change& change : report.changes)
	{
		const bool add = change.op == ogbWorld::ChangeOp::Add;
		const uint64_t posted = peer.streamedChanges.post(ogbCapi::StreamedChange{ add, change.batch.slot, change.shapes });
		OG_CHECK(posted == change.index,
			"postWorldReport: every change the streamer emits is posted once, in its report order, so the post count is the "
			"change's index and a start gate's applied post count compares with the streamer's add indices (task 76d)");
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
	std::vector<worldAnchorRange::CountedBody>& bodies)
{
	if (const auto known = peer.backedSince.find(simId); known != peer.backedSince.end())
	{
		counted.emplace(simId, known->second);
	}
	else
	{
		counted.emplace(simId, tick);
		logWorldLine("[Terrain.Body] simId=%u counted tick=%u x=%.3f y=%.3f z=%.3f role=%s", simId, tick,
			static_cast<double>(position.x), static_cast<double>(position.y), static_cast<double>(position.z),
			peer.isAuthority() ? "authority" : "client");
	}
	bodies.push_back(worldAnchorRange::CountedBody{ simId, position });
	if (!peer.isAuthority())
	{
		// ⛔G-17  docs/OgbCapi-guards.md
		if (peer.startTargets.counted(simId))
			logWorldLine("[Terrain.StartReleased] simId=%u tick=%u", simId, tick);
	}
}

void noteRegistered(ogb_peer& peer, uint32_t simId, uint32_t tick)
{
	const ogbWorld::Appearance appearance = peer.clientStarts.appeared(simId);
	if (!appearance.first)
		return;
	OG_CHECK(appearance.startTick.has_value(),
		"policyBodies: every client brawler is started by the gate (76b, 76d), so a brawler's first appearance in the display "
		"snapshot has the authority tick its start was approved at");
	const uint32_t started = *appearance.startTick;
	const uint32_t age = tick > started ? tick - started : 0u;
	logWorldLine("[Terrain.Registered] simId=%u tick=%u authorityTick=%u age=%u budget=%u", simId, tick, started, age,
		peer.startBudgetTicks);
	if (age > peer.startBudgetTicks)
		logWorldLine("[Warning][Terrain.StartBudget] simId=%u age=%u budget=%u", simId, age, peer.startBudgetTicks);
}

void notePlacement(uint32_t simId, const glm::vec3& displayed, const ogbWorld::Placement& placed, uint32_t tick)
{
	switch (placed.kind)
	{
	case ogbWorld::StartPlacement::FirstHeld:
		logWorldLine("[Warning][Terrain.StartHeld] simId=%u tick=%u x=%.3f y=%.3f z=%.3f distance=%.3f reach=%.3f", simId, tick,
			static_cast<double>(displayed.x), static_cast<double>(displayed.y), static_cast<double>(displayed.z), placed.distance,
			placed.reach);
		break;
	case ogbWorld::StartPlacement::OwnedAfterHold:
	case ogbWorld::StartPlacement::ExpiredHold:
		logWorldLine("[Terrain.StartOwned] simId=%u tick=%u heldTicks=%u distance=%.3f reach=%.3f expired=%d", simId, tick,
			placed.heldTicks, placed.distance, placed.reach, placed.kind == ogbWorld::StartPlacement::ExpiredHold ? 1 : 0);
		break;
	case ogbWorld::StartPlacement::Displayed:
	case ogbWorld::StartPlacement::Held:
		break;
	}
}

std::vector<worldAnchorRange::CountedBody> policyBodies(ogb_peer& peer, uint32_t tick)
{
	std::vector<worldAnchorRange::CountedBody> bodies;
	std::map<uint32_t, uint32_t> counted;
	if (peer.isAuthority())
	{
		for (const auto& [simId, pose] : peer.host->renderSink().poses())
		{
			if (pose.applied)
				countBody(peer, counted, simId, pose.position, tick, bodies);
		}
	}
	// ⛔G-08  docs/OgbCapi-guards.md
	else if (const auto* const snapshot = peer.host->runtime().getDisplaySnapshot())
	{
		std::set<uint32_t> present;
		for (std::size_t index = 0u; index < snapshot->entryCount; ++index)
		{
			const auto& entry = snapshot->entries[index];
			present.insert(entry.simId);
			noteRegistered(peer, entry.simId, snapshot->clock.predictionTick);
			const glm::vec3 displayed = entry.vizState.getState().template get<brawlerMovementSimulation::State>().bodyState.position;
			// ⛔G-23  docs/OgbCapi-guards.md
			const ogbWorld::Placement placed =
				peer.clientStarts.place(entry.simId, displayed, snapshot->clock.predictionTick, peer.startReach);
			countBody(peer, counted, entry.simId, placed.position, tick, bodies);
			notePlacement(entry.simId, displayed, placed, snapshot->clock.predictionTick);
		}
		peer.clientStarts.keepPresent([&present](uint32_t simId) { return present.contains(simId); });
	}
	peer.backedSince = std::move(counted);
	return bodies;
}

void serviceWorld(ogb_peer& peer)
{
	if (!peer.world.has_value() || !peer.world->started())
		return;
	const uint32_t tick = policyTickOf(peer);
	const std::vector<worldAnchorRange::CountedBody> counted = policyBodies(peer, tick);
	std::vector<glm::vec3> bodies;
	bodies.reserve(counted.size());
	for (const worldAnchorRange::CountedBody& body : counted)
		bodies.push_back(body.position);
	for (const worldAnchorRange::RangeCrossing& crossing : peer.anchorRange->frame(counted))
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
		"bodiesPerSlot=%u targets=%zu startSet=%zu killPlane=%.3f reserved=%u",
		peer.isAuthority() ? "authority" : "client", manifest.cells_per_chunk, static_cast<double>(manifest.spacing),
		manifest.lattice_origin_x, manifest.lattice_origin_z, static_cast<double>(manifest.min_height),
		static_cast<double>(manifest.max_height), manifest.height_encoding == OGB_HEIGHTS_U16 ? "u16" : "f32", manifest.grid_k,
		peer.world->slotCount(), manifest.bodies_per_slot, setup.targets.size(), peer.world->wanted().size(),
		static_cast<double>(killPlane), peer.world->reservedCount());
	for (std::size_t index = 0u; index < setup.targets.size(); ++index)
	{
		const glm::vec3& target = setup.targets[index];
		logWorldLine("[Terrain.Target] index=%zu x=%.4f y=%.4f z=%.4f held=%u", index, static_cast<double>(target.x),
			static_cast<double>(target.y), static_cast<double>(target.z), peer.world->heldCount(index));
	}
	HostLine guardLine;
	ogsimhoststd::logLine(formatStaticStreamGuardLine(guardLine, setup.guard, setup.config));
	logWorldLine("[Terrain.StartLimit] aMax=%u target=%.3f G=%.3f vMax=%.3f tickSeconds=%.6f span=%.3f", peer.startBudgetTicks,
		static_cast<double>(setup.config.teleportTargetRadiusMetres), static_cast<double>(setup.guard.guardMetres),
		static_cast<double>(setup.guard.vMax), setup.guard.tickSeconds, setup.lattice.chunkMetres());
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

struct ScriptedLocalInput
{
	glm::vec3 aim{ simFrame::kForward };
	simulatableBrawler::PlayerInput live = simulatableBrawler::getZeroPlayerInput();

	bool hasInputComponent() const { return true; }
	glm::vec3 buildAimDirection() const { return aim; }
	simulatableBrawler::PlayerInput buildLatestVisualizationInput() const { return live; }
};

struct DrivenLocalInput
{
	const ogbControls::LocalControls* controls = nullptr;

	bool hasInputComponent() const { return controls->hasInputComponent(); }
	glm::vec3 buildAimDirection() const { return controls->buildAimDirection(); }
	simulatableBrawler::PlayerInput buildLatestVisualizationInput() const { return controls->visualizationInput(); }
};

template <typename RuntimeT>
struct VizSession
{
	RuntimeT& session;

	bool hasGameThreadVizWorld() const { return session.getManager().has_value() && session.runsPrediction(); }
	const RuntimeT& runtime() const { return session; }
	auto& editVizQuery() { return session.editVizQuery(); }
	const auto& getVizReader() const { return session.getVizReader(); }
};

std::optional<uint8_t> localIndexOfSim(const ogb_peer& peer, uint32_t simId)
{
	if (peer.isAuthority() || simId == 0u)
		return std::nullopt;
	if (const auto listed = peer.localIndexOf.find(simId); listed != peer.localIndexOf.end())
		return listed->second;
	if (simId == peer.ownSimId)
		return brawlerLocalPlayers::kPrimaryIndex;
	return std::nullopt;
}

std::optional<brawlerPresentation::BrawlerPoseFrame> poseFrameFor(ogb_peer& peer, uint32_t simId, const glm::vec3& presentedRoot)
{
	if (const ogbControls::LocalControls* const controls = drivenControlsOf(peer, simId);
		controls != nullptr && localIndexOfSim(peer, simId).has_value())
		return brawlerPresentation::poseFrameOf(peer.host->runtime(), static_cast<SimCharacterId>(simId), presentedRoot, controls);
	std::optional<ScriptedLocalInput> localInput;
	if (const std::optional<uint8_t> localIndex = localIndexOfSim(peer, simId);
		localIndex.has_value() && *localIndex < OGB_MAX_LOCAL_PLAYERS && peer.scriptedAim[*localIndex].has_value())
		localInput = ScriptedLocalInput{ *peer.scriptedAim[*localIndex] };
	return brawlerPresentation::poseFrameOf(peer.host->runtime(), static_cast<SimCharacterId>(simId), presentedRoot,
		localInput.has_value() ? &*localInput : static_cast<const ScriptedLocalInput*>(nullptr));
}

ogb_pose_frame poseFrameRecord(const brawlerPresentation::BrawlerPoseFrame& frame)
{
	ogb_pose_frame record{};
	record.sim_id = toStorageKey(frame.simId);
	record.tint_index = frame.tintIndex;
	record.flags = frame.flags;
	record.machine_state = static_cast<uint32_t>(frame.machineState);
	record.active_attack_sequence = frame.activeAttackSequence;
	record.root[0] = frame.rootPosition.x;
	record.root[1] = frame.rootPosition.y;
	record.root[2] = frame.rootPosition.z;
	record.facing[0] = frame.facing.x;
	record.facing[1] = frame.facing.y;
	record.facing[2] = frame.facing.z;
	record.facing[3] = frame.facing.w;
	record.guard_up[0] = frame.guardUp.x;
	record.guard_up[1] = frame.guardUp.y;
	record.guard_up[2] = frame.guardUp.z;
	return record;
}

void stageControls(ogb_peer& peer)
{
	if (std::none_of(peer.controls.begin(), peer.controls.end(), [](const auto& controls) { return controls.second->driven(); }))
		return;
	const double sampledSeconds = steadySeconds();
	const std::map<uint32_t, ogsimhoststd::Pose> poses = peer.host->renderSink().poses();
	for (const auto& [simId, controls] : peer.controls)
	{
		if (!controls->driven())
			continue;
		const std::optional<uint8_t> localIndex = localIndexOfSim(peer, simId);
		const std::optional<glm::vec3> camForward =
			localIndex.has_value() && *localIndex < OGB_MAX_LOCAL_PLAYERS ? peer.cameraForward[*localIndex] : std::nullopt;
		std::optional<glm::vec3> planePoint;
		std::optional<glm::vec3> groundUp;
		if (const auto pose = poses.find(simId); pose != poses.end() && pose->second.applied)
		{
			planePoint = pose->second.position;
			if (const std::optional<brawlerPresentation::BrawlerPoseFrame> frame = brawlerPresentation::poseFrameOf(
					peer.host->runtime(), static_cast<SimCharacterId>(simId), *planePoint, static_cast<const ScriptedLocalInput*>(nullptr)))
				groundUp = frame->guardUp;
		}
		controls->stage(camForward, [&](const std::optional<ogbControls::CursorRay>& ray)
			{ return ogbControls::mouseAimOnPresentedGround(ray, planePoint, groundUp); }, sampledSeconds);
		controls->publish();
	}
}

std::optional<QueryVolumeId> registerTargetVolume(ogb_peer& peer, uint32_t simId)
{
	auto& runtime = peer.host->runtime();
	using Runtime = std::remove_reference_t<decltype(runtime)>;
	const ogsimhoststd::EntityPolicy::Handle handle{};
	const uint64_t key = ogsimhoststd::EntityPolicy::bodyKeyOf(ogsimhoststd::EntityPolicy::entityKeyOf(handle, simId));
	const std::optional<uint32_t> slot = runtime.physicsSlotFor(key, toStorageKey(static_cast<SimCharacterId>(simId)));
	if (!slot.has_value())
		return std::nullopt;
	const QueryVolumeDescriptor descriptor{ SphereGeometry{ peer.prototypeData.m_attackCircle.getOuterRadius() * 2.f },
		collisionCategory::bodyAndGuard, glm::mat4(1.f), collisionCategory::queryRouting };
	return runtime.registerVizVolume(descriptor,
		typename Runtime::BodyRequest{ key, ogsimhoststd::EntityPolicy::debugNameOf(handle, simId), false, slot, &runtime.editStaticData() },
		[](uint32_t) {});
}

brawlerPresentation::BrawlerVizStates* vizStatesFor(ogb_peer& peer, uint32_t simId)
{
	if (const auto found = peer.vizStates.find(simId); found != peer.vizStates.end())
		return &found->second;
	// ⛔G-21  docs/OgbCapi-guards.md
	const std::optional<QueryVolumeId> volume = registerTargetVolume(peer, simId);
	if (!volume.has_value())
		return nullptr;
	++peer.vizVolumes;
	const std::vector<QueryVolumeId> volumes{ *volume };
	brawlerPresentation::BrawlerVizStates& states = peer.vizStates[simId];
	states.target.emplace(volumes);
	states.aim.emplace();
	states.blockPrediction.emplace(volumes);
	return &states;
}

void visualizeBrawlers(ogb_peer& peer, float frameSeconds)
{
	auto& runtime = peer.host->runtime();
	VizSession<std::remove_reference_t<decltype(runtime)>> session{ runtime };
	if (!session.hasGameThreadVizWorld())
		return;
	if (!peer.viz)
		peer.viz = std::make_unique<ogbPresent::PeerViz>();
	std::array<uint32_t, OGB_MAX_BRAWLERS> listed{};
	std::size_t listedCount = 0u;
	forEachListedEntry(peer, [&](const ogsimnet::RosterEntry& entry)
	{
		if (entry.simId != 0u && listedCount < listed.size())
			listed[listedCount++] = entry.simId;
	});
	std::sort(listed.begin(), listed.begin() + static_cast<std::ptrdiff_t>(listedCount));
	std::erase_if(peer.vizStates, [&](const auto& states)
		{ return std::find(listed.begin(), listed.begin() + static_cast<std::ptrdiff_t>(listedCount), states.first) == listed.begin() + static_cast<std::ptrdiff_t>(listedCount); });

	const brawlerPresentation::PresentationOptions options{};
	ogbPresent::PeerViz& viz = *peer.viz;
	viz.begin();
	for (std::size_t index = 0u; index < listedCount; ++index)
	{
		const uint32_t simId = listed[index];
		const unsigned int ownKey = toStorageKey(static_cast<SimCharacterId>(simId));
		if (runtime.findDisplayVizState(ownKey) == nullptr)
			continue;
		brawlerPresentation::BrawlerVizStates* const states = vizStatesFor(peer, simId);
		if (states == nullptr)
			continue;
		const std::optional<uint8_t> localIndex = localIndexOfSim(peer, simId);
		if (const ogbControls::LocalControls* const controls = drivenControlsOf(peer, simId); controls != nullptr && localIndex.has_value())
		{
			const DrivenLocalInput local{ controls };
			viz.visualize(session, ownKey, &local, peer.prototypeData, *states, options, frameSeconds);
			++peer.vizInputs.driven;
		}
		else if (localIndex.has_value() && *localIndex < OGB_MAX_LOCAL_PLAYERS && peer.scriptedInput[*localIndex].has_value())
		{
			const ScriptedLocalInput local{ peer.scriptedInput[*localIndex]->aimDirection, *peer.scriptedInput[*localIndex] };
			viz.visualize(session, ownKey, &local, peer.prototypeData, *states, options, frameSeconds);
			++peer.vizInputs.scripted;
		}
		else
		{
			viz.visualize(session, ownKey, static_cast<const ScriptedLocalInput*>(nullptr), peer.prototypeData, *states, options,
				frameSeconds);
			++peer.vizInputs.none;
		}
	}
	viz.end(frameSeconds);
}

const brawlerModel::BrawlerModel& sharedBrawlerModel()
{
	// ⛔G-15  docs/OgbCapi-guards.md
	static const brawlerModel::BrawlerModel model = []
	{
		const StdTraits::StaticData data = StdTraits::makeStaticData();
		return brawlerModel::buildBrawlerModel(humanoidVisualizationDefaults::buildDefault(),
			data.m_movementStaticData.capsuleHalfHeight, data.m_movementStaticData.rideHeight);
	}();
	return model;
}

ogb_camera_settings cameraSettingsRecord(const ogbCamera::Settings& settings)
{
	const dAttackCameraBehaviour::OrbitCameraSettings& orbit = settings.director.orbit;
	ogb_camera_settings record{};
	record.struct_size = sizeof(ogb_camera_settings);
	record.abi_version = OGB_ABI_VERSION;
	record.iso_pitch_deg = settings.director.iso.pitchDeg;
	record.iso_yaw_deg = settings.director.iso.yawDeg;
	record.mouse_degrees_per_unit = orbit.mouseDegreesPerUnit;
	record.stick_deadzone = orbit.stickDeadzone;
	record.stick_exponent = orbit.stickExponent;
	record.stick_yaw_deg_per_sec = orbit.stickYawDegPerSec;
	record.stick_pitch_deg_per_sec = orbit.stickPitchDegPerSec;
	record.pitch_min_deg = orbit.pitchMinDeg;
	record.pitch_max_deg = orbit.pitchMaxDeg;
	record.pull_yaw_degrees_per_e_fold = orbit.pullYawDegreesPerEFold;
	record.pull_max_deg_per_sec = orbit.pullMaxDegPerSec;
	record.dominance_ratio = orbit.dominanceRatio;
	record.vertical_intent_deg_per_sec = orbit.verticalIntentDegPerSec;
	record.vertical_holdoff_seconds = orbit.verticalHoldoffSeconds;
	record.invert_mouse_x = settings.director.invertMouseX ? 1u : 0u;
	record.invert_mouse_y = orbit.invertMouseY ? 1u : 0u;
	record.invert_stick_y = orbit.invertStickY ? 1u : 0u;
	record.mouse_sens = orbit.mouseSens;
	record.stick_sens = orbit.stickSens;
	record.boom_length_at_target_pitch_cm = orbit.boomLengthAtTargetPitch;
	record.boom_length_at_horizon_cm = orbit.boomLengthAtHorizon;
	record.fov_deg = orbit.fovDeg;
	record.fov_axis = static_cast<uint32_t>(orbit.fovAxis);
	record.fov_deg_at_horizon = orbit.fovDegAtHorizon;
	record.return_deg_per_sec = orbit.returnDegPerSec;
	record.slope_pitch_min_deg = orbit.slopePitchMinDeg;
	record.slope_pitch_max_deg = orbit.slopePitchMaxDeg;
	record.slope_yaw_deg_per_sec = orbit.slopeYawDegPerSec;
	record.slope_yaw_dwell_seconds = orbit.slopeYawDwellSeconds;
	record.slope_yaw_ease_seconds = orbit.slopeYawEaseSeconds;
	record.slope_yaw_accel_deg_per_sec2 = orbit.slopeYawAccelDegPerSec2;
	record.probe_radius_metres = settings.probeRadiusMetres;
	record.collision_test = settings.collisionTest ? 1u : 0u;
	return record;
}

std::optional<ogbCamera::Settings> cameraSettingsOf(const ogb_camera_settings& record)
{
	const float values[] = { record.iso_pitch_deg, record.iso_yaw_deg, record.mouse_degrees_per_unit, record.stick_deadzone,
		record.stick_exponent, record.stick_yaw_deg_per_sec, record.stick_pitch_deg_per_sec, record.pitch_min_deg,
		record.pitch_max_deg, record.pull_yaw_degrees_per_e_fold, record.pull_max_deg_per_sec, record.dominance_ratio,
		record.vertical_intent_deg_per_sec, record.vertical_holdoff_seconds, record.mouse_sens, record.stick_sens,
		record.boom_length_at_target_pitch_cm, record.boom_length_at_horizon_cm, record.fov_deg, record.fov_deg_at_horizon,
		record.return_deg_per_sec, record.slope_pitch_min_deg, record.slope_pitch_max_deg, record.slope_yaw_deg_per_sec,
		record.slope_yaw_dwell_seconds, record.slope_yaw_ease_seconds, record.slope_yaw_accel_deg_per_sec2,
		record.probe_radius_metres };
	for (const float value : values)
	{
		if (!std::isfinite(value))
			return std::nullopt;
	}
	if (record.invert_mouse_x > 1u || record.invert_mouse_y > 1u || record.invert_stick_y > 1u || record.collision_test > 1u
		|| record.fov_axis > OGB_FOV_AXIS_SHORTER)
		return std::nullopt;
	if (!(record.probe_radius_metres > 0.f) || !(record.boom_length_at_target_pitch_cm > 0.f)
		|| !(record.boom_length_at_horizon_cm > 0.f) || !(record.fov_deg > 0.f && record.fov_deg < 180.f)
		|| !(record.fov_deg_at_horizon > 0.f && record.fov_deg_at_horizon < 180.f) || !(record.stick_deadzone >= 0.f && record.stick_deadzone < 1.f))
		return std::nullopt;
	ogbCamera::Settings settings;
	dAttackCameraBehaviour::OrbitCameraSettings& orbit = settings.director.orbit;
	settings.director.iso.pitchDeg = record.iso_pitch_deg;
	settings.director.iso.yawDeg = record.iso_yaw_deg;
	orbit.mouseDegreesPerUnit = record.mouse_degrees_per_unit;
	orbit.stickDeadzone = record.stick_deadzone;
	orbit.stickExponent = record.stick_exponent;
	orbit.stickYawDegPerSec = record.stick_yaw_deg_per_sec;
	orbit.stickPitchDegPerSec = record.stick_pitch_deg_per_sec;
	orbit.pitchMinDeg = record.pitch_min_deg;
	orbit.pitchMaxDeg = record.pitch_max_deg;
	orbit.pullYawDegreesPerEFold = record.pull_yaw_degrees_per_e_fold;
	orbit.pullMaxDegPerSec = record.pull_max_deg_per_sec;
	orbit.dominanceRatio = record.dominance_ratio;
	orbit.verticalIntentDegPerSec = record.vertical_intent_deg_per_sec;
	orbit.verticalHoldoffSeconds = record.vertical_holdoff_seconds;
	settings.director.invertMouseX = record.invert_mouse_x != 0u;
	orbit.invertMouseY = record.invert_mouse_y != 0u;
	orbit.invertStickY = record.invert_stick_y != 0u;
	orbit.mouseSens = record.mouse_sens;
	orbit.stickSens = record.stick_sens;
	orbit.boomLengthAtTargetPitch = record.boom_length_at_target_pitch_cm;
	orbit.boomLengthAtHorizon = record.boom_length_at_horizon_cm;
	orbit.fovDeg = record.fov_deg;
	orbit.fovAxis = dAttackCameraBehaviour::fovAxisFromConsoleValue(static_cast<int>(record.fov_axis));
	orbit.fovDegAtHorizon = record.fov_deg_at_horizon;
	orbit.returnDegPerSec = record.return_deg_per_sec;
	orbit.slopePitchMinDeg = record.slope_pitch_min_deg;
	orbit.slopePitchMaxDeg = record.slope_pitch_max_deg;
	orbit.slopeYawDegPerSec = record.slope_yaw_deg_per_sec;
	orbit.slopeYawDwellSeconds = record.slope_yaw_dwell_seconds;
	orbit.slopeYawEaseSeconds = record.slope_yaw_ease_seconds;
	orbit.slopeYawAccelDegPerSec2 = record.slope_yaw_accel_deg_per_sec2;
	settings.probeRadiusMetres = record.probe_radius_metres;
	settings.collisionTest = record.collision_test != 0u;
	return settings;
}

void writeCameraView(const ogbCamera::View& view, ogb_camera_view& out)
{
	out.mode = view.mode == ogbCamera::CameraView::Shared ? OGB_CAMERA_SHARED : OGB_CAMERA_SOLO;
	out.flags = (view.collided ? OGB_CAMERA_COLLIDED : 0u) | (view.reseeded ? OGB_CAMERA_RESEEDED : 0u)
		| (view.blending ? OGB_CAMERA_BLENDING : 0u);
	out.sim_id = view.simId;
	out.vertical_fov = view.verticalFovRadians;
	out.horizontal_fov_deg = view.horizontalFovDeg;
	out.boom_length_metres = view.boomLengthMetres;
	out.view_pitch_deg = view.viewPitchDeg;
	out.view_yaw_deg = view.viewYawDeg;
	const glm::vec3* const points[] = { &view.pivot, &view.eye, &view.desiredEye };
	float* const targets[] = { out.pivot, out.eye, out.desired_eye };
	for (std::size_t index = 0u; index < 3u; ++index)
	{
		targets[index][0] = points[index]->x;
		targets[index][1] = points[index]->y;
		targets[index][2] = points[index]->z;
	}
	out.rotation[0] = view.rotation.x;
	out.rotation[1] = view.rotation.y;
	out.rotation[2] = view.rotation.z;
	out.rotation[3] = view.rotation.w;
}

std::vector<brawlerScoreboardVisualization::ScoreboardRow> scoreboardRowsOf(ogb_peer& peer)
{
	using brawlerScoreboardVisualization::ScoreboardRow;
	std::vector<ScoreboardRow> rows;
	if (peer.phase != OGB_PHASE_STARTED)
		return rows;
	const auto* const snapshot = peer.host->runtime().getDisplaySnapshot();
	const std::optional<uint32_t> nowTick =
		snapshot != nullptr ? std::optional<uint32_t>(snapshot->clock.predictionTick) : std::nullopt;
	for (const auto& [simId, pose] : peer.host->renderSink().poses())
	{
		if (!pose.applied)
			continue;
		ScoreboardRow row;
		row.characterId = simId;
		// ⛔G-24  docs/OgbCapi-guards.md
		row.score = 0u;
		const vizPalette::LinearColor& tint = vizPalette::kBrawlerPalette[vizPalette::tintIndexFor(static_cast<SimCharacterId>(simId))];
		row.swatch = brawlerScoreboardVisualization::ScoreboardInk{ tint.r, tint.g, tint.b };
		if (const simulatableBrawler::AllState* const state = peer.host->runtime().findDisplayVizState(simId))
		{
			const brawlerRingout::State& ringout = state->getState().get<brawlerRingout::State>();
			row.isDead = brawlerRingout::isDead(ringout);
			if (row.isDead && nowTick.has_value())
				row.ticksUntilRespawn = brawlerScoreboardVisualization::scoreboardTicksUntilRespawn(ringout.respawnAtTick, *nowTick);
		}
		rows.push_back(row);
	}
	return brawlerScoreboardVisualization::orderedScoreboardRows(std::move(rows));
}

bool presentsOwnBrawler(ogb_peer& peer)
{
	if (peer.isAuthority() || peer.phase != OGB_PHASE_STARTED || peer.ownSimId == 0u)
		return false;
	const auto& poses = peer.host->renderSink().poses();
	const auto own = poses.find(peer.ownSimId);
	return own != poses.end() && own->second.applied;
}

std::size_t liveLocalPlayers(const ogb_peer& peer)
{
	return static_cast<std::size_t>(std::count_if(peer.localPlayers.players().begin(), peer.localPlayers.players().end(),
		[](const brawlerLocalPlayers::LocalPlayer& player) { return player.state == brawlerLocalPlayers::State::Live; }));
}

hudDrawList::MatchHud matchHudOfPeer(ogb_peer& peer, const ogb_hud_settings& settings)
{
	hudDrawList::MatchHud hud;
	hud.canvasWidth = settings.canvas_width;
	hud.canvasHeight = settings.canvas_height;
	const ogsimhoststd::PeerScope scope(peer.context);
	if ((settings.flags & OGB_HUD_SCOREBOARD) != 0u)
		hud.scoreboard = hudDrawList::MatchHudScoreboard{ scoreboardRowsOf(peer) };
	// ⛔G-25  docs/OgbCapi-guards.md
	if ((settings.flags & OGB_HUD_CONTROLS) != 0u && presentsOwnBrawler(peer))
	{
		hudDrawList::MatchHudControls controls;
		controls.context = &ogbHud::mappingContext();
		controls.input.scheme = dAttackMachineSimulation::g_movementScheme.load();
		controls.input.view =
			peer.cameraView.mode == OGB_CAMERA_SHARED ? brawlerControlsHud::CameraView::Shared : brawlerControlsHud::CameraView::Solo;
		const ogbControls::LocalControls* const own = drivenControlsOf(peer, peer.ownSimId);
		controls.input.cameraLookOn = own != nullptr && own->liveSample().blockLook;
		controls.input.legendOpen = (settings.flags & OGB_HUD_LEGEND_OPEN) != 0u;
		controls.input.legacyStickSwap = dAttackMachineSimulation::g_swapMoveAndAimSticks.load();
		hud.controls = controls;
	}
	if (!peer.isAuthority() && (settings.flags & OGB_HUD_NOTICE) != 0u)
		hud.localPlayerNotice = peer.localPlayers.notice(steadySeconds());
	if ((settings.flags & OGB_HUD_COOP_HINT) != 0u && presentsOwnBrawler(peer) && liveLocalPlayers(peer) <= 1u)
		hud.localCoopHint = brawlerJoinScreen::localCoopHintText();
	ogbHud::applyScales(hud, settings.join_screen_scale, settings.scoreboard_scale, settings.scoreboard_background_alpha,
		settings.controls_scale, settings.controls_background_alpha);
	return hud;
}

ogb_status checkHudOut(ogb_hud_list* out_list)
{
	if (out_list == nullptr)
		return OGB_INVALID_ARGUMENT;
	return checkPrefix(out_list->struct_size, out_list->abi_version, sizeof(ogb_hud_list));
}

void emptyHudView(ogb_hud_list& out)
{
	const uint32_t size = out.struct_size;
	const uint32_t version = out.abi_version;
	out = ogb_hud_list{};
	out.struct_size = size;
	out.abi_version = version;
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
	if (const ogb_status slots = validateWorldSlots(*config, *manifest); slots != OGB_OK)
		return slots;
	const std::array<uint8_t, OGB_WORLD_IDENTITY_BYTES> identity = worldIdentityOf(*config, manifest);
	std::memcpy(out_identity, identity.data(), identity.size());
	return OGB_OK;
}

namespace
{
constexpr uint32_t kEventResolveTicks = 12u;

static_assert(kEventResolveTicks < static_cast<uint32_t>(kHitFlinchDuration * ogbCapi::BrawlerBevyNetConfig::tickFrequencyHz),
	"a client resolves a predicted event NEVER_CONFIRMED once its brawler's authority stream is kEventResolveTicks past the "
	"event's tick; a hit stays derivable from the authority's states for its whole flinch, so the stream passes through the "
	"hit's window before the client gives up on it");

template <typename... ValuesT>
void logEventLine(const char* format, ValuesT... values)
{
	char line[256];
	std::snprintf(line, sizeof(line), format, values...);
	ogsimhoststd::logLine(line);
}

const char* eventKindName(uint32_t kind)
{
	switch (kind)
	{
	case OGB_EVENT_RINGOUT_DEATH: return "ringout_death";
	case OGB_EVENT_RESPAWN:       return "respawn";
	case OGB_EVENT_HIT:           return "hit";
	default:                      return "unknown";
	}
}

const char* eventStateName(uint32_t confirmed)
{
	switch (confirmed)
	{
	case OGB_EVENT_PREDICTED:       return "predicted";
	case OGB_EVENT_CONFIRMED:       return "confirmed";
	case OGB_EVENT_NEVER_CONFIRMED: return "never_confirmed";
	default:                        return "unknown";
	}
}

void readAuthorityStream_Step(ogb_peer& peer, const ogbCapi::Host::RuntimeType::Storage& storage, ogbEvents::StepBatch& batch)
{
	auto* const client = peer.host->lanes().client();
	if (client == nullptr)
		return;
	storage.forEachSimulatable<SimulatableBrawler>([&](uint32_t simId, const SimulatableBrawler&)
	{
		const auto* const channel = client->channel(static_cast<uint8_t>(simId));
		if (channel == nullptr)
			return;
		const CorrectionStateBuffer& buffer = channel->getSyncedCorrectionStateBuffer();
		if (buffer.usedBytes() < correctionStateBuffer::kHeaderBytes)
			return;
		const uint32_t authorityTick = buffer.readFromBuffer<uint32_t>(correctionStateBuffer::kTickOffset);
		const auto [read, first] = peer.streamRead.try_emplace(simId, authorityTick);
		if (!first && read->second == authorityTick)
			return;
		read->second = authorityTick;
		simulatableBrawler::State state{};
		buffer.readInto(state);
		ogbEvents::derive(simId, authorityTick, state, peer.deriveConfig, ogbEvents::Source::Authority, batch.authority);
		batch.stream.push_back(ogbEvents::StreamTick{ simId, authorityTick });
	});
}

void observeStep_Step(ogb_peer& peer, const TickOutcome& outcome)
{
	ogbEvents::StepBatch& batch = peer.stepBatch;
	const auto& storage = peer.host->runtime().storage();
	// ⛔G-31  docs/OgbCapi-guards.md
	std::vector<ogbEvents::Observation>& own = peer.isAuthority() ? batch.authority : batch.predicted;
	const ogbEvents::Source source = peer.isAuthority() ? ogbEvents::Source::Authority : ogbEvents::Source::Predicted;
	storage.forEachSimulatable<SimulatableBrawler>([&](uint32_t simId, const SimulatableBrawler& brawler)
	{
		ogbEvents::derive(simId, outcome.tick, brawler.getAllState().getState(), peer.deriveConfig, source, own);
	});
	if (!peer.isAuthority())
		readAuthorityStream_Step(peer, storage, batch);
	if (!batch.authority.empty() || !batch.predicted.empty() || !batch.stream.empty())
		peer.eventInbox.post(batch);
}

void logEventRecord(const ogbEvents::Record& record)
{
	const ogbEvents::Observation& observation = record.observation;
	logEventLine("[OgbCapi.Event] tick=%u kind=%s id=%u other=%u state=%s was_predicted=%u observed=%u local=(%.3f,%.3f,%.3f)",
		observation.tick, eventKindName(observation.kind), observation.simId, observation.otherId, eventStateName(record.confirmed),
		(record.flags & OGB_EVENT_WAS_PREDICTED) != 0u ? 1u : 0u, observation.observedTick, static_cast<double>(observation.position.x),
		static_cast<double>(observation.position.y), static_cast<double>(observation.position.z));
}

void serviceEvents(ogb_peer& peer, bool forgetLeavers)
{
	peer.events.apply(peer.eventInbox.take());
	if (!peer.isAuthority())
		peer.events.resolve(kEventResolveTicks);
	if (forgetLeavers)
	{
		std::set<uint32_t> listed;
		peer.host->core().forEachRegisteredId([&listed](uint32_t simId) { listed.insert(simId); });
		peer.events.forgetLeavers(std::move(listed));
	}
	peer.events.prune();

	const uint64_t inboxDropped = peer.eventInbox.dropped();
	if (inboxDropped > peer.inboxDropsLogged)
	{
		logEventLine("[Warning][OgbCapi.Event] %llu step observation(s) dropped by the full inbox, %llu in all",
			static_cast<unsigned long long>(inboxDropped - peer.inboxDropsLogged), static_cast<unsigned long long>(inboxDropped));
		peer.inboxDropsLogged = inboxDropped;
	}
	if (peer.events.dropped() > peer.queueDropsLogged)
	{
		logEventLine("[Warning][OgbCapi.Event] %llu event(s) dropped unpolled by the full queue, %llu in all",
			static_cast<unsigned long long>(peer.events.dropped() - peer.queueDropsLogged),
			static_cast<unsigned long long>(peer.events.dropped()));
		peer.queueDropsLogged = peer.events.dropped();
	}
	if (peer.events.confirmedAfterDecision() > peer.lateConfirmationsLogged)
	{
		logEventLine("[Warning][OgbCapi.Event] %llu event(s) confirmed after they were resolved never_confirmed, %llu in all",
			static_cast<unsigned long long>(peer.events.confirmedAfterDecision() - peer.lateConfirmationsLogged),
			static_cast<unsigned long long>(peer.events.confirmedAfterDecision()));
		peer.lateConfirmationsLogged = peer.events.confirmedAfterDecision();
	}
}

template <typename... ValuesT>
void logCommandLine(const char* format, ValuesT... values)
{
	char line[192];
	std::snprintf(line, sizeof(line), format, values...);
	ogsimhoststd::logLine(line);
}

const char* commandKindName(uint32_t kind)
{
	switch (kind)
	{
	case OGB_COMMAND_START_MATCH: return "start_match";
	case OGB_COMMAND_STOP_MATCH:  return "stop_match";
	case OGB_COMMAND_SPAWN:       return "spawn";
	case OGB_COMMAND_DESPAWN:     return "despawn";
	default:                      return "unknown";
	}
}

ogb_status spawnCommanded(ogb_peer& peer, uint32_t connection, uint8_t localIndex)
{
	ogsession::SessionAuthorityPlayers* const desk = peer.host->runtime().authorityPlayers();
	if (desk == nullptr)
		return OGB_BAD_STATE;
	if (peer.commanded.contains({ connection, localIndex }) || peer.host->seatSimId(connection, localIndex).has_value())
		return OGB_BAD_STATE;
	if (!desk->hostCharacterAdded())
	{
		logCommandLine("[Warning][OgbCapi.Command] spawn conn=%u index=%u refused: no seat is free", connection,
			static_cast<unsigned>(localIndex));
		return OGB_LOCAL_PLAYER_LIMIT;
	}
	ogbCapi::Host& host = *peer.host;
	const ogsimhoststd::StdPoseLookup poseOf = [&host](uint32_t simId) { return host.renderSink().readAnchor(simId); };
	std::optional<std::pair<uint32_t, SimulatableBrawler>> seat = host.game().seatEntity(connection, localIndex, poseOf);
	if (!seat.has_value())
	{
		desk->hostCharacterRemoved();
		logCommandLine("[Warning][OgbCapi.Command] spawn conn=%u index=%u refused: the game seats no character", connection,
			static_cast<unsigned>(localIndex));
		return OGB_LOCAL_PLAYER_LIMIT;
	}
	const uint32_t simId = seat->first;
	peer.commanded[{ connection, localIndex }] = simId;
	host.addEntity(ogbCapi::Entity{ simId, connection, false, std::move(seat->second), {}, localIndex });
	logCommandLine("[OgbCapi.Command] spawned conn=%u index=%u id=%u", connection, static_cast<unsigned>(localIndex), simId);
	return OGB_OK;
}

void despawnCommanded(ogb_peer& peer, std::map<std::pair<uint32_t, uint8_t>, uint32_t>::iterator seat, const char* why)
{
	const auto [connection, localIndex] = seat->first;
	const uint32_t simId = seat->second;
	peer.commanded.erase(seat);
	// ⛔G-26  docs/OgbCapi-guards.md
	peer.host->removeEntity(simId);
	if (ogsession::SessionAuthorityPlayers* const desk = peer.host->runtime().authorityPlayers())
		desk->hostCharacterRemoved();
	logCommandLine("[OgbCapi.Command] despawned conn=%u index=%u id=%u why=%s", connection, static_cast<unsigned>(localIndex), simId, why);
}

void despawnConnection(ogb_peer& peer, uint32_t connection, const char* why)
{
	for (auto seat = peer.commanded.begin(); seat != peer.commanded.end();)
	{
		const auto next = std::next(seat);
		if (seat->first.first == connection)
			despawnCommanded(peer, seat, why);
		seat = next;
	}
}

void serviceCommands(ogb_peer& peer)
{
	for (auto left = peer.connectionsLeft.begin(); left != peer.connectionsLeft.end(); left = peer.connectionsLeft.erase(left))
		despawnConnection(peer, *left, "disconnected");
	if (!peer.matchRunning)
		return;
	for (const uint32_t connection : peer.connected)
	{
		if (!peer.matchSpawned.insert(connection).second)
			continue;
		if (!peer.commanded.contains({ connection, brawlerLocalPlayers::kPrimaryIndex }))
			(void)spawnCommanded(peer, connection, brawlerLocalPlayers::kPrimaryIndex);
	}
}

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
		if (const ogb_status slots = validateWorldSlots(*config, *manifest); slots != OGB_OK)
			return slots;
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
		const ogbWorld::StreamerSetup& setup = peer->world->setup();
		OG_CHECK(static_cast<double>(setup.guard.vMax) * setup.guard.tickSeconds > 0.0,
			"createPeer: a brawler moves a positive distance per tick (vMax * tickSeconds > 0), so the start budget is finite");
		OG_CHECK(setup.config.teleportTargetRadiusMetres >= setup.guard.guardMetres,
			"createPeer: the target radius is at least G, as staticStreamConfig derives it, so the start budget is not negative");
		peer->startBudgetTicks = ogbWorld::startBudgetTicks(setup.guard, setup.config);
		peer->startReach = ogbWorld::startReachOf(setup.guard, setup.config);
		peer->streamedChanges.configure(streamedConfigOf(*manifest, peer->world->slotCount()));
	}
	const ognet::Role role = peer->isAuthority() ? ognet::Role::Server : ognet::Role::Client;
	peer->backend = std::make_unique<ognet::BsdDatagramBackend>(ogsimhoststd::udpBackendOptions(role, *bindAddress));
	peer->events.onRecord(&logEventRecord);
	peer->stepTap.bind([peer](const TickOutcome& outcome) { observeStep_Step(*peer, outcome); });
	ogbCapi::t_capturingChanges = &peer->streamedChanges;
	ogbCapi::t_capturingTap = &peer->stepTap;
	peer->host.emplace(*peer->backend, endpointConfigOf(*config, manifest), gameConfigOf(*config, manifest));
	ogbCapi::t_capturingChanges = nullptr;
	ogbCapi::t_capturingTap = nullptr;
	if (!peer->isAuthority())
		peer->host->startClientsAtAuthority();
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
	peer->deriveConfig = ogbEvents::DeriveConfig{ peer->host->runtime().editStaticData().m_ringoutStaticData.respawnDelayTicks,
		static_cast<double>(ogbCapi::BrawlerBevyNetConfig::tickFrequencyHz) };
	// ⛔G-06  docs/OgbCapi-guards.md
	peer->host->startSession(ShippedNetcodeConfig{}, floorWorldOf(peer->config, peer->world.has_value()), deskConfigOf(peer->config));
	peer->streamedChanges.drainOnOwnerThread();
	// ⛔G-18  docs/OgbCapi-guards.md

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
	// ⛔G-20  docs/OgbCapi-guards.md
	if (!peer->isAuthority() && peer->phase == OGB_PHASE_STARTED)
		stageControls(*peer);
	peer->host->frame(frame_delta_seconds);
	peer->lastFrameSeconds = frame_delta_seconds;
	if (!peer->isAuthority())
		serviceClientFrame(*peer);
	if (peer->phase == OGB_PHASE_STARTED)
	{
		if (peer->isAuthority())
			serviceCommands(*peer);
		serviceEvents(*peer, true);
		serviceWorld(*peer);
		visualizeBrawlers(*peer, static_cast<float>(frame_delta_seconds));
	}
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
	peer->scriptedAim[local_index] = synced.aimDirection;
	peer->scriptedInput[local_index] = synced;
	return OGB_OK;
}

extern "C" ogb_status ogb_peer_set_controls(ogb_peer* peer, uint32_t local_index, const ogb_controls* controls)
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	if (controls == nullptr)
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status prefix = checkReservedListPrefix(controls->struct_size, controls->abi_version, sizeof(ogb_controls));
		prefix != OGB_OK)
		return prefix;
	if (const ogb_status index = checkLocalIndex(local_index); index != OGB_OK)
		return index;
	if (!ogbControls::valid(*controls))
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
	controlsOf(*peer, simId)->apply(*controls);
	return OGB_OK;
}

ogbControls::LocalControls* ogbControls::localControlsOf(ogb_peer* peer, uint32_t localIndex)
{
	if (enter(peer) != OGB_OK || localIndex >= OGB_MAX_LOCAL_PLAYERS)
		return nullptr;
	uint32_t simId = peer->ownSimId;
	if (localIndex != brawlerLocalPlayers::kPrimaryIndex)
	{
		const brawlerLocalPlayers::LocalPlayer& player = peer->localPlayers.players()[localIndex];
		simId = player.state == brawlerLocalPlayers::State::Live ? static_cast<uint32_t>(player.simId) : 0u;
	}
	const auto controls = peer->controls.find(simId);
	return simId != 0u && controls != peer->controls.end() ? controls->second.get() : nullptr;
}

const ogbPresent::PeerViz* ogbPresent::peerVizOf(ogb_peer* peer)
{
	return enter(peer) == OGB_OK ? peer->viz.get() : nullptr;
}

std::size_t ogbPresent::vizStateCountOf(ogb_peer* peer)
{
	return enter(peer) == OGB_OK ? peer->vizStates.size() : 0u;
}

std::size_t ogbPresent::vizVolumeCountOf(ogb_peer* peer)
{
	return enter(peer) == OGB_OK ? peer->vizVolumes : 0u;
}

ogbPresent::VizInputCounts ogbPresent::vizInputCountsOf(ogb_peer* peer)
{
	return enter(peer) == OGB_OK ? peer->vizInputs : VizInputCounts{};
}

extern "C" ogb_status ogb_peer_present(ogb_peer* peer, ogb_present* out_present)
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	if (out_present == nullptr)
		return OGB_INVALID_ARGUMENT;
	const std::size_t size = out_present->struct_size == kPresentBeforeDrawListBytes ? kPresentBeforeDrawListBytes : sizeof(ogb_present);
	if (const ogb_status prefix = checkReservedListPrefix(out_present->struct_size, out_present->abi_version, size); prefix != OGB_OK)
		return prefix;
	if (out_present->element_size != sizeof(ogb_pose_frame))
		return OGB_BAD_SIZE;
	if (size == sizeof(ogb_present))
	{
		std::memset(reinterpret_cast<unsigned char*>(out_present) + kPresentBeforeDrawListBytes, 0,
			sizeof(ogb_present) - kPresentBeforeDrawListBytes);
		if (peer->viz && peer->phase == OGB_PHASE_STARTED)
			peer->viz->writeView(*out_present);
	}
	peer->poseFrames.clear();
	if (peer->phase == OGB_PHASE_STARTED)
	{
		const ogsimhoststd::PeerScope scope(peer->context);
		for (const auto& [simId, pose] : peer->host->renderSink().poses())
		{
			if (!pose.applied)
				continue;
			if (const std::optional<brawlerPresentation::BrawlerPoseFrame> frame = poseFrameFor(*peer, simId, pose.position))
				peer->poseFrames.push_back(poseFrameRecord(*frame));
		}
	}
	out_present->poses = peer->poseFrames.data();
	out_present->pose_count = static_cast<uint32_t>(peer->poseFrames.size());
	return OGB_OK;
}

extern "C" ogb_status ogb_humanoid_model(ogb_humanoid_model_data* out_model)
{
	if (out_model == nullptr)
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status prefix = checkReservedListPrefix(out_model->struct_size, out_model->abi_version, sizeof(ogb_humanoid_model_data));
		prefix != OGB_OK)
		return prefix;
	if (out_model->reserved0 != 0u)
		return OGB_INVALID_ARGUMENT;
	const brawlerModel::BrawlerModel& model = sharedBrawlerModel();
	out_model->positions = &model.positions.front().x;
	out_model->normals = &model.normals.front().x;
	out_model->uvs = &model.uvs.front().x;
	out_model->tangents = &model.tangents.front().x;
	out_model->indices = model.indices.data();
	out_model->vertex_count = static_cast<uint32_t>(model.positions.size());
	out_model->index_count = static_cast<uint32_t>(model.indices.size());
	out_model->root_to_model_offset[0] = model.rootToModelOffset.x;
	out_model->root_to_model_offset[1] = model.rootToModelOffset.y;
	out_model->root_to_model_offset[2] = model.rootToModelOffset.z;
	return OGB_OK;
}

extern "C" ogb_status ogb_palette(ogb_palette_data* out_palette)
{
	if (out_palette == nullptr)
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status prefix = checkReservedListPrefix(out_palette->struct_size, out_palette->abi_version, sizeof(ogb_palette_data));
		prefix != OGB_OK)
		return prefix;
	if (out_palette->reserved0 != 0u)
		return OGB_INVALID_ARGUMENT;
	out_palette->tint_count = OGB_PALETTE_TINT_COUNT;
	out_palette->viz_color_count = OGB_PALETTE_VIZ_COLOR_COUNT;
	for (uint32_t index = 0u; index < OGB_PALETTE_TINT_COUNT; ++index)
	{
		const vizPalette::LinearColor& tint = vizPalette::kBrawlerPalette[index];
		out_palette->tints[index][0] = tint.r;
		out_palette->tints[index][1] = tint.g;
		out_palette->tints[index][2] = tint.b;
		out_palette->tints[index][3] = tint.a;
	}
	for (uint32_t index = 0u; index < OGB_PALETTE_VIZ_COLOR_COUNT; ++index)
	{
		const vizPalette::Srgb8Color color = vizPalette::vizColor(index);
		out_palette->viz_colors[index][0] = color.r;
		out_palette->viz_colors[index][1] = color.g;
		out_palette->viz_colors[index][2] = color.b;
		out_palette->viz_colors[index][3] = color.a;
	}
	return OGB_OK;
}

extern "C" ogb_status ogb_camera_settings_init(ogb_camera_settings* settings)
{
	if (settings == nullptr)
		return OGB_INVALID_ARGUMENT;
	*settings = cameraSettingsRecord(ogbCamera::Settings{});
	return OGB_OK;
}

extern "C" ogb_status ogb_peer_set_camera_settings(ogb_peer* peer, const ogb_camera_settings* settings)
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	if (settings == nullptr)
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status prefix = checkPrefix(settings->struct_size, settings->abi_version, sizeof(ogb_camera_settings)); prefix != OGB_OK)
		return prefix;
	const std::optional<ogbCamera::Settings> parsed = cameraSettingsOf(*settings);
	if (!parsed.has_value())
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status role = checkClientRole(*peer); role != OGB_OK)
		return role;
	peer->cameraSettings = *parsed;
	peer->camera = ogbCamera::Camera(*parsed);
	peer->cameraFrame = 0u;
	return OGB_OK;
}

extern "C" ogb_status ogb_peer_camera(ogb_peer* peer, uint32_t local_index, float aspect, ogb_camera_view* out_view)
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	if (out_view == nullptr)
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status prefix = checkPrefix(out_view->struct_size, out_view->abi_version, sizeof(ogb_camera_view)); prefix != OGB_OK)
		return prefix;
	if (const ogb_status index = checkLocalIndex(local_index); index != OGB_OK)
		return index;
	if (!std::isfinite(aspect) || !(aspect > 0.f))
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status role = checkClientRole(*peer); role != OGB_OK)
		return role;
	if (peer->phase != OGB_PHASE_OPENED && peer->phase != OGB_PHASE_STARTED)
		return OGB_BAD_STATE;

	// ⛔G-14  docs/OgbCapi-guards.md
	if (peer->cameraFrame == peer->frames + 1u)
	{
		*out_view = peer->cameraView;
		return OGB_OK;
	}
	ogb_camera_view view{};
	view.struct_size = sizeof(ogb_camera_view);
	view.abi_version = OGB_ABI_VERSION;
	view.mode = OGB_CAMERA_NONE;

	std::vector<ogbCamera::LocalBrawler>& brawlers = peer->cameraBrawlers;
	brawlers.clear();
	std::array<std::optional<uint8_t>, OGB_MAX_LOCAL_PLAYERS> listedIndex{};
	if (peer->phase == OGB_PHASE_STARTED)
	{
		const ogsimhoststd::PeerScope scope(peer->context);
		const auto& poses = peer->host->renderSink().poses();
		for (uint8_t index = 0u; index < OGB_MAX_LOCAL_PLAYERS; ++index)
		{
			uint32_t simId = 0u;
			if (index == brawlerLocalPlayers::kPrimaryIndex)
				simId = peer->ownSimId;
			// ⛔G-22  docs/OgbCapi-guards.md
			else if (const brawlerLocalPlayers::LocalPlayer& player = peer->localPlayers.players()[index];
					 player.state == brawlerLocalPlayers::State::Live)
				simId = static_cast<uint32_t>(player.simId);
			if (simId == 0u)
				continue;
			const auto pose = poses.find(simId);
			if (pose == poses.end() || !pose->second.applied)
				continue;
			const std::optional<brawlerPresentation::BrawlerPoseFrame> frame = poseFrameFor(*peer, simId, pose->second.position);
			if (!frame.has_value())
				continue;
			ogbCamera::LocalBrawler brawler;
			brawler.simId = simId;
			brawler.root = frame->rootPosition;
			brawler.guardUp = frame->guardUp;
			brawler.supported = (frame->flags & brawlerPresentation::kPoseFlagSupported) != 0u;
			if (const auto controls = peer->controls.find(simId); controls != peer->controls.end() && controls->second->driven())
				brawler.controls = controls->second->takeSoloLookControls();
			listedIndex[brawlers.size()] = index;
			brawlers.push_back(brawler);
		}
	}
	const ogbCamera::Settings& settings = peer->cameraSettings;
	std::optional<ogbCamera::View> solved;
	{
		const ogsimhoststd::PeerScope scope(peer->context);
		solved = peer->camera.step(settings, static_cast<float>(peer->lastFrameSeconds), aspect, brawlers,
			[&](const glm::vec3& from, const glm::vec3& delta) -> std::optional<float>
		{
			auto& query = peer->host->runtime().editVizQuery();
			if (!peer->cameraProbe.has_value() || peer->cameraProbeRadius != settings.probeRadiusMetres)
			{
				peer->cameraProbe = query.registerVolume(QueryVolumeDescriptor{ SphereGeometry{ settings.probeRadiusMetres },
					collisionCategory::worldOnly, glm::mat4(1.f), collisionCategory::queryRouting }, BodyId{});
				peer->cameraProbeRadius = settings.probeRadiusMetres;
			}
			const SweepHit hit = query.sweep(*peer->cameraProbe, glm::translate(glm::mat4(1.f), from), delta);
			return hit.blocked ? std::optional<float>(hit.fraction) : std::nullopt;
		});
	}
	peer->cameraForward.fill(std::nullopt);
	if (solved.has_value())
	{
		writeCameraView(*solved, view);
		for (std::size_t listed = 0u; listed < brawlers.size(); ++listed)
			peer->cameraForward[*listedIndex[listed]] = solved->forward;
	}
	peer->cameraView = view;
	peer->cameraFrame = peer->frames + 1u;
	*out_view = view;
	return OGB_OK;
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
	manifest->anchor_range_metres = worldAnchorRange::kDefaultRangeMetres;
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

extern "C" ogb_status ogb_hud_create(ogb_hud** out_hud)
{
	if (out_hud == nullptr)
		return OGB_INVALID_ARGUMENT;
	*out_hud = new (std::nothrow) ogb_hud{};
	return *out_hud == nullptr ? OGB_OPEN_FAILED : OGB_OK;
}

extern "C" ogb_status ogb_hud_destroy(ogb_hud* hud)
{
	if (hud == nullptr)
		return OGB_INVALID_ARGUMENT;
	delete hud;
	return OGB_OK;
}

extern "C" ogb_status ogb_match_hud_init(ogb_match_hud* state)
{
	if (state == nullptr)
		return OGB_INVALID_ARGUMENT;
	ogbHud::initMatchHud(*state);
	return OGB_OK;
}

extern "C" ogb_status ogb_hud_settings_init(ogb_hud_settings* settings)
{
	if (settings == nullptr)
		return OGB_INVALID_ARGUMENT;
	ogbHud::initSettings(*settings);
	return OGB_OK;
}

extern "C" ogb_status ogb_hud_string(uint32_t which, const char** out_text, uint32_t* out_length)
{
	if (out_text == nullptr || out_length == nullptr)
		return OGB_INVALID_ARGUMENT;
	if (which < OGB_HUD_STRING_LOCAL_PLAYER_LIMIT || which > OGB_HUD_STRING_LOCAL_COOP_HINT)
		return OGB_INVALID_ARGUMENT;
	const std::string& text = ogbHud::hudString(which);
	*out_text = text.c_str();
	*out_length = static_cast<uint32_t>(text.size());
	return OGB_OK;
}

extern "C" ogb_status ogb_hud_build(ogb_hud* hud, const ogb_match_hud* state, const ogb_text_measure* measure, ogb_hud_list* out_list)
{
	if (hud == nullptr || state == nullptr || !ogbHud::validMeasure(measure))
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status out = checkHudOut(out_list); out != OGB_OK)
		return out;
	if (const ogb_status prefix = checkPrefix(state->struct_size, state->abi_version, sizeof(ogb_match_hud)); prefix != OGB_OK)
		return prefix;
	emptyHudView(*out_list);
	const std::optional<hudDrawList::MatchHud> match = ogbHud::matchHudOf(*state);
	if (!match.has_value())
	{
		hud->published.clear();
		return OGB_INVALID_ARGUMENT;
	}
	const ogb_status built = hud->published.build(*match, *measure);
	hud->published.writeView(*out_list);
	return built;
}

extern "C" ogb_status ogb_peer_hud(ogb_peer* peer, const ogb_hud_settings* settings, const ogb_text_measure* measure, ogb_hud_list* out_list)
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	if (settings == nullptr || !ogbHud::validMeasure(measure))
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status out = checkHudOut(out_list); out != OGB_OK)
		return out;
	if (const ogb_status prefix = checkPrefix(settings->struct_size, settings->abi_version, sizeof(ogb_hud_settings)); prefix != OGB_OK)
		return prefix;
	if ((settings->flags & ~ogbHud::kSettingsFlags) != 0u || !ogbHud::finiteCanvas(settings->canvas_width, settings->canvas_height))
		return OGB_INVALID_ARGUMENT;
	emptyHudView(*out_list);
	const ogb_status built = peer->hud.build(matchHudOfPeer(*peer, *settings), *measure);
	peer->hud.writeView(*out_list);
	return built;
}

extern "C" ogb_status ogb_peer_poll_events(ogb_peer* peer, ogb_event* out, uint32_t element_size, uint32_t capacity, uint32_t* out_count)
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	if (out_count == nullptr || (out == nullptr && capacity > 0u))
		return OGB_INVALID_ARGUMENT;
	if (element_size != sizeof(ogb_event))
		return OGB_BAD_SIZE;
	if (capacity == 0u)
	{
		*out_count = static_cast<uint32_t>(peer->events.queued());
		return OGB_OK;
	}
	uint32_t count = 0u;
	ogbEvents::Record record;
	while (count < capacity && peer->events.take(&record, 1u) == 1u)
	{
		const ogbEvents::Observation& observation = record.observation;
		ogb_event& entry = out[count];
		entry = ogb_event{};
		entry.tick = observation.tick;
		entry.kind = observation.kind;
		entry.sim_id = observation.simId;
		entry.other_id = observation.otherId;
		entry.confirmed = record.confirmed;
		entry.flags = record.flags;
		entry.local[0] = observation.position.x;
		entry.local[1] = observation.position.y;
		entry.local[2] = observation.position.z;
		entry.observed_tick = observation.observedTick;
		// ⛔G-30  docs/OgbCapi-guards.md
		const glm::dvec3 world = peer->anchor.toWorld(observation.position);
		entry.world[0] = world.x;
		entry.world[1] = world.y;
		entry.world[2] = world.z;
		++count;
	}
	*out_count = count;
	return OGB_OK;
}

extern "C" ogb_status ogb_command_init(ogb_command* command, uint32_t kind)
{
	if (command == nullptr)
		return OGB_INVALID_ARGUMENT;
	*command = ogb_command{};
	command->struct_size = sizeof(ogb_command);
	command->abi_version = OGB_ABI_VERSION;
	command->kind = kind;
	return OGB_OK;
}

extern "C" ogb_status ogb_peer_command(ogb_peer* peer, const ogb_command* command)
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	if (command == nullptr)
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status prefix = checkPrefix(command->struct_size, command->abi_version, sizeof(ogb_command)); prefix != OGB_OK)
		return prefix;
	if (!peer->isAuthority())
		return OGB_WRONG_ROLE;
	if (command->kind < OGB_COMMAND_START_MATCH || command->kind > OGB_COMMAND_DESPAWN)
		return OGB_INVALID_ARGUMENT;
	// ⛔G-27  docs/OgbCapi-guards.md
	if (peer->phase != OGB_PHASE_STARTED || peer->config.seat_primary_on_connect != 0u)
		return OGB_BAD_STATE;
	const ogsimhoststd::PeerScope scope(peer->context);
	const uint32_t connection = command->connection;
	switch (command->kind)
	{
	case OGB_COMMAND_START_MATCH:
		logCommandLine("[OgbCapi.Command] %s connected=%u", commandKindName(command->kind), static_cast<unsigned>(peer->connected.size()));
		peer->matchRunning = true;
		peer->matchSpawned.clear();
		serviceCommands(*peer);
		return OGB_OK;
	case OGB_COMMAND_STOP_MATCH:
		logCommandLine("[OgbCapi.Command] %s spawned=%u", commandKindName(command->kind), static_cast<unsigned>(peer->commanded.size()));
		peer->matchRunning = false;
		while (!peer->commanded.empty())
			despawnCommanded(*peer, peer->commanded.begin(), "stop_match");
		return OGB_OK;
	default:
		break;
	}
	// ⛔G-28  docs/OgbCapi-guards.md
	if (command->local_index != brawlerLocalPlayers::kPrimaryIndex)
		return OGB_INVALID_ARGUMENT;
	if (!peer->connected.contains(connection))
		return OGB_NOT_CONNECTED;
	if (command->kind == OGB_COMMAND_SPAWN)
	{
		logCommandLine("[OgbCapi.Command] %s conn=%u index=%u", commandKindName(command->kind), connection,
			static_cast<unsigned>(command->local_index));
		return spawnCommanded(*peer, connection, command->local_index);
	}
	const auto seat = peer->commanded.find({ connection, command->local_index });
	if (seat == peer->commanded.end())
		return OGB_BAD_STATE;
	logCommandLine("[OgbCapi.Command] %s conn=%u index=%u", commandKindName(command->kind), connection,
		static_cast<unsigned>(command->local_index));
	despawnCommanded(*peer, seat, "despawn");
	return OGB_OK;
}

extern "C" ogb_status ogb_peer_connections(ogb_peer* peer, uint32_t* out, uint32_t capacity, uint32_t* out_count)
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	if (out_count == nullptr || (out == nullptr && capacity > 0u))
		return OGB_INVALID_ARGUMENT;
	if (!peer->isAuthority())
		return OGB_WRONG_ROLE;
	uint32_t count = 0u;
	for (const uint32_t connection : peer->connected)
	{
		if (count < capacity)
			out[count] = connection;
		++count;
	}
	*out_count = count;
	return OGB_OK;
}
