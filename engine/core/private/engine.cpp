#include "core/engine.hpp"
#include "common/log.hpp"
#include "engine_context.hpp"
#include <algorithm>
#include <fstream>
#include <ranges>
#include <string_view>

namespace violet
{
namespace
{
template <std::uint32_t FPS>
class frame_rater
{
public:
    frame_rater()
        : m_time_between_frames(1),
          m_time_point(std::chrono::steady_clock::now())
    {
    }

    void sleep()
    {
        m_time_point += m_time_between_frames;
        std::this_thread::sleep_until(m_time_point);
    }

private:
    using sleep_duration = std::chrono::duration<double, std::ratio<1, FPS>>;
    using sleep_time_point = std::chrono::time_point<std::chrono::steady_clock, sleep_duration>;

    sleep_duration m_time_between_frames;
    sleep_time_point m_time_point;
};

#ifndef NDEBUG
constexpr std::string_view build_config_section = "debug";
#else
constexpr std::string_view build_config_section = "release";
#endif

void merge_dictionary(dictionary& target, const dictionary& source)
{
    for (const auto& item : source.items())
    {
        auto iter = target.find(item.key());
        if (iter != target.end() && iter->is_object() && item.value().is_object())
        {
            merge_dictionary(*iter, item.value());
        }
        else
        {
            target[item.key()] = item.value();
        }
    }
}

void resolve_build_config(dictionary& config)
{
    if (!config.is_object())
    {
        return;
    }

    for (const auto& item : config.items())
    {
        if (item.value().is_object())
        {
            resolve_build_config(item.value());
        }
    }

    dictionary selected;
    bool has_selected = false;

    for (const std::string_view section : {"release", "debug"})
    {
        const std::string name(section);

        auto iter = config.find(name);
        if (iter == config.end() || !iter->is_object())
        {
            continue;
        }

        if (section == build_config_section)
        {
            selected = std::move(*iter);
            has_selected = true;
        }

        config.erase(iter);
    }

    if (has_selected)
    {
        merge_dictionary(config, selected);
    }
}
} // namespace

system::system(std::string_view name) noexcept
    : m_name(name),
      m_context(nullptr)
{
}

system* system::get_system(std::size_t index)
{
    return m_context->get_system(index);
}

timer& system::get_timer()
{
    return m_context->get_timer();
}

world& system::get_world()
{
    return m_context->get_world();
}

task_graph& system::get_task_graph() noexcept
{
    return m_context->get_task_graph();
}

application::application(std::string_view config_path)
{
    std::vector<std::string> config_files;
    config_files.emplace_back("assets/config/default.json");
    config_files.emplace_back(config_path);

    for (const auto& file : config_files)
    {
        std::ifstream fin(file);
        if (!fin.is_open())
        {
            log::error("[engine] config file not found: {}.", file);
            continue;
        }

        dictionary json;
        fin >> json;

        resolve_build_config(json);

        for (const auto& [key, value] : json.items())
        {
            m_config[key].update(value, true);
        }
        fin.close();
    }

    m_context = std::make_unique<engine_context>();

    auto& scheduler = task_scheduler::instance();
    scheduler.run(m_config["engine"]["task_thread_count"]);
}

application::~application() = default;

void application::run()
{
    if (!m_exit)
    {
        return;
    }

    m_exit = false;

    frame_rater<60> frame_rater;
    timer& time = m_context->get_timer();
    time.tick(timer::point::FRAME_START);
    time.tick(timer::point::FRAME_END);

    auto& scheduler = task_scheduler::instance();

    auto& world = m_context->get_world();

    auto& graph = m_context->get_task_graph();
    graph.print();

    while (!m_exit)
    {
        time.tick(timer::point::FRAME_START);

        graph.execute_sync(scheduler);

        world.add_version();

        time.tick(timer::point::FRAME_END);

        // frame_rater.sleep();
    }

    scheduler.stop();
    world.clear();

    // shutdown
    std::ranges::for_each(
        std::ranges::reverse_view(m_systems),
        [](auto& system)
        {
            log::info("[engine] system shutdown: {}.", system->get_name());
            system->shutdown();
            system = nullptr;
        });
}

void application::exit()
{
    m_exit = true;
}

void application::install(std::size_t index, std::unique_ptr<system>&& system)
{
    system->m_context = m_context.get();
    system->install_required(*this);

    if (!system->initialize(m_config[system->get_name().data()]))
    {
        throw std::runtime_error(system->get_name() + " initialize failed.");
    }

    m_context->set_system(index, system.get());
    log::info("[engine] {} installed successfully.", system->get_name());

    auto* system_ptr = system.get();
    m_systems.push_back(std::move(system));

    system_ptr->install_owned(*this);
}

void application::uninstall(std::size_t index)
{
    auto* system = m_context->get_system(index);
    if (system)
    {
        system->shutdown();
        m_context->set_system(index, nullptr);

        for (auto iter = m_systems.begin(); iter != m_systems.end(); ++iter)
        {
            if ((*iter).get() == system)
            {
                m_systems.erase(iter);
                break;
            }
        }

        log::info("[engine] {} uninstalled successfully.", system->get_name());
    }
    else
    {
        log::warn("[engine] {} is not installed.", system->get_name());
    }
}

bool application::has_system(std::size_t index) const noexcept
{
    return m_context->has_system(index);
}
} // namespace violet