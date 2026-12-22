#pragma once

#include "vk_common.hpp"
#include "vk_vma.hpp"
#include <queue>

namespace violet::vk
{
class vk_context;
class vk_deletion_queue
{
public:
    vk_deletion_queue(vk_context* context) noexcept;

    void tick(std::size_t frame_index);

    void flush();

    void push(rhi_render_pass* render_pass);
    void push(rhi_raster_pipeline* raster_pipeline);
    void push(rhi_compute_pipeline* compute_pipeline);
    void push(rhi_ray_tracing_pipeline* ray_tracing_pipeline);

    void push(rhi_parameter* parameter);
    void push(rhi_texture_srv* srv);
    void push(rhi_texture_uav* uav);
    void push(rhi_texture_rtv* rtv);
    void push(rhi_texture_dsv* dsv);
    void push(rhi_buffer_srv* srv);
    void push(rhi_buffer_uav* uav);
    void push(rhi_sampler* sampler);
    void push(rhi_buffer* buffer);
    void push(rhi_texture* texture);
    void push(rhi_swapchain* swapchain);
    void push(rhi_fence* fence);
    void push(rhi_query_pool* query_pool);
    void push(rhi_acceleration_structure* acceleration_structure);

    void push(VkBuffer buffer, VmaAllocation allocation, VmaAllocator allocator);

private:
    struct object_deleter
    {
        template <typename T>
        void operator()(T* object) const
        {
            delete object;
        }
    };

    template <typename T, typename Deleter = object_deleter>
    class sub_queue
    {
    public:
        void tick(std::size_t frame_index)
        {
            Deleter deleter;

            while (!m_queue.empty())
            {
                if (m_queue.front().second <= frame_index)
                {
                    deleter(m_queue.front().first);
                    m_queue.pop();
                }
                else
                {
                    break;
                }
            }
        }

        void push(T object, std::size_t frame_index)
        {
            m_queue.push({object, frame_index});
        }

        void flush()
        {
            Deleter deleter;

            while (!m_queue.empty())
            {
                deleter(m_queue.front().first);
                m_queue.pop();
            }
        }

    private:
        std::queue<std::pair<T, std::size_t>> m_queue;
    };

    std::size_t get_delete_frame() const noexcept;

    sub_queue<rhi_render_pass*> m_render_pass_queue;
    sub_queue<rhi_raster_pipeline*> m_raster_pipeline_queue;
    sub_queue<rhi_compute_pipeline*> m_compute_pipeline_queue;
    sub_queue<rhi_ray_tracing_pipeline*> m_ray_tracing_pipeline_queue;

    sub_queue<rhi_parameter*> m_parameter_queue;
    sub_queue<rhi_descriptor*> m_descriptor_queue;
    sub_queue<rhi_buffer*> m_buffer_queue;
    sub_queue<rhi_texture*> m_texture_queue;
    sub_queue<rhi_swapchain*> m_swapchain_queue;
    sub_queue<rhi_fence*> m_fence_queue;
    sub_queue<rhi_query_pool*> m_query_pool_queue;
    sub_queue<rhi_acceleration_structure*> m_acceleration_structure_queue;

    struct buffer_wrapper
    {
        VkBuffer buffer;
        VmaAllocation allocation;
        VmaAllocator allocator;
    };

    struct buffer_deleter
    {
        void operator()(const buffer_wrapper& wrapper) const
        {
            vk_vma::destroy_buffer(wrapper.buffer, wrapper.allocation, wrapper.allocator);
        }
    };

    sub_queue<buffer_wrapper, buffer_deleter> m_buffer_wrapper_queue;

    vk_context* m_context;
};
} // namespace violet::vk