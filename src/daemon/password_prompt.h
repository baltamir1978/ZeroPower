/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "sudo_password.h"

#include <functional>
#include <string>
#include <vector>

// La contraseña de sudo pedida por zeropowerd en la pantalla, sin LVGL: al enchufar o
// desenchufar, si el perfil nuevo cambia ajustes del sistema y sudo pide contraseña.
//
// Quien llama ya ha pausado el lanzador y la app abierta (pintan en el mismo framebuffer). Aquí
// se pone la imagen hecha con Tools/generar_pantallas.py, se pintan los puntos encima y se
// leen las teclas con los teclados en exclusiva (EVIOCGRAB): así lo tecleado no llega a la app
// que esté debajo cuando despierte (una terminal, por ejemplo). Si no se pueden coger todos en
// exclusiva (otra app ya lo ha hecho), no se pide nada.
namespace zeropowerd {

enum class PromptResult {
    Applied,  // la contraseña valió y se aplicó
    Skipped,  // ESC, o un minuto sin teclas
    NoScreen, // no se pudo pintar o coger el teclado: no se ha pedido
};

// `profile`: "plugged" o "battery" (elige la imagen). `keyboards`: los descriptores de los
// teclados abiertos por el servicio. `cardputer`: si cada uno es el del Cardputer (capa Sym).
// `try_password` recibe la línea para `sudo -S` (contraseña y salto de línea; la borra al
// acabar) y dice si valió: Ok sigue, WrongPassword vuelve a pedirla, lo demás termina.
PromptResult ask_password(const std::string& profile, const std::vector<int>& keyboards,
                          const std::vector<bool>& cardputer,
                          const std::function<power::SudoOutcome(std::string&)>& try_password);

} // namespace zeropowerd
