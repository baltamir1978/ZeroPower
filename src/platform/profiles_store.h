/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "power_profiles.h"

#include <map>
#include <string>

// Los perfiles de energía en disco (~/.config/zeropower/profiles.conf) y lo que cuenta
// zeropowerd de ellos ($XDG_RUNTIME_DIR/zeropower-profile). Lo usan la pantalla Profiles y las
// listas de ajustes, que guardan en el perfil del modo de ahora lo que se cambia a mano.
namespace platform {

std::string profiles_path();
power::Profiles load_profiles();
// Temporal + rename. false si no se puede escribir.
bool save_profiles(const power::Profiles& profiles);

// Lo que escribe zeropowerd: «source» (plugged/battery) y «state» (applied, password, skipped, off).
std::map<std::string, std::string> read_profile_state();
// En qué modo está: el que dice zeropowerd y, si no dice nada, el del medidor de la batería.
power::PowerSource current_power_source();

} // namespace platform
