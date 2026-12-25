#include "graphics/render_scene/render_scene_light.hpp"

namespace violet
{
render_id render_scene_light::add_light(std::uint32_t type)
{
    m_light_changed = true;
    return m_lights.add();
}

void render_scene_light::remove_light(render_id light_id)
{
    m_light_changed = true;
    m_lights.remove(light_id);
}

void render_scene_light::set_light_data(
    render_id light_id,
    const vec3f& color,
    const vec3f& position,
    const vec3f& direction)
{
    m_light_changed = true;

    auto& light = m_lights[light_id];

    light.color = color;
    light.position = position;
    light.direction = direction;

    m_lights.mark_dirty(light_id);
}

void render_scene_light::set_light_shadow(render_id light_id, bool cast_shadow)
{
    m_light_changed = true;

    auto& light = m_lights[light_id];

    light.cast_shadow = cast_shadow;

    m_lights.mark_dirty(light_id);
}

void render_scene_light::upload(render_scene_context& context, gpu_buffer_uploader& uploader)
{
    m_lights.upload(
        uploader,
        [&](const light_data& data, light_data::fields& fields)
        {
            fields.set<light_data::field>({
                .position = data.position,
                .type = data.type,
                .direction = data.direction,
                .cast_shadow = data.cast_shadow ? 1u : 0u,
                .color = data.color,
            });
        });

    context.scene_data.light_buffer = m_lights.get_buffer()->get_srv()->get_bindless();
    context.scene_data.light_count = m_lights.get_size();
}
} // namespace violet