#pragma once

#include "graphics/renderer.hpp"

namespace violet
{
class eye_adaptation_feature : public render_feature<eye_adaptation_feature>
{
public:
    float min_ev{-8.0f};
    float max_ev{4.0f};

    float exposure_bias{0.5f};
    float center_weight{0.8f};

    float low_percent{0.1f};
    float high_percent{0.9f};
    float min_brightness{0.05f};
    float max_brightness{10.0f};
    float speed_down{1.0f};
    float speed_up{3.0f};

    rhi_texture* get_exposure() const
    {
        return m_exposure.get();
    }

    bool is_history_valid() const noexcept
    {
        return m_history_valid;
    }

private:
    void on_update(std::uint32_t width, std::uint32_t height) override
    {
        if (m_exposure == nullptr)
        {
            m_exposure = render_device::instance().create_texture(
                "Eye Adaptation Exposure",
                {
                    .extent = {.width = 1, .height = 1, .depth = 1},
                    .format = RHI_FORMAT_R32_FLOAT,
                    .flags = RHI_TEXTURE_SHADER_RESOURCE | RHI_TEXTURE_STORAGE,
                    .level_count = 1,
                    .layer_count = 1,
                    .layout = RHI_TEXTURE_LAYOUT_SHADER_RESOURCE,
                });

            m_history_valid = false;
        }
        else
        {
            m_history_valid = true;
        }
    }

    void on_enable() override
    {
        m_history_valid = false;
    }

    void on_disable() override
    {
        m_exposure = nullptr;
        m_history_valid = false;
    }

    rhi_ptr<rhi_texture> m_exposure;
    bool m_history_valid{false};
};
} // namespace violet
