#pragma once

#include "graphics/render_device.hpp"

namespace violet
{
class ray_tracing_extension : public render_device_extension
{
public:
    ray_tracing_extension();

    std::uint32_t get_shader_group_handle_size() const;
    std::uint32_t get_shader_group_handle_alignment() const;
    std::uint32_t get_shader_group_base_alignment() const;

private:
    std::unique_ptr<rhi_extension> create_rhi(rhi_backend backend) override;
};
} // namespace violet