/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace power {

// --- Perfiles de energía: enchufado y con batería, como en los portátiles ---
//
// Cada perfil da un valor a unos pocos ajustes (los de kProfileKeys) y zeropowerd pone los del
// perfil que toca al enchufar o desenchufar el cargador. Los demás ajustes no se tocan: Wi-Fi y
// Tailscale (cortarlos al desenchufar dejaría sin acceso remoto por sorpresa), la memoria de la
// GPU (pide reiniciar) y las salidas de 5 V (dejarían sin corriente un Cap que se esté usando).
//
// Se guardan en ~/.config/zeropower/profiles.conf (aparte de power.conf, que la app reescribe
// entero con sus opciones):
//   auto=1
//   plugged.cpu_max=1000
//   battery.cpu_max=800
//   ...

enum class PowerSource { Unknown, Plugged, Battery };

// Del `status` del medidor de batería: Discharging = con batería; Charging, Full y Not charging
// = enchufado (lleno, o cargando en pausa por temperatura); lo demás (o nada) = no se sabe.
PowerSource source_from_status(const std::string& status);
const char* source_key(PowerSource source);   // "plugged", "battery", "" (prefijo en el fichero)
const char* source_label(PowerSource source); // "Plugged in", "On battery", "Unknown"

// Ajustes que entran en los perfiles, en el orden de la pantalla.
const std::vector<std::string>& profile_keys();
bool is_profile_key(const std::string& key);

struct Profiles {
    bool enabled = false; // «Auto profiles»: sin él, zeropowerd no cambia nada al enchufar
    std::map<std::string, std::string> plugged;
    std::map<std::string, std::string> battery;

    const std::map<std::string, std::string>& for_source(PowerSource source) const;
    std::map<std::string, std::string>& for_source(PowerSource source);
};

// Los de fábrica: enchufado, todo encendido; con batería, lo recortado.
Profiles default_profiles();
// De las líneas de profiles.conf (ver parse_key_values). Lo que falta o no es una opción
// válida del ajuste se queda como en default_profiles().
Profiles profiles_from(const std::map<std::string, std::string>& values);
std::string profiles_text(const Profiles& profiles);

// Lo que hay que cambiar para pasar de `current` (el estado de ahora: el del ayudante y las
// opciones del servicio) al perfil, en el orden de profile_keys(). Lo que el aparato no tiene
// («absent») o no se sabe (falta en `current`) no se toca.
std::vector<std::pair<std::string, std::string>> profile_changes(const std::map<std::string, std::string>& current,
                                                                 const std::map<std::string, std::string>& profile);

// Espera a que el enchufe se quede quieto `settle_s` segundos antes de dar por buena una
// fuente nueva: un cable flojo, o el medidor pasando de Charging a Full, no hacen ir y venir
// los ajustes. update() devuelve la fuente nueva cuando cambia (también la primera vez que
// se sabe), y Unknown si no hay cambio.
class SourceDebouncer {
public:
    explicit SourceDebouncer(double settle_s = 15.0) : settle_s_(settle_s) {}
    PowerSource update(double now_s, PowerSource reading);
    PowerSource stable() const {
        return stable_;
    }

private:
    double settle_s_;
    PowerSource stable_ = PowerSource::Unknown;
    PowerSource candidate_ = PowerSource::Unknown;
    double candidate_since_ = 0;
};

} // namespace power
