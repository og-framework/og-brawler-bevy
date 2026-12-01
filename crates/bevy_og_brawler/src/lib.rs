// SPDX-License-Identifier: BUSL-1.1
// docs/BevyOgBrawler-rationale.md

mod camera_lend;

pub use camera_lend::{
    CameraLendPlugin, CameraLendState, HostCameraLend, LentCameraPose, LentPose, SessionEntered,
    SessionLeft, camera_free, camera_lent,
};

use std::collections::BTreeMap;
use std::time::Duration;

use bevy::math::DVec3;
use bevy::prelude::*;
use og_brawler::{
    Brawler as BrawlerEntry, Counters, DisconnectReason, Error, LinkState, Peer, PeerConfig,
    PeerInfo, Phase, Pose, Role, ScriptedInput,
};

/// The `log` target of this plugin's own lines.
pub const LOG_TARGET: &str = "bevy_og_brawler";

/// The most local players one client can hold; version 0 of the C ABI accepts only index 0.
pub const MAX_LOCAL_PLAYERS: usize = 4;

/// Adds the session peer of `config` to the app and drives it every frame.
pub struct OgBrawlerPlugin {
    config: PeerConfig,
}

impl OgBrawlerPlugin {
    /// A plugin that creates and opens a peer from `config` when it is added.
    pub fn new(config: PeerConfig) -> OgBrawlerPlugin {
        OgBrawlerPlugin { config }
    }
}

/// The plugin's system sets: `Frame` and `Lend` in `PreUpdate`, `Present` in `Update`, `Stop` in `Last`.
#[derive(SystemSet, Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum OgBrawlerSystems {
    /// Posts the local inputs, runs the peer's frame and starts its session once it can.
    Frame,
    /// Writes the lent pose into the host's camera, after `Frame`.
    Lend,
    /// Spawns and despawns one entity per brawler and writes its pose.
    Present,
    /// Stops the session when the app exits.
    Stop,
}

/// The session peer, a non-`Send` resource: every system that reads it runs on the main thread.
pub struct BrawlerPeer {
    peer: Peer,
    entries: Vec<BrawlerEntry>,
    poses: Vec<Pose>,
}

impl BrawlerPeer {
    /// The peer.
    pub fn peer(&self) -> &Peer {
        &self.peer
    }

    /// The peer, mutable.
    pub fn peer_mut(&mut self) -> &mut Peer {
        &mut self.peer
    }
}

/// The peer's state as of the last frame, readable from any system.
#[derive(Resource, Debug, Clone, PartialEq)]
pub struct PeerStatus {
    /// The configured role.
    pub role: Role,
    /// The lifecycle phase.
    pub phase: Phase,
    /// The og-net link's state.
    pub link_state: LinkState,
    /// Why the link went down, once it did.
    pub disconnect_reason: DisconnectReason,
    /// The UDP port the peer bound, once opened.
    pub bound_port: u16,
    /// The client's own sim id, once the roster names it.
    pub own_sim_id: Option<u32>,
    /// The peer's counters.
    pub counters: Counters,
    /// The first error a call into the peer returned, other than a client's `NotReady`.
    pub error: Option<Error>,
}

impl PeerStatus {
    fn new(role: Role) -> PeerStatus {
        PeerStatus {
            role,
            phase: Phase::Created,
            link_state: LinkState::None,
            disconnect_reason: DisconnectReason::None,
            bound_port: 0,
            own_sim_id: None,
            counters: Counters::default(),
            error: None,
        }
    }

    /// Whether the session runs.
    pub fn started(&self) -> bool {
        self.phase == Phase::Started
    }

    fn note(&mut self, info: PeerInfo) {
        self.phase = info.phase;
        self.link_state = info.link_state;
        self.disconnect_reason = info.disconnect_reason;
        self.bound_port = info.bound_port;
        self.own_sim_id = info.own_sim_id;
    }

    fn fail(&mut self, error: Error, during: &str) {
        if self.error.is_none() {
            log::error!(target: LOG_TARGET, "[OgBevy.Error] {during} returned {error}");
            self.error = Some(error);
        }
    }
}

/// The scripted input of each local player, posted before every frame while the session runs.
#[derive(Resource, Debug, Clone, Default, PartialEq)]
pub struct LocalScriptedInputs {
    /// By local index; `None` posts nothing for that player.
    pub players: [Option<ScriptedInput>; MAX_LOCAL_PLAYERS],
}

/// The entity of each registered brawler, by sim id.
#[derive(Resource, Debug, Clone, Default)]
pub struct BrawlerEntities {
    by_sim_id: BTreeMap<u32, Entity>,
}

impl BrawlerEntities {
    /// The entity of `sim_id`, while it is registered.
    pub fn get(&self, sim_id: u32) -> Option<Entity> {
        self.by_sim_id.get(&sim_id).copied()
    }

    /// The registered sim ids and their entities, by sim id.
    pub fn iter(&self) -> impl Iterator<Item = (u32, Entity)> + '_ {
        self.by_sim_id
            .iter()
            .map(|(sim_id, entity)| (*sim_id, *entity))
    }
}

/// A registered brawler.
#[derive(Component, Debug, Clone, Copy, PartialEq, Eq)]
pub struct Brawler {
    /// The brawler's sim id.
    pub sim_id: u32,
    /// The local player index of a client's own brawler.
    pub local_index: Option<u8>,
    /// Whether this peer drives the brawler.
    pub is_local: bool,
}

/// A brawler's presented pose, from the peer's presenter.
#[derive(Component, Debug, Clone, Copy, PartialEq)]
pub struct BrawlerPose {
    /// Whether the presenter has written this pose.
    pub applied: bool,
    /// Whether `rotation` is the presenter's.
    pub has_rotation: bool,
    /// The position in the simulation frame, metres, relative to the anchor.
    pub local: Vec3,
    /// The rotation.
    pub rotation: Quat,
    /// The position in the world, metres.
    pub world: DVec3,
}

impl Default for BrawlerPose {
    fn default() -> BrawlerPose {
        BrawlerPose {
            applied: false,
            has_rotation: false,
            local: Vec3::ZERO,
            rotation: Quat::IDENTITY,
            world: DVec3::ZERO,
        }
    }
}

impl From<&Pose> for BrawlerPose {
    fn from(pose: &Pose) -> BrawlerPose {
        let [x, y, z, w] = pose.rotation;
        BrawlerPose {
            applied: pose.applied,
            has_rotation: pose.has_rotation,
            local: Vec3::from_array(pose.local),
            rotation: Quat::from_xyzw(x, y, z, w),
            world: DVec3::from_array(pose.world),
        }
    }
}

impl Plugin for OgBrawlerPlugin {
    fn build(&self, app: &mut App) {
        let mut status = PeerStatus::new(self.config.role());
        match open_peer(&self.config) {
            Ok(peer) => {
                if let Ok(info) = peer.info() {
                    status.note(info);
                }
                log::info!(
                    target: LOG_TARGET,
                    "[OgBevy.Peer] opened role={:?} port={}",
                    status.role,
                    status.bound_port
                );
                app.insert_non_send(BrawlerPeer {
                    peer,
                    entries: Vec::new(),
                    poses: Vec::new(),
                });
            }
            Err(error) => status.fail(error, "create/open"),
        }
        app.insert_resource(status)
            .init_resource::<LocalScriptedInputs>()
            .init_resource::<BrawlerEntities>()
            .configure_sets(PreUpdate, OgBrawlerSystems::Frame)
            .configure_sets(Update, OgBrawlerSystems::Present)
            .configure_sets(Last, OgBrawlerSystems::Stop)
            .add_systems(PreUpdate, drive_peer.in_set(OgBrawlerSystems::Frame))
            .add_systems(Update, present_brawlers.in_set(OgBrawlerSystems::Present))
            .add_systems(Last, stop_on_exit.in_set(OgBrawlerSystems::Stop));
        camera_lend::install(app);
    }
}

fn open_peer(config: &PeerConfig) -> og_brawler::Result<Peer> {
    let mut peer = Peer::create(config)?;
    peer.open()?;
    Ok(peer)
}

fn drive_peer(
    peer: Option<NonSendMut<BrawlerPeer>>,
    time: Res<Time<Real>>,
    inputs: Res<LocalScriptedInputs>,
    mut status: ResMut<PeerStatus>,
) {
    let Some(mut peer) = peer else {
        return;
    };
    drive(&mut peer.peer, time.delta(), &inputs, &mut status);
}

trait FrameDoor {
    fn set_scripted_input(
        &mut self,
        local_index: u8,
        input: &ScriptedInput,
    ) -> og_brawler::Result<()>;
    fn frame(&mut self, frame_delta: Duration) -> og_brawler::Result<()>;
    fn start_session(&mut self) -> og_brawler::Result<()>;
    fn info(&self) -> og_brawler::Result<PeerInfo>;
    fn counters(&self) -> og_brawler::Result<Counters>;
}

impl FrameDoor for Peer {
    fn set_scripted_input(
        &mut self,
        local_index: u8,
        input: &ScriptedInput,
    ) -> og_brawler::Result<()> {
        Peer::set_scripted_input(self, local_index, input)
    }

    fn frame(&mut self, frame_delta: Duration) -> og_brawler::Result<()> {
        Peer::frame(self, frame_delta)
    }

    fn start_session(&mut self) -> og_brawler::Result<()> {
        Peer::start_session(self)
    }

    fn info(&self) -> og_brawler::Result<PeerInfo> {
        Peer::info(self)
    }

    fn counters(&self) -> og_brawler::Result<Counters> {
        Peer::counters(self)
    }
}

fn drive<P: FrameDoor>(
    peer: &mut P,
    frame_delta: Duration,
    inputs: &LocalScriptedInputs,
    status: &mut PeerStatus,
) {
    if !matches!(status.phase, Phase::Opened | Phase::Started) {
        return;
    }
    if status.started() && status.role == Role::Client {
        for (local_index, input) in (0u8..).zip(inputs.players.iter()) {
            if let Some(input) = input
                && let Err(error) = peer.set_scripted_input(local_index, input)
            {
                status.fail(error, "set_scripted_input");
            }
        }
    }
    if let Err(error) = peer.frame(frame_delta) {
        status.fail(error, "frame");
        return;
    }
    if !status.started() {
        match peer.start_session() {
            Ok(()) => {}
            Err(Error::NotReady) => {}
            Err(error) => status.fail(error, "start_session"),
        }
    }
    let was_started = status.started();
    if let Ok(info) = peer.info() {
        status.note(info);
    }
    if let Ok(counters) = peer.counters() {
        status.counters = counters;
    }
    if status.started() && !was_started {
        log::info!(
            target: LOG_TARGET,
            "[OgBevy.Peer] session started role={:?} port={} own_sim_id={}",
            status.role,
            status.bound_port,
            status.own_sim_id.unwrap_or(0)
        );
    }
}

fn present_brawlers(
    mut commands: Commands,
    peer: Option<NonSendMut<BrawlerPeer>>,
    mut entities: ResMut<BrawlerEntities>,
    mut poses: Query<&mut BrawlerPose>,
    mut status: ResMut<PeerStatus>,
) {
    let Some(mut peer) = peer else {
        return;
    };
    if !status.started() {
        return;
    }
    let BrawlerPeer {
        peer,
        entries,
        poses: pose_list,
    } = &mut *peer;
    if let Err(error) = peer.brawlers_into(entries) {
        status.fail(error, "brawlers");
        return;
    }
    let gone: Vec<u32> = entities
        .by_sim_id
        .keys()
        .copied()
        .filter(|sim_id| !entries.iter().any(|entry| entry.sim_id == *sim_id))
        .collect();
    for sim_id in gone {
        if let Some(entity) = entities.by_sim_id.remove(&sim_id) {
            commands.entity(entity).despawn();
            log::info!(target: LOG_TARGET, "[OgBevy.Brawler] despawned sim_id={sim_id}");
        }
    }
    for entry in entries.iter() {
        if entities.by_sim_id.contains_key(&entry.sim_id) {
            continue;
        }
        let entity = commands
            .spawn((
                Brawler {
                    sim_id: entry.sim_id,
                    local_index: entry.local_index,
                    is_local: entry.is_local,
                },
                BrawlerPose::default(),
            ))
            .id();
        entities.by_sim_id.insert(entry.sim_id, entity);
        log::info!(
            target: LOG_TARGET,
            "[OgBevy.Brawler] spawned sim_id={} local={} local_index={}",
            entry.sim_id,
            u8::from(entry.is_local),
            entry
                .local_index
                .map_or_else(|| "none".to_owned(), |index| index.to_string())
        );
    }
    if let Err(error) = peer.poses_into(pose_list) {
        status.fail(error, "poses");
        return;
    }
    for pose in pose_list.iter() {
        if let Some(entity) = entities.get(pose.sim_id)
            && let Ok(mut target) = poses.get_mut(entity)
        {
            *target = BrawlerPose::from(pose);
        }
    }
}

fn stop_on_exit(
    mut exits: MessageReader<AppExit>,
    peer: Option<NonSendMut<BrawlerPeer>>,
    mut status: ResMut<PeerStatus>,
) {
    if exits.read().count() == 0 {
        return;
    }
    let Some(mut peer) = peer else {
        return;
    };
    if !matches!(status.phase, Phase::Opened | Phase::Started) {
        return;
    }
    let peer = &mut peer.peer;
    if let Ok(counters) = peer.counters() {
        status.counters = counters;
    }
    let stopped = peer.stop();
    if let Ok(info) = peer.info() {
        status.note(info);
    }
    let counters = status.counters;
    log::info!(
        target: LOG_TARGET,
        "[OgBevy.Peer] stopped role={:?} result={} frames={} registered={} refusals={} joined={} left={} stalls={} skips={} hard_resyncs={}",
        status.role,
        stopped.map_or_else(|error| error.to_string(), |()| "ok".to_owned()),
        counters.frames,
        counters.brawlers_registered,
        counters.registration_refusals,
        counters.connections_joined,
        counters.connections_left,
        counters.clock_stalls,
        counters.clock_skips,
        counters.clock_hard_resyncs
    );
    if let Err(error) = stopped {
        status.fail(error, "stop");
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    struct Recorder {
        calls: Vec<String>,
        ready: bool,
        started: bool,
    }

    impl Recorder {
        fn new(ready: bool) -> Recorder {
            Recorder {
                calls: Vec::new(),
                ready,
                started: false,
            }
        }
    }

    impl FrameDoor for Recorder {
        fn set_scripted_input(
            &mut self,
            local_index: u8,
            _input: &ScriptedInput,
        ) -> og_brawler::Result<()> {
            self.calls.push(format!("input {local_index}"));
            Ok(())
        }

        fn frame(&mut self, _frame_delta: Duration) -> og_brawler::Result<()> {
            self.calls.push("frame".to_owned());
            Ok(())
        }

        fn start_session(&mut self) -> og_brawler::Result<()> {
            self.calls.push("start".to_owned());
            if self.ready {
                self.started = true;
                Ok(())
            } else {
                Err(Error::NotReady)
            }
        }

        fn info(&self) -> og_brawler::Result<PeerInfo> {
            Ok(PeerInfo {
                role: Role::Client,
                phase: if self.started {
                    Phase::Started
                } else {
                    Phase::Opened
                },
                link_state: LinkState::Connected,
                disconnect_reason: DisconnectReason::None,
                bound_port: 1,
                own_sim_id: Some(1),
            })
        }

        fn counters(&self) -> og_brawler::Result<Counters> {
            Ok(Counters::default())
        }
    }

    fn opened_client() -> PeerStatus {
        PeerStatus {
            phase: Phase::Opened,
            ..PeerStatus::new(Role::Client)
        }
    }

    fn inputs_for(indices: &[usize]) -> LocalScriptedInputs {
        let mut inputs = LocalScriptedInputs::default();
        for &index in indices {
            inputs.players[index] = Some(ScriptedInput::default());
        }
        inputs
    }

    #[test]
    fn a_started_client_posts_every_local_input_before_its_frame_and_starts_nothing() {
        let mut peer = Recorder::new(true);
        peer.started = true;
        let mut status = PeerStatus {
            phase: Phase::Started,
            ..opened_client()
        };
        drive(
            &mut peer,
            Duration::from_millis(10),
            &inputs_for(&[0, 2]),
            &mut status,
        );
        assert_eq!(peer.calls, ["input 0", "input 2", "frame"]);
        assert_eq!(status.error, None);
    }

    #[test]
    fn an_opened_client_frames_then_starts_and_posts_no_input_until_started() {
        let mut peer = Recorder::new(false);
        let mut status = opened_client();
        let inputs = inputs_for(&[0]);
        drive(&mut peer, Duration::from_millis(10), &inputs, &mut status);
        assert_eq!(peer.calls, ["frame", "start"]);
        assert_eq!(status.phase, Phase::Opened);
        assert_eq!(status.error, None);

        peer.ready = true;
        peer.calls.clear();
        drive(&mut peer, Duration::from_millis(10), &inputs, &mut status);
        assert_eq!(peer.calls, ["frame", "start"]);
        assert_eq!(status.phase, Phase::Started);

        peer.calls.clear();
        drive(&mut peer, Duration::from_millis(10), &inputs, &mut status);
        assert_eq!(peer.calls, ["input 0", "frame"]);
    }

    #[test]
    fn an_authority_posts_no_input_and_a_stopped_peer_is_not_driven() {
        let mut peer = Recorder::new(true);
        peer.started = true;
        let mut status = PeerStatus {
            phase: Phase::Started,
            ..PeerStatus::new(Role::Authority)
        };
        drive(
            &mut peer,
            Duration::from_millis(10),
            &inputs_for(&[0]),
            &mut status,
        );
        assert_eq!(peer.calls, ["frame"]);

        peer.calls.clear();
        status.phase = Phase::Stopped;
        drive(
            &mut peer,
            Duration::from_millis(10),
            &inputs_for(&[0]),
            &mut status,
        );
        assert!(peer.calls.is_empty());
    }
}
