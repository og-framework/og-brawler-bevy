#pragma once
// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCapi-rationale.md · docs/OgbCapi-guards.md

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <type_traits>
#include <utility>
#include <vector>

#include "OgbEvents.h"
#include "OGBrawler/BrawlerComposition.h"
#include "OGBrawler/BrawlerStdGame.h"
#include "OGBrawler/BrawlerStdTraits.h"
#include "OGBrawler/SimulatableBrawler.h"
#include "OGSimHostStd/StdPlatform.h"
#include "OGSimHostStd/StdSessionHost.h"
#include "OGSimHostStd/StdSessionLink.h"
#include "OGSimNet/SimNetVersion.h"
#include "OGSimulation/Network/SimWireToken.h"
#include "OGSimulation/PCTimeManagement/TimeConfig.h"
#include "OGSimulation/SimulationNetSync.h"
#include "OGSimulationJolt/StdJoltEngineTraits.h"
#include "OGTickDriver/StreamedStaticSlots.h"

// ⛔G-01  docs/OgbCapi-guards.md
template <>
struct SimulatableOwnerTraits<SimulatableBrawler>
{
	using PredictionOwnerType = ogsimhoststd::Channel<SimulatableBrawler>;
	using AuthorityOwnerType  = ogsimhoststd::Channel<SimulatableBrawler>;
};

namespace ogbCapi
{
struct StreamedChange
{
	bool                                          add = false;
	uint32_t                                      slot = 0u;
	std::shared_ptr<const StaticWorldDescription> batch;
};

class StreamedChanges
{
public:
	static constexpr uint64_t kMaxOutstanding = 48u;

	void configure(const StreamedStaticConfig& config) { m_config = config; }
	const StreamedStaticConfig& config() const { return m_config; }

	uint64_t post(StreamedChange change)
	{
		const std::lock_guard<std::mutex> lock(m_mutex);
		m_pending.push_back(std::move(change));
		return ++m_posts;
	}

	uint64_t posts()
	{
		const std::lock_guard<std::mutex> lock(m_mutex);
		return m_posts;
	}

	void noteApplied(uint64_t posts) { m_appliedPosts.store(posts, std::memory_order_release); }
	uint64_t appliedPosts() const { return m_appliedPosts.load(std::memory_order_acquire); }

	bool hostBound() const { return m_hostBound; }
	void bindHost() { m_hostBound = true; }

	std::size_t pending()
	{
		const std::lock_guard<std::mutex> lock(m_mutex);
		return m_pending.size();
	}

	template <typename QueueF>
	void drain(uint64_t outstanding, QueueF&& queue)
	{
		const std::lock_guard<std::mutex> lock(m_mutex);
		std::size_t taken = 0u;
		while (taken < m_pending.size() && outstanding < kMaxOutstanding)
		{
			queue(m_pending[taken]);
			++taken;
			++outstanding;
		}
		m_pending.erase(m_pending.begin(), m_pending.begin() + static_cast<std::ptrdiff_t>(taken));
	}

	void bindOwnerDrain(std::function<void()> drain) { m_ownerDrain = std::move(drain); }

	void drainOnOwnerThread()
	{
		if (m_ownerDrain)
			m_ownerDrain();
	}

private:
	StreamedStaticConfig        m_config;
	std::mutex                  m_mutex;
	std::vector<StreamedChange> m_pending;
	std::function<void()>       m_ownerDrain;
	uint64_t                    m_posts = 0u;
	std::atomic<uint64_t>       m_appliedPosts{ 0u };
	bool                        m_hostBound = false;
};

inline thread_local StreamedChanges* t_capturingChanges = nullptr;
inline thread_local ogbEvents::StepTap* t_capturingTap = nullptr;

template <typename SimulatableT>
class StreamingWorldHost : public JoltTickWorldHost<SimulatableT, std::mutex, ogsimhoststd::Engine>
{
public:
	using Base   = JoltTickWorldHost<SimulatableT, std::mutex, ogsimhoststd::Engine>;
	using Config = typename Base::Config;

	explicit StreamingWorldHost(ogsimhoststd::Engine& engine)
		: Base(engine)
		, m_changes(t_capturingChanges)
		, m_tap(t_capturingTap)
	{
		if (m_changes == nullptr)
			return;
		OG_CHECK(!m_changes->hostBound(),
			"ogbCapi::StreamingWorldHost: one world host per StreamedChanges, so the host's queued count, which counts drained "
			"changes in post order, equals StreamedChanges' post count, and noteApplied publishes a post count (task 76d)");
		m_changes->bindHost();
		m_changes->bindOwnerDrain([this] { drainOnOwnerThread(); });
	}

	~StreamingWorldHost()
	{
		if (m_changes != nullptr)
			m_changes->bindOwnerDrain(nullptr);
	}

	template <typename... RestT>
	void build(const Config& config, RestT&&... rest)
	{
		Config streamed = config;
		if (m_changes != nullptr)
			streamed.streamed = m_changes->config();
		Base::build(streamed, std::forward<RestT>(rest)...);
		m_built.store(true, std::memory_order_release);
	}

	auto lockForStep()
	{
		drainOnOwnerThread();
		return Base::lockForStep();
	}

	void applyStreamedStatics_Step()
	{
		const uint64_t queuedBefore = m_queued.load(std::memory_order_acquire);
		Base::applyStreamedStatics_Step();
		m_applied.store(queuedBefore, std::memory_order_release);
		if (m_changes != nullptr)
			m_changes->noteApplied(queuedBefore);
	}

	void afterRunTick_Step(uint64_t physicsStep, const TickOutcome& outcome)
	{
		Base::afterRunTick_Step(physicsStep, outcome);
		if (m_tap != nullptr)
			m_tap->afterTick_Step(outcome);
	}

	void drainOnOwnerThread()
	{
		if (m_changes == nullptr || !m_built.load(std::memory_order_acquire) || !this->threadContext().isOwnerThreadForRole())
			return;
		const uint64_t outstanding = m_queued.load(std::memory_order_relaxed) - m_applied.load(std::memory_order_acquire);
		m_changes->drain(outstanding, [this](const StreamedChange& change)
		{
			if (change.add)
				this->queueStreamedBatch(change.slot, *change.batch);
			else
				this->queueStreamedRemove(change.slot);
			m_queued.fetch_add(1u, std::memory_order_release);
		});
	}

private:
	StreamedChanges*      m_changes = nullptr;
	ogbEvents::StepTap*   m_tap = nullptr;
	std::atomic<bool>     m_built{ false };
	std::atomic<uint64_t> m_queued{ 0u };
	std::atomic<uint64_t> m_applied{ 0u };
};

static_assert(StreamedChanges::kMaxOutstanding < 64u,
	"StreamingWorldHost keeps fewer streamed changes outstanding than og-tickdriver's StreamedStaticQueue holds (64): a full "
	"queue is an OG_CHECK in StreamedStaticSlots::queueChange");

struct EngineTraits : StdJoltEngineTraits<ogsimhoststd::Engine, &ogsimhoststd::logLine>
{
	template <typename SimulatableT>
	using WorldHost = StreamingWorldHost<SimulatableT>;
};

using StdTraits    = BrawlerStdTraits<EngineTraits>;
using Game         = BrawlerStdGame<EngineTraits>;

struct BrawlerBevyNetConfig
{
	static constexpr int                 tickFrequencyHz          = 60;
	static constexpr simWireToken::Token kSimNetWireTokenFragment = ogsimnet::kWireTokenFragment;
};

static_assert(static_cast<double>(BrawlerBevyNetConfig::tickFrequencyHz) == TimeConfig{}.tickFrequency,
	"BrawlerBevyNetConfig::tickFrequencyHz is the session's step rate, and og-simulation's TimeConfig::tickFrequency default is "
	"the rate its clock and estimators are tuned for: the two must agree, as Unreal's UEBrawlerNetConfig and TimeConfig do");

struct BrawlerBevyTraits : StdTraits
{
	using Game      = ogbCapi::Game;
	using NetConfig = BrawlerBevyNetConfig;
};

static_assert(std::is_same_v<BrawlerBevyTraits::Composition, BrawlerComposition<EngineTraits>>,
	"BrawlerBevyTraits composes og-brawler's BrawlerComposition over the Std Jolt engine traits (og-brawler-bevy task 1)");
static_assert(std::is_base_of_v<StdTraits, BrawlerBevyTraits::Game>,
	"BrawlerBevyTraits::Game is og-brawler's BrawlerStdGame, which derives from BrawlerStdTraits (og-brawler-bevy task 4b)");
static_assert(BrawlerBevyTraits::Game::kParkSnap == 500.f,
	"the brawler's park snap is Unreal's BrawlerJoltBindingUImpl::kParkSnap, -0.5 * kParkHeight = 500 (og-brawler-bevy task 4a)");

using Host   = ogsimhoststd::StdSessionHost<BrawlerBevyTraits>;
using Entity = Host::Entity;
} // namespace ogbCapi
