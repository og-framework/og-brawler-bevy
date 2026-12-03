// SPDX-License-Identifier: BUSL-1.1
// docs/BevyOgBrawler-rationale.md

use std::collections::BTreeSet;

use og_brawler::{Error, Peer, WorldChunk};
use og_terrain::{Chunk, ChunkCoord, TerrainProvider};

use crate::LOG_TARGET;

/// The host's terrain provider: each frame the plugin requests what the peer wants and offers what is ready.
pub struct BrawlerTerrain {
    provider: Box<dyn TerrainProvider>,
    requested: BTreeSet<ChunkCoord>,
    wanted: Vec<WorldChunk>,
    released: Vec<WorldChunk>,
    offered: u64,
    not_wanted: u64,
    render: Option<RenderQueue>,
}

/// The chunks the peer accepted and released since the renderer last took them.
#[derive(Debug, Default)]
pub(crate) struct RenderQueue {
    pub(crate) accepted: Vec<Chunk>,
    pub(crate) released: Vec<ChunkCoord>,
}

impl BrawlerTerrain {
    /// Streams terrain from `provider`, whose layout must be the peer's world's.
    pub fn new(provider: impl TerrainProvider + 'static) -> BrawlerTerrain {
        BrawlerTerrain {
            provider: Box::new(provider),
            requested: BTreeSet::new(),
            wanted: Vec::new(),
            released: Vec::new(),
            offered: 0,
            not_wanted: 0,
            render: None,
        }
    }

    pub(crate) fn render_queue(&mut self) -> &mut RenderQueue {
        self.render.get_or_insert_with(RenderQueue::default)
    }

    /// The provider.
    pub fn provider(&self) -> &dyn TerrainProvider {
        self.provider.as_ref()
    }

    /// Chunks the peer accepted so far.
    pub fn offered(&self) -> u64 {
        self.offered
    }

    /// Chunks the peer no longer wanted when they arrived.
    pub fn not_wanted(&self) -> u64 {
        self.not_wanted
    }

    /// The chunks requested from the provider and not yet released by the peer.
    pub fn requested(&self) -> impl Iterator<Item = ChunkCoord> + '_ {
        self.requested.iter().copied()
    }
}

pub(crate) trait TerrainDoor {
    fn world_released_into(&self, out: &mut Vec<WorldChunk>) -> og_brawler::Result<()>;
    fn world_wanted_into(&self, out: &mut Vec<WorldChunk>) -> og_brawler::Result<()>;
    fn offer_chunk(&mut self, chunk: &Chunk) -> og_brawler::Result<()>;
}

impl TerrainDoor for Peer {
    fn world_released_into(&self, out: &mut Vec<WorldChunk>) -> og_brawler::Result<()> {
        Peer::world_released_into(self, out)
    }

    fn world_wanted_into(&self, out: &mut Vec<WorldChunk>) -> og_brawler::Result<()> {
        Peer::world_wanted_into(self, out)
    }

    fn offer_chunk(&mut self, chunk: &Chunk) -> og_brawler::Result<()> {
        Peer::offer_chunk(self, chunk)
    }
}

pub(crate) fn stream<P: TerrainDoor>(
    peer: &mut P,
    terrain: &mut BrawlerTerrain,
) -> og_brawler::Result<()> {
    let BrawlerTerrain {
        provider,
        requested,
        wanted,
        released,
        offered,
        not_wanted,
        render,
    } = terrain;
    peer.world_released_into(released)?;
    for chunk in released.iter() {
        requested.remove(&chunk.coord);
        if let Some(render) = render.as_mut() {
            render.released.push(chunk.coord);
        }
    }
    peer.world_wanted_into(wanted)?;
    for chunk in wanted.iter() {
        if !requested.insert(chunk.coord) {
            continue;
        }
        if let Err(error) = provider.request(chunk.rect) {
            requested.remove(&chunk.coord);
            log::error!(
                target: LOG_TARGET,
                "[OgBevy.Terrain] request refused coord={},{} error={error:?}",
                chunk.coord.cx,
                chunk.coord.cz
            );
            return Err(Error::InvalidArgument);
        }
    }
    while let Some(chunk) = provider.poll() {
        match peer.offer_chunk(&chunk) {
            Ok(()) => {
                *offered += 1;
                if let Some(render) = render.as_mut() {
                    render.accepted.push(chunk);
                }
            }
            Err(Error::NotWanted) => {
                *not_wanted += 1;
                requested.remove(&chunk.coord);
            }
            Err(error) => {
                requested.remove(&chunk.coord);
                return Err(error);
            }
        }
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use og_brawler::Error;
    use og_terrain::{FlatTerrain, SampleRect, TerrainLayout};

    use super::*;

    #[derive(Default)]
    struct FakeDoor {
        wanted: Vec<WorldChunk>,
        released: Vec<WorldChunk>,
        offered: Vec<ChunkCoord>,
        refuse: Option<Error>,
    }

    impl TerrainDoor for FakeDoor {
        fn world_released_into(&self, out: &mut Vec<WorldChunk>) -> og_brawler::Result<()> {
            out.clone_from(&self.released);
            Ok(())
        }

        fn world_wanted_into(&self, out: &mut Vec<WorldChunk>) -> og_brawler::Result<()> {
            out.clone_from(&self.wanted);
            Ok(())
        }

        fn offer_chunk(&mut self, chunk: &Chunk) -> og_brawler::Result<()> {
            self.offered.push(chunk.coord);
            match self.refuse {
                Some(error) => Err(error),
                None => Ok(()),
            }
        }
    }

    fn wanted(layout: &TerrainLayout, cx: i32, cz: i32) -> WorldChunk {
        let coord = ChunkCoord::new(cx, cz);
        WorldChunk {
            coord,
            rect: layout.chunk_rect(coord),
        }
    }

    #[test]
    fn a_wanted_chunk_is_requested_once_and_offered_when_ready() {
        let mut terrain = BrawlerTerrain::new(FlatTerrain::new(1.0).unwrap());
        let layout = *terrain.provider().layout();
        let mut door = FakeDoor {
            wanted: vec![wanted(&layout, 0, 0), wanted(&layout, 1, -1)],
            ..FakeDoor::default()
        };
        stream(&mut door, &mut terrain).unwrap();
        assert_eq!(
            door.offered,
            [ChunkCoord::new(0, 0), ChunkCoord::new(1, -1)]
        );
        assert_eq!(terrain.offered(), 2);
        stream(&mut door, &mut terrain).unwrap();
        assert_eq!(
            door.offered.len(),
            2,
            "a requested chunk is not requested again"
        );
        assert_eq!(terrain.requested().count(), 2);

        door.wanted.clear();
        door.released = vec![wanted(&layout, 0, 0)];
        stream(&mut door, &mut terrain).unwrap();
        assert_eq!(
            terrain.requested().collect::<Vec<_>>(),
            [ChunkCoord::new(1, -1)]
        );
        door.released.clear();
        door.wanted = vec![wanted(&layout, 0, 0)];
        stream(&mut door, &mut terrain).unwrap();
        assert_eq!(door.offered.len(), 3, "a released chunk is requested again");
    }

    #[test]
    fn a_chunk_the_peer_no_longer_wants_can_be_requested_again() {
        let mut terrain = BrawlerTerrain::new(FlatTerrain::new(1.0).unwrap());
        let layout = *terrain.provider().layout();
        let mut door = FakeDoor {
            wanted: vec![wanted(&layout, 2, 2)],
            refuse: Some(Error::NotWanted),
            ..FakeDoor::default()
        };
        stream(&mut door, &mut terrain).unwrap();
        assert_eq!(terrain.not_wanted(), 1);
        assert_eq!(terrain.requested().count(), 0);
        door.refuse = None;
        stream(&mut door, &mut terrain).unwrap();
        assert_eq!(terrain.offered(), 1);
    }

    #[test]
    fn a_refused_offer_or_rectangle_is_the_systems_error() {
        let mut terrain = BrawlerTerrain::new(FlatTerrain::new(1.0).unwrap());
        let layout = *terrain.provider().layout();
        let mut door = FakeDoor {
            wanted: vec![wanted(&layout, 0, 0)],
            refuse: Some(Error::HashMismatch),
            ..FakeDoor::default()
        };
        assert_eq!(stream(&mut door, &mut terrain), Err(Error::HashMismatch));
        assert_eq!(terrain.requested().count(), 0);

        let mut bad = FakeDoor {
            wanted: vec![WorldChunk {
                coord: ChunkCoord::new(0, 0),
                rect: SampleRect::new(1, 0, 65, 65),
            }],
            ..FakeDoor::default()
        };
        assert_eq!(stream(&mut bad, &mut terrain), Err(Error::InvalidArgument));
        assert!(bad.offered.is_empty());
    }
}
