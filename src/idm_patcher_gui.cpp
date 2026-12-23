// idm_patcher_gui.cpp - native Win32 GUI front-end for the IDM 6.43.21.8 patch.
// Single translation unit, C++20, static CRT, no Python/.NET.
//
// Build:
//   cl /nologo /std:c++20 /O2 /MT /EHsc /DUNICODE /D_UNICODE /W3 /utf-8 /Brepro ^
//      idm_patcher_gui.cpp /Fe:idm_patcher_gui.exe ^
//      user32.lib gdi32.lib advapi32.lib shell32.lib comctl32.lib comdlg32.lib bcrypt.lib
//
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <bcrypt.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "bcrypt.lib")
#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace fs = std::filesystem;

namespace {

constexpr const wchar_t* kAppTitle = L"IDM Patch Studio";
constexpr const wchar_t* kVersion = L"1.2.0";
constexpr const wchar_t* kSourceSha = L"b5d1156cf5c2503bc87fc8a43a9ba9d87adb21fe7e00d4fd0839fed14f0601b2";
constexpr const wchar_t* kPatchedSha = L"613679ccfc348176d7de243d7ef05ac7a90edf92853033a59e2a7ecdfe54aa96";
constexpr const wchar_t* kDefaultInstall = L"C:\\Program Files (x86)\\Internet Download Manager";
constexpr const wchar_t* kMainKey = L"Software\\DownloadManager";

enum : int {
    ID_TITLE = 1001, ID_SUBTITLE,
    ID_SEC_STATUS, ID_SEC_IDENTITY, ID_SEC_ACTIONS, ID_SEC_LOG,
    ID_CAP_ORIG, ID_VAL_ORIG, ID_CAP_RUNTIME, ID_VAL_RUNTIME, ID_CAP_PROCESS, ID_VAL_PROCESS,
    ID_CAP_LICENSE, ID_VAL_LICENSE, ID_CAP_SNAPSHOT, ID_VAL_SNAPSHOT, ID_CAP_HELPER, ID_VAL_HELPER,
    ID_LBL_FIRST, ID_LBL_LAST, ID_LBL_EMAIL, ID_LBL_SERIAL,
    ID_EDIT_FIRST, ID_EDIT_LAST, ID_EDIT_EMAIL, ID_EDIT_SERIAL, ID_HINT_IDENTITY,
    ID_BTN_START = 2001, ID_BTN_STOP, ID_BTN_ACTIVATE, ID_BTN_DEPLOY,
    ID_BTN_REBUILD, ID_BTN_INSTALL, ID_BTN_RESTORE, ID_BTN_VERIFY,
    ID_BTN_OPEN_RUNTIME, ID_BTN_OPEN_REPO, ID_BTN_SAVE_LOG, ID_BTN_COPY_LOG,
    ID_LOG = 3001, ID_BOTTOM_STATUS,
    ID_ACT_START = 4001, ID_ACT_STOP, ID_ACT_ACTIVATE, ID_ACT_DEPLOY,
    ID_ACT_REBUILD, ID_ACT_INSTALL, ID_ACT_RESTORE, ID_ACT_VERIFY
};

constexpr UINT WM_APP_LOG = WM_APP + 1;
constexpr UINT WM_APP_DONE = WM_APP + 2;

const int kActionButtons[] = {
    ID_BTN_START, ID_BTN_STOP, ID_BTN_ACTIVATE, ID_BTN_DEPLOY,
    ID_BTN_REBUILD, ID_BTN_INSTALL, ID_BTN_RESTORE, ID_BTN_VERIFY,
    ID_BTN_OPEN_RUNTIME, ID_BTN_OPEN_REPO, ID_BTN_SAVE_LOG, ID_BTN_COPY_LOG,
};

const COLORREF kBodyColor = RGB(244, 247, 251);
const COLORREF kCardColor = RGB(255, 255, 255);
const COLORREF kHeaderColor = RGB(15, 23, 42);
const COLORREF kAccentColor = RGB(37, 99, 235);
const COLORREF kTextColor = RGB(15, 23, 42);
const COLORREF kMutedColor = RGB(100, 116, 139);
const COLORREF kBorderColor = RGB(219, 226, 236);
const COLORREF kGoodColor = RGB(21, 128, 61);
const COLORREF kWarnColor = RGB(180, 83, 9);
const COLORREF kBadColor = RGB(185, 28, 28);
const COLORREF kLogBg = RGB(15, 23, 42);
const COLORREF kLogText = RGB(226, 232, 240);

HINSTANCE g_inst = nullptr;
HWND g_hwnd = nullptr;
HICON g_icon = nullptr;
double g_scale = 1.0;
HBRUSH g_body_brush = nullptr, g_card_brush = nullptr, g_header_brush = nullptr, g_log_brush = nullptr;
HFONT g_font_title = nullptr, g_font_sub = nullptr, g_font_section = nullptr;
HFONT g_font_caption = nullptr, g_font_value = nullptr, g_font_edit = nullptr;
HFONT g_font_button = nullptr, g_font_primary = nullptr, g_font_log = nullptr, g_font_small = nullptr;

std::wstring g_tool_dir, g_cli, g_runtime_dir, g_runtime_exe, g_state_path, g_install_dir, g_repo_dir;
std::map<int, COLORREF> g_value_colors;
std::atomic<bool> g_busy{false};
int g_pending_action = 0;

int S(int v) { return static_cast<int>(std::lround(v * g_scale)); }

std::wstring to_utf8_wide(const std::string& bytes) {
    if (bytes.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(),
                                static_cast<int>(bytes.size()), nullptr, 0);
    UINT cp = CP_UTF8;
    if (n <= 0) { cp = CP_ACP; n = MultiByteToWideChar(cp, 0, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0); }
    if (n <= 0) return {};
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(cp, 0, bytes.data(), static_cast<int>(bytes.size()), w.data(), n);
    return w;
}

std::string to_utf8_bytes(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring normalize_crlf(const std::wstring& in) {
    std::wstring out;
    out.reserve(in.size() + in.size() / 8);
    for (size_t i = 0; i < in.size(); ++i) {
        wchar_t c = in[i];
        if (c == L'\r') {
            if (i + 1 < in.size() && in[i + 1] == L'\n') ++i;
            out += L"\r\n";
        } else if (c == L'\n') out += L"\r\n";
        else if (c != L'\0') out.push_back(c);
    }
    return out;
}

std::wstring trim_ws(const std::wstring& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == L' ' || s[a] == L'\t' || s[a] == L'\r' || s[a] == L'\n')) ++a;
    while (b > a && (s[b - 1] == L' ' || s[b - 1] == L'\t' || s[b - 1] == L'\r' || s[b - 1] == L'\n')) --b;
    return s.substr(a, b - a);
}

std::wstring get_text(int id) {
    HWND h = GetDlgItem(g_hwnd, id);
    int n = GetWindowTextLengthW(h);
    std::wstring s(static_cast<size_t>(n) + 1, L'\0');
    GetWindowTextW(h, s.data(), n + 1);
    s.resize(static_cast<size_t>(n));
    return s;
}

void append_log(const std::wstring& text) {
    if (!g_hwnd) return;
    HWND h = GetDlgItem(g_hwnd, ID_LOG);
    std::wstring t = normalize_crlf(text);
    int len = GetWindowTextLengthW(h);
    SendMessageW(h, EM_SETSEL, static_cast<WPARAM>(len), static_cast<LPARAM>(len));
    std::wstring* mutable_text = &t;
    SendMessageW(h, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(mutable_text->c_str()));
    SendMessageW(h, EM_SCROLLCARET, 0, 0);
}

std::wstring now_stamp() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t buf[32];
    swprintf_s(buf, L"%02u:%02u:%02u", st.wHour, st.wMinute, st.wSecond);
    return buf;
}

std::wstring lower_w(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
    return s;
}

std::wstring exe_dir() {
    std::vector<wchar_t> buf(32768);
    DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
    return fs::path(std::wstring(buf.data(), n)).parent_path().wstring();
}

std::wstring local_appdata() {
    std::vector<wchar_t> buf(32768);
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf.data(), static_cast<DWORD>(buf.size()));
    if (!n || n >= buf.size()) return L"";
    return std::wstring(buf.data(), n);
}

bool file_exists(const std::wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring format_winerr(DWORD err) {
    wchar_t* buf = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                       FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, err, 0,
                   reinterpret_cast<LPWSTR>(&buf), 0, nullptr);
    std::wstring s = buf ? buf : L"unknown error";
    if (buf) LocalFree(buf);
    while (!s.empty() && (s.back() == L'\r' || s.back() == L'\n' || s.back() == L' ')) s.pop_back();
    return s;
}

std::wstring sha256_of(const std::wstring& path) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    auto cleanup = [&]() {
        if (hash) BCryptDestroyHash(hash);
        if (alg) BCryptCloseAlgorithmProvider(alg, 0);
        hash = nullptr; alg = nullptr;
    };
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) return L"";
    DWORD obj_len = 0, cb = 0, hash_len = 0;
    if (BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&obj_len), sizeof(obj_len), &cb, 0) < 0 ||
        BCryptGetProperty(alg, BCRYPT_HASH_LENGTH, reinterpret_cast<PUCHAR>(&hash_len), sizeof(hash_len), &cb, 0) < 0) {
        cleanup(); return L"";
    }
    std::vector<UCHAR> obj(obj_len), digest(hash_len);
    if (BCryptCreateHash(alg, &hash, obj.data(), static_cast<ULONG>(obj.size()), nullptr, 0, 0) < 0) {
        cleanup(); return L"";
    }
    std::ifstream f(fs::path(path), std::ios::binary);
    if (!f) { cleanup(); return L""; }
    std::vector<char> buf(1 << 20);
    while (f) {
        f.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        std::streamsize got = f.gcount();
        if (got > 0 && BCryptHashData(hash, reinterpret_cast<PUCHAR>(buf.data()), static_cast<ULONG>(got), 0) < 0) {
            cleanup(); return L"";
        }
    }
    if (!f.eof()) { cleanup(); return L""; }
    if (BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) < 0) {
        cleanup(); return L"";
    }
    cleanup();
    static const wchar_t* digits = L"0123456789abcdef";
    std::wstring out;
    out.reserve(digest.size() * 2);
    for (UCHAR b : digest) { out.push_back(digits[b >> 4]); out.push_back(digits[b & 0xF]); }
    return out;
}

std::wstring read_hkcu_sz(const wchar_t* name) {
    HKEY k = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kMainKey, 0, KEY_READ, &k) != ERROR_SUCCESS) return L"";
    DWORD type = 0, cb = 0;
    std::wstring result;
    if (RegQueryValueExW(k, name, nullptr, &type, nullptr, &cb) == ERROR_SUCCESS &&
        (type == REG_SZ || type == REG_EXPAND_SZ) && cb > 0) {
        std::vector<BYTE> data(cb + sizeof(wchar_t), 0);
        if (RegQueryValueExW(k, name, nullptr, &type, data.data(), &cb) == ERROR_SUCCESS) {
            result.assign(reinterpret_cast<const wchar_t*>(data.data()));
            while (!result.empty() && result.back() == L'\0') result.pop_back();
        }
    }
    RegCloseKey(k);
    return result;
}

bool is_admin() {
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return false;
    TOKEN_ELEVATION elev{};
    DWORD cb = 0;
    BOOL ok = GetTokenInformation(tok, TokenElevation, &elev, sizeof(elev), &cb);
    CloseHandle(tok);
    return ok && elev.TokenIsElevated;
}

void collect_idman_processes(DWORD& patched_pid, DWORD& other_pid) {
    patched_pid = 0; other_pid = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    BOOL ok = Process32FirstW(snap, &pe);
    while (ok) {
        if (_wcsicmp(pe.szExeFile, L"IDMan.exe") == 0) {
            HANDLE hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
            std::wstring path;
            if (hp) {
                std::vector<wchar_t> buf(32768);
                DWORD n = static_cast<DWORD>(buf.size());
                if (QueryFullProcessImageNameW(hp, 0, buf.data(), &n)) path.assign(buf.data(), n);
                CloseHandle(hp);
            }
            if (!path.empty() && _wcsicmp(path.c_str(), g_runtime_exe.c_str()) == 0) patched_pid = pe.th32ProcessID;
            else other_pid = pe.th32ProcessID;
        }
        ok = Process32NextW(snap, &pe);
    }
    CloseHandle(snap);
}

void set_value(int id, const std::wstring& text, COLORREF color) {
    g_value_colors[id] = color;
    SetDlgItemTextW(g_hwnd, id, text.c_str());
    InvalidateRect(GetDlgItem(g_hwnd, id), nullptr, TRUE);
}

void refresh_status() {
    if (!g_hwnd) return;
    // Original installation
    std::wstring orig = std::wstring(kDefaultInstall) + L"\\IDMan.exe";
    if (!file_exists(orig)) set_value(ID_VAL_ORIG, L"Not installed at default path", kWarnColor);
    else {
        std::wstring h = sha256_of(orig);
        if (h == kSourceSha) set_value(ID_VAL_ORIG, L"Present  \u2022  untouched original verified", kGoodColor);
        else if (h == kPatchedSha) set_value(ID_VAL_ORIG, L"Installed copy is already patched", kGoodColor);
        else set_value(ID_VAL_ORIG, L"Different binary / unsupported build", kBadColor);
    }
    // Portable runtime
    if (!file_exists(g_runtime_exe)) set_value(ID_VAL_RUNTIME, L"Not deployed yet", kWarnColor);
    else {
        std::wstring h = sha256_of(g_runtime_exe);
        if (h == kPatchedSha) set_value(ID_VAL_RUNTIME, L"Deployed  \u2022  patched build verified", kGoodColor);
        else set_value(ID_VAL_RUNTIME, L"Present but hash mismatch", kBadColor);
    }
    // Process
    DWORD pp = 0, op = 0;
    collect_idman_processes(pp, op);
    if (pp) set_value(ID_VAL_PROCESS, L"Running  \u2022  patched PID " + std::to_wstring(pp), kGoodColor);
    else if (op) set_value(ID_VAL_PROCESS, L"Original IDM is running  \u2022  PID " + std::to_wstring(op), kWarnColor);
    else set_value(ID_VAL_PROCESS, L"Stopped", kMutedColor);
    // Registry license
    std::wstring ver = read_hkcu_sz(L"idmvers");
    std::wstring fn = read_hkcu_sz(L"FName"), ln = read_hkcu_sz(L"LName");
    if (ver.empty()) set_value(ID_VAL_LICENSE, L"Not configured in HKCU", kMutedColor);
    else {
        std::wstring name = trim_ws(fn + L" " + ln);
        std::wstring text = ver;
        if (!name.empty()) text += L"  \u2022  " + name;
        set_value(ID_VAL_LICENSE, text, ver.find(L"Full") != std::wstring::npos ? kGoodColor : kWarnColor);
    }
    // Snapshot
    if (file_exists(g_state_path)) {
        std::error_code ec;
        auto sz = fs::file_size(fs::path(g_state_path), ec);
        set_value(ID_VAL_SNAPSHOT, L"Saved  \u2022  " + std::to_wstring(sz) + L" bytes", kGoodColor);
    } else set_value(ID_VAL_SNAPSHOT, L"Not created yet (made on first activate)", kMutedColor);
    // Helper CLI
    if (file_exists(g_cli)) set_value(ID_VAL_HELPER, L"idm_patcher.exe  \u2022  v" + std::wstring(kVersion) + L"-native ready", kGoodColor);
    else set_value(ID_VAL_HELPER, L"Helper CLI not found next to GUI", kBadColor);
    std::wstring bottom = is_admin()
        ? L"Ready  \u2022  Running as Administrator  \u2022  All processing stays local"
        : L"Ready  \u2022  Standard user  \u2022  In-place install needs Administrator";
    SetDlgItemTextW(g_hwnd, ID_BOTTOM_STATUS, bottom.c_str());
}

void load_identity_from_registry() {
    std::wstring fn = read_hkcu_sz(L"FName"), ln = read_hkcu_sz(L"LName");
    std::wstring em = read_hkcu_sz(L"Email"), sn = read_hkcu_sz(L"Serial");
    if (fn.empty()) fn = L"Codex";
    if (ln.empty()) ln = L"Research";
    if (em.empty()) em = L"codex@example.invalid";
    if (sn.empty()) sn = L"Q7MRT-4VXKP-9HZND-2WCFJ";
    SetDlgItemTextW(g_hwnd, ID_EDIT_FIRST, fn.c_str());
    SetDlgItemTextW(g_hwnd, ID_EDIT_LAST, ln.c_str());
    SetDlgItemTextW(g_hwnd, ID_EDIT_EMAIL, em.c_str());
    SetDlgItemTextW(g_hwnd, ID_EDIT_SERIAL, sn.c_str());
}

std::wstring quote_arg(const std::wstring& a) {
    if (a.empty()) return L"\"\"";
    if (a.find_first_of(L" \t\"") == std::wstring::npos) return a;
    std::wstring r = L"\"";
    size_t bs = 0;
    for (wchar_t c : a) {
        if (c == L'\\') { ++bs; r.push_back(c); }
        else if (c == L'"') { r.append(bs + 1, L'\\'); r.push_back(L'"'); bs = 0; }
        else { bs = 0; r.push_back(c); }
    }
    r.append(bs, L'\\');
    r.push_back(L'"');
    return r;
}

std::wstring identity_args() {
    return L"--first " + quote_arg(trim_ws(get_text(ID_EDIT_FIRST))) +
           L" --last " + quote_arg(trim_ws(get_text(ID_EDIT_LAST))) +
           L" --email " + quote_arg(trim_ws(get_text(ID_EDIT_EMAIL))) +
           L" --serial " + quote_arg(trim_ws(get_text(ID_EDIT_SERIAL)));
}

void set_controls_enabled(bool enabled) {
    for (int id : kActionButtons) EnableWindow(GetDlgItem(g_hwnd, id), enabled);
}

std::wstring action_name(int action) {
    switch (action) {
        case ID_ACT_START: return L"start";
        case ID_ACT_STOP: return L"stop";
        case ID_ACT_ACTIVATE: return L"activate";
        case ID_ACT_DEPLOY: return L"deploy";
        case ID_ACT_REBUILD: return L"build";
        case ID_ACT_INSTALL: return L"install";
        case ID_ACT_RESTORE: return L"restore";
        case ID_ACT_VERIFY: return L"status";
        default: return L"unknown";
    }
}

void run_cli_async(const std::wstring& args, int action, const std::wstring& label) {
    if (g_busy.load()) {
        MessageBoxW(g_hwnd, L"Another operation is still running. Please wait for it to finish.", kAppTitle, MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (!file_exists(g_cli)) {
        append_log(L"\r\n[" + now_stamp() + L"] ERROR: native helper not found: " + g_cli + L"\r\n");
        return;
    }
    g_busy = true;
    g_pending_action = action;
    set_controls_enabled(false);
    SetDlgItemTextW(g_hwnd, ID_BOTTOM_STATUS, (L"Working: " + label + L" ...").c_str());
    append_log(L"\r\n[" + now_stamp() + L"] > idm_patcher.exe " + args + L"\r\n");

    std::wstring cli = g_cli, cmdline = quote_arg(g_cli) + L" " + args, cwd = g_tool_dir;
    std::thread([cli, cmdline, cwd, action]() {
        SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
        HANDLE rd = nullptr, wr = nullptr;
        std::wstring output;
        int exit_code = -1;
        if (!CreatePipe(&rd, &wr, &sa, 0)) {
            output = L"Cannot create output pipe: " + format_winerr(GetLastError()) + L"\r\n";
        } else {
            SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
            STARTUPINFOW si{};
            si.cb = sizeof(si);
            si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
            si.wShowWindow = SW_HIDE;
            si.hStdOutput = wr;
            si.hStdError = wr;
            HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
            si.hStdInput = (nul != INVALID_HANDLE_VALUE) ? nul : GetStdHandle(STD_INPUT_HANDLE);
            std::vector<wchar_t> cmd(cmdline.begin(), cmdline.end());
            cmd.push_back(L'\0');
            PROCESS_INFORMATION pi{};
            BOOL ok = CreateProcessW(cli.c_str(), cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                                     nullptr, cwd.c_str(), &si, &pi);
            DWORD launch_err = ok ? 0 : GetLastError();
            CloseHandle(wr);
            if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
            if (ok) {
                std::string bytes;
                char buf[8192];
                DWORD got = 0;
                while (ReadFile(rd, buf, sizeof(buf), &got, nullptr) && got > 0) bytes.append(buf, got);
                WaitForSingleObject(pi.hProcess, INFINITE);
                GetExitCodeProcess(pi.hProcess, reinterpret_cast<LPDWORD>(&exit_code));
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
                output = to_utf8_wide(bytes);
            } else {
                output = L"Cannot launch helper (Win32 error " + std::to_wstring(launch_err) + L"): " + format_winerr(launch_err) + L"\r\n";
                exit_code = -1;
            }
            CloseHandle(rd);
        }
        auto* msg = new std::wstring(output);
        if (g_hwnd) PostMessageW(g_hwnd, WM_APP_LOG, 0, reinterpret_cast<LPARAM>(msg));
        if (g_hwnd) PostMessageW(g_hwnd, WM_APP_DONE, static_cast<WPARAM>(exit_code), static_cast<LPARAM>(action));
    }).detach();
}

void save_log() {
    wchar_t file[MAX_PATH] = L"idm_patch_log.txt";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_hwnd;
    ofn.lpstrFilter = L"Text files (*.txt)\0*.txt\0All files (*.*)\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"txt";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    ofn.lpstrTitle = L"Save activity log";
    if (!GetSaveFileNameW(&ofn)) return;
    std::wstring text = get_text(ID_LOG);
    std::string bytes = to_utf8_bytes(text);
    std::ofstream f(fs::path(file), std::ios::binary | std::ios::trunc);
    if (!f) { MessageBoxW(g_hwnd, L"Cannot write the selected file.", kAppTitle, MB_OK | MB_ICONERROR); return; }
    const unsigned char bom[3] = {0xEF, 0xBB, 0xBF};
    f.write(reinterpret_cast<const char*>(bom), 3);
    f.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    append_log(L"[" + now_stamp() + L"] Log saved to " + file + L"\r\n");
}

void copy_log() {
    std::wstring text = get_text(ID_LOG);
    if (!OpenClipboard(g_hwnd)) return;
    EmptyClipboard();
    size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (mem) {
        void* dst = GlobalLock(mem);
        if (dst) { memcpy(dst, text.c_str(), bytes); GlobalUnlock(mem); SetClipboardData(CF_UNICODETEXT, mem); }
        else GlobalFree(mem);
    }
    CloseClipboard();
    append_log(L"[" + now_stamp() + L"] Activity log copied to clipboard.\r\n");
}

HWND make_ctrl(const wchar_t* cls, const std::wstring& text, DWORD style, DWORD exstyle,
               int id, int x, int y, int w, int h, HFONT font, HWND parent) {
    HWND c = CreateWindowExW(exstyle, cls, text.c_str(), WS_CHILD | WS_VISIBLE | style,
                             S(x), S(y), S(w), S(h), parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                             g_inst, nullptr);
    if (c && font) SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    return c;
}

HFONT make_font(int px, int weight, const wchar_t* face) {
    return CreateFontW(-S(px), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, face);
}

void create_controls(HWND hwnd) {
    // Header
    make_ctrl(L"STATIC", L"IDM Patch Studio", SS_LEFT | SS_NOPREFIX, 0, ID_TITLE, 24, 15, 700, 38, g_font_title, hwnd);
    make_ctrl(L"STATIC", L"Native C++20 registration bypass  \u2022  Internet Download Manager 6.43 Build 21 (x86)  \u2022  v" + std::wstring(kVersion),
              SS_LEFT | SS_NOPREFIX, 0, ID_SUBTITLE, 26, 55, 920, 22, g_font_sub, hwnd);

    // Status section
    make_ctrl(L"STATIC", L"SYSTEM STATUS", SS_LEFT | SS_NOPREFIX, 0, ID_SEC_STATUS, 24, 104, 400, 18, g_font_section, hwnd);
    make_ctrl(L"STATIC", L"Original installation", SS_LEFT | SS_NOPREFIX, 0, ID_CAP_ORIG, 42, 143, 130, 18, g_font_caption, hwnd);
    make_ctrl(L"STATIC", L"Checking...", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, ID_VAL_ORIG, 176, 143, 310, 18, g_font_value, hwnd);
    make_ctrl(L"STATIC", L"Patched runtime", SS_LEFT | SS_NOPREFIX, 0, ID_CAP_RUNTIME, 42, 177, 130, 18, g_font_caption, hwnd);
    make_ctrl(L"STATIC", L"Checking...", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, ID_VAL_RUNTIME, 176, 177, 310, 18, g_font_value, hwnd);
    make_ctrl(L"STATIC", L"IDM process", SS_LEFT | SS_NOPREFIX, 0, ID_CAP_PROCESS, 42, 211, 130, 18, g_font_caption, hwnd);
    make_ctrl(L"STATIC", L"Checking...", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, ID_VAL_PROCESS, 176, 211, 310, 18, g_font_value, hwnd);
    make_ctrl(L"STATIC", L"License registry", SS_LEFT | SS_NOPREFIX, 0, ID_CAP_LICENSE, 514, 143, 130, 18, g_font_caption, hwnd);
    make_ctrl(L"STATIC", L"Checking...", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, ID_VAL_LICENSE, 650, 143, 294, 18, g_font_value, hwnd);
    make_ctrl(L"STATIC", L"Backup snapshot", SS_LEFT | SS_NOPREFIX, 0, ID_CAP_SNAPSHOT, 514, 177, 130, 18, g_font_caption, hwnd);
    make_ctrl(L"STATIC", L"Checking...", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, ID_VAL_SNAPSHOT, 650, 177, 294, 18, g_font_value, hwnd);
    make_ctrl(L"STATIC", L"Native helper CLI", SS_LEFT | SS_NOPREFIX, 0, ID_CAP_HELPER, 514, 211, 130, 18, g_font_caption, hwnd);
    make_ctrl(L"STATIC", L"Checking...", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, ID_VAL_HELPER, 650, 211, 294, 18, g_font_value, hwnd);

    // Identity section
    make_ctrl(L"STATIC", L"REGISTRATION IDENTITY", SS_LEFT | SS_NOPREFIX, 0, ID_SEC_IDENTITY, 24, 300, 450, 18, g_font_section, hwnd);
    make_ctrl(L"STATIC", L"First name", SS_LEFT | SS_NOPREFIX, 0, ID_LBL_FIRST, 42, 334, 180, 16, g_font_small, hwnd);
    make_ctrl(L"STATIC", L"Last name", SS_LEFT | SS_NOPREFIX, 0, ID_LBL_LAST, 236, 334, 180, 16, g_font_small, hwnd);
    make_ctrl(L"STATIC", L"E-mail", SS_LEFT | SS_NOPREFIX, 0, ID_LBL_EMAIL, 430, 334, 260, 16, g_font_small, hwnd);
    make_ctrl(L"STATIC", L"Serial number", SS_LEFT | SS_NOPREFIX, 0, ID_LBL_SERIAL, 706, 334, 230, 16, g_font_small, hwnd);
    make_ctrl(L"EDIT", L"", ES_LEFT | ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, ID_EDIT_FIRST, 42, 353, 180, 27, g_font_edit, hwnd);
    make_ctrl(L"EDIT", L"", ES_LEFT | ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, ID_EDIT_LAST, 236, 353, 180, 27, g_font_edit, hwnd);
    make_ctrl(L"EDIT", L"", ES_LEFT | ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, ID_EDIT_EMAIL, 430, 353, 260, 27, g_font_edit, hwnd);
    make_ctrl(L"EDIT", L"", ES_LEFT | ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, ID_EDIT_SERIAL, 706, 353, 230, 27, g_font_edit, hwnd);
    make_ctrl(L"STATIC", L"Serial format: XXXXX-XXXXX-XXXXX-XXXXX (23 chars). Stored locally in HKCU\\Software\\DownloadManager. This is a bypass identity, not a server-issued license.",
              SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, ID_HINT_IDENTITY, 42, 391, 894, 18, g_font_small, hwnd);

    // Actions section
    make_ctrl(L"STATIC", L"ACTIONS", SS_LEFT | SS_NOPREFIX, 0, ID_SEC_ACTIONS, 24, 472, 400, 18, g_font_section, hwnd);
    HWND start = CreateWindowExW(0, L"BUTTON", L"\u25B6  Start Patched IDM", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                 S(42), S(506), S(260), S(42), hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_BTN_START)), g_inst, nullptr);
    SendMessageW(start, WM_SETFONT, reinterpret_cast<WPARAM>(g_font_primary), TRUE);
    make_ctrl(L"BUTTON", L"Stop Patched IDM", BS_PUSHBUTTON | WS_TABSTOP, 0, ID_BTN_STOP, 316, 506, 200, 42, g_font_button, hwnd);
    make_ctrl(L"BUTTON", L"Activate Registration", BS_PUSHBUTTON | WS_TABSTOP, 0, ID_BTN_ACTIVATE, 530, 506, 200, 42, g_font_button, hwnd);
    make_ctrl(L"BUTTON", L"Deploy Portable Runtime", BS_PUSHBUTTON | WS_TABSTOP, 0, ID_BTN_DEPLOY, 744, 506, 196, 42, g_font_button, hwnd);

    make_ctrl(L"BUTTON", L"Rebuild Patched EXE", BS_PUSHBUTTON | WS_TABSTOP, 0, ID_BTN_REBUILD, 42, 558, 260, 34, g_font_button, hwnd);
    make_ctrl(L"BUTTON", L"Install In-Place (Admin)", BS_PUSHBUTTON | WS_TABSTOP, 0, ID_BTN_INSTALL, 316, 558, 200, 34, g_font_button, hwnd);
    make_ctrl(L"BUTTON", L"Restore Original Trial", BS_PUSHBUTTON | WS_TABSTOP, 0, ID_BTN_RESTORE, 530, 558, 200, 34, g_font_button, hwnd);
    make_ctrl(L"BUTTON", L"Verify && Diagnose", BS_PUSHBUTTON | WS_TABSTOP, 0, ID_BTN_VERIFY, 744, 558, 196, 34, g_font_button, hwnd);

    make_ctrl(L"BUTTON", L"Open Runtime Folder", BS_PUSHBUTTON | WS_TABSTOP, 0, ID_BTN_OPEN_RUNTIME, 42, 600, 260, 34, g_font_button, hwnd);
    make_ctrl(L"BUTTON", L"Open Project Folder", BS_PUSHBUTTON | WS_TABSTOP, 0, ID_BTN_OPEN_REPO, 316, 600, 200, 34, g_font_button, hwnd);
    make_ctrl(L"BUTTON", L"Save Log...", BS_PUSHBUTTON | WS_TABSTOP, 0, ID_BTN_SAVE_LOG, 530, 600, 200, 34, g_font_button, hwnd);
    make_ctrl(L"BUTTON", L"Copy Log", BS_PUSHBUTTON | WS_TABSTOP, 0, ID_BTN_COPY_LOG, 744, 600, 196, 34, g_font_button, hwnd);

    // Log section
    make_ctrl(L"STATIC", L"ACTIVITY LOG", SS_LEFT | SS_NOPREFIX, 0, ID_SEC_LOG, 24, 668, 400, 18, g_font_section, hwnd);
    HWND log = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                               WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | ES_NOHIDESEL,
                               S(22), S(690), S(936), S(142), hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_LOG)), g_inst, nullptr);
    SendMessageW(log, WM_SETFONT, reinterpret_cast<WPARAM>(g_font_log), TRUE);
    SendMessageW(log, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(S(8), S(8)));

    make_ctrl(L"STATIC", L"Ready", SS_LEFT | SS_NOPREFIX, 0, ID_BOTTOM_STATUS, 24, 842, 930, 18, g_font_small, hwnd);
}

void draw_primary_button(const DRAWITEMSTRUCT* dis) {
    bool pressed = (dis->itemState & ODS_SELECTED) != 0;
    bool disabled = (dis->itemState & ODS_DISABLED) != 0;
    COLORREF fill = disabled ? RGB(148, 163, 184) : (pressed ? RGB(29, 78, 216) : RGB(37, 99, 235));
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, fill);
    HGDIOBJ oldb = SelectObject(dis->hDC, br);
    HGDIOBJ oldp = SelectObject(dis->hDC, pen);
    RoundRect(dis->hDC, dis->rcItem.left, dis->rcItem.top, dis->rcItem.right, dis->rcItem.bottom, S(10), S(10));
    SelectObject(dis->hDC, oldp);
    SelectObject(dis->hDC, oldb);
    DeleteObject(pen);
    DeleteObject(br);
    wchar_t text[128]{};
    GetWindowTextW(dis->hwndItem, text, 128);
    SetBkMode(dis->hDC, TRANSPARENT);
    SetTextColor(dis->hDC, RGB(255, 255, 255));
    HGDIOBJ oldf = SelectObject(dis->hDC, g_font_primary);
    RECT r = dis->rcItem;
    DrawTextW(dis->hDC, text, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    SelectObject(dis->hDC, oldf);
}

void paint_window(HWND hwnd) {
    PAINTSTRUCT ps{};
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    FillRect(hdc, &rc, g_body_brush);
    RECT header{0, 0, rc.right, S(88)};
    FillRect(hdc, &header, g_header_brush);
    RECT accent{0, S(88), rc.right, S(91)};
    HBRUSH accent_br = CreateSolidBrush(kAccentColor);
    FillRect(hdc, &accent, accent_br);
    DeleteObject(accent_br);
    auto card = [&](int x, int y, int w, int h) {
        HBRUSH br = static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH));
        HPEN pen = CreatePen(PS_SOLID, 1, kBorderColor);
        HGDIOBJ ob = SelectObject(hdc, br);
        HGDIOBJ op = SelectObject(hdc, pen);
        RoundRect(hdc, S(x), S(y), S(x + w), S(y + h), S(16), S(16));
        SelectObject(hdc, op);
        SelectObject(hdc, ob);
        DeleteObject(pen);
    };
    card(22, 128, 936, 110);
    card(22, 324, 936, 118);
    card(22, 496, 936, 154);
    EndPaint(hwnd, &ps);
}

LRESULT handle_command(int id, int code) {
    if (code != BN_CLICKED) return 0;
    switch (id) {
        case ID_BTN_START: run_cli_async(L"start " + identity_args(), ID_ACT_START, L"Start Patched IDM"); break;
        case ID_BTN_STOP: run_cli_async(L"stop", ID_ACT_STOP, L"Stop Patched IDM"); break;
        case ID_BTN_ACTIVATE: run_cli_async(L"activate " + identity_args(), ID_ACT_ACTIVATE, L"Activate Registration"); break;
        case ID_BTN_DEPLOY: run_cli_async(L"deploy", ID_ACT_DEPLOY, L"Deploy Portable Runtime"); break;
        case ID_BTN_REBUILD: run_cli_async(L"build", ID_ACT_REBUILD, L"Rebuild Patched EXE"); break;
        case ID_BTN_VERIFY: run_cli_async(L"status", ID_ACT_VERIFY, L"Verify && Diagnose"); break;
        case ID_BTN_INSTALL:
            if (MessageBoxW(g_hwnd, L"Replace the installed IDMan.exe with the patched build?\n\nThe original file is backed up first. This operation requires Administrator rights.",
                            kAppTitle, MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES)
                run_cli_async(L"install", ID_ACT_INSTALL, L"Install In-Place");
            break;
        case ID_BTN_RESTORE:
            if (MessageBoxW(g_hwnd, L"Restore the original registry values from the per-user snapshot?\n\nStop the patched IDM first. The original Program Files binary is never modified unless you used Install In-Place.",
                            kAppTitle, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES)
                run_cli_async(L"restore", ID_ACT_RESTORE, L"Restore Original Trial");
            break;
        case ID_BTN_OPEN_RUNTIME: {
            std::wstring dir = fs::path(g_runtime_exe).parent_path().wstring();
            if (fs::exists(fs::path(dir))) ShellExecuteW(g_hwnd, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            else append_log(L"[" + now_stamp() + L"] Runtime folder does not exist yet. Use Deploy or Start first.\r\n");
            break;
        }
        case ID_BTN_OPEN_REPO:
            ShellExecuteW(g_hwnd, L"open", g_repo_dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            break;
        case ID_BTN_SAVE_LOG: save_log(); break;
        case ID_BTN_COPY_LOG: copy_log(); break;
        default: break;
    }
    return 0;
}

LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE:
            g_hwnd = hwnd;
            create_controls(hwnd);
            load_identity_from_registry();
            refresh_status();
            append_log(L"IDM Patch Studio v" + std::wstring(kVersion) + L" ready.\r\n");
            append_log(L"Target: IDM 6.43 Build 21 (6.43.21.8, x86). Engine: native C++20/Win32 - no Python, no .NET.\r\n");
            append_log(L"\r\nQuick start: press  \u25B6 Start Patched IDM.  It deploys the portable runtime if needed, saves a registry snapshot, activates the test identity and launches the patched copy.\r\n");
            append_log(L"Use  Stop Patched IDM  before  Restore Original Trial.  In-place installation needs an Administrator process.\r\n");
            return 0;
        case WM_PAINT:
            paint_window(hwnd);
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_CTLCOLORSTATIC: {
            HDC hdc = reinterpret_cast<HDC>(wp);
            HWND ctl = reinterpret_cast<HWND>(lp);
            int id = GetDlgCtrlID(ctl);
            if (id == ID_LOG) {
                SetTextColor(hdc, kLogText);
                SetBkColor(hdc, kLogBg);
                return reinterpret_cast<LRESULT>(g_log_brush);
            }
            SetBkMode(hdc, TRANSPARENT);
            if (id == ID_TITLE) { SetTextColor(hdc, RGB(255, 255, 255)); return reinterpret_cast<LRESULT>(g_header_brush); }
            if (id == ID_SUBTITLE) { SetTextColor(hdc, RGB(203, 213, 225)); return reinterpret_cast<LRESULT>(g_header_brush); }
            if (id == ID_SEC_STATUS || id == ID_SEC_IDENTITY || id == ID_SEC_ACTIONS || id == ID_SEC_LOG) {
                SetTextColor(hdc, RGB(30, 64, 175));
                return reinterpret_cast<LRESULT>(g_body_brush);
            }
            if (id == ID_BOTTOM_STATUS) {
                SetTextColor(hdc, kMutedColor);
                return reinterpret_cast<LRESULT>(g_body_brush);
            }
            auto it = g_value_colors.find(id);
            if (it != g_value_colors.end()) {
                SetTextColor(hdc, it->second);
                return reinterpret_cast<LRESULT>(g_card_brush);
            }
            SetTextColor(hdc, (id >= ID_CAP_ORIG && id <= ID_CAP_HELPER) ? kMutedColor : kTextColor);
            return reinterpret_cast<LRESULT>(g_card_brush);
        }
        case WM_CTLCOLOREDIT: {
            HDC hdc = reinterpret_cast<HDC>(wp);
            SetTextColor(hdc, kTextColor);
            SetBkColor(hdc, RGB(255, 255, 255));
            return reinterpret_cast<LRESULT>(GetStockObject(WHITE_BRUSH));
        }
        case WM_DRAWITEM:
            if (wp == ID_BTN_START) { draw_primary_button(reinterpret_cast<const DRAWITEMSTRUCT*>(lp)); return TRUE; }
            break;
        case WM_COMMAND:
            return handle_command(LOWORD(wp), HIWORD(wp));
        case WM_APP_LOG: {
            std::unique_ptr<std::wstring> text(reinterpret_cast<std::wstring*>(lp));
            append_log(*text);
            return 0;
        }
        case WM_APP_DONE: {
            int exit_code = static_cast<int>(wp);
            int action = static_cast<int>(lp);
            g_busy = false;
            if (exit_code == 0) append_log(L"[" + now_stamp() + L"] [" + action_name(action) + L"] completed successfully.\r\n");
            else append_log(L"[" + now_stamp() + L"] [" + action_name(action) + L"] failed with exit code " + std::to_wstring(exit_code) + L".\r\n");
            if (action == ID_ACT_RESTORE && exit_code == 0) load_identity_from_registry();
            set_controls_enabled(true);
            refresh_status();
            return 0;
        }
        case WM_CLOSE:
            if (g_busy.load()) {
                MessageBoxW(hwnd, L"An operation is still running. Please wait for it to finish before closing.", kAppTitle, MB_OK | MB_ICONINFORMATION);
                return 0;
            }
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        case WM_DPICHANGED:
            // Fixed-layout window; let Windows scale the window itself.
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void cleanup_gdi() {
    HFONT fonts[] = {g_font_title, g_font_sub, g_font_section, g_font_caption, g_font_value,
                     g_font_edit, g_font_button, g_font_primary, g_font_log, g_font_small};
    for (HFONT f : fonts) if (f) DeleteObject(f);
    HBRUSH brushes[] = {g_body_brush, g_card_brush, g_header_brush, g_log_brush};
    for (HBRUSH b : brushes) if (b) DeleteObject(b);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
    g_inst = inst;
    SetProcessDPIAware();
    HDC screen = GetDC(nullptr);
    g_scale = static_cast<double>(GetDeviceCaps(screen, LOGPIXELSX)) / 96.0;
    ReleaseDC(nullptr, screen);
    if (g_scale < 1.0 || g_scale > 4.0) g_scale = 1.0;

    g_body_brush = CreateSolidBrush(kBodyColor);
    g_card_brush = CreateSolidBrush(kCardColor);
    g_header_brush = CreateSolidBrush(kHeaderColor);
    g_log_brush = CreateSolidBrush(kLogBg);
    g_font_title = make_font(29, FW_BOLD, L"Segoe UI");
    g_font_sub = make_font(13, FW_NORMAL, L"Segoe UI");
    g_font_section = make_font(12, FW_BOLD, L"Segoe UI");
    g_font_caption = make_font(13, FW_NORMAL, L"Segoe UI");
    g_font_value = make_font(13, FW_SEMIBOLD, L"Segoe UI");
    g_font_edit = make_font(14, FW_NORMAL, L"Segoe UI");
    g_font_button = make_font(13, FW_NORMAL, L"Segoe UI");
    g_font_primary = make_font(15, FW_BOLD, L"Segoe UI");
    g_font_log = make_font(13, FW_NORMAL, L"Consolas");
    g_font_small = make_font(12, FW_NORMAL, L"Segoe UI");

    g_tool_dir = exe_dir();
    g_cli = g_tool_dir + L"\\idm_patcher.exe";
    std::wstring lad = local_appdata();
    g_runtime_dir = lad + L"\\Programs\\IDM-Reverse\\IDM";
    g_runtime_exe = g_runtime_dir + L"\\IDMan.exe";
    g_state_path = lad + L"\\IDM-Reverse\\state\\original_state.ini";
    g_install_dir = kDefaultInstall;
    g_repo_dir = g_tool_dir;
    // If this is a git checkout/extracted repo, "Open Project Folder" opens the repository root.
    std::error_code ec;
    fs::path parent = fs::path(g_tool_dir).parent_path();
    if (fs::exists(parent / L"README.md", ec)) g_repo_dir = parent.wstring();

    g_icon = LoadIconW(nullptr, IDI_APPLICATION);
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES};
    InitCommonControlsEx(&icc);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = inst;
    wc.hIcon = g_icon;
    wc.hIconSm = g_icon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = L"IDMPatchStudioWindow";
    if (!RegisterClassExW(&wc)) return 1;

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    DWORD exstyle = WS_EX_APPWINDOW;
    RECT wr{0, 0, S(980), S(872)};
    AdjustWindowRectEx(&wr, style, FALSE, exstyle);
    int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
    int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    int wx = (sw - ww) / 2, wy = (sh - wh) / 2;
    if (wy < 10) wy = 10;
    std::wstring window_title = L"IDM Patch Studio  v" + std::wstring(kVersion) + L"  -  Native IDM 6.43.21 Patch";
    g_hwnd = CreateWindowExW(exstyle, wc.lpszClassName, window_title.c_str(),
                             style, wx, wy, ww, wh, nullptr, nullptr, inst, nullptr);
    if (!g_hwnd) return 1;
    ShowWindow(g_hwnd, show ? show : SW_SHOWNORMAL);
    UpdateWindow(g_hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(g_hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    cleanup_gdi();
    return static_cast<int>(msg.wParam);
}
