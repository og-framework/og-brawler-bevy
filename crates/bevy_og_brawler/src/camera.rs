// SPDX-License-Identifier: BUSL-1.1
// docs/BevyOgBrawler-rationale.md

use bevy::camera::Projection;
use bevy::prelude::*;
use og_brawler::{CameraSettings, CameraView, Role};

use crate::{BrawlerPeer, HostCameraLend, LentCameraPose, LentPose, OgBrawlerSystems, PeerStatus};

/// The director's settings; a change reaches the peer before its next camera and reseeds it.
#[derive(Resource, Debug, Clone, Copy, PartialEq, Default)]
pub struct BrawlerCameraSettings(pub CameraSettings);

/// The client's camera this frame: og-brawler's director, Solo over one presented local brawler, Shared over two or more.
#[derive(Resource, Debug, Clone, Copy, PartialEq, Default)]
pub struct BrawlerCameraView {
    /// The view the peer solved this frame.
    pub view: Option<CameraView>,
    /// The aspect it was solved at.
    pub aspect: f32,
    sent: Option<CameraSettings>,
}

pub(crate) fn install(app: &mut App) {
    app.init_resource::<BrawlerCameraSettings>()
        .init_resource::<BrawlerCameraView>()
        .add_systems(PreUpdate, drive_camera.in_set(OgBrawlerSystems::Camera));
}

fn drive_camera(
    peer: Option<NonSendMut<BrawlerPeer>>,
    host: Option<Res<HostCameraLend>>,
    cameras: Query<&Projection>,
    settings: Res<BrawlerCameraSettings>,
    mut status: ResMut<PeerStatus>,
    mut lent: ResMut<LentCameraPose>,
    mut view: ResMut<BrawlerCameraView>,
) {
    let (Some(mut peer), Some(host)) = (peer, host) else {
        return;
    };
    if status.role != Role::Client || !status.started() {
        return;
    }
    let Ok(Projection::Perspective(perspective)) = cameras.get(host.camera) else {
        return;
    };
    let aspect = perspective.aspect_ratio;
    if view.sent != Some(settings.0) {
        if let Err(error) = peer.peer.set_camera_settings(&settings.0) {
            status.fail(error, "set_camera_settings");
            return;
        }
        view.sent = Some(settings.0);
    }
    match peer.peer.camera(0, aspect) {
        Ok(solved) => {
            view.view = solved;
            view.aspect = aspect;
            if let Some(solved) = solved {
                let [x, y, z, w] = solved.rotation;
                lent.0 = LentPose {
                    translation: Vec3::from_array(solved.eye),
                    rotation: Quat::from_xyzw(x, y, z, w),
                    fov: solved.vertical_fov,
                };
            }
        }
        Err(error) => status.fail(error, "camera"),
    }
}
