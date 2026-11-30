// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCrates-rationale.md

use core::marker::PhantomData;
use core::mem::size_of;
use core::ptr::{NonNull, null_mut};
use std::time::Duration;

use og_brawler_sys as sys;
use static_assertions::assert_not_impl_any;

use crate::config::PeerConfig;
use crate::error::{Error, Result, check};
use crate::log_sink::{drain_log, try_drain};
use crate::ready;
use crate::types::{Brawler, Counters, PeerInfo, Phase, Pose, Role, ScriptedInput};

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
        let mut raw = null_mut();
        let status = unsafe { sys::ogb_peer_create(config.as_raw(), &mut raw) };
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

    /// The simulation frame's anchor in the world, f64 metres.
    pub fn anchor(&self) -> Result<[f64; 3]> {
        let mut anchor = [0.0f64; 3];
        check(unsafe { sys::ogb_peer_anchor(self.raw.as_ptr(), anchor.as_mut_ptr()) })?;
        Ok(anchor)
    }

    /// Posts the synced input of local player `local_index` for the next steps; the authority refuses.
    pub fn set_scripted_input(&mut self, local_index: u8, input: &ScriptedInput) -> Result<()> {
        let raw = input.to_raw();
        check(unsafe {
            sys::ogb_peer_set_scripted_input(self.raw.as_ptr(), u32::from(local_index), &raw)
        })
    }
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

    #[test]
    fn a_list_refusal_is_its_error() {
        let refused = read_list::<u32>(sys::OGB_MAX_BRAWLERS, |_, _, _| {
            sys::OGB_BAD_SIZE as sys::ogb_status
        });
        assert_eq!(refused, Err(Error::BadSize));
    }
}
