#pragma once

#include <array>
#include <complex>
#include <cstddef>
#include <cstdint>

namespace hot_sfx {

class FrequencyResponse;

class SpectralFilter {
  public:
    static constexpr std::size_t fft_size = 8192;
    static constexpr std::size_t latency = fft_size / 2;
    static constexpr std::size_t max_channels = 8;

    SpectralFilter(std::uint32_t sample_rate, const FrequencyResponse &response);
    void reset();
    void process(float *const *planes, std::size_t channels, std::size_t frames, float intensity,
                 float output_gain);

  private:
    static constexpr std::size_t hop = latency / 2;
    static constexpr std::size_t mask = fft_size - 1;
    using Spectrum = std::array<std::complex<float>, fft_size>;

    struct Channel {
        std::array<float, fft_size> input{};
        std::array<float, fft_size> overlap{};
    };

    void transform(bool inverse);
    void update_bin_gains(float intensity);
    void render(Channel &channel);

    std::array<Channel, max_channels> channels_{};
    std::array<float, fft_size> analysis_{};
    std::array<float, latency> synthesis_{};
    std::array<float, fft_size> response_gains_{};
    std::array<float, fft_size> bin_gains_{};
    std::array<std::size_t, fft_size> reversed_{};
    std::array<std::complex<float>, fft_size / 2> twiddles_{};
    Spectrum spectrum_{};
    std::size_t cursor_ = 0;
    std::size_t until_frame_ = hop;
    float output_gain_ = 1.0f;
    float intensity_ = -1.0f;
    float gain_step_;
};

} // namespace hot_sfx
