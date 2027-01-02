#pragma once

#include "graphics/geometry.hpp"
#include "graphics/gpu_array.hpp"
#include "graphics/render_scene/render_batcher.hpp"
#include "graphics/render_scene/render_scene_module.hpp"

namespace violet
{
class render_scene_mesh : public render_scene_module
{
public:
    render_scene_mesh();

    render_id add_mesh();
    void remove_mesh(render_id mesh_id);
    void set_mesh_flags(render_id mesh_id, std::uint32_t flags);
    void set_mesh_matrix(render_id mesh_id, const mat4f& matrix_m, const vec3f& scale);
    void set_mesh_geometry(render_id mesh_id, geometry* geometry);
    void set_mesh_deform(render_id mesh_id, std::uint32_t deform_id);

    render_id add_instance(render_id mesh_id);
    void remove_instance(render_id instance_id);
    void set_instance_geometry(render_id instance_id, std::uint32_t section_index);
    void set_instance_material(render_id instance_id, material* material);

    void upload(render_scene_context& context, gpu_buffer_uploader& uploader) override;

    void reset() override
    {
        m_invalidation_regions.clear();
    }

    const std::vector<sphere3f>& get_invalidation_regions() const noexcept
    {
        return m_invalidation_regions;
    }

    std::uint32_t get_instance_count() const noexcept
    {
        return m_instances.get_size();
    }

    const primary_batcher& get_primary_batcher() const noexcept
    {
        return m_primary_batcher;
    }

    const shadow_batcher& get_shadow_batcher() const noexcept
    {
        return m_shadow_batcher;
    }

    rhi_buffer* get_mesh_prev_matrix_buffer() const noexcept
    {
        return m_mesh_prev_matrices.get_buffer();
    }

private:
    struct mesh_data
    {
        struct field
        {
            static constexpr rhi_pipeline_stage_flags stages =
                RHI_PIPELINE_STAGE_COMPUTE | RHI_PIPELINE_STAGE_VERTEX;
            static constexpr rhi_access_flags access = RHI_ACCESS_SHADER_READ;

            static constexpr std::string_view name = "Mesh Data";

            mat3x4f_gpu matrix_m;
            float scale;
            std::uint32_t flags;
            std::uint32_t prev_matrix_m;
            std::uint32_t deform_id;
        };

        using fields = gpu_element_fields<field>;

        mat4f matrix_m;
        float scale;
        std::uint32_t flags;
        std::uint32_t prev_matrix_m;
        std::uint32_t deform_id{0xFFFFFFFF};

        std::vector<render_id> instances;

        std::uint32_t geometry{UINT32_MAX};
    };

    struct mesh_prev_matrix_data
    {
        struct field
        {
            static constexpr rhi_pipeline_stage_flags stages = RHI_PIPELINE_STAGE_COMPUTE;
            static constexpr rhi_access_flags access = RHI_ACCESS_SHADER_READ;

            mat4f prev_matrix_m;
        };

        using fields = gpu_element_fields<field>;

        mat4f prev_matrix_m;
        render_id mesh_id;
    };

    struct instance_data
    {
        struct field
        {
            static constexpr rhi_pipeline_stage_flags stages = RHI_PIPELINE_STAGE_COMPUTE;
            static constexpr rhi_access_flags access = RHI_ACCESS_SHADER_READ;

            static constexpr std::string_view name = "Instance Data";

            std::uint32_t mesh_id;
            std::uint32_t section_id;
            std::uint32_t material_address;
            std::uint32_t render_batch_id;
            std::uint32_t shadow_batch_id;
        };

        using fields = gpu_element_fields<field>;

        std::uint32_t material{UINT32_MAX};

        std::uint32_t section_index{UINT32_MAX};

        render_id mesh_id{INVALID_RENDER_ID};

        render_id render_batch_id;
        render_id shadow_batch_id;
    };

    struct material_snapshot
    {
        material_snapshot() = default;

        explicit material_snapshot(material* material);

        material_id id{INVALID_MATERIAL_ID};
        material* source{nullptr};

        std::vector<render_id> instances;
    };

    struct geometry_snapshot
    {
        struct section
        {
            section_id id;
            sphere3f bounding_sphere;
        };

        geometry_snapshot() = default;

        explicit geometry_snapshot(geometry* geometry);

        geometry_id id{INVALID_GEOMETRY_ID};
        geometry* source{nullptr};

        std::vector<section> sections;
    };

    geometry_snapshot* get_geometry_snapshot(geometry* geometry);
    material_snapshot* get_material_snapshot(material* material);

    void update_material();
    void update_meshes(render_scene_context& context, gpu_buffer_uploader& uploader);
    void update_instances(render_scene_context& context, gpu_buffer_uploader& uploader);
    void update_batch(gpu_buffer_uploader& uploader);

    void mark_batch_dirty(render_id instance_id);

    gpu_dense_array<mesh_data> m_meshes;
    gpu_append_array<mesh_prev_matrix_data> m_mesh_prev_matrices;

    gpu_dense_array<instance_data> m_instances;

    enum instance_flag : std::uint8_t
    {
        INSTANCE_FLAG_NONE = 0,
        INSTANCE_FLAG_VALID = 1 << 0,
        INSTANCE_FLAG_BATCH_DIRTY = 1 << 1,
    };
    using instance_flags = std::uint8_t;

    std::vector<instance_flags> m_instance_flags;

    std::vector<render_id> m_pending_batch_instances;

    primary_batcher m_primary_batcher;
    shadow_batcher m_shadow_batcher;

    std::vector<material_snapshot> m_materials;
    std::vector<geometry_snapshot> m_geometries;

    std::vector<sphere3f> m_invalidation_regions;
};
} // namespace violet