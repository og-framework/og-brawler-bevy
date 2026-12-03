// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCrates-rationale.md

use std::net::{Ipv4Addr, SocketAddrV4, UdpSocket};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex, MutexGuard, Once, mpsc};
use std::thread;
use std::time::{Duration, Instant};

use og_brawler::{
    Error, LOG_TARGET, LinkState, LocalPlayerOp, LocalPlayerState, Peer, PeerConfig, Phase, Role,
    ScriptedInput, drain_log, log_lines_dropped,
};

struct Captured {
    level: log::Level,
    target: String,
    text: String,
}

struct Capture;

static LINES: Mutex<Vec<Captured>> = Mutex::new(Vec::new());
static CAPTURE: Capture = Capture;

impl log::Log for Capture {
    fn enabled(&self, _metadata: &log::Metadata<'_>) -> bool {
        true
    }

    fn log(&self, record: &log::Record<'_>) {
        LINES.lock().unwrap().push(Captured {
            level: record.level(),
            target: record.target().to_string(),
            text: record.args().to_string(),
        });
    }

    fn flush(&self) {}
}

fn capture() {
    static INIT: Once = Once::new();
    INIT.call_once(|| {
        log::set_logger(&CAPTURE).unwrap();
        log::set_max_level(log::LevelFilter::Info);
    });
}

fn serial() -> MutexGuard<'static, ()> {
    static SERIAL: Mutex<()> = Mutex::new(());
    SERIAL.lock().unwrap_or_else(|e| e.into_inner())
}

fn cpp_lines_containing(needle: &str) -> Vec<(log::Level, String)> {
    LINES
        .lock()
        .unwrap()
        .iter()
        .filter(|line| line.target == LOG_TARGET && line.text.contains(needle))
        .map(|line| (line.level, line.text.clone()))
        .collect()
}

const FRAME: Duration = Duration::from_micros(16_667);

fn frame_for(peer: &mut Peer, span: Duration) -> u64 {
    let start = Instant::now();
    let mut last = start;
    let mut frames = 0;
    while start.elapsed() < span {
        thread::sleep(FRAME);
        let now = Instant::now();
        peer.frame(now - last).unwrap();
        last = now;
        frames += 1;
    }
    frames
}

const SPAWN: [f32; 3] = [3.0, 1.2, -3.0];

fn authority_config(seed: u8) -> PeerConfig {
    PeerConfig::authority()
        .unwrap()
        .bind_port(0)
        .build_identity_seed([seed; 32])
}

#[test]
fn an_authority_starts_frames_two_seconds_and_stops_and_its_lines_arrive_through_log() {
    let _serial = serial();
    capture();
    drain_log();
    LINES.lock().unwrap().clear();
    let mut peer = Peer::create(&authority_config(11)).unwrap();
    assert_eq!(peer.role(), Role::Authority);
    assert_eq!(peer.info().unwrap().phase, Phase::Created);

    peer.open().unwrap();
    let opened = peer.info().unwrap();
    assert_eq!(opened.phase, Phase::Opened);
    assert_ne!(opened.bound_port, 0);

    peer.start_session().unwrap();
    assert_eq!(peer.info().unwrap().phase, Phase::Started);

    let frames = frame_for(&mut peer, Duration::from_secs(2));
    assert!(frames >= 100, "{frames} frames in 2 s");
    assert_eq!(peer.counters().unwrap().frames, frames);
    assert_eq!(peer.anchor().unwrap(), [0.0; 3]);
    assert!(peer.brawlers().unwrap().is_empty());

    peer.stop().unwrap();
    assert_eq!(peer.info().unwrap().phase, Phase::Stopped);
    assert_eq!(peer.start_session(), Err(Error::AlreadyStarted));
    drop(peer);
    drain_log();

    for tag in [
        "[SimHost.Mode]",
        "[SimNet.Host]",
        "[LatencyKnobs]",
        "[ClockSource.Config]",
        "[SimHost.Frame]",
        "[SimHost.Backend] backend=jolt fingerprint=da3fb8fcd6728b59",
    ] {
        assert!(
            !cpp_lines_containing(tag).is_empty(),
            "no C++ line with {tag} reached log"
        );
    }
    let seeds =
        cpp_lines_containing("[Ringout.spawnPoints] seeded from the host: 0 placement(s) given");
    assert!(!seeds.is_empty(), "no seed line reached log");
    assert!(
        seeds
            .iter()
            .all(|(level, text)| *level == log::Level::Warn && text.starts_with("[Warning]"))
    );
    assert_eq!(log_lines_dropped(), 0);
}

#[test]
fn the_authority_refuses_scripted_input() {
    let _serial = serial();
    let mut peer = Peer::create(&authority_config(12)).unwrap();
    peer.open().unwrap();
    peer.start_session().unwrap();
    assert_eq!(
        peer.set_scripted_input(0, &ScriptedInput::default()),
        Err(Error::WrongRole)
    );
}

#[test]
fn drop_stops_and_destroys_a_running_peer() {
    let _serial = serial();
    let mut peer = Peer::create(&authority_config(13)).unwrap();
    peer.open().unwrap();
    peer.start_session().unwrap();
    frame_for(&mut peer, Duration::from_millis(200));
    let port = peer.info().unwrap().bound_port;

    let mut second = Peer::create(&authority_config(13).bind_port(port)).unwrap();
    assert_eq!(second.open(), Err(Error::OpenFailed));
    drop(second);
    assert!(UdpSocket::bind(SocketAddrV4::new(Ipv4Addr::UNSPECIFIED, port)).is_err());

    drop(peer);

    let socket = UdpSocket::bind(SocketAddrV4::new(Ipv4Addr::UNSPECIFIED, port));
    assert!(socket.is_ok(), "port {port} is still bound after drop");
    drop(socket);
    let mut third = Peer::create(&authority_config(13).bind_port(port)).unwrap();
    third.open().unwrap();
}

#[test]
fn a_client_joins_an_authority_and_drives_its_brawler() {
    let _serial = serial();
    let (port_tx, port_rx) = mpsc::channel();
    let done = Arc::new(AtomicBool::new(false));
    let authority_done = Arc::clone(&done);
    let authority = thread::spawn(move || {
        let mut peer = Peer::create(&authority_config(14).spawn_points(&[SPAWN])).unwrap();
        peer.open().unwrap();
        peer.start_session().unwrap();
        port_tx.send(peer.info().unwrap().bound_port).unwrap();
        let mut seen = Vec::new();
        let deadline = Instant::now() + Duration::from_secs(30);
        while !authority_done.load(Ordering::Acquire) && Instant::now() < deadline {
            frame_for(&mut peer, FRAME);
            for brawler in peer.brawlers().unwrap() {
                if !seen.contains(&brawler) {
                    seen.push(brawler);
                }
            }
        }
        let left_deadline = Instant::now() + Duration::from_secs(5);
        while peer.counters().unwrap().connections_left == 0 && Instant::now() < left_deadline {
            frame_for(&mut peer, FRAME);
        }
        (peer.counters().unwrap(), seen, peer.brawlers().unwrap())
    });

    let port = port_rx.recv_timeout(Duration::from_secs(10)).unwrap();
    let server = SocketAddrV4::new(Ipv4Addr::LOCALHOST, port);
    let config = PeerConfig::client(server)
        .unwrap()
        .build_identity_seed([14; 32])
        .spawn_points(&[SPAWN]);
    let mut client = Peer::create(&config).unwrap();
    assert_eq!(client.role(), Role::Client);
    client.open().unwrap();

    let deadline = Instant::now() + Duration::from_secs(10);
    loop {
        frame_for(&mut client, FRAME);
        match client.start_session() {
            Ok(()) => break,
            Err(Error::NotReady) => {
                assert!(Instant::now() < deadline, "the client never became ready")
            }
            Err(other) => panic!("start_session: {other}"),
        }
    }
    let info = client.info().unwrap();
    assert_eq!(info.link_state, LinkState::Connected);
    let own = info.own_sim_id.expect("a started client knows its sim id");

    let own_pose = |client: &Peer| {
        client
            .poses()
            .unwrap()
            .into_iter()
            .find(|p| p.sim_id == own && p.applied)
    };
    let at_spawn = |x: f64, z: f64| {
        (x - f64::from(SPAWN[0])).abs() < 0.05 && (z - f64::from(SPAWN[2])).abs() < 0.05
    };
    let spawn_deadline = Instant::now() + Duration::from_secs(5);
    let start = loop {
        frame_for(&mut client, FRAME);
        if let Some(pose) = own_pose(&client).filter(|p| at_spawn(p.world[0], p.world[2])) {
            break pose;
        }
        assert!(
            Instant::now() < spawn_deadline,
            "the own brawler never stood at its spawn point"
        );
    };

    let walk = ScriptedInput {
        move_stick: [1.0, 0.0],
        move_direction_world: [1.0, 0.0, 0.0],
        aim_direction: [1.0, 0.0, 0.0],
        ..ScriptedInput::default()
    };
    let walk_end = Instant::now() + Duration::from_millis(1500);
    while Instant::now() < walk_end {
        client.set_scripted_input(0, &walk).unwrap();
        frame_for(&mut client, FRAME);
    }
    let end = own_pose(&client).expect("an applied pose");
    let list = client.draw_list().unwrap();
    assert!(list.frame > 0 && list.brawler_count >= 1, "{list:?}");
    assert!(
        !list.lines.is_empty() && !list.commands.is_empty(),
        "{list:?}"
    );
    assert_eq!(list.overflow_total, 0);
    assert!(
        list.commands
            .iter()
            .all(|command| og_brawler::VizOp::from_raw(command.op).is_some())
    );
    assert!(list.commands.iter().any(|command| command.owner == own));

    let brawlers = client.brawlers().unwrap();
    let mine = brawlers
        .iter()
        .find(|b| b.sim_id == own)
        .expect("the own brawler is registered");
    assert!(mine.is_local);
    assert_eq!(mine.local_index, Some(0));
    assert!(
        end.world[0] - start.world[0] > 0.5,
        "walked from {start:?} to {end:?}"
    );
    assert!(
        (end.world[2] - start.world[2]).abs() < 0.05,
        "walked from {start:?} to {end:?}"
    );
    for axis in 0..3 {
        assert_eq!(end.world[axis], f64::from(end.local[axis]));
    }

    drop(client);
    done.store(true, Ordering::Release);
    let (counters, seen, remaining) = authority.join().unwrap();
    assert_eq!(counters.connections_joined, 1);
    assert_eq!(counters.connections_left, 1);
    assert!(
        seen.iter()
            .any(|b| b.sim_id == own && !b.is_local && b.local_index.is_none())
    );
    assert!(remaining.is_empty(), "{remaining:?}");
}

#[test]
fn the_local_player_calls_refuse_by_role_and_by_phase() {
    let _serial = serial();
    let mut authority = Peer::create(&authority_config(15)).unwrap();
    assert_eq!(authority.local_player_join(), Err(Error::WrongRole));
    assert_eq!(authority.local_player_leave(), Err(Error::WrongRole));
    assert_eq!(
        authority.local_player_request(LocalPlayerOp::Join, 1),
        Err(Error::WrongRole)
    );
    assert_eq!(authority.local_players(), Err(Error::WrongRole));
    assert_eq!(authority.local_player_notice(), Err(Error::WrongRole));

    let server = SocketAddrV4::new(Ipv4Addr::LOCALHOST, 1);
    let mut client = Peer::create(&PeerConfig::client(server).unwrap()).unwrap();
    assert_eq!(client.local_player_join(), Err(Error::BadState));
    assert_eq!(
        client.local_player_request(LocalPlayerOp::Leave, 4),
        Err(Error::InvalidArgument)
    );
    let players = client.local_players().unwrap();
    assert_eq!(players.len(), 4);
    for (index, player) in (0u8..).zip(&players) {
        assert_eq!(player.local_index, index);
        assert_eq!(player.state, LocalPlayerState::Absent);
        assert_eq!(player.sim_id, None);
        assert_eq!(player.last_refusal, None);
    }
    assert_eq!(client.local_player_notice(), Ok(None));
    client.open().unwrap();
    assert_eq!(client.local_player_join(), Err(Error::NotConnected));
}

fn frame_until(peer: &mut Peer, what: &str, mut done: impl FnMut(&Peer) -> bool) {
    let deadline = Instant::now() + Duration::from_secs(15);
    while !done(peer) {
        assert!(Instant::now() < deadline, "timed out waiting for {what}");
        frame_for(peer, FRAME);
    }
}

fn state_of(peer: &Peer, index: usize) -> LocalPlayerState {
    peer.local_players().unwrap()[index].state
}

#[test]
fn a_client_adds_and_removes_local_players_through_rust() {
    let _serial = serial();
    let (port_tx, port_rx) = mpsc::channel();
    let done = Arc::new(AtomicBool::new(false));
    let authority_done = Arc::clone(&done);
    let authority = thread::spawn(move || {
        let mut peer = Peer::create(&authority_config(16).spawn_points(&[SPAWN])).unwrap();
        peer.open().unwrap();
        peer.start_session().unwrap();
        port_tx.send(peer.info().unwrap().bound_port).unwrap();
        let mut fewest_free = u32::MAX;
        let deadline = Instant::now() + Duration::from_secs(60);
        while !authority_done.load(Ordering::Acquire) && Instant::now() < deadline {
            frame_for(&mut peer, FRAME);
            fewest_free = fewest_free.min(peer.counters().unwrap().seats_free);
        }
        fewest_free
    });

    let port = port_rx.recv_timeout(Duration::from_secs(10)).unwrap();
    let config = PeerConfig::client(SocketAddrV4::new(Ipv4Addr::LOCALHOST, port))
        .unwrap()
        .build_identity_seed([16; 32])
        .spawn_points(&[SPAWN]);
    let mut client = Peer::create(&config).unwrap();
    client.open().unwrap();
    let deadline = Instant::now() + Duration::from_secs(10);
    loop {
        frame_for(&mut client, FRAME);
        match client.start_session() {
            Ok(()) => break,
            Err(Error::NotReady) => assert!(Instant::now() < deadline, "never ready"),
            Err(other) => panic!("start_session: {other}"),
        }
    }

    assert_eq!(client.local_player_join(), Ok(1));
    client.local_player_request(LocalPlayerOp::Join, 2).unwrap();
    frame_until(&mut client, "players 1 and 2 live", |peer| {
        state_of(peer, 1) == LocalPlayerState::Live && state_of(peer, 2) == LocalPlayerState::Live
    });
    frame_until(&mut client, "three local brawlers", |peer| {
        peer.brawlers()
            .unwrap()
            .iter()
            .filter(|b| b.is_local)
            .count()
            == 3
    });
    let mut indices: Vec<Option<u8>> = client
        .brawlers()
        .unwrap()
        .iter()
        .filter(|b| b.is_local)
        .map(|b| b.local_index)
        .collect();
    indices.sort();
    assert_eq!(indices, [Some(0), Some(1), Some(2)]);
    client
        .set_scripted_input(2, &ScriptedInput::default())
        .unwrap();
    client
        .set_scripted_input(3, &ScriptedInput::default())
        .unwrap();
    assert_eq!(client.counters().unwrap().local_inputs_dropped, 1);

    assert_eq!(client.local_player_leave(), Ok(2));
    client
        .local_player_request(LocalPlayerOp::Leave, 1)
        .unwrap();
    frame_until(&mut client, "players 1 and 2 absent", |peer| {
        state_of(peer, 1) == LocalPlayerState::Absent
            && state_of(peer, 2) == LocalPlayerState::Absent
    });
    frame_until(&mut client, "one local brawler", |peer| {
        peer.brawlers()
            .unwrap()
            .iter()
            .filter(|b| b.is_local)
            .count()
            == 1
    });
    let counters = client.counters().unwrap();
    assert_eq!(counters.local_player_requests, 4);
    assert_eq!(counters.local_player_refusals, 0);
    assert_eq!(client.local_player_notice(), Ok(None));

    drop(client);
    done.store(true, Ordering::Release);
    let fewest_free = authority.join().unwrap();
    assert_eq!(fewest_free, 5);
}
