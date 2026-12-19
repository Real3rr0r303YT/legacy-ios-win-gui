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
const COLORREF COL_BORDER  = RGB(54, 58, 66);

// --------------------------------------------------------------- control ids
enum {
    IDC_SEG0 = 1000, IDC_SEG1, IDC_SEG2, IDC_SEG3, IDC_SEG4, IDC_SEG5,
    IDC_WF_LIST = 1100, IDC_STEP_LIST, IDC_WF_SUMMARY, IDC_STEP_DETAIL,
    IDC_PARAM_EDIT, IDC_BROWSE, IDC_RUN, IDC_CANCEL_RUN,
    IDC_STIK_GUIDE = 1200, IDC_PAIR_REFRESH, IDC_PAIR_LIST, IDC_PAIR_INFO, IDC_PAIR_EXPORT,
    IDC_CM8_NOTES = 1250, IDC_CM8_PWN, IDC_CM8_PWN2, IDC_PONGO_CMD, IDC_PONGO_SEND,
    IDC_BOOT_PICK, IDC_BOOT_EDIT, IDC_BOOT_RUN, IDC_SC_PICK, IDC_SC_EDIT, IDC_SC_RUN,
    IDC_TOOLS_TEXT = 1300, IDC_TOOLS_RESCAN,
    IDC_ALT_NOTES = 1350, IDC_ALT_PREREQ, IDC_ALT_OPEN,
    IDC_LOG_FILTER = 1400, IDC_CHK_OUT, IDC_CHK_ERR, IDC_CHK_SYS,
    IDC_LOG_COPY, IDC_LOG_SAVE, IDC_LOG_CLEAR, IDC_LOG_EDIT, IDC_STATUS, IDC_DETAILS,
    IDC_LANG = 1450, IDC_LANG0,  // one id per language from here on
    IDC_HOME_TITLE = 1500, IDC_HOME_HINT, IDC_HOME_ASK, IDC_HOME_SETUP_HEAD, IDC_HOME_STATUS,
    IDC_HOME_SETUP, IDC_HOME_GO0,  // one id per HOME_ACTIONS entry from here on
};

const int PAGE_COUNT = 6;
const int PAGE_HOME = 5;  // shown first; the other pages keep their numbers

// Tab order on screen, as page numbers.
const int TAB_ORDER[PAGE_COUNT] = {PAGE_HOME, 3, 0, 1, 2, 4};
const char* const TAB_LABELS[PAGE_COUNT] = {"Backup & restore", "checkm8", "JIT", "Install apps", "Tools", "Start"};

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
    HBRUSH br_bg = nullptr, br_panel = nullptr, br_header = nullptr;

    int page = PAGE_HOME;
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
    HWND cm8_notes = nullptr, cm8_pwn = nullptr, cm8_pwn2 = nullptr,
         pongo_cmd = nullptr, pongo_send = nullptr, boot_pick = nullptr,
         boot_edit = nullptr, boot_run = nullptr, sc_pick = nullptr,
         sc_edit = nullptr, sc_run = nullptr;
    HWND pair_refresh = nullptr, pair_list = nullptr, pair_info = nullptr,
         pair_export = nullptr, stik_guide = nullptr;
    HWND alt_notes = nullptr, alt_prereq = nullptr, alt_open = nullptr;
    HWND tools_text = nullptr, tools_rescan = nullptr;
    HWND log_filter = nullptr, chk_out = nullptr, chk_err = nullptr, chk_sys = nullptr,
         log_copy = nullptr, log_save = nullptr, log_clear = nullptr, log_edit = nullptr;

    ToolRegistry tools;
    ProcessRunner runner;
    DeviceState device;

    std::vector<LogLine> logbuf;
    std::vector<std::string> pairing_paths;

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
void draw_button(DRAWITEMSTRUCT* dis) {
    const int id = (int)dis->CtlID;
    HDC dc = dis->hDC;
    RECT r = dis->rcItem;
    const bool pressed = (dis->itemState & ODS_SELECTED);
    const bool disabled = (dis->itemState & ODS_DISABLED);

    bool primary = id == IDC_RUN || id == IDC_ALT_OPEN || (id == IDC_HOME_SETUP && !g->setup_ok);
    bool segment = (id >= IDC_SEG0 && id <= IDC_SEG5);
    bool seg_active = segment && (id - IDC_SEG0 == g->page);

    COLORREF fill = COL_PANEL, txt = COL_TEXT;
    if (primary) { fill = COL_ACCENT; txt = RGB(255, 255, 255); }
    if (seg_active) { fill = COL_ACCENT; txt = RGB(255, 255, 255); }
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

void poll_loop() {
    while (!g->poll_stop.load()) {
        DeviceState d = poll_once(g->tools);
        if (g->hwnd) PostMessageA(g->hwnd, WM_APP_DEVICE, 0, (LPARAM)new DeviceState(d));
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
    std::string t = T("Folder for tools:") + " " + App::bundled_tools_dir() + "\r\n\r\n";
    for (const auto& ts : known_tools()) {
        std::string path = g->tools.resolve(ts.key);
        t += (path.empty() ? "✗  " : "✓  ") + ts.exe + ": " + T(path.empty() ? "missing" : "installed") + "\r\n";
        t += "      " + T(ts.description) + "\r\n";
        if (!path.empty()) t += "      " + path + "\r\n";
        t += "\r\n";
    }
    set_text(g->tools_text, t);
}

void refresh_pairing() {
    SendMessageA(g->pair_list, LB_RESETCONTENT, 0, 0);
    set_text(g->pair_info, "");
    g->pairing_paths = list_pairing_records();
    if (g->pairing_paths.empty()) {
        SendMessageA(g->pair_list, LB_ADDSTRING, 0, (LPARAM)T("No device has been paired with this PC yet.").c_str());
        return;
    }
    for (const auto& p : g->pairing_paths) {
        auto slash = p.find_last_of("\\/");
        SendMessageA(g->pair_list, LB_ADDSTRING, 0,
                     (LPARAM)(slash == std::string::npos ? p : p.substr(slash + 1)).c_str());
    }
}

void show_pairing_info() {
    int i = (int)SendMessageA(g->pair_list, LB_GETCURSEL, 0, 0);
    if (i < 0 || i >= (int)g->pairing_paths.size()) return;
    PairingInfo info = inspect_pairing_record(g->pairing_paths[i]);
    std::string t;
    if (!info.udid.empty()) t += "UDID: " + info.udid + "\r\n";
    else if (!info.error.empty() && !info.has_private_keys) t += T("The file could not be read.") + "\r\n";
    t += T("Private key") + ": " + T(info.has_private_keys ? "present, never shown" : "missing") + "\r\n";
    set_text(g->pair_info, t);
}

void export_pairing() {
    int i = (int)SendMessageA(g->pair_list, LB_GETCURSEL, 0, 0);
    if (i < 0 || i >= (int)g->pairing_paths.size()) return;
    char file[MAX_PATH] = "device.mobiledevicepairing";
    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g->hwnd;
    ofn.lpstrFilter = "*.mobiledevicepairing\0*.mobiledevicepairing\0*.*\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = "mobiledevicepairing";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    if (GetSaveFileNameA(&ofn)) {
        std::string err;
        bool ok = export_pairing_record(g->pairing_paths[i], file, err);
        set_status(ok ? T("Done.") + "  " + file : T("That did not work. The details below show why."));
        if (!ok) { log_append({Stream::Stderr, err}); show_details(true); }
    }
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
    p["PONGOCMD"]   = get_text(g->pongo_cmd);
    p["BOOTIMG"]    = get_text(g->boot_edit);
    p["SANDCASTLE"] = get_text(g->sc_edit);
    auto br = build_command(*s, g->tools, p);
    if (!br.ok) { set_status(T("Not possible yet: {0}", {br.reason})); return; }
    start_tool(br.cmd, T(s->title));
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
    std::string t;
    bool ok = true;
    for (const auto& r : check_altstore_prereqs(g->tools)) {
        t += (r.ok ? "✓  " : "✗  ") + T(r.name) + "\r\n";
        ok = ok && r.ok;
    }
    set_text(g->alt_prereq, t + T(ok ? "Everything is ready."
        : "Something is missing. Connect and unlock the device, then use \"Set up everything\" on the start page."));
}

// AltServer for Windows is a tray app that ignores command-line arguments, so the
// user picks the .ipa and signs in there; no Apple ID data passes through here.
void open_altserver() {
    std::string exe = g->tools.resolve("altserver");
    if (exe.empty()) { set_status(T("{0} is not installed. Use \"Set up everything\" on the start page.", {"AltServer"})); return; }
    auto rc = (INT_PTR)ShellExecuteA(g->hwnd, "open", exe.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    set_status(T(rc > 32 ? "AltServer is open. Hold Shift and click its icon next to the clock."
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

// Runs the installer's script with admin rights; it has its own progress window.
void run_setup() {
    std::string tools_dir = App::bundled_tools_dir();
    std::string script = tools_dir.substr(0, tools_dir.size() - 5) + "install-deps.ps1";
    if (GetFileAttributesA(script.c_str()) == INVALID_FILE_ATTRIBUTES) {
        MessageBoxA(g->hwnd, T("A part of the kit is missing. Please install it again with the installer.").c_str(),
                    T("Setup").c_str(), MB_ICONWARNING);
        return;
    }
    char sys[MAX_PATH];
    GetSystemDirectoryA(sys, MAX_PATH);
    std::string exe = std::string(sys) + "\\WindowsPowerShell\\v1.0\\powershell.exe";
    std::string args = "-NoProfile -ExecutionPolicy Bypass -File \"" + script + "\" -ToolsDir \"" + tools_dir + "\" -UsbBridge";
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
        return;
    }
    g->setup_running = true;
    refresh_home();
    std::thread([hwnd = g->hwnd, process = sei.hProcess] {
        WaitForSingleObject(process, INFINITE);
        DWORD rc = 1;
        GetExitCodeProcess(process, &rc);
        CloseHandle(process);
        PostMessageA(hwnd, WM_APP_SETUP, rc, 0);
    }).detach();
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
    if (p == 2) refresh_pairing();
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
    {   // page 1 - checkm8 / pongoOS / Project Sandcastle
        int notes = bottom - top - 166;
        notes = notes < 84 ? 84 : notes > 130 ? 130 : notes;
        int y = top;
        place(g->cm8_notes, cx, y, cw, notes); y += notes + 10;
        place(g->cm8_pwn, cx, y, 240, 30);
        place(g->cm8_pwn2, cx + 248, y, 240, 30); y += 42;
        place(g->pongo_cmd, cx, y + 2, cw - 200, 26);
        place(g->pongo_send, cx + cw - 190, y, 190, 30); y += 42;
        place(g->boot_pick, cx, y, 380, 30);
        place(g->boot_edit, cx + 390, y + 2, cw - 540, 26);
        place(g->boot_run, cx + cw - 140, y, 140, 30); y += 42;
        place(g->sc_pick, cx, y, 380, 30);
        place(g->sc_edit, cx + 390, y + 2, cw - 540, 26);
        place(g->sc_run, cx + cw - 140, y, 140, 30);
    }
    {   // page 2 - JIT
        const int half = (cw - 12) / 2, px = cx + half + 12, bw = (half - gap) / 2;
        place(g->stik_guide, cx, top, half, bottom - top);
        place(g->pair_refresh, px, top, bw, 30);
        place(g->pair_export, px + bw + gap, top, bw, 30);
        place(g->pair_list, px, top + 38, half, 110);
        place(g->pair_info, px, top + 156, half, bottom - (top + 156));
    }
    {   // page 3 - install apps
        const int box = 112, y = bottom - box;
        place(g->alt_notes, cx, top, cw, y - gap - top);
        place(g->alt_open, cx, y, 240, 44);
        place(g->alt_prereq, cx + 252, y, cw - 252, box);
    }
    // page 4 - tools
    place(g->tools_rescan, cx, top, 200, 30);
    place(g->tools_text, cx, top + 38, cw, bottom - (top + 38));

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
        {g->cm8_notes, HELP_CHECKM8}, {g->cm8_pwn, "Run checkm8 (gaster)"}, {g->cm8_pwn2, "Run checkm8 (ipwndfu)"},
        {g->pongo_send, "Send command"}, {g->boot_pick, "Click here and go to your file you want to boot"},
        {g->boot_run, "Boot"}, {g->sc_pick, "Choose Sandcastle image..."}, {g->sc_run, "Boot"},
        {g->stik_guide, HELP_JIT}, {g->pair_refresh, "Show devices"}, {g->pair_export, "Export file..."},
        {g->alt_notes, HELP_APPS}, {g->alt_open, "Open AltServer"}, {g->tools_rescan, "Check again"},
        {g->chk_out, "Output"}, {g->chk_err, "Errors"}, {g->chk_sys, "System"},
        {g->log_copy, "Copy"}, {g->log_save, "Save..."}, {g->log_clear, "Clear"},
        {g->details_btn, g->details ? "Hide details" : "Show details"},
    };
    for (const auto& t : texts) set_text(t.h, T(t.text));
    set_cue(g->pongo_cmd, T("pongoOS command, e.g. sep auto"));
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
    g->cm8_notes = make_edit_ro(IDC_CM8_NOTES);
    g->cm8_pwn  = make_button(IDC_CM8_PWN);
    g->cm8_pwn2 = make_button(IDC_CM8_PWN2);
    g->pongo_cmd = make("EDIT", "", WS_BORDER | ES_AUTOHSCROLL, IDC_PONGO_CMD);
    g->pongo_send = make_button(IDC_PONGO_SEND);
    g->boot_pick = make_button(IDC_BOOT_PICK);
    g->boot_edit = make("EDIT", "", WS_BORDER | ES_AUTOHSCROLL | ES_READONLY, IDC_BOOT_EDIT);
    g->boot_run = make_button(IDC_BOOT_RUN);
    g->sc_pick = make_button(IDC_SC_PICK);
    g->sc_edit = make("EDIT", "", WS_BORDER | ES_AUTOHSCROLL | ES_READONLY, IDC_SC_EDIT);
    g->sc_run = make_button(IDC_SC_RUN);
    g->page_ctrls[1] = {g->cm8_notes, g->cm8_pwn, g->cm8_pwn2, g->pongo_cmd, g->pongo_send,
                        g->boot_pick, g->boot_edit, g->boot_run, g->sc_pick, g->sc_edit, g->sc_run};

    // page 2 - JIT
    g->stik_guide = make_edit_ro(IDC_STIK_GUIDE);
    g->pair_refresh = make_button(IDC_PAIR_REFRESH);
    g->pair_export = make_button(IDC_PAIR_EXPORT);
    g->pair_list = make_listbox(IDC_PAIR_LIST);
    g->pair_info = make_edit_ro(IDC_PAIR_INFO);
    g->page_ctrls[2] = {g->stik_guide, g->pair_refresh, g->pair_export, g->pair_list, g->pair_info};

    // page 3 - install apps
    g->alt_notes = make_edit_ro(IDC_ALT_NOTES);
    g->alt_open = make_button(IDC_ALT_OPEN);
    g->alt_prereq = make_edit_ro(IDC_ALT_PREREQ);
    g->page_ctrls[3] = {g->alt_notes, g->alt_open, g->alt_prereq};

    // page 4 - tools
    g->tools_rescan = make_button(IDC_TOOLS_RESCAN);
    g->tools_text = make_edit_ro(IDC_TOOLS_TEXT);
    g->page_ctrls[4] = {g->tools_rescan, g->tools_text};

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
LRESULT set_ctl_colors(HDC dc, bool listlike) {
    SetBkColor(dc, listlike ? COL_PANEL : COL_PANEL);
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
            if (id != IDC_STATUS && (id < IDC_HOME_TITLE || id > IDC_HOME_STATUS)) return set_ctl_colors((HDC)w, false);
            SetBkColor((HDC)w, COL_BG);
            SetTextColor((HDC)w, id == IDC_HOME_HINT || id == IDC_HOME_STATUS ? COL_SUBTEXT : COL_TEXT);
            return (LRESULT)g->br_bg;
        }
        case WM_CTLCOLOREDIT:   return set_ctl_colors((HDC)w, false);
        case WM_CTLCOLORLISTBOX:return set_ctl_colors((HDC)w, true);
        case WM_CTLCOLORBTN:    return set_ctl_colors((HDC)w, false);
        case WM_DRAWITEM: {
            auto* dis = (DRAWITEMSTRUCT*)l;
            if (dis->CtlType == ODT_BUTTON) { draw_button(dis); return TRUE; }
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
            set_status(T(g->cancelled ? "Cancelled." : w == 0 ? "Done." : "That did not work. The details below show why."));
            if (w != 0 && !g->cancelled && g->page != PAGE_HOME) show_details(true);
            return 0;
        }
        case WM_APP_DEVICE: {
            std::unique_ptr<DeviceState> d((DeviceState*)l);
            g->device = *d;
            RECT hr; GetClientRect(h, &hr); hr.bottom = 104;
            InvalidateRect(h, &hr, FALSE);
            if (g->page == 0) refresh_step_detail();
            if (g->page == PAGE_HOME) refresh_home();
            return 0;
        }
        case WM_APP_SETUP: {
            g->setup_running = false;
            refresh_home();
            refresh_tools();
            check_alt_prereqs();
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
                case IDC_HOME_SETUP: run_setup(); return 0;
                case IDC_ALT_OPEN: open_altserver(); return 0;
                case IDC_CM8_PWN: run_pongo_step("pwn"); return 0;
                case IDC_CM8_PWN2: run_pongo_step("pwn_ipwndfu"); return 0;
                case IDC_PONGO_SEND: run_pongo_step("pongocmd"); return 0;
                case IDC_BOOT_PICK: browse_into(g->boot_edit, "IMG4, IM4P, BIN, MACHO, RAW\0*.img4;*.im4p;*.bin;*.macho;*.raw\0*.*\0*.*\0"); return 0;
                case IDC_BOOT_RUN: run_pongo_step("bootimg"); return 0;
                case IDC_SC_PICK: browse_into(g->sc_edit, "IMG4, IMG, IPSW, DMG\0*.img4;*.img;*.ipsw;*.dmg\0*.*\0*.*\0"); return 0;
                case IDC_SC_RUN: run_pongo_step("sandcastle"); return 0;
                case IDC_WF_LIST: if (code == LBN_SELCHANGE) refresh_workflow(0); return 0;
                case IDC_STEP_LIST: if (code == LBN_SELCHANGE) refresh_step_detail(); return 0;
                case IDC_PARAM_EDIT: if (code == EN_CHANGE) refresh_step_detail(); return 0;
                case IDC_BROWSE: browse_ipsw(); return 0;
                case IDC_RUN: do_run(); return 0;
                case IDC_CANCEL_RUN: g->cancelled = true; g->runner.cancel(); return 0;
                case IDC_PAIR_REFRESH: refresh_pairing(); return 0;
                case IDC_PAIR_LIST: if (code == LBN_SELCHANGE) show_pairing_info(); return 0;
                case IDC_PAIR_EXPORT: export_pairing(); return 0;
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
    DeleteObject(g->br_bg); DeleteObject(g->br_panel); DeleteObject(g->br_header);
    g = nullptr;
    return (int)msg.wParam;
}

}  // namespace lik
