#pragma once

#include "components/light_component.hpp"
#include "graphics/gpu_array.hpp"
#include "graphics/gpu_buffer_uploader.hpp"
#include "graphics/render_device.hpp"
#include "graphics/render_graph/render_graph.hpp"
#include "math/sphere.hpp"

namespace violet
{
struct vsm_directional_light_data
{
    vec3f light_direction;
    vec3f camera_position;
};

class vsm_manager
{
public:
    vsm_manager(bool enable_coarse_page = true, bool enable_occlusion = false);
    vsm_manager(const vsm_manager&) = delete;

    vsm_manager& operator=(const vsm_manager&) = delete;

    render_id add_vsm(light_type light_type);
    void remove_vsm(render_id vsm_id);

    void set_vsm(render_id vsm_id, const vsm_directional_light_data& light);

    void add_invalidation_region(const sphere3f& region);

    void upload(gpu_buffer_uploader& uploader);
    void update(render_graph& graph);

    rhi_buffer* get_vsm_buffer() const
    {
        return m_vsms.get_buffer();
    }

    rhi_buffer* get_virtual_page_table() const
    {
        return m_virtual_page_table.get();
    }

    rhi_buffer* get_physical_page_table() const
    {
        return m_physical_page_table.get();
    }

    rhi_texture* get_physical_shadow_map() const
    {
        return m_physical_shadow_map.get();
    }

    rhi_texture* get_hzb() const
    {
        return m_hzb.get();
    }

    std::uint32_t get_vsm_count() const
    {
        return m_vsms.get_size();
    }

    rhi_buffer* get_lru_state() const
    {
        return m_lru_state.get();
    }

    rhi_buffer* get_lru_buffer() const
    {
        return m_lru_buffer.get();
    }

    std::pair<std::uint32_t, std::uint32_t> get_and_increment_lru_index()
    {
        std::uint32_t prev_lru_index = m_lru_index % 2;
        std::uint32_t curr_lru_index = (prev_lru_index + 1) % 2;

        ++m_lru_index;

        return {curr_lru_index, prev_lru_index};
    }

    rhi_parameter* get_shadow_render_parameter() const
    {
        return m_shadow_render_parameter.get();
    }

    bool is_coarse_page_enabled() const noexcept
    {
        return m_enable_coarse_page;
    }

private:
    struct vsm_data
    {
        struct field
        {
            static constexpr rhi_pipeline_stage_flags stages = RHI_PIPELINE_STAGE_COMPUTE;
            static constexpr rhi_access_flags access = RHI_ACCESS_SHADER_READ;

            static constexpr std::string_view name = "VSM Buffer";

            mat4f matrix_v;
            vec4f matrix_p;
            mat4f matrix_vp;

            vec2i page_coord;
            std::uint32_t cache_epoch;
            float view_z_radius;
            float texel_size;
            float texel_size_inv;
            std::uint32_t cascade_index;
            std::uint32_t cascade_count;
        };

        using fields = gpu_element_fields<field>;

        light_type light_type;

        vec2i page_coord;
        mat4f matrix_v;
        mat4f matrix_p;

        std::uint32_t cache_epoch;

        float view_z;
        float view_z_radius;

        float texel_size;

        std::uint32_t cascade_index;
    };

    static constexpr std::uint32_t get_vsm_count(light_type light_type);

    gpu_block_sparse_array<vsm_data> m_vsms;
    rhi_ptr<rhi_buffer> m_vsm_ids;
    bool m_vsm_count_changed{false};

    rhi_ptr<rhi_buffer> m_virtual_page_table;
    rhi_ptr<rhi_buffer> m_physical_page_table;

    rhi_ptr<rhi_texture> m_physical_shadow_map;
    rhi_ptr<rhi_texture> m_hzb;

    rhi_ptr<rhi_buffer> m_lru_state{nullptr};
    rhi_ptr<rhi_buffer> m_lru_buffer{nullptr};

    std::uint32_t m_lru_index{0};

    std::unordered_map<render_id, vsm_directional_light_data> m_directional_lights;

    struct invalidation_region
    {
        struct field
        {
            static constexpr rhi_pipeline_stage_flags stages = RHI_PIPELINE_STAGE_COMPUTE;
            static constexpr rhi_access_flags access = RHI_ACCESS_SHADER_READ;

            vec4f data;
        };

        using fields = gpu_element_fields<field>;

        sphere3f sphere;
    };

    gpu_append_array<invalidation_region> m_invalidation_regions;
    std::uint32_t m_invalidation_region_count{0};

    rhi_ptr<rhi_parameter> m_shadow_render_parameter;

    bool m_enable_coarse_page{true};
};
} // namespace violet