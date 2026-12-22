#include "virtual_shadow_map/vsm_manager.hpp"
#include "math/matrix.hpp"
#include "virtual_shadow_map/vsm_common.hpp"

namespace violet
{
vsm_manager::vsm_manager(bool enable_occlusion)
    : m_vsms(256)
{
    auto& device = render_device::instance();

    m_virtual_page_table = device.create_buffer(
        "VSM Virtual Page Table",
        {
            .size = sizeof(std::uint32_t) * MAX_VSM_COUNT * VSM_VIRTUAL_PAGE_TABLE_PAGE_COUNT,
            .flags = RHI_BUFFER_STORAGE | RHI_BUFFER_TRANSFER_DST,
        });

    m_physical_page_table = device.create_buffer(
        "VSM Physical Page Table",
        {
            .size = sizeof(vec4u) * VSM_PHYSICAL_PAGE_TABLE_PAGE_COUNT,
            .flags = RHI_BUFFER_STORAGE | RHI_BUFFER_TRANSFER_DST,
        });

    rhi_command* command = device.allocate_command();

    command->zero_buffer(m_virtual_page_table.get());
    command->zero_buffer(m_physical_page_table.get());

    device.execute_sync(command);

    rhi_texture_desc physical_shadow_map_desc = {
        .extent =
            {
                .width = VSM_PHYSICAL_RESOLUTION.x,
                .height = VSM_PHYSICAL_RESOLUTION.y,
                .depth = 1,
            },
        .format = RHI_FORMAT_R32_UINT,
        .flags = RHI_TEXTURE_STORAGE | RHI_TEXTURE_SHADER_RESOURCE,
        .level_count = 1,
        .layer_count = 2, // 0 is final, 1 is static
        .layout = RHI_TEXTURE_LAYOUT_GENERAL,
    };

    m_physical_shadow_map =
        device.create_texture("VSM Physical Shadow Map", physical_shadow_map_desc);

    if (enable_occlusion)
    {
        m_hzb = device.create_texture(
            "VSM HZB",
            {
                .extent =
                    {
                        .width = VSM_PHYSICAL_RESOLUTION.x / 2,
                        .height = VSM_PHYSICAL_RESOLUTION.y / 2,
                        .depth = 1,
                    },
                .format = RHI_FORMAT_R32_FLOAT,
                .flags = RHI_TEXTURE_STORAGE | RHI_TEXTURE_SHADER_RESOURCE,
                .level_count = static_cast<std::uint32_t>(
                    std::log2(VSM_PHYSICAL_RESOLUTION.x) -
                    std::log2(VSM_PHYSICAL_PAGE_TABLE_SIZE_X)),
                .layer_count = 1,
                .layout = RHI_TEXTURE_LAYOUT_SHADER_RESOURCE,
            });
    }

    m_shadow_render_parameter = device.create_parameter(shader::shadow_render);
    m_shadow_render_parameter->set_srv(0, m_vsms.get_buffer()->get_srv());
    m_shadow_render_parameter->set_srv(1, m_virtual_page_table->get_srv());
    m_shadow_render_parameter->set_uav(
        2,
        m_physical_shadow_map->get_uav(RHI_TEXTURE_DIMENSION_2D_ARRAY));
}

render_id vsm_manager::add_vsm(light_type light_type)
{
    render_id vsm_id = m_vsms.add(get_vsm_count(light_type));

    auto& vsm = m_vsms[vsm_id];
    vsm.light_type = light_type;
    m_vsms.mark_dirty(vsm_id);

    switch (light_type)
    {
    case LIGHT_DIRECTIONAL:
        m_directional_lights[vsm_id] = {};
        break;
    default:
        break;
    }

    return vsm_id;
}

void vsm_manager::remove_vsm(render_id vsm_id)
{
    switch (m_vsms[vsm_id].light_type)
    {
    case LIGHT_DIRECTIONAL:
        m_directional_lights.erase(vsm_id);
        break;
    default:
        break;
    }

    m_vsms.remove(vsm_id);
}

void vsm_manager::set_vsm(render_id vsm_id, const vsm_directional_light_data& light)
{
    assert(m_vsms[vsm_id].light_type == LIGHT_DIRECTIONAL);

    auto& light_data = m_directional_lights[vsm_id];
    if (light_data.light_direction == light.light_direction &&
        light_data.camera_position == light.camera_position)
    {
        return;
    }

    vec3f up = {0.0f, 1.0f, 0.0f};
    if (std::abs(vector::dot(up, light.light_direction)) > 0.99f)
    {
        up = {1.0f, 0.0f, 0.0f};
    }

    mat4f matrix_v = matrix::look_at({}, light.light_direction, up);

    vec3f center = matrix::mul(
        vec4f{light.camera_position.x, light.camera_position.y, light.camera_position.z, 1.0f},
        matrix_v);

    float cascade_radius = VSM_CLIPMAP_CASCADE_0_RADIUS;

    bool force_invalidate = light.light_direction != light_data.light_direction;
    light_data = light;

    std::uint32_t frame = render_device::instance().get_frame_count();

    std::uint32_t cascade_count = get_vsm_count(LIGHT_DIRECTIONAL);
    for (std::uint32_t cascade = 0; cascade < cascade_count; ++cascade, cascade_radius *= 2.0f)
    {
        auto& cascade_vsm = m_vsms[vsm_id + cascade];

        float cascade_page_size = cascade_radius * 2.0f / VSM_VIRTUAL_PAGE_TABLE_SIZE;

        vec2i page_coord = {
            static_cast<std::int32_t>(std::floor(center.x / cascade_page_size)),
            static_cast<std::int32_t>(std::floor(center.y / cascade_page_size)),
        };

        float view_z_radius = cascade_radius * 500.0f;
        bool view_z_dirty = center.z < cascade_vsm.view_z - (view_z_radius * 0.9f) ||
                            center.z > cascade_vsm.view_z + (view_z_radius * 0.9f);

        if (cascade_vsm.page_coord == page_coord && !view_z_dirty && !force_invalidate)
        {
            continue;
        }

        if (view_z_dirty)
        {
            cascade_vsm.view_z = center.z;
            cascade_vsm.cache_epoch = frame;
        }

        if (force_invalidate)
        {
            cascade_vsm.cache_epoch = frame;
        }

        cascade_vsm.matrix_v = matrix_v;
        cascade_vsm.matrix_v[3][0] = -cascade_page_size * static_cast<float>(page_coord.x);
        cascade_vsm.matrix_v[3][1] = -cascade_page_size * static_cast<float>(page_coord.y);

        cascade_vsm.matrix_p = matrix::orthographic(
            cascade_radius * 2.0f,
            cascade_radius * 2.0f,
            cascade_vsm.view_z + view_z_radius,
            cascade_vsm.view_z - view_z_radius);
        cascade_vsm.page_coord = page_coord;
        cascade_vsm.view_z_radius = view_z_radius;
        cascade_vsm.texel_size = cascade_radius * 2.0f / static_cast<float>(VSM_VIRTUAL_RESOLUTION);
        cascade_vsm.cascade_index = cascade;

        m_vsms.mark_dirty(vsm_id + cascade);
    }
}

void vsm_manager::upload(gpu_buffer_uploader& uploader)
{
    bool resize = m_vsms.upload(
        uploader,
        [](const vsm_data& data, vsm_data::fields& fields)
        {
            fields.set<vsm_data::field>({
                .matrix_v = data.matrix_v,
                .matrix_p =
                    {
                        data.matrix_p[0][0],
                        data.matrix_p[1][1],
                        data.matrix_p[2][2],
                        data.matrix_p[2][3],
                    },
                .matrix_vp = matrix::mul(data.matrix_v, data.matrix_p),
                .page_coord = data.page_coord,
                .cache_epoch = data.cache_epoch,
                .view_z_radius = data.view_z_radius,
                .texel_size = data.texel_size,
                .texel_size_inv = 1.0f / data.texel_size,
                .cascade_index = data.cascade_index,
            });
        });

    if (resize)
    {
        m_shadow_render_parameter->set_srv(0, m_vsms.get_buffer()->get_srv());
    }
}

constexpr std::uint32_t vsm_manager::get_vsm_count(light_type light_type)
{
    switch (light_type)
    {
    case LIGHT_DIRECTIONAL:
        return 16;
    default:
        return 0;
    }
}
} // namespace violet