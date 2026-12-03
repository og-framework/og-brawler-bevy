// SPDX-License-Identifier: BUSL-1.1
// docs/BevyOgBrawler-rationale.md

use std::net::{Ipv4Addr, SocketAddrV4};

use bevy::input::keyboard::{Key, KeyboardInput, NativeKey};
use bevy::input::mouse::MouseButtonInput;
use bevy::input::{ButtonState, InputPlugin};
use bevy::prelude::*;
use bevy_og_brawler::{
    DeviceControlsPlugin, DeviceFrame, GamepadDevices, LocalControls, OgBrawlerPlugin,
    OgBrawlerSystems, PrimaryDevices,
};
use og_brawler::{Cursor, MovementScheme, PeerConfig};

#[derive(Resource, Default)]
struct SeenByFrame(Vec<Option<og_brawler::Controls>>);

fn see_in_frame(controls: Res<LocalControls>, mut seen: ResMut<SeenByFrame>) {
    seen.0.push(controls.players[0]);
}

fn device_app() -> (App, Entity) {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .add_plugins(InputPlugin)
        .add_plugins(OgBrawlerPlugin::new(
            PeerConfig::authority()
                .unwrap()
                .bind(SocketAddrV4::new(Ipv4Addr::LOCALHOST, 0)),
        ))
        .add_plugins(DeviceControlsPlugin)
        .init_resource::<SeenByFrame>()
        .add_systems(PreUpdate, see_in_frame.in_set(OgBrawlerSystems::Frame));
    app.finish();
    app.cleanup();
    let window = app.world_mut().spawn_empty().id();
    (app, window)
}

fn key(app: &mut App, window: Entity, key_code: KeyCode, state: ButtonState) {
    app.world_mut().write_message(KeyboardInput {
        key_code,
        logical_key: Key::Unidentified(NativeKey::Unidentified),
        state,
        text: None,
        repeat: false,
        window,
    });
}

fn mouse(app: &mut App, window: Entity, button: MouseButton, state: ButtonState) {
    app.world_mut().write_message(MouseButtonInput {
        button,
        state,
        window,
    });
}

fn seen(app: &App) -> og_brawler::Controls {
    app.world()
        .resource::<SeenByFrame>()
        .0
        .last()
        .copied()
        .flatten()
        .expect("the frame saw index 0's controls")
}

#[test]
fn the_frame_sees_the_devices_of_its_own_update() {
    let (mut app, window) = device_app();
    app.update();
    assert_eq!(seen(&app).move_keys, [0.0, 0.0]);
    key(&mut app, window, KeyCode::KeyW, ButtonState::Pressed);
    app.update();
    assert_eq!(seen(&app).move_keys, [0.0, 1.0]);
    key(&mut app, window, KeyCode::KeyW, ButtonState::Released);
    key(&mut app, window, KeyCode::KeyA, ButtonState::Pressed);
    app.update();
    assert_eq!(seen(&app).move_keys, [-1.0, 0.0]);
}

#[test]
fn a_pressed_key_or_button_is_an_edge_and_a_held_one_a_level() {
    let (mut app, window) = device_app();
    app.update();
    key(&mut app, window, KeyCode::Digit5, ButtonState::Pressed);
    key(&mut app, window, KeyCode::Digit3, ButtonState::Pressed);
    key(&mut app, window, KeyCode::ShiftLeft, ButtonState::Pressed);
    mouse(&mut app, window, MouseButton::Left, ButtonState::Pressed);
    app.update();
    let pressed = seen(&app);
    assert!(pressed.toggle_block_look);
    assert_eq!(pressed.scheme, Some(MovementScheme::MoveRelativeAim));
    assert!(pressed.hold_guard);
    assert!(pressed.left_attack);
    assert!(!pressed.right_attack);
    assert!(pressed.bound && pressed.primary);
    app.update();
    let held = seen(&app);
    assert!(!held.toggle_block_look);
    assert_eq!(held.scheme, None);
    assert!(held.hold_guard && held.left_attack);
    mouse(&mut app, window, MouseButton::Left, ButtonState::Released);
    mouse(&mut app, window, MouseButton::Right, ButtonState::Pressed);
    app.update();
    let swapped = seen(&app);
    assert!(!swapped.left_attack && swapped.right_attack);
}

#[test]
fn a_local_player_that_is_not_live_gets_no_controls() {
    let (mut app, _) = device_app();
    app.update();
    let controls = app.world().resource::<LocalControls>();
    assert!(controls.players[0].is_some());
    assert!(controls.players[1..].iter().all(Option::is_none));
}

#[test]
fn the_keyboard_and_mouse_drive_index_zero_and_gamepad_i_drives_index_i() {
    let cursor = Cursor {
        position: [10.0, 20.0],
        ray_origin: [0.0, 10.0, 0.0],
        ray_direction: [0.0, -1.0, 0.0],
    };
    let frame = DeviceFrame {
        primary: Some(PrimaryDevices {
            move_keys: [true, false, false, false],
            attacks: [false, true],
            motion: Vec2::new(3.0, -2.0),
            cursor: Some(cursor),
            ..PrimaryDevices::default()
        }),
        gamepads: vec![
            GamepadDevices {
                dpad: Vec2::new(-1.0, 1.0),
                dpad_held: true,
                ..GamepadDevices::default()
            },
            GamepadDevices {
                left_stick: Vec2::new(0.5, 0.25),
                right_stick: Vec2::new(-0.75, 1.0),
                attacks: [true, false],
                hold_guard: true,
                block_look_pressed: true,
                ..GamepadDevices::default()
            },
        ],
    };
    let zero = frame.controls_of(0);
    assert_eq!(zero.move_keys, [-1.0, 1.0]);
    assert!(zero.dpad_held && zero.primary && zero.bound);
    assert!(!zero.left_attack && zero.right_attack);
    assert_eq!(zero.look, [3.0, -2.0]);
    assert_eq!(zero.cursor, Some(cursor));

    let one = frame.controls_of(1);
    assert!(!one.primary && one.bound);
    assert_eq!(one.move_keys, [0.0, 0.0]);
    assert_eq!(one.left_stick, [0.5, 0.25]);
    assert_eq!(one.right_stick, [-0.75, 1.0]);
    assert!(one.left_attack && !one.right_attack && one.hold_guard && one.toggle_block_look);
    assert_eq!((one.look, one.cursor, one.scheme), ([0.0, 0.0], None, None));

    let three = frame.controls_of(3);
    assert_eq!(three.left_stick, [0.0, 0.0]);
    assert!(!three.left_attack && !three.hold_guard);
}
