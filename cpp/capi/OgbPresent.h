#pragma once
// SPDX-License-Identifier: BUSL-1.1
// docs/OgbPresent-rationale.md · docs/OgbPresent-guards.md

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "og_brawler.h"
#include "OGBrawler/Presentation/BrawlerPresentation.h"
#include "OGBrawler/Presentation/VizDrawList.h"

namespace ogbPresent
{
static_assert(OGB_VIZ_OP_LINE == static_cast<uint32_t>(vizDrawList::VizOp::Line)
		&& OGB_VIZ_OP_CIRCLE_ARC == static_cast<uint32_t>(vizDrawList::VizOp::CircleArc)
		&& OGB_VIZ_OP_TRIANGLE == static_cast<uint32_t>(vizDrawList::VizOp::Triangle)
		&& OGB_VIZ_OP_MESH == static_cast<uint32_t>(vizDrawList::VizOp::Mesh)
		&& OGB_VIZ_OP_SPHERE == static_cast<uint32_t>(vizDrawList::VizOp::Sphere)
		&& OGB_VIZ_OP_POINT == static_cast<uint32_t>(vizDrawList::VizOp::Point)
		&& OGB_VIZ_OP_SOLID_BOX == static_cast<uint32_t>(vizDrawList::VizOp::SolidBox),
	"OGB_VIZ_OP_* are og-brawler's vizDrawList::VizOp values, value for value");
static_assert(sizeof(ogb_viz_box::rotation) == sizeof(glm::mat3), "ogb_viz_box::rotation holds a glm::mat3's nine floats");

struct NullLogger
{
	void logVec3(const char*, const glm::vec3&) const {}
	void logInt(const char*, int) const {}
};

inline void copy3(float (&out)[3], const glm::vec3& value)
{
	out[0] = value.x;
	out[1] = value.y;
	out[2] = value.z;
}

inline void copyColor(uint8_t (&out)[4], const vizPalette::Srgb8Color& color)
{
	out[0] = color.r;
	out[1] = color.g;
	out[2] = color.b;
	out[3] = color.a;
}

template <typename T>
const T* viewOf(const T* data, std::size_t count)
{
	return count == 0u ? nullptr : data;
}

template <typename AllocatorT = std::allocator<std::byte>>
class BasicPeerViz
{
	template <typename T>
	using Vector = std::vector<T, typename std::allocator_traits<AllocatorT>::template rebind_alloc<T>>;

public:
	explicit BasicPeerViz(const vizDrawList::VizDrawListCapacity& capacity = vizDrawList::kDefaultCapacity,
		const AllocatorT& allocator = AllocatorT())
		: m_list(capacity, allocator)
		, m_timed(capacity.spheres, allocator)
		, m_commands(allocator)
		, m_vertices(allocator)
		, m_indices(allocator)
		, m_lines(allocator)
		, m_arcs(allocator)
		, m_batches(allocator)
		, m_spheres(allocator)
		, m_points(allocator)
		, m_boxes(allocator)
		, m_timedSpheres(allocator)
	{
		// ⛔G-01  docs/OgbPresent-guards.md
		m_commands.reserve(capacity.commands);
		m_vertices.reserve(capacity.vertices);
		m_indices.reserve(capacity.indices);
		m_lines.reserve(capacity.lines);
		m_arcs.reserve(capacity.arcs);
		m_batches.reserve(capacity.batches);
		m_spheres.reserve(capacity.spheres);
		m_points.reserve(capacity.points);
		m_boxes.reserve(capacity.boxes);
		m_timedSpheres.reserve(capacity.spheres);
	}

	BasicPeerViz(const BasicPeerViz&) = delete;
	BasicPeerViz& operator=(const BasicPeerViz&) = delete;

	void begin()
	{
		// ⛔G-02  docs/OgbPresent-guards.md
		m_timed.advance(m_pendingAdvanceSeconds);
		m_pendingAdvanceSeconds = 0.f;
		m_list.clear();
		m_brawlers = 0u;
	}

	template <typename SessionT, typename LocalInputT>
	brawlerPresentation::VisualizedFrame visualize(SessionT& session, unsigned int ownKey, const LocalInputT* localInput,
		const simulatableBrawler::StaticData& staticData, brawlerPresentation::BrawlerVizStates& states,
		const brawlerPresentation::PresentationOptions& options, float deltaSeconds)
	{
		const brawlerPresentation::VisualizedFrame frame = brawlerPresentation::visualizeBrawler(session, ownKey, localInput,
			staticData, states, vizDrawList::BasicDrawListRenderer<AllocatorT>(m_list, ownKey), NullLogger{}, options, deltaSeconds);
		if (frame.state != nullptr)
			++m_brawlers;
		return frame;
	}

	void end(float deltaSeconds)
	{
		m_timed.collect(m_list);
		m_pendingAdvanceSeconds = deltaSeconds;
		const uint32_t timedOverflow = m_timed.overflowCount();
		m_frameOverflow = m_list.overflowCount() + (timedOverflow - m_timedOverflowSeen);
		m_timedOverflowSeen = timedOverflow;
		m_overflowTotal += m_frameOverflow;
		publish();
		++m_frames;
	}

	void writeView(ogb_present& out) const
	{
		out.commands = viewOf(m_commands.data(), m_commands.size());
		out.vertices = viewOf(m_vertices.data(), m_vertices.size());
		out.indices = viewOf(m_indices.data(), m_indices.size());
		out.lines = viewOf(m_lines.data(), m_lines.size());
		out.arcs = viewOf(m_arcs.data(), m_arcs.size());
		out.batches = viewOf(m_batches.data(), m_batches.size());
		out.spheres = viewOf(m_spheres.data(), m_spheres.size());
		out.points = viewOf(m_points.data(), m_points.size());
		out.boxes = viewOf(m_boxes.data(), m_boxes.size());
		out.timed_spheres = viewOf(m_timedSpheres.data(), m_timedSpheres.size());
		out.command_count = static_cast<uint32_t>(m_commands.size());
		out.vertex_count = static_cast<uint32_t>(m_vertices.size());
		out.index_count = static_cast<uint32_t>(m_indices.size());
		out.line_count = static_cast<uint32_t>(m_lines.size());
		out.arc_count = static_cast<uint32_t>(m_arcs.size());
		out.batch_count = static_cast<uint32_t>(m_batches.size());
		out.sphere_count = static_cast<uint32_t>(m_spheres.size());
		out.point_count = static_cast<uint32_t>(m_points.size());
		out.box_count = static_cast<uint32_t>(m_boxes.size());
		out.timed_sphere_count = static_cast<uint32_t>(m_timedSpheres.size());
		out.overflow_count = m_frameOverflow;
		out.viz_brawler_count = m_brawlers;
		out.viz_frame = m_frames;
		out.overflow_total = m_overflowTotal;
	}

	const vizDrawList::BasicVizDrawList<AllocatorT>& list() const { return m_list; }
	const vizDrawList::BasicTimedPrimitives<AllocatorT>& timed() const { return m_timed; }
	uint64_t frames() const { return m_frames; }
	uint64_t overflowTotal() const { return m_overflowTotal; }

	struct BufferIdentity
	{
		const void* data = nullptr;
		std::size_t capacity = 0u;
		bool operator==(const BufferIdentity&) const = default;
	};

	std::vector<BufferIdentity> abiBuffers() const
	{
		return { identityOf(m_commands), identityOf(m_vertices), identityOf(m_indices), identityOf(m_lines), identityOf(m_arcs),
			identityOf(m_batches), identityOf(m_spheres), identityOf(m_points), identityOf(m_boxes), identityOf(m_timedSpheres) };
	}

private:
	template <typename VectorT>
	static BufferIdentity identityOf(const VectorT& vector)
	{
		return BufferIdentity{ vector.data(), vector.capacity() };
	}

	void publish()
	{
		m_commands.clear();
		for (const vizDrawList::VizCommand& command : m_list.commands())
			m_commands.push_back(ogb_viz_command{ static_cast<uint32_t>(command.op), command.owner, command.index });
		m_vertices.clear();
		for (const vizDrawList::VizVertex& vertex : m_list.vertices())
		{
			ogb_viz_vertex& out = m_vertices.emplace_back();
			copy3(out.position, vertex.position);
			copyColor(out.rgba, vertex.color);
		}
		m_indices.assign(m_list.indices().begin(), m_list.indices().end());
		m_lines.clear();
		for (const vizDrawList::VizLine& line : m_list.lines())
		{
			ogb_viz_line& out = m_lines.emplace_back();
			copy3(out.start, line.start);
			copy3(out.end, line.end);
			out.thickness = line.thickness;
			out.color_id = line.colorId;
			copyColor(out.rgba, line.color);
		}
		m_arcs.clear();
		for (const vizDrawList::VizArc& arc : m_list.arcs())
		{
			ogb_viz_arc& out = m_arcs.emplace_back();
			copy3(out.center, arc.center);
			copy3(out.direction, arc.direction);
			out.radius = arc.radius;
			out.half_angle = arc.halfAngle;
			out.thickness = arc.thickness;
			out.color_id = arc.colorId;
			copyColor(out.rgba, arc.color);
			out.first_line = arc.firstLine;
			out.line_count = arc.lineCount;
		}
		m_batches.clear();
		for (const vizDrawList::VizBatch& batch : m_list.batches())
		{
			ogb_viz_batch& out = m_batches.emplace_back();
			out.first_vertex = batch.firstVertex;
			out.vertex_count = batch.vertexCount;
			out.first_index = batch.firstIndex;
			out.index_count = batch.indexCount;
			out.color_id = batch.colorId;
			copyColor(out.rgba, batch.color);
		}
		m_spheres.clear();
		for (const vizDrawList::VizSphere& sphere : m_list.spheres())
		{
			ogb_viz_sphere& out = m_spheres.emplace_back();
			copy3(out.center, sphere.center);
			out.radius = sphere.radius;
			out.color_id = sphere.colorId;
			out.lifetime = sphere.lifetime;
			copyColor(out.rgba, sphere.color);
		}
		m_points.clear();
		for (const vizDrawList::VizPoint& point : m_list.points())
			copy3(m_points.emplace_back().position, point.position);
		m_boxes.clear();
		for (const vizDrawList::VizBox& box : m_list.boxes())
		{
			ogb_viz_box& out = m_boxes.emplace_back();
			copy3(out.position, box.position);
			for (int column = 0; column < 3; ++column)
				for (int row = 0; row < 3; ++row)
					out.rotation[column * 3 + row] = box.rotation[column][row];
			copy3(out.extents, box.extents);
			out.color_id = box.colorId;
			copyColor(out.rgba, box.color);
		}
		m_timedSpheres.clear();
		for (const vizDrawList::TimedSphere& sphere : m_timed.spheres())
		{
			ogb_viz_timed_sphere& out = m_timedSpheres.emplace_back();
			copy3(out.center, sphere.center);
			out.radius = sphere.radius;
			out.color_id = sphere.colorId;
			copyColor(out.rgba, sphere.color);
			out.owner = sphere.owner;
			out.remaining_seconds = sphere.remainingSeconds;
		}
	}

	vizDrawList::BasicVizDrawList<AllocatorT> m_list;
	vizDrawList::BasicTimedPrimitives<AllocatorT> m_timed;
	Vector<ogb_viz_command> m_commands;
	Vector<ogb_viz_vertex> m_vertices;
	Vector<uint32_t> m_indices;
	Vector<ogb_viz_line> m_lines;
	Vector<ogb_viz_arc> m_arcs;
	Vector<ogb_viz_batch> m_batches;
	Vector<ogb_viz_sphere> m_spheres;
	Vector<ogb_viz_point> m_points;
	Vector<ogb_viz_box> m_boxes;
	Vector<ogb_viz_timed_sphere> m_timedSpheres;
	float m_pendingAdvanceSeconds = 0.f;
	uint32_t m_brawlers = 0u;
	uint32_t m_frameOverflow = 0u;
	uint32_t m_timedOverflowSeen = 0u;
	uint64_t m_overflowTotal = 0u;
	uint64_t m_frames = 0u;
};

using PeerViz = BasicPeerViz<>;

const PeerViz* peerVizOf(ogb_peer* peer);
std::size_t vizStateCountOf(ogb_peer* peer);
std::size_t vizVolumeCountOf(ogb_peer* peer);

struct VizInputCounts
{
	uint64_t driven = 0u;
	uint64_t scripted = 0u;
	uint64_t none = 0u;
};

VizInputCounts vizInputCountsOf(ogb_peer* peer);

} // namespace ogbPresent
