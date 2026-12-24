// Turns JIT on for one app from the PC, with the open idevice-tools program.
//
// iOS lets an app run generated code once a debugger has been attached to it.
// Newer devices (see needs_jit_handshake) also want the debugger to approve every
// memory region the app asks for, so there the connection stays open.
#pragma once

#include "core.hpp"

#include <condition_variable>

namespace lik {

// ----------------------------------------------------- pure parts (unit-tested)
bool jit_supported(const std::string& ios_version);  // iOS 17.4 or later
bool needs_jit_handshake(const std::string& model, const std::string& ios_version);
std::vector<std::string> parse_app_list(const std::string& text);  // sideloaded apps first
bool looks_sideloaded(const std::string& bundle_id);  // ends with a team id, as AltStore does it
// True if the app is in the list, with or without the team id of a sideload tool.
bool has_app(const std::vector<std::string>& apps, const std::string& bundle_id);
inline constexpr const char* STIKDEBUG_ID = "com.stik.stikdebug";  // JIT on the device itself
inline constexpr const char* CLASH_MI_ID = "com.nebula.clashmi";   // the loopback VPN it needs

enum class DevMode { Unknown, Off, On };
DevMode parse_dev_mode(const std::string& text);

// A debugserver stop reply, e.g. "T05thread:1a2b;00:...;10:...;20:...;".
struct StopReply {
    bool stopped = false, exited = false;
    std::string signal, thread;
    std::map<std::string, unsigned long long> regs;
};
StopReply parse_stop_reply(const std::string& text);

// Sends one debugger command and waits for its reply; false = connection lost.
using DebugSend = std::function<bool(const std::string& command, std::string& reply)>;
using LogCb = std::function<void(const LogLine&)>;

enum class ServeEnd { Detached, AppClosed, Lost };
// Answers the app's memory requests until it detaches, closes or the line drops.
ServeEnd serve_jit(const DebugSend& send, const LogCb& log);

// --------------------------------------------------------------------- session
enum class JitState { Off, Working, On };

class JitSession {
public:
    // Runs on the worker thread. `message` is a translation key, "" after a
    // failure whose reason is in the log.
    using StateCb = std::function<void(JitState, const std::string& message)>;

    ~JitSession() { shutdown(); }

    bool enable(const ToolRegistry& tools, const std::string& ddi_dir, const std::string& bundle_id,
                const DeviceState& device, LogCb log, StateCb on_state);
    void disable();   // closes the app; there is no other way to take JIT back
    void shutdown();  // ends the session and leaves the app alone

private:
    struct Shell;
    void run(std::string tool, std::string devmode_tool, std::string ddi_dir, std::string bundle_id,
             bool handshake, LogCb log, StateCb on_state);

    std::thread worker_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::atomic<bool> stop_{false};
    bool close_app_ = false, active_ = false;
    Shell* shell_ = nullptr;  // guarded by mutex_
};

}  // namespace lik
