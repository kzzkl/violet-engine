#pragma once

#include "graphics/render_graph/render_graph.hpp"

namespace violet
{
class gbuffer_pass
{
public:
    enum debug_mode
    {
        DEBUG_MODE_NONE,
        DEBUG_MODE_CLUSTER,
        DEBUG_MODE_TRIANGLE,
    };

    struct parameter
    {
        rdg_buffer* mesh_draw_commands;
        rdg_buffer* mesh_draw_infos;
        rdg_buffer* cluster_draw_commands;
        rdg_buffer* cluster_draw_infos;
        rdg_buffer* draw_counts;

        std::span<rdg_texture*> gbuffers;
        rdg_texture* depth_buffer;

        bool main_pass;
        bool use_visibility_rendering{true};

        debug_mode debug_mode{DEBUG_MODE_NONE};
        rdg_texture* debug_output{nullptr};
    };

    void add(render_graph& graph, const render_context& context, const parameter& parameter);

private:
    static constexpr std::uint32_t tile_size = 8;

    void add_clear_pass(render_graph& graph, const parameter& parameter);

    void add_visibility_pass(
        render_graph& graph,
        const render_context& context,
        const parameter& parameter,
        rhi_attachment_load_op load_op);
    void add_material_classify_pass(render_graph& graph, const render_context& context);
    void add_material_resolve_pass(
        render_graph& graph,
        const render_context& context,
        const parameter& parameter);

    void add_deferred_pass(
        render_graph& graph,
        const render_context& context,
        const parameter& parameter,
        rhi_attachment_load_op load_op);

    void add_debug_pass(
        render_graph& graph,
        const render_context& context,
        const parameter& parameter);

    rdg_texture* m_visibility_buffer{nullptr};
    rdg_buffer* m_worklist_buffer{nullptr};
    rdg_buffer* m_worklist_size_buffer{nullptr};
    rdg_buffer* m_material_offset_buffer{nullptr};
    rdg_buffer* m_resolve_dispatch_buffer{nullptr};

    std::uint32_t m_tile_count;
};
} // namespace violet