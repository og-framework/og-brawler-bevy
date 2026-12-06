// SPDX-License-Identifier: BUSL-1.1
// docs/OgbControls-rationale.md

#include <catch_amalgamated.hpp>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include "../OgbCamera.h"
#include "../OgbControls.h"
#include "og_brawler.h"

namespace
{
constexpr float kAspect = 16.f / 9.f;
constexpr double kWithinDeg = 1.0;
constexpr double kRateTolerance = 0.02;

class RoutingScope
{
public:
	RoutingScope()
		: m_scheme(dAttackMachineSimulation::g_movementScheme.load())
		, m_swap(dAttackMachineSimulation::g_swapMoveAndAimSticks.load())
		, m_feedsAim(dAttackMachineSimulation::g_gamepadMoveStickFeedsAim.load())
	{
		dAttackMachineSimulation::g_movementScheme = dAttackMachineSimulation::MovementScheme::CameraRelative;
		dAttackMachineSimulation::g_swapMoveAndAimSticks = false;
		dAttackMachineSimulation::g_gamepadMoveStickFeedsAim = true;
	}

	~RoutingScope()
	{
		dAttackMachineSimulation::g_movementScheme = m_scheme;
		dAttackMachineSimulation::g_swapMoveAndAimSticks = m_swap;
		dAttackMachineSimulation::g_gamepadMoveStickFeedsAim = m_feedsAim;
	}

	RoutingScope(const RoutingScope&) = delete;
	RoutingScope& operator=(const RoutingScope&) = delete;

private:
	const dAttackMachineSimulation::MovementScheme m_scheme;
	const bool m_swap;
	const bool m_feedsAim;
};

struct Physical
{
	glm::vec2 leftStick{ 0.f, 0.f };
	glm::vec2 rightStick{ 0.f, 0.f };
	glm::vec2 mousePixels{ 0.f, 0.f };
};

struct UnrealSource
{
	const char* leftStick;
	const char* rightStick;
	const char* mouse;
};

constexpr UnrealSource kUnrealSource{
	"XInputInterface.cpp:309 sends sThumbLY up-positive; SceneViewport.cpp:1149 leaves Gamepad_LeftY; GameInputMapping.cpp "
	"MoveStick binds Gamepad_LeftStick_XY with no modifier; OGBrawlerInputCollectionComponent.cpp:248-252 onMoveStick "
	"notes (v.X, v.Y * -1)",
	"XInputInterface.cpp:312 sends sThumbRY up-positive; SceneViewport.cpp:1149 negates Gamepad_RightY; PlayerInput.cpp:319,337 "
	"accumulates it from +0; GameInputMapping.cpp Aim binds Gamepad_RightStick_XY with no modifier; "
	"OGBrawlerInputCollectionComponent.cpp:254-258 onAim notes (v.X, v.Y)",
	"SceneViewport.cpp:773-776 MouseDelta.X += dx, MouseDelta.Y -= dy; DefaultInput.ini:17 Mouse2D Sensitivity 0.07, which "
	"EnhancedInputSubsystemInterface.cpp:599-646 puts first as a Scalar on a mouse key; GameInputMapping.cpp Look's Negate; "
	"OGBrawlerInputCollectionComponent.cpp:260-264 onLook adds (v.X, v.Y)",
};

glm::vec2 unrealMoveStickNote(const glm::vec2& stickUp)
{
	const double x = 0.0 + static_cast<double>(stickUp.x);
	const double y = 0.0 + static_cast<double>(stickUp.y);
	return glm::vec2(static_cast<float>(x), static_cast<float>(y) * -1.f);
}

glm::vec2 unrealAimNote(const glm::vec2& stickUp)
{
	const double x = 0.0 + static_cast<double>(stickUp.x);
	const double y = 0.0 + static_cast<double>(-stickUp.y);
	return glm::vec2(static_cast<float>(x), static_cast<float>(y));
}

glm::vec2 unrealLookOf(const glm::vec2& mousePixelsDown)
{
	const double sensitivity = static_cast<double>(0.07f);
	const double mouse2DX = 0.0 + static_cast<double>(mousePixelsDown.x);
	const double mouse2DY = 0.0 - static_cast<double>(mousePixelsDown.y);
	return glm::vec2(static_cast<float>(-(mouse2DX * sensitivity)), static_cast<float>(-(mouse2DY * sensitivity)));
}

bool sameBits(const glm::vec2& a, const glm::vec2& b)
{
	return std::memcmp(&a, &b, sizeof(glm::vec2)) == 0;
}

std::string text(const glm::vec2& v)
{
	char buffer[96];
	std::snprintf(buffer, sizeof(buffer), "(%.9g, %.9g)", static_cast<double>(v.x), static_cast<double>(v.y));
	return buffer;
}

std::string text(const glm::vec3& v)
{
	char buffer[128];
	std::snprintf(buffer, sizeof(buffer), "(%.6f, %.6f, %.6f)", static_cast<double>(v.x), static_cast<double>(v.y),
		static_cast<double>(v.z));
	return buffer;
}

ogb_controls deviceControlsOf(const Physical& physical, bool toggleBlockLook)
{
	ogb_controls controls{};
	controls.struct_size = sizeof(ogb_controls);
	controls.abi_version = OGB_ABI_VERSION;
	controls.flags = OGB_CONTROLS_BOUND | OGB_CONTROLS_PRIMARY | (toggleBlockLook ? OGB_CONTROLS_TOGGLE_BLOCK_LOOK : 0u);
	controls.scheme = OGB_SCHEME_KEEP;
	controls.left_stick[0] = physical.leftStick.x;
	controls.left_stick[1] = physical.leftStick.y;
	controls.right_stick[0] = physical.rightStick.x;
	controls.right_stick[1] = physical.rightStick.y;
	controls.look[0] = physical.mousePixels.x;
	controls.look[1] = physical.mousePixels.y;
	return controls;
}

class UnrealInput
{
public:
	void frame(const Physical& physical, bool toggleBlockLook)
	{
		const auto settings = brawlerInputCollection::loadRoutingSettings();
		if (ogbControls::actuatedOrChanged(physical.leftStick, m_lastLeft))
			m_collection.noteLeftStick(unrealMoveStickNote(physical.leftStick), settings);
		if (ogbControls::actuatedOrChanged(physical.rightStick, m_lastRight))
			m_collection.noteRightStick(unrealAimNote(physical.rightStick), settings);
		m_lastLeft = physical.leftStick;
		m_lastRight = physical.rightStick;
		m_look += unrealLookOf(physical.mousePixels);
		if (toggleBlockLook)
			m_collection.toggleBlockLook();
	}

	brawlerCameraDirector::SoloLookControls takeSoloLookControls()
	{
		const glm::vec2 look = m_look;
		m_look = glm::vec2(0.f, 0.f);
		return brawlerCameraDirector::SoloLookControls{ m_collection.liveSample().blockLook, look,
			brawlerInputCollection::SampleReads{ m_collection.liveSample(), brawlerInputCollection::loadRoutingSettings() }
				.getAimStick() };
	}

	void stage(const glm::vec3& camForward)
	{
		m_collection.setCamForward(camForward);
		m_collection.setMouseAim(glm::vec3(0.f, 0.f, 0.f));
		m_collection.stageSample(0.0, brawlerInputCollection::loadRoutingSettings());
	}

	const brawlerInputCollection::BrawlerInputSample& liveSample() const { return m_collection.liveSample(); }

private:
	brawlerInputCollection::BrawlerInputCollection m_collection;
	glm::vec2 m_look{ 0.f, 0.f };
	glm::vec2 m_lastLeft{ 0.f, 0.f };
	glm::vec2 m_lastRight{ 0.f, 0.f };
};

class BevyInput
{
public:
	void frame(const Physical& physical, bool toggleBlockLook) { m_controls.apply(deviceControlsOf(physical, toggleBlockLook)); }

	brawlerCameraDirector::SoloLookControls takeSoloLookControls() { return m_controls.takeSoloLookControls(); }

	void stage(const glm::vec3& camForward)
	{
		m_controls.stage(camForward, [](const std::optional<ogbControls::CursorRay>&) { return glm::vec3(0.f, 0.f, 0.f); }, 0.0);
	}

	const brawlerInputCollection::BrawlerInputSample& liveSample() const { return m_controls.liveSample(); }

private:
	ogbControls::LocalControls m_controls;
};

glm::vec3 aimOf(const brawlerInputCollection::BrawlerInputSample& sample)
{
	return brawlerInputCollection::SampleReads{ sample, brawlerInputCollection::loadRoutingSettings() }.buildAimDirection();
}

glm::vec3 moveOf(const brawlerInputCollection::BrawlerInputSample& sample)
{
	return brawlerInputCollection::SampleReads{ sample, brawlerInputCollection::loadRoutingSettings() }.buildMoveDirectionWorld();
}

struct ConventionRow
{
	const char* name;
	Physical physical;
	const char* source;
	glm::vec3 expectedAim;
	glm::vec3 expectedMove;
};

template <typename Input>
struct Reached
{
	glm::vec2 leftStick;
	glm::vec2 rightStick;
	glm::vec2 look;
	glm::vec3 aim;
	glm::vec3 move;
};

template <typename Input>
Reached<Input> reachedBy(const Physical& physical, const glm::vec3& camForward)
{
	Input input;
	input.frame(physical, false);
	input.stage(camForward);
	const brawlerCameraDirector::SoloLookControls look = input.takeSoloLookControls();
	return Reached<Input>{ input.liveSample().leftStick, input.liveSample().rightStick, look.lookUnits, aimOf(input.liveSample()),
		moveOf(input.liveSample()) };
}

struct Rates
{
	double stickYawDegPerSec = 0.0;
	double stickPitchDegPerSec = 0.0;
	double mouseYawDegPerSec = 0.0;
	double mousePitchDegPerSec = 0.0;
	double pullReturnSeconds = 0.0;
	double lookOffReturnSeconds = 0.0;
	std::uint32_t steps = 0u;
};

template <typename Input>
class CameraRun
{
public:
	explicit CameraRun(float dt) : m_dt(dt)
	{
		frame(Physical{}, false);
		m_isoPitch = m_pitch;
		frame(Physical{}, true);
	}

	CameraRun(const CameraRun&) = delete;
	CameraRun& operator=(const CameraRun&) = delete;

	static Rates measure(float dt)
	{
		Rates rates;
		{
			CameraRun run(dt);
			const double start = run.m_unwrappedYaw;
			run.frames(0.5, Physical{ {}, glm::vec2(1.f, 0.f), {} });
			rates.stickYawDegPerSec = (run.m_unwrappedYaw - start) / 0.5;
			rates.steps += run.m_steps;
		}
		{
			CameraRun run(dt);
			const double start = run.m_pitch;
			run.frames(0.25, Physical{ {}, glm::vec2(0.f, 1.f), {} });
			rates.stickPitchDegPerSec = (run.m_pitch - start) / 0.25;
			run.frame(Physical{}, false);
			const double yawStart = run.m_unwrappedYaw;
			const double pullStart = run.m_seconds;
			const Physical yawing{ {}, {}, glm::vec2(600.f * dt, 0.f) };
			rates.pullReturnSeconds = run.secondsUntilWithinIso(yawing, false) - pullStart;
			rates.mouseYawDegPerSec = (run.m_unwrappedYaw - yawStart) / (run.m_seconds - pullStart);
			rates.steps += run.m_steps;
		}
		{
			CameraRun run(dt);
			const double start = run.m_pitch;
			run.frames(0.25, Physical{ {}, {}, glm::vec2(0.f, -300.f * dt) });
			rates.mousePitchDegPerSec = (run.m_pitch - start) / 0.25;
			rates.steps += run.m_steps;
		}
		{
			CameraRun run(dt);
			run.frames(0.25, Physical{ {}, glm::vec2(0.f, 1.f), {} });
			run.frame(Physical{}, false);
			const double offStart = run.m_seconds;
			rates.lookOffReturnSeconds = run.secondsUntilWithinIso(Physical{}, true) - offStart;
			rates.steps += run.m_steps;
		}
		return rates;
	}

	static double burstPullSeconds(float dt)
	{
		CameraRun run(dt);
		run.frames(0.25, Physical{ {}, glm::vec2(0.f, 1.f), {} });
		run.frame(Physical{}, false);
		const double pullStart = run.m_seconds;
		const auto burstAt = [&run, pullStart](double seconds) { return std::floor((seconds - pullStart) * 60.0 + 1.e-9); };
		return run.secondsUntilWithinIsoBy(
				   [&run, burstAt]() {
					   const double bursts = burstAt(run.m_seconds + static_cast<double>(run.m_dt)) - burstAt(run.m_seconds);
					   return Physical{ {}, {}, glm::vec2(10.f * static_cast<float>(bursts), 0.f) };
				   },
				   false)
			- pullStart;
	}

private:
	void frame(const Physical& physical, bool toggleBlockLook)
	{
		m_input.frame(physical, toggleBlockLook);
		ogbCamera::LocalBrawler brawler;
		brawler.simId = 7u;
		brawler.root = glm::vec3(0.f, 1.f, 0.f);
		brawler.supported = true;
		brawler.controls = m_input.takeSoloLookControls();
		const std::optional<ogbCamera::View> view = m_camera.step(m_settings, m_dt, kAspect, { brawler },
			[](const glm::vec3&, const glm::vec3&) { return std::optional<float>(); });
		REQUIRE(view.has_value());
		const double yaw = static_cast<double>(view->viewYawDeg);
		if (m_steps > 0u)
			m_unwrappedYaw += std::remainder(yaw - m_lastYaw, 360.0);
		m_lastYaw = yaw;
		m_pitch = static_cast<double>(view->viewPitchDeg);
		m_seconds += static_cast<double>(m_dt);
		++m_steps;
	}

	void frames(double seconds, const Physical& physical)
	{
		const long count = std::lround(seconds / static_cast<double>(m_dt));
		for (long index = 0; index < count; ++index)
			frame(physical, false);
	}

	double secondsUntilWithinIso(const Physical& physical, bool toggleFirst)
	{
		return secondsUntilWithinIsoBy([&physical]() { return physical; }, toggleFirst);
	}

	template <typename PhysicalOfFrame>
	double secondsUntilWithinIsoBy(PhysicalOfFrame physicalOfFrame, bool toggleFirst)
	{
		bool toggle = toggleFirst;
		double lastError = std::abs(m_pitch - m_isoPitch);
		for (int guard = 0; guard < 20000; ++guard)
		{
			frame(physicalOfFrame(), toggle);
			toggle = false;
			const double error = std::abs(m_pitch - m_isoPitch);
			if (error <= kWithinDeg)
				return m_seconds - static_cast<double>(m_dt) * (kWithinDeg - error) / (lastError - error);
			lastError = error;
		}
		FAIL("the pitch never came within 1 degree of the iso pitch");
		return 0.0;
	}

	float m_dt;
	Input m_input;
	ogbCamera::Settings m_settings;
	ogbCamera::Camera m_camera{ m_settings };
	double m_unwrappedYaw = 0.0;
	double m_lastYaw = 0.0;
	double m_pitch = 0.0;
	double m_isoPitch = 0.0;
	double m_seconds = 0.0;
	std::uint32_t m_steps = 0u;
};

struct RateField
{
	const char* name;
	double Rates::*field;
};

constexpr RateField kRateFields[] = {
	{ "stick yaw deg/s", &Rates::stickYawDegPerSec },
	{ "stick pitch deg/s", &Rates::stickPitchDegPerSec },
	{ "mouse yaw deg/s at 600 px/s", &Rates::mouseYawDegPerSec },
	{ "mouse pitch deg/s at 300 px/s up", &Rates::mousePitchDegPerSec },
	{ "return to 60 deg under the mouse yaw, s", &Rates::pullReturnSeconds },
	{ "return to 60 deg with look mode off, s", &Rates::lookOffReturnSeconds },
};

constexpr float kDeltas[] = { 1.f / 60.f, 1.f / 144.f, 1.f / 240.f };

bool withinShare(double actual, double expected, double share)
{
	return std::abs(actual - expected) <= share * std::abs(expected);
}
} // namespace

TEST_CASE("OgbControls.EachPhysicalInputReachesOgBrawlerAsUnrealsPathHandsIt", "[ogb]")
{
	const RoutingScope routing;
	const glm::vec3 camForward = simFrame::kForward;
	const glm::vec3 back = -simFrame::kForward;
	const glm::vec3 none(0.f, 0.f, 0.f);
	const ConventionRow rows[] = {
		{ "left stick up", { glm::vec2(0.f, 1.f), {}, {} }, kUnrealSource.leftStick, camForward, camForward },
		{ "left stick down", { glm::vec2(0.f, -1.f), {}, {} }, kUnrealSource.leftStick, back, back },
		{ "left stick left", { glm::vec2(-1.f, 0.f), {}, {} }, kUnrealSource.leftStick, simFrame::kLeft, simFrame::kLeft },
		{ "left stick right", { glm::vec2(1.f, 0.f), {}, {} }, kUnrealSource.leftStick, simFrame::kRight, simFrame::kRight },
		{ "right stick up", { {}, glm::vec2(0.f, 1.f), {} }, kUnrealSource.rightStick, camForward, none },
		{ "right stick down", { {}, glm::vec2(0.f, -1.f), {} }, kUnrealSource.rightStick, back, none },
		{ "right stick left", { {}, glm::vec2(-1.f, 0.f), {} }, kUnrealSource.rightStick, simFrame::kLeft, none },
		{ "right stick right", { {}, glm::vec2(1.f, 0.f), {} }, kUnrealSource.rightStick, simFrame::kRight, none },
		{ "right stick part way up and left", { {}, glm::vec2(-0.3f, 0.6f), {} }, kUnrealSource.rightStick,
			glm::normalize(glm::vec3(-0.3f, 0.f, -0.6f)), none },
		{ "mouse up 40 px", { {}, {}, glm::vec2(0.f, -40.f) }, kUnrealSource.mouse, camForward, none },
		{ "mouse down 40 px", { {}, {}, glm::vec2(0.f, 40.f) }, kUnrealSource.mouse, camForward, none },
		{ "mouse left 40 px", { {}, {}, glm::vec2(-40.f, 0.f) }, kUnrealSource.mouse, camForward, none },
		{ "mouse right 37 px", { {}, {}, glm::vec2(37.f, 0.f) }, kUnrealSource.mouse, camForward, none },
	};
	for (const ConventionRow& row : rows)
	{
		INFO(row.name << "; Unreal's path: " << row.source);
		const Reached<BevyInput> bevy = reachedBy<BevyInput>(row.physical, camForward);
		const Reached<UnrealInput> unreal = reachedBy<UnrealInput>(row.physical, camForward);
		INFO("left stick Bevy " << text(bevy.leftStick) << " Unreal " << text(unreal.leftStick));
		INFO("right stick Bevy " << text(bevy.rightStick) << " Unreal " << text(unreal.rightStick));
		INFO("look Bevy " << text(bevy.look) << " Unreal " << text(unreal.look));
		INFO("aim Bevy " << text(bevy.aim) << " Unreal " << text(unreal.aim) << " expected " << text(row.expectedAim));
		INFO("move Bevy " << text(bevy.move) << " Unreal " << text(unreal.move) << " expected " << text(row.expectedMove));
		CHECK(sameBits(bevy.leftStick, unreal.leftStick));
		CHECK(sameBits(bevy.rightStick, unreal.rightStick));
		CHECK(sameBits(bevy.look, unreal.look));
		CHECK(glm::length(bevy.aim - row.expectedAim) <= 1.e-5f);
		CHECK(glm::length(unreal.aim - row.expectedAim) <= 1.e-5f);
		CHECK(glm::length(bevy.move - row.expectedMove) <= 1.e-5f);
		CHECK(glm::length(unreal.move - row.expectedMove) <= 1.e-5f);
	}
}

TEST_CASE("OgbControls.AReleasedRightStickNotesUnrealsPositiveZero", "[ogb]")
{
	const RoutingScope routing;
	BevyInput bevy;
	UnrealInput unreal;
	bevy.frame(Physical{ {}, glm::vec2(0.5f, 0.5f), {} }, false);
	unreal.frame(Physical{ {}, glm::vec2(0.5f, 0.5f), {} }, false);
	bevy.frame(Physical{}, false);
	unreal.frame(Physical{}, false);
	INFO("Bevy " << text(bevy.liveSample().rightStick) << " Unreal " << text(unreal.liveSample().rightStick));
	CHECK(sameBits(bevy.liveSample().rightStick, unreal.liveSample().rightStick));
	CHECK_FALSE(std::signbit(bevy.liveSample().rightStick.y));
}

TEST_CASE("OgbCamera.TheSoloOrbitsRatesEqualUnrealsAtEveryFrameDelta", "[ogb]")
{
	const RoutingScope routing;
	std::vector<Rates> bevyRates;
	for (const float dt : kDeltas)
	{
		const Rates bevy = CameraRun<BevyInput>::measure(dt);
		const Rates unreal = CameraRun<UnrealInput>::measure(dt);
		for (const RateField& field : kRateFields)
		{
			INFO("dt 1/" << std::lround(1.0 / static_cast<double>(dt)) << ", " << field.name << ": Bevy " << bevy.*field.field
				<< " Unreal " << unreal.*field.field);
			CHECK(withinShare(bevy.*field.field, unreal.*field.field, kRateTolerance));
		}
		bevyRates.push_back(bevy);
	}
	for (const RateField& field : kRateFields)
	{
		for (std::size_t index = 1u; index < bevyRates.size(); ++index)
		{
			INFO(field.name << ": dt 1/60 " << bevyRates.front().*field.field << ", dt 1/"
				<< std::lround(1.0 / static_cast<double>(kDeltas[index])) << " " << bevyRates[index].*field.field);
			CHECK(withinShare(bevyRates[index].*field.field, bevyRates.front().*field.field, kRateTolerance));
		}
	}
	const Rates& at60 = bevyRates.front();
	const double mouseDegPerPixel = static_cast<double>(0.07f) * static_cast<double>(dAttackCameraBehaviour::kMouseDegreesPerUnit);
	CHECK(withinShare(std::abs(at60.stickYawDegPerSec), dAttackCameraBehaviour::kStickYawDegPerSec, kRateTolerance));
	CHECK(withinShare(at60.stickPitchDegPerSec, -dAttackCameraBehaviour::kStickPitchDegPerSec, kRateTolerance));
	CHECK(withinShare(std::abs(at60.mouseYawDegPerSec), 600.0 * mouseDegPerPixel, kRateTolerance));
	CHECK(withinShare(at60.mousePitchDegPerSec, -300.0 * mouseDegPerPixel, kRateTolerance));
	CHECK(withinShare(at60.lookOffReturnSeconds,
		(static_cast<double>(dAttackCameraBehaviour::kStickPitchDegPerSec) * 0.25 - kWithinDeg) / dAttackCameraBehaviour::kReturnDegPerSec,
		kRateTolerance));
}

TEST_CASE("OgbCamera.RatesSurvey", "[.][ogb_rates]")
{
	const RoutingScope routing;
	for (const float dt : kDeltas)
	{
		const Rates bevy = CameraRun<BevyInput>::measure(dt);
		const Rates unreal = CameraRun<UnrealInput>::measure(dt);
		for (const RateField& field : kRateFields)
			std::printf("[OgbRates] dt=1/%ld %-42s bevy=%12.6f unreal=%12.6f ratio=%9.5f\n", std::lround(1.0 / static_cast<double>(dt)),
				field.name, bevy.*field.field, unreal.*field.field, bevy.*field.field / unreal.*field.field);
		std::printf("[OgbRates] dt=1/%ld steps bevy=%u unreal=%u\n", std::lround(1.0 / static_cast<double>(dt)), bevy.steps,
			unreal.steps);
		const double bevyBurst = CameraRun<BevyInput>::burstPullSeconds(dt);
		const double unrealBurst = CameraRun<UnrealInput>::burstPullSeconds(dt);
		std::printf("[OgbRates] dt=1/%ld %-42s bevy=%12.6f unreal=%12.6f ratio=%9.5f\n", std::lround(1.0 / static_cast<double>(dt)),
			"return to 60 deg under 10 px every 1/60 s, s", bevyBurst, unrealBurst, bevyBurst / unrealBurst);
	}
}
