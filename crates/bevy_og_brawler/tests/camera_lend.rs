// SPDX-License-Identifier: BUSL-1.1
// docs/BevyOgBrawler-rationale.md

use std::net::{Ipv4Addr, SocketAddrV4};
use std::thread;
use std::time::{Duration, Instant};

use bevy::camera::{OrthographicProjection, PerspectiveProjection, Projection};
use bevy::prelude::*;
use bevy_og_brawler::{
    CameraLendPlugin, CameraLendState, HostCameraLend, LentCameraPose, LentPose, OgBrawlerPlugin,
    OgBrawlerSystems, PeerStatus, SessionEntered, SessionLeft, camera_free,
};
use og_brawler::{Counters, DisconnectReason, LinkState, PeerConfig, Phase, Role};

const HOST_FOV: f32 = 1.1;
const HOST_SCALE: Vec3 = Vec3::new(1.5, 0.5, 2.0);
const HOST_NEAR: f32 = 0.25;
const HOST_FAR: f32 = 750.0;
const HOST_ASPECT: f32 = 1.6;
const HOST_NEAR_CLIP_PLANE: Vec4 = Vec4::new(0.0, 0.0, -1.0, -HOST_NEAR);

#[derive(Resource, Default, Debug)]
struct HostLog {
    placements: u32,
    seen: Vec<LentPose>,
    entered: Vec<SessionEntered>,
    left: Vec<SessionLeft>,
}

fn host_pose(placement: u32) -> LentPose {
    LentPose {
        translation: Vec3::new(100.0 + placement as f32, 40.0, -7.0),
        rotation: Quat::from_rotation_y(0.25),
        fov: HOST_FOV,
    }
}

fn lent_pose(k: u32) -> LentPose {
    LentPose {
        translation: Vec3::new(k as f32, 2.0 + k as f32, 9.0),
        rotation: Quat::from_rotation_x(-0.1 * k as f32),
        fov: 0.5 + 0.01 * k as f32,
    }
}

fn place_host_camera(
    mut log: ResMut<HostLog>,
    mut cameras: Query<(&mut Transform, &mut Projection), With<Camera3d>>,
) -> Result {
    let (mut transform, mut projection) = cameras.single_mut()?;
    log.placements += 1;
    let pose = host_pose(log.placements);
    transform.translation = pose.translation;
    transform.rotation = pose.rotation;
    if let Projection::Perspective(perspective) = &mut *projection {
        perspective.fov = pose.fov;
    }
    Ok(())
}

fn read_host_camera(
    mut log: ResMut<HostLog>,
    cameras: Query<(&Transform, &Projection), With<Camera3d>>,
) -> Result {
    let (transform, projection) = cameras.single()?;
    let Projection::Perspective(perspective) = projection else {
        return Ok(());
    };
    log.seen.push(LentPose {
        translation: transform.translation,
        rotation: transform.rotation,
        fov: perspective.fov,
    });
    Ok(())
}

fn collect_messages(
    mut log: ResMut<HostLog>,
    mut entered: MessageReader<SessionEntered>,
    mut left: MessageReader<SessionLeft>,
) {
    log.entered.extend(entered.read().copied());
    log.left.extend(left.read().copied());
}

fn add_host(app: &mut App) -> Entity {
    let pose = host_pose(0);
    let camera = app
        .world_mut()
        .spawn((
            Camera3d::default(),
            Transform::from_translation(pose.translation)
                .with_rotation(pose.rotation)
                .with_scale(HOST_SCALE),
            Projection::Perspective(PerspectiveProjection {
                fov: pose.fov,
                near: HOST_NEAR,
                far: HOST_FAR,
                aspect_ratio: HOST_ASPECT,
                near_clip_plane: HOST_NEAR_CLIP_PLANE,
            }),
        ))
        .id();
    app.init_resource::<HostLog>()
        .insert_resource(HostCameraLend::new(camera))
        .add_systems(
            Update,
            (
                place_host_camera.run_if(camera_free),
                read_host_camera.after(place_host_camera),
                collect_messages,
            ),
        );
    camera
}

fn hand_status(phase: Phase) -> PeerStatus {
    PeerStatus {
        role: Role::Client,
        phase,
        link_state: LinkState::Connected,
        disconnect_reason: DisconnectReason::None,
        bound_port: 1,
        own_sim_id: Some(1),
        counters: Counters::default(),
        error: None,
    }
}

fn lend_app() -> (App, Entity) {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .add_plugins(CameraLendPlugin)
        .insert_resource(hand_status(Phase::Opened));
    let camera = add_host(&mut app);
    app.finish();
    app.cleanup();
    (app, camera)
}

fn set_phase(app: &mut App, phase: Phase) {
    app.world_mut().resource_mut::<PeerStatus>().phase = phase;
}

fn set_pose(app: &mut App, pose: LentPose) {
    app.world_mut().resource_mut::<LentCameraPose>().0 = pose;
}

fn host_log(app: &App) -> &HostLog {
    app.world().resource::<HostLog>()
}

fn lend_state(app: &App) -> CameraLendState {
    *app.world().resource::<CameraLendState>()
}

fn assert_host_keeps_the_rest(app: &App, camera: Entity) {
    let entity = app.world().entity(camera);
    assert_eq!(entity.get::<Transform>().unwrap().scale, HOST_SCALE);
    let Some(Projection::Perspective(perspective)) = entity.get::<Projection>() else {
        panic!("the host camera lost its perspective projection");
    };
    assert_eq!(
        (
            perspective.near,
            perspective.far,
            perspective.aspect_ratio,
            perspective.near_clip_plane
        ),
        (HOST_NEAR, HOST_FAR, HOST_ASPECT, HOST_NEAR_CLIP_PLANE)
    );
}

fn camera_count(app: &mut App) -> usize {
    app.world_mut()
        .query_filtered::<Entity, With<Camera3d>>()
        .iter(app.world())
        .count()
}

#[test]
fn the_lend_drives_the_host_camera_gates_its_placement_and_hands_back_the_last_pose() {
    let (mut app, camera) = lend_app();
    for frame in 1..=3 {
        app.update();
        assert_eq!(host_log(&app).placements, frame);
        assert_eq!(host_log(&app).seen.last(), Some(&host_pose(frame)));
    }
    assert!(!lend_state(&app).is_lent());

    set_phase(&mut app, Phase::Started);
    for k in 0..5 {
        set_pose(&mut app, lent_pose(k));
        app.update();
        let log = host_log(&app);
        assert_eq!(log.placements, 3, "the host placement ran while lent");
        assert_eq!(log.seen.last(), Some(&lent_pose(k)));
        assert_eq!(lend_state(&app).camera(), Some(camera));
        assert_eq!(lend_state(&app).last_pose(), Some(lent_pose(k)));
        assert_host_keeps_the_rest(&app, camera);
        assert_eq!(camera_count(&mut app), 1);
    }
    assert_eq!(
        host_log(&app).entered,
        [SessionEntered {
            camera,
            host_pose: host_pose(3)
        }]
    );
    assert!(host_log(&app).left.is_empty());

    set_phase(&mut app, Phase::Stopped);
    set_pose(&mut app, lent_pose(99));
    app.update();
    let log = host_log(&app);
    assert_eq!(
        log.left,
        [SessionLeft {
            camera,
            final_pose: lent_pose(4)
        }]
    );
    assert_eq!(
        log.placements, 4,
        "the host placement resumes in the frame of the leave"
    );
    assert_eq!(log.seen.last(), Some(&host_pose(4)));
    assert!(!lend_state(&app).is_lent());
    assert_host_keeps_the_rest(&app, camera);

    app.update();
    let log = host_log(&app);
    assert_eq!(log.placements, 5);
    assert_eq!(log.seen.last(), Some(&host_pose(5)));
    assert_eq!(log.entered.len(), 1);
    assert_eq!(log.left.len(), 1);
    assert_eq!(camera_count(&mut app), 1);
}

#[test]
fn the_fixed_test_pose_is_the_default_and_the_host_may_give_its_own() {
    let fixed = LentPose::fixed_test();
    assert_eq!(fixed.translation, Vec3::new(0.0, 8.0, 12.0));
    assert_eq!(fixed.fov, std::f32::consts::FRAC_PI_4);
    let forward = fixed.rotation * Vec3::NEG_Z;
    let toward = (Vec3::new(0.0, 1.0, 0.0) - fixed.translation).normalize();
    assert!(forward.distance(toward) < 1e-6, "{forward} {toward}");

    let (mut app, _) = lend_app();
    assert_eq!(app.world().resource::<LentCameraPose>().0, fixed);
    set_phase(&mut app, Phase::Started);
    app.update();
    assert_eq!(host_log(&app).seen.last(), Some(&fixed));
    set_pose(&mut app, lent_pose(7));
    app.update();
    assert_eq!(host_log(&app).seen.last(), Some(&lent_pose(7)));
}

#[test]
fn the_lend_ends_when_the_host_takes_its_camera_back_or_the_camera_is_gone() {
    let (mut app, camera) = lend_app();
    set_phase(&mut app, Phase::Started);
    set_pose(&mut app, lent_pose(1));
    app.update();
    assert!(lend_state(&app).is_lent());

    app.world_mut().remove_resource::<HostCameraLend>();
    app.update();
    assert_eq!(
        host_log(&app).left,
        [SessionLeft {
            camera,
            final_pose: lent_pose(1)
        }]
    );
    assert_eq!(host_log(&app).placements, 1);

    app.insert_resource(HostCameraLend::new(camera));
    set_pose(&mut app, lent_pose(2));
    app.update();
    assert_eq!(host_log(&app).entered.len(), 2);
    assert_eq!(host_log(&app).entered[1].host_pose, host_pose(1));
    assert_eq!(host_log(&app).seen.last(), Some(&lent_pose(2)));

    app.world_mut().despawn(camera);
    let replacement = app
        .world_mut()
        .spawn((Camera3d::default(), Projection::default()))
        .id();
    app.update();
    assert_eq!(host_log(&app).left.len(), 2);
    assert_eq!(host_log(&app).left[1].final_pose, lent_pose(2));
    assert!(!lend_state(&app).is_lent());
    assert_eq!(host_log(&app).placements, 2);
    assert_ne!(replacement, camera);
}

#[test]
fn a_camera_without_a_perspective_projection_is_refused_and_left_alone() {
    let (mut app, camera) = lend_app();
    app.world_mut()
        .entity_mut(camera)
        .insert(Projection::Orthographic(
            OrthographicProjection::default_3d(),
        ));
    set_phase(&mut app, Phase::Started);
    for _ in 0..3 {
        app.update();
    }
    assert!(!lend_state(&app).is_lent());
    assert!(host_log(&app).entered.is_empty());
    assert_eq!(host_log(&app).placements, 3);
    let entity = app.world().entity(camera);
    assert_eq!(
        entity.get::<Transform>().unwrap().translation,
        host_pose(3).translation
    );
    assert!(matches!(
        entity.get::<Projection>(),
        Some(Projection::Orthographic(_))
    ));
}

#[derive(Resource, Default, Debug)]
struct PlacementProbe {
    frame: u32,
    start_at: u32,
    before_lend: Vec<(u32, Vec3)>,
    after_lend: Vec<(u32, Vec3)>,
    entered_at: Vec<u32>,
}

fn next_frame_pose(mut probe: ResMut<PlacementProbe>, mut pose: ResMut<LentCameraPose>) {
    probe.frame += 1;
    pose.0 = lent_pose(probe.frame);
}

fn fake_frame(probe: Res<PlacementProbe>, mut status: ResMut<PeerStatus>) {
    if probe.frame == probe.start_at {
        status.phase = Phase::Started;
    }
}

fn camera_translation(cameras: &Query<&Transform, With<Camera3d>>) -> Vec3 {
    cameras.single().unwrap().translation
}

fn probe_before_lend(
    mut probe: ResMut<PlacementProbe>,
    cameras: Query<&Transform, With<Camera3d>>,
) {
    let frame = probe.frame;
    probe
        .before_lend
        .push((frame, camera_translation(&cameras)));
}

fn probe_after_lend(
    mut probe: ResMut<PlacementProbe>,
    cameras: Query<&Transform, With<Camera3d>>,
    mut entered: MessageReader<SessionEntered>,
) {
    let frame = probe.frame;
    probe.after_lend.push((frame, camera_translation(&cameras)));
    if entered.read().count() > 0 {
        probe.entered_at.push(frame);
    }
}

#[test]
fn the_lend_writes_in_pre_update_after_frame_so_every_update_system_sees_it() {
    let (mut app, _) = lend_app();
    app.insert_resource(PlacementProbe {
        start_at: 3,
        ..default()
    })
    .add_systems(First, next_frame_pose)
    .add_systems(PreUpdate, fake_frame.in_set(OgBrawlerSystems::Frame))
    .add_systems(
        PreUpdate,
        (
            probe_before_lend.before(OgBrawlerSystems::Lend),
            probe_after_lend.after(OgBrawlerSystems::Lend),
        ),
    );
    for _ in 0..8 {
        app.update();
    }
    let probe = app.world().resource::<PlacementProbe>();
    assert_eq!(probe.entered_at, [3], "{probe:?}");
    for &(frame, seen) in &probe.after_lend {
        if frame >= 3 {
            assert_eq!(seen, lent_pose(frame).translation, "{probe:?}");
        }
    }
    for &(frame, seen) in &probe.before_lend {
        if frame > 3 {
            assert_eq!(seen, lent_pose(frame - 1).translation, "{probe:?}");
        }
    }
    let log = host_log(&app);
    assert_eq!(log.placements, 2);
    for (k, seen) in log.seen.iter().enumerate().skip(2) {
        assert_eq!(*seen, lent_pose(k as u32 + 1));
    }
}

fn update_until(app: &mut App, limit: Duration, mut done: impl FnMut(&mut App) -> bool) -> bool {
    let end = Instant::now() + limit;
    while Instant::now() < end {
        thread::sleep(Duration::from_millis(10));
        app.update();
        if done(app) {
            return true;
        }
    }
    false
}

#[test]
fn an_authority_session_lends_the_host_camera_until_it_stops() {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .add_plugins(OgBrawlerPlugin::new(
            PeerConfig::authority()
                .unwrap()
                .bind(SocketAddrV4::new(Ipv4Addr::LOCALHOST, 0))
                .build_identity_seed([31; 32])
                .spawn_points(&[[3.0, 1.2, -3.0]]),
        ));
    let camera = add_host(&mut app);
    app.finish();
    app.cleanup();

    assert!(update_until(&mut app, Duration::from_secs(5), |app| {
        app.world().resource::<PeerStatus>().started()
    }));
    assert_eq!(lend_state(&app).camera(), Some(camera));
    let placements = host_log(&app).placements;
    for _ in 0..20 {
        thread::sleep(Duration::from_millis(10));
        app.update();
    }
    let log = host_log(&app);
    assert_eq!(log.placements, placements);
    assert_eq!(log.seen.last(), Some(&LentPose::fixed_test()));
    assert_eq!(log.entered.len(), 1);
    assert_eq!(log.entered[0].camera, camera);
    assert_host_keeps_the_rest(&app, camera);

    app.world_mut().write_message(AppExit::Success);
    app.update();
    assert_eq!(app.world().resource::<PeerStatus>().phase, Phase::Stopped);
    app.update();
    let log = host_log(&app);
    assert_eq!(
        log.left,
        [SessionLeft {
            camera,
            final_pose: LentPose::fixed_test()
        }]
    );
    assert_eq!(log.placements, placements + 1);
    assert_eq!(log.seen.last(), Some(&host_pose(placements + 1)));
    assert_host_keeps_the_rest(&app, camera);
    assert_eq!(camera_count(&mut app), 1);
}

fn app_with(plugins: impl FnOnce(&mut App)) -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins);
    plugins(&mut app);
    app.finish();
    app.cleanup();
    app
}

fn authority_plugin(seed: u8) -> OgBrawlerPlugin {
    OgBrawlerPlugin::new(
        PeerConfig::authority()
            .unwrap()
            .bind(SocketAddrV4::new(Ipv4Addr::LOCALHOST, 0))
            .build_identity_seed([seed; 32]),
    )
}

fn pre_update_systems(app: &App) -> usize {
    app.get_schedule(PreUpdate).unwrap().systems_len()
}

#[test]
fn the_lend_plugin_installs_once_beside_og_brawler_plugin_in_either_order() {
    let alone = app_with(|app| {
        app.add_plugins(authority_plugin(41));
    });
    let lend_first = app_with(|app| {
        app.add_plugins(CameraLendPlugin)
            .add_plugins(authority_plugin(42));
    });
    let lend_after = app_with(|app| {
        app.add_plugins(authority_plugin(43))
            .add_plugins(CameraLendPlugin);
    });
    let mut lend_only = app_with(|app| {
        app.add_plugins(CameraLendPlugin);
    });
    let mut bare = app_with(|_| {});
    assert_eq!(
        pre_update_systems(&lend_only),
        pre_update_systems(&bare) + 1
    );
    assert_eq!(pre_update_systems(&lend_first), pre_update_systems(&alone));
    assert_eq!(pre_update_systems(&lend_after), pre_update_systems(&alone));
    for mut app in [alone, lend_first, lend_after] {
        assert!(app.world().contains_resource::<CameraLendState>());
        app.update();
        app.world_mut().write_message(AppExit::Success);
        app.update();
    }
    lend_only.update();
    bare.update();
}
