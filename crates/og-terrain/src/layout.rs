// SPDX-License-Identifier: MPL-2.0
// docs/TerrainProviderContract.md

#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, PartialOrd, Ord)]
pub struct ChunkCoord {
    pub cx: i32,
    pub cz: i32,
}

impl ChunkCoord {
    pub const ORIGIN: ChunkCoord = ChunkCoord { cx: 0, cz: 0 };

    pub const fn new(cx: i32, cz: i32) -> Self {
        Self { cx, cz }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub struct SampleRect {
    pub i0: i64,
    pub j0: i64,
    pub cols: u32,
    pub rows: u32,
}

impl SampleRect {
    pub const fn new(i0: i64, j0: i64, cols: u32, rows: u32) -> Self {
        Self { i0, j0, cols, rows }
    }

    pub fn sample_count(&self) -> usize {
        self.cols as usize * self.rows as usize
    }

    pub fn contains(&self, i: i64, j: i64) -> bool {
        i >= self.i0
            && j >= self.j0
            && i < self.i0 + i64::from(self.cols)
            && j < self.j0 + i64::from(self.rows)
    }

    pub fn contains_rect(&self, other: &SampleRect) -> bool {
        other.cols > 0
            && other.rows > 0
            && self.contains(other.i0, other.j0)
            && self.contains(
                other.i0 + i64::from(other.cols) - 1,
                other.j0 + i64::from(other.rows) - 1,
            )
    }
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum HeightEncoding {
    F32,
    U16 { scale: f64, offset: f64 },
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Production {
    Seeded { seed: u64 },
    Data,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Diagonal {
    I0J0ToI1J1,
    I1J0ToI0J1,
}

pub const TRIANGULATION_DIAGONAL: Diagonal = Diagonal::I0J0ToI1J1;

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum LayoutError {
    NoCells,
    TooManyCells(u32),
    BadSpacing(f32),
    BadOrigin { x: f64, z: f64 },
    BadBounds { min: f32, max: f32 },
    BadEncoding(HeightEncoding),
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct TerrainLayout {
    pub cells_per_chunk: u32,
    pub spacing: f32,
    pub origin_x: f64,
    pub origin_z: f64,
    pub min_height: f32,
    pub max_height: f32,
    pub encoding: HeightEncoding,
    pub production: Production,
}

impl TerrainLayout {
    pub const STANDIN_CELLS: u32 = 64;
    pub const STANDIN_SPACING: f32 = 1.0;
    pub const MAX_CELLS: u32 = 4096;

    pub fn standin(min_height: f32, max_height: f32, production: Production) -> Self {
        Self {
            cells_per_chunk: Self::STANDIN_CELLS,
            spacing: Self::STANDIN_SPACING,
            origin_x: 0.0,
            origin_z: 0.0,
            min_height,
            max_height,
            encoding: HeightEncoding::F32,
            production,
        }
    }

    pub fn validate(&self) -> Result<(), LayoutError> {
        if self.cells_per_chunk == 0 {
            return Err(LayoutError::NoCells);
        }
        if self.cells_per_chunk > Self::MAX_CELLS {
            return Err(LayoutError::TooManyCells(self.cells_per_chunk));
        }
        if !(self.spacing.is_finite() && self.spacing > 0.0) {
            return Err(LayoutError::BadSpacing(self.spacing));
        }
        if !(self.origin_x.is_finite() && self.origin_z.is_finite()) {
            return Err(LayoutError::BadOrigin {
                x: self.origin_x,
                z: self.origin_z,
            });
        }
        if !(self.min_height.is_finite()
            && self.max_height.is_finite()
            && self.min_height <= self.max_height)
        {
            return Err(LayoutError::BadBounds {
                min: self.min_height,
                max: self.max_height,
            });
        }
        if let HeightEncoding::U16 { scale, offset } = self.encoding
            && !(scale.is_finite() && scale > 0.0 && offset.is_finite())
        {
            return Err(LayoutError::BadEncoding(self.encoding));
        }
        Ok(())
    }

    pub fn samples_per_side(&self) -> u32 {
        self.cells_per_chunk + 1
    }

    pub fn samples_per_chunk(&self) -> usize {
        let side = self.samples_per_side() as usize;
        side * side
    }

    pub fn chunk_metres(&self) -> f64 {
        f64::from(self.cells_per_chunk) * f64::from(self.spacing)
    }

    pub fn chunk_rect(&self, coord: ChunkCoord) -> SampleRect {
        let n = i64::from(self.cells_per_chunk);
        SampleRect {
            i0: i64::from(coord.cx) * n,
            j0: i64::from(coord.cz) * n,
            cols: self.samples_per_side(),
            rows: self.samples_per_side(),
        }
    }

    pub fn chunk_of_rect(&self, rect: SampleRect) -> Option<ChunkCoord> {
        let n = i64::from(self.cells_per_chunk);
        if rect.cols != self.samples_per_side()
            || rect.rows != self.samples_per_side()
            || rect.i0.rem_euclid(n) != 0
            || rect.j0.rem_euclid(n) != 0
        {
            return None;
        }
        let cx = i32::try_from(rect.i0.div_euclid(n)).ok()?;
        let cz = i32::try_from(rect.j0.div_euclid(n)).ok()?;
        Some(ChunkCoord { cx, cz })
    }

    pub fn sample_x(&self, i: i64) -> f64 {
        self.origin_x + i as f64 * f64::from(self.spacing)
    }

    pub fn sample_z(&self, j: i64) -> f64 {
        self.origin_z + j as f64 * f64::from(self.spacing)
    }

    pub fn chunk_containing(&self, x: f64, z: f64) -> Option<ChunkCoord> {
        let size = self.chunk_metres();
        let cx = ((x - self.origin_x) / size).floor();
        let cz = ((z - self.origin_z) / size).floor();
        if !(cx.is_finite() && cz.is_finite())
            || cx < f64::from(i32::MIN)
            || cx > f64::from(i32::MAX)
            || cz < f64::from(i32::MIN)
            || cz > f64::from(i32::MAX)
        {
            return None;
        }
        Some(ChunkCoord {
            cx: cx as i32,
            cz: cz as i32,
        })
    }
}
