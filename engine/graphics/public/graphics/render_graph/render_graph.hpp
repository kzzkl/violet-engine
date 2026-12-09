#pragma once

#include "graphics/render_graph/rdg_allocator.hpp"
#include "graphics/render_graph/rdg_pass.hpp"
#include "graphics/render_graph/rdg_resource.hpp"
#include "graphics/render_scene/render_scene.hpp"
#include "rhi/rhi_utils.hpp"

namespace violet
{
template <typename T, typename Graph>
concept render_graph_pass = requires(T t, Graph& graph) {
    { t.add(graph, std::declval<typename T::parameter>()) } -> std::same_as<void>;
} || requires(T t, Graph& graph) {
    { t.add(graph, std::declval<typename T::parameter>()) } -> std::same_as<typename T::output>;
};

class rdg_profiling;
class render_graph
{
public:
    render_graph(
        std::string_view name,
        const render_context* context = nullptr,
        rdg_allocator* allocator = nullptr) noexcept;
    render_graph(const render_graph&) = delete;
    ~render_graph();

    render_graph& operator=(const render_graph&) = delete;

    rdg_texture* add_texture(
        std::string_view name,
        rhi_texture* texture,
        rhi_texture_layout initial_layout = RHI_TEXTURE_LAYOUT_UNDEFINED,
        rhi_texture_layout final_layout = RHI_TEXTURE_LAYOUT_UNDEFINED);
    rdg_texture* add_texture(
        std::string_view name,
        rhi_extent extent,
        rhi_format format,
        rhi_texture_flags flags,
        std::uint32_t level_count = 1,
        std::uint32_t layer_count = 1,
        rhi_sample_count samples = RHI_SAMPLE_COUNT_1);

    rdg_buffer* add_buffer(std::string_view name, rhi_buffer* buffer);
    rdg_buffer* add_buffer(std::string_view name, std::size_t size, rhi_buffer_flags flags);

    template <typename T>
    auto add_pass(const T::parameter& parameter)
        requires render_graph_pass<T, render_graph>
    {
        T pass;
        return pass.add(*this, parameter);
    }

    template <typename T, typename SetupFunctor, typename ExecuteFunctor>
        requires std::is_invocable_v<SetupFunctor, T&, rdg_pass&> &&
                 std::is_invocable_v<ExecuteFunctor, const T&, rdg_command&>
    void add_pass(
        std::string_view name,
        rdg_pass_type pass_type,
        SetupFunctor&& setup,
        ExecuteFunctor&& execute)
    {
        auto* pass = m_allocator->allocate_pass<rdg_lambda_pass<T>>();
        pass->set_name(name);
        pass->set_pass_type(pass_type);
        pass->set_execute(std::forward<ExecuteFunctor>(execute));
        pass->setup(setup);

        add_pass(pass);
    }

    template <typename ExecuteFunctor>
        requires std::is_invocable_v<ExecuteFunctor, rdg_command&>
    void add_pass(std::string_view name, rdg_pass_type pass_type, ExecuteFunctor&& execute)
    {
        auto* pass = m_allocator->allocate_pass<rdg_lambda_pass<rdg_no_data>>();
        pass->set_name(name);
        pass->set_pass_type(pass_type);
        pass->set_execute(std::forward<ExecuteFunctor>(execute));

        add_pass(pass);
    }

    void begin_group(std::string_view group_name);
    void end_group();

    void compile();
    void record(rhi_command* command);

    bool is_empty() const noexcept
    {
        return m_passes.empty();
    }

    const render_context& get_context() const noexcept
    {
        return *m_context;
    }

    void set_profiling(rdg_profiling* profiling) noexcept
    {
        m_profiling = profiling;
    }

private:
    struct resource_entry
    {
        explicit resource_entry(rhi_texture* texture)
            : type(RDG_RESOURCE_TEXTURE),
              resource(texture)
        {
        }

        explicit resource_entry(rhi_buffer* buffer)
            : type(RDG_RESOURCE_BUFFER),
              resource(buffer)
        {
        }

        rdg_resource_type type;
        void* resource; // rhi_texture or rhi_buffer

        std::uint32_t reference_offset{0};
        std::uint32_t reference_count{0};
    };

    struct batch
    {
        std::vector<rhi_texture_barrier> texture_barriers;
        std::vector<rhi_buffer_barrier> buffer_barriers;

        rhi_render_pass* render_pass;
        std::vector<rhi_attachment> attachments;

        rdg_pass* begin_pass;
        rdg_pass* end_pass;
    };

    void cull();
    void allocate_resources();
    void merge_passes();
    void build_barriers();

    void build_texture_barriers(const resource_entry& entry);
    void build_buffer_barriers(const resource_entry& entry);

    void add_texture_barrier(
        const rdg_reference* prev_reference,
        const rdg_reference* curr_reference,
        std::uint32_t level,
        std::uint32_t level_count,
        std::uint32_t layer,
        std::uint32_t layer_count);
    void add_buffer_barrier(
        const rdg_reference* prev_reference,
        const rdg_reference* curr_reference,
        std::size_t offset,
        std::size_t size);

    void add_pass(rdg_pass* pass)
    {
        m_passes.push_back(pass);
        m_group_offset.push_back(m_groups.size());
    }

    std::span<rdg_reference*> get_references(const resource_entry& resource)
    {
        return {m_references.data() + resource.reference_offset, resource.reference_count};
    }

    std::vector<rdg_pass*> m_passes;

    std::vector<resource_entry> m_resources;
    std::vector<rdg_reference*> m_references;

    std::unordered_multimap<rhi_texture_desc, std::uint32_t, rhi_texture_hash> m_texture_map;
    std::unordered_multimap<rhi_buffer_desc, std::uint32_t, rhi_buffer_hash> m_buffer_map;

    std::uint32_t m_external_texture_count{0};
    std::uint32_t m_internal_texture_count{0};

    std::uint32_t m_external_buffer_count{0};
    std::uint32_t m_internal_buffer_count{0};

    std::vector<std::size_t> m_group_offset;
    std::vector<std::string> m_groups;

    std::vector<batch> m_batches;

    rdg_pass* m_final_pass;

    rdg_allocator* m_allocator{nullptr};
    std::unique_ptr<rdg_allocator> m_default_allocator;

    const render_context* m_context;

    rdg_profiling* m_profiling{nullptr};
};

class rdg_scope
{
public:
    rdg_scope(render_graph& graph, std::string_view name)
        : m_graph(graph)
    {
        m_graph.begin_group(name);
    }

    ~rdg_scope()
    {
        m_graph.end_group();
    }

private:
    render_graph& m_graph;
};
} // namespace violet