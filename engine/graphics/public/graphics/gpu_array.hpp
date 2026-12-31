#pragma once

#include "common/allocator.hpp"
#include "graphics/gpu_buffer_uploader.hpp"
#include "graphics/graphics_commom.hpp"
#include "graphics/resources/buffer.hpp"
#include "math/math.hpp"
#include <array>

namespace violet
{
template <typename T>
struct gpu_field_traits
{
    static constexpr auto stages = []
    {
        if constexpr (requires { T::stages; })
        {
            return T::stages;
        }
        else
        {
            return RHI_PIPELINE_STAGE_VERTEX | RHI_PIPELINE_STAGE_FRAGMENT |
                   RHI_PIPELINE_STAGE_COMPUTE;
        }
    }();

    static constexpr auto access = []
    {
        if constexpr (requires { T::access; })
        {
            return T::access;
        }
        else
        {
            return RHI_ACCESS_SHADER_READ;
        }
    }();

    static constexpr std::string_view name = []
    {
        if constexpr (requires { T::name; })
        {
            return T::name;
        }
        else
        {
            return std::string_view{"Unknown"};
        }
    }();
};

template <typename... Fields>
struct gpu_element_fields
{
public:
    using fields_type = std::tuple<Fields...>;
    using fields_array_type = std::tuple<std::vector<Fields>...>;

    static constexpr std::uint32_t count = sizeof...(Fields);
    static constexpr std::uint32_t mask_all = (1u << count) - 1u;

    static_assert(count > 0 && count <= 16);

    template <typename T>
    static constexpr bool has_field()
    {
        return (std::is_same_v<std::remove_cvref_t<T>, Fields> || ...);
    }

    template <typename T>
    static consteval std::size_t get_field_index()
    {
        static_assert(has_field<T>(), "Field does not exist");

        return []<std::size_t... I>(std::index_sequence<I...>)
        {
            constexpr bool matches[] = {std::is_same_v<T, std::tuple_element_t<I, fields_type>>...};

            for (std::size_t i = 0; i < sizeof...(I); ++i)
            {
                if (matches[i])
                {
                    return i;
                }
            }

            return sizeof...(I);
        }(std::make_index_sequence<std::tuple_size_v<fields_type>>{});
    }

    template <typename T>
    gpu_element_fields& set(const T& field)
    {
        static_assert(has_field<T>(), "Field does not exist");

        constexpr auto index = get_field_index<T>();
        *(std::get<index>(m_fields) + m_index) = field;

        return *this;
    }

    template <typename Func>
    static constexpr void each(Func&& func)
    {
        each_impl(
            std::forward<Func>(func),
            std::make_index_sequence<std::tuple_size_v<fields_type>>{});
    }

    template <typename T>
    void set_pointer(T* pointer)
    {
        static_assert(has_field<T>(), "Field does not exist");

        constexpr auto index = get_field_index<T>();
        std::get<index>(m_fields) = pointer;
    }

    void set_index(std::size_t index)
    {
        m_index = index;
    }

private:
    template <typename Func, std::size_t... I>
    static constexpr void each_impl(Func&& func, std::index_sequence<I...> seq)
    {
        (func.template operator()<std::tuple_element_t<I, fields_type>, I>(), ...);
    }

    std::tuple<Fields*...> m_fields;
    std::size_t m_index{0};
};

namespace gpu_array_concepts
{
template <typename Allocator>
concept removable = requires(Allocator allocator) { allocator.remove(std::declval<render_id>()); };

template <typename Allocator>
concept swap_removable = requires(Allocator allocator) {
    { allocator.remove(std::declval<render_id>()) } -> std::same_as<render_id>;
};

template <typename Allocator>
concept index_remappable = requires(Allocator allocator) {
    { allocator.get_index(std::declval<render_id>()) } -> std::same_as<std::uint32_t>;
};

template <typename Allocator>
concept bulk_allocatable = requires(Allocator allocator) {
    { allocator.add(std::declval<std::uint32_t>()) } -> std::same_as<render_id>;
};
} // namespace gpu_array_concepts

template <typename Element, typename Allocator>
class gpu_array
{
public:
    using fields_type = Element::fields;
    using element_type = Element;

    using allocator_type = Allocator;

    template <typename... Args>
    gpu_array(std::uint32_t reserve_size = 16, Args&&... args)
        : m_allocator(std::forward<Args>(args)...)
    {
        if (reserve_size != 0)
        {
            reserve(reserve_size);
        }
    }

    render_id add()
        requires(!gpu_array_concepts::bulk_allocatable<Allocator>)
    {
        render_id id = m_allocator.add();

        if (m_objects.size() <= id)
        {
            m_objects.resize(math::next_power_of_two(id + 1));
        }

        assert(!m_objects[id].is_valid());
        m_objects[id].flags = ELEMENT_FLAG_VALID;
        mark_dirty(id);

        ++m_size;

        return id;
    }

    render_id add(std::uint32_t count = 1)
        requires(gpu_array_concepts::bulk_allocatable<Allocator>)
    {
        render_id id = m_allocator.add(count);

        if (m_objects.size() <= id + count)
        {
            m_objects.resize(math::next_power_of_two(id + count + 1));
        }

        for (std::uint32_t i = 0; i < count; ++i)
        {
            assert(!m_objects[id + i].is_valid());
            m_objects[id + i].flags = ELEMENT_FLAG_VALID;
            mark_dirty(id + i);
        }

        m_size += count;

        return id;
    }

    render_id remove(render_id id)
        requires(gpu_array_concepts::removable<Allocator>)
    {
        if constexpr (gpu_array_concepts::swap_removable<Allocator>)
        {
            --m_size;

            m_objects[id].element = {};
            m_objects[id].flags = ELEMENT_FLAG_NONE;

            render_id moved = m_allocator.remove(id);

            if (moved != id)
            {
                mark_dirty(moved);
                return moved;
            }
        }
        else if constexpr (gpu_array_concepts::bulk_allocatable<Allocator>)
        {
            std::uint32_t count = m_allocator.get_count(id);
            m_size -= count;

            for (std::uint32_t i = 0; i < count; ++i)
            {
                m_objects[id + i].element = {};
                m_objects[id + i].flags = ELEMENT_FLAG_NONE;
            }

            m_allocator.remove(id);
        }
        else
        {
            --m_size;

            m_objects[id].element = {};
            m_objects[id].flags = ELEMENT_FLAG_NONE;

            m_allocator.remove(id);
        }

        return INVALID_RENDER_ID;
    }

    void clear()
    {
        m_objects.clear();
        m_dirty_objects.clear();
        m_allocator.clear();

        m_size = 0;
    }

    void mark_dirty(render_id id)
    {
        auto& object = m_objects[id];

        assert(object.is_valid());

        if (!object.is_dirty())
        {
            object.flags |= ELEMENT_FLAG_DIRTY;
            m_dirty_objects.push_back(id);
        }
    }

    element_type& operator[](render_id id)
    {
        return m_objects[id].element;
    }

    const element_type& operator[](render_id id) const
    {
        return m_objects[id].element;
    }

    template <typename GetFields>
    bool upload(gpu_buffer_uploader& uploader, GetFields&& get_fields, bool update_all = false)
    {
        if (m_dirty_objects.empty())
        {
            return false;
        }

        bool need_resize = false;

        std::uint32_t high_water_mark = get_high_water_mark();

        if (high_water_mark > get_capacity())
        {
            reserve(high_water_mark);
            need_resize = true;
        }

        if (update_all || need_resize)
        {
            typename fields_type::fields_array_type arrays;

            fields_type fields;

            fields_type::each(
                [&]<typename T, std::size_t I>()
                {
                    auto& array = std::get<I>(arrays);

                    array.resize(high_water_mark);
                    fields.template set_pointer<T>(array.data());
                });

            each_valid_object(
                [&](render_id id)
                {
                    auto& object = m_objects[id];

                    fields.set_index(get_index(id));

                    get_fields(object.element, fields);

                    object.flags &= ~ELEMENT_FLAG_DIRTY;
                });

            fields_type::each(
                [&]<typename T, std::size_t I>()
                {
                    auto& array = std::get<I>(arrays);

                    rhi_buffer_region region = {
                        .size = array.size() * sizeof(T),
                    };

                    uploader.upload(
                        m_buffers[I]->get_rhi(),
                        array.data(),
                        region.size,
                        region,
                        gpu_field_traits<T>::stages,
                        gpu_field_traits<T>::access);
                });
        }
        else
        {
            typename fields_type::fields_type data;

            fields_type fields;

            fields_type::each(
                [&]<typename T, std::size_t I>()
                {
                    fields.template set_pointer<T>(&std::get<I>(data));
                });

            for (render_id id : m_dirty_objects)
            {
                auto& object = m_objects[id];

                if (!object.is_valid() || !object.is_dirty())
                {
                    continue;
                }

                get_fields(object.element, fields);

                object.flags &= ~ELEMENT_FLAG_DIRTY;

                std::uint32_t index = get_index(id);

                fields_type::each(
                    [&]<typename T, std::size_t I>()
                    {
                        rhi_buffer_region region = {
                            .offset = index * sizeof(T),
                            .size = sizeof(T),
                        };

                        uploader.upload(
                            m_buffers[I]->get_rhi(),
                            &std::get<I>(data),
                            region.size,
                            region,
                            gpu_field_traits<T>::stages,
                            gpu_field_traits<T>::access);
                    });
            }
        }

        m_dirty_objects.clear();

        return need_resize;
    }

    std::uint32_t get_size() const noexcept
    {
        return m_size;
    }

    std::uint32_t get_capacity() const noexcept
    {
        return m_capacity;
    }

    std::uint32_t get_high_water_mark() const noexcept
    {
        return m_allocator.get_high_water_mark();
    }

    template <typename T>
    rhi_buffer* get_buffer() const noexcept
    {
        constexpr auto index = fields_type::template get_field_index<T>();
        return m_buffers[index]->get_rhi();
    }

    rhi_buffer* get_buffer() const noexcept
        requires(fields_type::count == 1)
    {
        return m_buffers[0]->get_rhi();
    }

    render_id get_id(std::uint32_t index) const
    {
        if constexpr (gpu_array_concepts::index_remappable<Allocator>)
        {
            return m_allocator.get_id(index);
        }
        else
        {
            return index;
        }
    }

    std::uint32_t get_index(render_id id) const
    {
        if constexpr (gpu_array_concepts::index_remappable<Allocator>)
        {
            return m_allocator.get_index(id);
        }
        else
        {
            return id;
        }
    }

    template <typename F>
    void each(F&& fn) const
    {
        each_valid_object(
            [&](render_id id)
            {
                fn(id, m_objects[id].element);
            });
    }

    template <typename F>
    void each(F&& fn)
    {
        each_valid_object(
            [&](render_id id)
            {
                fn(id, m_objects[id].element);
            });
    }

private:
    enum element_flag
    {
        ELEMENT_FLAG_NONE = 0,
        ELEMENT_FLAG_VALID = 1 << 0,
        ELEMENT_FLAG_DIRTY = 1 << 1,
    };
    using element_flags = std::uint32_t;

    struct object
    {
        element_type element;
        element_flags flags{ELEMENT_FLAG_NONE};

        bool is_dirty() const noexcept
        {
            return (flags & ELEMENT_FLAG_DIRTY) != 0;
        }

        bool is_valid() const noexcept
        {
            return (flags & ELEMENT_FLAG_VALID) != 0;
        }
    };

    template <typename F>
    void each_valid_object(F&& fn) const
    {
        for (std::uint32_t i = 0; i < m_objects.size(); ++i)
        {
            if (m_objects[i].is_valid())
            {
                fn(i);
            }
        }
    }

    void reserve(std::uint32_t object_count)
    {
        m_capacity = math::next_power_of_two(object_count);

        fields_type::each(
            [&]<typename T, std::size_t I>()
            {
                m_buffers[I] = std::make_unique<structured_buffer>(
                    gpu_field_traits<T>::name.data(),
                    m_capacity * sizeof(T),
                    RHI_BUFFER_STORAGE | RHI_BUFFER_TRANSFER_DST);
            });
    }

    std::vector<object> m_objects;
    std::vector<render_id> m_dirty_objects;

    std::array<std::unique_ptr<structured_buffer>, fields_type::count> m_buffers;
    std::uint32_t m_capacity{0};

    allocator_type m_allocator;

    std::uint32_t m_size{0};
};

class gpu_array_append_allocator
{
public:
    render_id add()
    {
        return m_size++;
    }

    void clear()
    {
        m_size = 0;
    }

    std::uint32_t get_high_water_mark() const noexcept
    {
        return m_size;
    }

private:
    std::uint32_t m_size{0};
};

template <typename Element>
using gpu_append_array = gpu_array<Element, gpu_array_append_allocator>;

class gpu_array_dense_allocator
{
public:
    gpu_array_dense_allocator(std::uint32_t id_offset = 0, std::uint32_t index_offset = 0)
        : m_index_to_id(index_offset, INVALID_RENDER_ID),
          m_allocator(id_offset)
    {
    }

    render_id add()
    {
        render_id id = m_allocator.allocate();
        assert(id != index_allocator::no_space);

        if (m_id_to_index.size() <= id)
        {
            m_id_to_index.resize(id + 1);
        }

        m_id_to_index[id] = static_cast<std::uint32_t>(m_index_to_id.size());
        m_index_to_id.push_back(id);

        return id;
    }

    render_id remove(render_id id)
    {
        render_id last_id = m_index_to_id.back();
        if (last_id != id)
        {
            std::uint32_t index = m_id_to_index[id];

            m_index_to_id[index] = last_id;
            m_id_to_index[last_id] = index;
        }

        m_index_to_id.pop_back();

        m_allocator.free(id);

        return last_id;
    }

    void clear()
    {
        m_id_to_index.clear();
        m_index_to_id.clear();
        m_allocator.reset();
    }

    std::uint32_t get_high_water_mark() const noexcept
    {
        return static_cast<std::uint32_t>(m_index_to_id.size());
    }

    render_id get_id(std::uint32_t index) const
    {
        return m_index_to_id[index];
    }

    std::uint32_t get_index(render_id id) const
    {
        return m_id_to_index[id];
    }

private:
    std::vector<std::uint32_t> m_id_to_index;
    std::vector<render_id> m_index_to_id;

    index_allocator m_allocator;
};

template <typename Element>
using gpu_dense_array = gpu_array<Element, gpu_array_dense_allocator>;

class gpu_array_sparse_allocator
{
public:
    render_id add()
    {
        render_id id = m_allocator.allocate();
        m_high_water_mark = std::max(m_high_water_mark, id + 1);
        return id;
    }

    void remove(render_id id)
    {
        m_allocator.free(id);
    }

    void clear()
    {
        m_allocator.reset();
        m_high_water_mark = 0;
    }

    std::uint32_t get_high_water_mark() const noexcept
    {
        return m_high_water_mark;
    }

private:
    index_allocator m_allocator;
    std::uint32_t m_high_water_mark{0};
};

template <typename Element>
using gpu_sparse_array = gpu_array<Element, gpu_array_sparse_allocator>;

class gpu_array_block_sparse_allocator
{
public:
    gpu_array_block_sparse_allocator(std::uint32_t max_size = 1024)
        : m_allocator(max_size)
    {
    }

    render_id add(std::uint32_t count = 1)
    {
        auto allocation = m_allocator.allocate(count);
        if (allocation.offset == buffer_allocator::no_space)
        {
            throw std::runtime_error("gpu_block_sparse_array no space.");
        }

        m_allocations.emplace(allocation.offset, allocation);

        m_high_water_mark = std::max(m_high_water_mark, allocation.offset + count);

        return allocation.offset;
    }

    void remove(render_id id)
    {
        assert(m_allocations.contains(id));

        m_allocator.free(m_allocations[id]);
        m_allocations.erase(id);
    }

    void clear()
    {
        m_allocations.clear();
        m_allocator.reset();
        m_high_water_mark = 0;
    }

    std::uint32_t get_high_water_mark() const noexcept
    {
        return m_high_water_mark;
    }

    std::uint32_t get_count(render_id id) const noexcept
    {
        return m_allocator.get_size(m_allocations.at(id));
    }

private:
    std::unordered_map<render_id, buffer_allocation> m_allocations;
    buffer_allocator m_allocator;

    std::uint32_t m_high_water_mark{0};
};

template <typename Element>
using gpu_block_sparse_array = gpu_array<Element, gpu_array_block_sparse_allocator>;
} // namespace violet