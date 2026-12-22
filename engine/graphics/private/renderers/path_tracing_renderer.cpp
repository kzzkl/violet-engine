#include "graphics/renderers/path_tracing_renderer.hpp"
#include "graphics/extensions/ray_tracing_extension.hpp"
#include "graphics/material_manager.hpp"
#include "graphics/render_scene/render_scene_ray_tracing.hpp"
#include "graphics/renderers/passes/blit_pass.hpp"

namespace violet
{
namespace
{
struct rt_constant_data
{
    std::uint32_t render_target;
};

struct rt_rgen : public shader_rgen
{
    static constexpr std::string_view path = "assets/shaders/ray_tracing/basic.hlsl";

    using constant_data = rt_constant_data;

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
        {.space = 1, .desc = scene},
        {.space = 2, .desc = camera},
        {.space = 3, .desc = scene_tlas},
    };
};

struct rt_rmiss : public shader_rmiss
{
    static constexpr std::string_view path = "assets/shaders/ray_tracing/basic.hlsl";
};

struct rt_rchit : public shader_rchit
{
    static constexpr std::string_view path = "assets/shaders/ray_tracing/material_rchit.hlsl";
};

class material_pipeline_shading : public material_pipeline_ray_tracing
{
public:
    rdg_ray_tracing_pipeline get_pipeline(std::span<const shader> shaders) const override
    {
        auto& device = render_device::instance();

        rdg_ray_tracing_pipeline pipeline;

        pipeline.shaders.reserve(2 + shaders.size());
        pipeline.shaders.push_back(device.get_shader<rt_rgen>());
        pipeline.shaders.push_back(device.get_shader<rt_rmiss>());

        for (const shader& shader : shaders)
        {
            pipeline.shaders.push_back(device.get_shader<rt_rchit>(shader.defines));
        }

        pipeline.groups.reserve(2 + shaders.size());
        pipeline.groups.push_back({
            .type = RHI_RAY_TRACING_SHADER_GROUP_TYPE_GENERAL,
            .general_shader = 0,
        });
        pipeline.groups.push_back({
            .type = RHI_RAY_TRACING_SHADER_GROUP_TYPE_GENERAL,
            .general_shader = 1,
        });

        for (std::uint32_t i = 0; i < shaders.size(); ++i)
        {
            pipeline.groups.push_back({
                .type = RHI_RAY_TRACING_SHADER_GROUP_TYPE_TRIANGLES_HIT_GROUP,
                .general_shader = 2 + i,
            });
        }

        return pipeline;
    }
};
} // namespace

path_tracing_renderer::path_tracing_renderer()
{
    auto& device = render_device::instance();

    assert(device.has_extension<ray_tracing_extension>());
}

void path_tracing_renderer::on_render(render_graph& graph)
{
    m_render_extent = graph.get_context().get_render_target()->get_extent();

    m_render_target = graph.add_texture(
        "Render Target",
        m_render_extent,
        RHI_FORMAT_R16G16B16A16_FLOAT,
        RHI_TEXTURE_RENDER_TARGET | RHI_TEXTURE_SHADER_RESOURCE | RHI_TEXTURE_STORAGE |
            RHI_TEXTURE_TRANSFER_SRC);

    add_ray_tracing_pass(graph);

    add_present_pass(graph);
}

void path_tracing_renderer::add_ray_tracing_pass(render_graph& graph)
{
    struct pass_data
    {
        rdg_texture_uav render_target;

        rhi_parameter* tlas_parameter;
    };

    auto& device = render_device::instance();
    auto* material_manager = device.get_material_manager();

    rhi_ray_tracing_pipeline* pipeline =
        material_manager->get_ray_tracing_pipeline<material_pipeline_shading>();

    const auto& sbt_cache =
        graph.get_context().get_module<render_scene_ray_tracing>().get_sbt_cache(pipeline, false);

    graph.add_pass<pass_data>(
        "Path Tracing",
        RDG_PASS_RAY_TRACING,
        [&](pass_data& data, rdg_pass& pass)
        {
            data.render_target =
                pass.add_texture_uav(m_render_target, RHI_PIPELINE_STAGE_RAY_TRACING);
            data.tlas_parameter =
                graph.get_context().get_module<render_scene_ray_tracing>().get_tlas_parameter();
        },
        [&sbt_cache, pipeline](const pass_data& data, rdg_command& command)
        {
            command.set_pipeline(pipeline);

            command.set_constant(
                rt_constant_data{
                    .render_target = data.render_target.get_bindless(),
                });

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);
            command.set_parameter(1, RDG_PARAMETER_SCENE);
            command.set_parameter(2, RDG_PARAMETER_CAMERA);
            command.set_parameter(3, data.tlas_parameter);

            command.trace_rays(
                &sbt_cache.raygen_region,
                &sbt_cache.miss_region,
                &sbt_cache.hit_region,
                &sbt_cache.callable_region,
                data.render_target.get_extent());
        });
}

void path_tracing_renderer::add_present_pass(render_graph& graph)
{
    rdg_texture* camera_output = graph.add_texture(
        "Camera Output",
        graph.get_context().get_render_target(),
        RHI_TEXTURE_LAYOUT_UNDEFINED,
        RHI_TEXTURE_LAYOUT_PRESENT);

    rhi_texture_region region = {
        .offset_x = 0,
        .offset_y = 0,
        .extent = m_render_extent,
        .level = 0,
        .layer = 0,
        .layer_count = 1,
    };

    graph.add_pass<blit_pass>({
        .src = m_render_target,
        .src_region = region,
        .dst = camera_output,
        .dst_region = region,
    });

    m_render_target = camera_output;
}
} // namespace violet