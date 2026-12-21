/*
 * SPDX-License-Identifier: MIT
 */

// zeropowerd: lo que ZeroPower hace mientras usas el aparato. Es un servicio del sistema que
// corre como el usuario del aparato (User=1000, el del lanzador), no como root:
//
// - Pantalla apagada (brillo 0) durante `idle_delay` s (5 por defecto): pausa el lanzador
//   (SIGSTOP) y aparca su audio en un sumidero nulo para que el amplificador y la tarjeta de
//   sonido duerman (cada cosa con su ajuste: `idle_launcher`, `idle_audio`). Una tecla o
//   la pantalla encendida lo despiertan. Si hay una app abierta desde el lanzador, no se
//   pausa nada (la app seguiría sin pantalla, pero quizá sonando o grabando).
// - «Quiet launcher»: el audio del lanzador aparcado siempre (sin sonido de teclas).
// - Batería baja: tras tres lecturas seguidas en el umbral, pone un aviso en la pantalla
//   (pausando el lanzador y la app abierta para que no lo tapen) y, a los 10 s, apaga
//   ordenadamente. Si en esos 10 s se enchufa el cargador, no apaga y lo deja todo como
//   estaba. Al final del apagado el controlador del panel deja la pantalla en negro.
// - Tiempo de pantalla: si la pantalla sigue encendida tras `screen_timeout` sin teclas (el
//   lanzador no la ha apagado, o hay una app abierta), la apaga él; una tecla la enciende.
// - Con Desk Mode: cierra su escritorio HDMI (una unidad de usuario) cuando el HDMI lleva
//   `desktop_unplug` minutos desconectado.
// - Sueño profundo (`deep_sleep` minutos): con batería, la pantalla apagada y ninguna app abierta
//   ese tiempo, apaga el Wi-Fi y Tailscale con el ayudante (sleep-enter); una tecla, la pantalla
//   encendida, una app o el cargador los vuelven a encender (sleep-leave, también al arrancar).
// - Perfiles de energía (profiles.conf, con «Auto profiles»): al enchufar o desenchufar el
//   cargador (15 s quieto, para que un cable flojo no lo haga ir y venir) pone los ajustes del
//   perfil que toca: los suyos en power.conf y los del sistema con el ayudante por sudo. Si
//   sudo pide contraseña, la pide en la pantalla en cuanto está encendida (password_prompt).
//
// Las ideas (y las medidas de cuánto ahorra cada una) son de cz-battery-saver
// (github.com/InstantComet/cz-battery-saver, MIT); el código es propio.
//
// Gasto propio: duerme en poll() sobre el teclado con 1 s de tope (2 s con la pantalla apagada;
// 0,3 s sólo si otra app tiene el teclado en exclusiva); mira la app abierta cada 2 s, si está
// enchufado cada 5 s (sólo `status` del medidor), la batería cada 20 s (`status` y `capacity`) y
// sus opciones cada 3 s. Las teclas por interrupciones, en /sys/kernel/irq/<n>/per_cpu_count.

#include "battery.h"
#include "framebuffer.h"
#include "password_prompt.h"
#include "power_logic.h"
#include "power_profiles.h"
#include "power_settings.h"
#include "process.h"
#include "sudo_password.h"

#include <chrono>
#include <csignal>
#include <fstream>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <sys/stat.h>
#include <vector>

#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace {

namespace fs = std::filesystem;

volatile std::sig_atomic_t g_stop = 0;

void on_signal(int) {
    g_stop = 1;
}

double now_s() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

void say(const char* fmt, const std::string& arg = "") {
    std::fprintf(stderr, "zeropowerd: ");
    std::fprintf(stderr, fmt, arg.c_str());
    std::fprintf(stderr, "\n");
    std::fflush(stderr);
}

std::string config_dir() {
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    const char* home = std::getenv("HOME");
    const std::string root = (xdg && *xdg) ? xdg : std::string(home ? home : "/tmp") + "/.config";
    return root + "/zeropower";
}

std::string config_path() {
    return config_dir() + "/power.conf";
}

long long mtime_of(const std::string& path) {
    struct stat st{};
    return ::stat(path.c_str(), &st) == 0 ? static_cast<long long>(st.st_mtime) : 0;
}

// Escribe con temporal + rename, como la app: quien lea a la vez ve el fichero entero.
bool write_file_atomic(const std::string& path, const std::string& text) {
    const std::string tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        if (!(out << text)) {
            return false;
        }
    }
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}

// --- Perfiles de energía ---

constexpr const char* kHelper = "/usr/lib/zeropower/zeropower-helper";

// Lo que la app enseña del perfil (en qué modo está y si se pudo aplicar). En /run/user: se
// borra al apagar, como el estado que describe.
std::string profile_state_path() {
    const char* run = std::getenv("XDG_RUNTIME_DIR");
    return std::string(run && *run ? run : "/tmp") + "/zeropower-profile";
}

void write_profile_state(power::PowerSource source, const std::string& state) {
    write_file_atomic(profile_state_path(),
                      std::string("source=") + power::source_key(source) + "\nstate=" + state + "\n");
}

// Una orden del ayudante sin argumentos (sleep-enter, sleep-leave) por sudo -n.
power::SudoOutcome helper_command(const std::string& command) {
    const auto r = platform::run_process({"env", "LC_ALL=C", "sudo", "-n", kHelper, command});
    return power::classify_sudo(r.exit_code, r.output);
}

// Un ajuste del sistema con el ayudante por sudo: sin contraseña (`password_line` vacía) o con
// ella por la entrada estándar (sudo -S).
power::SudoOutcome helper_set(const std::string& key, const std::string& value, const std::string& password_line) {
    std::vector<std::string> cmd = {"env", "LC_ALL=C", "sudo"};
    if (password_line.empty()) {
        cmd.push_back("-n");
    } else {
        cmd.insert(cmd.end(), {"-S", "-p", ""});
    }
    cmd.insert(cmd.end(), {kHelper, "set", key, value});
    const auto r = platform::run_process(cmd, password_line);
    return power::classify_sudo(r.exit_code, r.output);
}

// --- Lanzador ---

pid_t find_launcher() {
    DIR* proc = ::opendir("/proc");
    if (!proc) {
        return -1;
    }
    pid_t found = -1;
    while (dirent* e = ::readdir(proc)) {
        const pid_t pid = static_cast<pid_t>(std::atoi(e->d_name));
        if (pid <= 0) {
            continue;
        }
        const std::string cmd = platform::read_text_file("/proc/" + std::to_string(pid) + "/cmdline");
        if (cmd.find("M5CardputerZero-APPLaunch") != std::string::npos && cmd.rfind("/", 0) == 0) {
            found = pid;
            break;
        }
    }
    ::closedir(proc);
    return found;
}

// ¿Tiene el lanzador una app abierta? Devuelve el nombre del primer hijo vivo, o "".
// Los zombis no cuentan: el lanzador lanza `nmcli` y compañía de vez en cuando, y si se le
// pausa justo después, el hijo terminado se queda sin recoger y parecería una app abierta.
std::string open_app(pid_t parent) {
    const std::string children =
        platform::read_text_file("/proc/" + std::to_string(parent) + "/task/" + std::to_string(parent) + "/children");
    std::size_t pos = 0;
    while ((pos = children.find_first_of("0123456789", pos)) != std::string::npos) {
        const std::size_t end = children.find_first_not_of("0123456789", pos);
        const std::string child = children.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
        pos = end;
        // /proc/<pid>/stat: "pid (comm) S ...": el estado va tras el último ')'.
        const std::string stat = platform::read_text_file("/proc/" + child + "/stat");
        const auto open = stat.find('(');
        const auto close = stat.rfind(')');
        if (open == std::string::npos || close == std::string::npos || close + 2 >= stat.size()) {
            continue; // ya no existe
        }
        const char state = stat[close + 2];
        if (state == 'Z' || state == 'X') {
            continue;
        }
        return stat.substr(open + 1, close - open - 1);
    }
    return "";
}

// Hijos vivos del lanzador (las apps abiertas), para pausarlos con él mientras se ve el aviso
// de batería baja: también pintan en el framebuffer.
std::vector<pid_t> live_children(pid_t parent) {
    std::vector<pid_t> pids;
    const std::string children =
        platform::read_text_file("/proc/" + std::to_string(parent) + "/task/" + std::to_string(parent) + "/children");
    std::size_t pos = 0;
    while ((pos = children.find_first_of("0123456789", pos)) != std::string::npos) {
        const std::size_t end = children.find_first_not_of("0123456789", pos);
        pids.push_back(static_cast<pid_t>(std::atoi(children.substr(pos, end - pos).c_str())));
        pos = end;
    }
    return pids;
}

// --- Aviso de batería baja ---

constexpr const char* kLowBatteryScreen = "/usr/share/zeropower/screens/low-battery.rgb565";
constexpr int kWarningSeconds = 10;
constexpr int kWarningBrightness = 40; // de 100: que se lea sin gastar de más

// --- Audio (pactl de PipeWire) ---

const char* kNullSink = "zeropower_null";

// Índices de los flujos de audio del proceso `pid`.
std::vector<std::string> sink_inputs_of(pid_t pid) {
    const auto r = platform::run_process({"pactl", "list", "sink-inputs"});
    std::vector<std::string> out;
    std::string current;
    const std::string needle = "application.process.id = \"" + std::to_string(pid) + "\"";
    std::size_t pos = 0;
    while (pos < r.output.size()) {
        const std::size_t end = r.output.find('\n', pos);
        const std::string line = r.output.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
        pos = end == std::string::npos ? r.output.size() : end + 1;
        if (line.rfind("Sink Input #", 0) == 0) {
            current = line.substr(12);
        } else if (!current.empty() && line.find(needle) != std::string::npos) {
            out.push_back(current);
        }
    }
    return out;
}

class AudioParker {
public:
    // Mueve los flujos del lanzador al sumidero nulo (se puede llamar a menudo: el lanzador
    // a veces abre uno nuevo).
    void park(pid_t launcher) {
        if (launcher <= 0) {
            return;
        }
        if (module_.empty()) {
            const auto r = platform::run_process(
                {"pactl", "load-module", "module-null-sink", std::string("sink_name=") + kNullSink,
                 "sink_properties=device.description=ZeroPower"});
            if (r.exit_code != 0) {
                return;
            }
            module_ = r.output.substr(0, r.output.find_first_not_of("0123456789"));
            say("audio: launcher parked");
        }
        for (const auto& input : sink_inputs_of(launcher)) {
            platform::run_process({"pactl", "move-sink-input", input, kNullSink});
        }
    }

    void restore(pid_t launcher) {
        if (module_.empty()) {
            return;
        }
        auto sink = platform::run_process({"pactl", "get-default-sink"}).output;
        while (!sink.empty() && (sink.back() == '\n' || sink.back() == ' ')) {
            sink.pop_back();
        }
        if (launcher > 0 && !sink.empty() && sink != kNullSink) {
            for (const auto& input : sink_inputs_of(launcher)) {
                platform::run_process({"pactl", "move-sink-input", input, sink});
            }
        }
        // Al quitar el módulo, lo que quedara en él vuelve solo al sumidero por defecto.
        platform::run_process({"pactl", "unload-module", module_});
        module_.clear();
        say("audio: launcher restored");
    }

    bool parked() const {
        return !module_.empty();
    }

private:
    std::string module_;
};

// --- Teclado ---

// Un teclado abierto (por su ruta, para no abrirlo dos veces).
struct Keyboard {
    std::string path;
    int fd;
    bool cardputer; // el del Cardputer (tca8418), con su capa Sym
};

// Abre los teclados que aún no estén en `open`. Todos, no sólo el primero: cardputer-remote
// se queda el del Cardputer en exclusiva (EVIOCGRAB) y reenvía cada tecla por un teclado virtual
// (uinput) suyo; si sólo se mirase el físico, ZeroPower no vería ninguna.
void scan_keyboards(std::vector<Keyboard>& open) {
    // Lo que ya se vio que no es un teclado no se vuelve a abrir en cada repaso (eran cuatro
    // open + ioctl cada 5 s); cada minuto se olvida, por si su nombre lo ha cogido otro aparato.
    static std::vector<std::string> rejected;
    static int scans = 0;
    if (++scans % 12 == 0) {
        rejected.clear();
    }
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator("/dev/input", ec)) {
        const std::string name = entry.path().filename().string();
        if (name.rfind("event", 0) != 0) {
            continue;
        }
        const std::string path = entry.path().string();
        bool known = false;
        for (const auto& k : open) {
            known = known || k.path == path;
        }
        for (const auto& r : rejected) {
            known = known || r == path;
        }
        if (known) {
            continue;
        }
        const int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) {
            continue;
        }
        unsigned long keys[(KEY_MAX / (8 * sizeof(unsigned long))) + 1] = {};
        if (::ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) >= 0) {
            const auto bit = [&](int code) {
                return (keys[code / (8 * sizeof(unsigned long))] >> (code % (8 * sizeof(unsigned long)))) & 1UL;
            };
            // Un teclado de verdad (letras y Enter), no los botones de encendido o el IR.
            if (bit(KEY_A) && bit(KEY_ENTER) && bit(KEY_ESC)) {
                char label[128] = {};
                ::ioctl(fd, EVIOCGNAME(sizeof(label) - 1), label);
                say("keyboard: %s", path + " (" + label + ")");
                open.push_back({path, fd, std::string(label).find("tca8418") != std::string::npos});
                continue;
            }
        }
        ::close(fd);
        rejected.push_back(path);
    }
}

// Lee lo pendiente; true si había alguna pulsación.
bool drain_keys(int fd) {
    bool pressed = false;
    input_event ev{};
    while (::read(fd, &ev, sizeof(ev)) == static_cast<ssize_t>(sizeof(ev))) {
        if (ev.type == EV_KEY && ev.value == 1) {
            pressed = true;
        }
    }
    return pressed;
}

// Pulsaciones del teclado contadas por el kernel (interrupciones del TCA8418), o -1 si no hay.
// Si otra app se queda el teclado en exclusiva (EVIOCGRAB: cardputer-remote lo hace), las
// teclas ya no llegan por evdev, pero la interrupción sí: así la pantalla sigue despertando.
long long keyboard_irqs() {
    // Se mira varias veces por segundo con la pantalla apagada: el contador de su interrupción
    // en /sys/kernel/irq es una línea; /proc/interrupts entero, unos 3 KB que el kernel monta
    // cada vez. Si no está (otro kernel), como antes.
    static int irq = power::irq_number(platform::read_text_file("/proc/interrupts"), "tca8418");
    if (irq >= 0) {
        const long long n =
            power::sum_counts(platform::read_text_file("/sys/kernel/irq/" + std::to_string(irq) + "/per_cpu_count"));
        if (n >= 0) {
            return n;
        }
    }
    return power::irq_count(platform::read_text_file("/proc/interrupts"), "tca8418");
}

// Algún conector HDMI con pantalla (card*-HDMI-A-*/status = connected).
bool hdmi_connected() {
    DIR* dir = ::opendir("/sys/class/drm");
    if (!dir) {
        return false;
    }
    bool connected = false;
    while (auto* entry = ::readdir(dir)) {
        const std::string name = entry->d_name;
        if (name.rfind("card", 0) == 0 && name.find("-HDMI-A-") != std::string::npos) {
            std::string status = platform::read_text_file("/sys/class/drm/" + name + "/status");
            if (status.rfind("connected", 0) == 0) {
                connected = true;
                break;
            }
        }
    }
    ::closedir(dir);
    return connected;
}

// ¿Hay alguien usando el aparato por la red? Una sesión remota (ssh, y con ella rsync o scp),
// alguien mirando la pantalla con ZeroRemote o tráfico de verdad por el Wi-Fi. Dice por qué, para
// el registro, o "" si no.
std::string network_use(power::NetworkActivity& traffic, double now) {
    std::string why;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator("/run/systemd/sessions", ec)) {
        const std::string name = entry.path().filename().string();
        if (name.find('.') == std::string::npos && power::remote_session(platform::read_text_file(entry.path().string()))) {
            why = "remote session";
            break;
        }
    }
    const char* run = std::getenv("XDG_RUNTIME_DIR");
    if (why.empty() && run && *run &&
        power::zeroremote_viewers(platform::read_text_file(std::string(run) + "/zeroremote/status")) > 0) {
        why = "someone watching with ZeroRemote";
    }
    // El tráfico se mide siempre, para que la media sea la del último intervalo.
    const bool busy = traffic.update(now, power::interface_bytes(platform::read_text_file("/proc/net/dev"), "wlan0"));
    if (why.empty() && busy) {
        why = "network traffic";
    }
    return why;
}

// ¿Pide alguna app que no se apague la pantalla? (ver power::keep_screen_pid)
bool keep_screen_requested() {
    const char* run = std::getenv("XDG_RUNTIME_DIR");
    if (!run || !*run) {
        return false;
    }
    const int pid = power::keep_screen_pid(platform::read_text_file(std::string(run) + "/zeropower-keep-screen"));
    return pid > 0 && ::kill(pid, 0) == 0;
}

bool desk_mode_installed() {
    std::error_code ec;
    return fs::exists(power::kDeskModeDir, ec);
}

} // namespace

int main() {
    std::signal(SIGTERM, on_signal);
    std::signal(SIGINT, on_signal);
    std::signal(SIGHUP, on_signal);

    // ZEROPOWERD_BATTERY_DIR: una carpeta con `status` y `capacity` de mentira, para probar el
    // aviso de batería baja sin vaciarla.
    const char* fake_battery = std::getenv("ZEROPOWERD_BATTERY_DIR");
    const std::string battery_dir = fake_battery && *fake_battery ? fake_battery : platform::find_battery_dir();
    const std::string backlight_dir = platform::find_backlight_dir();
    const std::string conf = config_path();
    say("started, options in %s", conf);

    power::DaemonConfig config;
    long long config_mtime = -1;
    power::IdleTracker idle(5.0);
    power::UnplugTimer unplug;
    power::LowBatteryGuard low(3);
    power::ScreenTimeout screen;
    std::string app_name; // la app abierta desde el lanzador, para el registro
    bool powering_off = false;
    AudioParker audio;
    pid_t launcher = -1;
    bool launcher_stopped = false;
    std::vector<Keyboard> kbds;
    long long last_irqs = keyboard_irqs();
    bool grab_noted = false;
    double next_config = 0, next_battery = 0, next_scan = 0, next_audio = 0, next_source = 0, next_app = 0;
    std::string cached_app;

    const std::string profiles_conf = config_dir() + "/profiles.conf";
    power::Profiles profiles;
    long long profiles_mtime = -1;
    power::SourceDebouncer source(15);
    power::DeepSleep deep_sleep;
    power::NetworkActivity traffic;
    std::string net_use;      // por qué no se duerme ("" = nadie usa la red)
    bool net_use_noted = false;
    bool keep_screen = false; // una app pide que no se apague la pantalla
    double next_keep = 0;
    // Si se apagó o reinició dormido, el Wi-Fi seguiría apagado (NetworkManager lo recuerda).
    {
        std::error_code ec;
        if (fs::exists(std::string("/var/lib/zeropower/deep-sleep"), ec)) {
            say("deep sleep left over from before: turning Wi-Fi and Tailscale back on");
            helper_command("sleep-leave");
        }
    }
    bool profile_due = false; // hay que poner el perfil de la fuente de ahora
    // Ajustes del sistema del perfil que esperan la contraseña (se pide con la pantalla encendida).
    std::vector<std::pair<std::string, std::string>> waiting_password;
    power::PowerSource waiting_source = power::PowerSource::Unknown;

    // Pone el perfil de `src`: lo del servicio en power.conf al momento; lo del sistema con
    // sudo -n, y si pide contraseña, lo que falte queda en `waiting_password`.
    auto apply_profile = [&](power::PowerSource src) {
        const auto& wanted = profiles.for_source(src);
        auto current = power::daemon_config_values(config);
        std::error_code ec;
        const bool helper = fs::exists(kHelper, ec);
        if (helper) {
            const auto status = platform::run_process({kHelper, "status"});
            for (const auto& [k, v] : power::parse_key_values(status.output)) {
                current[k] = v;
            }
        }
        const auto changes = power::profile_changes(current, wanted);
        say("power: %s", std::string(power::source_label(src)) +
                             (changes.empty() ? ", profile already in place" : ", applying its profile"));

        auto values = power::parse_key_values(platform::read_text_file(conf));
        bool daemon_changed = false;
        waiting_password.clear();
        for (const auto& [key, value] : changes) {
            const power::SettingInfo* info = power::find_setting(key);
            if (!info) {
                continue;
            }
            if (info->applier == power::Applier::Daemon) {
                values[key] = value;
                daemon_changed = true;
                say("profile: %s", key + "=" + value);
            } else if (!helper) {
                continue;
            } else if (!waiting_password.empty()) {
                waiting_password.emplace_back(key, value); // ya se sabe que pide contraseña
            } else {
                switch (helper_set(key, value, "")) {
                    case power::SudoOutcome::Ok:
                        say("profile: %s", key + "=" + value);
                        break;
                    case power::SudoOutcome::NeedsPassword:
                        waiting_password.emplace_back(key, value);
                        break;
                    default:
                        say("profile: cannot set %s", key + "=" + value);
                        break;
                }
            }
        }
        if (daemon_changed) {
            config = power::daemon_config_from(values);
            idle.set_delay(config.idle_delay_s);
            if (write_file_atomic(conf, power::daemon_config_text(config))) {
                config_mtime = mtime_of(conf);
            }
        }
        waiting_source = src;
        if (!waiting_password.empty()) {
            say("profile: sudo wants a password for %s setting(s): asking on screen",
                std::to_string(waiting_password.size()));
        }
        write_profile_state(src, waiting_password.empty() ? "applied" : "password");
    };

    auto resume_launcher = [&]() {
        if (launcher_stopped && launcher > 0) {
            ::kill(launcher, SIGCONT);
            say("launcher resumed");
        }
        launcher_stopped = false;
    };

    while (!g_stop) {
        const double t = now_s();

        if (t >= next_config) {
            next_config = t + 3;
            struct stat st{};
            const long long mtime = ::stat(conf.c_str(), &st) == 0 ? static_cast<long long>(st.st_mtime) : 0;
            if (mtime != config_mtime) {
                config_mtime = mtime;
                config = power::daemon_config_from(power::parse_key_values(platform::read_text_file(conf)));
                idle.set_delay(config.idle_delay_s);
            }
            // Perfiles cambiados en la app: con «Auto profiles», el de ahora se pone otra vez
            // (y al encenderlo, también).
            const long long pmtime = mtime_of(profiles_conf);
            if (pmtime != profiles_mtime) {
                const bool first = profiles_mtime < 0;
                profiles_mtime = pmtime;
                profiles = power::profiles_from(power::parse_key_values(platform::read_text_file(profiles_conf)));
                if (!first && profiles.enabled) {
                    profile_due = true;
                }
                if (!profiles.enabled) {
                    waiting_password.clear();
                    write_profile_state(source.stable(), "off");
                }
            }
        }

        // Enchufado o con batería.
        if (t >= next_source) {
            next_source = t + 5;
            const auto reading = power::source_from_status(platform::read_battery_brief(battery_dir).status);
            if (source.update(t, reading) != power::PowerSource::Unknown) {
                profile_due = true;
            }
        }
        if (profile_due && source.stable() != power::PowerSource::Unknown) {
            profile_due = false;
            if (profiles.enabled) {
                apply_profile(source.stable());
            } else {
                write_profile_state(source.stable(), "off");
            }
        }

        if (t >= next_scan) {
            next_scan = t + 5;
            if (launcher <= 0 || ::kill(launcher, 0) != 0) {
                launcher = find_launcher();
                launcher_stopped = false;
            }
            scan_keyboards(kbds); // también los que aparecen después (el virtual de cardputer-remote)
        }

        // Teclado: se duerme aquí (1 s como mucho; con la pantalla apagada, 0,3 s, porque si
        // otra app se ha quedado el teclado sólo se ve la tecla al despertar y mirar las
        // interrupciones: que no tarde en encenderse).
        bool key = false;
        bool evdev_events = false; // si llegó algo por el teclado (también soltar una tecla)
        // Si nadie tiene el teclado en exclusiva, poll() despierta con la tecla: basta con 1 s (2 s
        // con la pantalla apagada). Sólo si alguien lo tiene, 0,3 s para mirar las interrupciones.
        const bool screen_off = platform::read_brightness(backlight_dir) == 0;
        const int wait_ms = !screen_off ? 1000 : (grab_noted && last_irqs >= 0) ? 300 : 2000;
        if (!kbds.empty()) {
            std::vector<pollfd> pfds;
            for (const auto& k : kbds) {
                pfds.push_back({k.fd, POLLIN, 0});
            }
            if (::poll(pfds.data(), pfds.size(), wait_ms) > 0) {
                for (size_t i = pfds.size(); i-- > 0;) {
                    if (pfds[i].revents & (POLLERR | POLLHUP | POLLNVAL)) {
                        ::close(kbds[i].fd); // desenchufado (o el virtual, al cerrarse su app)
                        kbds.erase(kbds.begin() + static_cast<long>(i));
                    } else if (pfds[i].revents & POLLIN) {
                        evdev_events = true;
                        key = drain_keys(kbds[i].fd) || key;
                    }
                }
            }
        } else {
            ::usleep(wait_ms * 1000);
        }
        // La misma tecla por las interrupciones (vale aunque otra app tenga el teclado).
        const long long irqs = keyboard_irqs();
        if (irqs >= 0 && last_irqs >= 0 && irqs != last_irqs && !evdev_events) {
            key = true;
            if (!grab_noted) {
                say("key seen only as an interrupt: another app has probably grabbed the keyboard");
                grab_noted = true;
            }
        }
        last_irqs = irqs;

        // Tiempo de pantalla: antes que el reposo, para que el lanzador se pause en cuanto
        // la apagamos y que, al despertar, el brillo ya esté de vuelta.
        int brightness = platform::read_brightness(backlight_dir);
        // Un vídeo se mira sin tocar: mientras la app lo pida, cuenta como si hubiera teclas
        // (sólo con la pantalla encendida: apagada, no la enciende).
        if (t >= next_keep) {
            next_keep = t + 5;
            keep_screen = config.screen_timeout_s > 0 && brightness > 0 && keep_screen_requested();
        }
        switch (screen.update(now_s(), brightness, key || (keep_screen && brightness > 0 && !screen.forced_off()),
                              config.screen_timeout_s)) {
            case power::ScreenTimeout::Action::TurnOff:
                if (platform::write_brightness(backlight_dir, 0)) {
                    say("screen on with no keys for %s s: turning it off",
                        std::to_string(config.screen_timeout_s));
                    brightness = 0;
                } else {
                    say("screen timeout: cannot write the brightness");
                }
                break;
            case power::ScreenTimeout::Action::TurnOn:
                platform::write_brightness(backlight_dir, screen.saved_brightness());
                brightness = screen.saved_brightness();
                say("key: screen back on");
                break;
            case power::ScreenTimeout::Action::None:
                break;
        }

        // Pantalla apagada.
        // La app abierta, cada 2 s (son dos lecturas de /proc; un poco de retraso no importa).
        if (t >= next_app) {
            next_app = t + 2;
            cached_app = launcher > 0 ? open_app(launcher) : "";
        }
        const std::string app = cached_app;
        if (app != app_name) {
            say(app.empty() ? "app closed%s" : "app open: %s", app);
            app_name = app;
        }
        const bool app_open = !app.empty();
        const bool idle_enabled = (config.idle_audio || config.idle_launcher) && launcher > 0 && !app_open &&
                                  brightness >= 0;
        switch (idle.update(now_s(), brightness, key, idle_enabled)) {
            case power::IdleTracker::Action::Sleep:
                if (config.idle_audio) {
                    audio.park(launcher);
                }
                if (config.idle_launcher && ::kill(launcher, SIGSTOP) == 0) {
                    launcher_stopped = true;
                }
                say("screen off: %s", config.idle_audio && launcher_stopped ? "sound card asleep, launcher paused"
                                      : launcher_stopped                     ? "launcher paused"
                                                                             : "sound card asleep");
                break;
            case power::IdleTracker::Action::Wake:
                // Por qué: si un día se queda despierto sin motivo, que quede en el registro.
                say(key ? "wake: key%s" : (brightness > 0 ? "wake: screen turned on%s" : "wake: saver disabled or app opened%s"));
                resume_launcher();
                if (!config.quiet_launcher) {
                    audio.restore(launcher);
                }
                break;
            case power::IdleTracker::Action::None:
                break;
        }

        // Sueño profundo: con la fuente ya decidida (15 s quieta), para no dormir por un cable flojo.
        // Si alguien lo está usando por la red, no se duerme (y la cuenta empieza de nuevo cuando
        // deja de usarlo). Ya dormido no hay red que usar: eso no lo despierta.
        const bool net_busy = !net_use.empty() && !deep_sleep.asleep();
        if (net_busy && !net_use_noted && config.deep_sleep_min > 0 && brightness == 0) {
            say("deep sleep: held off (%s)", net_use);
            net_use_noted = true;
        } else if (!net_busy) {
            net_use_noted = false;
        }
        switch (deep_sleep.update(t, brightness == 0, key, source.stable() == power::PowerSource::Battery,
                                  app_open || net_busy, config.deep_sleep_min)) {
            case power::DeepSleep::Action::Enter:
                if (helper_command("sleep-enter") == power::SudoOutcome::Ok) {
                    say("deep sleep: %s min idle on battery, Wi-Fi and Tailscale off",
                        std::to_string(config.deep_sleep_min));
                } else {
                    say("deep sleep: cannot turn Wi-Fi and Tailscale off (sudo needs a password?)%s");
                }
                break;
            case power::DeepSleep::Action::Leave:
                say("deep sleep: waking, Wi-Fi and Tailscale back on%s");
                helper_command("sleep-leave");
                break;
            case power::DeepSleep::Action::None:
                break;
        }

        // Lanzador silencioso: se repasa de vez en cuando por si abre un flujo nuevo.
        if (t >= next_audio) {
            next_audio = t + 5;
            if (config.quiet_launcher && !launcher_stopped) {
                audio.park(launcher);
            } else if (!config.quiet_launcher && !idle.sleeping() && audio.parked()) {
                audio.restore(launcher);
            }
        }

        // La contraseña del perfil, en cuanto la pantalla está encendida (si se desenchufa con
        // ella apagada, en el bolsillo, se espera a que se encienda).
        if (!waiting_password.empty() && brightness > 0 && !powering_off) {
            // Quieto lo que pinta en la pantalla, como con el aviso de batería baja.
            std::vector<pid_t> frozen;
            if (launcher > 0) {
                for (pid_t child : live_children(launcher)) {
                    if (::kill(child, SIGSTOP) == 0) {
                        frozen.push_back(child);
                    }
                }
                if (!launcher_stopped && ::kill(launcher, SIGSTOP) == 0) {
                    frozen.push_back(launcher);
                }
            }
            std::vector<int> fds;
            std::vector<bool> cardputer;
            for (const auto& k : kbds) {
                fds.push_back(k.fd);
                cardputer.push_back(k.cardputer);
            }
            const auto pending = waiting_password;
            const auto result = zeropowerd::ask_password(
                power::source_key(waiting_source), fds, cardputer, [&](std::string& line) {
                    // La primera dice si la contraseña vale; las demás, con la misma.
                    power::SudoOutcome first = power::SudoOutcome::Failed;
                    for (std::size_t i = 0; i < pending.size(); ++i) {
                        const auto outcome = helper_set(pending[i].first, pending[i].second, line);
                        if (i == 0) {
                            first = outcome;
                            if (outcome != power::SudoOutcome::Ok) {
                                break;
                            }
                        }
                        say(outcome == power::SudoOutcome::Ok ? "profile: %s" : "profile: cannot set %s",
                            pending[i].first + "=" + pending[i].second);
                    }
                    return first;
                });
            for (pid_t pid : frozen) {
                ::kill(pid, SIGCONT);
            }
            waiting_password.clear();
            switch (result) {
                case zeropowerd::PromptResult::Applied:
                    write_profile_state(waiting_source, "applied");
                    break;
                case zeropowerd::PromptResult::Skipped:
                    say("profile: password skipped, system settings left as they were");
                    write_profile_state(waiting_source, "skipped");
                    break;
                case zeropowerd::PromptResult::NoScreen:
                    say("profile: cannot ask for the password (screen or keyboard busy)");
                    write_profile_state(waiting_source, "skipped");
                    break;
            }
            last_irqs = keyboard_irqs(); // lo tecleado no cuenta como tecla para despertar
        }

        // Batería baja (y, de paso, el HDMI de Desk Mode).
        if (t >= next_battery) {
            next_battery = t + 20;
            if (unplug.update(t, hdmi_connected(), config.desktop_unplug_min) && desk_mode_installed()) {
                const auto active = platform::run_process({"systemctl", "--user", "is-active", power::kDeskModeUnit});
                if (active.output.rfind("active", 0) == 0) {
                    say("HDMI unplugged for %s min: closing the Desk Mode desktop",
                        std::to_string(config.desktop_unplug_min));
                    platform::run_process({"systemctl", "--user", "stop", power::kDeskModeUnit});
                }
            }
            net_use = config.deep_sleep_min > 0 ? network_use(traffic, t) : "";
            const auto b = platform::read_battery_brief(battery_dir);
            if (b.present && low.update(b.discharging(), b.capacity, config.low_battery_percent)) {
                say("battery at %s %%: warning on screen, powering off in 10 s", std::to_string(b.capacity));
                // Quieto todo lo que pinta en la pantalla (lo que ya estaba en pausa se queda
                // como estaba), y el aviso encima con la pantalla encendida.
                std::vector<pid_t> frozen;
                if (launcher > 0) {
                    for (pid_t child : live_children(launcher)) {
                        if (::kill(child, SIGSTOP) == 0) {
                            frozen.push_back(child);
                        }
                    }
                    if (!launcher_stopped && ::kill(launcher, SIGSTOP) == 0) {
                        frozen.push_back(launcher);
                    }
                }
                const int before = platform::read_brightness(backlight_dir);
                if (before == 0) {
                    platform::write_brightness(backlight_dir, kWarningBrightness);
                }
                platform::FramebufferImage warning;
                if (!warning.show(kLowBatteryScreen)) {
                    say("cannot draw the warning on the screen");
                }
                bool charger = false;
                for (int i = 0; i < kWarningSeconds && !g_stop && !charger; ++i) {
                    ::usleep(1000 * 1000);
                    const auto now = platform::read_battery_brief(battery_dir);
                    charger = now.present && !now.discharging();
                }
                if (charger || g_stop) {
                    say(charger ? "charger connected: power-off cancelled%s" : "stopped: power-off cancelled%s");
                    warning.restore();
                    if (before == 0) {
                        platform::write_brightness(backlight_dir, 0);
                    }
                    for (pid_t pid : frozen) {
                        ::kill(pid, SIGCONT);
                    }
                    low = power::LowBatteryGuard(3);
                } else {
                    powering_off = true;
                    // Desde un servicio (fuera de la sesión) polkit puede no dejarlo: entonces
                    // con el sudo sin contraseña del usuario del aparato. El lanzador sigue en
                    // pausa: al apagar, systemd lo despierta para terminarlo.
                    if (platform::run_process({"systemctl", "poweroff", "--check-inhibitors=no"}).exit_code != 0 &&
                        platform::run_process({"sudo", "-n", "systemctl", "poweroff", "--check-inhibitors=no"})
                                .exit_code != 0) {
                        // Ni lo uno ni lo otro (sudo con contraseña y sin la regla de polkit): antes
                        // el aparato se quedaba con el aviso puesto y todo en pausa hasta agotarse.
                        say("cannot power off (no permission): leaving everything as it was%s");
                        powering_off = false;
                        warning.restore();
                        if (before == 0) {
                            platform::write_brightness(backlight_dir, 0);
                        }
                        for (pid_t pid : frozen) {
                            ::kill(pid, SIGCONT);
                        }
                        low = power::LowBatteryGuard(3);
                    }
                }
            }
        }
    }

    // Al parar el servicio (o desinstalar) no se deja nada a medias. Al apagar por batería
    // no se despierta al lanzador, para que no pinte encima del aviso mientras se apaga.
    if (screen.forced_off() && !powering_off) {
        platform::write_brightness(backlight_dir, screen.saved_brightness());
    }
    if (!powering_off) { // al apagar, que no repinte encima del aviso
        resume_launcher();
    }
    audio.restore(launcher);
    if (deep_sleep.asleep()) {
        helper_command("sleep-leave"); // al parar el servicio (o desinstalar), la red vuelve
    }
    for (const auto& k : kbds) {
        ::close(k.fd);
    }
    say("stopped");
    return 0;
}
