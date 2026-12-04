// SPDX-License-Identifier: BUSL-1.1
// docs/OgbEvents-rationale.md

#include <catch_amalgamated.hpp>

#include <cmath>
#include <cstdint>
#include <vector>

#include "../OgbEvents.h"
#include "og_brawler.h"

namespace
{
using ogbEvents::Ledger;
using ogbEvents::Observation;
using ogbEvents::Record;

constexpr ogbEvents::DeriveConfig kDerive{ 120u, 60.0 };

Observation observed(uint32_t tick, uint32_t kind, uint32_t simId, uint32_t observedTick)
{
	return Observation{ tick, kind, simId, 0u, glm::vec3(1.f, 2.f, 3.f), observedTick };
}

std::vector<Record> drain(Ledger& ledger)
{
	std::vector<Record> records(Ledger::kMaxQueued);
	records.resize(ledger.take(records.data(), records.size()));
	return records;
}

std::vector<Observation> derived(uint32_t stateTick, const simulatableBrawler::State& state,
	ogbEvents::Source source = ogbEvents::Source::Authority)
{
	std::vector<Observation> out;
	ogbEvents::derive(7u, stateTick, state, kDerive, source, out);
	return out;
}

simulatableBrawler::State flinching(float secondsInFlinch)
{
	simulatableBrawler::State state{};
	dAttackMachineSimulation::State& machine = state.edit<dAttackMachineSimulation::State>();
	machine.m_currentState = DAttackState::HitFlinch;
	machine.m_timeInCurrentState = secondsInFlinch;
	return state;
}
} // namespace

TEST_CASE("OgbEvents.ATransitionReobservedOnEveryResimYieldsExactlyOneRecordPerStream", "[ogb]")
{
	Ledger ledger;
	for (uint32_t resim = 0u; resim < 40u; ++resim)
		ledger.predicted(observed(100u, OGB_EVENT_RINGOUT_DEATH, 2u, 100u + resim));
	const std::vector<Record> predicted = drain(ledger);
	REQUIRE(predicted.size() == 1u);
	CHECK(predicted[0].confirmed == OGB_EVENT_PREDICTED);
	CHECK(predicted[0].flags == 0u);
	CHECK(predicted[0].observation.tick == 100u);
	CHECK(predicted[0].observation.observedTick == 100u);

	for (uint32_t correction = 0u; correction < 40u; ++correction)
	{
		ledger.authority(observed(100u, OGB_EVENT_RINGOUT_DEATH, 2u, 100u + correction));
		ledger.streamAt(2u, 100u + correction);
		ledger.resolve(12u);
	}
	const std::vector<Record> confirmed = drain(ledger);
	REQUIRE(confirmed.size() == 1u);
	CHECK(confirmed[0].confirmed == OGB_EVENT_CONFIRMED);
	CHECK(confirmed[0].flags == OGB_EVENT_WAS_PREDICTED);
	CHECK(confirmed[0].observation.tick == 100u);

	ledger.predicted(observed(100u, OGB_EVENT_RINGOUT_DEATH, 2u, 150u));
	CHECK(drain(ledger).empty());
	ledger.predicted(observed(100u, OGB_EVENT_HIT, 2u, 100u));
	ledger.predicted(observed(100u, OGB_EVENT_RINGOUT_DEATH, 3u, 100u));
	ledger.predicted(observed(101u, OGB_EVENT_RINGOUT_DEATH, 2u, 101u));
	CHECK(drain(ledger).size() == 3u);
}

TEST_CASE("OgbEvents.AnAuthorityOnlyEventIsConfirmedOnceAndNeverFlaggedPredicted", "[ogb]")
{
	Ledger ledger;
	for (uint32_t tick = 300u; tick < 420u; ++tick)
		ledger.authority(observed(300u, OGB_EVENT_RINGOUT_DEATH, 1u, tick));
	const std::vector<Record> records = drain(ledger);
	REQUIRE(records.size() == 1u);
	CHECK(records[0].confirmed == OGB_EVENT_CONFIRMED);
	CHECK(records[0].flags == 0u);
	ledger.predicted(observed(300u, OGB_EVENT_RINGOUT_DEATH, 1u, 305u));
	CHECK(drain(ledger).empty());
	ledger.authority(observed(300u, OGB_EVENT_RINGOUT_DEATH, 1u, 306u));
	CHECK(drain(ledger).empty());
}

TEST_CASE("OgbEvents.AStepsPredictionIsRecordedBeforeTheAuthorityStateThatConfirmsIt", "[ogb]")
{
	Ledger ledger;
	ogbEvents::StepBatch batch;
	batch.authority.push_back(observed(70u, OGB_EVENT_HIT, 3u, 75u));
	batch.predicted.push_back(observed(70u, OGB_EVENT_HIT, 3u, 80u));
	batch.stream.push_back(ogbEvents::StreamTick{ 3u, 75u });
	ledger.apply(batch);
	const std::vector<Record> records = drain(ledger);
	REQUIRE(records.size() == 2u);
	CHECK(records[0].confirmed == OGB_EVENT_PREDICTED);
	CHECK(records[1].confirmed == OGB_EVENT_CONFIRMED);
	CHECK(records[1].flags == OGB_EVENT_WAS_PREDICTED);
	CHECK(records[1].observation.observedTick == 80u);
}

TEST_CASE("OgbEvents.APredictedEventTheAuthorityNeverShowsResolvesNeverConfirmedAndIsNeverConfirmed", "[ogb]")
{
	Ledger ledger;
	ledger.predicted(observed(100u, OGB_EVENT_HIT, 4u, 100u));
	ledger.predicted(observed(200u, OGB_EVENT_HIT, 4u, 200u));
	REQUIRE(drain(ledger).size() == 2u);

	for (uint32_t authorityTick = 90u; authorityTick <= 112u; ++authorityTick)
	{
		ledger.streamAt(4u, authorityTick);
		ledger.resolve(12u);
	}
	CHECK(drain(ledger).empty());

	ledger.authority(observed(99u, OGB_EVENT_HIT, 4u, 113u));
	ledger.streamAt(4u, 113u);
	ledger.resolve(12u);
	const std::vector<Record> resolved = drain(ledger);
	REQUIRE(resolved.size() == 2u);
	CHECK(resolved[0].observation.tick == 99u);
	CHECK(resolved[0].confirmed == OGB_EVENT_CONFIRMED);
	CHECK(resolved[0].flags == 0u);
	CHECK(resolved[1].observation.tick == 100u);
	CHECK(resolved[1].confirmed == OGB_EVENT_NEVER_CONFIRMED);
	CHECK(resolved[1].flags == OGB_EVENT_WAS_PREDICTED);

	for (uint32_t authorityTick = 114u; authorityTick < 400u; ++authorityTick)
	{
		ledger.streamAt(4u, authorityTick);
		ledger.resolve(12u);
	}
	const std::vector<Record> later = drain(ledger);
	REQUIRE(later.size() == 1u);
	CHECK(later[0].observation.tick == 200u);
	CHECK(later[0].confirmed == OGB_EVENT_NEVER_CONFIRMED);
	for (const Record& record : resolved)
		CHECK_FALSE((record.observation.tick == 100u && record.confirmed == OGB_EVENT_CONFIRMED));
	CHECK(ledger.confirmedAfterDecision() == 0u);
}

TEST_CASE("OgbEvents.APendingPredictionOfABrawlerThatLeavesResolvesNeverConfirmed", "[ogb]")
{
	Ledger ledger;
	ledger.predicted(observed(50u, OGB_EVENT_RINGOUT_DEATH, 5u, 50u));
	ledger.predicted(observed(60u, OGB_EVENT_RINGOUT_DEATH, 6u, 60u));
	ledger.predicted(observed(65u, OGB_EVENT_RINGOUT_DEATH, 7u, 65u));
	REQUIRE(drain(ledger).size() == 3u);
	ledger.forgetLeavers({ 5u, 6u });
	CHECK(drain(ledger).empty());
	CHECK(ledger.entries() == 3u);
	ledger.forgetLeavers({ 6u });
	const std::vector<Record> records = drain(ledger);
	REQUIRE(records.size() == 1u);
	CHECK(records[0].observation.simId == 5u);
	CHECK(records[0].confirmed == OGB_EVENT_NEVER_CONFIRMED);
	CHECK(ledger.entries() == 2u);
}

TEST_CASE("OgbEvents.TheQueueKeepsTheNewestRecordsAndCountsTheDropped", "[ogb]")
{
	Ledger ledger;
	const uint32_t extra = 7u;
	for (uint32_t tick = 0u; tick < Ledger::kMaxQueued + extra; ++tick)
		ledger.authority(observed(tick, OGB_EVENT_HIT, 1u, tick));
	CHECK(ledger.queued() == Ledger::kMaxQueued);
	CHECK(ledger.dropped() == extra);
	const std::vector<Record> records = drain(ledger);
	REQUIRE(records.size() == Ledger::kMaxQueued);
	CHECK(records.front().observation.tick == extra);
	CHECK(records.back().observation.tick == Ledger::kMaxQueued + extra - 1u);
}

TEST_CASE("OgbEvents.ConfirmedKeysAreForgottenOnlyLongAfterTheyCanBeDerivedAgain", "[ogb]")
{
	Ledger ledger;
	ledger.authority(observed(100u, OGB_EVENT_RINGOUT_DEATH, 1u, 100u));
	ledger.authority(observed(100u, OGB_EVENT_RINGOUT_DEATH, 1u, 100u + Ledger::kMemoryTicks));
	ledger.prune();
	CHECK(ledger.entries() == 1u);
	ledger.authority(observed(100u + Ledger::kMemoryTicks + 1u, OGB_EVENT_HIT, 1u, 101u + Ledger::kMemoryTicks + 1u));
	ledger.prune();
	CHECK(ledger.entries() == 1u);
	CHECK(drain(ledger).size() == 2u);
}

TEST_CASE("OgbEvents.DerivationReadsTheDeathRespawnAndHitTicksFromOneState", "[ogb]")
{
	simulatableBrawler::State state{};
	state.edit<brawlerMovementSimulation::State>().bodyState.position = glm::vec3(4.f, -12.f, 5.f);
	CHECK(derived(500u, state).empty());

	brawlerRingout::State& ringout = state.edit<brawlerRingout::State>();
	ringout.flags = brawlerRingout::kFlagDead;
	ringout.respawnAtTick = 620u;
	std::vector<Observation> death = derived(530u, state);
	REQUIRE(death.size() == 1u);
	CHECK(death[0].kind == OGB_EVENT_RINGOUT_DEATH);
	CHECK(death[0].tick == 500u);
	CHECK(death[0].simId == 7u);
	CHECK(death[0].observedTick == 530u);
	CHECK(death[0].position == glm::vec3(4.f, -12.f, 5.f));
	CHECK(derived(499u, state).empty());

	ringout.flags = 0u;
	std::vector<Observation> respawn = derived(640u, state);
	REQUIRE(respawn.size() == 1u);
	CHECK(respawn[0].kind == OGB_EVENT_RESPAWN);
	CHECK(respawn[0].tick == 620u);
	CHECK(derived(620u + kDerive.respawnDelayTicks, state).empty());

	dAttackMachineSimulation::State& machine = state.edit<dAttackMachineSimulation::State>();
	machine.m_currentState = DAttackState::HitFlinch;
	machine.m_timeInCurrentState = 5.f / 60.f;
	std::vector<Observation> hit = derived(900u, state);
	REQUIRE(hit.size() == 1u);
	CHECK(hit[0].kind == OGB_EVENT_HIT);
	CHECK(hit[0].tick == 895u);
	CHECK(hit[0].otherId == 0u);
	machine.m_currentState = DAttackState::GuardFlinch;
	CHECK(derived(900u, state).empty());
}

TEST_CASE("OgbEvents.AClientReportsAHitOnlyFromItsOwnTicksStateSoAStallStepAddsNoKey", "[ogb]")
{
	using ogbEvents::Source;
	Ledger ledger;
	const uint32_t hitTick = 400u;
	const float    tickSeconds = 1.f / 60.f;
	const auto     predict = [&](uint32_t stateTick, float secondsInFlinch)
	{
		for (const Observation& observation : derived(stateTick, flinching(secondsInFlinch), Source::Predicted))
			ledger.predicted(observation);
	};
	predict(hitTick, 0.f);
	float elapsed = 0.f;
	for (uint32_t k = 1u; k <= 3u; ++k)
	{
		elapsed += tickSeconds;
		predict(hitTick + k, elapsed);
	}
	elapsed += tickSeconds;
	predict(hitTick + 3u, elapsed);
	for (uint32_t k = 4u; k <= 20u; ++k)
	{
		elapsed += tickSeconds;
		predict(hitTick + k, elapsed);
	}
	predict(hitTick, 0.f);
	const std::vector<Record> records = drain(ledger);
	REQUIRE(records.size() == 1u);
	CHECK(records[0].observation.kind == OGB_EVENT_HIT);
	CHECK(records[0].observation.tick == hitTick);
	CHECK(records[0].observation.observedTick == hitTick);

	predict(hitTick + 30u, 0.f);
	const std::vector<Record> rehit = drain(ledger);
	REQUIRE(rehit.size() == 1u);
	CHECK(rehit[0].observation.tick == hitTick + 30u);
}

TEST_CASE("OgbEvents.AnAuthorityStateGivesItsHitsTickByRoundingTheTimeInTheFlinch", "[ogb]")
{
	using ogbEvents::Source;
	const float tickSeconds = 1.f / 60.f;
	float       elapsed = 0.f;
	for (uint32_t k = 1u; k <= 60u; ++k)
	{
		elapsed += tickSeconds;
		const std::vector<Observation> hit = derived(1000u + k, flinching(elapsed), Source::Authority);
		REQUIRE(hit.size() == 1u);
		CHECK(hit[0].tick == 1000u);
	}
	const float justBelow = std::nextafter(3.f / 60.f, 0.f);
	REQUIRE(static_cast<double>(justBelow) * 60.0 < 3.0);
	const std::vector<Observation> below = derived(503u, flinching(justBelow), Source::Authority);
	REQUIRE(below.size() == 1u);
	CHECK(below[0].tick == 500u);
	CHECK(derived(503u, flinching(justBelow), Source::Predicted).empty());
}
