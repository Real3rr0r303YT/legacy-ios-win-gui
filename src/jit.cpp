#include "jit.hpp"

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <deque>
#include <sstream>

namespace lik {

// ------------------------------------------------------------------- parsers
static std::pair<int, int> two_numbers(const std::string& s, const char* format) {
    int a = 0, b = 0;
    std::sscanf(s.c_str(), format, &a, &b);
    return {a, b};
}

bool jit_supported(const std::string& ios_version) {
    return two_numbers(ios_version, "%d.%d") >= std::make_pair(17, 4);
}

bool needs_jit_handshake(const std::string& model, const std::string& ios_version) {
    const int ios = two_numbers(ios_version, "%d.%d").first;
    if (ios >= 27) return model != "iPad8,11" && model != "iPad8,12";
    if (ios < 26) return false;
    if (model.rfind("iPad", 0) == 0) return two_numbers(model, "iPad%d,%d") >= std::make_pair(14, 5);
    return two_numbers(model, "iPhone%d,%d") >= std::make_pair(14, 2);
}

bool looks_sideloaded(const std::string& id) {
    const size_t dot = id.rfind('.');
    if (dot == std::string::npos || id.size() - dot - 1 != 10) return false;
    return id.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789", dot + 1) == std::string::npos;
}

bool has_app(const std::vector<std::string>& apps, const std::string& bundle_id) {
    return std::any_of(apps.begin(), apps.end(), [&](const std::string& a) {
        return a == bundle_id || (looks_sideloaded(a) && a.substr(0, a.rfind('.')) == bundle_id);
    });
}

std::vector<std::string> parse_app_list(const std::string& text) {
    std::vector<std::string> apps;
    std::istringstream ss(text);
    for (std::string line; std::getline(ss, line);) {
        while (!line.empty() && isspace((unsigned char)line.back())) line.pop_back();
        const bool id = line.find('.') != std::string::npos && line.find_first_not_of(
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-_") == std::string::npos;
        if (id) apps.push_back(line);
    }
    std::sort(apps.begin(), apps.end(), [](const std::string& a, const std::string& b) {
        return std::make_pair(!looks_sideloaded(a), a) < std::make_pair(!looks_sideloaded(b), b);
    });
    return apps;
}

DevMode parse_dev_mode(const std::string& text) {
    if (text.find("disabled") != std::string::npos) return DevMode::Off;
    return text.find("enabled") != std::string::npos ? DevMode::On : DevMode::Unknown;
}

// Registers arrive as little-endian hex. Addresses use 40 bits, the rest can hold
// a pointer signature.
static unsigned long long from_le_hex(const std::string& hex) {
    unsigned long long v = 0;
    for (size_t i = 0; i < 5 && i * 2 + 1 < hex.size(); ++i)
        v |= std::strtoull(hex.substr(i * 2, 2).c_str(), nullptr, 16) << (8 * i);
    return v;
}
static std::string to_le_hex(unsigned long long v) {
    char out[17];
    for (int i = 0; i < 8; ++i) std::snprintf(out + i * 2, 3, "%02x", (unsigned)((v >> (8 * i)) & 0xff));
    return out;
}
static std::string hex(unsigned long long v) {
    char out[17];
    std::snprintf(out, sizeof(out), "%llx", v);
    return out;
}

StopReply parse_stop_reply(const std::string& text) {
    StopReply r;
    if (text.empty()) return r;
    r.exited = text[0] == 'W' || text[0] == 'X';
    if (text[0] != 'T' || text.size() < 3) return r;
    r.stopped = true;
    r.signal = text.substr(1, 2);
    std::istringstream ss(text.substr(3));
    for (std::string field; std::getline(ss, field, ';');) {
        const size_t colon = field.find(':');
        if (colon == std::string::npos) continue;
        const std::string key = field.substr(0, colon), value = field.substr(colon + 1);
        if (key == "thread") r.thread = value;
        else if (key.size() == 2) r.regs[key] = from_le_hex(value);
    }
    return r;
}

// ------------------------------------------------------------------ handshake
// The app asks with "brk #0xf00d": x16 = 0 detach, x16 = 1 prepare x1 bytes at x0
// (x0 = 0: allocate them first). Writing one byte per page makes it executable.
ServeEnd serve_jit(const DebugSend& send, const LogCb& log) {
    const unsigned long long PAGE = 16384;
    std::string reply;
    if (!send("c", reply)) return ServeEnd::Lost;
    while (true) {
        const StopReply stop = parse_stop_reply(reply);
        if (stop.exited) return ServeEnd::AppClosed;
        if (!stop.stopped || stop.thread.empty() || !stop.regs.count("20")) {
            log({Stream::Stderr, "unexpected debugger reply: " + reply.substr(0, 80)});
            return ServeEnd::Lost;
        }
        auto reg = [&](const char* n) { auto it = stop.regs.find(n); return it == stop.regs.end() ? 0ULL : it->second; };
        auto set_reg = [&](const char* n, unsigned long long v) {
            return send(std::string("P") + n + "=" + to_le_hex(v) + ";thread:" + stop.thread + ";", reply);
        };
        const unsigned long long pc = reg("20");
        if (!send("m" + hex(pc) + ",4", reply)) return ServeEnd::Lost;
        const unsigned long long instruction = from_le_hex(reply);
        const unsigned code = (unsigned)(instruction >> 5) & 0xffff;

        if ((instruction & 0xFFE0001F) != 0xD4200000 || (code != 0xf00d && code != 0x68 && code != 0x69)) {
            // Not meant for us: the app gets its own signal back.
            if (!send("vCont;S" + stop.signal + ":" + stop.thread, reply)) return ServeEnd::Lost;
            continue;
        }
        if (!set_reg("20", pc + 4)) return ServeEnd::Lost;

        const unsigned long long request = reg("10"), size = reg("01");
        unsigned long long address = reg("00");
        if (code == 0xf00d && request == 0) {
            if (!send("D", reply)) return ServeEnd::Lost;
            log({Stream::System, "app detached the debugger"});
            return ServeEnd::Detached;
        }
        if (code == 0xf00d && request == 1) {
            if (address == 0 && size != 0) {
                if (!send("_M" + hex(size) + ",rx", reply)) return ServeEnd::Lost;
                address = std::strtoull(reply.c_str(), nullptr, 16);  // an error reply gives 0 or a tiny number
                if (address < PAGE) { log({Stream::Stderr, "no memory from the device: " + reply}); address = 0; }
            }
            if (address) {
                for (unsigned long long at = 0; at < size; at += PAGE)
                    if (!send("M" + hex(address + at) + ",1:69", reply)) return ServeEnd::Lost;
                log({Stream::System, "JIT memory ready: 0x" + hex(address) + ", " + std::to_string(size / 1024) + " KB"});
            }
            if (!set_reg("00", address)) return ServeEnd::Lost;
        } else {
            // shortcut: apps that send their own script need StikDebug on the device,
            // add a script engine here if a wanted app depends on it.
            log({Stream::Stderr, "this app needs its own JIT script, use StikDebug on the device for it"});
            if (!set_reg("00", 0xE0000069)) return ServeEnd::Lost;
        }
        if (!send("c", reply)) return ServeEnd::Lost;
    }
}

// -------------------------------------------------------------------- process
// The interactive debugger prompt of idevice-tools.
struct JitSession::Shell {
    HANDLE process = nullptr, in = nullptr, out = nullptr;
    std::thread reader;
    std::mutex m;
    std::condition_variable cv;
    std::deque<std::string> lines;
    bool eof = false;

    bool start(const std::vector<std::string>& argv) {
        SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
        HANDLE child_in = nullptr, child_out = nullptr;
        if (!CreatePipe(&child_in, &in, &sa, 0)) return false;
        if (!CreatePipe(&out, &child_out, &sa, 0)) { CloseHandle(child_in); return false; }
        SetHandleInformation(in, HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation(out, HANDLE_FLAG_INHERIT, 0);
        STARTUPINFOA si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = child_in;
        si.hStdOutput = si.hStdError = child_out;
        PROCESS_INFORMATION pi{};
        std::string cmd = build_command_line(argv);
        const BOOL ok = CreateProcessA(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                                       nullptr, nullptr, &si, &pi);
        CloseHandle(child_in);
        CloseHandle(child_out);
        if (!ok) return false;
        CloseHandle(pi.hThread);
        process = pi.hProcess;
        reader = std::thread([this] {
            std::string acc;
            char buf[4096];
            for (DWORD n = 0; ReadFile(out, buf, sizeof(buf), &n, nullptr) && n > 0;) {
                acc.append(buf, n);
                for (size_t end; (end = acc.find('\n')) != std::string::npos; acc.erase(0, end + 1)) {
                    std::string line = acc.substr(0, end);
                    while (line.rfind("> ", 0) == 0) line.erase(0, 2);  // the tool's own prompt
                    if (!line.empty() && line.back() == '\r') line.pop_back();
                    std::lock_guard<std::mutex> lk(m);
                    lines.push_back(line);
                    cv.notify_all();
                }
            }
            std::lock_guard<std::mutex> lk(m);
            eof = true;
            cv.notify_all();
        });
        return true;
    }
    // timeout_ms < 0 waits for as long as the tool runs.
    bool read_line(std::string& line, int timeout_ms) {
        std::unique_lock<std::mutex> lk(m);
        auto ready = [this] { return !lines.empty() || eof; };
        if (timeout_ms < 0) cv.wait(lk, ready);
        else if (!cv.wait_for(lk, std::chrono::milliseconds(timeout_ms), ready)) return false;
        if (lines.empty()) return false;
        line = lines.front();
        lines.pop_front();
        return true;
    }
    bool command(const std::string& text, std::string& reply) {
        const std::string line = text + "\n";
        DWORD n = 0;
        if (!WriteFile(in, line.data(), (DWORD)line.size(), &n, nullptr)) return false;
        const bool resumes = text == "c" || text.rfind("vCont", 0) == 0;  // answers when the app stops again
        return read_line(reply, resumes ? -1 : 15000);
    }
    void kill() { if (process) TerminateProcess(process, 1); }
    ~Shell() {
        kill();
        if (reader.joinable()) reader.join();
        for (HANDLE h : {process, in, out}) if (h) CloseHandle(h);
    }
};

// --------------------------------------------------------------------- session
bool JitSession::enable(const ToolRegistry& tools, const std::string& ddi_dir, const std::string& bundle_id,
                        const DeviceState& device, LogCb log, StateCb on_state) {
    {
        std::lock_guard<std::mutex> lk(mutex_);
        if (active_) return false;
        active_ = true;
        stop_ = false;
        close_app_ = false;
    }
    if (worker_.joinable()) worker_.join();
    worker_ = std::thread(&JitSession::run, this, tools.resolve("idevice-tools"), tools.resolve("idevicedevmodectl"),
                          ddi_dir, bundle_id, needs_jit_handshake(device.model, device.ios_version),
                          std::move(log), std::move(on_state));
    return true;
}

void JitSession::disable() {
    std::lock_guard<std::mutex> lk(mutex_);
    stop_ = true;
    close_app_ = true;
    if (shell_) shell_->kill();
    wake_.notify_all();
}

void JitSession::shutdown() {
    {
        std::lock_guard<std::mutex> lk(mutex_);
        stop_ = true;
        if (shell_) shell_->kill();
        wake_.notify_all();
    }
    if (worker_.joinable()) worker_.join();
}

void JitSession::run(std::string tool, std::string devmode_tool, std::string ddi_dir, std::string bundle_id,
                     bool handshake, LogCb log, StateCb on_state) {
    auto finish = [&](const std::string& message) {
        { std::lock_guard<std::mutex> lk(mutex_); active_ = false; }
        on_state(JitState::Off, message);
    };
    auto stopped = [&] { return stop_.load(); };
    auto call = [&](std::vector<std::string> argv, int timeout_ms) {
        log({Stream::System, "$ " + build_command_line(argv)});
        return run_capture(argv, timeout_ms, &stop_);
    };
    auto fail = [&](const std::string& output) {
        std::istringstream ss(output.empty() ? "no answer from the device" : output);
        for (std::string line; std::getline(ss, line);) log({Stream::Stderr, line});
        finish("");
    };

    on_state(JitState::Working, "Preparing the device. The first time this can take a minute.");
    if (!devmode_tool.empty() && parse_dev_mode(run_capture({devmode_tool, "list"}, 8000)) == DevMode::Off) {
        // iOS hides the switch until a computer asks for it.
        const std::string answer = call({devmode_tool, "reveal"}, 8000);
        if (answer.find("revealed") == std::string::npos) return fail(answer);
        return finish("The switch is now visible on the device: Settings, Privacy & Security, Developer Mode. Turn it on, let the device restart, then press the button again.");
    }
    std::string out = call({tool, "cryptexd", "install-ddi", ddi_dir}, 180000);
    if (out.find("is already installed") == std::string::npos && out.find("\ninstalled ") == std::string::npos)
        return stopped() ? finish("Cancelled.") : fail(out);

    // The debugger connects first, so the app is not alone for long after its start.
    Shell shell;
    log({Stream::System, "$ " + build_command_line({tool, "debug_proxy"})});
    if (!shell.start({tool, "debug_proxy"})) return fail("idevice-tools could not be started");
    { std::lock_guard<std::mutex> lk(mutex_); shell_ = &shell; if (stop_) shell.kill(); }
    struct Forget { JitSession* s; ~Forget() { std::lock_guard<std::mutex> lk(s->mutex_); s->shell_ = nullptr; } } forget{this};
    std::string line, seen;
    while (shell.read_line(line, 30000) && line != "Shell connected!") seen = line;
    if (line != "Shell connected!") return stopped() ? finish("Cancelled.") : fail(seen);

    out = call({tool, "process_control", bundle_id}, 30000);
    const size_t at = out.find("PID: ");
    const long pid = at == std::string::npos ? 0 : std::strtol(out.c_str() + at + 5, nullptr, 10);
    if (pid <= 0) return stopped() ? finish("Cancelled.") : fail(out);

    DebugSend send = [&](const std::string& command, std::string& reply) { return shell.command(command, reply); };
    log({Stream::System, "(debugger) vAttach;" + hex(pid)});
    std::string reply;
    if (!send("vAttach;" + hex(pid), reply) || !parse_stop_reply(reply).stopped)
        return stopped() ? finish("Cancelled.") : fail("attach failed: " + reply);

    ServeEnd end = ServeEnd::Detached;
    if (handshake) {
        on_state(JitState::On, "The debugger is connected. Keep this window open and the cable connected. JIT works if the app supports this iOS version.");
        end = serve_jit(send, log);
    } else if (!send("D", reply) || reply != "OK") {
        return fail("detach failed: " + reply);
    }
    if (end == ServeEnd::AppClosed) return finish("JIT is off. The app was closed.");
    if (end == ServeEnd::Lost && !stopped()) return fail("the connection to the app was lost");
    if (end == ServeEnd::Detached) {
        on_state(JitState::On, "JIT is on until the app is closed.");
        std::unique_lock<std::mutex> lk(mutex_);
        wake_.wait(lk, [this] { return stop_.load(); });
    }
    bool close;
    { std::lock_guard<std::mutex> lk(mutex_); close = close_app_; }
    if (close) {  // stop_ is set already, so it must not cancel this call
        const std::vector<std::string> argv = {tool, "app_service", "signal", std::to_string(pid), "9"};
        log({Stream::System, "$ " + build_command_line(argv)});
        // An app that ended with the debugger cannot be signalled any more; the log shows the answer.
        log({Stream::Stdout, run_capture(argv, 20000).substr(0, 400)});
    }
    finish("The debugger is disconnected. If the app is still open, close it on the device to turn JIT off.");
}

}  // namespace lik
