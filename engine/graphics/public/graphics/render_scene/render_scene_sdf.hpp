#pragma once

#include "graphics/geometry.hpp"
#include "graphics/gpu_array.hpp"
#include "graphics/material.hpp"
#include "graphics/render_scene/render_scene_module.hpp"
#include "math/box.hpp"

namespace violet
{
class render_scene_sdf : public render_scene_module
{
public:
    struct clipmap
    {
        rhi_buffer* state;

        rhi_texture* page_table;
        rhi_texture* page_atlas;

        rhi_buffer* free_pages;

        std::uint32_t page_atlas_capacity;

        render_id level_offset;

        bool need_clear;
    };

    render_scene_sdf();

    render_id add_mesh();
    void set_mesh(
        render_id mesh_sdf_id,
        geometry* geometry,
        std::span<std::pair<std::uint32_t, material*>> materials);
    void set_mesh_matrix(render_id mesh_sdf_id, const mat4f& matrix_m, const vec3f& scale);
    void remove_mesh(render_id mesh_sdf_id);

    void upload(render_scene_context& context, gpu_buffer_uploader& uploader) override;
    void update(render_scene_context& context, render_graph& graph) override;

    void reset() override;

    rhi_buffer* get_mesh_buffer() const
    {
        return m_meshes.get_buffer();
    }

    std::uint32_t get_mesh_count() const
    {
        return m_meshes.get_size();
    }

    rhi_buffer* get_invalidation_regions_buffer() const
    {
        return m_invalidation_regions.get_buffer();
    }

    std::uint32_t get_invalidation_region_count() const
    {
        return m_invalidation_regions.get_size();
    }

    clipmap get_clipmap(render_id camera_id) const
    {
        const auto& clipmap = m_clipmaps[camera_id];
        return {
            .state = clipmap.state.get(),
            .page_table = clipmap.page_table.get(),
            .page_atlas = clipmap.page_atlas.get(),
            .free_pages = clipmap.free_pages.get(),
            .page_atlas_capacity = clipmap.page_atlas_capacity,
            .level_offset = clipmap.level_offset,
            .need_clear = clipmap.need_clear,
        };
    }

    rhi_buffer* get_clipmap_levels_buffer() const
    {
        return m_clipmap_levels.get_buffer();
    }

private:
    struct clipmap_data
    {
        render_id camera_id;
        render_id level_offset;

        rhi_ptr<rhi_buffer> state;

        rhi_ptr<rhi_texture> page_table;
        rhi_ptr<rhi_texture> page_atlas;

        rhi_ptr<rhi_buffer> free_pages;

        std::uint32_t page_atlas_capacity;

        bool need_clear;
    };

    struct clipmap_level_data
    {
        struct field
        {
            static constexpr rhi_pipeline_stage_flags stages =
                RHI_PIPELINE_STAGE_VERTEX | RHI_PIPELINE_STAGE_COMPUTE;
            static constexpr rhi_access_flags access = RHI_ACCESS_SHADER_READ;

            vec3f position;
            std::uint32_t level;
            vec3u origin_wrapped;
            float extent;
            float page_extent;
            float page_diagonal;
            float voxel_extent;
            float max_distance;
        };

        using fields = gpu_element_fields<field>;

        vec3i center;
        std::uint32_t level;
        float extent;
        float page_extent;
        float page_diagonal;
        float voxel_extent;
        float max_distance;
    };

    struct mesh_data
    {
        struct field
        {
            static constexpr rhi_pipeline_stage_flags stages =
                RHI_PIPELINE_STAGE_VERTEX | RHI_PIPELINE_STAGE_COMPUTE;
            static constexpr rhi_access_flags access = RHI_ACCESS_SHADER_READ;

            mat4f world_to_volume;
            mat4f volume_to_world;
            vec4f volume_to_world_scale;
            vec3f volume_bounds_min;
            std::uint32_t distance_field_id;
            vec3f volume_bounds_max;
            std::uint32_t surface_cache_id;
        };

        using fields = gpu_element_fields<field>;

        geometry* geometry;
        std::vector<std::pair<std::uint32_t, material*>> materials;

        render_id surface_cache_id{INVALID_RENDER_ID};

        mat4f matrix_m;
        float scale;
    };

    struct invalidation_region
    {
        struct field
        {
            static constexpr rhi_pipeline_stage_flags stages =
                RHI_PIPELINE_STAGE_VERTEX | RHI_PIPELINE_STAGE_COMPUTE;
            static constexpr rhi_access_flags access = RHI_ACCESS_SHADER_READ;

            vec3f bounding_box_min;
            std::uint32_t padding0;
            vec3f bounding_box_max;
            std::uint32_t padding1;
        };

        using fields = gpu_element_fields<field>;

        box3f bounding_box;
    };

    void deallocate_clipmaps(render_scene_context& context);
    void allocate_clipmaps(render_scene_context& context);
    void update_clipmap(render_scene_context& context, gpu_buffer_uploader& uploader);

    void update_meshes(gpu_buffer_uploader& uploader);
    void update_invalidation_regions(gpu_buffer_uploader& uploader);

    std::vector<clipmap_data> m_clipmaps;
    gpu_block_sparse_array<clipmap_level_data> m_clipmap_levels;

    gpu_dense_array<mesh_data> m_meshes;
    gpu_append_array<invalidation_region> m_invalidation_regions;
};
} // namespace violet