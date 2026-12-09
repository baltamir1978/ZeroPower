/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "base_screen.h"
#include "battery.h"
#include "power_logic.h"

#include <array>
#include <memory>
#include <string>

namespace screen {

/**
 * Batería: el consumo de ahora (media de los últimos 30 s, que es la cifra que sirve para
 * comparar un ajuste con otro), la carga y cuánto queda a ese ritmo. Abajo, los últimos
 * minutos en barras. R empieza la media de cero (tras cambiar un ajuste). En medio, la
 * posición del interruptor USB del lateral, que en Host gasta unos 90 mA más.
 *
 * Las lecturas (sysfs del medidor, la lista de USB, /proc/meminfo) van en un hilo aparte desde
 * la 0.2.1: en algún aparato una se quedaba colgada y congelaba la pantalla (ZeroPower#4). La
 * pantalla sólo pinta la última que haya llegado; si el hilo se queda atascado, ESC sigue
 * volviendo al menú (el hilo se suelta, no se le espera).
 */
class BatteryScreen : public BaseScreen {
public:
    BatteryScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets);
    ~BatteryScreen() override;

protected:
    void build_content(lv_obj_t* content) override;

private:
    static constexpr int kBars = 60; // un minuto, una barra por segundo

    // Lo que lee el hilo de fondo y recoge la pantalla (ver battery_screen.cpp).
    struct Sampler;

    bool handle_key(uint32_t key);
    void take_sample(); // recoge la lectura nueva, si la hay
    void refresh();

    static void timer_cb(lv_timer_t* timer);
    static void theme_observer_cb(lv_observer_t* observer, lv_subject_t* subject);

    std::shared_ptr<Sampler> sampler_;
    unsigned long last_seq_ = 0; // la última lectura recogida (0: ninguna aún)
    platform::BatteryReading reading_;
    power::CurrentAverage average_{30};
    std::array<double, kBars> history_{};
    int history_count_ = 0;

    lv_obj_t* big_ = nullptr;
    lv_obj_t* unit_ = nullptr;
    lv_obj_t* caption_ = nullptr;
    std::array<lv_obj_t*, 4> lines_{};
    std::array<lv_obj_t*, kBars> bars_{};
    lv_obj_t* hint_ = nullptr;
    lv_obj_t* usb_ = nullptr; // posición del interruptor USB (Host gasta más)
    power::UsbSwitch usb_switch_ = power::UsbSwitch::Unknown;
    lv_obj_t* ram_ = nullptr; // RAM libre (MemAvailable) / total
    power::MemInfo memory_;
    lv_timer_t* timer_ = nullptr;
};

} // namespace screen
