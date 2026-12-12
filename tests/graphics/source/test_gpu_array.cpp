#include "graphics/gpu_array.hpp"
#include "test_graphics_common.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <random>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace violet::test
{
namespace
{
// gpu_array only requires Element::fields plus a default-constructible, copy-assignable payload.
// A plain aggregate keeps it obvious when a removed object still holds data: remove() is expected
// to reset the released element to {}.
struct test_position_field
{
    std::uint32_t x{0};
};

struct test_color_field
{
    std::uint32_t rgba{0};
};

struct test_element
{
    using fields = gpu_element_fields<test_position_field, test_color_field>;

    std::uint32_t value{0};
};

// gpu_array's first constructor argument is the reserve size. Passing zero skips reserve(), so no
// GPU buffer is created and the array can be exercised on the CPU without a render device; the
// remaining constructor arguments are forwarded to the allocator.
using test_dense_array = gpu_dense_array<test_element>;
using test_sparse_array = gpu_sparse_array<test_element>;
using test_append_array = gpu_append_array<test_element>;
using test_block_sparse_array = gpu_block_sparse_array<test_element>;

// each() has to visit exactly the live elements once, however often the array grew and shrank.
// Checking the payload as well as the id proves that removing one object does not disturb the
// data of the others.
template <typename Array>
void check_each_matches(Array& array, const std::unordered_map<render_id, std::uint32_t>& live)
{
    std::unordered_set<render_id> visited;

    array.each(
        [&](render_id id, test_element& element)
        {
            REQUIRE(live.contains(id));
            CHECK(visited.insert(id).second);
            CHECK(element.value == live.at(id));
        });

    CHECK(visited.size() == live.size());

    const Array& const_array = array;
    std::unordered_set<render_id> const_visited;

    const_array.each(
        [&](render_id id, const test_element& element)
        {
            REQUIRE(live.contains(id));
            CHECK(const_visited.insert(id).second);
            CHECK(element.value == live.at(id));
        });

    CHECK(const_visited == visited);
}

// A dense array has to keep its index space compact: every live id owns exactly one index in
// [0, size) and get_id/get_index are inverses. The upload path writes element i into slot i, so a
// hole or a duplicate index would corrupt the GPU buffer.
void check_dense_layout(
    test_dense_array& array,
    const std::unordered_map<render_id, std::uint32_t>& live)
{
    CHECK(array.get_size() == static_cast<std::uint32_t>(live.size()));

    std::vector<render_id> index_owner(array.get_size(), INVALID_RENDER_ID);

    for (const auto& [id, value] : live)
    {
        std::uint32_t index = array.get_index(id);

        REQUIRE(index < array.get_size());
        CHECK(index_owner[index] == INVALID_RENDER_ID);
        index_owner[index] = id;

        CHECK(array.get_id(index) == id);
        CHECK(array[id].value == value);
    }

    for (render_id owner : index_owner)
    {
        CHECK(owner != INVALID_RENDER_ID);
    }
}

// A sparse array uses the id itself as the GPU index, so holes are expected but the mapping must
// never move.
void check_sparse_layout(
    test_sparse_array& array,
    const std::unordered_map<render_id, std::uint32_t>& live)
{
    CHECK(array.get_size() == static_cast<std::uint32_t>(live.size()));

    for (const auto& [id, value] : live)
    {
        CHECK(array.get_index(id) == id);
        CHECK(array.get_id(id) == id);
        CHECK(array[id].value == value);
    }
}

// Two live blocks must never overlap: sharing an id range would make remove() reset another
// object's elements and would make upload() write two objects into the same slot.
void check_block_layout(
    test_block_sparse_array& array,
    const std::unordered_map<render_id, std::uint32_t>& blocks)
{
    std::vector<std::pair<std::uint32_t, std::uint32_t>> ranges;
    ranges.reserve(blocks.size());

    std::uint32_t total = 0;

    for (const auto& [id, count] : blocks)
    {
        ranges.emplace_back(id, id + count);
        total += count;

        CHECK(array.get_index(id) == id);
    }

    std::sort(ranges.begin(), ranges.end());

    for (std::size_t i = 1; i < ranges.size(); ++i)
    {
        CHECK(ranges[i - 1].second <= ranges[i].first);
    }

    CHECK(array.get_size() == total);
}
} // namespace

TEST_CASE(
    "gpu_array: dense array swaps the last element into the freed index",
    "[graphics][gpu_array]")
{
    test_dense_array array(0);

    CHECK(array.get_size() == 0);

    std::vector<render_id> ids;
    for (std::uint32_t i = 0; i < 4; ++i)
    {
        render_id id = array.add();

        // A fresh element starts from a clean state.
        CHECK(array[id].value == 0);

        array[id].value = 10 * (i + 1);
        ids.push_back(id);

        CHECK(id == i);
        CHECK(array.get_index(id) == i);
    }

    CHECK(array.get_size() == 4);

    // Removing the second id moves the element that sits at the last index (id 3) into index 1.
    render_id moved = array.remove(ids[1]);

    CHECK(moved == ids[3]);
    CHECK(array.get_size() == 3);
    CHECK(array[ids[1]].value == 0);
    CHECK(array[ids[3]].value == 40);
    CHECK(array.get_index(ids[0]) == 0);
    CHECK(array.get_index(ids[3]) == 1);
    CHECK(array.get_index(ids[2]) == 2);

    // The freed dense index is what the next add fills; the id itself is recycled as well.
    render_id reused = array.add();

    CHECK(reused == ids[1]);
    CHECK(array.get_index(reused) == 3);
    CHECK(array[reused].value == 0);

    // Removing the element that already sits at the last index moves nothing.
    render_id last = array.get_id(array.get_size() - 1);

    CHECK(last == reused);
    CHECK(array.remove(last) == INVALID_RENDER_ID);
    CHECK(array.get_size() == 3);

    // Removing the element at the last index reports no move, all the way down to an empty array.
    while (array.get_size() > 1)
    {
        array.remove(array.get_id(0));
    }
    render_id final_id = array.get_id(0);

    CHECK(array.get_size() == 1);
    CHECK(array.remove(final_id) == INVALID_RENDER_ID);
    CHECK(array.get_size() == 0);
    CHECK(array[final_id].value == 0);
}

TEST_CASE("gpu_array: dense array stays compact after repeated removals", "[graphics][gpu_array]")
{
    test_dense_array array(0);

    std::vector<render_id> ids;
    for (std::uint32_t i = 0; i < 8; ++i)
    {
        render_id id = array.add();

        array[id].value = 100 + i;
        ids.push_back(id);
    }

    // Remove ids 0, 2, 4 and 6 in that order. Every removal swaps the current last element into
    // the vacated index, so the live ids stay compact instead of leaving holes behind.
    for (std::uint32_t i = 0; i < 8; i += 2)
    {
        array.remove(ids[i]);

        CHECK(array.get_size() == 7 - i / 2);
    }

    CHECK(array.get_index(ids[7]) == 0);
    CHECK(array.get_index(ids[1]) == 1);
    CHECK(array.get_index(ids[5]) == 2);
    CHECK(array.get_index(ids[3]) == 3);

    CHECK(array[ids[1]].value == 101);
    CHECK(array[ids[3]].value == 103);
    CHECK(array[ids[5]].value == 105);
    CHECK(array[ids[7]].value == 107);

    for (std::uint32_t i = 0; i < 8; i += 2)
    {
        CHECK(array[ids[i]].value == 0);
    }

    std::uint32_t visited = 0;
    array.each(
        [&](render_id, test_element&)
        {
            ++visited;
        });

    CHECK(visited == 4u);
}

TEST_CASE("gpu_array: sparse array recycles ids through a free list", "[graphics][gpu_array]")
{
    test_sparse_array array(0);

    render_id a = array.add();
    render_id b = array.add();
    render_id c = array.add();

    CHECK(a == 0);
    CHECK(b == 1);
    CHECK(c == 2);
    CHECK(array.get_size() == 3);

    array[a].value = 11;
    array[b].value = 22;
    array[c].value = 33;

    array.remove(b);

    CHECK(array.get_size() == 2);
    CHECK(array[b].value == 0);
    CHECK(array[a].value == 11);
    CHECK(array[c].value == 33);

    // index_allocator hands the most recently freed id out first, so no id may be duplicated while
    // it is still live.
    CHECK(array.add() == b);
    CHECK(array.get_size() == 3);
    CHECK(array[b].value == 0);

    array.remove(c);
    array.remove(a);

    CHECK(array.add() == a);
    CHECK(array.add() == c);
    CHECK(array.get_size() == 3);
}

TEST_CASE(
    "gpu_array: append array hands out consecutive ids and cannot remove",
    "[graphics][gpu_array]")
{
    test_append_array array(0);

    for (std::uint32_t i = 0; i < 8; ++i)
    {
        render_id id = array.add();

        CHECK(id == i);
        CHECK(array.get_size() == i + 1);
        CHECK(array[id].value == 0);
        CHECK(array.get_index(id) == id);
        CHECK(array.get_id(id) == id);

        array[id].value = i + 1;
    }

    // The append array has no holes, so ids, indices and iteration order all start at zero.
    std::uint32_t expected = 1;
    array.each(
        [&](render_id id, test_element& element)
        {
            CHECK(id == expected - 1);
            CHECK(element.value == expected);
            ++expected;
        });

    CHECK(expected == 9u);
}

TEST_CASE("gpu_array: block sparse array allocates and frees whole blocks", "[graphics][gpu_array]")
{
    test_block_sparse_array array(0);

    render_id first = array.add(3);

    CHECK(array.get_size() == 3);

    for (std::uint32_t i = 0; i < 3; ++i)
    {
        render_id id = first + i;

        CHECK(array[id].value == 0);
        array[id].value = 10 + i;
    }

    // add() without an argument allocates a single element block.
    render_id second = array.add();

    CHECK(array.get_size() == 4);

    // The two live blocks [first, first + 3) and [second, second + 1) must not overlap.
    const bool blocks_overlap = first <= second && second < first + 3;
    CHECK_FALSE(blocks_overlap);

    array[second].value = 99;

    // A block is released as a whole and the size shrinks by the block size, not by one.
    CHECK(array.remove(first) == INVALID_RENDER_ID);
    CHECK(array.get_size() == 1);

    for (std::uint32_t i = 0; i < 3; ++i)
    {
        CHECK(array[first + i].value == 0);
    }

    CHECK(array[second].value == 99);

    CHECK(array.remove(second) == INVALID_RENDER_ID);
    CHECK(array.get_size() == 0);
    CHECK(array[second].value == 0);
}

TEST_CASE("gpu_array: forwards constructor arguments to the allocator", "[graphics][gpu_array]")
{
    // The first constructor argument is the reserve size, every following argument is forwarded to
    // the allocator: gpu_array_dense_allocator(id_offset, index_offset) shifts the id space by 100.
    gpu_dense_array<test_element> array(0, 100);

    render_id id = array.add();

    CHECK(id == 100);
    CHECK(array.get_size() == 1);
    CHECK(array.get_capacity() == 0);
    CHECK(array.get_index(id) == 0);
    CHECK(array.get_id(0) == 100);

    CHECK(array.remove(id) == INVALID_RENDER_ID);
    CHECK(array.get_size() == 0);
}

TEST_CASE("gpu_array: a zero reserve size leaves the buffers unallocated", "[graphics][gpu_array]")
{
    // Unit tests run without a render device. A zero reserve size must skip reserve() so that
    // add/remove never creates a GPU buffer; the capacity only grows once upload() resizes.
    test_dense_array array(0);

    CHECK(array.get_capacity() == 0);

    render_id id = array.add();

    CHECK(array.get_size() == 1);
    CHECK(array.get_capacity() == 0);

    array.remove(id);

    CHECK(array.get_size() == 0);
    CHECK(array.get_capacity() == 0);
}

TEST_CASE(
    "gpu_array: clear drops every element and restarts id allocation",
    "[graphics][gpu_array]")
{
    std::unordered_map<render_id, std::uint32_t> empty;

    test_dense_array dense(0);
    for (std::uint32_t i = 0; i < 4; ++i)
    {
        dense.add();
    }

    dense.clear();

    CHECK(dense.get_size() == 0);
    check_each_matches(dense, empty);

    CHECK(dense.add() == 0);
    CHECK(dense.get_index(0) == 0);

    test_sparse_array sparse(0);
    render_id sparse_id = sparse.add();
    sparse.remove(sparse_id);
    sparse.add();

    sparse.clear();

    CHECK(sparse.get_size() == 0);
    check_each_matches(sparse, empty);

    // The free list is gone as well, so reused ids start from zero again.
    CHECK(sparse.add() == 0);

    test_append_array append(0);
    append.add();
    append.add();
    append.clear();

    CHECK(append.get_size() == 0);
    check_each_matches(append, empty);
    CHECK(append.add() == 0);

    test_block_sparse_array block(0);
    block.add(3);
    block.clear();

    CHECK(block.get_size() == 0);
    check_each_matches(block, empty);

    // A cleared block allocator gets its arena back and all block bookkeeping is dropped.
    render_id block_id = block.add(2);
    std::unordered_map<render_id, std::uint32_t> one_block = {{block_id, 2}};

    CHECK(block.get_size() == 2);
    check_block_layout(block, one_block);
}

TEST_CASE("gpu_array: dense array survives repeated random add/remove", "[graphics][gpu_array]")
{
    test_dense_array array(0);

    std::unordered_map<render_id, std::uint32_t> live;
    std::mt19937 rng(0xDEC0DEu);
    std::uint32_t next_value = 1;

    constexpr std::size_t max_live_count = 48;

    for (std::uint32_t step = 0; step < 1000; ++step)
    {
        const bool can_add = live.size() < max_live_count;

        // Keep the array growing while it is small and shrinking while it is large.
        const bool do_add = live.empty() || (can_add && (rng() % 3u) != 0);

        if (do_add)
        {
            render_id id = array.add();

            // A new id must never alias a live element, and a recycled one must be reset.
            REQUIRE(!live.contains(id));
            CHECK(array[id].value == 0);

            array[id].value = next_value;
            live.emplace(id, next_value);
            ++next_value;
        }
        else
        {
            auto target = live.begin();
            std::advance(target, static_cast<std::ptrdiff_t>(rng() % live.size()));

            render_id id = target->first;

            // The element that currently occupies the last dense index is the one the allocator
            // swaps into the freed index; if that is the removed id itself nothing moves.
            render_id last = array.get_id(array.get_size() - 1);
            render_id expected = last == id ? INVALID_RENDER_ID : last;

            CHECK(array.remove(id) == expected);
            CHECK(array[id].value == 0);

            live.erase(target);
        }

        CHECK(array.get_size() == static_cast<std::uint32_t>(live.size()));

        check_dense_layout(array, live);
        check_each_matches(array, live);
    }

    // Draining the array must keep the same invariants down to the last element.
    while (!live.empty())
    {
        render_id id = live.begin()->first;
        render_id last = array.get_id(array.get_size() - 1);
        render_id expected = last == id ? INVALID_RENDER_ID : last;

        CHECK(array.remove(id) == expected);
        live.erase(id);

        CHECK(array.get_size() == static_cast<std::uint32_t>(live.size()));
        check_dense_layout(array, live);
    }

    CHECK(array.get_size() == 0);
    check_each_matches(array, live);

    // The fully drained array can be reused: the single new element owns index 0.
    render_id revived = array.add();

    CHECK(array.get_size() == 1);
    CHECK(array.get_id(0) == revived);
    CHECK(array.get_index(revived) == 0);
}

TEST_CASE("gpu_array: sparse array survives repeated random add/remove", "[graphics][gpu_array]")
{
    test_sparse_array array(0);

    std::unordered_map<render_id, std::uint32_t> live;
    std::mt19937 rng(0x51A25Eu);
    std::uint32_t next_value = 1;

    constexpr std::size_t max_live_count = 48;

    for (std::uint32_t step = 0; step < 1000; ++step)
    {
        const bool can_add = live.size() < max_live_count;
        const bool do_add = live.empty() || (can_add && (rng() % 3u) != 0);

        if (do_add)
        {
            render_id id = array.add();

            REQUIRE(!live.contains(id));
            CHECK(array[id].value == 0);

            array[id].value = next_value;
            live.emplace(id, next_value);
            ++next_value;
        }
        else
        {
            auto target = live.begin();
            std::advance(target, static_cast<std::ptrdiff_t>(rng() % live.size()));

            render_id id = target->first;

            array.remove(id);

            CHECK(array[id].value == 0);

            live.erase(target);
        }

        CHECK(array.get_size() == static_cast<std::uint32_t>(live.size()));

        check_sparse_layout(array, live);
        check_each_matches(array, live);
    }
}

TEST_CASE(
    "gpu_array: block sparse array survives repeated random add/remove",
    "[graphics][gpu_array]")
{
    // A block allocator arena large enough that fragmentation cannot make a small block fail.
    test_block_sparse_array array(0, 4096);

    // Both maps are keyed by id: blocks stores the size of every live block, values stores the
    // payload of every live element, which is one entry per id inside each block.
    std::unordered_map<render_id, std::uint32_t> blocks;
    std::unordered_map<render_id, std::uint32_t> values;

    std::mt19937 rng(0xB10C5EEDu);
    std::uint32_t next_value = 1;
    std::uint32_t live_area = 0;

    constexpr std::uint32_t max_live_area = 1024;

    for (std::uint32_t step = 0; step < 400; ++step)
    {
        const bool can_add = live_area + 4 <= max_live_area && blocks.size() < 16;
        const bool do_add = blocks.empty() || (can_add && (rng() % 3u) != 0);

        if (do_add)
        {
            std::uint32_t count = 1 + (rng() % 4u);
            render_id id = array.add(count);

            // A live block must never be handed out twice.
            REQUIRE(!blocks.contains(id));

            blocks.emplace(id, count);
            live_area += count;

            for (std::uint32_t i = 0; i < count; ++i)
            {
                render_id element_id = id + i;

                REQUIRE(!values.contains(element_id));
                CHECK(array[element_id].value == 0);

                array[element_id].value = next_value;
                values.emplace(element_id, next_value);
                ++next_value;
            }
        }
        else
        {
            auto target = blocks.begin();
            std::advance(target, static_cast<std::ptrdiff_t>(rng() % blocks.size()));

            render_id id = target->first;
            std::uint32_t count = target->second;

            CHECK(array.remove(id) == INVALID_RENDER_ID);

            for (std::uint32_t i = 0; i < count; ++i)
            {
                render_id element_id = id + i;

                REQUIRE(values.contains(element_id));
                CHECK(array[element_id].value == 0);

                values.erase(element_id);
            }

            live_area -= count;
            blocks.erase(target);
        }

        check_block_layout(array, blocks);
        check_each_matches(array, values);
    }
}
} // namespace violet::test
