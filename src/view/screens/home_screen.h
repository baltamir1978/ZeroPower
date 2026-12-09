/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "base_screen.h"

#include <array>

namespace screen {

/**
 * El menú: una rejilla de 4×2 con un icono de color por apartado (como el lanzador).
 * resaltada la lleva el viewmodel (`menu_index`); ENTER entra en ella.
 */
class HomeScreen : public BaseScreen {
public:
    HomeScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets);
    ~HomeScreen() override;

protected:
    void build_content(lv_obj_t* content) override;

private:
    void refresh();
    static void refresh_observer(lv_observer_t* observer, lv_subject_t* subject);

    static constexpr std::size_t kMenuEntries = viewmodel::BaseViewModel::kMenuCount;
    std::array<lv_obj_t*, kMenuEntries> cells_{};
    std::array<lv_obj_t*, kMenuEntries> tiles_{}; // el cuadrado de color con el icono
    std::array<lv_obj_t*, kMenuEntries> names_{};
};

} // namespace screen
