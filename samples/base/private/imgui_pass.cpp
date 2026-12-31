#include "sample/imgui_pass.hpp"
#include <imgui.h>

namespace violet
{
namespace
{
struct imgui_vs : public shader_vs
{
    static constexpr std::string_view path = "assets/shaders/imgui.hlsl";

    static constexpr input_layout inputs = {
        {.name = "position", .format = RHI_FORMAT_R32G32_FLOAT},
        {.name = "uv", .format = RHI_FORMAT_R32G32_FLOAT},
        {.name = "color", .format = RHI_FORMAT_R32_UINT},
    };

    static constexpr parameter parameter = {
        {
            .type = RHI_PARAMETER_BINDING_TYPE_UNIFORM,
            .stages = RHI_SHADER_STAGE_VERTEX | RHI_SHADER_STAGE_FRAGMENT,
            .size = sizeof(imgui_pass::draw_constant),
        },
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
        {.space = 1, .desc = parameter},
    };
};

struct imgui_fs : public shader_fs
{
    static constexpr std::string_view path = "assets/shaders/imgui.hlsl";

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
        {.space = 1, .desc = imgui_vs::parameter},
    };
};
} // namespace

imgui_pass::imgui_pass()
{
    static constexpr std::size_t max_vertex_count = 16ull * 1024;
    static constexpr std::size_t max_index_count = 32ull * 1024;

    auto& device = render_device::instance();
    m_geometries.resize(device.get_frame_resource_count());

    for (auto& geometry : m_geometries)
    {
        geometry.position = device.create_buffer(
            "ImGui Positions",
            {
                .size = sizeof(vec2f) * max_vertex_count,
                .flags = RHI_BUFFER_VERTEX | RHI_BUFFER_HOST_VISIBLE,
            });
        geometry.uv = device.create_buffer(
            "Imgui UVs",
            {
                .size = sizeof(vec2f) * max_vertex_count,
                .flags = RHI_BUFFER_VERTEX | RHI_BUFFER_HOST_VISIBLE,
            });
        geometry.color = device.create_buffer(
            "Imgui Colors",
            {
                .size = sizeof(std::uint32_t) * max_vertex_count,
                .flags = RHI_BUFFER_VERTEX | RHI_BUFFER_HOST_VISIBLE,
            });
        geometry.index = device.create_buffer(
            "Imgui Indexes",
            {
                .size = sizeof(std::uint32_t) * max_index_count,
                .flags = RHI_BUFFER_INDEX | RHI_BUFFER_HOST_VISIBLE,
            });
    }
}

void imgui_pass::add(render_graph& graph, const render_context& context, const parameter& parameter)
{
    update_vertex();

    struct pass_data
    {
        rhi_parameter* imgui_parameter;
    };

    graph.add_pass<pass_data>(
        "ImGUI",
        RDG_PASS_RASTER,
        [&](pass_data& data, rdg_pass& pass)
        {
            pass.add_render_target(parameter.render_target, RHI_ATTACHMENT_LOAD_OP_LOAD);

            data.imgui_parameter = pass.add_parameter(imgui_vs::parameter);
            data.imgui_parameter->set_uniform(0, &m_constant, sizeof(draw_constant));
        },
        [&context, this](const pass_data& data, rdg_command& command)
        {
            command.set_viewport(context.get_viewport());
            command.set_scissor(context.get_scissor_rects());

            auto& device = render_device::instance();
            auto& geometry = m_geometries[device.get_frame_resource_index()];

            rdg_raster_pipeline pipeline = {
                .vertex_shader = device.get_shader<imgui_vs>(),
                .fragment_shader = device.get_shader<imgui_fs>(),
                .blend_state = device.get_blend_state<blend_state::attachment<
                    true,
                    RHI_BLEND_FACTOR_SRC_ALPHA,
                    RHI_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
                    RHI_BLEND_OP_ADD,
                    RHI_BLEND_FACTOR_ONE,
                    RHI_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
                    RHI_BLEND_OP_ADD>>(),
            };

            command.set_pipeline(pipeline);
            command.set_parameter(0, device.get_bindless_parameter());
            command.set_parameter(1, data.imgui_parameter);

            std::vector<rhi_buffer*> vertex_buffers = {
                geometry.position.get(),
                geometry.uv.get(),
                geometry.color.get(),
            };
            command.set_vertex_buffers(vertex_buffers);
            command.set_index_buffer(geometry.index.get(), sizeof(std::uint32_t));

            for (std::size_t i = 0; i < m_draw_calls.size(); ++i)
            {
                const auto& draw_call = m_draw_calls[i];

                command.set_scissor(std::span(&draw_call.scissor, 1));
                command.draw_indexed(
                    draw_call.index_offset,
                    draw_call.index_count,
                    draw_call.vertex_offset,
                    static_cast<std::uint32_t>(i),
                    1);
            }
        });
}

void imgui_pass::update_vertex()
{
    auto& device = render_device::instance();
    auto& geometry = m_geometries[device.get_frame_resource_index()];

    const auto* data = ImGui::GetDrawData();

    std::size_t vertex_counter = 0;
    std::size_t index_counter = 0;

    m_draw_calls.clear();

    float l = data->DisplayPos.x;
    float r = data->DisplayPos.x + data->DisplaySize.x;
    float t = data->DisplayPos.y;
    float b = data->DisplayPos.y + data->DisplaySize.y;

    m_constant.mvp = {
        vec4f{2.0f / (r - l), 0.0f, 0.0f, 0.0f},
        vec4f{0.0f, 2.0f / (t - b), 0.0f, 0.0f},
        vec4f{0.0f, 0.0f, 0.5f, 0.0f},
        vec4f{(r + l) / (l - r), (t + b) / (b - t), 0.5f, 1.0f}};

    ImVec2 clip_off = data->DisplayPos;

    auto* position = static_cast<vec2f*>(geometry.position->get_buffer_pointer());
    auto* uv = static_cast<vec2f*>(geometry.uv->get_buffer_pointer());
    auto* color = static_cast<std::uint32_t*>(geometry.color->get_buffer_pointer());
    auto* index = static_cast<std::uint32_t*>(geometry.index->get_buffer_pointer());

    for (int i = 0; i < data->CmdListsCount; ++i)
    {
        const auto* list = data->CmdLists[i];

        for (int j = 0; j < list->VtxBuffer.Size; ++j)
        {
            *position = {list->VtxBuffer[j].pos.x, list->VtxBuffer[j].pos.y};
            ++position;

            *uv = {list->VtxBuffer[j].uv.x, list->VtxBuffer[j].uv.y};
            ++uv;

            *color = list->VtxBuffer[j].col;
            ++color;
        }

        for (int j = 0; j < list->IdxBuffer.Size; ++j)
        {
            *index = list->IdxBuffer[j];
            ++index;
        }

        for (int j = 0; j < list->CmdBuffer.Size; ++j)
        {
            const auto& command = list->CmdBuffer[j];

            draw_call draw_call = {
                .vertex_offset = static_cast<std::uint32_t>(command.VtxOffset + vertex_counter),
                .index_offset = static_cast<std::uint32_t>(command.IdxOffset + index_counter),
                .index_count = command.ElemCount,
            };

            ImVec2 clip_min(command.ClipRect.x - clip_off.x, command.ClipRect.y - clip_off.y);
            ImVec2 clip_max(command.ClipRect.z - clip_off.x, command.ClipRect.w - clip_off.y);
            if (clip_max.x <= clip_min.x || clip_max.y <= clip_min.y)
            {
                continue;
            }

            if (m_draw_calls.size() > 64)
            {
                break;
            }

            m_constant.textures[m_draw_calls.size()] =
                static_cast<std::uint32_t>(command.GetTexID());

            // Apply Scissor/clipping rectangle
            draw_call.scissor = {
                .offset_x = static_cast<std::uint32_t>(clip_min.x),
                .offset_y = static_cast<std::uint32_t>(clip_min.y),
                .width = static_cast<std::uint32_t>(clip_max.x - clip_min.x),
                .height = static_cast<std::uint32_t>(clip_max.y - clip_min.y),
            };
            m_draw_calls.push_back(draw_call);
        }

        vertex_counter += list->VtxBuffer.Size;
        index_counter += list->IdxBuffer.Size;
    }
}
} // namespace violet