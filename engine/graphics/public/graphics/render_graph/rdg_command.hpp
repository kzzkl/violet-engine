#pragma once

#include "graphics/render_graph/rdg_pipeline.hpp"
#include <array>
#include <span>

namespace violet
{
enum rdg_parameter_type : std::uint8_t
{
    RDG_PARAMETER_BINDLESS,
    RDG_PARAMETER_SCENE,
    RDG_PARAMETER_CAMERA,
};

class render_context;
class rdg_command
{
public:
    rdg_command(rhi_command* command, const render_context* context);

    void set_pipeline(const rdg_raster_pipeline& pipeline);
    void set_pipeline(rhi_raster_pipeline* pipeline);

    void set_pipeline(const rdg_compute_pipeline& pipeline);
    void set_pipeline(rhi_compute_pipeline* pipeline);

    void set_pipeline(const rdg_ray_tracing_pipeline& pipeline);
    void set_pipeline(rhi_ray_tracing_pipeline* pipeline);

    void set_parameter(std::uint32_t index, rdg_parameter_type type)
    {
        m_command->set_parameter(index, m_built_in_parameters[type]);
    }

    void set_parameter(std::uint32_t index, rhi_parameter* parameter)
    {
        m_command->set_parameter(index, parameter);
    }

    template <typename T>
    void set_constant(const T& constant, std::size_t offset = 0)
    {
        m_command->set_constant(&constant, sizeof(T), offset);
    }

    void set_constant(const void* data, std::size_t size, std::size_t offset = 0)
    {
        m_command->set_constant(data, size, offset);
    }

    void set_viewport();
    void set_viewport(const rhi_viewport& viewport)
    {
        m_command->set_viewport(viewport);
    }

    void set_scissor();
    void set_scissor(std::span<const rhi_scissor_rect> rects)
    {
        m_command->set_scissor(rects.data(), static_cast<std::uint32_t>(rects.size()));
    }

    void set_vertex_buffers(std::span<rhi_buffer* const> vertex_buffers)
    {
        m_command->set_vertex_buffers(
            vertex_buffers.data(),
            static_cast<std::uint32_t>(vertex_buffers.size()));
    }

    void set_index_buffer(rhi_buffer* index_buffer, std::size_t index_size)
    {
        m_command->set_index_buffer(index_buffer, index_size);
    }

    void draw(
        std::uint32_t vertex_offset,
        std::uint32_t vertex_count,
        std::uint32_t instance_offset = 0,
        std::uint32_t instance_count = 1)
    {
        m_command->draw(vertex_offset, vertex_count, instance_offset, instance_count);
    }

    void draw_indirect(
        rhi_buffer* command_buffer,
        std::size_t command_buffer_offset,
        rhi_buffer* count_buffer,
        std::size_t count_buffer_offset,
        std::uint32_t max_draw_count)
    {
        m_command->draw_indirect(
            command_buffer,
            command_buffer_offset,
            count_buffer,
            count_buffer_offset,
            max_draw_count);
    }

    void draw_indexed(
        std::uint32_t index_offset,
        std::uint32_t index_count,
        std::uint32_t vertex_offset,
        std::uint32_t instance_offset = 0,
        std::uint32_t instance_count = 1)
    {
        m_command->draw_indexed(
            index_offset,
            index_count,
            vertex_offset,
            instance_offset,
            instance_count);
    }

    void draw_indexed_indirect(
        rhi_buffer* command_buffer,
        std::size_t command_buffer_offset,
        rhi_buffer* count_buffer,
        std::size_t count_buffer_offset,
        std::uint32_t max_draw_count)
    {
        m_command->draw_indexed_indirect(
            command_buffer,
            command_buffer_offset,
            count_buffer,
            count_buffer_offset,
            max_draw_count);
    }

    void draw_fullscreen()
    {
        draw(0, 3);
    }

    void dispatch(std::uint32_t x, std::uint32_t y, std::uint32_t z)
    {
        m_command->dispatch(x, y, z);
    }

    void dispatch_1d(std::uint32_t x, std::uint32_t thread_group_x = 64)
    {
        dispatch((x + thread_group_x - 1) / thread_group_x, 1, 1);
    }

    void dispatch_2d(
        std::uint32_t x,
        std::uint32_t y,
        std::uint32_t thread_group_x = 8,
        std::uint32_t thread_group_y = 8)
    {
        dispatch(
            (x + thread_group_x - 1) / thread_group_x,
            (y + thread_group_y - 1) / thread_group_y,
            1);
    }

    void dispatch_3d(
        std::uint32_t x,
        std::uint32_t y,
        std::uint32_t z,
        std::uint32_t thread_group_x = 4,
        std::uint32_t thread_group_y = 4,
        std::uint32_t thread_group_z = 4)
    {
        dispatch(
            (x + thread_group_x - 1) / thread_group_x,
            (y + thread_group_y - 1) / thread_group_y,
            (z + thread_group_z - 1) / thread_group_z);
    }

    void dispatch_indirect(rhi_buffer* command_buffer, std::uint32_t command_buffer_offset = 0)
    {
        m_command->dispatch_indirect(command_buffer, command_buffer_offset);
    }

    void trace_rays(
        const rhi_device_address_region* raygen_region,
        const rhi_device_address_region* miss_region,
        const rhi_device_address_region* hit_region,
        const rhi_device_address_region* callable_region,
        const rhi_extent& extent)
    {
        m_command->trace_rays(raygen_region, miss_region, hit_region, callable_region, extent);
    }

    void clear_texture(
        rhi_texture* texture,
        const rhi_clear_value& clear_value,
        std::span<const rhi_texture_region> regions)
    {
        m_command->clear_texture(
            texture,
            clear_value,
            regions.data(),
            static_cast<std::uint32_t>(regions.size()));
    }

    void copy_texture(
        rhi_texture* src,
        const rhi_texture_region& src_region,
        rhi_texture* dst,
        const rhi_texture_region& dst_region)
    {
        m_command->copy_texture(src, src_region, dst, dst_region);
    }

    void blit_texture(
        rhi_texture* src,
        const rhi_texture_region& src_region,
        rhi_texture* dst,
        const rhi_texture_region& dst_region,
        rhi_filter filter)
    {
        m_command->blit_texture(src, src_region, dst, dst_region, filter);
    }

    void fill_buffer(rhi_buffer* buffer, const rhi_buffer_region& region, std::uint32_t value = 0)
    {
        m_command->fill_buffer(buffer, region, value);
    }

    void zero_buffer(rhi_buffer* buffer)
    {
        m_command->zero_buffer(buffer);
    }

    rhi_command* get_rhi() const noexcept
    {
        return m_command;
    }

private:
    rhi_render_pass* m_render_pass{nullptr};
    std::uint32_t m_subpass_index{0};

    rhi_command* m_command;

    const render_context* m_context;

    std::array<rhi_parameter*, 3> m_built_in_parameters;

    friend class render_graph;
};
} // namespace violet