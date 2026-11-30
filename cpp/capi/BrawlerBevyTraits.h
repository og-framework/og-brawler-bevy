#pragma once
// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCapi-rationale.md · docs/OgbCapi-guards.md

#include <type_traits>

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

// ⛔G-01  docs/OgbCapi-guards.md
template <>
struct SimulatableOwnerTraits<SimulatableBrawler>
{
	using PredictionOwnerType = ogsimhoststd::Channel<SimulatableBrawler>;
	using AuthorityOwnerType  = ogsimhoststd::Channel<SimulatableBrawler>;
};

namespace ogbCapi
{
using EngineTraits = StdJoltEngineTraits<ogsimhoststd::Engine, &ogsimhoststd::logLine>;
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
