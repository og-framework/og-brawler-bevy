// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCrates-rationale.md · docs/OgbCrates-guards.md

use core::mem::{align_of, offset_of, size_of};
use core::slice;

use og_brawler_sys as sys;

/// What a draw-list command draws: og-brawler's `vizDrawList::VizOp`.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum VizOp {
    /// A line, `index` into [`DrawList::lines`].
    Line,
    /// A circle arc, `index` into [`DrawList::arcs`]; its segments are `lines[first_line..][..line_count]`.
    CircleArc,
    /// A triangle, `index` into [`DrawList::batches`].
    Triangle,
    /// An indexed mesh, `index` into [`DrawList::batches`].
    Mesh,
    /// A sphere, `index` into [`DrawList::spheres`].
    Sphere,
    /// A point, `index` into [`DrawList::points`].
    Point,
    /// A solid box, `index` into [`DrawList::boxes`].
    SolidBox,
}

impl VizOp {
    /// The op of a raw `OGB_VIZ_OP_*` value; `None` for a value this binding does not know.
    pub fn from_raw(raw: u32) -> Option<VizOp> {
        match raw {
            sys::OGB_VIZ_OP_LINE => Some(VizOp::Line),
            sys::OGB_VIZ_OP_CIRCLE_ARC => Some(VizOp::CircleArc),
            sys::OGB_VIZ_OP_TRIANGLE => Some(VizOp::Triangle),
            sys::OGB_VIZ_OP_MESH => Some(VizOp::Mesh),
            sys::OGB_VIZ_OP_SPHERE => Some(VizOp::Sphere),
            sys::OGB_VIZ_OP_POINT => Some(VizOp::Point),
            sys::OGB_VIZ_OP_SOLID_BOX => Some(VizOp::SolidBox),
            _ => None,
        }
    }
}

/// One draw-list command, in submission order.
#[repr(C)]
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct VizCommand {
    /// An `OGB_VIZ_OP_*` value; see [`VizOp::from_raw`].
    pub op: u32,
    /// The storage key of the brawler that drew it.
    pub owner: u32,
    /// The index into the op's buffer.
    pub index: u32,
}

/// One triangle or mesh vertex: simulation frame, metres relative to the anchor, and its batch's colour.
#[repr(C)]
#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub struct VizVertex {
    /// The position.
    pub position: [f32; 3],
    /// The colour, sRGB8 r, g, b and alpha.
    pub rgba: [u8; 4],
}

/// One line, or one segment of an arc.
#[repr(C)]
#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub struct VizLine {
    /// The start.
    pub start: [f32; 3],
    /// The end.
    pub end: [f32; 3],
    /// The thickness, metres.
    pub thickness: f32,
    /// og-brawler's palette colour id.
    pub color_id: u32,
    /// The colour, sRGB8 r, g, b and alpha.
    pub rgba: [u8; 4],
}

/// One circle arc; its segments are lines in [`DrawList::lines`].
#[repr(C)]
#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub struct VizArc {
    /// The centre.
    pub center: [f32; 3],
    /// The direction the arc is centred on.
    pub direction: [f32; 3],
    /// The radius, metres.
    pub radius: f32,
    /// The half angle, radians.
    pub half_angle: f32,
    /// The thickness, metres.
    pub thickness: f32,
    /// og-brawler's palette colour id.
    pub color_id: u32,
    /// The colour, sRGB8 r, g, b and alpha.
    pub rgba: [u8; 4],
    /// The first segment in [`DrawList::lines`].
    pub first_line: u32,
    /// The number of segments.
    pub line_count: u32,
}

/// One triangle or mesh: a range of vertices and of indices.
#[repr(C)]
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct VizBatch {
    /// The first vertex in [`DrawList::vertices`].
    pub first_vertex: u32,
    /// The number of vertices.
    pub vertex_count: u32,
    /// The first index in [`DrawList::indices`].
    pub first_index: u32,
    /// The number of indices.
    pub index_count: u32,
    /// og-brawler's palette colour id.
    pub color_id: u32,
    /// The batch colour, sRGB8 r, g, b and alpha.
    pub rgba: [u8; 4],
}

/// One sphere; a positive `lifetime` makes it a timed sphere, which [`DrawList::timed_spheres`] carries.
#[repr(C)]
#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub struct VizSphere {
    /// The centre.
    pub center: [f32; 3],
    /// The radius, metres.
    pub radius: f32,
    /// og-brawler's palette colour id.
    pub color_id: u32,
    /// The lifetime, seconds; zero or less draws for this frame only.
    pub lifetime: f32,
    /// The colour, sRGB8 r, g, b and alpha.
    pub rgba: [u8; 4],
}

/// One point.
#[repr(C)]
#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub struct VizPoint {
    /// The position.
    pub position: [f32; 3],
}

/// One solid box.
#[repr(C)]
#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub struct VizBox {
    /// The centre.
    pub position: [f32; 3],
    /// The rotation, a column-major 3×3 matrix.
    pub rotation: [f32; 9],
    /// The half extents, metres.
    pub extents: [f32; 3],
    /// og-brawler's palette colour id.
    pub color_id: u32,
    /// The colour, sRGB8 r, g, b and alpha.
    pub rgba: [u8; 4],
}

/// One live timed sphere: a sphere drawn with a positive lifetime, kept until it runs out.
#[repr(C)]
#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub struct TimedSphere {
    /// The centre.
    pub center: [f32; 3],
    /// The radius, metres.
    pub radius: f32,
    /// og-brawler's palette colour id.
    pub color_id: u32,
    /// The colour, sRGB8 r, g, b and alpha.
    pub rgba: [u8; 4],
    /// The storage key of the brawler that drew it.
    pub owner: u32,
    /// The seconds it has left.
    pub remaining_seconds: f32,
}

macro_rules! same_layout {
    ($ours:ty, $raw:ty, $($field:ident),+) => {
        const _: () = {
            assert!(size_of::<$ours>() == size_of::<$raw>());
            assert!(align_of::<$ours>() == align_of::<$raw>());
            $(assert!(offset_of!($ours, $field) == offset_of!($raw, $field));)+
        };
    };
}

same_layout!(VizCommand, sys::ogb_viz_command, op, owner, index);
same_layout!(VizVertex, sys::ogb_viz_vertex, position, rgba);
same_layout!(
    VizLine,
    sys::ogb_viz_line,
    start,
    end,
    thickness,
    color_id,
    rgba
);
same_layout!(
    VizArc,
    sys::ogb_viz_arc,
    center,
    direction,
    radius,
    half_angle,
    thickness,
    color_id,
    rgba,
    first_line,
    line_count
);
same_layout!(
    VizBatch,
    sys::ogb_viz_batch,
    first_vertex,
    vertex_count,
    first_index,
    index_count,
    color_id,
    rgba
);
same_layout!(
    VizSphere,
    sys::ogb_viz_sphere,
    center,
    radius,
    color_id,
    lifetime,
    rgba
);
same_layout!(VizPoint, sys::ogb_viz_point, position);
same_layout!(
    VizBox,
    sys::ogb_viz_box,
    position,
    rotation,
    extents,
    color_id,
    rgba
);
same_layout!(
    TimedSphere,
    sys::ogb_viz_timed_sphere,
    center,
    radius,
    color_id,
    rgba,
    owner,
    remaining_seconds
);

/// This frame's draw list: og-brawler's `VizDrawList` of every visualized brawler, borrowed from the peer until its next frame.
#[derive(Debug, Clone, Copy, Default)]
pub struct DrawList<'a> {
    /// The commands, in submission order.
    pub commands: &'a [VizCommand],
    /// The triangle and mesh vertices.
    pub vertices: &'a [VizVertex],
    /// The triangle and mesh indices, into `vertices`.
    pub indices: &'a [u32],
    /// The lines, arc segments included.
    pub lines: &'a [VizLine],
    /// The arcs.
    pub arcs: &'a [VizArc],
    /// The triangles and meshes.
    pub batches: &'a [VizBatch],
    /// The spheres drawn this frame; a positive `lifetime` one is also in `timed_spheres`.
    pub spheres: &'a [VizSphere],
    /// The points.
    pub points: &'a [VizPoint],
    /// The solid boxes.
    pub boxes: &'a [VizBox],
    /// The live timed spheres, this frame's included.
    pub timed_spheres: &'a [TimedSphere],
    /// The commands refused this frame because a buffer was full.
    pub overflow_count: u32,
    /// The brawlers visualized this frame.
    pub brawler_count: u32,
    /// The frames visualized so far; zero before the first.
    pub frame: u64,
    /// The commands refused over every frame so far.
    pub overflow_total: u64,
}

unsafe fn view<'a, Raw, Ours>(data: *const Raw, count: u32) -> &'a [Ours] {
    const { assert!(size_of::<Raw>() == size_of::<Ours>() && align_of::<Raw>() == align_of::<Ours>()) };
    if data.is_null() || count == 0 {
        return &[];
    }
    unsafe { slice::from_raw_parts(data.cast::<Ours>(), count as usize) }
}

impl<'a> DrawList<'a> {
    pub(crate) unsafe fn from_raw(raw: &sys::ogb_present) -> DrawList<'a> {
        unsafe {
            DrawList {
                commands: view(raw.commands, raw.command_count),
                vertices: view(raw.vertices, raw.vertex_count),
                indices: view(raw.indices, raw.index_count),
                lines: view(raw.lines, raw.line_count),
                arcs: view(raw.arcs, raw.arc_count),
                batches: view(raw.batches, raw.batch_count),
                spheres: view(raw.spheres, raw.sphere_count),
                points: view(raw.points, raw.point_count),
                boxes: view(raw.boxes, raw.box_count),
                timed_spheres: view(raw.timed_spheres, raw.timed_sphere_count),
                overflow_count: raw.overflow_count,
                brawler_count: raw.viz_brawler_count,
                frame: raw.viz_frame,
                overflow_total: raw.overflow_total,
            }
        }
    }

    /// Whether this frame drew nothing and holds no timed sphere.
    pub fn is_empty(&self) -> bool {
        self.commands.is_empty() && self.timed_spheres.is_empty()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn every_raw_op_maps_to_its_viz_op_and_an_unknown_one_to_none() {
        let ops = [
            (sys::OGB_VIZ_OP_LINE, VizOp::Line),
            (sys::OGB_VIZ_OP_CIRCLE_ARC, VizOp::CircleArc),
            (sys::OGB_VIZ_OP_TRIANGLE, VizOp::Triangle),
            (sys::OGB_VIZ_OP_MESH, VizOp::Mesh),
            (sys::OGB_VIZ_OP_SPHERE, VizOp::Sphere),
            (sys::OGB_VIZ_OP_POINT, VizOp::Point),
            (sys::OGB_VIZ_OP_SOLID_BOX, VizOp::SolidBox),
        ];
        for (raw, op) in ops {
            assert_eq!(VizOp::from_raw(raw), Some(op));
        }
        assert_eq!(VizOp::from_raw(0), None);
        assert_eq!(VizOp::from_raw(8), None);
    }

    #[test]
    fn a_null_or_empty_raw_list_is_an_empty_draw_list() {
        let raw = sys::ogb_present {
            vertex_count: 5,
            ..Default::default()
        };
        let list = unsafe { DrawList::from_raw(&raw) };
        assert!(list.vertices.is_empty());
        assert!(list.is_empty());
    }

    #[test]
    fn the_raw_buffers_are_read_in_place() {
        let lines = [sys::ogb_viz_line {
            start: [1.0, 2.0, 3.0],
            end: [4.0, 5.0, 6.0],
            thickness: 0.5,
            color_id: 7,
            rgba: [10, 20, 30, 40],
        }];
        let commands = [sys::ogb_viz_command {
            op: sys::OGB_VIZ_OP_LINE,
            owner: 3,
            index: 0,
        }];
        let raw = sys::ogb_present {
            commands: commands.as_ptr(),
            command_count: 1,
            lines: lines.as_ptr(),
            line_count: 1,
            viz_frame: 9,
            ..Default::default()
        };
        let list = unsafe { DrawList::from_raw(&raw) };
        assert!(core::ptr::eq(
            list.lines.as_ptr().cast::<sys::ogb_viz_line>(),
            lines.as_ptr()
        ));
        assert_eq!(list.lines[0].end, [4.0, 5.0, 6.0]);
        assert_eq!(list.lines[0].rgba, [10, 20, 30, 40]);
        assert_eq!(VizOp::from_raw(list.commands[0].op), Some(VizOp::Line));
        assert_eq!(list.commands[0].owner, 3);
        assert_eq!(list.frame, 9);
        assert!(!list.is_empty());
    }
}
