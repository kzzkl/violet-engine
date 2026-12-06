#pragma once

#include <cassert>
#include <cstdint>
#include <limits>

namespace violet
{
using render_id = std::uint32_t;
static constexpr render_id INVALID_RENDER_ID = std::numeric_limits<render_id>::max();

struct render_version_id
{
    static constexpr std::uint32_t index_bits = 24;
    static constexpr std::uint32_t index_mask = (1u << index_bits) - 1u;

    std::uint32_t value{UINT32_MAX};

    constexpr render_version_id() = default;

    constexpr render_version_id(std::uint32_t index, std::uint8_t version = 0)
        : value((static_cast<std::uint32_t>(version) << index_bits) | (index & index_mask))
    {
    }

    constexpr std::uint32_t get_index() const
    {
        assert(value != UINT32_MAX);
        return value & index_mask;
    }

    constexpr std::uint8_t get_version() const
    {
        return static_cast<uint8_t>(value >> index_bits);
    }

    [[nodiscard]]
    constexpr render_version_id recycle() const
    {
        return render_version_id(get_index(), static_cast<std::uint8_t>(get_version() + 1));
    }

    constexpr bool operator==(const render_version_id& other) const
    {
        return value == other.value;
    }

    constexpr bool operator!=(const render_version_id& other) const
    {
        return !(*this == other);
    }

    constexpr operator bool() const
    {
        return value != UINT32_MAX;
    }
};

static_assert(sizeof(render_version_id) == sizeof(std::uint32_t));

static constexpr render_version_id INVALID_RENDER_VERSION_ID = {};
} // namespace violet