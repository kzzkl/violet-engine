#include "test_graphics_common.hpp"
#include <cstdint>
#include <optional>

namespace violet::test
{
// The arena responsibilities now live in geometry_arena_pool; a pool with a single arena is what
// used to be one geometry_arena, without creating an RHI buffer (buffer flags default to 0).
TEST_CASE("geometry_arena: allocates within a single arena", "[graphics][geometry_arena]")
{
    geometry_arena_pool<slab_allocator> pool("Test", 64 * 1024, 16, 1);

    std::optional<geometry_arena_allocation> first = pool.allocate(128);

    REQUIRE(first.has_value());
    CHECK(first->get_arena() == 0);
    CHECK(first->get_allocation_index() == 0);
    CHECK(first->offset == 0);

    std::optional<geometry_arena_allocation> second = pool.allocate(128);

    REQUIRE(second.has_value());
    CHECK(second->get_arena() == 0);
    CHECK(second->get_allocation_index() == 1);
    CHECK(second->offset == 256);
    CHECK(second->offset != first->offset);

    pool.free(*first);

    // The freed record is recycled: both the allocation index and the slot are reused.
    std::optional<geometry_arena_allocation> reused = pool.allocate(128);

    REQUIRE(reused.has_value());
    CHECK(reused->get_arena() == 0);
    CHECK(reused->get_allocation_index() == first->get_allocation_index());
    CHECK(reused->offset == first->offset);
}

TEST_CASE("geometry_arena: serves up to the maximum allocation size", "[graphics][geometry_arena]")
{
    geometry_arena_pool<slab_allocator> pool("Test", 64 * 1024, 16, 1);

    // 257 B fits into the arena itself, but the smallest size class that can hold it needs a
    // 128 KiB slab, so it exceeds the maximum allocation size of this configuration.
    CHECK_FALSE(pool.allocate(257).has_value());
    CHECK(pool.allocate(256).has_value());
}

TEST_CASE("geometry_arena: a too small arena rejects every request", "[graphics][geometry_arena]")
{
    geometry_arena_pool<slab_allocator> pool("Test", 1024, 16, 1);

    CHECK_FALSE(pool.allocate(1).has_value());
}

TEST_CASE(
    "geometry_allocation: packs the arena and allocation index",
    "[graphics][geometry_allocation]")
{
    geometry_arena_allocation allocation = {
        .allocation = (77u << 7) | 5u,
        .offset = 1024,
    };

    CHECK(allocation.get_arena() == 5);
    CHECK(allocation.get_allocation_index() == 77);
    CHECK(allocation.offset == 1024);
}
} // namespace violet::test
