#include "graphics/render_graph/rdg_command.hpp"
#include "graphics/render_scene/render_scene.hpp"
#include <cassert>

namespace violet
{
rdg_command::rdg_command(rhi_command* command, const render_context* context)
    : m_command(command),
      m_context(context)
{
    m_built_in_parameters[RDG_PARAMETER_BINDLESS] =
        render_device::instance().get_bindless_parameter();

    if (m_context != nullptr)
    {
        m_built_in_parameters[RDG_PARAMETER_SCENE] = m_context->get_scene().parameter;
        m_built_in_parameters[RDG_PARAMETER_CAMERA] = m_context->get_camera().parameter;
    }
}

void rdg_command::set_pipeline(const rdg_raster_pipeline& pipeline)
{
    assert(m_render_pass);

    rhi_raster_pipeline_desc desc = pipeline.get_desc(m_render_pass);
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

    set_pipeline(render_device::instance().get_pipeline(desc));
}

void rdg_command::set_pipeline(rhi_raster_pipeline* pipeline)
{
    m_command->set_pipeline(pipeline);
}

void rdg_command::set_pipeline(const rdg_compute_pipeline& pipeline)
{
    set_pipeline(render_device::instance().get_pipeline(pipeline.get_desc()));
}

void rdg_command::set_pipeline(rhi_compute_pipeline* pipeline)
{
    m_command->set_pipeline(pipeline);
}

void rdg_command::set_pipeline(const rdg_ray_tracing_pipeline& pipeline)
{
    set_pipeline(render_device::instance().get_pipeline(pipeline.get_desc()));
}

void rdg_command::set_pipeline(rhi_ray_tracing_pipeline* pipeline)
{
    m_command->set_pipeline(pipeline);
}

void rdg_command::set_viewport()
{
    set_viewport(m_context->get_viewport());
}

void rdg_command::set_scissor()
{
    set_scissor(m_context->get_scissor_rects());
}
} // namespace violet