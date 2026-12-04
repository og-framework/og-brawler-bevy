// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCrates-rationale.md

use std::net::{Ipv4Addr, SocketAddrV4};

use og_brawler_sys as sys;
use og_terrain::TerrainProvider;
use static_assertions::assert_impl_all;

use crate::error::{Error, Result, check};
use crate::ready;
use crate::types::Role;
use crate::world::WorldConfig;

/// A peer's configuration: version 0's `ogb_peer_config`, filled with the library's defaults and changed by builder calls.
#[derive(Debug, Clone, Copy)]
pub struct PeerConfig {
    raw: sys::ogb_peer_config,
    world: Option<WorldConfig>,
}

assert_impl_all!(PeerConfig: Send, Sync);

impl PeerConfig {
    /// The library's defaults for a dedicated authority.
    pub fn authority() -> Result<PeerConfig> {
        PeerConfig::with_role(Role::Authority)
    }

    /// The library's defaults for a client of the server at `server`.
    pub fn client(server: SocketAddrV4) -> Result<PeerConfig> {
        Ok(PeerConfig::with_role(Role::Client)?.server(server))
    }

    fn with_role(role: Role) -> Result<PeerConfig> {
        ready()?;
        let mut raw = sys::ogb_peer_config::default();
        check(unsafe { sys::ogb_peer_config_init(&mut raw, role.raw()) })?;
        Ok(PeerConfig { raw, world: None })
    }

    /// The address and port to bind; port 0 asks for an ephemeral port.
    #[must_use]
    pub fn bind(mut self, address: SocketAddrV4) -> PeerConfig {
        self.raw.bind_address = address.ip().octets();
        self.raw.bind_port = address.port();
        self
    }

    /// The port to bind on the configured address; 0 asks for an ephemeral port.
    #[must_use]
    pub fn bind_port(mut self, port: u16) -> PeerConfig {
        self.raw.bind_port = port;
        self
    }

    /// The server a client connects to.
    #[must_use]
    pub fn server(mut self, address: SocketAddrV4) -> PeerConfig {
        self.raw.server_address = address.ip().octets();
        self.raw.server_port = address.port();
        self
    }

    /// The 32-byte build identity seed, part of the world identity.
    #[must_use]
    pub fn build_identity_seed(mut self, seed: [u8; 32]) -> PeerConfig {
        self.raw.build_identity_seed = seed;
        self
    }

    /// The box floor of the static world at start: its centre and half extents, metres.
    #[must_use]
    pub fn floor(mut self, center: [f32; 3], half_extents: [f32; 3]) -> PeerConfig {
        self.raw.floor_center = center;
        self.raw.floor_half_extents = half_extents;
        self
    }

    /// The ring-out spawn points, in order; more than `OGB_MAX_SPAWN_POINTS` is refused at create.
    #[must_use]
    pub fn spawn_points(mut self, points: &[[f32; 3]]) -> PeerConfig {
        self.raw.spawn_points = [[0.0; 3]; sys::OGB_MAX_SPAWN_POINTS as usize];
        for (slot, point) in self.raw.spawn_points.iter_mut().zip(points) {
            *slot = *point;
        }
        self.raw.spawn_point_count = u32::try_from(points.len()).unwrap_or(u32::MAX);
        self
    }

    /// The spawn points at `points` (x, z), each `clearance` metres above `provider`'s surface there.
    pub fn spawn_points_on(
        self,
        provider: &dyn TerrainProvider,
        points: &[[f64; 2]],
        clearance: f32,
    ) -> Result<PeerConfig> {
        let mut placed = Vec::with_capacity(points.len());
        for &[x, z] in points {
            let ground = provider.height_at(x, z).ok_or(Error::InvalidArgument)?;
            placed.push([x as f32, ground + clearance, z as f32]);
        }
        Ok(self.spawn_points(&placed))
    }

    /// Streams the terrain of `world` instead of the box floor; `None` keeps the floor.
    #[must_use]
    pub fn world(mut self, world: Option<WorldConfig>) -> PeerConfig {
        self.world = world;
        self
    }

    /// The streamed-terrain world, if any.
    pub fn world_config(&self) -> Option<&WorldConfig> {
        self.world.as_ref()
    }

    /// The ring-out kill plane height, metres; `None` keeps og-brawler's authored plane.
    #[must_use]
    pub fn kill_plane(mut self, height: Option<f32>) -> PeerConfig {
        self.raw.has_kill_plane = u32::from(height.is_some());
        self.raw.kill_plane_height = height.unwrap_or(0.0);
        self
    }

    /// Whether the authority seats each connection's primary brawler as it connects (the default); off, a host seats them
    /// with match commands.
    #[must_use]
    pub fn seat_primary_on_connect(mut self, seat: bool) -> PeerConfig {
        self.raw.seat_primary_on_connect = u32::from(seat);
        self
    }

    /// The most brawlers the authority seats, 1 to 8; a client uses it only in its session-full notice.
    #[must_use]
    pub fn max_players(mut self, count: u32) -> PeerConfig {
        self.raw.max_players = count;
        self
    }

    /// The most local players the authority seats per connection, 1 to 4.
    #[must_use]
    pub fn max_local_players_per_connection(mut self, count: u32) -> PeerConfig {
        self.raw.max_local_players_per_connection = count;
        self
    }

    /// The configured role.
    pub fn role(&self) -> Role {
        Role::from_raw(self.raw.role).unwrap_or(Role::Client)
    }

    /// The configured bind address and port.
    pub fn bind_address(&self) -> SocketAddrV4 {
        SocketAddrV4::new(Ipv4Addr::from(self.raw.bind_address), self.raw.bind_port)
    }

    /// The configured server address and port.
    pub fn server_address(&self) -> SocketAddrV4 {
        SocketAddrV4::new(
            Ipv4Addr::from(self.raw.server_address),
            self.raw.server_port,
        )
    }

    /// The 32-byte world identity `Peer::create` would give og-net for this config.
    pub fn identity(&self) -> Result<[u8; 32]> {
        if let Some(world) = &self.world {
            world.check_reach()?;
        }
        let mut identity = [0u8; sys::OGB_WORLD_IDENTITY_BYTES as usize];
        check(match &self.world {
            None => unsafe { sys::ogb_peer_config_identity(&self.raw, identity.as_mut_ptr()) },
            Some(world) => unsafe {
                sys::ogb_peer_config_world_identity(
                    &self.raw,
                    world.as_raw(),
                    identity.as_mut_ptr(),
                )
            },
        })?;
        Ok(identity)
    }

    /// The raw C struct.
    pub fn as_raw(&self) -> &sys::ogb_peer_config {
        &self.raw
    }
}
