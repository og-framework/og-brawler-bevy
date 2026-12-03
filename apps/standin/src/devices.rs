// SPDX-License-Identifier: BUSL-1.1
// docs/Standin-rationale.md

use bevy::gilrs::GilrsPlugin;
use bevy::input::keyboard::{Key, KeyboardInput, NativeKey};
use bevy::input::mouse::{MouseButtonInput, MouseMotion};
use bevy::input::{ButtonState, InputPlugin};
use bevy::prelude::*;
use bevy::window::{CursorMoved, PrimaryWindow};
use bevy_og_brawler::{BrawlerPeer, DeviceControlsPlugin, LocalControls, OgBrawlerSystems};
use og_brawler::PoseFrame;

use crate::LOG_TARGET;
use crate::script::{Command, KeyName};

/// The script's synthetic device events of this frame, written by `run_script` and sent by `write_devices`.
#[derive(Resource, Default)]
pub(crate) struct DeviceQueue(pub(crate) Vec<Command>);

pub(crate) fn install(app: &mut App, windowed: bool) {
    if !windowed {
        app.add_plugins(InputPlugin);
    }
    if !app.is_plugin_added::<GilrsPlugin>() {
        app.add_plugins(GilrsPlugin);
    }
    app.add_plugins(DeviceControlsPlugin)
        .add_message::<MouseMotion>()
        .add_systems(First, write_devices.after(crate::run_script))
        .add_systems(
            Update,
            (log_controls, log_local_frames).after(OgBrawlerSystems::Present),
        );
}

/// What the evidence log last wrote for the local brawler of index 0.
#[derive(Default)]
struct LastLocalFrame {
    frames: u64,
    state: Option<(u32, u32, bool, bool)>,
}

fn log_controls(controls: Res<LocalControls>, mut last: Local<Option<og_brawler::Controls>>) {
    let now = controls.players[0];
    let changed = match (now, *last) {
        (Some(now), Some(last)) => {
            without_motion(now) != without_motion(last) || now.look != [0.0, 0.0]
        }
        (now, last) => now.is_some() != last.is_some(),
    };
    if changed && let Some(now) = now {
        log::info!(
            target: LOG_TARGET,
            "[Standin.Controls] move={:?} look={:?} cursor={:?} left={} right={} guard={} block_look_toggle={} scheme={:?}",
            now.move_keys,
            now.look,
            now.cursor.map(|cursor| cursor.position),
            now.left_attack,
            now.right_attack,
            now.hold_guard,
            now.toggle_block_look,
            now.scheme
        );
    }
    *last = now;
}

fn without_motion(mut controls: og_brawler::Controls) -> og_brawler::Controls {
    controls.look = [0.0, 0.0];
    controls
}

fn log_local_frames(
    peer: Option<NonSend<BrawlerPeer>>,
    mut frames: Local<Vec<PoseFrame>>,
    mut last: Local<LastLocalFrame>,
) {
    let Some(peer) = peer else {
        return;
    };
    if peer.peer().present_into(&mut frames).is_err() {
        return;
    }
    last.frames += 1;
    let Some(own) = frames.iter().find(|frame| frame.local) else {
        return;
    };
    let state = (
        own.machine_state,
        own.active_attack_sequence,
        own.supported,
        own.frozen,
    );
    if last.state != Some(state) || last.frames.is_multiple_of(30) {
        log::info!(
            target: LOG_TARGET,
            "[Standin.LocalFrame] frame={} sim_id={} machine_state={} attack_sequence={} supported={} frozen={} root=({:.3}, {:.3}, {:.3}) facing=({:.4}, {:.4}, {:.4}, {:.4})",
            last.frames,
            own.sim_id,
            own.machine_state,
            own.active_attack_sequence,
            own.supported,
            own.frozen,
            own.root[0],
            own.root[1],
            own.root[2],
            own.facing[0],
            own.facing[1],
            own.facing[2],
            own.facing[3]
        );
        last.state = Some(state);
    }
}

fn key_code(key: KeyName) -> KeyCode {
    match key {
        KeyName::W => KeyCode::KeyW,
        KeyName::A => KeyCode::KeyA,
        KeyName::S => KeyCode::KeyS,
        KeyName::D => KeyCode::KeyD,
        KeyName::LeftShift => KeyCode::ShiftLeft,
        KeyName::Digit(0) => KeyCode::Digit0,
        KeyName::Digit(1) => KeyCode::Digit1,
        KeyName::Digit(2) => KeyCode::Digit2,
        KeyName::Digit(3) => KeyCode::Digit3,
        KeyName::Digit(4) => KeyCode::Digit4,
        KeyName::Digit(5) => KeyCode::Digit5,
        KeyName::Digit(6) => KeyCode::Digit6,
        KeyName::Digit(7) => KeyCode::Digit7,
        KeyName::Digit(8) => KeyCode::Digit8,
        KeyName::Digit(_) => KeyCode::Digit9,
    }
}

fn state(down: bool) -> ButtonState {
    if down {
        ButtonState::Pressed
    } else {
        ButtonState::Released
    }
}

fn write_devices(
    mut queue: ResMut<DeviceQueue>,
    windows: Query<Entity, With<PrimaryWindow>>,
    mut keys: MessageWriter<KeyboardInput>,
    mut buttons: MessageWriter<MouseButtonInput>,
    mut cursors: MessageWriter<CursorMoved>,
    mut motions: MessageWriter<MouseMotion>,
) {
    let window = windows.single().unwrap_or(Entity::PLACEHOLDER);
    for command in queue.0.drain(..) {
        log::info!(target: LOG_TARGET, "[Standin.Device] {command:?}");
        match command {
            Command::Key { key, down } => {
                keys.write(KeyboardInput {
                    key_code: key_code(key),
                    logical_key: Key::Unidentified(NativeKey::Unidentified),
                    state: state(down),
                    text: None,
                    repeat: false,
                    window,
                });
            }
            Command::MouseButton { right, down } => {
                buttons.write(MouseButtonInput {
                    button: if right {
                        MouseButton::Right
                    } else {
                        MouseButton::Left
                    },
                    state: state(down),
                    window,
                });
            }
            Command::Cursor { x, y } => {
                cursors.write(CursorMoved {
                    window,
                    position: Vec2::new(x, y),
                    delta: None,
                });
            }
            Command::Look { dx, dy } => {
                motions.write(MouseMotion {
                    delta: Vec2::new(dx, dy),
                });
            }
            _ => {}
        }
    }
}

#[cfg(test)]
mod tests {
    use bevy::input::gamepad::{
        GamepadAxis, GamepadButton, GamepadConnection, GamepadConnectionEvent,
        RawGamepadAxisChangedEvent, RawGamepadButtonChangedEvent, RawGamepadEvent,
    };

    use super::*;

    fn devices_app() -> App {
        let mut app = App::new();
        app.add_plugins(MinimalPlugins)
            .init_resource::<DeviceQueue>();
        install(&mut app, false);
        app.update();
        app
    }

    /// Writes what bevy_gilrs's `gilrs_event_system` writes for a gamepad entity it made: the connection, then RT held
    /// and the left stick pushed up.
    fn connect_like_gilrs(app: &mut App) -> Entity {
        let world = app.world_mut();
        let pad = world.spawn_empty().id();
        let connection = GamepadConnectionEvent::new(
            pad,
            GamepadConnection::Connected {
                name: "standin test pad".to_owned(),
                vendor_id: None,
                product_id: None,
            },
        );
        world.write_message(RawGamepadEvent::from(connection.clone()));
        world.write_message(connection);
        app.update();
        let world = app.world_mut();
        let button = RawGamepadButtonChangedEvent::new(pad, GamepadButton::RightTrigger2, 1.0);
        let axis = RawGamepadAxisChangedEvent::new(pad, GamepadAxis::LeftStickY, 1.0);
        world.write_message(RawGamepadEvent::from(button));
        world.write_message(button);
        world.write_message(RawGamepadEvent::from(axis));
        world.write_message(axis);
        app.update();
        pad
    }

    #[test]
    fn the_devices_install_gilrs_and_read_its_gamepad_entities() {
        let mut app = devices_app();
        assert!(app.is_plugin_added::<GilrsPlugin>());
        let real_pads = app
            .world_mut()
            .query::<&Gamepad>()
            .iter(app.world())
            .count();
        let pad = connect_like_gilrs(&mut app);
        assert!(app.world().get::<Gamepad>(pad).is_some());
        let players = app.world().resource::<LocalControls>().players;
        let own = players[0].expect("local index 0 always gets controls");
        if real_pads == 0 {
            assert!(own.right_attack);
            assert_eq!(own.left_stick, [0.0, 1.0]);
        } else {
            assert!(
                players[real_pads].is_none(),
                "a pad past index 0 drives a player only once it is Live"
            );
        }
    }
}
