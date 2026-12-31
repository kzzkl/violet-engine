#include "graphics/debug_drawer.hpp"
#include "components/mesh_component.hpp"
#include "components/scene_component.hpp"
#include "components/transform_component.hpp"
#include "graphics/shading_models/unlit_shading_model.hpp"

namespace violet
{
namespace
{
constexpr std::size_t DEBUG_DRAW_MAX_LINES = 1024ull * 128;

class debug_material : public material
{
public:
    debug_material()
        : material("debug_drawer")
    {
        set_cull_mode(RHI_CULL_MODE_NONE);
        set_polygon_mode(RHI_POLYGON_MODE_FILL);
        set_primitive_topology(RHI_PRIMITIVE_TOPOLOGY_LINE_LIST);

        set_shading_model<unlit_shading_model>();
        set_surface(SURFACE_TYPE_OPAQUE);
    }
};
} // namespace

debug_drawer::debug_drawer()
    : system("debug drawer")
{
}

bool debug_drawer::initialize(const dictionary& config)
{
    m_geometry = std::make_unique<geometry>();

    geometry_builder builder;
    builder.set_vertex_count(DEBUG_DRAW_MAX_LINES * 2)
        .set_index_count(DEBUG_DRAW_MAX_LINES * 2)
        .set_position_stride(sizeof(vec3f))
        .set_index_stride(sizeof(std::uint32_t))
        .set_custom_stride(0, sizeof(std::uint32_t))
        .add_section({
            .index_count = DEBUG_DRAW_MAX_LINES * 2,
        });

    m_geometry->initialize(builder);

    m_material = std::make_unique<debug_material>();
    m_material->set_primitive_topology(RHI_PRIMITIVE_TOPOLOGY_LINE_LIST);

    auto& world = get_world();

    m_object = world.create();
    world.add_component<transform_component, mesh_component, scene_component>(m_object);

    auto& mesh = world.get_component<mesh_component>(m_object);
    mesh.geometry = m_geometry.get();
    mesh.flags = MESH_SKIP_FRUSTUM_CULL | MESH_SKIP_OCCLUSION_CULL;
    mesh.materials.push_back(m_material.get());

    auto& task_graph = get_task_graph();
    auto& post_update_group = task_graph.get_group("PostUpdate");
    task_graph.add_task()
        .set_name("Debug Drawer Update")
        .set_group(post_update_group)
        .set_affinity(TASK_AFFINITY_MAIN)
        .set_execute(
            [&]()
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
            });

    return true;
}
} // namespace violet
