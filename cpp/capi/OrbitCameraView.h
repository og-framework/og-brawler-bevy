#pragma once
// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCamera-rationale.md

#include "OGSimulation/SimulationFrame.h"
#include "glm/geometric.hpp"
#include "glm/gtc/quaternion.hpp"
#include "glm/mat3x3.hpp"
#include "glm/vec3.hpp"
#include <cmath>

namespace orbitCameraView
{
inline constexpr double kDegreesToRadians = 3.14159265358979323846 / 180.0;
inline constexpr double kUeCentimetresPerMetre = static_cast<double>(simFrame::kUeCentimetresPerUnit);

struct EyePose
{
	glm::vec3 eye{ 0.f };
	glm::quat rotation{ 1.f, 0.f, 0.f, 0.f };
	glm::vec3 forward{ simFrame::kForward };
};

inline glm::dvec3 simDirectionOfUe(const glm::dvec3& ue)
{
	return glm::dvec3(simFrame::kForward) * ue.x + glm::dvec3(simFrame::kRight) * ue.y + glm::dvec3(simFrame::kUp) * ue.z;
}

inline glm::vec3 ueDirectionOfSim(const glm::vec3& sim)
{
	return glm::vec3(glm::dot(sim, simFrame::kForward), glm::dot(sim, simFrame::kRight), glm::dot(sim, simFrame::kUp));
}

struct UeRotatorAxes
{
	glm::dvec3 x;
	glm::dvec3 y;
	glm::dvec3 z;
};

inline UeRotatorAxes ueRotatorAxes(double pitchDeg, double yawDeg)
{
	const double sp = std::sin(pitchDeg * kDegreesToRadians);
	const double cp = std::cos(pitchDeg * kDegreesToRadians);
	const double sy = std::sin(yawDeg * kDegreesToRadians);
	const double cy = std::cos(yawDeg * kDegreesToRadians);
	return UeRotatorAxes{ glm::dvec3(cp * cy, cp * sy, sp), glm::dvec3(-sy, cy, 0.0), glm::dvec3(-cy * sp, -sy * sp, cp) };
}

inline EyePose eyePose(float viewPitchDeg, float viewYawDeg, float boomLengthCm, const glm::vec3& pivot)
{
	const UeRotatorAxes axes = ueRotatorAxes(-static_cast<double>(viewPitchDeg), static_cast<double>(viewYawDeg));
	const glm::dvec3 forward = simDirectionOfUe(axes.x);
	const glm::dvec3 right = simDirectionOfUe(axes.y);
	const glm::dvec3 up = simDirectionOfUe(axes.z);
	const glm::dvec3 eye = glm::dvec3(pivot) - forward * (static_cast<double>(boomLengthCm) / kUeCentimetresPerMetre);
	const glm::dmat3 basis(right, up, -forward);
	EyePose pose;
	pose.eye = glm::vec3(eye);
	pose.rotation = glm::normalize(glm::quat(glm::quat_cast(basis)));
	pose.forward = glm::vec3(forward);
	return pose;
}
} // namespace orbitCameraView
