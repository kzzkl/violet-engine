#include "graphics/material.hpp"
#include "common/utility.hpp"
#include "graphics/material_manager.hpp"
#include <format>

namespace violet
{
material::material(std::string_view name, std::size_t constant_size, std::string_view shader_path)
    : m_name(name),
      m_shader_path(shader_path)
{
    if (m_shader_path.empty())
    {
        m_shader_path = std::format("materials/{}.hlsli", name);
    }

    auto* material_manager = render_device::instance().get_material_manager();
    m_material_id = material_manager->add_material(this);

    mark_dirty(DIRTY_FLAG_ALL);

    m_render_state = {
        .cull_mode = RHI_CULL_MODE_BACK,
        .polygon_mode = RHI_POLYGON_MODE_FILL,
        .primitive_topology = RHI_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
    };

    m_constant.resize(sizeof(material_header) + constant_size);
}

material::~material()
{
    if (m_material_id)
    {
        auto* material_manager = render_device::instance().get_material_manager();
        material_manager->remove_material(m_material_id);
    }
}

void material::set_cull_mode(rhi_cull_mode cull_mode)
{
    if (m_render_state.cull_mode != cull_mode)
    {
        m_render_state.cull_mode = cull_mode;
        mark_dirty(DIRTY_FLAG_PIPELINE);
    }
}

void material::set_polygon_mode(rhi_polygon_mode polygon_mode)
{
    if (m_render_state.polygon_mode != polygon_mode)
    {
        m_render_state.polygon_mode = polygon_mode;
        mark_dirty(DIRTY_FLAG_PIPELINE);
    }
}

void material::set_primitive_topology(rhi_primitive_topology primitive_topology)
{
    if (m_render_state.primitive_topology != primitive_topology)
    {
        m_render_state.primitive_topology = primitive_topology;
        mark_dirty(DIRTY_FLAG_PIPELINE);
    }
}

void material::set_shadow_cull_mode(rhi_cull_mode cull_mode)
{
    if (m_shadow_cull_mode != cull_mode || m_shadow_cull_mode_auto)
    {
        m_shadow_cull_mode = cull_mode;
        m_shadow_cull_mode_auto = false;
        mark_dirty(DIRTY_FLAG_PIPELINE);
    }
}

void material::set_shadow_cull_mode_auto()
{
    if (!m_shadow_cull_mode_auto)
    {
        m_shadow_cull_mode_auto = true;
        mark_dirty(DIRTY_FLAG_PIPELINE);
    }
}

void material::update()
{
    auto* material_manager = render_device::instance().get_material_manager();

    if (m_dirty_flags & DIRTY_FLAG_PIPELINE)
    {
        material_shader shader;

        if (get_opacity_cutoff())
        {
            shader.variant_flags |= SHADER_VARIANT_OPACITY_CUTOFF;
        }

        shader.defines.emplace_back(std::format(L"-DMATERIAL_NAME={}", string_to_wstring(m_name)));
        shader.defines.emplace_back(
            std::format(L"-DMATERIAL_SHADER=\"{}\"", string_to_wstring(m_shader_path)));

        m_shader_id = material_manager->set_material_shader(m_material_id, shader);
        m_render_state_id =
            material_manager->set_material_render_state(m_material_id, m_render_state);

        m_dirty_flags |= DIRTY_FLAG_CONSTANT;
    }

    if (m_dirty_flags & DIRTY_FLAG_CONSTANT)
    {
        auto& header = get_header_mutable();
        header.set_resolve_id(material_manager->get_resolve_id(m_shader_id));
        header.set_shadow_cull_mode(get_shadow_cull_mode());

        material_manager->update_constant(m_material_id, m_constant.data(), m_constant.size());
    }

    m_dirty_flags = DIRTY_FLAG_NONE;
}

void material::set_shading_model_impl(
    render_id shading_model_id,
    const std::function<std::unique_ptr<shading_model>()>& creator)
{
    auto* material_manager = render_device::instance().get_material_manager();

    if (material_manager->get_shading_model(shading_model_id) == nullptr)
    {
        material_manager->set_shading_model(shading_model_id, creator());
    }

    get_header_mutable().set_shading_model(shading_model_id);

    mark_dirty(DIRTY_FLAG_CONSTANT);
}

void material::mark_dirty(dirty_flags dirty_flags)
{
    if (m_dirty_flags == 0)
    {
        render_device::instance().get_material_manager()->mark_dirty(m_material_id);
    }

    m_dirty_flags |= dirty_flags;
}
} // namespace violet