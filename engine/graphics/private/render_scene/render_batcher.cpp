#include "graphics/render_scene/render_batcher.hpp"
#include "gpu_buffer_uploader.hpp"
#include "graphics/geometry_manager.hpp"
#include "graphics/material_manager.hpp"
#include <bitset>

namespace violet
{
std::vector<std::uint32_t> render_batcher::add_instances(std::span<const instance_info> instances)
{
    std::vector<std::uint32_t> batch_index;
    batch_index.reserve(instances.size());

    for (const auto& instance : instances)
    {
        if (m_instances.size() <= instance.instance_id)
        {
            m_instances.resize(math::next_power_of_two(instance.instance_id + 1));
        }

        render_id pipeline_batch_id = acquire_pipeline_batch(instance);
        render_id geometry_batch_id = acquire_geometry_batch(instance, pipeline_batch_id);

        auto& instance_data = m_instances[instance.instance_id];
        instance_data.pipeline_batch_id = pipeline_batch_id;
        instance_data.geometry_batch_id = geometry_batch_id;

        auto& geometry_batch = m_geometry_batches[geometry_batch_id];
        ++geometry_batch.instance_count;

        if (geometry_batch.is_clustered())
        {
            ++m_cluster_instance_count;
        }
        else
        {
            ++m_mesh_instance_count;
        }

        batch_index.push_back(geometry_batch_id);

        m_dirty_flags |= DIRTY_FLAG_GEOMETRY_BATCH;
    }

    return batch_index;
}

void render_batcher::remove_instances(std::span<const render_id> instances)
{
    for (auto instance : instances)
    {
        if (m_instances.size() <= instance)
        {
            continue;
        }

        auto& instance_data = m_instances[instance];
        if (!instance_data)
        {
            continue;
        }

        auto& geometry_batch = m_geometry_batches[instance_data.geometry_batch_id];
        if (geometry_batch.is_clustered())
        {
            --m_cluster_instance_count;
        }
        else
        {
            --m_mesh_instance_count;
        }

        if (--geometry_batch.instance_count == 0)
        {
            on_geometry_batch_released(instance_data.geometry_batch_id);
            m_geometry_batches.release(geometry_batch.key);
        }

        instance_data = {};

        m_dirty_flags |= DIRTY_FLAG_GEOMETRY_BATCH;
    }
}

void render_batcher::update(gpu_buffer_uploader& uploader)
{
    if (m_dirty_flags & DIRTY_FLAG_PIPELINE_BATCH)
    {
        on_pipeline_batches_updated();
    }

    if (m_dirty_flags & DIRTY_FLAG_GEOMETRY_BATCH)
    {
        m_batch_instance_offsets.clear();

        std::uint32_t mesh_instance_count = 0;
        std::uint32_t cluster_instance_count = 0;
        for (const auto& geometry_batch : m_geometry_batches.get_batches())
        {
            if (geometry_batch.is_clustered())
            {
                m_batch_instance_offsets.push_back(cluster_instance_count);
                cluster_instance_count += geometry_batch.instance_count;
            }
            else
            {
                m_batch_instance_offsets.push_back(mesh_instance_count);
                mesh_instance_count += geometry_batch.instance_count;
            }
        }

        rhi_buffer_region region = {
            .size = m_batch_instance_offsets.size() * sizeof(std::uint32_t),
        };

        std::uint32_t buffer_size =
            math::next_power_of_two(static_cast<std::uint32_t>(region.size));

        if (m_batch_instance_offset_buffer == nullptr ||
            m_batch_instance_offset_buffer->get_size() < buffer_size)
        {
            m_batch_instance_offset_buffer = render_device::instance().create_buffer({
                .size = buffer_size,
                .flags = RHI_BUFFER_STORAGE | RHI_BUFFER_TRANSFER_DST,
            });
        }

        uploader.upload(
            m_batch_instance_offset_buffer.get(),
            m_batch_instance_offsets.data(),
            region.size,
            region,
            RHI_PIPELINE_STAGE_COMPUTE,
            RHI_ACCESS_SHADER_READ);
    }

    m_dirty_flags = DIRTY_FLAG_NONE;
}

render_id render_batcher::acquire_geometry_batch(
    const instance_info& instance,
    render_id pipeline_batch_id)
{
    auto* geometry_manager = render_device::instance().get_geometry_manager();
    const auto* geometry = geometry_manager->get_geometry(instance.geometry_id);

    rhi_buffer* index_buffer = nullptr;
    if (!geometry->is_clustered())
    {
        index_buffer = geometry_manager->get_index_buffer(instance.geometry_id);
    }

    render_id geometry_batch_id = m_geometry_batches.acquire(
        geometry_batch_key{
            .index_buffer = index_buffer,
            .pipeline_batch_id = pipeline_batch_id,
        });

    if (m_geometry_batches[geometry_batch_id].instance_count == 0)
    {
        on_geometry_batch_acquired(geometry_batch_id);
    }

    return geometry_batch_id;
}

primary_batcher::primary_batcher() {}

void primary_batcher::on_pipeline_batch_acquired(render_id pipeline_batch_id)
{
    const auto& pipeline_batch = get_pipeline_batch(pipeline_batch_id);

    if (m_surfaces.size() <= pipeline_batch.key.surface)
    {
        m_surfaces.resize(math::next_power_of_two(pipeline_batch.key.surface + 1));
    }

    ++m_surfaces[pipeline_batch.key.surface];
}

void primary_batcher::on_pipeline_batch_released(render_id pipeline_batch_id)
{
    const auto& pipeline_batch = get_pipeline_batch(pipeline_batch_id);
    --m_surfaces[pipeline_batch.key.surface];
}

void primary_batcher::on_pipeline_batches_updated()
{
    auto* material_manager = render_device::instance().get_material_manager();

    std::bitset<256> resolve_bits;
    m_resolve_ids.clear();
    m_resolve_ids.reserve(get_pipeline_batches().size());

    for (const auto& pipeline_batch : get_pipeline_batches())
    {
        if (pipeline_batch.key.surface == SURFACE_TYPE_OPAQUE &&
            !pipeline_batch.geometry_batches.empty())
        {
            render_id resolve_id = material_manager->get_resolve_id(pipeline_batch.key.shader_id);

            if (resolve_id != INVALID_RENDER_ID && !resolve_bits.test(resolve_id))
            {
                resolve_bits.set(resolve_id);
                m_resolve_ids.push_back(resolve_id);
            }
        }
    }
}

primary_batch_key primary_batcher::get_pipeline_batch_key(const instance_info& instance) const
{
    auto* geometry_manager = render_device::instance().get_geometry_manager();
    auto* material_manager = render_device::instance().get_material_manager();

    const auto* geometry = geometry_manager->get_geometry(instance.geometry_id);
    const auto* material = material_manager->get_material(instance.material_id);

    return {
        .shader_id = material_manager->get_material_shader_id(instance.material_id),
        .render_state_id = material_manager->get_material_render_state_id(instance.material_id),
        .surface = material->get_surface(),
        .domain =
            geometry->is_clustered() ? GEOMETRY_BATCH_DOMAIN_CLUSTER : GEOMETRY_BATCH_DOMAIN_MESH,
    };
}

shadow_batch_key shadow_batcher::get_pipeline_batch_key(const instance_info& instance) const
{
    auto* geometry_manager = render_device::instance().get_geometry_manager();
    auto* material_manager = render_device::instance().get_material_manager();

    const auto* geometry = geometry_manager->get_geometry(instance.geometry_id);
    const auto* material = material_manager->get_material(instance.material_id);

    return {
        .cull_mode = material->get_shadow_cull_mode(),
        .opacity_cutoff = material->get_opacity_cutoff(),
        .surface = material->get_surface(),
        .domain =
            geometry->is_clustered() ? GEOMETRY_BATCH_DOMAIN_CLUSTER : GEOMETRY_BATCH_DOMAIN_MESH,
    };
}
} // namespace violet