// Native Win32 GUI — Apple / Hackintosh dark theme.
//
// One top-level window owns every control; the "tabs" are a segmented
// selector that shows/hides control groups. All device work runs on a poll
// thread or the ProcessRunner worker and is marshalled back with PostMessage,
// so the UI never blocks on a hung tool.
#include "ui.hpp"

#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <uxtheme.h>

#include <map>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "core.hpp"
#include "decoys.hpp"
#include "i18n.hpp"
#include "jit.hpp"

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif

namespace lik {
namespace {

// ------------------------------------------------------------------- palette
const COLORREF COL_BG      = RGB(22, 24, 28);
const COLORREF COL_PANEL   = RGB(30, 33, 38);
const COLORREF COL_HEADER  = RGB(36, 40, 47);
const COLORREF COL_TEXT    = RGB(232, 234, 238);
const COLORREF COL_SUBTEXT = RGB(150, 156, 166);
const COLORREF COL_ACCENT  = RGB(10, 132, 255);
const COLORREF COL_GREEN   = RGB(48, 209, 88);
const COLORREF COL_ORANGE  = RGB(255, 159, 10);
const COLORREF COL_RED     = RGB(255, 69, 58);
const COLORREF COL_PURPLE  = RGB(191, 90, 242);
const COLORREF COL_TERM    = RGB(12, 14, 17);
const COLORREF COL_BORDER  = RGB(54, 58, 66);

// --------------------------------------------------------------- control ids
enum {
    IDC_SEG0 = 1000, IDC_SEG1, IDC_SEG2, IDC_SEG3, IDC_SEG4, IDC_SEG5, IDC_SEG6,
    IDC_WF_LIST = 1100, IDC_STEP_LIST, IDC_WF_SUMMARY, IDC_STEP_DETAIL,
    IDC_PARAM_EDIT, IDC_BROWSE, IDC_RUN, IDC_CANCEL_RUN,
    IDC_JIT_TITLE = 1200, IDC_JIT_HINT, IDC_JIT_APP, IDC_JIT_TOGGLE, IDC_JIT_TERM,
    IDC_STIK, IDC_STIK_HINT,
    IDC_CM8_HINT = 1250, IDC_CM8_TERM, IDC_CM8_PWN, IDC_CM8_SETUP, IDC_CM8_ROOTFUL, IDC_CM8_ROOTLESS, IDC_PONGO_PROMPT, IDC_PONGO_CMD, IDC_PONGO_SEND,
    IDC_BOOT_PICK, IDC_BOOT_EDIT, IDC_BOOT_RUN,
    IDC_TOOLS_TERM = 1300, IDC_TOOLS_RESCAN, IDC_TOOLS_COUNT,
    IDC_ALT_NOTES = 1350, IDC_ALT_PREREQ, IDC_ALT_OPEN, IDC_ALT_STATUS,
    IDC_PALEN_NOTES = 1360, IDC_PALEN_OPEN,
    IDC_LOG_FILTER = 1400, IDC_CHK_OUT, IDC_CHK_ERR, IDC_CHK_SYS,
    IDC_LOG_COPY, IDC_LOG_SAVE, IDC_LOG_CLEAR, IDC_LOG_EDIT, IDC_STATUS, IDC_DETAILS,
    IDC_LANG = 1450, IDC_LANG0,  // one id per language from here on
    IDC_HOME_TITLE = 1500, IDC_HOME_HINT, IDC_HOME_ASK, IDC_HOME_SETUP_HEAD, IDC_HOME_STATUS,
    IDC_HOME_SETUP, IDC_HOME_GO0,  // one id per HOME_ACTIONS entry from here on
};

const int PAGE_COUNT = 7;
const int PAGE_CHECKM8 = 1, PAGE_JIT = 2;
const int PAGE_HOME = 5;  // shown first; the other pages keep their numbers
const int PAGE_PALEN1X = 6;

// Tab order on screen, as page numbers.
const int TAB_ORDER[PAGE_COUNT] = {PAGE_HOME, 3, 0, 1, 2, 4, PAGE_PALEN1X};
const char* const TAB_LABELS[PAGE_COUNT] = {"Backup & restore", "checkm8", "JIT", "Install apps", "Tools", "Start", "palen1x"};

// Start page buttons: a workflow + step on the Restore page, or another page.
struct HomeAction { const char* label; const char* hint; const char* workflow; int step; int page; };
const HomeAction HOME_ACTIONS[] = {
    {"Install an app", "Put an .ipa file on the device", nullptr, 0, 3},
    {"Back up", "Save your data on this PC", "userdata", 0, 0},
    {"Restore iOS", "Erases the device", "restore", 0, 0},
    {"Recovery mode", "When the device hangs or does not start", "recovery", 0, 0},
    {"Save SHSH blobs", "Signatures for a later downgrade", "shsh", 1, 0},
    {"checkm8", "Only for older devices (A7 to A11)", nullptr, 0, 1},
};
const int HOME_ACTION_COUNT = sizeof(HOME_ACTIONS) / sizeof(HOME_ACTIONS[0]);

const UINT WM_APP_LOG    = WM_APP + 1;  // wParam=Stream, lParam=std::string*
const UINT WM_APP_DONE   = WM_APP + 2;  // wParam=rc
const UINT WM_APP_DEVICE = WM_APP + 3;  // lParam=DeviceState*
const UINT WM_APP_SETUP  = WM_APP + 4;  // wParam=number of failed setup steps
const UINT WM_APP_JIT    = WM_APP + 5;  // wParam=JitState, lParam=std::string* message
const UINT WM_APP_JIT_INFO = WM_APP + 6;  // lParam=JitInfo*

const int TERM_ROW = 22;

struct JitInfo { DevMode dev_mode = DevMode::Unknown; bool loaded = false; std::vector<std::string> apps; };

COLORREF mode_color(Mode m) {
    switch (m) {
        case Mode::Normal:   return COL_GREEN;
        case Mode::Recovery: return COL_ORANGE;
        case Mode::DFU:      return COL_RED;
        case Mode::PwnDFU:   return COL_PURPLE;
        default:             return COL_SUBTEXT;
    }
}

// ------------------------------------------------------------------- app state
struct App {
    HWND hwnd = nullptr;
    HFONT font = nullptr, font_title = nullptr, font_mono = nullptr, font_badge = nullptr, font_small = nullptr;
    HBRUSH br_bg = nullptr, br_panel = nullptr, br_header = nullptr, br_term = nullptr;

    std::atomic<int> page{PAGE_HOME};  // the poll thread reads it
    std::vector<HWND> page_ctrls[PAGE_COUNT];
    std::vector<HWND> log_ctrls;  // shown with the details
    bool details = false, cancelled = false;

    // controls
    HWND seg[PAGE_COUNT] = {}, lang = nullptr, status = nullptr, details_btn = nullptr;
    HWND home_title = nullptr, home_hint = nullptr, home_ask = nullptr, home_setup_head = nullptr,
         home_status = nullptr, home_setup = nullptr, home_go[HOME_ACTION_COUNT] = {};
    bool setup_ok = false, setup_running = false;
    HWND wf_list = nullptr, step_list = nullptr, wf_summary = nullptr,
         step_detail = nullptr, param_edit = nullptr, browse = nullptr,
         run = nullptr, cancel = nullptr;
    HWND cm8_hint = nullptr, cm8_term = nullptr, cm8_pwn = nullptr, cm8_setup = nullptr,
         cm8_rootful = nullptr, cm8_rootless = nullptr, pongo_prompt = nullptr,
         pongo_cmd = nullptr, pongo_send = nullptr, boot_pick = nullptr,
         boot_edit = nullptr, boot_run = nullptr;
    HWND jit_title = nullptr, jit_hint = nullptr, jit_app = nullptr, jit_toggle = nullptr, jit_term = nullptr,
         stik = nullptr, stik_hint = nullptr;
    HWND alt_notes = nullptr, alt_prereq = nullptr, alt_open = nullptr, alt_status = nullptr;
    HWND palen_notes = nullptr, palen_open = nullptr;
    HWND tools_term = nullptr, tools_rescan = nullptr, tools_count = nullptr;
    HWND log_filter = nullptr, chk_out = nullptr, chk_err = nullptr, chk_sys = nullptr,
         log_copy = nullptr, log_save = nullptr, log_clear = nullptr, log_edit = nullptr;

    ToolRegistry tools;
    ProcessRunner runner;
    DeviceState device;

    std::vector<LogLine> logbuf;

    JitSession jit;
    JitState jit_state = JitState::Off;
    JitInfo jit_info;
    std::string jit_message;  // translation key, replaces the computed hint
    bool stik_download = false;  // the running tool fetches StikDebug
    bool checkm8_setup = false;  // the running setup builds gaster in WSL
    bool palera1n_run = false;   // the running elevated job is a palera1n jailbreak, not setup
    bool alt_ready = false;   // false: the button on that page starts the setup

    std::thread poll;
    std::atomic<bool> poll_stop{false};

    App() : tools(bundled_tools_dir()) {}
    static std::string bundled_tools_dir();
};

std::string App::bundled_tools_dir() {
    char buf[MAX_PATH];
    DWORD n = GetModuleFileNameA(nullptr, buf, MAX_PATH);
    std::string p(buf, n);
    auto slash = p.find_last_of("\\/");
    std::string dir = slash == std::string::npos ? "" : p.substr(0, slash);
    return dir.empty() ? "tools" : dir + "\\tools";
}

App* g = nullptr;

// ------------------------------------------------------------------- helpers
// GDI text and the clipboard ignore the process code page, so they need UTF-16.
std::wstring wide(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}
void draw_text(HDC dc, const std::string& s, RECT r, UINT format) {
    std::wstring w = wide(s);
    DrawTextW(dc, w.c_str(), (int)w.size(), &r, format | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
}

HWND make(const char* cls, const char* text, DWORD style, int id) {
    // Every control that takes input can be reached with the Tab key.
    if (lstrcmpiA(cls, "STATIC")) style |= WS_TABSTOP;
    HWND h = CreateWindowExA(0, cls, text, WS_CHILD | style, 0, 0, 10, 10,
                             g->hwnd, (HMENU)(INT_PTR)id, GetModuleHandleA(nullptr), nullptr);
    SendMessageA(h, WM_SETFONT, (WPARAM)g->font, TRUE);
    // Dark scroll bars; unthemed check boxes, because themed ones ignore the text colour.
    if ((style & BS_TYPEMASK) == BS_AUTOCHECKBOX && !lstrcmpiA(cls, "BUTTON")) SetWindowTheme(h, L"", L"");
    else SetWindowTheme(h, L"DarkMode_Explorer", nullptr);
    return h;
}

HWND make_label(int id) {
    return make("STATIC", "", SS_LEFT | SS_NOPREFIX, id);
}
HWND make_edit_ro(int id) {
    HWND h = make("EDIT", "", WS_BORDER | ES_MULTILINE | ES_READONLY | WS_VSCROLL | ES_AUTOVSCROLL, id);
    SendMessageA(h, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(8, 8));
    return h;
}
HWND make_listbox(int id) {
    return make("LISTBOX", "", WS_BORDER | LBS_NOTIFY | WS_VSCROLL | LBS_HASSTRINGS, id);
}
HWND make_button(int id) {
    return make("BUTTON", "", BS_OWNERDRAW, id);
}

// A console-like list: "<mark> name<tab>value", coloured by its mark.
HWND make_term(int id) {
    HWND h = make("LISTBOX", "", WS_BORDER | WS_VSCROLL | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT | LBS_NOSEL, id);
    SendMessageA(h, WM_SETFONT, (WPARAM)g->font_mono, TRUE);
    SendMessageA(h, LB_SETITEMHEIGHT, 0, TERM_ROW);
    return h;
}
void set_term(HWND h, const std::vector<std::string>& rows) {
    static std::map<HWND, std::vector<std::string>> shown;
    if (shown[h] == rows) return;  // no flicker while the device is polled
    shown[h] = rows;
    SendMessageA(h, LB_RESETCONTENT, 0, 0);
    for (const auto& row : rows) SendMessageA(h, LB_ADDSTRING, 0, (LPARAM)row.c_str());
}
std::string check_row(bool ok, const std::string& name, const std::string& value) {
    return (ok ? "✓ " : "✗ ") + name + "\t" + value;
}

void set_text(HWND h, const std::string& s) { SetWindowTextA(h, s.c_str()); }
std::string get_text(HWND h) {
    int n = GetWindowTextLengthA(h);
    std::string s(n, '\0');
    s.resize(GetWindowTextA(h, s.data(), n + 1));  // the length above is only an upper limit
    return s;
}
void set_text_if_changed(HWND h, const std::string& s) {
    if (get_text(h) != s) set_text(h, s);
}
void set_cue(HWND h, const std::string& s) {
    SendMessageW(h, EM_SETCUEBANNER, TRUE, (LPARAM)wide(s).c_str());
}
bool checked(HWND h) { return SendMessageA(h, BM_GETCHECK, 0, 0) == BST_CHECKED; }

// -------------------------------------------------------------- owner-draw
void draw_term_row(DRAWITEMSTRUCT* dis) {
    FillRect(dis->hDC, &dis->rcItem, g->br_term);
    if (dis->itemID == (UINT)-1) return;
    std::string row(SendMessageA(dis->hwndItem, LB_GETTEXTLEN, dis->itemID, 0) + 1, '\0');
    row.resize(SendMessageA(dis->hwndItem, LB_GETTEXT, dis->itemID, (LPARAM)row.data()));
    const size_t space = row.find(' '), tab = row.find('\t');
    if (space == std::string::npos) return;
    const std::string mark = row.substr(0, space);
    const COLORREF col = mark == "✓" ? COL_GREEN : mark == "✗" ? COL_RED : mark == "$" ? COL_ACCENT : COL_SUBTEXT;
    SetBkMode(dis->hDC, TRANSPARENT);
    HGDIOBJ of = SelectObject(dis->hDC, g->font_mono);
    RECT r = dis->rcItem;
    const int right = r.right - 8, split = r.left + 270;
    auto part = [&](const std::string& t, int x0, int x1, COLORREF c) {
        SetTextColor(dis->hDC, c);
        draw_text(dis->hDC, t, {x0, r.top, x1, r.bottom}, DT_LEFT | DT_VCENTER);
    };
    part(mark, r.left + 10, r.left + 30, col);
    part(row.substr(space + 1, tab == std::string::npos ? tab : tab - space - 1), r.left + 32,
         tab == std::string::npos ? right : split - 8, COL_TEXT);
    if (tab != std::string::npos) part(row.substr(tab + 1), split, right, mark == "✗" ? COL_ORANGE : COL_SUBTEXT);
    SelectObject(dis->hDC, of);
}

void draw_button(DRAWITEMSTRUCT* dis) {
    const int id = (int)dis->CtlID;
    HDC dc = dis->hDC;
    RECT r = dis->rcItem;
    const bool pressed = (dis->itemState & ODS_SELECTED);
    const bool disabled = (dis->itemState & ODS_DISABLED);

    bool primary = id == IDC_RUN || id == IDC_ALT_OPEN || id == IDC_CM8_PWN || id == IDC_JIT_TOGGLE || id == IDC_PALEN_OPEN || (id == IDC_HOME_SETUP && !g->setup_ok);
    bool segment = (id >= IDC_SEG0 && id <= IDC_SEG6);
    bool seg_active = segment && (id - IDC_SEG0 == g->page);

    COLORREF fill = COL_PANEL, txt = COL_TEXT;
    if (primary) { fill = COL_ACCENT; txt = RGB(255, 255, 255); }
    if (seg_active) { fill = COL_ACCENT; txt = RGB(255, 255, 255); }
    if (id == IDC_JIT_TOGGLE && g->jit_state != JitState::Off) fill = RGB(190, 45, 38);
    if (pressed) fill = RGB(GetRValue(fill) * 8 / 10, GetGValue(fill) * 8 / 10, GetBValue(fill) * 8 / 10);
    if (disabled) { fill = RGB(40, 42, 48); txt = COL_SUBTEXT; }

    HBRUSH b = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, (dis->itemState & ODS_FOCUS) ? COL_TEXT : (primary || seg_active) ? fill : COL_BORDER);
    HGDIOBJ ob = SelectObject(dc, b), op = SelectObject(dc, pen);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, 12, 12);
    SelectObject(dc, ob); SelectObject(dc, op);
    DeleteObject(b); DeleteObject(pen);

    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, txt);
    HGDIOBJ of = SelectObject(dc, g->font);
    InflateRect(&r, -8, 0);
    const int action = id - IDC_HOME_GO0;
    if (action >= 0 && action < HOME_ACTION_COUNT) {
        RECT top = {r.left, r.top + 10, r.right, r.top + 32}, bottom = {r.left, r.top + 33, r.right, r.bottom - 6};
        draw_text(dc, get_text(dis->hwndItem), top, DT_CENTER | DT_VCENTER);
        SelectObject(dc, g->font_small);
        SetTextColor(dc, COL_SUBTEXT);
        draw_text(dc, T(HOME_ACTIONS[action].hint), bottom, DT_CENTER | DT_VCENTER);
    } else {
        draw_text(dc, get_text(dis->hwndItem), r, DT_CENTER | DT_VCENTER);
    }
    SelectObject(dc, of);
}

// -------------------------------------------------------------------- log
bool line_passes(const LogLine& l) {
    if (l.stream == Stream::Stdout && !checked(g->chk_out)) return false;
    if (l.stream == Stream::Stderr && !checked(g->chk_err)) return false;
    if (l.stream == Stream::System && !checked(g->chk_sys)) return false;
    std::string f = get_text(g->log_filter);
    if (!f.empty() && l.text.find(f) == std::string::npos) return false;
    return true;
}

void log_rebuild() {
    std::string all;
    for (const auto& l : g->logbuf)
        if (line_passes(l)) { all += l.text; all += "\r\n"; }
    set_text(g->log_edit, all);
    SendMessageA(g->log_edit, EM_LINESCROLL, 0, 0x7fff);
}

void log_append(const LogLine& l) {
    g->logbuf.push_back(l);
    if (!line_passes(l)) return;
    int len = GetWindowTextLengthA(g->log_edit);
    SendMessageA(g->log_edit, EM_SETSEL, len, len);
    std::string chunk = l.text + "\r\n";
    SendMessageA(g->log_edit, EM_REPLACESEL, FALSE, (LPARAM)chunk.c_str());
    SendMessageA(g->log_edit, EM_LINESCROLL, 0, 0x7fff);
}

// ------------------------------------------------------------- device poll
DeviceState poll_once(const ToolRegistry& tools) {
    DeviceState d;
    auto pids = enumerate_apple_pids();
    d.pids.assign(pids.begin(), pids.end());
    d.mode = classify_usb_pids(pids);

    if ((d.mode == Mode::Recovery || d.mode == Mode::DFU) && tools.present("irecovery")) {
        std::string out = run_capture({tools.resolve("irecovery"), "-q"}, 4000);
        if (!out.empty()) {
            auto m = parse_irecovery_mode(out);
            d.cpid = m.count("CPID") ? m["CPID"] : "";
            d.ecid = m.count("ECID") ? m["ECID"] : "";
            if (m.count("PWND")) { d.pwned = true; if (d.mode == Mode::DFU) d.mode = Mode::PwnDFU; }
        }
    } else if (d.mode == Mode::Normal && tools.present("ideviceinfo")) {
        std::string out = run_capture({tools.resolve("ideviceinfo"), "-s"}, 4000);
        for (size_t p = 0; p < out.size();) {
            size_t e = out.find('\n', p);
            std::string line = out.substr(p, e == std::string::npos ? std::string::npos : e - p);
            auto c = line.find(':');
            if (c != std::string::npos) {
                std::string k = line.substr(0, c), v = line.substr(c + 1);
                while (!v.empty() && (v.front() == ' ')) v.erase(v.begin());
                while (!v.empty() && (v.back() == '\r' || v.back() == ' ')) v.pop_back();
                if (k == "UniqueDeviceID") d.udid = v;
                else if (k == "ProductType") d.model = v;
                else if (k == "ProductVersion") d.ios_version = v;
                else if (k == "SerialNumber") d.serial = v;
            }
            if (e == std::string::npos) break;
            p = e + 1;
        }
        // Needed for SHSH blobs; asked once per device. Only the poll thread gets here.
        static std::string ecid, ecid_udid;
        if (!d.udid.empty() && d.udid != ecid_udid) {
            ecid = run_capture({tools.resolve("ideviceinfo"), "-k", "UniqueChipID"}, 4000);
            while (!ecid.empty() && isspace((unsigned char)ecid.back())) ecid.pop_back();
            if (ecid.empty() || ecid.find_first_not_of("0123456789") != std::string::npos) ecid.clear();
            else ecid_udid = d.udid;
        }
        if (d.udid == ecid_udid) d.ecid = ecid;
    }
    return d;
}

// What the JIT page shows; only asked while that page is open.
JitInfo poll_jit(const ToolRegistry& tools) {
    JitInfo info;
    const std::string devmode = tools.resolve("idevicedevmodectl"), jit = tools.resolve("idevice-tools");
    if (!devmode.empty()) info.dev_mode = parse_dev_mode(run_capture({devmode, "list"}, 8000, &g->poll_stop));
    if (!jit.empty()) info.apps = parse_app_list(run_capture({jit, "instproxy", "lookup"}, 15000, &g->poll_stop));
    info.loaded = !info.apps.empty();
    return info;
}

void poll_loop() {
    while (!g->poll_stop.load()) {
        DeviceState d = poll_once(g->tools);
        if (g->hwnd) PostMessageA(g->hwnd, WM_APP_DEVICE, 0, (LPARAM)new DeviceState(d));
        if (g->hwnd && g->page == PAGE_JIT)
            PostMessageA(g->hwnd, WM_APP_JIT_INFO, 0, (LPARAM)new JitInfo(d.udid.empty() ? JitInfo{} : poll_jit(g->tools)));
        for (int i = 0; i < 20 && !g->poll_stop.load(); ++i) Sleep(100);
    }
}

// ----------------------------------------------------------- confirm modal
struct ConfirmState { bool done = false; bool ok = false; HWND edit = nullptr; HWND status = nullptr; };

LRESULT CALLBACK ConfirmProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto* st = (ConfirmState*)GetWindowLongPtrA(h, GWLP_USERDATA);
    switch (m) {
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLOREDIT: {
            HDC dc = (HDC)w;
            SetBkColor(dc, COL_PANEL);
            SetTextColor(dc, COL_TEXT);
            return (LRESULT)g->br_panel;
        }
        case WM_ERASEBKGND: {
            RECT r; GetClientRect(h, &r);
            FillRect((HDC)w, &r, g->br_panel);
            return 1;
        }
        case WM_COMMAND: {
            int id = LOWORD(w);
            if (id == IDOK) {
                char buf[128]; GetWindowTextA(st->edit, buf, sizeof(buf));
                if (std::string(buf) == CONFIRM_PHRASE) { st->ok = true; st->done = true; }
                else { MessageBeep(MB_ICONWARNING); set_text(st->status, T("The text does not match.")); }
            } else if (id == IDCANCEL) { st->ok = false; st->done = true; }
            return 0;
        }
        case WM_CLOSE: st->done = true; return 0;
    }
    return DefWindowProcA(h, m, w, l);
}

bool confirm_destructive(HWND owner, const std::string& action) {
    static bool reg = false;
    if (!reg) {
        WNDCLASSA wc{};
        wc.lpfnWndProc = ConfirmProc;
        wc.hInstance = GetModuleHandleA(nullptr);
        wc.lpszClassName = "likConfirm";
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        RegisterClassA(&wc);
        reg = true;
    }
    RECT o; GetWindowRect(owner, &o);
    int w = 520, hgt = 330;
    int x = o.left + ((o.right - o.left) - w) / 2;
    int y = o.top + ((o.bottom - o.top) - hgt) / 2;

    ConfirmState st;
    HWND dlg = CreateWindowExA(WS_EX_DLGMODALFRAME, "likConfirm", T("Erase data?").c_str(),
                               WS_POPUP | WS_CAPTION | WS_SYSMENU, x, y, w, hgt,
                               owner, nullptr, GetModuleHandleA(nullptr), nullptr);
    SetWindowLongPtrA(dlg, GWLP_USERDATA, (LONG_PTR)&st);

    std::string warn = T("{0}\n\nAll data on the device is erased. This cannot be undone.\n\nTo continue, type exactly:  {1}",
                         {action, CONFIRM_PHRASE});
    HWND lbl = CreateWindowExA(0, "STATIC", warn.c_str(), WS_CHILD | WS_VISIBLE | SS_LEFT,
                               18, 16, w - 50, 160, dlg, nullptr, GetModuleHandleA(nullptr), nullptr);
    st.edit = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                              18, 184, w - 50, 26, dlg, nullptr, GetModuleHandleA(nullptr), nullptr);
    st.status = CreateWindowExA(0, "STATIC", "", WS_CHILD | WS_VISIBLE | SS_LEFT,
                                18, 216, w - 50, 20, dlg, nullptr, GetModuleHandleA(nullptr), nullptr);
    HWND ok = CreateWindowExA(0, "BUTTON", T("Continue").c_str(), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                              w - 290, 246, 124, 30, dlg, (HMENU)IDOK, GetModuleHandleA(nullptr), nullptr);
    HWND cancel = CreateWindowExA(0, "BUTTON", T("Cancel").c_str(), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                  w - 156, 246, 124, 30, dlg, (HMENU)IDCANCEL, GetModuleHandleA(nullptr), nullptr);
    for (HWND c : {lbl, st.edit, st.status, ok, cancel})
        SendMessageA(c, WM_SETFONT, (WPARAM)g->font, TRUE);

    EnableWindow(owner, FALSE);
    ShowWindow(dlg, SW_SHOW);
    SetFocus(st.edit);
    MSG msg;
    while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.hwnd == dlg || IsChild(dlg, msg.hwnd)) {
            if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN) { SendMessageA(dlg, WM_COMMAND, IDOK, 0); continue; }
            if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) { SendMessageA(dlg, WM_COMMAND, IDCANCEL, 0); continue; }
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    EnableWindow(owner, TRUE);
    DestroyWindow(dlg);
    SetForegroundWindow(owner);
    return st.ok;
}

// ----------------------------------------------------------------- content
void layout();
void show_page(int p);
void show_details(bool on);

// One plain sentence about what is happening; the log has the technical side.
void set_status(const std::string& s) { set_text(g->status, s); }

void show_details(bool on) {
    g->details = on;
    set_text(g->details_btn, T(on ? "Hide details" : "Show details"));
    show_page(g->page);
    layout();
}

void start_tool(const std::vector<std::string>& cmd, const std::string& title) {
    g->cancelled = false;
    set_status(T("Please wait, this is running: {0}", {title}));
    EnableWindow(g->run, FALSE);
    EnableWindow(g->cancel, TRUE);
    g->runner.start(cmd,
        [](const LogLine& l) {
            if (g->hwnd) PostMessageA(g->hwnd, WM_APP_LOG, (WPARAM)l.stream, (LPARAM)new std::string(l.text));
        },
        [](int rc) { if (g->hwnd) PostMessageA(g->hwnd, WM_APP_DONE, (WPARAM)rc, 0); });
}

const Workflow* selected_workflow() {
    int i = (int)SendMessageA(g->wf_list, LB_GETCURSEL, 0, 0);
    if (i < 0 || i >= (int)workflows().size()) return nullptr;
    return &workflows()[i];
}
const Step* selected_step(const Workflow* wf) {
    if (!wf) return nullptr;
    int i = (int)SendMessageA(g->step_list, LB_GETCURSEL, 0, 0);
    if (i < 0 || i >= (int)wf->steps.size()) return nullptr;
    return &wf->steps[i];
}

std::map<std::string, std::string> device_params() {
    std::map<std::string, std::string> p;
    if (!g->device.udid.empty()) p["UDID"] = g->device.udid;
    if (!g->device.ecid.empty()) p["ECID"] = g->device.ecid;
    if (!g->device.model.empty()) p["PRODUCT"] = g->device.model;
    std::string ipsw = get_text(g->param_edit);
    if (!ipsw.empty()) p["IPSW"] = ipsw;
    return p;
}

void refresh_step_detail() {
    const Step* s = selected_step(selected_workflow());
    bool needs_file = false;
    if (s) for (const auto& a : s->args) needs_file = needs_file || a == "%IPSW%";
    for (HWND h : {g->browse, g->param_edit}) ShowWindow(h, needs_file && g->page == 0 ? SW_SHOW : SW_HIDE);
    if (!s) { set_text(g->step_detail, ""); EnableWindow(g->run, FALSE); return; }

    std::string info = T(s->description);
    bool ok = false;
    if (!s->manual) {
        auto br = build_command(*s, g->tools, device_params());
        ok = br.ok;
        info += "\r\n\r\n" + (ok ? T("Command:") + "\r\n" + build_command_line(br.cmd)
                                : T("Not possible yet: {0}", {br.reason}));
    }
    EnableWindow(g->run, ok && !g->runner.running());
    set_text_if_changed(g->step_detail, info);
}

// Fills the step list of the chosen workflow and preselects one step.
void refresh_workflow(int step) {
    const Workflow* wf = selected_workflow();
    SendMessageA(g->step_list, LB_RESETCONTENT, 0, 0);
    set_text(g->wf_summary, wf ? T(wf->summary) : T("Choose on the left what you want to do."));
    if (wf) {
        for (const auto& s : wf->steps) {
            std::string label = T(s.title);
            if (s.destructive) label += "  (" + T("erases data") + ")";
            SendMessageA(g->step_list, LB_ADDSTRING, 0, (LPARAM)label.c_str());
        }
        SendMessageA(g->step_list, LB_SETCURSEL, step, 0);
    }
    refresh_step_detail();
}

void do_run() {
    const Step* s = selected_step(selected_workflow());
    if (!s || g->runner.running()) return;
    if (s->destructive && !confirm_destructive(g->hwnd, T(s->title))) { set_status(T("Cancelled.")); return; }
    // Built after the question: the device may have changed while it was open.
    auto br = build_command(*s, g->tools, device_params());
    if (!br.ok) { set_status(T("Not possible yet: {0}", {br.reason})); return; }
    start_tool(br.cmd, T(s->title));
}

void refresh_tools() {
    std::vector<std::string> rows = {"$ cd \"" + App::bundled_tools_dir() + "\""}, missing;
    size_t found = 0;
    for (const auto& ts : known_tools()) {
        const bool ok = g->tools.present(ts.key);
        found += ok;
        (ok ? rows : missing).push_back(check_row(ok, ts.exe, T(ts.description)));
    }
    rows.insert(rows.end(), missing.begin(), missing.end());
    set_term(g->tools_term, rows);
    set_text(g->tools_count, T("{0} of {1} tools found", {std::to_string(found), std::to_string(known_tools().size())}));
}

void browse_ipsw() {
    char file[MAX_PATH] = "";
    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g->hwnd;
    ofn.lpstrFilter = "IPSW\0*.ipsw\0*.*\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (GetOpenFileNameA(&ofn)) { set_text(g->param_edit, file); refresh_step_detail(); }
}

void save_log() {
    char file[MAX_PATH] = "legacy-ios-log.txt";
    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g->hwnd;
    ofn.lpstrFilter = "TXT\0*.txt\0*.*\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = "txt";
    ofn.Flags = OFN_OVERWRITEPROMPT;
    if (GetSaveFileNameA(&ofn)) {
        HANDLE hf = CreateFileA(file, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
        if (hf != INVALID_HANDLE_VALUE) {
            for (const auto& l : g->logbuf) {
                if (!line_passes(l)) continue;
                std::string line = l.text + "\r\n";
                DWORD wr; WriteFile(hf, line.data(), (DWORD)line.size(), &wr, nullptr);
            }
            CloseHandle(hf);
            set_status(T("Done.") + "  " + file);
        }
    }
}

void copy_log() {
    std::string all;
    for (const auto& l : g->logbuf) if (line_passes(l)) { all += l.text; all += "\r\n"; }
    if (!OpenClipboard(g->hwnd)) return;
    EmptyClipboard();
    std::wstring w = wide(all);
    const size_t bytes = (w.size() + 1) * sizeof(wchar_t);
    HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (hg) { memcpy(GlobalLock(hg), w.c_str(), bytes); GlobalUnlock(hg); SetClipboardData(CF_UNICODETEXT, hg); }
    CloseClipboard();
}

// ------------------------------------------------- checkm8 / pongoOS / sandcastle
void run_pongo_step(const std::string& key) {
    if (g->runner.running()) return;
    const Step* s = find_step(pongo_steps(), key);
    if (!s) return;
    std::map<std::string, std::string> p = device_params();
    p["PONGOCMD"] = get_text(g->pongo_cmd);
    p["BOOTIMG"]  = get_text(g->boot_edit);
    auto br = build_command(*s, g->tools, p);
    if (!br.ok) { set_status(T("Not possible yet: {0}", {br.reason})); return; }
    show_details(true);  // the answer is the point here
    start_tool(br.cmd, T(s->title));
}

// The way from a connected device to pongoOS, and the one next step.
void refresh_checkm8() {
    const DeviceState& d = g->device;
    const bool capable = checkm8_capable(d.model), pwned = d.mode == Mode::PwnDFU, dfu = pwned || d.mode == Mode::DFU;
    const bool gaster = g->tools.present("gaster"), tool = gaster || g->tools.present("ipwndfu"),
               pongo = g->tools.present("pongoterm");
    set_term(g->cm8_term, {
        dfu ? "✓ " + T("Device") + "\t" + (d.cpid.empty() ? "DFU" : "CPID " + d.cpid)
            : check_row(capable, T("Device"), d.model.empty() ? summarize_device(d).title : d.model),
        check_row(dfu, "DFU", T(dfu ? "on" : "off")),
        check_row(pwned, "checkm8", T(pwned ? "on" : "off")),
        check_row(tool, gaster || !tool ? "gaster" : "ipwndfu", T(tool ? "installed" : "missing")),
        check_row(pongo, "pongoterm", T(pongo ? "installed" : "missing")),
    });
    std::string hint;
    if (pwned) hint = T("checkm8 worked. Do not unplug the device.");
    else if (!dfu && d.model.empty()) hint = summarize_device(d).hint;
    else if (!dfu && !capable) hint = T("checkm8 does not work on this model, it needs an A7 to A11 chip.");
    else if (!tool) hint = T("checkm8 needs a Linux helper. Press \"Set up checkm8\" to install it.");
    else if (dfu) hint = T("Ready. Press \"Run checkm8\".");
    else hint = T("Hold the buttons for your model until the screen stays black. The top of this window then shows DFU.");
    set_text_if_changed(g->cm8_hint, hint);
    EnableWindow(g->cm8_pwn, dfu && !pwned && tool && !g->runner.running());
    EnableWindow(g->cm8_setup, !g->setup_running && !g->runner.running());
    EnableWindow(g->cm8_rootful, !g->setup_running && !g->runner.running());
    EnableWindow(g->cm8_rootless, !g->setup_running && !g->runner.running());
}

// ------------------------------------------------------------------------ JIT
std::string ddi_dir() { return App::bundled_tools_dir() + "\\ddi"; }

void refresh_jit() {
    const DeviceState& d = g->device;
    const bool device = !d.udid.empty(), version = jit_supported(d.ios_version), off = g->jit_state == JitState::Off;
    const bool tool = g->tools.present("idevice-tools") &&
                      GetFileAttributesA((ddi_dir() + "\\BuildManifest.plist").c_str()) != INVALID_FILE_ATTRIBUTES;
    const bool dev = g->jit_info.dev_mode == DevMode::On, dev_off = g->jit_info.dev_mode == DevMode::Off;
    const bool app = SendMessageA(g->jit_app, CB_GETCURSEL, 0, 0) >= 0;
    const bool loaded = g->jit_info.loaded, stik = has_app(g->jit_info.apps, STIKDEBUG_ID),
               clash = has_app(g->jit_info.apps, CLASH_MI_ID);
    set_term(g->jit_term, {
        check_row(device, T("Device"), device ? d.model : summarize_device(d).title),
        check_row(version, "iOS 17.4+", d.ios_version),
        check_row(tool, "idevice-tools", T(tool ? "installed" : "missing")),
        check_row(dev, T("Developer Mode"), dev ? T("on") : dev_off ? T("off") : "?"),
        check_row(stik, "StikDebug", !loaded ? "?" : T(stik ? "installed" : "missing")),
        check_row(clash, "Clash Mi", !loaded ? "?" : T(clash ? "installed" : "missing")),
    });
    set_text_if_changed(g->stik, T(stik ? "StikDebug: next steps" : "Set up StikDebug"));
    EnableWindow(g->stik, device && version && loaded && !g->runner.running());
    set_text_if_changed(g->jit_title, T(off ? "JIT is off" : g->jit_state == JitState::On ? "JIT is on" : "Please wait..."));
    std::string hint;
    if (!g->jit_message.empty()) hint = T(g->jit_message);
    else if (!device) hint = summarize_device(d).hint;
    else if (!version) hint = T("JIT needs iOS 17.4 or later.");
    else if (dev_off) hint = T("Developer Mode is off. Press the button, then its switch appears on the device.");
    else if (!tool) hint = T("{0} is not installed. Use \"Set up everything\" on the start page.", {"idevice-tools"});
    else if (!app) hint = T("No app found. Install one first, on the page \"Install apps\".");
    else hint = T("Ready. Choose your app and press the button.");
    set_text_if_changed(g->jit_hint, hint);
    set_text_if_changed(g->jit_toggle, T(off ? "Enable JIT" : "Disable JIT"));
    // With Developer Mode off the button still helps: it makes the switch appear.
    EnableWindow(g->jit_toggle, !off || (device && version && (dev_off || (tool && app))));
    EnableWindow(g->jit_app, off);
}

void show_jit_info(const JitInfo& info) {
    if (info.apps != g->jit_info.apps) {
        const std::string before = get_text(g->jit_app);
        SendMessageA(g->jit_app, CB_RESETCONTENT, 0, 0);
        int pick = info.apps.empty() ? -1 : 0;
        if (info.apps.size() > 1 && has_app({info.apps[0]}, STIKDEBUG_ID)) pick = 1;  // nobody wants JIT for that one
        for (size_t i = 0; i < info.apps.size(); ++i) {
            SendMessageA(g->jit_app, CB_ADDSTRING, 0, (LPARAM)info.apps[i].c_str());
            if (info.apps[i] == before) pick = (int)i;
        }
        SendMessageA(g->jit_app, CB_SETCURSEL, pick, 0);
    }
    g->jit_info = info;
    refresh_jit();
}

void toggle_jit() {
    if (g->jit_state != JitState::Off) { g->jit.disable(); return; }
    set_status("");
    HWND hwnd = g->hwnd;
    g->jit.enable(g->tools, ddi_dir(), get_text(g->jit_app), g->device,
        [hwnd](const LogLine& l) { PostMessageA(hwnd, WM_APP_LOG, (WPARAM)l.stream, (LPARAM)new std::string(l.text)); },
        [hwnd](JitState state, const std::string& message) {
            PostMessageA(hwnd, WM_APP_JIT, (WPARAM)state, (LPARAM)new std::string(message));
        });
    show_details(true);
}

void browse_into(HWND edit, const char* filter) {
    char file[MAX_PATH] = "";
    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g->hwnd;
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (GetOpenFileNameA(&ofn)) set_text(edit, file);
}

// ------------------------------------------------------- AltStore sideloading
void check_alt_prereqs() {
    std::vector<std::string> rows;
    bool programs = true, all = true;  // the setup can install programs, but not pair a device
    for (const auto& r : check_altstore_prereqs(g->tools)) {
        rows.push_back(check_row(r.ok, T(r.name), r.name == "Paired device" ? "" : T(r.ok ? "installed" : "missing")));
        all = all && r.ok;
        programs = programs && (r.ok || r.name == "Paired device");
    }
    set_term(g->alt_prereq, rows);
    set_text(g->alt_status, T(all ? "Everything is ready."
        : programs ? "Connect your iPhone or iPad with a USB cable, unlock it and tap \"Trust\"."
                   : "Something is missing. Press \"Set up everything\"."));
    g->alt_ready = programs;
    set_text(g->alt_open, T(programs ? "Open AltServer" : g->setup_running ? "Setup is running..." : "Set up everything"));
    EnableWindow(g->alt_open, programs || !g->setup_running);
}

// AltServer for Windows is a tray app that ignores command-line arguments, so the
// user picks the .ipa and signs in there; no Apple ID data passes through here.
void open_altserver() {
    std::string exe = g->tools.resolve("altserver");
    if (exe.empty()) { set_status(T("{0} is not installed. Use \"Set up everything\" on the start page.", {"AltServer"})); return; }
    // AltServer does not stop a second copy of itself.
    const bool open = process_running("AltServer.exe") ||
        (INT_PTR)ShellExecuteA(g->hwnd, "open", exe.c_str(), nullptr, nullptr, SW_SHOWNORMAL) > 32;
    set_status(T(open ? "AltServer is open. Hold Shift and click its icon next to the clock."
                       : "AltServer could not be opened."));
}

// -------------------------------------------------------------- start page
void refresh_home() {
    DeviceSummary s = summarize_device(g->device);
    set_text_if_changed(g->home_title, s.title);
    set_text_if_changed(g->home_hint, s.hint);

    std::string t;
    bool ok = true;
    for (const auto& r : check_setup(g->tools)) {
        t += (r.ok ? "✓  " : "✗  ") + T(r.name) + ": " + T(r.ok ? "installed" : "missing") + "\r\n";
        ok = ok && r.ok;
    }
    set_text_if_changed(g->home_status, t);
    g->setup_ok = ok;
    set_text_if_changed(g->home_setup, T(g->setup_running ? "Setup is running..."
                                         : ok             ? "Run setup again"
                                                          : "Set up everything"));
    EnableWindow(g->home_setup, !g->setup_running);
}

// PowerShell with the installer's script as arguments; empty if the script is missing.
std::vector<std::string> setup_command() {
    std::string tools_dir = App::bundled_tools_dir();
    std::string script = tools_dir.substr(0, tools_dir.size() - 5) + "install-deps.ps1";
    if (GetFileAttributesA(script.c_str()) == INVALID_FILE_ATTRIBUTES) {
        MessageBoxA(g->hwnd, T("A part of the kit is missing. Please install it again with the installer.").c_str(),
                    T("Setup").c_str(), MB_ICONWARNING);
        return {};
    }
    char sys[MAX_PATH];
    GetSystemDirectoryA(sys, MAX_PATH);
    return {std::string(sys) + "\\WindowsPowerShell\\v1.0\\powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass",
            "-File", script, "-ToolsDir", tools_dir};
}

// Gets StikDebug onto the device. AltServer signs it, because only the user may enter
// the Apple ID; pairing and the VPN can only be done on the device.
void set_up_stikdebug() {
    if (has_app(g->jit_info.apps, STIKDEBUG_ID)) {
        MessageBoxA(g->hwnd, T(HELP_STIK_USE).c_str(), "StikDebug", MB_ICONINFORMATION);
        return;
    }
    if (g->runner.running()) return;
    std::vector<std::string> cmd = setup_command();
    if (cmd.empty()) return;
    cmd.insert(cmd.end(), {"-StikDebug", "-NoPause"});
    g->stik_download = true;
    start_tool(cmd, "StikDebug");
    refresh_jit();
}

// Runs the installer's script elevated with extra switches; it shows its own window.
bool run_setup_elevated(std::vector<std::string> extra) {
    std::vector<std::string> cmd = setup_command();
    if (cmd.empty()) return false;
    const std::string exe = cmd[0];
    cmd.erase(cmd.begin());
    cmd.insert(cmd.end(), extra.begin(), extra.end());
    const std::string args = build_command_line(cmd);
    SHELLEXECUTEINFOA sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.hwnd = g->hwnd;
    sei.lpVerb = "runas";
    sei.lpFile = exe.c_str();
    sei.lpParameters = args.c_str();
    sei.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExA(&sei) || !sei.hProcess) {
        MessageBoxA(g->hwnd, T("Setup was not started.").c_str(), T("Setup").c_str(), MB_ICONINFORMATION);
        return false;
    }
    g->setup_running = true;
    std::thread([hwnd = g->hwnd, process = sei.hProcess] {
        WaitForSingleObject(process, INFINITE);
        DWORD rc = 1;
        GetExitCodeProcess(process, &rc);
        CloseHandle(process);
        PostMessageA(hwnd, WM_APP_SETUP, rc, 0);
    }).detach();
    return true;
}

// Installs everything plus the USB bridge for checkm8; needs admin.
void run_setup() {
    if (run_setup_elevated({"-UsbBridge"})) { refresh_home(); check_alt_prereqs(); }
}

// Builds the checkm8 helper (gaster) into its own WSL distribution; needs admin.
void set_up_checkm8() {
    if (g->setup_running || g->runner.running()) return;
    g->checkm8_setup = true;
    if (run_setup_elevated({"-Checkm8"})) refresh_checkm8();
    else g->checkm8_setup = false;
}

// Runs palera1n (over checkm8, in WSL) in a visible elevated console; needs admin.
// Warns first because a jailbreak modifies the device.
void launch_palera1n(bool rootful) {
    if (g->setup_running || g->runner.running()) return;
    if (MessageBoxA(g->hwnd, T(HELP_PALERA1N).c_str(),
                    T(rootful ? "Rootful jailbreak (palera1n)" : "Rootless jailbreak (palera1n)").c_str(),
                    MB_OKCANCEL | MB_ICONWARNING) != IDOK) return;
    std::vector<std::string> extra = {"-Palera1n"};
    if (rootful) extra.push_back("-Rootful");
    g->palera1n_run = true;
    if (run_setup_elevated(extra)) refresh_checkm8();
    else g->palera1n_run = false;
}

// ---------------------------------------------------------------- layout
void show_page(int p) {
    g->page = p;
    for (HWND h : g->log_ctrls) ShowWindow(h, p != PAGE_HOME && g->details ? SW_SHOW : SW_HIDE);
    for (HWND h : {g->status, g->details_btn}) ShowWindow(h, p == PAGE_HOME ? SW_HIDE : SW_SHOW);
    for (int i = 0; i < PAGE_COUNT; ++i)
        for (HWND h : g->page_ctrls[i]) ShowWindow(h, i == p ? SW_SHOW : SW_HIDE);
    for (int i = 0; i < PAGE_COUNT; ++i) InvalidateRect(g->seg[i], nullptr, TRUE);
    if (p == 0) refresh_step_detail();
}

// Opens a page with fresh content, so nobody has to press "check" first.
void open_page(int p) {
    if (!g->runner.running()) set_status("");
    if (p == PAGE_HOME) refresh_home();
    if (p == PAGE_CHECKM8) refresh_checkm8();
    if (p == PAGE_JIT) { if (g->jit_state == JitState::Off) g->jit_message.clear(); refresh_jit(); }
    if (p == 3) check_alt_prereqs();
    if (p == 4) refresh_tools();
    show_page(p);
}

void go_home_action(const HomeAction& a) {
    if (a.workflow) {
        for (size_t i = 0; i < workflows().size(); ++i)
            if (workflows()[i].key == a.workflow) SendMessageA(g->wf_list, LB_SETCURSEL, i, 0);
        refresh_workflow(a.step);
    }
    open_page(a.page);
}

void layout() {
    RECT rc; GetClientRect(g->hwnd, &rc);
    const int W = rc.right, H = rc.bottom, pad = 16, gap = 8;
    const int cx = pad, cw = W - 2 * pad, top = 160;
    const int bar_y = H - pad - 28 - (g->details ? 220 : 0);
    const int bottom = bar_y - 10;
    auto place = [](HWND h, int x, int y, int w, int hgt) { MoveWindow(h, x, y, w, hgt, TRUE); };

    place(g->lang, W - pad - 140, 18, 140, 30);
    const int seg_w = (cw - (PAGE_COUNT - 1) * gap) / PAGE_COUNT;
    for (int i = 0; i < PAGE_COUNT; ++i) place(g->seg[TAB_ORDER[i]], cx + i * (seg_w + gap), 116, seg_w, 32);

    {   // start page (no status line, so it may use the full height)
        int y = top + 10;
        place(g->home_title, cx, y, cw, 34); y += 38;
        place(g->home_hint, cx, y, cw, 24); y += 44;
        place(g->home_ask, cx, y, cw, 22); y += 30;
        const int bw = (cw - 24) / 3, bh = 64;
        for (int i = 0; i < HOME_ACTION_COUNT; ++i)
            place(g->home_go[i], cx + (i % 3) * (bw + 12), y + (i / 3) * (bh + 12), bw, bh);
        y += 2 * (bh + 12) + 16;
        place(g->home_setup_head, cx, y, cw, 22); y += 30;
        place(g->home_status, cx, y, 2 * bw + 12, 88);
        place(g->home_setup, cx + 2 * (bw + 12), y, bw, 44);
    }
    {   // page 0 - backup and restore
        const int listw = 280, rx = cx + listw + 12, rw = cw - listw - 12;
        place(g->wf_list, cx, top, listw, bottom - top);
        int y = top;
        place(g->wf_summary, rx, y, rw, 44); y += 52;
        place(g->step_list, rx, y, rw, 70); y += 78;
        place(g->run, rx, y, 130, 30);
        place(g->cancel, rx + 138, y, 110, 30);
        place(g->browse, rx + 256, y, 170, 30);
        place(g->param_edit, rx + 434, y + 2, rw - 434, 26); y += 38;
        place(g->step_detail, rx, y, rw, bottom - y);
    }
    auto term_height = [&](int rows, int y, int below) {  // shrinks while the details are open
        const int room = bottom - y - below, want = rows * TERM_ROW + 4;
        return room < TERM_ROW * 2 ? TERM_ROW * 2 : room < want ? room : want;
    };
    {   // page 1 - checkm8 / pongoOS / Project Sandcastle
        int y = top;
        place(g->cm8_hint, cx, y, cw, 40); y += 44;
        const int th = term_height(5, y, 126);
        place(g->cm8_term, cx, y, cw, th); y += th + 10;
        place(g->cm8_pwn, cx, y, 260, 34); place(g->cm8_setup, cx + 272, y, 260, 34); y += 44;
        place(g->cm8_rootful, cx, y, 260, 34); place(g->cm8_rootless, cx + 272, y, 260, 34); y += 44;
        place(g->pongo_prompt, cx, y + 6, 80, 22);
        place(g->pongo_cmd, cx + 80, y + 2, cw - 280, 240);
        place(g->pongo_send, cx + cw - 190, y, 190, 30); y += 40;
        place(g->boot_pick, cx, y, 380, 30);
        place(g->boot_edit, cx + 390, y + 2, cw - 540, 26);
        place(g->boot_run, cx + cw - 140, y, 140, 30);
    }
    {   // page 2 - JIT
        int y = top;
        place(g->jit_title, cx, y, cw, 34); y += 38;
        place(g->jit_hint, cx, y, cw, 44); y += 50;
        place(g->jit_app, cx, y + 8, cw - 272, 300);
        place(g->jit_toggle, cx + cw - 260, y, 260, 44); y += 56;
        const int th = term_height(6, y, 44);
        place(g->jit_term, cx, y, cw, th); y += th + 10;
        place(g->stik, cx, y, 260, 34);
        place(g->stik_hint, cx + 272, y + 7, cw - 272, 22);
    }
    {   // page 3 - install apps
        const int box = 4 * TERM_ROW + 4, y = bottom - box;
        place(g->alt_notes, cx, top, cw, y - 42 - top);
        place(g->alt_status, cx, y - 32, cw, 22);
        place(g->alt_open, cx, y, 260, 44);
        place(g->alt_prereq, cx + 272, y, cw - 272, box);
    }
    // page 4 - tools
    place(g->tools_rescan, cx, top, 200, 30);
    place(g->tools_count, cx + 214, top + 5, cw - 214, 22);
    place(g->tools_term, cx, top + 38, cw, bottom - (top + 38));

    {   // page 6 - palen1x
        const int bh = 44, by = bottom - bh;
        place(g->palen_notes, cx, top, cw, by - 12 - top);
        place(g->palen_open, cx, by, 300, bh);
    }

    // status line and, if opened, the details
    place(g->status, cx, bar_y + 5, cw - 190, 22);
    place(g->details_btn, cx + cw - 180, bar_y, 180, 28);
    const int ly = bar_y + 38;
    place(g->log_filter, cx, ly, 200, 26);
    place(g->chk_out, cx + 212, ly, 100, 26);
    place(g->chk_err, cx + 316, ly, 100, 26);
    place(g->chk_sys, cx + 420, ly, 100, 26);
    place(g->log_copy, W - pad - 346, ly, 110, 26);
    place(g->log_save, W - pad - 228, ly, 110, 26);
    place(g->log_clear, W - pad - 110, ly, 110, 26);
    place(g->log_edit, cx, ly + 34, cw, H - pad - (ly + 34));
}

void paint_header(HDC dc) {
    RECT rc; GetClientRect(g->hwnd, &rc);
    RECT hr = {0, 0, rc.right, 104};
    FillRect(dc, &hr, g->br_header);
    RECT line = {0, 103, rc.right, 104};
    HBRUSH bb = CreateSolidBrush(COL_BORDER); FillRect(dc, &line, bb); DeleteObject(bb);

    SetBkMode(dc, TRANSPARENT);
    HGDIOBJ of = SelectObject(dc, g->font_title);
    SetTextColor(dc, COL_TEXT);
    RECT tr = {18, 13, 620, 50};
    draw_text(dc, "Legacy iOS Kit - Windows", tr, DT_LEFT);
    SelectObject(dc, g->font);
    SetTextColor(dc, COL_SUBTEXT);
    RECT sr = {18, 52, 620, 76};
    draw_text(dc, T("Back up, restore and install apps on iPhone and iPad"), sr, DT_LEFT);

    // device badge + fields (right side)
    const DeviceState& d = g->device;
    std::string badge = mode_name(d.mode);
    COLORREF bc = mode_color(d.mode);
    SIZE sz; SelectObject(dc, g->font_badge);
    GetTextExtentPoint32W(dc, wide(badge).c_str(), (int)wide(badge).size(), &sz);
    int bw = sz.cx + 28, bh = 26;
    int bx = rc.right - 16 - 140 - 12 - bw, by = 20;  // left of the language button
    HBRUSH fb = CreateSolidBrush(bc); HPEN fp = CreatePen(PS_SOLID, 1, bc);
    HGDIOBJ ob = SelectObject(dc, fb), op = SelectObject(dc, fp);
    RoundRect(dc, bx, by, bx + bw, by + bh, bh, bh);
    SelectObject(dc, ob); SelectObject(dc, op); DeleteObject(fb); DeleteObject(fp);
    SetTextColor(dc, RGB(10, 12, 14));
    RECT brc = {bx, by, bx + bw, by + bh};
    draw_text(dc, badge, brc, DT_CENTER | DT_VCENTER);

    SelectObject(dc, g->font);
    SetTextColor(dc, COL_SUBTEXT);
    std::string fields;
    if (!d.model.empty()) fields += d.model + "   ";
    if (!d.ios_version.empty()) fields += "iOS " + d.ios_version + "   ";
    RECT fr = {18, 74, rc.right - 18, 96};
    draw_text(dc, fields, fr, DT_RIGHT);
    SelectObject(dc, of);
}

// ---------------------------------------------------------------- language
const char* const REG_KEY = "Software\\LegacyiOSKit";  // also written by the installer

void load_language() {
    char code[16] = "";
    DWORD n = sizeof(code);
    if (RegGetValueA(HKEY_CURRENT_USER, REG_KEY, "Language", RRF_RT_REG_SZ, nullptr, code, &n) != ERROR_SUCCESS)
        GetLocaleInfoA(MAKELCID(GetUserDefaultUILanguage(), SORT_DEFAULT), LOCALE_SISO639LANGNAME, code, sizeof(code));
    set_language(find_language(code));
}

// Puts every text on screen into the current language, without a restart.
void apply_language() {
    set_text(g->lang, std::string(languages()[current_language()].name) + "  ▾");
    for (int i = 0; i < PAGE_COUNT; ++i) set_text(g->seg[i], T(TAB_LABELS[i]));
    for (int i = 0; i < HOME_ACTION_COUNT; ++i) set_text(g->home_go[i], T(HOME_ACTIONS[i].label));
    const struct { HWND h; const char* text; } texts[] = {
        {g->home_ask, "What do you want to do?"}, {g->home_setup_head, "Setup"},
        {g->run, "Run"}, {g->cancel, "Cancel"}, {g->browse, "Choose IPSW file..."},
        {g->cm8_pwn, "Run checkm8"}, {g->cm8_setup, "Set up checkm8 (WSL)"},
        {g->cm8_rootful, "Rootful jailbreak (palera1n)"}, {g->cm8_rootless, "Rootless jailbreak (palera1n)"},
        {g->stik_hint, "Turns JIT on directly on the device, without this PC."},
        {g->pongo_send, "Send command"}, {g->boot_pick, "Click here and go to your file you want to boot"},
        {g->boot_run, "Boot"}, {g->alt_notes, HELP_APPS}, {g->tools_rescan, "Check again"},
        {g->palen_notes, HELP_PALEN1X}, {g->palen_open, "Open palen1x on GitHub"},
        {g->chk_out, "Output"}, {g->chk_err, "Errors"}, {g->chk_sys, "System"},
        {g->log_copy, "Copy"}, {g->log_save, "Save..."}, {g->log_clear, "Clear"},
        {g->details_btn, g->details ? "Hide details" : "Show details"},
    };
    for (const auto& t : texts) set_text(t.h, T(t.text));
    SendMessageW(g->pongo_cmd, CB_SETCUEBANNER, 0, (LPARAM)wide(T("pongoOS command, e.g. sep auto")).c_str());
    set_cue(g->log_filter, T("Search..."));

    int wf = (int)SendMessageA(g->wf_list, LB_GETCURSEL, 0, 0);
    int step = (int)SendMessageA(g->step_list, LB_GETCURSEL, 0, 0);
    SendMessageA(g->wf_list, LB_RESETCONTENT, 0, 0);
    for (const auto& w : workflows()) SendMessageA(g->wf_list, LB_ADDSTRING, 0, (LPARAM)T(w.name).c_str());
    SendMessageA(g->wf_list, LB_SETCURSEL, wf < 0 ? 0 : wf, 0);
    refresh_workflow(step < 0 ? 0 : step);
    open_page(g->page);
    InvalidateRect(g->hwnd, nullptr, TRUE);
}

void pick_language() {
    HMENU menu = CreatePopupMenu();
    for (size_t i = 0; i < languages().size(); ++i)
        AppendMenuW(menu, MF_STRING | ((int)i == current_language() ? MF_CHECKED : 0), IDC_LANG0 + i,
                    wide(languages()[i].name).c_str());
    RECT r; GetWindowRect(g->lang, &r);
    TrackPopupMenu(menu, TPM_RIGHTALIGN | TPM_TOPALIGN, r.right, r.bottom + 2, 0, g->hwnd, nullptr);
    DestroyMenu(menu);
}

void change_language(int index) {
    set_language(index);
    const char* code = languages()[current_language()].code;
    RegSetKeyValueA(HKEY_CURRENT_USER, REG_KEY, "Language", REG_SZ, code, (DWORD)strlen(code) + 1);
    apply_language();
}

// ----------------------------------------------------------------- creation
void create_controls() {
    g->lang = make_button(IDC_LANG);
    for (int p : TAB_ORDER) g->seg[p] = make_button(p == PAGE_HOME ? IDC_SEG5 : IDC_SEG0 + p);  // Tab key order
    for (HWND h : g->seg) ShowWindow(h, SW_SHOW);
    ShowWindow(g->lang, SW_SHOW);

    // start page
    g->home_title = make_label(IDC_HOME_TITLE);
    g->home_hint = make_label(IDC_HOME_HINT);
    g->home_ask = make_label(IDC_HOME_ASK);
    for (int i = 0; i < HOME_ACTION_COUNT; ++i) g->home_go[i] = make_button(IDC_HOME_GO0 + i);
    g->home_setup_head = make_label(IDC_HOME_SETUP_HEAD);
    g->home_status = make_label(IDC_HOME_STATUS);
    g->home_setup = make_button(IDC_HOME_SETUP);
    SendMessageA(g->home_title, WM_SETFONT, (WPARAM)g->font_title, TRUE);
    for (HWND h : {g->home_ask, g->home_setup_head}) SendMessageA(h, WM_SETFONT, (WPARAM)g->font_badge, TRUE);
    g->page_ctrls[PAGE_HOME] = {g->home_title, g->home_hint, g->home_ask, g->home_setup_head,
                                g->home_status, g->home_setup};
    for (HWND h : g->home_go) g->page_ctrls[PAGE_HOME].push_back(h);

    // page 0 - backup and restore; refresh_step_detail() shows the file controls when needed
    g->wf_list = make_listbox(IDC_WF_LIST);
    g->wf_summary = make_edit_ro(IDC_WF_SUMMARY);
    g->step_list = make_listbox(IDC_STEP_LIST);
    g->browse = make_button(IDC_BROWSE);
    g->param_edit = make("EDIT", "", WS_BORDER | ES_AUTOHSCROLL, IDC_PARAM_EDIT);
    g->run = make_button(IDC_RUN);
    g->cancel = make_button(IDC_CANCEL_RUN);
    g->step_detail = make_edit_ro(IDC_STEP_DETAIL);
    g->page_ctrls[0] = {g->wf_list, g->wf_summary, g->step_list, g->run, g->cancel, g->step_detail,
                        g->browse, g->param_edit};

    // page 1 - checkm8 / pongoOS / Project Sandcastle
    g->cm8_hint = make_label(IDC_CM8_HINT);
    g->cm8_term = make_term(IDC_CM8_TERM);
    g->cm8_pwn  = make_button(IDC_CM8_PWN);
    g->cm8_setup = make_button(IDC_CM8_SETUP);
    g->cm8_rootful = make_button(IDC_CM8_ROOTFUL);
    g->cm8_rootless = make_button(IDC_CM8_ROOTLESS);
    g->pongo_prompt = make_label(IDC_PONGO_PROMPT);
    set_text(g->pongo_prompt, "pongoOS>");
    g->pongo_cmd = make("COMBOBOX", "", CBS_DROPDOWN | CBS_AUTOHSCROLL | WS_VSCROLL, IDC_PONGO_CMD);
    for (const char* cmd : {"help", "sep auto", "fuse lock", "bootx", "bootl"})
        SendMessageA(g->pongo_cmd, CB_ADDSTRING, 0, (LPARAM)cmd);
    g->pongo_send = make_button(IDC_PONGO_SEND);
    g->boot_pick = make_button(IDC_BOOT_PICK);
    g->boot_edit = make("EDIT", "", WS_BORDER | ES_AUTOHSCROLL | ES_READONLY, IDC_BOOT_EDIT);
    g->boot_run = make_button(IDC_BOOT_RUN);
    g->page_ctrls[1] = {g->cm8_hint, g->cm8_term, g->cm8_pwn, g->cm8_setup, g->cm8_rootful, g->cm8_rootless,
                        g->pongo_prompt, g->pongo_cmd, g->pongo_send,
                        g->boot_pick, g->boot_edit, g->boot_run};

    // page 2 - JIT
    g->jit_title = make_label(IDC_JIT_TITLE);
    g->jit_hint = make_label(IDC_JIT_HINT);
    g->jit_app = make("COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL, IDC_JIT_APP);
    g->jit_toggle = make_button(IDC_JIT_TOGGLE);
    g->jit_term = make_term(IDC_JIT_TERM);
    g->stik = make_button(IDC_STIK);
    g->stik_hint = make_label(IDC_STIK_HINT);
    SendMessageA(g->jit_title, WM_SETFONT, (WPARAM)g->font_title, TRUE);
    for (HWND h : {g->pongo_cmd, g->jit_app}) SetWindowTheme(h, L"DarkMode_CFD", nullptr);
    for (HWND h : {g->pongo_prompt, g->pongo_cmd, g->boot_edit, g->jit_app})
        SendMessageA(h, WM_SETFONT, (WPARAM)g->font_mono, TRUE);
    g->page_ctrls[2] = {g->jit_title, g->jit_hint, g->jit_app, g->jit_toggle, g->jit_term, g->stik, g->stik_hint};

    // page 3 - install apps
    g->alt_notes = make_edit_ro(IDC_ALT_NOTES);
    g->alt_open = make_button(IDC_ALT_OPEN);
    g->alt_prereq = make_term(IDC_ALT_PREREQ);
    g->alt_status = make_label(IDC_ALT_STATUS);
    g->page_ctrls[3] = {g->alt_notes, g->alt_open, g->alt_prereq, g->alt_status};

    // page 4 - tools
    g->tools_rescan = make_button(IDC_TOOLS_RESCAN);
    g->tools_count = make_label(IDC_TOOLS_COUNT);
    g->tools_term = make_term(IDC_TOOLS_TERM);
    g->page_ctrls[4] = {g->tools_rescan, g->tools_count, g->tools_term};

    // page 6 - palen1x (the reliable USB-boot jailbreak)
    g->palen_notes = make_edit_ro(IDC_PALEN_NOTES);
    g->palen_open = make_button(IDC_PALEN_OPEN);
    g->page_ctrls[PAGE_PALEN1X] = {g->palen_notes, g->palen_open};

    // status line and details
    g->status = make_label(IDC_STATUS);
    g->details_btn = make_button(IDC_DETAILS);
    g->log_filter = make("EDIT", "", WS_BORDER | ES_AUTOHSCROLL, IDC_LOG_FILTER);
    g->chk_out = make("BUTTON", "", BS_AUTOCHECKBOX, IDC_CHK_OUT);
    g->chk_err = make("BUTTON", "", BS_AUTOCHECKBOX, IDC_CHK_ERR);
    g->chk_sys = make("BUTTON", "", BS_AUTOCHECKBOX, IDC_CHK_SYS);
    for (HWND h : {g->chk_out, g->chk_err, g->chk_sys}) SendMessageA(h, BM_SETCHECK, BST_CHECKED, 0);
    g->log_copy = make_button(IDC_LOG_COPY);
    g->log_save = make_button(IDC_LOG_SAVE);
    g->log_clear = make_button(IDC_LOG_CLEAR);
    g->log_edit = make("EDIT", "", WS_BORDER | ES_MULTILINE | ES_READONLY | WS_VSCROLL | WS_HSCROLL, IDC_LOG_EDIT);
    SendMessageA(g->log_edit, WM_SETFONT, (WPARAM)g->font_mono, TRUE);
    g->log_ctrls = {g->log_filter, g->chk_out, g->chk_err, g->chk_sys, g->log_copy, g->log_save, g->log_clear, g->log_edit};

    EnableWindow(g->cancel, FALSE);
    apply_language();
}

// ---------------------------------------------------------------- wndproc
LRESULT set_ctl_colors(HDC dc) {
    SetBkColor(dc, COL_PANEL);
    SetTextColor(dc, COL_TEXT);
    return (LRESULT)g->br_panel;
}

LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
        case WM_CREATE: {
            g->hwnd = h;
            BOOL dark = TRUE;
            DwmSetWindowAttribute(h, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
            int corner = 2;  // DWMWCP_ROUND
            DwmSetWindowAttribute(h, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
            create_controls();
            g->poll = std::thread(poll_loop);
            return 0;
        }
        case WM_SIZE: layout(); return 0;
        case WM_GETMINMAXINFO: {
            auto* mmi = (MINMAXINFO*)l;
            mmi->ptMinTrackSize.x = 940;
            mmi->ptMinTrackSize.y = 720;
            return 0;
        }
        case WM_ERASEBKGND: {
            RECT rc; GetClientRect(h, &rc);
            FillRect((HDC)w, &rc, g->br_bg);
            return 1;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
            paint_header(dc);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_CTLCOLORSTATIC: {
            int id = GetDlgCtrlID((HWND)l);
            if (id == IDC_LOG_EDIT) {
                SetBkColor((HDC)w, COL_TERM);
                SetTextColor((HDC)w, COL_TEXT);
                return (LRESULT)g->br_term;
            }
            const bool label = id == IDC_STATUS || id == IDC_JIT_TITLE || id == IDC_JIT_HINT || id == IDC_STIK_HINT || id == IDC_CM8_HINT ||
                               id == IDC_PONGO_PROMPT || id == IDC_ALT_STATUS || id == IDC_TOOLS_COUNT;
            if (!label && (id < IDC_HOME_TITLE || id > IDC_HOME_STATUS)) return set_ctl_colors((HDC)w);
            const bool quiet = id == IDC_HOME_HINT || id == IDC_HOME_STATUS || id == IDC_JIT_HINT || id == IDC_STIK_HINT;
            const bool green = id == IDC_PONGO_PROMPT || (id == IDC_JIT_TITLE && g->jit_state == JitState::On);
            SetBkColor((HDC)w, COL_BG);
            SetTextColor((HDC)w, quiet ? COL_SUBTEXT : green ? COL_GREEN : COL_TEXT);
            return (LRESULT)g->br_bg;
        }
        case WM_CTLCOLOREDIT:   return set_ctl_colors((HDC)w);
        case WM_CTLCOLORLISTBOX: {
            const int id = GetDlgCtrlID((HWND)l);
            if (id == IDC_JIT_TERM || id == IDC_CM8_TERM || id == IDC_TOOLS_TERM || id == IDC_ALT_PREREQ) return (LRESULT)g->br_term;
            return set_ctl_colors((HDC)w);
        }
        case WM_CTLCOLORBTN:    return set_ctl_colors((HDC)w);
        case WM_DRAWITEM: {
            auto* dis = (DRAWITEMSTRUCT*)l;
            if (dis->CtlType == ODT_BUTTON) { draw_button(dis); return TRUE; }
            if (dis->CtlType == ODT_LISTBOX) { draw_term_row(dis); return TRUE; }
            break;
        }
        case WM_APP_LOG: {
            std::unique_ptr<std::string> s((std::string*)l);
            log_append({(Stream)w, *s});
            return 0;
        }
        case WM_APP_DONE: {
            EnableWindow(g->cancel, FALSE);
            refresh_step_detail();
            refresh_checkm8();
            set_status(T(g->cancelled ? "Cancelled." : w == 0 ? "Done." : "That did not work. The details below show why."));
            if (w != 0 && !g->cancelled && g->page != PAGE_HOME) show_details(true);
            refresh_jit();
            if (std::exchange(g->stik_download, false) && w == 0 && !g->cancelled) {
                open_altserver();
                if (g->tools.present("altserver"))
                    MessageBoxA(h, T(HELP_STIK_INSTALL).c_str(), "StikDebug", MB_ICONINFORMATION);
            }
            return 0;
        }
        case WM_APP_DEVICE: {
            std::unique_ptr<DeviceState> d((DeviceState*)l);
            g->device = *d;
            RECT hr; GetClientRect(h, &hr); hr.bottom = 104;
            InvalidateRect(h, &hr, FALSE);
            if (g->page == 0) refresh_step_detail();
            if (g->page == PAGE_HOME) refresh_home();
            if (g->page == PAGE_CHECKM8) refresh_checkm8();
            if (g->page == PAGE_JIT) refresh_jit();
            return 0;
        }
        case WM_APP_JIT: {
            std::unique_ptr<std::string> message((std::string*)l);
            g->jit_state = (JitState)w;
            g->jit_message = *message;
            if (g->jit_state == JitState::Off && message->empty()) set_status(T("That did not work. The details below show why."));
            refresh_jit();
            InvalidateRect(g->jit_title, nullptr, TRUE);
            InvalidateRect(g->jit_toggle, nullptr, TRUE);
            return 0;
        }
        case WM_APP_JIT_INFO: {
            std::unique_ptr<JitInfo> info((JitInfo*)l);
            if (g->jit_state == JitState::Off) show_jit_info(*info);
            return 0;
        }
        case WM_APP_SETUP: {
            g->setup_running = false;
            refresh_home();
            refresh_tools();
            check_alt_prereqs();
            refresh_checkm8();
            if (std::exchange(g->palera1n_run, false)) return 0;  // the console showed the result
            if (std::exchange(g->checkm8_setup, false) && w == 0) {
                MessageBoxA(h, T(HELP_CM8_SETUP).c_str(), "checkm8", MB_ICONINFORMATION);
                return 0;
            }
            MessageBoxA(h, T(w == 0 ? "Setup is finished." : "Setup did not finish. Try it again.").c_str(),
                        T("Setup").c_str(), w == 0 ? MB_ICONINFORMATION : MB_ICONWARNING);
            return 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(w), code = HIWORD(w);
            if (id >= IDC_HOME_GO0 && id < IDC_HOME_GO0 + HOME_ACTION_COUNT) {
                go_home_action(HOME_ACTIONS[id - IDC_HOME_GO0]);
                return 0;
            }
            if (id >= IDC_LANG0 && id < IDC_LANG0 + (int)languages().size()) { change_language(id - IDC_LANG0); return 0; }
            switch (id) {
                case IDC_LANG: pick_language(); return 0;
                case IDC_DETAILS: show_details(!g->details); return 0;
                case IDC_SEG0: open_page(0); return 0;
                case IDC_SEG1: open_page(1); return 0;
                case IDC_SEG2: open_page(2); return 0;
                case IDC_SEG3: open_page(3); return 0;
                case IDC_SEG4: open_page(4); return 0;
                case IDC_SEG5: open_page(PAGE_HOME); return 0;
                case IDC_SEG6: open_page(PAGE_PALEN1X); return 0;
                case IDC_HOME_SETUP: run_setup(); return 0;
                case IDC_ALT_OPEN: if (g->alt_ready) open_altserver(); else run_setup(); return 0;
                case IDC_PALEN_OPEN: ShellExecuteA(g->hwnd, "open", "https://github.com/palera1n/palen1x", nullptr, nullptr, SW_SHOWNORMAL); return 0;
                case IDC_JIT_TOGGLE: toggle_jit(); return 0;
                case IDC_STIK: set_up_stikdebug(); return 0;
                case IDC_JIT_APP: if (code == CBN_SELCHANGE) refresh_jit(); return 0;
                case IDOK: if (GetParent(GetFocus()) == g->pongo_cmd) run_pongo_step("pongocmd"); return 0;  // Enter key
                case IDC_CM8_PWN: run_pongo_step(g->tools.present("gaster") ? "pwn" : "pwn_ipwndfu"); return 0;
                case IDC_CM8_SETUP: set_up_checkm8(); return 0;
                case IDC_CM8_ROOTFUL: launch_palera1n(true); return 0;
                case IDC_CM8_ROOTLESS: launch_palera1n(false); return 0;
                case IDC_PONGO_SEND: run_pongo_step("pongocmd"); return 0;
                case IDC_BOOT_PICK: browse_into(g->boot_edit, "IMG4, IM4P, IMG, BIN, MACHO, RAW, DMG\0*.img4;*.im4p;*.img;*.bin;*.macho;*.raw;*.dmg\0*.*\0*.*\0"); return 0;
                case IDC_BOOT_RUN: run_pongo_step("bootimg"); return 0;
                case IDC_WF_LIST: if (code == LBN_SELCHANGE) refresh_workflow(0); return 0;
                case IDC_STEP_LIST: if (code == LBN_SELCHANGE) refresh_step_detail(); return 0;
                case IDC_PARAM_EDIT: if (code == EN_CHANGE) refresh_step_detail(); return 0;
                case IDC_BROWSE: browse_ipsw(); return 0;
                case IDC_RUN: do_run(); return 0;
                case IDC_CANCEL_RUN: g->cancelled = true; g->runner.cancel(); return 0;
                case IDC_TOOLS_RESCAN: refresh_tools(); return 0;
                case IDC_LOG_FILTER: if (code == EN_CHANGE) log_rebuild(); return 0;
                case IDC_CHK_OUT: case IDC_CHK_ERR: case IDC_CHK_SYS: log_rebuild(); return 0;
                case IDC_LOG_COPY: copy_log(); return 0;
                case IDC_LOG_SAVE: save_log(); return 0;
                case IDC_LOG_CLEAR: g->logbuf.clear(); set_text(g->log_edit, ""); return 0;
            }
            return 0;
        }
        case WM_CLOSE: DestroyWindow(h); return 0;
        case WM_DESTROY:
            g->poll_stop.store(true);
            if (g->runner.running()) g->runner.cancel();
            g->jit.shutdown();
            if (g->poll.joinable()) g->poll.join();
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcA(h, m, w, l);
}

}  // namespace

int run_gui(HINSTANCE hInstance, int nCmdShow) {
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);

    load_language();

    // Backups and SHSH blobs are saved in the working folder, whatever shortcut was used.
    char dir[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathA(nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, dir))) {
        std::string work = std::string(dir) + "\\Legacy iOS Kit - Windows";
        CreateDirectoryA(work.c_str(), nullptr);
        SetCurrentDirectoryA(work.c_str());
    }

    App app;
    g = &app;
    g->font       = CreateFontA(-15, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
    g->font_title = CreateFontA(-24, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI Semibold");
    g->font_mono  = CreateFontA(-14, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Consolas");
    g->font_badge = CreateFontA(-14, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI Semibold");
    g->font_small = CreateFontA(-13, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
    g->br_bg     = CreateSolidBrush(COL_BG);
    g->br_panel  = CreateSolidBrush(COL_PANEL);
    g->br_header = CreateSolidBrush(COL_HEADER);
    g->br_term   = CreateSolidBrush(COL_TERM);

    WNDCLASSEXA wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = "likMainWindow";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = g->br_bg;
    wc.hIcon = LoadIconA(hInstance, "APPICON");
    RegisterClassExA(&wc);

    HWND hwnd = CreateWindowExA(0, "likMainWindow", "Legacy iOS Kit - Windows",
                                WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 1060, 760,
                                nullptr, nullptr, hInstance, nullptr);
    if (!hwnd) return 1;
    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        // Escape would make a multi-line text field close the whole window.
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) continue;
        if (IsDialogMessageW(hwnd, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    DeleteObject(g->font); DeleteObject(g->font_title); DeleteObject(g->font_mono); DeleteObject(g->font_badge); DeleteObject(g->font_small);
    DeleteObject(g->br_bg); DeleteObject(g->br_panel); DeleteObject(g->br_header); DeleteObject(g->br_term);
    g = nullptr;
    return (int)msg.wParam;
}

}  // namespace lik
