#pragma once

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
    void remove_mesh(render_id rt_mesh_id);

    void upload(render_scene_context& context, gpu_buffer_uploader& uploader) override;

    rhi_buffer* get_mesh_buffer() const
    {
        return m_meshes.get_buffer();
    }

    std::uint32_t get_mesh_count() const noexcept
    {
        return m_meshes.get_size();
    }

    rhi_acceleration_structure* get_tlas(render_id camera_id) const
    {
        return m_cameras.at(camera_id).tlas.get();
    }

    rhi_parameter* get_tlas_parameter(render_id camera_id) const
    {
        return m_cameras.at(camera_id).tlas_parameter.get();
    }

    std::uint32_t get_tlas_high_water_mark() const noexcept
    {
        return m_tlas_high_water_mark;
    }

    const sbt_cache& get_sbt_cache(rhi_ray_tracing_pipeline* pipeline, bool unified_hit_shader)
        const;

private:
    struct mesh_data
    {
        struct field
        {
            static constexpr rhi_pipeline_stage_flags stages = RHI_PIPELINE_STAGE_COMPUTE;
            static constexpr rhi_access_flags access = RHI_ACCESS_SHADER_READ;

            static constexpr std::string_view name = "RT Mesh Data";

            std::uint32_t mesh_id;
            std::uint32_t instance_offset;
            std::uint32_t sbt_record_offset;
            std::uint32_t flags;
            std::uint64_t blas_address;
        };

        using fields = gpu_element_fields<field>;

        render_id mesh_id;

        geometry* geometry;
        std::uint32_t instance_offset;
        std::uint32_t instance_count{0};

        std::uint32_t sbt_record{0xFFFFFFFF};

        bool force_opaque;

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

    gpu_dense_array<mesh_data> m_meshes;

    gpu_block_sparse_array<instance_data> m_instances;

    struct camera
    {
        rhi_ptr<rhi_acceleration_structure> tlas;
        rhi_ptr<rhi_parameter> tlas_parameter;
    };
    std::unordered_map<render_id, camera> m_cameras;

    std::uint32_t m_tlas_high_water_mark{0};

    std::unordered_map<sbt_record_key, sbt_record, sbt_record_hash> m_sbt_records;
    buddy_allocator m_sbt_allocator;

    mutable std::unordered_map<rhi_ray_tracing_pipeline*, std::unique_ptr<sbt_cache>> m_sbt_cache;
};
} // namespace violet