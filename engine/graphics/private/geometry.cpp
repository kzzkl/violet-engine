#include "graphics/geometry.hpp"
#include "common/utility.hpp"
#include "distance_field/distance_field_manager.hpp"
#include "graphics/extensions/ray_tracing_extension.hpp"
#include "graphics/geometry_manager.hpp"

namespace violet
{
geometry::geometry() = default;

geometry::~geometry()
{
    auto& device = render_device::instance();

    if (m_sdf != nullptr && m_sdf->m_distance_field_id != INVALID_RENDER_ID)
    {
        device.get_distance_field_manager()->remove_distance_field(m_sdf->m_distance_field_id);
    }

    auto* geometry_manager = device.get_geometry_manager();

    for (auto& section_id : m_section_ids)
    {
        geometry_manager->remove_section(section_id);
    }

    geometry_manager->remove_geometry(m_geometry_id);
}

void geometry::initialize(const geometry_builder& builder, const geometry_builder& proxy_builder)
{
    assert(m_sections.empty() && !builder.m_sections.empty());

    m_flags = builder.m_flags;

    auto& device = render_device::instance();
    auto* geometry_manager = device.get_geometry_manager();

    m_geometry_id = geometry_manager->add_geometry(this);

    m_source = builder.m_source;

    if (proxy_builder)
    {
        assert(builder.m_sections.size() == proxy_builder.m_sections.size());

        m_proxy = std::make_unique<geometry>();
        m_proxy->initialize(proxy_builder);
        m_proxy->m_proxy_source = this;
    }

    if (is_clustered())
    {
        initialize_cluster(builder);
    }
    else
    {
        initialize_mesh(builder);
    }

    m_sections = builder.m_sections;

    if (!is_clustered())
    {
        auto positions = get_positions();
        auto indexes = get_indexes();

        std::vector<vec3f> points;

        for (auto& section : m_sections)
        {
            if (section.bounding_box && section.bounding_sphere)
            {
                continue;
            }

            points.clear();
            points.reserve(section.index_count);

            for (std::size_t i = 0; i < section.index_count; ++i)
            {
                points.push_back(
                    positions[indexes[section.index_offset + i] + section.vertex_offset]);
            }

            if (!section.bounding_box)
            {
                section.bounding_box = box::create(points);
            }

            if (!section.bounding_sphere)
            {
                section.bounding_sphere = sphere::create(points);
            }
        }
    }

    mark_dirty(DIRTY_FLAG_SECTION);

    m_section_ids.clear();
    m_section_ids.resize(m_sections.size(), INVALID_RENDER_ID);

    if (m_flags & GEOMETRY_FLAG_SDF)
    {
        m_sdf = std::make_unique<geometry_sdf>();
    }

    if ((m_flags & GEOMETRY_FLAG_BLAS) && device.has_extension<ray_tracing_extension>())
    {
        m_blas = std::make_unique<geometry_blas>();
        mark_dirty(DIRTY_FLAG_BLAS);
    }

    if (m_flags & GEOMETRY_FLAG_MORPH)
    {
        m_morph = std::make_unique<geometry_morph>();
    }
}

void geometry::set_positions(std::span<const vec3f> positions)
{
    set_attribute(GEOMETRY_ATTRIBUTE_POSITION, positions.data(), positions.size() * sizeof(vec3f));
}

std::span<const vec3f> geometry::get_positions() const noexcept
{
    return get_attribute<vec3f>(GEOMETRY_ATTRIBUTE_POSITION);
}

void geometry::set_normals(std::span<const vec3f> normals)
{
    set_attribute(GEOMETRY_ATTRIBUTE_NORMAL, normals.data(), normals.size() * sizeof(vec3f));
}

std::span<const vec3f> geometry::get_normals() const noexcept
{
    return get_attribute<vec3f>(GEOMETRY_ATTRIBUTE_NORMAL);
}

void geometry::set_tangents(std::span<const vec4f> tangents)
{
    set_attribute(GEOMETRY_ATTRIBUTE_TANGENT, tangents.data(), tangents.size() * sizeof(vec4f));
}

std::span<const vec4f> geometry::get_tangents() const noexcept
{
    return get_attribute<vec4f>(GEOMETRY_ATTRIBUTE_TANGENT);
}

void geometry::set_uvs(std::span<const vec2f> uv)
{
    set_attribute(GEOMETRY_ATTRIBUTE_UV, uv.data(), uv.size() * sizeof(vec2f));
}

std::span<const vec2f> geometry::get_uvs() const noexcept
{
    return get_attribute<vec2f>(GEOMETRY_ATTRIBUTE_UV);
}

void geometry::set_indexes(std::span<const std::uint32_t> indexes)
{
    set_attribute(GEOMETRY_ATTRIBUTE_INDEX, indexes.data(), indexes.size() * sizeof(std::uint32_t));
}

std::span<const std::uint32_t> geometry::get_indexes() const noexcept
{
    return get_attribute<std::uint32_t>(GEOMETRY_ATTRIBUTE_INDEX);
}

void geometry::set_additional_buffer(
    std::string_view name,
    const void* data,
    std::size_t size,
    rhi_buffer_flags flags)
{
    std::string str(name);

    m_additional_buffers.insert_or_assign(
        str,
        render_device::instance().create_buffer(
            "Geometry " + str,
            {
                .data = data,
                .size = size,
                .flags = flags,
            }));
}

rhi_buffer* geometry::get_additional_buffer(std::string_view name) const
{
    auto iter = m_additional_buffers.find(name);
    return iter == m_additional_buffers.end() ? nullptr : iter->second.get();
}

void geometry::update()
{
    if (m_dirty_flags == DIRTY_FLAG_NONE)
    {
        return;
    }

    if (m_dirty_flags & DIRTY_FLAG_BUFFER)
    {
        update_buffer();
    }

    if (m_dirty_flags & DIRTY_FLAG_SECTION)
    {
        update_section();
    }

    if (m_dirty_flags & DIRTY_FLAG_DISTANCE_FIELD)
    {
        update_distance_field();
    }

    if (m_dirty_flags & DIRTY_FLAG_BLAS)
    {
        auto& device = render_device::instance();
        auto* geometry_manager = device.get_geometry_manager();
        geometry_manager->mark_blas_dirty(m_geometry_id);
    }

    m_dirty_flags = DIRTY_FLAG_NONE;
}

void geometry::update_blas(rhi_command* command)
{
    assert(m_blas != nullptr);

    auto& device = render_device::instance();
    auto* geometry_manager = device.get_geometry_manager();

    std::vector<rhi_acceleration_structure_desc::section> sections(m_sections.size());
    std::ranges::transform(
        m_sections,
        sections.begin(),
        [](const geometry_section& section)
        {
            return rhi_acceleration_structure_desc::section{
                .vertex_offset = section.vertex_offset,
                .index_offset = section.index_offset,
                .index_count = section.index_count,
            };
        });

    std::size_t vertex_buffer_offset = geometry_manager->get_vertex_buffer_offset(m_geometry_id);
    std::size_t index_buffer_offset = geometry_manager->get_index_buffer_offset(m_geometry_id);

    m_blas->m_blas = device.create_acceleration_structure(
        {
            .type = RHI_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL,
            .flags = RHI_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE,
            .geometry_type = RHI_GEOMETRY_TYPE_TRIANGLES,
            .triangles =
                {
                    .vertex_format = RHI_FORMAT_R32G32B32_FLOAT,
                    .vertex_count = m_vertex_count,
                    .vertex_buffer = geometry_manager->get_vertex_buffer(m_geometry_id),
                    .vertex_buffer_offset = vertex_buffer_offset,
                    .index_size = sizeof(std::uint32_t),
                    .index_buffer = geometry_manager->get_index_buffer(m_geometry_id),
                    .index_buffer_offset = index_buffer_offset,
                    .sections = sections.data(),
                    .section_count = static_cast<std::uint32_t>(sections.size()),
                },
        },
        command);
}

void geometry::initialize_mesh(const geometry_builder& builder)
{
    m_vertex_size = 0;
    m_index_size = 0;

    m_vertex_count = builder.m_vertex_count;
    m_index_count = builder.m_index_count;

    for (std::uint32_t i = 0; i < builder.m_attributes.size(); ++i)
    {
        if (builder.m_attributes[i].stride == 0)
        {
            continue;
        }

        m_attributes[i].stride = builder.m_attributes[i].stride;

        std::uint32_t attribute_size = 0;

        if (i != GEOMETRY_ATTRIBUTE_INDEX)
        {
            m_attributes[i].offset = m_vertex_size;

            attribute_size = builder.m_attributes[i].stride * m_vertex_count;

            m_vertex_size += attribute_size;
            m_vertex_size = align_up(m_vertex_size, 16);
        }
        else
        {
            m_attributes[i].offset = m_index_size;

            attribute_size = builder.m_attributes[i].stride * m_index_count;

            m_index_size += attribute_size;
            m_index_size = align_up(m_index_size, 4);
        }

        if (!builder.m_attributes[i].shared)
        {
            assert(attribute_size != 0);

            m_attributes[i].data.resize(attribute_size);
            mark_dirty(DIRTY_FLAG_BUFFER);

            if (builder.m_attributes[i].data != nullptr)
            {
                std::memcpy(
                    m_attributes[i].data.data(),
                    builder.m_attributes[i].data,
                    attribute_size);
            }

            m_attributes[i].shared = false;
            m_attribute_dirty_flags[i] = true;
        }
        else
        {
            m_attributes[i].shared = true;
        }
    }
}

void geometry::initialize_cluster(const geometry_builder& builder)
{
    m_cluster_data = builder.m_cluster_data;
    mark_dirty(DIRTY_FLAG_BUFFER);
}

void geometry::set_attribute(geometry_attribute_type type, const void* data, std::size_t size)
{
    assert(!is_clustered());

    auto& attribute = m_attributes[type];

    assert(attribute.data.size() >= size);

    std::memcpy(attribute.data.data(), data, size);

    m_attribute_dirty_flags[type] = true;

    mark_dirty(DIRTY_FLAG_BUFFER);
}

void geometry::update_buffer()
{
    auto* geometry_manager = render_device::instance().get_geometry_manager();

    if (is_clustered())
    {
        geometry_manager->add_attribute(
            m_geometry_id,
            GEOMETRY_BUFFER_CLUSTER_STREAM,
            static_cast<std::uint32_t>(m_cluster_data.size()));

        geometry_manager->set_attribute(
            m_geometry_id,
            GEOMETRY_BUFFER_CLUSTER_STREAM,
            m_cluster_data.data(),
            static_cast<std::uint32_t>(m_cluster_data.size()),
            0);
    }
    else
    {
        geometry_manager->add_attribute(m_geometry_id, GEOMETRY_BUFFER_MESH_VERTEX, m_vertex_size);
        geometry_manager->add_attribute(m_geometry_id, GEOMETRY_BUFFER_MESH_INDEX, m_index_size);

        for (std::size_t i = 0; i < m_attributes.size(); ++i)
        {
            auto& attribute = m_attributes[i];

            if (!m_attribute_dirty_flags[i])
            {
                continue;
            }

            auto attribute_type = static_cast<geometry_attribute_type>(i);

            geometry_buffer_type buffer_type;

            if (attribute_type == GEOMETRY_ATTRIBUTE_INDEX)
            {
                buffer_type = GEOMETRY_BUFFER_MESH_INDEX;
            }
            else
            {
                buffer_type =
                    is_clustered() ? GEOMETRY_BUFFER_CLUSTER_STREAM : GEOMETRY_BUFFER_MESH_VERTEX;
            }

            if (m_source == nullptr)
            {
                geometry_manager->set_attribute(
                    m_geometry_id,
                    buffer_type,
                    attribute.data.data(),
                    static_cast<std::uint32_t>(attribute.data.size()),
                    get_attribute_buffer_offset(attribute_type));
            }

            m_attribute_dirty_flags[i] = false;
        }
    }
}

void geometry::update_section()
{
    auto* geometry_manager = render_device::instance().get_geometry_manager();

    for (std::uint32_t i = 0; i < m_sections.size(); ++i)
    {
        if (m_section_ids[i] == INVALID_RENDER_ID)
        {
            m_section_ids[i] = geometry_manager->add_section(m_geometry_id, i);
        }
    }
}

void geometry::update_distance_field()
{
    assert(m_sdf != nullptr && m_sdf->m_distance_field_id == INVALID_RENDER_ID);

    auto* distance_field_manager = render_device::instance().get_distance_field_manager();
    m_sdf->m_distance_field_id =
        distance_field_manager->add_distance_field(m_sdf->m_distance_field);

    std::vector<std::uint32_t>{}.swap(m_sdf->m_distance_field.brick_table);
    std::vector<std::uint8_t>{}.swap(m_sdf->m_distance_field.brick_data);
}

void geometry::mark_dirty(dirty_flags dirty_flags)
{
    if (dirty_flags == DIRTY_FLAG_NONE)
    {
        return;
    }

    if (m_dirty_flags == DIRTY_FLAG_NONE)
    {
        render_device::instance().get_geometry_manager()->mark_geometry_dirty(m_geometry_id);
    }

    m_dirty_flags |= dirty_flags;
}
} // namespace violet