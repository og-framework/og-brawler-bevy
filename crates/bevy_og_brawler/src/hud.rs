// SPDX-License-Identifier: BUSL-1.1
// docs/BevyOgBrawler-rationale.md · docs/BevyOgBrawler-guards.md

use bevy::prelude::*;
use bevy_egui::egui;
use bevy_egui::{EguiContexts, EguiPrimaryContextPass};
use og_brawler::{HudColor, HudDraw, HudList, HudMeasure, HudSettings};

use crate::{BrawlerPeer, LOG_TARGET, OgBrawlerSystems, ToggleControlsLegend};

/// The egui size, points, of og-brawler's small font at scale 1.
pub const HUD_SMALL_FONT_POINTS: f32 = 12.0;

/// The egui layer the HUD paints on.
pub const HUD_LAYER: &str = "bevy_og_brawler_hud";

/// Draws og-brawler's HUD draw list over the primary egui context and flips its legend on `ToggleControlsLegend`.
pub struct BrawlerHudPlugin;

/// What the HUD draws; the canvas is the egui content rect each frame.
#[derive(Resource, Debug, Clone, Copy, PartialEq)]
pub struct BrawlerHudSettings {
    /// og-brawler's HUD settings.
    pub settings: HudSettings,
    /// Whether the HUD draws at all.
    pub enabled: bool,
}

impl Default for BrawlerHudSettings {
    fn default() -> BrawlerHudSettings {
        BrawlerHudSettings {
            settings: HudSettings::default(),
            enabled: true,
        }
    }
}

/// What the HUD drew, for logs and tests.
#[derive(Resource, Debug, Clone, Default, PartialEq)]
pub struct BrawlerHudStats {
    /// The frames that drew a non-empty list.
    pub frames: u64,
    /// The commands of the last list built.
    pub last_commands: usize,
    /// og-brawler's hash of the last list built.
    pub last_hash: u64,
    /// The measure calls of the last list built.
    pub last_measure_calls: u32,
    /// The texts of the last list built, in draw order.
    pub last_texts: Vec<String>,
    /// The builds the peer refused.
    pub refused: u64,
}

impl Plugin for BrawlerHudPlugin {
    fn build(&self, app: &mut App) {
        app.init_resource::<BrawlerHudSettings>()
            .init_resource::<BrawlerHudStats>()
            .add_message::<ToggleControlsLegend>()
            .add_systems(
                PreUpdate,
                toggle_legend
                    .after(OgBrawlerSystems::Controls)
                    .run_if(resource_exists::<BrawlerHudSettings>),
            )
            .add_systems(
                EguiPrimaryContextPass,
                draw_hud.run_if(resource_exists::<BrawlerHudSettings>),
            )
            .add_systems(Last, log_hud_on_exit.before(OgBrawlerSystems::Stop));
    }
}

/// og-brawler's `TextMeasure` over an egui context's fonts.
pub struct EguiHudMeasure<'c> {
    ctx: &'c egui::Context,
}

impl<'c> EguiHudMeasure<'c> {
    /// A measure over `ctx`, whose fonts exist once its first pass has begun.
    pub fn new(ctx: &'c egui::Context) -> EguiHudMeasure<'c> {
        EguiHudMeasure { ctx }
    }
}

/// The egui font of og-brawler's `font` at `scale`.
pub fn hud_font(_font: u32, scale: f32) -> egui::FontId {
    egui::FontId::proportional(HUD_SMALL_FONT_POINTS * scale)
}

impl HudMeasure for EguiHudMeasure<'_> {
    fn size(&mut self, text: &str, font: u32, scale: f32) -> [f32; 2] {
        let size = self.ctx.fonts_mut(|fonts| {
            fonts
                .layout_no_wrap(text.to_owned(), hud_font(font, scale), egui::Color32::WHITE)
                .size()
        });
        [size.x, size.y]
    }
}

/// The egui colour of a linear HUD colour.
pub fn hud_color(color: &HudColor) -> egui::Color32 {
    egui::Color32::from(egui::Rgba::from_rgba_unmultiplied(
        color.r, color.g, color.b, color.a,
    ))
}

/// Paints `list` with `painter`, in draw order: rectangles filled, lines stroked, texts from their top-left corner.
pub fn paint_hud(painter: &egui::Painter, list: &HudList<'_>) {
    for draw in list.draws() {
        match draw {
            HudDraw::Rect(rect) => {
                painter.rect_filled(
                    egui::Rect::from_min_size(
                        egui::pos2(rect.x, rect.y),
                        egui::vec2(rect.width, rect.height),
                    ),
                    0.0,
                    hud_color(&rect.color),
                );
            }
            HudDraw::Line(line) => {
                painter.line_segment(
                    [
                        egui::pos2(line.start_x, line.start_y),
                        egui::pos2(line.end_x, line.end_y),
                    ],
                    egui::Stroke::new(line.thickness, hud_color(&line.color)),
                );
            }
            HudDraw::Text(text, bytes) => {
                painter.text(
                    egui::pos2(text.x, text.y),
                    egui::Align2::LEFT_TOP,
                    bytes,
                    hud_font(text.font, text.scale),
                    hud_color(&text.color),
                );
            }
        }
    }
}

/// The painter of the HUD's layer in `ctx`.
pub fn hud_painter(ctx: &egui::Context) -> egui::Painter {
    ctx.layer_painter(egui::LayerId::new(
        egui::Order::Foreground,
        egui::Id::new(HUD_LAYER),
    ))
}

fn draw_hud(
    mut contexts: EguiContexts,
    peer: Option<NonSendMut<BrawlerPeer>>,
    settings: Res<BrawlerHudSettings>,
    mut stats: ResMut<BrawlerHudStats>,
) {
    let (Some(mut peer), true) = (peer, settings.enabled) else {
        return;
    };
    let Ok(ctx) = contexts.ctx_mut() else {
        return;
    };
    let ctx = ctx.clone();
    let mut hud = settings.settings;
    let canvas = ctx.content_rect().size();
    hud.canvas = [canvas.x, canvas.y];
    let mut measure = EguiHudMeasure::new(&ctx);
    match peer.peer_mut().hud(&hud, &mut measure) {
        Ok(list) => {
            stats.last_commands = list.commands.len();
            stats.last_hash = list.hash;
            stats.last_measure_calls = list.measure_calls;
            stats.last_texts.clear();
            for draw in list.draws() {
                if let HudDraw::Text(_, text) = draw {
                    stats.last_texts.push(text.to_owned());
                }
            }
            if !list.commands.is_empty() {
                stats.frames += 1;
            }
            paint_hud(&hud_painter(&ctx), &list);
        }
        Err(error) => {
            stats.refused += 1;
            if stats.refused == 1 {
                log::warn!(target: LOG_TARGET, "[OgBevy.Hud] the peer refused the HUD: {error:?}");
            }
        }
    }
}

fn toggle_legend(
    mut toggles: MessageReader<ToggleControlsLegend>,
    mut settings: ResMut<BrawlerHudSettings>,
) {
    let presses = toggles.read().count();
    if presses == 0 {
        return;
    }
    let open = &mut settings.settings.legend_open;
    for _ in 0..presses {
        *open = !*open;
    }
    log::info!(target: LOG_TARGET, "[OgBevy.Hud] legend_open={} presses={presses}", u8::from(*open));
}

fn log_hud_on_exit(mut exits: MessageReader<AppExit>, stats: Res<BrawlerHudStats>) {
    if exits.read().next().is_some() {
        log::info!(
            target: LOG_TARGET,
            "[OgBevy.Hud] frames={} last_commands={} last_hash=0x{:016x} last_measure_calls={} refused={}",
            stats.frames,
            stats.last_commands,
            stats.last_hash,
            stats.last_measure_calls,
            stats.refused
        );
    }
}
