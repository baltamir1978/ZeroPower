/*
 * SPDX-License-Identifier: MIT
 */

#include "power_logic.h"

#include <cstdlib>

#include <cmath>
#include <cstdio>
#include <string>

namespace power {

void CurrentAverage::add(double milliamps) {
    samples_.push_back(milliamps);
    while (samples_.size() > window_) {
        samples_.pop_front();
    }
}

double CurrentAverage::value() const {
    if (samples_.empty()) {
        return 0.0;
    }
    double sum = 0.0;
    for (double s : samples_) {
        sum += s;
    }
    return sum / static_cast<double>(samples_.size());
}

double hours_left(double charge_mah, double draw_ma) {
    if (draw_ma < 5.0 || charge_mah <= 0.0) {
        return -1.0;
    }
    return charge_mah / draw_ma;
}

std::string format_hours(double hours) {
    if (hours < 0.0) {
        return "—";
    }
    const long minutes = std::lround(hours * 60.0);
    char buf[32];
    if (minutes < 60) {
        std::snprintf(buf, sizeof(buf), "%ld min", minutes);
    } else {
        std::snprintf(buf, sizeof(buf), "%ld h %02ld min", minutes / 60, minutes % 60);
    }
    return buf;
}

bool LowBatteryGuard::update(bool discharging, int capacity_percent, int threshold_percent) {
    if (threshold_percent <= 0 || !discharging || capacity_percent < 0 ||
        capacity_percent > threshold_percent) {
        strikes_ = 0;
        return false;
    }
    ++strikes_;
    return strikes_ >= confirmations_;
}

IdleTracker::Action IdleTracker::update(double now_s, int brightness, bool key_pressed, bool enabled) {
    if (!enabled) {
        dark_ = false;
        if (sleeping_) {
            sleeping_ = false;
            return Action::Wake; // se ha apagado la opción en reposo: despertar
        }
        return Action::None;
    }
    if (key_pressed || brightness > 0) {
        dark_ = false;
        if (sleeping_) {
            sleeping_ = false;
            return Action::Wake;
        }
        return Action::None;
    }
    // Pantalla apagada y sin teclas.
    if (!dark_) {
        dark_ = true;
        dark_since_ = now_s;
    }
    if (!sleeping_ && now_s - dark_since_ >= delay_s_) {
        sleeping_ = true;
        return Action::Sleep;
    }
    return Action::None;
}

bool UnplugTimer::update(double now_s, bool connected, int minutes) {
    if (connected || minutes <= 0) {
        counting_ = false;
        fired_ = false;
        return false;
    }
    if (fired_) {
        return false; // una vez por desconexión
    }
    if (!counting_) {
        counting_ = true;
        since_ = now_s;
        return false;
    }
    if (now_s - since_ >= minutes * 60.0) {
        fired_ = true;
        return true;
    }
    return false;
}

DeepSleep::Action DeepSleep::update(double now_s, bool screen_off, bool key_pressed, bool on_battery, bool app_open,
                                    int minutes) {
    const bool quiet = minutes > 0 && screen_off && !key_pressed && on_battery && !app_open;
    if (!quiet) {
        counting_ = false;
        if (asleep_) {
            asleep_ = false;
            return Action::Leave;
        }
        return Action::None;
    }
    if (asleep_) {
        return Action::None;
    }
    if (!counting_) {
        counting_ = true;
        since_ = now_s;
        return Action::None;
    }
    if (now_s - since_ >= minutes * 60.0) {
        asleep_ = true;
        return Action::Enter;
    }
    return Action::None;
}

ScreenTimeout::Action ScreenTimeout::update(double now_s, int brightness, bool key_pressed,
                                           double timeout_s) {
    if (!started_) {
        started_ = true;
        last_activity_ = now_s;
        last_brightness_ = brightness;
    }
    // Encenderse la pantalla (de 0 a algo) cuenta como actividad: si no, una app que la
    // enciende sola tras un rato a oscuras se apagaría al instante.
    const bool lit_up = brightness > 0 && last_brightness_ == 0;
    last_brightness_ = brightness;

    if (forced_) {
        if (key_pressed || timeout_s <= 0) {
            forced_ = false;
            last_activity_ = now_s;
            return Action::TurnOn;
        }
        if (brightness > 0) {
            // La ha encendido otro: ya no es nuestra.
            forced_ = false;
            last_activity_ = now_s;
        }
        return Action::None;
    }
    if (key_pressed || lit_up) {
        last_activity_ = now_s;
        return Action::None;
    }
    if (timeout_s <= 0 || brightness <= 0) {
        return Action::None;
    }
    if (now_s - last_activity_ >= timeout_s) {
        forced_ = true;
        saved_ = brightness;
        return Action::TurnOff;
    }
    return Action::None;
}

UsbSwitch usb_switch_state(bool bus_present, const std::vector<std::string>& vendors) {
    if (!bus_present) {
        return UsbSwitch::Unknown;
    }
    for (const auto& vendor : vendors) {
        if (vendor != "1d6b") { // cualquier cosa que no sea un root hub de Linux: el hub interno
            return UsbSwitch::Host;
        }
    }
    return UsbSwitch::Slave;
}

long long irq_count(const std::string& text, const std::string& name) {
    long long total = -1;
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) {
            end = text.size();
        }
        const std::string line = text.substr(start, end - start);
        start = end + 1;
        // « 55:      1234         0  pinctrl-bcm2835  4 Edge      tca8418»: número, cuentas, nombres.
        const size_t colon = line.find(':');
        if (colon == std::string::npos || line.find(name, colon) == std::string::npos) {
            continue;
        }
        long long sum = 0;
        size_t i = colon + 1;
        while (i < line.size()) {
            while (i < line.size() && line[i] == ' ') {
                ++i;
            }
            size_t j = i;
            while (j < line.size() && line[j] >= '0' && line[j] <= '9') {
                ++j;
            }
            if (j == i || (j < line.size() && line[j] != ' ')) {
                break; // se acabaron las columnas de las CPU
            }
            sum += std::stoll(line.substr(i, j - i));
            i = j;
        }
        total = (total < 0 ? 0 : total) + sum;
    }
    return total;
}

int irq_number(const std::string& text, const std::string& name) {
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) {
            end = text.size();
        }
        const std::string line = text.substr(start, end - start);
        start = end + 1;
        const size_t colon = line.find(':');
        if (colon == std::string::npos || line.find(name, colon) == std::string::npos) {
            continue;
        }
        const size_t first = line.find_first_not_of(' ');
        if (first == std::string::npos || first >= colon) {
            continue;
        }
        const std::string number = line.substr(first, colon - first);
        if (number.find_first_not_of("0123456789") != std::string::npos) {
            continue; // «IPI0:», «Err:»…
        }
        return std::atoi(number.c_str());
    }
    return -1;
}

long long sum_counts(const std::string& text) {
    long long sum = -1;
    size_t i = 0;
    while (i < text.size()) {
        if (text[i] >= '0' && text[i] <= '9') {
            size_t j = i;
            while (j < text.size() && text[j] >= '0' && text[j] <= '9') {
                ++j;
            }
            sum = (sum < 0 ? 0 : sum) + std::stoll(text.substr(i, j - i));
            i = j;
        } else {
            ++i;
        }
    }
    return sum;
}

namespace {

// El valor de la línea «KEY=valor» de `text`, o "".
std::string line_value(const std::string& text, const std::string& key) {
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) {
            end = text.size();
        }
        if (text.compare(start, key.size(), key) == 0 && start + key.size() < end && text[start + key.size()] == '=') {
            std::string value = text.substr(start + key.size() + 1, end - start - key.size() - 1);
            while (!value.empty() && (value.back() == '\r' || value.back() == ' ')) {
                value.pop_back();
            }
            return value;
        }
        start = end + 1;
    }
    return "";
}

} // namespace

bool remote_session(const std::string& text) {
    return line_value(text, "REMOTE") == "1" && line_value(text, "STATE") != "closing";
}

long long interface_bytes(const std::string& text, const std::string& iface) {
    // «  wlan0: 123456 789 0 0 0 0 0 0  654321 …»: tras el nombre, 8 columnas de recepción (la
    // primera, bytes) y 8 de envío (la primera, bytes).
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) {
            end = text.size();
        }
        const std::string line = text.substr(start, end - start);
        start = end + 1;
        const size_t colon = line.find(':');
        if (colon == std::string::npos) {
            continue;
        }
        const size_t name_start = line.find_first_not_of(' ');
        if (name_start == std::string::npos || line.substr(name_start, colon - name_start) != iface) {
            continue;
        }
        long long fields[9] = {};
        int count = 0;
        size_t i = colon + 1;
        while (i < line.size() && count < 9) {
            while (i < line.size() && line[i] == ' ') {
                ++i;
            }
            size_t j = i;
            while (j < line.size() && line[j] >= '0' && line[j] <= '9') {
                ++j;
            }
            if (j == i) {
                break;
            }
            fields[count++] = std::stoll(line.substr(i, j - i));
            i = j;
        }
        return count == 9 ? fields[0] + fields[8] : -1;
    }
    return -1;
}

int zeroremote_viewers(const std::string& text) {
    const std::string value = line_value(text, "clients");
    return value.empty() || value[0] < '0' || value[0] > '9' ? 0 : std::atoi(value.c_str());
}

bool NetworkActivity::update(double now_s, long long bytes) {
    const long long before = last_bytes_;
    const double elapsed = now_s - last_s_;
    last_bytes_ = bytes;
    last_s_ = now_s;
    if (before < 0 || bytes < before || elapsed <= 0) {
        return false; // primera lectura, o la interfaz se ha reiniciado
    }
    return static_cast<double>(bytes - before) / elapsed >= min_rate_;
}

int keep_screen_pid(const std::string& text) {
    size_t i = 0;
    while (i < text.size() && (text[i] == ' ' || text[i] == '\n')) {
        ++i;
    }
    size_t j = i;
    while (j < text.size() && text[j] >= '0' && text[j] <= '9') {
        ++j;
    }
    if (j == i || j - i > 9) {
        return -1;
    }
    const int pid = std::atoi(text.substr(i, j - i).c_str());
    return pid > 1 ? pid : -1;
}

MemInfo parse_meminfo(const std::string& text) {
    MemInfo info;
    auto field = [&](const char* key) -> long {
        const std::string k = std::string(key) + ":";
        std::size_t pos = 0;
        while ((pos = text.find(k, pos)) != std::string::npos) {
            if (pos == 0 || text[pos - 1] == '\n') {
                return std::strtol(text.c_str() + pos + k.size(), nullptr, 10) / 1024;
            }
            pos += k.size();
        }
        return -1;
    };
    info.total_mb = field("MemTotal");
    info.available_mb = field("MemAvailable");
    return info;
}

std::string ram_gain_text(const MemInfo& before, const MemInfo& after, long noise_mb) {
    if (before.available_mb < 0 || after.available_mb < 0) {
        return "";
    }
    const long diff = after.available_mb - before.available_mb;
    if (diff < noise_mb && diff > -noise_mb) {
        return "";
    }
    return (diff > 0 ? "+" : "") + std::to_string(diff) + " MB";
}

} // namespace power
