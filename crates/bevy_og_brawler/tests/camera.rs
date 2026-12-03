// SPDX-License-Identifier: BUSL-1.1
// docs/BevyOgBrawler-rationale.md

use std::net::{Ipv4Addr, SocketAddrV4};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, mpsc};
use std::thread;
use std::time::{Duration, Instant};

use bevy::camera::{PerspectiveProjection, Projection};
use bevy::prelude::*;
use bevy_og_brawler::{
    BrawlerCameraSettings, BrawlerCameraView, CameraLendState, HostCameraLend, OgBrawlerPlugin,
    PeerStatus,
};
use og_brawler::{CameraMode, CameraSettings, PeerConfig};

const FRAME: Duration = Duration::from_millis(10);
const SPAWN: [f32; 3] = [3.0, 1.2, -3.0];
const WIDE: f32 = 16.0 / 9.0;

fn app_with(config: PeerConfig) -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .add_plugins(OgBrawlerPlugin::new(config));
    app.finish();
    app.cleanup();
    app
}

fn update_until(app: &mut App, limit: Duration, mut done: impl FnMut(&mut App) -> bool) -> bool {
    let end = Instant::now() + limit;
    while Instant::now() < end {
        thread::sleep(FRAME);
        app.update();
        if done(app) {
            return true;
        }
    }
    false
}

fn exit(app: &mut App) {
    app.world_mut().write_message(AppExit::Success);
    app.update();
}

fn unreal_field_of_view_deg(settings: &CameraSettings, aspect: f64) -> f64 {
    let half = f64::from(settings.fov_deg).to_radians() * 0.5;
    (2.0 * (half.tan() * aspect).atan()).to_degrees()
}

#[test]
fn at_sixteen_by_nine_the_lent_frustums_horizontal_angle_is_unreals_field_of_view() {
    let (port_tx, port_rx) = mpsc::channel();
    let done = Arc::new(AtomicBool::new(false));
    let authority_done = Arc::clone(&done);
    let authority = thread::spawn(move || {
        let config = PeerConfig::authority()
            .unwrap()
            .bind(SocketAddrV4::new(Ipv4Addr::LOCALHOST, 0))
            .build_identity_seed([41; 32])
            .spawn_points(&[SPAWN]);
        let mut app = app_with(config);
        port_tx
            .send(app.world().resource::<PeerStatus>().bound_port)
            .unwrap();
        let deadline = Instant::now() + Duration::from_secs(30);
        while !authority_done.load(Ordering::Acquire) && Instant::now() < deadline {
            thread::sleep(FRAME);
            app.update();
        }
        exit(&mut app);
    });

    let port = port_rx.recv_timeout(Duration::from_secs(10)).unwrap();
    let config = PeerConfig::client(SocketAddrV4::new(Ipv4Addr::LOCALHOST, port))
        .unwrap()
        .bind(SocketAddrV4::new(Ipv4Addr::LOCALHOST, 0))
        .build_identity_seed([41; 32])
        .spawn_points(&[SPAWN]);
    let mut client = app_with(config);
    let camera = client
        .world_mut()
        .spawn((
            Transform::default(),
            Projection::Perspective(PerspectiveProjection {
                aspect_ratio: WIDE,
                ..default()
            }),
        ))
        .id();
    client.insert_resource(HostCameraLend::new(camera));
    let solved = update_until(&mut client, Duration::from_secs(15), |app| {
        let view = app.world().resource::<BrawlerCameraView>().view;
        let lent = app.world().resource::<CameraLendState>().last_pose();
        matches!((view, lent), (Some(view), Some(pose)) if pose.fov == view.vertical_fov)
    });
    assert!(solved, "no solved camera was lent");

    let settings = client.world().resource::<BrawlerCameraSettings>().0;
    let view = client.world().resource::<BrawlerCameraView>().view.unwrap();
    assert_eq!(client.world().resource::<BrawlerCameraView>().aspect, WIDE);
    assert_eq!(
        view.mode,
        CameraMode::Solo,
        "one local brawler is a Solo view"
    );
    let Projection::Perspective(perspective) = client.world().get::<Projection>(camera).unwrap()
    else {
        panic!("the lent camera lost its perspective");
    };
    let clip = Projection::Perspective(perspective.clone()).get_clip_from_view();
    let bevy_horizontal_deg = (2.0 * f64::from(1.0 / clip.x_axis.x).atan()).to_degrees();
    let unreal_deg = unreal_field_of_view_deg(&settings, f64::from(WIDE));
    assert!(
        (bevy_horizontal_deg - unreal_deg).abs() <= 0.01,
        "Bevy's frustum spans {bevy_horizontal_deg}°, Unreal's FieldOfView is {unreal_deg}°"
    );
    assert!(
        (f64::from(view.horizontal_fov_deg) - unreal_deg).abs() <= 0.01,
        "the ABI's horizontal {}° against {unreal_deg}°",
        view.horizontal_fov_deg
    );

    let transform = client.world().get::<Transform>(camera).unwrap();
    assert_eq!(transform.translation, Vec3::from_array(view.eye));
    if !view.collided {
        let to_pivot = (Vec3::from_array(view.pivot) - transform.translation).normalize();
        assert!(
            transform.forward().dot(to_pivot) > 0.9999,
            "the eye looks along {:?}, the pivot is along {to_pivot:?}",
            transform.forward()
        );
        assert!((view.boom_length_metres - 25.0).abs() < 1e-4, "{view:?}");
    }

    exit(&mut client);
    drop(client);
    done.store(true, Ordering::Release);
    authority.join().unwrap();
}
