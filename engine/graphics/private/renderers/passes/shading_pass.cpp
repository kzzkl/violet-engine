#include "graphics/renderers/passes/shading_pass.hpp"
#include "graphics/material_manager.hpp"
#include "graphics/render_scene/render_scene_environment.hpp"
#include "graphics/render_scene/render_scene_light.hpp"
#include "graphics/render_scene/render_scene_mesh.hpp"
#include "graphics/render_scene/render_scene_shadow.hpp"
#include "graphics/renderers/gbuffer.hpp"
#include <algorithm>
#include <format>

namespace violet
{
namespace
{
struct shading_init_worklist_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/shading/init_worklist.hlsl";

    struct constant_data
    {
        std::uint32_t shading_dispatch_buffer;
        std::uint32_t shading_model_count;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};

struct shading_build_worklist_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/shading/build_worklist.hlsl";

    struct constant_data
    {
        std::uint32_t gbuffer_normal;
        std::uint32_t worklist_buffer;
        std::uint32_t shading_dispatch_buffer;
        std::uint32_t tile_count;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};

struct shadow_mask_fs : public shader_fs
{
    static constexpr std::string_view path = "assets/shaders/shading/shadow_mask.hlsl";

    struct constant_data
    {
        std::uint32_t depth_buffer;
        std::uint32_t normal_buffer;
        std::uint32_t vsm_buffer;
        std::uint32_t vsm_virtual_page_table;
        std::uint32_t vsm_physical_shadow_map;
        std::uint32_t vsm_id;
        float normal_bias;
        float constant_bias;
        std::uint32_t sample_count;
        float sample_radius;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
        {.space = 1, .desc = scene},
        {.space = 2, .desc = camera},
    };
};

struct shading_debug_shadow_mask_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/shading/shading_debug.hlsl";
    static constexpr std::string_view entry_point = "debug_shadow_mask";

    struct constant_data
    {
        std::uint32_t shadow_mask;
        std::uint32_t debug_output;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};

struct shading_model_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/shading/shading_deferred.hlsl";

    struct constant_data
    {
        std::uint32_t gbuffers[8];
        std::uint32_t ao_buffer;
        std::uint32_t depth_buffer;
        std::uint32_t render_target;
        std::uint32_t shading_model;
        std::uint32_t worklist_buffer;
        std::uint32_t worklist_offset;
        std::uint32_t shadow_light_index;
        std::uint32_t shadow_mask;
        std::uint32_t stage;
        std::uint32_t prefilter_map;
        std::uint32_t irradiance_sh;
        std::uint32_t sun_index;
        float planet_radius;
        float atmosphere_radius;
        std::uint32_t transmittance_lut;
        std::uint32_t indirect_diffuse;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
        {.space = 1, .desc = scene},
        {.space = 2, .desc = camera},
    };
};
} // namespace

void shading_pass::add(
    render_graph& graph,
    const render_context& context,
    const parameter& parameter)
{
    rdg_scope scope(graph, "Shading Pass");

    m_shadow_mask = graph.add_texture(
        "Shadow Mask",
        parameter.render_target->get_extent(),
        RHI_FORMAT_R8_UNORM,
        RHI_TEXTURE_RENDER_TARGET | RHI_TEXTURE_SHADER_RESOURCE);

    add_clear_pass(graph, parameter);
    add_tile_classify_pass(graph, parameter);

    if (context.get_camera().background == BACKGROUND_TYPE_ATMOSPHERE)
    {
        m_sun_index = context.get_module<render_scene_environment>().get_sun_id();
    }

    const auto& light_module = context.get_module<render_scene_light>();
    const auto& shadow_module = context.get_module<render_scene_shadow>();

    // Shadow casting lights.
    for (std::uint32_t i = 0; i < shadow_module.get_shadow_light_count(); ++i)
    {
        add_shadow_mask_pass(graph, context, parameter, i);
        add_tile_shading_pass(
            graph,
            context,
            parameter,
            LIGHTING_STAGE_DIRECT_LIGHTING_SHADOWED,
            i);
    }

    // Non-shadow casting lights.
    if (light_module.get_light_count() - shadow_module.get_shadow_light_count() > 0)
    {
        add_tile_shading_pass(graph, context, parameter, LIGHTING_STAGE_DIRECT_LIGHTING_UNSHADOWED);
    }

    // Indirect lighting.
    add_tile_shading_pass(graph, context, parameter, LIGHTING_STAGE_INDIRECT_LIGHTING);
}

void shading_pass::add_clear_pass(render_graph& graph, const parameter& parameter)
{
    struct pass_data
    {
        rdg_texture_ref render_target;
    };

    graph.add_pass<pass_data>(
        "Clear Pass",
        RDG_PASS_TRANSFER,
        [&](pass_data& data, rdg_pass& pass)
        {
            data.render_target = pass.add_texture(
                parameter.render_target,
                RHI_PIPELINE_STAGE_TRANSFER,
                RHI_ACCESS_TRANSFER_WRITE,
                RHI_TEXTURE_LAYOUT_TRANSFER_DST);
        },
        [](const pass_data& data, rdg_command& command)
        {
            rhi_clear_value value = {};

            std::array<rhi_texture_region, 1> regions;
            regions[0] = {
                .extent = data.render_target.get_extent(),
                .layer_count = 1,
                .aspect = RHI_TEXTURE_ASPECT_COLOR,
            };

            command.clear_texture(data.render_target.get_rhi(), value, regions);
        });
}

void shading_pass::add_tile_classify_pass(render_graph& graph, const parameter& parameter)
{
    rdg_scope scope(graph, "Tile Classify");

    auto extent = parameter.gbuffers[0]->get_extent();
    m_tile_count = ((extent.width + tile_size - 1) / tile_size) *
                   ((extent.height + tile_size - 1) / tile_size);

    m_shading_model_count =
        render_device::instance().get_material_manager()->get_max_shading_model_id() + 1;

    std::uint32_t worklist_size = math::next_power_of_two(m_tile_count * m_shading_model_count);

    m_worklist_buffer = graph.add_buffer(
        "Worklist Buffer",
        worklist_size * sizeof(std::uint32_t),
        RHI_BUFFER_STORAGE);

    m_shading_dispatch_buffer = graph.add_buffer(
        "Shading Dispatch Buffer",
        m_shading_model_count * sizeof(shader::dispatch_command),
        RHI_BUFFER_STORAGE | RHI_BUFFER_INDIRECT);

    struct init_data
    {
        rdg_buffer_uav shading_dispatch_buffer;
    };

    graph.add_pass<init_data>(
        "Init Worklist",
        RDG_PASS_COMPUTE,
        [&](init_data& data, rdg_pass& pass)
        {
            data.shading_dispatch_buffer =
                pass.add_buffer_uav(m_shading_dispatch_buffer, RHI_PIPELINE_STAGE_COMPUTE);
        },
        [shading_model_count = m_shading_model_count](const init_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline({
                .compute_shader = device.get_shader<shading_init_worklist_cs>(),
            });
            command.set_constant(
                shading_init_worklist_cs::constant_data{
                    .shading_dispatch_buffer = data.shading_dispatch_buffer.get_bindless(),
                    .shading_model_count = shading_model_count,
                });
            command.set_parameter(0, RDG_PARAMETER_BINDLESS);

            command.dispatch_1d(shading_model_count, 32);
        });

    struct build_data
    {
        rdg_texture_srv gbuffer_normal;
        rdg_buffer_uav worklist_buffer;
        rdg_buffer_uav shading_dispatch_buffer;
    };

    graph.add_pass<build_data>(
        "Build Worklist",
        RDG_PASS_COMPUTE,
        [&](build_data& data, rdg_pass& pass)
        {
            data.gbuffer_normal = pass.add_texture_srv(
                parameter.gbuffers[GBUFFER_NORMAL],
                RHI_PIPELINE_STAGE_COMPUTE);
            data.worklist_buffer =
                pass.add_buffer_uav(m_worklist_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.shading_dispatch_buffer =
                pass.add_buffer_uav(m_shading_dispatch_buffer, RHI_PIPELINE_STAGE_COMPUTE);
        },
        [tile_count = m_tile_count](const build_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline({
                .compute_shader = device.get_shader<shading_build_worklist_cs>(),
            });
            command.set_constant(
                shading_build_worklist_cs::constant_data{
                    .gbuffer_normal = data.gbuffer_normal.get_bindless(),
                    .worklist_buffer = data.worklist_buffer.get_bindless(),
                    .shading_dispatch_buffer = data.shading_dispatch_buffer.get_bindless(),
                    .tile_count = tile_count,
                });
            command.set_parameter(0, RDG_PARAMETER_BINDLESS);

            auto extent = data.gbuffer_normal.get_extent();
            command.dispatch_2d(extent.width, extent.height, tile_size, tile_size);
        });
}

void shading_pass::add_tile_shading_pass(
    render_graph& graph,
    const render_context& context,
    const parameter& parameter,
    lighting_stage stage,
    std::uint32_t shadow_light_index) const
{
    static constexpr std::string_view stage_names[] = {
        "Direct Lighting Shadowed",
        "Direct Lighting Unshadowed",
        "Indirect Lighting",
    };

    struct pass_data
    {
        std::vector<rdg_texture_srv> gbuffers;

        rdg_texture_srv ao_buffer;
        rdg_texture_srv depth_buffer;
        rdg_texture_uav render_target;

        rdg_buffer_srv worklist_buffer;
        rdg_buffer_ref shading_dispatch_buffer;
        rdg_texture_srv shadow_mask;
        std::uint32_t shadow_light_index;
        std::uint32_t sun_index;
        float planet_radius;
        float atmosphere_radius;
        rhi_texture_srv* transmittance_lut;

        rdg_texture_srv prefilter_map;
        rdg_buffer_srv irradiance_sh;
        rdg_texture_srv indirect_diffuse;

        lighting_stage stage;

        const render_scene_mesh* mesh_module;
    };

    graph.add_pass<pass_data>(
        std::format("Tile Shading: {}", stage_names[stage]),
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            data.gbuffers.resize(parameter.gbuffers.size());
            std::ranges::transform(
                parameter.gbuffers,
                data.gbuffers.begin(),
                [&](rdg_texture* gbuffer)
                {
                    return gbuffer == nullptr ?
                               rdg_texture_srv{} :
                               pass.add_texture_srv(gbuffer, RHI_PIPELINE_STAGE_COMPUTE);
                });

            data.ao_buffer =
                parameter.ao_buffer == nullptr ?
                    rdg_texture_srv{} :
                    pass.add_texture_srv(parameter.ao_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.depth_buffer =
                pass.add_texture_srv(parameter.depth_buffer, RHI_PIPELINE_STAGE_COMPUTE);

            data.render_target =
                pass.add_texture_uav(parameter.render_target, RHI_PIPELINE_STAGE_COMPUTE);
            data.worklist_buffer =
                pass.add_buffer_srv(m_worklist_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.shading_dispatch_buffer = pass.add_buffer(
                m_shading_dispatch_buffer,
                RHI_PIPELINE_STAGE_DRAW_INDIRECT,
                RHI_ACCESS_INDIRECT_COMMAND_READ);

            if (stage == LIGHTING_STAGE_DIRECT_LIGHTING_SHADOWED)
            {
                data.shadow_mask = pass.add_texture_srv(m_shadow_mask, RHI_PIPELINE_STAGE_COMPUTE);
                data.shadow_light_index = shadow_light_index;
            }
            else if (stage == LIGHTING_STAGE_INDIRECT_LIGHTING)
            {
                data.prefilter_map = pass.add_texture_srv(
                    parameter.prefilter_map,
                    RHI_PIPELINE_STAGE_COMPUTE,
                    RHI_TEXTURE_DIMENSION_CUBE);
                data.irradiance_sh =
                    pass.add_buffer_srv(parameter.irradiance_sh, RHI_PIPELINE_STAGE_COMPUTE);

                if (parameter.indirect_diffuse != nullptr)
                {
                    data.indirect_diffuse = pass.add_texture_srv(
                        parameter.indirect_diffuse,
                        RHI_PIPELINE_STAGE_COMPUTE);
                }
                else
                {
                    data.indirect_diffuse.reset();
                }
            }

            if (context.get_camera().background == BACKGROUND_TYPE_ATMOSPHERE)
            {
                const auto& environment_module = context.get_module<render_scene_environment>();
                const auto& atmosphere = environment_module.get_atmosphere();

                data.sun_index = m_sun_index;
                data.planet_radius = atmosphere.planet_radius;
                data.atmosphere_radius = atmosphere.planet_radius + atmosphere.atmosphere_height;
                data.transmittance_lut = environment_module.get_transmittance_lut()->get_srv();
            }
            else
            {
                data.sun_index = 0xFFFFFFFF;
                data.transmittance_lut = nullptr;
            }

            data.stage = stage;

            data.mesh_module = &context.get_module<render_scene_mesh>();
        },
        [&context,
         tile_count = m_tile_count,
         shading_model_count = m_shading_model_count](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            shading_model_cs::constant_data constant = {
                .render_target = data.render_target.get_bindless(),
                .worklist_buffer = data.worklist_buffer.get_bindless(),
                .stage = static_cast<std::uint32_t>(data.stage),
                .sun_index = data.sun_index,
                .planet_radius = data.planet_radius,
                .atmosphere_radius = data.atmosphere_radius,
                .transmittance_lut =
                    data.transmittance_lut == nullptr ? 0 : data.transmittance_lut->get_bindless(),
            };

            if (data.stage == LIGHTING_STAGE_DIRECT_LIGHTING_SHADOWED)
            {
                constant.shadow_light_index = data.shadow_light_index;
                constant.shadow_mask = data.shadow_mask.get_bindless();
            }
            else if (data.stage == LIGHTING_STAGE_INDIRECT_LIGHTING)
            {
                constant.prefilter_map = data.prefilter_map.get_bindless();
                constant.irradiance_sh = data.irradiance_sh.get_bindless();
                constant.indirect_diffuse =
                    data.indirect_diffuse ? data.indirect_diffuse.get_bindless() : 0;
            }

            for (std::uint32_t i = 0; i < data.gbuffers.size(); ++i)
            {
                auto srv = data.gbuffers[i];
                constant.gbuffers[i] = srv ? srv.get_bindless() : 0;
            }

            constant.ao_buffer = data.ao_buffer ? data.ao_buffer.get_bindless() : 0;
            constant.depth_buffer = data.depth_buffer.get_bindless();

            for (std::uint32_t shading_model_id = 1; shading_model_id < shading_model_count;
                 ++shading_model_id)
            {
                shading_model* shading_model =
                    device.get_material_manager()->get_shading_model(shading_model_id);

                rdg_compute_pipeline pipeline = {
                    .compute_shader = device.get_shader<shading_model_cs>(
                        shading_model->get_defines(),
                        shading_model->get_constant_size()),
                };

                constant.shading_model = shading_model_id;
                constant.worklist_offset = shading_model_id * tile_count;

                command.set_pipeline(pipeline);
                command.set_constant(constant);

                if (shading_model->get_constant_size() != 0)
                {
                    command.set_constant(
                        shading_model->get_constant_data(),
                        shading_model->get_constant_size(),
                        sizeof(shading_model_cs::constant_data));
                }

                command.set_parameter(0, RDG_PARAMETER_BINDLESS);
                command.set_parameter(1, context.get_scene_parameter());
                command.set_parameter(2, context.get_camera_parameter());

                command.dispatch_indirect(
                    data.shading_dispatch_buffer.get_rhi(),
                    shading_model_id * sizeof(shader::dispatch_command));
            }
        });
}

void shading_pass::add_shadow_mask_pass(
    render_graph& graph,
    const render_context& context,
    const parameter& parameter,
    std::uint32_t shadow_light_index)
{
    struct pass_data
    {
        rdg_texture_srv depth_buffer;
        rdg_texture_srv normal_buffer;
        rdg_buffer_srv vsm_buffer;
        rdg_buffer_srv vsm_virtual_page_table;
        rdg_texture_srv vsm_physical_shadow_map;
        std::uint32_t vsm_id;

        float normal_bias;
        float constant_bias;
        std::uint32_t sample_mode;
        std::uint32_t sample_count;
        float sample_radius;
    };

    graph.add_pass<pass_data>(
        "Shadow Mask Pass",
        RDG_PASS_RASTER,
        [&](pass_data& data, rdg_pass& pass)
        {
            const auto& shadow_module = context.get_module<render_scene_shadow>();
            data.vsm_id =
                shadow_module.get_shadow_light_vsm_id(shadow_light_index, context.get_camera().id);

            data.depth_buffer =
                pass.add_texture_srv(parameter.depth_buffer, RHI_PIPELINE_STAGE_FRAGMENT);
            data.normal_buffer = pass.add_texture_srv(
                parameter.gbuffers[GBUFFER_NORMAL],
                RHI_PIPELINE_STAGE_FRAGMENT);
            data.vsm_buffer =
                pass.add_buffer_srv(parameter.vsm_buffer, RHI_PIPELINE_STAGE_FRAGMENT);
            data.vsm_virtual_page_table =
                pass.add_buffer_srv(parameter.vsm_virtual_page_table, RHI_PIPELINE_STAGE_FRAGMENT);
            data.vsm_physical_shadow_map = pass.add_texture_srv(
                parameter.vsm_physical_shadow_map,
                RHI_PIPELINE_STAGE_FRAGMENT,
                RHI_TEXTURE_DIMENSION_2D,
                0,
                0,
                0,
                1);

            pass.add_render_target(m_shadow_mask, RHI_ATTACHMENT_LOAD_OP_CLEAR);

            data.normal_bias = parameter.shadow_normal_bias;
            data.constant_bias = parameter.shadow_constant_bias;
            data.sample_mode = parameter.shadow_sample_mode;
            data.sample_count = parameter.shadow_sample_count;
            data.sample_radius = parameter.shadow_sample_radius;
        },
        [&context](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            std::vector<std::wstring> defines;
            if (data.sample_mode == 1)
            {
                defines.emplace_back(L"-DSHADOW_SAMPLE_MODE_PCF");
            }

            command.set_pipeline({
                .vertex_shader = device.get_shader<fullscreen_vs>(),
                .fragment_shader = device.get_shader<shadow_mask_fs>(defines),
            });

            command.set_viewport(context.get_viewport());
            command.set_scissor(context.get_scissor_rects());

            command.set_constant(
                shadow_mask_fs::constant_data{
                    .depth_buffer = data.depth_buffer.get_bindless(),
                    .normal_buffer = data.normal_buffer.get_bindless(),
                    .vsm_buffer = data.vsm_buffer.get_bindless(),
                    .vsm_virtual_page_table = data.vsm_virtual_page_table.get_bindless(),
                    .vsm_physical_shadow_map = data.vsm_physical_shadow_map.get_bindless(),
                    .vsm_id = data.vsm_id,
                    .normal_bias = data.normal_bias,
                    .constant_bias = data.constant_bias,
                    .sample_count = data.sample_count,
                    .sample_radius = data.sample_radius,
                });

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);
            command.set_parameter(1, context.get_scene_parameter());
            command.set_parameter(2, context.get_camera_parameter());

            command.draw_fullscreen();
        });

    if (parameter.debug_mode == DEBUG_MODE_SHADOW_MASK &&
        parameter.debug_light_index == shadow_light_index)
    {
        add_debug_pass(graph, parameter);
    }
}

void shading_pass::add_debug_pass(render_graph& graph, const parameter& parameter)
{
    struct pass_data
    {
        rdg_texture_srv shadow_mask;
        rdg_texture_uav debug_output;
    };

    graph.add_pass<pass_data>(
        "Shading Debug Pass",
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            data.shadow_mask = pass.add_texture_srv(m_shadow_mask, RHI_PIPELINE_STAGE_COMPUTE);
            data.debug_output =
                pass.add_texture_uav(parameter.debug_output, RHI_PIPELINE_STAGE_COMPUTE);
        },
        [](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline({
                .compute_shader = device.get_shader<shading_debug_shadow_mask_cs>(),
            });

            command.set_constant(
                shading_debug_shadow_mask_cs::constant_data{
                    .shadow_mask = data.shadow_mask.get_bindless(),
                    .debug_output = data.debug_output.get_bindless(),
                });

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);

            auto extent = data.debug_output.get_extent();
            command.dispatch_2d(extent.width, extent.height);
        });
}
} // namespace violet