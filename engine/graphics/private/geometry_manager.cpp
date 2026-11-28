#include "graphics/geometry_manager.hpp"
#include "gpu_buffer_uploader.hpp"
#include "graphics/extensions/ray_tracing_extension.hpp"
#include <queue>

namespace violet
{
geometry_manager::geometry_manager()
    : m_clusters(16 * 1024 * 1024),
      m_cluster_nodes(2 * 1024 * 1024)
{
    auto& device = render_device::instance();

    rhi_buffer_flags flags = 0;
    flags |= device.has_extension<ray_tracing_extension>() ?
                 RHI_BUFFER_DEVICE_ADDRESS | RHI_BUFFER_ACCELERATION_STRUCTURE_BUILD_INPUT :
                 0;

    m_buffer_flags[GEOMETRY_BUFFER_MESH_VERTEX] =
        flags | RHI_BUFFER_STORAGE | RHI_BUFFER_TRANSFER_DST;
    m_buffer_flags[GEOMETRY_BUFFER_MESH_INDEX] =
        flags | RHI_BUFFER_INDEX | RHI_BUFFER_STORAGE | RHI_BUFFER_TRANSFER_DST;
    m_buffer_flags[GEOMETRY_BUFFER_CLUSTER_STREAM] = RHI_BUFFER_STORAGE | RHI_BUFFER_TRANSFER_DST;

    m_mesh_vertex_pool = std::make_unique<geometry_arena_pool<slab_allocator>>(
        128 * 1024 * 1024,
        16,
        64,
        m_buffer_flags[GEOMETRY_BUFFER_MESH_VERTEX]);
    m_mesh_index_pool = std::make_unique<geometry_arena_pool<slab_allocator>>(
        32 * 1024 * 1024,
        4,
        64,
        m_buffer_flags[GEOMETRY_BUFFER_MESH_INDEX]);
    m_cluster_stream = std::make_unique<geometry_arena_pool<page_allocator>>(
        1024 * 1024 * 1024,
        16,
        1,
        m_buffer_flags[GEOMETRY_BUFFER_CLUSTER_STREAM]);
}

geometry_manager::~geometry_manager() {}

geometry_id geometry_manager::add_geometry(geometry* geometry)
{
    std::scoped_lock lock(m_mutex);

    geometry_id id;

    if (m_free_geometry_ids.empty())
    {
        id = geometry_id(static_cast<std::uint32_t>(m_geometries.size()));
        m_geometries.emplace_back();
    }
    else
    {
        id = m_free_geometry_ids.back();
        m_free_geometry_ids.pop_back();
    }

    m_geometries[id.get_index()] = {
        .geometry = geometry,
    };

    return id;
}

void geometry_manager::remove_geometry(geometry_id geometry_id)
{
    std::scoped_lock lock(m_mutex);

    for (std::uint32_t i = 0; i < GEOMETRY_BUFFER_COUNT; ++i)
    {
        remove_buffer(geometry_id, static_cast<geometry_buffer_type>(i));
    }

    m_geometries[geometry_id.get_index()] = {};

    m_free_geometry_ids.emplace_back(geometry_id.recycle());
}

bool geometry_manager::is_clustered(geometry_id geometry_id) const noexcept
{
    return m_geometries[geometry_id.get_index()].geometry->is_clustered();
}

submesh_id geometry_manager::add_submesh(geometry_id geometry_id, std::uint32_t submesh_index)
{
    submesh_id submesh_id = m_submeshes.add();

    auto& submesh_data = m_submeshes[submesh_id];
    submesh_data.submesh_id = submesh_id;
    submesh_data.geometry_id = geometry_id;
    submesh_data.submesh_index = submesh_index;

    auto* geometry = m_geometries[geometry_id.get_index()].geometry;

    if (geometry->is_clustered())
    {
        const auto& submesh = geometry->get_submesh(submesh_index);
        add_clusters(submesh_data, submesh.clusters, submesh.cluster_nodes);
    }

    return submesh_id;
}

void geometry_manager::remove_submesh(submesh_id submesh_id)
{
    std::scoped_lock lock(m_mutex);

    auto& submesh = m_submeshes[submesh_id];

    if (submesh.cluster_id != INVALID_RENDER_ID)
    {
        m_clusters.remove(submesh.cluster_id);
        submesh.cluster_id = INVALID_RENDER_ID;
    }

    if (submesh.cluster_node_id != INVALID_RENDER_ID)
    {
        m_cluster_nodes.remove(submesh.cluster_node_id);
        submesh.cluster_node_id = INVALID_RENDER_ID;
    }

    m_submeshes.remove(submesh_id);
}

void geometry_manager::add_attribute(
    geometry_id geometry_id,
    geometry_buffer_type type,
    std::uint32_t size)
{
    remove_buffer(geometry_id, type);

    auto& geometry = m_geometries[geometry_id.get_index()];

    std::optional<geometry_arena_allocation> allocation;

    switch (type)
    {
    case GEOMETRY_BUFFER_MESH_VERTEX:
        allocation = m_mesh_vertex_pool->allocate(size);
        break;
    case GEOMETRY_BUFFER_MESH_INDEX:
        allocation = m_mesh_index_pool->allocate(size);
        break;
    case GEOMETRY_BUFFER_CLUSTER_STREAM:
        allocation = m_cluster_stream->allocate(size);
        break;
    default:
        break;
    }

    if (allocation)
    {
        geometry.arenas[type] = *allocation;
    }
    else
    {
        geometry.buffers[type] = render_device::instance().create_buffer({
            .size = size,
            .flags = m_buffer_flags[type],
        });
    }
}

void geometry_manager::set_attribute(
    geometry_id geometry_id,
    geometry_buffer_type type,
    const void* data,
    std::uint32_t size,
    std::uint32_t offset)
{
    m_attribute_upload_requests.push_back(
        attribute_upload_request{
            .geometry_id = geometry_id,
            .type = type,
            .data = data,
            .size = size,
            .offset = offset,
        });
}

rhi_buffer* geometry_manager::get_vertex_buffer(geometry_id geometry_id) const
{
    const auto& geometry = m_geometries[geometry_id.get_index()];

    assert(!geometry.geometry->is_clustered());

    if (geometry.buffers[GEOMETRY_BUFFER_MESH_VERTEX] != nullptr)
    {
        return geometry.buffers[GEOMETRY_BUFFER_MESH_VERTEX].get();
    }

    std::uint32_t arena = geometry.arenas[GEOMETRY_BUFFER_MESH_VERTEX].get_arena();

    return m_mesh_vertex_pool->get_arena_buffer(arena);
}

rhi_buffer* geometry_manager::get_index_buffer(geometry_id geometry_id) const
{
    const auto& geometry = m_geometries[geometry_id.get_index()];

    assert(!geometry.geometry->is_clustered());

    if (geometry.buffers[GEOMETRY_BUFFER_MESH_INDEX] != nullptr)
    {
        return geometry.buffers[GEOMETRY_BUFFER_MESH_INDEX].get();
    }

    std::uint32_t arena = geometry.arenas[GEOMETRY_BUFFER_MESH_INDEX].get_arena();

    return m_mesh_index_pool->get_arena_buffer(arena);
}

std::uint32_t geometry_manager::get_vertex_buffer_offset(geometry_id geometry_id) const
{
    const auto& geometry = m_geometries[geometry_id.get_index()];

    assert(!geometry.geometry->is_clustered());

    if (geometry.buffers[GEOMETRY_BUFFER_MESH_VERTEX] != nullptr)
    {
        return 0;
    }

    return geometry.arenas[GEOMETRY_BUFFER_MESH_VERTEX].offset;
}

std::uint32_t geometry_manager::get_index_buffer_offset(geometry_id geometry_id) const
{
    const auto& geometry = m_geometries[geometry_id.get_index()];

    assert(!geometry.geometry->is_clustered());

    if (geometry.buffers[GEOMETRY_BUFFER_MESH_INDEX] != nullptr)
    {
        return 0;
    }

    return geometry.arenas[GEOMETRY_BUFFER_MESH_INDEX].offset;
}

rhi_buffer* geometry_manager::get_cluster_stream() const
{
    if (m_cluster_stream->is_empty())
    {
        return nullptr;
    }

    return m_cluster_stream->get_arena_buffer(0);
}

std::uint32_t geometry_manager::get_cluster_stream_offset(geometry_id geometry_id) const
{
    const auto& geometry = m_geometries[geometry_id.get_index()];

    assert(geometry.geometry->is_clustered());

    return geometry.arenas[GEOMETRY_BUFFER_CLUSTER_STREAM].offset;
}

void geometry_manager::upload(gpu_buffer_uploader* uploader)
{
    if (m_dirty_geometries.empty())
    {
        return;
    }

    for (geometry_id geometry_id : m_dirty_geometries)
    {
        geometry* geometry = m_geometries[geometry_id.get_index()].geometry;
        if (geometry != nullptr)
        {
            geometry->update();
        }
    }
    m_dirty_geometries.clear();

    for (const auto& upload_request : m_attribute_upload_requests)
    {
        rhi_buffer* buffer = nullptr;
        std::size_t buffer_offset = 0;

        switch (upload_request.type)
        {
        case GEOMETRY_BUFFER_MESH_VERTEX:
            buffer = get_vertex_buffer(upload_request.geometry_id);
            buffer_offset = get_vertex_buffer_offset(upload_request.geometry_id);
            break;
        case GEOMETRY_BUFFER_MESH_INDEX:
            buffer = get_index_buffer(upload_request.geometry_id);
            buffer_offset = get_index_buffer_offset(upload_request.geometry_id);
            break;
        case GEOMETRY_BUFFER_CLUSTER_STREAM:
            buffer = get_cluster_stream();
            buffer_offset = get_cluster_stream_offset(upload_request.geometry_id);
            break;
        default:
            break;
        }

        uploader->upload(
            buffer,
            upload_request.data,
            upload_request.size,
            {
                .offset = upload_request.offset + buffer_offset,
                .size = upload_request.size,
            },
            RHI_PIPELINE_STAGE_VERTEX | RHI_PIPELINE_STAGE_COMPUTE,
            RHI_ACCESS_SHADER_READ);
    }
    m_attribute_upload_requests.clear();

    auto get_vertex_attribute_offset = [&](const geometry* geometry,
                                           std::uint32_t submesh_index,
                                           geometry_attribute_type type) -> std::uint32_t
    {
        std::uint32_t vertex_offset = get_vertex_buffer_offset(geometry->get_geometry_id());
        std::uint32_t attribute_offset = geometry->get_attribute_buffer_offset(type, submesh_index);
        return vertex_offset + attribute_offset;
    };

    m_submeshes.update(
        [&](const gpu_geometry& gpu_geometry) -> shader::geometry_data
        {
            const auto* geometry = m_geometries[gpu_geometry.geometry_id.get_index()].geometry;
            const auto& submesh = geometry->get_submesh(gpu_geometry.submesh_index);

            shader::geometry_data data = {
                .bounding_box_min = submesh.bounding_box.min,
                .bounding_box_max = submesh.bounding_box.max,
                .bounding_sphere = submesh.bounding_sphere,
            };

            if (geometry->is_clustered())
            {
                data.cluster_root = gpu_geometry.cluster_node_id;
            }
            else
            {
                std::uint32_t index_offset = get_index_buffer_offset(gpu_geometry.geometry_id);

                index_offset += geometry->get_attribute_buffer_offset(
                    GEOMETRY_ATTRIBUTE_INDEX,
                    gpu_geometry.submesh_index);
                index_offset /= sizeof(std::uint32_t);

                data.index_offset = index_offset;
                data.index_count = submesh.index_count;

                data.vertex_buffer =
                    get_vertex_buffer(geometry->get_geometry_id())->get_srv()->get_bindless();
                data.source_buffer =
                    geometry->get_attribute_source() == nullptr ?
                        0 :
                        get_vertex_buffer(geometry->get_attribute_source()->get_geometry_id())
                            ->get_srv()
                            ->get_bindless();
                data.index_buffer =
                    get_index_buffer(geometry->get_geometry_id())->get_srv()->get_bindless();

                for (std::uint32_t i = 0; i < data.attributes.size(); ++i)
                {
                    geometry_attribute_type type = static_cast<geometry_attribute_type>(i);

                    if (geometry->has_attribute(type))
                    {
                        std::uint32_t attribute_offset = 0;
                        std::uint32_t shared = 0;

                        if (geometry->is_attribute_shared(type))
                        {
                            attribute_offset = get_vertex_attribute_offset(
                                geometry->get_attribute_source(),
                                gpu_geometry.submesh_index,
                                type);

                            shared = 1;
                        }
                        else
                        {
                            attribute_offset = get_vertex_attribute_offset(
                                geometry,
                                gpu_geometry.submesh_index,
                                type);
                        }

                        data.attributes[i] = (attribute_offset << 1) | shared;
                    }
                    else
                    {
                        data.attributes[i] = 0xFFFFFFFF;
                    }
                }

                data.cluster_root = 0xFFFFFFFF;
            }

            return data;
        },
        [&](rhi_buffer* buffer, const void* data, std::size_t size, std::size_t offset)
        {
            rhi_buffer_region region = {
                .offset = offset,
                .size = size,
            };

            uploader->upload(
                buffer,
                data,
                size,
                region,
                RHI_PIPELINE_STAGE_VERTEX | RHI_PIPELINE_STAGE_COMPUTE,
                RHI_ACCESS_SHADER_READ);
        });

    m_clusters.update(
        [&](const gpu_cluster& cluster) -> gpu_cluster::gpu_type
        {
            return {
                .bounding_sphere = cluster.bounding_sphere,
                .lod_bounds = cluster.lod_bounds,
                .lod_error = cluster.lod_error,
                .cluster_node = cluster.cluster_node,
                .stream_offset = cluster.stream_offset,
            };
        },
        [&](rhi_buffer* buffer, const void* data, std::size_t size, std::size_t offset)
        {
            rhi_buffer_region region = {
                .offset = offset,
                .size = size,
            };

            uploader->upload(
                buffer,
                data,
                size,
                region,
                RHI_PIPELINE_STAGE_COMPUTE,
                RHI_ACCESS_SHADER_READ);
        });

    m_cluster_nodes.update(
        [&](const gpu_cluster_node& cluster_node) -> gpu_cluster_node::gpu_type
        {
            return {
                .bounding_sphere = cluster_node.bounding_sphere,
                .lod_bounds = cluster_node.lod_bounds,
                .min_lod_error = cluster_node.min_lod_error,
                .max_parent_lod_error = cluster_node.max_parent_lod_error,
                .is_leaf = cluster_node.is_leaf,
                .child_offset = cluster_node.child_offset,
                .child_count = cluster_node.child_count,
            };
        },
        [&](rhi_buffer* buffer, const void* data, std::size_t size, std::size_t offset)
        {
            rhi_buffer_region region = {
                .offset = offset,
                .size = size,
            };

            uploader->upload(
                buffer,
                data,
                size,
                region,
                RHI_PIPELINE_STAGE_COMPUTE,
                RHI_ACCESS_SHADER_READ);
        });

    m_cluster_node_depth = 0;
    m_cluster_nodes.each(
        [&](render_id id, const gpu_cluster_node& cluster_node)
        {
            m_cluster_node_depth = std::max(m_cluster_node_depth, cluster_node.depth);
        });
    ++m_cluster_node_depth;
}

void geometry_manager::mark_dirty(geometry_id geometry_id)
{
    std::scoped_lock lock(m_mutex);

    m_dirty_geometries.push_back(geometry_id);
}

void geometry_manager::add_clusters(
    gpu_geometry& submesh,
    std::span<const cluster> clusters,
    std::span<const cluster_node> cluster_nodes)
{
    assert(!clusters.empty() && !cluster_nodes.empty());

    std::uint32_t cluster_count = 0;
    std::uint32_t cluster_node_count = 1; // Root

    for (const auto& cluster_node : cluster_nodes)
    {
        if (cluster_node.is_leaf)
        {
            cluster_count += cluster_node.child_count;
        }
        else
        {
            cluster_node_count += cluster_node.child_count;
        }
    }

    std::scoped_lock lock(m_mutex);

    std::uint32_t cluster_offset = m_clusters.add(cluster_count);
    std::uint32_t cluster_node_offset = m_cluster_nodes.add(cluster_node_count);

    submesh.cluster_id = cluster_offset;
    submesh.cluster_node_id = cluster_node_offset;

    std::queue<std::pair<std::uint32_t, render_id>> queue;
    queue.emplace(0, cluster_node_offset);
    ++cluster_node_offset;

    std::uint32_t stream_offset_base =
        m_geometries[submesh.geometry_id.get_index()].arenas[GEOMETRY_BUFFER_CLUSTER_STREAM].offset;

    while (!queue.empty())
    {
        auto [index, id] = queue.front();
        queue.pop();

        const auto& cluster_node = cluster_nodes[index];
        assert(cluster_node.child_count != 0);

        m_cluster_nodes[id] = {
            .bounding_sphere = cluster_node.bounding_sphere,
            .lod_bounds = cluster_node.lod_bounds,
            .min_lod_error = cluster_node.min_lod_error,
            .max_parent_lod_error = cluster_node.max_parent_lod_error,
            .is_leaf = cluster_node.is_leaf,
            .depth = cluster_node.depth,
            .child_count = cluster_node.child_count,
        };

        if (cluster_node.is_leaf)
        {
            for (std::uint32_t i = 0; i < cluster_node.child_count; ++i)
            {
                const auto& cluster = clusters[cluster_node.child_offset + i];
                m_clusters[cluster_offset + i] = {
                    .bounding_sphere = cluster.bounding_sphere,
                    .lod_bounds = cluster.lod_bounds,
                    .lod_error = cluster.lod == 0 ? -1.0f : cluster.lod_error,
                    .cluster_node = id,
                    .stream_offset = stream_offset_base + cluster.data_offset,
                };
            }

            m_cluster_nodes[id].child_offset = cluster_offset;
            cluster_offset += cluster_node.child_count;
        }
        else if (cluster_node.child_count != 0)
        {
            for (std::uint32_t i = 0; i < cluster_node.child_count; ++i)
            {
                queue.emplace(cluster_node.child_offset + i, cluster_node_offset + i);
            }

            m_cluster_nodes[id].child_offset = cluster_node_offset;
            cluster_node_offset += cluster_node.child_count;
        }
    }
}

void geometry_manager::remove_buffer(geometry_id geometry_id, geometry_buffer_type type)
{
    auto& geometry = m_geometries[geometry_id.get_index()];
    auto& arena = geometry.arenas[type];

    if (arena)
    {
        switch (type)
        {
        case GEOMETRY_BUFFER_MESH_VERTEX:
            m_mesh_vertex_pool->free(arena);
            break;
        case GEOMETRY_BUFFER_MESH_INDEX:
            m_mesh_index_pool->free(arena);
            break;
        case GEOMETRY_BUFFER_CLUSTER_STREAM:
            m_cluster_stream->free(arena);
            break;
        default:
            break;
        }
    }

    arena.reset();

    geometry.buffers[type] = nullptr;
}
} // namespace violet