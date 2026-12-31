#include "graphics/renderers/passes/cull_pass.hpp"
#include "graphics/geometry_manager.hpp"
#include "graphics/graphics_config.hpp"
#include "graphics/render_scene/render_scene_mesh.hpp"

namespace violet
{
namespace
{
struct prepare_cull_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/cull/prepare.hlsl";

    struct constant_data
    {
        std::uint32_t cull_state;
        std::uint32_t recheck_instance_indirect_args;
        std::uint32_t visible_mesh_indirect_args;
        std::uint32_t visible_cluster_indirect_args;
        std::uint32_t cull_stage;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};

struct instance_cull_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/cull/instance_cull.hlsl";

    struct constant_data
    {
        std::uint32_t hzb;
        std::uint32_t hzb_sampler;

        std::uint32_t cluster_queue;
        std::uint32_t cluster_queue_state;

        std::uint32_t cull_state;

        std::uint32_t section_batch_ranges;

        std::uint32_t mesh_prev_matrices;

        std::uint32_t visible_meshes;
        std::uint32_t visible_mesh_indirect_args;

        std::uint32_t recheck_instances;
        std::uint32_t recheck_instance_indirect_args;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
        {.space = 1, .desc = scene},
        {.space = 2, .desc = camera},
    };
};

struct prepare_cluster_cull_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/cull/prepare_cluster_cull.hlsl";

    struct constant_data
    {
        std::uint32_t cluster_queue_state;
        std::uint32_t dispatch_buffer;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};

struct cluster_cull_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/cull/cluster_cull.hlsl";

    struct constant_data
    {
        std::uint32_t hzb;
        std::uint32_t hzb_sampler;

        float threshold;

        std::uint32_t cluster_node_buffer;
        std::uint32_t cluster_queue;
        std::uint32_t cluster_queue_state;

        std::uint32_t cull_state;

        std::uint32_t cluster_batch_ranges;

        std::uint32_t mesh_prev_matrices;

        std::uint32_t visible_clusters;
        std::uint32_t visible_cluster_indirect_args;

        std::uint32_t max_cluster_nodes;
        std::uint32_t max_draw_instances;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
        {.space = 1, .desc = scene},
        {.space = 2, .desc = camera},
    };
};

struct build_draw_commands_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/cull/build_draw_commands.hlsl";

    struct constant_data
    {
        std::uint32_t cull_state;

        std::uint32_t batches;
        std::uint32_t batch_ranges;
        std::uint32_t batch_count;

        std::uint32_t geometry_batch_offsets;

        std::uint32_t draw_commands;
        std::uint32_t draw_counts;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
        {.space = 1, .desc = scene},
    };
};

struct build_draw_infos_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/cull/build_draw_infos.hlsl";

    struct constant_data
    {
        std::uint32_t cull_state;
        std::uint32_t batch_ranges;
        std::uint32_t visible_items;
        std::uint32_t draw_infos;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
        {.space = 1, .desc = scene},
    };
};
} // namespace

void cull_pass::add(render_graph& graph, const render_context& context, const parameter& parameter)
{
    rdg_scope scope(graph, "Cull");

    m_hzb = parameter.hzb;
    m_hzb_sampler = render_device::instance().get_sampler({
        .mag_filter = RHI_FILTER_LINEAR,
        .min_filter = RHI_FILTER_LINEAR,
        .address_mode_u = RHI_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .address_mode_v = RHI_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .address_mode_w = RHI_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .min_level = 0.0f,
        .max_level = -1.0f,
        .reduction_mode = RHI_SAMPLER_REDUCTION_MODE_MIN,
    });

    std::uint32_t max_draw_commands = graphics_config::get_max_draw_commands();
    std::uint32_t max_draw_instances = graphics_config::get_max_draw_instances();

    const auto& primary_batcher = context.get_module<render_scene_mesh>().get_primary_batcher();

    if (parameter.mesh_draw_commands)
    {
        std::uint32_t mesh_count =
            math::next_power_of_two(primary_batcher.get_instance_count(GEOMETRY_BATCH_DOMAIN_MESH));

        struct visible_mesh
        {
            std::uint32_t instance_id;
            std::uint32_t instance_offset;
        };
        m_visible_meshes = graph.add_buffer(
            "Visible Meshes",
            std::min(mesh_count, max_draw_commands) * sizeof(visible_mesh),
            RHI_BUFFER_STORAGE);
        m_visible_mesh_indirect_args = graph.add_buffer(
            "Visible Mesh Indirect Args",
            sizeof(shader::dispatch_command),
            RHI_BUFFER_STORAGE | RHI_BUFFER_INDIRECT);

        m_section_batch_ranges = graph.add_buffer(
            "Section Batch Ranges",
            primary_batcher.get_section_batch_capacity() * sizeof(vec2u),
            RHI_BUFFER_STORAGE | RHI_BUFFER_TRANSFER_DST);
    }

    if (parameter.cluster_draw_commands)
    {
        struct visible_cluster
        {
            std::uint32_t instance_id;
            std::uint32_t cluster_id;
            std::uint32_t draw_index;
        };
        m_visible_clusters = graph.add_buffer(
            "Visible Clusters",
            max_draw_instances * sizeof(visible_cluster),
            RHI_BUFFER_STORAGE);
        m_visible_cluster_indirect_args = graph.add_buffer(
            "Visible Cluster Indirect Args",
            sizeof(shader::dispatch_command),
            RHI_BUFFER_STORAGE | RHI_BUFFER_INDIRECT);

        m_cluster_batch_ranges = graph.add_buffer(
            "Cluster Batch Ranges",
            primary_batcher.get_cluster_batch_capacity() * sizeof(vec2u),
            RHI_BUFFER_STORAGE | RHI_BUFFER_TRANSFER_DST);
    }

    m_cluster_queue = parameter.cluster_queue;
    m_cluster_queue_state = parameter.cluster_queue_state;

    m_mesh_draw_commands = parameter.mesh_draw_commands;
    m_mesh_draw_infos = parameter.mesh_draw_infos;

    m_cluster_draw_commands = parameter.cluster_draw_commands;
    m_cluster_draw_infos = parameter.cluster_draw_infos;

    m_draw_counts = parameter.draw_counts;

    m_cull_state = parameter.cull_state;

    m_recheck_instances = parameter.recheck_instances;
    m_recheck_instance_indirect_args = parameter.recheck_instance_indirect_args;

    m_stage = parameter.stage;

    prepare(graph);

    instance_cull(graph, context);

    if (parameter.mesh_draw_commands != nullptr)
    {
        rdg_scope mesh_scope(graph, "Mesh");
        build_draw_commands(graph, context, false);
        build_draw_infos(graph, context, false);
    }

    if (parameter.cluster_draw_commands != nullptr)
    {
        rdg_scope cluster_scope(graph, "Cluster");
        cluster_cull(graph, context, parameter);
        build_draw_commands(graph, context, true);
        build_draw_infos(graph, context, true);
    }
}

void cull_pass::prepare(render_graph& graph)
{
    rdg_scope scope(graph, "Prepare");

    struct reset_data
    {
        rdg_buffer_ref draw_counts;
        rdg_buffer_ref cluster_queue_state;
        rdg_buffer_ref section_batch_ranges;
        rdg_buffer_ref cluster_batch_ranges;
    };

    graph.add_pass<reset_data>(
        "Reset Buffer",
        RDG_PASS_TRANSFER,
        [&](reset_data& data, rdg_pass& pass)
        {
            data.draw_counts = pass.add_buffer(
                m_draw_counts,
                RHI_PIPELINE_STAGE_TRANSFER,
                RHI_ACCESS_TRANSFER_WRITE);

            if (m_cluster_queue_state != nullptr && m_stage == CULL_STAGE_MAIN_PASS)
            {
                data.cluster_queue_state = pass.add_buffer(
                    m_cluster_queue_state,
                    RHI_PIPELINE_STAGE_TRANSFER,
                    RHI_ACCESS_TRANSFER_WRITE);
            }
            else
            {
                data.cluster_queue_state.reset();
            }

            if (m_section_batch_ranges != nullptr)
            {
                data.section_batch_ranges = pass.add_buffer(
                    m_section_batch_ranges,
                    RHI_PIPELINE_STAGE_TRANSFER,
                    RHI_ACCESS_TRANSFER_WRITE);
            }
            else
            {
                data.section_batch_ranges.reset();
            }

            if (m_cluster_batch_ranges != nullptr)
            {
                data.cluster_batch_ranges = pass.add_buffer(
                    m_cluster_batch_ranges,
                    RHI_PIPELINE_STAGE_TRANSFER,
                    RHI_ACCESS_TRANSFER_WRITE);
            }
            else
            {
                data.cluster_batch_ranges.reset();
            }
        },
        [](const reset_data& data, rdg_command& command)
        {
            command.zero_buffer(data.draw_counts.get_rhi());

            if (data.cluster_queue_state)
            {
                command.zero_buffer(data.cluster_queue_state.get_rhi());
            }

            if (data.section_batch_ranges)
            {
                command.zero_buffer(data.section_batch_ranges.get_rhi());
            }

            if (data.cluster_batch_ranges)
            {
                command.zero_buffer(data.cluster_batch_ranges.get_rhi());
            }
        });

    struct init_data
    {
        rdg_buffer_uav cull_state;
        rdg_buffer_uav recheck_instance_indirect_args;
        rdg_buffer_uav visible_mesh_indirect_args;
        rdg_buffer_uav visible_cluster_indirect_args;
        cull_stage cull_stage;
    };

    graph.add_pass<init_data>(
        "Initialize Buffer",
        RDG_PASS_COMPUTE,
        [&](init_data& data, rdg_pass& pass)
        {
            data.cull_state = pass.add_buffer_uav(m_cull_state, RHI_PIPELINE_STAGE_COMPUTE);

            if (m_stage == CULL_STAGE_MAIN_PASS)
            {
                data.recheck_instance_indirect_args = pass.add_buffer_uav(
                    m_recheck_instance_indirect_args,
                    RHI_PIPELINE_STAGE_COMPUTE);
            }
            else
            {
                data.recheck_instance_indirect_args.reset();
            }

            if (m_visible_mesh_indirect_args != nullptr)
            {
                data.visible_mesh_indirect_args =
                    pass.add_buffer_uav(m_visible_mesh_indirect_args, RHI_PIPELINE_STAGE_COMPUTE);
            }
            else
            {
                data.visible_mesh_indirect_args.reset();
            }

            if (m_visible_cluster_indirect_args != nullptr)
            {
                data.visible_cluster_indirect_args = pass.add_buffer_uav(
                    m_visible_cluster_indirect_args,
                    RHI_PIPELINE_STAGE_COMPUTE);
            }
            else
            {
                data.visible_cluster_indirect_args.reset();
            }

            data.cull_stage = m_stage;
        },
        [](const init_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline({
                .compute_shader = device.get_shader<prepare_cull_cs>(),
            });

            command.set_constant(
                prepare_cull_cs::constant_data{
                    .cull_state = data.cull_state.get_bindless(),
                    .recheck_instance_indirect_args =
                        data.recheck_instance_indirect_args ?
                            data.recheck_instance_indirect_args.get_bindless() :
                            0,
                    .visible_mesh_indirect_args =
                        data.visible_mesh_indirect_args ?
                            data.visible_mesh_indirect_args.get_bindless() :
                            0,
                    .visible_cluster_indirect_args =
                        data.visible_cluster_indirect_args ?
                            data.visible_cluster_indirect_args.get_bindless() :
                            0,
                    .cull_stage = static_cast<std::uint32_t>(data.cull_stage),
                });

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);

            command.dispatch_1d(1, 1);
        });
}

void cull_pass::instance_cull(render_graph& graph, const render_context& context)
{
    struct pass_data
    {
        rdg_texture_srv hzb;
        rhi_sampler* hzb_sampler;

        rdg_buffer_uav cluster_queue;
        rdg_buffer_uav cluster_queue_state;

        rdg_buffer_uav cull_state;

        rdg_buffer_uav section_batch_ranges;

        rhi_buffer_srv* mesh_prev_matrices;

        rdg_buffer_uav visible_meshes;
        rdg_buffer_uav visible_mesh_indirect_args;

        rdg_buffer_uav recheck_instances_uav;
        rdg_buffer_uav recheck_instance_indirect_args_uav;
        rdg_buffer_srv recheck_instances_srv;
        rdg_buffer_ref recheck_instance_indirect_args_ref;

        std::uint32_t instance_count;
    };

    graph.add_pass<pass_data>(
        "Instance Cull",
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            const auto& mesh_module = context.get_module<render_scene_mesh>();

            data.hzb = pass.add_texture_srv(m_hzb, RHI_PIPELINE_STAGE_COMPUTE);
            data.hzb_sampler = m_hzb_sampler;

            if (m_cluster_queue != nullptr && m_cluster_queue_state != nullptr)
            {
                data.cluster_queue =
                    pass.add_buffer_uav(m_cluster_queue, RHI_PIPELINE_STAGE_COMPUTE);
                data.cluster_queue_state =
                    pass.add_buffer_uav(m_cluster_queue_state, RHI_PIPELINE_STAGE_COMPUTE);
            }
            else
            {
                data.cluster_queue.reset();
                data.cluster_queue_state.reset();
            }

            data.visible_meshes = pass.add_buffer_uav(m_visible_meshes, RHI_PIPELINE_STAGE_COMPUTE);
            data.visible_mesh_indirect_args =
                pass.add_buffer_uav(m_visible_mesh_indirect_args, RHI_PIPELINE_STAGE_COMPUTE);

            data.cull_state = pass.add_buffer_uav(m_cull_state, RHI_PIPELINE_STAGE_COMPUTE);

            data.section_batch_ranges =
                pass.add_buffer_uav(m_section_batch_ranges, RHI_PIPELINE_STAGE_COMPUTE);

            data.mesh_prev_matrices = mesh_module.get_mesh_prev_matrix_buffer()->get_srv();

            if (m_stage == CULL_STAGE_MAIN_PASS)
            {
                data.recheck_instances_uav =
                    pass.add_buffer_uav(m_recheck_instances, RHI_PIPELINE_STAGE_COMPUTE);
                data.recheck_instance_indirect_args_uav = pass.add_buffer_uav(
                    m_recheck_instance_indirect_args,
                    RHI_PIPELINE_STAGE_COMPUTE);
            }
            else
            {
                data.recheck_instances_srv =
                    pass.add_buffer_srv(m_recheck_instances, RHI_PIPELINE_STAGE_COMPUTE);
                data.recheck_instance_indirect_args_ref = pass.add_buffer(
                    m_recheck_instance_indirect_args,
                    RHI_PIPELINE_STAGE_DRAW_INDIRECT,
                    RHI_ACCESS_INDIRECT_COMMAND_READ);
            }

            data.instance_count = mesh_module.get_instance_count();
        },
        [stage = m_stage, &context](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            std::vector<std::wstring> defines;
            if (stage == CULL_STAGE_MAIN_PASS)
            {
                defines.emplace_back(L"-DCULL_MAIN_PASS=1");
            }

            command.set_pipeline({
                .compute_shader = device.get_shader<instance_cull_cs>(defines),
            });

            instance_cull_cs::constant_data constant = {
                .hzb = data.hzb.get_bindless(),
                .hzb_sampler = data.hzb_sampler->get_bindless(),
                .cluster_queue = data.cluster_queue ? data.cluster_queue.get_bindless() : 0,
                .cluster_queue_state =
                    data.cluster_queue_state ? data.cluster_queue_state.get_bindless() : 0,
                .cull_state = data.cull_state.get_bindless(),
                .section_batch_ranges = data.section_batch_ranges.get_bindless(),
                .mesh_prev_matrices = data.mesh_prev_matrices->get_bindless(),
                .visible_meshes = data.visible_meshes.get_bindless(),
                .visible_mesh_indirect_args = data.visible_mesh_indirect_args.get_bindless(),
            };

            if (stage == CULL_STAGE_MAIN_PASS)
            {
                constant.recheck_instances = data.recheck_instances_uav.get_bindless();
                constant.recheck_instance_indirect_args =
                    data.recheck_instance_indirect_args_uav.get_bindless();
            }
            else
            {
                constant.recheck_instances = data.recheck_instances_srv.get_bindless();
            }

            command.set_constant(constant);
            command.set_parameter(0, RDG_PARAMETER_BINDLESS);
            command.set_parameter(1, context.get_scene_parameter());
            command.set_parameter(2, context.get_camera_parameter());

            if (stage == CULL_STAGE_MAIN_PASS)
            {
                command.dispatch_1d(data.instance_count);
            }
            else
            {
                command.dispatch_indirect(data.recheck_instance_indirect_args_ref.get_rhi());
            }
        });
}

void cull_pass::prepare_cluster_cull(
    render_graph& graph,
    rdg_buffer* dispatch_buffer,
    bool cull_cluster_node,
    bool recheck)
{
    struct pass_data
    {
        rdg_buffer_uav cluster_queue_state;
        rdg_buffer_uav dispatch_buffer;
    };

    graph.add_pass<pass_data>(
        "Prepare Cluster Cull",
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            data.cluster_queue_state =
                pass.add_buffer_uav(m_cluster_queue_state, RHI_PIPELINE_STAGE_COMPUTE);
            data.dispatch_buffer = pass.add_buffer_uav(dispatch_buffer, RHI_PIPELINE_STAGE_COMPUTE);
        },
        [cull_cluster_node, recheck](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            std::vector<std::wstring> defines;

            if (cull_cluster_node)
            {
                defines.emplace_back(L"-DCULL_CLUSTER_NODE=1");
            }

            if (recheck)
            {
                defines.emplace_back(L"-DCULL_RECHECK");
            }

            command.set_pipeline({
                .compute_shader = device.get_shader<prepare_cluster_cull_cs>(defines),
            });

            command.set_constant(
                prepare_cluster_cull_cs::constant_data{
                    .cluster_queue_state = data.cluster_queue_state.get_bindless(),
                    .dispatch_buffer = data.dispatch_buffer.get_bindless(),
                });
            command.set_parameter(0, RDG_PARAMETER_BINDLESS);

            command.dispatch_1d(1, 1);
        });
}

void cull_pass::cluster_cull(
    render_graph& graph,
    const render_context& context,
    const parameter& parameter)
{
    rdg_buffer* dispatch_buffer = graph.add_buffer(
        "Dispatch Buffer",
        3 * sizeof(std::uint32_t),
        RHI_BUFFER_STORAGE | RHI_BUFFER_INDIRECT);

    struct pass_data
    {
        rdg_texture_srv hzb;
        rhi_sampler* hzb_sampler;

        rdg_buffer_uav cluster_queue;
        rdg_buffer_uav cluster_queue_state;

        rdg_buffer_uav cull_state;

        rdg_buffer_uav cluster_batch_ranges;

        rdg_buffer_uav visible_clusters;
        rdg_buffer_uav visible_cluster_indirect_args;

        rdg_buffer_ref dispatch_buffer;

        float threshold;
    };

    std::uint32_t cluster_node_depth =
        render_device::instance().get_geometry_manager()->get_cluster_node_depth();

    const auto& mesh_module = context.get_module<render_scene_mesh>();
    rhi_buffer_srv* mesh_prev_matrices = mesh_module.get_mesh_prev_matrix_buffer()->get_srv();

    for (std::uint32_t i = 0; i < cluster_node_depth; ++i)
    {
        bool cull_cluster_node = i != cluster_node_depth - 1;
        bool recheck = m_stage == CULL_STAGE_POST_PASS && i == 0;

        prepare_cluster_cull(graph, dispatch_buffer, cull_cluster_node, recheck);

        graph.add_pass<pass_data>(
            cull_cluster_node ? "Cull Cluster Node: " + std::to_string(i) : "Cull Cluster",
            RDG_PASS_COMPUTE,
            [&](pass_data& data, rdg_pass& pass)
            {
                data.hzb = pass.add_texture_srv(m_hzb, RHI_PIPELINE_STAGE_COMPUTE);
                data.hzb_sampler = m_hzb_sampler;

                data.cluster_queue =
                    pass.add_buffer_uav(m_cluster_queue, RHI_PIPELINE_STAGE_COMPUTE);
                data.cluster_queue_state =
                    pass.add_buffer_uav(m_cluster_queue_state, RHI_PIPELINE_STAGE_COMPUTE);
                data.dispatch_buffer = pass.add_buffer(
                    dispatch_buffer,
                    RHI_PIPELINE_STAGE_DRAW_INDIRECT,
                    RHI_ACCESS_INDIRECT_COMMAND_READ);

                if (!cull_cluster_node)
                {
                    data.cull_state = pass.add_buffer_uav(m_cull_state, RHI_PIPELINE_STAGE_COMPUTE);
                    data.cluster_batch_ranges =
                        pass.add_buffer_uav(m_cluster_batch_ranges, RHI_PIPELINE_STAGE_COMPUTE);
                    data.visible_clusters =
                        pass.add_buffer_uav(m_visible_clusters, RHI_PIPELINE_STAGE_COMPUTE);
                    data.visible_cluster_indirect_args = pass.add_buffer_uav(
                        m_visible_cluster_indirect_args,
                        RHI_PIPELINE_STAGE_COMPUTE);
                }

                data.threshold = parameter.cluster_threshold;
            },
            [=, &context, stage = m_stage](const pass_data& data, rdg_command& command)
            {
                auto& device = render_device::instance();

                std::vector<std::wstring> defines;

                if (stage == CULL_STAGE_MAIN_PASS)
                {
                    defines.emplace_back(L"-DCULL_MAIN_PASS=1");
                }

                if (cull_cluster_node)
                {
                    defines.emplace_back(L"-DCULL_CLUSTER_NODE=1");
                }

                if (recheck)
                {
                    defines.emplace_back(L"-DCULL_RECHECK=1");
                }

                command.set_pipeline({
                    .compute_shader = device.get_shader<cluster_cull_cs>(defines),
                });

                cluster_cull_cs::constant_data constant = {
                    .hzb = data.hzb.get_bindless(),
                    .hzb_sampler = data.hzb_sampler->get_bindless(),
                    .threshold = data.threshold,
                    .cluster_queue = data.cluster_queue.get_bindless(),
                    .cluster_queue_state = data.cluster_queue_state.get_bindless(),
                    .mesh_prev_matrices = mesh_prev_matrices->get_bindless(),
                    .max_cluster_nodes = graphics_config::get_max_cluster_nodes(),
                    .max_draw_instances = graphics_config::get_max_draw_instances(),
                };

                if (cull_cluster_node)
                {
                    rhi_buffer_srv* cluster_node_buffer_srv =
                        device.get_geometry_manager()->get_cluster_node_buffer()->get_srv();
                    constant.cluster_node_buffer = cluster_node_buffer_srv->get_bindless();
                }
                else
                {
                    constant.cull_state = data.cull_state.get_bindless();
                    constant.cluster_batch_ranges = data.cluster_batch_ranges.get_bindless();
                    constant.visible_clusters = data.visible_clusters.get_bindless();
                    constant.visible_cluster_indirect_args =
                        data.visible_cluster_indirect_args.get_bindless();
                }

                command.set_constant(constant);
                command.set_parameter(0, RDG_PARAMETER_BINDLESS);
                command.set_parameter(1, context.get_scene_parameter());
                command.set_parameter(2, context.get_camera_parameter());

                command.dispatch_indirect(data.dispatch_buffer.get_rhi(), 0);
            });
    }
}

void cull_pass::build_draw_commands(
    render_graph& graph,
    const render_context& context,
    bool is_cluster)
{
    struct pass_data
    {
        rdg_buffer_uav cull_state;

        rhi_buffer_srv* batches;
        rdg_buffer_uav batch_ranges;
        std::uint32_t batch_count;

        rhi_buffer_srv* geometry_batch_offsets;

        rdg_buffer_uav draw_commands;
        rdg_buffer_uav draw_counts;
    };

    graph.add_pass<pass_data>(
        is_cluster ? "Build Cluster Draw Commands" : "Build Mesh Draw Commands",
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            const auto& mesh_module = context.get_module<render_scene_mesh>();
            const auto& primary_batcher = mesh_module.get_primary_batcher();

            data.cull_state = pass.add_buffer_uav(m_cull_state, RHI_PIPELINE_STAGE_COMPUTE);
            data.draw_counts = pass.add_buffer_uav(m_draw_counts, RHI_PIPELINE_STAGE_COMPUTE);

            data.geometry_batch_offsets =
                primary_batcher.get_geometry_batch_offset_buffer()->get_srv();

            if (is_cluster)
            {
                data.batches = primary_batcher.get_cluster_batch_buffer()->get_srv();
                data.batch_ranges =
                    pass.add_buffer_uav(m_cluster_batch_ranges, RHI_PIPELINE_STAGE_COMPUTE);
                data.batch_count = primary_batcher.get_cluster_batch_capacity();
                data.draw_commands =
                    pass.add_buffer_uav(m_cluster_draw_commands, RHI_PIPELINE_STAGE_COMPUTE);
            }
            else
            {
                data.batches = primary_batcher.get_section_batch_buffer()->get_srv();
                data.batch_ranges =
                    pass.add_buffer_uav(m_section_batch_ranges, RHI_PIPELINE_STAGE_COMPUTE);
                data.batch_count = primary_batcher.get_section_batch_capacity();
                data.draw_commands =
                    pass.add_buffer_uav(m_mesh_draw_commands, RHI_PIPELINE_STAGE_COMPUTE);
            }
        },
        [&context, is_cluster](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            std::vector<std::wstring> defines;
            if (is_cluster)
            {
                defines.emplace_back(L"-DBUILD_CLUSTER_DRAW_COMMANDS");
            }

            command.set_pipeline({
                .compute_shader = device.get_shader<build_draw_commands_cs>(defines),
            });

            command.set_constant(
                build_draw_commands_cs::constant_data{
                    .cull_state = data.cull_state.get_bindless(),
                    .batches = data.batches->get_bindless(),
                    .batch_ranges = data.batch_ranges.get_bindless(),
                    .batch_count = data.batch_count,
                    .geometry_batch_offsets = data.geometry_batch_offsets->get_bindless(),
                    .draw_commands = data.draw_commands.get_bindless(),
                    .draw_counts = data.draw_counts.get_bindless(),
                });

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);
            command.set_parameter(1, context.get_scene_parameter());

            command.dispatch_1d(data.batch_count);
        });
}

void cull_pass::build_draw_infos(
    render_graph& graph,
    const render_context& context,
    bool is_cluster)
{
    struct pass_data
    {
        rdg_buffer_srv cull_state;
        rdg_buffer_srv batch_ranges;
        rdg_buffer_srv visible_items;
        rdg_buffer_uav draw_infos;

        rdg_buffer_ref visible_item_indirect_args;
    };

    graph.add_pass<pass_data>(
        is_cluster ? "Build Cluster Draw Infos" : "Build Mesh Draw Infos",
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            data.cull_state = pass.add_buffer_srv(m_cull_state, RHI_PIPELINE_STAGE_COMPUTE);

            if (is_cluster)
            {
                data.batch_ranges =
                    pass.add_buffer_srv(m_cluster_batch_ranges, RHI_PIPELINE_STAGE_COMPUTE);
                data.visible_items =
                    pass.add_buffer_srv(m_visible_clusters, RHI_PIPELINE_STAGE_COMPUTE);
                data.draw_infos =
                    pass.add_buffer_uav(m_cluster_draw_infos, RHI_PIPELINE_STAGE_COMPUTE);
                data.visible_item_indirect_args = pass.add_buffer(
                    m_visible_cluster_indirect_args,
                    RHI_PIPELINE_STAGE_DRAW_INDIRECT,
                    RHI_ACCESS_INDIRECT_COMMAND_READ);
            }
            else
            {
                data.batch_ranges =
                    pass.add_buffer_srv(m_section_batch_ranges, RHI_PIPELINE_STAGE_COMPUTE);
                data.visible_items =
                    pass.add_buffer_srv(m_visible_meshes, RHI_PIPELINE_STAGE_COMPUTE);
                data.draw_infos =
                    pass.add_buffer_uav(m_mesh_draw_infos, RHI_PIPELINE_STAGE_COMPUTE);
                data.visible_item_indirect_args = pass.add_buffer(
                    m_visible_mesh_indirect_args,
                    RHI_PIPELINE_STAGE_DRAW_INDIRECT,
                    RHI_ACCESS_INDIRECT_COMMAND_READ);
            }
        },
        [&context, is_cluster](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            std::vector<std::wstring> defines;
            if (is_cluster)
            {
                defines.emplace_back(L"-DBUILD_CLUSTER_DRAW_INFOS");
            }

            command.set_pipeline({
                .compute_shader = device.get_shader<build_draw_infos_cs>(defines),
            });

            command.set_constant(
                build_draw_infos_cs::constant_data{
                    .cull_state = data.cull_state.get_bindless(),
                    .batch_ranges = data.batch_ranges.get_bindless(),
                    .visible_items = data.visible_items.get_bindless(),
                    .draw_infos = data.draw_infos.get_bindless(),
                });

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);
            command.set_parameter(1, context.get_scene_parameter());

            command.dispatch_indirect(data.visible_item_indirect_args.get_rhi());
        });
}
} // namespace violet