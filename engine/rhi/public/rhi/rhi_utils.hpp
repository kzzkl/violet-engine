#pragma once

#include "algorithm/hash.hpp"
#include "rhi/rhi.hpp"
#include <array>
#include <cstring>

namespace violet
{
struct rhi_parameter_hash
{
    std::size_t operator()(const rhi_parameter_desc& desc) const noexcept
    {
        rhi_parameter_binding bindings[rhi_constants::max_parameter_bindings];
        std::memset(&bindings, 0, sizeof(bindings));

        for (std::uint32_t i = 0; i < desc.binding_count; ++i)
        {
            bindings[i].type = desc.bindings[i].type;
            bindings[i].stages = desc.bindings[i].stages;
            bindings[i].size = desc.bindings[i].size;
        }

        std::uint64_t hash0 = hash::xx_hash(&desc.flags, sizeof(rhi_parameter_flags));
        std::uint64_t hash1 = hash::xx_hash(
            &bindings,
            sizeof(rhi_parameter_binding) * rhi_constants::max_parameter_bindings);

        return hash::combine(hash0, hash1);
    }
};

struct rhi_texture_hash
{
    std::size_t operator()(const rhi_texture_desc& desc) const noexcept
    {
        rhi_texture_desc copy;
        std::memset(&copy, 0, sizeof(rhi_texture_desc));

        copy.extent = desc.extent;
        copy.format = desc.format;
        copy.flags = desc.flags;
        copy.level_count = desc.level_count;
        copy.layer_count = desc.layer_count;
        copy.samples = desc.samples;
        copy.layout = desc.layout;

        return hash::xx_hash(&copy, sizeof(rhi_texture_desc));
    }
};

struct rhi_buffer_hash
{
    std::size_t operator()(const rhi_buffer_desc& desc) const noexcept
    {
        rhi_buffer_desc copy;
        std::memset(&copy, 0, sizeof(rhi_buffer_desc));

        copy.data = desc.data;
        copy.size = desc.size;
        copy.flags = desc.flags;

        return hash::xx_hash(&copy, sizeof(rhi_buffer_desc));
    }
};

struct rhi_raster_pipeline_hash
{
    std::size_t operator()(const rhi_raster_pipeline_desc& desc) const noexcept
    {
        struct key1
        {
            rhi_shader* vertex_shader;
            rhi_shader* geometry_shader;
            rhi_shader* fragment_shader;

            const rhi_rasterizer_state* rasterizer_state;
            const rhi_depth_stencil_state* depth_stencil_state;
            const rhi_blend_state* blend_state;
        };

        struct key2
        {
            rhi_primitive_topology primitive_topology;
            rhi_sample_count samples;
        };

        std::size_t hash = 0;

        hash = hash::combine(
            hash,
            hash::xx_hash(
                key1{
                    .vertex_shader = desc.vertex_shader,
                    .geometry_shader = desc.geometry_shader,
                    .fragment_shader = desc.fragment_shader,
                    .rasterizer_state = desc.rasterizer_state,
                    .depth_stencil_state = desc.depth_stencil_state,
                    .blend_state = desc.blend_state,
                }));

        hash = hash::combine(
            hash,
            hash::xx_hash(
                key2{
                    .primitive_topology = desc.primitive_topology,
                    .samples = desc.samples,
                }));

        hash = hash::combine(hash, hash::xx_hash(desc.attachment_formats));

        return hash;
    }
};

struct rhi_compute_pipeline_hash
{
    std::size_t operator()(const rhi_compute_pipeline_desc& desc) const noexcept
    {
        return hash::xx_hash(desc);
    }
};

struct rhi_ray_tracing_pipeline_hash
{
    std::size_t operator()(const rhi_ray_tracing_pipeline_desc& desc) const noexcept
    {
        return 0;
    }
};

struct rhi_sampler_hash
{
    std::size_t operator()(const rhi_sampler_desc& desc) const noexcept
    {
        rhi_sampler_desc copy;
        std::memset(&copy, 0, sizeof(rhi_sampler_desc));

        copy.mag_filter = desc.mag_filter;
        copy.min_filter = desc.min_filter;
        copy.address_mode_u = desc.address_mode_u;
        copy.address_mode_v = desc.address_mode_v;
        copy.address_mode_w = desc.address_mode_w;
        copy.min_level = desc.min_level;
        copy.max_level = desc.max_level;
        copy.reduction_mode = desc.reduction_mode;

        return hash::xx_hash(&copy, sizeof(rhi_sampler_desc));
    }
};

inline bool operator==(const rhi_parameter_desc& a, const rhi_parameter_desc& b) noexcept
{
    if (a.binding_count != b.binding_count)
    {
        return false;
    }

    for (std::size_t i = 0; i < a.binding_count; ++i)
    {
        if (a.bindings[i].type != b.bindings[i].type ||
            a.bindings[i].stages != b.bindings[i].stages ||
            a.bindings[i].size != b.bindings[i].size)
        {
            return false;
        }
    }

    return true;
}

inline bool operator==(const rhi_texture_desc& a, const rhi_texture_desc& b) noexcept
{
    return a.extent == b.extent && a.format == b.format && a.flags == b.flags &&
           a.level_count == b.level_count && a.layer_count == b.layer_count &&
           a.samples == b.samples && a.layout == b.layout;
}

inline bool operator==(const rhi_buffer_desc& a, const rhi_buffer_desc& b) noexcept
{
    return a.data == b.data && a.size == b.size && a.flags == b.flags;
}

inline bool operator==(const rhi_attachment_desc& a, const rhi_attachment_desc& b) noexcept
{
    return a.format == b.format && a.samples == b.samples && a.layout == b.layout &&
           a.initial_layout == b.initial_layout && a.final_layout == b.final_layout &&
           a.load_op == b.load_op && a.store_op == b.store_op &&
           a.stencil_load_op == b.stencil_load_op && a.stencil_store_op == b.stencil_store_op;
}

inline bool operator==(
    const rhi_raster_pipeline_desc& a,
    const rhi_raster_pipeline_desc& b) noexcept
{
    for (std::size_t i = 0; i < rhi_constants::max_attachments; ++i)
    {
        if (a.attachment_formats[i] != b.attachment_formats[i])
        {
            return false;
        }
    }

    return a.vertex_shader == b.vertex_shader && a.geometry_shader == b.geometry_shader &&
           a.fragment_shader == b.fragment_shader && a.rasterizer_state == b.rasterizer_state &&
           a.blend_state == b.blend_state && a.depth_stencil_state == b.depth_stencil_state &&
           a.primitive_topology == b.primitive_topology && a.samples == b.samples;
}

inline bool operator==(
    const rhi_compute_pipeline_desc& a,
    const rhi_compute_pipeline_desc& b) noexcept
{
    return a.compute_shader == b.compute_shader;
}

inline bool operator==(
    const rhi_ray_tracing_pipeline_desc& a,
    const rhi_ray_tracing_pipeline_desc& b) noexcept
{
    if (a.shader_count != b.shader_count || a.group_count != b.group_count)
    {
        return false;
    }

    for (std::size_t i = 0; i < a.shader_count; ++i)
    {
        if (a.shaders[i] != b.shaders[i])
        {
            return false;
        }
    }

    for (std::size_t i = 0; i < a.group_count; ++i)
    {
        if (a.groups[i] != b.groups[i])
        {
            return false;
        }
    }

    return true;
}

inline bool operator==(const rhi_sampler_desc& a, const rhi_sampler_desc& b) noexcept
{
    return a.mag_filter == b.mag_filter && a.min_filter == b.min_filter &&
           a.address_mode_u == b.address_mode_u && a.address_mode_v == b.address_mode_v &&
           a.address_mode_w == b.address_mode_w && a.min_level == b.min_level &&
           a.max_level == b.max_level;
}
} // namespace violet