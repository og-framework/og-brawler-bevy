// SPDX-License-Identifier: BUSL-1.1
// docs/Standin-rationale.md

use std::collections::VecDeque;
use std::sync::Arc;
use std::sync::atomic::{AtomicBool, Ordering};
use std::time::{Duration, Instant};

use og_terrain::{Chunk, RequestError, SampleRect, TerrainLayout, TerrainProvider};

const LOG_TARGET: &str = "standin";

pub struct DelayedTerrain<P> {
    inner: P,
    delay: Duration,
    armed: Arc<AtomicBool>,
    held: VecDeque<(Instant, Instant, Chunk)>,
}

impl<P: TerrainProvider> DelayedTerrain<P> {
    pub fn new(inner: P, delay: Duration, armed: Arc<AtomicBool>) -> DelayedTerrain<P> {
        DelayedTerrain {
            inner,
            delay,
            armed,
            held: VecDeque::new(),
        }
    }
}

impl<P: TerrainProvider> TerrainProvider for DelayedTerrain<P> {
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
        let now = Instant::now();
        while let Some(chunk) = self.inner.poll() {
            let delay = if self.armed.load(Ordering::Relaxed) {
                self.delay
            } else {
                Duration::ZERO
            };
            self.held.push_back((now, now + delay, chunk));
        }
        let ready = self.held.front().is_some_and(|(_, at, _)| *at <= now);
        if !ready {
            return None;
        }
        let (since, _, chunk) = self.held.pop_front()?;
        if !since.elapsed().is_zero() {
            log::info!(
                target: LOG_TARGET,
                "[Standin.ProviderDelay] released coord={},{} held={:.3}s",
                chunk.coord.cx,
                chunk.coord.cz,
                since.elapsed().as_secs_f64()
            );
        }
        Some(chunk)
    }

    fn height_at(&self, x: f64, z: f64) -> Option<f32> {
        self.inner.height_at(x, z)
    }
}

#[cfg(test)]
mod tests {
    use og_terrain::{ChunkCoord, FlatTerrain};

    use super::*;

    #[test]
    fn chunks_requested_after_arming_wait_the_delay_and_keep_their_order() {
        let armed = Arc::new(AtomicBool::new(false));
        let mut delayed = DelayedTerrain::new(
            FlatTerrain::new(1.0).unwrap(),
            Duration::from_millis(200),
            armed.clone(),
        );
        let layout = *delayed.layout();
        delayed
            .request(layout.chunk_rect(ChunkCoord::new(0, 0)))
            .unwrap();
        assert_eq!(
            delayed.poll().map(|chunk| chunk.coord),
            Some(ChunkCoord::new(0, 0))
        );
        armed.store(true, Ordering::Relaxed);
        delayed
            .request(layout.chunk_rect(ChunkCoord::new(1, 0)))
            .unwrap();
        delayed
            .request(layout.chunk_rect(ChunkCoord::new(2, 0)))
            .unwrap();
        let start = Instant::now();
        assert!(delayed.poll().is_none());
        let mut got = Vec::new();
        while got.len() < 2 && start.elapsed() < Duration::from_secs(5) {
            if let Some(chunk) = delayed.poll() {
                got.push((chunk.coord, start.elapsed()));
            }
        }
        assert_eq!(
            got.iter().map(|(coord, _)| *coord).collect::<Vec<_>>(),
            [ChunkCoord::new(1, 0), ChunkCoord::new(2, 0)]
        );
        assert!(got[0].1 >= Duration::from_millis(200));
        assert_eq!(delayed.height_at(3.0, 4.0), Some(1.0));
    }
}
