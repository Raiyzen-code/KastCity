// KastCity Module: kc_runtime.cpp
#include "kastcity.h"
#include <xinput.h>
#include <algorithm>
#include <cstdlib>
#include <map>
#include <mutex>
#include <cctype>
#include <cstring>
#include <iterator>
#include <ctime>
#include <cmath>

// === KastCity Unit: util ===
extern HMODULE g_module;  // main.cpp

namespace util {

std::string fmt(const char* f, ...) {
    char buf[1024];
    const std::string translated = i18n::tr(f ? f : "");
    va_list ap;
    va_start(ap, f);
    vsnprintf(buf, sizeof(buf), translated.c_str(), ap);
    va_end(ap);
    return buf;
}

void log(const char* f, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, f);
    vsnprintf(buf, sizeof(buf), f, ap);
    va_end(ap);
    logLine((std::string("[KastCity] ") + buf).c_str());
}

void notify(const char* f, ...) {
    char buf[512];
    const std::string translated = i18n::tr(f ? f : "");
    va_list ap;
    va_start(ap, f);
    vsnprintf(buf, sizeof(buf), translated.c_str(), ap);
    va_end(ap);
    logLine((std::string("[KastCity] ") + buf).c_str());
    if (!ui::settings.cleanMode) {
        ui::notice(buf, isWarning(f));
        wine::noteToast();
    }
}

void toast(const char* f, ...) {
    if (ui::settings.cleanMode) return;
    char buf[512];
    const std::string translated = i18n::tr(f ? f : "");
    va_list ap;
    va_start(ap, f);
    vsnprintf(buf, sizeof(buf), translated.c_str(), ap);
    va_end(ap);
    ui::notice(buf, isWarning(f));
    wine::noteToast();
}

// a failure, a refusal or a reason why not. Shown only with Settings > Appearance > Warning & Error Notifications on;
// ViceHook.log always has it. A confirmation ("Spawned", "press again to confirm") is never one.
bool isWarning(const char* english) {
    if (!english || !*english) return false;
    const std::string s = lower(english);
    static const char* const kWords[] = {"couldn't", "could not", "can't", "cannot", "isn't", "didn't", "doesn't", "won't",
                                         "wasn't", "aren't", "hasn't", "wouldn't", "failed", "error", "not found",
                                         "unavailable", "refused", "missing", "(vicehook.log", "vicehook.log has",
                                         "not a ped model", "not available", "keeps dressing", "paused:", "isn't in",
                                         "first: ", "is off: ", "no longer supported"};
    for (const char* w : kWords)
        if (s.find(w) != std::string::npos) return true;
    return false;
}

std::string upper(std::string s) {
    for (char& c : s)
        if (c >= 'a' && c <= 'z') c = char(c - 32);
    return s;
}

std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = char(c + 32);
    return s;
}

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

size_t utf8Len(const std::string& s) {
    size_t n = 0;
    for (unsigned char c : s)
        if ((c & 0xC0) != 0x80) ++n;
    return n;
}

std::string utf8Prefix(const std::string& s, size_t chars) {
    size_t n = 0, i = 0;
    for (; i < s.size(); ++i) {
        if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80) {
            if (n == chars) break;
            ++n;
        }
    }
    return s.substr(0, i);
}

std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    size_t start = 0;
    for (;;) {
        size_t p = s.find(sep, start);
        out.push_back(s.substr(start, p == std::string::npos ? std::string::npos : p - start));
        if (p == std::string::npos) break;
        start = p + 1;
    }
    return out;
}

uint32_t joaat(const char* s) {
    uint32_t h = 0;
    for (; *s; ++s) {
        char c = *s;
        if (c >= 'A' && c <= 'Z') c = char(c + 32);
        h += static_cast<uint8_t>(c);
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    h += h << 15;
    return h;
}

// GTA VI model keys: the low 64 bits of MurmurHash3_x64_128 (seed 0) of the lower-case model name.
// Checked offline against all 327 keys of the game's vehicle model table (ScriptHook VI's list, read
// from game memory) and the player's key 0x6B13B6B43F959856 = "player_story000_00".
static inline uint64_t rotl64(uint64_t x, int r) { return (x << r) | (x >> (64 - r)); }
static inline uint64_t fmix64(uint64_t k) {
    k ^= k >> 33;
    k *= 0xff51afd7ed558ccdULL;
    k ^= k >> 33;
    k *= 0xc4ceb9fe1a85ec53ULL;
    k ^= k >> 33;
    return k;
}
uint64_t modelKey(const std::string& name) {
    const std::string s = lower(name);
    const uint8_t* data = reinterpret_cast<const uint8_t*>(s.data());
    const size_t len = s.size();
    const size_t nblocks = len / 16;
    uint64_t h1 = 0, h2 = 0;
    const uint64_t c1 = 0x87c37b91114253d5ULL, c2 = 0x4cf5ad432745937fULL;
    for (size_t i = 0; i < nblocks; ++i) {
        uint64_t k1, k2;
        memcpy(&k1, data + i * 16, 8);
        memcpy(&k2, data + i * 16 + 8, 8);
        k1 *= c1; k1 = rotl64(k1, 31); k1 *= c2; h1 ^= k1;
        h1 = rotl64(h1, 27); h1 += h2; h1 = h1 * 5 + 0x52dce729;
        k2 *= c2; k2 = rotl64(k2, 33); k2 *= c1; h2 ^= k2;
        h2 = rotl64(h2, 31); h2 += h1; h2 = h2 * 5 + 0x38495ab5;
    }
    const uint8_t* tail = data + nblocks * 16;
    uint64_t k1 = 0, k2 = 0;
    switch (len & 15) {
    case 15: k2 ^= uint64_t(tail[14]) << 48; [[fallthrough]];
    case 14: k2 ^= uint64_t(tail[13]) << 40; [[fallthrough]];
    case 13: k2 ^= uint64_t(tail[12]) << 32; [[fallthrough]];
    case 12: k2 ^= uint64_t(tail[11]) << 24; [[fallthrough]];
    case 11: k2 ^= uint64_t(tail[10]) << 16; [[fallthrough]];
    case 10: k2 ^= uint64_t(tail[9]) << 8; [[fallthrough]];
    case 9:  k2 ^= uint64_t(tail[8]);
             k2 *= c2; k2 = rotl64(k2, 33); k2 *= c1; h2 ^= k2; [[fallthrough]];
    case 8:  k1 ^= uint64_t(tail[7]) << 56; [[fallthrough]];
    case 7:  k1 ^= uint64_t(tail[6]) << 48; [[fallthrough]];
    case 6:  k1 ^= uint64_t(tail[5]) << 40; [[fallthrough]];
    case 5:  k1 ^= uint64_t(tail[4]) << 32; [[fallthrough]];
    case 4:  k1 ^= uint64_t(tail[3]) << 24; [[fallthrough]];
    case 3:  k1 ^= uint64_t(tail[2]) << 16; [[fallthrough]];
    case 2:  k1 ^= uint64_t(tail[1]) << 8; [[fallthrough]];
    case 1:  k1 ^= uint64_t(tail[0]);
             k1 *= c1; k1 = rotl64(k1, 31); k1 *= c2; h1 ^= k1; break;
    default: break;
    }
    h1 ^= len;
    h2 ^= len;
    h1 += h2;
    h2 += h1;
    h1 = fmix64(h1);
    h2 = fmix64(h2);
    h1 += h2;
    return h1;
}

std::string toUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string out(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &out[0], n, nullptr, nullptr);
    return out;
}

std::wstring toWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring out(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &out[0], n);
    return out;
}

bool pendingText(const std::wstring& path, std::string* text);  // below: a writeFileSoon not on disk yet

bool fileExists(const std::wstring& p) {
    if (pendingText(p, nullptr)) return true;
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring moduleDir() {
    // Under ViceHook's hot reload the plugin runs from a copy in %TEMP%, but GetModuleFileName
    // still reports its path in the mods folder (ViceHook README, "Hot reload").
    wchar_t buf[MAX_PATH] = {};
    DWORD n = GetModuleFileNameW(g_module, buf, MAX_PATH);
    std::wstring p(buf, n);
    size_t slash = p.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"" : p.substr(0, slash + 1);
}

std::wstring dataDir() {
    static std::wstring dir;
    if (dir.empty()) {
        dir = moduleDir() + L"KastCity\\";
        // Before the KastCity rename the folder was ViceVI: move it so settings, bookmarks and outfits carry over.
        const std::wstring old = moduleDir() + L"ViceVI";
        if (GetFileAttributesW(dir.c_str()) == INVALID_FILE_ATTRIBUTES && GetFileAttributesW(old.c_str()) != INVALID_FILE_ATTRIBUTES)
            MoveFileW(old.c_str(), dir.substr(0, dir.size() - 1).c_str());
        CreateDirectoryW(dir.c_str(), nullptr);
    }
    return dir;
}

// Lines of a file's text (a UTF-8 BOM dropped, \r\n or \n).
void addLines(std::vector<std::string>& lines, std::string& cur, const char* buf, size_t n, bool first) {
    size_t i = 0;
    if (first && n >= 3 && (unsigned char)buf[0] == 0xEF && (unsigned char)buf[1] == 0xBB && (unsigned char)buf[2] == 0xBF)
        i = 3;  // UTF-8 BOM
    for (; i < n; ++i) {
        if (buf[i] == '\n') {
            if (!cur.empty() && cur.back() == '\r') cur.pop_back();
            lines.push_back(cur);
            cur.clear();
        } else {
            cur += buf[i];
        }
    }
}

std::vector<std::string> readLines(const std::wstring& path) {
    std::vector<std::string> lines;
    std::string cur;
    std::string pending;
    if (pendingText(path, &pending)) {
        addLines(lines, cur, pending.data(), pending.size(), true);
    } else {
        FILE* f = _wfopen(path.c_str(), L"rb");
        if (!f) return lines;
        char buf[4096];
        size_t n;
        bool first = true;
        while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
            addLines(lines, cur, buf, n, first);
            first = false;
        }
        fclose(f);
    }
    if (!cur.empty()) {
        if (cur.back() == '\r') cur.pop_back();
        lines.push_back(cur);
    }
    return lines;
}

// Write to a temp file and swap it in, so a crash mid-write never leaves a half file.
bool writeNow(const std::wstring& path, const std::string& text) {
    std::wstring tmp = path + L".tmp";
    FILE* f = _wfopen(tmp.c_str(), L"wb");
    if (!f) return false;
    bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
    ok = fclose(f) == 0 && ok;
    if (!ok) { DeleteFileW(tmp.c_str()); return false; }
    return MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}

// settings.ini was written on the game's frame, twice per change (Remember Options' keys, then the menu's): a temp file
// and a swap each, which antivirus software can make take several milliseconds (8-11 ms with perf_log, as a hitch).
// writeFileSoon hands the text to a short-lived thread; the newest text per file wins, so a change written twice in a
// row reaches the disk once. Until it's there, readLines and fileExists give the new text, so a module that loads the
// file meanwhile builds on it. A writeFile of the same file (another module's) supersedes it. The thread holds its own
// reference to KastCity.asi, so an unload or hot reload waits for the write. Not in the simulator: there it's writeFile.
struct Pending {
    std::string text;
    uint64_t gen;
};
std::mutex g_wLock;  // g_pending, g_wGen, g_wRunning
std::map<std::wstring, Pending> g_pending;
uint64_t g_wGen = 0;
bool g_wRunning = false;
std::mutex g_wDisk;  // one write to disk at a time

std::map<std::wstring, double> g_held;  // under g_wLock: files whose writes are dropped until then (holdFiles)
bool heldLocked(const std::wstring& path) {
    if (g_held.empty()) return false;
    auto it = g_held.find(path);
    return it != g_held.end() && now() < it->second;
}

bool pendingText(const std::wstring& path, std::string* text) {
    std::lock_guard<std::mutex> lock(g_wLock);
    if (g_pending.empty()) return false;
    auto it = g_pending.find(path);
    if (it == g_pending.end()) return false;
    if (text) *text = it->second.text;
    return true;
}

// Writes `path` if `gen` is still the newest text for it, then drops it from g_pending.
void writePending(const std::wstring& path, const std::string& text, uint64_t gen) {
    std::lock_guard<std::mutex> disk(g_wDisk);
    {
        std::lock_guard<std::mutex> lock(g_wLock);
        auto it = g_pending.find(path);
        if (it == g_pending.end() || it->second.gen != gen) return;  // replaced meanwhile: the newer one is written next
    }
    if (!writeNow(path, text)) log("could not write %s", toUtf8(path).c_str());
    std::lock_guard<std::mutex> lock(g_wLock);
    auto it = g_pending.find(path);
    if (it != g_pending.end() && it->second.gen == gen) g_pending.erase(it);
}

bool writeFile(const std::wstring& path, const std::string& text) {
    {
        std::lock_guard<std::mutex> lock(g_wLock);
        g_pending.erase(path);  // this text is newer than one still waiting
        if (heldLocked(path)) return true;  // Reset KastCity moved it aside: dropped
    }
    std::lock_guard<std::mutex> disk(g_wDisk);
    return writeNow(path, text);
}

#if defined(_WIN32)
DWORD WINAPI writerMain(void* self) {
    for (;;) {
        std::wstring path;
        std::string text;
        uint64_t gen;
        {
            std::lock_guard<std::mutex> lock(g_wLock);
            if (g_pending.empty()) {
                g_wRunning = false;
                break;
            }
            auto it = g_pending.begin();
            path = it->first;
            text = it->second.text;
            gen = it->second.gen;
        }
        writePending(path, text, gen);
    }
    FreeLibraryAndExitThread(static_cast<HMODULE>(self), 0);
    return 0;
}
#endif

void writeFileSoon(const std::wstring& path, const std::string& text) {
    uint64_t gen;
    {
        std::lock_guard<std::mutex> lock(g_wLock);
        if (heldLocked(path)) return;  // Reset KastCity moved it aside: dropped
        gen = ++g_wGen;
        g_pending[path] = {text, gen};
#if defined(_WIN32)
        if (g_wRunning) return;  // the running writer takes it
        HMODULE self = nullptr;
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&writerMain), &self)) {
            if (HANDLE t = CreateThread(nullptr, 64 * 1024, writerMain, self, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr)) {
                g_wRunning = true;
                CloseHandle(t);
                return;
            }
            FreeLibrary(self);
        }
#endif
    }
    writePending(path, text, gen);  // no thread (or the simulator): now
}

void holdFiles(const std::vector<std::wstring>& paths, double seconds) {
    {
        std::lock_guard<std::mutex> lock(g_wLock);
        const double until = now() + seconds;
        for (const std::wstring& p : paths) {
            g_held[p] = until;
            g_pending.erase(p);
        }
    }
    std::lock_guard<std::mutex> disk(g_wDisk);  // a write of one of them already under way ends before this returns
}

double now() {
    static const double inv = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return 1.0 / double(f.QuadPart);
    }();
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return double(c.QuadPart) * inv;
}

// the game changes it, so state.ini can tell its own references from an earlier run's.
const std::string& gameSessionId() {
    static const std::string id = [] {
        FILETIME start{}, exit{}, kernel{}, user{};
        if (GetProcessTimes(GetCurrentProcess(), &start, &exit, &kernel, &user))
            return fmt("%08lX%08lX-%lu", start.dwHighDateTime, start.dwLowDateTime, GetCurrentProcessId());
        return std::string();
    }();
    return id;
}

// ---- Ini --------------------------------------------------------------------------------------
bool Ini::load(const std::wstring& path) {
    kv.clear();
    if (!fileExists(path)) return false;
    for (const std::string& raw : readLines(path)) {
        std::string l = trim(raw);
        if (l.empty() || l[0] == '#' || l[0] == ';' || l[0] == '[') continue;
        size_t eq = l.find('=');
        if (eq == std::string::npos) continue;
        std::string key = trim(l.substr(0, eq));
        // it stuck to the first key ("KastCity settingsvis_ped"), once more with every save: the key is read back as it was.
        static const std::string kStuck = "KastCity settings";
        while (key.size() > kStuck.size() && key.compare(0, kStuck.size(), kStuck) == 0) key.erase(0, kStuck.size());
        set(key, trim(l.substr(eq + 1)));
    }
    return true;
}

bool Ini::save(const std::wstring& path, const char* header) const {
    std::string out;
    if (header) out += header;
    for (const auto& p : kv) out += p.first + "=" + p.second + "\n";
    return writeFile(path, out);
}

void Ini::saveSoon(const std::wstring& path, const char* header) const {
    std::string out;
    if (header) out += header;
    for (const auto& p : kv) out += p.first + "=" + p.second + "\n";
    writeFileSoon(path, out);
}

std::string Ini::get(const std::string& k, const std::string& def) const {
    for (const auto& p : kv)
        if (p.first == k) return p.second;
    return def;
}

float Ini::getf(const std::string& k, float def) const {
    std::string v = get(k);
    if (v.empty()) return def;
    char* end = nullptr;
    float f = strtof(v.c_str(), &end);
    return (end && end != v.c_str() && std::isfinite(f)) ? f : def;
}

int Ini::geti(const std::string& k, int def) const {
    std::string v = get(k);
    if (v.empty()) return def;
    char* end = nullptr;
    long n = strtol(v.c_str(), &end, 0);
    return (end && end != v.c_str()) ? int(n) : def;
}

void Ini::set(const std::string& k, const std::string& v) {
    for (auto& p : kv)
        if (p.first == k) { p.second = v; return; }
    kv.emplace_back(k, v);
}

void Ini::setf(const std::string& k, float v) { set(k, fmt("%.4f", v)); }
void Ini::seti(const std::string& k, int v) { set(k, fmt("%d", v)); }

}  // namespace util

// ---- pads -------------------------------------------------------------------------------------
// Every pad, merged (buttons OR-ed, so a pad seen two ways is still one press):
//   ViceHook newer than 0.3.2 exports getPadState: XInput (Xbox pads, and whatever Steam Input or DS4Windows shows as
//   one) and, under a layer with SDL3.dll, what the layer reads through it. Older builds don't, so it is looked up,
//   not linked, and XInput is read here instead (all four slots, merged the same way).
//   those reached the menu only when the layer read them through SDL3.dll).
namespace {
typedef BOOL(WINAPI* GetPadStateFn)(util::Pad*);
typedef DWORD(WINAPI* XInputGetStateFn)(DWORD, XINPUT_STATE*);
int g_padFamily = 0;  // util::padFamily
void mergeStick(SHORT& x, SHORT& y, SHORT nx, SHORT ny) {
    if (std::abs(int(nx)) + std::abs(int(ny)) > std::abs(int(x)) + std::abs(int(y))) x = nx, y = ny;
}
}  // namespace

bool util::padState(Pad* out) {
    static_assert(sizeof(Pad) == sizeof(XINPUT_GAMEPAD), "Pad has XINPUT_GAMEPAD's layout");
    static GetPadStateFn hook = nullptr;
    static XInputGetStateFn xinput = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        if (HMODULE vh = GetModuleHandleW(L"ViceHook.dll")) hook = reinterpret_cast<GetPadStateFn>(GetProcAddress(vh, "getPadState"));
        if (!hook) {
            HMODULE m = GetModuleHandleW(L"xinput1_4.dll");
            if (!m) m = LoadLibraryW(L"xinput1_4.dll");
            if (m) xinput = reinterpret_cast<XInputGetStateFn>(GetProcAddress(m, "XInputGetState"));
        }
    }
    *out = Pad{};
    bool any = false;
    if (hook) any = hook(out) != FALSE;
    for (DWORD i = 0; !hook && xinput && i < 4; ++i) {
        XINPUT_STATE s{};
        if (xinput(i, &s) != ERROR_SUCCESS) continue;
        any = true;
        const XINPUT_GAMEPAD& g = s.Gamepad;
        out->buttons |= g.wButtons;
        out->leftTrigger = std::max(out->leftTrigger, g.bLeftTrigger);
        out->rightTrigger = std::max(out->rightTrigger, g.bRightTrigger);
        mergeStick(out->lx, out->ly, g.sThumbLX, g.sThumbLY);
        mergeStick(out->rx, out->ry, g.sThumbRX, g.sThumbRY);
    }
    const WORD fromHook = out->buttons;
    Pad hid{};
    int hidFamily = -1;
    const bool hidAny = pads::readHid(&hid, &hidFamily);
    if (hidAny) {
        any = true;
        out->buttons |= hid.buttons;
        out->leftTrigger = std::max(out->leftTrigger, hid.leftTrigger);
        out->rightTrigger = std::max(out->rightTrigger, hid.rightTrigger);
        mergeStick(out->lx, out->ly, hid.lx, hid.ly);
        mergeStick(out->rx, out->ry, hid.rx, hid.ry);
    }
    // Which labels the menu shows: the style of the pad a button was last pressed on. A press that came through
    // XInput / SDL from a PlayStation or Switch pad (a remapper, or the layer's SDL) shows that pad's style too.
    if (hid.buttons && hidFamily >= 0) g_padFamily = hidFamily;
    else if (fromHook) g_padFamily = pads::connectedFamily();
    // Once per route, the first button seen (KastCity's log says which way pads reach the menu).
    static bool saidHook = false, saidHid = false;
    if (fromHook && !saidHook) {
        saidHook = true;
        log("pads: menu buttons come through %s", hook ? "ViceHook (XInput, and the layer's SDL3 pads)" : "XInput");
    }
    if (hid.buttons && !saidHid) {
        saidHid = true;
        log("pads: menu buttons come from KastCity's own HID reader (%s pad)", hidFamily == 2 ? "Switch Pro" : "PlayStation");
    }
    if (any) pads::padSeen();
    return any;
}

int util::padFamily() { return g_padFamily; }

// === KastCity Unit: jobs ===
namespace jobs {
namespace {
struct Job {
    std::string label;
    std::function<void()> fn;
};
std::vector<Job> g_queue;
std::string g_current;
}  // namespace

bool post(const char* label, std::function<void()> fn) {
    if (g_queue.size() >= 32) {
        util::notify("Busy: %s is still running", i18n::tr(g_current.empty() ? "a job" : g_current.c_str()).c_str());
        return false;
    }
    g_queue.push_back({label ? label : "job", std::move(fn)});
    return true;
}

size_t queued() { return g_queue.size(); }
bool busy() { return !g_current.empty() || !g_queue.empty(); }
const char* current() { return g_current.c_str(); }

void workerMain() {
    // One worker per copy of KastCity: a second start of this fiber (a host that runs a script twice) does nothing,
    // or every job would run twice.
    static bool started = false;
    if (started) {
        util::log("worker script started a second time in this copy: the second one stops");
        return;
    }
    started = true;
    for (;;) {
        if (!g_queue.empty()) {
            Job job = std::move(g_queue.front());
            g_queue.erase(g_queue.begin());
            g_current = job.label;
            job.fn();
            g_current.clear();
        }
        WAIT(0);
    }
}

}  // namespace jobs

// === KastCity Unit: i18n ===
namespace i18n {
namespace {
// The languages in the Language list, in its order: settings.ini code, and the name in the language itself (so
// anyone can find theirs whatever language the menu is in). A locale file is data/locales/<code>.ini.
struct Language {
    const char* code;
    const char* name;
};
constexpr Language kLanguages[] = {
    {"en-US", "English (US)"},
    {"zh-CN", "\xE7\xAE\x80\xE4\xBD\x93\xE4\xB8\xAD\xE6\x96\x87"},  // 简体中文
    {"fr-FR", "Fran\xC3\xA7" "ais"},                                          // Français
    {"de-DE", "Deutsch"},
    {"es-MX", "Espa\xC3\xB1ol (Latinoam\xC3\xA9rica)"},                     // Español (Latinoamérica)
    {"pt-BR", "Portugu\xC3\xAAs (Brasil)"},                                   // Português (Brasil)
    {"ru-RU", "\xD0\xA0\xD1\x83\xD1\x81\xD1\x81\xD0\xBA\xD0\xB8\xD0\xB9"},  // Русский
    {"tr-TR", "T\xC3\xBCrk\xC3\xA7" "e"},                                   // Türkçe
};
std::string g_language = "tr-TR";
std::map<std::string, std::string> g_active;  // the selected language's entries; empty for English

uint64_t fnv1a(std::string_view s) {
    uint64_t h = 14695981039346656037ull;
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ull;
    }
    return h;
}

std::string textKey(std::string_view source) {
    char b[32];
    snprintf(b, sizeof(b), "text.%016llX", static_cast<unsigned long long>(fnv1a(source)));
    return b;
}

std::map<std::string, std::string> readLocale(const std::string& file) {
    std::map<std::string, std::string> out;
    const std::vector<std::string> lines = util::readLines(util::dataDir() + L"locales\\" + util::toWide(file));
    for (const std::string& raw : lines) {
        std::string line = raw;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string trimmed = util::trim(line);
        if (trimmed.empty() || trimmed[0] == '#' || trimmed[0] == ';' || trimmed[0] == '[') continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = util::trim(line.substr(0, eq));
        if (key.empty()) continue;
        out[key] = line.substr(eq + 1);  // Preserve intentional leading spaces in format strings.
    }
    return out;
}

std::string lookup(const std::string& key, std::string_view fallback) {
    auto it = g_active.find(key);
    return it == g_active.end() ? std::string(fallback) : it->second;
}

// The printf conversions in a string, found the way tools/validate_locales.py finds them (so "100% is" is prose,
// not "% i"): %%, then flags -+#0, width, .precision, ll / l / z, and one of diuoxXfFeEgGcs.
std::vector<std::string> formatSpecs(const std::string& s) {
    auto conv = [](char c) { return c != 0 && std::strchr("diuoxXfFeEgGcs", c) != nullptr; };
    auto digit = [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; };
    std::vector<std::string> out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%') continue;
        if (i + 1 < s.size() && s[i + 1] == '%') {
            out.push_back("%%");
            ++i;
            continue;
        }
        size_t j = i + 1;
        while (j < s.size() && s[j] != 0 && std::strchr("-+#0", s[j])) ++j;
        while (j < s.size() && digit(s[j])) ++j;
        if (j + 1 < s.size() && s[j] == '.' && digit(s[j + 1])) {
            j += 2;
            while (j < s.size() && digit(s[j])) ++j;
        }
        size_t k = j;
        if (s.compare(k, 2, "ll") == 0 && k + 2 < s.size() && conv(s[k + 2])) k += 2;
        else if (k + 1 < s.size() && (s[k] == 'l' || s[k] == 'z') && conv(s[k + 1])) ++k;
        if (k < s.size() && conv(s[k])) {
            out.push_back(s.substr(i, k + 1 - i));
            i = k;
        }
    }
    return out;
}

// A %n anywhere (printf would write through it): never accepted from a locale file.
bool hasPercentN(const std::string& s) {
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%') continue;
        if (i + 1 < s.size() && s[i + 1] == '%') { ++i; continue; }
        size_t j = i + 1;
        while (j < s.size() && s[j] != 0 && std::strchr("-+ #0123456789.*hlLzjtI", s[j])) ++j;
        if (j < s.size() && s[j] == 'n') return true;
    }
    return false;
}
}  // namespace

bool setLanguage(const std::string& requested) {
    const std::string selected = languageCode(languageIndex(requested));
    g_active.clear();
    if (selected != "en-US") {
        const std::map<std::string, std::string> english = readLocale("en-US.ini");
        int dropped = 0;
        for (const auto& p : readLocale(selected + ".ini")) {
            // Any text can reach a printf (util::fmt / notify translate their format): check every one with a %.
            if (p.second.find('%') != std::string::npos) {
                const auto en = english.find(p.first);
                const bool ok = !hasPercentN(p.second) &&
                                (en == english.end() ? formatSpecs(p.second).empty() : formatSpecs(en->second) == formatSpecs(p.second));
                if (!ok) {
                    if (++dropped <= 5) util::log("i18n: %s %s: its format doesn't match the English; English is shown", selected.c_str(), p.first.c_str());
                    continue;
                }
            }
            g_active[p.first] = p.second;
        }
        util::log("i18n: %s loaded, %zu entries (%d dropped for a format mismatch)", selected.c_str(), g_active.size(), dropped);
    }
    g_language = selected;
    return selected == requested || requested.empty();
}

bool load() {
    util::Ini settings;
    settings.load(util::dataDir() + L"settings.ini");
    return setLanguage(settings.get("language", "tr-TR"));
}

const std::string& language() { return g_language; }

std::vector<std::string> languages() {
    std::vector<std::string> names;
    for (const Language& l : kLanguages) names.emplace_back(l.name);
    return names;
}

int languageIndex(std::string_view code) {
    for (int i = 0; i < int(std::size(kLanguages)); ++i)
        if (code == kLanguages[i].code) return i;
    return 0;
}

const char* languageCode(int index) {
    return index >= 0 && index < int(std::size(kLanguages)) ? kLanguages[index].code : kLanguages[0].code;
}

// The "s" of an English plural ("%d piece%s"): other languages get "", and write the word in a form that suits any
// count ("pièce(s)", "Teil(e)"), since their plurals aren't an added "s".
const char* plural(long long n) { return g_language == "en-US" && n != 1 ? "s" : ""; }

// A page title in capitals, the way the selected language writes them: Windows' linguistic casing for that locale
// (French and German accents, Cyrillic, Turkish i -> \xC4\xB0), ASCII only for English and Chinese.
std::string heading(std::string_view source) {
    std::string title = tr(source);
#ifdef _WIN32
    if (g_language != "en-US" && g_language != "zh-CN" && !title.empty()) {
        const std::wstring wide = util::toWide(title);
        const std::wstring locale = util::toWide(g_language);
        const DWORD how = LCMAP_UPPERCASE | LCMAP_LINGUISTIC_CASING;
        const int n = LCMapStringEx(locale.c_str(), how, wide.data(), int(wide.size()), nullptr, 0, nullptr, nullptr, 0);
        if (n > 0) {
            std::wstring up(size_t(n), L'\0');
            if (LCMapStringEx(locale.c_str(), how, wide.data(), int(wide.size()), up.data(), n, nullptr, nullptr, 0) > 0)
                return util::toUtf8(up);
        }
    }
#endif
    return util::upper(title);
}

std::string tr(std::string_view source) {
    if (source.empty()) return {};
    return lookup(textKey(source), source);
}

std::string name(const char* domain, std::string_view id, std::string_view fallback) {
    std::string key = "name.";
    key += domain ? domain : "text";
    key += ".";
    key.append(id.data(), id.size());
    return lookup(key, fallback);
}

std::string nameHash(const char* domain, uint32_t id, std::string_view fallback) {
    char b[16];
    snprintf(b, sizeof(b), "0X%08X", id);
    return name(domain, b, fallback);
}
}  // namespace i18n

// === KastCity Unit: models ===
#include "models_default.inc"

namespace models {
namespace {
std::vector<Model> g_list[2];
std::vector<Category> g_cats[2];
size_t g_next[2] = {0, 0};
int g_checked[2] = {0, 0}, g_accepted[2] = {0, 0};
bool g_calibrated[2] = {false, false};
constexpr uint64_t kKnownVehicle = 0x4A107770FE63D53Aull;  // "buffalo", from the game's model table
constexpr uint64_t kKnownPed = 0x6B13B6B43F959856ull;      // "player_story000_00", the protagonist

int categoryIndex(Kind k, const std::string& name) {
    auto& cats = g_cats[k];
    for (size_t i = 0; i < cats.size(); ++i)
        if (cats[i].name == name) return int(i);
    cats.push_back({name, {}});
    return int(cats.size() - 1);
}

void addLine(Kind k, const std::string& raw) {
    std::string l = util::trim(raw);
    if (l.empty() || l[0] == '#') return;
    std::vector<std::string> parts = util::split(l, '|');
    Model m;
    if (parts.size() == 1) {
        m.category = "Other";
        m.name = util::trim(parts[0]);
    } else {
        m.category = util::trim(parts[0]);
        m.name = util::trim(parts[1]);
    }
    if (m.name.empty()) return;
    if (parts.size() >= 3 && parts[2].size() > 2) m.key = strtoull(util::trim(parts[2]).c_str(), nullptr, 16);
    if (!m.key) m.key = util::modelKey(m.name);
    if (parts.size() >= 4) {
        std::string setup;
        for (const std::string& kv : util::split(util::trim(parts[3]), ';')) {
            const std::string t = util::trim(kv);
            if (t.rfind("title=", 0) == 0) m.title = util::trim(t.substr(6));
            else if (!t.empty()) setup += (setup.empty() ? "" : ";") + t;
        }
        m.setup = setup;
    }
    // A model may be listed under several categories (polmav: Helicopters and Emergency), and captured several times
    // in different versions (a police and a plain Lowline).
    for (const Model& o : g_list[k])
        if (o.key == m.key && o.category == m.category && o.setup == m.setup) return;
    g_list[k].push_back(m);
    g_cats[k][size_t(categoryIndex(k, m.category))].items.push_back(int(g_list[k].size() - 1));
}

template <size_t N>
void loadKind(Kind k, const wchar_t* file, const char* const (&fallback)[N]) {
    g_list[k].clear();
    g_cats[k].clear();
    std::wstring path = util::dataDir() + file;
    std::vector<std::string> lines = util::readLines(path);
    if (k == PEDS && !lines.empty()) {
        // old data folder (copying only KastCity.asi) would hide the 310 by class and habitat. When the file has no
        // "Animals/<Class>/<Habitat>" line, its old Animals lines give way to the built-in ones.
        auto starts = [](const std::string& l, const char* p) { return util::trim(l).rfind(p, 0) == 0; };
        if (std::none_of(lines.begin(), lines.end(), [&](const std::string& l) { return starts(l, "Animals/"); })) {
            size_t old = lines.size();
            lines.erase(std::remove_if(lines.begin(), lines.end(), [&](const std::string& l) { return starts(l, "Animals|"); }),
                        lines.end());
            size_t added = 0;
            for (const char* l : fallback)
                if (starts(l, "Animals/")) lines.push_back(l), ++added;
            util::log("%s is from before 0.10.0: its %zu animals replaced by the built-in %zu (copy the new peds.txt to keep this quiet)",
                      util::toUtf8(path).c_str(), old - (lines.size() - added), added);
        }
    }
    if (!lines.empty()) {
        for (const std::string& l : lines) addLine(k, l);
        util::log("%s: %zu models in %zu categories", util::toUtf8(path).c_str(), g_list[k].size(), g_cats[k].size());
    }
    if (k == VEHICLES) {  // Add Current Vehicle to List writes here (0.9.2), so a new vehicles.txt never loses them
        const std::vector<std::string> mine = util::readLines(util::dataDir() + L"vehicles_captured.txt");
        for (const std::string& l : mine) addLine(k, l);
        if (!mine.empty()) util::log("vehicles_captured.txt: %zu lines", mine.size());
    }
    if (g_list[k].empty()) {
        for (const char* l : fallback) addLine(k, l);
        util::log("%s missing or empty: using the built-in list (%zu models)", util::toUtf8(path).c_str(), g_list[k].size());
    }
    for (const std::string& l : addons::dataLines(int(k))) addLine(k, l);  // categories of addons are "Addon: Category"
    g_next[k] = 0;
    g_checked[k] = g_accepted[k] = 0;
    g_calibrated[k] = false;
}
}  // namespace

void load() {
    loadKind(VEHICLES, L"vehicles.txt", kDefaultVehicles);
    loadKind(PEDS, L"peds.txt", kDefaultPeds);
}

std::vector<Model>& list(Kind k) { return g_list[k]; }
std::vector<Category>& categories(Kind k) { return g_cats[k]; }
int checked(Kind k) { return g_checked[k]; }
int accepted(Kind k) { return g_accepted[k]; }
bool validationDone() { return g_next[VEHICLES] >= g_list[VEHICLES].size() && g_next[PEDS] >= g_list[PEDS].size(); }

const Model* find(Kind k, uint64_t key) {
    for (const Model& m : g_list[k])
        if (m.key == key) return &m;
    return nullptr;
}

void validateSome(int budget) {
    if (!game::me().valid()) return;  // not in the world yet
    for (int k = 0; k < 2 && budget > 0; ++k) {
        Kind kind = Kind(k);
        if (!g_calibrated[k]) {
            bool ok = kind == VEHICLES ? game::modelIsVehicle(kKnownVehicle) : game::modelIsPed(kKnownPed);
            if (!ok) continue;  // the game can't answer yet; try again next frame
            g_calibrated[k] = true;
            util::log("model check calibrated for %s", kind == VEHICLES ? "vehicles" : "peds");
        }
        auto& lst = g_list[k];
        while (budget > 0 && g_next[k] < lst.size()) {
            Model& m = lst[g_next[k]++];
            --budget;
            if (m.state != 0) {  // 0.13.1: a model listed twice (or a boat listed under Boats too) counts as checked too, so
                ++g_checked[k];  // checked reaches listed (Diagnostics said 327 / 327 / 362 and looked unfinished)
                if (m.state > 0) ++g_accepted[k];
                continue;
            }
            bool ok = kind == VEHICLES ? game::modelIsVehicle(m.key) : game::modelIsPed(m.key);
            // Duplicates (same model in two categories) share the verdict.
            for (Model& o : lst)
                if (o.key == m.key) o.state = ok ? 1 : -1;
            ++g_checked[k];
            if (ok) ++g_accepted[k];
            if (ok && kind == VEHICLES && m.category != "Boats" && game::modelIsBoat(m.key)) {
                // The game says it's a boat: list it under Boats too.
                Model copy = m;
                copy.category = "Boats";
                lst.push_back(copy);
                g_cats[k][size_t(categoryIndex(kind, "Boats"))].items.push_back(int(lst.size() - 1));
            }
        }
    }
}

std::string vehicleName(const Model& m) {
    return i18n::name("vehicle", m.name, m.title.empty() ? prettyName(m.name) : m.title);
}
std::string vehicleName(uint64_t key) {
    for (const Model& m : g_list[VEHICLES])
        if (m.key == key && !m.title.empty()) return vehicleName(m);
    const Model* m = find(VEHICLES, key);
    return m ? vehicleName(*m) : std::string();
}

std::string prettyName(const std::string& name) {
    std::string out;
    bool cap = true;
    for (char c : name) {
        if (c == '_') { out += ' '; cap = true; continue; }
        out += cap && c >= 'a' && c <= 'z' ? char(c - 32) : c;
        cap = false;
    }
    return out;
}

}  // namespace models

// === KastCity Unit: wine ===
#ifdef _WIN32

#include <cstdio>
#include <cstring>

#pragma comment(lib, "advapi32.lib")

namespace wine {
namespace {
bool g_checked = false, g_wine = false, g_gamescope = false, g_wayland = false;
char g_version[64] = "";
std::string g_host;
double g_lastDraw = -1e9, g_lastToast = -1e9;
// ViceHook shows a notification for 4.5 s and fades it for 0.4 s (overlay.cpp kToastMs, kFadeMs); then Gamescope needs
// a frame or two of the empty overlay.
constexpr double kLinger = 0.4, kToastLinger = 4.5 + 0.4 + 0.4;

std::string env(const char* name) {
    char b[1024];
    const DWORD n = GetEnvironmentVariableA(name, b, sizeof(b));
    return n > 0 && n < sizeof(b) ? std::string(b, n) : std::string();
}

void check() {
    if (g_checked) return;
    g_checked = true;
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    if (!nt) return;
    using VersionFn = const char*(__cdecl*)();
    auto version = reinterpret_cast<VersionFn>(reinterpret_cast<void*>(GetProcAddress(nt, "wine_get_version")));
    if (!version) return;
    g_wine = true;
    if (const char* v = version()) snprintf(g_version, sizeof(g_version), "%s", v);
    using HostFn = void(__cdecl*)(const char**, const char**);
    if (auto host = reinterpret_cast<HostFn>(reinterpret_cast<void*>(GetProcAddress(nt, "wine_get_host_version")))) {
        const char* sys = nullptr;
        const char* rel = nullptr;
        host(&sys, &rel);
        g_host = std::string(sys ? sys : "?") + (rel ? std::string(" ") + rel : std::string());
    }
    g_gamescope = !env("GAMESCOPE_WAYLAND_DISPLAY").empty() || util::lower(env("XDG_CURRENT_DESKTOP")) == "gamescope";
    g_wayland = util::lower(env("XDG_SESSION_TYPE")) == "wayland" || !env("WAYLAND_DISPLAY").empty();
}

bool waylandDriver() {
    // Proton's Wayland driver (PROTON_ENABLE_WAYLAND=1; Wine's winewayland.drv): the game draws straight to Wayland.
    return GetModuleHandleW(L"winewayland.drv") != nullptr || env("PROTON_ENABLE_WAYLAND") == "1";
}

const char* orNone(const std::string& s) { return s.empty() ? "-" : s.c_str(); }

// Gamescope: Wine's UseTakeFocus off, once, if it isn't set (#38).
void takeFocus() {
    static const char kKey[] = "Software\\Wine\\X11 Driver";
    HKEY k = nullptr;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, kKey, 0, KEY_QUERY_VALUE, &k) == ERROR_SUCCESS) {
        char v[32] = "";
        DWORD type = 0, size = sizeof(v) - 1;
        const LONG r = RegQueryValueExA(k, "UseTakeFocus", nullptr, &type, reinterpret_cast<BYTE*>(v), &size);
        RegCloseKey(k);
        if (r == ERROR_SUCCESS) {
            v[size < sizeof(v) ? size : sizeof(v) - 1] = 0;
            util::log("Linux: Gamescope; Wine's UseTakeFocus is set (%s), left as it is (N lets the menu get your keys)", v);
            return;
        }
    }
    k = nullptr;
    if (RegCreateKeyExA(HKEY_CURRENT_USER, kKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS) {
        util::log("Linux: Gamescope, but Wine's settings (HKCU\\%s) couldn't be opened to turn UseTakeFocus off: if the "
                  "menu doesn't get your keys, set UseTakeFocus=N there yourself (INSTALL.txt, Linux)", kKey);
        return;
    }
    const LONG r = RegSetValueExA(k, "UseTakeFocus", 0, REG_SZ, reinterpret_cast<const BYTE*>("N"), 2);
    RegCloseKey(k);
    if (r != ERROR_SUCCESS) {
        util::log("Linux: Gamescope, but UseTakeFocus=N couldn't be saved in HKCU\\%s (error %ld)", kKey, long(r));
        return;
    }
    util::log("Linux: Gamescope: set UseTakeFocus=N in HKCU\\%s (it wasn't set), so Wine hands the game the keyboard "
              "from the next start on (#38)", kKey);
    util::notify("Gamescope: KastCity turned off Wine's UseTakeFocus so the menu gets your keys. Restart the game once");
}
}  // namespace

bool detected() {
    check();
    return g_wine;
}
bool gamescope() {
    check();
    return g_wine && g_gamescope;
}

void startup() {
    if (!detected()) return;
    const bool wl = waylandDriver();
    util::log("Linux: Wine %s on %s; session %s (WAYLAND_DISPLAY %s, DISPLAY %s), desktop %s, Gamescope %s, "
              "Proton's Wayland driver %s",
              g_version[0] ? g_version : "?", g_host.empty() ? "?" : g_host.c_str(), orNone(env("XDG_SESSION_TYPE")),
              orNone(env("WAYLAND_DISPLAY")), orNone(env("DISPLAY")), orNone(env("XDG_CURRENT_DESKTOP")),
              g_gamescope ? "yes" : "no", wl ? "on" : "off");
    if (g_gamescope) {
        takeFocus();
        return;
    }
    if (!g_wayland || wl) return;
    // Wayland through XWayland: the overlay can come out black or not at all (#22) or flicker (#87). Once, ever.
    util::log("Linux: Wayland through XWayland: if the menu is black, invisible or flickers, play borderless (Alt+Enter) "
              "or start the game with PROTON_ENABLE_WAYLAND=1 (#22, #87)");
    const std::wstring file = util::dataDir() + L"settings.ini";
    util::Ini ini;
    ini.load(file);
    if (ini.geti("linux_wayland_tip", 0) != 0) return;
    ini.seti("linux_wayland_tip", 1);
    ini.save(file, nullptr);
    util::notify("Linux on Wayland: menu black or flickering? Play borderless (Alt+Enter), or add "
                 "PROTON_ENABLE_WAYLAND=1 to the game's launch options");
}

void frame(double now, bool drew) {
    if (!gamescope()) return;
    if (drew) {
        g_lastDraw = now;
        return;
    }
    if (now - g_lastDraw < kLinger || now - g_lastToast < kToastLinger)
        drawRect(0.f, 0.f, ui::PX(1.f), ui::PY(1.f), 0x00000001u);
}

void noteToast() {
    if (detected()) g_lastToast = util::now();
}

std::string scripts(std::string s) {
    if (!detected()) return s;
    for (const char* from : {"update.bat", "install.bat"}) {
        const std::string f = from, t = f.substr(0, f.size() - 3) + "sh";
        for (size_t p = s.find(f); p != std::string::npos; p = s.find(f, p + t.size())) s.replace(p, f.size(), t);
    }
    return s;
}
}  // namespace wine
#else
namespace wine {
bool detected() { return false; }
bool gamescope() { return false; }
void startup() {}
void frame(double, bool) {}
void noteToast() {}
std::string scripts(std::string s) { return s; }
}  // namespace wine
#endif

// === KastCity Unit: instance ===
#ifdef _WIN32
#include <tlhelp32.h>
#endif

#include <atomic>

// Marks this build as one that takes part in the election, so the owner never stops a copy that already waits.
// Kept in the image as a string (looked for by other copies, see foreignCopy).
extern "C" const char kKastCityInstanceMarker[] = "KastCity-SingleInstance/1";

extern HMODULE g_module;  // main.cpp

namespace instance {
namespace {
constexpr int kOwnerLostFrames = 45;  // ~0.75 s of this copy's frames with no owner heartbeat

struct Shared {
    volatile int64_t owner;      // module base of the copy that runs, 0: none
    volatile int64_t beat;       // bumped by the owner every frame
    volatile int64_t claims;     // how many times the game changed hands (diagnostics)
    wchar_t ownerPath[MAX_PATH];  // the owner's .asi, for the log of a waiting copy
};

Shared* g_shared = nullptr;
#ifdef _WIN32
HANDLE g_mapping = nullptr;
#else
Shared g_local{};  // the simulator: one process, one plugin image
#endif
int64_t g_self = 0;
bool g_owner = false;
int64_t g_lastBeat = -1;
int g_still = 0;
std::wstring g_selfPath;

std::wstring modulePath(HMODULE m) {
    wchar_t buf[MAX_PATH] = {};
    DWORD n = GetModuleFileNameW(m, buf, MAX_PATH);  // ViceHook answers with the mods folder path for its copies
    return std::wstring(buf, n < MAX_PATH ? n : 0);
}
std::string fileName(const std::wstring& path) {
    size_t s = path.find_last_of(L"\\/");
    return util::toUtf8(s == std::wstring::npos ? path : path.substr(s + 1));
}

bool attach() {
    if (g_shared) return true;
#ifdef _WIN32
    wchar_t name[64];
    swprintf(name, 64, L"Local\\KastCity.Instance.%lu", GetCurrentProcessId());
    g_mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Shared), name);
    if (!g_mapping) return false;
    g_shared = static_cast<Shared*>(MapViewOfFile(g_mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Shared)));
    if (!g_shared) {
        CloseHandle(g_mapping);
        g_mapping = nullptr;
        return false;
    }
#else
    g_shared = &g_local;
#endif
    return true;
}

int64_t cas(volatile int64_t* p, int64_t to, int64_t from) {
#ifdef _WIN32
    return InterlockedCompareExchange64(p, to, from);
#else
    return __sync_val_compare_and_swap(p, from, to);
#endif
}
void bump(volatile int64_t* p) {
#ifdef _WIN32
    InterlockedIncrement64(p);
#else
    __sync_fetch_and_add(p, 1);
#endif
}

bool claim(int64_t from) {
    if (cas(&g_shared->owner, g_self, from) != from) return false;
    bump(&g_shared->beat);
    bump(&g_shared->claims);
    const size_t n = std::min(g_selfPath.size(), size_t(MAX_PATH - 1));
    std::copy(g_selfPath.begin(), g_selfPath.begin() + n, g_shared->ownerPath);
    g_shared->ownerPath[n] = 0;
    g_owner = true;
    return true;
}

#ifdef _WIN32
bool contains(const uint8_t* lo, size_t n, const char* s) {
    const size_t k = strlen(s);
    if (n < k) return false;
    const uint8_t* end = lo + n - k;
    for (const uint8_t* p = lo; p <= end; ++p) {
        p = static_cast<const uint8_t*>(memchr(p, s[0], size_t(end - p) + 1));
        if (!p) return false;
        if (memcmp(p, s, k) == 0) return true;
    }
    return false;
}

// Does this module carry KastCity's code? Only its initialised data sections are read (what a compiler puts
// strings in), each only if Windows says it's readable. 0: no, 1: an older copy or a fork, 2: a copy that waits.
int kind(uint8_t* base) {
    __try {
        auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
        auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE) return 0;
        auto sec = IMAGE_FIRST_SECTION(nt);
        bool prefix = false, spawner = false, marker = false;
        for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
            const DWORD c = sec[i].Characteristics;
            if (!(c & IMAGE_SCN_CNT_INITIALIZED_DATA) || (c & IMAGE_SCN_MEM_EXECUTE) || !(c & IMAGE_SCN_MEM_READ)) continue;
            const uint8_t* lo = base + sec[i].VirtualAddress;
            const size_t n = std::min<size_t>(sec[i].Misc.VirtualSize, 64u << 20);
            MEMORY_BASIC_INFORMATION mi;
            if (!n || !VirtualQuery(lo, &mi, sizeof(mi)) || mi.State != MEM_COMMIT) continue;
            prefix = prefix || contains(lo, n, "[KastCity] ");
            spawner = spawner || contains(lo, n, "Despawn Previous");
            marker = marker || contains(lo, n, kKastCityInstanceMarker);
        }
        if (!prefix || !spawner) return 0;
        return marker ? 2 : 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

struct Seen { uint64_t base; std::wstring path; };  // a module ViceHook may unload, and another may load at its base
std::vector<Seen> g_seen;
bool g_warnedHooks = false;

std::wstring folderOf(const std::wstring& p) {
    size_t s = p.find_last_of(L"\\/");
    return s == std::wstring::npos ? L"" : p.substr(0, s + 1);
}
#endif

// On the owner (see heartbeat for when): plugins in the mods folder not looked at yet.
void scan() {
#ifdef _WIN32
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
    if (snap == INVALID_HANDLE_VALUE) return;
    const std::wstring mods = util::moduleDir();
    std::vector<std::string> hooks;
    std::vector<uint64_t> present;  // every module loaded now, to tell which addons are gone
    MODULEENTRY32W me;
    me.dwSize = sizeof(me);
    for (BOOL ok = Module32FirstW(snap, &me); ok; ok = Module32NextW(snap, &me)) {
        const uint64_t base = reinterpret_cast<uint64_t>(me.modBaseAddr);
        HMODULE m = me.hModule;
        present.push_back(base);
        if (GetProcAddress(m, "scriptRegister") && GetProcAddress(m, "getHookVersion")) hooks.push_back(util::toUtf8(modulePath(m)));
        if (int64_t(base) == g_self) continue;
        const std::wstring path = modulePath(m);
        bool known = false;
        for (const Seen& s : g_seen) known = known || (s.base == base && s.path == path);
        if (known) continue;
        g_seen.push_back({base, path});
        // Plugins only: modules ViceHook loaded from the mods folder (its copies report that folder too).
        int k = 0;
        const bool inMods = !mods.empty() && folderOf(path).size() == mods.size() && _wcsnicmp(folderOf(path).c_str(), mods.c_str(), mods.size()) == 0;
        if (inMods) k = kind(me.modBaseAddr);
        if (inMods && k == 0) addons::found(m, path);
        if (k == 1) {
            scriptUnregister(m);
            util::log("instance: %s at %p is another copy of KastCity (older, or built from it): its scripts are stopped, "
                      "so nothing runs twice. Keep one of the two in the mods folder.",
                      fileName(path).c_str(), me.modBaseAddr);
            util::notify("%s is another copy of KastCity: stopped it so nothing runs twice. Remove one of them from the mods folder.",
                         fileName(path).c_str());
        } else if (k == 2) {
            util::log("instance: %s at %p is another copy of KastCity (it waits, so it does nothing)", fileName(path).c_str(), me.modBaseAddr);
        }
    }
    CloseHandle(snap);
    addons::reap(present);
    if (hooks.size() > 1 && !g_warnedHooks) {
        g_warnedHooks = true;
        std::string all;
        for (const std::string& h : hooks) all += (all.empty() ? "" : ", ") + h;
        util::log("instance: ViceHook is loaded %zu times (%s): every plugin may run twice. Keep one ViceHook.dll.", hooks.size(), all.c_str());
        util::notify("ViceHook is loaded %zu times: plugins can run twice. Keep one ViceHook.dll (ViceHook.log has the paths).", hooks.size());
    }
#endif
}
double g_nextScan = 0, g_scanStart = 0;
}  // namespace

bool waitForTurn() {
    g_self = int64_t(reinterpret_cast<uintptr_t>(g_module ? g_module : reinterpret_cast<HMODULE>(&g_shared)));
    g_selfPath = modulePath(g_module);
    if (!attach()) {
#ifdef _WIN32
        util::log("instance: no shared memory (Windows error %lu): running without the one-copy check", (unsigned long)GetLastError());
#endif
        return true;
    }
    bool told = false;
    for (;;) {
        const int64_t cur = g_shared->owner;
        if (cur == g_self || (cur == 0 && claim(0))) break;
        if (cur != 0) {
            const int64_t beat = g_shared->beat;
            if (beat != g_lastBeat) { g_lastBeat = beat; g_still = 0; }
            else if (++g_still >= kOwnerLostFrames && claim(cur)) {
                util::log("instance: the KastCity that ran this game stopped; this copy (%s) takes over", fileName(g_selfPath).c_str());
                break;
            }
            if (!told) {
                told = true;
                util::log("instance: another KastCity (%s) already runs this game; this copy (%s) waits and does nothing",
                          fileName(g_shared->ownerPath).c_str(), fileName(g_selfPath).c_str());
            }
        }
        WAIT(0);
    }
    g_owner = true;
    g_nextScan = 0;
    return true;
}

bool heartbeat(double now) {
    if (!g_shared) return true;
    if (g_shared->owner != g_self) {  // taken over (this copy's fibers stalled): stop acting at once
        if (g_owner) util::log("instance: another copy took over this game; this copy (%s) stops", fileName(g_selfPath).c_str());
        g_owner = false;
        return false;
    }
    bump(&g_shared->beat);
    // Plugins load when ViceHook starts (and on a hot reload, which restarts this copy too): look at once, again
    // after 5 s and 30 s for a late loader, then rarely. A module snapshot costs about a millisecond.
    if (now >= g_nextScan) {
        if (g_scanStart == 0) g_scanStart = now;
        const double age = now - g_scanStart;
        g_nextScan = now + (age < 5.0 ? 5.0 : age < 30.0 ? 25.0 : 120.0);
        scan();
    }
    return true;
}

bool owner() { return !g_shared || g_owner; }

// Any thread (pads.cpp's reader): the shared block's owner is another copy (after a hot reload, the new one).
bool otherCopyOwns() {
    if (!g_shared || !g_self) return false;
    const int64_t o = g_shared->owner;
    return o != 0 && o != g_self;
}

void rescan() {
    if (owner()) scan();
}

void release() {
    if (!g_shared) return;
    if (g_owner) cas(&g_shared->owner, 0, g_self);
    g_owner = false;
#ifdef _WIN32
    UnmapViewOfFile(g_shared);
    if (g_mapping) CloseHandle(g_mapping);
    g_mapping = nullptr;
#endif
    g_shared = nullptr;
}

std::string status() {
    if (!g_shared) return i18n::tr("no check");
    return util::fmt("%s (game changed hands %lld time%s)", i18n::tr(g_owner ? "this copy runs the game" : "waiting").c_str(),
                     (long long)g_shared->claims, i18n::plural(g_shared->claims));
}

}  // namespace instance

// === KastCity Unit: nokey ===
namespace vnokey {
namespace {
constexpr uint64_t kSetLockState = 0xF8A2AA2669087595ull;  // SET_VEHICLE_DOORS_LOCKED (vehicle, state)
constexpr uint64_t kImmobilizerA = 0xE0EF4FFB6A7C23C7ull;  // (vehicle, BOOL): FALSE clears bit 13
constexpr uint64_t kImmobilizerB = 0xEF7185CF3B34C7C6ull;  // (vehicle, BOOL): FALSE clears bit 12
constexpr int kUnlocked = 1;
constexpr double kAgain[] = {0.0, 1.0, 4.0};                // seconds after the spawn
constexpr size_t kMaxJobs = 64;

struct Job {
    Vehicle v;
    double born = 0;
    int next = 0;  // index into kAgain
};
std::vector<Job> g_jobs;
bool g_on = true;
}  // namespace

bool supported() {
    return game::nativeOk(kSetLockState) && game::nativeOk(kImmobilizerA) && game::nativeOk(kImmobilizerB);
}

bool unlock(const Vehicle& v) {
    if (!game::exists(v) || !supported()) return false;
    vh::invoke<void>(kSetLockState, v, kUnlocked);
    vh::invoke<void>(kImmobilizerA, v, FALSE);
    vh::invoke<void>(kImmobilizerB, v, FALSE);
    return true;
}

void watch(const Vehicle& v) {
    if (!g_on || !game::exists(v)) return;
    g_jobs.erase(std::remove_if(g_jobs.begin(), g_jobs.end(), [&](const Job& j) { return j.v == v; }), g_jobs.end());
    if (g_jobs.size() >= kMaxJobs) g_jobs.erase(g_jobs.begin());  // a burst of spawns: the oldest job goes
    g_jobs.push_back({v, util::now(), 0});
}

void tick(double now) {
    for (size_t i = 0; i < g_jobs.size();) {
        Job& j = g_jobs[i];
        bool done = !game::exists(j.v);
        if (!done && now >= j.born + kAgain[j.next]) {
            const bool ok = unlock(j.v);
            if (j.next == 0) util::log("nokey: spawned vehicle %s", ok ? "unlocked (lock state 1, immobilizer cleared)" : "not unlocked (natives missing)");
            done = !ok || ++j.next >= int(sizeof kAgain / sizeof kAgain[0]);
        }
        if (done) g_jobs.erase(g_jobs.begin() + long(i));
        else ++i;
    }
}

bool& enabled() { return g_on; }

}  // namespace vnokey

// === KastCity Unit: failsafe ===
namespace failsafe {
namespace {
constexpr uint32_t kJason = 0x072B3FF4u, kLucia = 0xD058819Fu;  // joaat("player_jason"), joaat("player_lucia")
constexpr double kEvery = 3.0;          // seconds between looks at the lead until their point is taken
constexpr double kEverySlow = 15.0;     // after a minute of incomplete looks (a damaged save): slower
constexpr double kAfterControl = 4.0;   // seconds in control of a ped before it counts as settled
constexpr size_t kMostPieces = 96;      // a lead wears 30 to 60: more is not a look to keep
constexpr size_t kMostWardrobe = 64;

struct Snap {
    uint64_t model = 0;
    long long at = 0;            // unix time
    std::string session, why;
    std::vector<metaped::Worn> pieces;  // item != 0, one per item, keys where known
    std::vector<uint32_t> wardrobe;     // what their wardrobe said they wear (worn flags, no body item)
    uint64_t sig = 0;
    bool empty() const { return pieces.empty(); }
};
Snap g_latest[2], g_golden[2];  // 0 Lucia, 1 Jason
bool g_loaded = false;
std::string g_written;           // the file's text as last written (or read): nothing is written while it's the same
bool g_taken[2] = {false, false};    // this session's point is taken (or found unchanged)
bool g_changed[2] = {false, false};  // a change of the session happened (or was about to)
bool g_saidBad[2] = {false, false};  // "incomplete look" logged this session
int g_badTries[2] = {0, 0};
uint64_t g_lastSig[2] = {0, 0};
double g_next = 0, g_since = 0;
Ped g_lastMe;
bool g_restoring = false;

constexpr double kAutoEvery = 2.0;      // seconds between looks at the lead you play
constexpr double kAutoAfter = 8.0;      // without a head or body this long: repaired (Wear Their Look puts its look back in 1 to 4 s)
constexpr double kAutoWindow = 600.0;   // at most kAutoMost repairs per lead in this long
constexpr int kAutoMost = 2;
#if defined(_WIN32)
bool g_auto = true;
#else
bool g_auto = false;  // the simulator: on where a test asks (testAuto), so the other runs' made-up looks are left alone
#endif
double g_autoNext = 0, g_autoPedSince = 0;
Ped g_autoPed;
std::vector<metaped::Component> g_autoLook;  // the lead's look when last read whole or broken (nothing read while it's the same)
double g_uncheckedSince = 0;                 // since when the lead hasn't been read (a new ped, a job of KastCity's); -1 read
constexpr double kUncheckedHold = 20.0;      // the saves wait at most this long for that read
double g_brokenSince[2] = {-1, -1};          // since when the lead has had no head or body (-1: whole)
std::string g_brokenWhat[2];
int g_autoDone[2] = {0, 0};
double g_autoWin[2] = {-1e9, -1e9};
bool g_autoSaid[2] = {false, false};
constexpr DWORD kHoldMs = 1500;            // renewed every frame while needed: it lapses by itself
using HoldFn = uint32_t (*)(DWORD);
using RunningFn = int (*)();
HoldFn g_holdFn = nullptr;
RunningFn g_runningFn = nullptr;
double g_saveLookAt = -1e9;
// too (a save made then loads you in it; Repair Automatically still puts a broken lead right after the load).
bool g_holdModel = true;
bool g_saveNoApiSaid = false, g_cantHold = false, g_holding = false, g_saidWait = false;
bool g_holdSaid = false;  // the hold was logged (a short one while the lead is checked after a change isn't, unless a save waits)
int g_saveStep = 0;                          // 1: a save let go with the held outfits taken out: waiting for it to be written
uint32_t g_heldWas[2] = {0, 0};
double g_saveLetGoAt = 0, g_waitSince = -1;
enum : int { kNoReason, kLookOn, kBroken, kModel, kUnchecked };

const char* whoName(int w) { return w == 1 ? "Jason" : "Lucia"; }
std::wstring path() { return util::dataDir() + L"restore_point.ini"; }

bool isHead(uint32_t c) { return c == 0x378AD10Cu || c == 0xC43CD230u || c == 0x61326BC9u; }  // heads (alt, proxy)
// MetaPed "costume": the animal suits, the onesie, coveralls and unitards. One covers the body (the game may take the
// body layers under it away), never the head: the animal suits leave the lead's head on and put a mask over it.
constexpr uint32_t kCostume = 0x596DBAB8u;
struct Health { bool read = false, head = false, suit = false; int layers = 0, parts = 0; };
Health measure(const std::vector<metaped::Worn>& v) {
    Health h;
    h.read = !v.empty();
    for (const metaped::Worn& x : v) {
        if (isHead(x.cat)) h.head = true;
        else if (x.cat == kCostume) h.suit = true;        // 0.13.1: a body in a suit is a body (never "repaired" out of it)
        else if (metaped::buildPart(x.cat)) ++h.layers;   // basetops / basebottoms, bodyuppers / bodylowers, fullbody
        else if (metaped::bodyPart(x.cat)) ++h.parts;     // eyes, teeth, brows, lashes, nails, skin tone...
    }
    return h;
}
const Snap* reference(int w) { return !g_latest[w].empty() ? &g_latest[w] : !g_golden[w].empty() ? &g_golden[w] : nullptr; }
// A body is there: a body layer; or, on a body whose layers the game doesn't list (Jason's live look lists none of
// basetops / basebottoms), as many of the other body parts as the lead's restore point has (half at least), or 4 with
// no point yet. strict false (the checks other code asks): with no point to compare with, only the head counts.
bool bodyOk(const Health& h, int w, bool strict) {
    if (h.layers > 0 || h.suit) return true;  // a suit isn't counted as a layer: a point taken in one doesn't ask for it
    if (const Snap* ref = reference(w)) {
        const Health r = measure(ref->pieces);
        return r.layers == 0 && h.parts * 2 >= r.parts;
    }
    return !strict || h.parts >= 4;
}
std::string missingText(const Health& h, int w, bool strict) {
    const bool body = bodyOk(h, w, strict);
    return !h.head && !body ? "no head and no body" : !h.head ? "no head" : !body ? "no body" : "head, body ok";
}
uint64_t sigOf(const std::vector<metaped::Worn>& v, uint64_t model) {
    std::vector<uint32_t> items;
    for (const metaped::Worn& x : v) if (x.item) items.push_back(x.item);
    std::sort(items.begin(), items.end());
    uint64_t h = 1469598103934665603ull ^ model;
    for (uint32_t i : items) { h ^= i; h *= 1099511628211ull; }
    return h ? h : 1;
}
// Every piece on p now, raw (body parts with no item included: they count for the head and body), false: unreadable.
bool readRaw(const Ped& p, std::vector<metaped::Worn>* raw) {
    raw->clear();
    return game::exists(p) && metaped::worn(p, raw, nullptr) && !raw->empty();
}
// The pieces worth keeping: one per item, item set, at most kMostPieces.
std::vector<metaped::Worn> keepable(const std::vector<metaped::Worn>& raw) {
    std::vector<metaped::Worn> out;
    for (const metaped::Worn& x : raw)
        if (x.item && out.size() < kMostPieces &&
            std::none_of(out.begin(), out.end(), [&x](const metaped::Worn& y) { return y.item == x.item; }))
            out.push_back(x);
    return out;
}

// ---- the file --------------------------------------------------------------------------------------------------
std::string clean(std::string s) {
    for (char& c : s) if (c == '|' || c == ',' || c == '\n' || c == '\r' || c == '=') c = '_';
    return s;
}
std::string encode(const Snap& s) {
    if (s.empty()) return "";
    std::string out = util::fmt("%016llX|%lld|%s|%s|", (unsigned long long)s.model, s.at, clean(s.session).c_str(), clean(s.why).c_str());
    for (size_t i = 0; i < s.wardrobe.size(); ++i) out += util::fmt("%s%08X", i ? "," : "", s.wardrobe[i]);
    out += "|";
    // the Wardrobe's 1:1 tokens (outfits.ini: =item:category[:key lo:key hi:gender])
    for (size_t i = 0; i < s.pieces.size(); ++i) {
        const metaped::Worn& x = s.pieces[i];
        out += util::fmt("%s=%08X:%08X", i ? "," : "", x.item, x.cat) +
               (x.keyAt >= 0 ? util::fmt(":%016llX:%08X:%d", (unsigned long long)x.key.lo, x.key.hi, x.key.gender) : std::string());
    }
    return out;
}
bool token(const std::string& e, std::vector<metaped::Worn>* out) {
    if (e.empty() || e[0] != '=') return false;
    const std::vector<std::string> f = util::split(e.substr(1), ':');
    if (f.size() < 2) return false;
    metaped::Worn x;
    x.item = uint32_t(strtoul(f[0].c_str(), nullptr, 16));
    x.cat = uint32_t(strtoul(f[1].c_str(), nullptr, 16));
    if (f.size() >= 5) {
        x.key.lo = strtoull(f[2].c_str(), nullptr, 16);
        x.key.hi = uint32_t(strtoul(f[3].c_str(), nullptr, 16));
        x.key.gender = atoi(f[4].c_str());
        x.keyAt = x.key.lo ? 0 : -1;
    }
    if (x.item && out->size() < kMostPieces) out->push_back(x);
    return true;
}
Snap decode(const std::string& v) {
    Snap s;
    const std::vector<std::string> f = util::split(v, '|');
    if (f.size() < 6) return s;
    s.model = strtoull(f[0].c_str(), nullptr, 16);
    s.at = atoll(f[1].c_str());
    s.session = f[2];
    s.why = f[3];
    for (const std::string& x : util::split(f[4], ','))
        if (const uint32_t i = uint32_t(strtoul(util::trim(x).c_str(), nullptr, 16)); i && s.wardrobe.size() < kMostWardrobe) s.wardrobe.push_back(i);
    for (const std::string& x : util::split(f[5], ',')) token(util::trim(x), &s.pieces);
    s.sig = sigOf(s.pieces, s.model);
    // a point is only ever written whole; one edited by hand without a head is dropped
    const Health h = measure(s.pieces);
    if (!h.head || (h.layers == 0 && h.parts < 4)) return Snap{};
    return s;
}
std::string text() {
    std::string out = "# KastCity: restore points for Jason and Lucia (Player > Model Changer > Restore Character (Failsafe)).\n"
                      "# latest: the last whole look kept; golden: the first good one, kept until Save Current As Restore Point.\n";
    for (int w : {1, 0}) {
        const std::string k = w ? "jason" : "lucia";
        out += k + "_latest=" + encode(g_latest[w]) + "\n";
        // the same point twice is written once
        const bool same = !g_golden[w].empty() && g_golden[w].sig == g_latest[w].sig && g_golden[w].at == g_latest[w].at;
        out += k + "_golden=" + (same ? std::string("@latest") : encode(g_golden[w])) + "\n";
    }
    out += std::string("repair_auto=") + (g_auto ? "1" : "0") + "\n";  // 0.13.1: Repair Automatically
    out += std::string("hold_saves_model=") + (g_holdModel ? "1" : "0") + "\n";  // 0.13.1: Hold Saves While a Model
    return out;
}
void write() {
    const std::string t = text();
    if (t == g_written) return;
    g_written = t;
    util::writeFileSoon(path(), t);
}
// Kept as the first good point only; the model isn't in it (the lead's own).
void seed(int w) {
    if (!g_golden[w].empty()) return;
    util::Ini ini;
    if (!ini.load(util::dataDir() + L"outfits.ini")) return;
    Snap s;
    for (const std::string& x : util::split(ini.get(w ? "jason_original" : "lucia_original"), ',')) token(util::trim(x), &s.pieces);
    const Health h = measure(s.pieces);
    if (!h.head || (h.layers == 0 && h.parts < 4) || ini.get(w ? "jason_original" : "lucia_original").find("wear:") != std::string::npos) return;
    s.why = "original outfit";
    s.sig = sigOf(s.pieces, 0);
    g_golden[w] = s;
    util::log("failsafe: %s's first good point taken from their Original Outfit (outfits.ini): %zu pieces", whoName(w), s.pieces.size());
}
void load() {
    if (g_loaded) return;
    g_loaded = true;
    util::Ini ini;
    ini.load(path());
    for (int w : {1, 0}) {
        const std::string k = w ? "jason" : "lucia";
        g_latest[w] = decode(ini.get(k + "_latest"));
        const std::string gv = ini.get(k + "_golden");
        g_golden[w] = gv == "@latest" ? g_latest[w] : decode(gv);
        seed(w);
    }
    if (!ini.get("repair_auto").empty()) g_auto = ini.geti("repair_auto", 1) != 0;
    if (!ini.get("hold_saves_model").empty()) g_holdModel = ini.geti("hold_saves_model", 1) != 0;
    g_written = text();
    if (!util::fileExists(path())) g_written.clear();  // written with the first point
}

// ---- taking a point --------------------------------------------------------------------------------------------
// The lead you control (w) can be kept now: settled, themselves in their own body, no look of Wear Their Look on them.
// The cheap part: no wardrobe read, no keys built.
bool eligible(const Ped& me, std::string* why) {
    const char* no = !game::exists(me) || ENTITY::IS_ENTITY_DEAD(me)                             ? "not in control"
                     : CAM::IS_SCREEN_FADED_OUT() || STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS() ? "a fade or a switch"
                     : game::transformed() || game::restorable()                              ? "not in their own body"
                     : wearlook::active()                                                     ? "wearing a character's look"
                                                                                              : nullptr;
    if (no) *why = no;
    return !no;
}
// Read lead w (p) into *s: false when the look isn't whole (said in *why).
bool readSnap(int w, const Ped& p, Snap* s, std::string* why) {
    std::vector<metaped::Worn> raw;
    const Health h = readRaw(p, &raw) ? measure(raw) : Health{};
    s->pieces = keepable(raw);
    if (!h.read || s->pieces.empty()) { *why = "the look can't be read now"; return false; }
    if (!h.head || !bodyOk(h, w, true)) { *why = missingText(h, w, true); return false; }
    s->model = game::modelOf(p);
    s->sig = sigOf(s->pieces, s->model);
    return true;
}
// The rest, once it's kept: keys for the keyless pieces (the Wardrobe's key builder), their wardrobe, when.
void complete(Snap* s, const Ped& p, const char* why) {
    for (metaped::Worn& x : s->pieces)
        if (x.keyAt < 0 && !metaped::bodyPart(x.cat) && wardrobe::buildKey(p, x.item, &x.key)) x.keyAt = 0;
    bool ok = false;
    s->wardrobe = wardrobe::wornItems(&ok);
    if (s->wardrobe.size() > kMostWardrobe) s->wardrobe.resize(kMostWardrobe);
    s->at = (long long)time(nullptr);
    s->session = util::gameSessionId();
    s->why = why;
}
void keep(int w, const Snap& s, bool user) {
    Snap& l = g_latest[w];
    const bool same = !l.empty() && l.sig == s.sig;
    if (!same || user) l = s;
    const bool golden = g_golden[w].empty() || user;
    if (golden) g_golden[w] = l;
    g_taken[w] = true;
    const Health h = measure(s.pieces);
    util::log("failsafe: %s's restore point %s: %zu pieces (%s)%s", whoName(w), same && !user ? "unchanged" : "saved", s.pieces.size(),
              h.layers ? "head, body ok" : "head, body parts ok", golden ? (user ? ", and as the first good point" : ", kept as the first good point") : "");
    write();
}
std::string dateOf(const Snap& s) {
    if (!s.at) return i18n::tr("Original Outfit");
    const time_t t = time_t(s.at);
    char b[32] = {};
    if (const struct tm* lt = localtime(&t)) strftime(b, sizeof b, "%Y-%m-%d %H:%M", lt);
    return b;
}
std::string when(const Snap& s) {
    if (s.empty()) return i18n::tr("none yet");
    return util::fmt(i18n::tr("%s, %d pieces").c_str(), dateOf(s).c_str(), int(s.pieces.size()));
}

// ---- restoring -------------------------------------------------------------------------------------------------
void healthNow(const Ped& p, int w, Health* h) {
    std::vector<metaped::Worn> raw;
    *h = readRaw(p, &raw) ? measure(raw) : Health{};
}
bool whole(const Health& h, int w) { return h.read && h.head && bodyOk(h, w, false); }
// Worker fiber: their wardrobe's worn flags as at the point (off first, then on), so the build dresses them in it. The
// body item is never in either list (wornItems leaves it out), so it's never touched.
void wardrobeBack(int w, const Snap& s) {
    if (s.wardrobe.empty()) return;
    bool ok = false;
    const std::vector<uint32_t> now = wardrobe::wornItems(&ok);
    wardrobe::Contents c;
    std::string why;
    if (!ok || !wardrobe::load(game::me(), &c, &why, w)) return util::log("failsafe: %s's wardrobe can't be read now: left as it is", whoName(w));
    auto in = [](const std::vector<uint32_t>& v, uint32_t i) { return std::find(v.begin(), v.end(), i) != v.end(); };
    int off = 0, on = 0;
    for (const wardrobe::Owned& o : c.items)
        if (o.worn && in(now, o.item) && !in(s.wardrobe, o.item)) off += wardrobe::equip(c.inv, o.guid, false) ? 1 : 0;
    for (uint32_t i : s.wardrobe) {
        if (in(now, i)) continue;
        for (const wardrobe::Owned& o : c.items)
            if (o.item == i && !o.worn) { on += wardrobe::equip(c.inv, o.guid, true) ? 1 : 0; break; }
    }
    if (off || on) util::log("failsafe: %s's wardrobe as at the restore point: %d off, %d on", whoName(w), off, on);
}
// Worker fiber: the head and body back on lead w (p) when they're missing: the point's head and body pieces by their
// keys first, then the lead's own look 0 (the whole-look dressing of their own model: a full head and body, the price
// being look 0's hair and clothes, which the 1:1 pass puts right after). Bounded: no build, a few seconds at most.
bool repairBody(int w, const Ped& p, const Snap* s) {
    Health h;
    healthNow(p, w, &h);
    if (!h.read) return false;
    if (whole(h, w)) return true;
    util::log("failsafe: %s has %s: repairing", whoName(w), missingText(h, w, false).c_str());
    if (s && !s->empty()) {
        std::vector<metaped::Worn> raw;
        readRaw(p, &raw);
        int put = 0;
        for (const metaped::Worn& x : s->pieces) {
            if (!metaped::bodyPart(x.cat) || std::any_of(raw.begin(), raw.end(), [&x](const metaped::Worn& y) { return y.item == x.item; })) continue;
            metaped::PieceKey k = x.key;
            if (x.keyAt < 0 && !metaped::pieceKey(p, x.item, &k)) continue;
            for (int i = 0; i < 40 && metaped::pieceLoaded(k) == 0; ++i) {
                if (i % 10 == 0) metaped::requestPiece(k, nullptr);
                WAIT(50);
            }
            put += metaped::wearPiece(p, k) ? 1 : 0;
        }
        WAIT(300);
        healthNow(p, w, &h);
        util::log("failsafe: %s: %d head and body pieces put back by key: %s", whoName(w), put, missingText(h, w, false).c_str());
        if (whole(h, w)) return true;
    }
    const uint64_t own = s && s->model ? s->model : game::modelOf(p);
    std::string why;
    const looks::Result r = looks::wearFrom(p, own, 0, &why);
    WAIT(500);
    healthNow(p, w, &h);
    util::log("failsafe: %s in their own model's look 0: %s%s%s; %s", whoName(w), looks::text(r), why.empty() ? "" : ", ", why.c_str(),
              missingText(h, w, false).c_str());
    return whole(h, w);
}
const Snap* pick(int w, bool golden) {
    const Snap& a = golden ? g_golden[w] : g_latest[w];
    const Snap& b = golden ? g_latest[w] : g_golden[w];
    return !a.empty() ? &a : !b.empty() ? &b : nullptr;
}
// Worker fiber: lead w back to their restore point (see the file's notes). quiet: no "already" notices (Restore Both).
bool restoreHere(int w, bool golden, bool automatic = false) {
    load();
    struct Busy { bool was = g_restoring; Busy() { g_restoring = true; } ~Busy() { g_restoring = was; } } busy;  // no capture meanwhile
    const Snap* sp = pick(w, golden);
    const Snap s = sp ? *sp : Snap{};
    for (int i = 0; i < 100 && (CAM::IS_SCREEN_FADED_OUT() || STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS()); ++i) WAIT(100);
    if (game::exists(game::me()) && ENTITY::IS_ENTITY_DEAD(game::me())) {
        util::notify("%s", i18n::tr("Restore Character: not while you're down. Try again once you're back on your feet").c_str());
        return false;
    }
    util::log("failsafe: restoring %s from %s (%s)", whoName(w), s.empty() ? "no restore point (their own look only)" : golden ? "the first good point" : "the latest point",
              s.empty() ? "-" : when(s).c_str());
    wardrobe::stayUndressedOff("you restored your character");
    wearlook::standDown();
    struct NotKept { NotKept() { wardrobe::recordHeld(false); } ~NotKept() { wardrobe::recordHeld(true); } } notKept;
    std::string why;
    // 1. you, in the lead, in their own body (the existing ways back: the hidden ped, the record, a rebuild; the swap)
    if (game::transformed() || game::restorable()) game::restoreOriginal(&why);
    if (game::lead() != w) game::switchLead(w == 1, &why);
    if (game::lead() != w) {
        util::notify(i18n::tr("Restore Character: couldn't get back to %s: %s").c_str(), i18n::tr(whoName(w)).c_str(),
                     why.empty() ? i18n::tr("try again on foot, outside a mission").c_str() : why.c_str());
        return false;
    }
    // 2. their wardrobe as at the point, the held outfit cleared, one fresh build from their story record
    if (!s.empty()) wardrobeBack(w, s);
    wardrobe::clearHeldOutfit();
    const bool built = game::rebuildStoryCharacter(w ? kJason : kLucia);
    util::log("failsafe: %s built afresh from their story record: %s", whoName(w), built ? "ok" : "FAILED");
    WAIT(300);
    Ped me = game::me();
    // 3. the head and body, if the record didn't bring them (a save that baked the damage in)
    repairBody(w, me, s.empty() ? nullptr : &s);
    // 4. every saved piece, 1:1 (body parts are never taken off; hair only once the saved hair is on)
    std::vector<metaped::Worn> left;
    me = game::me();
    if (!s.empty()) wardrobe::wearExactly(me, s.pieces, i18n::tr(whoName(w)), &left);
    // 5. checked: a second chance for the head and body if the 1:1 pass lost them, then kept as them
    Health h;
    healthNow(me, w, &h);
    if (!whole(h, w)) {
        repairBody(w, me, s.empty() ? nullptr : &s);
        healthNow(me, w, &h);
    }
    const bool ok = whole(h, w);
    if (game::exists(me) && !player::state().invisible) ENTITY::SET_ENTITY_VISIBLE(me, TRUE);
    std::vector<metaped::Worn> raw;
    readRaw(me, &raw);
    if (ok) wearlook::adopt(w, keepable(raw));
    util::log("failsafe: %s restored: %s; %zu piece%s differ from the point", whoName(w), missingText(h, w, false).c_str(), left.size(), left.size() == 1 ? "" : "s");
    bool kept = false;
    if (ok) {
        std::string keptWhy;
        kept = wardrobe::keepInSave(me, w ? kJason : kLucia, &keptWhy);
        if (!kept) util::log("failsafe: %s's look not written as their held outfits: %s", whoName(w), keptWhy.c_str());
    }
    if (ok && automatic) {
        if (s.empty())
            util::notify(i18n::tr("%s had no head or body (a save made in another look): KastCity put their own back.%s").c_str(), i18n::tr(whoName(w)).c_str(),
                         (" " + i18n::tr(kept ? "Your next save keeps it." : "Save the game so it stays.")).c_str());
        else
            util::notify(i18n::tr("%s had no head or body (a save made in another look): KastCity put them back as at %s.%s").c_str(), i18n::tr(whoName(w)).c_str(),
                         dateOf(s).c_str(), (" " + i18n::tr(kept ? "Your next save keeps it." : "Save the game so it stays.")).c_str());
        return true;
    }
    if (!ok) {
        util::notify(i18n::tr("Restore Character: %s still has %s. The save's record of them is damaged: load an earlier save (ViceHook.log, \"failsafe\")").c_str(),
                     i18n::tr(whoName(w)).c_str(), i18n::tr(missingText(h, w, false)).c_str());
        return false;
    }
    if (s.empty())
        util::notify(i18n::tr("%s's head and body are back (their own look). Save the game now so it stays in your save").c_str(), i18n::tr(whoName(w)).c_str());
    else if (!left.empty())
        util::notify(i18n::tr("%s is restored from the restore point of %s, except %d piece%s the game wouldn't put back. Save the game now so it stays in your save").c_str(),
                     i18n::tr(whoName(w)).c_str(), dateOf(s).c_str(), int(left.size()), i18n::plural((long long)left.size()));
    else
        util::notify(i18n::tr("%s is restored from the restore point of %s. Save the game now so it stays in your save").c_str(), i18n::tr(whoName(w)).c_str(),
                     dateOf(s).c_str());
    return true;
}
void post(const char* label, std::function<void()> fn) {
    if (g_restoring) return util::toast("%s", i18n::tr("Restoring your character...").c_str());
    g_restoring = true;
    util::toast("%s", i18n::tr("Restoring your character...").c_str());
    if (!jobs::post(label, [fn] {
            struct Done { ~Done() { g_restoring = false; } } done;
            fn();
            ui::refresh();
        }))
        g_restoring = false;
}
std::string nowText() {
    static double at = -1;
    static std::string last;
    const double t = util::now();
    if (t - at < 1.0 && at >= 0) return last;  // the page draws every frame: read at most once a second
    at = t;
    const int w = game::lead();
    if (w < 0) return last = i18n::tr("not Jason or Lucia");
    Health h;
    healthNow(game::me(), w, &h);
    if (!h.read) return last = util::fmt("%s: -", i18n::tr(whoName(w)).c_str());
    return last = util::fmt("%s: %s", i18n::tr(whoName(w)).c_str(), i18n::tr(missingText(h, w, false)).c_str());
}

// UI fiber, every frame: the lead you play read every kAutoEvery (the component list; every piece only when it changed);
// without a head or body for kAutoAfter, the repair runs here (see the file's notes). The finding counts whether the
// switch is on or off: the saves wait for a broken lead either way.
void autoTick(double now) {
    if (now < g_autoNext) return;
    g_autoNext = now + kAutoEvery;
    const Ped me = game::me();
    if (me != g_autoPed) {  // a load, a switch, a rebuild: a new ped, and a moment for the game to dress them
        g_autoPed = me;
        g_autoPedSince = now;
        g_autoLook.clear();
        g_uncheckedSince = now;
        g_brokenSince[0] = g_brokenSince[1] = -1;
    }
    const int w = game::lead();
    if (w < 0) { g_uncheckedSince = -1; return; }
    if (g_restoring || jobs::busy()) {  // KastCity is dressing them: read once more when it's done
        if (!g_autoLook.empty()) g_uncheckedSince = now;
        g_autoLook.clear();
        return;
    }
    if (now - g_autoPedSince < kAfterControl) return;  // too soon
    if (!game::exists(me) || ENTITY::IS_ENTITY_DEAD(me) || CAM::IS_SCREEN_FADED_OUT() || STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS() ||
        game::transformed() || game::restorable()) {
        g_brokenSince[w] = -1;
        return;
    }
    std::vector<metaped::Component> look;
    if (!metaped::look(me, &look, nullptr)) return;
    if (g_autoLook.empty() || metaped::differs(g_autoLook, look)) {
        Health h;
        healthNow(me, w, &h);
        if (!h.read) return;
        g_autoLook = look;
        g_uncheckedSince = -1;
        if (whole(h, w)) {
            if (g_brokenSince[w] >= 0) util::log("failsafe: %s is whole again", whoName(w));
            g_brokenSince[w] = -1;
            return;
        }
        if (g_brokenSince[w] < 0) {
            g_brokenSince[w] = now;
            g_brokenWhat[w] = missingText(h, w, false);
            util::log("failsafe: %s has %s%s", whoName(w), g_brokenWhat[w].c_str(),
                      g_auto ? util::fmt(": repaired in %.0f s unless it comes back", kAutoAfter).c_str() : " (Repair Automatically is off)");
        }
    }
    if (g_brokenSince[w] < 0 || !g_auto || now - g_brokenSince[w] < kAutoAfter) return;
    if (weatherfix::missionNow() == 1) return;  // a mission's or activity's outfit isn't ours to undo: in free roam
    if (now - g_autoWin[w] > kAutoWindow) g_autoWin[w] = now, g_autoDone[w] = 0;
    if (g_autoDone[w] >= kAutoMost) {
        if (!g_autoSaid[w]) {
            g_autoSaid[w] = true;
            util::log("failsafe: %s lost their head or body again after %d repairs in %.0f minutes: not repaired again for now", whoName(w), kAutoMost,
                      kAutoWindow / 60.0);
            util::notify(i18n::tr("%s keeps losing their head or body: KastCity stopped repairing them for now. Player > Model Changer > Restore Character (ViceHook.log, \"failsafe\")").c_str(),
                         i18n::tr(whoName(w)).c_str());
        }
        return;
    }
    ++g_autoDone[w];
    const int looks = wearlook::onMask();
    util::log("failsafe: %s has had %s for %.0f s: repairing them now (Repair Automatically)%s", whoName(w), g_brokenWhat[w].c_str(), now - g_brokenSince[w],
              looks ? ", the look of Wear Their Look back on after" : "");
    g_brokenSince[w] = -1;
    g_autoLook.clear();
    post("Repairing your character", [w, looks] {
        restoreHere(w, false, true);
        if (looks) wearlook::resume(looks);
    });
}

bool saveApi(double now) {
    if (g_holdFn) return true;
    if (now - g_saveLookAt < 5.0) return false;
    g_saveLookAt = now;
    HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
    if (!vh) return false;
    g_holdFn = reinterpret_cast<HoldFn>(reinterpret_cast<void*>(GetProcAddress(vh, "holdGameSaves")));
    g_runningFn = reinterpret_cast<RunningFn>(reinterpret_cast<void*>(GetProcAddress(vh, "autosaveRunning")));
    if (!g_holdFn && !g_saveNoApiSaid) {
        g_saveNoApiSaid = true;
        util::log("failsafe: this ViceHook can't hold the game's saves (0.9.1 and newer can): saves aren't held");
    }
    return g_holdFn != nullptr;
}
int saveReason() {
    if (game::transformed()) return g_holdModel ? kModel : kNoReason;  // a model: the lead's look isn't what's saved
    const int w = game::lead();
    if (g_restoring || (w >= 0 && g_brokenSince[w] >= 0)) return kBroken;  // and while a restore runs: never a save of half a repair
    // Not read since a new ped or a job of KastCity's (a look changed): a save waits for that read (bounded: a look
    // KastCity can't read never keeps the saves waiting)
    if (w >= 0 && g_uncheckedSince >= 0 && util::now() - g_uncheckedSince < kUncheckedHold) return kUnchecked;
    if (wearlook::onMask()) return kLookOn;
    return kNoReason;
}
const char* reasonText(int r) {
    return r == kModel ? "you're not Jason or Lucia" : r == kBroken ? "the lead you play has no head or body"
         : r == kUnchecked ? "the lead you play is checked after a change" : "a look of Wear Their Look is on";
}
void saveGuardTick(double now) {
    if (g_cantHold) return;
    if (g_saveStep == 1) {  // a save let go with the held outfits taken out: once it's written, they go back
        const int running = g_runningFn ? g_runningFn() : -1;
        if ((now - g_saveLetGoAt < 3.0 || running == 1) && now - g_saveLetGoAt < 20.0) return;
        for (int i = 0; i < 2; ++i) {
            if (!g_heldWas[i]) continue;
            const uint32_t ch = i ? kJason : kLucia;
            const bool back = wardrobe::heldOutfitOf(ch) == 0;  // the game didn't hold another one meanwhile
            if (back) wardrobe::setHeldOutfitOf(ch, g_heldWas[i]);
            util::log("failsafe: the save is written: %s's held outfit %08X %s", whoName(i), g_heldWas[i], back ? "back" : "left (the game holds another one now)");
            g_heldWas[i] = 0;
        }
        g_saveStep = 0;
        return;
    }
    const int why = saveReason();
    if (why == kNoReason) {
        if (g_holding) {
            g_holdFn(0);
            if (g_holdSaid || g_waitSince >= 0) util::log("failsafe: the game's saves go ahead again%s", g_waitSince >= 0 ? " (the waiting one now)" : "");
        }
        g_holding = g_saidWait = g_holdSaid = false;
        g_waitSince = -1;
        return;
    }
    if (!saveApi(now)) return;
    const uint32_t waiting = g_holdFn(kHoldMs);
    if (waiting == 0xFFFFFFFFu) {
        g_cantHold = true;
        g_holding = false;
        util::log("failsafe: ViceHook couldn't hook the game's saves: they aren't held");
        return;
    }
    if (!g_holdSaid && why != kUnchecked) {
        g_holdSaid = true;
        util::log("failsafe: the game's saves wait while %s", reasonText(why));
    }
    g_holding = true;
    if (!waiting) { g_waitSince = -1; return; }
    if (g_waitSince < 0) {
        g_waitSince = now;
        util::log("failsafe: a save of the game's waits (%s, 0x%X)", reasonText(why), waiting);
    }
    if (why == kLookOn && !jobs::busy() && !g_restoring && weatherfix::missionNow() != 1) {
        // The look stays on you; the outfits the game made for it come out of what the save holds while it's written.
        for (int i = 0; i < 2; ++i) {
            if (!(wearlook::onMask() & (1 << i))) continue;
            const uint32_t ch = i ? kJason : kLucia;
            const uint32_t held = wardrobe::heldOutfitOf(ch);
            if (!held) continue;
            g_heldWas[i] = held;
            wardrobe::setHeldOutfitOf(ch, 0);
            util::log("failsafe: %s's held outfit %08X (made for their look) out of the save while it's written", whoName(i), held);
        }
        g_holdFn(0);
        g_holding = g_holdSaid = false;
        g_saveStep = 1;
        g_saveLetGoAt = now;
        g_waitSince = -1;
        util::log("failsafe: the save goes ahead, with Jason and Lucia as themselves in it");
        return;
    }
    if (!g_saidWait && now - g_waitSince > 60.0) {
        g_saidWait = true;
        util::notify("%s", i18n::tr(why == kModel ? "The game's autosave waits until you're Jason or Lucia again (a save made as someone else loads "
                                                    "wrong). To save anyway: Restore Character (Failsafe) > Hold Saves While a Model"
                                                  : "The game's autosave waits until your character has a head and body again (Model Changer > Restore Character)")
                               .c_str());
    }
}
}  // namespace

// ---- the public side -------------------------------------------------------------------------------------------
int health(const Ped& p, int w) {
    if (w < 0 || w > 1) return -1;
    load();
    std::vector<metaped::Worn> raw;
    if (!readRaw(p, &raw)) return -1;
    const Health h = measure(raw);
    return h.head && bodyOk(h, w, false) ? 1 : 0;
}
bool broken() {
    const int w = game::lead();
    return w >= 0 && health(game::me(), w) == 0;
}

void tick(double now) {
    load();
    autoTick(now);       // 0.13.1: Repair Automatically
    saveGuardTick(now);  // 0.13.1: the game's saves wait while the lead you play isn't themselves
    if ((g_taken[0] || g_changed[0]) && (g_taken[1] || g_changed[1])) return;  // both kept: nothing more this session
    if (now < g_next) return;
    load();
    const Ped me = game::me();
    if (me != g_lastMe) { g_lastMe = me; g_since = now; g_lastSig[0] = g_lastSig[1] = 0; }
    const int w = game::lead();
    g_next = now + (w >= 0 && g_badTries[w] > 20 ? kEverySlow : kEvery);
    if (w < 0 || g_taken[w] || g_changed[w] || g_restoring || jobs::busy() || now - g_since < kAfterControl) return;
    std::string why;
    Snap s;
    if (!eligible(me, &why)) return;
    if (!readSnap(w, me, &s, &why)) {
        g_lastSig[w] = 0;
        if (++g_badTries[w] >= 3 && !g_saidBad[w] && why != "the look can't be read now") {  // once a session, and not for a moment's glitch
            g_saidBad[w] = true;
            util::log("failsafe: %s's look has %s: no restore point taken from it (Restore Character uses the one kept before)", whoName(w), why.c_str());
        }
        return;
    }
    g_badTries[w] = 0;
    if (s.sig != g_lastSig[w]) { g_lastSig[w] = s.sig; return; }  // settled: the same pieces two looks in a row
    if (wearlook::lookLeft(me) > 0) return;                        // a piece of the last look still on them
    complete(&s, me, "session start");
    keep(w, s, false);
}

void beforeChange(const char* what) {
    if (g_restoring) return;
    load();
    const int w = game::lead();
    if (w < 0 || (g_changed[w] && g_taken[w])) return;  // only before the first change (or until a point is taken this session)
    g_changed[w] = true;
    const Ped me = game::me();
    std::string why;
    Snap s;
    if (!eligible(me, &why) || !readSnap(w, me, &s, &why)) return;
    if (g_taken[w] && s.sig == g_latest[w].sig) return;  // as at the session's start: kept already
    if (wearlook::lookLeft(me) > 0) return;
    complete(&s, me, what);
    keep(w, s, false);
}

bool* repairAuto() { load(); return &g_auto; }
bool savesHeld() { return g_holding || g_saveStep == 1; }
void testHoldModel(bool on) { load(); g_holdModel = on; }
void testAuto(bool on) { load(); g_auto = on; g_autoNext = 0; g_autoDone[0] = g_autoDone[1] = 0; g_autoSaid[0] = g_autoSaid[1] = false; }

void repair(int w, const Ped& p) {
    load();
    if (repairBody(w, p, pick(w, false))) wardrobe::keepInSave(p, w == 1 ? kJason : kLucia);  // 0.13.1: and so in the next save
}

bool restoreNow(int w, bool golden) {
    load();
    if (w < 0) w = game::lead();
    if (w < 0) w = game::originalCharacter() == kLucia ? 0 : 1;
    return restoreHere(w, golden);
}
void restore(int w, bool golden) {
    load();
    post("Restoring your character", [w, golden] { restoreHere(w, golden); });
}
// #101 (tomycrosound): every character back as they were. Each lead with a point, the other one first, then the one you
// were on, so you end where you started.
bool havePoint(int w) {
    load();
    return w >= 0 && w <= 1 && pick(w, false) != nullptr;
}
int restoreBothNow(bool golden) {
    load();
    const int home = game::homeLead();
    const int start = home >= 0 ? home : (game::originalCharacter() == kLucia ? 0 : 1);
    int done = 0;
    for (int w : {1 - start, start})
        if (pick(w, golden)) done += restoreHere(w, golden) ? 1 : 0;
    return done;
}
void restoreBoth() {
    load();
    post("Restoring your character", [] {
        if (!restoreBothNow(false))
            util::notify("%s", i18n::tr("Restore Character: no restore point kept yet. Play Jason or Lucia for a few seconds first").c_str());
    });
}
void saveCurrent() {
    load();
    const int w = game::lead();
    if (w < 0) return util::notify("%s", i18n::tr("Save Current As Restore Point works as Jason or Lucia in their own body").c_str());
    const Ped me = game::me();
    std::string why;
    Snap s;
    if (!eligible(me, &why) || !readSnap(w, me, &s, &why) || wearlook::lookLeft(me) > 0) {
        if (why.empty()) why = "wearing a character's look";
        return util::notify(i18n::tr("Not saved: %s's look has %s. Restore them first").c_str(), i18n::tr(whoName(w)).c_str(), i18n::tr(why).c_str());
    }
    complete(&s, me, "saved by you");
    keep(w, s, true);
    util::notify(i18n::tr("%s's restore point saved: %d pieces").c_str(), i18n::tr(whoName(w)).c_str(), int(s.pieces.size()));
    ui::refresh();
}

int buildMenu() {
    static int id = -1;
    if (id >= 0) return id;
    id = ui::create("Restore Character (Failsafe)", "restore_failsafe");
    ui::get(id).remember = false;
    ui::get(id).rebuild = [](ui::Menu& m) {
        load();
        m.info("Now", "Whether the character you play has a head and a body right now.", [] { return nowText(); });
        m.action("Restore Jason", "Puts Jason back to his latest restore point: his body, wardrobe and outfit "
                 "exactly. Works even when he's invisible. Switches you to Jason first.",
                 [] { restore(1, false); })
            .val([] { return when(g_latest[1]); });
        m.action("Restore Jason (First Good Point)", "The same, from the first good look ever kept for Jason. Later "
                 "sessions never replace it, so it survives a damaged save.", [] { restore(1, true); })
            .val([] { return when(g_golden[1]); });
        m.action("Restore Lucia", "Puts Lucia back to her latest restore point: her body, wardrobe and outfit "
                 "exactly. Works even when she's invisible. Switches you to Lucia first.",
                 [] { restore(0, false); })
            .val([] { return when(g_latest[0]); });
        m.action("Restore Lucia (First Good Point)", "The same, from the first good look ever kept for Lucia. Later "
                 "sessions never replace it, so it survives a damaged save.", [] { restore(0, true); })
            .val([] { return when(g_golden[0]); });
        m.action("Restore Both Characters", "Restores Jason and Lucia one after the other, ending on the one you "
                 "play now.", [] { restoreBoth(); });
        m.action("Save Current As Restore Point", "Keep what your character wears now as their restore point. Only a "
                 "whole look (head and body) can be kept.",
                 [] { saveCurrent(); });
        m.toggle("Repair Automatically", &g_auto, "When the character you play has no head or no body for a few seconds "
                 "(a save made in another look), KastCity restores them by itself, and your look from Wear Their Look goes "
                 "back on. On by default.",
                 [] { write(); })
            .markNew("0.13.1");
        m.toggle("Hold Saves While a Model", &g_holdModel, "The game's autosaves wait while you're a model, an animal or an "
                 "NPC, and go through once you're Jason or Lucia again: a save made as someone else loads you in it. Off: "
                 "the game saves as usual (Repair Automatically still puts a broken character right after a load). On by default.",
                 [] { write(); })
            .markNew("0.13.1");
        m.info("Good to Know", "KastCity saves a restore point for Jason and Lucia on its own, before your first "
               "change each session. A restored look is kept for your next save, and the game's autosave waits while "
               "you're not Jason or Lucia (Hold Saves While a Model).", [] { return std::string(); });
    };
    return id;
}

void testReset() {
    for (int w = 0; w < 2; ++w) {
        g_latest[w] = g_golden[w] = Snap{};
        g_taken[w] = g_changed[w] = g_saidBad[w] = false;
        g_badTries[w] = 0;
        g_lastSig[w] = 0;
        g_brokenSince[w] = -1;
        g_autoDone[w] = 0;
        g_autoSaid[w] = false;
        g_autoWin[w] = -1e9;
        g_heldWas[w] = 0;
    }
    g_autoNext = g_autoPedSince = 0;
    g_autoPed = Ped{};
    g_autoLook.clear();
    g_uncheckedSince = 0;
    g_holdFn = nullptr;
    g_runningFn = nullptr;
    g_saveLookAt = -1e9;
    g_cantHold = g_holding = g_saidWait = g_holdSaid = false;
    g_saveStep = 0;
    g_waitSince = -1;
    g_loaded = false;
    g_written.clear();
    g_next = g_since = 0;
    g_lastMe = Ped{};
    g_restoring = false;
}
}  // namespace failsafe

// === KastCity Unit: remember ===
namespace remember {
namespace {
constexpr const char* kPrefix = "remember.";
constexpr const char* kEnabledKey = "remember_options";
constexpr const char* kStartupKey = "remember_startup_mode";
constexpr double kSettle = 5.0;   // seconds in control before restoring: many options need the player ped
// A change in the menu calls changed() and is written within half a second; the poll only finds what changed some other
// key for each (about a millisecond, on the game's frame): every 3 s now.
constexpr double kPollEvery = 3.0;

bool g_enabled = true;  // on by default (0.11.0); remember_options=0 in settings.ini turns it off
int g_startupMode = 0;  // 0: Ask on Startup (default), 1: Auto-Load, 2: Always Start Fresh
bool g_pendingPrompt = false, g_promptNotified = false;
bool g_loaded = false, g_restored = false, g_snapped = false, g_soon = false;
double g_inControlSince = -1, g_nextPoll = 0, g_lastFlush = -1e9;
std::map<std::string, std::string> g_values;    // key (without the prefix) -> value: what's remembered
std::map<std::string, std::string> g_written;   // what settings.ini holds now (a write only when it differs)
std::map<std::string, std::string> g_defaults;  // key -> the row's default
std::vector<std::string> g_pageKeys;            // per page id
int g_noted = 0;                                // pages whose static rows' defaults are recorded (ids below it)

std::wstring path() { return util::dataDir() + L"settings.ini"; }

std::string clean(std::string s) {
    for (char& c : s)
        if (c == '=' || c == '\n' || c == '\r' || c == '|') c = ' ';
    return util::trim(s);
}

// Page names, by id; pages only ever get added, so earlier names never change.
const std::string& pageKey(int id) {
    if (int(g_pageKeys.size()) != ui::menuCount()) {
        g_pageKeys.clear();
        std::map<std::string, int> seen;
        for (int i = 0; i < ui::menuCount(); ++i) {
            const ui::Menu& m = ui::get(i);
            const std::string base = clean(m.image.empty() ? m.title : m.image);
            const int n = ++seen[base];
            g_pageKeys.push_back(n == 1 ? base : base + "#" + std::to_string(n));
        }
    }
    return g_pageKeys[size_t(id)];
}

// The name a page's rows are kept under: its own, or the page it was split out of.
std::string pageName(int id) {
    const ui::Menu& m = ui::get(id);
    return m.rememberAs.empty() ? pageKey(id) : clean(m.rememberAs);
}

bool saveable(const ui::Menu& m, const ui::Item& it) {
    return m.remember && it.remember && it.adjustable() && it.badge != ui::Badge::NA && !it.key.empty() &&
           (it.type == ui::Type::Toggle ? it.b != nullptr : it.type == ui::Type::Float ? it.f != nullptr : it.i != nullptr);
}

// Every saveable row of a page with its key (a repeated name gets #2, #3...).
template <class F> void forRows(int id, F&& fn) {
    ui::Menu& m = ui::get(id);
    if (!m.remember) return;
    const std::string page = pageName(id) + ".";
    std::map<std::string, int> seen;
    for (size_t k = 0; k < m.items.size(); ++k) {
        ui::Item& it = m.items[k];
        if (!saveable(m, it)) continue;
        const std::string prefix = it.rememberAs ? clean(it.rememberAs) + "." : page;
        const std::string base = prefix + clean(it.key);
        const int n = ++seen[base];
        fn(it, n == 1 ? base : base + "#" + std::to_string(n));
    }
}

std::string valueOf(const ui::Item& it) {
    switch (it.type) {
    case ui::Type::Toggle: return *it.b ? "1" : "0";
    case ui::Type::Int: return std::to_string(*it.i);
    case ui::Type::Float: return util::fmt("%.4f", *it.f);
    case ui::Type::List: {
        const int n = *it.i;
        return n >= 0 && n < int(it.opts.size()) ? std::to_string(n) + "|" + clean(it.opts[size_t(n)]) : std::to_string(n);
    }
    default: return std::string();
    }
}

// The value to set: false when it can't be used (bad number, an option that's gone) or the row already has it.
bool parse(const ui::Item& it, const std::string& v, int* outI, float* outF, bool* outB) {
    switch (it.type) {
    case ui::Type::Toggle:
        if (v != "0" && v != "1") return false;
        *outB = v == "1";
        return *outB != *it.b;
    case ui::Type::Int: {
        char* end = nullptr;
        const long n = strtol(v.c_str(), &end, 10);
        if (end == v.c_str()) return false;
        *outI = int(std::max<long>(it.imin, std::min<long>(it.imax, n)));
        return *outI != *it.i;
    }
    case ui::Type::Float: {
        char* end = nullptr;
        const float f = strtof(v.c_str(), &end);
        if (end == v.c_str() || !std::isfinite(f)) return false;
        *outF = std::max(it.fmin, std::min(it.fmax, f));
        return std::fabs(*outF - *it.f) > 1e-5f;
    }
    case ui::Type::List: {
        const size_t bar = v.find('|');
        int n = -1;
        if (bar != std::string::npos) {  // the option by its text first: lists that grow or are reordered
            const std::string text = v.substr(bar + 1);
            for (size_t k = 0; k < it.opts.size(); ++k)
                if (clean(it.opts[k]) == text) { n = int(k); break; }
        }
        if (n < 0) {
            char* end = nullptr;
            const long idx = strtol(v.c_str(), &end, 10);
            if (end == v.c_str() || idx < 0 || idx >= long(it.opts.size())) return false;
            n = int(idx);
        }
        *outI = n;
        return n != *it.i;
    }
    default: return false;
    }
}

void noteDefaults(int id) {
    forRows(id, [](ui::Item& it, const std::string& k) { g_defaults.emplace(k, valueOf(it)); });
}

// A static page made after the start (Vehicle Mods, a ped's Clothing page...): its rows' values when first seen.
void noteNewPages() {
    for (; g_noted < ui::menuCount(); ++g_noted) noteDefaults(g_noted);
}

bool expHidden(const ui::Item& it) { return it.badge == ui::Badge::Exp && !ui::settings.experimental; }

// The rows of the pages built so far, merged into g_values: a row at its default leaves it, any other is stored. Rows of
// pages not built this session, and EXP rows while Experimental Options is off, keep what they had.
void merge() {
    noteNewPages();
    for (int id = 0; id < ui::menuCount(); ++id)
        forRows(id, [](ui::Item& it, const std::string& k) {
            if (expHidden(it)) return;
            const std::string v = valueOf(it);
            auto d = g_defaults.find(k);
            if (d != g_defaults.end() && d->second == v) g_values.erase(k);
            else g_values[k] = v;
        });
}

void write() {
    util::Ini ini;
    ini.load(path());
    std::vector<std::pair<std::string, std::string>> kept;
    for (auto& kv : ini.kv)
        if (kv.first.rfind(kPrefix, 0) != 0) kept.push_back(kv);
    ini.kv = std::move(kept);
    ini.seti(kEnabledKey, g_enabled ? 1 : 0);
    ini.seti(kStartupKey, g_startupMode);
    for (const auto& kv : g_values) ini.set(kPrefix + kv.first, kv.second);
    ini.saveSoon(path(), "# KastCity settings (written by the menu; safe to edit while the game is closed)\n");
    settingsm::save();  // puts its own header back; it keeps keys it doesn't own, remember.* among them
    g_written = g_values;
}

void flush(bool force) {
    merge();
    if (force || g_values != g_written) write();
}

ui::Item* findRow(int id, const std::string& key) {
    ui::Item* found = nullptr;
    forRows(id, [&](ui::Item& it, const std::string& k) { if (!found && k == key) found = &it; });
    return found;
}

void restore() {
    noteNewPages();
    int restored = 0;
    for (int id = 0; id < ui::menuCount(); ++id) {
        if (!ui::get(id).remember) continue;
        if (ui::get(id).rebuild) {  // a dynamic page: build its rows now, if anything is kept under its name
            const std::string page = pageName(id) + ".";
            auto first = g_values.lower_bound(page);
            if (first == g_values.end() || first->first.rfind(page, 0) != 0) continue;  // nothing remembered for it
            ui::rebuildMenu(id);
        }
        // The page's rows that have a value kept (a row may be kept under another page's name: it moved).
        std::vector<std::string> keys;
        forRows(id, [&](ui::Item&, const std::string& k) { if (g_values.count(k)) keys.push_back(k); });
        for (const std::string& k : keys) {
            // Found again for each row: a row's change code may rebuild the page, which replaces its items.
            ui::Item* it = findRow(id, k);
            if (!it || expHidden(*it)) continue;
            auto d = g_defaults.find(k);
            if (d != g_defaults.end() && d->second != valueOf(*it)) continue;  // changed this session already: theirs wins
            int vi = 0; float vf = 0; bool vb = false;
            if (!parse(*it, g_values[k], &vi, &vf, &vb)) continue;
            if (it->type == ui::Type::Toggle) *it->b = vb;
            else if (it->type == ui::Type::Float) *it->f = vf;
            else *it->i = vi;
            ++restored;
            util::log("remember: %s = %s", k.c_str(), g_values[k].c_str());  // what came back, for a report
            if (it->quiet || !it->fn) continue;
            auto action = it->fn;  // a copy, as in ui::adjust
            action();
        }
    }
    util::log("remember: %d option(s) restored", restored);
    // Says where to switch it off or forget it, for whoever didn't expect their options back.
    if (restored)
        util::notify(restored == 1 ? "Restored %d option from last time (Settings > Remember Options)"
                                   : "Restored %d options from last time (Settings > Remember Options)", restored);
}
}  // namespace

bool& enabled() { return g_enabled; }
int& startupMode() { return g_startupMode; }
int count() { return int(g_values.size()); }
bool hasPendingBackup() { return g_pendingPrompt && !g_values.empty(); }
int pendingCount() { return int(g_values.size()); }

void setStartupMode(int m) {
    g_startupMode = std::max(0, std::min(2, m));
    util::Ini ini;
    ini.load(path());
    ini.seti(kStartupKey, g_startupMode);
    ini.saveSoon(path(), "# KastCity settings (written by the menu; safe to edit while the game is closed)\n");
}

void loadBackup() {
    if (!g_pendingPrompt) return;
    g_pendingPrompt = false;
    g_restored = true;
    restore();
    g_nextPoll = 0;
}

void startFresh() {
    g_pendingPrompt = false;
    g_restored = true;
    forget();
    util::notify("Sıfırdan başlandı (eski yedek temizlendi).");
}

void load() {
    util::Ini ini;
    ini.load(path());
    g_enabled = ini.geti(kEnabledKey, 1) != 0;
    g_startupMode = std::max(0, std::min(2, ini.geti(kStartupKey, 0)));
    g_values.clear();
    for (const auto& kv : ini.kv)
        if (kv.first.rfind(kPrefix, 0) == 0 && kv.first.size() > strlen(kPrefix)) g_values[kv.first.substr(strlen(kPrefix))] = kv.second;
    g_written = g_values;
    g_pendingPrompt = g_enabled && !g_values.empty() && g_startupMode == 0;
    g_loaded = true;
    util::log("remember: %s (mode %d), %d option(s) in settings.ini", g_enabled ? "on" : "off", g_startupMode, int(g_values.size()));
}

void snapshotDefaults() {
    if (g_snapped) return;
    g_snapped = true;
    noteNewPages();
}

void changed() { g_soon = true; }

void eachKey(const std::function<void(const std::string&)>& fn) {
    for (int id = 0; id < ui::menuCount(); ++id) forRows(id, [&](ui::Item&, const std::string& k) { fn(k); });
}

void pageBuilt(int id) {
    if (g_snapped && id >= 0 && id < ui::menuCount()) noteDefaults(id);
}

void setEnabled(bool on) {
    g_enabled = on;
    if (on) {
        // Switched on in this session: what differs from the defaults now is remembered at once (anything kept
        // from an earlier time it was on is dropped, so it can't come back unasked).
        g_values.clear();
        g_restored = true;
    }
    flush(true);
}

void forget() {
    g_values.clear();
    // What's on now stays on until the game closes, but isn't remembered: only what changes from here is.
    for (int id = 0; id < ui::menuCount(); ++id)
        forRows(id, [](ui::Item& it, const std::string& k) { g_defaults[k] = valueOf(it); });
    write();
    util::log("remember: everything forgotten");
}

void tick(double now) {
    if (!g_loaded || !g_snapped || !g_enabled) return;
    if (g_pendingPrompt) {
        if (!g_promptNotified) {
            const Ped p = game::me();
            if (!p.valid() || !game::exists(p)) { g_inControlSince = -1; return; }
            if (g_inControlSince < 0) g_inControlSince = now;
            if (now - g_inControlSince < kSettle) return;
            g_promptNotified = true;
            util::toast("KastCity: Tüm ayarlar kapalı başlatıldı. Önceki %d ayarı yüklemek için menüyü açın.", int(g_values.size()));
        }
        return;  // pause auto-flush until user picks Load Backup or Start Fresh
    }
    if (!g_restored) {
        const Ped p = game::me();
        if (!p.valid() || !game::exists(p)) { g_inControlSince = -1; return; }
        if (g_inControlSince < 0) g_inControlSince = now;
        if (now - g_inControlSince < kSettle) return;
        g_restored = true;
        if (g_startupMode == 1) {
            restore();
            g_nextPoll = 0;
        } else if (g_startupMode == 2) {
            g_values.clear();
            g_written.clear();
        }
    }
    // A change in the menu is written within half a second (at most twice a second while a slider is held); anything
    // else is found by the once-a-second poll.
    if ((g_soon && now - g_lastFlush >= 0.5) || now >= g_nextPoll) {
        g_soon = false;
        g_lastFlush = now;
        g_nextPoll = now + kPollEvery;
        flush(false);
    }
}

}  // namespace remember
