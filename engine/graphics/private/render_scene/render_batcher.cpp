#include "graphics/render_scene/render_batcher.hpp"
#include "gpu_buffer_uploader.hpp"
#include "graphics/geometry_manager.hpp"
#include "graphics/material_manager.hpp"

namespace violet
{
primary_batcher::primary_batcher() {}

std::vector<std::uint32_t> primary_batcher::add_instances(
    std::span<const instance_change> instances)
{
    auto* geometry_manager = render_device::instance().get_geometry_manager();
    auto* material_manager = render_device::instance().get_material_manager();

    std::vector<std::uint32_t> batch_index;
    batch_index.reserve(instances.size());

    for (const auto& instance : instances)
    {
        if (m_instances.size() <= instance.instance_id)
        {
            m_instances.resize(math::next_power_of_two(instance.instance_id + 1));
        }

        auto& instance_data = m_instances[instance.instance_id];

        render_batch_flag batch_type = RENDER_BATCH_NONE;
        rhi_buffer* index_buffer = nullptr;

        if (geometry_manager->is_clustered(instance.geometry_id))
        {
            batch_type = RENDER_BATCH_CLUSTER;
        }
        else
        {
            index_buffer = geometry_manager->get_index_buffer(instance.geometry_id);
        }

        render_id pipeline_batch_id = acquire_pipeline_batch({
            .shader_id = material_manager->get_material_shader_id(instance.material_id),
            .render_state_id = material_manager->get_material_render_state_id(instance.material_id),
            .surface = material_manager->get_material_surface(instance.material_id),
            .flags = batch_type,
        });

        render_id geometry_batch_id = acquire_geometry_batch(
            {
                .index_buffer = index_buffer,
                .pipeline_batch_id = pipeline_batch_id,
            },
            batch_type == RENDER_BATCH_CLUSTER ? m_cluster_batches : m_mesh_batches);

        instance_data.geometry_batch_id = geometry_batch_id;

        batch_index.push_back(instance_data.geometry_batch_id);

        m_dirty |=
            batch_type == RENDER_BATCH_CLUSTER ? DIRTY_FLAG_CLUSTER_BATCH : DIRTY_FLAG_MESH_BATCH;
    }

    return batch_index;
}

void primary_batcher::remove_instances(std::span<const render_id> instances)
{
    for (auto instance : instances)
    {
        if (m_instances.size() <= instance)
        {
            continue;
        }

        const auto& instance_data = m_instances[instance];

        if (instance_data)
        {
            if (m_pipeline_batches[instance_data.pipeline_batch_id].flags & RENDER_BATCH_CLUSTER)
            {
                release_geometry_batch(instance_data.geometry_batch_id, m_cluster_batches);
                m_dirty |= DIRTY_FLAG_CLUSTER_BATCH;
            }
            else
            {
                release_geometry_batch(instance_data.geometry_batch_id, m_mesh_batches);
                m_dirty |= DIRTY_FLAG_MESH_BATCH;
            }
        }
    }
}

void primary_batcher::update(gpu_buffer_uploader& uploader)
{
    if (m_dirty & DIRTY_FLAG_MESH_BATCH)
    {
        m_mesh_batches.update_offsets();

        rhi_buffer_region region = {
            .size = m_mesh_batches.offsets.size() * sizeof(std::uint32_t),
        };

        std::uint32_t buffer_size =
            math::next_power_of_two(static_cast<std::uint32_t>(region.size));

        if (m_mesh_batches.offset_buffer == nullptr ||
            m_mesh_batches.offset_buffer->get_size() < buffer_size)
        {
            m_mesh_batches.offset_buffer = render_device::instance().create_buffer({
                .size = buffer_size,
                .flags = RHI_BUFFER_STORAGE | RHI_BUFFER_TRANSFER_DST,
            });
        }

        uploader.upload(
            m_mesh_batches.offset_buffer.get(),
            m_mesh_batches.offsets.data(),
            region.size,
            region,
            RHI_PIPELINE_STAGE_COMPUTE,
            RHI_ACCESS_SHADER_READ);
    }

    if (m_dirty & DIRTY_FLAG_CLUSTER_BATCH)
    {
        m_cluster_batches.update_offsets();

        rhi_buffer_region region = {
            .size = m_cluster_batches.offsets.size() * sizeof(std::uint32_t),
        };

        std::uint32_t buffer_size =
            math::next_power_of_two(static_cast<std::uint32_t>(region.size));

        if (m_cluster_batches.offset_buffer == nullptr ||
            m_cluster_batches.offset_buffer->get_size() < buffer_size)
        {
            m_cluster_batches.offset_buffer = render_device::instance().create_buffer({
                .size = buffer_size,
                .flags = RHI_BUFFER_STORAGE | RHI_BUFFER_TRANSFER_DST,
            });
        }

        uploader.upload(
            m_cluster_batches.offset_buffer.get(),
            m_cluster_batches.offsets.data(),
            region.size,
            region,
            RHI_PIPELINE_STAGE_COMPUTE,
            RHI_ACCESS_SHADER_READ);
    }

    m_dirty = false;
}

render_id primary_batcher::acquire_geometry_batch(
    const geometry_batch_key& key,
    geometry_batch_domain& domain)
{
    auto [geometry_batch_id, instance_count] = domain.acquire_geometry_batch(key);

    if (instance_count == 1)
    {
        auto& pipeline_batch = m_pipeline_batches[key.pipeline_batch_id];
        pipeline_batch.geometry_batches.push_back(geometry_batch_id);
    }

    return geometry_batch_id;
}

void primary_batcher::release_geometry_batch(
    render_id geometry_batch_id,
    geometry_batch_domain& domain)
{
    if (domain.release_geometry_batch(geometry_batch_id) != 0)
    {
        return;
    }

    render_id pipeline_batch_id = domain.batches[geometry_batch_id].pipeline_batch_id;

    auto& pipeline_batch = m_pipeline_batches[pipeline_batch_id];

    auto iter = std::ranges::find(pipeline_batch.geometry_batches, geometry_batch_id);
    *iter = pipeline_batch.geometry_batches.back();
    pipeline_batch.geometry_batches.pop_back();

    if (pipeline_batch.is_empty())
    {
        release_pipeline_batch(pipeline_batch_id);
    }

    domain.free_batches.push_back(geometry_batch_id);
}

render_id primary_batcher::acquire_pipeline_batch(const pipeline_batch_key& key)
{
    auto iter = m_pipeline_batch_map.find(key);
    if (iter != m_pipeline_batch_map.end())
    {
        return iter->second;
    }

    render_id batch_id = INVALID_RENDER_ID;

    if (!m_free_pipeline_batches.empty())
    {
        batch_id = m_free_pipeline_batches.back();
        m_free_pipeline_batches.pop_back();

        m_pipeline_batches[batch_id] = {};
    }
    else
    {
        batch_id = static_cast<render_id>(m_pipeline_batches.size());
        m_pipeline_batches.emplace_back();
    }

    m_pipeline_batches[batch_id].shader_id = key.shader_id;
    m_pipeline_batches[batch_id].render_state_id = key.render_state_id;
    m_pipeline_batches[batch_id].resolve_id =
        render_device::instance().get_material_manager()->get_resolve_id(key.shader_id);
    m_pipeline_batches[batch_id].surface = key.surface;
    m_pipeline_batches[batch_id].flags = key.flags;

    m_pipeline_batch_map.emplace(key, batch_id);

    if (m_surfaces.size() <= key.surface)
    {
        m_surfaces.resize(math::next_power_of_two(key.surface + 1));
    }
    ++m_surfaces[key.surface];

    return batch_id;
}

void primary_batcher::release_pipeline_batch(render_id pipeline_batch_id)
{
    const auto& pipeline_batch = m_pipeline_batches[pipeline_batch_id];

    --m_surfaces[pipeline_batch.surface];

    m_free_pipeline_batches.push_back(pipeline_batch_id);
}
} // namespace violet