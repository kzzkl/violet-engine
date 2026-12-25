#pragma once

#include "components/light_component.hpp"
#include "graphics/gpu_array.hpp"
#include "graphics/render_scene/render_scene_module.hpp"

namespace violet
{
class render_scene_light : public render_scene_module
{
public:
    struct light_data
    {
        struct field
        {
            static constexpr rhi_pipeline_stage_flags stages =
                RHI_PIPELINE_STAGE_FRAGMENT | RHI_PIPELINE_STAGE_COMPUTE;
            static constexpr rhi_access_flags access = RHI_ACCESS_SHADER_READ;

            static constexpr std::string_view name = "Light Data";

            vec3f position;
            std::uint32_t type;
            vec3f direction;
            std::uint32_t cast_shadow;
            vec3f color;
            std::uint32_t padding;
        };

        using fields = gpu_element_fields<field>;

        light_type type;
        vec3f position;
        vec3f direction;
        vec3f color;
        bool cast_shadow;
    };

    render_id add_light(std::uint32_t type);
    void remove_light(render_id light_id);
    void set_light_data(
        render_id light_id,
        const vec3f& color,
        const vec3f& position,
        const vec3f& direction);
    void set_light_shadow(render_id light_id, bool cast_shadow);

    void upload(render_scene_context& context, gpu_buffer_uploader& uploader) override;

    void reset() override
    {
        m_light_changed = false;
    }

    const light_data& get_light(render_id light_id) const
    {
        return m_lights[light_id];
    }

    std::uint32_t get_light_count() const noexcept
    {
        return m_lights.get_size();
    }

    bool is_light_changed() const noexcept
    {
        return m_light_changed;
    }

private:
    void update_light(gpu_buffer_uploader* uploader);

    gpu_dense_array<light_data> m_lights;

    bool m_light_changed{false};
};
} // namespace violet