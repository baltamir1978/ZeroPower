/*
 * SPDX-License-Identifier: MIT
 */

#include "power_profiles.h"

#include "power_settings.h"

#include <algorithm>
#include <sstream>

namespace power {

PowerSource source_from_status(const std::string& status) {
    if (status == "Discharging") {
        return PowerSource::Battery;
    }
    if (status == "Charging" || status == "Full" || status == "Not charging") {
        return PowerSource::Plugged;
    }
    return PowerSource::Unknown;
}

const char* source_key(PowerSource source) {
    switch (source) {
        case PowerSource::Plugged:
            return "plugged";
        case PowerSource::Battery:
            return "battery";
        case PowerSource::Unknown:
            break;
    }
    return "";
}

const char* source_label(PowerSource source) {
    switch (source) {
        case PowerSource::Plugged:
            return "Plugged in";
        case PowerSource::Battery:
            return "On battery";
        case PowerSource::Unknown:
            break;
    }
    return "Unknown";
}

const std::vector<std::string>& profile_keys() {
    // Bluetooth y el escritorio HDMI (lightdm, con lo que le hace falta) encendidos al estar
    // enchufado y apagados con batería: lo pidió Bruno el 9-dic-2026.
    static const std::vector<std::string> kKeys = {
        "cpu_max",    "cpu_governor", "ethernet",     "bluetooth",      "hdmi_desktop",
        "status_led", "apt_timers", "screen_timeout", "quiet_launcher",
    };
    return kKeys;
}

bool is_profile_key(const std::string& key) {
    const auto& keys = profile_keys();
    return std::find(keys.begin(), keys.end(), key) != keys.end();
}

const std::map<std::string, std::string>& Profiles::for_source(PowerSource source) const {
    return source == PowerSource::Battery ? battery : plugged;
}

std::map<std::string, std::string>& Profiles::for_source(PowerSource source) {
    return source == PowerSource::Battery ? battery : plugged;
}

Profiles default_profiles() {
    Profiles p;
    p.plugged = {
        {"cpu_max", "1000"},   {"cpu_governor", "ondemand"}, {"ethernet", "on"},  {"bluetooth", "on"},       {"hdmi_desktop", "on"},
        {"status_led", "on"},  {"apt_timers", "on"}, {"screen_timeout", "600"}, {"quiet_launcher", "off"},
    };
    p.battery = {
        {"cpu_max", "800"},     {"cpu_governor", "conservative"}, {"ethernet", "auto"}, {"bluetooth", "off"},      {"hdmi_desktop", "off"},
        {"status_led", "off"},  {"apt_timers", "off"}, {"screen_timeout", "120"}, {"quiet_launcher", "on"},
    };
    return p;
}

Profiles profiles_from(const std::map<std::string, std::string>& values) {
    Profiles p = default_profiles();
    const auto it = values.find("auto");
    p.enabled = it != values.end() && (it->second == "1" || it->second == "on");
    for (const PowerSource source : {PowerSource::Plugged, PowerSource::Battery}) {
        auto& profile = p.for_source(source);
        for (const auto& key : profile_keys()) {
            const auto v = values.find(std::string(source_key(source)) + "." + key);
            const SettingInfo* info = find_setting(key);
            if (v != values.end() && info && option_index(*info, v->second) >= 0) {
                profile[key] = v->second;
            }
        }
    }
    return p;
}

std::string profiles_text(const Profiles& profiles) {
    std::ostringstream out;
    out << "# ZeroPower: power profiles (Plugged in / On battery). zeropowerd applies them.\n";
    out << "auto=" << (profiles.enabled ? 1 : 0) << "\n";
    for (const PowerSource source : {PowerSource::Plugged, PowerSource::Battery}) {
        const auto& profile = profiles.for_source(source);
        for (const auto& key : profile_keys()) {
            const auto v = profile.find(key);
            if (v != profile.end()) {
                out << source_key(source) << "." << key << "=" << v->second << "\n";
            }
        }
    }
    return out.str();
}

std::vector<std::pair<std::string, std::string>> profile_changes(const std::map<std::string, std::string>& current,
                                                                 const std::map<std::string, std::string>& profile) {
    std::vector<std::pair<std::string, std::string>> changes;
    for (const auto& key : profile_keys()) {
        const auto want = profile.find(key);
        const auto now = current.find(key);
        if (want == profile.end() || now == current.end() || now->second == "absent" || now->second.empty()) {
            continue;
        }
        if (now->second != want->second) {
            changes.emplace_back(key, want->second);
        }
    }
    return changes;
}

PowerSource SourceDebouncer::update(double now_s, PowerSource reading) {
    if (reading == PowerSource::Unknown || reading == stable_) {
        candidate_ = PowerSource::Unknown;
        return PowerSource::Unknown;
    }
    if (reading != candidate_) {
        candidate_ = reading;
        candidate_since_ = now_s;
    }
    if (now_s - candidate_since_ >= settle_s_) {
        stable_ = reading;
        candidate_ = PowerSource::Unknown;
        return stable_;
    }
    return PowerSource::Unknown;
}

} // namespace power
