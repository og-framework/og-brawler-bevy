// SPDX-License-Identifier: BUSL-1.1
// docs/Standin-rationale.md

use std::net::{Ipv4Addr, SocketAddrV4};
use std::path::PathBuf;
use std::time::Duration;

pub const USAGE: &str = "usage:
  standin --server --port <P> [--bind <A>] [--tag <T>] [--role <R>] [--script <F>] [--epoch-file <F>] [--seed <HEX64>]
          [--max-players <1..8>] [--max-local-players <1..4>]
  standin --client --connect <A:P> --headless [--bind <A>] [--tag <T>] [--role <R>] [--script <F>] [--epoch-file <F>]
          [--seed <HEX64>] [--ready-timeout <S>] [--max-players <1..8>]
  standin            (prints the ABI version and the backend token)";

/// `--max-players`' range: og-brawler's `hardPlayerCeiling`, the ABI's `max_players` range.
pub const MAX_PLAYERS: u32 = 8;
/// `--max-local-players`' range: og-brawler's `maxLocalPlayersPerClient`.
pub const MAX_LOCAL_PLAYERS: u32 = 4;

pub const DEFAULT_SEED: [u8; 32] = [0x5A; 32];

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
}

impl Args {
    pub fn parse(mut words: impl Iterator<Item = String>) -> Result<Args, String> {
        let mut server = false;
        let mut client = false;
        let mut headless = false;
        let mut port = None;
        let mut connect = None;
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
        };
        while let Some(word) = words.next() {
            let mut value = || words.next().ok_or_else(|| format!("{word} needs a value"));
            match word.as_str() {
                "--server" => server = true,
                "--client" => client = true,
                "--headless" => headless = true,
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
                other => return Err(format!("unknown argument {other}")),
            }
        }
        args.mode = match (server, client) {
            (false, false) => {
                if port.is_some() || connect.is_some() {
                    return Err("--port and --connect need --server or --client".to_owned());
                }
                Mode::Info
            }
            (true, true) => return Err("--server and --client exclude each other".to_owned()),
            (true, false) => {
                if connect.is_some() {
                    return Err("--connect is a client argument".to_owned());
                }
                Mode::Server {
                    port: port.ok_or("--server needs --port")?,
                }
            }
            (false, true) => {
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
                if !headless {
                    return Err(
                        "--client needs --headless: the windowed client is not built yet"
                            .to_owned(),
                    );
                }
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
    fn every_malformed_command_line_is_refused() {
        for words in [
            &["--server"][..],
            &["--server", "--port", "0"],
            &["--server", "--port", "70000"],
            &["--server", "--client", "--port", "1"],
            &["--client", "--connect", "127.0.0.1:7001"],
            &["--client", "--headless"],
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
