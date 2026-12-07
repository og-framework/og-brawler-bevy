// SPDX-License-Identifier: BUSL-1.1
// docs/BevyOgBrawler-rationale.md · docs/BevyOgBrawler-guards.md

use std::collections::BTreeMap;

use bevy::asset::RenderAssetUsages;
use bevy::image::{ImageAddressMode, ImageSampler, ImageSamplerDescriptor};
use bevy::math::DVec3;
use bevy::mesh::{Indices, PrimitiveTopology};
use bevy::prelude::*;
use bevy::render::render_resource::{Extent3d, TextureDimension, TextureFormat};
use og_terrain::{Chunk, ChunkCoord, TerrainLayout};

use crate::terrain::BrawlerTerrain;
use crate::{Brawler, BrawlerPeer, BrawlerPoseFrame, LOG_TARGET, OgBrawlerSystems};

const TERRAIN_SRGB: [[u8; 3]; 2] = [[118, 128, 104], [100, 116, 96]];
const CHECKER_SRGB: [u8; 2] = [255, 222];
const CHECKER_METRES: f64 = 1.0;
const BODY_ROUGHNESS: f32 = 0.7;
const TERRAIN_ROUGHNESS: f32 = 0.95;

/// Draws the session: one body mesh and ten tints made once, a mesh per accepted terrain chunk; add it beside `OgBrawlerPlugin`.
pub struct BrawlerRenderPlugin;

/// The meshes and materials the renderer made once, at startup.
#[derive(Resource, Debug, Clone)]
pub struct BrawlerRenderAssets {
    /// og-brawler's brawler body mesh.
    pub body: Handle<Mesh>,
    /// One material per palette tint.
    pub tints: Vec<Handle<StandardMaterial>>,
    /// The terrain's two materials, alternating by chunk parity; both carry a one-metre world checker.
    pub terrain: [Handle<StandardMaterial>; 2],
    /// The body mesh origin's offset from a brawler's root.
    pub root_to_model: Vec3,
}

/// A terrain chunk's mesh entity.
#[derive(Component, Debug, Clone, Copy, PartialEq, Eq)]
pub struct TerrainChunkMesh {
    /// The chunk's coordinate.
    pub coord: ChunkCoord,
}

type Undressed = (With<Brawler>, Without<Mesh3d>);

#[derive(Resource, Default)]
struct TerrainMeshes {
    by_coord: BTreeMap<(i32, i32), Entity>,
}

impl Plugin for BrawlerRenderPlugin {
    fn build(&self, app: &mut App) {
        app.init_resource::<TerrainMeshes>()
            .add_systems(Startup, (make_render_assets, queue_terrain_for_render))
            .add_systems(
                Update,
                (dress_brawlers, place_brawlers, mesh_terrain)
                    .chain()
                    .after(OgBrawlerSystems::Present),
            );
    }
}

fn make_render_assets(
    mut commands: Commands,
    mut meshes: ResMut<Assets<Mesh>>,
    mut images: ResMut<Assets<Image>>,
    mut materials: ResMut<Assets<StandardMaterial>>,
) {
    let (model, palette) = match (og_brawler::humanoid_model(), og_brawler::palette()) {
        (Ok(model), Ok(palette)) => (model, palette),
        (Err(error), _) | (_, Err(error)) => {
            log::error!(target: LOG_TARGET, "[OgBevy.Render] no brawler model or palette: {error}");
            return;
        }
    };
    let body = Mesh::new(
        PrimitiveTopology::TriangleList,
        RenderAssetUsages::default(),
    )
    .with_inserted_attribute(Mesh::ATTRIBUTE_POSITION, model.positions.to_vec())
    .with_inserted_attribute(Mesh::ATTRIBUTE_NORMAL, model.normals.to_vec())
    .with_inserted_attribute(Mesh::ATTRIBUTE_UV_0, model.uvs.to_vec())
    .with_inserted_attribute(Mesh::ATTRIBUTE_TANGENT, model.tangents.to_vec())
    .with_inserted_indices(Indices::U32(model.indices.to_vec()));
    let tints = palette
        .tints
        .iter()
        .map(|&[r, g, b, a]| {
            materials.add(StandardMaterial {
                base_color: Color::LinearRgba(LinearRgba::new(r, g, b, a)),
                perceptual_roughness: BODY_ROUGHNESS,
                ..default()
            })
        })
        .collect();
    let checker = images.add(checker_image());
    let terrain = TERRAIN_SRGB.map(|[r, g, b]| {
        materials.add(StandardMaterial {
            base_color: Color::srgb_u8(r, g, b),
            base_color_texture: Some(checker.clone()),
            perceptual_roughness: TERRAIN_ROUGHNESS,
            ..default()
        })
    });
    log::info!(
        target: LOG_TARGET,
        "[OgBevy.Render] body vertices={} indices={} tints={}",
        model.positions.len(),
        model.indices.len(),
        palette.tints.len()
    );
    commands.insert_resource(BrawlerRenderAssets {
        body: meshes.add(body),
        tints,
        terrain,
        root_to_model: Vec3::from_array(model.root_to_model_offset),
    });
}

/// Two by two texels, repeating: one texture tile spans two checker squares.
fn checker_image() -> Image {
    let [light, dark] = CHECKER_SRGB;
    let mut data = Vec::with_capacity(16);
    for value in [light, dark, dark, light] {
        data.extend([value, value, value, 255]);
    }
    let mut image = Image::new(
        Extent3d {
            width: 2,
            height: 2,
            depth_or_array_layers: 1,
        },
        TextureDimension::D2,
        data,
        TextureFormat::Rgba8UnormSrgb,
        RenderAssetUsages::RENDER_WORLD,
    );
    image.sampler = ImageSampler::Descriptor(ImageSamplerDescriptor {
        address_mode_u: ImageAddressMode::Repeat,
        address_mode_v: ImageAddressMode::Repeat,
        ..ImageSamplerDescriptor::nearest()
    });
    image
}

fn queue_terrain_for_render(terrain: Option<NonSendMut<BrawlerTerrain>>) {
    if let Some(mut terrain) = terrain {
        terrain.render_queue();
    }
}

fn dress_brawlers(
    mut commands: Commands,
    assets: Option<Res<BrawlerRenderAssets>>,
    undressed: Query<(Entity, &BrawlerPoseFrame), Undressed>,
) {
    let Some(assets) = assets else {
        return;
    };
    for (entity, frame) in undressed.iter() {
        if !frame.presented || assets.tints.is_empty() {
            continue;
        }
        let tint = frame.tint_index.rem_euclid(assets.tints.len() as i32) as usize;
        commands.entity(entity).insert((
            Mesh3d(assets.body.clone()),
            MeshMaterial3d(assets.tints[tint].clone()),
            Transform::from_translation(frame.root + assets.root_to_model)
                .with_rotation(frame.facing),
            Visibility::Inherited,
        ));
    }
}

fn place_brawlers(
    assets: Option<Res<BrawlerRenderAssets>>,
    mut brawlers: Query<(&BrawlerPoseFrame, &mut Transform, &mut Visibility), With<Mesh3d>>,
) {
    let Some(assets) = assets else {
        return;
    };
    for (frame, mut transform, mut visibility) in brawlers.iter_mut() {
        visibility.set_if_neq(if frame.presented {
            Visibility::Inherited
        } else {
            Visibility::Hidden
        });
        if frame.presented {
            // ⛔G-02  docs/BevyOgBrawler-guards.md
            transform.translation = frame.root + assets.root_to_model;
            transform.rotation = frame.facing;
        }
    }
}

fn mesh_terrain(
    mut commands: Commands,
    peer: Option<NonSend<BrawlerPeer>>,
    terrain: Option<NonSendMut<BrawlerTerrain>>,
    assets: Option<Res<BrawlerRenderAssets>>,
    mut meshes: ResMut<Assets<Mesh>>,
    mut chunks: ResMut<TerrainMeshes>,
) {
    let (Some(peer), Some(mut terrain), Some(assets)) = (peer, terrain, assets) else {
        return;
    };
    let Ok(anchor) = peer.peer().anchor() else {
        return;
    };
    let layout = *terrain.provider().layout();
    let queue = terrain.render_queue();
    for coord in queue.released.drain(..) {
        if let Some(entity) = chunks.by_coord.remove(&(coord.cx, coord.cz)) {
            commands.entity(entity).despawn();
        }
    }
    for chunk in queue.accepted.drain(..) {
        let key = (chunk.coord.cx, chunk.coord.cz);
        if let Some(entity) = chunks.by_coord.remove(&key) {
            commands.entity(entity).despawn();
        }
        let (corner, mesh) = terrain_mesh(&layout, DVec3::from_array(anchor), &chunk);
        let entity = commands
            .spawn((
                TerrainChunkMesh { coord: chunk.coord },
                Mesh3d(meshes.add(mesh)),
                MeshMaterial3d(
                    assets.terrain[(chunk.coord.cx + chunk.coord.cz).rem_euclid(2) as usize]
                        .clone(),
                ),
                Transform::from_translation(corner),
                Visibility::Inherited,
            ))
            .id();
        chunks.by_coord.insert(key, entity);
    }
}

/// The chunk's mesh, vertices relative to the returned corner; the corner relative to `anchor`, subtracted in f64.
/// UVs are world metres over two checker squares, offset by the corner's phase so neighbouring chunks line up.
pub(crate) fn terrain_mesh(layout: &TerrainLayout, anchor: DVec3, chunk: &Chunk) -> (Vec3, Mesh) {
    let rect = layout.chunk_rect(chunk.coord);
    let corner_world = DVec3::new(layout.sample_x(rect.i0), anchor.y, layout.sample_z(rect.j0));
    let tile = 2.0 * CHECKER_METRES;
    let phase = [
        (corner_world.x / tile).rem_euclid(1.0) as f32,
        (corner_world.z / tile).rem_euclid(1.0) as f32,
    ];
    let corner = (corner_world - anchor).as_vec3();
    let side = chunk.samples_per_side();
    let spacing = chunk.spacing;
    let height = |i: u32, j: u32| (f64::from(chunk.height(i, j)) - anchor.y) as f32;
    let mut positions = Vec::with_capacity(chunk.sample_count());
    let mut normals = Vec::with_capacity(chunk.sample_count());
    let mut uvs = Vec::with_capacity(chunk.sample_count());
    for j in 0..side {
        for i in 0..side {
            positions.push([i as f32 * spacing, height(i, j), j as f32 * spacing]);
            uvs.push([
                phase[0] + i as f32 * spacing / tile as f32,
                phase[1] + j as f32 * spacing / tile as f32,
            ]);
            let (i0, i1) = (i.saturating_sub(1), (i + 1).min(side - 1));
            let (j0, j1) = (j.saturating_sub(1), (j + 1).min(side - 1));
            let dx = (height(i1, j) - height(i0, j)) / ((i1 - i0) as f32 * spacing);
            let dz = (height(i, j1) - height(i, j0)) / ((j1 - j0) as f32 * spacing);
            normals.push(Vec3::new(-dx, 1.0, -dz).normalize().to_array());
        }
    }
    let mut indices = Vec::with_capacity(chunk.cells as usize * chunk.cells as usize * 6);
    let index = |i: u32, j: u32| j * side + i;
    for j in 0..chunk.cells {
        for i in 0..chunk.cells {
            let a = (i, j);
            let b = (i, j + 1);
            let c = (i + 1, j + 1);
            let d = (i + 1, j);
            for [p, q, r] in [[a, b, c], [a, c, d]] {
                if [p, q, r].iter().any(|&(x, z)| chunk.is_hole(x, z)) {
                    continue;
                }
                indices.extend([index(p.0, p.1), index(q.0, q.1), index(r.0, r.1)]);
            }
        }
    }
    let mesh = Mesh::new(
        PrimitiveTopology::TriangleList,
        RenderAssetUsages::default(),
    )
    .with_inserted_attribute(Mesh::ATTRIBUTE_POSITION, positions)
    .with_inserted_attribute(Mesh::ATTRIBUTE_NORMAL, normals)
    .with_inserted_attribute(Mesh::ATTRIBUTE_UV_0, uvs)
    .with_inserted_indices(Indices::U32(indices));
    (corner, mesh)
}

#[cfg(test)]
mod tests {
    use bevy::asset::AssetPlugin;
    use bevy::mesh::VertexAttributeValues;
    use og_terrain::{HeightEncoding, HeightSamples, Production};

    use super::*;

    #[derive(Resource, Default)]
    struct MeshEvents {
        added: Vec<AssetId<Mesh>>,
        modified: Vec<AssetId<Mesh>>,
    }

    fn record_mesh_events(
        mut events: MessageReader<AssetEvent<Mesh>>,
        mut seen: ResMut<MeshEvents>,
    ) {
        for event in events.read() {
            match event {
                AssetEvent::Added { id } => seen.added.push(*id),
                AssetEvent::Modified { id } => seen.modified.push(*id),
                _ => {}
            }
        }
    }

    fn render_app() -> App {
        let mut app = App::new();
        app.add_plugins((MinimalPlugins, AssetPlugin::default()))
            .init_asset::<Mesh>()
            .init_asset::<Image>()
            .init_asset::<StandardMaterial>()
            .add_plugins(BrawlerRenderPlugin)
            .init_resource::<MeshEvents>()
            .add_systems(Last, record_mesh_events);
        app.finish();
        app.cleanup();
        app
    }

    fn presented(sim_id: u32, root: Vec3) -> (Brawler, BrawlerPoseFrame) {
        (
            Brawler {
                sim_id,
                local_index: None,
                is_local: false,
            },
            BrawlerPoseFrame {
                presented: true,
                tint_index: sim_id as i32 - 1,
                root,
                facing: Quat::from_rotation_y(0.1 * sim_id as f32),
                ..BrawlerPoseFrame::default()
            },
        )
    }

    #[test]
    fn brawlers_move_every_frame_and_the_body_mesh_is_written_once() {
        let mut app = render_app();
        let brawlers: Vec<Entity> = (1..=3)
            .map(|sim_id| app.world_mut().spawn(presented(sim_id, Vec3::ZERO)).id())
            .collect();
        app.update();
        let body = app.world().resource::<BrawlerRenderAssets>().body.clone();
        for frame in 1..=60u32 {
            for (index, &entity) in brawlers.iter().enumerate() {
                let mut pose = app.world_mut().get_mut::<BrawlerPoseFrame>(entity).unwrap();
                pose.root = Vec3::new(index as f32, 1.0, 0.05 * frame as f32);
            }
            app.update();
        }
        let root_to_model = app.world().resource::<BrawlerRenderAssets>().root_to_model;
        for (index, &entity) in brawlers.iter().enumerate() {
            let world = app.world();
            assert_eq!(
                world.get::<Mesh3d>(entity).map(|mesh| mesh.0.id()),
                Some(body.id())
            );
            let transform = world.get::<Transform>(entity).unwrap();
            assert_eq!(
                transform.translation,
                Vec3::new(index as f32, 1.0, 0.05 * 60.0) + root_to_model
            );
        }
        let events = app.world().resource::<MeshEvents>();
        assert_eq!(events.added, vec![body.id()]);
        assert!(
            events.modified.is_empty(),
            "{} mesh writes",
            events.modified.len()
        );
        assert_eq!(app.world().resource::<Assets<Mesh>>().len(), 1);
        let tints = &app.world().resource::<BrawlerRenderAssets>().tints;
        assert_eq!(tints.len(), og_brawler::palette().unwrap().tints.len());
    }

    #[test]
    fn a_terrain_chunk_mesh_faces_up_with_the_samples_normals_relative_to_the_anchor() {
        let layout = TerrainLayout {
            cells_per_chunk: 4,
            spacing: 1.0,
            origin_x: 0.0,
            origin_z: 0.0,
            min_height: -100.0,
            max_height: 100.0,
            encoding: HeightEncoding::F32,
            production: Production::Data,
        };
        let coord = ChunkCoord::new(1, 2);
        let side = 5u32;
        let heights: Vec<f32> = (0..side * side)
            .map(|index| 0.5 * (4 + index % side) as f32)
            .collect();
        let chunk = Chunk::new(coord, 4, 1.0, HeightSamples::F32(heights), Vec::new()).unwrap();
        let anchor = DVec3::new(100.0, 3.0, -50.0);
        let (corner, mesh) = terrain_mesh(&layout, anchor, &chunk);
        assert_eq!(corner, Vec3::new(-96.0, 0.0, 58.0));
        let Some(VertexAttributeValues::Float32x3(positions)) =
            mesh.attribute(Mesh::ATTRIBUTE_POSITION)
        else {
            panic!("no positions");
        };
        let Some(VertexAttributeValues::Float32x3(normals)) =
            mesh.attribute(Mesh::ATTRIBUTE_NORMAL)
        else {
            panic!("no normals");
        };
        assert_eq!(positions.len(), 25);
        assert_eq!(positions[0], [0.0, -1.0, 0.0]);
        assert_eq!(positions[24], [4.0, 1.0, 4.0]);
        let Some(VertexAttributeValues::Float32x2(uvs)) = mesh.attribute(Mesh::ATTRIBUTE_UV_0)
        else {
            panic!("no uvs");
        };
        assert_eq!(
            (uvs[0], uvs[1], uvs[24]),
            ([0.0, 0.0], [0.5, 0.0], [2.0, 2.0])
        );
        let ramp = Vec3::new(-0.5, 1.0, 0.0).normalize();
        for normal in normals {
            assert!(
                Vec3::from_array(*normal).abs_diff_eq(ramp, 1e-6),
                "{normal:?}"
            );
        }
        let Some(Indices::U32(indices)) = mesh.indices() else {
            panic!("no u32 indices");
        };
        assert_eq!(indices.len(), 4 * 4 * 6);
        for triangle in indices.as_chunks::<3>().0 {
            let [a, b, c] = [0, 1, 2].map(|k| Vec3::from_array(positions[triangle[k] as usize]));
            let face = (b - a).cross(c - a).normalize();
            assert!(
                face.abs_diff_eq(ramp, 1e-6),
                "triangle {triangle:?} faces {face:?}"
            );
        }
    }
}
