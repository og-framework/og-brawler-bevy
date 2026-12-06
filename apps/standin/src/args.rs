// SPDX-License-Identifier: BUSL-1.1
// docs/Standin-rationale.md

use std::net::{Ipv4Addr, SocketAddrV4};
use std::num::NonZeroU32;
use std::path::PathBuf;
use std::time::Duration;

pub const USAGE: &str = "usage:
  standin --server --port <P> [--bind <A>] [--tag <T>] [--role <R>] [--script <F>] [--epoch-file <F>] [--seed <HEX64>]
          [--max-players <1..8>] [--max-local-players <1..4>] [--kill-plane <H>] [--host-spawns] [FLOOR | TERRAIN]
           (--host-spawns seats no brawler as a client connects: the script's match start and match stop do)
  standin --client --connect <A:P> [--headless | --screenshot-at <TICK>... RENDER] [--devices] [--bind <A>]
          [--tag <T>] [--role <R>] [--script <F>] [--epoch-file <F>] [--seed <HEX64>] [--ready-timeout <S>]
          [--max-players <1..8>] [--kill-plane <H>] [FLOOR | TERRAIN]
           (--kill-plane is the ring-out plane's height in world metres, the same on server and clients; default
           og-brawler's: the terrain's lowest height less a margin, or the authored plane on the floor)
           (without --headless the client opens a 1280x720 window, VSync, at most 60 fps unless --cap-at off;
           F12 saves a screenshot,
           and each --screenshot-at saves one at that script tick, both under runs/<T>/screenshots; --devices drives
           the local players by the keyboard, the mouse and the gamepads, and lets the script's key, mouse, cursor
           and look commands write synthetic device events)
  RENDER:  [--cap-at first|last|loop|off] [--frame-latency bevy|1|2|3] [--pipelined on|off] [--anatomy]
           (the windowed client's frame: where the 60 fps cap waits, in First, in Last or in the event loop before
           the input is pumped, default loop, or off: no cap and no VSync, updated continuously, focused or not;
           the swap chain's maximum frame latency, default 1 (bevy leaves
           Bevy's own, 2); Bevy's pipelined rendering, default off; --anatomy logs one [Standin.Anatomy] line per frame when the
           app exits)
  FLOOR:   [--floor-half-extents <X,Y,Z>] [--floor-centre <X,Y,Z>]
           (the flat box floor; default half extents 15,0.5,15 at 0,-0.5,0)
  TERRAIN: --terrain-seed <U64> [--spawn-centre <X,Z>] [--spawn-clearance <M>] [--provider-delay <S>]
           [--preload-target <X,Z>]... [--anchor <X,Y,Z>] [--anchor-range <M>] [--grid-k <1..16>]
           (streams SeededTerrain; --provider-delay holds the chunks requested after the start S seconds;
           each --preload-target, at most 7, replaces the next spawn slot from slot 1 on; --anchor is the sim
           frame's origin in world metres, default 0,0,0, the same on server and clients; --anchor-range is the
           anchor-distance limit, default the library's; --grid-k is the terrain's slot grid K, default 8, the
           same on server and clients)
  standin            (prints the ABI version and the backend token)";

/// `--max-players`' range: og-brawler's `hardPlayerCeiling`, the ABI's `max_players` range.
pub const MAX_PLAYERS: u32 = 8;
/// `--max-local-players`' range: og-brawler's `maxLocalPlayersPerClient`.
pub const MAX_LOCAL_PLAYERS: u32 = 4;

pub const DEFAULT_SEED: [u8; 32] = [0x5A; 32];

/// `--spawn-clearance`'s default: the height of a spawn point above the terrain, metres.
pub const DEFAULT_SPAWN_CLEARANCE: f32 = 1.2;

/// `--preload-target`'s limit: the spawn slots after slot 0.
pub const MAX_PRELOAD_TARGETS: usize = 7;

/// `--screenshot-at`'s limit.
pub const MAX_SCREENSHOTS: usize = 32;

/// `--grid-k`'s range: the ABI's `OGB_MAX_GRID_K`.
pub const MAX_GRID_K: u32 = 16;

pub const MAX_FRAME_LATENCY: u32 = 3;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum CapAt {
    First,
    Last,
    Loop,
    Off,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct RenderOptions {
    pub cap_at: CapAt,
    pub frame_latency: Option<NonZeroU32>,
    pub pipelined: bool,
    pub anatomy: bool,
}

impl Default for RenderOptions {
    fn default() -> RenderOptions {
        RenderOptions {
            cap_at: CapAt::Loop,
            frame_latency: NonZeroU32::new(1),
            pipelined: false,
            anatomy: false,
        }
    }
}

#[derive(Debug, Clone, PartialEq)]
pub enum Mode {
    Info,
    Server { port: u16 },
    Client { server: SocketAddrV4 },
}

#[derive(Debug, Clone, PartialEq)]
pub struct Args {
    pub mode: Mode,
    pub bind: Ipv4Addr,
    pub tag: String,
    pub role: String,
    pub script: Option<PathBuf>,
    pub epoch_file: Option<PathBuf>,
    pub seed: [u8; 32],
    pub ready_timeout: Duration,
    pub max_players: Option<u32>,
    pub max_local_players: Option<u32>,
    pub kill_plane: Option<f32>,
    pub host_spawns: bool,
    pub terrain_seed: Option<u64>,
    pub spawn_centre: [f64; 2],
    pub spawn_clearance: f32,
    pub provider_delay: Option<Duration>,
    pub floor_half_extents: Option<[f32; 3]>,
    pub floor_centre: Option<[f32; 3]>,
    pub preload_targets: Vec<[f64; 2]>,
    pub anchor: [f64; 3],
    pub anchor_range: Option<f32>,
    pub grid_k: Option<u32>,
    pub windowed: bool,
    pub screenshot_at: Vec<u32>,
    pub devices: bool,
    pub render: RenderOptions,
}

impl Args {
    /// Whether a floor flag was given.
    pub fn floor_given(&self) -> bool {
        self.floor_half_extents.is_some() || self.floor_centre.is_some()
    }
}

impl Args {
    pub fn parse(mut words: impl Iterator<Item = String>) -> Result<Args, String> {
        let mut server = false;
        let mut client = false;
        let mut headless = false;
        let mut port = None;
        let mut connect = None;
        let mut render_flags: Vec<String> = Vec::new();
        let mut args = Args {
            mode: Mode::Info,
            bind: Ipv4Addr::LOCALHOST,
            tag: "standin".to_owned(),
            role: String::new(),
            script: None,
            epoch_file: None,
            seed: DEFAULT_SEED,
            ready_timeout: Duration::from_secs(20),
            max_players: None,
            max_local_players: None,
            kill_plane: None,
            host_spawns: false,
            terrain_seed: None,
            spawn_centre: [0.0, 0.0],
            spawn_clearance: DEFAULT_SPAWN_CLEARANCE,
            provider_delay: None,
            floor_half_extents: None,
            floor_centre: None,
            preload_targets: Vec::new(),
            anchor: [0.0; 3],
            anchor_range: None,
            grid_k: None,
            windowed: false,
            screenshot_at: Vec::new(),
            devices: false,
            render: RenderOptions::default(),
        };
        while let Some(word) = words.next() {
            let mut value = || words.next().ok_or_else(|| format!("{word} needs a value"));
            match word.as_str() {
                "--server" => server = true,
                "--client" => client = true,
                "--headless" => headless = true,
                "--devices" => args.devices = true,
                "--cap-at" => {
                    args.render.cap_at = match value()?.as_str() {
                        "first" => CapAt::First,
                        "last" => CapAt::Last,
                        "loop" => CapAt::Loop,
                        "off" => CapAt::Off,
                        other => {
                            return Err(format!("--cap-at {other}: not first, last, loop or off"));
                        }
                    };
                    render_flags.push(word.clone());
                }
                "--frame-latency" => {
                    let text = value()?;
                    args.render.frame_latency = if text == "bevy" {
                        None
                    } else {
                        Some(
                            text.parse::<u32>()
                                .ok()
                                .filter(|frames| (1..=MAX_FRAME_LATENCY).contains(frames))
                                .and_then(NonZeroU32::new)
                                .ok_or_else(|| {
                                    format!(
                                        "--frame-latency {text}: not bevy or a count in 1..{MAX_FRAME_LATENCY}"
                                    )
                                })?,
                        )
                    };
                    render_flags.push(word.clone());
                }
                "--pipelined" => {
                    args.render.pipelined = match value()?.as_str() {
                        "on" => true,
                        "off" => false,
                        other => return Err(format!("--pipelined {other}: not on or off")),
                    };
                    render_flags.push(word.clone());
                }
                "--anatomy" => {
                    args.render.anatomy = true;
                    render_flags.push(word.clone());
                }
                "--screenshot-at" => {
                    let text = value()?;
                    let tick: u32 = text
                        .parse()
                        .map_err(|_| format!("--screenshot-at {text}: not a script tick"))?;
                    if args.screenshot_at.len() == MAX_SCREENSHOTS {
                        return Err(format!("--screenshot-at: at most {MAX_SCREENSHOTS}"));
                    }
                    args.screenshot_at.push(tick);
                }
                "--port" => port = Some(parse_port(&value()?)?),
                "--connect" => {
                    let text = value()?;
                    connect = Some(
                        text.parse::<SocketAddrV4>()
                            .map_err(|_| format!("--connect {text}: not an IPv4 address:port"))?,
                    );
                }
                "--bind" => {
                    let text = value()?;
                    args.bind = text
                        .parse()
                        .map_err(|_| format!("--bind {text}: not an IPv4 address"))?;
                }
                "--tag" => args.tag = checked_name("--tag", value()?)?,
                "--role" => args.role = checked_name("--role", value()?)?,
                "--script" => args.script = Some(PathBuf::from(value()?)),
                "--epoch-file" => args.epoch_file = Some(PathBuf::from(value()?)),
                "--seed" => args.seed = parse_seed(&value()?)?,
                "--ready-timeout" => {
                    let text = value()?;
                    let seconds: f64 = text
                        .parse()
                        .ok()
                        .filter(|seconds: &f64| seconds.is_finite() && *seconds > 0.0)
                        .ok_or_else(|| format!("--ready-timeout {text}: not a positive number"))?;
                    args.ready_timeout = Duration::from_secs_f64(seconds);
                }
                "--max-players" => {
                    args.max_players = Some(parse_count("--max-players", &value()?, MAX_PLAYERS)?)
                }
                "--max-local-players" => {
                    args.max_local_players = Some(parse_count(
                        "--max-local-players",
                        &value()?,
                        MAX_LOCAL_PLAYERS,
                    )?)
                }
                "--kill-plane" => {
                    let text = value()?;
                    args.kill_plane = Some(
                        text.parse::<f32>()
                            .ok()
                            .filter(|height: &f32| height.is_finite())
                            .ok_or_else(|| format!("--kill-plane {text}: not a finite number"))?,
                    );
                }
                "--host-spawns" => args.host_spawns = true,
                "--terrain-seed" => {
                    let text = value()?;
                    args.terrain_seed = Some(text.parse::<u64>().map_err(|_| {
                        format!("--terrain-seed {text}: not an unsigned 64-bit number")
                    })?);
                }
                "--spawn-centre" => args.spawn_centre = parse_xz("--spawn-centre", &value()?)?,
                "--preload-target" => {
                    let target = parse_xz("--preload-target", &value()?)?;
                    if args.preload_targets.len() == MAX_PRELOAD_TARGETS {
                        return Err(format!(
                            "--preload-target: at most {MAX_PRELOAD_TARGETS}, one per spawn slot after slot 0"
                        ));
                    }
                    args.preload_targets.push(target);
                }
                "--floor-half-extents" => {
                    args.floor_half_extents =
                        Some(parse_xyz("--floor-half-extents", &value()?, true)?)
                }
                "--floor-centre" => {
                    args.floor_centre = Some(parse_xyz("--floor-centre", &value()?, false)?)
                }
                "--provider-delay" => {
                    let text = value()?;
                    let seconds: f64 = text
                        .parse()
                        .ok()
                        .filter(|seconds: &f64| seconds.is_finite() && *seconds > 0.0)
                        .ok_or_else(|| format!("--provider-delay {text}: not a positive number"))?;
                    args.provider_delay = Some(Duration::from_secs_f64(seconds));
                }
                "--anchor" => args.anchor = parse_world_xyz("--anchor", &value()?)?,
                "--anchor-range" => {
                    let text = value()?;
                    args.anchor_range = Some(
                        text.parse::<f32>()
                            .ok()
                            .filter(|metres: &f32| metres.is_finite() && *metres > 0.0)
                            .ok_or_else(|| {
                                format!("--anchor-range {text}: not a positive number")
                            })?,
                    );
                }
                "--grid-k" => args.grid_k = Some(parse_count("--grid-k", &value()?, MAX_GRID_K)?),
                "--spawn-clearance" => {
                    let text = value()?;
                    args.spawn_clearance = text
                        .parse::<f32>()
                        .ok()
                        .filter(|metres: &f32| metres.is_finite() && *metres > 0.0)
                        .ok_or_else(|| {
                            format!("--spawn-clearance {text}: not a positive number")
                        })?;
                }
                other => return Err(format!("unknown argument {other}")),
            }
        }
        if args.terrain_seed.is_some() && args.floor_given() {
            return Err(
                "--floor-half-extents and --floor-centre build the flat floor; --terrain-seed streams terrain instead"
                    .to_owned(),
            );
        }
        if args.terrain_seed.is_none() && (args.anchor != [0.0; 3] || args.anchor_range.is_some()) {
            return Err(
                "--anchor and --anchor-range need --terrain-seed: they anchor the streamed world"
                    .to_owned(),
            );
        }
        if args.terrain_seed.is_none() && args.grid_k.is_some() {
            return Err(
                "--grid-k needs --terrain-seed: it is the streamed terrain's slot grid".to_owned(),
            );
        }
        if args.terrain_seed.is_none() && !args.preload_targets.is_empty() {
            return Err(
                "--preload-target needs --terrain-seed: it preloads streamed terrain".to_owned(),
            );
        }
        args.mode = match (server, client) {
            (false, false) => {
                if port.is_some() || connect.is_some() {
                    return Err("--port and --connect need --server or --client".to_owned());
                }
                if let Some(flag) = render_flags.first() {
                    return Err(format!("{flag} is a windowed client argument"));
                }
                Mode::Info
            }
            (true, true) => return Err("--server and --client exclude each other".to_owned()),
            (true, false) => {
                if connect.is_some() {
                    return Err("--connect is a client argument".to_owned());
                }
                if !args.screenshot_at.is_empty() {
                    return Err("--screenshot-at is a windowed client argument".to_owned());
                }
                if args.devices {
                    return Err(
                        "--devices is a client argument: the server has no local player".to_owned(),
                    );
                }
                if let Some(flag) = render_flags.first() {
                    return Err(format!("{flag} is a windowed client argument"));
                }
                Mode::Server {
                    port: port.ok_or("--server needs --port")?,
                }
            }
            (false, true) => {
                if args.host_spawns {
                    return Err(
                        "--host-spawns is a server argument: the server seats the brawlers"
                            .to_owned(),
                    );
                }
                if port.is_some() {
                    return Err(
                        "--port is a server argument; a client binds an ephemeral port".to_owned(),
                    );
                }
                if args.max_local_players.is_some() {
                    return Err(
                        "--max-local-players is a server argument: the server seats local players"
                            .to_owned(),
                    );
                }
                if headless && !args.screenshot_at.is_empty() {
                    return Err("--screenshot-at needs the window: drop --headless".to_owned());
                }
                if let Some(flag) = render_flags.first().filter(|_| headless) {
                    return Err(format!("{flag} needs the window: drop --headless"));
                }
                args.windowed = !headless;
                Mode::Client {
                    server: connect.ok_or("--client needs --connect")?,
                }
            }
        };
        if args.role.is_empty() {
            args.role = match args.mode {
                Mode::Client { .. } => "client",
                _ => "server",
            }
            .to_owned();
        }
        Ok(args)
    }
}

fn parse_xz(flag: &str, text: &str) -> Result<[f64; 2], String> {
    let bad = || format!("{flag} {text}: not two finite numbers X,Z");
    let (x, z) = text.split_once(',').ok_or_else(bad)?;
    let x: f64 = x.trim().parse().map_err(|_| bad())?;
    let z: f64 = z.trim().parse().map_err(|_| bad())?;
    if !x.is_finite() || !z.is_finite() {
        return Err(bad());
    }
    Ok([x, z])
}

fn parse_world_xyz(flag: &str, text: &str) -> Result<[f64; 3], String> {
    let bad = || format!("{flag} {text}: not three finite numbers X,Y,Z");
    let mut values = [0.0f64; 3];
    let mut parts = text.split(',');
    for value in &mut values {
        *value = parts
            .next()
            .and_then(|part| part.trim().parse::<f64>().ok())
            .filter(|value| value.is_finite())
            .ok_or_else(bad)?;
    }
    if parts.next().is_some() {
        return Err(bad());
    }
    Ok(values)
}

fn parse_xyz(flag: &str, text: &str, positive: bool) -> Result<[f32; 3], String> {
    let bad = || {
        format!(
            "{flag} {text}: not three finite{} numbers X,Y,Z",
            if positive { " positive" } else { "" }
        )
    };
    let mut values = [0.0f32; 3];
    let mut parts = text.split(',');
    for value in &mut values {
        *value = parts
            .next()
            .and_then(|part| part.trim().parse::<f32>().ok())
            .filter(|value| value.is_finite() && (!positive || *value > 0.0))
            .ok_or_else(bad)?;
    }
    if parts.next().is_some() {
        return Err(bad());
    }
    Ok(values)
}

fn parse_port(text: &str) -> Result<u16, String> {
    text.parse::<u16>()
        .ok()
        .filter(|port| *port != 0)
        .ok_or_else(|| format!("--port {text}: not a port in 1..65535"))
}

fn parse_count(flag: &str, text: &str, most: u32) -> Result<u32, String> {
    text.parse::<u32>()
        .ok()
        .filter(|count| (1..=most).contains(count))
        .ok_or_else(|| format!("{flag} {text}: not a count in 1..{most}"))
}

fn checked_name(flag: &str, text: String) -> Result<String, String> {
    let valid = !text.is_empty()
        && text
            .chars()
            .all(|c| c.is_ascii_alphanumeric() || c == '_' || c == '-' || c == '.');
    if valid && text != "." && text != ".." {
        Ok(text)
    } else {
        Err(format!(
            "{flag} {text}: use letters, digits, '_', '-' and '.'"
        ))
    }
}

fn parse_seed(text: &str) -> Result<[u8; 32], String> {
    let bad = || format!("--seed {text}: not 64 hexadecimal digits");
    if text.len() != 64 || !text.is_ascii() {
        return Err(bad());
    }
    let mut seed = [0u8; 32];
    for (index, byte) in seed.iter_mut().enumerate() {
        *byte = u8::from_str_radix(&text[index * 2..index * 2 + 2], 16).map_err(|_| bad())?;
    }
    Ok(seed)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn parse(words: &[&str]) -> Result<Args, String> {
        Args::parse(words.iter().map(|word| (*word).to_owned()))
    }

    #[test]
    fn a_server_and_a_headless_client_parse() {
        let server = parse(&[
            "--server", "--port", "7001", "--tag", "t1", "--role", "server",
        ])
        .unwrap();
        assert_eq!(server.mode, Mode::Server { port: 7001 });
        assert_eq!(
            (server.tag.as_str(), server.role.as_str()),
            ("t1", "server")
        );
        assert_eq!(server.bind, Ipv4Addr::LOCALHOST);
        assert_eq!(server.seed, DEFAULT_SEED);

        let client = parse(&[
            "--client",
            "--connect",
            "127.0.0.1:7001",
            "--headless",
            "--script",
            "a.txt",
            "--seed",
            &"a5".repeat(32),
        ])
        .unwrap();
        assert_eq!(
            client.mode,
            Mode::Client {
                server: SocketAddrV4::new(Ipv4Addr::LOCALHOST, 7001)
            }
        );
        assert_eq!(client.role, "client");
        assert_eq!(client.script, Some(PathBuf::from("a.txt")));
        assert_eq!(client.seed, [0xA5; 32]);
        assert_eq!(client.max_players, None);
        assert_eq!(parse(&[]).unwrap().mode, Mode::Info);
    }

    #[test]
    fn a_client_without_headless_is_windowed_and_takes_its_screenshot_ticks() {
        let headless = parse(&["--client", "--connect", "127.0.0.1:7001", "--headless"]).unwrap();
        assert!(!headless.windowed);
        assert!(headless.screenshot_at.is_empty());
        let windowed = parse(&[
            "--client",
            "--connect",
            "127.0.0.1:7001",
            "--screenshot-at",
            "300",
            "--screenshot-at",
            "60",
        ])
        .unwrap();
        assert!(windowed.windowed);
        assert_eq!(windowed.screenshot_at, vec![300, 60]);
        let server = parse(&["--server", "--port", "7001"]).unwrap();
        assert!(!server.windowed);
        assert!(!server.devices && !headless.devices);
        let devices = parse(&["--client", "--connect", "127.0.0.1:7001", "--devices"]).unwrap();
        assert!(devices.devices && devices.windowed);
    }

    #[test]
    fn the_render_switches_parse_on_the_windowed_client_only() {
        let client = ["--client", "--connect", "127.0.0.1:7001"];
        let plain = parse(&client).unwrap();
        assert_eq!(plain.render, RenderOptions::default());
        assert_eq!(
            RenderOptions::default(),
            RenderOptions {
                cap_at: CapAt::Loop,
                frame_latency: NonZeroU32::new(1),
                pipelined: false,
                anatomy: false,
            }
        );
        let mut words = client.to_vec();
        words.extend([
            "--cap-at",
            "first",
            "--frame-latency",
            "1",
            "--pipelined",
            "off",
            "--anatomy",
        ]);
        let all = parse(&words).unwrap();
        assert_eq!(
            all.render,
            RenderOptions {
                cap_at: CapAt::First,
                frame_latency: NonZeroU32::new(1),
                pipelined: false,
                anatomy: true,
            }
        );
        let mut words = client.to_vec();
        words.extend([
            "--cap-at",
            "loop",
            "--frame-latency",
            "1",
            "--pipelined",
            "off",
        ]);
        assert_eq!(parse(&words).unwrap().render, RenderOptions::default());
        let mut words = client.to_vec();
        words.extend([
            "--cap-at",
            "last",
            "--frame-latency",
            "bevy",
            "--pipelined",
            "on",
        ]);
        let today = parse(&words).unwrap().render;
        assert_eq!(
            (today.cap_at, today.frame_latency, today.pipelined),
            (CapAt::Last, None, true)
        );
        let mut words = client.to_vec();
        words.extend(["--cap-at", "off"]);
        assert_eq!(parse(&words).unwrap().render.cap_at, CapAt::Off);
        for frames in ["2", "3"] {
            let mut words = client.to_vec();
            words.extend(["--frame-latency", frames]);
            assert_eq!(
                parse(&words).unwrap().render.frame_latency,
                NonZeroU32::new(frames.parse().unwrap())
            );
        }
        for (flag, value, reason) in [
            (
                "--cap-at",
                "middle",
                "--cap-at middle: not first, last, loop or off",
            ),
            (
                "--frame-latency",
                "0",
                "--frame-latency 0: not bevy or a count in 1..3",
            ),
            (
                "--frame-latency",
                "4",
                "--frame-latency 4: not bevy or a count in 1..3",
            ),
            (
                "--frame-latency",
                "x",
                "--frame-latency x: not bevy or a count in 1..3",
            ),
            ("--pipelined", "yes", "--pipelined yes: not on or off"),
        ] {
            let mut words = client.to_vec();
            words.extend([flag, value]);
            assert_eq!(parse(&words).unwrap_err(), reason);
        }
        for flag in [
            &["--cap-at", "first"][..],
            &["--frame-latency", "1"],
            &["--pipelined", "off"],
            &["--anatomy"],
        ] {
            let mut words = vec!["--server", "--port", "7001"];
            words.extend(flag);
            assert_eq!(
                parse(&words).unwrap_err(),
                format!("{} is a windowed client argument", flag[0])
            );
            let mut words = client.to_vec();
            words.push("--headless");
            words.extend(flag);
            assert_eq!(
                parse(&words).unwrap_err(),
                format!("{} needs the window: drop --headless", flag[0])
            );
            assert_eq!(
                parse(flag).unwrap_err(),
                format!("{} is a windowed client argument", flag[0])
            );
        }
    }

    #[test]
    fn the_coop_limits_parse_and_only_the_server_takes_the_local_one() {
        let server = parse(&[
            "--server",
            "--port",
            "7001",
            "--max-players",
            "8",
            "--max-local-players",
            "1",
        ])
        .unwrap();
        assert_eq!(
            (server.max_players, server.max_local_players),
            (Some(8), Some(1))
        );
        let client = parse(&[
            "--client",
            "--connect",
            "127.0.0.1:7001",
            "--headless",
            "--max-players",
            "3",
        ])
        .unwrap();
        assert_eq!(
            (client.max_players, client.max_local_players),
            (Some(3), None)
        );
    }

    #[test]
    fn the_terrain_flags_parse() {
        let server = parse(&[
            "--server",
            "--port",
            "7001",
            "--terrain-seed",
            "18446744073709551615",
            "--spawn-centre",
            "58.5,-12",
            "--spawn-clearance",
            "3.1",
        ])
        .unwrap();
        assert_eq!(server.terrain_seed, Some(u64::MAX));
        assert_eq!(server.spawn_centre, [58.5, -12.0]);
        assert_eq!(server.spawn_clearance, 3.1);
        assert_eq!(server.provider_delay, None);
        let delayed = parse(&["--server", "--port", "7001", "--provider-delay", "97.5"]).unwrap();
        assert_eq!(delayed.provider_delay, Some(Duration::from_secs_f64(97.5)));
        let plain = parse(&["--server", "--port", "7001"]).unwrap();
        assert_eq!(plain.terrain_seed, None);
        assert_eq!(plain.spawn_centre, [0.0, 0.0]);
        assert_eq!(plain.spawn_clearance, DEFAULT_SPAWN_CLEARANCE);
        assert_eq!(plain.anchor, [0.0; 3]);
        assert_eq!(plain.anchor_range, None);
    }

    #[test]
    fn the_anchor_flags_parse_and_need_the_terrain() {
        let anchored = parse(&[
            "--client",
            "--connect",
            "127.0.0.1:7001",
            "--headless",
            "--terrain-seed",
            "7",
            "--anchor",
            "29952,-3,29952",
            "--anchor-range",
            "250",
        ])
        .unwrap();
        assert_eq!(anchored.anchor, [29952.0, -3.0, 29952.0]);
        assert_eq!(anchored.anchor_range, Some(250.0));
        let terrain = ["--server", "--port", "7001", "--terrain-seed", "7"];
        for (flag, value) in [
            ("--anchor", "1,2"),
            ("--anchor", "1,2,3,4"),
            ("--anchor", "1,nan,3"),
            ("--anchor-range", "0"),
            ("--anchor-range", "-5"),
        ] {
            let mut words = terrain.to_vec();
            words.extend([flag, value]);
            assert!(parse(&words).is_err(), "{flag} {value}");
        }
        for flag in [["--anchor", "64,0,64"], ["--anchor-range", "100"]] {
            let mut words = vec!["--server", "--port", "7001"];
            words.extend(flag);
            assert!(parse(&words).unwrap_err().contains("--terrain-seed"));
        }
    }

    #[test]
    fn the_grid_k_takes_1_to_16_and_needs_the_terrain() {
        let terrain = ["--server", "--port", "7001", "--terrain-seed", "7"];
        assert_eq!(parse(&terrain).unwrap().grid_k, None);
        for k in ["1", "8", "16"] {
            let mut words = terrain.to_vec();
            words.extend(["--grid-k", k]);
            assert_eq!(parse(&words).unwrap().grid_k, Some(k.parse().unwrap()));
        }
        for k in ["0", "17", "-1", "8.5", "sixteen"] {
            let mut words = terrain.to_vec();
            words.extend(["--grid-k", k]);
            assert_eq!(
                parse(&words).unwrap_err(),
                format!("--grid-k {k}: not a count in 1..16")
            );
        }
        let client = parse(&[
            "--client",
            "--connect",
            "127.0.0.1:7001",
            "--headless",
            "--terrain-seed",
            "7",
            "--grid-k",
            "16",
        ])
        .unwrap();
        assert_eq!(client.grid_k, Some(16));
        assert_eq!(
            parse(&["--server", "--port", "7001", "--grid-k", "16"]).unwrap_err(),
            "--grid-k needs --terrain-seed: it is the streamed terrain's slot grid"
        );
    }

    #[test]
    fn the_floor_and_preload_flags_parse() {
        let floor = parse(&[
            "--server",
            "--port",
            "7001",
            "--floor-half-extents",
            "60,0.5,20",
            "--floor-centre",
            "45, -0.5, 0",
        ])
        .unwrap();
        assert_eq!(floor.floor_half_extents, Some([60.0, 0.5, 20.0]));
        assert_eq!(floor.floor_centre, Some([45.0, -0.5, 0.0]));
        assert!(floor.floor_given());
        let centre_only =
            parse(&["--server", "--port", "7001", "--floor-centre", "1,2,3"]).unwrap();
        assert_eq!(
            (centre_only.floor_half_extents, centre_only.floor_centre),
            (None, Some([1.0, 2.0, 3.0]))
        );
        assert!(centre_only.floor_given());
        let plain = parse(&["--server", "--port", "7001"]).unwrap();
        assert_eq!((plain.floor_half_extents, plain.floor_centre), (None, None));
        assert!(!plain.floor_given());
        assert!(plain.preload_targets.is_empty());

        let mut words = vec![
            "--client",
            "--connect",
            "127.0.0.1:7001",
            "--headless",
            "--terrain-seed",
            "7",
        ];
        let targets = [
            "32,32", "32,96", "160,32", "160,96", "232,64", "-1.5,2", "0,0",
        ];
        for target in targets {
            words.extend(["--preload-target", target]);
        }
        let preload = parse(&words).unwrap();
        assert_eq!(
            preload.preload_targets,
            vec![
                [32.0, 32.0],
                [32.0, 96.0],
                [160.0, 32.0],
                [160.0, 96.0],
                [232.0, 64.0],
                [-1.5, 2.0],
                [0.0, 0.0]
            ]
        );
        assert_eq!(preload.preload_targets.len(), MAX_PRELOAD_TARGETS);
        words.extend(["--preload-target", "1,1"]);
        assert!(parse(&words).unwrap_err().contains("at most 7"));
    }

    #[test]
    fn each_floor_and_preload_refusal_is_its_own() {
        for (words, reason) in [
            (&["--floor-half-extents", "1,inf,1"][..], "finite positive"),
            (&["--floor-half-extents", "1,NaN,1"], "finite positive"),
            (&["--floor-half-extents", "1e39,1,1"], "finite positive"),
            (&["--floor-half-extents", "0,1,1"], "finite positive"),
            (&["--floor-half-extents", "1,-0.5,1"], "finite positive"),
            (&["--floor-half-extents", "1,1"], "finite positive"),
            (&["--floor-half-extents", "1,1,1,1"], "finite positive"),
            (&["--floor-half-extents"], "needs a value"),
            (&["--floor-centre", "0,-inf,0"], "three finite numbers"),
            (&["--floor-centre", "0,x,0"], "three finite numbers"),
            (&["--floor-centre"], "needs a value"),
            (
                &["--terrain-seed", "7", "--floor-half-extents", "60,0.5,20"],
                "--terrain-seed streams terrain instead",
            ),
            (
                &["--floor-centre", "45,-0.5,0", "--terrain-seed", "7"],
                "--terrain-seed streams terrain instead",
            ),
            (&["--preload-target", "32,32"], "needs --terrain-seed"),
            (
                &["--terrain-seed", "7", "--preload-target", "32,nan"],
                "two finite numbers",
            ),
            (
                &["--terrain-seed", "7", "--preload-target", "32"],
                "two finite numbers",
            ),
            (
                &["--terrain-seed", "7", "--preload-target"],
                "needs a value",
            ),
        ] {
            let mut line = vec!["--server", "--port", "1"];
            line.extend(words);
            let error = parse(&line).expect_err(&format!("{words:?} was accepted"));
            assert!(error.contains(reason), "{words:?}: {error}");
        }
    }

    #[test]
    fn every_malformed_command_line_is_refused() {
        for words in [
            &["--server", "--port", "1", "--terrain-seed", "-1"][..],
            &["--server", "--port", "1", "--spawn-centre", "1"],
            &["--server", "--port", "1", "--spawn-centre", "1,inf"],
            &["--server", "--port", "1", "--spawn-clearance", "0"],
            &["--server", "--port", "1", "--provider-delay", "-1"],
            &["--server"][..],
            &["--server", "--port", "0"],
            &["--server", "--port", "70000"],
            &["--server", "--client", "--port", "1"],
            &["--client", "--headless"],
            &[
                "--client",
                "--headless",
                "--connect",
                "127.0.0.1:1",
                "--screenshot-at",
                "5",
            ],
            &["--server", "--port", "1", "--screenshot-at", "5"],
            &["--server", "--port", "1", "--devices"],
            &[
                "--client",
                "--connect",
                "127.0.0.1:1",
                "--screenshot-at",
                "-1",
            ],
            &["--client", "--connect", "127.0.0.1:1", "--screenshot-at"],
            &["--client", "--headless", "--connect", "localhost:1"],
            &[
                "--client",
                "--headless",
                "--connect",
                "127.0.0.1:1",
                "--port",
                "2",
            ],
            &["--server", "--port", "1", "--connect", "127.0.0.1:2"],
            &["--port", "1"],
            &["--server", "--port", "1", "--seed", "5a"],
            &["--server", "--port", "1", "--seed", &"zz".repeat(32)],
            &["--server", "--port", "1", "--tag", "../x"],
            &["--server", "--port", "1", "--role", ".."],
            &["--server", "--port", "1", "--ready-timeout", "-1"],
            &["--server", "--port"],
            &["--server", "--port", "1", "--max-players", "0"],
            &["--server", "--port", "1", "--max-players", "9"],
            &["--server", "--port", "1", "--max-local-players", "0"],
            &["--server", "--port", "1", "--max-local-players", "5"],
            &["--server", "--port", "1", "--max-local-players", "x"],
            &[
                "--client",
                "--headless",
                "--connect",
                "127.0.0.1:1",
                "--max-local-players",
                "2",
            ],
            &["--frobnicate"],
        ] {
            assert!(parse(words).is_err(), "{words:?} was accepted");
        }
    }
}
