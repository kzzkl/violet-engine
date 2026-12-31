#include "graphics/render_graph/render_graph.hpp"
#include "rhi/null/rhi_null.hpp"
#include "test_graphics_common.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace violet::test
{
namespace
{
struct null_rhi_listener : Catch::EventListenerBase
{
    using Catch::EventListenerBase::EventListenerBase;

    void testRunEnded(const Catch::TestRunStats&) override
    {
        render_device::instance().reset();
    }
};
CATCH_REGISTER_LISTENER(null_rhi_listener)

struct null_rhi_context
{
    null_rhi_context()
    {
        static bool initialized = []()
        {
            return render_device::instance().initialize(RHI_BACKEND_NULL);
        }();
        REQUIRE(initialized);

        render_device::instance().begin_frame();
        command = static_cast<null::null_command*>(render_device::instance().allocate_command());
    }

    ~null_rhi_context()
    {
        render_device::instance().end_frame();
    }

    null::null_command* command{nullptr};
};

std::size_t find_pass(const null::null_command& cmd, std::string_view name)
{
    const auto& records = cmd.get_records();
    for (std::size_t i = 0; i < records.size(); ++i)
    {
        if (records[i].type == null::null_command_type::MARKER)
        {
            const auto& marker = std::get<null::null_label_record>(records[i].data);
            if (marker.label == name)
            {
                return i;
            }
        }
    }
    return records.size();
}

// Collects all buffer barriers in [begin, end) matching buffer (or all buffers if nullptr).
std::vector<rhi_buffer_barrier> collect_buffer_barriers(
    const null::null_command& cmd,
    std::size_t begin,
    std::size_t end,
    const rhi_buffer* buffer = nullptr)
{
    std::vector<rhi_buffer_barrier> result;
    const auto& records = cmd.get_records();
    end = std::min(end, records.size());
    for (std::size_t i = begin; i < end; ++i)
    {
        if (records[i].type == null::null_command_type::PIPELINE_BARRIER)
        {
            const auto& barrier = std::get<null::null_pipeline_barrier_record>(records[i].data);
            for (const auto& entry : barrier.buffer_barriers)
            {
                if (buffer == nullptr || entry.buffer == buffer)
                {
                    result.push_back(entry);
                }
            }
        }
    }
    return result;
}

// Collects all texture barriers in [begin, end) matching texture (or all textures if nullptr).
std::vector<rhi_texture_barrier> collect_texture_barriers(
    const null::null_command& cmd,
    std::size_t begin,
    std::size_t end,
    const rhi_texture* texture = nullptr)
{
    std::vector<rhi_texture_barrier> result;
    const auto& records = cmd.get_records();
    end = std::min(end, records.size());
    for (std::size_t i = begin; i < end; ++i)
    {
        if (records[i].type == null::null_command_type::PIPELINE_BARRIER)
        {
            const auto& barrier = std::get<null::null_pipeline_barrier_record>(records[i].data);
            for (const auto& entry : barrier.texture_barriers)
            {
                if (texture == nullptr || entry.texture == texture)
                {
                    result.push_back(entry);
                }
            }
        }
    }
    return result;
}

struct rendering_span
{
    std::size_t begin_index{0};
    std::size_t end_index{0};
    null::null_begin_rendering_record record;
};

std::vector<rendering_span> collect_renderings(const null::null_command& cmd)
{
    std::vector<rendering_span> result;
    const auto& records = cmd.get_records();
    bool in_rendering = false;

    for (std::size_t i = 0; i < records.size(); ++i)
    {
        if (records[i].type == null::null_command_type::BEGIN_RENDERING)
        {
            CHECK_FALSE(in_rendering);
            in_rendering = true;
            result.push_back({
                .begin_index = i,
                .end_index = records.size(),
                .record = std::get<null::null_begin_rendering_record>(records[i].data),
            });
        }
        else if (records[i].type == null::null_command_type::END_RENDERING)
        {
            CHECK(in_rendering);
            in_rendering = false;
            if (!result.empty())
            {
                result.back().end_index = i;
            }
        }
    }

    CHECK_FALSE(in_rendering);
    return result;
}

rhi_texture_desc make_texture_desc(
    std::uint32_t width = 256,
    std::uint32_t height = 256,
    rhi_texture_flags flags = RHI_TEXTURE_SHADER_RESOURCE | RHI_TEXTURE_STORAGE |
                              RHI_TEXTURE_TRANSFER_SRC | RHI_TEXTURE_TRANSFER_DST |
                              RHI_TEXTURE_RENDER_TARGET,
    std::uint32_t level_count = 1,
    std::uint32_t layer_count = 1,
    rhi_format format = RHI_FORMAT_R8G8B8A8_UNORM)
{
    return {
        .extent = {.width = width, .height = height, .depth = 1},
        .format = format,
        .flags = flags,
        .level_count = level_count,
        .layer_count = layer_count,
        .samples = RHI_SAMPLE_COUNT_1,
        .layout = RHI_TEXTURE_LAYOUT_UNDEFINED,
    };
}

rhi_ptr<rhi_buffer> create_test_buffer(std::size_t size, rhi_buffer_flags flags)
{
    return render_device::instance().create_buffer(
        "TestBuffer",
        {
            .size = size,
            .flags = flags,
        });
}

rhi_ptr<rhi_texture> create_test_texture(const rhi_texture_desc& desc)
{
    return render_device::instance().create_texture("TestTexture", desc);
}

constexpr rhi_access_flags k_read_only_access_mask =
    RHI_ACCESS_COLOR_READ | RHI_ACCESS_DEPTH_STENCIL_READ | RHI_ACCESS_SHADER_READ |
    RHI_ACCESS_TRANSFER_READ | RHI_ACCESS_HOST_READ | RHI_ACCESS_INDIRECT_COMMAND_READ |
    RHI_ACCESS_VERTEX_ATTRIBUTE_READ | RHI_ACCESS_INDEX_READ |
    RHI_ACCESS_ACCELERATION_STRUCTURE_READ;

struct empty_pass_data
{
};

template <typename Setup>
void add_recorded_pass(
    render_graph& graph,
    null::null_command& cmd,
    std::string_view name,
    rdg_pass_type type,
    Setup&& setup)
{
    std::string pass_name(name);
    graph.add_pass<empty_pass_data>(
        name,
        type,
        [setup = std::forward<Setup>(setup)](empty_pass_data&, rdg_pass& pass)
        {
            setup(pass);
        },
        [&cmd, pass_name](const empty_pass_data&, rdg_command&)
        {
            cmd.push_marker(pass_name);
        });
}
} // namespace

// ============================================================================
// 1. Baseline behavior: basic buffer / texture barriers, aliasing, dynamic rendering merging
// ============================================================================

TEST_CASE("render_graph: buffer RAW, WAR, and WAW emit barriers between passes", "[graphics][render_graph]")
{
    null_rhi_context ctx;
    auto& cmd = *ctx.command;
    auto ext_buf = create_test_buffer(1024, RHI_BUFFER_STORAGE);

    render_graph graph("BufferHazards");
    rdg_buffer* buf = graph.add_buffer("Buf", ext_buf.get());

    add_recorded_pass(graph, cmd, "Write1", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_buffer_uav(buf, RHI_PIPELINE_STAGE_COMPUTE);
    });
    add_recorded_pass(graph, cmd, "Read1", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_buffer_srv(buf, RHI_PIPELINE_STAGE_COMPUTE);
    });
    add_recorded_pass(graph, cmd, "Write2", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_buffer_uav(buf, RHI_PIPELINE_STAGE_COMPUTE);
    });
    add_recorded_pass(graph, cmd, "Write3", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_buffer_uav(buf, RHI_PIPELINE_STAGE_COMPUTE);
    });

    graph.compile();
    graph.record(&cmd);

    std::size_t write1 = find_pass(cmd, "Write1");
    std::size_t read1 = find_pass(cmd, "Read1");
    std::size_t write2 = find_pass(cmd, "Write2");
    std::size_t write3 = find_pass(cmd, "Write3");

    REQUIRE(write1 < read1);
    REQUIRE(read1 < write2);
    REQUIRE(write2 < write3);

    // RAW: Write1 -> Read1
    auto raw = collect_buffer_barriers(cmd, write1, read1, ext_buf.get());
    REQUIRE(raw.size() == 1);
    CHECK((raw[0].src_stages & RHI_PIPELINE_STAGE_COMPUTE) != 0);
    CHECK((raw[0].src_access & RHI_ACCESS_SHADER_WRITE) != 0);
    CHECK((raw[0].dst_stages & RHI_PIPELINE_STAGE_COMPUTE) != 0);
    CHECK((raw[0].dst_access & RHI_ACCESS_SHADER_READ) != 0);

    // WAR: Read1 -> Write2
    auto war = collect_buffer_barriers(cmd, read1, write2, ext_buf.get());
    REQUIRE(war.size() == 1);
    CHECK((war[0].src_stages & RHI_PIPELINE_STAGE_COMPUTE) != 0);
    CHECK((war[0].dst_stages & RHI_PIPELINE_STAGE_COMPUTE) != 0);
    CHECK((war[0].dst_access & RHI_ACCESS_SHADER_WRITE) != 0);

    // WAW: Write2 -> Write3
    auto waw = collect_buffer_barriers(cmd, write2, write3, ext_buf.get());
    REQUIRE(waw.size() == 1);
    CHECK((waw[0].src_stages & RHI_PIPELINE_STAGE_COMPUTE) != 0);
    CHECK((waw[0].src_access & RHI_ACCESS_SHADER_WRITE) != 0);
    CHECK((waw[0].dst_stages & RHI_PIPELINE_STAGE_COMPUTE) != 0);
    CHECK((waw[0].dst_access & RHI_ACCESS_SHADER_WRITE) != 0);
}

TEST_CASE("render_graph: consecutive same-stage buffer reads skip redundant barriers", "[graphics][render_graph]")
{
    null_rhi_context ctx;
    auto& cmd = *ctx.command;
    auto ext_buf = create_test_buffer(1024, RHI_BUFFER_STORAGE);

    render_graph graph("SameStageReads");
    rdg_buffer* buf = graph.add_buffer("Buf", ext_buf.get());

    add_recorded_pass(graph, cmd, "Write", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_buffer_uav(buf, RHI_PIPELINE_STAGE_COMPUTE);
    });
    add_recorded_pass(graph, cmd, "ReadA", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_buffer_srv(buf, RHI_PIPELINE_STAGE_COMPUTE);
    });
    add_recorded_pass(graph, cmd, "ReadB", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_buffer_srv(buf, RHI_PIPELINE_STAGE_COMPUTE);
    });

    graph.compile();
    graph.record(&cmd);

    std::size_t write = find_pass(cmd, "Write");
    std::size_t read_a = find_pass(cmd, "ReadA");
    std::size_t read_b = find_pass(cmd, "ReadB");

    CHECK(collect_buffer_barriers(cmd, write, read_a, ext_buf.get()).size() == 1);
    CHECK(collect_buffer_barriers(cmd, read_a, read_b, ext_buf.get()).empty());
}

TEST_CASE("render_graph: internal texture transitions layouts across passes", "[graphics][render_graph]")
{
    null_rhi_context ctx;
    auto& cmd = *ctx.command;

    render_graph graph("TextureLayoutChain");
    rdg_texture* tex = graph.add_texture(
        "Tex",
        {.width = 128, .height = 128, .depth = 1},
        RHI_FORMAT_R8G8B8A8_UNORM,
        RHI_TEXTURE_TRANSFER_DST | RHI_TEXTURE_SHADER_RESOURCE | RHI_TEXTURE_STORAGE);

    add_recorded_pass(graph, cmd, "TransferWrite", RDG_PASS_TRANSFER, [&](rdg_pass& pass)
    {
        pass.add_texture(
            tex,
            RHI_PIPELINE_STAGE_TRANSFER,
            RHI_ACCESS_TRANSFER_WRITE,
            RHI_TEXTURE_LAYOUT_TRANSFER_DST);
    });
    add_recorded_pass(graph, cmd, "SampleSRV", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_texture_srv(tex, RHI_PIPELINE_STAGE_COMPUTE);
    });
    add_recorded_pass(graph, cmd, "WriteUAV", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_texture_uav(tex, RHI_PIPELINE_STAGE_COMPUTE);
    });

    graph.compile();
    graph.record(&cmd);

    const rhi_texture* rhi_tex = tex->get_rhi();
    REQUIRE(rhi_tex != nullptr);

    std::size_t transfer = find_pass(cmd, "TransferWrite");
    std::size_t srv = find_pass(cmd, "SampleSRV");
    std::size_t uav = find_pass(cmd, "WriteUAV");

    auto b0 = collect_texture_barriers(cmd, 0, transfer, rhi_tex);
    REQUIRE(b0.size() == 1);
    CHECK(b0[0].src_layout == RHI_TEXTURE_LAYOUT_UNDEFINED);
    CHECK(b0[0].dst_layout == RHI_TEXTURE_LAYOUT_TRANSFER_DST);

    auto b1 = collect_texture_barriers(cmd, transfer, srv, rhi_tex);
    REQUIRE(b1.size() == 1);
    CHECK(b1[0].src_layout == RHI_TEXTURE_LAYOUT_TRANSFER_DST);
    CHECK(b1[0].dst_layout == RHI_TEXTURE_LAYOUT_SHADER_RESOURCE);
    CHECK((b1[0].src_stages & RHI_PIPELINE_STAGE_TRANSFER) != 0);
    CHECK((b1[0].dst_stages & RHI_PIPELINE_STAGE_COMPUTE) != 0);

    auto b2 = collect_texture_barriers(cmd, srv, uav, rhi_tex);
    REQUIRE(b2.size() == 1);
    CHECK(b2[0].src_layout == RHI_TEXTURE_LAYOUT_SHADER_RESOURCE);
    CHECK(b2[0].dst_layout == RHI_TEXTURE_LAYOUT_GENERAL);
}

TEST_CASE("render_graph: swapchain texture transitions undefined to transfer to present", "[graphics][render_graph]")
{
    null_rhi_context ctx;
    auto& cmd = *ctx.command;
    auto swapchain_tex = create_test_texture(make_texture_desc(
        1920,
        1080,
        RHI_TEXTURE_TRANSFER_DST | RHI_TEXTURE_RENDER_TARGET));

    render_graph graph("SwapchainPresent");
    rdg_texture* out = graph.add_texture(
        "Swapchain",
        swapchain_tex.get(),
        RHI_TEXTURE_LAYOUT_UNDEFINED,
        RHI_TEXTURE_LAYOUT_PRESENT);

    add_recorded_pass(graph, cmd, "Blit", RDG_PASS_TRANSFER, [&](rdg_pass& pass)
    {
        pass.add_texture(
            out,
            RHI_PIPELINE_STAGE_TRANSFER,
            RHI_ACCESS_TRANSFER_WRITE,
            RHI_TEXTURE_LAYOUT_TRANSFER_DST);
    });

    graph.compile();
    graph.record(&cmd);

    std::size_t blit = find_pass(cmd, "Blit");
    REQUIRE(blit < cmd.get_records().size());

    auto before = collect_texture_barriers(cmd, 0, blit, swapchain_tex.get());
    REQUIRE(before.size() == 1);
    CHECK(before[0].src_layout == RHI_TEXTURE_LAYOUT_UNDEFINED);
    CHECK(before[0].dst_layout == RHI_TEXTURE_LAYOUT_TRANSFER_DST);

    auto after = collect_texture_barriers(cmd, blit, cmd.get_records().size(), swapchain_tex.get());
    REQUIRE(after.size() == 1);
    CHECK(after[0].src_layout == RHI_TEXTURE_LAYOUT_TRANSFER_DST);
    CHECK(after[0].dst_layout == RHI_TEXTURE_LAYOUT_PRESENT);
    CHECK((after[0].src_stages & RHI_PIPELINE_STAGE_TRANSFER) != 0);
    CHECK((after[0].src_access & RHI_ACCESS_TRANSFER_WRITE) != 0);
}

TEST_CASE("render_graph: transient resources alias when lifetimes are disjoint", "[graphics][render_graph]")
{
    null_rhi_context ctx;
    auto& cmd = *ctx.command;

    render_graph graph("Aliasing");

    rdg_buffer* buf_a = graph.add_buffer("BufA", 256, RHI_BUFFER_STORAGE);
    rdg_buffer* buf_b = graph.add_buffer("BufB", 256, RHI_BUFFER_STORAGE);
    rdg_buffer* buf_c = graph.add_buffer("BufC", 256, RHI_BUFFER_STORAGE);

    // BufA lives in Pass1 only; BufB lives in Pass2..Pass3; BufC overlaps BufB in Pass2.
    add_recorded_pass(graph, cmd, "Pass1", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_buffer_uav(buf_a, RHI_PIPELINE_STAGE_COMPUTE);
    });
    add_recorded_pass(graph, cmd, "Pass2", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_buffer_uav(buf_b, RHI_PIPELINE_STAGE_COMPUTE);
        pass.add_buffer_uav(buf_c, RHI_PIPELINE_STAGE_COMPUTE);
    });
    add_recorded_pass(graph, cmd, "Pass3", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_buffer_srv(buf_b, RHI_PIPELINE_STAGE_COMPUTE);
    });

    graph.compile();
    graph.record(&cmd);

    // BufA and BufB should share 1 physical buffer; BufC overlaps BufB so needs a 2nd.
    REQUIRE(buf_a->get_rhi() != nullptr);
    CHECK(buf_a->get_rhi() == buf_b->get_rhi());
    CHECK(buf_b->get_rhi() != buf_c->get_rhi());
}

TEST_CASE("render_graph: compatible raster passes merge and clear or compute splits them", "[graphics][render_graph]")
{
    null_rhi_context ctx;
    auto& cmd = *ctx.command;

    render_graph graph("MergeRaster");
    rdg_texture* color = graph.add_texture(
        "Color",
        {.width = 256, .height = 256, .depth = 1},
        RHI_FORMAT_R8G8B8A8_UNORM,
        RHI_TEXTURE_RENDER_TARGET | RHI_TEXTURE_SHADER_RESOURCE);

    add_recorded_pass(graph, cmd, "Raster1", RDG_PASS_RASTER, [&](rdg_pass& pass)
    {
        pass.add_render_target(
            color,
            RHI_ATTACHMENT_LOAD_OP_CLEAR,
            RHI_ATTACHMENT_STORE_OP_DONT_CARE);
    });
    add_recorded_pass(graph, cmd, "Raster2", RDG_PASS_RASTER, [&](rdg_pass& pass)
    {
        pass.add_render_target(color, RHI_ATTACHMENT_LOAD_OP_LOAD, RHI_ATTACHMENT_STORE_OP_STORE);
    });
    // LOAD_OP_CLEAR must break merging.
    add_recorded_pass(graph, cmd, "Raster3Clear", RDG_PASS_RASTER, [&](rdg_pass& pass)
    {
        pass.add_render_target(color, RHI_ATTACHMENT_LOAD_OP_CLEAR, RHI_ATTACHMENT_STORE_OP_STORE);
    });
    // Compute pass between raster passes must break merging.
    add_recorded_pass(graph, cmd, "ComputeMid", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_texture_srv(color, RHI_PIPELINE_STAGE_COMPUTE);
    });
    add_recorded_pass(graph, cmd, "Raster4", RDG_PASS_RASTER, [&](rdg_pass& pass)
    {
        pass.add_render_target(color, RHI_ATTACHMENT_LOAD_OP_LOAD, RHI_ATTACHMENT_STORE_OP_STORE);
    });

    graph.compile();
    graph.record(&cmd);

    rhi_texture* rhi_color = color->get_rhi();
    REQUIRE(rhi_color != nullptr);

    auto renderings = collect_renderings(cmd);
    // Expect 3 rendering scopes: [Raster1 + Raster2], [Raster3Clear], [Raster4].
    REQUIRE(renderings.size() == 3);

    std::size_t raster1 = find_pass(cmd, "Raster1");
    std::size_t raster2 = find_pass(cmd, "Raster2");
    std::size_t raster3 = find_pass(cmd, "Raster3Clear");
    std::size_t compute_mid = find_pass(cmd, "ComputeMid");
    std::size_t raster4 = find_pass(cmd, "Raster4");

    CHECK(renderings[0].begin_index < raster1);
    CHECK(raster1 < raster2);
    CHECK(raster2 < renderings[0].end_index);

    CHECK(renderings[0].end_index < renderings[1].begin_index);
    CHECK(renderings[1].begin_index < raster3);
    CHECK(raster3 < renderings[1].end_index);

    CHECK(renderings[1].end_index < compute_mid);
    CHECK(compute_mid < renderings[2].begin_index);
    CHECK(renderings[2].begin_index < raster4);
    CHECK(raster4 < renderings[2].end_index);

    // Merged scope takes load_op from the first pass and store_op from the last pass.
    REQUIRE(renderings[0].record.color_attachments.size() == 1);
    CHECK(renderings[0].record.color_attachments[0].rtv == rhi_color->get_rtv());
    CHECK(renderings[0].record.color_attachments[0].load_op == RHI_ATTACHMENT_LOAD_OP_CLEAR);
    CHECK(renderings[0].record.color_attachments[0].store_op == RHI_ATTACHMENT_STORE_OP_STORE);
    CHECK_FALSE(renderings[0].record.depth_attachment.has_value());
    CHECK(renderings[0].record.render_area == rhi_rect{0, 0, 256, 256});

    REQUIRE(renderings[1].record.color_attachments.size() == 1);
    CHECK(renderings[1].record.color_attachments[0].load_op == RHI_ATTACHMENT_LOAD_OP_CLEAR);
    CHECK(renderings[1].record.color_attachments[0].store_op == RHI_ATTACHMENT_STORE_OP_STORE);

    REQUIRE(renderings[2].record.color_attachments.size() == 1);
    CHECK(renderings[2].record.color_attachments[0].load_op == RHI_ATTACHMENT_LOAD_OP_LOAD);
    CHECK(renderings[2].record.color_attachments[0].store_op == RHI_ATTACHMENT_STORE_OP_STORE);

    // No barriers may be emitted inside dynamic rendering scopes.
    for (const auto& span : renderings)
    {
        CHECK(collect_texture_barriers(cmd, span.begin_index, span.end_index, rhi_color).empty());
    }

    // Split raster scopes and raster <-> compute transitions emit explicit barriers outside rendering.
    auto b0 = collect_texture_barriers(cmd, 0, renderings[0].begin_index, rhi_color);
    REQUIRE(b0.size() == 1);
    CHECK(b0[0].src_layout == RHI_TEXTURE_LAYOUT_UNDEFINED);
    CHECK(b0[0].dst_layout == RHI_TEXTURE_LAYOUT_RENDER_TARGET);

    auto b1 = collect_texture_barriers(
        cmd,
        renderings[0].end_index,
        renderings[1].begin_index,
        rhi_color);
    REQUIRE(b1.size() == 1);
    CHECK(b1[0].src_layout == RHI_TEXTURE_LAYOUT_RENDER_TARGET);
    CHECK(b1[0].dst_layout == RHI_TEXTURE_LAYOUT_RENDER_TARGET);
    CHECK((b1[0].src_stages & RHI_PIPELINE_STAGE_COLOR_OUTPUT) != 0);
    CHECK((b1[0].src_access & RHI_ACCESS_COLOR_WRITE) != 0);
    CHECK((b1[0].dst_stages & RHI_PIPELINE_STAGE_COLOR_OUTPUT) != 0);
    CHECK((b1[0].dst_access & RHI_ACCESS_COLOR_WRITE) != 0);

    auto b2 = collect_texture_barriers(cmd, renderings[1].end_index, compute_mid, rhi_color);
    REQUIRE(b2.size() == 1);
    CHECK(b2[0].src_layout == RHI_TEXTURE_LAYOUT_RENDER_TARGET);
    CHECK(b2[0].dst_layout == RHI_TEXTURE_LAYOUT_SHADER_RESOURCE);
    CHECK((b2[0].src_stages & RHI_PIPELINE_STAGE_COLOR_OUTPUT) != 0);
    CHECK((b2[0].src_access & RHI_ACCESS_COLOR_WRITE) != 0);
    CHECK((b2[0].dst_stages & RHI_PIPELINE_STAGE_COMPUTE) != 0);
    CHECK((b2[0].dst_access & RHI_ACCESS_SHADER_READ) != 0);

    auto b3 = collect_texture_barriers(cmd, compute_mid, renderings[2].begin_index, rhi_color);
    REQUIRE(b3.size() == 1);
    CHECK(b3[0].src_layout == RHI_TEXTURE_LAYOUT_SHADER_RESOURCE);
    CHECK(b3[0].dst_layout == RHI_TEXTURE_LAYOUT_RENDER_TARGET);
    CHECK((b3[0].src_stages & RHI_PIPELINE_STAGE_COMPUTE) != 0);
    CHECK(b3[0].src_access == RHI_ACCESS_NONE);
    CHECK((b3[0].dst_stages & RHI_PIPELINE_STAGE_COLOR_OUTPUT) != 0);
    CHECK((b3[0].dst_access & (RHI_ACCESS_COLOR_READ | RHI_ACCESS_COLOR_WRITE)) ==
          (RHI_ACCESS_COLOR_READ | RHI_ACCESS_COLOR_WRITE));
}

TEST_CASE("render_graph: dynamic rendering records color, depth, clear values, and render area", "[graphics][render_graph]")
{
    null_rhi_context ctx;
    auto& cmd = *ctx.command;

    rhi_clear_value color0_clear = {};
    color0_clear.color.float32[0] = 0.25f;
    color0_clear.color.float32[1] = 0.5f;
    color0_clear.color.float32[2] = 0.75f;
    color0_clear.color.float32[3] = 1.0f;

    rhi_clear_value depth_clear = {};
    depth_clear.depth_stencil.depth = 1.0f;
    depth_clear.depth_stencil.stencil = 7;

    constexpr rhi_rect explicit_area = {.offset_x = 16, .offset_y = 32, .width = 128, .height = 64};

    render_graph graph("DynamicRenderingAttachments");
    rdg_texture* color0 = graph.add_texture(
        "Color0",
        {.width = 256, .height = 256, .depth = 1},
        RHI_FORMAT_R8G8B8A8_UNORM,
        RHI_TEXTURE_RENDER_TARGET | RHI_TEXTURE_SHADER_RESOURCE);
    rdg_texture* color1 = graph.add_texture(
        "Color1",
        {.width = 256, .height = 256, .depth = 1},
        RHI_FORMAT_R16G16B16A16_FLOAT,
        RHI_TEXTURE_RENDER_TARGET | RHI_TEXTURE_SHADER_RESOURCE);
    rdg_texture* depth = graph.add_texture(
        "Depth",
        {.width = 256, .height = 256, .depth = 1},
        RHI_FORMAT_D32_FLOAT,
        RHI_TEXTURE_DEPTH_STENCIL | RHI_TEXTURE_SHADER_RESOURCE);

    add_recorded_pass(graph, cmd, "GBuffer1", RDG_PASS_RASTER, [&](rdg_pass& pass)
    {
        pass.set_render_area(explicit_area);
        pass.add_render_target(
            color0,
            RHI_ATTACHMENT_LOAD_OP_CLEAR,
            RHI_ATTACHMENT_STORE_OP_DONT_CARE,
            0,
            0,
            color0_clear);
        pass.add_render_target(
            color1,
            RHI_ATTACHMENT_LOAD_OP_DONT_CARE,
            RHI_ATTACHMENT_STORE_OP_DONT_CARE);
        pass.set_depth_stencil(
            depth,
            RHI_ATTACHMENT_LOAD_OP_CLEAR,
            RHI_ATTACHMENT_STORE_OP_DONT_CARE,
            0,
            0,
            depth_clear);
    });
    // Compatible attachments -> merges with GBuffer1 and determines final store_ops.
    add_recorded_pass(graph, cmd, "GBuffer2", RDG_PASS_RASTER, [&](rdg_pass& pass)
    {
        pass.set_render_area(explicit_area);
        pass.add_render_target(color0, RHI_ATTACHMENT_LOAD_OP_LOAD, RHI_ATTACHMENT_STORE_OP_STORE);
        pass.add_render_target(color1, RHI_ATTACHMENT_LOAD_OP_LOAD, RHI_ATTACHMENT_STORE_OP_STORE);
        pass.set_depth_stencil(depth, RHI_ATTACHMENT_LOAD_OP_LOAD, RHI_ATTACHMENT_STORE_OP_STORE);
    });
    // Depth LOAD_OP_CLEAR must break merging even when color attachments use LOAD.
    add_recorded_pass(graph, cmd, "DepthClearSplit", RDG_PASS_RASTER, [&](rdg_pass& pass)
    {
        pass.add_render_target(color0, RHI_ATTACHMENT_LOAD_OP_LOAD, RHI_ATTACHMENT_STORE_OP_STORE);
        pass.add_render_target(color1, RHI_ATTACHMENT_LOAD_OP_LOAD, RHI_ATTACHMENT_STORE_OP_STORE);
        pass.set_depth_stencil(
            depth,
            RHI_ATTACHMENT_LOAD_OP_CLEAR,
            RHI_ATTACHMENT_STORE_OP_STORE,
            0,
            0,
            depth_clear);
    });
    add_recorded_pass(graph, cmd, "Consume", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_texture_srv(color0, RHI_PIPELINE_STAGE_COMPUTE);
        pass.add_texture_srv(depth, RHI_PIPELINE_STAGE_COMPUTE);
    });

    graph.compile();
    graph.record(&cmd);

    rhi_texture* rhi_color0 = color0->get_rhi();
    rhi_texture* rhi_color1 = color1->get_rhi();
    rhi_texture* rhi_depth = depth->get_rhi();
    REQUIRE(rhi_color0 != nullptr);
    REQUIRE(rhi_color1 != nullptr);
    REQUIRE(rhi_depth != nullptr);

    auto renderings = collect_renderings(cmd);
    REQUIRE(renderings.size() == 2);

    const auto& first = renderings[0].record;
    REQUIRE(first.color_attachments.size() == 2);
    CHECK(first.color_attachments[0].rtv == rhi_color0->get_rtv());
    CHECK(first.color_attachments[0].load_op == RHI_ATTACHMENT_LOAD_OP_CLEAR);
    CHECK(first.color_attachments[0].store_op == RHI_ATTACHMENT_STORE_OP_STORE);
    CHECK(first.color_attachments[0].clear_value.color.float32[0] == 0.25f);
    CHECK(first.color_attachments[0].clear_value.color.float32[1] == 0.5f);
    CHECK(first.color_attachments[0].clear_value.color.float32[2] == 0.75f);
    CHECK(first.color_attachments[0].clear_value.color.float32[3] == 1.0f);

    CHECK(first.color_attachments[1].rtv == rhi_color1->get_rtv());
    CHECK(first.color_attachments[1].load_op == RHI_ATTACHMENT_LOAD_OP_DONT_CARE);
    CHECK(first.color_attachments[1].store_op == RHI_ATTACHMENT_STORE_OP_STORE);

    REQUIRE(first.depth_attachment.has_value());
    CHECK(first.depth_attachment->dsv == rhi_depth->get_dsv());
    CHECK(first.depth_attachment->load_op == RHI_ATTACHMENT_LOAD_OP_CLEAR);
    CHECK(first.depth_attachment->store_op == RHI_ATTACHMENT_STORE_OP_STORE);
    CHECK(first.depth_attachment->clear_value.depth_stencil.depth == 1.0f);
    CHECK(first.depth_attachment->clear_value.depth_stencil.stencil == 7);
    CHECK(first.render_area == explicit_area);

    const auto& second = renderings[1].record;
    REQUIRE(second.color_attachments.size() == 2);
    REQUIRE(second.depth_attachment.has_value());
    CHECK(second.depth_attachment->load_op == RHI_ATTACHMENT_LOAD_OP_CLEAR);
    CHECK(second.render_area == rhi_rect{0, 0, 256, 256});

    // Depth transitions DEPTH_STENCIL -> SHADER_RESOURCE after end_rendering with write-only src_access.
    std::size_t consume = find_pass(cmd, "Consume");
    auto depth_after = collect_texture_barriers(cmd, renderings[1].end_index, consume, rhi_depth);
    REQUIRE(depth_after.size() == 1);
    CHECK(depth_after[0].src_layout == RHI_TEXTURE_LAYOUT_DEPTH_STENCIL);
    CHECK(depth_after[0].dst_layout == RHI_TEXTURE_LAYOUT_SHADER_RESOURCE);
    CHECK((depth_after[0].src_stages &
           (RHI_PIPELINE_STAGE_EARLY_DEPTH_STENCIL | RHI_PIPELINE_STAGE_LATE_DEPTH_STENCIL)) ==
          (RHI_PIPELINE_STAGE_EARLY_DEPTH_STENCIL | RHI_PIPELINE_STAGE_LATE_DEPTH_STENCIL));
    CHECK(depth_after[0].src_access == RHI_ACCESS_DEPTH_STENCIL_WRITE);
    CHECK((depth_after[0].dst_stages & RHI_PIPELINE_STAGE_COMPUTE) != 0);
    CHECK((depth_after[0].dst_access & RHI_ACCESS_SHADER_READ) != 0);
}

TEST_CASE("render_graph: depth-only and attachmentless raster passes record dynamic rendering", "[graphics][render_graph]")
{
    null_rhi_context ctx;
    auto& cmd = *ctx.command;

    constexpr rhi_rect area_a = {.offset_x = 0, .offset_y = 0, .width = 64, .height = 64};
    constexpr rhi_rect area_b = {.offset_x = 0, .offset_y = 0, .width = 128, .height = 128};

    render_graph graph("DepthOnlyAndAttachmentless");
    rdg_texture* depth = graph.add_texture(
        "DepthOnly",
        {.width = 512, .height = 256, .depth = 1},
        RHI_FORMAT_D32_FLOAT,
        RHI_TEXTURE_DEPTH_STENCIL);

    add_recorded_pass(graph, cmd, "DepthPass", RDG_PASS_RASTER, [&](rdg_pass& pass)
    {
        pass.set_depth_stencil(depth, RHI_ATTACHMENT_LOAD_OP_CLEAR, RHI_ATTACHMENT_STORE_OP_STORE);
    });
    add_recorded_pass(graph, cmd, "EmptyA1", RDG_PASS_RASTER, [&](rdg_pass& pass)
    {
        pass.set_render_area(area_a);
    });
    add_recorded_pass(graph, cmd, "EmptyA2", RDG_PASS_RASTER, [&](rdg_pass& pass)
    {
        pass.set_render_area(area_a);
    });
    add_recorded_pass(graph, cmd, "EmptyB", RDG_PASS_RASTER, [&](rdg_pass& pass)
    {
        pass.set_render_area(area_b);
    });

    graph.compile();
    graph.record(&cmd);

    rhi_texture* rhi_depth = depth->get_rhi();
    REQUIRE(rhi_depth != nullptr);

    auto renderings = collect_renderings(cmd);
    // Expect 3 rendering scopes: [DepthPass], [EmptyA1 + EmptyA2], [EmptyB].
    REQUIRE(renderings.size() == 3);

    CHECK(renderings[0].record.color_attachments.empty());
    REQUIRE(renderings[0].record.depth_attachment.has_value());
    CHECK(renderings[0].record.depth_attachment->dsv == rhi_depth->get_dsv());
    CHECK(renderings[0].record.render_area == rhi_rect{0, 0, 512, 256});

    auto depth_before = collect_texture_barriers(cmd, 0, renderings[0].begin_index, rhi_depth);
    REQUIRE(depth_before.size() == 1);
    CHECK(depth_before[0].src_layout == RHI_TEXTURE_LAYOUT_UNDEFINED);
    CHECK(depth_before[0].dst_layout == RHI_TEXTURE_LAYOUT_DEPTH_STENCIL);

    CHECK(renderings[1].record.color_attachments.empty());
    CHECK_FALSE(renderings[1].record.depth_attachment.has_value());
    CHECK(renderings[1].record.render_area == area_a);

    CHECK(renderings[2].record.color_attachments.empty());
    CHECK_FALSE(renderings[2].record.depth_attachment.has_value());
    CHECK(renderings[2].record.render_area == area_b);
}

TEST_CASE("render_graph: texture subresource barriers split cleanly by mip", "[graphics][render_graph]")
{
    null_rhi_context ctx;
    auto& cmd = *ctx.command;
    auto mip_tex = create_test_texture(make_texture_desc(
        256,
        256,
        RHI_TEXTURE_SHADER_RESOURCE | RHI_TEXTURE_STORAGE | RHI_TEXTURE_TRANSFER_DST,
        4,
        1));

    render_graph graph("SubresourceMips");
    rdg_texture* tex = graph.add_texture("MipTex", mip_tex.get(), RHI_TEXTURE_LAYOUT_UNDEFINED);

    add_recorded_pass(graph, cmd, "InitAllMips", RDG_PASS_TRANSFER, [&](rdg_pass& pass)
    {
        pass.add_texture(
            tex,
            RHI_PIPELINE_STAGE_TRANSFER,
            RHI_ACCESS_TRANSFER_WRITE,
            RHI_TEXTURE_LAYOUT_TRANSFER_DST,
            0,
            4,
            0,
            1);
    });
    add_recorded_pass(graph, cmd, "ReadMip0WriteMip1", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_texture_srv(tex, RHI_PIPELINE_STAGE_COMPUTE, RHI_TEXTURE_DIMENSION_2D, 0, 1, 0, 1);
        pass.add_texture_uav(tex, RHI_PIPELINE_STAGE_COMPUTE, RHI_TEXTURE_DIMENSION_2D, 1, 1, 0, 1);
    });
    add_recorded_pass(graph, cmd, "ReadAllMips", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_texture_srv(tex, RHI_PIPELINE_STAGE_COMPUTE, RHI_TEXTURE_DIMENSION_2D, 0, 4, 0, 1);
    });

    graph.compile();
    graph.record(&cmd);

    std::size_t init = find_pass(cmd, "InitAllMips");
    std::size_t mid = find_pass(cmd, "ReadMip0WriteMip1");
    std::size_t end = find_pass(cmd, "ReadAllMips");

    auto mid_barriers = collect_texture_barriers(cmd, init, mid, mip_tex.get());
    REQUIRE(mid_barriers.size() == 2);

    auto end_barriers = collect_texture_barriers(cmd, mid, end, mip_tex.get());
    // Mip 0 is already SHADER_RESOURCE (read-only); mip 1 (GENERAL) and mips 2..3 (TRANSFER_DST)
    // must transition to SHADER_RESOURCE.
    bool saw_mip1 = false;
    bool saw_mips23 = false;
    bool saw_mip0 = false;
    for (const auto& b : end_barriers)
    {
        if (b.level == 0 && b.level_count == 1)
        {
            saw_mip0 = true;
        }
        if (b.level == 1 && b.level_count == 1 &&
            b.src_layout == RHI_TEXTURE_LAYOUT_GENERAL &&
            b.dst_layout == RHI_TEXTURE_LAYOUT_SHADER_RESOURCE)
        {
            saw_mip1 = true;
        }
        if (b.level == 2 && b.level_count == 2 &&
            b.src_layout == RHI_TEXTURE_LAYOUT_TRANSFER_DST &&
            b.dst_layout == RHI_TEXTURE_LAYOUT_SHADER_RESOURCE)
        {
            saw_mips23 = true;
        }
    }
    CHECK_FALSE(saw_mip0);
    CHECK(saw_mip1);
    CHECK(saw_mips23);
}

// ============================================================================
// 2. Synchronization correctness cases exposing current render_graph bugs
//    (These verify the desired behavior for the upcoming RDG synchronization refactor.)
// ============================================================================

TEST_CASE("render_graph: multi-stage consecutive buffer reads after write preserve RAW sync", "[graphics][render_graph][sync]")
{
    null_rhi_context ctx;
    auto& cmd = *ctx.command;
    auto ext_buf = create_test_buffer(1024, RHI_BUFFER_STORAGE);

    render_graph graph("MultiStageReadRAW_Buffer");
    rdg_buffer* buf = graph.add_buffer("Buf", ext_buf.get());

    add_recorded_pass(graph, cmd, "ComputeWrite", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_buffer_uav(buf, RHI_PIPELINE_STAGE_COMPUTE);
    });
    add_recorded_pass(graph, cmd, "ComputeRead", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_buffer_srv(buf, RHI_PIPELINE_STAGE_COMPUTE);
    });
    add_recorded_pass(graph, cmd, "FragmentRead", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_buffer_srv(buf, RHI_PIPELINE_STAGE_FRAGMENT);
    });

    graph.compile();
    graph.record(&cmd);

    std::size_t write = find_pass(cmd, "ComputeWrite");
    std::size_t frag_read = find_pass(cmd, "FragmentRead");

    // Somewhere between ComputeWrite and FragmentRead, a barrier must synchronize
    // COMPUTE SHADER_WRITE -> FRAGMENT SHADER_READ.
    auto barriers = collect_buffer_barriers(cmd, write, frag_read, ext_buf.get());
    bool has_frag_sync = false;
    for (const auto& b : barriers)
    {
        if ((b.src_stages & RHI_PIPELINE_STAGE_COMPUTE) != 0 &&
            (b.src_access & RHI_ACCESS_SHADER_WRITE) != 0 &&
            (b.dst_stages & RHI_PIPELINE_STAGE_FRAGMENT) != 0 &&
            (b.dst_access & RHI_ACCESS_SHADER_READ) != 0)
        {
            has_frag_sync = true;
        }
    }
    CHECK(has_frag_sync);
}

TEST_CASE("render_graph: multi-stage consecutive texture reads after write preserve RAW sync", "[graphics][render_graph][sync]")
{
    null_rhi_context ctx;
    auto& cmd = *ctx.command;
    auto ext_tex = create_test_texture(make_texture_desc());

    render_graph graph("MultiStageReadRAW_Texture");
    rdg_texture* tex = graph.add_texture("Tex", ext_tex.get(), RHI_TEXTURE_LAYOUT_UNDEFINED);

    add_recorded_pass(graph, cmd, "ComputeWrite", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_texture_uav(tex, RHI_PIPELINE_STAGE_COMPUTE);
    });
    add_recorded_pass(graph, cmd, "ComputeRead", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_texture_srv(tex, RHI_PIPELINE_STAGE_COMPUTE);
    });
    add_recorded_pass(graph, cmd, "FragmentRead", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_texture_srv(tex, RHI_PIPELINE_STAGE_FRAGMENT);
    });

    graph.compile();
    graph.record(&cmd);

    std::size_t write = find_pass(cmd, "ComputeWrite");
    std::size_t frag_read = find_pass(cmd, "FragmentRead");

    auto barriers = collect_texture_barriers(cmd, write, frag_read, ext_tex.get());
    bool has_frag_sync = false;
    for (const auto& b : barriers)
    {
        if ((b.src_stages & RHI_PIPELINE_STAGE_COMPUTE) != 0 &&
            (b.src_access & RHI_ACCESS_SHADER_WRITE) != 0 &&
            (b.dst_stages & RHI_PIPELINE_STAGE_FRAGMENT) != 0 &&
            (b.dst_access & RHI_ACCESS_SHADER_READ) != 0)
        {
            has_frag_sync = true;
        }
    }
    CHECK(has_frag_sync);
}

TEST_CASE("render_graph: write after multi-stage consecutive reads waits for all reader stages", "[graphics][render_graph][sync]")
{
    null_rhi_context ctx;
    auto& cmd = *ctx.command;
    auto ext_buf = create_test_buffer(1024, RHI_BUFFER_STORAGE);

    render_graph graph("MultiStageReadWAR_Buffer");
    rdg_buffer* buf = graph.add_buffer("Buf", ext_buf.get());

    add_recorded_pass(graph, cmd, "ComputeRead", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_buffer_srv(buf, RHI_PIPELINE_STAGE_COMPUTE);
    });
    add_recorded_pass(graph, cmd, "FragmentRead", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_buffer_srv(buf, RHI_PIPELINE_STAGE_FRAGMENT);
    });
    add_recorded_pass(graph, cmd, "ComputeWrite", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_buffer_uav(buf, RHI_PIPELINE_STAGE_COMPUTE);
    });

    graph.compile();
    graph.record(&cmd);

    std::size_t frag_read = find_pass(cmd, "FragmentRead");
    std::size_t write = find_pass(cmd, "ComputeWrite");

    auto barriers = collect_buffer_barriers(cmd, frag_read, write, ext_buf.get());
    rhi_pipeline_stage_flags synced_src_stages = RHI_PIPELINE_STAGE_NONE;
    for (const auto& b : barriers)
    {
        if ((b.dst_stages & RHI_PIPELINE_STAGE_COMPUTE) != 0 &&
            (b.dst_access & RHI_ACCESS_SHADER_WRITE) != 0)
        {
            synced_src_stages |= b.src_stages;
        }
    }
    // Both earlier reader stages must be waited on before ComputeWrite begins.
    CHECK((synced_src_stages & RHI_PIPELINE_STAGE_COMPUTE) != 0);
    CHECK((synced_src_stages & RHI_PIPELINE_STAGE_FRAGMENT) != 0);
}

TEST_CASE("render_graph: external buffer initial and final states emit boundary barriers", "[graphics][render_graph][sync]")
{
    null_rhi_context ctx;
    auto& cmd = *ctx.command;
    auto shared_rw_buf = create_test_buffer(1024, RHI_BUFFER_STORAGE);
    auto shared_ro_buf = create_test_buffer(1024, RHI_BUFFER_STORAGE);
    auto unsynced_buf = create_test_buffer(1024, RHI_BUFFER_STORAGE);

    render_graph graph("ExternalBufferSync");

    constexpr rdg_buffer_state handoff = {.stages = RHI_PIPELINE_STAGE_END};

    // Case A: cross-graph shared buffer written in this graph (e.g. VSM LRU / physical page table).
    rdg_buffer* rw_buf = graph.add_buffer("SharedRW", shared_rw_buf.get(), handoff, handoff);
    // Case B: cross-graph shared buffer only read in this graph (e.g. shading_pass reading VSM).
    rdg_buffer* ro_buf = graph.add_buffer("SharedRO", shared_ro_buf.get(), handoff, handoff);
    // Case C: read-only buffer with no external sync states requested.
    rdg_buffer* plain_buf = graph.add_buffer("Plain", unsynced_buf.get());

    add_recorded_pass(graph, cmd, "UseBuffers", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_buffer_uav(rw_buf, RHI_PIPELINE_STAGE_COMPUTE);
        pass.add_buffer_srv(ro_buf, RHI_PIPELINE_STAGE_COMPUTE);
        pass.add_buffer_srv(plain_buf, RHI_PIPELINE_STAGE_COMPUTE);
    });

    graph.compile();
    graph.record(&cmd);

    std::size_t use = find_pass(cmd, "UseBuffers");
    REQUIRE(use < cmd.get_records().size());

    // SharedRW: entry END -> COMPUTE (WRITE), exit COMPUTE (WRITE) -> END
    auto rw_in = collect_buffer_barriers(cmd, 0, use, shared_rw_buf.get());
    REQUIRE(rw_in.size() == 1);
    CHECK(rw_in[0].src_stages == RHI_PIPELINE_STAGE_END);
    CHECK((rw_in[0].dst_stages & RHI_PIPELINE_STAGE_COMPUTE) != 0);
    CHECK((rw_in[0].dst_access & RHI_ACCESS_SHADER_WRITE) != 0);

    auto rw_out = collect_buffer_barriers(cmd, use, cmd.get_records().size(), shared_rw_buf.get());
    REQUIRE(rw_out.size() == 1);
    CHECK((rw_out[0].src_stages & RHI_PIPELINE_STAGE_COMPUTE) != 0);
    CHECK((rw_out[0].src_access & RHI_ACCESS_SHADER_WRITE) != 0);
    CHECK(rw_out[0].dst_stages == RHI_PIPELINE_STAGE_END);

    // SharedRO: entry END -> COMPUTE (READ) for RAW, exit COMPUTE -> END for WAR
    auto ro_in = collect_buffer_barriers(cmd, 0, use, shared_ro_buf.get());
    REQUIRE(ro_in.size() == 1);
    CHECK(ro_in[0].src_stages == RHI_PIPELINE_STAGE_END);
    CHECK((ro_in[0].dst_stages & RHI_PIPELINE_STAGE_COMPUTE) != 0);
    CHECK((ro_in[0].dst_access & RHI_ACCESS_SHADER_READ) != 0);

    auto ro_out = collect_buffer_barriers(cmd, use, cmd.get_records().size(), shared_ro_buf.get());
    REQUIRE(ro_out.size() == 1);
    CHECK((ro_out[0].src_stages & RHI_PIPELINE_STAGE_COMPUTE) != 0);
    CHECK(ro_out[0].dst_stages == RHI_PIPELINE_STAGE_END);

    // Plain buffer with default empty states emits no boundary barriers.
    CHECK(collect_buffer_barriers(cmd, 0, cmd.get_records().size(), unsynced_buf.get()).empty());
}

TEST_CASE("render_graph: external texture with unchanged layout still emits entry and exit sync on reads", "[graphics][render_graph][sync]")
{
    null_rhi_context ctx;
    auto& cmd = *ctx.command;
    auto shadow_map = create_test_texture(make_texture_desc(
        1024,
        1024,
        RHI_TEXTURE_STORAGE | RHI_TEXTURE_SHADER_RESOURCE));

    render_graph graph("ExternalTextureReadSync");

    constexpr rdg_texture_state handoff_general = {
        .layout = RHI_TEXTURE_LAYOUT_GENERAL,
        .stages = RHI_PIPELINE_STAGE_END,
        .access = RHI_ACCESS_NONE,
    };

    // Mirrors VSM physical shadow map: GENERAL in, read in GENERAL (or written then read in
    // GENERAL), GENERAL out to the next camera's graph.
    rdg_texture* tex =
        graph.add_texture("VSMShadowMap", shadow_map.get(), handoff_general, handoff_general);

    add_recorded_pass(graph, cmd, "ReadGeneral", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_texture(
            tex,
            RHI_PIPELINE_STAGE_COMPUTE,
            RHI_ACCESS_SHADER_READ,
            RHI_TEXTURE_LAYOUT_GENERAL);
    });

    graph.compile();
    graph.record(&cmd);

    std::size_t read = find_pass(cmd, "ReadGeneral");
    REQUIRE(read < cmd.get_records().size());

    auto in_barriers = collect_texture_barriers(cmd, 0, read, shadow_map.get());
    REQUIRE(in_barriers.size() == 1);
    CHECK(in_barriers[0].src_stages == RHI_PIPELINE_STAGE_END);
    CHECK((in_barriers[0].dst_stages & RHI_PIPELINE_STAGE_COMPUTE) != 0);
    CHECK((in_barriers[0].dst_access & RHI_ACCESS_SHADER_READ) != 0);
    CHECK(in_barriers[0].src_layout == RHI_TEXTURE_LAYOUT_GENERAL);
    CHECK(in_barriers[0].dst_layout == RHI_TEXTURE_LAYOUT_GENERAL);

    auto out_barriers =
        collect_texture_barriers(cmd, read, cmd.get_records().size(), shadow_map.get());
    REQUIRE(out_barriers.size() == 1);
    CHECK((out_barriers[0].src_stages & RHI_PIPELINE_STAGE_COMPUTE) != 0);
    CHECK(out_barriers[0].dst_stages == RHI_PIPELINE_STAGE_END);
    CHECK(out_barriers[0].src_layout == RHI_TEXTURE_LAYOUT_GENERAL);
    CHECK(out_barriers[0].dst_layout == RHI_TEXTURE_LAYOUT_GENERAL);
}

TEST_CASE("render_graph: unused external resources emit no barriers", "[graphics][render_graph][sync]")
{
    null_rhi_context ctx;
    auto& cmd = *ctx.command;
    auto unused_tex = create_test_texture(make_texture_desc());
    auto unused_buf = create_test_buffer(256, RHI_BUFFER_STORAGE);
    auto used_buf = create_test_buffer(256, RHI_BUFFER_STORAGE);

    render_graph graph("UnusedExternal");

    graph.add_texture(
        "UnusedTex",
        unused_tex.get(),
        {.layout = RHI_TEXTURE_LAYOUT_GENERAL, .stages = RHI_PIPELINE_STAGE_END},
        {.layout = RHI_TEXTURE_LAYOUT_SHADER_RESOURCE, .stages = RHI_PIPELINE_STAGE_END});
    graph.add_buffer(
        "UnusedBuf",
        unused_buf.get(),
        {.stages = RHI_PIPELINE_STAGE_END},
        {.stages = RHI_PIPELINE_STAGE_END});

    rdg_buffer* used = graph.add_buffer("UsedBuf", used_buf.get());
    add_recorded_pass(graph, cmd, "RealPass", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_buffer_uav(used, RHI_PIPELINE_STAGE_COMPUTE);
    });

    graph.compile();
    graph.record(&cmd);

    CHECK(collect_texture_barriers(cmd, 0, cmd.get_records().size(), unused_tex.get()).empty());
    CHECK(collect_buffer_barriers(cmd, 0, cmd.get_records().size(), unused_buf.get()).empty());
}

TEST_CASE("render_graph: barrier src_access only carries write access bits", "[graphics][render_graph][sync]")
{
    null_rhi_context ctx;
    auto& cmd = *ctx.command;
    auto ext_buf = create_test_buffer(512, RHI_BUFFER_STORAGE);
    auto ext_tex = create_test_texture(make_texture_desc());

    render_graph graph("SrcAccessWriteOnly");
    rdg_buffer* buf = graph.add_buffer("Buf", ext_buf.get());
    rdg_texture* tex = graph.add_texture("Tex", ext_tex.get(), RHI_TEXTURE_LAYOUT_UNDEFINED);

    add_recorded_pass(graph, cmd, "WriteUAV", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_buffer_uav(buf, RHI_PIPELINE_STAGE_COMPUTE);
        pass.add_texture_uav(tex, RHI_PIPELINE_STAGE_COMPUTE);
    });
    add_recorded_pass(graph, cmd, "ReadSRV", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_buffer_srv(buf, RHI_PIPELINE_STAGE_COMPUTE);
        pass.add_texture_srv(tex, RHI_PIPELINE_STAGE_COMPUTE);
    });

    graph.compile();
    graph.record(&cmd);

    std::size_t write = find_pass(cmd, "WriteUAV");
    std::size_t read = find_pass(cmd, "ReadSRV");

    auto buf_barriers = collect_buffer_barriers(cmd, write, read, ext_buf.get());
    REQUIRE(buf_barriers.size() == 1);
    CHECK((buf_barriers[0].src_access & RHI_ACCESS_SHADER_WRITE) != 0);
    CHECK((buf_barriers[0].src_access & k_read_only_access_mask) == 0);

    auto tex_barriers = collect_texture_barriers(cmd, write, read, ext_tex.get());
    REQUIRE(tex_barriers.size() == 1);
    CHECK((tex_barriers[0].src_access & RHI_ACCESS_SHADER_WRITE) != 0);
    CHECK((tex_barriers[0].src_access & k_read_only_access_mask) == 0);
}

TEST_CASE("render_graph: raster attachment barrier waits for all prior reader stages", "[graphics][render_graph][sync]")
{
    null_rhi_context ctx;
    auto& cmd = *ctx.command;
    auto ext_tex = create_test_texture(make_texture_desc());

    render_graph graph("RasterAfterMultiRead");
    rdg_texture* tex = graph.add_texture(
        "Tex",
        ext_tex.get(),
        RHI_TEXTURE_LAYOUT_SHADER_RESOURCE,
        RHI_TEXTURE_LAYOUT_SHADER_RESOURCE);

    add_recorded_pass(graph, cmd, "ComputeRead", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_texture_srv(tex, RHI_PIPELINE_STAGE_COMPUTE);
    });
    add_recorded_pass(graph, cmd, "FragmentRead", RDG_PASS_COMPUTE, [&](rdg_pass& pass)
    {
        pass.add_texture_srv(tex, RHI_PIPELINE_STAGE_FRAGMENT);
    });
    add_recorded_pass(graph, cmd, "DrawRTV", RDG_PASS_RASTER, [&](rdg_pass& pass)
    {
        pass.add_render_target(tex, RHI_ATTACHMENT_LOAD_OP_CLEAR, RHI_ATTACHMENT_STORE_OP_STORE);
    });

    graph.compile();
    graph.record(&cmd);

    auto renderings = collect_renderings(cmd);
    REQUIRE(renderings.size() == 1);

    const auto& span = renderings[0];
    std::size_t frag_read = find_pass(cmd, "FragmentRead");
    std::size_t draw = find_pass(cmd, "DrawRTV");

    REQUIRE(frag_read < span.begin_index);
    REQUIRE(span.begin_index < draw);
    REQUIRE(draw < span.end_index);

    REQUIRE(span.record.color_attachments.size() == 1);
    CHECK(span.record.color_attachments[0].rtv == ext_tex->get_rtv());
    CHECK(span.record.color_attachments[0].load_op == RHI_ATTACHMENT_LOAD_OP_CLEAR);
    CHECK(span.record.color_attachments[0].store_op == RHI_ATTACHMENT_STORE_OP_STORE);
    CHECK_FALSE(span.record.depth_attachment.has_value());

    // Pre-rendering barrier must wait for all accumulated prior reader stages and transition layout.
    auto before = collect_texture_barriers(cmd, frag_read, span.begin_index, ext_tex.get());
    REQUIRE(before.size() == 1);
    CHECK(before[0].src_layout == RHI_TEXTURE_LAYOUT_SHADER_RESOURCE);
    CHECK(before[0].dst_layout == RHI_TEXTURE_LAYOUT_RENDER_TARGET);
    CHECK((before[0].src_stages & RHI_PIPELINE_STAGE_COMPUTE) != 0);
    CHECK((before[0].src_stages & RHI_PIPELINE_STAGE_FRAGMENT) != 0);
    CHECK(before[0].src_access == RHI_ACCESS_NONE);
    CHECK((before[0].dst_stages & RHI_PIPELINE_STAGE_COLOR_OUTPUT) != 0);
    CHECK((before[0].dst_access & RHI_ACCESS_COLOR_WRITE) != 0);

    CHECK(collect_texture_barriers(cmd, span.begin_index, span.end_index, ext_tex.get()).empty());

    // Post-rendering barrier transitions attachment back to the requested final layout.
    auto after =
        collect_texture_barriers(cmd, span.end_index, cmd.get_records().size(), ext_tex.get());
    REQUIRE(after.size() == 1);
    CHECK(after[0].src_layout == RHI_TEXTURE_LAYOUT_RENDER_TARGET);
    CHECK(after[0].dst_layout == RHI_TEXTURE_LAYOUT_SHADER_RESOURCE);
    CHECK((after[0].src_stages & RHI_PIPELINE_STAGE_COLOR_OUTPUT) != 0);
    CHECK((after[0].src_access & RHI_ACCESS_COLOR_WRITE) != 0);
}
} // namespace violet::test
