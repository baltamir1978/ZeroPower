/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <cstddef>
#include <deque>
#include <string>
#include <vector>

namespace power {

// --- Batería ---

// Media móvil del consumo: `current_now` del bq27220 salta mucho de un segundo a otro (la
// CPU, la wifi), y una cifra quieta es la que permite comparar un ajuste con otro.
class CurrentAverage {
public:
    explicit CurrentAverage(std::size_t window = 30) : window_(window) {}
    void add(double milliamps);
    void clear() {
        samples_.clear();
    }
    bool empty() const {
        return samples_.empty();
    }
    std::size_t count() const {
        return samples_.size();
    }
    double value() const; // 0 si no hay muestras

private:
    std::size_t window_;
    std::deque<double> samples_;
};

// Horas que quedan con `charge_mah` al consumo `draw_ma` (positivo = gasta). -1 si no se
// puede saber (cargando, o consumo casi nulo).
double hours_left(double charge_mah, double draw_ma);

// "4 h 35 min", "52 min", "—".
std::string format_hours(double hours);

// --- Batería baja ---

// Apaga cuando, descargando, la carga está en el umbral o por debajo en `confirmations`
// lecturas seguidas: una lectura suelta baja (el medidor se recalibra, un pico) no apaga.
class LowBatteryGuard {
public:
    explicit LowBatteryGuard(int confirmations = 3) : confirmations_(confirmations) {}
    // Devuelve true cuando toca apagar.
    bool update(bool discharging, int capacity_percent, int threshold_percent);
    int strikes() const {
        return strikes_;
    }

private:
    int confirmations_;
    int strikes_ = 0;
};

// --- Pantalla apagada ---

// Qué hacer con el lanzador según la pantalla (brillo) y el teclado. Con la pantalla a 0
// durante `delay_s` se entra en reposo (pausar el lanzador, aparcar su audio); una tecla o
// la pantalla encendida despiertan.
class IdleTracker {
public:
    enum class Action { None, Sleep, Wake };

    explicit IdleTracker(double delay_s = 5.0) : delay_s_(delay_s) {}
    // `now_s`: reloj monótono en segundos.
    Action update(double now_s, int brightness, bool key_pressed, bool enabled);
    bool sleeping() const {
        return sleeping_;
    }
    void set_delay(double delay_s) {
        delay_s_ = delay_s;
    }

private:
    double delay_s_;
    bool sleeping_ = false;
    bool dark_ = false;
    double dark_since_ = 0.0;
};

// --- HDMI desconectado ---

// Cuenta cuánto lleva desconectado el HDMI y avisa una vez al pasar `minutes` (0 = nunca).
// Un cable flojo que vuelve antes de tiempo pone la cuenta a cero.
class UnplugTimer {
public:
    // true: es el momento de cerrar el escritorio.
    bool update(double now_s, bool connected, int minutes);

private:
    bool counting_ = false;
    bool fired_ = false;
    double since_ = 0.0;
};

// --- Sueño profundo ---

// «Deep sleep»: con batería, la pantalla apagada y ninguna app abierta durante `minutes`, se
// apagan el Wi-Fi y Tailscale (lo que más gasta en reposo después del propio procesador). Una
// tecla, la pantalla encendida, abrir una app o enchufar el cargador lo despiertan. Una app
// abierta lo impide porque puede estar usando la red (Music mandando a la tele, por ejemplo).
class DeepSleep {
public:
    enum class Action { None, Enter, Leave };

    // `minutes` <= 0: desactivado (y si estaba dormido, despierta).
    Action update(double now_s, bool screen_off, bool key_pressed, bool on_battery, bool app_open, int minutes);
    bool asleep() const {
        return asleep_;
    }

private:
    bool asleep_ = false;
    bool counting_ = false;
    double since_ = 0.0;
};

// --- Tiempo de pantalla ---

// Red de seguridad: la pantalla la apaga el lanzador (su salvapantallas), pero si no lo hace
// (una app abierta, o el lanzador se queda despierto) se quedaría encendida hasta agotar la
// batería. Con la pantalla encendida y `timeout_s` sin teclas, la apaga el servicio; la
// siguiente tecla le devuelve el brillo que tenía. Si otro la enciende mientras tanto (una
// app, el lanzador), deja de ser cosa nuestra y se vuelve a contar desde ahí.
class ScreenTimeout {
public:
    enum class Action { None, TurnOff, TurnOn };

    // `brightness` < 0: no hay pantalla que mirar. `timeout_s` <= 0: desactivado.
    Action update(double now_s, int brightness, bool key_pressed, double timeout_s);
    bool forced_off() const {
        return forced_;
    }
    // El brillo que había al apagarla (para TurnOn y para dejarlo como estaba al parar).
    int saved_brightness() const {
        return saved_;
    }

private:
    bool started_ = false;
    bool forced_ = false;
    int saved_ = 0;
    int last_brightness_ = -1;
    double last_activity_ = 0.0;
};

/**
 * Posición del interruptor USB del lateral (Host/Slave). En Host está encendido el hub USB
 * interno (y con él el chip Ethernet, el USB-A, el USB-C de salida y el USB de los Cap); en
 * Slave el hub se desconecta y el controlador del CM0 se queda sin nada que atender: gasta
 * unos 90 mA menos (medido: 286 → 198 mA con la pantalla apagada). No hay un GPIO que lo diga,
 * pero se nota en el bus: en Host hay al menos un aparato que no es un root hub.
 */
enum class UsbSwitch { Unknown, Host, Slave };

/**
 * `vendors`: idVendor de cada aparato de /sys/bus/usb/devices (los root hubs son 1d6b).
 * `bus_present`: si hay bus USB (en el simulador o en otro aparato puede no haberlo).
 */
UsbSwitch usb_switch_state(bool bus_present, const std::vector<std::string>& vendors);

/**
 * Cuántas interrupciones lleva un controlador según `/proc/interrupts` (`text`): la suma de las
 * columnas de cada CPU en las líneas cuyo nombre (lo del final) contiene `name`. -1 si no hay.
 *
 * Para despertar con el teclado aunque otra app se lo quede en exclusiva (`EVIOCGRAB`, como hace
 * cardputer-remote): las teclas ya no llegan a ZeroPower, pero cada una sigue siendo una
 * interrupción del TCA8418, que el kernel cuenta igual.
 */
long long irq_count(const std::string& text, const std::string& name);
// El número de la interrupción de `name` en /proc/interrupts («55» en « 55: … tca8418»), o -1.
// Con él basta leer /sys/kernel/irq/<n>/per_cpu_count, mucho más corto que /proc/interrupts.
int irq_number(const std::string& text, const std::string& name);
// La suma de «12,0,3,4» (per_cpu_count); -1 si no hay ningún número.
long long sum_counts(const std::string& text);

// --- ¿Se está usando el aparato por la red? (para no dormir el Wi-Fi debajo de alguien) ---

// Un fichero de /run/systemd/sessions (`text`): ¿es una sesión remota viva (ssh, también la de
// un rsync o un scp)? Las que se están cerrando no cuentan.
bool remote_session(const std::string& text);
// Bytes recibidos + enviados por `iface` según /proc/net/dev (`text`); -1 si no está.
long long interface_bytes(const std::string& text, const std::string& iface);
// `clients=` del fichero de estado de ZeroRemote (cuántos miran la pantalla); 0 si no hay.
int zeroremote_viewers(const std::string& text);

/**
 * Tráfico de red entre dos lecturas: «hay actividad» si la media pasa de `min_bytes_per_s`.
 * El goteo de Tailscale y del Wi-Fi en reposo son unos cientos de bytes por segundo; una copia de
 * archivos, una descarga o música a la tele, decenas de KB. La primera lectura no dice nada.
 */
class NetworkActivity {
public:
    explicit NetworkActivity(double min_bytes_per_s = 8 * 1024.0) : min_rate_(min_bytes_per_s) {}
    bool update(double now_s, long long bytes);

private:
    double min_rate_;
    double last_s_ = 0.0;
    long long last_bytes_ = -1;
};

// El PID de `$XDG_RUNTIME_DIR/zeropower-keep-screen` (`text`), o -1. Una app que enseña algo que
// se mira sin tocar (un vídeo) escribe ahí su PID y lo borra al acabar: mientras el fichero
// exista y ese proceso viva, zeropowerd no apaga la pantalla por tiempo.
int keep_screen_pid(const std::string& text);

/**
 * La memoria según `/proc/meminfo` (`text`), en MB. `available` es `MemAvailable`: lo que las
 * apps pueden usar sin tirar de la swap, que es lo que liberan el escritorio HDMI, el
 * Bluetooth o la memoria de la GPU. -1 en lo que no esté.
 */
struct MemInfo {
    long total_mb = -1;
    long available_mb = -1;
};
MemInfo parse_meminfo(const std::string& text);

// «+23 MB» / «-4 MB» de RAM libre tras un cambio; vacío si no se sabe o si la diferencia es
// menor que `noise_mb` (MemAvailable baila unos MB sin que se toque nada: en cpzero, apagar el
// Bluetooth marcó -4 MB).
std::string ram_gain_text(const MemInfo& before, const MemInfo& after, long noise_mb = 5);

} // namespace power
