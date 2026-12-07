// SPDX-License-Identifier: BUSL-1.1
// docs/BevyOgBrawler-rationale.md · docs/BevyOgBrawler-guards.md

mod camera;
mod camera_lend;
mod controls;
mod hud;
mod render;
mod terrain;
mod viz;

pub use camera::{BrawlerCameraSettings, BrawlerCameraView};
pub use camera_lend::{
    CameraLendPlugin, CameraLendState, HostCameraLend, LentCameraPose, LentPose, SessionEntered,
    SessionLeft, camera_free, camera_lent,
};
pub use controls::{
    ATTACK_BUTTONS, BLOCK_LOOK_KEY, DPAD_BUTTONS, DeviceControlsPlugin, DeviceFrame,
    GAMEPAD_ATTACK_BUTTONS, GAMEPAD_BLOCK_LOOK_BUTTON, GAMEPAD_HOLD_GUARD_BUTTON,
    GAMEPAD_LEGEND_BUTTON, GamepadConnectionOrder, GamepadDevices, HOLD_GUARD_KEY, LEGEND_KEY,
    LOCAL_COOP_KEY_TABLE, LocalCoopKeys, MOUSE_AIM_PROJECTION, MOVE_KEYS, MouseAimProjection,
    PrimaryDevices, SCHEME_KEYS, ToggleControlsLegend,
};
pub use hud::{
    BrawlerHudPlugin, BrawlerHudSettings, BrawlerHudStats, EguiHudMeasure, HUD_LAYER,
    HUD_SMALL_FONT_POINTS, hud_color, hud_font, hud_painter, paint_hud,
};
pub use render::{BrawlerRenderAssets, BrawlerRenderPlugin, TerrainChunkMesh};
pub use terrain::BrawlerTerrain;
pub use viz::{
    BrawlerVizAssets, BrawlerVizMesh, BrawlerVizPlugin, BrawlerVizSphere, BrawlerVizStats,
    VIZ_INDEX_CAPACITY, VIZ_POINT_RADIUS, VIZ_SPHERE_RESOLUTION, VIZ_VERTEX_CAPACITY,
};

use std::collections::BTreeMap;
use std::time::Duration;

use bevy::ecs::system::SystemParam;
use bevy::input::InputSystems;
use bevy::math::DVec3;
use bevy::prelude::*;
use og_brawler::{
    Brawler as BrawlerEntry, Command, Controls, Counters, DisconnectReason, Error, Event,
    LinkState, LocalPlayer, LocalPlayerOp, LocalPlayerState, Peer, PeerConfig, PeerInfo, Phase,
    Pose, PoseFrame, Role, ScriptedInput,
};

/// The `log` target of this plugin's own lines.
pub const LOG_TARGET: &str = "bevy_og_brawler";

/// The most local players one client can hold: og-brawler's `kLocalPlayerCount`, indices 0 to 3.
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

/// The plugin's system sets: `Controls`, `Frame`, `Camera` and `Lend` in `PreUpdate`, `Present` in `Update`, `Stop`
/// in `Last`.
#[derive(SystemSet, Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum OgBrawlerSystems {
    /// Writes `LocalControls` from the devices, after Bevy's `InputSystems` and before `Frame`.
    Controls,
    /// Runs the `PeerCommand`s, sends the local-player requests, posts the local inputs, runs the peer's frame, starts its
    /// session once it can, refreshes `LocalPlayers`, clears a departed player's scripted input, writes the frame's
    /// `BrawlerEvent`s and reads `LocalPlayerNotice`.
    Frame,
    /// Writes the director's camera pose into `LentCameraPose`, after `Frame` and before `Lend`.
    Camera,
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
    frames: Vec<PoseFrame>,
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

/// The devices of each local player, posted before every frame while the session runs.
#[derive(Resource, Debug, Clone, Default, PartialEq)]
pub struct LocalControls {
    /// By local index; `None` posts nothing for that player.
    pub players: [Option<Controls>; MAX_LOCAL_PLAYERS],
}

/// A client's local players as of its last frame, one per index; empty on an authority.
#[derive(Resource, Debug, Clone, Default, PartialEq)]
pub struct LocalPlayers {
    players: Vec<LocalPlayer>,
}

impl LocalPlayers {
    /// The player at `local_index`.
    pub fn get(&self, local_index: u8) -> Option<&LocalPlayer> {
        self.players.get(usize::from(local_index))
    }

    /// Every index's player, by index.
    pub fn iter(&self) -> impl Iterator<Item = &LocalPlayer> + '_ {
        self.players.iter()
    }

    /// The players the server has seated and the roster lists.
    pub fn live(&self) -> impl Iterator<Item = &LocalPlayer> + '_ {
        self.players
            .iter()
            .filter(|player| player.state == LocalPlayerState::Live)
    }
}

/// The client's local-player notice as of its last frame (the local-player limit or a full session), for a HUD.
#[derive(Resource, Debug, Clone, Default, PartialEq, Eq)]
pub struct LocalPlayerNotice {
    /// The text to show now; `None` while there is none.
    pub text: Option<String>,
}

impl LocalPlayerNotice {
    /// Holds `now`; whether it is a new text to log.
    fn note(&mut self, now: Option<String>) -> bool {
        let new = now.is_some() && now != self.text;
        self.text = now;
        new
    }
}

/// One gameplay event the peer polled this frame, oldest first; a host acts on the confirmed ones.
#[derive(Message, Debug, Clone, Copy, PartialEq)]
pub struct BrawlerEvent(pub Event);

/// A match command for the authority's peer, run before its next frame; a client's peer refuses it.
#[derive(Message, Debug, Clone, Copy, PartialEq, Eq)]
pub struct PeerCommand(pub Command);

/// Asks the server for one more local player on this client: the lowest index not yet wanted.
#[derive(Message, Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct RequestLocalPlayerJoin;

/// Asks the server to remove this client's highest wanted local player; player 0 stays.
#[derive(Message, Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct RequestLocalPlayerLeave;

/// The entity of each registered brawler, by sim id.
#[derive(Resource, Debug, Clone, Default)]
pub struct BrawlerEntities {
    by_sim_id: BTreeMap<u32, Tagged>,
}

#[derive(Debug, Clone, Copy)]
struct Tagged {
    entity: Entity,
    local_index: Option<u8>,
    listed_otherwise: bool,
}

impl BrawlerEntities {
    /// The entity of `sim_id`, while it is registered.
    pub fn get(&self, sim_id: u32) -> Option<Entity> {
        self.by_sim_id.get(&sim_id).map(|tagged| tagged.entity)
    }

    /// The registered sim ids and their entities, by sim id.
    pub fn iter(&self) -> impl Iterator<Item = (u32, Entity)> + '_ {
        self.by_sim_id
            .iter()
            .map(|(sim_id, tagged)| (*sim_id, tagged.entity))
    }
}

/// A registered brawler; its fields are the listing at its spawn and do not change.
#[derive(Component, Debug, Clone, Copy, PartialEq, Eq)]
pub struct Brawler {
    /// The brawler's sim id.
    pub sim_id: u32,
    /// The local player index of one of this client's own brawlers.
    pub local_index: Option<u8>,
    /// Whether this peer drives the brawler.
    pub is_local: bool,
}

/// One of this client's local brawlers, with its local player index; set at spawn and kept until the despawn.
#[derive(Component, Debug, Clone, Copy, PartialEq, Eq)]
pub struct LocalBrawler {
    /// The local player index, 0 to 3.
    pub local_index: u8,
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

/// A brawler's presentation this frame: og-brawler's pose frame, simulation frame, relative to the anchor.
#[derive(Component, Debug, Clone, Copy, PartialEq)]
pub struct BrawlerPoseFrame {
    /// Whether the peer presented the brawler this frame.
    pub presented: bool,
    /// The brawler's tint, an index into og-brawler's palette.
    pub tint_index: i32,
    /// Whether one of this client's local players drives the brawler.
    pub local: bool,
    /// Whether the brawler stands on supporting ground.
    pub supported: bool,
    /// Whether the brawler is frozen.
    pub frozen: bool,
    /// The presented root.
    pub root: Vec3,
    /// The body's facing.
    pub facing: Quat,
    /// The guard's up direction.
    pub guard_up: Vec3,
}

impl Default for BrawlerPoseFrame {
    fn default() -> BrawlerPoseFrame {
        BrawlerPoseFrame {
            presented: false,
            tint_index: 0,
            local: false,
            supported: false,
            frozen: false,
            root: Vec3::ZERO,
            facing: Quat::IDENTITY,
            guard_up: Vec3::Y,
        }
    }
}

impl From<&PoseFrame> for BrawlerPoseFrame {
    fn from(frame: &PoseFrame) -> BrawlerPoseFrame {
        let [x, y, z, w] = frame.facing;
        BrawlerPoseFrame {
            presented: true,
            tint_index: frame.tint_index,
            local: frame.local,
            supported: frame.supported,
            frozen: frame.frozen,
            root: Vec3::from_array(frame.root),
            facing: Quat::from_xyzw(x, y, z, w),
            guard_up: Vec3::from_array(frame.guard_up),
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
                    frames: Vec::new(),
                });
            }
            Err(error) => status.fail(error, "create/open"),
        }
        app.insert_resource(status)
            .init_resource::<LocalScriptedInputs>()
            .init_resource::<LocalControls>()
            .init_resource::<LocalPlayers>()
            .init_resource::<BrawlerEntities>()
            .init_resource::<LocalPlayerNotice>()
            .add_message::<RequestLocalPlayerJoin>()
            .add_message::<RequestLocalPlayerLeave>()
            .add_message::<BrawlerEvent>()
            .add_message::<PeerCommand>()
            .configure_sets(PreUpdate, OgBrawlerSystems::Frame)
            .configure_sets(
                PreUpdate,
                OgBrawlerSystems::Controls
                    .after(InputSystems)
                    .before(OgBrawlerSystems::Frame),
            )
            .configure_sets(
                PreUpdate,
                OgBrawlerSystems::Camera
                    .after(OgBrawlerSystems::Frame)
                    .before(OgBrawlerSystems::Lend),
            )
            .configure_sets(Update, OgBrawlerSystems::Present)
            .configure_sets(Last, OgBrawlerSystems::Stop)
            .add_systems(
                PreUpdate,
                (
                    stream_terrain,
                    run_commands,
                    drive_peer,
                    poll_events,
                    read_local_player_notice,
                )
                    .chain()
                    .in_set(OgBrawlerSystems::Frame),
            )
            .add_systems(Update, present_brawlers.in_set(OgBrawlerSystems::Present))
            .add_systems(Last, stop_on_exit.in_set(OgBrawlerSystems::Stop));
        camera_lend::install(app);
        camera::install(app);
    }
}

fn open_peer(config: &PeerConfig) -> og_brawler::Result<Peer> {
    let mut peer = Peer::create(config)?;
    peer.open()?;
    Ok(peer)
}

fn stream_terrain(
    peer: Option<NonSendMut<BrawlerPeer>>,
    terrain: Option<NonSendMut<BrawlerTerrain>>,
    mut status: ResMut<PeerStatus>,
) {
    let (Some(mut peer), Some(mut terrain)) = (peer, terrain) else {
        return;
    };
    if !matches!(status.phase, Phase::Opened | Phase::Started) {
        return;
    }
    if let Err(error) = terrain::stream(&mut peer.peer, &mut terrain) {
        status.fail(error, "stream_terrain");
    }
}

/// What the host posts for its local players each frame: the scripted inputs and the device controls.
#[derive(SystemParam)]
struct LocalPosts<'w> {
    inputs: ResMut<'w, LocalScriptedInputs>,
    controls: Res<'w, LocalControls>,
}

fn drive_peer(
    peer: Option<NonSendMut<BrawlerPeer>>,
    time: Res<Time<Real>>,
    mut posts: LocalPosts,
    mut joins: MessageReader<RequestLocalPlayerJoin>,
    mut leaves: MessageReader<RequestLocalPlayerLeave>,
    mut status: ResMut<PeerStatus>,
    mut local_players: ResMut<LocalPlayers>,
) {
    let requests: Vec<LocalPlayerOp> = joins
        .read()
        .map(|_| LocalPlayerOp::Join)
        .chain(leaves.read().map(|_| LocalPlayerOp::Leave))
        .collect();
    let Some(mut peer) = peer else {
        return;
    };
    let live_before: Vec<u8> = local_players
        .live()
        .map(|player| player.local_index)
        .collect();
    let frame = Frame {
        delta: time.delta(),
        requests: &requests,
        inputs: &posts.inputs,
        controls: &posts.controls,
    };
    drive(&mut peer.peer, &frame, &mut status, &mut local_players);
    // ⛔G-06  docs/BevyOgBrawler-guards.md
    clear_departed(&live_before, &local_players, &mut posts.inputs);
}

fn run_commands(peer: Option<NonSendMut<BrawlerPeer>>, mut commands: MessageReader<PeerCommand>) {
    let Some(mut peer) = peer else {
        commands.clear();
        return;
    };
    for &PeerCommand(command) in commands.read() {
        match peer.peer.command(command) {
            Ok(()) => log::info!(target: LOG_TARGET, "[OgBevy.Command] {command:?} ok"),
            Err(error) => {
                log::warn!(target: LOG_TARGET, "[OgBevy.Command] {command:?} refused: {error}")
            }
        }
    }
}

fn poll_events(
    peer: Option<NonSendMut<BrawlerPeer>>,
    mut status: ResMut<PeerStatus>,
    mut events: MessageWriter<BrawlerEvent>,
) {
    let Some(mut peer) = peer else {
        return;
    };
    if status.phase != Phase::Started {
        return;
    }
    if let Err(error) = take_events(&mut peer.peer, &mut events) {
        status.fail(error, "poll_events");
    }
}

fn take_events(
    peer: &mut Peer,
    events: &mut MessageWriter<BrawlerEvent>,
) -> og_brawler::Result<()> {
    let mut polled = Vec::new();
    peer.poll_events_into(&mut polled)?;
    for event in polled {
        log::info!(
            target: LOG_TARGET,
            "[OgBevy.Event] tick={} kind={} id={} other={} state={} was_predicted={} observed={} world=({:.4},{:.4},{:.4})",
            event.tick,
            event.kind.name(),
            event.sim_id,
            event.other_id,
            event.state.name(),
            u8::from(event.was_predicted),
            event.observed_tick,
            event.world[0],
            event.world[1],
            event.world[2]
        );
        events.write(BrawlerEvent(event));
    }
    Ok(())
}

fn clear_departed(live_before: &[u8], now: &LocalPlayers, inputs: &mut LocalScriptedInputs) {
    for &local_index in live_before {
        let still_live = now
            .get(local_index)
            .is_some_and(|player| player.state == LocalPlayerState::Live);
        let Some(slot) = inputs.players.get_mut(usize::from(local_index)) else {
            continue;
        };
        if still_live || slot.is_none() {
            continue;
        }
        *slot = None;
        log::info!(
            target: LOG_TARGET,
            "[OgBevy.LocalPlayer] index={local_index} left Live: its scripted input is cleared"
        );
    }
}

fn read_local_player_notice(
    peer: Option<NonSend<BrawlerPeer>>,
    mut status: ResMut<PeerStatus>,
    mut notice: ResMut<LocalPlayerNotice>,
) {
    let Some(peer) = peer else {
        return;
    };
    if status.role != Role::Client || !matches!(status.phase, Phase::Opened | Phase::Started) {
        return;
    }
    match peer.peer.local_player_notice() {
        Ok(now) => {
            if notice.note(now) {
                log::info!(
                    target: LOG_TARGET,
                    "[LocalPlayer.Notice] {}",
                    notice.text.as_deref().unwrap_or_default()
                );
            }
        }
        Err(error) => status.fail(error, "local_player_notice"),
    }
}

struct Frame<'a> {
    delta: Duration,
    requests: &'a [LocalPlayerOp],
    inputs: &'a LocalScriptedInputs,
    controls: &'a LocalControls,
}

trait FrameDoor {
    fn local_player_request(&mut self, op: LocalPlayerOp) -> og_brawler::Result<u8>;
    fn set_scripted_input(
        &mut self,
        local_index: u8,
        input: &ScriptedInput,
    ) -> og_brawler::Result<()>;
    fn set_controls(&mut self, local_index: u8, controls: &Controls) -> og_brawler::Result<()>;
    fn frame(&mut self, frame_delta: Duration) -> og_brawler::Result<()>;
    fn start_session(&mut self) -> og_brawler::Result<()>;
    fn info(&self) -> og_brawler::Result<PeerInfo>;
    fn counters(&self) -> og_brawler::Result<Counters>;
    fn local_players(&self) -> og_brawler::Result<Vec<LocalPlayer>>;
}

impl FrameDoor for Peer {
    fn local_player_request(&mut self, op: LocalPlayerOp) -> og_brawler::Result<u8> {
        match op {
            LocalPlayerOp::Join => Peer::local_player_join(self),
            LocalPlayerOp::Leave => Peer::local_player_leave(self),
        }
    }

    fn set_scripted_input(
        &mut self,
        local_index: u8,
        input: &ScriptedInput,
    ) -> og_brawler::Result<()> {
        Peer::set_scripted_input(self, local_index, input)
    }

    fn set_controls(&mut self, local_index: u8, controls: &Controls) -> og_brawler::Result<()> {
        Peer::set_controls(self, local_index, controls)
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

    fn local_players(&self) -> og_brawler::Result<Vec<LocalPlayer>> {
        Peer::local_players(self)
    }
}

fn send_requests<P: FrameDoor>(peer: &mut P, requests: &[LocalPlayerOp]) {
    for &op in requests {
        match peer.local_player_request(op) {
            Ok(local_index) => log::info!(
                target: LOG_TARGET,
                "[OgBevy.LocalPlayer] request op={op:?} index={local_index}"
            ),
            Err(error) => log::warn!(
                target: LOG_TARGET,
                "[OgBevy.LocalPlayer] request op={op:?} not sent: {error}"
            ),
        }
    }
}

fn refresh_local_players<P: FrameDoor>(
    peer: &P,
    status: &mut PeerStatus,
    local_players: &mut LocalPlayers,
) {
    let players = match peer.local_players() {
        Ok(players) => players,
        Err(error) => {
            status.fail(error, "local_players");
            return;
        }
    };
    for player in &players {
        if local_players.get(player.local_index) == Some(player) {
            continue;
        }
        log::info!(
            target: LOG_TARGET,
            "[OgBevy.LocalPlayer] index={} state={:?} sim_id={} refusal={} serial={}",
            player.local_index,
            player.state,
            player.sim_id.unwrap_or(0),
            player
                .last_refusal
                .map_or_else(|| "none".to_owned(), |refusal| format!("{refusal:?}")),
            player.refusal_serial
        );
    }
    local_players.players = players;
}

fn drive<P: FrameDoor>(
    peer: &mut P,
    frame: &Frame<'_>,
    status: &mut PeerStatus,
    local_players: &mut LocalPlayers,
) {
    if !matches!(status.phase, Phase::Opened | Phase::Started) {
        if !frame.requests.is_empty() {
            log::warn!(
                target: LOG_TARGET,
                "[OgBevy.LocalPlayer] {} request(s) not sent: the peer is {:?}",
                frame.requests.len(),
                status.phase
            );
        }
        return;
    }
    send_requests(peer, frame.requests);
    if status.started() && status.role == Role::Client {
        for (local_index, input) in (0u8..).zip(frame.inputs.players.iter()) {
            if let Some(input) = input
                && let Err(error) = peer.set_scripted_input(local_index, input)
            {
                status.fail(error, "set_scripted_input");
            }
        }
        for (local_index, controls) in (0u8..).zip(frame.controls.players.iter()) {
            if let Some(controls) = controls
                && let Err(error) = peer.set_controls(local_index, controls)
            {
                status.fail(error, "set_controls");
            }
        }
    }
    if let Err(error) = peer.frame(frame.delta) {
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
    if status.role == Role::Client {
        refresh_local_players(peer, status, local_players);
    }
}

fn present_brawlers(
    mut commands: Commands,
    peer: Option<NonSendMut<BrawlerPeer>>,
    mut entities: ResMut<BrawlerEntities>,
    mut poses: Query<(&mut BrawlerPose, &mut BrawlerPoseFrame)>,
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
        frames,
    } = &mut *peer;
    if let Err(error) = peer.brawlers_into(entries) {
        status.fail(error, "brawlers");
        return;
    }
    sync_brawlers(&mut commands, &mut entities, entries);
    if let Err(error) = peer.poses_into(pose_list) {
        status.fail(error, "poses");
        return;
    }
    for pose in pose_list.iter() {
        if let Some(entity) = entities.get(pose.sim_id)
            && let Ok((mut target, _)) = poses.get_mut(entity)
        {
            *target = BrawlerPose::from(pose);
        }
    }
    if let Err(error) = peer.present_into(frames) {
        status.fail(error, "present");
        return;
    }
    for (_, mut frame) in poses.iter_mut() {
        frame.presented = false;
    }
    for frame in frames.iter() {
        if let Some(entity) = entities.get(frame.sim_id)
            && let Ok((_, mut target)) = poses.get_mut(entity)
        {
            *target = BrawlerPoseFrame::from(frame);
        }
    }
}

fn sync_brawlers(
    commands: &mut Commands,
    entities: &mut BrawlerEntities,
    entries: &[BrawlerEntry],
) {
    let gone: Vec<u32> = entities
        .by_sim_id
        .keys()
        .copied()
        .filter(|sim_id| !entries.iter().any(|entry| entry.sim_id == *sim_id))
        .collect();
    for sim_id in gone {
        if let Some(tagged) = entities.by_sim_id.remove(&sim_id) {
            commands.entity(tagged.entity).despawn();
            log::info!(target: LOG_TARGET, "[OgBevy.Brawler] despawned sim_id={sim_id}");
        }
    }
    for entry in entries.iter() {
        if let Some(tagged) = entities.by_sim_id.get_mut(&entry.sim_id) {
            // ⛔G-01  docs/BevyOgBrawler-guards.md
            note_listed_otherwise(entry, tagged);
            continue;
        }
        let local_index = local_index_of(entry);
        let mut spawned = commands.spawn((
            Brawler {
                sim_id: entry.sim_id,
                local_index: entry.local_index,
                is_local: entry.is_local,
            },
            BrawlerPose::default(),
            BrawlerPoseFrame::default(),
        ));
        if let Some(local_index) = local_index {
            spawned.insert(LocalBrawler { local_index });
        }
        entities.by_sim_id.insert(
            entry.sim_id,
            Tagged {
                entity: spawned.id(),
                local_index,
                listed_otherwise: false,
            },
        );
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
}

fn local_index_of(entry: &BrawlerEntry) -> Option<u8> {
    entry.local_index.filter(|_| entry.is_local)
}

fn index_text(local_index: Option<u8>) -> String {
    local_index.map_or_else(|| "none".to_owned(), |index| index.to_string())
}

fn note_listed_otherwise(entry: &BrawlerEntry, tagged: &mut Tagged) {
    let listed = local_index_of(entry);
    if listed == tagged.local_index || tagged.listed_otherwise {
        return;
    }
    tagged.listed_otherwise = true;
    log::info!(
        target: LOG_TARGET,
        "[OgBevy.Brawler] listed sim_id={} local_index={} kept local_index={}",
        entry.sim_id,
        index_text(listed),
        index_text(tagged.local_index)
    );
}

fn stop_on_exit(
    mut exits: MessageReader<AppExit>,
    peer: Option<NonSendMut<BrawlerPeer>>,
    mut status: ResMut<PeerStatus>,
    mut events: MessageWriter<BrawlerEvent>,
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
    let started = status.phase == Phase::Started;
    let stopped = peer.stop();
    if let Ok(info) = peer.info() {
        status.note(info);
    }
    // ⛔G-07  docs/BevyOgBrawler-guards.md
    if started && let Err(error) = take_events(peer, &mut events) {
        log::warn!(target: LOG_TARGET, "[OgBevy.Event] the events drained at stop were not read: {error}");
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
    use core::cell::RefCell;

    use super::*;

    struct Recorder {
        calls: RefCell<Vec<String>>,
        ready: bool,
        started: bool,
        role: Role,
        players: Vec<LocalPlayer>,
    }

    impl Recorder {
        fn new(ready: bool) -> Recorder {
            Recorder {
                calls: RefCell::new(Vec::new()),
                ready,
                started: false,
                role: Role::Client,
                players: vec![player(0, LocalPlayerState::Live, Some(1))],
            }
        }

        fn record(&self, call: String) {
            self.calls.borrow_mut().push(call);
        }

        fn take(&self) -> Vec<String> {
            self.calls.take()
        }
    }

    fn player(local_index: u8, state: LocalPlayerState, sim_id: Option<u32>) -> LocalPlayer {
        LocalPlayer {
            local_index,
            state,
            sim_id,
            last_refusal: None,
            refusal_serial: 0,
        }
    }

    impl FrameDoor for Recorder {
        fn local_player_request(&mut self, op: LocalPlayerOp) -> og_brawler::Result<u8> {
            self.record(format!("request {op:?}"));
            match op {
                LocalPlayerOp::Join => Ok(1),
                LocalPlayerOp::Leave => Err(Error::NoLocalPlayer),
            }
        }

        fn set_scripted_input(
            &mut self,
            local_index: u8,
            _input: &ScriptedInput,
        ) -> og_brawler::Result<()> {
            self.record(format!("input {local_index}"));
            Ok(())
        }

        fn set_controls(
            &mut self,
            local_index: u8,
            _controls: &Controls,
        ) -> og_brawler::Result<()> {
            self.record(format!("controls {local_index}"));
            Ok(())
        }

        fn frame(&mut self, _frame_delta: Duration) -> og_brawler::Result<()> {
            self.record("frame".to_owned());
            Ok(())
        }

        fn start_session(&mut self) -> og_brawler::Result<()> {
            self.record("start".to_owned());
            if self.ready {
                self.started = true;
                Ok(())
            } else {
                Err(Error::NotReady)
            }
        }

        fn info(&self) -> og_brawler::Result<PeerInfo> {
            Ok(PeerInfo {
                role: self.role,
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

        fn local_players(&self) -> og_brawler::Result<Vec<LocalPlayer>> {
            self.record("local_players".to_owned());
            if self.role == Role::Authority {
                return Err(Error::WrongRole);
            }
            Ok(self.players.clone())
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

    fn run(
        peer: &mut Recorder,
        requests: &[LocalPlayerOp],
        inputs: &LocalScriptedInputs,
        status: &mut PeerStatus,
        players: &mut LocalPlayers,
    ) {
        let frame = Frame {
            delta: Duration::from_millis(10),
            requests,
            inputs,
            controls: &LocalControls::default(),
        };
        drive(peer, &frame, status, players);
    }

    #[test]
    fn a_started_client_posts_every_local_input_before_its_frame_and_starts_nothing() {
        let mut peer = Recorder::new(true);
        peer.started = true;
        let mut status = PeerStatus {
            phase: Phase::Started,
            ..opened_client()
        };
        let mut players = LocalPlayers::default();
        run(
            &mut peer,
            &[],
            &inputs_for(&[0, 2]),
            &mut status,
            &mut players,
        );
        assert_eq!(
            peer.take(),
            ["input 0", "input 2", "frame", "local_players"]
        );
        assert_eq!(status.error, None);
    }

    #[test]
    fn a_started_client_posts_every_local_controls_before_its_frame_and_an_opened_one_none() {
        let mut controls = LocalControls::default();
        controls.players[0] = Some(Controls::default());
        controls.players[3] = Some(Controls::default());
        let started_frame = |peer: &mut Recorder, status: &mut PeerStatus| {
            let frame = Frame {
                delta: Duration::from_millis(10),
                requests: &[],
                inputs: &inputs_for(&[1]),
                controls: &controls,
            };
            drive(peer, &frame, status, &mut LocalPlayers::default());
        };
        let mut peer = Recorder::new(true);
        let mut status = opened_client();
        started_frame(&mut peer, &mut status);
        assert_eq!(peer.take(), ["frame", "start", "local_players"]);
        started_frame(&mut peer, &mut status);
        assert_eq!(
            peer.take(),
            [
                "input 1",
                "controls 0",
                "controls 3",
                "frame",
                "local_players"
            ]
        );
        assert_eq!(status.error, None);
    }

    #[test]
    fn an_opened_client_frames_then_starts_and_posts_no_input_until_started() {
        let mut peer = Recorder::new(false);
        let mut status = opened_client();
        let mut players = LocalPlayers::default();
        let inputs = inputs_for(&[0]);
        run(&mut peer, &[], &inputs, &mut status, &mut players);
        assert_eq!(peer.take(), ["frame", "start", "local_players"]);
        assert_eq!(status.phase, Phase::Opened);
        assert_eq!(status.error, None);

        peer.ready = true;
        run(&mut peer, &[], &inputs, &mut status, &mut players);
        assert_eq!(peer.take(), ["frame", "start", "local_players"]);
        assert_eq!(status.phase, Phase::Started);

        run(&mut peer, &[], &inputs, &mut status, &mut players);
        assert_eq!(peer.take(), ["input 0", "frame", "local_players"]);
    }

    #[test]
    fn an_authority_posts_no_input_and_a_stopped_peer_is_not_driven() {
        let mut peer = Recorder::new(true);
        peer.started = true;
        peer.role = Role::Authority;
        let mut status = PeerStatus {
            phase: Phase::Started,
            ..PeerStatus::new(Role::Authority)
        };
        let mut players = LocalPlayers::default();
        run(&mut peer, &[], &inputs_for(&[0]), &mut status, &mut players);
        assert_eq!(peer.take(), ["frame"]);
        assert_eq!(status.error, None);
        assert_eq!(players, LocalPlayers::default());

        status.phase = Phase::Stopped;
        run(
            &mut peer,
            &[LocalPlayerOp::Join],
            &inputs_for(&[0]),
            &mut status,
            &mut players,
        );
        assert!(peer.take().is_empty());
    }

    #[test]
    fn requests_go_out_before_the_frame_and_the_local_players_are_read_after_it() {
        let mut peer = Recorder::new(true);
        peer.started = true;
        let mut status = PeerStatus {
            phase: Phase::Started,
            ..opened_client()
        };
        let mut players = LocalPlayers::default();
        run(
            &mut peer,
            &[LocalPlayerOp::Join, LocalPlayerOp::Leave],
            &inputs_for(&[0, 1]),
            &mut status,
            &mut players,
        );
        assert_eq!(
            peer.take(),
            [
                "request Join",
                "request Leave",
                "input 0",
                "input 1",
                "frame",
                "local_players"
            ]
        );
        assert_eq!(status.error, None, "a refused request is not a peer error");
        assert_eq!(players.live().count(), 1);

        peer.players = vec![
            player(0, LocalPlayerState::Live, Some(1)),
            player(1, LocalPlayerState::Live, Some(4)),
        ];
        run(&mut peer, &[], &inputs_for(&[]), &mut status, &mut players);
        assert_eq!(
            players.get(1),
            Some(&player(1, LocalPlayerState::Live, Some(4)))
        );
        assert_eq!(
            players
                .live()
                .map(|player| player.local_index)
                .collect::<Vec<_>>(),
            [0, 1]
        );
        assert_eq!(players.get(2), None);
    }

    #[test]
    fn a_player_that_leaves_live_has_its_scripted_input_cleared_and_the_others_keep_theirs() {
        let mut inputs = inputs_for(&[0, 1, 2]);
        let now = LocalPlayers {
            players: vec![
                player(0, LocalPlayerState::Live, Some(1)),
                player(1, LocalPlayerState::Leaving, Some(4)),
                player(2, LocalPlayerState::Live, Some(5)),
            ],
        };
        clear_departed(&[0, 1, 2], &now, &mut inputs);
        assert!(inputs.players[0].is_some());
        assert!(inputs.players[1].is_none());
        assert!(inputs.players[2].is_some());
        inputs.players[3] = Some(ScriptedInput::default());
        clear_departed(&[0, 2], &now, &mut inputs);
        assert!(
            inputs.players[3].is_some(),
            "an index that was not Live keeps what the host set"
        );
    }

    #[test]
    fn a_notice_is_new_once_per_text_and_again_after_it_went_away() {
        let mut notice = LocalPlayerNotice::default();
        assert!(!notice.note(None));
        assert!(notice.note(Some("limit".to_owned())));
        assert!(!notice.note(Some("limit".to_owned())));
        assert!(notice.note(Some("full".to_owned())));
        assert!(!notice.note(None));
        assert_eq!(notice.text, None);
        assert!(notice.note(Some("full".to_owned())));
    }

    fn entry(sim_id: u32, local_index: Option<u8>) -> BrawlerEntry {
        BrawlerEntry {
            sim_id,
            local_index,
            is_local: local_index.is_some(),
        }
    }

    #[derive(Resource, Default)]
    struct Listing(Vec<BrawlerEntry>);

    fn sync_from_listing(
        mut commands: Commands,
        mut entities: ResMut<BrawlerEntities>,
        listing: Res<Listing>,
    ) {
        sync_brawlers(&mut commands, &mut entities, &listing.0);
    }

    fn tags(app: &mut App) -> Vec<(u32, bool, Option<u8>, Option<u8>)> {
        let mut query = app.world_mut().query::<(&Brawler, Option<&LocalBrawler>)>();
        let mut out: Vec<_> = query
            .iter(app.world())
            .map(|(brawler, local)| {
                (
                    brawler.sim_id,
                    brawler.is_local,
                    brawler.local_index,
                    local.map(|local| local.local_index),
                )
            })
            .collect();
        out.sort();
        out
    }

    #[test]
    fn an_entity_keeps_the_tags_of_its_spawn_while_the_listing_flickers_until_its_despawn() {
        let mut app = App::new();
        app.init_resource::<BrawlerEntities>()
            .init_resource::<Listing>()
            .add_systems(Update, sync_from_listing);
        let listings = [
            vec![entry(1, Some(0)), entry(4, Some(1)), entry(2, None)],
            vec![entry(1, Some(0)), entry(4, None), entry(2, None)],
            vec![entry(1, Some(0)), entry(4, Some(1)), entry(2, Some(3))],
            vec![entry(1, Some(0)), entry(2, None)],
        ];
        let mut seen = Vec::new();
        for listing in listings {
            app.world_mut().resource_mut::<Listing>().0 = listing;
            app.update();
            seen.push(tags(&mut app));
        }
        let spawned = vec![
            (1, true, Some(0), Some(0)),
            (2, false, None, None),
            (4, true, Some(1), Some(1)),
        ];
        assert_eq!(seen[0], spawned);
        assert_eq!(seen[1], spawned, "a remote listing of 4 does not untag it");
        assert_eq!(seen[2], spawned, "a local listing of 2 does not tag it");
        assert_eq!(
            seen[3],
            vec![(1, true, Some(0), Some(0)), (2, false, None, None)]
        );
        let entities = app.world().resource::<BrawlerEntities>();
        assert!(entities.by_sim_id[&2].listed_otherwise);
        assert!(!entities.by_sim_id[&1].listed_otherwise);
    }

    #[test]
    fn a_listing_that_differs_from_the_spawn_keeps_the_spawn_tag_and_is_noted_once() {
        let mut tagged = Tagged {
            entity: Entity::PLACEHOLDER,
            local_index: Some(1),
            listed_otherwise: false,
        };
        note_listed_otherwise(&entry(4, Some(1)), &mut tagged);
        assert!(!tagged.listed_otherwise);
        note_listed_otherwise(&entry(4, None), &mut tagged);
        assert!(tagged.listed_otherwise);
        assert_eq!(tagged.local_index, Some(1));
        assert_eq!(local_index_of(&entry(4, None)), None);
        assert_eq!(
            local_index_of(&BrawlerEntry {
                sim_id: 4,
                local_index: Some(1),
                is_local: false,
            }),
            None
        );
    }
}
