// SPDX-License-Identifier: MPL-2.0
// docs/TerrainProviderContract.md

use og_terrain::{
    Chunk, ChunkCoord, FlatTerrain, HeightSamples, MAX_SLOPE_DEGREES, SeededTerrain, StandInError,
    TerrainProvider, TiledTerrain,
};

const BLOCK: std::ops::RangeInclusive<i32> = -2..=2;

fn f32_bits(chunk: &Chunk) -> Vec<u32> {
    match &chunk.samples {
        HeightSamples::F32(heights) => heights.iter().map(|h| h.to_bits()).collect(),
        HeightSamples::U16 { .. } => panic!("expected F32 samples"),
    }
}

fn block(chunk_of: impl Fn(ChunkCoord) -> Chunk) -> Vec<Chunk> {
    BLOCK
        .flat_map(|cz| BLOCK.map(move |cx| ChunkCoord::new(cx, cz)))
        .map(chunk_of)
        .collect()
}

fn shared_edge_pairs(chunks: &[Chunk]) -> usize {
    let width = BLOCK.count();
    let mut pairs = 0;
    for (index, chunk) in chunks.iter().enumerate() {
        let n = chunk.cells;
        let (col, row) = (index % width, index / width);
        if col + 1 < width {
            let east = &chunks[index + 1];
            for j in 0..=n {
                assert_eq!(
                    chunk.height(n, j).to_bits(),
                    east.height(0, j).to_bits(),
                    "{:?} | {:?} at j = {j}",
                    chunk.coord,
                    east.coord
                );
            }
            pairs += 1;
        }
        if row + 1 < width {
            let north = &chunks[index + width];
            for i in 0..=n {
                assert_eq!(
                    chunk.height(i, n).to_bits(),
                    north.height(i, 0).to_bits(),
                    "{:?} | {:?} at i = {i}",
                    chunk.coord,
                    north.coord
                );
            }
            pairs += 1;
        }
    }
    pairs
}

#[test]
fn shared_edges_are_bit_identical_in_a_5x5_block_for_every_provider() {
    let flat = FlatTerrain::new(2.5).unwrap();
    let tiled = TiledTerrain::new(7, 3).unwrap();
    let seeded = SeededTerrain::new(1).unwrap();
    assert_eq!(shared_edge_pairs(&block(|c| flat.chunk(c))), 40);
    assert_eq!(shared_edge_pairs(&block(|c| tiled.chunk(c))), 40);
    assert_eq!(shared_edge_pairs(&block(|c| seeded.chunk(c))), 40);
}

fn block_hashes(terrain: &SeededTerrain) -> Vec<u64> {
    block(|c| terrain.chunk(c))
        .iter()
        .map(Chunk::content_hash)
        .collect()
}

#[test]
fn seeded_hashes_agree_across_two_runs_and_two_threads() {
    let first = block_hashes(&SeededTerrain::new(1).unwrap());
    let second = block_hashes(&SeededTerrain::new(1).unwrap());
    let threaded = std::thread::spawn(|| block_hashes(&SeededTerrain::new(1).unwrap()))
        .join()
        .unwrap();
    assert_eq!(first, second);
    assert_eq!(first, threaded);
    let mut distinct = first.clone();
    distinct.sort_unstable();
    distinct.dedup();
    assert_eq!(distinct.len(), first.len());
    let origin = SeededTerrain::new(1)
        .unwrap()
        .chunk(ChunkCoord::ORIGIN)
        .content_hash();
    println!("seeded(1) chunk (0, 0) hash {origin:#018x}; 5x5 block hashes {first:x?}");
    assert_eq!(origin, 0xd99f_98fe_6e98_f3e4);
}

fn max_slope_tan(chunks: &[Chunk]) -> f64 {
    let mut max_sq = 0.0f64;
    for chunk in chunks {
        let s = f64::from(chunk.spacing);
        for j in 0..chunk.cells {
            for i in 0..chunk.cells {
                let h = |di: u32, dj: u32| f64::from(chunk.height(i + di, j + dj));
                let (h00, h10, h01, h11) = (h(0, 0), h(1, 0), h(0, 1), h(1, 1));
                let lower = ((h11 - h01) / s, (h01 - h00) / s);
                let upper = ((h10 - h00) / s, (h11 - h10) / s);
                for (gx, gz) in [lower, upper] {
                    max_sq = max_sq.max(gx * gx + gz * gz);
                }
            }
        }
    }
    max_sq.sqrt()
}

fn relief(chunks: &[Chunk]) -> (f32, f32) {
    chunks
        .iter()
        .flat_map(|chunk| (0..chunk.sample_count()).map(|index| chunk.samples.height(index)))
        .fold((f32::MAX, f32::MIN), |(lo, hi), h| (lo.min(h), hi.max(h)))
}

#[test]
fn the_maximum_slope_over_a_5x5_block_is_at_most_30_degrees() {
    let limit_tan = MAX_SLOPE_DEGREES.to_radians().tan();
    let seeded = SeededTerrain::new(1).unwrap();
    let tiled = TiledTerrain::new(7, 3).unwrap();
    let flat = FlatTerrain::new(-4.0).unwrap();
    let cases: [(&str, Vec<Chunk>, f64, f32); 3] = [
        (
            "seeded",
            block(|c| seeded.chunk(c)),
            seeded.slope_bound_tan(),
            seeded.relief_bound(),
        ),
        (
            "tiled",
            block(|c| tiled.chunk(c)),
            tiled.slope_bound_tan(),
            tiled.relief_bound(),
        ),
        ("flat", block(|c| flat.chunk(c)), 0.0, 0.0),
    ];
    for (name, chunks, bound_tan, relief_bound) in cases {
        let measured = max_slope_tan(&chunks);
        let (lo, hi) = relief(&chunks);
        println!(
            "{name}: max slope {:.3} deg (bound {:.3} deg), relief [{lo}, {hi}] m (bound +-{relief_bound} m)",
            measured.atan().to_degrees(),
            bound_tan.atan().to_degrees()
        );
        assert!(measured <= limit_tan, "{name}: {measured} > tan 30");
        assert!(
            measured <= bound_tan,
            "{name}: {measured} > its bound {bound_tan}"
        );
        if name != "flat" {
            assert!(lo >= -relief_bound && hi <= relief_bound, "{name}: relief");
            assert!(
                hi - lo > relief_bound * 0.5,
                "{name}: relief suspiciously small"
            );
        }
    }
}

#[test]
fn tiled_terrain_is_translation_periodic() {
    let period = 3;
    let tiled = TiledTerrain::new(7, period).unwrap();
    let p = period as i32;
    for cz in -4i32..=4 {
        for cx in -4i32..=4 {
            let wrapped = ChunkCoord::new(cx.rem_euclid(p), cz.rem_euclid(p));
            assert_eq!(
                f32_bits(&tiled.chunk(ChunkCoord::new(cx, cz))),
                f32_bits(&tiled.chunk(wrapped)),
                "({cx}, {cz})"
            );
        }
    }
    let origin = f32_bits(&tiled.chunk(ChunkCoord::ORIGIN));
    for other in [
        ChunkCoord::new(1, 0),
        ChunkCoord::new(0, 1),
        ChunkCoord::new(2, 2),
    ] {
        assert_ne!(origin, f32_bits(&tiled.chunk(other)), "{other:?}");
    }
}

#[test]
fn tiled_terrain_refuses_a_period_its_octaves_cannot_wrap() {
    assert!(matches!(
        TiledTerrain::with_grid(7, 1, 4, 1.0),
        Err(StandInError::Period {
            period_chunks: 1,
            cells: 4
        })
    ));
    assert!(TiledTerrain::with_grid(7, 2, 32, 1.0).is_ok());
    assert!(matches!(
        TiledTerrain::new(7, 0),
        Err(StandInError::Period {
            period_chunks: 0,
            ..
        })
    ));
}

#[test]
fn stand_ins_emit_no_holes() {
    let seeded = SeededTerrain::new(4).unwrap();
    let tiled = TiledTerrain::new(4, 2).unwrap();
    let flat = FlatTerrain::new(0.0).unwrap();
    for chunk in [
        seeded.chunk(ChunkCoord::new(1, 1)),
        tiled.chunk(ChunkCoord::new(-1, 3)),
        flat.chunk(ChunkCoord::ORIGIN),
    ] {
        assert!(chunk.holes.is_empty());
        assert!(chunk.validate().is_ok());
    }
}

#[test]
fn stand_in_generators_are_identified() {
    let a = SeededTerrain::new(1).unwrap();
    let b = SeededTerrain::new(2).unwrap();
    let t2 = TiledTerrain::new(1, 2).unwrap();
    let t3 = TiledTerrain::new(1, 3).unwrap();
    assert_ne!(a.generator_params_hash(), b.generator_params_hash());
    assert_ne!(t2.generator_params_hash(), t3.generator_params_hash());
    assert_eq!(a.generator_version(), SeededTerrain::GENERATOR_VERSION);
    assert_eq!(
        t2.chunk(ChunkCoord::ORIGIN).content_hash(),
        t3.chunk(ChunkCoord::ORIGIN).content_hash(),
        "periods 2 and 3 share chunk (0, 0): only the params hash tells them apart"
    );
}

#[test]
fn providers_can_move_to_another_thread() {
    fn assert_send<T: Send + 'static>() {}
    assert_send::<FlatTerrain>();
    assert_send::<TiledTerrain>();
    assert_send::<SeededTerrain>();
}
