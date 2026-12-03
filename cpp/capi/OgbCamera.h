#pragma once
// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCamera-rationale.md · docs/OgbCamera-guards.md

#include "OGBrawler/BrawlerControlsHud.h"
#include "OGBrawler/DAttackCamera.h"
#include "OGBrawler/Presentation/BrawlerCameraDirector.h"
#include "OGBrawler/Presentation/OrbitCameraView.h"
#include "glm/geometric.hpp"
#include "glm/gtc/quaternion.hpp"
#include "glm/vec3.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

namespace ogbCamera
{
inline constexpr float kSpringArmProbeRadiusMetres = 0.12f;
inline constexpr float kDegreesToRadians = 3.1415926535897932f / 180.f;
inline constexpr double kRadiansToDegrees = 180.0 / 3.14159265358979323846;

using Director = brawlerCameraDirector::Director<brawlerCameraDirector::GlmCameraMath>;
using brawlerControlsHud::CameraView;

struct Settings
{
	brawlerCameraDirector::Settings director;
	float probeRadiusMetres = kSpringArmProbeRadiusMetres;
	bool collisionTest = true;
};

struct LocalBrawler
{
	uint32_t simId = 0u;
	glm::vec3 root{ 0.f };
	glm::vec3 guardUp{ simFrame::kUp };
	bool supported = false;
	brawlerCameraDirector::SoloLookControls controls;
};

struct View
{
	CameraView mode = CameraView::Solo;
	uint32_t simId = 0u;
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
	bool blending = false;
	bool reseeded = false;
};

inline brawlerCameraDirector::FrameInput frameInputOf(float deltaSeconds, float aspect, const std::vector<LocalBrawler>& brawlers)
{
	brawlerCameraDirector::FrameInput frame;
	frame.deltaSeconds = deltaSeconds;
	frame.aspect = aspect;
	frame.brawlers.reserve(brawlers.size());
	for (const LocalBrawler& brawler : brawlers)
	{
		frame.brawlers.push_back(brawlerCameraDirector::LocalBrawler{ brawler.simId, brawler.root, brawler.root, brawler.controls,
			brawlerCameraDirector::SoloGround{ orbitCameraView::ueDirectionOfSim(brawler.guardUp), brawler.supported } });
	}
	return frame;
}

class Camera
{
public:
	explicit Camera(const Settings& settings = Settings{}) : m_director(settings.director) {}

	template <typename SweepF>
	std::optional<View> step(const Settings& settings, float deltaSeconds, float aspect, const std::vector<LocalBrawler>& brawlers,
		SweepF&& sweep)
	{
		const std::optional<brawlerCameraDirector::View> directed = m_director.step(frameInputOf(deltaSeconds, aspect, brawlers));
		if (!directed.has_value())
			return std::nullopt;
		View view;
		view.mode = directed->mode;
		view.eye = directed->eye;
		view.desiredEye = directed->eye;
		view.rotation = directed->rotation;
		view.forward = glm::normalize(directed->rotation * glm::vec3(0.f, 0.f, -1.f));
		view.horizontalFovDeg = directed->horizontalFovDeg;
		view.verticalFovRadians = directed->verticalFovDeg * kDegreesToRadians;
		view.boomLengthMetres = directed->boomLengthMetres;
		view.blending = directed->blending;
		view.reseeded = directed->reseeded;
		const glm::vec3 forwardUe = orbitCameraView::ueDirectionOfSim(view.forward);
		view.viewPitchDeg = static_cast<float>(-std::asin(std::clamp(static_cast<double>(forwardUe.z), -1.0, 1.0)) * kRadiansToDegrees);
		view.viewYawDeg = static_cast<float>(std::atan2(static_cast<double>(forwardUe.y), static_cast<double>(forwardUe.x)) * kRadiansToDegrees);
		if (view.mode != CameraView::Solo || brawlers.empty())
			return view;
		view.simId = brawlers.front().simId;
		view.pivot = brawlers.front().root;
		// ⛔G-01  docs/OgbCamera-guards.md
		if (settings.collisionTest && !view.blending && view.boomLengthMetres != 0.f)
		{
			const glm::vec3 delta = view.desiredEye - view.pivot;
			const std::optional<float> fraction = sweep(view.pivot, delta);
			if (fraction.has_value())
			{
				view.eye = view.pivot + delta * *fraction;
				view.boomLengthMetres *= *fraction;
				view.collided = true;
			}
		}
		return view;
	}

private:
	Director m_director;
};
} // namespace ogbCamera
