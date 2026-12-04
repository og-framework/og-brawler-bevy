// SPDX-License-Identifier: BUSL-1.1
// docs/Standin-rationale.md

mod anatomy;
mod args;
mod delayed;
mod devices;
mod file_log;
mod script;
mod windowed;

use std::fs;
use std::net::SocketAddrV4;
use std::path::{Path, PathBuf};
use std::process::ExitCode;
use std::sync::Arc;
use std::sync::atomic::{AtomicBool, Ordering};
use std::time::{Duration, Instant};

use bevy::app::ScheduleRunnerPlugin;
use bevy::ecs::system::SystemParam;
use bevy::prelude::*;
use bevy_og_brawler::{
    Brawler, BrawlerPose, BrawlerTerrain, LocalBrawler, LocalScriptedInputs, OgBrawlerPlugin,
    OgBrawlerSystems, PeerCommand, PeerStatus, RequestLocalPlayerJoin, RequestLocalPlayerLeave,
};
use og_brawler::{LinkState, PeerConfig, Role, WorldConfig};
use og_terrain::{ChunkCoord, SeededTerrain, TerrainProvider, WorldManifest};

use crate::args::{Args, MAX_PRELOAD_TARGETS, Mode, USAGE};
use crate::script::{Command, Script, input_of, tick_at};

const LOG_TARGET: &str = "standin";
const FRAME: Duration = Duration::from_millis(10);
const SPAWN_SLOTS: usize = 8;
const SPAWN_RADIUS: f32 = 3.0;
const SPAWN_HEIGHT: f32 = 1.2;
const POSE_EVERY_TICKS: u32 = 5;

const _: () = assert!(MAX_PRELOAD_TARGETS == SPAWN_SLOTS - 1);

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

fn spawn_points() -> [[f32; 3]; SPAWN_SLOTS] {
    let mut points = [[0.0; 3]; SPAWN_SLOTS];
    for (index, point) in points.iter_mut().enumerate() {
        let angle = core::f32::consts::TAU * index as f32 / SPAWN_SLOTS as f32;
        *point = [
            SPAWN_RADIUS * angle.cos(),
            SPAWN_HEIGHT,
            SPAWN_RADIUS * angle.sin(),
        ];
    }
    points
}

fn terrain_spawn_points(centre: [f64; 2], targets: &[[f64; 2]]) -> [[f64; 2]; SPAWN_SLOTS] {
    let mut points = [[0.0; 2]; SPAWN_SLOTS];
    for (point, [x, _, z]) in points.iter_mut().zip(spawn_points()) {
        *point = [centre[0] + f64::from(x), centre[1] + f64::from(z)];
    }
    for (point, target) in points[1..].iter_mut().zip(targets) {
        *point = *target;
    }
    points
}

fn terrain_world(
    seed: u64,
    anchor: [f64; 3],
    anchor_range: Option<f32>,
    grid_k: Option<u32>,
) -> og_brawler::Result<(SeededTerrain, WorldConfig)> {
    let terrain = SeededTerrain::new(seed).map_err(|_| og_brawler::Error::InvalidArgument)?;
    let golden = terrain.chunk(ChunkCoord::ORIGIN).content_hash();
    let mut manifest = WorldManifest::new(&terrain, anchor, golden);
    if let Some(k) = grid_k {
        manifest.slots.grid_k = k;
    }
    let world = WorldConfig::from_manifest(&manifest)?;
    let world = match anchor_range {
        Some(metres) => world.anchor_range_metres(metres),
        None => world,
    };
    Ok((terrain, world))
}

fn peer_config(args: &Args) -> og_brawler::Result<(PeerConfig, Option<SeededTerrain>)> {
    let config = match args.mode {
        Mode::Server { port } => PeerConfig::authority()?.bind(SocketAddrV4::new(args.bind, port)),
        Mode::Client { server } => {
            PeerConfig::client(server)?.bind(SocketAddrV4::new(args.bind, 0))
        }
        Mode::Info => unreachable!("the info mode builds no peer"),
    };
    let mut config = config
        .build_identity_seed(args.seed)
        .spawn_points(&spawn_points())
        .kill_plane(args.kill_plane)
        .seat_primary_on_connect(!args.host_spawns);
    if let Some(count) = args.max_players {
        config = config.max_players(count);
    }
    if let Some(count) = args.max_local_players {
        config = config.max_local_players_per_connection(count);
    }
    if args.floor_given() {
        let raw = config.as_raw();
        config = config.floor(
            args.floor_centre.unwrap_or(raw.floor_center),
            args.floor_half_extents.unwrap_or(raw.floor_half_extents),
        );
    }
    let Some(seed) = args.terrain_seed else {
        return Ok((config, None));
    };
    let (terrain, world) = terrain_world(seed, args.anchor, args.anchor_range, args.grid_k)?;
    let config = config.world(Some(world)).spawn_points_on(
        &terrain,
        &terrain_spawn_points(args.spawn_centre, &args.preload_targets),
        args.spawn_clearance,
    )?;
    Ok((config, Some(terrain)))
}

fn check_slot_zero(args: &Args, config: &PeerConfig) -> Result<(), String> {
    if args.preload_targets.is_empty() {
        return Ok(());
    }
    let ring = Args {
        preload_targets: Vec::new(),
        ..args.clone()
    };
    let (ring_config, _) =
        peer_config(&ring).map_err(|error| format!("the ring config: {error}"))?;
    let (placed, kept) = (
        config.as_raw().spawn_points[0],
        ring_config.as_raw().spawn_points[0],
    );
    if placed != kept {
        return Err(format!(
            "--preload-target moved spawn slot 0, client 1's spawn: {placed:?} instead of {kept:?}"
        ));
    }
    log::info!(
        target: LOG_TARGET,
        "[Standin.Preload] targets={} slot0=({:.4}, {:.4}, {:.4}) kept",
        args.preload_targets.len(),
        placed[0],
        placed[1],
        placed[2]
    );
    Ok(())
}

#[derive(Resource)]
struct FlatFloor {
    top: f32,
    min: [f64; 2],
    max: [f64; 2],
}

impl FlatFloor {
    fn of(config: &PeerConfig) -> FlatFloor {
        let raw = config.as_raw();
        let (centre, half) = (raw.floor_center, raw.floor_half_extents);
        FlatFloor {
            top: centre[1] + half[1],
            min: [
                f64::from(centre[0]) - f64::from(half[0]),
                f64::from(centre[2]) - f64::from(half[2]),
            ],
            max: [
                f64::from(centre[0]) + f64::from(half[0]),
                f64::from(centre[2]) + f64::from(half[2]),
            ],
        }
    }

    fn height_at(&self, x: f64, z: f64) -> Option<f32> {
        ((self.min[0]..=self.max[0]).contains(&x) && (self.min[1]..=self.max[1]).contains(&z))
            .then_some(self.top)
    }
}

#[derive(Resource, Default)]
struct TraceRun {
    started: Option<Instant>,
    tick: Option<u32>,
}

fn surface_slope(provider: &dyn TerrainProvider, x: f64, z: f64) -> Option<(f64, f64)> {
    let layout = provider.layout();
    let spacing = f64::from(layout.spacing);
    let gx = (x - layout.origin_x) / spacing;
    let gz = (z - layout.origin_z) / spacing;
    let (i, j) = (gx.floor(), gz.floor());
    let (fx, fz) = (gx - i, gz - j);
    let corner = |di: f64, dj: f64| {
        provider
            .height_at(
                layout.origin_x + (i + di) * spacing,
                layout.origin_z + (j + dj) * spacing,
            )
            .map(f64::from)
    };
    let (h00, h10, h01, h11) = (
        corner(0.0, 0.0)?,
        corner(1.0, 0.0)?,
        corner(0.0, 1.0)?,
        corner(1.0, 1.0)?,
    );
    let (dx, dz) = if fz >= fx {
        (h11 - h01, h01 - h00)
    } else {
        (h10 - h00, h11 - h10)
    };
    Some((dx / spacing, dz / spacing))
}

#[derive(Resource)]
struct ProviderArm {
    armed: Arc<AtomicBool>,
    delay: Duration,
}

fn arm_provider_delay(arm: Option<Res<ProviderArm>>, status: Res<PeerStatus>) {
    let Some(arm) = arm else {
        return;
    };
    if status.started() && !arm.armed.swap(true, Ordering::Relaxed) {
        log::info!(
            target: LOG_TARGET,
            "[Standin.ProviderDelay] armed delay={:.3}s",
            arm.delay.as_secs_f64()
        );
    }
}

fn log_trace(
    mut trace: ResMut<TraceRun>,
    status: Res<PeerStatus>,
    terrain: Option<NonSend<BrawlerTerrain>>,
    floor: Option<Res<FlatFloor>>,
    brawlers: Query<(&Brawler, &BrawlerPose)>,
) {
    if terrain.is_none() && floor.is_none() {
        return;
    }
    if !status.started() {
        return;
    }
    let started = *trace.started.get_or_insert_with(Instant::now);
    let tick = (started.elapsed().as_secs_f64() * script::TICKS_PER_SECOND).floor() as u32;
    if trace.tick == Some(tick) {
        return;
    }
    trace.tick = Some(tick);
    let mut listed: Vec<_> = brawlers.iter().filter(|(_, pose)| pose.applied).collect();
    listed.sort_by_key(|(brawler, _)| brawler.sim_id);
    for (brawler, pose) in listed {
        let (x, z) = (pose.world.x, pose.world.z);
        let (ground, (gx, gz)) = match (&terrain, &floor) {
            (Some(terrain), _) => {
                let provider = terrain.provider();
                (
                    provider.height_at(x, z),
                    surface_slope(provider, x, z).unwrap_or((f64::NAN, f64::NAN)),
                )
            }
            (None, Some(floor)) => (floor.height_at(x, z), (0.0, 0.0)),
            (None, None) => return,
        };
        log::info!(
            target: LOG_TARGET,
            "[Standin.Trace] tick={tick} sim_id={} local={} x={:.4} y={:.4} z={:.4} ground={} gx={:.5} gz={:.5}",
            brawler.sim_id,
            u8::from(brawler.is_local),
            x,
            pose.world.y,
            z,
            ground.map_or_else(|| "none".to_owned(), |ground| format!("{ground:.4}")),
            gx,
            gz
        );
    }
}

fn read_epoch(path: &Path) -> Option<f64> {
    fs::read_to_string(path)
        .ok()?
        .trim()
        .parse::<f64>()
        .ok()
        .filter(|epoch| epoch.is_finite())
}

/// The plugin messages a script step writes: the local-player requests and the host's match commands.
#[derive(SystemParam)]
struct ScriptRequests<'w> {
    joins: MessageWriter<'w, RequestLocalPlayerJoin>,
    leaves: MessageWriter<'w, RequestLocalPlayerLeave>,
    commands: MessageWriter<'w, PeerCommand>,
}

fn run_script(
    mut run: ResMut<ScriptRun>,
    status: Res<PeerStatus>,
    mut inputs: ResMut<LocalScriptedInputs>,
    mut devices: ResMut<devices::DeviceQueue>,
    mut requests: ScriptRequests,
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
                requests.joins.write(RequestLocalPlayerJoin);
            }
            Command::LeaveLocal => {
                requests.leaves.write(RequestLocalPlayerLeave);
            }
            Command::MatchStart => {
                requests
                    .commands
                    .write(PeerCommand(og_brawler::Command::StartMatch));
            }
            Command::MatchStop => {
                requests
                    .commands
                    .write(PeerCommand(og_brawler::Command::StopMatch));
            }
            command if command.is_device() => devices.0.push(command),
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
    if script.has_device_steps() && !args.devices {
        eprintln!("standin: the script's key, mouse, cursor and look commands need --devices");
        return ExitCode::from(EXIT_USAGE);
    }
    if script.has_match_steps() && !args.host_spawns {
        eprintln!("standin: the script's match start and match stop need --server --host-spawns");
        return ExitCode::from(EXIT_USAGE);
    }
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
    let (config, terrain) = match peer_config(&args) {
        Ok(built) => built,
        Err(error) => {
            log::error!(target: LOG_TARGET, "[Standin.Exit] code={EXIT_PEER_ERROR} cause=config {error}");
            log::logger().flush();
            return ExitCode::from(EXIT_PEER_ERROR);
        }
    };
    if let Err(error) = check_slot_zero(&args, &config) {
        log::error!(target: LOG_TARGET, "[Standin.Exit] code={EXIT_USAGE} cause={error}");
        log::logger().flush();
        eprintln!("standin: {error}");
        return ExitCode::from(EXIT_USAGE);
    }

    let mut app = App::new();
    if args.windowed {
        windowed::install(
            &mut app,
            &args.tag,
            &args.role,
            &args.screenshot_at,
            &args.render,
            args.devices,
        );
    } else {
        app.add_plugins(MinimalPlugins.set(ScheduleRunnerPlugin::run_loop(FRAME)));
    }
    app.add_plugins(OgBrawlerPlugin::new(config))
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
        .init_resource::<TraceRun>()
        .init_resource::<devices::DeviceQueue>()
        .add_systems(First, run_script)
        .add_systems(
            Update,
            (watch_peer, log_poses, log_trace).after(OgBrawlerSystems::Present),
        );
    match (terrain, args.provider_delay) {
        (Some(terrain), Some(delay)) => {
            let armed = Arc::new(AtomicBool::new(false));
            app.insert_non_send(BrawlerTerrain::new(delayed::DelayedTerrain::new(
                terrain,
                delay,
                armed.clone(),
            )))
            .insert_resource(ProviderArm { armed, delay })
            .add_systems(Update, arm_provider_delay.after(OgBrawlerSystems::Present));
        }
        (Some(terrain), None) => {
            app.insert_non_send(BrawlerTerrain::new(terrain));
        }
        (None, _) => {}
    }
    if args.floor_given() {
        app.insert_resource(FlatFloor::of(&config));
    }
    if args.devices {
        devices::install(&mut app, args.windowed);
    }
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

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn preload_targets_fill_the_slots_after_slot_zero() {
        let ring = terrain_spawn_points([55.0, 58.0], &[]);
        assert_eq!(ring[0], [58.0, 58.0]);
        let targets = [[32.0, 32.0], [232.0, 64.0]];
        let plan = terrain_spawn_points([55.0, 58.0], &targets);
        assert_eq!(plan[0], ring[0]);
        assert_eq!(&plan[1..3], &targets[..]);
        assert_eq!(&plan[3..], &ring[3..]);
        let full = [[1.0, 1.0]; MAX_PRELOAD_TARGETS];
        let plan = terrain_spawn_points([55.0, 58.0], &full);
        assert_eq!(plan[0], ring[0]);
        assert_eq!(&plan[1..], &full[..]);
    }

    #[test]
    fn the_grid_k_reaches_the_world_and_its_range_is_the_librarys() {
        let anchor = [29952.0, 0.0, 29952.0];
        let k_of =
            |grid_k| terrain_world(7, anchor, None, grid_k).map(|(_, world)| world.as_raw().grid_k);
        assert_eq!(k_of(None).unwrap(), 8);
        assert_eq!(k_of(Some(16)).unwrap(), 16);
        assert_eq!(k_of(Some(1)).unwrap(), 1);
        assert_eq!(k_of(Some(args::MAX_GRID_K)).unwrap(), args::MAX_GRID_K);
        assert!(k_of(Some(args::MAX_GRID_K + 1)).is_err());
        assert!(k_of(Some(0)).is_err());
        let identity = |grid_k| {
            terrain_world(7, anchor, None, grid_k)
                .unwrap()
                .1
                .identity()
                .unwrap()
        };
        assert_ne!(identity(Some(16)), identity(None));
        assert_eq!(identity(Some(8)), identity(None));
    }

    #[test]
    fn the_grid_k_flag_reaches_the_peer_config() {
        let k_of = |extra: &[&str]| {
            let words = [
                "--server",
                "--port",
                "7001",
                "--terrain-seed",
                "7",
                "--anchor",
                "29952,0,29952",
                "--spawn-centre",
                "30007,30010",
            ];
            let args =
                Args::parse(words.iter().chain(extra).map(|word| (*word).to_owned())).unwrap();
            let (config, _) = peer_config(&args).unwrap();
            config.world_config().unwrap().as_raw().grid_k
        };
        assert_eq!(k_of(&[]), 8);
        assert_eq!(k_of(&["--grid-k", "16"]), 16);
        assert_eq!(k_of(&["--grid-k", "3"]), 3);
    }
}
