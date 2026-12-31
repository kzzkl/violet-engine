#pragma once

#include "vk_common.hpp"
#include <span>

namespace violet::vk
{
class vk_context;

class vk_acceleration_structure : public rhi_acceleration_structure
{
public:
    vk_acceleration_structure(
        const rhi_acceleration_structure_desc& desc,
        rhi_command* command,
        vk_context* context);
    ~vk_acceleration_structure();

    void build(rhi_command* command, rhi_buffer* instance_buffer) override;

    std::uint64_t get_device_address() const override
    {
        return m_acceleration_structure_device_address;
    }

    VkAccelerationStructureKHR get_acceleration_structure() const noexcept
    {
        return m_acceleration_structure;
    }

private:
    void initialize_tlas(const rhi_acceleration_structure_desc& desc, rhi_command* command);
    void initialize_blas(const rhi_acceleration_structure_desc& desc, rhi_command* command);

    void create_acceleration_structure(
        std::span<VkAccelerationStructureGeometryKHR> geometries,
        std::span<VkAccelerationStructureBuildRangeInfoKHR> build_range_infos);
    void build_acceleration_structure(
        rhi_command* command,
        std::span<VkAccelerationStructureGeometryKHR> geometries,
        std::span<VkAccelerationStructureBuildRangeInfoKHR> build_range_infos);

    VkAccelerationStructureKHR m_acceleration_structure;
    VkDeviceAddress m_acceleration_structure_device_address;

    VkAccelerationStructureTypeKHR m_type;
    VkBuildAccelerationStructureFlagsKHR m_flags{0};

    std::uint32_t m_primitive_count;

    VkBuffer m_buffer{VK_NULL_HANDLE};
    VmaAllocation m_allocation{VK_NULL_HANDLE};

    VkBuffer m_scratch_buffer{VK_NULL_HANDLE};
    VmaAllocation m_scratch_allocation{VK_NULL_HANDLE};

    vk_context* m_context{nullptr};
};
} // namespace violet::vk