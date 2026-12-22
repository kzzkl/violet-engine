#pragma once

#include "graphics/render_device.hpp"
#include "rhi/rhi_utils.hpp"

namespace violet
{
template <typename Functor, typename Desc, typename Object>
concept create_functor = requires(Functor functor, const Desc& desc) {
    { functor(desc) } -> std::same_as<rhi_ptr<Object>>;
};

template <typename T>
struct transient_resource_traits
{
};

template <typename T>
class shared_allocator
{
public:
    using desc_type = transient_resource_traits<T>::desc_type;
    using object_type = T;

    template <typename CreateFunctor>
        requires create_functor<CreateFunctor, desc_type, T>
    T* allocate(const desc_type& desc, CreateFunctor&& create)
    {
        auto iter = m_objects.find(desc);
        if (iter != m_objects.end())
        {
            iter->second.last_used_frame = render_device::instance().get_frame_count();
            return iter->second.object.get();
        }

        m_objects[desc] = {
            .object = create(desc),
            .last_used_frame = render_device::instance().get_frame_count(),
        };

        return m_objects[desc].object.get();
    }

    void gc(std::size_t frame)
    {
        for (auto iter = m_objects.begin(); iter != m_objects.end();)
        {
            if (iter->second.last_used_frame < frame)
            {
                iter = m_objects.erase(iter);
            }
            else
            {
                ++iter;
            }
        }
    }

    void remove(const desc_type& desc)
    {
        auto iter = m_objects.find(desc);
        if (iter != m_objects.end())
        {
            m_objects.erase(desc);
        }
    }

private:
    struct wrapper
    {
        rhi_ptr<object_type> object;
        std::size_t last_used_frame;
    };

    using hash_type = transient_resource_traits<T>::hash_type;

    std::unordered_map<desc_type, wrapper, hash_type> m_objects;
};

template <typename T>
class unique_allocator
{
public:
    using desc_type = transient_resource_traits<T>::desc_type;
    using object_type = T;

    template <typename CreateFunctor>
    object_type* allocate(const desc_type& desc, CreateFunctor&& create)
    {
        auto& pool = m_pools[desc];

        if (pool.free_objects.empty())
        {
            pool.objects.push_back({
                .object = create(desc),
                .last_used_frame = render_device::instance().get_frame_count(),
            });
            pool.free_objects.push_back(pool.objects.back().object.get());
        }

        std::size_t index = pool.free_objects.size() - 1;
        object_type* result = pool.free_objects[index];
        pool.free_objects.pop_back();

        if (result == pool.objects[index].object.get())
        {
            pool.objects[index].last_used_frame = render_device::instance().get_frame_count();
        }

        return result;
    }

    void free(const desc_type& desc, object_type* object)
    {
        auto& pool = m_pools.at(desc);
        pool.free_objects.push_back(object);
    }

    void tick()
    {
        for (auto& [desc, pool] : m_pools)
        {
            pool.free_objects.clear();
            for (auto& object : pool.objects)
            {
                pool.free_objects.push_back(object.object.get());
            }
        }
    }

    void gc(std::size_t frame)
    {
        for (auto iter = m_pools.begin(); iter != m_pools.end();)
        {
            iter->second.objects.erase(
                std::remove_if(
                    iter->second.objects.begin(),
                    iter->second.objects.end(),
                    [frame](const auto& object)
                    {
                        return object.last_used_frame < frame;
                    }),
                iter->second.objects.end());

            if (iter->second.objects.empty())
            {
                iter = m_pools.erase(iter);
            }
            else
            {
                ++iter;
            }
        }
    }

private:
    struct wrapper
    {
        rhi_ptr<object_type> object;
        std::size_t last_used_frame;
    };

    struct object_pool
    {
        std::vector<wrapper> objects;
        std::vector<object_type*> free_objects;
    };

    using hash_type = transient_resource_traits<T>::hash_type;

    std::unordered_map<desc_type, object_pool, hash_type> m_pools;
};

template <>
struct transient_resource_traits<rhi_parameter>
{
    using desc_type = rhi_parameter_desc;
    using hash_type = rhi_parameter_hash;
};

template <>
struct transient_resource_traits<rhi_texture>
{
    using desc_type = rhi_texture_desc;
    using hash_type = rhi_texture_hash;
};

template <>
struct transient_resource_traits<rhi_buffer>
{
    using desc_type = rhi_buffer_desc;
    using hash_type = rhi_buffer_hash;
};

template <>
struct transient_resource_traits<rhi_render_pass>
{
    using desc_type = rhi_render_pass_desc;
    using hash_type = rhi_render_pass_hash;
};

template <>
struct transient_resource_traits<rhi_raster_pipeline>
{
    using desc_type = rhi_raster_pipeline_desc;
    using hash_type = rhi_raster_pipeline_hash;
};

template <>
struct transient_resource_traits<rhi_compute_pipeline>
{
    using desc_type = rhi_compute_pipeline_desc;
    using hash_type = rhi_compute_pipeline_hash;
};

template <>
struct transient_resource_traits<rhi_ray_tracing_pipeline>
{
    using desc_type = rhi_ray_tracing_pipeline_desc;
    using hash_type = rhi_ray_tracing_pipeline_hash;
};

template <>
struct transient_resource_traits<rhi_sampler>
{
    using desc_type = rhi_sampler_desc;
    using hash_type = rhi_sampler_hash;
};

class transient_allocator
{
public:
    rhi_parameter* allocate_parameter(const rhi_parameter_desc& desc);

    rhi_texture* allocate_texture(const rhi_texture_desc& desc);
    void free_texture(rhi_texture* texture);

    rhi_buffer* allocate_buffer(const rhi_buffer_desc& desc);
    void free_buffer(rhi_buffer* buffer);

    rhi_render_pass* get_render_pass(const rhi_render_pass_desc& desc);

    rhi_raster_pipeline* get_pipeline(const rhi_raster_pipeline_desc& desc);
    rhi_compute_pipeline* get_pipeline(const rhi_compute_pipeline_desc& desc);
    rhi_ray_tracing_pipeline* get_pipeline(const rhi_ray_tracing_pipeline_desc& desc);

    rhi_sampler* get_sampler(const rhi_sampler_desc& desc);

    void tick();

private:
    unique_allocator<rhi_parameter> m_parameter_allocator;
    unique_allocator<rhi_texture> m_texture_allocator;
    unique_allocator<rhi_buffer> m_buffer_allocator;

    shared_allocator<rhi_render_pass> m_render_pass_allocator;

    shared_allocator<rhi_raster_pipeline> m_raster_pipeline_allocator;
    shared_allocator<rhi_compute_pipeline> m_compute_pipeline_allocator;
    shared_allocator<rhi_ray_tracing_pipeline> m_ray_tracing_pipeline_allocator;

    shared_allocator<rhi_sampler> m_sampler_allocator;
};
} // namespace violet