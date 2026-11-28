#pragma once

#include <string>

namespace violet
{
std::wstring string_to_wstring(std::string_view str);

std::string wstring_to_string(std::wstring_view str);

inline std::uint32_t align_up(std::uint32_t value, std::uint32_t alignment) noexcept
{
    return ((value + alignment - 1) & ~(alignment - 1));
}
} // namespace violet