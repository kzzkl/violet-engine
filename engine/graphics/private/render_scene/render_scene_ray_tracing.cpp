#include "graphics/render_scene/render_scene_ray_tracing.hpp"
#include "common/utility.hpp"
#include "graphics/extensions/ray_tracing_extension.hpp"
#include "graphics/material_manager.hpp"
#include "graphics/render_scene/render_scene_camera.hpp"

namespace violet
{
render_scene_ray_tracing::render_scene_ray_tracing()
    : m_instances(16, 1024 * 1024),
      m_sbt_allocator(16)
{
}

render_id render_scene_ray_tracing::add_mesh(render_id mesh_id)
{
    render_id id = m_meshes.add();

    m_meshes[id] = {
        .mesh_id = mesh_id,
        .valid = true,
    };

    return id;
}

void render_scene_ray_tracing::set_mesh(
    render_id rt_mesh_id,
    geometry* geometry,
    std::span<material* const> materials)
{
    assert(geometry->get_section_count() == materials.size());

    const auto* material_manager = render_device::instance().get_material_manager();

    auto& mesh = m_meshes[rt_mesh_id];

    if (mesh.sbt_record != 0xFFFFFFFF)
    {
        sbt_record_key sbt_record_key;
        sbt_record_key.reserve(mesh.instance_count);

        for (std::uint32_t i = 0; i < mesh.instance_count; ++i)
        {
            auto material_id = m_instances[mesh.instance_offset + i].material_id;
            sbt_record_key.push_back(material_manager->get_material_shader_id(material_id));
        }

        release_sbt_record(sbt_record_key);
    }

    mesh.geometry = geometry;

    if (mesh.instance_count != materials.size())
    {
        if (mesh.instance_count != 0)
        {
            m_instances.remove(mesh.instance_offset);
        }

        mesh.instance_offset = m_instances.add(static_cast<std::uint32_t>(materials.size()));
        mesh.instance_count = static_cast<std::uint32_t>(materials.size());
    }

    sbt_record_key sbt_record_key;
    sbt_record_key.reserve(materials.size());

    mesh.force_opaque = true;

    for (std::uint32_t i = 0; i < materials.size(); ++i)
    {
        m_instances[mesh.instance_offset + i] = {
            .mesh_id = mesh.mesh_id,
            .section_id = geometry->get_section_id(i),
            .material_id = materials[i]->get_material_id(),
        };
        m_instances.mark_dirty(mesh.instance_offset + i);

        sbt_record_key.push_back(
            material_manager->get_material_shader_id(materials[i]->get_material_id()));

        mesh.force_opaque &= !materials[i]->get_opacity_cutoff();
    }

    mesh.sbt_record = acquire_sbt_record(sbt_record_key);

    m_meshes.mark_dirty(rt_mesh_id);
}

void render_scene_ray_tracing::remove_mesh(render_id rt_mesh_id)
{
    auto& mesh = m_meshes[rt_mesh_id];

    if (mesh.sbt_record != 0xFFFFFFFF)
    {
        const auto* material_manager = render_device::instance().get_material_manager();

        sbt_record_key sbt_record_key;
        sbt_record_key.reserve(mesh.instance_count);

        for (std::uint32_t i = 0; i < mesh.instance_count; ++i)
        {
            auto material_id = m_instances[mesh.instance_offset + i].material_id;
            sbt_record_key.push_back(material_manager->get_material_shader_id(material_id));
        }

        release_sbt_record(sbt_record_key);
    }

    if (mesh.instance_count != 0)
    {
        m_instances.remove(mesh.instance_offset);
    }

    mesh = {
        .valid = false,
    };

    m_meshes.remove(rt_mesh_id);
}

void render_scene_ray_tracing::upload(render_scene_context& context, gpu_buffer_uploader& uploader)
{
    auto& device = render_device::instance();

    m_meshes.upload(
        uploader,
        [&](const mesh_data& data, mesh_data::fields& fields)
        {
            std::uint32_t flags = 0;

            if (data.force_opaque)
            {
                flags |= 0x00000004; // VK_GEOMETRY_INSTANCE_FORCE_OPAQUE_BIT_KHR
            }

            fields.set<mesh_data::field>({
                .mesh_id = data.mesh_id,
                .instance_offset = data.instance_offset,
                .sbt_record_offset = data.sbt_record,
                .flags = flags,
                .blas_address = data.geometry->get_blas()->get_blas()->get_device_address(),
            });
        });

    const material_manager* material_manager = device.get_material_manager();

    m_instances.upload(
        uploader,
        [&](const instance_data& data, instance_data::fields& fields)
        {
            fields.set<instance_data::field>({
                .mesh_id = data.mesh_id,
                .section_id = data.section_id,
                .material_address =
                    material_manager->get_material_constant_address(data.material_id),
            });
        });

    auto& camera_module = context.get_module<render_scene_camera>();

    camera_module.each_removed_camera(
        [&](render_id camera_id)
        {
            m_cameras.erase(camera_id);
        });

    auto create_tlas = [&]()
    {
        return device.create_acceleration_structure({
            .type = RHI_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL,
            .flags = RHI_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE |
                     RHI_ACCELERATION_STRUCTURE_ALLOW_REBUILD,
            .geometry_type = RHI_GEOMETRY_TYPE_INSTANCES,
            .instances =
                {
                    .instance_count = m_tlas_high_water_mark,
                },
        });
    };

    if (m_tlas_high_water_mark < m_meshes.get_high_water_mark())
    {
        m_tlas_high_water_mark = math::next_power_of_two(m_meshes.get_high_water_mark());

        for (auto& camera : m_cameras)
        {
            camera.second.tlas = create_tlas();
            camera.second.tlas_parameter->set_acceleration_structure(1, camera.second.tlas.get());
        }
    }

    camera_module.each_added_camera(
        [&](render_id camera_id)
        {
            auto tlas = create_tlas();
            auto parameter = device.create_parameter(shader::scene_tlas);
            parameter->set_acceleration_structure(1, tlas.get());

            m_cameras.emplace(
                camera_id,
                camera{
                    .tlas = std::move(tlas),
                    .tlas_parameter = std::move(parameter),
                });
        });

    for (const auto& camera : m_cameras)
    {
        camera.second.tlas_parameter->set_srv(0, m_instances.get_buffer()->get_srv());
    }
}

const render_scene_ray_tracing::sbt_cache& render_scene_ray_tracing::get_sbt_cache(
    rhi_ray_tracing_pipeline* pipeline,
    bool unified_hit_shader) const
{
    auto iter = m_sbt_cache.find(pipeline);
    if (iter != m_sbt_cache.end())
    {
        return *iter->second;
    }

    std::uint32_t hit_handle_count = 1;
    if (!unified_hit_shader)
    {
        for (const auto& [shaders, record] : m_sbt_records)
        {
            if (record.reference_count != 0)
            {
                hit_handle_count = std::max(
                    hit_handle_count,
                    record.offset + static_cast<std::uint32_t>(shaders.size()));
            }
        }
    }

    auto& device = render_device::instance();
    const auto& extension = device.get_extension<ray_tracing_extension>();

    auto cache = std::make_unique<sbt_cache>();

    std::uint32_t handle_size = extension.get_shader_group_handle_size();
    std::uint32_t handle_alignment = extension.get_shader_group_handle_alignment();
    std::uint32_t base_alignment = extension.get_shader_group_base_alignment();
    std::uint32_t group_count = pipeline->get_group_count();

    std::uint32_t data_size = handle_size * group_count;
    std::vector<std::byte> group_handles(data_size);

    pipeline->get_group_handles(group_handles.data(), group_handles.size());

    std::uint32_t raygen_size = align_up(handle_size, handle_alignment);
    std::uint32_t miss_size = align_up(handle_size, handle_alignment);
    std::uint32_t hit_stride = align_up(handle_size, handle_alignment);
    std::uint32_t hit_size = hit_stride * hit_handle_count;
    std::uint32_t callable_size = 0;

    std::uint32_t raygen_offset = 0;
    std::uint32_t miss_offset = align_up(raygen_size, base_alignment);
    std::uint32_t hit_offset = align_up(miss_offset + miss_size, base_alignment);
    std::uint32_t callable_offset = align_up(hit_offset + hit_size, base_alignment);

    cache->buffer = device.create_buffer(
        "Ray Tracing SBT",
        {
            .size = callable_offset + callable_size,
            .flags = RHI_BUFFER_SHADER_BINDING_TABLE | RHI_BUFFER_HOST_VISIBLE |
                     RHI_BUFFER_DEVICE_ADDRESS,
        });

    auto* data = static_cast<std::byte*>(cache->buffer->get_buffer_pointer());

    std::memcpy(
        data + raygen_offset,
        group_handles.data() + (static_cast<size_t>(0 * handle_size)),
        handle_size);
    cache->raygen_region.device_address = cache->buffer->get_device_address() + raygen_offset;
    cache->raygen_region.stride = raygen_size;
    cache->raygen_region.size = raygen_size;

    std::memcpy(
        data + miss_offset,
        group_handles.data() + (static_cast<size_t>(1 * handle_size)),
        handle_size);
    cache->miss_region.device_address = cache->buffer->get_device_address() + miss_offset;
    cache->miss_region.stride = miss_size;
    cache->miss_region.size = miss_size;

    if (unified_hit_shader)
    {
        std::memcpy(
            data + hit_offset,
            group_handles.data() + (static_cast<size_t>(2 * handle_size)),
            handle_size);
    }
    else
    {
        std::vector<std::byte> hit_handles(hit_size);

        auto* material_manager = device.get_material_manager();

        for (const auto& [shaders, record] : m_sbt_records)
        {
            if (record.reference_count == 0)
            {
                continue;
            }

            for (std::uint32_t i = 0; i < shaders.size(); ++i)
            {
                std::uint32_t group_index =
                    material_manager->get_ray_tracing_group_index(shaders[i]);

                assert(group_index < group_count);
                if (group_index >= group_count)
                {
                    continue;
                }

                std::memcpy(
                    hit_handles.data() + (static_cast<std::size_t>(record.offset + i) * hit_stride),
                    group_handles.data() + static_cast<size_t>(group_index * handle_size),
                    handle_size);
            }
        }

        std::memcpy(data + hit_offset, hit_handles.data(), hit_handles.size());
    }

    cache->hit_region.device_address = cache->buffer->get_device_address() + hit_offset;
    cache->hit_region.stride = hit_stride;
    cache->hit_region.size = hit_size;

    cache->callable_region.device_address = 0;
    cache->callable_region.stride = 0;
    cache->callable_region.size = 0;

    auto* cache_ptr = cache.get();

    m_sbt_cache.emplace(pipeline, std::move(cache));

    return *cache_ptr;
}

std::uint32_t render_scene_ray_tracing::acquire_sbt_record(const sbt_record_key& key)
{
    auto iter = m_sbt_records.find(key);
    if (iter != m_sbt_records.end())
    {
        ++iter->second.reference_count;
        return iter->second.offset;
    }

    sbt_record sbt_record = {
        .offset = m_sbt_allocator.allocate(static_cast<std::uint32_t>(key.size())),
        .reference_count = 1,
    };

    m_sbt_records.emplace(key, sbt_record);

    m_sbt_cache.clear();

    return sbt_record.offset;
}

void render_scene_ray_tracing::release_sbt_record(const sbt_record_key& key)
{
    auto iter = m_sbt_records.find(key);
    if (iter != m_sbt_records.end())
    {
        --iter->second.reference_count;
        if (iter->second.reference_count == 0)
        {
            m_sbt_allocator.free(iter->second.offset);
            m_sbt_records.erase(iter);

            m_sbt_cache.clear();
        }
    }
}
} // namespace violet
