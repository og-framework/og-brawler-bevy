// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCrates-rationale.md

use og_brawler_sys as sys;

/// A peer's role: the dedicated authority or a predicting client.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum Role {
    /// `OGB_ROLE_AUTHORITY`.
    Authority,
    /// `OGB_ROLE_CLIENT`.
    Client,
}

impl Role {
    pub(crate) const fn raw(self) -> u32 {
        match self {
            Role::Authority => sys::OGB_ROLE_AUTHORITY,
            Role::Client => sys::OGB_ROLE_CLIENT,
        }
    }

    pub(crate) const fn from_raw(raw: u32) -> Option<Role> {
        match raw {
            sys::OGB_ROLE_AUTHORITY => Some(Role::Authority),
            sys::OGB_ROLE_CLIENT => Some(Role::Client),
            _ => None,
        }
    }
}

/// Where a peer is in its lifecycle.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum Phase {
    /// `OGB_PHASE_CREATED`.
    Created,
    /// `OGB_PHASE_OPENED`.
    Opened,
    /// `OGB_PHASE_STARTED`.
    Started,
    /// `OGB_PHASE_STOPPED`.
    Stopped,
    /// A value this crate does not name.
    Other(u32),
}

impl Phase {
    const fn from_raw(raw: u32) -> Phase {
        match raw {
            sys::OGB_PHASE_CREATED => Phase::Created,
            sys::OGB_PHASE_OPENED => Phase::Opened,
            sys::OGB_PHASE_STARTED => Phase::Started,
            sys::OGB_PHASE_STOPPED => Phase::Stopped,
            other => Phase::Other(other),
        }
    }
}

/// The state of a peer's og-net link.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum LinkState {
    /// `OGB_LINK_NONE`.
    None,
    /// `OGB_LINK_CONNECTING`.
    Connecting,
    /// `OGB_LINK_CONNECTED`.
    Connected,
    /// `OGB_LINK_DISCONNECTED`.
    Disconnected,
    /// A value this crate does not name.
    Other(u32),
}

impl LinkState {
    const fn from_raw(raw: u32) -> LinkState {
        match raw {
            sys::OGB_LINK_NONE => LinkState::None,
            sys::OGB_LINK_CONNECTING => LinkState::Connecting,
            sys::OGB_LINK_CONNECTED => LinkState::Connected,
            sys::OGB_LINK_DISCONNECTED => LinkState::Disconnected,
            other => LinkState::Other(other),
        }
    }
}

/// Why a client's link went down.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum DisconnectReason {
    /// `OGB_DISCONNECT_NONE`.
    None,
    /// `OGB_DISCONNECT_TIMEOUT`.
    Timeout,
    /// `OGB_DISCONNECT_CLOSED_BY_PEER`.
    ClosedByPeer,
    /// `OGB_DISCONNECT_LOCAL_CLOSE`.
    LocalClose,
    /// `OGB_DISCONNECT_RESUME_FAILED`.
    ResumeFailed,
    /// `OGB_DISCONNECT_PROTOCOL_ERROR`.
    ProtocolError,
    /// `OGB_DISCONNECT_REJECTED`.
    Rejected,
    /// `OGB_DISCONNECT_CONNECT_FAILED`.
    ConnectFailed,
    /// `OGB_DISCONNECT_SERVER_KEY_MISMATCH`.
    ServerKeyMismatch,
    /// A value this crate does not name.
    Other(u32),
}

impl DisconnectReason {
    const fn from_raw(raw: u32) -> DisconnectReason {
        match raw {
            sys::OGB_DISCONNECT_NONE => DisconnectReason::None,
            sys::OGB_DISCONNECT_TIMEOUT => DisconnectReason::Timeout,
            sys::OGB_DISCONNECT_CLOSED_BY_PEER => DisconnectReason::ClosedByPeer,
            sys::OGB_DISCONNECT_LOCAL_CLOSE => DisconnectReason::LocalClose,
            sys::OGB_DISCONNECT_RESUME_FAILED => DisconnectReason::ResumeFailed,
            sys::OGB_DISCONNECT_PROTOCOL_ERROR => DisconnectReason::ProtocolError,
            sys::OGB_DISCONNECT_REJECTED => DisconnectReason::Rejected,
            sys::OGB_DISCONNECT_CONNECT_FAILED => DisconnectReason::ConnectFailed,
            sys::OGB_DISCONNECT_SERVER_KEY_MISMATCH => DisconnectReason::ServerKeyMismatch,
            other => DisconnectReason::Other(other),
        }
    }
}

/// A peer's state, from `ogb_peer_info_get`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct PeerInfo {
    /// The peer's role.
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
}

impl PeerInfo {
    pub(crate) fn from_raw(raw: &sys::ogb_peer_info) -> PeerInfo {
        PeerInfo {
            role: Role::from_raw(raw.role).unwrap_or(Role::Client),
            phase: Phase::from_raw(raw.phase),
            link_state: LinkState::from_raw(raw.link_state),
            disconnect_reason: DisconnectReason::from_raw(raw.disconnect_reason),
            bound_port: raw.bound_port,
            own_sim_id: (raw.own_sim_id != 0).then_some(raw.own_sim_id),
        }
    }
}

/// A peer's diagnostic counters, from `ogb_peer_counters`.
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct Counters {
    /// Frames since creation.
    pub frames: u64,
    /// Brawlers registered.
    pub brawlers_registered: u32,
    /// Registrations refused.
    pub registration_refusals: u32,
    /// Connections joined (authority).
    pub connections_joined: u32,
    /// Connections left (authority).
    pub connections_left: u32,
    /// The prediction tick, once started.
    pub prediction_tick: u32,
    /// The authority tick, once started.
    pub authority_tick: u32,
    /// The clock's stalls.
    pub clock_stalls: u32,
    /// The clock's skips.
    pub clock_skips: u32,
    /// The clock's hard resyncs.
    pub clock_hard_resyncs: u32,
    /// Local-player requests sent (client).
    pub local_player_requests: u32,
    /// Local-player refusals taken from the server (client).
    pub local_player_refusals: u32,
    /// Local-player refusals the link dropped from its full queue (client).
    pub local_player_refusals_dropped: u32,
    /// Scripted inputs dropped for a local index that is not live (client).
    pub local_inputs_dropped: u32,
    /// Free session seats, once started (authority).
    pub seats_free: u32,
    /// Terrain chunks inserted into the simulation.
    pub chunks_added: u32,
    /// Terrain chunks removed from the simulation.
    pub chunks_removed: u32,
    /// Terrain chunks loaded now.
    pub chunks_loaded: u32,
    /// Chunks wanted while a body was already within the guard distance.
    pub chunks_late: u32,
    /// Chunks refused because their slot was held.
    pub slot_collisions: u32,
    /// Chunk offers refused for a content hash that did not match.
    pub offers_refused: u32,
    /// Outward crossings of the anchor range by a counted brawler.
    pub anchor_range_crossings: u32,
}

impl Counters {
    pub(crate) fn from_raw(raw: &sys::ogb_counters) -> Counters {
        Counters {
            frames: raw.frames,
            brawlers_registered: raw.brawlers_registered,
            registration_refusals: raw.registration_refusals,
            connections_joined: raw.connections_joined,
            connections_left: raw.connections_left,
            prediction_tick: raw.prediction_tick,
            authority_tick: raw.authority_tick,
            clock_stalls: raw.clock_stalls,
            clock_skips: raw.clock_skips,
            clock_hard_resyncs: raw.clock_hard_resyncs,
            local_player_requests: raw.local_player_requests,
            local_player_refusals: raw.local_player_refusals,
            local_player_refusals_dropped: raw.local_player_refusals_dropped,
            local_inputs_dropped: raw.local_inputs_dropped,
            seats_free: raw.seats_free,
            chunks_added: raw.chunks_added,
            chunks_removed: raw.chunks_removed,
            chunks_loaded: raw.chunks_loaded,
            chunks_late: raw.chunks_late,
            slot_collisions: raw.slot_collisions,
            offers_refused: raw.offers_refused,
            anchor_range_crossings: raw.anchor_range_crossings,
        }
    }
}

/// A registered brawler, from `ogb_peer_brawlers`.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub struct Brawler {
    /// The brawler's sim id.
    pub sim_id: u32,
    /// The local player index of a client's own brawler; `None` for every other brawler.
    pub local_index: Option<u8>,
    /// Whether this peer drives the brawler.
    pub is_local: bool,
}

impl Brawler {
    pub(crate) fn from_raw(raw: &sys::ogb_brawler) -> Brawler {
        Brawler {
            sim_id: raw.sim_id,
            local_index: (u32::from(raw.local_index) != sys::OGB_NO_LOCAL_INDEX)
                .then_some(raw.local_index),
            is_local: raw.is_local != 0,
        }
    }
}

/// A brawler's presented pose, from `ogb_peer_poses`.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Pose {
    /// The brawler's sim id.
    pub sim_id: u32,
    /// Whether the presenter has written this pose.
    pub applied: bool,
    /// Whether `rotation` is the presenter's; identity otherwise.
    pub has_rotation: bool,
    /// The position in the simulation frame, metres, relative to the anchor.
    pub local: [f32; 3],
    /// The rotation as a quaternion, (x, y, z, w).
    pub rotation: [f32; 4],
    /// The position in the world, metres: the anchor plus `local`.
    pub world: [f64; 3],
}

impl Pose {
    pub(crate) fn from_raw(raw: &sys::ogb_pose) -> Pose {
        Pose {
            sim_id: raw.sim_id,
            applied: raw.flags & sys::OGB_POSE_APPLIED != 0,
            has_rotation: raw.flags & sys::OGB_POSE_HAS_ROTATION != 0,
            local: raw.local,
            rotation: raw.rotation,
            world: raw.world,
        }
    }
}

/// The synced input fields of one local brawler, for `Peer::set_scripted_input`.
#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub struct ScriptedInput {
    /// The aim direction, simulation frame.
    pub aim_direction: [f32; 3],
    /// The move stick, x and y.
    pub move_stick: [f32; 2],
    /// The move direction in the world, simulation frame.
    pub move_direction_world: [f32; 3],
    /// The triggered action id; 0 is no action.
    pub triggered_action_id: u32,
    /// The left attack button.
    pub attack_left: bool,
    /// The right attack button.
    pub attack_right: bool,
    /// og-brawler's input flags; bit 0 holds the guard.
    pub flags: u8,
}

impl ScriptedInput {
    pub(crate) fn to_raw(self) -> sys::ogb_scripted_input {
        sys::ogb_scripted_input {
            struct_size: core::mem::size_of::<sys::ogb_scripted_input>() as u32,
            abi_version: sys::OGB_ABI_VERSION,
            aim_direction: self.aim_direction,
            move_stick: self.move_stick,
            move_direction_world: self.move_direction_world,
            triggered_action_id: self.triggered_action_id,
            attack_left: u8::from(self.attack_left),
            attack_right: u8::from(self.attack_right),
            flags: self.flags,
            reserved0: 0,
        }
    }
}

/// A movement scheme a scheme key selects, for `Controls::scheme`: og-brawler's `MovementScheme`.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum MovementScheme {
    /// `OGB_SCHEME_CAMERA_RELATIVE`.
    CameraRelative,
    /// `OGB_SCHEME_AIM_RELATIVE`.
    AimRelative,
    /// `OGB_SCHEME_MOVE_RELATIVE_AIM`.
    MoveRelativeAim,
    /// `OGB_SCHEME_AIM_RELATIVE_SWAPPED`.
    AimRelativeSwapped,
}

impl MovementScheme {
    pub(crate) const fn to_raw(self) -> u32 {
        match self {
            MovementScheme::CameraRelative => sys::OGB_SCHEME_CAMERA_RELATIVE,
            MovementScheme::AimRelative => sys::OGB_SCHEME_AIM_RELATIVE,
            MovementScheme::MoveRelativeAim => sys::OGB_SCHEME_MOVE_RELATIVE_AIM,
            MovementScheme::AimRelativeSwapped => sys::OGB_SCHEME_AIM_RELATIVE_SWAPPED,
        }
    }
}

/// The cursor of a local player's window, for `Controls::cursor`.
#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub struct Cursor {
    /// The cursor's position in the window, pixels.
    pub position: [f32; 2],
    /// The ray through the cursor: its origin, simulation frame relative to the anchor.
    pub ray_origin: [f32; 3],
    /// The ray through the cursor: its direction, simulation frame.
    pub ray_direction: [f32; 3],
}

/// One local player's devices this frame, for `Peer::set_controls`.
#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub struct Controls {
    /// The player has devices bound.
    pub bound: bool,
    /// The player owns the keyboard and mouse.
    pub primary: bool,
    /// The move keys or the D-pad: x right, y forward.
    pub move_keys: [f32; 2],
    /// The move keys come from the D-pad.
    pub dpad_held: bool,
    /// The left stick: x right, y up.
    pub left_stick: [f32; 2],
    /// The right stick: x right, y up.
    pub right_stick: [f32; 2],
    /// The mouse motion this frame in pixels: x right, y down.
    pub look: [f32; 2],
    /// The cursor, when the window has one.
    pub cursor: Option<Cursor>,
    /// The left attack button.
    pub left_attack: bool,
    /// The right attack button.
    pub right_attack: bool,
    /// The hold-guard button.
    pub hold_guard: bool,
    /// The block-look toggle was pressed this frame.
    pub toggle_block_look: bool,
    /// A scheme key was pressed this frame.
    pub scheme: Option<MovementScheme>,
}

impl Controls {
    pub(crate) fn to_raw(self) -> sys::ogb_controls {
        let flag = |set: bool, flag: u32| if set { flag } else { 0 };
        let cursor = self.cursor.unwrap_or_default();
        sys::ogb_controls {
            struct_size: core::mem::size_of::<sys::ogb_controls>() as u32,
            abi_version: sys::OGB_ABI_VERSION,
            flags: flag(self.bound, sys::OGB_CONTROLS_BOUND)
                | flag(self.primary, sys::OGB_CONTROLS_PRIMARY)
                | flag(self.cursor.is_some(), sys::OGB_CONTROLS_CURSOR)
                | flag(self.dpad_held, sys::OGB_CONTROLS_DPAD_HELD)
                | flag(self.left_attack, sys::OGB_CONTROLS_LEFT_ATTACK)
                | flag(self.right_attack, sys::OGB_CONTROLS_RIGHT_ATTACK)
                | flag(self.hold_guard, sys::OGB_CONTROLS_HOLD_GUARD)
                | flag(self.toggle_block_look, sys::OGB_CONTROLS_TOGGLE_BLOCK_LOOK),
            scheme: self
                .scheme
                .map_or(sys::OGB_SCHEME_KEEP, MovementScheme::to_raw),
            move_keys: self.move_keys,
            left_stick: self.left_stick,
            right_stick: self.right_stick,
            look: self.look,
            cursor_position: cursor.position,
            cursor_ray_origin: cursor.ray_origin,
            cursor_ray_direction: cursor.ray_direction,
        }
    }
}

/// A local player's state on its client, from `ogb_peer_local_players`.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum LocalPlayerState {
    /// `OGB_LOCAL_PLAYER_ABSENT`.
    Absent,
    /// `OGB_LOCAL_PLAYER_REQUESTED`.
    Requested,
    /// `OGB_LOCAL_PLAYER_LIVE`.
    Live,
    /// `OGB_LOCAL_PLAYER_LEAVING`.
    Leaving,
    /// A value this crate does not name.
    Other(u32),
}

impl LocalPlayerState {
    const fn from_raw(raw: u32) -> LocalPlayerState {
        match raw {
            sys::OGB_LOCAL_PLAYER_ABSENT => LocalPlayerState::Absent,
            sys::OGB_LOCAL_PLAYER_REQUESTED => LocalPlayerState::Requested,
            sys::OGB_LOCAL_PLAYER_LIVE => LocalPlayerState::Live,
            sys::OGB_LOCAL_PLAYER_LEAVING => LocalPlayerState::Leaving,
            other => LocalPlayerState::Other(other),
        }
    }
}

/// A local-player request: join or leave.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum LocalPlayerOp {
    /// `OGB_LOCAL_PLAYER_JOIN`.
    Join,
    /// `OGB_LOCAL_PLAYER_LEAVE`.
    Leave,
}

impl LocalPlayerOp {
    pub(crate) const fn raw(self) -> u8 {
        match self {
            LocalPlayerOp::Join => sys::OGB_LOCAL_PLAYER_JOIN as u8,
            LocalPlayerOp::Leave => sys::OGB_LOCAL_PLAYER_LEAVE as u8,
        }
    }
}

/// Why the server refused a local-player request.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum LocalPlayerRefusal {
    /// `OGB_REFUSAL_NOT_SUPPORTED`.
    NotSupported,
    /// `OGB_REFUSAL_INDEX_OUT_OF_RANGE`.
    IndexOutOfRange,
    /// `OGB_REFUSAL_ALREADY_SEATED`.
    AlreadySeated,
    /// `OGB_REFUSAL_NOT_SEATED`.
    NotSeated,
    /// `OGB_REFUSAL_SESSION_FULL`.
    SessionFull,
    /// `OGB_REFUSAL_PRIMARY_STAYS`.
    PrimaryStays,
    /// `OGB_REFUSAL_SPAWN_FAILED`.
    SpawnFailed,
    /// A value this crate does not name.
    Other(u32),
}

impl LocalPlayerRefusal {
    const fn from_raw(raw: u32) -> Option<LocalPlayerRefusal> {
        Some(match raw {
            sys::OGB_REFUSAL_NONE => return None,
            sys::OGB_REFUSAL_NOT_SUPPORTED => LocalPlayerRefusal::NotSupported,
            sys::OGB_REFUSAL_INDEX_OUT_OF_RANGE => LocalPlayerRefusal::IndexOutOfRange,
            sys::OGB_REFUSAL_ALREADY_SEATED => LocalPlayerRefusal::AlreadySeated,
            sys::OGB_REFUSAL_NOT_SEATED => LocalPlayerRefusal::NotSeated,
            sys::OGB_REFUSAL_SESSION_FULL => LocalPlayerRefusal::SessionFull,
            sys::OGB_REFUSAL_PRIMARY_STAYS => LocalPlayerRefusal::PrimaryStays,
            sys::OGB_REFUSAL_SPAWN_FAILED => LocalPlayerRefusal::SpawnFailed,
            other => LocalPlayerRefusal::Other(other),
        })
    }
}

/// One local player of a client, from `ogb_peer_local_players`.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub struct LocalPlayer {
    /// The local player index.
    pub local_index: u8,
    /// The player's state.
    pub state: LocalPlayerState,
    /// The brawler's sim id while the server lists it.
    pub sim_id: Option<u32>,
    /// The server's last refusal for this index.
    pub last_refusal: Option<LocalPlayerRefusal>,
    /// How many refusals this index has had.
    pub refusal_serial: u32,
}

impl LocalPlayer {
    pub(crate) fn from_raw(local_index: u8, raw: &sys::ogb_local_player) -> LocalPlayer {
        LocalPlayer {
            local_index,
            state: LocalPlayerState::from_raw(raw.state),
            sim_id: (raw.sim_id != 0).then_some(raw.sim_id),
            last_refusal: LocalPlayerRefusal::from_raw(raw.last_refusal),
            refusal_serial: raw.refusal_serial,
        }
    }
}

/// The two key names og-brawler's join screen binds to adding and removing a local player.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub struct LocalCoopKeyNames {
    /// The key that adds a local player.
    pub add: &'static str,
    /// The key that removes the last local player.
    pub remove: &'static str,
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn each_control_sets_its_own_flag_and_field() {
        assert_eq!(Controls::default().to_raw().flags, 0);
        assert_eq!(Controls::default().to_raw().scheme, sys::OGB_SCHEME_KEEP);
        for (controls, flag) in [
            (
                Controls {
                    bound: true,
                    ..Controls::default()
                },
                sys::OGB_CONTROLS_BOUND,
            ),
            (
                Controls {
                    primary: true,
                    ..Controls::default()
                },
                sys::OGB_CONTROLS_PRIMARY,
            ),
            (
                Controls {
                    cursor: Some(Cursor::default()),
                    ..Controls::default()
                },
                sys::OGB_CONTROLS_CURSOR,
            ),
            (
                Controls {
                    dpad_held: true,
                    ..Controls::default()
                },
                sys::OGB_CONTROLS_DPAD_HELD,
            ),
            (
                Controls {
                    left_attack: true,
                    ..Controls::default()
                },
                sys::OGB_CONTROLS_LEFT_ATTACK,
            ),
            (
                Controls {
                    right_attack: true,
                    ..Controls::default()
                },
                sys::OGB_CONTROLS_RIGHT_ATTACK,
            ),
            (
                Controls {
                    hold_guard: true,
                    ..Controls::default()
                },
                sys::OGB_CONTROLS_HOLD_GUARD,
            ),
            (
                Controls {
                    toggle_block_look: true,
                    ..Controls::default()
                },
                sys::OGB_CONTROLS_TOGGLE_BLOCK_LOOK,
            ),
        ] {
            assert_eq!(controls.to_raw().flags, flag);
        }
        for (scheme, raw) in [
            (
                MovementScheme::CameraRelative,
                sys::OGB_SCHEME_CAMERA_RELATIVE,
            ),
            (MovementScheme::AimRelative, sys::OGB_SCHEME_AIM_RELATIVE),
            (
                MovementScheme::MoveRelativeAim,
                sys::OGB_SCHEME_MOVE_RELATIVE_AIM,
            ),
            (
                MovementScheme::AimRelativeSwapped,
                sys::OGB_SCHEME_AIM_RELATIVE_SWAPPED,
            ),
        ] {
            let controls = Controls {
                scheme: Some(scheme),
                ..Controls::default()
            };
            assert_eq!(controls.to_raw().scheme, raw);
        }
        let raw = Controls {
            move_keys: [1.0, 2.0],
            left_stick: [3.0, 4.0],
            right_stick: [5.0, 6.0],
            look: [7.0, 8.0],
            cursor: Some(Cursor {
                position: [9.0, 10.0],
                ray_origin: [11.0, 12.0, 13.0],
                ray_direction: [14.0, 15.0, 16.0],
            }),
            ..Controls::default()
        }
        .to_raw();
        assert_eq!(
            raw.struct_size as usize,
            core::mem::size_of::<sys::ogb_controls>()
        );
        assert_eq!(raw.abi_version, sys::OGB_ABI_VERSION);
        assert_eq!(
            (
                raw.move_keys,
                raw.left_stick,
                raw.right_stick,
                raw.look,
                raw.cursor_position
            ),
            ([1.0, 2.0], [3.0, 4.0], [5.0, 6.0], [7.0, 8.0], [9.0, 10.0])
        );
        assert_eq!(
            (raw.cursor_ray_origin, raw.cursor_ray_direction),
            ([11.0, 12.0, 13.0], [14.0, 15.0, 16.0])
        );
    }
}
