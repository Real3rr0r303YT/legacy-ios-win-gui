// Native Win32 GUI — Apple / Hackintosh dark theme.
//
// One top-level window owns every control; the three "tabs" are a segmented
// selector that shows/hides control groups. All device work runs on a poll
// thread or the ProcessRunner worker and is marshalled back with PostMessage,
// so the UI never blocks on a hung tool.
#include "ui.hpp"

#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <uxtheme.h>

#include <map>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "core.hpp"
#include "decoys.hpp"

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
    IDC_STIK_PREREQ_BTN = 1200, IDC_STIK_PREREQ, IDC_PAIR_REFRESH, IDC_PAIR_LIST,
    IDC_PAIR_INFO, IDC_PAIR_EXPORT,
    IDC_CM8_NOTES = 1250, IDC_CM8_PWN, IDC_CM8_PWN2, IDC_PONGO_CMD, IDC_PONGO_SEND,
    IDC_BOOT_PICK, IDC_BOOT_EDIT, IDC_BOOT_RUN, IDC_SC_PICK, IDC_SC_EDIT, IDC_SC_RUN,
    IDC_TOOLS_TEXT = 1300, IDC_TOOLS_RESCAN,
    IDC_ALT_NOTES = 1350, IDC_ALT_PREREQ_BTN, IDC_ALT_PREREQ, IDC_ALT_OPEN,
    IDC_LOG_FILTER = 1400, IDC_CHK_OUT, IDC_CHK_ERR, IDC_CHK_SYS,
    IDC_LOG_COPY, IDC_LOG_SAVE, IDC_LOG_CLEAR, IDC_LOG_EDIT,
    IDC_HOME_TITLE = 1500, IDC_HOME_HINT, IDC_HOME_ASK, IDC_HOME_SETUP_HEAD, IDC_HOME_STATUS,
    IDC_HOME_SETUP, IDC_HOME_GO0,  // one id per HOME_ACTIONS entry from here on
};

const int PAGE_COUNT = 6;
const int PAGE_HOME = 5;  // shown first; the other pages keep their numbers

// Start page buttons: a workflow + step on the Restore page, or another page.
struct HomeAction { const char* label; const char* workflow; int step; int page; };
const HomeAction HOME_ACTIONS[] = {
    {"Install an app (.ipa)", nullptr, 0, 3},
    {"Back up the device", "userdata", 0, 0},
    {"Restore or update iOS", "restore", 0, 0},
    {"Recovery mode", "recovery", 0, 0},
    {"Save SHSH blobs", "shsh", 1, 0},
    {"checkm8 (A7 to A11)", nullptr, 0, 1},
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
    HFONT font = nullptr, font_title = nullptr, font_mono = nullptr, font_badge = nullptr;
    HBRUSH br_bg = nullptr, br_panel = nullptr, br_header = nullptr;

    int page = PAGE_HOME;
    std::vector<HWND> page_ctrls[PAGE_COUNT];
    std::vector<HWND> log_ctrls;

    // controls
    HWND seg[PAGE_COUNT] = {};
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
    HWND stik_prereq_btn = nullptr, stik_prereq = nullptr, pair_refresh = nullptr,
         pair_list = nullptr, pair_info = nullptr, pair_export = nullptr,
         stik_guide = nullptr;
    HWND alt_notes = nullptr, alt_prereq_btn = nullptr, alt_prereq = nullptr,
         alt_open = nullptr;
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
HWND make(const char* cls, const char* text, DWORD style, int id) {
    HWND h = CreateWindowExA(0, cls, text, WS_CHILD | style, 0, 0, 10, 10,
                             g->hwnd, (HMENU)(INT_PTR)id, GetModuleHandleA(nullptr), nullptr);
    SendMessageA(h, WM_SETFONT, (WPARAM)g->font, TRUE);
    // Dark scroll bars; unthemed check boxes, because themed ones ignore the text colour.
    if ((style & BS_TYPEMASK) == BS_AUTOCHECKBOX && !lstrcmpiA(cls, "BUTTON")) SetWindowTheme(h, L"", L"");
    else SetWindowTheme(h, L"DarkMode_Explorer", nullptr);
    return h;
}

HWND make_label(const char* text, int id) {
    return make("STATIC", text, SS_LEFT | SS_NOPREFIX, id);
}
HWND make_edit_ro(int id) {
    return make("EDIT", "", WS_BORDER | ES_MULTILINE | ES_READONLY | WS_VSCROLL | ES_AUTOVSCROLL, id);
}
HWND make_listbox(int id) {
    return make("LISTBOX", "", WS_BORDER | LBS_NOTIFY | WS_VSCROLL | LBS_HASSTRINGS, id);
}
HWND make_button(const char* text, int id) {
    return make("BUTTON", text, BS_OWNERDRAW, id);
}

void set_text(HWND h, const std::string& s) { SetWindowTextA(h, s.c_str()); }
std::string get_text(HWND h) {
    int n = GetWindowTextLengthA(h);
    std::string s(n, '\0');
    GetWindowTextA(h, s.data(), n + 1);
    return s;
}
bool checked(HWND h) { return SendMessageA(h, BM_GETCHECK, 0, 0) == BST_CHECKED; }

// -------------------------------------------------------------- owner-draw
void draw_button(DRAWITEMSTRUCT* dis) {
    const int id = (int)dis->CtlID;
    HDC dc = dis->hDC;
    RECT r = dis->rcItem;
    const bool pressed = (dis->itemState & ODS_SELECTED);
    const bool disabled = (dis->itemState & ODS_DISABLED);

    bool primary = (id == IDC_RUN) || (id == IDC_HOME_SETUP && !g->setup_ok);
    bool segment = (id >= IDC_SEG0 && id <= IDC_SEG5);
    bool seg_active = segment && (id - IDC_SEG0 == g->page);

    COLORREF fill = COL_PANEL, txt = COL_TEXT;
    if (primary) { fill = COL_ACCENT; txt = RGB(255, 255, 255); }
    if (seg_active) { fill = COL_ACCENT; txt = RGB(255, 255, 255); }
    if (pressed) fill = RGB(GetRValue(fill) * 8 / 10, GetGValue(fill) * 8 / 10, GetBValue(fill) * 8 / 10);
    if (disabled) { fill = RGB(40, 42, 48); txt = COL_SUBTEXT; }

    HBRUSH b = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, (primary || seg_active) ? fill : COL_BORDER);
    HGDIOBJ ob = SelectObject(dc, b), op = SelectObject(dc, pen);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, 12, 12);
    SelectObject(dc, ob); SelectObject(dc, op);
    DeleteObject(b); DeleteObject(pen);

    char buf[256];
    GetWindowTextA(dis->hwndItem, buf, sizeof(buf));
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, txt);
    HGDIOBJ of = SelectObject(dc, g->font);
    DrawTextA(dc, buf, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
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
                else { MessageBeep(MB_ICONWARNING); SetWindowTextA(st->status, "Phrase does not match. Type it exactly."); }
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
    int w = 480, hgt = 240;
    int x = o.left + ((o.right - o.left) - w) / 2;
    int y = o.top + ((o.bottom - o.top) - hgt) / 2;

    ConfirmState st;
    HWND dlg = CreateWindowExA(WS_EX_DLGMODALFRAME, "likConfirm", "Confirm destructive action",
                               WS_POPUP | WS_CAPTION | WS_SYSMENU, x, y, w, hgt,
                               owner, nullptr, GetModuleHandleA(nullptr), nullptr);
    SetWindowLongPtrA(dlg, GWLP_USERDATA, (LONG_PTR)&st);

    std::string warn = "This will " + action +
        ".\r\nThis is irreversible and erases device data.\r\n\r\n"
        "Type exactly:  " + std::string(CONFIRM_PHRASE);
    HWND lbl = CreateWindowExA(0, "STATIC", warn.c_str(), WS_CHILD | WS_VISIBLE | SS_LEFT,
                               18, 16, w - 40, 86, dlg, nullptr, GetModuleHandleA(nullptr), nullptr);
    st.edit = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                              18, 108, w - 40, 26, dlg, nullptr, GetModuleHandleA(nullptr), nullptr);
    st.status = CreateWindowExA(0, "STATIC", "", WS_CHILD | WS_VISIBLE | SS_LEFT,
                                18, 140, w - 40, 20, dlg, nullptr, GetModuleHandleA(nullptr), nullptr);
    HWND ok = CreateWindowExA(0, "BUTTON", "Proceed", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                              w - 220, 168, 95, 30, dlg, (HMENU)IDOK, GetModuleHandleA(nullptr), nullptr);
    HWND cancel = CreateWindowExA(0, "BUTTON", "Cancel", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                  w - 115, 168, 95, 30, dlg, (HMENU)IDCANCEL, GetModuleHandleA(nullptr), nullptr);
    for (HWND c : {lbl, st.edit, st.status, ok, cancel})
        SendMessageA(c, WM_SETFONT, (WPARAM)g->font, TRUE);

    EnableWindow(owner, FALSE);
    ShowWindow(dlg, SW_SHOW);
    SetFocus(st.edit);
    MSG msg;
    while (!st.done && GetMessageA(&msg, nullptr, 0, 0)) {
        if (msg.hwnd == dlg || IsChild(dlg, msg.hwnd)) {
            if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN) { SendMessageA(dlg, WM_COMMAND, IDOK, 0); continue; }
            if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) { SendMessageA(dlg, WM_COMMAND, IDCANCEL, 0); continue; }
        }
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    EnableWindow(owner, TRUE);
    DestroyWindow(dlg);
    SetForegroundWindow(owner);
    return st.ok;
}

// ----------------------------------------------------------------- content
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

void refresh_workflow_summary() {
    const Workflow* wf = selected_workflow();
    SendMessageA(g->step_list, LB_RESETCONTENT, 0, 0);
    if (!wf) { set_text(g->wf_summary, ""); return; }
    set_text(g->wf_summary, wf->name + "\r\n" + wf->summary + "\r\n(scope: " + wf->device_scope + ")");
    for (const auto& s : wf->steps) {
        std::string label = s.title;
        if (s.destructive) label += "  [destructive]";
        if (s.manual) label += "  [manual]";
        SendMessageA(g->step_list, LB_ADDSTRING, 0, (LPARAM)label.c_str());
    }
}

void refresh_step_detail() {
    const Workflow* wf = selected_workflow();
    const Step* s = selected_step(wf);
    if (!s) { set_text(g->step_detail, ""); EnableWindow(g->run, FALSE); return; }
    std::string info = s->description + "\r\n\r\n";
    if (s->manual) {
        info += "Manual step — perform it on the device / off-tool; nothing is executed here.";
        EnableWindow(g->run, FALSE);
    } else {
        auto br = build_command(*s, g->tools, device_params());
        if (br.ok) {
            info += "Command:\r\n" + build_command_line(br.cmd);
            EnableWindow(g->run, TRUE);
        } else {
            info += "Cannot run yet: " + br.reason;
            EnableWindow(g->run, FALSE);
        }
    }
    set_text(g->step_detail, info);
}

void do_run() {
    const Workflow* wf = selected_workflow();
    const Step* s = selected_step(wf);
    if (!s || g->runner.running()) return;
    auto br = build_command(*s, g->tools, device_params());
    if (!br.ok) { log_append({Stream::System, "cannot run: " + br.reason}); return; }
    if (s->destructive && !confirm_destructive(g->hwnd, s->title)) {
        log_append({Stream::System, "destructive step cancelled by user"});
        return;
    }
    EnableWindow(g->run, FALSE);
    EnableWindow(g->cancel, TRUE);
    g->runner.start(br.cmd,
        [](const LogLine& l) {
            if (g->hwnd) PostMessageA(g->hwnd, WM_APP_LOG, (WPARAM)l.stream, (LPARAM)new std::string(l.text));
        },
        [](int rc) { if (g->hwnd) PostMessageA(g->hwnd, WM_APP_DONE, (WPARAM)rc, 0); });
}

void refresh_tools() {
    std::string t = "Bundled tools dir: " + App::bundled_tools_dir() + "\r\n";
    t += "----------------------------------------\r\n";
    for (const auto& ts : known_tools()) {
        std::string path = g->tools.resolve(ts.key);
        t += (path.empty() ? "[missing] " : "[ ok    ] ");
        t += ts.key;
        t += ts.native_windows ? "  (native)" : "  (needs bridge: MSYS2/WSL2 + usbipd-win)";
        t += "\r\n          " + ts.description + "\r\n";
        if (!path.empty()) t += "          -> " + path + "\r\n";
        t += "\r\n";
    }
    set_text(g->tools_text, t);
}

void refresh_pairing() {
    SendMessageA(g->pair_list, LB_RESETCONTENT, 0, 0);
    g->pairing_paths = list_pairing_records();
    if (g->pairing_paths.empty()) {
        SendMessageA(g->pair_list, LB_ADDSTRING, 0, (LPARAM)"(no pairing records found)");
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
    if (!info.error.empty()) { set_text(g->pair_info, "Error: " + info.error); return; }
    t += "UDID:        " + info.udid + "\r\n";
    t += "HostID:      " + info.host_id + "\r\n";
    t += "SystemBUID:  " + info.system_buid + "\r\n";
    t += "Certificates present: " + std::string(info.has_certificates ? "yes" : "no") + "\r\n";
    t += "Private keys present: " + std::string(info.has_private_keys ? "yes" : "no") +
         "  (never read or displayed)\r\n";
    t += "\r\nSafe (non-secret) keys in record:\r\n";
    for (const auto& k : info.safe_keys) t += "  - " + k + "\r\n";
    set_text(g->pair_info, t);
}

void export_pairing() {
    int i = (int)SendMessageA(g->pair_list, LB_GETCURSEL, 0, 0);
    if (i < 0 || i >= (int)g->pairing_paths.size()) return;
    char file[MAX_PATH] = "device.mobiledevicepairing";
    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g->hwnd;
    ofn.lpstrFilter = "Pairing record\0*.mobiledevicepairing\0All files\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = "mobiledevicepairing";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    if (GetSaveFileNameA(&ofn)) {
        std::string err;
        if (export_pairing_record(g->pairing_paths[i], file, err))
            log_append({Stream::System, std::string("exported pairing record to ") + file});
        else
            log_append({Stream::System, "export failed: " + err});
    }
}

void check_stik_prereqs() {
    auto reqs = check_prerequisites(g->tools);
    std::string t;
    for (const auto& r : reqs)
        t += (r.ok ? "[ ok ] " : "[ !! ] ") + r.name + "\r\n        " + r.detail + "\r\n";
    set_text(g->stik_prereq, t);
}

void browse_ipsw() {
    char file[MAX_PATH] = "";
    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g->hwnd;
    ofn.lpstrFilter = "IPSW firmware\0*.ipsw\0All files\0*.*\0";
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
    ofn.lpstrFilter = "Text\0*.txt\0All files\0*.*\0";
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
            log_append({Stream::System, std::string("log saved to ") + file});
        }
    }
}

void copy_log() {
    std::string all;
    for (const auto& l : g->logbuf) if (line_passes(l)) { all += l.text; all += "\r\n"; }
    if (!OpenClipboard(g->hwnd)) return;
    EmptyClipboard();
    HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, all.size() + 1);
    if (hg) { memcpy(GlobalLock(hg), all.c_str(), all.size() + 1); GlobalUnlock(hg); SetClipboardData(CF_TEXT, hg); }
    CloseClipboard();
}

// ------------------------------------------------- checkm8 / pongoOS / sandcastle
void run_pongo_step(const std::string& key) {
    if (g->runner.running()) { log_append({Stream::System, "a command is already running - cancel it first"}); return; }
    const Step* s = find_step(pongo_steps(), key);
    if (!s) return;
    std::map<std::string, std::string> p = device_params();
    p["PONGOCMD"]   = get_text(g->pongo_cmd);
    p["BOOTIMG"]    = get_text(g->boot_edit);
    p["SANDCASTLE"] = get_text(g->sc_edit);
    auto br = build_command(*s, g->tools, p);
    if (!br.ok) { log_append({Stream::System, "cannot run '" + s->title + "': " + br.reason}); return; }
    log_append({Stream::System, "> " + build_command_line(br.cmd)});
    EnableWindow(g->cancel, TRUE);
    g->runner.start(br.cmd,
        [](const LogLine& l) {
            if (g->hwnd) PostMessageA(g->hwnd, WM_APP_LOG, (WPARAM)l.stream, (LPARAM)new std::string(l.text));
        },
        [](int rc) { if (g->hwnd) PostMessageA(g->hwnd, WM_APP_DONE, (WPARAM)rc, 0); });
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
    auto reqs = check_altstore_prereqs(g->tools);
    std::string t;
    for (const auto& r : reqs)
        t += (r.ok ? "[ ok ] " : "[ !! ] ") + r.name + "\r\n        " + r.detail + "\r\n";
    set_text(g->alt_prereq, t);
}

// AltServer for Windows is a tray app that ignores command-line arguments, so the
// user picks the .ipa and signs in there; no Apple ID data passes through here.
void open_altserver() {
    std::string exe = g->tools.resolve("altserver");
    if (exe.empty()) { log_append({Stream::System, "AltServer.exe not found - see Check prerequisites"}); return; }
    auto rc = (INT_PTR)ShellExecuteA(g->hwnd, "open", exe.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if (rc <= 32) { log_append({Stream::System, "could not open AltServer (error " + std::to_string(rc) + ")"}); return; }
    log_append({Stream::System, "AltServer opened - hold Shift, click its icon next to the clock and choose Sideload .ipa"});
}

// -------------------------------------------------------------- start page
void set_text_if_changed(HWND h, const std::string& s) {
    if (get_text(h) != s) set_text(h, s);
}

void refresh_home() {
    DeviceSummary s = summarize_device(g->device);
    set_text_if_changed(g->home_title, s.title);
    set_text_if_changed(g->home_hint, s.hint);

    std::string t;
    bool ok = true;
    for (const auto& r : check_setup(g->tools)) {
        t += r.name + ": " + (r.ok ? "installed" : "missing") + "\r\n";
        ok = ok && r.ok;
    }
    set_text_if_changed(g->home_status, t);
    g->setup_ok = ok;
    set_text_if_changed(g->home_setup, g->setup_running ? "Setup is running..."
                                       : ok             ? "Run setup again"
                                                        : "Set up everything");
    EnableWindow(g->home_setup, !g->setup_running);
}

// Runs the installer's script with admin rights; it has its own progress window.
void run_setup() {
    std::string tools_dir = App::bundled_tools_dir();
    std::string script = tools_dir.substr(0, tools_dir.size() - 5) + "install-deps.ps1";
    if (GetFileAttributesA(script.c_str()) == INVALID_FILE_ATTRIBUTES) {
        MessageBoxA(g->hwnd, "install-deps.ps1 is missing next to this app. Please install the kit again with the installer.",
                    "Setup", MB_ICONWARNING);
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
        log_append({Stream::System, "setup was not started (error " + std::to_string(GetLastError()) + ")"});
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
    for (HWND h : g->log_ctrls) ShowWindow(h, p == PAGE_HOME ? SW_HIDE : SW_SHOW);
    for (int i = 0; i < PAGE_COUNT; ++i)
        for (HWND h : g->page_ctrls[i]) ShowWindow(h, i == p ? SW_SHOW : SW_HIDE);
    for (int i = 0; i < PAGE_COUNT; ++i) InvalidateRect(g->seg[i], nullptr, TRUE);
}

void go_home_action(const HomeAction& a) {
    if (a.workflow) {
        for (size_t i = 0; i < workflows().size(); ++i)
            if (workflows()[i].key == a.workflow) SendMessageA(g->wf_list, LB_SETCURSEL, i, 0);
        refresh_workflow_summary();
        SendMessageA(g->step_list, LB_SETCURSEL, a.step, 0);
        refresh_step_detail();
    }
    show_page(a.page);
    if (a.page == 3) check_alt_prereqs();
}

void layout() {
    RECT rc; GetClientRect(g->hwnd, &rc);
    int W = rc.right, H = rc.bottom;
    int pad = 16;
    int header_h = 104;
    int seg_y = header_h + 12;
    int seg_h = 32;
    int content_top = seg_y + seg_h + 12;
    int log_h = 210;
    int log_top = H - log_h - pad;
    int content_bottom = log_top - 10;

    int cx = pad, cw = W - 2 * pad;
    int seg_w = (cw - (PAGE_COUNT - 1) * 8) / PAGE_COUNT;
    for (int i = 0; i < PAGE_COUNT; ++i) {
        int slot = (i + 1) % PAGE_COUNT;  // the start page comes first
        MoveWindow(g->seg[i], pad + slot * (seg_w + 8), seg_y, seg_w, seg_h, TRUE);
    }
    // start page (no log console, so it may use the full height)
    {
        int y = content_top + 10;
        MoveWindow(g->home_title, cx, y, cw, 34, TRUE); y += 38;
        MoveWindow(g->home_hint, cx, y, cw, 24, TRUE); y += 48;
        MoveWindow(g->home_ask, cx, y, cw, 22, TRUE); y += 30;
        int bw = (cw - 24) / 3, bh = 56;
        for (int i = 0; i < HOME_ACTION_COUNT; ++i)
            MoveWindow(g->home_go[i], cx + (i % 3) * (bw + 12), y + (i / 3) * (bh + 12), bw, bh, TRUE);
        y += 2 * (bh + 12) + 20;
        MoveWindow(g->home_setup_head, cx, y, cw, 22, TRUE); y += 30;
        MoveWindow(g->home_status, cx, y, 2 * bw + 12, 88, TRUE);
        MoveWindow(g->home_setup, cx + 2 * (bw + 12), y, bw, 40, TRUE);
    }
    // page 0
    int listw = 300;
    MoveWindow(g->wf_list, cx, content_top, listw, content_bottom - content_top, TRUE);
    int rx = cx + listw + 12, rw = cw - listw - 12;
    MoveWindow(g->wf_summary, rx, content_top, rw, 72, TRUE);
    int sly = content_top + 80;
    MoveWindow(g->step_list, rx, sly, rw, 120, TRUE);
    int py = sly + 128;
    MoveWindow(g->param_edit, rx, py, rw - 190, 26, TRUE);
    MoveWindow(g->browse, rx + rw - 180, py, 86, 26, TRUE);
    MoveWindow(g->run, rx + rw - 88, py, 88, 26, TRUE);
    MoveWindow(g->step_detail, rx, py + 34, rw, content_bottom - (py + 34), TRUE);
    MoveWindow(g->cancel, cx, content_bottom - 28, 120, 26, TRUE);
    // page 1 - checkm8 / pongoOS / Project Sandcastle
    {
        int y = content_top;
        MoveWindow(g->cm8_notes, cx, y, cw, 104, TRUE); y += 114;
        MoveWindow(g->cm8_pwn, cx, y, 230, 30, TRUE);
        MoveWindow(g->cm8_pwn2, cx + 238, y, 230, 30, TRUE); y += 42;
        MoveWindow(g->pongo_cmd, cx, y + 2, cw - 200, 26, TRUE);
        MoveWindow(g->pongo_send, cx + cw - 190, y, 190, 30, TRUE); y += 42;
        MoveWindow(g->boot_pick, cx, y, 380, 30, TRUE);
        MoveWindow(g->boot_edit, cx + 390, y + 2, cw - 390 - 150, 26, TRUE);
        MoveWindow(g->boot_run, cx + cw - 140, y, 140, 30, TRUE); y += 42;
        MoveWindow(g->sc_pick, cx, y, 300, 30, TRUE);
        MoveWindow(g->sc_edit, cx + 310, y + 2, cw - 310 - 150, 26, TRUE);
        MoveWindow(g->sc_run, cx + cw - 140, y, 140, 30, TRUE);
    }
    // page 2 - StikDebug
    int halfw = (cw - 12) / 2;
    MoveWindow(g->stik_prereq_btn, cx, content_top, 180, 28, TRUE);
    MoveWindow(g->stik_prereq, cx, content_top + 34, halfw, 150, TRUE);
    MoveWindow(g->stik_guide, cx, content_top + 192, halfw, content_bottom - (content_top + 192), TRUE);
    int px = cx + halfw + 12;
    MoveWindow(g->pair_refresh, px, content_top, 180, 28, TRUE);
    MoveWindow(g->pair_export, px + 188, content_top, 160, 28, TRUE);
    MoveWindow(g->pair_list, px, content_top + 34, halfw, 120, TRUE);
    MoveWindow(g->pair_info, px, content_top + 160, halfw, content_bottom - (content_top + 160), TRUE);
    // page 3 - AltStore sideloading (the prereq box flexes to fill the gap)
    {
        int y = content_top;
        MoveWindow(g->alt_notes, cx, y, cw, 110, TRUE); y += 120;
        MoveWindow(g->alt_prereq_btn, cx, y, 180, 28, TRUE);
        MoveWindow(g->alt_open, cx + 190, y, 180, 28, TRUE); y += 34;
        MoveWindow(g->alt_prereq, cx, y, cw, content_bottom - y, TRUE);
    }
    // page 4 - Tools & Environment
    MoveWindow(g->tools_rescan, cx, content_top, 140, 28, TRUE);
    MoveWindow(g->tools_text, cx, content_top + 34, cw, content_bottom - (content_top + 34), TRUE);

    // log console (always visible)
    int lx = pad;
    MoveWindow(g->log_filter, lx, log_top, 240, 24, TRUE);
    MoveWindow(g->chk_out, lx + 250, log_top, 90, 24, TRUE);
    MoveWindow(g->chk_err, lx + 345, log_top, 90, 24, TRUE);
    MoveWindow(g->chk_sys, lx + 440, log_top, 90, 24, TRUE);
    MoveWindow(g->log_copy, W - pad - 270, log_top, 84, 24, TRUE);
    MoveWindow(g->log_save, W - pad - 180, log_top, 84, 24, TRUE);
    MoveWindow(g->log_clear, W - pad - 90, log_top, 84, 24, TRUE);
    MoveWindow(g->log_edit, lx, log_top + 30, W - 2 * pad, log_h - 30, TRUE);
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
    RECT tr = {18, 16, 700, 46};
    DrawTextA(dc, "Legacy iOS Kit - Windows", -1, &tr, DT_LEFT | DT_SINGLELINE);
    SelectObject(dc, g->font);
    SetTextColor(dc, COL_SUBTEXT);
    RECT sr = {18, 50, 700, 70};
    DrawTextA(dc, "Back up, restore and sideload iPhone and iPad from Windows", -1, &sr, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);

    // device badge + fields (right side)
    const DeviceState& d = g->device;
    std::string badge = mode_name(d.mode);
    COLORREF bc = mode_color(d.mode);
    SIZE sz; SelectObject(dc, g->font_badge);
    GetTextExtentPoint32A(dc, badge.c_str(), (int)badge.size(), &sz);
    int bw = sz.cx + 28, bh = 26;
    int bx = rc.right - 18 - bw, by = 20;
    HBRUSH fb = CreateSolidBrush(bc); HPEN fp = CreatePen(PS_SOLID, 1, bc);
    HGDIOBJ ob = SelectObject(dc, fb), op = SelectObject(dc, fp);
    RoundRect(dc, bx, by, bx + bw, by + bh, bh, bh);
    SelectObject(dc, ob); SelectObject(dc, op); DeleteObject(fb); DeleteObject(fp);
    SetTextColor(dc, RGB(10, 12, 14));
    RECT brc = {bx, by, bx + bw, by + bh};
    DrawTextA(dc, badge.c_str(), -1, &brc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    SelectObject(dc, g->font);
    SetTextColor(dc, COL_SUBTEXT);
    std::string fields;
    if (!d.model.empty()) fields += d.model + "   ";
    if (!d.ios_version.empty()) fields += "iOS " + d.ios_version + "   ";
    if (!d.ecid.empty()) fields += "ECID " + d.ecid + "   ";
    if (fields.empty() && d.mode == Mode::Disconnected) fields = "No Apple device detected on USB";
    RECT fr = {18, 74, rc.right - 18, 96};
    DrawTextA(dc, fields.c_str(), -1, &fr, DT_RIGHT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(dc, of);
}

// ----------------------------------------------------------------- creation
void create_controls() {
    g->seg[0] = make_button("Restore / DFU", IDC_SEG0);
    g->seg[1] = make_button("checkm8 / pongoOS", IDC_SEG1);
    g->seg[2] = make_button("StikDebug (JIT)", IDC_SEG2);
    g->seg[3] = make_button("AltStore", IDC_SEG3);
    g->seg[4] = make_button("Tools & Environment", IDC_SEG4);
    g->seg[PAGE_HOME] = make_button("Start", IDC_SEG5);
    for (HWND h : g->seg) ShowWindow(h, SW_SHOW);

    // start page
    g->home_title = make_label("", IDC_HOME_TITLE);
    g->home_hint = make_label("", IDC_HOME_HINT);
    g->home_ask = make_label("What do you want to do?", IDC_HOME_ASK);
    g->home_setup_head = make_label("Setup", IDC_HOME_SETUP_HEAD);
    g->home_status = make_label("", IDC_HOME_STATUS);
    g->home_setup = make_button("Set up everything", IDC_HOME_SETUP);
    SendMessageA(g->home_title, WM_SETFONT, (WPARAM)g->font_title, TRUE);
    for (HWND h : {g->home_ask, g->home_setup_head}) SendMessageA(h, WM_SETFONT, (WPARAM)g->font_badge, TRUE);
    g->page_ctrls[PAGE_HOME] = {g->home_title, g->home_hint, g->home_ask, g->home_setup_head,
                                g->home_status, g->home_setup};
    for (int i = 0; i < HOME_ACTION_COUNT; ++i) {
        g->home_go[i] = make_button(HOME_ACTIONS[i].label, IDC_HOME_GO0 + i);
        g->page_ctrls[PAGE_HOME].push_back(g->home_go[i]);
    }

    // page 0
    g->wf_list = make_listbox(IDC_WF_LIST);
    g->wf_summary = make_edit_ro(IDC_WF_SUMMARY);
    g->step_list = make_listbox(IDC_STEP_LIST);
    g->param_edit = make("EDIT", "", WS_BORDER | ES_AUTOHSCROLL, IDC_PARAM_EDIT);
    g->browse = make_button("Browse IPSW", IDC_BROWSE);
    g->run = make_button("Run step", IDC_RUN);
    g->cancel = make_button("Cancel running", IDC_CANCEL_RUN);
    g->step_detail = make_edit_ro(IDC_STEP_DETAIL);
    g->page_ctrls[0] = {g->wf_list, g->wf_summary, g->step_list, g->param_edit,
                        g->browse, g->run, g->cancel, g->step_detail};
    for (const auto& wf : workflows())
        SendMessageA(g->wf_list, LB_ADDSTRING, 0, (LPARAM)wf.name.c_str());

    // page 1 - checkm8 / pongoOS / Project Sandcastle
    g->cm8_notes = make_edit_ro(IDC_CM8_NOTES);
    set_text(g->cm8_notes,
        "checkm8 covers A7-A11 (iPhone 5s through iPhone X; e.g. iPhone 6/6s and iPhone 7). "
        "On A9-A11 this is the iOS 15.x rootful context. Put the device in DFU first - the "
        "Restore / DFU tab explains the button combo.\r\n"
        "On Windows the exploit and pongoOS talk to the device over USB, which needs a bridge: "
        "WSL2 + usbipd-win, or MSYS2/MinGW. Nothing here fakes exploit success or device state - "
        "each button runs a real tool and streams its output to the log below.");
    g->cm8_pwn  = make_button("Enter pwned DFU (checkm8)", IDC_CM8_PWN);
    g->cm8_pwn2 = make_button("checkm8 via ipwndfu", IDC_CM8_PWN2);
    g->pongo_cmd = make("EDIT", "", WS_BORDER | ES_AUTOHSCROLL, IDC_PONGO_CMD);
    SendMessageA(g->pongo_cmd, EM_SETCUEBANNER, TRUE, (LPARAM)L"pongoOS command, e.g. sep auto");
    g->pongo_send = make_button("Send pongoOS command", IDC_PONGO_SEND);
    g->boot_pick = make_button("Click here and go to your file you want to boot", IDC_BOOT_PICK);
    g->boot_edit = make("EDIT", "", WS_BORDER | ES_AUTOHSCROLL | ES_READONLY, IDC_BOOT_EDIT);
    SendMessageA(g->boot_edit, EM_SETCUEBANNER, TRUE, (LPARAM)L"no boot image selected");
    g->boot_run = make_button("Boot image", IDC_BOOT_RUN);
    g->sc_pick = make_button("Load Project Sandcastle image...", IDC_SC_PICK);
    g->sc_edit = make("EDIT", "", WS_BORDER | ES_AUTOHSCROLL | ES_READONLY, IDC_SC_EDIT);
    SendMessageA(g->sc_edit, EM_SETCUEBANNER, TRUE, (LPARAM)L"no Sandcastle image selected");
    g->sc_run = make_button("Boot Sandcastle", IDC_SC_RUN);
    g->page_ctrls[1] = {g->cm8_notes, g->cm8_pwn, g->cm8_pwn2, g->pongo_cmd, g->pongo_send,
                        g->boot_pick, g->boot_edit, g->boot_run, g->sc_pick, g->sc_edit, g->sc_run};

    // page 2 - StikDebug
    g->stik_prereq_btn = make_button("Check prerequisites", IDC_STIK_PREREQ_BTN);
    g->stik_prereq = make_edit_ro(IDC_STIK_PREREQ);
    g->stik_guide = make_edit_ro(IDC_STIK_PREREQ + 100);
    g->pair_refresh = make_button("Refresh pairing records", IDC_PAIR_REFRESH);
    g->pair_export = make_button("Export selected...", IDC_PAIR_EXPORT);
    g->pair_list = make_listbox(IDC_PAIR_LIST);
    g->pair_info = make_edit_ro(IDC_PAIR_INFO);
    set_text(g->stik_guide, STIK_GUIDANCE);
    g->page_ctrls[2] = {g->stik_prereq_btn, g->stik_prereq, g->stik_guide,
                        g->pair_refresh, g->pair_export, g->pair_list, g->pair_info};

    // page 3 - AltStore sideloading
    g->alt_notes = make_edit_ro(IDC_ALT_NOTES);
    set_text(g->alt_notes, ALTSTORE_GUIDANCE);
    g->alt_prereq_btn = make_button("Check prerequisites", IDC_ALT_PREREQ_BTN);
    g->alt_prereq = make_edit_ro(IDC_ALT_PREREQ);
    g->alt_open = make_button("Open AltServer", IDC_ALT_OPEN);
    g->page_ctrls[3] = {g->alt_notes, g->alt_prereq_btn, g->alt_prereq, g->alt_open};

    // page 4 - Tools & Environment
    g->tools_rescan = make_button("Re-scan tools", IDC_TOOLS_RESCAN);
    g->tools_text = make_edit_ro(IDC_TOOLS_TEXT);
    g->page_ctrls[4] = {g->tools_rescan, g->tools_text};

    // log console
    g->log_filter = make("EDIT", "", WS_BORDER | ES_AUTOHSCROLL, IDC_LOG_FILTER);
    SendMessageA(g->log_filter, EM_SETCUEBANNER, TRUE, (LPARAM)L"filter log...");
    g->chk_out = make("BUTTON", "stdout", BS_AUTOCHECKBOX, IDC_CHK_OUT);
    g->chk_err = make("BUTTON", "stderr", BS_AUTOCHECKBOX, IDC_CHK_ERR);
    g->chk_sys = make("BUTTON", "system", BS_AUTOCHECKBOX, IDC_CHK_SYS);
    for (HWND h : {g->chk_out, g->chk_err, g->chk_sys}) SendMessageA(h, BM_SETCHECK, BST_CHECKED, 0);
    g->log_copy = make_button("Copy", IDC_LOG_COPY);
    g->log_save = make_button("Save...", IDC_LOG_SAVE);
    g->log_clear = make_button("Clear", IDC_LOG_CLEAR);
    g->log_edit = make("EDIT", "", WS_BORDER | ES_MULTILINE | ES_READONLY | WS_VSCROLL | WS_HSCROLL, IDC_LOG_EDIT);
    SendMessageA(g->log_edit, WM_SETFONT, (WPARAM)g->font_mono, TRUE);
    g->log_ctrls = {g->log_filter, g->chk_out, g->chk_err, g->chk_sys, g->log_copy, g->log_save, g->log_clear, g->log_edit};

    EnableWindow(g->run, FALSE);
    EnableWindow(g->cancel, FALSE);
    refresh_tools();
    log_append({Stream::System, "ready"});
    refresh_home();
    show_page(PAGE_HOME);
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
            mmi->ptMinTrackSize.y = 680;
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
            if (id < IDC_HOME_TITLE || id > IDC_HOME_STATUS) return set_ctl_colors((HDC)w, false);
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
            log_append({Stream::System, "[step finished, exit code " + std::to_string((int)w) + "]"});
            EnableWindow(g->cancel, FALSE);
            refresh_step_detail();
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
            log_append({Stream::System, w == 0 ? "setup finished" : "setup finished with errors"});
            refresh_home();
            refresh_tools();
            return 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(w), code = HIWORD(w);
            if (id >= IDC_HOME_GO0 && id < IDC_HOME_GO0 + HOME_ACTION_COUNT) {
                go_home_action(HOME_ACTIONS[id - IDC_HOME_GO0]);
                return 0;
            }
            switch (id) {
                case IDC_SEG0: show_page(0); return 0;
                case IDC_SEG1: show_page(1); return 0;
                case IDC_SEG2: show_page(2); return 0;
                case IDC_SEG3: show_page(3); return 0;
                case IDC_SEG4: show_page(4); return 0;
                case IDC_SEG5: refresh_home(); show_page(PAGE_HOME); return 0;
                case IDC_HOME_SETUP: run_setup(); return 0;
                case IDC_ALT_PREREQ_BTN: check_alt_prereqs(); return 0;
                case IDC_ALT_OPEN: open_altserver(); return 0;
                case IDC_CM8_PWN: run_pongo_step("pwn"); return 0;
                case IDC_CM8_PWN2: run_pongo_step("pwn_ipwndfu"); return 0;
                case IDC_PONGO_SEND: run_pongo_step("pongocmd"); return 0;
                case IDC_BOOT_PICK: browse_into(g->boot_edit, "Boot images / payloads\0*.img4;*.im4p;*.bin;*.macho;*.raw\0All files\0*.*\0"); return 0;
                case IDC_BOOT_RUN: run_pongo_step("bootimg"); return 0;
                case IDC_SC_PICK: browse_into(g->sc_edit, "Sandcastle images\0*.img4;*.img;*.ipsw;*.dmg\0All files\0*.*\0"); return 0;
                case IDC_SC_RUN: run_pongo_step("sandcastle"); return 0;
                case IDC_WF_LIST: if (code == LBN_SELCHANGE) { refresh_workflow_summary(); refresh_step_detail(); } return 0;
                case IDC_STEP_LIST: if (code == LBN_SELCHANGE) refresh_step_detail(); return 0;
                case IDC_PARAM_EDIT: if (code == EN_CHANGE) refresh_step_detail(); return 0;
                case IDC_BROWSE: browse_ipsw(); return 0;
                case IDC_RUN: do_run(); return 0;
                case IDC_CANCEL_RUN: g->runner.cancel(); return 0;
                case IDC_STIK_PREREQ_BTN: check_stik_prereqs(); return 0;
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

    App app;
    g = &app;
    g->font       = CreateFontA(-15, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
    g->font_title = CreateFontA(-24, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI Semibold");
    g->font_mono  = CreateFontA(-14, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Consolas");
    g->font_badge = CreateFontA(-14, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI Semibold");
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
                                WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1060, 760,
                                nullptr, nullptr, hInstance, nullptr);
    if (!hwnd) return 1;
    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageA(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    DeleteObject(g->font); DeleteObject(g->font_title); DeleteObject(g->font_mono); DeleteObject(g->font_badge);
    DeleteObject(g->br_bg); DeleteObject(g->br_panel); DeleteObject(g->br_header);
    g = nullptr;
    return (int)msg.wParam;
}

}  // namespace lik
