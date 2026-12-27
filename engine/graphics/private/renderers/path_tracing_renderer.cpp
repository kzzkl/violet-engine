#include "graphics/renderers/path_tracing_renderer.hpp"
#include "graphics/extensions/ray_tracing_extension.hpp"
#include "graphics/material_manager.hpp"
#include "graphics/render_scene/render_scene_camera.hpp"
#include "graphics/render_scene/render_scene_environment.hpp"
#include "graphics/render_scene/render_scene_light.hpp"
#include "graphics/render_scene/render_scene_ray_tracing.hpp"
#include "graphics/renderers/features/atmosphere_feature.hpp"
#include "graphics/renderers/features/bloom_feature.hpp"
#include "graphics/renderers/features/eye_adaptation_feature.hpp"
#include "graphics/renderers/features/tone_mapping_feature.hpp"
#include "graphics/renderers/passes/atmosphere_pass.hpp"
#include "graphics/renderers/passes/blit_pass.hpp"
#include "graphics/renderers/passes/bloom_pass.hpp"
#include "graphics/renderers/passes/eye_adaptation_pass.hpp"
#include "graphics/renderers/passes/tone_mapping_pass.hpp"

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
    std::uint32_t sample_count;
    std::uint32_t frame_index;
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

    struct environment_data
    {
        vec3f sun_direction;
        float sun_angular_radius;
        vec3f sun_irradiance;
        float planet_radius;
        float atmosphere_radius;
        std::uint32_t skybox_texture;
        std::uint32_t sky_view_lut;
        std::uint32_t transmittance_lut;
        vec2f transmittance_lut_uv;
        std::uint32_t sky_view_lut_sampler;
    };

    static constexpr parameter environment = {
        {
            .type = RHI_PARAMETER_BINDING_TYPE_UNIFORM,
            .stages = RHI_SHADER_STAGE_MISS | RHI_SHADER_STAGE_RAYGEN,
            .size = sizeof(environment_data),
        },
    };

    static constexpr parameter_layout parameters = {
        {.space = 4, .desc = environment},
    };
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

    add_feature<eye_adaptation_feature>();
    add_feature<bloom_feature>();
    add_feature<atmosphere_feature>();
    add_feature<tone_mapping_feature>();
}

void path_tracing_renderer::on_render(render_graph& graph)
{
    m_render_extent = graph.get_context().get_render_target()->get_extent();

    prepare(graph);

    build_tlas(graph);

    add_sky_lut_pass(graph);

    add_ray_tracing_pass(graph);

    add_eye_adaptation_pass(graph);
    add_bloom_pass(graph);
    add_tone_mapping_pass(graph);
    add_present_pass(graph);

    ++m_sample_count;
}

void path_tracing_renderer::prepare(render_graph& graph)
{
    if (m_prev_matrix_vp != graph.get_context().get_camera().matrix_vp)
    {
        m_prev_matrix_vp = graph.get_context().get_camera().matrix_vp;
        m_sample_count = 0;
    }

    if (graph.get_context().get_module<render_scene_light>().is_light_changed())
    {
        m_sample_count = 0;
    }

    if (m_accum_texture == nullptr || m_accum_texture->get_extent() != m_render_extent)
    {
        auto& device = render_device::instance();

        m_accum_texture = device.create_texture(
            "Accum Texture",
            {
                .extent = m_render_extent,
                .format = RHI_FORMAT_R32G32B32A32_FLOAT,
                .flags = RHI_TEXTURE_STORAGE | RHI_TEXTURE_TRANSFER_SRC,
                .level_count = 1,
                .layer_count = 1,
                .layout = RHI_TEXTURE_LAYOUT_GENERAL,
            });

        m_sample_count = 0;
    }

    m_render_target = graph.add_texture(
        "Accum Texture",
        m_accum_texture.get(),
        RHI_TEXTURE_LAYOUT_GENERAL,
        RHI_TEXTURE_LAYOUT_GENERAL);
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

void path_tracing_renderer::add_sky_lut_pass(render_graph& graph)
{
    const auto& context = graph.get_context();
    const auto& environment_module = context.get_module<render_scene_environment>();
    const auto& camera = context.get_camera();

    if (camera.background == BACKGROUND_TYPE_SKYBOX)
    {
        m_prefilter_map = graph.add_texture(
            "Prefilter Map",
            environment_module.get_prefilter_map(),
            RHI_TEXTURE_LAYOUT_SHADER_RESOURCE,
            RHI_TEXTURE_LAYOUT_SHADER_RESOURCE);
        m_irradiance_sh = graph.add_buffer("Irradiance SH", environment_module.get_irradiance_sh());
    }
    else if (camera.background == BACKGROUND_TYPE_ATMOSPHERE)
    {
        auto* atmosphere = get_feature<atmosphere_feature>();

        m_sky_view_lut = graph.add_texture(
            "Sky View LUT",
            {.width = 192, .height = 108, .depth = 1},
            RHI_FORMAT_R11G11B10_FLOAT,
            RHI_TEXTURE_SHADER_RESOURCE | RHI_TEXTURE_STORAGE);

        rhi_extent aerial_perspective_lut_extent;
        if (atmosphere->enable_shadow)
        {
            aerial_perspective_lut_extent = {.width = 200, .height = 150, .depth = 32};
        }
        else
        {
            aerial_perspective_lut_extent = {.width = 32, .height = 32, .depth = 32};
        }

        m_aerial_perspective_lut = graph.add_texture(
            "Aerial Perspective LUT",
            aerial_perspective_lut_extent,
            RHI_FORMAT_R16G16B16A16_FLOAT,
            RHI_TEXTURE_SHADER_RESOURCE | RHI_TEXTURE_STORAGE);

        if (environment_module.is_atmosphere_dirty())
        {
            m_ibl_dirty = true;
        }

        atmosphere_lut_pass::parameter parameter = {
            .sky_view_lut = m_sky_view_lut,
            .aerial_perspective_lut = m_aerial_perspective_lut,
            .enable_shadow = atmosphere->enable_shadow,
            .enable_multi_scattering = atmosphere->enable_multi_scattering,
        };

        const auto& camera_module = context.get_module<render_scene_camera>();
        const auto& camera_data = camera_module.get_camera(camera.id);

        if (m_ibl_dirty && get_frame() % atmosphere->ibl_update_interval == 0)
        {
            m_prefilter_map = graph.add_texture(
                "Prefilter Map",
                camera_data.prefilter_map.get(),
                RHI_TEXTURE_LAYOUT_UNDEFINED,
                RHI_TEXTURE_LAYOUT_SHADER_RESOURCE);
            m_irradiance_sh = graph.add_buffer("Irradiance SH", camera_data.irradiance_sh.get());

            parameter.prefilter_map = m_prefilter_map;
            parameter.irradiance_sh = m_irradiance_sh;

            m_ibl_dirty = false;
        }
        else
        {
            m_prefilter_map = graph.add_texture(
                "Prefilter Map",
                camera_data.prefilter_map.get(),
                RHI_TEXTURE_LAYOUT_SHADER_RESOURCE,
                RHI_TEXTURE_LAYOUT_SHADER_RESOURCE);
            m_irradiance_sh = graph.add_buffer("Irradiance SH", camera_data.irradiance_sh.get());
        }

        graph.add_pass<atmosphere_lut_pass>(parameter);
    }
}

void path_tracing_renderer::add_ray_tracing_pass(render_graph& graph)
{
    rdg_scope scope(graph, "Ray Tracing");

    struct pass_data
    {
        rdg_texture_uav render_target;
        std::uint32_t sample_count;
        std::uint32_t frame_index;

        rhi_parameter* tlas_parameter;

        // Environment
        rhi_parameter* environment_parameter;

        rdg_texture_srv sky_view_lut;

        atmosphere_data atmosphere;
        vec3f sun_direction;
        vec3f sun_irradiance;

        rhi_texture_srv* transmittance_lut;
        vec2f transmittance_lut_uv;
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
            data.sample_count = m_sample_count;
            data.frame_index = get_frame();

            data.tlas_parameter =
                ray_tracing_module.get_tlas_parameter(graph.get_context().get_camera().id);

            const auto& camera = graph.get_context().get_camera();

            // Environment
            const auto& environment_module =
                graph.get_context().get_module<render_scene_environment>();

            data.environment_parameter = pass.add_parameter(rt_rmiss::environment);

            data.sky_view_lut =
                pass.add_texture_srv(m_sky_view_lut, RHI_PIPELINE_STAGE_RAY_TRACING);

            data.atmosphere = environment_module.get_atmosphere();
            data.sun_direction = environment_module.get_sun_direction();
            data.sun_irradiance = environment_module.get_sun_irradiance();

            data.transmittance_lut = environment_module.get_transmittance_lut()->get_srv();
            data.transmittance_lut_uv = get_transmittance_lut_uv(
                camera.position,
                data.sun_direction,
                data.atmosphere.planet_radius,
                data.atmosphere.atmosphere_radius);
        },
        [&sbt_cache, pipeline](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline(pipeline);

            command.set_constant(
                rt_constant_data{
                    .render_target = data.render_target.get_bindless(),
                    .sample_count = data.sample_count,
                    .frame_index = data.frame_index,
                });

            rhi_sampler* sky_view_lut_sampler = device.get_sampler({
                .mag_filter = RHI_FILTER_LINEAR,
                .min_filter = RHI_FILTER_LINEAR,
                .address_mode_u = RHI_SAMPLER_ADDRESS_MODE_REPEAT,
                .address_mode_v = RHI_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                .address_mode_w = RHI_SAMPLER_ADDRESS_MODE_REPEAT,
                .min_level = 0.0f,
                .max_level = -1.0f,
            });

            rt_rmiss::environment_data environment_data = {
                .sun_direction = data.sun_direction,
                .sun_angular_radius = data.atmosphere.sun_angular_radius,
                .sun_irradiance = data.sun_irradiance,
                .planet_radius = data.atmosphere.planet_radius,
                .atmosphere_radius = data.atmosphere.atmosphere_radius,
                .sky_view_lut = data.sky_view_lut.get_bindless(),
                .transmittance_lut = data.transmittance_lut->get_bindless(),
                .transmittance_lut_uv = data.transmittance_lut_uv,
                .sky_view_lut_sampler = sky_view_lut_sampler->get_bindless(),
            };
            data.environment_parameter->set_uniform(
                0,
                &environment_data,
                sizeof(rt_rmiss::environment_data));

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);
            command.set_parameter(1, RDG_PARAMETER_SCENE);
            command.set_parameter(2, RDG_PARAMETER_CAMERA);
            command.set_parameter(3, data.tlas_parameter);
            command.set_parameter(4, data.environment_parameter);

            command.trace_rays(
                &sbt_cache.raygen_region,
                &sbt_cache.miss_region,
                &sbt_cache.hit_region,
                &sbt_cache.callable_region,
                data.render_target.get_extent());
        });

    rdg_texture* render_target = graph.add_texture(
        "Render Target",
        m_render_extent,
        RHI_FORMAT_R16G16B16A16_FLOAT,
        RHI_TEXTURE_TRANSFER_SRC | RHI_TEXTURE_TRANSFER_DST | RHI_TEXTURE_SHADER_RESOURCE |
            RHI_TEXTURE_STORAGE);

    rhi_texture_region region = {
        .extent = m_render_extent,
        .layer_count = 1,
    };

    graph.add_pass<blit_pass>({
        .src = m_render_target,
        .src_region = region,
        .dst = render_target,
        .dst_region = region,
    });

    m_render_target = render_target;
}

void path_tracing_renderer::add_eye_adaptation_pass(render_graph& graph)
{
    auto* eye_adaptation = get_feature<eye_adaptation_feature>(true);
    if (eye_adaptation == nullptr)
    {
        return;
    }

    rdg_texture* exposure = graph.add_texture(
        "Exposure",
        eye_adaptation->get_exposure(),
        RHI_TEXTURE_LAYOUT_SHADER_RESOURCE,
        RHI_TEXTURE_LAYOUT_SHADER_RESOURCE);

    graph.add_pass<eye_adaptation_pass>({
        .render_target = m_render_target,
        .exposure = exposure,
        .exposure_bias = eye_adaptation->exposure_bias,
        .center_weight = eye_adaptation->center_weight,
        .min_ev = eye_adaptation->min_ev,
        .max_ev = eye_adaptation->max_ev,
        .low_percent = eye_adaptation->low_percent,
        .high_percent = eye_adaptation->high_percent,
        .min_brightness = eye_adaptation->min_brightness,
        .max_brightness = eye_adaptation->max_brightness,
        .speed_down = eye_adaptation->speed_down,
        .speed_up = eye_adaptation->speed_up,
        .delta_time = get_delta_time(),
        .history_valid = eye_adaptation->is_history_valid(),
    });
}

void path_tracing_renderer::add_bloom_pass(render_graph& graph)
{
    auto* bloom = get_feature<bloom_feature>(true);
    if (bloom == nullptr)
    {
        return;
    }

    graph.add_pass<bloom_pass>({
        .render_target = m_render_target,
        .threshold = bloom->threshold,
        .intensity = bloom->intensity,
        .knee = bloom->knee,
        .radius = bloom->radius,
    });
}

void path_tracing_renderer::add_tone_mapping_pass(render_graph& graph)
{
    auto* tone_mapping = get_feature<tone_mapping_feature>(true);
    if (tone_mapping == nullptr)
    {
        return;
    }

    rdg_texture* ldr_target = graph.add_texture(
        "LDR Target",
        m_render_extent,
        RHI_FORMAT_R8G8B8A8_UNORM,
        RHI_TEXTURE_TRANSFER_SRC | RHI_TEXTURE_STORAGE);

    graph.add_pass<tone_mapping_pass>({
        .hdr_texture = m_render_target,
        .ldr_texture = ldr_target,
        .mode = tone_mapping->mode,
        .dithering = tone_mapping->dithering,
        .frame = get_frame(),
    });

    m_render_target = ldr_target;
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