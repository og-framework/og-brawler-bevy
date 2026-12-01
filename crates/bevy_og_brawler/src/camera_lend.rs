// SPDX-License-Identifier: BUSL-1.1
// docs/BevyOgBrawler-rationale.md

use bevy::camera::{PerspectiveProjection, Projection};
use bevy::prelude::*;

use crate::{LOG_TARGET, OgBrawlerSystems, PeerStatus};

/// Lends the host's camera to the session; beside `OgBrawlerPlugin`, in either order, it installs once.
pub struct CameraLendPlugin;

/// The host's camera entity, named by the host; the plugin drives it while a session runs.
#[derive(Resource, Debug, Clone, Copy, PartialEq, Eq)]
pub struct HostCameraLend {
    /// The camera entity, with a `Transform` and a perspective `Projection`.
    pub camera: Entity,
}

impl HostCameraLend {
    /// Names `camera` as the camera to lend.
    pub fn new(camera: Entity) -> HostCameraLend {
        HostCameraLend { camera }
    }
}

/// A camera pose: the eye's translation and rotation, and the vertical field of view in radians.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct LentPose {
    /// The eye position, in the camera's parent space.
    pub translation: Vec3,
    /// The camera's rotation.
    pub rotation: Quat,
    /// The vertical field of view, radians.
    pub fov: f32,
}

impl LentPose {
    /// The fixed test pose: the eye at (0, 8, 12) looking at (0, 1, 0), a vertical field of view of π/4.
    pub fn fixed_test() -> LentPose {
        let eye = Transform::from_xyz(0.0, 8.0, 12.0).looking_at(Vec3::new(0.0, 1.0, 0.0), Vec3::Y);
        LentPose {
            translation: eye.translation,
            rotation: eye.rotation,
            fov: std::f32::consts::FRAC_PI_4,
        }
    }

    fn of(transform: &Transform, perspective: &PerspectiveProjection) -> LentPose {
        LentPose {
            translation: transform.translation,
            rotation: transform.rotation,
            fov: perspective.fov,
        }
    }
}

/// The pose the lend writes each frame; the fixed test pose until the host or the camera director sets it.
#[derive(Resource, Debug, Clone, Copy, PartialEq)]
pub struct LentCameraPose(pub LentPose);

impl Default for LentCameraPose {
    fn default() -> LentCameraPose {
        LentCameraPose(LentPose::fixed_test())
    }
}

/// Whether the host's camera is lent, and the last pose the lend wrote.
#[derive(Resource, Debug, Clone, Copy, PartialEq, Default)]
pub struct CameraLendState {
    lent: Option<(Entity, LentPose)>,
    refused: Option<Entity>,
}

impl CameraLendState {
    /// Whether the plugin drives the host's camera.
    pub fn is_lent(&self) -> bool {
        self.lent.is_some()
    }

    /// The lent camera entity.
    pub fn camera(&self) -> Option<Entity> {
        self.lent.map(|(camera, _)| camera)
    }

    /// The last pose the lend wrote, while lent.
    pub fn last_pose(&self) -> Option<LentPose> {
        self.lent.map(|(_, pose)| pose)
    }
}

/// A run condition: the host's camera is lent.
pub fn camera_lent(state: Res<CameraLendState>) -> bool {
    state.is_lent()
}

/// A run condition: the host's camera is not lent; gate the host's own camera systems with it.
pub fn camera_free(state: Res<CameraLendState>) -> bool {
    !state.is_lent()
}

/// The lend began: written in the frame of the first lent write, with the camera's pose just before it.
#[derive(Message, Debug, Clone, Copy, PartialEq)]
pub struct SessionEntered {
    /// The lent camera entity.
    pub camera: Entity,
    /// The host's pose of the camera before the lend.
    pub host_pose: LentPose,
}

/// The lend ended: written in the first frame the camera is the host's again, with the last lent pose.
#[derive(Message, Debug, Clone, Copy, PartialEq)]
pub struct SessionLeft {
    /// The camera entity that was lent.
    pub camera: Entity,
    /// The last pose the lend wrote.
    pub final_pose: LentPose,
}

#[derive(Resource)]
struct LendInstalled;

impl Plugin for CameraLendPlugin {
    fn build(&self, app: &mut App) {
        install(app);
    }
}

pub(crate) fn install(app: &mut App) {
    if app.world().contains_resource::<LendInstalled>() {
        return;
    }
    app.insert_resource(LendInstalled)
        .init_resource::<CameraLendState>()
        .init_resource::<LentCameraPose>()
        .add_message::<SessionEntered>()
        .add_message::<SessionLeft>()
        .configure_sets(
            PreUpdate,
            OgBrawlerSystems::Lend.after(OgBrawlerSystems::Frame),
        )
        .add_systems(PreUpdate, lend_host_camera.in_set(OgBrawlerSystems::Lend));
}

fn lend_host_camera(
    status: Option<Res<PeerStatus>>,
    host: Option<Res<HostCameraLend>>,
    pose: Res<LentCameraPose>,
    mut state: ResMut<CameraLendState>,
    mut cameras: Query<(&mut Transform, &mut Projection)>,
    mut entered: MessageWriter<SessionEntered>,
    mut left: MessageWriter<SessionLeft>,
) {
    let active = status.is_some_and(|status| status.started());
    let named = host.filter(|_| active).map(|host| host.camera);
    let usable =
        named.filter(|camera| matches!(cameras.get(*camera), Ok((_, Projection::Perspective(_)))));
    if let Some((camera, final_pose)) = state.lent
        && usable != Some(camera)
    {
        left.write(SessionLeft { camera, final_pose });
        log::info!(target: LOG_TARGET, "[OgBevy.CameraLend] left camera={camera}");
        state.lent = None;
    }
    if named != state.refused {
        state.refused = None;
    }
    let Some(camera) = named else {
        return;
    };
    let Some(camera) = usable else {
        if state.refused != Some(camera) {
            state.refused = Some(camera);
            log::warn!(
                target: LOG_TARGET,
                "[OgBevy.CameraLend] refused camera={camera} reason=not a Transform with a perspective Projection"
            );
        }
        return;
    };
    let Ok((mut transform, mut projection)) = cameras.get_mut(camera) else {
        return;
    };
    let Projection::Perspective(perspective) = &mut *projection else {
        return;
    };
    if state.lent.is_none() {
        entered.write(SessionEntered {
            camera,
            host_pose: LentPose::of(&transform, perspective),
        });
        log::info!(target: LOG_TARGET, "[OgBevy.CameraLend] entered camera={camera}");
    }
    transform.translation = pose.0.translation;
    transform.rotation = pose.0.rotation;
    perspective.fov = pose.0.fov;
    state.lent = Some((camera, pose.0));
}
