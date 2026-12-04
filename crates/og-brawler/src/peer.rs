// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCrates-rationale.md

use core::ffi::{CStr, c_char};
use core::marker::PhantomData;
use core::mem::size_of;
use core::ptr::{NonNull, null, null_mut};
use std::time::Duration;

use og_brawler_sys as sys;
use static_assertions::assert_not_impl_any;

use crate::config::PeerConfig;
use crate::draw_list::DrawList;
use crate::error::{Error, Result, check};
use crate::events::{Command, Event};
use crate::hud::{HudList, HudMeasure, HudSettings, empty_raw_list, finish_build, with_measure};
use crate::log_sink::{drain_log, try_drain};
use crate::present::{CameraSettings, CameraView, PoseFrame};
use crate::ready;
use crate::types::{
    Brawler, Controls, Counters, LocalCoopKeyNames, LocalPlayer, LocalPlayerOp, PeerInfo, Phase,
    Pose, Role, ScriptedInput,
};
use crate::world::{WorldChunk, offer_of};

/// One og-brawler session peer, owned on the thread that created it; `Drop` stops and destroys it.
pub struct Peer {
    raw: NonNull<sys::ogb_peer>,
    role: Role,
    frame_thread: PhantomData<*mut ()>,
}

assert_not_impl_any!(Peer: Send, Sync);
assert_not_impl_any!(Peer: Clone);

impl core::fmt::Debug for Peer {
    fn fmt(&self, f: &mut core::fmt::Formatter<'_>) -> core::fmt::Result {
        f.debug_struct("Peer")
            .field("raw", &self.raw)
            .field("role", &self.role)
            .finish()
    }
}

fn element_size<T>() -> u32 {
    size_of::<T>() as u32
}

impl Peer {
    /// Creates a peer from `config`; the calling thread becomes its frame thread.
    pub fn create(config: &PeerConfig) -> Result<Peer> {
        ready()?;
        if let Some(world) = config.world_config() {
            world.check_reach()?;
        }
        let mut raw = null_mut();
        let status = match config.world_config() {
            None => unsafe { sys::ogb_peer_create(config.as_raw(), &mut raw) },
            Some(world) => unsafe {
                sys::ogb_peer_create_world(config.as_raw(), world.as_raw(), &mut raw)
            },
        };
        try_drain();
        check(status)?;
        let raw = NonNull::new(raw).ok_or(Error::InvalidArgument)?;
        Ok(Peer {
            raw,
            role: config.role(),
            frame_thread: PhantomData,
        })
    }

    /// The peer's role.
    pub fn role(&self) -> Role {
        self.role
    }

    /// Binds the socket; a client also connects.
    pub fn open(&mut self) -> Result<()> {
        let status = unsafe { sys::ogb_peer_open(self.raw.as_ptr()) };
        try_drain();
        check(status)
    }

    /// Starts the session; a client gets `Error::NotReady` until the server's roster names it.
    pub fn start_session(&mut self) -> Result<()> {
        let status = unsafe { sys::ogb_peer_start_session(self.raw.as_ptr()) };
        try_drain();
        check(status)
    }

    /// Runs one frame of `frame_delta` and forwards the waiting C++ log lines to `log`.
    pub fn frame(&mut self, frame_delta: Duration) -> Result<()> {
        let status = unsafe { sys::ogb_peer_frame(self.raw.as_ptr(), frame_delta.as_secs_f64()) };
        try_drain();
        check(status)
    }

    /// Closes the link and stops the session; a stopped peer is not restarted.
    pub fn stop(&mut self) -> Result<()> {
        let status = unsafe { sys::ogb_peer_stop(self.raw.as_ptr()) };
        try_drain();
        check(status)
    }

    /// The peer's role, phase, link state, bound port and own sim id.
    pub fn info(&self) -> Result<PeerInfo> {
        let mut raw = sys::ogb_peer_info {
            struct_size: size_of::<sys::ogb_peer_info>() as u32,
            abi_version: sys::OGB_ABI_VERSION,
            ..Default::default()
        };
        check(unsafe { sys::ogb_peer_info_get(self.raw.as_ptr(), &mut raw) })?;
        Ok(PeerInfo::from_raw(&raw))
    }

    /// The peer's diagnostic counters.
    pub fn counters(&self) -> Result<Counters> {
        let mut raw = sys::ogb_counters {
            struct_size: size_of::<sys::ogb_counters>() as u32,
            abi_version: sys::OGB_ABI_VERSION,
            ..Default::default()
        };
        check(unsafe { sys::ogb_peer_counters(self.raw.as_ptr(), &mut raw) })?;
        Ok(Counters::from_raw(&raw))
    }

    /// Replaces `out` with the registered brawlers.
    pub fn brawlers_into(&self, out: &mut Vec<Brawler>) -> Result<()> {
        let peer = self.raw.as_ptr();
        let raw = read_list(sys::OGB_MAX_BRAWLERS, |list, capacity, count| unsafe {
            sys::ogb_peer_brawlers(
                peer,
                list,
                element_size::<sys::ogb_brawler>(),
                capacity,
                count,
            )
        })?;
        out.clear();
        out.extend(raw.iter().map(Brawler::from_raw));
        Ok(())
    }

    /// The registered brawlers.
    pub fn brawlers(&self) -> Result<Vec<Brawler>> {
        let mut out = Vec::new();
        self.brawlers_into(&mut out)?;
        Ok(out)
    }

    /// Replaces `out` with the presenter's poses.
    pub fn poses_into(&self, out: &mut Vec<Pose>) -> Result<()> {
        let peer = self.raw.as_ptr();
        let raw = read_list(sys::OGB_MAX_BRAWLERS, |list, capacity, count| unsafe {
            sys::ogb_peer_poses(peer, list, element_size::<sys::ogb_pose>(), capacity, count)
        })?;
        out.clear();
        out.extend(raw.iter().map(Pose::from_raw));
        Ok(())
    }

    /// The presenter's poses.
    pub fn poses(&self) -> Result<Vec<Pose>> {
        let mut out = Vec::new();
        self.poses_into(&mut out)?;
        Ok(out)
    }

    /// Replaces `out` with this frame's presented brawlers: og-brawler's pose frames of the applied poses; empty on the authority.
    pub fn present_into(&self, out: &mut Vec<PoseFrame>) -> Result<()> {
        let present = self.raw_present()?;
        out.clear();
        if present.pose_count > 0 && !present.poses.is_null() {
            let frames =
                unsafe { core::slice::from_raw_parts(present.poses, present.pose_count as usize) };
            out.extend(frames.iter().map(PoseFrame::from_raw));
        }
        Ok(())
    }

    /// This frame's draw list, read in place until the peer's next frame; empty on the authority and before the first frame.
    pub fn draw_list(&self) -> Result<DrawList<'_>> {
        let present = self.raw_present()?;
        Ok(unsafe { DrawList::from_raw(&present) })
    }

    fn raw_present(&self) -> Result<sys::ogb_present> {
        let mut present = sys::ogb_present {
            struct_size: size_of::<sys::ogb_present>() as u32,
            abi_version: sys::OGB_ABI_VERSION,
            element_size: element_size::<sys::ogb_pose_frame>(),
            ..Default::default()
        };
        check(unsafe { sys::ogb_peer_present(self.raw.as_ptr(), &mut present) })?;
        Ok(present)
    }

    /// Replaces the client's orbit camera settings and reseeds every local player's camera; the authority refuses.
    pub fn set_camera_settings(&mut self, settings: &CameraSettings) -> Result<()> {
        let raw = settings.to_raw();
        check(unsafe { sys::ogb_peer_set_camera_settings(self.raw.as_ptr(), &raw) })
    }

    /// The client's one viewport camera after this frame at `aspect`: og-brawler's director over every registered local
    /// brawler with a presented pose; `None` while there is none. Every local index gets the same view.
    pub fn camera(&mut self, local_index: u8, aspect: f32) -> Result<Option<CameraView>> {
        let mut raw = sys::ogb_camera_view {
            struct_size: size_of::<sys::ogb_camera_view>() as u32,
            abi_version: sys::OGB_ABI_VERSION,
            ..Default::default()
        };
        check(unsafe {
            sys::ogb_peer_camera(self.raw.as_ptr(), u32::from(local_index), aspect, &mut raw)
        })?;
        Ok(CameraView::from_raw(&raw))
    }

    /// This frame's HUD at `settings`, measured by `measure`, read in place until the next call.
    pub fn hud<M: HudMeasure + ?Sized>(
        &mut self,
        settings: &HudSettings,
        measure: &mut M,
    ) -> Result<HudList<'_>> {
        let raw_settings = settings.to_raw();
        let mut list = empty_raw_list();
        let (status, panicked) = with_measure(measure, |raw_measure| unsafe {
            sys::ogb_peer_hud(self.raw.as_ptr(), &raw_settings, raw_measure, &mut list)
        });
        finish_build(status, panicked, &list)
    }

    /// The simulation frame's anchor in the world, f64 metres.
    pub fn anchor(&self) -> Result<[f64; 3]> {
        let mut anchor = [0.0f64; 3];
        check(unsafe { sys::ogb_peer_anchor(self.raw.as_ptr(), anchor.as_mut_ptr()) })?;
        Ok(anchor)
    }

    /// Appends to `out` every event queued since the last poll, oldest first, and empties the queue.
    pub fn poll_events_into(&mut self, out: &mut Vec<Event>) -> Result<()> {
        let mut raw = [sys::ogb_event::default(); EVENT_POLL_CAPACITY as usize];
        loop {
            let mut count = 0u32;
            check(unsafe {
                sys::ogb_peer_poll_events(
                    self.raw.as_ptr(),
                    raw.as_mut_ptr(),
                    element_size::<sys::ogb_event>(),
                    EVENT_POLL_CAPACITY,
                    &mut count,
                )
            })?;
            let read = count.min(EVENT_POLL_CAPACITY) as usize;
            out.extend(raw[..read].iter().map(Event::from_raw));
            if count < EVENT_POLL_CAPACITY {
                return Ok(());
            }
        }
    }

    /// Every event queued since the last poll, oldest first.
    pub fn poll_events(&mut self) -> Result<Vec<Event>> {
        let mut out = Vec::new();
        self.poll_events_into(&mut out)?;
        Ok(out)
    }

    /// Runs a match command; the authority alone takes them, once started, with `seat_primary_on_connect` off.
    pub fn command(&mut self, command: Command) -> Result<()> {
        let raw = command.to_raw();
        check(unsafe { sys::ogb_peer_command(self.raw.as_ptr(), &raw) })
    }

    /// The authority's connected connections, for `Command::Spawn` and `Command::Despawn`; a client refuses.
    pub fn connections(&self) -> Result<Vec<u32>> {
        let peer = self.raw.as_ptr();
        read_list(sys::OGB_MAX_BRAWLERS, |list, capacity, count| unsafe {
            sys::ogb_peer_connections(peer, list, capacity, count)
        })
    }

    /// Posts the synced input of local player `local_index` for the next steps; the authority refuses.
    pub fn set_scripted_input(&mut self, local_index: u8, input: &ScriptedInput) -> Result<()> {
        let raw = input.to_raw();
        check(unsafe {
            sys::ogb_peer_set_scripted_input(self.raw.as_ptr(), u32::from(local_index), &raw)
        })
    }

    /// Posts the devices of local player `local_index` for the next frame; the authority refuses, a player
    /// that is not live drops them and counts the drop.
    pub fn set_controls(&mut self, local_index: u8, controls: &Controls) -> Result<()> {
        let raw = controls.to_raw();
        check(unsafe {
            sys::ogb_peer_set_controls(self.raw.as_ptr(), u32::from(local_index), &raw)
        })
    }

    /// Replaces `out` with the terrain chunks the peer wants offered and does not hold yet.
    pub fn world_wanted_into(&self, out: &mut Vec<WorldChunk>) -> Result<()> {
        let peer = self.raw.as_ptr();
        let raw = read_list(WORLD_LIST_CAPACITY, |list, capacity, count| {
            let mut wanted = sys::ogb_world_wanted {
                struct_size: size_of::<sys::ogb_world_wanted>() as u32,
                abi_version: sys::OGB_ABI_VERSION,
                chunks: list,
                element_size: element_size::<sys::ogb_world_chunk>(),
                capacity,
                ..Default::default()
            };
            let status = unsafe { sys::ogb_peer_world_wanted(peer, &mut wanted) };
            unsafe { *count = wanted.count };
            status
        })?;
        out.clear();
        out.extend(raw.iter().map(WorldChunk::from_raw));
        Ok(())
    }

    /// Replaces `out` with the terrain chunks the peer released during its last frame.
    pub fn world_released_into(&self, out: &mut Vec<WorldChunk>) -> Result<()> {
        let peer = self.raw.as_ptr();
        let raw = read_list(WORLD_LIST_CAPACITY, |list, capacity, count| {
            let mut released = sys::ogb_world_released {
                struct_size: size_of::<sys::ogb_world_released>() as u32,
                abi_version: sys::OGB_ABI_VERSION,
                chunks: list,
                element_size: element_size::<sys::ogb_world_chunk>(),
                capacity,
                ..Default::default()
            };
            let status = unsafe { sys::ogb_peer_world_released(peer, &mut released) };
            unsafe { *count = released.count };
            status
        })?;
        out.clear();
        out.extend(raw.iter().map(WorldChunk::from_raw));
        Ok(())
    }

    /// Offers a wanted terrain chunk; the library recomputes its hash and refuses a mismatch.
    pub fn offer_chunk(&mut self, chunk: &og_terrain::Chunk) -> Result<()> {
        let offer = offer_of(chunk)?;
        let status = unsafe { sys::ogb_peer_world_offer(self.raw.as_ptr(), &offer) };
        try_drain();
        check(status)
    }

    /// Asks the server for the lowest local player index not yet wanted, and returns it.
    pub fn local_player_join(&mut self) -> Result<u8> {
        let mut index = 0u8;
        let status = unsafe { sys::ogb_peer_local_player_join(self.raw.as_ptr(), &mut index) };
        try_drain();
        check(status)?;
        Ok(index)
    }

    /// Asks the server to remove the highest wanted local player, never player 0, and returns its index.
    pub fn local_player_leave(&mut self) -> Result<u8> {
        let mut index = 0u8;
        let status = unsafe { sys::ogb_peer_local_player_leave(self.raw.as_ptr(), &mut index) };
        try_drain();
        check(status)?;
        Ok(index)
    }

    /// Asks the server to join or leave local player `local_index`.
    pub fn local_player_request(&mut self, op: LocalPlayerOp, local_index: u8) -> Result<()> {
        let status =
            unsafe { sys::ogb_peer_local_player_request(self.raw.as_ptr(), op.raw(), local_index) };
        try_drain();
        check(status)
    }

    /// The client's local players, one per index.
    pub fn local_players(&self) -> Result<Vec<LocalPlayer>> {
        let mut raw = [sys::ogb_local_player::default(); LOCAL_PLAYER_SLOTS];
        let mut count = 0u32;
        check(unsafe {
            sys::ogb_peer_local_players(
                self.raw.as_ptr(),
                raw.as_mut_ptr(),
                element_size::<sys::ogb_local_player>(),
                &mut count,
            )
        })?;
        Ok((0u8..)
            .zip(
                raw.iter()
                    .take(count.min(LOCAL_PLAYER_SLOTS as u32) as usize),
            )
            .map(|(index, player)| LocalPlayer::from_raw(index, player))
            .collect())
    }

    /// The local-player notice to show now, if any.
    pub fn local_player_notice(&self) -> Result<Option<String>> {
        let peer = self.raw.as_ptr();
        read_notice(|out, capacity, length| unsafe {
            sys::ogb_peer_local_player_notice(peer, out, capacity, length)
        })
    }

    /// The key names og-brawler binds to adding and removing a local player.
    pub fn local_coop_key_names() -> Result<LocalCoopKeyNames> {
        ready()?;
        let mut add = null();
        let mut remove = null();
        check(unsafe { sys::ogb_local_coop_key_names(&mut add, &mut remove) })?;
        let name = |pointer: *const c_char| -> Result<&'static str> {
            if pointer.is_null() {
                return Err(Error::InvalidArgument);
            }
            unsafe { CStr::from_ptr(pointer) }
                .to_str()
                .map_err(|_| Error::InvalidArgument)
        };
        Ok(LocalCoopKeyNames {
            add: name(add)?,
            remove: name(remove)?,
        })
    }
}

const LOCAL_PLAYER_SLOTS: usize = 8;
const WORLD_LIST_CAPACITY: u32 = 64;
const EVENT_POLL_CAPACITY: u32 = 64;

fn read_notice(
    mut call: impl FnMut(*mut c_char, u32, *mut u32) -> sys::ogb_status,
) -> Result<Option<String>> {
    let mut length = 0u32;
    check(call(null_mut(), 0, &mut length))?;
    if length == 0 {
        return Ok(None);
    }
    let mut buffer = vec![0 as c_char; length as usize + 1];
    check(call(buffer.as_mut_ptr(), length + 1, &mut length))?;
    if length == 0 {
        return Ok(None);
    }
    let text = unsafe { CStr::from_ptr(buffer.as_ptr()) };
    Ok(Some(text.to_string_lossy().into_owned()))
}

fn read_list<T: Default + Copy>(
    initial_capacity: u32,
    mut call: impl FnMut(*mut T, u32, *mut u32) -> sys::ogb_status,
) -> Result<Vec<T>> {
    let mut capacity = initial_capacity;
    loop {
        let mut list = vec![T::default(); capacity as usize];
        let mut count = 0u32;
        check(call(list.as_mut_ptr(), capacity, &mut count))?;
        if count <= capacity {
            list.truncate(count as usize);
            return Ok(list);
        }
        capacity = count;
    }
}

impl Drop for Peer {
    fn drop(&mut self) {
        let running = self
            .info()
            .is_ok_and(|info| matches!(info.phase, Phase::Opened | Phase::Started));
        if running {
            let stopped = unsafe { sys::ogb_peer_stop(self.raw.as_ptr()) };
            debug_assert_eq!(stopped, sys::OGB_OK as sys::ogb_status);
        }
        let destroyed = unsafe { sys::ogb_peer_destroy(self.raw.as_ptr()) };
        debug_assert_eq!(destroyed, sys::OGB_OK as sys::ogb_status);
        drain_log();
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_list_longer_than_its_first_capacity_grows_and_is_read_again() {
        const TOTAL: u32 = 12;
        let mut capacities = Vec::new();
        let list = read_list::<u32>(sys::OGB_MAX_BRAWLERS, |out, capacity, count| {
            capacities.push(capacity);
            let written = capacity.min(TOTAL) as usize;
            let out = unsafe { core::slice::from_raw_parts_mut(out, written) };
            for (i, slot) in out.iter_mut().enumerate() {
                *slot = 100 + i as u32;
            }
            unsafe { *count = TOTAL };
            sys::OGB_OK as sys::ogb_status
        })
        .unwrap();
        assert_eq!(capacities, [sys::OGB_MAX_BRAWLERS, TOTAL]);
        assert_eq!(list, (100..100 + TOTAL).collect::<Vec<_>>());
    }

    fn fake_notice(lengths: &[u32], text: &str) -> Result<Option<String>> {
        let mut calls = lengths.iter();
        read_notice(|out, capacity, length| {
            let now = *calls.next().unwrap();
            unsafe { *length = now };
            if capacity > 0 {
                let bytes = &text.as_bytes()[..(now as usize).min(capacity as usize - 1)];
                let out = unsafe { core::slice::from_raw_parts_mut(out, capacity as usize) };
                for (slot, byte) in out.iter_mut().zip(bytes) {
                    *slot = *byte as c_char;
                }
                out[bytes.len()] = 0;
            }
            sys::OGB_OK as sys::ogb_status
        })
    }

    #[test]
    fn a_notice_that_expires_between_its_two_calls_is_none() {
        assert_eq!(fake_notice(&[5, 0], "hello"), Ok(None));
        assert_eq!(fake_notice(&[0], ""), Ok(None));
        assert_eq!(fake_notice(&[5, 5], "hello"), Ok(Some("hello".to_owned())));
    }

    #[test]
    fn a_list_refusal_is_its_error() {
        let refused = read_list::<u32>(sys::OGB_MAX_BRAWLERS, |_, _, _| {
            sys::OGB_BAD_SIZE as sys::ogb_status
        });
        assert_eq!(refused, Err(Error::BadSize));
    }
}
