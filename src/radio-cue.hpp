#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace hot_sfx {

class RadioCue {
  public:
    explicit RadioCue(std::uint32_t sample_rate);
    bool playing() const;
    void trigger();
    void stop();
    std::size_t mix(float *const *planes, std::size_t channels, std::size_t frames, std::size_t offset = 0,
                    float *monitor = nullptr);

  private:
    const std::vector<float> samples_;
    const std::size_t fade_length_;
    std::size_t cursor_;
    std::size_t fade_cursor_ = 0;
    std::size_t fade_remaining_ = 0;
};

} // namespace hot_sfx
