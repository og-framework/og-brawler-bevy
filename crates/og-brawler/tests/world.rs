// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCrates-rationale.md

use std::net::{Ipv4Addr, SocketAddrV4};
use std::time::Duration;

use og_brawler::{Error, Peer, PeerConfig, WorldChunk, WorldConfig, chunk_hash};
use og_terrain::{
    Chunk, ChunkCoord, FlatTerrain, HeightSamples, MatchArea, RequestError, SampleRect,
    SeededTerrain, TerrainLayout, TerrainProvider, TiledTerrain, WorldManifest,
};

fn world_of(seed: u64) -> (SeededTerrain, WorldConfig) {
    let terrain = SeededTerrain::new(seed).unwrap();
    let golden = terrain.chunk(ChunkCoord::ORIGIN).content_hash();
    let manifest = WorldManifest::new(&terrain, [0.0; 3], golden);
    let world = WorldConfig::from_manifest(&manifest).unwrap();
    (terrain, world)
}

fn authority(world: WorldConfig, terrain: &dyn TerrainProvider) -> PeerConfig {
    PeerConfig::authority()
        .unwrap()
        .bind(SocketAddrV4::new(Ipv4Addr::LOCALHOST, 0))
        .world(Some(world))
        .spawn_points_on(terrain, &[[20.0, 20.0]], 3.0)
        .unwrap()
}

#[test]
fn the_world_identity_follows_the_terrain_seed() {
    let (terrain7, world7) = world_of(7);
    let (_, world8) = world_of(8);
    assert_ne!(world7.identity().unwrap(), world8.identity().unwrap());
    assert_eq!(
        world7.identity().unwrap(),
        world_of(7).1.identity().unwrap()
    );
    let with7 = authority(world7, &terrain7);
    let with8 = with7.world(Some(world8));
    let without = with7.world(None);
    assert_ne!(with7.identity().unwrap(), with8.identity().unwrap());
    assert_ne!(with7.identity().unwrap(), without.identity().unwrap());
    assert_eq!(
        world7.client_lead_ticks(1).identity().unwrap(),
        world7.identity().unwrap()
    );
    assert_ne!(
        world7.kill_plane_margin(9.0).identity().unwrap(),
        world7.identity().unwrap()
    );
}

#[test]
fn the_c_side_hashes_a_chunk_as_og_terrain_does() {
    let terrain = SeededTerrain::new(1).unwrap();
    let chunk = terrain.chunk(ChunkCoord::new(1, -1));
    assert_eq!(chunk_hash(&chunk).unwrap(), chunk.content_hash());

    let mut holed = chunk.clone();
    holed.holes = vec![false; chunk.sample_count()];
    assert_eq!(chunk_hash(&holed).unwrap(), chunk.content_hash());
    holed.holes[2112] = true;
    assert_ne!(holed.content_hash(), chunk.content_hash());
    assert_eq!(chunk_hash(&holed).unwrap(), holed.content_hash());

    let raw: Vec<u16> = (0..65 * 65)
        .map(|index| (index * 37 % 65536) as u16)
        .collect();
    let u16 = Chunk::new(
        ChunkCoord::new(-2, 5),
        64,
        1.0,
        HeightSamples::U16 {
            scale: 0.01,
            offset: -300.0,
            raw,
        },
        Vec::new(),
    )
    .unwrap();
    assert_eq!(chunk_hash(&u16).unwrap(), u16.content_hash());
    assert_ne!(chunk_hash(&u16.to_f32()).unwrap(), u16.content_hash());
    assert_eq!(
        chunk_hash(&u16.to_f32()).unwrap(),
        u16.to_f32().content_hash()
    );
}

#[test]
fn spawn_points_stand_their_clearance_above_the_surface() {
    let flat = FlatTerrain::new(2.5).unwrap();
    let config = PeerConfig::authority()
        .unwrap()
        .spawn_points_on(&flat, &[[1.0, 2.0], [-3.0, 4.0]], 1.25)
        .unwrap();
    let raw = config.as_raw();
    assert_eq!(raw.spawn_point_count, 2);
    assert_eq!(raw.spawn_points[0], [1.0, 3.75, 2.0]);
    assert_eq!(raw.spawn_points[1], [-3.0, 3.75, 4.0]);

    struct Nowhere(TerrainLayout);
    impl TerrainProvider for Nowhere {
        fn layout(&self) -> &TerrainLayout {
            &self.0
        }
        fn generator_version(&self) -> u32 {
            1
        }
        fn generator_params_hash(&self) -> u64 {
            0
        }
        fn request(&mut self, rect: SampleRect) -> Result<(), RequestError> {
            Err(RequestError::NotAChunkRect(rect))
        }
        fn poll(&mut self) -> Option<Chunk> {
            None
        }
        fn height_at(&self, _x: f64, _z: f64) -> Option<f32> {
            None
        }
    }
    let nowhere = Nowhere(*flat.layout());
    assert_eq!(
        PeerConfig::authority()
            .unwrap()
            .spawn_points_on(&nowhere, &[[0.0, 0.0]], 1.0)
            .err(),
        Some(Error::InvalidArgument)
    );
}

#[test]
fn a_world_peer_starts_once_its_targets_chunks_are_offered() {
    let (terrain, world) = world_of(7);
    let mut peer = Peer::create(&authority(world, &terrain)).unwrap();
    peer.open().unwrap();
    let mut wanted: Vec<WorldChunk> = Vec::new();
    peer.world_wanted_into(&mut wanted).unwrap();
    assert!(!wanted.is_empty());
    for chunk in &wanted {
        assert_eq!(
            terrain.layout().chunk_of_rect(chunk.rect),
            Some(chunk.coord)
        );
    }
    assert_eq!(peer.start_session(), Err(Error::NotReady));
    let far = terrain.chunk(ChunkCoord::new(40, 40));
    assert_eq!(peer.offer_chunk(&far), Err(Error::NotWanted));
    for chunk in &wanted {
        let offered = terrain.chunk(chunk.coord);
        assert_eq!(peer.offer_chunk(&offered), Ok(()));
        assert_eq!(peer.offer_chunk(&offered), Err(Error::NotWanted));
    }
    peer.start_session().unwrap();
    peer.frame(Duration::from_millis(10)).unwrap();
    let counters = peer.counters().unwrap();
    assert_eq!(counters.chunks_added as usize, wanted.len());
    assert_eq!(counters.chunks_loaded as usize, wanted.len());
    assert_eq!(counters.chunks_late, 0);
    assert_eq!(counters.offers_refused, 0);
    let mut released = Vec::new();
    peer.world_released_into(&mut released).unwrap();
    assert!(released.is_empty());
    peer.world_wanted_into(&mut wanted).unwrap();
    assert!(wanted.is_empty());
}

#[test]
fn a_chunk_whose_holes_or_samples_miscount_is_refused_before_the_ffi_call() {
    let (terrain, world) = world_of(7);
    let mut peer = Peer::create(&authority(world, &terrain)).unwrap();
    let mut wanted = Vec::new();
    peer.world_wanted_into(&mut wanted).unwrap();
    let mut short_holes = terrain.chunk(wanted[0].coord);
    short_holes.holes = vec![true];
    assert_eq!(chunk_hash(&short_holes), Err(Error::InvalidArgument));
    assert_eq!(peer.offer_chunk(&short_holes), Err(Error::InvalidArgument));
    let mut short_samples = terrain.chunk(wanted[0].coord);
    if let HeightSamples::F32(heights) = &mut short_samples.samples {
        heights.truncate(4);
    }
    assert_eq!(chunk_hash(&short_samples), Err(Error::InvalidArgument));
    assert_eq!(
        peer.offer_chunk(&short_samples),
        Err(Error::InvalidArgument)
    );
    let whole = terrain.chunk(wanted[0].coord);
    assert_eq!(peer.offer_chunk(&whole), Ok(()));
    assert_eq!(peer.counters().unwrap().offers_refused, 0);
}

const TEST_ANCHOR: [f64; 3] = [29952.0, 0.0, 29952.0];

fn anchored_manifest(anchor: [f64; 3]) -> (SeededTerrain, WorldManifest) {
    let terrain = SeededTerrain::new(7).unwrap();
    let golden = terrain.chunk(ChunkCoord::ORIGIN).content_hash();
    let manifest = WorldManifest::new(&terrain, anchor, golden);
    (terrain, manifest)
}

#[test]
fn an_anchor_off_the_chunk_grid_or_too_high_above_the_terrain_is_refused_with_its_code() {
    let (_, at_test_anchor) = anchored_manifest(TEST_ANCHOR);
    assert!(WorldConfig::from_manifest(&at_test_anchor).is_ok());
    for anchor in [
        [29952.0 + 32.0, 0.0, 29952.0],
        [29952.0, 0.0, 29952.0 - 1.0],
        [29952.0, 0.5, 29952.0],
        [f64::NAN, 0.0, 0.0],
    ] {
        let (_, manifest) = anchored_manifest(anchor);
        assert_eq!(
            WorldConfig::from_manifest(&manifest).err(),
            Some(Error::BadAnchor),
            "{anchor:?}"
        );
    }
    let (terrain, _) = anchored_manifest(TEST_ANCHOR);
    let min_height = f64::from(terrain.layout().min_height);
    let deepest = (min_height + 500.0).floor();
    let (_, park_edge) = anchored_manifest([29952.0, deepest, 29952.0]);
    assert!(WorldConfig::from_manifest(&park_edge).is_ok());
    let (_, too_deep) = anchored_manifest([29952.0, deepest + 1.0, 29952.0]);
    assert_eq!(
        WorldConfig::from_manifest(&too_deep).err(),
        Some(Error::WorldTooDeep)
    );
}

#[test]
fn spawn_points_or_a_match_area_beyond_the_anchor_range_are_refused() {
    let (terrain, mut at_origin) = anchored_manifest(TEST_ANCHOR);
    at_origin.spawn_points = vec![[20.0, 3.0, 20.0]];
    assert_eq!(
        WorldConfig::from_manifest(&at_origin).err(),
        Some(Error::BeyondAnchorRange)
    );

    let (_, mut area) = anchored_manifest(TEST_ANCHOR);
    area.match_area = Some(MatchArea {
        centre: [29952.0 + 3900.0, 0.0, 29952.0],
        radius: 50.0,
    });
    let world = WorldConfig::from_manifest(&area).unwrap();
    assert_eq!(world.reach_metres(), 3950.0);
    assert_eq!(world.anchor(), TEST_ANCHOR);
    assert_eq!(
        world.anchor_range_metres(3000.0).identity().err(),
        Some(Error::BeyondAnchorRange)
    );
    assert!(world.anchor_range_metres(0.0).identity().is_ok());
    area.match_area = Some(MatchArea {
        centre: [29952.0 + 3900.0, 0.0, 29952.0],
        radius: 200.0,
    });
    assert_eq!(
        WorldConfig::from_manifest(&area).err(),
        Some(Error::BeyondAnchorRange)
    );

    let narrow = world.anchor_range_metres(3000.0);
    let config = PeerConfig::authority()
        .unwrap()
        .bind(SocketAddrV4::new(Ipv4Addr::LOCALHOST, 0))
        .world(Some(narrow))
        .spawn_points_on(&terrain, &[[29972.0, 29972.0]], 3.0)
        .unwrap();
    assert_eq!(config.identity().err(), Some(Error::BeyondAnchorRange));
    assert_eq!(Peer::create(&config).err(), Some(Error::BeyondAnchorRange));

    let config_at_origin = authority(world, &terrain);
    assert_eq!(
        config_at_origin.identity().err(),
        Some(Error::BeyondAnchorRange)
    );
    assert_eq!(
        Peer::create(&config_at_origin).err(),
        Some(Error::BeyondAnchorRange)
    );
}

#[test]
fn a_peer_at_the_test_anchor_reports_it_and_counts_no_crossing() {
    let (terrain, manifest) = anchored_manifest(TEST_ANCHOR);
    let world = WorldConfig::from_manifest(&manifest).unwrap();
    let config = PeerConfig::authority()
        .unwrap()
        .bind(SocketAddrV4::new(Ipv4Addr::LOCALHOST, 0))
        .world(Some(world))
        .spawn_points_on(&terrain, &[[29972.0, 29972.0]], 3.0)
        .unwrap();
    let peer = Peer::create(&config).unwrap();
    assert_eq!(peer.anchor().unwrap(), TEST_ANCHOR);
    assert_eq!(peer.counters().unwrap().anchor_range_crossings, 0);
}

#[test]
fn a_tiled_period_that_divides_468_repeats_the_origin_chunks_at_the_test_anchor() {
    const ANCHOR_CHUNKS: i32 = 468;
    assert_eq!(f64::from(ANCHOR_CHUNKS) * 64.0, TEST_ANCHOR[0]);
    let repeats = |period: u32| {
        let tiled = TiledTerrain::new(7, period).unwrap();
        (-2..=2).all(|dx| {
            (-2..=2).all(|dz| {
                tiled
                    .chunk(ChunkCoord::new(ANCHOR_CHUNKS + dx, ANCHOR_CHUNKS + dz))
                    .samples
                    == tiled.chunk(ChunkCoord::new(dx, dz)).samples
            })
        })
    };
    assert!(repeats(3));
    assert!(!repeats(5));
}
