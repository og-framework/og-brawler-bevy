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

std::array<uint8_t, OGB_WORLD_IDENTITY_BYTES> worldIdentityOf(const ogb_peer_config& config)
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

bool inRange(uint32_t value, uint32_t low, uint32_t high)
{
	return value >= low && value <= high;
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

BrawlerStdGameConfig gameConfigOf(const ogb_peer_config& config)
{
	BrawlerStdGameConfig gameConfig;
	for (uint32_t point = 0u; point < config.spawn_point_count; ++point)
	{
		char name[16] = {};
		std::snprintf(name, sizeof(name), "spawn_%02u", point);
		const float (&xyz)[3] = config.spawn_points[point];
		gameConfig.spawnPlacements.push_back(brawlerRingout::LevelSpawnPoint{ name, glm::vec3(xyz[0], xyz[1], xyz[2]) });
	}
	if (config.has_kill_plane != 0u)
		gameConfig.killPlaneHeight = config.kill_plane_height;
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

ognet::EndpointConfig endpointConfigOf(const ogb_peer_config& config)
{
	ognet::EndpointConfig endpoint;
	endpoint.role = config.role == OGB_ROLE_AUTHORITY ? ognet::Role::Server : ognet::Role::Client;
	endpoint.bind.port = config.bind_port;
	const std::array<uint8_t, OGB_WORLD_IDENTITY_BYTES> identity = worldIdentityOf(config);
	std::memcpy(endpoint.buildIdentity.data(), identity.data(), identity.size());
	return endpoint;
}

StaticWorldDescription floorWorldOf(const ogb_peer_config& config)
{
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
	const std::array<uint8_t, OGB_WORLD_IDENTITY_BYTES> identity = worldIdentityOf(*config);
	std::memcpy(out_identity, identity.data(), identity.size());
	return OGB_OK;
}

extern "C" ogb_status ogb_peer_create(const ogb_peer_config* config, ogb_peer** out_peer)
{
	if (out_peer == nullptr)
		return OGB_INVALID_ARGUMENT;
	*out_peer = nullptr;
	if (const ogb_status valid = validateConfig(config); valid != OGB_OK)
		return valid;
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
	const ognet::Role role = peer->isAuthority() ? ognet::Role::Server : ognet::Role::Client;
	peer->backend = std::make_unique<ognet::BsdDatagramBackend>(ogsimhoststd::udpBackendOptions(role, *bindAddress));
	peer->host.emplace(*peer->backend, endpointConfigOf(*config), gameConfigOf(*config));
	*out_peer = peer;
	return OGB_OK;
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
	// ⛔G-06  docs/OgbCapi-guards.md
	peer->host->startSession(ShippedNetcodeConfig{}, floorWorldOf(peer->config), deskConfigOf(peer->config));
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
			for (int axis = 0; axis < 3; ++axis)
				entry.world[axis] = static_cast<double>(entry.local[axis]);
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
	out_anchor[0] = 0.0;
	out_anchor[1] = 0.0;
	out_anchor[2] = 0.0;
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
	if (const ogb_status prefix = checkPrefix(out_wanted->struct_size, out_wanted->abi_version, sizeof(ogb_world_wanted)); prefix != OGB_OK)
		return prefix;
	return OGB_NOT_IMPLEMENTED;
}

extern "C" ogb_status ogb_peer_world_offer(ogb_peer* peer, const ogb_world_offer* offer)
{
	if (const ogb_status entered = enter(peer); entered != OGB_OK)
		return entered;
	if (offer == nullptr)
		return OGB_INVALID_ARGUMENT;
	if (const ogb_status prefix = checkPrefix(offer->struct_size, offer->abi_version, sizeof(ogb_world_offer)); prefix != OGB_OK)
		return prefix;
	return OGB_NOT_IMPLEMENTED;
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
