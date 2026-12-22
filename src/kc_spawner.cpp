// KastCity Module: kc_spawner.cpp
#include "kastcity.h"
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <map>
#include <algorithm>
#include "core.h"
#include "engine.h"
#include <cstring>

// === KastCity Unit: spawn ===
#ifdef _WIN32
#include <intrin.h>
#endif

namespace vspawn {
namespace {
constexpr uint32_t kBuild = 1794606036u;
constexpr uint64_t kPinRva = 0x381A110, kUnpinRva = 0x205D410;
constexpr uint64_t kVehicleTask = 0xB160382E3F59FF92ull, kPedTask = 0x50C400F33D4A0D55ull, kObjectTask = 0x5A67CA801EB43EC7ull, kCreateObject = 0xB5D931480F975EE7ull;
constexpr uint64_t kCreateVehicle = 0xE964952958DEF7B3ull, kCreatePed = 0x84FAC91ED5FE7B56ull;
constexpr int kMaxFrames = 300;
// game was still busy with (streaming, or no room for one more ped with ~120 spawned) was given up on while it kept
// running, then asked for again (ViceHook's spawn*, then the caller's retry), and when room came back every one of
// them landed: animals and people nobody asked for (a report: three Florida Bobcats after Delete All).
constexpr double kMaxWaitS = 12.0;
constexpr double kLateWatchS = 600.0;  // a create given up on is watched this long for what it makes
constexpr int kGiveFrames = 90;  // an item give reports back within a few frames

uint64_t g_imgLo = 0, g_imgHi = 0;
int g_slot = -1;

bool readable(uint64_t p, size_t n) {
    if (p < 0x10000 || p + n < p) return false;
    MEMORY_BASIC_INFORMATION mi;
    for (uint64_t q = p & ~0xFFFull; q < p + n; q += 0x1000) {
        if (!VirtualQuery(reinterpret_cast<void*>(q), &mi, sizeof(mi)) || mi.State != MEM_COMMIT ||
            (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(mi.Protect & 0xEE))
            return false;
    }
    return true;
}
uint64_t rd64(uint64_t p) { return readable(p, 8) ? *reinterpret_cast<uint64_t*>(p) : 0; }
uint32_t rd32(uint64_t p) { return readable(p, 4) ? *reinterpret_cast<uint32_t*>(p) : 0; }

bool imageRange() {
    if (g_imgHi) return true;
    uint64_t base = reinterpret_cast<uint64_t>(getGameBase());
    if (!readable(base, 0x400)) return false;
    uint32_t pe = rd32(base + 0x3C);
    uint32_t size = rd32(base + pe + 0x18 + 0x38);  // OptionalHeader.SizeOfImage
    if (!size) return false;
    g_imgLo = base;
    g_imgHi = base + size;
    return true;
}
bool inImage(uint64_t p) { return p >= g_imgLo && p < g_imgHi; }

// The game's TLS block for this OS thread (fibers can move between OS threads at WAIT: call each time).
#ifdef _WIN32
uint64_t blockAt(int slot) { return rd64(__readgsqword(0x58) + uint64_t(slot) * 8); }
#else
uint64_t blockAt(int) { return 0; }  // simulator: no game TLS, so creation falls back to ViceHook's calls
#endif

// The script program the task builder would use, through slot `slot`; 0 if that slot isn't the game's.
uint64_t programVia(int slot) {
    uint64_t blk = blockAt(slot);
    uint64_t ctx = blk ? rd64(blk + 0x1478) : 0;
    uint64_t vt = ctx && readable(ctx, 8) ? rd64(ctx) : 0;
    uint64_t f4 = vt && inImage(vt) ? rd64(vt + 0x20) : 0;
    if (!f4 || !inImage(f4)) return 0;
    uint64_t prog = reinterpret_cast<uint64_t (*)(uint64_t)>(f4)(ctx);
    uint32_t count = prog ? rd32(prog + 0x144) : 0;
    return (count > 0 && count <= 64 && readable(rd64(prog + 0x148), 24)) ? prog : 0;
}

uint64_t currentProgram() {
    if (!imageRange()) return 0;
    if (g_slot >= 0) {
        if (uint64_t p = programVia(g_slot)) return p;
    }
    for (int k = 0; k < 128; ++k) {
        if (uint64_t p = programVia(k)) {
            if (k != g_slot) util::log("spawn: the game's TLS slot is %d (ViceHook assumes 16)", k);
            g_slot = k;
            return p;
        }
    }
    return 0;
}

uint32_t tokenScan(uint64_t prog, uint64_t typeHash);
// spawn, a page check per 4 KiB of ~6 MB of type records, slow under Wine.
uint32_t tokenFor(uint64_t prog, uint64_t typeHash) {
    struct K { uint64_t prog, hash; uint32_t tok; };
    static std::vector<K> known;
    for (const K& k : known)
        if (k.prog == prog && k.hash == typeHash) return k.tok;
    const uint32_t t = tokenScan(prog, typeHash);
    if (known.size() > 256) known.clear();
    known.push_back({prog, typeHash, t});
    return t;
}
uint32_t tokenScan(uint64_t prog, uint64_t typeHash) {
    static uint64_t cProg = 0, cHash = 0;
    static uint32_t cTok = 0;
    if (prog == cProg && typeHash == cHash) return cTok;
    uint64_t tab = rd64(prog + 0x148);
    uint32_t count = rd32(prog + 0x144);
    for (uint32_t i = 0; i < count && i < 64; ++i) {
        uint64_t e = tab + i * 24ull;
        if (!readable(e, 24)) break;
        uint64_t recs = rd64(rd64(e) + 0x30);
        uint32_t base = rd32(e + 0x10), end = rd32(e + 0x14);
        if (!recs || end <= base || end - base > 200000) continue;
        for (uint32_t first = base; first < end; first += 1024) {
            uint32_t n = std::min<uint32_t>(1024, end - first);
            uint64_t blk = recs + uint64_t(first - base) * 136;
            if (!readable(blk, size_t(n) * 136)) break;
            for (uint32_t t = 0; t < n; ++t)
                if (*reinterpret_cast<uint64_t*>(blk + uint64_t(t) * 136 + 0x10) == typeHash) {
                    cProg = prog, cHash = typeHash, cTok = first + t;
                    return cTok;
                }
        }
    }
    return 0;
}

// The create natives take a task type token of the *calling* script program: the game asks the current script thread
// (TLS block + 0x1478) for its program (its vtable's fn[4]) and looks the token up there. ViceHook runs plugins in the
// script thread that calls PLAYER_PED_ID on most frames. In a report from chapter 3 that was the only thread calling it,
// and its program imports no module that has the vehicle, ped or item create types: every vehicle and model change
// failed ("this script program has no vehicle task type"), ViceHook's own spawnVehicle the same.
// So, when the program has no token for a type, a program it imports (or the shared runtime program, which nearly every
// program imports) that has one is lent for the call: the thread's field fn[4] answers from is set to it, fn[4] is asked
// again to make sure it now answers with the lender, the create native is called, and the field is set back at once.
// All of it on this thread, inside the script's own native call: nothing else runs that script meanwhile. The thread
// (who owns what's made) stays the same. settings.ini spawn_borrow=1 lends for every create (to try it on any save).
constexpr uint32_t kLibName = 0x08D17348u;  // the shared runtime program (ViceHook's flow.cpp)
constexpr uint64_t kLibBases[] = {0x550000000ull, 0x548000000ull};  // where it and the type module have been seen

bool looksLikeProgram(uint64_t p) {
    if (!readable(p, 0x150)) return false;
    const uint32_t n = rd32(p + 0x144);
    return n > 0 && n <= 512 && readable(rd64(p + 0x148), 24);
}
// A program that has a token for `hash`: one `prog` imports (and the ones those import), then the shared runtime.
uint64_t lenderFor(uint64_t prog, uint64_t hash) {
    struct K { uint64_t prog, hash, lender; };
    static std::vector<K> known;
    for (const K& k : known)
        if (k.prog == prog && k.hash == hash) return k.lender;
    uint64_t found = 0;
    std::vector<uint64_t> seen{prog}, queue{prog};
    for (size_t qi = 0; qi < queue.size() && qi < 64 && !found; ++qi) {
        const uint64_t at = queue[qi];
        const uint64_t tab = rd64(at + 0x148);
        const uint32_t n = std::min<uint32_t>(rd32(at + 0x144), 512);
        for (uint32_t i = 0; i < n && !found; ++i) {
            const uint64_t e = tab + i * 24ull;
            if (!readable(e, 24)) break;
            const uint64_t imp = rd64(e);
            if (!imp || std::find(seen.begin(), seen.end(), imp) != seen.end() || !looksLikeProgram(imp)) continue;
            seen.push_back(imp);
            if (tokenFor(imp, hash)) found = imp;
            else queue.push_back(imp);
        }
    }
    for (uint64_t b : kLibBases)
        if (!found && b != prog && looksLikeProgram(b) && tokenFor(b, hash)) found = b;
    if (known.size() > 64) known.clear();
    known.push_back({prog, hash, found});
    return found;
}
// Where fn[4] reads the program from, once found: a field of the script thread (`second` < 0) or, one level down, of
// the block a thread field points at (in game it isn't the thread itself: the program changes with the function the
// script is running, so it's the VM's current frame, thread +0x48, which holds {function, program}).
struct LendPath { int first = -1, second = -1; };
LendPath g_lendPath;
bool g_borrowAlways = false, g_borrowRead = false;
// The program lent while it lives; set back when it goes (one create call).
struct Lend {
    uint64_t at = 0, was = 0;
    bool begin(uint64_t lender, std::string* why) {
        const uint64_t ctx = blockAt(g_slot) ? rd64(blockAt(g_slot) + 0x1478) : 0;
        const uint64_t vt = ctx && readable(ctx, 8) ? rd64(ctx) : 0;
        const uint64_t f4 = vt && inImage(vt) ? rd64(vt + 0x20) : 0;
        if (!f4 || !inImage(f4)) { *why = "the script thread can't be read"; return false; }
        auto ask = [&] { return reinterpret_cast<uint64_t (*)(uint64_t)>(f4)(ctx); };
        const uint64_t own = ask();
        if (!own) { *why = "the script thread has no program now"; return false; }
        // Only a field holding the program now is tried, and set back unless the game then answers with the lender.
        auto tryAt = [&](uint64_t a) {
            if (!readable(a, 8) || rd64(a) != own) return false;
            *reinterpret_cast<uint64_t*>(a) = lender;
            if (ask() == lender) {
                at = a;
                was = own;
                return true;
            }
            *reinterpret_cast<uint64_t*>(a) = own;
            return false;
        };
        // The block a thread field points at, if it may hold the frame: readable, not the game image, not a program
        // (a program is shared by every script running it: never written), not the thread itself.
        auto block = [&](int off) -> uint64_t {
            const uint64_t p = rd64(ctx + uint64_t(off));
            if (!p || p == ctx || p == own || inImage(p) || !readable(p, 0x100) || looksLikeProgram(p)) return 0;
            return p;
        };
        auto via = [&](const LendPath& lp) {
            if (lp.first < 0) return false;
            if (lp.second < 0) return tryAt(ctx + uint64_t(lp.first));
            const uint64_t p = block(lp.first);
            return p && tryAt(p + uint64_t(lp.second));
        };
        if (via(g_lendPath)) return true;
        auto found = [&](int f, int s2) {
            if (g_lendPath.first != f || g_lendPath.second != s2) {
                if (s2 < 0) util::log("spawn: the script thread keeps its program at +0x%X", f);
                else util::log("spawn: the script thread's program is at [thread +0x%X] +0x%X", f, s2);
            }
            g_lendPath = {f, s2};
            return true;
        };
        // The frame first (thread +0x48, ViceHook's flow.cpp), then the other thread fields, then the thread itself.
        std::vector<int> firsts{0x48};
        for (int off = 8; off < 0x100; off += 8)
            if (off != 0x48) firsts.push_back(off);
        for (int f : firsts) {
            const uint64_t p = block(f);
            if (!p) continue;
            for (int s2 = 0; s2 < 0x100; s2 += 8)
                if (tryAt(p + uint64_t(s2))) return found(f, s2);
        }
        for (int off = 8; off < 0x400; off += 8)
            if (tryAt(ctx + uint64_t(off))) return found(off, -1);
        // Not found: what's needed to find it is logged once (the routine's first bytes and the thread's fields).
        static bool dumped = false;
        if (!dumped) {
            dumped = true;
            std::string code, fields;
            for (int i = 0; i < 48; ++i) code += util::fmt("%02X", readable(f4 + uint64_t(i), 1) ? *reinterpret_cast<const uint8_t*>(f4 + uint64_t(i)) : 0);
            for (int off = 0x08; off < 0xA0; off += 8) fields += util::fmt(" +%02X=%llX", off, (unsigned long long)rd64(ctx + uint64_t(off)));
            util::log("spawn: lending: fn[4] at game+0x%llX (%s), program %llX, thread%s", (unsigned long long)(f4 - g_imgLo), code.c_str(),
                      (unsigned long long)own, fields.c_str());
        }
        *why = "the script thread's program couldn't be lent";
        return false;
    }
    ~Lend() {
        if (at) *reinterpret_cast<uint64_t*>(at) = was;
    }
};
// The token for `hash`, and the program to lend for the call (0: the program's own).
bool tokenOrLender(uint64_t& prog, uint64_t hash, const char* what, uint32_t* token, uint64_t* lender, std::string* why) {
    if (!g_borrowRead) {
        g_borrowRead = true;
        util::Ini ini;
        ini.load(util::dataDir() + L"settings.ini");
        g_borrowAlways = ini.geti("spawn_borrow", 0) != 0;
        if (g_borrowAlways) util::log("spawn: spawn_borrow=1: every create lends another program (a test)");
    }
    *lender = 0;
    *token = g_borrowAlways ? 0 : tokenFor(prog, hash);
    // The program is the one of the function the script is running when it calls PLAYER_PED_ID: a few frames on, it
    // may be in another that has the type (nothing changed for anyone whose program has it).
    for (int f = 0; f < 5 && !*token && !g_borrowAlways; ++f) {
        WAIT(0);
        if (const uint64_t p = currentProgram()) {
            prog = p;
            *token = tokenFor(prog, hash);
        }
    }
    if (*token) return true;
    const uint64_t l = lenderFor(prog, hash);
    *token = l ? tokenFor(l, hash) : 0;
    static std::vector<std::pair<uint64_t, uint64_t>> said;
    if (std::find(said.begin(), said.end(), std::make_pair(prog, hash)) == said.end()) {
        said.emplace_back(prog, hash);
        util::log("spawn: this script program (%08X) has no %s task type%s; %s", rd32(prog + 0x10), what, g_borrowAlways ? " asked for (spawn_borrow)" : "",
                  *token ? util::fmt("program %08X lends its (token %u) for the create", rd32(l + 0x10), *token).c_str()
                         : "no program it imports has one either");
    }
    if (!*token) {
        *why = util::fmt("this script program has no %s task type, and none it imports has", what);
        return false;
    }
    *lender = l;
    return true;
}

bool g_timedOut = false;  // the last create was given up on while the game still had it

// every frame (tickLate) and, once the game finishes one, what it made is deleted: KastCity said it couldn't spawn it,
// and nothing else knows of it.
struct Late {
    uint64_t holder[4] = {};
    double since = 0;
    std::string what;
};
std::vector<Late> g_late;

// Where a strong handle's object is now (the GC moves objects): heap context [block + 0x1470],
// slots at +0x1610, stride at +0x161C, each slot `object | 1 << 56`.
uint64_t resolveStrong(uint32_t handle) {
    uint64_t blk = blockAt(g_slot);
    uint64_t heap = blk ? rd64(blk + 0x1470) : 0;
    if (!heap) return 0;
    uint64_t slots = rd64(heap + 0x1610);
    uint32_t stride = rd32(heap + 0x161C);
    if (!slots || !stride) return 0;
    return rd64(slots + uint64_t((handle >> 4) & 0xFFFFFF) * stride) & 0x00FFFFFFFFFFFFFFull;
}

bool finish(uint64_t task, Entity* out, const char* what, std::string* why) {
    *out = Entity{};
    if (!readable(task, 0x40)) { *why = "the create native returned no task"; return false; }
    uint64_t holder[4] = {};
    reinterpret_cast<void (*)(void*, void*)>(g_imgLo + kPinRva)(holder, reinterpret_cast<void*>(task));
    uint32_t handle = uint32_t(holder[0]);
    if (!handle) { *why = "couldn't hold the task (pin gave no handle)"; return false; }
    const double deadline = util::now() + kMaxWaitS;
    for (int frame = 0; frame < kMaxFrames || util::now() < deadline; ++frame) {
        uint64_t at = resolveStrong(handle);
        if (at && readable(at, 0x40)) {
            const uint64_t* q = reinterpret_cast<const uint64_t*>(at);
            if (((q[2] >> 16) & 0xFF) == 5) {
                uint64_t err = q[4], a = q[5], b = q[6];
                reinterpret_cast<void (*)(void*, void*)>(g_imgLo + kUnpinRva)(holder, nullptr);  // only once done
                if (err) { *why = "the game refused it"; return false; }
                out->a = a;
                out->b = b;
                if (!out->valid()) { *why = "the task finished with no entity"; return false; }
                return true;
            }
        }
        WAIT(0);
    }
    // A running task must not be released (that corrupted the heap in ViceHook's tests): leave it pinned, and watch it
    // so what it makes when it finishes is taken away again (tickLate).
    *why = util::fmt("the game hadn't made it after %.0f s", kMaxWaitS);
    g_timedOut = true;
    Late l;
    memcpy(l.holder, holder, sizeof(holder));
    l.since = util::now();
    l.what = what;
    g_late.push_back(l);
    util::log("spawn: %s still being made by the game after %.0f s: not asked for again, and what it makes is removed "
              "when it lands (%zu waiting)", what, kMaxWaitS, g_late.size());
    return false;
}

bool ready(std::string* why) {
    if (getGameVersion() != kBuild) { *why = "only build 1.0.2.1 is known"; return false; }
    if (!imageRange()) { *why = "game image not found"; return false; }
    return true;
}
}  // namespace

bool vehicle(uint64_t key, Vector3 pos, float heading, Vehicle* out, std::string* why) {
    std::string w;
    g_timedOut = false;
    if (!why) why = &w;
    if (!ready(why)) return false;
    uint64_t prog = currentProgram();
    if (!prog) { *why = "no script program found on any TLS slot"; return false; }
    uint32_t token = 0;
    uint64_t lender = 0;
    if (!tokenOrLender(prog, kVehicleTask, "vehicle", &token, &lender, why)) return false;
    // ViceHook's block (spawn.cpp): model +0x00, -1 at +0x1C, position +0x20, heading +0x30, flags 0x10100 +0x38,
    // -1.0f at +0x54, then the cancel token (0) and the type token.
    // (+0x08 is the game's per-model field: 0 works; a mod kit hash there never finishes, tested 2026-12-06. +0x1C
    // doesn't pick a version either: versions are presets, applied after creation, vehpresets.cpp.)
    uint64_t cells[14] = {key, 0, 0, 0xFFFFFFFF00000000ull};
    memcpy(&cells[4], &pos, 12);
    memcpy(&cells[6], &heading, 4);
    cells[7] = 0x10100;
    cells[10] = 0xBF80000000000000ull;
    cells[13] = token;
    uint64_t task = 0;
    {
        Lend lend;
        if (lender && !lend.begin(lender, why)) return false;
        nativeInit(kCreateVehicle);
        for (uint64_t c : cells) nativePush64(c);
        task = nativeCall()[0];
    }  // the program set back
    return finish(task, out, "vehicle", why);
}

bool ped(uint64_t key, Vector3 pos, float heading, Ped* out, std::string* why) {
    std::string w;
    g_timedOut = false;
    if (!why) why = &w;
    if (!ready(why)) return false;
    uint64_t prog = currentProgram();
    if (!prog) { *why = "no script program found on any TLS slot"; return false; }
    uint32_t token = 0;
    uint64_t lender = 0;
    if (!tokenOrLender(prog, kPedTask, "ped", &token, &lender, why)) return false;
    // The game's own calls: model, position, heading, true, false, true, (unread), per-call u64 (0 works),
    // -15793149, true, two cells {0, managed object} (0, 0 work), type token.
    uint64_t cells[14] = {key, 0, 0, 0, 1, 0, 1, 0, 0, static_cast<uint32_t>(-15793149), 1, 0, 0, token};
    memcpy(&cells[1], &pos, 16);
    memcpy(&cells[3], &heading, 4);
    uint64_t task = 0;
    {
        Lend lend;
        if (lender && !lend.begin(lender, why)) return false;
        nativeInit(kCreatePed);
        for (uint64_t c : cells) nativePush64(c);
        task = nativeCall()[0];
    }
    return finish(task, out, "ped", why);
}

// Give an inventory item (weapons are items for the story characters, whose inventory is persistent):
// VI_GIVE_ITEM_TO_PED_ASYNC (ped, 48-byte item block, cancel token, type token) -> task. The block is the one the
// scripts fill (ScriptHook VI's notes): +0x10 item hash, +0x18 count | -1 << 32, +0x24 reason "DEFAULT", +0x28 1.
bool object(uint64_t key, Vector3 pos, Object* out, std::string* why) {
    std::string w;
    g_timedOut = false;
    if (!why) why = &w;
    if (!ready(why)) return false;
    uint64_t prog = currentProgram();
    if (!prog) { *why = "no script program found on any TLS slot"; return false; }
    uint32_t token = 0;
    uint64_t lender = 0;
    if (!tokenOrLender(prog, kObjectTask, "object", &token, &lender, why)) return false;
    uint64_t cells[11] = {key, 0, 0, 0, 1, 0, 0, 0, 0, 0, token};
    memcpy(&cells[1], &pos, 16);
    uint64_t task = 0;
    {
        Lend lend;
        if (lender && !lend.begin(lender, why)) return false;
        nativeInit(kCreateObject);
        for (uint64_t c : cells) nativePush64(c);
        task = nativeCall()[0];
    }
    return finish(task, out, "object", why);
}

bool giveItemRaw(const Ped& p, uint32_t item, uint64_t c3, uint64_t c4, uint64_t c5, std::string* why);
bool giveItem(const Ped& p, uint32_t item, int count, std::string* why) {
    return giveItemRaw(p, item, uint64_t(uint32_t(count)) | (0xFFFFFFFFull << 32), 0xE4DF46D5ull << 32, 1, why);
}
bool giveItemRaw(const Ped& p, uint32_t item, uint64_t c3, uint64_t c4, uint64_t c5, std::string* why) {
    const uint64_t none[2] = {0, 0};
    return giveItemRawTo(p, none, item, c3, c4, c5, why);
}
// gun, research/weapons/CATALOG.md); zeros for the character, as every give before.
bool giveItemRawTo(const Ped& p, const uint64_t parent[2], uint32_t item, uint64_t c3, uint64_t c4, uint64_t c5, std::string* why) {
    std::string w;
    if (!why) why = &w;
    if (!ready(why)) return false;
    uint64_t prog = currentProgram();
    if (!prog) { *why = "no script program found on any TLS slot"; return false; }
    uint32_t token = 0;
    uint64_t lender = 0;
    if (!tokenOrLender(prog, kVehicleTask, "item (its report)", &token, &lender, why)) return false;
    uint64_t b[6] = {parent[0], parent[1], item, c3, c4, c5};
    nativeInit(0xF6B90B9A3B4F8493ull);
    nativePush64(p.a);
    nativePush64(p.b);
    for (uint64_t c : b) nativePush64(c);
    nativePush64(0);
    nativePush64(token);
    uint64_t task = 0;
    {
        Lend lend;
        if (lender && !lend.begin(lender, why)) return false;
        task = nativeCall()[0];
    }
    if (!readable(task, 0x40)) { *why = "no task came back"; return false; }
    uint64_t holder[4] = {};
    reinterpret_cast<void (*)(void*, void*)>(g_imgLo + kPinRva)(holder, reinterpret_cast<void*>(task));
    if (!uint32_t(holder[0])) return true;
    for (int frame = 0; frame < kGiveFrames; ++frame) {
        uint64_t at = resolveStrong(uint32_t(holder[0]));
        uint32_t st = at && readable(at, 0x40) ? uint32_t((reinterpret_cast<const uint64_t*>(at)[2] >> 16) & 0xFF) : 0;
        if (frame < 2) util::log("give item %08X: frame %d status %u", item, frame, st);
        if (st >= 5) {
            reinterpret_cast<void (*)(void*, void*)>(g_imgLo + kUnpinRva)(holder, nullptr);
            if (st != 5) *why = util::fmt("status %u", st);
            return st == 5;
        }
        WAIT(0);
    }
    *why = "still running";
    return true;
}

// game's request builder reads it (0x192DA80, read in game_scarlett_master.exe 1.0.2.1): +0x10 item, +0x14 a bundle id
// (0: none), +0x18 the quantity mode (0 the item's default quantity times +0x1C, 1 exactly +0x1C, 2 a fill, 3 and 4
// infinite ammo and clip: weapons), +0x1C the quantity, +0x24 the reason, +0x28 the landing (0 add, 1 swap, 2 store),
// +0x2C kept on the request. giveItem's "count | -1 << 32" is mode `count` with a quantity of -1: one-of-a-kind items
// (weapons, clothing) don't mind, but anything counted got -1 of itself, which adds nothing (status 5 all the same).
bool giveQuantity(const Ped& p, const uint64_t parent[2], uint32_t item, int quantity, uint64_t landing, std::string* why) {
    const uint64_t modeAndQuantity = 1ull | (uint64_t(uint32_t(std::max(1, quantity))) << 32);
    return giveItemRawTo(p, parent, item, modeAndQuantity, 0xE4DF46D5ull << 32, landing, why);
}

int slot() { return g_slot; }

bool lastTimedOut() { return g_timedOut; }
size_t pendingLate() { return g_late.size(); }

// made deleted; one still running after kLateWatchS stays pinned and is no longer watched.
void tickLate(double now) {
    if (g_late.empty() || !g_imgLo) return;
    for (size_t i = 0; i < g_late.size();) {
        Late& l = g_late[i];
        const uint64_t at = resolveStrong(uint32_t(l.holder[0]));
        bool drop = now - l.since > kLateWatchS;
        if (at && readable(at, 0x40)) {
            const uint64_t* q = reinterpret_cast<const uint64_t*>(at);
            if (((q[2] >> 16) & 0xFF) == 5) {
                const uint64_t err = q[4];
                Entity e;
                e.a = q[5];
                e.b = q[6];
                reinterpret_cast<void (*)(void*, void*)>(g_imgLo + kUnpinRva)(l.holder, nullptr);
                const bool made = !err && e.valid() && game::exists(e);
                const bool gone = made && game::deleteEntity(e);
                util::log("spawn: the %s given up on %.0f s ago was made after all: %s", l.what.c_str(), now - l.since,
                          !made ? "nothing to remove" : gone ? "removed" : "couldn't be removed");
                drop = true;
            }
        }
        if (drop) g_late.erase(g_late.begin() + long(i));
        else ++i;
    }
}

// types, by a program it imports (lent for the call), or not at all.
std::string status() {
    std::string why;
    if (!ready(&why)) return why;
    const uint64_t prog = currentProgram();
    if (!prog) return i18n::tr("ViceHook's own calls (no script program found)");
    std::string out;
    const std::pair<uint64_t, const char*> kinds[] = {{kVehicleTask, "vehicles"}, {kPedTask, "peds"}, {kObjectTask, "objects"}};
    for (const auto& k : kinds) {
        const char* how = tokenFor(prog, k.first) ? "yes" : lenderFor(prog, k.first) ? "lent" : "NO";
        out += util::fmt("%s%s %s", out.empty() ? "" : ", ", i18n::tr(k.second).c_str(), i18n::tr(how).c_str());
    }
    return out;
}

}  // namespace vspawn

// === KastCity Unit: hashspawn ===
namespace hashspawn {
namespace {
enum Kind { Auto = 0, Veh, PedK, Obj, Cloth, Part, Weap, Preset, ItemK, KindCount };  // appended only: Recent keeps the number
const char* const kKindNames[KindCount] = {"Auto", "Vehicle", "Ped / Character", "Object / Prop", "Clothing & Accessory",
                                           "Vehicle Part", "Weapon", "Vehicle Preset", "Inventory Item"};
const char* const kKindShort[KindCount] = {"", "Vehicle", "Ped", "Object", "Clothing", "Vehicle Part", "Weapon", "Vehicle Preset", "Item"};
bool modelKind(int k) { return k == Veh || k == PedK || k == Obj; }

constexpr uint64_t kGetModelDimensions = 0x2FAB58182347222Aull;
constexpr size_t kRecentMost = 20, kResultsPerList = 40;
constexpr double kObjectLoadMs = 6000;

// ---- what was typed ---------------------------------------------------------------------------------------------
struct Parsed {
    enum Form { Empty, Bad, Number, Name } form = Empty;
    uint64_t value = 0;
    bool wide = false;  // a 64-bit model key (9+ hex digits, or a decimal above 32 bits)
    std::string name;   // Name: as typed (trimmed)
};

bool isHex(char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; }
bool isDigit(char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; }

// 0x / 0X hex; plain hex with a letter a-f; digits: 8 or 16 of them are hex (the way hashes are printed), a minus sign or
// any other length is decimal; anything else is a name. Quotes, commas and spaces around it are dropped (a paste from a
// list or the log).
Parsed parse(std::string s) {
    Parsed p;
    s = util::trim(s);
    while (!s.empty() && (s.back() == ',' || s.back() == ';' || s.back() == '"' || s.back() == '\'')) s.pop_back();
    while (!s.empty() && (s.front() == '"' || s.front() == '\'' || s.front() == '#')) s.erase(s.begin());
    s = util::trim(s);
    if (s.empty()) return p;
    auto hexValue = [&p](const std::string& d) {
        if (d.empty() || d.size() > 16) { p.form = Parsed::Bad; return p; }
        for (char c : d) if (!isHex(c)) { p.form = Parsed::Bad; return p; }
        p.form = Parsed::Number;
        p.value = std::strtoull(d.c_str(), nullptr, 16);
        p.wide = d.size() > 8;
        return p;
    };
    if (s.size() > 1 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) return hexValue(s.substr(2));
    const bool neg = s[0] == '-';
    const std::string body = neg ? s.substr(1) : s;
    bool allHex = !body.empty(), allDigits = !body.empty();
    for (char c : body) {
        allHex = allHex && isHex(c);
        allDigits = allDigits && isDigit(c);
    }
    if (!neg && allHex && !allDigits) return hexValue(body);
    if (!neg && allDigits && (body.size() == 8 || body.size() == 16)) return hexValue(body);
    if (allDigits && body.size() <= 20) {
        errno = 0;
        if (neg) {
            const long long v = std::strtoll(s.c_str(), nullptr, 10);
            if (errno) { p.form = Parsed::Bad; return p; }
            p.form = Parsed::Number;
            p.wide = v < INT32_MIN;
            p.value = p.wide ? uint64_t(v) : uint64_t(uint32_t(int32_t(v)));  // a signed 32-bit hash, as GTA tools print
        } else {
            const unsigned long long v = std::strtoull(s.c_str(), nullptr, 10);
            if (errno) { p.form = Parsed::Bad; return p; }
            p.form = Parsed::Number;
            p.value = v;
            p.wide = v > 0xFFFFFFFFull;
        }
        return p;
    }
    p.form = Parsed::Name;
    p.name = s;
    return p;
}

std::string hexOf(uint64_t v, bool wide) {
    return wide ? util::fmt("0x%016llX", (unsigned long long)v) : util::fmt("0x%08X", uint32_t(v));
}

// ---- what it is ---------------------------------------------------------------------------------------------------
struct Found {
    int kind = Auto;       // Auto: nothing usable (why says why)
    uint64_t value = 0;    // the model key or the item hash
    std::string label;     // its name ("Banshee", "Aviators (Gold)"), or its hash
    std::string detail;    // what else is known ("Eyewear", "a_c_shark", "Spoilers")
    std::string why;       // when nothing was found, or a warning
    bool known = true;     // KastCity's lists name it (else the game says it exists, or it's tried anyway)
};
struct Result { int kind; uint64_t value; std::string label; };

std::string g_text;
int g_kind = Auto;
Found g_found;
std::vector<Result> g_results;  // a name that matched several things
std::vector<Result> g_recent;
bool g_recentLoaded = false;
int g_page = -1, g_resultsPage = -1, g_recentPage = -1;

// Objects spawned here (only these are deleted from here).
std::vector<Object> g_objects;
bool g_freeze = true;

std::wstring recentPath() { return util::dataDir() + L"spawn_by_hash.ini"; }
void loadRecent() {
    if (g_recentLoaded) return;
    g_recentLoaded = true;
    util::Ini ini;
    if (!ini.load(recentPath())) return;
    for (size_t i = 0; i < kRecentMost; ++i) {
        const std::vector<std::string> f = util::split(ini.get(util::fmt("recent.%zu", i)), '|');
        if (f.size() < 3) continue;
        const int kind = std::atoi(f[0].c_str());
        const Parsed p = parse(f[1]);
        if (kind <= Auto || kind >= KindCount || p.form != Parsed::Number) continue;
        std::string label = f[2];
        for (size_t j = 3; j < f.size(); ++j) label += "|" + f[j];  // a name with a bar in it
        g_recent.push_back({kind, p.value, label});
    }
}
void saveRecent() {
    util::Ini ini;
    for (size_t i = 0; i < g_recent.size(); ++i) {
        const Result& r = g_recent[i];
        ini.set(util::fmt("recent.%zu", i), util::fmt("%d|%s|%s", r.kind, hexOf(r.value, modelKind(r.kind)).c_str(), r.label.c_str()));
    }
    ini.saveSoon(recentPath(), "# KastCity: Spawner > Spawn by Hash, the last ones used (type|hash|name)\n");
}
void remember(const Found& f) {
    loadRecent();
    g_recent.erase(std::remove_if(g_recent.begin(), g_recent.end(),
                                  [&f](const Result& r) { return r.kind == f.kind && r.value == f.value; }),
                   g_recent.end());
    g_recent.insert(g_recent.begin(), {f.kind, f.value, f.label});
    if (g_recent.size() > kRecentMost) g_recent.resize(kRecentMost);
    saveRecent();
}

// A model's name and what else is known about it.
void nameModel(Found& f) {
    if (f.kind == Veh) {
        const std::string n = models::vehicleName(f.value);
        if (!n.empty()) { f.label = n; return; }
    }
    if (f.kind == PedK) {
        if (const models::Model* m = models::find(models::PEDS, f.value)) {
            f.label = peds::nameOf(f.value);  // the Ped Spawner's name for it
            f.detail = m->name + " (" + i18n::name("category", m->category, m->category) + ")";
            return;
        }
    }
    f.known = false;
    f.label = hexOf(f.value, true);
}

// Model kinds. The game answers for most keys without loading them (the lists are checked that way), but not for every
// model: one that isn't streamed in can answer "no model" until it's requested. So a key the quick check doesn't know is
// asked again with the model loaded, on the worker (the Ped Spawner's way: load, then ask), once a session; the answer
// is kept, and the page is rebuilt when it comes.
std::map<uint64_t, int> g_loadedKind;  // key -> what the game said with it loaded (Auto: nothing)
constexpr size_t kLoadedMost = 256;    // answers kept (a key asked again after that is loaded again)
uint64_t g_checking = 0;               // the key being loaded and asked now (0: none)
void resolve();
void checkLoaded(uint64_t key) {
    if (g_checking) return;  // one at a time; the page asks again when it's done
    g_checking = key;
    const bool posted = jobs::post("Checking a model", [key] {
        const bool loaded = game::loadModel(key, 3000);
        const bool veh = game::modelIsVehicle(key), ped = !veh && game::modelIsPed(key);
        const int is = veh ? Veh : ped ? PedK : game::modelValid(key) ? Obj : Auto;
        game::releaseModel(key);
        if (g_loadedKind.size() >= kLoadedMost) g_loadedKind.clear();  // keys typed in one session: kept bounded
        g_loadedKind[key] = is;
        util::log("spawn by hash: 0x%016llX loaded %d: %s", (unsigned long long)key, int(loaded), is == Auto ? "no model" : kKindShort[is]);
        g_checking = 0;
        resolve();  // whatever the box holds now (it may have changed while this ran)
        ui::refresh();
    });
    if (!posted) g_checking = 0;
}
bool resolveModel(uint64_t key, int want, Found& f, bool* exists = nullptr, bool* pending = nullptr, bool mayLoad = true) {
    const bool veh = game::modelIsVehicle(key), ped = !veh && game::modelIsPed(key);
    const bool valid = veh || ped || game::modelValid(key);
    int is = veh ? Veh : ped ? PedK : valid ? Obj : Auto;
    if (is == Auto) {
        const auto known = g_loadedKind.find(key);
        if (known != g_loadedKind.end()) is = known->second;
        else if (mayLoad) {
            checkLoaded(key);
            if (pending) *pending = true;
            f.value = key;
            f.why = "Asking the game (loading the model)...";
            return false;
        }
    }
    if (exists) *exists = is != Auto;
    f.value = key;
    if (is == Auto) {
        f.why = "The game has no model with this key.";
        return false;
    }
    if (want != Auto && want != is) {
        f.why = util::fmt(i18n::tr("That's a %s, not a %s: Type Auto takes it as what it is.").c_str(),
                          util::lower(i18n::tr(kKindShort[is])).c_str(), util::lower(i18n::tr(kKindShort[want])).c_str());
        return false;
    }
    f.kind = is;
    nameModel(f);
    return true;
}

// Item kinds. Clothing KastCity doesn't list can still go on (the game decides per body), and a preset can't be
// checked before it's applied: both are offered when asked for, flagged as unknown.
bool resolveItem(uint32_t h, int want, Found& f) {
    f.value = h;
    auto clothing = [&](bool forced) {
        const int k = wardrobe::itemKind(h);
        if (!k && !forced) return false;
        f.kind = Cloth;
        f.known = k != 0;
        f.label = k ? wardrobe::itemLabel(h) : hexOf(h, false);
        f.detail = wardrobe::itemGroup(h);
        if (!k) f.why = "Not in KastCity's lists: the game decides when you put it on (a piece made for the other body won't go on).";
        return true;
    };
    auto part = [&]() {
        const uint32_t slot = vshop::slotOf(h);
        if (!slot) return false;
        f.kind = Part;
        f.known = vshop::named(h);
        f.label = vshop::partName(h);
        f.detail = vshop::slotName(slot);
        return true;
    };
    auto weapon = [&]() {
        if (!weapons::valid(h)) return false;
        f.kind = Weap;
        f.label = weapons::label(h);
        f.known = !f.label.empty();
        if (!f.known) f.label = hexOf(h, false);
        return true;
    };
    auto item = [&](bool forced) {
        if (!items::known(h) && !forced) return false;
        f.kind = ItemK;
        f.known = items::known(h);
        f.label = f.known ? items::label(h) : hexOf(h, false);
        f.detail = items::detail(h);
        if (!f.known) f.why = "Not in the Item Spawner's list: the game decides whether it takes it.";
        return true;
    };
    switch (want) {
        case Cloth: return clothing(true);
        case ItemK: return item(true);
        case Part:
            if (part()) return true;
            f.why = "The game has no vehicle part with this hash.";
            return false;
        case Weap:
            if (weapon()) return true;
            f.why = "The game has no weapon with this hash.";
            return false;
        case Preset:
            f.kind = Preset;
            f.known = false;
            f.label = hexOf(h, false);
            f.why = "Presets are checked when applied: get in the vehicle it's for.";
            return true;
        default:  // Auto: what KastCity names first, then what the game says
            if (clothing(false) || weapon() || part() || item(false)) return true;
            f.why = "KastCity doesn't know this hash and the game says it's no weapon or vehicle part. Pick a Type to try it "
                    "anyway (Clothing & Accessory: pieces outside KastCity's lists still go on).";
            return false;
    }
}

// Every list KastCity has by name, for what was typed (the Type narrows it).
std::vector<Result> search(const std::string& text, int want) {
    std::vector<Result> out;
    auto add = [&](int kind, const std::vector<std::pair<uint32_t, std::string>>& v) {
        for (const auto& [h, n] : v) out.push_back({kind, h, n});
    };
    if (want == Auto || want == Cloth) add(Cloth, wardrobe::findItems(text, kResultsPerList));
    if (want == Auto || want == Weap) add(Weap, weapons::findWeapons(text, kResultsPerList));
    if (want == Auto || want == Part) add(Part, vshop::findParts(text, kResultsPerList));
    if (want == Auto || want == ItemK) add(ItemK, items::findItems(text, kResultsPerList));
    if (want == Auto || want == Veh || want == PedK) {
        std::vector<std::string> words;
        for (const std::string& w : util::split(util::lower(text), ' ')) if (!w.empty()) words.push_back(w);
        for (int k = 0; k < 2; ++k) {
            const int kind = k == 0 ? Veh : PedK;
            if (want != Auto && want != kind) continue;
            size_t n = 0;
            for (const models::Model& m : models::list(k == 0 ? models::VEHICLES : models::PEDS)) {
                if (n >= kResultsPerList) break;
                const std::string shown = k == 0 ? models::vehicleName(m) : peds::nameOf(m.key);
                const std::string a = util::lower(shown), b = util::lower(m.name);
                bool all = !words.empty();
                for (const std::string& w : words) if (a.find(w) == std::string::npos && b.find(w) == std::string::npos) { all = false; break; }
                if (!all) continue;
                bool dup = false;
                for (const Result& r : out) if (r.kind == kind && r.value == m.key) { dup = true; break; }
                if (dup) continue;
                out.push_back({kind, m.key, shown});
                ++n;
            }
        }
    }
    return out;
}

void resolve() {
    g_found = Found{};
    g_results.clear();
    const Parsed p = parse(g_text);
    if (p.form == Parsed::Empty) return;
    if (p.form == Parsed::Bad) {
        g_found.why = "That's not a hash: use 0x and up to 16 hex digits (0x8AB4E6C3), a decimal number, or a name.";
        return;
    }
    if (p.form == Parsed::Number) {
        if (modelKind(g_kind) && !p.wide) {
            g_found.why = "Vehicles, peds and objects use 16-digit model keys (0x...16 digits), or type the model's name.";
            return;
        }
        if (!modelKind(g_kind) && g_kind != Auto && p.wide) {
            g_found.why = "Clothing, parts, weapons and presets use 8-digit hashes; a 16-digit key is a model.";
            return;
        }
        if (p.wide) resolveModel(p.value, g_kind, g_found);
        else resolveItem(uint32_t(p.value), g_kind, g_found);
        return;
    }
    // A name: a model's own name, then an item's (joaat), then every list by name. Only a name that looks like a model's
    // (one word with _ or a digit: crr_alligator_american_m_00) is worth loading to ask again; plain words go to search.
    bool modelLike = p.name.find(' ') == std::string::npos;
    if (modelLike) {
        bool sign = false;
        for (char c : p.name) sign = sign || c == '_' || isDigit(c);
        modelLike = sign;
    }
    if (g_kind == Auto || modelKind(g_kind)) {
        Found f;
        bool exists = false, pending = false;
        // Found, or a model of another kind than the Type asks for (it says which), or the game still being asked:
        // either way, that's the answer for now.
        if (resolveModel(util::modelKey(util::lower(p.name)), g_kind, f, &exists, &pending, modelLike) || exists || pending) {
            if (f.kind != Auto && !f.known) f.label = util::lower(p.name);  // a model no list names (a prop): its name, not its key
            g_found = f;
            return;
        }
    }
    if (g_kind == Auto || g_kind == Cloth || g_kind == Part || g_kind == Weap || g_kind == ItemK) {
        Found f;
        const uint32_t h = util::joaat(p.name.c_str());
        // Forced Clothing or Item only takes a hash KastCity knows for a name (any 32-bit value would "resolve" otherwise).
        const bool hit = g_kind == Cloth   ? wardrobe::itemKind(h) != 0 && resolveItem(h, Cloth, f)
                       : g_kind == ItemK ? items::known(h) && resolveItem(h, ItemK, f)
                                         : resolveItem(h, g_kind, f);
        if (hit) { g_found = f; return; }
    }
    g_results = search(p.name, g_kind);
    if (g_results.size() == 1) {
        const Result r = g_results.front();
        g_results.clear();
        if (modelKind(r.kind)) resolveModel(r.value, r.kind, g_found);
        else resolveItem(uint32_t(r.value), r.kind, g_found);
        return;
    }
    g_found.why = g_results.empty() ? "Nothing by that name: check the spelling, or paste its hash."
                                    : util::fmt(i18n::tr("%zu matches: pick one in Search Results.").c_str(), g_results.size());
}

std::string foundText() {
    if (g_found.kind == Auto) {
        if (g_text.empty()) return std::string();
        if (g_checking) return "...";
        return i18n::tr(g_results.empty() ? "nothing" : "several");
    }
    return i18n::tr(kKindShort[g_found.kind]) + ": " + g_found.label;
}
std::string foundDesc() {
    if (g_found.kind == Auto)
        return g_found.why.empty() ? i18n::tr("Type or paste a hash or a name above.") : i18n::tr(g_found.why);
    std::string d = hexOf(g_found.value, modelKind(g_found.kind));
    if (!g_found.detail.empty()) d += " - " + g_found.detail;
    if (!g_found.why.empty()) d += ". " + i18n::tr(g_found.why);
    return d;
}

// ---- actions --------------------------------------------------------------------------------------------------------
// A prop on the ground in front of you, past its own size, facing you; kept (a mission entity) until deleted here.
void spawnObject(uint64_t key, const std::string& label) {
    jobs::post(util::fmt("Spawning %s", label.c_str()).c_str(), [key, label] {
        const Ped me = game::me();
        if (!game::exists(me)) return;
        if (!game::loadModel(key, int(kObjectLoadMs))) {
            game::releaseModel(key);
            return util::notify("%s didn't load (the game has the key, but not as something it can place)", label.c_str());
        }
        float ahead = 2.5f;
        alignas(16) float mn[8] = {}, mx[8] = {};
        if (game::nativeOk(kGetModelDimensions)) {
            vh::invoke<void>(kGetModelDimensions, key, reinterpret_cast<Any>(mn), reinterpret_cast<Any>(mx));
            const float half = std::max(std::max(std::fabs(mn[0]), std::fabs(mx[0])), std::max(std::fabs(mn[1]), std::fabs(mx[1])));
            if (std::isfinite(half) && half > 0.f && half < 30.f) ahead = std::min(30.f, 1.5f + half);
        }
        Vector3 pos = game::offset(me, 0.f, ahead, 0.f);
        float z = 0;
        if (game::groundZ(pos, &z) && std::fabs(z - pos.z) < 6.f) pos.z = z;
        Object o;
        bool ok = game::createObject(key, pos, &o);
        if (!ok && !vspawn::lastTimedOut()) {  // 0.13.1: never again while the game is still making the first
            util::log("spawn by hash: object 0x%016llX: first attempt failed, retrying once", (unsigned long long)key);
            WAIT(250);
            ok = game::createObject(key, pos, &o);
        }
        game::releaseModel(key);
        if (!ok || !game::exists(o)) return util::notify("Couldn't spawn %s (ViceHook.log)", label.c_str());
        ENTITY::SET_ENTITY_AS_MISSION_ENTITY(o, TRUE, TRUE);
        ENTITY::SET_ENTITY_HEADING(o, game::heading(me) + 3.14159265f);
        OBJECT::PLACE_OBJECT_ON_GROUND_PROPERLY(o, FALSE, FALSE);
        if (g_freeze) ENTITY::FREEZE_ENTITY_POSITION(o, TRUE);
        g_objects.erase(std::remove_if(g_objects.begin(), g_objects.end(), [](const Object& x) { return !game::exists(x); }),
                        g_objects.end());
        g_objects.push_back(o);
        util::notify("%s spawned", label.c_str());
    });
}
void deleteObjects(bool all) {
    jobs::post("Deleting objects", [all] {
        int n = 0;
        while (!g_objects.empty()) {
            Object o = g_objects.back();
            g_objects.pop_back();
            if (game::exists(o) && game::deleteEntity(o)) ++n;
            if (!all && n) break;
        }
        util::notify(n ? (n == 1 ? "Deleted %d object" : "Deleted %d objects") : "No spawned objects to delete", n);
    });
}
size_t liveObjects() {
    size_t n = 0;
    for (const Object& o : g_objects) n += game::exists(o) ? 1 : 0;
    return n;
}

void applyPreset(uint32_t preset, const std::string& label) {
    const Vehicle v = game::vehicle();
    if (!game::exists(v)) return util::notify("Get in a vehicle first");
    jobs::post(util::fmt("Applying %s", label.c_str()).c_str(), [v, preset, label] {
        if (!game::exists(v)) return;
        if (vpresets::applyKeepingBody(v, preset)) {
            vshop::forgetCar();
            util::notify("%s applied", label.c_str());
        } else {
            util::notify("The game didn't apply %s to this vehicle (a preset only fits its own model's kits)", label.c_str());
        }
    });
}

std::string carText() {
    const Vehicle v = game::vehicle();
    if (!game::exists(v)) return i18n::tr("not in a vehicle");
    const std::string n = models::vehicleName(game::modelOf(v));
    return n.empty() ? hexOf(game::modelOf(v), true) : n;
}
std::string selectedText() {
    const Ped p = npc::selected();
    if (!game::exists(p)) return i18n::tr("none");
    return peds::nameOf(game::modelOf(p));
}

// The rows for what was found. Each acts on what's found at the moment it's pressed (the page is rebuilt on a change).
void actions(ui::Menu& m) {
    const Found f = g_found;
    const std::string l = f.label;
    switch (f.kind) {
        case Veh:
            m.action("Spawn Vehicle", "As the Vehicle Spawner spawns: its rules (Despawn Previous, Spawn Inside, No Trackers) apply.",
                     [f, l] { remember(f); vehicles::spawnKey(f.value, l); });
            break;
        case PedK:
            m.action("Spawn Ped", "In front of you, facing you, as the Ped Spawner does. The NPC Inspector selects it.",
                     [f, l] { remember(f); peds::spawnKey(f.value, l); })
                .action("Become", "Works like Model Changer: you wear their look or become them, as Model Changer is "
                        "set. Restore Original Character brings you back.",
                        [f, l] { remember(f); peds::becomeKey(f.value, l); });
            break;
        case Obj:
            m.action("Spawn Object", "On the ground in front of you, past its own size. It stays until you delete it here.",
                     [f, l] { remember(f); spawnObject(f.value, l); });
            break;
        case Cloth:
            m.action("Wear It", "On you: Jason or Lucia through their wardrobe (it stays), anyone else on their look.",
                     [f] { remember(f); wardrobe::wearItem(game::me(), uint32_t(f.value)); })
                .action("Take It Off", "Off you.", [f] { wardrobe::takeOffItem(game::me(), uint32_t(f.value)); })
                .action("Put It on Selected NPC", "On the ped the NPC Inspector has selected (a ped you spawned is selected).",
                        [f] {
                            const Ped p = npc::selected();
                            if (!game::exists(p)) return util::notify("Select a ped in the NPC Inspector first (or spawn one)");
                            remember(f);
                            wardrobe::wearItem(p, uint32_t(f.value));
                        })
                .val(selectedText);
            break;
        case Part:
            m.action("Fit to Your Vehicle", "Fits it in its slot on your vehicle. A part made for another model goes "
                     "on but may not show. Back to Stock is in the Mod Shop.", [f, l] {
                         const int r = vshop::fitByHash(uint32_t(f.value));
                         if (r < 0) return util::notify("Get in a vehicle first");
                         if (r == 0) return util::notify("The game says %s isn't a vehicle part", l.c_str());
                         remember(f);
                     })
                .val(carText);
            break;
        case Weap:
            m.action("Give Weapon", "Puts it in your hands with full ammo. If that kind of slot is full, it replaces "
                     "one; nothing is dropped.", [f] { remember(f); weapons::giveMe(uint32_t(f.value)); });
            break;
        case ItemK:
            m.action("Add to Inventory", "Into Jason's or Lucia's inventory, as the Item Spawner gives (its Amount and Mark "
                     "Found in Collection apply).", [f] { remember(f); items::giveMe(uint32_t(f.value)); });
            break;
        case Preset:
            m.action("Apply to Your Vehicle", "The game's preset (a police, taxi or livery kit and its parts) on the car you're in.",
                     [f, l] { remember(f); applyPreset(uint32_t(f.value), l); })
                .val(carText);
            break;
        default:
            break;
    }
}

void enterText() {
    ui::textInput(i18n::tr("Hash or name (Ctrl+V pastes):"), g_text, [](const std::string& typed) {
        g_text = util::trim(typed);
        resolve();
        ui::refresh();
    });
}

// Loads a hash into the page (Recent, Search Results) and goes back to it.
void load(const Result& r) {
    g_text = hexOf(r.value, modelKind(r.kind));
    g_kind = r.kind;
    resolve();
    ui::pop();
}

void buildPage(ui::Menu& m) {
    loadRecent();
    m.action("Hash or Name", "A hash (0x8AB4E6C3 or a 16-digit model key), a decimal hash, or a name (banshee, "
             "a_c_shark). Ctrl+V pastes.", enterText)
        .val([] { return g_text.empty() ? i18n::tr("(type or paste)") : g_text; });
    const std::vector<std::string> kinds(std::begin(kKindNames), std::end(kKindNames));  // the menu translates list options
    m.list("Type", &g_kind, kinds, "Auto asks the game what it is. Pick a type to say what you mean (a clothing "
           "piece, a vehicle preset...).", [] { resolve(); ui::refresh(); }).noSave();
    m.info("Found", foundDesc(), foundText);
    actions(m);
    if (!g_results.empty())
        m.link("Search Results", g_resultsPage, "Everything by that name: pick one to load it.")
            .val([] { return util::fmt("%zu", g_results.size()); });
    m.link("Recent", g_recentPage, "The last ones you used (kept between sessions): pick one to load it.")
        .val([] { return g_recent.empty() ? std::string() : util::fmt("%zu", g_recent.size()); });
    if (g_found.kind == Obj || !g_objects.empty()) {
        m.toggle("Freeze Objects", &g_freeze, "Objects spawned from now on stay where they land (off: they fall, roll and can be "
                 "pushed).");
        m.action("Delete Last Object", "The last object spawned here.", [] { deleteObjects(false); })
            .action("Delete All Objects", "Every object spawned here that's still in the world.", [] { deleteObjects(true); })
            .val([] { const size_t n = liveObjects(); return n ? util::fmt("%zu", n) : std::string(); });
    }
    if (!g_text.empty())
        m.action("Clear", "Empty the box.", [] {
            g_text.clear();
            resolve();
            ui::refresh();
        });
}

void buildResults(ui::Menu& m) {
    if (g_results.empty()) { m.info("No results", "Type a name on Spawn by Hash."); return; }
    for (const Result& r : g_results)
        m.action(r.label, util::fmt(i18n::tr("%s, %s. Press to load it.").c_str(), i18n::tr(kKindShort[r.kind]).c_str(),
                                     hexOf(r.value, modelKind(r.kind)).c_str()), [r] { load(r); })
            .val([k = r.kind] { return i18n::tr(kKindShort[k]); });
}

void buildRecent(ui::Menu& m) {
    loadRecent();
    if (g_recent.empty()) { m.info("Nothing yet", "What you spawn, wear, fit or give from Spawn by Hash shows here."); return; }
    for (const Result& r : g_recent)
        m.action(r.label, util::fmt(i18n::tr("%s, %s. Press to load it.").c_str(), i18n::tr(kKindShort[r.kind]).c_str(),
                                     hexOf(r.value, modelKind(r.kind)).c_str()), [r] { load(r); })
            .val([k = r.kind] { return i18n::tr(kKindShort[k]); });
    m.action("Clear Recent", "Forget them all.", [] {
        g_recent.clear();
        saveRecent();
        ui::refresh();
    });
}
}  // namespace

int buildMenu() {
    if (g_page >= 0) return g_page;
    g_page = ui::create("Spawn by Hash", "spawn_by_hash");
    g_resultsPage = ui::create("Search Results", "spawn_by_hash");
    g_recentPage = ui::create("Recent", "spawn_by_hash");
    for (int id : {g_page, g_resultsPage, g_recentPage}) ui::get(id).remember = false;
    ui::get(g_page).rebuild = buildPage;
    ui::get(g_resultsPage).rebuild = buildResults;
    ui::get(g_recentPage).rebuild = buildRecent;
    return g_page;
}

void preset(int kind) {
    if (kind < Auto || kind >= KindCount) return;
    if (g_kind != kind) {
        g_kind = kind;
        resolve();
    }
}

// The simulator: what the box makes of a text, and the page's state.
std::string testParse(const std::string& s) {
    const Parsed p = parse(s);
    switch (p.form) {
        case Parsed::Empty: return "empty";
        case Parsed::Bad: return "bad";
        case Parsed::Name: return "name:" + p.name;
        default: return hexOf(p.value, p.wide);
    }
}
void testSet(const std::string& text, int kind) {
    g_text = text;
    g_kind = kind;
    resolve();
}
int testFoundKind() { return g_found.kind; }
std::string testFoundLabel() { return g_found.label; }
std::string testFoundWhy() { return g_found.why; }
size_t testResults() { return g_results.size(); }
size_t testRecent() { loadRecent(); return g_recent.size(); }
size_t testObjects() { return liveObjects(); }
}  // namespace hashspawn

// === KastCity Unit: peds ===
namespace peds {
namespace {
int g_catMenu = -1, g_searchMenu = -1, g_charMenu = -1, g_spawnMenu = -1, g_animalMenu = -1, g_animalCtlMenu = -1;
int g_wearPage = -1, g_changerMenu = -1;  // Wear Their Look (0.11.0) and Choose a Model
int g_cat = 0;
// (Mammals, Birds, Reptiles, Fish, Amphibians, Crustaceans & Insects) and by habitat (Land, Water, Sky). A page of
// several categories at once is g_pick (g_cat = -1).
std::vector<int> g_pick;
std::string g_pickTitle;
bool isAnimalCategory(const std::string& c) { return c.rfind("Animals/", 0) == 0 || c == "Animals"; }
std::string part(const std::string& c, int i) {
    const std::vector<std::string> v = util::split(c, '/');
    return size_t(i) < v.size() ? v[size_t(i)] : std::string();
}
bool g_showRejected = false, g_spawnHere = false, g_despawnPrev = false;
std::vector<Ped> g_spawned;
Ped g_last;
std::string g_lastName;

struct Character { uint32_t hash; const char* name; };
// joaat hashes the shipped scripts pass to the persistent-character natives (ScriptHook VI's
// trainer_data.inc); names recovered by hashing the public GTA VI name list. Unnamed ones keep their hash.
const Character kCharacters[] = {
    {0x072B3FF4u, "Jason"}, {0xD058819Fu, "Lucia"}, {0x89F3B0F2u, "Chester"}, {0xBF1039AFu, "Shanese"},
    {0xE71C90BBu, "Vicki"}, {0x48AF935Au, "Vinny"}, {0x0862229Au, "dj_bd"}, {0x7793429Du, "dj_tipdollaz"},
    {0x262B0CC1u, nullptr}, {0x30758620u, nullptr}, {0x3C9CB639u, nullptr}, {0x02E1BBB1u, nullptr},
    {0x0DAA44C8u, nullptr}, {0x3B767561u, nullptr}, {0x5DB8F15Eu, nullptr}, {0x7E6527FFu, nullptr},
    {0xD22B5422u, nullptr}, {0x032E1164u, nullptr}, {0x187E483Au, nullptr}, {0x275465E6u, nullptr},
    {0x507456D5u, nullptr}, {0x72516FA9u, nullptr},
};
std::string charName(const Character& c) { return c.name ? i18n::name("category", c.name, c.name) : util::fmt("Character 0x%08X", c.hash); }

bool shown(const models::Model& m) { return m.state >= 0 || g_showRejected; }

// After a model change (worker fiber): says who you are, and where to find the model's own looks when it has several
void becameNote(const std::string& label) {
    const int n = looks::count(game::me());
    if (n > 1) util::notify("You are now %s: %d looks in Wardrobe > Character Looks", label.c_str(), n);
    else util::notify("You are now %s", label.c_str());
}

// A model is an animal (its list category): it can only be become, never worn as a look.
bool animalModel(uint64_t key) {
    const models::Model* m = models::find(models::PEDS, key);
    return m && isAnimalCategory(m->category);
}
// themselves to the game) or Become Them (control moves into a ped of the model). Wear falls back to Become, and says
// so, for a model that has no look to wear (animals, some street models).
// Lucia, "Become Jason" made a copy of Jason's model that the game, the story and the menu still took for Lucia (Restore
// could only bring Lucia back), and Wear Their Look put Jason's look on Lucia; a change after that (Lucia to Mandy, #187)
// started from that copy. Now: from a model or an NPC back to your story character, a look of the other lead taken off,
// then the swap, where you stand. Worker fiber.
void becomeLead(int want) {
    const char* to = want ? "Jason" : "Lucia";
    const bool model = game::transformed();
    if (!model && game::lead() == want) {
        if (wearlook::active() && game::leadOfModel(wearlook::model()) >= 0) {  // an earlier Become left the other lead's look on
            std::string who;
            wearlook::takeOff(&who);
            return util::notify(i18n::tr("You're %s, as yourself again").c_str(), i18n::tr(to).c_str());
        }
        return util::notify(i18n::tr("You're already %s").c_str(), i18n::tr(to).c_str());
    }
    if (!model && wearlook::active() && game::leadOfModel(wearlook::model()) >= 0) {
        std::string who;
        if (wearlook::takeOff(&who) < 0) util::log("become %s: the other lead's look didn't come off yet; swapping anyway", to);
    }
    std::string why;
    const int r = player::swapTo(want, &why);
    util::log("become %s: %s%s", to, r > 0 ? "swapped" : r == 0 ? "already" : "couldn't: ", r < 0 ? why.c_str() : "");
    player::swapNotify(want, r, why);
    ui::refresh();
}
void becomeModel(uint64_t key, const std::string& label, int look) {
    if (!game::modelIsPed(key)) return util::notify("%s is not a ped model in this game build", label.c_str());
    if (const int asLead = game::leadOfModel(key); asLead >= 0 && (game::transformed() || game::lead() != asLead)) {
        becomeLead(asLead);
        if (look > 0 && !game::transformed() && game::lead() == asLead) becomeModel(key, label, look);
        return;
    }
    if (*wearlook::mode() == 0 && !animalModel(key)) {
        std::string why;
        const int r = wearlook::start(key, look, &why);
        if (r != 0) return;  // worn, or refused with a notice (never become the model behind the person's back)
        util::log("wear look: %s: %s; becoming it instead", label.c_str(), why.c_str());
        util::notify(i18n::tr("%s can't be worn as a look (%s): you became %s instead. Missions and the phone need Restore Original Character").c_str(),
                     label.c_str(), i18n::tr(why).c_str(), label.c_str());
    }
    if (look > 0) return wardrobe::becomeInLook(key, look);
    if (!game::setPlayerModel(key)) return util::notify("The game didn't switch to %s (ViceHook.log)", label.c_str());
    becameNote(label);
    if (animals::controlling()) animals::becameAnimal(game::me());
}
void become(uint64_t key, const std::string& label) {
    jobs::post(util::fmt("Changing model to %s", label.c_str()).c_str(), [key, label] { becomeModel(key, label, 0); });
}

// Restore Original Character: the row and its hotkey (a job, as every change of the ped you control).
bool g_restoring = false;  // a Restore is queued or running: more presses wait for it instead of queueing more
void restoreOriginal() {
    if (g_restoring) return util::toast("%s", i18n::tr("Restoring your character...").c_str());
    util::toast("%s", i18n::tr("Restoring your character...").c_str());
    g_restoring = true;
    const bool posted = jobs::post("Restoring your character", [] {
        struct Done { ~Done() { g_restoring = false; } } done;
        // A fade, a load or a character switch going on: the game can't say yet who you are. Waited for (up to 10 s),
        // so Restore never says "already your own character" because it looked too soon.
        for (int i = 0; i < 100 && (CAM::IS_SCREEN_FADED_OUT() || STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS()); ++i) WAIT(100);
        wardrobe::stayUndressedOff("you restored your character");  // they're dressed as they were
        // Two ways you can look like someone else: you play another ped (Become Them, an NPC), or you're still Jason or
        // Lucia wearing a character's look (Wear Their Look, kept across loads). Restore undoes both.
        const bool model = game::restorable();
        const bool look = wearlook::anyWorn();  // a look worn now, or one the game may still put back (the way-back guard)
        auto already = [] {
            if (failsafe::broken()) return (void)failsafe::restoreNow(-1, false);
            // Match Body swapped you in an earlier build loads you as the other lead, with nothing remembered to undo)
            const int l = game::lead();
            if (l >= 0)
                util::notify(i18n::tr("You're already your own character, %s. To play %s: Player > Jason & Lucia > Swap Character").c_str(),
                             i18n::tr(l ? "Jason" : "Lucia").c_str(), i18n::tr(l ? "Lucia" : "Jason").c_str());
            else util::notify("You're already your own character");
        };
        const bool swapped = game::swappedFrom() >= 0 && game::swappedFrom() != game::lead();
        if (!model && !look && !swapped) return already();
        if (model) {
            std::string why;
            if (!game::restoreOriginal(&why)) {
                if (why.empty()) why = i18n::tr("the game didn't hand control back");
                return util::notify(i18n::tr("Couldn't switch back yet: %s. Press it again in a moment (ViceHook.log has each step)").c_str(), why.c_str());
            }
        }
        std::string who;
        const int off = look ? wearlook::takeOff(&who) : 0;
        if (off < 0) return ui::refresh();  // a piece of the look stayed: takeOff said what the game is doing; no swap yet
        const bool hadSwap = game::swappedFrom() >= 0 && game::swappedFrom() != game::lead();
        if (hadSwap && !wearlook::swapBackSaying()) return ui::refresh();  // couldn't swap back now: said why
        if (!model && off == 0 && !hadSwap) return already();
        if (!hadSwap) util::notify("You're yourself again");  // a swap back says it itself
        ui::refresh();
    });
    if (!posted) g_restoring = false;
}

// crashes the game: they look for the real Jason or Lucia, who is hidden. So when the phone comes up on the ped you
// control, you go back to your story character at once, by the same path as Restore Original Character, before
// Contacts can be opened. Restoring with the phone up isn't checked in game yet: the phone task is the model's, and the
// model is deleted, so Jason or Lucia should take over with the phone put away.
bool g_phoneGuard = true;

// Polled from tick() a few times a second, and never while a job runs: a model change or a restore moves control on the
// worker fiber, and the ped asked about could be the one being left. One restore per phone opening: once one is
// asked for, nothing more happens until the phone is seen down, or you're your own character again.
void phoneGuardPoll(bool model) {
    static bool acted = false;  // a restore was asked for this opening
    if (!g_phoneGuard || !model) {
        acted = false;
        return;
    }
    const Ped me = game::me();
    if (!game::exists(me)) return;
    // The native's second argument isn't named in the NativeDB (GTA V's has only the ped); FALSE, as an unknown flag.
    const bool phoneUp = PED::IS_PED_RUNNING_MOBILE_PHONE_TASK(me, FALSE) != FALSE;
    if (!phoneUp) {
        acted = false;
        return;
    }
    if (acted) return;
    acted = true;
    util::log("phone guard: the phone came up on %llX:%llX (model 0x%016llX): restoring the story character",
              (unsigned long long)me.a, (unsigned long long)me.b, (unsigned long long)game::modelOf(me));
    jobs::post("Restoring your character", [] {
        if (!game::transformed()) return;
        if (game::restoreOriginal()) util::notify("Phone Guard: back to your story character (Contacts crash the game while you're a model)");
        else util::notify("Phone Guard couldn't switch back (ViceHook.log): don't open Contacts as a model");
    });
}

// The first time in a session you become someone (any way: Model Changer, Saved NPCs, Wardrobe outfits, Play as
// Nearest NPC), a word on what doesn't work until you're back. Once: it's the same every time.
void limitsNotice(bool now) {
    static bool was = false, told = false;
    if (now && !was && !told) {
        told = true;
        util::notify("As a model the story can't find Jason or Lucia: no character swap, partner, talking, missions, phone "
                     "Contacts or shops until Restore Original Character");
        util::notify("To restyle Jason or Lucia, use the Wardrobe as them (Character Looks has their mission looks): it changes them in place");
    }
    was = now;
}

}  // namespace
// The simulator: the pick a list makes (worker fiber), and the animal test.
void testBecome(uint64_t key, const std::string& label, int look) { becomeModel(key, label, look); }
void testRestore() { restoreOriginal(); }  // Restore Original Character, as the row and its hotkey do (a job)
bool testIsAnimal(uint64_t key) { return animalModel(key); }

// Restore Original Character brings you back (game::playAsNpc). The NPC stays in the world afterwards.
void playAs(const Ped& target) {
    jobs::post("Switching to an NPC", [target] {
        if (const char* blocked = game::npcSwitchBlocked()) return util::notify("%s", i18n::tr(blocked).c_str());
        if (const char* refused = game::npcRefused(target)) return util::notify("%s", i18n::tr(refused).c_str());
        const std::string name = models::prettyName(nameOf(game::modelOf(target)));
        if (!game::playAsNpc(target)) return util::notify("Couldn't switch to %s (ViceHook.log)", name.c_str());
        becameNote(name);
        util::notify("Model Changer > Restore Original Character brings you back");
    });
}

namespace {
// People within 10 m, the ones in front of you first: those within 35 degrees of where you face, nearest first, then
// the rest, nearest first. Nearest alone took the guard beside you over the one you walked up to (2026-12-09).
std::vector<Ped> nearbyFacingFirst(float radius = 10.f) {
    std::vector<Ped> all = game::nearbyPeds(radius, 64);
    const Ped me = game::me();
    if (!game::exists(me) || all.size() < 2) return all;
    const Vector3 c = game::coords(me), f = game::offset(me, 0.f, 1.f, 0.f);
    const float fx = f.x - c.x, fy = f.y - c.y, fl = std::sqrt(fx * fx + fy * fy);
    if (fl < 1e-3f) return all;
    std::stable_partition(all.begin(), all.end(), [&](const Ped& p) {
        const Vector3 q = game::coords(p);
        const float dx = q.x - c.x, dy = q.y - c.y, d = std::sqrt(dx * dx + dy * dy);
        return d < 0.5f || (dx * fx + dy * fy) / (d * fl) > 0.82f;  // cos 35 degrees
    });
    return all;
}

// The person you face (else the nearest) living within 10 m who isn't you, your hidden story character or a bodyguard (Saved NPCs, Copy
// Nearest NPC): anyone else, a story mission's own cast too, since only their look is read.
Ped nearestPerson() {
    const Ped original = game::basePed();
    for (const Ped& p : nearbyFacingFirst())
        if (p != original && !bodyguards::isBodyguard(p) && !PED::IS_PED_DEAD_OR_DYING(p, TRUE) && PED::IS_PED_HUMAN(p)) return p;
    return Ped{};
}

// The ped you face (else the nearest) within 10 m that can be played as (game::npcRefused), or none. *mission: someone was skipped only
// because a story mission owns them (the prison prologue's cast), so the message can say why nobody was taken.
Ped nearestPlayable(bool* mission = nullptr) {
    if (mission) *mission = false;
    for (const Ped& p : nearbyFacingFirst()) {
        const char* why = game::npcRefused(p);
        if (!why) return p;
        if (mission && why == game::kNpcInScene) *mission = true;
    }
    return Ped{};
}

void pruneSpawned() {
    g_spawned.erase(std::remove_if(g_spawned.begin(), g_spawned.end(), [](const Ped& p) { return !game::exists(p); }), g_spawned.end());
}

// A ped of this model, on the ground in front of you, kept as a mission entity so it doesn't stream out.
// then (optional): runs on the worker once the ped stands there (Saved NPCs dress it). Saved NPCs don't take the place of
// the last ped (Despawn Previous is the Ped Spawner's), so several can stand around together.
void spawnBeside(uint64_t key, const std::string& label, std::function<void(const Ped&)> then = nullptr) {
    const bool dropPrev = g_despawnPrev && !then;
    jobs::post(util::fmt("Spawning %s", label.c_str()).c_str(), [key, label, dropPrev, then] {
        const bool loaded = game::loadModel(key, 6000);
        util::log("ped spawn \"%s\": key 0x%016llX loaded %d ped %d", label.c_str(), (unsigned long long)key, loaded, game::modelIsPed(key));
        if (!game::modelIsPed(key)) {
            game::releaseModel(key);
            return util::notify("%s is not a ped model in this game build", label.c_str());
        }
        Ped me = game::me();
        if (!game::exists(me)) { game::releaseModel(key); return; }
        Vector3 pos = game::offset(me, 0.f, 3.0f, 0.f);
        float z = 0;
        if (game::groundZ(pos, &z) && std::fabs(z - pos.z) < 4.f) pos.z = z;
        const float heading = game::heading(me) + 3.14159265f;  // facing you
        Ped old = g_last;
        Ped p;
        bool ok = game::createPed(key, pos, heading, &p);
        const bool busy = !ok && vspawn::lastTimedOut();  // 0.13.1: the game is still making it: never a second one
        if (!ok && !busy) {
            util::log("ped spawn \"%s\": first attempt failed, retrying once", label.c_str());
            WAIT(250);
            game::loadModel(key, 2000);
            ok = game::createPed(key, pos, heading, &p);
        }
        game::releaseModel(key);
        if (busy) {
            pruneSpawned();
            return util::notify(i18n::tr("The game hasn't made %s yet and it won't be added later: it may have no room for "
                                         "more people (%zu spawned: Ped Spawner > Delete All Spawned).").c_str(),
                                label.c_str(), g_spawned.size());
        }
        if (!ok || !game::exists(p)) return util::notify("Couldn't spawn %s (ViceHook.log)", label.c_str());
        ENTITY::SET_ENTITY_AS_MISSION_ENTITY(p, TRUE, TRUE);
        ENTITY::SET_ENTITY_HEADING(p, heading);
        if (dropPrev && game::exists(old) && old != p && old != game::me() && !bodyguards::isBodyguard(old)) {
            game::deleteEntity(old);
            g_spawned.erase(std::remove(g_spawned.begin(), g_spawned.end(), old), g_spawned.end());
        }
        pruneSpawned();
        g_spawned.push_back(p);
        g_last = p;
        g_lastName = label;
        npc::select(p);  // 0.10.0: the NPC Inspector (and its Clothing page) works on the ped you just made
        util::notify("Spawned %s", label.c_str());
        if (then) then(p);
    });
}

// The outfit is saved and put back by the Wardrobe (wardrobe::saveNpc / dressSavedNpc / becomeSavedNpc): every piece by
// its key, as Wardrobe > Outfits does. The page: two saves at the top (into the first free slot), then the saved people;
// each opens its own page with everything that can be done with them. Right on a saved person spawns them at once.
int g_savedNpcsMenu = -1;
int g_npcPage = -1;  // the page of one saved person
int g_npcOpen = 0;   // its slot

// The two people a save can take: the person you face (else the nearest) within 10 m, or the NPC Inspector's ped.
Ped saveCandidate(bool inspector, std::string* why) {
    if (inspector) {
        const Ped p = npc::selected();
        if (!p.valid() || p == game::me()) { *why = "Select a ped in the NPC Inspector first"; return Ped{}; }
        if (PED::IS_PED_DEAD_OR_DYING(p, TRUE)) { *why = "The NPC Inspector's ped is dead"; return Ped{}; }
        return p;
    }
    const Ped p = nearestPerson();
    if (!p.valid()) *why = "Nobody within 10 m to save";
    return p;
}

// A job: the first save of a model with looks learns them (a few seconds). One save at a time: presses while one runs
// are ignored instead of queued. slot 0: the first free one.
bool g_saving = false;
bool g_copying = false;  // Copy Nearest NPC is running (one at a time)
// How many slots hold someone: read from saved_npcs.ini at most once a second (the Peds page shows it every frame).
int savedNpcCount(bool fresh = false) {
    static double at = -1;
    static int n = 0;
    if (fresh || at < 0 || util::now() - at > 1.0) {
        at = util::now();
        n = 0;
        for (int i = 1, most = wardrobe::savedNpcSlots(); i <= most; ++i) n += wardrobe::savedNpcModel(i) ? 1 : 0;
    }
    return n;
}
void saveNpcTo(int slot, bool inspector) {
    if (g_saving) return util::notify("Still saving the last NPC: a moment");
    if (!slot)
        for (int i = 1, most = wardrobe::savedNpcSlots(); i <= most && !slot; ++i)
            if (!wardrobe::savedNpcModel(i)) slot = i;
    if (!slot) return util::notify("All %d slots are full: open one and replace it, delete one, or Add More Slots", wardrobe::savedNpcSlots());
    std::string why;
    const Ped p = saveCandidate(inspector, &why);
    if (!p.valid()) return util::notify("%s", i18n::tr(why).c_str());
    g_saving = true;
    if (!jobs::post("Saving an NPC", [p, slot] {
            std::string what;
            const bool ok = wardrobe::saveNpc(p, slot, &what);
            g_saving = false;
            if (!ok) return util::notify("%s", i18n::tr(what).c_str());
            util::notify("Saved NPC %d: %s", slot, what.c_str());
            ui::refresh();
        }))
        g_saving = false;
}
void spawnSavedNpc(int slot) {
    const uint64_t model = wardrobe::savedNpcModel(slot);
    if (!model) return util::notify("Saved NPC %d is empty", slot);
    spawnBeside(model, models::prettyName(nameOf(model)), [slot](const Ped& p) { wardrobe::dressSavedNpc(p, slot); });
}
void becomeSavedNpc(int slot) {
    const uint64_t model = wardrobe::savedNpcModel(slot);
    if (!model) return util::notify("Saved NPC %d is empty", slot);
    jobs::post(util::fmt("Changing model to %s", models::prettyName(nameOf(model)).c_str()).c_str(), [slot] { wardrobe::becomeSavedNpc(slot); });
}

void buildSavedNpcs() {
    g_savedNpcsMenu = ui::create("Saved NPCs", "saved_npcs");
    g_npcPage = ui::create("Saved NPC", "saved_npc");
    ui::get(g_savedNpcsMenu).rebuild = [](ui::Menu& m) {
        m.action("Save Person You're Facing", util::fmt("Save the person in front of you (within 10 m, else the "
                 "nearest) with their model and exact outfit, in the first free slot of %d.", wardrobe::savedNpcSlots()), [] { saveNpcTo(0, false); });
        m.action("Save NPC Inspector's Ped", "Save the ped selected in the NPC Inspector, with their model and exact "
                 "outfit, in the first free slot.", [] { saveNpcTo(0, true); });
        const int used = savedNpcCount(true);
        if (!used) {
            m.info("No Saved NPCs", "Save someone with one of the two rows above. They're kept between game sessions.",
                   [] { return util::fmt("0 / %d", wardrobe::savedNpcSlots()); });
            return;
        }
        for (int i = 1, most = wardrobe::savedNpcSlots(); i <= most; ++i) {
            if (!wardrobe::savedNpcModel(i)) continue;
            m.link(wardrobe::savedNpcLabel(i), g_npcPage, wardrobe::savedNpcSummary(i) +
                   i18n::tr(". Select: spawn them, become them, replace or delete. Right: spawn them now."), [i] { g_npcOpen = i; })
                .right([i] { spawnSavedNpc(i); }, "Spawn")
                .val([i] { return util::fmt("Slot %d", i); });
        }
        m.info("Slots Used", "Saved NPCs are kept between game sessions (KastCity\\saved_npcs.ini).",
               [used] { return util::fmt("%d / %d", used, wardrobe::savedNpcSlots()); });
        if (wardrobe::savedNpcSlots() < 200)
            m.action("Add More Slots", util::fmt("10 more Saved NPC slots (%d now, up to 200).", wardrobe::savedNpcSlots()),
                     [] { wardrobe::addSavedNpcSlots(); ui::refresh(); });
    };
    ui::get(g_npcPage).rebuild = [](ui::Menu& m) {
        const int slot = g_npcOpen;
        if (!wardrobe::savedNpcModel(slot)) {
            m.info("Slot", "This slot is empty now.", [slot] { return util::fmt("%d, empty", slot); });
            return;
        }
        const std::string who = wardrobe::savedNpcLabel(slot);  // read once per rebuild, not per frame
        m.info("Who", wardrobe::savedNpcSummary(slot) + ".", [who] { return who; });
        m.action("Spawn Them", "Spawn them 3 m in front of you, dressed as they were saved.", [slot] { spawnSavedNpc(slot); });
        m.action("Become Them", "Become them, in their outfit. Model Changer > Restore Original Character brings you "
                                "back.",
                 [slot] { becomeSavedNpc(slot); });
        m.action("Replace With Person You're Facing", "Save the person in front of you (else the nearest) in this slot instead.",
                 [slot] { saveNpcTo(slot, false); });
        m.action("Replace With NPC Inspector's Ped", "Save the ped selected in the NPC Inspector in this slot instead.",
                 [slot] { saveNpcTo(slot, true); });
        m.action("Delete", "Empty this slot.", [slot] {
            const std::string who = wardrobe::savedNpcLabel(slot);
            if (!wardrobe::clearSavedNpc(slot)) return util::notify("Couldn't write saved_npcs.ini");
            util::notify("Deleted saved NPC %d (%s)", slot, who.c_str());
            ui::pop();
        });
    };
}

// Right on a look in Character Looks (the Clothing pages and the Wardrobe while you're a model) stars it: its model and
// look number, in KastCity\saved_character_looks.ini (150 at most). Each one opens its own page: spawn it, become it, unstar.
constexpr int kMaxSavedLooks = 150;
struct SavedLook {
    uint64_t model = 0;
    int index = -1;
    bool operator==(const SavedLook& o) const { return model == o.model && index == o.index; }
};
std::vector<SavedLook> g_savedLooks;
bool g_looksRead = false;
int g_savedLooksMenu = -1;
int g_lookPage = -1;  // the page of one saved look
SavedLook g_lookOpen;  // the look that page is for

std::wstring savedLooksPath() { return util::dataDir() + L"saved_character_looks.ini"; }
void readSavedLooks() {
    if (g_looksRead) return;
    g_looksRead = true;
    util::Ini ini;
    ini.load(savedLooksPath());
    for (const auto& [key, value] : ini.kv) {  // "<model key hex>.<look> = 1"
        if (g_savedLooks.size() >= size_t(kMaxSavedLooks)) break;
        const size_t dot = key.find('.');
        if (util::trim(value) != "1" || dot == std::string::npos || dot == 0 || dot + 1 >= key.size()) continue;
        char* end = nullptr;
        SavedLook l;
        l.model = strtoull(key.substr(0, dot).c_str(), &end, 16);
        if (!end || *end) continue;
        l.index = int(strtol(key.substr(dot + 1).c_str(), &end, 10));
        if (!end || *end || !l.model || l.index < 0) continue;
        if (std::find(g_savedLooks.begin(), g_savedLooks.end(), l) == g_savedLooks.end()) g_savedLooks.push_back(l);
    }
}
bool writeSavedLooks(const std::vector<SavedLook>& looks) {
    util::Ini ini;
    for (const SavedLook& l : looks) ini.set(util::fmt("%016llX.%d", (unsigned long long)l.model, l.index), "1");
    return ini.save(savedLooksPath(), "# KastCity saved character looks (Model Changer > Saved Character Looks): <model key>.<look> = 1\n");
}

void spawnInLook(const SavedLook l) {
    spawnBeside(l.model, models::prettyName(nameOf(l.model)), [l](const Ped& p) { wardrobe::wearCharacterLook(p, l.index); });
}
void buildSavedLooks() {
    g_savedLooksMenu = ui::create("Saved Character Looks", "saved_character_looks");
    g_lookPage = ui::create("Saved Look", "saved_look");
    ui::get(g_savedLooksMenu).rebuild = [](ui::Menu& m) {
        readSavedLooks();
        if (g_savedLooks.empty()) {
            m.info("No Saved Looks", "Star a look to keep it here: open Character Looks and press Right on a look.", [] { return util::fmt("0 / %d", kMaxSavedLooks); });
            return;
        }
        for (const SavedLook& l : g_savedLooks) {
            const std::string name = models::prettyName(nameOf(l.model));
            m.link(util::fmt("%s, Look %d", name.c_str(), l.index), g_lookPage,
                   "Select: spawn it, become it or take the star off. Right: spawn it now.", [l] { g_lookOpen = l; })
                .right([l] { spawnInLook(l); }, "Spawn");
        }
        m.info("Saved", "Starred looks are kept between game sessions (KastCity\\saved_character_looks.ini).",
               [] { return util::fmt("%zu / %d", g_savedLooks.size(), kMaxSavedLooks); });
    };
    ui::get(g_lookPage).rebuild = [](ui::Menu& m) {
        const SavedLook l = g_lookOpen;
        if (!isLookSaved(l.model, l.index)) {
            m.info("Look", "The star was taken off this look.", [] { return i18n::tr("none"); });
            return;
        }
        const std::string name = models::prettyName(nameOf(l.model));
        m.info("Look", "The model and its look.", [name, l] { return util::fmt("%s, Look %d", name.c_str(), l.index); });
        m.action("Spawn in This Look", "Spawn this model 3 m in front of you, in this look.", [l] { spawnInLook(l); });
        m.action("Become This Look", "Wear Their Look: you stay Jason or Lucia in this look. Become Them: you become "
                 "this model (Restore Original Character brings you back).", [l, name] {
            jobs::post(util::fmt("Changing model to %s", name.c_str()).c_str(), [l, name] { becomeModel(l.model, name, l.index); });
        });
        m.action("Remove Star", "Take this look out of Saved Character Looks.", [l] {
            toggleSavedLook(l.model, l.index);
            ui::pop();
        });
    };
}

void deleteSpawned(Ped p) {
    if (!game::exists(p) || p == game::me() || bodyguards::isBodyguard(p)) return;
    game::deleteEntity(p);
}

// Story character: spawn (or find) the persistent character, return its ped.
Ped characterPed(const Character& c) {
    Entity pc = PERSCHAR::_CREATE_PERSISTENT_CHARACTER(c.hash);
    if (!pc.valid() || !PERSCHAR::_IS_PERSISTENT_CHARACTER_VALID(pc)) return Ped{};
    Ped ped = PERSCHAR::_GET_PERSCHAR_PED_INDEX(pc);
    if (game::exists(ped)) return ped;
    PERSCHAR::_FORCE_SPAWN_PERSCHAR(pc);
    for (int i = 0; i < 60; ++i) {  // up to ~3 s
        ped = PERSCHAR::_GET_PERSCHAR_PED_INDEX(pc);
        if (game::exists(ped)) return ped;
        WAIT(50);
    }
    return Ped{};
}

// A model's English name: peds.txt's name= (the animals have one), else the model name made readable.
std::string label(const models::Model& m) {
    const size_t at = m.setup.find("name=");
    if (at != std::string::npos) {
        const size_t end = m.setup.find(';', at);
        return m.setup.substr(at + 5, end == std::string::npos ? std::string::npos : end - at - 5);
    }
    return models::prettyName(m.name);
}
void addModelItems(ui::Menu& menu, const std::vector<int>& idx, const std::string& filter) {
    auto& all = models::list(models::PEDS);
    std::string f = util::lower(filter);
    std::vector<uint64_t> seen;
    for (int i : idx) {
        const models::Model& m = all[size_t(i)];
        if (!shown(m)) continue;
        if (!f.empty() && util::lower(m.name).find(f) == std::string::npos && util::lower(label(m)).find(f) == std::string::npos &&
            util::lower(i18n::name("ped", m.name, label(m))).find(f) == std::string::npos)
            continue;
        if (std::find(seen.begin(), seen.end(), m.key) != seen.end()) continue;
        seen.push_back(m.key);
        uint64_t key = m.key;
        std::string pretty = i18n::name("ped", m.name, label(m));
        const char* st = m.state > 0 ? "accepted by the game" : m.state < 0 ? "REJECTED by this game build" : "not checked yet";
        const bool spawn = g_spawnHere;
        const std::string verb = i18n::tr(spawn ? "Spawn" : *wearlook::mode() == 0 ? "Wear the look of" : "Become");
        const std::string status = i18n::tr(st);
        menu.action(pretty, util::fmt("%s this ped. Model \"%s\", key 0x%016llX, %s.", verb.c_str(), m.name.c_str(), (unsigned long long)key, status.c_str()),
                    [key, pretty, spawn] { if (spawn) spawnBeside(key, pretty); else become(key, pretty); })
            .thing("ped", util::fmt("%016llX", (unsigned long long)key));
        if (m.state < 0) menu.na();
    }
}

void search(int menuId) {
    ui::textInput("Search peds (part of a model name):", ui::get(menuId).filter, [menuId](const std::string& s) {
        ui::get(menuId).filter = s;
        ui::refresh();
    });
}

}  // namespace

bool isLookSaved(uint64_t model, int index) {
    readSavedLooks();
    return std::find(g_savedLooks.begin(), g_savedLooks.end(), SavedLook{model, index}) != g_savedLooks.end();
}
void toggleSavedLook(uint64_t model, int index) {
    if (!model || index < 0) return;
    readSavedLooks();
    std::vector<SavedLook> next = g_savedLooks;
    const auto it = std::find(next.begin(), next.end(), SavedLook{model, index});
    const bool removing = it != next.end();
    if (removing) next.erase(it);
    else if (next.size() >= size_t(kMaxSavedLooks)) return util::notify("Saved Character Looks is full (%d): take a star off first", kMaxSavedLooks);
    else next.push_back(SavedLook{model, index});
    if (!writeSavedLooks(next)) return util::notify("Couldn't write saved_character_looks.ini");
    g_savedLooks.swap(next);
    util::notify(removing ? "Look %d taken out of Saved Character Looks" : "Look %d starred in Model Changer > Saved Character Looks", index);
    ui::refresh();
}

// 10 m, else the nearest living person within 40 m; not you or your hidden story character.
Ped clothingCandidate() {
    const Ped original = game::basePed();
    auto ok = [&](const Ped& p) { return p != original && !PED::IS_PED_DEAD_OR_DYING(p, TRUE) && PED::IS_PED_HUMAN(p); };
    for (const Ped& p : nearbyFacingFirst(10.f))
        if (ok(p)) return p;
    for (const Ped& p : game::nearbyPeds(40.f, 64))
        if (ok(p)) return p;
    return Ped{};
}

std::string nameOf(uint64_t key) {
    const models::Model* m = models::find(models::PEDS, key);
    return m ? i18n::name("ped", m->name, label(*m)) : util::fmt("0x%016llX", (unsigned long long)key);
}

// Outfits of the same ped: first the numbered siblings (x_00, x_01...), else the same character family
// (the first five name parts: a_m_m_aa_bigshot_* holds every "bigshot" outfit). Only accepted models.
bool outfitVariant(uint64_t key, int dir, uint64_t* out, std::string* outName) {
    const models::Model* cur = models::find(models::PEDS, key);
    if (!cur) return false;
    const std::string& n = cur->name;
    auto collect = [&](auto match) {
        std::vector<const models::Model*> v;
        for (const models::Model& m : models::list(models::PEDS))
            if (m.state >= 0 && match(m.name) && std::find_if(v.begin(), v.end(), [&](const models::Model* o) { return o->key == m.key; }) == v.end())
                v.push_back(&m);
        std::sort(v.begin(), v.end(), [](const models::Model* x, const models::Model* y) { return x->name < y->name; });
        return v;
    };
    size_t d = n.size();
    while (d > 0 && n[d - 1] >= '0' && n[d - 1] <= '9') --d;
    std::vector<const models::Model*> fam;
    if (d < n.size() && d > 0) {
        const std::string base = n.substr(0, d);
        fam = collect([&](const std::string& m) {
            if (m.size() <= base.size() || m.compare(0, base.size(), base) != 0) return false;
            for (size_t i = base.size(); i < m.size(); ++i) if (m[i] < '0' || m[i] > '9') return false;
            return true;
        });
    }
    if (fam.size() < 2) {
        size_t cut = 0;
        int parts = 0;
        for (size_t i = 0; i < n.size() && parts < 5; ++i) if (n[i] == '_') { ++parts; cut = i + 1; }
        if (parts == 5) {
            const std::string prefix = n.substr(0, cut);
            fam = collect([&](const std::string& m) { return m.compare(0, prefix.size(), prefix) == 0; });
        }
    }
    if (fam.size() < 2) return false;
    size_t i = 0;
    while (i < fam.size() && fam[i]->key != key) ++i;
    if (i == fam.size()) i = 0;
    const models::Model* pick = fam[(i + fam.size() + size_t(dir > 0 ? 1 : fam.size() - 1)) % fam.size()];
    *out = pick->key;
    if (outName) *outName = pick->name;
    return true;
}

int spawnerMenu() { return g_spawnMenu; }

// you face, your saved NPCs and looks); the model list it linked to is its Choose a Model page; the Ped Spawner is
// under Spawner (spawnerMenu()). The pages keep their ids, so their remembered values stay.
int buildMenu() {
    int id = ui::create("Model Changer", "ped_clothing");
    const int limits = ui::create("While You're a Model", "ped_model_limits");  // #41 and fighting as another ped (0.11.0)
    g_wearPage = ui::create("Wear Their Look", "ped_wear_look");                 // Jason or Lucia in another look (0.11.0)
    ui::get(g_wearPage).rebuild = [](ui::Menu& m) {
        m.info("Now", "Who your story character looks like. To the game you're still Jason or Lucia, so the story "
               "and your money stay yours.", [] { return wearlook::status(); });
        m.link("Pick a Character", g_changerMenu, "Choose a Model: pick anyone to wear their look (with Mode "
               "set to Wear Their Look).");
        m.action("Next Outfit", "The character's next look (each is a whole outfit, including ones the game only "
                 "uses in scenes).", [] { wearlook::nextLook(+1); })
            .val([] { return wearlook::model() ? util::fmt("%d", wearlook::look()) : std::string("-"); });
        m.action("Previous Outfit", "The character's previous look.", [] { wearlook::nextLook(-1); });
        m.toggle("Match Body", wearlook::match(), "A woman's look goes on Lucia and a man's on Jason, switching "
                 "characters first if needed, so nothing stretches. Off: whoever you are wears it.", [] { wearlook::saveSettings(); })
            .noSave();
        m.toggle("Keep It On", wearlook::keep(), "When the game redresses Jason or Lucia (cutscene, safe house, "
                 "respawn, loading a save), the look goes back on within a few seconds.", [] { wearlook::saveSettings(); })
            .noSave();
        m.action("Wear Again", "Put the look back on now, after the game took it off or a mission paused Keep It On.", [] { wearlook::again(); });
        m.action("Revert to Yourself", "Back to Jason's or Lucia's own look, exactly as before, with nothing of the "
                 "other look left on.", [] { wearlook::revert(); });
        m.info("Good to Know", "Jason and Lucia each keep their own look, even after loading a save. Revert before "
               "using the Wardrobe. Child or very large looks can still look off.");
    };
    // Peds: Enter spawns it beside you, Right becomes it (or wears its look, as Model Changer is set).
    favorites::addKind("ped", "Peds", "Your favorite peds and animals: Enter spawns one beside you, Right becomes it.",
                       [](ui::Menu& m, const std::string& id) {
        const uint64_t key = strtoull(id.c_str(), nullptr, 16);
        auto& all = models::list(models::PEDS);
        for (size_t i = 0; i < all.size(); ++i) {
            if (all[i].key != key) continue;
            const bool was = g_spawnHere, rej = g_showRejected;
            g_spawnHere = true;
            g_showRejected = true;  // a favorite stays listed (grayed if the game rejects it)
            const size_t before = m.items.size();
            addModelItems(m, std::vector<int>{int(i)}, "");
            g_spawnHere = was;
            g_showRejected = rej;
            if (m.items.size() != before + 1) return false;
            const std::string pretty = m.items.back().label;
            m.right([key, pretty] { become(key, pretty); }, "Become");
            return true;
        }
        return false;
    });
    int changer = ui::create("Choose a Model", "model_changer");
    g_changerMenu = changer;
    g_spawnMenu = ui::create("Ped Spawner", "ped_spawner");
    g_catMenu = ui::create("Category", "ped_category");
    g_searchMenu = ui::create("Search Peds", "ped_search");
    search::addSource("Peds", [](ui::Menu& m, const std::string& q) {
        const bool was = g_spawnHere;
        g_spawnHere = true;  // each row keeps it (spawn, not become)
        std::vector<int> all(models::list(models::PEDS).size());
        for (size_t i = 0; i < all.size(); ++i) all[i] = int(i);
        addModelItems(m, all, q);
        g_spawnHere = was;
    }, [](const std::string& q) {
        g_spawnHere = true;
        ui::get(g_searchMenu).filter = q;
        ui::push(g_searchMenu);
    });
    g_charMenu = ui::create("Story Characters", "story_characters");
    g_animalMenu = ui::create("Animals", "ped_animals");
    g_animalCtlMenu = ui::create("Animal Controls", "animal_controls");
    buildSavedNpcs();
    buildSavedLooks();

    ui::get(id)
        .info("Current Model", "The model you're playing as.", [] { return nameOf(game::modelOf(game::me())); })
        .list("Mode", wearlook::mode(), {"Wear Their Look", "Become Them"},
              "Wear Their Look (recommended): you stay Jason or Lucia, so missions, the phone, shops and saving keep "
              "working. Become Them: you play their model, for free roam only.",
              [] { wearlook::saveSettings(); ui::refresh(); })
        .noSave()  // kept in wear_look.ini
        .markNew("0.11.0")
        .link("Wear Their Look", g_wearPage, "The look you wear as Jason or Lucia: whose, which outfit, keep it on, "
              "or go back to your own.")
        .markNew("0.11.0")
        .action("Restore Original Character", "Back to your own story character exactly as you were: from a model, "
                "an NPC you took over, or a look. Works after a restart or a reload too.", [] { restoreOriginal(); })  // also takes a worn look off (wearlook::takeOff, 0.11.0)
        .link("Restore Character (Failsafe)", failsafe::buildMenu(), "Last resort when Jason or Lucia won't come "
              "back (invisible, no head or body): puts back the restore point KastCity saved this session.")
        .markNew("0.12.0")
        .link("Choose a Model", changer, "Become any ped the game accepts: story characters, police, gangs, animals and more, by "
              "category or by name.")
        .link("Story Characters", g_charMenu, "Jason, Lucia and the other persistent story characters: spawn them or become them.")
        .action("Play as Nearest NPC", "Take over the person you face (within 10 m, else the nearest) and play as "
                "them in their own clothes. Not story characters, guards or animals.", [] {
            bool mission = false;
            const Ped p = nearestPlayable(&mission);
            if (!p.valid()) return util::notify(mission ? "Everyone near you is part of a story scene: use Copy Nearest NPC to become one"
                                                        : "Nobody on foot within 10 m to play as");
            playAs(p);
        })
        .action("Copy Nearest NPC", "Become a copy of the person you face: their model and clothes. Works on anyone, "
                "story scene cast too; they stay put.", [] {
            if (g_copying) return util::notify("Still copying: a moment");
            const Ped p = nearestPerson();
            if (!p.valid()) return util::notify("Nobody within 10 m to copy");
            g_copying = true;
            if (!jobs::post("Copying an NPC", [p] { wardrobe::becomeCopyOf(p); g_copying = false; ui::refresh(); }))
                g_copying = false;
        })
        .link("Saved NPCs", g_savedNpcsMenu, util::fmt("Save the person you face with their exact outfit, then spawn "
              "or become them any time. %d slots, kept between sessions.", wardrobe::savedNpcSlots()))
        .val([] { return util::fmt("%d / %d", savedNpcCount(), wardrobe::savedNpcSlots()); })
        .link("Saved Character Looks", g_savedLooksMenu, util::fmt("Looks you starred in Character Looks: spawn that "
              "model in that look, or become it. Up to %d, kept between sessions.", kMaxSavedLooks))
        .val([] { readSavedLooks(); return util::fmt("%zu", g_savedLooks.size()); })
        .link("While You're a Model", limits, "What works while you play another ped, and how to get back: Phone "
              "Guard, your character's fighting style, a Restore key.")
        .val([] { return game::transformed() ? i18n::tr("story on hold") : std::string("-"); })
        .markNew("0.11.0");
    ui::get(limits)
        .info("Story", "The real Jason or Lucia is hidden while you're another ped, so the swap, your partner, "
              "missions and shops don't work, and phone Contacts crash the game.",
              [] { return game::transformed() ? i18n::tr("story on hold") : std::string("-"); })
        .toggle("Phone Guard", &g_phoneGuard, "When the phone comes up while you're another ped, you go back to your "
                "story character before Contacts can crash the game.")
        .rememberUnder("ped_clothing")  // where it was first (0.11.0 builds before this page)
        .markNew("0.11.0")
        .toggle("Fight Like Your Character", asplayer::enabled(), "The ped you become gets your fighting style, your "
                "side, your health and your weapons. Off: it stays as the game made it.")
        .markNew("0.11.0")
        .toggle("Copy Flags", asplayer::copyFlags(), "Also copies the ped flags that still differ from your "
                "character. Off by default (they're undocumented). Try it if a model can't do something you can.")
        .exp()
        .markNew("0.11.0")
        .action("Check", "Compares the ped you play with your story character and writes the differences to "
                "ViceHook.log (\"as player check\"). Send that line with a report.",
                [] { util::notify("%s", asplayer::compare().c_str()); })
        .markNew("0.11.0")
        .action("Restore Character Key", "A key for Restore Original Character. Press this, then a key, or hold one "
                "pad button and press another. Esc: no key. Right clears it.",
                [] { settingsm::rebindHotkey(ui::Hotkey::RestoreCharacter); })
        .val([] { return settingsm::hotkeyValue(ui::Hotkey::RestoreCharacter); })
        .right([] { settingsm::clearHotkey(ui::Hotkey::RestoreCharacter); }, "Clear Hotkey")
        .markNew("0.11.0");

    auto fillCategories = [](ui::Menu& m, bool spawn) {
        m.link("Search All Peds", g_searchMenu, spawn ? "Find a ped by name and spawn it." : "Find a ped model by name.", [spawn] {
             g_spawnHere = spawn;
         });
        auto& cats = models::categories(models::PEDS);
        auto& all = models::list(models::PEDS);
        bool animalsListed = false;
        for (size_t c = 0; c < cats.size(); ++c) {
            int n = 0;
            for (int i : cats[c].items) n += shown(all[size_t(i)]) ? 1 : 0;
            if (n == 0) continue;
            if (isAnimalCategory(cats[c].name)) {  // one Animals row: by class and habitat on its own page
                if (animalsListed) continue;
                animalsListed = true;
                int total = 0;
                for (size_t d = 0; d < cats.size(); ++d)
                    if (isAnimalCategory(cats[d].name))
                        for (int i : cats[d].items) total += shown(all[size_t(i)]) ? 1 : 0;
                m.link("Animals", g_animalMenu, util::fmt(i18n::tr(spawn ? "%d animals by class and habitat (land, "
                                                                           "water, sky). Select one to spawn it."
                                                                         : "%d animals by class and habitat (land, "
                                                                           "water, sky). Select one to become it.").c_str(), total),
                       [spawn] { g_spawnHere = spawn; })
                    .val([total] { return util::fmt("%d", total); });
                continue;
            }
            int ci = int(c);
            m.link(i18n::name("category", cats[c].name, cats[c].name), g_catMenu,
                   util::fmt(spawn ? "%d peds. Select one to spawn it in front of you." : "%d models.", n), [ci, spawn] {
                 g_cat = ci;
                 g_spawnHere = spawn;
                 ui::get(g_catMenu).filter.clear();
             })
                .saveAs(cats[c].name)
                .val([n] { return util::fmt("%d", n); });
        }
        m.toggle("Show Rejected Models", &g_showRejected, "Also list names the game rejected (they can't be used).", [] { ui::refresh(); })
            .info("Models Checked", "Every name is checked against the running game in the background; rejected ones are hidden.",
                  [] { return util::fmt("%d accepted / %d checked / %zu listed", models::accepted(models::PEDS), models::checked(models::PEDS),
                                        models::list(models::PEDS).size()); });
    };

    ui::get(g_spawnMenu).rebuild = [fillCategories](ui::Menu& m) {
        m.toggle("Despawn Previous", &g_despawnPrev, "Delete the last ped this spawner made when you spawn the next one.")
            .link("Clothing", wardrobe::pedClothingMenu(),
                  "Dress the ped you spawned last: any piece from the catalog, take things off, or put their clothes "
                  "back.",
                  [] { pruneSpawned(); if (game::exists(g_last)) { npc::select(g_last); wardrobe::pedClothingFor(g_last, ""); } })
            .action("Delete Last Spawned", "Remove the last ped this spawner made.", [] {
                pruneSpawned();
                if (!game::exists(g_last)) return util::notify("Nothing to delete");
                const std::string name = g_lastName;
                deleteSpawned(g_last);
                pruneSpawned();
                util::notify("Deleted %s", name.c_str());
            })
            .val([] {
                pruneSpawned();
                return game::exists(g_last) ? g_lastName : std::string();
            })
            .action("Delete All Spawned", "Remove every ped this spawner made that is still in the world.", [] {
                pruneSpawned();
                const int n = int(g_spawned.size());
                for (Ped p : g_spawned) deleteSpawned(p);
                g_spawned.clear();
                g_last = Ped{};
                util::notify(n ? "Deleted %d spawned peds" : "No spawned peds to delete", n);
            })
            .val([] {
                pruneSpawned();
                return g_spawned.empty() ? std::string() : util::fmt("%d", int(g_spawned.size()));
            })
            .action("Spawn by Model Name...",
                    "Type an internal model name (e.g. a_c_shark), or a 64-bit key (0x...).", [] {
                        ui::textInput("Model name or 0x key:", "", [](const std::string& typed) {
                            std::string s = util::trim(typed);
                            if (s.empty()) return;
                            bool hex = s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X');
                            spawnBeside(hex ? strtoull(s.c_str() + 2, nullptr, 16) : util::modelKey(s), s);
                        });
                    });
        fillCategories(m, true);
    };

    ui::get(changer).rebuild = [fillCategories](ui::Menu& m) {
        fillCategories(m, false);
    };
    ui::get(g_catMenu).rebuild = [](ui::Menu& m) {
        auto& cats = models::categories(models::PEDS);
        if (g_cat == -1) {  // several categories at once (an animal class or habitat)
            m.title = g_pickTitle;
            m.action(util::fmt("Search in %s", i18n::tr(m.title).c_str()), "Filter this category by name.", [] { search(ui::currentMenu()); });
            if (!m.filter.empty()) m.action("Clear Search", "Show the whole category.", [] { ui::get(ui::currentMenu()).filter.clear(); ui::refresh(); });
            addModelItems(m, g_pick, m.filter);
            return;
        }
        if (g_cat < 0 || g_cat >= int(cats.size())) return;
        m.title = i18n::name("category", cats[size_t(g_cat)].name, cats[size_t(g_cat)].name);
        m.action(util::fmt("Search in %s", i18n::tr(m.title).c_str()), "Filter this category by name.", [] { search(ui::currentMenu()); });
        if (!m.filter.empty()) m.action("Clear Search", "Show the whole category.", [] { ui::get(ui::currentMenu()).filter.clear(); ui::refresh(); });
        addModelItems(m, cats[size_t(g_cat)].items, m.filter);
    };
    // Animals: by class, by habitat, all of them, and the controls for playing as one.
    ui::get(g_animalMenu).rebuild = [](ui::Menu& m) {
        auto& cats = models::categories(models::PEDS);
        auto& all = models::list(models::PEDS);
        auto collect = [&](int field, const std::string& want) {  // field 1 class, 2 habitat; "" every animal
            std::vector<int> v;
            for (const models::Category& c : cats)
                if (isAnimalCategory(c.name) && (want.empty() || part(c.name, field) == want))
                    for (int i : c.items) v.push_back(i);
            std::sort(v.begin(), v.end(), [&](int a, int b) { return label(all[size_t(a)]) < label(all[size_t(b)]); });
            return v;
        };
        auto row = [&](const std::string& title, int field, const std::string& want, const char* desc) {
            const std::vector<int> v = collect(field, want);
            int n = 0;
            for (int i : v) n += shown(all[size_t(i)]) ? 1 : 0;
            if (!n) return;
            const std::string shownTitle = i18n::name("category", title.c_str(), title);
            m.link(shownTitle, g_catMenu, util::fmt(i18n::tr(desc).c_str(), n), [v, shownTitle] {
                 g_cat = -1;
                 g_pick = v;
                 g_pickTitle = shownTitle;
                 ui::get(g_catMenu).filter.clear();
             })
                .val([n] { return util::fmt("%d", n); });
        };
        static const char* const kClasses[] = {"Mammals", "Birds", "Reptiles", "Fish", "Amphibians", "Crustaceans & Insects"};
        for (const char* c : kClasses) row(c, 1, c, "%d animals.");
        row("Land", 2, "Land", "%d animals that live on land.");
        row("Water", 2, "Water", "%d animals that live in the water: become one in the water.");
        row("Sky", 2, "Sky", "%d birds and bats that fly.");
        row("All Animals", 0, "", "%d animals, A to Z.");
        m.link("Animal Controls", g_animalCtlMenu, i18n::tr("Attack, jump, call and fly when you're an animal: keys, pad and buttons."));
    };
    ui::get(g_animalCtlMenu).rebuild = [](ui::Menu& m) { animals::rows(m); };
    ui::get(g_searchMenu).rebuild = [](ui::Menu& m) {
        m.action("Search...", "Type part of a model name, e.g. \"police\" or \"shark\".", [] { search(g_searchMenu); })
            .val([] { return ui::get(g_searchMenu).filter.empty() ? i18n::tr("(type)") : "\"" + ui::get(g_searchMenu).filter + "\""; });
        if (ui::get(g_searchMenu).filter.empty()) return;
        std::vector<int> all(models::list(models::PEDS).size());
        for (size_t i = 0; i < all.size(); ++i) all[i] = int(i);
        addModelItems(m, all, m.filter);
    };

    ui::Menu& ch = ui::get(g_charMenu);
    for (const Character& c : kCharacters) {
        const Character cc = c;
        const std::string nm = charName(c);
        ch.action(util::fmt("Spawn %s", nm.c_str()), "Spawn this story character next to you (only while the game has the character loaded).", [cc, nm] {
              jobs::post(util::fmt("Spawning %s", nm.c_str()).c_str(), [cc, nm] {
                  Ped p = characterPed(cc);
                  if (!game::exists(p)) return util::notify("%s isn't available at this point of the story", nm.c_str());
                  game::teleport(p, game::offset(game::me(), 0.f, 2.5f, 0.f));
                  util::notify("%s is here", nm.c_str());
              });
          }).exp();
        const bool isLead = c.hash == 0x072B3FF4u || c.hash == 0xD058819Fu;
        if (isLead) {  // 0.13.1 (#177): the character swap, whatever the Mode
            const int want = c.hash == 0x072B3FF4u ? 1 : 0;
            ch.action(util::fmt("Become %s", nm.c_str()), util::fmt(i18n::tr("Play as %s: the character swap, where you stand "
                      "(from a model or an NPC, back to your story character first). A save keeps whoever you play.").c_str(), nm.c_str()), [want, nm] {
                  jobs::post(util::fmt("Becoming %s", nm.c_str()).c_str(), [want] { becomeLead(want); });
              });
            continue;
        }
        ch.action(util::fmt("Become %s", nm.c_str()), "Use this character as Model Changer is set: wear their look "
                  "as Jason or Lucia, or become their model.", [cc, nm] {
              jobs::post(util::fmt("Becoming %s", nm.c_str()).c_str(), [cc, nm] {
                  Ped p = characterPed(cc);
                  uint64_t key = game::exists(p) ? game::modelOf(p) : 0;
                  if (!key) return util::notify("%s isn't available at this point of the story", nm.c_str());
                  becomeModel(key, nm, 0);
              });
          }).exp();
    }

    return id;
}

// UI fiber, every frame: the Restore Original Character hotkey, and four times a second the limits notice and Phone
// Guard (four natives while you're a model, none while you're yourself), skipped while a job runs.
void tick(double now) {
    if (ui::hotkeyPressed(ui::Hotkey::RestoreCharacter)) restoreOriginal();
    static double next = 0;
    if (now < next || jobs::busy()) return;
    next = now + 0.25;
    const bool model = game::transformed();
    limitsNotice(model);
    phoneGuardPoll(model);
}

void spawnKey(uint64_t key, const std::string& label) { spawnBeside(key, label); }
void becomeKey(uint64_t key, const std::string& label) { become(key, label); }

void spawnNamed(const std::string& nameOrKey) {
    std::string s = util::trim(nameOrKey);
    if (s.empty()) return;
    const bool hex = s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X');
    spawnBeside(hex ? strtoull(s.c_str() + 2, nullptr, 16) : util::modelKey(s), s);
}

}  // namespace peds

// === KastCity Unit: animals ===
namespace animals {
namespace {
bool g_on = true;            // Animal Controls (settings.ini animal_controls)
bool g_loaded = false;
Ped g_ped;                   // by the whole handle: its first half is the same for every ped in this build
uint64_t g_model = 0;
bool g_animal = false, g_bird = false, g_water = false, g_dog = false;
int g_size = 1;              // 0 small, 1 medium, 2 large: damage and hop
std::string g_name;          // the model's name (crm_dog_boxer_m_00)
std::string g_label;         // and what the menu calls it (Boxer (Male))
double g_nextLook = 0;
// attack: a pounce (g_pounceUntil), then the bite (g_attackUntil, the game's attack task for its clip)
Ped g_target;
double g_attackUntil = 0, g_attackFrom = 0, g_pounceUntil = 0;
bool g_hit = false;
int g_pounceFrames = 0;
float g_pounceSpeed = 0.f;
Vector3 g_biteAt{};
// call: the bark / warn task, cleared at g_callUntil
double g_callUntil = 0;
Vector3 g_callAt{};
// held still: no movement of its own
double g_lastInput = 0, g_stageAt = 0, g_nextBlock = 0;
int g_stage = 0;  // 0 still or yours, 1 tasks cleared, 2 cleared at once
Ped g_blocked;  // the ped whose reactions KastCity blocked
int g_driftLogged = 0;  // 1 cleared, 2 cleared at once: logged once each per animal
// jump
double g_jumpCheck = 0;
int g_hopFrames = 0;
bool g_hopLogged = false;
// flight
bool g_flying = false, g_landing = false;
double g_nextFly = 0, g_flyFrom = 0;
// pad edges
WORD g_padPrev = 0;

void loadPrefs() {
    if (g_loaded) return;
    g_loaded = true;
    util::Ini ini;
    ini.load(util::dataDir() + L"settings.ini");
    g_on = ini.geti("animal_controls", 1) != 0;
}
void savePrefs() {
    util::Ini ini;
    ini.load(util::dataDir() + L"settings.ini");
    ini.seti("animal_controls", g_on ? 1 : 0);
    ini.save(util::dataDir() + L"settings.ini", nullptr);
}

bool has(const std::string& s, const char* w) { return s.find(w) != std::string::npos; }
float toRad(float v) { return game::rotIsDegrees() ? v * 0.01745329252f : v; }
constexpr WORD kPadA = 0x1000, kPadB = 0x2000, kPadX = 0x4000, kPadLeftThumb = 0x0040;  // XINPUT_GAMEPAD_* bits

// What the ped you control is, read again when it changes.
void look(const Ped& me) {
    const uint64_t m = game::modelOf(me);
    if (me == g_ped && m == g_model) return;
    g_ped = me;
    g_model = m;
    const models::Model* mm = models::find(models::PEDS, m);
    g_name = mm ? util::lower(mm->name) : std::string();
    g_label = peds::nameOf(m);
    g_animal = ENTITY::GET_IS_ANIMAL(me) != FALSE || g_name.rfind("cr", 0) == 0 || g_name.rfind("a_c_", 0) == 0;
    g_bird = g_animal && (ENTITY::_GET_IS_BIRD(me) != FALSE || g_name.rfind("crb_", 0) == 0 || has(g_name, "parrot") || has(g_name, "goose") ||
                          has(g_name, "_bat_") || has(g_name, "fly_blow"));
    if (has(g_name, "chicken") || has(g_name, "dodo") || has(g_name, "peafowl") || has(g_name, "turkey")) g_bird = false;  // they don't fly
    g_water = g_animal && (g_name.rfind("crf_", 0) == 0 || has(g_name, "whale") || has(g_name, "dolphin") || has(g_name, "manatee"));
    g_dog = has(g_name, "_dog_");
    static const char* const kLarge[] = {"bear", "panther", "tiger", "alligator", "crocodile", "caiman", "shark", "boar", "cattle",
                                         "horse", "whale", "manatee", "dolphin", "bobcat"};
    static const char* const kSmall[] = {"rat", "mouse", "squirrel", "frog", "toad", "crab", "crawfish", "lobster", "fly_", "tarantula",
                                         "chihuahua", "maltese", "yorkshire", "rabbit", "finch", "sparrow", "chickadee", "robin"};
    g_size = 1;
    for (const char* w : kLarge) if (has(g_name, w)) g_size = 2;
    for (const char* w : kSmall) if (has(g_name, w)) g_size = 0;
    g_flying = g_landing = false;
    g_attackUntil = g_pounceUntil = g_callUntil = 0;
    g_pounceFrames = 0;
    g_stage = 0;
    g_driftLogged = 0;
    g_nextBlock = 0;
}

// The ped to attack or call at: in front of you within `reach`, else the nearest within half of it.
Ped pickTarget(const Ped& me, float reach) {
    const Vector3 at = game::coords(me);
    const float h = game::heading(me);
    const float fx = -std::sin(h), fy = std::cos(h);
    Ped best;
    float bestScore = 1e9f;
    for (const Ped& p : game::nearbyPeds(reach, 32)) {
        if (p == me || !game::exists(p) || PED::IS_PED_DEAD_OR_DYING(p, TRUE)) continue;
        const Vector3 o = game::coords(p);
        const float dx = o.x - at.x, dy = o.y - at.y, d = std::sqrt(dx * dx + dy * dy + (o.z - at.z) * (o.z - at.z));
        if (d > reach) continue;
        const float facing = d > 0.01f ? (dx * fx + dy * fy) / std::sqrt(dx * dx + dy * dy + 1e-6f) : 1.f;
        if (facing < 0.2f && d > reach * 0.5f) continue;
        const float score = d * (facing > 0.5f ? 1.f : 2.f);
        if (score < bestScore) bestScore = score, best = p;
    }
    return best;
}
float reachOf() { return g_size == 2 ? 3.2f : g_size == 1 ? 2.4f : 1.4f; }
float pounceOf() { return reachOf() + (g_size == 2 ? 4.f : g_size == 1 ? 3.5f : 1.6f); }  // how far it leaps from
int damageOf() { return g_size == 2 ? 90 : g_size == 1 ? 45 : 10; }
float headingTo(Vector3 a, Vector3 b) { return std::atan2(-(b.x - a.x), b.y - a.y); }  // radians, GTA VI's unit
float flatDist(Vector3 a, Vector3 b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y)); }
float hspeed(const Ped& me) {
    const Vector3 v = vh::invoke<Vector3>(0x95BE623A0D24F67Eull, me, FALSE);  // GET_ENTITY_SPEED_VECTOR
    return std::sqrt(v.x * v.x + v.y * v.y);
}
// A key or stick that moves you (W A S D, the left stick): while one is held, nothing of KastCity's moves the animal.
bool moving() {
    if (!ui::textInputActive())
        for (int k : {'W', 'A', 'S', 'D'})
            if (ui::keyDown(k)) return true;
    util::Pad pad;
    return util::padState(&pad) && (std::abs(int(pad.lx)) > 8000 || std::abs(int(pad.ly)) > 8000);
}
uint32_t weaponOf(const std::string& n) {
    if (has(n, "alligator") || has(n, "crocodile") || has(n, "caiman")) return util::joaat("weapon_alligator");
    if (has(n, "bear")) return util::joaat("weapon_bear");
    if (has(n, "panther") || has(n, "bobcat") || has(n, "tiger")) return util::joaat("weapon_cougar");
    if (has(n, "horse")) return util::joaat("weapon_horse");
    if (has(n, "shark")) return util::joaat("weapon_shark");
    if (has(n, "snake")) return util::joaat("weapon_snake");
    return util::joaat("weapon_animal");
}

void hit(const Ped& me) {
    if (g_hit || !game::exists(g_target)) return;
    if (game::dist(game::coords(me), game::coords(g_target)) > reachOf()) return;
    g_hit = true;
    PED::APPLY_DAMAGE_TO_PED(g_target, damageOf(), 0, me, FALSE, weaponOf(g_name));
    AUDIO::PLAY_PAIN(g_target, 1, 0.f, FALSE, FALSE);
    // knocked back, away from the animal (a big one knocks a ped over)
    const Vector3 a = game::coords(me), b = game::coords(g_target);
    const float l = std::max(0.1f, flatDist(a, b)), f = g_size == 2 ? 40.f : g_size == 1 ? 18.f : 4.f;
    ENTITY::APPLY_FORCE_TO_ENTITY(g_target, 1, game::vec((b.x - a.x) / l * f, (b.y - a.y) / l * f, f * 0.25f), game::vec(0, 0, 0), 0, FALSE,
                                  TRUE, TRUE, FALSE, TRUE);
    util::log("animal: %s hit %s for %d", g_name.c_str(), peds::nameOf(game::modelOf(g_target)).c_str(), damageOf());
}

void moveInput(float* fwd, float* up, bool* fast) {
    *fwd = *up = 0.f;
    *fast = false;
    if (!ui::isOpen() && !ui::textInputActive()) {
        *fwd += (ui::keyDown('W') ? 1.f : 0.f) - (ui::keyDown('S') ? 1.f : 0.f);
        *up += (ui::keyDown(VK_SPACE) ? 1.f : 0.f) - (ui::keyDown(VK_CONTROL) ? 1.f : 0.f);
        *fast = ui::keyDown(VK_SHIFT);
    }
    util::Pad pad;
    if (util::padState(&pad)) {
        const float ly = float(pad.ly) / 32767.f;
        if (std::fabs(ly) > 0.2f) *fwd += ly;
        *up += float(pad.rightTrigger) / 255.f - float(pad.leftTrigger) / 255.f;
        *fast = *fast || (pad.buttons & kPadLeftThumb);
    }
    *fwd = std::max(-1.f, std::min(1.f, *fwd));
    *up = std::max(-1.f, std::min(1.f, *up));
}

void flyStep(const Ped& me, double now) {
    if (now < g_nextFly) return;
    g_nextFly = now + 0.3;
    float fwd, up;
    bool fast;
    moveInput(&fwd, &up, &fast);
    const Vector3 at = game::coords(me);
    if (g_landing) {
        float gz = at.z - 30.f;
        game::groundZ(at, &gz);
        if (!ENTITY::IS_ENTITY_IN_AIR(me) || at.z - gz < 0.8f || now - g_flyFrom > 8.0) {
            g_flying = g_landing = false;
            TASK::CLEAR_PED_TASKS(me, FALSE, FALSE);
            util::log("animal: %s landed", g_name.c_str());
            return;
        }
        const Vector3 cam = CAM::GET_GAMEPLAY_CAM_ROT(2);
        const float yaw = toRad(cam.z);
        TASK::TASK_FLY_TO_COORD(me, 1.f, game::vec(at.x - std::sin(yaw) * 4.f, at.y + std::cos(yaw) * 4.f, gz), TRUE, FALSE);
        return;
    }
    const Vector3 cam = CAM::GET_GAMEPLAY_CAM_ROT(2);
    const float yaw = toRad(cam.z), pitch = toRad(cam.x);
    const float ahead = fwd > 0.05f ? 30.f * fwd : 3.f;  // no stick: hold position, a little ahead
    Vector3 to = game::vec(at.x - std::sin(yaw) * std::cos(pitch) * ahead, at.y + std::cos(yaw) * std::cos(pitch) * ahead,
                           at.z + (fwd > 0.05f ? std::sin(pitch) * ahead : 0.f) + up * 10.f);
    float gz = 0.f;
    if (game::groundZ(to, &gz) && to.z < gz + 2.f) to.z = gz + 2.f;  // never into the ground while flying
    TASK::TASK_FLY_TO_COORD(me, fast ? 3.f : 2.f, to, FALSE, FALSE);
    // A bird that hasn't left the ground a second after taking off: the game won't fly it.
    if (now - g_flyFrom > 1.2 && now - g_flyFrom < 1.6 && !ENTITY::IS_ENTITY_IN_AIR(me)) {
        util::log("animal: %s didn't take off (TASK_FLY_TO_COORD ignored)", g_name.c_str());
        util::notify(i18n::tr("The game won't fly this bird: Player > Noclip moves it through the air instead").c_str());
        g_flying = false;
        TASK::CLEAR_PED_TASKS(me, FALSE, FALSE);
    }
}
}  // namespace

bool controlling() {
    const Ped me = game::me();
    if (!game::exists(me)) return false;
    look(me);
    return g_animal;
}

// The bite itself, in reach: the animal's own attack clip (the game's charge task, kept short) and the hit.
void bite(const Ped& me, double now) {
    g_pounceUntil = 0;
    g_pounceFrames = 0;
    g_biteAt = game::coords(me);
    g_attackFrom = now;
    g_attackUntil = now + 0.7;
    ENTITY::SET_ENTITY_HEADING(me, headingTo(g_biteAt, game::coords(g_target)));
    TASK::TASK_COMBAT_ANIMAL_CHARGE_PED(me, g_target, 0, TRUE);
    hit(me);
}

void attack() {
    const Ped me = game::me();
    if (!controlling()) return;
    if (g_flying || g_attackUntil > 0 || g_pounceUntil > 0) return;
    if (g_callUntil > 0) { g_callUntil = 0; TASK::CLEAR_PED_TASKS(me, FALSE, FALSE); }
    Ped t = pickTarget(me, pounceOf());
    if (!game::exists(t)) {
        AUDIO::PLAY_PAIN(me, 2, 0.f, FALSE, FALSE);  // a snap at the air
        util::log("animal: %s attacks: nobody within %.1f m in front", g_name.c_str(), pounceOf());
        return;
    }
    g_target = t;
    g_hit = false;
    const double now = util::now();
    const Vector3 at = game::coords(me), to = game::coords(t);
    const float d = flatDist(at, to);
    util::log("animal: %s attacks %s at %.1f m (%s)", g_name.c_str(), peds::nameOf(game::modelOf(t)).c_str(), d,
              d <= reachOf() ? "bite" : "pounce");
    if (d <= reachOf()) return bite(me, now);
    // A pounce: up 3 m/s (about 0.6 s in the air) and across fast enough to land just short of the ped.
    ENTITY::SET_ENTITY_HEADING(me, headingTo(at, to));
    g_pounceSpeed = std::max(3.f, std::min(13.f, (d - reachOf() * 0.6f) / 0.6f));
    g_pounceFrames = 3;
    g_attackFrom = now;
    g_pounceUntil = now + 0.85;
}

void jump() {
    const Ped me = game::me();
    if (!controlling() || g_flying) return;
    if (g_bird) return takeOff();
    if (ENTITY::IS_ENTITY_IN_AIR(me) || PED::IS_PED_SWIMMING(me)) return;
    TASK::TASK_JUMP(me, TRUE);
    g_jumpCheck = util::now() + 0.2;
}

void sound() {
    const Ped me = game::me();
    if (!controlling()) return;
    if (g_attackUntil > 0 || g_pounceUntil > 0) return;
    Ped t = pickTarget(me, 25.f);
    g_callAt = game::coords(me);
    if (g_dog) TASK::TASK_BARK(me, game::exists(t) ? t : me, FALSE), g_callUntil = util::now() + 1.2;
    else if (game::exists(t)) TASK::TASK_COMBAT_ANIMAL_WARN(me, t, 1500), g_callUntil = util::now() + 1.6;
    else AUDIO::PLAY_PAIN(me, 1, 0.f, FALSE, FALSE);
    util::log("animal: %s calls (%s)", g_name.c_str(), g_dog ? "bark" : game::exists(t) ? "warn" : "cry");
}

void takeOff() {
    const Ped me = game::me();
    if (!controlling()) return;
    if (!g_bird) return util::notify(i18n::tr("Only birds fly").c_str());
    if (g_flying) {  // in the air: land
        g_landing = true;
        g_nextFly = 0;
        return;
    }
    g_flying = true;
    g_landing = false;
    g_flyFrom = util::now();
    g_nextFly = 0;
    const Vector3 at = game::coords(me);
    const float h = game::heading(me);
    TASK::TASK_FLY_TO_COORD(me, 2.f, game::vec(at.x - std::sin(h) * 8.f, at.y + std::cos(h) * 8.f, at.z + 12.f), FALSE, FALSE);
    util::log("animal: %s takes off", g_name.c_str());
}

// Worker fiber, right after the model change: its animal weapon, and a word about water.
void becameAnimal(const Ped& me) {
    loadPrefs();
    g_ped = Ped{};
    if (!controlling()) return;
    const uint32_t w = weaponOf(g_name);
    alignas(16) uint64_t cur[2] = {};
    vh::invoke<uint64_t>(0x465FE2ABC5781BB4ull, me, cur, 0, FALSE);  // GET_CURRENT_PED_WEAPON(ped, Hash*, int, bool)
    bool got = WEAPON::HAS_PED_GOT_WEAPON(me, w, 0, FALSE) != FALSE;
    std::string why;
    if (!got) {
        vspawn::giveItem(me, w, 1, &why);
        for (int i = 0; i < 30 && !got; ++i) {
            WAIT(0);
            got = WEAPON::HAS_PED_GOT_WEAPON(me, w, 0, FALSE) != FALSE;
        }
    }
    if (got) WEAPON::SET_CURRENT_PED_WEAPON(me, w, TRUE, 0, FALSE, FALSE, 0);
    util::log("animal: became %s (bird %d, water %d, size %d): weapon in paws %08X, its animal weapon %08X %s%s%s", g_name.c_str(), g_bird, g_water,
              g_size, uint32_t(cur[0]), w, got ? "equipped" : "not given", why.empty() ? "" : ": ", why.c_str());
    if (g_water && !ENTITY::IS_ENTITY_IN_WATER(me))
        util::notify(i18n::tr("%s lives in the water: it can't get along on land. Become it in the water, or teleport it to the sea").c_str(),
                     g_label.c_str());
    else if (g_on)
        util::notify(i18n::tr(g_bird ? "Animal controls: R attack, Space take off / land, E call. Pad: B, A, X. In the air: W forward, Space / Ctrl up and down"
                                     : "Animal controls: R attack, Space jump, E call. Pad: B attack, A jump, X call").c_str());
}

void tick(double now) {
    loadPrefs();
    const Ped me = game::me();
    if (!g_on || !game::exists(me)) return;
    if (now >= g_nextLook) {
        g_nextLook = now + 0.5;
        look(me);
    } else if (me != g_ped) {
        look(me);
    }
    if (!g_animal) {
        g_padPrev = 0;
        if (g_blocked == me) PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(me, FALSE);  // a human model on the same ped
        g_blocked = Ped{};
        return;
    }
    // keys and pad, on their press (not with the menu open)
    bool att = false, jmp = false, snd = false;
    if (!ui::isOpen() && !ui::textInputActive()) {
        att = ui::keyPressed('R');
        jmp = ui::keyPressed(VK_SPACE);
        snd = ui::keyPressed('E');
        if (g_flying && ui::keyPressed('X')) takeOff();
    }
    util::Pad pad;
    if (util::padState(&pad)) {
        const WORD down = WORD(pad.buttons & ~g_padPrev);
        g_padPrev = pad.buttons;
        if (!ui::isOpen()) {
            if (g_flying && (down & kPadB)) takeOff();  // B lands in the air
            else att = att || (down & kPadB);
            jmp = jmp || (down & kPadA);
            snd = snd || (down & kPadX);
        }
    }
    const bool input = moving();
    const bool busy = g_attackUntil > 0 || g_pounceUntil > 0 || g_callUntil > 0 || g_hopFrames > 0 || g_jumpCheck > 0 || g_flying;
    if (input || busy) g_lastInput = now;
    if (now >= g_nextBlock) {  // its own reactions (fleeing a shot, a car) don't move it: as for any player
        g_nextBlock = now + 1.0;
        PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(me, TRUE);
        g_blocked = me;
    }
    if (att) attack();
    if (jmp && !g_flying && g_pounceUntil == 0 && g_attackUntil == 0) jump();
    if (snd) sound();
    // the pounce: three frames to leave the ground toward the ped, then the bite when it's in reach
    if (g_pounceUntil > 0) {
        const Vector3 at = game::coords(me);
        if (!game::exists(g_target)) {
            g_pounceUntil = 0;
            g_pounceFrames = 0;
        } else if (g_pounceFrames > 0) {
            const bool first = g_pounceFrames == 3;
            --g_pounceFrames;
            const float h = headingTo(at, game::coords(g_target));
            const Vector3 v = vh::invoke<Vector3>(0x95BE623A0D24F67Eull, me, FALSE);  // GET_ENTITY_SPEED_VECTOR
            ENTITY::SET_ENTITY_HEADING(me, h);
            ENTITY::SET_ENTITY_VELOCITY(me, game::vec(-std::sin(h) * g_pounceSpeed, std::cos(h) * g_pounceSpeed, first || v.z < 0.5f ? 3.f : v.z));
        } else {
            const float d = flatDist(at, game::coords(g_target));
            if (d <= reachOf() || (now >= g_pounceUntil && d <= reachOf() + 0.8f)) {
                bite(me, now);
            } else if (now >= g_pounceUntil) {
                g_pounceUntil = 0;
                util::log("animal: %s missed (%.1f m short)", g_name.c_str(), d - reachOf());
            }
        }
    }
    // the bite: the game's attack task, only for its clip; ended when it's done, when you move, or when it starts
    // chasing the ped (the AI would run after it)
    if (g_attackUntil > 0) {
        hit(me);
        const float moved = flatDist(game::coords(me), g_biteAt);
        if (now >= g_attackUntil || !game::exists(g_target) || (input && now - g_attackFrom > 0.15) || moved > 1.2f) {
            if (moved > 1.2f && !input) util::log("animal: %s started chasing after the bite: attack ended", g_name.c_str());
            g_attackUntil = 0;
            TASK::CLEAR_PED_TASKS(me, FALSE, FALSE);
        }
    }
    // a call: the bark / warn task ends on time, when you move, or when it walks the animal toward the ped
    if (g_callUntil > 0 && (now >= g_callUntil || input || flatDist(game::coords(me), g_callAt) > 0.8f)) {
        g_callUntil = 0;
        TASK::CLEAR_PED_TASKS(me, FALSE, FALSE);
    }
    // held still: moving on the ground with no key or stick held (and nothing of KastCity's running) for 0.6 s
    const float sp = hspeed(me);
    if (input || sp < 0.6f) {
        g_stage = 0;
    } else if (!busy && now - g_lastInput > 0.6 && sp > 1.0f && !ENTITY::IS_ENTITY_IN_AIR(me) && !PED::IS_PED_RAGDOLL(me) &&
               !PED::IS_PED_JUMPING(me)) {
        if (g_stage == 0) {
            TASK::CLEAR_PED_TASKS(me, FALSE, FALSE);
            g_stage = 1;
            g_stageAt = now;
            if (!(g_driftLogged & 1)) util::log("animal: %s moved on its own (%.1f m/s, no input): tasks cleared", g_name.c_str(), sp);
            g_driftLogged |= 1;
        } else if (now - g_stageAt > 0.6 && !(g_water && PED::IS_PED_SWIMMING(me))) {
            TASK::CLEAR_PED_TASKS_IMMEDIATELY(me, FALSE, FALSE);
            g_stage = 2;
            g_stageAt = now;
            if (!(g_driftLogged & 2)) util::log("animal: %s kept moving (%.1f m/s): tasks cleared at once", g_name.c_str(), sp);
            g_driftLogged |= 2;
        }
    }
    // a jump the game didn't do: a hop
    if (g_jumpCheck > 0 && now >= g_jumpCheck) {
        g_jumpCheck = 0;
        if (!ENTITY::IS_ENTITY_IN_AIR(me) && !PED::IS_PED_JUMPING(me)) {
            g_hopFrames = 3;
            if (!g_hopLogged) util::log("animal: %s has no jump of its own: a hop instead", g_name.c_str());
            g_hopLogged = true;
        }
    }
    if (g_hopFrames > 0) {
        --g_hopFrames;
        const Vector3 v = vh::invoke<Vector3>(0x95BE623A0D24F67Eull, me, FALSE);  // GET_ENTITY_SPEED_VECTOR
        const float upV = g_size == 2 ? 4.5f : g_size == 1 ? 5.0f : 3.5f;
        ENTITY::SET_ENTITY_VELOCITY(me, game::vec(v.x * 1.1f, v.y * 1.1f, upV));
    }
    if (g_flying) flyStep(me, now);
}

bool on() { loadPrefs(); return g_on; }

void rows(ui::Menu& m) {
    loadPrefs();
    m.toggle(i18n::tr("Animal Controls"), &g_on,
             i18n::tr("As an animal: R / B attacks, Space / A jumps or takes off, E / X barks or growls. Flying: W "
                      "forward, Space / Ctrl or the triggers climb and dive, Shift for speed."),
             [] { savePrefs(); })
        .saveAs("Animal Controls")
        .exp()
        .info(i18n::tr("You Are"), i18n::tr("The animal you're playing as, and what it can do."), [] {
            if (!controlling()) return i18n::tr("not an animal");
            return g_label + (g_bird ? " (" + i18n::tr("flies") + ")" : g_water ? " (" + i18n::tr("swims") + ")" : "");
        })
        .action(i18n::tr("Attack"), i18n::tr("Lunge at the ped in front of you and bite, claw or ram it (R / pad B)."), [] {
            if (!controlling()) return util::notify(i18n::tr("Become an animal in Model Changer first").c_str());
            attack();
        })
        .exp()
        .action(i18n::tr("Jump"), i18n::tr("Jump, or hop for an animal that has no jump of its own (Space / pad A). A bird takes off."), [] {
            if (!controlling()) return util::notify(i18n::tr("Become an animal in Model Changer first").c_str());
            jump();
        })
        .exp()
        .action(i18n::tr("Call"), i18n::tr("Bark, growl, hiss or cry at the nearest ped (E / pad X)."), [] {
            if (!controlling()) return util::notify(i18n::tr("Become an animal in Model Changer first").c_str());
            sound();
        })
        .exp()
        .action(i18n::tr("Take Off / Land"), i18n::tr("Birds: into the air, or back down to the ground (Space / pad A; X / pad B lands)."), [] {
            if (!controlling()) return util::notify(i18n::tr("Become an animal in Model Changer first").c_str());
            takeOff();
        })
        .exp();
}
}  // namespace animals

// === KastCity Unit: bodyguards ===
namespace bodyguards {
namespace {
using engine::Handle;
using engine::Vec3;
namespace ent = engine::entity;
namespace pd = engine::ped;
namespace wd = engine::world;
namespace cb = engine::combat;

constexpr int kMax = 7;  // one per formation slot; the game's group took 12 in a test, so this is our limit
constexpr float kCatchUp = 30.f, kThreatRadius = 70.f;
constexpr float kLineClear = 0.9f, kStep = 2.2f;  // you within 0.9 m of a guard's shot: it steps 2.2 m aside
constexpr int kTurnsToBanish = 3;                  // turned on you this often in 30 s: sent away

// Stand and shoot: no flee decision, no cover, no charge, no chase, no backing off, no flinching.
// The security models use the game's GUARD combat profiles, which can be overwhelmed and have a 30%
// last-man flee: that was the "more cops arrive and they run" decision.
const cb::Style& standAndFight() {
    static const cb::Style s = [] {
        using F = cb::Flag;
        using V = cb::Float;
        cb::Style st;
        st.ability = cb::Ability::Professional;
        st.movement = cb::Movement::Stationary;  // shoot from where they stand
        st.range = cb::Range::VeryFar;           // people spraying from down the street still get shot
        st.targetLoss = cb::TargetLoss::NeverLoseTarget;
        st.on = {F::AlwaysFight, F::DisableFleeFromCombat, F::DisableBulletReactions, F::DisableEntryReactions,
                 F::DisablePinnedDown, F::DisableReactToBuddyShot, F::DisableSeekDueToLineOfSight,
                 F::CanFightArmedPedsWhenNotArmed, F::UseVehicle, F::LeaveVehicles, F::DoDrivebys, F::CanShootFromBoat,
                 F::UseSweptSphereFriendlyBlockingDetection};  // no firing through you
        st.off = {F::AlwaysFlee, F::CanBeOverwhelmed, F::CanCharge, F::CanChaseTargetOnFoot, F::CanCommandeerVehicles,
                  F::CanInvestigate, F::FleeIfVehicleDamaged, F::FleeWhilstInVehicle, F::MaintainMinDistanceToTarget,
                  F::OpenCombatWhenDefensiveAreaIsReached, F::PermitChargeBeyondDefensiveArea,
                  F::QuitWhenTargetFleesInteractionFight, F::SwitchToAdvanceIfCantFindCover, F::UseCover,
                  F::FleeIfAnyPassengerDamagedByTarget, F::WaitToFleeUntilSiege, F::WaitToFleeUntilBreach,
                  F::AllowFleeAsAmbientBoatOwner, F::FleeIfAmbientAndInDifferentInteriorThanTarget,
                  F::IntimidatedWhenDisarmed,
                  F::CanArrest, F::CanExecuteTarget};  // the police and guard profiles' arrest moves
        st.floats = {{V::ChanceOfLastManFleeFromCombat, 0.f}, {V::BulletReactionChance, 0.f},
                     {V::StumbleOnShotAtChance, 0.f}, {V::DisarmWhenShotChance, 0.f},
                     {V::MinimumDistanceToTarget, 0.f}, {V::PinnedDownHeavilySuppressedAmount, -1.f},
                     {V::PinnedDownModeratelySuppressedAmount, -1.f}, {V::StartStandAndFireDistance, 250.f},
                     {V::MaxShootingDistance, 100.f}, {V::TriggerChargeTimeFar, 100000.f},
                     {V::TriggerChargeTimeNear, 100000.f}};
        return st;
    }();
    return s;
}

struct Preset { const char* label; const char* models[3]; };
const Preset kPresets[] = {
    {"Private Security", {"s_m_x_aa_privatesecurityhighend_00", "s_m_x_aa_privatesecurityhigh_00", nullptr}},
    {"Elite Coast Guard", {"s_m_x_aa_elitecoastguardheavy_00", "s_m_x_aa_elitecoastguardlight_00", "s_m_x_aa_elitecoastguard_00"}},
    {"Penthouse Security", {"g_m_m_penthouse_security_00", "g_m_m_penthouse_security_01", nullptr}},
    {"Bouncers", {"s_m_m_aa_bouncerhigh_00", "s_m_x_aa_bouncerlow_00", nullptr}},
    {"Guardia", {"g_m_m_guardia_grd_00", "g_m_m_guardia_00", "g_f_m_guardia_00"}},
    {"Hitman", {"cs_the_hitman", "cs_hitman", nullptr}},
    {"Valentina's Bodyguard", {"cs_valentinabodyguard", nullptr, nullptr}},
    {"Female Security", {"s_f_x_aa_privatesecurityhighend_00", "s_f_x_di_privatesecurity_00", "s_f_x_aa_securityguard_00"}},
};
const char* const kHealthNames[] = {"Normal", "Tough (2x)", "Tank (4x)", "Invincible"};
// Formation slots around the leader: x right, y forward (metres).
const float kSlots[kMax][2] = {{-1.4f, -1.2f}, {1.4f, -1.2f}, {-2.4f, -2.6f}, {2.4f, -2.6f}, {0.f, -3.0f}, {-3.4f, -0.2f}, {3.4f, -0.2f}};
Vec3 slotOffset(int slot) { return Vec3{kSlots[slot % kMax][0], kSlots[slot % kMax][1], 0.f}; }

struct Guard {
    Handle ped;
    std::string name;
    Handle target;              // who it was told to fight
    double deadAt = 0, seatSince = 0, exitSince = 0;
    double taskedAt = 0;        // when we last gave it a follow or combat task
    double stuckSince = 0;      // following, far from you and not moving
    double leashAt = 0;         // last time we put them back in their slot
    float lastDist = 0;         // distance to you last tick, to catch a guard bolting away
    Handle ride;                // the vehicle it rides in with you
    int followPace = 0;         // the pace of its follow task (1 walk, 2 run, 3 sprint), 0: none
    bool regrouping = false;    // in a fight, running back to its slot because you moved off
    bool stepping = false;      // in a fight, stepping out of the line that runs through you
    Vec3 stepOff;               // where to, in your frame
    double stepUntil = 0, stepAt = 0;
    double hurtYouAt = 0;       // the tick it hurt you
    int fightingYou = 0;        // ticks in a row the game said it was fighting you
    std::vector<double> turns;  // when it turned on you, the last 30 s
    bool banished = false;      // turned on you too often: removed after this tick
    int firingAtYou = 0;        // ticks in a row it fired with you in front of it and no foe there
};
std::vector<Guard> g_guards;

// Everyone the squad is fighting. A ped becomes a foe by fighting or hurting you or a guard, or by being
// shot at by you; it stays one until dead, gone, out of range, or calm for kForget seconds.
struct Foe {
    Handle ped;
    double seen = 0;
    bool ordered = false;  // Attack Aimed Target: everyone's priority until it's dead
};
std::vector<Foe> g_foes;
constexpr double kForget = 8.0;
int g_preset = 0, g_weapon = 1, g_health = 1, g_count = 2;  // weapon: a weapon-set index, or the last entry for none
bool g_defend = true, g_assist = true, g_rideAlong = true, g_keepUp = true, g_hold = false;
Handle g_leader;
double g_nextThink = 0, g_nextRegroup = 0, g_nextRegister = 0;
bool g_loaded = false, g_dirty = false;  // dirty: the guard list changed, refresh the open menu (UI fiber)
int g_pending = 0;  // hires queued on the worker fiber, not created yet
bool g_trace = false;     // lab bg trace on: what each guard does in a fight, in ViceHook.log every 2 s
double g_nextTrace = 0;

// The game's police relationship group (GTA V's name, the same hash in this game). A ped made in it is a police
// model, and a police model can't be a bodyguard (research/bodyguards/POLICE.md): the game won't let it fight
// police, and when the police come for you it goes after you, whatever group, law flags or combat profile it is
// given. KastCity doesn't hire or recruit one.
uint32_t copSide() {
    static const uint32_t h = util::joaat("COP");
    return h;
}

std::string ref(const Handle& e) { return util::fmt("%016llX:%016llX", (unsigned long long)e.a, (unsigned long long)e.b); }

void save() {
    g_dirty = true;
    std::string v;
    for (const Guard& g : g_guards) v += (v.empty() ? "" : ",") + ref(g.ped);
    util::Ini ini;
    ini.load(util::dataDir() + L"state.ini");
    ini.set("bodyguards", v);
    ini.save(util::dataDir() + L"state.ini", "# KastCity runtime state (used to recover after a hot reload)\n");
}

bool isGuard(const Handle& e) {
    for (const Guard& g : g_guards) if (g.ped == e) return true;
    return false;
}

int alive() {
    int n = 0;
    for (const Guard& g : g_guards) n += g.deadAt == 0 ? 1 : 0;
    return n;
}

Vec3 slotPos(const Handle& around, int slot) {
    const Vec3 o = slotOffset(slot);
    Vec3 p = ent::offset(around, o.x, o.y, 0.f);
    float z;
    if (wd::groundZ(p, &z) && std::fabs(z - p.z) < 2.5f) p.z = z;  // not a roof above you
    return p;
}

int maxHealth() { return g_health == 2 ? 800 : g_health == 1 ? 400 : 200; }

// No fear. They ignore the game's fear and shock events and run only our tasks: follow, or fight;
// the watchdog spots threats for them.
void harden(const Handle& p) {
    pd::ignoreEvents(p);
    pd::setAim(p, 100, 400);
    cb::apply(p, standAndFight());
    pd::resistKnockdown(p);
}

// Bullets must not knock an invincible guard around. Re-applied every tick: a burst of fire clears it.
void brace(const Handle& p) {
    pd::ignoreEvents(p);
    const bool god = g_health == 3;
    ent::setInvincible(p, god);
    pd::setRagdoll(p, !god);
}

// What makes a ped ours rather than the game's, re-applied every couple of seconds (game scripts reset peds):
//  * no law role. Police, SWAT, coast guard and security models carry law flags from their model, and with them
//    the game's law system runs the ped over our tasks: it won't fight for you, and it goes after you when you're
//    wanted or commit a crime near it. Cleared, it's a plain armed ped like a gang member;
//  * on your side, and kept there: the game puts a ped back in its model's own group (COP, SECURITY ...) now and
//    then, so that becomes your group too;
//  * nobody on your side can hurt it: you hitting it (a punch, a stray shot, your car) or a guard's crossfire used
//    to set it, and the rest of the squad with it, against you. Now there is nothing to answer.
// side 0: no player ped this frame, leave the sides alone.
void makeOurs(const Handle& p, uint32_t side) {
    pd::stripLaw(p);
    if (!side) return;
    pd::setSide(p, side);
    pd::setHomeSide(p, side);
    ent::shieldFrom(p, side);
}

// Everything that makes a ped one of yours. No waits: callable from either fiber.
void enlist(const Handle& p, bool arm) {
    ent::keep(p);
    const Handle m = wd::player();
    makeOurs(p, pd::side(m));
    // The player's ped group. The game takes it away during a wanted chase (and won't make the player the
    // leader of a new one); guards then follow on our own task until it's back.
    const Handle group = pd::groupOf(m);
    if (!g_hold && group.valid()) {
        pd::joinGroup(p, group);
        // The game's own "catch up to the leader" teleport is the pop that looks like a respawn.
        pd::setGroupTeleport(p, group, false);
    }
    harden(p);
    ent::setHealth(p, maxHealth());
    brace(p);
    // A ped created into gunfire is already fleeing by the time we get the handle. Drop that task
    // before the watchdog gives them a real one, or the first thing they do is run.
    pd::clearTasks(p, true);
    if (arm && g_weapon < pd::weaponSetCount()) pd::giveWeaponSet(p, g_weapon);
}

void applyHealth() {
    for (Guard& g : g_guards) {
        if (g.deadAt != 0 || !ent::exists(g.ped)) continue;
        ent::setHealth(g.ped, maxHealth());
        brace(g.ped);
    }
}

// The model to use for the n-th guard of a preset: its variants in turn, skipping ones the game rejects.
uint64_t presetModel(int preset, int n, std::string* name) {
    const Preset& pr = kPresets[preset];
    int count = 0;
    while (count < 3 && pr.models[count]) ++count;
    for (int k = 0; k < count; ++k) {
        const char* nm = pr.models[(n + k) % count];
        const uint64_t key = util::modelKey(nm);
        const models::Model* m = models::find(models::PEDS, key);
        if (m && m->state < 0) continue;
        *name = models::prettyName(nm);
        return key;
    }
    return 0;
}

int freeSeat(const Handle& v) {
    for (int s = 0; s < 8; ++s)
        if (engine::vehicle::seatFree(v, s)) return s;
    return -2;
}

bool seat(Guard& g, const Handle& v) {
    const int s = freeSeat(v);
    if (s < 0 || !pd::putInVehicle(g.ped, v, s)) return false;
    g.ride = v;
    return true;
}

void fight(Guard& g, const Handle& t, double now, bool clear) {
    // Clearing every tick, which a stuck flee flag used to do under heavy fire, snaps the ped to idle
    // and back: they stand in place and twitch. Clear only on a direct order.
    if (clear) pd::clearTasks(g.ped, true);
    g.target = t;
    g.followPace = 0;
    g.taskedAt = now;
    g.regrouping = false;
    pd::fight(g.ped, t);
    cb::apply(g.ped, standAndFight());  // the task loads the profile's own settings; put "stand here, never flee" back
}

// refresh: this ped is hostile right now, so the forget-timer starts over. A ped only "in combat" because
// our guards are shooting them is recorded once and then ages out, so a downed body doesn't pin the squad.
void markFoe(const Handle& p, double now, bool ordered = false, bool refresh = true) {
    for (Foe& f : g_foes)
        if (f.ped == p) {
            if (refresh) f.seen = now;
            f.ordered = f.ordered || ordered;
            return;
        }
    g_foes.push_back({p, now, ordered});
}

// Who is with you. Someone in your ped group (another script's bodyguards, a second copy of KastCity's squad) is
// never a foe. Someone in your relationship group (your story partner) is not one for shooting or for fighting
// a guard, only for actually fighting or hurting you or a guard. Asked only of peds about to be marked.
struct YourSide {
    Handle me, group;
    uint32_t side = 0;
    YourSide() : me(wd::player()), group(pd::groupOf(me)), side(pd::side(me)) {}
    bool inGroup(const Handle& p) const { return group.valid() && pd::inGroup(p, group); }
    bool with(const Handle& p) const { return (side != 0 && pd::side(p) == side) || inGroup(p); }
};

// You stand in the shot from `from` to `to`: within kLineClear of the line, between the two.
bool inLineOfFire(const Vec3& from, const Vec3& to, const Vec3& you) {
    const float dx = to.x - from.x, dy = to.y - from.y, len2 = dx * dx + dy * dy;
    if (len2 < 1.f) return false;
    const float t = ((you.x - from.x) * dx + (you.y - from.y) * dy) / len2;
    if (t <= 0.f || t >= 1.f) return false;
    const float px = from.x + dx * t - you.x, py = from.y + dy * t - you.y, pz = from.z + (to.z - from.z) * t - you.z;
    return px * px + py * py < kLineClear * kLineClear && std::fabs(pz) < 2.f;
}

// Step the guard kStep sideways off its line to `to`, away from you, and fight again from there. Given as a
// follow to an offset in your frame: the move the regroup already uses mid-fight.
void stepAside(Guard& g, const Handle& m, const Vec3& at, const Vec3& to, const Vec3& here, double now) {
    float dx = to.x - at.x, dy = to.y - at.y;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len < 0.5f) return;
    dx /= len, dy /= len;
    float nx = -dy, ny = dx;
    if ((here.x - at.x) * nx + (here.y - at.y) * ny > 0.f) nx = -nx, ny = -ny;  // the side you're not on
    const float wx = at.x + nx * kStep - here.x, wy = at.y + ny * kStep - here.y;
    const Vec3 r = ent::offset(m, 1.f, 0.f, 0.f), f = ent::offset(m, 0.f, 1.f, 0.f);
    g.stepOff = Vec3{wx * (r.x - here.x) + wy * (r.y - here.y), wx * (f.x - here.x) + wy * (f.y - here.y), 0.f};
    pd::follow(g.ped, m, g.stepOff, 3.f);
    g.stepping = true;
    g.regrouping = false;
    g.stepAt = g.taskedAt = now;
    g.stepUntil = now + 2.0;
}

// The game turned this guard on you: drop that fight and put it back on your side. False once it has turned
// kTurnsToBanish times in 30 s (a police or guard model the game keeps sending after you): it goes.
bool reclaim(Guard& g, const Handle& m, double now, const char* why) {
    g.turns.erase(std::remove_if(g.turns.begin(), g.turns.end(), [now](double t) { return now - t > 30.0; }), g.turns.end());
    g.turns.push_back(now);
    util::log("bodyguards: %s turned on you (%s; our target %s, side %08X, yours %08X): %s", g.name.c_str(), why,
              g.target.valid() ? ref(g.target).c_str() : "-",
              pd::side(g.ped), pd::side(m), int(g.turns.size()) >= kTurnsToBanish ? "sent away" : "put back on your side");
    if (int(g.turns.size()) >= kTurnsToBanish) return false;
    pd::clearTasks(g.ped, !pd::vehicleUsing(g.ped).valid());  // immediately throws it out of a vehicle
    pd::forgetTarget(g.ped, m);
    makeOurs(g.ped, pd::side(m));
    ent::clearDamage(g.ped);  // forget who hurt it, or it picks you again
    harden(g.ped);
    brace(g.ped);
    g.target = Handle{};
    g.followPace = 0;
    g.regrouping = g.stepping = false;
    g.taskedAt = 0;
    g.fightingYou = 0;
    return true;
}

// Group membership is kept for the game's own help (seat entry); following itself is our task, so it holds
// whether or not the game lets them in the group.
void regroup() {
    const Handle m = wd::player();
    const uint32_t side = pd::side(m);
    if (g_guards.empty()) return;
    const Handle group = pd::groupOf(m);
    for (Guard& g : g_guards) {
        if (g.deadAt != 0 || !ent::exists(g.ped)) continue;
        // Resetting combat style in the middle of a firefight restarts the shooting animation.
        if (g_foes.empty()) harden(g.ped);
        makeOurs(g.ped, side);
        // In a fight the group follow task cancels combat, so they only rejoin the group once it's over.
        if (g_hold || !group.valid() || !g_foes.empty()) continue;
        if (!pd::inGroup(g.ped, group)) pd::joinGroup(g.ped, group);
        pd::setGroupTeleport(g.ped, group, false);
    }
}

void loadSaved() {
    g_loaded = true;
    util::Ini ini;
    ini.load(util::dataDir() + L"state.ini");
    for (const std::string& s : util::split(ini.get("bodyguards"), ',')) {
        if (s.size() < 33 || s[16] != ':') continue;  // 34 with a P: a police guard saved by a 0.9.1 test build
        Handle p;
        p.a = strtoull(s.substr(0, 16).c_str(), nullptr, 16);
        p.b = strtoull(s.substr(17, 16).c_str(), nullptr, 16);
        if (!ent::exists(p) || ent::isDead(p) || p == wd::player() || isGuard(p)) continue;
        if (s.size() == 34) {  // a police model from a test build: not a guard any more
            ent::remove(p);
            continue;
        }
        Guard g;
        g.ped = p;
        g.name = models::prettyName(peds::nameOf(ent::model(p)));
        harden(p);
        makeOurs(p, pd::side(wd::player()));
        g_guards.push_back(g);
    }
    if (!g_guards.empty()) {
        util::log("bodyguards: %zu taken back after a reload", g_guards.size());
        regroup();
    }
    save();
}

// Update the foe list: anyone in combat with you or a guard, anyone who hurt you or a guard, and the ped
// you're shooting at; never anyone on your side (YourSide). Damage is only looked up when the game says you or a
// guard took some; which guard hurt you is noted for the loyalty check in think().
void scanFoes(double now) {
    const Handle m = wd::player();
    const YourSide yours;
    if (g_assist && wd::playerShooting()) {
        const Handle t = wd::aimedEntity();
        if (ent::isPed(t) && t != m && !isGuard(t) && !pd::isDown(t) && !yours.inGroup(t)) markFoe(t, now);
    }
    std::vector<Handle> side{m}, hurt;
    for (const Guard& g : g_guards)
        if (g.deadAt == 0) side.push_back(g.ped);
    for (const Handle& e : side)
        if (ent::damagedByAnyPed(e)) hurt.push_back(e);
    if (!hurt.empty() && hurt[0] == m)
        for (Guard& g : g_guards)
            if (g.deadAt == 0 && ent::damagedBy(m, g.ped)) g.hurtYouAt = now;
    if (g_defend) {
        for (const Handle& p : wd::nearbyPeds(kThreatRadius, 64)) {
            if (p == m || isGuard(p) || pd::isDown(p)) continue;
            // Hostile: fighting you, or the one who just hurt you or a guard. Shooting counts too, unless it's
            // someone on your side shooting at someone else. That refreshes the timer. Fighting a guard only
            // counts once, so guards shooting a corpse don't keep it.
            bool attacks = pd::inCombatWith(p, m);
            for (size_t i = 0; i < hurt.size() && !attacks; ++i) attacks = ent::damagedBy(hurt[i], p);
            if (attacks) {
                if (!yours.inGroup(p)) markFoe(p, now);
                continue;
            }
            bool fights = pd::isShooting(p);
            for (size_t i = 1; i < side.size() && !fights; ++i) fights = pd::inCombatWith(p, side[i]);
            if (fights && !yours.with(p)) markFoe(p, now, false, pd::isShooting(p));
        }
    }
    for (const Handle& e : hurt) ent::clearDamage(e);  // the flags stay set otherwise
    const Vec3 here = ent::position(m);
    g_foes.erase(std::remove_if(g_foes.begin(), g_foes.end(), [&](const Foe& f) {
        if (!ent::exists(f.ped) || pd::isDown(f.ped) || isGuard(f.ped)) return true;  // a recruited foe is one of yours now
        if (f.ordered) return false;
        return now - f.seen > kForget || engine::dist(ent::position(f.ped), here) > kThreatRadius * 1.5f;
    }), g_foes.end());
}

// Pace to follow at: yours, one step up when they've fallen behind.
int followPace(const Handle& m, float behind) {
    const float v = ent::speed(m);
    int pace = v < 2.2f ? 1 : v < 5.f ? 2 : 3;
    if (behind > 7.f) pace = std::min(3, pace + 1);
    return pace;
}

void think(double now) {
    const Handle m = wd::player();
    if (!ent::exists(m)) return;
    // A model change, a story switch, or the game dropping the group during a chase:
    // put the guards back with the current player ped.
    if (m != g_leader || now >= g_nextRegroup) {
        g_leader = m;
        g_nextRegroup = now + 2.0;
        regroup();
    }
    bool changed = false;
    for (size_t i = 0; i < g_guards.size();) {
        Guard& g = g_guards[i];
        if (!ent::exists(g.ped)) {
            g_guards.erase(g_guards.begin() + long(i));
            changed = true;
            continue;
        }
        if (g.deadAt == 0 && ent::isDead(g.ped)) {
            g.deadAt = now;
            g_dirty = true;
            util::notify("Bodyguard down (%d left)", alive());
        }
        if (g.deadAt != 0 && now - g.deadAt > 10.0) {  // leave the body a moment, then clean up
            Handle p = g.ped;
            ent::remove(p);
            g_guards.erase(g_guards.begin() + long(i));
            changed = true;
            continue;
        }
        ++i;
    }
    if (changed) save();
    if (g_guards.empty()) return;

    const Handle veh = wd::playerVehicle();
    const Vec3 here = ent::position(m);
    const bool grounded = !ent::inAir(m) && !pd::isFalling(m);  // no catching up mid-air
    scanFoes(now);
    const bool tell = now >= g_nextRegister;
    // Ordered targets first, then whoever is closest to you. Stable enough that the squad does not
    // reshuffle every shot. Each guard keeps one until that ped is down, then takes the next free one.
    struct Cand { Handle ped; bool ordered; float d; };
    std::vector<Cand> cands;
    for (const Foe& f : g_foes) {
        if (!ent::exists(f.ped) || pd::isDown(f.ped)) continue;
        cands.push_back({f.ped, f.ordered, engine::dist(ent::position(f.ped), here)});
    }
    std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) {
        if (a.ordered != b.ordered) return a.ordered;
        return a.d < b.d;
    });
    const auto isFoe = [&](const Handle& p) {
        for (const Cand& c : cands) if (c.ped == p) return true;
        return false;
    };
    std::vector<Handle> taken;
    int slot = 0;
    // lab bg trace on: what each guard does in a fight, as the game reports it, every 2 s.
    const bool trace = g_trace && !g_foes.empty() && now >= g_nextTrace;
    if (trace) {
        g_nextTrace = now + 2.0;
        std::string fs;
        for (const Foe& f : g_foes)
            fs += util::fmt(" %s(%08X%s)", ref(f.ped).c_str(), pd::side(f.ped), f.ordered ? ", ordered" : "");
        util::log("bg fight: you %s group %08X; foes:%s", ref(m).c_str(), pd::side(m), fs.c_str());
    }
    for (Guard& g : g_guards) {
        if (g.deadAt != 0) continue;
        if (trace && ent::exists(g.ped)) {
            const Handle cur = pd::currentTarget(g.ped);
            const char* whose = !cur.valid() ? "nobody" : cur == m ? "YOU" : cur == g.target ? "ours" : isGuard(cur) ? "a guard" : "another";
            util::log("bg fight:   %s %s: ours %s, game's %s (%s), firing %d, in that fight %d, sees it %d, group %08X home %08X%s%s",
                      g.name.c_str(), ref(g.ped).c_str(), g.target.valid() ? ref(g.target).c_str() : "-",
                      cur.valid() ? ref(cur).c_str() : "-", whose, pd::isShooting(g.ped) ? 1 : 0,
                      g.target.valid() && pd::inCombatWith(g.ped, g.target) ? 1 : 0,
                      g.target.valid() && pd::canSee(g.ped, g.target) ? 1 : 0, pd::side(g.ped), pd::homeSide(g.ped),
                      g.regrouping ? ", regrouping" : "", g.stepping ? ", stepping aside" : "");
        }
        const int mySlot = slot++;
        const Handle gv = pd::vehicleUsing(g.ped);
        const Vec3 at = ent::position(g.ped);
        brace(g.ped);

        // Loyal. It has turned on you if:
        //  * you are who it's after (its current target) and it's firing: what a police model's law response shows
        //    (in game its chase is not "combat" and its shots may miss, so nothing else fired). Firing, so a target
        //    reading that only means "the ped it follows" can never send a quiet guard away;
        //  * it's firing while facing you, and not at the foe we gave it;
        //  * with nobody of ours to shoot, the game says it's fighting you (twice running, so one odd reading does
        //    nothing) or it hurt you;
        //  * shooting one of our foes, it hurt you and the game says you're its fight.
        // A hit alone while it shoots one of our foes is a stray round: you're in its line of fire, and it steps
        // aside (below). A turned guard is put back on your side and forgets you.
        if (g.target.valid() && !isFoe(g.target)) g.target = Handle{};
        const bool fightingYou = pd::inCombatWith(g.ped, m);
        g.fightingYou = fightingYou ? g.fightingYou + 1 : 0;
        const bool hurtYou = g.hurtYouAt == now;
        const bool busy = g.target.valid();
        const bool firing = pd::isShooting(g.ped);
        const bool afterYou = firing && pd::currentTarget(g.ped) == m;
        // Firing with you in front of it and no foe there, twice running: a guard still firing at a foe that just went
        // down past you (seen in game) is not turning, the next tick it has a new foe or has stopped.
        bool youInFront = !afterYou && firing && engine::dist(at, here) < 60.f && pd::facing(g.ped, m, 15.f);
        for (size_t i = 0; i < cands.size() && youInFront; ++i) youInFront = !pd::facing(g.ped, cands[i].ped, 30.f);
        g.firingAtYou = youInFront ? g.firingAtYou + 1 : 0;
        const bool firingAtYou = g.firingAtYou >= 2;
        if (afterYou || firingAtYou || (busy ? (hurtYou && fightingYou) : (g.fightingYou >= 2 || hurtYou))) {
            const std::string why = util::fmt("after you %d, firing at you %d, fighting you %d, hurt you %d", afterYou ? 1 : 0,
                                              firingAtYou ? 1 : 0, fightingYou ? 1 : 0, hurtYou ? 1 : 0);
            if (!reclaim(g, m, now, why.c_str())) {
                g.banished = true;
                continue;
            }
            g.firingAtYou = 0;
        }

        // Ride with you: give the group AI a moment to walk in, then seat them.
        if (g_rideAlong && !g_hold && veh.valid()) {
            if (gv == veh) { g.seatSince = 0; g.ride = veh; }
            else if (!gv.valid()) {
                if (g.seatSince == 0) g.seatSince = now;
                if (now - g.seatSince > 2.5 && engine::dist(at, here) < 60.f && seat(g, veh)) g.seatSince = 0;
            }
        } else {
            g.seatSince = 0;
        }
        // Get out when you do.
        if (!veh.valid() && gv.valid() && gv == g.ride) {
            if (g.exitSince == 0) {
                g.exitSince = now;
                pd::leaveVehicle(g.ped);
            } else if (now - g.exitSince > 4.0 && grounded) {
                ent::teleport(g.ped, slotPos(m, mySlot));
                g.exitSince = 0;
                g.ride = Handle{};
            }
        } else if (!gv.valid()) {
            g.exitSince = 0;
            if (!veh.valid()) g.ride = Handle{};
        }

        // Tell them about new arrivals, but not every foe every tick: re-registering restarts their aim.
        if (tell)
            for (const Foe& f : g_foes) pd::registerTarget(g.ped, f.ped);

        // Fight. One combat task, kept until that target is down. Not while riding in your moving vehicle:
        // a combat task gets them out.
        const bool riding = veh.valid() && gv == veh && ent::speed(veh) > 3.f;
        if (!g_foes.empty()) {
            const Handle group = pd::groupOf(m);
            if (group.valid() && pd::inGroup(g.ped, group)) pd::leaveGroup(g.ped);
            // A defensive sphere makes them path around you. That path is the "running away".
            pd::clearDefensiveArea(g.ped);
        }
        // You moved off during a fight (they stand still while fighting). Run back to the slot, then fight
        // again from there. Not a teleport: that is what looked like respawning.
        const Vec3 off = slotOffset(mySlot);
        const float fromSlot = engine::dist2d(at, ent::offset(m, off.x, off.y, 0.f));
        const bool youMoving = ent::speed(m) > 1.5f;
        const bool onFootFight = !g_foes.empty() && !g_hold && !veh.valid() && !gv.valid();
        if (onFootFight && !g.regrouping && fromSlot > 7.f && now - g.taskedAt > 1.5) {
            pd::follow(g.ped, m, off, 3.f);
            g.regrouping = true;
            g.stepping = false;
            g.taskedAt = now;
        } else if (g.regrouping && (!onFootFight || (fromSlot < 3.f && !youMoving) || fromSlot < 1.5f)) {
            g.regrouping = false;
            g.target = Handle{};  // hand out a combat task below
            g.taskedAt = 0;
        }
        // You're in its line of fire (it stands still to shoot, and you may walk in front of it), or it just hit
        // you: a couple of steps aside, then it fights again from there.
        if (g.stepping && (!onFootFight || now >= g.stepUntil || engine::dist2d(at, ent::offset(m, g.stepOff.x, g.stepOff.y, 0.f)) < 0.8f)) {
            g.stepping = false;
            g.target = Handle{};
            g.taskedAt = 0;
        } else if (onFootFight && g.target.valid() && !g.regrouping && !g.stepping && now - g.stepAt > 2.5) {
            const Vec3 to = ent::position(g.target);
            if (hurtYou || inLineOfFire(at, to, here)) stepAside(g, m, at, to, here, now);
        }
        if (!riding && !cands.empty() && !g.regrouping && !g.stepping) {
            const auto takenAlready = [&](const Handle& p) {
                for (const Handle& u : taken) if (u == p) return true;
                return false;
            };
            Handle best;
            if (g.target.valid() && !takenAlready(g.target)) best = g.target;
            if (!best.valid()) {
                for (const Cand& c : cands)
                    if (!takenAlready(c.ped)) { best = c.ped; break; }
            }
            if (best.valid()) taken.push_back(best);
            // "In combat" reads 0 for guards that are shooting in this build, so this check is slow on purpose:
            // a fresh combat task restarts the aim.
            const bool cooled = now - g.taskedAt >= 6.0;
            const bool lost = !g.target.valid() || g.target != best;
            // Only nudge a guard who has gone quiet. Never clear: clearing under fire is the twitch.
            const bool quiet = cooled && best.valid() && best == g.target && !pd::isShooting(g.ped) &&
                               !pd::inCombatWith(g.ped, best);
            if (best.valid() && (lost || quiet)) fight(g, best, now, false);
        }

        if (g_foes.empty()) g.regrouping = g.stepping = false;
        // Keep Up: only once the fight is over (you teleported, or a guard got stuck far behind).
        if (g_keepUp && !g_hold && grounded && !gv.valid() && g_foes.empty()) {
            const float d = engine::dist(at, here);
            if (d > kCatchUp && now - g.leashAt > 4.0) {
                ent::teleport(g.ped, slotPos(m, mySlot));
                ent::setHeading(g.ped, ent::heading(m));
                g.leashAt = now;
                g.followPace = 0;
            }
        }

        // Follow when there is nobody to shoot. A guard keeping up with a sprint falls back, and
        // that must not reset the task every tick.
        if (gv.valid() || g.target.valid() || g.regrouping || g.stepping) g.followPace = 0;
        if (!g_hold && !g.target.valid() && !g.regrouping && !g.stepping && !veh.valid() && !gv.valid()) {
            const float d = engine::dist(at, here);
            const float gs = ent::speed(g.ped);
            const bool bolting = g.followPace == 0 && g.lastDist > 1.f && d > g.lastDist + 1.2f && gs > 3.f;
            const int pace = followPace(m, d);
            const bool stalled = d > 6.f && gs < 0.3f;
            if (!stalled) g.stuckSince = 0;
            else if (g.stuckSince == 0) g.stuckSince = now;
            const bool cooled = now - g.taskedAt > 1.0;
            const bool drifted = cooled && d > 4.5f && gs < 0.4f;
            const bool refresh = g.followPace == 0 || drifted || (bolting && cooled) ||
                                 (pace != g.followPace && cooled) || (g.stuckSince != 0 && now - g.stuckSince > 1.5);
            if (refresh) {
                if (bolting) pd::clearTasks(g.ped, true);
                pd::follow(g.ped, m, off, float(pace));
                g.followPace = pace;
                g.taskedAt = now;
                g.stuckSince = 0;
            }
        }
        g.lastDist = engine::dist(at, here);
    }
    if (tell) g_nextRegister = now + 2.0;
    // Sent away for turning on you again and again.
    bool sentAway = false;
    for (size_t i = 0; i < g_guards.size();) {
        if (!g_guards[i].banished) { ++i; continue; }
        Handle p = g_guards[i].ped;
        const std::string name = g_guards[i].name;
        if (ent::exists(p)) ent::remove(p);
        g_guards.erase(g_guards.begin() + long(i));
        util::notify("%s kept turning on you: sent away", name.c_str());
        sentAway = true;
    }
    if (sentAway) save();
}

void spawn(int n) {
    const int room = kMax - int(g_guards.size()) - g_pending;
    if (room <= 0) return util::notify(g_pending ? "Still hiring: wait a moment" : "You already have %d bodyguards (the most)", kMax);
    n = std::min(n, room);
    g_pending += n;
    const int preset = g_preset;
    jobs::post(n == 1 ? "Spawning a bodyguard" : "Spawning bodyguards", [n, preset] {
        int made = 0, police = 0;
        for (int i = 0; i < n; ++i) {
            --g_pending;
            if (int(g_guards.size()) >= kMax) continue;
            std::string name;
            const uint64_t key = presetModel(preset, int(g_guards.size()), &name);
            if (!key) {
                g_pending -= n - i - 1;
                return util::notify("This game build rejects the %s models", i18n::tr(kPresets[preset].label).c_str());
            }
            engine::assets::loadModel(key, 6000);
            const Handle m = wd::player();
            const Handle veh = wd::playerVehicle();
            const int slot = int(g_guards.size());
            const Vec3 pos = veh.valid() ? ent::offset(veh, (slot % 2 ? 3.f : -3.f), -1.f - float(slot), 0.f) : slotPos(m, slot);
            Handle p;
            const bool ok = engine::assets::createPed(key, pos, ent::heading(m), &p);
            engine::assets::releaseModel(key);
            if (!ok || !ent::exists(p)) {
                util::log("bodyguards: couldn't create %s", name.c_str());
                continue;
            }
            const uint32_t wasSide = pd::side(p), wasHome = pd::homeSide(p);
            if (wasSide == copSide() || wasHome == copSide()) {
                util::log("bodyguards: %s (%016llX) is a police model (group %08X): not hired", name.c_str(), (unsigned long long)key, wasSide);
                ent::remove(p);
                ++police;
                continue;
            }
            Guard g;
            g.ped = p;
            g.name = name;
            enlist(p, true);
            util::log("bodyguards: hired %s (%016llX): group %08X, home %08X -> group %08X, home %08X", name.c_str(),
                      (unsigned long long)key, wasSide, wasHome, pd::side(p), pd::homeSide(p));
            if (veh.valid() && g_rideAlong) seat(g, veh);
            g_guards.push_back(g);
            ++made;
        }
        save();
        if (made == 0 && police > 0) return util::notify("%s are police in this game: police can't be bodyguards", i18n::tr(kPresets[preset].label).c_str());
        if (made == 0) return util::notify("Couldn't spawn bodyguards (ViceHook.log)");
        util::notify(made == 1 ? "Bodyguard ready (%d with you)" : "%d bodyguards ready", made == 1 ? alive() : made);
    });
}
}  // namespace

bool isBodyguard(const engine::Handle& e) { return isGuard(e); }

void labTrace(bool on) {
    g_trace = on;
    g_nextTrace = 0;
    util::log("lab: bg trace %s", on ? "on: bg fight lines every 2 s in a fight" : "off");
}
void dismissAll() {
    for (Guard& g : g_guards) {
        Handle p = g.ped;
        if (ent::exists(p)) ent::remove(p);
    }
    g_guards.clear();
    g_foes.clear();
    save();
}

void spawnSquad(int n) { spawn(n); }

void logState() {
    const Handle m = wd::player();
    const Handle group = pd::groupOf(m);
    util::log("bg: me %s rel %08X group %s wanted %d foes %zu build %u%s", ref(m).c_str(), pd::side(m), ref(group).c_str(),
              wd::wantedLevel(), g_foes.size(), engine::build::id(), engine::build::known() ? "" : " (no table: using the newest)");
    for (const Foe& f : g_foes) {
        util::log("bg:   foe %s dist %.1f hp %d shoot %d ragdoll %d ordered %d seen %.1f s ago", ref(f.ped).c_str(),
                  engine::dist(ent::position(f.ped), ent::position(m)), ent::health(f.ped), pd::isShooting(f.ped) ? 1 : 0,
                  pd::isRagdoll(f.ped) ? 1 : 0, f.ordered ? 1 : 0, util::now() - f.seen);
    }
    for (const Guard& g : g_guards) {
        if (!ent::exists(g.ped)) continue;
        // The combat settings as the game holds them now: 1 1 0 0 0 and last-man 0 mean the stand-and-shoot style stuck.
        util::log("bg:   %s alwaysFight %d noFlee %d overwhelmed %d alwaysFlee %d cover %d lastMan %.2f move %d regroup %d",
                  ref(g.ped).c_str(), cb::flag(g.ped, cb::Flag::AlwaysFight), cb::flag(g.ped, cb::Flag::DisableFleeFromCombat),
                  cb::flag(g.ped, cb::Flag::CanBeOverwhelmed), cb::flag(g.ped, cb::Flag::AlwaysFlee), cb::flag(g.ped, cb::Flag::UseCover),
                  cb::value(g.ped, cb::Float::ChanceOfLastManFleeFromCombat), cb::movement(g.ped), g.regrouping ? 1 : 0);
        const double now = util::now();
        const int turned = int(std::count_if(g.turns.begin(), g.turns.end(), [now](double t) { return now - t <= 30.0; }));
        util::log("bg:   %s fighting you %d, turned on you %d times in 30 s, stepping aside %d, last hit you %.1f s ago",
                  ref(g.ped).c_str(), pd::inCombatWith(g.ped, m) ? 1 : 0, turned, g.stepping ? 1 : 0,
                  g.hurtYouAt > 0 ? now - g.hurtYouAt : -1.0);
        util::log("bg: %s %s pace %d flee %d dead %d member %d rel %08X relToMe %d dist %.1f hp %d veh %d combat %d target %s", g.name.c_str(),
                  ref(g.ped).c_str(), g.followPace, pd::isFleeing(g.ped) ? 1 : 0, ent::isDead(g.ped) ? 1 : 0,
                  pd::inGroup(g.ped, group) ? 1 : 0, pd::side(g.ped), pd::relationTo(g.ped, m),
                  engine::dist(ent::position(g.ped), ent::position(m)), ent::health(g.ped), pd::vehicleUsing(g.ped).valid() ? 1 : 0,
                  g.target.valid() && pd::inCombatWith(g.ped, g.target) ? 1 : 0, g.target.valid() ? ref(g.target).c_str() : "-");
    }
}

int buildMenu() {
    const int id = ui::create("Bodyguards", "bodyguards");
    const char* const* setNames = pd::weaponSetNames();
    std::vector<std::string> presets, weaponsL(setNames, setNames + pd::weaponSetCount()), health(kHealthNames, kHealthNames + 4);
    for (const Preset& p : kPresets) presets.push_back(p.label);
    weaponsL.push_back("Unarmed");

    ui::get(id).rebuild = [presets, weaponsL, health](ui::Menu& m) {
        m.list("Guard Type", &g_preset, presets, "Which guards you hire. No police: they'd turn on you when you're "
                                                 "wanted.")
            .list("Weapons", &g_weapon, weaponsL, "The game's weapon loadout each new guard carries.")
            .list("Toughness", &g_health, health, "Health of every guard, applied to the ones you have too.", [] { applyHealth(); })
            .integer("Squad Size", &g_count, 1, kMax, 1, "%d", "How many Spawn Squad hires.")
            .action("Spawn Squad", "Hire the squad above. They spawn in formation around you, or in your vehicle's free seats.",
                    [] { spawn(g_count); })
            .val([] { return util::fmt("%d / %d", alive(), kMax); })
            .action("Spawn One Bodyguard", "Hire a single guard.", [] { spawn(1); })
            .action("Recruit Aimed Ped", "Aim at a ped (not police), open the menu and press this within 20 s: they "
                                         "join you as a bodyguard.", [] {
                if (int(g_guards.size()) + g_pending >= kMax) return util::notify("You already have %d bodyguards", kMax);
                const Handle t = wd::recentAimedPed(20.0);
                if (!ent::isPed(t) || pd::isPlayer(t)) return util::notify("Aim at a ped first, then press this");
                if (isGuard(t)) return util::notify("That's already one of your bodyguards");
                Guard g;
                g.ped = t;
                g.name = models::prettyName(peds::nameOf(ent::model(t)));
                if (pd::side(t) == copSide() || pd::homeSide(t) == copSide())
                    return util::notify("Police can't be bodyguards: the game turns them on you when you're wanted");
                pd::clearTasks(t, false);
                enlist(t, true);
                g_guards.push_back(g);
                // Someone you (or your guards) were fighting: the squad stops, it's one of you now.
                g_foes.erase(std::remove_if(g_foes.begin(), g_foes.end(), [&](const Foe& f) { return f.ped == t; }), g_foes.end());
                save();
                util::notify("%s works for you now", g.name.c_str());
            })
            // ---- orders ----
            .action("Attack Aimed Target", "Aim at a ped, open the menu and press this within 20 s: every guard "
                                           "attacks it until it's dead.", [] {
                const Handle t = wd::recentAimedPed(20.0);
                if (!ent::isPed(t) || isGuard(t) || pd::isPlayer(t)) return util::notify("Aim at a ped first, then press this");
                const double now = util::now();
                markFoe(t, now, true);
                int n = 0;
                for (Guard& g : g_guards) if (g.deadAt == 0 && ent::exists(g.ped)) { fight(g, t, now, true); ++n; }
                util::notify(n ? "Guards attacking" : "You have no bodyguards");
            })
            .action("Follow Me", "Call off every fight and fall in behind you. They still defend you if attacked again.", [] {
                g_hold = false;
                g_foes.clear();
                for (Guard& g : g_guards) {
                    if (g.deadAt != 0 || !ent::exists(g.ped)) continue;
                    g.target = Handle{};
                    g.followPace = 0;
                    g.regrouping = false;
                    pd::clearTasks(g.ped, false);
                }
                regroup();
                ui::refresh();
            })
            .action("Hold Position", "They stay where they are and guard the spot until you say Follow Me.", [] {
                g_hold = true;
                for (Guard& g : g_guards) {
                    if (g.deadAt != 0 || !ent::exists(g.ped)) continue;
                    pd::leaveGroup(g.ped);
                    g.followPace = 0;
                    pd::standStill(g.ped);
                }
                ui::refresh();
            }).exp()
            .action("Bring Guards to Me", "Move every guard into formation around you.", [] {
                const Handle me = wd::player();
                int slot = 0;
                for (Guard& g : g_guards) {
                    if (g.deadAt != 0 || !ent::exists(g.ped)) continue;
                    if (pd::vehicleUsing(g.ped).valid()) { ++slot; continue; }
                    ent::teleport(g.ped, slotPos(me, slot++));
                    ent::setHeading(g.ped, ent::heading(me));
                }
            })
            .action("Dismiss All", "Send every bodyguard away (they're removed).", [] {
                const size_t n = g_guards.size();
                dismissAll();
                util::notify(n ? "Bodyguards dismissed" : "You have no bodyguards");
            })
            // ---- behaviour ----
            .toggle("Defend You", &g_defend, "The squad spreads out beside you and shoots anyone shooting at you or "
                                             "them.")
            .toggle("Back Up Your Shots", &g_assist, "Whoever you shoot at joins that same fight.")
            .toggle("Ride With You", &g_rideAlong, "Get in your vehicle's free seats, and out when you get out.")
            .toggle("Keep Up", &g_keepUp, "A guard left behind after you teleport is put back beside you once the shooting stops.")
            .info("Orders", "Hold Position or Follow Me.", [] { return i18n::tr(g_hold ? "Holding position" : "Following you"); });
        int n = 0;
        for (const Guard& g : g_guards) {
            if (!ent::exists(g.ped)) continue;
            const Handle p = g.ped;
            const bool dead = g.deadAt != 0;
            m.info(util::fmt("%d. %s", ++n, g.name.c_str()), "One of your bodyguards: health and distance.", [p, dead] {
                if (dead || !ent::exists(p) || ent::isDead(p)) return i18n::tr("Down");
                return util::fmt("HP %d  %.0f m", ent::health(p), engine::dist(ent::position(p), ent::position(wd::player())));
            });
        }
    };
    return id;
}

void tick(double now) {
    if (!g_loaded) {
        if (!wd::player().valid()) return;
        loadSaved();
    }
    if (g_dirty) {
        g_dirty = false;
        if (ui::isOpen()) ui::refresh();
    }
    if (g_guards.empty()) return;
    if (now < g_nextThink) return;
    g_nextThink = now + 0.25;
    think(now);
}

}  // namespace bodyguards

// === KastCity Unit: npc ===
namespace npc {
namespace {
bool g_scan = true, g_marker = true, g_lockTasks = true;
int g_radius = 40;
std::vector<Ped> g_list;
Ped g_sel;
double g_nextScan = 0;
int g_weaponSet = 0;
int g_scenario = 0;
int g_menuId = -1;
std::vector<std::pair<std::string, uint32_t>> g_scenarios;  // KastCity\scenarios.txt

int selIndex() {
    for (size_t i = 0; i < g_list.size(); ++i)
        if (g_list[i] == g_sel) return int(i);
    return -1;
}

void rescan() {
    g_list = game::nearbyPeds(float(g_radius), 64);
    if (game::exists(g_sel) && selIndex() < 0 && game::dist(game::coords(g_sel), game::coords(game::me())) < g_radius * 1.5f)
        g_list.insert(g_list.begin(), g_sel);  // keep the selection listed while it's near
}

void select(int dir) {
    rescan();
    if (g_list.empty()) { g_sel = Ped{}; return util::notify("No peds within %d m", g_radius); }
    int i = selIndex();
    i = i < 0 ? 0 : (i + dir + int(g_list.size())) % int(g_list.size());
    g_sel = g_list[size_t(i)];
}

}  // namespace
void select(const Ped& p) { g_sel = p; }
Ped selected() { return game::exists(g_sel) ? g_sel : Ped{}; }
namespace {
bool needSel() {
    if (game::exists(g_sel)) return true;
    g_sel = Ped{};
    util::notify("Select a ped first (Next Ped, or aim at one and use Select Aimed Ped)");
    return false;
}

void hold(Ped p) {
    if (!g_lockTasks) return;
    PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, TRUE);  // don't let ambient reactions cancel the task
    PED::SET_PED_KEEP_TASK(p, TRUE);
}

std::string selName() {
    if (!game::exists(g_sel)) return i18n::tr("none");
    return models::prettyName(peds::nameOf(game::modelOf(g_sel)));
}

void loadScenarios() {
    g_scenarios.clear();
    std::vector<std::string> lines = util::readLines(util::dataDir() + L"scenarios.txt");
    for (const std::string& l : addons::dataLines(2)) lines.push_back(l);
    for (const std::string& raw : lines) {
        std::string l = util::trim(raw);
        if (l.empty() || l[0] == '#') continue;
        // "Label|0xHASH" or "Label|scenario_name" or just "scenario_name"
        std::vector<std::string> p = util::split(l, '|');
        std::string label = util::trim(p[0]), v = util::trim(p.size() > 1 ? p[1] : p[0]);
        uint32_t h = (v.size() > 2 && v[0] == '0' && (v[1] == 'x' || v[1] == 'X')) ? uint32_t(strtoul(v.c_str(), nullptr, 16))
                                                                                   : util::joaat(v.c_str());
        g_scenarios.emplace_back(label, h);
    }
}

void swapAppearance(int dir) {
    if (!needSel()) return;
    uint64_t key = game::modelOf(g_sel), next = 0;
    std::string name;
    if (!peds::outfitVariant(key, dir, &next, &name))
        return util::notify("No other outfit variant of %s is known", peds::nameOf(key).c_str());
    Ped old = g_sel;
    std::string pretty = models::prettyName(name);
    jobs::post(util::fmt("Re-dressing as %s", pretty.c_str()).c_str(), [old, next, pretty] {
        if (!game::exists(old)) return;
        Vector3 pos = game::coords(old);
        float h = game::heading(old);
        Ped np;
        game::loadModel(next, 4000);
        bool ok = game::createPed(next, pos, h, &np);
        game::releaseModel(next);
        if (!ok) return util::notify("Couldn't create %s (ViceHook.log)", pretty.c_str());
        Ped o = old;
        game::deleteEntity(o);
        g_sel = np;
        util::notify("Now wearing %s", pretty.c_str());
    });
}
}  // namespace

void reset() {
    g_sel = Ped{};
    g_list.clear();
}

// Scenarios of addons came or went: refill the list on the open page.
void reloadScenarios() {
    loadScenarios();
    if (g_menuId < 0) return;
    for (ui::Item& it : ui::get(g_menuId).items) {
        if (it.type != ui::Type::List || it.i != &g_scenario) continue;  // by its value, not its label (labels are translated)
        it.opts.clear();
        for (auto& s : g_scenarios) it.opts.push_back(s.first);
        if (it.opts.empty()) it.opts.push_back("(none: see scenarios.txt)");
        if (g_scenario >= int(it.opts.size())) g_scenario = 0;
    }
}

int buildMenu() {
    loadScenarios();
    // on Actions (freeze, clone, delete, bring, weapons, outfits), Tasks (flee, attack, scenarios...) and Clothing. The
    // split pages keep their rows' remembered values under npc_inspector, and show who's picked too.
    int id = ui::create("NPC Inspector", "npc_inspector");
    const int actionsM = ui::create("Actions", "npc_actions");
    const int tasksM = ui::create("Tasks", "npc_tasks");
    ui::get(actionsM).rememberAs = "npc_inspector";
    ui::get(tasksM).rememberAs = "npc_inspector";
    g_menuId = tasksM;  // the Scenario list (reloadScenarios)
    std::vector<std::string> sets(game::kWeaponSetNames, game::kWeaponSetNames + game::kWeaponSetCount);
    std::vector<std::string> scen;
    for (auto& s : g_scenarios) scen.push_back(s.first);
    if (scen.empty()) scen.push_back("(none: see scenarios.txt)");

    ui::get(id)
        .toggle("Scan Nearby Peds", &g_scan, "Keep a list of the peds around you, refreshed every second, to cycle through.")
        .integer("Scan Radius", &g_radius, 5, 150, 5, "%d m", "How far the scan looks.")
        .action("Next Ped", "Select the next ped in the scan (nearest first).", [] { select(+1); })
        .val([] { int i = selIndex(); return g_list.empty() ? i18n::tr("0 found") : util::fmt("%d / %zu", i + 1, g_list.size()); })
        .action("Previous Ped", "Select the previous ped in the scan.", [] { select(-1); })
        .action("Select Aimed Ped", "Select the ped you aimed at: aim at them, open the menu and press this (within 20 s).", [] {
            Entity e = game::recentAimedPed(20.0);
            if (!game::isPed(e) || PED::IS_PED_A_PLAYER(e)) return util::notify("Aim at a ped first");
            g_sel = e;
            util::notify("Selected %s", selName().c_str());
        })
        .toggle("3D Selection Marker", &g_marker, "Floating marker above the selected ped, with its name and distance.")
        .info("Selected", "The ped your commands go to.", [] { return selName(); })
        .link("Actions", actionsM, "Freeze, clone, delete or bring the selected ped, go to it, play as it, arm it or "
              "change its outfit.")
        .link("Tasks", tasksM, "Make the selected ped flee, attack, put its hands up, cower, wander, or play a scenario.")
        .link("Clothing", wardrobe::pedClothingMenu(),
              "Put any wardrobe piece on the selected ped (tops, pants, shoes, hats, hair...), take pieces off, or "
              "strip everything.",
              [] { if (game::exists(g_sel)) wardrobe::pedClothingFor(g_sel, ""); })
        ;
    ui::get(actionsM)
        .info("Selected", "The ped your commands go to.", [] { return selName(); })
        .action("Freeze", "Pin the selected ped in place.", [] { if (needSel()) ENTITY::FREEZE_ENTITY_POSITION(g_sel, TRUE); })
        .action("Unfreeze", "Release a frozen ped.", [] { if (needSel()) ENTITY::FREEZE_ENTITY_POSITION(g_sel, FALSE); })
        .action("Clone", "Create a copy of the selected ped next to it (same model).", [] {
            if (!needSel()) return;
            uint64_t key = game::modelOf(g_sel);
            Vector3 pos = game::offset(g_sel, 1.5f, 0.f, 0.f);
            float h = game::heading(g_sel);
            jobs::post("Cloning ped", [key, pos, h] {
                Ped c;
                game::loadModel(key, 4000);
                bool ok = game::createPed(key, pos, h, &c);
                game::releaseModel(key);
                if (ok) util::notify("Cloned");
                else util::notify("Couldn't clone this ped (ViceHook.log)");
            });
        })
        .action("Delete", "Remove the selected ped from the world.", [] {
            if (!needSel()) return;
            Ped p = g_sel;
            util::notify(game::deleteEntity(p) ? "Deleted" : "The game kept this ped (mission peds can refuse)");
            if (!game::exists(g_sel)) g_sel = Ped{};
        })
        .action("Bring to Me", "Move the selected ped in front of you.", [] {
            if (needSel()) game::teleport(g_sel, game::offset(game::me(), 0.f, 2.0f, 0.f));
        })
        .action("Go to Ped", "Move yourself next to the selected ped.", [] {
            if (!needSel()) return;
            bookmarks::rememberSpot();
            game::teleport(game::mover(), game::offset(g_sel, 0.f, -2.0f, 0.f));
        })
        // ---- weapons ----
        .action("Play As Selected Ped", "Take over the selected ped and play as them (not story characters, guards, "
                "animals or people in vehicles). Restore Original Character brings you back.", [] {
            if (needSel()) peds::playAs(g_sel);
        })
        .list("Weapon Set", &g_weaponSet, sets, "Which of the game's weapon sets to hand over.")
        .action("Give Weapons", "Give the selected ped the weapon set above (replaces what it carries).", [] {
            if (!needSel()) return;
            game::giveWeaponSet(g_sel, g_weaponSet);
            util::notify("Gave the %s set", i18n::tr(game::kWeaponSetNames[g_weaponSet]).c_str());
        })
        // ---- behaviour ----
        .action("Next Outfit", "Swap the selected ped for the same character in its next outfit variant (_00 -> _01).",
                [] { swapAppearance(+1); })
        .action("Previous Outfit", "Swap the selected ped for its previous outfit variant.", [] { swapAppearance(-1); });
    ui::get(tasksM)
        .info("Selected", "The ped your commands go to.", [] { return selName(); })
        .toggle("Lock Tasks", &g_lockTasks, "Stop ambient reactions from cancelling the commands below.")
        .action("Flee From You", "The selected ped runs away from you.", [] {
            if (!needSel()) return;
            hold(g_sel);
            TASK::TASK_FLEE_PED(g_sel, game::me(), 0, 0);
        })
        .action("Attack You", "The selected ped fights you.", [] {
            if (!needSel()) return;
            hold(g_sel);
            TASK::TASK_COMBAT_PED(g_sel, game::me(), 0, 0, 0, 0);
        })
        .action("Attack Nearest Ped", "The selected ped fights the ped closest to it.", [] {
            if (!needSel()) return;
            Ped target;
            for (const Ped& p : game::nearbyPeds(60.f, 16))
                if (p != g_sel) { target = p; break; }
            if (!target.valid()) return util::notify("No other ped nearby");
            hold(g_sel);
            TASK::TASK_COMBAT_PED(g_sel, target, 0, 0, 0, 0);
        })
        .action("Hands Up", "Hands up, facing you, for 10 seconds.", [] {
            if (!needSel()) return;
            hold(g_sel);
            TASK::TASK_HANDS_UP(g_sel, 10000, game::me(), -1, 0);
        })
        .action("Cower", "Cower from you for 10 seconds.", [] {
            if (!needSel()) return;
            hold(g_sel);
            TASK::TASK_COWER(g_sel, 10000, game::me(), 0);
        }).exp()
        .action("Jump", "Jump on the spot.", [] { if (needSel()) TASK::TASK_JUMP(g_sel, TRUE); }).exp()
        .action("Wander", "Walk around normally.", [] {
            if (!needSel()) return;
            TASK::TASK_WANDER_STANDARD(g_sel, 10.f, 10);
        }).exp()
        .action("Stand Still", "Stop and stand for 15 seconds.", [] { if (needSel()) TASK::TASK_STAND_STILL(g_sel, 15000); }).exp()
        .action("Clear Tasks", "Cancel whatever the ped is doing.", [] {
            if (!needSel()) return;
            PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(g_sel, FALSE);
            TASK::CLEAR_PED_TASKS(g_sel, FALSE, FALSE);
        }).exp()
        .list("Scenario", &g_scenario, scen,
              "Scenarios from KastCity\\scenarios.txt. Their GTA VI names aren't public yet: capture them with the "
              "ViceHook console and add them there.")
        .action("Play Scenario", "Start the scenario above on the selected ped.", [] {
            if (!needSel()) return;
            if (g_scenarios.empty()) return util::notify("No scenarios in KastCity\\scenarios.txt yet");
            hold(g_sel);
            TASK::TASK_START_SCENARIO_IN_PLACE_HASH(g_sel, g_scenarios[size_t(g_scenario)].second, 0, TRUE, 0, -1.0f, FALSE);
        }).exp()
        .action("Play Animation",
                "Not possible yet: this game build has no native to play an animation. Use the commands and "
                "scenarios above.", {}).na();
    return id;
}

void tick(double now) {
    if (g_sel.valid() && !game::exists(g_sel)) g_sel = Ped{};
    if (g_scan && now >= g_nextScan) {
        g_nextScan = now + 1.0;
        rescan();
        if (!g_sel.valid() && !g_list.empty() && ui::isOpen() && ui::currentMenu() >= 0 &&
            ui::get(ui::currentMenu()).title == "NPC Inspector")
            g_sel = g_list.front();  // auto-select the nearest while you're in the inspector
    }
}

void drawHud() {
    if (!g_marker || !game::exists(g_sel) || ui::hidden()) return;
    Vector3 head = game::coords(g_sel);
    head.z += 1.25f + 0.06f * std::sin(float(std::floor(util::now() * 10.0) / 10.0) * 4.f);
    float sx, sy;
    if (!game::worldToScreen(head, &sx, &sy)) return;
    const uint32_t a = ui::accent(), b = ui::accent2();
    // Downward chevron built from pixel rows.
    for (int r = 0; r < 12; ++r) {
        float half = ui::PX(float(12 - r));
        ui::rect(sx - half, sy - ui::PY(14) + ui::PY(float(r)), half * 2.f, ui::PY(1), r < 3 ? b : a);
    }
    float d = game::dist(game::coords(g_sel), game::coords(game::me()));
    std::string label = util::fmt("%s  %.0f m  HP %d", selName().c_str(), d, ENTITY::GET_ENTITY_HEALTH(g_sel));
    float y = sy - ui::PY(26);
    float lw = float(util::utf8Len(label)) * 0.0125f * 0.56f / ui::winAspect();  // estimated text width
    ui::rect(sx - lw * 0.5f - ui::PX(6), y - ui::PY(10), lw + ui::PX(12), ui::PY(20), 0x0A0713C8);
    ui::text(label, sx, y, 0.0125f, 0xFFFFFFFF, 1);
    // Other scanned peds: small dots.
    if (g_scan)
        for (const Ped& p : g_list) {
            if (p == g_sel || !game::exists(p)) continue;
            Vector3 h = game::coords(p);
            h.z += 1.1f;
            float px, py;
            if (game::worldToScreen(h, &px, &py)) ui::rect(px - ui::PX(3), py - ui::PY(3), ui::PX(6), ui::PY(6), (a & 0xFFFFFF00u) | 0x90u);
        }
}

}  // namespace npc

// === KastCity Unit: relationship ===
namespace relation {
namespace {
constexpr uint64_t kSet = 0xE511D254B392363Dull;
constexpr uint64_t kGrade = 0x3F29BC097139E9E0ull;
constexpr uint64_t kGet = 0x90E741FD01D39097ull;
constexpr uintptr_t kObjectPtr = 0x0A94B7A8;   // image + this: the relationship object (game build 1.0.2.1)
constexpr uintptr_t kHigh = 0x188, kLow = 0x18C, kBlocked = 0x191;
constexpr double kGradeAfter = 0.25, kLockEvery = 2.0;

int g_target = 50;          // the menu's value
bool g_lock = false;
int g_locked = -1;          // the value Lock keeps, -1 none yet
struct Pending { bool on = false; int points = 0; uintptr_t object = 0; double due = 0; bool quiet = false; } g_pending;
double g_nextLock = 0;

struct Fields { int high = 0, low = 0; uint8_t blocked = 0; };
int gradeOf(int points) { return points < 21 ? 0 : points < 61 ? 1 : points < 86 ? 2 : 3; }

#if defined(_WIN32) && defined(_MSC_VER)
bool peek(uintptr_t a, void* out, size_t n) {
    __try {
        memcpy(out, reinterpret_cast<const void*>(a), n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The relationship object, or 0 when this isn't the known build or its fields don't look like the relationship's.
uintptr_t object(Fields* f = nullptr) {
    if (getGameVersion() != KASTCITY_GAME_BUILD || !getGameBase()) return 0;
    uintptr_t obj = 0;
    if (!peek(reinterpret_cast<uintptr_t>(getGameBase()) + kObjectPtr, &obj, sizeof obj) || obj < 0x10000) return 0;
    Fields v;
    if (!peek(obj + kHigh, &v.high, 4) || !peek(obj + kLow, &v.low, 4) || !peek(obj + kBlocked, &v.blocked, 1)) return 0;
    if (v.low < 0 || v.high > 100 || v.low > v.high || v.blocked > 1) return 0;
    if (f) *f = v;
    return obj;
}

// The native calls live outside the __try functions (those can't hold objects that need unwinding).
__declspec(noinline) void callSet(int points) { vh::invoke<void>(kSet, points, 0); }
__declspec(noinline) void callGrade(int grade) { vh::invoke<void>(kGrade, grade); }

bool submitPoints(uintptr_t obj, int points) {
    int* high = reinterpret_cast<int*>(obj + kHigh);
    int* low = reinterpret_cast<int*>(obj + kLow);
    uint8_t* blocked = reinterpret_cast<uint8_t*>(obj + kBlocked);
    int h = 0, l = 0;
    uint8_t b = 0;
    bool ok = false;
    __try {
        h = *high; l = *low; b = *blocked;
        __try {
            *high = points > h ? points : h;
            *low = points < l ? points : l;
            *blocked = 0;
            callSet(points);
            ok = true;
        } __finally {
            *high = h; *low = l; *blocked = b;  // the range goes back at once: the new value stays
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ok = false;
    }
    return ok;
}

bool submitGrade(uintptr_t obj, int grade) {
    uint8_t* blocked = reinterpret_cast<uint8_t*>(obj + kBlocked);
    uint8_t b = 0;
    bool ok = false;
    __try {
        b = *blocked;
        __try {
            *blocked = 0;
            callGrade(grade);
            ok = true;
        } __finally {
            *blocked = b;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ok = false;
    }
    return ok;
}
constexpr bool kCanWrite = true;
#else  // the simulator, and builds that aren't MSVC: no guarded writes, so nothing is changed
uintptr_t object(Fields* = nullptr) { return 0; }
bool submitPoints(uintptr_t, int) { return false; }
bool submitGrade(uintptr_t, int) { return false; }
constexpr bool kCanWrite = false;
#endif

bool readable() { return game::nativeOk(kGet); }
float value() { return readable() ? vh::invoke<float>(kGet) : -1.f; }

bool apply(int points, bool quiet) {
    points = std::max(0, std::min(100, points));
    if (!supported()) {
        if (!quiet) util::notify("Relationship can't be changed on this game build");
        return false;
    }
    const uintptr_t obj = object();
    if (!obj || !submitPoints(obj, points)) {
        if (!quiet) util::notify("Couldn't change the relationship right now");
        return false;
    }
    g_pending = {true, points, obj, util::now() + kGradeAfter, quiet};
    util::log("relationship: set %d", points);
    return true;
}
}  // namespace

bool supported() {
    static const bool ok = kCanWrite && getGameVersion() == KASTCITY_GAME_BUILD && game::nativeOk(kSet) &&
                           game::nativeOk(kGrade) && game::nativeOk(kGet);
    return ok;
}

float current() { return value(); }

std::string status() {
    static double next = 0;
    static std::string text;
    const double t = util::now();
    if (t < next) return text;
    next = t + 0.5;
    if (!readable()) return text = "";
    const float v = value();
    if (!std::isfinite(v)) return text = "?";
    Fields f;
    if (!object(&f)) return text = util::fmt("%.0f", v);
    return text = util::fmt(i18n::tr("%.0f (the story allows %d to %d)").c_str(), v, f.low, f.high);
}

void tick(double now) {
    if (g_pending.on && now >= g_pending.due) {
        g_pending.on = false;
        const int p = g_pending.points;
        const bool sameObject = object() == g_pending.object;
        const bool graded = sameObject && submitGrade(g_pending.object, gradeOf(p));
        const float actual = value();
        const bool ok = graded && std::isfinite(actual) && std::fabs(actual - p) < 0.5f;
        util::log("relationship: %d -> reads %.1f, grade %d%s", p, actual, gradeOf(p), ok ? "" : " (didn't take)");
        if (!g_pending.quiet) {
            if (ok) util::notify("Relationship set to %d", p);
            else util::notify("The relationship didn't change (it reads %.0f)", actual);
        }
    }
    if (g_lock && g_locked >= 0 && !g_pending.on && now >= g_nextLock) {
        g_nextLock = now + kLockEvery;
        const float v = value();
        if (std::isfinite(v) && std::fabs(v - g_locked) >= 0.5f) {
            util::log("relationship: moved to %.1f while locked: back to %d", v, g_locked);
            apply(g_locked, true);
        }
    }
}

int buildMenu() {
    const int id = ui::create("Relationship", "relationship");
    ui::get(id).rebuild = [](ui::Menu& m) {
        const bool ok = supported();
        if (!g_lock && readable()) {  // the number starts on the value the game has now
            const float v = value();
            if (std::isfinite(v)) g_target = int(std::lround(v));
        }
        m.info("Now", "Jason and Lucia's relationship now (0 to 100) and the range the story allows at this point.",
               [] { return status(); });
        m.integer("Relationship", &g_target, 0, 100, 1, "%d",
                  "The value to set, from 0 to 100: higher is closer. Pick it, then Set Relationship.")
            .noSave();  // read from the game each time the page opens (Remember Options)
        if (!ok) m.na();
        m.action("Set Relationship", "Sets the relationship to the value above, even outside the story's range. The "
                 "game changes it again as you play unless it's locked.", [] {
            if (apply(g_target, false) && g_lock) g_locked = g_target;
        });
        if (ok) m.exp(); else m.na();
        m.toggle("Lock Relationship", &g_lock, "Keeps the relationship at the value last set: the game's changes are "
                 "undone within a couple of seconds.", [] {
            if (!g_lock) return;
            if (!supported()) { g_lock = false; return util::notify("Relationship can't be changed on this game build"); }
            const float v = value();
            g_locked = g_pending.on ? g_pending.points : std::isfinite(v) ? int(std::lround(v)) : g_target;
            util::notify("Relationship locked on %d", g_locked);
        });
        if (ok) m.exp(); else m.na();
    };
    return id;
}

}  // namespace relation
