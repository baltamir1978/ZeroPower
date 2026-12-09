/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "base_screen.h"
#include "power_profiles.h"
#include "theme.h"

#include <array>
#include <string>

namespace screen {

/**
 * Perfiles de energía, como en los portátiles: lo que se pone al enchufar el cargador
 * (Plugged in) y al desenchufarlo (On battery). La primera fila enciende o apaga «Auto
 * profiles»; en las demás, Z/C elige la columna y ENTER cambia el valor. Se guarda al momento
 * en profiles.conf y zeropowerd hace el resto (si el perfil cambiado es el de ahora, lo pone
 * ya). La contraseña de sudo, si hace falta, la pide el servicio en la pantalla.
 */
class ProfilesScreen : public BaseScreen {
public:
    ProfilesScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets);
    ~ProfilesScreen() override;

protected:
    void build_content(lv_obj_t* content) override;

private:
    static constexpr int kMaxRows = 4;

    bool handle_key(uint32_t key);
    void save();
    void refresh();
    int row_count() const; // «Auto profiles» y un ajuste por fila

    static void timer_cb(lv_timer_t* timer);
    static void theme_observer_cb(lv_observer_t* observer, lv_subject_t* subject);

    power::Profiles profiles_;
    int row_ = 0;
    int first_ = 0;
    power::PowerSource column_ = power::PowerSource::Battery; // la que se edita
    std::string message_;
    bool message_error_ = false;

    lv_obj_t* header_ = nullptr;
    lv_obj_t* head_plugged_ = nullptr;
    lv_obj_t* head_battery_ = nullptr;
    std::array<lv_obj_t*, kMaxRows> row_boxes_{};
    std::array<lv_obj_t*, kMaxRows> row_titles_{};
    std::array<lv_obj_t*, kMaxRows> row_plugged_{};
    std::array<lv_obj_t*, kMaxRows> row_battery_{};
    lv_obj_t* auto_switch_ = nullptr;
    lv_obj_t* scroll_track_ = nullptr;
    lv_obj_t* scroll_thumb_ = nullptr;
    lv_obj_t* hint_ = nullptr;
    lv_obj_t* status_ = nullptr;
    lv_timer_t* timer_ = nullptr;
};

} // namespace screen
