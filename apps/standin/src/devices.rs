// SPDX-License-Identifier: BUSL-1.1
// docs/Standin-rationale.md

use bevy::gilrs::GilrsPlugin;
use bevy::input::gamepad::{
    GamepadAxis, GamepadButton, GamepadConnection, GamepadConnectionEvent,
    RawGamepadAxisChangedEvent, RawGamepadButtonChangedEvent, RawGamepadEvent,
};
use bevy::input::keyboard::{Key, KeyboardInput, NativeKey};
use bevy::input::mouse::{MouseButtonInput, MouseMotion};
use bevy::input::{ButtonState, InputPlugin};
use bevy::prelude::*;
use bevy::window::{CursorMoved, PrimaryWindow};
use bevy_og_brawler::{
    BrawlerCameraView, BrawlerPeer, DeviceControlsPlugin, LocalControls, LocalPlayers,
    OgBrawlerSystems, PeerStatus,
};
use og_brawler::{CameraMode, LocalPlayerState, PoseFrame, Role};

use crate::script::{Command, KeyName, PadAction, PadButton, tick_at};
use crate::{LOG_TARGET, ScriptRun, file_log};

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
        .add_message::<RawGamepadEvent>()
        .add_message::<GamepadConnectionEvent>()
        .add_message::<RawGamepadButtonChangedEvent>()
        .add_message::<RawGamepadAxisChangedEvent>()
        .add_systems(
            First,
            (write_devices, write_pads, clear_device_queue)
                .chain()
                .after(crate::run_script),
        )
        .add_systems(
            Update,
            (log_controls, log_local_frames, log_pads, log_camera).after(OgBrawlerSystems::Present),
        );
}

fn clear_device_queue(mut queue: ResMut<DeviceQueue>) {
    queue.0.clear();
}

/// The script's synthetic gamepads, by pad number.
#[derive(Default)]
struct ScriptPads(Vec<Entity>);

fn pad_button(button: PadButton) -> GamepadButton {
    match button {
        PadButton::RightTrigger => GamepadButton::RightTrigger,
        PadButton::RightTrigger2 => GamepadButton::RightTrigger2,
        PadButton::LeftTrigger => GamepadButton::LeftTrigger,
        PadButton::North => GamepadButton::North,
        PadButton::View => GamepadButton::Select,
        PadButton::DPadUp => GamepadButton::DPadUp,
        PadButton::DPadDown => GamepadButton::DPadDown,
        PadButton::DPadLeft => GamepadButton::DPadLeft,
        PadButton::DPadRight => GamepadButton::DPadRight,
    }
}

fn write_pads(
    queue: Res<DeviceQueue>,
    mut pads: Local<ScriptPads>,
    mut commands: Commands,
    mut raw: MessageWriter<RawGamepadEvent>,
    mut connections: MessageWriter<GamepadConnectionEvent>,
    mut buttons: MessageWriter<RawGamepadButtonChangedEvent>,
    mut axes: MessageWriter<RawGamepadAxisChangedEvent>,
) {
    for command in &queue.0 {
        let Command::Pad { pad, action } = *command else {
            continue;
        };
        if action == PadAction::Connect {
            if usize::from(pad) != pads.0.len() {
                log::warn!(target: LOG_TARGET, "[Standin.Pad] pad {pad} connects only after pads 0 to {}", pad.saturating_sub(1));
                continue;
            }
            let entity = commands.spawn_empty().id();
            pads.0.push(entity);
            let connection = GamepadConnectionEvent::new(
                entity,
                GamepadConnection::Connected {
                    name: format!("standin pad {pad}"),
                    vendor_id: None,
                    product_id: None,
                },
            );
            raw.write(RawGamepadEvent::from(connection.clone()));
            connections.write(connection);
            continue;
        }
        let Some(&entity) = pads.0.get(usize::from(pad)) else {
            log::warn!(target: LOG_TARGET, "[Standin.Pad] pad {pad} is not connected");
            continue;
        };
        match action {
            PadAction::Connect => {}
            PadAction::Stick { right, x, y } => {
                let (axis_x, axis_y) = if right {
                    (GamepadAxis::RightStickX, GamepadAxis::RightStickY)
                } else {
                    (GamepadAxis::LeftStickX, GamepadAxis::LeftStickY)
                };
                for (axis, value) in [(axis_x, x), (axis_y, y)] {
                    let changed = RawGamepadAxisChangedEvent::new(entity, axis, value);
                    raw.write(RawGamepadEvent::from(changed));
                    axes.write(changed);
                }
            }
            PadAction::Button { button, down } => {
                let changed = RawGamepadButtonChangedEvent::new(
                    entity,
                    pad_button(button),
                    if down { 1.0 } else { 0.0 },
                );
                raw.write(RawGamepadEvent::from(changed));
                buttons.write(changed);
            }
        }
    }
}

fn log_pads(pads: Query<(Entity, Option<&Name>), Added<Gamepad>>) {
    for (entity, name) in &pads {
        log::info!(
            target: LOG_TARGET,
            "[Standin.Pad] connected entity={entity} name={}",
            name.map_or("<none>", Name::as_str)
        );
    }
}

/// The camera's frame counter and the pose frames it reads.
#[derive(Default)]
struct CameraLog {
    frames: u64,
    poses: Vec<PoseFrame>,
}

fn log_camera(
    peer: Option<NonSend<BrawlerPeer>>,
    status: Option<Res<PeerStatus>>,
    view: Option<Res<BrawlerCameraView>>,
    players: Res<LocalPlayers>,
    run: Option<Res<ScriptRun>>,
    mut log: Local<CameraLog>,
) {
    let (Some(peer), Some(status), Some(view)) = (peer, status, view) else {
        return;
    };
    if status.role != Role::Client || !status.started() {
        return;
    }
    let log = &mut *log;
    if peer.peer().present_into(&mut log.poses).is_err() {
        return;
    }
    log.frames += 1;
    let local_ids: Vec<u32> = status
        .own_sim_id
        .into_iter()
        .chain(players.live().filter_map(|player| player.sim_id))
        .collect();
    let mut presented: Vec<u32> = log
        .poses
        .iter()
        .map(|pose| pose.sim_id)
        .filter(|sim_id| local_ids.contains(sim_id))
        .collect();
    presented.sort_unstable();
    presented.dedup();
    let roots: Vec<String> = presented
        .iter()
        .filter_map(|sim_id| log.poses.iter().find(|pose| pose.sim_id == *sim_id))
        .map(|pose| {
            format!(
                "{}:({:.3}, {:.3}, {:.3})",
                pose.sim_id, pose.root[0], pose.root[1], pose.root[2]
            )
        })
        .collect();
    let roots = roots.join(";");
    let requested: Vec<u8> = players
        .iter()
        .filter(|player| player.state == LocalPlayerState::Requested)
        .map(|player| player.local_index)
        .collect();
    let tick = run
        .and_then(|run| run.epoch)
        .and_then(|epoch| tick_at(file_log::unix_seconds() - epoch))
        .map_or_else(|| "none".to_owned(), |tick| tick.to_string());
    let Some(solved) = view.view else {
        log::info!(
            target: LOG_TARGET,
            "[Standin.Camera] frame={} tick={tick} mode=None local_presented={presented:?} roots=[{roots}] requested={requested:?}",
            log.frames
        );
        return;
    };
    log::info!(
        target: LOG_TARGET,
        "[Standin.Camera] frame={} tick={tick} mode={} reseeded={} blending={} collided={} pitch={:.3} yaw={:.3} boom={:.3} hfov={:.3} eye=({:.3}, {:.3}, {:.3}) local_presented={presented:?} roots=[{roots}] requested={requested:?}",
        log.frames,
        match solved.mode {
            CameraMode::Solo => "Solo",
            CameraMode::Shared => "Shared",
        },
        solved.reseeded,
        solved.blending,
        solved.collided,
        solved.view_pitch_deg,
        solved.view_yaw_deg,
        solved.boom_length_metres,
        solved.horizontal_fov_deg,
        solved.eye[0],
        solved.eye[1],
        solved.eye[2]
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
        KeyName::Tab => KeyCode::Tab,
        KeyName::End => KeyCode::End,
        KeyName::H => KeyCode::KeyH,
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
    queue: Res<DeviceQueue>,
    windows: Query<Entity, With<PrimaryWindow>>,
    mut keys: MessageWriter<KeyboardInput>,
    mut buttons: MessageWriter<MouseButtonInput>,
    mut cursors: MessageWriter<CursorMoved>,
    mut motions: MessageWriter<MouseMotion>,
) {
    let window = windows.single().unwrap_or(Entity::PLACEHOLDER);
    for &command in &queue.0 {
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
    #[test]
    fn the_scripts_pads_connect_in_order_and_pad_k_reaches_index_k_only_while_it_is_live() {
        let mut app = devices_app();
        let real_pads = app
            .world_mut()
            .query::<&Gamepad>()
            .iter(app.world())
            .count();
        let pad = |pad: u8, action: PadAction| Command::Pad { pad, action };
        app.world_mut().resource_mut::<DeviceQueue>().0.extend([
            pad(1, PadAction::Connect),
            pad(0, PadAction::Connect),
            pad(1, PadAction::Connect),
        ]);
        app.update();
        let mut names: Vec<String> = app
            .world_mut()
            .query::<(&Gamepad, &Name)>()
            .iter(app.world())
            .map(|(_, name)| name.as_str().to_owned())
            .filter(|name| name.starts_with("standin pad"))
            .collect();
        names.sort();
        assert_eq!(names, ["standin pad 0", "standin pad 1"]);
        app.world_mut().resource_mut::<DeviceQueue>().0.extend([
            pad(
                0,
                PadAction::Stick {
                    right: false,
                    x: 0.5,
                    y: -0.25,
                },
            ),
            pad(
                1,
                PadAction::Stick {
                    right: true,
                    x: 1.0,
                    y: 0.0,
                },
            ),
            pad(
                1,
                PadAction::Button {
                    button: PadButton::RightTrigger2,
                    down: true,
                },
            ),
        ]);
        app.update();
        let players = app.world().resource::<LocalControls>().players;
        assert!(
            players[1].is_none(),
            "an authority has no Live index 1, so pad 1 sends nothing"
        );
        if real_pads == 0 {
            let own = players[0].expect("local index 0 always gets controls");
            assert_eq!(own.left_stick, [0.5, -0.25]);
            assert_eq!(own.right_stick, [0.0, 0.0]);
            assert!(!own.right_attack);
        }
    }
}
