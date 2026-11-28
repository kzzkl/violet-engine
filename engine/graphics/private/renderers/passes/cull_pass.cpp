#include "graphics/renderers/passes/cull_pass.hpp"
#include "graphics/geometry_manager.hpp"
#include "graphics/graphics_config.hpp"
#include "graphics/render_scene/render_scene_mesh.hpp"

namespace violet
{
struct prepare_cull_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/cull/prepare.hlsl";

    struct constant_data
    {
        std::uint32_t cull_state;
        std::uint32_t recheck_instance_indirect_args;
        std::uint32_t visible_instance_indirect_args;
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

        std::uint32_t mesh_draw_counts;
        std::uint32_t cluster_draw_counts;

        std::uint32_t cluster_queue;
        std::uint32_t cluster_queue_state;

        std::uint32_t cull_state;

        std::uint32_t instance_command_infos;

        std::uint32_t visible_instances;
        std::uint32_t visible_instance_indirect_args;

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
        std::uint32_t instance_command_infos;
        std::uint32_t visible_clusters;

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
        std::uint32_t mesh_draw_commands;
        std::uint32_t mesh_draw_infos;
        std::uint32_t mesh_batches;

        std::uint32_t cluster_draw_commands;
        std::uint32_t cluster_batches;

        std::uint32_t visible_instances;
        std::uint32_t instance_command_infos;

        std::uint32_t cull_state;

        std::uint32_t visible_cluster_indirect_args;

        std::uint32_t max_draw_instances;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
        {.space = 1, .desc = scene},
    };
};

struct fill_cluster_draw_infos_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/cull/fill_cluster_draw_infos.hlsl";

    struct constant_data
    {
        std::uint32_t cull_state;
        std::uint32_t visible_clusters;
        std::uint32_t cluster_draw_infos;
        std::uint32_t instance_command_infos;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
        {.space = 1, .desc = scene},
    };
};

void cull_pass::add(render_graph& graph, const parameter& parameter)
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

    const auto& mesh_module = graph.get_context().get_module<render_scene_mesh>();
    const auto& primary_batcher = mesh_module.get_primary_batcher();

    std::uint32_t instance_count = math::next_power_of_two(primary_batcher.get_instance_count());

    struct instance_command_info
    {
        std::uint32_t batch_index;
        std::uint32_t draw_offset;
        std::uint32_t draw_count;
    };
    m_instance_command_infos = graph.add_buffer(
        "Instance Command Infos",
        std::min(instance_count, max_draw_commands) * sizeof(instance_command_info),
        RHI_BUFFER_STORAGE);

    m_visible_instances = graph.add_buffer(
        "Visible Instances",
        std::min(instance_count, max_draw_commands) * sizeof(std::uint32_t),
        RHI_BUFFER_STORAGE);
    m_visible_instance_indirect_args = graph.add_buffer(
        "Visible Instance Indirect Args",
        sizeof(shader::dispatch_command),
        RHI_BUFFER_STORAGE | RHI_BUFFER_INDIRECT);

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

    m_cluster_queue = parameter.cluster_queue;
    m_cluster_queue_state = parameter.cluster_queue_state;

    m_mesh_draw_commands = parameter.mesh_draw_commands;
    m_mesh_draw_counts = parameter.mesh_draw_counts;
    m_mesh_draw_infos = parameter.mesh_draw_infos;

    m_cluster_draw_commands = parameter.cluster_draw_commands;
    m_cluster_draw_counts = parameter.cluster_draw_counts;
    m_cluster_draw_infos = parameter.cluster_draw_infos;

    m_cull_state = parameter.cull_state;

    m_recheck_instances = parameter.recheck_instances;
    m_recheck_instance_indirect_args = parameter.recheck_instance_indirect_args;

    m_stage = parameter.stage;

    add_prepare_pass(graph);

    add_instance_cull_pass(graph);

    if (parameter.cluster_draw_commands != nullptr)
    {
        rdg_scope cluster_scope(graph, "Cluster Cull");
        add_cluster_cull_pass(graph, parameter);
    }

    build_draw_commands(graph);

    if (parameter.cluster_draw_commands != nullptr)
    {
        fill_cluster_draw_infos(graph);
    }
}

void cull_pass::add_prepare_pass(render_graph& graph)
{
    rdg_scope scope(graph, "Prepare");

    struct reset_data
    {
        rdg_buffer_ref mesh_draw_counts;
        rdg_buffer_ref cluster_draw_counts;
        rdg_buffer_ref cluster_queue_state;
    };

    graph.add_pass<reset_data>(
        "Reset Buffer",
        RDG_PASS_TRANSFER,
        [&](reset_data& data, rdg_pass& pass)
        {
            if (m_mesh_draw_counts != nullptr)
            {
                data.mesh_draw_counts = pass.add_buffer(
                    m_mesh_draw_counts,
                    RHI_PIPELINE_STAGE_TRANSFER,
                    RHI_ACCESS_TRANSFER_WRITE);
            }

            if (m_cluster_draw_counts != nullptr)
            {
                data.cluster_draw_counts = pass.add_buffer(
                    m_cluster_draw_counts,
                    RHI_PIPELINE_STAGE_TRANSFER,
                    RHI_ACCESS_TRANSFER_WRITE);
            }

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
        },
        [](const reset_data& data, rdg_command& command)
        {
            if (data.mesh_draw_counts)
            {
                command.fill_buffer(
                    data.mesh_draw_counts.get_rhi(),
                    {
                        .offset = 0,
                        .size = data.mesh_draw_counts.get_size(),
                    },
                    0);
            }

            if (data.cluster_draw_counts)
            {
                command.fill_buffer(
                    data.cluster_draw_counts.get_rhi(),
                    {
                        .offset = 0,
                        .size = data.cluster_draw_counts.get_size(),
                    },
                    0);
            }

            if (data.cluster_queue_state)
            {
                command.fill_buffer(
                    data.cluster_queue_state.get_rhi(),
                    {
                        .offset = 0,
                        .size = data.cluster_queue_state.get_size(),
                    },
                    0);
            }
        });

    struct init_data
    {
        rdg_buffer_uav cull_state;
        rdg_buffer_uav recheck_instance_indirect_args;
        rdg_buffer_uav visible_instance_indirect_args;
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

            data.visible_instance_indirect_args =
                pass.add_buffer_uav(m_visible_instance_indirect_args, RHI_PIPELINE_STAGE_COMPUTE);
            data.visible_cluster_indirect_args =
                pass.add_buffer_uav(m_visible_cluster_indirect_args, RHI_PIPELINE_STAGE_COMPUTE);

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
                    .visible_instance_indirect_args =
                        data.visible_instance_indirect_args.get_bindless(),
                    .visible_cluster_indirect_args =
                        data.visible_cluster_indirect_args.get_bindless(),
                    .cull_stage = static_cast<std::uint32_t>(data.cull_stage),
                });

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);

            command.dispatch_1d(1, 1);
        });
}

void cull_pass::add_instance_cull_pass(render_graph& graph)
{
    struct pass_data
    {
        rdg_texture_srv hzb;
        rhi_sampler* hzb_sampler;

        rdg_buffer_uav mesh_draw_counts;
        rdg_buffer_uav cluster_draw_counts;

        rdg_buffer_uav cluster_queue;
        rdg_buffer_uav cluster_queue_state;

        rdg_buffer_uav cull_state;
        rdg_buffer_uav instance_command_infos;

        rdg_buffer_uav visible_instances;
        rdg_buffer_uav visible_instance_indirect_args;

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
            const auto& mesh_module = graph.get_context().get_module<render_scene_mesh>();

            data.hzb = pass.add_texture_srv(m_hzb, RHI_PIPELINE_STAGE_COMPUTE);
            data.hzb_sampler = m_hzb_sampler;

            if (m_mesh_draw_commands != nullptr)
            {
                data.mesh_draw_counts =
                    pass.add_buffer_uav(m_mesh_draw_counts, RHI_PIPELINE_STAGE_COMPUTE);
            }
            else
            {
                data.mesh_draw_counts.reset();
            }

            if (m_cluster_draw_commands != nullptr)
            {
                data.cluster_draw_counts =
                    pass.add_buffer_uav(m_cluster_draw_counts, RHI_PIPELINE_STAGE_COMPUTE);
            }
            else
            {
                data.cluster_draw_counts.reset();
            }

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

            data.visible_instances =
                pass.add_buffer_uav(m_visible_instances, RHI_PIPELINE_STAGE_COMPUTE);
            data.visible_instance_indirect_args =
                pass.add_buffer_uav(m_visible_instance_indirect_args, RHI_PIPELINE_STAGE_COMPUTE);

            data.cull_state = pass.add_buffer_uav(m_cull_state, RHI_PIPELINE_STAGE_COMPUTE);
            data.instance_command_infos =
                pass.add_buffer_uav(m_instance_command_infos, RHI_PIPELINE_STAGE_COMPUTE);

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
        [stage = m_stage](const pass_data& data, rdg_command& command)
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
                .mesh_draw_counts =
                    data.mesh_draw_counts ? data.mesh_draw_counts.get_bindless() : 0,
                .cluster_draw_counts =
                    data.cluster_draw_counts ? data.cluster_draw_counts.get_bindless() : 0,
                .cluster_queue = data.cluster_queue ? data.cluster_queue.get_bindless() : 0,
                .cluster_queue_state =
                    data.cluster_queue_state ? data.cluster_queue_state.get_bindless() : 0,
                .cull_state = data.cull_state.get_bindless(),
                .instance_command_infos = data.instance_command_infos.get_bindless(),
                .visible_instances = data.visible_instances.get_bindless(),
                .visible_instance_indirect_args =
                    data.visible_instance_indirect_args.get_bindless(),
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
            command.set_parameter(1, RDG_PARAMETER_SCENE);
            command.set_parameter(2, RDG_PARAMETER_CAMERA);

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

void cull_pass::add_cluster_cull_pass(render_graph& graph, const parameter& parameter)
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
        rdg_buffer_uav instance_command_infos;
        rdg_buffer_uav visible_clusters;

        rdg_buffer_ref dispatch_buffer;

        float threshold;
    };

    std::uint32_t cluster_node_depth =
        render_device::instance().get_geometry_manager()->get_cluster_node_depth();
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
                    data.instance_command_infos =
                        pass.add_buffer_uav(m_instance_command_infos, RHI_PIPELINE_STAGE_COMPUTE);
                    data.visible_clusters =
                        pass.add_buffer_uav(m_visible_clusters, RHI_PIPELINE_STAGE_COMPUTE);
                }

                data.threshold = parameter.cluster_threshold;
            },
            [=, stage = m_stage](const pass_data& data, rdg_command& command)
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
                    constant.instance_command_infos = data.instance_command_infos.get_bindless();
                    constant.visible_clusters = data.visible_clusters.get_bindless();
                }

                command.set_constant(constant);
                command.set_parameter(0, RDG_PARAMETER_BINDLESS);
                command.set_parameter(1, RDG_PARAMETER_SCENE);
                command.set_parameter(2, RDG_PARAMETER_CAMERA);

                command.dispatch_indirect(data.dispatch_buffer.get_rhi(), 0);
            });
    }
}

void cull_pass::build_draw_commands(render_graph& graph)
{
    struct pass_data
    {
        rdg_buffer_uav mesh_draw_commands;
        rdg_buffer_uav mesh_draw_infos;

        rdg_buffer_uav cluster_draw_commands;

        rhi_buffer_srv* mesh_batches;
        rhi_buffer_srv* cluster_batches;

        rdg_buffer_srv visible_instances;
        rdg_buffer_uav instance_command_infos;

        rdg_buffer_uav cull_state;

        rdg_buffer_uav visible_cluster_indirect_args;

        rdg_buffer_ref visible_instance_indirect_args;
    };

    graph.add_pass<pass_data>(
        "Build Draw Commands",
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            const auto& mesh_module = graph.get_context().get_module<render_scene_mesh>();
            const auto& primary_batcher = mesh_module.get_primary_batcher();

            if (m_mesh_draw_commands != nullptr)
            {
                data.mesh_draw_commands =
                    pass.add_buffer_uav(m_mesh_draw_commands, RHI_PIPELINE_STAGE_COMPUTE);
                data.mesh_draw_infos =
                    pass.add_buffer_uav(m_mesh_draw_infos, RHI_PIPELINE_STAGE_COMPUTE);
                data.mesh_batches = primary_batcher.get_mesh_batch_buffer()->get_srv();
            }
            else
            {
                data.mesh_draw_commands.reset();
                data.mesh_draw_infos.reset();
                data.mesh_batches = nullptr;
            }

            if (m_cluster_draw_commands != nullptr)
            {
                data.cluster_draw_commands =
                    pass.add_buffer_uav(m_cluster_draw_commands, RHI_PIPELINE_STAGE_COMPUTE);
                data.cluster_batches = primary_batcher.get_cluster_batch_buffer()->get_srv();
                data.visible_cluster_indirect_args = pass.add_buffer_uav(
                    m_visible_cluster_indirect_args,
                    RHI_PIPELINE_STAGE_COMPUTE);
            }
            else
            {
                data.cluster_draw_commands.reset();
                data.cluster_batches = nullptr;
                data.visible_cluster_indirect_args.reset();
            }

            data.visible_instances =
                pass.add_buffer_srv(m_visible_instances, RHI_PIPELINE_STAGE_COMPUTE);
            data.instance_command_infos =
                pass.add_buffer_uav(m_instance_command_infos, RHI_PIPELINE_STAGE_COMPUTE);
            data.cull_state = pass.add_buffer_uav(m_cull_state, RHI_PIPELINE_STAGE_COMPUTE);

            data.visible_instance_indirect_args = pass.add_buffer(
                m_visible_instance_indirect_args,
                RHI_PIPELINE_STAGE_DRAW_INDIRECT,
                RHI_ACCESS_INDIRECT_COMMAND_READ);
        },
        [](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline({
                .compute_shader = device.get_shader<build_draw_commands_cs>(),
            });

            build_draw_commands_cs::constant_data constant = {
                .visible_instances = data.visible_instances.get_bindless(),
                .instance_command_infos = data.instance_command_infos.get_bindless(),
                .cull_state = data.cull_state.get_bindless(),
                .max_draw_instances = graphics_config::get_max_draw_instances(),
            };

            if (data.mesh_draw_commands)
            {
                constant.mesh_draw_commands = data.mesh_draw_commands.get_bindless();
                constant.mesh_draw_infos = data.mesh_draw_infos.get_bindless();
                constant.mesh_batches = data.mesh_batches->get_bindless();
            }

            if (data.cluster_draw_commands)
            {
                constant.cluster_draw_commands = data.cluster_draw_commands.get_bindless();
                constant.cluster_batches = data.cluster_batches->get_bindless();
                constant.visible_cluster_indirect_args =
                    data.visible_cluster_indirect_args.get_bindless();
            }

            command.set_constant(constant);

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);
            command.set_parameter(1, RDG_PARAMETER_SCENE);

            command.dispatch_indirect(data.visible_instance_indirect_args.get_rhi());
        });
}

void cull_pass::fill_cluster_draw_infos(render_graph& graph)
{
    struct pass_data
    {
        rdg_buffer_srv cull_state;
        rdg_buffer_srv visible_clusters;
        rdg_buffer_uav cluster_draw_infos;
        rdg_buffer_srv instance_command_infos;

        rdg_buffer_ref visible_cluster_indirect_args;
    };

    graph.add_pass<pass_data>(
        "Fill Cluster Draw Infos",
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            data.cull_state = pass.add_buffer_srv(m_cull_state, RHI_PIPELINE_STAGE_COMPUTE);
            data.visible_clusters =
                pass.add_buffer_srv(m_visible_clusters, RHI_PIPELINE_STAGE_COMPUTE);
            data.cluster_draw_infos =
                pass.add_buffer_uav(m_cluster_draw_infos, RHI_PIPELINE_STAGE_COMPUTE);
            data.instance_command_infos =
                pass.add_buffer_srv(m_instance_command_infos, RHI_PIPELINE_STAGE_COMPUTE);

            data.visible_cluster_indirect_args = pass.add_buffer(
                m_visible_cluster_indirect_args,
                RHI_PIPELINE_STAGE_DRAW_INDIRECT,
                RHI_ACCESS_INDIRECT_COMMAND_READ);
        },
        [](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline({
                .compute_shader = device.get_shader<fill_cluster_draw_infos_cs>(),
            });

            command.set_constant(
                fill_cluster_draw_infos_cs::constant_data{
                    .cull_state = data.cull_state.get_bindless(),
                    .visible_clusters = data.visible_clusters.get_bindless(),
                    .cluster_draw_infos = data.cluster_draw_infos.get_bindless(),
                    .instance_command_infos = data.instance_command_infos.get_bindless(),
                });

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);
            command.set_parameter(1, RDG_PARAMETER_SCENE);

            command.dispatch_indirect(data.visible_cluster_indirect_args.get_rhi());
        });
}
} // namespace violet