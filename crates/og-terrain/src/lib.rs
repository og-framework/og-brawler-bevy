// SPDX-License-Identifier: MPL-2.0
// docs/TerrainProviderContract.md

#![forbid(unsafe_code)]

mod chunk;
mod conformance;
mod fnv;
mod layout;
mod manifest;
mod noise;
mod provider;
mod sampled;
mod standin;

pub use chunk::{
    CHUNK_MAGIC_F32, CHUNK_MAGIC_U16, CONTENT_HASH_VERSION, Chunk, ChunkError, HOLES_MAGIC,
    HeightSamples, Tile, decode_u16,
};
pub use conformance::{
    ChunkBlock, ConformanceError, ConformanceFailure, ConformanceReport, ConformanceSpec,
    DEFAULT_CONFORMANCE_TIMEOUT, DiagonalDifference, EdgeAxis, EdgeMismatch, GoldenChunk,
    SLOPE_BIN_DEGREES, SLOPE_BINS, SlopeHistogram, check_conformance, diagonal_difference,
    fetch_block, fetch_chunks, shared_edge_mismatches, slope_histogram,
};
pub use fnv::{FNV_OFFSET_BASIS, FNV_PRIME, Fnv1a64, fnv1a64};
pub use layout::{
    ChunkCoord, Diagonal, HeightEncoding, LayoutError, Production, SampleRect,
    TRIANGULATION_DIAGONAL, TerrainLayout,
};
pub use manifest::{
    MANIFEST_MAGIC, MANIFEST_VERSION, ManifestError, MatchArea, SlotScheme, WORLD_IDENTITY_LANES,
    WorldManifest,
};
pub use provider::{RequestError, TerrainProvider};
pub use sampled::{Evaluation, HeightFn, SAMPLED_WORKER_THREAD_NAME, SampledError, SampledTerrain};
pub use standin::{FlatTerrain, MAX_SLOPE_DEGREES, SeededTerrain, StandInError, TiledTerrain};
