/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

namespace model {

// ZeroPower: el menú (Home, una rejilla de 4×2 desde la 0.2.2), la batería, los perfiles y las
// listas de ajustes de cada apartado.
enum class AppPage {
    Home = 0,
    Battery,  // consumo en vivo, carga y tiempo que queda
    Profiles, // perfiles de energía: enchufado y con batería
    Saving,   // «Sleep»: lo que hace zeropowerd (Deep sleep, pantalla, lanzador, batería baja)
    Network,  // Wi-Fi, Tailscale, Bluetooth, Ethernet USB, Avahi, NFS
    Ports,    // escritorio HDMI, salidas de 5 V, LED
    Cpu,      // velocidad máxima, governor, memoria de la GPU
    System,   // servicios de fondo y escrituras en la tarjeta
    Danger,   // «Danger Zone»: undervolt y overclock, bajo tu responsabilidad
};

} // namespace model
