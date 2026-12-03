// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCrates-rationale.md · docs/OgbCrates-guards.md

use core::ffi::{c_char, c_void};
use core::marker::PhantomData;
use core::mem::{align_of, offset_of, size_of};
use core::ptr::{NonNull, null, null_mut};
use core::slice;
use std::panic::{AssertUnwindSafe, catch_unwind};

use og_brawler_sys as sys;
use static_assertions::assert_not_impl_any;

use crate::error::{Error, Result, check};
use crate::present::CameraMode;
use crate::ready;
use crate::types::MovementScheme;

/// og-brawler's one HUD font, `hudDrawList::kSmallFont`.
pub const HUD_SMALL_FONT: u32 = sys::OGB_HUD_SMALL_FONT;

/// The host's text measure for a HUD build: og-brawler's `TextMeasure` concept.
pub trait HudMeasure {
    /// The width and height, canvas pixels, of `text` drawn in `font` at `scale`.
    fn size(&mut self, text: &str, font: u32, scale: f32) -> [f32; 2];
}

impl<F: FnMut(&str, u32, f32) -> [f32; 2]> HudMeasure for F {
    fn size(&mut self, text: &str, font: u32, scale: f32) -> [f32; 2] {
        self(text, font, scale)
    }
}

/// One HUD colour, linear r, g, b and alpha.
#[repr(C)]
#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub struct HudColor {
    /// Red.
    pub r: f32,
    /// Green.
    pub g: f32,
    /// Blue.
    pub b: f32,
    /// Alpha.
    pub a: f32,
}

/// What a HUD command draws: og-brawler's `hudDrawList::HudCommandKind`.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum HudCommandKind {
    /// A filled rectangle, `index` into [`HudList::rects`].
    Rect,
    /// A line, `index` into [`HudList::lines`].
    Line,
    /// A text run, `index` into [`HudList::texts`].
    Text,
}

impl HudCommandKind {
    /// The kind of a raw `OGB_HUD_COMMAND_*` value; `None` for a value this binding does not know.
    pub fn from_raw(raw: u8) -> Option<HudCommandKind> {
        match u32::from(raw) {
            sys::OGB_HUD_COMMAND_RECT => Some(HudCommandKind::Rect),
            sys::OGB_HUD_COMMAND_LINE => Some(HudCommandKind::Line),
            sys::OGB_HUD_COMMAND_TEXT => Some(HudCommandKind::Text),
            _ => None,
        }
    }
}

/// One HUD command, in draw order.
#[repr(C)]
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct HudCommand {
    /// An `OGB_HUD_COMMAND_*` value; see [`HudCommandKind::from_raw`].
    pub kind: u8,
    /// Zero.
    pub reserved0: [u8; 3],
    /// The index into the kind's buffer.
    pub index: u32,
}

/// One filled rectangle, canvas pixels from the top left.
#[repr(C)]
#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub struct HudRect {
    /// The left edge.
    pub x: f32,
    /// The top edge.
    pub y: f32,
    /// The width.
    pub width: f32,
    /// The height.
    pub height: f32,
    /// The fill.
    pub color: HudColor,
}

/// One line, canvas pixels from the top left.
#[repr(C)]
#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub struct HudLine {
    /// The start x.
    pub start_x: f32,
    /// The start y.
    pub start_y: f32,
    /// The end x.
    pub end_x: f32,
    /// The end y.
    pub end_y: f32,
    /// The thickness, pixels.
    pub thickness: f32,
    /// The colour.
    pub color: HudColor,
}

/// One text run; its top-left corner is at `x`, `y` canvas pixels, its bytes are [`HudList::text_of`].
#[repr(C)]
#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub struct HudText {
    /// The left edge.
    pub x: f32,
    /// The top edge.
    pub y: f32,
    /// The scale of the font.
    pub scale: f32,
    /// The colour.
    pub color: HudColor,
    /// The font, [`HUD_SMALL_FONT`].
    pub font: u32,
    /// The first byte in [`HudList::text_bytes`].
    pub text_offset: u32,
    /// The number of bytes.
    pub text_length: u32,
}

macro_rules! same_layout {
    ($ours:ty, $raw:ty, $($field:ident),+) => {
        const _: () = {
            assert!(size_of::<$ours>() == size_of::<$raw>());
            assert!(align_of::<$ours>() == align_of::<$raw>());
            $(assert!(offset_of!($ours, $field) == offset_of!($raw, $field));)+
        };
    };
}

same_layout!(HudColor, sys::ogb_hud_color, r, g, b, a);
same_layout!(HudCommand, sys::ogb_hud_command, kind, reserved0, index);
same_layout!(HudRect, sys::ogb_hud_rect, x, y, width, height, color);
same_layout!(
    HudLine,
    sys::ogb_hud_line,
    start_x,
    start_y,
    end_x,
    end_y,
    thickness,
    color
);
same_layout!(
    HudText,
    sys::ogb_hud_text,
    x,
    y,
    scale,
    color,
    font,
    text_offset,
    text_length
);

/// A HUD draw list: og-brawler's `hudDrawList::HudDrawList`, borrowed until the next build.
#[derive(Debug, Clone, Copy, Default)]
pub struct HudList<'a> {
    /// The commands, in draw order.
    pub commands: &'a [HudCommand],
    /// The rectangles.
    pub rects: &'a [HudRect],
    /// The lines.
    pub lines: &'a [HudLine],
    /// The text runs.
    pub texts: &'a [HudText],
    /// Every text run's bytes, back to back.
    pub text_bytes: &'a [u8],
    /// The calls the build made to the measure.
    pub measure_calls: u32,
    /// og-brawler's `hudDrawList::hashOf` of the list.
    pub hash: u64,
}

unsafe fn view<'a, Raw, Ours>(data: *const Raw, count: u32) -> &'a [Ours] {
    const { assert!(size_of::<Raw>() == size_of::<Ours>() && align_of::<Raw>() == align_of::<Ours>()) };
    if data.is_null() || count == 0 {
        return &[];
    }
    unsafe { slice::from_raw_parts(data.cast::<Ours>(), count as usize) }
}

/// One drawn HUD command, resolved against its list.
#[derive(Debug, Clone, Copy, PartialEq)]
pub enum HudDraw<'a> {
    /// A filled rectangle.
    Rect(&'a HudRect),
    /// A line.
    Line(&'a HudLine),
    /// A text run and its text.
    Text(&'a HudText, &'a str),
}

impl<'a> HudList<'a> {
    unsafe fn from_raw(raw: &sys::ogb_hud_list) -> HudList<'a> {
        unsafe {
            HudList {
                commands: view(raw.commands, raw.command_count),
                rects: view(raw.rects, raw.rect_count),
                lines: view(raw.lines, raw.line_count),
                texts: view(raw.texts, raw.text_count),
                text_bytes: view(raw.text_bytes.cast::<u8>(), raw.text_byte_count),
                measure_calls: raw.measure_calls,
                hash: raw.hash,
            }
        }
    }

    /// The text of `text`; empty when its range or bytes are not valid UTF-8 in this list.
    pub fn text_of(&self, text: &HudText) -> &'a str {
        let start = text.text_offset as usize;
        let end = start.saturating_add(text.text_length as usize);
        self.text_bytes
            .get(start..end)
            .and_then(|bytes| core::str::from_utf8(bytes).ok())
            .unwrap_or("")
    }

    /// The commands resolved in draw order; a command of an unknown kind or out of range is skipped.
    pub fn draws(&self) -> impl Iterator<Item = HudDraw<'a>> + '_ {
        let list = *self;
        self.commands.iter().filter_map(move |command| {
            match HudCommandKind::from_raw(command.kind)? {
                HudCommandKind::Rect => list.rects.get(command.index as usize).map(HudDraw::Rect),
                HudCommandKind::Line => list.lines.get(command.index as usize).map(HudDraw::Line),
                HudCommandKind::Text => list
                    .texts
                    .get(command.index as usize)
                    .map(|text| HudDraw::Text(text, list.text_of(text))),
            }
        })
    }

    /// og-brawler's `hudDrawList::hashOf`, computed here over this view.
    pub fn compute_hash(&self) -> u64 {
        let mut hash = HudHash::default();
        hash.mix(self.commands.len() as u32);
        for command in self.commands {
            hash.mix(u32::from(command.kind));
            match HudCommandKind::from_raw(command.kind) {
                Some(HudCommandKind::Rect) => {
                    let rect = &self.rects[command.index as usize];
                    for value in [rect.x, rect.y, rect.width, rect.height] {
                        hash.mix(value.to_bits());
                    }
                    hash.mix_color(&rect.color);
                }
                Some(HudCommandKind::Line) => {
                    let line = &self.lines[command.index as usize];
                    for value in [
                        line.start_x,
                        line.start_y,
                        line.end_x,
                        line.end_y,
                        line.thickness,
                    ] {
                        hash.mix(value.to_bits());
                    }
                    hash.mix_color(&line.color);
                }
                Some(HudCommandKind::Text) => {
                    let text = &self.texts[command.index as usize];
                    for value in [text.x, text.y, text.scale] {
                        hash.mix(value.to_bits());
                    }
                    hash.mix_color(&text.color);
                    hash.mix(text.font);
                    hash.mix(text.text_length);
                    let start = text.text_offset as usize;
                    hash.mix_bytes(&self.text_bytes[start..start + text.text_length as usize]);
                }
                None => {}
            }
        }
        hash.value
    }
}

/// og-brawler's `hudDrawList::HudHash`: FNV-1a 64 over little-endian bytes.
#[derive(Debug, Clone, Copy)]
pub struct HudHash {
    value: u64,
}

impl Default for HudHash {
    fn default() -> HudHash {
        HudHash {
            value: 0xcbf2_9ce4_8422_2325,
        }
    }
}

impl HudHash {
    /// Mixes the four bytes of `value`, low byte first.
    pub fn mix(&mut self, value: u32) {
        self.mix_bytes(&value.to_le_bytes());
    }

    /// Mixes `bytes` in order.
    pub fn mix_bytes(&mut self, bytes: &[u8]) {
        for &byte in bytes {
            self.value ^= u64::from(byte);
            self.value = self.value.wrapping_mul(0x0000_0100_0000_01b3);
        }
    }

    fn mix_color(&mut self, color: &HudColor) {
        for value in [color.r, color.g, color.b, color.a] {
            self.mix(value.to_bits());
        }
    }

    /// The hash so far.
    pub fn value(&self) -> u64 {
        self.value
    }
}

/// One scoreboard row: og-brawler's `ScoreboardRow`.
#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub struct HudRow {
    /// The brawler.
    pub sim_id: u32,
    /// The ring-out score.
    pub score: u32,
    /// Whether the brawler is rung out.
    pub is_dead: bool,
    /// The ticks until a rung-out brawler respawns.
    pub ticks_until_respawn: u32,
    /// The swatch, linear r, g, b.
    pub swatch: [f32; 3],
}

impl HudRow {
    fn to_raw(self) -> sys::ogb_hud_row {
        sys::ogb_hud_row {
            sim_id: self.sim_id,
            score: self.score,
            ticks_until_respawn: self.ticks_until_respawn,
            is_dead: u8::from(self.is_dead),
            reserved0: [0; 3],
            swatch: self.swatch,
        }
    }
}

/// The scoreboard of a [`MatchHud`].
#[derive(Debug, Clone, Default, PartialEq)]
pub struct ScoreboardHud {
    /// The rows, in any order; og-brawler orders them.
    pub rows: Vec<HudRow>,
    /// The scale.
    pub scale: f32,
    /// The background's alpha.
    pub background_alpha: f32,
}

/// The controls HUD of a [`MatchHud`].
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct ControlsHud {
    /// The movement scheme.
    pub scheme: MovementScheme,
    /// The camera the client shows.
    pub view: CameraMode,
    /// Whether camera look is on.
    pub camera_look_on: bool,
    /// Whether the legend is open.
    pub legend_open: bool,
    /// Whether the legacy stick swap is on.
    pub legacy_stick_swap: bool,
    /// The scale.
    pub scale: f32,
    /// The background's alpha.
    pub background_alpha: f32,
}

/// A HUD state to build: og-brawler's `hudDrawList::MatchHud`.
#[derive(Debug, Clone, PartialEq)]
pub struct MatchHud {
    /// The canvas width and height, pixels.
    pub canvas: [f32; 2],
    /// The join screen's scale.
    pub join_screen_scale: f32,
    /// The scoreboard, if drawn.
    pub scoreboard: Option<ScoreboardHud>,
    /// The controls HUD, if drawn.
    pub controls: Option<ControlsHud>,
    /// The local-player notice, if drawn.
    pub local_player_notice: Option<String>,
    /// The local co-op hint, if drawn.
    pub local_coop_hint: Option<String>,
}

impl Default for MatchHud {
    fn default() -> MatchHud {
        let mut raw = sys::ogb_match_hud::default();
        unsafe { sys::ogb_match_hud_init(&mut raw) };
        MatchHud {
            canvas: [raw.canvas_width, raw.canvas_height],
            join_screen_scale: raw.join_screen_scale,
            scoreboard: None,
            controls: None,
            local_player_notice: None,
            local_coop_hint: None,
        }
    }
}

impl MatchHud {
    /// A scoreboard with og-brawler's default scale and alpha.
    pub fn default_scoreboard(rows: Vec<HudRow>) -> ScoreboardHud {
        let raw = Self::defaults();
        ScoreboardHud {
            rows,
            scale: raw.scoreboard_scale,
            background_alpha: raw.scoreboard_background_alpha,
        }
    }

    /// A controls HUD with og-brawler's defaults: aim-relative, solo, look and legend off, default scale and alpha.
    pub fn default_controls() -> ControlsHud {
        let raw = Self::defaults();
        ControlsHud {
            scheme: MovementScheme::AimRelative,
            view: CameraMode::Solo,
            camera_look_on: false,
            legend_open: false,
            legacy_stick_swap: false,
            scale: raw.controls_scale,
            background_alpha: raw.controls_background_alpha,
        }
    }

    fn defaults() -> sys::ogb_match_hud {
        let mut raw = sys::ogb_match_hud::default();
        unsafe { sys::ogb_match_hud_init(&mut raw) };
        raw
    }

    fn to_raw(&self, rows: &[sys::ogb_hud_row]) -> sys::ogb_match_hud {
        let mut raw = Self::defaults();
        raw.canvas_width = self.canvas[0];
        raw.canvas_height = self.canvas[1];
        raw.join_screen_scale = self.join_screen_scale;
        raw.row_element_size = size_of::<sys::ogb_hud_row>() as u32;
        if let Some(board) = &self.scoreboard {
            raw.flags |= sys::OGB_HUD_SCOREBOARD;
            raw.scoreboard_scale = board.scale;
            raw.scoreboard_background_alpha = board.background_alpha;
            raw.rows = if rows.is_empty() {
                null()
            } else {
                rows.as_ptr()
            };
            raw.row_count = rows.len() as u32;
        }
        if let Some(controls) = &self.controls {
            raw.flags |= sys::OGB_HUD_CONTROLS;
            raw.scheme = controls.scheme.to_raw();
            raw.camera_mode = match controls.view {
                CameraMode::Solo => sys::OGB_CAMERA_SOLO,
                CameraMode::Shared => sys::OGB_CAMERA_SHARED,
            };
            for (on, flag) in [
                (controls.camera_look_on, sys::OGB_HUD_CAMERA_LOOK_ON),
                (controls.legend_open, sys::OGB_HUD_LEGEND_OPEN),
                (controls.legacy_stick_swap, sys::OGB_HUD_LEGACY_STICK_SWAP),
            ] {
                if on {
                    raw.flags |= flag;
                }
            }
            raw.controls_scale = controls.scale;
            raw.controls_background_alpha = controls.background_alpha;
        }
        if let Some(notice) = &self.local_player_notice {
            raw.flags |= sys::OGB_HUD_NOTICE;
            raw.notice = notice.as_ptr().cast::<c_char>();
            raw.notice_length = notice.len() as u32;
        }
        if let Some(hint) = &self.local_coop_hint {
            raw.flags |= sys::OGB_HUD_COOP_HINT;
            raw.hint = hint.as_ptr().cast::<c_char>();
            raw.hint_length = hint.len() as u32;
        }
        raw
    }
}

/// What a peer's HUD draws, for [`crate::Peer::hud`].
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct HudSettings {
    /// The canvas width and height, pixels.
    pub canvas: [f32; 2],
    /// Draw the scoreboard.
    pub scoreboard: bool,
    /// Draw the controls HUD.
    pub controls: bool,
    /// Draw the local-player notice.
    pub notice: bool,
    /// Draw the local co-op hint.
    pub coop_hint: bool,
    /// Open the controls legend.
    pub legend_open: bool,
    /// The join screen's scale.
    pub join_screen_scale: f32,
    /// The scoreboard's scale.
    pub scoreboard_scale: f32,
    /// The scoreboard background's alpha.
    pub scoreboard_background_alpha: f32,
    /// The controls HUD's scale.
    pub controls_scale: f32,
    /// The controls HUD background's alpha.
    pub controls_background_alpha: f32,
}

impl Default for HudSettings {
    fn default() -> HudSettings {
        let mut raw = sys::ogb_hud_settings::default();
        unsafe { sys::ogb_hud_settings_init(&mut raw) };
        HudSettings {
            canvas: [raw.canvas_width, raw.canvas_height],
            scoreboard: raw.flags & sys::OGB_HUD_SCOREBOARD != 0,
            controls: raw.flags & sys::OGB_HUD_CONTROLS != 0,
            notice: raw.flags & sys::OGB_HUD_NOTICE != 0,
            coop_hint: raw.flags & sys::OGB_HUD_COOP_HINT != 0,
            legend_open: raw.flags & sys::OGB_HUD_LEGEND_OPEN != 0,
            join_screen_scale: raw.join_screen_scale,
            scoreboard_scale: raw.scoreboard_scale,
            scoreboard_background_alpha: raw.scoreboard_background_alpha,
            controls_scale: raw.controls_scale,
            controls_background_alpha: raw.controls_background_alpha,
        }
    }
}

impl HudSettings {
    pub(crate) fn to_raw(self) -> sys::ogb_hud_settings {
        let mut raw = sys::ogb_hud_settings::default();
        unsafe { sys::ogb_hud_settings_init(&mut raw) };
        raw.flags = 0;
        for (on, flag) in [
            (self.scoreboard, sys::OGB_HUD_SCOREBOARD),
            (self.controls, sys::OGB_HUD_CONTROLS),
            (self.notice, sys::OGB_HUD_NOTICE),
            (self.coop_hint, sys::OGB_HUD_COOP_HINT),
            (self.legend_open, sys::OGB_HUD_LEGEND_OPEN),
        ] {
            if on {
                raw.flags |= flag;
            }
        }
        raw.canvas_width = self.canvas[0];
        raw.canvas_height = self.canvas[1];
        raw.join_screen_scale = self.join_screen_scale;
        raw.scoreboard_scale = self.scoreboard_scale;
        raw.scoreboard_background_alpha = self.scoreboard_background_alpha;
        raw.controls_scale = self.controls_scale;
        raw.controls_background_alpha = self.controls_background_alpha;
        raw
    }
}

/// One of og-brawler's HUD strings, for [`hud_string`].
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum HudString {
    /// The notice when this PC already has the most local players one PC can have.
    LocalPlayerLimit,
    /// The notice when the session is full.
    SessionFull,
    /// The hint that a second local player can join.
    LocalCoopHint,
}

/// og-brawler's text of `which`.
pub fn hud_string(which: HudString) -> &'static str {
    let raw = match which {
        HudString::LocalPlayerLimit => sys::OGB_HUD_STRING_LOCAL_PLAYER_LIMIT,
        HudString::SessionFull => sys::OGB_HUD_STRING_SESSION_FULL,
        HudString::LocalCoopHint => sys::OGB_HUD_STRING_LOCAL_COOP_HINT,
    };
    let mut text = null();
    let mut length = 0u32;
    let status = unsafe { sys::ogb_hud_string(raw, &mut text, &mut length) };
    if check(status).is_err() || text.is_null() {
        return "";
    }
    let bytes = unsafe { slice::from_raw_parts(text.cast::<u8>(), length as usize) };
    core::str::from_utf8(bytes).unwrap_or("")
}

struct Trampoline<'m, M: ?Sized> {
    measure: &'m mut M,
    panicked: bool,
}

unsafe extern "C" fn measure_trampoline<M: HudMeasure + ?Sized>(
    ctx: *mut c_void,
    text: *const c_char,
    len: u32,
    font: u32,
    scale: f32,
    out: *mut f32,
) {
    let trampoline = unsafe { &mut *ctx.cast::<Trampoline<'_, M>>() };
    let bytes = if text.is_null() || len == 0 {
        &[][..]
    } else {
        unsafe { slice::from_raw_parts(text.cast::<u8>(), len as usize) }
    };
    let size = if trampoline.panicked {
        None
    } else {
        let text = String::from_utf8_lossy(bytes);
        match catch_unwind(AssertUnwindSafe(|| {
            trampoline.measure.size(&text, font, scale)
        })) {
            Ok(size) => Some(size),
            Err(_) => {
                trampoline.panicked = true;
                None
            }
        }
    };
    let [width, height] = size.unwrap_or([f32::NAN; 2]);
    unsafe {
        out.write(width);
        out.add(1).write(height);
    }
}

pub(crate) fn with_measure<M: HudMeasure + ?Sized, R>(
    measure: &mut M,
    call: impl FnOnce(&sys::ogb_text_measure) -> R,
) -> (R, bool) {
    let mut trampoline = Trampoline {
        measure,
        panicked: false,
    };
    let raw = sys::ogb_text_measure {
        ctx: (&raw mut trampoline).cast::<c_void>(),
        measure: Some(measure_trampoline::<M>),
    };
    let result = call(&raw);
    (result, trampoline.panicked)
}

pub(crate) fn empty_raw_list() -> sys::ogb_hud_list {
    sys::ogb_hud_list {
        struct_size: size_of::<sys::ogb_hud_list>() as u32,
        abi_version: sys::OGB_ABI_VERSION,
        ..Default::default()
    }
}

pub(crate) fn finish_build<'a>(
    status: sys::ogb_status,
    panicked: bool,
    raw: &sys::ogb_hud_list,
) -> Result<HudList<'a>> {
    if panicked {
        return Err(Error::InvalidArgument);
    }
    check(status)?;
    Ok(unsafe { HudList::from_raw(raw) })
}

/// A HUD builder: og-brawler's `appendMatchHud` over a [`MatchHud`], owning the list it returns until the next build.
pub struct Hud {
    raw: NonNull<sys::ogb_hud>,
    owner_thread: PhantomData<*mut ()>,
}

assert_not_impl_any!(Hud: Send, Sync, Clone);

impl core::fmt::Debug for Hud {
    fn fmt(&self, f: &mut core::fmt::Formatter<'_>) -> core::fmt::Result {
        f.debug_struct("Hud").field("raw", &self.raw).finish()
    }
}

impl Hud {
    /// A new builder.
    pub fn create() -> Result<Hud> {
        ready()?;
        let mut raw = null_mut();
        check(unsafe { sys::ogb_hud_create(&mut raw) })?;
        Ok(Hud {
            raw: NonNull::new(raw).ok_or(Error::OpenFailed)?,
            owner_thread: PhantomData,
        })
    }

    /// Builds `state` with `measure`, read in place until the next build.
    pub fn build<M: HudMeasure + ?Sized>(
        &mut self,
        state: &MatchHud,
        measure: &mut M,
    ) -> Result<HudList<'_>> {
        let rows: Vec<sys::ogb_hud_row> = state
            .scoreboard
            .as_ref()
            .map(|board| board.rows.iter().map(|row| row.to_raw()).collect())
            .unwrap_or_default();
        let raw_state = state.to_raw(&rows);
        let mut list = empty_raw_list();
        let (status, panicked) = with_measure(measure, |raw_measure| unsafe {
            sys::ogb_hud_build(self.raw.as_ptr(), &raw_state, raw_measure, &mut list)
        });
        finish_build(status, panicked, &list)
    }
}

impl Drop for Hud {
    fn drop(&mut self) {
        unsafe { sys::ogb_hud_destroy(self.raw.as_ptr()) };
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn fixed_advance(text: &str, _font: u32, scale: f32) -> [f32; 2] {
        [text.len() as f32 * 7.0 * scale, 13.0 * scale]
    }

    fn one_player() -> MatchHud {
        MatchHud {
            canvas: [1280.0, 720.0],
            scoreboard: Some(MatchHud::default_scoreboard(vec![HudRow {
                sim_id: 1,
                swatch: [0.9, 0.25, 0.2],
                ..Default::default()
            }])),
            controls: Some(MatchHud::default_controls()),
            local_coop_hint: Some(hud_string(HudString::LocalCoopHint).to_owned()),
            ..Default::default()
        }
    }

    #[test]
    fn every_raw_kind_maps_to_its_command_kind_and_an_unknown_one_to_none() {
        assert_eq!(
            HudCommandKind::from_raw(sys::OGB_HUD_COMMAND_RECT as u8),
            Some(HudCommandKind::Rect)
        );
        assert_eq!(
            HudCommandKind::from_raw(sys::OGB_HUD_COMMAND_LINE as u8),
            Some(HudCommandKind::Line)
        );
        assert_eq!(
            HudCommandKind::from_raw(sys::OGB_HUD_COMMAND_TEXT as u8),
            Some(HudCommandKind::Text)
        );
        assert_eq!(HudCommandKind::from_raw(0), None);
        assert_eq!(HudCommandKind::from_raw(4), None);
    }

    #[test]
    fn the_hash_computed_here_equals_og_brawlers() {
        let mut hud = Hud::create().unwrap();
        let mut measure = fixed_advance;
        let list = hud.build(&one_player(), &mut measure).unwrap();
        assert_eq!(list.hash, 0x0ae8_2cd2_2239_26eb);
        assert_eq!(list.compute_hash(), list.hash);
        assert_eq!(list.draws().count(), list.commands.len());
    }

    #[test]
    fn a_panicking_measure_refuses_the_build() {
        let mut hud = Hud::create().unwrap();
        let mut calls = 0u32;
        let mut measure = |_: &str, _: u32, _: f32| -> [f32; 2] {
            calls += 1;
            panic!("measure");
        };
        assert_eq!(
            hud.build(&one_player(), &mut measure).unwrap_err(),
            Error::InvalidArgument
        );
        assert_eq!(calls, 1);
    }

    #[test]
    fn the_defaults_are_og_brawlers() {
        let settings = HudSettings::default();
        assert!(settings.scoreboard && settings.controls && settings.notice && settings.coop_hint);
        assert!(!settings.legend_open);
        let raw = MatchHud::defaults();
        assert_eq!(raw.scheme, MovementScheme::AimRelative.to_raw());
        assert_eq!(raw.camera_mode, sys::OGB_CAMERA_SOLO);
        assert_eq!(
            hud_string(HudString::LocalPlayerLimit),
            "No local player added: this PC already has 4, the most one PC can have."
        );
    }
}
