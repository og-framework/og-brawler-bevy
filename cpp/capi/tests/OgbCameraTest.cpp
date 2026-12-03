// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCamera-rationale.md

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <cstdio>
#include <mutex>
#include <string>
#include <vector>

#include "../OgbCamera.h"
#include "OGBrawler/Presentation/OrbitCameraView.h"
#include "OgbCapiTestKit.h"
#include "og_brawler.h"

namespace
{
using namespace ogbCapiTest;

constexpr double kPi = 3.14159265358979323846;

glm::dvec3 simOfUe(double x, double y, double z)
{
	return glm::dvec3(y, z, -x);
}

struct HandSpringArm
{
	glm::dvec3 eye;
	glm::dvec3 forward;
	glm::dvec3 right;
	glm::dvec3 up;
};

HandSpringArm handSpringArm(double viewPitchDeg, double viewYawDeg, double boomCm, const glm::dvec3& pivotSim)
{
	const double pitch = -viewPitchDeg * kPi / 180.0;
	const double yaw = viewYawDeg * kPi / 180.0;
	const glm::dvec3 forwardUe(std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), std::sin(pitch));
	const glm::dvec3 rightUe(-std::sin(yaw), std::cos(yaw), 0.0);
	const glm::dvec3 upUe = glm::cross(forwardUe, rightUe);
	const glm::dvec3 pivotUe(-pivotSim.z * 100.0, pivotSim.x * 100.0, pivotSim.y * 100.0);
	const glm::dvec3 eyeUe = pivotUe - forwardUe * boomCm;
	HandSpringArm arm;
	arm.eye = simOfUe(eyeUe.x, eyeUe.y, eyeUe.z) / 100.0;
	arm.forward = simOfUe(forwardUe.x, forwardUe.y, forwardUe.z);
	arm.right = simOfUe(rightUe.x, rightUe.y, rightUe.z);
	arm.up = simOfUe(upUe.x, upUe.y, upUe.z);
	return arm;
}

void checkNear(const glm::vec3& actual, const glm::dvec3& expected, double tolerance)
{
	INFO("actual (" << actual.x << ", " << actual.y << ", " << actual.z << ") expected (" << expected.x << ", " << expected.y << ", "
		<< expected.z << ")");
	CHECK(std::abs(static_cast<double>(actual.x) - expected.x) <= tolerance);
	CHECK(std::abs(static_cast<double>(actual.y) - expected.y) <= tolerance);
	CHECK(std::abs(static_cast<double>(actual.z) - expected.z) <= tolerance);
}

constexpr float kSlopeDeg = 20.f;
constexpr float kSpawnX = 20.f;
constexpr float kSpawnZ = 20.f;
constexpr float kDropMetres = 2.f;
constexpr float kRestAboveGround = 1.2f;
constexpr float kWalkMetres = 8.f;

float rampHeight(double x)
{
	const double rise = std::tan(static_cast<double>(kSlopeDeg) * kPi / 180.0) * x;
	return static_cast<float>(std::clamp(rise, -50.0, 70.0));
}

struct SlopeWalk
{
	std::uint32_t views = 0u;
	std::uint32_t collided = 0u;
	float minClearance = std::numeric_limits<float>::max();
	float minDesiredClearance = std::numeric_limits<float>::max();
	float walked = -1.f;
	float maxHorizontalFovDeg = 0.f;
	ogb_camera_view worst{};
	std::uint32_t worstViewIndex = 0u;
};

SlopeWalk walkUpTheSlopeTowardTheBoom(bool collisionTest)
{
	ogb_world_manifest manifest = terrainManifest(32u, -60.f, 80.f);
	const auto height = [&manifest](std::int64_t i, std::int64_t)
	{
		return rampHeight(manifest.lattice_origin_x + static_cast<double>(i) * manifest.spacing);
	};
	TerrainHost serverTerrain(manifest, height);
	TerrainHost clientTerrain(manifest, height);
	const float spawnY = rampHeight(kSpawnX) + kRestAboveGround + kDropMetres;
	ogb_peer_config serverConfig = authorityConfig();
	setSpawnPoints(serverConfig, { { kSpawnX, spawnY, kSpawnZ } });
	PeerThread server(serverConfig, manifest, serverTerrain);
	REQUIRE(server.waitStarted(10.0));

	ogb_camera_settings settings{};
	REQUIRE(ogb_camera_settings_init(&settings) == OGB_OK);
	settings.iso_pitch_deg = -10.f;
	settings.iso_yaw_deg = -90.f;
	settings.slope_yaw_deg_per_sec = 0.f;
	settings.collision_test = collisionTest ? 1u : 0u;

	ogb_scripted_input walk{};
	walk.struct_size = sizeof(ogb_scripted_input);
	walk.abi_version = OGB_ABI_VERSION;
	walk.move_stick[0] = 1.f;
	walk.move_direction_world[0] = 1.f;
	walk.aim_direction[0] = -1.f;

	std::mutex mutex;
	SlopeWalk result;
	std::atomic<bool> settingsSet{ false };
	std::atomic<bool> landed{ false };
	std::atomic<bool> done{ false };
	const auto onFrame = [&](ogb_peer* peer)
	{
		if (!settingsSet.load())
			settingsSet.store(ogb_peer_set_camera_settings(peer, &settings) == OGB_OK);
		ogb_peer_set_scripted_input(peer, 0u, &walk);
		ogb_camera_view view{};
		view.struct_size = sizeof(ogb_camera_view);
		view.abi_version = OGB_ABI_VERSION;
		if (ogb_peer_camera(peer, 0u, 16.f / 9.f, &view) != OGB_OK || view.mode != OGB_CAMERA_SOLO)
			return;
		if (!landed.load())
		{
			ogb_present present{};
			present.struct_size = sizeof(ogb_present);
			present.abi_version = OGB_ABI_VERSION;
			present.element_size = sizeof(ogb_pose_frame);
			if (ogb_peer_present(peer, &present) != OGB_OK)
				return;
			for (std::uint32_t index = 0u; index < present.pose_count; ++index)
			{
				const ogb_pose_frame& frame = present.poses[index];
				if (frame.sim_id == view.sim_id && (frame.flags & OGB_POSE_FRAME_SUPPORTED) != 0u
					&& frame.root[0] > kSpawnX - 1.f && std::abs(frame.root[2] - kSpawnZ) < 1.f)
					landed.store(true);
			}
			if (!landed.load())
				return;
		}
		const float clearance = view.eye[1] - rampHeight(view.eye[0]);
		const float desiredClearance = view.desired_eye[1] - rampHeight(view.desired_eye[0]);
		const std::lock_guard<std::mutex> lock(mutex);
		++result.views;
		result.collided += (view.flags & OGB_CAMERA_COLLIDED) != 0u ? 1u : 0u;
		if (clearance < result.minClearance)
		{
			result.worst = view;
			result.worstViewIndex = result.views;
		}
		result.minClearance = std::min(result.minClearance, clearance);
		result.minDesiredClearance = std::min(result.minDesiredClearance, desiredClearance);
		result.walked = std::max(result.walked, view.pivot[0] - kSpawnX);
		result.maxHorizontalFovDeg = std::max(result.maxHorizontalFovDeg, view.horizontal_fov_deg);
		if (result.walked >= kWalkMetres)
			done.store(true);
	};
	ogb_peer_config clientConfigured = clientConfig(server.boundPort());
	setSpawnPoints(clientConfigured, { { kSpawnX, spawnY, kSpawnZ } });
	PeerThread client(clientConfigured, manifest, clientTerrain, onFrame);
	REQUIRE(client.waitStarted(15.0));
	CHECK(waitUntil([&] { return done.load(); }, 30.0));
	client.join();
	server.join();
	CHECK(settingsSet.load());
	const std::lock_guard<std::mutex> lock(mutex);
	return result;
}
} // namespace

std::string describeWorst(const SlopeWalk& walk)
{
	const ogb_camera_view& view = walk.worst;
	char text[512] = {};
	std::snprintf(text, sizeof(text),
		"worst view %u: flags %u pitch %.3f yaw %.3f boom %.3f pivot (%.3f, %.3f, %.3f) ground %.3f eye (%.3f, %.3f, %.3f) desired "
		"(%.3f, %.3f, %.3f)",
		walk.worstViewIndex, view.flags, view.view_pitch_deg, view.view_yaw_deg, view.boom_length_metres, view.pivot[0], view.pivot[1],
		view.pivot[2], rampHeight(view.pivot[0]), view.eye[0], view.eye[1], view.eye[2], view.desired_eye[0], view.desired_eye[1],
		view.desired_eye[2]);
	return text;
}

TEST_CASE("OgbCamera.TheEyeIsUnrealsSpringArmEndAtFourCorners", "[ogb]")
{
	const glm::vec3 pivot(3.5f, 7.25f, -11.f);
	const struct
	{
		float pitchDeg;
		float yawDeg;
		float boomCm;
	} corners[] = { { 10.f, 0.f, 2500.f }, { 80.f, 90.f, 550.f }, { 45.f, -135.f, 1200.f }, { 60.f, 200.f, 2500.f } };
	for (const auto& corner : corners)
	{
		INFO("pitch " << corner.pitchDeg << " yaw " << corner.yawDeg);
		const orbitCameraView::EyePose pose = orbitCameraView::eyePose(corner.pitchDeg, corner.yawDeg, corner.boomCm, pivot);
		const HandSpringArm arm = handSpringArm(corner.pitchDeg, corner.yawDeg, corner.boomCm, glm::dvec3(pivot));
		checkNear(pose.eye, arm.eye, 1.e-4);
		checkNear(pose.forward, arm.forward, 1.e-6);
		checkNear(pose.rotation * glm::vec3(0.f, 0.f, -1.f), arm.forward, 1.e-5);
		checkNear(pose.rotation * glm::vec3(1.f, 0.f, 0.f), arm.right, 1.e-5);
		checkNear(pose.rotation * glm::vec3(0.f, 1.f, 0.f), arm.up, 1.e-5);
		CHECK(std::abs(glm::length(pose.eye - pivot) * 100.f - corner.boomCm) <= 0.05f);
		CHECK(arm.up.y > 0.0);
	}
}

TEST_CASE("OgbCamera.TheDirectorSeedsAtTheIsoRotationAndGivesTheVerticalFovOfUnrealsHorizontalOne", "[ogb]")
{
	ogbCamera::Camera camera;
	const ogbCamera::Settings settings;
	ogbCamera::LocalBrawler brawler;
	brawler.simId = 7u;
	brawler.root = glm::vec3(2.f, 1.f, -3.f);
	const float aspect = 16.f / 9.f;
	std::uint32_t sweeps = 0u;
	const auto noHit = [&sweeps](const glm::vec3&, const glm::vec3&)
	{
		++sweeps;
		return std::optional<float>();
	};
	CHECK_FALSE(camera.step(settings, 1.f / 60.f, aspect, {}, noHit).has_value());
	const std::optional<ogbCamera::View> view = camera.step(settings, 1.f / 60.f, aspect, { brawler }, noHit);
	REQUIRE(view.has_value());
	CHECK(view->mode == ogbCamera::CameraView::Solo);
	CHECK(view->simId == 7u);
	CHECK(std::abs(view->viewPitchDeg - 60.f) <= 1.e-4f);
	CHECK(std::abs(view->viewYawDeg) <= 1.e-4f);
	CHECK(std::abs(view->boomLengthMetres - 25.f) <= 1.e-5f);
	CHECK(std::abs(glm::length(view->eye - brawler.root) - 25.f) <= 1.e-3f);
	const float expectedHorizontal = dAttackCameraBehaviour::horizontalFovDeg(
		dAttackCameraBehaviour::fovAtPitch(60.f, 60.f, settings.director.orbit), settings.director.orbit.fovAxis, aspect);
	CHECK(std::abs(view->horizontalFovDeg - expectedHorizontal) <= 1.e-4f);
	CHECK(std::abs(view->horizontalFovDeg - 65.810f) <= 1.e-3f);
	const double halfVertical = static_cast<double>(view->verticalFovRadians) * 0.5;
	const double horizontalDeg = 2.0 * std::atan(std::tan(halfVertical) * static_cast<double>(aspect)) * 180.0 / kPi;
	CHECK(std::abs(horizontalDeg - static_cast<double>(expectedHorizontal)) <= 0.01);
	CHECK_FALSE(view->collided);
	CHECK_FALSE(view->blending);
	CHECK_FALSE(view->reseeded);
	CHECK(sweeps == 1u);
}

TEST_CASE("OgbCamera.TheSweepShortensASettledSoloArmAndNeverTouchesTheSharedCamera", "[ogb]")
{
	ogbCamera::Camera camera;
	const ogbCamera::Settings settings;
	ogbCamera::LocalBrawler first;
	first.simId = 3u;
	first.root = glm::vec3(0.f, 1.f, 0.f);
	ogbCamera::LocalBrawler second = first;
	second.simId = 4u;
	second.root = glm::vec3(6.f, 1.f, 2.f);
	std::uint32_t sweeps = 0u;
	const auto halfway = [&sweeps](const glm::vec3&, const glm::vec3&)
	{
		++sweeps;
		return std::optional<float>(0.5f);
	};
	const std::optional<ogbCamera::View> solo = camera.step(settings, 1.f / 60.f, 16.f / 9.f, { first }, halfway);
	REQUIRE(solo.has_value());
	CHECK(solo->collided);
	CHECK(std::abs(solo->boomLengthMetres - 12.5f) <= 1.e-4f);
	CHECK(std::abs(glm::length(solo->eye - first.root) - 12.5f) <= 1.e-3f);
	CHECK(std::abs(glm::length(solo->desiredEye - first.root) - 25.f) <= 1.e-3f);
	CHECK(sweeps == 1u);
	for (int frame = 0; frame < 40; ++frame)
	{
		const std::optional<ogbCamera::View> shared = camera.step(settings, 1.f / 60.f, 16.f / 9.f, { first, second }, halfway);
		REQUIRE(shared.has_value());
		CHECK(shared->mode == ogbCamera::CameraView::Shared);
		CHECK(shared->simId == 0u);
		CHECK_FALSE(shared->collided);
		CHECK(shared->eye == shared->desiredEye);
	}
	CHECK(sweeps == 1u);
	const std::optional<ogbCamera::View> back = camera.step(settings, 1.f / 60.f, 16.f / 9.f, { first }, halfway);
	REQUIRE(back.has_value());
	CHECK(back->mode == ogbCamera::CameraView::Solo);
	CHECK(back->reseeded);
	CHECK(back->blending);
	CHECK_FALSE(back->collided);
	CHECK(sweeps == 1u);
}

TEST_CASE("OgbCamera.WalkingUpASlopeWithTheBoomBehindTheBrawlerTheEyeNeverEndsInsideTheTerrain", "[ogb]")
{
	const SlopeWalk walk = walkUpTheSlopeTowardTheBoom(true);
	INFO(walk.views << " views, " << walk.collided << " collided, walked " << walk.walked << " m, min clearance " << walk.minClearance
		<< " m, min unswept clearance " << walk.minDesiredClearance << " m; " << describeWorst(walk));
	CHECK(walk.views >= 60u);
	CHECK(walk.walked >= kWalkMetres);
	CHECK(walk.collided > 0u);
	CHECK(walk.minDesiredClearance < -1.f);
	CHECK(walk.minClearance > 0.f);
}

TEST_CASE("OgbCamera.WithTheSweepOffTheSameWalkPutsTheEyeUnderTheSlope", "[ogb]")
{
	const SlopeWalk walk = walkUpTheSlopeTowardTheBoom(false);
	INFO(walk.views << " views, walked " << walk.walked << " m, min clearance " << walk.minClearance << " m; " << describeWorst(walk));
	CHECK(walk.views >= 60u);
	CHECK(walk.walked >= kWalkMetres);
	CHECK(walk.collided == 0u);
	CHECK(walk.minClearance < -1.f);
}
