// idm_patcher_gui.cpp - IDM Patch Studio: compact multilingual native Win32 GUI.
// C++20, single translation unit, static CRT, no Python/.NET.
//
// Build:
//   cl /nologo /std:c++20 /O2 /MT /EHsc /DUNICODE /D_UNICODE /W3 /utf-8 /Brepro ^
//      src\idm_patcher_gui.cpp /Fe:dist\idm_patcher_gui.exe ^
//      /link /SUBSYSTEM:WINDOWS /MANIFEST:EMBED ^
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
#include <cstdarg>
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
constexpr const wchar_t* kVersion = L"1.5.0";
constexpr const wchar_t* kSourceSha = L"b5d1156cf5c2503bc87fc8a43a9ba9d87adb21fe7e00d4fd0839fed14f0601b2";
constexpr const wchar_t* kPatchedSha = L"8d59018dc9703259a586fb56a304ac0f94e5c061c2edd205749b1e636a1f82e5";
constexpr const wchar_t* kMainKey = L"Software\\DownloadManager";

enum Lang { LANG_EN = 0, LANG_ZH_CN = 1, LANG_ZH_TW = 2 };
Lang g_lang = LANG_EN;

// Inline translation helper: English / Simplified Chinese / Traditional Chinese.
#define TR(en, cn, tw) ((g_lang == LANG_ZH_CN) ? (cn) : ((g_lang == LANG_ZH_TW) ? (tw) : (en)))

enum : int {
    ID_TITLE = 1001, ID_SUBTITLE, ID_LANG_LABEL, ID_LANG_COMBO,
    ID_SEC_STATUS, ID_SEC_IDENTITY, ID_SEC_ACTIONS, ID_SEC_LOG,
    ID_CAP_INSTALL, ID_VAL_INSTALL, ID_CAP_RUNTIME, ID_VAL_RUNTIME,
    ID_CAP_PROCESS, ID_VAL_PROCESS, ID_CAP_LICENSE, ID_VAL_LICENSE,
    ID_CAP_SNAPSHOT, ID_VAL_SNAPSHOT, ID_CAP_HELPER, ID_VAL_HELPER,
    ID_LBL_FIRST, ID_LBL_LAST, ID_LBL_EMAIL, ID_LBL_SERIAL,
    ID_EDIT_FIRST = 1201, ID_EDIT_LAST, ID_EDIT_EMAIL, ID_EDIT_SERIAL, ID_HINT_IDENTITY,
    ID_BTN_START = 2001, ID_BTN_STOP, ID_BTN_ACTIVATE, ID_BTN_DEPLOY,
    ID_BTN_REBUILD, ID_BTN_INSTALL, ID_BTN_RESTORE, ID_BTN_VERIFY, ID_BTN_LOCATE,
    ID_BTN_OPEN_RUNTIME, ID_BTN_OPEN_REPO, ID_BTN_SAVE_LOG, ID_BTN_COPY_LOG,
    ID_LOG = 3001, ID_BOTTOM_STATUS,
    ID_ACT_START = 4001, ID_ACT_STOP, ID_ACT_ACTIVATE, ID_ACT_DEPLOY,
    ID_ACT_REBUILD, ID_ACT_INSTALL, ID_ACT_RESTORE, ID_ACT_VERIFY
};

constexpr UINT WM_APP_LOG = WM_APP + 1;
constexpr UINT WM_APP_DONE = WM_APP + 2;

const int kActionButtons[] = {
    ID_BTN_START, ID_BTN_STOP, ID_BTN_ACTIVATE, ID_BTN_DEPLOY,
    ID_BTN_REBUILD, ID_BTN_INSTALL, ID_BTN_RESTORE, ID_BTN_VERIFY, ID_BTN_LOCATE,
    ID_BTN_OPEN_RUNTIME, ID_BTN_OPEN_REPO, ID_BTN_SAVE_LOG, ID_BTN_COPY_LOG,
};

const COLORREF kBodyColor = RGB(244, 247, 251);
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
HWND g_hwnd = nullptr, g_tip = nullptr;
HICON g_icon = nullptr;
double g_scale = 1.0;
HBRUSH g_body_brush = nullptr, g_card_brush = nullptr, g_header_brush = nullptr, g_log_brush = nullptr;
HFONT g_font_title = nullptr, g_font_sub = nullptr, g_font_section = nullptr;
HFONT g_font_caption = nullptr, g_font_value = nullptr, g_font_edit = nullptr;
HFONT g_font_button = nullptr, g_font_primary = nullptr, g_font_log = nullptr, g_font_small = nullptr;

std::wstring g_tool_dir, g_cli, g_runtime_dir, g_runtime_exe, g_state_path, g_settings_path;
std::wstring g_install_dir, g_install_override, g_repo_dir, g_tip_text;
std::map<int, COLORREF> g_value_colors;
std::atomic<bool> g_busy{false};
int g_pending_action = 0;

int S(int v) { return static_cast<int>(std::lround(v * g_scale)); }

std::wstring fmt(const wchar_t* f, ...) {
    wchar_t buf[4096];
    va_list ap;
    va_start(ap, f);
    _vsnwprintf_s(buf, _countof(buf), _TRUNCATE, f, ap);
    va_end(ap);
    return buf;
}

const wchar_t* UiText(int id) {
    switch (id) {
        case ID_TITLE: return L"IDM Patch Studio";
        case ID_SUBTITLE:
            return TR(L"Native C++20 registration bypass  \u2022  Internet Download Manager 6.43 Build 21 (x86)  \u2022  v1.5.0",
                      L"原生 C++20 注册绕过  \u2022  Internet Download Manager 6.43 Build 21 (x86)  \u2022  v1.5.0",
                      L"原生 C++20 註冊繞過  \u2022  Internet Download Manager 6.43 Build 21 (x86)  \u2022  v1.5.0");
        case ID_LANG_LABEL: return TR(L"Language", L"语言", L"語言");
        case ID_SEC_STATUS: return TR(L"SYSTEM STATUS", L"系统状态", L"系統狀態");
        case ID_SEC_IDENTITY: return TR(L"REGISTRATION IDENTITY", L"注册身份", L"註冊資訊");
        case ID_SEC_ACTIONS: return TR(L"ACTIONS", L"操作", L"操作");
        case ID_SEC_LOG: return TR(L"ACTIVITY LOG", L"活动日志", L"活動日誌");
        case ID_CAP_INSTALL: return TR(L"Install source", L"安装来源", L"安裝來源");
        case ID_CAP_RUNTIME: return TR(L"Patched runtime", L"补丁运行时", L"補丁執行環境");
        case ID_CAP_PROCESS: return TR(L"IDM process", L"IDM 进程", L"IDM 處理程序");
        case ID_CAP_LICENSE: return TR(L"License registry", L"授权状态", L"授權狀態");
        case ID_CAP_SNAPSHOT: return TR(L"Backup snapshot", L"备份快照", L"備份快照");
        case ID_CAP_HELPER: return TR(L"Native helper CLI", L"原生辅助程序", L"原生輔助程式");
        case ID_LBL_FIRST: return TR(L"First name", L"名字", L"名字");
        case ID_LBL_LAST: return TR(L"Last name", L"姓氏", L"姓氏");
        case ID_LBL_EMAIL: return TR(L"E-mail", L"邮箱", L"電子郵件");
        case ID_LBL_SERIAL: return TR(L"Serial number", L"序列号", L"序號");
        case ID_HINT_IDENTITY:
            return TR(L"Serial: XXXXX-XXXXX-XXXXX-XXXXX (23 chars). Stored locally in HKCU\\Software\\DownloadManager. This is a bypass identity, not a server-issued license.",
                      L"序列号：XXXXX-XXXXX-XXXXX-XXXXX（23 个字符）。仅保存在本机 HKCU\\Software\\DownloadManager。这是本地绕过身份，不是服务器签发的授权。",
                      L"序號：XXXXX-XXXXX-XXXXX-XXXXX（23 個字元）。僅儲存在本機 HKCU\\Software\\DownloadManager。這是本機繞過身分，不是伺服器簽發的授權。");
        case ID_BTN_START: return TR(L"\u25B6  Start Patched IDM", L"\u25B6  启动补丁版 IDM", L"\u25B6  啟動補丁版 IDM");
        case ID_BTN_STOP: return TR(L"Stop Patched IDM", L"停止补丁版 IDM", L"停止補丁版 IDM");
        case ID_BTN_ACTIVATE: return TR(L"Activate Registration", L"写入注册状态", L"寫入註冊狀態");
        case ID_BTN_DEPLOY: return TR(L"Deploy Portable Runtime", L"部署便携运行目录", L"部署可攜式執行目錄");
        case ID_BTN_REBUILD: return TR(L"Rebuild Patched EXE", L"重新生成补丁 EXE", L"重新產生補丁 EXE");
        case ID_BTN_INSTALL: return TR(L"Install In-Place (Admin)", L"就地安装（管理员）", L"就地安裝（管理員）");
        case ID_BTN_RESTORE: return TR(L"Restore Original Trial", L"恢复原版试用", L"還原原版試用");
        case ID_BTN_VERIFY: return TR(L"Verify && Diagnose", L"验证与诊断", L"驗證與診斷");
        case ID_BTN_LOCATE: return TR(L"Locate IDM...", L"定位 IDM...", L"定位 IDM...");
        case ID_BTN_OPEN_RUNTIME: return TR(L"Open Runtime Folder", L"打开运行目录", L"開啟執行目錄");
        case ID_BTN_OPEN_REPO: return TR(L"Open Project Folder", L"打开项目目录", L"開啟專案目錄");
        case ID_BTN_SAVE_LOG: return TR(L"Save Log...", L"保存日志...", L"儲存日誌...");
        case ID_BTN_COPY_LOG: return TR(L"Copy Log", L"复制日志", L"複製日誌");
        default: return L"";
    }
}

std::wstring to_utf8_wide(const std::string& bytes) {
    if (bytes.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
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
        if (c == L'\r') { if (i + 1 < in.size() && in[i + 1] == L'\n') ++i; out += L"\r\n"; }
        else if (c == L'\n') out += L"\r\n";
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
    SendMessageW(h, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(t.c_str()));
    SendMessageW(h, EM_SCROLLCARET, 0, 0);
}

std::wstring now_stamp() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    return fmt(L"%02u:%02u:%02u", st.wHour, st.wMinute, st.wSecond);
}

std::wstring exe_dir() {
    std::vector<wchar_t> buf(32768);
    DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
    return fs::path(std::wstring(buf.data(), n)).parent_path().wstring();
}

std::wstring local_appdata() {
    std::vector<wchar_t> buf(32768);
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf.data(), static_cast<DWORD>(buf.size()));
    return (n && n < buf.size()) ? std::wstring(buf.data(), n) : L"";
}

bool file_exists(const std::wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring format_winerr(DWORD err) {
    wchar_t* buf = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                   nullptr, err, 0, reinterpret_cast<LPWSTR>(&buf), 0, nullptr);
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
    if (BCryptCreateHash(alg, &hash, obj.data(), static_cast<ULONG>(obj.size()), nullptr, 0, 0) < 0) { cleanup(); return L""; }
    std::ifstream f(fs::path(path), std::ios::binary);
    if (!f) { cleanup(); return L""; }
    std::vector<char> buf(1 << 20);
    while (f) {
        f.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        std::streamsize got = f.gcount();
        if (got > 0 && BCryptHashData(hash, reinterpret_cast<PUCHAR>(buf.data()), static_cast<ULONG>(got), 0) < 0) { cleanup(); return L""; }
    }
    if (!f.eof()) { cleanup(); return L""; }
    if (BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) < 0) { cleanup(); return L""; }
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

std::wstring lang_code() {
    return g_lang == LANG_ZH_CN ? L"ZH_CN" : (g_lang == LANG_ZH_TW ? L"ZH_TW" : L"EN");
}

void load_settings() {
    g_install_override.clear();
    std::ifstream f(fs::path(g_settings_path), std::ios::binary);
    if (f) {
        std::string line;
        while (std::getline(f, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.rfind("lang=", 0) == 0) {
                std::string v = line.substr(5);
                if (v == "ZH_CN") g_lang = LANG_ZH_CN;
                else if (v == "ZH_TW") g_lang = LANG_ZH_TW;
                else if (v == "EN") g_lang = LANG_EN;
            } else if (line.rfind("install_override=", 0) == 0) {
                g_install_override = to_utf8_wide(line.substr(17));
            }
        }
    }
}

void detect_language_from_windows() {
    // Only called when no saved setting existed.
    static bool loaded_saved = false;
    if (loaded_saved) return;
    loaded_saved = true;
    if (!fs::exists(g_settings_path)) {
        LANGID lid = GetUserDefaultUILanguage();
        if (PRIMARYLANGID(lid) == LANG_CHINESE) {
            WORD sub = SUBLANGID(lid);
            g_lang = (sub == SUBLANG_CHINESE_TRADITIONAL || sub == SUBLANG_CHINESE_HONGKONG || sub == SUBLANG_CHINESE_MACAU)
                         ? LANG_ZH_TW : LANG_ZH_CN;
        }
    }
}

void save_settings() {
    std::error_code ec;
    fs::create_directories(fs::path(g_settings_path).parent_path(), ec);
    std::string text = "lang=" + std::string(g_lang == LANG_ZH_CN ? "ZH_CN" : (g_lang == LANG_ZH_TW ? "ZH_TW" : "EN")) +
                       "\ninstall_override=" + to_utf8_bytes(g_install_override) + "\n";
    std::ofstream f(fs::path(g_settings_path), std::ios::binary | std::ios::trunc);
    if (f) f.write(text.data(), static_cast<std::streamsize>(text.size()));
}

struct ProcResult { std::wstring output; int exit_code = -1; };

ProcResult run_capture(const std::wstring& args) {
    ProcResult res;
    if (!file_exists(g_cli)) return res;
    std::wstring cmdline = quote_arg(g_cli) + L" " + args;
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return res;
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
    BOOL ok = CreateProcessW(g_cli.c_str(), cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                             nullptr, g_tool_dir.c_str(), &si, &pi);
    DWORD err = ok ? 0 : GetLastError();
    CloseHandle(wr);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (ok) {
        std::string bytes;
        char buf[4096];
        DWORD got = 0;
        while (ReadFile(rd, buf, sizeof(buf), &got, nullptr) && got > 0) bytes.append(buf, got);
        WaitForSingleObject(pi.hProcess, INFINITE);
        DWORD ec = 0;
        GetExitCodeProcess(pi.hProcess, &ec);
        res.exit_code = static_cast<int>(ec);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        res.output = to_utf8_wide(bytes);
    } else {
        res.output = L"Cannot launch native helper (Win32 error " + std::to_wstring(err) + L"): " + format_winerr(err) + L"\r\n";
    }
    CloseHandle(rd);
    return res;
}

void refresh_install_detection() {
    if (!g_install_override.empty()) {
        g_install_dir = g_install_override;
        return;
    }
    ProcResult r = run_capture(L"detect --quiet 1 --state " + quote_arg(g_state_path));
    if (r.exit_code == 0) g_install_dir = trim_ws(r.output);
    else g_install_dir.clear();
}

void set_value(int id, const std::wstring& text, COLORREF color) {
    g_value_colors[id] = color;
    SetDlgItemTextW(g_hwnd, id, text.c_str());
    InvalidateRect(GetDlgItem(g_hwnd, id), nullptr, TRUE);
}

void refresh_status() {
    if (!g_hwnd) return;
    refresh_install_detection();
    std::wstring install_text;
    COLORREF install_color = kMutedColor;
    if (g_install_dir.empty()) {
        install_text = TR(L"Not detected \u2014 click Locate IDM...", L"未检测到 \u2014 请点击“定位 IDM...”", L"未偵測到 \u2014 請點擊「定位 IDM...」");
        install_color = kBadColor;
    } else {
        std::wstring exe = g_install_dir + L"\\IDMan.exe";
        std::wstring h = file_exists(exe) ? sha256_of(exe) : L"";
        if (h == kSourceSha) { install_text = g_install_dir + L"  \u2022  " + TR(L"original verified", L"原版校验通过", L"原版驗證通過"); install_color = kGoodColor; }
        else if (h == kPatchedSha) { install_text = g_install_dir + L"  \u2022  " + TR(L"already patched", L"已打补丁", L"已打補丁"); install_color = kGoodColor; }
        else { install_text = g_install_dir + L"  \u2022  " + TR(L"unsupported build", L"不支持的版本", L"不支援的版本"); install_color = kBadColor; }
    }
    set_value(ID_VAL_INSTALL, install_text, install_color);
    if (g_tip) {
        g_tip_text = install_text;
        TOOLINFOW ti{};
        ti.cbSize = sizeof(ti);
        ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        ti.hwnd = g_hwnd;
        ti.uId = reinterpret_cast<UINT_PTR>(GetDlgItem(g_hwnd, ID_VAL_INSTALL));
        ti.lpszText = g_tip_text.data();
        SendMessageW(g_tip, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&ti));
    }
    // Patched runtime
    if (!file_exists(g_runtime_exe)) set_value(ID_VAL_RUNTIME, TR(L"Not deployed yet", L"尚未部署", L"尚未部署"), kWarnColor);
    else {
        std::wstring h = sha256_of(g_runtime_exe);
        if (h == kPatchedSha) set_value(ID_VAL_RUNTIME, TR(L"Deployed \u2022 patched build verified", L"已部署 \u2022 补丁校验通过", L"已部署 \u2022 補丁驗證通過"), kGoodColor);
        else set_value(ID_VAL_RUNTIME, TR(L"Present but hash mismatch", L"文件存在但哈希不匹配", L"檔案存在但雜湊不符"), kBadColor);
    }
    // Process
    DWORD pp = 0, op = 0;
    collect_idman_processes(pp, op);
    if (pp) set_value(ID_VAL_PROCESS, fmt(TR(L"Running \u2022 patched PID %lu", L"运行中 \u2022 补丁版 PID %lu", L"執行中 \u2022 補丁版 PID %lu"), pp), kGoodColor);
    else if (op) set_value(ID_VAL_PROCESS, fmt(TR(L"Original IDM running \u2022 PID %lu", L"原版 IDM 运行中 \u2022 PID %lu", L"原版 IDM 執行中 \u2022 PID %lu"), op), kWarnColor);
    else set_value(ID_VAL_PROCESS, TR(L"Stopped", L"未运行", L"未執行"), kMutedColor);
    // Registry license
    std::wstring ver = read_hkcu_sz(L"idmvers");
    std::wstring fn = read_hkcu_sz(L"FName"), ln = read_hkcu_sz(L"LName");
    if (ver.empty()) set_value(ID_VAL_LICENSE, TR(L"Not configured in HKCU", L"注册表中尚未配置", L"登錄表中尚未設定"), kMutedColor);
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
        set_value(ID_VAL_SNAPSHOT, fmt(TR(L"Saved \u2022 %llu bytes", L"已保存 \u2022 %llu 字节", L"已儲存 \u2022 %llu 位元組"), static_cast<unsigned long long>(sz)), kGoodColor);
    } else set_value(ID_VAL_SNAPSHOT, TR(L"Not created yet (made on first activate)", L"尚未创建（首次激活时生成）", L"尚未建立（首次啟用時產生）"), kMutedColor);
    // Helper
    if (file_exists(g_cli)) set_value(ID_VAL_HELPER, TR(L"idm_patcher.exe \u2022 v1.5.0-native \u2022 keygen/guard", L"idm_patcher.exe \u2022 v1.5.0-native \u2022 序列号/常驻", L"idm_patcher.exe \u2022 v1.5.0-native \u2022 序號/常駐"), kGoodColor);
    else set_value(ID_VAL_HELPER, TR(L"Helper CLI not found next to GUI", L"GUI 同目录下未找到辅助程序", L"GUI 同目錄下未找到輔助程式"), kBadColor);
    std::wstring bottom = is_admin()
        ? TR(L"Ready \u2022 Administrator \u2022 All processing stays local", L"就绪 \u2022 管理员权限 \u2022 所有处理均在本地完成", L"就緒 \u2022 管理員權限 \u2022 所有處理均在本機完成")
        : TR(L"Ready \u2022 Standard user \u2022 In-place install needs Administrator", L"就绪 \u2022 普通用户 \u2022 就地安装需要管理员权限", L"就緒 \u2022 一般使用者 \u2022 就地安裝需要管理員權限");
    SetDlgItemTextW(g_hwnd, ID_BOTTOM_STATUS, bottom.c_str());
}

void load_identity_from_registry() {
    std::wstring fn = read_hkcu_sz(L"FName"), ln = read_hkcu_sz(L"LName");
    std::wstring em = read_hkcu_sz(L"Email"), sn = read_hkcu_sz(L"Serial");
    if (fn.empty()) fn = L"Codex";
    if (ln.empty()) ln = L"Research";
    if (em.empty()) em = L"codex@example.invalid";
    if (sn.empty()) sn = L"Q7MRT-4VXKP-9HZND-2WCFJ";
    if (!g_hwnd) return;
    SetDlgItemTextW(g_hwnd, ID_EDIT_FIRST, fn.c_str());
    SetDlgItemTextW(g_hwnd, ID_EDIT_LAST, ln.c_str());
    SetDlgItemTextW(g_hwnd, ID_EDIT_EMAIL, em.c_str());
    SetDlgItemTextW(g_hwnd, ID_EDIT_SERIAL, sn.c_str());
}

std::wstring identity_args() {
    return L"--first " + quote_arg(trim_ws(get_text(ID_EDIT_FIRST))) +
           L" --last " + quote_arg(trim_ws(get_text(ID_EDIT_LAST))) +
           L" --email " + quote_arg(trim_ws(get_text(ID_EDIT_EMAIL))) +
           L" --serial " + quote_arg(trim_ws(get_text(ID_EDIT_SERIAL)));
}

std::wstring install_arg() {
    return g_install_dir.empty() ? L"" : (L" --source-install " + quote_arg(g_install_dir));
}

std::wstring target_arg() {
    return g_install_dir.empty() ? L"" : (L" --target " + quote_arg(g_install_dir));
}

void set_controls_enabled(bool enabled) {
    for (int id : kActionButtons) EnableWindow(GetDlgItem(g_hwnd, id), enabled);
    EnableWindow(GetDlgItem(g_hwnd, ID_LANG_COMBO), enabled);
}

std::wstring action_display(int action) {
    switch (action) {
        case ID_ACT_START: return TR(L"start", L"启动补丁版 IDM", L"啟動補丁版 IDM");
        case ID_ACT_STOP: return TR(L"stop", L"停止补丁版 IDM", L"停止補丁版 IDM");
        case ID_ACT_ACTIVATE: return TR(L"activate", L"写入注册状态", L"寫入註冊狀態");
        case ID_ACT_DEPLOY: return TR(L"deploy", L"部署便携运行目录", L"部署可攜式執行目錄");
        case ID_ACT_REBUILD: return TR(L"build", L"重新生成补丁 EXE", L"重新產生補丁 EXE");
        case ID_ACT_INSTALL: return TR(L"install", L"就地安装", L"就地安裝");
        case ID_ACT_RESTORE: return TR(L"restore", L"恢复原版试用", L"還原原版試用");
        case ID_ACT_VERIFY: return TR(L"status", L"验证与诊断", L"驗證與診斷");
        default: return L"unknown";
    }
}

void reset_intro_log() {
    if (!g_hwnd) return;
    SetDlgItemTextW(g_hwnd, ID_LOG, L"");
    append_log(L"IDM Patch Studio v" + std::wstring(kVersion) + TR(L" ready.\r\n", L" 已就绪。\r\n", L" 已就緒。\r\n"));
    append_log(TR(L"Target: IDM 6.43 Build 21 (6.43.21.8, x86). Engine: native C++20/Win32 - no Python, no .NET.\r\n",
                  L"目标：IDM 6.43 Build 21（6.43.21.8，x86）。引擎：原生 C++20/Win32 —— 无需 Python，无需 .NET。\r\n",
                  L"目標：IDM 6.43 Build 21（6.43.21.8，x86）。引擎：原生 C++20/Win32 —— 無需 Python，無需 .NET。\r\n"));
    append_log(L"\r\n");
    append_log(TR(L"Quick start: press  \u25B6 Start Patched IDM.  It deploys the portable runtime if needed, saves a registry snapshot, activates the test identity and launches the patched copy.\r\n",
                  L"快速开始：点击「\u25B6 启动补丁版 IDM」。程序会按需部署便携运行目录、保存注册表快照、写入测试身份并启动补丁版。\r\n",
                  L"快速開始：點擊「\u25B6 啟動補丁版 IDM」。程式會視需要部署可攜式執行目錄、儲存登錄表快照、寫入測試身分並啟動補丁版。\r\n"));
    append_log(TR(L"A silent guard redirects later shortcut/browser launches to the patched copy. Stop before Restore; in-place install needs Administrator.\r\n",
                  L"静默守护会自动把之后的快捷方式/浏览器启动重定向到补丁版。恢复原版前请先停止；就地安装需要管理员权限。\r\n",
                  L"靜默守護會自動把之後的捷徑／瀏覽器啟動重導向到補丁版。還原原版前請先停止；就地安裝需要管理員權限。\r\n"));
}

void run_cli_async(const std::wstring& args, int action, const std::wstring& label) {
    if (g_busy.load()) {
        MessageBoxW(g_hwnd, TR(L"Another operation is still running. Please wait for it to finish.", L"另一个操作仍在进行中，请稍候。", L"另一個操作仍在進行中，請稍候。"),
                    kAppTitle, MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (!file_exists(g_cli)) {
        append_log(L"\r\n[" + now_stamp() + L"] ERROR: " + g_cli + L"\r\n");
        return;
    }
    g_busy = true;
    g_pending_action = action;
    set_controls_enabled(false);
    SetDlgItemTextW(g_hwnd, ID_BOTTOM_STATUS, (TR(L"Working: ", L"正在执行：", L"正在執行：") + label + L" ...").c_str());
    append_log(L"\r\n[" + now_stamp() + L"] > idm_patcher.exe " + args + L"\r\n");
    HWND hwnd = g_hwnd;
    std::thread([args, action, hwnd]() {
        ProcResult r = run_capture(args);
        auto* msg = new std::wstring(r.output);
        if (IsWindow(hwnd)) PostMessageW(hwnd, WM_APP_LOG, 0, reinterpret_cast<LPARAM>(msg));
        else delete msg;
        if (IsWindow(hwnd)) PostMessageW(hwnd, WM_APP_DONE, static_cast<WPARAM>(r.exit_code), static_cast<LPARAM>(action));
    }).detach();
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

void destroy_fonts() {
    HFONT fonts[] = {g_font_title, g_font_sub, g_font_section, g_font_caption, g_font_value,
                     g_font_edit, g_font_button, g_font_primary, g_font_log, g_font_small};
    for (HFONT f : fonts) if (f) DeleteObject(f);
    g_font_title = g_font_sub = g_font_section = g_font_caption = g_font_value = nullptr;
    g_font_edit = g_font_button = g_font_primary = g_font_log = g_font_small = nullptr;
}

void rebuild_fonts() {
    destroy_fonts();
    const wchar_t* face = g_lang == LANG_EN ? L"Segoe UI" : L"Microsoft YaHei UI";
    const wchar_t* logface = g_lang == LANG_EN ? L"Consolas" : L"Microsoft YaHei UI";
    g_font_title = make_font(24, FW_BOLD, face);
    g_font_sub = make_font(12, FW_NORMAL, face);
    g_font_section = make_font(12, FW_BOLD, face);
    g_font_caption = make_font(12, FW_NORMAL, face);
    g_font_value = make_font(12, FW_SEMIBOLD, face);
    g_font_edit = make_font(13, FW_NORMAL, face);
    g_font_button = make_font(12, FW_NORMAL, face);
    g_font_primary = make_font(14, FW_BOLD, face);
    g_font_log = make_font(12, FW_NORMAL, logface);
    g_font_small = make_font(11, FW_NORMAL, face);
}

void apply_fonts() {
    auto setf = [&](int id, HFONT f) { if (HWND h = GetDlgItem(g_hwnd, id)) SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE); };
    setf(ID_TITLE, g_font_title);
    for (int id : {ID_SUBTITLE, ID_LANG_LABEL}) setf(id, g_font_sub);
    for (int id : {ID_SEC_STATUS, ID_SEC_IDENTITY, ID_SEC_ACTIONS, ID_SEC_LOG}) setf(id, g_font_section);
    for (int id : {ID_CAP_INSTALL, ID_CAP_RUNTIME, ID_CAP_PROCESS, ID_CAP_LICENSE, ID_CAP_SNAPSHOT, ID_CAP_HELPER,
                   ID_LBL_FIRST, ID_LBL_LAST, ID_LBL_EMAIL, ID_LBL_SERIAL}) setf(id, g_font_caption);
    for (int id : {ID_VAL_INSTALL, ID_VAL_RUNTIME, ID_VAL_PROCESS, ID_VAL_LICENSE, ID_VAL_SNAPSHOT, ID_VAL_HELPER}) setf(id, g_font_value);
    for (int id : {ID_EDIT_FIRST, ID_EDIT_LAST, ID_EDIT_EMAIL, ID_EDIT_SERIAL}) setf(id, g_font_edit);
    for (int id : {ID_BTN_STOP, ID_BTN_ACTIVATE, ID_BTN_DEPLOY, ID_BTN_REBUILD, ID_BTN_INSTALL, ID_BTN_RESTORE,
                   ID_BTN_VERIFY, ID_BTN_LOCATE, ID_BTN_OPEN_RUNTIME, ID_BTN_OPEN_REPO, ID_BTN_SAVE_LOG, ID_BTN_COPY_LOG}) setf(id, g_font_button);
    setf(ID_BTN_START, g_font_primary);
    setf(ID_LOG, g_font_log);
    for (int id : {ID_HINT_IDENTITY, ID_BOTTOM_STATUS}) setf(id, g_font_small);
    for (int id : {ID_TITLE, ID_SUBTITLE, ID_LANG_LABEL, ID_SEC_STATUS, ID_SEC_IDENTITY, ID_SEC_ACTIONS, ID_SEC_LOG,
                   ID_CAP_INSTALL, ID_CAP_RUNTIME, ID_CAP_PROCESS, ID_CAP_LICENSE, ID_CAP_SNAPSHOT, ID_CAP_HELPER,
                   ID_VAL_INSTALL, ID_VAL_RUNTIME, ID_VAL_PROCESS, ID_VAL_LICENSE, ID_VAL_SNAPSHOT, ID_VAL_HELPER,
                   ID_LBL_FIRST, ID_LBL_LAST, ID_LBL_EMAIL, ID_LBL_SERIAL, ID_HINT_IDENTITY,
                   ID_BTN_START, ID_BTN_STOP, ID_BTN_ACTIVATE, ID_BTN_DEPLOY, ID_BTN_REBUILD, ID_BTN_INSTALL,
                   ID_BTN_RESTORE, ID_BTN_VERIFY, ID_BTN_LOCATE, ID_BTN_OPEN_RUNTIME, ID_BTN_OPEN_REPO,
                   ID_BTN_SAVE_LOG, ID_BTN_COPY_LOG, ID_LANG_COMBO, ID_LOG, ID_BOTTOM_STATUS}) {
        if (HWND h = GetDlgItem(g_hwnd, id)) InvalidateRect(h, nullptr, TRUE);
    }
}

void apply_language_texts() {
    std::wstring title = L"IDM Patch Studio  v" + std::wstring(kVersion) + TR(L"  -  Native IDM Patch", L"  -  原生 IDM 补丁工具", L"  -  原生 IDM 補丁工具");
    SetWindowTextW(g_hwnd, title.c_str());
    for (int id : {ID_TITLE, ID_SUBTITLE, ID_LANG_LABEL, ID_SEC_STATUS, ID_SEC_IDENTITY, ID_SEC_ACTIONS, ID_SEC_LOG,
                   ID_CAP_INSTALL, ID_CAP_RUNTIME, ID_CAP_PROCESS, ID_CAP_LICENSE, ID_CAP_SNAPSHOT, ID_CAP_HELPER,
                   ID_LBL_FIRST, ID_LBL_LAST, ID_LBL_EMAIL, ID_LBL_SERIAL, ID_HINT_IDENTITY,
                   ID_BTN_START, ID_BTN_STOP, ID_BTN_ACTIVATE, ID_BTN_DEPLOY, ID_BTN_REBUILD, ID_BTN_INSTALL,
                   ID_BTN_RESTORE, ID_BTN_VERIFY, ID_BTN_LOCATE, ID_BTN_OPEN_RUNTIME, ID_BTN_OPEN_REPO,
                   ID_BTN_SAVE_LOG, ID_BTN_COPY_LOG}) {
        SetDlgItemTextW(g_hwnd, id, UiText(id));
    }
    InvalidateRect(g_hwnd, nullptr, TRUE);
}

void create_controls(HWND hwnd) {
    // Header (68 px)
    make_ctrl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 0, ID_TITLE, 20, 8, 520, 30, g_font_title, hwnd);
    make_ctrl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, ID_SUBTITLE, 22, 41, 690, 18, g_font_sub, hwnd);
    make_ctrl(L"STATIC", L"", SS_RIGHT | SS_NOPREFIX, 0, ID_LANG_LABEL, 650, 23, 70, 18, g_font_sub, hwnd);
    HWND combo = CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
                                 S(724), S(19), S(140), S(180), hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_LANG_COMBO)), g_inst, nullptr);
    SendMessageW(combo, WM_SETFONT, reinterpret_cast<WPARAM>(g_font_edit), TRUE);
    SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"English"));
    SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"简体中文"));
    SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"繁體中文"));
    SendMessageW(combo, CB_SETCURSEL, static_cast<WPARAM>(g_lang), 0);

    // Status card y96..196 (100 px)
    make_ctrl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 0, ID_SEC_STATUS, 20, 76, 300, 16, g_font_section, hwnd);
    make_ctrl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 0, ID_CAP_INSTALL, 32, 106, 104, 16, g_font_caption, hwnd);
    make_ctrl(L"STATIC", L"Checking...", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, ID_VAL_INSTALL, 142, 106, 608, 16, g_font_value, hwnd);
    make_ctrl(L"BUTTON", L"", BS_PUSHBUTTON | WS_TABSTOP, 0, ID_BTN_LOCATE, 766, 102, 86, 24, g_font_button, hwnd);
    make_ctrl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 0, ID_CAP_RUNTIME, 32, 130, 108, 16, g_font_caption, hwnd);
    make_ctrl(L"STATIC", L"Checking...", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, ID_VAL_RUNTIME, 142, 130, 290, 16, g_font_value, hwnd);
    make_ctrl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 0, ID_CAP_LICENSE, 452, 130, 104, 16, g_font_caption, hwnd);
    make_ctrl(L"STATIC", L"Checking...", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, ID_VAL_LICENSE, 562, 130, 293, 16, g_font_value, hwnd);
    make_ctrl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 0, ID_CAP_PROCESS, 32, 154, 108, 16, g_font_caption, hwnd);
    make_ctrl(L"STATIC", L"Checking...", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, ID_VAL_PROCESS, 142, 154, 290, 16, g_font_value, hwnd);
    make_ctrl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 0, ID_CAP_SNAPSHOT, 452, 154, 104, 16, g_font_caption, hwnd);
    make_ctrl(L"STATIC", L"Checking...", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, ID_VAL_SNAPSHOT, 562, 154, 293, 16, g_font_value, hwnd);
    make_ctrl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 0, ID_CAP_HELPER, 32, 178, 108, 16, g_font_caption, hwnd);
    make_ctrl(L"STATIC", L"Checking...", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, ID_VAL_HELPER, 142, 178, 300, 16, g_font_value, hwnd);

    // Identity card y226..326
    make_ctrl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 0, ID_SEC_IDENTITY, 20, 206, 360, 16, g_font_section, hwnd);
    make_ctrl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 0, ID_LBL_FIRST, 32, 234, 170, 15, g_font_caption, hwnd);
    make_ctrl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 0, ID_LBL_LAST, 211, 234, 170, 15, g_font_caption, hwnd);
    make_ctrl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 0, ID_LBL_EMAIL, 390, 234, 230, 15, g_font_caption, hwnd);
    make_ctrl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 0, ID_LBL_SERIAL, 634, 234, 210, 15, g_font_caption, hwnd);
    make_ctrl(L"EDIT", L"", ES_LEFT | ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, ID_EDIT_FIRST, 32, 251, 167, 24, g_font_edit, hwnd);
    make_ctrl(L"EDIT", L"", ES_LEFT | ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, ID_EDIT_LAST, 211, 251, 167, 24, g_font_edit, hwnd);
    make_ctrl(L"EDIT", L"", ES_LEFT | ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, ID_EDIT_EMAIL, 390, 251, 232, 24, g_font_edit, hwnd);
    make_ctrl(L"EDIT", L"", ES_LEFT | ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, ID_EDIT_SERIAL, 634, 251, 214, 24, g_font_edit, hwnd);
    make_ctrl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, ID_HINT_IDENTITY, 32, 283, 816, 16, g_font_small, hwnd);

    // Actions card y356..488
    make_ctrl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 0, ID_SEC_ACTIONS, 20, 338, 300, 16, g_font_section, hwnd);
    HWND start = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                 S(32), S(367), S(214), S(34), hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_BTN_START)), g_inst, nullptr);
    SendMessageW(start, WM_SETFONT, reinterpret_cast<WPARAM>(g_font_primary), TRUE);
    make_ctrl(L"BUTTON", L"", BS_PUSHBUTTON | WS_TABSTOP, 0, ID_BTN_STOP, 254, 367, 194, 34, g_font_button, hwnd);
    make_ctrl(L"BUTTON", L"", BS_PUSHBUTTON | WS_TABSTOP, 0, ID_BTN_ACTIVATE, 456, 367, 194, 34, g_font_button, hwnd);
    make_ctrl(L"BUTTON", L"", BS_PUSHBUTTON | WS_TABSTOP, 0, ID_BTN_DEPLOY, 658, 367, 192, 34, g_font_button, hwnd);
    make_ctrl(L"BUTTON", L"", BS_PUSHBUTTON | WS_TABSTOP, 0, ID_BTN_REBUILD, 32, 409, 214, 32, g_font_button, hwnd);
    make_ctrl(L"BUTTON", L"", BS_PUSHBUTTON | WS_TABSTOP, 0, ID_BTN_INSTALL, 254, 409, 194, 32, g_font_button, hwnd);
    make_ctrl(L"BUTTON", L"", BS_PUSHBUTTON | WS_TABSTOP, 0, ID_BTN_RESTORE, 456, 409, 194, 32, g_font_button, hwnd);
    make_ctrl(L"BUTTON", L"", BS_PUSHBUTTON | WS_TABSTOP, 0, ID_BTN_VERIFY, 658, 409, 192, 32, g_font_button, hwnd);
    make_ctrl(L"BUTTON", L"", BS_PUSHBUTTON | WS_TABSTOP, 0, ID_BTN_OPEN_RUNTIME, 32, 449, 214, 30, g_font_button, hwnd);
    make_ctrl(L"BUTTON", L"", BS_PUSHBUTTON | WS_TABSTOP, 0, ID_BTN_OPEN_REPO, 254, 449, 194, 30, g_font_button, hwnd);
    make_ctrl(L"BUTTON", L"", BS_PUSHBUTTON | WS_TABSTOP, 0, ID_BTN_SAVE_LOG, 456, 449, 194, 30, g_font_button, hwnd);
    make_ctrl(L"BUTTON", L"", BS_PUSHBUTTON | WS_TABSTOP, 0, ID_BTN_COPY_LOG, 658, 449, 192, 30, g_font_button, hwnd);

    // Log card / area
    make_ctrl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 0, ID_SEC_LOG, 20, 498, 300, 16, g_font_section, hwnd);
    HWND log = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                               WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | ES_NOHIDESEL,
                               S(18), S(516), S(844), S(102), hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_LOG)), g_inst, nullptr);
    SendMessageW(log, WM_SETFONT, reinterpret_cast<WPARAM>(g_font_log), TRUE);
    SendMessageW(log, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(S(6), S(6)));
    make_ctrl(L"STATIC", L"Ready", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, ID_BOTTOM_STATUS, 20, 624, 838, 16, g_font_small, hwnd);
    apply_language_texts();
}

void draw_primary_button(const DRAWITEMSTRUCT* dis) {
    bool pressed = (dis->itemState & ODS_SELECTED) != 0;
    bool disabled = (dis->itemState & ODS_DISABLED) != 0;
    COLORREF fill = disabled ? RGB(148, 163, 184) : (pressed ? RGB(29, 78, 216) : RGB(37, 99, 235));
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, fill);
    HGDIOBJ oldb = SelectObject(dis->hDC, br);
    HGDIOBJ oldp = SelectObject(dis->hDC, pen);
    RoundRect(dis->hDC, dis->rcItem.left, dis->rcItem.top, dis->rcItem.right, dis->rcItem.bottom, S(8), S(8));
    SelectObject(dis->hDC, oldp);
    SelectObject(dis->hDC, oldb);
    DeleteObject(pen);
    DeleteObject(br);
    wchar_t text[160]{};
    GetWindowTextW(dis->hwndItem, text, 160);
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
    RECT header{0, 0, rc.right, S(68)};
    FillRect(hdc, &header, g_header_brush);
    RECT accent{0, S(68), rc.right, S(71)};
    HBRUSH accent_br = CreateSolidBrush(kAccentColor);
    FillRect(hdc, &accent, accent_br);
    DeleteObject(accent_br);
    auto card = [&](int x, int y, int w, int h) {
        HBRUSH br = static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH));
        HPEN pen = CreatePen(PS_SOLID, 1, kBorderColor);
        HGDIOBJ ob = SelectObject(hdc, br);
        HGDIOBJ op = SelectObject(hdc, pen);
        RoundRect(hdc, S(x), S(y), S(x + w), S(y + h), S(14), S(14));
        SelectObject(hdc, op);
        SelectObject(hdc, ob);
        DeleteObject(pen);
    };
    card(18, 96, 844, 100);
    card(18, 226, 844, 100);
    card(18, 356, 844, 132);
    EndPaint(hwnd, &ps);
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
    ofn.lpstrTitle = TR(L"Save activity log", L"保存活动日志", L"儲存活動日誌");
    if (!GetSaveFileNameW(&ofn)) return;
    std::wstring text = get_text(ID_LOG);
    std::string bytes = to_utf8_bytes(text);
    std::ofstream f(fs::path(file), std::ios::binary | std::ios::trunc);
    if (!f) {
        MessageBoxW(g_hwnd, TR(L"Cannot write the selected file.", L"无法写入所选文件。", L"無法寫入所選檔案。"), kAppTitle, MB_OK | MB_ICONERROR);
        return;
    }
    const unsigned char bom[3] = {0xEF, 0xBB, 0xBF};
    f.write(reinterpret_cast<const char*>(bom), 3);
    f.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    append_log(L"[" + now_stamp() + L"] " + TR(L"Log saved to ", L"日志已保存到 ", L"日誌已儲存到 ") + file + L"\r\n");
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
    append_log(L"[" + now_stamp() + L"] " + TR(L"Activity log copied to clipboard.\r\n", L"活动日志已复制到剪贴板。\r\n", L"活動日誌已複製到剪貼簿。\r\n"));
}

void locate_idman() {
    wchar_t file[MAX_PATH] = L"";
    std::wstring init = g_install_dir.empty() ? L"C:\\Program Files (x86)\\Internet Download Manager" : g_install_dir;
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_hwnd;
    ofn.lpstrFilter = L"IDMan.exe\0IDMan.exe\0Executable files (*.exe)\0*.exe\0All files (*.*)\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrInitialDir = init.c_str();
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    ofn.lpstrTitle = TR(L"Locate the installed IDMan.exe", L"定位已安装的 IDMan.exe", L"定位已安裝的 IDMan.exe");
    if (!GetOpenFileNameW(&ofn)) return;
    fs::path selected(file);
    if (_wcsicmp(selected.filename().c_str(), L"IDMan.exe") != 0) {
        MessageBoxW(g_hwnd, TR(L"Please select IDMan.exe inside the IDM installation directory.", L"请选择 IDM 安装目录中的 IDMan.exe。", L"請選擇 IDM 安裝目錄中的 IDMan.exe。"),
                    kAppTitle, MB_OK | MB_ICONWARNING);
        return;
    }
    std::wstring h = sha256_of(selected.wstring());
    if (h != kSourceSha && h != kPatchedSha) {
        MessageBoxW(g_hwnd, TR(L"The selected IDMan.exe is not the supported IDM 6.43.21.8 build or this project's patched build.", L"所选 IDMan.exe 不是受支持的 IDM 6.43.21.8 原版，也不是本项目的补丁版本。", L"所選 IDMan.exe 不是受支援的 IDM 6.43.21.8 原版，也不是本專案的補丁版本。"),
                    kAppTitle, MB_OK | MB_ICONERROR);
        return;
    }
    g_install_override = selected.parent_path().wstring();
    g_install_dir = g_install_override;
    save_settings();
    append_log(L"[" + now_stamp() + L"] " + TR(L"Install location locked to: ", L"安装位置已手动指定：", L"安裝位置已手動指定：") + g_install_dir + L"\r\n");
    refresh_status();
}

LRESULT handle_command(int id, int code) {
    if (id == ID_LANG_COMBO && code == CBN_SELCHANGE) {
        int sel = static_cast<int>(SendDlgItemMessageW(g_hwnd, ID_LANG_COMBO, CB_GETCURSEL, 0, 0));
        if (sel >= 0 && sel <= 2 && sel != static_cast<int>(g_lang) && !g_busy.load()) {
            g_lang = static_cast<Lang>(sel);
            save_settings();
            rebuild_fonts();
            apply_fonts();
            apply_language_texts();
            refresh_status();
            reset_intro_log();
        }
        return 0;
    }
    if (code != BN_CLICKED) return 0;
    switch (id) {
        case ID_BTN_START: run_cli_async(L"start " + identity_args() + install_arg(), ID_ACT_START, UiText(ID_BTN_START)); break;
        case ID_BTN_STOP: run_cli_async(L"stop", ID_ACT_STOP, UiText(ID_BTN_STOP)); break;
        case ID_BTN_ACTIVATE: run_cli_async(L"activate " + identity_args(), ID_ACT_ACTIVATE, UiText(ID_BTN_ACTIVATE)); break;
        case ID_BTN_DEPLOY: run_cli_async(L"deploy" + install_arg(), ID_ACT_DEPLOY, UiText(ID_BTN_DEPLOY)); break;
        case ID_BTN_REBUILD: run_cli_async(L"build" + install_arg(), ID_ACT_REBUILD, UiText(ID_BTN_REBUILD)); break;
        case ID_BTN_VERIFY: run_cli_async(L"status" + install_arg(), ID_ACT_VERIFY, UiText(ID_BTN_VERIFY)); break;
        case ID_BTN_LOCATE: if (!g_busy.load()) locate_idman(); break;
        case ID_BTN_INSTALL:
            if (MessageBoxW(g_hwnd,
                    TR(L"Replace the installed IDMan.exe with the patched build?\n\nThe original file is backed up first. This operation requires Administrator rights.",
                       L"要用补丁版替换已安装的 IDMan.exe 吗？\n\n程序会先备份原文件。此操作需要管理员权限。",
                       L"要用補丁版取代已安裝的 IDMan.exe 嗎？\n\n程式會先備份原始檔案。此操作需要管理員權限。"),
                    kAppTitle, MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES)
                run_cli_async(L"install" + target_arg(), ID_ACT_INSTALL, UiText(ID_BTN_INSTALL));
            break;
        case ID_BTN_RESTORE:
            if (MessageBoxW(g_hwnd,
                    TR(L"Restore the original registry values from the per-user snapshot?\n\nStop the patched IDM first. The original installed binary is never modified unless you used Install In-Place.",
                       L"要从每用户快照恢复原始注册表值吗？\n\n请先停止补丁版 IDM。除非使用过“就地安装”，否则原安装目录中的文件不会被修改。",
                       L"要從每使用者快照還原原始登錄表值嗎？\n\n請先停止補丁版 IDM。除非使用過「就地安裝」，否則原安裝目錄中的檔案不會被修改。"),
                    kAppTitle, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES)
                run_cli_async(L"restore", ID_ACT_RESTORE, UiText(ID_BTN_RESTORE));
            break;
        case ID_BTN_OPEN_RUNTIME: {
            std::wstring dir = fs::path(g_runtime_exe).parent_path().wstring();
            if (fs::exists(fs::path(dir))) ShellExecuteW(g_hwnd, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            else append_log(L"[" + now_stamp() + L"] " + TR(L"Runtime folder does not exist yet. Use Deploy or Start first.\r\n", L"运行目录尚不存在，请先执行部署或启动。\r\n", L"執行目錄尚不存在，請先執行部署或啟動。\r\n"));
            break;
        }
        case ID_BTN_OPEN_REPO: ShellExecuteW(g_hwnd, L"open", g_repo_dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL); break;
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
            g_tip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
                                    CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, hwnd, nullptr, g_inst, nullptr);
            if (g_tip) {
                TOOLINFOW ti{};
                ti.cbSize = sizeof(ti);
                ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
                ti.hwnd = hwnd;
                ti.uId = reinterpret_cast<UINT_PTR>(GetDlgItem(hwnd, ID_VAL_INSTALL));
                g_tip_text = L"";
                ti.lpszText = g_tip_text.data();
                SendMessageW(g_tip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&ti));
            }
            load_identity_from_registry();
            refresh_status();
            reset_intro_log();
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
            if (id == ID_LOG) { SetTextColor(hdc, kLogText); SetBkColor(hdc, kLogBg); return reinterpret_cast<LRESULT>(g_log_brush); }
            SetBkMode(hdc, TRANSPARENT);
            if (id == ID_TITLE) { SetTextColor(hdc, RGB(255, 255, 255)); return reinterpret_cast<LRESULT>(g_header_brush); }
            if (id == ID_SUBTITLE) { SetTextColor(hdc, RGB(203, 213, 225)); return reinterpret_cast<LRESULT>(g_header_brush); }
            if (id == ID_LANG_LABEL) { SetTextColor(hdc, RGB(203, 213, 225)); return reinterpret_cast<LRESULT>(g_header_brush); }
            if (id == ID_SEC_STATUS || id == ID_SEC_IDENTITY || id == ID_SEC_ACTIONS || id == ID_SEC_LOG) {
                SetTextColor(hdc, RGB(30, 64, 175));
                return reinterpret_cast<LRESULT>(g_body_brush);
            }
            if (id == ID_BOTTOM_STATUS) { SetTextColor(hdc, kMutedColor); return reinterpret_cast<LRESULT>(g_body_brush); }
            auto it = g_value_colors.find(id);
            if (it != g_value_colors.end()) { SetTextColor(hdc, it->second); return reinterpret_cast<LRESULT>(g_card_brush); }
            SetTextColor(hdc, (id >= ID_CAP_INSTALL && id <= ID_CAP_HELPER) ? kMutedColor : kTextColor);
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
            if (exit_code == 0) append_log(L"[" + now_stamp() + L"] [" + action_display(action) + TR(L"] completed successfully.\r\n", L"] 执行成功。\r\n", L"] 執行成功。\r\n"));
            else append_log(L"[" + now_stamp() + L"] [" + action_display(action) + TR(L"] failed, exit code ", L"] 执行失败，退出码 ", L"] 執行失敗，結束碼 ") + std::to_wstring(exit_code) + L".\r\n");
            if (action == ID_ACT_RESTORE && exit_code == 0) load_identity_from_registry();
            set_controls_enabled(true);
            refresh_status();
            return 0;
        }
        case WM_CLOSE:
            if (g_busy.load()) {
                MessageBoxW(hwnd, TR(L"An operation is still running. Please wait for it to finish before closing.", L"仍有操作正在进行，请等待完成后再关闭。", L"仍有操作正在進行，請等待完成後再關閉。"),
                            kAppTitle, MB_OK | MB_ICONINFORMATION);
                return 0;
            }
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void cleanup_gdi() {
    destroy_fonts();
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

    g_tool_dir = exe_dir();
    g_cli = g_tool_dir + L"\\idm_patcher.exe";
    std::wstring lad = local_appdata();
    g_runtime_dir = lad + L"\\Programs\\IDM-Reverse\\IDM";
    g_runtime_exe = g_runtime_dir + L"\\IDMan.exe";
    g_state_path = lad + L"\\IDM-Reverse\\state\\original_state.ini";
    g_settings_path = lad + L"\\IDM-Reverse\\state\\gui.ini";
    g_repo_dir = g_tool_dir;
    std::error_code ec;
    fs::path parent = fs::path(g_tool_dir).parent_path();
    if (fs::exists(parent / L"README.md", ec)) g_repo_dir = parent.wstring();

    detect_language_from_windows();
    load_settings();
    g_body_brush = CreateSolidBrush(kBodyColor);
    g_card_brush = CreateSolidBrush(RGB(255, 255, 255));
    g_header_brush = CreateSolidBrush(kHeaderColor);
    g_log_brush = CreateSolidBrush(kLogBg);
    rebuild_fonts();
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

    // Compact logical layout: 880 x 650 client pixels, DPI-scaled.
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    DWORD exstyle = WS_EX_APPWINDOW;
    RECT wr{0, 0, S(880), S(650)};
    AdjustWindowRectEx(&wr, style, FALSE, exstyle);
    int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
    int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    int wx = (sw - ww) / 2, wy = (sh - wh) / 2;
    if (wy < 8) wy = 8;
    std::wstring title = L"IDM Patch Studio  v" + std::wstring(kVersion) + TR(L"  -  Native IDM Patch", L"  -  原生 IDM 补丁工具", L"  -  原生 IDM 補丁工具");
    g_hwnd = CreateWindowExW(exstyle, wc.lpszClassName, title.c_str(), style, wx, wy, ww, wh, nullptr, nullptr, inst, nullptr);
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
