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
    for code in [19, 99, -1] {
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

#[test]
fn the_humanoid_model_is_one_static_triangle_mesh() {
    let model = og_brawler::humanoid_model().unwrap();
    let vertices = model.positions.len();
    assert!(vertices > 0);
    assert_eq!(model.normals.len(), vertices);
    assert_eq!(model.uvs.len(), vertices);
    assert_eq!(model.tangents.len(), vertices);
    assert!(!model.indices.is_empty());
    assert_eq!(model.indices.len() % 3, 0);
    assert!(
        model
            .indices
            .iter()
            .all(|&index| (index as usize) < vertices)
    );
    assert!(model.root_to_model_offset[1] < 0.0);
    let again = og_brawler::humanoid_model().unwrap();
    assert!(std::ptr::eq(model.positions, again.positions));
    assert!(std::ptr::eq(model.indices, again.indices));
}

#[test]
fn the_palette_holds_the_ten_tints_and_the_visualization_colours() {
    let palette = og_brawler::palette().unwrap();
    assert_eq!(palette.tints.len(), sys::OGB_PALETTE_TINT_COUNT as usize);
    assert_eq!(
        palette.viz_colors.len(),
        sys::OGB_PALETTE_VIZ_COLOR_COUNT as usize
    );
    assert!(palette.tints.iter().all(|tint| tint[3] == 1.0));
    assert!(palette.viz_colors.iter().all(|color| color[3] == 255));
}

#[test]
fn the_camera_settings_default_to_unreals_iso_rotation_and_spring_arm() {
    let settings = og_brawler::CameraSettings::default();
    assert_eq!(settings.iso_pitch_deg, -60.0);
    assert_eq!(settings.iso_yaw_deg, 0.0);
    assert_eq!(settings.probe_radius_metres, 0.12);
    assert!(settings.collision_test);
    assert_eq!(settings.fov_axis, sys::OGB_FOV_AXIS_SHORTER);
    assert_eq!(settings.boom_length_at_target_pitch_cm, 2500.0);
}

#[test]
fn the_authority_presents_nothing_and_refuses_the_camera() {
    let config = PeerConfig::authority()
        .unwrap()
        .bind(SocketAddrV4::new(Ipv4Addr::LOCALHOST, 0));
    let mut peer = og_brawler::Peer::create(&config).unwrap();
    let mut frames = vec![og_brawler::PoseFrame::default()];
    peer.present_into(&mut frames).unwrap();
    assert!(frames.is_empty());
    let list = peer.draw_list().unwrap();
    assert!(list.is_empty());
    assert_eq!(
        (list.frame, list.brawler_count, list.overflow_total),
        (0, 0, 0)
    );
    assert_eq!(
        peer.set_camera_settings(&og_brawler::CameraSettings::default()),
        Err(Error::WrongRole)
    );
    assert_eq!(peer.camera(0, 16.0 / 9.0).err(), Some(Error::WrongRole));
    assert_eq!(peer.camera(0, 0.0).err(), Some(Error::InvalidArgument));
    assert_eq!(peer.role(), Role::Authority);
}

#[test]
fn the_controls_reach_the_abi_and_the_authority_refuses_them() {
    let config = PeerConfig::authority()
        .unwrap()
        .bind(SocketAddrV4::new(Ipv4Addr::LOCALHOST, 0));
    let mut peer = og_brawler::Peer::create(&config).unwrap();
    let controls = og_brawler::Controls {
        bound: true,
        scheme: Some(og_brawler::MovementScheme::MoveRelativeAim),
        ..og_brawler::Controls::default()
    };
    assert_eq!(peer.set_controls(0, &controls), Err(Error::WrongRole));
    let malformed = og_brawler::Controls {
        look: [f32::NAN, 0.0],
        ..controls
    };
    assert_eq!(
        peer.set_controls(0, &malformed),
        Err(Error::InvalidArgument)
    );
    assert_eq!(peer.set_controls(4, &controls), Err(Error::InvalidArgument));
}
