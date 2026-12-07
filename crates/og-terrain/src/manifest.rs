// SPDX-License-Identifier: MPL-2.0
// docs/TerrainProviderContract.md

use crate::fnv::fnv1a64;
use crate::layout::{HeightEncoding, LayoutError, Production, TerrainLayout};
use crate::provider::TerrainProvider;

pub const MANIFEST_MAGIC: [u8; 4] = *b"OGWM";
pub const MANIFEST_VERSION: u32 = 1;
pub const WORLD_IDENTITY_LANES: usize = 4;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct SlotScheme {
    pub grid_k: u32,
    pub bodies_per_slot: u32,
}

impl SlotScheme {
    pub const STANDIN: SlotScheme = SlotScheme {
        grid_k: 8,
        bodies_per_slot: 1,
    };
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct MatchArea {
    pub centre: [f64; 3],
    pub radius: f64,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum ManifestError {
    Layout(LayoutError),
    AnchorNotInteger([f64; 3]),
    AnchorNotChunkAligned([f64; 3]),
}

#[derive(Clone, Debug, PartialEq)]
pub struct WorldManifest {
    pub anchor: [f64; 3],
    pub layout: TerrainLayout,
    pub generator_version: u32,
    pub generator_params_hash: u64,
    pub golden_chunk_hash: u64,
    pub slots: SlotScheme,
    pub match_area: Option<MatchArea>,
    pub spawn_points: Vec<[f64; 3]>,
    pub baked_package_hashes: Vec<u64>,
    pub game_data_hash: u64,
}

impl WorldManifest {
    pub fn new<P: TerrainProvider + ?Sized>(
        provider: &P,
        anchor: [f64; 3],
        golden_chunk_hash: u64,
    ) -> Self {
        Self {
            anchor,
            layout: *provider.layout(),
            generator_version: provider.generator_version(),
            generator_params_hash: provider.generator_params_hash(),
            golden_chunk_hash,
            slots: SlotScheme::STANDIN,
            match_area: None,
            spawn_points: Vec::new(),
            baked_package_hashes: Vec::new(),
            game_data_hash: 0,
        }
    }

    pub fn validate(&self) -> Result<(), ManifestError> {
        self.layout.validate().map_err(ManifestError::Layout)?;
        if self
            .anchor
            .iter()
            .any(|value| !value.is_finite() || value.fract() != 0.0)
        {
            return Err(ManifestError::AnchorNotInteger(self.anchor));
        }
        let chunk = self.layout.chunk_metres();
        let aligned = |value: f64, origin: f64| ((value - origin) / chunk).fract() == 0.0;
        if !aligned(self.anchor[0], self.layout.origin_x)
            || !aligned(self.anchor[2], self.layout.origin_z)
        {
            return Err(ManifestError::AnchorNotChunkAligned(self.anchor));
        }
        Ok(())
    }

    pub fn bytes(&self) -> Vec<u8> {
        let mut out = Vec::new();
        out.extend_from_slice(&MANIFEST_MAGIC);
        out.extend_from_slice(&MANIFEST_VERSION.to_le_bytes());
        for value in self.anchor {
            out.extend_from_slice(&f64_bytes(value));
        }
        let layout = &self.layout;
        out.extend_from_slice(&f64_bytes(layout.origin_x));
        out.extend_from_slice(&f64_bytes(layout.origin_z));
        out.extend_from_slice(&layout.cells_per_chunk.to_le_bytes());
        out.extend_from_slice(&f32_bytes(layout.spacing));
        out.extend_from_slice(&f32_bytes(layout.min_height));
        out.extend_from_slice(&f32_bytes(layout.max_height));
        match layout.encoding {
            HeightEncoding::F32 => out.push(0),
            HeightEncoding::U16 { scale, offset } => {
                out.push(1);
                out.extend_from_slice(&f64_bytes(scale));
                out.extend_from_slice(&f64_bytes(offset));
            }
        }
        match layout.production {
            Production::Seeded { seed } => {
                out.push(0);
                out.extend_from_slice(&seed.to_le_bytes());
            }
            Production::Data => out.push(1),
        }
        out.extend_from_slice(&self.generator_version.to_le_bytes());
        out.extend_from_slice(&self.generator_params_hash.to_le_bytes());
        out.extend_from_slice(&self.golden_chunk_hash.to_le_bytes());
        out.extend_from_slice(&self.slots.grid_k.to_le_bytes());
        out.extend_from_slice(&self.slots.bodies_per_slot.to_le_bytes());
        match self.match_area {
            None => out.push(0),
            Some(area) => {
                out.push(1);
                for value in area.centre {
                    out.extend_from_slice(&f64_bytes(value));
                }
                out.extend_from_slice(&f64_bytes(area.radius));
            }
        }
        out.extend_from_slice(&(self.spawn_points.len() as u32).to_le_bytes());
        for point in &self.spawn_points {
            for value in point {
                out.extend_from_slice(&f64_bytes(*value));
            }
        }
        out.extend_from_slice(&(self.baked_package_hashes.len() as u32).to_le_bytes());
        for hash in &self.baked_package_hashes {
            out.extend_from_slice(&hash.to_le_bytes());
        }
        out.extend_from_slice(&self.game_data_hash.to_le_bytes());
        out
    }

    pub fn identity(&self) -> [u8; 32] {
        let body = self.bytes();
        let mut lane_input = Vec::with_capacity(body.len() + 1);
        let mut identity = [0u8; WORLD_IDENTITY_LANES * 8];
        let (lanes, _) = identity.as_chunks_mut::<8>();
        for (lane, out) in lanes.iter_mut().enumerate() {
            lane_input.clear();
            lane_input.push(lane as u8);
            lane_input.extend_from_slice(&body);
            *out = fnv1a64(&lane_input).to_le_bytes();
        }
        identity
    }
}

fn f64_bytes(value: f64) -> [u8; 8] {
    (value + 0.0).to_bits().to_le_bytes()
}

fn f32_bytes(value: f32) -> [u8; 4] {
    (value + 0.0).to_bits().to_le_bytes()
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::standin::SeededTerrain;

    #[test]
    fn a_negative_zero_hashes_as_positive_zero() {
        let terrain = SeededTerrain::new(7).unwrap();
        let positive = WorldManifest::new(&terrain, [0.0, 0.0, 0.0], 0);
        let mut negative = WorldManifest::new(&terrain, [-0.0, -0.0, -0.0], 0);
        negative.match_area = Some(MatchArea {
            centre: [-0.0; 3],
            radius: 8.0,
        });
        negative.spawn_points = vec![[-0.0, 1.0, -0.0]];
        let mut positive_extras = positive.clone();
        positive_extras.match_area = Some(MatchArea {
            centre: [0.0; 3],
            radius: 8.0,
        });
        positive_extras.spawn_points = vec![[0.0, 1.0, 0.0]];
        assert_eq!(negative.validate(), Ok(()));
        assert_eq!(
            WorldManifest::new(&terrain, [-0.0, -0.0, -0.0], 0).identity(),
            positive.identity()
        );
        assert_eq!(negative.bytes(), positive_extras.bytes());
        assert_eq!(negative.identity(), positive_extras.identity());
        let mut layout_negative = positive.clone();
        layout_negative.layout.origin_x = -0.0;
        layout_negative.layout.origin_z = -0.0;
        assert_eq!(layout_negative.identity(), positive.identity());
        let mut heights_positive = positive.clone();
        heights_positive.layout.min_height = 0.0;
        heights_positive.layout.max_height = 0.0;
        let mut min_negative = heights_positive.clone();
        min_negative.layout.min_height = -0.0;
        assert_eq!(min_negative.bytes(), heights_positive.bytes());
        let mut max_negative = heights_positive.clone();
        max_negative.layout.max_height = -0.0;
        assert_eq!(max_negative.bytes(), heights_positive.bytes());
        assert_ne!(
            WorldManifest::new(&terrain, [64.0, 0.0, 0.0], 0).identity(),
            positive.identity()
        );
    }
}
