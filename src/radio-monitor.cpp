#include "radio-monitor.hpp"
#include "radio-cue.hpp"

#include <util/platform.h>

#include <algorithm>
#include <array>

namespace hot_sfx {
namespace {

constexpr auto monitor_source_id = "hot_sfxd_radio_monitor";
constexpr auto monitor_source_name = "Hot sfxD Radio Monitor";

} // namespace

void register_radio_monitor() {
    obs_source_info info{};
    info.id = monitor_source_id;
    info.type = OBS_SOURCE_TYPE_INPUT;
    info.output_flags = OBS_SOURCE_AUDIO | OBS_SOURCE_CAP_DISABLED;
    info.get_name = [](void *) { return monitor_source_name; };
    info.create = [](obs_data_t *, obs_source_t *source) { return static_cast<void *>(source); };
    info.destroy = [](void *) {};
    obs_register_source(&info);
}

RadioMonitor::~RadioMonitor() {
    if (source_)
        obs_source_dec_active(source_);
}

void RadioMonitor::set_enabled(bool enabled) {
    std::lock_guard lock(settings_mutex_);
    if (enabled == (destination_.load() != nullptr))
        return;

    if (enabled) {
        if (!source_) {
            source_ = obs_source_create_private(monitor_source_id, monitor_source_name, nullptr);
            if (!source_)
                return;
            obs_source_set_audio_mixers(source_, 0);
            obs_source_inc_active(source_);
        }
        obs_source_set_monitoring_enabled(source_, true);
        destination_.store(source_);
    } else {
        destination_.store(nullptr);
        obs_source_set_monitoring_enabled(source_, false);
    }
}

void RadioMonitor::mix(RadioCue &cue, obs_source_t *parent, float *const *planes, std::size_t channels,
                       const obs_audio_data &audio, std::uint32_t sample_rate) {
    if (!cue.playing())
        return;

    auto *destination = destination_.load();
    // When the source is already monitored, its output already contains this cue.
    if (!destination || (parent && obs_source_get_monitoring_enabled(parent))) {
        cue.mix(planes, channels, audio.frames);
        return;
    }

    std::array<float, AUDIO_OUTPUT_FRAMES> samples;
    obs_source_audio packet{};
    packet.data[0] = reinterpret_cast<const std::uint8_t *>(samples.data());
    packet.samples_per_sec = sample_rate;
    packet.speakers = SPEAKERS_MONO;
    packet.format = AUDIO_FORMAT_FLOAT_PLANAR;
    const auto timestamp = audio.timestamp ? audio.timestamp : os_gettime_ns();
    for (std::size_t offset = 0; offset < audio.frames && cue.playing();) {
        const auto count = std::min(samples.size(), audio.frames - offset);
        const auto mixed = cue.mix(planes, channels, count, offset, samples.data());
        packet.frames = static_cast<std::uint32_t>(mixed);
        packet.timestamp = timestamp + offset * 1'000'000'000ull / sample_rate;
        obs_source_output_audio(destination, &packet);
        offset += mixed;
    }
}

} // namespace hot_sfx
