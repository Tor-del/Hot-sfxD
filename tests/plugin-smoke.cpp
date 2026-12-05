// SPDX-License-Identifier: GPL-2.0-or-later
#include <obs.h>
#include <util/platform.h>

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

struct Signal {
    std::uint32_t rate;
    std::uint64_t position = 0;
    std::uint64_t start = os_gettime_ns();
    std::vector<float> output;

    float sample(std::uint64_t n) const {
        const double phase = 2.0 * std::numbers::pi * static_cast<double>(n) / rate;
        return static_cast<float>(0.03 * (std::sin(100 * phase) + std::sin(1600 * phase)));
    }

    bool send(obs_source_t *source) {
        output.clear();
        const auto first = position;
        obs_source_add_audio_capture_callback(source, capture, &output);
        std::array<float, 1024> input{};
        for (int block = 0; block < 24; ++block) {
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

    Signal signal{rate};
    check(signal.send(source), "An inactive filter should bypass audio.");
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

    obs_hotkey_id shallow = OBS_INVALID_HOTKEY_ID;
    obs_enum_hotkeys(
        [](void *data, obs_hotkey_id id, obs_hotkey_t *key) {
            if (std::string_view(obs_hotkey_get_name(key)).ends_with(".underwater_shallow")) {
                *static_cast<obs_hotkey_id *>(data) = id;
                return false;
            }
            return true;
        },
        &shallow);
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

    obs_data_release(settings);
    obs_source_release(filter);
    obs_source_release(source);
    obs_shutdown();
}
