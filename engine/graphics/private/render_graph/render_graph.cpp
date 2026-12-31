#include "graphics/render_graph/render_graph.hpp"
#include "graphics/render_graph/rdg_profiling.hpp"
#include <algorithm>
#include <cassert>

namespace violet
{
namespace
{
constexpr rhi_access_flags write_access_mask =
    RHI_ACCESS_COLOR_WRITE | RHI_ACCESS_DEPTH_STENCIL_WRITE | RHI_ACCESS_SHADER_WRITE |
    RHI_ACCESS_TRANSFER_WRITE | RHI_ACCESS_HOST_WRITE | RHI_ACCESS_ACCELERATION_STRUCTURE_WRITE;

bool has_write_access(rhi_access_flags access) noexcept
{
    return (access & write_access_mask) != 0;
}

struct render_pass
{
    rdg_pass* pass;
    std::vector<rdg_reference*> attachments;

    bool is_mergeable(const render_pass& other) const noexcept
    {
        if (attachments.size() != other.attachments.size())
        {
            return false;
        }

        for (std::size_t i = 0; i < attachments.size(); ++i)
        {
            if (attachments[i]->resource != other.attachments[i]->resource ||
                attachments[i]->type != other.attachments[i]->type ||
                !is_slice_equal(attachments[i], other.attachments[i]))
            {
                return false;
            }

            if ((other.attachments[i]->type == RDG_REFERENCE_TEXTURE_RTV &&
                 other.attachments[i]->texture.rtv.load_op == RHI_ATTACHMENT_LOAD_OP_CLEAR) ||
                (other.attachments[i]->type == RDG_REFERENCE_TEXTURE_DSV &&
                 other.attachments[i]->texture.dsv.load_op == RHI_ATTACHMENT_LOAD_OP_CLEAR))
            {
                return false;
            }
        }

        return pass->get_render_area() == other.pass->get_render_area();
    }

    static bool is_slice_equal(const rdg_reference* a, const rdg_reference* b) noexcept
    {
        assert(
            a->type == RDG_REFERENCE_TEXTURE || a->type == RDG_REFERENCE_TEXTURE_SRV ||
            a->type == RDG_REFERENCE_TEXTURE_UAV || a->type == RDG_REFERENCE_TEXTURE_RTV ||
            a->type == RDG_REFERENCE_TEXTURE_DSV);
        assert(
            b->type == RDG_REFERENCE_TEXTURE || b->type == RDG_REFERENCE_TEXTURE_SRV ||
            b->type == RDG_REFERENCE_TEXTURE_UAV || b->type == RDG_REFERENCE_TEXTURE_RTV ||
            b->type == RDG_REFERENCE_TEXTURE_DSV);

        return a->texture.level == b->texture.level &&
               a->texture.level_count == b->texture.level_count &&
               a->texture.layer == b->texture.layer &&
               a->texture.layer_count == b->texture.layer_count;
    }
};

struct resource_state
{
    rhi_pipeline_stage_flags write_stages{RHI_PIPELINE_STAGE_NONE};
    rhi_access_flags write_access{RHI_ACCESS_NONE};

    rhi_pipeline_stage_flags read_stages{RHI_PIPELINE_STAGE_NONE};
    rhi_access_flags read_access{RHI_ACCESS_NONE};

    rhi_texture_layout layout{RHI_TEXTURE_LAYOUT_UNDEFINED};

    std::uint32_t barrier_batch{0xFFFFFFFF};
    std::uint32_t barrier_index{0xFFFFFFFF};

    std::uint32_t attachment_batch{0xFFFFFFFF};

    static resource_state make_initial_state(const rdg_reference* reference)
    {
        resource_state state;

        if (reference->resource->get_type() == RDG_RESOURCE_TEXTURE)
        {
            state.layout = reference->texture.layout;
        }

        if (has_write_access(reference->access) ||
            (reference->stages != RHI_PIPELINE_STAGE_NONE && reference->access == RHI_ACCESS_NONE))
        {
            state.write_stages = reference->stages;
            state.write_access = reference->access & write_access_mask;
        }
        else if (reference->stages != RHI_PIPELINE_STAGE_NONE)
        {
            state.read_stages = reference->stages;
            state.read_access = reference->access;
        }

        return state;
    }
};

struct texture_slice
{
    vec2u a;
    vec2u b;

    resource_state state;

    std::uint32_t get_level() const noexcept
    {
        return a.y;
    }

    std::uint32_t get_level_count() const noexcept
    {
        return b.y - a.y;
    }

    std::uint32_t get_layer() const noexcept
    {
        return a.x;
    }

    std::uint32_t get_layer_count() const noexcept
    {
        return b.x - a.x;
    }

    std::uint32_t get_area() const
    {
        return (b.x - a.x) * (b.y - a.y);
    }

    std::uint32_t get_overlap_area(const texture_slice& other) const
    {
        vec2u p0 = {std::max(a.x, other.a.x), std::max(a.y, other.a.y)};
        vec2u p1 = {std::min(b.x, other.b.x), std::min(b.y, other.b.y)};

        return (p1.x - p0.x) * (p1.y - p0.y);
    }

    bool is_equal(const texture_slice& other) const noexcept
    {
        return a == other.a && b == other.b;
    }

    bool is_overlap(const texture_slice& other) const noexcept
    {
        if (b.x <= other.a.x || other.b.x <= a.x)
        {
            return false;
        }

        if (b.y <= other.a.y || other.b.y <= a.y)
        {
            return false;
        }

        return true;
    }

    texture_slice subtract(const texture_slice& other, std::vector<texture_slice>& remaining_slices)
        const
    {
        if (other.a.x > a.x)
        {
            texture_slice left_slice = {
                .a = a,
                .b = {other.a.x, b.y},
                .state = state,
            };
            remaining_slices.push_back(left_slice);
        }

        if (other.b.x < b.x)
        {
            texture_slice right_slice = {
                .a = {other.b.x, a.y},
                .b = b,
                .state = state,
            };
            remaining_slices.push_back(right_slice);
        }

        if (other.a.y > a.y)
        {
            texture_slice top_slice = {
                .a = {std::max(other.a.x, a.x), a.y},
                .b = {std::min(other.b.x, b.x), other.a.y},
                .state = state,
            };
            remaining_slices.push_back(top_slice);
        }

        if (other.b.y < b.y)
        {
            texture_slice bottom_slice = {
                .a = {std::max(other.a.x, a.x), other.b.y},
                .b = {std::min(other.b.x, b.x), b.y},
                .state = state,
            };
            remaining_slices.push_back(bottom_slice);
        }

        return {
            .a = {std::max(a.x, other.a.x), std::max(a.y, other.a.y)},
            .b = {std::min(b.x, other.b.x), std::min(b.y, other.b.y)},
            .state = state,
        };
    }
};

struct transition
{
    bool requires_barrier{false};
    bool requires_merge_with_previous{false};

    rhi_pipeline_stage_flags src_stages{RHI_PIPELINE_STAGE_NONE};
    rhi_pipeline_stage_flags dst_stages{RHI_PIPELINE_STAGE_NONE};

    rhi_access_flags src_access{RHI_ACCESS_NONE};
    rhi_access_flags dst_access{RHI_ACCESS_NONE};

    rhi_texture_layout src_layout{RHI_TEXTURE_LAYOUT_UNDEFINED};
    rhi_texture_layout dst_layout{RHI_TEXTURE_LAYOUT_UNDEFINED};
};

transition evaluate_transition(
    resource_state& state,
    const rdg_reference* reference,
    bool is_final_pass)
{
    bool is_texture = reference->resource->get_type() == RDG_RESOURCE_TEXTURE;

    rhi_texture_layout target_layout =
        is_texture && reference->texture.layout != RHI_TEXTURE_LAYOUT_UNDEFINED ?
            reference->texture.layout :
            state.layout;

    bool is_write = has_write_access(reference->access);
    bool layout_changed = is_texture && (target_layout != state.layout);

    bool is_external_handoff = is_final_pass && reference->stages != RHI_PIPELINE_STAGE_NONE &&
                               reference->access == RHI_ACCESS_NONE;

    transition transition;

    bool is_attachment = reference->type == RDG_REFERENCE_TEXTURE_RTV ||
                         reference->type == RDG_REFERENCE_TEXTURE_DSV;
    if (is_attachment && state.attachment_batch == reference->pass->get_batch_index())
    {
        return transition;
    }

    if (is_write || layout_changed || is_external_handoff)
    {
        rhi_pipeline_stage_flags prev_stages = state.write_stages | state.read_stages;

        if (prev_stages != RHI_PIPELINE_STAGE_NONE || layout_changed)
        {
            transition.requires_barrier = true;

            if (state.read_stages != RHI_PIPELINE_STAGE_NONE)
            {
                transition.src_stages = state.read_stages;
                transition.src_access = RHI_ACCESS_NONE;
            }
            else
            {
                transition.src_stages = state.write_stages;
                transition.src_access = state.write_access;
            }

            transition.src_layout = state.layout;

            transition.dst_stages = reference->stages;
            transition.dst_access = reference->access;
            transition.dst_layout = target_layout;
        }

        state.layout = target_layout;
        state.barrier_batch = 0xFFFFFFFF;

        if (is_write)
        {
            state.write_stages = reference->stages;
            state.write_access = reference->access & write_access_mask;
            state.read_stages = RHI_PIPELINE_STAGE_NONE;
            state.read_access = RHI_ACCESS_NONE;
        }
        else if (layout_changed)
        {
            state.write_stages = RHI_PIPELINE_STAGE_NONE;
            state.write_access = RHI_ACCESS_NONE;
            state.read_stages = reference->stages;
            state.read_access = reference->access;

            if (!is_external_handoff)
            {
                state.barrier_batch = reference->pass->get_batch_index();
            }
        }
    }
    else
    {
        if (state.barrier_batch != 0xFFFFFFFF)
        {
            if ((reference->stages & ~state.read_stages) != 0 ||
                (reference->access & ~state.read_access) != 0)
            {
                transition.requires_merge_with_previous = true;
                transition.dst_stages = reference->stages;
                transition.dst_access = reference->access;
            }
        }
        else if (
            state.write_stages != RHI_PIPELINE_STAGE_NONE &&
            reference->stages != RHI_PIPELINE_STAGE_NONE)
        {
            transition.requires_barrier = true;
            transition.src_stages = state.write_stages;
            transition.src_access = state.write_access;
            transition.src_layout = state.layout;
            transition.dst_stages = reference->stages;
            transition.dst_access = reference->access;
            transition.dst_layout = state.layout;

            state.barrier_batch = reference->pass->get_batch_index();
        }

        state.read_stages |= reference->stages;
        state.read_access |= reference->access;
    }

    state.attachment_batch = is_attachment ? reference->pass->get_batch_index() : 0xFFFFFFFF;

    return transition;
}
} // namespace

render_graph::render_graph(std::string_view name, rdg_allocator* allocator) noexcept
    : m_allocator(allocator)
{
    if (m_allocator == nullptr)
    {
        m_default_allocator = std::make_unique<rdg_allocator>();
        m_allocator = m_default_allocator.get();
    }

    m_initial_pass = m_allocator->allocate_pass<rdg_pass>();
    m_initial_pass->set_name("Initial");
    m_initial_pass->set_pass_type(RDG_PASS_NONE);

    m_final_pass = m_allocator->allocate_pass<rdg_pass>();
    m_final_pass->set_name("Final");
    m_final_pass->set_pass_type(RDG_PASS_NONE);

    begin_group(name);

    add_pass(m_initial_pass);
}

render_graph::~render_graph() {}

rdg_texture* render_graph::add_texture(
    std::string_view name,
    rhi_texture* texture,
    rdg_texture_state initial_state,
    rdg_texture_state final_state)
{
    assert(texture != nullptr);

    auto* resource = m_allocator->allocate_resource<rdg_texture>();
    resource->set_name(name);
    resource->set_external(true);
    resource->set_extent(texture->get_extent());
    resource->set_format(texture->get_format());
    resource->set_flags(texture->get_flags());
    resource->set_level_count(texture->get_level_count());
    resource->set_layer_count(texture->get_layer_count());
    resource->set_samples(texture->get_samples());
    resource->set_initial_state(initial_state);
    resource->set_final_state(final_state);
    resource->set_rhi(texture);
    resource->set_index(static_cast<std::uint32_t>(m_resources.size()));

    m_resources.emplace_back(texture);

    if (initial_state)
    {
        m_initial_pass->add_texture(
            resource,
            initial_state.stages,
            initial_state.access,
            initial_state.layout);
    }

    if (final_state)
    {
        m_final_pass
            ->add_texture(resource, final_state.stages, final_state.access, final_state.layout);
    }

    ++m_external_texture_count;

    return resource;
}

rdg_texture* render_graph::add_texture(
    std::string_view name,
    rhi_extent extent,
    rhi_format format,
    rhi_texture_flags flags,
    std::uint32_t level_count,
    std::uint32_t layer_count,
    rhi_sample_count samples)
{
    auto* resource = m_allocator->allocate_resource<rdg_texture>();
    resource->set_name(name);
    resource->set_external(false);
    resource->set_extent(extent);
    resource->set_format(format);
    resource->set_flags(flags);
    resource->set_level_count(level_count);
    resource->set_layer_count(layer_count);
    resource->set_samples(samples);
    resource->set_initial_state({});
    resource->set_final_state({});
    resource->set_rhi(nullptr);

    ++m_internal_texture_count;

    return resource;
}

rdg_buffer* render_graph::add_buffer(
    std::string_view name,
    rhi_buffer* buffer,
    rdg_buffer_state initial_state,
    rdg_buffer_state final_state)
{
    assert(buffer != nullptr);

    auto* resource = m_allocator->allocate_resource<rdg_buffer>();
    resource->set_name(name);
    resource->set_external(true);
    resource->set_size(buffer->get_size());
    resource->set_flags(buffer->get_flags());
    resource->set_rhi(buffer);
    resource->set_initial_state(initial_state);
    resource->set_final_state(final_state);
    resource->set_index(static_cast<std::uint32_t>(m_resources.size()));

    m_resources.emplace_back(buffer);

    if (initial_state)
    {
        m_initial_pass->add_buffer(resource, initial_state.stages, initial_state.access);
    }

    if (final_state)
    {
        m_final_pass->add_buffer(resource, final_state.stages, final_state.access);
    }

    ++m_external_buffer_count;

    return resource;
}

rdg_buffer* render_graph::add_buffer(
    std::string_view name,
    std::size_t size,
    rhi_buffer_flags flags)
{
    assert(size > 0);

    auto* resource = m_allocator->allocate_resource<rdg_buffer>();
    resource->set_name(name);
    resource->set_external(false);
    resource->set_size(size);
    resource->set_flags(flags);
    resource->set_rhi(nullptr);

    ++m_internal_buffer_count;

    return resource;
}

void render_graph::begin_group(std::string_view group_name)
{
    m_groups.emplace_back(group_name);
}

void render_graph::end_group()
{
    m_groups.emplace_back("");
}

void render_graph::compile()
{
    add_pass(m_final_pass);

    end_group();

    cull();
    allocate_resources();
    merge_passes();
    build_barriers();
}

void render_graph::record(rhi_command* command)
{
    rdg_command cmd(command);

    std::size_t batch_index = 0;
    std::size_t group_index = 0;
    std::uint32_t query_index = 0;
    std::uint32_t group_stack = 0;

    auto push_group = [&](const std::string& group_name, bool is_leaf)
    {
        command->begin_label(group_name.c_str());

        if (m_profiling != nullptr)
        {
            m_profiling->begin(group_name, is_leaf ? ++query_index : 0xFFFFFFFF);
        }

        ++group_stack;
    };

    auto pop_group = [&](bool is_leaf)
    {
        if (m_profiling != nullptr)
        {
            m_profiling->end();

            if (is_leaf)
            {
                command->write_timestamp(
                    m_profiling->get_query_pool(),
                    query_index,
                    RHI_PIPELINE_STAGE_END);
            }
        }

        command->end_label();

        --group_stack;
    };

    if (m_profiling != nullptr)
    {
        m_profiling->reset(static_cast<std::uint32_t>(m_passes.size()));
        command->write_timestamp(m_profiling->get_query_pool(), 0, RHI_PIPELINE_STAGE_BEGIN);
    }

    for (std::size_t i = 0; i < m_passes.size(); ++i)
    {
        for (; group_index < m_group_offset[i]; ++group_index)
        {
            if (!m_groups[group_index].empty())
            {
                push_group(m_groups[group_index], false);
            }
            else
            {
                pop_group(false);
            }
        }

        rdg_pass* pass = m_passes[i];

        if (pass->is_culled())
        {
            continue;
        }

        push_group(pass->get_name(), true);

        if (m_batches[batch_index].begin_pass == pass)
        {
            auto& batch = m_batches[batch_index];

            if (!batch.texture_barriers.empty() || !batch.buffer_barriers.empty())
            {
                command->set_pipeline_barrier(
                    batch.buffer_barriers.data(),
                    static_cast<std::uint32_t>(batch.buffer_barriers.size()),
                    batch.texture_barriers.data(),
                    static_cast<std::uint32_t>(batch.texture_barriers.size()));
            }

            if (pass->get_pass_type() == RDG_PASS_RASTER)
            {
                const rhi_attachment& depth_attachment =
                    batch.attachments[rhi_constants::depth_attachment_index];

                command->begin_rendering(
                    batch.attachments.data(),
                    batch.color_attachment_count,
                    depth_attachment.dsv == nullptr ? nullptr : &depth_attachment,
                    pass->get_render_area());

                cmd.m_attachment_formats = batch.attachment_formats;
            }
        }

        pass->execute(cmd);

        if (m_batches[batch_index].end_pass == pass)
        {
            if (pass->get_pass_type() == RDG_PASS_RASTER)
            {
                command->end_rendering();
            }

            ++batch_index;
        }

        pop_group(true);
    }

    while (group_stack > 0)
    {
        pop_group(false);
    }
}

void render_graph::cull()
{
    // auto iter = std::remove_if(
    //     m_resources.begin(),
    //     m_resources.end(),
    //     [](const std::unique_ptr<rdg_resource>& resource)
    //     {
    //         return !resource->is_external() && resource->get_references().empty();
    //     });

    // m_resources.erase(iter, m_resources.end());

    // for (auto* pass : m_passes)
    // {
    //     if (pass->is_culled())
    //     {
    //         continue;
    //     }

    //     pass->each_reference(
    //         [](rdg_reference* reference)
    //         {
    //             reference->index = reference->resource->add_reference(reference);
    //         });
    // }
}

void render_graph::allocate_resources()
{
    m_resources.reserve(
        m_external_texture_count + m_internal_texture_count + m_external_buffer_count +
        m_internal_buffer_count);

    auto allocate_rhi = [this](rdg_resource* resource)
    {
        if (resource->get_type() == RDG_RESOURCE_TEXTURE)
        {
            auto* texture = static_cast<rdg_texture*>(resource);

            rhi_texture_desc desc = {
                .extent = texture->get_extent(),
                .format = texture->get_format(),
                .flags = texture->get_flags(),
                .level_count = texture->get_level_count(),
                .layer_count = texture->get_layer_count(),
                .samples = texture->get_samples(),
            };

            auto range = m_texture_map.equal_range(desc);
            if (range.first != range.second)
            {
                texture->set_index(range.first->second);
                m_texture_map.erase(range.first);
            }
            else
            {
                texture->set_index(static_cast<std::uint32_t>(m_resources.size()));
                m_resources.emplace_back(render_device::instance().allocate_texture(desc));
            }

            texture->set_rhi(static_cast<rhi_texture*>(m_resources[texture->get_index()].resource));
        }
        else if (resource->get_type() == RDG_RESOURCE_BUFFER)
        {
            auto* buffer = static_cast<rdg_buffer*>(resource);

            rhi_buffer_desc desc = {
                .size = buffer->get_size(),
                .flags = buffer->get_flags(),
            };

            auto range = m_buffer_map.equal_range(desc);
            if (range.first != range.second)
            {
                buffer->set_index(range.first->second);
                m_buffer_map.erase(range.first);
            }
            else
            {
                buffer->set_index(static_cast<std::uint32_t>(m_resources.size()));
                m_resources.emplace_back(render_device::instance().allocate_buffer(desc));
            }

            buffer->set_rhi(static_cast<rhi_buffer*>(m_resources[buffer->get_index()].resource));
        }
    };

    auto free_rhi = [this](rdg_resource* resource)
    {
        if (resource->get_type() == RDG_RESOURCE_TEXTURE)
        {
            auto* texture = static_cast<rdg_texture*>(resource);

            rhi_texture_desc desc = {
                .extent = texture->get_extent(),
                .format = texture->get_format(),
                .flags = texture->get_flags(),
                .level_count = texture->get_level_count(),
                .layer_count = texture->get_layer_count(),
                .samples = texture->get_samples(),
            };

            m_texture_map.emplace(desc, texture->get_index());
        }
        else if (resource->get_type() == RDG_RESOURCE_BUFFER)
        {
            auto* buffer = static_cast<rdg_buffer*>(resource);

            rhi_buffer_desc desc = {
                .size = buffer->get_size(),
                .flags = buffer->get_flags(),
            };

            m_buffer_map.emplace(desc, buffer->get_index());
        }
    };

    auto update_reference_rhi = [](rdg_reference* reference)
    {
        switch (reference->type)
        {
        case RDG_REFERENCE_TEXTURE_SRV: {
            auto* texture = static_cast<rdg_texture*>(reference->resource);
            reference->texture.srv.rhi = texture->get_rhi()->get_srv(
                reference->texture.srv.dimension,
                reference->texture.level,
                reference->texture.level_count,
                reference->texture.layer,
                reference->texture.layer_count);
            break;
        }
        case RDG_REFERENCE_TEXTURE_UAV: {
            auto* texture = static_cast<rdg_texture*>(reference->resource);
            reference->texture.uav.rhi = texture->get_rhi()->get_uav(
                reference->texture.uav.dimension,
                reference->texture.level,
                reference->texture.level_count,
                reference->texture.layer,
                reference->texture.layer_count);
            break;
        }
        case RDG_REFERENCE_TEXTURE_RTV: {
            auto* texture = static_cast<rdg_texture*>(reference->resource);
            reference->texture.rtv.rhi = texture->get_rhi()->get_rtv(
                RHI_TEXTURE_DIMENSION_2D,
                reference->texture.level,
                reference->texture.level_count,
                reference->texture.layer,
                reference->texture.layer_count);
            break;
        }
        case RDG_REFERENCE_TEXTURE_DSV: {
            auto* texture = static_cast<rdg_texture*>(reference->resource);
            reference->texture.dsv.rhi = texture->get_rhi()->get_dsv(
                RHI_TEXTURE_DIMENSION_2D,
                reference->texture.level,
                reference->texture.level_count,
                reference->texture.layer,
                reference->texture.layer_count);
            break;
        }
        case RDG_REFERENCE_BUFFER_SRV: {
            auto* buffer = static_cast<rdg_buffer*>(reference->resource);
            reference->buffer.srv.rhi = buffer->get_rhi()->get_srv(
                reference->buffer.offset,
                reference->buffer.size,
                reference->buffer.srv.texel_format);
            break;
        }
        case RDG_REFERENCE_BUFFER_UAV: {
            auto* buffer = static_cast<rdg_buffer*>(reference->resource);
            reference->buffer.uav.rhi = buffer->get_rhi()->get_uav(
                reference->buffer.offset,
                reference->buffer.size,
                reference->buffer.uav.texel_format);
            break;
        }
        default:
            break;
        }
    };

    for (auto* pass : m_passes)
    {
        if (pass->is_culled())
        {
            continue;
        }

        pass->each_reference(
            [&](rdg_reference* reference)
            {
                reference->resource->add_reference(reference);
            });
    }

    for (auto* pass : m_passes)
    {
        if (pass->is_culled())
        {
            continue;
        }

        pass->each_reference(
            [&](rdg_reference* reference)
            {
                if (!reference->resource->is_external() &&
                    reference->resource->get_first_reference() == reference)
                {
                    allocate_rhi(reference->resource);
                }

                update_reference_rhi(reference);

                ++m_resources[reference->resource->get_index()].reference_count;
            });

        pass->each_reference(
            [&](rdg_reference* reference)
            {
                if (!reference->resource->is_external() &&
                    reference->resource->get_last_reference() == reference)
                {
                    free_rhi(reference->resource);
                }
            });
    }

    std::uint32_t reference_count = 0;
    for (auto& resource : m_resources)
    {
        resource.reference_offset = reference_count;
        reference_count += resource.reference_count;
        resource.reference_count = 0;
    }
    m_references.resize(reference_count);

    for (auto* pass : m_passes)
    {
        if (pass->is_culled())
        {
            continue;
        }

        pass->each_reference(
            [&](rdg_reference* reference)
            {
                auto& resource = m_resources[reference->resource->get_index()];
                m_references[resource.reference_offset + resource.reference_count] = reference;
                ++resource.reference_count;
            });
    }

    for (auto& resource : m_resources)
    {
        rdg_reference* prev = nullptr;

        for (auto* reference : get_references(resource))
        {
            if (prev)
            {
                prev->next = reference;
                reference->prev = prev;
            }

            prev = reference;
        }
    }
}

void render_graph::merge_passes()
{
    std::vector<render_pass> pending_merge_passes;

    auto flush_merge_passes = [&]()
    {
        if (pending_merge_passes.empty())
        {
            return;
        }

        auto& attachments = pending_merge_passes.front().attachments;

        batch batch = {
            .begin_pass = pending_merge_passes.front().pass,
            .end_pass = pending_merge_passes.back().pass,
        };

        for (std::uint32_t i = 0; i < attachments.size(); ++i)
        {
            auto& attachment = attachments[i];

            auto* texture = static_cast<rdg_texture*>(attachment->resource);

            if (attachment->type == RDG_REFERENCE_TEXTURE_RTV)
            {
                batch.attachments[batch.color_attachment_count] = {
                    .rtv = attachment->texture.rtv.rhi,
                    .load_op = attachment->texture.rtv.load_op,
                    .store_op = pending_merge_passes.back().attachments[i]->texture.rtv.store_op,
                    .clear_value = attachment->texture.rtv.clear_value,
                };

                batch.attachment_formats[batch.color_attachment_count] = texture->get_format();

                ++batch.color_attachment_count;
            }
            else
            {
                batch.attachments[rhi_constants::depth_attachment_index] = {
                    .dsv = attachment->texture.dsv.rhi,
                    .load_op = attachment->texture.dsv.load_op,
                    .store_op = pending_merge_passes.back().attachments[i]->texture.dsv.store_op,
                    .clear_value = attachment->texture.dsv.clear_value,
                };

                batch.attachment_formats[rhi_constants::depth_attachment_index] =
                    texture->get_format();
            }
        }

        assert(batch.color_attachment_count <= rhi_constants::max_color_attachments);

        for (const auto& render_pass : pending_merge_passes)
        {
            render_pass.pass->set_batch_index(static_cast<std::uint32_t>(m_batches.size()));
        }

        m_batches.push_back(std::move(batch));

        pending_merge_passes.clear();
    };

    for (auto* pass : m_passes)
    {
        if (pass->is_culled())
        {
            continue;
        }

        if (pass->get_pass_type() == RDG_PASS_RASTER)
        {
            render_pass info = {
                .pass = pass,
            };

            pass->each_reference(
                [&info](rdg_reference* reference)
                {
                    if (reference->type == RDG_REFERENCE_TEXTURE_RTV ||
                        reference->type == RDG_REFERENCE_TEXTURE_DSV)
                    {
                        info.attachments.push_back(reference);
                    }
                });

            rhi_rect render_area = pass->get_render_area();
            if ((render_area.width == 0 || render_area.height == 0) && !info.attachments.empty())
            {
                rhi_extent extent =
                    static_cast<rdg_texture*>(info.attachments[0]->resource)->get_extent();
                std::uint32_t level = info.attachments[0]->texture.level;
                pass->set_render_area({
                    .width = std::max(1u, extent.width >> level),
                    .height = std::max(1u, extent.height >> level),
                });
            }

            if (!pending_merge_passes.empty() && !pending_merge_passes.back().is_mergeable(info))
            {
                flush_merge_passes();
                pending_merge_passes.push_back(info);
            }
            else
            {
                pending_merge_passes.push_back(info);
            }
        }
        else
        {
            flush_merge_passes();

            pass->set_batch_index(static_cast<std::uint32_t>(m_batches.size()));

            m_batches.push_back({
                .begin_pass = pass,
                .end_pass = pass,
            });
        }
    }

    flush_merge_passes();
}

void render_graph::build_barriers()
{
    for (auto& resource : m_resources)
    {
        if (resource.reference_count == 0)
        {
            continue;
        }

        bool skip = true;
        for (const auto* reference : get_references(resource))
        {
            if (reference->pass != m_initial_pass && reference->pass != m_final_pass)
            {
                skip = false;
                break;
            }
        }

        if (!skip)
        {
            if (resource.type == RDG_RESOURCE_TEXTURE)
            {
                build_texture_barriers(resource);
            }
            else
            {
                build_buffer_barriers(resource);
            }
        }
    }
}

void render_graph::build_texture_barriers(const resource_entry& entry)
{
    auto* texture = static_cast<rdg_texture*>(m_references[entry.reference_offset]->resource);

    std::vector<texture_slice> texture_slices;
    texture_slices.push_back({
        .a = {0, 0},
        .b = {texture->get_layer_count(), texture->get_level_count()},
    });

    auto evaluate_texture_transition = [&](texture_slice& slice, const rdg_reference* reference)
    {
        auto transition =
            evaluate_transition(slice.state, reference, reference->pass == m_final_pass);

        if (transition.requires_barrier)
        {
            auto& barriers = m_batches[reference->pass->get_batch_index()].texture_barriers;

            if (slice.state.barrier_batch != 0xFFFFFFFF)
            {
                slice.state.barrier_index = static_cast<std::uint32_t>(barriers.size());
            }
            else
            {
                slice.state.barrier_index = 0xFFFFFFFF;
            }

            auto& barrier = barriers.emplace_back();

            barrier.texture = static_cast<rdg_texture*>(reference->resource)->get_rhi();
            barrier.src_stages = transition.src_stages;
            barrier.src_access = transition.src_access;
            barrier.src_layout = transition.src_layout;
            barrier.dst_stages = transition.dst_stages;
            barrier.dst_access = transition.dst_access;
            barrier.dst_layout = transition.dst_layout;

            barrier.level = slice.get_level();
            barrier.level_count = slice.get_level_count();
            barrier.layer = slice.get_layer();
            barrier.layer_count = slice.get_layer_count();
        }
        else if (transition.requires_merge_with_previous)
        {
            auto& barrier =
                m_batches[slice.state.barrier_batch].texture_barriers[slice.state.barrier_index];
            barrier.dst_stages |= transition.dst_stages;
            barrier.dst_access |= transition.dst_access;
        }
    };

    for (const auto* reference : get_references(entry))
    {
        if (reference->pass == m_initial_pass)
        {
            texture_slices[0].state = resource_state::make_initial_state(reference);
            continue;
        }

        texture_slice curr_slice = {
            .a =
                {
                    reference->texture.layer,
                    reference->texture.level,
                },
            .b =
                {
                    reference->texture.layer + reference->texture.layer_count,
                    reference->texture.level + reference->texture.level_count,
                },
        };

        std::vector<texture_slice> overlap_slices;
        std::size_t equal_slice = 0xFFFFFFFF;

        for (auto iter = texture_slices.begin(); iter != texture_slices.end();)
        {
            if (iter->is_equal(curr_slice))
            {
                equal_slice = std::distance(texture_slices.begin(), iter);
                break;
            }

            if (iter->is_overlap(curr_slice))
            {
                overlap_slices.push_back(*iter);
                iter = texture_slices.erase(iter);
            }
            else
            {
                ++iter;
            }
        }

        if (equal_slice != 0xFFFFFFFF)
        {
            evaluate_texture_transition(texture_slices[equal_slice], reference);
            continue;
        }

        for (auto& overlap_slice : overlap_slices)
        {
            auto intersection_slice = overlap_slice.subtract(curr_slice, texture_slices);
            evaluate_texture_transition(intersection_slice, reference);
            texture_slices.push_back(intersection_slice);
        }
    }
}

void render_graph::build_buffer_barriers(const resource_entry& entry)
{
    resource_state state;

    for (const auto* reference : get_references(entry))
    {
        if (reference->pass == m_initial_pass)
        {
            state = resource_state::make_initial_state(reference);
            continue;
        }

        auto transition = evaluate_transition(state, reference, reference->pass == m_final_pass);

        if (transition.requires_barrier)
        {
            auto& barriers = m_batches[reference->pass->get_batch_index()].buffer_barriers;

            if (state.barrier_batch != 0xFFFFFFFF)
            {
                state.barrier_index = static_cast<std::uint32_t>(barriers.size());
            }
            else
            {
                state.barrier_index = 0xFFFFFFFF;
            }

            auto& barrier = barriers.emplace_back();

            barrier.buffer = static_cast<rdg_buffer*>(reference->resource)->get_rhi();
            barrier.src_stages = transition.src_stages;
            barrier.src_access = transition.src_access;
            barrier.dst_stages = transition.dst_stages;
            barrier.dst_access = transition.dst_access;
            barrier.offset = 0;
            barrier.size = barrier.buffer->get_size();
        }
        else if (transition.requires_merge_with_previous)
        {
            auto& barrier = m_batches[state.barrier_batch].buffer_barriers[state.barrier_index];
            barrier.dst_stages |= transition.dst_stages;
            barrier.dst_access |= transition.dst_access;
        }
    }
}
} // namespace violet