/*
 * SPDX-License-Identifier: MIT
 */

#include "profiles_store.h"

#include "battery.h"
#include "power_settings.h"
#include "process.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>

#include <unistd.h>

namespace platform {
namespace {

std::string config_dir() {
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    const char* home = std::getenv("HOME");
    const std::string root = (xdg && *xdg) ? xdg : std::string(home ? home : "/tmp") + "/.config";
    return root + "/zeropower";
}

} // namespace

std::string profiles_path() {
    return config_dir() + "/profiles.conf";
}

power::Profiles load_profiles() {
    return power::profiles_from(power::parse_key_values(read_text_file(profiles_path())));
}

bool save_profiles(const power::Profiles& profiles) {
    std::error_code ec;
    std::filesystem::create_directories(config_dir(), ec);
    const std::string path = profiles_path();
    const std::string tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        if (!(out << power::profiles_text(profiles))) {
            return false;
        }
    }
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}

std::map<std::string, std::string> read_profile_state() {
    const char* run = std::getenv("XDG_RUNTIME_DIR");
    const std::string dir = run && *run ? run : "/run/user/" + std::to_string(::getuid());
    return power::parse_key_values(read_text_file(dir + "/zeropower-profile"));
}

power::PowerSource current_power_source() {
    const auto state = read_profile_state();
    const auto s = state.find("source");
    if (s != state.end()) {
        if (s->second == "plugged") {
            return power::PowerSource::Plugged;
        }
        if (s->second == "battery") {
            return power::PowerSource::Battery;
        }
    }
    return power::source_from_status(read_battery_brief(find_battery_dir()).status);
}

} // namespace platform
