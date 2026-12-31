#pragma once

#include "graphics/render_graph/render_graph.hpp"

namespace violet
{
enum cull_stage
{
    CULL_STAGE_MAIN_PASS,
    CULL_STAGE_POST_PASS,
};

class cull_pass
{
public:
    struct parameter
    {
        cull_stage stage;

        rdg_texture* hzb;

        rdg_buffer* cluster_queue;
        rdg_buffer* cluster_queue_state;
        float cluster_threshold;

        rdg_buffer* mesh_draw_commands;
        rdg_buffer* mesh_draw_infos;

        rdg_buffer* cluster_draw_commands;
        rdg_buffer* cluster_draw_infos;

        rdg_buffer* draw_counts;

        rdg_buffer* cull_state;

        rdg_buffer* recheck_instances;
        rdg_buffer* recheck_instance_indirect_args;
    };

    void add(render_graph& graph, const render_context& context, const parameter& parameter);

private:
    void prepare(render_graph& graph);

    void instance_cull(render_graph& graph, const render_context& context);

    void prepare_cluster_cull(
        render_graph& graph,
        rdg_buffer* dispatch_buffer,
        bool cull_cluster_node,
        bool recheck);
    void cluster_cull(
        render_graph& graph,
        const render_context& context,
        const parameter& parameter);

    void build_draw_commands(render_graph& graph, const render_context& context, bool is_cluster);
    void build_draw_infos(render_graph& graph, const render_context& context, bool is_cluster);

    rdg_texture* m_hzb{nullptr};
    rhi_sampler* m_hzb_sampler{nullptr};

    rdg_buffer* m_cull_state;

    rdg_buffer* m_section_batch_ranges{nullptr};
    rdg_buffer* m_cluster_batch_ranges{nullptr};

    rdg_buffer* m_visible_meshes{nullptr};
    rdg_buffer* m_visible_mesh_indirect_args{nullptr};

    rdg_buffer* m_visible_clusters{nullptr};
    rdg_buffer* m_visible_cluster_indirect_args{nullptr};

    rdg_buffer* m_mesh_draw_commands;
    rdg_buffer* m_mesh_draw_infos;

    rdg_buffer* m_cluster_draw_commands;
    rdg_buffer* m_cluster_draw_infos;

    rdg_buffer* m_draw_counts;

    rdg_buffer* m_cluster_queue{nullptr};
    rdg_buffer* m_cluster_queue_state{nullptr};

    rdg_buffer* m_recheck_instances{nullptr};
    rdg_buffer* m_recheck_instance_indirect_args{nullptr};

    cull_stage m_stage;
};
} // namespace violet