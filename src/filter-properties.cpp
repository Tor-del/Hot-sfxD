#include "filter.hpp"

#include <obs-module.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <bit>
#include <new>
#include <utility>

namespace hot_sfx {

struct PreviewControls {
    Filter &filter;
    OBSSourceAutoRelease source;
    OBSData settings;
};

const EffectSlot *visible_effect(const Filter &filter) {
    if (!obs_source_enabled(filter.source))
        return nullptr;
    const auto *slot = active_effect(filter).slot;
    return slot && slot->processor->is_active() ? slot : nullptr;
}

namespace {

thread_local PreviewControls *preview_to_replace = nullptr;

std::string status_text(const Filter *filter) {
    const auto *slot = filter ? visible_effect(*filter) : nullptr;
    return std::string(obs_module_text("ActiveEffect")) + " — " +
           obs_module_text(slot ? slot->definition->name : "PermanentEffect.Off");
}

struct StatusRefresh {
    Filter &filter;
    OBSWeakSourceAutoRelease source;
};

void refresh_status_on_ui(void *data) {
    std::unique_ptr<StatusRefresh> request(static_cast<StatusRefresh *>(data));
    OBSSourceAutoRelease source = obs_weak_source_get_source(request->source);
    if (!source)
        return;

    auto &filter = request->filter;
    filter.status_refresh_pending.store(false);
    if (filter.open_properties.load() != 0) {
        PreviewControls *preview = nullptr;
        {
            std::lock_guard lock(filter.preview_mutex);
            preview = filter.preview_owner;
        }
        auto *previous = std::exchange(preview_to_replace, preview);
        obs_source_update_properties(source);
        preview_to_replace = previous;
    }
}

void queue_status_on_ui(void *data) { obs_queue_task(OBS_TASK_UI, refresh_status_on_ui, data, false); }

} // namespace

void queue_status_refresh(Filter &filter) {
    if (filter.open_properties.load() == 0)
        return;

    if (!obs_in_task_thread(OBS_TASK_UI)) {
#ifdef _WIN32
        if (!GetModuleHandleW(L"obs-frontend-api.dll"))
#endif
            return;
    }
    if (filter.status_refresh_pending.exchange(true))
        return;

    auto *request = new (std::nothrow) StatusRefresh{filter, obs_source_get_weak_source(filter.source)};
    if (!request) {
        filter.status_refresh_pending.store(false);
        return;
    }
    // Leave the current editor callback before asking OBS to rebuild its controls.
    obs_queue_task(OBS_TASK_DESTROY, queue_status_on_ui, request, false);
}

void save(void *data, obs_data_t *settings) {
    obs_data_unset_user_value(settings, dry_preview_key);
    for (const auto &slot : static_cast<Filter *>(data)->slots)
        obs_data_unset_user_value(settings, slot.preview_key.c_str());
}

void save_project() {
#ifdef _WIN32
    const auto module = GetModuleHandleW(L"obs-frontend-api.dll");
    if (module) {
        const auto address = GetProcAddress(module, "obs_frontend_save");
        using FrontendSave = void (*)();
        if (address) {
            const auto save_project = std::bit_cast<FrontendSave>(address);
            save_project();
        }
    }
#endif
}

namespace {

void clear_preview_selection(Filter &filter) {
    if (!filter.preview_owner)
        return;

    auto *slot = filter.preview_slot;
    obs_data_set_default_bool(filter.preview_owner->settings,
                              slot ? slot->preview_key.c_str() : dry_preview_key, false);
    if (slot)
        slot->preview_order.store(0);
    else
        filter.dry_preview.store(false);
    filter.preview_slot = nullptr;
    filter.preview_owner = nullptr;
}

} // namespace

bool stop_preview(Filter &filter, obs_source_t *parent) {
    clear_preview_selection(filter);
    if (!std::exchange(filter.started_monitoring, false) || !parent ||
        !obs_source_get_monitoring_enabled(parent))
        return false;

    obs_source_set_monitoring_enabled(parent, false);
    return true;
}

namespace {

void close_preview_controls(void *data) {
    std::unique_ptr<PreviewControls> controls(static_cast<PreviewControls *>(data));
    auto &filter = controls->filter;
    OBSSourceAutoRelease parent;
    bool restored = false;
    {
        std::lock_guard lock(filter.preview_mutex);
        if (filter.preview_owner == controls.get()) {
            parent = obs_weak_source_get_source(filter.parent);
            restored = stop_preview(filter, parent);
        }
    }
    filter.open_properties.fetch_sub(1);
    // The properties window can queue a save before it destroys its controls.
    if (restored)
        save_project();
}

bool preview_modified(void *data, obs_properties_t *props, obs_property_t *property, obs_data_t *settings) {
    auto *slot = static_cast<EffectSlot *>(data);
    const auto *key = obs_property_name(property);
    if (!obs_data_has_user_value(settings, key))
        return false;

    const bool checked = obs_data_get_bool(settings, key);
    // OBS gives a checkbox a user value on click. Keep the visible state as a
    // session default so it does not become a persisted source setting.
    obs_data_unset_user_value(settings, key);
    auto &controls = *static_cast<PreviewControls *>(obs_properties_get_param(props));
    auto &filter = controls.filter;
    OBSSourceAutoRelease parent;
    bool refresh = false;
    bool restored = false;
    {
        std::lock_guard lock(filter.preview_mutex);
        parent = obs_weak_source_get_source(filter.parent);
        if (checked && parent && obs_source_enabled(filter.source)) {
            refresh = filter.preview_owner && filter.preview_slot != slot;
            clear_preview_selection(filter);
            controls.settings = settings;
            if (!obs_source_get_monitoring_enabled(parent)) {
                obs_source_set_monitoring_enabled(parent, true);
                filter.started_monitoring = true;
            }
            filter.preview_slot = slot;
            filter.preview_owner = &controls;
            obs_data_set_default_bool(settings, key, true);
            if (slot)
                slot->preview_order.store(++filter.press_counter);
            else
                filter.dry_preview.store(true);
        } else {
            refresh = checked;
            if (filter.preview_owner && filter.preview_slot == slot)
                restored = stop_preview(filter, parent);
        }
    }
    if (restored)
        save_project();
    auto *status = obs_properties_get(props, active_effect_key);
    const auto text = status_text(&filter);
    if (text != obs_property_description(status)) {
        obs_property_set_description(status, text.c_str());
        refresh = true;
    }
    return refresh;
}

} // namespace

obs_properties_t *properties(void *data) {
    auto *props = obs_properties_create();
    auto *filter = static_cast<Filter *>(data);
    obs_properties_add_text(props, active_effect_key, status_text(filter).c_str(), OBS_TEXT_INFO);
    auto *mode = obs_properties_add_list(props, hotkey_mode_key, obs_module_text("HotkeyMode"),
                                         OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
    obs_property_list_add_string(mode, obs_module_text("HotkeyMode.Hold"), hold_mode);
    obs_property_list_add_string(mode, obs_module_text("HotkeyMode.Toggle"), toggle_mode);
    auto *permanent = obs_properties_add_list(props, permanent_effect_key, obs_module_text("PermanentEffect"),
                                              OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
    obs_property_list_add_string(permanent, obs_module_text("PermanentEffect.Off"), "");
    for (const auto &effect : effects)
        obs_property_list_add_string(permanent, obs_module_text(effect.name), effect.id);
    obs_properties_add_bool(props, radio_monitor_key, obs_module_text("RadioMonitor"));

    PreviewControls *controls = nullptr;
    if (filter) {
        OBSSourceAutoRelease source = obs_source_get_ref(filter->source);
        if (source) {
            controls = new (std::nothrow) PreviewControls{*filter, std::move(source), {}};
            if (controls) {
                filter->open_properties.fetch_add(1);
                obs_properties_set_param(props, controls, close_preview_controls);
                std::lock_guard lock(filter->preview_mutex);
                // OBS constructs the replacement before destroying the previous list.
                if (preview_to_replace && filter->preview_owner == preview_to_replace) {
                    controls->settings = preview_to_replace->settings;
                    filter->preview_owner = controls;
                }
            }
        }
    }
    if (controls) {
        auto *dry = obs_properties_add_bool(props, dry_preview_key, obs_module_text("DryPreview"));
        obs_property_set_modified_callback2(dry, preview_modified, nullptr);
    }
    for (std::size_t i = 0; i < effects.size(); ++i) {
        const auto &effect = effects[i];
        auto *group = obs_properties_create();
        effect.properties(group);
        if (controls) {
            auto &slot = filter->slots[i];
            auto *preview =
                obs_properties_add_bool(group, slot.preview_key.c_str(), obs_module_text("Preview"));
            obs_property_set_modified_callback2(preview, preview_modified, &slot);
        }
        obs_properties_add_group(props, effect.id, obs_module_text(effect.name), OBS_GROUP_NORMAL, group);
    }
    return props;
}

} // namespace hot_sfx
