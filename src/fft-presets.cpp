#include <obs-module.h>

#include "audio-effect.hpp"
#include "frequency-response.hpp"
#include "spectral-filter.hpp"

#include <atomic>
#include <new>
#include <string>
#include <utility>

namespace hot_sfx {
namespace {

constexpr double default_gain_db = 9.54;
constexpr double min_gain_db = -60.0;
constexpr double max_gain_db = 20.0;

constexpr FrequencyPoint voice_mail_points[] = {
    {20, -300},
    {172.8, -132.7},
    {326.7, -74.7},
    {482.9802, -50.6261},
    {600, -24},
    {700, 0},
    {2000.0001, 0},
    {2399.9999, -12},
    {3170.2766, -40.185},
    {4487.0296, -70.3369},
    {7027.8418, -115.3369},
    {11495.8956, -300},
    {22049.9997, -300},
    {24000, -300},
};
constexpr FrequencyPoint receiver_points[] = {
    {20, -300},     {290, -300},    {497.1657, -73.1841}, {778.6894, -39.5834}, {1199.9999, -12},
    {1484.9999, 0}, {3200.0002, 0}, {4000.0001, -300},    {22049.9997, -300},   {24000, -300},
};
constexpr FrequencyPoint underwater_shallow_points[] = {
    {20, 0}, {400, 0}, {1938.1008, -300}, {22049.9997, -300}, {24000, -300},
};
constexpr FrequencyPoint underwater_deeper_points[] = {
    {20, 0}, {150, 0}, {152, -300}, {654.5, -300}, {22049.9997, -300}, {24000, -300},
};
constexpr FrequencyPoint club_downstairs_points[] = {
    {20, -6}, {64, 0}, {255, 0}, {780, -6}, {800, -96}, {2000, -300}, {22049.9997, -300}, {24000, -300},
};
constexpr FrequencyPoint only_the_twitter_points[] = {
    {20, -300}, {1000, -300}, {2000, 0}, {22049.9997, 0}, {24000, 0},
};

struct Preset {
    const char *id;
    const char *name;
    std::span<const FrequencyPoint> points;
    Interpolation interpolation;
    const char *radio_cue_key = nullptr;
};

constexpr Preset voice_mail_preset{"voice_mail", "VoiceMail", voice_mail_points, Interpolation::linear_hz,
                                   "voice_mail.radio_cue"};
constexpr Preset receiver_preset{"receiver", "Receiver", receiver_points, Interpolation::linear_log_hz,
                                 "receiver.radio_cue"};
constexpr Preset shallow_preset{"underwater_shallow", "UnderwaterShallow", underwater_shallow_points,
                                Interpolation::pchip_log_hz};
constexpr Preset deeper_preset{"underwater_deeper", "UnderwaterDeeper", underwater_deeper_points,
                               Interpolation::pchip_log_hz};
constexpr Preset club_preset{"club_downstairs", "ClubDownstairs", club_downstairs_points,
                             Interpolation::pchip_log_hz};
constexpr Preset twitter_preset{"only_the_twitter", "OnlyTheTwitter", only_the_twitter_points,
                                Interpolation::linear_log_hz, "only_the_twitter.radio_cue"};

std::string intensity_key(const Preset &preset) { return std::string(preset.id) + ".intensity"; }

std::string volume_key(const Preset &preset) { return std::string(preset.id) + ".output_db"; }

class FftEffect final : public AudioEffect {
  public:
    FftEffect(std::uint32_t sample_rate, const FrequencyResponse &response, const Preset &preset)
        : effect_(sample_rate, response), intensity_key_(intensity_key(preset)),
          volume_key_(volume_key(preset)) {}

    void update(obs_data_t *settings) override {
        intensity_.store(bounded_setting(settings, intensity_key_.c_str(), 0.0, 100.0, 100.0) / 100.0f);
        const auto db =
            bounded_setting(settings, volume_key_.c_str(), min_gain_db, max_gain_db, default_gain_db);
        gain_.store(static_cast<float>(std::pow(10.0, db / 20.0)));
    }

    bool is_active() const override { return intensity_.load() > 0.0f; }

    void process(float *const *planes, std::size_t channels, std::size_t frames, bool restart) override {
        const float intensity = intensity_.load();
        const bool active = intensity > 0.0f;
        const bool was_processing = std::exchange(processing_, active);
        if (!active)
            return;

        if (restart || !was_processing)
            effect_.reset();
        effect_.process(planes, std::min(channels, SpectralFilter::max_channels), frames, intensity,
                        gain_.load());
    }

  private:
    SpectralFilter effect_;
    std::string intensity_key_;
    std::string volume_key_;
    std::atomic<float> intensity_{1.0f};
    std::atomic<float> gain_{1.0f};
    bool processing_ = false;
};

template <const Preset &preset> void defaults(obs_data_t *settings) {
    obs_data_set_default_double(settings, intensity_key(preset).c_str(), 100.0);
    obs_data_set_default_double(settings, volume_key(preset).c_str(), default_gain_db);
    if constexpr (preset.radio_cue_key != nullptr)
        obs_data_set_default_bool(settings, preset.radio_cue_key, true);
}

template <const Preset &preset> void properties(obs_properties_t *props) {
    auto *intensity = obs_properties_add_float_slider(props, intensity_key(preset).c_str(),
                                                      obs_module_text("Intensity"), 0.0, 100.0, 1.0);
    obs_property_float_set_suffix(intensity, " %");
    auto *volume = obs_properties_add_float_slider(
        props, volume_key(preset).c_str(), obs_module_text("OutputGain"), min_gain_db, max_gain_db, 0.01);
    obs_property_float_set_suffix(volume, " dB");
    if constexpr (preset.radio_cue_key != nullptr)
        obs_properties_add_bool(props, preset.radio_cue_key, obs_module_text("RadioCue"));
}

template <const Preset &preset> std::unique_ptr<AudioEffect> create(std::uint32_t sample_rate) {
    try {
        static const FrequencyResponse response(preset.points, preset.interpolation);
        return std::make_unique<FftEffect>(sample_rate, response, preset);
    } catch (const std::bad_alloc &) {
        return nullptr;
    }
}

template <const Preset &preset>
constexpr EffectDefinition definition{
    preset.id, preset.name, defaults<preset>, properties<preset>, create<preset>, preset.radio_cue_key,
};

} // namespace

const std::array<EffectDefinition, effect_count> effects = std::array{
    definition<voice_mail_preset>, definition<twitter_preset>, definition<receiver_preset>,
    definition<shallow_preset>,    definition<deeper_preset>,  definition<club_preset>,
};

} // namespace hot_sfx
