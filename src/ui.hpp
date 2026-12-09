// Win32 GUI entry. Declared separately so main.cpp stays tiny and testable.
#pragma once
#include <windows.h>

namespace lik {
int run_gui(HINSTANCE hInstance, int nCmdShow);
}
