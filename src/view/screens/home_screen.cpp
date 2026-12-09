/*
 * SPDX-License-Identifier: MIT
 */

#include "home_screen.h"

#include "asset_manager.h"
#include "theme.h"

#include <array>
#include <cstddef>

namespace screen {
namespace {

// Un apartado: nombre corto, icono de Phosphor Fill 2.1 (código en la fuente) y su color, al
// estilo de los iconos de iOS: el símbolo en blanco sobre un cuadrado de color.
struct Entry {
    const char* name;
    const char* icon;
    uint32_t color;
};

// El orden tiene que coincidir con BaseViewModel::page_for_menu (por filas, 4 por fila).
constexpr std::array<Entry, viewmodel::BaseViewModel::kMenuCount> kEntries = {{
    {"Battery", "", 0x34C759},  // battery-charging
    {"Profiles", "", 0x0A84FF}, // sliders-horizontal
    {"Sleep", "", 0x5E5CE6},    // moon-stars
    {"Network", "", 0x30B0C7},  // wifi-high
    {"Ports", "", 0xFF9F0A},    // plug
    {"CPU", "", 0xBF5AF2},      // cpu
    {"System", "", 0x8E8E93},   // gear-six
    {"Danger", "", 0xFF3B30},   // warning
}};
constexpr std::size_t kDangerEntry = 7;

constexpr int32_t kColumns = viewmodel::BaseViewModel::kMenuColumns;
constexpr int32_t kCellW = 76;
constexpr int32_t kCellH = 66;
constexpr int32_t kGapX = 3;
constexpr int32_t kGapY = 3;
constexpr int32_t kLeft = (view::kScreenWidth - kColumns * kCellW - (kColumns - 1) * kGapX) / 2;
constexpr int32_t kTop = 3;
constexpr int32_t kTile = 38;

} // namespace

HomeScreen::HomeScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseScreen(view_model, assets) {
    init();
}

HomeScreen::~HomeScreen() = default;

void HomeScreen::build_content(lv_obj_t* content) {
    lv_obj_remove_flag(content, LV_OBJ_FLAG_SCROLLABLE);
    const lv_font_t* icon_font = assets().load_font("Phosphor-Fill.ttf", 24);
    const lv_font_t* name_font = assets().load_standard_font(13);

    for (std::size_t i = 0; i < kEntries.size(); ++i) {
        const int32_t col = static_cast<int32_t>(i) % kColumns;
        const int32_t row = static_cast<int32_t>(i) / kColumns;

        auto* cell = lv_obj_create(content);
        lv_obj_remove_style_all(cell);
        lv_obj_set_size(cell, kCellW, kCellH);
        lv_obj_set_pos(cell, kLeft + col * (kCellW + kGapX), kTop + row * (kCellH + kGapY));
        lv_obj_set_style_radius(cell, 10, 0);
        lv_obj_set_style_border_width(cell, 2, 0);
        lv_obj_remove_flag(cell, LV_OBJ_FLAG_SCROLLABLE);
        cells_[i] = cell;

        auto* tile = lv_obj_create(cell);
        lv_obj_remove_style_all(tile);
        lv_obj_set_size(tile, kTile, kTile);
        lv_obj_align(tile, LV_ALIGN_TOP_MID, 0, 4);
        lv_obj_set_style_radius(tile, 10, 0);
        lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(tile, lv_color_hex(kEntries[i].color), 0);
        lv_obj_remove_flag(tile, LV_OBJ_FLAG_SCROLLABLE);
        tiles_[i] = tile;

        auto* icon = lv_label_create(tile);
        lv_label_set_text(icon, kEntries[i].icon);
        lv_obj_set_style_text_font(icon, icon_font ? icon_font : &lv_font_montserrat_16, 0);
        lv_obj_set_style_text_color(icon, lv_color_white(), 0);
        lv_obj_center(icon);

        auto* name = lv_label_create(cell);
        lv_label_set_text(name, kEntries[i].name);
        lv_obj_set_style_text_font(name, name_font ? name_font : &lv_font_montserrat_14, 0);
        lv_obj_align(name, LV_ALIGN_TOP_MID, 0, kTile + 7);
        names_[i] = name;
    }

    // Al añadir cada observador LVGL lo llama una vez: eso hace el primer pintado.
    lv_subject_add_observer_obj(view_model().menu_index_subject(), refresh_observer, content, this);
    lv_subject_add_observer_obj(view_model().dark_mode_subject(), refresh_observer, content, this);
}

void HomeScreen::refresh() {
    if (!names_.back()) {
        return; // primer aviso de un observador, con la pantalla a medio montar
    }
    const auto colors = view::palette(view_model().is_dark_mode());
    const int selected = view_model().menu_index();

    for (std::size_t i = 0; i < cells_.size(); ++i) {
        const bool is_selected = static_cast<int>(i) == selected;
        const bool danger = i == kDangerEntry;
        // El elegido, con fondo y un borde de su color; los demás, sólo el icono y el nombre.
        lv_obj_set_style_bg_opa(cells_[i], is_selected ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_color(cells_[i], colors.surface, 0);
        lv_obj_set_style_border_opa(cells_[i], is_selected ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_color(cells_[i], lv_color_hex(kEntries[i].color), 0);
        lv_obj_set_style_text_color(names_[i], danger ? lv_color_hex(kEntries[i].color) : colors.text, 0);
    }
}

void HomeScreen::refresh_observer(lv_observer_t* observer, lv_subject_t*) {
    auto* screen = static_cast<HomeScreen*>(lv_observer_get_user_data(observer));
    if (screen) {
        screen->refresh();
    }
}

} // namespace screen
