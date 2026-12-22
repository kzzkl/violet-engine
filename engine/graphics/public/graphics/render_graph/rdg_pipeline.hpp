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

    rhi_raster_pipeline_desc get_desc(rhi_render_pass* render_pass) const noexcept
    {
        rhi_raster_pipeline_desc desc = {};
        desc.vertex_shader = vertex_shader;
        desc.geometry_shader = geometry_shader;
        desc.fragment_shader = fragment_shader;
        desc.rasterizer_state = rasterizer_state;
        desc.depth_stencil_state = depth_stencil_state;
        desc.blend_state = blend_state;
        desc.primitive_topology = primitive_topology;
        desc.samples = samples;
        desc.render_pass = render_pass;
        return desc;
    }
};

struct rdg_compute_pipeline
{
    rhi_shader* compute_shader;

    rhi_compute_pipeline_desc get_desc() const noexcept
    {
        return {
            .compute_shader = compute_shader,
        };
    }
};

struct rdg_ray_tracing_pipeline
{
    std::vector<rhi_shader*> shaders;
    std::vector<rhi_ray_tracing_shader_group> groups;

    rhi_ray_tracing_pipeline_desc get_desc() const noexcept
    {
        return {
            .shaders = shaders.data(),
            .shader_count = static_cast<std::uint32_t>(shaders.size()),
            .groups = groups.data(),
            .group_count = static_cast<std::uint32_t>(groups.size()),
        };
    }
};
} // namespace violet