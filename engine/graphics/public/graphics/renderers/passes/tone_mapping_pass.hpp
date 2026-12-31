#pragma once

#include "graphics/render_graph/render_graph.hpp"

namespace violet
{
enum tone_mapping_mode : std::uint32_t
{
    TONE_MAPPING_MODE_AGX,
    TONE_MAPPING_MODE_AGX_PUNCHY,
    TONE_MAPPING_MODE_ACES,
    TONE_MAPPING_MODE_KHRONOS_PBR_NEUTRAL,
};

class tone_mapping_pass
{
public:
    struct parameter
    {
        rdg_texture* hdr_texture;
        rdg_texture* ldr_texture;

        tone_mapping_mode mode{TONE_MAPPING_MODE_AGX_PUNCHY};
        bool dithering{true};
        std::uint32_t frame;
    };

    void add(render_graph& graph, const parameter& parameter);
};
} // namespace violet