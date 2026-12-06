#pragma once
// SPDX-License-Identifier: BUSL-1.1
// docs/OgbControls-rationale.md · docs/OgbControls-guards.md

#include "og_brawler.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <optional>

#include "OGBrawler/DAttackMachineSimulationRuntimeTweakables.h"
#include "OGBrawler/InputMapping/BrawlerInputCollection.h"
#include "OGBrawler/InputMapping/ControlModeTexts.h"
#include "OGBrawler/InputMapping/GameInputMapping.h"
#include "OGBrawler/Presentation/BrawlerCameraDirector.h"
#include "OGBrawler/SimulatableBrawlerTypes.h"
#include "OGSimulation/Network/LocalInputCache.h"
#include "glm/vec2.hpp"
#include "glm/vec3.hpp"

namespace ogbControls
{
inline constexpr uint32_t kKnownFlags = OGB_CONTROLS_BOUND | OGB_CONTROLS_PRIMARY | OGB_CONTROLS_CURSOR | OGB_CONTROLS_DPAD_HELD
	| OGB_CONTROLS_LEFT_ATTACK | OGB_CONTROLS_RIGHT_ATTACK | OGB_CONTROLS_HOLD_GUARD | OGB_CONTROLS_TOGGLE_BLOCK_LOOK;

static_assert(OGB_SCHEME_CAMERA_RELATIVE == static_cast<uint32_t>(dAttackMachineSimulation::MovementScheme::CameraRelative) + 1u
		&& OGB_SCHEME_AIM_RELATIVE == static_cast<uint32_t>(dAttackMachineSimulation::MovementScheme::AimRelative) + 1u
		&& OGB_SCHEME_MOVE_RELATIVE_AIM == static_cast<uint32_t>(dAttackMachineSimulation::MovementScheme::MoveRelativeAim) + 1u
		&& OGB_SCHEME_AIM_RELATIVE_SWAPPED == static_cast<uint32_t>(dAttackMachineSimulation::MovementScheme::AimRelativeSwapped) + 1u,
	"OGB_SCHEME_* is og-brawler's MovementScheme + 1; OGB_SCHEME_KEEP (0) leaves the scheme as it is");

using PlayerInput = simulatableBrawler::PlayerInput;

struct StepRecord
{
	uint32_t    steps = 0u;
	PlayerInput last = simulatableBrawler::getZeroPlayerInput();
};

struct CursorRay
{
	glm::dvec3 origin{ 0.0 };
	glm::dvec3 direction{ 0.0 };
};

inline bool finite2(const float (&values)[2])
{
	return std::isfinite(values[0]) && std::isfinite(values[1]);
}

inline bool finite3(const float (&values)[3])
{
	return std::isfinite(values[0]) && std::isfinite(values[1]) && std::isfinite(values[2]);
}

inline bool valid(const ogb_controls& controls)
{
	return (controls.flags & ~kKnownFlags) == 0u && controls.scheme <= OGB_SCHEME_AIM_RELATIVE_SWAPPED
		&& finite2(controls.move_keys) && finite2(controls.left_stick) && finite2(controls.right_stick) && finite2(controls.look)
		&& finite2(controls.cursor_position) && finite3(controls.cursor_ray_origin) && finite3(controls.cursor_ray_direction);
}

inline const dInput::ActionDescriptor* schemeActionOf(uint32_t scheme)
{
	switch (scheme)
	{
	case OGB_SCHEME_CAMERA_RELATIVE:
		return &dInput::gameMapping::SetSchemeCameraRelative;
	case OGB_SCHEME_AIM_RELATIVE:
		return &dInput::gameMapping::SetSchemeAimRelative;
	case OGB_SCHEME_MOVE_RELATIVE_AIM:
		return &dInput::gameMapping::SetSchemeMoveRelativeAim;
	case OGB_SCHEME_AIM_RELATIVE_SWAPPED:
		return &dInput::gameMapping::SetSchemeAimRelativeSwapped;
	default:
		return nullptr;
	}
}

inline void setMovementSchemeFromTable(uint32_t scheme)
{
	const dInput::ActionDescriptor* const action = schemeActionOf(scheme);
	if (action == nullptr)
		return;
	const dInput::controlModeTexts::ControlModeEntry* const entry = dInput::controlModeTexts::findControlModeEntry(action);
	OG_CHECK(entry != nullptr && entry->kind == dInput::controlModeTexts::ControlModeKind::MovementScheme,
		"ogbControls::setMovementSchemeFromTable: og-brawler's control-mode table names every SetScheme action as a movement "
		"scheme, as Unreal's setMovementSchemeFromTable ensures");
	dAttackMachineSimulation::g_movementScheme = entry->scheme;
}

// ⛔G-01  docs/OgbControls-guards.md
inline glm::vec2 flippedYOf(const float (&stick)[2])
{
	return glm::vec2(stick[0], stick[1] * -1.f);
}

// ⛔G-04  docs/OgbControls-guards.md
inline glm::vec2 viewportRightStickOf(const float (&stick)[2])
{
	return glm::vec2(stick[0], 0.f - stick[1]);
}

inline glm::vec2 asArrivesOf(const float (&stick)[2])
{
	return glm::vec2(stick[0], stick[1]);
}

// ⛔G-03  docs/OgbControls-guards.md
inline bool actuatedOrChanged(const glm::vec2& value, const glm::vec2& last)
{
	return value != glm::vec2(0.f, 0.f) || value != last;
}

inline constexpr float kUnrealMouse2DSensitivity = 0.07f;

constexpr float unrealLookUnitOf(float pixels)
{
	return static_cast<float>(static_cast<double>(pixels) * static_cast<double>(kUnrealMouse2DSensitivity));
}

static_assert(unrealLookUnitOf(100.f) == 7.f,
	"A look unit is Unreal's Mouse2D AxisConfig sensitivity (0.07, applied by Enhanced Input as a Scalar on mouse keys) "
	"times the mouse motion in pixels; without it the mouse orbits the camera 14.3 times as fast as Unreal (task 91)");

inline glm::vec2 lookUnitsOf(const float (&look)[2])
{
	return glm::vec2(-unrealLookUnitOf(look[0]), unrealLookUnitOf(look[1]));
}

class LocalControls
{
public:
	LocalControls() = default;
	LocalControls(const LocalControls&) = delete;
	LocalControls& operator=(const LocalControls&) = delete;

	void apply(const ogb_controls& controls)
	{
		const bool primary = (controls.flags & OGB_CONTROLS_PRIMARY) != 0u;
		const bool cursor = (controls.flags & OGB_CONTROLS_CURSOR) != 0u;
		m_collection.setBound((controls.flags & OGB_CONTROLS_BOUND) != 0u);
		const glm::vec2 moveKeys = asArrivesOf(controls.move_keys);
		const glm::vec2 leftStick = asArrivesOf(controls.left_stick);
		const glm::vec2 rightStick = asArrivesOf(controls.right_stick);
		if (actuatedOrChanged(moveKeys, m_lastMoveKeys))
			m_collection.noteMoveKeys(flippedYOf(controls.move_keys), (controls.flags & OGB_CONTROLS_DPAD_HELD) != 0u);
		if (actuatedOrChanged(leftStick, m_lastLeftStick))
			m_collection.noteLeftStick(flippedYOf(controls.left_stick), brawlerInputCollection::loadRoutingSettings());
		if (actuatedOrChanged(rightStick, m_lastRightStick))
			m_collection.noteRightStick(viewportRightStickOf(controls.right_stick), brawlerInputCollection::loadRoutingSettings());
		m_lastMoveKeys = moveKeys;
		m_lastLeftStick = leftStick;
		m_lastRightStick = rightStick;
		m_look += lookUnitsOf(controls.look);
		if ((controls.flags & OGB_CONTROLS_TOGGLE_BLOCK_LOOK) != 0u)
			m_collection.toggleBlockLook();
		m_collection.setHoldGuard((controls.flags & OGB_CONTROLS_HOLD_GUARD) != 0u);
		m_collection.setLeftAttack((controls.flags & OGB_CONTROLS_LEFT_ATTACK) != 0u);
		m_collection.setRightAttack((controls.flags & OGB_CONTROLS_RIGHT_ATTACK) != 0u);
		setMovementSchemeFromTable(controls.scheme);
		m_cursor = primary && cursor ? std::optional<glm::vec2>(glm::vec2(controls.cursor_position[0], controls.cursor_position[1]))
		                             : std::nullopt;
		m_ray = cursor ? std::optional<CursorRay>(CursorRay{
			glm::dvec3(controls.cursor_ray_origin[0], controls.cursor_ray_origin[1], controls.cursor_ray_origin[2]),
			glm::dvec3(controls.cursor_ray_direction[0], controls.cursor_ray_direction[1], controls.cursor_ray_direction[2]) })
		               : std::nullopt;
		m_driven.store(true, std::memory_order_release);
	}

	template <typename MouseAimF>
	void stage(const std::optional<glm::vec3>& camForward, MouseAimF&& mouseAimOf, double sampledSeconds)
	{
		// ⛔G-02  docs/OgbControls-guards.md
		if (camForward.has_value())
			m_collection.setCamForward(*camForward);
		if (m_collection.liveSample().blockLook)
		{
			m_collection.setMouseAim(glm::vec3(0.f, 0.f, 0.f));
		}
		else
		{
			if (m_cursor.has_value())
				m_collection.noteCursor(*m_cursor);
			m_collection.setMouseAim(mouseAimOf(m_ray));
		}
		m_collection.stageSample(sampledSeconds, brawlerInputCollection::loadRoutingSettings());
	}

	void publish() { m_collection.publishSample(); }

	PlayerInput stepInput(uint32_t tick, const LocalInputCache<PlayerInput>& localInputCache)
	{
		const PlayerInput input = brawlerInputCollection::buildPlayerInput(m_collection.acquireLatestSample(), tick,
			localInputCache, brawlerInputCollection::loadRoutingSettings());
		const std::lock_guard<std::mutex> lock(m_stepRecordMutex);
		++m_stepRecord.steps;
		m_stepRecord.last = input;
		return input;
	}

	StepRecord stepRecord() const
	{
		const std::lock_guard<std::mutex> lock(m_stepRecordMutex);
		return m_stepRecord;
	}

	PlayerInput visualizationInput() const
	{
		return brawlerInputCollection::buildLatestVisualizationInput(m_collection.liveSample(),
			brawlerInputCollection::loadRoutingSettings());
	}

	bool driven() const { return m_driven.load(std::memory_order_acquire); }

	bool hasInputComponent() const { return m_collection.liveSample().hasInputComponent; }

	glm::vec3 buildAimDirection() const
	{
		return brawlerInputCollection::SampleReads{ m_collection.liveSample(), brawlerInputCollection::loadRoutingSettings() }
			.buildAimDirection();
	}

	brawlerCameraDirector::SoloLookControls takeSoloLookControls()
	{
		const glm::vec2 look = m_look;
		m_look = glm::vec2(0.f, 0.f);
		return brawlerCameraDirector::SoloLookControls{ m_collection.liveSample().blockLook, look,
			brawlerInputCollection::SampleReads{ m_collection.liveSample(), brawlerInputCollection::loadRoutingSettings() }
				.getAimStick() };
	}

	const brawlerInputCollection::BrawlerInputSample& liveSample() const { return m_collection.liveSample(); }

private:
	brawlerInputCollection::BrawlerInputCollection m_collection;
	glm::vec2 m_look{ 0.f, 0.f };
	glm::vec2 m_lastMoveKeys{ 0.f, 0.f };
	glm::vec2 m_lastLeftStick{ 0.f, 0.f };
	glm::vec2 m_lastRightStick{ 0.f, 0.f };
	std::optional<glm::vec2> m_cursor;
	std::optional<CursorRay> m_ray;
	std::atomic<bool> m_driven{ false };
	mutable std::mutex m_stepRecordMutex;
	StepRecord m_stepRecord;
};

inline glm::vec3 mouseAimOnPresentedGround(const std::optional<CursorRay>& ray, const std::optional<glm::vec3>& planePoint,
	const std::optional<glm::vec3>& groundUp)
{
	if (!planePoint.has_value())
		return glm::vec3(0.f, 0.f, 0.f);
	const CursorRay found = ray.value_or(CursorRay{});
	return brawlerInputCollection::mouseAimFromCursorRay<brawlerInputCollection::SimAimFrame>(ray.has_value(), found.origin,
		found.direction, glm::dvec3(*planePoint), groundUp);
}

LocalControls* localControlsOf(ogb_peer* peer, uint32_t localIndex);
} // namespace ogbControls
