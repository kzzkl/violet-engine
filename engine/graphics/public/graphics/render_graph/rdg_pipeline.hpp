#pragma once

#include "rhi/rhi.hpp"
#include <vector>

namespace violet
{
struct rdg_raster_pipeline
{
    rhi_shader* vertex_shader;
    rhi_shader* geometry_shader;
    rhi_shader* fragment_shader;

    const rhi_rasterizer_state* rasterizer_state;
    const rhi_depth_stencil_state* depth_stencil_state;
    const rhi_blend_state* blend_state;

    rhi_primitive_topology primitive_topology;
    rhi_sample_count samples;
};

struct rdg_compute_pipeline
{
    rhi_shader* compute_shader;
};

struct rdg_ray_tracing_pipeline
{
    std::vector<rhi_shader*> shaders;
    std::vector<rhi_ray_tracing_shader_group> groups;
};
} // namespace violet