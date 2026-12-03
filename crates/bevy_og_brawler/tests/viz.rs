// SPDX-License-Identifier: BUSL-1.1
// docs/BevyOgBrawler-rationale.md

use std::net::{Ipv4Addr, SocketAddrV4};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex, MutexGuard, Once, mpsc};
use std::thread;
use std::time::{Duration, Instant};

use bevy::asset::AssetPlugin;
use bevy::gizmos::GizmoPlugin;
use bevy::gizmos::retained::Gizmo;
use bevy::mesh::skinning::SkinnedMeshInverseBindposes;
use bevy::mesh::{Indices, VertexAttributeValues};
use bevy::prelude::*;
use bevy_og_brawler::{
    BrawlerPeer, BrawlerVizAssets, BrawlerVizPlugin, BrawlerVizSphere, BrawlerVizStats, LOG_TARGET,
    LocalControls, OgBrawlerPlugin, PeerStatus, VIZ_INDEX_CAPACITY, VIZ_VERTEX_CAPACITY,
};
use og_brawler::{Controls, Peer, PeerConfig, VizOp};

const FRAME: Duration = Duration::from_millis(10);
const SPAWN: [f32; 3] = [3.0, 1.2, -3.0];

struct Capture;

static LINES: Mutex<Vec<(String, String)>> = Mutex::new(Vec::new());
static CAPTURE: Capture = Capture;

impl log::Log for Capture {
    fn enabled(&self, _metadata: &log::Metadata<'_>) -> bool {
        true
    }

    fn log(&self, record: &log::Record<'_>) {
        LINES
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .push((record.target().to_owned(), record.args().to_string()));
    }

    fn flush(&self) {}
}

fn serial() -> MutexGuard<'static, ()> {
    static INIT: Once = Once::new();
    INIT.call_once(|| {
        log::set_logger(&CAPTURE).unwrap();
        log::set_max_level(log::LevelFilter::Info);
    });
    static SERIAL: Mutex<()> = Mutex::new(());
    let guard = SERIAL.lock().unwrap_or_else(|e| e.into_inner());
    LINES.lock().unwrap_or_else(|e| e.into_inner()).clear();
    guard
}

fn viz_app(config: PeerConfig) -> App {
    let mut app = App::new();
    app.add_plugins((MinimalPlugins, AssetPlugin::default()))
        .init_asset::<Mesh>()
        .init_asset::<Image>()
        .init_asset::<StandardMaterial>()
        .init_asset::<SkinnedMeshInverseBindposes>()
        .add_plugins(GizmoPlugin)
        .add_plugins(OgBrawlerPlugin::new(config))
        .add_plugins(BrawlerVizPlugin);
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

fn stats(app: &App) -> BrawlerVizStats {
    app.world().resource::<BrawlerVizStats>().clone()
}

fn mesh_of(app: &App) -> (Vec<[f32; 3]>, Vec<[f32; 4]>, Vec<u32>) {
    let assets = app.world().resource::<BrawlerVizAssets>();
    let mesh = app
        .world()
        .resource::<Assets<Mesh>>()
        .get(&assets.mesh)
        .unwrap();
    let positions = match mesh.attribute(Mesh::ATTRIBUTE_POSITION) {
        Some(VertexAttributeValues::Float32x3(values)) => values.clone(),
        _ => Vec::new(),
    };
    let colors = match mesh.attribute(Mesh::ATTRIBUTE_COLOR) {
        Some(VertexAttributeValues::Float32x4(values)) => values.clone(),
        _ => Vec::new(),
    };
    let indices = match mesh.indices() {
        Some(Indices::U32(values)) => values.clone(),
        _ => Vec::new(),
    };
    (positions, colors, indices)
}

fn expected_positions(app: &App) -> Vec<[f32; 3]> {
    let peer = app.world().get_non_send::<BrawlerPeer>().unwrap();
    let list = peer.peer().draw_list().unwrap();
    let mut positions = Vec::new();
    for command in list.commands {
        if let Some(VizOp::Triangle | VizOp::Mesh) = VizOp::from_raw(command.op) {
            let batch = list.batches[command.index as usize];
            let first = batch.first_vertex as usize;
            positions.extend(
                list.vertices[first..first + batch.vertex_count as usize]
                    .iter()
                    .map(|vertex| vertex.position),
            );
        }
    }
    positions
}

fn listed_spheres(app: &App) -> usize {
    let peer = app.world().get_non_send::<BrawlerPeer>().unwrap();
    let list = peer.peer().draw_list().unwrap();
    let drawn_now = list
        .commands
        .iter()
        .filter(|command| match VizOp::from_raw(command.op) {
            Some(VizOp::Sphere) => list.spheres[command.index as usize].lifetime <= 0.0,
            Some(VizOp::Point) => true,
            _ => false,
        })
        .count();
    drawn_now + list.timed_spheres.len()
}

fn live_spheres(app: &mut App) -> usize {
    let mut query = app.world_mut().query::<(&BrawlerVizSphere, &Gizmo)>();
    let gizmo_assets = app.world().resource::<Assets<bevy::gizmos::GizmoAsset>>();
    query
        .iter(app.world())
        .filter(|(_, gizmo)| {
            gizmo_assets.get(&gizmo.handle).is_some_and(|asset| {
                !asset.buffer().list_positions.is_empty()
                    || !asset.buffer().strip_positions.is_empty()
            })
        })
        .count()
}

#[test]
fn a_client_app_draws_the_draw_list_into_one_mesh_gizmo_lines_and_pooled_spheres_with_stable_capacities()
 {
    let _serial = serial();
    let (port_tx, port_rx) = mpsc::channel();
    let done = Arc::new(AtomicBool::new(false));
    let authority_done = Arc::clone(&done);
    let authority = thread::spawn(move || {
        let config = PeerConfig::authority()
            .unwrap()
            .bind(SocketAddrV4::new(Ipv4Addr::LOCALHOST, 0))
            .build_identity_seed([31; 32])
            .spawn_points(&[SPAWN]);
        let mut peer = Peer::create(&config).unwrap();
        peer.open().unwrap();
        peer.start_session().unwrap();
        port_tx.send(peer.info().unwrap().bound_port).unwrap();
        let deadline = Instant::now() + Duration::from_secs(40);
        while !authority_done.load(Ordering::Acquire) && Instant::now() < deadline {
            thread::sleep(FRAME);
            peer.frame(FRAME).unwrap();
        }
    });

    let port = port_rx.recv_timeout(Duration::from_secs(10)).unwrap();
    let config = PeerConfig::client(SocketAddrV4::new(Ipv4Addr::LOCALHOST, port))
        .unwrap()
        .bind(SocketAddrV4::new(Ipv4Addr::LOCALHOST, 0))
        .build_identity_seed([31; 32])
        .spawn_points(&[SPAWN]);
    let mut app = viz_app(config);
    let idle = Controls {
        bound: true,
        ..Controls::default()
    };
    app.world_mut().resource_mut::<LocalControls>().players[0] = Some(idle);
    assert!(update_until(
        &mut app,
        Duration::from_secs(15),
        |app| stats(app).frames >= 30
    ));
    let warm = stats(&app);
    assert_eq!(
        warm.capacities,
        [VIZ_VERTEX_CAPACITY, VIZ_VERTEX_CAPACITY, VIZ_INDEX_CAPACITY]
    );
    assert!(warm.peak_vertices > 0 && warm.peak_lines > 0, "{warm:?}");

    let back = Controls {
        move_keys: [0.0, -1.0],
        ..idle
    };
    let shoot = Controls {
        right_attack: true,
        ..back
    };
    let swing = Controls {
        left_attack: true,
        ..idle
    };
    let script = |frame: u32| match frame % 100 {
        0..20 => back,
        20..30 => shoot,
        30..40 => back,
        60..65 => swing,
        _ => idle,
    };
    let mut checked = 0u32;
    let mut sphere_frames = 0u32;
    for frame in 0..300u32 {
        app.world_mut().resource_mut::<LocalControls>().players[0] = Some(script(frame));
        thread::sleep(FRAME);
        app.update();
        let (positions, colors, indices) = mesh_of(&app);
        let expected = expected_positions(&app);
        if !expected.is_empty() {
            assert_eq!(positions, expected, "frame {frame}");
            assert_eq!(colors.len(), positions.len());
            assert!(
                indices
                    .iter()
                    .all(|&index| (index as usize) < positions.len())
            );
            checked += 1;
            let mesh_entity = app.world().resource::<BrawlerVizAssets>().entity;
            assert_eq!(
                app.world().get::<Visibility>(mesh_entity),
                Some(&Visibility::Inherited),
                "frame {frame}"
            );
        }
        let listed = listed_spheres(&app);
        assert_eq!(live_spheres(&mut app), listed, "frame {frame}");
        sphere_frames += u32::from(listed > 0);
    }
    let end = stats(&app);
    println!("[viz.test] checked={checked} sphere_frames={sphere_frames} {end:?}");
    assert!(checked > 250, "{checked}");
    assert!(sphere_frames > 0 && end.peak_spheres >= 1, "{end:?}");
    assert_eq!(end.capacity_changes, 0, "{end:?}");
    assert_eq!(end.capacities, warm.capacities);
    assert_eq!(end.overflow_total, 0);
    assert!(end.frames > warm.frames + 250, "{end:?}");
    assert!(end.sphere_pool >= 1, "{end:?}");
    assert!(app.world().resource::<PeerStatus>().error.is_none());

    app.world_mut().write_message(AppExit::Success);
    app.update();
    let lines: Vec<String> = LINES
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .iter()
        .filter(|(target, text)| target == LOG_TARGET && text.starts_with("[OgBevy.Viz]"))
        .map(|(_, text)| text.clone())
        .collect();
    assert_eq!(lines.len(), 1, "{lines:?}");
    assert!(
        lines[0].contains("capacity_changes=0") && lines[0].contains("overflow_total=0"),
        "{}",
        lines[0]
    );

    done.store(true, Ordering::Release);
    authority.join().unwrap();
}
