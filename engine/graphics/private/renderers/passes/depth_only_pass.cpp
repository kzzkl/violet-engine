#include "graphics/renderers/passes/depth_only_pass.hpp"
#include "graphics/render_scene/render_scene_mesh.hpp"

namespace violet
{
struct depth_only_vs : public mesh_vs
{
    static constexpr std::string_view path = "assets/shaders/depth_only.hlsl";
};

void depth_only_pass::add(render_graph& graph, const parameter& parameter)
{
    rdg_scope scope(graph, "Depth Only");

    struct pass_data
    {
        const render_context* context;
    };

    graph.add_pass<pass_data>(
        "Depth Only Pass",
        RDG_PASS_RASTER,
        [&](pass_data& data, rdg_pass& pass)
        {
            pass.set_depth_stencil(
                parameter.depth_buffer,
                parameter.clear ? RHI_ATTACHMENT_LOAD_OP_CLEAR : RHI_ATTACHMENT_LOAD_OP_LOAD,
                RHI_ATTACHMENT_STORE_OP_STORE);

            data.context = &graph.get_context();
        },
        [](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            // command.set_pipeline({
            //     .vertex_shader = device.get_shader<depth_only_vs>(),
            //     .rasterizer_state = device.get_rasterizer_state(parameter.cull_mode),
            //     .depth_stencil_state = device.get_depth_stencil_state(
            //         true,
            //         true,
            //         parameter.depth_compare_op,
            //         parameter.stencil_enable,
            //         parameter.stencil_front,
            //         parameter.stencil_back),
            //     .primitive_topology = parameter.primitive_topology,
            // });

            // command.set_viewport();
            // command.set_scissor();

            // auto* material_manager = device.get_material_manager();

            // const auto& render_batches =
            //     data.context->get_module<render_scene_mesh>().get_render_batches();

            // render_batches.each_pipeline(
            //     SURFACE_TYPE_OPAQUE,
            //     [&](render_id shader_id,
            //         render_id pipeline_id,
            //         const std::vector<render_id>& batch_ids)
            //     {
            //         material_manager->get_material_shader(shader_id);
            //     });
        });

    // rdg_raster_pipeline pipeline = {
    //     .vertex_shader = device.get_shader<depth_only_vs>(),
    //     .rasterizer_state = device.get_rasterizer_state(parameter.cull_mode),
    //     .depth_stencil_state = device.get_depth_stencil_state(
    //         true,
    //         true,
    //         parameter.depth_compare_op,
    //         parameter.stencil_enable,
    //         parameter.stencil_front,
    //         parameter.stencil_back),
    //     .primitive_topology = parameter.primitive_topology,
    // };

    // mesh_pass::attachment depth_buffer = {
    //     .texture = parameter.depth_buffer,
    //     .store_op = RHI_ATTACHMENT_STORE_OP_STORE,
    //     .load_op = parameter.clear ? RHI_ATTACHMENT_LOAD_OP_CLEAR : RHI_ATTACHMENT_LOAD_OP_LOAD,
    // };

    // graph.add_pass<mesh_pass>({
    //     .draw_commands = parameter.draw_commands,
    //     .draw_counts = parameter.draw_counts,
    //     .draw_infos = parameter.draw_infos,
    //     .depth_buffer = depth_buffer,
    //     .surface_type = parameter.surface_type,
    //     .override_pipeline = pipeline,
    // });
}
} // namespace violet