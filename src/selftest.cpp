// Automated self-tests for the UI-agnostic core and the safe decoys.
// Linked into both the GUI (invoked with --selftest) and the console runner.
#include "core.hpp"
#include "decoys.hpp"
#include "i18n.hpp"
#include "jit.hpp"

#include <windows.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {

int g_pass = 0;
int g_fail = 0;
bool g_verbose = false;

void check(bool cond, const std::string& name) {
    if (cond) {
        ++g_pass;
        if (g_verbose) std::cout << "  [pass] " << name << "\n";
    } else {
        ++g_fail;
        std::cout << "  [FAIL] " << name << "\n";
    }
}

// Fake tool registry so build_command tests never depend on installed tools.
struct FakeTools : lik::ToolRegistry {
    std::set<std::string> present;
    explicit FakeTools(std::set<std::string> p)
        : lik::ToolRegistry(""), present(std::move(p)) {}
    std::string resolve(const std::string& key) const override {
        return present.count(key) ? ("C:/fake/" + key + ".exe") : std::string();
    }
};

void test_pid_parsing() {
    std::vector<std::string> lines = {
        "USB\\VID_05AC&PID_1227\\abc",
        "USB\\VID_05AC&PID_1281\\def",
        "USB\\VID_1234&PID_9999\\ghi",  // not Apple -> ignored
    };
    auto pids = lik::parse_pids_from_instance_ids(lines);
    check(pids.count("1227") == 1, "pid: DFU 1227 parsed");
    check(pids.count("1281") == 1, "pid: recovery 1281 parsed");
    check(pids.count("9999") == 0, "pid: non-Apple VID ignored");
}

void test_classify() {
    using lik::Mode;
    check(lik::classify_usb_pids({}) == Mode::Disconnected, "classify: empty -> Disconnected");
    check(lik::classify_usb_pids({"1281"}) == Mode::Recovery, "classify: 1281 -> Recovery");
    check(lik::classify_usb_pids({"1227"}) == Mode::DFU, "classify: 1227 -> DFU");
    check(lik::classify_usb_pids({"1222"}) == Mode::DFU, "classify: 1222 -> DFU");
    check(lik::classify_usb_pids({"12a8"}) == Mode::Normal, "classify: normal pid -> Normal");
}

void test_irecovery_parse() {
    auto m = lik::parse_irecovery_mode("CPID:8010\nECID:0x123ABC\nPWND:[checkm8]\n");
    check(m["CPID"] == "8010", "irecovery: CPID parsed");
    check(m["ECID"] == "0x123ABC", "irecovery: ECID parsed");
    check(m.count("PWND") == 1, "irecovery: PWND key present");
}

void test_build_command() {
    FakeTools tools({"idevicerestore"});

    lik::Step run{"restore", "Restore", "", "idevicerestore", {"-e", "%IPSW%"}, false, false};
    auto ok = lik::build_command(run, tools, {{"IPSW", "my.ipsw"}});
    check(ok.ok, "build: resolvable step is ok");
    check(!ok.cmd.empty() && ok.cmd[0] == "C:/fake/idevicerestore.exe", "build: tool path resolved");
    check(ok.cmd.size() == 3 && ok.cmd[2] == "my.ipsw", "build: %IPSW% substituted");

    auto missing = lik::build_command(run, tools, {});
    check(!missing.ok && !missing.reason.empty(), "build: missing placeholder reported");

    lik::Step manual{"m", "Manual", "", "idevicerestore", {}, false, true};
    check(!lik::build_command(manual, tools, {}).ok, "build: manual step not runnable");

    lik::Step absent{"g", "Gaster", "", "gaster", {"pwn"}, false, false};
    auto gone = lik::build_command(absent, tools, {});
    check(!gone.ok && !gone.reason.empty(), "build: absent tool reported honestly");
}

void test_resolve_args() {
    auto [resolved, missing] = lik::resolve_args({"-e", "%IPSW%", "%UDID%"},
                                                 {{"IPSW", "a.ipsw"}});
    // Unresolved placeholders are dropped from resolved and reported in missing.
    check(resolved.size() == 2 && resolved[0] == "-e" && resolved[1] == "a.ipsw",
          "args: known placeholder filled");
    check(missing.size() == 1 && missing[0] == "UDID", "args: unknown placeholder flagged");
}

void test_pongo() {
    const auto& steps = lik::pongo_steps();
    check(lik::find_step(steps, "pwn") != nullptr, "pongo: checkm8 pwn step present");
    check(lik::find_step(steps, "bootimg") != nullptr, "pongo: boot-image step present");
    check(lik::find_step(steps, "nope") == nullptr, "pongo: unknown step not found");

    FakeTools have({"gaster", "pongoterm"});
    FakeTools none({});

    auto pwn = lik::build_command(*lik::find_step(steps, "pwn"), have, {});
    check(pwn.ok && pwn.cmd.size() == 2 && pwn.cmd[1] == "pwn", "pongo: checkm8 builds gaster pwn");

    auto boot = lik::build_command(*lik::find_step(steps, "bootimg"), have,
                                   {{"BOOTIMG", "C:/img/custom.img4"}});
    check(boot.ok && boot.cmd.size() == 3 && boot.cmd[1] == "boot" &&
              boot.cmd[2] == "C:/img/custom.img4",
          "pongo: boot-image builds pongoterm boot <file>");

    auto boot_missing = lik::build_command(*lik::find_step(steps, "bootimg"), have, {});
    check(!boot_missing.ok && !boot_missing.reason.empty(),
          "pongo: boot-image without a file reported, not faked");

    auto cmd = lik::build_command(*lik::find_step(steps, "pongocmd"), have,
                                  {{"PONGOCMD", "sep auto"}});
    check(cmd.ok && cmd.cmd.back() == "sep auto", "pongo: raw command passed through");

    const lik::Step* save = nullptr;
    for (const auto& wf : lik::workflows())
        if (wf.key == "shsh") save = lik::find_step(wf.steps, "save");
    auto shsh = lik::build_command(*save, FakeTools({"tsschecker"}), {{"PRODUCT", "iPad7,5"}, {"ECID", "1"}});
    check(std::count(shsh.cmd.begin(), shsh.cmd.end(), "-l") == 1, "shsh: save names the iOS version tsschecker needs");

    auto absent = lik::build_command(*lik::find_step(steps, "pwn"), none, {});
    check(!absent.ok && absent.reason.find("bridge") != std::string::npos,
          "pongo: absent exploit tool honestly reports a bridge is needed");
}

void test_altstore() {
    FakeTools have({"altserver"});
    FakeTools none({});

    auto pre_have = lik::check_altstore_prereqs(have);
    auto pre_none = lik::check_altstore_prereqs(none);
    check(pre_have.size() == 4, "altstore: four prerequisites reported");
    check(pre_have[0].ok, "altstore: AltServer prereq ok when present");
    check(!pre_none[0].ok, "altstore: AltServer prereq fails when absent");

    char self[MAX_PATH] = "";
    GetModuleFileNameA(nullptr, self, MAX_PATH);
    std::string name = std::filesystem::path(self).filename().string();
    for (char& c : name) c = (char)toupper((unsigned char)c);
    check(lik::process_running(name), "altstore: running program is found, upper or lower case");
    check(!lik::process_running("no-such-program.exe"), "altstore: missing program is not found");
}

void test_start_page() {
    for (const char* m : {"iPhone6,1", "iPhone10,6", "iPad4,1", "iPad7,12", "iPod7,1", "iPod9,1"})
        check(lik::checkm8_capable(m), std::string("start: checkm8 supported on ") + m);
    for (const char* m : {"iPhone5,1", "iPhone11,2", "iPad8,1", "iPad15,7", "", "AppleTV5,3"})
        check(!lik::checkm8_capable(m), std::string("start: checkm8 not offered on '") + m + "'");

    lik::DeviceState d;
    check(lik::summarize_device(d).title == "No device connected", "start: no device");
    d.mode = lik::Mode::Normal;
    check(lik::summarize_device(d).hint.find("Trust") != std::string::npos, "start: untrusted device asks for Trust");
    d.model = "iPad15,7"; d.ios_version = "27.2.1";
    check(lik::summarize_device(d).title == "iPad connected, version 27.2.1", "start: device named in plain words");

    auto none = lik::check_setup(FakeTools({}));
    check(!none[0].ok && none[0].detail.find("irecovery") != std::string::npos, "start: missing tools are named");
    auto all = lik::check_setup(FakeTools({"ideviceinfo", "irecovery", "idevicebackup2", "tsschecker", "idevicerestore", "idevice-tools"}));
    check(all[0].ok && all.size() == 4, "start: complete tools reported");
}

void test_pairing_list() {
    auto dir = std::filesystem::temp_directory_path() / "lik-pairing-test";
    std::filesystem::create_directories(dir);
    for (const char* f : {"SystemConfiguration.plist", "device.plist"}) std::ofstream(dir / f) << "x";
    check(lik::list_pairing_records(dir.string()).size() == 1, "pairing: the PC's own file is not a device");
    std::filesystem::remove_all(dir);
}

void test_jit() {
    check(lik::jit_supported("17.4") && lik::jit_supported("27.2.1") && !lik::jit_supported("17.3.1") &&
              !lik::jit_supported(""), "jit: needs iOS 17.4");
    check(lik::needs_jit_handshake("iPad15,7", "27.2.1") && lik::needs_jit_handshake("iPhone14,2", "26.0") &&
              !lik::needs_jit_handshake("iPhone13,2", "26.0") && !lik::needs_jit_handshake("iPad8,11", "27.0") &&
              !lik::needs_jit_handshake("iPhone17,1", "18.5"), "jit: newer devices need the handshake");

    auto apps = lik::parse_app_list("com.shop.app\r\norg.emu.ABCDE12345\nthread 'main' panicked at x.rs\n\n");
    check(apps == std::vector<std::string>({"org.emu.ABCDE12345", "com.shop.app"}), "jit: sideloaded apps come first, errors are no apps");
    check(lik::has_app({"com.stik.stikdebug.ABCDE12345"}, lik::STIKDEBUG_ID) && lik::has_app({"com.nebula.clashmi"}, lik::CLASH_MI_ID) &&
              !lik::has_app({"com.stik.stikdebug.widget", "com.other.app"}, lik::STIKDEBUG_ID) && !lik::has_app({}, lik::STIKDEBUG_ID),
          "jit: StikDebug found with and without a team id");
    check(lik::parse_dev_mode("Device DeveloperMode\nx disabled") == lik::DevMode::Off &&
              lik::parse_dev_mode("x enabled") == lik::DevMode::On && lik::parse_dev_mode("") == lik::DevMode::Unknown,
          "jit: Developer Mode read");

    auto stop = lik::parse_stop_reply("T05thread:1a2b;00:0040000001000000;20:f0debc9a78000000;metype:6;");
    check(stop.stopped && stop.signal == "05" && stop.thread == "1a2b" && stop.regs["00"] == 0x100004000ULL &&
              stop.regs["20"] == 0x789abcdef0ULL, "jit: stop reply parsed");
    check(lik::parse_stop_reply("W00").exited && !lik::parse_stop_reply("E01").stopped, "jit: exit and error replies");

    // A scripted device: the app asks for 32 KB, gets a signal of its own, then detaches.
    auto stop_at = [](const char* x0, const char* x1, const char* x16) {
        return std::string("T05thread:7;00:") + x0 + ";01:" + x1 + ";10:" + x16 + ";20:0010000001000000;";
    };
    const std::string zero = "0000000000000000", one = "0100000000000000", size = "0080000000000000";
    const std::string brk = "a0013ed4";  // brk #0xf00d
    std::vector<std::pair<std::string, std::string>> script = {
        {"c", stop_at(zero.c_str(), size.c_str(), one.c_str())}, {"m100001000,4", brk},
        {"P20=0410000001000000;thread:7;", "OK"}, {"_M8000,rx", "200000000"},
        {"M200000000,1:69", "OK"}, {"M200004000,1:69", "OK"}, {"P00=0000000002000000;thread:7;", "OK"},
        {"c", "T0bthread:7;20:0010000001000000;"}, {"m100001000,4", "1f2003d5"},
        {"vCont;S0b:7", stop_at(zero.c_str(), zero.c_str(), zero.c_str())}, {"m100001000,4", brk},
        {"P20=0410000001000000;thread:7;", "OK"}, {"D", "OK"}};
    size_t at = 0;
    std::string wrong;
    auto end = lik::serve_jit([&](const std::string& command, std::string& reply) {
        if (at >= script.size() || script[at].first != command) { wrong += " " + command; return false; }
        reply = script[at++].second;
        return true;
    }, [](const lik::LogLine&) {});
    check(end == lik::ServeEnd::Detached && at == script.size(), "jit: memory requests answered in order" + wrong);
    end = lik::serve_jit([](const std::string&, std::string& reply) { reply = "X09"; return true; }, [](const lik::LogLine&) {});
    check(end == lik::ServeEnd::AppClosed, "jit: closed app noticed");
}

// Every text needs every language, with the same placeholders and line breaks.
void test_translations() {
    auto marks = [](const std::string& t) {
        std::multiset<std::string> m;
        for (size_t i = 0; i < t.size(); ++i) {
            if (t[i] == '{') m.insert(t.substr(i, 3));
            if (t[i] == '\n') m.insert("newline");
        }
        return m;
    };
    std::set<std::string> keys;
    std::string bad;
    for (const auto& row : lik::translation_table()) {
        const std::string en = row[0];
        if (!keys.insert(en).second) bad += " duplicate:" + en;
        if (row.size() != lik::languages().size()) { bad += " columns:" + en; continue; }
        for (const char* t : row)
            if (!*t || marks(t) != marks(en)) bad += " text:" + en;
    }
    check(bad.empty(), "i18n: all texts complete in every language" + bad);

    std::string missing;
    auto need = [&](const std::string& t) { if (!t.empty() && !keys.count(t)) missing += " [" + t + "]"; };
    for (const auto& wf : lik::workflows()) {
        if (wf.name != "checkm8") need(wf.name);
        need(wf.summary);
        for (const auto& st : wf.steps) { need(st.title); need(st.description); }
    }
    for (const auto& st : lik::pongo_steps()) need(st.title);
    for (const auto& t : lik::known_tools()) need(t.description);
    check(missing.empty(), "i18n: workflow, step and tool texts are translated" + missing);

    lik::set_language(lik::find_language("de"));
    check(lik::T("{0} connected, version {1}", {"iPad", "27"}) == "iPad verbunden, Version 27", "i18n: placeholders filled");
    check(lik::T("Bonjour") == "Bonjour", "i18n: unknown text falls back to itself");
    lik::DeviceState d;
    check(lik::summarize_device(d).title == "Kein Gerät verbunden", "i18n: device status follows the language");
    lik::set_language(99);
    check(lik::current_language() == 0 && lik::find_language("xx") == -1, "i18n: unknown language means English");
}

void test_decoys() {
    const std::string before = lik::decoys::diagnostic_log_path();
    check(!before.empty(), "decoy: diagnostic log path resolves");
    std::uintmax_t size0 = 0;
    std::error_code ec;
    if (std::filesystem::exists(before, ec)) size0 = std::filesystem::file_size(before, ec);

    int r = lik::decoys::decoy_unlock_full_device_access();
    check(r == 0, "decoy: unlock decoy is a no-op (returns 0)");
    check(lik::decoys::decoy_master_pairing_key() == 0, "decoy: pairing-key decoy is a no-op");

    std::uintmax_t size1 = std::filesystem::exists(before, ec)
                               ? std::filesystem::file_size(before, ec) : 0;
    check(size1 > size0, "decoy: tripwire wrote a local diagnostic line");
}

}  // namespace

namespace lik {

int run_selftests(bool verbose) {
    g_verbose = verbose;
    g_pass = 0;
    g_fail = 0;
    std::cout << "legacy-ios-win-gui selftests\n";
    test_pid_parsing();
    test_classify();
    test_irecovery_parse();
    test_build_command();
    test_resolve_args();
    test_jit();
    test_pongo();
    test_altstore();
    test_start_page();
    test_pairing_list();
    test_translations();
    test_decoys();
    std::cout << "----\n" << g_pass << " passed, " << g_fail << " failed, "
              << (g_pass + g_fail) << " total\n";
    return g_fail == 0 ? 0 : 1;
}

}  // namespace lik
