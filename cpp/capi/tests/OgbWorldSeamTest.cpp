// SPDX-License-Identifier: BUSL-1.1
// docs/OgbWorld-rationale.md

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../../../extern/og-brawler-tests/Source/OGBrawlerTests/GoldenTrace/GoldenTraceScene.h"
#include "../OgbWorldStream.h"
#include "OGSimulation/CorrectionCache.h"
#include "OGSimulation/StaticStreamPolicy.h"
#include "OGTickDriver/StreamedStaticSlots.h"

namespace
{
using goldenTraceScene::Executor;
using goldenTraceScene::HitDetection;
using goldenTraceScene::RuntimeLease;
using goldenTraceScene::Storage;
using goldenTraceScene::SystemsExec;

constexpr uint32_t kCells = 32u;
constexpr uint32_t kGridK = 8u;
constexpr uint32_t kBodiesPerSlot = 1u;
constexpr unsigned int kCharacter = 1u;
constexpr uint32_t kCharacterSlot = 0u;
constexpr uint32_t kTicks = 600u;
constexpr uint32_t kWalkFirstTick = 60u;
constexpr float kDt = 1.f / 60.f;

double triangleWave(double x)
{
	return 2.0 * std::fabs(x - std::floor(x) - 0.5);
}

float seamHeight(int64_t i, int64_t j)
{
	return static_cast<float>(0.4 * triangleWave((static_cast<double>(i) + 5.0) / 24.0)
		+ 0.3 * triangleWave((static_cast<double>(j) + 11.0) / 20.0));
}

ogbWorld::Lattice seamLattice()
{
	ogbWorld::Lattice lattice;
	lattice.cells = kCells;
	lattice.minY = -1.f;
	lattice.maxY = 1.f;
	return lattice;
}

ogbWorld::Chunk seamChunk(int32_t cx, int32_t cz)
{
	ogbWorld::Chunk chunk;
	chunk.cx = cx;
	chunk.cz = cz;
	const uint32_t side = kCells + 1u;
	chunk.heights.resize(static_cast<std::size_t>(side) * side);
	for (uint32_t row = 0u; row < side; ++row)
	{
		for (uint32_t column = 0u; column < side; ++column)
		{
			chunk.heights[static_cast<std::size_t>(row) * side + column] =
				seamHeight(static_cast<int64_t>(cx) * kCells + column, static_cast<int64_t>(cz) * kCells + row);
		}
	}
	return chunk;
}

struct Insert
{
	int32_t  cx = 0;
	int32_t  cz = 0;
	uint32_t tick = 0u;
};

struct SlotSwap
{
	std::pair<int32_t, int32_t> a;
	std::pair<int32_t, int32_t> b;
};

struct TickRecord
{
	uint64_t stateHash = 0u;
	uint64_t joltHash = 0u;
	uint32_t groundBody = 0u;
	bool     groundBlocked = false;
	uint32_t groundFractionBits = 0u;
	float    x = 0.f;
	float    y = 0.f;
	float    z = 0.f;
};

StreamedStaticConfig seamStreamedConfig()
{
	StreamedStaticConfig streamed;
	streamed.slots = kGridK * kGridK;
	streamed.bodiesPerSlot = kBodiesPerSlot;
	streamed.layerKeys.push_back(StreamedStaticLayerKey{ CollisionCategories::single(collisionCategory::world),
		CollisionCategories{ goldenTraceScene::kMappedCategories } });
	return streamed;
}

simulatableBrawler::PlayerInput walkInput(uint32_t tick)
{
	simulatableBrawler::PlayerInput input = simulatableBrawler::getZeroPlayerInput();
	input.aimDirection = glm::vec3(0.f, 0.f, 1.f);
	if (tick >= kWalkFirstTick)
	{
		input.moveStick = glm::vec2(0.f, -1.f);
		input.moveDirectionWorld = glm::vec3(0.f, 0.f, 1.f);
	}
	return input;
}

JoltWorldConfig seamWorldConfig(const std::vector<SlotBodyTemplate>& slotTemplate, float gravity)
{
	JoltWorldConfig config = joltTickWorldHost::stepWorldConfigOf(slotTemplate, StaticWorldDescription{}, StaticWorldDescription{}, 0u,
		simFrame::withHeight(glm::vec3(0.f), gravity));
	joltTickWorldHost::addStreamedStatics(config, seamStreamedConfig(), 0u);
	return config;
}

struct SeamRig
{
	explicit SeamRig(std::optional<SlotSwap> swap)
		: slotTemplate(joltTickWorldHost::slotTemplateOf<SimulatableBrawler>())
		, world(lease.runtime, seamWorldConfig(slotTemplate, staticData.m_movementStaticData.gravity), &goldenTraceScene::logJoltProblems)
		, staticBodies(joltTickWorldHost::buildStatics(world, StaticWorldDescription{}, StaticWorldDescription{},
			  &goldenTraceScene::logJoltProblems))
		, bodies(world)
		, query(world, &goldenTraceScene::logJoltProblems, JoltSpatialQueryConfig{ goldenTraceScene::kMappedCategories })
		, systems(std::piecewise_construct, HitDetection(bodies, query), brawlerHitRouting::System{}, brawlerRingout::ScoreSystem{},
			  brawlerRingout::RespawnSlotSystem{})
		, executor(storage, staticData, bodies, query)
		, slotSwap(swap)
	{
		const StreamedStaticConfig streamed = seamStreamedConfig();
		slots.configure(streamed, world.reserveStaticBodyIds(streamed.slots * streamed.bodiesPerSlot));
		registerCharacter(glm::vec3(0.f, seamHeight(0, 0) + 1.1f, 0.f));
	}

	uint32_t slotOf(int32_t cx, int32_t cz) const
	{
		const std::pair<int32_t, int32_t> coord{ cx, cz };
		if (slotSwap.has_value())
		{
			if (coord == slotSwap->a)
				return GridSlotAssigner{ kGridK, 0u }.slotOf(slotSwap->b.first, slotSwap->b.second);
			if (coord == slotSwap->b)
				return GridSlotAssigner{ kGridK, 0u }.slotOf(slotSwap->a.first, slotSwap->a.second);
		}
		return GridSlotAssigner{ kGridK, 0u }.slotOf(cx, cz);
	}

	void insert(int32_t cx, int32_t cz)
	{
		const StaticWorldDescription batch = ogbWorld::heightFieldBatch(seamLattice(), seamChunk(cx, cz),
			CollisionCategories::single(collisionCategory::world), CollisionCategories{ goldenTraceScene::kMappedCategories });
		joltTickWorldHost::StreamedBackend backend{ world, &goldenTraceScene::logJoltProblems };
		const StreamedStaticResult result = slots.apply(StreamedStaticSlots::batchChange(slotOf(cx, cz), batch, {}), backend);
		REQUIRE(result.outcome == StreamedStaticOutcome::Added);
	}

	void registerCharacter(const glm::vec3& spawn)
	{
		SimulatableBrawler brawler(staticData);
		JoltPhysicsFactory factory(bodies, slotTemplate, kCharacterSlot, kCharacter, JoltPhysicsFactoryOptions{},
			[this](BodyId body, uint32_t shapeIndex, std::optional<BodyId> rootBodyId)
			{
				return query.registerShape(body, shapeIndex, rootBodyId);
			});
		const BodyId parentBodyId = factory.parentBodyId();
		brawler.editPhysicsComposite().forEach([&](auto& decl)
		{
			using D = std::decay_t<decltype(decl)>;
			const auto& subStaticData = D::staticDataOf(staticData);
			auto created = factory.createPhysicalObject(D::descriptor(), D::name);
			decl.bindings.ownBodyId = created.bodyId;
			decl.bindings.parentBodyId = parentBodyId;
			decl.bindings.attachmentOffset = D::attachmentOffset(subStaticData);
			decl.bindings.shapeIds = std::move(created.shapeIds);
			for (const auto& volume : D::queryVolumes(subStaticData))
				decl.bindings.queryVolumeIds.push_back(query.registerVolume(volume, parentBodyId));
		});
		const BodyId capsuleBodyId = brawler.getPhysicsComposite().get<brawlerMovementSimulation::PhysicsDeclaration>().bindings.ownBodyId;
		brawler.setCharacterBindings({ capsuleBodyId });
		auto& movementIc = brawler.editAllState().editState().edit<brawlerMovementSimulation::InitialConditions>();
		movementIc.teleportPending = 1u;
		movementIc.teleportPos = spawn;
		brawler.editAllState().editState().edit<brawlerRingout::InitialConditions>().spawnSlot = spawnSlots.acquire(kCharacter);
		storage.add<SimulatableBrawler>(kCharacter, std::move(brawler));
		systems.notifyCharacterRegistered(kCharacter, storage, staticData, /*isAuthority*/ true);
		occupancy.occupied.set(kCharacterSlot);
		world.applyBodySlotOccupancy(occupancy);
	}

	TickRecord step(uint32_t tick)
	{
		const SimulationTimeStep timeStep(tick, /*isResimulating*/ false, StepKind::Normal, kDt);
		Executor::ResolvedInputsType inputs;
		std::get<std::unordered_map<unsigned int, simulatableBrawler::PlayerInput>>(inputs).emplace(kCharacter, walkInput(tick));
		systems.firePreIntegrate(timeStep, storage, staticData, /*isAuthority*/ true);
		executor.integrateAll(timeStep, inputs);
		systems.firePostIntegrate(timeStep, storage, staticData, /*isAuthority*/ true);
		world.step(kDt);
		executor.captureBodyStatesAll();
		return record();
	}

	TickRecord record()
	{
		const SimulatableBrawler& brawler = storage.get<SimulatableBrawler>(kCharacter);
		ChecksumByteBuffer buffer;
		writeCompositeToSyncedBuffer(brawler.getAllState().getState(), buffer, 0u);
		ogbWorld::Fnv state;
		state.bytes(buffer.data(), buffer.size());
		const auto& movement = brawler.getAllState().getState().get<brawlerMovementSimulation::State>();
		const auto& bindings = brawler.getPhysicsComposite().get<brawlerMovementSimulation::PhysicsDeclaration>().bindings;
		const brawlerMovementSimulation::GroundProbe probe =
			brawlerMovementSimulation::probeGround(movement, staticData.m_movementStaticData, bindings, query);
		TickRecord out;
		out.stateHash = state.state();
		out.joltHash = world.liveStateHash();
		out.groundBlocked = probe.hit.blocked;
		out.groundBody = probe.hit.bodyId.value;
		out.groundFractionBits = std::bit_cast<uint32_t>(probe.hit.fraction);
		out.x = movement.bodyState.position.x;
		out.y = movement.bodyState.position.y;
		out.z = movement.bodyState.position.z;
		return out;
	}

	RuntimeLease                     lease;
	JoltWorldAccessScope             accessScope;
	simulatableBrawler::StaticData   staticData;
	std::vector<SlotBodyTemplate>    slotTemplate;
	JoltWorld                        world;
	JoltTickStaticBodies             staticBodies;
	JoltPhysicsBodyAdapter           bodies;
	JoltSpatialQueryAdapter          query;
	Storage                          storage;
	SystemsExec                      systems;
	Executor                         executor;
	BodySlotOccupancy                occupancy;
	brawlerRingout::SpawnSlotAllocator spawnSlots;
	StreamedStaticSlots              slots;
	std::optional<SlotSwap>          slotSwap;
};

std::vector<TickRecord> runSeam(const std::vector<Insert>& inserts, std::optional<SlotSwap> swap = std::nullopt)
{
	SeamRig rig(swap);
	std::vector<TickRecord> trace;
	for (uint32_t tick = 0u; tick <= kTicks; ++tick)
	{
		for (const Insert& insert : inserts)
		{
			if (insert.tick == tick)
				rig.insert(insert.cx, insert.cz);
		}
		if (tick > 0u)
			trace.push_back(rig.step(tick));
	}
	return trace;
}

std::optional<uint32_t> firstDifference(const std::vector<TickRecord>& a, const std::vector<TickRecord>& b)
{
	for (uint32_t index = 0u; index < a.size() && index < b.size(); ++index)
	{
		if (a[index].stateHash != b[index].stateHash || a[index].joltHash != b[index].joltHash
			|| a[index].groundBody != b[index].groundBody || a[index].groundFractionBits != b[index].groundFractionBits
			|| a[index].groundBlocked != b[index].groundBlocked)
			return index + 1u;
	}
	return a.size() == b.size() ? std::nullopt : std::optional<uint32_t>(static_cast<uint32_t>(std::min(a.size(), b.size())));
}

const std::vector<Insert> kCorner{ { 0, 0, 0u }, { -1, 0, 0u }, { 0, -1, 0u }, { -1, -1, 0u } };
const std::vector<Insert> kAhead{ { 0, 1, 0u }, { -1, 1, 0u } };

std::vector<Insert> concat(std::vector<Insert> first, const std::vector<Insert>& second)
{
	first.insert(first.end(), second.begin(), second.end());
	return first;
}

std::vector<Insert> withTicks(std::vector<Insert> inserts, uint32_t tick)
{
	for (Insert& insert : inserts)
		insert.tick = tick;
	return inserts;
}
} // namespace

TEST_CASE("OgbWorld.Seam.TheBrawlerAtAFourChunkCornerStepsAlikeForAnyInsertOrderAndTick", "[ogb]")
{
	const std::vector<TickRecord> control = runSeam(concat(kCorner, kAhead));
	REQUIRE(control.size() == kTicks);
	const TickRecord& standing = control[kWalkFirstTick - 2u];
	INFO("standing at tick " << kWalkFirstTick - 1u << ": y " << standing.y << ", ground body " << standing.groundBody);
	CHECK(standing.groundBlocked);
	CHECK(std::fabs(standing.y - (seamHeight(0, 0) + 1.06f)) < 0.02f);
	const TickRecord& walked = control.back();
	INFO("walked to z " << walked.z);
	CHECK(walked.z > 7.f);
	CHECK(control[299u].z < 32.f - 23.2f);
	float offEdge = 0.f;
	uint32_t ungrounded = 0u;
	for (std::size_t index = kWalkFirstTick; index < control.size(); ++index)
	{
		offEdge = std::max(offEdge, std::fabs(control[index].x));
		ungrounded += control[index].groundBlocked ? 0u : 1u;
	}
	INFO("largest |x| off the shared edge x = 0 while walking: " << offEdge);
	CHECK(offEdge < 0.05f);
	CHECK(ungrounded == 0u);

	const std::vector<std::pair<std::string, std::vector<Insert>>> candidates{
		{ "corner reversed", concat({ { -1, -1, 0u }, { 0, -1, 0u }, { -1, 0, 0u }, { 0, 0, 0u } }, kAhead) },
		{ "corner shuffled", concat({ { 0, -1, 0u }, { 0, 0, 0u }, { -1, -1, 0u }, { -1, 0, 0u } }, kAhead) },
		{ "ahead at 100 and 300", concat(kCorner, { { 0, 1, 100u }, { -1, 1, 300u } }) },
		{ "ahead at 300 and 100, reversed corner", concat({ { -1, -1, 0u }, { -1, 0, 0u }, { 0, -1, 0u }, { 0, 0, 0u } },
			{ { -1, 1, 100u }, { 0, 1, 300u } }) },
		{ "ahead at 1", concat(kCorner, withTicks(kAhead, 1u)) },
	};
	for (const auto& [name, inserts] : candidates)
	{
		INFO(name);
		const std::optional<uint32_t> differs = firstDifference(control, runSeam(inserts));
		CHECK(!differs.has_value());
		std::printf("[ogbWorldSeam] candidate '%s': %s\n", name.c_str(),
			differs.has_value() ? ("differs at tick " + std::to_string(*differs)).c_str() : "equal on every tick");
	}
}

TEST_CASE("OgbWorld.Seam.SwappingTwoCornerSlotsChangesTheCornersGroundHit", "[ogb]")
{
	const std::vector<TickRecord> control = runSeam(concat(kCorner, kAhead));
	const std::vector<TickRecord> swapped = runSeam(concat(kCorner, kAhead), SlotSwap{ { 0, 0 }, { -1, 0 } });
	REQUIRE(control.size() == swapped.size());
	uint32_t hitsChanged = 0u;
	for (std::size_t index = 0u; index < control.size(); ++index)
		hitsChanged += control[index].groundBody != swapped[index].groundBody ? 1u : 0u;
	const TickRecord& standing = control[kWalkFirstTick - 2u];
	const TickRecord& standingSwapped = swapped[kWalkFirstTick - 2u];
	std::printf("[ogbWorldSeam] slot swap: ground body standing %u -> %u, %u of %zu ticks hit another body, first difference %s\n",
		standing.groundBody, standingSwapped.groundBody, hitsChanged, control.size(),
		firstDifference(control, swapped).has_value() ? std::to_string(*firstDifference(control, swapped)).c_str() : "none");
	CHECK(standing.groundBody != standingSwapped.groundBody);
	CHECK(hitsChanged > 0u);
	CHECK(firstDifference(control, swapped).has_value());
}
