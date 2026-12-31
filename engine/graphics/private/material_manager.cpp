#include "graphics/material_manager.hpp"
#include "math/math.hpp"
#include <cassert>
#include <utility>

namespace violet
{
material_manager::material_manager(std::size_t material_buffer_size)
    : m_resolve_allocator(1)
{
    m_material_buffer = std::make_unique<persistent_buffer>(
        "Material Buffer",
        material_buffer_size,
        RHI_BUFFER_STORAGE | RHI_BUFFER_TRANSFER_DST);
}

material_manager::~material_manager() {}

material_id material_manager::add_material(material* material)
{
    std::scoped_lock lock(m_mutex);

    material_id id;

    if (m_free_material_ids.empty())
    {
        id = material_id(static_cast<std::uint32_t>(m_materials.size()));
        m_materials.emplace_back();
    }
    else
    {
        id = m_free_material_ids.back();
        m_free_material_ids.pop_back();
    }

    m_materials[id.get_index()] = {
        .material = material,
    };

    return id;
}

void material_manager::remove_material(material_id material_id)
{
    std::scoped_lock lock(m_mutex);

    auto& material_info = m_materials[material_id.get_index()];

    if (material_info.constant_allocation.offset != buffer_allocator::no_space)
    {
        m_material_buffer->free(material_info.constant_allocation);
    }

    if (material_info.shader_id != INVALID_RENDER_ID)
    {
        release_shader(material_info.shader_id);
    }

    material_info = {};

    m_free_material_ids.emplace_back(material_id.recycle());
}

render_id material_manager::acquire_resolve(const std::vector<std::wstring>& defines)
{
    resolve_key key = {
        .defines = defines,
    };

    auto iter = m_resolve_map.find(key);
    if (iter != m_resolve_map.end())
    {
        return iter->second;
    }

    render_id resolve_id = m_resolve_allocator.allocate();
    assert(resolve_id != index_allocator::no_space);

    if (resolve_id >= m_resolves.size())
    {
        m_resolves.resize(math::next_power_of_two(resolve_id + 1));
    }

    m_resolves[resolve_id] = {
        .defines = defines,
        .reference_count = 0,
    };

    m_resolve_map.emplace(std::move(key), resolve_id);

    return resolve_id;
}

void material_manager::release_resolve(render_id resolve_id)
{
    auto& resolve = m_resolves[resolve_id];

    assert(resolve.reference_count > 0);

    if (--resolve.reference_count > 0)
    {
        return;
    }

    resolve_key key = {
        .defines = resolve.defines,
    };

    m_resolve_map.erase(key);

    std::erase_if(
        m_resolve_pipelines,
        [resolve_id](const auto& pipeline)
        {
            return pipeline.first.shader_id == resolve_id;
        });

    resolve = {};

    m_resolve_allocator.free(resolve_id);
}

render_id material_manager::acquire_shader(render_id resolve_id, const material_shader& shader)
{
    shader_key key = {
        .resolve_id = resolve_id,
        .variant_flags = shader.variant_flags,
    };

    auto iter = m_shader_map.find(key);
    if (iter != m_shader_map.end())
    {
        return iter->second;
    }

    shader_info entry = {
        .shader = shader,
        .reference_count = 0,
        .resolve_id = resolve_id,
    };

    render_id shader_id = m_shader_allocator.allocate();
    assert(shader_id != index_allocator::no_space);

    if (shader_id >= m_shaders.size())
    {
        m_shaders.resize(math::next_power_of_two(shader_id + 1));
    }

    m_shaders[shader_id] = std::move(entry);

    m_shader_map.emplace(key, shader_id);

    ++m_resolves[resolve_id].reference_count;

    m_ray_tracing_dirty = true;

    return shader_id;
}

void material_manager::release_shader(render_id shader_id)
{
    auto& shader_entry = m_shaders[shader_id];

    assert(shader_entry.reference_count > 0);

    if (--shader_entry.reference_count > 0)
    {
        return;
    }

    shader_key key = {
        .resolve_id = shader_entry.resolve_id,
        .variant_flags = shader_entry.shader.variant_flags,
    };

    m_shader_map.erase(key);

    std::erase_if(
        m_raster_pipelines,
        [shader_id](const auto& pipeline)
        {
            return pipeline.first.shader_id == shader_id;
        });

    shader_entry = {};

    m_shader_allocator.free(shader_id);

    m_ray_tracing_dirty = true;

    release_resolve(key.resolve_id);
}

render_id material_manager::set_material_shader(
    material_id material_id,
    const material_shader& shader)
{
    std::scoped_lock lock(m_mutex);

    render_id resolve_id = acquire_resolve(shader.defines);
    render_id shader_id = acquire_shader(resolve_id, shader);

    auto& material_info = m_materials[material_id.get_index()];

    if (material_info.shader_id == shader_id)
    {
        return shader_id;
    }

    ++m_shaders[shader_id].reference_count;

    if (material_info.shader_id != INVALID_RENDER_ID)
    {
        release_shader(material_info.shader_id);
    }

    material_info.shader_id = shader_id;

    return shader_id;
}

render_id material_manager::set_material_render_state(
    material_id material_id,
    const material_render_state& render_state)
{
    std::scoped_lock lock(m_mutex);

    render_id render_state_id;

    auto iter = m_render_state_map.find(render_state);

    if (iter != m_render_state_map.end())
    {
        render_state_id = iter->second;
    }
    else
    {
        render_state_id = m_render_state_allocator.allocate();
        m_render_state_map.emplace(render_state, render_state_id);

        if (render_state_id >= m_render_states.size())
        {
            m_render_states.resize(math::next_power_of_two(render_state_id + 1));
        }

        m_render_states[render_state_id] = render_state;
    }

    m_materials[material_id.get_index()].render_state_id = render_state_id;

    return render_state_id;
}

void material_manager::set_shading_model(
    render_id shading_model_id,
    std::unique_ptr<shading_model>&& shading_model)
{
    std::scoped_lock lock(m_mutex);
    if (m_shading_models.size() <= shading_model_id)
    {
        m_shading_models.resize(shading_model_id + 1);
    }

    m_shading_models[shading_model_id] = std::move(shading_model);
}

shading_model* material_manager::get_shading_model(render_id shading_model_id) const noexcept
{
    std::scoped_lock lock(m_mutex);

    if (m_shading_models.size() <= shading_model_id ||
        m_shading_models[shading_model_id] == nullptr)
    {
        return nullptr;
    }

    return m_shading_models[shading_model_id].get();
}

void material_manager::upload(gpu_buffer_uploader& uploader)
{
    if (!m_dirty_materials.empty())
    {
        for (auto& [material_id, dirty_flags] : m_dirty_materials[0])
        {
            auto* material = m_materials[material_id].material;
            if (material != nullptr)
            {
                dirty_flags = material->get_dirty_flags();
                material->update();
            }
        }

        std::swap(m_dirty_materials[0], m_dirty_materials[1]);
        m_dirty_materials[0].clear();

        m_material_buffer->upload(
            uploader,
            RHI_PIPELINE_STAGE_VERTEX | RHI_PIPELINE_STAGE_FRAGMENT | RHI_PIPELINE_STAGE_COMPUTE,
            RHI_ACCESS_SHADER_READ);
    }

    if (m_ray_tracing_dirty)
    {
        m_ray_tracing_pipelines.clear();
        m_ray_tracing_dirty = false;

        // Ray tracing pipelines put the ray generation and miss shaders in groups 0 and 1.
        std::uint32_t group_offset = 2;
        for (auto& shader : m_shaders)
        {
            if (shader.reference_count != 0)
            {
                shader.ray_tracing_group_index = group_offset;
                ++group_offset;
            }
        }
    }
}

void material_manager::update_constant(material_id material_id, const void* data, std::size_t size)
{
    auto& material_info = m_materials[material_id.get_index()];

    if (material_info.constant_allocation.offset == buffer_allocator::no_space)
    {
        material_info.constant_allocation = m_material_buffer->allocate(size);
        material_info.constant_size = size;
    }
    else if (material_info.constant_size < size)
    {
        m_material_buffer->free(material_info.constant_allocation);
        material_info.constant_allocation = m_material_buffer->allocate(size);
        material_info.constant_size = size;
    }

    m_material_buffer->copy(data, size, material_info.constant_allocation.offset);
}

void material_manager::mark_dirty(material_id material_id)
{
    std::scoped_lock lock(m_mutex);
    m_dirty_materials[0].emplace_back(material_id.get_index(), 0);
}
} // namespace violet
