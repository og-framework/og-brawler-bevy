// SPDX-License-Identifier: BUSL-1.1
// docs/BevyOgBrawler-rationale.md

use std::net::{Ipv4Addr, SocketAddrV4};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex, MutexGuard, Once, mpsc};
use std::thread;
use std::time::{Duration, Instant};

use bevy::prelude::*;
use bevy_og_brawler::{
    BrawlerEntities, BrawlerPeer, BrawlerPose, LOG_TARGET, LocalScriptedInputs, OgBrawlerPlugin,
    OgBrawlerSystems, PeerStatus,
};
use og_brawler::{LinkState, PeerConfig, Phase, Role, ScriptedInput};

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

fn plugin_lines_containing(needle: &str) -> Vec<String> {
    LINES
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .iter()
        .filter(|(target, text)| target == LOG_TARGET && text.contains(needle))
        .map(|(_, text)| text.clone())
        .collect()
}

fn app_with(config: PeerConfig) -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .add_plugins(OgBrawlerPlugin::new(config));
    app.finish();
    app.cleanup();
    app
}

fn update_for(app: &mut App, duration: Duration) {
    let end = Instant::now() + duration;
    while Instant::now() < end {
        thread::sleep(FRAME);
        app.update();
    }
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

fn status(app: &App) -> PeerStatus {
    app.world().resource::<PeerStatus>().clone()
}

fn brawlers(app: &mut App) -> Vec<(bevy_og_brawler::Brawler, BrawlerPose)> {
    let mut query = app
        .world_mut()
        .query::<(&bevy_og_brawler::Brawler, &BrawlerPose)>();
    let mut out: Vec<_> = query
        .iter(app.world())
        .map(|(brawler, pose)| (*brawler, *pose))
        .collect();
    out.sort_by_key(|(brawler, _)| brawler.sim_id);
    out
}

fn exit(app: &mut App) {
    app.world_mut().write_message(AppExit::Success);
    app.update();
}

fn authority_config(seed: u8) -> PeerConfig {
    PeerConfig::authority()
        .unwrap()
        .bind(SocketAddrV4::new(Ipv4Addr::LOCALHOST, 0))
        .build_identity_seed([seed; 32])
        .spawn_points(&[SPAWN])
}

#[test]
fn an_authority_app_starts_frames_and_stops_on_app_exit() {
    let _serial = serial();
    let mut app = app_with(authority_config(21));
    assert!(app.world().get_non_send::<BrawlerPeer>().is_some());
    assert_eq!(status(&app).phase, Phase::Opened);
    assert!(update_until(&mut app, Duration::from_secs(5), |app| {
        status(app).started()
    }));
    let started = status(&app);
    assert_eq!(started.role, Role::Authority);
    assert_ne!(started.bound_port, 0);
    update_for(&mut app, Duration::from_secs(1));
    let running = status(&app);
    assert!(running.counters.frames >= 50, "{:?}", running.counters);
    assert_eq!(running.error, None);
    assert!(brawlers(&mut app).is_empty());

    exit(&mut app);
    let stopped = status(&app);
    assert_eq!(stopped.phase, Phase::Stopped);
    assert_eq!(stopped.error, None);
    assert_eq!(
        plugin_lines_containing("[OgBevy.Peer] session started").len(),
        1
    );
    assert_eq!(
        plugin_lines_containing("[OgBevy.Peer] stopped role=Authority result=ok").len(),
        1
    );
}

#[test]
fn a_failed_open_is_the_status_error_and_no_peer_resource() {
    let _serial = serial();
    let mut holder = app_with(authority_config(22));
    let port = status(&holder).bound_port;
    let mut app = app_with(authority_config(22).bind_port(port));
    assert!(app.world().get_non_send::<BrawlerPeer>().is_none());
    assert_eq!(status(&app).error, Some(og_brawler::Error::OpenFailed));
    update_for(&mut app, Duration::from_millis(100));
    assert_eq!(status(&app).phase, Phase::Created);
    exit(&mut holder);
}

#[test]
fn a_client_app_drives_its_own_brawler_and_the_authority_sees_it_come_and_go() {
    let _serial = serial();
    let (port_tx, port_rx) = mpsc::channel();
    let done = Arc::new(AtomicBool::new(false));
    let authority_done = Arc::clone(&done);
    let authority = thread::spawn(move || {
        let mut app = app_with(authority_config(23));
        port_tx.send(status(&app).bound_port).unwrap();
        let mut seen = Vec::new();
        let deadline = Instant::now() + Duration::from_secs(30);
        while !authority_done.load(Ordering::Acquire) && Instant::now() < deadline {
            update_for(&mut app, FRAME);
            for (brawler, _) in brawlers(&mut app) {
                if !seen.contains(&brawler) {
                    seen.push(brawler);
                }
            }
        }
        update_until(&mut app, Duration::from_secs(5), |app| {
            status(app).counters.connections_left > 0 && brawlers(app).is_empty()
        });
        let remaining = brawlers(&mut app).len();
        let counters = status(&app).counters;
        exit(&mut app);
        (seen, remaining, counters)
    });

    let port = port_rx.recv_timeout(Duration::from_secs(10)).unwrap();
    let config = PeerConfig::client(SocketAddrV4::new(Ipv4Addr::LOCALHOST, port))
        .unwrap()
        .bind(SocketAddrV4::new(Ipv4Addr::LOCALHOST, 0))
        .build_identity_seed([23; 32])
        .spawn_points(&[SPAWN]);
    let mut client = app_with(config);
    assert!(update_until(&mut client, Duration::from_secs(10), |app| {
        status(app).started()
    }));
    let started = status(&client);
    assert_eq!(started.link_state, LinkState::Connected);
    let own = started
        .own_sim_id
        .expect("a started client knows its sim id");

    let at_spawn = |pose: &BrawlerPose| {
        pose.applied
            && (pose.world.x - f64::from(SPAWN[0])).abs() < 0.05
            && (pose.world.z - f64::from(SPAWN[2])).abs() < 0.05
    };
    assert!(update_until(&mut client, Duration::from_secs(5), |app| {
        brawlers(app)
            .iter()
            .any(|(brawler, pose)| brawler.sim_id == own && at_spawn(pose))
    }));
    let start = brawlers(&mut client)
        .into_iter()
        .find(|(brawler, _)| brawler.sim_id == own)
        .unwrap();
    assert!(start.0.is_local);
    assert_eq!(start.0.local_index, Some(0));
    let entity = client.world().resource::<BrawlerEntities>().get(own);
    assert!(entity.is_some());

    client
        .world_mut()
        .resource_mut::<LocalScriptedInputs>()
        .players[0] = Some(ScriptedInput {
        move_stick: [1.0, 0.0],
        move_direction_world: [1.0, 0.0, 0.0],
        aim_direction: [1.0, 0.0, 0.0],
        ..ScriptedInput::default()
    });
    update_for(&mut client, Duration::from_millis(1500));
    let (_, end) = brawlers(&mut client)
        .into_iter()
        .find(|(brawler, _)| brawler.sim_id == own)
        .unwrap();
    assert!(
        end.world.x - start.1.world.x > 0.5,
        "walked from {:?} to {end:?}",
        start.1
    );
    assert!(
        (end.world.z - start.1.world.z).abs() < 0.05,
        "walked from {:?} to {end:?}",
        start.1
    );
    assert_eq!(end.world, end.local.as_dvec3());
    assert_eq!(
        client.world().resource::<BrawlerEntities>().get(own),
        entity
    );
    assert_eq!(status(&client).error, None);

    exit(&mut client);
    assert_eq!(status(&client).phase, Phase::Stopped);
    drop(client);
    done.store(true, Ordering::Release);
    let (seen, remaining, counters) = authority.join().unwrap();
    assert!(
        seen.iter().any(|brawler| brawler.sim_id == own
            && !brawler.is_local
            && brawler.local_index.is_none()),
        "{seen:?}"
    );
    assert_eq!(remaining, 0);
    assert_eq!(counters.connections_joined, 1);
    assert_eq!(counters.connections_left, 1);
    assert_eq!(
        plugin_lines_containing(&format!(
            "[OgBevy.Brawler] spawned sim_id={own} local=1 local_index=0"
        ))
        .len(),
        1
    );
    assert_eq!(
        plugin_lines_containing(&format!(
            "[OgBevy.Brawler] spawned sim_id={own} local=0 local_index=none"
        ))
        .len(),
        1
    );
    assert_eq!(
        plugin_lines_containing(&format!("[OgBevy.Brawler] despawned sim_id={own}")).len(),
        1
    );
}

#[derive(Resource, Default, Debug)]
struct ScheduleProbe {
    frames_mark: u64,
    driven_updates: u32,
    advanced_in_pre_update: u32,
    missing_before_present: u32,
    missing_after_present: u32,
    exit_now: bool,
    exit_written: bool,
    phase_in_post_update: Option<Phase>,
}

fn driven(status: &PeerStatus) -> bool {
    matches!(status.phase, Phase::Opened | Phase::Started)
}

fn mark_before_frame(mut probe: ResMut<ScheduleProbe>, status: Res<PeerStatus>) {
    probe.frames_mark = status.counters.frames;
}

fn check_after_frame(mut probe: ResMut<ScheduleProbe>, status: Res<PeerStatus>) {
    if driven(&status) && probe.frames_mark > 0 {
        probe.driven_updates += 1;
        if status.counters.frames == probe.frames_mark + 1 {
            probe.advanced_in_pre_update += 1;
        }
    }
}

fn unspawned(
    peer: &Option<NonSend<BrawlerPeer>>,
    entities: &BrawlerEntities,
    status: &PeerStatus,
) -> bool {
    let Some(peer) = peer else {
        return false;
    };
    status.started()
        && peer
            .peer()
            .brawlers()
            .unwrap()
            .iter()
            .any(|entry| entities.get(entry.sim_id).is_none())
}

fn check_before_present(
    mut probe: ResMut<ScheduleProbe>,
    peer: Option<NonSend<BrawlerPeer>>,
    entities: Res<BrawlerEntities>,
    status: Res<PeerStatus>,
) {
    if unspawned(&peer, &entities, &status) {
        probe.missing_before_present += 1;
    }
}

fn check_after_present(
    mut probe: ResMut<ScheduleProbe>,
    peer: Option<NonSend<BrawlerPeer>>,
    entities: Res<BrawlerEntities>,
    status: Res<PeerStatus>,
) {
    if unspawned(&peer, &entities, &status) {
        probe.missing_after_present += 1;
    }
}

fn exit_from_update(mut probe: ResMut<ScheduleProbe>, mut exits: MessageWriter<AppExit>) {
    if probe.exit_now && !probe.exit_written {
        probe.exit_written = true;
        exits.write(AppExit::Success);
    }
}

fn phase_in_post_update(mut probe: ResMut<ScheduleProbe>, status: Res<PeerStatus>) {
    if probe.exit_written && probe.phase_in_post_update.is_none() {
        probe.phase_in_post_update = Some(status.phase);
    }
}

fn probe(app: &App) -> &ScheduleProbe {
    app.world().resource::<ScheduleProbe>()
}

#[test]
fn frame_runs_in_pre_update_present_in_update_and_stop_in_last() {
    let _serial = serial();
    let (port_tx, port_rx) = mpsc::channel();
    let done = Arc::new(AtomicBool::new(false));
    let authority_done = Arc::clone(&done);
    let authority = thread::spawn(move || {
        let mut app = app_with(authority_config(24));
        port_tx.send(status(&app).bound_port).unwrap();
        let deadline = Instant::now() + Duration::from_secs(30);
        while !authority_done.load(Ordering::Acquire) && Instant::now() < deadline {
            update_for(&mut app, FRAME);
        }
        exit(&mut app);
    });

    let port = port_rx.recv_timeout(Duration::from_secs(10)).unwrap();
    let config = PeerConfig::client(SocketAddrV4::new(Ipv4Addr::LOCALHOST, port))
        .unwrap()
        .bind(SocketAddrV4::new(Ipv4Addr::LOCALHOST, 0))
        .build_identity_seed([24; 32])
        .spawn_points(&[SPAWN]);
    let mut client = app_with(config);
    client
        .init_resource::<ScheduleProbe>()
        .add_systems(
            PreUpdate,
            (
                mark_before_frame.before(OgBrawlerSystems::Frame),
                check_after_frame.after(OgBrawlerSystems::Frame),
            ),
        )
        .add_systems(
            Update,
            (
                check_before_present.before(OgBrawlerSystems::Present),
                check_after_present.after(OgBrawlerSystems::Present),
                exit_from_update,
            ),
        )
        .add_systems(PostUpdate, phase_in_post_update);

    assert!(update_until(&mut client, Duration::from_secs(10), |app| {
        status(app).started()
    }));
    let own = status(&client)
        .own_sim_id
        .expect("a started client knows its sim id");
    assert!(update_until(&mut client, Duration::from_secs(5), |app| {
        brawlers(app)
            .iter()
            .any(|(brawler, _)| brawler.sim_id == own)
    }));
    update_for(&mut client, Duration::from_millis(300));

    let seen = probe(&client);
    assert!(seen.driven_updates >= 20, "{seen:?}");
    assert_eq!(seen.advanced_in_pre_update, seen.driven_updates, "{seen:?}");
    assert!(seen.missing_before_present >= 1, "{seen:?}");
    assert_eq!(seen.missing_after_present, 0, "{seen:?}");

    client.world_mut().resource_mut::<ScheduleProbe>().exit_now = true;
    client.update();
    let seen = probe(&client);
    assert!(seen.exit_written, "{seen:?}");
    assert_eq!(seen.phase_in_post_update, Some(Phase::Started), "{seen:?}");
    assert_eq!(status(&client).phase, Phase::Stopped);

    drop(client);
    done.store(true, Ordering::Release);
    authority.join().unwrap();
}
