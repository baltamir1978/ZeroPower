/*
 * SPDX-License-Identifier: MIT
 */

#include "key_chars.h"
#include "power_logic.h"
#include "power_profiles.h"
#include "power_settings.h"
#include "sudo_password.h"

#include <cmath>
#include <linux/input-event-codes.h>
#include <cstdio>

namespace {

int failures = 0;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::printf("FALLO %s:%d  %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                  \
        }                                                                \
    } while (0)

void test_catalog() {
    // Cada ajuste tiene clave única, opciones y un valor por defecto que es una de ellas.
    for (const auto& info : power::all_settings()) {
        CHECK(!info.options.empty());
        CHECK(power::option_index(info, info.default_value) >= 0);
        CHECK(power::find_setting(info.key) == &info);
    }
    CHECK(power::find_setting("nope") == nullptr);
    CHECK(power::settings_in(power::Group::Network).size() == 6);
    CHECK(power::settings_in(power::Group::Ports).size() == 5);
    CHECK(power::settings_in(power::Group::Cpu).size() == 3);
    CHECK(power::settings_in(power::Group::System).size() == 5);
    CHECK(power::settings_in(power::Group::Saving).size() == 7);
    CHECK(power::settings_in(power::Group::Danger).size() == 1);
    CHECK(power::all_settings().size() == 27);

    const auto* eth = power::find_setting("ethernet");
    CHECK(eth && power::step_option(*eth, "on", 1) == "auto");
    CHECK(eth && power::step_option(*eth, "off", 1) == "on");  // vuelta
    CHECK(eth && power::step_option(*eth, "on", -1) == "off");
    CHECK(eth && power::option_label(*eth, "auto") == "Auto-suspend");
    const auto* gpu = power::find_setting("gpu_mem");
    // Un valor puesto a mano que no es opción: se salta a la primera.
    CHECK(gpu && power::step_option(*gpu, "48", 1) == "16");
    CHECK(gpu && power::option_label(*gpu, "48") == "48");
    CHECK(gpu && gpu->needs_reboot);
}

void test_key_values_and_daemon_config() {
    const auto kv = power::parse_key_values(
        "# comentario\n ethernet = auto \nwifi=on\n\nbasura\n=sin clave\ngpu_mem=16\r\n");
    CHECK(kv.size() == 3);
    CHECK(kv.at("ethernet") == "auto");
    CHECK(kv.at("gpu_mem") == "16");

    auto config = power::daemon_config_from({});
    CHECK(config.idle_audio && config.idle_launcher && !config.quiet_launcher && config.low_battery_percent == 0);
    CHECK(config.idle_delay_s == 5 && config.desktop_unplug_min == 0);
    CHECK(config.screen_timeout_s == 300);
    CHECK(power::daemon_config_from({{"screen_timeout", "60"}}).screen_timeout_s == 60);
    CHECK(power::daemon_config_from({{"screen_timeout", "0"}}).screen_timeout_s == 0);
    CHECK(power::daemon_config_from({{"screen_timeout", "7"}}).screen_timeout_s == 300); // no es opción
    config = power::daemon_config_from(
        {{"idle_saver", "off"}, {"quiet_launcher", "on"}, {"low_battery", "8"}});
    CHECK(!config.idle_audio && !config.idle_launcher && config.quiet_launcher && config.low_battery_percent == 8);
    config = power::daemon_config_from({{"idle_launcher", "off"}, {"idle_delay", "30"}, {"desktop_unplug", "5"}});
    CHECK(config.idle_audio && !config.idle_launcher && config.idle_delay_s == 30 && config.desktop_unplug_min == 5);
    // El ajuste de antes (idle_saver) vale, y los nuevos mandan si están.
    config = power::daemon_config_from({{"idle_saver", "off"}, {"idle_audio", "on"}, {"idle_delay", "7"}});
    CHECK(config.idle_audio && !config.idle_launcher && config.idle_delay_s == 5);
    // Valores no válidos: se quedan los de por defecto.
    config = power::daemon_config_from({{"idle_saver", "maybe"}, {"low_battery", "50"}});
    CHECK(config.idle_audio && config.idle_launcher && config.low_battery_percent == 0);
    // Ida y vuelta por el texto.
    power::DaemonConfig c;
    c.idle_audio = false;
    c.idle_delay_s = 10;
    c.desktop_unplug_min = 15;
    c.quiet_launcher = true;
    c.low_battery_percent = 10;
    c.screen_timeout_s = 120;
    const auto back = power::daemon_config_from(power::parse_key_values(power::daemon_config_text(c)));
    CHECK(!back.idle_audio && back.idle_launcher && back.quiet_launcher && back.low_battery_percent == 10);
    CHECK(back.idle_delay_s == 10 && back.desktop_unplug_min == 15);
    CHECK(back.screen_timeout_s == 120);
}

void test_battery_math() {
    power::CurrentAverage avg(3);
    CHECK(avg.empty() && avg.value() == 0.0);
    avg.add(300);
    avg.add(400);
    avg.add(500);
    avg.add(600); // la primera sale de la ventana
    CHECK(std::fabs(avg.value() - 500.0) < 1e-9);
    CHECK(std::fabs(power::hours_left(1750, 350) - 5.0) < 1e-9);
    CHECK(power::hours_left(1750, -200) < 0); // cargando
    CHECK(power::format_hours(4.5833) == "4 h 35 min");
    CHECK(power::format_hours(0.5) == "30 min");
    CHECK(power::format_hours(-1) == "—");
}

void test_low_battery_guard() {
    power::LowBatteryGuard guard(3);
    CHECK(!guard.update(true, 7, 8));
    CHECK(!guard.update(true, 7, 8));
    CHECK(guard.update(true, 7, 8)); // tercera seguida
    guard = power::LowBatteryGuard(3);
    CHECK(!guard.update(true, 7, 8));
    CHECK(!guard.update(false, 7, 8)); // enchufado: se reinicia la cuenta
    CHECK(guard.strikes() == 0);
    CHECK(!guard.update(true, 9, 8));  // por encima del umbral
    CHECK(!guard.update(true, 1, 0));  // desactivado
}

void test_idle_tracker() {
    using A = power::IdleTracker::Action;
    power::IdleTracker idle(5.0);
    CHECK(idle.update(0, 50, false, true) == A::None);
    CHECK(idle.update(1, 0, false, true) == A::None); // se apaga la pantalla
    CHECK(idle.update(5, 0, false, true) == A::None); // 4 s
    CHECK(idle.update(6, 0, false, true) == A::Sleep);
    CHECK(idle.sleeping());
    CHECK(idle.update(7, 0, false, true) == A::None); // ya dormido
    CHECK(idle.update(8, 0, true, true) == A::Wake);  // tecla
    CHECK(!idle.sleeping());
    CHECK(idle.update(9, 0, false, true) == A::None); // vuelve a contar desde 0
    CHECK(idle.update(14, 0, false, true) == A::Sleep);
    CHECK(idle.update(15, 80, false, true) == A::Wake); // pantalla encendida
    // Apagar la opción estando dormido despierta.
    CHECK(idle.update(20, 0, false, true) == A::None);
    CHECK(idle.update(26, 0, false, true) == A::Sleep);
    CHECK(idle.update(27, 0, false, false) == A::Wake);
    CHECK(idle.update(40, 0, false, false) == A::None);
}

void test_screen_timeout() {
    using A = power::ScreenTimeout::Action;
    // El caso del 22-nov-2026: el lanzador despierta y deja la pantalla encendida.
    power::ScreenTimeout t;
    CHECK(t.update(0, 100, false, 60) == A::None);
    CHECK(t.update(59, 100, false, 60) == A::None);
    CHECK(t.update(60, 100, false, 60) == A::TurnOff);
    CHECK(t.forced_off() && t.saved_brightness() == 100);
    CHECK(t.update(61, 0, false, 60) == A::None); // sigue apagada
    CHECK(t.update(500, 0, false, 60) == A::None);
    CHECK(t.update(501, 0, true, 60) == A::TurnOn); // tecla: vuelve el brillo
    CHECK(!t.forced_off());
    CHECK(t.update(502, 100, false, 60) == A::None);
    CHECK(t.update(530, 100, true, 60) == A::None); // tecla: vuelve a contar
    CHECK(t.update(589, 100, false, 60) == A::None);
    CHECK(t.update(590, 100, false, 60) == A::TurnOff);

    // Si otro la enciende mientras está apagada por nosotros, deja de ser nuestra.
    CHECK(t.update(600, 70, false, 60) == A::None);
    CHECK(!t.forced_off());
    CHECK(t.update(601, 70, true, 60) == A::None); // tecla normal: nada que devolver
    CHECK(t.update(661, 70, false, 60) == A::TurnOff);
    CHECK(t.saved_brightness() == 70);

    // Desactivar la opción con la pantalla apagada por nosotros la enciende.
    CHECK(t.update(662, 0, false, 0) == A::TurnOn);
    CHECK(t.update(5000, 70, false, 0) == A::None); // desactivado: nunca apaga

    // Pantalla apagada por el lanzador: no se toca; al encenderse se cuenta desde ahí.
    power::ScreenTimeout u;
    CHECK(u.update(0, 0, false, 60) == A::None);
    CHECK(u.update(1000, 0, false, 60) == A::None);
    CHECK(u.update(1001, 50, false, 60) == A::None); // una app la enciende sola
    CHECK(u.update(1060, 50, false, 60) == A::None);
    CHECK(u.update(1061, 50, false, 60) == A::TurnOff);

    // Sin pantalla (brillo -1): nada.
    power::ScreenTimeout v;
    CHECK(v.update(0, -1, false, 60) == A::None);
    CHECK(v.update(1000, -1, false, 60) == A::None);
}

void test_unplug_timer() {
    power::UnplugTimer u;
    CHECK(!u.update(0, true, 1));
    CHECK(!u.update(10, false, 1));  // empieza a contar
    CHECK(!u.update(69, false, 1));
    CHECK(u.update(70, false, 1));   // un minuto desconectado
    CHECK(!u.update(200, false, 1)); // una vez por desconexión
    CHECK(!u.update(210, true, 1));  // se vuelve a conectar
    CHECK(!u.update(220, false, 1));
    CHECK(!u.update(250, true, 1));  // cable flojo: vuelve antes de tiempo
    CHECK(!u.update(260, false, 1));
    CHECK(!u.update(300, false, 1));
    CHECK(u.update(320, false, 1));
    power::UnplugTimer never;
    CHECK(!never.update(0, false, 0) && !never.update(100000, false, 0));
}

void test_sudo_password() {
    using power::SudoOutcome;
    CHECK(power::classify_sudo(0, "ethernet=off\n") == SudoOutcome::Ok);
    CHECK(power::classify_sudo(1, "sudo: a password is required\n") == SudoOutcome::NeedsPassword);
    CHECK(power::classify_sudo(1, "Sorry, try again.\nsudo: no password was provided\n"
                                  "sudo: 1 incorrect password attempt\n") == SudoOutcome::WrongPassword);
    CHECK(power::classify_sudo(1, "sudo: no password was provided\n") == SudoOutcome::NeedsPassword);
    CHECK(power::classify_sudo(1, "pi is not in the sudoers file.\n") == SudoOutcome::NotAllowed);
    CHECK(power::classify_sudo(1, "Sorry, user pi is not allowed to execute '/usr/lib/zeropower/zeropower-helper "
                                  "set ethernet off' as root on cpz.\n") == SudoOutcome::NotAllowed);
    CHECK(power::classify_sudo(2, "invalid value\n") == SudoOutcome::Failed);

    power::SecretInput in;
    CHECK(in.empty() && in.masked().empty());
    CHECK(in.add('p') && in.add('W') && in.add('!') && in.add(' '));
    CHECK(!in.add('\n') && !in.add(0x7F) && !in.add(0xE9)); // control y no ASCII: fuera
    CHECK(in.size() == 4);
    CHECK(in.masked() == "\u2022\u2022\u2022\u2022");
    CHECK(in.masked(2) == "\u2026\u2022\u2022");
    CHECK(in.backspace() && in.size() == 3);
    std::string line = in.take_line();
    CHECK(line == "pW!\n");
    CHECK(in.empty() && !in.backspace());
    power::wipe(line);
    CHECK(line.empty());

    for (std::size_t i = 0; i < power::SecretInput::kMaxLength; ++i) {
        CHECK(in.add('a'));
    }
    CHECK(!in.add('a'));
    in.clear();
    CHECK(in.empty());
}

} // namespace

void test_usb_switch() {
    using power::UsbSwitch;
    // Lo que se ve en el Cardputer Zero: root hub (1d6b), hub Genesys (05e3), Ethernet (0fe6).
    CHECK(power::usb_switch_state(true, {"1d6b", "05e3", "0fe6"}) == UsbSwitch::Host);
    CHECK(power::usb_switch_state(true, {"1d6b"}) == UsbSwitch::Slave);
    CHECK(power::usb_switch_state(true, {}) == UsbSwitch::Slave);
    CHECK(power::usb_switch_state(false, {"05e3"}) == UsbSwitch::Unknown);
}

void test_irq_count() {
    // Como /proc/interrupts de una Pi (4 CPU), con el teclado TCA8418 y otra línea que no es.
    const std::string text =
        "           CPU0       CPU1       CPU2       CPU3\n"
        " 26:      17592          0          0          0     GICv2  65 Level     fe00b880.mailbox\n"
        " 55:         12          3          0          1  pinctrl-bcm2835   4 Edge      tca8418\n"
        "IPI0:     1000       2000       3000       4000       Rescheduling interrupts\n";
    CHECK(power::irq_count(text, "tca8418") == 16);
    CHECK(power::irq_count(text, "mailbox") == 17592);
    CHECK(power::irq_count(text, "nope") == -1);
    CHECK(power::irq_count("", "tca8418") == -1);
    // Una pulsación más: el número cambia.
    const std::string after =
        " 55:         14          3          0          1  pinctrl-bcm2835   4 Edge      tca8418\n";
    CHECK(power::irq_count(after, "tca8418") > power::irq_count(text, "tca8418"));
}

void test_meminfo() {
    const std::string text =
        "MemTotal:         423968 kB\n"
        "MemFree:           26624 kB\n"
        "MemAvailable:     200704 kB\n"
        "SwapTotal:        212988 kB\n";
    const auto m = power::parse_meminfo(text);
    CHECK(m.total_mb == 414);
    CHECK(m.available_mb == 196);
    CHECK(power::parse_meminfo("").available_mb == -1);
    // «MemAvailable» no se confunde con otra línea que lo lleve dentro.
    CHECK(power::parse_meminfo("XMemTotal: 999 kB\nMemTotal: 2048 kB\n").total_mb == 2);

    power::MemInfo before{414, 196}, after{414, 219};
    CHECK(power::ram_gain_text(before, after) == "+23 MB");
    CHECK(power::ram_gain_text(after, before) == "-23 MB");
    CHECK(power::ram_gain_text(before, {414, 200}).empty()); // ruido (< 5 MB)
    CHECK(power::ram_gain_text({}, after).empty());
}

void test_deep_sleep() {
    using A = power::DeepSleep::Action;
    power::DeepSleep d;
    // 30 min de reposo con batería: duerme una vez.
    CHECK(d.update(0, true, false, true, false, 30) == A::None);
    CHECK(d.update(29 * 60, true, false, true, false, 30) == A::None);
    CHECK(d.update(30 * 60, true, false, true, false, 30) == A::Enter);
    CHECK(d.asleep());
    CHECK(d.update(31 * 60, true, false, true, false, 30) == A::None);
    // Una tecla lo despierta y la cuenta empieza otra vez.
    CHECK(d.update(32 * 60, true, true, true, false, 30) == A::Leave);
    CHECK(!d.asleep());
    CHECK(d.update(33 * 60, true, false, true, false, 30) == A::None);
    CHECK(d.update(62 * 60, true, false, true, false, 30) == A::None);
    CHECK(d.update(63 * 60, true, false, true, false, 30) == A::Enter);
    // Enchufar lo despierta; una app abierta o la pantalla encendida no le dejan contar.
    CHECK(d.update(64 * 60, true, false, false, false, 30) == A::Leave);
    power::DeepSleep e;
    CHECK(e.update(0, true, false, true, true, 30) == A::None);
    CHECK(e.update(40 * 60, true, false, true, true, 30) == A::None);
    CHECK(e.update(41 * 60, false, false, true, false, 30) == A::None);
    CHECK(e.update(80 * 60, false, false, true, false, 30) == A::None);
    // Desactivado: nunca; y al desactivarlo dormido, despierta.
    power::DeepSleep f;
    CHECK(f.update(0, true, false, true, false, 0) == A::None);
    CHECK(f.update(99 * 60, true, false, true, false, 0) == A::None);
    CHECK(f.update(0, true, false, true, false, 1) == A::None);
    CHECK(f.update(60, true, false, true, false, 1) == A::Enter);
    CHECK(f.update(61, true, false, true, false, 0) == A::Leave);
    // power.conf
    CHECK(power::daemon_config_from(power::parse_key_values("deep_sleep=30\n")).deep_sleep_min == 30);
    CHECK(power::daemon_config_from(power::parse_key_values("deep_sleep=7\n")).deep_sleep_min == 0);
}

void test_irq_number() {
    const std::string text = "           CPU0       CPU1\n"
                             " 55:        10          2  pinctrl-bcm2835   4 Edge      tca8418\n"
                             "IPI0:        5          1  Rescheduling interrupts\n";
    CHECK(power::irq_number(text, "tca8418") == 55);
    CHECK(power::irq_number(text, "nada") == -1);
    CHECK(power::irq_number(text, "Rescheduling") == -1); // no tiene número
    CHECK(power::sum_counts("12,0,3,4\n") == 19);
    CHECK(power::sum_counts("") == -1);
}

void test_power_source() {
    using power::PowerSource;
    CHECK(power::source_from_status("Discharging") == PowerSource::Battery);
    CHECK(power::source_from_status("Charging") == PowerSource::Plugged);
    CHECK(power::source_from_status("Full") == PowerSource::Plugged);
    CHECK(power::source_from_status("Not charging") == PowerSource::Plugged);
    CHECK(power::source_from_status("") == PowerSource::Unknown);
    CHECK(power::source_from_status("Unknown") == PowerSource::Unknown);

    // Hace falta que se quede quieto 15 s; la primera vez que se sabe también cuenta.
    power::SourceDebouncer d(15);
    CHECK(d.update(0, PowerSource::Battery) == PowerSource::Unknown);
    CHECK(d.update(10, PowerSource::Battery) == PowerSource::Unknown);
    CHECK(d.update(15, PowerSource::Battery) == PowerSource::Battery);
    CHECK(d.update(20, PowerSource::Battery) == PowerSource::Unknown); // sin cambio
    // Un cable flojo: enchufado 5 s y vuelta a batería no cambia nada.
    CHECK(d.update(30, PowerSource::Plugged) == PowerSource::Unknown);
    CHECK(d.update(35, PowerSource::Battery) == PowerSource::Unknown);
    CHECK(d.update(50, PowerSource::Plugged) == PowerSource::Unknown);
    // Una lectura sin saber no corta la espera ni cambia nada.
    CHECK(d.update(55, PowerSource::Unknown) == PowerSource::Unknown);
    CHECK(d.update(65, PowerSource::Plugged) == PowerSource::Unknown); // la espera empezó otra vez en 65
    CHECK(d.update(80, PowerSource::Plugged) == PowerSource::Plugged);
    CHECK(d.stable() == PowerSource::Plugged);
}

void test_profiles() {
    // Todos los valores de fábrica son opciones válidas de su ajuste, en los dos perfiles.
    const auto defaults = power::default_profiles();
    CHECK(!defaults.enabled);
    for (const auto& key : power::profile_keys()) {
        const auto* info = power::find_setting(key);
        CHECK(info != nullptr);
        CHECK(info && power::option_index(*info, defaults.plugged.at(key)) >= 0);
        CHECK(info && power::option_index(*info, defaults.battery.at(key)) >= 0);
    }
    CHECK(defaults.plugged.at("bluetooth") == "on" && defaults.battery.at("bluetooth") == "off");
    CHECK(defaults.plugged.at("hdmi_desktop") == "on" && defaults.battery.at("hdmi_desktop") == "off");
    CHECK(!power::is_profile_key("wifi"));
    CHECK(!power::is_profile_key("tailscale"));
    CHECK(!power::is_profile_key("gpu_mem"));

    // Ida y vuelta por el fichero; lo que no vale se queda como de fábrica.
    auto p = defaults;
    p.enabled = true;
    p.battery["cpu_max"] = "600";
    const auto back = power::profiles_from(power::parse_key_values(power::profiles_text(p)));
    CHECK(back.enabled);
    CHECK(back.battery.at("cpu_max") == "600");
    CHECK(back.plugged.at("cpu_max") == "1000");
    const auto bad = power::profiles_from(power::parse_key_values("auto=0\nbattery.cpu_max=42\nbattery.wifi=off\n"));
    CHECK(!bad.enabled);
    CHECK(bad.battery.at("cpu_max") == "800");
    CHECK(bad.battery.count("wifi") == 0);

    // Sólo lo que cambia, en orden; lo que el aparato no tiene o no se sabe, no.
    const std::map<std::string, std::string> now = {
        {"cpu_max", "1000"}, {"ethernet", "on"}, {"bluetooth", "on"}, {"hdmi_desktop", "absent"},
        {"status_led", "off"}, {"screen_timeout", "600"}, {"quiet_launcher", "off"},
    };
    const auto changes = power::profile_changes(now, defaults.battery);
    CHECK(changes.size() == 5);
    CHECK(changes.size() == 5 && changes[0] == std::make_pair(std::string("cpu_max"), std::string("800")));
    CHECK(changes.size() == 5 && changes[1].first == "ethernet" && changes[2].first == "bluetooth");
    CHECK(changes.size() == 5 && changes[3].first == "screen_timeout" && changes[4].first == "quiet_launcher");
    CHECK(power::profile_changes(now, defaults.plugged).size() == 1); // el LED
}

void test_key_chars() {
    const auto table = power::cardputer_symbols_from("keycode 51 = ampersand\nkeycode 90 = comma\n# nada\n");
    CHECK(table[51] == '&');
    CHECK(table[90] == ',');
    CHECK(table[52] == 0); // sólo lo del mapa
    const auto fallback = power::cardputer_symbols_from("");
    CHECK(fallback[51] == '&' && fallback[94] == ')');

    CHECK(power::key_char(KEY_A, false, true, table) == 'a');
    CHECK(power::key_char(KEY_A, true, true, table) == 'A');
    CHECK(power::key_char(51, false, true, table) == '&');  // capa Sym del Cardputer
    CHECK(power::key_char(51, false, false, table) == ','); // en un PC es la coma
    CHECK(power::key_char(KEY_1, true, false, table) == '!');
    CHECK(power::key_char(KEY_1, true, true, table) == '1'); // el Cardputer no tiene Shift+1
    CHECK(power::key_char(KEY_SPACE, false, true, table) == ' ');
    CHECK(power::key_char(KEY_ENTER, false, true, table) == 0);
    CHECK(power::key_char(KEY_ESC, false, false, table) == 0);
}

void test_network_use() {
    // Sesiones de logind: la de ssh cuenta; la local y la que se cierra, no.
    CHECK(power::remote_session("UID=1000\nUSER=bruno\nACTIVE=1\nSTATE=active\nREMOTE=1\nREMOTE_HOST=100.1.2.3\n"));
    CHECK(!power::remote_session("UID=1000\nSTATE=closing\nREMOTE=1\n"));
    CHECK(!power::remote_session("UID=1000\nSTATE=active\nREMOTE=0\n"));
    CHECK(!power::remote_session(""));
    const std::string dev =
        "Inter-|   Receive                                                |  Transmit\n"
        " face |bytes    packets errs drop fifo frame compressed multicast|bytes    packets errs drop fifo colls carrier compressed\n"
        "    lo:    1000      10    0    0    0     0          0         0     1000      10    0    0    0     0       0          0\n"
        " wlan0: 5000000    4000    0    3    0     0          0        12   700000    3000    0    0    0     0       0          0\n";
    CHECK(power::interface_bytes(dev, "wlan0") == 5700000);
    CHECK(power::interface_bytes(dev, "lo") == 2000);
    CHECK(power::interface_bytes(dev, "eth0") == -1);
    CHECK(power::zeroremote_viewers("listening=1\nurl=http://x/\nclients=2\nlast_client=100.1.2.3\n") == 2);
    CHECK(power::zeroremote_viewers("listening=1\nclients=0\n") == 0);
    CHECK(power::zeroremote_viewers("") == 0);
    // Tráfico: 8 KB/s o más es que alguien lo usa; el goteo en reposo, no.
    power::NetworkActivity net;
    CHECK(!net.update(0, 1000000));            // la primera lectura no dice nada
    CHECK(!net.update(20, 1000000 + 20000));   // 1 KB/s
    CHECK(net.update(40, 1020000 + 400000));   // 20 KB/s
    CHECK(!net.update(60, 1420000 + 100));
    CHECK(!net.update(80, 500));               // el contador volvió a cero (Wi-Fi apagado y encendido)
    CHECK(!net.update(100, -1));               // sin interfaz
    CHECK(!net.update(120, 999999999));
    // El fichero de «no apagues la pantalla».
    CHECK(power::keep_screen_pid("1234\n") == 1234);
    CHECK(power::keep_screen_pid("") == -1);
    CHECK(power::keep_screen_pid("abc") == -1);
    CHECK(power::keep_screen_pid("1") == -1);
    CHECK(power::keep_screen_pid("99999999999999") == -1);
}

int main() {
    test_catalog();
    test_key_values_and_daemon_config();
    test_battery_math();
    test_low_battery_guard();
    test_idle_tracker();
    test_screen_timeout();
    test_unplug_timer();
    test_sudo_password();
    test_usb_switch();
    test_irq_count();
    test_meminfo();
    test_deep_sleep();
    test_irq_number();
    test_power_source();
    test_profiles();
    test_key_chars();
    test_network_use();
    if (failures == 0) {
        std::printf("power_model_test: todo bien\n");
    }
    return failures == 0 ? 0 : 1;
}
