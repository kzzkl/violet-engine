#pragma once

#include "graphics/geometry_arena.hpp"
#include <algorithm>
#include <catch2/catch_all.hpp>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace violet::test
{
using allocation = slab_allocator::allocation;

/**
 * @brief Checks that the given half-open byte ranges [begin, end) do not overlap.
 *
 * The allocator never reports the extent of an allocation, so callers pass the requested
 * size. That is a lower bound of the reserved slot, but it is enough to detect a slot that
 * was handed out twice.
 */
inline void check_no_overlap(std::vector<std::pair<std::uint32_t, std::uint32_t>> regions)
{
    std::sort(regions.begin(), regions.end());

    for (std::size_t i = 1; i < regions.size(); ++i)
    {
        CHECK(regions[i - 1].second <= regions[i].first);
    }
}
} // namespace violet::test
