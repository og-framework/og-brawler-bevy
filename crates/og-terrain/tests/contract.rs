// SPDX-License-Identifier: MPL-2.0
// docs/TerrainProviderContract.md

use og_terrain::{
    Chunk, ChunkCoord, ChunkError, Diagonal, FlatTerrain, HeightEncoding, HeightSamples,
    ManifestError, MatchArea, Production, RequestError, SampleRect, SeededTerrain,
    TRIANGULATION_DIAGONAL, TerrainLayout, TerrainProvider, Tile, WorldManifest, fnv1a64,
};

fn f32_bits(chunk: &Chunk) -> Vec<u32> {
    match &chunk.samples {
        HeightSamples::F32(heights) => heights.iter().map(|h| h.to_bits()).collect(),
        HeightSamples::U16 { .. } => panic!("expected F32 samples"),
    }
}

fn pseudo_random(state: &mut u64) -> u64 {
    *state = state
        .wrapping_mul(6_364_136_223_846_793_005)
        .wrapping_add(1_442_695_040_888_963_407);
    *state >> 17
}

#[test]
fn fnv1a64_matches_the_published_vectors() {
    assert_eq!(fnv1a64(b""), 0xcbf2_9ce4_8422_2325);
    assert_eq!(fnv1a64(b"a"), 0xaf63_dc4c_8601_ec8c);
    assert_eq!(fnv1a64(b"foobar"), 0x8594_4171_f739_67e8);
}

#[test]
fn content_hash_follows_the_design_byte_layout() {
    let heights = [0.0f32, 1.5, -2.25, 3.0];
    let chunk = Chunk::new(
        ChunkCoord::new(-3, 7),
        1,
        1.0,
        HeightSamples::F32(heights.to_vec()),
        Vec::new(),
    )
    .unwrap();
    let magic: [u8; 4] = *b"OGTC";
    let version: [u8; 4] = [0x01, 0x00, 0x00, 0x00];
    let cells: [u8; 4] = [0x01, 0x00, 0x00, 0x00];
    let spacing_bits: [u8; 4] = [0x00, 0x00, 0x80, 0x3f];
    let cx: [u8; 4] = [0xfd, 0xff, 0xff, 0xff];
    let cz: [u8; 4] = [0x07, 0x00, 0x00, 0x00];
    let samples: [[u8; 4]; 4] = [
        [0x00, 0x00, 0x00, 0x00],
        [0x00, 0x00, 0xc0, 0x3f],
        [0x00, 0x00, 0x10, 0xc0],
        [0x00, 0x00, 0x40, 0x40],
    ];
    let expected = [
        [magic, version, cells, spacing_bits, cx, cz].concat(),
        samples.concat(),
    ]
    .concat();
    assert_eq!(expected.len(), 40);
    assert_eq!(chunk.content_hash(), fnv1a64(&expected));
    assert_eq!(chunk.content_hash(), 0xabd8_bb9f_59bd_2d33);
}

#[test]
fn flipping_one_samples_lowest_bit_changes_the_hash() {
    let terrain = SeededTerrain::new(1).unwrap();
    let chunk = terrain.chunk(ChunkCoord::new(1, -1));
    let before = chunk.content_hash();
    for index in [0usize, 2112, 4224] {
        let mut flipped = chunk.clone();
        if let HeightSamples::F32(heights) = &mut flipped.samples {
            heights[index] = f32::from_bits(heights[index].to_bits() ^ 1);
        }
        assert_ne!(flipped.content_hash(), before, "sample {index}");
    }
}

#[test]
fn one_hole_changes_the_hash_and_removes_exactly_its_triangles() {
    let terrain = FlatTerrain::new(2.0).unwrap();
    let plain = terrain.chunk(ChunkCoord::ORIGIN);
    assert!(!plain.has_holes());

    let mut all_false = plain.clone();
    all_false.holes = vec![false; plain.sample_count()];
    assert_eq!(all_false.content_hash(), plain.content_hash());

    let mut holed = all_false.clone();
    let hole = holed.index(10, 10);
    holed.holes[hole] = true;
    assert!(holed.validate().is_ok());
    assert!(holed.is_hole(10, 10));
    assert_ne!(holed.content_hash(), plain.content_hash());

    assert_eq!(holed.surface_height(9.25, 9.75), None);
    assert_eq!(holed.surface_height(9.75, 9.25), None);
    assert_eq!(holed.surface_height(10.25, 10.75), None);
    assert_eq!(holed.surface_height(10.75, 10.25), None);
    assert_eq!(holed.surface_height(9.25, 10.75), Some(2.0));
    assert_eq!(holed.surface_height(9.75, 10.25), None);
    assert_eq!(holed.surface_height(10.25, 9.75), None);
    assert_eq!(holed.surface_height(10.75, 9.25), Some(2.0));
    assert_eq!(holed.surface_height(30.5, 30.5), Some(2.0));
}

#[test]
fn hole_mask_of_the_wrong_length_is_refused() {
    let result = Chunk::new(
        ChunkCoord::ORIGIN,
        2,
        1.0,
        HeightSamples::F32(vec![0.0; 9]),
        vec![false; 8],
    );
    assert_eq!(
        result,
        Err(ChunkError::HoleCount {
            expected: 9,
            actual: 8
        })
    );
}

#[test]
fn u16_tile_hashes_equal_its_f32_conversion_only_after_conversion() {
    let cells = 64u32;
    let side = cells as usize + 1;
    let mut state = 11u64;
    let raw: Vec<u16> = (0..side * side)
        .map(|_| pseudo_random(&mut state) as u16)
        .collect();
    let (scale, offset) = (1.0 / 128.0, -256.0);
    let u16_chunk = Chunk::new(
        ChunkCoord::new(2, -5),
        cells,
        1.0,
        HeightSamples::U16 {
            scale,
            offset,
            raw: raw.clone(),
        },
        Vec::new(),
    )
    .unwrap();
    let f32_chunk = Chunk::new(
        ChunkCoord::new(2, -5),
        cells,
        1.0,
        HeightSamples::F32(raw.iter().map(|&u| f32::from(u) / 128.0 - 256.0).collect()),
        Vec::new(),
    )
    .unwrap();
    assert_eq!(
        u16_chunk.samples.encoding(),
        HeightEncoding::U16 { scale, offset }
    );
    assert_ne!(u16_chunk.content_hash(), f32_chunk.content_hash());
    let converted = u16_chunk.to_f32();
    assert_eq!(f32_bits(&converted), f32_bits(&f32_chunk));
    assert_eq!(converted.content_hash(), f32_chunk.content_hash());
}

#[test]
fn a_257_sample_source_recut_into_og_chunks_is_bit_identical_to_its_rows() {
    let layout = TerrainLayout::standin(-100.0, 100.0, Production::Data);
    let source_side = 257u32;
    let mut state = 5u64;
    let heights: Vec<f32> = (0..source_side * source_side)
        .map(|_| (pseudo_random(&mut state) % 200_000) as f32 * 0.001 - 100.0)
        .collect();
    let source = Tile::new(
        SampleRect::new(0, 0, source_side, source_side),
        HeightSamples::F32(heights.clone()),
        Vec::new(),
    )
    .unwrap();
    let side = layout.samples_per_side() as usize;
    let mut chunks = 0;
    for cz in 0..4 {
        for cx in 0..4 {
            let chunk = Chunk::cut_from(&layout, ChunkCoord::new(cx, cz), &source).unwrap();
            let bits = f32_bits(&chunk);
            for j in 0..side {
                let row = cz as usize * 64 + j;
                let first = row * source_side as usize + cx as usize * 64;
                let source_row: Vec<u32> = heights[first..first + side]
                    .iter()
                    .map(|h| h.to_bits())
                    .collect();
                assert_eq!(
                    bits[j * side..(j + 1) * side],
                    source_row[..],
                    "chunk ({cx}, {cz}) row {j}"
                );
            }
            chunks += 1;
        }
    }
    assert_eq!(chunks, 16);
    assert!(matches!(
        Chunk::cut_from(&layout, ChunkCoord::new(4, 0), &source),
        Err(ChunkError::RectOutside { .. })
    ));
}

#[test]
fn a_u16_source_recut_keeps_its_encoding() {
    let layout = TerrainLayout::standin(-256.0, 256.0, Production::Data);
    let raw: Vec<u16> = (0..129u32 * 129).map(|v| (v % 65_521) as u16).collect();
    let source = Tile::new(
        SampleRect::new(-64, 0, 129, 129),
        HeightSamples::U16 {
            scale: 1.0 / 128.0,
            offset: -256.0,
            raw,
        },
        Vec::new(),
    )
    .unwrap();
    let chunk = Chunk::cut_from(&layout, ChunkCoord::new(-1, 1), &source).unwrap();
    assert_eq!(
        chunk.samples.encoding(),
        HeightEncoding::U16 {
            scale: 1.0 / 128.0,
            offset: -256.0
        }
    );
    assert_eq!(chunk.height(0, 0), source.height(-64, 64).unwrap());
    assert_eq!(chunk.height(64, 64), source.height(0, 128).unwrap());
}

fn seeded_manifest(seed: u64, anchor: [f64; 3]) -> WorldManifest {
    let terrain = SeededTerrain::new(seed).unwrap();
    let golden = terrain.chunk(ChunkCoord::ORIGIN).content_hash();
    WorldManifest::new(&terrain, anchor, golden)
}

#[test]
fn manifest_identity_changes_when_the_anchor_moves_one_chunk_in_x() {
    let at_origin = seeded_manifest(1, [0.0, 0.0, 0.0]);
    let moved = seeded_manifest(1, [64.0, 0.0, 0.0]);
    assert_eq!(at_origin.validate(), Ok(()));
    assert_eq!(moved.validate(), Ok(()));
    assert_eq!(
        at_origin.identity(),
        seeded_manifest(1, [0.0, 0.0, 0.0]).identity()
    );
    assert_ne!(at_origin.identity(), moved.identity());
}

#[test]
fn manifest_refuses_an_anchor_off_the_chunk_grid() {
    assert_eq!(
        seeded_manifest(1, [1.0, 0.0, 0.0]).validate(),
        Err(ManifestError::AnchorNotChunkAligned([1.0, 0.0, 0.0]))
    );
    assert_eq!(
        seeded_manifest(1, [0.0, 0.5, 0.0]).validate(),
        Err(ManifestError::AnchorNotInteger([0.0, 0.5, 0.0]))
    );
}

#[test]
fn manifest_identity_folds_in_the_generator_and_the_world_data() {
    let base = seeded_manifest(1, [0.0, 0.0, 0.0]);
    let mut variants = vec![seeded_manifest(2, [0.0, 0.0, 0.0])];
    let mut edit = |change: &dyn Fn(&mut WorldManifest)| {
        let mut manifest = base.clone();
        change(&mut manifest);
        variants.push(manifest);
    };
    edit(&|m| m.generator_version += 1);
    edit(&|m| m.generator_params_hash ^= 1);
    edit(&|m| m.golden_chunk_hash ^= 1);
    edit(&|m| m.layout.max_height = m.layout.max_height.next_up());
    edit(&|m| m.slots.grid_k = 16);
    edit(&|m| m.spawn_points.push([0.0, 1.0, 0.0]));
    edit(&|m| {
        m.match_area = Some(MatchArea {
            centre: [0.0, 0.0, 0.0],
            radius: 200.0,
        })
    });
    edit(&|m| m.baked_package_hashes.push(7));
    edit(&|m| m.game_data_hash = 1);
    for (index, variant) in variants.iter().enumerate() {
        assert_ne!(variant.identity(), base.identity(), "variant {index}");
    }
}

#[test]
fn manifest_identity_is_four_prefixed_fnv_lanes_and_is_pinned() {
    let manifest = seeded_manifest(1, [0.0, 0.0, 0.0]);
    let body = manifest.bytes();
    let identity = manifest.identity();
    for lane in 0..4u8 {
        let mut input = vec![lane];
        input.extend_from_slice(&body);
        let start = usize::from(lane) * 8;
        assert_eq!(identity[start..start + 8], fnv1a64(&input).to_le_bytes());
    }
    let hex: String = identity.iter().map(|byte| format!("{byte:02x}")).collect();
    println!("manifest bytes {} identity {hex}", body.len());
    assert_eq!(body.len(), 119);
    assert_eq!(
        hex,
        "ce7cfc7d0af7c1a06bce72f2d261e80df00d536997f4aaaac56e63b84377decb"
    );
}

#[test]
fn requests_accept_only_chunk_rects_and_poll_in_order() {
    let mut terrain = SeededTerrain::new(3).unwrap();
    let layout = *terrain.layout();
    let wrong = SampleRect::new(0, 0, 64, 64);
    assert_eq!(
        terrain.request(wrong),
        Err(RequestError::NotAChunkRect(wrong))
    );
    let shifted = SampleRect::new(1, 0, 65, 65);
    assert_eq!(
        terrain.request(shifted),
        Err(RequestError::NotAChunkRect(shifted))
    );
    assert_eq!(terrain.poll(), None);
    let coords = [
        ChunkCoord::new(-2, 1),
        ChunkCoord::new(0, 0),
        ChunkCoord::new(5, -9),
    ];
    for coord in coords {
        terrain.request(layout.chunk_rect(coord)).unwrap();
    }
    for coord in coords {
        let chunk = terrain.poll().unwrap();
        assert_eq!(chunk.coord, coord);
        assert_eq!(chunk, terrain.chunk(coord));
    }
    assert_eq!(terrain.poll(), None);
}

#[test]
fn chunk_rects_round_trip_for_negative_coords() {
    let layout = TerrainLayout::standin(0.0, 0.0, Production::Data);
    for coord in [
        ChunkCoord::new(-1, -1),
        ChunkCoord::new(-7, 3),
        ChunkCoord::new(i32::MIN, i32::MAX),
    ] {
        let rect = layout.chunk_rect(coord);
        assert_eq!(rect.cols, 65);
        assert_eq!(layout.chunk_of_rect(rect), Some(coord));
    }
    assert_eq!(
        layout.chunk_containing(-0.5, 63.9),
        Some(ChunkCoord::new(-1, 0))
    );
    assert_eq!(
        layout.chunk_containing(64.0, -64.0),
        Some(ChunkCoord::new(1, -1))
    );
}

#[test]
fn height_at_is_the_triangulated_surface_of_the_chunks() {
    let terrain = SeededTerrain::new(9).unwrap();
    for coord in [ChunkCoord::new(0, 0), ChunkCoord::new(-1, 2)] {
        let chunk = terrain.chunk(coord);
        let x0 = f64::from(coord.cx) * 64.0;
        let z0 = f64::from(coord.cz) * 64.0;
        for (i, j) in [(0u32, 0u32), (3, 17), (63, 63), (64, 64)] {
            let at = terrain
                .height_at(x0 + f64::from(i), z0 + f64::from(j))
                .unwrap();
            assert_eq!(at.to_bits(), chunk.height(i, j).to_bits());
        }
        for (x, z) in [(3.25, 17.75), (3.75, 17.25), (40.5, 0.125), (0.0, 63.875)] {
            let at = terrain.height_at(x0 + x, z0 + z).unwrap();
            assert_eq!(Some(at), chunk.surface_height(x, z), "({x}, {z})");
        }
    }
}

#[test]
fn the_surface_follows_the_contract_diagonal() {
    assert_eq!(TRIANGULATION_DIAGONAL, Diagonal::I0J0ToI1J1);
    let quad = Chunk::new(
        ChunkCoord::ORIGIN,
        1,
        1.0,
        HeightSamples::F32(vec![0.0, 1.0, 0.0, 0.0]),
        Vec::new(),
    )
    .unwrap();
    assert_eq!(quad.surface_height(0.2, 0.6), Some(0.0));
    assert_eq!(quad.surface_height(0.25, 0.75), Some(0.0));
    assert_eq!(quad.surface_height(0.75, 0.25), Some(0.5));
    assert_eq!(quad.surface_height(0.625, 0.125), Some(0.5));
    assert_eq!(quad.surface_height(1.0, 0.0), Some(1.0));
    assert_eq!(quad.surface_height(1.0, 1.0), Some(0.0));
    assert_eq!(quad.surface_height(1.25, 0.5), None);
}
