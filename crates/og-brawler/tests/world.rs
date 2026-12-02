// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCrates-rationale.md

use std::net::{Ipv4Addr, SocketAddrV4};
use std::time::Duration;

use og_brawler::{Error, Peer, PeerConfig, WorldChunk, WorldConfig, chunk_hash};
use og_terrain::{
    Chunk, ChunkCoord, FlatTerrain, HeightSamples, RequestError, SampleRect, SeededTerrain,
    TerrainLayout, TerrainProvider, WorldManifest,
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
