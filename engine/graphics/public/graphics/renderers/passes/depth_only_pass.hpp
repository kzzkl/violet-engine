#pragma once

#include "graphics/material.hpp"
#include "graphics/render_graph/render_graph.hpp"

namespace violet
{
class depth_only_pass
{
public:
    struct parameter
    {
        rdg_buffer* draw_commands;
        rdg_buffer* draw_counts;
        rdg_buffer* draw_infos;

        rdg_texture* depth_buffer;

        surface_type surface_type;

        bool clear;

        rhi_compare_op depth_compare_op;
        bool stencil_enable;
        rhi_stencil_state stencil_front;
        rhi_stencil_state stencil_back;
        rhi_cull_mode cull_mode;
        rhi_primitive_topology primitive_topology;
    };

    void add(render_graph& graph, const parameter& parameter);
};
} // namespace violet