#include "graphics/debug_drawer.hpp"
#include "components/mesh_component.hpp"
#include "components/scene_component.hpp"
#include "components/transform_component.hpp"
#include "graphics/materials/unlit_material.hpp"

namespace violet
{
static constexpr std::size_t DEBUG_DRAW_MAX_LINES = 1024ull * 128;

debug_drawer::debug_drawer(world& world)
    : m_world(world)
{
    m_geometry = std::make_unique<geometry>();

    geometry_builder builder;
    builder.set_vertex_count(DEBUG_DRAW_MAX_LINES * 2)
        .set_index_count(DEBUG_DRAW_MAX_LINES * 2)
        .set_position_stride(sizeof(vec3f))
        .set_index_stride(sizeof(std::uint32_t))
        .add_submesh({
            .index_count = DEBUG_DRAW_MAX_LINES * 2,
        });

    m_geometry->initialize(builder);

    m_material = std::make_unique<unlit_material>();
    m_material->set_primitive_topology(RHI_PRIMITIVE_TOPOLOGY_LINE_LIST);

    m_object = world.create();
    world.add_component<transform_component, mesh_component, scene_component>(m_object);

    auto& mesh = m_world.get_component<mesh_component>(m_object);
    mesh.geometry = m_geometry.get();
    mesh.flags = MESH_SKIP_FRUSTUM_CULL | MESH_SKIP_OCCLUSION_CULL;
    mesh.submeshes.push_back({
        .index = 0,
        .material = m_material.get(),
    });
}

void debug_drawer::tick()
{
    assert(m_geometry);

    if (!m_indexes.empty())
    {
        m_geometry->set_positions(m_position);
        m_geometry->set_custom(0, m_color);
        m_geometry->set_indexes(m_indexes);
    }

    m_position.clear();
    m_color.clear();
    m_indexes.clear();
}
} // namespace violet
