#pragma once

#include "common/container.hpp"
#include "graphics/cluster.hpp"
#include "graphics/distance_field/distance_field.hpp"
#include "graphics/graphics_commom.hpp"
#include "graphics/morph_target.hpp"
#include "graphics/render_device.hpp"
#include <array>

namespace violet
{
using geometry_id = render_version_id;
static constexpr geometry_id INVALID_GEOMETRY_ID = {};

using section_id = render_id;

enum geometry_attribute_type
{
    GEOMETRY_ATTRIBUTE_POSITION,
    GEOMETRY_ATTRIBUTE_NORMAL,
    GEOMETRY_ATTRIBUTE_TANGENT,
    GEOMETRY_ATTRIBUTE_UV,
    GEOMETRY_ATTRIBUTE_CUSTOM_0,
    GEOMETRY_ATTRIBUTE_CUSTOM_1,
    GEOMETRY_ATTRIBUTE_CUSTOM_2,
    GEOMETRY_ATTRIBUTE_CUSTOM_3,
    GEOMETRY_ATTRIBUTE_INDEX,
    GEOMETRY_ATTRIBUTE_COUNT,
};
static constexpr std::size_t MAX_CUSTOM_ATTRIBUTE_COUNT = 4;

enum geometry_flag
{
    GEOMETRY_FLAG_NONE = 0,
    GEOMETRY_FLAG_CLUSTERED = 1 << 0,
    GEOMETRY_FLAG_SDF = 1 << 1,
    GEOMETRY_FLAG_BLAS = 1 << 2,
    GEOMETRY_FLAG_MORPH = 1 << 3,
    GEOMETRY_FLAG_STREAMING = 1 << 4,
    GEOMETRY_FLAG_FORCE_OPAQUE = 1 << 5,
};
using geometry_flags = std::uint32_t;

struct geometry_section
{
    std::uint32_t vertex_offset;
    std::uint32_t index_offset;
    std::uint32_t index_count;

    std::vector<cluster> clusters;
    std::vector<cluster_node> cluster_nodes;

    box3f bounding_box;
    sphere3f bounding_sphere;
};

struct geometry_attribute_desc
{
    const void* data{nullptr};
    std::uint32_t stride{0};

    bool shared{false};
};

class geometry;

class geometry_builder
{
public:
    geometry_builder& add_flags(geometry_flags flags)
    {
        m_flags |= flags;
        return *this;
    }

    geometry_builder& set_vertex_count(std::size_t vertex_count)
    {
        m_vertex_count = static_cast<std::uint32_t>(vertex_count);
        return *this;
    }

    geometry_builder& set_index_count(std::size_t index_count)
    {
        m_index_count = static_cast<std::uint32_t>(index_count);
        return *this;
    }

    template <std::ranges::contiguous_range R>
    geometry_builder& set_positions(R&& positions)
    {
        return set_attribute(GEOMETRY_ATTRIBUTE_POSITION, positions);
    }

    geometry_builder& set_position_stride(std::size_t stride)
    {
        return set_attribute_stride(GEOMETRY_ATTRIBUTE_POSITION, stride);
    }

    geometry_builder& set_positions_shared()
    {
        return set_attribute_shared(GEOMETRY_ATTRIBUTE_POSITION);
    }

    template <std::ranges::contiguous_range R>
    geometry_builder& set_normals(R&& normals)
    {
        return set_attribute(GEOMETRY_ATTRIBUTE_NORMAL, normals);
    }

    geometry_builder& set_normal_stride(std::size_t stride)
    {
        return set_attribute_stride(GEOMETRY_ATTRIBUTE_NORMAL, stride);
    }

    geometry_builder& set_normals_shared()
    {
        return set_attribute_shared(GEOMETRY_ATTRIBUTE_NORMAL);
    }

    template <std::ranges::contiguous_range R>
    geometry_builder& set_tangents(R&& tangents)
    {
        return set_attribute(GEOMETRY_ATTRIBUTE_TANGENT, tangents);
    }

    geometry_builder& set_tangent_stride(std::size_t stride)
    {
        return set_attribute_stride(GEOMETRY_ATTRIBUTE_TANGENT, stride);
    }

    geometry_builder& set_tangents_shared()
    {
        return set_attribute_shared(GEOMETRY_ATTRIBUTE_TANGENT);
    }

    template <std::ranges::contiguous_range R>
    geometry_builder& set_uvs(R&& uvs)
    {
        return set_attribute(GEOMETRY_ATTRIBUTE_UV, uvs);
    }

    geometry_builder& set_uv_stride(std::size_t stride)
    {
        return set_attribute_stride(GEOMETRY_ATTRIBUTE_UV, stride);
    }

    geometry_builder& set_uvs_shared()
    {
        return set_attribute_shared(GEOMETRY_ATTRIBUTE_UV);
    }

    template <std::ranges::contiguous_range R>
    geometry_builder& set_custom(std::size_t index, R&& attribute)
    {
        return set_attribute(
            static_cast<geometry_attribute_type>(GEOMETRY_ATTRIBUTE_CUSTOM_0 + index),
            attribute);
    }

    geometry_builder& set_custom_stride(std::size_t index, std::size_t stride)
    {
        return set_attribute_stride(
            static_cast<geometry_attribute_type>(GEOMETRY_ATTRIBUTE_CUSTOM_0 + index),
            stride);
    }

    geometry_builder& set_custom_shared(std::size_t index)
    {
        return set_attribute_shared(
            static_cast<geometry_attribute_type>(GEOMETRY_ATTRIBUTE_CUSTOM_0 + index));
    }

    template <std::ranges::contiguous_range R>
    geometry_builder& set_indexes(R&& indexes)
    {
        return set_attribute(GEOMETRY_ATTRIBUTE_INDEX, indexes);
    }

    geometry_builder& set_index_stride(std::size_t stride)
    {
        return set_attribute_stride(GEOMETRY_ATTRIBUTE_INDEX, stride);
    }

    template <std::ranges::contiguous_range R>
    geometry_builder& set_attribute(geometry_attribute_type type, R&& attribute)
    {
        using T = std::remove_cvref_t<decltype(*attribute.data())>;

        m_attributes[type] = {
            .data = attribute.data(),
            .stride = static_cast<std::uint32_t>(sizeof(T)),
        };

        if (type == GEOMETRY_ATTRIBUTE_INDEX)
        {
            m_index_count = static_cast<std::uint32_t>(attribute.size());
        }
        else if (type == GEOMETRY_ATTRIBUTE_POSITION)
        {
            m_vertex_count = static_cast<std::uint32_t>(attribute.size());
        }

        return *this;
    }

    geometry_builder& set_attribute_stride(geometry_attribute_type type, std::size_t stride)
    {
        m_attributes[type].stride = static_cast<std::uint32_t>(stride);
        return *this;
    }

    geometry_builder& set_attribute_shared(geometry_attribute_type type)
    {
        m_attributes[type] = {
            .shared = true,
        };

        return *this;
    }

    geometry_builder& set_source(geometry* source)
    {
        m_source = source;
        return *this;
    }

    geometry_builder& set_cluster_data(std::span<const std::byte> cluster_data)
    {
        m_cluster_data = std::vector<std::byte>(cluster_data.begin(), cluster_data.end());
        return *this;
    }

    geometry_builder& add_section(const geometry_section& section)
    {
        m_sections.emplace_back(section);
        return *this;
    }

    geometry_builder& add_sections(std::span<const geometry_section> sections)
    {
        m_sections.insert(m_sections.end(), sections.begin(), sections.end());
        return *this;
    }

    geometry_builder& reserve_sections(std::size_t capacity)
    {
        m_sections.reserve(capacity);
        return *this;
    }

    operator bool() const noexcept
    {
        return !m_sections.empty();
    }

private:
    geometry_flags m_flags{GEOMETRY_FLAG_NONE};

    std::uint32_t m_vertex_count{0};
    std::uint32_t m_index_count{0};

    std::array<geometry_attribute_desc, GEOMETRY_ATTRIBUTE_COUNT> m_attributes;
    geometry* m_source{nullptr};

    std::vector<std::byte> m_cluster_data;

    std::vector<geometry_section> m_sections;

    friend class geometry;
};

class geometry_sdf
{
public:
    void set_distance_field(const distance_field& distance_field)
    {
        m_distance_field = distance_field;
    }

    box3f get_volume_bounds() const noexcept
    {
        return m_distance_field.volume_bounds;
    }

    render_id get_id() const noexcept
    {
        return m_distance_field_id;
    }

private:
    distance_field m_distance_field;
    render_id m_distance_field_id{INVALID_RENDER_ID};

    friend class geometry;
};

class geometry_blas
{
public:
    rhi_acceleration_structure* get_blas() const noexcept
    {
        return m_blas.get();
    }

private:
    rhi_ptr<rhi_acceleration_structure> m_blas;

    friend class geometry;
};

class geometry_morph
{
public:
    void add_morph_target(std::string_view name, const std::vector<morph_element>& elements)
    {
        if (m_morph_target_buffer == nullptr)
        {
            m_morph_target_buffer = std::make_unique<morph_target_buffer>();
        }

        m_morph_name_to_index.insert_or_assign(
            std::string(name),
            m_morph_target_buffer->get_morph_target_count());

        m_morph_target_buffer->add_morph_target(elements);
    }

    std::size_t get_morph_target_count() const noexcept
    {
        return m_morph_target_buffer == nullptr ? 0 :
                                                  m_morph_target_buffer->get_morph_target_count();
    }

    std::size_t get_morph_index(std::string_view name) const
    {
        auto iter = m_morph_name_to_index.find(name);
        if (iter == m_morph_name_to_index.end())
        {
            throw std::runtime_error("Morph target not found.");
        }

        return iter->second;
    }

    morph_target_buffer* get_morph_target_buffer() const noexcept
    {
        return m_morph_target_buffer.get();
    }

private:
    string_map<std::size_t> m_morph_name_to_index;
    std::unique_ptr<morph_target_buffer> m_morph_target_buffer;
};

struct geometry_attribute
{
    std::vector<std::uint8_t> data;

    std::uint32_t stride{0};
    std::uint32_t offset{0};
    bool shared{false};
};

class geometry
{
public:
    geometry();
    geometry(const geometry&) = delete;
    virtual ~geometry();

    geometry& operator=(const geometry&) = delete;

    void initialize(const geometry_builder& builder, const geometry_builder& proxy_builder = {});

    void set_positions(std::span<const vec3f> positions);
    std::span<const vec3f> get_positions() const noexcept;

    void set_normals(std::span<const vec3f> normals);
    std::span<const vec3f> get_normals() const noexcept;

    void set_tangents(std::span<const vec4f> tangents);
    std::span<const vec4f> get_tangents() const noexcept;

    void set_uvs(std::span<const vec2f> uvs);
    std::span<const vec2f> get_uvs() const noexcept;

    template <std::ranges::contiguous_range R>
    void set_custom(std::size_t index, R&& attribute)
    {
        using type = decltype(*attribute.data());

        set_attribute(
            static_cast<geometry_attribute_type>(GEOMETRY_ATTRIBUTE_CUSTOM_0 + index),
            attribute.data(),
            attribute.size() * sizeof(type));
    }

    void set_indexes(std::span<const std::uint32_t> indexes);
    std::span<const std::uint32_t> get_indexes() const noexcept;

    std::uint32_t get_vertex_count() const noexcept
    {
        return m_vertex_count;
    }

    std::uint32_t get_index_count() const noexcept
    {
        return m_index_count;
    }

    const geometry_section& get_section(std::uint32_t section_index) const noexcept
    {
        return m_sections[section_index];
    }

    const std::vector<geometry_section>& get_sections() const noexcept
    {
        return m_sections;
    }

    std::uint32_t get_section_count() const noexcept
    {
        return static_cast<std::uint32_t>(m_sections.size());
    }

    void set_additional_buffer(
        std::string_view name,
        const void* data,
        std::size_t size,
        rhi_buffer_flags flags);

    rhi_buffer* get_additional_buffer(std::string_view name) const;

    template <typename F>
    void patch_sdf(F&& fn)
    {
        if (m_sdf != nullptr)
        {
            fn(*m_sdf);
            mark_dirty(DIRTY_FLAG_DISTANCE_FIELD);
        }
    }

    const geometry_sdf* get_sdf() const noexcept
    {
        return m_sdf.get();
    }

    const geometry_blas* get_blas() const noexcept
    {
        return m_blas.get();
    }

    template <typename F>
    void patch_morph(F&& fn)
    {
        if (m_morph != nullptr)
        {
            fn(*m_morph);
        }
    }

    geometry_morph* get_morph() const noexcept
    {
        return m_morph.get();
    }

    geometry_id get_geometry_id() const noexcept
    {
        return m_geometry_id;
    }

    section_id get_section_id(std::uint32_t section_index) const
    {
        return m_section_ids[section_index];
    }

    std::uint32_t get_attribute_buffer_offset(geometry_attribute_type type) const
    {
        return m_attributes[type].offset;
    }

    std::uint32_t get_attribute_buffer_offset(
        geometry_attribute_type type,
        std::uint32_t section_index) const
    {
        const auto& section = m_sections[section_index];

        std::uint32_t section_offset =
            type == GEOMETRY_ATTRIBUTE_INDEX ? section.index_offset : section.vertex_offset;

        return m_attributes[type].offset + (section_offset * m_attributes[type].stride);
    }

    void update();
    void update_blas(rhi_command* command);

    bool is_clustered() const noexcept
    {
        return m_flags & GEOMETRY_FLAG_CLUSTERED;
    }

    bool is_force_opaque() const noexcept
    {
        return m_flags & GEOMETRY_FLAG_FORCE_OPAQUE;
    }

    bool has_attribute(geometry_attribute_type type) const
    {
        return m_attributes[type].stride != 0;
    }

    bool is_attribute_shared(geometry_attribute_type type) const
    {
        return m_attributes[type].shared;
    }

    geometry* get_source() const noexcept
    {
        return m_source;
    }

    geometry* get_proxy() const noexcept
    {
        return m_proxy.get();
    }

    geometry* get_proxy_source() const noexcept
    {
        return m_proxy_source;
    }

private:
    enum dirty_flag
    {
        DIRTY_FLAG_NONE = 0,
        DIRTY_FLAG_BUFFER = 1 << 0,
        DIRTY_FLAG_SECTION = 1 << 1,
        DIRTY_FLAG_DISTANCE_FIELD = 1 << 2,
        DIRTY_FLAG_BLAS = 1 << 3,
    };
    using dirty_flags = std::uint32_t;

    void initialize_mesh(const geometry_builder& builder);
    void initialize_cluster(const geometry_builder& builder);

    void set_attribute(geometry_attribute_type type, const void* data, std::size_t size);

    template <typename T>
    std::span<const T> get_attribute(geometry_attribute_type type) const
    {
        const auto& attribute = m_attributes[type];
        assert(attribute.stride == sizeof(T));

        if (attribute.data.empty() && m_source != nullptr)
        {
            return m_source->get_attribute<T>(type);
        }

        return {
            reinterpret_cast<const T*>(attribute.data.data()),
            type == GEOMETRY_ATTRIBUTE_INDEX ? m_index_count : m_vertex_count,
        };
    }

    std::size_t get_buffer_size(geometry_attribute_type type) const
    {
        const auto& attribute = m_attributes[type];

        if (attribute.data.empty() && m_source != nullptr)
        {
            return m_source->get_buffer_size(type);
        }

        return attribute.data.size();
    }

    void update_buffer();
    void update_section();
    void update_distance_field();

    void mark_dirty(dirty_flags dirty_flags);

    std::array<geometry_attribute, GEOMETRY_ATTRIBUTE_COUNT> m_attributes;
    std::array<std::uint8_t, GEOMETRY_ATTRIBUTE_COUNT> m_attribute_dirty_flags{};

    std::uint32_t m_vertex_count{0};
    std::uint32_t m_vertex_size{0};

    std::uint32_t m_index_count{0};
    std::uint32_t m_index_size{0};

    string_map<rhi_ptr<rhi_buffer>> m_additional_buffers;

    std::vector<std::byte> m_cluster_data;

    std::vector<geometry_section> m_sections;
    std::vector<section_id> m_section_ids;

    std::unique_ptr<geometry_sdf> m_sdf;
    std::unique_ptr<geometry_blas> m_blas;
    std::unique_ptr<geometry_morph> m_morph;

    std::unique_ptr<geometry> m_proxy;
    geometry* m_proxy_source{nullptr};

    geometry* m_source{nullptr};

    geometry_id m_geometry_id{INVALID_RENDER_ID};

    geometry_flags m_flags{GEOMETRY_FLAG_NONE};

    dirty_flags m_dirty_flags{DIRTY_FLAG_NONE};

    friend class geometry_manager;
};
} // namespace violet