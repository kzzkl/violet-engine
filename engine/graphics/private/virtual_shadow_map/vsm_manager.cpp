#include "virtual_shadow_map/vsm_manager.hpp"
#include "math/matrix.hpp"
#include "virtual_shadow_map/vsm_common.hpp"

namespace violet
{
namespace
{
struct vsm_clear_page_table_cs : public shader_cs
{
    static constexpr std::string_view path =
        "assets/shaders/virtual_shadow_map/clear_page_table.hlsl";

    struct constant_data
    {
        std::uint32_t vsm_list;
        std::uint32_t vsm_buffer;
        std::uint32_t virtual_page_table;
        std::uint32_t render_coarse_page;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};

struct vsm_mark_cache_dirty_pages_cs : public shader_cs
{
    static constexpr std::string_view path =
        "assets/shaders/virtual_shadow_map/mark_cache_dirty_pages.hlsl";

    struct constant_data
    {
        std::uint32_t vsm_buffer;
        std::uint32_t physical_page_table;
        std::uint32_t invalidation_regions;
        std::uint32_t invalidation_region_count;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};

struct vsm_mark_resident_pages_cs : public shader_cs
{
    static constexpr std::string_view path =
        "assets/shaders/virtual_shadow_map/mark_resident_pages.hlsl";

    struct constant_data
    {
        std::uint32_t virtual_page_table;
        std::uint32_t physical_page_table;
        std::uint32_t vsm_buffer;
        std::uint32_t frame;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};
} // namespace

vsm_manager::vsm_manager(bool enable_coarse_page, bool enable_occlusion)
    : m_vsms(256),
      m_enable_coarse_page(enable_coarse_page)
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

    struct lru_state_data
    {
        std::uint32_t head;
        std::uint32_t tail;
    };

    m_lru_state = device.create_buffer(
        "VSM LRU State",
        {
            .size = sizeof(lru_state_data) * 2,
            .flags = RHI_BUFFER_STORAGE | RHI_BUFFER_TRANSFER_DST,
        });

    m_lru_buffer = device.create_buffer(
        "VSM LRU",
        {
            .size = sizeof(std::uint32_t) * VSM_PHYSICAL_PAGE_TABLE_PAGE_COUNT * 2,
            .flags = RHI_BUFFER_STORAGE,
        });

    command->zero_buffer(m_lru_state.get());

    device.execute_sync(command);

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

    m_vsm_count_changed = true;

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

    m_vsm_count_changed = true;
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

void vsm_manager::add_invalidation_region(const sphere3f& region)
{
    auto region_id = m_invalidation_regions.add();
    m_invalidation_regions[region_id].sphere = region;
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

    if (m_vsm_count_changed)
    {
        std::vector<std::uint32_t> vsm_ids;
        m_vsms.each(
            [&](render_id vsm_id, const vsm_data& data)
            {
                vsm_ids.push_back(vsm_id);
            });

        if (!vsm_ids.empty())
        {
            if (m_vsm_ids == nullptr ||
                m_vsm_ids->get_size() < vsm_ids.size() * sizeof(std::uint32_t))
            {
                m_vsm_ids = render_device::instance().create_buffer(
                    "VSM IDs",
                    {
                        .size =
                            math::next_power_of_two(static_cast<std::uint32_t>(vsm_ids.size())) *
                            sizeof(std::uint32_t),
                        .flags = RHI_BUFFER_STORAGE | RHI_BUFFER_TRANSFER_DST,
                    });
            }

            uploader.upload(
                m_vsm_ids.get(),
                vsm_ids.data(),
                vsm_ids.size() * sizeof(std::uint32_t),
                {
                    .size = vsm_ids.size() * sizeof(std::uint32_t),
                },
                RHI_PIPELINE_STAGE_COMPUTE,
                RHI_ACCESS_SHADER_READ);
        }

        m_vsm_count_changed = false;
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

    m_invalidation_region_count = m_invalidation_regions.get_size();
    m_invalidation_regions.clear();
}

void vsm_manager::update(render_graph& graph)
{
    if (m_vsms.get_size() == 0)
    {
        return;
    }

    rdg_buffer* vsm_list = graph.add_buffer("VSM List", m_vsm_ids.get());
    rdg_buffer* vsm_buffer = graph.add_buffer("VSM Buffer", m_vsms.get_buffer());

    rdg_buffer* virtual_page_table =
        graph.add_buffer("VSM Virtual Page Table", m_virtual_page_table.get());
    rdg_buffer* physical_page_table =
        graph.add_buffer("VSM Physical Page Table", m_physical_page_table.get());

    rdg_buffer* invalidation_regions =
        graph.add_buffer("VSM Invalidation Regions", m_invalidation_regions.get_buffer());

    struct clear_pass_data
    {
        rdg_buffer_srv vsm_list;
        rdg_buffer_srv vsm_buffer;
        rdg_buffer_uav virtual_page_table;

        std::uint32_t vsm_count;
        bool render_coarse_page;
    };

    graph.add_pass<clear_pass_data>(
        "VSM Clear Page Table",
        RDG_PASS_COMPUTE,
        [&](clear_pass_data& data, rdg_pass& pass)
        {
            data.vsm_list = pass.add_buffer_srv(vsm_list, RHI_PIPELINE_STAGE_COMPUTE);
            data.vsm_buffer = pass.add_buffer_srv(vsm_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.virtual_page_table =
                pass.add_buffer_uav(virtual_page_table, RHI_PIPELINE_STAGE_COMPUTE);

            data.vsm_count = m_vsms.get_size();
            data.render_coarse_page = m_enable_coarse_page;
        },
        [](const clear_pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline({
                .compute_shader = device.get_shader<vsm_clear_page_table_cs>(),
            });

            command.set_constant(
                vsm_clear_page_table_cs::constant_data{
                    .vsm_list = data.vsm_list.get_bindless(),
                    .vsm_buffer = data.vsm_buffer.get_bindless(),
                    .virtual_page_table = data.virtual_page_table.get_bindless(),
                    .render_coarse_page = data.render_coarse_page ? 1u : 0u,
                });

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);

            command.dispatch(8, 8, data.vsm_count);
        });

    struct invalidation_pass_data
    {
        rdg_buffer_srv vsm_buffer;
        rdg_buffer_uav physical_page_table;
        rdg_buffer_srv invalidation_regions;
        std::uint32_t invalidation_region_count;
    };

    if (m_invalidation_region_count != 0)
    {
        graph.add_pass<invalidation_pass_data>(
            "VSM Invalidation",
            RDG_PASS_COMPUTE,
            [&](invalidation_pass_data& data, rdg_pass& pass)
            {
                data.vsm_buffer = pass.add_buffer_srv(vsm_buffer, RHI_PIPELINE_STAGE_COMPUTE);
                data.physical_page_table =
                    pass.add_buffer_uav(physical_page_table, RHI_PIPELINE_STAGE_COMPUTE);
                data.invalidation_regions =
                    pass.add_buffer_srv(invalidation_regions, RHI_PIPELINE_STAGE_COMPUTE);
                data.invalidation_region_count = m_invalidation_region_count;
            },
            [](const invalidation_pass_data& data, rdg_command& command)
            {
                auto& device = render_device::instance();

                command.set_pipeline({
                    .compute_shader = device.get_shader<vsm_mark_cache_dirty_pages_cs>(),
                });

                command.set_constant(
                    vsm_mark_cache_dirty_pages_cs::constant_data{
                        .vsm_buffer = data.vsm_buffer.get_bindless(),
                        .physical_page_table = data.physical_page_table.get_bindless(),
                        .invalidation_regions = data.invalidation_regions.get_bindless(),
                        .invalidation_region_count = data.invalidation_region_count,
                    });

                command.set_parameter(0, RDG_PARAMETER_BINDLESS);

                command.dispatch_1d(VSM_PHYSICAL_PAGE_TABLE_PAGE_COUNT);
            });
    }

    struct mark_resident_pass_data
    {
        rdg_buffer_uav virtual_page_table;
        rdg_buffer_uav physical_page_table;
        rdg_buffer_srv vsm_buffer;
    };

    graph.add_pass<mark_resident_pass_data>(
        "VSM Mark Resident Pages",
        RDG_PASS_COMPUTE,
        [&](mark_resident_pass_data& data, rdg_pass& pass)
        {
            data.virtual_page_table =
                pass.add_buffer_uav(virtual_page_table, RHI_PIPELINE_STAGE_COMPUTE);
            data.physical_page_table =
                pass.add_buffer_uav(physical_page_table, RHI_PIPELINE_STAGE_COMPUTE);
            data.vsm_buffer = pass.add_buffer_srv(vsm_buffer, RHI_PIPELINE_STAGE_COMPUTE);
        },
        [](const mark_resident_pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline({
                .compute_shader = device.get_shader<vsm_mark_resident_pages_cs>(),
            });

            command.set_constant(
                vsm_mark_resident_pages_cs::constant_data{
                    .virtual_page_table = data.virtual_page_table.get_bindless(),
                    .physical_page_table = data.physical_page_table.get_bindless(),
                    .vsm_buffer = data.vsm_buffer.get_bindless(),
                    .frame = device.get_frame_count(),
                });

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);

            command.dispatch_1d(VSM_PHYSICAL_PAGE_TABLE_PAGE_COUNT);
        });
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