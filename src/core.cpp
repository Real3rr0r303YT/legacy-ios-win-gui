#include "core.hpp"
#include "i18n.hpp"

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <setupapi.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace lik {

// --------------------------------------------------------------- utilities
static std::string upper(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

static std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

static bool is_hex4(const std::string& s) {
    if (s.size() != 4) return false;
    for (char c : s)
        if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
    return true;
}

std::string build_command_line(const std::vector<std::string>& argv) {
    std::string out;
    for (size_t i = 0; i < argv.size(); ++i) {
        if (i) out += ' ';
        const std::string& a = argv[i];
        if (!a.empty() && a.find_first_of(" \t\n\v\"") == std::string::npos) {
            out += a;
            continue;
        }
        out += '"';
        for (size_t j = 0;; ++j) {
            size_t bs = 0;
            while (j < a.size() && a[j] == '\\') { ++j; ++bs; }
            if (j == a.size()) { out.append(bs * 2, '\\'); break; }
            if (a[j] == '"') { out.append(bs * 2 + 1, '\\'); out += '"'; }
            else { out.append(bs, '\\'); out += a[j]; }
        }
        out += '"';
    }
    return out;
}

// ----------------------------------------------------------------- process
std::string run_capture(const std::vector<std::string>& argv, int timeout_ms) {
    if (argv.empty()) return "";
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return "";
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);

    HANDLE nul = CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             &sa, OPEN_EXISTING, 0, nullptr);

    STARTUPINFOA si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = wr;
    si.hStdError = wr;
    si.hStdInput = nul;

    PROCESS_INFORMATION pi{};
    std::string cmd = build_command_line(argv);
    std::vector<char> mutable_cmd(cmd.begin(), cmd.end());
    mutable_cmd.push_back('\0');

    BOOL ok = CreateProcessA(nullptr, mutable_cmd.data(), nullptr, nullptr, TRUE,
                             CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(wr);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!ok) {
        CloseHandle(rd);
        return "";
    }

    std::thread watchdog([&] {
        if (WaitForSingleObject(pi.hProcess, timeout_ms) == WAIT_TIMEOUT)
            TerminateProcess(pi.hProcess, 1);
    });

    std::string out;
    char buf[4096];
    DWORD n = 0;
    while (ReadFile(rd, buf, sizeof(buf), &n, nullptr) && n > 0)
        out.append(buf, n);

    WaitForSingleObject(pi.hProcess, INFINITE);
    watchdog.join();
    CloseHandle(rd);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return out;
}

ProcessRunner::~ProcessRunner() {
    if (worker_.joinable()) worker_.join();
}

bool ProcessRunner::start(const std::vector<std::string>& argv, LineCb on_line, DoneCb on_done) {
    if (running_.load() || argv.empty()) return false;
    if (worker_.joinable()) worker_.join();
    running_.store(true);
    worker_ = std::thread(&ProcessRunner::run, this, argv, std::move(on_line), std::move(on_done));
    return true;
}

void ProcessRunner::run(std::vector<std::string> argv, LineCb on_line, DoneCb on_done) {
    on_line(LogLine{Stream::System, "$ " + build_command_line(argv)});

    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE out_rd = nullptr, out_wr = nullptr, err_rd = nullptr, err_wr = nullptr;
    CreatePipe(&out_rd, &out_wr, &sa, 0);
    CreatePipe(&err_rd, &err_wr, &sa, 0);
    SetHandleInformation(out_rd, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(err_rd, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             &sa, OPEN_EXISTING, 0, nullptr);

    STARTUPINFOA si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = out_wr;
    si.hStdError = err_wr;
    si.hStdInput = nul;

    PROCESS_INFORMATION pi{};
    std::string cmd = build_command_line(argv);
    std::vector<char> mutable_cmd(cmd.begin(), cmd.end());
    mutable_cmd.push_back('\0');

    BOOL ok = CreateProcessA(nullptr, mutable_cmd.data(), nullptr, nullptr, TRUE,
                             CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(out_wr);
    CloseHandle(err_wr);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);

    if (!ok) {
        CloseHandle(out_rd);
        CloseHandle(err_rd);
        on_line(LogLine{Stream::Stderr, "executable not found: " + argv[0]});
        on_line(LogLine{Stream::System, "[process exited with code 127]"});
        returncode_.store(127);
        running_.store(false);
        if (on_done) on_done(127);
        return;
    }

    {
        std::lock_guard<std::mutex> lk(handle_mutex_);
        process_handle_ = pi.hProcess;
    }

    auto reader = [&on_line](HANDLE h, Stream s) {
        std::string acc;
        char buf[4096];
        DWORD n = 0;
        while (ReadFile(h, buf, sizeof(buf), &n, nullptr) && n > 0) {
            acc.append(buf, n);
            size_t pos;
            while ((pos = acc.find('\n')) != std::string::npos) {
                std::string line = acc.substr(0, pos);
                acc.erase(0, pos + 1);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                on_line(LogLine{s, line});
            }
        }
        if (!acc.empty()) {
            if (acc.back() == '\r') acc.pop_back();
            on_line(LogLine{s, acc});
        }
        CloseHandle(h);
    };

    std::thread t_out(reader, out_rd, Stream::Stdout);
    std::thread t_err(reader, err_rd, Stream::Stderr);
    t_out.join();
    t_err.join();

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD rc = 0;
    GetExitCodeProcess(pi.hProcess, &rc);
    on_line(LogLine{Stream::System, "[process exited with code " + std::to_string(rc) + "]"});

    {
        std::lock_guard<std::mutex> lk(handle_mutex_);
        CloseHandle(pi.hProcess);
        process_handle_ = nullptr;
    }
    CloseHandle(pi.hThread);
    returncode_.store(static_cast<int>(rc));
    running_.store(false);
    if (on_done) on_done(static_cast<int>(rc));
}

void ProcessRunner::cancel() {
    std::lock_guard<std::mutex> lk(handle_mutex_);
    if (process_handle_) TerminateProcess(static_cast<HANDLE>(process_handle_), 1);
}

// ------------------------------------------------------------------ device
std::string mode_name(Mode m) {
    switch (m) {
        case Mode::Normal: return T("Connected");
        case Mode::Recovery: return T("Recovery mode");
        case Mode::DFU: return "DFU";
        case Mode::PwnDFU: return "PwnDFU";
        default: return T("Not connected");
    }
}

std::map<std::string, std::string> parse_irecovery_mode(const std::string& text) {
    std::map<std::string, std::string> info;
    std::istringstream ss(text);
    std::string line;
    while (std::getline(ss, line)) {
        size_t colon = line.find(':');
        if (colon == std::string::npos) continue;
        std::string key = trim(line.substr(0, colon));
        if (key.empty()) continue;
        info[upper(key)] = trim(line.substr(colon + 1));
    }
    return info;
}

std::set<std::string> parse_pids_from_instance_ids(const std::vector<std::string>& lines) {
    std::set<std::string> pids;
    const std::string vid = "VID_" + APPLE_VID;
    for (const std::string& raw : lines) {
        std::string u = upper(raw);
        if (u.find(vid) == std::string::npos) continue;
        size_t p = 0;
        while ((p = u.find("PID_", p)) != std::string::npos) {
            p += 4;
            if (p + 4 <= u.size()) {
                std::string pid = u.substr(p, 4);
                if (is_hex4(pid)) pids.insert(pid);
            }
        }
    }
    return pids;
}

Mode classify_usb_pids(const std::set<std::string>& pids_in) {
    std::set<std::string> pids;
    for (const auto& p : pids_in) pids.insert(upper(p));
    static const std::set<std::string> recovery{"1281"};
    static const std::set<std::string> dfu{"1227", "1222"};
    for (const auto& p : pids)
        if (recovery.count(p)) return Mode::Recovery;
    for (const auto& p : pids)
        if (dfu.count(p)) return Mode::DFU;
    if (!pids.empty()) return Mode::Normal;
    return Mode::Disconnected;
}

std::set<std::string> enumerate_apple_pids() {
    std::set<std::string> pids;
    HDEVINFO h = SetupDiGetClassDevsA(nullptr, "USB", nullptr, DIGCF_PRESENT | DIGCF_ALLCLASSES);
    if (h == INVALID_HANDLE_VALUE) return pids;
    SP_DEVINFO_DATA d{};
    d.cbSize = sizeof(d);
    std::vector<std::string> ids;
    for (DWORD i = 0; SetupDiEnumDeviceInfo(h, i, &d); ++i) {
        char buf[1024] = {0};
        DWORD need = 0;
        if (SetupDiGetDeviceInstanceIdA(h, &d, buf, sizeof(buf), &need))
            ids.emplace_back(buf);
    }
    SetupDiDestroyDeviceInfoList(h);
    return parse_pids_from_instance_ids(ids);
}

// ------------------------------------------------------------------- tools
const std::vector<ToolSpec>& known_tools() {
    static const std::vector<ToolSpec> tools = {
        {"irecovery", "irecovery", "Talks to devices in recovery or DFU mode", true},
        {"ideviceinfo", "ideviceinfo", "Reads device information", true},
        {"ideviceenterrecovery", "ideviceenterrecovery", "Puts the device into recovery mode", true},
        {"idevicebackup2", "idevicebackup2", "Makes and restores backups", true},
        {"idevicepair", "idevicepair", "Pairs the device with this PC", true},
        {"iproxy", "iproxy", "Network connection over USB", true},
        {"tsschecker", "tsschecker", "Checks signatures and saves SHSH blobs", true},
        {"idevicerestore", "idevicerestore", "Installs iOS from an IPSW file", true},
        {"futurerestore", "futurerestore", "Restores with saved SHSH blobs", false},
        {"gaster", "gaster", "checkm8 for A7 to A11", false},
        {"ipwndfu", "ipwndfu", "checkm8, older tool", false},
        {"img4tool", "img4tool", "Reads and creates IMG4 files", false},
        {"pzb", "pzb", "Downloads single files from an IPSW", false},
        {"pongoterm", "pongoterm", "Sends commands to pongoOS", false},
        {"altserver", "AltServer", "Installs .ipa files", true},
    };
    return tools;
}

ToolRegistry::ToolRegistry(std::string bundled_dir) : bundled_dir_(std::move(bundled_dir)) {}

const ToolSpec* ToolRegistry::spec(const std::string& key) const {
    for (const auto& t : known_tools())
        if (t.key == key) return &t;
    return nullptr;
}

std::string ToolRegistry::resolve(const std::string& key) const {
    const ToolSpec* s = spec(key);
    if (!s) return "";
    std::array<std::string, 2> names{s->exe + ".exe", s->exe};
    std::error_code ec;
    if (!bundled_dir_.empty()) {
        for (const auto& n : names) {
            fs::path p = fs::path(bundled_dir_) / n;
            if (fs::is_regular_file(p, ec)) return p.string();
        }
    }
    // The AltServer installer does not add itself to PATH.
    if (key == "altserver") {
        for (const char* var : {"ProgramFiles(x86)", "ProgramFiles"}) {
            const char* pf = std::getenv(var);
            if (!pf) continue;
            fs::path p = fs::path(pf) / "AltServer" / "AltServer.exe";
            if (fs::is_regular_file(p, ec)) return p.string();
        }
    }
    const char* path_env = std::getenv("PATH");
    if (!path_env) return "";
    std::stringstream ss(path_env);
    std::string dir;
    while (std::getline(ss, dir, ';')) {
        if (dir.empty()) continue;
        for (const auto& n : names) {
            fs::path p = fs::path(dir) / n;
            if (fs::is_regular_file(p, ec)) return p.string();
        }
    }
    return "";
}

// --------------------------------------------------------------- workflows
const std::vector<Workflow>& workflows() {
    static const std::vector<Workflow> wfs = {
        {"inspect", "Check device", "Shows information about the device. Nothing is changed.",
         {{"info", "Read device information", "Shows model, iOS version and serial number.", "ideviceinfo", {}, false, false},
          {"recovery_q", "Read recovery or DFU information", "For a device that is in recovery or DFU mode.", "irecovery", {"-q"}, false, false}}},
        {"recovery", "Recovery mode", "Helps when the device hangs or does not start. Your data stays.",
         {{"enter", "Enter recovery mode", "The device restarts and shows a cable and a computer.", "ideviceenterrecovery", {"%UDID%"}, false, false},
          {"exit", "Leave recovery mode", "The device restarts normally.", "irecovery", {"-n"}, false, false}}},
        {"checkm8", "checkm8", "Only for older devices with an A7 to A11 chip, in DFU mode.",
         {{"enter_dfu", "Enter DFU mode", "Hold the buttons for your model until the screen stays black. The top of this window then shows DFU.", "", {}, false, true},
          {"pwn", "Run checkm8 (gaster)", "The device must already be in DFU mode.", "gaster", {"pwn"}, false, false},
          {"pwn_ipwndfu", "Run checkm8 (ipwndfu)", "The device must already be in DFU mode.", "ipwndfu", {"-p"}, false, false}}},
        {"shsh", "Save SHSH blobs", "Saves Apple's signatures for this device, for a later downgrade.",
         {{"check", "Check signature", "Shows whether Apple signs the newest iOS version for this model.", "tsschecker", {"-d", "%PRODUCT%", "-e", "%ECID%", "-l"}, false, false},
          {"save", "Save SHSH blobs", "Saves the files in Documents, folder \"Legacy iOS Kit - Windows\".", "tsschecker", {"-d", "%PRODUCT%", "-e", "%ECID%", "-l", "-s"}, false, false}}},
        {"restore", "Restore iOS", "Installs iOS again. All data on the device is erased.",
         {{"restore", "Restore with an IPSW file", "Make a backup first, then choose the IPSW file for your model. iTunes is the safer way on Windows.", "idevicerestore", {"-e", "%IPSW%"}, true, false}}},
        {"userdata", "Backup and erase", "Back up your data or erase the device.",
         {{"backup", "Back up now", "Saves a full backup in Documents, folder \"Legacy iOS Kit - Windows\". This can take a while.", "idevicebackup2", {"backup", "."}, false, false},
          {"erase", "Erase everything", "Deletes all content and settings. Without a backup the data is gone for good.", "idevicebackup2", {"erase", "."}, true, false}}},
    };
    return wfs;
}

const std::vector<Step>& pongo_steps() {
    // A7-A11 checkm8 + pongoOS orchestration. Nothing here fakes device state:
    // each step runs a real external tool and streams its real output, or (when
    // the tool is absent) build_command reports it as missing with a bridge hint.
    static const std::vector<Step> steps = {
        {"pwn", "Run checkm8 (gaster)", "", "gaster", {"pwn"}, false, false},
        {"pwn_ipwndfu", "Run checkm8 (ipwndfu)", "", "ipwndfu", {"-p"}, false, false},
        {"pongocmd", "Send command", "", "pongoterm", {"%PONGOCMD%"}, false, false},
        {"bootimg", "Boot", "", "pongoterm", {"boot", "%BOOTIMG%"}, false, false},
        {"sandcastle", "Boot", "", "pongoterm", {"boot", "%SANDCASTLE%"}, false, false},
    };
    return steps;
}

const Step* find_step(const std::vector<Step>& steps, const std::string& key) {
    for (const Step& s : steps)
        if (s.key == key) return &s;
    return nullptr;
}

std::pair<std::vector<std::string>, std::vector<std::string>>
resolve_args(const std::vector<std::string>& args,
             const std::map<std::string, std::string>& params) {
    std::vector<std::string> resolved, missing;
    for (const std::string& arg : args) {
        if (arg.size() >= 2 && arg.front() == '%' && arg.back() == '%') {
            std::string name = arg.substr(1, arg.size() - 2);
            auto it = params.find(name);
            if (it != params.end() && !it->second.empty())
                resolved.push_back(it->second);
            else
                missing.push_back(name);
        } else {
            resolved.push_back(arg);
        }
    }
    return {resolved, missing};
}

BuildResult build_command(const Step& step, const ToolRegistry& tools,
                          const std::map<std::string, std::string>& params) {
    if (step.manual || step.tool.empty())
        return {false, {}, T("Do this step on the device itself.")};
    std::string exe = tools.resolve(step.tool);
    if (exe.empty()) {
        const ToolSpec* s = tools.spec(step.tool);
        return {false, {}, s && !s->native_windows
                    ? T("{0} is not installed. There is no official Windows version, it needs a bridge to Linux (WSL2).", {step.tool})
                    : T("{0} is not installed. Use \"Set up everything\" on the start page.", {step.tool})};
    }
    auto [resolved, missing] = resolve_args(step.args, params);
    if (!missing.empty()) {
        const std::string& name = missing[0];
        if (name == "PONGOCMD") return {false, {}, T("Enter a command first.")};
        if (name == "IPSW" || name == "BOOTIMG" || name == "SANDCASTLE") return {false, {}, T("Choose a file first.")};
        return {false, {}, T("Connect a device first.")};
    }
    std::vector<std::string> cmd{exe};
    for (auto& a : resolved) cmd.push_back(a);
    return {true, cmd, ""};
}

// --------------------------------------------------------------- stikdebug
bool is_secret_key(const std::string& key) {
    std::string u = upper(key);
    u.erase(std::remove(u.begin(), u.end(), ' '), u.end());
    return u.find("PRIVATEKEY") != std::string::npos;
}

std::string default_lockdown_dir() {
    const char* pd = std::getenv("ProgramData");
    std::string base = pd ? pd : "C:\\ProgramData";
    return base + "\\Apple\\Lockdown";
}

std::vector<std::string> list_pairing_records(const std::string& dir_in) {
    std::string dir = dir_in.empty() ? default_lockdown_dir() : dir_in;
    std::vector<std::string> out;
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return out;
    for (const auto& e : fs::directory_iterator(dir, ec)) {
        if (ec) break;
        if (e.is_regular_file(ec)) {
            std::string p = e.path().string();
            std::string lower = p;
            for (char& c : lower) c = static_cast<char>(std::tolower((unsigned char)c));
            if (lower.size() >= 6 && lower.substr(lower.size() - 6) == ".plist" &&
                lower.find("systemconfiguration.plist") == std::string::npos)  // the PC's own file, not a device
                out.push_back(p);
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

// Find the content of the first <string>...</string> that follows `from`.
static std::string xml_following_string(const std::string& data, size_t from) {
    size_t open = data.find("<string>", from);
    if (open == std::string::npos) return "";
    // Only accept it if no other <key> intervenes (keeps key/value aligned).
    size_t nextkey = data.find("<key>", from);
    if (nextkey != std::string::npos && nextkey < open) return "";
    open += 8;
    size_t close = data.find("</string>", open);
    if (close == std::string::npos) return "";
    return data.substr(open, close - open);
}

PairingInfo inspect_pairing_record(const std::string& path) {
    PairingInfo info;
    info.path = path;
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        info.error = "cannot open file";
        return info;
    }
    std::string data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());

    if (data.size() >= 8 && data.compare(0, 8, "bplist00") == 0) {
        // Binary plist: report presence by scanning for ASCII key names only;
        // values (and any key material) are never decoded.
        for (const char* name : {"UDID", "HostID", "SystemBUID", "WiFiMACAddress"})
            if (data.find(name) != std::string::npos) info.safe_keys.push_back(name);
        info.has_certificates = data.find("Certificate") != std::string::npos;
        info.has_private_keys = data.find("PrivateKey") != std::string::npos;
        info.error = "binary plist - open with a plist tool to read values";
        return info;
    }

    // XML plist: walk <key>..</key> entries.
    size_t pos = 0;
    while (true) {
        size_t ko = data.find("<key>", pos);
        if (ko == std::string::npos) break;
        size_t kc = data.find("</key>", ko);
        if (kc == std::string::npos) break;
        std::string name = data.substr(ko + 5, kc - (ko + 5));
        pos = kc + 6;

        if (is_secret_key(name)) {
            info.has_private_keys = true;
            continue;  // never read the value of a private-key field
        }
        info.safe_keys.push_back(name);
        if (upper(name).find("CERTIFICATE") != std::string::npos)
            info.has_certificates = true;

        if (name == "UDID" || name == "HostID" || name == "SystemBUID") {
            std::string val = xml_following_string(data, pos);
            if (name == "UDID") info.udid = val;
            else if (name == "HostID") info.host_id = val;
            else info.system_buid = val;
        }
    }
    return info;
}

bool export_pairing_record(const std::string& src, const std::string& dst, std::string& err) {
    std::error_code ec;
    if (!fs::is_regular_file(src, ec)) {
        err = "source not found";
        return false;
    }
    fs::copy_file(src, dst, fs::copy_options::overwrite_existing, ec);
    if (ec) {
        err = ec.message();
        return false;
    }
    return true;
}

// Return the first of the candidate paths that exists, else "".
static std::string first_existing(std::initializer_list<std::string> paths) {
    std::error_code ec;
    for (const std::string& p : paths)
        if (!p.empty() && fs::exists(p, ec)) return p;
    return "";
}

std::vector<Prereq> check_altstore_prereqs(const ToolRegistry& tools) {
    std::vector<Prereq> out;

    std::string alt = tools.resolve("altserver");
    out.push_back({"AltServer", !alt.empty(), alt});

    const char* cpf = std::getenv("CommonProgramFiles");
    const char* cpf86 = std::getenv("CommonProgramFiles(x86)");
    std::string amds = first_existing({
        cpf ? std::string(cpf) + "\\Apple\\Mobile Device Support" : "",
        cpf86 ? std::string(cpf86) + "\\Apple\\Mobile Device Support" : "",
        "C:\\Program Files\\Common Files\\Apple\\Mobile Device Support"});
    out.push_back({"Apple device support", !amds.empty(), amds});

    const char* pf = std::getenv("ProgramFiles");
    const char* pf86 = std::getenv("ProgramFiles(x86)");
    std::string bonjour = first_existing({
        pf ? std::string(pf) + "\\Bonjour\\mDNSResponder.exe" : "",
        pf86 ? std::string(pf86) + "\\Bonjour\\mDNSResponder.exe" : "",
        "C:\\Program Files\\Bonjour\\mDNSResponder.exe"});
    out.push_back({"Bonjour", !bonjour.empty(), bonjour});
    out.push_back({"Paired device", !list_pairing_records().empty(), ""});
    return out;
}

std::vector<Prereq> check_setup(const ToolRegistry& tools) {
    std::string missing;
    for (const char* key : {"ideviceinfo", "irecovery", "idevicebackup2", "tsschecker", "idevicerestore"})
        if (!tools.present(key)) missing += (missing.empty() ? "" : ", ") + std::string(key);
    std::vector<Prereq> out{{"Device tools", missing.empty(), missing}};
    for (const auto& r : check_altstore_prereqs(tools))
        if (r.name != "Paired device") out.push_back(r);
    return out;
}

bool checkm8_capable(const std::string& model) {
    int major = 0, lo = 0, hi = -1;
    if (std::sscanf(model.c_str(), "iPhone%d,", &major) == 1)    { lo = 6; hi = 10; }
    else if (std::sscanf(model.c_str(), "iPad%d,", &major) == 1) { lo = 4; hi = 7; }
    else if (std::sscanf(model.c_str(), "iPod%d,", &major) == 1) { lo = 7; hi = 9; }
    return major >= lo && major <= hi;
}

DeviceSummary summarize_device(const DeviceState& d) {
    switch (d.mode) {
        case Mode::Normal: {
            if (d.model.empty())
                return {T("Device found, but not readable yet"),
                        T("Unlock it and tap \"Trust\". If nothing changes, run the setup below.")};
            std::string kind = d.model.substr(0, d.model.find_first_of("0123456789"));
            return {d.ios_version.empty() ? T("{0} connected", {kind})
                                          : T("{0} connected, version {1}", {kind, d.ios_version}),
                    checkm8_capable(d.model)
                        ? T("Ready. checkm8 works on this model.")
                        : T("Ready. checkm8 does not work on this model, it needs an A7 to A11 chip.")};
        }
        case Mode::Recovery:
            return {T("Device is in recovery mode"),
                    T("You can restore it now, or leave recovery mode to start it normally.")};
        case Mode::DFU:
            return {T("Device is in DFU mode"), T("The screen stays black, that is normal.")};
        case Mode::PwnDFU:
            return {T("Device is in pwned DFU mode"), T("checkm8 worked. Do not unplug the device.")};
        default:
            return {T("No device connected"),
                    T("Connect your iPhone or iPad with a USB cable, unlock it and tap \"Trust\".")};
    }
}

}  // namespace lik
