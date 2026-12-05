#pragma once

#include "audio-effect.hpp"
#include "radio-cue.hpp"
#include "radio-monitor.hpp"

#include <obs.hpp>

#include <array>
#include <atomic>
#include <mutex>
#include <string>

namespace hot_sfx {

inline constexpr auto source_id = "hot_sfxd";
inline constexpr auto display_name = "Hot sfxD";
inline constexpr auto active_effect_key = "active_effect";
inline constexpr auto dry_preview_key = "dry.preview";
inline constexpr auto hotkey_mode_key = "hotkey_mode";
inline constexpr auto permanent_effect_key = "permanent_effect";
inline constexpr auto radio_monitor_key = "radio_monitor";
inline constexpr auto hold_mode = "hold";
inline constexpr auto toggle_mode = "toggle";
inline constexpr auto no_effect = effect_count;
inline constexpr auto use_permanent_effect = no_effect + 1;

struct Filter;
struct PreviewControls;

struct EffectSlot {
    Filter *filter = nullptr;
    const EffectDefinition *definition = nullptr;
    std::unique_ptr<AudioEffect> processor;
    std::string preview_key;
    obs_hotkey_id hotkey = OBS_INVALID_HOTKEY_ID;
    std::atomic<bool> key_down{false};
    std::atomic<bool> radio_enabled{false};
    std::atomic<std::uint64_t> press_order{0};
    std::atomic<std::uint64_t> preview_order{0};
};

struct Filter {
    explicit Filter(std::uint32_t rate) : sample_rate(rate), radio(rate) {}

    obs_source_t *source;
    std::uint32_t sample_rate;
    std::size_t channels;
    RadioCue radio;
    RadioMonitor radio_monitor;
    const EffectSlot *radio_owner = nullptr;
    std::array<EffectSlot, effect_count> slots;
    std::atomic<bool> toggle_hotkeys{false};
    std::atomic<std::size_t> permanent_effect{no_effect};
    std::atomic<std::size_t> toggled_effect{use_permanent_effect};
    std::atomic<std::uint64_t> press_counter{0};
    // These track the last selection and packet seen by the audio callback.
    std::uint64_t active_press = 0;
    const EffectSlot *active_slot = nullptr;
    std::uint64_t next_timestamp = 0;
    std::atomic<bool> reset_pending{false};
    std::atomic<unsigned> open_properties{0};
    std::atomic<bool> status_refresh_pending{false};
    std::mutex preview_mutex;
    OBSWeakSourceAutoRelease parent;
    PreviewControls *preview_owner = nullptr;
    EffectSlot *preview_slot = nullptr;
    std::atomic<bool> dry_preview{false};
    bool started_monitoring = false;
};

struct ActiveEffect {
    const EffectSlot *slot = nullptr;
    std::uint64_t press = 0;
    bool dry_preview = false;
};

ActiveEffect active_effect(const Filter &filter);
const EffectSlot *visible_effect(const Filter &filter);
void queue_status_refresh(Filter &filter);
void save_project();
bool stop_preview(Filter &filter, obs_source_t *parent);
void save(void *data, obs_data_t *settings);
obs_properties_t *properties(void *data);
void register_filter();

} // namespace hot_sfx
