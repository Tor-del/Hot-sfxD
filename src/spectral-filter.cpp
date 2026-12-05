#include "spectral-filter.hpp"
#include "frequency-response.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace hot_sfx {

SpectralFilter::SpectralFilter(std::uint32_t sample_rate, const FrequencyResponse &response)
    : gain_step_(5.0f / std::max(1.0f, 0.005f * static_cast<float>(sample_rate))) {
    constexpr double pi = std::numbers::pi_v<double>;
    for (std::size_t i = 0; i < fft_size; ++i) {
        const auto folded = std::min(i, fft_size - i);
        const double hz = static_cast<double>(folded) * sample_rate / fft_size;
        response_gains_[i] = static_cast<float>(std::pow(10.0, response.decibels(hz) / 20.0));
        analysis_[i] = static_cast<float>(std::sin(pi * static_cast<double>(i) / fft_size));
        if (i < fft_size / 2) {
            const double angle = -2.0 * pi * static_cast<double>(i) / fft_size;
            twiddles_[i] = {static_cast<float>(std::cos(angle)), static_cast<float>(std::sin(angle))};
        }
        reversed_[i] = (reversed_[i / 2] >> 1) | ((i & 1) * (fft_size / 2));
    }

    // The analysis/synthesis window product is a Hann on the second half
    // of the frame. Two products spaced one hop apart sum to unity.
    for (std::size_t i = 0; i < latency; ++i) {
        const double weight = std::sin(pi * static_cast<double>(i) / latency);
        synthesis_[i] = static_cast<float>(weight * weight / analysis_[i + latency]);
    }
}

void SpectralFilter::reset() {
    for (auto &channel : channels_) {
        channel.input.fill(0.0f);
        channel.overlap.fill(0.0f);
    }
    cursor_ = 0;
    until_frame_ = hop;
    output_gain_ = 1.0f;
}

void SpectralFilter::transform(bool inverse) {
    for (std::size_t i = 0; i < fft_size; ++i) {
        const auto j = reversed_[i];
        if (i < j)
            std::swap(spectrum_[i], spectrum_[j]);
    }

    for (std::size_t width = 2; width <= fft_size; width *= 2) {
        const auto half = width / 2;
        const auto stride = fft_size / width;
        for (std::size_t block = 0; block < fft_size; block += width) {
            for (std::size_t i = 0; i < half; ++i) {
                const auto twiddle = twiddles_[i * stride];
                const auto even = spectrum_[block + i];
                const auto odd = spectrum_[block + i + half] * (inverse ? std::conj(twiddle) : twiddle);
                spectrum_[block + i] = even + odd;
                spectrum_[block + i + half] = even - odd;
            }
        }
    }
}

void SpectralFilter::update_bin_gains(float intensity) {
    if (intensity == intensity_)
        return;

    intensity_ = intensity;
    for (std::size_t i = 0; i < fft_size; ++i)
        bin_gains_[i] = std::lerp(1.0f, response_gains_[i], intensity);
}

void SpectralFilter::render(Channel &channel) {
    for (std::size_t i = 0; i < fft_size; ++i)
        spectrum_[i] = channel.input[(cursor_ + i) & mask] * analysis_[i];

    transform(false);
    for (std::size_t i = 0; i < fft_size; ++i)
        spectrum_[i] *= bin_gains_[i];
    transform(true);

    for (std::size_t i = 0; i < latency; ++i) {
        const float wet = spectrum_[i + latency].real() / static_cast<float>(fft_size);
        channel.overlap[(cursor_ + i) & mask] += wet * synthesis_[i];
    }
}

void SpectralFilter::process(float *const *planes, std::size_t channels, std::size_t frames, float intensity,
                             float output_gain) {
    update_bin_gains(intensity);
    for (std::size_t frame = 0; frame < frames; ++frame) {
        output_gain_ += std::clamp(output_gain - output_gain_, -gain_step_, gain_step_);
        for (std::size_t channel = 0; channel < channels; ++channel) {
            auto &state = channels_[channel];
            const float filtered = state.overlap[cursor_];
            state.overlap[cursor_] = 0.0f;
            state.input[cursor_] = planes[channel] ? planes[channel][frame] : 0.0f;
            if (planes[channel])
                planes[channel][frame] = filtered * output_gain_;
        }
        cursor_ = (cursor_ + 1) & mask;
        if (--until_frame_ == 0) {
            for (std::size_t channel = 0; channel < channels; ++channel)
                render(channels_[channel]);
            until_frame_ = hop;
        }
    }
}

} // namespace hot_sfx
