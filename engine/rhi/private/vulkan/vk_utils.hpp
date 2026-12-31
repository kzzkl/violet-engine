#pragma once

#include "vk_common.hpp"

namespace violet::vk
{
class vk_utils
{
public:
    static VkFormat map_format(rhi_format format);
    static rhi_format map_format(VkFormat format);

    static VkSampleCountFlagBits map_sample_count(rhi_sample_count samples);

    static VkImageLayout map_layout(rhi_texture_layout layout);

    static VkAttachmentLoadOp map_load_op(rhi_attachment_load_op load_op);
    static VkAttachmentStoreOp map_store_op(rhi_attachment_store_op store_op);

    static VkFilter map_filter(rhi_filter filter);
    static VkSamplerAddressMode map_sampler_address_mode(rhi_sampler_address_mode address_mode);

    static VkImageUsageFlags map_image_usage_flags(rhi_texture_flags flags);
    static VkBufferUsageFlags map_buffer_usage_flags(rhi_buffer_flags flags);

    static VkShaderStageFlags map_shader_stage_flags(rhi_shader_stage_flags flags);

    static VkPipelineStageFlags2 map_pipeline_stage_flags(rhi_pipeline_stage_flags flags);
    static VkAccessFlags2 map_access_flags(rhi_access_flags flags);

    static VkBlendFactor map_blend_factor(rhi_blend_factor factor);
    static VkBlendOp map_blend_op(rhi_blend_op op);

    static VkCompareOp map_compare_op(rhi_compare_op op);
    static VkStencilOp map_stencil_op(rhi_stencil_op op);

    static VkImageAspectFlags map_image_aspect_flags(rhi_texture_aspect_flags flags);

    static VkQueryType map_query_type(rhi_query_type type);

    static VkIndexType get_index_type(std::size_t index_size);

    static std::size_t align_up(size_t value, size_t alignment) noexcept
    {
        return ((value + alignment - 1) & ~(alignment - 1));
    }
};
} // namespace violet::vk