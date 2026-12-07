// SPDX-License-Identifier: MPL-2.0
// docs/TerrainProviderContract.md

use std::panic;
use std::thread;
use std::time::{Duration, Instant};

use crate::chunk::{Chunk, ChunkError};
use crate::layout::ChunkCoord;
use crate::provider::{RequestError, TerrainProvider};

pub const SLOPE_BIN_DEGREES: f64 = 5.0;
pub const SLOPE_BINS: usize = 18;
pub const DEFAULT_CONFORMANCE_TIMEOUT: Duration = Duration::from_secs(120);

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct ChunkBlock {
    pub min: ChunkCoord,
    pub side: u32,
}

impl ChunkBlock {
    pub const fn new(min: ChunkCoord, side: u32) -> Self {
        Self { min, side }
    }

    pub const fn around(centre: ChunkCoord, radius: u32) -> Self {
        Self {
            min: ChunkCoord::new(centre.cx - radius as i32, centre.cz - radius as i32),
            side: 2 * radius + 1,
        }
    }

    pub fn len(&self) -> usize {
        self.side as usize * self.side as usize
    }

    pub fn is_empty(&self) -> bool {
        self.side == 0
    }

    pub fn coords(&self) -> Vec<ChunkCoord> {
        let side = self.side as i32;
        (0..side)
            .flat_map(|dz| {
                (0..side).map(move |dx| ChunkCoord::new(self.min.cx + dx, self.min.cz + dz))
            })
            .collect()
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct GoldenChunk {
    pub coord: ChunkCoord,
    pub hash: u64,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct ConformanceSpec {
    pub block: ChunkBlock,
    pub golden: Option<GoldenChunk>,
    pub max_slope_degrees: Option<f64>,
    pub max_diagonal_difference: Option<f64>,
    pub timeout: Duration,
}

impl ConformanceSpec {
    pub const fn new(block: ChunkBlock) -> Self {
        Self {
            block,
            golden: None,
            max_slope_degrees: None,
            max_diagonal_difference: None,
            timeout: DEFAULT_CONFORMANCE_TIMEOUT,
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ConformanceError {
    Refused(RequestError),
    Timeout {
        received: usize,
        expected: usize,
    },
    OutOfOrder {
        expected: ChunkCoord,
        got: ChunkCoord,
    },
    Invalid {
        coord: ChunkCoord,
        error: ChunkError,
    },
    GridMismatch {
        coord: ChunkCoord,
        cells: u32,
        spacing_bits: u32,
    },
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum EdgeAxis {
    X,
    Z,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct EdgeMismatch {
    pub low: ChunkCoord,
    pub high: ChunkCoord,
    pub axis: EdgeAxis,
    pub along: u32,
    pub low_bits: u32,
    pub high_bits: u32,
    pub low_hole: bool,
    pub high_hole: bool,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct SlopeHistogram {
    pub bins: [u64; SLOPE_BINS],
    pub triangles: u64,
    pub max_degrees: f64,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct DiagonalDifference {
    pub quads: u64,
    pub max_metres: f64,
    pub at: Option<(ChunkCoord, u32, u32)>,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum ConformanceFailure {
    SharedEdge(EdgeMismatch),
    SecondInstanceDiffers {
        first: ChunkCoord,
    },
    SecondThreadDiffers {
        first: ChunkCoord,
    },
    Golden {
        coord: ChunkCoord,
        expected: u64,
        actual: u64,
    },
    OutOfBounds {
        coord: ChunkCoord,
        index: usize,
        height: f32,
    },
    SlopeAboveLimit {
        max_degrees: f64,
        limit: f64,
    },
    DiagonalAboveLimit {
        max_metres: f64,
        limit: f64,
    },
}

#[derive(Clone, Debug, PartialEq)]
pub struct ConformanceReport {
    pub block: ChunkBlock,
    pub hashes: Vec<(ChunkCoord, u64)>,
    pub edge_pairs: usize,
    pub slopes: SlopeHistogram,
    pub diagonal: DiagonalDifference,
    pub failures: Vec<ConformanceFailure>,
}

impl ConformanceReport {
    pub fn passed(&self) -> bool {
        self.failures.is_empty()
    }
}

pub fn fetch_chunks<P: TerrainProvider + ?Sized>(
    provider: &mut P,
    coords: &[ChunkCoord],
    timeout: Duration,
) -> Result<Vec<Chunk>, ConformanceError> {
    let layout = *provider.layout();
    for &coord in coords {
        provider
            .request(layout.chunk_rect(coord))
            .map_err(ConformanceError::Refused)?;
    }
    let deadline = Instant::now() + timeout;
    let mut chunks = Vec::with_capacity(coords.len());
    while chunks.len() < coords.len() {
        let Some(chunk) = provider.poll() else {
            if Instant::now() > deadline {
                return Err(ConformanceError::Timeout {
                    received: chunks.len(),
                    expected: coords.len(),
                });
            }
            thread::yield_now();
            continue;
        };
        let expected = coords[chunks.len()];
        if chunk.coord != expected {
            return Err(ConformanceError::OutOfOrder {
                expected,
                got: chunk.coord,
            });
        }
        chunk
            .validate()
            .map_err(|error| ConformanceError::Invalid {
                coord: chunk.coord,
                error,
            })?;
        if chunk.cells != layout.cells_per_chunk
            || chunk.spacing.to_bits() != layout.spacing.to_bits()
        {
            return Err(ConformanceError::GridMismatch {
                coord: chunk.coord,
                cells: chunk.cells,
                spacing_bits: chunk.spacing.to_bits(),
            });
        }
        chunks.push(chunk);
    }
    Ok(chunks)
}

pub fn fetch_block<P: TerrainProvider + ?Sized>(
    provider: &mut P,
    block: ChunkBlock,
    timeout: Duration,
) -> Result<Vec<Chunk>, ConformanceError> {
    fetch_chunks(provider, &block.coords(), timeout)
}

fn edge_mismatches_between(low: &Chunk, high: &Chunk, axis: EdgeAxis, out: &mut Vec<EdgeMismatch>) {
    let n = low.cells;
    for along in 0..=n {
        let (low_ij, high_ij) = match axis {
            EdgeAxis::X => ((n, along), (0, along)),
            EdgeAxis::Z => ((along, n), (along, 0)),
        };
        let low_bits = low.height(low_ij.0, low_ij.1).to_bits();
        let high_bits = high.height(high_ij.0, high_ij.1).to_bits();
        let low_hole = low.is_hole(low_ij.0, low_ij.1);
        let high_hole = high.is_hole(high_ij.0, high_ij.1);
        if low_bits != high_bits || low_hole != high_hole {
            out.push(EdgeMismatch {
                low: low.coord,
                high: high.coord,
                axis,
                along,
                low_bits,
                high_bits,
                low_hole,
                high_hole,
            });
        }
    }
}

pub fn shared_edge_mismatches(block: ChunkBlock, chunks: &[Chunk]) -> (usize, Vec<EdgeMismatch>) {
    assert_eq!(chunks.len(), block.len(), "one chunk per block coordinate");
    let side = block.side as usize;
    let mut pairs = 0;
    let mut mismatches = Vec::new();
    for (index, chunk) in chunks.iter().enumerate() {
        let (col, row) = (index % side, index / side);
        if col + 1 < side {
            edge_mismatches_between(chunk, &chunks[index + 1], EdgeAxis::X, &mut mismatches);
            pairs += 1;
        }
        if row + 1 < side {
            edge_mismatches_between(chunk, &chunks[index + side], EdgeAxis::Z, &mut mismatches);
            pairs += 1;
        }
    }
    (pairs, mismatches)
}

fn quad_corners(chunk: &Chunk, i: u32, j: u32) -> Option<[f64; 4]> {
    let corners = [(i, j), (i + 1, j), (i, j + 1), (i + 1, j + 1)];
    if corners.iter().any(|&(ci, cj)| chunk.is_hole(ci, cj)) {
        return None;
    }
    Some(corners.map(|(ci, cj)| f64::from(chunk.height(ci, cj))))
}

pub fn slope_histogram(chunks: &[Chunk]) -> SlopeHistogram {
    let mut histogram = SlopeHistogram {
        bins: [0; SLOPE_BINS],
        triangles: 0,
        max_degrees: 0.0,
    };
    for chunk in chunks {
        let s = f64::from(chunk.spacing);
        for j in 0..chunk.cells {
            for i in 0..chunk.cells {
                let h = |ci: u32, cj: u32| f64::from(chunk.height(ci, cj));
                let (h00, h10, h01, h11) = (h(i, j), h(i + 1, j), h(i, j + 1), h(i + 1, j + 1));
                let diagonal_hole = chunk.is_hole(i, j) || chunk.is_hole(i + 1, j + 1);
                let z_at_least_x = (chunk.is_hole(i, j + 1), (h11 - h01) / s, (h01 - h00) / s);
                let z_below_x = (chunk.is_hole(i + 1, j), (h10 - h00) / s, (h11 - h10) / s);
                for (third_hole, gx, gz) in [z_at_least_x, z_below_x] {
                    if diagonal_hole || third_hole {
                        continue;
                    }
                    let degrees = (gx * gx + gz * gz).sqrt().atan().to_degrees();
                    let bin = ((degrees / SLOPE_BIN_DEGREES) as usize).min(SLOPE_BINS - 1);
                    histogram.bins[bin] += 1;
                    histogram.triangles += 1;
                    histogram.max_degrees = histogram.max_degrees.max(degrees);
                }
            }
        }
    }
    histogram
}

pub fn diagonal_difference(chunks: &[Chunk]) -> DiagonalDifference {
    let mut result = DiagonalDifference {
        quads: 0,
        max_metres: 0.0,
        at: None,
    };
    for chunk in chunks {
        for j in 0..chunk.cells {
            for i in 0..chunk.cells {
                let Some([h00, h10, h01, h11]) = quad_corners(chunk, i, j) else {
                    continue;
                };
                let difference = ((h00 + h11) - (h10 + h01)).abs() * 0.5;
                result.quads += 1;
                if result.at.is_none() || difference > result.max_metres {
                    result.max_metres = difference;
                    result.at = Some((chunk.coord, i, j));
                }
            }
        }
    }
    result
}

fn first_difference(block: ChunkBlock, a: &[u64], b: &[u64]) -> Option<ChunkCoord> {
    block
        .coords()
        .into_iter()
        .zip(a.iter().zip(b))
        .find(|(_, (x, y))| x != y)
        .map(|(coord, _)| coord)
}

fn hashes(chunks: &[Chunk]) -> Vec<u64> {
    chunks.iter().map(Chunk::content_hash).collect()
}

pub fn check_conformance<P, F>(
    make: F,
    spec: &ConformanceSpec,
) -> Result<ConformanceReport, ConformanceError>
where
    P: TerrainProvider,
    F: Fn() -> P + Sync,
{
    let block = spec.block;
    let mut first = make();
    let chunks = fetch_block(&mut first, block, spec.timeout)?;
    let golden = match spec.golden {
        Some(golden) => Some((
            golden,
            fetch_chunks(&mut first, &[golden.coord], spec.timeout)?[0].content_hash(),
        )),
        None => None,
    };
    let first_hashes = hashes(&chunks);
    let second_hashes = hashes(&fetch_block(&mut make(), block, spec.timeout)?);
    let threaded_hashes = thread::scope(|scope| {
        scope
            .spawn(|| fetch_block(&mut make(), block, spec.timeout).map(|c| hashes(&c)))
            .join()
            .unwrap_or_else(|payload| panic::resume_unwind(payload))
    })?;

    let (edge_pairs, edge_mismatches) = shared_edge_mismatches(block, &chunks);
    let mut failures: Vec<ConformanceFailure> = edge_mismatches
        .into_iter()
        .map(ConformanceFailure::SharedEdge)
        .collect();
    if let Some(first) = first_difference(block, &first_hashes, &second_hashes) {
        failures.push(ConformanceFailure::SecondInstanceDiffers { first });
    }
    if let Some(first) = first_difference(block, &first_hashes, &threaded_hashes) {
        failures.push(ConformanceFailure::SecondThreadDiffers { first });
    }
    if let Some((golden, actual)) = golden
        && actual != golden.hash
    {
        failures.push(ConformanceFailure::Golden {
            coord: golden.coord,
            expected: golden.hash,
            actual,
        });
    }
    let layout = first.layout();
    for chunk in &chunks {
        for index in 0..chunk.sample_count() {
            let height = chunk.samples.height(index);
            if !(height.is_finite() && height >= layout.min_height && height <= layout.max_height) {
                failures.push(ConformanceFailure::OutOfBounds {
                    coord: chunk.coord,
                    index,
                    height,
                });
            }
        }
    }
    let slopes = slope_histogram(&chunks);
    if let Some(limit) = spec.max_slope_degrees
        && slopes.max_degrees > limit
    {
        failures.push(ConformanceFailure::SlopeAboveLimit {
            max_degrees: slopes.max_degrees,
            limit,
        });
    }
    let diagonal = diagonal_difference(&chunks);
    if let Some(limit) = spec.max_diagonal_difference
        && diagonal.max_metres > limit
    {
        failures.push(ConformanceFailure::DiagonalAboveLimit {
            max_metres: diagonal.max_metres,
            limit,
        });
    }
    Ok(ConformanceReport {
        block,
        hashes: block.coords().into_iter().zip(first_hashes).collect(),
        edge_pairs,
        slopes,
        diagonal,
        failures,
    })
}
