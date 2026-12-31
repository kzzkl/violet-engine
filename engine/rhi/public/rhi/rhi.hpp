#pragma once

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace violet
{
struct rhi_constants
{
    static constexpr std::size_t max_parameter_bindings = 8;
    static constexpr std::size_t max_parameters = 8;
    static constexpr std::size_t max_vertex_attributes = 8;

    static constexpr std::size_t max_attachments = 8;
    static constexpr std::size_t max_color_attachments = 6;
    static constexpr std::size_t depth_attachment_index = 6;
    static constexpr std::size_t stencil_attachment_index = 7;
};

enum rhi_format : std::uint8_t
{
    RHI_FORMAT_UNDEFINED,
    RHI_FORMAT_R8_UNORM,
    RHI_FORMAT_R8_SNORM,
    RHI_FORMAT_R8_UINT,
    RHI_FORMAT_R8_SINT,
    RHI_FORMAT_R8G8_UNORM,
    RHI_FORMAT_R8G8_SNORM,
    RHI_FORMAT_R8G8_UINT,
    RHI_FORMAT_R8G8_SINT,
    RHI_FORMAT_R8G8B8_UNORM,
    RHI_FORMAT_R8G8B8_SNORM,
    RHI_FORMAT_R8G8B8_UINT,
    RHI_FORMAT_R8G8B8_SINT,
    RHI_FORMAT_R8G8B8A8_UNORM,
    RHI_FORMAT_R8G8B8A8_SNORM,
    RHI_FORMAT_R8G8B8A8_UINT,
    RHI_FORMAT_R8G8B8A8_SINT,
    RHI_FORMAT_R8G8B8A8_SRGB,
    RHI_FORMAT_B8G8R8_UNORM,
    RHI_FORMAT_B8G8R8_SNORM,
    RHI_FORMAT_B8G8R8A8_UNORM,
    RHI_FORMAT_B8G8R8A8_SNORM,
    RHI_FORMAT_B8G8R8A8_UINT,
    RHI_FORMAT_B8G8R8A8_SINT,
    RHI_FORMAT_B8G8R8A8_SRGB,
    RHI_FORMAT_R16_FLOAT,
    RHI_FORMAT_R16G16_UNORM,
    RHI_FORMAT_R16G16_FLOAT,
    RHI_FORMAT_R16G16B16A16_UNORM,
    RHI_FORMAT_R16G16B16A16_FLOAT,
    RHI_FORMAT_R32_UINT,
    RHI_FORMAT_R32_SINT,
    RHI_FORMAT_R32_FLOAT,
    RHI_FORMAT_R32G32_UINT,
    RHI_FORMAT_R32G32_SINT,
    RHI_FORMAT_R32G32_FLOAT,
    RHI_FORMAT_R32G32B32_UINT,
    RHI_FORMAT_R32G32B32_SINT,
    RHI_FORMAT_R32G32B32_FLOAT,
    RHI_FORMAT_R32G32B32A32_UINT,
    RHI_FORMAT_R32G32B32A32_SINT,
    RHI_FORMAT_R32G32B32A32_FLOAT,
    RHI_FORMAT_R11G11B10_FLOAT,
    RHI_FORMAT_D24_UNORM_S8_UINT,
    RHI_FORMAT_D32_FLOAT,
    RHI_FORMAT_D32_FLOAT_S8_UINT,
    RHI_FORMAT_BC1_RGB_UNORM,
    RHI_FORMAT_BC1_RGB_SRGB,
    RHI_FORMAT_BC1_RGBA_UNORM,
    RHI_FORMAT_BC1_RGBA_SRGB,
    RHI_FORMAT_BC3_UNORM,
    RHI_FORMAT_BC3_SRGB,
    RHI_FORMAT_BC5_UNORM,
    RHI_FORMAT_BC7_UNORM,
    RHI_FORMAT_BC7_SRGB,
};

struct rhi_format_block_size
{
    std::uint32_t block_size;   // in bytes
    std::uint32_t block_width;  // in texels
    std::uint32_t block_height; // in texels
    std::uint32_t block_depth;  // in texels
};

inline rhi_format_block_size rhi_get_format_block_size(rhi_format format)
{
    switch (format)
    {
    case RHI_FORMAT_R8_UNORM:
    case RHI_FORMAT_R8_SNORM:
    case RHI_FORMAT_R8_UINT:
    case RHI_FORMAT_R8_SINT:
        return {
            .block_size = 1,
            .block_width = 1,
            .block_height = 1,
            .block_depth = 1,
        };
    case RHI_FORMAT_R16_FLOAT:
    case RHI_FORMAT_R8G8_UNORM:
    case RHI_FORMAT_R8G8_SNORM:
    case RHI_FORMAT_R8G8_UINT:
    case RHI_FORMAT_R8G8_SINT:
        return {
            .block_size = 2,
            .block_width = 1,
            .block_height = 1,
            .block_depth = 1,
        };
    case RHI_FORMAT_R8G8B8_UNORM:
    case RHI_FORMAT_R8G8B8_SNORM:
    case RHI_FORMAT_R8G8B8_UINT:
    case RHI_FORMAT_R8G8B8_SINT:
    case RHI_FORMAT_B8G8R8_UNORM:
    case RHI_FORMAT_B8G8R8_SNORM:
        return {
            .block_size = 3,
            .block_width = 1,
            .block_height = 1,
            .block_depth = 1,
        };
    case RHI_FORMAT_R8G8B8A8_UNORM:
    case RHI_FORMAT_R8G8B8A8_SNORM:
    case RHI_FORMAT_R8G8B8A8_UINT:
    case RHI_FORMAT_R8G8B8A8_SINT:
    case RHI_FORMAT_R8G8B8A8_SRGB:
    case RHI_FORMAT_B8G8R8A8_UNORM:
    case RHI_FORMAT_B8G8R8A8_SNORM:
    case RHI_FORMAT_B8G8R8A8_UINT:
    case RHI_FORMAT_B8G8R8A8_SINT:
    case RHI_FORMAT_B8G8R8A8_SRGB:
    case RHI_FORMAT_R16G16_UNORM:
    case RHI_FORMAT_R16G16_FLOAT:
    case RHI_FORMAT_R32_UINT:
    case RHI_FORMAT_R32_SINT:
    case RHI_FORMAT_R32_FLOAT:
    case RHI_FORMAT_R11G11B10_FLOAT:
    case RHI_FORMAT_D24_UNORM_S8_UINT:
    case RHI_FORMAT_D32_FLOAT:
        return {
            .block_size = 4,
            .block_width = 1,
            .block_height = 1,
            .block_depth = 1,
        };
    case RHI_FORMAT_R16G16B16A16_UNORM:
    case RHI_FORMAT_R16G16B16A16_FLOAT:
    case RHI_FORMAT_R32G32_UINT:
    case RHI_FORMAT_R32G32_SINT:
    case RHI_FORMAT_R32G32_FLOAT:
    case RHI_FORMAT_D32_FLOAT_S8_UINT:
        return {
            .block_size = 8,
            .block_width = 1,
            .block_height = 1,
            .block_depth = 1,
        };
    case RHI_FORMAT_R32G32B32_UINT:
    case RHI_FORMAT_R32G32B32_SINT:
    case RHI_FORMAT_R32G32B32_FLOAT:
        return {
            .block_size = 12,
            .block_width = 1,
            .block_height = 1,
            .block_depth = 1,
        };
    case RHI_FORMAT_R32G32B32A32_UINT:
    case RHI_FORMAT_R32G32B32A32_SINT:
    case RHI_FORMAT_R32G32B32A32_FLOAT:
        return {
            .block_size = 16,
            .block_width = 1,
            .block_height = 1,
            .block_depth = 1,
        };
    case RHI_FORMAT_BC1_RGB_UNORM:
    case RHI_FORMAT_BC1_RGB_SRGB:
    case RHI_FORMAT_BC1_RGBA_UNORM:
    case RHI_FORMAT_BC1_RGBA_SRGB:
        return {
            .block_size = 8,
            .block_width = 4,
            .block_height = 4,
            .block_depth = 1,
        };
    case RHI_FORMAT_BC3_UNORM:
    case RHI_FORMAT_BC3_SRGB:
    case RHI_FORMAT_BC5_UNORM:
    case RHI_FORMAT_BC7_UNORM:
    case RHI_FORMAT_BC7_SRGB:
        return {
            .block_size = 16,
            .block_width = 4,
            .block_height = 4,
            .block_depth = 1,
        };
    case RHI_FORMAT_UNDEFINED:
    default:
        return {
            .block_size = 0,
            .block_width = 1,
            .block_height = 1,
            .block_depth = 1,
        };
    }
}

inline std::uint32_t rhi_get_format_channel_count(rhi_format format)
{
    switch (format)
    {
    case RHI_FORMAT_R8_UNORM:
    case RHI_FORMAT_R8_SNORM:
    case RHI_FORMAT_R8_UINT:
    case RHI_FORMAT_R8_SINT:
    case RHI_FORMAT_R16_FLOAT:
    case RHI_FORMAT_R32_UINT:
    case RHI_FORMAT_R32_SINT:
    case RHI_FORMAT_R32_FLOAT:
    case RHI_FORMAT_D32_FLOAT:
        return 1;
    case RHI_FORMAT_R8G8_UNORM:
    case RHI_FORMAT_R8G8_SNORM:
    case RHI_FORMAT_R8G8_UINT:
    case RHI_FORMAT_R8G8_SINT:
    case RHI_FORMAT_R16G16_UNORM:
    case RHI_FORMAT_R16G16_FLOAT:
    case RHI_FORMAT_R32G32_UINT:
    case RHI_FORMAT_R32G32_SINT:
    case RHI_FORMAT_R32G32_FLOAT:
    case RHI_FORMAT_D24_UNORM_S8_UINT:
    case RHI_FORMAT_D32_FLOAT_S8_UINT:
    case RHI_FORMAT_BC5_UNORM:
        return 2;
    case RHI_FORMAT_R8G8B8_UNORM:
    case RHI_FORMAT_R8G8B8_SNORM:
    case RHI_FORMAT_R8G8B8_UINT:
    case RHI_FORMAT_R8G8B8_SINT:
    case RHI_FORMAT_B8G8R8_UNORM:
    case RHI_FORMAT_B8G8R8_SNORM:
    case RHI_FORMAT_R32G32B32_UINT:
    case RHI_FORMAT_R32G32B32_SINT:
    case RHI_FORMAT_R32G32B32_FLOAT:
    case RHI_FORMAT_R11G11B10_FLOAT:
    case RHI_FORMAT_BC1_RGB_UNORM:
    case RHI_FORMAT_BC1_RGB_SRGB:
        return 3;
    case RHI_FORMAT_R8G8B8A8_UNORM:
    case RHI_FORMAT_R8G8B8A8_SNORM:
    case RHI_FORMAT_R8G8B8A8_UINT:
    case RHI_FORMAT_R8G8B8A8_SINT:
    case RHI_FORMAT_R8G8B8A8_SRGB:
    case RHI_FORMAT_B8G8R8A8_UNORM:
    case RHI_FORMAT_B8G8R8A8_SNORM:
    case RHI_FORMAT_B8G8R8A8_UINT:
    case RHI_FORMAT_B8G8R8A8_SINT:
    case RHI_FORMAT_B8G8R8A8_SRGB:
    case RHI_FORMAT_R16G16B16A16_UNORM:
    case RHI_FORMAT_R16G16B16A16_FLOAT:
    case RHI_FORMAT_R32G32B32A32_UINT:
    case RHI_FORMAT_R32G32B32A32_SINT:
    case RHI_FORMAT_R32G32B32A32_FLOAT:
    case RHI_FORMAT_BC1_RGBA_UNORM:
    case RHI_FORMAT_BC1_RGBA_SRGB:
    case RHI_FORMAT_BC3_UNORM:
    case RHI_FORMAT_BC3_SRGB:
    case RHI_FORMAT_BC7_UNORM:
    case RHI_FORMAT_BC7_SRGB:
        return 4;
    case RHI_FORMAT_UNDEFINED:
    default:
        return 0;
    }
}

static constexpr std::uint32_t RHI_INVALID_BINDLESS_HANDLE =
    std::numeric_limits<std::uint32_t>::max();

class rhi_descriptor
{
public:
    virtual ~rhi_descriptor() = default;

    virtual std::uint32_t get_bindless() const noexcept
    {
        return RHI_INVALID_BINDLESS_HANDLE;
    }
};

enum rhi_texture_dimension : std::uint8_t
{
    RHI_TEXTURE_DIMENSION_2D,
    RHI_TEXTURE_DIMENSION_2D_ARRAY,
    RHI_TEXTURE_DIMENSION_3D,
    RHI_TEXTURE_DIMENSION_CUBE,
};

class rhi_texture_srv : public rhi_descriptor
{
};

class rhi_texture_uav : public rhi_descriptor
{
};

class rhi_texture_rtv : public rhi_descriptor
{
};

class rhi_texture_dsv : public rhi_descriptor
{
};

enum rhi_texture_layout : std::uint8_t
{
    RHI_TEXTURE_LAYOUT_UNDEFINED,
    RHI_TEXTURE_LAYOUT_GENERAL,
    RHI_TEXTURE_LAYOUT_SHADER_RESOURCE,
    RHI_TEXTURE_LAYOUT_RENDER_TARGET,
    RHI_TEXTURE_LAYOUT_DEPTH_STENCIL,
    RHI_TEXTURE_LAYOUT_PRESENT,
    RHI_TEXTURE_LAYOUT_TRANSFER_SRC,
    RHI_TEXTURE_LAYOUT_TRANSFER_DST,
};

struct rhi_rect
{
    std::uint32_t offset_x;
    std::uint32_t offset_y;
    std::uint32_t width;
    std::uint32_t height;

    bool operator==(const rhi_rect&) const noexcept = default;
};

struct rhi_extent
{
    std::uint32_t width;
    std::uint32_t height;
    std::uint32_t depth;

    bool operator==(const rhi_extent&) const noexcept = default;
};

inline std::uint32_t rhi_get_level_count(std::uint32_t width, std::uint32_t height)
{
    const std::uint32_t max_dim = std::max(width, height);

    if (max_dim == 0)
    {
        return 0;
    }

    return static_cast<std::uint32_t>(std::bit_width(max_dim));
}

inline std::uint32_t rhi_get_level_count(const rhi_extent& extent)
{
    const std::uint32_t max_dim = std::max({extent.width, extent.height, extent.depth});

    if (max_dim == 0)
    {
        return 0;
    }

    return static_cast<std::uint32_t>(std::bit_width(max_dim));
}

enum rhi_sample_count : std::uint8_t
{
    RHI_SAMPLE_COUNT_1,
    RHI_SAMPLE_COUNT_2,
    RHI_SAMPLE_COUNT_4,
    RHI_SAMPLE_COUNT_8,
    RHI_SAMPLE_COUNT_16,
    RHI_SAMPLE_COUNT_32,
};

enum rhi_texture_flag : std::uint32_t
{
    RHI_TEXTURE_SHADER_RESOURCE = 1 << 0,
    RHI_TEXTURE_STORAGE = 1 << 1,
    RHI_TEXTURE_RENDER_TARGET = 1 << 2,
    RHI_TEXTURE_DEPTH_STENCIL = 1 << 3,
    RHI_TEXTURE_TRANSFER_SRC = 1 << 4,
    RHI_TEXTURE_TRANSFER_DST = 1 << 5,
    RHI_TEXTURE_CUBE = 1 << 6,
};
using rhi_texture_flags = std::uint32_t;

struct rhi_texture_desc
{
    rhi_extent extent;
    rhi_format format;
    rhi_texture_flags flags;

    std::uint32_t level_count;
    std::uint32_t layer_count;

    rhi_sample_count samples;
    rhi_texture_layout layout;
};

class rhi_texture
{
public:
    virtual ~rhi_texture() = default;

    virtual rhi_format get_format() const noexcept = 0;
    virtual rhi_sample_count get_samples() const noexcept = 0;
    virtual rhi_extent get_extent() const noexcept = 0;

    virtual std::uint32_t get_level_count() const noexcept = 0;
    virtual std::uint32_t get_layer_count() const noexcept = 0;

    virtual rhi_texture_flags get_flags() const noexcept = 0;

    virtual rhi_texture_srv* get_srv(
        rhi_texture_dimension dimension = RHI_TEXTURE_DIMENSION_2D,
        std::uint32_t level = 0,
        std::uint32_t level_count = 0,
        std::uint32_t layer = 0,
        std::uint32_t layer_count = 0) = 0;

    virtual rhi_texture_uav* get_uav(
        rhi_texture_dimension dimension = RHI_TEXTURE_DIMENSION_2D,
        std::uint32_t level = 0,
        std::uint32_t level_count = 0,
        std::uint32_t layer = 0,
        std::uint32_t layer_count = 0) = 0;

    virtual rhi_texture_rtv* get_rtv(
        rhi_texture_dimension dimension = RHI_TEXTURE_DIMENSION_2D,
        std::uint32_t level = 0,
        std::uint32_t level_count = 0,
        std::uint32_t layer = 0,
        std::uint32_t layer_count = 0) = 0;

    virtual rhi_texture_dsv* get_dsv(
        rhi_texture_dimension dimension = RHI_TEXTURE_DIMENSION_2D,
        std::uint32_t level = 0,
        std::uint32_t level_count = 0,
        std::uint32_t layer = 0,
        std::uint32_t layer_count = 0) = 0;
};

class rhi_buffer_srv : public rhi_descriptor
{
};

class rhi_buffer_uav : public rhi_descriptor
{
};

enum rhi_buffer_flag : std::uint32_t
{
    RHI_BUFFER_VERTEX = 1 << 0,
    RHI_BUFFER_INDEX = 1 << 1,
    RHI_BUFFER_UNIFORM = 1 << 2,
    RHI_BUFFER_UNIFORM_TEXEL = 1 << 3,
    RHI_BUFFER_STORAGE = 1 << 4,
    RHI_BUFFER_STORAGE_TEXEL = 1 << 5,
    RHI_BUFFER_TRANSFER_SRC = 1 << 6,
    RHI_BUFFER_TRANSFER_DST = 1 << 7,
    RHI_BUFFER_HOST_VISIBLE = 1 << 8,
    RHI_BUFFER_INDIRECT = 1 << 9,
    RHI_BUFFER_DEVICE_ADDRESS = 1 << 10,
    RHI_BUFFER_ACCELERATION_STRUCTURE_BUILD_INPUT = 1 << 11,
    RHI_BUFFER_SHADER_BINDING_TABLE = 1 << 12,
};
using rhi_buffer_flags = std::uint32_t;

struct rhi_buffer_desc
{
    const void* data;
    std::size_t size;

    rhi_buffer_flags flags;
};

class rhi_buffer
{
public:
    virtual ~rhi_buffer() = default;

    virtual void* get_buffer_pointer() const noexcept
    {
        return nullptr;
    }

    virtual std::uint64_t get_device_address() const noexcept
    {
        return 0;
    }

    virtual std::size_t get_size() const noexcept = 0;
    virtual rhi_buffer_flags get_flags() const noexcept = 0;

    virtual rhi_buffer_srv* get_srv(
        std::size_t offset = 0,
        std::size_t size = 0,
        rhi_format format = RHI_FORMAT_UNDEFINED) = 0;
    virtual rhi_buffer_uav* get_uav(
        std::size_t offset = 0,
        std::size_t size = 0,
        rhi_format format = RHI_FORMAT_UNDEFINED) = 0;
};

enum rhi_filter : std::uint8_t
{
    RHI_FILTER_POINT,
    RHI_FILTER_LINEAR,
};

enum rhi_sampler_address_mode : std::uint8_t
{
    RHI_SAMPLER_ADDRESS_MODE_REPEAT,
    RHI_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT,
    RHI_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
    RHI_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
    RHI_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE,
};

enum rhi_sampler_reduction_mode : std::uint8_t
{
    RHI_SAMPLER_REDUCTION_MODE_WEIGHTED_AVERAGE,
    RHI_SAMPLER_REDUCTION_MODE_MIN,
    RHI_SAMPLER_REDUCTION_MODE_MAX,
};

struct rhi_sampler_desc
{
    rhi_filter mag_filter;
    rhi_filter min_filter;

    rhi_sampler_address_mode address_mode_u;
    rhi_sampler_address_mode address_mode_v;
    rhi_sampler_address_mode address_mode_w;

    float min_level;
    float max_level;

    rhi_sampler_reduction_mode reduction_mode;
};

class rhi_sampler : public rhi_descriptor
{
public:
    virtual ~rhi_sampler() = default;
};

enum rhi_geometry_type
{
    RHI_GEOMETRY_TYPE_TRIANGLES,
    RHI_GEOMETRY_TYPE_AABBS,
    RHI_GEOMETRY_TYPE_INSTANCES,
};

enum rhi_acceleration_structure_type
{
    RHI_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL,
    RHI_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL,
};

enum rhi_acceleration_structure_flag
{
    RHI_ACCELERATION_STRUCTURE_NONE = 0,
    RHI_ACCELERATION_STRUCTURE_ALLOW_UPDATE = 1 << 0,
    RHI_ACCELERATION_STRUCTURE_ALLOW_COMPACTION = 1 << 1,
    RHI_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE = 1 << 2,
    RHI_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD = 1 << 3,
    RHI_ACCELERATION_STRUCTURE_ALLOW_REBUILD = 1 << 4,
};
using rhi_acceleration_structure_flags = std::uint32_t;

enum rhi_acceleration_structure_geometry_flag
{
    RHI_ACCELERATION_STRUCTURE_GEOMETRY_NONE = 0,
    RHI_ACCELERATION_STRUCTURE_GEOMETRY_OPAQUE = 1 << 0,
};
using rhi_acceleration_structure_geometry_flags = std::uint32_t;

enum rhi_acceleration_structure_instance_flag
{
    RHI_ACCELERATION_STRUCTURE_INSTANCE_NONE = 0,
    RHI_ACCELERATION_STRUCTURE_INSTANCE_FORCE_OPAQUE = 1 << 0,
    RHI_ACCELERATION_STRUCTURE_INSTANCE_FORCE_NO_OPAQUE = 1 << 1,
};
using rhi_acceleration_structure_instance_flags = std::uint32_t;

class rhi_acceleration_structure;
struct rhi_acceleration_structure_desc
{
    rhi_acceleration_structure_type type;
    rhi_acceleration_structure_flags flags;

    rhi_geometry_type geometry_type;

    struct section
    {
        std::uint32_t vertex_offset;
        std::uint32_t index_offset;
        std::uint32_t index_count;

        rhi_acceleration_structure_geometry_flags flags;
    };

    struct triangle_data
    {
        rhi_format vertex_format;
        std::uint32_t vertex_count;
        rhi_buffer* vertex_buffer;
        std::size_t vertex_buffer_offset;

        std::uint32_t index_size;
        rhi_buffer* index_buffer;
        std::size_t index_buffer_offset;

        const section* sections;
        std::uint32_t section_count;
    };

    struct instance
    {
        rhi_acceleration_structure* blas;
        float transform[12];
        std::uint32_t custom_index;
        std::uint32_t stb_record_offset;

        rhi_acceleration_structure_instance_flags flags;
    };

    struct instance_data
    {
        const instance* instances;
        std::uint32_t instance_count;
    };

    union
    {
        triangle_data triangles;
        instance_data instances;
    };
};

class rhi_command;
class rhi_acceleration_structure
{
public:
    virtual ~rhi_acceleration_structure() = default;

    virtual void build(rhi_command* command, rhi_buffer* instances) = 0;

    virtual std::uint64_t get_device_address() const = 0;
};

enum rhi_attachment_type : std::uint8_t
{
    RHI_ATTACHMENT_TYPE_RENDER_TARGET,
    RHI_ATTACHMENT_TYPE_DEPTH_STENCIL,
};

enum rhi_attachment_load_op : std::uint8_t
{
    RHI_ATTACHMENT_LOAD_OP_LOAD,
    RHI_ATTACHMENT_LOAD_OP_CLEAR,
    RHI_ATTACHMENT_LOAD_OP_DONT_CARE,
};

enum rhi_attachment_store_op : std::uint8_t
{
    RHI_ATTACHMENT_STORE_OP_STORE,
    RHI_ATTACHMENT_STORE_OP_DONT_CARE,
};

struct rhi_attachment_desc
{
    rhi_attachment_type type;

    rhi_format format;
    rhi_sample_count samples;

    rhi_texture_layout layout;
    rhi_texture_layout initial_layout;
    rhi_texture_layout final_layout;

    rhi_attachment_load_op load_op;
    rhi_attachment_store_op store_op;
    rhi_attachment_load_op stencil_load_op;
    rhi_attachment_store_op stencil_store_op;
};

enum rhi_pipeline_stage_flag : std::uint32_t
{
    RHI_PIPELINE_STAGE_NONE = 0,
    RHI_PIPELINE_STAGE_BEGIN = 1 << 0,
    RHI_PIPELINE_STAGE_VERTEX_INPUT = 1 << 1,
    RHI_PIPELINE_STAGE_VERTEX = 1 << 2,
    RHI_PIPELINE_STAGE_EARLY_DEPTH_STENCIL = 1 << 3,
    RHI_PIPELINE_STAGE_FRAGMENT = 1 << 4,
    RHI_PIPELINE_STAGE_LATE_DEPTH_STENCIL = 1 << 5,
    RHI_PIPELINE_STAGE_COLOR_OUTPUT = 1 << 6,
    RHI_PIPELINE_STAGE_TRANSFER = 1 << 7,
    RHI_PIPELINE_STAGE_COMPUTE = 1 << 8,
    RHI_PIPELINE_STAGE_END = 1 << 9,
    RHI_PIPELINE_STAGE_HOST = 1 << 10,
    RHI_PIPELINE_STAGE_DRAW_INDIRECT = 1 << 11,
    RHI_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD = 1 << 12,
    RHI_PIPELINE_STAGE_RAY_TRACING = 1 << 13,
};
using rhi_pipeline_stage_flags = std::uint32_t;

enum rhi_access_flag : std::uint32_t
{
    RHI_ACCESS_NONE = 0,
    RHI_ACCESS_COLOR_READ = 1 << 0,
    RHI_ACCESS_COLOR_WRITE = 1 << 1,
    RHI_ACCESS_DEPTH_STENCIL_READ = 1 << 2,
    RHI_ACCESS_DEPTH_STENCIL_WRITE = 1 << 3,
    RHI_ACCESS_SHADER_READ = 1 << 4,
    RHI_ACCESS_SHADER_WRITE = 1 << 5,
    RHI_ACCESS_TRANSFER_READ = 1 << 6,
    RHI_ACCESS_TRANSFER_WRITE = 1 << 7,
    RHI_ACCESS_HOST_READ = 1 << 8,
    RHI_ACCESS_HOST_WRITE = 1 << 9,
    RHI_ACCESS_INDIRECT_COMMAND_READ = 1 << 10,
    RHI_ACCESS_VERTEX_ATTRIBUTE_READ = 1 << 11,
    RHI_ACCESS_INDEX_READ = 1 << 12,
    RHI_ACCESS_ACCELERATION_STRUCTURE_READ = 1 << 13,
    RHI_ACCESS_ACCELERATION_STRUCTURE_WRITE = 1 << 14,
};
using rhi_access_flags = std::uint32_t;

enum rhi_shader_stage_flag : std::uint32_t
{
    RHI_SHADER_STAGE_VERTEX = 1 << 0,
    RHI_SHADER_STAGE_GEOMETRY = 1 << 1,
    RHI_SHADER_STAGE_FRAGMENT = 1 << 2,
    RHI_SHADER_STAGE_RASTER = RHI_SHADER_STAGE_VERTEX | RHI_SHADER_STAGE_GEOMETRY |
        RHI_SHADER_STAGE_FRAGMENT,
    RHI_SHADER_STAGE_COMPUTE = 1 << 3,
    RHI_SHADER_STAGE_RAYGEN = 1 << 4,
    RHI_SHADER_STAGE_ANY_HIT = 1 << 5,
    RHI_SHADER_STAGE_CLOSEST_HIT = 1 << 6,
    RHI_SHADER_STAGE_MISS = 1 << 7,
    RHI_SHADER_STAGE_RAY_TRACING = RHI_SHADER_STAGE_RAYGEN | RHI_SHADER_STAGE_ANY_HIT |
        RHI_SHADER_STAGE_CLOSEST_HIT | RHI_SHADER_STAGE_MISS,
    RHI_SHADER_STAGE_ALL = 0x7FFFFFFF,
};
using rhi_shader_stage_flags = std::uint32_t;

enum rhi_parameter_binding_type : std::uint8_t
{
    RHI_PARAMETER_BINDING_TYPE_UNIFORM,
    RHI_PARAMETER_BINDING_TYPE_STORAGE_BUFFER,
    RHI_PARAMETER_BINDING_TYPE_STORAGE_TEXEL,
    RHI_PARAMETER_BINDING_TYPE_STORAGE_TEXTURE,
    RHI_PARAMETER_BINDING_TYPE_TEXTURE,
    RHI_PARAMETER_BINDING_TYPE_SAMPLER,
    RHI_PARAMETER_BINDING_TYPE_ACCELERATION_STRUCTURE,
    RHI_PARAMETER_BINDING_TYPE_MUTABLE,
};

struct rhi_parameter_binding
{
    rhi_parameter_binding_type type;
    rhi_shader_stage_flags stages;
    std::uint32_t size;
};

enum rhi_parameter_flag : std::uint8_t
{
    RHI_PARAMETER_SIMPLE = 1 << 0,
    RHI_PARAMETER_DISABLE_SYNC = 1 << 1,
};
using rhi_parameter_flags = std::uint8_t;

struct rhi_parameter_desc
{
    const rhi_parameter_binding* bindings;
    std::uint32_t binding_count;

    rhi_parameter_flags flags;
};

class rhi_parameter
{
public:
    virtual ~rhi_parameter() = default;

    virtual void set_uniform(
        std::uint32_t index,
        const void* data,
        std::size_t size,
        std::size_t offset = 0) = 0;

    virtual void set_srv(std::uint32_t index, rhi_texture_srv* srv, std::uint32_t offset = 0) = 0;
    virtual void set_srv(std::uint32_t index, rhi_buffer_srv* srv, std::uint32_t offset = 0) = 0;
    virtual void set_uav(std::uint32_t index, rhi_texture_uav* uav, std::uint32_t offset = 0) = 0;
    virtual void set_uav(std::uint32_t index, rhi_buffer_uav* uav, std::uint32_t offset = 0) = 0;

    virtual void set_sampler(
        std::uint32_t index,
        rhi_sampler* sampler,
        std::uint32_t offset = 0) = 0;

    virtual void set_acceleration_structure(
        std::uint32_t index,
        rhi_acceleration_structure* acceleration_structure,
        std::uint32_t offset = 0) = 0;
};

struct rhi_vertex_attribute
{
    const char* name;
    rhi_format format;
};

struct rhi_shader_desc
{
    std::uint8_t* code;
    std::uint32_t code_size;

    rhi_shader_stage_flag stage;

    const char* entry_point;

    std::uint32_t push_constant_size;

    struct parameter_slot
    {
        std::uint32_t space;
        rhi_parameter_desc desc;
    };

    const parameter_slot* parameters;
    std::uint32_t parameter_count;

    struct
    {
        const rhi_vertex_attribute* attributes;
        std::uint32_t attribute_count;
    } vertex;
};

class rhi_shader
{
public:
    virtual ~rhi_shader() = default;
};

enum rhi_cull_mode : std::uint8_t
{
    RHI_CULL_MODE_NONE,
    RHI_CULL_MODE_BACK,
    RHI_CULL_MODE_FRONT,
};

enum rhi_polygon_mode : std::uint8_t
{
    RHI_POLYGON_MODE_FILL,
    RHI_POLYGON_MODE_LINE,
    RHI_POLYGON_MODE_POINT,
};

struct rhi_rasterizer_state
{
    rhi_cull_mode cull_mode;
    rhi_polygon_mode polygon_mode;
};

enum rhi_blend_factor : std::uint8_t
{
    RHI_BLEND_FACTOR_ZERO,
    RHI_BLEND_FACTOR_ONE,
    RHI_BLEND_FACTOR_SRC_COLOR,
    RHI_BLEND_FACTOR_ONE_MINUS_SRC_COLOR,
    RHI_BLEND_FACTOR_SRC_ALPHA,
    RHI_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
    RHI_BLEND_FACTOR_DST_COLOR,
    RHI_BLEND_FACTOR_ONE_MINUS_DST_COLOR,
    RHI_BLEND_FACTOR_DST_ALPHA,
    RHI_BLEND_FACTOR_ONE_MINUS_DST_ALPHA,
};

enum rhi_blend_op : std::uint8_t
{
    RHI_BLEND_OP_ADD,
    RHI_BLEND_OP_SUBTRACT,
    RHI_BLEND_OP_MIN,
    RHI_BLEND_OP_MAX,
    RHI_BLEND_OP_MULTIPLY,
};

struct rhi_attachment_blend
{
    bool enable;

    rhi_blend_factor src_color_factor;
    rhi_blend_factor dst_color_factor;
    rhi_blend_op color_op;

    rhi_blend_factor src_alpha_factor;
    rhi_blend_factor dst_alpha_factor;
    rhi_blend_op alpha_op;
};

struct rhi_blend_state
{
    rhi_attachment_blend attachments[rhi_constants::max_attachments];
};

enum rhi_compare_op : std::uint8_t
{
    RHI_COMPARE_OP_NEVER,
    RHI_COMPARE_OP_LESS,
    RHI_COMPARE_OP_EQUAL,
    RHI_COMPARE_OP_LESS_EQUAL,
    RHI_COMPARE_OP_GREATER,
    RHI_COMPARE_OP_NOT_EQUAL,
    RHI_COMPARE_OP_GREATER_EQUAL,
    RHI_COMPARE_OP_ALWAYS,
};

enum rhi_stencil_op : std::uint8_t
{
    RHI_STENCIL_OP_KEEP,
    RHI_STENCIL_OP_ZERO,
    RHI_STENCIL_OP_REPLACE,
    RHI_STENCIL_OP_INCR,
    RHI_STENCIL_OP_DECR,
    RHI_STENCIL_OP_INCR_CLAMP,
    RHI_STENCIL_OP_DECR_CLAMP,
    RHI_STENCIL_OP_INVERT,
};

struct rhi_stencil_state
{
    rhi_compare_op compare_op;
    rhi_stencil_op pass_op;
    rhi_stencil_op fail_op;
    rhi_stencil_op depth_fail_op;

    std::uint32_t reference;
};

struct rhi_depth_stencil_state
{
    bool depth_enable;
    bool depth_write_enable;
    rhi_compare_op depth_compare_op;

    bool stencil_enable;
    rhi_stencil_state stencil_front;
    rhi_stencil_state stencil_back;
};

enum rhi_primitive_topology : std::uint8_t
{
    RHI_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
    RHI_PRIMITIVE_TOPOLOGY_LINE_LIST,
    RHI_PRIMITIVE_TOPOLOGY_POINT_LIST,
};

struct rhi_raster_pipeline_desc
{
    rhi_shader* vertex_shader;
    rhi_shader* geometry_shader;
    rhi_shader* fragment_shader;

    const rhi_rasterizer_state* rasterizer_state;
    const rhi_depth_stencil_state* depth_stencil_state;
    const rhi_blend_state* blend_state;

    rhi_primitive_topology primitive_topology;
    rhi_sample_count samples;

    // 0 ~ 5: color attachments, 6: depth attachment, 7: stencil attachment
    rhi_format attachment_formats[rhi_constants::max_attachments];
};

class rhi_raster_pipeline
{
public:
    virtual ~rhi_raster_pipeline() = default;
};

struct rhi_compute_pipeline_desc
{
    rhi_shader* compute_shader;
};

class rhi_compute_pipeline
{
public:
    virtual ~rhi_compute_pipeline() = default;
};

enum rhi_ray_tracing_shader_group_type : std::uint32_t
{
    RHI_RAY_TRACING_SHADER_GROUP_TYPE_GENERAL,
    RHI_RAY_TRACING_SHADER_GROUP_TYPE_TRIANGLES_HIT_GROUP,
    RHI_RAY_TRACING_SHADER_GROUP_TYPE_PROCEDURAL_HIT_GROUP,
};

struct rhi_ray_tracing_shader_group
{
    rhi_ray_tracing_shader_group_type type;

    std::uint32_t general_shader{0xFFFFFFFF};
    std::uint32_t closest_hit_shader{0xFFFFFFFF};
    std::uint32_t any_hit_shader{0xFFFFFFFF};
    std::uint32_t intersection_shader{0xFFFFFFFF};

    bool operator==(const rhi_ray_tracing_shader_group&) const = default;
};

struct rhi_ray_tracing_pipeline_desc
{
    const rhi_shader* const* shaders;
    std::uint32_t shader_count;

    const rhi_ray_tracing_shader_group* groups;
    std::uint32_t group_count;

    std::uint32_t max_recursion_depth{3};
};

class rhi_ray_tracing_pipeline
{
public:
    virtual ~rhi_ray_tracing_pipeline() = default;

    virtual std::uint32_t get_group_count() const = 0;
    virtual void get_group_handles(void* data, std::size_t size) const = 0;
};

union rhi_clear_value
{
    union
    {
        float float32[4];
        std::uint32_t uint32[4];
    } color;

    struct
    {
        float depth;
        std::uint32_t stencil;
    } depth_stencil;
};

struct rhi_attachment
{
    union
    {
        rhi_texture_rtv* rtv;
        rhi_texture_dsv* dsv;
    };

    rhi_attachment_load_op load_op;
    rhi_attachment_store_op store_op;

    rhi_clear_value clear_value;
};

struct rhi_viewport
{
    float x;
    float y;
    float width;
    float height;
    float min_depth;
    float max_depth;
};

struct rhi_buffer_barrier
{
    rhi_buffer* buffer;

    rhi_pipeline_stage_flags src_stages;
    rhi_access_flags src_access;

    rhi_pipeline_stage_flags dst_stages;
    rhi_access_flags dst_access;

    std::size_t offset;
    std::size_t size;
};

struct rhi_texture_barrier
{
    rhi_texture* texture;

    rhi_pipeline_stage_flags src_stages;
    rhi_access_flags src_access;
    rhi_texture_layout src_layout;

    rhi_pipeline_stage_flags dst_stages;
    rhi_access_flags dst_access;
    rhi_texture_layout dst_layout;

    std::uint32_t level;
    std::uint32_t level_count;
    std::uint32_t layer;
    std::uint32_t layer_count;
};

enum rhi_texture_aspect_flag : std::uint32_t
{
    RHI_TEXTURE_ASPECT_COLOR = 1 << 0,
    RHI_TEXTURE_ASPECT_DEPTH = 1 << 1,
    RHI_TEXTURE_ASPECT_STENCIL = 1 << 2,
};
using rhi_texture_aspect_flags = std::uint32_t;

struct rhi_texture_region
{
    std::int32_t offset_x;
    std::int32_t offset_y;
    std::int32_t offset_z;
    rhi_extent extent;

    std::uint32_t level;
    std::uint32_t layer;
    std::uint32_t layer_count;

    rhi_texture_aspect_flags aspect;
};

struct rhi_buffer_region
{
    std::size_t offset;
    std::size_t size;
};

class rhi_fence
{
public:
    virtual ~rhi_fence() = default;

    virtual void wait(std::uint64_t value) = 0;
};

enum rhi_query_type
{
    RHI_QUERY_TYPE_OCCLUSION,
    RHI_QUERY_TYPE_PIPELINE_STATISTICS,
    RHI_QUERY_TYPE_TIMESTAMP,
};

struct rhi_query_pool_desc
{
    rhi_query_type type;
    std::uint32_t size;
};

class rhi_query_pool
{
public:
    virtual ~rhi_query_pool() = default;

    virtual void reset() = 0;

    virtual void get_results(std::uint64_t* data, std::uint32_t count) = 0;

    virtual std::uint32_t get_size() const = 0;
};

struct rhi_device_address_region
{
    std::uint64_t device_address;
    std::uint64_t stride;
    std::uint64_t size;
};

class rhi_command
{
public:
    virtual ~rhi_command() = default;

    virtual void begin_rendering(
        const rhi_attachment* color_attachments,
        std::uint32_t color_attachment_count,
        const rhi_attachment* depth_attachment,
        const rhi_rect& render_area) = 0;
    virtual void end_rendering() = 0;

    virtual void set_pipeline(rhi_raster_pipeline* raster_pipeline) = 0;
    virtual void set_pipeline(rhi_compute_pipeline* compute_pipeline) = 0;
    virtual void set_pipeline(rhi_ray_tracing_pipeline* ray_tracing_pipeline) = 0;

    virtual void set_parameter(std::uint32_t index, rhi_parameter* parameter) = 0;
    virtual void set_constant(const void* data, std::size_t size, std::size_t offset = 0) = 0;

    virtual void set_viewport(const rhi_viewport& viewport) = 0;
    virtual void set_scissor(const rhi_rect* rects, std::uint32_t rect_count) = 0;

    virtual void set_vertex_buffers(
        rhi_buffer* const* vertex_buffers,
        std::uint32_t vertex_buffer_count) = 0;
    virtual void set_index_buffer(rhi_buffer* index_buffer, std::size_t index_size) = 0;

    virtual void draw(
        std::uint32_t vertex_offset,
        std::uint32_t vertex_count,
        std::uint32_t instance_offset = 0,
        std::uint32_t instance_count = 1) = 0;
    virtual void draw_indirect(
        rhi_buffer* command_buffer,
        std::size_t command_buffer_offset,
        rhi_buffer* count_buffer,
        std::size_t count_buffer_offset,
        std::uint32_t max_draw_count) = 0;
    virtual void draw_indexed(
        std::uint32_t index_offset,
        std::uint32_t index_count,
        std::uint32_t vertex_offset,
        std::uint32_t instance_offset = 0,
        std::uint32_t instance_count = 1) = 0;
    virtual void draw_indexed_indirect(
        rhi_buffer* command_buffer,
        std::size_t command_buffer_offset,
        rhi_buffer* count_buffer,
        std::size_t count_buffer_offset,
        std::uint32_t max_draw_count) = 0;

    virtual void dispatch(std::uint32_t x, std::uint32_t y, std::uint32_t z) = 0;

    virtual void dispatch_indirect(
        rhi_buffer* command_buffer,
        std::size_t command_buffer_offset) = 0;

    virtual void trace_rays(
        const rhi_device_address_region* raygen_region,
        const rhi_device_address_region* miss_region,
        const rhi_device_address_region* hit_region,
        const rhi_device_address_region* callable_region,
        const rhi_extent& extent) = 0;

    virtual void set_pipeline_barrier(
        const rhi_buffer_barrier* buffer_barriers,
        std::uint32_t buffer_barrier_count,
        const rhi_texture_barrier* texture_barriers,
        std::uint32_t texture_barrier_count) = 0;

    virtual void clear_texture(
        rhi_texture* texture,
        rhi_clear_value clear_value,
        const rhi_texture_region* regions,
        std::uint32_t region_count) = 0;

    virtual void copy_texture(
        rhi_texture* src,
        const rhi_texture_region& src_region,
        rhi_texture* dst,
        const rhi_texture_region& dst_region) = 0;

    virtual void blit_texture(
        rhi_texture* src,
        const rhi_texture_region& src_region,
        rhi_texture* dst,
        const rhi_texture_region& dst_region,
        rhi_filter filter) = 0;

    virtual void fill_buffer(
        rhi_buffer* buffer,
        const rhi_buffer_region& region,
        std::uint32_t value) = 0;

    void zero_buffer(rhi_buffer* buffer)
    {
        fill_buffer(
            buffer,
            {
                .offset = 0,
                .size = buffer->get_size(),
            },
            0);
    }

    virtual void copy_buffer(
        rhi_buffer* src,
        const rhi_buffer_region* src_regions,
        rhi_buffer* dst,
        const rhi_buffer_region* dst_regions,
        std::size_t region_count) = 0;

    virtual void copy_buffer_to_texture(
        rhi_buffer* buffer,
        const rhi_buffer_region* src_regions,
        rhi_texture* texture,
        const rhi_texture_region* dst_regions,
        std::size_t region_count) = 0;

    virtual void write_timestamp(
        rhi_query_pool* query_pool,
        std::uint32_t index,
        rhi_pipeline_stage_flag stage) = 0;

    virtual void begin_label(const char* label) = 0;
    virtual void end_label() = 0;
};

struct rhi_command_batch_fence
{
    rhi_fence* fence;
    rhi_pipeline_stage_flags stages;
    std::uint64_t value;
};

struct rhi_command_batch
{
    rhi_command* const* commands;
    std::uint32_t command_count;

    const rhi_command_batch_fence* signal_fences;
    std::uint32_t signal_fence_count;

    const rhi_command_batch_fence* wait_fences;
    std::uint32_t wait_fence_count;
};

struct rhi_swapchain_desc
{
    rhi_texture_flags flags;
    void* window_handle;
};

class rhi_swapchain
{
public:
    virtual ~rhi_swapchain() = default;

    virtual rhi_fence* acquire_texture() = 0;
    virtual rhi_fence* get_present_fence() const = 0;

    virtual void present() = 0;

    /**
     * @brief Mark the swapchain out of date and will be resized.
     */
    virtual void resize() = 0;

    virtual rhi_texture* get_texture() = 0;
    virtual rhi_texture* get_texture(std::uint32_t index) = 0;
    virtual std::uint32_t get_texture_count() const noexcept = 0;
};

enum rhi_backend : std::uint8_t
{
    RHI_BACKEND_VULKAN,
    RHI_BACKEND_NULL,
};

class rhi_extension
{
public:
    virtual ~rhi_extension() = default;

    virtual bool is_enabled() const
    {
        return true;
    }
};

struct rhi_desc
{
    rhi_extension** extensions;
    std::uint32_t extension_count;

    std::uint32_t frame_resource_count;
};

class rhi
{
public:
    virtual ~rhi() = default;

    static rhi* create(rhi_backend backend);
    static void destroy(rhi* rhi);

    virtual bool initialize(const rhi_desc& desc) = 0;

    virtual rhi_command* allocate_command() = 0;
    virtual void execute(const rhi_command_batch* batchs, std::uint32_t batch_count) = 0;
    virtual void execute_sync(rhi_command* command) = 0;

    virtual void begin_frame() = 0;
    virtual void end_frame() = 0;

    virtual std::uint32_t get_frame_count() const noexcept = 0;
    virtual std::uint32_t get_frame_resource_count() const noexcept = 0;
    virtual std::uint32_t get_frame_resource_index() const noexcept = 0;

    virtual rhi_parameter* get_bindless_parameter() const noexcept = 0;

    virtual rhi_backend get_backend() const noexcept = 0;

    virtual rhi_shader* create_shader(const rhi_shader_desc& desc) = 0;
    virtual void destroy_shader(rhi_shader* shader) = 0;

    virtual rhi_raster_pipeline* create_raster_pipeline(const rhi_raster_pipeline_desc& desc) = 0;
    virtual void destroy_raster_pipeline(rhi_raster_pipeline* raster_pipeline) = 0;

    virtual rhi_compute_pipeline* create_compute_pipeline(
        const rhi_compute_pipeline_desc& desc) = 0;
    virtual void destroy_compute_pipeline(rhi_compute_pipeline* compute_pipeline) = 0;

    virtual rhi_parameter* create_parameter(
        const rhi_parameter_desc& desc,
        bool auto_sync = true) = 0;
    virtual void destroy_parameter(rhi_parameter* parameter) = 0;

    virtual rhi_sampler* create_sampler(const rhi_sampler_desc& desc) = 0;
    virtual void destroy_sampler(rhi_sampler* sampler) = 0;

    virtual rhi_buffer* create_buffer(const rhi_buffer_desc& desc) = 0;
    virtual void destroy_buffer(rhi_buffer* buffer) = 0;

    virtual rhi_texture* create_texture(const rhi_texture_desc& desc) = 0;
    virtual void destroy_texture(rhi_texture* texture) = 0;

    virtual rhi_swapchain* create_swapchain(const rhi_swapchain_desc& desc) = 0;
    virtual void destroy_swapchain(rhi_swapchain* swapchain) = 0;

    virtual rhi_fence* create_fence() = 0;
    virtual void destroy_fence(rhi_fence* fence) = 0;

    virtual rhi_query_pool* create_query_pool(const rhi_query_pool_desc& desc) = 0;
    virtual void destroy_query_pool(rhi_query_pool* query_pool) = 0;

    // Ray tracing
    virtual rhi_acceleration_structure* create_acceleration_structure(
        const rhi_acceleration_structure_desc& desc,
        rhi_command* command) = 0;
    virtual void destroy_acceleration_structure(
        rhi_acceleration_structure* acceleration_structure) = 0;

    virtual rhi_ray_tracing_pipeline* create_ray_tracing_pipeline(
        const rhi_ray_tracing_pipeline_desc& desc) = 0;
    virtual void destroy_ray_tracing_pipeline(rhi_ray_tracing_pipeline* ray_tracing_pipeline) = 0;

    // Debug
    virtual void set_name(const char* name, rhi_texture* texture) = 0;
    virtual void set_name(const char* name, rhi_buffer* buffer) = 0;
};
} // namespace violet