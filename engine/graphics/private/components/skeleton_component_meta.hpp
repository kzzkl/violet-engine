#pragma once

#include "components/skeleton_component.hpp"
#include "ecs/component.hpp"
#include "graphics/graphics_commom.hpp"

namespace violet
{
struct skeleton_component_meta
{
    render_id skeleton_id{INVALID_RENDER_ID};
    std::uint32_t bone_count;
};

template <>
struct component_trait<skeleton_component_meta>
{
    using main_component = skeleton_component;
};
} // namespace violet