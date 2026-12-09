/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace power {

// De códigos evdev a caracteres, sin LVGL: lo usan la app (linux_input) y zeropowerd, que pide
// la contraseña de sudo en la pantalla al cambiar de perfil.

constexpr std::size_t kKeyCodes = 256; // los del teclado del Cardputer y los de un PC caben

// La capa Sym del Cardputer manda códigos propios para cada signo (el 51, la coma de un PC,
// aquí es «&»). Se leen de su mapa de teclas, que trae el sistema:
constexpr const char* kCardputerKeymap = "/usr/share/keymaps/tca8418_keypad_m5stack_keymap.map";
using SymbolTable = std::array<std::uint32_t, kKeyCodes>;
// Del texto del mapa («keycode 51 = ampersand»); si no trae ninguno, los de la versión de hoy.
SymbolTable cardputer_symbols_from(const std::string& keymap_text);
// La del sistema (leída una vez).
const SymbolTable& cardputer_symbols();

// El carácter imprimible de una tecla, o 0 (Enter, flechas, Esc… no lo son). `cardputer`: el
// teclado del Cardputer, con su capa Sym; si no, un teclado de PC con distribución de EE. UU.
std::uint32_t key_char(std::uint16_t code, bool shift, bool cardputer, const SymbolTable& symbols);

} // namespace power
