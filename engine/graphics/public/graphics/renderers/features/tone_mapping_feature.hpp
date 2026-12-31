#pragma once

#include "graphics/renderer.hpp"
#include "graphics/renderers/passes/tone_mapping_pass.hpp"

namespace violet
{
class tone_mapping_feature : public render_feature<tone_mapping_feature>
{
public:
    tone_mapping_mode mode{TONE_MAPPING_MODE_AGX_PUNCHY};
    bool dithering{true};
};
} // namespace violet