// SPDX-License-Identifier: BUSL-1.1
// docs/Standin-rationale.md

use og_brawler::ScriptedInput;

pub const TICKS_PER_SECOND: f64 = 60.0;

/// The most local players a script can drive: indices 0 to 3.
pub const LOCAL_PLAYERS: u8 = 4;

/// `ScriptedInput::flags`' guard bit.
pub const GUARD_FLAG: u8 = 1;

/// A key the synthetic device commands press: the keys `bevy_og_brawler`'s device map reads.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum KeyName {
    W,
    A,
    S,
    D,
    LeftShift,
    Digit(u8),
    Tab,
    End,
    H,
}

impl KeyName {
    fn parse(word: &str) -> Option<KeyName> {
        Some(match word {
            "W" => KeyName::W,
            "A" => KeyName::A,
            "S" => KeyName::S,
            "D" => KeyName::D,
            "LeftShift" => KeyName::LeftShift,
            "Tab" => KeyName::Tab,
            "End" => KeyName::End,
            "H" => KeyName::H,
            digit if digit.len() == 1 && digit.as_bytes()[0].is_ascii_digit() => {
                KeyName::Digit(digit.as_bytes()[0] - b'0')
            }
            _ => return None,
        })
    }
}

/// A synthetic gamepad's button: the buttons `bevy_og_brawler`'s device map reads.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum PadButton {
    RightTrigger,
    RightTrigger2,
    LeftTrigger,
    North,
    View,
    DPadUp,
    DPadDown,
    DPadLeft,
    DPadRight,
}

impl PadButton {
    fn parse(word: &str) -> Option<PadButton> {
        Some(match word {
            "RightTrigger" => PadButton::RightTrigger,
            "RightTrigger2" => PadButton::RightTrigger2,
            "LeftTrigger" => PadButton::LeftTrigger,
            "North" => PadButton::North,
            "View" => PadButton::View,
            "DPadUp" => PadButton::DPadUp,
            "DPadDown" => PadButton::DPadDown,
            "DPadLeft" => PadButton::DPadLeft,
            "DPadRight" => PadButton::DPadRight,
            _ => return None,
        })
    }
}

/// What a script does to its synthetic gamepad.
#[derive(Debug, Clone, Copy, PartialEq)]
pub enum PadAction {
    /// Connects it, after the script's lower-numbered pads.
    Connect,
    /// Sets a stick: x right, y up, each -1 to 1.
    Stick { right: bool, x: f32, y: f32 },
    /// Presses or releases a button.
    Button { button: PadButton, down: bool },
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub enum Command {
    Move { local_index: u8, x: f32, z: f32 },
    Idle { local_index: u8 },
    AttackLeft { local_index: u8, x: f32, z: f32 },
    AttackRight { local_index: u8, x: f32, z: f32 },
    Guard { local_index: u8, x: f32, z: f32 },
    JoinLocal,
    LeaveLocal,
    MatchStart,
    MatchStop,
    Quit,
    Key { key: KeyName, down: bool },
    MouseButton { right: bool, down: bool },
    Cursor { x: f32, y: f32 },
    Look { dx: f32, dy: f32 },
    Pad { pad: u8, action: PadAction },
}

impl Command {
    /// A synthetic device event, which needs `--devices`.
    pub fn is_device(&self) -> bool {
        matches!(
            self,
            Command::Key { .. }
                | Command::MouseButton { .. }
                | Command::Cursor { .. }
                | Command::Look { .. }
                | Command::Pad { .. }
        )
    }
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Step {
    pub tick: u32,
    pub command: Command,
}

#[derive(Debug, Clone, Default, PartialEq)]
pub struct Script {
    steps: Vec<Step>,
}

impl Script {
    pub fn parse(text: &str) -> Result<Script, String> {
        let mut steps: Vec<Step> = Vec::new();
        for (number, line) in (1u32..).zip(text.lines()) {
            let line = line.split('#').next().unwrap_or("").trim();
            if line.is_empty() {
                continue;
            }
            let bad = |why: &str| format!("script line {number} '{line}': {why}");
            let words: Vec<&str> = line.split_whitespace().collect();
            let tick: u32 = words[0]
                .parse()
                .map_err(|_| bad("the first word is not a tick"))?;
            let (local_index, rest) = match words[1..] {
                ["local", index, ref rest @ ..] => {
                    let index: u8 = index
                        .parse()
                        .ok()
                        .filter(|index| *index < LOCAL_PLAYERS)
                        .ok_or_else(|| bad("the local index is not 0 to 3"))?;
                    (index, rest)
                }
                ref rest => (0, rest),
            };
            let local = local_index != 0 || words.get(1) == Some(&"local");
            let state = |word: &str| match word {
                "down" => Ok(true),
                "up" => Ok(false),
                _ => Err(bad("the state is not 'down' or 'up'")),
            };
            let pair = |a: &str, b: &str| -> Result<(f32, f32), String> {
                let a: f32 = a.parse().map_err(|_| bad("not a number"))?;
                let b: f32 = b.parse().map_err(|_| bad("not a number"))?;
                if a.is_finite() && b.is_finite() {
                    Ok((a, b))
                } else {
                    Err(bad("not a finite number"))
                }
            };
            let aim = |x: &str, z: &str| -> Result<(f32, f32), String> {
                let (x, z) = pair(x, z)?;
                if (x * x + z * z - 1.0).abs() > 1e-3 {
                    return Err(bad("the aim (x, z) must have length 1"));
                }
                Ok((x, z))
            };
            let command = match rest {
                ["attack", "left", x, z] => {
                    let (x, z) = aim(x, z)?;
                    Command::AttackLeft { local_index, x, z }
                }
                ["attack", "right", x, z] => {
                    let (x, z) = aim(x, z)?;
                    Command::AttackRight { local_index, x, z }
                }
                ["guard", x, z] => {
                    let (x, z) = aim(x, z)?;
                    Command::Guard { local_index, x, z }
                }
                ["move", x, z] => {
                    let x: f32 = x.parse().map_err(|_| bad("x is not a number"))?;
                    let z: f32 = z.parse().map_err(|_| bad("z is not a number"))?;
                    if !x.is_finite() || !z.is_finite() || x * x + z * z > 1.0 + 1e-4 {
                        return Err(bad("(x, z) must be finite with length at most 1"));
                    }
                    Command::Move { local_index, x, z }
                }
                ["idle"] => Command::Idle { local_index },
                ["join_local"] if !local => Command::JoinLocal,
                ["leave_local"] if !local => Command::LeaveLocal,
                ["quit"] if !local => Command::Quit,
                ["match", "start"] if !local => Command::MatchStart,
                ["match", "stop"] if !local => Command::MatchStop,
                ["key", name, down] if !local => Command::Key {
                    key: KeyName::parse(name).ok_or_else(|| {
                        bad("the key is not W, A, S, D, LeftShift, Tab, End or a digit")
                    })?,
                    down: state(down)?,
                },
                ["pad", pad, action @ ..] if !local => {
                    let pad: u8 = pad
                        .parse()
                        .ok()
                        .filter(|pad| *pad < LOCAL_PLAYERS)
                        .ok_or_else(|| bad("the pad is not 0 to 3"))?;
                    let action = match action {
                        ["connect"] => PadAction::Connect,
                        ["stick", side @ ("left" | "right"), x, y] => {
                            let (x, y) = pair(x, y)?;
                            if x.abs() > 1.0 || y.abs() > 1.0 {
                                return Err(bad("a stick axis is -1 to 1"));
                            }
                            PadAction::Stick {
                                right: *side == "right",
                                x,
                                y,
                            }
                        }
                        ["button", name, down] => PadAction::Button {
                            button: PadButton::parse(name).ok_or_else(|| {
                                bad("the pad button is not one the device map reads")
                            })?,
                            down: state(down)?,
                        },
                        _ => {
                            return Err(bad(
                                "expected '<tick> pad <k> connect', '<tick> pad <k> stick left|right <x> <y>' \
                                 or '<tick> pad <k> button <B> down|up'",
                            ));
                        }
                    };
                    Command::Pad { pad, action }
                }
                ["mouse", button @ ("left" | "right"), down] if !local => Command::MouseButton {
                    right: *button == "right",
                    down: state(down)?,
                },
                ["cursor", x, y] if !local => {
                    let (x, y) = pair(x, y)?;
                    Command::Cursor { x, y }
                }
                ["look", dx, dy] if !local => {
                    let (dx, dy) = pair(dx, dy)?;
                    Command::Look { dx, dy }
                }
                _ => {
                    return Err(bad(
                        "expected '<tick> [local <i>] move <x> <z>', '<tick> [local <i>] idle', \
                         '<tick> [local <i>] attack left|right <x> <z>', '<tick> [local <i>] guard <x> <z>', \
                         '<tick> join_local', '<tick> leave_local', '<tick> match start|stop', '<tick> quit', \
                         '<tick> key <K> down|up', \
                         '<tick> mouse left|right down|up', '<tick> cursor <x> <y>', '<tick> look <dx> <dy>' \
                         or '<tick> pad <k> ...'",
                    ));
                }
            };
            if steps.last().is_some_and(|last| last.tick > tick) {
                return Err(bad("ticks must not decrease"));
            }
            if steps
                .last()
                .is_some_and(|last| last.command == Command::Quit)
            {
                return Err(bad("nothing may follow quit"));
            }
            steps.push(Step { tick, command });
        }
        Ok(Script { steps })
    }

    pub fn steps(&self) -> &[Step] {
        &self.steps
    }

    /// Whether a step is a match command, which the server alone runs, with `--host-spawns`.
    pub fn has_match_steps(&self) -> bool {
        self.steps
            .iter()
            .any(|step| matches!(step.command, Command::MatchStart | Command::MatchStop))
    }

    /// Whether a step writes a synthetic device event.
    pub fn has_device_steps(&self) -> bool {
        self.steps.iter().any(|step| step.command.is_device())
    }
}

pub fn input_of(command: Command) -> Option<(u8, ScriptedInput)> {
    match command {
        Command::Move { local_index, x, z } => Some((
            local_index,
            ScriptedInput {
                move_stick: [x, -z],
                move_direction_world: [x, 0.0, z],
                aim_direction: if x == 0.0 && z == 0.0 {
                    [0.0, 0.0, -1.0]
                } else {
                    [x, 0.0, z]
                },
                ..ScriptedInput::default()
            },
        )),
        Command::Idle { local_index } => Some((
            local_index,
            ScriptedInput {
                aim_direction: [0.0, 0.0, -1.0],
                ..ScriptedInput::default()
            },
        )),
        Command::AttackLeft { local_index, x, z } => Some((
            local_index,
            ScriptedInput {
                aim_direction: [x, 0.0, z],
                attack_left: true,
                ..ScriptedInput::default()
            },
        )),
        Command::AttackRight { local_index, x, z } => Some((
            local_index,
            ScriptedInput {
                aim_direction: [x, 0.0, z],
                attack_right: true,
                ..ScriptedInput::default()
            },
        )),
        Command::Guard { local_index, x, z } => Some((
            local_index,
            ScriptedInput {
                aim_direction: [x, 0.0, z],
                flags: GUARD_FLAG,
                ..ScriptedInput::default()
            },
        )),
        Command::JoinLocal
        | Command::LeaveLocal
        | Command::MatchStart
        | Command::MatchStop
        | Command::Quit
        | Command::Key { .. }
        | Command::MouseButton { .. }
        | Command::Cursor { .. }
        | Command::Look { .. }
        | Command::Pad { .. } => None,
    }
}

pub fn tick_at(seconds_since_epoch: f64) -> Option<u32> {
    (seconds_since_epoch >= 0.0).then(|| (seconds_since_epoch * TICKS_PER_SECOND).floor() as u32)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_script_parses_with_comments_and_blank_lines() {
        let script =
            Script::parse("# client 1\n\n0 move 1 0\n60 move 0 -1  # north\n120 idle\n600 quit\n")
                .unwrap();
        assert_eq!(
            script.steps(),
            [
                Step {
                    tick: 0,
                    command: Command::Move {
                        local_index: 0,
                        x: 1.0,
                        z: 0.0
                    }
                },
                Step {
                    tick: 60,
                    command: Command::Move {
                        local_index: 0,
                        x: 0.0,
                        z: -1.0
                    }
                },
                Step {
                    tick: 120,
                    command: Command::Idle { local_index: 0 }
                },
                Step {
                    tick: 600,
                    command: Command::Quit
                },
            ]
        );
    }

    #[test]
    fn a_coop_script_names_local_indices_and_joins_and_leaves() {
        let script = Script::parse(
            "0 move 1 0\n120 join_local\n130 local 1 move 0 1\n180 local 1 idle\n\
             190 local 0 idle\n360 leave_local\n600 quit\n",
        )
        .unwrap();
        let commands: Vec<Command> = script.steps().iter().map(|step| step.command).collect();
        assert_eq!(
            commands,
            [
                Command::Move {
                    local_index: 0,
                    x: 1.0,
                    z: 0.0
                },
                Command::JoinLocal,
                Command::Move {
                    local_index: 1,
                    x: 0.0,
                    z: 1.0
                },
                Command::Idle { local_index: 1 },
                Command::Idle { local_index: 0 },
                Command::LeaveLocal,
                Command::Quit,
            ]
        );
        let (index, input) = input_of(commands[2]).unwrap();
        assert_eq!(index, 1);
        assert_eq!(input.move_direction_world, [0.0, 0.0, 1.0]);
        assert_eq!(input_of(Command::JoinLocal), None);
        assert_eq!(input_of(Command::LeaveLocal), None);
    }

    #[test]
    fn every_malformed_script_is_refused_with_its_line() {
        for (text, line) in [
            ("x move 1 0", 1),
            ("0 move 1", 1),
            ("0 move 1 nan", 1),
            ("0 move 1 1", 1),
            ("0 jump", 1),
            ("10 idle\n5 idle", 2),
            ("0 quit\n1 idle", 2),
            ("-1 idle", 1),
            ("0 local 4 idle", 1),
            ("0 local x idle", 1),
            ("0 local 1", 1),
            ("0 local 1 quit", 1),
            ("0 local 0 join_local", 1),
            ("0 local 1 leave_local", 1),
            ("0 join_local 1", 1),
            ("0 key Q down", 1),
            ("0 key W pressed", 1),
            ("0 local 1 key W down", 1),
            ("0 mouse middle down", 1),
            ("0 cursor 1 nan", 1),
            ("0 look 1", 1),
            ("0 attack left 1", 1),
            ("0 attack middle 1 0", 1),
            ("0 attack right 0.5 0", 1),
            ("0 attack right 0 0", 1),
            ("0 attack left nan 1", 1),
            ("0 guard 1", 1),
            ("0 guard 2 0", 1),
            ("0 guard 0 0 1", 1),
            ("0 pad 4 connect", 1),
            ("0 local 1 pad 1 connect", 1),
            ("0 pad 0 plug", 1),
            ("0 pad 0 stick middle 0 0", 1),
            ("0 pad 0 stick left 1.5 0", 1),
            ("0 pad 0 stick left 0 nan", 1),
            ("0 pad 0 button South down", 1),
            ("0 pad 0 button North pressed", 1),
        ] {
            let error = Script::parse(text).unwrap_err();
            assert!(
                error.starts_with(&format!("script line {line} ")),
                "{text:?}: {error}"
            );
        }
    }

    #[test]
    fn the_device_commands_parse_and_need_no_local_index() {
        let script = Script::parse(
            "0 key W down\n1 key LeftShift up\n2 key 5 down\n3 mouse right down\n4 cursor 640 360\n5 look -3 2\n",
        )
        .unwrap();
        let commands: Vec<Command> = script.steps().iter().map(|step| step.command).collect();
        assert_eq!(
            commands,
            [
                Command::Key {
                    key: KeyName::W,
                    down: true
                },
                Command::Key {
                    key: KeyName::LeftShift,
                    down: false
                },
                Command::Key {
                    key: KeyName::Digit(5),
                    down: true
                },
                Command::MouseButton {
                    right: true,
                    down: true
                },
                Command::Cursor { x: 640.0, y: 360.0 },
                Command::Look { dx: -3.0, dy: 2.0 },
            ]
        );
        assert!(script.has_device_steps());
        assert!(commands.iter().all(|command| input_of(*command).is_none()));
        assert!(!Script::parse("0 move 1 0\n").unwrap().has_device_steps());
    }

    #[test]
    fn the_legend_toggles_h_and_the_pads_view_button_parse_as_device_commands() {
        let script = Script::parse("0 key H down\n1 pad 0 button View up\n").unwrap();
        let commands: Vec<Command> = script.steps().iter().map(|step| step.command).collect();
        assert_eq!(
            commands,
            [
                Command::Key {
                    key: KeyName::H,
                    down: true
                },
                Command::Pad {
                    pad: 0,
                    action: PadAction::Button {
                        button: PadButton::View,
                        down: false
                    }
                },
            ]
        );
    }

    #[test]
    fn the_local_coop_keys_and_the_synthetic_pads_parse_as_device_commands() {
        let script = Script::parse(
            "0 pad 0 connect
1 pad 1 connect
2 key Tab down
3 key Tab up
4 pad 1 stick left -0.5 1
             5 pad 0 stick right 1 0
6 pad 1 button RightTrigger2 down
7 key End down
",
        )
        .unwrap();
        assert!(script.has_device_steps());
        let commands: Vec<Command> = script.steps().iter().map(|step| step.command).collect();
        assert_eq!(
            commands,
            [
                Command::Pad {
                    pad: 0,
                    action: PadAction::Connect
                },
                Command::Pad {
                    pad: 1,
                    action: PadAction::Connect
                },
                Command::Key {
                    key: KeyName::Tab,
                    down: true
                },
                Command::Key {
                    key: KeyName::Tab,
                    down: false
                },
                Command::Pad {
                    pad: 1,
                    action: PadAction::Stick {
                        right: false,
                        x: -0.5,
                        y: 1.0
                    }
                },
                Command::Pad {
                    pad: 0,
                    action: PadAction::Stick {
                        right: true,
                        x: 1.0,
                        y: 0.0
                    }
                },
                Command::Pad {
                    pad: 1,
                    action: PadAction::Button {
                        button: PadButton::RightTrigger2,
                        down: true
                    }
                },
                Command::Key {
                    key: KeyName::End,
                    down: true
                },
            ]
        );
        assert!(commands.iter().all(|command| input_of(*command).is_none()));
    }

    #[test]
    fn a_move_walks_the_world_direction_and_aims_along_it() {
        let (index, input) = input_of(Command::Move {
            local_index: 0,
            x: 0.6,
            z: -0.8,
        })
        .unwrap();
        assert_eq!(index, 0);
        assert_eq!(input.move_direction_world, [0.6, 0.0, -0.8]);
        assert_eq!(input.move_stick, [0.6, 0.8]);
        assert_eq!(input.aim_direction, [0.6, 0.0, -0.8]);
        assert_eq!(
            input_of(Command::Idle { local_index: 0 })
                .unwrap()
                .1
                .move_direction_world,
            [0.0; 3]
        );
        assert_eq!(input_of(Command::Quit), None);
    }

    #[test]
    fn an_attack_presses_its_button_and_a_guard_holds_the_guard_bit_both_aimed_and_standing() {
        let script = Script::parse(
            "0 attack left 0.6 -0.8\n8 idle\n20 local 1 attack right -1 0\n30 guard 0 1\n90 idle\n",
        )
        .unwrap();
        let commands: Vec<Command> = script.steps().iter().map(|step| step.command).collect();
        assert_eq!(
            commands[..4],
            [
                Command::AttackLeft {
                    local_index: 0,
                    x: 0.6,
                    z: -0.8
                },
                Command::Idle { local_index: 0 },
                Command::AttackRight {
                    local_index: 1,
                    x: -1.0,
                    z: 0.0
                },
                Command::Guard {
                    local_index: 0,
                    x: 0.0,
                    z: 1.0
                },
            ]
        );
        assert!(!script.has_device_steps());
        let (index, left) = input_of(commands[0]).unwrap();
        assert_eq!(index, 0);
        assert_eq!(
            (left.attack_left, left.attack_right, left.flags),
            (true, false, 0)
        );
        assert_eq!(left.aim_direction, [0.6, 0.0, -0.8]);
        assert_eq!(
            (left.move_stick, left.move_direction_world),
            ([0.0; 2], [0.0; 3])
        );
        let (index, right) = input_of(commands[2]).unwrap();
        assert_eq!(index, 1);
        assert_eq!((right.attack_left, right.attack_right), (false, true));
        let (_, guard) = input_of(commands[3]).unwrap();
        assert_eq!(
            (guard.attack_left, guard.attack_right, guard.flags),
            (false, false, GUARD_FLAG)
        );
        assert_eq!(guard.aim_direction, [0.0, 0.0, 1.0]);
        assert_eq!(
            (guard.move_stick, guard.move_direction_world),
            ([0.0; 2], [0.0; 3])
        );
        let (_, idle) = input_of(commands[1]).unwrap();
        assert_eq!(
            (idle.attack_left, idle.attack_right, idle.flags),
            (false, false, 0)
        );
    }

    #[test]
    fn the_script_tick_counts_sixty_per_second_from_the_epoch() {
        assert_eq!(tick_at(-0.001), None);
        assert_eq!(tick_at(0.0), Some(0));
        assert_eq!(tick_at(4.0), Some(240));
        assert_eq!(tick_at(4.0 - 1e-9), Some(239));
    }
}
