#include "graphics/geometry_arena.hpp"
#include "common/utility.hpp"

namespace violet
{
slab_allocator::slab_allocator(std::uint32_t size, std::uint32_t alignment)
    : m_size(size),
      m_alignment(alignment)
{
    assert(std::has_single_bit(alignment));

    std::uint32_t class_size = min_class_size;

    while (class_size <= max_class_size && m_table.count < m_table.class_sizes.size() &&
           get_slab_size(class_size) <= m_size)
    {
        m_table.class_sizes[m_table.count++] = class_size;

        std::uint32_t next = (class_size * 5 + 3) / 4; // 1.25x
        next = (next + alignment - 1) & ~(alignment - 1);
        class_size = std::max(next, class_size + 16);
    }

    if (m_table.count > 0 && m_table.count < m_table.class_sizes.size() &&
        m_table.class_sizes[m_table.count - 1] != max_class_size &&
        get_slab_size(max_class_size) <= m_size)
    {
        m_table.class_sizes[m_table.count++] = max_class_size;
    }

    m_class_open_slabs.resize(m_table.count);
}

std::optional<slab_allocator::allocation> slab_allocator::allocate(std::uint32_t size)
{
    if (size > max_class_size)
    {
        return std::nullopt;
    }

    size = align_up(size, m_alignment);

    std::uint32_t class_index = m_table.get_class_index(size);

    if (class_index >= m_table.count)
    {
        return std::nullopt;
    }

    std::uint32_t slab_index;

    if (m_class_open_slabs[class_index].empty())
    {
        slab_index = allocate_slab(class_index);
    }
    else
    {
        slab_index = m_class_open_slabs[class_index].back();
        if (m_slabs[slab_index].get_free_count() == 1)
        {
            m_class_open_slabs[class_index].pop_back();
        }
    }

    if (slab_index == UINT32_MAX)
    {
        return std::nullopt;
    }

    auto& slab = m_slabs[slab_index];

    if (slab.is_empty())
    {
        --m_empty_slab_count;
    }

    std::uint32_t slot = slab.allocate_slot();

    return allocation{
        .slab = slab_index,
        .slot = slot,
        .offset = slab.get_slot_offset(slot),
    };
}

void slab_allocator::free(const allocation& allocation)
{
    assert(allocation.slab < m_slabs.size());

    auto& slab = m_slabs[allocation.slab];
    slab.free_slot(allocation.slot);

    if (slab.is_empty())
    {
        ++m_empty_slab_count;
    }

    if (slab.get_free_count() == 1)
    {
        m_class_open_slabs[slab.get_class_index()].push_back(allocation.slab);
    }
}

std::uint32_t slab_allocator::get_max_allocation_size() const noexcept
{
    return m_table.count > 0 ? m_table.class_sizes[m_table.count - 1] : 0;
}

std::uint32_t slab_allocator::get_slab_size(std::uint32_t class_size) const
{
    constexpr std::uint32_t slab_target = 16 * 1024 * 1024;
    constexpr std::uint32_t slab_align = 64 * 1024;

    std::uint32_t slot_count = slab_target / class_size;
    slot_count = std::clamp(slot_count, 2u, 256u);

    std::uint32_t bytes = class_size * slot_count;
    return (bytes + slab_align - 1) & ~(slab_align - 1);
}

std::uint32_t slab_allocator::allocate_slab(std::uint32_t class_index)
{
    std::uint32_t class_size = m_table.get_class_size(class_index);
    std::uint32_t slab_size = get_slab_size(class_size);

    if (m_offset + slab_size > m_size)
    {
        return UINT32_MAX;
    }

    std::uint32_t slab_index = static_cast<std::uint32_t>(m_slabs.size());

    m_slabs.emplace_back(m_offset, class_size, slab_size / class_size, class_index);
    m_class_open_slabs[class_index].push_back(slab_index);
    ++m_empty_slab_count;

    m_offset += slab_size;

    return slab_index;
}
} // namespace violet