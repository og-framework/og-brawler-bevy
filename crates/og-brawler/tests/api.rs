// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCrates-rationale.md

use std::collections::HashSet;
use std::net::{Ipv4Addr, SocketAddrV4};

use og_brawler::{Error, PeerConfig, Role};
use og_brawler_sys as sys;

fn header_statuses() -> Vec<(String, i32)> {
    let path = concat!(env!("CARGO_MANIFEST_DIR"), "/../../include/og_brawler.h");
    let text = std::fs::read_to_string(path).expect("include/og_brawler.h");
    let mut statuses = Vec::new();
    let mut inside = false;
    for line in text.lines() {
        if line.starts_with("typedef int32_t ogb_status;") {
            inside = true;
            continue;
        }
        if !inside {
            continue;
        }
        if line.trim().is_empty() {
            if statuses.is_empty() {
                continue;
            }
            break;
        }
        let fields: Vec<&str> = line.split_whitespace().collect();
        assert!(
            fields.len() == 3 && fields[0] == "#define" && fields[1].starts_with("OGB_"),
            "unexpected line in the status block: {line}"
        );
        statuses.push((
            fields[1].to_string(),
            fields[2].parse().expect("a decimal status"),
        ));
    }
    statuses
}

#[test]
fn every_status_in_the_header_maps_to_the_error_that_names_it() {
    let statuses = header_statuses();
    assert_eq!(statuses.first(), Some(&("OGB_OK".to_string(), 0)));
    assert_eq!(statuses.len(), Error::NAMED.len() + 1);
    for (name, code) in &statuses {
        if *code == sys::OGB_OK as i32 {
            assert_eq!(Error::from_status(*code), None);
            continue;
        }
        let error = Error::from_status(*code).expect("a non-OK status is an error");
        assert!(
            !matches!(error, Error::Unknown(_)),
            "{name} ({code}) has no named error"
        );
        assert_eq!(error.name(), name);
        assert_eq!(error.status(), Some(*code));
    }
}

#[test]
fn every_named_error_is_a_status_of_the_header() {
    let statuses: HashSet<(String, i32)> = header_statuses().into_iter().collect();
    let mut codes = HashSet::new();
    for error in Error::NAMED {
        let code = error.status().expect("a named error has a status");
        assert!(
            statuses.contains(&(error.name().to_string(), code)),
            "{error:?}"
        );
        assert!(codes.insert(code), "{error:?} repeats status {code}");
        assert_eq!(Error::from_status(code), Some(error));
    }
}

#[test]
fn an_unknown_status_keeps_its_code() {
    for code in [16, 99, -1] {
        assert_eq!(Error::from_status(code), Some(Error::Unknown(code)));
        assert_eq!(Error::Unknown(code).status(), Some(code));
    }
    assert_eq!(Error::AbiMismatch { linked: 1 }.status(), None);
    assert_eq!(Error::WrongRole.to_string(), "OGB_WRONG_ROLE (8)");
}

#[test]
fn the_config_builders_reach_the_world_identity() {
    let base = PeerConfig::authority().unwrap();
    assert_eq!(base.role(), Role::Authority);
    let identity = base.identity().unwrap();
    assert_eq!(base.bind_port(0).identity().unwrap(), identity);
    assert_ne!(
        base.build_identity_seed([7; 32]).identity().unwrap(),
        identity
    );
    assert_ne!(
        base.floor([0.0, -0.5, 0.0], [20.0, 0.5, 20.0])
            .identity()
            .unwrap(),
        identity
    );
    assert_ne!(
        base.spawn_points(&[[1.0, 1.2, 1.0]]).identity().unwrap(),
        identity
    );
    assert_ne!(base.kill_plane(Some(-3.0)).identity().unwrap(), identity);
    assert_eq!(base.kill_plane(None).identity().unwrap(), identity);
    assert_eq!(
        base.spawn_points(&[[0.0; 3]; 9]).identity(),
        Err(Error::InvalidArgument)
    );

    let server = SocketAddrV4::new(Ipv4Addr::LOCALHOST, 7788);
    let client = PeerConfig::client(server).unwrap();
    assert_eq!(client.role(), Role::Client);
    assert_eq!(client.server_address(), server);
    assert_eq!(client.identity().unwrap(), identity);
}

#[test]
fn the_coop_limits_reach_the_config_stay_out_of_the_identity_and_are_checked_at_create() {
    let base = PeerConfig::authority().unwrap();
    assert_eq!(base.as_raw().max_players, 8);
    assert_eq!(base.as_raw().max_local_players_per_connection, 4);
    let limited = base.max_players(3).max_local_players_per_connection(1);
    assert_eq!(limited.as_raw().max_players, 3);
    assert_eq!(limited.as_raw().max_local_players_per_connection, 1);
    assert_eq!(limited.identity().unwrap(), base.identity().unwrap());
    assert!(og_brawler::Peer::create(&limited).is_ok());
    for refused in [base.max_players(0), base.max_players(9)] {
        assert_eq!(
            og_brawler::Peer::create(&refused).err(),
            Some(Error::InvalidArgument)
        );
    }
    for refused in [
        base.max_local_players_per_connection(0),
        base.max_local_players_per_connection(5),
    ] {
        assert_eq!(
            og_brawler::Peer::create(&refused).err(),
            Some(Error::InvalidArgument)
        );
    }
}

#[test]
fn the_local_coop_key_names_are_og_brawlers() {
    let names = og_brawler::Peer::local_coop_key_names().unwrap();
    assert_eq!(names.add, "Tab");
    assert_eq!(names.remove, "End");
}
