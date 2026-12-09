/*
 * SPDX-License-Identifier: MIT
 */

#include "password_prompt.h"

#include "framebuffer.h"
#include "key_chars.h"

#include <chrono>

#include <linux/input.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace zeropowerd {
namespace {

constexpr const char* kScreensDir = "/usr/share/zeropower/screens/";
constexpr int kTimeoutS = 60;

// La casilla de Tools/generar_pantallas.py (CASILLA): x 16, y 92, 288×26.
constexpr int kFieldX = 16;
constexpr int kFieldY = 92;
constexpr int kFieldW = 288;
constexpr int kFieldH = 26;
constexpr int kDot = 8;
constexpr int kDotStep = 12;
constexpr int kDotsX = kFieldX + 10;
constexpr int kDotsY = kFieldY + (kFieldH - kDot) / 2;
constexpr int kMaxDots = (kFieldW - 20) / kDotStep;
constexpr std::uint16_t kFieldColor = 0x2104; // (32, 32, 36), el FONDO_CASILLA del generador
constexpr std::uint16_t kDotColor = 0xFFFF;

double now_s() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

// Un punto por carácter; con más de los que caben, se ven los últimos.
void draw_dots(platform::FramebufferImage& fb, std::size_t count) {
    fb.fill(kFieldX + 2, kFieldY + 2, kFieldW - 4, kFieldH - 4, kFieldColor);
    const int shown = count > static_cast<std::size_t>(kMaxDots) ? kMaxDots : static_cast<int>(count);
    for (int i = 0; i < shown; ++i) {
        fb.fill(kDotsX + i * kDotStep, kDotsY, kDot, kDot, kDotColor);
    }
}

// Los teclados en exclusiva mientras dura; se sueltan al salir.
class Grab {
public:
    explicit Grab(const std::vector<int>& fds) {
        for (int fd : fds) {
            if (::ioctl(fd, EVIOCGRAB, 1) == 0) {
                grabbed_.push_back(fd);
            } else {
                ok_ = false;
            }
        }
    }
    ~Grab() {
        for (int fd : grabbed_) {
            ::ioctl(fd, EVIOCGRAB, 0);
        }
    }
    bool ok() const {
        return ok_;
    }

private:
    std::vector<int> grabbed_;
    bool ok_ = true;
};

void drain(const std::vector<int>& fds) {
    input_event ev{};
    for (int fd : fds) {
        while (::read(fd, &ev, sizeof(ev)) == static_cast<ssize_t>(sizeof(ev))) {
        }
    }
}

} // namespace

PromptResult ask_password(const std::string& profile, const std::vector<int>& keyboards,
                          const std::vector<bool>& cardputer,
                          const std::function<power::SudoOutcome(std::string&)>& try_password) {
    if (keyboards.empty()) {
        return PromptResult::NoScreen;
    }
    Grab grab(keyboards);
    if (!grab.ok()) {
        return PromptResult::NoScreen;
    }
    drain(keyboards); // lo que se tecleara antes no cuenta

    const std::string image = std::string(kScreensDir) + "sudo-" + profile + ".rgb565";
    const std::string wrong_image = std::string(kScreensDir) + "sudo-" + profile + "-wrong.rgb565";
    platform::FramebufferImage fb;
    if (!fb.show(image)) {
        return PromptResult::NoScreen;
    }

    power::SecretInput password;
    std::vector<bool> shift(keyboards.size(), false);
    PromptResult result = PromptResult::Skipped;
    double deadline = now_s() + kTimeoutS;
    bool done = false;
    while (!done && now_s() < deadline) {
        std::vector<pollfd> pfds;
        for (int fd : keyboards) {
            pfds.push_back({fd, POLLIN, 0});
        }
        if (::poll(pfds.data(), pfds.size(), 500) <= 0) {
            continue;
        }
        for (std::size_t i = 0; i < pfds.size() && !done; ++i) {
            if (!(pfds[i].revents & POLLIN)) {
                continue;
            }
            input_event ev{};
            while (!done && ::read(keyboards[i], &ev, sizeof(ev)) == static_cast<ssize_t>(sizeof(ev))) {
                if (ev.type != EV_KEY) {
                    continue;
                }
                if (ev.code == KEY_LEFTSHIFT || ev.code == KEY_RIGHTSHIFT) {
                    shift[i] = ev.value != 0;
                    continue;
                }
                if (ev.value == 0) {
                    continue; // soltar
                }
                deadline = now_s() + kTimeoutS;
                if (ev.code == KEY_ESC) {
                    done = true;
                } else if (ev.code == KEY_BACKSPACE && ev.value != 0) {
                    password.backspace();
                    draw_dots(fb, password.size());
                } else if ((ev.code == KEY_ENTER || ev.code == KEY_KPENTER) && ev.value == 1) {
                    if (password.empty()) {
                        continue;
                    }
                    std::string line = password.take_line();
                    const power::SudoOutcome outcome = try_password(line);
                    power::wipe(line);
                    if (outcome == power::SudoOutcome::WrongPassword) {
                        platform::FramebufferImage wrong;
                        wrong.show(wrong_image); // encima; lo de antes sigue guardado en `fb`
                        drain(keyboards);
                    } else {
                        result = outcome == power::SudoOutcome::Ok ? PromptResult::Applied : PromptResult::Skipped;
                        done = true;
                    }
                } else if (ev.value == 1) {
                    const std::uint32_t ch =
                        power::key_char(ev.code, shift[i], cardputer[i], power::cardputer_symbols());
                    if (ch && password.add(ch)) {
                        draw_dots(fb, password.size());
                    }
                }
            }
        }
    }
    password.clear();
    fb.restore();
    return result;
}

} // namespace zeropowerd
