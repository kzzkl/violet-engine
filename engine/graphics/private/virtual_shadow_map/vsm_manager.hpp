#pragma once

#include "components/light_component.hpp"
#include "graphics/gpu_array.hpp"
#include "graphics/gpu_buffer_uploader.hpp"
#include "graphics/render_device.hpp"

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
    vsm_manager(bool enable_occlusion = false);
    vsm_manager(const vsm_manager&) = delete;

    vsm_manager& operator=(const vsm_manager&) = delete;

    render_id add_vsm(light_type light_type);
    void remove_vsm(render_id vsm_id);

    void set_vsm(render_id vsm_id, const vsm_directional_light_data& light);

    void upload(gpu_buffer_uploader& uploader);

    rhi_buffer* get_vsm_buffer()
    {
        return m_vsms.get_buffer();
    }

    rhi_buffer* get_virtual_page_table()
    {
        return m_virtual_page_table.get();
    }

    rhi_buffer* get_physical_page_table()
    {
        return m_physical_page_table.get();
    }

    rhi_texture* get_physical_shadow_map()
    {
        return m_physical_shadow_map.get();
    }

    rhi_texture* get_hzb()
    {
        return m_hzb.get();
    }

    std::uint32_t get_vsm_count() const
    {
        return m_vsms.get_size();
    }

    rhi_parameter* get_shadow_render_parameter()
    {
        return m_shadow_render_parameter.get();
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

    rhi_ptr<rhi_buffer> m_virtual_page_table;
    rhi_ptr<rhi_buffer> m_physical_page_table;

    rhi_ptr<rhi_texture> m_physical_shadow_map;
    rhi_ptr<rhi_texture> m_hzb;

    std::unordered_map<render_id, vsm_directional_light_data> m_directional_lights;

    rhi_ptr<rhi_parameter> m_shadow_render_parameter;
};
} // namespace violet