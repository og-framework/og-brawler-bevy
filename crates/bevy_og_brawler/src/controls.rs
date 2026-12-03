// SPDX-License-Identifier: BUSL-1.1
// docs/BevyOgBrawler-rationale.md · docs/BevyOgBrawler-guards.md

use bevy::input::gamepad::{Gamepad, GamepadButton};
use bevy::input::keyboard::KeyCode;
use bevy::input::mouse::{AccumulatedMouseMotion, MouseButton};
use bevy::input::{ButtonInput, InputSystems};
use bevy::prelude::*;
use bevy::window::{CursorLeft, CursorMoved, PrimaryWindow};
use og_brawler::{Controls, Cursor, LocalPlayerState, MovementScheme};

use crate::{HostCameraLend, LocalControls, LocalPlayers, OgBrawlerSystems};

/// The primary player's move keys: forward, back, left, right.
pub const MOVE_KEYS: [KeyCode; 4] = [KeyCode::KeyW, KeyCode::KeyS, KeyCode::KeyA, KeyCode::KeyD];
/// The primary player's hold-guard key.
pub const HOLD_GUARD_KEY: KeyCode = KeyCode::ShiftLeft;
/// The primary player's block-look toggle key.
pub const BLOCK_LOOK_KEY: KeyCode = KeyCode::Digit5;
/// The primary player's scheme keys, in `MovementScheme` order.
pub const SCHEME_KEYS: [(KeyCode, MovementScheme); 4] = [
    (KeyCode::Digit1, MovementScheme::CameraRelative),
    (KeyCode::Digit2, MovementScheme::AimRelative),
    (KeyCode::Digit3, MovementScheme::MoveRelativeAim),
    (KeyCode::Digit4, MovementScheme::AimRelativeSwapped),
];
/// The primary player's attack buttons: left, right.
pub const ATTACK_BUTTONS: [MouseButton; 2] = [MouseButton::Left, MouseButton::Right];
/// A gamepad's attack buttons: left (RB), right (RT).
pub const GAMEPAD_ATTACK_BUTTONS: [GamepadButton; 2] =
    [GamepadButton::RightTrigger, GamepadButton::RightTrigger2];
/// A gamepad's hold-guard button (LB).
pub const GAMEPAD_HOLD_GUARD_BUTTON: GamepadButton = GamepadButton::LeftTrigger;
/// A gamepad's block-look toggle button (Y).
pub const GAMEPAD_BLOCK_LOOK_BUTTON: GamepadButton = GamepadButton::North;
/// A gamepad's D-pad buttons.
pub const DPAD_BUTTONS: [GamepadButton; 4] = [
    GamepadButton::DPadUp,
    GamepadButton::DPadDown,
    GamepadButton::DPadLeft,
    GamepadButton::DPadRight,
];

/// Reads the keyboard, the mouse and the gamepads into `LocalControls` in `OgBrawlerSystems::Controls`: the keyboard,
/// the mouse and the first gamepad drive local index 0, gamepad i (in entity order) drives local index i.
pub struct DeviceControlsPlugin;

impl Plugin for DeviceControlsPlugin {
    fn build(&self, app: &mut App) {
        app.init_resource::<LocalControls>()
            .init_resource::<LocalPlayers>()
            .add_message::<CursorMoved>()
            .add_message::<CursorLeft>()
            .configure_sets(PreUpdate, OgBrawlerSystems::Controls.after(InputSystems))
            .add_systems(PreUpdate, read_devices.in_set(OgBrawlerSystems::Controls));
    }
}

/// The devices of one frame, read once for every local player.
#[derive(Debug, Clone, Default, PartialEq)]
pub struct DeviceFrame {
    /// The keyboard and mouse, when the app has them.
    pub primary: Option<PrimaryDevices>,
    /// The gamepads, in entity order.
    pub gamepads: Vec<GamepadDevices>,
}

/// The keyboard and the mouse of one frame.
#[derive(Debug, Clone, Default, PartialEq)]
pub struct PrimaryDevices {
    /// `MOVE_KEYS` held: forward, back, left, right.
    pub move_keys: [bool; 4],
    /// `HOLD_GUARD_KEY` held.
    pub hold_guard: bool,
    /// `BLOCK_LOOK_KEY` pressed this frame.
    pub block_look_pressed: bool,
    /// The scheme of the first `SCHEME_KEYS` key pressed this frame.
    pub scheme_pressed: Option<MovementScheme>,
    /// `ATTACK_BUTTONS` held: left, right.
    pub attacks: [bool; 2],
    /// The mouse motion this frame: x right, y down.
    pub motion: Vec2,
    /// The cursor, when the window has one and the lent camera sees it.
    pub cursor: Option<Cursor>,
}

/// One gamepad of one frame.
#[derive(Debug, Clone, Default, PartialEq)]
pub struct GamepadDevices {
    /// The left stick: x right, y up.
    pub left_stick: Vec2,
    /// The right stick: x right, y up.
    pub right_stick: Vec2,
    /// The D-pad: x right, y up.
    pub dpad: Vec2,
    /// A `DPAD_BUTTONS` button held.
    pub dpad_held: bool,
    /// `GAMEPAD_ATTACK_BUTTONS` held: left, right.
    pub attacks: [bool; 2],
    /// `GAMEPAD_HOLD_GUARD_BUTTON` held.
    pub hold_guard: bool,
    /// `GAMEPAD_BLOCK_LOOK_BUTTON` pressed this frame.
    pub block_look_pressed: bool,
}

fn axis(positive: bool, negative: bool) -> f32 {
    f32::from(u8::from(positive)) - f32::from(u8::from(negative))
}

// ⛔G-03  docs/BevyOgBrawler-guards.md
fn highest_absolute(a: f32, b: f32) -> f32 {
    if b.abs() > a.abs() { b } else { a }
}

impl DeviceFrame {
    /// The controls of local index `local_index` this frame.
    pub fn controls_of(&self, local_index: usize) -> Controls {
        let gamepad = self.gamepads.get(local_index);
        let primary = if local_index == 0 {
            self.primary.as_ref()
        } else {
            None
        };
        let keys = primary.map_or([0.0, 0.0], |primary| {
            let [forward, back, left, right] = primary.move_keys;
            [axis(right, left), axis(forward, back)]
        });
        let dpad = gamepad.map_or(Vec2::ZERO, |gamepad| gamepad.dpad);
        Controls {
            bound: true,
            primary: local_index == 0,
            move_keys: [
                highest_absolute(keys[0], dpad.x),
                highest_absolute(keys[1], dpad.y),
            ],
            dpad_held: gamepad.is_some_and(|gamepad| gamepad.dpad_held),
            left_stick: gamepad.map_or([0.0, 0.0], |gamepad| gamepad.left_stick.to_array()),
            right_stick: gamepad.map_or([0.0, 0.0], |gamepad| gamepad.right_stick.to_array()),
            look: primary.map_or([0.0, 0.0], |primary| primary.motion.to_array()),
            cursor: primary.and_then(|primary| primary.cursor),
            left_attack: primary.is_some_and(|primary| primary.attacks[0])
                || gamepad.is_some_and(|gamepad| gamepad.attacks[0]),
            right_attack: primary.is_some_and(|primary| primary.attacks[1])
                || gamepad.is_some_and(|gamepad| gamepad.attacks[1]),
            hold_guard: primary.is_some_and(|primary| primary.hold_guard)
                || gamepad.is_some_and(|gamepad| gamepad.hold_guard),
            toggle_block_look: primary.is_some_and(|primary| primary.block_look_pressed)
                || gamepad.is_some_and(|gamepad| gamepad.block_look_pressed),
            scheme: primary.and_then(|primary| primary.scheme_pressed),
        }
    }
}

fn gamepad_devices(gamepad: &Gamepad) -> GamepadDevices {
    GamepadDevices {
        left_stick: gamepad.left_stick(),
        right_stick: gamepad.right_stick(),
        dpad: gamepad.dpad(),
        dpad_held: DPAD_BUTTONS.iter().any(|&button| gamepad.pressed(button)),
        attacks: GAMEPAD_ATTACK_BUTTONS.map(|button| gamepad.pressed(button)),
        hold_guard: gamepad.pressed(GAMEPAD_HOLD_GUARD_BUTTON),
        block_look_pressed: gamepad.just_pressed(GAMEPAD_BLOCK_LOOK_BUTTON),
    }
}

fn cursor_of(
    position: Option<Vec2>,
    window: Option<&Window>,
    host: Option<&HostCameraLend>,
    cameras: &Query<(&Camera, &GlobalTransform)>,
) -> Option<Cursor> {
    let position = position?;
    let (camera, transform) = cameras.get(host?.camera).ok()?;
    let ray = camera.viewport_to_world(transform, position).ok()?;
    let scale = window.map_or(1.0, Window::scale_factor);
    Some(Cursor {
        position: (position * scale).to_array(),
        ray_origin: ray.origin.to_array(),
        ray_direction: ray.direction.as_vec3().to_array(),
    })
}

#[allow(clippy::too_many_arguments)]
fn read_devices(
    keys: Option<Res<ButtonInput<KeyCode>>>,
    buttons: Option<Res<ButtonInput<MouseButton>>>,
    motion: Option<Res<AccumulatedMouseMotion>>,
    mut moved: MessageReader<CursorMoved>,
    mut left: MessageReader<CursorLeft>,
    mut cursor: Local<Option<Vec2>>,
    windows: Query<&Window, With<PrimaryWindow>>,
    host: Option<Res<HostCameraLend>>,
    cameras: Query<(&Camera, &GlobalTransform)>,
    gamepads: Query<(Entity, &Gamepad)>,
    local_players: Res<LocalPlayers>,
    mut controls: ResMut<LocalControls>,
) {
    // ⛔G-04  docs/BevyOgBrawler-guards.md
    if let Some(last) = moved.read().last() {
        *cursor = Some(last.position);
    }
    if left.read().last().is_some() {
        *cursor = None;
    }
    let primary = keys.map(|keys| {
        let held = |key: KeyCode| keys.pressed(key);
        PrimaryDevices {
            move_keys: MOVE_KEYS.map(held),
            hold_guard: held(HOLD_GUARD_KEY),
            block_look_pressed: keys.just_pressed(BLOCK_LOOK_KEY),
            scheme_pressed: SCHEME_KEYS
                .iter()
                .find(|(key, _)| keys.just_pressed(*key))
                .map(|&(_, scheme)| scheme),
            attacks: buttons.as_ref().map_or([false, false], |buttons| {
                ATTACK_BUTTONS.map(|button| buttons.pressed(button))
            }),
            motion: motion.as_ref().map_or(Vec2::ZERO, |motion| motion.delta),
            cursor: cursor_of(*cursor, windows.single().ok(), host.as_deref(), &cameras),
        }
    });
    let mut sorted: Vec<(Entity, &Gamepad)> = gamepads.iter().collect();
    sorted.sort_by_key(|&(entity, _)| entity);
    let frame = DeviceFrame {
        primary,
        gamepads: sorted
            .into_iter()
            .map(|(_, gamepad)| gamepad_devices(gamepad))
            .collect(),
    };
    for (local_index, slot) in controls.players.iter_mut().enumerate() {
        let live = local_index == 0
            || u8::try_from(local_index)
                .ok()
                .and_then(|index| local_players.get(index))
                .is_some_and(|player| player.state == LocalPlayerState::Live);
        *slot = live.then(|| frame.controls_of(local_index));
    }
}
