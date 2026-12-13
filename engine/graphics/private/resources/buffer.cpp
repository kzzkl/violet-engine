#include "graphics/resources/buffer.hpp"

namespace violet
{
raw_buffer::raw_buffer() = default;

void raw_buffer::set_buffer(rhi_ptr<rhi_buffer>&& buffer)
{
    m_buffer = std::move(buffer);
}

structured_buffer::structured_buffer(
    const std::string& name,
    std::size_t buffer_size,
    rhi_buffer_flags flags)
{
    set_buffer(
        render_device::instance().create_buffer(
            name,
            {
                .size = buffer_size,
                .flags = flags,
            }));
}
} // namespace violet