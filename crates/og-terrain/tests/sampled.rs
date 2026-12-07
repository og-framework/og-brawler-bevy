// SPDX-License-Identifier: MPL-2.0
// docs/TerrainProviderContract.md

use std::collections::BTreeSet;
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{Arc, Mutex};
use std::thread;
use std::time::{Duration, Instant};

use og_terrain::{
    Chunk, ChunkBlock, ChunkCoord, ConformanceError, ConformanceFailure, ConformanceReport,
    ConformanceSpec, EdgeAxis, EdgeMismatch, Evaluation, FlatTerrain, GoldenChunk, HeightEncoding,
    HeightSamples, Production, RequestError, SAMPLED_WORKER_THREAD_NAME, SLOPE_BINS, SampleRect,
    SampledError, SampledTerrain, SeededTerrain, TerrainLayout, TerrainProvider, TiledTerrain,
    check_conformance, diagonal_difference, fetch_block, slope_histogram,
};

const TIMEOUT: Duration = Duration::from_secs(60);
const EVALUATIONS: [Evaluation; 2] = [Evaluation::OnPoll, Evaluation::WorkerThread];
const SEEDED_ORIGIN_HASH: u64 = 0xd99f_98fe_6e98_f3e4;
const FAR: i32 = 300_000;

fn seeded_height(seeded: SeededTerrain) -> impl Fn(f64, f64) -> f32 + Send + Sync + 'static {
    let layout = *seeded.layout();
    let spacing = f64::from(layout.spacing);
    move |x, z| {
        let i = ((x - layout.origin_x) / spacing).floor() as i64;
        let j = ((z - layout.origin_z) / spacing).floor() as i64;
        seeded.lattice_height(i, j)
    }
}

fn sampled_seeded(seed: u64, evaluation: Evaluation) -> SampledTerrain {
    let seeded = SeededTerrain::new(seed).unwrap();
    SampledTerrain::new(
        *seeded.layout(),
        seeded.generator_version(),
        seeded.generator_params_hash(),
        evaluation,
        seeded_height(seeded),
    )
    .unwrap()
}

fn tiny_layout(min_height: f32, max_height: f32) -> TerrainLayout {
    TerrainLayout {
        cells_per_chunk: 1,
        spacing: 1.0,
        origin_x: 0.0,
        origin_z: 0.0,
        min_height,
        max_height,
        encoding: HeightEncoding::F32,
        production: Production::Seeded { seed: 0 },
    }
}

fn collect<P: TerrainProvider>(provider: &mut P, count: usize) -> Vec<Chunk> {
    let deadline = Instant::now() + TIMEOUT;
    let mut chunks = Vec::new();
    while chunks.len() < count {
        match provider.poll() {
            Some(chunk) => chunks.push(chunk),
            None => {
                assert!(
                    Instant::now() < deadline,
                    "timed out after {}",
                    chunks.len()
                );
                thread::yield_now();
            }
        }
    }
    chunks
}

fn coords_of(chunks: &[Chunk]) -> Vec<ChunkCoord> {
    chunks.iter().map(|chunk| chunk.coord).collect()
}

#[test]
fn a_non_chunk_rectangle_is_refused() {
    for evaluation in EVALUATIONS {
        let mut terrain = sampled_seeded(1, evaluation);
        let layout = *terrain.layout();
        let good = layout.chunk_rect(ChunkCoord::new(2, -1));
        let n = i64::from(layout.cells_per_chunk);
        let bad = [
            SampleRect {
                i0: good.i0 + 1,
                ..good
            },
            SampleRect {
                j0: good.j0 - 1,
                ..good
            },
            SampleRect {
                i0: good.i0 + n / 2,
                ..good
            },
            SampleRect {
                cols: good.cols - 1,
                ..good
            },
            SampleRect {
                rows: good.rows + 1,
                ..good
            },
            SampleRect::new(good.i0, good.j0, 1, 1),
            SampleRect::new(good.i0, good.j0, 0, 0),
        ];
        for rect in bad {
            assert_eq!(
                terrain.request(rect),
                Err(RequestError::NotAChunkRect(rect)),
                "{evaluation:?} {rect:?}"
            );
        }
        assert_eq!(terrain.request(good), Ok(()));
        let chunks = collect(&mut terrain, 1);
        assert_eq!(
            coords_of(&chunks),
            [ChunkCoord::new(2, -1)],
            "{evaluation:?}"
        );
        thread::sleep(Duration::from_millis(20));
        assert!(
            terrain.poll().is_none(),
            "{evaluation:?}: a refused rectangle was queued"
        );
    }
}

#[test]
fn poll_keeps_request_order_with_the_worker_thread_off_and_on() {
    let order = [
        ChunkCoord::new(0, 0),
        ChunkCoord::new(3, 0),
        ChunkCoord::new(-2, 5),
        ChunkCoord::new(1, 1),
        ChunkCoord::new(0, -4),
        ChunkCoord::new(7, 7),
        ChunkCoord::new(-9, -9),
    ];
    for evaluation in EVALUATIONS {
        let mut terrain =
            SampledTerrain::new(tiny_layout(-1.0e6, 1.0e6), 1, 0, evaluation, |x, z| {
                if x == 0.0 && z == 0.0 {
                    thread::sleep(Duration::from_millis(60));
                }
                (x * 1000.0 + z) as f32
            })
            .unwrap();
        assert_eq!(terrain.evaluation(), evaluation);
        let layout = *terrain.layout();
        for &coord in &order[..3] {
            terrain.request(layout.chunk_rect(coord)).unwrap();
        }
        let mut chunks = collect(&mut terrain, 1);
        for &coord in &order[3..] {
            terrain.request(layout.chunk_rect(coord)).unwrap();
        }
        chunks.extend(collect(&mut terrain, order.len() - 1));
        assert_eq!(coords_of(&chunks), order, "{evaluation:?}");
        for chunk in &chunks {
            assert_eq!(*chunk, terrain.chunk(chunk.coord), "{evaluation:?}");
        }
    }
}

#[test]
fn a_closure_reproducing_seeded_terrain_gives_its_chunk_hashes_bit_for_bit() {
    let far_i = i64::from(FAR - 1) * i64::from(TerrainLayout::STANDIN_CELLS) + 1;
    assert_ne!(
        f64::from(far_i as f32),
        far_i as f64,
        "the far block must lie beyond f32's exact integers"
    );
    let seeded = SeededTerrain::new(1).unwrap();
    let blocks = [
        ChunkBlock::around(ChunkCoord::ORIGIN, 2),
        ChunkBlock::around(ChunkCoord::new(FAR, -FAR), 1),
    ];
    for evaluation in EVALUATIONS {
        let mut sampled = sampled_seeded(1, evaluation);
        assert_eq!(sampled.layout(), seeded.layout());
        assert_eq!(sampled.generator_version(), seeded.generator_version());
        assert_eq!(
            sampled.generator_params_hash(),
            seeded.generator_params_hash()
        );
        for block in blocks {
            let chunks = fetch_block(&mut sampled, block, TIMEOUT).unwrap();
            for chunk in &chunks {
                assert_eq!(
                    chunk.content_hash(),
                    seeded.chunk(chunk.coord).content_hash(),
                    "{evaluation:?} {:?}",
                    chunk.coord
                );
            }
        }
        assert_eq!(
            sampled.chunk(ChunkCoord::ORIGIN).content_hash(),
            SEEDED_ORIGIN_HASH
        );
    }
}

#[test]
fn height_at_is_the_triangulated_surface_of_the_chunks() {
    let seeded = SeededTerrain::new(3).unwrap();
    for evaluation in EVALUATIONS {
        let sampled = sampled_seeded(3, evaluation);
        for (x, z) in [
            (0.0, 0.0),
            (10.0, -7.0),
            (10.25, 3.75),
            (3.75, 10.25),
            (-0.5, -63.9),
            (64.0, 64.0),
            (127.99, -128.01),
            (f64::from(FAR) * 64.0 + 0.5, 12.5),
        ] {
            let height = sampled.height_at(x, z).unwrap();
            assert_eq!(
                height.to_bits(),
                seeded.height_at(x, z).unwrap().to_bits(),
                "{evaluation:?} ({x}, {z})"
            );
            let layout = sampled.layout();
            let coord = layout.chunk_containing(x, z).unwrap();
            let rect = layout.chunk_rect(coord);
            let local_x = (x - layout.sample_x(rect.i0)) / f64::from(layout.spacing);
            let local_z = (z - layout.sample_z(rect.j0)) / f64::from(layout.spacing);
            assert_eq!(
                height.to_bits(),
                sampled
                    .chunk(coord)
                    .surface_height(local_x, local_z)
                    .unwrap()
                    .to_bits(),
                "{evaluation:?} ({x}, {z})"
            );
        }
        assert_eq!(
            sampled.height_at(5.0, 9.0).unwrap().to_bits(),
            sampled.lattice_height(5, 9).to_bits()
        );
        assert!(sampled.height_at(f64::NAN, 0.0).is_none());
        assert!(sampled.height_at(0.0, f64::INFINITY).is_none());
    }
}

#[test]
fn the_constructor_refuses_a_bad_layout_and_a_u16_encoding() {
    let bad = TerrainLayout {
        cells_per_chunk: 0,
        ..tiny_layout(0.0, 1.0)
    };
    assert!(matches!(
        SampledTerrain::new(bad, 1, 0, Evaluation::OnPoll, |_, _| 0.0),
        Err(SampledError::Layout(_))
    ));
    let encoding = HeightEncoding::U16 {
        scale: 0.01,
        offset: 0.0,
    };
    let u16_layout = TerrainLayout {
        encoding,
        ..tiny_layout(0.0, 1.0)
    };
    assert_eq!(
        SampledTerrain::new(u16_layout, 1, 0, Evaluation::WorkerThread, |_, _| 0.0).unwrap_err(),
        SampledError::Encoding(encoding)
    );
}

#[test]
fn the_worker_thread_evaluates_the_closure_off_the_callers_thread() {
    for evaluation in EVALUATIONS {
        let names = Arc::new(Mutex::new(BTreeSet::new()));
        let seen = Arc::clone(&names);
        let mut terrain =
            SampledTerrain::new(tiny_layout(-1.0, 1.0), 1, 0, evaluation, move |_, _| {
                let name = thread::current().name().map(str::to_owned);
                seen.lock().unwrap().insert(name);
                0.0
            })
            .unwrap();
        let rect = terrain.layout().chunk_rect(ChunkCoord::new(4, 4));
        terrain.request(rect).unwrap();
        collect(&mut terrain, 1);
        let names = names.lock().unwrap().clone();
        let expected = match evaluation {
            Evaluation::OnPoll => thread::current().name().map(str::to_owned),
            Evaluation::WorkerThread => Some(SAMPLED_WORKER_THREAD_NAME.to_owned()),
        };
        assert_eq!(names, BTreeSet::from([expected]), "{evaluation:?}");
    }
}

#[test]
#[should_panic(expected = "the height function failed")]
fn a_panic_in_the_worker_thread_resurfaces_in_poll() {
    let mut terrain = SampledTerrain::new(
        tiny_layout(-1.0, 1.0),
        1,
        0,
        Evaluation::WorkerThread,
        |_, _| panic!("the height function failed"),
    )
    .unwrap();
    let rect = terrain.layout().chunk_rect(ChunkCoord::ORIGIN);
    terrain.request(rect).unwrap();
    collect(&mut terrain, 1);
}

#[test]
fn dropping_the_provider_stops_the_worker_after_the_chunk_in_progress() {
    let evaluations = Arc::new(AtomicU64::new(0));
    let counted = Arc::clone(&evaluations);
    let mut terrain = SampledTerrain::new(
        tiny_layout(-1.0, 1.0),
        1,
        0,
        Evaluation::WorkerThread,
        move |_, _| {
            counted.fetch_add(1, Ordering::Relaxed);
            thread::sleep(Duration::from_millis(5));
            0.0
        },
    )
    .unwrap();
    let layout = *terrain.layout();
    for cx in 0..100 {
        terrain
            .request(layout.chunk_rect(ChunkCoord::new(cx, 0)))
            .unwrap();
    }
    collect(&mut terrain, 1);
    drop(terrain);
    let after_drop = evaluations.load(Ordering::Relaxed);
    thread::sleep(Duration::from_millis(50));
    println!("evaluations when the drop returned: {after_drop} of 400 queued");
    assert!(
        after_drop <= 4 * 3,
        "{after_drop} evaluations: the queue was drained"
    );
    assert_eq!(evaluations.load(Ordering::Relaxed), after_drop);
}

#[test]
fn sampled_terrain_can_move_to_another_thread() {
    fn assert_send<T: Send + 'static>() {}
    assert_send::<SampledTerrain>();
}

fn print_report(name: &str, report: &ConformanceReport) {
    println!(
        "{name}: passed {} | {} edge pairs | slope max {:.3} deg over {} triangles, bins (5 deg) {:?} | \
         diagonal max {:.6} m at {:?} over {} quads | failures {}",
        report.passed(),
        report.edge_pairs,
        report.slopes.max_degrees,
        report.slopes.triangles,
        report.slopes.bins,
        report.diagonal.max_metres,
        report.diagonal.at,
        report.diagonal.quads,
        report.failures.len()
    );
}

fn origin_spec() -> ConformanceSpec {
    ConformanceSpec {
        max_slope_degrees: Some(30.0),
        ..ConformanceSpec::new(ChunkBlock::around(ChunkCoord::ORIGIN, 2))
    }
}

fn assert_conforms(name: &str, report: &ConformanceReport) {
    print_report(name, report);
    assert!(report.passed(), "{name}: {:?}", report.failures);
    assert_eq!(report.edge_pairs, 40, "{name}");
    assert_eq!(report.hashes.len(), 25, "{name}");
    assert_eq!(report.slopes.triangles, 25 * 64 * 64 * 2, "{name}");
    assert_eq!(
        report.slopes.bins.iter().sum::<u64>(),
        report.slopes.triangles
    );
    assert_eq!(report.diagonal.quads, 25 * 64 * 64, "{name}");
}

fn assert_slope_figures(name: &str, report: &ConformanceReport, max_degrees: f64, bins: &[u64]) {
    assert!(
        (report.slopes.max_degrees - max_degrees).abs() < 5.0e-4,
        "{name}: max slope {} deg, pinned {max_degrees}",
        report.slopes.max_degrees
    );
    for (index, &count) in report.slopes.bins.iter().enumerate() {
        let pinned = bins.get(index).copied().unwrap_or(0);
        assert!(
            count.abs_diff(pinned) <= 2,
            "{name}: bin {index} holds {count}, pinned {pinned}"
        );
    }
}

#[test]
fn the_conformance_helper_passes_on_the_stand_ins() {
    let flat = check_conformance(|| FlatTerrain::new(2.5).unwrap(), &origin_spec()).unwrap();
    assert_conforms("flat", &flat);
    assert_eq!(flat.slopes.bins[0], flat.slopes.triangles);
    assert_eq!(flat.diagonal.max_metres, 0.0);

    let tiled = check_conformance(|| TiledTerrain::new(7, 3).unwrap(), &origin_spec()).unwrap();
    assert_conforms("tiled", &tiled);
    assert_slope_figures("tiled", &tiled, 10.955, &[170_723, 33_965, 112]);

    let golden = Some(GoldenChunk {
        coord: ChunkCoord::ORIGIN,
        hash: SEEDED_ORIGIN_HASH,
    });
    let seeded_spec = ConformanceSpec {
        golden,
        ..origin_spec()
    };
    let seeded = check_conformance(|| SeededTerrain::new(1).unwrap(), &seeded_spec).unwrap();
    assert_conforms("seeded", &seeded);
    assert_slope_figures("seeded", &seeded, 8.740, &[188_699, 16_101]);
    assert!(seeded.diagonal.max_metres > 0.0);

    for evaluation in EVALUATIONS {
        let sampled = check_conformance(|| sampled_seeded(1, evaluation), &seeded_spec).unwrap();
        assert_conforms(&format!("sampled over seeded, {evaluation:?}"), &sampled);
        assert_eq!(sampled.hashes, seeded.hashes);
        assert_eq!(sampled.slopes, seeded.slopes);
        assert_eq!(sampled.diagonal, seeded.diagonal);
    }
}

struct EdgeNudge {
    inner: SeededTerrain,
    coord: ChunkCoord,
    j: u32,
}

impl TerrainProvider for EdgeNudge {
    fn layout(&self) -> &TerrainLayout {
        self.inner.layout()
    }

    fn generator_version(&self) -> u32 {
        self.inner.generator_version()
    }

    fn generator_params_hash(&self) -> u64 {
        self.inner.generator_params_hash()
    }

    fn request(&mut self, rect: SampleRect) -> Result<(), RequestError> {
        self.inner.request(rect)
    }

    fn poll(&mut self) -> Option<Chunk> {
        let mut chunk = self.inner.poll()?;
        if chunk.coord == self.coord {
            let index = chunk.index(0, self.j);
            if let HeightSamples::F32(heights) = &mut chunk.samples {
                heights[index] = f32::from_bits(heights[index].to_bits() + 1);
            }
        }
        Some(chunk)
    }

    fn height_at(&self, x: f64, z: f64) -> Option<f32> {
        self.inner.height_at(x, z)
    }
}

#[test]
fn the_conformance_helper_fails_on_a_one_ulp_edge_nudge() {
    let make = || EdgeNudge {
        inner: SeededTerrain::new(1).unwrap(),
        coord: ChunkCoord::new(1, 0),
        j: 17,
    };
    let report = check_conformance(make, &origin_spec()).unwrap();
    print_report("seeded, one ulp nudged", &report);
    let low_bits = SeededTerrain::new(1)
        .unwrap()
        .chunk(ChunkCoord::ORIGIN)
        .height(64, 17)
        .to_bits();
    assert_eq!(
        report.failures,
        [ConformanceFailure::SharedEdge(EdgeMismatch {
            low: ChunkCoord::ORIGIN,
            high: ChunkCoord::new(1, 0),
            axis: EdgeAxis::X,
            along: 17,
            low_bits,
            high_bits: low_bits + 1,
            low_hole: false,
            high_hole: false,
        })]
    );
}

#[test]
fn the_conformance_helper_reports_each_kind_of_failure() {
    let block = ChunkBlock::around(ChunkCoord::new(-3, 2), 1);
    let spec = ConformanceSpec::new(block);

    let counter = AtomicU64::new(0);
    let per_instance = check_conformance(
        || SeededTerrain::new(counter.fetch_add(1, Ordering::Relaxed)).unwrap(),
        &spec,
    )
    .unwrap();
    assert_eq!(
        per_instance.failures,
        [
            ConformanceFailure::SecondInstanceDiffers { first: block.min },
            ConformanceFailure::SecondThreadDiffers { first: block.min },
        ]
    );

    let per_thread = check_conformance(
        || SeededTerrain::new(u64::from(thread::current().name().is_none())).unwrap(),
        &spec,
    )
    .unwrap();
    assert_eq!(
        per_thread.failures,
        [ConformanceFailure::SecondThreadDiffers { first: block.min }]
    );

    let wrong_golden = ConformanceSpec {
        golden: Some(GoldenChunk {
            coord: ChunkCoord::ORIGIN,
            hash: SEEDED_ORIGIN_HASH ^ 1,
        }),
        max_slope_degrees: Some(1.0),
        max_diagonal_difference: Some(0.0),
        ..spec
    };
    let seeded = check_conformance(|| SeededTerrain::new(1).unwrap(), &wrong_golden).unwrap();
    assert!(matches!(
        seeded.failures.as_slice(),
        [
            ConformanceFailure::Golden {
                coord: ChunkCoord::ORIGIN,
                expected,
                actual: SEEDED_ORIGIN_HASH,
            },
            ConformanceFailure::SlopeAboveLimit { limit: 1.0, .. },
            ConformanceFailure::DiagonalAboveLimit { limit: 0.0, .. },
        ] if *expected == SEEDED_ORIGIN_HASH ^ 1
    ));

    let one_sample = ConformanceSpec::new(ChunkBlock::new(ChunkCoord::ORIGIN, 1));
    let out_of_bounds = check_conformance(
        || {
            SampledTerrain::new(tiny_layout(-1.0, 1.0), 1, 0, Evaluation::OnPoll, |x, _| {
                if x == 1.0 { 2.0 } else { 0.0 }
            })
            .unwrap()
        },
        &one_sample,
    )
    .unwrap();
    assert_eq!(
        out_of_bounds.failures,
        [
            ConformanceFailure::OutOfBounds {
                coord: ChunkCoord::ORIGIN,
                index: 1,
                height: 2.0,
            },
            ConformanceFailure::OutOfBounds {
                coord: ChunkCoord::ORIGIN,
                index: 3,
                height: 2.0,
            },
        ]
    );
}

struct Reversed {
    inner: SeededTerrain,
    ready: Vec<Chunk>,
}

impl TerrainProvider for Reversed {
    fn layout(&self) -> &TerrainLayout {
        self.inner.layout()
    }

    fn generator_version(&self) -> u32 {
        self.inner.generator_version()
    }

    fn generator_params_hash(&self) -> u64 {
        self.inner.generator_params_hash()
    }

    fn request(&mut self, rect: SampleRect) -> Result<(), RequestError> {
        self.inner.request(rect)?;
        let chunk = self.inner.poll().unwrap();
        self.ready.push(chunk);
        Ok(())
    }

    fn poll(&mut self) -> Option<Chunk> {
        self.ready.pop()
    }

    fn height_at(&self, x: f64, z: f64) -> Option<f32> {
        self.inner.height_at(x, z)
    }
}

#[test]
fn the_conformance_helper_refuses_chunks_out_of_request_order() {
    let block = ChunkBlock::new(ChunkCoord::ORIGIN, 2);
    let result = check_conformance(
        || Reversed {
            inner: SeededTerrain::new(1).unwrap(),
            ready: Vec::new(),
        },
        &ConformanceSpec::new(block),
    );
    assert_eq!(
        result,
        Err(ConformanceError::OutOfOrder {
            expected: ChunkCoord::ORIGIN,
            got: ChunkCoord::new(1, 1),
        })
    );
}

fn plane_chunk(height: impl Fn(u32, u32) -> f32) -> Chunk {
    let cells = 8;
    let heights = (0..=cells)
        .flat_map(|j| (0..=cells).map(move |i| (i, j)))
        .map(|(i, j)| height(i, j))
        .collect();
    Chunk::new(
        ChunkCoord::ORIGIN,
        cells,
        2.0,
        HeightSamples::F32(heights),
        Vec::new(),
    )
    .unwrap()
}

#[test]
fn slope_histogram_and_diagonal_difference_measure_known_surfaces() {
    let tilted = plane_chunk(|i, j| i as f32 + 0.5 * j as f32);
    let slopes = slope_histogram(std::slice::from_ref(&tilted));
    let expected_degrees = (0.5f64 * 0.5 + 0.25 * 0.25).sqrt().atan().to_degrees();
    assert_eq!(slopes.triangles, 128);
    assert!((slopes.max_degrees - expected_degrees).abs() < 1e-9);
    let bin = (expected_degrees / 5.0) as usize;
    assert_eq!(slopes.bins[bin], 128);
    assert_eq!(slopes.bins.len(), SLOPE_BINS);
    assert_eq!(diagonal_difference(&[tilted]).max_metres, 0.0);

    let saddle = plane_chunk(|i, j| (i * j) as f32);
    let difference = diagonal_difference(&[saddle]);
    assert_eq!(difference.quads, 64);
    assert_eq!(difference.max_metres, 0.5);
    assert_eq!(difference.at, Some((ChunkCoord::ORIGIN, 0, 0)));

    let mut holed = plane_chunk(|i, j| (i * j) as f32);
    holed.holes = vec![false; holed.sample_count()];
    let index = holed.index(4, 4);
    holed.holes[index] = true;
    assert_eq!(diagonal_difference(std::slice::from_ref(&holed)).quads, 60);
    assert_eq!(slope_histogram(&[holed]).triangles, 122);
}

fn one_quad(spacing: f32, [h00, h10, h01, h11]: [f32; 4]) -> Chunk {
    Chunk::new(
        ChunkCoord::ORIGIN,
        1,
        spacing,
        HeightSamples::F32(vec![h00, h10, h01, h11]),
        Vec::new(),
    )
    .unwrap()
}

struct QuadCase {
    name: &'static str,
    spacing: f32,
    heights: [f32; 4],
    max_degrees: f64,
    bins: [usize; 2],
}

impl QuadCase {
    fn new(
        name: &'static str,
        spacing: f32,
        heights: [f32; 4],
        max_degrees: f64,
        bins: [usize; 2],
    ) -> Self {
        Self {
            name,
            spacing,
            heights,
            max_degrees,
            bins,
        }
    }
}

#[test]
fn the_slope_histogram_measures_each_triangle_of_a_quad_by_hand() {
    let atan_sqrt_2_degrees = 54.735_610_317_245_346;
    let atan_3_degrees = 71.565_051_177_077_99;
    let atan_sqrt_10_degrees = 72.451_599_386_207_7;
    let cases = [
        QuadCase::new(
            "h01 raised",
            1.0,
            [0.0, 0.0, 1.0, 0.0],
            atan_sqrt_2_degrees,
            [0, 10],
        ),
        QuadCase::new(
            "h10 raised",
            1.0,
            [0.0, 1.0, 0.0, 0.0],
            atan_sqrt_2_degrees,
            [0, 10],
        ),
        QuadCase::new(
            "h01 raised, s 2",
            2.0,
            [0.0, 0.0, 2.0, 0.0],
            atan_sqrt_2_degrees,
            [0, 10],
        ),
        QuadCase::new(
            "two slopes",
            1.0,
            [0.0, 1.0, 0.0, 3.0],
            atan_3_degrees,
            [13, 14],
        ),
        QuadCase::new(
            "max on z < x",
            1.0,
            [0.0, 3.0, 0.0, 2.0],
            atan_sqrt_10_degrees,
            [12, 14],
        ),
    ];
    for QuadCase {
        name,
        spacing,
        heights,
        max_degrees,
        bins,
    } in cases
    {
        let slopes = slope_histogram(&[one_quad(spacing, heights)]);
        let mut expected = [0u64; SLOPE_BINS];
        for bin in bins {
            expected[bin] += 1;
        }
        assert_eq!(slopes.triangles, 2, "{name}");
        assert_eq!(slopes.bins, expected, "{name}");
        assert!(
            (slopes.max_degrees - max_degrees).abs() < 1.0e-9,
            "{name}: {} deg, by hand {max_degrees}",
            slopes.max_degrees
        );
    }
}

fn take_calls(calls: &Mutex<Vec<(u64, u64)>>) -> Vec<(u64, u64)> {
    std::mem::take(&mut *calls.lock().unwrap())
}

#[test]
fn every_sample_is_evaluated_at_exactly_the_layouts_f64_position() {
    let layout = TerrainLayout {
        cells_per_chunk: 4,
        spacing: 0.1,
        origin_x: 1000.1,
        origin_z: -37.3,
        ..tiny_layout(-1.0, 1.0)
    };
    assert_ne!(f64::from(layout.origin_x as f32), layout.origin_x);
    assert_ne!(f64::from(layout.origin_z as f32), layout.origin_z);
    assert_ne!(
        layout.spacing.to_bits() & 0x007f_ffff,
        0,
        "s must not be a power of two"
    );
    let bits = |i: i64, j: i64| (layout.sample_x(i).to_bits(), layout.sample_z(j).to_bits());
    let coord = ChunkCoord::new(-3, -2);
    let rect = layout.chunk_rect(coord);
    for (i, j) in [(rect.i0, rect.j0), (rect.i0 + 4, rect.j0 + 4)] {
        assert_eq!(layout.sample_x(i), 1000.1 + i as f64 * f64::from(0.1f32));
        assert_eq!(layout.sample_z(j), -37.3 + j as f64 * f64::from(0.1f32));
    }
    let expected: Vec<(u64, u64)> = (0..i64::from(rect.rows))
        .flat_map(|j| (0..i64::from(rect.cols)).map(move |i| bits(rect.i0 + i, rect.j0 + j)))
        .collect();
    for evaluation in EVALUATIONS {
        let calls = Arc::new(Mutex::new(Vec::new()));
        let record = Arc::clone(&calls);
        let mut terrain = SampledTerrain::new(layout, 1, 0, evaluation, move |x: f64, z: f64| {
            record.lock().unwrap().push((x.to_bits(), z.to_bits()));
            0.0
        })
        .unwrap();
        terrain.request(rect).unwrap();
        assert_eq!(coords_of(&collect(&mut terrain, 1)), [coord]);
        assert_eq!(take_calls(&calls), expected, "{evaluation:?}: poll");

        terrain.chunk(coord);
        assert_eq!(take_calls(&calls), expected, "{evaluation:?}: chunk");

        for (i, j) in [
            (rect.i0, rect.j0),
            (rect.i0 + 3, rect.j0 + 1),
            (-1, -1),
            (7, -5),
        ] {
            terrain.lattice_height(i, j);
            assert_eq!(
                take_calls(&calls),
                [bits(i, j)],
                "{evaluation:?}: ({i}, {j})"
            );
        }

        let (i, j) = (rect.i0 + 2, rect.j0 + 1);
        let spacing = f64::from(layout.spacing);
        let x = layout.sample_x(i) + 0.5 * spacing;
        let z = layout.sample_z(j) + 0.25 * spacing;
        assert_eq!(terrain.height_at(x, z), Some(0.0));
        assert_eq!(
            take_calls(&calls),
            [
                bits(i, j),
                bits(i + 1, j),
                bits(i, j + 1),
                bits(i + 1, j + 1)
            ],
            "{evaluation:?}: height_at"
        );
    }
}
