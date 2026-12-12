#include "test_graphics_common.hpp"
#include <cstdint>
#include <optional>
#include <vector>

namespace violet::test
{
TEST_CASE(
    "geometry_arena_pool: fills an arena before creating another",
    "[graphics][geometry_arena_pool]")
{
    constexpr std::uint32_t arena_size = 64 * 1024;
    constexpr std::uint32_t slots_per_arena = 256;
    constexpr std::uint32_t arena_count = 2;

    geometry_arena_pool<slab_allocator> pool("Test", arena_size, 16, arena_count);

    std::vector<geometry_arena_allocation> allocations;
    for (std::uint32_t i = 0; i < slots_per_arena * arena_count; ++i)
    {
        std::optional<geometry_arena_allocation> allocation = pool.allocate(128);

        REQUIRE(allocation.has_value());
        CHECK(allocation->get_arena() == i / slots_per_arena);
        CHECK(allocation->get_allocation_index() == i);
        CHECK(allocation->offset == (i % slots_per_arena) * 256);
        allocations.push_back(*allocation);
    }

    // Every arena is full and the pool is at its limit.
    CHECK_FALSE(pool.allocate(128).has_value());

    // Freeing one slot makes its arena usable again.
    pool.free(allocations.front());

    std::optional<geometry_arena_allocation> reused = pool.allocate(128);

    REQUIRE(reused.has_value());
    CHECK(reused->get_arena() == 0);
    CHECK(reused->get_allocation_index() == 0);
    CHECK(reused->offset == allocations.front().offset);
}

TEST_CASE("geometry_arena_pool: respects the arena limit", "[graphics][geometry_arena_pool]")
{
    constexpr std::uint32_t arena_size = 64 * 1024;
    constexpr std::uint32_t slots_per_arena = 256;

    geometry_arena_pool<slab_allocator> pool("Test", arena_size, 16, 1);

    for (std::uint32_t i = 0; i < slots_per_arena; ++i)
    {
        std::optional<geometry_arena_allocation> allocation = pool.allocate(128);

        REQUIRE(allocation.has_value());
        CHECK(allocation->get_arena() == 0);
    }

    // The only arena is full and no second one may be created.
    CHECK_FALSE(pool.allocate(128).has_value());
}

TEST_CASE(
    "geometry_arena_pool: requests above the arena maximum fail",
    "[graphics][geometry_arena_pool]")
{
    geometry_arena_pool<slab_allocator> pool("Test", 64 * 1024, 16, 2);

    // 257 B fits into the arena itself, but the smallest size class that can hold it needs a
    // 128 KiB slab, so no arena of this pool can ever satisfy it.
    CHECK_FALSE(pool.allocate(257).has_value());

    // The rejected request does not consume the pool.
    std::optional<geometry_arena_allocation> allocation = pool.allocate(128);

    REQUIRE(allocation.has_value());
    CHECK(allocation->get_arena() == 0);
}

TEST_CASE(
    "geometry_arena_pool: a pool without arenas rejects every request",
    "[graphics][geometry_arena_pool]")
{
    geometry_arena_pool<slab_allocator> pool("Test", 64 * 1024, 16, 0);

    CHECK_FALSE(pool.allocate(128).has_value());
}
} // namespace violet::test
