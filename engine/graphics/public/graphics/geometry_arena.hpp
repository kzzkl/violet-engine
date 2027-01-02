#pragma once

#include "common/allocator.hpp"
#include "common/utility.hpp"
#include "graphics/render_device.hpp"
#include "math/math.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cstdint>
#include <optional>
#include <vector>

namespace violet
{
class slab_allocator
{
public:
    struct allocation
    {
        std::uint32_t slab;
        std::uint32_t slot;
        std::uint32_t offset;
    };

    static constexpr std::uint32_t min_class_size = 256;
    static constexpr std::uint32_t max_class_size = 16 * 1024 * 1024;

    slab_allocator(std::uint32_t size, std::uint32_t alignment);

    std::optional<allocation> allocate(std::uint32_t size);

    void free(const allocation& allocation);

    bool is_empty() const noexcept
    {
        return m_slabs.size() == m_empty_slab_count;
    }

    std::uint32_t get_max_allocation_size() const noexcept;

private:
    struct slab
    {
    public:
        slab(
            std::uint32_t offset,
            std::uint32_t slot_size,
            std::uint32_t slot_count,
            std::uint32_t class_index)
            : m_offset(offset),
              m_slot_size(slot_size),
              m_slot_count(slot_count),
              m_free_count(slot_count),
              m_class_index(class_index),
              m_bits((slot_count + 63) / 64)
        {
            if (m_slot_count % 64 != 0)
            {
                m_bits.back() |= UINT64_MAX << (m_slot_count % 64);
            }
        }

        std::uint32_t allocate_slot()
        {
            for (std::uint32_t w = 0; w < m_bits.size(); ++w)
            {
                std::uint64_t inv = ~m_bits[w];

                if (inv != 0)
                {
                    auto bit = std::countr_zero(inv);
                    std::uint32_t index = (w * 64) + bit;

                    m_bits[w] |= 1ull << bit;
                    --m_free_count;

                    return index;
                }
            }

            return UINT32_MAX;
        }

        void free_slot(std::uint32_t slot)
        {
            assert(slot < m_slot_count);

            m_bits[slot / 64] &= ~(1ull << (slot % 64));
            ++m_free_count;
        }

        std::uint32_t get_offset() const noexcept
        {
            return m_offset;
        }

        std::uint32_t get_slot_offset(std::uint32_t slot) const noexcept
        {
            return m_offset + (slot * m_slot_size);
        }

        std::uint32_t get_free_count() const noexcept
        {
            return m_free_count;
        }

        std::uint32_t get_class_index() const noexcept
        {
            return m_class_index;
        }

        bool is_empty() const noexcept
        {
            return m_free_count == m_slot_count;
        }

    private:
        std::uint32_t m_offset;
        std::uint32_t m_slot_size;
        std::uint32_t m_slot_count;
        std::uint32_t m_free_count;
        std::uint32_t m_class_index;
        std::vector<std::uint64_t> m_bits;
    };

    struct size_class_table
    {
        std::array<std::uint32_t, 64> class_sizes{};

        std::uint32_t count{0};

        std::uint32_t get_class_index(std::uint32_t size) const
        {
            auto iter = std::lower_bound(class_sizes.begin(), class_sizes.begin() + count, size);
            return iter == class_sizes.begin() + count ?
                       UINT32_MAX :
                       static_cast<std::uint32_t>(iter - class_sizes.begin());
        }

        std::uint32_t get_class_size(std::uint32_t index) const
        {
            return class_sizes[index];
        }
    };

    std::uint32_t get_slab_size(std::uint32_t class_size) const;

    std::uint32_t allocate_slab(std::uint32_t class_index);

    size_class_table m_table;

    std::vector<slab> m_slabs;
    std::vector<std::vector<std::uint32_t>> m_class_open_slabs;

    std::uint32_t m_size;
    std::uint32_t m_alignment;

    std::uint32_t m_empty_slab_count{0};

    std::uint32_t m_offset{0};
};

class page_allocator
{
public:
    using allocation = buffer_allocation;

    page_allocator(std::uint32_t size, std::uint32_t alignment)
        : m_allocator(size),
          m_size(size),
          m_alignment(alignment)
    {
    }

    std::optional<allocation> allocate(std::uint32_t size)
    {
        size = align_up(size, m_alignment);
        return m_allocator.allocate(size);
    }

    void free(const allocation& allocation)
    {
        m_allocator.free(allocation);
    }

    bool is_empty() const noexcept
    {
        return false;
    }

    std::uint32_t get_max_allocation_size() const noexcept
    {
        return m_size;
    }

private:
    buffer_allocator m_allocator;

    std::uint32_t m_size;
    std::uint32_t m_alignment;
};

struct geometry_arena_allocation
{
    static constexpr std::uint32_t dedicated_arena = 0x7F;

    // bits 0-6: arena index (0x7F = dedicated), bits 7-31: allocation index
    std::uint32_t allocation{UINT32_MAX};
    std::uint32_t offset{0};

    bool is_dedicated() const noexcept
    {
        assert(*this);
        return (allocation & 0x7F) == dedicated_arena;
    }

    void reset() noexcept
    {
        allocation = UINT32_MAX;
        offset = 0;
    }

    std::uint32_t get_arena() const noexcept
    {
        assert(*this);
        return allocation & 0x7F;
    }

    std::uint32_t get_allocation_index() const noexcept
    {
        assert(*this);
        return allocation >> 7;
    }

    operator bool() const noexcept
    {
        return allocation != UINT32_MAX;
    }
};

template <typename Allocator>
class geometry_arena_pool
{
public:
    geometry_arena_pool(
        std::string_view name,
        std::uint32_t arena_size,
        std::uint32_t arena_alignment,
        std::uint32_t max_arena_count,
        rhi_buffer_flags buffer_flags = 0,
        bool allow_dedicated = false)
        : m_arena_size(arena_size),
          m_arena_alignment(arena_alignment),
          m_max_arena_count(max_arena_count),
          m_buffer_flags(buffer_flags),
          m_allow_dedicated(allow_dedicated)
    {
        // geometry_allocation stores the arena index in 7 bits.
        assert(max_arena_count <= (1u << 7));

        m_max_allocation_size = Allocator(arena_size, arena_alignment).get_max_allocation_size();
    }

    std::optional<geometry_arena_allocation> allocate(std::uint32_t size)
    {
        if (size > m_max_allocation_size)
        {
            if (!m_allow_dedicated)
            {
                return std::nullopt;
            }

            return allocate_dedicated(size);
        }

        std::optional<allocation> allocation = std::nullopt;
        std::uint32_t arena = UINT32_MAX;

        for (std::uint32_t i = 0; i < m_allocators.size(); ++i)
        {
            allocation = m_allocators[i].allocate(size);
            if (allocation)
            {
                arena = i;
                break;
            }
        }

        if (!allocation)
        {
            if (m_allocators.size() >= m_max_arena_count)
            {
                return std::nullopt;
            }

            m_allocators.emplace_back(m_arena_size, m_arena_alignment);

            if (m_buffer_flags != 0)
            {
                auto buffer = render_device::instance().create_buffer(
                    m_name + " Arena " + std::to_string(m_buffers.size()),
                    {
                        .size = m_arena_size,
                        .flags = m_buffer_flags,
                    });

                m_buffers.emplace_back(std::move(buffer));
            }

            allocation = m_allocators.back().allocate(size);
            if (allocation)
            {
                arena = static_cast<std::uint32_t>(m_allocators.size()) - 1;
            }
        }

        if (allocation)
        {
            std::uint32_t allocation_index = 0;
            if (m_free_allocations.empty())
            {
                allocation_index = static_cast<std::uint32_t>(m_allocations.size());
                m_allocations.emplace_back();
            }
            else
            {
                allocation_index = m_free_allocations.back();
                m_free_allocations.pop_back();
            }

            m_allocations[allocation_index] = *allocation;

            assert(arena < (1u << 7));
            assert(allocation_index < (1u << 25));

            return geometry_arena_allocation{
                .allocation = (allocation_index << 7) | arena,
                .offset = allocation->offset,
            };
        }

        return std::nullopt;
    }

    void free(const geometry_arena_allocation& allocation)
    {
        if (allocation.is_dedicated())
        {
            free_dedicated(allocation);
            return;
        }

        std::uint32_t arena = allocation.get_arena();
        std::uint32_t allocation_index = allocation.get_allocation_index();

        assert(arena < m_allocators.size());
        assert(allocation_index < m_allocations.size());
        assert(std::ranges::find(m_free_allocations, allocation_index) == m_free_allocations.end());

        m_allocators[arena].free(m_allocations[allocation_index]);
        m_free_allocations.push_back(allocation_index);
    }

    rhi_buffer* get_buffer(const geometry_arena_allocation& allocation) const
    {
        assert(allocation);

        if (allocation.is_dedicated())
        {
            return m_dedicated_arenas[allocation.get_allocation_index()].get();
        }

        return get_buffer(allocation.get_arena());
    }

    rhi_buffer* get_buffer(std::uint32_t arena) const
    {
        assert(arena < m_buffers.size());
        return m_buffers[arena].get();
    }

    template <typename F>
    void each_buffer(F&& fn)
    {
        for (auto& buffer : m_buffers)
        {
            fn(buffer.get());
        }

        for (auto& buffer : m_dedicated_arenas)
        {
            fn(buffer.get());
        }
    }

    std::size_t get_buffer_count() const noexcept
    {
        return m_buffers.size() + m_dedicated_arenas.size();
    }

    bool is_empty() const noexcept
    {
        return m_allocations.empty();
    }

private:
    using allocator = Allocator;
    using allocation = Allocator::allocation;

    geometry_arena_allocation allocate_dedicated(std::uint32_t size)
    {
        std::uint32_t index = m_dedicated_arena_allocator.allocate();
        if (m_dedicated_arenas.size() <= index)
        {
            m_dedicated_arenas.resize(math::next_power_of_two(index));
        }

        m_dedicated_arenas[index] = render_device::instance().create_buffer(
            m_name + " Dedicated " + std::to_string(index),
            {
                .size = size,
                .flags = m_buffer_flags,
            });

        return geometry_arena_allocation{
            .allocation = geometry_arena_allocation::dedicated_arena | index,
        };
    }

    void free_dedicated(const geometry_arena_allocation& allocation)
    {
        std::uint32_t index = allocation.get_allocation_index();

        m_dedicated_arenas[index] = nullptr;
        m_dedicated_arena_allocator.free(index);
    }

    std::vector<Allocator> m_allocators;
    std::vector<rhi_ptr<rhi_buffer>> m_buffers;

    std::vector<allocation> m_allocations;
    std::vector<std::uint32_t> m_free_allocations;

    std::uint32_t m_arena_size{0};
    std::uint32_t m_arena_alignment{16};
    std::uint32_t m_max_arena_count{0};
    std::uint32_t m_max_allocation_size{0};

    rhi_buffer_flags m_buffer_flags{0};

    std::vector<rhi_ptr<rhi_buffer>> m_dedicated_arenas;
    index_allocator m_dedicated_arena_allocator;

    bool m_allow_dedicated{false};

    std::string m_name{"Geometry"};
};
} // namespace violet