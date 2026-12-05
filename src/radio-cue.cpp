#include "radio-cue.hpp"

#include <obs-module.h>
#include <util/util.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

namespace hot_sfx {
namespace {

constexpr std::uint32_t asset_rate = 48'000;

std::vector<float> read_samples() {
    const BPtr<char> path = obs_module_file("radio.pcm");
    if (!path.Get())
        return {};
    const std::string_view utf8_path(path.Get());
    const std::filesystem::path asset_path(std::u8string(utf8_path.begin(), utf8_path.end()));
    std::ifstream file(asset_path, std::ios::binary | std::ios::ate);
    const auto size = static_cast<std::streamoff>(file.tellg());
    constexpr auto max_bytes = 2 * asset_rate * 10;
    if (size <= 0 || size > max_bytes || size % 2 != 0)
        return {};

    // The bundled clip is mono signed 16-bit little-endian PCM.
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    if (!file.seekg(0) || !file.read(reinterpret_cast<char *>(bytes.data()), size))
        return {};
    std::vector<float> samples(bytes.size() / 2);
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const auto bits = static_cast<std::uint16_t>(bytes[2 * i] | (bytes[2 * i + 1] << 8));
        samples[i] = std::bit_cast<std::int16_t>(bits) / 32768.0f;
    }
    return samples;
}

std::vector<float> load_samples(std::uint32_t sample_rate) {
    auto source = read_samples();
    if (source.empty()) {
        blog(LOG_WARNING, "[hot-sfxd] Could not load radio.pcm");
        return {};
    }
    if (sample_rate == asset_rate)
        return source;

    const auto count = static_cast<std::size_t>(std::uint64_t{source.size()} * sample_rate / asset_rate);
    std::vector<float> samples(count);
    for (std::size_t i = 0; i < count; ++i) {
        const double position = static_cast<double>(i) * asset_rate / sample_rate;
        const auto left = static_cast<std::size_t>(position);
        const auto right = std::min(left + 1, source.size() - 1);
        samples[i] =
            std::lerp(source[left], source[right], static_cast<float>(position - static_cast<double>(left)));
    }
    return samples;
}

} // namespace

RadioCue::RadioCue(std::uint32_t sample_rate)
    : samples_(load_samples(sample_rate)), fade_length_(std::max(1u, sample_rate / 200)),
      cursor_(samples_.size()) {}

bool RadioCue::playing() const { return cursor_ < samples_.size(); }

void RadioCue::trigger() {
    fade_cursor_ = cursor_;
    fade_remaining_ = std::min(fade_length_, samples_.size() - cursor_);
    cursor_ = 0;
}

void RadioCue::stop() {
    cursor_ = samples_.size();
    fade_remaining_ = 0;
}

std::size_t RadioCue::mix(float *const *planes, std::size_t channels, std::size_t frames, std::size_t offset,
                          float *monitor) {
    const auto count = std::min(frames, samples_.size() - cursor_);
    const auto front_channels = std::min<std::size_t>(channels, 2);
    for (std::size_t frame = 0; frame < count; ++frame) {
        float sample = samples_[cursor_++];
        if (fade_remaining_) {
            const float previous_weight =
                static_cast<float>(fade_remaining_--) / static_cast<float>(fade_length_);
            sample = std::lerp(sample, samples_[fade_cursor_++], previous_weight);
        }
        for (std::size_t channel = 0; channel < front_channels; ++channel) {
            if (planes[channel])
                planes[channel][offset + frame] += sample;
        }
        if (monitor)
            monitor[frame] = sample;
    }
    return count;
}

} // namespace hot_sfx
