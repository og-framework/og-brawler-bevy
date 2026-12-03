// SPDX-License-Identifier: BUSL-1.1
// docs/BevyOgBrawler-rationale.md

use std::fs;
use std::path::PathBuf;

use bevy::input::gamepad::{
    GamepadButton, GamepadConnection, GamepadConnectionEvent, RawGamepadButtonChangedEvent,
    RawGamepadEvent,
};
use bevy::input::keyboard::{Key, KeyboardInput, NativeKey};
use bevy::input::{ButtonState, InputPlugin};
use bevy::prelude::*;
use bevy_egui::egui;
use bevy_og_brawler::{
    BrawlerHudPlugin, BrawlerHudSettings, DeviceControlsPlugin, EguiHudMeasure,
    HUD_SMALL_FONT_POINTS, LocalControls, hud_color, hud_painter, paint_hud,
};
use og_brawler::{
    CameraMode, Hud, HudColor, HudDraw, HudList, HudMeasure, HudRow, HudString, MatchHud,
    MovementScheme, hud_string,
};

const FIXED_ADVANCE_PIXELS: f32 = 7.0;
const FIXED_LINE_HEIGHT_PIXELS: f32 = 13.0;

struct FixedAdvance {
    extra_width: f32,
    calls: u32,
}

impl FixedAdvance {
    fn pinned() -> FixedAdvance {
        FixedAdvance {
            extra_width: 0.0,
            calls: 0,
        }
    }
}

impl HudMeasure for FixedAdvance {
    fn size(&mut self, text: &str, _font: u32, scale: f32) -> [f32; 2] {
        self.calls += 1;
        [
            text.len() as f32 * FIXED_ADVANCE_PIXELS * scale + self.extra_width,
            FIXED_LINE_HEIGHT_PIXELS * scale,
        ]
    }
}

#[derive(Debug)]
struct Pinned {
    name: String,
    commands: usize,
    list_hash: u64,
}

fn pinned_states() -> Vec<Pinned> {
    let path = PathBuf::from(env!("CARGO_MANIFEST_DIR"))
        .join("../../extern/og-brawler-tests/Source/OGBrawlerTests/HudDrawListTest.cpp");
    let source = fs::read_to_string(&path).unwrap();
    let table = source
        .split("kPinnedStates[] = {")
        .nth(1)
        .unwrap()
        .split("};")
        .next()
        .unwrap();
    table
        .lines()
        .filter_map(|line| {
            let row = line.trim().strip_prefix('{')?.strip_suffix("},")?;
            let fields: Vec<&str> = row.split(',').map(str::trim).collect();
            let hex = |text: &str| {
                u64::from_str_radix(text.trim_start_matches("0x").trim_end_matches("ull"), 16)
                    .unwrap()
            };
            Some(Pinned {
                name: fields[0].trim_matches('"').to_owned(),
                commands: fields[1].trim_end_matches('u').parse().unwrap(),
                list_hash: hex(fields[2]),
            })
        })
        .collect()
}

fn row(sim_id: u32, score: u32, is_dead: bool, ticks: u32, swatch: [f32; 3]) -> HudRow {
    HudRow {
        sim_id,
        score,
        is_dead,
        ticks_until_respawn: ticks,
        swatch,
    }
}

fn scripted_states() -> Vec<(&'static str, MatchHud)> {
    let one_player = MatchHud {
        canvas: [1280.0, 720.0],
        scoreboard: Some(MatchHud::default_scoreboard(vec![row(
            1,
            0,
            false,
            0,
            [0.9, 0.25, 0.2],
        )])),
        controls: Some(MatchHud::default_controls()),
        local_coop_hint: Some(hud_string(HudString::LocalCoopHint).to_owned()),
        ..Default::default()
    };

    let mut two_local = one_player.clone();
    two_local
        .scoreboard
        .as_mut()
        .unwrap()
        .rows
        .push(row(2, 3, true, 37, [0.2, 0.45, 0.95]));
    two_local.controls.as_mut().unwrap().view = CameraMode::Shared;
    two_local.local_coop_hint = None;

    let mut cap_notice = two_local.clone();
    let rows = &mut cap_notice.scoreboard.as_mut().unwrap().rows;
    rows.push(row(3, 12, false, 0, [0.3, 0.9, 0.3]));
    rows.push(row(4, 1, false, 0, [0.95, 0.85, 0.2]));
    cap_notice.local_player_notice = Some(hud_string(HudString::LocalPlayerLimit).to_owned());

    let mut session_full = two_local.clone();
    session_full
        .scoreboard
        .as_mut()
        .unwrap()
        .rows
        .push(row(3, 12, false, 0, [0.3, 0.9, 0.3]));
    session_full.local_player_notice = Some(hud_string(HudString::SessionFull).to_owned());

    let mut legend = one_player.clone();
    legend.canvas = [1920.0, 1080.0];
    let board = legend.scoreboard.as_mut().unwrap();
    board.scale = 2.0;
    board.background_alpha = 0.5;
    let controls = legend.controls.as_mut().unwrap();
    controls.scheme = MovementScheme::CameraRelative;
    controls.camera_look_on = true;
    controls.legend_open = true;
    controls.scale = 1.5;
    controls.background_alpha = 0.6;
    legend.local_coop_hint = None;

    vec![
        ("OnePlayer", one_player),
        ("TwoLocalPlayers", two_local),
        ("CapNotice", cap_notice),
        ("SessionFullNotice", session_full),
        ("LegendOpenScaled", legend),
    ]
}

#[test]
fn the_bevy_huds_list_for_the_scripted_states_equals_og_brawler_tests_pinned_hashes() {
    let pinned = pinned_states();
    let states = scripted_states();
    assert_eq!(pinned.len(), states.len(), "{pinned:?}");
    let mut hud = Hud::create().unwrap();
    for ((name, state), pin) in states.iter().zip(&pinned) {
        assert_eq!(*name, pin.name);
        let mut measure = FixedAdvance::pinned();
        let list = hud.build(state, &mut measure).unwrap();
        assert_eq!(list.commands.len(), pin.commands, "{name}");
        assert_eq!(
            list.hash, pin.list_hash,
            "{name}: 0x{:016x} != pinned 0x{:016x}",
            list.hash, pin.list_hash
        );
        assert_eq!(list.compute_hash(), list.hash, "{name}");
        assert_eq!(list.measure_calls, measure.calls, "{name}");
        assert!(measure.calls > 0, "{name}");
    }
}

#[test]
fn a_host_measure_off_by_one_pixel_misses_every_pinned_hash() {
    let pinned = pinned_states();
    let mut hud = Hud::create().unwrap();
    for ((name, state), pin) in scripted_states().iter().zip(&pinned) {
        let mut measure = FixedAdvance {
            extra_width: 1.0,
            calls: 0,
        };
        let list = hud.build(state, &mut measure).unwrap();
        assert_eq!(list.commands.len(), pin.commands, "{name}");
        assert_ne!(list.hash, pin.list_hash, "{name}");
    }
}

fn egui_pass(ctx: &egui::Context) {
    ctx.begin_pass(egui::RawInput {
        screen_rect: Some(egui::Rect::from_min_size(
            egui::Pos2::ZERO,
            egui::vec2(1280.0, 720.0),
        )),
        ..Default::default()
    });
}

fn end_pass(ctx: &egui::Context) -> egui::FullOutput {
    let mut output = ctx.end_pass();
    output.textures_delta.clear();
    output
}

#[test]
fn the_egui_measure_is_finite_grows_with_the_text_and_scales() {
    let ctx = egui::Context::default();
    egui_pass(&ctx);
    let mut measure = EguiHudMeasure::new(&ctx);
    let short = measure.size("Score", 0, 1.0);
    let long = measure.size("Score Score", 0, 1.0);
    let double = measure.size("Score", 0, 2.0);
    let empty = measure.size("", 0, 1.0);
    assert!(short.iter().all(|value| value.is_finite() && *value > 0.0));
    assert!(long[0] > short[0]);
    assert!(double[1] > short[1] * 1.5);
    assert!(empty[0] == 0.0 && empty[1].is_finite());
    assert!(short[1] >= HUD_SMALL_FONT_POINTS * 0.9);
    end_pass(&ctx);
}

#[test]
fn every_scripted_state_builds_with_the_egui_measure_to_the_pinned_command_count() {
    let pinned = pinned_states();
    let ctx = egui::Context::default();
    egui_pass(&ctx);
    let mut hud = Hud::create().unwrap();
    for ((name, state), pin) in scripted_states().iter().zip(&pinned) {
        let mut measure = EguiHudMeasure::new(&ctx);
        let list = hud.build(state, &mut measure).unwrap();
        assert_eq!(list.commands.len(), pin.commands, "{name}");
        assert_eq!(list.compute_hash(), list.hash, "{name}");
    }
    end_pass(&ctx);
}

fn painted(list: &HudList<'_>) -> Vec<egui::epaint::ClippedShape> {
    let ctx = egui::Context::default();
    egui_pass(&ctx);
    paint_hud(&hud_painter(&ctx), list);
    end_pass(&ctx).shapes
}

#[test]
fn the_painter_draws_every_command_in_order_at_its_place_and_colour() {
    let mut hud = Hud::create().unwrap();
    for (name, state) in scripted_states() {
        let mut measure = FixedAdvance::pinned();
        let list = hud.build(&state, &mut measure).unwrap();
        let shapes = painted(&list);
        let draws: Vec<HudDraw<'_>> = list.draws().collect();
        assert_eq!(shapes.len(), draws.len(), "{name}");
        let mut texts = 0usize;
        for (shape, draw) in shapes.iter().map(|clipped| &clipped.shape).zip(&draws) {
            match (shape, draw) {
                (egui::Shape::Rect(shape), HudDraw::Rect(rect)) => {
                    assert_eq!(shape.rect.min, egui::pos2(rect.x, rect.y), "{name}");
                    assert_eq!(
                        shape.rect.max,
                        egui::pos2(rect.x + rect.width, rect.y + rect.height),
                        "{name}"
                    );
                    assert_eq!(shape.fill, hud_color(&rect.color), "{name}");
                }
                (egui::Shape::LineSegment { points, stroke }, HudDraw::Line(line)) => {
                    assert_eq!(points[0], egui::pos2(line.start_x, line.start_y), "{name}");
                    assert_eq!(points[1], egui::pos2(line.end_x, line.end_y), "{name}");
                    assert_eq!(stroke.width, line.thickness, "{name}");
                    assert_eq!(stroke.color, hud_color(&line.color), "{name}");
                }
                (egui::Shape::Text(shape), HudDraw::Text(text, bytes)) => {
                    assert_eq!(shape.pos, egui::pos2(text.x, text.y), "{name}");
                    assert_eq!(shape.galley.text(), *bytes, "{name}");
                    texts += 1;
                }
                (shape, draw) => panic!("{name}: {draw:?} painted as {shape:?}"),
            }
        }
        assert!(texts > 0, "{name}");
    }
}

#[test]
fn the_hud_colour_is_the_linear_colour_in_srgb() {
    let white = hud_color(&og_brawler::HudColor {
        r: 1.0,
        g: 1.0,
        b: 1.0,
        a: 1.0,
    });
    assert_eq!(white, egui::Color32::WHITE);
    let mid = hud_color(&og_brawler::HudColor {
        r: 0.215_860_5,
        g: 0.0,
        b: 0.0,
        a: 1.0,
    });
    assert_eq!(mid.r(), 128);
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum BevyInput {
    Key(KeyCode),
    Pad(GamepadButton),
}

fn bevy_input_of(key_text: &str) -> BevyInput {
    const DIGITS: [KeyCode; 10] = [
        KeyCode::Digit0,
        KeyCode::Digit1,
        KeyCode::Digit2,
        KeyCode::Digit3,
        KeyCode::Digit4,
        KeyCode::Digit5,
        KeyCode::Digit6,
        KeyCode::Digit7,
        KeyCode::Digit8,
        KeyCode::Digit9,
    ];
    match key_text {
        "H" => BevyInput::Key(KeyCode::KeyH),
        "Pad Y" => BevyInput::Pad(GamepadButton::North),
        "View" => BevyInput::Pad(GamepadButton::Select),
        digit if digit.len() == 1 && digit.as_bytes()[0].is_ascii_digit() => {
            BevyInput::Key(DIGITS[usize::from(digit.as_bytes()[0] - b'0')])
        }
        other => panic!("og-brawler's key text {other:?} has no Bevy input in this test's table"),
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum PanelEffect {
    BlockLook,
    Scheme(MovementScheme),
    Legend,
}

fn controls_panel(scheme: MovementScheme, legend_open: bool) -> Vec<(String, HudColor)> {
    let mut controls = MatchHud::default_controls();
    controls.view = CameraMode::Solo;
    controls.scheme = scheme;
    controls.legend_open = legend_open;
    let state = MatchHud {
        canvas: [1280.0, 720.0],
        controls: Some(controls),
        ..Default::default()
    };
    let mut hud = Hud::create().unwrap();
    let list = hud.build(&state, &mut FixedAdvance::pinned()).unwrap();
    list.draws()
        .filter_map(|draw| match draw {
            HudDraw::Text(text, bytes) => Some((bytes.to_owned(), text.color)),
            _ => None,
        })
        .collect()
}

struct PanelApp {
    app: App,
    pad: Entity,
}

impl PanelApp {
    fn new() -> PanelApp {
        let mut app = App::new();
        app.add_plugins(MinimalPlugins)
            .add_plugins(InputPlugin)
            .add_plugins(DeviceControlsPlugin)
            .add_plugins(BrawlerHudPlugin);
        app.finish();
        app.cleanup();
        let pad = app.world_mut().spawn_empty().id();
        app.world_mut().write_message(GamepadConnectionEvent::new(
            pad,
            GamepadConnection::Connected {
                name: "pad 0".to_owned(),
                vendor_id: None,
                product_id: None,
            },
        ));
        app.update();
        app.update();
        PanelApp { app, pad }
    }

    fn set(&mut self, input: BevyInput, down: bool) {
        let world = self.app.world_mut();
        match input {
            BevyInput::Key(key_code) => {
                world.write_message(KeyboardInput {
                    key_code,
                    logical_key: Key::Unidentified(NativeKey::Unidentified),
                    state: if down {
                        ButtonState::Pressed
                    } else {
                        ButtonState::Released
                    },
                    text: None,
                    repeat: false,
                    window: Entity::PLACEHOLDER,
                });
            }
            BevyInput::Pad(button) => {
                let value = if down { 1.0 } else { 0.0 };
                world.write_message(RawGamepadEvent::from(RawGamepadButtonChangedEvent::new(
                    self.pad, button, value,
                )));
            }
        }
    }

    fn legend_open(&self) -> bool {
        self.app
            .world()
            .resource::<BrawlerHudSettings>()
            .settings
            .legend_open
    }

    fn press(&mut self, input: BevyInput) -> Vec<PanelEffect> {
        let legend_before = self.legend_open();
        self.set(input, true);
        self.app.update();
        let controls =
            self.app.world().resource::<LocalControls>().players[0].expect("index 0 has controls");
        let mut effects = Vec::new();
        if controls.toggle_block_look {
            effects.push(PanelEffect::BlockLook);
        }
        if let Some(scheme) = controls.scheme {
            effects.push(PanelEffect::Scheme(scheme));
        }
        if self.legend_open() != legend_before {
            effects.push(PanelEffect::Legend);
        }
        self.set(input, false);
        self.app.update();
        effects
    }
}

#[test]
fn every_key_of_the_controls_panel_does_its_rows_action_in_bevy_and_h_or_view_opens_the_legend() {
    let collapsed = controls_panel(MovementScheme::AimRelative, false);
    let mut panel = PanelApp::new();
    let mut rows: Vec<(String, PanelEffect)> = Vec::new();
    for (text, _) in &collapsed {
        let mut row_effect = None;
        for key_text in text.split(" / ") {
            let input = bevy_input_of(key_text);
            let effects = panel.press(input);
            assert_eq!(
                effects.len(),
                1,
                "the panel shows {key_text:?} (row {text:?}); Bevy's {input:?} did {effects:?}"
            );
            assert!(
                row_effect.is_none_or(|effect| effect == effects[0]),
                "row {text:?}: {key_text:?} did {:?}, not {row_effect:?}",
                effects[0]
            );
            row_effect = Some(effects[0]);
        }
        rows.push((text.clone(), row_effect.unwrap()));
    }
    let effects: Vec<PanelEffect> = rows.iter().map(|(_, effect)| *effect).collect();
    assert_eq!(
        effects,
        [
            PanelEffect::BlockLook,
            PanelEffect::Scheme(MovementScheme::CameraRelative),
            PanelEffect::Scheme(MovementScheme::AimRelative),
            PanelEffect::Scheme(MovementScheme::MoveRelativeAim),
            PanelEffect::Scheme(MovementScheme::AimRelativeSwapped),
            PanelEffect::Legend,
        ],
        "{rows:?}"
    );

    let colour_of = |scheme: MovementScheme, row: &str| {
        controls_panel(scheme, false)
            .into_iter()
            .find(|(text, _)| text == row)
            .map(|(_, colour)| colour)
            .unwrap()
    };
    for (text, effect) in &rows {
        let PanelEffect::Scheme(scheme) = *effect else {
            continue;
        };
        let other = if scheme == MovementScheme::CameraRelative {
            MovementScheme::AimRelative
        } else {
            MovementScheme::CameraRelative
        };
        assert_ne!(
            colour_of(scheme, text),
            colour_of(other, text),
            "the scheme {scheme:?} that {text:?} sets lights the row {text:?}"
        );
    }

    let legend_open = controls_panel(MovementScheme::AimRelative, true);
    assert!(legend_open.len() > collapsed.len());
    assert!(!panel.legend_open());
    assert_eq!(
        panel.press(BevyInput::Key(KeyCode::KeyH)),
        [PanelEffect::Legend]
    );
    assert!(panel.legend_open());
    let settings = panel.app.world().resource::<BrawlerHudSettings>().settings;
    let mut controls = MatchHud::default_controls();
    controls.legend_open = settings.legend_open;
    let opened = MatchHud {
        canvas: [1280.0, 720.0],
        controls: Some(controls),
        ..Default::default()
    };
    let mut hud = Hud::create().unwrap();
    let list = hud.build(&opened, &mut FixedAdvance::pinned()).unwrap();
    let texts = list
        .draws()
        .filter(|draw| matches!(draw, HudDraw::Text(..)))
        .count();
    assert_eq!(texts, legend_open.len());
    assert_eq!(
        panel.press(BevyInput::Pad(GamepadButton::Select)),
        [PanelEffect::Legend]
    );
    assert!(!panel.legend_open());
}
