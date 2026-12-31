#include "graphics/renderers/passes/debug/bounds_projection_pass.hpp"
#include "graphics/render_scene/render_scene_mesh.hpp"

namespace violet
{
namespace
{
struct bounds_projection_vs : public shader_vs
{
    static constexpr std::string_view path = "assets/shaders/debug/bounds_projection.hlsl";
};

struct bounds_projection_gs : public shader_gs
{
    static constexpr std::string_view path = "assets/shaders/debug/bounds_projection.hlsl";

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = shader::bindless},
        {.space = 1, .desc = shader::scene},
        {.space = 2, .desc = shader::camera},
    };
};

struct bounds_projection_fs : public shader_fs
{
    static constexpr std::string_view path = "assets/shaders/debug/bounds_projection.hlsl";
};
} // namespace

void bounds_projection_pass::add(
    render_graph& graph,
    const render_context& context,
    const parameter& parameter)
{
    struct pass_data
    {
    };

    graph.add_pass<pass_data>(
        "Bounds Projection Pass",
        RDG_PASS_RASTER,
        [&](pass_data& data, rdg_pass& pass)
        {
            pass.add_render_target(parameter.render_target, RHI_ATTACHMENT_LOAD_OP_LOAD);
        },
        [&context](const pass_data& data, rdg_command& command)
        {
            command.set_viewport(context.get_viewport());
            command.set_scissor(context.get_scissor_rects());

            auto& device = render_device::instance();
            rdg_raster_pipeline pipeline = {
                .vertex_shader = device.get_shader<bounds_projection_vs>(),
                .geometry_shader = device.get_shader<bounds_projection_gs>(),
                .fragment_shader = device.get_shader<bounds_projection_fs>(),
                .primitive_topology = RHI_PRIMITIVE_TOPOLOGY_POINT_LIST,
            };

            command.set_pipeline(pipeline);
            command.set_parameter(0, RDG_PARAMETER_BINDLESS);
            command.set_parameter(1, context.get_scene_parameter());
            command.set_parameter(2, context.get_camera_parameter());
            command.draw(0, context.get_module<render_scene_mesh>().get_instance_count());
        });
}
} // namespace violet