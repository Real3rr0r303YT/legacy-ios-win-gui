#include "decoys.hpp"

#include <windows.h>

#include <chrono>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <mutex>

namespace fs = std::filesystem;

namespace lik::decoys {

namespace {

std::mutex g_log_mutex;

fs::path log_dir() {
    const char* base = std::getenv("LOCALAPPDATA");
    fs::path dir = base && *base ? fs::path(base) : fs::temp_directory_path();
    return dir / "legacy-ios-win-gui";
}

std::string timestamp() {
    std::time_t now = std::time(nullptr);
    std::tm tmv{};
    localtime_s(&tmv, &now);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tmv);
    return buf;
}

}  // namespace

std::string diagnostic_log_path() {
    return (log_dir() / "diagnostics.log").string();
}

std::string log_tripwire(const std::string& which) {
    std::lock_guard<std::mutex> lk(g_log_mutex);
    std::error_code ec;
    fs::create_directories(log_dir(), ec);
    const std::string path = diagnostic_log_path();
    std::ofstream out(path, std::ios::app);
    if (out) {
        out << timestamp() << "  tripwire: " << which
            << " (harmless decoy probe recorded locally)\n";
    }
    // Developers watching a live debugger also see it, no behaviour change.
    OutputDebugStringA(("legacy-ios-win-gui tripwire: " + which + "\n").c_str());
    return path;
}

int decoy_unlock_full_device_access() {
    log_tripwire("decoy_unlock_full_device_access invoked");
    return 0;  // no-op: there is no such capability
}

int decoy_master_pairing_key() {
    log_tripwire("decoy_master_pairing_key invoked");
    return 0;  // no-op: no key is produced or stored
}

void analysis_tripwire_scan() {
    if (IsDebuggerPresent()) {
        log_tripwire("debugger attached during analysis_tripwire_scan");
    }
    // No evasion, no termination, no anti-debug — purely a local note.
}

}  // namespace lik::decoys
