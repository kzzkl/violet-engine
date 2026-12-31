#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace violet
{
class frame_stats
{
public:
    struct config
    {
        std::size_t max_samples{8192};
        double fps_window_seconds{1.0};
        double stats_window_seconds{10.0};
        double refresh_interval_seconds{0.25};
    };

    struct snapshot
    {
        // Short rolling window (e.g., last 1.0s): exact frame_count / elapsed_seconds.
        float fps{0.0f};
        float frame_time_ms{0.0f};

        // Most recently recorded single frame duration.
        float last_frame_time_ms{0.0f};

        // Statistical rolling window (e.g., last 10.0s, bounded by ring buffer capacity).
        float avg_fps{0.0f};
        float avg_frame_time_ms{0.0f};

        float low_1_percent_fps{0.0f};
        float low_1_percent_frame_time_ms{0.0f};

        float low_0_1_percent_fps{0.0f};
        float low_0_1_percent_frame_time_ms{0.0f};

        float min_fps{0.0f};
        float max_fps{0.0f};
        float min_frame_time_ms{0.0f};
        float max_frame_time_ms{0.0f};

        std::uint32_t sample_count{0};
        float window_duration_seconds{0.0f};
        std::uint64_t total_frames{0};
    };

    frame_stats();
    explicit frame_stats(const config& cfg);

    void push_frame(double frame_time_ms);
    void reset();
    void refresh();

    void set_paused(bool paused);

    bool is_paused() const noexcept
    {
        return m_paused;
    }

    void set_fps_window_seconds(double seconds);
    double get_fps_window_seconds() const noexcept
    {
        return m_fps_window_seconds;
    }

    void set_stats_window_seconds(double seconds);
    double get_stats_window_seconds() const noexcept
    {
        return m_stats_window_seconds;
    }

    void set_refresh_interval_seconds(double seconds);
    double get_refresh_interval_seconds() const noexcept
    {
        return m_refresh_interval_seconds;
    }

    const snapshot& get_snapshot() const noexcept
    {
        return m_snapshot;
    }

    bool has_data() const noexcept
    {
        return m_sample_count > 0;
    }

    std::size_t get_history_count() const noexcept
    {
        return m_sample_count;
    }

    std::size_t get_history_capacity() const noexcept
    {
        return m_samples.size();
    }

    // Copies up to destination.size() most recent frame times (ms) in chronological order
    // (oldest at index 0, newest at index count - 1).
    std::size_t copy_recent_frame_times(std::span<float> destination) const noexcept;

private:
    float get_sample_from_newest(std::size_t offset_from_newest) const noexcept;
    void recompute_snapshot();

    std::vector<float> m_samples;
    std::vector<float> m_scratch;

    std::size_t m_write_index{0};
    std::size_t m_sample_count{0};
    std::uint64_t m_total_frames{0};

    double m_fps_window_seconds{1.0};
    double m_stats_window_seconds{10.0};
    double m_refresh_interval_seconds{0.25};
    double m_time_since_refresh_ms{0.0};

    bool m_paused{false};
    bool m_has_snapshot{false};

    snapshot m_snapshot{};
};
} // namespace violet
