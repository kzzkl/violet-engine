#include "graphics/renderers/passes/mesh_pass.hpp"
#include "graphics/render_scene/render_scene_mesh.hpp"

namespace violet
{
void mesh_pass::add(render_graph& graph, const parameter& parameter)
{
    struct pass_data
    {
        rdg_buffer_ref mesh_draw_commands;
        rdg_buffer_ref mesh_draw_counts;
        rdg_buffer_srv mesh_draw_infos;

        rdg_buffer_ref cluster_draw_commands;
        rdg_buffer_ref cluster_draw_counts;
        rdg_buffer_srv cluster_draw_infos;
    };

    const auto& primary_batcher =
        graph.get_context().get_module<render_scene_mesh>().get_primary_batcher();

    graph.add_pass<pass_data>(
        "Mesh Pass",
        RDG_PASS_RASTER,
        [&](pass_data& data, rdg_pass& pass)
        {
            for (const auto& attachment : parameter.render_targets)
            {
                pass.add_render_target(
                    attachment.texture,
                    attachment.load_op,
                    attachment.store_op,
                    0,
                    0,
                    attachment.clear_value);
            }

            if (parameter.depth_buffer.texture != nullptr)
            {
                pass.set_depth_stencil(
                    parameter.depth_buffer.texture,
                    parameter.depth_buffer.load_op,
                    parameter.depth_buffer.store_op,
                    0,
                    0,
                    parameter.depth_buffer.clear_value);
            }

            if (parameter.mesh_draw_commands != nullptr)
            {
                data.mesh_draw_commands = pass.add_buffer(
                    parameter.mesh_draw_commands,
                    RHI_PIPELINE_STAGE_DRAW_INDIRECT,
                    RHI_ACCESS_INDIRECT_COMMAND_READ);
                data.mesh_draw_counts = pass.add_buffer(
                    parameter.mesh_draw_counts,
                    RHI_PIPELINE_STAGE_DRAW_INDIRECT,
                    RHI_ACCESS_INDIRECT_COMMAND_READ);
                data.mesh_draw_infos =
                    pass.add_buffer_srv(parameter.mesh_draw_infos, RHI_PIPELINE_STAGE_VERTEX);
            }

            if (parameter.cluster_draw_commands != nullptr)
            {
                data.cluster_draw_commands = pass.add_buffer(
                    parameter.cluster_draw_commands,
                    RHI_PIPELINE_STAGE_DRAW_INDIRECT,
                    RHI_ACCESS_INDIRECT_COMMAND_READ);
                data.cluster_draw_counts = pass.add_buffer(
                    parameter.cluster_draw_counts,
                    RHI_PIPELINE_STAGE_DRAW_INDIRECT,
                    RHI_ACCESS_INDIRECT_COMMAND_READ);
                data.cluster_draw_infos =
                    pass.add_buffer_srv(parameter.cluster_draw_infos, RHI_PIPELINE_STAGE_VERTEX);
            }
        },
        [&primary_batcher,
         pipeline_selector =
             parameter.pipeline_selector](const pass_data& data, rdg_command& command)
        {
            bool first_batch = true;

            command.set_viewport();
            command.set_scissor();
            auto max_mesh_draw_calls = 0;
            if (data.mesh_draw_commands)
            {
                max_mesh_draw_calls = static_cast<std::uint32_t>(
                    data.mesh_draw_commands.get_size() / sizeof(shader::draw_indexed_command));
            }

            auto max_cluster_draw_calls = 0;
            if (data.cluster_draw_commands)
            {
                max_cluster_draw_calls = static_cast<std::uint32_t>(
                    data.cluster_draw_commands.get_size() / sizeof(shader::draw_command));
            }

            for (const auto& pipeline_batch : primary_batcher.get_pipeline_batches())
            {
                if (pipeline_batch.is_empty())
                {
                    continue;
                }

                auto pipeline = pipeline_selector(pipeline_batch);
                if (!pipeline)
                {
                    continue;
                }

                rdg_buffer_ref draw_commands;
                rdg_buffer_ref draw_counts;
                rdg_buffer_srv draw_infos;

                if (pipeline_batch.is_cluster())
                {
                    draw_commands = data.cluster_draw_commands;
                    draw_counts = data.cluster_draw_counts;
                    draw_infos = data.cluster_draw_infos;
                }
                else
                {
                    draw_commands = data.mesh_draw_commands;
                    draw_counts = data.mesh_draw_counts;
                    draw_infos = data.mesh_draw_infos;
                }

                command.set_pipeline(*pipeline);

                if (first_batch)
                {
                    command.set_parameter(0, RDG_PARAMETER_BINDLESS);
                    command.set_parameter(1, RDG_PARAMETER_SCENE);
                    command.set_parameter(2, RDG_PARAMETER_CAMERA);
                    first_batch = false;
                }

                primary_batcher.each_geometry_batch(
                    pipeline_batch,
                    [&](render_id geometry_batch_id,
                        const primary_batcher::geometry_batch& geometry_batch)
                    {
                        command.set_constant(
                            mesh_vs::constant_data{
                                .draw_infos = draw_infos.get_bindless(),
                            });

                        if (pipeline_batch.is_cluster())
                        {
                            command.draw_indirect(
                                draw_commands.get_rhi(),
                                geometry_batch.instance_offset * sizeof(shader::draw_command),
                                draw_counts.get_rhi(),
                                geometry_batch_id * sizeof(std::uint32_t),
                                std::min(
                                    geometry_batch.instance_count,
                                    max_cluster_draw_calls - geometry_batch.instance_offset));
                        }
                        else
                        {
                            command.set_index_buffer(
                                geometry_batch.index_buffer,
                                sizeof(std::uint32_t));

                            command.draw_indexed_indirect(
                                draw_commands.get_rhi(),
                                geometry_batch.instance_offset *
                                    sizeof(shader::draw_indexed_command),
                                draw_counts.get_rhi(),
                                geometry_batch_id * sizeof(std::uint32_t),
                                std::min(
                                    geometry_batch.instance_count,
                                    max_mesh_draw_calls - geometry_batch.instance_offset));
                        }
                    });
            }
        });
}
} // namespace violet