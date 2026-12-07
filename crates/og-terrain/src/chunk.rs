// SPDX-License-Identifier: MPL-2.0
// docs/TerrainProviderContract.md

use crate::fnv::Fnv1a64;
use crate::layout::{ChunkCoord, HeightEncoding, SampleRect, TerrainLayout};

pub const CHUNK_MAGIC_F32: [u8; 4] = *b"OGTC";
pub const CHUNK_MAGIC_U16: [u8; 4] = *b"OGTU";
pub const HOLES_MAGIC: [u8; 4] = *b"HOLE";
pub const CONTENT_HASH_VERSION: u32 = 1;

pub fn decode_u16(scale: f64, offset: f64, raw: u16) -> f32 {
    (offset + scale * f64::from(raw)) as f32
}

#[derive(Clone, Debug, PartialEq)]
pub enum HeightSamples {
    F32(Vec<f32>),
    U16 {
        scale: f64,
        offset: f64,
        raw: Vec<u16>,
    },
}

impl HeightSamples {
    pub fn len(&self) -> usize {
        match self {
            HeightSamples::F32(heights) => heights.len(),
            HeightSamples::U16 { raw, .. } => raw.len(),
        }
    }

    pub fn is_empty(&self) -> bool {
        self.len() == 0
    }

    pub fn encoding(&self) -> HeightEncoding {
        match self {
            HeightSamples::F32(_) => HeightEncoding::F32,
            HeightSamples::U16 { scale, offset, .. } => HeightEncoding::U16 {
                scale: *scale,
                offset: *offset,
            },
        }
    }

    pub fn height(&self, index: usize) -> f32 {
        match self {
            HeightSamples::F32(heights) => heights[index],
            HeightSamples::U16 { scale, offset, raw } => decode_u16(*scale, *offset, raw[index]),
        }
    }

    pub fn to_f32(&self) -> HeightSamples {
        match self {
            HeightSamples::F32(heights) => HeightSamples::F32(heights.clone()),
            HeightSamples::U16 { scale, offset, raw } => HeightSamples::F32(
                raw.iter()
                    .map(|&u| decode_u16(*scale, *offset, u))
                    .collect(),
            ),
        }
    }

    fn gather(&self, indices: impl Iterator<Item = usize>) -> HeightSamples {
        match self {
            HeightSamples::F32(heights) => {
                HeightSamples::F32(indices.map(|index| heights[index]).collect())
            }
            HeightSamples::U16 { scale, offset, raw } => HeightSamples::U16 {
                scale: *scale,
                offset: *offset,
                raw: indices.map(|index| raw[index]).collect(),
            },
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ChunkError {
    SampleCount {
        expected: usize,
        actual: usize,
    },
    HoleCount {
        expected: usize,
        actual: usize,
    },
    RectOutside {
        source: SampleRect,
        wanted: SampleRect,
    },
    EmptyRect(SampleRect),
    NoCells,
}

fn check_counts(
    samples: &HeightSamples,
    holes: &[bool],
    expected: usize,
) -> Result<(), ChunkError> {
    if samples.len() != expected {
        return Err(ChunkError::SampleCount {
            expected,
            actual: samples.len(),
        });
    }
    if !holes.is_empty() && holes.len() != expected {
        return Err(ChunkError::HoleCount {
            expected,
            actual: holes.len(),
        });
    }
    Ok(())
}

#[derive(Clone, Debug, PartialEq)]
pub struct Tile {
    pub rect: SampleRect,
    pub samples: HeightSamples,
    pub holes: Vec<bool>,
}

impl Tile {
    pub fn new(
        rect: SampleRect,
        samples: HeightSamples,
        holes: Vec<bool>,
    ) -> Result<Self, ChunkError> {
        if rect.cols == 0 || rect.rows == 0 {
            return Err(ChunkError::EmptyRect(rect));
        }
        check_counts(&samples, &holes, rect.sample_count())?;
        Ok(Self {
            rect,
            samples,
            holes,
        })
    }

    pub fn index(&self, i: i64, j: i64) -> Option<usize> {
        if !self.rect.contains(i, j) {
            return None;
        }
        let local_i = (i - self.rect.i0) as usize;
        let local_j = (j - self.rect.j0) as usize;
        Some(local_j * self.rect.cols as usize + local_i)
    }

    pub fn height(&self, i: i64, j: i64) -> Option<f32> {
        self.index(i, j).map(|index| self.samples.height(index))
    }

    pub fn cut(&self, wanted: SampleRect) -> Result<Tile, ChunkError> {
        if wanted.cols == 0 || wanted.rows == 0 {
            return Err(ChunkError::EmptyRect(wanted));
        }
        if !self.rect.contains_rect(&wanted) {
            return Err(ChunkError::RectOutside {
                source: self.rect,
                wanted,
            });
        }
        let first = (wanted.i0 - self.rect.i0) as usize;
        let top = (wanted.j0 - self.rect.j0) as usize;
        let stride = self.rect.cols as usize;
        let cols = wanted.cols as usize;
        let indices = || {
            (0..wanted.rows as usize)
                .flat_map(move |row| (0..cols).map(move |col| (top + row) * stride + first + col))
        };
        let holes = if self.holes.is_empty() {
            Vec::new()
        } else {
            indices().map(|index| self.holes[index]).collect()
        };
        Ok(Tile {
            rect: wanted,
            samples: self.samples.gather(indices()),
            holes,
        })
    }
}

#[derive(Clone, Debug, PartialEq)]
pub struct Chunk {
    pub coord: ChunkCoord,
    pub cells: u32,
    pub spacing: f32,
    pub samples: HeightSamples,
    pub holes: Vec<bool>,
}

impl Chunk {
    pub fn new(
        coord: ChunkCoord,
        cells: u32,
        spacing: f32,
        samples: HeightSamples,
        holes: Vec<bool>,
    ) -> Result<Self, ChunkError> {
        if cells == 0 {
            return Err(ChunkError::NoCells);
        }
        let side = cells as usize + 1;
        check_counts(&samples, &holes, side * side)?;
        Ok(Self {
            coord,
            cells,
            spacing,
            samples,
            holes,
        })
    }

    pub fn cut_from(
        layout: &TerrainLayout,
        coord: ChunkCoord,
        tile: &Tile,
    ) -> Result<Self, ChunkError> {
        let cut = tile.cut(layout.chunk_rect(coord))?;
        Chunk::new(
            coord,
            layout.cells_per_chunk,
            layout.spacing,
            cut.samples,
            cut.holes,
        )
    }

    pub fn validate(&self) -> Result<(), ChunkError> {
        if self.cells == 0 {
            return Err(ChunkError::NoCells);
        }
        check_counts(&self.samples, &self.holes, self.sample_count())
    }

    pub fn samples_per_side(&self) -> u32 {
        self.cells + 1
    }

    pub fn sample_count(&self) -> usize {
        let side = self.samples_per_side() as usize;
        side * side
    }

    pub fn index(&self, i: u32, j: u32) -> usize {
        j as usize * self.samples_per_side() as usize + i as usize
    }

    pub fn height(&self, i: u32, j: u32) -> f32 {
        self.samples.height(self.index(i, j))
    }

    pub fn is_hole(&self, i: u32, j: u32) -> bool {
        !self.holes.is_empty() && self.holes[self.index(i, j)]
    }

    pub fn has_holes(&self) -> bool {
        self.holes.iter().any(|&hole| hole)
    }

    pub fn to_f32(&self) -> Chunk {
        Chunk {
            coord: self.coord,
            cells: self.cells,
            spacing: self.spacing,
            samples: self.samples.to_f32(),
            holes: self.holes.clone(),
        }
    }

    pub fn content_hash(&self) -> u64 {
        let mut hasher = Fnv1a64::new();
        match &self.samples {
            HeightSamples::F32(_) => hasher.write(&CHUNK_MAGIC_F32),
            HeightSamples::U16 { .. } => hasher.write(&CHUNK_MAGIC_U16),
        }
        hasher.write_u32(CONTENT_HASH_VERSION);
        hasher.write_u32(self.cells);
        hasher.write_f32(self.spacing);
        hasher.write_i32(self.coord.cx);
        hasher.write_i32(self.coord.cz);
        match &self.samples {
            HeightSamples::F32(heights) => {
                for &height in heights {
                    hasher.write_f32(height);
                }
            }
            HeightSamples::U16 { scale, offset, raw } => {
                hasher.write_f64(*scale);
                hasher.write_f64(*offset);
                for &value in raw {
                    hasher.write_u16(value);
                }
            }
        }
        if self.has_holes() {
            hasher.write(&HOLES_MAGIC);
            for &hole in &self.holes {
                hasher.write_u8(u8::from(hole));
            }
        }
        hasher.finish()
    }

    pub fn surface_height(&self, x_cells: f64, z_cells: f64) -> Option<f32> {
        if !(x_cells.is_finite() && z_cells.is_finite()) {
            return None;
        }
        let limit = f64::from(self.cells);
        if x_cells < 0.0 || z_cells < 0.0 || x_cells > limit || z_cells > limit {
            return None;
        }
        let i = (x_cells.floor() as u32).min(self.cells - 1);
        let j = (z_cells.floor() as u32).min(self.cells - 1);
        let x_frac = x_cells - f64::from(i);
        let z_frac = z_cells - f64::from(j);
        let third = if z_frac >= x_frac {
            (i, j + 1)
        } else {
            (i + 1, j)
        };
        if self.is_hole(i, j) || self.is_hole(i + 1, j + 1) || self.is_hole(third.0, third.1) {
            return None;
        }
        Some(triangle_height(
            [
                self.height(i, j),
                self.height(i + 1, j),
                self.height(i, j + 1),
                self.height(i + 1, j + 1),
            ],
            x_frac,
            z_frac,
        ))
    }
}

pub(crate) fn triangle_height(corners: [f32; 4], x_frac: f64, z_frac: f64) -> f32 {
    let [h00, h10, h01, h11] = corners.map(f64::from);
    let height = if z_frac >= x_frac {
        h00 + z_frac * (h01 - h00) + x_frac * (h11 - h01)
    } else {
        h00 + z_frac * (h11 - h10) + x_frac * (h10 - h00)
    };
    height as f32
}
