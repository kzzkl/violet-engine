#pragma once

#include "math/types.hpp"
#include <cstdint>

namespace violet
{
static constexpr std::uint32_t MAX_SHADOW_LIGHT_COUNT = 32;
static constexpr std::uint32_t MAX_VSM_COUNT = 256;

static constexpr std::uint32_t VSM_VIRTUAL_PAGE_TABLE_SIZE = 64;
static constexpr std::uint32_t VSM_VIRTUAL_PAGE_TABLE_PAGE_COUNT =
    VSM_VIRTUAL_PAGE_TABLE_SIZE * VSM_VIRTUAL_PAGE_TABLE_SIZE;

static constexpr std::uint32_t VSM_PHYSICAL_PAGE_TABLE_SIZE_X = 64;
static constexpr std::uint32_t VSM_PHYSICAL_PAGE_TABLE_SIZE_Y = 32;
static constexpr std::uint32_t VSM_PHYSICAL_PAGE_TABLE_PAGE_COUNT =
    VSM_PHYSICAL_PAGE_TABLE_SIZE_X * VSM_PHYSICAL_PAGE_TABLE_SIZE_Y;

static constexpr float VSM_PAGE_WORLD_SIZE = 1.28f * 2.0f / VSM_VIRTUAL_PAGE_TABLE_SIZE;
static constexpr std::uint32_t VSM_PAGE_RESOLUTION = 128;

static constexpr std::uint32_t VSM_VIRTUAL_RESOLUTION =
    VSM_VIRTUAL_PAGE_TABLE_SIZE * VSM_PAGE_RESOLUTION;
static constexpr vec2u VSM_PHYSICAL_RESOLUTION = {
    VSM_PHYSICAL_PAGE_TABLE_SIZE_X * VSM_PAGE_RESOLUTION,
    VSM_PHYSICAL_PAGE_TABLE_SIZE_Y* VSM_PAGE_RESOLUTION,
};

static constexpr float VSM_CLIPMAP_CASCADE_0_RADIUS = 2.56f;
static constexpr float VSM_CLIPMAP_CASCADE_0_TEXEL_SIZE =
    VSM_CLIPMAP_CASCADE_0_RADIUS * 2.0f / VSM_VIRTUAL_RESOLUTION;

static constexpr std::uint32_t VSM_MAX_SHADOW_DRAWS_PER_FRAME = 1024 * 1024;

static constexpr std::uint32_t VSM_FINAL_SHADOW_MAP_LAYER = 0;
static constexpr std::uint32_t VSM_STATIC_SHADOW_MAP_LAYER = 1;

static constexpr std::uint32_t VSM_MAX_DRAW_PER_INSTANCE = 16;
} // namespace violet