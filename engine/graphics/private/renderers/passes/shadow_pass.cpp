#include "graphics/renderers/passes/shadow_pass.hpp"
#include "graphics/geometry_manager.hpp"
#include "graphics/graphics_config.hpp"
#include "graphics/render_scene/render_scene_mesh.hpp"
#include "graphics/render_scene/render_scene_shadow.hpp"
#include "graphics/renderers/passes/scan_pass.hpp"
#include "virtual_shadow_map/vsm_common.hpp"
#include <format>

namespace violet
{
namespace
{
struct vsm_prepare_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/virtual_shadow_map/prepare.hlsl";

    struct constant_data
    {
        std::uint32_t virtual_page_indirect_args;
        std::uint32_t visible_virtual_page_indirect_args;
        std::uint32_t visible_virtual_page_texels_indirect_args;
        std::uint32_t render_physical_page_texels_indirect_args;

        std::uint32_t vsm_info;
        std::uint32_t lru_state;
        std::uint32_t lru_curr_index;
        std::uint32_t cluster_queue_state;

        std::uint32_t visible_mesh_indirect_args;
        std::uint32_t visible_cluster_indirect_args;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};

struct vsm_light_cull_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/virtual_shadow_map/light_cull.hlsl";

    struct constant_data
    {
        std::uint32_t shadow_light_buffer;
        std::uint32_t shadow_light_count;
        std::uint32_t vsm_info;
        std::uint32_t visible_light_list;
        std::uint32_t visible_vsm_list;
        std::uint32_t virtual_page_indirect_args;
        std::uint32_t camera_id;
        std::uint32_t vsm_clipmap_buffer;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
        {.space = 1, .desc = scene},
        {.space = 2, .desc = camera},
    };
};

struct vsm_clear_page_table_cs : public shader_cs
{
    static constexpr std::string_view path =
        "assets/shaders/virtual_shadow_map/clear_page_table.hlsl";

    struct constant_data
    {
        std::uint32_t visible_vsm_list;
        std::uint32_t virtual_page_table;
        std::uint32_t vsm_buffer;
        std::uint32_t vsm_bounds_buffer;
        std::uint32_t render_coarse_page;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};

struct vsm_mark_visible_pages_cs : public shader_cs
{
    static constexpr std::string_view path =
        "assets/shaders/virtual_shadow_map/mark_visible_pages.hlsl";

    struct constant_data
    {
        std::uint32_t depth_buffer;
        std::uint32_t shadow_light_buffer;
        std::uint32_t vsm_info;
        std::uint32_t visible_light_list;
        std::uint32_t visible_vsm_list;
        std::uint32_t virtual_page_table;
        std::uint32_t vsm_buffer;
        std::uint32_t vsm_clipmap_buffer;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
        {.space = 1, .desc = scene},
        {.space = 2, .desc = camera},
    };
};

struct vsm_mark_resident_pages_cs : public shader_cs
{
    static constexpr std::string_view path =
        "assets/shaders/virtual_shadow_map/mark_resident_pages.hlsl";

    struct constant_data
    {
        std::uint32_t virtual_page_table;
        std::uint32_t physical_page_table;
        std::uint32_t vsm_buffer;
        std::uint32_t frame;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};

struct vsm_mark_cache_dirty_pages_cs : public shader_cs
{
    static constexpr std::string_view path =
        "assets/shaders/virtual_shadow_map/mark_cache_dirty_pages.hlsl";

    struct constant_data
    {
        std::uint32_t vsm_buffer;
        std::uint32_t physical_page_table;
        std::uint32_t invalidation_regions_buffer;
        std::uint32_t invalidation_region_count;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};

struct vsm_build_dispatch_args_cs : public shader_cs
{
    static constexpr std::string_view path =
        "assets/shaders/virtual_shadow_map/build_dispatch_args.hlsl";

    struct constant_data
    {
        std::uint32_t vsm_info;
        std::uint32_t visible_vsm_list;
        std::uint32_t visible_virtual_page_list;
        std::uint32_t visible_virtual_page_indirect_args;
        std::uint32_t visible_virtual_page_texels_indirect_args;
        std::uint32_t virtual_page_table;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};

struct vsm_lru_mark_invalid_pages_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/virtual_shadow_map/update_lru.hlsl";
    static constexpr std::string_view entry_point = "mark_invalid_pages";

    struct constant_data
    {
        std::uint32_t physical_page_table;
        std::uint32_t lru_state;
        std::uint32_t lru_buffer;
        std::uint32_t lru_curr_index;
        std::uint32_t lru_prev_index;
        std::uint32_t lru_remap;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};

struct vsm_lru_remove_invalid_pages_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/virtual_shadow_map/update_lru.hlsl";
    static constexpr std::string_view entry_point = "remove_invalid_pages";

    struct constant_data
    {
        std::uint32_t physical_page_table;
        std::uint32_t lru_state;
        std::uint32_t lru_buffer;
        std::uint32_t lru_curr_index;
        std::uint32_t lru_prev_index;
        std::uint32_t lru_remap;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};

struct vsm_lru_append_unused_pages_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/virtual_shadow_map/update_lru.hlsl";
    static constexpr std::string_view entry_point = "append_unused_pages";

    struct constant_data
    {
        std::uint32_t physical_page_table;
        std::uint32_t lru_state;
        std::uint32_t lru_buffer;
        std::uint32_t lru_curr_index;
        std::uint32_t lru_prev_index;
        std::uint32_t lru_remap;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};

struct vsm_allocate_pages_cs : public shader_cs
{
    static constexpr std::string_view path =
        "assets/shaders/virtual_shadow_map/allocate_pages.hlsl";

    struct constant_data
    {
        std::uint32_t vsm_info;
        std::uint32_t visible_virtual_page_list;
        std::uint32_t vsm_buffer;
        std::uint32_t virtual_page_table;
        std::uint32_t physical_page_table;
        std::uint32_t vsm_bounds_buffer;
        std::uint32_t lru_state;
        std::uint32_t lru_buffer;
        std::uint32_t lru_curr_index;
        std::uint32_t render_physical_page_list;
        std::uint32_t render_physical_page_texels_indirect_args;
        std::uint32_t render_page_budget;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};

struct vsm_mark_coarse_pages_cs : public shader_cs
{
    static constexpr std::string_view path =
        "assets/shaders/virtual_shadow_map/mark_coarse_pages.hlsl";

    struct constant_data
    {
        std::uint32_t vsm_info;
        std::uint32_t visible_vsm_list;
        std::uint32_t vsm_buffer;
        std::uint32_t virtual_page_table;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
        {.space = 1, .desc = camera},
    };
};

struct vsm_mark_fallback_pages_cs : public shader_cs
{
    static constexpr std::string_view path =
        "assets/shaders/virtual_shadow_map/mark_fallback_pages.hlsl";

    struct constant_data
    {
        std::uint32_t vsm_info;
        std::uint32_t visible_vsm_list;
        std::uint32_t visible_virtual_page_list;
        std::uint32_t visible_virtual_page_indirect_args;
        std::uint32_t visible_virtual_page_texels_indirect_args;
        std::uint32_t vsm_buffer;
        std::uint32_t virtual_page_table;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};

struct vsm_clear_physical_pages_cs : public shader_cs
{
    static constexpr std::string_view path =
        "assets/shaders/virtual_shadow_map/clear_physical_pages.hlsl";

    struct constant_data
    {
        std::uint32_t visible_virtual_page_list;
        std::uint32_t render_physical_page_list;
        std::uint32_t virtual_page_table;
        std::uint32_t vsm_physical_shadow_map;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};

struct vsm_calculate_page_bounds_cs : public shader_cs
{
    static constexpr std::string_view path =
        "assets/shaders/virtual_shadow_map/calculate_page_bounds.hlsl";

    struct constant_data
    {
        std::uint32_t visible_vsm_list;
        std::uint32_t vsm_bounds_buffer;
        std::uint32_t virtual_page_table;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};

struct vsm_instance_cull_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/virtual_shadow_map/instance_cull.hlsl";

    struct constant_data
    {
        std::uint32_t vsm_info;
        std::uint32_t vsm_buffer;
        std::uint32_t vsm_bounds_buffer;

        std::uint32_t virtual_page_table;
        std::uint32_t physical_page_table;

        std::uint32_t visible_vsm_list;

        std::uint32_t hzb;
        std::uint32_t hzb_sampler;

        std::uint32_t section_batch_ranges;

        std::uint32_t visible_meshes;
        std::uint32_t visible_mesh_indirect_args;

        std::uint32_t cluster_queue;
        std::uint32_t cluster_queue_state;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
        {.space = 1, .desc = scene},
    };
};

struct vsm_prepare_cluster_cull_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/cull/prepare_cluster_cull.hlsl";

    struct constant_data
    {
        std::uint32_t cluster_queue_state;
        std::uint32_t dispatch_buffer;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};

struct vsm_cluster_cull_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/virtual_shadow_map/cluster_cull.hlsl";

    struct constant_data
    {
        std::uint32_t vsm_info;
        std::uint32_t vsm_buffer;
        std::uint32_t vsm_bounds_buffer;
        std::uint32_t virtual_page_table;
        std::uint32_t physical_page_table;

        std::uint32_t hzb;
        std::uint32_t hzb_sampler;

        float threshold;

        std::uint32_t cluster_node_buffer;
        std::uint32_t cluster_queue;
        std::uint32_t cluster_queue_state;

        std::uint32_t cluster_batch_ranges;

        std::uint32_t visible_clusters;
        std::uint32_t visible_cluster_indirect_args;

        std::uint32_t max_cluster_nodes;
        std::uint32_t max_draw_instances;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
        {.space = 1, .desc = scene},
    };
};

struct vsm_build_hzb_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/virtual_shadow_map/build_hzb.hlsl";

    struct constant_data
    {
        std::uint32_t physical_page_table;
        std::uint32_t prev_buffer;
        std::uint32_t next_buffer;
        std::uint32_t hzb_sampler;
        std::uint32_t next_size;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};

struct vsm_build_draw_commands_cs : public shader_cs
{
    static constexpr std::string_view path =
        "assets/shaders/virtual_shadow_map/build_draw_commands.hlsl";

    struct constant_data
    {
        std::uint32_t vsm_info;

        std::uint32_t batches;
        std::uint32_t batch_ranges;
        std::uint32_t batch_count;

        std::uint32_t geometry_batch_offsets;

        std::uint32_t draw_commands;
        std::uint32_t draw_counts;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
        {.space = 1, .desc = scene},
    };
};

struct vsm_build_draw_infos_cs : public shader_cs
{
    static constexpr std::string_view path =
        "assets/shaders/virtual_shadow_map/build_draw_infos.hlsl";

    struct constant_data
    {
        std::uint32_t vsm_info;
        std::uint32_t batch_ranges;
        std::uint32_t visible_items;
        std::uint32_t draw_infos;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
        {.space = 1, .desc = scene},
    };
};

struct vsm_shadow_vs : public shader_vs
{
    static constexpr std::string_view path = "assets/shaders/virtual_shadow_map/render_shadow.hlsl";

    struct constant_data
    {
        std::uint32_t draw_infos;
        std::uint32_t vsm_bounds;
        float slope_depth_bias_scale;
        float max_slope_depth_bias;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
        {.space = 1, .desc = scene},
        {.space = 2, .desc = shadow_render},
    };
};

struct vsm_shadow_fs : public shader_fs
{
    static constexpr std::string_view path = "assets/shaders/virtual_shadow_map/render_shadow.hlsl";

    using constant_data = vsm_shadow_vs::constant_data;

    static constexpr parameter_layout parameters = vsm_shadow_vs::parameters;
};

struct vsm_merge_physical_pages_cs : public shader_cs
{
    static constexpr std::string_view path =
        "assets/shaders/virtual_shadow_map/merge_physical_pages.hlsl";

    struct constant_data
    {
        std::uint32_t visible_virtual_page_list;
        std::uint32_t virtual_page_table;
        std::uint32_t vsm_physical_shadow_map;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};

struct vsm_debug_constant_data
{
    std::uint32_t debug_info;
    std::uint32_t debug_info_index;
    std::uint32_t debug_output;
    std::uint32_t depth_buffer;
    std::uint32_t vsm_info;
    std::uint32_t vsm_buffer;
    std::uint32_t virtual_page_table;
    std::uint32_t vsm_clipmap_buffer;
    std::uint32_t light_id;
};

struct vsm_debug_info_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/virtual_shadow_map/vsm_debug.hlsl";
    static constexpr std::string_view entry_point = "debug_info";

    using constant_data = vsm_debug_constant_data;

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
        {.space = 1, .desc = scene},
        {.space = 2, .desc = camera},
    };
};

struct vsm_debug_page_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/virtual_shadow_map/vsm_debug.hlsl";
    static constexpr std::string_view entry_point = "debug_page";

    using constant_data = vsm_debug_constant_data;

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
        {.space = 1, .desc = scene},
        {.space = 2, .desc = camera},
    };
};

struct vsm_debug_page_cache_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/virtual_shadow_map/vsm_debug.hlsl";
    static constexpr std::string_view entry_point = "debug_page_cache";

    using constant_data = vsm_debug_constant_data;

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
        {.space = 1, .desc = scene},
        {.space = 2, .desc = camera},
    };
};

struct vsm_debug_cull_vs : public shader_vs
{
    static constexpr std::string_view path =
        "assets/shaders/virtual_shadow_map/vsm_debug_cull.hlsl";

    struct constant_data
    {
        std::uint32_t draw_infos;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
        {.space = 1, .desc = scene},
        {.space = 2, .desc = camera},
    };
};

struct vsm_debug_cull_fs : public shader_fs
{
    static constexpr std::string_view path =
        "assets/shaders/virtual_shadow_map/vsm_debug_cull.hlsl";

    using constant_data = vsm_debug_cull_vs::constant_data;

    static constexpr parameter_layout parameters = vsm_debug_cull_vs::parameters;
};

// Pipeline cache layout: [cull mode][cluster][opacity cutoff].
constexpr std::uint32_t SHADOW_PIPELINE_COUNT = 16;

std::uint32_t get_shadow_pipeline_index(rhi_cull_mode cull_mode, bool cluster, bool opacity_cutoff)
{
    std::uint32_t index = static_cast<std::uint32_t>(cull_mode);
    index <<= 1;
    index |= cluster ? 1 : 0;
    index <<= 1;
    index |= opacity_cutoff ? 1 : 0;
    return index;
}

std::array<rdg_raster_pipeline, SHADOW_PIPELINE_COUNT> get_shadow_pipelines()
{
    auto& device = render_device::instance();

    std::array<rdg_raster_pipeline, SHADOW_PIPELINE_COUNT> pipelines = {};

    constexpr std::array<rhi_cull_mode, 3> cull_modes = {
        RHI_CULL_MODE_NONE,
        RHI_CULL_MODE_BACK,
        RHI_CULL_MODE_FRONT,
    };
    static_assert(
        cull_modes.size() * 2 * 2 <= SHADOW_PIPELINE_COUNT,
        "Shadow pipeline index overflows the pipeline cache.");

    for (rhi_cull_mode cull_mode : cull_modes)
    {
        for (std::uint32_t cluster = 0; cluster < 2; ++cluster)
        {
            for (std::uint32_t opacity_cutoff = 0; opacity_cutoff < 2; ++opacity_cutoff)
            {
                std::vector<std::wstring> defines;
                if (opacity_cutoff != 0)
                {
                    defines.emplace_back(L"-DSHADER_VARIANT_OPACITY_CUTOFF");
                }

                if (cluster != 0)
                {
                    defines.emplace_back(L"-DSHADER_VARIANT_CLUSTER");
                }

                pipelines[get_shadow_pipeline_index(cull_mode, cluster != 0, opacity_cutoff != 0)] =
                    {
                        .vertex_shader = device.get_shader<vsm_shadow_vs>(defines),
                        .fragment_shader = device.get_shader<vsm_shadow_fs>(defines),
                        .rasterizer_state = device.get_rasterizer_state(cull_mode),
                        .depth_stencil_state =
                            device.get_depth_stencil_state<false, false, RHI_COMPARE_OP_GREATER>(),
                };
            }
        }
    }

    return pipelines;
}

const rdg_raster_pipeline& get_shadow_pipeline(
    rhi_cull_mode cull_mode,
    bool cluster,
    bool opacity_cutoff)
{
    static const auto pipelines = get_shadow_pipelines();
    return pipelines[get_shadow_pipeline_index(cull_mode, cluster, opacity_cutoff)];
}
} // namespace

void shadow_pass::add(render_graph& graph, const parameter& parameter)
{
    rdg_scope scope(graph, "Shadow Pass");

    const auto& shadow_batcher =
        graph.get_context().get_module<render_scene_mesh>().get_shadow_batcher();

    m_has_meshes = shadow_batcher.get_instance_count(GEOMETRY_BATCH_DOMAIN_MESH) != 0;
    m_has_clusters = shadow_batcher.get_instance_count(GEOMETRY_BATCH_DOMAIN_CLUSTER) != 0;

    if (parameter.hzb != nullptr)
    {
        m_hzb_sampler = render_device::instance().get_sampler({
            .mag_filter = RHI_FILTER_LINEAR,
            .min_filter = RHI_FILTER_LINEAR,
            .address_mode_u = RHI_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
            .address_mode_v = RHI_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
            .address_mode_w = RHI_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
            .min_level = 0.0f,
            .max_level = -1.0f,
            .reduction_mode = RHI_SAMPLER_REDUCTION_MODE_MIN,
        });
    }

    m_virtual_page_indirect_args = graph.add_buffer(
        "VSM Virtual Page Table Indirect Args",
        sizeof(shader::dispatch_command),
        RHI_BUFFER_STORAGE | RHI_BUFFER_INDIRECT);

    m_visible_virtual_page_list = graph.add_buffer(
        "VSM Visible Virtual Page List",
        sizeof(std::uint32_t) * 8 * 1024,
        RHI_BUFFER_STORAGE);
    m_visible_virtual_page_indirect_args = graph.add_buffer(
        "VSM Visible Virtual Page Indirect Args",
        sizeof(shader::dispatch_command),
        RHI_BUFFER_STORAGE | RHI_BUFFER_INDIRECT);
    m_visible_virtual_page_texels_indirect_args = graph.add_buffer(
        "VSM Visible Virtual Page Texels Indirect Args",
        sizeof(shader::dispatch_command),
        RHI_BUFFER_STORAGE | RHI_BUFFER_INDIRECT);

    m_render_physical_page_list = graph.add_buffer(
        "VSM Render Physical Page List",
        VSM_PHYSICAL_PAGE_TABLE_PAGE_COUNT * sizeof(std::uint32_t),
        RHI_BUFFER_STORAGE);
    m_render_physical_page_texels_indirect_args = graph.add_buffer(
        "VSM Render Physical Page Texels Indirect Args",
        sizeof(shader::dispatch_command),
        RHI_BUFFER_STORAGE | RHI_BUFFER_INDIRECT);

    m_vsm_bounds_buffer = graph.add_buffer(
        "VSM Projection Buffer",
        sizeof(vec4u) * MAX_VSM_COUNT * 2,
        RHI_BUFFER_STORAGE);

    struct vsm_info
    {
        std::uint32_t visible_light_count;
        std::uint32_t visible_vsm_count;
        std::uint32_t visible_virtual_page_count;
        std::uint32_t render_virtual_page_count;

        std::uint32_t visible_mesh_count;
        std::uint32_t visible_cluster_count;

        std::uint32_t mesh_draw_count;
        std::uint32_t cluster_draw_count;
    };
    m_vsm_info = graph.add_buffer("VSM Info", sizeof(vsm_info), RHI_BUFFER_STORAGE);
    m_visible_light_list = graph.add_buffer(
        "VSM Visible Light IDs",
        MAX_SHADOW_LIGHT_COUNT * sizeof(std::uint32_t), // light id.
        RHI_BUFFER_STORAGE);
    m_visible_vsm_list = graph.add_buffer(
        "VSM Visible VSM IDs",
        MAX_VSM_COUNT * sizeof(std::uint32_t), // vsm id.
        RHI_BUFFER_STORAGE);

    std::uint32_t max_draw_commands = graphics_config::get_max_draw_commands();
    std::uint32_t max_draw_instances = graphics_config::get_max_draw_instances();

    if (m_has_meshes)
    {
        std::uint32_t mesh_count = shadow_batcher.get_instance_count(GEOMETRY_BATCH_DOMAIN_MESH);
        mesh_count = math::next_power_of_two(mesh_count);
        mesh_count = std::max(mesh_count * 2, 256u);

        struct vsm_visible_mesh
        {
            std::uint32_t instance_id;
            std::uint32_t instance_offset;
            std::uint32_t vsm_id;
        };
        m_visible_meshes = graph.add_buffer(
            "VSM Visible Meshes",
            std::min(mesh_count, max_draw_commands) * sizeof(vsm_visible_mesh),
            RHI_BUFFER_STORAGE);
        m_visible_mesh_indirect_args = graph.add_buffer(
            "VSM Visible Mesh Indirect Args",
            sizeof(shader::dispatch_command),
            RHI_BUFFER_STORAGE | RHI_BUFFER_INDIRECT);

        m_section_batch_ranges = graph.add_buffer(
            "VSM Section Batch Ranges",
            shadow_batcher.get_section_batch_capacity() * sizeof(vec2u),
            RHI_BUFFER_STORAGE | RHI_BUFFER_TRANSFER_DST);

        std::uint32_t mesh_instance_count =
            shadow_batcher.get_instance_count(GEOMETRY_BATCH_DOMAIN_MESH);
        mesh_instance_count = math::next_power_of_two(mesh_instance_count);
        mesh_instance_count = std::max(mesh_instance_count * 2, 256u);

        m_mesh_draw_commands = graph.add_buffer(
            "VSM Mesh Draw Commands",
            std::min(shadow_batcher.get_section_batch_capacity(), max_draw_commands) *
                sizeof(shader::draw_indexed_command),
            RHI_BUFFER_STORAGE | RHI_BUFFER_INDIRECT);

        struct vsm_mesh_draw_info
        {
            std::uint32_t instance_id;
            std::uint32_t mesh_id;
            std::uint32_t material_address;
            std::uint32_t section_id;
            std::uint32_t vsm_id;
        };
        m_mesh_draw_infos = graph.add_buffer(
            "VSM Mesh Draw Infos",
            std::min(mesh_instance_count, max_draw_instances) * sizeof(vsm_mesh_draw_info),
            RHI_BUFFER_STORAGE);
    }

    if (m_has_clusters)
    {
        struct vsm_visible_cluster
        {
            std::uint32_t instance_id;
            std::uint32_t cluster_id;
            std::uint32_t draw_index;
            std::uint32_t vsm_id;
        };
        m_visible_clusters = graph.add_buffer(
            "VSM Visible Clusters",
            max_draw_instances * sizeof(vsm_visible_cluster),
            RHI_BUFFER_STORAGE);
        m_visible_cluster_indirect_args = graph.add_buffer(
            "VSM Visible Cluster Indirect Args",
            sizeof(shader::dispatch_command),
            RHI_BUFFER_STORAGE | RHI_BUFFER_INDIRECT);

        m_cluster_batch_ranges = graph.add_buffer(
            "VSM Cluster Batch Ranges",
            shadow_batcher.get_cluster_batch_capacity() * sizeof(vec2u),
            RHI_BUFFER_STORAGE | RHI_BUFFER_TRANSFER_DST);

        m_cluster_queue = graph.add_buffer(
            "VSM Cluster Queue",
            graphics_config::get_max_candidate_clusters() * sizeof(vec3u),
            RHI_BUFFER_STORAGE);
        m_cluster_queue_state = graph.add_buffer(
            "VSM Cluster Queue State",
            6 * sizeof(std::uint32_t),
            RHI_BUFFER_STORAGE);

        m_cluster_draw_commands = graph.add_buffer(
            "VSM Cluster Draw Commands",
            std::min(shadow_batcher.get_cluster_batch_capacity(), max_draw_commands) *
                sizeof(shader::draw_command),
            RHI_BUFFER_STORAGE | RHI_BUFFER_INDIRECT);

        struct vsm_cluster_draw_info
        {
            std::uint32_t instance_id;
            std::uint32_t mesh_id;
            std::uint32_t material_address;
            std::uint32_t cluster_id;
            std::uint32_t stream_offset;
            std::uint32_t vsm_id;
        };
        m_cluster_draw_infos = graph.add_buffer(
            "VSM Cluster Draw Infos",
            max_draw_instances * sizeof(vsm_cluster_draw_info),
            RHI_BUFFER_STORAGE);
    }

    std::uint32_t geometry_batch_count =
        static_cast<std::uint32_t>(shadow_batcher.get_geometry_batches().size());

    m_draw_counts = graph.add_buffer(
        "VSM Draw Count Buffer",
        math::next_power_of_two(geometry_batch_count) * sizeof(std::uint32_t),
        RHI_BUFFER_STORAGE | RHI_BUFFER_INDIRECT | RHI_BUFFER_TRANSFER_DST);

    // // Draw buffer for static and dynamic instances.
    // std::uint32_t draw_command_count =
    //     math::next_power_of_two(shadow_batches.get_max_batch_draw_call_count()) * 2;
    // m_batch_count = math::next_power_of_two(shadow_batches.get_batch_count());

    // m_draw_commands = graph.add_buffer(
    //     "VSM Draw Buffer",
    //     sizeof(shader::draw_command) * draw_command_count,
    //     RHI_BUFFER_STORAGE | RHI_BUFFER_INDIRECT);

    // m_draw_infos = graph.add_buffer(
    //     "VSM Draw Info Buffer",
    //     sizeof(vec4u) *
    //         VSM_MAX_SHADOW_DRAWS_PER_FRAME, // x: vsm id, y: instance id, z: cluster id, w:
    //         unused.
    //     RHI_BUFFER_STORAGE);

    // m_cluster_queue = graph.add_buffer(
    //     "VSM Cluster Queue",
    //     graphics_config::get_max_candidate_cluster_count() * sizeof(vec3u),
    //     RHI_BUFFER_STORAGE);
    // m_cluster_queue_state =
    //     graph.add_buffer("VSM Cluster Queue State", 6 * sizeof(std::uint32_t),
    //     RHI_BUFFER_STORAGE);

    prepare(graph, parameter);
    light_cull(graph, parameter);
    clear_page_table(graph, parameter);
    mark_visible_pages(graph, parameter);

    if (parameter.render_coarse_page)
    {
        mark_coarse_pages(graph, parameter);
    }

    mark_cache_dirty_pages(graph, parameter);
    mark_resident_pages(graph, parameter);
    build_dispatch_args(graph, parameter);
    update_lru(graph, parameter);
    allocate_pages(graph, parameter);

    if (parameter.render_page_budget != 0)
    {
        mark_fallback_pages(graph, parameter);
    }

    clear_physical_pages(graph, parameter);

    instance_cull(graph, parameter);

    if (m_has_meshes)
    {
        rdg_scope mesh_scope(graph, "Mesh");
        build_draw_commands(graph, false);
        build_draw_infos(graph, false);
    }

    if (m_has_clusters)
    {
        rdg_scope cluster_scope(graph, "Cluster");
        cluster_cull(graph, parameter);
        build_draw_commands(graph, true);
        build_draw_infos(graph, true);
    }

    render_shadow(graph, parameter);

    merge_physical_pages(graph, parameter);

    build_hzb(graph, parameter);

    add_debug_pass(graph, parameter);
}

void shadow_pass::prepare(render_graph& graph, const parameter& parameter)
{
    struct pass_data
    {
        rdg_buffer_uav virtual_page_indirect_args;
        rdg_buffer_uav visible_virtual_page_indirect_args;
        rdg_buffer_uav visible_virtual_page_texels_indirect_args;
        rdg_buffer_uav render_physical_page_texels_indirect_args;

        rdg_buffer_uav vsm_info;
        rdg_buffer_uav lru_state;
        std::uint32_t lru_curr_index;
        rdg_buffer_uav cluster_queue_state;

        rdg_buffer_uav visible_mesh_indirect_args;
        rdg_buffer_uav visible_cluster_indirect_args;
    };

    graph.add_pass<pass_data>(
        "VSM Prepare",
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            data.virtual_page_indirect_args =
                pass.add_buffer_uav(m_virtual_page_indirect_args, RHI_PIPELINE_STAGE_COMPUTE);
            data.visible_virtual_page_indirect_args = pass.add_buffer_uav(
                m_visible_virtual_page_indirect_args,
                RHI_PIPELINE_STAGE_COMPUTE);
            data.visible_virtual_page_texels_indirect_args = pass.add_buffer_uav(
                m_visible_virtual_page_texels_indirect_args,
                RHI_PIPELINE_STAGE_COMPUTE);
            data.render_physical_page_texels_indirect_args = pass.add_buffer_uav(
                m_render_physical_page_texels_indirect_args,
                RHI_PIPELINE_STAGE_COMPUTE);

            data.vsm_info = pass.add_buffer_uav(m_vsm_info, RHI_PIPELINE_STAGE_COMPUTE);
            data.lru_state = pass.add_buffer_uav(parameter.lru_state, RHI_PIPELINE_STAGE_COMPUTE);
            data.lru_curr_index = parameter.lru_curr_index;

            if (m_cluster_queue_state)
            {
                data.cluster_queue_state =
                    pass.add_buffer_uav(m_cluster_queue_state, RHI_PIPELINE_STAGE_COMPUTE);
            }
            else
            {
                data.cluster_queue_state.reset();
            }

            if (m_visible_mesh_indirect_args)
            {
                data.visible_mesh_indirect_args =
                    pass.add_buffer_uav(m_visible_mesh_indirect_args, RHI_PIPELINE_STAGE_COMPUTE);
            }
            else
            {
                data.visible_mesh_indirect_args.reset();
            }

            if (m_visible_cluster_indirect_args)
            {
                data.visible_cluster_indirect_args = pass.add_buffer_uav(
                    m_visible_cluster_indirect_args,
                    RHI_PIPELINE_STAGE_COMPUTE);
            }
            else
            {
                data.visible_cluster_indirect_args.reset();
            }
        },
        [](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline({
                .compute_shader = device.get_shader<vsm_prepare_cs>(),
            });

            command.set_constant(
                vsm_prepare_cs::constant_data{
                    .virtual_page_indirect_args = data.virtual_page_indirect_args.get_bindless(),
                    .visible_virtual_page_indirect_args =
                        data.visible_virtual_page_indirect_args.get_bindless(),
                    .visible_virtual_page_texels_indirect_args =
                        data.visible_virtual_page_texels_indirect_args.get_bindless(),
                    .render_physical_page_texels_indirect_args =
                        data.render_physical_page_texels_indirect_args.get_bindless(),
                    .vsm_info = data.vsm_info.get_bindless(),
                    .lru_state = data.lru_state.get_bindless(),
                    .lru_curr_index = data.lru_curr_index,
                    .cluster_queue_state =
                        data.cluster_queue_state ? data.cluster_queue_state.get_bindless() : 0,
                    .visible_mesh_indirect_args =
                        data.visible_mesh_indirect_args ?
                            data.visible_mesh_indirect_args.get_bindless() :
                            0,
                    .visible_cluster_indirect_args =
                        data.visible_cluster_indirect_args ?
                            data.visible_cluster_indirect_args.get_bindless() :
                            0,

                });

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);

            command.dispatch_1d(1, 1);
        });

    struct clear_pass_data
    {
        rdg_buffer_ref draw_counts;

        rdg_buffer_ref section_batch_ranges;
        rdg_buffer_ref cluster_batch_ranges;
    };

    graph.add_pass<clear_pass_data>(
        "VSM Initialize Buffer",
        RDG_PASS_TRANSFER,
        [&](clear_pass_data& data, rdg_pass& pass)
        {
            data.draw_counts = pass.add_buffer(
                m_draw_counts,
                RHI_PIPELINE_STAGE_TRANSFER,
                RHI_ACCESS_TRANSFER_WRITE);

            if (m_section_batch_ranges != nullptr)
            {
                data.section_batch_ranges = pass.add_buffer(
                    m_section_batch_ranges,
                    RHI_PIPELINE_STAGE_TRANSFER,
                    RHI_ACCESS_TRANSFER_WRITE);
            }
            else
            {
                data.section_batch_ranges.reset();
            }

            if (m_cluster_batch_ranges != nullptr)
            {
                data.cluster_batch_ranges = pass.add_buffer(
                    m_cluster_batch_ranges,
                    RHI_PIPELINE_STAGE_TRANSFER,
                    RHI_ACCESS_TRANSFER_WRITE);
            }
            else
            {
                data.cluster_batch_ranges.reset();
            }
        },
        [](const clear_pass_data& data, rdg_command& command)
        {
            command.zero_buffer(data.draw_counts.get_rhi());

            if (data.section_batch_ranges)
            {
                command.zero_buffer(data.section_batch_ranges.get_rhi());
            }

            if (data.cluster_batch_ranges)
            {
                command.zero_buffer(data.cluster_batch_ranges.get_rhi());
            }
        });
}

void shadow_pass::light_cull(render_graph& graph, const parameter& parameter)
{
    struct pass_data
    {
        rdg_buffer_srv shadow_light_buffer;
        std::uint32_t shadow_light_count;

        rdg_buffer_uav vsm_info;
        rdg_buffer_uav visible_light_list;
        rdg_buffer_uav visible_vsm_list;
        rdg_buffer_uav virtual_page_indirect_args;
        std::uint32_t camera_id;
        rdg_buffer_srv vsm_clipmap_buffer;
    };

    graph.add_pass<pass_data>(
        "VSM Light Cull",
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            data.shadow_light_buffer =
                pass.add_buffer_srv(parameter.shadow_light_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.shadow_light_count =
                graph.get_context().get_module<render_scene_shadow>().get_shadow_light_count();

            data.vsm_info = pass.add_buffer_uav(m_vsm_info, RHI_PIPELINE_STAGE_COMPUTE);
            data.visible_light_list =
                pass.add_buffer_uav(m_visible_light_list, RHI_PIPELINE_STAGE_COMPUTE);
            data.visible_vsm_list =
                pass.add_buffer_uav(m_visible_vsm_list, RHI_PIPELINE_STAGE_COMPUTE);
            data.virtual_page_indirect_args =
                pass.add_buffer_uav(m_virtual_page_indirect_args, RHI_PIPELINE_STAGE_COMPUTE);
            data.camera_id = graph.get_context().get_camera().id;
            data.vsm_clipmap_buffer =
                pass.add_buffer_srv(parameter.vsm_clipmap_buffer, RHI_PIPELINE_STAGE_COMPUTE);
        },
        [](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline({
                .compute_shader = device.get_shader<vsm_light_cull_cs>(),
            });

            command.set_constant(
                vsm_light_cull_cs::constant_data{
                    .shadow_light_buffer = data.shadow_light_buffer.get_bindless(),
                    .shadow_light_count = data.shadow_light_count,
                    .vsm_info = data.vsm_info.get_bindless(),
                    .visible_light_list = data.visible_light_list.get_bindless(),
                    .visible_vsm_list = data.visible_vsm_list.get_bindless(),
                    .virtual_page_indirect_args = data.virtual_page_indirect_args.get_bindless(),
                    .camera_id = data.camera_id,
                    .vsm_clipmap_buffer = data.vsm_clipmap_buffer.get_bindless(),
                });

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);
            command.set_parameter(1, RDG_PARAMETER_SCENE);
            command.set_parameter(2, RDG_PARAMETER_CAMERA);

            command.dispatch_1d(data.shadow_light_count);
        });
}

void shadow_pass::clear_page_table(render_graph& graph, const parameter& parameter)
{
    struct pass_data
    {
        rdg_buffer_srv visible_vsm_list;
        rdg_buffer_uav virtual_page_table;
        rdg_buffer_srv vsm_buffer;
        rdg_buffer_uav vsm_bounds_buffer;
        rdg_buffer_ref virtual_page_indirect_args;
        bool render_coarse_page;
    };

    graph.add_pass<pass_data>(
        "VSM Clear Page Table",
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            data.visible_vsm_list =
                pass.add_buffer_srv(m_visible_vsm_list, RHI_PIPELINE_STAGE_COMPUTE);
            data.virtual_page_table =
                pass.add_buffer_uav(parameter.virtual_page_table, RHI_PIPELINE_STAGE_COMPUTE);
            data.vsm_buffer = pass.add_buffer_srv(parameter.vsm_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.vsm_bounds_buffer =
                pass.add_buffer_uav(m_vsm_bounds_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.virtual_page_indirect_args = pass.add_buffer(
                m_virtual_page_indirect_args,
                RHI_PIPELINE_STAGE_DRAW_INDIRECT,
                RHI_ACCESS_INDIRECT_COMMAND_READ);
            data.render_coarse_page = parameter.render_coarse_page;
        },
        [](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline({
                .compute_shader = device.get_shader<vsm_clear_page_table_cs>(),
            });

            command.set_constant(
                vsm_clear_page_table_cs::constant_data{
                    .visible_vsm_list = data.visible_vsm_list.get_bindless(),
                    .virtual_page_table = data.virtual_page_table.get_bindless(),
                    .vsm_buffer = data.vsm_buffer.get_bindless(),
                    .vsm_bounds_buffer = data.vsm_bounds_buffer.get_bindless(),
                    .render_coarse_page = data.render_coarse_page,
                });

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);

            command.dispatch_indirect(data.virtual_page_indirect_args.get_rhi());
        });
}

void shadow_pass::mark_visible_pages(render_graph& graph, const parameter& parameter)
{
    struct pass_data
    {
        rdg_texture_srv depth_buffer;
        rdg_buffer_srv shadow_light_buffer;
        rdg_buffer_srv vsm_info;
        rdg_buffer_srv visible_light_list;
        rdg_buffer_srv visible_vsm_list;
        rdg_buffer_uav virtual_page_table;
        rdg_buffer_srv vsm_buffer;
        rdg_buffer_srv vsm_clipmap_buffer;
    };

    graph.add_pass<pass_data>(
        "VSM Mark Visible Pages",
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            data.depth_buffer =
                pass.add_texture_srv(parameter.depth_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.shadow_light_buffer =
                pass.add_buffer_srv(parameter.shadow_light_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.vsm_info = pass.add_buffer_srv(m_vsm_info, RHI_PIPELINE_STAGE_COMPUTE);
            data.visible_light_list =
                pass.add_buffer_srv(m_visible_light_list, RHI_PIPELINE_STAGE_COMPUTE);
            data.visible_vsm_list =
                pass.add_buffer_srv(m_visible_vsm_list, RHI_PIPELINE_STAGE_COMPUTE);
            data.virtual_page_table =
                pass.add_buffer_uav(parameter.virtual_page_table, RHI_PIPELINE_STAGE_COMPUTE);
            data.vsm_buffer = pass.add_buffer_srv(parameter.vsm_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.vsm_clipmap_buffer =
                pass.add_buffer_srv(parameter.vsm_clipmap_buffer, RHI_PIPELINE_STAGE_COMPUTE);
        },
        [](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline({
                .compute_shader = device.get_shader<vsm_mark_visible_pages_cs>(),
            });
            command.set_constant(
                vsm_mark_visible_pages_cs::constant_data{
                    .depth_buffer = data.depth_buffer.get_bindless(),
                    .shadow_light_buffer = data.shadow_light_buffer.get_bindless(),
                    .vsm_info = data.vsm_info.get_bindless(),
                    .visible_light_list = data.visible_light_list.get_bindless(),
                    .visible_vsm_list = data.visible_vsm_list.get_bindless(),
                    .virtual_page_table = data.virtual_page_table.get_bindless(),
                    .vsm_buffer = data.vsm_buffer.get_bindless(),
                    .vsm_clipmap_buffer = data.vsm_clipmap_buffer.get_bindless(),
                });

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);
            command.set_parameter(1, RDG_PARAMETER_SCENE);
            command.set_parameter(2, RDG_PARAMETER_CAMERA);

            auto extent = data.depth_buffer.get_extent();
            command.dispatch_2d(extent.width, extent.height);
        });
}

void shadow_pass::mark_coarse_pages(render_graph& graph, const parameter& parameter)
{
    struct pass_data
    {
        rdg_buffer_srv vsm_info;
        rdg_buffer_srv visible_vsm_list;
        rdg_buffer_srv vsm_buffer;
        rdg_buffer_uav virtual_page_table;

        std::uint32_t vsm_count;
    };

    graph.add_pass<pass_data>(
        "VSM Mark Coarse Pages",
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            data.vsm_info = pass.add_buffer_srv(m_vsm_info, RHI_PIPELINE_STAGE_COMPUTE);
            data.visible_vsm_list =
                pass.add_buffer_srv(m_visible_vsm_list, RHI_PIPELINE_STAGE_COMPUTE);
            data.vsm_buffer = pass.add_buffer_srv(parameter.vsm_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.virtual_page_table =
                pass.add_buffer_uav(parameter.virtual_page_table, RHI_PIPELINE_STAGE_COMPUTE);

            data.vsm_count = graph.get_context().get_module<render_scene_shadow>().get_vsm_count();
        },
        [](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline({
                .compute_shader = device.get_shader<vsm_mark_coarse_pages_cs>(),
            });

            command.set_constant(
                vsm_mark_coarse_pages_cs::constant_data{
                    .vsm_info = data.vsm_info.get_bindless(),
                    .visible_vsm_list = data.visible_vsm_list.get_bindless(),
                    .vsm_buffer = data.vsm_buffer.get_bindless(),
                    .virtual_page_table = data.virtual_page_table.get_bindless(),
                });

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);
            command.set_parameter(1, RDG_PARAMETER_CAMERA);

            command.dispatch_1d(data.vsm_count);
        });
}

void shadow_pass::mark_resident_pages(render_graph& graph, const parameter& parameter)
{
    struct pass_data
    {
        rdg_buffer_uav virtual_page_table;
        rdg_buffer_uav physical_page_table;
        rdg_buffer_srv vsm_buffer;
    };

    graph.add_pass<pass_data>(
        "VSM Mark Resident Pages",
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            data.virtual_page_table =
                pass.add_buffer_uav(parameter.virtual_page_table, RHI_PIPELINE_STAGE_COMPUTE);
            data.physical_page_table =
                pass.add_buffer_uav(parameter.physical_page_table, RHI_PIPELINE_STAGE_COMPUTE);
            data.vsm_buffer = pass.add_buffer_srv(parameter.vsm_buffer, RHI_PIPELINE_STAGE_COMPUTE);
        },
        [](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline({
                .compute_shader = device.get_shader<vsm_mark_resident_pages_cs>(),
            });

            command.set_constant(
                vsm_mark_resident_pages_cs::constant_data{
                    .virtual_page_table = data.virtual_page_table.get_bindless(),
                    .physical_page_table = data.physical_page_table.get_bindless(),
                    .vsm_buffer = data.vsm_buffer.get_bindless(),
                    .frame = device.get_frame_count(),
                });

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);

            command.dispatch_1d(VSM_PHYSICAL_PAGE_TABLE_PAGE_COUNT);
        });
}

void shadow_pass::mark_cache_dirty_pages(render_graph& graph, const parameter& parameter)
{
    const auto& shadow_module = graph.get_context().get_module<render_scene_shadow>();

    if (shadow_module.get_invalidation_region_count() == 0)
    {
        return;
    }

    struct pass_data
    {
        rdg_buffer_srv vsm_buffer;
        rdg_buffer_uav physical_page_table;
        rhi_buffer_srv* invalidation_regions_buffer;
        std::uint32_t invalidation_region_count;
    };

    graph.add_pass<pass_data>(
        "VSM Mark Cache Dirty Pages",
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            data.vsm_buffer = pass.add_buffer_srv(parameter.vsm_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.physical_page_table =
                pass.add_buffer_uav(parameter.physical_page_table, RHI_PIPELINE_STAGE_COMPUTE);
            data.invalidation_regions_buffer =
                shadow_module.get_invalidation_regions_buffer()->get_srv();
            data.invalidation_region_count = shadow_module.get_invalidation_region_count();
        },
        [](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline({
                .compute_shader = device.get_shader<vsm_mark_cache_dirty_pages_cs>(),
            });

            command.set_constant(
                vsm_mark_cache_dirty_pages_cs::constant_data{
                    .vsm_buffer = data.vsm_buffer.get_bindless(),
                    .physical_page_table = data.physical_page_table.get_bindless(),
                    .invalidation_regions_buffer = data.invalidation_regions_buffer->get_bindless(),
                    .invalidation_region_count = data.invalidation_region_count,
                });

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);

            command.dispatch_1d(VSM_PHYSICAL_PAGE_TABLE_PAGE_COUNT);
        });
}

void shadow_pass::build_dispatch_args(render_graph& graph, const parameter& parameter)
{
    struct pass_data
    {
        rdg_buffer_uav vsm_info;
        rdg_buffer_srv visible_vsm_list;
        rdg_buffer_uav visible_virtual_page_list;
        rdg_buffer_uav visible_virtual_page_indirect_args;
        rdg_buffer_uav visible_virtual_page_texels_indirect_args;
        rdg_buffer_srv virtual_page_table;
        rdg_buffer_ref virtual_page_indirect_args;
    };

    graph.add_pass<pass_data>(
        "VSM Build Dispatch Args",
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            data.vsm_info = pass.add_buffer_uav(m_vsm_info, RHI_PIPELINE_STAGE_COMPUTE);
            data.visible_vsm_list =
                pass.add_buffer_srv(m_visible_vsm_list, RHI_PIPELINE_STAGE_COMPUTE);
            data.visible_virtual_page_list =
                pass.add_buffer_uav(m_visible_virtual_page_list, RHI_PIPELINE_STAGE_COMPUTE);
            data.visible_virtual_page_indirect_args = pass.add_buffer_uav(
                m_visible_virtual_page_indirect_args,
                RHI_PIPELINE_STAGE_COMPUTE);
            data.visible_virtual_page_texels_indirect_args = pass.add_buffer_uav(
                m_visible_virtual_page_texels_indirect_args,
                RHI_PIPELINE_STAGE_COMPUTE);
            data.virtual_page_table =
                pass.add_buffer_srv(parameter.virtual_page_table, RHI_PIPELINE_STAGE_COMPUTE);

            data.virtual_page_indirect_args = pass.add_buffer(
                m_virtual_page_indirect_args,
                RHI_PIPELINE_STAGE_DRAW_INDIRECT,
                RHI_ACCESS_INDIRECT_COMMAND_READ);
        },
        [](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline({
                .compute_shader = device.get_shader<vsm_build_dispatch_args_cs>(),
            });
            command.set_constant(
                vsm_build_dispatch_args_cs::constant_data{
                    .vsm_info = data.vsm_info.get_bindless(),
                    .visible_vsm_list = data.visible_vsm_list.get_bindless(),
                    .visible_virtual_page_list = data.visible_virtual_page_list.get_bindless(),
                    .visible_virtual_page_indirect_args =
                        data.visible_virtual_page_indirect_args.get_bindless(),
                    .visible_virtual_page_texels_indirect_args =
                        data.visible_virtual_page_texels_indirect_args.get_bindless(),
                    .virtual_page_table = data.virtual_page_table.get_bindless(),
                });
            command.set_parameter(0, RDG_PARAMETER_BINDLESS);
            command.dispatch_indirect(data.virtual_page_indirect_args.get_rhi());
        });
}

void shadow_pass::update_lru(render_graph& graph, const parameter& parameter)
{
    rdg_scope scope(graph, "VSM Update LRU");

    rdg_buffer* lru_remap = graph.add_buffer(
        "VSM LRU Remap",
        sizeof(std::uint32_t) * VSM_PHYSICAL_PAGE_TABLE_PAGE_COUNT,
        RHI_BUFFER_STORAGE);

    // Mark invalid pages.
    struct mark_invalid_pages_pass_data
    {
        rdg_buffer_uav physical_page_table;
        rdg_buffer_srv lru_state;
        rdg_buffer_uav lru_buffer;
        std::uint32_t lru_prev_index;
        rdg_buffer_uav lru_remap;
    };

    graph.add_pass<mark_invalid_pages_pass_data>(
        "Mark Invalid Pages",
        RDG_PASS_COMPUTE,
        [&](mark_invalid_pages_pass_data& data, rdg_pass& pass)
        {
            data.physical_page_table =
                pass.add_buffer_uav(parameter.physical_page_table, RHI_PIPELINE_STAGE_COMPUTE);
            data.lru_state = pass.add_buffer_srv(parameter.lru_state, RHI_PIPELINE_STAGE_COMPUTE);
            data.lru_buffer = pass.add_buffer_uav(parameter.lru_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.lru_remap = pass.add_buffer_uav(lru_remap, RHI_PIPELINE_STAGE_COMPUTE);
            data.lru_prev_index = parameter.lru_prev_index;
        },
        [](const mark_invalid_pages_pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline({
                .compute_shader = device.get_shader<vsm_lru_mark_invalid_pages_cs>(),
            });

            command.set_constant(
                vsm_lru_mark_invalid_pages_cs::constant_data{
                    .physical_page_table = data.physical_page_table.get_bindless(),
                    .lru_state = data.lru_state.get_bindless(),
                    .lru_buffer = data.lru_buffer.get_bindless(),
                    .lru_prev_index = data.lru_prev_index,
                    .lru_remap = data.lru_remap.get_bindless(),
                });

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);

            command.dispatch_1d(VSM_PHYSICAL_PAGE_TABLE_PAGE_COUNT);
        });

    // Scan invalid pages.
    graph.add_pass<scan_pass>({
        .buffer = lru_remap,
        .size = VSM_PHYSICAL_PAGE_TABLE_PAGE_COUNT,
    });

    // Remove invalid pages.
    struct remove_invalid_pages_pass_data
    {
        rdg_buffer_uav lru_state;
        rdg_buffer_uav lru_buffer;
        std::uint32_t lru_curr_index;
        std::uint32_t lru_prev_index;
        rdg_buffer_srv lru_remap;
    };
    graph.add_pass<remove_invalid_pages_pass_data>(
        "Remove Invalid Pages",
        RDG_PASS_COMPUTE,
        [&](remove_invalid_pages_pass_data& data, rdg_pass& pass)
        {
            data.lru_state = pass.add_buffer_uav(parameter.lru_state, RHI_PIPELINE_STAGE_COMPUTE);
            data.lru_buffer = pass.add_buffer_uav(parameter.lru_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.lru_curr_index = parameter.lru_curr_index;
            data.lru_prev_index = parameter.lru_prev_index;
            data.lru_remap = pass.add_buffer_srv(lru_remap, RHI_PIPELINE_STAGE_COMPUTE);
        },
        [](const remove_invalid_pages_pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline({
                .compute_shader = device.get_shader<vsm_lru_remove_invalid_pages_cs>(),
            });

            command.set_constant(
                vsm_lru_remove_invalid_pages_cs::constant_data{
                    .lru_state = data.lru_state.get_bindless(),
                    .lru_buffer = data.lru_buffer.get_bindless(),
                    .lru_curr_index = data.lru_curr_index,
                    .lru_prev_index = data.lru_prev_index,
                    .lru_remap = data.lru_remap.get_bindless(),
                });

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);

            command.dispatch_1d(VSM_PHYSICAL_PAGE_TABLE_PAGE_COUNT);
        });

    // Append unused pages.
    struct append_unused_pages_pass_data
    {
        rdg_buffer_uav physical_page_table;
        rdg_buffer_uav lru_state;
        rdg_buffer_uav lru_buffer;
        std::uint32_t lru_curr_index;
    };

    graph.add_pass<append_unused_pages_pass_data>(
        "Append Unused Pages",
        RDG_PASS_COMPUTE,
        [&](append_unused_pages_pass_data& data, rdg_pass& pass)
        {
            data.physical_page_table =
                pass.add_buffer_uav(parameter.physical_page_table, RHI_PIPELINE_STAGE_COMPUTE);
            data.lru_state = pass.add_buffer_uav(parameter.lru_state, RHI_PIPELINE_STAGE_COMPUTE);
            data.lru_buffer = pass.add_buffer_uav(parameter.lru_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.lru_curr_index = parameter.lru_curr_index;
        },
        [](const append_unused_pages_pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline({
                .compute_shader = device.get_shader<vsm_lru_append_unused_pages_cs>(),
            });

            command.set_constant(
                vsm_lru_append_unused_pages_cs::constant_data{
                    .physical_page_table = data.physical_page_table.get_bindless(),
                    .lru_state = data.lru_state.get_bindless(),
                    .lru_buffer = data.lru_buffer.get_bindless(),
                    .lru_curr_index = data.lru_curr_index,
                });

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);

            command.dispatch_1d(VSM_PHYSICAL_PAGE_TABLE_PAGE_COUNT);
        });
}

void shadow_pass::allocate_pages(render_graph& graph, const parameter& parameter)
{
    struct pass_data
    {
        rdg_buffer_uav vsm_info;
        rdg_buffer_srv visible_virtual_page_list;
        rdg_buffer_srv vsm_buffer;
        rdg_buffer_uav virtual_page_table;
        rdg_buffer_uav physical_page_table;
        rdg_buffer_uav vsm_bounds_buffer;
        rdg_buffer_uav lru_state;
        rdg_buffer_srv lru_buffer;
        std::uint32_t lru_curr_index;
        rdg_buffer_uav render_physical_page_list;
        rdg_buffer_uav render_physical_page_texels_indirect_args;
        rdg_buffer_ref visible_virtual_page_indirect_args;

        std::uint32_t render_page_budget;
    };

    graph.add_pass<pass_data>(
        "VSM Allocate Pages",
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            data.vsm_info = pass.add_buffer_uav(m_vsm_info, RHI_PIPELINE_STAGE_COMPUTE);
            data.visible_virtual_page_list =
                pass.add_buffer_srv(m_visible_virtual_page_list, RHI_PIPELINE_STAGE_COMPUTE);
            data.vsm_buffer = pass.add_buffer_srv(parameter.vsm_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.virtual_page_table =
                pass.add_buffer_uav(parameter.virtual_page_table, RHI_PIPELINE_STAGE_COMPUTE);
            data.physical_page_table =
                pass.add_buffer_uav(parameter.physical_page_table, RHI_PIPELINE_STAGE_COMPUTE);
            data.vsm_bounds_buffer =
                pass.add_buffer_uav(m_vsm_bounds_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.lru_state = pass.add_buffer_uav(parameter.lru_state, RHI_PIPELINE_STAGE_COMPUTE);
            data.lru_buffer = pass.add_buffer_srv(parameter.lru_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.lru_curr_index = parameter.lru_curr_index;
            data.render_physical_page_list =
                pass.add_buffer_uav(m_render_physical_page_list, RHI_PIPELINE_STAGE_COMPUTE);
            data.render_physical_page_texels_indirect_args = pass.add_buffer_uav(
                m_render_physical_page_texels_indirect_args,
                RHI_PIPELINE_STAGE_COMPUTE);

            data.visible_virtual_page_indirect_args = pass.add_buffer(
                m_visible_virtual_page_indirect_args,
                RHI_PIPELINE_STAGE_DRAW_INDIRECT,
                RHI_ACCESS_INDIRECT_COMMAND_READ);

            data.render_page_budget = parameter.render_page_budget;
        },
        [](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline({
                .compute_shader = device.get_shader<vsm_allocate_pages_cs>(),
            });

            command.set_constant(
                vsm_allocate_pages_cs::constant_data{
                    .vsm_info = data.vsm_info.get_bindless(),
                    .visible_virtual_page_list = data.visible_virtual_page_list.get_bindless(),
                    .vsm_buffer = data.vsm_buffer.get_bindless(),
                    .virtual_page_table = data.virtual_page_table.get_bindless(),
                    .physical_page_table = data.physical_page_table.get_bindless(),
                    .vsm_bounds_buffer = data.vsm_bounds_buffer.get_bindless(),
                    .lru_state = data.lru_state.get_bindless(),
                    .lru_buffer = data.lru_buffer.get_bindless(),
                    .lru_curr_index = data.lru_curr_index,
                    .render_physical_page_list = data.render_physical_page_list.get_bindless(),
                    .render_physical_page_texels_indirect_args =
                        data.render_physical_page_texels_indirect_args.get_bindless(),
                    .render_page_budget = data.render_page_budget,
                });

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);

            command.dispatch_indirect(data.visible_virtual_page_indirect_args.get_rhi());
        });
}

void shadow_pass::mark_fallback_pages(render_graph& graph, const parameter& parameter)
{
    struct pass_data
    {
        rdg_buffer_uav vsm_info;
        rdg_buffer_srv visible_vsm_list;
        rdg_buffer_uav visible_virtual_page_list;
        rdg_buffer_uav visible_virtual_page_indirect_args;
        rdg_buffer_uav visible_virtual_page_texels_indirect_args;
        rdg_buffer_srv vsm_buffer;
        rdg_buffer_uav virtual_page_table;
        rdg_buffer_ref virtual_page_indirect_args;
    };

    graph.add_pass<pass_data>(
        "Mark Fallback Pages",
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            data.vsm_info = pass.add_buffer_uav(m_vsm_info, RHI_PIPELINE_STAGE_COMPUTE);
            data.visible_vsm_list =
                pass.add_buffer_srv(m_visible_vsm_list, RHI_PIPELINE_STAGE_COMPUTE);
            data.visible_virtual_page_indirect_args = pass.add_buffer_uav(
                m_visible_virtual_page_indirect_args,
                RHI_PIPELINE_STAGE_COMPUTE);
            data.visible_virtual_page_texels_indirect_args = pass.add_buffer_uav(
                m_visible_virtual_page_texels_indirect_args,
                RHI_PIPELINE_STAGE_COMPUTE);
            data.visible_virtual_page_list =
                pass.add_buffer_uav(m_visible_virtual_page_list, RHI_PIPELINE_STAGE_COMPUTE);
            data.vsm_buffer = pass.add_buffer_srv(parameter.vsm_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.virtual_page_table =
                pass.add_buffer_uav(parameter.virtual_page_table, RHI_PIPELINE_STAGE_COMPUTE);
            data.virtual_page_indirect_args = pass.add_buffer(
                m_virtual_page_indirect_args,
                RHI_PIPELINE_STAGE_DRAW_INDIRECT,
                RHI_ACCESS_INDIRECT_COMMAND_READ);
        },
        [](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline({
                .compute_shader = device.get_shader<vsm_mark_fallback_pages_cs>(),
            });

            command.set_constant(
                vsm_mark_fallback_pages_cs::constant_data{
                    .vsm_info = data.vsm_info.get_bindless(),
                    .visible_vsm_list = data.visible_vsm_list.get_bindless(),
                    .visible_virtual_page_list = data.visible_virtual_page_list.get_bindless(),
                    .visible_virtual_page_indirect_args =
                        data.visible_virtual_page_indirect_args.get_bindless(),
                    .visible_virtual_page_texels_indirect_args =
                        data.visible_virtual_page_texels_indirect_args.get_bindless(),
                    .vsm_buffer = data.vsm_buffer.get_bindless(),
                    .virtual_page_table = data.virtual_page_table.get_bindless(),
                });

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);

            command.dispatch_indirect(data.virtual_page_indirect_args.get_rhi());
        });
}

void shadow_pass::clear_physical_pages(render_graph& graph, const parameter& parameter)
{
    struct pass_data
    {
        rdg_buffer_srv visible_virtual_page_list;
        rdg_buffer_srv render_physical_page_list;
        rdg_buffer_srv virtual_page_table;
        rdg_texture_uav vsm_physical_shadow_map;

        rdg_buffer_ref dispatch_buffer;
    };

    graph.add_pass<pass_data>(
        "VSM Clear Physical Pages: Static",
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            data.render_physical_page_list =
                pass.add_buffer_srv(m_render_physical_page_list, RHI_PIPELINE_STAGE_COMPUTE);
            data.vsm_physical_shadow_map = pass.add_texture_uav(
                parameter.physical_shadow_map,
                RHI_PIPELINE_STAGE_COMPUTE,
                RHI_TEXTURE_DIMENSION_2D,
                0,
                0,
                VSM_STATIC_SHADOW_MAP_LAYER,
                1);

            data.dispatch_buffer = pass.add_buffer(
                m_render_physical_page_texels_indirect_args,
                RHI_PIPELINE_STAGE_DRAW_INDIRECT,
                RHI_ACCESS_INDIRECT_COMMAND_READ);
        },
        [](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline({
                .compute_shader = device.get_shader<vsm_clear_physical_pages_cs>(),
            });

            command.set_constant(
                vsm_clear_physical_pages_cs::constant_data{
                    .render_physical_page_list = data.render_physical_page_list.get_bindless(),
                    .vsm_physical_shadow_map = data.vsm_physical_shadow_map.get_bindless(),
                });

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);

            command.dispatch_indirect(data.dispatch_buffer.get_rhi());
        });

    graph.add_pass<pass_data>(
        "VSM Clear Physical Pages: Dynamic",
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            data.visible_virtual_page_list =
                pass.add_buffer_srv(m_visible_virtual_page_list, RHI_PIPELINE_STAGE_COMPUTE);
            data.virtual_page_table =
                pass.add_buffer_srv(parameter.virtual_page_table, RHI_PIPELINE_STAGE_COMPUTE);
            data.vsm_physical_shadow_map = pass.add_texture_uav(
                parameter.physical_shadow_map,
                RHI_PIPELINE_STAGE_COMPUTE,
                RHI_TEXTURE_DIMENSION_2D,
                0,
                0,
                VSM_FINAL_SHADOW_MAP_LAYER,
                1);

            data.dispatch_buffer = pass.add_buffer(
                m_visible_virtual_page_texels_indirect_args,
                RHI_PIPELINE_STAGE_DRAW_INDIRECT,
                RHI_ACCESS_INDIRECT_COMMAND_READ);
        },
        [](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            std::vector<std::wstring> defines = {L"-DCLEAR_DYNAMIC"};

            command.set_pipeline({
                .compute_shader = device.get_shader<vsm_clear_physical_pages_cs>(defines),
            });

            command.set_constant(
                vsm_clear_physical_pages_cs::constant_data{
                    .visible_virtual_page_list = data.visible_virtual_page_list.get_bindless(),
                    .virtual_page_table = data.virtual_page_table.get_bindless(),
                    .vsm_physical_shadow_map = data.vsm_physical_shadow_map.get_bindless(),
                });

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);

            command.dispatch_indirect(data.dispatch_buffer.get_rhi());
        });
}

void shadow_pass::instance_cull(render_graph& graph, const parameter& parameter)
{
    struct pass_data
    {
        rdg_buffer_uav vsm_info;
        rdg_buffer_srv vsm_buffer;
        rdg_buffer_srv vsm_bounds_buffer;

        rdg_buffer_srv virtual_page_table;
        rdg_buffer_srv physical_page_table;

        rdg_buffer_srv visible_vsm_list;

        rdg_texture_srv hzb;

        rdg_buffer_uav section_batch_ranges;

        rdg_buffer_uav visible_meshes;
        rdg_buffer_uav visible_mesh_indirect_args;

        rdg_buffer_uav cluster_queue;
        rdg_buffer_uav cluster_queue_state;

        std::uint32_t instance_count;
    };

    graph.add_pass<pass_data>(
        "VSM Instance Cull",
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            data.vsm_info = pass.add_buffer_uav(m_vsm_info, RHI_PIPELINE_STAGE_COMPUTE);
            data.vsm_buffer = pass.add_buffer_srv(parameter.vsm_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.vsm_bounds_buffer =
                pass.add_buffer_srv(m_vsm_bounds_buffer, RHI_PIPELINE_STAGE_COMPUTE);

            data.virtual_page_table =
                pass.add_buffer_srv(parameter.virtual_page_table, RHI_PIPELINE_STAGE_COMPUTE);

            if (parameter.hzb != nullptr)
            {
                data.physical_page_table =
                    pass.add_buffer_srv(parameter.physical_page_table, RHI_PIPELINE_STAGE_COMPUTE);
                data.hzb = pass.add_texture_srv(parameter.hzb, RHI_PIPELINE_STAGE_COMPUTE);
            }

            data.visible_vsm_list =
                pass.add_buffer_srv(m_visible_vsm_list, RHI_PIPELINE_STAGE_COMPUTE);

            if (m_has_meshes)
            {
                data.section_batch_ranges =
                    pass.add_buffer_uav(m_section_batch_ranges, RHI_PIPELINE_STAGE_COMPUTE);
                data.visible_meshes =
                    pass.add_buffer_uav(m_visible_meshes, RHI_PIPELINE_STAGE_COMPUTE);
                data.visible_mesh_indirect_args =
                    pass.add_buffer_uav(m_visible_mesh_indirect_args, RHI_PIPELINE_STAGE_COMPUTE);
            }
            else
            {
                data.section_batch_ranges.reset();
                data.visible_meshes.reset();
                data.visible_mesh_indirect_args.reset();
            }

            if (m_has_clusters)
            {
                data.cluster_queue =
                    pass.add_buffer_uav(m_cluster_queue, RHI_PIPELINE_STAGE_COMPUTE);
                data.cluster_queue_state =
                    pass.add_buffer_uav(m_cluster_queue_state, RHI_PIPELINE_STAGE_COMPUTE);
            }
            else
            {
                data.cluster_queue.reset();
                data.cluster_queue_state.reset();
            }

            data.instance_count =
                graph.get_context().get_module<render_scene_mesh>().get_instance_count();
        },
        [hzb_sampler = m_hzb_sampler](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            bool use_occlusion = data.hzb;

            std::vector<std::wstring> defines;
            if (use_occlusion)
            {
                defines.emplace_back(L"-DUSE_OCCLUSION");
            }

            command.set_pipeline({
                .compute_shader = device.get_shader<vsm_instance_cull_cs>(defines),
            });

            vsm_instance_cull_cs::constant_data constant = {
                .vsm_info = data.vsm_info.get_bindless(),
                .vsm_buffer = data.vsm_buffer.get_bindless(),
                .vsm_bounds_buffer = data.vsm_bounds_buffer.get_bindless(),
                .virtual_page_table = data.virtual_page_table.get_bindless(),
                .visible_vsm_list = data.visible_vsm_list.get_bindless(),
            };

            if (use_occlusion)
            {
                constant.physical_page_table = data.physical_page_table.get_bindless();
                constant.hzb = data.hzb.get_bindless();
                constant.hzb_sampler = hzb_sampler->get_bindless();
            }

            if (data.visible_meshes)
            {
                constant.section_batch_ranges = data.section_batch_ranges.get_bindless();
                constant.visible_meshes = data.visible_meshes.get_bindless();
                constant.visible_mesh_indirect_args =
                    data.visible_mesh_indirect_args.get_bindless();
            }

            if (data.cluster_queue)
            {
                constant.cluster_queue = data.cluster_queue.get_bindless();
                constant.cluster_queue_state = data.cluster_queue_state.get_bindless();
            }

            command.set_constant(constant);

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);
            command.set_parameter(1, RDG_PARAMETER_SCENE);

            command.dispatch_1d(data.instance_count);
        });
}

void shadow_pass::prepare_cluster_cull(
    render_graph& graph,
    rdg_buffer* dispatch_buffer,
    bool cull_cluster)
{
    struct pass_data
    {
        rdg_buffer_uav cluster_queue_state;
        rdg_buffer_uav dispatch_buffer;
    };

    graph.add_pass<pass_data>(
        "Prepare Cluster Cull",
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            data.cluster_queue_state =
                pass.add_buffer_uav(m_cluster_queue_state, RHI_PIPELINE_STAGE_COMPUTE);
            data.dispatch_buffer = pass.add_buffer_uav(dispatch_buffer, RHI_PIPELINE_STAGE_COMPUTE);
        },
        [cull_cluster](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            std::vector<std::wstring> defines = {
                cull_cluster ? L"-DCULL_CLUSTER" : L"-DCULL_CLUSTER_NODE",
            };

            command.set_pipeline({
                .compute_shader = device.get_shader<vsm_prepare_cluster_cull_cs>(defines),
            });

            command.set_constant(
                vsm_prepare_cluster_cull_cs::constant_data{
                    .cluster_queue_state = data.cluster_queue_state.get_bindless(),
                    .dispatch_buffer = data.dispatch_buffer.get_bindless(),
                });
            command.set_parameter(0, RDG_PARAMETER_BINDLESS);

            command.dispatch_1d(1, 1);
        });
}

void shadow_pass::cluster_cull(render_graph& graph, const parameter& parameter)
{
    rdg_scope scope(graph, "VSM Cluster Cull");

    rdg_buffer* dispatch_buffer = graph.add_buffer(
        "Dispatch Buffer",
        3 * sizeof(std::uint32_t),
        RHI_BUFFER_STORAGE | RHI_BUFFER_INDIRECT);

    struct pass_data
    {
        rdg_buffer_uav vsm_info;
        rdg_buffer_srv vsm_buffer;
        rdg_buffer_srv vsm_bounds_buffer;
        rdg_buffer_srv virtual_page_table;
        rdg_buffer_srv physical_page_table;

        rdg_texture_srv hzb;

        rdg_buffer_uav cluster_queue;
        rdg_buffer_uav cluster_queue_state;

        rdg_buffer_uav cluster_batch_ranges;

        rdg_buffer_uav visible_clusters;
        rdg_buffer_uav visible_cluster_indirect_args;

        rdg_buffer_ref dispatch_buffer;
    };

    std::uint32_t cluster_node_depth =
        render_device::instance().get_geometry_manager()->get_cluster_node_depth();
    for (std::uint32_t i = 0; i < cluster_node_depth; ++i)
    {
        bool cull_cluster = i == cluster_node_depth - 1;

        prepare_cluster_cull(graph, dispatch_buffer, cull_cluster);

        graph.add_pass<pass_data>(
            cull_cluster ? "Cull Cluster" : "Cull Cluster Node: " + std::to_string(i),
            RDG_PASS_COMPUTE,
            [&](pass_data& data, rdg_pass& pass)
            {
                data.vsm_buffer =
                    pass.add_buffer_srv(parameter.vsm_buffer, RHI_PIPELINE_STAGE_COMPUTE);
                data.vsm_bounds_buffer =
                    pass.add_buffer_srv(m_vsm_bounds_buffer, RHI_PIPELINE_STAGE_COMPUTE);
                data.virtual_page_table =
                    pass.add_buffer_srv(parameter.virtual_page_table, RHI_PIPELINE_STAGE_COMPUTE);

                data.cluster_queue =
                    pass.add_buffer_uav(m_cluster_queue, RHI_PIPELINE_STAGE_COMPUTE);
                data.cluster_queue_state =
                    pass.add_buffer_uav(m_cluster_queue_state, RHI_PIPELINE_STAGE_COMPUTE);
                data.dispatch_buffer = pass.add_buffer(
                    dispatch_buffer,
                    RHI_PIPELINE_STAGE_DRAW_INDIRECT,
                    RHI_ACCESS_INDIRECT_COMMAND_READ);

                if (cull_cluster)
                {
                    data.vsm_info = pass.add_buffer_uav(m_vsm_info, RHI_PIPELINE_STAGE_COMPUTE);
                    data.cluster_batch_ranges =
                        pass.add_buffer_uav(m_cluster_batch_ranges, RHI_PIPELINE_STAGE_COMPUTE);
                    data.visible_clusters =
                        pass.add_buffer_uav(m_visible_clusters, RHI_PIPELINE_STAGE_COMPUTE);
                    data.visible_cluster_indirect_args = pass.add_buffer_uav(
                        m_visible_cluster_indirect_args,
                        RHI_PIPELINE_STAGE_COMPUTE);
                }

                if (parameter.hzb != nullptr)
                {
                    data.physical_page_table = pass.add_buffer_srv(
                        parameter.physical_page_table,
                        RHI_PIPELINE_STAGE_COMPUTE);
                    data.hzb = pass.add_texture_srv(parameter.hzb, RHI_PIPELINE_STAGE_COMPUTE);
                }
            },
            [cull_cluster, hzb_sampler = m_hzb_sampler](const pass_data& data, rdg_command& command)
            {
                auto& device = render_device::instance();

                std::vector<std::wstring> defines = {
                    cull_cluster ? L"-DCULL_CLUSTER" : L"-DCULL_CLUSTER_NODE",
                };

                bool use_occlusion = data.hzb;
                if (use_occlusion)
                {
                    defines.emplace_back(L"-DUSE_OCCLUSION");
                }

                command.set_pipeline({
                    .compute_shader = device.get_shader<vsm_cluster_cull_cs>(defines),
                });

                vsm_cluster_cull_cs::constant_data constant = {
                    .vsm_buffer = data.vsm_buffer.get_bindless(),
                    .vsm_bounds_buffer = data.vsm_bounds_buffer.get_bindless(),
                    .virtual_page_table = data.virtual_page_table.get_bindless(),
                    .threshold = 1.0f,
                    .cluster_queue = data.cluster_queue.get_bindless(),
                    .cluster_queue_state = data.cluster_queue_state.get_bindless(),
                    .max_cluster_nodes = graphics_config::get_max_cluster_nodes(),
                    .max_draw_instances = graphics_config::get_max_draw_instances(),
                };

                if (cull_cluster)
                {
                    constant.vsm_info = data.vsm_info.get_bindless();
                    constant.cluster_batch_ranges = data.cluster_batch_ranges.get_bindless();
                    constant.visible_clusters = data.visible_clusters.get_bindless();
                    constant.visible_cluster_indirect_args =
                        data.visible_cluster_indirect_args.get_bindless();
                }
                else
                {
                    rhi_buffer_srv* cluster_node_buffer_srv =
                        device.get_geometry_manager()->get_cluster_node_buffer()->get_srv();
                    constant.cluster_node_buffer = cluster_node_buffer_srv->get_bindless();
                }

                if (use_occlusion)
                {
                    constant.physical_page_table = data.physical_page_table.get_bindless();
                    constant.hzb = data.hzb.get_bindless();
                    constant.hzb_sampler = hzb_sampler->get_bindless();
                }

                command.set_constant(constant);
                command.set_parameter(0, RDG_PARAMETER_BINDLESS);
                command.set_parameter(1, RDG_PARAMETER_SCENE);

                command.dispatch_indirect(data.dispatch_buffer.get_rhi(), 0);
            });
    }
}

void shadow_pass::build_draw_commands(render_graph& graph, bool is_cluster)
{
    struct pass_data
    {
        rdg_buffer_uav vsm_info;

        rhi_buffer_srv* batches;
        rdg_buffer_uav batch_ranges;
        std::uint32_t batch_count;

        rhi_buffer_srv* geometry_batch_offsets;

        rdg_buffer_uav draw_commands;
        rdg_buffer_uav draw_counts;
    };

    graph.add_pass<pass_data>(
        is_cluster ? "Build Cluster Draw Commands" : "Build Mesh Draw Commands",
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            const auto& mesh_module = graph.get_context().get_module<render_scene_mesh>();
            const auto& shadow_batcher = mesh_module.get_shadow_batcher();

            data.vsm_info = pass.add_buffer_uav(m_vsm_info, RHI_PIPELINE_STAGE_COMPUTE);
            data.draw_counts = pass.add_buffer_uav(m_draw_counts, RHI_PIPELINE_STAGE_COMPUTE);

            data.geometry_batch_offsets =
                shadow_batcher.get_geometry_batch_offset_buffer()->get_srv();

            if (is_cluster)
            {
                data.batches = shadow_batcher.get_cluster_batch_buffer()->get_srv();
                data.batch_ranges =
                    pass.add_buffer_uav(m_cluster_batch_ranges, RHI_PIPELINE_STAGE_COMPUTE);
                data.batch_count = shadow_batcher.get_cluster_batch_capacity();
                data.draw_commands =
                    pass.add_buffer_uav(m_cluster_draw_commands, RHI_PIPELINE_STAGE_COMPUTE);
            }
            else
            {
                data.batches = shadow_batcher.get_section_batch_buffer()->get_srv();
                data.batch_ranges =
                    pass.add_buffer_uav(m_section_batch_ranges, RHI_PIPELINE_STAGE_COMPUTE);
                data.batch_count = shadow_batcher.get_section_batch_capacity();
                data.draw_commands =
                    pass.add_buffer_uav(m_mesh_draw_commands, RHI_PIPELINE_STAGE_COMPUTE);
            }
        },
        [is_cluster](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            std::vector<std::wstring> defines;
            if (is_cluster)
            {
                defines.emplace_back(L"-DBUILD_CLUSTER_DRAW_COMMANDS");
            }

            command.set_pipeline({
                .compute_shader = device.get_shader<vsm_build_draw_commands_cs>(defines),
            });

            command.set_constant(
                vsm_build_draw_commands_cs::constant_data{
                    .vsm_info = data.vsm_info.get_bindless(),
                    .batches = data.batches->get_bindless(),
                    .batch_ranges = data.batch_ranges.get_bindless(),
                    .batch_count = data.batch_count,
                    .geometry_batch_offsets = data.geometry_batch_offsets->get_bindless(),
                    .draw_commands = data.draw_commands.get_bindless(),
                    .draw_counts = data.draw_counts.get_bindless(),
                });

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);
            command.set_parameter(1, RDG_PARAMETER_SCENE);

            command.dispatch_1d(data.batch_count);
        });
}

void shadow_pass::build_draw_infos(render_graph& graph, bool is_cluster)
{
    struct pass_data
    {
        rdg_buffer_srv vsm_info;
        rdg_buffer_srv batch_ranges;
        rdg_buffer_srv visible_items;
        rdg_buffer_uav draw_infos;

        rdg_buffer_ref visible_item_indirect_args;
    };

    graph.add_pass<pass_data>(
        is_cluster ? "Build Cluster Draw Infos" : "Build Mesh Draw Infos",
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            data.vsm_info = pass.add_buffer_srv(m_vsm_info, RHI_PIPELINE_STAGE_COMPUTE);

            if (is_cluster)
            {
                data.batch_ranges =
                    pass.add_buffer_srv(m_cluster_batch_ranges, RHI_PIPELINE_STAGE_COMPUTE);
                data.visible_items =
                    pass.add_buffer_srv(m_visible_clusters, RHI_PIPELINE_STAGE_COMPUTE);
                data.draw_infos =
                    pass.add_buffer_uav(m_cluster_draw_infos, RHI_PIPELINE_STAGE_COMPUTE);
                data.visible_item_indirect_args = pass.add_buffer(
                    m_visible_cluster_indirect_args,
                    RHI_PIPELINE_STAGE_DRAW_INDIRECT,
                    RHI_ACCESS_INDIRECT_COMMAND_READ);
            }
            else
            {
                data.batch_ranges =
                    pass.add_buffer_srv(m_section_batch_ranges, RHI_PIPELINE_STAGE_COMPUTE);
                data.visible_items =
                    pass.add_buffer_srv(m_visible_meshes, RHI_PIPELINE_STAGE_COMPUTE);
                data.draw_infos =
                    pass.add_buffer_uav(m_mesh_draw_infos, RHI_PIPELINE_STAGE_COMPUTE);
                data.visible_item_indirect_args = pass.add_buffer(
                    m_visible_mesh_indirect_args,
                    RHI_PIPELINE_STAGE_DRAW_INDIRECT,
                    RHI_ACCESS_INDIRECT_COMMAND_READ);
            }
        },
        [is_cluster](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            std::vector<std::wstring> defines;
            if (is_cluster)
            {
                defines.emplace_back(L"-DBUILD_CLUSTER_DRAW_INFOS");
            }

            command.set_pipeline({
                .compute_shader = device.get_shader<vsm_build_draw_infos_cs>(defines),
            });

            command.set_constant(
                vsm_build_draw_infos_cs::constant_data{
                    .vsm_info = data.vsm_info.get_bindless(),
                    .batch_ranges = data.batch_ranges.get_bindless(),
                    .visible_items = data.visible_items.get_bindless(),
                    .draw_infos = data.draw_infos.get_bindless(),
                });

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);
            command.set_parameter(1, RDG_PARAMETER_SCENE);

            command.dispatch_indirect(data.visible_item_indirect_args.get_rhi());
        });
}

void shadow_pass::render_shadow(render_graph& graph, const parameter& parameter)
{
    struct pass_data
    {
        rdg_buffer_ref mesh_draw_commands;
        rdg_buffer_srv mesh_draw_infos;

        rdg_buffer_ref cluster_draw_commands;
        rdg_buffer_srv cluster_draw_infos;

        rdg_buffer_ref draw_counts;

        rdg_buffer_srv vsm_bounds;

        float slope_depth_bias_scale;
        float max_slope_depth_bias;

        rhi_parameter* shadow_render_parameter;
    };

    const auto& shadow_batcher =
        graph.get_context().get_module<render_scene_mesh>().get_shadow_batcher();

    graph.add_pass<pass_data>(
        "VSM Render Shadow",
        RDG_PASS_RASTER,
        [&](pass_data& data, rdg_pass& pass)
        {
            pass.set_render_area({
                .width = VSM_VIRTUAL_RESOLUTION,
                .height = VSM_VIRTUAL_RESOLUTION,
            });

            pass.add_buffer_srv(parameter.vsm_buffer, RHI_PIPELINE_STAGE_VERTEX);
            pass.add_buffer_srv(parameter.virtual_page_table, RHI_PIPELINE_STAGE_FRAGMENT);
            pass.add_texture_uav(
                parameter.physical_shadow_map,
                RHI_PIPELINE_STAGE_FRAGMENT,
                RHI_TEXTURE_DIMENSION_2D_ARRAY);

            if (m_mesh_draw_commands)
            {
                data.mesh_draw_commands = pass.add_buffer(
                    m_mesh_draw_commands,
                    RHI_PIPELINE_STAGE_DRAW_INDIRECT,
                    RHI_ACCESS_INDIRECT_COMMAND_READ);
                data.mesh_draw_infos =
                    pass.add_buffer_srv(m_mesh_draw_infos, RHI_PIPELINE_STAGE_VERTEX);
            }
            else
            {
                data.mesh_draw_commands.reset();
                data.mesh_draw_infos.reset();
            }

            if (m_cluster_draw_commands)
            {
                data.cluster_draw_commands = pass.add_buffer(
                    m_cluster_draw_commands,
                    RHI_PIPELINE_STAGE_DRAW_INDIRECT,
                    RHI_ACCESS_INDIRECT_COMMAND_READ);
                data.cluster_draw_infos =
                    pass.add_buffer_srv(m_cluster_draw_infos, RHI_PIPELINE_STAGE_VERTEX);
            }
            else
            {
                data.cluster_draw_commands.reset();
                data.cluster_draw_infos.reset();
            }

            data.draw_counts = pass.add_buffer(
                m_draw_counts,
                RHI_PIPELINE_STAGE_DRAW_INDIRECT,
                RHI_ACCESS_INDIRECT_COMMAND_READ);

            data.vsm_bounds = pass.add_buffer_srv(m_vsm_bounds_buffer, RHI_PIPELINE_STAGE_VERTEX);

            data.slope_depth_bias_scale = parameter.slope_depth_bias_scale;
            data.max_slope_depth_bias = parameter.max_slope_depth_bias;

            data.shadow_render_parameter =
                graph.get_context().get_module<render_scene_shadow>().get_shadow_render_parameter();
        },
        [&shadow_batcher](const pass_data& data, rdg_command& command)
        {
            for (const auto& pipeline_batch : shadow_batcher.get_pipeline_batches())
            {
                if (pipeline_batch.is_empty())
                {
                    continue;
                }

                command.set_pipeline(get_shadow_pipeline(
                    pipeline_batch.key.cull_mode,
                    pipeline_batch.key.domain == GEOMETRY_BATCH_DOMAIN_CLUSTER,
                    pipeline_batch.key.opacity_cutoff));

                command.set_parameter(0, RDG_PARAMETER_BINDLESS);
                command.set_parameter(1, RDG_PARAMETER_SCENE);
                command.set_parameter(2, data.shadow_render_parameter);

                command.set_viewport({
                    .width = VSM_VIRTUAL_RESOLUTION,
                    .height = VSM_VIRTUAL_RESOLUTION,
                    .min_depth = 0.0f,
                    .max_depth = 1.0f,
                });

                rhi_scissor_rect scissor = {
                    .max_x = VSM_VIRTUAL_RESOLUTION,
                    .max_y = VSM_VIRTUAL_RESOLUTION,
                };
                command.set_scissor({&scissor, 1});

                rdg_buffer_ref draw_commands;
                rdg_buffer_srv draw_infos;

                if (pipeline_batch.key.domain == GEOMETRY_BATCH_DOMAIN_MESH)
                {
                    draw_commands = data.mesh_draw_commands;
                    draw_infos = data.mesh_draw_infos;
                }
                else
                {
                    draw_commands = data.cluster_draw_commands;
                    draw_infos = data.cluster_draw_infos;
                }

                command.set_constant(
                    vsm_shadow_vs::constant_data{
                        .draw_infos = draw_infos.get_bindless(),
                        .vsm_bounds = data.vsm_bounds.get_bindless(),
                        .slope_depth_bias_scale = data.slope_depth_bias_scale,
                        .max_slope_depth_bias = data.max_slope_depth_bias,
                    });

                for (render_id geometry_batch_id : pipeline_batch.geometry_batches)
                {
                    const auto& geometry_batch =
                        shadow_batcher.get_geometry_batches()[geometry_batch_id];

                    std::uint32_t offset =
                        shadow_batcher.get_geometry_batch_offset(geometry_batch_id);

                    if (pipeline_batch.key.domain == GEOMETRY_BATCH_DOMAIN_MESH)
                    {
                        command.set_index_buffer(
                            geometry_batch.key.index_buffer,
                            sizeof(std::uint32_t));

                        command.draw_indexed_indirect(
                            draw_commands.get_rhi(),
                            offset * sizeof(shader::draw_indexed_command),
                            data.draw_counts.get_rhi(),
                            geometry_batch_id * sizeof(std::uint32_t),
                            static_cast<std::uint32_t>(geometry_batch.mesh.sections.size()));
                    }
                    else
                    {
                        command.draw_indirect(
                            draw_commands.get_rhi(),
                            offset * sizeof(shader::draw_command),
                            data.draw_counts.get_rhi(),
                            geometry_batch_id * sizeof(std::uint32_t),
                            1);
                    }
                }
            }
        });
}

void shadow_pass::merge_physical_pages(render_graph& graph, const parameter& parameter)
{
    struct pass_data
    {
        rdg_buffer_srv visible_virtual_page_list;
        rdg_buffer_srv virtual_page_table;
        rdg_texture_uav vsm_physical_shadow_map;

        rdg_buffer_ref visible_virtual_page_texels_indirect_args;
    };

    graph.add_pass<pass_data>(
        "VSM Merge Physical Pages",
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            data.visible_virtual_page_list =
                pass.add_buffer_srv(m_visible_virtual_page_list, RHI_PIPELINE_STAGE_COMPUTE);
            data.virtual_page_table =
                pass.add_buffer_srv(parameter.virtual_page_table, RHI_PIPELINE_STAGE_COMPUTE);
            data.vsm_physical_shadow_map = pass.add_texture_uav(
                parameter.physical_shadow_map,
                RHI_PIPELINE_STAGE_COMPUTE,
                RHI_TEXTURE_DIMENSION_2D_ARRAY);

            data.visible_virtual_page_texels_indirect_args = pass.add_buffer(
                m_visible_virtual_page_texels_indirect_args,
                RHI_PIPELINE_STAGE_DRAW_INDIRECT,
                RHI_ACCESS_INDIRECT_COMMAND_READ);
        },
        [](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline({
                .compute_shader = device.get_shader<vsm_merge_physical_pages_cs>(),
            });

            command.set_constant(
                vsm_merge_physical_pages_cs::constant_data{
                    .visible_virtual_page_list = data.visible_virtual_page_list.get_bindless(),
                    .virtual_page_table = data.virtual_page_table.get_bindless(),
                    .vsm_physical_shadow_map = data.vsm_physical_shadow_map.get_bindless(),
                });

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);

            command.dispatch_indirect(data.visible_virtual_page_texels_indirect_args.get_rhi());
        });
}

void shadow_pass::build_hzb(render_graph& graph, const parameter& parameter)
{
    if (parameter.hzb == nullptr)
    {
        return;
    }

    rdg_scope scope(graph, "VSM Build HZB");

    struct pass_data
    {
        rdg_buffer_uav physical_page_table;
        rdg_texture_srv prev_buffer;
        rdg_texture_uav next_buffer;
    };

    for (std::uint32_t level = 0; level < parameter.hzb->get_level_count(); ++level)
    {
        graph.add_pass<pass_data>(
            std::format("Level {}", level),
            RDG_PASS_COMPUTE,
            [&](pass_data& data, rdg_pass& pass)
            {
                data.physical_page_table =
                    pass.add_buffer_uav(parameter.physical_page_table, RHI_PIPELINE_STAGE_COMPUTE);

                if (level == 0)
                {
                    data.prev_buffer = pass.add_texture_srv(
                        parameter.physical_shadow_map,
                        RHI_PIPELINE_STAGE_COMPUTE);
                }
                else
                {
                    data.prev_buffer = pass.add_texture_srv(
                        parameter.hzb,
                        RHI_PIPELINE_STAGE_COMPUTE,
                        RHI_TEXTURE_DIMENSION_2D,
                        level - 1,
                        1);
                }

                data.next_buffer = pass.add_texture_uav(
                    parameter.hzb,
                    RHI_PIPELINE_STAGE_COMPUTE,
                    RHI_TEXTURE_DIMENSION_2D,
                    level,
                    1);
            },
            [hzb_sampler = m_hzb_sampler](const pass_data& data, rdg_command& command)
            {
                auto& device = render_device::instance();

                std::uint32_t next_size =
                    data.next_buffer.get_extent().width / VSM_PHYSICAL_PAGE_TABLE_SIZE_X;

                command.set_pipeline({
                    .compute_shader = device.get_shader<vsm_build_hzb_cs>(),
                });

                command.set_constant(
                    vsm_build_hzb_cs::constant_data{
                        .physical_page_table = data.physical_page_table.get_bindless(),
                        .prev_buffer = data.prev_buffer.get_bindless(),
                        .next_buffer = data.next_buffer.get_bindless(),
                        .hzb_sampler = hzb_sampler->get_bindless(),
                        .next_size = next_size,
                    });

                command.set_parameter(0, RDG_PARAMETER_BINDLESS);

                command
                    .dispatch_3d(next_size, next_size, VSM_PHYSICAL_PAGE_TABLE_PAGE_COUNT, 8, 8, 1);
            });
    }
}

void shadow_pass::add_debug_pass(render_graph& graph, const parameter& parameter)
{
    if (parameter.debug_info != nullptr)
    {
        struct pass_data
        {
            rdg_buffer_uav debug_info;
            rdg_buffer_srv vsm_info;
            rdg_buffer_srv vsm_buffer;
            rdg_buffer_srv virtual_page_table;
            rdg_buffer_srv vsm_clipmap_buffer;
            rdg_buffer_srv draw_counts;
            std::uint32_t light_id;
        };

        graph.add_pass<pass_data>(
            "VSM Debug Info",
            RDG_PASS_COMPUTE,
            [&](pass_data& data, rdg_pass& pass)
            {
                data.debug_info =
                    pass.add_buffer_uav(parameter.debug_info, RHI_PIPELINE_STAGE_COMPUTE);
                data.vsm_info = pass.add_buffer_srv(m_vsm_info, RHI_PIPELINE_STAGE_COMPUTE);
                data.vsm_buffer =
                    pass.add_buffer_srv(parameter.vsm_buffer, RHI_PIPELINE_STAGE_COMPUTE);
                data.virtual_page_table =
                    pass.add_buffer_srv(parameter.virtual_page_table, RHI_PIPELINE_STAGE_COMPUTE);
                data.vsm_clipmap_buffer =
                    pass.add_buffer_srv(parameter.vsm_clipmap_buffer, RHI_PIPELINE_STAGE_COMPUTE);

                data.light_id = parameter.debug_light_id;
            },
            [](const pass_data& data, rdg_command& command)
            {
                auto& device = render_device::instance();

                command.set_pipeline({
                    .compute_shader = device.get_shader<vsm_debug_info_cs>(),
                });

                command.set_constant(
                    vsm_debug_page_cs::constant_data{
                        .debug_info = data.debug_info.get_bindless(),
                        .debug_info_index = device.get_frame_resource_index(),
                        .vsm_info = data.vsm_info.get_bindless(),
                        .vsm_buffer = data.vsm_buffer.get_bindless(),
                        .virtual_page_table = data.virtual_page_table.get_bindless(),
                        .vsm_clipmap_buffer = data.vsm_clipmap_buffer.get_bindless(),
                        .light_id = data.light_id,
                    });

                command.set_parameter(0, RDG_PARAMETER_BINDLESS);
                command.set_parameter(1, RDG_PARAMETER_SCENE);
                command.set_parameter(2, RDG_PARAMETER_CAMERA);

                command.dispatch_2d(VSM_VIRTUAL_PAGE_TABLE_SIZE, VSM_VIRTUAL_PAGE_TABLE_SIZE);
            });
    }

    if (parameter.debug_mode == DEBUG_MODE_PAGE)
    {
        struct pass_data
        {
            rdg_texture_uav debug_output;
            rdg_texture_srv depth_buffer;
            rdg_buffer_srv vsm_buffer;
            std::uint32_t light_id;
        };

        graph.add_pass<pass_data>(
            "VSM Debug Page",
            RDG_PASS_COMPUTE,
            [&](pass_data& data, rdg_pass& pass)
            {
                data.debug_output =
                    pass.add_texture_uav(parameter.debug_output, RHI_PIPELINE_STAGE_COMPUTE);
                data.depth_buffer =
                    pass.add_texture_srv(parameter.depth_buffer, RHI_PIPELINE_STAGE_COMPUTE);
                data.vsm_buffer =
                    pass.add_buffer_srv(parameter.vsm_buffer, RHI_PIPELINE_STAGE_COMPUTE);
                data.light_id = parameter.debug_light_id;
            },
            [](const pass_data& data, rdg_command& command)
            {
                auto& device = render_device::instance();

                command.set_pipeline({
                    .compute_shader = device.get_shader<vsm_debug_page_cs>(),
                });

                command.set_constant(
                    vsm_debug_page_cs::constant_data{
                        .debug_output = data.debug_output.get_bindless(),
                        .depth_buffer = data.depth_buffer.get_bindless(),
                        .vsm_buffer = data.vsm_buffer.get_bindless(),
                        .light_id = data.light_id,
                    });

                command.set_parameter(0, RDG_PARAMETER_BINDLESS);
                command.set_parameter(1, RDG_PARAMETER_SCENE);
                command.set_parameter(2, RDG_PARAMETER_CAMERA);

                rhi_extent extent = data.debug_output.get_extent();
                command.dispatch_2d(extent.width, extent.height);
            });
    }
    else if (parameter.debug_mode == DEBUG_MODE_PAGE_CACHE)
    {
        struct pass_data
        {
            rdg_texture_uav debug_output;
            rdg_texture_srv depth_buffer;
            rdg_buffer_srv vsm_buffer;
            rdg_buffer_srv virtual_page_table;
            std::uint32_t light_id;
        };

        graph.add_pass<pass_data>(
            "VSM Debug Page Cache",
            RDG_PASS_COMPUTE,
            [&](pass_data& data, rdg_pass& pass)
            {
                data.debug_output =
                    pass.add_texture_uav(parameter.debug_output, RHI_PIPELINE_STAGE_COMPUTE);
                data.depth_buffer =
                    pass.add_texture_srv(parameter.depth_buffer, RHI_PIPELINE_STAGE_COMPUTE);
                data.vsm_buffer =
                    pass.add_buffer_srv(parameter.vsm_buffer, RHI_PIPELINE_STAGE_COMPUTE);
                data.virtual_page_table =
                    pass.add_buffer_srv(parameter.virtual_page_table, RHI_PIPELINE_STAGE_COMPUTE);
                data.light_id = parameter.debug_light_id;
            },
            [](const pass_data& data, rdg_command& command)
            {
                auto& device = render_device::instance();

                command.set_pipeline({
                    .compute_shader = device.get_shader<vsm_debug_page_cache_cs>(),
                });

                command.set_constant(
                    vsm_debug_page_cache_cs::constant_data{
                        .debug_output = data.debug_output.get_bindless(),
                        .depth_buffer = data.depth_buffer.get_bindless(),
                        .vsm_buffer = data.vsm_buffer.get_bindless(),
                        .virtual_page_table = data.virtual_page_table.get_bindless(),
                        .light_id = data.light_id,
                    });

                command.set_parameter(0, RDG_PARAMETER_BINDLESS);
                command.set_parameter(1, RDG_PARAMETER_SCENE);
                command.set_parameter(2, RDG_PARAMETER_CAMERA);

                rhi_extent extent = data.debug_output.get_extent();
                command.dispatch_2d(extent.width, extent.height);
            });
    }
    else if (parameter.debug_mode == DEBUG_MODE_CULL)
    {
        struct pass_data
        {
            rdg_buffer_ref mesh_draw_commands;
            rdg_buffer_srv mesh_draw_infos;

            rdg_buffer_ref cluster_draw_commands;
            rdg_buffer_srv cluster_draw_infos;

            rdg_buffer_ref draw_counts;
        };

        const auto& shadow_batcher =
            graph.get_context().get_module<render_scene_mesh>().get_shadow_batcher();

        rdg_texture* debug_depth_buffer = graph.add_texture(
            "VSM Debug Depth",
            parameter.debug_output->get_extent(),
            RHI_FORMAT_D32_FLOAT,
            RHI_TEXTURE_DEPTH_STENCIL);

        graph.add_pass<pass_data>(
            "VSM Debug Mesh Cull",
            RDG_PASS_RASTER,
            [&](pass_data& data, rdg_pass& pass)
            {
                pass.add_render_target(parameter.debug_output, RHI_ATTACHMENT_LOAD_OP_CLEAR);
                pass.set_depth_stencil(debug_depth_buffer, RHI_ATTACHMENT_LOAD_OP_CLEAR);

                if (m_mesh_draw_commands)
                {
                    data.mesh_draw_commands = pass.add_buffer(
                        m_mesh_draw_commands,
                        RHI_PIPELINE_STAGE_DRAW_INDIRECT,
                        RHI_ACCESS_INDIRECT_COMMAND_READ);
                    data.mesh_draw_infos =
                        pass.add_buffer_srv(m_mesh_draw_infos, RHI_PIPELINE_STAGE_VERTEX);
                }
                else
                {
                    data.mesh_draw_commands.reset();
                    data.mesh_draw_infos.reset();
                }

                if (m_cluster_draw_commands)
                {
                    data.cluster_draw_commands = pass.add_buffer(
                        m_cluster_draw_commands,
                        RHI_PIPELINE_STAGE_DRAW_INDIRECT,
                        RHI_ACCESS_INDIRECT_COMMAND_READ);
                    data.cluster_draw_infos =
                        pass.add_buffer_srv(m_cluster_draw_infos, RHI_PIPELINE_STAGE_VERTEX);
                }
                else
                {
                    data.cluster_draw_commands.reset();
                    data.cluster_draw_infos.reset();
                }

                data.draw_counts = pass.add_buffer(
                    m_draw_counts,
                    RHI_PIPELINE_STAGE_DRAW_INDIRECT,
                    RHI_ACCESS_INDIRECT_COMMAND_READ);
            },
            [&shadow_batcher](const pass_data& data, rdg_command& command)
            {
                auto& device = render_device::instance();

                command.set_viewport();
                command.set_scissor();

                for (const auto& pipeline_batch : shadow_batcher.get_pipeline_batches())
                {
                    if (pipeline_batch.is_empty())
                    {
                        continue;
                    }

                    std::vector<std::wstring> defines;
                    if (pipeline_batch.key.domain == GEOMETRY_BATCH_DOMAIN_CLUSTER)
                    {
                        defines.emplace_back(L"-DSHADER_VARIANT_CLUSTER");
                    }

                    command.set_pipeline({
                        .vertex_shader = device.get_shader<vsm_debug_cull_vs>(defines),
                        .fragment_shader = device.get_shader<vsm_debug_cull_fs>(defines),
                        .rasterizer_state = device.get_rasterizer_state<RHI_CULL_MODE_NONE>(),
                        .depth_stencil_state =
                            device.get_depth_stencil_state<true, true, RHI_COMPARE_OP_GREATER>(),
                    });

                    command.set_parameter(0, RDG_PARAMETER_BINDLESS);
                    command.set_parameter(1, RDG_PARAMETER_SCENE);
                    command.set_parameter(2, RDG_PARAMETER_CAMERA);

                    rdg_buffer_ref draw_commands;
                    rdg_buffer_srv draw_infos;

                    if (pipeline_batch.key.domain == GEOMETRY_BATCH_DOMAIN_MESH)
                    {
                        draw_commands = data.mesh_draw_commands;
                        draw_infos = data.mesh_draw_infos;
                    }
                    else
                    {
                        draw_commands = data.cluster_draw_commands;
                        draw_infos = data.cluster_draw_infos;
                    }

                    command.set_constant(
                        vsm_debug_cull_vs::constant_data{
                            .draw_infos = draw_infos.get_bindless(),
                        });

                    for (render_id geometry_batch_id : pipeline_batch.geometry_batches)
                    {
                        const auto& geometry_batch =
                            shadow_batcher.get_geometry_batches()[geometry_batch_id];

                        std::uint32_t offset =
                            shadow_batcher.get_geometry_batch_offset(geometry_batch_id);

                        if (pipeline_batch.key.domain == GEOMETRY_BATCH_DOMAIN_MESH)
                        {
                            command.set_index_buffer(
                                geometry_batch.key.index_buffer,
                                sizeof(std::uint32_t));

                            command.draw_indexed_indirect(
                                draw_commands.get_rhi(),
                                offset * sizeof(shader::draw_indexed_command),
                                data.draw_counts.get_rhi(),
                                geometry_batch_id * sizeof(std::uint32_t),
                                static_cast<std::uint32_t>(geometry_batch.mesh.sections.size()));
                        }
                        else
                        {
                            command.draw_indirect(
                                draw_commands.get_rhi(),
                                offset * sizeof(shader::draw_command),
                                data.draw_counts.get_rhi(),
                                geometry_batch_id * sizeof(std::uint32_t),
                                1);
                        }
                    }
                }
            });
    }
}
} // namespace violet
