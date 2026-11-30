// SPDX-License-Identifier: MPL-2.0
// docs/TerrainProviderContract.md

use crate::chunk::{Chunk, HeightSamples, triangle_height};
use crate::fnv::Fnv1a64;
use crate::layout::{
    ChunkCoord, HeightEncoding, LayoutError, Production, SampleRect, TerrainLayout,
};
use crate::noise::{FADE_SLOPE_MAX, Octave, fbm};
use crate::provider::{RequestError, RequestQueue, TerrainProvider};

pub const MAX_SLOPE_DEGREES: f64 = 30.0;

const MAX_SLOPE_TAN_SQ: f64 = 1.0 / 3.0;
const AMPLITUDE_PER_CELL: f64 = 0.05;
const SEEDED_CELLS: [i64; 4] = [128, 64, 32, 16];
const TILED_CELLS: [i64; 4] = [64, 32, 16, 8];

const fn slope_bound_tan_sq(octaves: usize) -> f64 {
    let per_axis = FADE_SLOPE_MAX * AMPLITUDE_PER_CELL * octaves as f64;
    2.0 * per_axis * per_axis
}

const _: () = assert!(
    slope_bound_tan_sq(SEEDED_CELLS.len()) < MAX_SLOPE_TAN_SQ,
    "SeededTerrain's slope bound must stay below 30 degrees"
);
const _: () = assert!(
    slope_bound_tan_sq(TILED_CELLS.len()) < MAX_SLOPE_TAN_SQ,
    "TiledTerrain's slope bound must stay below 30 degrees"
);

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum StandInError {
    Layout(LayoutError),
    Period { period_chunks: u32, cells: u32 },
}

trait GlobalSamples {
    fn layout(&self) -> &TerrainLayout;
    fn sample(&self, i: i64, j: i64) -> f32;
}

fn generate<S: GlobalSamples>(source: &S, coord: ChunkCoord) -> Chunk {
    let layout = source.layout();
    let rect = layout.chunk_rect(coord);
    let mut heights = Vec::with_capacity(rect.sample_count());
    for j in 0..i64::from(rect.rows) {
        for i in 0..i64::from(rect.cols) {
            heights.push(source.sample(rect.i0 + i, rect.j0 + j));
        }
    }
    Chunk {
        coord,
        cells: layout.cells_per_chunk,
        spacing: layout.spacing,
        samples: HeightSamples::F32(heights),
        holes: Vec::new(),
    }
}

fn surface_at<S: GlobalSamples>(source: &S, x: f64, z: f64) -> Option<f32> {
    let layout = source.layout();
    let spacing = f64::from(layout.spacing);
    let fx = (x - layout.origin_x) / spacing;
    let fz = (z - layout.origin_z) / spacing;
    let limit = 4.0e18;
    if !(fx.is_finite() && fz.is_finite()) || fx.abs() > limit || fz.abs() > limit {
        return None;
    }
    let (ix, iz) = (fx.floor(), fz.floor());
    let (i, j) = (ix as i64, iz as i64);
    Some(triangle_height(
        [
            source.sample(i, j),
            source.sample(i + 1, j),
            source.sample(i, j + 1),
            source.sample(i + 1, j + 1),
        ],
        fx - ix,
        fz - iz,
    ))
}

fn standin_layout(
    cells: u32,
    spacing: f32,
    min_height: f32,
    max_height: f32,
    production: Production,
) -> Result<TerrainLayout, StandInError> {
    let layout = TerrainLayout {
        cells_per_chunk: cells,
        spacing,
        origin_x: 0.0,
        origin_z: 0.0,
        min_height,
        max_height,
        encoding: HeightEncoding::F32,
        production,
    };
    layout.validate().map_err(StandInError::Layout)?;
    Ok(layout)
}

fn octaves(cells: &[i64; 4], spacing: f32, wrap_samples: Option<i64>) -> [Octave; 4] {
    cells.map(|cell| Octave {
        cell,
        amplitude: AMPLITUDE_PER_CELL * cell as f64 * f64::from(spacing),
        wrap_nodes: wrap_samples.map(|period| period / cell),
    })
}

fn relief_bound(octaves: &[Octave]) -> f32 {
    let half = octaves
        .iter()
        .fold(0.0, |sum, octave| sum + octave.amplitude)
        * 0.5;
    (half as f32).next_up()
}

fn params_hash(
    kind: &[u8; 4],
    seed: u64,
    period_chunks: u32,
    layout: &TerrainLayout,
    octaves: &[Octave],
) -> u64 {
    let mut hasher = Fnv1a64::new();
    hasher.write(kind);
    hasher.write_u64(seed);
    hasher.write_u32(period_chunks);
    hasher.write_u32(layout.cells_per_chunk);
    hasher.write_f32(layout.spacing);
    hasher.write_u32(octaves.len() as u32);
    for octave in octaves {
        hasher.write_u64(octave.cell as u64);
        hasher.write_f64(octave.amplitude);
        hasher.write_u64(octave.wrap_nodes.unwrap_or(0) as u64);
    }
    hasher.finish()
}

macro_rules! terrain_provider_via_samples {
    ($type:ty) => {
        impl $type {
            pub fn lattice_height(&self, i: i64, j: i64) -> f32 {
                GlobalSamples::sample(self, i, j)
            }
        }

        impl TerrainProvider for $type {
            fn layout(&self) -> &TerrainLayout {
                &self.layout
            }

            fn generator_version(&self) -> u32 {
                Self::GENERATOR_VERSION
            }

            fn generator_params_hash(&self) -> u64 {
                self.params_hash
            }

            fn request(&mut self, rect: SampleRect) -> Result<(), RequestError> {
                self.queue.push(&self.layout, rect)
            }

            fn poll(&mut self) -> Option<Chunk> {
                self.queue.pop().map(|coord| self.chunk(coord))
            }

            fn height_at(&self, x: f64, z: f64) -> Option<f32> {
                surface_at(self, x, z)
            }
        }
    };
}

#[derive(Clone, Debug)]
pub struct FlatTerrain {
    layout: TerrainLayout,
    height: f32,
    params_hash: u64,
    queue: RequestQueue,
}

impl FlatTerrain {
    pub const GENERATOR_VERSION: u32 = 1;

    pub fn new(height: f32) -> Result<Self, StandInError> {
        Self::with_grid(
            height,
            TerrainLayout::STANDIN_CELLS,
            TerrainLayout::STANDIN_SPACING,
        )
    }

    pub fn with_grid(height: f32, cells: u32, spacing: f32) -> Result<Self, StandInError> {
        let layout = standin_layout(
            cells,
            spacing,
            height,
            height,
            Production::Seeded { seed: 0 },
        )?;
        let mut hasher = Fnv1a64::new();
        hasher.write(b"FLAT");
        hasher.write_f32(height);
        hasher.write_u32(cells);
        hasher.write_f32(spacing);
        Ok(Self {
            layout,
            height,
            params_hash: hasher.finish(),
            queue: RequestQueue::default(),
        })
    }

    pub fn height(&self) -> f32 {
        self.height
    }

    pub fn chunk(&self, coord: ChunkCoord) -> Chunk {
        generate(self, coord)
    }
}

impl GlobalSamples for FlatTerrain {
    fn layout(&self) -> &TerrainLayout {
        &self.layout
    }

    fn sample(&self, _i: i64, _j: i64) -> f32 {
        self.height
    }
}

terrain_provider_via_samples!(FlatTerrain);

#[derive(Clone, Debug)]
pub struct TiledTerrain {
    layout: TerrainLayout,
    seed: u64,
    period_chunks: u32,
    octaves: [Octave; 4],
    params_hash: u64,
    queue: RequestQueue,
}

impl TiledTerrain {
    pub const GENERATOR_VERSION: u32 = 1;

    pub fn new(seed: u64, period_chunks: u32) -> Result<Self, StandInError> {
        Self::with_grid(
            seed,
            period_chunks,
            TerrainLayout::STANDIN_CELLS,
            TerrainLayout::STANDIN_SPACING,
        )
    }

    pub fn with_grid(
        seed: u64,
        period_chunks: u32,
        cells: u32,
        spacing: f32,
    ) -> Result<Self, StandInError> {
        let period_samples = i64::from(period_chunks) * i64::from(cells);
        if period_samples == 0 || TILED_CELLS.iter().any(|&cell| period_samples % cell != 0) {
            return Err(StandInError::Period {
                period_chunks,
                cells,
            });
        }
        let octaves = octaves(&TILED_CELLS, spacing, Some(period_samples));
        let bound = relief_bound(&octaves);
        let layout = standin_layout(cells, spacing, -bound, bound, Production::Seeded { seed })?;
        let params_hash = params_hash(b"TILE", seed, period_chunks, &layout, &octaves);
        Ok(Self {
            layout,
            seed,
            period_chunks,
            octaves,
            params_hash,
            queue: RequestQueue::default(),
        })
    }

    pub fn seed(&self) -> u64 {
        self.seed
    }

    pub fn period_chunks(&self) -> u32 {
        self.period_chunks
    }

    pub fn relief_bound(&self) -> f32 {
        self.layout.max_height
    }

    pub fn slope_bound_tan(&self) -> f64 {
        slope_bound_tan_sq(self.octaves.len()).sqrt()
    }

    pub fn chunk(&self, coord: ChunkCoord) -> Chunk {
        generate(self, coord)
    }
}

impl GlobalSamples for TiledTerrain {
    fn layout(&self) -> &TerrainLayout {
        &self.layout
    }

    fn sample(&self, i: i64, j: i64) -> f32 {
        fbm(self.seed, &self.octaves, i, j) as f32
    }
}

terrain_provider_via_samples!(TiledTerrain);

#[derive(Clone, Debug)]
pub struct SeededTerrain {
    layout: TerrainLayout,
    seed: u64,
    octaves: [Octave; 4],
    params_hash: u64,
    queue: RequestQueue,
}

impl SeededTerrain {
    pub const GENERATOR_VERSION: u32 = 1;

    pub fn new(seed: u64) -> Result<Self, StandInError> {
        Self::with_grid(
            seed,
            TerrainLayout::STANDIN_CELLS,
            TerrainLayout::STANDIN_SPACING,
        )
    }

    pub fn with_grid(seed: u64, cells: u32, spacing: f32) -> Result<Self, StandInError> {
        let octaves = octaves(&SEEDED_CELLS, spacing, None);
        let bound = relief_bound(&octaves);
        let layout = standin_layout(cells, spacing, -bound, bound, Production::Seeded { seed })?;
        let params_hash = params_hash(b"SEED", seed, 0, &layout, &octaves);
        Ok(Self {
            layout,
            seed,
            octaves,
            params_hash,
            queue: RequestQueue::default(),
        })
    }

    pub fn seed(&self) -> u64 {
        self.seed
    }

    pub fn relief_bound(&self) -> f32 {
        self.layout.max_height
    }

    pub fn slope_bound_tan(&self) -> f64 {
        slope_bound_tan_sq(self.octaves.len()).sqrt()
    }

    pub fn chunk(&self, coord: ChunkCoord) -> Chunk {
        generate(self, coord)
    }
}

impl GlobalSamples for SeededTerrain {
    fn layout(&self) -> &TerrainLayout {
        &self.layout
    }

    fn sample(&self, i: i64, j: i64) -> f32 {
        fbm(self.seed, &self.octaves, i, j) as f32
    }
}

terrain_provider_via_samples!(SeededTerrain);
