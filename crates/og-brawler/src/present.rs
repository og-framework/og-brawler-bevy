// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCrates-rationale.md · docs/OgbCrates-guards.md

use core::mem::size_of;
use core::slice;

use og_brawler_sys as sys;

use crate::error::{Error, Result, check};
use crate::ready;

/// One presented brawler: og-brawler's `BrawlerPoseFrame`, positions relative to the anchor.
#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub struct PoseFrame {
    /// The brawler's sim id.
    pub sim_id: u32,
    /// The brawler's tint, an index into `Palette::tints`.
    pub tint_index: i32,
    /// Whether one of this peer's local players drives the brawler.
    pub local: bool,
    /// Whether the brawler stands on supporting ground.
    pub supported: bool,
    /// Whether the brawler is frozen.
    pub frozen: bool,
    /// og-brawler's attack machine state.
    pub machine_state: u32,
    /// The active attack sequence id.
    pub active_attack_sequence: u32,
    /// The presented root, simulation frame, metres relative to the anchor.
    pub root: [f32; 3],
    /// The body's facing as a quaternion, (x, y, z, w).
    pub facing: [f32; 4],
    /// The guard's up direction, simulation frame.
    pub guard_up: [f32; 3],
}

impl PoseFrame {
    pub(crate) fn from_raw(raw: &sys::ogb_pose_frame) -> PoseFrame {
        PoseFrame {
            sim_id: raw.sim_id,
            tint_index: raw.tint_index,
            local: raw.flags & sys::OGB_POSE_FRAME_LOCAL != 0,
            supported: raw.flags & sys::OGB_POSE_FRAME_SUPPORTED != 0,
            frozen: raw.flags & sys::OGB_POSE_FRAME_FROZEN != 0,
            machine_state: raw.machine_state,
            active_attack_sequence: raw.active_attack_sequence,
            root: raw.root,
            facing: raw.facing,
            guard_up: raw.guard_up,
        }
    }
}

/// og-brawler's brawler body mesh, built once per process; every slice lives as long as the process.
#[derive(Debug, Clone, Copy)]
pub struct HumanoidModel {
    /// Vertex positions, model space, metres.
    pub positions: &'static [[f32; 3]],
    /// Vertex normals.
    pub normals: &'static [[f32; 3]],
    /// Vertex texture coordinates.
    pub uvs: &'static [[f32; 2]],
    /// Vertex tangents, w the bitangent sign.
    pub tangents: &'static [[f32; 4]],
    /// Triangle list indices, counter-clockwise seen from outside.
    pub indices: &'static [u32],
    /// The model origin's offset from the brawler's root, simulation frame.
    pub root_to_model_offset: [f32; 3],
}

/// og-brawler's brawler body mesh.
pub fn humanoid_model() -> Result<HumanoidModel> {
    ready()?;
    let mut raw = sys::ogb_humanoid_model_data {
        struct_size: size_of::<sys::ogb_humanoid_model_data>() as u32,
        abi_version: sys::OGB_ABI_VERSION,
        ..Default::default()
    };
    check(unsafe { sys::ogb_humanoid_model(&mut raw) })?;
    let vertices = raw.vertex_count as usize;
    let indices = raw.index_count as usize;
    if raw.positions.is_null()
        || raw.normals.is_null()
        || raw.uvs.is_null()
        || raw.tangents.is_null()
        || raw.indices.is_null()
    {
        return Err(Error::InvalidArgument);
    }
    // ⛔G-02  docs/OgbCrates-guards.md
    unsafe {
        Ok(HumanoidModel {
            positions: slice::from_raw_parts(raw.positions.cast::<[f32; 3]>(), vertices),
            normals: slice::from_raw_parts(raw.normals.cast::<[f32; 3]>(), vertices),
            uvs: slice::from_raw_parts(raw.uvs.cast::<[f32; 2]>(), vertices),
            tangents: slice::from_raw_parts(raw.tangents.cast::<[f32; 4]>(), vertices),
            indices: slice::from_raw_parts(raw.indices, indices),
            root_to_model_offset: raw.root_to_model_offset,
        })
    }
}

/// og-brawler's colours: the brawler tints and the visualization colours.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Palette {
    /// The brawler tints, linear RGBA.
    pub tints: [[f32; 4]; sys::OGB_PALETTE_TINT_COUNT as usize],
    /// The visualization colours, sRGB RGBA bytes.
    pub viz_colors: [[u8; 4]; sys::OGB_PALETTE_VIZ_COLOR_COUNT as usize],
}

/// og-brawler's palette.
pub fn palette() -> Result<Palette> {
    ready()?;
    let mut raw = sys::ogb_palette_data {
        struct_size: size_of::<sys::ogb_palette_data>() as u32,
        abi_version: sys::OGB_ABI_VERSION,
        ..Default::default()
    };
    check(unsafe { sys::ogb_palette(&mut raw) })?;
    Ok(Palette {
        tints: raw.tints,
        viz_colors: raw.viz_colors,
    })
}

/// The orbit camera's settings: Unreal's `og.cam` console variables, its iso rotation and its spring arm probe.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct CameraSettings {
    /// The iso rotation's pitch, Unreal degrees.
    pub iso_pitch_deg: f32,
    /// The iso rotation's yaw, Unreal degrees.
    pub iso_yaw_deg: f32,
    /// `og.cam.mouseDegreesPerUnit`.
    pub mouse_degrees_per_unit: f32,
    /// `og.cam.stickDeadzone`.
    pub stick_deadzone: f32,
    /// `og.cam.stickExponent`.
    pub stick_exponent: f32,
    /// `og.cam.stickYawDegPerSec`.
    pub stick_yaw_deg_per_sec: f32,
    /// `og.cam.stickPitchDegPerSec`.
    pub stick_pitch_deg_per_sec: f32,
    /// `og.cam.pitchMinDeg`.
    pub pitch_min_deg: f32,
    /// `og.cam.pitchMaxDeg`.
    pub pitch_max_deg: f32,
    /// `og.cam.pullYawDegreesPerEFold`.
    pub pull_yaw_degrees_per_e_fold: f32,
    /// `og.cam.pullMaxDegPerSec`.
    pub pull_max_deg_per_sec: f32,
    /// `og.cam.dominanceRatio`.
    pub dominance_ratio: f32,
    /// `og.cam.verticalIntentDegPerSec`.
    pub vertical_intent_deg_per_sec: f32,
    /// `og.cam.verticalHoldoffSeconds`.
    pub vertical_holdoff_seconds: f32,
    /// `og.cam.invertMouseX`.
    pub invert_mouse_x: bool,
    /// `og.cam.invertMouseY`.
    pub invert_mouse_y: bool,
    /// `og.cam.invertStickY`.
    pub invert_stick_y: bool,
    /// `og.cam.mouseSens`.
    pub mouse_sens: f32,
    /// `og.cam.stickSens`.
    pub stick_sens: f32,
    /// `og.cam.boomLengthAtTargetPitch`, centimetres.
    pub boom_length_at_target_pitch_cm: f32,
    /// `og.cam.boomLengthAtHorizon`, centimetres.
    pub boom_length_at_horizon_cm: f32,
    /// `og.cam.fov`, degrees.
    pub fov_deg: f32,
    /// `og.cam.fovAxis`: `OGB_FOV_AXIS_HORIZONTAL` or `OGB_FOV_AXIS_SHORTER`.
    pub fov_axis: u32,
    /// `og.cam.fovAtHorizon`, degrees.
    pub fov_deg_at_horizon: f32,
    /// `og.cam.returnDegPerSec`.
    pub return_deg_per_sec: f32,
    /// `og.cam.slopePitchMinDeg`.
    pub slope_pitch_min_deg: f32,
    /// `og.cam.slopePitchMaxDeg`.
    pub slope_pitch_max_deg: f32,
    /// `og.cam.slopeYawDegPerSec`; 0 or below holds the yaw.
    pub slope_yaw_deg_per_sec: f32,
    /// `og.cam.slopeYawDwellSeconds`.
    pub slope_yaw_dwell_seconds: f32,
    /// `og.cam.slopeYawEaseSeconds`.
    pub slope_yaw_ease_seconds: f32,
    /// `og.cam.slopeYawAccelDegPerSec2`.
    pub slope_yaw_accel_deg_per_sec2: f32,
    /// The spring arm's probe sphere radius, metres.
    pub probe_radius_metres: f32,
    /// Whether the spring arm sweeps its probe against the world.
    pub collision_test: bool,
}

impl Default for CameraSettings {
    fn default() -> CameraSettings {
        let mut raw = sys::ogb_camera_settings::default();
        let status = unsafe { sys::ogb_camera_settings_init(&mut raw) };
        debug_assert_eq!(status, sys::OGB_OK as sys::ogb_status);
        CameraSettings::from_raw(&raw)
    }
}

impl CameraSettings {
    fn from_raw(raw: &sys::ogb_camera_settings) -> CameraSettings {
        CameraSettings {
            iso_pitch_deg: raw.iso_pitch_deg,
            iso_yaw_deg: raw.iso_yaw_deg,
            mouse_degrees_per_unit: raw.mouse_degrees_per_unit,
            stick_deadzone: raw.stick_deadzone,
            stick_exponent: raw.stick_exponent,
            stick_yaw_deg_per_sec: raw.stick_yaw_deg_per_sec,
            stick_pitch_deg_per_sec: raw.stick_pitch_deg_per_sec,
            pitch_min_deg: raw.pitch_min_deg,
            pitch_max_deg: raw.pitch_max_deg,
            pull_yaw_degrees_per_e_fold: raw.pull_yaw_degrees_per_e_fold,
            pull_max_deg_per_sec: raw.pull_max_deg_per_sec,
            dominance_ratio: raw.dominance_ratio,
            vertical_intent_deg_per_sec: raw.vertical_intent_deg_per_sec,
            vertical_holdoff_seconds: raw.vertical_holdoff_seconds,
            invert_mouse_x: raw.invert_mouse_x != 0,
            invert_mouse_y: raw.invert_mouse_y != 0,
            invert_stick_y: raw.invert_stick_y != 0,
            mouse_sens: raw.mouse_sens,
            stick_sens: raw.stick_sens,
            boom_length_at_target_pitch_cm: raw.boom_length_at_target_pitch_cm,
            boom_length_at_horizon_cm: raw.boom_length_at_horizon_cm,
            fov_deg: raw.fov_deg,
            fov_axis: raw.fov_axis,
            fov_deg_at_horizon: raw.fov_deg_at_horizon,
            return_deg_per_sec: raw.return_deg_per_sec,
            slope_pitch_min_deg: raw.slope_pitch_min_deg,
            slope_pitch_max_deg: raw.slope_pitch_max_deg,
            slope_yaw_deg_per_sec: raw.slope_yaw_deg_per_sec,
            slope_yaw_dwell_seconds: raw.slope_yaw_dwell_seconds,
            slope_yaw_ease_seconds: raw.slope_yaw_ease_seconds,
            slope_yaw_accel_deg_per_sec2: raw.slope_yaw_accel_deg_per_sec2,
            probe_radius_metres: raw.probe_radius_metres,
            collision_test: raw.collision_test != 0,
        }
    }

    pub(crate) fn to_raw(self) -> sys::ogb_camera_settings {
        sys::ogb_camera_settings {
            struct_size: size_of::<sys::ogb_camera_settings>() as u32,
            abi_version: sys::OGB_ABI_VERSION,
            iso_pitch_deg: self.iso_pitch_deg,
            iso_yaw_deg: self.iso_yaw_deg,
            mouse_degrees_per_unit: self.mouse_degrees_per_unit,
            stick_deadzone: self.stick_deadzone,
            stick_exponent: self.stick_exponent,
            stick_yaw_deg_per_sec: self.stick_yaw_deg_per_sec,
            stick_pitch_deg_per_sec: self.stick_pitch_deg_per_sec,
            pitch_min_deg: self.pitch_min_deg,
            pitch_max_deg: self.pitch_max_deg,
            pull_yaw_degrees_per_e_fold: self.pull_yaw_degrees_per_e_fold,
            pull_max_deg_per_sec: self.pull_max_deg_per_sec,
            dominance_ratio: self.dominance_ratio,
            vertical_intent_deg_per_sec: self.vertical_intent_deg_per_sec,
            vertical_holdoff_seconds: self.vertical_holdoff_seconds,
            invert_mouse_x: u32::from(self.invert_mouse_x),
            invert_mouse_y: u32::from(self.invert_mouse_y),
            invert_stick_y: u32::from(self.invert_stick_y),
            mouse_sens: self.mouse_sens,
            stick_sens: self.stick_sens,
            boom_length_at_target_pitch_cm: self.boom_length_at_target_pitch_cm,
            boom_length_at_horizon_cm: self.boom_length_at_horizon_cm,
            fov_deg: self.fov_deg,
            fov_axis: self.fov_axis,
            fov_deg_at_horizon: self.fov_deg_at_horizon,
            return_deg_per_sec: self.return_deg_per_sec,
            slope_pitch_min_deg: self.slope_pitch_min_deg,
            slope_pitch_max_deg: self.slope_pitch_max_deg,
            slope_yaw_deg_per_sec: self.slope_yaw_deg_per_sec,
            slope_yaw_dwell_seconds: self.slope_yaw_dwell_seconds,
            slope_yaw_ease_seconds: self.slope_yaw_ease_seconds,
            slope_yaw_accel_deg_per_sec2: self.slope_yaw_accel_deg_per_sec2,
            probe_radius_metres: self.probe_radius_metres,
            collision_test: u32::from(self.collision_test),
        }
    }
}

/// Which camera the director shows: one local brawler's orbit camera, or the shared camera framing them all.
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq, Hash)]
pub enum CameraMode {
    /// `OGB_CAMERA_SOLO`.
    #[default]
    Solo,
    /// `OGB_CAMERA_SHARED`.
    Shared,
}

/// The client's camera for this frame, simulation frame, metres relative to the anchor.
#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub struct CameraView {
    /// Solo or Shared.
    pub mode: CameraMode,
    /// The brawler a Solo camera follows; 0 for the shared camera.
    pub sim_id: u32,
    /// Whether the spring arm's sweep stopped the eye short of `desired_eye`.
    pub collided: bool,
    /// Whether the solo camera was re-seeded at the iso rotation this frame.
    pub reseeded: bool,
    /// Whether the view blends from the previous camera to this one.
    pub blending: bool,
    /// The vertical field of view, radians.
    pub vertical_fov: f32,
    /// Unreal's horizontal field of view at the call's aspect, degrees.
    pub horizontal_fov_deg: f32,
    /// A Solo camera's boom length after the sweep, metres; 0 for the shared camera.
    pub boom_length_metres: f32,
    /// The view's pitch, degrees down from the horizon.
    pub view_pitch_deg: f32,
    /// The view's yaw, Unreal degrees.
    pub view_yaw_deg: f32,
    /// A Solo boom's pivot, the brawler's presented root; zero for the shared camera.
    pub pivot: [f32; 3],
    /// The eye.
    pub eye: [f32; 3],
    /// The eye before the sweep.
    pub desired_eye: [f32; 3],
    /// The camera rotation as a quaternion, (x, y, z, w); the camera looks along its -z.
    pub rotation: [f32; 4],
}

impl CameraView {
    pub(crate) fn from_raw(raw: &sys::ogb_camera_view) -> Option<CameraView> {
        let mode = match raw.mode {
            sys::OGB_CAMERA_SOLO => CameraMode::Solo,
            sys::OGB_CAMERA_SHARED => CameraMode::Shared,
            _ => return None,
        };
        Some(CameraView {
            mode,
            sim_id: raw.sim_id,
            collided: raw.flags & sys::OGB_CAMERA_COLLIDED != 0,
            reseeded: raw.flags & sys::OGB_CAMERA_RESEEDED != 0,
            blending: raw.flags & sys::OGB_CAMERA_BLENDING != 0,
            vertical_fov: raw.vertical_fov,
            horizontal_fov_deg: raw.horizontal_fov_deg,
            boom_length_metres: raw.boom_length_metres,
            view_pitch_deg: raw.view_pitch_deg,
            view_yaw_deg: raw.view_yaw_deg,
            pivot: raw.pivot,
            eye: raw.eye,
            desired_eye: raw.desired_eye,
            rotation: raw.rotation,
        })
    }
}
