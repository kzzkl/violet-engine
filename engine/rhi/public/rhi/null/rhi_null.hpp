#pragma once

#include "rhi/rhi.hpp"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace violet::null
{
class null_texture : public rhi_texture
{
public:
    virtual const rhi_texture_desc& get_desc() const noexcept = 0;
    virtual const std::string& get_name() const noexcept = 0;
};

class null_buffer : public rhi_buffer
{
public:
    virtual const rhi_buffer_desc& get_desc() const noexcept = 0;
    virtual const std::string& get_name() const noexcept = 0;
    virtual const std::vector<std::uint8_t>& get_data() const noexcept = 0;
};

enum class null_command_type : std::uint8_t
{
    BEGIN_RENDERING,
    END_RENDERING,
    PIPELINE_BARRIER,
    DISPATCH,
    DISPATCH_INDIRECT,
    DRAW,
    DRAW_INDIRECT,
    DRAW_INDEXED,
    DRAW_INDEXED_INDIRECT,
    TRACE_RAYS,
    CLEAR_TEXTURE,
    COPY_TEXTURE,
    BLIT_TEXTURE,
    FILL_BUFFER,
    COPY_BUFFER,
    COPY_BUFFER_TO_TEXTURE,
    WRITE_TIMESTAMP,
    BEGIN_LABEL,
    END_LABEL,
    MARKER,
};

struct null_begin_rendering_record
{
    std::vector<rhi_attachment> color_attachments;
    std::optional<rhi_attachment> depth_attachment;
    rhi_rect render_area{};
};

struct null_pipeline_barrier_record
{
    std::vector<rhi_buffer_barrier> buffer_barriers;
    std::vector<rhi_texture_barrier> texture_barriers;
};

struct null_dispatch_record
{
    std::uint32_t x{0};
    std::uint32_t y{0};
    std::uint32_t z{0};
};

struct null_dispatch_indirect_record
{
    rhi_buffer* command_buffer{nullptr};
    std::size_t command_buffer_offset{0};
};

struct null_draw_record
{
    std::uint32_t vertex_offset{0};
    std::uint32_t vertex_count{0};
    std::uint32_t instance_offset{0};
    std::uint32_t instance_count{0};
};

struct null_draw_indexed_record
{
    std::uint32_t index_offset{0};
    std::uint32_t index_count{0};
    std::uint32_t vertex_offset{0};
    std::uint32_t instance_offset{0};
    std::uint32_t instance_count{0};
};

struct null_draw_indirect_record
{
    rhi_buffer* command_buffer{nullptr};
    std::size_t command_buffer_offset{0};
    rhi_buffer* count_buffer{nullptr};
    std::size_t count_buffer_offset{0};
    std::uint32_t max_draw_count{0};
};

struct null_trace_rays_record
{
    rhi_extent extent{};
};

struct null_clear_texture_record
{
    rhi_texture* texture{nullptr};
    rhi_clear_value clear_value{};
    std::vector<rhi_texture_region> regions;
};

struct null_copy_texture_record
{
    rhi_texture* src{nullptr};
    rhi_texture_region src_region{};
    rhi_texture* dst{nullptr};
    rhi_texture_region dst_region{};
};

struct null_blit_texture_record
{
    rhi_texture* src{nullptr};
    rhi_texture_region src_region{};
    rhi_texture* dst{nullptr};
    rhi_texture_region dst_region{};
    rhi_filter filter{RHI_FILTER_POINT};
};

struct null_fill_buffer_record
{
    rhi_buffer* buffer{nullptr};
    rhi_buffer_region region{};
    std::uint32_t value{0};
};

struct null_copy_buffer_record
{
    rhi_buffer* src{nullptr};
    std::vector<rhi_buffer_region> src_regions;
    rhi_buffer* dst{nullptr};
    std::vector<rhi_buffer_region> dst_regions;
};

struct null_copy_buffer_to_texture_record
{
    rhi_buffer* buffer{nullptr};
    std::vector<rhi_buffer_region> src_regions;
    rhi_texture* texture{nullptr};
    std::vector<rhi_texture_region> dst_regions;
};

struct null_write_timestamp_record
{
    rhi_query_pool* query_pool{nullptr};
    std::uint32_t index{0};
    rhi_pipeline_stage_flag stage{RHI_PIPELINE_STAGE_NONE};
};

struct null_label_record
{
    std::string label;
};

struct null_command_record
{
    null_command_type type{null_command_type::MARKER};
    std::variant<
        std::monostate,
        null_begin_rendering_record,
        null_pipeline_barrier_record,
        null_dispatch_record,
        null_dispatch_indirect_record,
        null_draw_record,
        null_draw_indexed_record,
        null_draw_indirect_record,
        null_trace_rays_record,
        null_clear_texture_record,
        null_copy_texture_record,
        null_blit_texture_record,
        null_fill_buffer_record,
        null_copy_buffer_record,
        null_copy_buffer_to_texture_record,
        null_write_timestamp_record,
        null_label_record>
        data;
};

class null_command : public rhi_command
{
public:
    virtual const std::vector<null_command_record>& get_records() const noexcept = 0;
    virtual void clear_records() noexcept = 0;
    virtual void push_marker(std::string name) = 0;
};
} // namespace violet::null
