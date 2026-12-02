// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCrates-rationale.md

use core::mem::size_of;
use core::ptr::null;

use og_brawler_sys as sys;
use og_terrain::{Chunk, ChunkCoord, HeightEncoding, HeightSamples, SampleRect, WorldManifest};
use static_assertions::{assert_eq_size, assert_impl_all};

use crate::error::{Error, Result, check};
use crate::ready;

/// A streamed-terrain world: version 0's `ogb_world_manifest`, filled from og-terrain's `WorldManifest`.
#[derive(Debug, Clone, Copy)]
pub struct WorldConfig {
    raw: sys::ogb_world_manifest,
}

assert_impl_all!(WorldConfig: Send, Sync);
assert_eq_size!(bool, u8);

impl WorldConfig {
    /// The world `manifest` describes, with the library's policy defaults; the library refuses what it cannot run.
    pub fn from_manifest(manifest: &WorldManifest) -> Result<WorldConfig> {
        ready()?;
        let mut raw = sys::ogb_world_manifest::default();
        check(unsafe { sys::ogb_world_manifest_init(&mut raw) })?;
        let layout = &manifest.layout;
        raw.anchor = manifest.anchor;
        raw.lattice_origin_x = layout.origin_x;
        raw.lattice_origin_z = layout.origin_z;
        raw.spacing = layout.spacing;
        raw.cells_per_chunk = layout.cells_per_chunk;
        raw.min_height = layout.min_height;
        raw.max_height = layout.max_height;
        match layout.encoding {
            HeightEncoding::F32 => {
                raw.height_encoding = sys::OGB_HEIGHTS_F32;
                raw.u16_scale = 0.0;
                raw.u16_offset = 0.0;
            }
            HeightEncoding::U16 { scale, offset } => {
                raw.height_encoding = sys::OGB_HEIGHTS_U16;
                raw.u16_scale = scale;
                raw.u16_offset = offset;
            }
        }
        raw.grid_k = manifest.slots.grid_k;
        raw.bodies_per_slot = manifest.slots.bodies_per_slot;
        raw.provider_identity = manifest.identity();
        let config = WorldConfig { raw };
        config.identity()?;
        Ok(config)
    }

    /// The kill plane's distance below the world's minimum height, metres; used when the peer config sets no plane.
    #[must_use]
    pub fn kill_plane_margin(mut self, metres: f32) -> WorldConfig {
        self.raw.kill_plane_margin = metres;
        self
    }

    /// The client lead, in ticks, that the guard distance G covers.
    #[must_use]
    pub fn client_lead_ticks(mut self, ticks: u32) -> WorldConfig {
        self.raw.client_lead_ticks = ticks;
        self
    }

    /// The input delay, in ticks, that the guard distance G covers.
    #[must_use]
    pub fn input_delay_ticks(mut self, ticks: u32) -> WorldConfig {
        self.raw.input_delay_ticks = ticks;
        self
    }

    /// The margin, in ticks, that the guard distance G adds.
    #[must_use]
    pub fn margin_ticks(mut self, ticks: u32) -> WorldConfig {
        self.raw.margin_ticks = ticks;
        self
    }

    /// The world's 32-byte identity, which the peer mixes into og-net's build identity.
    pub fn identity(&self) -> Result<[u8; 32]> {
        let mut identity = [0u8; sys::OGB_WORLD_IDENTITY_BYTES as usize];
        check(unsafe { sys::ogb_world_identity(&self.raw, identity.as_mut_ptr()) })?;
        Ok(identity)
    }

    /// The raw C struct.
    pub fn as_raw(&self) -> &sys::ogb_world_manifest {
        &self.raw
    }
}

/// A terrain chunk the peer wants offered, or has released: its coordinate and lattice rectangle.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub struct WorldChunk {
    /// The chunk's coordinate.
    pub coord: ChunkCoord,
    /// The chunk's lattice sample rectangle, for `TerrainProvider::request`.
    pub rect: SampleRect,
}

impl WorldChunk {
    pub(crate) fn from_raw(raw: &sys::ogb_world_chunk) -> WorldChunk {
        WorldChunk {
            coord: ChunkCoord::new(raw.cx, raw.cz),
            rect: SampleRect::new(raw.i0, raw.j0, raw.cols, raw.rows),
        }
    }
}

pub(crate) fn offer_of(chunk: &Chunk) -> Result<sys::ogb_world_offer> {
    chunk.validate().map_err(|_| Error::InvalidArgument)?;
    let mut offer = sys::ogb_world_offer {
        struct_size: size_of::<sys::ogb_world_offer>() as u32,
        abi_version: sys::OGB_ABI_VERSION,
        cx: chunk.coord.cx,
        cz: chunk.coord.cz,
        cells: chunk.cells,
        spacing: chunk.spacing,
        sample_count: u32::try_from(chunk.samples.len()).map_err(|_| Error::InvalidArgument)?,
        heights_f32: null(),
        heights_u16: null(),
        holes: if chunk.holes.is_empty() {
            null()
        } else {
            chunk.holes.as_ptr().cast::<u8>()
        },
        content_hash: chunk.content_hash(),
        ..Default::default()
    };
    match &chunk.samples {
        HeightSamples::F32(heights) => {
            offer.height_encoding = sys::OGB_HEIGHTS_F32;
            offer.heights_f32 = heights.as_ptr();
        }
        HeightSamples::U16 { scale, offset, raw } => {
            offer.height_encoding = sys::OGB_HEIGHTS_U16;
            offer.heights_u16 = raw.as_ptr();
            offer.u16_scale = *scale;
            offer.u16_offset = *offset;
        }
    }
    Ok(offer)
}

/// The C side's content hash of `chunk`, the one it compares an offer's hash against.
pub fn chunk_hash(chunk: &Chunk) -> Result<u64> {
    ready()?;
    let offer = offer_of(chunk)?;
    let mut hash = 0u64;
    check(unsafe { sys::ogb_world_chunk_hash(&offer, &mut hash) })?;
    Ok(hash)
}
