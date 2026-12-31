// KastCity - 2D In-Game Phone Overlay powered by Microsoft Edge WebView2
// Default Hotkey: HOME (F2 is reserved for Ghost Observer under VODKA)
// Features: WebView2 browser with persistent profile, KastCity Hub (Quick Controls,
// Personal Car / Garage, Map & Teleport, Weather & Time), Mini-Player background audio mode,
// and persistent settings in KastCity\phone.ini.
#include "phone.h"
#include "kastcity.h"
#include "kc_services.h"
#include "wv2_min.h"
#include "phone_assets.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <queue>
#include <string>
#include <vector>

#pragma comment(lib, "advapi32.lib")

#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif

extern HMODULE g_module;

namespace {

using FnCreateWebViewEnvironmentWithOptionsInternal = HRESULT(STDMETHODCALLTYPE*)(
    bool checkRunningInstance, int runtimeType, PCWSTR userDataFolder,
    IUnknown* environmentOptions,
    ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler* environmentCreatedHandler);

using FnGetDpiForWindow = UINT(WINAPI*)(HWND);

constexpr int kIdUrl = 103;

// Base 96-DPI design metrics (scaled dynamically via dp() * scalePct / 100)
constexpr int kBaseBezel = 8;
constexpr int kBaseStatusH = 42;
constexpr int kBaseLandStatusH = 38;
constexpr int kBaseLandLeftSafe = 32;
constexpr int kBaseNavH = 38;
constexpr int kBaseBottomBar = 20;
constexpr int kBaseOuterCorner = 40;
constexpr int kBaseInnerCorner = 28;
constexpr int kBaseMiniCompactW = 304;
constexpr int kBaseMiniExpandW = 446;
constexpr int kBaseMiniH = 52;

constexpr UINT kTimerFocusGuard = 1;
constexpr UINT kTimerClock = 2;
constexpr UINT kTimerAnim = 3;

constexpr UINT kMsgToggle = WM_APP + 10;
constexpr UINT kMsgDrainJson = WM_APP + 11;
constexpr UINT kMsgRelayout = WM_APP + 12;
constexpr UINT kMsgAutoMini = WM_APP + 13;
constexpr UINT kMsgAutoCarPlay = WM_APP + 14;
constexpr UINT kMsgIslandRedraw = WM_APP + 15;
constexpr UINT kMsgMiniToggleCursor = WM_APP + 16;
constexpr UINT kMsgMiniCmd = WM_APP + 17;

enum HitId {
    kHitNone = 0,
    kHitBack,
    kHitReload,
    kHitHome,
    kHitGo,
    kHitPasteGo,
    kHitUrlToggle,
    kHitRotate,
    kHitCarPlay,
    kHitMini,
    kHitClose,
    kHitHomeBar,
    kHitIsland,
    kHitDrag,
    kHitMiniPrev,
    kHitMiniNext,
    kHitMiniMute,
    kHitMiniVol,
    kHitMiniPlayPause,
    kHitMiniExpand,
    kHitMiniClose,
    kHitMiniDrag
};

struct HitBtn {
    HitId id;
    RECT rc;
};

struct PhoneSyncState {
    bool god = false;
    bool neverWanted = false;
    bool stamina = false;
    bool noRagdoll = false;
    bool superJump = false;
    bool fastRun = false;
    bool invisible = false;
    bool policeIgnore = false;
    bool moonGravity = false;
    bool noclipOn = false;
    bool freecamOn = false;
    bool clockFrozen = false;
    bool infAmmo = false;
    bool explosiveAmmo = false;
    bool inVehicle = false;
    bool hasLastCar = false;
    bool aiming = false;
    bool clockGame = true;
    bool autoCarPlay = true;
    bool landscape = false;
    bool carplay = false;
    bool dimCarPlay = false;
    bool dimMenuOpen = false;
    int actionMode = 0;
    int speedKmh = 0;
    int rpmPct = 0;
    int wantedLevel = 0;
    int clockHour = 12;
    int clockMinute = 0;
    int scalePct = 100;
    int webZoomPct = 65;
    int mediaVolumePct = 80;
    int brightnessPct = 100;
    int opacityPct = 100;
    int carPlayOpacityPct = 94;
    bool hoverMouseLock = true;
    int driveMode = 0;
    int hotkeyVk = VK_HOME;
    std::string lastCarName;
    std::string activeWeather;

    bool operator==(const PhoneSyncState& o) const {
        return god == o.god && neverWanted == o.neverWanted && stamina == o.stamina &&
               noRagdoll == o.noRagdoll && superJump == o.superJump && fastRun == o.fastRun &&
               invisible == o.invisible && policeIgnore == o.policeIgnore &&
               moonGravity == o.moonGravity && noclipOn == o.noclipOn && freecamOn == o.freecamOn &&
               clockFrozen == o.clockFrozen && infAmmo == o.infAmmo && explosiveAmmo == o.explosiveAmmo &&
               inVehicle == o.inVehicle && hasLastCar == o.hasLastCar && aiming == o.aiming &&
               clockGame == o.clockGame && autoCarPlay == o.autoCarPlay &&
               landscape == o.landscape && carplay == o.carplay && dimCarPlay == o.dimCarPlay && dimMenuOpen == o.dimMenuOpen && actionMode == o.actionMode &&
               speedKmh == o.speedKmh && rpmPct == o.rpmPct && wantedLevel == o.wantedLevel &&
               clockHour == o.clockHour && clockMinute == o.clockMinute &&
               scalePct == o.scalePct && webZoomPct == o.webZoomPct &&
               mediaVolumePct == o.mediaVolumePct && brightnessPct == o.brightnessPct &&
               opacityPct == o.opacityPct && carPlayOpacityPct == o.carPlayOpacityPct &&
               hoverMouseLock == o.hoverMouseLock && driveMode == o.driveMode && hotkeyVk == o.hotkeyVk &&
               lastCarName == o.lastCarName && activeWeather == o.activeWeather;
    }
    bool operator!=(const PhoneSyncState& o) const { return !(*this == o); }
};

std::atomic<bool> g_running{false};
std::atomic<bool> g_open{false};
std::atomic<bool> g_miniMode{false};
std::atomic<bool> g_landscapeMode{false};
std::atomic<bool> g_ready{false};
std::atomic<bool> g_available{true};
std::atomic<int> g_hotkeyVk{VK_HOME};
std::atomic<int> g_scalePct{100};
std::atomic<int> g_webZoomPct{65};
std::atomic<int> g_mediaVolumePct{80};
std::atomic<int> g_brightnessPct{100};
std::atomic<int> g_opacityPct{100};
std::atomic<bool> g_textInputActive{false};
std::atomic<bool> g_clockGame{true};
std::atomic<bool> g_autoCarPlay{true};
std::atomic<int> g_actionMode{0};
std::atomic<bool> g_carPlayMode{false};
std::atomic<bool> g_actionDimActive{false};
std::atomic<bool> g_dimCarPlay{false};
std::atomic<int> g_carPlayOpacityPct{94};
std::atomic<bool> g_dimMenuOpen{false};
std::atomic<DWORD> g_homeBrowserPid{0};
std::atomic<DWORD> g_webBrowserPid{0};
std::atomic<bool> g_hoverMouseLock{true};
std::atomic<int> g_driveMode{0}; // 0=Konfor, 1=Spor, 2=Hyper
std::atomic<bool> g_menuDimActive{false};
std::atomic<bool> g_miniCursorMode{false};
std::mutex g_islandMtx;
std::wstring g_islandToastText;
std::atomic<ULONGLONG> g_islandToastUntilMs{0};
int g_cursorShowBoost = 0;
POINT g_savedCursorPos{0, 0};
bool g_hasSavedCursorPos = false;
int g_lastPaintedClockKey = -1;
HDC g_backDc = nullptr;
HBITMAP g_backBmp = nullptr;
int g_backW = 0;
int g_backH = 0;

struct LayoutCache {
    bool valid = false;
    bool mini = false;
    bool homePage = true;
    bool phoneVisible = false;
    bool hasWebTab = false;
    HWND zOrder = nullptr;
    int px = 0, py = 0, pw = 0, ph = 0, outerCorner = 0;
    int homeX = 0, homeY = 0, homeW = 0, homeH = 0, homeCorner = 0;
    int webX = 0, webY = 0, webW = 0, webH = 0, webCorner = 0;
    int homeBoundsW = 0, homeBoundsH = 0;
    int webBoundsW = 0, webBoundsH = 0;
};
LayoutCache g_layoutCache{};
float g_curOpacityPct = 100.0f;
ULONGLONG g_returnFocusToGameAtMs = 0;
ULONGLONG g_lastFocusReturnMs = 0;
int g_lastNonZeroVol = 80;
ULONGLONG g_miniVolToastUntilMs = 0;
std::atomic<ULONGLONG> g_blockLingerUntilMs{0};
std::atomic<ULONGLONG> g_lastToggleMs{0};
std::atomic<ULONGLONG> g_lastKbHandlerMs{0};

HANDLE g_thread = nullptr;
DWORD g_threadId = 0;

HWND g_gameHwnd = nullptr;
HWND g_phoneHwnd = nullptr;
HWND g_homeHostHwnd = nullptr;
HWND g_webHostHwnd = nullptr;
HWND g_urlEdit = nullptr;

UINT g_dpi = 96;
HFONT g_fontUi = nullptr;
HFONT g_fontSmall = nullptr;
HFONT g_fontBold = nullptr;
HBRUSH g_editBrush = nullptr;
WNDPROC g_origEditProc = nullptr;

HitId g_hoverHit = kHitNone;
bool g_trackingMouse = false;
bool g_urlFocused = false;
bool g_customMoved = false;
int g_savedPosX = 0;
int g_savedPosY = 0;
bool g_hasSavedPos = false;
bool g_isHomePage = true;
bool g_urlBarOpen = false;
bool g_miniHovered = false;
int g_eqTick = 0;
bool g_moonGravity = false;
std::string g_activeWeather = "normal";
bool g_hasWebTab = false;
std::wstring g_webUrl;
std::wstring g_nowPlayingTitle;
std::wstring g_nowPlayingArtist;
std::wstring g_nowPlayingArt;
int g_nowPlayingProgress = 0;
bool g_nowPlayingActive = false;
RECT g_miniVolTrackRc{};
bool g_draggingMiniVol = false;
bool g_temporarilyDemoted = false;
std::vector<HitBtn> g_hitBtns;
RECT g_urlPillRc{};
RECT g_webHostRc{};

HMODULE g_wv2Dll = nullptr;
ICoreWebView2Environment* g_env = nullptr;
ICoreWebView2Controller* g_homeCtrl = nullptr;
ICoreWebView2* g_homeView = nullptr;
ICoreWebView2Controller* g_ctrl = nullptr;
ICoreWebView2* g_webview = nullptr;
EventRegistrationToken g_homeMsgToken{0};
EventRegistrationToken g_homeAccelToken{0};
EventRegistrationToken g_msgToken{0};
EventRegistrationToken g_srcToken{0};
EventRegistrationToken g_accelToken{0};
bool g_hasHomeMsgToken = false;
bool g_hasHomeAccelToken = false;
bool g_hasMsgToken = false;
bool g_hasSrcToken = false;
bool g_hasAccelToken = false;
std::wstring g_runtimeVer = L"100.0.0.0";

std::mutex g_actionMtx;
std::queue<std::string> g_actions;

std::mutex g_stateMtx;
PhoneSyncState g_sharedState{};

std::mutex g_jsonMtx;
std::queue<std::wstring> g_outboundJson;

// Script-thread-only last valid player vehicle cache
Vehicle g_lastPlayerVeh{};

int dp(int px) {
    return MulDiv(px, int(g_dpi), 96);
}

int sdp(int px) {
    int sc = std::max(85, std::min(115, g_scalePct.load(std::memory_order_relaxed)));
    return MulDiv(px, int(g_dpi) * sc, 96 * 100);
}

std::wstring phoneIniPath() {
    return util::dataDir() + L"phone.ini";
}

bool isAllowedPhoneHotkey(int vk) {
    return vk == VK_HOME || vk == VK_END || vk == VK_PRIOR || vk == VK_F11;
}

void savePhoneConfig();
void loadPhoneConfig() {
    util::Ini ini;
    if (!ini.load(phoneIniPath())) return;
    int sc = ini.geti("scale_pct", 100);
    if (sc != 85 && sc != 100 && sc != 115) sc = 100;
    g_scalePct.store(sc, std::memory_order_relaxed);

    int wz = ini.geti("web_zoom_pct", 65);
    if (wz != 50 && wz != 65 && wz != 75 && wz != 100) wz = 65;
    g_webZoomPct.store(wz, std::memory_order_relaxed);

    int mv = std::max(0, std::min(100, ini.geti("media_volume_pct", 80)));
    g_mediaVolumePct.store(mv, std::memory_order_relaxed);
    if (mv > 0) g_lastNonZeroVol = mv;

    int br = std::max(40, std::min(100, ini.geti("brightness_pct", 100)));
    g_brightnessPct.store(br, std::memory_order_relaxed);

    int op = std::max(35, std::min(100, ini.geti("opacity_pct", 100)));
    g_opacityPct.store(op, std::memory_order_relaxed);
    g_curOpacityPct = float(op);

    g_clockGame.store(ini.geti("clock_game", 1) != 0, std::memory_order_relaxed);
    g_autoCarPlay.store(ini.geti("auto_carplay", 1) != 0, std::memory_order_relaxed);
    const int cfgVer = ini.geti("cfg_ver", 1);
    if (cfgVer < 2) {
        // Migrate legacy phone.ini defaults that caused stuck-dim / 72% CarPlay overlay
        g_actionMode.store(0, std::memory_order_relaxed);
        g_dimCarPlay.store(false, std::memory_order_relaxed);
        g_carPlayOpacityPct.store(94, std::memory_order_relaxed);
        g_dimMenuOpen.store(false, std::memory_order_relaxed);
    } else {
        g_actionMode.store(std::max(0, std::min(2, ini.geti("action_mode", 0))), std::memory_order_relaxed);
        g_dimCarPlay.store(ini.geti("dim_carplay", 0) != 0, std::memory_order_relaxed);
        g_carPlayOpacityPct.store(std::max(35, std::min(100, ini.geti("carplay_opacity_pct", 94))), std::memory_order_relaxed);
        g_dimMenuOpen.store(ini.geti("dim_menu", 0) != 0, std::memory_order_relaxed);
    }
    g_hoverMouseLock.store(ini.geti("hover_mouse_lock", 1) != 0, std::memory_order_relaxed);

    int hk = ini.geti("hotkey_vk", VK_HOME);
    if (!isAllowedPhoneHotkey(hk)) hk = VK_HOME;
    g_hotkeyVk.store(hk, std::memory_order_relaxed);

    if (ini.geti("custom_moved", 0) != 0) {
        g_customMoved = true;
        g_hasSavedPos = true;
        g_savedPosX = ini.geti("pos_x", 100);
        g_savedPosY = ini.geti("pos_y", 100);
    }
    if (cfgVer < 2) {
        savePhoneConfig();
    }
}

void savePhoneConfig() {
    util::Ini ini;
    ini.seti("cfg_ver", 2);
    ini.seti("scale_pct", g_scalePct.load(std::memory_order_relaxed));
    ini.seti("web_zoom_pct", g_webZoomPct.load(std::memory_order_relaxed));
    ini.seti("media_volume_pct", g_mediaVolumePct.load(std::memory_order_relaxed));
    ini.seti("brightness_pct", g_brightnessPct.load(std::memory_order_relaxed));
    ini.seti("opacity_pct", g_opacityPct.load(std::memory_order_relaxed));
    ini.seti("clock_game", g_clockGame.load(std::memory_order_relaxed) ? 1 : 0);
    ini.seti("auto_carplay", g_autoCarPlay.load(std::memory_order_relaxed) ? 1 : 0);
    ini.seti("action_mode", g_actionMode.load(std::memory_order_relaxed));
    ini.seti("dim_carplay", g_dimCarPlay.load(std::memory_order_relaxed) ? 1 : 0);
    ini.seti("carplay_opacity_pct", g_carPlayOpacityPct.load(std::memory_order_relaxed));
    ini.seti("dim_menu", g_dimMenuOpen.load(std::memory_order_relaxed) ? 1 : 0);
    ini.seti("hover_mouse_lock", g_hoverMouseLock.load(std::memory_order_relaxed) ? 1 : 0);
    ini.seti("hotkey_vk", g_hotkeyVk.load(std::memory_order_relaxed));
    ini.seti("custom_moved", g_customMoved ? 1 : 0);
    if (g_customMoved) {
        ini.seti("pos_x", g_savedPosX);
        ini.seti("pos_y", g_savedPosY);
    }
    ini.save(phoneIniPath(), "# KastCity 2D Phone settings\n");
}

UINT queryWindowDpi(HWND hwnd) {
    static FnGetDpiForWindow fn = []() -> FnGetDpiForWindow {
        HMODULE u32 = GetModuleHandleW(L"user32.dll");
        return u32 ? reinterpret_cast<FnGetDpiForWindow>(GetProcAddress(u32, "GetDpiForWindow")) : nullptr;
    }();
    if (fn && hwnd) {
        UINT d = fn(hwnd);
        if (d >= 72 && d <= 480) return d;
    }
    HDC dc = GetDC(hwnd);
    UINT dpi = 96;
    if (dc) {
        int lx = GetDeviceCaps(dc, LOGPIXELSX);
        if (lx >= 72 && lx <= 480) dpi = UINT(lx);
        ReleaseDC(hwnd, dc);
    }
    return dpi;
}

void recreateFonts() {
    auto makeFont = [](int px, int weight) -> HFONT {
        return CreateFontW(-dp(px), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    };
    if (g_fontUi) { DeleteObject(g_fontUi); g_fontUi = nullptr; }
    if (g_fontSmall) { DeleteObject(g_fontSmall); g_fontSmall = nullptr; }
    if (g_fontBold) { DeleteObject(g_fontBold); g_fontBold = nullptr; }

    g_fontUi = makeFont(14, FW_SEMIBOLD);
    g_fontSmall = makeFont(11, FW_MEDIUM);
    g_fontBold = makeFont(12, FW_BOLD);

    if (g_urlEdit && g_fontSmall) {
        SendMessageW(g_urlEdit, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontSmall), TRUE);
    }
}

void pushAction(const std::string& act) {
    std::lock_guard<std::mutex> lk(g_actionMtx);
    g_actions.push(act);
}

std::string wideToUtf8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return "";
    std::string s(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), &s[0], n, nullptr, nullptr);
    return s;
}

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), nullptr, 0);
    if (n <= 0) return L"";
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), &w[0], n);
    return w;
}

std::wstring escapeJsonWide(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size() + 8);
    for (wchar_t c : s) {
        if (c == L'\\' || c == L'"') {
            out += L'\\';
            out += c;
        } else if (c == L'\n') {
            out += L"\\n";
        } else if (c == L'\r') {
            out += L"\\r";
        } else if (c == L'\t') {
            out += L"\\t";
        } else if (c >= 0x20) {
            out += c;
        }
    }
    return out;
}

std::string toLowerAscii(std::string s) {
    for (char& c : s) {
        c = char(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

std::wstring g_lastSentStateJson;
std::atomic<int> g_animDir{0}; // +1 opening, -1 closing, 0 idle
ULONGLONG g_animStartMs = 0;
int g_animBaseX = 0, g_animBaseY = 0, g_animW = 0, g_animH = 0;
int g_animTargetAlphaPct = 100;
bool g_focusTimerFast = true;

void setFocusTimerFast(bool fast) {
    if (!g_phoneHwnd || !IsWindow(g_phoneHwnd)) return;
    if (g_focusTimerFast == fast) return;
    g_focusTimerFast = fast;
    SetTimer(g_phoneHwnd, kTimerFocusGuard, fast ? 40 : 180, nullptr);
}

void clearStateJsonCache() {
    std::lock_guard<std::mutex> lk(g_jsonMtx);
    g_lastSentStateJson.clear();
}

void enqueueJsonToPhone(const std::wstring& json) {
    const bool isState = (json.find(L"\"type\":\"state\"") != std::wstring::npos);
    if (isState && !g_open.load(std::memory_order_relaxed) && !g_miniMode.load(std::memory_order_relaxed) && g_animDir <= 0) {
        return;  // Zero background IPC while phone is hidden
    }
    {
        std::lock_guard<std::mutex> lk(g_jsonMtx);
        if (isState) {
            if (json == g_lastSentStateJson) return;
            g_lastSentStateJson = json;
        }
        if (g_outboundJson.size() > 32) g_outboundJson.pop();
        g_outboundJson.push(json);
    }
    if (g_phoneHwnd && IsWindow(g_phoneHwnd)) {
        PostMessageW(g_phoneHwnd, kMsgDrainJson, 0, 0);
    }
}

void triggerIslandToast(const std::wstring& text) {
    {
        std::lock_guard<std::mutex> lk(g_islandMtx);
        g_islandToastText = text;
    }
    g_islandToastUntilMs.store(GetTickCount64() + 2200, std::memory_order_relaxed);
    if (g_phoneHwnd && IsWindow(g_phoneHwnd)) {
        PostMessageW(g_phoneHwnd, kMsgIslandRedraw, 0, 0);
    }
}

void postPhoneToast(const std::wstring& text) {
    triggerIslandToast(text);
    enqueueJsonToPhone(L"{\"type\":\"toast\",\"text\":\"" + escapeJsonWide(text) + L"\"}");
}

bool isGameProcessWindow(HWND h) {
    if (!h || !IsWindow(h)) return false;
    if (h == g_gameHwnd) return true;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    return (pid != 0 && pid == GetCurrentProcessId());
}

bool isPhoneRelatedWindow(HWND h) {
    if (!h || !g_phoneHwnd) return false;
    if (h == g_phoneHwnd || h == g_homeHostHwnd || h == g_webHostHwnd || h == g_urlEdit) return true;
    if (IsChild(g_phoneHwnd, h)) return true;
    if (GetAncestor(h, GA_ROOT) == g_phoneHwnd) return true;
    if (GetAncestor(h, GA_ROOTOWNER) == g_phoneHwnd) return true;
    // Exact WebView2 browser process match (covers popups, dropdowns, render hosts, and D3D compositors)
    DWORD hPid = 0;
    GetWindowThreadProcessId(h, &hPid);
    if (hPid != 0) {
        const DWORD homePid = g_homeBrowserPid.load(std::memory_order_relaxed);
        const DWORD webPid = g_webBrowserPid.load(std::memory_order_relaxed);
        if ((homePid != 0 && hPid == homePid) || (webPid != 0 && hPid == webPid)) return true;
    }
    // WebView2 runs in msedgewebview2.exe (separate PID): walk parent/owner chain and check Chrome_WidgetWin hosts
    HWND cur = h;
    for (int depth = 0; cur && depth < 8; ++depth) {
        if (cur == g_phoneHwnd || cur == g_homeHostHwnd || cur == g_webHostHwnd) return true;
        HWND par = GetParent(cur);
        if (!par) par = GetWindow(cur, GW_OWNER);
        cur = par;
    }
    return false;
}


// ---- Auto-F6 hover cursor-lock toggle for larp / vodka / shadder ----
std::atomic<bool> g_autoF6Unlocked{false};
std::atomic<ULONGLONG> g_lastAutoF6Ms{0};

bool layerSupportsAutoF6() {
    const ui::Layer l = ui::layer();
    if (l != ui::Layer::Larp && l != ui::Layer::Vodka && l != ui::Layer::Shadder) return false;
    if (ui::hotkey(ui::Hotkey::Menu) == VK_F6 || ui::hotkey(ui::Hotkey::Spooner) == VK_F6) return false;
    return true;
}

bool isOsCursorVisible() {
    CURSORINFO ci{};
    ci.cbSize = sizeof(ci);
    if (!GetCursorInfo(&ci)) return false;
    return (ci.flags & CURSOR_SHOWING) != 0;
}

void sendF6ToggleKey() {
    INPUT inputs[2]{};
    const WORD sc = static_cast<WORD>(MapVirtualKeyW(VK_F6, MAPVK_VK_TO_VSC));
    inputs[0].type = INPUT_KEYBOARD;
    inputs[0].ki.wVk = VK_F6;
    inputs[0].ki.wScan = sc;
    inputs[1].type = INPUT_KEYBOARD;
    inputs[1].ki.wVk = VK_F6;
    inputs[1].ki.wScan = sc;
    inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
    g_lastAutoF6Ms.store(GetTickCount64(), std::memory_order_relaxed);
    SendInput(2, inputs, sizeof(INPUT));
}

void releaseAutoF6IfHeld() {
    if (!g_autoF6Unlocked.exchange(false, std::memory_order_relaxed)) return;
    HWND fg = GetForegroundWindow();
    const bool fgIsGameOrPhone = (isGameProcessWindow(fg) || isPhoneRelatedWindow(fg));
    if (!fgIsGameOrPhone) {
        // Focus already left to another app (e.g. Alt+Tab): never steal focus or send F6 into it.
        g_lastAutoF6Ms.store(GetTickCount64(), std::memory_order_relaxed);
        return;
    }
    if (g_gameHwnd && IsWindow(g_gameHwnd) && !IsIconic(g_gameHwnd) && isPhoneRelatedWindow(fg)) {
        SetForegroundWindow(g_gameHwnd);
        g_lastFocusReturnMs = GetTickCount64();
    }
    if (isOsCursorVisible()) {
        sendF6ToggleKey();
    }
}

void updateAutoF6Hover(HWND fg) {
    static bool s_prevManualF6 = false;
    static bool s_prevEsc = false;
    static bool s_wasRelevantFg = false;
    static ULONGLONG s_resyncAtMs = 0;

    const ULONGLONG now = GetTickCount64();
    const bool relevantFg = (isGameProcessWindow(fg) || isPhoneRelatedWindow(fg));

    // Re-sync after returning from Alt+Tab or another overlay so g_autoF6Unlocked never inverts.
    if (relevantFg && !s_wasRelevantFg) {
        g_autoF6Unlocked.store(isOsCursorVisible(), std::memory_order_relaxed);
        g_lastAutoF6Ms.store(now, std::memory_order_relaxed);
        s_resyncAtMs = now + 220;
    }
    s_wasRelevantFg = relevantFg;

    const bool f6Down = relevantFg && ((GetAsyncKeyState(VK_F6) & 0x8000) != 0);
    if (f6Down && !s_prevManualF6 && (now - g_lastAutoF6Ms.load(std::memory_order_relaxed) > 180)) {
        g_autoF6Unlocked.store(!g_autoF6Unlocked.load(std::memory_order_relaxed), std::memory_order_relaxed);
        g_lastAutoF6Ms.store(now, std::memory_order_relaxed);
        s_resyncAtMs = now + 200;
    }
    s_prevManualF6 = f6Down;

    // ESC (pause menu / overlay dismiss) can change game cursor lock independently of F6.
    const bool escDown = relevantFg && ((GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0);
    if (escDown && !s_prevEsc) {
        s_resyncAtMs = now + 220;
    }
    s_prevEsc = escDown;

    const bool enabled = g_hoverMouseLock.load(std::memory_order_relaxed) && layerSupportsAutoF6();
    const bool active = g_open.load(std::memory_order_relaxed) ||
                        (g_miniMode.load(std::memory_order_relaxed) && g_miniCursorMode.load(std::memory_order_relaxed));

    if (!enabled || !active || !relevantFg || !g_phoneHwnd || !IsWindow(g_phoneHwnd)) {
        releaseAutoF6IfHeld();
        return;
    }

    if (s_resyncAtMs != 0 && now >= s_resyncAtMs) {
        s_resyncAtMs = 0;
        g_autoF6Unlocked.store(isOsCursorVisible(), std::memory_order_relaxed);
    }

    if (g_textInputActive.load(std::memory_order_relaxed)) return;

    POINT pt{};
    RECT wr{};
    if (!GetCursorPos(&pt) || !GetWindowRect(g_phoneHwnd, &wr)) return;

    bool currentlyUnlocked = g_autoF6Unlocked.load(std::memory_order_relaxed);
    // Ground-truth drift guard when idle past debounce window
    if (now - g_lastAutoF6Ms.load(std::memory_order_relaxed) >= 420) {
        const bool osVis = isOsCursorVisible();
        if (osVis != currentlyUnlocked) {
            currentlyUnlocked = osVis;
            g_autoF6Unlocked.store(osVis, std::memory_order_relaxed);
        }
    }

    RECT checkRc = wr;
    if (currentlyUnlocked) {
        InflateRect(&checkRc, 18, 18);
    }
    const bool overPhone = PtInRect(&checkRc, pt) != FALSE;

    if (overPhone == currentlyUnlocked) return;
    if (now - g_lastAutoF6Ms.load(std::memory_order_relaxed) < 320) return;

    if (overPhone && !currentlyUnlocked) {
        g_autoF6Unlocked.store(true, std::memory_order_relaxed);
        if (!isOsCursorVisible()) sendF6ToggleKey();
    } else if (!overPhone && currentlyUnlocked) {
        g_autoF6Unlocked.store(false, std::memory_order_relaxed);
        if (g_gameHwnd && IsWindow(g_gameHwnd) && !IsIconic(g_gameHwnd) &&
            isPhoneRelatedWindow(fg) && (now - g_lastFocusReturnMs >= 600)) {
            SetForegroundWindow(g_gameHwnd);
            g_lastFocusReturnMs = now;
        }
        if (isOsCursorVisible()) sendF6ToggleKey();
    }
}

void forceForegroundWindow(HWND target) {
    if (!target || !IsWindow(target) || IsIconic(target)) return;
    HWND fg = GetForegroundWindow();
    if (fg == target) {
        if (target == g_phoneHwnd) SetFocus(target);
        return;
    }
    // Never steal focus from unrelated desktop apps (e.g. during Alt+Tab).
    if (target == g_gameHwnd && fg && !isPhoneRelatedWindow(fg) && !isGameProcessWindow(fg)) {
        return;
    }
    // Try gentle SetForegroundWindow first to minimize D3D12/DLSS-G focus thrashing.
    AllowSetForegroundWindow(ASFW_ANY);
    if (SetForegroundWindow(target) && GetForegroundWindow() == target) {
        if (target == g_phoneHwnd) SetFocus(target);
        return;
    }
    DWORD curTid = GetCurrentThreadId();
    DWORD fgTid = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
    DWORD tgtTid = GetWindowThreadProcessId(target, nullptr);

    bool attFg = (fgTid != 0 && fgTid != curTid) && (AttachThreadInput(curTid, fgTid, TRUE) != FALSE);
    bool attTgt = (tgtTid != 0 && tgtTid != curTid && tgtTid != fgTid) && (AttachThreadInput(curTid, tgtTid, TRUE) != FALSE);

    SetForegroundWindow(target);
    if (target == g_phoneHwnd) {
        SetActiveWindow(target);
        SetFocus(target);
    }

    if (attTgt) AttachThreadInput(curTid, tgtTid, FALSE);
    if (attFg) AttachThreadInput(curTid, fgTid, FALSE);
}

HWND findGameWindow() {
    struct Find {
        DWORD pid;
        HWND best;
        int bestArea;
    } f{GetCurrentProcessId(), nullptr, 0};

    EnumWindows([](HWND h, LPARAM p) -> BOOL {
        auto* d = reinterpret_cast<Find*>(p);
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (pid != d->pid || !IsWindowVisible(h) || h == g_phoneHwnd) return TRUE;

        wchar_t cls[64]{};
        if (GetClassNameW(h, cls, 64)) {
            if (wcscmp(cls, L"ViceHookOverlay") == 0 || wcscmp(cls, L"KastCityPhoneWnd") == 0) return TRUE;
        }
        LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
        if (ex & (WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT)) return TRUE;

        RECT r{};
        if (!GetClientRect(h, &r)) return TRUE;
        int w = r.right - r.left;
        int hh = r.bottom - r.top;
        if (w >= 640 && hh >= 480) {
            int area = w * hh;
            if (area > d->bestArea) {
                d->bestArea = area;
                d->best = h;
            }
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&f));
    return f.best;
}

std::array<int, 4> parseVersionTuple(const std::wstring& v) {
    std::array<int, 4> parts{0, 0, 0, 0};
    size_t idx = 0;
    int cur = 0;
    for (wchar_t c : v) {
        if (c >= L'0' && c <= L'9') {
            cur = cur * 10 + int(c - L'0');
        } else if (c == L'.') {
            if (idx < 4) parts[idx++] = cur;
            cur = 0;
        } else {
            break;
        }
    }
    if (idx < 4) parts[idx] = cur;
    return parts;
}

bool findWebView2Dll(std::wstring& dllOut, std::wstring& verOut) {
    auto checkBase = [&](const std::wstring& base) -> bool {
        if (base.empty()) return false;
        std::wstring pat = base + L"\\*";
        WIN32_FIND_DATAW fd{};
        HANDLE h = FindFirstFileW(pat.c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) return false;
        std::wstring bestVer;
        std::wstring bestDll;
        std::array<int, 4> bestTuple{0, 0, 0, 0};
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
            if (fd.cFileName[0] == L'.') continue;
            if (fd.cFileName[0] < L'0' || fd.cFileName[0] > L'9') continue;
            std::wstring candidate = base + L"\\" + fd.cFileName + L"\\EBWebView\\x64\\EmbeddedBrowserWebView.dll";
            if (GetFileAttributesW(candidate.c_str()) != INVALID_FILE_ATTRIBUTES) {
                auto tup = parseVersionTuple(fd.cFileName);
                if (bestDll.empty() || tup > bestTuple) {
                    bestTuple = tup;
                    bestVer = fd.cFileName;
                    bestDll = candidate;
                }
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        if (!bestDll.empty()) {
            dllOut = bestDll;
            verOut = bestVer;
            return true;
        }
        return false;
    };

    const wchar_t* envVars[] = {L"ProgramFiles(x86)", L"ProgramFiles", L"LocalAppData"};
    const wchar_t* subDirs[] = {L"\\Microsoft\\EdgeWebView\\Application", L"\\Microsoft\\Edge\\Application"};
    for (const wchar_t* sub : subDirs) {
        for (const wchar_t* ev : envVars) {
            wchar_t buf[MAX_PATH]{};
            if (GetEnvironmentVariableW(ev, buf, MAX_PATH) > 0) {
                if (checkBase(std::wstring(buf) + sub)) return true;
            }
        }
    }
    return false;
}

const wchar_t* kHomeHtml_0 = LR"HTML(<!DOCTYPE html>
<html lang="tr">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no">
<style>
  :root {
    --accent: #d97706;
    --bg: #111217;
    --surface: #1c1e26;
    --surface-2: #242731;
    --line: rgba(255,255,255,0.08);
    --line-strong: rgba(255,255,255,0.14);
    --text: #f4f5f8;
    --muted: #a1a1aa;
    --dim: #71717a;
    --wp-dim: 0.44;
    --screen-bright: 1;
    --garage-accent: #f59e0b;
    --map-accent: #10b981;
    --world-accent: #38bdf8;
  }
  * { box-sizing: border-box; margin: 0; padding: 0; -webkit-tap-highlight-color: transparent; user-select: none; }
  html, body {
    width: 100%; height: 100%; overflow: hidden;
    background: var(--bg); color: var(--text);
    font-family: 'Segoe UI', -apple-system, BlinkMacSystemFont, sans-serif;
    font-size: 13px; line-height: 1.35;
  }
  input, button { font-family: inherit; color: inherit; outline: none; }
  button { cursor: pointer; background: none; border: none; }
  svg { display: block; flex-shrink: 0; }

  /* Wallpaper layer */
  .wp-bg {
    position: fixed; inset: 0; z-index: 0;
    background-color: #0b0b0e;
    background-image: url("__WALLPAPER__");
    background-size: cover; background-position: center;
  }
  .wp-scrim {
    position: fixed; inset: 0; z-index: 1;
    background: rgba(8, 8, 11, var(--wp-dim));
    pointer-events: none;
  }

  /* App shell */
  .shell {
    position: relative; z-index: 2;
    display: flex; flex-direction: column;
    width: 100%; height: 100%;
  }
  .pages {
    flex: 1; position: relative; overflow: hidden;
  }
  .page {
    position: absolute; inset: 0;
    display: none; flex-direction: column;
    overflow-y: auto; overflow-x: hidden;
    contain: layout style paint;
    scrollbar-width: thin; scrollbar-color: rgba(255,255,255,0.14) transparent;
  }
  .page.active { display: flex; }
  .page::-webkit-scrollbar { width: 3px; }
  .page::-webkit-scrollbar-thumb { background: rgba(255,255,255,0.16); border-radius: 3px; }

  /* HOME PAGE */
  #tab-home {
    padding: 8px 14px 12px;
    justify-content: flex-start;
  }
  .home-top {
    display: flex; align-items: center; justify-content: space-between;
    margin-bottom: 10px;
  }
  .os-tag {
    display: inline-flex; align-items: center; gap: 6px;
    font-size: 10px; font-weight: 600; letter-spacing: 0.08em;
    text-transform: uppercase; color: rgba(255,255,255,0.72);
    background: rgba(12,12,16,0.68); border: 1px solid var(--line);
    padding: 4px 8px; border-radius: 6px;
  }
  .os-dot { width: 6px; height: 6px; border-radius: 50%; background: var(--accent); }
  .cc-trigger {
    display: inline-flex; align-items: center; gap: 5px;
    font-size: 11px; font-weight: 600; color: var(--text);
    background: rgba(14,14,18,0.78); border: 1px solid var(--line-strong);
    padding: 4px 9px; border-radius: 6px;
    transition: background 0.12s;
  }
  .cc-trigger:hover { background: rgba(28,28,36,0.92); }
  .cc-trigger svg { width: 13px; height: 13px; }

  .home-clock-block {
    padding: 6px 2px 12px;
  }
  .home-clock {
    font-size: 40px; font-weight: 700; letter-spacing: -0.03em;
    line-height: 1; color: #ffffff;
    text-shadow: 0 2px 10px rgba(0,0,0,0.45);
  }
  .home-sub {
    display: flex; align-items: center; gap: 8px;
    margin-top: 5px; font-size: 11.5px; font-weight: 500;
    color: rgba(255,255,255,0.82);
    text-shadow: 0 1px 6px rgba(0,0,0,0.5);
  }
  .home-sub-sep { opacity: 0.45; }

  /* Compact Now-Playing Widget */
  .np-card {
    display: none; align-items: center; gap: 10px;
    background: rgba(14,14,18,0.9); border: 1px solid var(--line-strong);
    border-radius: 10px; padding: 8px 10px; margin-bottom: 12px;
    position: relative; overflow: hidden; cursor: pointer;
  }
  .np-card.show { display: flex; }
  .np-art {
    width: 38px; height: 38px; border-radius: 7px;
    background: #1b1b22; overflow: hidden; position: relative;
    flex-shrink: 0; border: 1px solid var(--line);
    display: flex; align-items: center; justify-content: center;
  }
  .np-art img { width: 100%; height: 100%; object-fit: cover; display: block; }
  .np-info { flex: 1; min-width: 0; }
  .np-title {
    font-size: 12.5px; font-weight: 600; color: var(--text);
    white-space: nowrap; overflow: hidden; text-overflow: ellipsis;
  }
  .np-artist {
    font-size: 11px; color: var(--muted);
    white-space: nowrap; overflow: hidden; text-overflow: ellipsis;
    margin-top: 1px;
  }
  .np-right { display: flex; align-items: center; gap: 6px; }
  .np-btn {
    width: 28px; height: 28px; border-radius: 7px;
    background: #22222a; border: 1px solid var(--line);
    display: flex; align-items: center; justify-content: center;
    color: var(--text);
  }
  .np-btn:hover { background: #2c2c36; }
  .np-btn svg { width: 13px; height: 13px; }
  .np-prog {
    position: absolute; left: 0; bottom: 0; height: 2px;
    background: var(--accent); width: 0%; transition: width 0.25s linear;
  }

  /* Animated Equalizer */
  .eq {
    display: inline-flex; align-items: flex-end; gap: 2px;
)HTML";
const wchar_t* kHomeHtml_1 = LR"HTML(    height: 12px; width: 14px; flex-shrink: 0;
  }
  .eq i {
    display: block; width: 2px; height: 100%;
    background: var(--accent); border-radius: 1px;
    transform-origin: bottom;
    animation: eqPulse 0.65s ease-in-out infinite alternate;
  }
  .eq i:nth-child(1) { animation-duration: 0.58s; animation-delay: 0s; }
  .eq i:nth-child(2) { animation-duration: 0.46s; animation-delay: 0.14s; }
  .eq i:nth-child(3) { animation-duration: 0.72s; animation-delay: 0.06s; }
  .eq i:nth-child(4) { animation-duration: 0.52s; animation-delay: 0.22s; }
  .eq.paused i { animation: none; transform: scaleY(0.22); opacity: 0.55; }
  @keyframes eqPulse {
    0%   { transform: scaleY(0.2); }
    100% { transform: scaleY(1); }
  }

  /* Compact Home URL Search */
  .home-search {
    display: flex; align-items: center; gap: 6px;
    background: rgba(14,14,18,0.88); border: 1px solid var(--line-strong);
    border-radius: 9px; padding: 4px 5px 4px 10px;
    margin-bottom: 14px;
  }
  .home-search svg { width: 14px; height: 14px; color: var(--dim); }
  .home-search input {
    flex: 1; background: none; border: none; font-size: 12.5px; color: var(--text);
    min-width: 0; padding: 4px 2px;
  }
  .home-search input::placeholder { color: var(--dim); }
  .home-search .go-btn {
    background: var(--accent); color: #fff; font-size: 11.5px; font-weight: 600;
    padding: 5px 11px; border-radius: 6px;
  }
  .home-search .go-btn:hover { filter: brightness(1.08); }

  /* App Grid Section */
  .sec-hdr {
    display: flex; align-items: center; justify-content: space-between;
    margin-bottom: 9px; padding: 0 2px;
  }
  .sec-lbl {
    font-size: 10.5px; font-weight: 700; letter-spacing: 0.08em;
    text-transform: uppercase; color: rgba(255,255,255,0.68);
    text-shadow: 0 1px 4px rgba(0,0,0,0.5);
  }
  .edit-btn {
    display: inline-flex; align-items: center; gap: 4px;
    font-size: 11px; font-weight: 600; color: var(--muted);
    background: rgba(14,14,18,0.75); border: 1px solid var(--line);
    padding: 3px 8px; border-radius: 6px;
  }
  .edit-btn.active { background: var(--accent); color: #fff; border-color: var(--accent); }
  .edit-btn svg { width: 12px; height: 12px; }

  .app-grid {
    display: grid; grid-template-columns: repeat(3, 1fr);
    gap: 12px 10px;
  }
  .app-slot {
    display: flex; flex-direction: column; align-items: center; gap: 5px;
    position: relative; cursor: pointer;
  }
  .app-ico {
    width: 54px; height: 54px; border-radius: 13px;
    background: rgba(18,18,24,0.92);
    border: 1px solid rgba(255,255,255,0.1);
    box-shadow: inset 0 1px 0 rgba(255,255,255,0.08);
    display: flex; align-items: center; justify-content: center;
    position: relative; transition: transform 0.1s, border-color 0.12s;
  }
  .app-slot:active .app-ico { transform: scale(0.95); }
  .app-ico svg { width: 24px; height: 24px; }
  .app-slot.cheat-on .app-ico {
    border-color: var(--accent);
    background: rgba(22,22,28,0.96);
  }
  .app-on-dot {
    display: none; position: absolute; top: 5px; right: 5px;
    width: 7px; height: 7px; border-radius: 50%;
    background: var(--accent);
    border: 1.5px solid #141418;
  }
  .app-slot.cheat-on .app-on-dot { display: block; }
  .app-del {
    display: none; position: absolute; top: -5px; right: calc(50% - 31px);
    width: 19px; height: 19px; border-radius: 50%;
    background: #dc2626; color: #fff; border: 1.5px solid #0c0c0f;
    align-items: center; justify-content: center; z-index: 3;
  }
  .app-del svg { width: 10px; height: 10px; }
  .app-grid.editing .app-del { display: flex; }
  .app-name {
    font-size: 11px; font-weight: 500; color: #f4f4f5;
    text-align: center; max-width: 82px;
    white-space: nowrap; overflow: hidden; text-overflow: ellipsis;
    text-shadow: 0 1px 4px rgba(0,0,0,0.75);
  }
  .app-add .app-ico {
    background: rgba(14,14,18,0.65);
    border: 1px dashed rgba(255,255,255,0.28);
    box-shadow: none; color: var(--muted);
  }

  /* SUB-APP PAGES (Garaj, Harita, Dünya) */
  .sub-app {
    background: #0e0e12;
  }
  #tab-garage { --app-c: var(--garage-accent); background: #101013; }
  #tab-map    { --app-c: var(--map-accent);    background: #0d1112; }
  #tab-world  { --app-c: var(--world-accent);  background: #0d1016; }

  .app-bar {
    display: flex; align-items: center; justify-content: space-between;
    padding: 12px 14px 10px;
    border-bottom: 1px solid var(--line);
    background: rgba(255,255,255,0.02);
    flex-shrink: 0;
  }
  .app-bar-left { display: flex; align-items: center; gap: 9px; }
  .app-bar-ico {
    width: 28px; height: 28px; border-radius: 7px;
    background: rgba(255,255,255,0.06);
    border: 1px solid var(--line);
    color: var(--app-c);
    display: flex; align-items: center; justify-content: center;
  }
  .app-bar-ico svg { width: 15px; height: 15px; }
  .app-bar-title { font-size: 15px; font-weight: 700; letter-spacing: -0.01em; }
  .app-bar-meta {
    font-size: 11px; font-weight: 600; color: var(--app-c);
    background: rgba(255,255,255,0.04); border: 1px solid var(--line);
    padding: 3px 8px; border-radius: 5px;
)HTML";
const wchar_t* kHomeHtml_2 = LR"HTML(    max-width: 130px; white-space: nowrap; overflow: hidden; text-overflow: ellipsis;
  }

  .app-body { padding: 12px 14px 16px; display: flex; flex-direction: column; gap: 12px; }
  .btn-row { display: grid; grid-template-columns: 1fr 1fr; gap: 8px; }
  .act-btn {
    display: flex; align-items: center; justify-content: center; gap: 7px;
    background: var(--surface-2); border: 1px solid var(--line-strong);
    border-radius: 8px; padding: 9px 10px;
    font-size: 12px; font-weight: 600; color: var(--text);
    transition: background 0.12s;
  }
  .act-btn:hover { background: #25252d; }
  .act-btn.primary { background: var(--app-c); color: #0a0a0c; border-color: var(--app-c); }
  .act-btn.primary:hover { filter: brightness(1.06); }
  .act-btn svg { width: 14px; height: 14px; }

  .inline-form {
    display: flex; gap: 6px;
  }
  .field {
    flex: 1; background: var(--surface); border: 1px solid var(--line-strong);
    border-radius: 7px; padding: 8px 10px; font-size: 12.5px; color: var(--text);
    min-width: 0;
  }
  .field::placeholder { color: var(--dim); }
  .field:focus { border-color: var(--app-c, var(--accent)); }
  .field-btn {
    background: var(--surface-2); border: 1px solid var(--line-strong);
    border-radius: 7px; padding: 0 12px; font-size: 12px; font-weight: 600;
    color: var(--app-c, var(--text));
  }
  .field-btn:hover { background: #26262f; }

  .list-hdr {
    display: flex; align-items: center; justify-content: space-between;
    padding: 2px 0 4px; border-bottom: 1px solid var(--line);
    font-size: 10.5px; font-weight: 700; letter-spacing: 0.07em;
    text-transform: uppercase; color: var(--muted);
  }
  .list-hdr span:last-child { color: var(--dim); font-weight: 600; }

  /* Clean full-width hairline list */
  .flat-list { display: flex; flex-direction: column; }
  .flat-row {
    display: flex; align-items: center; justify-content: space-between; gap: 8px;
    padding: 9px 2px; border-bottom: 1px solid var(--line);
  }
  .flat-row:last-child { border-bottom: none; }
  .flat-main { min-width: 0; flex: 1; }
  .flat-title {
    font-size: 12.5px; font-weight: 600; color: var(--text);
    white-space: nowrap; overflow: hidden; text-overflow: ellipsis;
  }
  .flat-sub { font-size: 11px; color: var(--dim); margin-top: 1px; }
  .flat-acts { display: flex; align-items: center; gap: 5px; flex-shrink: 0; }
  .row-btn {
    font-size: 11px; font-weight: 600; color: var(--text);
    background: var(--surface-2); border: 1px solid var(--line);
    padding: 4px 9px; border-radius: 5px;
  }
  .row-btn:hover { border-color: var(--app-c, var(--accent)); color: var(--app-c, var(--accent)); }
  .row-btn.del { color: #f87171; }
  .row-btn.del:hover { border-color: #f87171; background: rgba(248,113,113,0.1); }
  .empty-row { padding: 14px 2px; font-size: 12px; color: var(--dim); text-align: center; }

  /* World App */
  .clock-panel {
    background: var(--surface); border: 1px solid var(--line);
    border-radius: 9px; padding: 12px;
  }
  .clock-panel-top {
    display: flex; align-items: baseline; justify-content: space-between;
    margin-bottom: 10px;
  }
  .world-time { font-size: 28px; font-weight: 700; letter-spacing: -0.02em; color: #fff; }
  .range-sl {
    -webkit-appearance: none; appearance: none;
    width: 100%; height: 4px; border-radius: 2px;
    background: #27272f; outline: none; margin: 4px 0 12px;
  }
  .range-sl::-webkit-slider-thumb {
    -webkit-appearance: none; appearance: none;
    width: 14px; height: 14px; border-radius: 50%;
    background: var(--app-c, var(--accent)); cursor: pointer;
    border: 2px solid #0e0e12;
  }
  .preset-row { display: grid; grid-template-columns: repeat(4, 1fr); gap: 6px; }
  .preset-btn {
    display: flex; flex-direction: column; align-items: center; gap: 3px;
    background: var(--surface-2); border: 1px solid var(--line);
    border-radius: 7px; padding: 7px 4px;
    font-size: 11px; font-weight: 600; color: var(--muted);
  }
  .preset-btn:hover { color: var(--text); border-color: var(--app-c); }
  .preset-btn svg { width: 14px; height: 14px; color: var(--app-c); }

  .weather-grid { display: grid; grid-template-columns: 1fr 1fr; gap: 7px; }
  .w-card {
    display: flex; align-items: center; gap: 9px;
    background: var(--surface); border: 1px solid var(--line);
    border-radius: 8px; padding: 9px 10px; text-align: left;
    position: relative; transition: border-color 0.12s, background 0.12s;
  }
  .w-card:hover { background: var(--surface-2); }
  .w-card.active {
    border-color: var(--world-accent);
    background: rgba(56,189,248,0.1);
  }
  .w-card svg { width: 17px; height: 17px; color: var(--muted); }
  .w-card.active svg { color: var(--world-accent); }
  .w-name { font-size: 12px; font-weight: 600; color: var(--text); }
  .w-sub { font-size: 10.5px; color: var(--dim); }
  .w-dot {
    display: none; position: absolute; top: 7px; right: 7px;
    width: 6px; height: 6px; border-radius: 50%; background: var(--world-accent);
  }
  .w-card.active .w-dot { display: block; }

  /* BOTTOM DOCK */
  .dock {
    display: grid; grid-template-columns: repeat(4, 1fr);
)HTML";
const wchar_t* kHomeHtml_3 = LR"HTML(    background: rgba(12,12,15,0.96);
    border-top: 1px solid var(--line);
    padding: 5px 6px 6px;
    flex-shrink: 0;
  }
  .dock-btn {
    display: flex; flex-direction: column; align-items: center; gap: 3px;
    padding: 5px 4px; border-radius: 7px; color: var(--dim);
    font-size: 10.5px; font-weight: 600;
    transition: color 0.12s, background 0.12s;
  }
  .dock-btn svg { width: 18px; height: 18px; }
  .dock-btn.active { color: #ffffff; background: rgba(255,255,255,0.06); }
  .dock-btn.active[data-tab="home"]   svg { color: var(--accent); }
  .dock-btn.active[data-tab="garage"] svg { color: var(--garage-accent); }
  .dock-btn.active[data-tab="map"]    svg { color: var(--map-accent); }
  .dock-btn.active[data-tab="world"]  svg { color: var(--world-accent); }

  /* PULL-DOWN CONTROL CENTER */
  .cc-backdrop {
    position: fixed; inset: 0; z-index: 30;
    background: rgba(0,0,0,0.58);
    opacity: 0; pointer-events: none; transition: opacity 0.16s ease;
  }
  .cc-backdrop.open { opacity: 1; pointer-events: auto; }
  .cc-sheet {
    position: fixed; left: 0; right: 0; top: 0; z-index: 31;
    background: #121216; border-bottom: 1px solid var(--line-strong);
    border-radius: 0 0 14px 14px;
    padding: 12px 14px 10px;
    transform: translateY(-105%); transition: transform 0.2s cubic-bezier(0.22,1,0.36,1);
    max-height: 90%; overflow-y: auto;
  }
  .cc-sheet.open { transform: translateY(0); }
  .cc-hdr {
    display: flex; align-items: center; justify-content: space-between;
    margin-bottom: 10px; gap: 6px;
  }
  .cc-hdr-acts { display: flex; align-items: center; gap: 6px; }
  .pin-btn {
    display: inline-flex; align-items: center; gap: 4px;
    height: 26px; padding: 0 8px; border-radius: 6px;
    background: var(--surface-2); border: 1px solid var(--line);
    font-size: 10.5px; font-weight: 600; color: var(--muted);
  }
  .pin-btn:hover { color: var(--text); border-color: var(--line-strong); }
  .pin-btn.active { background: var(--accent); border-color: var(--accent); color: #fff; }
  .pin-btn svg { width: 12px; height: 12px; }
  .pinned-box {
    display: none; margin-top: 14px;
    background: rgba(14,14,18,0.88); border: 1px solid var(--line-strong);
    border-radius: 10px; padding: 9px 10px 10px;
  }
  .pinned-box.show { display: block; }
  .pinned-hdr {
    display: flex; align-items: center; justify-content: space-between;
    margin-bottom: 8px;
  }
  .pinned-unpin {
    display: inline-flex; align-items: center; gap: 3px;
    font-size: 10.5px; font-weight: 600; color: var(--muted);
    background: var(--surface-2); border: 1px solid var(--line);
    padding: 2px 7px; border-radius: 5px;
  }
  .pinned-unpin:hover { color: #f87171; border-color: rgba(248,113,113,0.45); }
  .pinned-unpin svg { width: 11px; height: 11px; }
  .pinned-grid { display: grid; grid-template-columns: 1fr 1fr; gap: 6px; }
  .p-tile {
    display: flex; align-items: center; justify-content: space-between; gap: 6px;
    background: var(--surface); border: 1px solid var(--line);
    border-radius: 7px; padding: 7px 8px; text-align: left;
  }
  .p-tile:hover { background: var(--surface-2); }
  .p-tile.on { border-color: var(--accent); background: rgba(255,255,255,0.05); }
  .p-tile.warn { border-color: #f59e0b; }
  .p-name { font-size: 11.5px; font-weight: 600; color: var(--text); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .p-st { font-size: 9.5px; font-weight: 700; color: var(--dim); text-transform: uppercase; flex-shrink: 0; }
  .p-tile.on .p-st { color: var(--accent); }
  .cc-sliders { display: flex; flex-direction: column; gap: 6px; margin-bottom: 9px; }
  .cc-title { font-size: 12px; font-weight: 700; letter-spacing: 0.06em; text-transform: uppercase; color: var(--muted); }
  .icon-x {
    width: 26px; height: 26px; border-radius: 6px;
    background: var(--surface-2); border: 1px solid var(--line);
    display: flex; align-items: center; justify-content: center; color: var(--muted);
  }
  .icon-x:hover { color: var(--text); }
  .icon-x svg { width: 13px; height: 13px; }

  .cc-grid { display: grid; grid-template-columns: 1fr 1fr; gap: 7px; margin-bottom: 8px; }
  .cc-tile {
    display: flex; flex-direction: column; align-items: flex-start; gap: 4px;
    background: var(--surface); border: 1px solid var(--line);
    border-radius: 9px; padding: 9px 10px; text-align: left;
    transition: border-color 0.12s, background 0.12s;
  }
  .cc-tile:hover { background: var(--surface-2); }
  .cc-tile.on { border-color: var(--accent); background: rgba(255,255,255,0.05); }
  .cc-tile.warn { border-color: #f59e0b; }
  .cc-tile-top {
    width: 100%; display: flex; align-items: center; justify-content: space-between;
  }
  .cc-tile-top svg { width: 15px; height: 15px; color: var(--muted); }
  .cc-tile.on .cc-tile-top svg { color: var(--accent); }
  .cc-pill {
    font-size: 9.5px; font-weight: 700; letter-spacing: 0.04em;
    color: var(--dim); text-transform: uppercase;
  }
  .cc-tile.on .cc-pill { color: var(--accent); }
  .cc-name { font-size: 12px; font-weight: 600; color: var(--text); }
  .cc-sub { font-size: 10.5px; color: var(--dim); }
)HTML";
const wchar_t* kHomeHtml_4 = LR"HTML(
  .cc-vol {
    display: flex; align-items: center; gap: 9px;
    background: var(--surface); border: 1px solid var(--line);
    border-radius: 9px; padding: 8px 10px; margin-bottom: 9px;
  }
  .cc-vol svg { width: 15px; height: 15px; color: var(--muted); }
  .cc-vol .range-sl { margin: 0; flex: 1; }
  .cc-vol-val { font-size: 11px; font-weight: 600; color: var(--muted); width: 32px; text-align: right; }

  .cc-foot { display: grid; grid-template-columns: repeat(3, 1fr); gap: 7px; }
  .cc-util {
    display: flex; align-items: center; justify-content: center; gap: 5px;
    background: var(--surface-2); border: 1px solid var(--line);
    border-radius: 7px; padding: 8px 6px;
    font-size: 11.5px; font-weight: 600; color: var(--text);
  }
  .cc-util:hover { background: #262630; }
  .cc-util.danger { color: #f87171; }
  .cc-util svg { width: 13px; height: 13px; }
  .cc-handle {
    width: 34px; height: 3px; border-radius: 2px;
    background: rgba(255,255,255,0.2); margin: 9px auto 0;
  }

  /* MODALS (Settings & Slot Picker) */
  .modal-bg {
    position: fixed; inset: 0; z-index: 40;
    background: rgba(0,0,0,0.68);
    display: none; align-items: flex-end; justify-content: center;
  }
  .modal-bg.open { display: flex; }
  .modal {
    width: 100%; max-height: 86%; overflow-y: auto;
    background: #131317; border-top: 1px solid var(--line-strong);
    border-radius: 14px 14px 0 0; padding: 14px;
  }
  .modal-hdr {
    display: flex; align-items: center; justify-content: space-between;
    margin-bottom: 12px;
  }
  .modal-hdr b { font-size: 14px; font-weight: 700; }

  .pref-group { margin-bottom: 12px; padding-bottom: 11px; border-bottom: 1px solid var(--line); }
  .pref-group:last-child { border-bottom: none; margin-bottom: 0; padding-bottom: 0; }
  .pref-lbl {
    display: flex; align-items: center; justify-content: space-between;
    font-size: 11.5px; font-weight: 600; color: var(--muted); margin-bottom: 7px;
  }
  .chip-row { display: flex; flex-wrap: wrap; gap: 6px; }
  .chip {
    background: var(--surface-2); border: 1px solid var(--line);
    border-radius: 6px; padding: 5px 10px;
    font-size: 11.5px; font-weight: 600; color: var(--muted);
  }
  .chip.active { background: var(--accent); border-color: var(--accent); color: #fff; }
  .swatch-row { display: flex; gap: 9px; align-items: center; }
  .swatch {
    width: 24px; height: 24px; border-radius: 6px;
    border: 2px solid transparent; cursor: pointer;
  }
  .swatch.active { border-color: #ffffff; }

  /* Slot Picker Tabs */
  .seg-tabs {
    display: grid; grid-template-columns: 1fr 1fr; gap: 6px;
    background: var(--surface); border: 1px solid var(--line);
    border-radius: 8px; padding: 3px; margin-bottom: 10px;
  }
  .seg-tab {
    padding: 6px; border-radius: 6px; font-size: 12px; font-weight: 600; color: var(--muted);
  }
  .seg-tab.active { background: var(--surface-2); color: #fff; }
  .pick-list { display: flex; flex-direction: column; max-height: 260px; overflow-y: auto; }
  .pick-item {
    display: flex; align-items: center; gap: 10px;
    padding: 8px 4px; border-bottom: 1px solid var(--line); text-align: left;
  }
  .pick-item:last-child { border-bottom: none; }
  .pick-item:hover { background: rgba(255,255,255,0.03); }
  .pick-ico {
    width: 30px; height: 30px; border-radius: 7px;
    background: var(--surface-2); border: 1px solid var(--line);
    display: flex; align-items: center; justify-content: center;
  }
  .pick-ico svg { width: 15px; height: 15px; }
  .pick-name { font-size: 12.5px; font-weight: 600; color: var(--text); }
  .pick-sub { font-size: 10.5px; color: var(--dim); }

  /* Toast */
  .toast {
    position: fixed; left: 50%; bottom: 62px; z-index: 60;
    transform: translate(-50%, 10px); opacity: 0; pointer-events: none;
    background: #18181f; border: 1px solid var(--line-strong);
    color: #fff; font-size: 12px; font-weight: 600;
    padding: 7px 13px; border-radius: 7px; white-space: nowrap;
    transition: opacity 0.16s, transform 0.16s;
  }
  .toast.show { opacity: 1; transform: translate(-50%, 0); }

  /* Spotlight Dropdown */
  .spot-wrap { position: relative; margin-bottom: 14px; }
  .spot-wrap .home-search { margin-bottom: 0; }
  .spot-drop {
    display: none; position: absolute; left: 0; right: 0; top: calc(100% + 4px); z-index: 25;
    background: #171920; border: 1px solid var(--line-strong);
    border-radius: 9px; max-height: 230px; overflow-y: auto;
  }
  .spot-drop.open { display: block; }
  .spot-item {
    width: 100%; display: flex; align-items: center; justify-content: space-between; gap: 8px;
    padding: 8px 10px; border-bottom: 1px solid var(--line); text-align: left;
  }
  .spot-item:last-child { border-bottom: none; }
  .spot-item:hover { background: var(--surface-2); }
  .spot-title { font-size: 12px; font-weight: 600; color: var(--text); }
  .spot-tag {
    font-size: 9.5px; font-weight: 700; text-transform: uppercase; letter-spacing: 0.04em;
    color: var(--accent); background: rgba(255,255,255,0.05); border: 1px solid var(--line);
    padding: 2px 6px; border-radius: 4px; flex-shrink: 0;
  }

)HTML";
const wchar_t* kHomeHtml_5 = LR"HTML(  /* Scenario Profiles in Control Center */
  .prof-row { display: grid; grid-template-columns: repeat(3, 1fr); gap: 6px; margin-bottom: 9px; }
  .prof-btn {
    display: flex; flex-direction: column; align-items: center; gap: 3px;
    background: var(--surface); border: 1px solid var(--line);
    border-radius: 8px; padding: 7px 4px;
    font-size: 10.5px; font-weight: 600; color: var(--text);
  }
  .prof-btn:hover { background: var(--surface-2); border-color: var(--accent); }
  .prof-btn svg { width: 14px; height: 14px; color: var(--accent); }

  /* Garage Category Pills & Star Fav */
  .cat-bar {
    display: flex; gap: 5px; overflow-x: auto; padding-bottom: 4px;
    scrollbar-width: none;
  }
  .cat-bar::-webkit-scrollbar { display: none; }
  .cat-pill {
    flex-shrink: 0; background: var(--surface); border: 1px solid var(--line);
    border-radius: 6px; padding: 4px 9px; font-size: 11px; font-weight: 600; color: var(--muted);
  }
  .cat-pill.active { background: var(--garage-accent); border-color: var(--garage-accent); color: #111217; }
  .star-btn {
    width: 26px; height: 26px; border-radius: 5px;
    background: var(--surface); border: 1px solid var(--line);
    display: flex; align-items: center; justify-content: center; color: var(--dim);
  }
  .star-btn.fav { color: #f59e0b; border-color: rgba(245,158,11,0.45); }
  .star-btn svg { width: 13px; height: 13px; }

  /* Map +Save Bookmark & World Freeze */
  .hdr-act-btn {
    font-size: 10.5px; font-weight: 600; color: var(--app-c, var(--accent));
    background: rgba(255,255,255,0.04); border: 1px solid var(--line);
    padding: 3px 8px; border-radius: 5px;
  }
  .hdr-act-btn.active { background: var(--app-c, var(--accent)); color: #111217; border-color: var(--app-c, var(--accent)); }

  /* VICE CARPLAY FULL-BLEED LANDSCAPE VIEW */
  .carplay-view {
    position: fixed; inset: 0; z-index: 20;
    background: #111217; color: #f4f5f8;
    display: none; flex-direction: column;
    padding: 8px 10px 6px; box-sizing: border-box; overflow: hidden;
  }
  .carplay-view.active { display: flex; }
  .cp-main {
    flex: 1; display: grid; grid-template-columns: minmax(0, 1.02fr) minmax(0, 1fr); gap: 8px;
    min-height: 0; min-width: 0; overflow: hidden;
  }
  .cp-left { display: flex; flex-direction: column; gap: 6px; min-width: 0; min-height: 0; overflow: hidden; }
  .cp-gauge {
    background: #1c1e26; border: 1px solid var(--line);
    border-radius: 10px; padding: 8px 10px; flex-shrink: 0;
  }
  .cp-spd-row { display: flex; align-items: baseline; justify-content: space-between; }
  .cp-spd { font-size: 36px; font-weight: 800; letter-spacing: -0.04em; line-height: 0.95; color: #f4f5f8; font-variant-numeric: tabular-nums; }
  .cp-unit { font-size: 10.5px; font-weight: 700; letter-spacing: 0.08em; color: var(--muted); }
  .cp-rpm { display: grid; grid-template-columns: repeat(16, 1fr); gap: 3px; margin-top: 6px; height: 7px; }
  .cp-rpm span { background: #2a2d38; border-radius: 2px; transition: background-color 0.08s ease-out; }
  .cp-rpm span.on { background: #10b981; }
  .cp-rpm span.warn { background: #f59e0b; }
  .cp-metrics { display: grid; grid-template-columns: repeat(5, 1fr); gap: 4px; margin-top: 6px; }
  .cp-m.click { cursor: pointer; transition: background 0.12s; }
  .cp-m.click:hover { background: rgba(255,255,255,0.08); }
  .cp-opac { display: inline-flex; align-items: center; gap: 4px; background: #1c1e26; border: 1px solid var(--line); border-radius: 7px; padding: 2px 4px; }
  .cp-opac button { background: transparent; border: 0; color: #f4f5f8; font-size: 13px; font-weight: 700; width: 20px; height: 20px; border-radius: 5px; cursor: pointer; display: grid; place-items: center; padding: 0; }
  .cp-opac button:hover { background: rgba(255,255,255,0.12); }
  .cp-opac span { font-size: 10px; font-weight: 700; color: #d4d7e0; min-width: 28px; text-align: center; font-variant-numeric: tabular-nums; }
  .cp-m { background: #14161e; border: 1px solid rgba(255,255,255,0.07); border-radius: 6px; padding: 4px 3px; text-align: center; }
  .cp-m b { display: block; font-size: 11.5px; font-weight: 700; color: #f4f5f8; font-variant-numeric: tabular-nums; line-height: 1.1; }
  .cp-m span { display: block; font-size: 8.5px; color: #8c92a4; letter-spacing: 0.2px; margin-top: 1px; text-transform: uppercase; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .btn-row-3 { display: grid; grid-template-columns: repeat(3, 1fr); gap: 6px; margin-top: 6px; }
  .act-btn.sm { padding: 7px 6px; font-size: 11px; gap: 5px; justify-content: center; }
  .act-btn.sm svg { width: 13px; height: 13px; }
  .cp-rpm span.red { background: #ef4444; }
  .cp-media {
    background: #1c1e26; border: 1px solid var(--line);
    border-radius: 10px; padding: 7px 9px; flex: 1; min-height: 0;
    display: flex; flex-direction: column; justify-content: space-between; gap: 6px; overflow: hidden;
  }
  .cp-media-top { display: flex; align-items: center; gap: 8px; min-width: 0; }
  .cp-art { width: 32px; height: 32px; border-radius: 6px; overflow: hidden; background: #111217; border: 1px solid var(--line); flex-shrink: 0; }
  .cp-art img { width: 100%; height: 100%; object-fit: cover; }
  .cp-ctrls { display: grid; grid-template-columns: repeat(3, 1fr); gap: 5px; flex-shrink: 0; }
)HTML";
const wchar_t* kHomeHtml_6 = LR"HTML(  .cp-mbtn {
    height: 27px; border-radius: 6px; background: #262934; border: 1px solid var(--line);
    display: flex; align-items: center; justify-content: center; color: #f4f5f8;
  }
  .cp-mbtn:hover { background: #303442; }
  .cp-mbtn svg { width: 14px; height: 14px; }
  .cp-right { display: grid; grid-template-columns: minmax(0, 1fr) minmax(0, 1fr); grid-template-rows: auto minmax(0, 1fr) minmax(0, 1fr); gap: 6px; min-width: 0; min-height: 0; overflow: hidden; }
  .cp-tile {
    background: #1c1e26; border: 1px solid var(--line);
    border-radius: 9px; padding: 6px 8px; text-align: left;
    display: flex; flex-direction: column; justify-content: space-between;
    min-width: 0; min-height: 0; overflow: hidden; box-sizing: border-box;
  }
  .cp-tile:hover { background: #242731; border-color: var(--accent); }
  .cp-tile svg { width: 15px; height: 15px; color: #f4f5f8; flex-shrink: 0; }
  .cp-tile-t { font-size: 11.5px; font-weight: 700; color: #f4f5f8; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; line-height: 1.15; }
  .cp-tile-s { font-size: 9.5px; color: var(--dim); margin-top: 1px; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; line-height: 1.15; }
  .cp-modes {
    grid-column: 1 / -1;
    display: grid; grid-template-columns: repeat(3, minmax(0, 1fr)); gap: 3px;
    background: rgba(255,255,255,0.04); border: 1px solid rgba(255,255,255,0.08);
    border-radius: 9px; padding: 3px; box-sizing: border-box; min-width: 0;
  }
  .cp-mchip {
    min-width: 0; border: 0; border-radius: 6px; padding: 4px 3px;
    background: transparent; color: rgba(226,232,240,0.78);
    font: 600 10px/1.1 system-ui, -apple-system, sans-serif; cursor: pointer;
    transition: background-color 0.12s, border-color 0.12s, color 0.12s; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; text-align: center;
  }
  .cp-mchip.active {
    background: linear-gradient(135deg, rgba(56,189,248,0.32), rgba(255,46,147,0.28));
    color: #fff; box-shadow: inset 0 0 0 1px rgba(56,189,248,0.55);
  }
  .cp-mchip.qact {
    padding: 4px 3px; background: rgba(255,255,255,0.06); color: #cbd5e1;
  }
  .cp-mchip.qact:hover { background: rgba(56,189,248,0.22); color: #fff; }
  .cp-foot {
    display: flex; align-items: center; justify-content: space-between;
    padding-top: 6px; margin-top: 6px; border-top: 1px solid var(--line);
    font-size: 10.5px; color: var(--muted); flex-shrink: 0;
  }
  .cp-veh { font-weight: 700; color: #f4f5f8; letter-spacing: 0.04em; text-transform: uppercase; min-width: 0; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; max-width: 44%; }
  .cp-exit {
    font-size: 10.5px; font-weight: 600; color: #f4f5f8;
    background: #242731; border: 1px solid var(--line-strong);
    padding: 3px 9px; border-radius: 5px;
  }
  .cp-exit:hover { border-color: var(--accent); }

</style>
</head>
<body>
  <div class="wp-bg" id="wpBg"></div>
  <div class="wp-scrim" id="wpScrim"></div>

  <div class="shell" id="shell">
    <div class="pages">

      <!-- TAB 1: HOME -->
      <div id="tab-home" class="page active">
        <div class="home-top">
          <div class="os-tag"><span class="os-dot"></span><span>KastCity OS</span></div>
          <button class="cc-trigger" onclick="toggleCC(true)" title="Denetim Merkezi">
            <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><line x1="4" y1="7" x2="20" y2="7"/><circle cx="9" cy="7" r="2" fill="currentColor"/><line x1="4" y1="17" x2="20" y2="17"/><circle cx="15" cy="17" r="2" fill="currentColor"/></svg>
            <span>Denetim</span>
          </button>
        </div>

        <div class="home-clock-block">
          <div class="home-clock" id="homeClock">12:00</div>
          <div class="home-sub">
            <span id="homeWeatherLbl">Normal Hava</span>
            <span class="home-sub-sep">/</span>
            <span id="homeWantedLbl">Aranma Yok</span>
          </div>
        </div>

        <!-- Compact Now-Playing Widget (only visible when web media tab active) -->
        <div id="npCard" class="np-card" onclick="msg('returnweb')">
          <div class="np-art">
            <img id="npArtImg" src="__VICEBADGE__" alt="">
          </div>
          <div class="np-info">
            <div class="np-title" id="npTitle">Medya</div>
            <div class="np-artist" id="npArtist">Arka planda aktif</div>
          </div>
          <div class="np-right" onclick="event.stopPropagation()">
            <div class="eq paused" id="npEq"><i></i><i></i><i></i><i></i></div>
            <button class="np-btn" id="npPlayBtn" onclick="msg('toggleplay')" title="Oynat / Duraklat">
              <svg viewBox="0 0 24 24" fill="currentColor"><polygon points="6,4 20,12 6,20"/></svg>
            </button>
            <button class="np-btn" onclick="msg('nexttrack')" title="Sonraki">
              <svg viewBox="0 0 24 24" fill="currentColor"><polygon points="4,5 15,12 4,19"/><rect x="17" y="5" width="3" height="14"/></svg>
            </button>
          </div>
          <div class="np-prog" id="npProg"></div>
        </div>

        <div class="spot-wrap">
          <div class="home-search">
)HTML";
const wchar_t* kHomeHtml_7 = LR"HTML(            <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><circle cx="11" cy="11" r="7"/><line x1="20" y1="20" x2="16.2" y2="16.2"/></svg>
            <input id="homeUrl" type="text" placeholder="Araç, konum, hile veya URL ara..." autocomplete="off" oninput="onSpotlightInput(this.value)" onkeydown="if(event.key==='Enter') goHomeUrl()">
            <button class="go-btn" onclick="goHomeUrl()">Git</button>
          </div>
          <div id="spotDrop" class="spot-drop"></div>
        </div>

        <div class="sec-hdr">
          <span class="sec-lbl">Uygulamalar</span>
          <button class="edit-btn" id="editSlotsBtn" onclick="toggleEditMode()">
            <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M12 20h9"/><path d="M16.5 3.5a2.1 2.1 0 0 1 3 3L7 19l-4 1 1-4Z"/></svg>
            <span id="editSlotsTxt">Düzenle</span>
          </button>
        </div>
        <div class="app-grid" id="appGrid"></div>
        <div class="pinned-box" id="pinnedCheats">
          <div class="pinned-hdr">
            <span class="sec-lbl" style="text-shadow:none">Hızlı Kontrol</span>
            <button class="pinned-unpin" onclick="setPinCheats(false)" title="Ana ekrandan kaldır">
              <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2"><line x1="6" y1="6" x2="18" y2="18"/><line x1="18" y1="6" x2="6" y2="18"/></svg>
              <span>Kaldır</span>
            </button>
          </div>
          <div class="pinned-grid">
            <button class="p-tile" id="pbtn-god" onclick="msg('god')"><span class="p-name">Ölümsüzlük</span><span class="p-st" id="pst-god">Kapalı</span></button>
            <button class="p-tile" id="pbtn-neverwanted" onclick="msg('neverwanted')"><span class="p-name">Asla Aranma</span><span class="p-st" id="pst-neverwanted">Kapalı</span></button>
            <button class="p-tile" id="pbtn-stamina" onclick="msg('stamina')"><span class="p-name">Kondisyon</span><span class="p-st" id="pst-stamina">Kapalı</span></button>
            <button class="p-tile" id="pbtn-noragdoll" onclick="msg('noragdoll')"><span class="p-name">Düşme Kor.</span><span class="p-st" id="pst-noragdoll">Kapalı</span></button>
            <button class="p-tile" id="pbtn-wanted" onclick="msg('wanted')"><span class="p-name">Aranma Sıfırla</span><span class="p-st" id="pst-wanted">Temiz</span></button>
            <button class="p-tile" id="pbtn-repair" onclick="msg('repair')"><span class="p-name">Aracı Tamir</span><span class="p-st" id="pst-repair">Yok</span></button>
          </div>
        </div>
      </div>

      <!-- TAB 2: GARAGE -->
      <div id="tab-garage" class="page sub-app">
        <div class="app-bar">
          <div class="app-bar-left">
            <div class="app-bar-ico">
              <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><path d="M5 14l1.5-4.5A2 2 0 0 1 8.4 8h7.2a2 2 0 0 1 1.9 1.5L19 14"/><rect x="3" y="14" width="18" height="5" rx="1.5"/><circle cx="7.5" cy="16.5" r="1"/><circle cx="16.5" cy="16.5" r="1"/></svg>
            </div>
            <div class="app-bar-title">Garaj</div>
          </div>
          <div class="app-bar-meta" id="lastCarLbl">Araç Yok</div>
        </div>

        <div class="app-body">
          <div class="btn-row">
            <button class="act-btn primary" onclick="msg('bringcar')">
              <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M12 2v14"/><polyline points="7 11 12 16 17 11"/><path d="M4 20h16"/></svg>
              <span>Aracımı Çağır</span>
            </button>
            <button class="act-btn" onclick="msg('repair')">
              <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><path d="M14.7 6.3a4 4 0 0 0-5.4 5.4L4 17l3 3 5.3-5.3a4 4 0 0 0 5.4-5.4l-2.2 2.2-2-2 2.2-2.2z"/></svg>
              <span>Tamir Et</span>
            </button>
          </div>
          <div class="btn-row-3">
            <button class="act-btn sm" onclick="msg('flipcar')">
              <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><polyline points="1 4 1 10 7 10"/><path d="M3.51 15a9 9 0 1 0 2.13-9.36L1 10"/></svg>
              <span>Düzelt</span>
            </button>
            <button class="act-btn sm" onclick="msg('cleancar')">
              <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M12 2.69l5.66 5.66a8 8 0 1 1-11.31 0z"/></svg>
              <span>Yıka</span>
            </button>
            <button class="act-btn sm" id="btnVehGod" onclick="msg('vehgod')">
              <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M12 22s8-4 8-10V5l-8-3-8 3v7c0 6 8 10 8 10z"/></svg>
              <span>Hasar Kor.</span>
            </button>
          </div>

          <div class="inline-form">
            <input id="saveCarName" class="field" type="text" placeholder="Araç adı..." autocomplete="off">
            <button class="field-btn" onclick="saveCurCar()">Kaydet</button>
          </div>

)HTML";
const wchar_t* kHomeHtml_8 = LR"HTML(          <div>
            <div class="list-hdr"><span>Kayıtlı Araçlarım</span><span id="savedCount">0</span></div>
            <div id="savedList" class="flat-list"><div class="empty-row">Henüz kayıtlı araç yok.</div></div>
          </div>

          <div>
            <div class="list-hdr"><span>Katalog</span><span>Anında Çağır</span></div>
            <div class="cat-bar" id="vehCatBar" style="margin:7px 0 6px">
              <button class="cat-pill active" data-cat="" onclick="pickVehCat('')">Tümü</button>
              <button class="cat-pill" data-cat="__fav__" onclick="pickVehCat('__fav__')">Favoriler</button>
              <button class="cat-pill" data-cat="super" onclick="pickVehCat('super')">Super</button>
              <button class="cat-pill" data-cat="sport" onclick="pickVehCat('sport')">Spor</button>
              <button class="cat-pill" data-cat="classic" onclick="pickVehCat('classic')">Klasik</button>
              <button class="cat-pill" data-cat="motor" onclick="pickVehCat('motor')">Motor</button>
              <button class="cat-pill" data-cat="heli" onclick="pickVehCat('heli')">Helikopter</button>
            </div>
            <div style="margin:4px 0 4px">
              <input id="vehQuery" class="field" style="width:100%" type="text" placeholder="Model veya kategori ara..." oninput="onVehSearch()" autocomplete="off">
            </div>
            <div id="vehResults" class="flat-list"><div class="empty-row">Katalog yükleniyor...</div></div>
          </div>
        </div>
      </div>

      <!-- TAB 3: MAP / GPS -->
      <div id="tab-map" class="page sub-app">
        <div class="app-bar">
          <div class="app-bar-left">
            <div class="app-bar-ico">
              <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><path d="M12 21s-6.5-5.8-6.5-11A6.5 6.5 0 1 1 18.5 10c0 5.2-6.5 11-6.5 11z"/><circle cx="12" cy="10" r="2.3"/></svg>
            </div>
            <div class="app-bar-title">Harita &amp; GPS</div>
          </div>
          <div class="app-bar-meta">Navigasyon</div>
        </div>

        <div class="app-body">
          <div class="btn-row">
            <button class="act-btn primary" onclick="msg('waypoint')">
              <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><polygon points="3 11 22 2 13 21 11 13 3 11"/></svg>
              <span>İşarete Işınlan</span>
            </button>
            <button class="act-btn" onclick="msg('undo')">
              <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><polyline points="9 14 4 9 9 4"/><path d="M20 20v-7a4 4 0 0 0-4-4H4"/></svg>
              <span>Geri Al</span>
            </button>
          </div>

          <div>
            <div class="list-hdr"><span>Kayıtlı Yer İmlerim (<span id="bmCount">0</span>)</span><button class="hdr-act-btn" onclick="toggleBmForm()">+ Konumu Kaydet</button></div>
            <div id="bmSaveRow" class="inline-form" style="display:none;margin:7px 0 4px">
              <input id="bmNameInput" class="field" type="text" placeholder="Konum adı..." autocomplete="off" onkeydown="if(event.key==='Enter') saveCurBm()">
              <button class="field-btn" onclick="saveCurBm()">Kaydet</button>
            </div>
            <div id="bmList" class="flat-list"><div class="empty-row">Kayıtlı konum yok.</div></div>
          </div>

          <div>
            <div class="list-hdr"><span>Konum Ara</span><span>En yakından</span></div>
            <div style="margin:8px 0 4px">
              <input id="locQuery" class="field" style="width:100%" type="text" placeholder="Örn: Beach, Airport, Club..." oninput="onLocSearch()" autocomplete="off">
            </div>
            <div id="locResults" class="flat-list"><div class="empty-row">Konumlar yükleniyor...</div></div>
          </div>
        </div>
      </div>

      <!-- TAB 4: WORLD -->
      <div id="tab-world" class="page sub-app">
        <div class="app-bar">
          <div class="app-bar-left">
            <div class="app-bar-ico">
              <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><circle cx="12" cy="12" r="4.5"/><path d="M12 2v2.5M12 19.5V22M4.9 4.9l1.8 1.8M17.3 17.3l1.8 1.8M2 12h2.5M19.5 12H22M4.9 19.1l1.8-1.8M17.3 6.7l1.8-1.8"/></svg>
            </div>
            <div class="app-bar-title">Dünya &amp; Hava</div>
          </div>
          <div class="app-bar-meta" id="worldWeatherBadge">Normal</div>
        </div>

        <div class="app-body">
          <div class="clock-panel">
            <div class="clock-panel-top">
              <div>
                <div style="font-size:11px;font-weight:700;letter-spacing:.07em;text-transform:uppercase;color:var(--muted)">Oyun Saati</div>
                <button class="hdr-act-btn" id="btn-freezetime" style="margin-top:5px" onclick="msg('freezetime')">Saati Dondur</button>
              </div>
              <span class="world-time" id="worldClock">12:00</span>
            </div>
            <input id="hourSlider" class="range-sl" type="range" min="0" max="23" value="12" oninput="onHourSlide(this.value)">
)HTML";
const wchar_t* kHomeHtml_9 = LR"HTML(            <div class="preset-row">
              <button class="preset-btn" onclick="setHour(7)">
                <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><path d="M12 3v4M5.6 8.6l2.8 2.8M18.4 8.6l-2.8 2.8M3 17h18M7 17a5 5 0 0 1 10 0"/></svg>
                <span>07:00</span>
              </button>
              <button class="preset-btn" onclick="setHour(12)">
                <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><circle cx="12" cy="12" r="4"/><path d="M12 2v2M12 20v2M4.9 4.9l1.4 1.4M17.7 17.7l1.4 1.4M2 12h2M20 12h2M4.9 19.1l1.4-1.4M17.7 6.3l1.4-1.4"/></svg>
                <span>12:00</span>
              </button>
              <button class="preset-btn" onclick="setHour(19)">
                <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><path d="M12 10V6M5.6 11.6l2.2 2.2M18.4 11.6l-2.2 2.2M3 18h18M7 18a5 5 0 0 1 10 0"/></svg>
                <span>19:00</span>
              </button>
              <button class="preset-btn" onclick="setHour(0)">
                <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><path d="M21 12.8A9 9 0 1 1 11.2 3a7 7 0 0 0 9.8 9.8z"/></svg>
                <span>00:00</span>
              </button>
            </div>
          </div>

          <div>
            <div class="list-hdr" style="margin-bottom:8px"><span>Hava Durumu</span><span>Seçim</span></div>
            <div class="weather-grid" id="weatherGrid">
              <button class="w-card" data-w="am_sunny" onclick="pickWeather('am_sunny')">
                <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><circle cx="12" cy="12" r="4.5"/><path d="M12 2v2M12 20v2M4.9 4.9l1.4 1.4M17.7 17.7l1.4 1.4M2 12h2M20 12h2M4.9 19.1l1.4-1.4M17.7 6.3l1.4-1.4"/></svg>
                <div><div class="w-name">Güneşli</div><div class="w-sub">Parlak güneş</div></div>
                <span class="w-dot"></span>
              </button>
              <button class="w-card" data-w="am_clear" onclick="pickWeather('am_clear')">
                <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><circle cx="12" cy="12" r="5"/></svg>
                <div><div class="w-name">Açık</div><div class="w-sub">Berrak gökyüzü</div></div>
                <span class="w-dot"></span>
              </button>
              <button class="w-card" data-w="am_clouds" onclick="pickWeather('am_clouds')">
                <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><path d="M17.5 19H7a4.5 4.5 0 0 1-.5-8.97A6 6 0 0 1 18 11a4 4 0 0 1-.5 8z"/></svg>
                <div><div class="w-name">Bulutlu</div><div class="w-sub">Parçalı bulut</div></div>
                <span class="w-dot"></span>
              </button>
              <button class="w-card" data-w="am_fog" onclick="pickWeather('am_fog')">
                <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><line x1="3" y1="9" x2="21" y2="9"/><line x1="5" y1="14" x2="19" y2="14"/><line x1="3" y1="19" x2="17" y2="19"/></svg>
                <div><div class="w-name">Sisli</div><div class="w-sub">Yoğun sis</div></div>
                <span class="w-dot"></span>
              </button>
              <button class="w-card" data-w="am_rain" onclick="pickWeather('am_rain')">
                <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><path d="M16 14H7a4 4 0 0 1-.4-7.98A5.5 5.5 0 0 1 17 7a3.5 3.5 0 0 1-1 7z"/><line x1="8" y1="17" x2="7" y2="21"/><line x1="12" y1="17" x2="11" y2="21"/><line x1="16" y1="17" x2="15" y2="21"/></svg>
                <div><div class="w-name">Yağmurlu</div><div class="w-sub">Orta yağış</div></div>
                <span class="w-dot"></span>
              </button>
              <button class="w-card" data-w="am_heavyrain" onclick="pickWeather('am_heavyrain')">
                <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><path d="M16 13H7a4 4 0 0 1-.4-7.98A5.5 5.5 0 0 1 17 6a3.5 3.5 0 0 1-1 7z"/><line x1="7" y1="16" x2="5" y2="21"/><line x1="11" y1="16" x2="9" y2="21"/><line x1="15" y1="16" x2="13" y2="21"/><line x1="19" y1="16" x2="17" y2="21"/></svg>
                <div><div class="w-name">Sağanak</div><div class="w-sub">Şiddetli yağış</div></div>
                <span class="w-dot"></span>
              </button>
              <button class="w-card" data-w="am_thunder_storm" onclick="pickWeather('am_thunder_storm')">
                <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><polygon points="13 2 4 14 11 14 10 22 20 10 13 10 13 2"/></svg>
                <div><div class="w-name">Fırtına</div><div class="w-sub">Şimşekli fırtına</div></div>
                <span class="w-dot"></span>
              </button>
              <button class="w-card active" data-w="normal" onclick="pickWeather('normal')">
                <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><polyline points="23 4 23 10 17 10"/><path d="M20.5 15a9 9 0 1 1-2.1-9.4L23 10"/></svg>
)HTML";
const wchar_t* kHomeHtml_10 = LR"HTML(                <div><div class="w-name">Normal</div><div class="w-sub">Doğal döngü</div></div>
                <span class="w-dot"></span>
              </button>
            </div>
          </div>
        </div>
      </div>

    </div>

    <!-- FIXED 4-TAB DOCK -->
    <nav class="dock">
      <button class="dock-btn active" id="tb-home" data-tab="home" onclick="switchTab('home')">
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><path d="M3 10.5L12 3l9 7.5V20a1 1 0 0 1-1 1h-5.5v-6h-5v6H4a1 1 0 0 1-1-1z"/></svg>
        <span>Ana</span>
      </button>
      <button class="dock-btn" id="tb-garage" data-tab="garage" onclick="switchTab('garage')">
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><path d="M5 14l1.5-4.5A2 2 0 0 1 8.4 8h7.2a2 2 0 0 1 1.9 1.5L19 14"/><rect x="3" y="14" width="18" height="5" rx="1.5"/><circle cx="7.5" cy="16.5" r="1"/><circle cx="16.5" cy="16.5" r="1"/></svg>
        <span>Garaj</span>
      </button>
      <button class="dock-btn" id="tb-map" data-tab="map" onclick="switchTab('map')">
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><path d="M12 21s-6.5-5.8-6.5-11A6.5 6.5 0 1 1 18.5 10c0 5.2-6.5 11-6.5 11z"/><circle cx="12" cy="10" r="2.3"/></svg>
        <span>Harita</span>
      </button>
      <button class="dock-btn" id="tb-world" data-tab="world" onclick="switchTab('world')">
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><circle cx="12" cy="12" r="4.5"/><path d="M12 2v2.5M12 19.5V22M4.9 4.9l1.8 1.8M17.3 17.3l1.8 1.8M2 12h2.5M19.5 12H22M4.9 19.1l1.8-1.8M17.3 6.7l1.8-1.8"/></svg>
        <span>Dünya</span>
      </button>
    </nav>
  </div>

  <!-- PULL-DOWN CONTROL CENTER -->
  <div id="ccBackdrop" class="cc-backdrop" onclick="toggleCC(false)"></div>
  <div id="ccSheet" class="cc-sheet">
    <div class="cc-hdr">
      <span class="cc-title">Denetim Merkezi</span>
      <div class="cc-hdr-acts">
        <button class="pin-btn" id="ccPinBtn" onclick="setPinCheats(!theme.pinCheats)" title="Hileleri ana ekrana sabitle">
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M12 17v5"/><path d="M9 10.76a2 2 0 0 1-1.11 1.79l-1.78.9A2 2 0 0 0 5 15.24V16h14v-.76a2 2 0 0 0-1.11-1.79l-1.78-.9A2 2 0 0 1 15 10.76V6h1V4H8v2h1z"/></svg>
          <span id="ccPinTxt">Sabitle</span>
        </button>
        <button class="icon-x" onclick="toggleCC(false)">
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2"><line x1="6" y1="6" x2="18" y2="18"/><line x1="18" y1="6" x2="6" y2="18"/></svg>
        </button>
      </div>
    </div>

    <div class="prof-row">
      <button class="prof-btn" onclick="msg('profile:sunset')">
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><path d="M12 10V6M5.6 11.6l2.2 2.2M18.4 11.6l-2.2 2.2M3 18h18M7 18a5 5 0 0 1 10 0"/></svg>
        <span>Gün Batımı</span>
      </button>
      <button class="prof-btn" onclick="msg('profile:chaos')">
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><polygon points="13 2 4 14 11 14 10 22 20 10 13 10 13 2"/></svg>
        <span>Kaos Modu</span>
      </button>
      <button class="prof-btn" onclick="msg('profile:clean')">
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><polyline points="23 4 23 10 17 10"/><path d="M20.5 15a9 9 0 1 1-2.1-9.4L23 10"/></svg>
        <span>Temiz Başla</span>
      </button>
    </div>
    <div class="cc-grid">
      <button class="cc-tile" id="btn-god" onclick="msg('god')">
        <div class="cc-tile-top">
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><path d="M12 2l7 3.5v6c0 5-3.2 8.7-7 10.5-3.8-1.8-7-5.5-7-10.5v-6L12 2z"/></svg>
          <span class="cc-pill" id="st-god">Kapalı</span>
        </div>
        <div class="cc-name">Ölümsüzlük</div>
        <div class="cc-sub">Hasar almazsın</div>
      </button>
      <button class="cc-tile" id="btn-neverwanted" onclick="msg('neverwanted')">
        <div class="cc-tile-top">
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><circle cx="12" cy="12" r="9"/><line x1="5.6" y1="5.6" x2="18.4" y2="18.4"/></svg>
          <span class="cc-pill" id="st-neverwanted">Kapalı</span>
        </div>
        <div class="cc-name">Asla Aranma</div>
        <div class="cc-sub">Polis takibi kapalı</div>
      </button>
      <button class="cc-tile" id="btn-stamina" onclick="msg('stamina')">
        <div class="cc-tile-top">
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><polygon points="13 2 4 14 11 14 10 22 20 10 13 10 13 2"/></svg>
          <span class="cc-pill" id="st-stamina">Kapalı</span>
        </div>
        <div class="cc-name">Kondisyon</div>
        <div class="cc-sub">Sınırsız koşu</div>
      </button>
      <button class="cc-tile" id="btn-noragdoll" onclick="msg('noragdoll')">
        <div class="cc-tile-top">
)HTML";
const wchar_t* kHomeHtml_11 = LR"HTML(          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><circle cx="12" cy="5" r="2.2"/><path d="M12 8v7m-4-4l4-1 4 1m-3 4l-2 6m4-6l2 6"/></svg>
          <span class="cc-pill" id="st-noragdoll">Kapalı</span>
        </div>
        <div class="cc-name">Düşme Koruması</div>
        <div class="cc-sub">Dengede kal</div>
      </button>
      <button class="cc-tile" id="btn-wanted" onclick="msg('wanted')">
        <div class="cc-tile-top">
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><polygon points="12 2 15.1 8.3 22 9.3 17 14.1 18.2 21 12 17.7 5.8 21 7 14.1 2 9.3 8.9 8.3 12 2"/></svg>
          <span class="cc-pill" id="st-wanted">Temiz</span>
        </div>
        <div class="cc-name">Aranma Sıfırla</div>
        <div class="cc-sub">Yıldızları temizle</div>
      </button>
      <button class="cc-tile" id="btn-repair" onclick="msg('repair')">
        <div class="cc-tile-top">
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><path d="M14.7 6.3a4 4 0 0 0-5.4 5.4L4 17l3 3 5.3-5.3a4 4 0 0 0 5.4-5.4l-2.2 2.2-2-2 2.2-2.2z"/></svg>
          <span class="cc-pill" id="st-repair">Araç Yok</span>
        </div>
        <div class="cc-name">Aracı Tamir Et</div>
        <div class="cc-sub">Anında onar</div>
      </button>
    </div>

    <div class="cc-sliders">
      <div class="cc-vol" style="margin-bottom:0">
        <button onclick="msg('togglemute')" title="Sessize Al">
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><polygon points="11 5 6 9 2 9 2 15 6 15 11 19 11 5"/><path d="M15.5 8.5a5 5 0 0 1 0 7"/><path d="M19 5a9.5 9.5 0 0 1 0 14"/></svg>
        </button>
        <input id="ccVolSlider" class="range-sl" type="range" min="0" max="100" value="70" oninput="onVolSlide(this.value)">
        <span class="cc-vol-val" id="ccVolVal">70%</span>
      </div>
      <div class="cc-vol" style="margin-bottom:0">
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9" title="Parlaklık"><circle cx="12" cy="12" r="4"/><path d="M12 2v2M12 20v2M4.9 4.9l1.4 1.4M17.7 17.7l1.4 1.4M2 12h2M20 12h2M4.9 19.1l1.4-1.4M17.7 6.3l1.4-1.4"/></svg>
        <input id="ccBrightSlider" class="range-sl" type="range" min="40" max="100" value="100" oninput="onBrightSlide(this.value)">
        <span class="cc-vol-val" id="ccBrightVal">100%</span>
      </div>
      <div class="cc-vol" style="margin-bottom:0">
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9" title="Şeffaflık"><rect x="3" y="3" width="13" height="13" rx="2"/><rect x="8" y="8" width="13" height="13" rx="2" stroke-dasharray="3 2"/></svg>
        <input id="ccOpacSlider" class="range-sl" type="range" min="35" max="100" value="100" oninput="onOpacSlide(this.value)">
        <span class="cc-vol-val" id="ccOpacVal">100%</span>
      </div>
    </div>

    <div class="cc-foot" style="grid-template-columns:repeat(4,1fr)">
      <button class="cc-util" onclick="toggleCC(false); msg('carplay:1')">
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><path d="M5 14l1.5-4.5A2 2 0 0 1 8.4 8h7.2a2 2 0 0 1 1.9 1.5L19 14"/><rect x="3" y="14" width="18" height="5" rx="1.5"/></svg>
        <span>CarPlay</span>
      </button>
      <button class="cc-util" onclick="toggleCC(false); msg('mini')">
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><line x1="5" y1="12" x2="19" y2="12"/></svg>
        <span>Mini</span>
      </button>
      <button class="cc-util" onclick="toggleCC(false); toggleSettings(true)">
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><circle cx="12" cy="12" r="3"/><path d="M19.4 15a1.65 1.65 0 0 0 .33 1.82l.06.06a2 2 0 1 1-2.83 2.83l-.06-.06a1.65 1.65 0 0 0-1.82-.33 1.65 1.65 0 0 0-1 1.51V21a2 2 0 1 1-4 0v-.09a1.65 1.65 0 0 0-1-1.51 1.65 1.65 0 0 0-1.82.33l-.06.06a2 2 0 1 1-2.83-2.83l.06-.06a1.65 1.65 0 0 0 .33-1.82 1.65 1.65 0 0 0-1.51-1H3a2 2 0 1 1 0-4h.09a1.65 1.65 0 0 0 1.51-1 1.65 1.65 0 0 0-.33-1.82l-.06-.06a2 2 0 1 1 2.83-2.83l.06.06a1.65 1.65 0 0 0 1.82.33h.08a1.65 1.65 0 0 0 1-1.51V3a2 2 0 1 1 4 0v.09a1.65 1.65 0 0 0 1 1.51 1.65 1.65 0 0 0 1.82-.33l.06-.06a2 2 0 1 1 2.83 2.83l-.06.06a1.65 1.65 0 0 0-.33 1.82v.08a1.65 1.65 0 0 0 1.51 1H21a2 2 0 1 1 0 4h-.09a1.65 1.65 0 0 0-1.51 1z"/></svg>
        <span>Ayarlar</span>
      </button>
      <button class="cc-util danger" onclick="msg('close')">
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><line x1="6" y1="6" x2="18" y2="18"/><line x1="18" y1="6" x2="6" y2="18"/></svg>
        <span>Kapat</span>
      </button>
    </div>
    <div class="cc-handle"></div>
  </div>

  <!-- SLOT PICKER MODAL -->
  <div id="slotModal" class="modal-bg" onclick="if(event.target===this) closeSlotModal()">
    <div class="modal">
      <div class="modal-hdr">
        <b id="slotModalTitle">Kısayol Ekle</b>
        <button class="icon-x" onclick="closeSlotModal()">
)HTML";
const wchar_t* kHomeHtml_12 = LR"HTML(          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2"><line x1="6" y1="6" x2="18" y2="18"/><line x1="18" y1="6" x2="6" y2="18"/></svg>
        </button>
      </div>
      <div class="seg-tabs">
        <button class="seg-tab active" id="segCheat" onclick="switchSlotTab('cheat')">Hile / Mod</button>
        <button class="seg-tab" id="segUrl" onclick="switchSlotTab('url')">Özel Web URL</button>
      </div>
      <div id="slotTabCheat" class="pick-list"></div>
      <div id="slotTabUrl" style="display:none">
        <div style="display:flex;flex-direction:column;gap:8px">
          <input id="customTitle" class="field" type="text" placeholder="Başlık (örn: Kick, Spotify)" autocomplete="off">
          <input id="customUrl" class="field" type="text" placeholder="https://..." autocomplete="off">
          <button class="act-btn primary" style="background:var(--accent);border-color:var(--accent);color:#fff" onclick="saveCustomUrlSlot()">Kısayolu Kaydet</button>
        </div>
      </div>
    </div>
  </div>


  <!-- VICE CARPLAY (LANDSCAPE COCKPIT) -->
  <div id="carplayView" class="carplay-view">
    <div class="cp-main">
      <div class="cp-left">
        <div class="cp-gauge">
          <div class="cp-spd-row">
            <span class="cp-spd" id="cpSpeed">0</span>
            <span class="cp-unit">KM/H</span>
          </div>
          <div class="cp-rpm" id="cpRpm">
            <span></span><span></span><span></span><span></span><span></span><span></span><span></span><span></span>
            <span></span><span></span><span></span><span></span><span></span><span></span><span></span><span></span>
          </div>
          <div class="cp-metrics">
            <div class="cp-m"><b id="cpGear">N</b><span>Vites</span></div>
            <div class="cp-m"><b id="cpHp">100%</b><span>Sağlık</span></div>
            <div class="cp-m click" onclick="msg('refuel')" title="Tıkla: Depoyu Doldur"><b id="cpFuel">—</b><span>Yakıt</span></div>
            <div class="cp-m"><b id="cpZero">0.0s</b><span>0–100</span></div>
            <div class="cp-m"><b id="cpMax">0</b><span>Maks</span></div>
          </div>
        </div>
        <div class="cp-media">
          <div class="cp-media-top">
            <div class="cp-art"><img id="cpArtImg" src="__VICEBADGE__" alt=""></div>
            <div class="np-info">
              <div class="np-title" id="cpTitle">Vice Audio</div>
              <div class="np-artist" id="cpArtist">Medya hazır</div>
            </div>
            <div class="eq paused" id="cpEq"><i></i><i></i><i></i><i></i></div>
          </div>
          <div class="cp-ctrls">
            <button class="cp-mbtn" onclick="msg('prevtrack')"><svg viewBox="0 0 24 24" fill="currentColor"><rect x="4" y="5" width="3" height="14"/><polygon points="20,5 9,12 20,19"/></svg></button>
            <button class="cp-mbtn" id="cpPlayBtn" onclick="msg('toggleplay')"><svg viewBox="0 0 24 24" fill="currentColor"><polygon points="6,4 20,12 6,20"/></svg></button>
            <button class="cp-mbtn" onclick="msg('nexttrack')"><svg viewBox="0 0 24 24" fill="currentColor"><polygon points="4,5 15,12 4,19"/><rect x="17" y="5" width="3" height="14"/></svg></button>
          </div>
        </div>
      </div>
      <div class="cp-right">
        <div class="cp-modes">
          <button class="cp-mchip active" id="dm-0" onclick="setDriveMode(0)">Konfor</button>
          <button class="cp-mchip" id="dm-1" onclick="setDriveMode(1)">Spor</button>
          <button class="cp-mchip" id="dm-2" onclick="setDriveMode(2)">Hyper</button>
          <button class="cp-mchip qact" onclick="msg('cleancar')" title="Aracı Yıka">Yıka</button>
          <button class="cp-mchip qact" onclick="msg('flipcar')" title="Aracı Düzelt">Düzelt</button>
          <button class="cp-mchip qact" onclick="msg('valet')" title="Vale Çağır">Vale</button>
        </div>
        <button class="cp-tile" onclick="msg('repair')">
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><path d="M14.7 6.3a4 4 0 0 0-5.4 5.4L4 17l3 3 5.3-5.3a4 4 0 0 0 5.4-5.4l-2.2 2.2-2-2 2.2-2.2z"/></svg>
          <div><div class="cp-tile-t">Aracı Tamir Et</div><div class="cp-tile-s">Gövde ve motor</div></div>
        </button>
        <button class="cp-tile" onclick="msg('vehboost')">
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><polygon points="13 2 4 14 11 14 10 22 20 10 13 10 13 2"/></svg>
          <div><div class="cp-tile-t">Anlık Boost</div><div class="cp-tile-s">İleri hızlan</div></div>
        </button>
        <button class="cp-tile" onclick="msg('cleartraffic')">
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><polyline points="3 6 5 6 21 6"/><path d="M19 6l-1 14a2 2 0 0 1-2 2H8a2 2 0 0 1-2-2L5 6"/></svg>
          <div><div class="cp-tile-t">Trafiği Temizle</div><div class="cp-tile-s">Yolu boşalt</div></div>
        </button>
        <button class="cp-tile" onclick="msg('waypoint')">
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><polygon points="3 11 22 2 13 21 11 13 3 11"/></svg>
)HTML";
const wchar_t* kHomeHtml_13 = LR"HTML(          <div><div class="cp-tile-t">Waypoint'e Git</div><div class="cp-tile-s">İşarete ışınlan</div></div>
        </button>
      </div>
    </div>
    <div class="cp-foot">
      <span id="cpClock">12:00</span>
      <span class="cp-veh" id="cpVehLbl">ARAÇ BAĞLI DEĞİL</span>
      <div style="display:flex;align-items:center;gap:6px">
        <div class="cp-opac" title="CarPlay Saydamlığı">
          <button onclick="stepCpOpac(-10)">−</button>
          <span id="cpOpacLbl">72%</span>
          <button onclick="stepCpOpac(10)">+</button>
        </div>
        <button class="cp-exit" onclick="msg('carplay:0')">Normal Görünüm</button>
      </div>
    </div>
  </div>

  <!-- SETTINGS MODAL -->
  <div id="settingsModal" class="modal-bg" onclick="if(event.target===this) toggleSettings(false)">
    <div class="modal">
      <div class="modal-hdr">
        <b>Telefon Ayarları</b>
        <button class="icon-x" onclick="toggleSettings(false)">
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2"><line x1="6" y1="6" x2="18" y2="18"/><line x1="18" y1="6" x2="6" y2="18"/></svg>
        </button>
      </div>

      <div class="pref-group">
        <div class="pref-lbl"><span>Vurgu Rengi</span></div>
        <div class="swatch-row" id="accentSwatches">
          <button class="swatch" data-c="#e11d48" style="background:#e11d48" onclick="setAccent('#e11d48')"></button>
          <button class="swatch" data-c="#d97706" style="background:#d97706" onclick="setAccent('#d97706')"></button>
          <button class="swatch" data-c="#059669" style="background:#059669" onclick="setAccent('#059669')"></button>
          <button class="swatch" data-c="#0284c7" style="background:#0284c7" onclick="setAccent('#0284c7')"></button>
          <button class="swatch" data-c="#71717a" style="background:#71717a" onclick="setAccent('#71717a')"></button>
        </div>
      </div>

      <div class="pref-group">
        <div class="pref-lbl"><span>Duvar Kağıdı</span></div>
        <div class="chip-row" style="margin-bottom:8px">
          <button class="chip" id="wp-vice" onclick="setWallpaper('vice')">Vice Gün Batımı</button>
          <button class="chip" id="wp-oled" onclick="setWallpaper('oled')">Saf Siyah</button>
          <button class="chip" id="wp-carbon" onclick="setWallpaper('carbon')">Mat Karbon</button>
        </div>
        <div class="inline-form" style="margin-bottom:8px">
          <input id="customWpUrl" class="field" type="text" placeholder="Özel görsel URL..." autocomplete="off">
          <button class="field-btn" style="color:var(--text)" onclick="applyCustomWp()">Uygula</button>
        </div>
        <div class="pref-lbl"><span>Karartma</span><span id="wpDimVal">44%</span></div>
        <input id="wpDimSlider" class="range-sl" type="range" min="0" max="85" value="44" oninput="setWpDim(this.value)">
      </div>

      <div class="pref-group">
        <div class="pref-lbl"><span>Telefon Boyutu</span></div>
        <div class="chip-row">
          <button class="chip" id="sc-85" onclick="msg('scale:85')">85%</button>
          <button class="chip" id="sc-100" onclick="msg('scale:100')">100%</button>
          <button class="chip" id="sc-115" onclick="msg('scale:115')">115%</button>
        </div>
      </div>

      <div class="pref-group">
        <div class="pref-lbl"><span>Site Yakınlaştırma</span></div>
        <div class="chip-row">
          <button class="chip" id="wz-50" onclick="msg('webzoom:50')">50%</button>
          <button class="chip" id="wz-65" onclick="msg('webzoom:65')">65%</button>
          <button class="chip" id="wz-75" onclick="msg('webzoom:75')">75%</button>
          <button class="chip" id="wz-100" onclick="msg('webzoom:100')">100%</button>
        </div>
      </div>

      <div class="pref-group">
        <div class="pref-lbl"><span>Ekran Parlaklığı</span><span id="setBrightVal">100%</span></div>
        <input id="setBrightSlider" class="range-sl" type="range" min="40" max="100" value="100" oninput="onBrightSlide(this.value)">
        <div class="pref-lbl" style="margin-top:8px"><span>Şeffaflık (Opaklık)</span><span id="setOpacVal">100%</span></div>
        <input id="setOpacSlider" class="range-sl" type="range" min="35" max="100" value="100" oninput="onOpacSlide(this.value)">
      </div>

      <div class="pref-group">
        <div class="pref-lbl"><span>Medya Sesi</span><span id="setVolVal">70%</span></div>
        <input id="setVolSlider" class="range-sl" type="range" min="0" max="100" value="70" oninput="onVolSlide(this.value)">
      </div>

      <div class="pref-group">
        <div class="pref-lbl"><span>Saat Kaynağı</span></div>
        <div class="chip-row">
          <button class="chip active" id="clk-1" onclick="msg('clockmode:1')">Oyun Saati</button>
          <button class="chip" id="clk-0" onclick="msg('clockmode:0')">Gerçek Saat</button>
        </div>
      </div>

      <div class="pref-group">
        <div class="pref-lbl"><span>Araca Binince Otomatik CarPlay</span></div>
        <div class="chip-row">
)HTML";
const wchar_t* kHomeHtml_14 = LR"HTML(          <button class="chip active" id="acp-1" onclick="msg('autocarplay:1')">Açık</button>
          <button class="chip" id="acp-0" onclick="msg('autocarplay:0')">Kapalı</button>
        </div>
      </div>

      <div class="pref-group">
        <div class="pref-lbl"><span>Akıllı Aksiyon Tepkisi (Nişan / 100+ km/s)</span></div>
        <div class="chip-row">
          <button class="chip" id="am-0" onclick="msg('actionmode:0')">Kapalı</button>
          <button class="chip active" id="am-1" onclick="msg('actionmode:1')">Yarı Saydam</button>
          <button class="chip" id="am-2" onclick="msg('actionmode:2')">Mini-Player</button>
        </div>
      </div>

      <div class="pref-group">
        <div class="pref-lbl"><span>CarPlay'de Otomatik Saydamlaş</span></div>
        <div class="chip-row">
          <button class="chip active" id="dcp-1" onclick="msg('dimcarplay:1')">Açık</button>
          <button class="chip" id="dcp-0" onclick="msg('dimcarplay:0')">Kapalı</button>
        </div>
      </div>

      <div class="pref-group">
        <div class="pref-lbl"><span>CarPlay Saydamlığı</span><span id="setCpOpacVal">72%</span></div>
        <input id="setCpOpacSlider" class="range-sl" type="range" min="35" max="100" value="72" oninput="onCpOpacSlide(this.value)">
      </div>

      <div class="pref-group">
        <div class="pref-lbl"><span>Menü Açıkken Otomatik Saydamlaş</span></div>
        <div class="chip-row">
          <button class="chip active" id="dmn-1" onclick="msg('dimmenu:1')">Açık</button>
          <button class="chip" id="dmn-0" onclick="msg('dimmenu:0')">Kapalı</button>
        </div>
      </div>

      <div class="pref-group">
        <div class="pref-lbl"><span>Telefon Üzerinde Oto F6 Kilidi</span></div>
        <div class="chip-row">
          <button class="chip active" id="hml-1" onclick="msg('hoverlock:1')">Açık</button>
          <button class="chip" id="hml-0" onclick="msg('hoverlock:0')">Kapalı</button>
        </div>
      </div>

      <div class="pref-group">
        <div class="pref-lbl"><span>Arayüz Tıklama Sesleri</span></div>
        <div class="chip-row">
          <button class="chip active" id="sfx-1" onclick="setSfx(true)">Açık</button>
          <button class="chip" id="sfx-0" onclick="setSfx(false)">Kapalı</button>
        </div>
      </div>

      <div class="pref-group">
        <div class="pref-lbl"><span>Açılış Tuşu</span></div>
        <div class="chip-row">
          <button class="chip" id="hk-36" onclick="msg('hotkey:36')">HOME</button>
          <button class="chip" id="hk-35" onclick="msg('hotkey:35')">END</button>
          <button class="chip" id="hk-33" onclick="msg('hotkey:33')">PGUP</button>
          <button class="chip" id="hk-122" onclick="msg('hotkey:122')">F11</button>
        </div>
        <div style="font-size:10px;color:var(--muted);margin-top:8px;line-height:1.45">Mini Oynatıcı: <b>Alt+M</b> İmleç Modu • <b>Alt+Space</b> Oynat/Duraklat • <b>Alt+←/→</b> Parça • <b>Alt+↑/↓</b> Ses</div>
      </div>
    </div>
  </div>

  <div id="toast" class="toast"></div>

  <script>
    var toastTimer = null, slidingHour = false, editMode = false, editingSlotIdx = -1;
    var lastState = {};
    var DEFAULT_WP = '__WALLPAPER__';
    var DEFAULT_BADGE = '__VICEBADGE__';

    var ICONS = {
      globe: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8"><circle cx="12" cy="12" r="9"/><path d="M3.6 9h16.8M3.6 15h16.8M12 3a13 13 0 0 1 0 18M12 3a13 13 0 0 0 0 18"/></svg>',
      play: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8"><rect x="3" y="5" width="18" height="14" rx="3"/><polygon points="10,9 16,12 10,15" fill="currentColor" stroke="none"/></svg>',
      music: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8"><path d="M9 18V6l11-2v12"/><circle cx="6.5" cy="18" r="2.5"/><circle cx="17.5" cy="16" r="2.5"/></svg>',
      tv: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8"><rect x="3" y="5" width="18" height="13" rx="2"/><path d="M9 10v3M15 10v3M8 21h8"/></svg>',
      link: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8"><path d="M10 13a5 5 0 0 0 7.1 0l2.8-2.8a5 5 0 0 0-7.1-7.1L11 4.9"/><path d="M14 11a5 5 0 0 0-7.1 0L4.1 13.8a5 5 0 0 0 7.1 7.1L13 19.1"/></svg>',
      sliders: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8"><circle cx="12" cy="12" r="3"/><path d="M19.4 15a1.65 1.65 0 0 0 .33 1.82l.06.06a2 2 0 1 1-2.83 2.83l-.06-.06a1.65 1.65 0 0 0-1.82-.33 1.65 1.65 0 0 0-1 1.51V21a2 2 0 1 1-4 0v-.09a1.65 1.65 0 0 0-1-1.51 1.65 1.65 0 0 0-1.82.33l-.06.06a2 2 0 1 1-2.83-2.83l.06-.06a1.65 1.65 0 0 0 .33-1.82 1.65 1.65 0 0 0-1.51-1H3a2 2 0 1 1 0-4h.09a1.65 1.65 0 0 0 1.51-1 1.65 1.65 0 0 0-.33-1.82l-.06-.06a2 2 0 1 1 2.83-2.83l.06.06a1.65 1.65 0 0 0 1.82.33h.08a1.65 1.65 0 0 0 1-1.51V3a2 2 0 1 1 4 0v.09a1.65 1.65 0 0 0 1 1.51 1.65 1.65 0 0 0 1.82-.33l.06-.06a2 2 0 1 1 2.83 2.83l-.06.06a1.65 1.65 0 0 0-.33 1.82v.08a1.65 1.65 0 0 0 1.51 1H21a2 2 0 1 1 0 4h-.09a1.65 1.65 0 0 0-1.51 1z"/></svg>',
)HTML";
const wchar_t* kHomeHtml_15 = LR"HTML(      heart: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8"><path d="M12 20.5s-7.5-4.8-9.2-9A5.2 5.2 0 0 1 12 6.8a5.2 5.2 0 0 1 9.2 4.7c-1.7 4.2-9.2 9-9.2 9z"/></svg>',
      bolt: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8"><polygon points="13 2 4 14 11 14 10 22 20 10 13 10 13 2"/></svg>',
      up: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9"><path d="M12 19V5"/><polyline points="6 11 12 5 18 11"/></svg>',
      eyeoff: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8"><path d="M17.9 17.9A10.1 10.1 0 0 1 12 20c-6.5 0-10-8-10-8a18.5 18.5 0 0 1 5.1-5.9M9.9 4.2A9.1 9.1 0 0 1 12 4c6.5 0 10 8 10 8a18.5 18.5 0 0 1-2.2 3.2"/><line x1="2" y1="2" x2="22" y2="22"/></svg>',
      shield: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8"><path d="M12 2l7 3.5v6c0 5-3.2 8.7-7 10.5-3.8-1.8-7-5.5-7-10.5v-6L12 2z"/></svg>',
      moon: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8"><path d="M21 12.8A9 9 0 1 1 11.2 3a7 7 0 0 0 9.8 9.8z"/></svg>',
      cam: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8"><path d="M23 7l-7 5 7 5V7z"/><rect x="1" y="5" width="15" height="14" rx="2"/></svg>',
      wind: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8"><path d="M9.6 4.6A2 2 0 1 1 11 8H2m10.6 11.4A2 2 0 1 0 14 16H2m15.7-8.3A2.5 2.5 0 1 1 19.5 12H2"/></svg>',
      trash: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8"><polyline points="3 6 5 6 21 6"/><path d="M19 6l-1 14a2 2 0 0 1-2 2H8a2 2 0 0 1-2-2L5 6m5 0V4a1 1 0 0 1 1-1h2a1 1 0 0 1 1 1v2"/></svg>',
      wrench: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8"><path d="M14.7 6.3a4 4 0 0 0-5.4 5.4L4 17l3 3 5.3-5.3a4 4 0 0 0 5.4-5.4l-2.2 2.2-2-2 2.2-2.2z"/></svg>',
      car: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8"><path d="M5 14l1.5-4.5A2 2 0 0 1 8.4 8h7.2a2 2 0 0 1 1.9 1.5L19 14"/><rect x="3" y="14" width="18" height="5" rx="1.5"/><circle cx="7.5" cy="16.5" r="1"/><circle cx="16.5" cy="16.5" r="1"/></svg>'
    };

    var CHEAT_CATALOG = [
      { action:'heal',         title:'Can & Zırh',     sub:'Can ve zırhı doldur',    icon:'heart',   color:'#10b981', key:null },
      { action:'superjump',    title:'Süper Zıplama',  sub:'Yüksek sıçrama aç/kapa', icon:'up',      color:'#f59e0b', key:'superjump' },
      { action:'fastrun',      title:'Hızlı Koşu',     sub:'Yüksek koşu hızı',       icon:'bolt',    color:'#38bdf8', key:'fastrun' },
      { action:'invisible',    title:'Görünmezlik',    sub:'Karakteri gizle',        icon:'eyeoff',  color:'#a1a1aa', key:'invisible' },
      { action:'policeignore', title:'Polis Yoksay',   sub:'Polis tepki vermez',     icon:'shield',  color:'#60a5fa', key:'policeignore' },
      { action:'moongravity',  title:'Ay Yerçekimi',   sub:'Düşük yerçekimi',        icon:'moon',    color:'#c084fc', key:'moongravity' },
      { action:'noclip',       title:'Serbest Uçuş',   sub:'Duvarlardan geç',        icon:'wind',    color:'#34d399', key:'noclip' },
      { action:'freecam',      title:'Serbest Kamera', sub:'Kamerayı ayır',          icon:'cam',     color:'#fb923c', key:'freecam' },
      { action:'infammo',      title:'Sınırsız Mermi', sub:'Mermi tükenmez',         icon:'bolt',    color:'#f59e0b', key:'infammo' },
      { action:'explosiveammo',title:'Patlayıcı Mermi',sub:'Mermiler patlar',        icon:'bolt',    color:'#ef4444', key:'explosiveammo' },
      { action:'vehboost',     title:'Araç Boost',     sub:'Anlık hızlanma',         icon:'bolt',    color:'#f43f5e', key:null },
      { action:'cleartraffic', title:'Trafik Temizle', sub:'Çevredeki araçları sil', icon:'trash',   color:'#f87171', key:null },
      { action:'god',          title:'Ölümsüzlük',     sub:'Hasar almazsın',         icon:'shield',  color:'#e11d48', key:'god' },
      { action:'neverwanted',  title:'Asla Aranma',    sub:'Polis takibi kapalı',    icon:'shield',  color:'#3b82f6', key:'neverWanted' },
      { action:'repair',       title:'Aracı Tamir Et', sub:'Mevcut aracı onar',      icon:'wrench',  color:'#f59e0b', key:null },
      { action:'carplay',      title:'CarPlay',        sub:'Araç kokpit modu',       icon:'car',     color:'#38bdf8', key:null, isSys:true },
      { action:'settings',     title:'Ayarlar',        sub:'Telefon ayarlarını aç',  icon:'sliders', color:'#a1a1aa', key:null, isSys:true }
    ];

    var DEFAULT_SLOTS = [
      { type:'url',   title:'Google',     url:'https://www.google.com',     icon:'globe',   color:'#60a5fa' },
      { type:'url',   title:'YouTube',    url:'https://www.youtube.com',    icon:'play',    color:'#ef4444' },
      { type:'url',   title:'YT Music',   url:'https://music.youtube.com',  icon:'music',   color:'#f43f5e' },
      { type:'url',   title:'Twitch',     url:'https://www.twitch.tv',      icon:'tv',      color:'#a78bfa' },
      { type:'sys',   title:'CarPlay',    action:'carplay',                 icon:'car',     color:'#38bdf8' },
)HTML";
const wchar_t* kHomeHtml_16 = LR"HTML(      { type:'cheat', title:'Can & Zırh', action:'heal',                    icon:'heart',   color:'#10b981', key:null },
      { type:'sys',   title:'Ayarlar',    action:'settings',                icon:'sliders', color:'#a1a1aa' }
    ];

    var WEATHER_NAMES = {
      am_sunny:'Güneşli', am_clear:'Açık', am_clouds:'Bulutlu', am_fog:'Sisli',
      am_rain:'Yağmurlu', am_heavyrain:'Sağanak', am_thunder_storm:'Fırtına', normal:'Normal'
    };

    var slots = [];

    function msg(s) {
      if (window.chrome && window.chrome.webview) window.chrome.webview.postMessage('kastcity:' + s);
    }
    function esc(s) {
      return String(s || '').replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;').replace(/"/g,'&quot;');
    }
    function showToast(txt) {
      var el = document.getElementById('toast');
      if (!el || !txt) return;
      el.textContent = txt;
      el.classList.add('show');
      if (toastTimer) clearTimeout(toastTimer);
      toastTimer = setTimeout(function(){ el.classList.remove('show'); }, 2200);
    }

    function loadSlots() {
      try {
        var raw = localStorage.getItem('kc_slots_v2');
        if (raw) {
          var arr = JSON.parse(raw);
          if (Array.isArray(arr) && arr.length > 0) {
            slots = arr.slice(0, 9);
            if (!localStorage.getItem('kc_carplay_home_v1')) {
              var hasCp = slots.some(function(x){ return x && x.action === 'carplay'; });
              if (!hasCp && slots.length < 9) {
                slots.splice(Math.max(0, slots.length - 1), 0, { type:'sys', title:'CarPlay', action:'carplay', icon:'car', color:'#38bdf8' });
                saveSlots();
              }
              try { localStorage.setItem('kc_carplay_home_v1', '1'); } catch(_e) {}
            }
            return;
          }
        }
      } catch(e) {}
      slots = DEFAULT_SLOTS.slice();
    }
    function saveSlots() {
      try { localStorage.setItem('kc_slots_v2', JSON.stringify(slots)); } catch(e) {}
    }

    function renderSlots() {
      var grid = document.getElementById('appGrid');
      if (!grid) return;
      grid.classList.toggle('editing', editMode);
      var html = '';
      for (var i = 0; i < slots.length; i++) {
        var s = slots[i];
        var isOn = (s.type === 'cheat' && s.key && !!lastState[s.key]);
        var svg = ICONS[s.icon] || ICONS.link;
        html += '<div class="app-slot' + (isOn ? ' cheat-on' : '') + '" onclick="onSlotClick(' + i + ')">'
              + '<button class="app-del" onclick="event.stopPropagation(); removeSlot(' + i + ')"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.6"><line x1="6" y1="6" x2="18" y2="18"/><line x1="18" y1="6" x2="6" y2="18"/></svg></button>'
              + '<div class="app-ico" style="color:' + esc(s.color || '#e4e4e7') + '">' + svg + '<span class="app-on-dot"></span></div>'
              + '<div class="app-name">' + esc(s.title) + '</div>'
              + '</div>';
      }
      if (editMode && slots.length < 9) {
        html += '<div class="app-slot app-add" onclick="openSlotModal(-1)">'
              + '<div class="app-ico"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><line x1="12" y1="5" x2="12" y2="19"/><line x1="5" y1="12" x2="19" y2="12"/></svg></div>'
              + '<div class="app-name">Ekle</div>'
              + '</div>';
      }
      grid.innerHTML = html;
    }

    function toggleEditMode() {
      editMode = !editMode;
      var btn = document.getElementById('editSlotsBtn');
      var txt = document.getElementById('editSlotsTxt');
      if (btn) btn.classList.toggle('active', editMode);
      if (txt) txt.textContent = editMode ? 'Bitti' : 'Düzenle';
      renderSlots();
    }

    function onSlotClick(i) {
      var s = slots[i];
      if (!s) return;
      if (editMode) { openSlotModal(i); return; }
      if (s.type === 'url') { msg('openapp:' + s.url); }
      else if (s.type === 'sys' && s.action === 'settings') { toggleSettings(true); }
      else if (s.type === 'sys' && s.action === 'carplay') { msg('carplay:1'); }
      else if (s.type === 'cheat') { msg(s.action); }
    }

    function removeSlot(i) {
      slots.splice(i, 1);
      saveSlots();
      renderSlots();
    }

    function openSlotModal(idx) {
      editingSlotIdx = idx;
      var t = document.getElementById('slotModalTitle');
      if (t) t.textContent = idx >= 0 ? 'Kısayolu Değiştir' : 'Kısayol Ekle';
      var list = document.getElementById('slotTabCheat');
      if (list) {
        var h = '';
        for (var i = 0; i < CHEAT_CATALOG.length; i++) {
          var c = CHEAT_CATALOG[i];
          h += '<button class="pick-item" onclick="pickCheatSlot(' + i + ')">'
             + '<div class="pick-ico" style="color:' + c.color + '">' + (ICONS[c.icon] || ICONS.bolt) + '</div>'
             + '<div><div class="pick-name">' + esc(c.title) + '</div><div class="pick-sub">' + esc(c.sub) + '</div></div>'
             + '</button>';
        }
        list.innerHTML = h;
      }
      document.getElementById('customTitle').value = '';
)HTML";
const wchar_t* kHomeHtml_17 = LR"HTML(      document.getElementById('customUrl').value = '';
      switchSlotTab('cheat');
      document.getElementById('slotModal').classList.add('open');
    }

    function closeSlotModal() {
      document.getElementById('slotModal').classList.remove('open');
    }

    function switchSlotTab(tab) {
      document.getElementById('segCheat').classList.toggle('active', tab === 'cheat');
      document.getElementById('segUrl').classList.toggle('active', tab === 'url');
      document.getElementById('slotTabCheat').style.display = tab === 'cheat' ? 'flex' : 'none';
      document.getElementById('slotTabUrl').style.display = tab === 'url' ? 'block' : 'none';
    }

    function pickCheatSlot(catIdx) {
      var c = CHEAT_CATALOG[catIdx];
      if (!c) return;
      var item = c.isSys
        ? { type:'sys', title:c.title, action:c.action, icon:c.icon, color:c.color }
        : { type:'cheat', title:c.title, action:c.action, icon:c.icon, color:c.color, key:c.key };
      if (editingSlotIdx >= 0) slots[editingSlotIdx] = item;
      else if (slots.length < 9) slots.push(item);
      saveSlots();
      renderSlots();
      closeSlotModal();
    }

    function saveCustomUrlSlot() {
      var title = (document.getElementById('customTitle').value || '').trim();
      var url = (document.getElementById('customUrl').value || '').trim();
      if (!url) { showToast('Geçerli bir URL girin'); return; }
      if (!/^https?:\/\//i.test(url)) url = 'https://' + url;
      if (!title) title = url.replace(/^https?:\/\/(www\.)?/i, '').split('/')[0];
      var item = { type:'url', title:title.slice(0, 18), url:url, icon:'link', color:'#e4e4e7' };
      if (editingSlotIdx >= 0) slots[editingSlotIdx] = item;
      else if (slots.length < 9) slots.push(item);
      saveSlots();
      renderSlots();
      closeSlotModal();
    }

    function toggleCC(open) {
      document.getElementById('ccBackdrop').classList.toggle('open', !!open);
      document.getElementById('ccSheet').classList.toggle('open', !!open);
    }

    function toggleSettings(show) {
      document.getElementById('settingsModal').classList.toggle('open', !!show);
    }

    var tabLoaded = { garage: false, veh: false, loc: false }, activeTab = 'home';
    function switchTab(name) {
      if (activeTab === name) return;
      activeTab = name;
      ['home','garage','map','world'].forEach(function(t) {
        var p = document.getElementById('tab-' + t), b = document.getElementById('tb-' + t);
        if (p) p.classList.toggle('active', t === name);
        if (b) b.classList.toggle('active', t === name);
      });
      if (name === 'garage') {
        if (!tabLoaded.garage) { tabLoaded.garage = true; msg('refreshgarage'); }
        if (!tabLoaded.veh) { tabLoaded.veh = true; onVehSearch(); }
      }
      if (name === 'map') {
        if (!tabLoaded.garage) { tabLoaded.garage = true; msg('refreshgarage'); }
        if (!tabLoaded.loc) { tabLoaded.loc = true; onLocSearch(); }
      }
    }

    function goHomeUrl() {
      var inp = document.getElementById('homeUrl');
      if (!inp) return;
      var v = inp.value.trim();
      if (!v) return;
      msg('openurl:' + v);
      inp.value = '';
    }

    function saveCurCar() {
      var inp = document.getElementById('saveCarName');
      msg('savecar:' + (inp ? inp.value.trim() : ''));
      if (inp) inp.value = '';
    }

    function onVehSearch() {
      var q = document.getElementById('vehQuery');
      msg('searchveh:' + (q ? q.value.trim() : ''));
    }
    function onLocSearch() {
      var q = document.getElementById('locQuery');
      msg('searchloc:' + (q ? q.value.trim() : ''));
    }
    function onHourSlide(v) {
      slidingHour = true;
      var h = String(parseInt(v, 10) || 0).padStart(2, '0') + ':00';
      var wc = document.getElementById('worldClock'); if (wc) wc.textContent = h;
      var hc = document.getElementById('homeClock'); if (hc) hc.textContent = h;
      msg('settime:' + v);
      setTimeout(function(){ slidingHour = false; }, 350);
    }
    function setHour(v) {
      var sl = document.getElementById('hourSlider'); if (sl) sl.value = v;
      onHourSlide(v);
    }
    function pickWeather(w) {
      msg('weather:' + w);
      highlightWeather(w);
    }
    function highlightWeather(w) {
      var cur = w || 'normal';
      var cards = document.querySelectorAll('#weatherGrid .w-card');
      for (var i = 0; i < cards.length; i++) {
        cards[i].classList.toggle('active', cards[i].getAttribute('data-w') === cur);
      }
      var lbl = WEATHER_NAMES[cur] || 'Normal';
      var wb = document.getElementById('worldWeatherBadge'); if (wb) wb.textContent = lbl;
      var hw = document.getElementById('homeWeatherLbl'); if (hw) hw.textContent = lbl;
    }

    function onVolSlide(v) {
      var n = parseInt(v, 10) || 0;
      var a = document.getElementById('ccVolVal'); if (a) a.textContent = n + '%';
      var b = document.getElementById('setVolVal'); if (b) b.textContent = n + '%';
      var s1 = document.getElementById('ccVolSlider'); if (s1 && s1.value != n) s1.value = n;
      var s2 = document.getElementById('setVolSlider'); if (s2 && s2.value != n) s2.value = n;
      msg('volume:' + n);
)HTML";
const wchar_t* kHomeHtml_18 = LR"HTML(    }

    /* Theme & Personalization */
    var theme = { accent:'#d97706', wp:'vice', customWp:'', dim:44, pinCheats:false, brightness:100, opacity:100, sfx:true };
    var vehCat = '', vehFavs = {}, lastVehItems = [], spotTimer = null, audioCtx = null;
    try { vehFavs = JSON.parse(localStorage.getItem('kc_veh_favs_v1') || '{}') || {}; } catch(e) { vehFavs = {}; }
    var lastSfxMs = 0;
    function playClickSfx() {
      if (!theme.sfx) return;
      var now = Date.now();
      if (now - lastSfxMs < 35) return;
      lastSfxMs = now;
      try {
        if (!audioCtx) audioCtx = new (window.AudioContext || window.webkitAudioContext)();
        if (audioCtx.state === 'suspended') audioCtx.resume();
        var osc = audioCtx.createOscillator(), gain = audioCtx.createGain();
        osc.type = 'triangle'; osc.frequency.setValueAtTime(520, audioCtx.currentTime);
        osc.frequency.exponentialRampToValueAtTime(180, audioCtx.currentTime + 0.028);
        gain.gain.setValueAtTime(0.04, audioCtx.currentTime);
        gain.gain.exponentialRampToValueAtTime(0.001, audioCtx.currentTime + 0.03);
        osc.connect(gain); gain.connect(audioCtx.destination);
        osc.start(); osc.stop(audioCtx.currentTime + 0.032);
      } catch(e) {}
    }
    function showIslandToast(message, type) {
      if (!message) return;
      msg('islandtoast:' + message);
      showToast(message);
    }
    function setSfx(on) { theme.sfx = !!on; saveTheme(); applyTheme(); }
    function loadTheme() {
      try {
        var raw = localStorage.getItem('kc_theme_v1');
        if (raw) {
          var t = JSON.parse(raw);
          if (t && typeof t === 'object') {
            if (t.accent) theme.accent = t.accent;
            if (t.wp) theme.wp = t.wp;
            if (typeof t.customWp === 'string') theme.customWp = t.customWp;
            if (typeof t.dim === 'number') theme.dim = t.dim;
            if (typeof t.pinCheats === 'boolean') theme.pinCheats = t.pinCheats;
            if (typeof t.brightness === 'number') theme.brightness = Math.max(40, Math.min(100, t.brightness));
            if (typeof t.opacity === 'number') theme.opacity = Math.max(35, Math.min(100, t.opacity));
            if (typeof t.sfx === 'boolean') theme.sfx = t.sfx;
          }
        }
      } catch(e) {}
      applyTheme();
    }
    function saveTheme() {
      try { localStorage.setItem('kc_theme_v1', JSON.stringify(theme)); } catch(e) {}
    }
    function applyBrightnessFilter() {
      var f = (theme.brightness < 100) ? ('brightness(' + (theme.brightness / 100).toFixed(2) + ')') : '';
      var wp = document.getElementById('wpBg'), sh = document.querySelector('.shell');
      if (wp && wp.style.filter !== f) wp.style.filter = f;
      if (sh && sh.style.filter !== f) sh.style.filter = f;
    }
    function applyTheme() {
      document.documentElement.style.setProperty('--accent', theme.accent);
      document.documentElement.style.setProperty('--wp-dim', (theme.dim / 100).toFixed(2));
      applyBrightnessFilter();
      var pb = document.getElementById('pinnedCheats'); if (pb) pb.classList.toggle('show', !!theme.pinCheats);
      var cp = document.getElementById('ccPinBtn'); if (cp) cp.classList.toggle('active', !!theme.pinCheats);
      var ct = document.getElementById('ccPinTxt'); if (ct) ct.textContent = theme.pinCheats ? 'Sabitli' : 'Sabitle';
      var s1 = document.getElementById('sfx-1'), s0 = document.getElementById('sfx-0');
      if (s1) s1.classList.toggle('active', !!theme.sfx);
      if (s0) s0.classList.toggle('active', !theme.sfx);
      syncVisualSliders();
      var wpEl = document.getElementById('wpBg');
      if (wpEl) {
        if (theme.wp === 'oled') {
          wpEl.style.backgroundImage = 'none'; wpEl.style.backgroundColor = '#000000';
        } else if (theme.wp === 'carbon') {
          wpEl.style.backgroundImage = 'linear-gradient(160deg,#14151a 0%,#0c0c0f 100%)';
          wpEl.style.backgroundColor = '#0c0c0f';
        } else if (theme.wp === 'custom' && theme.customWp) {
          wpEl.style.backgroundImage = 'url("' + theme.customWp.replace(/"/g,'') + '")';
          wpEl.style.backgroundColor = '#0b0b0e';
        } else {
          wpEl.style.backgroundImage = 'url("' + DEFAULT_WP + '")';
          wpEl.style.backgroundColor = '#0b0b0e';
        }
      }
      var sw = document.querySelectorAll('#accentSwatches .swatch');
      for (var i = 0; i < sw.length; i++) {
        sw[i].classList.toggle('active', sw[i].getAttribute('data-c') === theme.accent);
      }
      ['vice','oled','carbon'].forEach(function(k) {
        var c = document.getElementById('wp-' + k);
        if (c) c.classList.toggle('active', theme.wp === k);
      });
      var dSl = document.getElementById('wpDimSlider'); if (dSl) dSl.value = theme.dim;
      var dVl = document.getElementById('wpDimVal'); if (dVl) dVl.textContent = theme.dim + '%';
      var cw = document.getElementById('customWpUrl'); if (cw && theme.customWp) cw.value = theme.customWp;
    }
    function setAccent(c) { theme.accent = c; saveTheme(); applyTheme(); }
    function setWallpaper(w) { theme.wp = w; saveTheme(); applyTheme(); }
    function applyCustomWp() {
      var u = (document.getElementById('customWpUrl').value || '').trim();
)HTML";
const wchar_t* kHomeHtml_19 = LR"HTML(      if (!u) return;
      theme.customWp = u; theme.wp = 'custom'; saveTheme(); applyTheme();
      showToast('Duvar kağıdı güncellendi');
    }
    function setWpDim(v) { theme.dim = parseInt(v, 10) || 0; saveTheme(); applyTheme(); }
    function setPinCheats(on) { theme.pinCheats = !!on; saveTheme(); applyTheme(); }
    function syncVisualSliders() {
      var b = theme.brightness, o = theme.opacity;
      var bs1 = document.getElementById('ccBrightSlider'), bs2 = document.getElementById('setBrightSlider');
      var bv1 = document.getElementById('ccBrightVal'), bv2 = document.getElementById('setBrightVal');
      if (bs1 && bs1.value != b) bs1.value = b; if (bs2 && bs2.value != b) bs2.value = b;
      if (bv1) bv1.textContent = b + '%'; if (bv2) bv2.textContent = b + '%';
      var os1 = document.getElementById('ccOpacSlider'), os2 = document.getElementById('setOpacSlider');
      var ov1 = document.getElementById('ccOpacVal'), ov2 = document.getElementById('setOpacVal');
      if (os1 && os1.value != o) os1.value = o; if (os2 && os2.value != o) os2.value = o;
      if (ov1) ov1.textContent = o + '%'; if (ov2) ov2.textContent = o + '%';
    }
    function onBrightSlide(v) {
      theme.brightness = Math.max(40, Math.min(100, parseInt(v, 10) || 100));
      saveTheme(); applyBrightnessFilter(); syncVisualSliders(); msg('brightness:' + theme.brightness);
    }
    function onOpacSlide(v) {
      theme.opacity = Math.max(35, Math.min(100, parseInt(v, 10) || 100));
      saveTheme(); syncVisualSliders(); msg('opacity:' + theme.opacity);
    }
    var cpOpacityVal = 72;
    function syncCpOpacUi(val) {
      cpOpacityVal = Math.max(35, Math.min(100, parseInt(val, 10) || 72));
      var sl = document.getElementById('setCpOpacSlider'); if (sl && sl.value != cpOpacityVal) sl.value = cpOpacityVal;
      var sv = document.getElementById('setCpOpacVal'); if (sv) sv.textContent = cpOpacityVal + '%';
      var cl = document.getElementById('cpOpacLbl'); if (cl) cl.textContent = cpOpacityVal + '%';
    }
    function onCpOpacSlide(v) {
      syncCpOpacUi(v);
      msg('cp_opacity:' + cpOpacityVal);
    }
    function syncDriveModeUi(m) {
      for (var i = 0; i < 3; i++) {
        var el = document.getElementById('dm-' + i);
        if (el) el.classList.toggle('active', i === m);
      }
    }
    function setDriveMode(m) {
      syncDriveModeUi(m);
      msg('drivemode:' + m);
    }
    function stepCpOpac(delta) {
      syncCpOpacUi(cpOpacityVal + delta);
      msg('cp_opacity:' + cpOpacityVal);
    }

    /* State & Bridge Updates */
    function setCCState(id, pillId, on) {
      var b = document.getElementById(id), p = document.getElementById(pillId);
      if (b) b.classList.toggle('on', !!on);
      if (p) p.textContent = on ? 'Açık' : 'Kapalı';
      var pb = document.getElementById('p' + id), pp = document.getElementById('p' + pillId);
      if (pb) pb.classList.toggle('on', !!on);
      if (pp) pp.textContent = on ? 'Açık' : 'Kapalı';
    }
    function applyState(d) {
      lastState = d || {};
      setCCState('btn-god', 'st-god', d.god);
      setCCState('btn-neverwanted', 'st-neverwanted', d.neverWanted);
      setCCState('btn-stamina', 'st-stamina', d.stamina);
      setCCState('btn-noragdoll', 'st-noragdoll', d.noRagdoll);

      var stars = d.wanted || 0;
      var wBtn = document.getElementById('btn-wanted'), wSt = document.getElementById('st-wanted');
      var pwBtn = document.getElementById('pbtn-wanted'), pwSt = document.getElementById('pst-wanted');
      var wTxt = d.neverWanted ? 'Korumalı' : (stars > 0 ? (stars + ' Yıldız') : 'Temiz');
      if (wBtn && wSt) { wBtn.classList.toggle('warn', stars > 0 && !d.neverWanted); wBtn.classList.toggle('on', !!d.neverWanted); wSt.textContent = wTxt; }
      if (pwBtn && pwSt) { pwBtn.classList.toggle('warn', stars > 0 && !d.neverWanted); pwBtn.classList.toggle('on', !!d.neverWanted); pwSt.textContent = wTxt; }
      var hw = document.getElementById('homeWantedLbl');
      if (hw) hw.textContent = d.neverWanted ? 'Polis Kapalı' : (stars > 0 ? (stars + ' Yıldız') : 'Aranma Yok');

      var rBtn = document.getElementById('btn-repair'), rSt = document.getElementById('st-repair');
      var prBtn = document.getElementById('pbtn-repair'), prSt = document.getElementById('pst-repair');
      if (rBtn && rSt) { rBtn.classList.toggle('on', !!d.inVehicle); rSt.textContent = d.inVehicle ? 'Araçta' : 'Araç Yok'; }
      if (prBtn && prSt) { prBtn.classList.toggle('on', !!d.inVehicle); prSt.textContent = d.inVehicle ? 'Araçta' : 'Yok'; }
      var lc = document.getElementById('lastCarLbl');
      if (lc) lc.textContent = d.hasLastCar ? (d.lastCar || 'Mevcut') : 'Araç Yok';

      var hhmm = String(d.hour || 0).padStart(2, '0') + ':' + String(d.minute || 0).padStart(2, '0');
      if (!slidingHour) {
        var wc = document.getElementById('worldClock'); if (wc) wc.textContent = hhmm;
        var hc = document.getElementById('homeClock'); if (hc) hc.textContent = hhmm;
        var sl = document.getElementById('hourSlider'); if (sl) sl.value = d.hour || 0;
      }
      if (d.weather) highlightWeather(d.weather);
)HTML";
const wchar_t* kHomeHtml_20 = LR"HTML(      var ft = document.getElementById('btn-freezetime');
      if (ft) { ft.classList.toggle('active', !!d.clockFrozen); ft.textContent = d.clockFrozen ? 'Saat Donuk' : 'Saati Dondur'; }
      var cpOn = !!d.carplay;
      var cpv = document.getElementById('carplayView');
      if (cpv) {
        var wasCp = cpv.classList.contains('active');
        cpv.classList.toggle('active', cpOn);
        if (wasCp && !cpOn) {
          stopCpGauge();
          var th = document.getElementById('tab-home');
          if (th) th.scrollTop = 0;
          switchTab('home');
        } else if (!wasCp && cpOn) {
          cpTargetSpd = d.speed || 0; cpDispSpd = cpTargetSpd;
          cpTargetRpm = d.rpm || 0; cpDispRpm = cpTargetRpm;
          startCpGauge();
        }
      }
      if (cpOn && typeof d.speed === 'number') setCpTelemetry(d.speed, d.rpm || 0);
      var cpc = document.getElementById('cpClock'); if (cpc) cpc.textContent = hhmm;
      var cpvl = document.getElementById('cpVehLbl'); if (cpvl) cpvl.textContent = d.inVehicle ? ((d.lastCar || 'ARAÇ') + ' BAĞLI') : 'ARAÇ BAĞLI DEĞİL';
      var c1 = document.getElementById('clk-1'), c0 = document.getElementById('clk-0');
      if (c1) c1.classList.toggle('active', d.clockGame !== false);
      if (c0) c0.classList.toggle('active', d.clockGame === false);
      var a1 = document.getElementById('acp-1'), a0 = document.getElementById('acp-0');
      if (a1) a1.classList.toggle('active', d.autoCarPlay !== false);
      if (a0) a0.classList.toggle('active', d.autoCarPlay === false);
      var curAm = (typeof d.actionMode === 'number') ? d.actionMode : 1;
      [0, 1, 2].forEach(function(m){ var el = document.getElementById('am-' + m); if (el) el.classList.toggle('active', curAm === m); });
      var dcp1 = document.getElementById('dcp-1'), dcp0 = document.getElementById('dcp-0');
      if (dcp1) dcp1.classList.toggle('active', d.dimCarPlay !== false);
      if (dcp0) dcp0.classList.toggle('active', d.dimCarPlay === false);
      var dmn1 = document.getElementById('dmn-1'), dmn0 = document.getElementById('dmn-0');
      if (dmn1) dmn1.classList.toggle('active', d.dimMenu !== false);
      if (dmn0) dmn0.classList.toggle('active', d.dimMenu === false);
      var hml1 = document.getElementById('hml-1'), hml0 = document.getElementById('hml-0');
      if (typeof d.driveMode === 'number') syncDriveModeUi(d.driveMode);
      if (hml1) hml1.classList.toggle('active', d.hoverLock !== false);
      if (hml0) hml0.classList.toggle('active', d.hoverLock === false);

      [85, 100, 115].forEach(function(sc) {
        var el = document.getElementById('sc-' + sc); if (el) el.classList.toggle('active', d.scale === sc);
      });
      [50, 65, 75, 100].forEach(function(wz) {
        var el = document.getElementById('wz-' + wz); if (el) el.classList.toggle('active', d.webZoom === wz);
      });
      [36, 35, 33, 122].forEach(function(hk) {
        var el = document.getElementById('hk-' + hk); if (el) el.classList.toggle('active', d.hotkey === hk);
      });
      if (typeof d.brightness === 'number' && d.brightness !== theme.brightness) {
        theme.brightness = Math.max(40, Math.min(100, d.brightness));
        applyBrightnessFilter();
        syncVisualSliders();
      }
      if (typeof d.opacity === 'number' && d.opacity !== theme.opacity) {
        theme.opacity = Math.max(35, Math.min(100, d.opacity));
        syncVisualSliders();
      }
      if (typeof d.cpOpacity === 'number') {
        syncCpOpacUi(d.cpOpacity);
      }
      if (typeof d.volume === 'number') {
        var s1 = document.getElementById('ccVolSlider'); if (s1) s1.value = d.volume;
        var s2 = document.getElementById('setVolSlider'); if (s2) s2.value = d.volume;
        var v1 = document.getElementById('ccVolVal'); if (v1) v1.textContent = d.volume + '%';
        var v2 = document.getElementById('setVolVal'); if (v2) v2.textContent = d.volume + '%';
      }
      var sig = [d.god,d.neverWanted,d.stamina,d.noRagdoll,d.superjump,d.fastrun,d.invisible,d.policeignore,d.moongravity,d.noclip,d.freecam,d.infammo,d.explosiveammo].map(function(x){return x?'1':'0';}).join('');
      if (sig !== lastSlotSig) { lastSlotSig = sig; renderSlots(); }
    }
    var lastSlotSig = '';
    var cpTargetSpd = 0, cpDispSpd = 0, cpTargetRpm = 0, cpDispRpm = 0;
    var cpLastShownSpd = -1, cpLastShownLit = -1, cpRafId = 0, cpLastTs = 0;
    var cpLastG = '', cpLastHp = -1, cpLastFuel = -2, cpLastZ = '', cpLastM = -1;
    function setCpTelemetry(spd, rpm, gear, hp, zeroT, maxSpd, fuel) {
      cpTargetSpd = Math.max(0, Number(spd) || 0);
      cpTargetRpm = Math.max(0, Math.min(100, Number(rpm) || 0));
      if (gear !== undefined && gear !== cpLastG) {
        cpLastG = String(gear);
        var ge = document.getElementById('cpGear'); if (ge) ge.textContent = cpLastG;
      }
      if (typeof hp === 'number') {
        var rh = Math.max(0, Math.min(100, Math.round(hp)));
        if (rh !== cpLastHp) {
          cpLastHp = rh;
          var he = document.getElementById('cpHp');
          if (he) { he.textContent = rh + '%'; he.style.color = rh < 35 ? '#ef4444' : (rh < 70 ? '#f59e0b' : '#f4f5f8'); }
)HTML";
const wchar_t* kHomeHtml_21 = LR"HTML(        }
      }
      if (typeof zeroT === 'number') {
        var zs = zeroT > 0 ? zeroT.toFixed(1) + 's' : '0.0s';
        if (zs !== cpLastZ) { cpLastZ = zs; var ze = document.getElementById('cpZero'); if (ze) ze.textContent = zs; }
      }
      if (typeof maxSpd === 'number') {
        var rm = Math.max(0, Math.round(maxSpd));
        if (rm !== cpLastM) { cpLastM = rm; var me = document.getElementById('cpMax'); if (me) me.textContent = rm; }
      }
      if (typeof fuel === 'number') {
        var rf = fuel < 0 ? -1 : Math.max(0, Math.min(100, Math.round(fuel)));
        if (rf !== cpLastFuel) {
          cpLastFuel = rf;
          var fe = document.getElementById('cpFuel');
          if (fe) {
            fe.textContent = rf < 0 ? '—' : (rf + '%');
            fe.style.color = (rf >= 0 && rf < 15) ? '#ef4444' : ((rf >= 0 && rf < 30) ? '#f59e0b' : '#f4f5f8');
          }
        }
      }
      if (!cpRafId) startCpGauge();
    }
    function paintCpGauge() {
      var rounded = Math.round(cpDispSpd);
      if (rounded !== cpLastShownSpd) {
        cpLastShownSpd = rounded;
        var cps = document.getElementById('cpSpeed');
        if (cps) cps.textContent = rounded;
      }
      var lit = Math.round((cpDispRpm / 100) * 16);
      if (lit !== cpLastShownLit) {
        cpLastShownLit = lit;
        var rpmEl = document.getElementById('cpRpm');
        if (rpmEl) {
          var bars = rpmEl.children;
          for (var ri = 0; ri < bars.length; ri++) {
            bars[ri].className = (ri < lit) ? (ri >= 13 ? 'red' : (ri >= 10 ? 'warn' : 'on')) : '';
          }
        }
      }
    }
    function stepCpGauge(ts) {
      var cpv = document.getElementById('carplayView');
      if (!cpv || !cpv.classList.contains('active')) { cpRafId = 0; return; }
      var dt = cpLastTs ? Math.min(0.08, Math.max(0.004, (ts - cpLastTs) / 1000)) : 0.016;
      cpLastTs = ts;
      var ks = 1 - Math.exp(-dt * 14);
      var kr = 1 - Math.exp(-dt * 12);
      cpDispSpd += (cpTargetSpd - cpDispSpd) * ks;
      cpDispRpm += (cpTargetRpm - cpDispRpm) * kr;
      if (Math.abs(cpTargetSpd - cpDispSpd) < 0.08) cpDispSpd = cpTargetSpd;
      if (Math.abs(cpTargetRpm - cpDispRpm) < 0.15) cpDispRpm = cpTargetRpm;
      paintCpGauge();
      cpRafId = requestAnimationFrame(stepCpGauge);
    }
    function startCpGauge() {
      if (cpRafId) return;
      cpLastTs = 0;
      paintCpGauge();
      cpRafId = requestAnimationFrame(stepCpGauge);
    }
    function stopCpGauge() {
      if (cpRafId) { cancelAnimationFrame(cpRafId); cpRafId = 0; }
      cpLastShownSpd = -1; cpLastShownLit = -1;
    }

    function applyNowPlaying(d) {
      var card = document.getElementById('npCard');
      if (!card) return;
      card.classList.toggle('show', !!d.hasTab);
      if (!d.hasTab) return;
      var t = document.getElementById('npTitle'), a = document.getElementById('npArtist');
      if (t) t.textContent = d.title || 'Aktif Sekme';
      if (a) a.textContent = d.artist || 'Geri dönmek için dokun';
      var artSrc = (d.art && d.art.length > 6) ? d.art : DEFAULT_BADGE;
      var img = document.getElementById('npArtImg');
      if (img && img.getAttribute('data-src') !== artSrc) { img.setAttribute('data-src', artSrc); img.src = artSrc; }
      var eq = document.getElementById('npEq');
      if (eq) eq.classList.toggle('paused', !d.playing);
      var playKey = d.playing ? '1' : '0';
      var playSvg = d.playing
        ? '<svg viewBox="0 0 24 24" fill="currentColor"><rect x="6" y="4" width="4" height="16"/><rect x="14" y="4" width="4" height="16"/></svg>'
        : '<svg viewBox="0 0 24 24" fill="currentColor"><polygon points="6,4 20,12 6,20"/></svg>';
      var pb = document.getElementById('npPlayBtn');
      if (pb && pb.getAttribute('data-p') !== playKey) { pb.setAttribute('data-p', playKey); pb.innerHTML = playSvg; }
      var pr = document.getElementById('npProg');
      if (pr) pr.style.width = Math.max(0, Math.min(100, Number(d.progress) || 0)).toFixed(1) + '%';
      var cpt = document.getElementById('cpTitle'), cpa = document.getElementById('cpArtist'), cpi = document.getElementById('cpArtImg'), cpe = document.getElementById('cpEq'), cpp = document.getElementById('cpPlayBtn');
      if (cpt) cpt.textContent = d.title || 'Vice Audio';
      if (cpa) cpa.textContent = d.artist || 'Medya hazır';
      if (cpi && cpi.getAttribute('data-src') !== artSrc) { cpi.setAttribute('data-src', artSrc); cpi.src = artSrc; }
      if (cpe) cpe.classList.toggle('paused', !d.playing);
      if (cpp && cpp.getAttribute('data-p') !== playKey) { cpp.setAttribute('data-p', playKey); cpp.innerHTML = playSvg; }
    }

    function applyGarage(d) {
      var saved = d.saved || [], bms = d.bookmarks || [];
      var sc = document.getElementById('savedCount'); if (sc) sc.textContent = saved.length;
      var sl = document.getElementById('savedList');
      if (sl) {
        if (!saved.length) sl.innerHTML = '<div class="empty-row">Henüz kayıtlı araç yok.</div>';
        else {
          var h = '';
          for (var i = 0; i < saved.length; i++) {
            h += '<div class="flat-row"><div class="flat-main"><div class="flat-title">' + esc(saved[i].name) + '</div></div>'
)HTML";
const wchar_t* kHomeHtml_22 = LR"HTML(               + '<div class="flat-acts"><button class="row-btn" onclick="msg(\'spawnsaved:' + i + '\')">Çağır</button>'
               + '<button class="row-btn del" onclick="msg(\'delsaved:' + i + '\')">Sil</button></div></div>';
          }
          sl.innerHTML = h;
        }
      }
      var bc = document.getElementById('bmCount'); if (bc) bc.textContent = bms.length;
      var bl = document.getElementById('bmList');
      if (bl) {
        if (!bms.length) bl.innerHTML = '<div class="empty-row">Kayıtlı konum yok.</div>';
        else {
          var bh = '';
          for (var j = 0; j < bms.length; j++) {
            bh += '<div class="flat-row"><div class="flat-main"><div class="flat-title">' + esc(bms[j].name) + '</div></div>'
                + '<div class="flat-acts"><button class="row-btn" onclick="msg(\'tpbm:' + j + '\')">Git</button></div></div>';
          }
          bl.innerHTML = bh;
        }
      }
    }

    function toggleVehFav(idx, name) {
      if (vehFavs[idx]) delete vehFavs[idx]; else vehFavs[idx] = name;
      try { localStorage.setItem('kc_veh_favs_v1', JSON.stringify(vehFavs)); } catch(e) {}
      renderVehResults();
    }
    function pickVehCat(cat) {
      vehCat = cat;
      var pills = document.querySelectorAll('#vehCatBar .cat-pill');
      for (var i = 0; i < pills.length; i++) pills[i].classList.toggle('active', pills[i].getAttribute('data-cat') === cat);
      if (cat && cat !== '__fav__') msg('searchveh:' + cat);
      else onVehSearch();
    }
    function applyVehResults(items) { lastVehItems = items || []; renderVehResults(); }
    function renderVehResults() {
      var el = document.getElementById('vehResults');
      if (!el) return;
      var list = lastVehItems;
      if (vehCat === '__fav__') {
        list = [];
        for (var k in vehFavs) { if (vehFavs.hasOwnProperty(k)) list.push({ idx: parseInt(k,10), name: vehFavs[k], cat: 'Favori' }); }
      }
      if (!list.length) { el.innerHTML = '<div class="empty-row">Sonuç bulunamadı.</div>'; return; }
      var h = '';
      for (var i = 0; i < list.length; i++) {
        var it = list[i], isF = !!vehFavs[it.idx];
        h += '<div class="flat-row"><div class="flat-main"><div class="flat-title">' + esc(it.name) + '</div>'
           + (it.cat ? '<div class="flat-sub">' + esc(it.cat) + '</div>' : '')
           + '</div><div class="flat-acts">'
           + '<button class="star-btn' + (isF ? ' fav' : '') + '" onclick="toggleVehFav(' + it.idx + ',\'' + esc(it.name).replace(/'/g, "\\'") + '\')" title="Favori"><svg viewBox="0 0 24 24" fill="' + (isF ? 'currentColor' : 'none') + '" stroke="currentColor" stroke-width="1.9"><polygon points="12 2 15.1 8.3 22 9.3 17 14.1 18.2 21 12 17.7 5.8 21 7 14.1 2 9.3 8.9 8.3 12 2"/></svg></button>'
           + '<button class="row-btn" onclick="msg(\'spawnveh:' + it.idx + '\')">Çağır</button></div></div>';
      }
      el.innerHTML = h;
    }

    function applyLocResults(items) {
      var el = document.getElementById('locResults');
      if (!el) return;
      if (!items || !items.length) { el.innerHTML = '<div class="empty-row">Sonuç bulunamadı.</div>'; return; }
      var h = '';
      for (var i = 0; i < items.length; i++) {
        var it = items[i];
        var dist = typeof it.dist === 'number' ? (it.dist < 1000 ? Math.round(it.dist) + ' m' : (it.dist / 1000).toFixed(1) + ' km') : '';
        h += '<div class="flat-row"><div class="flat-main"><div class="flat-title">' + esc(it.name) + '</div>'
           + (dist ? '<div class="flat-sub">' + dist + '</div>' : '')
           + '</div><div class="flat-acts"><button class="row-btn" onclick="msg(\'tploc:' + esc(it.name).replace(/'/g, "\\'") + '\')">Git</button></div></div>';
      }
      el.innerHTML = h;
    }

    /* Pull-down gesture from top-right of Home to open Control Center */
    (function(){
      var startY = null;
      document.addEventListener('pointerdown', function(e) {
        if (e.clientY <= 72 && e.clientX >= window.innerWidth * 0.45) startY = e.clientY;
        else startY = null;
      });
      document.addEventListener('pointermove', function(e) {
        if (startY !== null && e.clientY - startY > 36) {
          startY = null;
          toggleCC(true);
        }
      });
      document.addEventListener('pointerup', function() { startY = null; });
    })();

    function toggleBmForm() {
      var r = document.getElementById('bmSaveRow');
      if (!r) return;
      var show = (r.style.display === 'none');
      r.style.display = show ? 'flex' : 'none';
      if (show) { var i = document.getElementById('bmNameInput'); if (i) i.focus(); }
    }
    function saveCurBm() {
      var i = document.getElementById('bmNameInput');
      msg('savebm:' + (i ? i.value.trim() : ''));
      if (i) { i.value = ''; i.blur(); }
      var r = document.getElementById('bmSaveRow'); if (r) r.style.display = 'none';
    }
    var spotData = { vehs:[], locs:[] };
    function onSpotlightInput(val) {
      var q = (val || '').trim();
      var drop = document.getElementById('spotDrop');
      if (!drop) return;
)HTML";
const wchar_t* kHomeHtml_23 = LR"HTML(      if (!q) { drop.classList.remove('open'); drop.innerHTML = ''; return; }
      renderSpotlight(q);
      if (spotTimer) clearTimeout(spotTimer);
      spotTimer = setTimeout(function(){ msg('spotlight:' + q); }, 110);
    }
    function closeSpotlight() {
      var d = document.getElementById('spotDrop'); if (d) d.classList.remove('open');
      var inp = document.getElementById('homeUrl'); if (inp) { inp.value = ''; inp.blur(); }
    }
    function renderSpotlight(q) {
      var drop = document.getElementById('spotDrop'); if (!drop) return;
      var low = q.toLowerCase(), h = '';
      for (var i = 0; i < CHEAT_CATALOG.length; i++) {
        var c = CHEAT_CATALOG[i];
        if (c.title.toLowerCase().indexOf(low) !== -1 || c.sub.toLowerCase().indexOf(low) !== -1) {
          var onclk = c.isSys ? (c.action === 'settings' ? 'toggleSettings(true)' : 'msg(\'carplay:1\')') : ('msg(\'' + c.action + '\')');
          var tag = c.isSys ? 'Aç' : 'Aç / Kapa';
          h += '<button class="spot-item" onclick="' + onclk + '; closeSpotlight()"><span class="spot-title">' + esc(c.title) + '</span><span class="spot-tag">' + tag + '</span></button>';
        }
      }
      for (var wk in WEATHER_NAMES) {
        if (WEATHER_NAMES[wk].toLowerCase().indexOf(low) !== -1) {
          h += '<button class="spot-item" onclick="pickWeather(\'' + wk + '\'); closeSpotlight()"><span class="spot-title">Hava: ' + esc(WEATHER_NAMES[wk]) + '</span><span class="spot-tag">Uygula</span></button>';
        }
      }
      for (var v = 0; v < (spotData.vehs || []).length; v++) {
        var vv = spotData.vehs[v];
        h += '<button class="spot-item" onclick="msg(\'spawnveh:' + vv.idx + '\'); closeSpotlight()"><span class="spot-title">' + esc(vv.name) + '</span><span class="spot-tag">Çağır</span></button>';
      }
      for (var l = 0; l < (spotData.locs || []).length; l++) {
        var ll = spotData.locs[l];
        h += '<button class="spot-item" onclick="msg(\'tploc:' + esc(ll.name).replace(/'/g, "\\'") + '\'); closeSpotlight()"><span class="spot-title">' + esc(ll.name) + '</span><span class="spot-tag">Işınlan</span></button>';
      }
      h += '<button class="spot-item" onclick="goHomeUrl(); closeSpotlight()"><span class="spot-title">Web: ' + esc(q) + '</span><span class="spot-tag">Aç</span></button>';
      drop.innerHTML = h;
      drop.classList.add('open');
    }
    document.addEventListener('click', function(e) {
      if (e.target && e.target.closest && e.target.closest('button, .app-slot, .cat-pill, .tab-btn, .seg-btn, .cc-tile, .toggle, .swatch, .wp-card, .preset-btn, .spot-item, .cp-m.click, [role="button"], input[type="checkbox"]')) playClickSfx();
      var sw = document.querySelector('.spot-wrap');
      if (sw && !sw.contains(e.target)) { var d = document.getElementById('spotDrop'); if (d) d.classList.remove('open'); }
    }, true);

    if (window.chrome && window.chrome.webview) {
      window.chrome.webview.addEventListener('message', function(ev) {
        var d = ev.data;
        if (typeof d === 'string') { try { d = JSON.parse(d); } catch(e) { return; } }
        if (!d || !d.type) return;
        if (d.type === 'tel') setCpTelemetry(d.s, d.r, d.g, d.h, d.z, d.m, d.f);
        else if (d.type === 'state') applyState(d);
        else if (d.type === 'nowplaying') applyNowPlaying(d);
        else if (d.type === 'garage') applyGarage(d);
        else if (d.type === 'vehresults') applyVehResults(d.items);
        else if (d.type === 'locresults') applyLocResults(d.items);
        else if (d.type === 'spotlight') { spotData = d; var inp = document.getElementById('homeUrl'); if (inp && inp.value.trim()) renderSpotlight(inp.value.trim()); }
        else if (d.type === 'toast') showToast(d.text);
      });
    }

    /* Smart Keyboard Focus / Passthrough for Home OS inputs */
    (function(){
      function isEditable(el) {
        if (!el) return false;
        var tag = (el.tagName || '').toUpperCase();
        if (tag === 'TEXTAREA') return true;
        if (tag === 'INPUT') {
          var t = (el.type || 'text').toLowerCase();
          return t !== 'range' && t !== 'button' && t !== 'submit' && t !== 'checkbox' && t !== 'radio';
        }
        return false;
      }
      document.addEventListener('focusin', function(e) {
        if (isEditable(e.target)) msg('inputfocus:1');
      }, true);
      document.addEventListener('focusout', function() {
        setTimeout(function(){ if (!isEditable(document.activeElement)) msg('inputfocus:0'); }, 30);
      }, true);
      document.addEventListener('keydown', function(e) {
        if ((e.key === 'Escape' || e.key === 'Enter') && isEditable(document.activeElement)) {
          if (e.key === 'Escape') { document.activeElement.blur(); msg('inputfocus:0'); }
          else { setTimeout(function(){ if (document.activeElement) document.activeElement.blur(); msg('inputfocus:0'); }, 15); }
        }
      }, true);
      document.addEventListener('pointerdown', function(e) {
        if (!isEditable(e.target) && isEditable(document.activeElement)) {
          document.activeElement.blur();
          msg('inputfocus:0');
        }
      }, true);
    })();

    function initApp() {
      loadTheme();
      loadSlots();
      renderSlots();
      msg('ready');
    }
    if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', initApp);
    else initApp();
  </script>
</body>
</html>)HTML";
const std::wstring& getHomeHtml() {
    static const std::wstring html = []() {
        std::wstring out;
        out.reserve(122405);
        out += kHomeHtml_0;
        out += kHomeHtml_1;
        out += kHomeHtml_2;
        out += kHomeHtml_3;
        out += kHomeHtml_4;
        out += kHomeHtml_5;
        out += kHomeHtml_6;
        out += kHomeHtml_7;
        out += kHomeHtml_8;
        out += kHomeHtml_9;
        out += kHomeHtml_10;
        out += kHomeHtml_11;
        out += kHomeHtml_12;
        out += kHomeHtml_13;
        out += kHomeHtml_14;
        out += kHomeHtml_15;
        out += kHomeHtml_16;
        out += kHomeHtml_17;
        out += kHomeHtml_18;
        out += kHomeHtml_19;
        out += kHomeHtml_20;
        out += kHomeHtml_21;
        out += kHomeHtml_22;
        out += kHomeHtml_23;
        auto replaceAll = [](std::wstring& s, const std::wstring& from, const std::wstring& to) {
            size_t pos = 0;
            while ((pos = s.find(from, pos)) != std::wstring::npos) {
                s.replace(pos, from.size(), to);
                pos += to.size();
            }
        };
        replaceAll(out, L"__WALLPAPER__", phone_assets::wallpaperDataUri());
        replaceAll(out, L"__VICEBADGE__", phone_assets::viceBadgeDataUri());
        return out;
    }();
    return html;
}

std::wstring buildStateJson() {
    PhoneSyncState st{};
    {
        std::lock_guard<std::mutex> lk(g_stateMtx);
        st = g_sharedState;
    }
    std::wstring lc = escapeJsonWide(utf8ToWide(st.lastCarName));
    std::wstring aw = escapeJsonWide(utf8ToWide(st.activeWeather));
    wchar_t buf[1536]{};
    swprintf_s(buf,
               L"{\"type\":\"state\",\"god\":%s,\"neverWanted\":%s,\"stamina\":%s,\"noRagdoll\":%s,"
               L"\"superjump\":%s,\"fastrun\":%s,\"invisible\":%s,\"policeignore\":%s,"
               L"\"moongravity\":%s,\"noclip\":%s,\"freecam\":%s,\"clockFrozen\":%s,\"infammo\":%s,\"explosiveammo\":%s,"
               L"\"inVehicle\":%s,\"hasLastCar\":%s,\"lastCar\":\"%s\",\"weather\":\"%s\",\"wanted\":%d,"
               L"\"speed\":%d,\"rpm\":%d,\"clockGame\":%s,\"autoCarPlay\":%s,\"actionMode\":%d,\"dimCarPlay\":%s,\"dimMenu\":%s,\"landscape\":%s,\"carplay\":%s,"
               L"\"hour\":%d,\"minute\":%d,\"scale\":%d,\"webZoom\":%d,\"volume\":%d,\"hotkey\":%d,\"brightness\":%d,\"opacity\":%d,\"cpOpacity\":%d,\"hoverLock\":%s,\"driveMode\":%d}",
               st.god ? L"true" : L"false",
               st.neverWanted ? L"true" : L"false",
               st.stamina ? L"true" : L"false",
               st.noRagdoll ? L"true" : L"false",
               st.superJump ? L"true" : L"false",
               st.fastRun ? L"true" : L"false",
               st.invisible ? L"true" : L"false",
               st.policeIgnore ? L"true" : L"false",
               st.moonGravity ? L"true" : L"false",
               st.noclipOn ? L"true" : L"false",
               st.freecamOn ? L"true" : L"false",
               st.clockFrozen ? L"true" : L"false",
               st.infAmmo ? L"true" : L"false",
               st.explosiveAmmo ? L"true" : L"false",
               st.inVehicle ? L"true" : L"false",
               st.hasLastCar ? L"true" : L"false",
               lc.c_str(),
               aw.c_str(),
               st.wantedLevel,
               st.speedKmh,
               st.rpmPct,
               g_clockGame.load(std::memory_order_relaxed) ? L"true" : L"false",
               g_autoCarPlay.load(std::memory_order_relaxed) ? L"true" : L"false",
               g_actionMode.load(std::memory_order_relaxed),
               g_dimCarPlay.load(std::memory_order_relaxed) ? L"true" : L"false",
               g_dimMenuOpen.load(std::memory_order_relaxed) ? L"true" : L"false",
               g_landscapeMode.load(std::memory_order_relaxed) ? L"true" : L"false",
               g_carPlayMode.load(std::memory_order_relaxed) ? L"true" : L"false",
               st.clockHour,
               st.clockMinute,
               g_scalePct.load(std::memory_order_relaxed),
               g_webZoomPct.load(std::memory_order_relaxed),
               g_mediaVolumePct.load(std::memory_order_relaxed),
               g_hotkeyVk.load(std::memory_order_relaxed),
               g_brightnessPct.load(std::memory_order_relaxed),
               g_opacityPct.load(std::memory_order_relaxed),
               g_carPlayOpacityPct.load(std::memory_order_relaxed),
               g_hoverMouseLock.load(std::memory_order_relaxed) ? L"true" : L"false",
               g_driveMode.load(std::memory_order_relaxed));
    return std::wstring(buf);
}

std::wstring buildNowPlayingJson() {
    std::wstring ttl = escapeJsonWide(g_nowPlayingTitle);
    std::wstring artst = escapeJsonWide(g_nowPlayingArtist);
    std::wstring art = escapeJsonWide(g_nowPlayingArt);
    std::wstring out = L"{\"type\":\"nowplaying\",\"hasTab\":";
    out += g_hasWebTab ? L"true" : L"false";
    out += L",\"playing\":";
    out += g_nowPlayingActive ? L"true" : L"false";
    out += L",\"progress\":" + std::to_wstring(g_nowPlayingProgress);
    out += L",\"title\":\"" + ttl + L"\",\"artist\":\"" + artst + L"\",\"art\":\"" + art + L"\"}";
    return out;
}

void drainOutboundJson() {
    if (!g_homeView) return;
    std::queue<std::wstring> batch;
    {
        std::lock_guard<std::mutex> lk(g_jsonMtx);
        std::swap(batch, g_outboundJson);
    }
    while (!batch.empty()) {
        g_homeView->PostWebMessageAsJson(batch.front().c_str());
        batch.pop();
    }
}

const wchar_t* kNowPlayingScript = LR"JS(
(function() {
  if (window.top !== window || !location.hostname) return;
  if (window.__kcNowPlayingInit) return;
  window.__kcNowPlayingInit = true;
  try {
    var st = document.createElement('style');
    st.textContent = '::-webkit-scrollbar{width:4px;height:4px}::-webkit-scrollbar-track{background:transparent}::-webkit-scrollbar-thumb{background:rgba(255,255,255,0.22);border-radius:999px}';
    (document.head || document.documentElement).appendChild(st);
  } catch (_) {}
  var lastPayload = '';
  function cleanTitle(t) {
    if (!t) return '';
    t = t.replace(/^\(\d+\)\s*/, '');
    t = t.replace(/\s*[-–—|]\s*(YouTube Music|YouTube|Twitch|SoundCloud|Spotify).*$/i, '');
    return t.trim();
  }
  function probe() {
    if (!window.chrome || !window.chrome.webview) return;
    var title = '', artist = '', art = '', prog = 0, playing = false;
    try {
      var media = document.querySelectorAll('video, audio');
      for (var i = 0; i < media.length; i++) {
        if (typeof window.__kcVol === 'number') {
          var tv = Math.max(0, Math.min(1, window.__kcVol));
          if (Math.abs(media[i].volume - tv) > 0.02) media[i].volume = tv;
          media[i].muted = (tv <= 0.001);
        }
        if (!media[i].paused && !media[i].ended && media[i].readyState > 1) {
          playing = true;
        }
        if (media[i].duration && isFinite(media[i].duration) && media[i].duration > 0) {
          prog = Math.max(0, Math.min(100, Math.round((media[i].currentTime / media[i].duration) * 100)));
        }
      }
      if (navigator.mediaSession && navigator.mediaSession.metadata && navigator.mediaSession.metadata.title) {
        var md = navigator.mediaSession.metadata;
        title = md.title || '';
        artist = md.artist || '';
        if (md.artwork && md.artwork.length) art = md.artwork[md.artwork.length - 1].src || '';
      }
      if (!title) {
        var yt = document.querySelector('ytmusic-player-bar .title, h1.ytd-watch-metadata yt-formatted-string');
        if (yt && yt.textContent) title = yt.textContent.trim();
      }
      if (!artist) {
        var ya = document.querySelector('ytmusic-player-bar .byline, #owner #channel-name a');
        if (ya && ya.textContent) artist = ya.textContent.trim();
      }
      if (!title) title = cleanTitle(document.title);
    } catch (_) {}
    var s = function(x) { return String(x || '').replace(/\|/g, ' ').trim(); };
    title = s(title).slice(0, 88);
    artist = s(artist).slice(0, 64);
    art = s(art).slice(0, 260);
    var payload = 'kastcity:np2:' + (playing ? '1' : '0') + '|' + prog + '|' + title + '|' + artist + '|' + art;
    if (payload !== lastPayload) {
      lastPayload = payload;
      window.chrome.webview.postMessage(payload);
    }
  }
  setInterval(probe, 1200);
  function isEditable(el) {
    if (!el) return false;
    if (el.isContentEditable) return true;
    var tag = (el.tagName || "").toUpperCase();
    if (tag === "TEXTAREA") return true;
    if (tag === "INPUT") {
      var t = (el.type || "text").toLowerCase();
      return t !== "range" && t !== "button" && t !== "submit" && t !== "checkbox" && t !== "radio";
    }
    return false;
  }
  function postInputFocus(on) {
    if (window.chrome && window.chrome.webview) window.chrome.webview.postMessage("kastcity:inputfocus:" + (on ? "1" : "0"));
  }
  document.addEventListener('focusin', function(e){ if (isEditable(e.target)) postInputFocus(true); }, true);
  document.addEventListener('focusout', function(e){
    setTimeout(function(){ if (!isEditable(document.activeElement)) postInputFocus(false); }, 30);
  }, true);
  document.addEventListener('keydown', function(e){
    if (e.key === 'Escape' && isEditable(document.activeElement)) {
      try { document.activeElement.blur(); } catch(_) {}
      postInputFocus(false);
    }
  }, true);
  document.addEventListener('pointerdown', function(e){
    if (!isEditable(e.target) && isEditable(document.activeElement)) {
      try { document.activeElement.blur(); } catch(_) {}
      postInputFocus(false);
    }
  }, true);
  document.addEventListener('play', probe, true);
  document.addEventListener('pause', probe, true);
  setTimeout(probe, 600);
})();
)JS";

const wchar_t* kTogglePlayPauseScript = LR"JS(
(function() {
  var btn = document.querySelector('#play-pause-button, .ytp-play-button, button[data-a-target="player-play-pause-button"]');
  if (btn) { btn.click(); return; }
  var m = document.querySelector('video, audio');
  if (m) { if (m.paused) m.play(); else m.pause(); }
})();
)JS";

const wchar_t* kPrevTrackScript = LR"JS(
(function() {
  var btn = document.querySelector('.previous-button, .ytp-prev-button, tp-yt-paper-icon-button.previous-button');
  if (btn) { btn.click(); return; }
  var m = document.querySelector('video, audio');
  if (m) m.currentTime = 0;
})();
)JS";

const wchar_t* kNextTrackScript = LR"JS(
(function() {
  var btn = document.querySelector('.next-button, .ytp-next-button, tp-yt-paper-icon-button.next-button');
  if (btn) { btn.click(); return; }
  var m = document.querySelector('video, audio');
  if (m && m.duration) m.currentTime = Math.max(0, m.duration - 0.5);
})();
)JS";

void updateLayout(bool repositionToCorner, bool forceReset = false);

void ensureCursorShownAndCentered(int x, int y, int w, int h) {
    if (!g_hasSavedCursorPos) {
        if (GetCursorPos(&g_savedCursorPos)) {
            g_hasSavedCursorPos = true;
        }
    }
    ClipCursor(nullptr);
    for (int i = 0; i < 8; ++i) {
        int cnt = ShowCursor(TRUE);
        ++g_cursorShowBoost;
        if (cnt >= 0) break;
    }
    int cx = x + std::max(1, w) / 2;
    int cy = y + std::max(1, h) / 2;
    SetCursorPos(cx, cy);
    SetCursor(LoadCursor(nullptr, IDC_ARROW));
}

void restoreCursorAndGameFocus() {
    while (g_cursorShowBoost > 0) {
        ShowCursor(FALSE);
        --g_cursorShowBoost;
    }
    if (g_hasSavedCursorPos) {
        SetCursorPos(g_savedCursorPos.x, g_savedCursorPos.y);
        g_hasSavedCursorPos = false;
    }
    if (!g_gameHwnd || !IsWindow(g_gameHwnd)) g_gameHwnd = findGameWindow();
    HWND fg = GetForegroundWindow();
    if (g_gameHwnd && IsWindow(g_gameHwnd) && !IsIconic(g_gameHwnd) && isPhoneRelatedWindow(fg)) {
        forceForegroundWindow(g_gameHwnd);
        g_lastFocusReturnMs = GetTickCount64();
    }
}

void applyWebZoom() {
    if (g_ctrl) {
        int zp = std::max(50, std::min(100, g_webZoomPct.load(std::memory_order_relaxed)));
        g_ctrl->put_ZoomFactor(double(zp) / 100.0);
    }
}

void applyWebVolume() {
    if (!g_webview) return;
    int vp = std::max(0, std::min(100, g_mediaVolumePct.load(std::memory_order_relaxed)));
    wchar_t js[320]{};
    swprintf_s(js,
               L"(function(v){window.__kcVol=v;document.querySelectorAll('video,audio').forEach(function(m){"
               L"try{m.volume=v;m.muted=(v<=0.001);}catch(_){}});})(%.3f);",
               double(vp) / 100.0);
    g_webview->ExecuteScript(js, nullptr);
}

bool isVideoHostUrl(const std::wstring& url) {
    if (url.empty()) return false;
    std::wstring low = url;
    for (wchar_t& c : low) if (c >= L'A' && c <= L'Z') c = wchar_t(c - L'A' + L'a');
    return low.find(L"youtube.com") != std::wstring::npos ||
           low.find(L"youtu.be") != std::wstring::npos ||
           low.find(L"twitch.tv") != std::wstring::npos ||
           low.find(L"kick.com") != std::wstring::npos ||
           low.find(L"vimeo.com") != std::wstring::npos ||
           low.find(L"netflix.com") != std::wstring::npos ||
           low.find(L"dailymotion.com") != std::wstring::npos;
}

bool isVideoModeActive() {
    return !g_isHomePage && (g_nowPlayingActive || isVideoHostUrl(g_webUrl));
}

void applyWebBrightness() {
    if (!g_webview) return;
    int target = isVideoModeActive() ? 100 : std::max(40, std::min(100, g_brightnessPct.load(std::memory_order_relaxed)));
    wchar_t js[256]{};
    swprintf_s(js, L"(function(){var r=document.documentElement;if(!r)return;r.style.transition='filter 0.25s ease';r.style.filter=(%d<100)?'brightness(%.2f)':'';})();",
               target, double(target) / 100.0);
    g_webview->ExecuteScript(js, nullptr);
}

void applyWindowAlpha(int pct) {
    if (!g_phoneHwnd || !IsWindow(g_phoneHwnd)) return;
    int p = std::max(35, std::min(100, pct));
    BYTE alpha = static_cast<BYTE>(MulDiv(p, 255, 100));
    SetLayeredWindowAttributes(g_phoneHwnd, 0, alpha, LWA_ALPHA);
}

int computeTargetOpacityPct() {
    int baseOp = std::max(35, std::min(100, g_opacityPct.load(std::memory_order_relaxed)));
    const bool menuDim = g_dimMenuOpen.load(std::memory_order_relaxed) && g_menuDimActive.load(std::memory_order_relaxed);
    const bool carPlayDim = g_dimCarPlay.load(std::memory_order_relaxed) && g_carPlayMode.load(std::memory_order_relaxed);
    const bool actionDim = (g_actionMode.load(std::memory_order_relaxed) == 1) && g_actionDimActive.load(std::memory_order_relaxed);
    int cpOp = std::max(35, std::min(100, g_carPlayOpacityPct.load(std::memory_order_relaxed)));
    int target = baseOp;
    if (menuDim) {
        target = std::min(baseOp, 52);
    } else if (isVideoModeActive()) {
        target = 100;
    } else if (carPlayDim) {
        target = std::min(baseOp, cpOp);
    } else if (actionDim) {
        target = std::min(baseOp, 62);
    }
    return target;
}

void stepOpacityTransition(bool immediate) {
    if (!immediate && g_animDir != 0) return;
    int target = computeTargetOpacityPct();
    if (immediate) {
        g_curOpacityPct = float(target);
        applyWindowAlpha(target);
        return;
    }
    float diff = float(target) - g_curOpacityPct;
    if (diff > -0.6f && diff < 0.6f) {
        if (int(g_curOpacityPct) != target) {
            g_curOpacityPct = float(target);
            applyWindowAlpha(target);
        }
        return;
    }
    g_curOpacityPct += diff * 0.28f;
    applyWindowAlpha(int(g_curOpacityPct + 0.5f));
}

void returnFocusToGameOnce(bool forceNow = false) {
    g_textInputActive.store(false, std::memory_order_relaxed);
    g_returnFocusToGameAtMs = 0;
    if (!g_gameHwnd || !IsWindow(g_gameHwnd)) g_gameHwnd = findGameWindow();
    HWND fg = GetForegroundWindow();
    const ULONGLONG now = GetTickCount64();
    if (g_gameHwnd && IsWindow(g_gameHwnd) && !IsIconic(g_gameHwnd) && isPhoneRelatedWindow(fg)) {
        if (forceNow || (now - g_lastFocusReturnMs >= 600)) {
            forceForegroundWindow(g_gameHwnd);
            g_lastFocusReturnMs = now;
        } else {
            g_returnFocusToGameAtMs = g_lastFocusReturnMs + 600;
        }
    }
    if (g_phoneHwnd && IsWindow(g_phoneHwnd) && !g_temporarilyDemoted &&
        (g_open.load(std::memory_order_relaxed) || g_miniMode.load(std::memory_order_relaxed))) {
        SetWindowPos(g_phoneHwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

std::wstring extractHostLower(const std::wstring& url) {
    size_t pos = url.find(L"://");
    size_t start = (pos == std::wstring::npos) ? 0 : pos + 3;
    size_t end = url.find_first_of(L"/?#", start);
    std::wstring host = (end == std::wstring::npos) ? url.substr(start) : url.substr(start, end - start);
    for (wchar_t& c : host) {
        if (c >= L'A' && c <= L'Z') c = wchar_t(c - L'A' + L'a');
    }
    return host;
}

void pushNowPlayingToHome() {
    if (g_homeView) {
        g_homeView->PostWebMessageAsJson(buildNowPlayingJson().c_str());
    }
    if (g_phoneHwnd && IsWindow(g_phoneHwnd)) {
        InvalidateRect(g_phoneHwnd, nullptr, FALSE);
    }
}

std::wstring readClipboardText() {
    std::wstring res;
    if (!OpenClipboard(g_phoneHwnd)) return res;
    HANDLE hData = GetClipboardData(CF_UNICODETEXT);
    if (hData) {
        const wchar_t* psz = static_cast<const wchar_t*>(GlobalLock(hData));
        if (psz) {
            res.assign(psz, wcsnlen(psz, 1024));
            GlobalUnlock(hData);
        }
    }
    CloseClipboard();
    while (!res.empty() && (res.back() == L'\r' || res.back() == L'\n' || res.back() == L' ')) res.pop_back();
    size_t st = 0;
    while (st < res.size() && (res[st] == L'\r' || res[st] == L'\n' || res[st] == L' ')) ++st;
    return res.substr(st);
}

void setUrlBarOpen(bool open) {
    if (g_isHomePage) open = false;
    if (g_urlBarOpen == open) return;
    g_urlBarOpen = open;
    updateLayout(false);
    if (open && g_urlEdit) {
        g_textInputActive.store(true, std::memory_order_relaxed);
        forceForegroundWindow(g_phoneHwnd);
        SetFocus(g_urlEdit);
    } else if (!open) {
        returnFocusToGameOnce();
    }
}

void transitionDisplayMode(bool landscape, bool carplay, bool homePage, bool forceReset) {
    const bool finalLand = carplay ? true : landscape;
    const bool finalHome = carplay ? true : homePage;
    g_carPlayMode.store(carplay, std::memory_order_relaxed);
    g_landscapeMode.store(finalLand, std::memory_order_relaxed);
    g_isHomePage = finalHome;
    if (finalHome) g_urlBarOpen = false;
    {
        std::lock_guard<std::mutex> lk(g_stateMtx);
        g_sharedState.landscape = finalLand;
        g_sharedState.carplay = carplay;
    }
    if (forceReset) {
        g_layoutCache.valid = false;
    }
    updateLayout(!g_customMoved, forceReset);
    if (g_phoneHwnd && IsWindow(g_phoneHwnd)) {
        RECT wr{};
        if (g_customMoved && GetWindowRect(g_phoneHwnd, &wr)) {
            g_savedPosX = wr.left;
            g_savedPosY = wr.top;
            g_hasSavedPos = true;
        }
        RedrawWindow(g_phoneHwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_NOERASE);
    }
    enqueueJsonToPhone(buildStateJson());
    pushNowPlayingToHome();
}

void setCarPlayMode(bool on) {
    if (on) {
        transitionDisplayMode(true, true, true, true);
    } else {
        transitionDisplayMode(false, false, true, true);
    }
    stepOpacityTransition(false);
    pushAction("kastcity:syncstate");
}

void showHomeTab() {
    g_isHomePage = true;
    g_urlBarOpen = false;
    if (g_urlEdit) SetWindowTextW(g_urlEdit, L"kastcity.os");
    g_textInputActive.store(false, std::memory_order_relaxed);
    g_returnFocusToGameAtMs = 0;
    if (g_landscapeMode.load(std::memory_order_relaxed) && !g_carPlayMode.load(std::memory_order_relaxed)) {
        transitionDisplayMode(false, false, true, true);
        return;
    }
    updateLayout(false);
    pushNowPlayingToHome();
    enqueueJsonToPhone(buildStateJson());
}

void showWebTab() {
    if (!g_hasWebTab || !g_webview) return;
    const bool leftCarPlay = g_carPlayMode.exchange(false, std::memory_order_relaxed);
    g_isHomePage = false;
    g_urlBarOpen = false;
    if (g_urlEdit) {
        SetWindowTextW(g_urlEdit, g_webUrl.empty() ? L"https://www.google.com" : g_webUrl.c_str());
    }
    applyWebZoom();
    applyWebBrightness();
    g_textInputActive.store(false, std::memory_order_relaxed);
    g_returnFocusToGameAtMs = 0;
    updateLayout(false);
    if (leftCarPlay) {
        enqueueJsonToPhone(buildStateJson());
        pushAction("kastcity:syncstate");
    }
}

void navigateUrlOrSearch(const std::wstring& raw, bool reuseIfSameHost = false) {
    if (raw.empty()) return;
    if (raw == L"kastcity://home" || raw == L"kastcity.os") {
        showHomeTab();
        return;
    }
    if (!g_webview) return;
    std::wstring u = raw;
    if (u.find(L"://") == std::wstring::npos) {
        if (u.find(L'.') != std::wstring::npos && u.find(L' ') == std::wstring::npos) {
            u = L"https://" + u;
        } else {
            std::wstring q;
            for (wchar_t c : u) q += (c == L' ' ? L'+' : c);
            u = L"https://www.google.com/search?q=" + q;
        }
    }
    if (reuseIfSameHost && g_hasWebTab && !g_webUrl.empty()) {
        std::wstring hNew = extractHostLower(u);
        std::wstring hCur = extractHostLower(g_webUrl);
        if (!hNew.empty() && hNew == hCur) {
            showWebTab();
            return;
        }
    }
    const bool leftCarPlay = g_carPlayMode.exchange(false, std::memory_order_relaxed);
    g_hasWebTab = true;
    g_webUrl = u;
    g_isHomePage = false;
    g_urlBarOpen = false;
    if (g_urlEdit) SetWindowTextW(g_urlEdit, u.c_str());
    applyWebZoom();
    g_webview->Navigate(u.c_str());
    applyWebBrightness();
    g_textInputActive.store(false, std::memory_order_relaxed);
    g_returnFocusToGameAtMs = 0;
    updateLayout(false);
    pushNowPlayingToHome();
    if (leftCarPlay) {
        enqueueJsonToPhone(buildStateJson());
        pushAction("kastcity:syncstate");
    }
}

void applyRoundedRegion(HWND hwnd, int w, int h, int cornerDiam, bool flatTop) {
    if (!hwnd || w <= 0 || h <= 0) return;
    HRGN rgn = CreateRoundRectRgn(0, 0, w + 1, h + 1, cornerDiam, cornerDiam);
    if (!rgn) return;
    if (flatTop && cornerDiam > 0) {
        HRGN topRect = CreateRectRgn(0, 0, w + 1, std::min(h, cornerDiam));
        if (topRect) {
            CombineRgn(rgn, rgn, topRect, RGN_OR);
            DeleteObject(topRect);
        }
    }
    if (SetWindowRgn(hwnd, rgn, TRUE) == 0) {
        DeleteObject(rgn);
    }
}

void clampToMonitorWorkArea(int& x, int& y, int pw, int ph, HWND refHwnd) {
    HMONITOR mon = MonitorFromWindow(refHwnd ? refHwnd : g_phoneHwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!mon || !GetMonitorInfoW(mon, &mi)) return;

    RECT bounds = mi.rcWork;
    if (g_gameHwnd && IsWindow(g_gameHwnd) && !IsIconic(g_gameHwnd)) {
        RECT cr{};
        if (GetClientRect(g_gameHwnd, &cr) && cr.right >= 640 && cr.bottom >= 480) {
            POINT tl{cr.left, cr.top}, br{cr.right, cr.bottom};
            ClientToScreen(g_gameHwnd, &tl);
            ClientToScreen(g_gameHwnd, &br);
            RECT gameRc{tl.x, tl.y, br.x, br.y};
            RECT inter{};
            if (IntersectRect(&inter, &bounds, &gameRc) && (inter.right - inter.left) >= pw + dp(32) && (inter.bottom - inter.top) >= ph + dp(32)) {
                bounds = inter;
            }
        }
    }
    const int margin = dp(16);
    int minX = bounds.left + margin;
    int maxX = std::max(minX, int(bounds.right) - pw - margin);
    int minY = bounds.top + margin;
    int maxY = std::max(minY, int(bounds.bottom) - ph - margin);
    x = std::max(minX, std::min(maxX, x));
    y = std::max(minY, std::min(maxY, y));
}

void updateLayout(bool repositionToCorner, bool forceReset) {
    if (!g_phoneHwnd) return;
    if (!g_gameHwnd || !IsWindow(g_gameHwnd)) g_gameHwnd = findGameWindow();

    UINT newDpi = queryWindowDpi(g_gameHwnd ? g_gameHwnd : g_phoneHwnd);
    if (newDpi != g_dpi) {
        g_dpi = newDpi;
        recreateFonts();
        forceReset = true;
    }

    const bool mini = g_miniMode.load(std::memory_order_relaxed);
    if (mini) {
        const bool exp = g_miniHovered || g_draggingMiniVol || g_miniCursorMode.load(std::memory_order_relaxed);
        const int mw = dp(exp ? kBaseMiniExpandW : kBaseMiniCompactW);
        const int mh = dp(kBaseMiniH);
        int x = 100, y = 40;
        if (g_gameHwnd && !IsIconic(g_gameHwnd)) {
            RECT cr{};
            if (GetClientRect(g_gameHwnd, &cr) && cr.right >= 640) {
                POINT tl{cr.left, cr.top};
                POINT br{cr.right, cr.bottom};
                ClientToScreen(g_gameHwnd, &tl);
                ClientToScreen(g_gameHwnd, &br);
                x = br.x - mw - dp(20);
                y = tl.y + dp(20);
            }
        }
        clampToMonitorWorkArea(x, y, mw, mh, g_gameHwnd ? g_gameHwnd : g_phoneHwnd);

        HWND zOrder = g_temporarilyDemoted ? HWND_NOTOPMOST : HWND_TOPMOST;
        const int miniCorner = dp(16);
        const bool needMove = forceReset || !g_layoutCache.valid || !g_layoutCache.mini ||
                              g_layoutCache.px != x || g_layoutCache.py != y ||
                              g_layoutCache.pw != mw || g_layoutCache.ph != mh ||
                              g_layoutCache.zOrder != zOrder;
        const bool needRgn = forceReset || !g_layoutCache.valid || !g_layoutCache.mini ||
                             g_layoutCache.pw != mw || g_layoutCache.ph != mh ||
                             g_layoutCache.outerCorner != miniCorner;
        if (needMove) {
            SetWindowPos(g_phoneHwnd, zOrder, x, y, mw, mh, SWP_NOACTIVATE);
        }
        if (needRgn) {
            applyRoundedRegion(g_phoneHwnd, mw, mh, miniCorner, false);
        }

        if (forceReset || !g_layoutCache.valid || !g_layoutCache.mini || g_layoutCache.hasWebTab != g_hasWebTab) {
            if (g_urlEdit) ShowWindow(g_urlEdit, SW_HIDE);
            if (g_homeHostHwnd) ShowWindow(g_homeHostHwnd, SW_HIDE);
            if (g_homeCtrl) g_homeCtrl->put_IsVisible(FALSE);
            if (g_webHostHwnd) {
                MoveWindow(g_webHostHwnd, -10, -10, 1, 1, FALSE);
                ShowWindow(g_webHostHwnd, g_hasWebTab ? SW_SHOWNOACTIVATE : SW_HIDE);
            }
            if (g_ctrl) g_ctrl->put_IsVisible(g_hasWebTab ? TRUE : FALSE);
        }
        g_layoutCache.valid = true;
        g_layoutCache.mini = true;
        g_layoutCache.hasWebTab = g_hasWebTab;
        g_layoutCache.zOrder = zOrder;
        g_layoutCache.px = x; g_layoutCache.py = y; g_layoutCache.pw = mw; g_layoutCache.ph = mh;
        g_layoutCache.outerCorner = miniCorner;

        g_hitBtns.clear();
        const int cy = (mh - dp(2)) / 2;
        const int closeW = dp(24);
        const int expW = dp(24);
        const int ppSz = dp(28);
        const int closeX = mw - dp(8) - closeW;
        const int expX = closeX - dp(4) - expW;
        const int ppX = expX - dp(6) - ppSz;

        g_hitBtns.push_back({kHitMiniClose, {closeX, cy - closeW / 2, closeX + closeW, cy + closeW / 2}});
        g_hitBtns.push_back({kHitMiniExpand, {expX, cy - expW / 2, expX + expW, cy + expW / 2}});
        g_hitBtns.push_back({kHitMiniPlayPause, {ppX, cy - ppSz / 2, ppX + ppSz, cy + ppSz / 2}});

        int dragRight = ppX - dp(6);
        if (exp) {
            const int volW = dp(62);
            const int muteW = dp(20);
            const int skipW = dp(22);
            const int volX = ppX - dp(8) - volW;
            const int muteX = volX - dp(4) - muteW;
            const int nextX = muteX - dp(4) - skipW;
            const int prevX = nextX - dp(2) - skipW;
            g_miniVolTrackRc = {volX + dp(4), cy - dp(2), volX + volW - dp(4), cy + dp(2)};
            g_hitBtns.push_back({kHitMiniVol, {volX, cy - dp(12), volX + volW, cy + dp(12)}});
            g_hitBtns.push_back({kHitMiniMute, {muteX, cy - dp(12), muteX + muteW, cy + dp(12)}});
            g_hitBtns.push_back({kHitMiniNext, {nextX, cy - dp(12), nextX + skipW, cy + dp(12)}});
            g_hitBtns.push_back({kHitMiniPrev, {prevX, cy - dp(12), prevX + skipW, cy + dp(12)}});
            dragRight = prevX - dp(6);
        } else {
            g_miniVolTrackRc = {0, 0, 0, 0};
        }
        g_hitBtns.push_back({kHitMiniDrag, {0, 0, dragRight, mh}});

        InvalidateRect(g_phoneHwnd, nullptr, FALSE);
        return;
    }

    // Full phone layout: URL bar hidden by default (only opens on demand when !g_isHomePage && g_urlBarOpen)
    const bool showUrlBar = (!g_isHomePage && g_urlBarOpen);
    if (g_urlEdit) ShowWindow(g_urlEdit, showUrlBar ? SW_SHOW : SW_HIDE);

    const bool land = g_landscapeMode.load(std::memory_order_relaxed);
    RECT wr{};
    GetWindowRect(g_phoneHwnd, &wr);
    int pw = land ? sdp(560) : sdp(360);
    int ph = land ? sdp(336) : sdp(670);
    int x = g_hasSavedPos ? g_savedPosX : wr.left;
    int y = g_hasSavedPos ? g_savedPosY : wr.top;

    if (g_gameHwnd && !IsIconic(g_gameHwnd)) {
        RECT cr{};
        if (GetClientRect(g_gameHwnd, &cr) && cr.right >= 640 && cr.bottom >= 480) {
            POINT tl{cr.left, cr.top};
            POINT br{cr.right, cr.bottom};
            ClientToScreen(g_gameHwnd, &tl);
            ClientToScreen(g_gameHwnd, &br);
            int gw = br.x - tl.x;
            int gh = br.y - tl.y;
            int sc = std::max(85, std::min(115, g_scalePct.load(std::memory_order_relaxed)));
            if (land) {
                int baseW = std::max(dp(480), std::min(dp(600), int(gw * 0.37f)));
                pw = MulDiv(baseW, sc, 100);
                ph = std::max(dp(295), int(pw * 0.60f));
            } else {
                int baseH = std::max(dp(520), std::min(dp(730), int(gh * 0.71f)));
                ph = MulDiv(baseH, sc, 100);
                pw = std::max(dp(304), int(ph * 0.545f));
            }
            if (repositionToCorner && !g_customMoved) {
                x = br.x - pw - dp(24);
                y = br.y - ph - dp(24);
            }
        }
    }

    clampToMonitorWorkArea(x, y, pw, ph, g_gameHwnd ? g_gameHwnd : g_phoneHwnd);

    const int bezel = dp(kBaseBezel);
    const int statusH = land ? dp(kBaseLandStatusH) : dp(kBaseStatusH);
    const int leftSafe = land ? dp(kBaseLandLeftSafe) : 0;
    const int navH = showUrlBar ? dp(kBaseNavH) : 0;
    const int topChrome = statusH + navH;
    const int bottomBar = dp(kBaseBottomBar);

    HWND zOrder = g_temporarilyDemoted ? HWND_NOTOPMOST : HWND_TOPMOST;
    const int outerCorner = dp(kBaseOuterCorner);
    const bool needOuterMove = forceReset || !g_layoutCache.valid || g_layoutCache.mini ||
                               g_layoutCache.px != x || g_layoutCache.py != y ||
                               g_layoutCache.pw != pw || g_layoutCache.ph != ph ||
                               g_layoutCache.zOrder != zOrder;
    const bool needOuterRgn = forceReset || !g_layoutCache.valid || g_layoutCache.mini ||
                              g_layoutCache.pw != pw || g_layoutCache.ph != ph ||
                              g_layoutCache.outerCorner != outerCorner;
    if (needOuterMove) {
        SetWindowPos(g_phoneHwnd, zOrder, x, y, pw, ph, SWP_NOACTIVATE);
    }
    if (needOuterRgn) {
        applyRoundedRegion(g_phoneHwnd, pw, ph, outerCorner, false);
    }

    g_hitBtns.clear();

    // Status-bar buttons: LEFT (next to clock) = Link/URL toggle + Rotate; RIGHT = Mini + Close (28x28, 8px gap)
    {
        const int sbBtn = dp(28);
        const int sbGap = dp(8);
        const int sbY = (statusH - sbBtn) / 2 + dp(1);
        const int leftStart = bezel + leftSafe + dp(56);
        int curX = leftStart;
        if (!g_isHomePage) {
            g_hitBtns.push_back({kHitUrlToggle, {curX, sbY, curX + sbBtn, sbY + sbBtn}});
            curX += sbBtn + sbGap;
            g_hitBtns.push_back({kHitRotate, {curX, sbY, curX + sbBtn, sbY + sbBtn}});
            curX += sbBtn + sbGap;
        }
        if (land) {
            g_hitBtns.push_back({kHitCarPlay, {curX, sbY, curX + dp(56), sbY + sbBtn}});
        }
        const int closeX = pw - bezel - dp(10) - sbBtn;
        const int miniX = closeX - sbGap - sbBtn;
        g_hitBtns.push_back({kHitMini, {miniX, sbY, miniX + sbBtn, sbY + sbBtn}});
        g_hitBtns.push_back({kHitClose, {closeX, sbY, closeX + sbBtn, sbY + sbBtn}});
    }

    // Optional drop-down URL bar hitboxes (only when opened!)
    if (showUrlBar) {
        const int navY = statusH + dp(5);
        const int btnH = dp(26);
        const int btnW = dp(26);
        const int gap = dp(4);

        int leftX = bezel + leftSafe + dp(6);
        g_hitBtns.push_back({kHitBack, {leftX, navY, leftX + btnW, navY + btnH}});
        leftX += btnW + gap;
        g_hitBtns.push_back({kHitReload, {leftX, navY, leftX + btnW, navY + btnH}});
        leftX += btnW + gap;
        g_hitBtns.push_back({kHitHome, {leftX, navY, leftX + btnW, navY + btnH}});
        leftX += btnW + dp(6);

        const int pasteW = dp(28);
        const int goW = dp(26);
        const int pasteX = pw - bezel - dp(6) - pasteW;
        const int goX = pasteX - gap - goW;
        const int pillX = leftX;
        const int pillW = std::max(dp(64), goX - pillX - dp(6));
        g_urlPillRc = {pillX, navY, pillX + pillW, navY + btnH};

        g_hitBtns.push_back({kHitGo, {goX, navY, goX + goW, navY + btnH}});
        g_hitBtns.push_back({kHitPasteGo, {pasteX, navY, pasteX + pasteW, navY + btnH}});

        if (g_urlEdit) {
            int editH = dp(16);
            int editY = navY + (btnH - editH) / 2;
            MoveWindow(g_urlEdit, pillX + dp(7), editY, std::max(dp(28), pillW - dp(14)), editH, TRUE);
        }
    } else {
        g_urlPillRc = {0, 0, 0, 0};
    }

    g_hitBtns.push_back({kHitHomeBar, {pw / 2 - dp(56), ph - bottomBar, pw / 2 + dp(56), ph - dp(2)}});

    // Dynamic Island hitbox: top-center in Portrait, LEFT vertical pill in Landscape!
    if (g_isHomePage && g_hasWebTab) {
        if (land) {
            int islW = dp(22);
            int islH = dp(96);
            int islX = bezel + dp(5);
            int islY = (ph - islH) / 2;
            g_hitBtns.push_back({kHitIsland, {islX, islY, islX + islW, islY + islH}});
        } else {
            int islW = dp(104);
            int islH = dp(22);
            int islX = (pw - islW) / 2;
            int islY = dp(8);
            g_hitBtns.push_back({kHitIsland, {islX, islY, islX + islW, islY + islH}});
        }
    }
    g_hitBtns.push_back({kHitDrag, {0, 0, pw, statusH}});

    const int innerInset = bezel + dp(1);
    const int webLeft = innerInset + leftSafe;
    const int webTop = topChrome + dp(1);
    const int webBottom = ph - bottomBar;
    g_webHostRc = {webLeft, webTop, pw - innerInset, std::max(webTop + dp(40), webBottom)};
    const int webW = g_webHostRc.right - g_webHostRc.left;
    const int webH = g_webHostRc.bottom - g_webHostRc.top;

    const bool phoneVisible = g_open.load(std::memory_order_relaxed) && !g_temporarilyDemoted;
    const int innerCorner = dp(kBaseInnerCorner - 6);
    const bool modeSwitched = forceReset || !g_layoutCache.valid || g_layoutCache.mini ||
                              g_layoutCache.homePage != g_isHomePage ||
                              g_layoutCache.phoneVisible != phoneVisible ||
                              g_layoutCache.hasWebTab != g_hasWebTab;
    RECT bounds{0, 0, webW, webH};
    if (g_isHomePage) {
        const bool homeGeomChanged = modeSwitched ||
                                     g_layoutCache.homeX != g_webHostRc.left || g_layoutCache.homeY != g_webHostRc.top ||
                                     g_layoutCache.homeW != webW || g_layoutCache.homeH != webH ||
                                     g_layoutCache.homeCorner != innerCorner;
        if (g_homeHostHwnd) {
            if (homeGeomChanged) {
                MoveWindow(g_homeHostHwnd, g_webHostRc.left, g_webHostRc.top, webW, webH, TRUE);
                applyRoundedRegion(g_homeHostHwnd, webW, webH, innerCorner, true);
            }
            if (modeSwitched) ShowWindow(g_homeHostHwnd, SW_SHOWNOACTIVATE);
        }
        if (g_homeCtrl) {
            if (forceReset || g_layoutCache.homeBoundsW != webW || g_layoutCache.homeBoundsH != webH) {
                g_homeCtrl->put_Bounds(bounds);
                g_layoutCache.homeBoundsW = webW;
                g_layoutCache.homeBoundsH = webH;
            }
            if (modeSwitched) g_homeCtrl->put_IsVisible(phoneVisible ? TRUE : FALSE);
            if (homeGeomChanged || needOuterMove) g_homeCtrl->NotifyParentWindowPositionChanged();
        }
        if (modeSwitched) {
            if (g_webHostHwnd) {
                MoveWindow(g_webHostHwnd, -10, -10, 1, 1, FALSE);
                ShowWindow(g_webHostHwnd, (phoneVisible && g_hasWebTab) ? SW_SHOWNOACTIVATE : SW_HIDE);
            }
            if (g_ctrl) {
                g_ctrl->put_IsVisible((phoneVisible && g_hasWebTab) ? TRUE : FALSE);
            }
        }
        g_layoutCache.homeX = g_webHostRc.left; g_layoutCache.homeY = g_webHostRc.top;
        g_layoutCache.homeW = webW; g_layoutCache.homeH = webH; g_layoutCache.homeCorner = innerCorner;
    } else {
        const bool webGeomChanged = modeSwitched ||
                                    g_layoutCache.webX != g_webHostRc.left || g_layoutCache.webY != g_webHostRc.top ||
                                    g_layoutCache.webW != webW || g_layoutCache.webH != webH ||
                                    g_layoutCache.webCorner != innerCorner;
        if (modeSwitched) {
            if (g_homeHostHwnd) ShowWindow(g_homeHostHwnd, SW_HIDE);
            if (g_homeCtrl) g_homeCtrl->put_IsVisible(FALSE);
        }
        if (g_webHostHwnd) {
            if (webGeomChanged) {
                MoveWindow(g_webHostHwnd, g_webHostRc.left, g_webHostRc.top, webW, webH, TRUE);
                applyRoundedRegion(g_webHostHwnd, webW, webH, innerCorner, true);
            }
            if (modeSwitched) ShowWindow(g_webHostHwnd, SW_SHOWNOACTIVATE);
        }
        if (g_ctrl) {
            if (forceReset || g_layoutCache.webBoundsW != webW || g_layoutCache.webBoundsH != webH) {
                g_ctrl->put_Bounds(bounds);
                g_layoutCache.webBoundsW = webW;
                g_layoutCache.webBoundsH = webH;
            }
            if (modeSwitched) g_ctrl->put_IsVisible(phoneVisible ? TRUE : FALSE);
            if (webGeomChanged || needOuterMove) g_ctrl->NotifyParentWindowPositionChanged();
        }
        g_layoutCache.webX = g_webHostRc.left; g_layoutCache.webY = g_webHostRc.top;
        g_layoutCache.webW = webW; g_layoutCache.webH = webH; g_layoutCache.webCorner = innerCorner;
    }
    g_layoutCache.valid = true;
    g_layoutCache.mini = false;
    g_layoutCache.homePage = g_isHomePage;
    g_layoutCache.phoneVisible = phoneVisible;
    g_layoutCache.hasWebTab = g_hasWebTab;
    g_layoutCache.zOrder = zOrder;
    g_layoutCache.px = x; g_layoutCache.py = y; g_layoutCache.pw = pw; g_layoutCache.ph = ph;
    g_layoutCache.outerCorner = outerCorner;

    if (needOuterMove || needOuterRgn || modeSwitched || forceReset) {
        InvalidateRect(g_phoneHwnd, nullptr, FALSE);
    }
}

void drawRoundRect(HDC hdc, RECT rc, int radius, COLORREF fill, COLORREF border, int borderW = 1) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = borderW > 0 ? CreatePen(PS_SOLID, borderW, border)
                           : static_cast<HPEN>(GetStockObject(NULL_PEN));
    HGDIOBJ oldBr = SelectObject(hdc, br);
    HGDIOBJ oldPen = SelectObject(hdc, pen);
    RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, radius, radius);
    SelectObject(hdc, oldPen);
    SelectObject(hdc, oldBr);
    if (borderW > 0) DeleteObject(pen);
    DeleteObject(br);
}

void paintPhoneChrome(HWND hwnd, HDC targetDc) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    const int w = rc.right;
    const int h = rc.bottom;
    if (w <= 0 || h <= 0) return;

    if (!g_backDc || !g_backBmp || g_backW != w || g_backH != h) {
        if (g_backBmp) { DeleteObject(g_backBmp); g_backBmp = nullptr; }
        if (g_backDc) { DeleteDC(g_backDc); g_backDc = nullptr; }
        g_backDc = CreateCompatibleDC(targetDc);
        if (!g_backDc) return;
        g_backBmp = CreateCompatibleBitmap(targetDc, w, h);
        if (!g_backBmp) {
            DeleteDC(g_backDc);
            g_backDc = nullptr;
            return;
        }
        g_backW = w;
        g_backH = h;
    }
    HDC memDc = g_backDc;
    HGDIOBJ oldBmp = SelectObject(memDc, g_backBmp);
    HGDIOBJ oldFont = SelectObject(memDc, g_fontUi ? g_fontUi : static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT)));
    HGDIOBJ oldPen = SelectObject(memDc, GetStockObject(NULL_PEN));
    HGDIOBJ oldBr = SelectObject(memDc, GetStockObject(NULL_BRUSH));

    SetBkMode(memDc, TRANSPARENT);

    // Animated equalizer bar heights (live when playing, low static when paused)
    int eqH[3] = {dp(2), dp(2), dp(2)};
    if (g_nowPlayingActive) {
        static const int kPat[6][3] = {
            {9, 5, 7}, {5, 10, 4}, {8, 6, 9}, {4, 9, 6}, {10, 4, 8}, {6, 8, 5}
        };
        const int* row = kPat[(g_eqTick / 2) % 6];
        eqH[0] = dp(row[0]);
        eqH[1] = dp(row[1]);
        eqH[2] = dp(row[2]);
    }

    if (g_miniMode.load(std::memory_order_relaxed)) {
        // Game-HUD Toast Mini-Player (matte charcoal, sharp 10px corners, flush 2px bottom progress bar)
        RECT full{0, 0, w, h};
        FillRect(memDc, &full, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        const bool miniCur = g_miniCursorMode.load(std::memory_order_relaxed);
        drawRoundRect(memDc, {0, 0, w, h}, dp(16), RGB(16, 17, 22), miniCur ? RGB(217, 119, 6) : RGB(44, 46, 56), 1);

        // Left square album/equalizer badge (32x32, sharp 6px radius)
        const int artSz = dp(32);
        const int artX = dp(9);
        const int artY = (h - dp(2) - artSz) / 2;
        drawRoundRect(memDc, {artX, artY, artX + artSz, artY + artSz}, dp(8), RGB(26, 28, 36), RGB(52, 54, 66), 1);
        {
            const int eqX = artX + dp(9);
            const int eqBase = artY + artSz - dp(9);
            COLORREF eqCol = g_nowPlayingActive ? RGB(236, 236, 244) : RGB(118, 122, 138);
            for (int i = 0; i < 3; ++i) {
                int bx = eqX + i * dp(5);
                int bh = std::min(dp(14), eqH[i] + dp(2));
                RECT br{bx, eqBase - bh, bx + dp(3), eqBase};
                HBRUSH b = CreateSolidBrush(eqCol);
                FillRect(memDc, &br, b);
                DeleteObject(b);
            }
        }

        int textRight = dp(180);
        for (const auto& b : g_hitBtns) {
            if (b.id == kHitMiniDrag) { textRight = b.rc.right; break; }
        }
        std::wstring titleStr;
        std::wstring artistStr;
        if (GetTickCount64() < g_miniVolToastUntilMs) {
            int vp = g_mediaVolumePct.load(std::memory_order_relaxed);
            titleStr = (vp == 0) ? L"Ses Kapalı" : (L"Ses: %" + std::to_wstring(vp));
            artistStr = g_nowPlayingTitle.empty() ? L"Vice Phone" : g_nowPlayingTitle;
        } else if (g_miniCursorMode.load(std::memory_order_relaxed)) {
            titleStr = g_nowPlayingTitle.empty() ? L"Mini Oynatıcı" : g_nowPlayingTitle;
            artistStr = L"İmleç Açık • Alt+M / ESC: Çık";
        } else {
            titleStr = g_nowPlayingTitle.empty() ? L"Vice Phone" : g_nowPlayingTitle;
            artistStr = g_nowPlayingArtist.empty() ? L"Alt+M: İmleç • Alt+Space: Oynat" : g_nowPlayingArtist;
        }
        const int tx = artX + artSz + dp(10);
        SelectObject(memDc, g_fontBold);
        SetTextColor(memDc, RGB(244, 245, 248));
        RECT tRc{tx, dp(8), textRight, dp(26)};
        DrawTextW(memDc, titleStr.c_str(), -1, &tRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        SelectObject(memDc, g_fontSmall);
        SetTextColor(memDc, RGB(144, 148, 162));
        RECT aRc{tx, dp(25), textRight, dp(41)};
        DrawTextW(memDc, artistStr.c_str(), -1, &aRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        // Vector HUD controls
        for (const auto& b : g_hitBtns) {
            int cx = (b.rc.left + b.rc.right) / 2;
            int cy = (b.rc.top + b.rc.bottom) / 2;
            bool hov = (g_hoverHit == b.id);

            if (b.id == kHitMiniPrev || b.id == kHitMiniNext) {
                COLORREF col = hov ? RGB(255, 255, 255) : RGB(186, 190, 204);
                HBRUSH br = CreateSolidBrush(col);
                HGDIOBJ pb = SelectObject(memDc, br);
                SelectObject(memDc, GetStockObject(NULL_PEN));
                if (b.id == kHitMiniPrev) {
                    RECT bar{cx - dp(5), cy - dp(4), cx - dp(3), cy + dp(4)};
                    FillRect(memDc, &bar, br);
                    POINT tri[3] = {{cx - dp(2), cy}, {cx + dp(5), cy - dp(4)}, {cx + dp(5), cy + dp(4)}};
                    Polygon(memDc, tri, 3);
                } else {
                    POINT tri[3] = {{cx - dp(5), cy - dp(4)}, {cx - dp(5), cy + dp(4)}, {cx + dp(2), cy}};
                    Polygon(memDc, tri, 3);
                    RECT bar{cx + dp(3), cy - dp(4), cx + dp(5), cy + dp(4)};
                    FillRect(memDc, &bar, br);
                }
                SelectObject(memDc, pb);
                DeleteObject(br);
            } else if (b.id == kHitMiniMute) {
                int vp = g_mediaVolumePct.load(std::memory_order_relaxed);
                COLORREF col = hov ? RGB(255, 255, 255) : (vp == 0 ? RGB(239, 68, 68) : RGB(176, 180, 194));
                HBRUSH br = CreateSolidBrush(col);
                HGDIOBJ pb = SelectObject(memDc, br);
                SelectObject(memDc, GetStockObject(NULL_PEN));
                POINT spk[5] = {
                    {cx - dp(5), cy - dp(2)}, {cx - dp(2), cy - dp(2)}, {cx + dp(2), cy - dp(5)},
                    {cx + dp(2), cy + dp(5)}, {cx - dp(2), cy + dp(2)}
                };
                Polygon(memDc, spk, 5);
                RECT base{cx - dp(5), cy - dp(2), cx - dp(2), cy + dp(2)};
                FillRect(memDc, &base, br);
                SelectObject(memDc, pb);
                DeleteObject(br);
            } else if (b.id == kHitMiniVol) {
                int vp = std::max(0, std::min(100, g_mediaVolumePct.load(std::memory_order_relaxed)));
                int tw = std::max(1, int(g_miniVolTrackRc.right - g_miniVolTrackRc.left));
                int fillW = MulDiv(tw, vp, 100);
                drawRoundRect(memDc, g_miniVolTrackRc, dp(4), RGB(44, 46, 56), RGB(44, 46, 56), 0);
                if (fillW > 0) {
                    RECT fRc{g_miniVolTrackRc.left, g_miniVolTrackRc.top, g_miniVolTrackRc.left + fillW, g_miniVolTrackRc.bottom};
                    drawRoundRect(memDc, fRc, dp(4), RGB(236, 236, 244), RGB(236, 236, 244), 0);
                }
                int kx = g_miniVolTrackRc.left + fillW;
                int kr = dp(4);
                drawRoundRect(memDc, {kx - kr, cy - kr, kx + kr, cy + kr}, kr * 2, RGB(255, 255, 255), RGB(60, 62, 74), 1);
            } else if (b.id == kHitMiniPlayPause) {
                drawRoundRect(memDc, b.rc, dp(8), hov ? RGB(42, 44, 56) : RGB(28, 30, 38), RGB(54, 56, 68), 1);
                HBRUSH icBr = CreateSolidBrush(RGB(246, 247, 250));
                HGDIOBJ prevB = SelectObject(memDc, icBr);
                SelectObject(memDc, GetStockObject(NULL_PEN));
                if (g_nowPlayingActive) {
                    int bw = std::max(2, dp(3));
                    int bh = dp(10);
                    int sp = std::max(2, dp(3));
                    RECT r1{cx - sp / 2 - bw, cy - bh / 2, cx - sp / 2, cy + bh / 2};
                    RECT r2{cx + (sp + 1) / 2, cy - bh / 2, cx + (sp + 1) / 2 + bw, cy + bh / 2};
                    FillRect(memDc, &r1, icBr);
                    FillRect(memDc, &r2, icBr);
                } else {
                    POINT tri[3] = {{cx - dp(3), cy - dp(5)}, {cx - dp(3), cy + dp(5)}, {cx + dp(5), cy}};
                    Polygon(memDc, tri, 3);
                }
                SelectObject(memDc, prevB);
                DeleteObject(icBr);
            } else if (b.id == kHitMiniExpand) {
                HPEN ep = CreatePen(PS_SOLID, std::max(1, dp(1)), hov ? RGB(255, 255, 255) : RGB(180, 184, 198));
                HGDIOBJ pp = SelectObject(memDc, ep);
                int r = dp(4);
                MoveToEx(memDc, cx - r, cy - r, nullptr); LineTo(memDc, cx - dp(1), cy - dp(1));
                MoveToEx(memDc, cx - r, cy - r, nullptr); LineTo(memDc, cx - r + dp(3), cy - r);
                MoveToEx(memDc, cx - r, cy - r, nullptr); LineTo(memDc, cx - r, cy - r + dp(3));
                MoveToEx(memDc, cx + r, cy + r, nullptr); LineTo(memDc, cx + dp(1), cy + dp(1));
                MoveToEx(memDc, cx + r, cy + r, nullptr); LineTo(memDc, cx + r - dp(3), cy + r);
                MoveToEx(memDc, cx + r, cy + r, nullptr); LineTo(memDc, cx + r, cy + r - dp(3));
                SelectObject(memDc, pp);
                DeleteObject(ep);
            } else if (b.id == kHitMiniClose) {
                HPEN xp = CreatePen(PS_SOLID, std::max(1, dp(1)), hov ? RGB(248, 113, 113) : RGB(152, 156, 172));
                HGDIOBJ pp = SelectObject(memDc, xp);
                int r = dp(4);
                MoveToEx(memDc, cx - r, cy - r, nullptr); LineTo(memDc, cx + r + 1, cy + r + 1);
                MoveToEx(memDc, cx + r, cy - r, nullptr); LineTo(memDc, cx - r - 1, cy + r + 1);
                SelectObject(memDc, pp);
                DeleteObject(xp);
            }
        }

        // Flush 2px progress bar locked directly to bottom: 0, left: 0 (clipped by window region)
        {
            const int py = h - dp(2);
            RECT track{0, py, w, h};
            HBRUSH tb = CreateSolidBrush(RGB(34, 36, 44));
            FillRect(memDc, &track, tb);
            DeleteObject(tb);
            int prog = g_nowPlayingActive ? std::max(3, g_nowPlayingProgress) : g_nowPlayingProgress;
            int fw = MulDiv(w, prog, 100);
            if (fw > 0) {
                RECT progRc{0, py, fw, h};
                HBRUSH pb = CreateSolidBrush(RGB(236, 236, 246));
                FillRect(memDc, &progRc, pb);
                DeleteObject(pb);
            }
        }

        BitBlt(targetDc, 0, 0, w, h, memDc, 0, 0, SRCCOPY);
        SelectObject(memDc, oldBr);
        SelectObject(memDc, oldPen);
        SelectObject(memDc, oldFont);
        SelectObject(memDc, oldBmp);
        return;
    }

    const bool land = g_landscapeMode.load(std::memory_order_relaxed);
    const bool showUrlBar = (!g_isHomePage && g_urlBarOpen);
    const int bezel = dp(kBaseBezel);
    const int statusH = land ? dp(kBaseLandStatusH) : dp(kBaseStatusH);
    const int navH = showUrlBar ? dp(kBaseNavH) : 0;
    const int topChrome = statusH + navH;

    // Matte titanium chassis (no artificial neon glows)
    RECT full{0, 0, w, h};
    FillRect(memDc, &full, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
    drawRoundRect(memDc, {0, 0, w, h}, dp(kBaseOuterCorner), RGB(18, 18, 22), RGB(58, 60, 68), 1);
    drawRoundRect(memDc, {2, 2, w - 2, h - 2}, dp(kBaseOuterCorner - 4), RGB(11, 11, 14), RGB(28, 29, 34), 1);

    // Inner OLED glass screen surface
    drawRoundRect(memDc, {bezel, dp(5), w - bezel, h - dp(6)}, dp(kBaseInnerCorner), RGB(9, 9, 12), RGB(30, 31, 38), 1);

    // Status bar: Game Clock (default) or Real Clock
    wchar_t clockBuf[16]{};
    if (g_clockGame.load(std::memory_order_relaxed)) {
        int gh = 12, gm = 0;
        {
            std::lock_guard<std::mutex> lk(g_stateMtx);
            gh = g_sharedState.clockHour;
            gm = g_sharedState.clockMinute;
        }
        swprintf_s(clockBuf, L"%02d:%02d", gh, gm);
    } else {
        SYSTEMTIME st{};
        GetLocalTime(&st);
        swprintf_s(clockBuf, L"%02d:%02d", st.wHour, st.wMinute);
    }
    SelectObject(memDc, g_fontBold);
    SetTextColor(memDc, RGB(238, 239, 244));
    const int clkLeft = bezel + (land ? dp(kBaseLandLeftSafe + 6) : dp(14));
    RECT clkRc{clkLeft, dp(5), clkLeft + dp(52), statusH};
    DrawTextW(memDc, clockBuf, -1, &clkRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // Physical Dynamic Island: pure matte black (#000000) with ultra-subtle natural edge
    if (land) {
        // Landscape: vertical pill docked on the LEFT physical bezel!
        int islW = dp(22);
        int islH = dp(96);
        int islX = bezel + dp(5);
        int islY = (h - islH) / 2;
        bool hov = (g_hoverHit == kHitIsland);
        drawRoundRect(memDc, {islX, islY, islX + islW, islY + islH}, islW, RGB(0, 0, 0),
                      hov ? RGB(74, 76, 88) : RGB(28, 29, 34), 1);

        // Camera lens near top of vertical pill
        HBRUSH lensBr = CreateSolidBrush(RGB(22, 26, 38));
        HGDIOBJ prevB = SelectObject(memDc, lensBr);
        SelectObject(memDc, GetStockObject(NULL_PEN));
        int d = dp(8);
        Ellipse(memDc, islX + (islW - d) / 2, islY + dp(10), islX + (islW + d) / 2, islY + dp(10) + d);
        SelectObject(memDc, prevB);
        DeleteObject(lensBr);

        // Compact equalizer bars near bottom of vertical pill when media tab active
        if (g_hasWebTab) {
            int eqX = islX + dp(5);
            int eqBase = islY + islH - dp(12);
            COLORREF ec = g_nowPlayingActive ? RGB(232, 234, 242) : RGB(96, 100, 114);
            for (int i = 0; i < 3; ++i) {
                int bx = eqX + i * dp(4);
                int bh = std::min(dp(10), eqH[i]);
                RECT br{bx, eqBase - bh, bx + dp(2), eqBase};
                HBRUSH b = CreateSolidBrush(ec);
                FillRect(memDc, &br, b);
                DeleteObject(b);
            }
        }
    } else {
        // Portrait Dynamic Island (expands cleanly for 2.2s on live action toast)
        const bool hasIslandToast = (GetTickCount64() < g_islandToastUntilMs.load(std::memory_order_relaxed));
        int islW = hasIslandToast ? std::min(w - dp(148), dp(176)) : dp(96);
        int islH = dp(24);
        int islX = (w - islW) / 2;
        int islY = (statusH - islH) / 2 + dp(1);
        bool hov = (g_hoverHit == kHitIsland);
        drawRoundRect(memDc, {islX, islY, islX + islW, islY + islH}, islH, RGB(0, 0, 0),
                      hasIslandToast ? RGB(86, 90, 106) : (hov ? RGB(74, 76, 88) : RGB(28, 29, 34)), 1);

        if (hasIslandToast) {
            std::wstring toastMsg;
            {
                std::lock_guard<std::mutex> lk(g_islandMtx);
                toastMsg = g_islandToastText;
            }
            HBRUSH dotBr = CreateSolidBrush(RGB(16, 185, 129));
            HGDIOBJ pb = SelectObject(memDc, dotBr);
            SelectObject(memDc, GetStockObject(NULL_PEN));
            int dd = dp(6);
            Ellipse(memDc, islX + dp(9), islY + (islH - dd) / 2, islX + dp(9) + dd, islY + (islH + dd) / 2);
            SelectObject(memDc, pb);
            DeleteObject(dotBr);
            SelectObject(memDc, g_fontSmall);
            SetTextColor(memDc, RGB(244, 245, 248));
            RECT tr{islX + dp(19), islY, islX + islW - dp(8), islY + islH};
            DrawTextW(memDc, toastMsg.c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        } else {
            HBRUSH lensBr = CreateSolidBrush(RGB(22, 26, 38));
            HGDIOBJ prevB = SelectObject(memDc, lensBr);
            SelectObject(memDc, GetStockObject(NULL_PEN));
            int d = dp(8);
            Ellipse(memDc, islX + dp(10), islY + (islH - d) / 2, islX + dp(10) + d, islY + (islH + d) / 2);
            SelectObject(memDc, prevB);
            DeleteObject(lensBr);

            if (g_hasWebTab) {
                int eqX = islX + islW - dp(23);
                int eqBase = islY + islH - dp(6);
                COLORREF ec = g_nowPlayingActive ? RGB(232, 234, 242) : RGB(96, 100, 114);
                for (int i = 0; i < 3; ++i) {
                    int bx = eqX + i * dp(4);
                    int bh = std::min(dp(10), eqH[i]);
                    RECT br{bx, eqBase - bh, bx + dp(2), eqBase};
                    HBRUSH b = CreateSolidBrush(ec);
                    FillRect(memDc, &br, b);
                    DeleteObject(b);
                }
            }
        }
    }

    // Status-bar action buttons: Left = Link + Rotate (web pages), Right = Mini + Close (28x28, 8px gap)
    {
        auto drawTopBtn = [&](HitId id, const wchar_t* sym, bool active, bool danger) {
            for (const auto& b : g_hitBtns) {
                if (b.id != id) continue;
                bool hov = (g_hoverHit == id);
                COLORREF bg = danger ? (hov ? RGB(128, 32, 44) : RGB(36, 20, 24))
                                     : (active ? RGB(44, 46, 58) : (hov ? RGB(32, 34, 42) : RGB(20, 21, 26)));
                COLORREF br = danger ? (hov ? RGB(180, 56, 72) : RGB(78, 34, 42))
                                     : (active ? RGB(110, 114, 128) : RGB(42, 44, 54));
                COLORREF fg = danger ? RGB(248, 174, 184) : ((hov || active) ? RGB(250, 250, 254) : RGB(196, 200, 214));
                drawRoundRect(memDc, b.rc, dp(7), bg, br, 1);
                SelectObject(memDc, g_fontUi);
                SetTextColor(memDc, fg);
                RECT tr = b.rc;
                DrawTextW(memDc, sym, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                break;
            }
        };
        if (!g_isHomePage) {
            drawTopBtn(kHitUrlToggle, L"≡", g_urlBarOpen, false);
            drawTopBtn(kHitRotate, L"⟳", land, false);
        }
        if (land) {
            drawTopBtn(kHitCarPlay, g_carPlayMode.load(std::memory_order_relaxed) ? L"Normal" : L"CarPlay",
                       g_carPlayMode.load(std::memory_order_relaxed), false);
        }
        drawTopBtn(kHitMini, L"—", false, false);
        drawTopBtn(kHitClose, L"✕", false, true);
    }

    // Optional drop-down URL bar (only visible when user toggles it open on a web page)
    if (showUrlBar) {
        RECT barBg{bezel + (land ? dp(kBaseLandLeftSafe) : 0) + dp(2), statusH + dp(1), w - bezel - dp(2), topChrome};
        HBRUSH bgBr = CreateSolidBrush(RGB(17, 18, 23));
        FillRect(memDc, &barBg, bgBr);
        DeleteObject(bgBr);

        COLORREF pillBorder = g_urlFocused ? RGB(180, 184, 198) : RGB(46, 48, 58);
        drawRoundRect(memDc, g_urlPillRc, dp(8), RGB(24, 25, 32), pillBorder, 1);

        auto drawBtn = [&](HitId id, const wchar_t* label, COLORREF baseBg, COLORREF hoverBg, COLORREF txtCol) {
            for (const auto& b : g_hitBtns) {
                if (b.id != id) continue;
                bool hov = (g_hoverHit == id);
                drawRoundRect(memDc, b.rc, dp(7), hov ? hoverBg : baseBg, hov ? RGB(86, 90, 104) : RGB(44, 46, 56), 1);
                SelectObject(memDc, g_fontUi);
                SetTextColor(memDc, txtCol);
                RECT tr = b.rc;
                DrawTextW(memDc, label, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                break;
            }
        };

        drawBtn(kHitBack, L"‹", RGB(24, 25, 32), RGB(40, 42, 52), RGB(228, 230, 238));
        drawBtn(kHitReload, L"↻", RGB(24, 25, 32), RGB(40, 42, 52), RGB(214, 216, 226));
        drawBtn(kHitHome, L"⌂", RGB(24, 25, 32), RGB(40, 42, 52), RGB(228, 230, 238));
        drawBtn(kHitGo, L"→", RGB(46, 48, 60), RGB(68, 72, 88), RGB(255, 255, 255));
        drawBtn(kHitPasteGo, L"⎘", RGB(28, 30, 38), RGB(46, 48, 60), RGB(228, 230, 238));
    }

    // Bottom Home Indicator pill
    int barW = dp(96);
    int barH = dp(4);
    int barX = (w - barW) / 2;
    int barY = h - dp(12);
    COLORREF barCol = (g_hoverHit == kHitHomeBar) ? RGB(236, 238, 244) : RGB(114, 118, 130);
    drawRoundRect(memDc, {barX, barY, barX + barW, barY + barH}, barH, barCol, barCol, 0);

    BitBlt(targetDc, 0, 0, w, h, memDc, 0, 0, SRCCOPY);

    SelectObject(memDc, oldBr);
    SelectObject(memDc, oldPen);
    SelectObject(memDc, oldFont);
    SelectObject(memDc, oldBmp);
}

void setMiniCursorMode(bool on) {
    if (!g_phoneHwnd || !g_miniMode.load(std::memory_order_relaxed)) {
        g_miniCursorMode.store(false, std::memory_order_relaxed);
        return;
    }
    const bool prev = g_miniCursorMode.exchange(on, std::memory_order_relaxed);
    if (prev == on) return;
    if (on) {
        g_miniHovered = true;
        updateLayout(false, false);
        RECT wr{};
        if (GetWindowRect(g_phoneHwnd, &wr)) {
            ensureCursorShownAndCentered(wr.left, wr.top, wr.right - wr.left, wr.bottom - wr.top);
        }
        InvalidateRect(g_phoneHwnd, nullptr, FALSE);
    } else {
        g_miniHovered = false;
        g_draggingMiniVol = false;
        if (GetCapture() == g_phoneHwnd) ReleaseCapture();
        updateLayout(false, false);
        InvalidateRect(g_phoneHwnd, nullptr, FALSE);
        restoreCursorAndGameFocus();
        releaseAutoF6IfHeld();
    }
}

void setMiniPlayerMode(bool mini) {
    if (!g_phoneHwnd) return;
    if (g_animDir != 0) {
        KillTimer(g_phoneHwnd, kTimerAnim);
        g_animDir = 0;
    }
    setFocusTimerFast(true);
    g_miniCursorMode.store(false, std::memory_order_relaxed);
    g_miniHovered = false;
    g_draggingMiniVol = false;
    g_miniMode.store(mini, std::memory_order_relaxed);
    if (mini) {
        g_open.store(false, std::memory_order_relaxed);
        g_blockLingerUntilMs.store(GetTickCount64() + 200, std::memory_order_relaxed);
        ShowWindow(g_phoneHwnd, SW_HIDE);
        updateLayout(false, true);
        ShowWindow(g_phoneHwnd, SW_SHOWNOACTIVATE);
        RedrawWindow(g_phoneHwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_NOERASE);
        restoreCursorAndGameFocus();
        releaseAutoF6IfHeld();
    } else {
        g_open.store(true, std::memory_order_relaxed);
        g_temporarilyDemoted = false;
        ShowWindow(g_phoneHwnd, SW_HIDE);
        updateLayout(true, true);
        stepOpacityTransition(true);
        ShowWindow(g_phoneHwnd, SW_SHOWNOACTIVATE);
        RedrawWindow(g_phoneHwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_NOERASE);
        RECT wr{};
        if (GetWindowRect(g_phoneHwnd, &wr)) {
            ensureCursorShownAndCentered(wr.left, wr.top, wr.right - wr.left, wr.bottom - wr.top);
        }
        g_textInputActive.store(false, std::memory_order_relaxed);
        pushNowPlayingToHome();
        enqueueJsonToPhone(buildStateJson());
    }
}

void setPhoneClickThrough(bool passThrough) {
    if (!g_phoneHwnd || !IsWindow(g_phoneHwnd)) return;
    LONG_PTR ex = GetWindowLongPtrW(g_phoneHwnd, GWL_EXSTYLE);
    LONG_PTR next = passThrough ? (ex | WS_EX_TRANSPARENT) : (ex & ~LONG_PTR(WS_EX_TRANSPARENT));
    if (next != ex) SetWindowLongPtrW(g_phoneHwnd, GWL_EXSTYLE, next);
}

void finishPhoneHideImmediate() {
    setPhoneClickThrough(false);
    if (g_homeCtrl) g_homeCtrl->put_IsVisible(FALSE);
    if (g_ctrl) g_ctrl->put_IsVisible(FALSE);
    g_layoutCache.phoneVisible = false;
    if (g_phoneHwnd && IsWindow(g_phoneHwnd)) {
        ShowWindow(g_phoneHwnd, SW_HIDE);
    }
    setFocusTimerFast(false);
}

void setPhoneOpen(bool open) {
    const bool wasOpen = g_open.exchange(open, std::memory_order_relaxed);
    g_miniMode.store(false, std::memory_order_relaxed);
    g_miniCursorMode.store(false, std::memory_order_relaxed);
    g_miniHovered = false;
    g_draggingMiniVol = false;
    if (!g_phoneHwnd) return;

    if (open) {
        if (g_animDir != 0) {
            KillTimer(g_phoneHwnd, kTimerAnim);
            g_animDir = 0;
        }
        setPhoneClickThrough(false);
        setFocusTimerFast(true);
        g_temporarilyDemoted = false;
        if (!g_gameHwnd || !IsWindow(g_gameHwnd)) g_gameHwnd = findGameWindow();
        updateLayout(true, true);
        RECT wr{};
        if (GetWindowRect(g_phoneHwnd, &wr)) {
            g_animBaseX = wr.left;
            g_animBaseY = wr.top;
            g_animW = wr.right - wr.left;
            g_animH = wr.bottom - wr.top;
        }
        g_animTargetAlphaPct = computeTargetOpacityPct();
        g_curOpacityPct = float(g_animTargetAlphaPct);
        SetLayeredWindowAttributes(g_phoneHwnd, 0, 0, LWA_ALPHA);
        SetWindowPos(g_phoneHwnd, HWND_TOPMOST, g_animBaseX, g_animBaseY + dp(26), 0, 0,
                     SWP_NOSIZE | SWP_NOACTIVATE);
        ShowWindow(g_phoneHwnd, SW_SHOWNOACTIVATE);
        RedrawWindow(g_phoneHwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_NOERASE);
        g_animDir = 1;
        g_animStartMs = GetTickCount64();
        kc::sfx::play(kc::sfx::Sound::Open, ui::settings.uiSounds);
        SetTimer(g_phoneHwnd, kTimerAnim, 15, nullptr);
        if (g_animW > 0 && g_animH > 0) {
            ensureCursorShownAndCentered(g_animBaseX, g_animBaseY, g_animW, g_animH);
        }
        g_textInputActive.store(false, std::memory_order_relaxed);
        clearStateJsonCache();
        pushNowPlayingToHome();
        enqueueJsonToPhone(buildStateJson());
    } else {
        if (wasOpen) {
            g_blockLingerUntilMs.store(GetTickCount64() + 260, std::memory_order_relaxed);
        }
        g_textInputActive.store(false, std::memory_order_relaxed);
        restoreCursorAndGameFocus();
        releaseAutoF6IfHeld();
        if (wasOpen && IsWindowVisible(g_phoneHwnd)) {
            if (g_animDir == 0) {
                RECT wr{};
                if (GetWindowRect(g_phoneHwnd, &wr)) {
                    g_animBaseX = wr.left;
                    g_animBaseY = wr.top;
                    g_animW = wr.right - wr.left;
                    g_animH = wr.bottom - wr.top;
                }
            }
            setPhoneClickThrough(true);
            g_animTargetAlphaPct = std::max(35, std::min(100, int(g_curOpacityPct + 0.5f)));
            g_animDir = -1;
            g_animStartMs = GetTickCount64();
            kc::sfx::play(kc::sfx::Sound::Close, ui::settings.uiSounds);
            SetTimer(g_phoneHwnd, kTimerAnim, 15, nullptr);
        } else {
            if (g_animDir != 0) {
                KillTimer(g_phoneHwnd, kTimerAnim);
                g_animDir = 0;
            }
            finishPhoneHideImmediate();
        }
    }
}

void requestToggleDebounced() {
    ULONGLONG now = GetTickCount64();
    ULONGLONG prev = g_lastToggleMs.load(std::memory_order_relaxed);
    if (now - prev < 220) return;
    if (!g_lastToggleMs.compare_exchange_strong(prev, now)) return;
    if (g_phoneHwnd && IsWindow(g_phoneHwnd)) {
        PostMessageW(g_phoneHwnd, kMsgToggle, 0, 0);
    }
}

// Minimal COM implementations
class EnvOptionsImpl final : public ICoreWebView2EnvironmentOptions {
    std::atomic<ULONG> m_ref{1};
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_ICoreWebView2EnvironmentOptions_Min) {
            *ppv = this; AddRef(); return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_ref; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG r = --m_ref; if (r == 0) delete this; return r; }
    HRESULT STDMETHODCALLTYPE get_AdditionalBrowserArguments(LPWSTR* value) override {
        if (!value) return E_POINTER;
        static const wchar_t* kArgs =
            L"--user-agent=\"Mozilla/5.0 (Linux; Android 14; Pixel 8) AppleWebKit/537.36 "
            L"(KHTML, like Gecko) Chrome/131.0.0.0 Mobile Safari/537.36\"";
        size_t bytes = (wcslen(kArgs) + 1) * sizeof(wchar_t);
        *value = static_cast<LPWSTR>(CoTaskMemAlloc(bytes));
        if (!*value) return E_OUTOFMEMORY;
        memcpy(*value, kArgs, bytes);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE put_AdditionalBrowserArguments(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE get_Language(LPWSTR* value) override {
        if (!value) return E_POINTER;
        *value = nullptr;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE put_Language(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE get_TargetCompatibleBrowserVersion(LPWSTR* value) override {
        if (!value) return E_POINTER;
        size_t bytes = (g_runtimeVer.size() + 1) * sizeof(wchar_t);
        *value = static_cast<LPWSTR>(CoTaskMemAlloc(bytes));
        if (!*value) return E_OUTOFMEMORY;
        memcpy(*value, g_runtimeVer.c_str(), bytes);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE put_TargetCompatibleBrowserVersion(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE get_AllowSingleSignOnUsingOSPrimaryAccount(BOOL* allow) override {
        if (allow) *allow = FALSE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE put_AllowSingleSignOnUsingOSPrimaryAccount(BOOL) override { return S_OK; }
};

class WebMsgHandlerImpl final : public ICoreWebView2WebMessageReceivedEventHandler {
    std::atomic<ULONG> m_ref{1};
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_ICoreWebView2WebMessageReceivedEventHandler_Min) {
            *ppv = this; AddRef(); return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_ref; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG r = --m_ref; if (r == 0) delete this; return r; }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) override {
        if (!args) return S_OK;
        LPWSTR msg = nullptr;
        if (SUCCEEDED(args->TryGetWebMessageAsString(&msg)) && msg) {
            std::string s = wideToUtf8(msg);
            CoTaskMemFree(msg);
            if (s == "kastcity:ready") {
                enqueueJsonToPhone(buildStateJson());
                pushNowPlayingToHome();
                pushAction("kastcity:refreshgarage");
            } else if (s.rfind("kastcity:openapp:", 0) == 0) {
                navigateUrlOrSearch(utf8ToWide(s.substr(17)), true);
            } else if (s.rfind("kastcity:openurl:", 0) == 0) {
                navigateUrlOrSearch(utf8ToWide(s.substr(17)), false);
            } else if (s == "kastcity:returnweb") {
                showWebTab();
            } else if (s == "kastcity:mini") {
                setMiniPlayerMode(true);
            } else if (s == "kastcity:close") {
                setPhoneOpen(false);
            } else if (s == "kastcity:toggleplay") {
                if (g_webview) g_webview->ExecuteScript(kTogglePlayPauseScript, nullptr);
            } else if (s == "kastcity:prevtrack") {
                if (g_webview) g_webview->ExecuteScript(kPrevTrackScript, nullptr);
            } else if (s == "kastcity:nexttrack") {
                if (g_webview) g_webview->ExecuteScript(kNextTrackScript, nullptr);
            } else if (s.rfind("kastcity:volume:", 0) == 0) {
                int v = std::max(0, std::min(100, std::atoi(s.substr(16).c_str())));
                g_mediaVolumePct.store(v, std::memory_order_relaxed);
                if (v > 0) g_lastNonZeroVol = v;
                savePhoneConfig();
                applyWebVolume();
                pushAction("kastcity:syncstate");
            } else if (s == "kastcity:togglemute") {
                int cur = g_mediaVolumePct.load(std::memory_order_relaxed);
                int next = (cur > 0) ? 0 : std::max(20, g_lastNonZeroVol);
                g_mediaVolumePct.store(next, std::memory_order_relaxed);
                savePhoneConfig();
                applyWebVolume();
                pushAction("kastcity:syncstate");
            } else if (s == "kastcity:inputfocus:1") {
                g_textInputActive.store(true, std::memory_order_relaxed);
                g_returnFocusToGameAtMs = 0;
                if (g_phoneHwnd && !isPhoneRelatedWindow(GetForegroundWindow())) {
                    forceForegroundWindow(g_phoneHwnd);
                }
            } else if (s == "kastcity:inputfocus:0") {
                if (!g_urlFocused && g_textInputActive.load(std::memory_order_relaxed)) {
                    g_textInputActive.store(false, std::memory_order_relaxed);
                    g_returnFocusToGameAtMs = GetTickCount64() + 550;
                }
            } else if (s.rfind("kastcity:brightness:", 0) == 0) {
                int br = std::max(40, std::min(100, std::atoi(s.substr(20).c_str())));
                g_brightnessPct.store(br, std::memory_order_relaxed);
                savePhoneConfig();
                applyWebBrightness();
                pushAction("kastcity:syncstate");
            } else if (s.rfind("kastcity:clockmode:", 0) == 0) {
                g_clockGame.store(s.substr(19) == "1", std::memory_order_relaxed);
                savePhoneConfig();
                if (g_phoneHwnd) InvalidateRect(g_phoneHwnd, nullptr, FALSE);
                pushAction("kastcity:syncstate");
            } else if (s.rfind("kastcity:autocarplay:", 0) == 0) {
                g_autoCarPlay.store(s.substr(21) == "1", std::memory_order_relaxed);
                savePhoneConfig();
                pushAction("kastcity:syncstate");
            } else if (s.rfind("kastcity:actionmode:", 0) == 0) {
                int am = std::max(0, std::min(2, std::atoi(s.substr(20).c_str())));
                g_actionMode.store(am, std::memory_order_relaxed);
                savePhoneConfig();
                stepOpacityTransition(false);
                pushAction("kastcity:syncstate");
            } else if (s.rfind("kastcity:dimcarplay:", 0) == 0) {
                g_dimCarPlay.store(s.substr(20) == "1", std::memory_order_relaxed);
                savePhoneConfig();
                stepOpacityTransition(false);
                pushAction("kastcity:syncstate");
            } else if (s.rfind("kastcity:dimmenu:", 0) == 0) {
                g_dimMenuOpen.store(s.substr(17) == "1", std::memory_order_relaxed);
                savePhoneConfig();
                stepOpacityTransition(false);
                pushAction("kastcity:syncstate");
            } else if (s.rfind("kastcity:hoverlock:", 0) == 0) {
                const bool on = (s.substr(19) == "1");
                g_hoverMouseLock.store(on, std::memory_order_relaxed);
                if (!on) releaseAutoF6IfHeld();
                savePhoneConfig();
                pushAction("kastcity:syncstate");
            } else if (s.rfind("kastcity:drivemode:", 0) == 0) {
                int dm = std::max(0, std::min(2, std::atoi(s.substr(19).c_str())));
                g_driveMode.store(dm, std::memory_order_relaxed);
                pushAction("kastcity:syncstate");
                const wchar_t* names[] = {L"Sürüş Modu: Konfor", L"Sürüş Modu: Spor", L"Sürüş Modu: Hyper"};
                postPhoneToast(names[dm]);
            } else if (s.rfind("kastcity:carplay:", 0) == 0) {
                setCarPlayMode(s.substr(17) == "1");
            } else if (s.rfind("kastcity:islandtoast:", 0) == 0) {
                triggerIslandToast(utf8ToWide(s.substr(21)));
            } else if (s.rfind("kastcity:opacity:", 0) == 0) {
                int op = std::max(35, std::min(100, std::atoi(s.substr(17).c_str())));
                g_opacityPct.store(op, std::memory_order_relaxed);
                savePhoneConfig();
                stepOpacityTransition(false);
                pushAction("kastcity:syncstate");
            } else if (s.rfind("kastcity:cp_opacity:", 0) == 0) {
                int op = std::max(35, std::min(100, std::atoi(s.substr(20).c_str())));
                g_carPlayOpacityPct.store(op, std::memory_order_relaxed);
                savePhoneConfig();
                stepOpacityTransition(false);
                pushAction("kastcity:syncstate");
            } else if (s.rfind("kastcity:scale:", 0) == 0) {
                int sc = std::atoi(s.substr(15).c_str());
                if (sc == 85 || sc == 100 || sc == 115) {
                    if (g_scalePct.exchange(sc, std::memory_order_relaxed) != sc) {
                        savePhoneConfig();
                        updateLayout(!g_customMoved, false);
                        if (g_phoneHwnd && IsWindow(g_phoneHwnd)) {
                            RedrawWindow(g_phoneHwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_NOERASE);
                        }
                        postPhoneToast(L"Telefon boyutu %" + std::to_wstring(sc));
                        pushAction("kastcity:syncstate");
                    }
                }
            } else if (s.rfind("kastcity:webzoom:", 0) == 0) {
                int wz = std::atoi(s.substr(17).c_str());
                if (wz == 50 || wz == 65 || wz == 75 || wz == 100) {
                    g_webZoomPct.store(wz, std::memory_order_relaxed);
                    savePhoneConfig();
                    applyWebZoom();
                    postPhoneToast(L"Site yakınlaştırma %" + std::to_wstring(wz));
                    pushAction("kastcity:syncstate");
                }
            } else if (s.rfind("kastcity:np2:", 0) == 0) {
                std::string body = s.substr(13);
                std::vector<std::string> parts;
                size_t stPos = 0;
                for (int k = 0; k < 4; ++k) {
                    size_t bar = body.find('|', stPos);
                    if (bar == std::string::npos) break;
                    parts.push_back(body.substr(stPos, bar - stPos));
                    stPos = bar + 1;
                }
                parts.push_back(body.substr(stPos));
                if (parts.size() >= 5) {
                    bool playing = (parts[0] == "1");
                    int prog = std::max(0, std::min(100, std::atoi(parts[1].c_str())));
                    std::wstring title = utf8ToWide(parts[2]);
                    std::wstring artist = utf8ToWide(parts[3]);
                    std::wstring art = utf8ToWide(parts[4]);
                    if (playing != g_nowPlayingActive || prog != g_nowPlayingProgress ||
                        title != g_nowPlayingTitle || artist != g_nowPlayingArtist || art != g_nowPlayingArt) {
                        g_nowPlayingActive = playing;
                        g_nowPlayingProgress = prog;
                        g_nowPlayingTitle = std::move(title);
                        g_nowPlayingArtist = std::move(artist);
                        g_nowPlayingArt = std::move(art);
                        applyWebBrightness();
                        pushNowPlayingToHome();
                    }
                }
            } else {
                pushAction(s);
            }
        }
        return S_OK;
    }
};

class SourceChangedHandlerImpl final : public ICoreWebView2SourceChangedEventHandler {
    std::atomic<ULONG> m_ref{1};
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_ICoreWebView2SourceChangedEventHandler_Min) {
            *ppv = this; AddRef(); return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_ref; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG r = --m_ref; if (r == 0) delete this; return r; }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2SourceChangedEventArgs*) override {
        if (!sender || !g_urlEdit) return S_OK;
        LPWSTR uri = nullptr;
        if (SUCCEEDED(sender->get_Source(&uri)) && uri) {
            if (wcsncmp(uri, L"data:", 5) != 0 && wcsncmp(uri, L"about:", 6) != 0) {
                g_hasWebTab = true;
                g_webUrl = uri;
                if (!g_isHomePage) {
                    SetWindowTextW(g_urlEdit, uri);
                }
                applyWebVolume();
                applyWebBrightness();
            }
            CoTaskMemFree(uri);
        }
        return S_OK;
    }
};

class AccelKeyHandlerImpl final : public ICoreWebView2AcceleratorKeyPressedEventHandler {
    std::atomic<ULONG> m_ref{1};
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_ICoreWebView2AcceleratorKeyPressedEventHandler_Min) {
            *ppv = this; AddRef(); return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_ref; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG r = --m_ref; if (r == 0) delete this; return r; }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2Controller*, ICoreWebView2AcceleratorKeyPressedEventArgs* args) override {
        if (!args) return S_OK;
        int kind = -1;
        UINT vk = 0;
        if (SUCCEEDED(args->get_KeyEventKind(&kind)) && SUCCEEDED(args->get_VirtualKey(&vk))) {
            if (kind == 0 || kind == 2) {
                if (int(vk) == g_hotkeyVk.load(std::memory_order_relaxed)) {
                    args->put_Handled(TRUE);
                    requestToggleDebounced();
                } else if (vk == VK_F4 || int(vk) == ui::hotkey(ui::Hotkey::Menu)) {
                    returnFocusToGameOnce(true);
                } else if (vk == VK_ESCAPE && g_open.load(std::memory_order_relaxed)) {
                    if (g_textInputActive.load(std::memory_order_relaxed)) {
                        args->put_Handled(TRUE);
                        returnFocusToGameOnce(true);
                    } else {
                        args->put_Handled(TRUE);
                        setPhoneOpen(false);
                    }
                }
            }
        }
        return S_OK;
    }
};

class CtrlHandlerImpl final : public ICoreWebView2CreateCoreWebView2ControllerCompletedHandler {
    std::atomic<ULONG> m_ref{1};
    bool m_isHome = false;
public:
    explicit CtrlHandlerImpl(bool isHome) : m_isHome(isHome) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_ICoreWebView2CreateCoreWebView2ControllerCompletedHandler_Min) {
            *ppv = this; AddRef(); return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_ref; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG r = --m_ref; if (r == 0) delete this; return r; }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, ICoreWebView2Controller* ctrl) override {
        if (FAILED(hr) || !ctrl) {
            util::log("phone: CreateCoreWebView2Controller(%s) failed hr=0x%08X", m_isHome ? "home" : "web", unsigned(hr));
            if (m_isHome) g_available = false;
            return S_OK;
        }

        ICoreWebView2Controller2* ctrl2 = nullptr;
        if (SUCCEEDED(ctrl->QueryInterface(IID_ICoreWebView2Controller2_Min, reinterpret_cast<void**>(&ctrl2))) && ctrl2) {
            COREWEBVIEW2_COLOR bg{255, 10, 10, 18};
            ctrl2->put_DefaultBackgroundColor(bg);
            ctrl2->Release();
        }

        if (m_isHome) {
            g_homeCtrl = ctrl;
            g_homeCtrl->AddRef();

            auto* accH = new AccelKeyHandlerImpl();
            if (SUCCEEDED(g_homeCtrl->add_AcceleratorKeyPressed(accH, &g_homeAccelToken))) {
                g_hasHomeAccelToken = true;
            }
            accH->Release();

            if (SUCCEEDED(g_homeCtrl->get_CoreWebView2(&g_homeView)) && g_homeView) {
                UINT32 bpid = 0;
                if (SUCCEEDED(g_homeView->get_BrowserProcessId(&bpid)) && bpid != 0) {
                    g_homeBrowserPid.store(static_cast<DWORD>(bpid), std::memory_order_relaxed);
                }
                ICoreWebView2Settings* st = nullptr;
                if (SUCCEEDED(g_homeView->get_Settings(&st)) && st) {
                    st->put_IsScriptEnabled(TRUE);
                    st->put_IsWebMessageEnabled(TRUE);
                    st->put_IsStatusBarEnabled(FALSE);
                    st->put_AreDefaultContextMenusEnabled(FALSE);
                    st->Release();
                }

                auto* msgH = new WebMsgHandlerImpl();
                if (SUCCEEDED(g_homeView->add_WebMessageReceived(msgH, &g_homeMsgToken))) {
                    g_hasHomeMsgToken = true;
                }
                msgH->Release();

                g_homeView->NavigateToString(getHomeHtml().c_str());
            }
            g_ready = true;
            updateLayout(true);
            util::log("phone: Home WebView2 ready!");
        } else {
            g_ctrl = ctrl;
            g_ctrl->AddRef();
            applyWebZoom();

            auto* accH = new AccelKeyHandlerImpl();
            if (SUCCEEDED(g_ctrl->add_AcceleratorKeyPressed(accH, &g_accelToken))) {
                g_hasAccelToken = true;
            }
            accH->Release();

            if (SUCCEEDED(g_ctrl->get_CoreWebView2(&g_webview)) && g_webview) {
                UINT32 bpid = 0;
                if (SUCCEEDED(g_webview->get_BrowserProcessId(&bpid)) && bpid != 0) {
                    g_webBrowserPid.store(static_cast<DWORD>(bpid), std::memory_order_relaxed);
                }
                ICoreWebView2Settings* st = nullptr;
                if (SUCCEEDED(g_webview->get_Settings(&st)) && st) {
                    st->put_IsScriptEnabled(TRUE);
                    st->put_IsWebMessageEnabled(TRUE);
                    st->put_IsStatusBarEnabled(FALSE);
                    st->put_AreDefaultContextMenusEnabled(TRUE);
                    st->Release();
                }

                auto* msgH = new WebMsgHandlerImpl();
                if (SUCCEEDED(g_webview->add_WebMessageReceived(msgH, &g_msgToken))) {
                    g_hasMsgToken = true;
                }
                msgH->Release();

                auto* srcH = new SourceChangedHandlerImpl();
                if (SUCCEEDED(g_webview->add_SourceChanged(srcH, &g_srcToken))) {
                    g_hasSrcToken = true;
                }
                srcH->Release();

                g_webview->AddScriptToExecuteOnDocumentCreated(kNowPlayingScript, nullptr);
            }
            updateLayout(false);
            util::log("phone: Web WebView2 ready!");
        }
        return S_OK;
    }
};

class EnvHandlerImpl final : public ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler {
    std::atomic<ULONG> m_ref{1};
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler_Min) {
            *ppv = this; AddRef(); return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_ref; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG r = --m_ref; if (r == 0) delete this; return r; }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, ICoreWebView2Environment* env) override {
        if (FAILED(hr) || !env) {
            util::log("phone: CreateWebViewEnvironment failed hr=0x%08X", unsigned(hr));
            g_available = false;
            return S_OK;
        }
        g_env = env;
        g_env->AddRef();
        auto* homeCh = new CtrlHandlerImpl(true);
        HWND homeHost = g_homeHostHwnd ? g_homeHostHwnd : g_phoneHwnd;
        g_env->CreateCoreWebView2Controller(homeHost, homeCh);
        homeCh->Release();

        auto* webCh = new CtrlHandlerImpl(false);
        HWND webHost = g_webHostHwnd ? g_webHostHwnd : g_phoneHwnd;
        g_env->CreateCoreWebView2Controller(webHost, webCh);
        webCh->Release();
        return S_OK;
    }
};

LRESULT CALLBACK urlEditProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_KEYDOWN) {
        if (wp == VK_RETURN) {
            wchar_t buf[1024]{};
            GetWindowTextW(hwnd, buf, 1024);
            navigateUrlOrSearch(buf);
            return 0;
        }
        if (wp == VK_ESCAPE) {
            setUrlBarOpen(false);
            return 0;
        }
        if (wp == VK_F4 || int(wp) == ui::hotkey(ui::Hotkey::Menu)) {
            setUrlBarOpen(false);
            return 0;
        }
        int hk = g_hotkeyVk.load(std::memory_order_relaxed);
        if (int(wp) == hk && (GetKeyState(VK_SHIFT) >= 0) && (GetKeyState(VK_CONTROL) >= 0)) {
            requestToggleDebounced();
            return 0;
        }
    } else if (msg == WM_SETFOCUS) {
        g_urlFocused = true;
        g_textInputActive.store(true, std::memory_order_relaxed);
        if (g_phoneHwnd) InvalidateRect(g_phoneHwnd, &g_urlPillRc, FALSE);
        PostMessageW(hwnd, EM_SETSEL, 0, -1);
    } else if (msg == WM_KILLFOCUS) {
        g_urlFocused = false;
        g_textInputActive.store(false, std::memory_order_relaxed);
        if (g_phoneHwnd) InvalidateRect(g_phoneHwnd, &g_urlPillRc, FALSE);
        HWND nextFocus = reinterpret_cast<HWND>(wp);
        if (g_urlBarOpen && nextFocus && nextFocus != g_phoneHwnd && nextFocus != hwnd) {
            setUrlBarOpen(false);
        }
    }
    return CallWindowProcW(g_origEditProc, hwnd, msg, wp, lp);
}

HitId hitTest(POINT pt) {
    for (const auto& b : g_hitBtns) {
        if (PtInRect(&b.rc, pt)) return b.id;
    }
    return kHitNone;
}

LRESULT CALLBACK webHostWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_MOUSEACTIVATE) {
        if (!g_urlFocused && !g_textInputActive.load(std::memory_order_relaxed)) {
            return MA_NOACTIVATE;
        }
        return MA_ACTIVATE;
    }
    if (msg == WM_ERASEBKGND) {
        HDC hdc = reinterpret_cast<HDC>(wp);
        RECT r{};
        GetClientRect(hwnd, &r);
        HBRUSH br = CreateSolidBrush(RGB(10, 10, 18));
        FillRect(hdc, &r, br);
        DeleteObject(br);
        return 1;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK phoneWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    static bool prevHotkeyFallback = false;
    switch (msg) {
    case WM_MOUSEACTIVATE:
        if (!g_urlFocused && !g_textInputActive.load(std::memory_order_relaxed)) {
            return MA_NOACTIVATE;
        }
        return MA_ACTIVATE;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        paintPhoneChrome(hwnd, hdc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_CTLCOLOREDIT: {
        HDC hdc = reinterpret_cast<HDC>(wp);
        SetTextColor(hdc, RGB(236, 236, 245));
        SetBkColor(hdc, RGB(24, 24, 36));
        return reinterpret_cast<LRESULT>(g_editBrush);
    }
    case WM_SETCURSOR: {
        if (LOWORD(lp) == HTCLIENT) {
            POINT pt{};
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            HitId h = hitTest(pt);
            LPCTSTR cur = IDC_ARROW;
            if (h == kHitBack || h == kHitReload || h == kHitHome || h == kHitGo || h == kHitPasteGo ||
                h == kHitUrlToggle || h == kHitRotate || h == kHitCarPlay || h == kHitMini ||
                h == kHitClose || h == kHitHomeBar || h == kHitIsland ||
                h == kHitMiniPrev || h == kHitMiniNext || h == kHitMiniMute || h == kHitMiniVol ||
                h == kHitMiniPlayPause || h == kHitMiniExpand || h == kHitMiniClose) {
                cur = IDC_HAND;
            } else if (h == kHitDrag || h == kHitMiniDrag) {
                cur = IDC_SIZEALL;
            } else if (!g_miniMode.load(std::memory_order_relaxed) && PtInRect(&g_urlPillRc, pt)) {
                cur = IDC_IBEAM;
            }
            SetCursor(LoadCursor(nullptr, cur));
            return TRUE;
        }
        break;
    }
    case WM_MOUSEMOVE: {
        if (!g_trackingMouse) {
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&tme);
            g_trackingMouse = true;
        }
        if (g_miniMode.load(std::memory_order_relaxed) && !g_miniHovered) {
            g_miniHovered = true;
            updateLayout(false);
        }
        POINT pt{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
        if (g_draggingMiniVol && g_miniMode.load(std::memory_order_relaxed)) {
            int tw = std::max(1, int(g_miniVolTrackRc.right - g_miniVolTrackRc.left));
            int pct = std::max(0, std::min(100, MulDiv(pt.x - g_miniVolTrackRc.left, 100, tw)));
            if (pct != g_mediaVolumePct.load(std::memory_order_relaxed)) {
                g_mediaVolumePct.store(pct, std::memory_order_relaxed);
                if (pct > 0) g_lastNonZeroVol = pct;
                applyWebVolume();
                g_miniVolToastUntilMs = GetTickCount64() + 1200;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        HitId h = hitTest(pt);
        if (h != g_hoverHit) {
            g_hoverHit = h;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        if (g_draggingMiniVol) {
            g_draggingMiniVol = false;
            ReleaseCapture();
            savePhoneConfig();
            pushAction("kastcity:syncstate");
            return 0;
        }
        break;
    }
    case WM_MOUSELEAVE:
        g_trackingMouse = false;
        if (g_miniMode.load(std::memory_order_relaxed) && g_miniHovered && !g_draggingMiniVol && !g_miniCursorMode.load(std::memory_order_relaxed)) {
            g_miniHovered = false;
            updateLayout(false);
        }
        if (g_hoverHit != kHitNone) {
            g_hoverHit = kHitNone;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_MOUSEWHEEL: {
        if (g_miniMode.load(std::memory_order_relaxed)) {
            int delta = GET_WHEEL_DELTA_WPARAM(wp);
            int step = (delta > 0) ? 5 : -5;
            int cur = g_mediaVolumePct.load(std::memory_order_relaxed);
            int next = std::max(0, std::min(100, cur + step));
            g_mediaVolumePct.store(next, std::memory_order_relaxed);
            if (next > 0) g_lastNonZeroVol = next;
            savePhoneConfig();
            applyWebVolume();
            g_miniVolToastUntilMs = GetTickCount64() + 1400;
            InvalidateRect(hwnd, nullptr, FALSE);
            pushAction("kastcity:syncstate");
            return 0;
        }
        break;
    }
    case WM_LBUTTONDBLCLK: {
        POINT pt{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
        HitId h = hitTest(pt);
        if (h == kHitDrag) {
            g_customMoved = false;
            g_hasSavedPos = false;
            savePhoneConfig();
            updateLayout(true);
            return 0;
        }
        if (h == kHitMiniDrag) {
            setMiniPlayerMode(false);
            return 0;
        }
        break;
    }
    case WM_LBUTTONDOWN: {
        POINT pt{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
        HitId h = hitTest(pt);
        if (h == kHitMiniPrev) {
            if (g_webview) g_webview->ExecuteScript(kPrevTrackScript, nullptr);
        } else if (h == kHitMiniNext) {
            if (g_webview) g_webview->ExecuteScript(kNextTrackScript, nullptr);
        } else if (h == kHitMiniMute) {
            int cur = g_mediaVolumePct.load(std::memory_order_relaxed);
            int next = (cur > 0) ? 0 : std::max(20, g_lastNonZeroVol);
            g_mediaVolumePct.store(next, std::memory_order_relaxed);
            savePhoneConfig();
            applyWebVolume();
            g_miniVolToastUntilMs = GetTickCount64() + 1200;
            InvalidateRect(hwnd, nullptr, FALSE);
            pushAction("kastcity:syncstate");
        } else if (h == kHitMiniVol) {
            g_draggingMiniVol = true;
            SetCapture(hwnd);
            int tw = std::max(1, int(g_miniVolTrackRc.right - g_miniVolTrackRc.left));
            int pct = std::max(0, std::min(100, MulDiv(pt.x - g_miniVolTrackRc.left, 100, tw)));
            g_mediaVolumePct.store(pct, std::memory_order_relaxed);
            if (pct > 0) g_lastNonZeroVol = pct;
            applyWebVolume();
            g_miniVolToastUntilMs = GetTickCount64() + 1200;
            InvalidateRect(hwnd, nullptr, FALSE);
        } else if (h == kHitMiniPlayPause) {
            if (g_webview) g_webview->ExecuteScript(kTogglePlayPauseScript, nullptr);
        } else if (h == kHitMiniExpand) {
            setMiniPlayerMode(false);
        } else if (h == kHitMiniClose) {
            setPhoneOpen(false);
        } else if (h == kHitMiniDrag) {
            ReleaseCapture();
            SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
        } else if (h == kHitIsland) {
            showWebTab();
        } else if (h == kHitBack) {
            if (!g_isHomePage && g_webview) {
                BOOL canBack = FALSE;
                if (SUCCEEDED(g_webview->get_CanGoBack(&canBack)) && canBack) {
                    g_webview->GoBack();
                } else {
                    showHomeTab();
                }
            }
        } else if (h == kHitReload) {
            if (g_isHomePage) {
                enqueueJsonToPhone(buildStateJson());
                pushAction("kastcity:refreshgarage");
            } else if (g_webview) {
                g_webview->Reload();
            }
        } else if (h == kHitHome || h == kHitHomeBar) {
            showHomeTab();
        } else if (h == kHitUrlToggle) {
            setUrlBarOpen(!g_urlBarOpen);
        } else if (h == kHitPasteGo) {
            std::wstring clip = readClipboardText();
            if (!clip.empty()) {
                navigateUrlOrSearch(clip);
            } else {
                setUrlBarOpen(false);
            }
        } else if (h == kHitGo && g_urlEdit) {
            wchar_t buf[1024]{};
            GetWindowTextW(g_urlEdit, buf, 1024);
            navigateUrlOrSearch(buf);
        } else if (h == kHitRotate) {
            const bool nextLand = !g_landscapeMode.load(std::memory_order_relaxed);
            transitionDisplayMode(nextLand, false, g_isHomePage, true);
        } else if (h == kHitCarPlay) {
            setCarPlayMode(!g_carPlayMode.load(std::memory_order_relaxed));
        } else if (h == kHitMini) {
            setMiniPlayerMode(true);
        } else if (h == kHitClose) {
            setPhoneOpen(false);
        } else if (h == kHitDrag) {
            g_customMoved = true;
            ReleaseCapture();
            SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
        } else if (!g_miniMode.load(std::memory_order_relaxed) && PtInRect(&g_urlPillRc, pt) && g_urlEdit) {
            g_textInputActive.store(true, std::memory_order_relaxed);
            forceForegroundWindow(hwnd);
            SetFocus(g_urlEdit);
        }
        return 0;
    }
    case WM_KEYDOWN: {
        if (int(wp) == g_hotkeyVk.load(std::memory_order_relaxed)) {
            requestToggleDebounced();
            return 0;
        }
        if (wp == VK_ESCAPE) {
            if (g_miniMode.load(std::memory_order_relaxed) && g_miniCursorMode.load(std::memory_order_relaxed)) {
                setMiniCursorMode(false);
                return 0;
            }
            if (g_open.load(std::memory_order_relaxed)) {
                setPhoneOpen(false);
                return 0;
            }
        }
        break;
    }
    case WM_WINDOWPOSCHANGED: {
        const auto* pos = reinterpret_cast<const WINDOWPOS*>(lp);
        if (g_animDir == 0 && !g_miniMode.load(std::memory_order_relaxed) && pos && !((pos->flags & SWP_NOMOVE) && (pos->flags & SWP_NOSIZE))) {
            if (g_homeCtrl) g_homeCtrl->NotifyParentWindowPositionChanged();
            if (g_ctrl) g_ctrl->NotifyParentWindowPositionChanged();
        }
        break;
    }
    case WM_EXITSIZEMOVE: {
        RECT wr{};
        if (GetWindowRect(hwnd, &wr)) {
            int x = wr.left;
            int y = wr.top;
            int pw = wr.right - wr.left;
            int ph = wr.bottom - wr.top;
            clampToMonitorWorkArea(x, y, pw, ph, hwnd);
            if (x != wr.left || y != wr.top) {
                SetWindowPos(hwnd, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            }
            if (!g_miniMode.load(std::memory_order_relaxed) && g_customMoved) {
                g_savedPosX = x;
                g_savedPosY = y;
                g_hasSavedPos = true;
                savePhoneConfig();
            }
        }
        if (!g_miniMode.load(std::memory_order_relaxed)) {
            if (g_homeCtrl) g_homeCtrl->NotifyParentWindowPositionChanged();
            if (g_ctrl) g_ctrl->NotifyParentWindowPositionChanged();
        }
        return 0;
    }
    case WM_DPICHANGED: {
        UINT newDpi = HIWORD(wp);
        if (newDpi >= 72 && newDpi <= 480 && newDpi != g_dpi) {
            g_dpi = newDpi;
            recreateFonts();
            updateLayout(false);
        }
        return 0;
    }
    case WM_TIMER: {
        if (wp == kTimerFocusGuard) {
            HWND fg = GetForegroundWindow();
            const int hk = g_hotkeyVk.load(std::memory_order_relaxed);
            const bool hkDown = (GetAsyncKeyState(hk) & 0x8000) != 0;
            if (hkDown && !prevHotkeyFallback) {
                if (!ui::capturingKey() && !ui::textInputActive() &&
                    GetTickCount64() - g_lastKbHandlerMs.load(std::memory_order_relaxed) > 250) {
                    if (isGameProcessWindow(fg) || isPhoneRelatedWindow(fg)) {
                        requestToggleDebounced();
                    }
                }
            }
            prevHotkeyFallback = hkDown;

            if (g_miniVolToastUntilMs != 0 && GetTickCount64() >= g_miniVolToastUntilMs) {
                g_miniVolToastUntilMs = 0;
                if (g_miniMode.load(std::memory_order_relaxed)) {
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            if (g_nowPlayingActive && (g_open.load(std::memory_order_relaxed) || g_miniMode.load(std::memory_order_relaxed))) {
                ++g_eqTick;
                if ((g_eqTick % 4) == 0) {
                    if (g_miniMode.load(std::memory_order_relaxed)) {
                        RECT eqRc{0, 0, dp(48), dp(kBaseMiniH)};
                        InvalidateRect(hwnd, &eqRc, FALSE);
                    } else {
                        RECT cr{};
                        GetClientRect(hwnd, &cr);
                        if (g_landscapeMode.load(std::memory_order_relaxed)) {
                            RECT eqRc{0, 0, dp(kBaseLandLeftSafe + 12), cr.bottom};
                            InvalidateRect(hwnd, &eqRc, FALSE);
                        } else {
                            RECT eqRc{0, 0, cr.right, dp(kBaseStatusH)};
                            InvalidateRect(hwnd, &eqRc, FALSE);
                        }
                    }
                }
            }
            const bool visibleMode = g_open.load(std::memory_order_relaxed) || g_miniMode.load(std::memory_order_relaxed);
            if (!visibleMode) {
                updateAutoF6Hover(fg);
            }
            if (visibleMode) {
                stepOpacityTransition(false);
                ULONGLONG islUntil = g_islandToastUntilMs.load(std::memory_order_relaxed);
                if (islUntil != 0 && GetTickCount64() >= islUntil) {
                    g_islandToastUntilMs.store(0, std::memory_order_relaxed);
                    RECT cr{}; GetClientRect(hwnd, &cr);
                    RECT topRc{0, 0, cr.right, dp(kBaseStatusH) + dp(2)};
                    InvalidateRect(hwnd, &topRc, FALSE);
                }
                const bool wantCursorFree = g_open.load(std::memory_order_relaxed) ||
                                            (g_miniMode.load(std::memory_order_relaxed) && g_miniCursorMode.load(std::memory_order_relaxed));
                const bool fgOurs = isPhoneRelatedWindow(fg) || isGameProcessWindow(fg);
                if (wantCursorFree && fgOurs) {
                    ClipCursor(nullptr);
                }
                if (g_returnFocusToGameAtMs != 0 && GetTickCount64() >= g_returnFocusToGameAtMs) {
                    g_returnFocusToGameAtMs = 0;
                    if (!g_urlFocused && !g_textInputActive.load(std::memory_order_relaxed) && isPhoneRelatedWindow(fg)) {
                        POINT cpt{};
                        RECT pwr{};
                        const bool cursorOnPhone = (GetCursorPos(&cpt) && GetWindowRect(hwnd, &pwr) && PtInRect(&pwr, cpt));
                        if (!cursorOnPhone) {
                            returnFocusToGameOnce(false);
                        }
                    }
                }
                updateAutoF6Hover(fg);
                const bool gameMinimized = (g_gameHwnd && IsWindow(g_gameHwnd) && IsIconic(g_gameHwnd));
                static ULONGLONG s_awaySinceMs = 0;
                if (!gameMinimized && fg != nullptr && fgOurs) {
                    s_awaySinceMs = 0;
                    if (g_temporarilyDemoted) {
                        g_temporarilyDemoted = false;
                        if (g_animDir != 0) {
                            KillTimer(hwnd, kTimerAnim);
                            g_animDir = 0;
                        }
                        g_actionDimActive.store(false, std::memory_order_relaxed);
                        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
                        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                        updateLayout(false, true);
                        stepOpacityTransition(true);
                        RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_NOERASE);
                        if (g_homeCtrl) g_homeCtrl->NotifyParentWindowPositionChanged();
                        if (g_ctrl) g_ctrl->NotifyParentWindowPositionChanged();
                    }
                } else {
                    const ULONGLONG nowMs = GetTickCount64();
                    if (s_awaySinceMs == 0) s_awaySinceMs = nowMs;
                    const ULONGLONG awayDelay = (fg == nullptr) ? 140ULL : 90ULL;
                    if ((!g_temporarilyDemoted || IsWindowVisible(hwnd)) && (gameMinimized || (nowMs - s_awaySinceMs >= awayDelay))) {
                        g_temporarilyDemoted = true;
                        if (g_animDir != 0) {
                            KillTimer(hwnd, kTimerAnim);
                            g_animDir = 0;
                        }
                        if (g_homeCtrl) g_homeCtrl->put_IsVisible(FALSE);
                        if (g_ctrl) g_ctrl->put_IsVisible(FALSE);
                        SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_HIDEWINDOW);
                        ShowWindow(hwnd, SW_HIDE);
                        releaseAutoF6IfHeld();
                    }
                }
            }
        } else if (wp == kTimerAnim) {
            if (g_animDir == 0) {
                KillTimer(hwnd, kTimerAnim);
                return 0;
            }
            const double durMs = (g_animDir > 0) ? 150.0 : 115.0;
            const double elapsed = double(GetTickCount64() - g_animStartMs);
            double t = elapsed / durMs;
            if (t >= 1.0) t = 1.0;
            if (g_animDir > 0) {
                // Cubic ease-out slide-up + fade-in
                const double inv = 1.0 - t;
                const double ease = 1.0 - inv * inv * inv;
                const int yOff = int((1.0 - ease) * double(dp(26)) + 0.5);
                const BYTE a = static_cast<BYTE>(MulDiv(int(ease * double(g_animTargetAlphaPct) + 0.5), 255, 100));
                SetWindowPos(hwnd, nullptr, g_animBaseX, g_animBaseY + yOff, 0, 0,
                             SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                SetLayeredWindowAttributes(hwnd, 0, a, LWA_ALPHA);
                if (t >= 1.0) {
                    KillTimer(hwnd, kTimerAnim);
                    g_animDir = 0;
                    applyWindowAlpha(g_animTargetAlphaPct);
                    if (g_homeCtrl) g_homeCtrl->NotifyParentWindowPositionChanged();
                    if (g_ctrl) g_ctrl->NotifyParentWindowPositionChanged();
                }
            } else {
                // Cubic ease-in slide-down + fade-out
                const double ease = t * t;
                const int yOff = int(ease * double(dp(22)) + 0.5);
                const BYTE a = static_cast<BYTE>(MulDiv(int((1.0 - ease) * double(g_animTargetAlphaPct) + 0.5), 255, 100));
                SetWindowPos(hwnd, nullptr, g_animBaseX, g_animBaseY + yOff, 0, 0,
                             SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                SetLayeredWindowAttributes(hwnd, 0, a, LWA_ALPHA);
                if (t >= 1.0) {
                    KillTimer(hwnd, kTimerAnim);
                    g_animDir = 0;
                    SetWindowPos(hwnd, nullptr, g_animBaseX, g_animBaseY, 0, 0,
                                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                    finishPhoneHideImmediate();
                }
            }
        } else if (wp == kTimerClock) {
            if (g_open.load(std::memory_order_relaxed)) {
                RECT cr{};
                GetClientRect(hwnd, &cr);
                RECT topRc{0, 0, cr.right, dp(kBaseStatusH) + dp(2)};
                InvalidateRect(hwnd, &topRc, FALSE);
            }
        }
        return 0;
    }
    case kMsgToggle:
        if (g_miniMode.load(std::memory_order_relaxed)) {
            setMiniPlayerMode(false);
        } else {
            setPhoneOpen(!g_open.load(std::memory_order_relaxed));
        }
        return 0;
    case kMsgDrainJson: {
        drainOutboundJson();
        if (g_open.load(std::memory_order_relaxed) && g_clockGame.load(std::memory_order_relaxed)) {
            int clkKey = -1;
            {
                std::lock_guard<std::mutex> lk(g_stateMtx);
                clkKey = g_sharedState.clockHour * 60 + g_sharedState.clockMinute;
            }
            if (clkKey != g_lastPaintedClockKey) {
                g_lastPaintedClockKey = clkKey;
                RECT cr{};
                GetClientRect(hwnd, &cr);
                RECT topRc{0, 0, cr.right, dp(kBaseStatusH) + dp(2)};
                InvalidateRect(hwnd, &topRc, FALSE);
            }
        }
        return 0;
    }
    case kMsgRelayout:
        updateLayout(!g_customMoved);
        return 0;
    case kMsgAutoMini:
        if (g_open.load(std::memory_order_relaxed) && !g_textInputActive.load(std::memory_order_relaxed)) {
            setMiniPlayerMode(true);
        }
        return 0;
    case kMsgAutoCarPlay:
        if (g_open.load(std::memory_order_relaxed) && !g_carPlayMode.load(std::memory_order_relaxed)) {
            setCarPlayMode(true);
        }
        return 0;
    case kMsgIslandRedraw: {
        RECT cr{}; GetClientRect(hwnd, &cr);
        RECT topRc{0, 0, cr.right, dp(kBaseStatusH) + dp(4)};
        InvalidateRect(hwnd, &topRc, FALSE);
        return 0;
    }
    case kMsgMiniToggleCursor:
        if (g_miniMode.load(std::memory_order_relaxed)) {
            setMiniCursorMode(wp == 0 ? !g_miniCursorMode.load(std::memory_order_relaxed) : (wp == 1));
        }
        return 0;
    case kMsgMiniCmd: {
        if (wp == 1) {
            if (g_webview) g_webview->ExecuteScript(kTogglePlayPauseScript, nullptr);
        } else if (wp == 2) {
            if (g_webview) g_webview->ExecuteScript(kPrevTrackScript, nullptr);
        } else if (wp == 3) {
            if (g_webview) g_webview->ExecuteScript(kNextTrackScript, nullptr);
        } else if (wp == 4 || wp == 5 || wp == 6) {
            int cur = g_mediaVolumePct.load(std::memory_order_relaxed);
            int next = cur;
            if (wp == 4) next = std::min(100, cur + 10);
            else if (wp == 5) next = std::max(0, cur - 10);
            else next = (cur > 0) ? 0 : std::max(20, g_lastNonZeroVol);
            g_mediaVolumePct.store(next, std::memory_order_relaxed);
            if (next > 0) g_lastNonZeroVol = next;
            savePhoneConfig();
            applyWebVolume();
            g_miniVolToastUntilMs = GetTickCount64() + 1400;
            if (g_miniMode.load(std::memory_order_relaxed)) {
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            pushAction("kastcity:syncstate");
        }
        return 0;
    }
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        KillTimer(hwnd, kTimerFocusGuard);
        KillTimer(hwnd, kTimerClock);
        KillTimer(hwnd, kTimerAnim);
        if (g_urlEdit && g_origEditProc) {
            SetWindowLongPtrW(g_urlEdit, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(g_origEditProc));
            g_origEditProc = nullptr;
        }
        if (g_homeView) {
            if (g_hasHomeMsgToken) { g_homeView->remove_WebMessageReceived(g_homeMsgToken); g_hasHomeMsgToken = false; }
            g_homeView->Release();
            g_homeView = nullptr;
        }
        if (g_homeCtrl) {
            if (g_hasHomeAccelToken) { g_homeCtrl->remove_AcceleratorKeyPressed(g_homeAccelToken); g_hasHomeAccelToken = false; }
            g_homeCtrl->Close();
            g_homeCtrl->Release();
            g_homeCtrl = nullptr;
        }
        if (g_webview) {
            if (g_hasMsgToken) { g_webview->remove_WebMessageReceived(g_msgToken); g_hasMsgToken = false; }
            if (g_hasSrcToken) { g_webview->remove_SourceChanged(g_srcToken); g_hasSrcToken = false; }
            g_webview->Release();
            g_webview = nullptr;
        }
        if (g_ctrl) {
            if (g_hasAccelToken) { g_ctrl->remove_AcceleratorKeyPressed(g_accelToken); g_hasAccelToken = false; }
            g_ctrl->Close();
            g_ctrl->Release();
            g_ctrl = nullptr;
        }
        if (g_env) {
            g_env->Release();
            g_env = nullptr;
        }
        g_urlEdit = nullptr;
        g_homeHostHwnd = nullptr;
        g_webHostHwnd = nullptr;
        g_phoneHwnd = nullptr;
        g_ready = false;
        g_open = false;
        g_miniMode = false;
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void cleanupThreadResources() {
    if (g_backBmp) { DeleteObject(g_backBmp); g_backBmp = nullptr; }
    if (g_backDc) { DeleteDC(g_backDc); g_backDc = nullptr; }
    g_backW = 0; g_backH = 0;
    if (g_fontUi) { DeleteObject(g_fontUi); g_fontUi = nullptr; }
    if (g_fontSmall) { DeleteObject(g_fontSmall); g_fontSmall = nullptr; }
    if (g_fontBold) { DeleteObject(g_fontBold); g_fontBold = nullptr; }
    if (g_editBrush) { DeleteObject(g_editBrush); g_editBrush = nullptr; }
    UnregisterClassW(L"KastCityPhoneWebHost", g_module);
    UnregisterClassW(L"KastCityPhoneWnd", g_module);
    if (g_wv2Dll) { FreeLibrary(g_wv2Dll); g_wv2Dll = nullptr; }
}

DWORD WINAPI phoneThreadProc(LPVOID) {
    HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    loadPhoneConfig();
    g_gameHwnd = findGameWindow();
    g_dpi = queryWindowDpi(g_gameHwnd);

    std::wstring dllPath;
    if (!findWebView2Dll(dllPath, g_runtimeVer)) {
        util::log("phone: Microsoft Edge WebView2 Runtime not found in EdgeWebView or Edge folders.");
        g_available = false;
        if (SUCCEEDED(comHr)) CoUninitialize();
        return 0;
    }

    util::log("phone: Loading WebView2 DLL: %s (ver %s)", wideToUtf8(dllPath).c_str(), wideToUtf8(g_runtimeVer).c_str());
    g_wv2Dll = LoadLibraryExW(dllPath.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!g_wv2Dll) {
        util::log("phone: LoadLibraryExW failed err=%lu", GetLastError());
        g_available = false;
        if (SUCCEEDED(comHr)) CoUninitialize();
        return 0;
    }
    auto createEnv = reinterpret_cast<FnCreateWebViewEnvironmentWithOptionsInternal>(
        GetProcAddress(g_wv2Dll, "CreateWebViewEnvironmentWithOptionsInternal"));
    if (!createEnv) {
        util::log("phone: CreateWebViewEnvironmentWithOptionsInternal export not found.");
        g_available = false;
        cleanupThreadResources();
        if (SUCCEEDED(comHr)) CoUninitialize();
        return 0;
    }

    g_editBrush = CreateSolidBrush(RGB(24, 24, 36));
    recreateFonts();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = phoneWndProc;
    wc.hInstance = g_module;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"KastCityPhoneWnd";
    RegisterClassExW(&wc);

    WNDCLASSEXW hostWc{};
    hostWc.cbSize = sizeof(hostWc);
    hostWc.lpfnWndProc = webHostWndProc;
    hostWc.hInstance = g_module;
    hostWc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    hostWc.lpszClassName = L"KastCityPhoneWebHost";
    RegisterClassExW(&hostWc);

    g_phoneHwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_NOACTIVATE,
        L"KastCityPhoneWnd", L"KastCity Phone",
        WS_POPUP | WS_CLIPCHILDREN,
        100, 100, sdp(360), sdp(660),
        g_gameHwnd, nullptr, g_module, nullptr);

    if (!g_phoneHwnd) {
        g_available = false;
        cleanupThreadResources();
        if (SUCCEEDED(comHr)) CoUninitialize();
        return 0;
    }

    g_homeHostHwnd = CreateWindowExW(
        0, L"KastCityPhoneWebHost", L"",
        WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
        0, 0, 100, 100,
        g_phoneHwnd, nullptr, g_module, nullptr);

    g_webHostHwnd = CreateWindowExW(
        0, L"KastCityPhoneWebHost", L"",
        WS_CHILD | WS_CLIPCHILDREN,
        -10, -10, 1, 1,
        g_phoneHwnd, nullptr, g_module, nullptr);

    g_urlEdit = CreateWindowExW(
        0, L"EDIT", L"kastcity.os",
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
        74, 34, 180, dp(16),
        g_phoneHwnd, reinterpret_cast<HMENU>(INT_PTR(kIdUrl)), g_module, nullptr);
    if (g_urlEdit) {
        SendMessageW(g_urlEdit, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontSmall), TRUE);
        g_origEditProc = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(g_urlEdit, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(urlEditProc)));
    }

    applyWindowAlpha(g_opacityPct.load(std::memory_order_relaxed));
    updateLayout(true);
    g_focusTimerFast = false;
    SetTimer(g_phoneHwnd, kTimerFocusGuard, 180, nullptr);
    SetTimer(g_phoneHwnd, kTimerClock, 10000, nullptr);

    std::wstring profileDir = util::dataDir() + L"WebView2Profile";
    CreateDirectoryW(profileDir.c_str(), nullptr);

    auto* opts = new EnvOptionsImpl();
    auto* envH = new EnvHandlerImpl();
    HRESULT hr = createEnv(true, 0, profileDir.c_str(), opts, envH);
    opts->Release();
    envH->Release();
    if (FAILED(hr)) {
        util::log("phone: createEnv failed hr=0x%08X", unsigned(hr));
        g_available = false;
    }

    MSG m{};
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }

    cleanupThreadResources();
    if (SUCCEEDED(comHr)) CoUninitialize();
    return 0;
}

// ---- Script-thread helpers for Garage, Map, World & State Sync ----

Vehicle currentPlayerVehicle() {
    Ped me = game::me();
    if (!me.valid()) return Vehicle{};
    Vehicle v = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
    if (game::exists(v)) return v;
    const bool inAny = (PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE) != FALSE) ||
                       (PED::IS_PED_IN_ANY_VEHICLE(me, TRUE, FALSE, FALSE) != FALSE);
    if (inAny) {
        v = PED::GET_VEHICLE_PED_IS_USING(me, TRUE);
        if (game::exists(v)) return v;
        v = PLAYER::GET_PLAYERS_LAST_VEHICLE();
        if (game::exists(v)) return v;
        v = PLAYER::VI_GET_PLAYERS_LAST_VEHICLE_B();
        if (game::exists(v)) return v;
        Vector3 mp = game::coords(me);
        auto nearV = game::nearbyVehicles(5.5f, 8);
        float bestD = 999.0f;
        Vehicle best{};
        for (const auto& nv : nearV) {
            if (!game::exists(nv)) continue;
            float d = game::dist(mp, game::coords(nv));
            if (d < bestD) { bestD = d; best = nv; }
        }
        if (game::exists(best)) return best;
    }
    return Vehicle{};
}

Vehicle resolveLastVehicle() {
    if (game::exists(g_lastPlayerVeh)) return g_lastPlayerVeh;
    Vehicle v = PLAYER::GET_PLAYERS_LAST_VEHICLE();
    if (game::exists(v)) {
        g_lastPlayerVeh = v;
        return v;
    }
    v = PLAYER::VI_GET_PLAYERS_LAST_VEHICLE_B();
    if (game::exists(v)) {
        g_lastPlayerVeh = v;
        return v;
    }
    return Vehicle{};
}

void pushGarageAndBookmarksJson() {
    auto saved = vsaved::list();
    auto bms = bookmarks::list();

    std::wstring json = L"{\"type\":\"garage\",\"saved\":[";
    for (size_t i = 0; i < saved.size(); ++i) {
        if (i) json += L',';
        json += L"{\"name\":\"" + escapeJsonWide(utf8ToWide(saved[i].name)) + L"\"}";
    }
    json += L"],\"bookmarks\":[";
    for (size_t i = 0; i < bms.size(); ++i) {
        if (i) json += L',';
        json += L"{\"name\":\"" + escapeJsonWide(utf8ToWide(bms[i].name)) + L"\"}";
    }
    json += L"]}";
    enqueueJsonToPhone(json);
}

void pushVehicleSearchJson(const std::string& rawQuery) {
    const std::string q = toLowerAscii(util::trim(rawQuery));
    const auto& list = models::list(models::VEHICLES);

    std::wstring json = L"{\"type\":\"vehresults\",\"items\":[";
    int count = 0;
    for (size_t i = 0; i < list.size() && count < 24; ++i) {
        const auto& m = list[i];
        if (m.state < 0) continue;
        std::string disp = models::vehicleName(m);
        if (!q.empty()) {
            std::string hay = toLowerAscii(disp + " " + m.name + " " + m.category);
            if (hay.find(q) == std::string::npos) continue;
        }
        if (count++) json += L',';
        json += L"{\"idx\":" + std::to_wstring(i) +
                L",\"name\":\"" + escapeJsonWide(utf8ToWide(disp)) +
                L"\",\"cat\":\"" + escapeJsonWide(utf8ToWide(m.category)) + L"\"}";
    }
    json += L"]}";
    enqueueJsonToPhone(json);
}

void pushLocationSearchJson(const std::string& rawQuery) {
    const Vector3 mePos = game::me().valid() ? game::coords(game::me()) : game::vec(0.f, 0.f, 0.f);
    const auto places = locations::find(util::trim(rawQuery), mePos, 20);

    std::wstring json = L"{\"type\":\"locresults\",\"items\":[";
    for (size_t i = 0; i < places.size(); ++i) {
        if (i) json += L',';
        int distM = int(std::round(game::dist(mePos, places[i].pos)));
        json += L"{\"name\":\"" + escapeJsonWide(utf8ToWide(places[i].name)) +
                L"\",\"dist\":" + std::to_wstring(distM) + L"}";
    }
    json += L"]}";
    enqueueJsonToPhone(json);
}

void bringLastVehicleToPlayer() {
    Ped me = game::me();
    if (!me.valid()) return;

    Vehicle cur = game::vehicle();
    Vehicle target = resolveLastVehicle();
    if (!game::exists(target)) {
        util::toast("Telefon: Son aracın dünyada bulunamadı (Garajım'dan çağırabilirsin)");
        postPhoneToast(L"Son aracın bulunamadı — Garajım'dan çağırabilirsin");
        return;
    }
    if (game::exists(cur) && cur == target) {
        util::toast("Telefon: Zaten bu aracın içindesin");
        postPhoneToast(L"Zaten bu aracın içindesin");
        return;
    }

    Vector3 dst = game::offset(me, 0.f, 5.2f, 0.6f);
    float h = game::heading(me);
    ENTITY::_SET_ENTITY_COORDS_AND_HEADING_NO_OFFSET(target, dst, h + 1.5707963f, FALSE, FALSE, 0.f);
    VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(target, FALSE, 0, FALSE);
    ENTITY::FREEZE_ENTITY_POSITION(target, FALSE);

    std::string nm = models::vehicleName(game::modelOf(target));
    if (nm.empty()) nm = "Araç";
    util::toast("Telefon: %s yanına getirildi", nm.c_str());
    postPhoneToast(utf8ToWide(nm) + L" yanına getirildi");
}

void pushSpotlightSearchJson(const std::string& rawQuery) {
    const std::string q = toLowerAscii(util::trim(rawQuery));
    if (q.size() < 2) {
        enqueueJsonToPhone(L"{\"type\":\"spotlight\",\"vehs\":[],\"locs\":[]}");
        return;
    }
    std::wstring json = L"{\"type\":\"spotlight\",\"vehs\":[";
    const auto& vlist = models::list(models::VEHICLES);
    int vc = 0;
    for (size_t i = 0; i < vlist.size() && vc < 5; ++i) {
        const auto& m = vlist[i];
        if (m.state < 0) continue;
        std::string disp = models::vehicleName(m);
        if (toLowerAscii(disp + " " + m.name).find(q) == std::string::npos) continue;
        if (vc++) json += L',';
        json += L"{\"idx\":" + std::to_wstring(i) + L",\"name\":\"" + escapeJsonWide(utf8ToWide(disp)) + L"\"}";
    }
    json += L"],\"locs\":[";
    const Vector3 mePos = game::me().valid() ? game::coords(game::me()) : game::vec(0.f, 0.f, 0.f);
    const auto places = locations::find(util::trim(rawQuery), mePos, 5);
    int lc = 0;
    for (const auto& p : places) {
        if (lc++) json += L',';
        json += L"{\"name\":\"" + escapeJsonWide(utf8ToWide(p.name)) + L"\"}";
    }
    json += L"]}";
    enqueueJsonToPhone(json);
}

void syncTrainerState(bool forceNow) {
    static ULONGLONG s_lastSampleMs = 0;
    static ULONGLONG s_lastTelMs = 0;
    static float s_smoothKmh = 0.0f;
    static float s_smoothRpm = 0.0f;
    static float s_lastSentKmh = -1.0f;
    static float s_lastSentRpm = -1.0f;
    static PhoneSyncState s_lastSent{};
    static bool s_hasSent = false;

    ULONGLONG now = GetTickCount64();
    const bool phoneVisible = g_open.load(std::memory_order_relaxed) || g_miniMode.load(std::memory_order_relaxed) || (g_animDir > 0);
    if (!forceNow && !phoneVisible) return;  // Skip native sampling & IPC completely when phone is hidden

    const bool cpActive = g_open.load(std::memory_order_relaxed) && g_carPlayMode.load(std::memory_order_relaxed);
    static int s_simGear = 1;
    static float s_prevRawKmh = 0.0f;
    static float s_smoothAccel = 0.0f;
    static float s_shiftDip = 0.0f;

    // High-frequency smoothed CarPlay telemetry (lightweight JSON, ~22 Hz)
    if (cpActive && (forceNow || (now - s_lastTelMs >= 45))) {
        float dt = (s_lastTelMs > 0) ? std::min(0.25f, std::max(0.01f, float(now - s_lastTelMs) / 1000.0f)) : 0.05f;
        s_lastTelMs = now;
        static Vector3 s_prevTelPos{};
        static bool s_hasTelPos = false;
        static Vehicle s_prevTelVeh{};
        static float s_maxKmh = 0.0f;
        static float s_zeroBest = 0.0f;
        static uint64_t s_zeroStartMs = 0;
        static bool s_zeroArmed = true;
        Vehicle vTel = currentPlayerVehicle();
        if (game::exists(vTel)) {
            if (!s_hasTelPos || vTel != s_prevTelVeh) {
                s_simGear = 1;
                s_prevRawKmh = 0.0f;
                s_smoothAccel = 0.0f;
                s_shiftDip = 0.0f;
                s_maxKmh = 0.0f;
                s_zeroBest = 0.0f;
                s_zeroStartMs = 0;
                s_zeroArmed = true;
            }
            float rawKmh = std::max(0.0f, ENTITY::GET_ENTITY_SPEED(vTel) * 3.6f);
            Vector3 curPos = game::coords(vTel);
            if (s_hasTelPos && vTel == s_prevTelVeh && dt > 0.005f) {
                float posKmh = (game::dist(curPos, s_prevTelPos) / dt) * 3.6f;
                if (rawKmh < 0.5f && posKmh > 2.0f && posKmh < 550.0f) rawKmh = posKmh;
            }
            s_prevTelPos = curPos;
            s_prevTelVeh = vTel;
            s_hasTelPos = true;

            // Smooth, continuous acceleration & braking curve (no abrupt drop below 1.5 km/h)
            const bool braking = (rawKmh < s_smoothKmh);
            const float maxStep = braking ? (10.0f + dt * 135.0f) : (18.0f + dt * 165.0f);
            const float clamped = std::max(s_smoothKmh - maxStep, std::min(s_smoothKmh + maxStep, rawKmh));
            const float tau = braking ? 8.2f : 11.0f;
            const float alphaSpd = 1.0f - std::exp(-dt * tau);
            s_smoothKmh += (clamped - s_smoothKmh) * alphaSpd;
            if (rawKmh < 0.35f && s_smoothKmh < 2.0f) {
                s_smoothKmh *= std::exp(-dt * 9.0f);
                if (s_smoothKmh < 0.25f) s_smoothKmh = 0.0f;
            }

            // Longitudinal acceleration (km/h per second) for natural throttle/coasting RPM response
            const float instAccel = std::clamp((rawKmh - s_prevRawKmh) / dt, -90.0f, 90.0f);
            s_prevRawKmh = rawKmh;
            s_smoothAccel += (instAccel - s_smoothAccel) * (1.0f - std::exp(-dt * 6.5f));

            // 6-speed hysteresis gear model (prevents hunting/jumps at fixed speed boundaries)
            static constexpr float kUpKmh[5]   = {42.0f, 82.0f, 126.0f, 174.0f, 224.0f};
            static constexpr float kDownKmh[5] = {28.0f, 62.0f, 102.0f, 146.0f, 194.0f};
            static constexpr float kGearMin[6] = {0.0f,  24.0f,  58.0f,  98.0f, 142.0f, 190.0f};
            static constexpr float kGearMax[6] = {46.0f, 88.0f, 134.0f, 184.0f, 236.0f, 325.0f};
            const float sk = s_smoothKmh;
            const int prevGear = s_simGear;
            if (sk < 0.8f) {
                s_simGear = 1;
            } else {
                while (s_simGear < 6 && sk > kUpKmh[s_simGear - 1]) ++s_simGear;
                while (s_simGear > 1 && sk < kDownKmh[s_simGear - 2]) --s_simGear;
            }
            if (s_simGear > prevGear) s_shiftDip = 1.0f;
            else if (s_simGear < prevGear) s_shiftDip = -0.35f;  // brief rev-match blip on downshift
            s_shiftDip *= std::exp(-dt * 11.0f);
            if (std::fabs(s_shiftDip) < 0.01f) s_shiftDip = 0.0f;

            float targetRpm = 12.0f;
            if (sk >= 0.8f) {
                const int gi = std::clamp(s_simGear - 1, 0, 5);
                const float ratio = std::clamp((sk - kGearMin[gi]) / std::max(1.0f, kGearMax[gi] - kGearMin[gi]), 0.0f, 1.0f);
                const float baseRpm = (gi == 0 ? 18.0f : 26.0f) + ratio * (gi == 0 ? 74.0f : 66.0f);
                const float loadBias = std::clamp(s_smoothAccel * 0.35f, -15.0f, 12.0f);
                targetRpm = std::clamp(baseRpm + loadBias - s_shiftDip * 18.0f, 12.0f, 99.0f);
            }
            const float rpmTau = (targetRpm > s_smoothRpm) ? 11.0f : 7.5f;
            s_smoothRpm += (targetRpm - s_smoothRpm) * (1.0f - std::exp(-dt * rpmTau));
        } else {
            s_simGear = 1;
            s_prevRawKmh = 0.0f;
            s_smoothAccel = 0.0f;
            s_shiftDip = 0.0f;
            float alphaOut = 1.0f - std::exp(-dt * 10.0f);
            s_smoothKmh += (0.0f - s_smoothKmh) * alphaOut;
            s_smoothRpm += (0.0f - s_smoothRpm) * alphaOut;
            if (s_smoothKmh < 0.25f) s_smoothKmh = 0.0f;
            if (s_smoothRpm < 0.5f) s_smoothRpm = 0.0f;
        }
        static int s_lastSentHp = -1;
        static int s_lastSentFuel = -2;
        static char s_lastSentGear = 0;
        static float s_lastSentZero = -1.0f;
        static int s_lastSentMax = -1;

        int hpPct = 100;
        int fuelPct = -1;
        char gearCh = 'N';
        if (game::exists(vTel)) {
            auto normVehHp = [](float h) -> int {
                if (!std::isfinite(h) || h <= 0.0f) return -1;
                if (h <= 1.05f) return std::max(0, std::min(100, int(h * 100.0f + 0.5f)));
                if (h <= 100.5f) return std::max(0, std::min(100, int(h + 0.5f)));
                return std::max(0, std::min(100, int((h / 1000.0f) * 100.0f + 0.5f)));
            };
            int ePct = normVehHp(VEHICLE::GET_VEHICLE_ENGINE_HEALTH(vTel));
            int bPct = normVehHp(VEHICLE::GET_VEHICLE_BODY_HEALTH(vTel));
            int tPct = normVehHp(VEHICLE::GET_VEHICLE_PETROL_TANK_HEALTH(vTel));
            int entMax = ENTITY::GET_ENTITY_MAX_HEALTH(vTel, FALSE);
            int entCur = ENTITY::GET_ENTITY_HEALTH(vTel);
            int entPct = (entMax > 0 && entCur > 0) ? std::max(0, std::min(100, (entCur * 100) / entMax)) : -1;
            if (ePct >= 0 && bPct >= 0) hpPct = std::min(ePct, bPct);
            else if (ePct >= 0) hpPct = ePct;
            else if (bPct >= 0) hpPct = bPct;
            else if (tPct >= 0) hpPct = tPct;
            else if (entPct >= 0) hpPct = entPct;
            else hpPct = (VEHICLE::IS_VEHICLE_DRIVEABLE(vTel, FALSE, FALSE) != FALSE) ? 100 : 0;
            float fCap = 0.0f, fLvl = 0.0f;
            if (vfuel::read(vTel, &fCap, &fLvl) && fCap > 0.0f) {
                fuelPct = std::max(0, std::min(100, int((fLvl / fCap) * 100.0f + 0.5f)));
            }
            if (s_smoothKmh < 0.8f) { gearCh = 'N'; s_zeroArmed = true; s_zeroStartMs = 0; }
            else gearCh = char('0' + std::clamp(s_simGear, 1, 6));
            if (s_smoothKmh > s_maxKmh) s_maxKmh = s_smoothKmh;
            if (s_zeroArmed && s_smoothKmh >= 4.0f && s_zeroStartMs == 0) s_zeroStartMs = now;
            if (s_zeroStartMs > 0 && s_smoothKmh >= 100.0f) {
                float el = float(now - s_zeroStartMs) / 1000.0f;
                if (el >= 0.5f && el <= 30.0f) s_zeroBest = el;
                s_zeroStartMs = 0;
                s_zeroArmed = false;
            }
        } else {
            s_zeroStartMs = 0;
            s_zeroArmed = true;
        }
        float zeroShow = (s_zeroStartMs > 0) ? (float(now - s_zeroStartMs) / 1000.0f) : s_zeroBest;
        int maxInt = int(s_maxKmh + 0.5f);
        if (forceNow || std::fabs(s_smoothKmh - s_lastSentKmh) >= 0.35f || std::fabs(s_smoothRpm - s_lastSentRpm) >= 1.2f ||
            hpPct != s_lastSentHp || fuelPct != s_lastSentFuel || gearCh != s_lastSentGear || std::fabs(zeroShow - s_lastSentZero) >= 0.1f || maxInt != s_lastSentMax) {
            s_lastSentKmh = s_smoothKmh;
            s_lastSentRpm = s_smoothRpm;
            s_lastSentHp = hpPct;
            s_lastSentFuel = fuelPct;
            s_lastSentGear = gearCh;
            s_lastSentZero = zeroShow;
            s_lastSentMax = maxInt;
            wchar_t tbuf[192]{};
            swprintf_s(tbuf, L"{\"type\":\"tel\",\"s\":%.1f,\"r\":%.1f,\"g\":\"%c\",\"h\":%d,\"f\":%d,\"z\":%.1f,\"m\":%d}",
                       double(s_smoothKmh), double(s_smoothRpm), wchar_t(gearCh), hpPct, fuelPct, double(zeroShow), maxInt);
            enqueueJsonToPhone(tbuf);
        }
    }

    if (!forceNow && s_hasSent && (now - s_lastSampleMs < 200)) return;
    s_lastSampleMs = now;

    const player::State& ps = player::state();
    PhoneSyncState cur{};
    cur.god = ps.god;
    cur.neverWanted = ps.neverWanted;
    cur.stamina = ps.stamina;
    cur.noRagdoll = ps.noRagdoll;
    cur.superJump = ps.superJump;
    cur.fastRun = (ps.runSpeed > 1.15f);
    cur.invisible = ps.invisible;
    cur.policeIgnore = ps.policeIgnore;
    cur.moonGravity = g_moonGravity;
    cur.noclipOn = noclip::active();
    cur.freecamOn = freecam::active();
    cur.clockFrozen = world::clockFrozen();
    cur.infAmmo = weapons::infAmmo();
    cur.explosiveAmmo = weapons::explosiveAmmo();
    cur.activeWeather = g_activeWeather;
    Vehicle curV = currentPlayerVehicle();
    cur.inVehicle = game::exists(curV);
    int rawSpeedForAction = 0;
    if (cur.inVehicle) {
        float mps = ENTITY::GET_ENTITY_SPEED(curV);
        rawSpeedForAction = std::max(0, int(mps * 3.6f + 0.5f));
        cur.speedKmh = cpActive ? int(s_smoothKmh + 0.5f) : 0;
        cur.rpmPct = cpActive ? int(s_smoothRpm + 0.5f) : 0;
    } else if (!cpActive) {
        s_smoothKmh = 0.0f;
        s_smoothRpm = 0.0f;
    }
    Ped mePed = game::me();
    if (mePed.valid()) {
        cur.aiming = (PLAYER::IS_PLAYER_FREE_AIMING(game::player()) != FALSE) || (PED::IS_PED_SHOOTING(mePed) != FALSE);
    }
    cur.clockGame = g_clockGame.load(std::memory_order_relaxed);
    cur.autoCarPlay = g_autoCarPlay.load(std::memory_order_relaxed);
    cur.actionMode = g_actionMode.load(std::memory_order_relaxed);
    cur.dimCarPlay = g_dimCarPlay.load(std::memory_order_relaxed);
    cur.dimMenuOpen = g_dimMenuOpen.load(std::memory_order_relaxed);
    cur.landscape = g_landscapeMode.load(std::memory_order_relaxed);
    cur.carplay = g_carPlayMode.load(std::memory_order_relaxed);
    // Auto-CarPlay transition is handled every frame in phone::tick()
    const bool highAction = cur.aiming || (cur.inVehicle && rawSpeedForAction >= 100);
    g_actionDimActive.store(highAction, std::memory_order_relaxed);
    g_menuDimActive.store(ui::isOpen(), std::memory_order_relaxed);
    static ULONGLONG s_lastAutoMiniMs = 0;
    if (highAction && cur.actionMode == 2 && g_open.load(std::memory_order_relaxed) && !g_textInputActive.load(std::memory_order_relaxed) && (now - s_lastAutoMiniMs > 2500)) {
        s_lastAutoMiniMs = now;
        if (g_phoneHwnd) PostMessageW(g_phoneHwnd, kMsgAutoMini, 0, 0);
    }
    cur.scalePct = g_scalePct.load(std::memory_order_relaxed);
    cur.webZoomPct = g_webZoomPct.load(std::memory_order_relaxed);
    cur.mediaVolumePct = g_mediaVolumePct.load(std::memory_order_relaxed);
    cur.brightnessPct = g_brightnessPct.load(std::memory_order_relaxed);
    cur.opacityPct = g_opacityPct.load(std::memory_order_relaxed);
    cur.carPlayOpacityPct = g_carPlayOpacityPct.load(std::memory_order_relaxed);
    cur.hoverMouseLock = g_hoverMouseLock.load(std::memory_order_relaxed);
    cur.driveMode = g_driveMode.load(std::memory_order_relaxed);
    cur.hotkeyVk = g_hotkeyVk.load(std::memory_order_relaxed);

    Vehicle nameV = cur.inVehicle ? curV : resolveLastVehicle();
    cur.hasLastCar = game::exists(nameV);
    if (cur.hasLastCar) {
        cur.lastCarName = models::vehicleName(game::modelOf(nameV));
        if (cur.lastCarName.empty()) cur.lastCarName = cur.inVehicle ? "Araç" : "Son Araç";
    }

    if (game::me().valid()) {
        cur.wantedLevel = ps.neverWanted ? 0 : PLAYER::GET_PLAYER_WANTED_LEVEL(game::me());
        cur.clockHour = CLOCK::GET_CLOCK_HOURS();
        cur.clockMinute = CLOCK::GET_CLOCK_MINUTES();
    }

    if (forceNow || !s_hasSent || cur != s_lastSent) {
        s_lastSent = cur;
        s_hasSent = true;
        {
            std::lock_guard<std::mutex> lk(g_stateMtx);
            g_sharedState = cur;
        }
        enqueueJsonToPhone(buildStateJson());
    }
}

}  // namespace

namespace phone {

void init() {
    if (g_running.exchange(true)) return;
    g_available = true;
    g_thread = CreateThread(nullptr, 0, phoneThreadProc, nullptr, 0, &g_threadId);
}

void onKeyboard(DWORD key, WORD, BYTE, BOOL, BOOL isWithAlt, BOOL wasDownBefore, BOOL isUpNow) {
    if (key == VK_F4 || key == VK_F2 || int(key) == ui::hotkey(ui::Hotkey::Menu)) {
        if (!isUpNow && !wasDownBefore) {
            g_textInputActive.store(false, std::memory_order_relaxed);
        }
        return;
    }
    if (isUpNow || wasDownBefore) return;

    // If ViceHook's plugin reload key (e.g. Insert) is pressed, begin closing the WebView2 UI thread
    // asynchronously before FreeLibrary enters DllMain under the Loader Lock.
    const int reloadVk = ui::vhKey(1);
    if (reloadVk > 0 && int(key) == reloadVk && !ui::capturingKey() && !ui::textInputActive()) {
        if (g_phoneHwnd && IsWindow(g_phoneHwnd)) {
            PostMessageW(g_phoneHwnd, WM_CLOSE, 0, 0);
        }
    }

    if (int(key) == g_hotkeyVk.load(std::memory_order_relaxed)) {
        if (ui::capturingKey() || ui::textInputActive()) return;
        g_lastKbHandlerMs.store(GetTickCount64(), std::memory_order_relaxed);
        toggle();
        return;
    }

    // Hardware media keys work whenever mini-player or a web media tab is active
    if (g_phoneHwnd && IsWindow(g_phoneHwnd) && (g_miniMode.load(std::memory_order_relaxed) || g_hasWebTab)) {
        if (key == VK_MEDIA_PLAY_PAUSE) { PostMessageW(g_phoneHwnd, kMsgMiniCmd, 1, 0); return; }
        if (key == VK_MEDIA_PREV_TRACK) { PostMessageW(g_phoneHwnd, kMsgMiniCmd, 2, 0); return; }
        if (key == VK_MEDIA_NEXT_TRACK) { PostMessageW(g_phoneHwnd, kMsgMiniCmd, 3, 0); return; }
    }

    // Mini-player dedicated Alt+ shortcuts & on-demand cursor interaction mode (zero conflict with HOME / F2 / F4)
    if (g_miniMode.load(std::memory_order_relaxed) && g_phoneHwnd && IsWindow(g_phoneHwnd)) {
        if (key == VK_ESCAPE && g_miniCursorMode.load(std::memory_order_relaxed)) {
            PostMessageW(g_phoneHwnd, kMsgMiniToggleCursor, 2, 0);
            return;
        }
        const bool altHeld = (isWithAlt != FALSE) || ((GetAsyncKeyState(VK_MENU) & 0x8000) != 0);
        if (altHeld) {
            if (key == 'M') { PostMessageW(g_phoneHwnd, kMsgMiniToggleCursor, 0, 0); return; }
            if (key == VK_SPACE) { PostMessageW(g_phoneHwnd, kMsgMiniCmd, 1, 0); return; }
            if (key == VK_LEFT) { PostMessageW(g_phoneHwnd, kMsgMiniCmd, 2, 0); return; }
            if (key == VK_RIGHT) { PostMessageW(g_phoneHwnd, kMsgMiniCmd, 3, 0); return; }
            if (key == VK_UP) { PostMessageW(g_phoneHwnd, kMsgMiniCmd, 4, 0); return; }
            if (key == VK_DOWN) { PostMessageW(g_phoneHwnd, kMsgMiniCmd, 5, 0); return; }
        }
    }
}

void tick() {
    // Track the player's current vehicle even while phone is closed so "Son Aracımı Getir" & Auto-CarPlay stay reliable
    Vehicle curVeh = currentPlayerVehicle();
    const bool inVehNow = game::exists(curVeh);
    if (inVehNow) {
        g_lastPlayerVeh = curVeh;
        kc::vehicle::applyDriveMode(curVeh, g_driveMode.load(std::memory_order_relaxed));
    }

    const bool open = g_open.load(std::memory_order_relaxed);
    static bool s_prevInVehTick = false;
    if (inVehNow && !s_prevInVehTick && open && g_autoCarPlay.load(std::memory_order_relaxed) &&
        !g_carPlayMode.load(std::memory_order_relaxed) && g_phoneHwnd) {
        PostMessageW(g_phoneHwnd, kMsgAutoCarPlay, 0, 0);
    }
    s_prevInVehTick = inVehNow;
    const bool lingering = GetTickCount64() < g_blockLingerUntilMs.load(std::memory_order_relaxed);

    const bool typing = g_textInputActive.load(std::memory_order_relaxed);
    if ((open && typing) || lingering) {
        pads::block(VH_BLOCK_KEYBOARD);
    }

    std::queue<std::string> todo;
    {
        std::lock_guard<std::mutex> lk(g_actionMtx);
        std::swap(todo, g_actions);
    }

    bool actionRan = false;
    while (!todo.empty()) {
        const std::string act = todo.front();
        todo.pop();
        actionRan = true;

        if (act == "kastcity:god") {
            const player::State before = player::state();
            player::state().god = !before.god;
            player::applyOffs(before);
            const bool on = player::state().god;
            util::toast(on ? "Telefon: Ölümsüzlük AÇIK" : "Telefon: Ölümsüzlük KAPALI");
            postPhoneToast(on ? L"Ölümsüzlük AÇIK" : L"Ölümsüzlük KAPALI");
        } else if (act == "kastcity:neverwanted") {
            const player::State before = player::state();
            player::state().neverWanted = !before.neverWanted;
            if (player::state().neverWanted && game::me().valid()) {
                PLAYER::CLEAR_PLAYER_WANTED_LEVEL(game::me());
            }
            player::applyOffs(before);
            const bool on = player::state().neverWanted;
            util::toast(on ? "Telefon: Asla Aranma AÇIK" : "Telefon: Asla Aranma KAPALI");
            postPhoneToast(on ? L"Asla Aranma AÇIK" : L"Asla Aranma KAPALI");
        } else if (act == "kastcity:stamina") {
            const player::State before = player::state();
            player::state().stamina = !before.stamina;
            player::applyOffs(before);
            const bool on = player::state().stamina;
            util::toast(on ? "Telefon: Sınırsız Kondisyon AÇIK" : "Telefon: Sınırsız Kondisyon KAPALI");
            postPhoneToast(on ? L"Sınırsız Kondisyon AÇIK" : L"Sınırsız Kondisyon KAPALI");
        } else if (act == "kastcity:noragdoll") {
            const player::State before = player::state();
            player::state().noRagdoll = !before.noRagdoll;
            player::applyOffs(before);
            const bool on = player::state().noRagdoll;
            util::toast(on ? "Telefon: Düşme Koruması AÇIK" : "Telefon: Düşme Koruması KAPALI");
            postPhoneToast(on ? L"Düşme Koruması AÇIK" : L"Düşme Koruması KAPALI");
        } else if (act == "kastcity:superjump") {
            const player::State before = player::state();
            player::state().superJump = !before.superJump;
            player::applyOffs(before);
            const bool on = player::state().superJump;
            postPhoneToast(on ? L"Süper Zıplama AÇIK" : L"Süper Zıplama KAPALI");
        } else if (act == "kastcity:fastrun") {
            const player::State before = player::state();
            bool on = !(before.runSpeed > 1.15f);
            player::state().runSpeed = on ? 2.0f : 1.0f;
            player::applyOffs(before);
            postPhoneToast(on ? L"Hızlı Koşu AÇIK" : L"Hızlı Koşu KAPALI");
        } else if (act == "kastcity:heal") {
            if (kc::player::fullRecovery()) {
                postPhoneToast(L"Can & Zırh dolduruldu");
            }
        } else if (act == "kastcity:invisible") {
            const player::State before = player::state();
            player::state().invisible = !before.invisible;
            player::applyOffs(before);
            const bool on = player::state().invisible;
            postPhoneToast(on ? L"Görünmezlik AÇIK" : L"Görünmezlik KAPALI");
        } else if (act == "kastcity:policeignore") {
            const player::State before = player::state();
            player::state().policeIgnore = !before.policeIgnore;
            player::applyOffs(before);
            const bool on = player::state().policeIgnore;
            postPhoneToast(on ? L"Polis Görmezden Gel AÇIK" : L"Polis Görmezden Gel KAPALI");
        } else if (act == "kastcity:moongravity") {
            g_moonGravity = !g_moonGravity;
            MISC::SET_GRAVITY_LEVEL(g_moonGravity ? 2 : 0);
            postPhoneToast(g_moonGravity ? L"Ay Yerçekimi AÇIK" : L"Ay Yerçekimi KAPALI");
        } else if (act == "kastcity:noclip") {
            bool next = !noclip::active();
            noclip::setActive(next);
            postPhoneToast(next ? L"Serbest Uçuş AÇIK" : L"Serbest Uçuş KAPALI");
        } else if (act == "kastcity:freecam") {
            bool next = !freecam::active();
            freecam::setActive(next);
            postPhoneToast(next ? L"Serbest Kamera AÇIK" : L"Serbest Kamera KAPALI");
        } else if (act == "kastcity:vehboost") {
            if (kc::vehicle::boost(kc::vehicle::current(), 18.f)) {
                postPhoneToast(L"Araç Boost uygulandı");
            } else {
                postPhoneToast(L"Önce bir araca binmelisin");
            }
        } else if (act == "kastcity:cleartraffic") {
            int removed = kc::vehicle::clearNearbyTraffic(75.f, 40);
            postPhoneToast(L"Trafik temizlendi (" + std::to_wstring(removed) + L" araç)");
        } else if (act == "kastcity:wanted") {
            if (game::me().valid()) PLAYER::CLEAR_PLAYER_WANTED_LEVEL(game::me());
            util::toast("Telefon: Aranma seviyesi sıfırlandı");
            postPhoneToast(L"Aranma seviyesi sıfırlandı");
        } else if (act == "kastcity:repair") {
            if (kc::vehicle::repair(kc::vehicle::current())) {
                util::toast("Telefon: Araç tamir edildi");
                postPhoneToast(L"Araç tamir edildi");
            } else {
                util::toast("Telefon: Bir aracın içinde değilsin");
                postPhoneToast(L"Bir aracın içinde değilsin");
            }
        } else if (act == "kastcity:flipcar") {
            if (kc::vehicle::flip(kc::vehicle::current())) {
                postPhoneToast(L"Araç düzeltildi");
            } else {
                postPhoneToast(L"Bir aracın içinde değilsin");
            }
        } else if (act == "kastcity:refuel") {
            Vehicle v = currentPlayerVehicle();
            if (game::exists(v) && vfuel::refuel(v)) {
                postPhoneToast(L"Depo dolduruldu (%100)");
            } else {
                postPhoneToast(L"Araç yakıtı doldurulamadı");
            }
        } else if (act == "kastcity:valet") {
            kc::vehicle::callValet();
        } else if (act == "kastcity:cleancar") {
            if (kc::vehicle::clean(kc::vehicle::current())) {
                postPhoneToast(L"Araç yıkandı");
            } else {
                postPhoneToast(L"Bir aracın içinde değilsin");
            }
        } else if (act == "kastcity:vehgod") {
            static bool s_vehGod = false;
            Vehicle v = currentPlayerVehicle();
            if (game::exists(v)) {
                s_vehGod = !s_vehGod;
                ENTITY::SET_ENTITY_INVINCIBLE(v, s_vehGod ? TRUE : FALSE);
                postPhoneToast(s_vehGod ? L"Araç hasar koruması: Açık" : L"Araç hasar koruması: Kapalı");
            } else {
                postPhoneToast(L"Bir aracın içinde değilsin");
            }
        } else if (act == "kastcity:bringcar") {
            bringLastVehicleToPlayer();
        } else if (act == "kastcity:syncstate") {
            // forces syncTrainerState(true) at end of tick
        } else if (act == "kastcity:refreshgarage") {
            pushGarageAndBookmarksJson();
        } else if (act.rfind("kastcity:savecar:", 0) == 0) {
            std::string label = act.substr(17);
            if (vsaved::saveCurrent(label)) {
                postPhoneToast(L"Araç garaja kaydedildi");
                pushGarageAndBookmarksJson();
            } else {
                postPhoneToast(L"Önce bir araca binmelisin");
            }
        } else if (act.rfind("kastcity:spawnsaved:", 0) == 0) {
            int idx = std::atoi(act.substr(20).c_str());
            if (vsaved::spawnIndex(idx)) {
                postPhoneToast(L"Kayıtlı aracın çağrılıyor...");
            }
        } else if (act.rfind("kastcity:delsaved:", 0) == 0) {
            int idx = std::atoi(act.substr(18).c_str());
            if (vsaved::removeIndex(idx)) {
                postPhoneToast(L"Araç garajdan silindi");
                pushGarageAndBookmarksJson();
            }
        } else if (act.rfind("kastcity:searchveh:", 0) == 0) {
            pushVehicleSearchJson(act.substr(19));
        } else if (act.rfind("kastcity:spawnveh:", 0) == 0) {
            int idx = std::atoi(act.substr(18).c_str());
            const auto& list = models::list(models::VEHICLES);
            if (idx >= 0 && idx < int(list.size())) {
                const auto& m = list[size_t(idx)];
                std::string disp = models::vehicleName(m);
                vehicles::spawnWith(m.key, disp, m.setup, {});
                postPhoneToast(utf8ToWide(disp) + L" çağrılıyor...");
            }
        } else if (act == "kastcity:waypoint") {
            if (bookmarks::toWaypoint()) {
                postPhoneToast(L"İşaretli noktaya ışınlanılıyor...");
            } else {
                postPhoneToast(L"Haritada işaretli nokta yok");
            }
        } else if (act == "kastcity:undo") {
            bookmarks::undo();
            postPhoneToast(L"Önceki konuma dönülüyor...");
        } else if (act.rfind("kastcity:tpbm:", 0) == 0) {
            int idx = std::atoi(act.substr(14).c_str());
            auto bms = bookmarks::list();
            if (idx >= 0 && idx < int(bms.size())) {
                teleport::Request r;
                r.to = bms[size_t(idx)].pos;
                r.mode = teleport::Mode::Exact;
                r.label = bms[size_t(idx)].name;
                teleport::go(r);
                postPhoneToast(utf8ToWide(r.label) + L" konumuna gidiliyor...");
            }
        } else if (act.rfind("kastcity:searchloc:", 0) == 0) {
            pushLocationSearchJson(act.substr(19));
        } else if (act.rfind("kastcity:tploc:", 0) == 0) {
            std::string name = act.substr(15);
            if (locations::teleportTo(name)) {
                postPhoneToast(utf8ToWide(name) + L" konumuna gidiliyor...");
            } else {
                postPhoneToast(L"Konum bulunamadı");
            }
        } else if (act.rfind("kastcity:settime:", 0) == 0) {
            int h = std::max(0, std::min(23, std::atoi(act.substr(17).c_str())));
            CLOCK::SET_CLOCK_TIME(h, 0, 0, FALSE);
        } else if (act.rfind("kastcity:weather:", 0) == 0) {
            std::string w = act.substr(17);
            if (w == "normal") {
                weather::backToNormal();
                g_activeWeather = "normal";
                postPhoneToast(L"Hava durumu normale döndü");
            } else if (weather::applyName(w)) {
                g_activeWeather = w;
                postPhoneToast(L"Hava durumu güncellendi");
            } else {
                postPhoneToast(L"Bu hava türü uygulanamadı");
            }
        } else if (act.rfind("kastcity:scale:", 0) == 0) {
            int sc = std::atoi(act.substr(15).c_str());
            if (sc == 85 || sc == 100 || sc == 115) {
                g_scalePct.store(sc, std::memory_order_relaxed);
                savePhoneConfig();
                if (g_phoneHwnd && IsWindow(g_phoneHwnd)) {
                    PostMessageW(g_phoneHwnd, kMsgRelayout, 0, 0);
                }
                postPhoneToast(L"Telefon boyutu %" + std::to_wstring(sc));
            }
        } else if (act == "kastcity:infammo") {
            bool next = !weapons::infAmmo();
            weapons::setInfAmmo(next);
            postPhoneToast(next ? L"Sınırsız Mermi AÇIK" : L"Sınırsız Mermi KAPALI");
        } else if (act == "kastcity:explosiveammo") {
            bool next = !weapons::explosiveAmmo();
            weapons::setExplosiveAmmo(next);
            postPhoneToast(next ? L"Patlayıcı Mermi AÇIK" : L"Patlayıcı Mermi KAPALI");
        } else if (act == "kastcity:freezetime") {
            bool next = !world::clockFrozen();
            world::setClockFrozen(next);
            postPhoneToast(next ? L"Saat Donduruldu" : L"Saat Akıyor");
        } else if (act.rfind("kastcity:savebm:", 0) == 0) {
            if (bookmarks::saveCurrent(act.substr(16))) {
                postPhoneToast(L"Konum Kaydedildi");
                pushGarageAndBookmarksJson();
            } else {
                postPhoneToast(L"Konum kaydedilemedi");
            }
        } else if (act.rfind("kastcity:spotlight:", 0) == 0) {
            pushSpotlightSearchJson(act.substr(19));
        } else if (act == "kastcity:profile:sunset") {
            CLOCK::SET_CLOCK_TIME(19, 0, 0, FALSE);
            world::setClockFrozen(true);
            weather::applyName("am_clear");
            g_activeWeather = "am_clear";
            const player::State before = player::state();
            player::state().neverWanted = true;
            if (game::me().valid()) PLAYER::CLEAR_PLAYER_WANTED_LEVEL(game::me());
            player::applyOffs(before);
            postPhoneToast(L"Gün Batımı Sürüşü");
        } else if (act == "kastcity:profile:chaos") {
            const player::State before = player::state();
            player::state().god = true;
            player::state().superJump = true;
            player::applyOffs(before);
            weapons::setInfAmmo(true);
            weapons::setExplosiveAmmo(true);
            postPhoneToast(L"Kaos Modu Aktif");
        } else if (act == "kastcity:profile:clean") {
            const player::State before = player::state();
            player::state().god = false;
            player::state().neverWanted = false;
            player::state().stamina = false;
            player::state().noRagdoll = false;
            player::state().superJump = false;
            player::state().runSpeed = 1.0f;
            player::state().invisible = false;
            player::state().policeIgnore = false;
            player::applyOffs(before);
            weapons::setInfAmmo(false);
            weapons::setExplosiveAmmo(false);
            g_moonGravity = false;
            MISC::SET_GRAVITY_LEVEL(0);
            world::setClockFrozen(false);
            weather::backToNormal();
            g_activeWeather = "normal";
            postPhoneToast(L"Temiz Başlangıç");
        } else if (act.rfind("kastcity:hotkey:", 0) == 0) {
            int vk = std::atoi(act.substr(16).c_str());
            if (isAllowedPhoneHotkey(vk)) {
                g_hotkeyVk.store(vk, std::memory_order_relaxed);
                savePhoneConfig();
                const wchar_t* nm = (vk == VK_END) ? L"END" : (vk == VK_PRIOR ? L"PGUP" : (vk == VK_F11 ? L"F11" : L"HOME"));
                postPhoneToast(std::wstring(L"Açılış tuşu: ") + nm);
            }
        }
    }

    if (open || actionRan) {
        syncTrainerState(actionRan);
    }
}

void shutdown(bool inDllMainOrExiting) {
    releaseAutoF6IfHeld();
    if (!g_running.exchange(false)) return;
    g_open.store(false, std::memory_order_relaxed);
    g_miniMode.store(false, std::memory_order_relaxed);

    if (g_phoneHwnd && IsWindow(g_phoneHwnd)) {
        PostMessageW(g_phoneHwnd, WM_CLOSE, 0, 0);
    }

    if (inDllMainOrExiting) {
        // Under the OS Loader Lock (DllMain) or process termination, never block on WaitForSingleObject.
        if (g_thread) {
            CloseHandle(g_thread);
            g_thread = nullptr;
        }
        return;
    }

    if (g_thread) {
        WaitForSingleObject(g_thread, 2500);
        CloseHandle(g_thread);
        g_thread = nullptr;
    }
}

void toggle() {
    if (!g_available.load(std::memory_order_relaxed)) {
        util::toast("WebView2 Runtime bulunamadı (Microsoft Edge WebView2 gerekli).");
        return;
    }
    requestToggleDebounced();
}

bool isOpen() { return g_open.load(std::memory_order_relaxed); }
bool isTyping() { return g_open.load(std::memory_order_relaxed) && g_textInputActive.load(std::memory_order_relaxed); }

bool isPointOverPhone(POINT screenPt) {
    if (!g_phoneHwnd || !IsWindow(g_phoneHwnd) || !IsWindowVisible(g_phoneHwnd)) return false;
    if (!g_open.load(std::memory_order_relaxed) && !g_miniMode.load(std::memory_order_relaxed)) return false;
    RECT wr{};
    if (!GetWindowRect(g_phoneHwnd, &wr)) return false;
    return PtInRect(&wr, screenPt) != FALSE;
}
bool available() { return g_available.load(std::memory_order_relaxed); }

}  // namespace phone
