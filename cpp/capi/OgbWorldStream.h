#pragma once
// SPDX-License-Identifier: BUSL-1.1
// docs/OgbWorld-rationale.md

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <utility>
#include <vector>

#include "glm/gtc/matrix_transform.hpp"
#include "og_brawler.h"
#include "OGSimulation/QueryGeometry.h"
#include "OGSimulation/StaticBatch.h"
#include "OGSimulation/StaticGeometry.h"
#include "OGSimulation/StaticStreamPolicy.h"
#include "OGSimulation/WorldAnchor.h"

namespace ogbWorld
{
inline constexpr uint64_t kFnvOffset = 0xcbf29ce484222325ull;
inline constexpr uint64_t kFnvPrime  = 0x100000001b3ull;
inline constexpr uint32_t kChunkHashVersion = 1u;
inline constexpr uint32_t kIdentityMagic    = 0x5742474Fu;
inline constexpr uint32_t kIdentityVersion  = 1u;

class Fnv
{
public:
	constexpr void byte(uint8_t value) { m_state = (m_state ^ value) * kFnvPrime; }

	constexpr void bytes(const uint8_t* data, std::size_t count)
	{
		for (std::size_t index = 0u; index < count; ++index)
			byte(data[index]);
	}

	constexpr void u16(uint16_t value)
	{
		byte(static_cast<uint8_t>(value));
		byte(static_cast<uint8_t>(value >> 8u));
	}

	constexpr void u32(uint32_t value)
	{
		for (uint32_t shift = 0u; shift < 32u; shift += 8u)
			byte(static_cast<uint8_t>(value >> shift));
	}

	constexpr void u64(uint64_t value)
	{
		for (uint32_t shift = 0u; shift < 64u; shift += 8u)
			byte(static_cast<uint8_t>(value >> shift));
	}

	void f32(float value) { u32(std::bit_cast<uint32_t>(value)); }
	void f64(double value) { u64(std::bit_cast<uint64_t>(value)); }

	constexpr uint64_t state() const { return m_state; }

private:
	uint64_t m_state = kFnvOffset;
};

static_assert([] { Fnv hash; return hash.state(); }() == 0xcbf29ce484222325ull
		&& [] { Fnv hash; hash.byte('a'); return hash.state(); }() == 0xaf63dc4c8601ec8cull,
	"ogbWorld::Fnv is FNV-1a 64, og-terrain's fnv1a64: the empty input and \"a\" give the published vectors");

inline float decodeU16(double scale, double offset, uint16_t raw)
{
	return static_cast<float>(offset + scale * static_cast<double>(raw));
}

inline uint64_t chunkContentHash(const ogb_world_offer& offer)
{
	Fnv hash;
	const bool u16 = offer.height_encoding == OGB_HEIGHTS_U16;
	const uint8_t magic[4] = { 'O', 'G', 'T', static_cast<uint8_t>(u16 ? 'U' : 'C') };
	hash.bytes(magic, sizeof(magic));
	hash.u32(kChunkHashVersion);
	hash.u32(offer.cells);
	hash.f32(offer.spacing);
	hash.u32(static_cast<uint32_t>(offer.cx));
	hash.u32(static_cast<uint32_t>(offer.cz));
	if (u16)
	{
		hash.f64(offer.u16_scale);
		hash.f64(offer.u16_offset);
		for (uint32_t sample = 0u; sample < offer.sample_count; ++sample)
			hash.u16(offer.heights_u16[sample]);
	}
	else
	{
		for (uint32_t sample = 0u; sample < offer.sample_count; ++sample)
			hash.f32(offer.heights_f32[sample]);
	}
	const bool anyHole = offer.holes != nullptr
		&& std::any_of(offer.holes, offer.holes + offer.sample_count, [](uint8_t hole) { return hole != 0u; });
	if (anyHole)
	{
		const uint8_t holeMagic[4] = { 'H', 'O', 'L', 'E' };
		hash.bytes(holeMagic, sizeof(holeMagic));
		hash.bytes(offer.holes, offer.sample_count);
	}
	return hash.state();
}

inline double canonicalZero(double value)
{
	return value == 0.0 ? 0.0 : value;
}

inline float canonicalZero(float value)
{
	return value == 0.f ? 0.f : value;
}

inline std::array<uint8_t, OGB_WORLD_IDENTITY_BYTES> worldIdentity(const ogb_world_manifest& manifest)
{
	std::vector<uint8_t> body;
	const auto put = [&body](const void* data, std::size_t count)
	{
		const uint8_t* const bytes = static_cast<const uint8_t*>(data);
		body.insert(body.end(), bytes, bytes + count);
	};
	const auto u32 = [&put](uint32_t value)
	{
		const uint8_t bytes[4] = { static_cast<uint8_t>(value), static_cast<uint8_t>(value >> 8u), static_cast<uint8_t>(value >> 16u),
			static_cast<uint8_t>(value >> 24u) };
		put(bytes, sizeof(bytes));
	};
	const auto u64 = [&u32](uint64_t value)
	{
		u32(static_cast<uint32_t>(value));
		u32(static_cast<uint32_t>(value >> 32u));
	};
	const auto f32 = [&u32](float value) { u32(std::bit_cast<uint32_t>(canonicalZero(value))); };
	const auto f64 = [&u64](double value) { u64(std::bit_cast<uint64_t>(canonicalZero(value))); };
	u32(kIdentityMagic);
	u32(kIdentityVersion);
	for (const double value : manifest.anchor)
		f64(value);
	f64(manifest.lattice_origin_x);
	f64(manifest.lattice_origin_z);
	f32(manifest.spacing);
	u32(manifest.cells_per_chunk);
	f32(manifest.min_height);
	f32(manifest.max_height);
	u32(manifest.height_encoding);
	f64(manifest.u16_scale);
	f64(manifest.u16_offset);
	u32(manifest.grid_k);
	u32(manifest.bodies_per_slot);
	f32(manifest.kill_plane_margin);
	put(manifest.provider_identity, sizeof(manifest.provider_identity));

	std::array<uint8_t, OGB_WORLD_IDENTITY_BYTES> identity{};
	for (uint32_t lane = 0u; lane < OGB_WORLD_IDENTITY_BYTES / 8u; ++lane)
	{
		Fnv hash;
		hash.byte(static_cast<uint8_t>(lane));
		hash.bytes(body.data(), body.size());
		for (uint32_t index = 0u; index < 8u; ++index)
			identity[lane * 8u + index] = static_cast<uint8_t>(hash.state() >> (index * 8u));
	}
	return identity;
}

inline WorldAnchor anchorOf(const ogb_world_manifest& manifest)
{
	return WorldAnchor{ glm::dvec3(canonicalZero(manifest.anchor[0]), canonicalZero(manifest.anchor[1]), canonicalZero(manifest.anchor[2])) };
}

inline double anchorDistance(const glm::vec3& sim)
{
	const glm::dvec3 offset(sim);
	return std::sqrt(offset.x * offset.x + offset.y * offset.y + offset.z * offset.z);
}

struct Lattice
{
	double      originX = 0.0;
	double      originZ = 0.0;
	float       spacing = 1.f;
	uint32_t    cells = 64u;
	float       minY = 0.f;
	float       maxY = 0.f;
	uint32_t    encoding = OGB_HEIGHTS_F32;
	double      u16Scale = 0.0;
	double      u16Offset = 0.0;
	WorldAnchor anchor;

	uint32_t samplesPerSide() const { return cells + 1u; }
	uint32_t samplesPerChunk() const { return samplesPerSide() * samplesPerSide(); }
	double chunkMetres() const { return static_cast<double>(cells) * static_cast<double>(spacing); }

	glm::vec3 chunkCorner(int32_t cx, int32_t cz) const
	{
		// ⛔G-12  docs/OgbCapi-guards.md
		const double x = originX + static_cast<double>(cx) * chunkMetres();
		const double z = originZ + static_cast<double>(cz) * chunkMetres();
		return anchor.toSim(glm::dvec3(x, anchor.world.y, z));
	}

	float simHeight(float worldHeight) const
	{
		return anchor.toSim(glm::dvec3(anchor.world.x, static_cast<double>(worldHeight), anchor.world.z)).y;
	}

	ogb_world_chunk chunkOf(int32_t cx, int32_t cz) const
	{
		ogb_world_chunk chunk{};
		chunk.cx = cx;
		chunk.cz = cz;
		chunk.i0 = static_cast<int64_t>(cx) * static_cast<int64_t>(cells);
		chunk.j0 = static_cast<int64_t>(cz) * static_cast<int64_t>(cells);
		chunk.cols = samplesPerSide();
		chunk.rows = samplesPerSide();
		return chunk;
	}

	StaticBatchGrid grid() const
	{
		const glm::vec3 origin = chunkCorner(0, 0);
		StaticBatchGrid batches;
		batches.originX = origin.x;
		batches.originZ = origin.z;
		batches.cellMetres = static_cast<float>(chunkMetres());
		batches.minY = simHeight(minY);
		batches.maxY = simHeight(maxY);
		return batches;
	}
};

inline Lattice latticeOf(const ogb_world_manifest& manifest)
{
	Lattice lattice;
	lattice.originX = manifest.lattice_origin_x;
	lattice.originZ = manifest.lattice_origin_z;
	lattice.spacing = manifest.spacing;
	lattice.cells = manifest.cells_per_chunk;
	lattice.minY = manifest.min_height;
	lattice.maxY = manifest.max_height;
	lattice.encoding = manifest.height_encoding;
	lattice.u16Scale = manifest.u16_scale;
	lattice.u16Offset = manifest.u16_offset;
	lattice.anchor = anchorOf(manifest);
	return lattice;
}

struct Chunk
{
	int32_t              cx = 0;
	int32_t              cz = 0;
	std::vector<float>   heights;
	std::vector<uint8_t> holes;
	uint64_t             hash = 0u;
};

inline Chunk chunkOfOffer(const ogb_world_offer& offer, uint64_t hash)
{
	Chunk chunk;
	chunk.cx = offer.cx;
	chunk.cz = offer.cz;
	chunk.heights.resize(offer.sample_count);
	for (uint32_t sample = 0u; sample < offer.sample_count; ++sample)
	{
		chunk.heights[sample] = offer.height_encoding == OGB_HEIGHTS_U16
			? decodeU16(offer.u16_scale, offer.u16_offset, offer.heights_u16[sample])
			: offer.heights_f32[sample];
	}
	if (offer.holes != nullptr && std::any_of(offer.holes, offer.holes + offer.sample_count, [](uint8_t hole) { return hole != 0u; }))
		chunk.holes.assign(offer.holes, offer.holes + offer.sample_count);
	chunk.hash = hash;
	return chunk;
}

inline StaticWorldDescription heightFieldBatch(const Lattice& lattice, const Chunk& chunk, CollisionCategories categories,
	CollisionCategories blocking)
{
	StaticHeightField field;
	field.samplesPerSide = lattice.samplesPerSide();
	field.spacing = lattice.spacing;
	field.heights.resize(chunk.heights.size());
	std::transform(chunk.heights.begin(), chunk.heights.end(), field.heights.begin(),
		[&lattice](float worldHeight) { return lattice.simHeight(worldHeight); });
	field.holes = chunk.holes;

	StaticShapeDescriptor descriptor;
	descriptor.shape = std::move(field);
	descriptor.localToWorld = glm::translate(glm::mat4(1.f), lattice.chunkCorner(chunk.cx, chunk.cz));
	descriptor.categories = categories;
	descriptor.blockingCategories = blocking;
	descriptor.stableKey = gridBatchKey(chunk.cx, chunk.cz).value;

	StaticWorldDescription batch;
	batch.shapes.push_back(std::move(descriptor));
	return batch;
}

enum class ChangeOp : uint8_t
{
	Add,
	Remove
};

struct Change
{
	ChangeOp                                      op = ChangeOp::Add;
	StaticStreamBatch                             batch;
	uint64_t                                      hash = 0u;
	float                                         nearest = -1.f;
	std::shared_ptr<const StaticWorldDescription> shapes;
	uint64_t                                      index = 0u;
};

struct GroundCheck
{
	bool                        applied = false;
	uint64_t                    needed = 0u;
	std::vector<StaticBatchKey> collided;
};

struct Late
{
	StaticStreamBatch batch;
	float             nearest = -1.f;
};

struct FrameReport
{
	std::vector<Change>                changes;
	std::vector<Late>                  lateOnsets;
	std::vector<StaticStreamCollision> collisionOnsets;
	std::vector<StaticStreamBatch>     released;
};

enum class OfferOutcome : uint8_t
{
	Accepted,
	NotWanted
};

struct StreamerSetup
{
	Lattice                lattice;
	uint32_t               gridK = 8u;
	StaticStreamGuard      guard;
	StaticStreamConfig     config;
	uint32_t               ringDepthTicks = 0u;
	std::vector<glm::vec3> targets;
	CollisionCategories    categories;
	CollisionCategories    blocking;
};

inline ReservedGridSlotAssigner targetSlotsOf(const StreamerSetup& setup)
{
	return reserveGridSlots(setup.lattice.grid(), GridSlotAssigner{ setup.gridK, 0u }, setup.targets,
		setup.config.teleportTargetRadiusMetres);
}

inline float nearestOf(std::span<const glm::vec3> bodies, const StaticStreamBatch& batch)
{
	return bodies.empty() ? -1.f : std::sqrt(staticStreamNearestSquared(bodies, batch));
}

inline uint32_t startBudgetTicks(const StaticStreamGuard& guard, const StaticStreamConfig& config)
{
	const double perTick = static_cast<double>(guard.vMax) * guard.tickSeconds;
	const double slack = static_cast<double>(config.teleportTargetRadiusMetres) - static_cast<double>(guard.guardMetres);
	return static_cast<uint32_t>(std::floor(slack / perTick));
}

class StartTargets
{
public:
	void noteWaiting(uint32_t simId, const glm::vec3& position)
	{
		Target& target = m_targets[simId];
		if (!target.approved)
			target.position = position;
	}

	void approve(uint32_t simId, const glm::vec3& position)
	{
		m_targets[simId] = Target{ position, true };
	}

	bool counted(uint32_t simId) { return m_targets.erase(simId) > 0u; }

	template <typename F>
	void keepListed(F&& isListed)
	{
		std::erase_if(m_targets, [&isListed](const auto& entry) { return !isListed(entry.first); });
	}

	std::vector<glm::vec3> targets() const
	{
		std::vector<glm::vec3> out;
		out.reserve(m_targets.size());
		for (const auto& [simId, target] : m_targets)
			out.push_back(target.position);
		return out;
	}

	bool contains(uint32_t simId) const { return m_targets.contains(simId); }

private:
	struct Target
	{
		glm::vec3 position{ 0.f };
		bool      approved = false;
	};

	std::map<uint32_t, Target> m_targets;
};

struct StartWait
{
	uint64_t frames = 0u;
	double   seconds = 0.0;
};

struct Appearance
{
	bool                    first = false;
	std::optional<uint32_t> startTick;
};

struct StartReach
{
	double   metresPerTick = 0.0;
	uint32_t budgetTicks = 0u;
};

inline StartReach startReachOf(const StaticStreamGuard& guard, const StaticStreamConfig& config)
{
	return StartReach{ static_cast<double>(guard.vMax) * guard.tickSeconds, startBudgetTicks(guard, config) };
}

enum class StartPlacement : uint8_t
{
	Displayed,
	FirstHeld,
	Held,
	OwnedAfterHold,
	ExpiredHold,
};

struct Placement
{
	glm::vec3      position{ 0.f };
	StartPlacement kind = StartPlacement::Displayed;
	double         distance = 0.0;
	double         reach = 0.0;
	uint32_t       heldTicks = 0u;
};

class ClientStarts
{
public:
	StartWait noteWaiting(uint32_t simId, const StartWait& now) { return m_waits.try_emplace(simId, now).first->second; }

	bool noteUnder(uint32_t simId, StaticBatchKey key) { return m_under.emplace(simId, key.value).second; }

	void approve(uint32_t simId, uint32_t authorityTick, const glm::vec3& position)
	{
		m_starts[simId] = Start{ authorityTick, position };
		m_waits.erase(simId);
	}

	Appearance appeared(uint32_t simId)
	{
		if (!m_seen.insert(simId).second)
			return Appearance{};
		const auto started = m_starts.find(simId);
		if (started == m_starts.end())
			return Appearance{ true, std::nullopt };
		return Appearance{ true, started->second.tick };
	}

	Placement place(uint32_t simId, const glm::vec3& displayed, uint32_t tick, const StartReach& reach)
	{
		const auto started = m_starts.find(simId);
		if (started == m_starts.end() || started->second.owned)
			return Placement{ displayed };
		Start& start = started->second;
		const uint32_t age = tick > start.tick ? tick - start.tick : 0u;
		const double dx = static_cast<double>(displayed.x) - static_cast<double>(start.position.x);
		const double dy = static_cast<double>(displayed.y) - static_cast<double>(start.position.y);
		const double dz = static_cast<double>(displayed.z) - static_cast<double>(start.position.z);
		const double distance = std::sqrt(dx * dx + dy * dy + dz * dz);
		const double limit = reach.metresPerTick * (static_cast<double>(age) + 1.0);
		const uint32_t heldTicks = start.heldSince.has_value() && tick > *start.heldSince ? tick - *start.heldSince : 0u;
		if (distance <= limit || age > reach.budgetTicks)
		{
			start.owned = true;
			StartPlacement kind = StartPlacement::Displayed;
			if (start.heldSince.has_value())
				kind = distance <= limit ? StartPlacement::OwnedAfterHold : StartPlacement::ExpiredHold;
			return Placement{ displayed, kind, distance, limit, heldTicks };
		}
		if (start.heldSince.has_value())
			return Placement{ start.position, StartPlacement::Held, distance, limit, heldTicks };
		start.heldSince = tick;
		return Placement{ start.position, StartPlacement::FirstHeld, distance, limit, 0u };
	}

	template <typename F>
	void keepListed(F&& isListed)
	{
		std::erase_if(m_waits, [&isListed](const auto& wait) { return !isListed(wait.first); });
		std::erase_if(m_under, [&isListed](const auto& under) { return !isListed(under.first); });
	}

	template <typename F>
	void keepPresent(F&& isPresent)
	{
		for (auto seen = m_seen.begin(); seen != m_seen.end();)
		{
			if (isPresent(*seen))
			{
				++seen;
				continue;
			}
			m_starts.erase(*seen);
			seen = m_seen.erase(seen);
		}
	}

	bool seen(uint32_t simId) const { return m_seen.contains(simId); }
	bool started(uint32_t simId) const { return m_starts.contains(simId); }
	bool waiting(uint32_t simId) const { return m_waits.contains(simId); }

private:
	struct Start
	{
		uint32_t                tick = 0u;
		glm::vec3               position{ 0.f };
		bool                    owned = false;
		std::optional<uint32_t> heldSince;
	};

	std::map<uint32_t, StartWait>           m_waits;
	std::set<std::pair<uint32_t, uint64_t>> m_under;
	std::map<uint32_t, Start>               m_starts;
	std::set<uint32_t>                      m_seen;
};

class Streamer
{
public:
	explicit Streamer(StreamerSetup setup)
		: m_setup(std::move(setup))
		, m_grid(m_setup.lattice.grid())
		, m_slots(targetSlotsOf(m_setup))
		, m_policy(m_setup.config, m_setup.ringDepthTicks)
	{
		m_wanted = keysOf(startPlan().add);
	}

	const StreamerSetup& setup() const { return m_setup; }
	const StaticStreamCounts& counts() const { return m_policy.counts(); }
	uint32_t loadedCount() const { return static_cast<uint32_t>(m_policy.loaded().size()); }
	bool started() const { return m_started; }
	uint32_t slotCount() const { return m_slots.slotCount(); }
	uint32_t reservedCount() const { return static_cast<uint32_t>(m_slots.reserved().size()); }

	uint32_t heldCount(std::size_t index) const
	{
		const float radius = m_setup.config.teleportTargetRadiusMetres;
		const std::span<const glm::vec3> target(&m_setup.targets.at(index), 1u);
		return static_cast<uint32_t>(std::count_if(m_slots.reserved().begin(), m_slots.reserved().end(),
			[&](StaticBatchKey key)
			{
				return staticStreamNearestSquared(target, m_grid.batch(gridBatchX(key), gridBatchZ(key), m_slots)) <= radius * radius;
			}));
	}

	std::vector<StaticStreamBatch> wanted() const
	{
		std::vector<StaticStreamBatch> out;
		for (const auto& [key, batch] : m_wanted)
		{
			if (!m_offered.contains(key))
				out.push_back(batch);
		}
		return out;
	}

	OfferOutcome offer(Chunk chunk)
	{
		const StaticBatchKey key = gridBatchKey(chunk.cx, chunk.cz);
		if (!m_wanted.contains(key) || m_offered.contains(key))
			return OfferOutcome::NotWanted;
		m_offered.emplace(key, std::move(chunk));
		return OfferOutcome::Accepted;
	}

	bool startReady() const
	{
		return std::all_of(m_wanted.begin(), m_wanted.end(), [this](const auto& entry) { return m_offered.contains(entry.first); });
	}

	FrameReport start(uint32_t tick)
	{
		m_started = true;
		return frame(tick, {});
	}

	void setStartTargets(std::vector<glm::vec3> targets) { m_startTargets = std::move(targets); }

	GroundCheck groundApplied(const glm::vec3& position, uint64_t appliedChanges) const
	{
		GroundCheck check;
		check.applied = true;
		for (const StaticStreamBatch& batch :
			gridBatchesNear(m_grid, m_slots, std::span<const glm::vec3>(&position, 1u), m_setup.config.teleportTargetRadiusMetres))
		{
			if (m_colliding.contains(batch.key))
			{
				check.collided.push_back(batch.key);
				continue;
			}
			const auto added = m_addIndex.find(batch.key);
			if (added != m_addIndex.end())
				check.needed = std::max(check.needed, added->second);
			if (added == m_addIndex.end() || added->second > appliedChanges)
				check.applied = false;
		}
		return check;
	}

	FrameReport frame(uint32_t tick, std::span<const glm::vec3> bodies)
	{
		m_tick = std::max(m_tick, tick);
		FrameReport report;
		const std::vector<glm::vec3> targets = allTargets();
		const StaticStreamPlan plan = m_policy.plan(m_tick, bodies, targets, candidates(bodies, targets));
		for (const StaticStreamBatch& batch : plan.remove)
		{
			m_policy.recordRemoved(batch);
			Change change;
			change.op = ChangeOp::Remove;
			change.batch = batch;
			if (const auto loaded = m_loadedHash.find(batch.key); loaded != m_loadedHash.end())
			{
				change.hash = loaded->second;
				m_loadedHash.erase(loaded);
			}
			change.nearest = nearestOf(bodies, batch);
			change.index = ++m_changeIndex;
			m_addIndex.erase(batch.key);
			report.changes.push_back(std::move(change));
			report.released.push_back(batch);
		}
		std::map<StaticBatchKey, StaticStreamBatch> stillWanted;
		for (const StaticStreamBatch& batch : plan.add)
		{
			const auto offered = m_offered.find(batch.key);
			if (offered == m_offered.end())
			{
				stillWanted.emplace(batch.key, batch);
				continue;
			}
			m_policy.recordAdded(batch, m_tick);
			Change change;
			change.op = ChangeOp::Add;
			change.batch = batch;
			change.hash = offered->second.hash;
			change.nearest = nearestOf(bodies, batch);
			change.shapes = std::make_shared<const StaticWorldDescription>(
				heightFieldBatch(m_setup.lattice, offered->second, m_setup.categories, m_setup.blocking));
			m_loadedHash[batch.key] = offered->second.hash;
			m_offered.erase(offered);
			change.index = ++m_changeIndex;
			m_addIndex[batch.key] = change.index;
			report.changes.push_back(std::move(change));
		}
		std::map<StaticBatchKey, StaticStreamBatch> late;
		for (const StaticStreamBatch& batch : plan.late)
		{
			stillWanted.emplace(batch.key, batch);
			late.emplace(batch.key, batch);
			if (!m_late.contains(batch.key))
				report.lateOnsets.push_back(Late{ batch, nearestOf(bodies, batch) });
		}
		m_late = std::move(late);
		std::map<StaticBatchKey, StaticStreamCollision> colliding;
		for (const StaticStreamCollision& collision : plan.collisions)
		{
			colliding.emplace(collision.refused.key, collision);
			if (!m_colliding.contains(collision.refused.key))
				report.collisionOnsets.push_back(collision);
		}
		m_colliding = std::move(colliding);
		for (auto offered = m_offered.begin(); offered != m_offered.end();)
		{
			if (stillWanted.contains(offered->first))
			{
				++offered;
				continue;
			}
			report.released.push_back(m_grid.batch(offered->second.cx, offered->second.cz, m_slots));
			offered = m_offered.erase(offered);
		}
		m_wanted = std::move(stillWanted);
		return report;
	}

	StaticStreamPlan startPlan() const
	{
		return staticStream::wanted(m_setup.config, 0u, {}, m_setup.targets, candidates({}, m_setup.targets), {});
	}

private:
	static std::map<StaticBatchKey, StaticStreamBatch> keysOf(const std::vector<StaticStreamBatch>& batches)
	{
		std::map<StaticBatchKey, StaticStreamBatch> keys;
		for (const StaticStreamBatch& batch : batches)
			keys.emplace(batch.key, batch);
		return keys;
	}

	std::vector<glm::vec3> allTargets() const
	{
		std::vector<glm::vec3> targets = m_setup.targets;
		targets.insert(targets.end(), m_startTargets.begin(), m_startTargets.end());
		return targets;
	}

	std::vector<StaticStreamBatch> candidates(std::span<const glm::vec3> bodies, std::span<const glm::vec3> targets) const
	{
		std::vector<StaticStreamBatch> found = gridBatchesNear(m_grid, m_slots, bodies, m_setup.config.loadRadiusMetres);
		const std::vector<StaticStreamBatch> near =
			gridBatchesNear(m_grid, m_slots, targets, m_setup.config.teleportTargetRadiusMetres);
		found.insert(found.end(), near.begin(), near.end());
		return found;
	}

	StreamerSetup                               m_setup;
	StaticBatchGrid                             m_grid;
	ReservedGridSlotAssigner                    m_slots;
	StaticStreamPolicy                          m_policy;
	std::map<StaticBatchKey, StaticStreamBatch> m_wanted;
	std::map<StaticBatchKey, Chunk>             m_offered;
	std::map<StaticBatchKey, uint64_t>          m_loadedHash;
	std::map<StaticBatchKey, StaticStreamBatch> m_late;
	std::map<StaticBatchKey, StaticStreamCollision> m_colliding;
	std::vector<glm::vec3>                      m_startTargets;
	std::map<StaticBatchKey, uint64_t>          m_addIndex;
	uint64_t                                    m_changeIndex = 0u;
	uint32_t                                    m_tick = 0u;
	bool                                        m_started = false;
};

struct CountedBody
{
	uint32_t  simId = 0u;
	glm::vec3 position{ 0.f };
};

struct RangeCrossing
{
	uint32_t simId = 0u;
	double   distance = 0.0;
};

class AnchorRange
{
public:
	explicit AnchorRange(double limitMetres) : m_limitMetres(limitMetres) {}

	double limitMetres() const { return m_limitMetres; }
	bool beyond(const glm::vec3& sim) const { return anchorDistance(sim) > m_limitMetres; }

	std::vector<RangeCrossing> frame(std::span<const CountedBody> bodies)
	{
		std::vector<RangeCrossing> crossings;
		std::map<uint32_t, bool> beyondNow;
		for (const CountedBody& body : bodies)
		{
			const double distance = anchorDistance(body.position);
			const bool out = distance > m_limitMetres;
			const auto before = m_beyond.find(body.simId);
			if (out && (before == m_beyond.end() || !before->second))
				crossings.push_back(RangeCrossing{ body.simId, distance });
			beyondNow[body.simId] = out;
		}
		m_beyond = std::move(beyondNow);
		return crossings;
	}

private:
	double                   m_limitMetres = 0.0;
	std::map<uint32_t, bool> m_beyond;
};
} // namespace ogbWorld
