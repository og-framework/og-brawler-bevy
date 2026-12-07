// SPDX-License-Identifier: MPL-2.0
// docs/TerrainProviderContract.md

use std::fmt;
use std::mem;
use std::panic;
use std::sync::Arc;
use std::sync::mpsc::{self, Receiver, Sender, TryRecvError};
use std::thread::{self, JoinHandle};

use crate::chunk::{Chunk, HeightSamples};
use crate::layout::{ChunkCoord, HeightEncoding, LayoutError, SampleRect, TerrainLayout};
use crate::provider::{RequestError, RequestQueue, TerrainProvider};

pub type HeightFn = dyn Fn(f64, f64) -> f32 + Send + Sync;

pub const SAMPLED_WORKER_THREAD_NAME: &str = "og-terrain-sampled";

const LATTICE_INDEX_LIMIT: f64 = 4.0e18;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Evaluation {
    OnPoll,
    WorkerThread,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum SampledError {
    Layout(LayoutError),
    Encoding(HeightEncoding),
    WorkerSpawn(std::io::ErrorKind),
}

pub struct SampledTerrain {
    layout: TerrainLayout,
    generator_version: u32,
    generator_params_hash: u64,
    height: Arc<HeightFn>,
    source: Source,
}

enum Source {
    OnPoll(RequestQueue),
    Worker(Worker),
}

struct Worker {
    requests: Option<Sender<ChunkCoord>>,
    chunks: Receiver<Chunk>,
    thread: Option<JoinHandle<()>>,
}

fn sample_chunk(layout: &TerrainLayout, height: &HeightFn, coord: ChunkCoord) -> Chunk {
    let rect = layout.chunk_rect(coord);
    let mut heights = Vec::with_capacity(rect.sample_count());
    for j in 0..i64::from(rect.rows) {
        let z = layout.sample_z(rect.j0 + j);
        for i in 0..i64::from(rect.cols) {
            heights.push(height(layout.sample_x(rect.i0 + i), z));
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

impl Worker {
    fn spawn(layout: TerrainLayout, height: Arc<HeightFn>) -> std::io::Result<Self> {
        let (request_sender, request_receiver) = mpsc::channel::<ChunkCoord>();
        let (chunk_sender, chunk_receiver) = mpsc::channel::<Chunk>();
        let thread = thread::Builder::new()
            .name(SAMPLED_WORKER_THREAD_NAME.to_owned())
            .spawn(move || {
                for coord in request_receiver {
                    let chunk = sample_chunk(&layout, height.as_ref(), coord);
                    if chunk_sender.send(chunk).is_err() {
                        break;
                    }
                }
            })?;
        Ok(Self {
            requests: Some(request_sender),
            chunks: chunk_receiver,
            thread: Some(thread),
        })
    }

    fn send(&self, coord: ChunkCoord) {
        if let Some(requests) = &self.requests {
            let _ = requests.send(coord);
        }
    }

    fn poll(&mut self) -> Option<Chunk> {
        match self.chunks.try_recv() {
            Ok(chunk) => Some(chunk),
            Err(TryRecvError::Empty) => None,
            Err(TryRecvError::Disconnected) => {
                if let Some(thread) = self.thread.take()
                    && let Err(payload) = thread.join()
                {
                    panic::resume_unwind(payload);
                }
                None
            }
        }
    }
}

impl Drop for Worker {
    fn drop(&mut self) {
        self.requests = None;
        drop(mem::replace(&mut self.chunks, mpsc::channel().1));
        if let Some(thread) = self.thread.take() {
            let _ = thread.join();
        }
    }
}

impl SampledTerrain {
    pub fn new<F>(
        layout: TerrainLayout,
        generator_version: u32,
        generator_params_hash: u64,
        evaluation: Evaluation,
        height: F,
    ) -> Result<Self, SampledError>
    where
        F: Fn(f64, f64) -> f32 + Send + Sync + 'static,
    {
        layout.validate().map_err(SampledError::Layout)?;
        if layout.encoding != HeightEncoding::F32 {
            return Err(SampledError::Encoding(layout.encoding));
        }
        let height: Arc<HeightFn> = Arc::new(height);
        let source = match evaluation {
            Evaluation::OnPoll => Source::OnPoll(RequestQueue::default()),
            Evaluation::WorkerThread => Source::Worker(
                Worker::spawn(layout, Arc::clone(&height))
                    .map_err(|error| SampledError::WorkerSpawn(error.kind()))?,
            ),
        };
        Ok(Self {
            layout,
            generator_version,
            generator_params_hash,
            height,
            source,
        })
    }

    pub fn evaluation(&self) -> Evaluation {
        match self.source {
            Source::OnPoll(_) => Evaluation::OnPoll,
            Source::Worker(_) => Evaluation::WorkerThread,
        }
    }

    pub fn chunk(&self, coord: ChunkCoord) -> Chunk {
        sample_chunk(&self.layout, self.height.as_ref(), coord)
    }

    pub fn lattice_height(&self, i: i64, j: i64) -> f32 {
        (self.height)(self.layout.sample_x(i), self.layout.sample_z(j))
    }
}

impl TerrainProvider for SampledTerrain {
    fn layout(&self) -> &TerrainLayout {
        &self.layout
    }

    fn generator_version(&self) -> u32 {
        self.generator_version
    }

    fn generator_params_hash(&self) -> u64 {
        self.generator_params_hash
    }

    fn request(&mut self, rect: SampleRect) -> Result<(), RequestError> {
        match &mut self.source {
            Source::OnPoll(queue) => queue.push(&self.layout, rect),
            Source::Worker(worker) => {
                let coord = self
                    .layout
                    .chunk_of_rect(rect)
                    .ok_or(RequestError::NotAChunkRect(rect))?;
                worker.send(coord);
                Ok(())
            }
        }
    }

    fn poll(&mut self) -> Option<Chunk> {
        match &mut self.source {
            Source::OnPoll(queue) => queue
                .pop()
                .map(|coord| sample_chunk(&self.layout, self.height.as_ref(), coord)),
            Source::Worker(worker) => worker.poll(),
        }
    }

    fn height_at(&self, x: f64, z: f64) -> Option<f32> {
        let spacing = f64::from(self.layout.spacing);
        let fx = (x - self.layout.origin_x) / spacing;
        let fz = (z - self.layout.origin_z) / spacing;
        if !(fx.is_finite() && fz.is_finite())
            || fx.abs() > LATTICE_INDEX_LIMIT
            || fz.abs() > LATTICE_INDEX_LIMIT
        {
            return None;
        }
        let (ix, iz) = (fx.floor(), fz.floor());
        let (i, j) = (ix as i64, iz as i64);
        let cell = Chunk::new(
            ChunkCoord::ORIGIN,
            1,
            self.layout.spacing,
            HeightSamples::F32(vec![
                self.lattice_height(i, j),
                self.lattice_height(i + 1, j),
                self.lattice_height(i, j + 1),
                self.lattice_height(i + 1, j + 1),
            ]),
            Vec::new(),
        )
        .ok()?;
        cell.surface_height(fx - ix, fz - iz)
    }
}

impl fmt::Debug for SampledTerrain {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.debug_struct("SampledTerrain")
            .field("layout", &self.layout)
            .field("generator_version", &self.generator_version)
            .field("generator_params_hash", &self.generator_params_hash)
            .field("evaluation", &self.evaluation())
            .finish_non_exhaustive()
    }
}
