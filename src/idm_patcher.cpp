// idm_patcher.cpp - native Win32/Win64 command-line tool for the IDM 6.43.21.8
// registration-bypass patch. No Python or third-party runtime is required.
//
// Build (x64 Native Tools Prompt):
//   cl /nologo /std:c++20 /O2 /MT /EHsc /DUNICODE /D_UNICODE idm_patcher.cpp ^
//      /Fe:idm_patcher.exe advapi32.lib bcrypt.lib
//
// Commands: keygen, build, deploy, activate, start, stop, restore, install, status, guard
//
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>
#include <bcrypt.h>
#include <sddl.h>

#include <algorithm>
#include <cwctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "bcrypt.lib")

namespace fs = std::filesystem;

namespace {

constexpr const wchar_t* kVersion = L"1.5.0-native";
constexpr const wchar_t* kSourceSha =
    L"b5d1156cf5c2503bc87fc8a43a9ba9d87adb21fe7e00d4fd0839fed14f0601b2";
constexpr const wchar_t* kPatchedSha =
    L"8d59018dc9703259a586fb56a304ac0f94e5c061c2edd205749b1e636a1f82e5";
constexpr const wchar_t* kDefaultInstall =
    L"C:\\Program Files (x86)\\Internet Download Manager";
constexpr const wchar_t* kMainKey = L"Software\\DownloadManager";
constexpr const wchar_t* kRunKey =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr const wchar_t* kGuardRunValue = L"IDMGuard";
constexpr const wchar_t* kGuardMutex = L"Local\\IDMPatchStudioGuardMutex_v1";
constexpr const wchar_t* kGuardStopEvent = L"Local\\IDMPatchStudioGuardStop_v1";
constexpr const wchar_t* kGuardTaskName = L"IDMPatchStudioGuard";

fs::path exe_dir();
bool launch_process(const fs::path& exe, const fs::path& cwd, DWORD& pid);
std::vector<std::pair<DWORD, std::wstring>> list_idman_processes();
void ensure_guard(const fs::path& state_path, const fs::path& dest, const fs::path& patched,
                  bool autostart_runtime);
void signal_guard_stop();
bool delete_guard_task();

const wchar_t* const kHiddenGuids[] = {
    L"{79873CC5-3951-43ED-BDF9-D8759474B6FD}",
    L"{07999AC3-058B-40BF-984F-69EB1E554CA7}",
    L"{E6871B76-C3C8-44DD-B947-ABFFE144860D}",
    L"{84797876-C678-1780-A556-0CD06786780F}",
};

const wchar_t* const kHiddenValues[] = {
    L"MData", L"Version", L"Version32", L"bshexmsg", L"Therad", L"Model",
};

const wchar_t* const kMainValues[] = {
    L"FName", L"LName", L"Email", L"Serial", L"ExePath", L"idmvers",
    L"radxcnt", L"nExpDt", L"nLst", L"bshexmsg", L"CheckUpdtVM",
};

struct AppError : std::runtime_error {
    explicit AppError(const std::string& s) : std::runtime_error(s) {}
};

std::string to_narrow(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()),
                                nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()),
                        s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring hex_bytes(const uint8_t* data, size_t len) {
    static const wchar_t* digits = L"0123456789abcdef";
    std::wstring out;
    out.reserve(len * 2);
    for (size_t i = 0; i < len; ++i) {
        out.push_back(digits[data[i] >> 4]);
        out.push_back(digits[data[i] & 0xF]);
    }
    return out;
}

std::vector<uint8_t> from_hex(const std::wstring& h) {
    if (h.size() % 2) throw AppError("internal: odd hex length");
    auto nibble = [](wchar_t c) -> int {
        if (c >= L'0' && c <= L'9') return c - L'0';
        if (c >= L'a' && c <= L'f') return c - L'a' + 10;
        if (c >= L'A' && c <= L'F') return c - L'A' + 10;
        throw AppError("internal: bad hex digit");
    };
    std::vector<uint8_t> out(h.size() / 2);
    for (size_t i = 0; i < out.size(); ++i) {
        out[i] = static_cast<uint8_t>((nibble(h[2 * i]) << 4) | nibble(h[2 * i + 1]));
    }
    return out;
}

uint32_t rd32(const std::vector<uint8_t>& d, size_t off) {
    if (off + 4 > d.size()) throw AppError("truncated PE image");
    return static_cast<uint32_t>(d[off]) | (static_cast<uint32_t>(d[off + 1]) << 8) |
           (static_cast<uint32_t>(d[off + 2]) << 16) | (static_cast<uint32_t>(d[off + 3]) << 24);
}

void wr32(std::vector<uint8_t>& d, size_t off, uint32_t v) {
    if (off + 4 > d.size()) throw AppError("truncated PE image");
    d[off] = static_cast<uint8_t>(v & 0xFF);
    d[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFF);
    d[off + 2] = static_cast<uint8_t>((v >> 16) & 0xFF);
    d[off + 3] = static_cast<uint8_t>((v >> 24) & 0xFF);
}

std::vector<uint8_t> read_file(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) throw AppError("cannot open file for reading: " + to_narrow(p.wstring()));
    f.seekg(0, std::ios::end);
    std::streamoff n = f.tellg();
    if (n < 0) throw AppError("cannot determine file size: " + to_narrow(p.wstring()));
    f.seekg(0, std::ios::beg);
    std::vector<uint8_t> d(static_cast<size_t>(n));
    if (n > 0) f.read(reinterpret_cast<char*>(d.data()), n);
    if (!f) throw AppError("read failed: " + to_narrow(p.wstring()));
    return d;
}

void write_file(const fs::path& p, const void* data, size_t len) {
    std::error_code ec;
    if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    if (!f) throw AppError("cannot open file for writing: " + to_narrow(p.wstring()));
    if (len) f.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(len));
    if (!f) throw AppError("write failed: " + to_narrow(p.wstring()));
}

std::wstring sha256_file(const fs::path& p) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    auto close_alg = [&]() {
        if (hash) { BCryptDestroyHash(hash); hash = nullptr; }
        if (alg) { BCryptCloseAlgorithmProvider(alg, 0); alg = nullptr; }
    };
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
        throw AppError("BCryptOpenAlgorithmProvider failed");
    DWORD obj_len = 0, cb = 0, hash_len = 0;
    if (BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&obj_len),
                          sizeof(obj_len), &cb, 0) < 0 ||
        BCryptGetProperty(alg, BCRYPT_HASH_LENGTH, reinterpret_cast<PUCHAR>(&hash_len),
                          sizeof(hash_len), &cb, 0) < 0) {
        close_alg();
        throw AppError("BCryptGetProperty failed");
    }
    std::vector<UCHAR> obj(obj_len), digest(hash_len);
    if (BCryptCreateHash(alg, &hash, obj.data(), static_cast<ULONG>(obj.size()),
                         nullptr, 0, 0) < 0) {
        close_alg();
        throw AppError("BCryptCreateHash failed");
    }
    std::ifstream f(p, std::ios::binary);
    if (!f) { close_alg(); throw AppError("cannot open file for hashing: " + to_narrow(p.wstring())); }
    std::vector<char> buf(1 << 20);
    while (f) {
        f.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        std::streamsize got = f.gcount();
        if (got > 0 && BCryptHashData(hash, reinterpret_cast<PUCHAR>(buf.data()),
                                      static_cast<ULONG>(got), 0) < 0) {
            close_alg();
            throw AppError("BCryptHashData failed");
        }
    }
    if (!f.eof()) { close_alg(); throw AppError("read error while hashing"); }
    if (BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) < 0) {
        close_alg();
        throw AppError("BCryptFinishHash failed");
    }
    close_alg();
    return hex_bytes(digest.data(), digest.size());
}

size_t rva_to_offset(const std::vector<uint8_t>& d, uint32_t rva) {
    if (d.size() < 0x100) throw AppError("file too small to be a PE image");
    if (d[0] != 'M' || d[1] != 'Z') throw AppError("not a PE image (missing MZ)");
    uint32_t e = rd32(d, 0x3C);
    if (static_cast<uint64_t>(e) + 24 > d.size()) throw AppError("invalid PE header offset");
    uint16_t nsec = static_cast<uint16_t>(d[e + 6] | (d[e + 7] << 8));
    uint16_t optsize = static_cast<uint16_t>(d[e + 20] | (d[e + 21] << 8));
    size_t so = static_cast<size_t>(e) + 24 + optsize;
    for (uint16_t i = 0; i < nsec; ++i) {
        size_t s = so + 40ULL * i;
        if (s + 40 > d.size()) throw AppError("truncated section table");
        uint32_t vsize = rd32(d, s + 8);
        uint32_t va = rd32(d, s + 12);
        uint32_t rsize = rd32(d, s + 16);
        uint32_t roff = rd32(d, s + 20);
        uint32_t span = std::max(vsize, rsize);
        if (rva >= va && rva - va < span) return static_cast<size_t>(rva - va) + roff;
    }
    throw AppError("RVA is not mapped by any PE section");
}

uint32_t pe_checksum(const std::vector<uint8_t>& d, size_t ck_off) {
    uint32_t c = 0;
    for (size_t i = 0; i < d.size(); i += 4) {
        uint32_t v = 0;
        if (i != ck_off) {
            for (size_t j = 0; j < 4 && i + j < d.size(); ++j)
                v |= static_cast<uint32_t>(d[i + j]) << (8 * j);
        }
        c = c + (v & 0xFFFFu) + (v >> 16);
        c = (c & 0xFFFFu) + (c >> 16);
    }
    c = (c & 0xFFFFu) + (c >> 16);
    return c + static_cast<uint32_t>(d.size());
}

struct PatchDef {
    uint32_t rva;
    std::vector<uint8_t> old_bytes;
    std::vector<uint8_t> new_bytes;
    const wchar_t* note;
};

std::vector<PatchDef> patch_defs() {
    return {
        {0x46EDB4, from_hex(L"01000000"), from_hex(L"00000000"),
         L"dword_86EDB4 initial value: 1(Trial) -> 0(Full)"},
        {0x4FF47,
         from_hex(L"a1b4ed8600f7d81bc083e00f83c00f"),
         from_hex(L"b8ffffff7f90909090909090909090"),
         L"sub_44FF00 trial limit dword_86EDB8 -> 0x7FFFFFFF"},
        {0x125170, from_hex(L"558bec"), from_hex(L"31c0c3"),
         L"sub_525170 online serial-validation thread -> return 0"},
        {0x53B50, from_hex(L"558dac"), from_hex(L"31c0c3"),
         L"sub_453B50 startup licence/registration loader -> return 0 (no cache/registry adjudication)"},
    };
}

std::wstring build_patched(const fs::path& source, const fs::path& output) {
    std::vector<uint8_t> raw = read_file(source);
    std::wstring src_hash = sha256_file(source);
    if (src_hash != kSourceSha) {
        throw AppError("unsupported source build: sha256=" + to_narrow(src_hash) +
                       " (expected " + to_narrow(kSourceSha) + " for IDM 6.43.21.8)");
    }
    for (const auto& p : patch_defs()) {
        size_t off = rva_to_offset(raw, p.rva);
        if (off + p.old_bytes.size() > raw.size() ||
            std::memcmp(raw.data() + off, p.old_bytes.data(), p.old_bytes.size()) != 0) {
            throw AppError("unexpected original bytes at RVA 0x" + to_narrow(
                               [&] { std::wostringstream o; o << std::hex << std::uppercase << p.rva; return o.str(); }()));
        }
        std::memcpy(raw.data() + off, p.new_bytes.data(), p.new_bytes.size());
        std::wcout << L"[+] RVA 0x" << std::hex << std::uppercase << std::setw(8)
                   << std::setfill(L'0') << p.rva << L" -> file 0x" << std::setw(8) << off
                   << L": " << hex_bytes(p.old_bytes.data(), p.old_bytes.size()) << L" => "
                   << hex_bytes(p.new_bytes.data(), p.new_bytes.size()) << L"  (" << p.note
                   << L")\n" << std::dec << std::setfill(L' ');
    }
    uint32_t e = rd32(raw, 0x3C);
    size_t ck_off = static_cast<size_t>(e) + 24 + 64;
    if (ck_off + 4 > raw.size()) throw AppError("truncated optional header");
    wr32(raw, ck_off, 0);
    uint32_t ck = pe_checksum(raw, ck_off);
    wr32(raw, ck_off, ck);
    write_file(output, raw.data(), raw.size());
    std::wstring out_hash = sha256_file(output);
    if (out_hash != kPatchedSha) {
        throw AppError("patched output hash mismatch: " + to_narrow(out_hash));
    }
    std::wcout << L"[+] wrote " << output.wstring() << L" (" << raw.size() << L" bytes)\n"
               << L"    sha256 " << out_hash << L"\n    PE checksum 0x" << std::hex
               << std::uppercase << std::setw(8) << std::setfill(L'0') << ck << std::dec
               << std::setfill(L' ') << L"\n";
    return out_hash;
}

// ---------------------------------------------------------------------------
// Registry backup / activation / restore
// ---------------------------------------------------------------------------

struct RegValue {
    bool present = false;
    DWORD type = 0;
    std::vector<uint8_t> data;
};

struct BackupState {
    std::map<std::wstring, RegValue> main;
    RegValue run;
    std::map<std::wstring, std::map<std::wstring, RegValue>> hidden;
};

std::wstring win32_error_text(LONG err) {
    wchar_t* buf = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                       FORMAT_MESSAGE_IGNORE_INSERTS,
                   nullptr, static_cast<DWORD>(err), 0, reinterpret_cast<LPWSTR>(&buf), 0,
                   nullptr);
    std::wstring s = buf ? buf : L"unknown error";
    if (buf) LocalFree(buf);
    while (!s.empty() && (s.back() == L'\r' || s.back() == L'\n' || s.back() == L' '))
        s.pop_back();
    return s;
}

[[noreturn]] void throw_win32(const char* what, LONG err) {
    throw AppError(std::string(what) + " failed: " + to_narrow(win32_error_text(err)) +
                   " (" + std::to_string(err) + ")");
}

RegValue query_value(HKEY k, const wchar_t* name) {
    RegValue v;
    DWORD type = 0, cb = 0;
    LONG r = RegQueryValueExW(k, name, nullptr, &type, nullptr, &cb);
    if (r == ERROR_FILE_NOT_FOUND) return v;
    if (r != ERROR_SUCCESS) throw_win32("RegQueryValueExW(size)", r);
    std::vector<uint8_t> data(cb ? cb : 1);
    r = RegQueryValueExW(k, name, nullptr, &type, data.data(), &cb);
    if (r != ERROR_SUCCESS) throw_win32("RegQueryValueExW(data)", r);
    data.resize(cb);
    v.present = true;
    v.type = type;
    v.data = std::move(data);
    return v;
}

std::vector<std::wstring> enum_value_names(HKEY k) {
    std::vector<std::wstring> names;
    for (DWORD i = 0;; ++i) {
        std::vector<wchar_t> name(1024);
        DWORD cch = static_cast<DWORD>(name.size());
        LONG r = RegEnumValueW(k, i, name.data(), &cch, nullptr, nullptr, nullptr, nullptr);
        if (r == ERROR_NO_MORE_ITEMS) break;
        if (r == ERROR_MORE_DATA) {
            name.resize(cch + 1);
            cch = static_cast<DWORD>(name.size());
            r = RegEnumValueW(k, i, name.data(), &cch, nullptr, nullptr, nullptr, nullptr);
        }
        if (r != ERROR_SUCCESS) throw_win32("RegEnumValueW", r);
        names.emplace_back(name.data(), cch);
    }
    return names;
}

HKEY open_hidden_read(const wchar_t* guid) {
    HKEY k = nullptr;
    std::wstring sub = std::wstring(L"Software\\Classes\\CLSID\\") + guid;
    LONG r = RegOpenKeyExW(HKEY_CURRENT_USER, sub.c_str(), 0,
                           KEY_READ | KEY_WOW64_32KEY, &k);
    if (r == ERROR_FILE_NOT_FOUND) return nullptr;
    if (r != ERROR_SUCCESS) throw_win32("RegOpenKeyExW(hidden read)", r);
    return k;
}

HKEY open_hidden_write(const wchar_t* guid, bool create = false) {
    HKEY k = nullptr;
    std::wstring sub = std::wstring(L"Software\\Classes\\CLSID\\") + guid;
    LONG r;
    // IDM's hidden keys are ordinary per-user keys, but some builds/ACLs reject
    // KEY_ALL_ACCESS even though value writes are allowed. Request only what
    // this tool actually needs (query, enumerate and set/delete values).
    const REGSAM access = KEY_READ | KEY_SET_VALUE | KEY_WOW64_32KEY;
    if (create)
        r = RegCreateKeyExW(HKEY_CURRENT_USER, sub.c_str(), 0, nullptr, 0,
                            access, nullptr, &k, nullptr);
    else
        r = RegOpenKeyExW(HKEY_CURRENT_USER, sub.c_str(), 0, access, &k);
    if (r == ERROR_FILE_NOT_FOUND) return nullptr;
    if (r != ERROR_SUCCESS) throw_win32("open hidden key for write", r);
    return k;
}

BackupState take_snapshot() {
    BackupState st;
    HKEY k = nullptr;
    LONG r = RegOpenKeyExW(HKEY_CURRENT_USER, kMainKey, 0, KEY_READ, &k);
    if (r != ERROR_SUCCESS) throw_win32("RegOpenKeyExW(DownloadManager)", r);
    for (const wchar_t* name : kMainValues) st.main[name] = query_value(k, name);
    RegCloseKey(k);

    HKEY rk = nullptr;
    r = RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_READ, &rk);
    if (r == ERROR_SUCCESS) {
        st.run = query_value(rk, L"IDMan");
        RegCloseKey(rk);
    }

    for (const wchar_t* guid : kHiddenGuids) {
        auto& target = st.hidden[guid];
        HKEY hk = open_hidden_read(guid);
        if (!hk) continue;
        for (const auto& name : enum_value_names(hk)) target[name] = query_value(hk, name.c_str());
        RegCloseKey(hk);
    }
    return st;
}

std::vector<std::string> split_pipe(const std::string& line) {
    std::vector<std::string> out;
    size_t start = 0;
    while (true) {
        size_t pos = line.find('|', start);
        if (pos == std::string::npos) { out.push_back(line.substr(start)); break; }
        out.push_back(line.substr(start, pos - start));
        start = pos + 1;
    }
    return out;
}

std::string ascii(const std::wstring& w) {
    std::string s;
    s.reserve(w.size());
    for (wchar_t c : w) s.push_back(static_cast<char>(c & 0x7F));
    return s;
}

std::wstring from_ascii(const std::string& s) {
    return std::wstring(s.begin(), s.end());
}

void save_state(const fs::path& path, const BackupState& st) {
    std::ostringstream out;
    out << "# idm_patcher native backup state v1\n";
    for (const wchar_t* name : kMainValues) {
        auto it = st.main.find(name);
        RegValue empty;
        const RegValue& v = it == st.main.end() ? empty : it->second;
        out << "main|" << ascii(name) << "|";
        if (!v.present) out << "ABSENT\n";
        else out << v.type << "|" << ascii(hex_bytes(v.data.data(), v.data.size())) << "\n";
    }
    out << "run|";
    if (!st.run.present) out << "ABSENT\n";
    else out << st.run.type << "|" << ascii(hex_bytes(st.run.data.data(), st.run.data.size())) << "\n";
    for (const auto& [guid, values] : st.hidden) {
        for (const auto& [name, v] : values) {
            if (!v.present) continue;
            out << "hidden|" << ascii(guid) << "|" << ascii(name) << "|" << v.type << "|"
                << ascii(hex_bytes(v.data.data(), v.data.size())) << "\n";
        }
    }
    std::string text = out.str();
    write_file(path, text.data(), text.size());
}

BackupState load_state(const fs::path& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw AppError("cannot open backup state: " + to_narrow(path.wstring()));
    BackupState st;
    std::string line;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        auto fld = split_pipe(line);
        if (fld[0] == "main" && fld.size() >= 3) {
            RegValue v;
            if (fld[2] != "ABSENT") {
                if (fld.size() < 4) throw AppError("malformed main state line");
                v.present = true;
                v.type = static_cast<DWORD>(std::stoul(fld[2]));
                v.data = from_hex(from_ascii(fld[3]));
            }
            st.main[from_ascii(fld[1])] = std::move(v);
        } else if (fld[0] == "run" && fld.size() >= 2) {
            if (fld[1] != "ABSENT") {
                if (fld.size() < 3) throw AppError("malformed run state line");
                st.run.present = true;
                st.run.type = static_cast<DWORD>(std::stoul(fld[1]));
                st.run.data = from_hex(from_ascii(fld[2]));
            }
        } else if (fld[0] == "hidden" && fld.size() >= 5) {
            RegValue v;
            v.present = true;
            v.type = static_cast<DWORD>(std::stoul(fld[3]));
            v.data = from_hex(from_ascii(fld[4]));
            st.hidden[from_ascii(fld[1])][from_ascii(fld[2])] = std::move(v);
        }
    }
    return st;
}

BackupState load_or_snapshot(const fs::path& state_path) {
    if (fs::exists(state_path)) return load_state(state_path);
    BackupState st = take_snapshot();
    save_state(state_path, st);
    std::wcout << L"[*] saved original registry state -> " << state_path.wstring() << L"\n";
    return st;
}

void set_raw_value(HKEY k, const wchar_t* name, const RegValue& v) {
    if (!v.present) {
        LONG r = RegDeleteValueW(k, name);
        if (r != ERROR_SUCCESS && r != ERROR_FILE_NOT_FOUND)
            throw_win32("RegDeleteValueW", r);
        return;
    }
    DWORD cb = static_cast<DWORD>(v.data.size());
    LONG r = RegSetValueExW(k, name, 0, v.type, cb ? v.data.data() : nullptr, cb);
    if (r != ERROR_SUCCESS) throw_win32("RegSetValueExW(raw)", r);
}

int clean_cache() {
    int removed = 0;
    for (const wchar_t* guid : kHiddenGuids) {
        HKEY k = open_hidden_write(guid);
        if (!k) continue;
        for (const wchar_t* name : kHiddenValues) {
            if (RegDeleteValueW(k, name) == ERROR_SUCCESS) ++removed;
        }
        RegCloseKey(k);
    }
    HKEY main = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kMainKey, 0, KEY_SET_VALUE, &main) == ERROR_SUCCESS) {
        for (const wchar_t* name : {L"nExpDt", L"nLst", L"bshexmsg", L"CheckUpdtVM"}) {
            if (RegDeleteValueW(main, name) == ERROR_SUCCESS) ++removed;
        }
        RegCloseKey(main);
    }
    return removed;
}

void set_sz(HKEY k, const wchar_t* name, const std::wstring& value) {
    DWORD cb = static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t));
    LONG r = RegSetValueExW(k, name, 0, REG_SZ,
                            reinterpret_cast<const BYTE*>(value.c_str()), cb);
    if (r != ERROR_SUCCESS) throw_win32("RegSetValueExW(REG_SZ)", r);
}

void signal_guard_stop() {
    HANDLE ev = OpenEventW(EVENT_MODIFY_STATE, FALSE, kGuardStopEvent);
    if (ev) {
        SetEvent(ev);
        CloseHandle(ev);
    }
    HKEY run = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &run) == ERROR_SUCCESS) {
        RegDeleteValueW(run, kGuardRunValue);
        RegCloseKey(run);
    }
    delete_guard_task();
}

std::wstring quote_proc_arg(const std::wstring& s) {
    return L"\"" + s + L"\"";
}

std::wstring xml_escape(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size() + 16);
    for (wchar_t c : s) {
        switch (c) {
            case L'&': out += L"&amp;"; break;
            case L'<': out += L"&lt;"; break;
            case L'>': out += L"&gt;"; break;
            case L'"': out += L"&quot;"; break;
            case L'\'': out += L"&apos;"; break;
            default: out.push_back(c);
        }
    }
    return out;
}

DWORD run_tool_wait(const std::wstring& app, std::wstring cmd, DWORD timeout_ms) {
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(L'\0');
    if (!CreateProcessW(app.c_str(), buf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                        nullptr, nullptr, &si, &pi))
        return static_cast<DWORD>(-1);
    DWORD rc = static_cast<DWORD>(-1);
    DWORD waited = WaitForSingleObject(pi.hProcess, timeout_ms);
    if (waited == WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess, 0xFFFFFFFFu);
        WaitForSingleObject(pi.hProcess, 2000);
    } else {
        GetExitCodeProcess(pi.hProcess, &rc);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return rc;
}

fs::path system32_exe(const wchar_t* name) {
    wchar_t dir[MAX_PATH]{};
    UINT n = GetSystemDirectoryW(dir, MAX_PATH);
    if (!n || n >= MAX_PATH) return fs::path(name);
    return fs::path(std::wstring(dir, n)) / name;
}

std::wstring current_user_sid_string() {
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return {};
    DWORD len = 0;
    GetTokenInformation(tok, TokenUser, nullptr, 0, &len);
    std::vector<BYTE> buf(len);
    std::wstring result;
    if (len && GetTokenInformation(tok, TokenUser, buf.data(), len, &len)) {
        TOKEN_USER* tu = reinterpret_cast<TOKEN_USER*>(buf.data());
        LPWSTR sid = nullptr;
        if (ConvertSidToStringSidW(tu->User.Sid, &sid)) {
            result = sid;
            LocalFree(sid);
        }
    }
    CloseHandle(tok);
    return result;
}

bool register_guard_task(const fs::path& guard_exe, const std::wstring& args,
                         const fs::path& state_dir, std::wstring& detail) {
    std::wstring sid = current_user_sid_string();
    if (sid.empty()) {
        detail = L"cannot resolve current user SID";
        return false;
    }
    std::error_code ec;
    fs::create_directories(state_dir, ec);
    fs::path xml_path = state_dir / L"guard_task.xml";
    std::wstring xml;
    xml.reserve(4096);
    xml += L"<?xml version=\"1.0\" encoding=\"UTF-16\"?>\r\n";
    xml += L"<Task version=\"1.4\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">\r\n";
    xml += L"  <RegistrationInfo><Description>IDM Patch Studio per-user launch guard (optional repair component)</Description></RegistrationInfo>\r\n";
    xml += L"  <Triggers><LogonTrigger><Enabled>true</Enabled><UserId>" + xml_escape(sid) +
           L"</UserId></LogonTrigger></Triggers>\r\n";
    xml += L"  <Principals><Principal id=\"Author\"><UserId>" + xml_escape(sid) +
           L"</UserId><LogonType>InteractiveToken</LogonType><RunLevel>LeastPrivilege</RunLevel></Principal></Principals>\r\n";
    xml += L"  <Settings><MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>";
    xml += L"<DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>";
    xml += L"<StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>";
    xml += L"<AllowHardTerminate>true</AllowHardTerminate><StartWhenAvailable>true</StartWhenAvailable>";
    xml += L"<RunOnlyIfNetworkAvailable>false</RunOnlyIfNetworkAvailable>";
    xml += L"<ExecutionTimeLimit>PT0S</ExecutionTimeLimit><AllowStartOnDemand>true</AllowStartOnDemand>";
    xml += L"<Enabled>true</Enabled><Hidden>false</Hidden><RunOnlyIfIdle>false</RunOnlyIfIdle>";
    xml += L"<WakeToRun>false</WakeToRun><RestartOnFailure><Interval>PT1M</Interval><Count>255</Count></RestartOnFailure>";
    xml += L"<IdleSettings><StopOnIdleEnd>false</StopOnIdleEnd><RestartOnIdle>false</RestartOnIdle></IdleSettings>";
    xml += L"</Settings>\r\n";
    xml += L"  <Actions Context=\"Author\"><Exec><Command>" + xml_escape(guard_exe.wstring()) +
           L"</Command><Arguments>" + xml_escape(args) + L"</Arguments><WorkingDirectory>" +
           xml_escape(guard_exe.parent_path().wstring()) + L"</WorkingDirectory></Exec></Actions>\r\n";
    xml += L"</Task>\r\n";
    {
        std::ofstream f(xml_path.wstring(), std::ios::binary | std::ios::trunc);
        if (!f) {
            detail = L"cannot write task XML";
            return false;
        }
        const unsigned char bom[2] = {0xFF, 0xFE};
        f.write(reinterpret_cast<const char*>(bom), 2);
        f.write(reinterpret_cast<const char*>(xml.data()),
                static_cast<std::streamsize>(xml.size() * sizeof(wchar_t)));
        if (!f) {
            detail = L"cannot write task XML";
            return false;
        }
    }
    std::wstring cmd = L"schtasks.exe /Create /TN \"" + std::wstring(kGuardTaskName) +
                       L"\" /XML \"" + xml_path.wstring() + L"\" /F";
    DWORD rc = run_tool_wait(system32_exe(L"schtasks.exe").wstring(), cmd, 20000);
    fs::remove(xml_path, ec);
    if (rc != 0) {
        detail = L"schtasks /Create exit " + std::to_wstring(rc);
        return false;
    }
    return true;
}

bool run_guard_task() {
    std::wstring cmd = L"schtasks.exe /Run /TN \"" + std::wstring(kGuardTaskName) + L"\"";
    DWORD rc = run_tool_wait(system32_exe(L"schtasks.exe").wstring(), cmd, 10000);
    return rc == 0;
}

bool delete_guard_task() {
    std::wstring cmd = L"schtasks.exe /Delete /TN \"" + std::wstring(kGuardTaskName) + L"\" /F";
    DWORD rc = run_tool_wait(system32_exe(L"schtasks.exe").wstring(), cmd, 10000);
    return rc == 0;
}

bool wait_guard_mutex(bool want_present, DWORD timeout_ms) {
    ULONGLONG start = GetTickCount64();
    for (;;) {
        HANDLE h = OpenMutexW(SYNCHRONIZE, FALSE, kGuardMutex);
        bool present = h != nullptr;
        if (h) CloseHandle(h);
        if (present == want_present) return true;
        if (GetTickCount64() - start >= timeout_ms) return false;
        Sleep(50);
    }
}

DWORD find_runtime_pid(const fs::path& runtime) {
    std::error_code ec;
    fs::path want = fs::weakly_canonical(runtime, ec);
    if (ec) want = runtime;
    for (const auto& [pid, path] : list_idman_processes()) {
        fs::path have = fs::weakly_canonical(fs::path(path), ec);
        if (ec) have = fs::path(path);
        if (_wcsicmp(have.c_str(), want.c_str()) == 0) return pid;
    }
    return 0;
}

// Install a per-user, silent companion that turns any later launch of the
// untouched installed EXE into the patched runtime. It is registered as a
// per-user logon task and started through Task Scheduler, so it is not tied to
// the lifetime or job object of the shell that happened to run `start`.
void ensure_guard(const fs::path& state_path, const fs::path& dest, const fs::path& patched,
                  bool autostart_runtime) {
    fs::path guard_exe = exe_dir() / L"idm_guard.exe";
    if (!fs::exists(guard_exe)) return;
    std::wstring guard_args = L"guard --state " + quote_proc_arg(state_path.wstring()) +
                              L" --dest " + quote_proc_arg(dest.wstring()) + L" --patched " +
                              quote_proc_arg(patched.wstring());
    std::wstring task_args = guard_args + L" --autostart 1";
    std::wstring run_command = quote_proc_arg(guard_exe.wstring()) + L" " + task_args;
    HKEY run = nullptr;
    LONG r = RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr,
                             &run, nullptr);
    if (r == ERROR_SUCCESS) {
        DWORD cb = static_cast<DWORD>((run_command.size() + 1) * sizeof(wchar_t));
        RegSetValueExW(run, kGuardRunValue, 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(run_command.c_str()), cb);
        RegCloseKey(run);
    }

    HANDLE existing = OpenMutexW(SYNCHRONIZE, FALSE, kGuardMutex);
    bool have_existing = existing != nullptr;
    if (existing) CloseHandle(existing);

    std::wstring detail;
    bool task_ok = register_guard_task(guard_exe, task_args, state_path.parent_path(), detail);
    if (!task_ok) {
        std::wcout << L"[!] scheduled guard task unavailable: " << detail
                   << L"; using direct guard launch\n";
    }

    if (!autostart_runtime) {
        if (have_existing) return;
        std::wstring cmd = quote_proc_arg(guard_exe.wstring()) + L" " + guard_args;
        std::vector<wchar_t> cmdbuf(cmd.begin(), cmd.end());
        cmdbuf.push_back(L'\0');
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        BOOL ok = CreateProcessW(guard_exe.wstring().c_str(), cmdbuf.data(), nullptr, nullptr,
                                 FALSE, CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP, nullptr,
                                 guard_exe.parent_path().wstring().c_str(), &si, &pi);
        if (ok) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            std::wcout << L"[+] background guard armed: " << guard_exe.wstring() << L"\n";
        }
        return;
    }

    if (have_existing) {
        HANDLE ev = OpenEventW(EVENT_MODIFY_STATE, FALSE, kGuardStopEvent);
        if (ev) {
            SetEvent(ev);
            CloseHandle(ev);
        }
        if (!wait_guard_mutex(false, 6000))
            std::wcout << L"[!] existing guard did not exit in time; requesting a fresh task instance\n";
    }

    bool started = false;
    if (task_ok) {
        if (run_guard_task()) {
            started = wait_guard_mutex(true, 10000);
        }
        if (!started) std::wcout << L"[!] Task Scheduler did not start the guard; trying direct launch\n";
    }
    if (!started) {
        std::wstring fallback_cmd = quote_proc_arg(guard_exe.wstring()) + L" " + task_args;
        std::vector<wchar_t> cmdbuf(fallback_cmd.begin(), fallback_cmd.end());
        cmdbuf.push_back(L'\0');
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        if (CreateProcessW(guard_exe.wstring().c_str(), cmdbuf.data(), nullptr, nullptr, FALSE,
                           CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP, nullptr,
                           guard_exe.parent_path().wstring().c_str(), &si, &pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            started = wait_guard_mutex(true, 4000);
        }
    }
    if (started) {
        std::wcout << L"[+] background guard armed as per-user scheduled task (detached from this shell)\n";
    } else {
        std::wcout << L"[!] could not confirm background guard startup; startup task will retry at next sign-in\n";
    }

    DWORD pid = 0;
    ULONGLONG t0 = GetTickCount64();
    while (GetTickCount64() - t0 < 12000) {
        pid = find_runtime_pid(dest / L"IDMan.exe");
        if (pid) break;
        Sleep(100);
    }
    if (pid) {
        std::wcout << L"[+] started patched IDM, pid " << pid << L"\n";
        return;
    }
    if (launch_process(dest / L"IDMan.exe", dest, pid)) {
        std::wcout << L"[+] started patched IDM directly, pid " << pid << L"\n";
    } else {
        std::wcout << L"[!] guard started but patched IDM did not launch (error " << GetLastError()
                   << ")\n";
    }
}

struct Identity {
    std::wstring first, last, email, serial;
};

Identity default_identity() {
    return {L"Codex", L"Research", L"codex@example.invalid", L"Q7MRT-4VXKP-9HZND-2WCFJ"};
}

// ---------------------------------------------------------------------------
// Local serial generator (reverse-engineered from sub_525240 / dialog OnOk)
// ---------------------------------------------------------------------------

// The stock registration dialog maps the 36-character alphabet into base-37
// digits and requires each 5-character group to be nonzero and divisible by
// 43, 23, 17 and 53 respectively. These checks are only the dialog's local
// format/typo filter; a genuine license also requires server authorization.
constexpr char kSerialAlphabet[] = "2YOPB3AQCVUXMNRS97WE0IZD4KLFGHJ8165T";
constexpr uint32_t kGroupDivisors[] = {43, 23, 17, 53};

uint32_t random_u32() {
    uint32_t value = 0;
    NTSTATUS st = BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(&value), sizeof(value),
                                  BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    if (st != 0) throw AppError("BCryptGenRandom failed: " + std::to_string(st));
    return value;
}

// Uniform in [0, bound); rejection sampling removes modulo bias.
uint32_t random_below(uint32_t bound) {
    if (bound == 0) throw AppError("random_below: zero bound");
    uint64_t range = 1ull << 32;
    uint64_t limit = range - (range % bound);
    for (;;) {
        uint32_t v = random_u32();
        if (v < limit) return static_cast<uint32_t>(v % bound);
    }
}

std::string make_serial_group(uint32_t divisor) {
    // sub_525240 accumulates five digits in base 37, but its alphabet has only
    // 36 symbols (digit values 0..35). Pick the first four digits randomly,
    // then solve for the fifth digit that makes the accumulated value divisible
    // by the group's modulus. For moduli 43/53 the residue may be 36..52, in
    // which case this prefix has no valid symbol; retry.
    for (;;) {
        uint32_t digits[5]{};
        uint32_t prefix = 0;
        for (int i = 0; i < 4; ++i) {
            digits[i] = random_below(36);
            prefix = prefix * 37 + digits[i];
        }
        uint32_t last = (divisor - (prefix * 37) % divisor) % divisor;
        if (last > 35) continue;
        digits[4] = last;
        uint32_t value = prefix * 37 + last;
        if (value == 0) continue;  // dialog requires a nonzero group
        std::string group;
        group.reserve(5);
        for (int i = 0; i < 5; ++i) group.push_back(kSerialAlphabet[digits[i]]);
        return group;
    }
}

std::string generate_serial() {
    std::string serial;
    for (size_t i = 0; i < 4; ++i) {
        if (i) serial.push_back('-');
        serial += make_serial_group(kGroupDivisors[i]);
    }
    return serial;
}

std::string lower_ascii(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

void validate_identity(const Identity& id) {
    if (id.first.empty() || id.last.empty() || id.email.empty())
        throw AppError("first name, last name and email must not be empty");
    const std::wstring& s = id.serial;
    if (s.size() != 23 || s[5] != L'-' || s[11] != L'-' || s[17] != L'-')
        throw AppError("serial must be XXXXX-XXXXX-XXXXX-XXXXX (23 chars, hyphens at 5/11/17)");
    for (wchar_t c : s) {
        bool ok = (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') ||
                  (c >= L'0' && c <= L'9') || c == L'-';
        if (!ok) throw AppError("serial contains an unsupported character");
    }
}

void activate(const fs::path& state_path, const fs::path& target_exe, const Identity& id,
              bool arm_guard = true, bool autostart_runtime = false) {
    validate_identity(id);
    load_or_snapshot(state_path);
    int removed = clean_cache();
    std::wcout << L"[*] cleared cached licence/trial values: " << removed << L"\n";
    HKEY k = nullptr;
    LONG r = RegCreateKeyExW(HKEY_CURRENT_USER, kMainKey, 0, nullptr, 0,
                             KEY_SET_VALUE | KEY_QUERY_VALUE, nullptr, &k, nullptr);
    if (r != ERROR_SUCCESS) throw_win32("open DownloadManager key for write", r);
    try {
        set_sz(k, L"FName", id.first);
        set_sz(k, L"LName", id.last);
        set_sz(k, L"Email", id.email);
        set_sz(k, L"Serial", id.serial);
        set_sz(k, L"ExePath", target_exe.wstring());
        set_sz(k, L"idmvers", L"v6.43b21 Full");
    } catch (...) {
        RegCloseKey(k);
        throw;
    }
    RegCloseKey(k);
    HKEY run = nullptr;
    r = RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr,
                        &run, nullptr);
    if (r != ERROR_SUCCESS) throw_win32("open Run key for write", r);
    try {
        set_sz(run, L"IDMan", target_exe.wstring() + L" /onboot");
    } catch (...) {
        RegCloseKey(run);
        throw;
    }
    RegCloseKey(run);
    std::wcout << L"[+] registered: " << id.first << L" " << id.last << L" <" << id.email
               << L">  S/N " << id.serial << L"\n";
    if (arm_guard) ensure_guard(state_path, target_exe.parent_path(),
                                exe_dir() / L"IDMan.patched.exe", autostart_runtime);
}

void restore_registry(const fs::path& state_path) {
    BackupState st = load_state(state_path);
    signal_guard_stop();
    HKEY k = nullptr;
    LONG r = RegCreateKeyExW(HKEY_CURRENT_USER, kMainKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr,
                             &k, nullptr);
    if (r != ERROR_SUCCESS) throw_win32("open DownloadManager key for restore", r);
    try {
        for (const wchar_t* name : kMainValues) {
            auto it = st.main.find(name);
            if (it != st.main.end()) set_raw_value(k, name, it->second);
        }
    } catch (...) { RegCloseKey(k); throw; }
    RegCloseKey(k);

    HKEY run = nullptr;
    r = RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr,
                        &run, nullptr);
    if (r != ERROR_SUCCESS) throw_win32("open Run key for restore", r);
    try { set_raw_value(run, L"IDMan", st.run); }
    catch (...) { RegCloseKey(run); throw; }
    RegCloseKey(run);

    for (const wchar_t* guid : kHiddenGuids) {
        auto it = st.hidden.find(guid);
        bool have_saved = it != st.hidden.end() && !it->second.empty();
        HKEY hk = open_hidden_write(guid, have_saved);
        if (!hk) continue;
        // Delete every current value in this IDM-owned cache key.
        for (;;) {
            std::vector<wchar_t> name(1024);
            DWORD cch = static_cast<DWORD>(name.size());
            LONG er = RegEnumValueW(hk, 0, name.data(), &cch, nullptr, nullptr, nullptr, nullptr);
            if (er == ERROR_NO_MORE_ITEMS) break;
            if (er != ERROR_SUCCESS) { RegCloseKey(hk); throw_win32("RegEnumValueW(restore)", er); }
            LONG dr = RegDeleteValueW(hk, name.data());
            if (dr != ERROR_SUCCESS && dr != ERROR_FILE_NOT_FOUND) {
                RegCloseKey(hk);
                throw_win32("RegDeleteValueW(restore)", dr);
            }
        }
        if (have_saved) {
            try {
                for (const auto& [name, v] : it->second) set_raw_value(hk, name.c_str(), v);
            } catch (...) { RegCloseKey(hk); throw; }
        }
        RegCloseKey(hk);
    }
    std::wcout << L"[+] registry restored from " << state_path.wstring() << L"\n";
}

// ---------------------------------------------------------------------------
// Commands
// ---------------------------------------------------------------------------

struct Options {
    std::wstring command;
    std::map<std::wstring, std::wstring> kv;
};

fs::path exe_dir() {
    std::vector<wchar_t> buf(32768);
    DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
    if (n == 0 || n >= buf.size()) throw AppError("GetModuleFileNameW failed");
    return fs::path(buf.data(), buf.data() + n).parent_path();
}

fs::path local_appdata() {
    std::vector<wchar_t> buf(32768);
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf.data(), static_cast<DWORD>(buf.size()));
    if (n == 0 || n >= buf.size()) throw AppError("LOCALAPPDATA is not set");
    return fs::path(std::wstring(buf.data(), n));
}

std::wstring opt(const Options& o, const wchar_t* key, const std::wstring& def = L"") {
    auto it = o.kv.find(key);
    return it == o.kv.end() ? def : it->second;
}

bool has_opt(const Options& o, const wchar_t* key) {
    return o.kv.find(key) != o.kv.end();
}

int keygen_command(const Options& o) {
    int count = 1;
    if (has_opt(o, L"--count")) {
        const std::wstring raw = opt(o, L"--count");
        try {
            size_t used = 0;
            count = std::stoi(raw, &used);
            if (used != raw.size()) throw std::invalid_argument("trailing");
        } catch (...) {
            throw AppError("--count must be an integer from 1 to 100000");
        }
        if (count < 1 || count > 100000)
            throw AppError("--count must be an integer from 1 to 100000");
    }
    bool full = false;
    if (has_opt(o, L"--full")) {
        const std::wstring f = opt(o, L"--full");
        full = (f == L"1" || f == L"true" || f == L"TRUE");
    }
    static const char* const first_names[] = {
        "Ada", "Grace", "Alan", "Linus", "Margaret", "Dennis", "Barbara", "Ken", "Frances", "Donald"};
    static const char* const last_names[] = {
        "Lovelace", "Hopper", "Turing", "Torvalds", "Hamilton", "Ritchie", "Liskov", "Thompson", "Allen", "Knuth"};
    for (int i = 0; i < count; ++i) {
        std::string serial = generate_serial();
        if (!full) {
            std::cout << serial << "\n";
        } else {
            std::string first = first_names[random_below(static_cast<uint32_t>(std::size(first_names)))];
            std::string last = last_names[random_below(static_cast<uint32_t>(std::size(last_names)))];
            std::string email = lower_ascii(first.substr(0, 1)) + "." + lower_ascii(last) +
                                std::to_string(10 + random_below(990)) + "@ex.invalid";
            if (i) std::cout << "\n";
            std::cout << "first=" << first << "\nlast=" << last << "\nemail=" << email
                      << "\nserial=" << serial << "\n";
        }
    }
    return 0;
}

void deploy_runtime(const fs::path& source_install, const fs::path& dest,
                    const fs::path& patched) {
    if (!fs::exists(source_install / L"IDMan.exe"))
        throw AppError("source install not found: " + to_narrow((source_install / L"IDMan.exe").wstring()));
    if (!fs::exists(patched)) {
        std::wcout << L"[*] building patched exe\n";
        build_patched(source_install / L"IDMan.exe", patched);
    }
    if (sha256_file(patched) != kPatchedSha)
        throw AppError("patched binary hash mismatch");
    if (fs::exists(dest)) std::wcout << L"[*] refreshing " << dest.wstring() << L"\n";
    else std::wcout << L"[*] copying " << source_install.wstring() << L" -> " << dest.wstring() << L"\n";
    std::error_code ec;
    fs::create_directories(dest, ec);
    if (ec) throw AppError("cannot create dest dir: " + ec.message());
    fs::copy(source_install, dest, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
    if (ec) throw AppError("copy install tree failed: " + ec.message());
    fs::copy_file(patched, dest / L"IDMan.exe", fs::copy_options::overwrite_existing, ec);
    if (ec) throw AppError("copy patched exe failed: " + ec.message());
    fs::path helper_stub = exe_dir() / L"IDMGrHlp.stub.exe";
    if (!fs::exists(helper_stub))
        throw AppError("missing IDMGrHlp.stub.exe next to idm_patcher.exe");
    fs::copy_file(helper_stub, dest / L"IDMGrHlp.exe", fs::copy_options::overwrite_existing, ec);
    if (ec) throw AppError("copy helper stub failed: " + ec.message());
    std::wcout << L"[+] portable patched runtime ready: " << (dest / L"IDMan.exe").wstring()
               << L"\n    sha256 " << sha256_file(dest / L"IDMan.exe") << L"\n";
    std::wcout << L"[+] IDMGrHlp.exe replaced with benign stub "
               << sha256_file(dest / L"IDMGrHlp.exe") << L"\n";
}

bool launch_process(const fs::path& exe, const fs::path& cwd, DWORD& pid) {
    std::wstring cmd = L"\"" + exe.wstring() + L"\"";
    std::vector<wchar_t> cmdbuf(cmd.begin(), cmd.end());
    cmdbuf.push_back(L'\0');
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    BOOL ok = CreateProcessW(exe.wstring().c_str(), cmdbuf.data(), nullptr, nullptr, FALSE, 0,
                             nullptr, cwd.wstring().c_str(), &si, &pi);
    if (!ok) return false;
    pid = pi.dwProcessId;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

void print_help() {
    std::wcout
        << L"idm_patcher " << kVersion << L" - native C++/Win32 tool for IDM 6.43.21.8\n\n"
        << L"Usage: idm_patcher.exe <command> [--option value ...]\n\n"
        << L"Commands:\n"
        << L"  keygen     Generate local serial(s) passing IDM's dialog alphabet/modulus math (not server-authorized)\n"
        << L"  build      Rebuild patched IDMan.exe from the exact original; verifies SHA-256 and PE checksum\n"
        << L"  deploy     Copy installed IDM to a portable directory and overwrite its IDMan.exe with the patched build\n"
        << L"  activate   Snapshot registry (first run), clear stale license cache, write registration fields\n"
        << L"  start      Deploy if needed, activate, and launch the patched runtime (default workflow)\n"
        << L"  restore    Restore registry values saved in the per-user backup state\n"
        << L"  stop       Stop patched IDM processes running from the portable runtime directory\n"
        << L"  guard      Run the silent launch guardian (normally started automatically by activate/start)\n"
        << L"  detect     Auto-detect the installed IDM directory (Uninstall, COM, ExePath, backup, process, App Paths)\n"
        << L"  install    Backup and replace the actual installed IDMan.exe in place (Administrator)\n"
        << L"  status     Show hashes and backup state path\n\n"
        << L"Common options:\n"
        << L"  --state PATH            Backup state file (default %LOCALAPPDATA%\\IDM-Reverse\\state\\original_state.ini)\n"
        << L"  --patched EXE           Patched artifact (default: IDMan.patched.exe next to this tool)\n"
        << L"  --source-install DIR    Original install dir (default C:\\Program Files (x86)\\Internet Download Manager)\n"
        << L"  --dest DIR              Portable runtime dir (default %LOCALAPPDATA%\\Programs\\IDM-Reverse\\IDM)\n"
        << L"  --first / --last / --email / --serial   Registration identity (default Codex Research / example serial)\n"
        << L"  --source EXE            build: source binary; --output EXE: build destination\n"
        << L"  --target DIR            install: target install directory\n"
        << L"  --count N               keygen: number of serials (1..100000, default 1)\n"
        << L"  --full 1                keygen: also emit a compatible random name/e-mail identity\n"
        << L"  --help                  Show this help; --version print version\n";
}

// ---------------------------------------------------------------------------
// Installed-location detection
// ---------------------------------------------------------------------------

std::wstring trim_w(const std::wstring& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == L' ' || s[a] == L'\t' || s[a] == L'"' || s[a] == L'\r' || s[a] == L'\n')) ++a;
    while (b > a && (s[b - 1] == L' ' || s[b - 1] == L'\t' || s[b - 1] == L'"' || s[b - 1] == L'\r' || s[b - 1] == L'\n')) --b;
    return s.substr(a, b - a);
}

std::wstring lower_wstr(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
    return s;
}

bool contains_ci(const std::wstring& haystack, const std::wstring& needle) {
    return lower_wstr(haystack).find(lower_wstr(needle)) != std::wstring::npos;
}

std::wstring reg_query_sz(HKEY root, const wchar_t* sub, const wchar_t* name, REGSAM view, bool* ok = nullptr) {
    if (ok) *ok = false;
    HKEY k = nullptr;
    if (RegOpenKeyExW(root, sub, 0, KEY_READ | view, &k) != ERROR_SUCCESS) return L"";
    DWORD type = 0, cb = 0;
    std::wstring out;
    if (RegQueryValueExW(k, name, nullptr, &type, nullptr, &cb) == ERROR_SUCCESS && cb > 0 &&
        (type == REG_SZ || type == REG_EXPAND_SZ)) {
        std::vector<BYTE> data(cb + sizeof(wchar_t), 0);
        if (RegQueryValueExW(k, name, nullptr, &type, data.data(), &cb) == ERROR_SUCCESS) {
            out.assign(reinterpret_cast<const wchar_t*>(data.data()));
            while (!out.empty() && out.back() == L'\0') out.pop_back();
            if (ok) *ok = true;
        }
    }
    RegCloseKey(k);
    return out;
}

std::wstring exe_from_command(std::wstring s) {
    s = trim_w(s);
    if (s.empty()) return L"";
    if (s[0] == L'"') {
        size_t e = s.find(L'"', 1);
        return e == std::wstring::npos ? s.substr(1) : s.substr(1, e - 1);
    }
    std::wstring low = lower_wstr(s);
    size_t pos = low.find(L".exe");
    if (pos != std::wstring::npos) return trim_w(s.substr(0, pos + 4));
    return s;
}

struct InstallCandidate {
    fs::path exe;
    std::wstring source;
};

struct DetectedInstall {
    bool valid = false;
    fs::path dir;
    fs::path exe;
    std::wstring source;
    std::wstring hash;
    bool patched = false;
};

bool is_our_runtime_path(const fs::path& p) {
    std::wstring low = lower_wstr(p.lexically_normal().wstring());
    std::wstring mine = lower_wstr(local_appdata() / L"Programs" / L"IDM-Reverse");
    return low.rfind(mine, 0) == 0;
}

void push_exe_candidate(std::vector<InstallCandidate>& out, std::wstring raw, const std::wstring& source) {
    raw = trim_w(raw);
    if (raw.empty()) return;
    fs::path p(raw);
    if (_wcsicmp(p.extension().c_str(), L".exe") != 0) {
        // InstallLocation or a bare directory
        p = p / L"IDMan.exe";
    } else if (_wcsicmp(p.filename().c_str(), L"IDMan.exe") != 0) {
        // e.g. Uninstall.exe or IDMShellExt64.dll -> parent directory's IDMan.exe
        p = p.parent_path() / L"IDMan.exe";
    }
    if (is_our_runtime_path(p)) return;
    if (!p.is_absolute()) return;
    out.push_back({p, source});
}

void scan_uninstall_root(std::vector<InstallCandidate>& out, HKEY root, REGSAM view) {
    const wchar_t* base = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall";
    HKEY uk = nullptr;
    if (RegOpenKeyExW(root, base, 0, KEY_READ | view, &uk) != ERROR_SUCCESS) return;
    for (DWORD i = 0;; ++i) {
        wchar_t subname[512];
        DWORD cch = 512;
        LONG r = RegEnumKeyExW(uk, i, subname, &cch, nullptr, nullptr, nullptr, nullptr);
        if (r == ERROR_NO_MORE_ITEMS) break;
        if (r != ERROR_SUCCESS) continue;
        std::wstring sub = std::wstring(base) + L"\\" + subname;
        std::wstring disp = reg_query_sz(root, sub.c_str(), L"DisplayName", view);
        std::wstring pub = reg_query_sz(root, sub.c_str(), L"Publisher", view);
        bool match = contains_ci(disp, L"Internet Download Manager") || contains_ci(pub, L"Tonec") ||
                     _wcsicmp(subname, L"Internet Download Manager") == 0;
        if (!match) continue;
        std::wstring icon = reg_query_sz(root, sub.c_str(), L"DisplayIcon", view);
        std::wstring uninst = reg_query_sz(root, sub.c_str(), L"UninstallString", view);
        std::wstring loc = reg_query_sz(root, sub.c_str(), L"InstallLocation", view);
        if (!icon.empty()) push_exe_candidate(out, exe_from_command(icon), L"Windows Uninstall registry (DisplayIcon)");
        if (!loc.empty()) push_exe_candidate(out, loc, L"Windows Uninstall registry (InstallLocation)");
        if (!uninst.empty()) push_exe_candidate(out, exe_from_command(uninst), L"Windows Uninstall registry (UninstallString)");
    }
    RegCloseKey(uk);
}

std::vector<std::pair<DWORD, std::wstring>> list_named_processes(const wchar_t* exe_name) {
    std::vector<std::pair<DWORD, std::wstring>> out;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return out;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    BOOL ok = Process32FirstW(snap, &pe);
    while (ok) {
        if (_wcsicmp(pe.szExeFile, exe_name) == 0) {
            HANDLE hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
            if (hp) {
                std::vector<wchar_t> path(32768);
                DWORD n = static_cast<DWORD>(path.size());
                if (QueryFullProcessImageNameW(hp, 0, path.data(), &n)) out.emplace_back(pe.th32ProcessID, std::wstring(path.data(), n));
                CloseHandle(hp);
            }
        }
        ok = Process32NextW(snap, &pe);
    }
    CloseHandle(snap);
    return out;
}

std::vector<std::pair<DWORD, std::wstring>> list_idman_processes() {
    return list_named_processes(L"IDMan.exe");
}

DetectedInstall detect_install(const fs::path& state_path) {
    std::vector<InstallCandidate> cands;
    // 1. Original ExePath saved in our per-user snapshot before activation overwrote it.
    //    This is the most specific record when IDM was installed to a custom directory.
    try {
        if (fs::exists(state_path)) {
            BackupState st = load_state(state_path);
            auto it = st.main.find(L"ExePath");
            if (it != st.main.end() && it->second.present && it->second.type == REG_SZ && it->second.data.size() >= sizeof(wchar_t)) {
                std::wstring saved(reinterpret_cast<const wchar_t*>(it->second.data.data()));
                while (!saved.empty() && saved.back() == L'\0') saved.pop_back();
                push_exe_candidate(cands, saved, L"original ExePath saved in per-user backup snapshot");
            }
        }
    } catch (...) {}
    // 2. IDM's own ExePath (ignored when it currently points at our portable runtime).
    std::wstring exepath = reg_query_sz(HKEY_CURRENT_USER, kMainKey, L"ExePath", 0);
    if (!exepath.empty()) push_exe_candidate(cands, exepath, L"HKCU\\Software\\DownloadManager\\ExePath");
    // 3. Windows Add/Remove Programs registration (HKLM 64 + 32 views, HKCU).
    scan_uninstall_root(cands, HKEY_LOCAL_MACHINE, KEY_WOW64_64KEY);
    scan_uninstall_root(cands, HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY);
    scan_uninstall_root(cands, HKEY_CURRENT_USER, 0);
    // 4. COM shell extension registration written by the installer/IDM.
    const wchar_t* com = L"SOFTWARE\\Classes\\CLSID\\{CDC95B92-E27C-4745-A8C5-64A52A78855D}\\InProcServer32";
    for (REGSAM v : {KEY_WOW64_64KEY, KEY_WOW64_32KEY}) {
        std::wstring dll = reg_query_sz(HKEY_LOCAL_MACHINE, com, nullptr, v);
        if (!dll.empty()) push_exe_candidate(cands, (fs::path(exe_from_command(dll)).parent_path() / L"IDMan.exe").wstring(), L"COM InProcServer32 registration");
        dll = reg_query_sz(HKEY_CURRENT_USER, com, nullptr, v);
        if (!dll.empty()) push_exe_candidate(cands, (fs::path(exe_from_command(dll)).parent_path() / L"IDMan.exe").wstring(), L"HKCU COM InProcServer32 registration");
    }
    // 5. App Paths.
    const wchar_t* apppath = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\IDMan.exe";
    for (REGSAM v : {KEY_WOW64_64KEY, KEY_WOW64_32KEY}) {
        std::wstring p = reg_query_sz(HKEY_LOCAL_MACHINE, apppath, nullptr, v);
        if (!p.empty()) push_exe_candidate(cands, exe_from_command(p), L"HKLM App Paths");
        p = reg_query_sz(HKEY_CURRENT_USER, apppath, nullptr, v);
        if (!p.empty()) push_exe_candidate(cands, exe_from_command(p), L"HKCU App Paths");
    }
    // 6. Running IDM process (original path only).
    for (const auto& [pid, path] : list_idman_processes()) {
        (void)pid;
        push_exe_candidate(cands, path, L"running IDMan.exe process");
    }
    // 7. Default directories as a last resort.
    for (const wchar_t* env : {L"ProgramFiles(x86)", L"ProgramFiles"}) {
        wchar_t buf[32768];
        DWORD n = GetEnvironmentVariableW(env, buf, 32768);
        if (n && n < 32768) push_exe_candidate(cands, (fs::path(std::wstring(buf, n)) / L"Internet Download Manager" / L"IDMan.exe").wstring(), L"default Program Files location");
    }
    for (const auto& c : cands) {
        std::error_code ec;
        if (!fs::is_regular_file(c.exe, ec)) continue;
        std::wstring h;
        try { h = sha256_file(c.exe); } catch (...) { continue; }
        if (h == kSourceSha || h == kPatchedSha) {
            DetectedInstall d;
            d.valid = true;
            d.exe = fs::weakly_canonical(c.exe, ec);
            if (ec) d.exe = c.exe;
            d.dir = d.exe.parent_path();
            d.source = c.source;
            d.hash = h;
            d.patched = h == kPatchedSha;
            return d;
        }
    }
    return {};
}

int stop_patched(const fs::path& dest) {
    fs::path target = fs::absolute(dest / L"IDMan.exe");
    int stopped = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        throw_win32("CreateToolhelp32Snapshot", GetLastError());
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    BOOL ok = Process32FirstW(snap, &pe);
    while (ok) {
        if (_wcsicmp(pe.szExeFile, L"IDMan.exe") == 0) {
            HANDLE hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
            if (hp) {
                std::vector<wchar_t> path(32768);
                DWORD n = static_cast<DWORD>(path.size());
                if (QueryFullProcessImageNameW(hp, 0, path.data(), &n)) {
                    fs::path running(path.data(), path.data() + n);
                    std::error_code ec;
                    fs::path canon_running = fs::weakly_canonical(running, ec);
                    fs::path canon_target = fs::weakly_canonical(target, ec);
                    if (_wcsicmp(canon_running.c_str(), canon_target.c_str()) == 0) {
                        HANDLE ht = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pe.th32ProcessID);
                        if (ht) {
                            if (TerminateProcess(ht, 0)) {
                                WaitForSingleObject(ht, 3000);
                                std::wcout << L"[+] stopped patched IDM pid " << pe.th32ProcessID << L"\n";
                                ++stopped;
                            }
                            CloseHandle(ht);
                        }
                    }
                }
                CloseHandle(hp);
            }
        }
        ok = Process32NextW(snap, &pe);
    }
    CloseHandle(snap);
    if (!stopped)
        std::wcout << L"[*] no running patched IDM process found at " << target.wstring() << L"\n";
    return stopped;
}

void guard_log(const std::wstring& line) {
    try {
        SYSTEMTIME st{};
        GetLocalTime(&st);
        wchar_t ts[48]{};
        swprintf_s(ts, L"%04u-%02u-%02u %02u:%02u:%02u ", st.wYear, st.wMonth, st.wDay,
                   st.wHour, st.wMinute, st.wSecond);
        fs::path dir = local_appdata() / L"IDM-Reverse" / L"state";
        std::error_code ec;
        fs::create_directories(dir, ec);
        std::ofstream f((dir / L"guard.log").wstring(), std::ios::binary | std::ios::app);
        std::string bytes = to_narrow(std::wstring(ts) + line + L"\r\n");
        f.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    } catch (...) {
    }
}

// Silent per-user guardian. If a shortcut, the Windows startup entry or the
// browser integration launches the untouched installed EXE while our portable
// runtime is not running, the stock process is replaced before its delayed
// server check can reject the local identity or overwrite ExePath.
int guard_loop(const Options& o) {
    HANDLE mutex = CreateMutexW(nullptr, FALSE, kGuardMutex);
    if (!mutex) return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(mutex);
        return 0;
    }
    HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, kGuardStopEvent);
    if (stop) ResetEvent(stop);

    struct GuardHandles {
        HANDLE mutex = nullptr;
        HANDLE stop = nullptr;
        ~GuardHandles() {
            if (stop) CloseHandle(stop);
            if (mutex) CloseHandle(mutex);
        }
    } handles{mutex, stop};

    const fs::path backup_root = local_appdata() / L"IDM-Reverse" / L"state";
    const fs::path state_path =
        fs::path(opt(o, L"--state", (backup_root / L"original_state.ini").wstring()));
    const fs::path dest(
        opt(o, L"--dest", (local_appdata() / L"Programs" / L"IDM-Reverse" / L"IDM").wstring()));
    std::error_code ec;
    fs::path runtime = fs::weakly_canonical(dest / L"IDMan.exe", ec);
    if (ec || !fs::exists(runtime)) {
        guard_log(L"guard inactive: portable runtime not deployed at " + dest.wstring());
        return 0;
    }
    if (!fs::exists(state_path)) {
        guard_log(L"guard inactive: backup snapshot not found");
        return 0;
    }
    DetectedInstall det = detect_install(state_path);
    if (!det.valid) {
        guard_log(L"guard inactive: installed IDM could not be verified");
        return 0;
    }
    if (det.patched) {
        guard_log(L"guard inactive: installed copy is already patched");
        return 0;
    }
    fs::path stock = fs::weakly_canonical(det.exe, ec);
    if (ec) stock = det.exe;
    if (_wcsicmp(stock.c_str(), runtime.c_str()) == 0) {
        guard_log(L"guard inactive: stock and runtime paths are identical");
        return 0;
    }
    guard_log(L"guard started pid=" + std::to_wstring(GetCurrentProcessId()) +
              L"; protecting " + stock.wstring() + L" -> " + runtime.wstring());

    if (opt(o, L"--autostart") == L"1") {
        DWORD running_pid = 0;
        for (const auto& [pid, path] : list_idman_processes()) {
            std::error_code pec;
            fs::path canon = fs::weakly_canonical(fs::path(path), pec);
            if (pec) canon = fs::path(path);
            if (_wcsicmp(canon.c_str(), runtime.c_str()) == 0) {
                running_pid = pid;
                break;
            }
        }
        if (running_pid) {
            guard_log(L"autostart: patched runtime already running pid " +
                      std::to_wstring(running_pid));
        } else {
            DWORD new_pid = 0;
            if (launch_process(runtime, dest, new_pid)) {
                guard_log(L"autostart: launched patched runtime pid " + std::to_wstring(new_pid));
            } else {
                guard_log(L"autostart: failed to launch patched runtime, Win32 error " +
                          std::to_wstring(GetLastError()));
            }
        }
    }

    for (;;) {
        if (stop && WaitForSingleObject(stop, 0) == WAIT_OBJECT_0) break;
        bool runtime_alive = false;
        std::vector<DWORD> intruders;
        for (const auto& [pid, path] : list_idman_processes()) {
            fs::path running(path);
            fs::path canon = fs::weakly_canonical(running, ec);
            if (ec) canon = running;
            if (_wcsicmp(canon.c_str(), runtime.c_str()) == 0) runtime_alive = true;
            else if (_wcsicmp(canon.c_str(), stock.c_str()) == 0) intruders.push_back(pid);
        }
        // IDM's separate helper can display counterfeit-serial warnings even
        // when IDMan.exe itself is patched. The portable runtime uses our
        // harmless stub; terminate any helper launched from an original tree.
        std::error_code hec;
        fs::path runtime_helper = fs::weakly_canonical(dest / L"IDMGrHlp.exe", hec);
        if (hec) runtime_helper = dest / L"IDMGrHlp.exe";
        for (const auto& [pid, path] : list_named_processes(L"IDMGrHlp.exe")) {
            fs::path running(path);
            fs::path canon = fs::weakly_canonical(running, hec);
            if (hec) canon = running;
            if (_wcsicmp(canon.c_str(), runtime_helper.c_str()) != 0) {
                HANDLE hp = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid);
                if (hp) {
                    if (TerminateProcess(hp, 0)) {
                        WaitForSingleObject(hp, 2000);
                        guard_log(L"intercepted original IDM helper pid " +
                                  std::to_wstring(pid));
                    }
                    CloseHandle(hp);
                }
            }
        }
        if (!intruders.empty()) {
            for (DWORD pid : intruders) {
                HANDLE hp = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid);
                if (!hp) {
                    guard_log(L"could not open stock IDM pid " + std::to_wstring(pid) +
                              L" (Win32 error " + std::to_wstring(GetLastError()) + L")");
                    continue;
                }
                if (TerminateProcess(hp, 0)) {
                    WaitForSingleObject(hp, 3000);
                    guard_log(L"intercepted stock IDM launch, terminated pid " +
                              std::to_wstring(pid));
                } else {
                    guard_log(L"could not terminate stock IDM pid " + std::to_wstring(pid) +
                              L" (Win32 error " + std::to_wstring(GetLastError()) + L")");
                }
                CloseHandle(hp);
            }
            try {
                Identity id;
                id.first = reg_query_sz(HKEY_CURRENT_USER, kMainKey, L"FName", 0);
                id.last = reg_query_sz(HKEY_CURRENT_USER, kMainKey, L"LName", 0);
                id.email = reg_query_sz(HKEY_CURRENT_USER, kMainKey, L"Email", 0);
                id.serial = reg_query_sz(HKEY_CURRENT_USER, kMainKey, L"Serial", 0);
                if (id.first.empty() || id.last.empty() || id.email.empty() || id.serial.size() != 23)
                    id = default_identity();
                activate(state_path, runtime, id, false);
                if (runtime_alive) {
                    guard_log(L"runtime already running; refreshed registry after interception");
                } else {
                    DWORD new_pid = 0;
                    if (launch_process(runtime, dest, new_pid)) {
                        guard_log(L"launched patched runtime pid " + std::to_wstring(new_pid));
                    } else {
                        guard_log(L"failed to launch patched runtime, Win32 error " +
                                  std::to_wstring(GetLastError()));
                    }
                }
            } catch (const std::exception& e) {
                guard_log(L"recovery failed: " +
                          std::wstring(e.what(), e.what() + std::strlen(e.what())));
            }
            if (stop) WaitForSingleObject(stop, 1200);
            else Sleep(1200);
        } else {
            if (stop) WaitForSingleObject(stop, 120);
            else Sleep(120);
        }
    }
    guard_log(L"guard stopped");
    return 0;
}

int run(const Options& o) {
    if (o.command == L"keygen") return keygen_command(o);
    const fs::path tool_dir = exe_dir();
    const fs::path backup_root = local_appdata() / L"IDM-Reverse" / L"state";
    const fs::path state_path = fs::path(opt(o, L"--state", (backup_root / L"original_state.ini").wstring()));
    const fs::path patched = fs::path(opt(o, L"--patched", (tool_dir / L"IDMan.patched.exe").wstring()));
    const fs::path dest(opt(o, L"--dest", (local_appdata() / L"Programs" / L"IDM-Reverse" / L"IDM").wstring()));
    DetectedInstall detected;
    bool explicit_install = o.kv.count(L"--source-install") != 0;
    fs::path install_dir;
    std::wstring install_source;
    if (explicit_install) {
        install_dir = fs::path(opt(o, L"--source-install"));
        install_source = L"--source-install override";
    } else {
        detected = detect_install(state_path);
        if (detected.valid) {
            install_dir = detected.dir;
            install_source = detected.source;
        } else {
            install_dir = kDefaultInstall;
            install_source = L"fallback default path (no verified installation detected)";
        }
    }

    if (o.command == L"detect") {
        bool quiet = opt(o, L"--quiet") == L"1";
        if (explicit_install) {
            fs::path exe = install_dir / L"IDMan.exe";
            if (!fs::exists(exe)) throw AppError("no IDMan.exe in --source-install directory");
            if (quiet) { std::wcout << install_dir.wstring() << L"\n"; return 0; }
            std::wcout << L"[+] install directory: " << install_dir.wstring() << L"\n"
                       << L"    executable       : " << exe.wstring() << L"\n"
                       << L"    sha256           : " << sha256_file(exe) << L"\n"
                       << L"    evidence         : " << install_source << L"\n";
            return 0;
        }
        if (!detected.valid) {
            if (quiet) return 1;
            throw AppError("no verified IDM 6.43.21.8 installation found; use --source-install DIR");
        }
        if (quiet) { std::wcout << detected.dir.wstring() << L"\n"; return 0; }
        std::wcout << L"[+] install directory: " << detected.dir.wstring() << L"\n"
                   << L"    executable       : " << detected.exe.wstring() << L"\n"
                   << L"    build            : " << (detected.patched ? L"already patched with this project's build" : L"untouched original 6.43.21.8") << L"\n"
                   << L"    sha256           : " << detected.hash << L"\n"
                   << L"    evidence         : " << detected.source << L"\n";
        return 0;
    }

    if (o.command == L"build") {
        fs::path src = o.kv.count(L"--source") ? fs::path(opt(o, L"--source")) : install_dir / L"IDMan.exe";
        fs::path dst = o.kv.count(L"--output") ? fs::path(opt(o, L"--output")) : patched;
        build_patched(src, dst);
        return 0;
    }
    if (o.command == L"deploy") {
        deploy_runtime(install_dir, dest, patched);
        return 0;
    }
    if (o.command == L"activate") {
        Identity id = default_identity();
        if (o.kv.count(L"--first")) id.first = opt(o, L"--first");
        if (o.kv.count(L"--last")) id.last = opt(o, L"--last");
        if (o.kv.count(L"--email")) id.email = opt(o, L"--email");
        if (o.kv.count(L"--serial")) id.serial = opt(o, L"--serial");
        fs::path target = o.kv.count(L"--exe") ? fs::path(opt(o, L"--exe")) : dest / L"IDMan.exe";
        target = fs::absolute(target);
        activate(state_path, target, id);
        return 0;
    }
    if (o.command == L"start") {
        fs::path exe = dest / L"IDMan.exe";
        fs::path helper_stub = exe_dir() / L"IDMGrHlp.stub.exe";
        fs::path runtime_helper = dest / L"IDMGrHlp.exe";
        bool helper_ok = fs::exists(helper_stub) && fs::exists(runtime_helper) &&
                         sha256_file(helper_stub) == sha256_file(runtime_helper);
        if (!fs::exists(exe) || sha256_file(exe) != kPatchedSha || !helper_ok)
            deploy_runtime(install_dir, dest, patched);
        if (sha256_file(exe) != kPatchedSha)
            throw AppError("runtime exe is not the patched build; run deploy first");
        Identity id = default_identity();
        if (o.kv.count(L"--first")) id.first = opt(o, L"--first");
        if (o.kv.count(L"--last")) id.last = opt(o, L"--last");
        if (o.kv.count(L"--email")) id.email = opt(o, L"--email");
        if (o.kv.count(L"--serial")) id.serial = opt(o, L"--serial");
        activate(state_path, exe, id, true, true);
        return 0;
    }
    if (o.command == L"guard") {
        return guard_loop(o);
    }
    if (o.command == L"restore") {
        restore_registry(state_path);
        return 0;
    }
    if (o.command == L"stop") {
        stop_patched(dest);
        return 0;
    }
    if (o.command == L"install") {
        fs::path target_dir = o.kv.count(L"--target") ? fs::path(opt(o, L"--target"))
                                                       : (detected.valid ? detected.dir : fs::path(kDefaultInstall));
        fs::path target = target_dir / L"IDMan.exe";
        if (!fs::exists(target)) throw AppError("target IDMan.exe not found");
        if (sha256_file(target) == kPatchedSha) {
            std::wcout << L"[*] already patched: " << target.wstring() << L"\n";
        } else {
            fs::path backup = state_path.parent_path() / L"IDMan.original.exe";
            std::error_code ec;
            fs::create_directories(backup.parent_path(), ec);
            if (!fs::exists(backup)) {
                fs::copy_file(target, backup, fs::copy_options::overwrite_existing, ec);
                if (ec) throw AppError("cannot back up original exe: " + ec.message());
            }
            fs::path tmp = target_dir / L"IDMan.exe.patchtmp";
            fs::copy_file(patched, tmp, fs::copy_options::overwrite_existing, ec);
            if (ec) throw AppError("cannot write install directory (run elevated as Administrator): " + ec.message());
            if (!MoveFileExW(tmp.wstring().c_str(), target.wstring().c_str(),
                             MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                DWORD err = GetLastError();
                DeleteFileW(tmp.wstring().c_str());
                throw AppError("cannot replace installed IDMan.exe (run elevated as Administrator): " +
                               to_narrow(win32_error_text(err)));
            }
            std::wcout << L"[+] replaced " << target.wstring() << L"; original backup: " << backup.wstring() << L"\n";
        }
        fs::path helper_stub = exe_dir() / L"IDMGrHlp.stub.exe";
        if (!fs::exists(helper_stub))
            throw AppError("missing IDMGrHlp.stub.exe next to idm_patcher.exe");
        fs::path installed_helper = target_dir / L"IDMGrHlp.exe";
        bool helper_needs_patch = !fs::exists(installed_helper) ||
                                  sha256_file(installed_helper) != sha256_file(helper_stub);
        if (helper_needs_patch) {
            fs::path helper_backup = state_path.parent_path() / L"IDMGrHlp.original.exe";
            std::error_code ec;
            if (fs::exists(installed_helper) && !fs::exists(helper_backup)) {
                fs::copy_file(installed_helper, helper_backup, fs::copy_options::overwrite_existing, ec);
                if (ec) throw AppError("cannot back up IDMGrHlp.exe: " + ec.message());
            }
            fs::path htmp = target_dir / L"IDMGrHlp.exe.patchtmp";
            fs::copy_file(helper_stub, htmp, fs::copy_options::overwrite_existing, ec);
            if (ec) throw AppError("cannot stage IDMGrHlp.exe replacement (run elevated as Administrator): " + ec.message());
            if (!MoveFileExW(htmp.wstring().c_str(), installed_helper.wstring().c_str(),
                             MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                DWORD err = GetLastError();
                DeleteFileW(htmp.wstring().c_str());
                throw AppError("cannot replace installed IDMGrHlp.exe (run elevated as Administrator): " +
                               to_narrow(win32_error_text(err)));
            }
            std::wcout << L"[+] installed benign IDMGrHlp.exe stub; original backup: "
                       << helper_backup.wstring() << L"\n";
        }
        Identity id = default_identity();
        if (o.kv.count(L"--first")) id.first = opt(o, L"--first");
        if (o.kv.count(L"--last")) id.last = opt(o, L"--last");
        if (o.kv.count(L"--email")) id.email = opt(o, L"--email");
        if (o.kv.count(L"--serial")) id.serial = opt(o, L"--serial");
        // The installed EXE is now the patched build, so every launch path is
        // safe by itself and the portable-launch guard is no longer needed.
        activate(state_path, fs::absolute(target), id, false);
        signal_guard_stop();
        std::wcout << L"[*] in-place install active; background guard stopped/not needed\n";
        return 0;
    }
    if (o.command == L"status") {
        fs::path installed = install_dir / L"IDMan.exe";
        std::wcout << L"idm_patcher " << kVersion << L"\n";
        std::wcout << L"install directory   : " << install_dir.wstring() << L"\n";
        std::wcout << L"detected via        : " << install_source << L"\n";
        if (fs::exists(installed)) {
            std::wstring h = sha256_file(installed);
            const wchar_t* kind = h == kSourceSha ? L"untouched original" : (h == kPatchedSha ? L"patched" : L"modified/unsupported");
            std::wcout << L"installed exe sha256: " << h << L" (" << kind << L")\n";
        } else std::wcout << L"installed exe: not found\n";
        if (fs::exists(patched)) std::wcout << L"patched exe sha256  : " << sha256_file(patched) << L"\n";
        else std::wcout << L"patched exe: not found\n";
        std::wcout << L"backup state        : " << state_path.wstring()
                   << (fs::exists(state_path) ? L"" : L" (not created yet)") << L"\n";
        return 0;
    }
    throw AppError("unknown command; use --help");
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    std::ios::sync_with_stdio(false);
    try {
        Options o;
        for (int i = 1; i < argc; ++i) {
            std::wstring a = argv[i];
            if (a == L"--help" || a == L"-h") { print_help(); return 0; }
            if (a == L"--version") { std::wcout << L"idm_patcher " << kVersion << L"\n"; return 0; }
            if (a.rfind(L"--", 0) == 0) {
                if (i + 1 >= argc) throw AppError("option requires a value: " + to_narrow(a));
                o.kv[a] = argv[++i];
            } else if (o.command.empty()) {
                o.command = a;
            } else {
                throw AppError("unexpected argument: " + to_narrow(a));
            }
        }
        if (o.command.empty()) { print_help(); return 1; }
        return run(o);
    } catch (const AppError& e) {
        std::cerr << "[!] " << e.what() << "\n";
        return 1;
    } catch (const std::exception& e) {
        std::cerr << "[!] " << e.what() << "\n";
        return 1;
    }
}
