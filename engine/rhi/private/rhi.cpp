#include "rhi/rhi.hpp"
#include "null/null_rhi.hpp"

#ifdef VIOLET_ENABLE_VULKAN
#include "vulkan/vk_rhi.hpp"
#endif

namespace violet
{
rhi* rhi::create(rhi_backend backend)
{
    switch (backend)
    {
#ifdef VIOLET_ENABLE_VULKAN
    case RHI_BACKEND_VULKAN:
        return new vk::vk_rhi();
#endif
    case RHI_BACKEND_NULL:
        return new null::null_rhi();
    default:
        return nullptr;
    }
}

void rhi::destroy(rhi* rhi)
{
    delete rhi;
}
} // namespace violet