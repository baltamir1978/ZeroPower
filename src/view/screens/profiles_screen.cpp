/*
 * SPDX-License-Identifier: MIT
 */

#include "profiles_screen.h"

#include "asset_manager.h"
#include "battery.h"
#include "power_settings.h"
#include "process.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>

#include <unistd.h>

namespace screen {
namespace {

namespace fs = std::filesystem;

constexpr int32_t kW = view::kScreenWidth;
constexpr int32_t kMargin = 6;
constexpr int32_t kRowH = 17;
constexpr int32_t kHeaderH = 14;
constexpr int32_t kTop = 2;
constexpr int32_t kBarW = 3;
constexpr int32_t kBarGap = 3;
// Las dos columnas de valores, a la derecha de cada fila (x dentro de la fila).
constexpr int32_t kColW = 62;
constexpr int32_t kBatteryX = -4;            // desde la derecha
constexpr int32_t kPluggedX = -4 - kColW - 4; // desde la derecha

const lv_color_t kSwitchOn = lv_color_hex(0x34C759);
const lv_color_t kWarnColor = lv_color_hex(0xF9A825);
const lv_color_t kErrorColor = lv_color_hex(0xE53935);

std::string config_dir() {
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    const char* home = std::getenv("HOME");
    const std::string root = (xdg && *xdg) ? xdg : std::string(home ? home : "/tmp") + "/.config";
    return root + "/zeropower";
}

std::string profiles_path() {
    return config_dir() + "/profiles.conf";
}

// Lo que escribe zeropowerd: en qué modo está y si pudo poner el perfil.
std::map<std::string, std::string> read_state() {
    const char* run = std::getenv("XDG_RUNTIME_DIR");
    const std::string dir = run && *run ? run : "/run/user/" + std::to_string(::getuid());
    return power::parse_key_values(platform::read_text_file(dir + "/zeropower-profile"));
}

void set_text(lv_obj_t* label, const std::string& text) {
    const char* current = lv_label_get_text(label);
    if (!current || text != current) {
        lv_label_set_text(label, text.c_str());
    }
}

// En las columnas no cabe todo: «Auto-suspend» → «Auto».
std::string short_label(const std::string& key, const std::string& value) {
    const power::SettingInfo* info = power::find_setting(key);
    if (!info) {
        return value;
    }
    const std::string label = power::option_label(*info, value);
    if (label == "Auto-suspend") {
        return "Auto";
    }
    if (label == "Conservative") {
        return "Conserv.";
    }
    if (label == "Performance") {
        return "Perform.";
    }
    return label;
}

} // namespace

ProfilesScreen::ProfilesScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseScreen(view_model, assets),
      profiles_(power::profiles_from(power::parse_key_values(platform::read_text_file(profiles_path())))) {
    init();
    this->view_model().set_page_handlers(this, [this](uint32_t key) { return handle_key(key); },
                                         []() { return false; });
}

ProfilesScreen::~ProfilesScreen() {
    view_model().clear_page_handlers(this);
    if (timer_) {
        lv_timer_delete(timer_);
    }
}

int ProfilesScreen::row_count() const {
    return 1 + static_cast<int>(power::profile_keys().size());
}

void ProfilesScreen::build_content(lv_obj_t* content) {
    lv_obj_remove_flag(content, LV_OBJ_FLAG_SCROLLABLE);
    const lv_font_t* title_font = assets().load_standard_font(13);
    const lv_font_t* value_font = assets().load_standard_font(12, app::StandardFontWeight::Regular);
    const lv_font_t* small = assets().load_standard_font(11, app::StandardFontWeight::Regular);
    const lv_font_t* fallback = &lv_font_montserrat_12;

    const int32_t row_w = kW - 2 * kMargin - kBarW - kBarGap;

    header_ = lv_label_create(content);
    lv_obj_set_style_text_font(header_, small ? small : fallback, 0);
    lv_obj_set_pos(header_, kMargin + 5, kTop);
    head_plugged_ = lv_label_create(content);
    head_battery_ = lv_label_create(content);
    for (auto* head : {head_plugged_, head_battery_}) {
        lv_obj_set_style_text_font(head, small ? small : fallback, 0);
        lv_obj_set_width(head, kColW);
        lv_obj_set_style_text_align(head, LV_TEXT_ALIGN_CENTER, 0);
    }
    lv_label_set_text(head_plugged_, "Plugged");
    lv_label_set_text(head_battery_, "Battery");
    lv_obj_set_pos(head_plugged_, kMargin + row_w + kPluggedX - kColW, kTop);
    lv_obj_set_pos(head_battery_, kMargin + row_w + kBatteryX - kColW, kTop);

    for (int i = 0; i < kMaxRows; ++i) {
        auto* box = lv_obj_create(content);
        lv_obj_remove_style_all(box);
        lv_obj_set_size(box, row_w, kRowH);
        lv_obj_set_pos(box, kMargin, kTop + kHeaderH + i * kRowH);
        lv_obj_set_style_radius(box, 3, 0);
        lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);
        row_boxes_[i] = box;

        row_titles_[i] = lv_label_create(box);
        lv_obj_set_style_text_font(row_titles_[i], title_font ? title_font : fallback, 0);
        lv_obj_align(row_titles_[i], LV_ALIGN_LEFT_MID, 5, 0);

        row_plugged_[i] = lv_label_create(box);
        row_battery_[i] = lv_label_create(box);
        for (auto* value : {row_plugged_[i], row_battery_[i]}) {
            lv_obj_set_style_text_font(value, value_font ? value_font : fallback, 0);
            lv_obj_set_width(value, kColW);
            lv_obj_set_style_text_align(value, LV_TEXT_ALIGN_CENTER, 0);
            lv_label_set_long_mode(value, LV_LABEL_LONG_CLIP);
        }
        lv_obj_align(row_plugged_[i], LV_ALIGN_RIGHT_MID, kPluggedX, 0);
        lv_obj_align(row_battery_[i], LV_ALIGN_RIGHT_MID, kBatteryX, 0);
    }

    // El interruptor de «Auto profiles» (en la fila que la enseñe), como los de las listas.
    auto_switch_ = lv_switch_create(content);
    lv_obj_set_size(auto_switch_, 28, 14);
    lv_obj_remove_flag(auto_switch_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_anim_duration(auto_switch_, 0, 0);
    lv_obj_set_style_bg_color(auto_switch_, lv_color_hex(0x8E8E93), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(auto_switch_, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(auto_switch_, kSwitchOn, LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(auto_switch_, lv_color_white(), LV_PART_KNOB);
    lv_obj_set_style_pad_all(auto_switch_, -2, LV_PART_KNOB);

    const int n = row_count();
    scroll_track_ = lv_obj_create(content);
    lv_obj_remove_style_all(scroll_track_);
    lv_obj_set_size(scroll_track_, kBarW, kMaxRows * kRowH);
    lv_obj_set_pos(scroll_track_, kW - kMargin - kBarW, kTop + kHeaderH);
    lv_obj_set_style_radius(scroll_track_, kBarW / 2 + 1, 0);
    lv_obj_set_style_bg_opa(scroll_track_, LV_OPA_COVER, 0);
    lv_obj_remove_flag(scroll_track_, LV_OBJ_FLAG_SCROLLABLE);
    scroll_thumb_ = lv_obj_create(scroll_track_);
    lv_obj_remove_style_all(scroll_thumb_);
    lv_obj_set_size(scroll_thumb_, kBarW, kMaxRows * kRowH * kMaxRows / n);
    lv_obj_set_style_radius(scroll_thumb_, kBarW / 2 + 1, 0);
    lv_obj_set_style_bg_opa(scroll_thumb_, LV_OPA_COVER, 0);

    hint_ = lv_label_create(content);
    lv_obj_set_style_text_font(hint_, small ? small : fallback, 0);
    lv_label_set_long_mode(hint_, LV_LABEL_LONG_DOT);
    lv_obj_set_size(hint_, kW - 2 * kMargin - 6, 14); // una línea: debajo va la de estado
    lv_obj_set_pos(hint_, kMargin + 3, kTop + kHeaderH + kMaxRows * kRowH + 2);

    status_ = lv_label_create(content);
    lv_obj_set_style_text_font(status_, small ? small : fallback, 0);
    lv_label_set_long_mode(status_, LV_LABEL_LONG_CLIP);
    lv_obj_set_width(status_, kW - 2 * kMargin - 6);
    lv_obj_align(status_, LV_ALIGN_BOTTOM_LEFT, kMargin + 3, -2);

    lv_subject_add_observer_obj(view_model().dark_mode_subject(), theme_observer_cb, content, this);
    timer_ = lv_timer_create(timer_cb, 500, this); // el modo de ahora, que escribe el servicio
    refresh();
}

bool ProfilesScreen::handle_key(uint32_t key) {
    const int n = row_count();
    switch (key) {
        case LV_KEY_UP:
        case 'f':
        case 'F':
            row_ = (row_ + n - 1) % n;
            break;
        case LV_KEY_DOWN:
        case 'x':
        case 'X':
            row_ = (row_ + 1) % n;
            break;
        case LV_KEY_LEFT:
        case 'z':
        case 'Z':
        case LV_KEY_RIGHT:
        case 'c':
        case 'C':
            if (row_ == 0) {
                profiles_.enabled = !profiles_.enabled;
                save();
            } else {
                column_ = (key == LV_KEY_LEFT || key == 'z' || key == 'Z') ? power::PowerSource::Plugged
                                                                          : power::PowerSource::Battery;
            }
            break;
        case LV_KEY_ENTER:
        case '\r':
        case ' ':
            if (row_ == 0) {
                profiles_.enabled = !profiles_.enabled;
            } else {
                const std::string& k = power::profile_keys()[static_cast<std::size_t>(row_ - 1)];
                const power::SettingInfo* info = power::find_setting(k);
                auto& profile = profiles_.for_source(column_);
                if (info) {
                    profile[k] = power::step_option(*info, profile[k], 1);
                }
            }
            save();
            break;
        default:
            return false;
    }
    refresh();
    return true;
}

void ProfilesScreen::save() {
    std::error_code ec;
    fs::create_directories(config_dir(), ec);
    const std::string path = profiles_path();
    const std::string tmp = path + ".tmp";
    bool ok = false;
    {
        std::ofstream out(tmp, std::ios::trunc);
        ok = static_cast<bool>(out << power::profiles_text(profiles_));
    }
    ok = ok && std::rename(tmp.c_str(), path.c_str()) == 0;
    if (!ok) {
        message_ = "Cannot save " + path;
        message_error_ = true;
    } else if (!profiles_.enabled) {
        message_ = "Auto profiles off: nothing changes on its own";
        message_error_ = false;
    } else {
        message_ = "Saved · applied by zeropowerd";
        message_error_ = false;
    }
}

void ProfilesScreen::refresh() {
    if (!status_) {
        return;
    }
    const auto colors = view::palette(view_model().is_dark_mode());
    const int n = row_count();

    // El modo de ahora: el que dice zeropowerd; si no dice nada, el del medidor.
    const auto state = read_state();
    auto source = power::PowerSource::Unknown;
    const auto s = state.find("source");
    if (s != state.end()) {
        source = s->second == "plugged" ? power::PowerSource::Plugged
                 : s->second == "battery" ? power::PowerSource::Battery
                                          : power::PowerSource::Unknown;
    }
    if (source == power::PowerSource::Unknown) {
        source = power::source_from_status(platform::read_battery_brief(platform::find_battery_dir()).status);
    }
    std::string header = std::string("Now: ") + power::source_label(source);
    const auto st = state.find("state");
    const std::string how = st != state.end() ? st->second : "";
    if (profiles_.enabled) {
        if (how == "applied") {
            header += " · applied";
        } else if (how == "password") {
            header += " · waiting for password";
        } else if (how == "skipped") {
            header += " · not applied";
        }
    }
    set_text(header_, header);
    lv_obj_set_style_text_color(header_, how == "skipped" && profiles_.enabled ? kWarnColor : colors.text_disabled, 0);
    // La columna del modo de ahora, resaltada.
    lv_obj_set_style_text_color(head_plugged_, source == power::PowerSource::Plugged ? colors.text : colors.text_disabled, 0);
    lv_obj_set_style_text_color(head_battery_, source == power::PowerSource::Battery ? colors.text : colors.text_disabled, 0);

    if (row_ < first_) {
        first_ = row_;
    } else if (row_ >= first_ + kMaxRows) {
        first_ = row_ - kMaxRows + 1;
    }
    lv_obj_set_style_bg_color(scroll_track_, colors.border, 0);
    lv_obj_set_style_bg_color(scroll_thumb_, colors.text_disabled, 0);
    lv_obj_set_y(scroll_thumb_, (lv_obj_get_height(scroll_track_) - lv_obj_get_height(scroll_thumb_)) * first_ /
                                    (n - kMaxRows));

    lv_obj_add_flag(auto_switch_, LV_OBJ_FLAG_HIDDEN);
    for (int i = 0; i < kMaxRows; ++i) {
        const int index = first_ + i;
        const bool selected = index == row_;
        lv_obj_set_style_bg_opa(row_boxes_[i], selected ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_color(row_boxes_[i], colors.primary, 0);
        const lv_color_t text = selected ? colors.background : colors.text;
        lv_obj_set_style_text_color(row_titles_[i], text, 0);
        if (index == 0) {
            set_text(row_titles_[i], "Auto profiles");
            set_text(row_plugged_[i], "");
            set_text(row_battery_[i], "");
            lv_obj_remove_flag(auto_switch_, LV_OBJ_FLAG_HIDDEN);
            lv_obj_align_to(auto_switch_, row_boxes_[i], LV_ALIGN_RIGHT_MID, -8, 0);
            if (profiles_.enabled) {
                lv_obj_add_state(auto_switch_, LV_STATE_CHECKED);
            } else {
                lv_obj_remove_state(auto_switch_, LV_STATE_CHECKED);
            }
            lv_obj_set_style_bg_color(auto_switch_, kSwitchOn, LV_PART_INDICATOR | LV_STATE_CHECKED);
            lv_obj_set_style_border_width(auto_switch_, selected ? 1 : 0, LV_PART_MAIN);
            lv_obj_set_style_border_color(auto_switch_, colors.background, LV_PART_MAIN);
            continue;
        }
        const std::string& k = power::profile_keys()[static_cast<std::size_t>(index - 1)];
        const power::SettingInfo* info = power::find_setting(k);
        set_text(row_titles_[i], info ? info->title : k);
        const std::string plugged = short_label(k, profiles_.plugged[k]);
        const std::string battery = short_label(k, profiles_.battery[k]);
        // En la fila elegida, la columna que se edita va entre ‹ ›.
        const bool edit_plugged = selected && column_ == power::PowerSource::Plugged;
        const bool edit_battery = selected && column_ == power::PowerSource::Battery;
        set_text(row_plugged_[i], edit_plugged ? "‹" + plugged + "›" : plugged);
        set_text(row_battery_[i], edit_battery ? "‹" + battery + "›" : battery);
        const lv_color_t dim = selected ? colors.background : colors.text_disabled;
        const lv_color_t off = profiles_.enabled ? text : dim;
        lv_obj_set_style_text_color(row_plugged_[i], off, 0);
        lv_obj_set_style_text_color(row_battery_[i], off, 0);
    }

    if (row_ == 0) {
        set_text(hint_, "Switch settings when the charger goes in or out.");
    } else {
        const power::SettingInfo* info =
            power::find_setting(power::profile_keys()[static_cast<std::size_t>(row_ - 1)]);
        set_text(hint_, info ? info->hint : "");
    }
    lv_obj_set_style_text_color(hint_, colors.text_disabled, 0);

    std::string status = message_;
    lv_color_t color = message_error_ ? kErrorColor : colors.text_disabled;
    if (status.empty()) {
        status = row_ == 0 ? "ENTER switch   F/X move" : "Z/C column   ENTER change   F/X move";
    }
    set_text(status_, status);
    lv_obj_set_style_text_color(status_, color, 0);
}

void ProfilesScreen::timer_cb(lv_timer_t* timer) {
    auto* screen = static_cast<ProfilesScreen*>(lv_timer_get_user_data(timer));
    if (screen) {
        screen->refresh();
    }
}

void ProfilesScreen::theme_observer_cb(lv_observer_t* observer, lv_subject_t*) {
    auto* screen = static_cast<ProfilesScreen*>(lv_observer_get_user_data(observer));
    if (screen) {
        screen->refresh();
    }
}

} // namespace screen
