// SPDX-License-Identifier: GPL-2.0-or-later
#include <obs.h>
#include <util/platform.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <numbers>
#include <string_view>
#include <vector>

namespace {

void check(bool condition, const char *description) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", description);
        std::exit(EXIT_FAILURE);
    }
}

void capture(void *data, obs_source_t *, const audio_data *audio, bool) {
    auto &output = *static_cast<std::vector<float> *>(data);
    const auto *samples = reinterpret_cast<const float *>(audio->data[0]);
    output.insert(output.end(), samples, samples + audio->frames);
}

obs_hotkey_id find_hotkey(std::string_view suffix) {
    struct Lookup {
        std::string_view suffix;
        obs_hotkey_id id = OBS_INVALID_HOTKEY_ID;
    } lookup{suffix};
    obs_enum_hotkeys(
        [](void *data, obs_hotkey_id id, obs_hotkey_t *key) {
            auto &lookup = *static_cast<Lookup *>(data);
            if (!std::string_view(obs_hotkey_get_name(key)).ends_with(lookup.suffix))
                return true;
            lookup.id = id;
            return false;
        },
        &lookup);
    return lookup.id;
}

obs_source_t *find_radio_monitor() {
    obs_source_t *monitor = nullptr;
    obs_enum_all_sources(
        [](void *data, obs_source_t *source) {
            if (std::string_view(obs_source_get_id(source)) != "hot_sfxd_radio_monitor")
                return true;
            *static_cast<obs_source_t **>(data) = obs_source_get_ref(source);
            return false;
        },
        &monitor);
    return monitor;
}

struct Signal {
    std::uint32_t rate;
    std::uint64_t position = 0;
    std::uint64_t start = os_gettime_ns();
    std::vector<float> output;
    bool silent = false;

    float sample(std::uint64_t n) const {
        if (silent)
            return 0.0f;
        const double phase = 2.0 * std::numbers::pi * static_cast<double>(n) / rate;
        return static_cast<float>(0.03 * (std::sin(100 * phase) + std::sin(1600 * phase)));
    }

    bool send(obs_source_t *source, int blocks = 24) {
        output.clear();
        const auto first = position;
        obs_source_add_audio_capture_callback(source, capture, &output);
        std::array<float, 1024> input{};
        for (int block = 0; block < blocks; ++block) {
            for (std::size_t n = 0; n < input.size(); ++n)
                input[n] = sample(position + n);
            obs_source_audio audio{};
            audio.data[0] = reinterpret_cast<const uint8_t *>(input.data());
            audio.frames = static_cast<std::uint32_t>(input.size());
            audio.speakers = SPEAKERS_MONO;
            audio.samples_per_sec = rate;
            audio.format = AUDIO_FORMAT_FLOAT_PLANAR;
            audio.timestamp = start + position * 1'000'000'000ull / rate;
            obs_source_output_audio(source, &audio);
            position += input.size();
        }
        obs_source_remove_audio_capture_callback(source, capture, &output);
        check(output.size() == position - first, "Expected every audio sample to be emitted.");
        for (std::size_t n = 0; n < output.size(); ++n)
            if (output[n] != sample(first + n))
                return false;
        return true;
    }

    double gain(unsigned hz) const {
        double re = 0.0, im = 0.0;
        const auto count = rate / 4;
        for (unsigned n = 0; n < count; ++n) {
            const auto theta = 2.0 * std::numbers::pi * hz * n / rate;
            const auto value = output[output.size() - count + n];
            re += value * std::cos(theta);
            im += value * std::sin(theta);
        }
        return 2.0 * std::hypot(re, im) / (count * 0.03);
    }
};

} // namespace

int main(int argc, char **argv) {
    check(argc == 5, "Expected DLL, module data, OBS config path and sample rate.");
    const auto rate = static_cast<std::uint32_t>(std::atoi(argv[4]));
    check(obs_startup("en-US", argv[3], nullptr), "Could not start libobs.");
    const obs_audio_info audio{rate, SPEAKERS_MONO};
    check(obs_reset_audio(&audio), "Could not initialize audio.");
    obs_module_t *module = nullptr;
    check(obs_open_module(&module, argv[1], argv[2]) == MODULE_SUCCESS && obs_init_module(module),
          "Could not load the plugin.");

    obs_source_info info{};
    info.id = "hot_sfxd_test_input";
    info.type = OBS_SOURCE_TYPE_INPUT;
    info.output_flags = OBS_SOURCE_AUDIO;
    info.get_name = [](void *) { return "Test Input"; };
    info.create = [](obs_data_t *, obs_source_t *source) { return static_cast<void *>(source); };
    info.destroy = [](void *) {};
    obs_register_source(&info);

    auto *source = obs_source_create(info.id, "Test input", nullptr, nullptr);
    auto *filter = obs_source_create_private("hot_sfxd", "Test filter", nullptr);
    check(source && filter, "Could not create source and filter.");
    obs_source_filter_add(source, filter);
    auto *settings = obs_source_get_settings(filter);
    auto *props = obs_source_properties(filter);
    auto *permanent = obs_properties_get(props, "permanent_effect");
    check(permanent && std::strcmp(obs_property_list_item_string(permanent, 2), "only_the_twitter") == 0,
          "Only The Twitter should be the second effect.");
    auto *dry_preview = obs_properties_get(props, "dry.preview");
    check(dry_preview != nullptr, "Could not find the dry preview checkbox.");
    check(obs_properties_get(props, "radio_monitor") && !obs_data_get_bool(settings, "radio_monitor"),
          "Local radio monitoring should be available and off by default.");
    for (const auto *key : {"voice_mail.radio_cue", "only_the_twitter.radio_cue", "receiver.radio_cue"})
        check(obs_properties_get(props, key) != nullptr, "Could not find the radio sound checkbox.");
    check(obs_properties_get(props, "underwater_shallow.radio_cue") == nullptr,
          "Underwater Shallow should not have a radio sound checkbox.");

    Signal signal{rate};
    check(signal.send(source), "An inactive filter should bypass audio.");
    obs_data_set_bool(settings, "receiver.radio_cue", false);
    obs_data_set_string(settings, "permanent_effect", "receiver");
    obs_source_update(filter, settings);
    signal.send(source);
    check(std::abs(signal.gain(1600) - 3.0) < .02 && signal.gain(100) < .003,
          "Default gain should be about three times the signal in the passband.");
    obs_data_set_double(settings, "receiver.output_db", 0);
    obs_source_update(filter, settings);
    signal.send(source);
    check(std::abs(signal.gain(1600) - 1.0) < .01, "0 dB should apply unity gain.");
    obs_data_set_double(settings, "receiver.output_db", 20);
    obs_source_update(filter, settings);
    signal.send(source);
    check(std::abs(signal.gain(1600) - 10.0) < .05, "+20 dB should multiply amplitude by ten.");

    obs_data_set_bool(settings, "dry.preview", true);
    obs_property_modified(dry_preview, settings);
    check(obs_source_get_monitoring_enabled(source) && signal.send(source),
          "Dry preview should monitor the source and bypass the selected effect.");
    obs_properties_destroy(props);
    check(!obs_source_get_monitoring_enabled(source), "Closing the properties should restore monitoring.");

    const auto shallow = find_hotkey(".underwater_shallow");
    check(shallow != OBS_INVALID_HOTKEY_ID, "Could not find the Underwater Shallow hotkey.");
    obs_hotkey_enable_callback_rerouting(true);
    obs_hotkey_trigger_routed_callback(shallow, true);
    signal.send(source);
    check(signal.gain(100) > 2.95 && signal.gain(1600) < .01, "Hold should override the permanent effect.");
    obs_hotkey_trigger_routed_callback(shallow, false);
    signal.send(source);
    check(std::abs(signal.gain(1600) - 10.0) < .05, "Release should restore the permanent effect.");

    obs_data_set_string(settings, "hotkey_mode", "toggle");
    obs_source_update(filter, settings);
    obs_hotkey_trigger_routed_callback(shallow, true);
    obs_hotkey_trigger_routed_callback(shallow, false);
    signal.send(source);
    check(signal.gain(100) > 2.95, "Toggle should remain active after key release.");
    auto *saved = obs_save_source(filter);
    auto *saved_settings = obs_data_get_obj(saved, "settings");
    check(std::strcmp(obs_data_get_string(saved_settings, "permanent_effect"), "receiver") == 0,
          "Only the permanent effect should be saved.");
    obs_data_release(saved_settings);
    obs_data_release(saved);
    obs_hotkey_trigger_routed_callback(shallow, true);
    obs_hotkey_trigger_routed_callback(shallow, false);

    obs_data_set_double(settings, "receiver.intensity", 0);
    obs_source_update(filter, settings);
    check(signal.send(source), "Zero intensity should bypass audio even at maximum gain.");

    obs_data_set_string(settings, "permanent_effect", "");
    obs_data_set_string(settings, "hotkey_mode", "hold");
    obs_data_set_double(settings, "receiver.intensity", 100);
    obs_data_set_bool(settings, "receiver.radio_cue", true);
    obs_source_update(filter, settings);
    std::vector<float> reference_cue;
    for (const auto *suffix : {".voice_mail", ".only_the_twitter", ".receiver"}) {
        const auto key = find_hotkey(suffix);
        check(key != OBS_INVALID_HOTKEY_ID, "Could not find the effect hotkey.");
        signal.silent = true;
        obs_hotkey_trigger_routed_callback(key, true);
        check(!signal.send(source, 32), "Pressing the hotkey should play the radio clip.");
        if (reference_cue.empty())
            reference_cue = signal.output;
        check(signal.output == reference_cue, "All three effects should use the same radio clip.");
        const auto cue_end = signal.output.begin() + rate * 600 / 1000;
        check(std::all_of(cue_end, signal.output.end(), [](float sample) { return sample == 0.0f; }),
              "The radio sound should end within 600 ms.");
        check(signal.send(source), "Holding should not replay the radio clip.");

        signal.silent = false;
        const auto release_position = signal.position;
        obs_hotkey_trigger_routed_callback(key, false);
        check(!signal.send(source, 32), "Releasing the hotkey should play the radio clip.");
        for (std::size_t n = 0; n < signal.output.size(); ++n) {
            check(signal.output[n] == signal.sample(release_position + n) + reference_cue[n],
                  "Release should mix the same clip with undelayed input audio.");
        }
        check(signal.send(source), "Dry audio should resume after the release cue.");
    }

    signal.silent = true;
    const auto voice_mail = find_hotkey(".voice_mail");
    obs_hotkey_trigger_routed_callback(voice_mail, true);
    check(!signal.send(source, 4), "Reactivating Voice Mail should replay the radio sound.");
    signal.start += 200'000'000;
    check(signal.send(source), "A gap in audio should not replay the radio sound.");
    obs_hotkey_trigger_routed_callback(voice_mail, false);
    check(!signal.send(source, 4), "Release should still play after an audio gap.");

    obs_data_set_bool(settings, "voice_mail.radio_cue", false);
    obs_source_update(filter, settings);
    obs_hotkey_trigger_routed_callback(voice_mail, true);
    check(signal.send(source), "Turning off the radio checkbox should suppress the cue.");
    obs_hotkey_trigger_routed_callback(voice_mail, false);
    check(signal.send(source), "The checkbox should suppress the release cue as well.");

    obs_data_set_bool(settings, "voice_mail.radio_cue", true);
    obs_data_set_double(settings, "voice_mail.intensity", 0);
    obs_source_update(filter, settings);
    obs_hotkey_trigger_routed_callback(voice_mail, true);
    check(signal.send(source), "Zero Voice Mail intensity should bypass the cue.");
    obs_hotkey_trigger_routed_callback(voice_mail, false);
    check(signal.send(source), "Zero intensity should also bypass the release cue.");
    obs_data_set_double(settings, "voice_mail.intensity", 100);
    obs_source_update(filter, settings);
    obs_hotkey_trigger_routed_callback(voice_mail, true);
    check(!signal.send(source, 4), "The cue should play again after restoring intensity.");
    obs_hotkey_trigger_routed_callback(voice_mail, false);
    check(!signal.send(source, 32), "Releasing early should restart the clip.");
    const auto fade_length = rate / 200;
    check(std::equal(signal.output.begin() + fade_length, signal.output.end(),
                     reference_cue.begin() + fade_length),
          "After a brief crossfade, the early release cue should match the reference clip.");

    obs_data_set_string(settings, "hotkey_mode", "toggle");
    obs_source_update(filter, settings);
    obs_hotkey_trigger_routed_callback(voice_mail, true);
    check(!signal.send(source, 32), "Toggle mode should play the cue when switching on.");
    obs_hotkey_trigger_routed_callback(voice_mail, false);
    check(signal.send(source, 32), "Key release should not replay the cue in toggle mode.");
    obs_hotkey_trigger_routed_callback(voice_mail, true);
    check(!signal.send(source, 32), "The next press should play the cue when switching off.");
    obs_hotkey_trigger_routed_callback(voice_mail, false);
    check(signal.send(source, 32), "The cue should play only once when toggling off.");

    check(!find_radio_monitor(), "There should be no private monitor before opting in.");
    obs_data_set_bool(settings, "radio_monitor", true);
    obs_data_set_string(settings, "hotkey_mode", "hold");
    obs_source_update(filter, settings);
    auto *monitor = find_radio_monitor();
    check(monitor && obs_source_get_monitoring_enabled(monitor) && obs_source_get_audio_mixers(monitor) == 0,
          "The private radio source should be monitored and excluded from every audio track.");
    check(!obs_source_get_monitoring_enabled(source) && !obs_get_source_by_name(obs_source_get_name(monitor)),
          "The monitor should be private and leave parent monitoring off.");

    std::vector<float> monitored;
    obs_source_add_audio_capture_callback(monitor, capture, &monitored);
    obs_hotkey_trigger_routed_callback(voice_mail, true);
    check(!signal.send(source, 32) && signal.output == reference_cue,
          "Opting in should leave the cue in the original source audio.");
    const auto cue_frames = rate * 600 / 1000;
    check(monitored.size() == cue_frames &&
              std::equal(monitored.begin(), monitored.end(), reference_cue.begin()),
          "The private monitor should receive the whole activation cue.");

    monitored.clear();
    signal.silent = false;
    obs_hotkey_trigger_routed_callback(voice_mail, false);
    check(!signal.send(source, 32), "The release cue should still accompany dry audio.");
    check(monitored.size() == cue_frames &&
              std::equal(monitored.begin(), monitored.end(), reference_cue.begin()),
          "The private monitor should receive the release cue without microphone audio.");
    monitored.clear();
    check(signal.send(source) && monitored.empty(), "The private source should be silent between cues.");

    obs_source_set_monitoring_enabled(source, true);
    obs_hotkey_trigger_routed_callback(voice_mail, true);
    check(!signal.send(source, 32) && monitored.empty(),
          "An already monitored parent should not send a second copy of the cue.");
    obs_hotkey_trigger_routed_callback(voice_mail, false);
    check(!signal.send(source, 32) && monitored.empty(), "Release should also avoid duplicate monitoring.");
    obs_source_set_monitoring_enabled(source, false);

    obs_data_set_bool(settings, "radio_monitor", false);
    obs_source_update(filter, settings);
    obs_hotkey_trigger_routed_callback(voice_mail, true);
    check(!signal.send(source, 32) && monitored.empty() && !obs_source_get_monitoring_enabled(monitor),
          "Turning off local monitoring should leave only the original cue mix.");
    obs_hotkey_trigger_routed_callback(voice_mail, false);
    obs_source_remove_audio_capture_callback(monitor, capture, &monitored);
    obs_source_release(monitor);

    obs_data_release(settings);
    obs_source_release(filter);
    obs_source_release(source);
    obs_shutdown();
}
