#pragma once

#include "gpu_array.hpp"
#include "graphics/geometry.hpp"
#include "graphics/geometry_arena.hpp"
#include "graphics/gpu_buffer_uploader.hpp"
#include "math/sphere.hpp"
#include <mutex>

namespace violet
{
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

    section_id add_section(geometry_id geometry_id, std::uint32_t section_index);
    void remove_section(section_id section_id);

    render_id get_section_cluster_id(section_id section_id) const
    {
        return m_sections[section_id].cluster_id;
    }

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

    void upload(gpu_buffer_uploader& uploader);
    bool build_blas(rhi_command* command);

    void mark_geometry_dirty(geometry_id geometry_id);

    void mark_blas_dirty(geometry_id geometry_id)
    {
        m_dirty_blas.push_back(geometry_id);
    }

    rhi_buffer* get_section_buffer() const noexcept
    {
        return m_sections.get_buffer();
    }

    rhi_buffer* get_cluster_buffer() const noexcept
    {
        return m_clusters.get_buffer();
    }

    rhi_buffer* get_cluster_node_buffer() const noexcept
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

    struct section_data
    {
        struct field
        {
            static constexpr rhi_pipeline_stage_flags stages =
                RHI_PIPELINE_STAGE_COMPUTE | RHI_PIPELINE_STAGE_VERTEX;
            static constexpr rhi_access_flags access = RHI_ACCESS_SHADER_READ;

            static constexpr std::string_view name = "Section Buffer";

            std::array<std::uint32_t, 8> attributes; // bit 0: shared flag, bits 1-32: offset

            std::uint32_t index_offset;
            std::uint32_t index_count;
            std::uint32_t cluster_root;
            std::uint32_t vertex_buffer;
            vec3f bounds_center;
            std::uint32_t source_buffer;
            vec3f bounds_extent;
            std::uint32_t index_buffer;
        };

        using fields = gpu_element_fields<field>;

        section_id section_id;
        geometry_id geometry_id;

        std::uint32_t section_index;

        render_id cluster_id{INVALID_RENDER_ID};
        render_id cluster_node_id{INVALID_RENDER_ID};
    };

    struct cluster_data
    {
        struct field
        {
            static constexpr rhi_pipeline_stage_flags stages = RHI_PIPELINE_STAGE_COMPUTE;
            static constexpr rhi_access_flags access = RHI_ACCESS_SHADER_READ;

            static constexpr std::string_view name = "Cluster Buffer";

            vec4f lod_bounds;
            vec3f bounds_center;
            float lod_error;
            vec3f bounds_extent;
            std::uint32_t stream_offset;
        };

        using fields = gpu_element_fields<field>;

        box3f bounds;

        sphere3f lod_bounds;
        float lod_error;

        std::uint32_t stream_offset;
    };

    struct cluster_node_data
    {
        struct field
        {
            static constexpr rhi_pipeline_stage_flags stages = RHI_PIPELINE_STAGE_COMPUTE;
            static constexpr rhi_access_flags access = RHI_ACCESS_SHADER_READ;

            static constexpr std::string_view name = "Cluster Node Buffer";

            vec4f lod_bounds;

            float min_lod_error;
            float max_parent_lod_error;

            std::uint32_t is_leaf;
            std::uint32_t child_offset;
            vec3f bounds_center;
            std::uint32_t child_count;
            vec3f bounds_extent;

            std::uint32_t padding0;
        };

        using fields = gpu_element_fields<field>;

        box3f bounds;

        sphere3f lod_bounds;
        float min_lod_error;
        float max_parent_lod_error;

        bool is_leaf;
        std::uint32_t depth;
        std::uint32_t child_offset;
        std::uint32_t child_count;
    };

    void add_clusters(
        section_data& section,
        std::span<const cluster> clusters,
        std::span<const cluster_node> cluster_nodes);

    void remove_buffer(geometry_id geometry_id, geometry_buffer_type type);

    std::vector<geometry_info> m_geometries;
    std::vector<geometry_id> m_free_geometry_ids;

    std::vector<geometry_id> m_dirty_geometries;
    std::vector<geometry_id> m_dirty_blas;

    std::unique_ptr<geometry_arena_pool<slab_allocator>> m_mesh_vertex_pool;
    std::unique_ptr<geometry_arena_pool<slab_allocator>> m_mesh_index_pool;

    std::unique_ptr<geometry_arena_pool<page_allocator>> m_cluster_stream;

    std::array<rhi_buffer_flags, GEOMETRY_BUFFER_COUNT> m_buffer_flags;

    gpu_sparse_array<section_data> m_sections;
    gpu_block_sparse_array<cluster_data> m_clusters;
    gpu_block_sparse_array<cluster_node_data> m_cluster_nodes;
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

    rhi_pipeline_stage_flags m_upload_stages;

    std::mutex m_mutex;
};
} // namespace violet