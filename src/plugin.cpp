#include "filter.hpp"

#include <obs-module.h>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("hot-sfxd", "en-US")

const char *obs_module_name() { return hot_sfx::display_name; }

const char *obs_module_description() { return obs_module_text("Description"); }

bool obs_module_load() {
    hot_sfx::register_radio_monitor();
    hot_sfx::register_filter();
    return true;
}
