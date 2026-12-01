// SPDX-License-Identifier: BUSL-1.1
// docs/Standin-rationale.md

mod args;
mod file_log;
mod script;

use std::fs;
use std::net::SocketAddrV4;
use std::path::{Path, PathBuf};
use std::process::ExitCode;
use std::time::{Duration, Instant};

use bevy::app::ScheduleRunnerPlugin;
use bevy::prelude::*;
use bevy_og_brawler::{
    Brawler, BrawlerPose, LocalBrawler, LocalScriptedInputs, OgBrawlerPlugin, OgBrawlerSystems,
    PeerStatus, RequestLocalPlayerJoin, RequestLocalPlayerLeave,
};
use og_brawler::{LinkState, PeerConfig, Role};

use crate::args::{Args, Mode, USAGE};
use crate::script::{Command, Script, input_of, tick_at};

const LOG_TARGET: &str = "standin";
const FRAME: Duration = Duration::from_millis(10);
const SPAWN_RADIUS: f32 = 3.0;
const SPAWN_HEIGHT: f32 = 1.2;
const POSE_EVERY_TICKS: u32 = 5;

const EXIT_USAGE: u8 = 2;
const EXIT_DISCONNECTED: u8 = 6;
const EXIT_PEER_ERROR: u8 = 4;
const EXIT_NOT_READY: u8 = 5;

#[derive(Resource)]
struct ScriptRun {
    script: Script,
    next: usize,
    epoch_file: Option<PathBuf>,
    epoch: Option<f64>,
    pose_tick: Option<u32>,
}

#[derive(Resource)]
struct Watch {
    launched: Instant,
    ready_timeout: Duration,
    ready: bool,
    own_seen: bool,
    exiting: bool,
}

fn spawn_points() -> [[f32; 3]; 8] {
    let mut points = [[0.0; 3]; 8];
    for (index, point) in points.iter_mut().enumerate() {
        let angle = core::f32::consts::TAU * index as f32 / 8.0;
        *point = [
            SPAWN_RADIUS * angle.cos(),
            SPAWN_HEIGHT,
            SPAWN_RADIUS * angle.sin(),
        ];
    }
    points
}

fn peer_config(args: &Args) -> og_brawler::Result<PeerConfig> {
    let config = match args.mode {
        Mode::Server { port } => PeerConfig::authority()?.bind(SocketAddrV4::new(args.bind, port)),
        Mode::Client { server } => {
            PeerConfig::client(server)?.bind(SocketAddrV4::new(args.bind, 0))
        }
        Mode::Info => unreachable!("the info mode builds no peer"),
    };
    let mut config = config
        .build_identity_seed(args.seed)
        .spawn_points(&spawn_points());
    if let Some(count) = args.max_players {
        config = config.max_players(count);
    }
    if let Some(count) = args.max_local_players {
        config = config.max_local_players_per_connection(count);
    }
    Ok(config)
}

fn read_epoch(path: &Path) -> Option<f64> {
    fs::read_to_string(path)
        .ok()?
        .trim()
        .parse::<f64>()
        .ok()
        .filter(|epoch| epoch.is_finite())
}

fn run_script(
    mut run: ResMut<ScriptRun>,
    status: Res<PeerStatus>,
    mut inputs: ResMut<LocalScriptedInputs>,
    mut joins: MessageWriter<RequestLocalPlayerJoin>,
    mut leaves: MessageWriter<RequestLocalPlayerLeave>,
    mut exits: MessageWriter<AppExit>,
) {
    if run.epoch.is_none() {
        run.epoch = match &run.epoch_file {
            Some(path) => read_epoch(path),
            None => status.started().then(file_log::unix_seconds),
        };
        if let Some(epoch) = run.epoch {
            log::info!(target: LOG_TARGET, "[Standin.Epoch] epoch={epoch:.6}");
        }
    }
    let Some(epoch) = run.epoch else {
        return;
    };
    let Some(tick) = tick_at(file_log::unix_seconds() - epoch) else {
        return;
    };
    while let Some(step) = run.script.steps().get(run.next).copied() {
        if step.tick > tick {
            break;
        }
        run.next += 1;
        log::info!(
            target: LOG_TARGET,
            "[Standin.Script] tick={tick} step_tick={} command={:?}",
            step.tick,
            step.command
        );
        match step.command {
            Command::Quit => {
                log::info!(target: LOG_TARGET, "[Standin.Quit] tick={tick}");
                exits.write(AppExit::Success);
            }
            Command::JoinLocal => {
                joins.write(RequestLocalPlayerJoin);
            }
            Command::LeaveLocal => {
                leaves.write(RequestLocalPlayerLeave);
            }
            command => {
                if let Some((local_index, input)) = input_of(command) {
                    inputs.players[usize::from(local_index)] = Some(input);
                }
            }
        }
    }
}

fn log_poses(
    mut run: ResMut<ScriptRun>,
    status: Res<PeerStatus>,
    brawlers: Query<(&Brawler, &BrawlerPose)>,
) {
    if status.role != Role::Authority || !status.started() {
        return;
    }
    let Some(epoch) = run.epoch else {
        return;
    };
    let Some(tick) = tick_at(file_log::unix_seconds() - epoch) else {
        return;
    };
    let bucket = tick - tick % POSE_EVERY_TICKS;
    if run.pose_tick == Some(bucket) {
        return;
    }
    run.pose_tick = Some(bucket);
    let mut listed: Vec<_> = brawlers.iter().filter(|(_, pose)| pose.applied).collect();
    listed.sort_by_key(|(brawler, _)| brawler.sim_id);
    for (brawler, pose) in listed {
        log::info!(
            target: LOG_TARGET,
            "[Standin.Pose] tick={tick} sim_id={} x={:.4} y={:.4} z={:.4}",
            brawler.sim_id,
            pose.world.x,
            pose.world.y,
            pose.world.z
        );
    }
}

fn exit_with(exits: &mut MessageWriter<AppExit>, watch: &mut Watch, code: u8, cause: &str) {
    if !watch.exiting {
        watch.exiting = true;
        log::error!(target: LOG_TARGET, "[Standin.Exit] code={code} cause={cause}");
        exits.write(AppExit::from_code(code));
    }
}

fn watch_peer(
    mut watch: ResMut<Watch>,
    status: Res<PeerStatus>,
    brawlers: Query<(&Brawler, &LocalBrawler)>,
    mut exits: MessageWriter<AppExit>,
) {
    let watch = &mut *watch;
    if let Some(error) = status.error {
        exit_with(
            &mut exits,
            watch,
            EXIT_PEER_ERROR,
            &format!("peer error {error}"),
        );
        return;
    }
    if status.role == Role::Client && status.link_state == LinkState::Disconnected {
        exit_with(
            &mut exits,
            watch,
            EXIT_DISCONNECTED,
            &format!(
                "disconnected reason={:?} phase={:?}",
                status.disconnect_reason, status.phase
            ),
        );
        return;
    }
    if !watch.ready {
        if status.started() {
            watch.ready = true;
            log::info!(
                target: LOG_TARGET,
                "[Standin.Ready] role={:?} port={} own_sim_id={} after={:.3}s",
                status.role,
                status.bound_port,
                status.own_sim_id.unwrap_or(0),
                watch.launched.elapsed().as_secs_f64()
            );
        } else if watch.launched.elapsed() > watch.ready_timeout {
            exit_with(
                &mut exits,
                watch,
                EXIT_NOT_READY,
                "the session did not start in time",
            );
        }
        return;
    }
    if !watch.own_seen
        && status.role == Role::Client
        && let Some((own, _)) = brawlers.iter().find(|(_, local)| local.local_index == 0)
    {
        watch.own_seen = true;
        log::info!(target: LOG_TARGET, "[Standin.Own] sim_id={} registered", own.sim_id);
    }
}

fn info() -> ExitCode {
    println!(
        "og-brawler-bevy standin: ABI version {}, backend {}",
        og_brawler::abi_version(),
        og_brawler::backend_token()
    );
    println!("{USAGE}");
    ExitCode::SUCCESS
}

fn main() -> ExitCode {
    let args = match Args::parse(std::env::args().skip(1)) {
        Ok(args) => args,
        Err(error) => {
            eprintln!("standin: {error}\n{USAGE}");
            return ExitCode::from(EXIT_USAGE);
        }
    };
    if args.mode == Mode::Info {
        return info();
    }
    let script = match &args.script {
        Some(path) => match fs::read_to_string(path)
            .map_err(|error| format!("{}: {error}", path.display()))
            .and_then(|text| Script::parse(&text))
        {
            Ok(script) => script,
            Err(error) => {
                eprintln!("standin: {error}");
                return ExitCode::from(EXIT_USAGE);
            }
        },
        None => Script::default(),
    };
    let log_path = Path::new("runs")
        .join(&args.tag)
        .join(format!("{}.log", args.role));
    if let Err(error) = file_log::install(&log_path) {
        eprintln!("standin: the log file {error}");
        return ExitCode::from(EXIT_USAGE);
    }
    log::info!(
        target: LOG_TARGET,
        "[Standin.Start] role={} mode={:?} bind={} seed={:02x}{:02x}.. max_players={} max_local_players={} script_steps={} pid={} args={:?}",
        args.role,
        args.mode,
        args.bind,
        args.seed[0],
        args.seed[1],
        args.max_players.map_or_else(|| "default".to_owned(), |count| count.to_string()),
        args.max_local_players
            .map_or_else(|| "default".to_owned(), |count| count.to_string()),
        script.steps().len(),
        std::process::id(),
        std::env::args().skip(1).collect::<Vec<_>>()
    );
    let config = match peer_config(&args) {
        Ok(config) => config,
        Err(error) => {
            log::error!(target: LOG_TARGET, "[Standin.Exit] code={EXIT_PEER_ERROR} cause=config {error}");
            log::logger().flush();
            return ExitCode::from(EXIT_PEER_ERROR);
        }
    };

    let mut app = App::new();
    app.add_plugins(MinimalPlugins.set(ScheduleRunnerPlugin::run_loop(FRAME)))
        .add_plugins(OgBrawlerPlugin::new(config))
        .insert_resource(ScriptRun {
            script,
            next: 0,
            epoch_file: args.epoch_file.clone(),
            epoch: None,
            pose_tick: None,
        })
        .insert_resource(Watch {
            launched: Instant::now(),
            ready_timeout: args.ready_timeout,
            ready: false,
            own_seen: false,
            exiting: false,
        })
        .add_systems(First, run_script)
        .add_systems(
            Update,
            (watch_peer, log_poses).after(OgBrawlerSystems::Present),
        );
    let exit = app.run();
    drop(app);
    let code = match exit {
        AppExit::Success => 0,
        AppExit::Error(code) => code.get(),
    };
    log::info!(target: LOG_TARGET, "[Standin.End] exit={code}");
    log::logger().flush();
    ExitCode::from(code)
}
