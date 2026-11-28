#include "test_graphics_common.hpp"
#include <cstdint>
#include <optional>
#include <vector>

namespace violet::test
{
// Every offset handed out has to satisfy the alignment the arena was created with. A slab
// base is 64 KiB aligned, so the slot stride (the size class) must be a multiple of the
// alignment too; checking only the first allocation of a class would not catch a bad stride.
TEST_CASE("slab_allocator: offsets honour the arena alignment", "[graphics][slab_allocator]")
{
    constexpr std::uint32_t arena_size = 32 * 1024 * 1024;
    constexpr std::uint32_t alignments[] = {16, 64, 256, 1024};
    constexpr std::uint32_t sizes[] = {
        1,   15,  16,  17,  63,   64,   65,   127,  128,  255,  256,  257,
        500, 511, 512, 513, 1000, 1023, 1024, 2048, 3000, 4096, 5000, 8192,
    };

    for (std::uint32_t alignment : alignments)
    {
        slab_allocator allocator(arena_size, alignment);

        for (std::uint32_t size : sizes)
        {
            for (std::uint32_t copy = 0; copy < 3; ++copy)
            {
                std::optional<allocation> result = allocator.allocate(size);

                REQUIRE(result.has_value());
                CHECK(result->offset % alignment == 0);
                CHECK(static_cast<std::uint64_t>(result->offset) + size <= arena_size);
            }
        }
    }
}

TEST_CASE("slab_allocator: live allocations never overlap", "[graphics][slab_allocator]")
{
    constexpr std::uint32_t arena_size = 16 * 1024 * 1024;

    slab_allocator allocator(arena_size, 256);

    std::vector<std::pair<std::uint32_t, std::uint32_t>> regions;
    for (std::uint32_t i = 0; i < 256; ++i)
    {
        std::uint32_t size = 1 + (i * 97) % 4096;
        std::optional<allocation> result = allocator.allocate(size);

        REQUIRE(result.has_value());
        CHECK(result->offset % 256 == 0);
        regions.emplace_back(result->offset, result->offset + size);
    }

    check_no_overlap(std::move(regions));
}

// The first allocation of a fresh arena sits at offset 0, which is a valid allocation and
// must not be confused with a failure.
TEST_CASE("slab_allocator: the first allocation starts at offset zero", "[graphics][slab_allocator]")
{
    slab_allocator allocator(64 * 1024, 256);

    std::optional<allocation> result = allocator.allocate(16);

    REQUIRE(result.has_value());
    CHECK(result->slab == 0);
    CHECK(result->slot == 0);
    CHECK(result->offset == 0);
}

TEST_CASE("slab_allocator: requests above max_class_size fail", "[graphics][slab_allocator]")
{
    slab_allocator allocator(64 * 1024 * 1024, 256);

    CHECK_FALSE(allocator.allocate(slab_allocator::max_class_size + 1).has_value());
}

// The class table grows by 1.25x, so the largest class has to be added explicitly; without
// it the whole (last_class_size, max_class_size] range is permanently unallocatable.
TEST_CASE("slab_allocator: max_class_size is allocatable", "[graphics][slab_allocator]")
{
    constexpr std::uint32_t arena_size = 64 * 1024 * 1024;

    slab_allocator allocator(arena_size, 256);

    std::optional<allocation> result = allocator.allocate(slab_allocator::max_class_size);

    REQUIRE(result.has_value());
    CHECK(result->offset % 256 == 0);
    CHECK(static_cast<std::uint64_t>(result->offset) + slab_allocator::max_class_size <= arena_size);
}

TEST_CASE("slab_allocator: an arena smaller than one slab fails", "[graphics][slab_allocator]")
{
    slab_allocator allocator(1024, 256);

    CHECK_FALSE(allocator.allocate(1).has_value());
}

TEST_CASE("slab_allocator: a freed slot is handed out again", "[graphics][slab_allocator]")
{
    slab_allocator allocator(64 * 1024, 256);

    std::optional<allocation> first = allocator.allocate(128);
    std::optional<allocation> second = allocator.allocate(128);

    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    CHECK(first->offset != second->offset);

    allocator.free(*first);

    std::optional<allocation> reused = allocator.allocate(128);

    REQUIRE(reused.has_value());
    CHECK(reused->offset == first->offset);
}

TEST_CASE("slab_allocator: is_empty tracks live allocations", "[graphics][slab_allocator]")
{
    constexpr std::uint32_t arena_size = 2 * 1024 * 1024;

    slab_allocator allocator(arena_size, 256);

    CHECK(allocator.is_empty());

    std::optional<allocation> first = allocator.allocate(128);
    REQUIRE(first.has_value());
    CHECK_FALSE(allocator.is_empty());

    std::optional<allocation> second = allocator.allocate(4096);
    REQUIRE(second.has_value());
    CHECK_FALSE(allocator.is_empty());

    allocator.free(*first);
    CHECK_FALSE(allocator.is_empty());

    allocator.free(*second);
    CHECK(allocator.is_empty());

    std::optional<allocation> reused = allocator.allocate(128);
    REQUIRE(reused.has_value());
    CHECK_FALSE(allocator.is_empty());
}

TEST_CASE("slab_allocator: exhausted arena recovers after free", "[graphics][slab_allocator]")
{
    constexpr std::uint32_t arena_size = 256 * 1024;

    slab_allocator allocator(arena_size, 256);

    std::vector<allocation> allocations;
    while (true)
    {
        std::optional<allocation> result = allocator.allocate(256);
        if (!result.has_value())
        {
            break;
        }

        allocations.push_back(*result);
        REQUIRE(allocations.size() <= 4096);
    }

    // 256 KiB arena / 64 KiB slabs = 4 slabs, 256 slots each.
    CHECK(allocations.size() == 1024);
    CHECK_FALSE(allocator.is_empty());

    allocator.free(allocations.front());
    CHECK_FALSE(allocator.is_empty());

    std::optional<allocation> reused = allocator.allocate(256);
    REQUIRE(reused.has_value());
    CHECK(reused->offset == allocations.front().offset);

    allocator.free(*reused);
    for (std::size_t i = 1; i < allocations.size(); ++i)
    {
        allocator.free(allocations[i]);
    }

    CHECK(allocator.is_empty());
    CHECK(allocator.allocate(256).has_value());
    CHECK_FALSE(allocator.is_empty());
}
} // namespace violet::test
