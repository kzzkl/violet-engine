#include "graphics/renderers/passes/gbuffer_pass.hpp"
#include "graphics/material_manager.hpp"
#include "graphics/render_scene/render_scene_mesh.hpp"
#include "graphics/renderers/passes/mesh_pass.hpp"
#include "graphics/renderers/passes/scan_pass.hpp"
#include <bitset>
#include <format>

namespace violet
{
enum gbuffer_shader_variant_flag : shader_variant_flags
{
    SHADER_VARIANT_CLUSTER = 1 << SHADER_VARIANT_BUILTIN_FLAG_BITS,
};

struct material_pipeline_deferred : public material_raster_pipeline
{
    struct deferred_vs : public mesh_vs
    {
        static constexpr std::string_view path = "assets/shaders/materials/material_deferred.hlsl";
    };

    struct deferred_fs : public mesh_fs
    {
        static constexpr std::string_view path = "assets/shaders/materials/material_deferred.hlsl";
    };

    rdg_raster_pipeline get_pipeline(
        std::span<const std::wstring> defines,
        const material_render_state& render_state) const override
    {
        auto& device = render_device::instance();

        std::vector<std::wstring> macros(defines.begin(), defines.end());

        shader_variant_flags variant_flags = get_variant_flags();

        if (variant_flags & SHADER_VARIANT_OPACITY_CUTOFF)
        {
            macros.emplace_back(L"-DSHADER_VARIANT_OPACITY_CUTOFF");
        }

        if (variant_flags & SHADER_VARIANT_CLUSTER)
        {
            macros.emplace_back(L"-DSHADER_VARIANT_CLUSTER");
        }

        return {
            .vertex_shader = device.get_shader<deferred_vs>(macros),
            .fragment_shader = device.get_shader<deferred_fs>(macros),
            .rasterizer_state =
                device.get_rasterizer_state(render_state.cull_mode, render_state.polygon_mode),
            .depth_stencil_state =
                device.get_depth_stencil_state<true, true, RHI_COMPARE_OP_GREATER>(),
            .primitive_topology = render_state.primitive_topology,
        };
    }
};

struct material_pipeline_visibility : public material_raster_pipeline
{
    struct visibility_vs : public mesh_vs
    {
        static constexpr std::string_view path =
            "assets/shaders/visibility/material_visibility.hlsl";
    };

    struct visibility_fs : public mesh_fs
    {
        static constexpr std::string_view path =
            "assets/shaders/visibility/material_visibility.hlsl";
    };

    rdg_raster_pipeline get_pipeline(
        std::span<const std::wstring> defines,
        const material_render_state& render_state) const override
    {
        auto& device = render_device::instance();

        std::vector<std::wstring> macros(defines.begin(), defines.end());

        shader_variant_flags variant_flags = get_variant_flags();

        if (variant_flags & SHADER_VARIANT_OPACITY_CUTOFF)
        {
            macros.emplace_back(L"-DSHADER_VARIANT_OPACITY_CUTOFF");
        }

        if (variant_flags & SHADER_VARIANT_CLUSTER)
        {
            macros.emplace_back(L"-DSHADER_VARIANT_CLUSTER");
        }

        return {
            .vertex_shader = device.get_shader<visibility_vs>(macros),
            .fragment_shader = device.get_shader<visibility_fs>(macros),
            .rasterizer_state =
                device.get_rasterizer_state(render_state.cull_mode, render_state.polygon_mode),
            .depth_stencil_state =
                device.get_depth_stencil_state<true, true, RHI_COMPARE_OP_GREATER>(),
            .primitive_topology = render_state.primitive_topology,
        };
    }
};

struct material_pipeline_visibility_resolve : public material_resolve_pipeline
{
    struct resolve_cs : public shader_cs
    {
        static constexpr std::string_view path = "assets/shaders/visibility/material_resolve.hlsl";

        struct constant_data
        {
            std::uint32_t gbuffers[8];

            std::uint32_t visibility_buffer;
            std::uint32_t worklist_buffer;
            std::uint32_t material_offset_buffer;

            std::uint32_t resolve_id;
        };

        static constexpr parameter_layout parameters = {
            {.space = 0, .desc = bindless},
            {.space = 1, .desc = scene},
            {.space = 2, .desc = camera},
        };
    };

    rdg_compute_pipeline get_pipeline(std::span<const std::wstring> defines) const override
    {
        auto& device = render_device::instance();

        return {
            .compute_shader = device.get_shader<resolve_cs>(defines),
        };
    }
};

struct visibility_init_worklist_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/visibility/init_worklist.hlsl";

    struct constant_data
    {
        std::uint32_t worklist_size_buffer;
        std::uint32_t sort_dispatch_buffer;
        std::uint32_t resolve_dispatch_buffer;
        std::uint32_t material_offset_buffer;
        std::uint32_t material_count;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};

struct visibility_build_worklist_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/visibility/build_worklist.hlsl";

    struct constant_data
    {
        std::uint32_t visibility_buffer;
        std::uint32_t worklist_buffer;
        std::uint32_t worklist_size_buffer;
        std::uint32_t material_offset_buffer;
        std::uint32_t sort_dispatch_buffer;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
        {.space = 1, .desc = scene},
    };
};

struct visibility_sort_worklist_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/visibility/sort_worklist.hlsl";

    struct constant_data
    {
        std::uint32_t raw_worklist_buffer;
        std::uint32_t worklist_buffer;
        std::uint32_t worklist_size_buffer;
        std::uint32_t material_offset_buffer;
        std::uint32_t resolve_dispatch_buffer;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};

template <gbuffer_pass::debug_mode DebugMode>
struct material_pipeline_debug : public material_raster_pipeline
{
    struct debug_vs : public mesh_vs
    {
        static constexpr std::string_view path = "assets/shaders/visibility/visibility_debug.hlsl";
    };

    struct debug_fs : public mesh_fs
    {
        static constexpr std::string_view path = "assets/shaders/visibility/visibility_debug.hlsl";
    };

    rdg_raster_pipeline get_pipeline(
        std::span<const std::wstring> defines,
        const material_render_state& render_state) const override
    {
        auto& device = render_device::instance();

        std::vector<std::wstring> macros(defines.begin(), defines.end());

        shader_variant_flags variant_flags = get_variant_flags();

        if (variant_flags & SHADER_VARIANT_OPACITY_CUTOFF)
        {
            macros.emplace_back(L"-DSHADER_VARIANT_OPACITY_CUTOFF");
        }

        if (variant_flags & SHADER_VARIANT_CLUSTER)
        {
            macros.emplace_back(L"-DSHADER_VARIANT_CLUSTER");
        }

        macros.emplace_back(
            L"-DDEBUG_MODE=" + std::to_wstring(static_cast<std::uint32_t>(DebugMode)));

        return {
            .vertex_shader = device.get_shader<debug_vs>(macros),
            .fragment_shader = device.get_shader<debug_fs>(macros),
            .rasterizer_state =
                device.get_rasterizer_state(render_state.cull_mode, render_state.polygon_mode),
            .depth_stencil_state =
                device.get_depth_stencil_state<true, true, RHI_COMPARE_OP_GREATER>(),
            .primitive_topology = render_state.primitive_topology,
        };
    }
};

void gbuffer_pass::add(render_graph& graph, const parameter& parameter)
{
    if (parameter.main_pass)
    {
        add_clear_pass(graph, parameter);
    }

    const auto& mesh_module = graph.get_context().get_module<render_scene_mesh>();
    if (!mesh_module.get_primary_batcher().has_surface(SURFACE_TYPE_OPAQUE))
    {
        return;
    }

    if (parameter.debug_mode == DEBUG_MODE_NONE)
    {
        rhi_attachment_load_op load_op =
            parameter.main_pass ? RHI_ATTACHMENT_LOAD_OP_CLEAR : RHI_ATTACHMENT_LOAD_OP_LOAD;

        if (parameter.use_visibility_rendering)
        {
            add_visibility_pass(graph, parameter, load_op);
        }
        else
        {
            add_deferred_pass(graph, parameter, load_op);
        }
    }
    else
    {
        add_debug_pass(graph, parameter);
    }
}

void gbuffer_pass::add_clear_pass(render_graph& graph, const parameter& parameter)
{
    struct pass_data
    {
        std::vector<rdg_texture_ref> gbuffers;
    };

    graph.add_pass<pass_data>(
        "Clear Pass",
        RDG_PASS_TRANSFER,
        [&](pass_data& data, rdg_pass& pass)
        {
            data.gbuffers.clear();
            for (auto* gbuffer : parameter.gbuffers)
            {
                data.gbuffers.push_back(pass.add_texture(
                    gbuffer,
                    RHI_PIPELINE_STAGE_TRANSFER,
                    RHI_ACCESS_TRANSFER_WRITE,
                    RHI_TEXTURE_LAYOUT_TRANSFER_DST));
            }
        },
        [](const pass_data& data, rdg_command& command)
        {
            rhi_clear_value value = {};

            std::array<rhi_texture_region, 1> regions;
            regions[0] = {
                .extent = data.gbuffers[0].get_extent(),
                .layer_count = 1,
                .aspect = RHI_TEXTURE_ASPECT_COLOR,
            };

            for (const auto& gbuffer : data.gbuffers)
            {
                command.clear_texture(gbuffer.get_rhi(), value, regions);
            }
        });
}

void gbuffer_pass::add_visibility_pass(
    render_graph& graph,
    const parameter& parameter,
    rhi_attachment_load_op load_op)
{
    rdg_scope scope(graph, "Visibility Pass");

    const auto& primary_batcher =
        graph.get_context().get_module<render_scene_mesh>().get_primary_batcher();

    std::bitset<256> resolve_bits;
    m_resolve_ids.reserve(primary_batcher.get_pipeline_batches().size());

    for (const auto& pipeline_batch : primary_batcher.get_pipeline_batches())
    {
        if (pipeline_batch.surface == SURFACE_TYPE_OPAQUE &&
            !pipeline_batch.geometry_batches.empty())
        {
            if (!resolve_bits.test(pipeline_batch.resolve_id))
            {
                resolve_bits.set(pipeline_batch.resolve_id);
                m_resolve_ids.push_back(pipeline_batch.resolve_id);
            }
        }
    }

    auto extent = parameter.gbuffers[0]->get_extent();
    m_tile_count = ((extent.width + tile_size - 1) / tile_size) *
                   ((extent.height + tile_size - 1) / tile_size);

    m_visibility_buffer = graph.add_texture(
        "Visibility Buffer",
        parameter.depth_buffer->get_extent(),
        RHI_FORMAT_R32G32_UINT,
        RHI_TEXTURE_RENDER_TARGET | RHI_TEXTURE_SHADER_RESOURCE);

    mesh_pass::parameter mesh_parameter = {
        .mesh_draw_commands = parameter.mesh_draw_commands,
        .mesh_draw_counts = parameter.mesh_draw_counts,
        .mesh_draw_infos = parameter.mesh_draw_infos,
        .cluster_draw_commands = parameter.cluster_draw_commands,
        .cluster_draw_counts = parameter.cluster_draw_counts,
        .cluster_draw_infos = parameter.cluster_draw_infos,
    };

    mesh_pass::attachment render_target = {
        .texture = m_visibility_buffer,
        .load_op = RHI_ATTACHMENT_LOAD_OP_CLEAR,
    };
    render_target.clear_value.color.uint32[0] = 0xFFFFFFFF;

    mesh_parameter.render_targets = std::span(&render_target, 1);
    mesh_parameter.depth_buffer = {
        .texture = parameter.depth_buffer,
        .load_op = load_op,
    };

    mesh_parameter.pipeline_selector = [](const primary_batcher::pipeline_batch& pipeline_batch)
        -> std::optional<rdg_raster_pipeline>
    {
        if (pipeline_batch.surface != SURFACE_TYPE_OPAQUE)
        {
            return std::nullopt;
        }

        shader_variant_flags flags = SHADER_VARIANT_NONE;
        if (pipeline_batch.is_cluster())
        {
            flags |= SHADER_VARIANT_CLUSTER;
        }

        auto* material_manager = render_device::instance().get_material_manager();
        return material_manager->get_raster_pipeline<material_pipeline_visibility>(
            pipeline_batch.shader_id,
            pipeline_batch.render_state_id,
            flags);
    };

    graph.add_pass<mesh_pass>(mesh_parameter);

    add_material_classify_pass(graph);
    add_material_resolve_pass(graph, parameter);
}

void gbuffer_pass::add_material_classify_pass(render_graph& graph)
{
    rdg_scope scope(graph, "Material Classify");

    std::uint32_t material_count =
        render_device::instance().get_material_manager()->get_resolve_id_capacity();

    std::uint32_t worklist_size =
        math::next_power_of_two(m_tile_count * std::min(material_count, tile_size * tile_size));

    rdg_buffer* raw_worklist_buffer =
        graph.add_buffer("Worklist Buffer", worklist_size * sizeof(vec2u), RHI_BUFFER_STORAGE);

    m_worklist_size_buffer =
        graph.add_buffer("Worklist Size Buffer", sizeof(std::uint32_t), RHI_BUFFER_STORAGE);

    m_material_offset_buffer = graph.add_buffer(
        "Material Offset Buffer",
        material_count * sizeof(std::uint32_t),
        RHI_BUFFER_STORAGE);

    rdg_buffer* sort_dispatch_buffer = graph.add_buffer(
        "Sort Worklist Dispatch Buffer",
        sizeof(shader::dispatch_command),
        RHI_BUFFER_STORAGE | RHI_BUFFER_INDIRECT);

    m_resolve_dispatch_buffer = graph.add_buffer(
        "Material Resolve Dispatch Buffer",
        material_count * sizeof(shader::dispatch_command),
        RHI_BUFFER_STORAGE | RHI_BUFFER_INDIRECT);

    struct init_data
    {
        rdg_buffer_uav worklist_size_buffer;
        rdg_buffer_uav sort_dispatch_buffer;
        rdg_buffer_uav resolve_dispatch_buffer;
        rdg_buffer_uav material_offset_buffer;
    };

    graph.add_pass<init_data>(
        "Init Worklist",
        RDG_PASS_COMPUTE,
        [&](init_data& data, rdg_pass& pass)
        {
            data.worklist_size_buffer =
                pass.add_buffer_uav(m_worklist_size_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.sort_dispatch_buffer =
                pass.add_buffer_uav(sort_dispatch_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.resolve_dispatch_buffer =
                pass.add_buffer_uav(m_resolve_dispatch_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.material_offset_buffer =
                pass.add_buffer_uav(m_material_offset_buffer, RHI_PIPELINE_STAGE_COMPUTE);
        },
        [material_count](const init_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline({
                .compute_shader = device.get_shader<visibility_init_worklist_cs>(),
            });
            command.set_constant(
                visibility_init_worklist_cs::constant_data{
                    .worklist_size_buffer = data.worklist_size_buffer.get_bindless(),
                    .sort_dispatch_buffer = data.sort_dispatch_buffer.get_bindless(),
                    .resolve_dispatch_buffer = data.resolve_dispatch_buffer.get_bindless(),
                    .material_offset_buffer = data.material_offset_buffer.get_bindless(),
                    .material_count = material_count,
                });
            command.set_parameter(0, RDG_PARAMETER_BINDLESS);
            command.dispatch_1d(material_count);
        });

    struct build_data
    {
        rdg_texture_srv visibility_buffer;
        rdg_buffer_uav worklist_buffer;
        rdg_buffer_uav worklist_size_buffer;
        rdg_buffer_uav material_offset_buffer;
        rdg_buffer_uav sort_dispatch_buffer;
    };

    graph.add_pass<build_data>(
        "Build Worklist",
        RDG_PASS_COMPUTE,
        [&](build_data& data, rdg_pass& pass)
        {
            data.visibility_buffer =
                pass.add_texture_srv(m_visibility_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.worklist_buffer =
                pass.add_buffer_uav(raw_worklist_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.worklist_size_buffer =
                pass.add_buffer_uav(m_worklist_size_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.material_offset_buffer =
                pass.add_buffer_uav(m_material_offset_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.sort_dispatch_buffer =
                pass.add_buffer_uav(sort_dispatch_buffer, RHI_PIPELINE_STAGE_COMPUTE);
        },
        [](const build_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline({
                .compute_shader = device.get_shader<visibility_build_worklist_cs>(),
            });
            command.set_constant(
                visibility_build_worklist_cs::constant_data{
                    .visibility_buffer = data.visibility_buffer.get_bindless(),
                    .worklist_buffer = data.worklist_buffer.get_bindless(),
                    .worklist_size_buffer = data.worklist_size_buffer.get_bindless(),
                    .material_offset_buffer = data.material_offset_buffer.get_bindless(),
                    .sort_dispatch_buffer = data.sort_dispatch_buffer.get_bindless(),
                });
            command.set_parameter(0, RDG_PARAMETER_BINDLESS);
            command.set_parameter(1, RDG_PARAMETER_SCENE);

            auto extent = data.visibility_buffer.get_extent();
            command.dispatch_2d(extent.width, extent.height, tile_size, tile_size);
        });

    graph.add_pass<scan_pass>({
        .buffer = m_material_offset_buffer,
        .size = material_count,
    });

    m_worklist_buffer = graph.add_buffer(
        "Worklist Buffer",
        worklist_size * sizeof(std::uint32_t),
        RHI_BUFFER_STORAGE);

    struct sort_data
    {
        rdg_buffer_srv raw_worklist_buffer;
        rdg_buffer_uav worklist_buffer;
        rdg_buffer_srv worklist_size_buffer;
        rdg_buffer_srv material_offset_buffer;
        rdg_buffer_uav resolve_dispatch_buffer;
        rdg_buffer_ref sort_dispatch_buffer;
    };

    graph.add_pass<sort_data>(
        "Sort Worklist",
        RDG_PASS_COMPUTE,
        [&](sort_data& data, rdg_pass& pass)
        {
            data.raw_worklist_buffer =
                pass.add_buffer_srv(raw_worklist_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.worklist_buffer =
                pass.add_buffer_uav(m_worklist_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.worklist_size_buffer =
                pass.add_buffer_srv(m_worklist_size_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.material_offset_buffer =
                pass.add_buffer_srv(m_material_offset_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.resolve_dispatch_buffer =
                pass.add_buffer_uav(m_resolve_dispatch_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.sort_dispatch_buffer = pass.add_buffer(
                sort_dispatch_buffer,
                RHI_PIPELINE_STAGE_DRAW_INDIRECT,
                RHI_ACCESS_INDIRECT_COMMAND_READ);
        },
        [](const sort_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();
            command.set_pipeline({
                .compute_shader = device.get_shader<visibility_sort_worklist_cs>(),
            });
            command.set_constant(
                visibility_sort_worklist_cs::constant_data{
                    .raw_worklist_buffer = data.raw_worklist_buffer.get_bindless(),
                    .worklist_buffer = data.worklist_buffer.get_bindless(),
                    .worklist_size_buffer = data.worklist_size_buffer.get_bindless(),
                    .material_offset_buffer = data.material_offset_buffer.get_bindless(),
                    .resolve_dispatch_buffer = data.resolve_dispatch_buffer.get_bindless(),
                });
            command.set_parameter(0, RDG_PARAMETER_BINDLESS);
            command.dispatch_indirect(data.sort_dispatch_buffer.get_rhi(), 0);
        });
}

void gbuffer_pass::add_material_resolve_pass(render_graph& graph, const parameter& parameter)
{
    struct pass_data
    {
        std::vector<rdg_texture_uav> gbuffers;

        rdg_texture_srv visibility_buffer;
        rdg_buffer_srv worklist_buffer;
        rdg_buffer_srv material_offset_buffer;

        rdg_buffer_ref dispatch_buffer;
    };

    for (render_id resolve_id : m_resolve_ids)
    {
        graph.add_pass<pass_data>(
            std::format("Material Resolve: {}", resolve_id),
            RDG_PASS_COMPUTE,
            [&](pass_data& data, rdg_pass& pass)
            {
                data.visibility_buffer =
                    pass.add_texture_srv(m_visibility_buffer, RHI_PIPELINE_STAGE_COMPUTE);
                data.worklist_buffer =
                    pass.add_buffer_srv(m_worklist_buffer, RHI_PIPELINE_STAGE_COMPUTE);
                data.material_offset_buffer =
                    pass.add_buffer_srv(m_material_offset_buffer, RHI_PIPELINE_STAGE_COMPUTE);

                data.gbuffers.clear();
                for (auto* gbuffer : parameter.gbuffers)
                {
                    data.gbuffers.push_back(
                        pass.add_texture_uav(gbuffer, RHI_PIPELINE_STAGE_COMPUTE));
                }

                data.dispatch_buffer = pass.add_buffer(
                    m_resolve_dispatch_buffer,
                    RHI_PIPELINE_STAGE_DRAW_INDIRECT,
                    RHI_ACCESS_INDIRECT_COMMAND_READ);
            },
            [resolve_id](const pass_data& data, rdg_command& command)
            {
                auto& device = render_device::instance();

                command.set_pipeline(
                    device.get_material_manager()
                        ->get_resolve_pipeline<material_pipeline_visibility_resolve>(resolve_id));

                material_pipeline_visibility_resolve::resolve_cs::constant_data constant = {
                    .visibility_buffer = data.visibility_buffer.get_bindless(),
                    .worklist_buffer = data.worklist_buffer.get_bindless(),
                    .material_offset_buffer = data.material_offset_buffer.get_bindless(),
                    .resolve_id = resolve_id,
                };

                for (std::uint32_t i = 0; i < data.gbuffers.size(); ++i)
                {
                    constant.gbuffers[i] = data.gbuffers[i].get_bindless();
                }

                command.set_constant(constant);
                command.set_parameter(0, RDG_PARAMETER_BINDLESS);
                command.set_parameter(1, RDG_PARAMETER_SCENE);
                command.set_parameter(2, RDG_PARAMETER_CAMERA);
                command.dispatch_indirect(
                    data.dispatch_buffer.get_rhi(),
                    resolve_id * sizeof(shader::dispatch_command));
            });
    };
}

void gbuffer_pass::add_deferred_pass(
    render_graph& graph,
    const parameter& parameter,
    rhi_attachment_load_op load_op)
{
    rdg_scope scope(graph, "Deferred Pass");

    mesh_pass::parameter mesh_parameter = {
        .mesh_draw_commands = parameter.mesh_draw_commands,
        .mesh_draw_counts = parameter.mesh_draw_counts,
        .mesh_draw_infos = parameter.mesh_draw_infos,
        .cluster_draw_commands = parameter.cluster_draw_commands,
        .cluster_draw_counts = parameter.cluster_draw_counts,
        .cluster_draw_infos = parameter.cluster_draw_infos,
    };

    std::vector<mesh_pass::attachment> render_targets;
    render_targets.reserve(parameter.gbuffers.size());

    for (auto* gbuffer : parameter.gbuffers)
    {
        render_targets.push_back({
            .texture = gbuffer,
            .load_op = load_op,
        });
    }

    mesh_parameter.render_targets = render_targets;
    mesh_parameter.depth_buffer = {
        .texture = parameter.depth_buffer,
        .load_op = load_op,
    };

    mesh_parameter.pipeline_selector = [](const primary_batcher::pipeline_batch& pipeline_batch)
        -> std::optional<rdg_raster_pipeline>
    {
        if (pipeline_batch.surface != SURFACE_TYPE_OPAQUE)
        {
            return std::nullopt;
        }

        shader_variant_flags flags = SHADER_VARIANT_NONE;
        if (pipeline_batch.is_cluster())
        {
            flags |= SHADER_VARIANT_CLUSTER;
        }

        auto* material_manager = render_device::instance().get_material_manager();
        return material_manager->get_raster_pipeline<material_pipeline_deferred>(
            pipeline_batch.shader_id,
            pipeline_batch.render_state_id,
            flags);
    };

    graph.add_pass<mesh_pass>(mesh_parameter);
}

void gbuffer_pass::add_debug_pass(render_graph& graph, const parameter& parameter)
{
    rdg_scope scope(graph, "Debug Pass");

    mesh_pass::parameter mesh_parameter = {
        .mesh_draw_commands = parameter.mesh_draw_commands,
        .mesh_draw_counts = parameter.mesh_draw_counts,
        .mesh_draw_infos = parameter.mesh_draw_infos,
        .cluster_draw_commands = parameter.cluster_draw_commands,
        .cluster_draw_counts = parameter.cluster_draw_counts,
        .cluster_draw_infos = parameter.cluster_draw_infos,
    };

    mesh_pass::attachment render_target = {
        .texture = parameter.debug_output,
        .store_op = RHI_ATTACHMENT_STORE_OP_STORE,
        .load_op = RHI_ATTACHMENT_LOAD_OP_LOAD,
    };

    mesh_parameter.render_targets = std::span(&render_target, 1);
    mesh_parameter.depth_buffer = {
        .texture = parameter.depth_buffer,
        .store_op = RHI_ATTACHMENT_STORE_OP_STORE,
        .load_op = parameter.main_pass ? RHI_ATTACHMENT_LOAD_OP_CLEAR : RHI_ATTACHMENT_LOAD_OP_LOAD,
    };

    switch (parameter.debug_mode)
    {
    case DEBUG_MODE_CLUSTER: {
        mesh_parameter.pipeline_selector = [](const primary_batcher::pipeline_batch& pipeline_batch)
            -> std::optional<rdg_raster_pipeline>
        {
            if (pipeline_batch.surface != SURFACE_TYPE_OPAQUE || !pipeline_batch.is_cluster())
            {
                return std::nullopt;
            }

            auto* material_manager = render_device::instance().get_material_manager();
            return material_manager
                ->get_raster_pipeline<material_pipeline_debug<DEBUG_MODE_CLUSTER>>(
                    pipeline_batch.shader_id,
                    pipeline_batch.render_state_id,
                    SHADER_VARIANT_CLUSTER);
        };
        break;
    }
    case DEBUG_MODE_CLUSTER_NODE: {
        mesh_parameter.pipeline_selector = [](const primary_batcher::pipeline_batch& pipeline_batch)
            -> std::optional<rdg_raster_pipeline>
        {
            if (pipeline_batch.surface != SURFACE_TYPE_OPAQUE || !pipeline_batch.is_cluster())
            {
                return std::nullopt;
            }

            auto* material_manager = render_device::instance().get_material_manager();
            return material_manager
                ->get_raster_pipeline<material_pipeline_debug<DEBUG_MODE_CLUSTER_NODE>>(
                    pipeline_batch.shader_id,
                    pipeline_batch.render_state_id,
                    SHADER_VARIANT_CLUSTER);
        };
        break;
    }
    case DEBUG_MODE_TRIANGLE: {
        mesh_parameter.pipeline_selector = [](const primary_batcher::pipeline_batch& pipeline_batch)
            -> std::optional<rdg_raster_pipeline>
        {
            if (pipeline_batch.surface != SURFACE_TYPE_OPAQUE)
            {
                return std::nullopt;
            }

            shader_variant_flags flags = SHADER_VARIANT_NONE;
            if (pipeline_batch.is_cluster())
            {
                flags |= SHADER_VARIANT_CLUSTER;
            }

            auto* material_manager = render_device::instance().get_material_manager();
            return material_manager
                ->get_raster_pipeline<material_pipeline_debug<DEBUG_MODE_TRIANGLE>>(
                    pipeline_batch.shader_id,
                    pipeline_batch.render_state_id,
                    flags);
        };
        break;
    }
    default:
        break;
    }

    graph.add_pass<mesh_pass>(mesh_parameter);
}
} // namespace violet