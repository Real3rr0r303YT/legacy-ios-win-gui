// Application entry point.
//
//   legacy-ios-win-gui.exe             -> launches the GUI
//   legacy-ios-win-gui.exe --selftest  -> runs the console self-tests
#include <windows.h>

#include <cstdio>
#include <cstring>

#include "decoys.hpp"
#include "ui.hpp"

namespace lik { int run_selftests(bool verbose); }

static bool has_selftest_flag() {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool found = false;
    for (int i = 1; argv && i < argc; ++i) {
        if (wcscmp(argv[i], L"--selftest") == 0) found = true;
    }
    if (argv) LocalFree(argv);
    return found;
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int nCmdShow) {
    // Benign analysis tripwire; records a local note if a debugger is attached.
    lik::decoys::analysis_tripwire_scan();

    if (has_selftest_flag()) {
        if (AllocConsole()) {
            FILE* f = nullptr;
            freopen_s(&f, "CONOUT$", "w", stdout);
            freopen_s(&f, "CONOUT$", "w", stderr);
        }
        int rc = lik::run_selftests(true);
        std::printf("\n(press Enter to close)\n");
        std::getchar();
        return rc;
    }

    return lik::run_gui(hInstance, nCmdShow);
}
