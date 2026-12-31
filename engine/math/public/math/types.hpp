#pragma once

#include "math/simd.hpp"
#include <concepts>
#include <cstddef>
#include <initializer_list>

namespace violet
{
template <typename T>
struct vec2
{
    using value_type = T;
    using self_type = vec2<T>;

    value_type x;
    value_type y;

    constexpr vec2(value_type v = static_cast<value_type>(0))
        : x(v),
          y(v)
    {
    }

    constexpr vec2(value_type x, value_type y)
        : x(x),
          y(y)
    {
    }

    [[nodiscard]] value_type& operator[](std::size_t index)
    {
        return (&x)[index];
    }

    [[nodiscard]] value_type operator[](std::size_t index) const
    {
        return (&x)[index];
    }

    [[nodiscard]] bool operator==(const self_type& other) const noexcept
    {
        return x == other.x && y == other.y;
    }

    [[nodiscard]] vec2 operator-() const noexcept
    {
        return {-x, -y};
    }

    template <typename U>
    operator vec2<U>() const noexcept
    {
        return {static_cast<U>(x), static_cast<U>(y)};
    }
};

template <typename T>
struct vec3
{
    using value_type = T;
    using self_type = vec3<T>;

    value_type x;
    value_type y;
    value_type z;

    constexpr vec3(value_type v = static_cast<value_type>(0))
        : x(v),
          y(v),
          z(v)
    {
    }

    constexpr vec3(value_type x, value_type y, value_type z)
        : x(x),
          y(y),
          z(z)
    {
    }

    [[nodiscard]] value_type& operator[](std::size_t index)
    {
        return (&x)[index];
    }

    [[nodiscard]] const value_type& operator[](std::size_t index) const
    {
        return (&x)[index];
    }

    [[nodiscard]] bool operator==(const self_type& other) const noexcept
    {
        return x == other.x && y == other.y && z == other.z;
    }

    [[nodiscard]] vec3 operator-() const noexcept
    {
        return {-x, -y, -z};
    }

    operator vec2<T>() const noexcept
    {
        return {x, y};
    }

    template <typename U>
    operator vec3<U>() const noexcept
    {
        return {static_cast<U>(x), static_cast<U>(y), static_cast<U>(z)};
    }
};

template <typename T>
struct vec4
{
    using value_type = T;
    using self_type = vec4<T>;

    value_type x;
    value_type y;
    value_type z;
    value_type w;

    constexpr vec4(value_type v = static_cast<value_type>(0))
        : x(v),
          y(v),
          z(v),
          w(v)
    {
    }

    constexpr vec4(value_type x, value_type y, value_type z, value_type w)
        : x(x),
          y(y),
          z(z),
          w(w)
    {
    }

    [[nodiscard]] value_type& operator[](std::size_t index)
    {
        return (&x)[index];
    }

    [[nodiscard]] const value_type& operator[](std::size_t index) const
    {
        return (&x)[index];
    }

    [[nodiscard]] bool operator==(const self_type& other) const noexcept
    {
        return x == other.x && y == other.y && z == other.z && w == other.w;
    }

    [[nodiscard]] vec4 operator-() const noexcept
    {
        return {-x, -y, -z, -w};
    }

    operator vec2<T>() const noexcept
    {
        return {x, y};
    }

    operator vec3<T>() const noexcept
    {
        return {x, y, z};
    }

    template <typename U>
    operator vec4<U>() const noexcept
    {
        return {static_cast<U>(x), static_cast<U>(y), static_cast<U>(z), static_cast<U>(w)};
    }
};

using vec2f = vec2<float>;
using vec3f = vec3<float>;
using vec4f = vec4<float>;

using vec2i = vec2<std::int32_t>;
using vec3i = vec3<std::int32_t>;
using vec4i = vec4<std::int32_t>;

using vec2u = vec2<std::uint32_t>;
using vec3u = vec3<std::uint32_t>;
using vec4u = vec4<std::uint32_t>;

template <>
struct vec4<simd>
{
    using value_type = float;

    vec4() noexcept = default;

    vec4(__m128 v) noexcept
        : m_v(v)
    {
    }

    operator __m128() const noexcept
    {
        return m_v;
    }

private:
    __m128 m_v;
};
using vec4f_simd = vec4<simd>;

template <typename T>
concept is_vec2 = requires(T v) {
    { vec2{v} } -> std::same_as<T>;
};

template <typename T>
concept is_vec3 = requires(T v) {
    { vec3{v} } -> std::same_as<T>;
};

template <typename T>
concept is_vec4 = requires(T v) {
    { vec4{v} } -> std::same_as<T>;
};

template <typename T>
struct mat3x3
{
    using value_type = T;
    using row_type = vec3<T>;

    row_type row[3];

    mat3x3()
        : row{}
    {
    }

    mat3x3(value_type value)
        : row{
              {value, 0, 0},
              {0, value, 0},
              {0, 0, value},
          }
    {
    }

    mat3x3(const std::initializer_list<row_type>& rows)
    {
        std::size_t i = 0;
        for (auto& r : rows)
        {
            row[i++] = r;
        }
    }

    [[nodiscard]] row_type& operator[](std::size_t index)
    {
        return row[index];
    }

    [[nodiscard]] const row_type& operator[](std::size_t index) const
    {
        return row[index];
    }

    [[nodiscard]] bool operator==(const mat3x3& other) const noexcept
    {
        return row[0] == other.row[0] && row[1] == other.row[1] && row[2] == other.row[2];
    }
};

template <typename T>
using mat3 = mat3x3<T>;
using mat3x3f = mat3x3<float>;
using mat3f = mat3x3f;

template <typename T>
struct mat4x4
{
    using value_type = T;
    using row_type = vec4<T>;

    row_type row[4];

    constexpr mat4x4()
        : row{}
    {
    }

    constexpr mat4x4(value_type value)
        : row{
              {value, 0, 0, 0},
              {0, value, 0, 0},
              {0, 0, value, 0},
              {0, 0, 0, value},
          }
    {
    }

    constexpr mat4x4(row_type r0, row_type r1, row_type r2, row_type r3)
        : row{r0, r1, r2, r3}
    {
    }

    [[nodiscard]] row_type& operator[](std::size_t index)
    {
        return row[index];
    }

    [[nodiscard]] const row_type& operator[](std::size_t index) const
    {
        return row[index];
    }

    [[nodiscard]] bool operator==(const mat4x4& other) const noexcept
    {
        return row[0] == other.row[0] && row[1] == other.row[1] && row[2] == other.row[2] &&
               row[3] == other.row[3];
    }
};

template <>
struct mat4x4<simd>
{
    using value_type = float;
    using row_type = vec4f_simd;

    row_type row[4];

    [[nodiscard]] row_type& operator[](std::size_t index)
    {
        return row[index];
    }

    [[nodiscard]] const row_type& operator[](std::size_t index) const
    {
        return row[index];
    }
};

template <typename T>
using mat4 = mat4x4<T>;
using mat4x4f = mat4x4<float>;
using mat4x4f_simd = mat4x4<simd>;
using mat4f = mat4x4f;
using mat4f_simd = mat4x4f_simd;

struct mat3x4f_gpu
{
    vec4f c[3];

    mat3x4f_gpu() = default;
    mat3x4f_gpu(const mat4x4f& m) noexcept
    {
        c[0] = {m[0][0], m[1][0], m[2][0], m[3][0]};
        c[1] = {m[0][1], m[1][1], m[2][1], m[3][1]};
        c[2] = {m[0][2], m[1][2], m[2][2], m[3][2]};
    }
};

namespace math
{
[[nodiscard]] static inline vec4f_simd load(vec2f v) noexcept
{
    return _mm_castpd_ps(_mm_load_sd(reinterpret_cast<const double*>(&v[0])));
}

[[nodiscard]] static inline vec4f_simd load(const vec3f& v) noexcept
{
    __m128 x = _mm_load_ss(&v[0]);
    __m128 y = _mm_load_ss(&v[1]);
    __m128 z = _mm_load_ss(&v[2]);
    __m128 xy = _mm_unpacklo_ps(x, y);
    return _mm_movelh_ps(xy, z);
}

[[nodiscard]] static inline vec4f_simd load(const vec3f& v, float w) noexcept
{
    __m128 t1 = _mm_load_ss(&v[0]);
    __m128 t2 = _mm_load_ss(&v[1]);
    __m128 t3 = _mm_load_ss(&v[2]);
    __m128 t4 = _mm_load_ss(&w);
    t1 = _mm_unpacklo_ps(t1, t2);
    t3 = _mm_unpacklo_ps(t3, t4);
    return _mm_movelh_ps(t1, t3);
}

[[nodiscard]] static inline vec4f_simd load(const vec4f& v) noexcept
{
    return _mm_loadu_ps(&v[0]);
}

[[nodiscard]] static inline mat4f_simd load(const mat4f& m) noexcept
{
    return {math::load(m[0]), math::load(m[1]), math::load(m[2]), math::load(m[3])};
}

static inline void store(vec4f_simd src, vec2f& dst) noexcept
{
    _mm_store_sd(reinterpret_cast<double*>(&dst[0]), _mm_castps_pd(src));
}

static inline void store(vec4f_simd src, vec3f& dst) noexcept
{
    __m128 y = simd::replicate<1>(src);
    __m128 z = simd::replicate<2>(src);

    _mm_store_ss(&dst.x, src);
    _mm_store_ss(&dst.y, y);
    _mm_store_ss(&dst.z, z);
}

static inline void store(vec4f_simd src, vec4f& dst) noexcept
{
    _mm_storeu_ps(&dst[0], src);
}

static inline void store(mat4f_simd src, mat4f& dst) noexcept
{
    math::store(src[0], dst[0]);
    math::store(src[1], dst[1]);
    math::store(src[2], dst[2]);
    math::store(src[3], dst[3]);
}
} // namespace math
} // namespace violet