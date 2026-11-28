#pragma once

#include "graphics/render_graph/render_graph.hpp"
#include "graphics/render_scene/render_batcher.hpp"
#include <optional>

namespace violet
{
class mesh_pass
{
public:
    using pipeline_selector =
        std::optional<rdg_raster_pipeline> (*)(const primary_batcher::pipeline_batch&);

    struct attachment
    {
        rdg_texture* texture{nullptr};
        rhi_attachment_store_op store_op{RHI_ATTACHMENT_STORE_OP_STORE};
        rhi_attachment_load_op load_op{RHI_ATTACHMENT_LOAD_OP_LOAD};
        rhi_clear_value clear_value{};
    };

    struct parameter
    {
        rdg_buffer* mesh_draw_commands;
        rdg_buffer* mesh_draw_counts;
        rdg_buffer* mesh_draw_infos;

        rdg_buffer* cluster_draw_commands;
        rdg_buffer* cluster_draw_counts;
        rdg_buffer* cluster_draw_infos;

        std::span<attachment> render_targets;
        attachment depth_buffer;

        pipeline_selector pipeline_selector;
    };

    void add(render_graph& graph, const parameter& parameter);
};
} // namespace violet