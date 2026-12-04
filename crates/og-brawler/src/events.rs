// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCrates-rationale.md

use core::mem::size_of;

use og_brawler_sys as sys;

/// What happened to a brawler.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum EventKind {
    /// `OGB_EVENT_RINGOUT_DEATH`: the brawler fell below the kill plane.
    RingoutDeath,
    /// `OGB_EVENT_RESPAWN`: the brawler came back at a spawn point.
    Respawn,
    /// `OGB_EVENT_HIT`: the brawler took a hit and flinched.
    Hit,
    /// A value this crate does not name.
    Other(u32),
}

impl EventKind {
    const fn from_raw(raw: u32) -> EventKind {
        match raw {
            sys::OGB_EVENT_RINGOUT_DEATH => EventKind::RingoutDeath,
            sys::OGB_EVENT_RESPAWN => EventKind::Respawn,
            sys::OGB_EVENT_HIT => EventKind::Hit,
            other => EventKind::Other(other),
        }
    }

    /// The name the C API's `[OgbCapi.Event]` lines print.
    pub const fn name(self) -> &'static str {
        match self {
            EventKind::RingoutDeath => "ringout_death",
            EventKind::Respawn => "respawn",
            EventKind::Hit => "hit",
            EventKind::Other(_) => "unknown",
        }
    }
}

/// Whose word an event is.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum EventState {
    /// `OGB_EVENT_PREDICTED`: the client's prediction alone shows it; a host does not act on it.
    Predicted,
    /// `OGB_EVENT_CONFIRMED`: the authority's states show it; what a host acts on.
    Confirmed,
    /// `OGB_EVENT_NEVER_CONFIRMED`: a predicted event the authority's states passed without showing.
    NeverConfirmed,
    /// A value this crate does not name.
    Other(u32),
}

impl EventState {
    const fn from_raw(raw: u32) -> EventState {
        match raw {
            sys::OGB_EVENT_PREDICTED => EventState::Predicted,
            sys::OGB_EVENT_CONFIRMED => EventState::Confirmed,
            sys::OGB_EVENT_NEVER_CONFIRMED => EventState::NeverConfirmed,
            other => EventState::Other(other),
        }
    }

    /// The name the C API's `[OgbCapi.Event]` lines print.
    pub const fn name(self) -> &'static str {
        match self {
            EventState::Predicted => "predicted",
            EventState::Confirmed => "confirmed",
            EventState::NeverConfirmed => "never_confirmed",
            EventState::Other(_) => "unknown",
        }
    }
}

/// One gameplay event from `ogb_peer_poll_events`.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Event {
    /// The simulation tick the event happened on.
    pub tick: u32,
    /// What happened.
    pub kind: EventKind,
    /// The brawler it happened to.
    pub sim_id: u32,
    /// The other brawler involved; 0 when none is known.
    pub other_id: u32,
    /// Predicted, confirmed or never confirmed.
    pub state: EventState,
    /// Whether this client predicted it before this record.
    pub was_predicted: bool,
    /// The tick of the state the event was first read from.
    pub observed_tick: u32,
    /// The brawler's position in the simulation frame at `observed_tick`, metres, relative to the anchor.
    pub local: [f32; 3],
    /// The same position in the world, metres: the anchor plus `local`.
    pub world: [f64; 3],
}

impl Event {
    pub(crate) fn from_raw(raw: &sys::ogb_event) -> Event {
        Event {
            tick: raw.tick,
            kind: EventKind::from_raw(raw.kind),
            sim_id: raw.sim_id,
            other_id: raw.other_id,
            state: EventState::from_raw(raw.confirmed),
            was_predicted: raw.flags & sys::OGB_EVENT_WAS_PREDICTED != 0,
            observed_tick: raw.observed_tick,
            local: raw.local,
            world: raw.world,
        }
    }

    /// Whether the authority's states show it: what a host acts on.
    pub fn confirmed(&self) -> bool {
        self.state == EventState::Confirmed
    }
}

/// A match command for `ogb_peer_command`; the authority alone takes them, with `seat_primary_on_connect` off.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum Command {
    /// Seats the primary brawler of every connection, now and as each joins, until `StopMatch`.
    StartMatch,
    /// Removes every brawler a command seated.
    StopMatch,
    /// Seats the primary brawler of one connection.
    Spawn {
        /// The connection, as `Peer::connections` lists it.
        connection: u32,
    },
    /// Removes the brawler a command seated for one connection.
    Despawn {
        /// The connection, as `Peer::connections` lists it.
        connection: u32,
    },
}

impl Command {
    pub(crate) fn to_raw(self) -> sys::ogb_command {
        let (kind, connection) = match self {
            Command::StartMatch => (sys::OGB_COMMAND_START_MATCH, 0),
            Command::StopMatch => (sys::OGB_COMMAND_STOP_MATCH, 0),
            Command::Spawn { connection } => (sys::OGB_COMMAND_SPAWN, connection),
            Command::Despawn { connection } => (sys::OGB_COMMAND_DESPAWN, connection),
        };
        sys::ogb_command {
            struct_size: size_of::<sys::ogb_command>() as u32,
            abi_version: sys::OGB_ABI_VERSION,
            kind,
            connection,
            ..Default::default()
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn an_event_reads_every_field_of_its_raw_record() {
        let raw = sys::ogb_event {
            tick: 40,
            kind: sys::OGB_EVENT_RINGOUT_DEATH,
            sim_id: 2,
            other_id: 3,
            confirmed: sys::OGB_EVENT_CONFIRMED,
            flags: sys::OGB_EVENT_WAS_PREDICTED,
            local: [1.0, 2.0, 3.0],
            observed_tick: 41,
            world: [4.0, 5.0, 6.0],
        };
        let event = Event::from_raw(&raw);
        assert_eq!(
            event,
            Event {
                tick: 40,
                kind: EventKind::RingoutDeath,
                sim_id: 2,
                other_id: 3,
                state: EventState::Confirmed,
                was_predicted: true,
                observed_tick: 41,
                local: [1.0, 2.0, 3.0],
                world: [4.0, 5.0, 6.0],
            }
        );
        assert!(event.confirmed());
    }

    #[test]
    fn every_kind_and_state_maps_and_an_unknown_value_is_kept() {
        assert_eq!(
            EventKind::from_raw(sys::OGB_EVENT_RESPAWN),
            EventKind::Respawn
        );
        assert_eq!(EventKind::from_raw(sys::OGB_EVENT_HIT), EventKind::Hit);
        assert_eq!(EventKind::from_raw(77), EventKind::Other(77));
        assert_eq!(
            EventState::from_raw(sys::OGB_EVENT_PREDICTED),
            EventState::Predicted
        );
        assert_eq!(
            EventState::from_raw(sys::OGB_EVENT_NEVER_CONFIRMED),
            EventState::NeverConfirmed
        );
        assert_eq!(EventState::from_raw(9), EventState::Other(9));
        assert_eq!(EventKind::Hit.name(), "hit");
        assert_eq!(EventState::NeverConfirmed.name(), "never_confirmed");
    }

    #[test]
    fn a_command_fills_the_versioned_raw_struct() {
        let raw = Command::Despawn { connection: 5 }.to_raw();
        assert_eq!(raw.struct_size as usize, size_of::<sys::ogb_command>());
        assert_eq!(raw.abi_version, sys::OGB_ABI_VERSION);
        assert_eq!(
            (raw.kind, raw.connection, raw.local_index),
            (sys::OGB_COMMAND_DESPAWN, 5, 0)
        );
        assert_eq!(
            Command::StartMatch.to_raw().kind,
            sys::OGB_COMMAND_START_MATCH
        );
        assert_eq!(
            Command::StopMatch.to_raw().kind,
            sys::OGB_COMMAND_STOP_MATCH
        );
        assert_eq!(
            Command::Spawn { connection: 2 }.to_raw().kind,
            sys::OGB_COMMAND_SPAWN
        );
    }
}
