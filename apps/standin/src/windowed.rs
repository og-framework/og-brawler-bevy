// SPDX-License-Identifier: BUSL-1.1
// docs/Standin-rationale.md

use std::fs;
use std::path::PathBuf;
use std::time::{Duration, Instant};

use bevy::core_pipeline::tonemapping::Tonemapping;
use bevy::light::GlobalAmbientLight;
use bevy::prelude::*;
use bevy::render::pipelined_rendering::PipelinedRenderingPlugin;
use bevy::render::view::screenshot::{Screenshot, save_to_disk};
use bevy::time::TimeSystems;
use bevy::window::{PresentMode, WindowResolution};
use bevy::winit::{UpdateMode, WinitSettings};
use bevy_egui::EguiPlugin;
use bevy_og_brawler::{
    BrawlerHudPlugin, BrawlerHudSettings, BrawlerRenderPlugin, BrawlerVizPlugin, HostCameraLend,
    PeerStatus,
};

use crate::args::{CapAt, RenderOptions};
use crate::script::tick_at;
use crate::{LOG_TARGET, ScriptRun, anatomy, file_log};

const WIDTH: u32 = 1280;
const HEIGHT: u32 = 720;
const FRAME_CAP: Duration = Duration::from_nanos(16_666_667);
const SKY_SRGB: [u8; 3] = [140, 180, 214];
const SUN_LUX: f32 = 10_000.0;
const SUN_DIRECTION: Vec3 = Vec3::new(-0.6, -0.45, -0.35);
const AMBIENT_BRIGHTNESS: f32 = 250.0;

#[derive(SystemSet, Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub(crate) struct FrameCap;

#[derive(Resource)]
struct Screenshots {
    dir: PathBuf,
    role: String,
    pending: Vec<u32>,
    keyed: u32,
}

#[derive(Resource, Default)]
pub(crate) struct FrameTimes {
    millis: Vec<f64>,
    last: Option<Instant>,
    logged: bool,
}

pub(crate) fn install(
    app: &mut App,
    tag: &str,
    role: &str,
    screenshot_at: &[u32],
    render: &RenderOptions,
    devices: bool,
) {
    let dir = PathBuf::from("runs").join(tag).join("screenshots");
    if let Err(error) = fs::create_dir_all(&dir) {
        log::error!(target: LOG_TARGET, "[Standin.Screenshot] cannot create {}: {error}", dir.display());
    }
    let mut pending = screenshot_at.to_vec();
    pending.sort_unstable();
    pending.dedup();
    let [r, g, b] = SKY_SRGB;
    let present_mode = match render.cap_at {
        CapAt::Off => PresentMode::AutoNoVsync,
        CapAt::First | CapAt::Last | CapAt::Loop => PresentMode::AutoVsync,
    };
    log::info!(
        target: LOG_TARGET,
        "[Standin.Render] cap_at={:?} frame_latency={} pipelined={} anatomy={} present_mode={present_mode:?}",
        render.cap_at,
        render
            .frame_latency
            .map_or_else(|| "bevy".to_owned(), |frames| frames.to_string()),
        u8::from(render.pipelined),
        u8::from(render.anatomy)
    );
    let plugins = DefaultPlugins.set(WindowPlugin {
        primary_window: Some(Window {
            title: format!("og-brawler-bevy standin ({role})"),
            resolution: WindowResolution::new(WIDTH, HEIGHT).with_scale_factor_override(1.0),
            present_mode,
            desired_maximum_frame_latency: render.frame_latency,
            ..default()
        }),
        ..default()
    });
    if render.pipelined {
        app.add_plugins(plugins);
    } else {
        app.add_plugins(plugins.disable::<PipelinedRenderingPlugin>());
    }
    let mut hud = BrawlerHudSettings::default();
    hud.settings.coop_hint = devices;
    log::info!(target: LOG_TARGET, "[Standin.Hud] coop_hint={}", u8::from(devices));
    app.add_plugins((EguiPlugin::default(), BrawlerHudPlugin))
        .insert_resource(hud)
        .add_plugins((BrawlerRenderPlugin, BrawlerVizPlugin))
        .insert_resource(ClearColor(Color::srgb_u8(r, g, b)))
        .insert_resource(GlobalAmbientLight {
            color: Color::WHITE,
            brightness: AMBIENT_BRIGHTNESS,
            affects_lightmapped_meshes: true,
        })
        .insert_resource(Screenshots {
            dir,
            role: role.to_owned(),
            pending,
            keyed: 0,
        })
        .init_resource::<FrameTimes>()
        .add_systems(Startup, spawn_view)
        .add_systems(Update, (take_screenshots, note_frame_time));
    match render.cap_at {
        CapAt::First => {
            app.add_systems(
                First,
                cap_frame_rate
                    .in_set(FrameCap)
                    .before(TimeSystems)
                    .before(crate::run_script),
            )
            .add_systems(Last, log_frame_times);
        }
        CapAt::Last => {
            app.add_systems(
                Last,
                (log_frame_times, cap_frame_rate.in_set(FrameCap)).chain(),
            );
        }
        CapAt::Loop => {
            let every_frame = UpdateMode::Reactive {
                wait: FRAME_CAP,
                react_to_device_events: false,
                react_to_user_events: false,
                react_to_window_events: false,
            };
            app.insert_resource(WinitSettings {
                focused_mode: every_frame,
                unfocused_mode: every_frame,
            })
            .add_systems(Last, log_frame_times);
        }
        CapAt::Off => {
            app.insert_resource(WinitSettings::continuous())
                .add_systems(Last, log_frame_times);
        }
    }
    if render.anatomy {
        anatomy::install(app, render.cap_at);
    }
}

fn spawn_view(mut commands: Commands) {
    let camera = commands
        .spawn((
            Camera3d::default(),
            Tonemapping::AcesFitted,
            Transform::from_xyz(0.0, 8.0, 12.0).looking_at(Vec3::Y, Vec3::Y),
        ))
        .id();
    commands.insert_resource(HostCameraLend::new(camera));
    commands.spawn((
        DirectionalLight {
            illuminance: SUN_LUX,
            shadow_maps_enabled: false,
            ..default()
        },
        Transform::default().looking_to(SUN_DIRECTION, Vec3::Y),
    ));
}

fn take_screenshots(
    mut commands: Commands,
    mut shots: ResMut<Screenshots>,
    run: Res<ScriptRun>,
    keys: Res<ButtonInput<KeyCode>>,
) {
    let tick = run
        .epoch
        .and_then(|epoch| tick_at(file_log::unix_seconds() - epoch));
    let mut names = Vec::new();
    if keys.just_pressed(KeyCode::F12) {
        shots.keyed += 1;
        names.push(format!(
            "{}_key{:03}_tick{}.png",
            shots.role,
            shots.keyed,
            tick.map_or_else(|| "none".to_owned(), |tick| tick.to_string())
        ));
    }
    if let Some(tick) = tick {
        while shots.pending.first().is_some_and(|&at| at <= tick) {
            let at = shots.pending.remove(0);
            names.push(format!("{}_tick{at:05}.png", shots.role));
        }
    }
    for name in names {
        let path = shots.dir.join(&name);
        log::info!(
            target: LOG_TARGET,
            "[Standin.Screenshot] tick={} path={}",
            tick.map_or_else(|| "none".to_owned(), |tick| tick.to_string()),
            path.display()
        );
        commands
            .spawn(Screenshot::primary_window())
            .observe(save_to_disk(path));
    }
}

fn note_frame_time(mut times: ResMut<FrameTimes>, status: Res<PeerStatus>) {
    let now = Instant::now();
    if let Some(last) = times.last.replace(now)
        && status.started()
    {
        times.millis.push((now - last).as_secs_f64() * 1_000.0);
    }
}

fn cap_frame_rate(mut last: Local<Option<Instant>>) {
    if let Some(previous) = *last {
        let elapsed = previous.elapsed();
        if elapsed < FRAME_CAP {
            std::thread::sleep(FRAME_CAP - elapsed);
        }
    }
    *last = Some(Instant::now());
}

fn percentile(sorted: &[f64], fraction: f64) -> f64 {
    let rank = (fraction * (sorted.len() - 1) as f64).round() as usize;
    sorted[rank.min(sorted.len() - 1)]
}

fn log_frame_times(mut exits: MessageReader<AppExit>, mut times: ResMut<FrameTimes>) {
    if exits.read().next().is_none() || times.logged {
        return;
    }
    times.logged = true;
    if times.millis.is_empty() {
        log::info!(target: LOG_TARGET, "[Standin.FrameTime] frames=0");
        return;
    }
    let mut sorted = times.millis.clone();
    sorted.sort_by(f64::total_cmp);
    log::info!(
        target: LOG_TARGET,
        "[Standin.FrameTime] frames={} p50={:.3}ms p99={:.3}ms max={:.3}ms",
        sorted.len(),
        percentile(&sorted, 0.50),
        percentile(&sorted, 0.99),
        sorted[sorted.len() - 1]
    );
}
