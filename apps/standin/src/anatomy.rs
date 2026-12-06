// SPDX-License-Identifier: BUSL-1.1
// docs/Standin-rationale.md

use std::collections::HashMap;
use std::fmt::Write as _;
use std::sync::{Arc, Mutex};

use bevy::ecs::schedule::ScheduleLabel;
use bevy::input::keyboard::KeyboardInput;
use bevy::input::{ButtonState, InputSystems};
use bevy::prelude::*;
use bevy::render::renderer::{RenderAdapterInfo, render_system};
use bevy::render::{Extract, ExtractSchedule, Render, RenderApp, RenderSystems};
use bevy::time::TimeSystems;
use bevy_og_brawler::{BrawlerPoseFrame, LocalBrawler, OgBrawlerSystems, PeerStatus};

use crate::LOG_TARGET;
use crate::args::CapAt;
use crate::windowed::FrameCap;

#[cfg(windows)]
mod clock {
    #[link(name = "kernel32")]
    unsafe extern "system" {
        fn QueryPerformanceCounter(count: *mut i64) -> i32;
        fn QueryPerformanceFrequency(frequency: *mut i64) -> i32;
    }

    pub(super) fn now() -> i64 {
        let mut count = 0i64;
        if unsafe { QueryPerformanceCounter(&mut count) } == 0 {
            return 0;
        }
        count
    }

    pub(super) fn frequency() -> i64 {
        let mut frequency = 0i64;
        if unsafe { QueryPerformanceFrequency(&mut frequency) } == 0 {
            return 0;
        }
        frequency
    }
}

#[cfg(not(windows))]
mod clock {
    use std::sync::OnceLock;
    use std::time::Instant;

    static START: OnceLock<Instant> = OnceLock::new();

    pub(super) fn now() -> i64 {
        START.get_or_init(Instant::now).elapsed().as_nanos() as i64
    }

    pub(super) fn frequency() -> i64 {
        1_000_000_000
    }
}

#[derive(Resource, Clone, Copy, Default)]
pub(crate) struct AnatomyFrame(u64);

#[derive(Default)]
struct FrameStamps {
    frame: u64,
    first: Option<i64>,
    cap_begin: Option<i64>,
    cap_end: Option<i64>,
    input: Option<i64>,
    keys: String,
    peer_frame: Option<i64>,
    tick: Option<u32>,
    pose: Option<i64>,
    root: Option<Vec3>,
    last: Option<i64>,
    model: Option<Vec3>,
}

#[derive(Clone, Copy, Default)]
struct Rendered {
    frame: u64,
    extract: Option<i64>,
    render: Option<i64>,
    presented: Option<i64>,
}

#[derive(Resource)]
struct Anatomy {
    cap_at: CapAt,
    frames: Vec<FrameStamps>,
    current: Option<FrameStamps>,
    rendered: Arc<Mutex<Vec<Rendered>>>,
    logged: bool,
}

impl Anatomy {
    fn stamp(&mut self, write: impl FnOnce(&mut FrameStamps)) {
        if let Some(current) = self.current.as_mut() {
            write(current);
        }
    }
}

#[derive(Resource)]
struct RenderStamps {
    log: Arc<Mutex<Vec<Rendered>>>,
    current: Rendered,
    adapter_logged: bool,
}

pub(crate) fn install(app: &mut App, cap_at: CapAt) {
    let rendered = Arc::new(Mutex::new(Vec::new()));
    let cap_schedule = match cap_at {
        CapAt::First => First.intern(),
        CapAt::Last | CapAt::Loop | CapAt::Off => Last.intern(),
    };
    app.init_resource::<AnatomyFrame>()
        .insert_resource(Anatomy {
            cap_at,
            frames: Vec::new(),
            current: None,
            rendered: rendered.clone(),
            logged: false,
        })
        .add_systems(
            First,
            begin_frame
                .before(FrameCap)
                .before(TimeSystems)
                .before(crate::run_script),
        )
        .add_systems(
            cap_schedule,
            (
                stamp_cap_begin.before(FrameCap).after(begin_frame),
                stamp_cap_end.after(FrameCap),
            ),
        )
        .add_systems(
            PreUpdate,
            (
                read_input
                    .after(InputSystems)
                    .before(OgBrawlerSystems::Controls),
                stamp_peer_frame
                    .after(OgBrawlerSystems::Frame)
                    .before(OgBrawlerSystems::Camera),
            ),
        )
        .add_systems(Update, stamp_pose_write.after(OgBrawlerSystems::Present))
        .add_systems(
            Last,
            (end_frame, write_anatomy)
                .chain()
                .before(FrameCap)
                .before(stamp_cap_begin),
        );
    if let Some(render_app) = app.get_sub_app_mut(RenderApp) {
        render_app
            .insert_resource(RenderStamps {
                log: rendered,
                current: Rendered::default(),
                adapter_logged: false,
            })
            .add_systems(ExtractSchedule, extract_frame)
            .add_systems(
                Render,
                (
                    stamp_render
                        .in_set(RenderSystems::Render)
                        .before(render_system),
                    stamp_presented
                        .in_set(RenderSystems::Render)
                        .after(render_system),
                ),
            );
    } else {
        log::error!(target: LOG_TARGET, "[Standin.Anatomy] no render app: no extract or present stamps");
    }
}

fn begin_frame(mut frame: ResMut<AnatomyFrame>, mut anatomy: ResMut<Anatomy>) {
    frame.0 += 1;
    let stamps = FrameStamps {
        frame: frame.0,
        first: Some(clock::now()),
        ..FrameStamps::default()
    };
    if let Some(previous) = anatomy.current.replace(stamps) {
        anatomy.frames.push(previous);
    }
}

fn stamp_cap_begin(mut anatomy: ResMut<Anatomy>) {
    anatomy.stamp(|stamps| stamps.cap_begin = Some(clock::now()));
}

fn stamp_cap_end(mut anatomy: ResMut<Anatomy>) {
    anatomy.stamp(|stamps| stamps.cap_end = Some(clock::now()));
}

fn read_input(mut keys: MessageReader<KeyboardInput>, mut anatomy: ResMut<Anatomy>) {
    let now = clock::now();
    let mut read = String::new();
    for key in keys.read().filter(|key| !key.repeat) {
        if !read.is_empty() {
            read.push(';');
        }
        let edge = match key.state {
            ButtonState::Pressed => '+',
            ButtonState::Released => '-',
        };
        let _ = write!(read, "{:?}{edge}", key.key_code);
    }
    anatomy.stamp(|stamps| {
        stamps.input = Some(now);
        stamps.keys = read;
    });
}

fn stamp_peer_frame(status: Res<PeerStatus>, mut anatomy: ResMut<Anatomy>) {
    let now = clock::now();
    let tick = status.started().then_some(status.counters.prediction_tick);
    anatomy.stamp(|stamps| {
        stamps.peer_frame = Some(now);
        stamps.tick = tick;
    });
}

fn stamp_pose_write(
    brawlers: Query<(&LocalBrawler, &BrawlerPoseFrame)>,
    mut anatomy: ResMut<Anatomy>,
) {
    let now = clock::now();
    let root = brawlers
        .iter()
        .find(|(local, frame)| local.local_index == 0 && frame.presented)
        .map(|(_, frame)| frame.root);
    anatomy.stamp(|stamps| {
        stamps.pose = Some(now);
        stamps.root = root;
    });
}

fn end_frame(
    brawlers: Query<(&LocalBrawler, &GlobalTransform), With<Mesh3d>>,
    mut anatomy: ResMut<Anatomy>,
) {
    let now = clock::now();
    let model = brawlers
        .iter()
        .find(|(local, _)| local.local_index == 0)
        .map(|(_, transform)| transform.translation());
    anatomy.stamp(|stamps| {
        stamps.last = Some(now);
        stamps.model = model;
    });
}

fn extract_frame(frame: Extract<Res<AnatomyFrame>>, mut stamps: ResMut<RenderStamps>) {
    stamps.current = Rendered {
        frame: frame.0,
        extract: Some(clock::now()),
        render: None,
        presented: None,
    };
}

fn stamp_render(mut stamps: ResMut<RenderStamps>, adapter: Option<Res<RenderAdapterInfo>>) {
    stamps.current.render = Some(clock::now());
    if !stamps.adapter_logged
        && let Some(adapter) = adapter
    {
        stamps.adapter_logged = true;
        log::info!(
            target: LOG_TARGET,
            "[Standin.Anatomy] adapter={:?} backend={:?}",
            adapter.name,
            adapter.backend
        );
    }
}

fn stamp_presented(mut stamps: ResMut<RenderStamps>) {
    stamps.current.presented = Some(clock::now());
    let rendered = stamps.current;
    if let Ok(mut log) = stamps.log.lock() {
        log.push(rendered);
    }
}

fn stamp(value: Option<i64>) -> String {
    value.map_or_else(|| "-".to_owned(), |value| value.to_string())
}

fn position(value: Option<Vec3>) -> String {
    value.map_or_else(
        || "-".to_owned(),
        |value| format!("{:.6},{:.6},{:.6}", value.x, value.y, value.z),
    )
}

fn write_anatomy(mut exits: MessageReader<AppExit>, mut anatomy: ResMut<Anatomy>) {
    if exits.read().next().is_none() || anatomy.logged {
        return;
    }
    anatomy.logged = true;
    if let Some(current) = anatomy.current.take() {
        anatomy.frames.push(current);
    }
    let rendered: HashMap<u64, Rendered> = anatomy
        .rendered
        .lock()
        .map(|log| {
            log.iter()
                .map(|rendered| (rendered.frame, *rendered))
                .collect()
        })
        .unwrap_or_default();
    log::info!(
        target: LOG_TARGET,
        "[Standin.Anatomy] qpc_frequency={} frames={} rendered={} cap_at={:?}",
        clock::frequency(),
        anatomy.frames.len(),
        rendered.len(),
        anatomy.cap_at
    );
    for stamps in &anatomy.frames {
        let render = rendered.get(&stamps.frame).copied().unwrap_or_default();
        log::info!(
            target: LOG_TARGET,
            "[Standin.Anatomy] frame={} first={} cap_begin={} cap_end={} input={} keys={} peer_frame={} tick={} pose={} root={} last={} model={} extract={} render={} presented={}",
            stamps.frame,
            stamp(stamps.first),
            stamp(stamps.cap_begin),
            stamp(stamps.cap_end),
            stamp(stamps.input),
            if stamps.keys.is_empty() {
                "-"
            } else {
                stamps.keys.as_str()
            },
            stamp(stamps.peer_frame),
            stamps
                .tick
                .map_or_else(|| "-".to_owned(), |tick| tick.to_string()),
            stamp(stamps.pose),
            position(stamps.root),
            stamp(stamps.last),
            position(stamps.model),
            stamp(render.extract),
            stamp(render.render),
            stamp(render.presented)
        );
    }
}
