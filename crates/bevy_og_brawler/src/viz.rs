// SPDX-License-Identifier: BUSL-1.1
// docs/BevyOgBrawler-rationale.md · docs/BevyOgBrawler-guards.md

use bevy::asset::RenderAssetUsages;
use bevy::camera::visibility::NoFrustumCulling;
use bevy::gizmos::GizmoAsset;
use bevy::gizmos::retained::Gizmo;
use bevy::mesh::{Indices, PrimitiveTopology, VertexAttributeValues};
use bevy::prelude::*;
use og_brawler::{DrawList, VizOp};

use crate::{BrawlerPeer, LOG_TARGET, OgBrawlerSystems, PeerStatus};

/// The dynamic mesh's vertex capacity: og-brawler's `kDefaultCapacity` vertices, and eight corners per box.
pub const VIZ_VERTEX_CAPACITY: usize = 1536 + 16 * BOX_CORNERS.len();
/// The dynamic mesh's index capacity: og-brawler's `kDefaultCapacity` indices, and 36 per box.
pub const VIZ_INDEX_CAPACITY: usize = 3392 + 16 * BOX_TRIANGLES.len();
/// The wire spheres' segment count: Unreal's `DrawDebugSphere` segments in og-brawler's renderer.
pub const VIZ_SPHERE_RESOLUTION: u32 = 16;
/// A point's sphere radius in metres and its colour: Unreal's `drawPoint`, a 50 cm red sphere.
pub const VIZ_POINT_RADIUS: f32 = 0.5;
const POINT_RGBA: [u8; 4] = [255, 0, 0, 255];

const BOX_CORNERS: [[f32; 3]; 8] = [
    [-1.0, -1.0, -1.0],
    [1.0, -1.0, -1.0],
    [1.0, 1.0, -1.0],
    [-1.0, 1.0, -1.0],
    [-1.0, -1.0, 1.0],
    [1.0, -1.0, 1.0],
    [1.0, 1.0, 1.0],
    [-1.0, 1.0, 1.0],
];
const BOX_TRIANGLES: [u32; 36] = [
    0, 2, 1, 0, 3, 2, 4, 5, 6, 4, 6, 7, 0, 1, 5, 0, 5, 4, 3, 7, 6, 3, 6, 2, 0, 4, 7, 0, 7, 3, 1, 2,
    6, 1, 6, 5,
];

/// Draws og-brawler's visualization draw list: its triangles, meshes and boxes as one dynamic unlit vertex-coloured mesh
/// in submission order, its lines and arcs as gizmos, and its spheres and points as pooled wire spheres. Add it beside
/// `OgBrawlerPlugin` in an app that has Bevy's `GizmoPlugin`.
pub struct BrawlerVizPlugin;

/// The visualization's render handles, made once at startup.
#[derive(Resource, Debug, Clone)]
pub struct BrawlerVizAssets {
    /// The dynamic mesh.
    pub mesh: Handle<Mesh>,
    /// The dynamic mesh's unlit, alpha-blended, two-sided material.
    pub material: Handle<StandardMaterial>,
    /// The dynamic mesh's entity.
    pub entity: Entity,
    empty_sphere: Handle<GizmoAsset>,
    unit_spheres: Vec<([u8; 4], Handle<GizmoAsset>)>,
}

/// The dynamic mesh's entity.
#[derive(Component, Debug, Clone, Copy, Default)]
pub struct BrawlerVizMesh;

/// A pooled wire sphere's entity; `slot` is its place in the pool.
#[derive(Component, Debug, Clone, Copy)]
pub struct BrawlerVizSphere {
    /// The place in the pool.
    pub slot: usize,
}

/// What the visualization drew, for logs and tests.
#[derive(Resource, Debug, Clone, Default, PartialEq)]
pub struct BrawlerVizStats {
    /// The frames that drew a non-empty draw list.
    pub frames: u64,
    /// og-brawler's draw-list frame of the last list drawn.
    pub last_list_frame: u64,
    /// The most mesh vertices one frame drew.
    pub peak_vertices: usize,
    /// The most mesh indices one frame drew.
    pub peak_indices: usize,
    /// The most gizmo lines one frame drew.
    pub peak_lines: usize,
    /// The most wire spheres one frame drew.
    pub peak_spheres: usize,
    /// The commands og-brawler refused over every frame.
    pub overflow_total: u64,
    /// The dynamic mesh's position, colour and index capacities after the last frame.
    pub capacities: [usize; 3],
    /// The frames whose capacities differed from the frame before.
    pub capacity_changes: u32,
    /// The pooled sphere entities.
    pub sphere_pool: usize,
}

#[derive(Resource, Default)]
struct SpherePool {
    entities: Vec<Entity>,
}

impl Plugin for BrawlerVizPlugin {
    fn build(&self, app: &mut App) {
        app.init_resource::<BrawlerVizStats>()
            .init_resource::<SpherePool>()
            .add_systems(Startup, make_viz_assets)
            .add_systems(Update, draw_viz.after(OgBrawlerSystems::Present))
            .add_systems(Last, log_viz_on_exit.before(OgBrawlerSystems::Stop));
    }
}

fn make_viz_assets(
    mut commands: Commands,
    mut meshes: ResMut<Assets<Mesh>>,
    mut materials: ResMut<Assets<StandardMaterial>>,
    mut gizmos: ResMut<Assets<GizmoAsset>>,
) {
    let mesh = Mesh::new(
        PrimitiveTopology::TriangleList,
        RenderAssetUsages::MAIN_WORLD | RenderAssetUsages::RENDER_WORLD,
    )
    .with_inserted_attribute(
        Mesh::ATTRIBUTE_POSITION,
        Vec::<[f32; 3]>::with_capacity(VIZ_VERTEX_CAPACITY),
    )
    .with_inserted_attribute(
        Mesh::ATTRIBUTE_COLOR,
        Vec::<[f32; 4]>::with_capacity(VIZ_VERTEX_CAPACITY),
    )
    .with_inserted_indices(Indices::U32(Vec::with_capacity(VIZ_INDEX_CAPACITY)));
    let mesh = meshes.add(mesh);
    let material = materials.add(StandardMaterial {
        base_color: Color::WHITE,
        unlit: true,
        alpha_mode: AlphaMode::Blend,
        cull_mode: None,
        double_sided: true,
        ..default()
    });
    let entity = commands
        .spawn((
            BrawlerVizMesh,
            Mesh3d(mesh.clone()),
            MeshMaterial3d(material.clone()),
            Transform::IDENTITY,
            Visibility::Hidden,
            NoFrustumCulling,
        ))
        .id();
    commands.insert_resource(BrawlerVizAssets {
        mesh,
        material,
        entity,
        empty_sphere: gizmos.add(GizmoAsset::new()),
        unit_spheres: Vec::new(),
    });
}

fn linear(rgba: [u8; 4]) -> [f32; 4] {
    Color::srgba_u8(rgba[0], rgba[1], rgba[2], rgba[3])
        .to_linear()
        .to_f32_array()
}

fn srgba(rgba: [u8; 4]) -> Color {
    Color::srgba_u8(rgba[0], rgba[1], rgba[2], rgba[3])
}

fn write_mesh(
    list: &DrawList<'_>,
    positions: &mut Vec<[f32; 3]>,
    colors: &mut Vec<[f32; 4]>,
    indices: &mut Vec<u32>,
) {
    positions.clear();
    colors.clear();
    indices.clear();
    for command in list.commands {
        match VizOp::from_raw(command.op) {
            Some(VizOp::Triangle | VizOp::Mesh) => {
                let Some(batch) = list.batches.get(command.index as usize) else {
                    continue;
                };
                let first = batch.first_vertex as usize;
                let Some(vertices) = list
                    .vertices
                    .get(first..first + batch.vertex_count as usize)
                else {
                    continue;
                };
                let first_index = batch.first_index as usize;
                let Some(batch_indices) = list
                    .indices
                    .get(first_index..first_index + batch.index_count as usize)
                else {
                    continue;
                };
                let base = positions.len() as u32;
                positions.extend(vertices.iter().map(|vertex| vertex.position));
                colors.extend(vertices.iter().map(|vertex| linear(vertex.rgba)));
                indices.extend(
                    batch_indices
                        .iter()
                        .map(|&index| base + index - batch.first_vertex),
                );
            }
            Some(VizOp::SolidBox) => {
                let Some(solid) = list.boxes.get(command.index as usize) else {
                    continue;
                };
                let rotation = Mat3::from_cols_array(&solid.rotation);
                let center = Vec3::from_array(solid.position);
                let extents = Vec3::from_array(solid.extents);
                let base = positions.len() as u32;
                positions.extend(BOX_CORNERS.iter().map(|&corner| {
                    (center + rotation * (Vec3::from_array(corner) * extents)).to_array()
                }));
                colors.extend(core::iter::repeat_n(linear(solid.rgba), BOX_CORNERS.len()));
                indices.extend(BOX_TRIANGLES.iter().map(|&index| base + index));
            }
            _ => {}
        }
    }
}

fn for_each_line(list: &DrawList<'_>, mut line: impl FnMut(&og_brawler::VizLine)) {
    for command in list.commands {
        match VizOp::from_raw(command.op) {
            Some(VizOp::Line) => {
                if let Some(segment) = list.lines.get(command.index as usize) {
                    line(segment);
                }
            }
            Some(VizOp::CircleArc) => {
                if let Some(arc) = list.arcs.get(command.index as usize) {
                    let first = arc.first_line as usize;
                    if let Some(segments) = list.lines.get(first..first + arc.line_count as usize) {
                        segments.iter().for_each(&mut line);
                    }
                }
            }
            _ => {}
        }
    }
}

fn unit_sphere(
    assets: &mut BrawlerVizAssets,
    gizmos: &mut Assets<GizmoAsset>,
    rgba: [u8; 4],
) -> Handle<GizmoAsset> {
    if let Some((_, handle)) = assets.unit_spheres.iter().find(|(seen, _)| *seen == rgba) {
        return handle.clone();
    }
    let mut asset = GizmoAsset::new();
    asset
        .sphere(Isometry3d::IDENTITY, 1.0, srgba(rgba))
        .resolution(VIZ_SPHERE_RESOLUTION);
    let handle = gizmos.add(asset);
    assets.unit_spheres.push((rgba, handle.clone()));
    handle
}

#[allow(clippy::too_many_arguments)]
fn draw_viz(
    mut commands: Commands,
    peer: Option<NonSend<BrawlerPeer>>,
    mut status: ResMut<PeerStatus>,
    assets: Option<ResMut<BrawlerVizAssets>>,
    mut meshes: ResMut<Assets<Mesh>>,
    mut gizmo_assets: ResMut<Assets<GizmoAsset>>,
    mut gizmos: Gizmos,
    mut pool: ResMut<SpherePool>,
    mut spheres: Query<(&mut Gizmo, &mut Transform), With<BrawlerVizSphere>>,
    mut visibility: Query<&mut Visibility, With<BrawlerVizMesh>>,
    mut stats: ResMut<BrawlerVizStats>,
) {
    let Some(mut assets) = assets else {
        return;
    };
    let list = match peer.as_ref() {
        Some(peer) if status.started() => match peer.peer().draw_list() {
            Ok(list) => list,
            Err(error) => {
                status.fail(error, "draw list");
                DrawList::default()
            }
        },
        _ => DrawList::default(),
    };

    let has_triangles = list.commands.iter().any(|command| {
        matches!(
            VizOp::from_raw(command.op),
            Some(VizOp::Triangle | VizOp::Mesh | VizOp::SolidBox)
        )
    });
    if let Ok(mut shown) = visibility.get_mut(assets.entity) {
        shown.set_if_neq(if has_triangles {
            Visibility::Inherited
        } else {
            Visibility::Hidden
        });
    }
    if has_triangles && let Some(mut mesh) = meshes.get_mut(&assets.mesh) {
        let positions = match mesh.attribute_mut(Mesh::ATTRIBUTE_POSITION) {
            Some(VertexAttributeValues::Float32x3(values)) => core::mem::take(values),
            _ => Vec::new(),
        };
        let colors = match mesh.attribute_mut(Mesh::ATTRIBUTE_COLOR) {
            Some(VertexAttributeValues::Float32x4(values)) => core::mem::take(values),
            _ => Vec::new(),
        };
        let indices = match mesh.indices_mut() {
            Some(Indices::U32(values)) => core::mem::take(values),
            _ => Vec::new(),
        };
        let (mut positions, mut colors, mut indices) = (positions, colors, indices);
        write_mesh(&list, &mut positions, &mut colors, &mut indices);
        stats.peak_vertices = stats.peak_vertices.max(positions.len());
        stats.peak_indices = stats.peak_indices.max(indices.len());
        let capacities = [positions.capacity(), colors.capacity(), indices.capacity()];
        if stats.capacities != [0; 3] && stats.capacities != capacities {
            stats.capacity_changes += 1;
        }
        stats.capacities = capacities;
        if let Some(VertexAttributeValues::Float32x3(values)) =
            mesh.attribute_mut(Mesh::ATTRIBUTE_POSITION)
        {
            *values = positions;
        }
        if let Some(VertexAttributeValues::Float32x4(values)) =
            mesh.attribute_mut(Mesh::ATTRIBUTE_COLOR)
        {
            *values = colors;
        }
        if let Some(Indices::U32(values)) = mesh.indices_mut() {
            *values = indices;
        }
    }

    let mut lines = 0usize;
    for_each_line(&list, |segment| {
        gizmos.line(
            Vec3::from_array(segment.start),
            Vec3::from_array(segment.end),
            srgba(segment.rgba),
        );
        lines += 1;
    });
    stats.peak_lines = stats.peak_lines.max(lines);

    let mut slot = 0usize;
    let mut place = |center: [f32; 3], radius: f32, rgba: [u8; 4]| {
        let handle = unit_sphere(&mut assets, &mut gizmo_assets, rgba);
        let transform =
            Transform::from_translation(Vec3::from_array(center)).with_scale(Vec3::splat(radius));
        match pool.entities.get(slot) {
            Some(&entity) => {
                if let Ok((mut gizmo, mut placed)) = spheres.get_mut(entity) {
                    if gizmo.handle != handle {
                        gizmo.handle = handle;
                    }
                    *placed = transform;
                }
            }
            None => {
                let entity = commands
                    .spawn((
                        BrawlerVizSphere { slot },
                        Gizmo {
                            handle,
                            ..default()
                        },
                        transform,
                    ))
                    .id();
                pool.entities.push(entity);
            }
        }
        slot += 1;
    };
    for command in list.commands {
        match VizOp::from_raw(command.op) {
            Some(VizOp::Sphere) => {
                if let Some(sphere) = list.spheres.get(command.index as usize)
                    && sphere.lifetime <= 0.0
                {
                    place(sphere.center, sphere.radius, sphere.rgba);
                }
            }
            Some(VizOp::Point) => {
                if let Some(point) = list.points.get(command.index as usize) {
                    place(point.position, VIZ_POINT_RADIUS, POINT_RGBA);
                }
            }
            _ => {}
        }
    }
    for sphere in list.timed_spheres {
        place(sphere.center, sphere.radius, sphere.rgba);
    }
    stats.peak_spheres = stats.peak_spheres.max(slot);
    for &entity in pool.entities.iter().skip(slot) {
        if let Ok((mut gizmo, _)) = spheres.get_mut(entity)
            && gizmo.handle != assets.empty_sphere
        {
            gizmo.handle = assets.empty_sphere.clone();
        }
    }
    stats.sphere_pool = pool.entities.len();

    if list.frame != 0 && list.frame != stats.last_list_frame && !list.is_empty() {
        stats.frames += 1;
    }
    stats.last_list_frame = list.frame;
    stats.overflow_total = list.overflow_total;
}

fn log_viz_on_exit(mut exits: MessageReader<AppExit>, stats: Res<BrawlerVizStats>) {
    if exits.read().count() == 0 {
        return;
    }
    log::info!(
        target: LOG_TARGET,
        "[OgBevy.Viz] frames={} last_list_frame={} peak_vertices={} peak_indices={} peak_lines={} peak_spheres={} \
         sphere_pool={} capacities={:?} capacity_changes={} overflow_total={}",
        stats.frames,
        stats.last_list_frame,
        stats.peak_vertices,
        stats.peak_indices,
        stats.peak_lines,
        stats.peak_spheres,
        stats.sphere_pool,
        stats.capacities,
        stats.capacity_changes,
        stats.overflow_total
    );
}

#[cfg(test)]
mod tests {
    use og_brawler::{VizArc, VizBatch, VizBox, VizCommand, VizLine, VizVertex};

    use super::*;

    fn command(op: VizOp, index: u32) -> VizCommand {
        let op = match op {
            VizOp::Line => 1,
            VizOp::CircleArc => 2,
            VizOp::Triangle => 3,
            VizOp::Mesh => 4,
            VizOp::Sphere => 5,
            VizOp::Point => 6,
            VizOp::SolidBox => 7,
        };
        VizCommand {
            op,
            owner: 3,
            index,
        }
    }

    fn vertex(x: f32, rgba: [u8; 4]) -> VizVertex {
        VizVertex {
            position: [x, 0.0, 0.0],
            rgba,
        }
    }

    #[test]
    fn the_triangles_meshes_and_boxes_become_one_mesh_in_submission_order() {
        let red = [255, 0, 0, 255];
        let blue = [0, 0, 255, 150];
        let vertices = [
            vertex(0.0, red),
            vertex(1.0, red),
            vertex(2.0, red),
            vertex(10.0, blue),
            vertex(11.0, blue),
            vertex(12.0, blue),
            vertex(13.0, blue),
        ];
        let indices = [0, 1, 2, 3, 4, 5, 3, 5, 6];
        let batches = [
            VizBatch {
                first_vertex: 0,
                vertex_count: 3,
                first_index: 0,
                index_count: 3,
                color_id: 0,
                rgba: red,
            },
            VizBatch {
                first_vertex: 3,
                vertex_count: 4,
                first_index: 3,
                index_count: 6,
                color_id: 1,
                rgba: blue,
            },
        ];
        let boxes = [VizBox {
            position: [5.0, 0.0, 0.0],
            rotation: [1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0],
            extents: [0.5, 1.0, 2.0],
            color_id: 2,
            rgba: [0, 255, 0, 255],
        }];
        let commands = [
            command(VizOp::Mesh, 1),
            command(VizOp::Line, 0),
            command(VizOp::SolidBox, 0),
            command(VizOp::Triangle, 0),
        ];
        let list = DrawList {
            commands: &commands,
            vertices: &vertices,
            indices: &indices,
            batches: &batches,
            boxes: &boxes,
            ..DrawList::default()
        };
        let (mut positions, mut colors, mut out) = (Vec::new(), Vec::new(), Vec::new());
        write_mesh(&list, &mut positions, &mut colors, &mut out);
        let xs: Vec<f32> = positions.iter().map(|position| position[0]).collect();
        assert_eq!(&xs[..4], &[10.0, 11.0, 12.0, 13.0]);
        assert_eq!(&xs[12..], &[0.0, 1.0, 2.0]);
        assert_eq!(positions[4], [4.5, -1.0, -2.0]);
        assert_eq!(positions[10], [5.5, 1.0, 2.0]);
        assert_eq!(&out[..6], &[0, 1, 2, 0, 2, 3]);
        assert_eq!(out.len(), 6 + 36 + 3);
        assert!(out[6..42].iter().all(|&index| (4..12).contains(&index)));
        assert_eq!(&out[42..], &[12, 13, 14]);
        assert_eq!(colors[0], linear(blue));
        assert_eq!(colors[0][3], 150.0 / 255.0);
        assert_eq!(colors[12], [1.0, 0.0, 0.0, 1.0]);
        assert_eq!(colors.len(), positions.len());
    }

    #[test]
    fn a_line_draws_itself_and_an_arc_its_segments_in_command_order() {
        let segment = |x: f32| VizLine {
            start: [x, 0.0, 0.0],
            end: [x + 0.5, 0.0, 0.0],
            ..VizLine::default()
        };
        let lines = [segment(0.0), segment(1.0), segment(2.0), segment(3.0)];
        let arcs = [VizArc {
            first_line: 1,
            line_count: 3,
            ..VizArc::default()
        }];
        let commands = [
            command(VizOp::CircleArc, 0),
            command(VizOp::Triangle, 0),
            command(VizOp::Line, 0),
        ];
        let list = DrawList {
            commands: &commands,
            lines: &lines,
            arcs: &arcs,
            ..DrawList::default()
        };
        let mut starts = Vec::new();
        for_each_line(&list, |line| starts.push(line.start[0]));
        assert_eq!(starts, [1.0, 2.0, 3.0, 0.0]);
    }
}
