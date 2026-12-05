#include "filter.hpp"

#include <obs-module.h>

#include <algorithm>
#include <new>
#include <string_view>
#include <utility>

namespace hot_sfx {
namespace {

std::size_t base_effect_index(const Filter &filter, std::size_t permanent) {
    const auto toggled = filter.toggled_effect.load();
    return toggled == use_permanent_effect ? permanent : toggled;
}

} // namespace

ActiveEffect active_effect(const Filter &filter) {
    if (filter.dry_preview.load())
        return {.dry_preview = true};

    const auto selected = base_effect_index(filter, filter.permanent_effect.load());
    const EffectSlot *base = selected == no_effect ? nullptr : &filter.slots[selected];
    ActiveEffect active{base};
    for (const auto &slot : filter.slots) {
        const auto order = std::max(slot.press_order.load(), slot.preview_order.load());
        if (order > active.press)
            active = {&slot, order};
    }
    if (active.slot == base)
        active.press = 0;
    return active;
}

namespace {

const char *name(void *) { return display_name; }

void defaults(obs_data_t *settings) {
    obs_data_set_default_string(settings, hotkey_mode_key, hold_mode);
    obs_data_set_default_string(settings, permanent_effect_key, "");
    obs_data_set_default_bool(settings, radio_monitor_key, false);
    for (const auto &effect : effects)
        effect.defaults(settings);
}

void update(void *data, obs_data_t *settings) {
    auto &filter = *static_cast<Filter *>(data);
    filter.radio_monitor.set_enabled(obs_data_get_bool(settings, radio_monitor_key));
    const auto *before = filter.open_properties.load() != 0 ? visible_effect(filter) : nullptr;
    const bool toggle = std::string_view(obs_data_get_string(settings, hotkey_mode_key)) == toggle_mode;
    const bool mode_changed = filter.toggle_hotkeys.exchange(toggle) != toggle;
    if (mode_changed) {
        for (auto &slot : filter.slots)
            slot.press_order.store(0);
    }

    const std::string_view selection = obs_data_get_string(settings, permanent_effect_key);
    auto permanent = no_effect;
    for (std::size_t i = 0; i < filter.slots.size(); ++i) {
        auto &slot = filter.slots[i];
        if (selection == slot.definition->id)
            permanent = i;
        slot.processor->update(settings);
        const auto *radio_key = slot.definition->radio_cue_key;
        slot.radio_enabled.store(radio_key && obs_data_get_bool(settings, radio_key));
    }
    if (filter.permanent_effect.exchange(permanent) != permanent || mode_changed)
        filter.toggled_effect.store(use_permanent_effect);
    if (filter.open_properties.load() != 0 && before != visible_effect(filter))
        queue_status_refresh(filter);
}

void hotkey_changed(void *data, obs_hotkey_id, obs_hotkey_t *, bool pressed) {
    auto &slot = *static_cast<EffectSlot *>(data);
    auto &filter = *slot.filter;
    const bool show_status = filter.open_properties.load() != 0;
    const auto *before = show_status ? visible_effect(filter) : nullptr;
    if (!pressed) {
        slot.key_down.store(false);
        slot.press_order.store(0);
    } else if (!slot.key_down.exchange(true)) {
        if (filter.toggle_hotkeys.load()) {
            const auto index = static_cast<std::size_t>(&slot - filter.slots.data());
            const auto permanent = filter.permanent_effect.load();
            const auto active = base_effect_index(filter, permanent);
            auto next = index;
            if (index == active)
                next = index == permanent ? no_effect : use_permanent_effect;
            filter.toggled_effect.store(next);
        } else {
            slot.press_order.store(++filter.press_counter);
        }
    }
    if (show_status && before != visible_effect(filter))
        queue_status_refresh(filter);
}

std::string hotkey_description(const EffectSlot &slot) {
    return std::string(obs_module_text(slot.definition->name)) + " (" +
           obs_source_get_name(slot.filter->source) + ")";
}

void renamed(void *data, calldata_t *) {
    for (const auto &slot : static_cast<Filter *>(data)->slots) {
        if (slot.hotkey != OBS_INVALID_HOTKEY_ID)
            obs_hotkey_set_description(slot.hotkey, hotkey_description(slot).c_str());
    }
}

void attached(void *data, obs_source_t *parent) {
    auto &filter = *static_cast<Filter *>(data);
    {
        std::lock_guard lock(filter.preview_mutex);
        filter.parent = obs_source_get_weak_source(parent);
    }
    const auto prefix = std::string(source_id) + "." + obs_source_get_uuid(filter.source) + ".";
    for (auto &slot : filter.slots) {
        const auto key = prefix + slot.definition->id;
        slot.hotkey = obs_hotkey_register_source(parent, key.c_str(), hotkey_description(slot).c_str(),
                                                 hotkey_changed, &slot);
    }
}

void detached(void *data, obs_source_t *parent) {
    auto &filter = *static_cast<Filter *>(data);
    {
        std::lock_guard lock(filter.preview_mutex);
        stop_preview(filter, parent);
        filter.parent = nullptr;
    }
    for (auto &slot : filter.slots) {
        obs_hotkey_unregister(slot.hotkey);
        slot.hotkey = OBS_INVALID_HOTKEY_ID;
        slot.key_down.store(false);
        slot.press_order.store(0);
        slot.preview_order.store(0);
    }
    filter.toggled_effect.store(use_permanent_effect);
    filter.reset_pending.store(true);
}

void enabled(void *data, calldata_t *event) {
    auto &filter = *static_cast<Filter *>(data);
    filter.reset_pending.store(true);
    if (!calldata_bool(event, "enabled")) {
        OBSSourceAutoRelease parent;
        bool restored = false;
        {
            std::lock_guard lock(filter.preview_mutex);
            if (filter.preview_owner) {
                parent = obs_weak_source_get_source(filter.parent);
                restored = stop_preview(filter, parent);
            }
        }
        if (restored)
            save_project();
    }
    queue_status_refresh(filter);
}

void *create(obs_data_t *settings, obs_source_t *source) {
    obs_audio_info info{};
    if (!obs_get_audio_info(&info) || info.samples_per_sec == 0)
        return nullptr;

    try {
        auto filter = std::make_unique<Filter>(info.samples_per_sec);
        filter->source = source;
        filter->channels = std::min<std::size_t>(get_audio_channels(info.speakers), MAX_AUDIO_CHANNELS);
        for (std::size_t i = 0; i < effects.size(); ++i) {
            auto &slot = filter->slots[i];
            slot.filter = filter.get();
            slot.definition = &effects[i];
            slot.preview_key = std::string(slot.definition->id) + ".preview";
            slot.processor = slot.definition->create(filter->sample_rate);
            if (!slot.processor)
                return nullptr;
        }
        save(filter.get(), settings);
        update(filter.get(), settings);
        auto *signals = obs_source_get_signal_handler(source);
        signal_handler_connect(signals, "rename", renamed, filter.get());
        signal_handler_connect(signals, "enable", enabled, filter.get());
        return filter.release();
    } catch (const std::bad_alloc &) {
        return nullptr;
    }
}

void destroy(void *data) {
    auto *filter = static_cast<Filter *>(data);
    auto *signals = obs_source_get_signal_handler(filter->source);
    signal_handler_disconnect(signals, "rename", renamed, filter);
    signal_handler_disconnect(signals, "enable", enabled, filter);
    detached(filter, nullptr);
    delete filter;
}

obs_audio_data *process(void *data, obs_audio_data *audio) {
    auto &filter = *static_cast<Filter *>(data);
    const auto [active, newest_press, dry_preview] = active_effect(filter);
    const auto *previous = filter.active_slot;
    const bool switched = previous != active || filter.active_press != newest_press;
    filter.active_slot = active;
    filter.active_press = newest_press;

    const auto expected = filter.next_timestamp;
    const auto stamp = audio->timestamp;
    const auto drift = expected > stamp ? expected - stamp : stamp - expected;
    const bool reset = filter.reset_pending.exchange(false);
    const bool discontinuity = expected && stamp && drift > 100'000'000;
    filter.next_timestamp = stamp ? stamp + 1'000'000'000ull * audio->frames / filter.sample_rate : 0;

    const auto has_radio = [](const EffectSlot *slot) {
        return slot && slot->radio_enabled.load() && slot->processor->is_active();
    };
    if (dry_preview || reset || discontinuity || (filter.radio_owner && !has_radio(filter.radio_owner))) {
        filter.radio.stop();
        filter.radio_owner = nullptr;
    }

    if (!dry_preview && active != previous) {
        // A switch between two radio effects uses the same cue for both edges.
        auto *cue_owner = has_radio(active) ? active : nullptr;
        if (!cue_owner && !reset && has_radio(previous))
            cue_owner = previous;
        if (cue_owner) {
            filter.radio.trigger();
            filter.radio_owner = cue_owner;
        }
    }
    if (!active && !filter.radio.playing())
        return audio;

    std::array<float *, MAX_AUDIO_CHANNELS> planes{};
    for (std::size_t i = 0; i < filter.channels; ++i)
        planes[i] = reinterpret_cast<float *>(audio->data[i]);
    if (active)
        active->processor->process(planes.data(), filter.channels, audio->frames,
                                   reset || switched || discontinuity);
    filter.radio_monitor.mix(filter.radio, obs_filter_get_parent(filter.source), planes.data(),
                             filter.channels, *audio, filter.sample_rate);
    return audio;
}

} // namespace

void register_filter() {
    obs_source_info info{};
    info.id = source_id;
    info.type = OBS_SOURCE_TYPE_FILTER;
    info.output_flags = OBS_SOURCE_AUDIO;
    info.get_name = name;
    info.get_defaults = defaults;
    info.get_properties = properties;
    info.save = save;
    info.create = create;
    info.destroy = destroy;
    info.update = update;
    info.filter_audio = process;
    info.filter_add = attached;
    info.filter_remove = detached;
    obs_register_source(&info);
}

} // namespace hot_sfx
