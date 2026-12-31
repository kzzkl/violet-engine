#include "graphics/render_graph/rdg_command.hpp"
#include "graphics/render_device.hpp"
#include <cassert>

namespace violet
{
rdg_command::rdg_command(rhi_command* command)
    : m_command(command)
{
    m_built_in_parameters[0] = render_device::instance().get_bindless_parameter();
}

void rdg_command::set_pipeline(const rdg_raster_pipeline& pipeline)
{
    rhi_raster_pipeline_desc desc = {
        .vertex_shader = pipeline.vertex_shader,
        .geometry_shader = pipeline.geometry_shader,
        .fragment_shader = pipeline.fragment_shader,
        .rasterizer_state = pipeline.rasterizer_state,
        .depth_stencil_state = pipeline.depth_stencil_state,
        .blend_state = pipeline.blend_state,
        .primitive_topology = pipeline.primitive_topology,
        .samples = pipeline.samples,
    };

    if (desc.rasterizer_state == nullptr)
    {
        desc.rasterizer_state = render_device::instance().get_rasterizer_state<>();
    }
    if (desc.depth_stencil_state == nullptr)
    {
        desc.depth_stencil_state = render_device::instance().get_depth_stencil_state<>();
    }
    if (desc.blend_state == nullptr)
    {
        desc.blend_state = render_device::instance().get_blend_state<>();
    }

    std::memcpy(
        desc.attachment_formats,
        m_attachment_formats.data(),
        rhi_constants::max_attachments * sizeof(rhi_format));

    set_pipeline(render_device::instance().get_pipeline(desc));
}

void rdg_command::set_pipeline(rhi_raster_pipeline* pipeline)
{
    m_command->set_pipeline(pipeline);
}

void rdg_command::set_pipeline(const rdg_compute_pipeline& pipeline)
{
    set_pipeline(
        render_device::instance().get_pipeline({
            .compute_shader = pipeline.compute_shader,
        }));
}

void rdg_command::set_pipeline(rhi_compute_pipeline* pipeline)
{
    m_command->set_pipeline(pipeline);
}

void rdg_command::set_pipeline(rhi_ray_tracing_pipeline* pipeline)
{
    m_command->set_pipeline(pipeline);
}
} // namespace violet