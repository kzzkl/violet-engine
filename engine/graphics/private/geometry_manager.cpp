#include "graphics/geometry_manager.hpp"
#include "graphics/extensions/ray_tracing_extension.hpp"

namespace violet
{
geometry_manager::geometry_manager()
    : m_clusters(64, 16 * 1024 * 1024),
      m_cluster_nodes(64, 2 * 1024 * 1024)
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
        "Mesh Vertex",
        128 * 1024 * 1024,
        16,
        64,
        m_buffer_flags[GEOMETRY_BUFFER_MESH_VERTEX]);

    m_mesh_index_pool = std::make_unique<geometry_arena_pool<slab_allocator>>(
        "Mesh Index",
        32 * 1024 * 1024,
        4,
        64,
        m_buffer_flags[GEOMETRY_BUFFER_MESH_INDEX]);

    m_cluster_stream = std::make_unique<geometry_arena_pool<page_allocator>>(
        "Cluster Stream",
        1024 * 1024 * 1024,
        16,
        1,
        m_buffer_flags[GEOMETRY_BUFFER_CLUSTER_STREAM]);

    m_upload_stages = RHI_PIPELINE_STAGE_COMPUTE | RHI_PIPELINE_STAGE_VERTEX;

    if (device.has_extension<ray_tracing_extension>())
    {
        m_upload_stages |= RHI_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD;
    }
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

section_id geometry_manager::add_section(geometry_id geometry_id, std::uint32_t section_index)
{
    section_id section_id = m_sections.add();

    auto& section_data = m_sections[section_id];
    section_data.section_id = section_id;
    section_data.geometry_id = geometry_id;
    section_data.section_index = section_index;

    auto* geometry = m_geometries[geometry_id.get_index()].geometry;

    if (geometry->is_clustered())
    {
        const auto& section = geometry->get_section(section_index);
        add_clusters(section_data, section.clusters, section.cluster_nodes);
    }

    return section_id;
}

void geometry_manager::remove_section(section_id section_id)
{
    std::scoped_lock lock(m_mutex);

    auto& section = m_sections[section_id];

    if (section.cluster_id != INVALID_RENDER_ID)
    {
        m_clusters.remove(section.cluster_id);
        section.cluster_id = INVALID_RENDER_ID;
    }

    if (section.cluster_node_id != INVALID_RENDER_ID)
    {
        m_cluster_nodes.remove(section.cluster_node_id);
        section.cluster_node_id = INVALID_RENDER_ID;
    }

    m_sections.remove(section_id);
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
        geometry.buffers[type] = render_device::instance().create_buffer(
            "Geometry Dedicated Buffer",
            {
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

void geometry_manager::upload(gpu_buffer_uploader& uploader)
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

        uploader.upload(
            buffer,
            upload_request.data,
            upload_request.size,
            {
                .offset = upload_request.offset + buffer_offset,
                .size = upload_request.size,
            },
            m_upload_stages,
            RHI_ACCESS_SHADER_READ);
    }
    m_attribute_upload_requests.clear();

    auto get_vertex_attribute_offset = [&](const geometry* geometry,
                                           std::uint32_t section_index,
                                           geometry_attribute_type type) -> std::uint32_t
    {
        std::uint32_t vertex_offset = get_vertex_buffer_offset(geometry->get_geometry_id());
        std::uint32_t attribute_offset = geometry->get_attribute_buffer_offset(type, section_index);
        return vertex_offset + attribute_offset;
    };

    m_sections.upload(
        uploader,
        [&](const section_data& data, section_data::fields& fields)
        {
            const auto* geometry = m_geometries[data.geometry_id.get_index()].geometry;
            const auto& section = geometry->get_section(data.section_index);

            section_data::field field = {
                .bounds_center = (section.bounding_box.min + section.bounding_box.max) * 0.5f,
                .bounds_extent = (section.bounding_box.max - section.bounding_box.min) * 0.5f,
            };

            if (geometry->is_clustered())
            {
                field.cluster_root = data.cluster_node_id;
            }
            else
            {
                std::uint32_t index_offset = get_index_buffer_offset(data.geometry_id);

                index_offset += geometry->get_attribute_buffer_offset(
                    GEOMETRY_ATTRIBUTE_INDEX,
                    data.section_index);
                index_offset /= sizeof(std::uint32_t);

                field.index_offset = index_offset;
                field.index_count = section.index_count;

                field.vertex_buffer =
                    get_vertex_buffer(geometry->get_geometry_id())->get_srv()->get_bindless();
                field.source_buffer =
                    geometry->get_attribute_source() == nullptr ?
                        0 :
                        get_vertex_buffer(geometry->get_attribute_source()->get_geometry_id())
                            ->get_srv()
                            ->get_bindless();
                field.index_buffer =
                    get_index_buffer(geometry->get_geometry_id())->get_srv()->get_bindless();

                for (std::uint32_t i = 0; i < field.attributes.size(); ++i)
                {
                    auto type = static_cast<geometry_attribute_type>(i);

                    if (geometry->has_attribute(type))
                    {
                        std::uint32_t attribute_offset = 0;
                        std::uint32_t shared = 0;

                        if (geometry->is_attribute_shared(type))
                        {
                            attribute_offset = get_vertex_attribute_offset(
                                geometry->get_attribute_source(),
                                data.section_index,
                                type);

                            shared = 1;
                        }
                        else
                        {
                            attribute_offset =
                                get_vertex_attribute_offset(geometry, data.section_index, type);
                        }

                        field.attributes[i] = (attribute_offset << 1) | shared;
                    }
                    else
                    {
                        field.attributes[i] = 0xFFFFFFFF;
                    }
                }

                field.cluster_root = 0xFFFFFFFF;
            }

            fields.set(field);
        });

    m_clusters.upload(
        uploader,
        [&](const cluster_data& data, cluster_data::fields& fields)
        {
            fields.set<cluster_data::field>({
                .lod_bounds = data.lod_bounds,
                .bounds_center = box::get_center(data.bounds),
                .lod_error = data.lod_error,
                .bounds_extent = box::get_extent(data.bounds) * 0.5f,
                .stream_offset = data.stream_offset,
            });
        });

    m_cluster_nodes.upload(
        uploader,
        [&](const cluster_node_data& data, cluster_node_data::fields& fields)
        {
            fields.set<cluster_node_data::field>({
                .lod_bounds = data.lod_bounds,
                .min_lod_error = data.min_lod_error,
                .max_parent_lod_error = data.max_parent_lod_error,
                .is_leaf = data.is_leaf,
                .child_offset = data.child_offset,
                .bounds_center = box::get_center(data.bounds),
                .child_count = data.child_count,
                .bounds_extent = box::get_extent(data.bounds) * 0.5f,
            });
        });

    m_cluster_node_depth = 0;
    m_cluster_nodes.each(
        [&](render_id id, const cluster_node_data& data)
        {
            m_cluster_node_depth = std::max(m_cluster_node_depth, data.depth);
        });
    ++m_cluster_node_depth;
}

bool geometry_manager::build_blas(rhi_command* command)
{
    if (command == nullptr)
    {
        return !m_dirty_blas.empty();
    }

    bool result = false;

    for (geometry_id geometry_id : m_dirty_blas)
    {
        geometry* geometry = m_geometries[geometry_id.get_index()].geometry;
        if (geometry != nullptr)
        {
            geometry->update_blas(command);
            result = true;
        }
    }

    m_dirty_blas.clear();

    return result;
}

void geometry_manager::mark_geometry_dirty(geometry_id geometry_id)
{
    std::scoped_lock lock(m_mutex);

    m_dirty_geometries.push_back(geometry_id);
}

void geometry_manager::add_clusters(
    section_data& section,
    std::span<const cluster> clusters,
    std::span<const cluster_node> cluster_nodes)
{
    assert(!clusters.empty() && !cluster_nodes.empty());

    auto cluster_count = static_cast<std::uint32_t>(clusters.size());
    auto cluster_node_count = static_cast<std::uint32_t>(cluster_nodes.size());

    std::scoped_lock lock(m_mutex);

    std::uint32_t stream_offset_base =
        m_geometries[section.geometry_id.get_index()].arenas[GEOMETRY_BUFFER_CLUSTER_STREAM].offset;

    std::uint32_t cluster_offset = m_clusters.add(cluster_count);
    for (std::uint32_t i = 0; i < clusters.size(); ++i)
    {
        const auto& cluster = clusters[i];

        m_clusters[cluster_offset + i] = {
            .bounds = cluster.bounding_box,
            .lod_bounds = cluster.lod_bounds,
            .lod_error = cluster.lod == 0 ? -1.0f : cluster.lod_error,
            .stream_offset = stream_offset_base + cluster.data_offset,
        };
    }

    std::uint32_t cluster_node_offset = m_cluster_nodes.add(cluster_node_count);
    for (std::uint32_t i = 0; i < cluster_nodes.size(); ++i)
    {
        const auto& cluster_node = cluster_nodes[i];

        m_cluster_nodes[cluster_node_offset + i] = {
            .bounds = cluster_node.bounding_box,
            .lod_bounds = cluster_node.lod_bounds,
            .min_lod_error = cluster_node.min_lod_error,
            .max_parent_lod_error = cluster_node.max_parent_lod_error,
            .is_leaf = cluster_node.is_leaf,
            .depth = cluster_node.depth,
            .child_count = cluster_node.child_count,
        };

        if (cluster_node.is_leaf)
        {
            std::uint32_t child_offset = cluster_offset + cluster_node.child_offset;
            m_cluster_nodes[cluster_node_offset + i].child_offset = child_offset;
        }
        else
        {
            m_cluster_nodes[cluster_node_offset + i].child_offset =
                cluster_node_offset + cluster_node.child_offset;
        }
    }

    section.cluster_id = cluster_offset;
    section.cluster_node_id = cluster_node_offset;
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