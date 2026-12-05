#include "graphics/geometries/plane_geometry.hpp"

namespace violet
{
plane_geometry::plane_geometry(
    float width,
    float height,
    std::size_t width_segments,
    std::size_t height_segments)
{
    // https://github.com/mrdoob/three.js/blob/dev/src/geometries/PlaneGeometry.js

    const float width_half = width / 2;
    const float height_half = height / 2;

    const std::size_t grid_x = width_segments;
    const std::size_t grid_y = height_segments;

    const int grid_x1 = static_cast<int>(grid_x + 1);
    const int grid_y1 = static_cast<int>(grid_y + 1);

    const float segment_width = width / static_cast<float>(grid_x);
    const float segment_height = height / static_cast<float>(grid_y);

    std::vector<vec3f> positions;
    std::vector<vec3f> normals;
    std::vector<vec4f> tangents;
    std::vector<vec2f> uvs;
    std::vector<std::uint32_t> indexes;

    for (int i = 0; i < grid_y1; ++i)
    {
        const float y = (static_cast<float>(i) * segment_height) - height_half;

        for (int j = 0; j < grid_x1; ++j)
        {
            const float x = (static_cast<float>(j) * segment_width) - width_half;

            positions.emplace_back(x, -y, 0.0f);
            normals.emplace_back(0.0f, 0.0f, 1.0f);
            tangents.emplace_back(1.0f, 0.0f, 0.0f, 1.0f);

            vec2f uv;
            uv.x = static_cast<float>(j) / static_cast<float>(grid_x);
            uv.y = 1.0f - (static_cast<float>(i) / static_cast<float>(grid_y));
            uvs.push_back(uv);
        }
    }

    for (int iy = 0; iy < grid_y; iy++)
    {
        for (int ix = 0; ix < grid_x; ix++)
        {
            const std::uint32_t a = ix + (grid_x1 * iy);
            const std::uint32_t b = ix + (grid_x1 * (iy + 1));
            const std::uint32_t c = (ix + 1) + (grid_x1 * (iy + 1));
            const std::uint32_t d = (ix + 1) + (grid_x1 * iy);

            indexes.push_back(a);
            indexes.push_back(d);
            indexes.push_back(b);

            indexes.push_back(b);
            indexes.push_back(d);
            indexes.push_back(c);
        }
    }

    geometry_builder builder;
    builder.set_positions(positions)
        .set_normals(normals)
        .set_tangents(tangents)
        .set_uvs(uvs)
        .set_indexes(indexes)
        .add_section({
            .index_count = static_cast<std::uint32_t>(indexes.size()),
        });

    initialize(builder);
}
} // namespace violet