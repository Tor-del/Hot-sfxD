#pragma once

#include <obs.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace hot_sfx {

class AudioEffect {
  public:
    virtual ~AudioEffect() = default;
    virtual void update(obs_data_t *settings) = 0;
    virtual bool is_active() const = 0;
    virtual void process(float *const *planes, std::size_t channels, std::size_t frames, bool restart) = 0;
};

struct EffectDefinition {
    const char *id;
    const char *name;
    void (*defaults)(obs_data_t *);
    void (*properties)(obs_properties_t *);
    std::unique_ptr<AudioEffect> (*create)(std::uint32_t sample_rate);
    const char *radio_cue_key;
};

inline constexpr std::size_t effect_count = 6;
extern const std::array<EffectDefinition, effect_count> effects;

inline float bounded_setting(obs_data_t *settings, const char *key, double min, double max, double fallback) {
    const double value = obs_data_get_double(settings, key);
    return static_cast<float>(std::isfinite(value) ? std::clamp(value, min, max) : fallback);
}

} // namespace hot_sfx
