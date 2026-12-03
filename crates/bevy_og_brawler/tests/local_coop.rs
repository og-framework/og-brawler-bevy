// SPDX-License-Identifier: BUSL-1.1
// docs/BevyOgBrawler-rationale.md

use std::collections::{BTreeMap, BTreeSet};
use std::net::{Ipv4Addr, SocketAddrV4};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex, MutexGuard, Once, mpsc};
use std::thread;
use std::time::{Duration, Instant};

use bevy::prelude::*;
use bevy_og_brawler::{
    Brawler, BrawlerEntities, BrawlerPose, LOG_TARGET, LocalBrawler, LocalPlayers,
    LocalScriptedInputs, OgBrawlerPlugin, PeerStatus, RequestLocalPlayerJoin,
    RequestLocalPlayerLeave,
};
use og_brawler::{LocalPlayerState, PeerConfig, Phase, ScriptedInput};

const FRAME: Duration = Duration::from_millis(10);
const SPAWNS: [[f32; 3]; 2] = [[3.0, 1.2, -3.0], [-3.0, 1.2, 3.0]];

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

fn lines_containing(target: &str, needle: &str) -> Vec<String> {
    LINES
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .iter()
        .filter(|(line_target, text)| line_target == target && text.contains(needle))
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

fn status(app: &App) -> PeerStatus {
    app.world().resource::<PeerStatus>().clone()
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
        .spawn_points(&SPAWNS)
}

/// Every entity's tags as seen after each update: (sim id, is_local, local_index, LocalBrawler's index).
type Tags = (u32, bool, Option<u8>, Option<u8>);

#[derive(Default)]
struct Watch {
    tags: BTreeMap<Entity, BTreeSet<Tags>>,
    index1_states: Vec<LocalPlayerState>,
}

impl Watch {
    fn observe(&mut self, app: &mut App) {
        let mut query = app
            .world_mut()
            .query::<(Entity, &Brawler, Option<&LocalBrawler>)>();
        for (entity, brawler, local) in query.iter(app.world()) {
            self.tags.entry(entity).or_default().insert((
                brawler.sim_id,
                brawler.is_local,
                brawler.local_index,
                local.map(|local| local.local_index),
            ));
        }
        let state = app
            .world()
            .resource::<LocalPlayers>()
            .get(1)
            .map(|player| player.state);
        if let Some(state) = state
            && self.index1_states.last() != Some(&state)
        {
            self.index1_states.push(state);
        }
    }
}

fn step_until(
    app: &mut App,
    watch: &mut Watch,
    limit: Duration,
    mut done: impl FnMut(&mut App) -> bool,
) -> bool {
    let end = Instant::now() + limit;
    while Instant::now() < end {
        thread::sleep(FRAME);
        app.update();
        watch.observe(app);
        if done(app) {
            return true;
        }
    }
    false
}

fn pose_of(app: &mut App, sim_id: u32) -> Option<BrawlerPose> {
    let mut query = app.world_mut().query::<(&Brawler, &BrawlerPose)>();
    query
        .iter(app.world())
        .find(|(brawler, _)| brawler.sim_id == sim_id)
        .map(|(_, pose)| *pose)
}

fn local_brawler(app: &mut App, local_index: u8) -> Option<u32> {
    let mut query = app.world_mut().query::<(&Brawler, &LocalBrawler)>();
    query
        .iter(app.world())
        .find(|(_, local)| local.local_index == local_index)
        .map(|(brawler, _)| brawler.sim_id)
}

#[test]
fn a_second_local_player_joins_walks_on_its_own_input_and_leaves_and_no_entity_changes_its_tags() {
    let _serial = serial();
    let (port_tx, port_rx) = mpsc::channel();
    let done = Arc::new(AtomicBool::new(false));
    let authority_done = Arc::clone(&done);
    let authority = thread::spawn(move || {
        let mut app = app_with(authority_config(55));
        port_tx.send(status(&app).bound_port).unwrap();
        let mut seen = BTreeSet::new();
        let deadline = Instant::now() + Duration::from_secs(60);
        while !authority_done.load(Ordering::Acquire) && Instant::now() < deadline {
            thread::sleep(FRAME);
            app.update();
            let mut query = app.world_mut().query::<&Brawler>();
            for brawler in query.iter(app.world()) {
                seen.insert((brawler.sim_id, brawler.is_local, brawler.local_index));
            }
        }
        let error = status(&app).error;
        exit(&mut app);
        (seen, error)
    });

    let port = port_rx.recv_timeout(Duration::from_secs(10)).unwrap();
    let config = PeerConfig::client(SocketAddrV4::new(Ipv4Addr::LOCALHOST, port))
        .unwrap()
        .bind(SocketAddrV4::new(Ipv4Addr::LOCALHOST, 0))
        .build_identity_seed([55; 32])
        .spawn_points(&SPAWNS);
    let mut client = app_with(config);
    let mut watch = Watch::default();
    assert!(step_until(
        &mut client,
        &mut watch,
        Duration::from_secs(10),
        |app| status(app).started() && local_brawler(app, 0).is_some()
    ));
    let own = status(&client).own_sim_id.unwrap();
    assert_eq!(local_brawler(&mut client, 0), Some(own));
    assert_eq!(
        client
            .world()
            .resource::<LocalPlayers>()
            .get(0)
            .map(|p| p.state),
        Some(LocalPlayerState::Live)
    );

    let at_spawn = |pose: &BrawlerPose| {
        pose.applied
            && (pose.world.x - f64::from(SPAWNS[0][0])).abs() < 0.05
            && (pose.world.z - f64::from(SPAWNS[0][2])).abs() < 0.05
    };
    assert!(step_until(
        &mut client,
        &mut watch,
        Duration::from_secs(5),
        |app| pose_of(app, own).is_some_and(|pose| at_spawn(&pose))
    ));

    client.world_mut().write_message(RequestLocalPlayerJoin);
    assert!(step_until(
        &mut client,
        &mut watch,
        Duration::from_secs(10),
        |app| {
            local_brawler(app, 1).is_some()
                && app
                    .world()
                    .resource::<LocalPlayers>()
                    .get(1)
                    .is_some_and(|player| player.state == LocalPlayerState::Live)
        }
    ));
    let joiner = local_brawler(&mut client, 1).unwrap();
    assert_ne!(joiner, own);
    assert_eq!(
        client
            .world()
            .resource::<LocalPlayers>()
            .get(1)
            .and_then(|player| player.sim_id),
        Some(joiner)
    );
    let mut first_applied = None;
    let mut frames_to_beside = 0u32;
    let mut primary_heights: Vec<f64> = Vec::new();
    assert!(step_until(
        &mut client,
        &mut watch,
        Duration::from_secs(5),
        |app| {
            frames_to_beside += 1;
            let pose = pose_of(app, joiner).filter(|pose| pose.applied);
            if first_applied.is_none() {
                first_applied = pose;
            }
            let primary = pose_of(app, own);
            if let Some(primary) = primary.filter(|primary| primary.applied) {
                primary_heights.push(primary.world.y);
            }
            let recent = &primary_heights[primary_heights.len().saturating_sub(5)..];
            let (low, high) = recent.iter().fold((f64::MAX, f64::MIN), |(low, high), &y| {
                (low.min(y), high.max(y))
            });
            let primary_at_rest = recent.len() == 5 && high - low < 0.001;
            pose.zip(primary).is_some_and(|(pose, primary)| {
                let apart = (pose.world - primary.world).length();
                at_spawn(&primary)
                    && primary_at_rest
                    && pose.world.y >= 1.05
                    && (1.0..2.0).contains(&apart)
            })
        }
    ));
    let start = pose_of(&mut client, joiner).unwrap();
    let primary_start = pose_of(&mut client, own).unwrap();
    client
        .world_mut()
        .resource_mut::<LocalScriptedInputs>()
        .players[1] = Some(ScriptedInput {
        move_stick: [0.0, -1.0],
        move_direction_world: [0.0, 0.0, 1.0],
        aim_direction: [0.0, 0.0, 1.0],
        ..ScriptedInput::default()
    });
    let walked = Instant::now() + Duration::from_millis(1500);
    step_until(&mut client, &mut watch, Duration::from_secs(2), |_| {
        Instant::now() >= walked
    });
    client
        .world_mut()
        .resource_mut::<LocalScriptedInputs>()
        .players[1] = None;
    let end = pose_of(&mut client, joiner).unwrap();
    let primary_end = pose_of(&mut client, own).unwrap();
    assert!(
        end.world.z - start.world.z > 0.5,
        "the joiner walked from {start:?} to {end:?}"
    );
    assert!(
        (primary_end.world - primary_start.world).length() < 0.05,
        "the primary, given no input, moved from {primary_start:?} to {primary_end:?}"
    );

    client.world_mut().write_message(RequestLocalPlayerLeave);
    assert!(step_until(
        &mut client,
        &mut watch,
        Duration::from_secs(10),
        |app| {
            app.world()
                .resource::<BrawlerEntities>()
                .get(joiner)
                .is_none()
                && app
                    .world()
                    .resource::<LocalPlayers>()
                    .get(1)
                    .is_some_and(|player| player.state == LocalPlayerState::Absent)
        }
    ));
    step_until(&mut client, &mut watch, Duration::from_millis(300), |_| {
        false
    });
    assert_eq!(status(&client).error, None);
    exit(&mut client);
    assert_eq!(status(&client).phase, Phase::Stopped);
    drop(client);
    done.store(true, Ordering::Release);
    let (seen, authority_error) = authority.join().unwrap();
    assert_eq!(authority_error, None);

    for (entity, tags) in &watch.tags {
        assert_eq!(tags.len(), 1, "{entity:?} changed its tags: {tags:?}");
    }
    let joiner_tags: Vec<_> = watch
        .tags
        .values()
        .flatten()
        .filter(|tags| tags.0 == joiner)
        .collect();
    assert_eq!(joiner_tags, [&(joiner, true, Some(1), Some(1))]);
    assert_eq!(
        watch.index1_states.first(),
        Some(&LocalPlayerState::Absent),
        "{:?}",
        watch.index1_states
    );
    assert!(
        watch
            .index1_states
            .windows(2)
            .any(|pair| pair == [LocalPlayerState::Requested, LocalPlayerState::Live]),
        "{:?}",
        watch.index1_states
    );
    assert_eq!(
        watch.index1_states.last(),
        Some(&LocalPlayerState::Absent),
        "{:?}",
        watch.index1_states
    );
    assert!(seen.contains(&(joiner, false, None)), "{seen:?}");
    assert_eq!(
        lines_containing(LOG_TARGET, "[OgBevy.LocalPlayer] request op=Join index=1").len(),
        1
    );
    assert_eq!(
        lines_containing(LOG_TARGET, "[OgBevy.LocalPlayer] request op=Leave index=1").len(),
        1
    );
    assert_eq!(
        lines_containing(
            LOG_TARGET,
            &format!("[OgBevy.Brawler] spawned sim_id={joiner} local=1 local_index=1")
        )
        .len(),
        1
    );
    eprintln!(
        "joiner's first applied pose {first_applied:?}, beside the primary after {frames_to_beside} frame(s); \
         index 1 states {:?}; listed-otherwise lines {:?}",
        watch.index1_states,
        lines_containing(LOG_TARGET, "[OgBevy.Brawler] listed")
    );
}

#[test]
fn a_request_on_an_authority_is_logged_and_is_not_a_peer_error() {
    let _serial = serial();
    let mut app = app_with(authority_config(56));
    let end = Instant::now() + Duration::from_secs(5);
    while !status(&app).started() && Instant::now() < end {
        thread::sleep(FRAME);
        app.update();
    }
    assert!(status(&app).started());
    app.world_mut().write_message(RequestLocalPlayerJoin);
    app.world_mut().write_message(RequestLocalPlayerLeave);
    app.update();
    app.update();
    assert_eq!(status(&app).error, None);
    assert_eq!(app.world().resource::<LocalPlayers>().iter().count(), 0);
    assert_eq!(
        lines_containing(LOG_TARGET, "[OgBevy.LocalPlayer] request op=Join not sent").len(),
        1
    );
    assert_eq!(
        lines_containing(LOG_TARGET, "[OgBevy.LocalPlayer] request op=Leave not sent").len(),
        1
    );
    exit(&mut app);
}
