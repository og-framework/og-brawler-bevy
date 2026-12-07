#pragma once
// SPDX-License-Identifier: BUSL-1.1
// docs/OgbEvents-rationale.md · docs/OgbEvents-guards.md

#include <algorithm>
#include <cmath>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <utility>
#include <vector>

#include "glm/vec3.hpp"
#include "og_brawler.h"
#include "OGBrawler/SimulatableBrawler.h"
#include "OGSimulation/StepHooks.h"

namespace ogbEvents
{
struct Observation
{
	uint32_t  tick = 0u;
	uint32_t  kind = 0u;
	uint32_t  simId = 0u;
	uint32_t  otherId = 0u;
	glm::vec3 position{ 0.f };
	uint32_t  observedTick = 0u;
};

enum class Source : uint8_t
{
	Authority,
	Predicted,
};

struct DeriveConfig
{
	uint32_t respawnDelayTicks = 0u;
	double   ticksPerSecond = 0.0;
};

inline void derive(uint32_t simId, uint32_t stateTick, const simulatableBrawler::State& state, const DeriveConfig& config,
	Source source, std::vector<Observation>& out)
{
	const glm::vec3 position = state.get<brawlerMovementSimulation::State>().bodyState.position;
	const auto observe = [&](uint32_t tick, uint32_t kind)
	{
		out.push_back(Observation{ tick, kind, simId, 0u, position, stateTick });
	};

	const brawlerRingout::State& ringout = state.get<brawlerRingout::State>();
	if (brawlerRingout::isDead(ringout))
	{
		if (ringout.respawnAtTick >= config.respawnDelayTicks && ringout.respawnAtTick - config.respawnDelayTicks <= stateTick)
			observe(ringout.respawnAtTick - config.respawnDelayTicks, OGB_EVENT_RINGOUT_DEATH);
	}
	else if (ringout.respawnAtTick != 0u && ringout.respawnAtTick <= stateTick
		&& stateTick - ringout.respawnAtTick < config.respawnDelayTicks)
	{
		observe(ringout.respawnAtTick, OGB_EVENT_RESPAWN);
	}

	const dAttackMachineSimulation::State& machine = state.get<dAttackMachineSimulation::State>();
	if (machine.m_currentState != DAttackState::HitFlinch)
		return;
	// ⛔G-05  docs/OgbEvents-guards.md
	if (source == Source::Predicted)
	{
		if (machine.m_timeInCurrentState == 0.f)
			observe(stateTick, OGB_EVENT_HIT);
		return;
	}
	// ∴D-01  docs/OgbEvents-rationale.md
	const double ticksInFlinch = std::round(static_cast<double>(machine.m_timeInCurrentState) * config.ticksPerSecond);
	if (std::isfinite(ticksInFlinch) && ticksInFlinch >= 0.0 && ticksInFlinch <= static_cast<double>(stateTick))
		observe(stateTick - static_cast<uint32_t>(ticksInFlinch), OGB_EVENT_HIT);
}

struct StreamTick
{
	uint32_t simId = 0u;
	uint32_t tick = 0u;
};

struct StepBatch
{
	std::vector<Observation> authority;
	std::vector<Observation> predicted;
	std::vector<StreamTick>  stream;
};

class Inbox
{
public:
	static constexpr std::size_t kMaxPending = 4096u;

	void post(StepBatch& batch)
	{
		const std::lock_guard<std::mutex> lock(m_mutex);
		append(m_pending.authority, batch.authority);
		append(m_pending.predicted, batch.predicted);
		m_pending.stream.insert(m_pending.stream.end(), batch.stream.begin(), batch.stream.end());
		batch.authority.clear();
		batch.predicted.clear();
		batch.stream.clear();
	}

	StepBatch take()
	{
		const std::lock_guard<std::mutex> lock(m_mutex);
		StepBatch taken = std::move(m_pending);
		m_pending = StepBatch{};
		return taken;
	}

	uint64_t dropped() const
	{
		const std::lock_guard<std::mutex> lock(m_mutex);
		return m_dropped;
	}

private:
	void append(std::vector<Observation>& to, const std::vector<Observation>& from)
	{
		for (const Observation& observation : from)
		{
			if (to.size() >= kMaxPending)
			{
				++m_dropped;
				continue;
			}
			to.push_back(observation);
		}
	}

	mutable std::mutex m_mutex;
	StepBatch          m_pending;
	uint64_t           m_dropped = 0u;
};

struct EventKey
{
	uint32_t tick = 0u;
	uint32_t kind = 0u;
	uint32_t simId = 0u;

	auto operator<=>(const EventKey&) const = default;
};

static_assert(EventKey{ 1u, 0u, 0u } < EventKey{ 2u, 0u, 0u } && EventKey{ 0u, 1u, 0u } < EventKey{ 0u, 2u, 0u }
		&& EventKey{ 0u, 0u, 1u } < EventKey{ 0u, 0u, 2u },
	"Was poison P3 (task 29): the ledger's map orders its keys by tick, kind and brawler; an order without the tick takes "
	"a brawler's later death for its first and drops it");

struct Record
{
	Observation observation;
	uint32_t    confirmed = OGB_EVENT_PREDICTED;
	uint32_t    flags = 0u;
};

class Ledger
{
public:
	static constexpr std::size_t kMaxQueued = 1024u;
	static constexpr uint32_t    kMemoryTicks = 1200u;

	void authority(const Observation& observation)
	{
		noteNewest(observation);
		const auto [found, inserted] = m_entries.try_emplace(keyOf(observation), Entry{ Status::Confirmed, observation });
		if (inserted)
		{
			queue(Record{ observation, OGB_EVENT_CONFIRMED, 0u });
			return;
		}
		Entry& entry = found->second;
		if (entry.status == Status::Confirmed)
			return;
		if (entry.status == Status::NeverConfirmed)
			++m_confirmedAfterDecision;
		entry.status = Status::Confirmed;
		queue(Record{ entry.first, OGB_EVENT_CONFIRMED, OGB_EVENT_WAS_PREDICTED });
	}

	void predicted(const Observation& observation)
	{
		noteNewest(observation);
		// ⛔G-01  docs/OgbEvents-guards.md
		const auto [found, inserted] = m_entries.try_emplace(keyOf(observation), Entry{ Status::Predicted, observation });
		if (inserted)
			queue(Record{ observation, OGB_EVENT_PREDICTED, 0u });
	}

	void apply(const StepBatch& batch)
	{
		// ⛔G-03  docs/OgbEvents-guards.md
		for (const Observation& observation : batch.predicted)
			predicted(observation);
		for (const Observation& observation : batch.authority)
			authority(observation);
		for (const StreamTick& stream : batch.stream)
			streamAt(stream.simId, stream.tick);
	}

	void streamAt(uint32_t simId, uint32_t authorityTick)
	{
		uint32_t& stream = m_stream[simId];
		stream = std::max(stream, authorityTick);
	}

	void resolve(uint32_t toleranceTicks)
	{
		for (auto& [key, entry] : m_entries)
		{
			if (entry.status != Status::Predicted)
				continue;
			const auto stream = m_stream.find(key.simId);
			// ⛔G-02  docs/OgbEvents-guards.md
			if (stream == m_stream.end() || static_cast<uint64_t>(stream->second) <= static_cast<uint64_t>(key.tick) + toleranceTicks)
				continue;
			neverConfirmed(entry);
		}
	}

	void forgetLeavers(std::set<uint32_t> listedNow)
	{
		// ⛔G-04  docs/OgbEvents-guards.md
		forgetUnlisted([&](uint32_t simId) { return listedNow.contains(simId) || !m_listed.contains(simId); });
		m_listed = std::move(listedNow);
	}

	template <typename ListedF>
	void forgetUnlisted(ListedF&& listed)
	{
		for (auto entry = m_entries.begin(); entry != m_entries.end();)
		{
			if (listed(entry->first.simId))
			{
				++entry;
				continue;
			}
			if (entry->second.status == Status::Predicted)
				neverConfirmed(entry->second);
			entry = m_entries.erase(entry);
		}
		std::erase_if(m_stream, [&listed](const auto& stream) { return !listed(stream.first); });
		std::erase_if(m_newest, [&listed](const auto& newest) { return !listed(newest.first); });
	}

	void prune()
	{
		std::erase_if(m_entries, [this](const auto& item)
		{
			const auto& [key, entry] = item;
			if (entry.status == Status::Predicted)
				return false;
			const auto newest = m_newest.find(key.simId);
			return newest != m_newest.end() && static_cast<uint64_t>(key.tick) + kMemoryTicks < static_cast<uint64_t>(newest->second);
		});
	}

	std::size_t take(Record* out, std::size_t capacity)
	{
		const std::size_t count = std::min(capacity, m_queue.size());
		for (std::size_t index = 0u; index < count; ++index)
		{
			out[index] = m_queue.front();
			m_queue.pop_front();
		}
		return count;
	}

	void onRecord(std::function<void(const Record&)> sink) { m_onRecord = std::move(sink); }

	std::size_t queued() const { return m_queue.size(); }
	std::size_t entries() const { return m_entries.size(); }
	uint64_t    dropped() const { return m_dropped; }
	uint64_t    confirmedAfterDecision() const { return m_confirmedAfterDecision; }

private:
	enum class Status : uint8_t
	{
		Predicted,
		Confirmed,
		NeverConfirmed,
	};

	struct Entry
	{
		Status      status = Status::Predicted;
		Observation first;
	};

	static EventKey keyOf(const Observation& observation) { return EventKey{ observation.tick, observation.kind, observation.simId }; }

	void noteNewest(const Observation& observation)
	{
		uint32_t& newest = m_newest[observation.simId];
		newest = std::max(newest, observation.observedTick);
	}

	void neverConfirmed(Entry& entry)
	{
		entry.status = Status::NeverConfirmed;
		queue(Record{ entry.first, OGB_EVENT_NEVER_CONFIRMED, OGB_EVENT_WAS_PREDICTED });
	}

	void queue(const Record& record)
	{
		if (m_onRecord)
			m_onRecord(record);
		if (m_queue.size() >= kMaxQueued)
		{
			m_queue.pop_front();
			++m_dropped;
		}
		m_queue.push_back(record);
	}

	std::map<EventKey, Entry>    m_entries;
	std::map<uint32_t, uint32_t> m_stream;
	std::map<uint32_t, uint32_t> m_newest;
	std::set<uint32_t>           m_listed;
	std::deque<Record>           m_queue;
	std::function<void(const Record&)> m_onRecord;
	uint64_t                     m_dropped = 0u;
	uint64_t                     m_confirmedAfterDecision = 0u;
};

static_assert(Ledger::kMaxQueued <= Inbox::kMaxPending,
	"ogbEvents: a frame's records come from at most one inbox take, so the ledger's queue holds at least as many as the inbox");

class StepTap
{
public:
	using Observe = std::function<void(const TickOutcome&)>;

	void bind(Observe observe) { m_observe = std::move(observe); }
	bool bound() const { return static_cast<bool>(m_observe); }

	void afterTick_Step(const TickOutcome& outcome)
	{
		if (m_observe)
			m_observe(outcome);
	}

private:
	Observe m_observe;
};
} // namespace ogbEvents
