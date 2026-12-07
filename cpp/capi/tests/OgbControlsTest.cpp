// SPDX-License-Identifier: BUSL-1.1
// docs/OgbControls-rationale.md

#include <catch_amalgamated.hpp>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "../OgbControls.h"
#include "OgbCapiTestKit.h"
#include "og_brawler.h"

#define WITH_LOW_LEVEL_TESTS 1
#include "../../../extern/og-brawler-tests/Source/OGBrawlerTests/BrawlerInputCollectionTest.cpp"
#undef WITH_LOW_LEVEL_TESTS

namespace
{
using namespace ogbCapiTest;

constexpr double kJoinSeconds = 20.0;

const std::vector<std::vector<float>> kSpawnPoints{ { 3.f, 2.f, -3.f }, { -3.f, 2.f, 3.f }, { 6.f, 2.f, 0.f }, { -6.f, 2.f, 0.f } };

ogb_peer_config withFloor(ogb_peer_config config)
{
	setSpawnPoints(config, kSpawnPoints);
	return config;
}

ogb_controls controlsInit()
{
	ogb_controls controls{};
	controls.struct_size = sizeof(ogb_controls);
	controls.abi_version = OGB_ABI_VERSION;
	return controls;
}

void frameOnce(ogb_peer* peer, double& last)
{
	std::this_thread::sleep_for(std::chrono::duration<double>(kFrameSeconds));
	const double now = nowSeconds();
	ogb_peer_frame(peer, now - last);
	last = now;
}

class OpenedClient
{
public:
	OpenedClient()
		: m_server(withFloor(authorityConfig()))
	{
		if (!m_server.waitOpened(kJoinSeconds))
			return;
		const ogb_peer_config config = withFloor(clientConfig(m_server.boundPort()));
		if (ogb_peer_create(&config, &m_client) != OGB_OK || ogb_peer_open(m_client) != OGB_OK)
			return;
		double last = nowSeconds();
		const double giveUp = nowSeconds() + kJoinSeconds;
		while (infoOf(m_client).own_sim_id == 0u && nowSeconds() < giveUp)
			frameOnce(m_client, last);
	}

	~OpenedClient()
	{
		if (m_client != nullptr)
			ogb_peer_destroy(m_client);
		m_server.join();
	}

	OpenedClient(const OpenedClient&) = delete;
	OpenedClient& operator=(const OpenedClient&) = delete;

	ogb_peer* peer() const { return m_client; }
	bool ready() const { return m_client != nullptr && infoOf(m_client).own_sim_id != 0u; }

private:
	PeerThread m_server;
	ogb_peer*  m_client = nullptr;
};

struct DeviceState
{
	glm::vec2 moveKeys{ 0.f, 0.f };
	bool dpadHeld = false;
	glm::vec2 leftStick{ 0.f, 0.f };
	glm::vec2 rightStick{ 0.f, 0.f };
	bool holdGuard = false;
	bool leftAttack = false;
	bool rightAttack = false;
};

ogb_controls controlsOfFrame(const brawlerInputCollectionTest::ScriptFrame& frame, DeviceState& held)
{
	if (frame.moveKeys)
	{
		held.moveKeys = *frame.moveKeys;
		held.dpadHeld = frame.dpadHeld;
	}
	if (frame.leftStick)
		held.leftStick = *frame.leftStick;
	if (frame.rightStick)
		held.rightStick = *frame.rightStick;
	if (frame.holdGuard)
		held.holdGuard = *frame.holdGuard;
	if (frame.leftAttack)
		held.leftAttack = *frame.leftAttack;
	if (frame.rightAttack)
		held.rightAttack = *frame.rightAttack;

	ogb_controls controls = controlsInit();
	controls.flags = (frame.bound ? OGB_CONTROLS_BOUND : 0u) | (held.dpadHeld ? OGB_CONTROLS_DPAD_HELD : 0u)
		| (frame.toggleBlockLook ? OGB_CONTROLS_TOGGLE_BLOCK_LOOK : 0u) | (held.holdGuard ? OGB_CONTROLS_HOLD_GUARD : 0u)
		| (held.leftAttack ? OGB_CONTROLS_LEFT_ATTACK : 0u) | (held.rightAttack ? OGB_CONTROLS_RIGHT_ATTACK : 0u);
	controls.scheme = static_cast<uint32_t>(frame.settings.scheme) + 1u;
	controls.move_keys[0] = held.moveKeys.x;
	controls.move_keys[1] = held.moveKeys.y;
	controls.left_stick[0] = held.leftStick.x;
	controls.left_stick[1] = held.leftStick.y;
	controls.right_stick[0] = held.rightStick.x;
	controls.right_stick[1] = -held.rightStick.y;
	if (frame.primaryCursor)
	{
		controls.flags |= OGB_CONTROLS_PRIMARY | OGB_CONTROLS_CURSOR;
		controls.cursor_position[0] = frame.primaryCursor->x;
		controls.cursor_position[1] = frame.primaryCursor->y;
	}
	return controls;
}

dInput::stickRouting::RoutingSettings withOtherScheme(dInput::stickRouting::RoutingSettings settings)
{
	settings.scheme = static_cast<dAttackMachineSimulation::MovementScheme>((static_cast<int>(settings.scheme) + 1) % 4);
	return settings;
}

struct ControlsRun
{
	std::vector<std::string> rows;
	std::vector<ogb_status> statuses;
	int schemeMismatches = 0;
};

ControlsRun runThroughSetControls(ogb_peer* client, const std::vector<brawlerInputCollectionTest::ScriptFrame>& script)
{
	using brawlerInputCollectionTest::inputBytesOf;
	using brawlerInputCollectionTest::RoutingGlobalsRestorer;
	const RoutingGlobalsRestorer restorer;
	LocalInputCache<simulatableBrawler::PlayerInput> delayLine(simulatableBrawler::getZeroPlayerInput());
	ControlsRun run;
	DeviceState held;
	std::uint32_t tick = 100u;
	char row[200];
	for (std::size_t index = 0; index < script.size(); ++index)
	{
		const brawlerInputCollectionTest::ScriptFrame& frame = script[index];
		RoutingGlobalsRestorer::store(withOtherScheme(frame.settings));
		const ogb_controls controls = controlsOfFrame(frame, held);
		run.statuses.push_back(ogb_peer_set_controls(client, 0u, &controls));
		if (dAttackMachineSimulation::g_movementScheme.load() != frame.settings.scheme)
			++run.schemeMismatches;
		ogbControls::LocalControls* const local = ogbControls::localControlsOf(client, 0u);
		if (local == nullptr)
			break;
		if (frame.tickCharacter)
		{
			const glm::vec3 mouseAim = frame.mouseAim;
			local->stage(std::optional<glm::vec3>(frame.camForward),
				[mouseAim](const std::optional<ogbControls::CursorRay>&) { return mouseAim; }, 10.0 + static_cast<double>(index) / 60.0);
		}
		std::snprintf(row, sizeof(row), "%zu v - %s", index, inputBytesOf(local->visualizationInput()).c_str());
		run.rows.emplace_back(row);
		if (frame.publish)
			local->publish();
		for (int step = 0; step < frame.steps; ++step)
		{
			const simulatableBrawler::PlayerInput input = local->stepInput(tick, delayLine);
			delayLine.push(static_cast<std::int32_t>(tick), input);
			std::snprintf(row, sizeof(row), "%zu s %u %s", index, tick, inputBytesOf(input).c_str());
			run.rows.emplace_back(row);
			++tick;
		}
	}
	return run;
}

const ogb_pose* poseOf(const std::vector<ogb_pose>& poses, std::uint32_t simId)
{
	for (const ogb_pose& pose : poses)
	{
		if (pose.sim_id == simId)
			return &pose;
	}
	return nullptr;
}
} // namespace

TEST_CASE("OgbControls.The17aDeviceTableThroughSetControlsGivesThePreMoveBytes", "[ogb]")
{
	using namespace brawlerInputCollectionTest;
	const std::vector<ScriptFrame> script = makeInputCollectionScript();
	const std::vector<std::string> expected = preMoveRows();
	REQUIRE(script.size() == 84);
	REQUIRE(expected.size() == 168);

	OpenedClient client;
	REQUIRE(client.ready());
	const ControlsRun run = runThroughSetControls(client.peer(), script);
	const std::size_t first = firstDifference(run.rows, expected);
	INFO("first differing row " << first << ": got '" << (first < run.rows.size() ? run.rows[first] : std::string("<none>"))
		<< "', 17a's table gave '" << (first < expected.size() ? expected[first] : std::string("<none>")) << "'");
	CHECK(run.rows.size() == expected.size());
	CHECK(first == expected.size());
	CHECK(run.schemeMismatches == 0);
	CHECK(std::count(run.statuses.begin(), run.statuses.end(), OGB_OK) == static_cast<std::ptrdiff_t>(script.size()));
}

TEST_CASE("OgbControls.SchemeKeepLeavesTheMovementSchemeAsItIs", "[ogb]")
{
	const brawlerInputCollectionTest::RoutingGlobalsRestorer restorer;
	OpenedClient client;
	REQUIRE(client.ready());
	ogb_controls controls = controlsInit();
	controls.scheme = OGB_SCHEME_AIM_RELATIVE_SWAPPED;
	CHECK(ogb_peer_set_controls(client.peer(), 0u, &controls) == OGB_OK);
	CHECK(dAttackMachineSimulation::g_movementScheme.load() == dAttackMachineSimulation::MovementScheme::AimRelativeSwapped);
	controls.scheme = OGB_SCHEME_KEEP;
	CHECK(ogb_peer_set_controls(client.peer(), 0u, &controls) == OGB_OK);
	CHECK(dAttackMachineSimulation::g_movementScheme.load() == dAttackMachineSimulation::MovementScheme::AimRelativeSwapped);
	controls.scheme = OGB_SCHEME_CAMERA_RELATIVE;
	CHECK(ogb_peer_set_controls(client.peer(), 0u, &controls) == OGB_OK);
	CHECK(dAttackMachineSimulation::g_movementScheme.load() == dAttackMachineSimulation::MovementScheme::CameraRelative);
}

TEST_CASE("OgbControls.ControlsForAnIndexThatIsNotLiveAreDroppedAndCounted", "[ogb]")
{
	OpenedClient client;
	REQUIRE(client.ready());
	const ogb_controls controls = controlsInit();
	const std::uint32_t before = countersOf(client.peer()).local_inputs_dropped;
	CHECK(ogb_peer_set_controls(client.peer(), 1u, &controls) == OGB_OK);
	CHECK(ogb_peer_set_controls(client.peer(), 3u, &controls) == OGB_OK);
	CHECK(countersOf(client.peer()).local_inputs_dropped == before + 2u);
	CHECK(ogbControls::localControlsOf(client.peer(), 1u) == nullptr);
	CHECK(ogb_peer_set_controls(client.peer(), 0u, &controls) == OGB_OK);
	CHECK(countersOf(client.peer()).local_inputs_dropped == before + 2u);
	CHECK(ogbControls::localControlsOf(client.peer(), 0u) != nullptr);
}

TEST_CASE("OgbControls.MalformedControlsAreRefused", "[ogb]")
{
	OpenedClient client;
	REQUIRE(client.ready());
	const float nan = std::numeric_limits<float>::quiet_NaN();
	const float inf = std::numeric_limits<float>::infinity();
	std::vector<ogb_controls> bad;
	for (int field = 0; field < 9; ++field)
	{
		ogb_controls controls = controlsInit();
		switch (field)
		{
		case 0: controls.flags = 256u; break;
		case 1: controls.scheme = OGB_SCHEME_AIM_RELATIVE_SWAPPED + 1u; break;
		case 2: controls.move_keys[1] = nan; break;
		case 3: controls.left_stick[0] = inf; break;
		case 4: controls.right_stick[1] = nan; break;
		case 5: controls.look[0] = -inf; break;
		case 6: controls.cursor_position[1] = nan; break;
		case 7: controls.cursor_ray_origin[2] = nan; break;
		default: controls.cursor_ray_direction[0] = inf; break;
		}
		bad.push_back(controls);
	}
	for (std::size_t index = 0; index < bad.size(); ++index)
	{
		INFO("malformed field " << index);
		CHECK(ogb_peer_set_controls(client.peer(), 0u, &bad[index]) == OGB_INVALID_ARGUMENT);
	}
	CHECK(ogbControls::localControlsOf(client.peer(), 0u) == nullptr);
	ogb_controls prefixOnly = controlsInit();
	prefixOnly.struct_size = 8u;
	CHECK(ogb_peer_set_controls(client.peer(), 0u, &prefixOnly) == OGB_NOT_IMPLEMENTED);
}

TEST_CASE("OgbControls.HeldMoveKeysWalkTheOwnBrawlerThroughTheStep", "[ogb]")
{
	LogCapture log;
	OpenedClient client;
	REQUIRE(client.ready());
	ogb_peer* const peer = client.peer();
	REQUIRE(ogb_peer_start_session(peer) == OGB_OK);
	const std::uint32_t own = infoOf(peer).own_sim_id;
	double last = nowSeconds();
	const auto settleUntil = [&](auto done)
	{
		const double giveUp = nowSeconds() + kJoinSeconds;
		while (!done() && nowSeconds() < giveUp)
			frameOnce(peer, last);
		return done();
	};
	REQUIRE(settleUntil([&] { return poseOf(posesOf(peer), own) != nullptr; }));
	const auto settledAt = [&](double seconds)
	{
		const double end = nowSeconds() + seconds;
		while (nowSeconds() < end)
			frameOnce(peer, last);
	};
	settledAt(1.0);
	const ogb_pose before = *poseOf(posesOf(peer), own);

	ogb_controls controls = controlsInit();
	controls.flags = OGB_CONTROLS_BOUND;
	controls.move_keys[1] = 1.f;
	const double end = nowSeconds() + 1.5;
	std::uint32_t refused = 0u;
	while (nowSeconds() < end)
	{
		if (ogb_peer_set_controls(peer, 0u, &controls) != OGB_OK)
			++refused;
		frameOnce(peer, last);
	}
	const ogb_pose after = *poseOf(posesOf(peer), own);
	const float dx = after.local[0] - before.local[0];
	const float dz = after.local[2] - before.local[2];
	INFO("own brawler moved (" << dx << ", " << dz << ") m");
	CHECK(refused == 0u);
	CHECK(dz < -1.f);
	CHECK(std::fabs(dx) < 0.25f);
}

TEST_CASE("OgbControls.ACursorMovedUnderBlockLookLeavesTheGamepadLatch", "[ogb]")
{
	const brawlerInputCollectionTest::RoutingGlobalsRestorer restorer;
	OpenedClient client;
	REQUIRE(client.ready());
	const auto stagedWith = [&](float cursorX, float cursorY, bool toggleBlockLook)
	{
		ogb_controls controls = controlsInit();
		controls.flags = OGB_CONTROLS_BOUND | OGB_CONTROLS_PRIMARY | OGB_CONTROLS_CURSOR
			| (toggleBlockLook ? OGB_CONTROLS_TOGGLE_BLOCK_LOOK : 0u);
		controls.right_stick[0] = 0.9f;
		controls.cursor_position[0] = cursorX;
		controls.cursor_position[1] = cursorY;
		REQUIRE(ogb_peer_set_controls(client.peer(), 0u, &controls) == OGB_OK);
		ogbControls::LocalControls* const local = ogbControls::localControlsOf(client.peer(), 0u);
		REQUIRE(local != nullptr);
		local->stage(std::nullopt, [](const std::optional<ogbControls::CursorRay>&) { return glm::vec3(0.f, 0.f, 0.f); },
			nowSeconds());
		return local->liveSample();
	};
	const auto anchored = stagedWith(100.f, 100.f, false);
	CHECK(anchored.lastMoveInputWasGamepad);
	CHECK_FALSE(anchored.blockLook);
	const auto blocked = stagedWith(100.f, 100.f, true);
	CHECK(blocked.blockLook);
	CHECK(blocked.lastMoveInputWasGamepad);
	const auto movedUnderBlockLook = stagedWith(400.f, 400.f, false);
	CHECK(movedUnderBlockLook.blockLook);
	CHECK(movedUnderBlockLook.lastMoveInputWasGamepad);
	const auto unblocked = stagedWith(400.f, 400.f, true);
	CHECK_FALSE(unblocked.blockLook);
	CHECK_FALSE(unblocked.lastMoveInputWasGamepad);
}

TEST_CASE("OgbControls.ThisFramesControlsReachThisFramesSteps", "[ogb]")
{
	OpenedClient client;
	REQUIRE(client.ready());
	ogb_peer* const peer = client.peer();
	REQUIRE(ogb_peer_start_session(peer) == OGB_OK);
	const std::uint32_t own = infoOf(peer).own_sim_id;
	double last = nowSeconds();
	ogb_controls rest = controlsInit();
	rest.flags = OGB_CONTROLS_BOUND;
	ogb_controls forward = rest;
	forward.move_keys[1] = 1.f;
	const auto record = [&]
	{
		const ogbControls::LocalControls* const local = ogbControls::localControlsOf(peer, 0u);
		return local != nullptr ? local->stepRecord() : ogbControls::StepRecord{};
	};
	const auto frameWith = [&](const ogb_controls& controls)
	{
		REQUIRE(ogb_peer_set_controls(peer, 0u, &controls) == OGB_OK);
		frameOnce(peer, last);
	};
	const double giveUp = nowSeconds() + kJoinSeconds;
	while (nowSeconds() < giveUp && (poseOf(posesOf(peer), own) == nullptr || record().steps < 30u))
		frameWith(rest);
	REQUIRE(record().steps >= 30u);

	int stepped = 0;
	int stepless = 0;
	for (int attempt = 0; attempt < 20 && stepped == 0; ++attempt)
	{
		for (int frame = 0; frame < 4; ++frame)
			frameWith(rest);
		const ogbControls::StepRecord atRest = record();
		REQUIRE(glm::length(atRest.last.moveDirectionWorld) < 1e-6f);
		frameWith(forward);
		const ogbControls::StepRecord after = record();
		if (after.steps == atRest.steps)
		{
			++stepless;
			continue;
		}
		INFO("the forward frame ran " << after.steps - atRest.steps << " step(s); the last stepped moveDirectionWorld ("
			<< after.last.moveDirectionWorld.x << ", " << after.last.moveDirectionWorld.y << ", "
			<< after.last.moveDirectionWorld.z << ")");
		CHECK(glm::length(after.last.moveDirectionWorld) > 0.5f);
		++stepped;
	}
	INFO(stepless << " forward frame(s) ran no step");
	REQUIRE(stepped == 1);
}

TEST_CASE("OgbControls.AHeldStickOrDpadRelatchesTheGamepadAfterACursorNudge", "[ogb]")
{
	const brawlerInputCollectionTest::RoutingGlobalsRestorer restorer;
	OpenedClient client;
	REQUIRE(client.ready());
	for (const bool dpad : { false, true })
	{
		INFO((dpad ? "move keys with the D-pad held" : "right stick") << " held still");
		const auto stagedWith = [&](float cursorX)
		{
			ogb_controls controls = controlsInit();
			controls.flags = OGB_CONTROLS_BOUND | OGB_CONTROLS_PRIMARY | OGB_CONTROLS_CURSOR | (dpad ? OGB_CONTROLS_DPAD_HELD : 0u);
			if (dpad)
				controls.move_keys[1] = 1.f;
			else
				controls.right_stick[0] = 0.9f;
			controls.cursor_position[0] = cursorX;
			controls.cursor_position[1] = 100.f;
			REQUIRE(ogb_peer_set_controls(client.peer(), 0u, &controls) == OGB_OK);
			ogbControls::LocalControls* const local = ogbControls::localControlsOf(client.peer(), 0u);
			REQUIRE(local != nullptr);
			local->stage(std::nullopt, [](const std::optional<ogbControls::CursorRay>&) { return glm::vec3(0.f, 0.f, 0.f); },
				nowSeconds());
			return local->liveSample().lastMoveInputWasGamepad;
		};
		const float anchor = dpad ? 120.f : 100.f;
		const float nudged = anchor + 20.f;
		CHECK(stagedWith(anchor));
		CHECK_FALSE(stagedWith(nudged));
		CHECK(stagedWith(nudged));
		CHECK(stagedWith(nudged));
	}
}
