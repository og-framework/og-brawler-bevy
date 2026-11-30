// SPDX-License-Identifier: MPL-2.0
// docs/TerrainProviderContract.md

#![forbid(unsafe_code)]

mod chunk;
mod fnv;
mod layout;
mod manifest;
mod noise;
mod provider;
mod standin;

pub use chunk::{
    CHUNK_MAGIC_F32, CHUNK_MAGIC_U16, CONTENT_HASH_VERSION, Chunk, ChunkError, HOLES_MAGIC,
    HeightSamples, Tile, decode_u16,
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
pub use standin::{FlatTerrain, MAX_SLOPE_DEGREES, SeededTerrain, StandInError, TiledTerrain};
