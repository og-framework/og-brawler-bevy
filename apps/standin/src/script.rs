// SPDX-License-Identifier: BUSL-1.1
// docs/Standin-rationale.md

use og_brawler::ScriptedInput;

pub const TICKS_PER_SECOND: f64 = 60.0;

#[derive(Debug, Clone, Copy, PartialEq)]
pub enum Command {
    Move { x: f32, z: f32 },
    Idle,
    Quit,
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
            let command = match words[1..] {
                ["move", x, z] => {
                    let x: f32 = x.parse().map_err(|_| bad("x is not a number"))?;
                    let z: f32 = z.parse().map_err(|_| bad("z is not a number"))?;
                    if !x.is_finite() || !z.is_finite() || x * x + z * z > 1.0 + 1e-4 {
                        return Err(bad("(x, z) must be finite with length at most 1"));
                    }
                    Command::Move { x, z }
                }
                ["idle"] => Command::Idle,
                ["quit"] => Command::Quit,
                _ => {
                    return Err(bad(
                        "expected '<tick> move <x> <z>', '<tick> idle' or '<tick> quit'",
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
}

pub fn input_of(command: Command) -> Option<ScriptedInput> {
    match command {
        Command::Move { x, z } => Some(ScriptedInput {
            move_stick: [x, -z],
            move_direction_world: [x, 0.0, z],
            aim_direction: if x == 0.0 && z == 0.0 {
                [0.0, 0.0, -1.0]
            } else {
                [x, 0.0, z]
            },
            ..ScriptedInput::default()
        }),
        Command::Idle => Some(ScriptedInput {
            aim_direction: [0.0, 0.0, -1.0],
            ..ScriptedInput::default()
        }),
        Command::Quit => None,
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
                    command: Command::Move { x: 1.0, z: 0.0 }
                },
                Step {
                    tick: 60,
                    command: Command::Move { x: 0.0, z: -1.0 }
                },
                Step {
                    tick: 120,
                    command: Command::Idle
                },
                Step {
                    tick: 600,
                    command: Command::Quit
                },
            ]
        );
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
        ] {
            let error = Script::parse(text).unwrap_err();
            assert!(
                error.starts_with(&format!("script line {line} ")),
                "{text:?}: {error}"
            );
        }
    }

    #[test]
    fn a_move_walks_the_world_direction_and_aims_along_it() {
        let input = input_of(Command::Move { x: 0.6, z: -0.8 }).unwrap();
        assert_eq!(input.move_direction_world, [0.6, 0.0, -0.8]);
        assert_eq!(input.move_stick, [0.6, 0.8]);
        assert_eq!(input.aim_direction, [0.6, 0.0, -0.8]);
        assert_eq!(
            input_of(Command::Idle).unwrap().move_direction_world,
            [0.0; 3]
        );
        assert_eq!(input_of(Command::Quit), None);
    }

    #[test]
    fn the_script_tick_counts_sixty_per_second_from_the_epoch() {
        assert_eq!(tick_at(-0.001), None);
        assert_eq!(tick_at(0.0), Some(0));
        assert_eq!(tick_at(4.0), Some(240));
        assert_eq!(tick_at(4.0 - 1e-9), Some(239));
    }
}
