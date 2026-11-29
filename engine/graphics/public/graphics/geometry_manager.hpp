#pragma once

#include "gpu_array.hpp"
#include "graphics/geometry.hpp"
#include "graphics/geometry_arena.hpp"
#include "graphics/resources/persistent_buffer.hpp"
#include "math/sphere.hpp"
#include <mutex>

namespace violet
{
class gpu_buffer_uploader;
class gpu_geometry_buffer;

enum geometry_buffer_type
{
    GEOMETRY_BUFFER_MESH_VERTEX,
    GEOMETRY_BUFFER_MESH_INDEX,
    GEOMETRY_BUFFER_CLUSTER_STREAM,
    GEOMETRY_BUFFER_COUNT,
};

class geometry_manager
{
public:
    geometry_manager();
    ~geometry_manager();

    geometry_id add_geometry(geometry* geometry);
    void remove_geometry(geometry_id geometry_id);

    const geometry* get_geometry(geometry_id geometry_id) const
    {
        return m_geometries[geometry_id.get_index()].geometry;
    }

    submesh_id add_submesh(geometry_id geometry_id, std::uint32_t submesh_index);
    void remove_submesh(submesh_id submesh_id);

    void add_attribute(geometry_id geometry_id, geometry_buffer_type type, std::uint32_t size);

    void set_attribute(
        geometry_id geometry_id,
        geometry_buffer_type type,
        const void* data,
        std::uint32_t size,
        std::uint32_t offset);

    rhi_buffer* get_vertex_buffer(geometry_id geometry_id) const;
    rhi_buffer* get_index_buffer(geometry_id geometry_id) const;

    std::uint32_t get_vertex_buffer_offset(geometry_id geometry_id) const;
    std::uint32_t get_index_buffer_offset(geometry_id geometry_id) const;

    rhi_buffer* get_cluster_stream() const;
    std::uint32_t get_cluster_stream_offset(geometry_id geometry_id) const;

    void upload(gpu_buffer_uploader* uploader);

    void mark_dirty(geometry_id geometry_id);

    raw_buffer* get_geometry_buffer() const noexcept
    {
        return m_submeshes.get_buffer();
    }

    raw_buffer* get_cluster_buffer() const noexcept
    {
        return m_clusters.get_buffer();
    }

    raw_buffer* get_cluster_node_buffer() const noexcept
    {
        return m_cluster_nodes.get_buffer();
    }

    std::uint32_t get_cluster_count() const noexcept
    {
        return m_clusters.get_size();
    }

    std::uint32_t get_cluster_capacity() const noexcept
    {
        return m_clusters.get_capacity();
    }

    std::uint32_t get_cluster_node_depth() const noexcept
    {
        return m_cluster_node_depth;
    }

private:
    struct geometry_info
    {
        geometry* geometry{nullptr};
        geometry_id src_geometry_id{INVALID_RENDER_ID};

        std::array<geometry_arena_allocation, GEOMETRY_BUFFER_COUNT> arenas;
        std::array<rhi_ptr<rhi_buffer>, GEOMETRY_BUFFER_COUNT> buffers;
    };

    struct gpu_geometry
    {
        using gpu_type = shader::geometry_data;

        submesh_id submesh_id;
        geometry_id geometry_id;

        std::uint32_t submesh_index;

        render_id cluster_id{INVALID_RENDER_ID};
        render_id cluster_node_id{INVALID_RENDER_ID};
    };

    struct gpu_cluster
    {
        struct gpu_type
        {
            vec4f bounding_sphere;
            vec4f lod_bounds;
            float lod_error;
            std::uint32_t cluster_node;
            std::uint32_t stream_offset;
            std::uint32_t padding;
        };

        sphere3f bounding_sphere;

        sphere3f lod_bounds;
        float lod_error;

        std::uint32_t cluster_node;

        std::uint32_t stream_offset;
    };

    struct gpu_cluster_node
    {
        struct gpu_type
        {
            vec4f bounding_sphere;
            vec4f lod_bounds;

            float min_lod_error;
            float max_parent_lod_error;

            std::uint32_t is_leaf;
            std::uint32_t child_offset;
            std::uint32_t child_count;

            std::uint32_t padding0;
            std::uint32_t padding1;
            std::uint32_t padding2;
        };

        sphere3f bounding_sphere;

        sphere3f lod_bounds;
        float min_lod_error;
        float max_parent_lod_error;

        bool is_leaf;
        std::uint32_t depth;
        std::uint32_t child_offset;
        std::uint32_t child_count;
    };

    void add_clusters(
        gpu_geometry& submesh,
        std::span<const cluster> clusters,
        std::span<const cluster_node> cluster_nodes);

    void remove_buffer(geometry_id geometry_id, geometry_buffer_type type);

    std::vector<geometry_info> m_geometries;
    std::vector<geometry_id> m_free_geometry_ids;

    std::vector<geometry_id> m_dirty_geometries;

    std::unique_ptr<geometry_arena_pool<slab_allocator>> m_mesh_vertex_pool;
    std::unique_ptr<geometry_arena_pool<slab_allocator>> m_mesh_index_pool;

    std::unique_ptr<geometry_arena_pool<page_allocator>> m_cluster_stream;

    std::array<rhi_buffer_flags, GEOMETRY_BUFFER_COUNT> m_buffer_flags;

    gpu_sparse_array<gpu_geometry> m_submeshes;
    gpu_block_sparse_array<gpu_cluster> m_clusters;
    gpu_block_sparse_array<gpu_cluster_node> m_cluster_nodes;
    std::uint32_t m_cluster_node_depth{0};

    struct attribute_upload_request
    {
        geometry_id geometry_id;
        geometry_buffer_type type;
        const void* data;
        std::uint32_t size;
        std::uint32_t offset;
    };
    std::vector<attribute_upload_request> m_attribute_upload_requests;

    std::mutex m_mutex;
};
} // namespace violet