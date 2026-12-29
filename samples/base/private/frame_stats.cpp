#include "sample/frame_stats.hpp"
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

namespace violet
{
frame_stats::frame_stats()
    : frame_stats(config{})
{
}

frame_stats::frame_stats(const config& cfg)
    : m_samples(std::max<std::size_t>(cfg.max_samples, 1)),
      m_fps_window_seconds(std::max(cfg.fps_window_seconds, 0.05)),
      m_stats_window_seconds(std::max(cfg.stats_window_seconds, 0.1)),
      m_refresh_interval_seconds(std::max(cfg.refresh_interval_seconds, 0.0))
{
    m_scratch.reserve(m_samples.size());
}

void frame_stats::push_frame(double frame_time_ms)
{
    if (m_paused || !std::isfinite(frame_time_ms) || frame_time_ms <= 0.0)
    {
        return;
    }

    m_samples[m_write_index] = static_cast<float>(frame_time_ms);
    m_write_index = (m_write_index + 1) % m_samples.size();
    if (m_sample_count < m_samples.size())
    {
        ++m_sample_count;
    }

    ++m_total_frames;
    m_time_since_refresh_ms += frame_time_ms;

    if (!m_has_snapshot || m_refresh_interval_seconds <= 0.0 ||
        m_time_since_refresh_ms >= m_refresh_interval_seconds * 1000.0)
    {
        recompute_snapshot();
        m_time_since_refresh_ms = 0.0;
    }
}

void frame_stats::reset()
{
    m_write_index = 0;
    m_sample_count = 0;
    m_total_frames = 0;
    m_time_since_refresh_ms = 0.0;
    m_has_snapshot = false;
    m_snapshot = {};
}

void frame_stats::refresh()
{
    recompute_snapshot();
    m_time_since_refresh_ms = 0.0;
}

void frame_stats::set_paused(bool paused)
{
    if (m_paused == paused)
    {
        return;
    }

    m_paused = paused;
    if (m_paused && m_sample_count > 0)
    {
        recompute_snapshot();
        m_time_since_refresh_ms = 0.0;
    }
}

void frame_stats::set_fps_window_seconds(double seconds)
{
    m_fps_window_seconds = std::max(seconds, 0.05);
    if (m_sample_count > 0)
    {
        recompute_snapshot();
    }
}

void frame_stats::set_stats_window_seconds(double seconds)
{
    m_stats_window_seconds = std::max(seconds, 0.1);
    if (m_sample_count > 0)
    {
        recompute_snapshot();
    }
}

void frame_stats::set_refresh_interval_seconds(double seconds)
{
    m_refresh_interval_seconds = std::max(seconds, 0.0);
}

std::size_t frame_stats::copy_recent_frame_times(std::span<float> destination) const noexcept
{
    const std::size_t count = std::min(destination.size(), m_sample_count);
    if (count == 0)
    {
        return 0;
    }

    const std::size_t capacity = m_samples.size();
    const std::size_t start = (m_write_index + capacity - count) % capacity;

    const std::size_t first_chunk = std::min(count, capacity - start);
    std::copy_n(m_samples.data() + start, first_chunk, destination.data());

    const std::size_t second_chunk = count - first_chunk;
    if (second_chunk > 0)
    {
        std::copy_n(m_samples.data(), second_chunk, destination.data() + first_chunk);
    }

    return count;
}

float frame_stats::get_sample_from_newest(std::size_t offset_from_newest) const noexcept
{
    const std::size_t capacity = m_samples.size();
    const std::size_t index = (m_write_index + capacity - 1 - offset_from_newest) % capacity;
    return m_samples[index];
}

void frame_stats::recompute_snapshot()
{
    m_snapshot = {};
    m_snapshot.total_frames = m_total_frames;

    if (m_sample_count == 0)
    {
        m_has_snapshot = false;
        return;
    }

    m_snapshot.last_frame_time_ms = get_sample_from_newest(0);

    // 1. Live short-window FPS & frame time: harmonic mean (total_frames / total_time).
    const double fps_window_ms = m_fps_window_seconds * 1000.0;
    double fps_sum_ms = 0.0;
    std::size_t fps_count = 0;

    for (std::size_t i = 0; i < m_sample_count; ++i)
    {
        const double dt_ms = static_cast<double>(get_sample_from_newest(i));
        fps_sum_ms += dt_ms;
        ++fps_count;

        if (fps_sum_ms >= fps_window_ms)
        {
            break;
        }
    }

    if (fps_count > 0 && fps_sum_ms > 0.0)
    {
        const double avg_ms = fps_sum_ms / static_cast<double>(fps_count);
        m_snapshot.frame_time_ms = static_cast<float>(avg_ms);
        m_snapshot.fps = static_cast<float>(1000.0 / avg_ms);
    }

    // 2. Collect all frames inside the statistical rolling window.
    const double stats_window_ms = m_stats_window_seconds * 1000.0;
    double stats_sum_ms = 0.0;
    float min_ms = std::numeric_limits<float>::max();
    float max_ms = 0.0f;

    m_scratch.clear();
    for (std::size_t i = 0; i < m_sample_count; ++i)
    {
        const float dt_ms = get_sample_from_newest(i);
        m_scratch.push_back(dt_ms);
        stats_sum_ms += static_cast<double>(dt_ms);
        min_ms = std::min(min_ms, dt_ms);
        max_ms = std::max(max_ms, dt_ms);

        if (stats_sum_ms >= stats_window_ms)
        {
            break;
        }
    }

    const std::size_t n = m_scratch.size();
    if (n == 0 || stats_sum_ms <= 0.0)
    {
        m_has_snapshot = false;
        return;
    }

    const double avg_ms = stats_sum_ms / static_cast<double>(n);
    m_snapshot.avg_frame_time_ms = static_cast<float>(avg_ms);
    m_snapshot.avg_fps = static_cast<float>(1000.0 / avg_ms);
    m_snapshot.min_frame_time_ms = min_ms;
    m_snapshot.max_frame_time_ms = max_ms;
    m_snapshot.min_fps =
        max_ms > 0.0f ? static_cast<float>(1000.0 / static_cast<double>(max_ms)) : 0.0f;
    m_snapshot.max_fps =
        min_ms > 0.0f ? static_cast<float>(1000.0 / static_cast<double>(min_ms)) : 0.0f;
    m_snapshot.sample_count = static_cast<std::uint32_t>(n);
    m_snapshot.window_duration_seconds = static_cast<float>(stats_sum_ms * 0.001);

    // 3. 1% Low and 0.1% Low: mean frame time of the slowest 1% / 0.1% frames.
    // Partial selection + sort on only the slowest ~1% tail keeps cost O(N).
    const double low_1_target = std::max(1.0, static_cast<double>(n) / 100.0);
    const std::size_t top_count =
        std::min(n, static_cast<std::size_t>(std::ceil(low_1_target)) + 1);

    if (top_count < n)
    {
        std::nth_element(
            m_scratch.begin(),
            m_scratch.begin() + static_cast<std::ptrdiff_t>(top_count),
            m_scratch.end(),
            std::greater<float>{});
    }

    std::sort(
        m_scratch.begin(),
        m_scratch.begin() + static_cast<std::ptrdiff_t>(top_count),
        std::greater<float>{});

    auto compute_slowest_tail_mean_ms = [&](double divisor) -> double
    {
        const double target_count = std::max(1.0, static_cast<double>(n) / divisor);
        const std::size_t full_count = static_cast<std::size_t>(std::floor(target_count));
        const double remainder = target_count - static_cast<double>(full_count);

        double sum = 0.0;
        for (std::size_t i = 0; i < full_count; ++i)
        {
            sum += static_cast<double>(m_scratch[i]);
        }

        if (remainder > 0.0 && full_count < n)
        {
            sum += remainder * static_cast<double>(m_scratch[full_count]);
        }

        return sum / target_count;
    };

    const double low_1_ms = compute_slowest_tail_mean_ms(100.0);
    const double low_0_1_ms = compute_slowest_tail_mean_ms(1000.0);

    m_snapshot.low_1_percent_frame_time_ms = static_cast<float>(low_1_ms);
    m_snapshot.low_1_percent_fps = low_1_ms > 0.0 ? static_cast<float>(1000.0 / low_1_ms) : 0.0f;
    m_snapshot.low_0_1_percent_frame_time_ms = static_cast<float>(low_0_1_ms);
    m_snapshot.low_0_1_percent_fps =
        low_0_1_ms > 0.0 ? static_cast<float>(1000.0 / low_0_1_ms) : 0.0f;

    m_has_snapshot = true;
}
} // namespace violet
