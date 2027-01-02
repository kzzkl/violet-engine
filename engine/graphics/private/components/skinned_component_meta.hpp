#pragma once

#include "components/skinned_component.hpp"
#include "ecs/component.hpp"

namespace violet
{
struct skinned_component_meta
{
};

template <>
struct component_trait<skinned_component_meta>
{
    using main_component = skinned_component;
};
} // namespace violet