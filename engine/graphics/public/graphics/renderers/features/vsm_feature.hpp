#pragma once

#include "graphics/renderer.hpp"

namespace violet
{
class vsm_feature : public render_feature<vsm_feature>
{
public:
    struct debug_info
    {
        std::uint32_t cache_hit;
        std::uint32_t rendered;
        std::uint32_t unmapped;
        std::uint32_t mesh_draw_count;
        std::uint32_t cluster_draw_count;
    };

    vsm_feature();

    void set_debug_info(bool enable);

    debug_info get_debug_info() const;

    rhi_buffer* get_debug_info_buffer() const noexcept
    {
        return m_debug_info.get();
    }

private:
    rhi_ptr<rhi_buffer> m_debug_info{nullptr};
};
} // namespace violet