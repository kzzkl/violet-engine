#pragma once

#include "common/allocator.hpp"
#include "graphics/geometry.hpp"
#include "graphics/gpu_array.hpp"
#include "graphics/material.hpp"
#include "graphics/render_device.hpp"
#include "graphics/render_scene/render_scene_module.hpp"

namespace violet
{
class render_scene_ray_tracing : public render_scene_module
{
public:
    struct sbt_cache
    {
        rhi_ptr<rhi_buffer> buffer;

        rhi_device_address_region raygen_region;
        rhi_device_address_region miss_region;
        rhi_device_address_region hit_region;
        rhi_device_address_region callable_region;
    };

    render_scene_ray_tracing();

    render_id add_mesh(render_id mesh_id);
    void set_mesh(render_id rt_mesh_id, geometry* geometry, std::span<material* const> materials);
    void set_mesh_matrix(render_id rt_mesh_id, const mat4f& matrix);
    void remove_mesh(render_id rt_mesh_id);

    void upload(render_scene_context& context, gpu_buffer_uploader& uploader) override;
    void update(render_scene_context& context, render_graph& graph) override;

    rhi_parameter* get_tlas_parameter() const noexcept
    {
        return m_tlas_parameter.get();
    }

    const sbt_cache& get_sbt_cache(rhi_ray_tracing_pipeline* pipeline, bool unified_hit_shader)
        const;

private:
    struct mesh_data
    {
        render_id mesh_id;

        geometry* geometry;
        std::uint32_t instance_offset;
        std::uint32_t instance_count{0};

        std::uint32_t sbt_record{0xFFFFFFFF};

        float transform[12];

        bool valid;
    };

    struct instance_data
    {
        struct field
        {
            static constexpr rhi_pipeline_stage_flags stages = RHI_PIPELINE_STAGE_RAY_TRACING;
            static constexpr rhi_access_flags access = RHI_ACCESS_SHADER_READ;

            static constexpr std::string_view name = "RT Instance Data";

            std::uint32_t mesh_id;
            std::uint32_t section_id;
            std::uint32_t material_address;
        };

        using fields = gpu_element_fields<field>;

        render_id mesh_id;
        section_id section_id;

        material_id material_id;
    };

    using sbt_record_key = std::vector<render_id>;

    struct sbt_record_hash
    {
        std::size_t operator()(const sbt_record_key& key) const
        {
            return hash::xx_hash(key.data(), key.size() * sizeof(render_id));
        }
    };

    struct sbt_record
    {
        std::uint32_t offset;
        std::uint32_t reference_count;
    };

    std::uint32_t acquire_sbt_record(const sbt_record_key& key);
    void release_sbt_record(const sbt_record_key& key);

    std::vector<mesh_data> m_meshes;
    index_allocator m_mesh_allocator;

    gpu_block_sparse_array<instance_data> m_instances;

    rhi_ptr<rhi_acceleration_structure> m_tlas;
    rhi_ptr<rhi_parameter> m_tlas_parameter;

    std::unordered_map<sbt_record_key, sbt_record, sbt_record_hash> m_sbt_records;
    buddy_allocator m_sbt_allocator;

    mutable std::unordered_map<rhi_ray_tracing_pipeline*, std::unique_ptr<sbt_cache>> m_sbt_cache;
};
} // namespace violet