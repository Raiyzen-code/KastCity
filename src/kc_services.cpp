// KastCity Independent Core Services (kc::)
#include "kc_services.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <cstdio>
#include <mmsystem.h>
#include <vector>
#include <dxgi1_4.h>
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "dxgi.lib")

namespace kc {

namespace vehicle {

Vehicle current() {
    Ped me = game::me();
    if (!game::exists(me)) return Vehicle{};
    Vehicle v = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
    if (game::exists(v)) return v;
    if (!PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE)) return Vehicle{};
    v = PED::GET_VEHICLE_PED_IS_USING(me, TRUE);
    if (game::exists(v)) return v;
    v = PLAYER::GET_PLAYERS_LAST_VEHICLE();
    if (game::exists(v)) return v;
    v = PLAYER::VI_GET_PLAYERS_LAST_VEHICLE_B();
    if (game::exists(v)) return v;
    auto nearVehs = game::nearbyVehicles(5.5f, 8);
    if (!nearVehs.empty() && game::exists(nearVehs[0])) return nearVehs[0];
    return Vehicle{};
}

bool repair(Vehicle v) {
    if (!game::exists(v)) return false;
    VEHICLE::SET_VEHICLE_FIXED(v);
    return true;
}

bool clean(Vehicle v) {
    if (!game::exists(v)) return false;
    VEHICLE::SET_VEHICLE_DIRT_LEVEL(v, 0.0f);
    return true;
}

bool flip(Vehicle v) {
    if (!game::exists(v)) return false;
    Vector3 rot = ENTITY::GET_ENTITY_ROTATION(v, 2);
    Vector3 pos = ENTITY::GET_ENTITY_COORDS(v, FALSE);
    ENTITY::SET_ENTITY_COORDS(v, game::vec(pos.x, pos.y, pos.z + 0.6f), FALSE, FALSE, FALSE, FALSE, -1.0f);
    ENTITY::SET_ENTITY_ROTATION(v, game::vec(0.0f, 0.0f, rot.z), 2, TRUE);
    return true;
}

bool boost(Vehicle v, float deltaMs) {
    if (!game::exists(v)) return false;
    VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, ENTITY::GET_ENTITY_SPEED(v) + deltaMs, FALSE);
    return true;
}

void applyDriveMode(Vehicle v, int mode, bool forceTopSpeed) {
    if (!game::exists(v)) return;
    static Vehicle s_lastVeh{};
    static int s_lastMode = 0;
    const int dm = std::clamp(mode, 0, 2);
    static constexpr float kPower[3] = {1.0f, 1.75f, 2.8f};
    static constexpr float kTop[3]   = {0.0f, 35.0f, 80.0f};
    if (dm > 0) {
        VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(v, kPower[dm]);
    } else if (s_lastMode != 0) {
        VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(v, 1.0f);
    }
    if (forceTopSpeed || v != s_lastVeh || dm != s_lastMode) {
        VEHICLE::MODIFY_VEHICLE_TOP_SPEED(v, kTop[dm]);
        s_lastVeh = v;
        s_lastMode = dm;
    }
}

int clearNearbyTraffic(float radius, int maxCount) {
    auto vehs = game::nearbyVehicles(radius, maxCount);
    Vehicle myV = current();
    int removed = 0;
    for (auto& v : vehs) {
        if (game::exists(myV) && v == myV) continue;
        Entity e = v;
        if (game::deleteEntity(e)) ++removed;
    }
    return removed;
}

bool callValet() {
    Ped me = game::me();
    if (!game::exists(me)) return false;
    if (PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE)) {
        util::notify("Vale: Zaten aracinin icindesin");
        return false;
    }
    Vehicle v = PLAYER::GET_PLAYERS_LAST_VEHICLE();
    if (!game::exists(v)) v = PLAYER::VI_GET_PLAYERS_LAST_VEHICLE_B();
    if (!game::exists(v)) {
        util::notify("Vale: Once bir araca bin (son aracini getirir)");
        return false;
    }
    const Vector3 spot = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me, game::vec(3.5f, 8.5f, 0.6f));
    const float hdg = ENTITY::GET_ENTITY_HEADING(me);
    ENTITY::SET_ENTITY_COORDS(v, spot, FALSE, FALSE, FALSE, FALSE, -1.0f);
    ENTITY::SET_ENTITY_ROTATION(v, game::vec(0.0f, 0.0f, hdg), 2, TRUE);
    VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(v, FALSE, 0, FALSE);
    VEHICLE::SET_VEHICLE_FIXED(v);
    VEHICLE::SET_VEHICLE_DIRT_LEVEL(v, 0.0f);
    VEHICLE::SET_VEHICLE_DOORS_LOCKED(v, 1);
    VEHICLE::SET_VEHICLE_ENGINE_ON(v, TRUE, TRUE, FALSE);
    VEHICLE::SET_VEHICLE_LIGHTS(v, 2);
    util::notify("Vale: Aracin yol kenarina getirildi!");
    return true;
}

}  // namespace vehicle

namespace player {

bool fullRecovery() {
    Ped me = game::me();
    if (!me.valid()) return false;
    ENTITY::SET_ENTITY_HEALTH(me, ENTITY::GET_ENTITY_MAX_HEALTH(me, FALSE), Entity{}, FALSE, FALSE);
    PED::_0x3A50383585BB93AA(me, int(util::joaat("standard_player_armour")));
    for (int i = 0; i < 6; ++i) {
        float mx = PED::VI_GET_PED_VITAL_MAX(me, i);
        if (mx > 0.f) PED::VI_SET_PED_VITAL(me, mx, i);
    }
    return true;
}

bool clearWanted() {
    Ped me = game::me();
    if (!me.valid()) return false;
    PLAYER::CLEAR_PLAYER_WANTED_LEVEL(me);
    return true;
}

}  // namespace player

namespace world {

void setTime(int hour, int minute) {
    CLOCK::SET_CLOCK_TIME(std::clamp(hour, 0, 23), std::clamp(minute, 0, 59), 0, FALSE);
}

}  // namespace world

Telemetry sampleTelemetry() {
    Telemetry t{};
    t.clockHour = std::clamp(CLOCK::GET_CLOCK_HOURS(), 0, 23);
    t.clockMinute = std::clamp(CLOCK::GET_CLOCK_MINUTES(), 0, 59);
    Ped me = game::me();
    if (game::exists(me)) {
        t.health = std::max(0, ENTITY::GET_ENTITY_HEALTH(me));
        t.maxHealth = std::max(1, ENTITY::GET_ENTITY_MAX_HEALTH(me, FALSE));
        t.wanted = std::clamp(PLAYER::GET_PLAYER_WANTED_LEVEL(me), 0, 5);
        Vehicle v = vehicle::current();
        if (game::exists(v)) {
            t.inVehicle = true;
            t.speedKmh = std::max(0, int(std::round(ENTITY::GET_ENTITY_SPEED(v) * 3.6f)));
            float fCap = 0.f, fLvl = 0.f;
            if (vfuel::read(v, &fCap, &fLvl) && fCap > 0.01f) {
                t.vehFuelPct = std::clamp(int(std::round((fLvl / fCap) * 100.f)), 0, 100);
            }
        }
    }
    return t;
}


namespace sfx {

namespace {
std::vector<uint8_t> g_wav[6];
std::once_flag g_sfxOnce;
std::atomic<ULONGLONG> g_lastNavMs{0};

std::vector<uint8_t> synthTone(float f0, float f1, float durSec, float amp) {
    constexpr uint32_t kRate = 48000;
    const uint32_t samples = std::max<uint32_t>(128, uint32_t(durSec * float(kRate)));
    const uint32_t dataBytes = samples * 2;
    std::vector<uint8_t> buf(44 + dataBytes, 0);
    auto wr32 = [&](size_t off, uint32_t v) {
        buf[off] = uint8_t(v & 0xFF); buf[off+1] = uint8_t((v >> 8) & 0xFF);
        buf[off+2] = uint8_t((v >> 16) & 0xFF); buf[off+3] = uint8_t((v >> 24) & 0xFF);
    };
    auto wr16 = [&](size_t off, uint16_t v) {
        buf[off] = uint8_t(v & 0xFF); buf[off+1] = uint8_t((v >> 8) & 0xFF);
    };
    buf[0]='R'; buf[1]='I'; buf[2]='F'; buf[3]='F';
    wr32(4, 36 + dataBytes);
    buf[8]='W'; buf[9]='A'; buf[10]='V'; buf[11]='E';
    buf[12]='f'; buf[13]='m'; buf[14]='t'; buf[15]=' ';
    wr32(16, 16); wr16(20, 1); wr16(22, 1);
    wr32(24, kRate); wr32(28, kRate * 2); wr16(32, 2); wr16(34, 16);
    buf[36]='d'; buf[37]='a'; buf[38]='t'; buf[39]='a';
    wr32(40, dataBytes);

    double phase = 0.0;
    constexpr double kTwoPi = 6.283185307179586;
    for (uint32_t i = 0; i < samples; ++i) {
        const float t = float(i) / float(samples);
        const float freq = f0 + (f1 - f0) * t;
        phase += kTwoPi * double(freq) / double(kRate);
        // Smooth cosine attack + exponential decay (zero harsh click)
        const float envIn = (t < 0.08f) ? (t / 0.08f) : 1.0f;
        const float envOut = std::pow(1.0f - t, 1.85f);
        const double wave = std::sin(phase) * 0.78 + std::sin(phase * 2.0) * 0.22;
        const int s16 = std::clamp(int(wave * double(amp * envIn * envOut) * 32767.0), -32767, 32767);
        wr16(44 + size_t(i) * 2, static_cast<uint16_t>(static_cast<int16_t>(s16)));
    }
    return buf;
}

void ensureInit() {
    std::call_once(g_sfxOnce, [] {
        g_wav[0] = synthTone(880.f,  740.f, 0.018f, 0.14f);  // Nav: ultra-soft micro-tick
        g_wav[1] = synthTone(640.f,  980.f, 0.032f, 0.18f);  // Select: crisp upward glass tap
        g_wav[2] = synthTone(600.f,  410.f, 0.028f, 0.16f);  // Off: soft downward tap
        g_wav[3] = synthTone(520.f,  360.f, 0.025f, 0.15f);  // Back: gentle swoosh-tap
        g_wav[4] = synthTone(460.f,  860.f, 0.048f, 0.18f);  // Open: smooth chime
        g_wav[5] = synthTone(680.f,  420.f, 0.040f, 0.16f);  // Close: gentle fade
    });
}
}  // namespace

void play(Sound s, bool enabled) {
    if (!enabled) return;
    ensureInit();
    const int idx = std::clamp(int(s), 0, 5);
    if (s == Sound::Nav) {
        const ULONGLONG now = GetTickCount64();
        ULONGLONG prev = g_lastNavMs.load(std::memory_order_relaxed);
        if (now - prev < 38) return;
        if (!g_lastNavMs.compare_exchange_strong(prev, now, std::memory_order_relaxed)) return;
    }
    if (!g_wav[idx].empty()) {
        PlaySoundW(reinterpret_cast<LPCWSTR>(g_wav[idx].data()), nullptr,
                   SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
    }
}

}  // namespace sfx

namespace perf {

namespace {

// -----------------------------------------------------------------------------
// 1. Harmless System-Level Optimization: EcoQoS Off + PriorityBoost + I/O Prio
//    (Zero CPU affinity pinning, zero 0.5ms kernel timers, zero RAM trimming)
// -----------------------------------------------------------------------------
struct PowerThrottlingState {
    ULONG Version;
    ULONG ControlMask;
    ULONG StateMask;
};
constexpr int   kProcessPowerThrottling       = 4;
constexpr ULONG kPowerThrottlingCurrentVer    = 1;
constexpr ULONG kPowerThrottlingExecSpeed     = 0x1;
constexpr ULONG kProcessIoPriority            = 33;
constexpr ULONG kIoPriorityHigh               = 3;

using SetProcessInfoFn    = BOOL(WINAPI*)(HANDLE, int, LPVOID, DWORD);
using NtQueryInfoProcFn   = LONG(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
using NtSetInfoProcFn     = LONG(NTAPI*)(HANDLE, ULONG, PVOID, ULONG);

std::mutex g_sysMtx;
bool  g_ecoApplied       = false;
BOOL  g_prevDisableBoost = FALSE;
bool  g_hasPrevBoost     = false;
ULONG g_prevIoPrio       = 2;
bool  g_ioPrioChanged    = false;

void applyEcoQosIoLocked(bool enable) {
    if (enable == g_ecoApplied) return;
    HANDLE hProc = GetCurrentProcess();

    auto pSetProcInfo = reinterpret_cast<SetProcessInfoFn>(
        GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetProcessInformation"));
    HMODULE hNtdll = GetModuleHandleW(L"ntdll.dll");
    auto pNtQuery = hNtdll ? reinterpret_cast<NtQueryInfoProcFn>(
        GetProcAddress(hNtdll, "NtQueryInformationProcess")) : nullptr;
    auto pNtSet = hNtdll ? reinterpret_cast<NtSetInfoProcFn>(
        GetProcAddress(hNtdll, "NtSetInformationProcess")) : nullptr;

    if (enable) {
        if (pSetProcInfo) {
            PowerThrottlingState pts{};
            pts.Version     = kPowerThrottlingCurrentVer;
            pts.ControlMask = kPowerThrottlingExecSpeed;
            pts.StateMask   = 0;  // Disable EcoQoS execution-speed throttling
            pSetProcInfo(hProc, kProcessPowerThrottling, &pts, sizeof(pts));
        }
        BOOL curDisable = FALSE;
        g_hasPrevBoost = (GetProcessPriorityBoost(hProc, &curDisable) != FALSE);
        if (g_hasPrevBoost) g_prevDisableBoost = curDisable;
        SetProcessPriorityBoost(hProc, FALSE);  // FALSE = priority boost enabled

        g_ioPrioChanged = false;
        if (pNtQuery && pNtSet) {
            ULONG curIo = 2;
            if (pNtQuery(hProc, kProcessIoPriority, &curIo, sizeof(curIo), nullptr) == 0) {
                g_prevIoPrio = curIo;
                if (curIo < kIoPriorityHigh) {
                    ULONG hi = kIoPriorityHigh;
                    if (pNtSet(hProc, kProcessIoPriority, &hi, sizeof(hi)) == 0) {
                        g_ioPrioChanged = true;
                    }
                }
            }
        }
        g_ecoApplied = true;
        util::log("perf: EcoQoS off + PriorityBoost + I/O priority enabled");
    } else {
        if (pSetProcInfo) {
            PowerThrottlingState pts{};
            pts.Version     = kPowerThrottlingCurrentVer;
            pts.ControlMask = 0;  // Hand execution-speed throttling back to OS default
            pts.StateMask   = 0;
            pSetProcInfo(hProc, kProcessPowerThrottling, &pts, sizeof(pts));
        }
        if (g_hasPrevBoost) {
            SetProcessPriorityBoost(hProc, g_prevDisableBoost);
            g_hasPrevBoost = false;
        }
        if (g_ioPrioChanged && pNtSet) {
            ULONG restoreIo = g_prevIoPrio;
            pNtSet(hProc, kProcessIoPriority, &restoreIo, sizeof(restoreIo));
            g_ioPrioChanged = false;
        }
        g_ecoApplied = false;
        util::log("perf: EcoQoS / PriorityBoost / I/O priority restored to OS default");
    }
}

// -----------------------------------------------------------------------------
// 2. Lazy DXGI Live VRAM Budget Sampling (every 1.5 s, only when opted in)
// -----------------------------------------------------------------------------
std::mutex     g_dxgiMtx;
IDXGIFactory4* g_dxgiFactory  = nullptr;
IDXGIAdapter3* g_dxgiAdapter3 = nullptr;
bool           g_dxgiTried    = false;
double         g_nextVramAt   = 0.0;
VramSnapshot   g_lastSnap{};
bool           g_guardActive  = false;

constexpr double kVramSampleIntervalSec = 1.5;

bool ensureDxgiLocked() {
    if (g_dxgiAdapter3) return true;
    if (g_dxgiTried) return false;
    g_dxgiTried = true;

    IDXGIFactory4* factory = nullptr;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory4), reinterpret_cast<void**>(&factory))) || !factory) {
        return false;
    }

    IDXGIAdapter3* bestAdapter = nullptr;
    SIZE_T bestDedicated = 0;
    IDXGIAdapter1* ad1 = nullptr;
    for (UINT idx = 0; factory->EnumAdapters1(idx, &ad1) != DXGI_ERROR_NOT_FOUND; ++idx) {
        if (!ad1) continue;
        DXGI_ADAPTER_DESC1 desc{};
        if (SUCCEEDED(ad1->GetDesc1(&desc)) && (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) == 0) {
            IDXGIAdapter3* cand = nullptr;
            if (SUCCEEDED(ad1->QueryInterface(__uuidof(IDXGIAdapter3), reinterpret_cast<void**>(&cand))) && cand) {
                if (!bestAdapter || desc.DedicatedVideoMemory > bestDedicated) {
                    if (bestAdapter) bestAdapter->Release();
                    bestAdapter = cand;
                    bestDedicated = desc.DedicatedVideoMemory;
                } else {
                    cand->Release();
                }
            }
        }
        ad1->Release();
        ad1 = nullptr;
    }

    if (!bestAdapter) {
        factory->Release();
        return false;
    }
    g_dxgiFactory  = factory;
    g_dxgiAdapter3 = bestAdapter;
    return true;
}

VramSnapshot sampleVramLocked(double now, bool force) {
    if (!force && g_lastSnap.valid && now < g_nextVramAt) {
        VramSnapshot s = g_lastSnap;
        s.profile      = std::clamp(ui::settings.perfVramProfile, 0, 2);
        s.guardActive  = g_guardActive;
        s.ecoQosActive = g_ecoApplied;
        return s;
    }
    g_nextVramAt = now + kVramSampleIntervalSec;

    VramSnapshot s{};
    s.profile      = std::clamp(ui::settings.perfVramProfile, 0, 2);
    s.guardActive  = g_guardActive;
    s.ecoQosActive = g_ecoApplied;

    if (!ensureDxgiLocked()) {
        g_lastSnap = s;
        return s;
    }

    DXGI_QUERY_VIDEO_MEMORY_INFO localInfo{};
    DXGI_QUERY_VIDEO_MEMORY_INFO nonLocalInfo{};
    const HRESULT hrLoc = g_dxgiAdapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &localInfo);
    const HRESULT hrShr = g_dxgiAdapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &nonLocalInfo);

    if (SUCCEEDED(hrLoc) && localInfo.Budget > 0) {
        constexpr double kMiB = 1024.0 * 1024.0;
        s.valid     = true;
        s.usedMb    = double(localInfo.CurrentUsage) / kMiB;
        s.budgetMb  = double(localInfo.Budget) / kMiB;
        s.usagePct  = float(std::clamp((s.usedMb / std::max(1.0, s.budgetMb)) * 100.0, 0.0, 999.0));
        if (SUCCEEDED(hrShr)) {
            s.sharedMb       = double(nonLocalInfo.CurrentUsage) / kMiB;
            s.sharedBudgetMb = double(nonLocalInfo.Budget) / kMiB;
            if (s.sharedBudgetMb > 1.0) {
                s.sharedPct = float(std::clamp((s.sharedMb / s.sharedBudgetMb) * 100.0, 0.0, 999.0));
            }
        }
    }
    g_lastSnap = s;
    return s;
}

// -----------------------------------------------------------------------------
// 3. Ultra-Safe, Stutter-Free, Throttled Distant Cleanup (>= 100 m)
// -----------------------------------------------------------------------------
struct CleanEntry {
    Entity entity{};
    bool   isVehicle = false;
    float  distM = 0.f;
};

constexpr float  kMinCleanDistM       = 100.0f;
constexpr float  kMaxCleanDistM       = 360.0f;
constexpr int    kMaxDeletesPerFrame  = 2;       // 2 entities/frame -> zero stutter
constexpr double kAutoCleanCooldown   = 18.0;    // 15-20 s cooldown between passes
constexpr size_t kMaxQueueBatch       = 24;

std::vector<CleanEntry> g_cleanQueue;
bool   g_cleanManual    = false;
bool   g_cleanRunning   = false;
int    g_cleanDelVehs   = 0;
int    g_cleanDelPeds   = 0;
double g_nextAutoClean  = 0.0;

bool isAmbientPopulation(const Entity& e) {
    // GTA VI 1.0.2.1 ePopulationType: 1..5 are ambient/parked/patrol/scenario/random;
    // 0 (unknown), 6 (permanent), 7 (story mission), 8+ are strictly untouched.
    const uint32_t pop = ENTITY::GET_ENTITY_POPULATION_TYPE(e);
    return pop >= 1 && pop <= 5;
}

bool isOnScreenOrInView(const Entity& e, const Vector3& pos) {
    if (ENTITY::IS_ENTITY_ON_SCREEN(e) != FALSE) return true;
    float sx = 0.f, sy = 0.f;
    if (game::worldToScreen(pos, &sx, &sy)) {
        if (sx >= -0.05f && sx <= 1.05f && sy >= -0.05f && sy <= 1.05f) return true;
    }
    return false;
}

bool isVehicleOccupied(const Vehicle& v) {
    if (VEHICLE::GET_VEHICLE_NUMBER_OF_PASSENGERS(v) > 0) return true;
    if (VEHICLE::IS_VEHICLE_SEAT_FREE(v, -1) == FALSE) return true;
    for (int seat = -1; seat <= 6; ++seat) {
        const Ped occ = VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, seat);
        if (occ.valid() && game::exists(occ)) return true;
    }
    return false;
}

bool isSafeDistantVehicle(const Vehicle& v, const Vector3& mePos,
                          const Vehicle& myVeh, const Vehicle& myVehGame,
                          const Vehicle& lastA, const Vehicle& lastB,
                          float* outDist = nullptr) {
    if (!v.valid() || !game::exists(v)) return false;
    if (v == myVeh || v == myVehGame || v == lastA || v == lastB) return false;
    if (game::spawnedByKastCity(v)) return false;
    if (!isAmbientPopulation(v)) return false;
    const Vector3 pos = game::coords(v);
    const float d = game::dist(pos, mePos);
    if (d < kMinCleanDistM || d > kMaxCleanDistM) return false;
    if (isVehicleOccupied(v)) return false;
    if (isOnScreenOrInView(v, pos)) return false;
    if (outDist) *outDist = d;
    return true;
}

bool isSafeDistantPed(const Ped& p, const Ped& me, const Ped& base,
                      const Vector3& mePos, float* outDist = nullptr) {
    if (!p.valid() || !game::exists(p)) return false;
    if (p == me || p == base) return false;
    if (PED::IS_PED_A_PLAYER(p) != FALSE) return false;
    if (bodyguards::isBodyguard(p)) return false;
    if (game::spawnedByKastCity(p)) return false;
    if (PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE) != FALSE) return false;
    if (!isAmbientPopulation(p)) return false;
    const Vector3 pos = game::coords(p);
    const float d = game::dist(pos, mePos);
    if (d < kMinCleanDistM || d > kMaxCleanDistM) return false;
    if (isOnScreenOrInView(p, pos)) return false;
    if (outDist) *outDist = d;
    return true;
}

template <typename T>
void addUniqueCap(std::vector<T>& vec, const T& e, size_t cap) {
    if (!e.valid() || vec.size() >= cap) return;
    for (const T& x : vec) if (x == e) return;
    vec.push_back(e);
}

void startCleanupBatch(bool manual, double now) {
    if (g_cleanRunning) {
        if (manual) util::notify("Temizlik zaten sürüyor...");
        return;
    }
    const Ped me = game::me();
    if (!game::exists(me)) return;

    const Ped base         = game::basePed();
    const Vector3 mePos    = game::coords(me);
    const Vehicle myVeh    = kc::vehicle::current();
    const Vehicle myVehG   = game::vehicle();
    const Vehicle lastA    = PLAYER::GET_PLAYERS_LAST_VEHICLE();
    const Vehicle lastB    = PLAYER::VI_GET_PLAYERS_LAST_VEHICLE_B();

    // Bounded multi-hop discovery to reach >= 100 m entities without frame hitches
    std::vector<Ped>     seenPeds;
    std::vector<Vehicle> seenVehs;
    seenPeds.reserve(128);
    seenVehs.reserve(96);

    for (const Ped& p : game::nearbyPeds(kMaxCleanDistM, 64)) addUniqueCap(seenPeds, p, 128);
    for (const Vehicle& v : game::nearbyVehicles(kMaxCleanDistM, 64)) addUniqueCap(seenVehs, v, 96);

    int hops = 16;
    for (size_t i = 0; i < seenPeds.size() && hops > 0 && (seenPeds.size() < 128 || seenVehs.size() < 96); ++i, --hops) {
        const Ped src = seenPeds[i];
        if (!game::exists(src)) continue;
        for (const Ped& p : game::pedsNear(src, 24)) addUniqueCap(seenPeds, p, 128);
        for (const Vehicle& v : game::vehiclesNear(src, 24)) addUniqueCap(seenVehs, v, 96);
    }

    std::vector<CleanEntry> candidates;
    candidates.reserve(48);

    for (const Vehicle& v : seenVehs) {
        float d = 0.f;
        if (isSafeDistantVehicle(v, mePos, myVeh, myVehG, lastA, lastB, &d)) {
            candidates.push_back({v, true, d});
        }
    }
    for (const Ped& p : seenPeds) {
        float d = 0.f;
        if (isSafeDistantPed(p, me, base, mePos, &d)) {
            candidates.push_back({p, false, d});
        }
    }

    // Prioritize farthest entities first (vehicles and peds >= 100 m away)
    std::sort(candidates.begin(), candidates.end(), [](const CleanEntry& a, const CleanEntry& b) {
        if (a.isVehicle != b.isVehicle) return a.isVehicle;  // free VRAM-heavy empty vehicles first
        return a.distM > b.distM;
    });
    if (candidates.size() > kMaxQueueBatch) candidates.resize(kMaxQueueBatch);
    std::reverse(candidates.begin(), candidates.end());  // pop_back() removes farthest vehicles first

    g_nextAutoClean = now + kAutoCleanCooldown;

    if (candidates.empty()) {
        if (manual) util::notify("100m+ uzaklıkta temizlenecek sahipsiz araç/yaya bulunamadı");
        return;
    }

    g_cleanQueue   = std::move(candidates);
    g_cleanManual  = manual;
    g_cleanRunning = true;
    g_cleanDelVehs = 0;
    g_cleanDelPeds = 0;
}

void drainCleanupQueue() {
    if (!g_cleanRunning) return;
    const Ped me = game::me();
    if (!game::exists(me)) {
        g_cleanQueue.clear();
        g_cleanRunning = false;
        return;
    }

    const Ped base         = game::basePed();
    const Vector3 mePos    = game::coords(me);
    const Vehicle myVeh    = kc::vehicle::current();
    const Vehicle myVehG   = game::vehicle();
    const Vehicle lastA    = PLAYER::GET_PLAYERS_LAST_VEHICLE();
    const Vehicle lastB    = PLAYER::VI_GET_PLAYERS_LAST_VEHICLE_B();

    int deletedThisFrame = 0;
    while (!g_cleanQueue.empty() && deletedThisFrame < kMaxDeletesPerFrame) {
        CleanEntry entry = g_cleanQueue.back();
        g_cleanQueue.pop_back();

        if (entry.isVehicle) {
            if (isSafeDistantVehicle(entry.entity, mePos, myVeh, myVehG, lastA, lastB)) {
                if (game::deleteEntity(entry.entity)) {
                    ++g_cleanDelVehs;
                    ++deletedThisFrame;
                }
            }
        } else {
            if (isSafeDistantPed(entry.entity, me, base, mePos)) {
                if (game::deleteEntity(entry.entity)) {
                    ++g_cleanDelPeds;
                    ++deletedThisFrame;
                }
            }
        }
    }

    if (g_cleanQueue.empty()) {
        g_cleanRunning = false;
        const int total = g_cleanDelVehs + g_cleanDelPeds;
        if (g_cleanManual) {
            if (total > 0) {
                util::notify("Uzak temizlik tamamlandı: %d araç, %d yaya temizlendi", g_cleanDelVehs, g_cleanDelPeds);
            } else {
                util::notify("100m+ uzaklıkta temizlenecek sahipsiz araç/yaya bulunamadı");
            }
        } else if (total > 0) {
            util::log("perf: auto distant cleanup removed %d vehicles, %d peds", g_cleanDelVehs, g_cleanDelPeds);
            if (ui::settings.perfNotify) {
                util::toast("VRAM Koruma: %d uzak araç, %d yaya temizlendi", g_cleanDelVehs, g_cleanDelPeds);
            }
        }
    }
}

const char* profileName(int p) {
    switch (p) {
    case 1: return "Akıllı (Otomatik)";
    case 2: return "Düşük VRAM (6 GB)";
    default: return "Kapalı";
    }
}

}  // namespace

void syncSystemSettings() {
    std::lock_guard<std::mutex> lock(g_sysMtx);
    applyEcoQosIoLocked(ui::settings.perfEcoQosIo);
}

VramSnapshot snapshot(bool forceSample) {
    std::lock_guard<std::mutex> lock(g_dxgiMtx);
    const int prof = std::clamp(ui::settings.perfVramProfile, 0, 2);
    if (!forceSample && prof == 0 && !ui::settings.perfOverlay) {
        VramSnapshot empty{};
        empty.profile      = 0;
        empty.guardActive  = false;
        empty.ecoQosActive = g_ecoApplied;
        return empty;
    }
    return sampleVramLocked(util::now(), forceSample);
}

void triggerManualCleanup() {
    startCleanupBatch(true, util::now());
}

void showSystemStatus() {
    const VramSnapshot s = snapshot(true);
    const char* ecoTxt = ui::settings.perfEcoQosIo ? "AÇIK" : "KAPALI";
    const char* profTxt = profileName(s.profile);
    if (s.valid) {
        util::notify("VRAM: %.2f/%.2f GB (%%%.0f) | Paylaşımlı: %.2f GB | Profil: %s%s | EcoQoS/I/O: %s",
                     s.usedMb / 1024.0, s.budgetMb / 1024.0, s.usagePct,
                     s.sharedMb / 1024.0, profTxt,
                     s.guardActive ? " [KORUMA AKTİF]" : "", ecoTxt);
    } else {
        util::notify("VRAM okunamadı (DXGI) | Profil: %s | EcoQoS/I/O: %s", profTxt, ecoTxt);
    }
}

void applyLowSpecPreset() {
    ui::Settings& s = ui::settings;
    s.perfEcoQosIo       = true;
    s.perfVramProfile    = 2;  // Düşük VRAM (6 GB)
    s.perfTrafficDensity = 2;  // %60
    s.perfPedDensity     = 2;  // %60
    syncSystemSettings();
    settingsm::save();
    ui::refresh();
    util::notify("Hafif Mod uygulandı: EcoQoS/I/O AÇIK, Düşük VRAM (6 GB), Trafik/Yaya %%60");
}

void resetAllSettings() {
    ui::Settings& s = ui::settings;
    s.perfEcoQosIo       = false;
    s.perfVramProfile    = 0;  // Kapalı
    s.perfTrafficDensity = 4;  // %100 (Oyun Varsayılanı)
    s.perfPedDensity     = 4;  // %100 (Oyun Varsayılanı)
    s.perfOverlay        = false;
    s.perfNotify         = false;
    g_guardActive        = false;
    g_cleanQueue.clear();
    g_cleanRunning       = false;
    syncSystemSettings();
    settingsm::save();
    ui::refresh();
    util::notify("Tüm Performans ayarları güvenli varsayılana (KAPALI / %%100) sıfırlandı");
}

void tick(double now, float /*dt*/) {
    const ui::Settings& s = ui::settings;
    const int profile = std::clamp(s.perfVramProfile, 0, 2);
    const int trafIdx = std::clamp(s.perfTrafficDensity, 0, 4);
    const int pedIdx  = std::clamp(s.perfPedDensity, 0, 4);

    // 100% opt-in fast path: if everything is OFF/default and no manual cleanup is running, do ZERO work.
    if (profile == 0 && trafIdx == 4 && pedIdx == 4 && !s.perfOverlay && !g_cleanRunning) {
        g_guardActive = false;
        return;
    }

    // 1. Traffic & Ped Density multipliers (ZERO native calls when at %100 / index 4)
    static constexpr float kPerfDensity[5] = {0.25f, 0.40f, 0.60f, 0.80f, 1.0f};
    if (trafIdx < 4) {
        const float mult = kPerfDensity[trafIdx];
        VEHICLE::SET_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(mult);
        VEHICLE::SET_RANDOM_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(mult);
        VEHICLE::SET_PARKED_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(mult);
    }
    if (pedIdx < 4) {
        const float mult = kPerfDensity[pedIdx];
        PED::SET_PED_DENSITY_MULTIPLIER_THIS_FRAME(mult);
        PED::SET_SCENARIO_PED_DENSITY_MULTIPLIER_THIS_FRAME(mult);
        PED::_SET_AMBIENT_PED_DENSITY_MULTIPLIER_THIS_FRAME(mult);
    }

    // 2. Drain any active throttled cleanup batch (max 2 entities/frame)
    if (g_cleanRunning) {
        drainCleanupQueue();
    }

    // 3. DXGI VRAM Budget Guard (1.5 s sample cadence, with hysteresis)
    if (profile == 0) {
        g_guardActive = false;
        if (s.perfOverlay) {
            std::lock_guard<std::mutex> lock(g_dxgiMtx);
            if (now >= g_nextVramAt) sampleVramLocked(now, false);
        }
        return;
    }

    VramSnapshot snap{};
    bool sampled = false;
    {
        std::lock_guard<std::mutex> lock(g_dxgiMtx);
        if (now >= g_nextVramAt || !g_lastSnap.valid) {
            snap = sampleVramLocked(now, false);
            sampled = true;
        } else {
            snap = g_lastSnap;
        }
    }

    if (sampled && snap.valid) {
        const float highPct      = (profile == 2) ? 74.0f : 84.0f;
        const float lowPct       = (profile == 2) ? 68.0f : 78.0f;
        const double highShareMb = (profile == 2) ? 768.0 : 1024.0;
        const float highSharePct = (profile == 2) ? 28.0f : 35.0f;
        const double lowShareMb  = (profile == 2) ? 512.0 : 768.0;
        const float lowSharePct  = (profile == 2) ? 20.0f : 25.0f;

        const bool overThreshold = (snap.usagePct >= highPct) ||
                                   (snap.sharedMb >= highShareMb && snap.sharedPct >= highSharePct);
        const bool safeBelow     = (snap.usagePct < lowPct) &&
                                   (snap.sharedMb < lowShareMb || snap.sharedPct < lowSharePct);

        if (!g_guardActive && overThreshold) {
            g_guardActive = true;
            util::log("perf: VRAM guard engaged (%s) local=%.0f%% (%.0f/%.0f MB) shared=%.0f MB",
                      profileName(profile), snap.usagePct, snap.usedMb, snap.budgetMb, snap.sharedMb);
            if (s.perfNotify) {
                util::toast("VRAM Koruma devreye girdi (%s — %%%.0f)", profileName(profile), snap.usagePct);
            }
        } else if (g_guardActive && safeBelow) {
            g_guardActive = false;
            util::log("perf: VRAM guard disengaged (%s) local=%.0f%%", profileName(profile), snap.usagePct);
            if (s.perfNotify) {
                util::toast("VRAM Koruma bekleme moduna döndü (%%%.0f)", snap.usagePct);
            }
        }
    }

    // Only run distant cleanup when guard is actively engaged & cooldown has elapsed
    if (g_guardActive && !g_cleanRunning && now >= g_nextAutoClean) {
        startCleanupBatch(false, now);
    }
}

void shutdown(bool processTerminating) {
    g_cleanQueue.clear();
    g_cleanRunning = false;
    g_guardActive  = false;
    if (processTerminating) {
        // Never touch COM Release or loader-sensitive Win32 APIs during process termination
        return;
    }
    {
        std::lock_guard<std::mutex> lock(g_sysMtx);
        applyEcoQosIoLocked(false);
    }
    {
        std::lock_guard<std::mutex> lock(g_dxgiMtx);
        if (g_dxgiAdapter3) { g_dxgiAdapter3->Release(); g_dxgiAdapter3 = nullptr; }
        if (g_dxgiFactory)  { g_dxgiFactory->Release();  g_dxgiFactory  = nullptr; }
        g_dxgiTried = false;
        g_lastSnap  = VramSnapshot{};
    }
}

}  // namespace perf

}  // namespace kc
