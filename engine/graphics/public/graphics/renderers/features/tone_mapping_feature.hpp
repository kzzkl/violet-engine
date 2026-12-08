#pragma once

#include "graphics/renderer.hpp"

namespace violet
{
class tone_mapping_feature : public render_feature<tone_mapping_feature>
{
public:
    bool dithering{true};
};
} // namespace violet