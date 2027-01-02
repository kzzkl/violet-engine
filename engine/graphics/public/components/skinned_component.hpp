#pragma once

#include "ecs/entity.hpp"
#include "graphics/skin_deformer.hpp"

namespace violet
{
struct skinned_component
{
    skin_deformer* skin_deformer{nullptr};
    entity skeleton{INVALID_ENTITY};
    bool reset_history{false};
};
} // namespace violet