// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCrates-rationale.md

mod config;
mod draw_list;
mod error;
mod events;
mod hud;
mod log_sink;
mod peer;
mod present;
mod types;
mod world;

use core::ffi::{CStr, c_char};

pub use config::PeerConfig;
pub use draw_list::{
    DrawList, TimedSphere, VizArc, VizBatch, VizBox, VizCommand, VizLine, VizOp, VizPoint,
    VizSphere, VizVertex,
};
pub use error::{Error, Result};
pub use events::{Command, Event, EventKind, EventState};
pub use hud::{
    ControlsHud, HUD_SMALL_FONT, Hud, HudColor, HudCommand, HudCommandKind, HudDraw, HudHash,
    HudLine, HudList, HudMeasure, HudRect, HudRow, HudSettings, HudString, HudText, MatchHud,
    ScoreboardHud, hud_string,
};
pub use log_sink::{LOG_CHANNEL_CAPACITY, LOG_TARGET, drain_log, log_lines_dropped};
pub use peer::Peer;
pub use present::{
    CameraMode, CameraSettings, CameraView, HumanoidModel, Palette, PoseFrame, humanoid_model,
    palette,
};
pub use types::{
    Brawler, Controls, Counters, Cursor, DisconnectReason, LinkState, LocalCoopKeyNames,
    LocalPlayer, LocalPlayerOp, LocalPlayerRefusal, LocalPlayerState, MovementScheme, PeerInfo,
    Phase, Pose, Role, ScriptedInput,
};
pub use world::{WorldChunk, WorldConfig, chunk_hash};

pub(crate) fn ready() -> Result<()> {
    og_brawler_sys::check_abi_version().map_err(|linked| Error::AbiMismatch { linked })?;
    log_sink::install();
    Ok(())
}

/// The C ABI version of the linked `og_brawler_capi`.
pub fn abi_version() -> u32 {
    unsafe { og_brawler_sys::ogb_abi_version() }
}

/// The physics backend token, `jolt:<fingerprint>`, as Unreal's build identity prints it.
pub fn backend_token() -> String {
    let mut buffer = [0 as c_char; 64];
    unsafe { og_brawler_sys::ogb_backend_token(buffer.as_mut_ptr(), buffer.len() as u32) };
    unsafe { CStr::from_ptr(buffer.as_ptr()) }
        .to_string_lossy()
        .into_owned()
}

/// Installs the `log`-crate sink for the C++ side's lines; `Peer::create` and `PeerConfig` do it too.
pub fn install_log_sink() -> Result<()> {
    ready()
}
