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
