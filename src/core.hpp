// Core backend for legacy-ios-win-gui (native C++).
//
// Everything here is UI-agnostic: pure parsers plus Win32 helpers for process
// execution, USB enumeration and pairing-record inspection. No window code
// lives in this layer, so a hung device command can never block the GUI.
#pragma once

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace lik {

// ------------------------------------------------------------------ process
enum class Stream { Stdout, Stderr, System };

struct LogLine {
    Stream stream;
    std::string text;
};

// Build a CreateProcess command line by quoting each argument.
std::string build_command_line(const std::vector<std::string>& argv);

// Run a short command and return combined stdout+stderr; never throws, returns
// "" on failure or timeout. For bounded probes (irecovery -q, ideviceinfo).
std::string run_capture(const std::vector<std::string>& argv, int timeout_ms = 5000);

// Streams an external command's output to a callback on a worker thread. The
// callback runs OFF the UI thread; the UI must marshal it onto its own loop.
class ProcessRunner {
public:
    using LineCb = std::function<void(const LogLine&)>;
    using DoneCb = std::function<void(int)>;

    ~ProcessRunner();

    bool running() const { return running_.load(); }
    int  returncode() const { return returncode_.load(); }

    // Returns false if a process is already running or argv is empty.
    bool start(const std::vector<std::string>& argv, LineCb on_line, DoneCb on_done);
    void cancel();

private:
    void run(std::vector<std::string> argv, LineCb on_line, DoneCb on_done);

    std::thread worker_;
    std::atomic<bool> running_{false};
    std::atomic<int>  returncode_{0};
    void* process_handle_ = nullptr;  // HANDLE; guarded by handle_mutex_
    std::mutex handle_mutex_;
};

// ------------------------------------------------------------------- device
inline const std::string APPLE_VID = "05AC";

enum class Mode { Disconnected, Normal, Recovery, DFU, PwnDFU };
std::string mode_name(Mode m);

struct DeviceState {
    Mode mode = Mode::Disconnected;
    bool pwned = false;
    std::vector<std::string> pids;
    std::string udid, serial, cpid, ecid, model, ios_version, detail, error;
};

// Pure parsers (unit-tested).
std::map<std::string, std::string> parse_irecovery_mode(const std::string& text);
std::set<std::string> parse_pids_from_instance_ids(const std::vector<std::string>& lines);
Mode classify_usb_pids(const std::set<std::string>& pids);

// Win32: enumerate present Apple (VID 05AC) USB product IDs via SetupAPI.
std::set<std::string> enumerate_apple_pids();

// --------------------------------------------------------------------- tools
struct ToolSpec {
    std::string key, exe, description;
    bool native_windows;
};
const std::vector<ToolSpec>& known_tools();

class ToolRegistry {
public:
    explicit ToolRegistry(std::string bundled_dir = "");
    virtual ~ToolRegistry() = default;

    const ToolSpec* spec(const std::string& key) const;
    // Absolute path to the executable, or "" if not found. Virtual so tests
    // can substitute a fake resolver.
    virtual std::string resolve(const std::string& key) const;
    bool present(const std::string& key) const { return !resolve(key).empty(); }

protected:
    std::string bundled_dir_;
};

// ----------------------------------------------------------------- workflows
struct Step {
    std::string key, title, description, tool;
    std::vector<std::string> args;
    bool destructive = false;
    bool manual = false;
};

struct Workflow {
    std::string key, name, summary, device_scope;
    std::vector<Step> steps;
};

const std::vector<Workflow>& workflows();

// checkm8 / pongoOS / Project Sandcastle steps, driven by the dedicated tab.
// Placeholders: %PONGOCMD% (a raw pongoOS command), %BOOTIMG% (a boot image the
// user picks), %SANDCASTLE% (a Project Sandcastle image). Built via build_command
// like any Step, so the same resolver and tool-presence checks apply.
const std::vector<Step>& pongo_steps();
const Step* find_step(const std::vector<Step>& steps, const std::string& key);

// AltStore sideloading via AltServer for Windows, driven by the dedicated tab.
// Placeholders: %UDID% (auto-filled from the device poll), %APPLEID% (the Apple
// ID e-mail) and %IPA% (the .ipa the user picks). The Apple ID password is never
// a placeholder here and never passes through build_command or the log: the UI
// injects it into the child argv at launch and redacts it. Built via build_command
// like any Step, so the same resolver and tool-presence checks apply.
const std::vector<Step>& altstore_steps();

inline constexpr const char* CONFIRM_PHRASE = "Yes, do as I say";

// Substitute %NAME% placeholders; returns (resolved, missing-names).
std::pair<std::vector<std::string>, std::vector<std::string>>
resolve_args(const std::vector<std::string>& args,
             const std::map<std::string, std::string>& params);

struct BuildResult {
    bool ok = false;
    std::vector<std::string> cmd;
    std::string reason;  // why it cannot run, when !ok
};
BuildResult build_command(const Step& step, const ToolRegistry& tools,
                          const std::map<std::string, std::string>& params = {});

// ---------------------------------------------------------------- stikdebug
struct PairingInfo {
    std::string path, udid, host_id, system_buid, error;
    bool has_certificates = false;
    bool has_private_keys = false;
    std::vector<std::string> safe_keys;  // never contains a private-key field
};

std::string default_lockdown_dir();
std::vector<std::string> list_pairing_records(const std::string& dir = "");
PairingInfo inspect_pairing_record(const std::string& path);
bool export_pairing_record(const std::string& src, const std::string& dst,
                           std::string& err);

struct Prereq {
    std::string name;
    bool ok;
    std::string detail;
};
std::vector<Prereq> check_prerequisites(const ToolRegistry& tools);
extern const char* STIK_GUIDANCE;

// AltStore sideloading prerequisites: AltServer, Apple's Mobile Device Support
// (from iTunes) and Bonjour, plus at least one lockdown pairing record. Tool
// presence comes from the registry; the Apple components are detected by their
// standard install paths.
std::vector<Prereq> check_altstore_prereqs(const ToolRegistry& tools);
extern const char* ALTSTORE_GUIDANCE;

// Pure helper exposed for tests: is this plist key a private-key field?
bool is_secret_key(const std::string& key);

}  // namespace lik
