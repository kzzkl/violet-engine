#include "graphics/renderers/path_tracing_renderer.hpp"
#include "graphics/extensions/ray_tracing_extension.hpp"
#include "graphics/material_manager.hpp"
#include "graphics/render_scene/render_scene_ray_tracing.hpp"
#include "graphics/renderers/passes/blit_pass.hpp"

namespace violet
{
namespace
{
struct rt_cull : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/ray_tracing/cull.hlsl";

    struct constant_data
    {
        std::uint32_t meshes;
        std::uint32_t mesh_count;
        std::uint32_t tlas_instances;
        std::uint32_t tlas_high_water_mark;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
        {.space = 1, .desc = scene},
    };
};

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
    static constexpr std::string_view path = "assets/shaders/ray_tracing/material_hit.hlsl";
};

struct rt_rahit : public shader_rahit
{
    static constexpr std::string_view path = "assets/shaders/ray_tracing/material_hit.hlsl";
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

            if (shader.variant_flags & SHADER_VARIANT_OPACITY_CUTOFF)
            {
                std::vector<std::wstring> defines(shader.defines.begin(), shader.defines.end());
                defines.emplace_back(L"-DSHADER_VARIANT_OPACITY_CUTOFF");

                pipeline.shaders.push_back(device.get_shader<rt_rahit>(defines));
            }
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

        std::uint32_t shader_offset = 2;
        for (const auto& shader : shaders)
        {
            violet::rhi_ray_tracing_shader_group group = {
                .type = RHI_RAY_TRACING_SHADER_GROUP_TYPE_TRIANGLES_HIT_GROUP,
                .closest_hit_shader = shader_offset++,
            };

            if (shader.variant_flags & SHADER_VARIANT_OPACITY_CUTOFF)
            {
                group.any_hit_shader = shader_offset++;
            }

            pipeline.groups.push_back(group);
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

    build_tlas(graph);

    add_ray_tracing_pass(graph);

    add_present_pass(graph);
}

void path_tracing_renderer::build_tlas(render_graph& graph)
{
    const auto& ray_tracing_module = graph.get_context().get_module<render_scene_ray_tracing>();

    struct tlas_instance
    {
        mat3x4f_gpu transform;
        std::uint32_t instanceCustomIndex : 24;
        std::uint32_t mask : 8;
        std::uint32_t instanceShaderBindingTableRecordOffset : 24;
        std::uint32_t flags : 8;
        std::uint64_t accelerationStructureReference;
    };

    rdg_buffer* tlas_instances = graph.add_buffer(
        "TLAS Instances",
        sizeof(tlas_instance) * ray_tracing_module.get_tlas_high_water_mark(),
        RHI_BUFFER_STORAGE | RHI_BUFFER_ACCELERATION_STRUCTURE_BUILD_INPUT |
            RHI_BUFFER_DEVICE_ADDRESS);

    struct cull_pass_data
    {
        rhi_buffer_srv* meshes;
        std::uint32_t mesh_count;
        rdg_buffer_uav tlas_instances;
        std::uint32_t tlas_high_water_mark;
    };

    graph.add_pass<cull_pass_data>(
        "Ray Tracing Cull",
        RDG_PASS_COMPUTE,
        [&](cull_pass_data& data, rdg_pass& pass)
        {
            data.meshes = ray_tracing_module.get_mesh_buffer()->get_srv();
            data.mesh_count = ray_tracing_module.get_mesh_count();

            data.tlas_instances = pass.add_buffer_uav(tlas_instances, RHI_PIPELINE_STAGE_COMPUTE);
            data.tlas_high_water_mark = ray_tracing_module.get_tlas_high_water_mark();
        },
        [](const cull_pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline(device.get_pipeline({
                .compute_shader = device.get_shader<rt_cull>(),
            }));

            command.set_constant(
                rt_cull::constant_data{
                    .meshes = data.meshes->get_bindless(),
                    .mesh_count = data.mesh_count,
                    .tlas_instances = data.tlas_instances.get_bindless(),
                    .tlas_high_water_mark = data.tlas_high_water_mark,
                });

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);
            command.set_parameter(1, RDG_PARAMETER_SCENE);

            command.dispatch_1d(data.tlas_high_water_mark);
        });

    struct build_pass_data
    {
        rhi_acceleration_structure* tlas;
        rdg_buffer_ref tlas_instances;
    };

    graph.add_pass<build_pass_data>(
        "Build TLAS",
        RDG_PASS_NONE,
        [&](build_pass_data& data, rdg_pass& pass)
        {
            data.tlas = ray_tracing_module.get_tlas(graph.get_context().get_camera().id);
            data.tlas_instances = pass.add_buffer(
                tlas_instances,
                RHI_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD,
                RHI_ACCESS_SHADER_READ);
        },
        [](const build_pass_data& data, rdg_command& command)
        {
            data.tlas->build(command.get_rhi(), data.tlas_instances.get_rhi());
        });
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

    const auto& ray_tracing_module = graph.get_context().get_module<render_scene_ray_tracing>();
    const auto& sbt_cache = ray_tracing_module.get_sbt_cache(pipeline, false);

    graph.add_pass<pass_data>(
        "Path Tracing",
        RDG_PASS_RAY_TRACING,
        [&](pass_data& data, rdg_pass& pass)
        {
            data.render_target =
                pass.add_texture_uav(m_render_target, RHI_PIPELINE_STAGE_RAY_TRACING);
            data.tlas_parameter =
                ray_tracing_module.get_tlas_parameter(graph.get_context().get_camera().id);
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