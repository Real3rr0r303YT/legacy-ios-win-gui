// Automated self-tests for the UI-agnostic core and the safe decoys.
// Linked into both the GUI (invoked with --selftest) and the console runner.
#include "core.hpp"
#include "decoys.hpp"

#include <filesystem>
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

void test_secret_filter() {
    check(lik::is_secret_key("DevicePrivateKey"), "secret: DevicePrivateKey flagged");
    check(lik::is_secret_key("HostPrivateKey"), "secret: HostPrivateKey flagged");
    check(!lik::is_secret_key("HostCertificate"), "secret: certificate not a secret");
    check(!lik::is_secret_key("UDID"), "secret: UDID not a secret");
}

void test_pongo() {
    const auto& steps = lik::pongo_steps();
    check(lik::find_step(steps, "pwn") != nullptr, "pongo: checkm8 pwn step present");
    check(lik::find_step(steps, "bootimg") != nullptr, "pongo: boot-image step present");
    check(lik::find_step(steps, "sandcastle") != nullptr, "pongo: sandcastle step present");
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

    auto sand = lik::build_command(*lik::find_step(steps, "sandcastle"), have,
                                   {{"SANDCASTLE", "C:/sc/sandcastle.img4"}});
    check(sand.ok && sand.cmd.back() == "C:/sc/sandcastle.img4",
          "pongo: sandcastle builds with picked image");

    auto cmd = lik::build_command(*lik::find_step(steps, "pongocmd"), have,
                                  {{"PONGOCMD", "sep auto"}});
    check(cmd.ok && cmd.cmd.back() == "sep auto", "pongo: raw command passed through");

    auto absent = lik::build_command(*lik::find_step(steps, "pwn"), none, {});
    check(!absent.ok && absent.reason.find("bridge") != std::string::npos,
          "pongo: absent exploit tool honestly reports a bridge is needed");
}

void test_altstore() {
    const auto& steps = lik::altstore_steps();
    const lik::Step* s = lik::find_step(steps, "sideload");
    check(s != nullptr, "altstore: sideload step present");
    if (!s) return;

    FakeTools have({"altserver"});
    FakeTools none({});

    auto ok = lik::build_command(*s, have,
                                 {{"UDID", "00008030-ABC"}, {"APPLEID", "me@example.com"},
                                  {"IPA", "C:/apps/AltStore.ipa"}});
    check(ok.ok && ok.cmd.size() == 6 && ok.cmd[1] == "-u" && ok.cmd[2] == "00008030-ABC" &&
              ok.cmd[3] == "-a" && ok.cmd[4] == "me@example.com" &&
              ok.cmd[5] == "C:/apps/AltStore.ipa",
          "altstore: sideload builds AltServer -u <udid> -a <appleid> <ipa>");

    auto no_ipa = lik::build_command(*s, have,
                                     {{"UDID", "x"}, {"APPLEID", "me@example.com"}});
    check(!no_ipa.ok && !no_ipa.reason.empty(), "altstore: missing .ipa reported, not faked");

    auto absent = lik::build_command(*s, none,
                                     {{"UDID", "x"}, {"APPLEID", "y"}, {"IPA", "z"}});
    check(!absent.ok && absent.reason.find("altserver") != std::string::npos,
          "altstore: absent AltServer honestly reported");

    bool no_pw = true;
    for (const auto& a : ok.cmd)
        if (a == "-p") no_pw = false;
    check(no_pw, "altstore: Apple ID password never in the built command");

    auto pre_have = lik::check_altstore_prereqs(have);
    auto pre_none = lik::check_altstore_prereqs(none);
    check(pre_have.size() == 4, "altstore: four prerequisites reported");
    check(pre_have[0].ok, "altstore: AltServer prereq ok when present");
    check(!pre_none[0].ok, "altstore: AltServer prereq fails when absent");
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
    test_secret_filter();
    test_pongo();
    test_altstore();
    test_decoys();
    std::cout << "----\n" << g_pass << " passed, " << g_fail << " failed, "
              << (g_pass + g_fail) << " total\n";
    return g_fail == 0 ? 0 : 1;
}

}  // namespace lik
