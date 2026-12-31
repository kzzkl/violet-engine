#include "graphics/renderers/features/vsm_feature.hpp"

namespace violet
{
vsm_feature::vsm_feature() = default;

void vsm_feature::set_debug_info(bool enable)
{
    if (!enable)
    {
        m_debug_info = nullptr;
        return;
    }

    if (m_debug_info == nullptr)
    {
        auto& device = render_device::instance();

        m_debug_info = device.create_buffer(
            "VSM Debug Info",
            {
                .size = sizeof(debug_info) * device.get_frame_resource_count(),
                .flags = RHI_BUFFER_STORAGE | RHI_BUFFER_HOST_VISIBLE | RHI_BUFFER_TRANSFER_DST,
            });
    }
}

vsm_feature::debug_info vsm_feature::get_debug_info() const
{
    if (m_debug_info == nullptr)
    {
        return {};
    }

    debug_info info = {};
    auto& device = render_device::instance();

    auto* mapping = static_cast<std::uint8_t*>(m_debug_info->get_buffer_pointer());
    std::memcpy(
        &info,
        mapping + (device.get_frame_resource_index() * sizeof(debug_info)),
        sizeof(debug_info));

    std::memset(
        mapping + (device.get_frame_resource_index() * sizeof(debug_info)),
        0,
        sizeof(debug_info));

    return info;
}
} // namespace violet