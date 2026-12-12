#pragma once

#include "graphics/render_device.hpp"

namespace violet
{
class debug_extension : public render_device_extension
{
public:
    debug_extension();

private:
    std::unique_ptr<rhi_extension> create_rhi(rhi_backend backend) override;
};
} // namespace violet