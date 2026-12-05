#pragma once

#include <obs.hpp>

#include <atomic>
#include <mutex>

namespace hot_sfx {

class RadioCue;

class RadioMonitor {
  public:
    ~RadioMonitor();
    void set_enabled(bool enabled);
    void mix(RadioCue &cue, obs_source_t *parent, float *const *planes, std::size_t channels,
             const obs_audio_data &audio, std::uint32_t sample_rate);

  private:
    std::mutex settings_mutex_;
    OBSSourceAutoRelease source_;
    std::atomic<obs_source_t *> destination_{nullptr};
};

void register_radio_monitor();

} // namespace hot_sfx
