#pragma once
// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCamera-rationale.md

#include "OGBrawler/DAttackCamera.h"
#include "OGBrawler/Presentation/BrawlerCameraDirector.h"
#include "OGBrawler/Presentation/OrbitCameraView.h"
#include "glm/gtc/quaternion.hpp"
#include "glm/vec2.hpp"
#include "glm/vec3.hpp"
#include <optional>

namespace ogbCamera
{
inline constexpr float kSpringArmProbeRadiusMetres = 0.12f;
inline constexpr float kIsoPitchDeg = -60.f;
inline constexpr float kIsoYawDeg = 0.f;
inline constexpr float kDegreesToRadians = 3.1415926535897932f / 180.f;

struct Settings
{
	dAttackCameraBehaviour::OrbitCameraSettings orbit;
	float isoPitchDeg = kIsoPitchDeg;
	float isoYawDeg = kIsoYawDeg;
	bool invertMouseX = false;
	float probeRadiusMetres = kSpringArmProbeRadiusMetres;
	bool collisionTest = true;
};

struct Input
{
	glm::vec3 pivot{ 0.f };
	glm::vec3 guardUp{ simFrame::kUp };
	bool supported = false;
	float deltaSeconds = 0.f;
	float aspect = 1.f;
	bool blockLook = false;
	glm::vec2 lookUnits{ 0.f };
	glm::vec2 aimStick{ 0.f };
};

struct View
{
	glm::vec3 pivot{ 0.f };
	glm::vec3 desiredEye{ 0.f };
	glm::vec3 eye{ 0.f };
	glm::quat rotation{ 1.f, 0.f, 0.f, 0.f };
	glm::vec3 forward{ simFrame::kForward };
	float verticalFovRadians = 0.f;
	float horizontalFovDeg = 0.f;
	float boomLengthMetres = 0.f;
	float viewPitchDeg = 0.f;
	float viewYawDeg = 0.f;
	bool collided = false;
};

class Rig
{
public:
	bool seeded() const { return m_seeded; }
	void reset() { m_seeded = false; }
	const dAttackCameraBehaviour::OrbitCameraState& state() const { return m_state; }

	template <typename SweepF>
	View step(const Settings& settings, const Input& input, SweepF&& sweep)
	{
		if (!m_seeded)
		{
			m_state = dAttackCameraBehaviour::seedFromUERotation(settings.isoPitchDeg, settings.isoYawDeg, settings.orbit);
			m_seeded = true;
		}
		const dAttackCameraBehaviour::OrbitCameraInput orbitInput = brawlerCameraDirector::soloCameraInput(
			brawlerCameraDirector::SoloLookControls{ input.blockLook, input.lookUnits, input.aimStick },
			brawlerCameraDirector::SoloGround{ orbitCameraView::ueDirectionOfSim(input.guardUp), input.supported },
			settings.isoPitchDeg, settings.isoYawDeg, settings.invertMouseX, settings.orbit);
		const float targetPitchDeg = orbitInput.targetPitchDeg;
		m_state = dAttackCameraBehaviour::integrate(input.deltaSeconds, orbitInput, settings.orbit, m_state);

		const dAttackCameraBehaviour::WorldView worldView = dAttackCameraBehaviour::worldView(m_state, settings.orbit);
		const float boomCm = dAttackCameraBehaviour::boomLength(m_state.pitchDeg, targetPitchDeg, settings.orbit);
		const float horizontalDeg = dAttackCameraBehaviour::horizontalFovDeg(
			dAttackCameraBehaviour::fovAtPitch(m_state.pitchDeg, targetPitchDeg, settings.orbit), settings.orbit.fovAxis, input.aspect);
		const orbitCameraView::EyePose pose = orbitCameraView::eyePose(worldView.pitchDeg, worldView.yawDeg, boomCm, input.pivot);

		View view;
		view.pivot = input.pivot;
		view.desiredEye = pose.eye;
		view.eye = pose.eye;
		view.rotation = pose.rotation;
		view.forward = pose.forward;
		view.horizontalFovDeg = horizontalDeg;
		view.verticalFovRadians = dAttackCameraBehaviour::verticalFovDeg(horizontalDeg, input.aspect) * kDegreesToRadians;
		view.boomLengthMetres = static_cast<float>(static_cast<double>(boomCm) / orbitCameraView::kUeCentimetresPerMetre);
		view.viewPitchDeg = worldView.pitchDeg;
		view.viewYawDeg = worldView.yawDeg;
		if (settings.collisionTest && boomCm != 0.f)
		{
			const glm::vec3 delta = pose.eye - input.pivot;
			const std::optional<float> fraction = sweep(input.pivot, delta);
			if (fraction.has_value())
			{
				view.eye = input.pivot + delta * *fraction;
				view.collided = true;
			}
		}
		return view;
	}

private:
	dAttackCameraBehaviour::OrbitCameraState m_state;
	bool m_seeded = false;
};
} // namespace ogbCamera
