#include "graphics/render_scene/render_scene_shadow.hpp"
#include "graphics/render_scene/render_scene_camera.hpp"
#include "graphics/render_scene/render_scene_light.hpp"
#include "graphics/render_scene/render_scene_mesh.hpp"
#include "virtual_shadow_map/vsm_manager.hpp"

namespace violet
{
render_scene_shadow::render_scene_shadow(vsm_manager* vsm_manager)
    : m_vsm_manager(vsm_manager)
{
}

void render_scene_shadow::add_shadow(render_id light_id)
{
    m_added_lights.push_back(light_id);
}

void render_scene_shadow::remove_shadow(render_id light_id)
{
    m_removed_lights.push_back(light_id);
}

void render_scene_shadow::upload(render_scene_context& context, gpu_buffer_uploader& uploader)
{
    deallocate_vsm(context);
    allocate_vsm(context);
    update_vsm(context);
    update_shadow_addresses(uploader);
    update_clipmaps(uploader);
    update_invalidation(context, uploader);

    m_added_lights.clear();
    m_removed_lights.clear();
}

std::uint32_t render_scene_shadow::get_shadow_light_vsm_id(
    std::uint32_t shadow_light_index,
    render_id camera_id) const
{
    const auto& shadow_address = m_shadow_addresses[m_shadow_addresses.get_id(shadow_light_index)];

    if (m_lights.at(shadow_address.light_id).is_directional_light)
    {
        assert(camera_id != INVALID_RENDER_ID);
        return m_clipmaps[shadow_address.vsm_address].vsms[camera_id].vsm_id;
    }

    return shadow_address.vsm_address;
}

rhi_buffer* render_scene_shadow::get_vsm_buffer() const noexcept
{
    return m_vsm_manager->get_vsm_buffer();
}

std::uint32_t render_scene_shadow::get_vsm_count() const noexcept
{
    return m_vsm_manager->get_vsm_count();
}

rhi_texture* render_scene_shadow::get_hzb() const noexcept
{
    return m_vsm_manager->get_hzb();
}

rhi_buffer* render_scene_shadow::get_virtual_page_table() const noexcept
{
    return m_vsm_manager->get_virtual_page_table();
}

rhi_buffer* render_scene_shadow::get_physical_page_table() const noexcept
{
    return m_vsm_manager->get_physical_page_table();
}

rhi_texture* render_scene_shadow::get_physical_shadow_map() const noexcept
{
    return m_vsm_manager->get_physical_shadow_map();
}

render_id render_scene_shadow::get_vsm_id(render_id light_id, render_id camera_id) const
{
    const auto& light = m_lights.at(light_id);
    const auto& shadow_address = m_shadow_addresses[light.shadow_address];

    if (light.is_directional_light)
    {
        assert(camera_id != INVALID_RENDER_ID);

        const auto& clipmap = m_clipmaps[shadow_address.vsm_address];
        return clipmap.vsms[camera_id].vsm_id;
    }

    return shadow_address.vsm_address;
}

rhi_parameter* render_scene_shadow::get_shadow_render_parameter() const noexcept
{
    return m_vsm_manager->get_shadow_render_parameter();
}

void render_scene_shadow::deallocate_vsm(render_scene_context& context)
{
    auto& light_module = context.get_module<render_scene_light>();
    auto& camera_module = context.get_module<render_scene_camera>();

    for (auto light_id : m_removed_lights)
    {
        render_id shadow_address_id = INVALID_RENDER_ID;
        render_id vsm_address = INVALID_RENDER_ID;

        m_shadow_addresses.each(
            [&](render_id id, const shadow_address_data& data)
            {
                if (data.light_id == light_id)
                {
                    shadow_address_id = id;
                    vsm_address = data.vsm_address;
                }
            });

        assert(vsm_address != INVALID_RENDER_ID);
        assert(shadow_address_id != INVALID_RENDER_ID);

        const auto& light = light_module.get_light(light_id);

        if (light.type == LIGHT_DIRECTIONAL)
        {
            const auto& clipmap = m_clipmaps[vsm_address];
            for (const auto& vsm : clipmap.vsms)
            {
                if (vsm.camera_id != INVALID_RENDER_ID)
                {
                    m_vsm_manager->remove_vsm(vsm.vsm_id);
                }
            }
            m_clipmaps.remove(vsm_address);
        }
        else
        {
            m_vsm_manager->remove_vsm(vsm_address);
        }

        m_shadow_addresses.remove(shadow_address_id);

        m_lights.erase(light_id);
    }

    camera_module.each_removed_camera(
        [&](render_id camera_id)
        {
            m_clipmaps.each(
                [&](render_id id, clipmap_data& data)
                {
                    if (data.vsms[camera_id].vsm_id != INVALID_RENDER_ID)
                    {
                        m_vsm_manager->remove_vsm(data.vsms[camera_id].vsm_id);
                        data.vsms[camera_id].vsm_id = INVALID_RENDER_ID;
                    }
                });
        });
}

void render_scene_shadow::allocate_vsm(render_scene_context& context)
{
    auto& light_module = context.get_module<render_scene_light>();
    auto& camera_module = context.get_module<render_scene_camera>();

    for (auto light_id : m_added_lights)
    {
        const auto& light = light_module.get_light(light_id);

        render_id shadow_address_id;

        if (light.type == LIGHT_DIRECTIONAL)
        {
            render_id clipmap_id = m_clipmaps.add();
            auto& clipmap = m_clipmaps[clipmap_id];

            for (auto& vsm : clipmap.vsms)
            {
                vsm.vsm_id = INVALID_RENDER_ID;
                vsm.light_id = light_id;
                vsm.camera_id = INVALID_RENDER_ID;
            }

            camera_module.each_camera(
                [&](render_id camera_id)
                {
                    clipmap.vsms[camera_id] = {
                        .vsm_id = m_vsm_manager->add_vsm(LIGHT_DIRECTIONAL),
                        .light_id = light_id,
                        .camera_id = camera_id,
                    };
                });

            shadow_address_id = m_shadow_addresses.add();

            auto& shadow_address = m_shadow_addresses[shadow_address_id];
            shadow_address.light_id = light_id;
            shadow_address.vsm_address = clipmap_id;

            m_shadow_addresses.mark_dirty(shadow_address_id);
            m_clipmaps.mark_dirty(clipmap_id);
        }
        else
        {
            shadow_address_id = m_shadow_addresses.add();

            auto& shadow_address = m_shadow_addresses[shadow_address_id];
            shadow_address.light_id = light_id;
            shadow_address.vsm_address = m_vsm_manager->add_vsm(light.type);

            m_shadow_addresses.mark_dirty(shadow_address_id);
        }

        m_lights[light_id] = {
            .light_id = light_id,
            .shadow_address = shadow_address_id,
            .is_directional_light = light.type == LIGHT_DIRECTIONAL,
        };
    }

    camera_module.each_added_camera(
        [&](render_id camera_id)
        {
            for (const auto& [light_id, light_snapshot] : m_lights)
            {
                const auto& light = light_module.get_light(light_id);
                if (light.type != LIGHT_DIRECTIONAL)
                {
                    continue;
                }

                auto& clipmap = m_clipmaps[light_snapshot.shadow_address];
                if (clipmap.vsms[camera_id].vsm_id == INVALID_RENDER_ID)
                {
                    clipmap.vsms[camera_id].vsm_id = m_vsm_manager->add_vsm(LIGHT_DIRECTIONAL);
                    clipmap.vsms[camera_id].camera_id = camera_id;
                    m_clipmaps.mark_dirty(light_snapshot.shadow_address);
                }
            }
        });
}

void render_scene_shadow::update_vsm(render_scene_context& context)
{
    auto& light_module = context.get_module<render_scene_light>();
    auto& camera_module = context.get_module<render_scene_camera>();

    for (auto& [light_id, snapshot] : m_lights)
    {
        const auto& light = light_module.get_light(light_id);
        const auto& shadow_address = m_shadow_addresses[snapshot.shadow_address];

        if (light.type == LIGHT_DIRECTIONAL)
        {
            if (light.direction != snapshot.direction)
            {
                vsm_directional_light_data light_data;
                light_data.light_direction = light.direction;

                const auto& clipmap = m_clipmaps[shadow_address.vsm_address];

                for (const auto& vsm : clipmap.vsms)
                {
                    if (vsm.camera_id == INVALID_RENDER_ID)
                    {
                        continue;
                    }

                    const auto& camera = camera_module.get_camera(vsm.camera_id);
                    light_data.camera_position = camera.position;
                    m_vsm_manager->set_vsm(vsm.vsm_id, light_data);
                }

                snapshot.direction = light.direction;
            }
        }
        else
        {
            if (light.position != snapshot.position || light.direction != snapshot.direction)
            {
                snapshot.direction = light.direction;
                snapshot.position = light.position;
            }
        }
    }

    camera_module.each_camera(
        [&](render_id camera_id)
        {
            const auto& camera = camera_module.get_camera(camera_id);

            if (camera.moved)
            {
                m_clipmaps.each(
                    [&](render_id clipmap_id, const clipmap_data& data)
                    {
                        vsm_directional_light_data light_data;
                        light_data.camera_position = camera.position;

                        auto& light_snapshot = m_lights[data.vsms[camera_id].light_id];
                        light_data.light_direction = light_snapshot.direction;

                        m_vsm_manager->set_vsm(data.vsms[camera_id].vsm_id, light_data);
                    });
            }
        });
}

void render_scene_shadow::update_shadow_addresses(gpu_buffer_uploader& uploader)
{
    m_shadow_addresses.upload(
        uploader,
        [](const shadow_address_data& data, shadow_address_data::fields& fields)
        {
            fields.set<shadow_address_data::field>({
                .data = vec2u{data.light_id, data.vsm_address},
            });
        });
}

void render_scene_shadow::update_clipmaps(gpu_buffer_uploader& uploader)
{
    m_clipmaps.upload(
        uploader,
        [](const clipmap_data& data, clipmap_data::fields& fields)
        {
            clipmap_data::field field;

            for (std::uint32_t i = 0; i < data.vsms.size(); ++i)
            {
                field.data[i] = data.vsms[i].vsm_id;
            }

            fields.set(field);
        });
}

void render_scene_shadow::update_invalidation(
    render_scene_context& context,
    gpu_buffer_uploader& uploader)
{
    auto& mesh_module = context.get_module<render_scene_mesh>();

    m_invalidation_regions.clear();

    for (const auto& region : mesh_module.get_invalidation_regions())
    {
        auto region_id = m_invalidation_regions.add();
        m_invalidation_regions[region_id].sphere = region;
    }

    m_invalidation_regions.upload(
        uploader,
        [](const invalidation_region& region, invalidation_region::fields& fields)
        {
            fields.set<invalidation_region::field>({
                .data =
                    {
                        region.sphere.center.x,
                        region.sphere.center.y,
                        region.sphere.center.z,
                        region.sphere.radius,
                    },
            });
        });
}
} // namespace violet