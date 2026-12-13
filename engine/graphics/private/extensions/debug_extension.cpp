#include "extensions/debug_extension.hpp"

#ifdef VIOLET_ENABLE_VULKAN
#include "rhi/vulkan/rhi_vulkan.hpp"
#endif

namespace violet
{
namespace
{
#ifdef VIOLET_ENABLE_VULKAN
class debug_extension_vk : public vk::vk_extension
{
public:
    void commit_for_instance(vk::vk_extension_registry& registry) override
    {
        if (registry.check_instance_extension(VK_EXT_DEBUG_UTILS_EXTENSION_NAME))
        {
            registry.request_instance_extension(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        }
    }

    bool evaluate_for_device(const vk::vk_extension_registry& registry) const override
    {
        bool result = registry.check_device_extensions(get_requested_device_extensions());

        if (result)
        {
            const auto& available = registry.get_available_feature<
                VkPhysicalDeviceShaderRelaxedExtendedInstructionFeaturesKHR>();
            result = available.shaderRelaxedExtendedInstruction;
        }

        return result;
    }

    void commit_for_device(vk::vk_extension_registry& registry) override
    {
        for (const char* extension : get_requested_device_extensions())
        {
            registry.request_device_extension(extension);
        }

        {
            auto& requested = registry.get_requested_feature<
                VkPhysicalDeviceShaderRelaxedExtendedInstructionFeaturesKHR>();
            requested.shaderRelaxedExtendedInstruction = VK_TRUE;
        }
    }

    void add_device_query(vk::vk_extension_registry& registry) const override
    {
        registry.add_feature<VkPhysicalDeviceShaderRelaxedExtendedInstructionFeaturesKHR>();
    }

private:
    std::vector<const char*> get_requested_device_extensions() const
    {
        return {
            VK_KHR_SHADER_RELAXED_EXTENDED_INSTRUCTION_EXTENSION_NAME, // For shader debug.
        };
    }
};
#endif
} // namespace

debug_extension::debug_extension()
    : render_device_extension("Debug Utils")
{
}

std::unique_ptr<rhi_extension> debug_extension::create_rhi(rhi_backend backend)
{
    switch (backend)
    {
#ifdef VIOLET_ENABLE_VULKAN
    case RHI_BACKEND_VULKAN:
        return std::make_unique<debug_extension_vk>();
#endif
    default:
        return nullptr;
    }
}
} // namespace violet