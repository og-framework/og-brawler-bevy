// SPDX-License-Identifier: MPL-2.0
// docs/TerrainProviderContract.md

use std::collections::VecDeque;

use crate::chunk::Chunk;
use crate::layout::{ChunkCoord, SampleRect, TerrainLayout};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum RequestError {
    NotAChunkRect(SampleRect),
}

pub trait TerrainProvider {
    fn layout(&self) -> &TerrainLayout;
    fn generator_version(&self) -> u32;
    fn generator_params_hash(&self) -> u64;
    fn request(&mut self, rect: SampleRect) -> Result<(), RequestError>;
    fn poll(&mut self) -> Option<Chunk>;
    fn height_at(&self, x: f64, z: f64) -> Option<f32>;
}

#[derive(Clone, Debug, Default)]
pub(crate) struct RequestQueue {
    pending: VecDeque<ChunkCoord>,
}

impl RequestQueue {
    pub(crate) fn push(
        &mut self,
        layout: &TerrainLayout,
        rect: SampleRect,
    ) -> Result<(), RequestError> {
        let coord = layout
            .chunk_of_rect(rect)
            .ok_or(RequestError::NotAChunkRect(rect))?;
        self.pending.push_back(coord);
        Ok(())
    }

    pub(crate) fn pop(&mut self) -> Option<ChunkCoord> {
        self.pending.pop_front()
    }
}
