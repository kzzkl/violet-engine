#pragma once

#include "graphics/render_graph/rdg_node.hpp"
#include "rhi/rhi.hpp"

namespace violet
{
enum rdg_resource_type
{
    RDG_RESOURCE_TEXTURE,
    RDG_RESOURCE_BUFFER,
};

class rdg_reference;
class rdg_resource : public rdg_node
{
public:
    virtual ~rdg_resource() = default;

    void reset() noexcept override
    {
        m_external = false;
        m_index = 0xFFFFFFFF;

        m_first_reference = nullptr;
        m_last_reference = nullptr;

        rdg_node::reset();
    }

    virtual rdg_resource_type get_type() const noexcept = 0;

    void set_external(bool external) noexcept
    {
        m_external = external;
    }

    bool is_external() const noexcept
    {
        return m_external;
    }

    void set_index(std::uint32_t index)
    {
        m_index = index;
    }

    std::uint32_t get_index() const noexcept
    {
        return m_index;
    }

    void add_reference(rdg_reference* reference)
    {
        if (m_first_reference == nullptr)
        {
            m_first_reference = reference;
        }

        m_last_reference = reference;
    }

    rdg_reference* get_first_reference() const noexcept
    {
        return m_first_reference;
    }

    rdg_reference* get_last_reference() const noexcept
    {
        return m_last_reference;
    }

private:
    bool m_external;
    std::uint32_t m_index;

    rdg_reference* m_first_reference;
    rdg_reference* m_last_reference;
};

struct rdg_texture_state
{
    rhi_texture_layout layout{RHI_TEXTURE_LAYOUT_UNDEFINED};
    rhi_pipeline_stage_flags stages{RHI_PIPELINE_STAGE_NONE};
    rhi_access_flags access{RHI_ACCESS_NONE};

    operator bool() const noexcept
    {
        return layout != RHI_TEXTURE_LAYOUT_UNDEFINED || stages != RHI_PIPELINE_STAGE_NONE;
    }
};

class rdg_texture : public rdg_resource
{
public:
    rdg_resource_type get_type() const noexcept final
    {
        return RDG_RESOURCE_TEXTURE;
    }

    void set_extent(const rhi_extent& extent) noexcept
    {
        m_extent = extent;
    }

    rhi_extent get_extent() const noexcept
    {
        return m_extent;
    }

    void set_format(rhi_format format) noexcept
    {
        m_format = format;
    }

    rhi_format get_format() const noexcept
    {
        return m_format;
    }

    void set_flags(rhi_texture_flags flags) noexcept
    {
        m_flags = flags;
    }

    rhi_texture_flags get_flags() const noexcept
    {
        return m_flags;
    }

    void set_samples(rhi_sample_count samples) noexcept
    {
        m_samples = samples;
    }

    rhi_sample_count get_samples() const noexcept
    {
        return m_samples;
    }

    void set_level_count(std::uint32_t level_count) noexcept
    {
        m_level_count = level_count;
    }

    std::uint32_t get_level_count() const noexcept
    {
        return m_level_count;
    }

    void set_layer_count(std::uint32_t layer_count) noexcept
    {
        m_layer_count = layer_count;
    }

    std::uint32_t get_layer_count() const noexcept
    {
        return m_layer_count;
    }

    void set_initial_state(const rdg_texture_state& state) noexcept
    {
        m_initial_state = state;
    }

    const rdg_texture_state& get_initial_state() const noexcept
    {
        return m_initial_state;
    }

    void set_final_state(const rdg_texture_state& state) noexcept
    {
        m_final_state = state;
    }

    const rdg_texture_state& get_final_state() const noexcept
    {
        return m_final_state;
    }

    void set_rhi(rhi_texture* texture) noexcept
    {
        m_texture = texture;
    }

    rhi_texture* get_rhi() const noexcept
    {
        return m_texture;
    }

    void build_texture_barriers();

private:
    rhi_texture* m_texture{nullptr};

    rhi_extent m_extent;
    rhi_format m_format;
    rhi_texture_flags m_flags;

    std::uint32_t m_level_count{1};
    std::uint32_t m_layer_count{1};

    rhi_sample_count m_samples;

    rdg_texture_state m_initial_state;
    rdg_texture_state m_final_state;
};

struct rdg_buffer_state
{
    rhi_pipeline_stage_flags stages{RHI_PIPELINE_STAGE_NONE};
    rhi_access_flags access{RHI_ACCESS_NONE};

    operator bool() const noexcept
    {
        return stages != RHI_PIPELINE_STAGE_NONE;
    }
};

class rdg_buffer : public rdg_resource
{
public:
    rdg_resource_type get_type() const noexcept final
    {
        return RDG_RESOURCE_BUFFER;
    }

    void set_size(std::size_t size) noexcept
    {
        m_size = size;
    }

    std::size_t get_size() const
    {
        return m_size;
    }

    void set_flags(rhi_buffer_flags flags) noexcept
    {
        m_flags = flags;
    }

    rhi_buffer_flags get_flags() const noexcept
    {
        return m_flags;
    }

    void set_initial_state(const rdg_buffer_state& state) noexcept
    {
        m_initial_state = state;
    }

    const rdg_buffer_state& get_initial_state() const noexcept
    {
        return m_initial_state;
    }

    void set_final_state(const rdg_buffer_state& state) noexcept
    {
        m_final_state = state;
    }

    const rdg_buffer_state& get_final_state() const noexcept
    {
        return m_final_state;
    }

    void set_rhi(rhi_buffer* buffer) noexcept
    {
        m_buffer = buffer;
    }

    rhi_buffer* get_rhi() const noexcept
    {
        return m_buffer;
    }

protected:
    rhi_buffer* m_buffer{nullptr};

    std::size_t m_size{0};
    rhi_buffer_flags m_flags{0};

    rdg_buffer_state m_initial_state;
    rdg_buffer_state m_final_state;
};
} // namespace violet