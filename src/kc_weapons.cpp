// KastCity Module: kc_weapons.cpp
#include "kastcity.h"
#include <algorithm>
#include <cstring>
#include <functional>
#include <vector>
#include <array>
#include <iterator>
#include <map>
#include <random>
#include "core.h"
#include "engine.h"
#include <cmath>
#include <cstdlib>

// === KastCity Unit: weapons ===
#include "weapons_catalog.inc"

namespace weapons {
namespace {
struct Weapon {
    uint32_t hash;
    std::string name;  // English, as the catalog names it ("Claw Hammer #2"); shownName() is the selected language's
    uint32_t group;    // GET_WEAPONTYPE_GROUP: the kind for loadouts
    int cat;           // kCatNames index
    const CatWeapon* c;
};
std::vector<Weapon> g_all;  // the catalog's weapons the running game accepts, in catalog order (category, then name)
bool g_validated = false;
int g_rejected = 0;         // catalog weapons IS_WEAPON_VALID said no to
int g_catMenu = -1, g_cat = 0;
int g_varMenu = -1, g_varGunPage = -1, g_makerMenu = -1, g_makerPage = -1, g_maker = 0;
uint32_t g_varGun = 0;  // the weapon whose unique variants the page shows
constexpr int kCatCount = int(sizeof kCatNames / sizeof kCatNames[0]);
constexpr int kCatStory = kCatCount - 2, kCatHidden = kCatCount - 1;  // "Story & NPC Versions", "Hidden & Unused"
std::vector<int> g_cats;            // categories with weapons, in order
std::vector<std::string> g_makers;  // makers with weapons, by name
std::vector<const CatVariant*> g_variants;  // unique variants whose gun the game accepts

// The game's weapon groups (GET_WEAPONTYPE_GROUP), for the loadout kinds.
const char* const kGroupNames[][2] = {
    {"GROUP_PISTOL", "Pistols"}, {"GROUP_REVOLVER", "Revolvers"}, {"GROUP_SMG", "SMGs"}, {"GROUP_RIFLE", "Assault Rifles"},
    {"GROUP_REPEATER", "Rifles"}, {"GROUP_MG", "Machine Guns"}, {"GROUP_SHOTGUN", "Shotguns"}, {"GROUP_SNIPER", "Sniper Rifles"},
    {"GROUP_HEAVY", "Heavy & Launchers"}, {"GROUP_THROWN", "Throwables"}, {"GROUP_MELEE", "Melee"},
};

// Options
bool g_infAmmo = false, g_noReload = false, g_oneHit = false;
int g_impact = 0;
const std::vector<std::string> kImpactNames = {"Off", "Explosive", "Incendiary", "Teleport Gun", "Delete Gun", "Force Gun"};
int g_explosionType = 0;
float g_explosionSize = 1.0f;
bool g_explosionSound = true;
double g_nextImpact = 0, g_nextAmmo = 0;

constexpr uint32_t kUnarmed = 0x5595784Fu;
constexpr uint64_t kGiveCount1 = 1ull | (0xFFFFFFFFull << 32);  // one of it
constexpr uint64_t kGiveReason = 0xE4DF46D5ull << 32;            // joaat("default")
// The give's last cell (see the notes at the top). Swap is the game's own pickup: selector 2, and with no room the
// weapon already in that place is dropped as a pickup (high half 1). SwapRemove: the same, but the weapon it replaces
// is removed instead of dropped (high half 2, RVA 0x5D193E1 -> 0x2EC0C50).
enum class Fit : uint64_t { Keep = 0, Swap = 1ull | (1ull << 32), SwapRemove = 1ull | (2ull << 32), Store = 2 };


std::string groupName(uint32_t g) {
    for (const auto& n : kGroupNames)
        if (util::joaat(n[0]) == g) return n[1];
    return "Tools & Other";
}

void validate() {
    if (g_validated) return;
    g_validated = true;
    g_all.clear();
    g_rejected = 0;
    std::string rejected;
    for (const CatWeapon& c : kCatalog) {
        if (c.hash == kUnarmed) continue;
        if (!WEAPON::IS_WEAPON_VALID(c.hash)) {
            ++g_rejected;
            rejected += util::fmt(" %08X", c.hash);
            continue;
        }
        g_all.push_back({c.hash, c.name, WEAPON::GET_WEAPONTYPE_GROUP(c.hash), int(c.cat), &c});
    }
    g_cats.clear();
    for (int k = 0; k < kCatCount; ++k)
        for (const Weapon& w : g_all)
            if (w.cat == k) { g_cats.push_back(k); break; }
    g_makers.clear();
    for (const Weapon& w : g_all)
        if (*w.c->maker && std::find(g_makers.begin(), g_makers.end(), w.c->maker) == g_makers.end()) g_makers.push_back(w.c->maker);
    std::sort(g_makers.begin(), g_makers.end());
    g_variants.clear();
    for (const CatVariant& v : kVariants)
        for (const Weapon& w : g_all)
            if (w.hash == v.base) { g_variants.push_back(&v); break; }
    util::log("weapons: %zu of %zu catalog weapons are weapons in this build, %zu unique variants%s%s", g_all.size(),
              g_all.size() + size_t(g_rejected), g_variants.size(), rejected.empty() ? "" : "; not accepted:", rejected.c_str());
}

const Weapon* find(uint32_t h) {
    for (const Weapon& w : g_all)
        if (w.hash == h) return &w;
    return nullptr;
}
const CatVariant* findVariant(uint32_t mod) {
    for (const CatVariant& v : kVariants)
        if (v.mod == mod) return &v;
    return nullptr;
}
std::string giveVariant(const Ped& p, const CatVariant& v);  // below, with the Give Weapons pages

void fillAmmo(const Ped& p, uint32_t w) {
    ::ammo::topUp(p, w);  // 0.12.1: a gun Remove All Ammo emptied takes no SET_PED_AMMO_BY_TYPE: its record (ammo.cpp)
    uint32_t ammo = WEAPON::GET_PED_AMMO_TYPE_FROM_WEAPON(p, w);
    if (!ammo) return;
    int mx = 0;
    vh::invoke<uint64_t>(0x85DF36CC23E9EDD3ull, p, &mx, w);  // GET_MAX_AMMO(ped, int*, weapon)
    if (mx <= 0) mx = 9999;
    WEAPON::SET_PED_AMMO_BY_TYPE(p, ammo, mx, 0);
}

uint32_t currentWeapon(const Ped& p) {
    alignas(16) uint64_t out[2] = {};
    vh::invoke<uint64_t>(0x465FE2ABC5781BB4ull, p, out, 0, FALSE);  // GET_CURRENT_PED_WEAPON(ped, Hash*, int, bool)
    return uint32_t(out[0]);
}

// On your body, what the wheel shows. IS_PED_CARRYING_WEAPON looks the weapon up in the carried set (RVA 0x1AEEA60,
// the same lookup SET_CURRENT_PED_WEAPON uses).
bool carried(const Ped& p, uint32_t w) { return WEAPON::IS_PED_CARRYING_WEAPON(p, w) != FALSE; }
// Yours at all: carried, "got", or in the character's inventory.
bool has(const Ped& p, uint32_t w) {
    if (carried(p, w) || WEAPON::HAS_PED_GOT_WEAPON(p, w, 0, FALSE)) return true;
    const int inv = INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED(p);
    if (inv == 0 || inv == -1) return false;
    return INVENTORY::_INVENTORY_GET_INVENTORY_ITEM_COUNT_WITH_ITEMID(inv, w, FALSE) > 0;
}

// One give through the game's inventory (worker fiber: it waits for the game's answer, a few frames).
// Weapons are inventory items: VI_GIVE_ITEM_TO_PED_ASYNC adds one (checked in game 2026-12-02: Klose K17 joined
// Jason's inventory, HAS_PED_GOT_WEAPON true, SET_CURRENT_PED_WEAPON put it in his hand). The weapon-only async give
// and _GIVE_WEAPON_COLLECTION_TO_PED leave a story character's persistent inventory unchanged.
bool giveOne(const Ped& p, uint32_t w, Fit fit, std::string* why) {
    if (!vspawn::giveItemRaw(p, w, kGiveCount1, kGiveReason, uint64_t(fit), why)) return false;  // refused: no wait
    for (int i = 0; i < 30 && !has(p, w); ++i) WAIT(0);
    return has(p, w);
}

// A single weapon from the menu, into your hands. Lands without swapping anything out first; when that kind is full
// (2 long guns, 2 handguns, 1 melee) the game replaces one and removes it instead of dropping it (Fit::SwapRemove).
// per story character, in its own slot > the weapon locker (7A2BBA25 in 5FF915FB) > each weapon (in 7A78C04D) > the
// weapon's base part in the weapon's own slot (Duke 1922: 3CA840BD in 5EA59A44), which holds the fitted parts. Tools
// (the Metal Detector, Binoculars) sit right under the character node, in C4DE1C03. A unique variant is a named part
// for that base slot. Records as wardrobe.cpp reads them: +0x00 GUID, +0x10 item, +0x14 parent GUID, +0x24 slot,
// +0x28 worn / fitted, +0x38 child count.
// with the Item Spawner).
using namespace inv;

// won't put them there: checked in game 15 Dec, SET_CURRENT_PED_WEAPON is ignored for it).
bool give(const Ped& p, uint32_t w, bool equip, bool* inHand = nullptr) {
    std::string why;
    if (!carried(p, w)) {
        giveOne(p, w, Fit::Keep, &why);
        for (int i = 0; i < 30 && !carried(p, w); ++i) WAIT(0);
        if (!carried(p, w)) {
            util::log("give weapon %08X: %s; replacing one of that kind", w, why.empty() ? "no room" : why.c_str());
            why.clear();
            giveOne(p, w, Fit::SwapRemove, &why);
            for (int i = 0; i < 30 && !carried(p, w); ++i) WAIT(0);
        }
        if (!carried(p, w)) {
            util::log("give weapon %08X: %s", w, why.empty() ? "not carried" : why.c_str());
            return false;
        }
    }
    fillAmmo(p, w);
    if (equip) {
        WEAPON::SET_CURRENT_PED_WEAPON(p, w, TRUE, 0, FALSE, FALSE, 0);
        if (inHand) {
            bool held = false;
            for (int i = 0; i < 30 && !held; ++i) {
                WAIT(0);
                held = currentWeapon(p) == w;
            }
            if (!held) {
                // By its inventory GUID (SET_CURRENT_PED_WEAPON_BY_GUID: ped, GUID*, force in hand, attach point, two
                // flags, an int; handler 0x4A8EBE0 -> 0x4AA3160, the GUID read as the inventory natives read it, a GUID
                // it doesn't know returns at once). The Metal Detector: SET_CURRENT_PED_WEAPON is ignored for it.
                const int inv = INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED(p);
                Found f;
                if (inv != 0 && inv != -1 && findMine(p, inv, w, &f)) {
                    alignas(16) uint64_t g[4] = {f.guid[0], f.guid[1], 0, 0};
                    vh::invoke<uint64_t>(0xC2A86DC7ED046A01ull, p, g, TRUE, 0, FALSE, FALSE, 0);
                    for (int i = 0; i < 30 && !held; ++i) {
                        WAIT(0);
                        held = currentWeapon(p) == w;
                    }
                    util::log("give weapon %08X: in hand by its GUID (slot %08X under item %08X): %s", w, f.slot, f.parentItem,
                              held ? "yes" : "no");
                } else {
                    util::log("give weapon %08X: not found in the inventory tree", w);
                }
            }
            if (!held) util::log("give weapon %08X: carried, but the game didn't put it in your hands (holding %08X)", w, currentWeapon(p));
            *inHand = held;
        }
    }
    return true;
}

// ---- Loadouts --------------------------------------------------------------------------------------------------
// GTA VI carries 2 long guns, 2 handguns, 1 melee weapon and a throwable, each on a fixed place on the body; the wheel
// shows only those (tested 2026-12-05: no limit change adds places). A loadout says what goes in those places.
// Applying one, kind by kind (only the kinds the loadout names):
//  1. what you carry of that kind is removed with WEAPON::_REMOVE_PED_WEAPONS_OF_TYPE(ped, carry class): the game's
//     own remove transaction for the first carried weapon of that class (RVA 0x2EE6AD0 -> 0x2EC0D10). Removed, not
//     dropped and not stored: nothing lands on the ground and no copies pile up in your inventory. Only weapons on your
//     body are touched (the native skips weapons without a body object), and if it ever takes a weapon of another
//     kind, that one is given straight back;
//  2. the loadout's weapons are given with Fit::Keep (equip only where there's room), into the places just freed, so
//     there is no swap animation and nothing is thrown;
//  3. full ammo, and the first long gun (else handgun) goes in your hands.
// Each step waits for the game to report it (a few frames), so a whole loadout takes about a second.
enum Kind { kLong, kHand, kMelee, kThrow, kOther, kKinds };
const char* const kKindName[] = {"Long Guns", "Handguns", "Melee", "Throwable", "Other"};
const int kKindCap[] = {2, 2, 1, 1, 0};

std::vector<int> g_class;  // carry class per g_all entry (-1 unknown), filled once
std::vector<int> g_kind;   // Kind per g_all entry
bool g_kindsReady = false;
bool g_applying = false;

void classify() {
    if (g_kindsReady) return;
    validate();
    g_kindsReady = true;
    g_class.assign(g_all.size(), -1);
    g_kind.assign(g_all.size(), kOther);
    int known = 0;
    for (size_t i = 0; i < g_all.size(); ++i) {
        const int c = carry::weaponClass(g_all[i].hash);
        const std::string grp = groupName(g_all[i].group);
        g_class[i] = c;
        known += c >= 0;
        Kind k;
        if (grp == "Melee") k = kMelee;
        else if (grp == "Throwables") k = kThrow;
        else if (c == 3) k = kLong;
        else if (c == 2) k = kHand;
        else if (c == 1) k = kMelee;  // shares the one-of-a-kind place with melee
        else if (grp == "Pistols" || grp == "Revolvers") k = kHand;
        else if (grp == "Tools & Other") k = kOther;
        else k = kLong;
        g_kind[i] = k;
    }
    int n[kKinds] = {};
    for (int k : g_kind) ++n[k];
    util::log("weapons: loadout kinds: %d long guns, %d handguns, %d melee, %d throwables, %d other (carry class read for %d of %zu)",
              n[kLong], n[kHand], n[kMelee], n[kThrow], n[kOther], known, g_all.size());
}
int indexOf(uint32_t h) {
    for (size_t i = 0; i < g_all.size(); ++i)
        if (g_all[i].hash == h) return int(i);
    return -1;
}
int kindOf(uint32_t h) { classify(); const int i = indexOf(h); return i < 0 ? kOther : g_kind[size_t(i)]; }
int classOf(uint32_t h) { classify(); const int i = indexOf(h); return i < 0 ? -1 : g_class[size_t(i)]; }
std::string nameOf(uint32_t h) { const Weapon* w = find(h); return w ? w->name : util::fmt("0x%08X", h); }
// The name the menu shows: the selected language's (nameOf is the English, for the log).
std::string shownName(uint32_t h) { return i18n::nameHash("weapon", h, nameOf(h)); }

bool onBody(const Ped& p, uint32_t w) { return carried(p, w); }

// What you carry, for the menu's rows: read at most twice a second (113 lookups), not every frame.
std::vector<uint32_t> g_bodyCache;
double g_bodyAt = -1;
std::vector<uint32_t> carriedAll(const Ped& p);
std::string carriedNames(int kind) {
    const double t = util::now();
    if (t - g_bodyAt > 0.5 || t < g_bodyAt) { g_bodyCache = carriedAll(game::me()); g_bodyAt = t; }
    std::string s;
    for (uint32_t h : g_bodyCache)
        if (kindOf(h) == kind) s += (s.empty() ? "" : ", ") + shownName(h);
    return s.empty() ? i18n::tr("none") : s;
}

std::vector<uint32_t> carriedOfKind(const Ped& p, int kind) {
    classify();
    std::vector<uint32_t> out;
    for (size_t i = 0; i < g_all.size(); ++i)
        if (g_kind[i] == kind && onBody(p, g_all[i].hash)) out.push_back(g_all[i].hash);
    return out;
}
std::vector<uint32_t> carriedAll(const Ped& p) {
    classify();
    std::vector<uint32_t> out;
    for (const Weapon& w : g_all)
        if (onBody(p, w.hash)) out.push_back(w.hash);
    return out;
}
bool waitOnBody(const Ped& p, uint32_t w, int frames) {
    for (int i = 0; i < frames && !onBody(p, w); ++i) WAIT(0);
    return onBody(p, w);
}

struct Loadout {
    std::string name;
    std::vector<uint32_t> weapons;  // any order; sorted into places by kind when applied
    // finish slot), and the weapon in your hands. A loadout without them (a preset, an old one) gives the weapons stock.
    std::vector<wmods::Kit> kits;
    uint32_t hand = 0;
    bool empty() const { return weapons.empty(); }
};

// The weapons of a loadout that this build has, per kind, capped to the places the body has.
void plan(const std::vector<uint32_t>& weapons, std::vector<uint32_t> want[kKinds], std::string* extra) {
    for (uint32_t h : weapons) {
        if (!h || !find(h)) continue;
        const int k = kindOf(h);
        if (k == kOther) continue;
        if (std::find(want[k].begin(), want[k].end(), h) != want[k].end()) continue;
        if (int(want[k].size()) >= kKindCap[k]) {
            if (extra) *extra += (extra->empty() ? "" : ", ") + shownName(h);
            continue;
        }
        want[k].push_back(h);
    }
}

std::string describe(const std::vector<uint32_t>& weapons) {
    std::vector<uint32_t> want[kKinds];
    std::string extra;
    plan(weapons, want, &extra);
    std::string out;
    for (int k = 0; k < kOther; ++k) {
        if (want[k].empty()) continue;
        std::string names;
        for (uint32_t h : want[k]) names += (names.empty() ? "" : ", ") + shownName(h);
        out += util::fmt("%s%s: %s.", out.empty() ? "" : " ", i18n::tr(kKindName[k]).c_str(), names.c_str());
    }
    if (!extra.empty()) out += (out.empty() ? "" : " ") + util::fmt("Not carried (no room): %s.", extra.c_str());
    return out.empty() ? i18n::tr("None of its weapons are in this game build.") : out;
}

// Remove everything of one kind from your body. True when none is left. Worker fiber.
bool clearKind(const Ped& p, int kind, std::string* note) {
    for (int attempt = 0; attempt < 6; ++attempt) {
        const std::vector<uint32_t> mine = carriedOfKind(p, kind);
        if (mine.empty()) return true;
        int cls = -1;
        for (uint32_t h : mine) {
            const int c = classOf(h);
            if (c >= 1 && c <= 3) { cls = c; break; }
        }
        if (cls < 0) {
            util::log("weapons: loadout: %s has no carry class the game can remove by", nameOf(mine[0]).c_str());
            return false;
        }
        const std::vector<uint32_t> before = carriedAll(p);
        vh::invoke<uint64_t>(0xEA2BB98924C11E6Cull, p, cls);  // _REMOVE_PED_WEAPONS_OF_TYPE(ped, carry class)
        std::vector<uint32_t> gone;
        for (int f = 0; f < 45 && gone.empty(); ++f) {
            WAIT(0);
            for (uint32_t h : before)
                if (!onBody(p, h)) gone.push_back(h);
        }
        if (gone.empty()) {
            util::log("weapons: loadout: removing carry class %d took nothing away", cls);
            return false;
        }
        for (uint32_t h : gone) {
            if (kindOf(h) == kind) continue;
            // Not the kind we're clearing: give it straight back.
            util::log("weapons: loadout: removing class %d also took %s; giving it back", cls, nameOf(h).c_str());
            std::string why;
            giveOne(p, h, Fit::Keep, &why);
            if (!waitOnBody(p, h, 30) && note) *note += (note->empty() ? "" : ", ") + util::fmt("%s went to your inventory", shownName(h).c_str());
            return false;
        }
    }
    return carriedOfKind(p, kind).empty();
}

// Put one weapon on your body. Worker fiber.
bool carryOne(const Ped& p, uint32_t w) {
    if (onBody(p, w)) return true;
    std::string why;
    giveOne(p, w, Fit::Keep, &why);
    if (waitOnBody(p, w, 30)) return true;
    // No room after all (the place didn't clear): the game picks what to replace, and removes it instead of dropping it.
    util::log("weapons: loadout: %s didn't fit (%s); replacing", nameOf(w).c_str(), why.empty() ? "no room" : why.c_str());
    why.clear();
    giveOne(p, w, Fit::SwapRemove, &why);
    return waitOnBody(p, w, 30);
}

// keepRest: fill the places the loadout leaves open with what you already carry of that kind (the builder's "Keep").
void apply(Loadout lo, bool keepRest) {
    if (g_applying || jobs::busy()) { util::notify("Still working on the last request"); return; }
    g_applying = true;
    jobs::post("Equipping loadout", [lo, keepRest] {
        Ped p = game::me();
        if (!p.valid()) { g_applying = false; util::notify("No player character right now"); return; }
        classify();
        std::vector<uint32_t> want[kKinds];
        std::string extra, note;
        plan(lo.weapons, want, &extra);
        std::vector<std::string> failed;
        int changed = 0;
        for (int k : {kLong, kHand, kMelee}) {
            if (want[k].empty()) continue;
            const std::vector<uint32_t> have = carriedOfKind(p, k);
            std::vector<uint32_t> fin = want[k];
            if (keepRest)
                for (uint32_t h : have)
                    if (int(fin.size()) < kKindCap[k] && std::find(fin.begin(), fin.end(), h) == fin.end()) fin.push_back(h);
            bool removeNeeded = false;
            for (uint32_t h : have)
                if (std::find(fin.begin(), fin.end(), h) == fin.end()) removeNeeded = true;
            if (removeNeeded) {
                ++changed;
                if (!clearKind(p, k, &note)) util::log("weapons: loadout: %s not fully cleared; giving anyway", kKindName[k]);
            }
            for (uint32_t h : fin) {
                if (onBody(p, h)) continue;
                ++changed;
                if (!carryOne(p, h)) failed.push_back(shownName(h));
            }
            for (uint32_t h : fin) fillAmmo(p, h);
        }
        for (uint32_t h : want[kThrow]) {  // throwables: added where there's room, else replacing (removed, not dropped)
            if (!onBody(p, h)) { ++changed; if (!carryOne(p, h)) failed.push_back(shownName(h)); }
            fillAmmo(p, h);
        }
        int kitChanged = 0, kitFailed = 0;
        for (const wmods::Kit& kit : lo.kits) {
            if (!onBody(p, kit.weapon)) continue;
            int no = 0;
            kitChanged += wmods::applyKit(p, kit, &no);
            kitFailed += no;
        }
        changed += kitChanged;
        uint32_t hand = lo.hand && onBody(p, lo.hand) ? lo.hand
                      : !want[kLong].empty() ? want[kLong][0] : !want[kHand].empty() ? want[kHand][0] : 0;
        if (hand && onBody(p, hand)) WEAPON::SET_CURRENT_PED_WEAPON(p, hand, TRUE, 0, FALSE, FALSE, 0);
        g_applying = false;
        g_bodyAt = -1;  // the rows read again
        std::string msg = changed ? util::fmt("Loadout ready: %s", lo.name.c_str()) : util::fmt("You already carry %s", lo.name.c_str());
        if (!failed.empty()) {
            std::string f;
            for (const std::string& s : failed) f += (f.empty() ? "" : ", ") + s;
            msg += util::fmt(". The game didn't take: %s", f.c_str());
        }
        if (!extra.empty()) msg += util::fmt(". No room for: %s", extra.c_str());
        if (!note.empty()) msg += ". " + note;
        if (kitChanged || kitFailed)
            msg += kitFailed ? util::fmt(". Parts and finishes: %d set, %d the game didn't take", kitChanged, kitFailed)
                             : util::fmt(". Parts and finishes: %d set", kitChanged);
        util::notify("%s", msg.c_str());
        util::log("weapons: loadout \"%s\": %d changes, %zu failed", lo.name.c_str(), changed, failed.size());
    });
}

// What you carry, 1:1: each weapon with its setup, and the one in your hands.
Loadout current(const Ped& p, const std::string& name) {
    Loadout lo{name, {}};
    for (int k : {kLong, kHand, kMelee, kThrow}) {
        std::vector<uint32_t> c = carriedOfKind(p, k);
        if (int(c.size()) > kKindCap[k]) c.resize(size_t(kKindCap[k]));
        lo.weapons.insert(lo.weapons.end(), c.begin(), c.end());
    }
    for (uint32_t h : lo.weapons) {
        wmods::Kit kit;
        if (wmods::customizable(h) && wmods::readKit(p, h, &kit)) lo.kits.push_back(kit);
    }
    const uint32_t inHand = currentWeapon(p);
    if (std::find(lo.weapons.begin(), lo.weapons.end(), inHand) != lo.weapons.end()) lo.hand = inHand;
    return lo;
}

// Built-in loadouts (hashes from the game's weapon table; a weapon this build lacks is skipped).
const struct { const char* name; uint32_t w[6]; } kPresets[] = {
    {"Assault", {0x5DD5E66Du /*Kozlov KZ-59*/, 0x298D4E30u /*Duke 556*/, 0x5875B5DCu /*Klose K17*/,
                 0xA96D4140u /*Scorpio Akulus*/, 0x4969611Cu /*Combat Knife*/, 0xC24E18BFu /*Frag Grenade*/}},
    {"Close Quarters", {0x2E40179Cu /*Girardi AZ1200*/, 0x9B877501u /*Vom Feuer VF5*/, 0x5875B5DCu /*Klose K17*/,
                        0xED6E6008u /*Machete*/, 0x517AB3F0u /*Molotov*/, 0}},
    {"Marksman", {0xF6F083A9u /*Fairview FF-50*/, 0xACBF3E81u /*Hillinger M306*/, 0x5875B5DCu /*Klose K17*/,
                  0xA96D4140u /*Scorpio Akulus*/, 0x6B992EEEu /*Hunting Knife*/, 0x82ACE2D4u /*Flash Grenade*/}},
    {"Heavy", {0xD1882243u /*AdB M350 Combat MG*/, 0x1FEF3CBDu /*Hauners H-AT RPG*/, 0x5875B5DCu /*Klose K17*/,
               0x40C2BFB8u /*Wortham WCR1*/, 0x027DF103u /*Sledgehammer*/, 0x25EAE03Cu /*Sticky Bomb*/}},
};
Loadout preset(size_t i) {
    Loadout lo{i18n::tr(kPresets[i].name), {}};
    for (uint32_t h : kPresets[i].w) lo.weapons.push_back(h);
    return lo;
}

// shows (10 to start, 10 more at a time, up to 200), slot.N = name|hand|weapon,weapon,...|kit;kit;... (hex; a kit is
// wmods::encodeKit's WEAPON:BASE:slot=part,...). The loadouts.txt of 0.12 (name|weapons) comes in once, into the first slots.
constexpr int kLoadoutStart = 10, kLoadoutMax = 200;
std::vector<Loadout> g_saved;  // one per slot; an empty one is a free slot
int g_slotCount = kLoadoutStart;
bool g_savedLoaded = false;
int g_savedSel = -1;
double g_deleteArmed = 0;
std::wstring loadoutPath() { return util::dataDir() + L"loadouts.txt"; }
std::wstring slotsPath() { return util::dataDir() + L"loadouts_saved.ini"; }
void saveSaved() {
    std::string out = "# KastCity saved loadouts (Weapons > Loadouts): slot.N = name|weapon in hand|weapons|setups (hex).\n"
                      "# A setup is WEAPON:BASE PART:slot=part,... (an empty slot =0). count = how many slots the page shows (10-200).\n";
    out += util::fmt("count=%d\n", g_slotCount);
    for (size_t i = 0; i < g_saved.size(); ++i) {
        const Loadout& lo = g_saved[i];
        if (lo.empty()) continue;
        std::string w, k;
        for (size_t j = 0; j < lo.weapons.size(); ++j) w += util::fmt("%s%08X", j ? "," : "", lo.weapons[j]);
        for (size_t j = 0; j < lo.kits.size(); ++j) k += (j ? ";" : "") + wmods::encodeKit(lo.kits[j]);
        out += util::fmt("slot.%zu=%s|%08X|%s|%s\n", i + 1, lo.name.c_str(), lo.hand, w.c_str(), k.c_str());
    }
    if (!util::writeFile(slotsPath(), out)) util::notify("Couldn't save loadouts_saved.ini");
}
void loadSaved() {
    if (g_savedLoaded) return;
    g_savedLoaded = true;
    g_saved.assign(size_t(kLoadoutMax), Loadout{});
    if (util::fileExists(slotsPath())) {
        util::Ini ini;
        ini.load(slotsPath());
        g_slotCount = std::max(kLoadoutStart, std::min(kLoadoutMax, ini.geti("count", kLoadoutStart)));
        for (const auto& kv : ini.kv) {
            if (kv.first.rfind("slot.", 0) != 0) continue;
            const int n = atoi(kv.first.c_str() + 5);
            const std::vector<std::string> f = util::split(kv.second, '|');
            if (n < 1 || n > kLoadoutMax || f.size() < 3 || util::trim(f[0]).empty()) continue;
            Loadout lo{util::trim(f[0]), {}};
            lo.hand = uint32_t(strtoul(f[1].c_str(), nullptr, 16));
            for (const std::string& h : util::split(f[2], ','))
                if (uint32_t v = uint32_t(strtoul(util::trim(h).c_str(), nullptr, 16))) lo.weapons.push_back(v);
            if (f.size() > 3)
                for (const std::string& ks : util::split(f[3], ';')) {
                    wmods::Kit kit;
                    if (wmods::decodeKit(ks, &kit)) lo.kits.push_back(kit);
                }
            if (lo.weapons.empty()) continue;
            g_saved[size_t(n - 1)] = lo;
            g_slotCount = std::max(g_slotCount, std::min(kLoadoutMax, (n + 9) / 10 * 10));
        }
        return;
    }
    size_t at = 0;  // 0.12's loadouts.txt, once
    for (const std::string& raw : util::readLines(loadoutPath())) {
        const std::string line = util::trim(raw);
        if (line.empty() || line[0] == '#' || at >= g_saved.size()) continue;
        const std::vector<std::string> f = util::split(line, '|');
        if (f.size() < 2 || util::trim(f[0]).empty()) continue;
        Loadout lo{util::trim(f[0]), {}};
        for (const std::string& h : util::split(f[1], ','))
            if (uint32_t v = uint32_t(strtoul(util::trim(h).c_str(), nullptr, 16))) lo.weapons.push_back(v);
        if (!lo.weapons.empty()) g_saved[at++] = lo;
    }
    g_slotCount = std::max(kLoadoutStart, std::min(kLoadoutMax, int((at + 9) / 10 * 10)));
    if (at) {
        util::log("weapons: %zu loadouts of loadouts.txt moved into Saved Loadouts' slots", at);
        saveSaved();
    }
}
int firstFree() {
    for (int i = 0; i < g_slotCount; ++i)
        if (g_saved[size_t(i)].empty()) return i;
    return -1;
}
int savedCount() {
    int n = 0;
    for (int i = 0; i < kLoadoutMax; ++i) n += !g_saved[size_t(i)].empty();
    return n;
}
// A saved loadout's row text: its weapons and what's on them.
std::string savedDesc(const Loadout& lo) {
    std::string d = describe(lo.weapons);
    int custom = 0;
    for (const wmods::Kit& k : lo.kits) custom += wmods::kitText(k) != i18n::tr("stock");
    if (custom) d += " " + util::fmt(i18n::tr(custom == 1 ? "%d weapon with its own parts and finishes." : "%d weapons with their own parts and finishes.").c_str(), custom);
    if (lo.hand) d += " " + util::fmt(i18n::tr("In your hands: %s.").c_str(), shownName(lo.hand).c_str());
    return d + " " + i18n::tr("Enter equips it, exactly as saved; Right: its page.");
}
std::string cleanName(std::string s, const std::string& fallback) {
    for (char& c : s) if (c == '|' || c == '\r' || c == '\n') c = ' ';
    s = util::trim(s);
    return s.empty() ? fallback : s;
}

// The builder: one place per row; index 0 = Keep (leave what you carry there).
const int kSlotKind[6] = {kLong, kLong, kHand, kHand, kMelee, kThrow};
const char* const kSlotName[6] = {"Long Gun 1", "Long Gun 2", "Handgun 1", "Handgun 2", "Melee", "Throwable"};
int g_slot[6] = {};
std::vector<uint32_t> g_choices[kKinds];  // per kind, by name
void buildChoices() {
    classify();
    for (auto& c : g_choices) c.clear();
    for (size_t i = 0; i < g_all.size(); ++i) g_choices[g_kind[i]].push_back(g_all[i].hash);
}
uint32_t slotHash(int s) {
    const auto& c = g_choices[kSlotKind[s]];
    return (g_slot[s] > 0 && g_slot[s] <= int(c.size())) ? c[size_t(g_slot[s] - 1)] : 0;
}
void setSlots(const std::vector<uint32_t>& weapons) {
    buildChoices();
    for (int& v : g_slot) v = 0;
    std::vector<uint32_t> want[kKinds];
    plan(weapons, want, nullptr);
    int used[kKinds] = {};
    for (int s = 0; s < 6; ++s) {
        const int k = kSlotKind[s];
        if (used[k] >= int(want[k].size())) continue;
        const uint32_t h = want[k][size_t(used[k]++)];
        const auto& c = g_choices[k];
        const auto it = std::find(c.begin(), c.end(), h);
        if (it != c.end()) g_slot[s] = int(it - c.begin()) + 1;
    }
}
Loadout builderLoadout() {
    Loadout lo{i18n::tr("your loadout"), {}};
    for (int s = 0; s < 6; ++s)
        if (uint32_t h = slotHash(s)) lo.weapons.push_back(h);
    return lo;
}

int g_loadoutsMenu = -1, g_builderMenu = -1, g_savedMenu = -1, g_saveAsMenu = -1, g_presetsMenu = -1;
int g_builderTarget = -1;  // the slot Build a Loadout saves back to (Edit in Builder), -1 a new one

void saveInto(int slot, const std::string& name) {
    Loadout lo = current(game::me(), cleanName(name, util::fmt("Loadout %d", slot + 1)));
    if (lo.weapons.empty()) return util::notify("You aren't carrying any weapons to save");
    g_saved[size_t(slot)] = lo;
    saveSaved();
    int custom = 0;
    for (const wmods::Kit& k : lo.kits) custom += wmods::kitText(k) != i18n::tr("stock");
    util::notify(i18n::tr("Saved \"%s\" in slot %d: %d weapon%s, %d with parts or finishes").c_str(), lo.name.c_str(), slot + 1,
                 int(lo.weapons.size()), i18n::plural(int(lo.weapons.size())), custom);
    ui::refresh();
}
void savedRow(ui::Menu& m, int i) {
    const Loadout& lo = g_saved[size_t(i)];
    m.action(util::fmt("%d. %s", i + 1, lo.name.c_str()), savedDesc(lo), [i] { apply(g_saved[size_t(i)], false); })
        .right([i] {
            g_savedSel = i;
            ui::push(g_savedMenu);
        }, "Open")
        .thing("loadout", std::to_string(i + 1));
}

void buildLoadoutMenus() {
    g_loadoutsMenu = ui::create("Loadouts", "loadouts");
    g_builderMenu = ui::create("Build a Loadout", "loadout_builder");
    ui::get(g_builderMenu).remember = false;  // its picks follow what you carry; loadouts_saved.ini keeps saved loadouts
    g_savedMenu = ui::create("Loadout", "loadout_saved");
    g_saveAsMenu = ui::create("Save Current As...", "loadout_save_as");
    g_presetsMenu = ui::create("Preset Loadouts", "loadout_presets");
    for (int id : {g_savedMenu, g_saveAsMenu}) ui::get(id).remember = false;
    // Favorites: = on a saved loadout puts it on Favorites > Loadouts.
    favorites::addKind("loadout", "Loadouts", "Your favorite saved loadouts: Enter equips one, exactly as saved.", [](ui::Menu& m, const std::string& id) {
        loadSaved();
        const int i = atoi(id.c_str()) - 1;
        if (i < 0 || i >= kLoadoutMax || g_saved[size_t(i)].empty()) return false;
        savedRow(m, i);
        return true;
    });

    ui::get(g_loadoutsMenu).rebuild = [](ui::Menu& m) {
        validate();
        classify();
        loadSaved();
        for (int k : {kLong, kHand, kMelee, kThrow}) {
            m.info(i18n::tr(kKindName[k]), util::fmt("What you carry: %d place%s on your body.", kKindCap[k], i18n::plural(kKindCap[k])),
                   [k] { return carriedNames(k); });
        }
        m.action("Save Current Loadout...", "Saves what you carry exactly, in the first free slot: every weapon with "
                 "its parts and finishes, and the one in your hands.",
                 [] {
            const int slot = firstFree();
            if (slot < 0) return util::notify(g_slotCount < kLoadoutMax ? "Every slot is used: Add More Slots, or Save Current As... over one"
                                                                         : "All 200 slots are used: Save Current As... over one");
            ui::textInput("Name this loadout:", util::fmt("Loadout %d", slot + 1), [slot](const std::string& s) { saveInto(slot, s); });
        });
        m.link("Save Current As...", g_saveAsMenu, "Saves what you carry, 1:1, into a slot you pick, replacing what's there.");
        m.link("Build a Loadout", g_builderMenu,
               "Pick each slot yourself: 2 long guns, 2 handguns, a melee weapon and a throwable. Starts from what "
               "you carry.",
               [] { g_builderTarget = -1; setSlots(current(game::me(), "").weapons); });
        m.link("Preset Loadouts", g_presetsMenu, "Assault, Close Quarters, Marksman, Heavy: ready-made, stock weapons.")
            .val([] { return util::fmt("%zu", std::size(kPresets)); });
        int shown = 0;
        for (int i = 0; i < g_slotCount; ++i)
            if (!g_saved[size_t(i)].empty()) {
                savedRow(m, i);
                ++shown;
            }
        m.info("Free Slots", "Saved loadouts are kept in KastCity\\loadouts_saved.ini.",
               [] { return util::fmt("%d / %d", g_slotCount - std::min(g_slotCount, savedCount()), g_slotCount); });
        if (g_slotCount < kLoadoutMax)
            m.action("Add More Slots", util::fmt(i18n::tr("10 more loadout slots (%d now, up to %d).").c_str(), g_slotCount, kLoadoutMax), [] {
                g_slotCount = std::min(kLoadoutMax, g_slotCount + 10);
                saveSaved();
                ui::refresh();
            });
        (void)shown;
    };

    ui::get(g_saveAsMenu).rebuild = [](ui::Menu& m) {
        loadSaved();
        for (int i = 0; i < g_slotCount; ++i) {
            const Loadout& lo = g_saved[size_t(i)];
            const std::string label = lo.empty() ? util::fmt(i18n::tr("%d. (empty)").c_str(), i + 1) : util::fmt("%d. %s", i + 1, lo.name.c_str());
            m.action(label, lo.empty() ? i18n::tr("Saves what you carry here.") : i18n::tr("Replaces this one with what you carry."), [i] {
                const std::string def = g_saved[size_t(i)].empty() ? util::fmt("Loadout %d", i + 1) : g_saved[size_t(i)].name;
                ui::textInput("Name this loadout:", def, [i](const std::string& s) {
                    saveInto(i, s);
                    ui::pop();
                });
            });
        }
    };

    ui::get(g_presetsMenu).rebuild = [](ui::Menu& m) {
        for (size_t i = 0; i < std::size(kPresets); ++i) {
            const Loadout lo = preset(i);
            m.action(lo.name, util::fmt("Equip: %s Replaces what you carry of those kinds; nothing is dropped.", describe(lo.weapons).c_str()),
                     [i] { apply(preset(i), false); });
        }
    };

    ui::get(g_builderMenu).rebuild = [](ui::Menu& m) {
        buildChoices();
        loadSaved();
        for (int s = 0; s < 6; ++s) {
            std::vector<std::string> opts{"Keep"};
            for (uint32_t h : g_choices[kSlotKind[s]]) opts.push_back(shownName(h));
            m.list(kSlotName[s], &g_slot[s], opts,
                   "Keep leaves whatever you carry there. Weapons sort into slots the way the game carries them.");
        }
        m.action("Equip This Loadout", "Puts these weapons on your body with full ammo. What they replace is removed, not dropped.",
                 [] { apply(builderLoadout(), true); });
        m.action(g_builderTarget >= 0 ? "Save Back to Its Slot" : "Save As Loadout...",
                 "Saves these choices as a loadout. Weapons the loadout already had keep their parts and finishes.", [] {
            Loadout lo = builderLoadout();
            if (lo.weapons.empty()) return util::notify("Pick at least one weapon first");
            int slot = g_builderTarget >= 0 ? g_builderTarget : firstFree();
            if (slot < 0) return util::notify("Every slot is used: Add More Slots on Loadouts first");
            const Loadout old = g_saved[size_t(slot)];
            for (const wmods::Kit& k : old.kits)
                if (std::find(lo.weapons.begin(), lo.weapons.end(), k.weapon) != lo.weapons.end()) lo.kits.push_back(k);
            if (old.hand && std::find(lo.weapons.begin(), lo.weapons.end(), old.hand) != lo.weapons.end()) lo.hand = old.hand;
            const std::string def = old.empty() ? util::fmt("Loadout %d", slot + 1) : old.name;
            ui::textInput("Name this loadout:", def, [slot, lo](const std::string& s) mutable {
                lo.name = cleanName(s, util::fmt("Loadout %d", slot + 1));
                g_saved[size_t(slot)] = lo;
                saveSaved();
                util::notify(i18n::tr("Saved \"%s\" in slot %d").c_str(), lo.name.c_str(), slot + 1);
            });
        });
        m.action("Start From What I Carry", "Fill the places with your current weapons.", [] {
            setSlots(current(game::me(), "").weapons);
            ui::refresh();
        });
        m.action("Clear Choices", "Every place back to Keep.", [] {
            for (int& v : g_slot) v = 0;
            ui::refresh();
        });
    };

    ui::get(g_savedMenu).rebuild = [](ui::Menu& m) {
        loadSaved();
        if (g_savedSel < 0 || g_savedSel >= kLoadoutMax || g_saved[size_t(g_savedSel)].empty()) return;
        const Loadout& lo = g_saved[size_t(g_savedSel)];
        m.title = lo.name;
        m.action("Equip", "Equips this loadout exactly as saved: weapons with full ammo, their parts and finishes, "
                 "and the one in your hands. Replaced weapons are removed, not dropped.",
                 [] { apply(g_saved[size_t(g_savedSel)], false); });
        m.action("Overwrite With What I Carry", "Replaces it with what you carry now, 1:1.", [] {
            saveInto(g_savedSel, g_saved[size_t(g_savedSel)].name);
        });
        m.link("Edit in Builder", g_builderMenu, "Change its weapons slot by slot; Save Back to Its Slot keeps the "
                                                 "parts of the ones that stay.",
               [] { g_builderTarget = g_savedSel; setSlots(g_saved[size_t(g_savedSel)].weapons); });
        m.action("Rename...", "Give it a new name.", [] {
            ui::textInput("New name:", g_saved[size_t(g_savedSel)].name, [](const std::string& s) {
                if (g_savedSel < 0 || g_saved[size_t(g_savedSel)].empty()) return;
                g_saved[size_t(g_savedSel)].name = cleanName(s, g_saved[size_t(g_savedSel)].name);
                saveSaved();
                ui::refresh();
            });
        });
        m.action("Delete", "Press twice to empty this slot.", [] {
            const double t = util::now();
            if (t > g_deleteArmed) { g_deleteArmed = t + 3.0; return util::notify("Press Delete again to confirm"); }
            g_deleteArmed = 0;
            const std::string n = g_saved[size_t(g_savedSel)].name;
            g_saved[size_t(g_savedSel)] = Loadout{};
            g_savedSel = -1;
            saveSaved();
            util::notify("Deleted \"%s\"", n.c_str());
            ui::pop();
        });
        // its weapons, each with what's on it
        for (uint32_t h : lo.weapons) {
            std::string what = i18n::tr("stock");
            for (const wmods::Kit& k : lo.kits)
                if (k.weapon == h) what = wmods::kitText(k);
            if (h == lo.hand) what += " " + i18n::tr("(in hand)");
            m.info(shownName(h), "", [what] { return what; });
        }
    };
}

void refillAll() {
    Ped p = game::me();
    for (const Weapon& w : g_all) fillAmmo(p, w.hash);
    WEAPON::_REFILL_AMMO_IN_CURRENT_PED_WEAPON(p);
}

// Camera ray: where the player's shot lands (the gameplay camera's line, as the crosshair is).
bool aimHit(Vector3* at, Entity* hitEnt) {
    Vector3 from = CAM::GET_GAMEPLAY_CAM_COORD();
    Vector3 d = game::rotToDir(CAM::GET_GAMEPLAY_CAM_ROT(2));
    Vector3 to = game::vec(from.x + d.x * 1000.f, from.y + d.y * 1000.f, from.z + d.z * 1000.f);
    int h = SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(from, to, -1, game::me(), 7);
    alignas(16) uint64_t hit[2] = {}, end[2] = {}, normal[2] = {}, ent[2] = {};
    uint32_t st = vh::invoke<uint32_t>(0xAEF704E212175383ull, h, hit, end, normal, ent, FALSE);
    if (st != 2 || !(hit[0] & 0xFF)) return false;
    memcpy(at, end, sizeof(Vector3));
    if (hitEnt) { hitEnt->a = ent[0]; hitEnt->b = ent[1]; }
    return true;
}

void onShotImpl();
void onShot() { onShotImpl(); }
void onShotImpl() {
    Vector3 at;
    Entity e;
    if (!aimHit(&at, &e)) return;
    Ped me = game::me();
    if (g_oneHit && e.valid() && ENTITY::IS_ENTITY_A_PED(e) && e != me)
        ENTITY::SET_ENTITY_HEALTH(e, 0, me, FALSE, FALSE);
    // Explosive / incendiary rounds never go off right next to you (a shot into a wall at arm's length).
    const Vector3 mc = game::coords(me);
    const float dx = at.x - mc.x, dy = at.y - mc.y, dz = at.z - mc.z;
    const bool tooClose = dx * dx + dy * dy + dz * dz < 3.0f * 3.0f * std::max(1.0f, g_explosionSize);
    if ((g_impact == 1 || g_impact == 2) && tooClose) return;
    switch (g_impact) {
    case 1: FIRE::ADD_EXPLOSION(at, g_explosionType, g_explosionSize, g_explosionSound ? TRUE : FALSE, FALSE, 1.0f); break;
    case 2: FIRE::START_SCRIPT_FIRE(at, 25.f, Any(0), 1.0f, 0); break;
    case 3:
        bookmarks::rememberSpot();
        game::teleport(game::mover(), game::vec(at.x, at.y, at.z + 1.0f));
        break;
    case 4:
        if (e.valid() && e != me && e != game::vehicle()) {
            Entity del = e;
            game::deleteEntity(del);
        }
        break;
    case 5:
        if (e.valid() && e != me) {
            Vector3 from = CAM::GET_GAMEPLAY_CAM_COORD();
            float dx = at.x - from.x, dy = at.y - from.y, dz = at.z - from.z, l = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (l > 0.01f) {
                const float f = 60.f / l;
                ENTITY::APPLY_FORCE_TO_ENTITY(e, 1, game::vec(dx * f, dy * f, dz * f + 10.f), game::vec(0, 0, 0), 0, FALSE, TRUE,
                                              TRUE, FALSE, TRUE);
            }
        }
        break;
    default: break;
    }
}

}  // namespace

bool infAmmo() { return g_infAmmo; }
void setInfAmmo(bool on) { g_infAmmo = on; g_noReload = on; }
bool explosiveAmmo() { return g_impact == 1; }
void setExplosiveAmmo(bool on) { g_impact = on ? 1 : 0; }

void testImpact(int mode) {
    int keep = g_impact;
    g_impact = mode;
    Vector3 at{};
    Entity e;
    bool ok = aimHit(&at, &e);
    util::log("lab: aim %s at %.1f %.1f %.1f ent %s", ok ? "hit" : "miss", at.x, at.y, at.z, e.valid() ? "yes" : "no");
    onShot();
    g_impact = keep;
}

// lab: wfit HASH MODE (0 keep, 1 swap, 2 store, 3 swap removing) and carry [on|off]
std::string giveWithFit(uint32_t w, int mode) {
    Ped p = game::me();
    const bool before = has(p, w);
    std::string why;
    const Fit fit = mode == 1 ? Fit::Swap : mode == 2 ? Fit::Store : mode == 3 ? Fit::SwapRemove : Fit::Keep;
    const bool ok = giveOne(p, w, fit, &why);
    return util::fmt("%s (had it before: %s) %s", ok ? "in the inventory" : "NOT added", before ? "yes" : "no", why.c_str());
}
std::string carryState(const std::string& arg) {
    validate();
    if (arg == "on") carry::raise(game::me());
    else if (arg == "off") carry::restore(game::me());
    carry::Limits l;
    std::string why;
    const bool sup = carry::supported(&why);
    if (!carry::read(game::me(), &l)) return util::fmt("carry: no limits read (%s)", sup ? "not a character inventory" : why.c_str());
    return util::fmt("carry: inventory %08X long %d, hand %d, third %d", uint32_t(l.inventory), l.longGuns, l.handguns, l.third);
}

std::string loadoutState() {
    Ped p = game::me();
    classify();
    std::string out;
    for (size_t i = 0; i < g_all.size(); ++i)
        if (carried(p, g_all[i].hash))
            out += util::fmt("%s%s [%s, class %d]", out.empty() ? "" : "; ", g_all[i].name.c_str(), kKindName[g_kind[i]], g_class[i]);
    return "loadout: " + (out.empty() ? std::string("nothing carried") : out);
}

std::string catalogLab() {
    validate();
    int ok = 0, no = 0;
    for (const CatWeapon& c : kCatalog) {
        const bool valid = WEAPON::IS_WEAPON_VALID(c.hash) != FALSE;
        (valid ? ok : no)++;
        util::log("wcat %08X %-30s %-22s valid %d group %08X carry class %d", c.hash, c.name, kCatNames[c.cat], valid ? 1 : 0,
                  valid ? WEAPON::GET_WEAPONTYPE_GROUP(c.hash) : 0u, valid ? carry::weaponClass(c.hash) : -1);
    }
    for (const CatVariant& v : kVariants)
        util::log("wcat variant %08X %-26s on %08X slot %08X%s", v.mod, v.name, v.base, v.slot, find(v.base) ? "" : " (gun not accepted)");
    return util::fmt("wcat: %d accepted, %d not; %zu unique variants listed", ok, no, g_variants.size());
}
std::string variantLab(uint32_t mod) {
    validate();
    const CatVariant* v = findVariant(mod);
    if (!v) return util::fmt("wvar: %08X isn't a unique variant KastCity knows", mod);
    const std::string r = giveVariant(game::me(), *v);
    return util::fmt("wvar %s: %s", v->name, r.empty() ? "part on" : ("stopped at " + r).c_str());
}

std::string inventory(const Ped& p) {
    validate();
    std::string out;
    int n = 0;
    for (const Weapon& w : g_all)
        if (WEAPON::HAS_PED_GOT_WEAPON(p, w.hash, 0, FALSE)) { out += w.name + ", "; ++n; }
    return util::fmt("%d: ", n) + out;
}

namespace {
// What a row says: the catalog's class, caliber, firing mode and maker, then the game's own description, all in the
// selected language when the game has it ("Service Pistol, 9mm, Semi-Auto, Klose. Popular, reliable pistol...").
std::string facts(const CatWeapon& c) {
    std::string s;
    for (const char* f : {c.cls, c.caliber, c.fire, c.maker})
        if (*f) s += (s.empty() ? "" : ", ") + i18n::name("weapon_label", f, f);
    return s;
}
std::string rowDesc(const Weapon& w) {
    std::string s = facts(*w.c);
    const std::string d = *w.c->desc ? i18n::nameHash("weapon_desc", w.hash, w.c->desc) : std::string();
    if (!s.empty() && !d.empty()) s += ". ";
    s += d;
    if (w.cat == kCatHidden) s = i18n::tr("In the game's files with no name and no shop: it may do little or nothing in your hands.");
    if (s.empty()) s = i18n::tr("Into your hands with full ammo.");
    return s;
}
void giveJob(uint32_t h, std::string nm) {
    jobs::post(util::fmt("Giving %s", nm.c_str()).c_str(), [h, nm] {
        bool held = true;
        if (!give(game::me(), h, true, &held)) return util::notify("The game didn't take the %s (the log says why)", nm.c_str());
        g_bodyAt = -1;
        if (held) util::notify("%s", nm.c_str());
        else util::notify("%s: it's yours, but the game won't put it in your hands here (try the weapon wheel)", nm.c_str());
    });
}
// and SET_CURRENT_PED_WEAPON and SET_CURRENT_PED_WEAPON_BY_GUID both leave you unarmed. Shown grayed out, with EXP.
bool noHands(uint32_t h) { return h == 0xD17E2826u; }  // Metal Detector: only the game's own metal detecting
void giveRow(ui::Menu& m, const Weapon& w) {
    const uint32_t h = w.hash;
    const std::string nm = shownName(h);
    if (noHands(h)) {
        m.info(nm, "The game only lets you hold this through its own metal detecting. It's given, but you can't hold "
                   "it yet.").exp();
        return;
    }
    const std::string cls = *w.c->cls ? i18n::name("weapon_label", w.c->cls, w.c->cls) : std::string();
    m.action(nm, rowDesc(w), [h, nm] { giveJob(h, nm); }).thing("weapon", util::fmt("%08X", h));
    if (!cls.empty()) m.val([cls] { return cls; });
}

// A named part for the weapon's base slot (see the inventory above: under each weapon, its base part in the weapon's
// own slot). KastCity gives the weapon, finds your copy of it under your character, gives the part to that weapon (the
// give block's GUID, vspawn::giveItemRawTo), then to you if that doesn't take, finds the part under your character and
// puts it on in that slot (_INVENTORY_EQUIP_ITEM_WITH_GUID), as the wardrobe puts a phone case on. Every step is logged
// ("weapons: variant"). The 15 Dec tests: a part given to the character is accepted (status 5) and lands nowhere.
// Not used: _ADD_INVENTORY_ITEM_TO_PED (0xCB938A84ADA7AA53, VISE's ped, item, slot, reason): it faulted in game
// (0xC0000005) and the game hung after it.
bool partOn(int inv, const uint64_t guid[2]) {
    PartRec r;
    return recOf(inv, guid, &r) && r.b[0x28] != 0;  // +0x28: worn / fitted
}
// Worker fiber. Returns "" when the part is on, else what stopped it.
std::string giveVariant(const Ped& p, const CatVariant& v) {
    if (!give(p, v.base, true)) return "gun";
    const int inv = INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED(p);
    if (inv == 0 || inv == -1) return "inventory";
    uint64_t ch[2];
    if (!characterNode(p, inv, ch)) {
        util::log("weapons: variant %s: no character node in inventory %d", v.name, inv);
        return "inventory";
    }
    Found gun, part;
    int copies = 0;
    if (!findUnder(inv, ch, v.base, &gun, 0x7A78C04Du, &copies) && !findUnder(inv, ch, v.base, &gun, 0, &copies)) {
        util::log("weapons: variant %s: the %08X isn't under your character", v.name, v.base);
        return "part";
    }
    PartRec br;  // what the weapon's base slot holds (logged)
    uint32_t baseItem = 0;
    for (uint32_t i = 0; recOf(inv, gun.guid, &br) && i < br.kids(); ++i) {
        PartRec k;
        if (childOf(inv, gun.guid, i, &k) && k.slot() == v.slot) { baseItem = k.item(); break; }
    }
    // writes it, the add request (Maxello1's #122) where the slot is full; then the standard base part taken off, so the
    // variant is the one you see (in game, 16 Dec: left on, the gun still showed the standard one).
    (void)part;
    std::string how;
    const std::string r = wmods::fit(p, v.base, v.mod, v.slot, &how);
    util::log("weapons: variant %s (%08X for %08X, slot %08X): part in slot %08X under %08X (%s), the base slot held %08X, %s", v.name,
              v.mod, v.base, v.slot, v.slot, v.base, how.empty() ? "on the weapon already" : how.c_str(), baseItem,
              r.empty() ? "on" : r.c_str());
    WEAPON::SET_CURRENT_PED_WEAPON(p, v.base, TRUE, 0, FALSE, FALSE, 0);
    if (r.empty()) wmods::redraw(p, v.base);  // the variant is what you see
    if (r.empty()) return "";
    return r == "equip" ? "equip" : "part";
}
void variantJob(const CatVariant* v) {
    const std::string nm = i18n::nameHash("weapon", v->mod, v->name), gun = shownName(v->base);
    jobs::post(util::fmt("Giving %s", nm.c_str()).c_str(), [v, nm, gun] {
        const std::string r = giveVariant(game::me(), *v);
        g_bodyAt = -1;
        if (r.empty()) util::notify("%s", nm.c_str());
        else if (r == "gun") util::notify("The game didn't take the %s (the log says why)", gun.c_str());
        else if (r == "inventory") util::notify("%s: only Jason and Lucia keep weapon parts", nm.c_str());
        else util::notify("%s given; the game wouldn't fit the %s part (the log says why)", gun.c_str(), nm.c_str());
    });
}
void variantRow(ui::Menu& m, const CatVariant& v) {
    const std::string nm = i18n::nameHash("weapon", v.mod, v.name), gun = shownName(v.base);
    std::string d = *v.desc ? i18n::nameHash("weapon_desc", v.mod, v.desc)
                  : v.kind == 1 ? i18n::tr("A story signature.")
                                : i18n::tr("Named for who carries it in the story: a person, a gang or an agency.");
    d += " " + util::fmt(i18n::tr("Gives the %s and fits its part.").c_str(), gun.c_str());
    const CatVariant* vp = &v;
    const std::string kind = v.kind == 0 ? i18n::tr("Shop Exclusive") : v.kind == 1 ? i18n::tr("Story") : i18n::tr("Named");
    m.action(nm, d, [vp] { variantJob(vp); }).val([kind] { return kind; }).thing("weapon_variant", util::fmt("%08X", v.mod));
}
}  // namespace

int buildMenu() {
    int id = ui::create("Weapons", "weapons");
    favorites::addKind("weapon", "Weapons", "Your favorite weapons: Enter gives one, as from Give Weapons.", [](ui::Menu& m, const std::string& id) {
        validate();
        const uint32_t h = uint32_t(strtoul(id.c_str(), nullptr, 16));
        for (const Weapon& w : g_all)
            if (w.hash == h) { giveRow(m, w); return true; }
        return false;
    });
    favorites::addKind("weapon_variant", "Unique Variants", "Your favorite unique variants: Enter gives the weapon and fits its part.",
                       [](ui::Menu& m, const std::string& id) {
        validate();
        const uint32_t h = uint32_t(strtoul(id.c_str(), nullptr, 16));
        for (const CatVariant* v : g_variants)
            if (v->mod == h) { variantRow(m, *v); return true; }
        return false;
    });
    buildLoadoutMenus();
    int giveM = ui::create("Give Weapons", "give_weapons");
    g_catMenu = ui::create("Category", "weapon_category");
    g_varMenu = ui::create("Unique Variants", "weapon_variants");
    g_varGunPage = ui::create("Variants", "weapon_variants_of");
    g_makerMenu = ui::create("By Manufacturer", "weapon_makers");
    g_makerPage = ui::create("Manufacturer", "weapon_maker");
    int ammo = ui::create("Ammo", "ammo");
    int gun = ui::create("Bullets & Gun Modes", "gun_modes");
    int aim = aimassist::buildMenu();
    const int customize = wmods::buildMenu();

    ui::get(id)
        .link("Loadouts", g_loadoutsMenu,
              "What you carry: 2 long guns, 2 handguns, melee and a throwable. Presets, your own loadouts and a "
              "builder. Nothing gets dropped.")
        .link("Give Weapons", giveM, "Every weapon in the game, hidden ones too, by category or maker, plus unique "
              "variants. Given with full ammo; if that slot is full one is replaced, never dropped.")
        .link("Customize Weapons", customize, "Every part, finish, color and camo for your weapons, fitted the "
              "game's way. Stock, best-stat and random setups, saved weapons, No Spread and No Recoil.")
        .markNew("0.13.0")
        .link("Ammo", ammo, "Refill, infinite ammo, no reload.")
        .link("Bullets & Gun Modes", gun, "Explosive and incendiary rounds, teleport / delete / force guns, one-hit kills.")
        .link("Aim Assist", aim, "Your shots go to the person nearest the crosshair: silent aim inside a circle, "
              "with target filters and a line-of-sight check.")
        .markNew("0.12.1")
        .action("Drop Current Weapon", "Drops the weapon in your hands.", [] {
            WEAPON::MAKE_PED_DROP_WEAPON(game::me(), TRUE, 0, FALSE, FALSE);
        })
        .info("Current Weapon", "What you're holding.", [] {
            uint32_t w = currentWeapon(game::me());
            validate();
            const Weapon* k = find(w);
            return k ? shownName(w) : (w == kUnarmed ? i18n::tr("Unarmed") : util::fmt("0x%08X", w));
        });

    ui::get(giveM).rebuild = [](ui::Menu& m) {
        validate();
        m.action("Search Weapons", "Find any weapon or unique variant by typing its name.", [] { search::openIn("Weapons"); })
            .val([] { return std::string("/"); })
            .markNew("0.13.0");
        for (int k : g_cats) {
            int n = 0;
            for (const Weapon& w : g_all) n += w.cat == k;
            const char* desc = k == kCatStory ? "The versions story missions and NPCs carry: no maker of their own, or a type of their own."
                             : k == kCatHidden ? "In the game's files with no name and no shop. They may do little or nothing in your hands."
                                               : "";
            m.link(i18n::name("category", kCatNames[k], kCatNames[k]), g_catMenu,
                   *desc ? std::string(i18n::tr(desc)) : util::fmt(i18n::tr("%d weapons.").c_str(), n), [k] { g_cat = k; })
                .val([n] { return util::fmt("%d", n); });
            if (k >= kCatStory) m.exp();
            if (k >= kCatStory || k == 9 || k >= 13) m.markNew("0.13.0");  // Special Guns, Sports & Toys, Gadgets, Story, Hidden
        }
        m.link("Unique Variants", g_varMenu,
               "Every one-of-a-kind weapon by the gun it's built on: shop exclusives (The Silver 1922...), story "
               "signatures and named ones (Raul's 1922...). Gives the gun, then fits its part.")
            .val([] { return util::fmt("%zu", g_variants.size()); })
            .markNew("0.13.0");
        m.link("By Manufacturer", g_makerMenu, "Every gun by the company that makes it, with its unique variants.")
            .markNew("0.13.0");
        m.info("Weapons Found", "From the game's own item catalog: the weapons this game accepts, of all it defines.",
               [] { return util::fmt("%zu / %zu", g_all.size(), g_all.size() + size_t(g_rejected)); });
    };
    search::addSource("Weapons", [](ui::Menu& m, const std::string& q) {
        validate();
        const std::string l = util::lower(util::trim(q));
        if (l.empty()) return;
        for (const Weapon& w : g_all) {
            const std::string nm = shownName(w.hash);
            if (util::lower(nm).find(l) == std::string::npos && util::lower(w.name).find(l) == std::string::npos) continue;
            giveRow(m, w);
            m.items.back().label = nm;
        }
        // The unique variants (their pages are shared, one per weapon, so Search All doesn't index them)
        for (const CatVariant* v : g_variants) {
            const std::string nm = i18n::nameHash("weapon", v->mod, v->name);
            if (util::lower(nm).find(l) == std::string::npos && util::lower(v->name).find(l) == std::string::npos) continue;
            variantRow(m, *v);
            m.items.back().label = nm;
        }
    });
    ui::get(g_catMenu).rebuild = [](ui::Menu& m) {
        validate();
        if (g_cat < 0 || g_cat >= kCatCount) return;
        m.title = i18n::name("category", kCatNames[g_cat], kCatNames[g_cat]);
        for (const Weapon& w : g_all)
            if (w.cat == g_cat) giveRow(m, w);
    };
    ui::get(g_varMenu).rebuild = [](ui::Menu& m) {
        validate();
        std::vector<uint32_t> guns;  // in catalog order (g_variants is sorted by its weapon)
        for (const CatVariant* v : g_variants)
            if (std::find(guns.begin(), guns.end(), v->base) == guns.end()) guns.push_back(v->base);
        for (uint32_t g : guns) {
            int n = 0;
            std::string names;
            for (const CatVariant* v : g_variants)
                if (v->base == g) names += std::string(n++ ? ", " : "") + i18n::nameHash("weapon", v->mod, v->name);
            m.link(shownName(g), g_varGunPage, names, [g] { g_varGun = g; }).val([n] { return util::fmt("%d", n); });
        }
        if (g_variants.empty()) m.info("Unique Variants", "None of their guns are weapons in this build.", [] { return std::string("0"); });
    };
    ui::get(g_varGunPage).rebuild = [](ui::Menu& m) {
        validate();
        m.title = shownName(g_varGun);
        for (const CatVariant* v : g_variants)
            if (v->base == g_varGun) variantRow(m, *v);
    };
    ui::get(g_makerMenu).rebuild = [](ui::Menu& m) {
        validate();
        for (size_t i = 0; i < g_makers.size(); ++i) {
            int n = 0;
            for (const Weapon& w : g_all) n += g_makers[i] == w.c->maker;
            const int idx = int(i);
            m.link(i18n::name("weapon_label", g_makers[i], g_makers[i]), g_makerPage, util::fmt(i18n::tr("%d weapons.").c_str(), n),
                   [idx] { g_maker = idx; })
                .val([n] { return util::fmt("%d", n); });
        }
    };
    ui::get(g_makerPage).rebuild = [](ui::Menu& m) {
        validate();
        if (g_maker < 0 || g_maker >= int(g_makers.size())) return;
        const std::string mk = g_makers[size_t(g_maker)];
        m.title = i18n::name("weapon_label", mk, mk);
        for (const Weapon& w : g_all)
            if (mk == w.c->maker) giveRow(m, w);
        for (const CatVariant* v : g_variants) {
            const Weapon* b = find(v->base);
            if (b && mk == b->c->maker) variantRow(m, *v);
        }
    };

    ui::get(ammo)
        .action("Refill All Ammo", "Max ammo for every weapon.", [] { validate(); refillAll(); ::ammo::refillAll(); util::notify("Ammo refilled"); })
        .toggle("Infinite Ammo", &g_infAmmo, "Keeps the weapon in your hands full.")
        .toggle("No Reload", &g_noReload, "Bottomless magazine.", [] {
            if (!g_noReload) WEAPON::SET_PED_INFINITE_AMMO_CLIP(game::me(), FALSE);
        })
        // SET_AMMO_IN_CLIP crashes the game), so the game's ammo records are written instead (ammo.cpp). Infinite Ammo
        // and No Reload go off first, or they'd fill it straight back.
        .action("Remove All Ammo", "Empties every gun you carry, magazine included. Throwables are left alone. Turns "
                                   "Infinite Ammo and No Reload off.", [] {
            g_infAmmo = false;
            g_noReload = false;
            WEAPON::SET_PED_INFINITE_AMMO_CLIP(game::me(), FALSE);
            ::ammo::removeAll();
        })
        ;

    ui::get(gun)
        .list("Impact Effect", &g_impact, kImpactNames, "What happens where your shots land.")
        .integer("Explosion Type", &g_explosionType, 0, 80, 1, "%d", "The game's explosion type for Explosive rounds.")
        .real("Explosion Size", &g_explosionSize, 0.1f, 10.f, 0.1f, "%.1fx", "Explosion scale.")
        .toggle("Explosion Sound", &g_explosionSound, "Audible explosions.")
        .toggle("One-Hit Kills", &g_oneHit, "Any ped you shoot dies at once.");
    wmods::gunplayRows(ui::get(gun));
    return id;
}

void tick(double now) {
    Ped p = game::me();
    if (!p.valid()) return;
    if (!g_validated && models::validationDone()) validate();  // once, after the model checks
    if (g_noReload) WEAPON::SET_PED_INFINITE_AMMO_CLIP(p, TRUE);
    wmods::tick(now);  // No Spread / No Recoil (Gamen0ut's #242)
    if (g_infAmmo && now >= g_nextAmmo) {
        g_nextAmmo = now + 0.25;
        uint32_t w = currentWeapon(p);
        if (w && w != kUnarmed) fillAmmo(p, w);
    }
    if ((g_impact || g_oneHit) && now >= g_nextImpact && PED::IS_PED_SHOOTING(p)) {
        g_nextImpact = now + 0.08;
        onShot();
    }
}

std::vector<uint32_t> carriedList(const Ped& p) { return game::exists(p) ? carriedAll(p) : std::vector<uint32_t>{}; }
bool giveTo(const Ped& p, uint32_t w) { return game::exists(p) && give(p, w, false); }
bool valid(uint32_t w) { return w && w != kUnarmed && WEAPON::IS_WEAPON_VALID(w); }
std::string label(uint32_t w) {
    validate();
    return find(w) ? shownName(w) : std::string();
}
void giveMe(uint32_t w) {
    const std::string nm = label(w).empty() ? util::fmt("0x%08X", w) : label(w);
    jobs::post(util::fmt("Giving %s", nm.c_str()).c_str(), [w, nm] {
        if (give(game::me(), w, true)) { g_bodyAt = -1; util::notify("%s", nm.c_str()); }
        else util::notify("The game didn't take the %s (the log says why)", nm.c_str());
    });
}
int variantsMenu() { return g_varMenu; }
int variantsOf(uint32_t gun, int* count) {
    validate();
    int n = 0;
    for (const CatVariant* v : g_variants) n += v->base == gun;
    if (count) *count = n;
    g_varGun = gun;
    return g_varGunPage;
}
std::vector<std::pair<uint32_t, std::string>> findWeapons(const std::string& text, size_t most) {
    validate();
    std::vector<std::pair<uint32_t, std::string>> out;
    std::vector<std::string> words;
    for (const std::string& t : util::split(util::lower(util::trim(text)), ' ')) if (!t.empty()) words.push_back(t);
    if (words.empty()) return out;
    for (const Weapon& w : g_all) {
        const std::string n = shownName(w.hash), l = util::lower(n), e = util::lower(w.name);
        bool all = true;
        for (const std::string& t : words) if (l.find(t) == std::string::npos && e.find(t) == std::string::npos) { all = false; break; }
        if (all) out.emplace_back(w.hash, n);
        if (out.size() >= most) break;
    }
    return out;
}
}  // namespace weapons

// === KastCity Unit: ammo ===
namespace ammo {
namespace {
constexpr uint64_t kPoolClasses[] = {0x065FB960, 0x06650250};  // the pool's classes seen: pistol (Girardi ES9), rifle (Duke 556)
constexpr uint64_t kPlayerRva = 0x0AB56E38;  // the local player's entity (wallet.cpp kInfoRva)
constexpr uint64_t kImageSize = 0x0B06D000;
constexpr uint64_t kStride = 0x11D0;          // pool object to pool object
constexpr uint64_t kHashOff = 0xE90, kCountOff = 0x1198, kRecPtrOff = 0x11A8, kOwnerOff = 0x11C8;  // in a pool object
constexpr uint64_t kOwnerEntityOff = 0x70, kRecFromPtr = 0x10;
constexpr int kMaxMisses = 64;                // slots without an object in a row before the walk stops
constexpr int kMaxSlots = 4096;               // a walk never keeps more (a runaway walk through other memory)
#if defined(_WIN32) && defined(_MSC_VER)
constexpr uintptr_t kScanFrom = 0x10000, kScanTo = 0x10000000000ull;  // the pool was at ~10 GB; heaps beyond 1 TB are skipped
#else
constexpr uintptr_t kScanFrom = 0x10000, kScanTo = ~uintptr_t(0);    // simulator: its test memory, wherever it is
#endif
constexpr size_t kChunk = 0x10000;
constexpr double kBudget = 0.004;  // seconds of each frame the search may use

// ---- memory access: guarded in the game (no C++ objects in these functions: SEH rules), plain in the simulator ------
#if defined(_WIN32) && defined(_MSC_VER)
bool peek(uintptr_t src, void* dst, size_t n) {
    __try {
        memcpy(dst, reinterpret_cast<const void*>(src), n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool swap32(uintptr_t at, uint32_t want, uint32_t put) {
    __try {
        return uint32_t(InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(at), LONG(put), LONG(want))) == want;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
// The first 16-byte-aligned qword equal to a or b in [p, p + len): its offset, -1 none, -2 the memory faulted.
int64_t scanChunk(uintptr_t p, size_t len, uint64_t a, uint64_t b) {
    __try {
        const uint64_t* d = reinterpret_cast<const uint64_t*>(p);
        for (size_t i = 0; i < len / 8; i += 2)
            if (d[i] == a || d[i] == b) return int64_t(i * 8);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -2;
    }
    return -1;
}
bool region(uintptr_t at, uintptr_t* end, bool* search) {
    MEMORY_BASIC_INFORMATION mi{};
    if (!VirtualQuery(reinterpret_cast<const void*>(at), &mi, sizeof mi)) return false;
    *end = reinterpret_cast<uintptr_t>(mi.BaseAddress) + mi.RegionSize;
    *search = mi.State == MEM_COMMIT && mi.Type != MEM_IMAGE && (mi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE)) &&
              !(mi.Protect & (PAGE_GUARD | PAGE_NOACCESS));
    return *end > at;
}
uintptr_t imageBase() { return reinterpret_cast<uintptr_t>(getGameBase()); }
#else
// Simulator: only the memory a test hands in (setTestMemory) can be read, written or searched; anything else reads as
// unmapped, as a fault would in the game.
std::vector<std::pair<uintptr_t, uintptr_t>> g_testMemory;  // [from, to), the first one the image
bool inTest(uintptr_t p, size_t n) {
    for (auto& r : g_testMemory)
        if (p >= r.first && p + n <= r.second) return true;
    return false;
}
bool peek(uintptr_t src, void* dst, size_t n) {
    if (!inTest(src, n)) return false;
    memcpy(dst, reinterpret_cast<const void*>(src), n);
    return true;
}
bool swap32(uintptr_t at, uint32_t want, uint32_t put) {
    return inTest(at, 4) && __sync_bool_compare_and_swap(reinterpret_cast<volatile uint32_t*>(at), want, put);
}
int64_t scanChunk(uintptr_t p, size_t len, uint64_t a, uint64_t b) {
    if (!inTest(p, len)) return -2;
    const uint64_t* d = reinterpret_cast<const uint64_t*>(p);
    for (size_t i = 0; i < len / 8; i += 2)
        if (d[i] == a || d[i] == b) return int64_t(i * 8);
    return -1;
}
bool region(uintptr_t at, uintptr_t* end, bool* search) {  // the image isn't searched, as in the game (MEM_IMAGE)
    uintptr_t next = 0;
    for (size_t i = 1; i < g_testMemory.size(); ++i) {
        const auto& r = g_testMemory[i];
        if (at >= r.first && at < r.second) { *end = r.second; *search = true; return true; }
        if (r.first > at && (!next || r.first < next)) next = r.first;
    }
    if (!next) return false;
    *end = next;
    *search = false;
    return true;
}
uintptr_t imageBase() { return g_testMemory.empty() ? 0 : g_testMemory[0].first; }
#endif

template <class T> bool read(uintptr_t at, T* out) { return at >= kScanFrom && peek(at, out, sizeof(T)); }

uintptr_t g_base = 0;
uintptr_t g_anchor = 0;         // the pool object the search found: the pool is still there while it holds that object
std::vector<uintptr_t> g_slots;  // the pool's objects, from the last walk
struct Emptied { uintptr_t slot; uint32_t hash; };
std::vector<Emptied> g_emptied;  // what Remove All Ammo emptied: the records the natives can't fill again
std::vector<uintptr_t> g_saidOdd; // records logged as not looking like ammo (once each)
bool g_busy = false;
bool g_searchedOnce = false;    // this session's first search has been said
double g_searchedAt = -1e9;     // when the last search ended
uint64_t g_imgSize = kImageSize;

uint64_t liveImageSize(uintptr_t base) {
    uint32_t pe = 0, sz = 0;
    if (base && read(base + 0x3C, &pe) && pe >= 0x40 && pe <= 0x1000 && read(base + pe + 0x18 + 0x38, &sz) && sz >= kImageSize)
        return sz;
    return kImageSize;
}

bool supported(bool loud) {
    if (getGameVersion() != KASTCITY_GAME_BUILD) {
        if (loud) util::notify("Remove All Ammo: needs game build 1.0.2.1");
        return false;
    }
    if (!g_base) {
        g_base = imageBase();
        g_imgSize = liveImageSize(g_base);
    }
    uint64_t first = 0;  // the pistol class's first function must be in the game image
    if (!g_base || !read(g_base + kPoolClasses[0], &first) || first < g_base || first >= g_base + g_imgSize) {
        if (loud) util::notify("Remove All Ammo: the game's weapon data can't be read");
        g_base = 0;
        return false;
    }
    return true;
}

// A pool object of any class: its first qword points into the game image. The owner and record checks decide.
bool isSlot(uintptr_t v) {
    uint64_t q = 0;
    return read(v, &q) && q >= g_base && q < g_base + g_imgSize;
}
bool isAnchor(uintptr_t v) {  // an object of a class the search looks for
    uint64_t q = 0;
    if (!v || !read(v, &q)) return false;
    for (uint64_t c : kPoolClasses)
        if (q == g_base + c) return true;
    return false;
}

// From one object, every object of the pool: back and forward by the stride, until kMaxMisses in a row aren't objects.
// An unreadable slot is a miss, not the end: the pool's block can have pages not in use between slots in use (#120's
// first walk stopped after 22 slots; slots further on had been seen in use, 2026-12-12).
std::vector<uintptr_t> walk(uintptr_t v) {
    std::vector<uintptr_t> out;
    for (int dir : {-1, 1}) {
        int misses = 0;
        for (uintptr_t s = dir < 0 ? v - kStride : v; misses < kMaxMisses && s > kScanFrom && int(out.size()) < kMaxSlots;
             s += dir * int64_t(kStride)) {
            if (isSlot(s)) { out.push_back(s); misses = 0; }
            else ++misses;
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

// The player's weapon in pool object o: its record (the total's address), weapon hash, and magazine size / magazine /
// total; false if o isn't the player's, isn't a weapon, or the record doesn't look like ammo.
struct Mine {
    uintptr_t rec = 0;
    uint32_t hash = 0, size = 0, mag = 0, total = 0;
};
bool mine(uintptr_t o, uint64_t player, Mine* m) {
    uint64_t owner = 0, recPtr = 0, entity = 0;
    if (!isSlot(o) || !read(o + kOwnerOff, &owner) || !owner || !read(owner - kOwnerEntityOff, &entity) || entity != player)
        return false;
    if (!read(o + kRecPtrOff, &recPtr) || !recPtr || !read(o + kHashOff, &m->hash) || !m->hash) return false;
    m->rec = uintptr_t(recPtr) + kRecFromPtr;
    uint32_t r[4] = {};  // magazine size, 0, magazine, total
    if (m->rec < kScanFrom || !peek(m->rec - 0xC, r, sizeof r)) return false;
    m->size = r[0], m->mag = r[2], m->total = r[3];
    if (m->size > 10000 || m->mag > m->size || m->total > 1000000 || m->total < m->mag) {
        if (std::find(g_saidOdd.begin(), g_saidOdd.end(), m->rec) == g_saidOdd.end()) {
            g_saidOdd.push_back(m->rec);
            util::log("ammo: object %p (weapon %08X): record %p doesn't look like ammo (size %u, magazine %u, total %u): left alone",
                      reinterpret_cast<void*>(o), m->hash, reinterpret_cast<void*>(m->rec), m->size, m->mag, m->total);
        }
        return false;
    }
    return true;
}
// A gun the game knows, not a throwable (at 0 a throwable is taken away).
bool gun(uint32_t hash) {
    return WEAPON::IS_WEAPON_VALID(hash) && WEAPON::GET_WEAPONTYPE_GROUP(hash) != util::joaat("GROUP_THROWN");
}
uint64_t playerEntity() {
    uint64_t p = 0;
    return read(g_base + kPlayerRva, &p) ? p : 0;
}

// The pool walked from the anchor: how many of the player's weapons it holds.
int walkPool() {
    g_slots = walk(g_anchor);
    const uint64_t player = playerEntity();
    int n = 0;
    Mine m;
    for (uintptr_t o : g_slots) n += player && mine(o, player, &m);
    return n;
}

// The pool with the player's weapons: the known one, walked again, if it still holds them; otherwise a search (worker
// fiber, about kBudget of each frame) that goes on until a pool with at least one of them turns up.
bool findPool() {
    if (isAnchor(g_anchor)) {
        if (walkPool() > 0) return true;
        // The known pool holds none of your weapons now: after a load it moved; or you carry none. A search again, but
        // not more than once a minute (with no weapons every press would search for seconds).
        if (util::now() - g_searchedAt < 60.0) return false;
    }
    if (!g_searchedOnce) util::notify("Remove All Ammo: looking for your weapons (a few seconds, the first time only)");
    g_searchedOnce = true;
    g_anchor = 0;
    g_slots.clear();
    g_emptied.clear();  // a new pool: the old slots mean nothing
    const uint64_t a = g_base + kPoolClasses[0], b = g_base + kPoolClasses[1];
    const double t0 = util::now();
    double slice = t0;
    size_t searched = 0;
    int pools = 0;
    uintptr_t skipFrom = 0, skipTo = 0;  // the last pool walked, not looked through again
    uintptr_t at = kScanFrom, end = 0;
    bool search = false;
    while (at < kScanTo && region(at, &end, &search)) {
        for (uintptr_t p = search ? at : end; p < end && p < kScanTo;) {
            const size_t len = size_t(std::min<uintptr_t>(kChunk, end - p));
            const int64_t off = scanChunk(p, len, a, b);
            if (off < 0) {
                searched += len;
                p += len;
            } else {
                const uintptr_t hit = p + uintptr_t(off);
                p = hit + 16;  // on from just after it
                if (hit >= skipFrom && hit < skipTo) continue;
                g_anchor = hit;
                const int n = walkPool();
                ++pools;
                if (n > 0) {
                    g_searchedAt = util::now();
                    util::log("ammo: weapon pool at %p: %zu object(s), %d of them yours; searched %zu MB in %.1f s", reinterpret_cast<void*>(hit),
                              g_slots.size(), n, searched >> 20, util::now() - t0);
                    return true;
                }
                skipFrom = g_slots.empty() ? hit : g_slots.front();
                skipTo = g_slots.empty() ? hit + 16 : g_slots.back() + kStride;
                g_anchor = 0;
                g_slots.clear();
            }
            if (util::now() - slice >= kBudget) {
                WAIT(0);
                slice = util::now();
            }
        }
        at = end;
    }
    g_searchedAt = util::now();
    util::log("ammo: none of your weapons found (%d pool(s) without them; searched %zu MB in %.1f s)", pools, searched >> 20, util::now() - t0);
    return false;
}

// The 16-bit copy of the total in the object's high half of kCountOff (it followed the total: 97, 295, 100, 300).
void setCount(uintptr_t o, uint32_t total) {
    uint32_t d = 0;
    if (read(o + kCountOff, &d) && (d >> 16) != (total & 0xFFFF)) swap32(o + kCountOff, d, (d & 0xFFFF) | (total << 16));
}

// One record to magazine / total: the total first when it goes down (never below the magazine meanwhile), the magazine
// first when it goes up. True if anything was written.
bool writeRec(uintptr_t o, const Mine& m, uint32_t mag, uint32_t total) {
    if (mag == m.mag && total == m.total) return false;
    bool a, b;
    if (total < m.total) { a = swap32(m.rec, m.total, total); b = swap32(m.rec - 4, m.mag, mag); }
    else { b = swap32(m.rec - 4, m.mag, mag); a = swap32(m.rec, m.total, total); }
    if (a) setCount(o, total);
    util::log("ammo: weapon %08X: %u / %u -> %u / %u %s", m.hash, m.mag, m.total, mag, total, a && b ? "ok" : "(changed meanwhile)");
    return a || b;
}

// Full: the game's max ammo for the weapon (never less than it holds now: a pickup may have raised it), a full magazine.
bool full(const Ped& p, const Mine& m, uint32_t* mag, uint32_t* total) {
    int mx = 0;
    vh::invoke<uint64_t>(0x85DF36CC23E9EDD3ull, p, &mx, m.hash);  // GET_MAX_AMMO(ped, int*, weapon)
    if (mx <= 0 || mx > 100000) return false;
    *total = std::max<uint32_t>(uint32_t(mx), m.total);
    *mag = std::min(m.size, *total);
    return true;
}

// The weapons Remove All Ammo emptied, to full again (all of them, or only `hash`). No search: nothing else needs it.
int refillEmptied(uint32_t hash) {
    if (g_emptied.empty() || !g_base) return 0;
    const Ped p = game::me();
    const uint64_t player = playerEntity();
    if (!player || !game::exists(p)) return 0;
    int n = 0;
    for (const Emptied& e : g_emptied) {
        if (hash && e.hash != hash) continue;
        Mine m;
        uint32_t mag = 0, total = 0;
        if (!mine(e.slot, player, &m) || m.hash != e.hash) continue;  // gone, or the slot holds another weapon now
        if (full(p, m, &mag, &total) && total > m.total && writeRec(e.slot, m, mag, total)) ++n;
    }
    return n;
}

bool start(const char* label, std::function<void()> fn) {
    if (g_busy) { util::notify("Remove All Ammo: still looking for your weapons, a moment"); return false; }
    g_busy = true;
    if (!jobs::post(label, [fn] {
            fn();
            g_busy = false;
        })) {
        g_busy = false;
        return false;
    }
    return true;
}
}  // namespace

void removeAll() {
    if (!supported(true)) return;
    start("Removing all ammo", [] {
        int found = 0, n = 0, left = 0;
        if (findPool()) {
            const uint64_t player = playerEntity();
            for (uintptr_t o : g_slots) {
                Mine m;
                if (!mine(o, player, &m)) continue;
                ++found;
                if (!gun(m.hash)) { ++left; continue; }  // a throwable stays (at 0 it would be gone)
                if (std::none_of(g_emptied.begin(), g_emptied.end(), [&](const Emptied& e) { return e.slot == o; })) g_emptied.push_back({o, m.hash});
                n += writeRec(o, m, 0, 0);
            }
        }
        util::log("ammo: %d of your %d weapon(s) emptied, %d left alone (%zu pool object(s))", n, found, left, g_slots.size());
        if (!found) util::notify("Remove All Ammo: your weapons weren't found");
        else if (n == 1) util::notify("Ammo removed from 1 weapon");
        else if (n) util::notify("Ammo removed from %d weapons", n);
        else util::notify("No ammo to remove");
    });
}

int refillAll() { return supported(false) ? refillEmptied(0) : 0; }
void topUp(const Ped& p, uint32_t hash) {
    if (g_emptied.empty() || !hash || p != game::me()) return;  // nothing emptied: the natives do it
    refillEmptied(hash);
}

#if !(defined(_WIN32) && defined(_MSC_VER))
// Simulator only: the game image (first) and the memory searched (the rest).
void setTestMemory(const std::vector<std::pair<const void*, size_t>>& parts) {
    g_testMemory.clear();
    for (auto& [p, n] : parts) g_testMemory.push_back({reinterpret_cast<uintptr_t>(p), reinterpret_cast<uintptr_t>(p) + n});
    g_base = 0;
    g_anchor = 0;
    g_slots.clear();
    g_emptied.clear();
    g_saidOdd.clear();
    g_searchedOnce = false;
}
#endif
}  // namespace ammo

// === KastCity Unit: carry ===
namespace carry {

#if defined(_WIN32) && defined(_MSC_VER)
namespace {
constexpr uint32_t kImageSize = 0x0B06D000u;
constexpr uint64_t kManagerRva = 0x0A922BD8;   // CInventoryManager*
constexpr uint64_t kLookupRva = 0x00B44D50;    // CInventory* (manager, int id), takes the manager's own lock
constexpr uint64_t kWeaponPart = 0x190;
constexpr uint64_t kLong = 0x234, kShort = 0x238, kThird = 0x244;  // the three limits; the rest of the block is read as a whole
constexpr uint64_t kDefinitionRva = 0x00081790;  // item definition* (uint32 hash)
constexpr uint64_t kInvFromPed = 0x5C09919CEC2DCB5Dull;   // INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED
constexpr uint64_t kSetLongLimit = 0x8534B36C6846E0EFull;  // INVENTORY::_SET_LONGARM_CARRY_LIMIT(int inventory, int limit)

struct Sig { uint32_t rva; uint8_t n; uint8_t b[24]; };
// Every offset above, as the game's own instructions use it.
const Sig kSigs[] = {
    // _SET_LONGARM_CARRY_LIMIT's body: lookup(manager at 0x0A922BD8, id), then the long-gun setter on +0x190
    {0x04AA1460, 22, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x89, 0xD6, 0x89, 0xCA, 0x48, 0x8B, 0x0D, 0x67, 0x17, 0xE8, 0x05,
                      0xE8, 0xDA, 0x38, 0x0A, 0xFC}},
    {0x04AA147E, 7, {0x48, 0x8D, 0x8F, 0x90, 0x01, 0x00, 0x00}},
    // the lookup itself
    {0x00B44D50, 14, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8D, 0xB1, 0x00, 0x78, 0x00, 0x00}},
    // the setters: mov eax,[rcx+0x24C] ... mov [rsi+0x234],ecx / mov eax,[rcx+0x250] ... mov [rsi+0x238],ecx
    {0x01AAC8E4, 6, {0x8B, 0x81, 0x4C, 0x02, 0x00, 0x00}},
    {0x01AAC907, 6, {0x89, 0x8E, 0x34, 0x02, 0x00, 0x00}},
    {0x01AACA14, 6, {0x8B, 0x81, 0x50, 0x02, 0x00, 0x00}},
    {0x01AACA37, 6, {0x89, 0x8E, 0x38, 0x02, 0x00, 0x00}},
    // the room check: sub edi,[rsi+0x234] / [rsi+0x238] / [rsi+0x244]
    {0x01614BF8, 6, {0x2B, 0xBE, 0x34, 0x02, 0x00, 0x00}},
    {0x01614C39, 6, {0x2B, 0xBE, 0x38, 0x02, 0x00, 0x00}},
    {0x01614CD4, 6, {0x2B, 0xBE, 0x44, 0x02, 0x00, 0x00}},
    // the definition lookup, and the room check reading the class from it: mov r14,[rdx+0x28] / mov rax,[r14+0x10] ... mov eax,[rax+0x30]
    {0x00081790, 16, {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x85, 0xC9, 0x0F}},
    {0x01614B68, 4, {0x4C, 0x8B, 0x72, 0x28}},
    {0x01614BC0, 12, {0x49, 0x8B, 0x46, 0x10, 0xBF, 0xFF, 0xFF, 0xFF, 0xFF, 0x8B, 0x40, 0x30}},
    // the default table the limits are filled from: 0, 2, 2, 2, 2, 1, 1, 50
    {0x0616ED20, 24, {0, 0, 0, 0, 2, 0, 0, 0, 2, 0, 0, 0, 2, 0, 0, 0, 2, 0, 0, 0, 1, 0, 0, 0}},
};

using LookupFn = uint64_t(__fastcall*)(uint64_t manager, int id);
using DefinitionFn = uint64_t(__fastcall*)(uint32_t hash);

uint64_t g_base = 0;
int g_state = 0;  // 0 not checked, 1 usable, -1 not usable
bool g_faulted = false;
std::string g_why;

bool readable(uint64_t p, size_t n) {
    if (p < 0x10000 || p + n < p) return false;
    MEMORY_BASIC_INFORMATION mi;
    for (uint64_t q = p & ~0xFFFull; q < p + n; q += 0x1000)
        if (!VirtualQuery(reinterpret_cast<void*>(q), &mi, sizeof(mi)) || mi.State != MEM_COMMIT ||
            (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(mi.Protect & 0xEE))
            return false;
    return true;
}
bool writable(uint64_t p, size_t n) {
    if (!readable(p, n)) return false;
    MEMORY_BASIC_INFORMATION mi;
    return VirtualQuery(reinterpret_cast<void*>(p), &mi, sizeof(mi)) &&
           (mi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
}
bool peek(uint64_t p, void* out, size_t n) {
    if (!readable(p, n)) return false;
    memcpy(out, reinterpret_cast<const void*>(p), n);
    return true;
}

bool check() {
    if (g_state) return g_state > 0;
    g_state = -1;
    g_base = reinterpret_cast<uint64_t>(getGameBase());
    uint32_t pe = 0, stamp = 0, size = 0;
    if (!g_base || !peek(g_base + 0x3C, &pe, 4) || pe < 0x40 || pe > 0x1000 || !peek(g_base + pe + 8, &stamp, 4) ||
        !peek(g_base + pe + 0x18 + 0x38, &size, 4)) {
        g_why = "the game image can't be read";
        return false;
    }
    if (stamp != KASTCITY_GAME_BUILD || size < kImageSize) {
        g_why = util::fmt("needs game build 1.0.2.1 (this one is %08X)", stamp);
        return false;
    }
    for (const Sig& s : kSigs) {
        uint8_t now[24] = {};
        if (!peek(g_base + s.rva, now, s.n) || memcmp(now, s.b, s.n) != 0) {
            g_why = util::fmt("the game's code at %08X isn't the expected one", s.rva);
            util::log("carry: locked: the bytes at RVA %08X don't match", s.rva);
            return false;
        }
    }
    g_state = 1;
    return true;
}

// ---- guarded game access. No C++ objects live in these functions (SEH rules). ------------------------------
uint64_t guardedLookup(int id) {
    __try {
        const uint64_t manager = *reinterpret_cast<const uint64_t*>(g_base + kManagerRva);
        if (!manager) return 0;
        return reinterpret_cast<LookupFn>(g_base + kLookupRva)(manager, id);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return ~0ull;
    }
}
// -2 faulted, -1 no definition / not a weapon, else the class.
int guardedClass(uint32_t hash) {
    __try {
        const uint64_t def = reinterpret_cast<DefinitionFn>(g_base + kDefinitionRva)(hash);
        if (!def) return -1;
        const uint64_t a = *reinterpret_cast<const uint64_t*>(def + 0x28);
        if (!a) return -1;
        const uint64_t b = *reinterpret_cast<const uint64_t*>(a + 0x10);
        if (!b) return -1;
        return int(*reinterpret_cast<const uint32_t*>(b + 0x30));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -2;
    }
}
bool guardedRead(uint64_t part, uint32_t out[9]) {
    __try {
        memcpy(out, reinterpret_cast<const void*>(part + 0x230), 9 * sizeof(uint32_t));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool guardedWrite(uint64_t address, uint32_t value) {
    __try {
        *reinterpret_cast<volatile uint32_t*>(address) = value;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void fault(const char* where) {
    g_faulted = true;
    util::log("carry: %s faulted; carry limits are left alone for this session", where);
}

// The player's weapon part, after checking it holds what the game puts there (the defaults and the most).
int g_lastInv = 0;
uint64_t part(const Ped& p, Limits* out) {
    if (g_faulted || !check() || !p.valid()) return 0;
    const int id = vh::invoke<int>(kInvFromPed, p);
    if (id == 0 || id == -1) return 0;
    const uint64_t inv = guardedLookup(id);
    if (inv == ~0ull) { fault("the inventory lookup"); return 0; }
    if (!inv) return 0;
    const uint64_t wp = inv + kWeaponPart;
    uint32_t v[9] = {};  // +0x230 .. +0x250
    if (!readable(wp + 0x230, sizeof(v))) return 0;
    if (!guardedRead(wp, v)) { fault("reading the limits"); return 0; }
    // defaults 2 / 2 / 1 and most 50 / 50: anything else isn't the table the game fills this from
    if (v[3] != 2 || v[4] != 2 || v[6] != 1 || v[7] != 50 || v[8] != 50) {
        if (id != g_lastInv) util::log("carry: inventory %08X doesn't look like a character's (%u %u %u %u %u); left alone", uint32_t(id), v[3], v[4], v[6], v[7], v[8]);
        g_lastInv = id;
        return 0;
    }
    g_lastInv = id;
    if (out) {
        out->inventory = id;
        out->longGuns = int(v[1]);
        out->handguns = int(v[2]);
        out->third = int(v[5]);
    }
    return wp;
}
}  // namespace

bool supported(std::string* why) {
    const bool ok = !g_faulted && check();
    if (why) *why = g_faulted ? std::string("turned off after a fault") : g_why;
    return ok;
}

bool read(const Ped& p, Limits* out) { return part(p, out) != 0; }

int weaponClass(uint32_t hash) {
    if (g_faulted || !check() || !hash) return -1;
    const int c = guardedClass(hash);
    if (c == -2) { fault("the weapon definition lookup"); return -1; }
    return (c >= 0 && c <= 16) ? c : -1;  // anything stranger isn't the field we think it is
}

bool raise(const Ped& p, int to) {
    Limits now;
    const uint64_t wp = part(p, &now);
    if (!wp) return false;
    to = std::max(1, std::min(kMost, to));
    if (now.longGuns < to) vh::invoke<BOOL>(kSetLongLimit, now.inventory, to);  // the game's own setter, under its lock
    if (now.handguns < to && writable(wp + kShort, 4) && !guardedWrite(wp + kShort, uint32_t(to))) { fault("the handgun limit"); return false; }
    if (now.third < to && writable(wp + kThird, 4) && !guardedWrite(wp + kThird, uint32_t(to))) { fault("the third limit"); return false; }
    Limits after;
    if (!part(p, &after)) return false;
    if (now.longGuns < to || now.handguns < to || now.third < to)
        util::log("carry: inventory %08X limits %d/%d/%d -> %d/%d/%d", uint32_t(now.inventory), now.longGuns, now.handguns, now.third,
                  after.longGuns, after.handguns, after.third);
    return after.longGuns >= to && after.handguns >= to && after.third >= to;
}

bool restore(const Ped& p) {
    Limits now;
    const uint64_t wp = part(p, &now);
    if (!wp) return false;
    // Plain writes back to the game's defaults: nothing you carry is taken away (the game's setters would).
    bool ok = guardedWrite(wp + kLong, 2) && guardedWrite(wp + kShort, 2) && guardedWrite(wp + kThird, 1);
    if (!ok) { fault("restoring the limits"); return false; }
    util::log("carry: inventory %08X limits back to 2/2/1 (from %d/%d/%d)", uint32_t(now.inventory), now.longGuns, now.handguns, now.third);
    return true;
}
#else
bool supported(std::string* why) { if (why) *why = "Windows build only"; return false; }
bool read(const Ped&, Limits*) { return false; }
int weaponClass(uint32_t) { return -1; }
bool raise(const Ped&, int) { return false; }
bool restore(const Ped&) { return false; }
#endif

}  // namespace carry

// === KastCity Unit: weaponmods ===
#include "weapon_mods_catalog.inc"
#include "weapon_info_catalog.inc"

namespace wmods {
using namespace inv;
std::function<bool(uint32_t, const uint64_t*, uint32_t)> simFit;
namespace {
constexpr uint32_t kLockerSlots[] = {0x7A78C04Du, 0xB0D77466u, 0x1D2757A5u};  // where the weapon locker keeps guns
bool lockerSlot(uint32_t s) { return s == kLockerSlots[0] || s == kLockerSlots[1] || s == kLockerSlots[2]; }
// Every copy of `item` under `from` (not inside another copy): each Give Weapon adds one, so there can be many.
struct Copy { uint64_t g[2]; uint32_t slot; bool worn; };
int g_forceCopy = -1;  // readGun reads this copy (an index of gunCopies) when set: a fitting done on every carried copy
int gunCopies(int inv, const uint64_t from[2], uint32_t item, Copy* out, int max) {
    struct Node { uint64_t g[2]; int depth; };
    std::vector<Node> stack{{{from[0], from[1]}, 0}};
    int n = 0, visited = 0;
    while (!stack.empty() && visited < 30000) {
        const Node nd = stack.back();
        stack.pop_back();
        PartRec cur;
        if (!recOf(inv, nd.g, &cur)) continue;
        for (uint32_t i = 0; i < cur.kids() && i < 512; ++i) {
            PartRec c;
            if (!childOf(inv, nd.g, i, &c)) continue;
            ++visited;
            if (c.item() == item) {
                if (n < max) memcpy(out[n].g, c.b, 16), out[n].slot = c.slot(), out[n].worn = c.b[0x28] != 0;
                ++n;
                continue;
            }
            if (c.kids() && nd.depth < 6) {
                Node k;
                memcpy(k.g, c.b, 16);
                k.depth = nd.depth + 1;
                stack.push_back(k);
            }
        }
    }
    return n;
}
}  // namespace

bool readGun(const Ped& p, uint32_t weapon, Gun* g, std::string* why) {
    *g = Gun{};
    g->weapon = weapon;
    g->inv = INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED(p);
    if (g->inv == 0 || g->inv == -1) {
        if (why) *why = "inventory";
        return false;
    }
    uint64_t ch[2];
    if (!characterNode(p, g->inv, ch)) {
        if (why) *why = "inventory";
        return false;
    }
    // Which copy: the one in your hands. Of every copy (in game, 16 Dec: parts fitted fine but on another copy of the gun
    // than the one held), a carried one (in the weapon locker's gun slots) marked equipped, else a carried one, else any.
    Copy copies[64];
    const int n = gunCopies(g->inv, ch, weapon, copies, 64);
    if (n <= 0) {
        if (why) *why = "gun";
        return false;
    }
    int pick = -1;
    for (int i = 0; i < n && i < 64 && pick < 0; ++i)
        if (lockerSlot(copies[i].slot) && copies[i].worn) pick = i;
    for (int i = 0; i < n && i < 64 && pick < 0; ++i)
        if (lockerSlot(copies[i].slot)) pick = i;
    if (pick < 0) pick = 0;
    if (g_forceCopy >= 0 && g_forceCopy < n && g_forceCopy < 64) pick = g_forceCopy;
    memcpy(g->guid, copies[pick].g, 16);
    g->slot = copies[pick].slot;
    g->copies = n;
    g->copy = pick;
    for (int i = 0; i < n && i < 64; ++i)
        g->copyText += util::fmt(" %s%08X%s", i == pick ? ">" : "", copies[i].slot, copies[i].worn ? "*" : "");
    PartRec r;
    if (!recOf(g->inv, g->guid, &r)) {
        if (why) *why = "gun";
        return false;
    }
    // Its parts: the gun's children, and theirs (an attachment can hold parts of its own), two levels down.
    struct Q { uint64_t g[2]; int depth; uint32_t owner, rootSlot; };
    std::vector<Q> todo{{{g->guid[0], g->guid[1]}, 0, weapon, 0}};
    while (!todo.empty() && g->parts.size() < 256) {
        const Q q = todo.back();
        todo.pop_back();
        PartRec cur;
        if (!recOf(g->inv, q.g, &cur)) continue;
        for (uint32_t i = 0; i < cur.kids() && i < 128; ++i) {
            PartRec k;
            if (!childOf(g->inv, q.g, i, &k)) continue;
            Part part;
            part.item = k.item();
            part.slot = k.slot();
            part.fitted = k.b[0x28] != 0;
            part.owner = q.owner;
            part.depth = q.depth;
            memcpy(part.guid, k.b, 16);
            part.parent[0] = q.g[0], part.parent[1] = q.g[1];
            part.rootSlot = q.depth == 0 ? part.slot : q.rootSlot;  // the slot of the gun it hangs from
            g->parts.push_back(part);
            if (q.depth < 2 && k.kids()) todo.push_back({{part.guid[0], part.guid[1]}, q.depth + 1, part.item, part.rootSlot});
        }
    }
    return true;
}
// The carried copies of a gun (in the weapon locker's gun slots), as gunCopies numbers them: the one in your hands is
// one of these. Empty when it can't be read.
std::vector<int> carriedCopies(const Ped& p, uint32_t weapon) {
    std::vector<int> out;
    const int inv = INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED(p);
    uint64_t ch[2];
    if (inv == 0 || inv == -1 || !characterNode(p, inv, ch)) return out;
    Copy copies[64];
    const int n = gunCopies(inv, ch, weapon, copies, 64);
    for (int i = 0; i < n && i < 64; ++i)
        if (lockerSlot(copies[i].slot)) out.push_back(i);
    return out;
}
// fn once for each carried copy (readGun reading that one), or once as usual when there's one or none.
template <class F> void onEveryCarriedCopy(uint32_t weapon, F fn) {
    const std::vector<int> c = carriedCopies(game::me(), weapon);
    if (c.size() <= 1) return fn();
    for (int i : c) {
        g_forceCopy = i;
        fn();
    }
    g_forceCopy = -1;
}

// The gun's base part: what its own slot holds (fitted first), the parent of every part and finish.
// The gun's base part: its child in the gun's own slot (the catalog's base slot, or `slot` when the catalog has none),
// never taken for it.
uint32_t baseSlotOf(uint32_t weapon) {
    for (const WmWeapon& w : kWmWeapons)
        if (w.weapon == weapon) return w.baseSlot;
    return 0;
}
// The gun's base part, in order: the standard one (in game, 16 Dec, the gun showed it and the slot search offered only
// its slots, with a unique variant's base part beside it marked fitted: a variant's base part has no part slots at all,
// research/weapons/MODS.md); a fitted one; any. (_INVENTORY_GET_INVENTORY_ITEM_EQUIPPED_IN_SLOT, asked here with its
// arguments guessed, crashed the game on 16 Dec: not called.)
const Part* basePartIn(const Gun& g, uint32_t slot) {
    uint32_t standard = 0;
    for (const WmWeapon& w : kWmWeapons)
        if (w.weapon == g.weapon) standard = w.basePart;
    const Part* std_ = nullptr;
    const Part* fitted = nullptr;
    const Part* any = nullptr;
    for (const Part& p : g.parts) {
        if (p.depth != 0 || (slot && p.slot != slot)) continue;
        if (standard && p.item == standard && !std_) std_ = &p;
        if (p.fitted && !fitted) fitted = &p;
        if (!any) any = &p;
    }
    return std_ ? std_ : fitted ? fitted : any;
}
// The standard base part of the gun (the catalog's), if it has one in its own slot.
const Part* standardBase(const Gun& g) {
    uint32_t standard = 0, slot = 0;
    for (const WmWeapon& w : kWmWeapons)
        if (w.weapon == g.weapon) standard = w.basePart, slot = w.baseSlot;
    for (const Part& p : g.parts)
        if (p.depth == 0 && p.item == standard && (!slot || p.slot == slot)) return &p;
    return nullptr;
}
const Part* basePart(const Gun& g) { return basePartIn(g, baseSlotOf(g.weapon)); }
// Where a part counts: the gun's own slot on the gun, any other slot on the base part in use (not a part left on an
// unfitted base part or straight under the gun: those are kept by the game but not seen).
// (in game, 16 Dec: a gun's own slot can hold several parts, each with slots of its own: a fresh KZ-59 has three there,
// its magazine slot on one of them; so anything hanging from the gun's own slot counts)
bool inUse(const Gun& g, const Part& p) {
    const uint32_t bs = baseSlotOf(g.weapon);
    if (bs && p.slot == bs && p.depth == 0) return true;
    if (p.depth == 0) return !bs;
    return !bs || p.rootSlot == bs;
}
// What `slot` holds where it counts (inUse), the fitted one first.
const Part* partIn(const Gun& g, uint32_t slot) {
    const uint32_t bs = baseSlotOf(g.weapon);
    const Part* base = basePart(g);
    auto counts = [&](const Part& p) {
        if (p.slot != slot) return false;
        if (bs && slot == bs) return p.depth == 0;
        if (!base) return true;
        return p.depth == 1 && p.parent[0] == base->guid[0] && p.parent[1] == base->guid[1];
    };
    for (const Part& p : g.parts)
        if (counts(p) && p.fitted) return &p;
    for (const Part& p : g.parts)
        if (counts(p)) return &p;
    return nullptr;
}

// `item` as a child of `owner` itself (in `slot` unless 0): not deeper, so a stray copy elsewhere on the gun (booked under
bool childIn(int inv, const uint64_t owner[2], uint32_t item, uint32_t slot, Found* out) {
    PartRec r;
    if (!recOf(inv, owner, &r)) return false;
    bool found = false;
    for (uint32_t i = 0; i < r.kids() && i < 256; ++i) {
        PartRec c;
        if (!childOf(inv, owner, i, &c) || c.item() != item || (slot && c.slot() != slot)) continue;
        memcpy(out->guid, c.b, 16);
        out->slot = c.slot();
        out->parentItem = r.item();
        out->worn = c.b[0x28] != 0;
        found = true;
        if (out->worn) break;  // the fitted one first, if there are two
    }
    return found;
}

// Worker fiber. "" when the part is on the gun, fitted; else what stopped it ("inventory", "gun", "slot", "noslot", "equip").
std::string fit(const Ped& p, uint32_t weapon, uint32_t part, uint32_t slot, std::string* how) {
    Gun g;
    std::string why;
    if (!readGun(p, weapon, &g, &why)) {
        util::log("wmods: fit %08X on %08X: %s", part, weapon, why == "gun" ? "the gun isn't in your inventory" : "not a story character");
        return why;
    }
    const Part* had = slot ? partIn(g, slot) : nullptr;
    const uint32_t before = had ? had->item : 0;
    // Parts and finishes hang under the gun's base part (its one child in the gun's own slot), and only there are they
    // seen on the gun; a unique variant, which replaces the base part, goes in the gun's own slot. One owner, never
    // another of the same slot type (in game, 16 Dec: parts booked under the gun itself were kept but never shown), and
    // a copy of the part anywhere else on the gun (such a stray one) isn't taken for it.
    uint32_t gunSlot = baseSlotOf(weapon);
    if (!gunSlot && slot)  // a weapon without parts of its own in the catalog: the slot asked for is its base slot if it holds one
        for (const Part& q : g.parts)
            if (q.depth == 0 && q.slot == slot) gunSlot = slot;
    const Part* base = basePartIn(g, gunSlot);
    const bool onGun = !base || (slot && slot == gunSlot);
    {  // what the gun's own slot holds, and what the game says is on (the log, for a report)
        std::string held;
        for (const Part& q : g.parts)
            if (q.depth == 0 && (!gunSlot || q.slot == gunSlot)) held += util::fmt(" %08X%s", q.item, q.fitted ? "*" : "");
        util::log("wmods: %08X: copy %d of %d (in slots%s; > this one, * equipped); its slot %08X holds%s (* marked fitted); "
                  "parts go on %08X", weapon, g.copy + 1, g.copies, g.copyText.c_str(), gunSlot, held.c_str(), base ? base->item : 0);
    }
    uint64_t owner[2] = {g.guid[0], g.guid[1]};
    if (!onGun) owner[0] = base->guid[0], owner[1] = base->guid[1];
    // Which part of the gun holds this slot: the one the game's slot search offers that is on this gun, the one that
    // can take it first (in game, 16 Dec: a fresh KZ-59's own slot held three parts, and the magazine slot was on
    // another of them than KastCity's guess). The guess above stays only where the game offers nothing on this gun.
    if (!onGun && slot) {
        wallet::SlotOwner offers[16];
        const int n = wallet::slotOwners(p, part, slot, offers, 16);
        const Part* pick = nullptr;
        int64_t pickFits = -1;
        for (int i = 0; i < n; ++i)
            for (const Part& q : g.parts)
                if (q.guid[0] == offers[i].guid[0] && q.guid[1] == offers[i].guid[1] && offers[i].fits > pickFits)
                    pick = &q, pickFits = offers[i].fits;
        if (pick) {
            owner[0] = pick->guid[0], owner[1] = pick->guid[1];
            base = pick;
        } else if (n > 0) {
            std::string tree, offered;
            for (const Part& q : g.parts)
                tree += util::fmt(" %08X@%d=%016llX%016llX", q.item, q.depth, (unsigned long long)q.guid[0], (unsigned long long)q.guid[1]);
            for (int i = 0; i < n; ++i)
                offered += util::fmt(" %016llX%016llX(fits %lld)", (unsigned long long)offers[i].guid[0],
                                     (unsigned long long)offers[i].guid[1], (long long)offers[i].fits);
            util::log("wmods: %08X: none of the slot's owners is on this gun; offered:%s; the gun %016llX%016llX:%s", part,
                      offered.c_str(), (unsigned long long)g.guid[0], (unsigned long long)g.guid[1], tree.c_str());
        }
    }
    Found f;
    bool have = childIn(g.inv, owner, part, slot, &f);
    std::string steps = have ? "on the gun already" : "";
    int booking = 0;
    // A finish slot holds one finish: with one in it already the game takes no other (in game, 16 Dec: the add went
    // through and nothing came in), so it is said at once, not tried.
    if (!have && slot) {
        bool finishSlot = false;
        for (const WmWeapon& w : kWmWeapons)
            if (w.weapon == weapon)
                for (uint16_t i = 0; i < w.count; ++i)
                    finishSlot |= kWmSlots[w.first + i].slot == slot && kWmSlots[w.first + i].finish;
        bool taken = false;
        for (const Part& q : g.parts)
            taken |= q.slot == slot && q.parent[0] == owner[0] && q.parent[1] == owner[1];
        if (finishSlot && taken) {
            util::log("wmods: fit %08X on %08X: finish slot %08X holds one already (the game takes no second one)", part, weapon, slot);
            if (how) *how = "finish set";
            return "finishset";
        }
    }
    if (!have) {
        int offered = 0;
        int r = wallet::addItemTo(p, part, owner, slot, &offered);
        // Its slot full (a part in it already: 6), or the booking not taken (3): the add request, the parent and slot
        // named (Maxello1's #122), which puts it in beside the one there; the fitting below takes that one off.
        if ((r == 6 || r == 3) && slot && wallet::addItemAt(p, part, owner, slot) == 0) r = 0;
        if (r == -3 && simFit) r = simFit(part, owner, slot) ? 0 : 5;
        // A unique variant's base part is on, which takes no parts: the standard one goes back on (the variant comes
        // off, kept), and the part goes on that.
        const Part* stdBase = standardBase(g);
        if (r == 5 && !onGun && stdBase && base != stdBase) {
            wardrobe::equip(g.inv, stdBase->guid, true, gunSlot);
            wardrobe::equip(g.inv, base->guid, false, 0);
            WAIT(100);
            owner[0] = stdBase->guid[0], owner[1] = stdBase->guid[1];
            r = wallet::addItemTo(p, part, owner, slot, &offered);
            if ((r == 6 || r == 3) && slot && wallet::addItemAt(p, part, owner, slot) == 0) r = 0;
            steps = util::fmt("the unique variant %08X came off for the standard base part; ", base->item);
        }
        for (int i = 0; r == 0 && i < 20 && !have; ++i) {
            WAIT(i ? 100 : 0);
            have = childIn(g.inv, owner, part, slot, &f);
        }
        booking = r;
        steps += util::fmt("transaction %d, %d slots offered, %s %08X", r, offered, onGun ? "on the gun" : "on base part",
                           base ? base->item : 0);
        if (r == 5) steps += ": it has no slot for this part";
        if (r == -3) steps = "transaction: not in this build";
    }
    if (!have) {
        util::log("wmods: fit %08X on %08X (slot %08X, held %08X): not booked (%s)", part, weapon, slot, before, steps.c_str());
        if (how) *how = steps;
        return booking == 5 ? "noslot" : "slot";
    }
    bool on = f.worn;
    int r1 = -99;
    if (!on) {
        r1 = wardrobe::equip(g.inv, f.guid, true, f.slot);
        for (int i = 0; i < 10 && !on; ++i) {
            WAIT(i ? 50 : 0);
            PartRec rec;
            on = recOf(g.inv, f.guid, &rec) && rec.b[0x28] != 0;
        }
    }
    // One fitted part a slot: what the slot held before comes off, if the game left it on (it keeps it, unfitted).
    int offs = 0;
    if (on) {
        Gun now;
        if (readGun(p, weapon, &now))
            for (const Part& o : now.parts)
                if (o.slot == f.slot && o.fitted && (o.guid[0] != f.guid[0] || o.guid[1] != f.guid[1])) {
                    wardrobe::equip(g.inv, o.guid, false, 0);
                    ++offs;
                }
    }
    util::log("wmods: fit %08X on %08X: in slot %08X (held %08X before, %d taken off), %s, equip %d, %s", part, weapon, f.slot, before,
              offs, steps.c_str(), r1, on ? "fitted" : "not fitted");
    if (how) *how = steps;
    if (on && WEAPON::HAS_PED_GOT_WEAPON(p, weapon, 0, FALSE)) WEAPON::SET_CURRENT_PED_WEAPON(p, weapon, TRUE, 0, FALSE, FALSE, 0);
    return on ? "" : "equip";
}

// Worker fiber: the gun in your hands put away and drawn again at once, so the game builds what you see from its parts
// as they are now (once at the end of a fitting, not per part).
void redraw(const Ped& p, uint32_t weapon) {
    if (!p.valid() || !weapon) return;
    Hash cur = 0;
    vh::invoke<uint64_t>(0x465FE2ABC5781BB4ull, p, &cur, 0, FALSE);  // GET_CURRENT_PED_WEAPON
    if (uint32_t(cur) != weapon) return;
    WEAPON::SET_CURRENT_PED_WEAPON(p, 0x5595784Fu, TRUE, 0, FALSE, FALSE, 0);  // Unarmed
    WAIT(0);
    WAIT(0);
    WEAPON::SET_CURRENT_PED_WEAPON(p, weapon, TRUE, 0, FALSE, FALSE, 0);
}

// Worker fiber: a fitted part taken off (it stays the gun's, in its slot, unfitted). "" done.
std::string takeOff(const Ped& p, uint32_t weapon, const uint64_t guid[2]) {
    Gun g;
    std::string why;
    if (!readGun(p, weapon, &g, &why)) return why;
    const int r = wardrobe::equip(g.inv, guid, false, 0);
    bool off = false;
    for (int i = 0; i < 10 && !off; ++i) {
        WAIT(i ? 50 : 0);
        PartRec rec;
        off = recOf(g.inv, guid, &rec) && rec.b[0x28] == 0;
    }
    util::log("wmods: take off %016llX%016llX from %08X: equip %d, %s", (unsigned long long)guid[0], (unsigned long long)guid[1],
              weapon, r, off ? "off" : "still on");
    return off ? "" : "equip";
}

// lab wtree: the parts of the gun in your hands.
std::string treeLab() {
    const Ped me = game::me();
    Hash w = 0;
    vh::invoke<uint64_t>(0x465FE2ABC5781BB4ull, me, &w, 0, FALSE);  // GET_CURRENT_PED_WEAPON(ped, Hash*, int, bool)
    Gun g;
    std::string why;
    if (!readGun(me, uint32_t(w), &g, &why)) return util::fmt("wtree %08X: %s", uint32_t(w), why.c_str());
    for (const Part& p : g.parts)
        util::log("wtree %08X: %*s%08X in slot %08X%s (under %08X)", uint32_t(w), p.depth * 2, "", p.item, p.slot, p.fitted ? " fitted" : "",
                  p.owner);
    return util::fmt("wtree %08X: %zu parts, the gun in slot %08X", uint32_t(w), g.parts.size(), g.slot);
}
// lab wpart PART [SLOT]: one part fitted on the gun in your hands, each step logged.
std::string fitLab(uint32_t part, uint32_t slot) {
    const Ped me = game::me();
    Hash w = 0;
    vh::invoke<uint64_t>(0x465FE2ABC5781BB4ull, me, &w, 0, FALSE);  // GET_CURRENT_PED_WEAPON(ped, Hash*, int, bool)
    std::string how;
    const std::string r = fit(me, uint32_t(w), part, slot, &how);
    return util::fmt("wpart %08X on %08X: %s (%s)", part, uint32_t(w), r.empty() ? "fitted" : ("stopped at " + r).c_str(), how.c_str());
}

// ============================================================================================
//  1.0.2.1), carried here with credit as he wrote them.
// ============================================================================================
// No Spread: the weapon's stats block is [[def + 0x28] + 0x68] (def from the item-definition lookup at RVA 0x0081790);
// +0x24 is how far each bullet strays (AccuracySpread) and +0x50 how wide the crosshair circle grows while firing
// (RecoilAccuracyMax). Both go to 0. +0x68 must stay: at 0 the circle sits at its widest.
// No Recoil: the climb is the camera following your ped's recoil state. As the camera finds it (RVA 0x17B2C40): the
// ped's entity id at +0x9C to its object (RVA 0x4F3A1D0), whose +0x1410 goes to RVA 0x50975B0; [that + 0xBB0] holds
// the held weapon's recoil states (an array at +0x10, count at +0x28). Each state's [+0] is its recoil pattern: entries
// at [+0x30] (count, word [+0x38]), 0x18 bytes each, with a list of range boxes at [+8] (count, word [+0x10]). Each shot
// draws a kick from a box, and the camera adds it for good. The boxes' ranges go to 0. A pattern can be shared with
// others' weapons of the same kind. Both write the game's own data, keep the values they replaced and put them back when
// turned off or when KastCity unloads.
namespace {
bool g_noSpread = false, g_noRecoil = false;
double g_nextAccuracy = 0;
// field, from the values the game had: +0x24 AccuracySpread, +0x50 RecoilAccuracyMax (the circle's growth while
// firing), +0x58 RecoilRecoveryRate (how fast it closes again), +0x5C the growth per shot. No Spread is 0 % of the
// first two. Kept per block and put back as No Spread is.
constexpr int kTuneFields = 4;
constexpr uintptr_t kTuneOff[kTuneFields] = {0x24, 0x50, 0x58, 0x5C};
int g_spreadPct = 100, g_bloomPct = 100, g_bloomShotPct = 100, g_recoveryPct = 100;
std::map<uintptr_t, std::array<float, kTuneFields>> g_spreadKept;  // stats block -> the game's values of kTuneOff
bool tuned() { return g_noSpread || g_spreadPct != 100 || g_bloomPct != 100 || g_bloomShotPct != 100 || g_recoveryPct != 100; }
std::map<uintptr_t, std::array<float, 8>> g_recoilKept;  // range box -> its +0x10..+0x2C
constexpr uintptr_t kWeaponDefFn = 0x0081790, kRecoilOwnerFn = 0x50975B0, kEntityFn = 0x4F3A1D0, kRangeBoxVtbl = 0x63E5680;

#if defined(_WIN32) && defined(_MSC_VER)
bool memRead(uintptr_t a, void* out, size_t n) {
    __try { memcpy(out, reinterpret_cast<const void*>(a), n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool memWrite(uintptr_t a, const void* in, size_t n) {
    __try { memcpy(reinterpret_cast<void*>(a), in, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
uintptr_t gameBase() { return getGameVersion() == KASTCITY_GAME_BUILD ? reinterpret_cast<uintptr_t>(getGameBase()) : 0; }
uintptr_t weaponDef(uint32_t h) {
    const uintptr_t b = gameBase();
    if (!b) return 0;
    __try { return reinterpret_cast<uintptr_t (*)(uint32_t)>(b + kWeaponDefFn)(h); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
uintptr_t recoilOwner(uintptr_t ped) {
    const uintptr_t b = gameBase();
    if (!b || ped < 0x10000) return 0;
    uint32_t id = 0;  // as the camera does (0x17B2C40): the ped's entity id at +0x9C to the object that holds its weapon state
    if (!memRead(ped + 0x9C, &id, 4) || (id & 0x3E0000) != 0x60000) return 0;
    __try {
        const uintptr_t obj = reinterpret_cast<uintptr_t (*)(uint32_t)>(b + kEntityFn)(id);
        return obj < 0x10000 ? 0 : reinterpret_cast<uintptr_t (*)(uintptr_t, uint32_t)>(b + kRecoilOwnerFn)(obj + 0x1410, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}
#else
bool memRead(uintptr_t, void*, size_t) { return false; }
bool memWrite(uintptr_t, const void*, size_t) { return false; }
uintptr_t gameBase() { return 0; }
uintptr_t weaponDef(uint32_t) { return 0; }
uintptr_t recoilOwner(uintptr_t) { return 0; }
#endif

uintptr_t statsOf(uint32_t w) {  // the stats block of weapon w, 0 when unknown
    uintptr_t def = weaponDef(w), data = 0, stats = 0;
    if (def < 0x10000 || !memRead(def + 0x28, &data, 8) || data < 0x10000 || !memRead(data + 0x68, &stats, 8) || stats < 0x10000) return 0;
    return stats;
}
// The held weapon's block as the settings want it (written each time: the sliders move).
void spreadOff(uint32_t w) {
    const uintptr_t s = statsOf(w);
    if (!s) return;
    auto it = g_spreadKept.find(s);
    if (it == g_spreadKept.end()) {
        std::array<float, kTuneFields> was{};
        for (int i = 0; i < kTuneFields; ++i)
            if (!memRead(s + kTuneOff[i], &was[i], 4)) return;
        it = g_spreadKept.emplace(s, was).first;
    }
    const float f[kTuneFields] = {g_noSpread ? 0.f : g_spreadPct / 100.f, g_noSpread ? 0.f : g_bloomPct / 100.f,
                                  g_recoveryPct / 100.f, g_bloomShotPct / 100.f};
    for (int i = 0; i < kTuneFields; ++i) {
        const float v = it->second[i] * f[i];
        memWrite(s + kTuneOff[i], &v, 4);
    }
}
void patternOff(uintptr_t base, uintptr_t pattern) {  // zeroes the range boxes of one recoil pattern, keeping what was there
    uintptr_t entries = 0;
    uint16_t n = 0;
    if (pattern < 0x10000 || !memRead(pattern + 0x30, &entries, 8) || entries < 0x10000 || !memRead(pattern + 0x38, &n, 2)) return;
    for (uint16_t i = 0; i < n && i < 16; ++i) {
        uintptr_t list = 0;
        uint16_t m = 0;
        if (!memRead(entries + i * 0x18 + 8, &list, 8) || list < 0x10000 || !memRead(entries + i * 0x18 + 0x10, &m, 2)) continue;
        for (uint16_t j = 0; j < m && j < 16; ++j) {
            uintptr_t box = 0, vt = 0;
            if (!memRead(list + j * 8, &box, 8) || box < 0x10000 || g_recoilKept.count(box)) continue;
            if (!memRead(box, &vt, 8) || vt != base + kRangeBoxVtbl) continue;  // only the range boxes this was found on
            std::array<float, 8> was{};
            if (!memRead(box + 0x10, was.data(), sizeof was)) continue;
            const std::array<float, 8> zero{};
            if (memWrite(box + 0x10, zero.data(), sizeof zero)) g_recoilKept[box] = was;
        }
    }
}
void recoilOff(const Ped& p) {  // owner+0xBB0: the held weapon's recoil states (+0x10 an array, +0x28 how many)
    const uintptr_t base = gameBase();
    const uintptr_t owner = recoilOwner(uintptr_t(metaped::pedObject(p)));
    uintptr_t holder = 0;
    uint32_t count = 0;
    if (!base || owner < 0x10000 || !memRead(owner + 0xBB0, &holder, 8) || holder < 0x10000 || !memRead(holder + 0x28, &count, 4)) return;
    for (uint32_t k = 0; k < count && k < 8; ++k) {
        uintptr_t state = 0, pattern = 0;
        if (memRead(holder + 0x10 + k * 8, &state, 8) && state > 0x10000 && memRead(state, &pattern, 8)) patternOff(base, pattern);
    }
}
void spreadBack() {
    for (auto& [s, was] : g_spreadKept)
        for (int i = 0; i < kTuneFields; ++i) memWrite(s + kTuneOff[i], &was[i], 4);
    g_spreadKept.clear();
}
void recoilBack() {
    for (auto& [box, was] : g_recoilKept) memWrite(box + 0x10, was.data(), sizeof was);
    g_recoilKept.clear();
}
uint32_t held(const Ped& p) {
    Hash w = 0;
    vh::invoke<uint64_t>(0x465FE2ABC5781BB4ull, p, &w, 0, FALSE);  // GET_CURRENT_PED_WEAPON(ped, Hash*, int, bool)
    return uint32_t(w);
}
}  // namespace

bool* noSpread() { return &g_noSpread; }
bool* noRecoil() { return &g_noRecoil; }
int* tunePct(int which) { return which == 0 ? &g_spreadPct : which == 1 ? &g_bloomPct : which == 2 ? &g_bloomShotPct : &g_recoveryPct; }
void tick(double now) {
    if (!tuned() && !g_spreadKept.empty()) spreadBack();
    if (!g_noRecoil && !g_recoilKept.empty()) recoilBack();
    if ((!tuned() && !g_noRecoil) || now < g_nextAccuracy) return;
    g_nextAccuracy = now + 0.25;
    const Ped p = game::me();
    if (!p.valid()) return;
    const uint32_t w = held(p);
    if (!w || w == 0x5595784Fu) return;  // Unarmed
    if (tuned()) spreadOff(w);
    if (g_noRecoil) recoilOff(p);
}
void shutdown() {
    spreadBack();
    recoilBack();
}
void gunplayRows(ui::Menu& m) {
    m.toggle("No Spread", &g_noSpread, "Bullets go exactly where the crosshair points, and it stays tight while you "
             "fire. Off restores the game's values. By Gamen0ut (PR #242).")
        .markNew("0.13.0");
    m.toggle("No Recoil", &g_noRecoil, "Your aim doesn't climb as you fire. It changes that weapon type's recoil, so "
             "others using it have none too. By Gamen0ut (PR #242).")
        .markNew("0.13.0");
    m.integer("Spread", &g_spreadPct, 0, 300, 5, "%d%%", "How wide your shots scatter, as a share of the game's "
              "value (100%). No Spread overrides this.")
        .markNew("0.13.0");
    m.integer("Bloom While Firing", &g_bloomPct, 0, 300, 5, "%d%%", "How far the crosshair opens up while you keep "
              "firing (100% is the game's). No Spread overrides this.")
        .markNew("0.13.0");
    m.integer("Bloom per Shot", &g_bloomShotPct, 0, 300, 5, "%d%%", "How much each shot opens the circle (100% is the game's).")
        .markNew("0.13.0");
    m.integer("Bloom Recovery", &g_recoveryPct, 0, 500, 10, "%d%%", "How fast the circle closes again once you stop (100% is "
              "the game's; higher is faster).")
        .markNew("0.13.0");
    m.action("Reset Gunplay", "Spread, bloom and recovery back to the game's values (100%).", [] {
        g_spreadPct = g_bloomPct = g_bloomShotPct = g_recoveryPct = 100;
        util::notify("Gunplay back to the game's values");
    });
}

// ============================================================================================
//  Weapons > Customize Weapons
// ============================================================================================
namespace {
const WmWeapon* findGun(uint32_t w) {
    for (const WmWeapon& g : kWmWeapons)
        if (g.weapon == w) return &g;
    return nullptr;
}
std::string kindPart(uint16_t k, bool region) {  // "Primary Frame|Color": region or aspect
    const std::string s = kWmKinds[k];
    const size_t bar = s.find('|');
    return region ? s.substr(0, bar) : s.substr(bar + 1);
}
std::string partName(const WmPart& p, int n) {
    if (*p.name) return i18n::nameHash("weapon_part", p.hash, p.name);
    return util::fmt(i18n::tr("Option %d").c_str(), n);
}
std::string finishName(const WmFinish& f, int n, const std::string& aspect) {
    if (*f.name) return i18n::nameHash("weapon_part", f.hash, f.name);
    // an unnamed color: its number, and the nearest basic color to its real RGB (kWmFinishTones; KastCity's word)
    const auto it = std::lower_bound(std::begin(kWmFinishTones), std::end(kWmFinishTones), f.hash,
                                     [](const WmTone& t, uint32_t h) { return t.hash < h; });
    if (it != std::end(kWmFinishTones) && it->hash == f.hash)
        return util::fmt("%s %d: %s", i18n::tr(aspect).c_str(), n, i18n::tr(kWmTones[it->tone]).c_str());
    return util::fmt("%s %d", i18n::tr(aspect).c_str(), n);
}
// One slot's choices: the part hashes (0: none fitted) and their names.
struct Choices { std::vector<uint32_t> hash; std::vector<std::string> name; std::vector<const WmPart*> part; bool optional = false; };
Choices choicesOf(const WmSlot& s) {
    Choices c;
    if (s.palette >= 0) {
        const WmPalette& pl = kWmPalettes[s.palette];
        const std::string aspect = kindPart(s.kind, false);
        c.optional = true;
        c.hash.push_back(0), c.name.push_back(i18n::tr("Game's Own")), c.part.push_back(nullptr);
        for (uint16_t i = 0; i < pl.count; ++i) {
            const WmFinish& f = kWmFinishes[pl.first + i];
            c.hash.push_back(f.hash), c.name.push_back(finishName(f, i + 1, aspect)), c.part.push_back(nullptr);
        }
        return c;
    }
    bool anyDefault = false;
    for (uint16_t i = 0; i < s.count; ++i) anyDefault |= (kWmParts[s.first + i].flags & 1) != 0;
    c.optional = !anyDefault || s.finish;
    if (c.optional) c.hash.push_back(0), c.name.push_back(i18n::tr(s.finish ? "Game's Own" : "None")), c.part.push_back(nullptr);
    for (uint16_t i = 0; i < s.count; ++i) {
        const WmPart& p = kWmParts[s.first + i];
        c.hash.push_back(p.hash), c.name.push_back(partName(p, i + 1)), c.part.push_back(&p);
    }
    return c;
}
const WmPart* catalogPart(const WmWeapon& g, uint32_t hash) {
    for (uint16_t i = 0; i < g.count; ++i) {
        const WmSlot& s = kWmSlots[g.first + i];
        for (uint16_t k = 0; s.palette < 0 && k < s.count; ++k)
            if (kWmParts[s.first + k].hash == hash) return &kWmParts[s.first + k];
    }
    return nullptr;
}
struct Totals { int handling = 0, accuracy = 0, range = 0; };
Totals totalsOf(const WmWeapon& g, const Gun& gun) {
    Totals t;
    for (const Part& p : gun.parts)
        if (p.fitted && inUse(gun, p))
            if (const WmPart* c = catalogPart(g, p.item)) t.handling += c->handling, t.accuracy += c->accuracy, t.range += c->range;
    return t;
}
std::string statText(int h, int a, int r) {
    std::string s;
    auto add = [&](const char* n, int v) {
        if (v) s += (s.empty() ? "" : ", ") + util::fmt("%s %+d", i18n::tr(n).c_str(), v);
    };
    add("Handling", h), add("Accuracy", a), add("Range", r);
    return s;
}
std::string needText(uint16_t bits) {
    std::string s;
    for (int b = 0; b < 12; ++b)
        if (bits & (1 << b)) s += (s.empty() ? "" : ", ") + i18n::tr(kWmNeeds[b]);
    return s;
}

int g_menu = -1, g_gunMenu = -1, g_finishMenu = -1, g_regionMenu = -1, g_setupsMenu = -1, g_allMenu = -1, g_buildsMenu = -1, g_aboutMenu = -1;
uint32_t g_weapon = 0;  // the gun the pages show
std::string g_region;   // the finish region page shows
std::map<uint32_t, int> g_pick;  // slot -> the list's choice
Gun g_gun;                       // read when the gun's pages are built
bool g_owned = false;
std::string g_whyNot;

void readNow() {
    g_owned = readGun(game::me(), g_weapon, &g_gun, &g_whyNot);
}
// The choice a slot's list starts on: what it holds now.
int currentChoice(const WmSlot& s, const Choices& c) {
    if (g_owned)
        for (const Part& p : g_gun.parts)
            if (p.slot == s.slot && p.fitted && inUse(g_gun, p))
                for (size_t i = 0; i < c.hash.size(); ++i)
                    if (c.hash[i] == p.item) return int(i);
    if (!c.optional)
        for (size_t i = 0; i < c.part.size(); ++i)
            if (c.part[i] && (c.part[i]->flags & 1)) return int(i);
    return 0;
}

// Worker fiber: one slot set to `hash` (0: what it holds taken off), the parts it needs fitted first. "" done.
std::string setSlot(uint32_t weapon, const WmSlot& s, uint32_t hash, std::string* note) {
    const Ped me = game::me();
    const WmWeapon* g = findGun(weapon);
    Gun gun;
    std::string why;
    if (!g || !readGun(me, weapon, &gun, &why)) return why.empty() ? "gun" : why;
    if (!hash) {
        for (const Part& p : gun.parts)
            if (p.slot == s.slot && p.fitted && inUse(gun, p)) return takeOff(me, weapon, p.guid);
        return "";
    }
    for (const Part& p : gun.parts)
        if (p.slot == s.slot && p.fitted && p.item == hash && inUse(gun, p)) return "";  // on already
    if (const WmPart* want = catalogPart(*g, hash); want && want->needs) {
        uint16_t have = 0;
        for (const Part& p : gun.parts)
            if (p.fitted && inUse(gun, p))
                if (const WmPart* c = catalogPart(*g, p.item)) have |= c->gives;
        for (int b = 0; b < 12; ++b) {
            if (!(want->needs & (1 << b)) || (have & (1 << b))) continue;
            for (uint16_t i = 0; i < g->count; ++i) {  // the first part that gives it, in its slot
                const WmSlot& o = kWmSlots[g->first + i];
                for (uint16_t k = 0; o.palette < 0 && k < o.count; ++k)
                    if (kWmParts[o.first + k].gives & (1 << b)) {
                        const std::string r = fit(me, weapon, kWmParts[o.first + k].hash, o.slot);
                        if (note && r.empty()) *note += (note->empty() ? "" : ", ") + partName(kWmParts[o.first + k], k + 1);
                        have |= kWmParts[o.first + k].gives;
                        i = g->count;
                        break;
                    }
            }
        }
    }
    return fit(me, weapon, hash, s.slot);
}
std::string stopText(const std::string& r) {
    if (r == "inventory") return i18n::tr("only Jason and Lucia keep weapon parts");
    if (r == "gun") return i18n::tr("you don't own that weapon");
    if (r == "slot") return i18n::tr("the game didn't take the part (the log says why)");
    if (r == "noslot") return i18n::tr("this weapon, as it is now, has no slot for it (a unique variant can have its own parts)");
    if (r == "finishset") return i18n::tr("this finish slot is set already and can't be changed here");
    return i18n::tr("the game took the part but didn't fit it (the log says why)");
}
void applyJob(uint32_t weapon, int slotIndex, uint32_t hash, std::string shown) {
    jobs::post(util::fmt("Fitting %s", shown.c_str()).c_str(), [weapon, slotIndex, hash, shown] {
        std::string note;
        std::string r = "gun";
        onEveryCarriedCopy(weapon, [&] {
            const std::string one = setSlot(weapon, kWmSlots[slotIndex], hash, &note);
            if (one.empty() || r == "gun") r = one;  // done if it went on any copy
        });
        if (r.empty()) redraw(game::me(), weapon);
        if (r.empty() && !note.empty()) util::notify(i18n::tr("%s (and %s, which it needs)").c_str(), shown.c_str(), note.c_str());
        else if (r.empty()) util::notify("%s", shown.c_str());
        else util::notify("%s: %s", shown.c_str(), stopText(r).c_str());
        ui::refresh();
    });
}
// A whole setup (slot -> part, 0 off), one slot after another, in one job.
void setupJob(uint32_t weapon, std::vector<std::pair<int, uint32_t>> plan, std::string label) {
    jobs::post(util::fmt("Fitting %s", label.c_str()).c_str(), [weapon, plan, label] {
        int ok = 0, no = 0;
        for (const auto& [si, h] : plan) {
            bool any = false;
            onEveryCarriedCopy(weapon, [&] { any = setSlot(weapon, kWmSlots[si], h, nullptr).empty() || any; });
            (any ? ok : no) += 1;
        }
        if (ok) redraw(game::me(), weapon);
        if (!no) util::notify(i18n::tr("%s: %d parts set").c_str(), label.c_str(), ok);
        else util::notify(i18n::tr("%s: %d parts set, %d the game didn't take").c_str(), label.c_str(), ok, no);
        ui::refresh();
    });
}
// Presets made from the catalog: the defaults (stock), the best for one stat, or anything.
enum Style { Stock, BestHandling, BestAccuracy, BestRange, Random };
std::vector<std::pair<int, uint32_t>> planFor(const WmWeapon& g, Style st, bool finishes) {
    std::vector<std::pair<int, uint32_t>> plan;
    static std::mt19937 rng{std::random_device{}()};
    for (uint16_t i = 0; i < g.count; ++i) {
        const int si = g.first + i;
        const WmSlot& s = kWmSlots[si];
        if (s.finish && !finishes) continue;
        const Choices c = choicesOf(s);
        if (c.hash.empty()) continue;
        size_t pick = size_t(currentChoice(s, c));
        if (st == Random) {
            pick = std::uniform_int_distribution<size_t>(0, c.hash.size() - 1)(rng);
        } else if (st == Stock) {
            pick = 0;
            for (size_t k = 0; k < c.part.size(); ++k)
                if (c.part[k] && (c.part[k]->flags & 1)) pick = k;
            if (s.finish) pick = 0;
        } else if (!s.finish) {
            int best = -1000;
            for (size_t k = 0; k < c.part.size(); ++k) {
                const WmPart* p = c.part[k];
                const int main = !p ? 0 : st == BestHandling ? p->handling : st == BestAccuracy ? p->accuracy : p->range;
                const int rest = !p ? 0 : p->handling + p->accuracy + p->range - main;
                const int score = main * 100 + rest;
                if (score > best) best = score, pick = k;
            }
        } else {
            continue;  // a best-stat setup leaves the finishes as they are
        }
        plan.push_back({si, c.hash[pick]});
    }
    return plan;
}

// the slots shown (10 to start, 10 more at a time, up to 200). A kit is the weapon, its base part (standard or a unique
// variant) and every part and finish slot with what it holds (wmods::encodeKit). The wsetup.N of settings.ini (the
struct Saved { std::string name; Kit kit; bool empty() const { return !kit.weapon; } };
constexpr int kWStart = 10, kWMax = 200;
std::vector<Saved> g_saved;
int g_wCount = kWStart;
bool g_savedLoaded = false;
int g_savedSel = -1, g_savedPage = -1, g_saveAsPage = -1;
double g_wDeleteArmed = 0;
std::wstring settingsPath() { return util::dataDir() + L"settings.ini"; }
std::wstring weaponsPath() { return util::dataDir() + L"weapons_saved.ini"; }
std::string cleanSaveName(std::string s) {
    for (char& ch : s) if (ch == '|' || ch == '\r' || ch == '\n') ch = ' ';
    return util::trim(s);
}
void storeSaved() {
    std::string out = "# KastCity saved weapons (Weapons > Customize Weapons > Saved Weapons): slot.N = name|WEAPON:BASE PART:slot=part,...\n"
                      "# (hex; an empty slot =0). count = how many slots the page shows (10-200).\n";
    out += util::fmt("count=%d\n", g_wCount);
    for (size_t i = 0; i < g_saved.size(); ++i)
        if (!g_saved[i].empty()) out += util::fmt("slot.%zu=%s|%s\n", i + 1, g_saved[i].name.c_str(), encodeKit(g_saved[i].kit).c_str());
    if (!util::writeFile(weaponsPath(), out)) util::notify("Couldn't save weapons_saved.ini");
}
void loadSaved() {
    if (g_savedLoaded) return;
    g_savedLoaded = true;
    g_saved.assign(size_t(kWMax), Saved{});
    if (util::fileExists(weaponsPath())) {
        util::Ini ini;
        ini.load(weaponsPath());
        g_wCount = std::max(kWStart, std::min(kWMax, ini.geti("count", kWStart)));
        for (const auto& kv : ini.kv) {
            if (kv.first.rfind("slot.", 0) != 0) continue;
            const int n = atoi(kv.first.c_str() + 5);
            const size_t bar = kv.second.find('|');
            if (n < 1 || n > kWMax || bar == std::string::npos) continue;
            Saved sv;
            sv.name = cleanSaveName(kv.second.substr(0, bar));
            if (sv.name.empty() || !decodeKit(kv.second.substr(bar + 1), &sv.kit)) continue;
            g_saved[size_t(n - 1)] = sv;
            g_wCount = std::max(g_wCount, std::min(kWMax, (n + 9) / 10 * 10));
        }
        return;
    }
    util::Ini ini;  // the first 0.13.0 builds' wsetup.N in settings.ini, once
    ini.load(settingsPath());
    size_t at = 0;
    for (const auto& kv : ini.kv) {
        if (kv.first.rfind("wsetup.", 0) != 0 || at >= g_saved.size()) continue;
        const std::vector<std::string> p = util::split(kv.second, '|');
        if (p.size() < 3) continue;
        Saved sv;
        sv.name = cleanSaveName(p[1]);
        sv.kit.weapon = uint32_t(strtoul(p[0].c_str(), nullptr, 16));
        for (const std::string& pr : util::split(p[2], ','))
            if (const size_t c = pr.find(':'); c != std::string::npos)
                sv.kit.slots.push_back({uint32_t(strtoul(pr.substr(0, c).c_str(), nullptr, 16)), uint32_t(strtoul(pr.substr(c + 1).c_str(), nullptr, 16))});
        if (sv.kit.weapon && !sv.name.empty()) g_saved[at++] = sv;
    }
    if (at) {
        g_wCount = std::max(kWStart, std::min(kWMax, int((at + 9) / 10 * 10)));
        storeSaved();
        std::vector<std::pair<std::string, std::string>> keep;
        for (auto& kv : ini.kv)
            if (kv.first.rfind("wsetup.", 0) != 0) keep.push_back(kv);
        ini.kv = std::move(keep);
        ini.saveSoon(settingsPath(), "# KastCity settings (written by the menu; safe to edit while the game is closed)\n");
    }
}
int freeSlot() {
    for (int i = 0; i < g_wCount; ++i)
        if (g_saved[size_t(i)].empty()) return i;
    return -1;
}
int usedSlots() {
    int n = 0;
    for (const Saved& s : g_saved) n += !s.empty();
    return n;
}
// The weapon g_weapon (or the one in your hands) as it is now, into slot i.
void saveWeaponInto(int i, uint32_t weapon, const std::string& name) {
    Saved sv;
    sv.name = cleanSaveName(name);
    if (sv.name.empty()) sv.name = weapons::label(weapon);
    if (!readKit(game::me(), weapon, &sv.kit))
        return util::notify("%s", i18n::tr("Own the weapon first (as Jason or Lucia): there's nothing on it to save").c_str());
    g_saved[size_t(i)] = sv;
    storeSaved();
    util::notify(i18n::tr("Saved \"%s\" in slot %d: %s").c_str(), sv.name.c_str(), i + 1, kitText(sv.kit).c_str());
    ui::refresh();
}
// Worker fiber: a saved weapon put back 1:1 (given first when you don't have it).
void putOnJob(int i) {
    if (i < 0 || i >= kWMax || g_saved[size_t(i)].empty()) return;
    const Saved sv = g_saved[size_t(i)];
    jobs::post(util::fmt("Fitting %s", sv.name.c_str()).c_str(), [sv] {
        const Ped me = game::me();
        Gun g;
        if (!readGun(me, sv.kit.weapon, &g)) {
            weapons::giveTo(me, sv.kit.weapon);
            for (int k = 0; k < 30 && !readGun(me, sv.kit.weapon, &g); ++k) WAIT(100);
        }
        int no = 0;
        const int n = applyKit(me, sv.kit, &no);
        if (WEAPON::HAS_PED_GOT_WEAPON(me, sv.kit.weapon, 0, FALSE)) WEAPON::SET_CURRENT_PED_WEAPON(me, sv.kit.weapon, TRUE, 0, FALSE, FALSE, 0);
        if (n) redraw(me, sv.kit.weapon);
        if (no) util::notify(i18n::tr("%s: %d set, %d the game didn't take").c_str(), sv.name.c_str(), n, no);
        else util::notify(i18n::tr("%s: on (%d changed)").c_str(), sv.name.c_str(), n);
        ui::refresh();
    });
}
void savedRow(ui::Menu& m, int i) {
    const Saved& s = g_saved[size_t(i)];
    const std::string gun = weapons::label(s.kit.weapon);
    m.action(util::fmt("%d. %s", i + 1, s.name.c_str()),
             util::fmt(i18n::tr("Your %s exactly as saved: %s. Enter equips it (giving it first if needed); Right "
                                "opens its page.").c_str(),
                       gun.empty() ? util::fmt("%08X", s.kit.weapon).c_str() : gun.c_str(), kitText(s.kit).c_str()),
             [i] { putOnJob(i); })
        .val([gun] { return gun; })
        .right([i] {
            g_savedSel = i;
            ui::push(g_savedPage);
        }, "Open")
        .thing("weapon_setup", std::to_string(i + 1));
}

int gunIndex(uint32_t w) {
    for (size_t i = 0; i < std::size(kWmWeapons); ++i)
        if (kWmWeapons[i].weapon == w) return int(i);
    return -1;
}
int buildCount(uint32_t w) {
    const int gi = gunIndex(w);
    int n = 0;
    for (const WmBuild& b : kWmBuilds) n += b.weapon == gi;
    return n;
}
// A build as a whole setup: Stock Setup, then the build's own parts and finishes over it.
std::vector<std::pair<int, uint32_t>> buildPlan(const WmWeapon& g, const WmBuild& b) {
    std::vector<std::pair<int, uint32_t>> plan = planFor(g, Stock, true);
    for (uint16_t k = 0; k < b.count; ++k) {
        const WmBuildSlot& bs = kWmBuildSlots[b.first + k];
        for (auto& [si, h] : plan)
            if (kWmSlots[si].slot == bs.slot) h = bs.part;
    }
    return plan;
}
// "Flash Hider, 40-Round Polymer, Stiff Tip Ranger + 2 more" (parts first; finishes counted), and every part for the help.
std::pair<std::string, std::string> buildText(const WmWeapon& g, const WmBuild& b) {
    std::vector<std::string> parts, all;
    int finishes = 0;
    for (uint16_t k = 0; k < b.count; ++k) {
        const WmBuildSlot& bs = kWmBuildSlots[b.first + k];
        for (uint16_t i = 0; i < g.count; ++i) {
            const WmSlot& s = kWmSlots[g.first + i];
            if (s.slot != bs.slot) continue;
            const Choices c = choicesOf(s);
            std::string name;
            for (size_t j = 0; j < c.hash.size(); ++j)
                if (c.hash[j] == bs.part) name = c.name[j];
            const std::string label = s.finish ? i18n::tr(kindPart(s.kind, true)) + " " + i18n::tr(kindPart(s.kind, false))
                                               : i18n::tr(kindPart(s.kind, false));
            all.push_back(label + ": " + name);
            if (s.finish) ++finishes;
            else parts.push_back(name);
        }
    }
    std::string head;
    for (size_t i = 0; i < parts.size() && i < 3; ++i) head += (i ? ", " : "") + parts[i];
    if (parts.size() > 3) head += util::fmt(i18n::tr(" + %d more").c_str(), int(parts.size() - 3));
    if (finishes) head += (head.empty() ? "" : ", ") + util::fmt(i18n::tr(finishes == 1 ? "%d finish" : "%d finishes").c_str(), finishes);
    std::string desc;
    for (const std::string& s : all) desc += (desc.empty() ? "" : "; ") + s;
    return {head, desc};
}

void gunRow(ui::Menu& m, uint32_t w, const std::string& value) {
    const std::string name = weapons::label(w).empty() ? util::fmt("%08X", w) : weapons::label(w);
    m.link(name, g_gunMenu, "Its parts, finishes, unique variants and setups.", [w] { g_weapon = w; g_pick.clear(); });
    if (!value.empty()) m.val([value] { return value; });
}

void buildGun(ui::Menu& m) {
    const WmWeapon* g = findGun(g_weapon);
    m.title = weapons::label(g_weapon);
    if (!g) return;
    readNow();
    if (!g_owned) {
        m.info(g_whyNot == "inventory" ? "Only Jason and Lucia" : "Not Yours Yet",
               g_whyNot == "inventory" ? "Weapon parts live in a story character's inventory: play as Jason or Lucia."
                                       : "Parts go on a weapon you own: give it to yourself first.");
        if (g_whyNot != "inventory") {
            const uint32_t w = g_weapon;
            m.action("Give It to Me", "Into your hands, as Give Weapons gives it; then its parts can be fitted.", [w] {
                weapons::giveMe(w);
                jobs::post("Reading the weapon", [] { ui::refresh(); });
            });
        }
    } else {
        const Totals t = totalsOf(*g, g_gun);
        m.link("About This Weapon", g_aboutMenu, "Its class, maker, caliber, magazine, damage, range and shop stats, "
               "from the game's own data.");
        m.info("Part Stats", "What the fitted parts add or take away, as the shop counts them: Handling, Accuracy, Range.",
               [t] { const std::string s = statText(t.handling, t.accuracy, t.range); return s.empty() ? i18n::tr("Stock") : s; });
    }
    // parts, in catalog order
    int partSlots = 0, finishSlots = 0;
    for (uint16_t i = 0; i < g->count; ++i) {
        const int si = g->first + i;
        const WmSlot& s = kWmSlots[si];
        if (s.finish) { ++finishSlots; continue; }
        ++partSlots;
        const Choices c = choicesOf(s);
        if (!g_pick.count(s.slot)) g_pick[s.slot] = currentChoice(s, c);
        // Short: each part's shop stats as H(andling) A(ccuracy) R(ange) changes, and what it needs.
        std::string list;
        for (size_t k = 0; k < c.part.size(); ++k) {
            if (!c.part[k]) continue;
            const WmPart& p = *c.part[k];
            std::string st;
            if (p.handling) st += util::fmt(" H%+d", p.handling);
            if (p.accuracy) st += util::fmt(" A%+d", p.accuracy);
            if (p.range) st += util::fmt(" R%+d", p.range);
            const std::string nd = needText(p.needs);
            if (st.empty() && nd.empty()) continue;
            list += (list.empty() ? " " : "; ") + c.name[k] + st + (nd.empty() ? "" : " (" + util::fmt(i18n::tr("needs %s").c_str(), nd.c_str()) + ")");
        }
        std::string desc = i18n::tr("Left / Right to choose, Enter to fit it.");
        if (!list.empty()) desc += " " + i18n::tr("H handling, A accuracy, R range:") + list + ".";
        const uint32_t w = g_weapon;
        const std::vector<uint32_t> hashes = c.hash;
        const std::vector<std::string> names = c.name;
        const uint32_t slot = s.slot;
        m.list(i18n::tr(kindPart(s.kind, false)), &g_pick[s.slot], c.name, desc).noSave()
            .onEnter([w, si, slot, hashes, names] {
                const int k = g_pick[slot];
                if (k < 0 || k >= int(hashes.size())) return;
                applyJob(w, si, hashes[size_t(k)], names[size_t(k)]);
            });
        if (!g_owned) m.na();
    }
    if (finishSlots) m.link("Finishes", g_finishMenu, "Colors, coatings, wood stains and camo, region by region: the game's own palettes.")
                         .val([finishSlots] { return util::fmt("%d", finishSlots); });
    int variants = 0;
    const int vp = weapons::variantsOf(g_weapon, &variants);
    if (variants) m.link("Unique Variants", vp, "This weapon's named variants: each replaces its base part.")
                      .val([variants] { return util::fmt("%d", variants); });
    if (const int builds = buildCount(g_weapon))
        m.link("Game Builds", g_buildsMenu, "The game's own setups for this weapon, as gangs, cops and others carry "
               "it. Enter fits one whole.").val([builds] { return util::fmt("%d", builds); });
    const uint32_t w = g_weapon;
    m.action("Stock Setup", "Every part back to the one it comes with, optional ones off, finishes the game's own.", [w] {
        if (const WmWeapon* gg = findGun(w)) setupJob(w, planFor(*gg, Stock, true), i18n::tr("Stock Setup"));
    });
    m.action("Best Handling", "In each slot the part that handles best (then the most of the rest). Finishes stay.", [w] {
        if (const WmWeapon* gg = findGun(w)) setupJob(w, planFor(*gg, BestHandling, false), i18n::tr("Best Handling"));
    });
    m.action("Best Accuracy", "In each slot the most accurate part. Finishes stay.", [w] {
        if (const WmWeapon* gg = findGun(w)) setupJob(w, planFor(*gg, BestAccuracy, false), i18n::tr("Best Accuracy"));
    });
    m.action("Best Range", "In each slot the part with the most range. Finishes stay.", [w] {
        if (const WmWeapon* gg = findGun(w)) setupJob(w, planFor(*gg, BestRange, false), i18n::tr("Best Range"));
    });
    m.action("Random Setup", "Anything in every slot, finishes too.", [w] {
        if (const WmWeapon* gg = findGun(w)) setupJob(w, planFor(*gg, Random, true), i18n::tr("Random Setup"));
    });
    m.action("Save This Weapon...", "Saves it exactly as it is now (parts, finishes, unique variant) in the first "
             "free Saved Weapons slot.", [] {
        loadSaved();
        const int slot = freeSlot();
        if (slot < 0) return util::notify(g_wCount < kWMax ? "Every slot is used: Add More Slots on Saved Weapons" : "All 200 slots are used");
        const uint32_t w = g_weapon;
        ui::textInput("Name this weapon:", weapons::label(w), [slot, w](const std::string& s) { saveWeaponInto(slot, w, s); });
    });
    if (!g_owned) for (size_t k = m.items.size() - 6; k < m.items.size(); ++k) m.items[k].badge = ui::Badge::NA;
    loadSaved();
    for (int i = 0; i < kWMax; ++i)
        if (!g_saved[size_t(i)].empty() && g_saved[size_t(i)].kit.weapon == g_weapon) savedRow(m, i);
    gunplayRows(m);
}

void buildFinishes(ui::Menu& m) {
    const WmWeapon* g = findGun(g_weapon);
    if (!g) return;
    m.title = weapons::label(g_weapon) + " - " + i18n::tr("Finishes");
    for (const char* r : kWmRegions) {
        int n = 0;
        for (uint16_t i = 0; i < g->count; ++i) {
            const WmSlot& s = kWmSlots[g->first + i];
            n += s.finish && kindPart(s.kind, true) == r;
        }
        if (!n) continue;
        const std::string reg = r;
        m.link(i18n::tr(r), g_regionMenu, "Its color and coating (or stain, or pattern): the game's own palette.", [reg] { g_region = reg; })
            .val([n] { return util::fmt("%d", n); });
    }
}
void buildRegion(ui::Menu& m) {
    const WmWeapon* g = findGun(g_weapon);
    if (!g) return;
    m.title = i18n::tr(g_region);
    readNow();
    const uint32_t w = g_weapon;
    int n = 0;
    for (uint16_t i = 0; i < g->count; ++i) {
        const int si = g->first + i;
        const WmSlot& s = kWmSlots[si];
        if (!s.finish || kindPart(s.kind, true) != g_region) continue;
        ++n;
        const Choices c = choicesOf(s);
        if (!g_pick.count(s.slot)) g_pick[s.slot] = currentChoice(s, c);
        const std::vector<uint32_t> hashes = c.hash;
        const std::vector<std::string> names = c.name;
        const uint32_t slot = s.slot;
        const std::string aspect = kindPart(s.kind, false);
        m.list(i18n::tr(aspect == "Finish" ? "Finish" : aspect) + (aspect == "Finish" && n > 1 ? util::fmt(" %d", n) : ""), &g_pick[s.slot], c.name,
               util::fmt(i18n::tr("%d to choose from. Left / Right to choose, Enter to apply it; Game's Own takes it off.").c_str(), int(c.hash.size()) - 1))
            .noSave()
            .onEnter([w, si, slot, hashes, names] {
                const int k = g_pick[slot];
                if (k < 0 || k >= int(hashes.size())) return;
                applyJob(w, si, hashes[size_t(k)], names[size_t(k)]);
            });
        if (!g_owned) m.na();
    }
}
}  // namespace

bool customizable(uint32_t w) { return findGun(w) != nullptr; }

// ---- Kits: a weapon's setup 1:1 (Saved Loadouts, Saved Weapons) ----
bool readKit(const Ped& p, uint32_t weapon, Kit* out) {
    *out = Kit{};
    out->weapon = weapon;
    const WmWeapon* g = findGun(weapon);
    Gun gun;
    if (!g || !readGun(p, weapon, &gun)) return false;
    if (const Part* b = basePart(gun)) out->base = b->item;
    for (uint16_t i = 0; i < g->count; ++i) {
        const WmSlot& s = kWmSlots[g->first + i];
        uint32_t on = 0;
        for (const Part& pt : gun.parts)
            if (pt.slot == s.slot && pt.fitted && inUse(gun, pt)) on = pt.item;
        out->slots.push_back({s.slot, on});
    }
    return true;
}
std::string encodeKit(const Kit& k) {
    std::string s = util::fmt("%08X:%08X:", k.weapon, k.base);
    for (size_t i = 0; i < k.slots.size(); ++i) s += util::fmt("%s%08X=%08X", i ? "," : "", k.slots[i].first, k.slots[i].second);
    return s;
}
bool decodeKit(const std::string& s, Kit* out) {
    *out = Kit{};
    const std::vector<std::string> f = util::split(s, ':');
    if (f.size() < 2) return false;
    out->weapon = uint32_t(strtoul(f[0].c_str(), nullptr, 16));
    out->base = uint32_t(strtoul(f[1].c_str(), nullptr, 16));
    if (f.size() > 2)
        for (const std::string& pr : util::split(f[2], ','))
            if (const size_t eq = pr.find('='); eq != std::string::npos)
                out->slots.push_back({uint32_t(strtoul(pr.substr(0, eq).c_str(), nullptr, 16)), uint32_t(strtoul(pr.substr(eq + 1).c_str(), nullptr, 16))});
    return out->weapon != 0;
}
std::string kitText(const Kit& k) {
    const WmWeapon* g = findGun(k.weapon);
    int parts = 0, fins = 0;
    for (const auto& [slot, part] : k.slots) {
        if (!part || !g) continue;
        for (uint16_t i = 0; i < g->count; ++i)
            if (kWmSlots[g->first + i].slot == slot) {
                bool dflt = false;  // a slot's own default part isn't "a part"
                const WmSlot& s = kWmSlots[g->first + i];
                for (uint16_t q = 0; s.palette < 0 && q < s.count; ++q) dflt |= kWmParts[s.first + q].hash == part && (kWmParts[s.first + q].flags & 1);
                if (!dflt) (s.finish ? fins : parts) += 1;
            }
    }
    std::string t;
    if (g && k.base && k.base != g->basePart) t = i18n::tr("unique variant");
    if (parts) t += (t.empty() ? "" : ", ") + util::fmt(i18n::tr(parts == 1 ? "%d part" : "%d parts").c_str(), parts);
    if (fins) t += (t.empty() ? "" : ", ") + util::fmt(i18n::tr(fins == 1 ? "%d finish" : "%d finishes").c_str(), fins);
    return t.empty() ? i18n::tr("stock") : t;
}
// Worker fiber: the base part first (a unique variant, or the standard one back: in the gun's own slot), then every slot.
int applyKit(const Ped& p, const Kit& k, int* failedOut) {
    const WmWeapon* g = findGun(k.weapon);
    int changed = 0, failed = 0;
    if (!g) return 0;
    Gun gun;
    if (!readGun(p, k.weapon, &gun)) {
        if (failedOut) *failedOut = 1;
        return 0;
    }
    const Part* b = basePart(gun);
    if (k.base && g->baseSlot && (!b || b->item != k.base)) {
        const std::string r = fit(p, k.weapon, k.base, g->baseSlot);
        (r.empty() ? changed : failed) += 1;
    }
    for (const auto& [slot, part] : k.slots)
        for (uint16_t i = 0; i < g->count; ++i) {
            const int si = g->first + i;
            if (kWmSlots[si].slot != slot) continue;
            bool same = false;
            if (readGun(p, k.weapon, &gun)) {
                uint32_t on = 0;
                for (const Part& pt : gun.parts)
                    if (pt.slot == slot && pt.fitted && inUse(gun, pt)) on = pt.item;
                same = on == part;
            }
            if (same) break;
            (setSlot(k.weapon, kWmSlots[si], part, nullptr).empty() ? changed : failed) += 1;
            break;
        }
    if (failedOut) *failedOut = failed;
    return changed;
}

int buildMenu() {
    g_menu = ui::create("Customize Weapons", "weapon_customize");
    g_gunMenu = ui::create("Weapon", "weapon_customize_gun");
    g_finishMenu = ui::create("Finishes", "weapon_finishes");
    g_buildsMenu = ui::create("Game Builds", "weapon_builds");
    g_aboutMenu = ui::create("About This Weapon", "weapon_about");
    ui::get(g_buildsMenu).remember = false;
    ui::get(g_aboutMenu).remember = false;
    ui::get(g_buildsMenu).rebuild = [](ui::Menu& m) {
        const WmWeapon* g = findGun(g_weapon);
        const int gi = gunIndex(g_weapon);
        m.title = weapons::label(g_weapon) + " - " + i18n::tr("Game Builds");
        if (!g) return;
        readNow();
        int n = 0;
        for (const WmBuild& b : kWmBuilds) {
            if (b.weapon != gi) continue;
            ++n;
            const auto [head, all] = buildText(*g, b);
            const uint32_t w = g_weapon;
            const WmBuild bb = b;
            const std::string label = util::fmt("%d. %s", n, head.c_str());
            m.action(label, util::fmt(i18n::tr("Fits this whole setup (the rest stock): %s.").c_str(), all.c_str()), [w, bb, n] {
                if (const WmWeapon* gg = findGun(w)) setupJob(w, buildPlan(*gg, bb), util::fmt(i18n::tr("Game Build %d").c_str(), n));
            });
            if (!g_owned) m.na();
        }
    };
    ui::get(g_aboutMenu).rebuild = [](ui::Menu& m) {
        const int gi = gunIndex(g_weapon);
        m.title = weapons::label(g_weapon) + " - " + i18n::tr("About");
        if (gi < 0) return;
        const WmInfo& f = kWmInfo[gi];
        auto text = [&m](const char* label, const char* v, const char* desc) {
            if (v && *v) m.info(label, desc, [s = std::string(v)] { return i18n::tr(s.c_str()); });
        };
        text("Class", f.cls, "What the shop calls it.");
        text("Maker", f.maker, "Who makes it.");
        text("Caliber", f.caliber, "The round it fires.");
        text("Firing Mode", f.mode, "How it fires.");
        if (f.clip) m.info("Magazine", "Rounds in a magazine as it comes (magazine parts change it).", [c = f.clip] { return util::fmt("%d", c); });
        if (f.ammoMax) m.info("Most Ammo", "The most ammo of its kind you can carry.", [c = f.ammoMax] { return util::fmt("%d", c); });
        if (f.hit > 0) m.info("Damage per Hit", "The game's base damage of one hit, before headshots, armour and falloff.",
                              [d = f.hit] { return util::fmt("%.0f", d); });
        if (f.reach > 0) m.info("Range", "How far its shots reach.", [r = f.reach] { return util::fmt("%.0f m", r); });
        if (f.accuracy || f.damage || f.handling || f.range) {
            auto bar = [](int v) { return util::fmt("%d / 100", v); };
            m.info("Shop: Accuracy", "The gun shop's bar, before parts.", [b = bar(f.accuracy)] { return b; });
            m.info("Shop: Damage", "The gun shop's bar, before parts.", [b = bar(f.damage)] { return b; });
            m.info("Shop: Handling", "The gun shop's bar, before parts.", [b = bar(f.handling)] { return b; });
            m.info("Shop: Range", "The gun shop's bar, before parts.", [b = bar(f.range)] { return b; });
        }
        if (g_owned) {
            const WmWeapon* g = findGun(g_weapon);
            if (g) {
                const Totals t = totalsOf(*g, g_gun);
                m.info("Your Parts Add", "What the fitted parts add or take away, as the shop counts them.",
                       [t] { const std::string s = statText(t.handling, t.accuracy, t.range); return s.empty() ? i18n::tr("Nothing (stock)") : s; });
            }
        }
    };
    g_regionMenu = ui::create("Finish", "weapon_finish_region");
    g_setupsMenu = ui::create("Saved Weapons", "weapon_setups");
    g_savedPage = ui::create("Saved Weapon", "weapon_saved");
    g_saveAsPage = ui::create("Save Weapon in Hand As...", "weapon_save_as");
    g_allMenu = ui::create("Every Weapon", "weapon_customize_all");
    for (int id : {g_gunMenu, g_finishMenu, g_regionMenu, g_setupsMenu, g_savedPage, g_saveAsPage}) ui::get(id).remember = false;
    ui::get(g_allMenu).copies = true;  // the weapons again: Search All finds them as weapons, not as these links
    ui::get(g_gunMenu).rebuild = buildGun;
    ui::get(g_finishMenu).rebuild = buildFinishes;
    ui::get(g_regionMenu).rebuild = buildRegion;
    ui::get(g_menu).rebuild = [](ui::Menu& m) {
        const Ped me = game::me();
        const uint32_t h = held(me);
        if (customizable(h)) {
            const std::string name = weapons::label(h);
            m.link("Weapon in Hand", g_gunMenu, "The weapon you're holding: its parts, finishes, unique variants and setups.",
                   [h] { g_weapon = h; g_pick.clear(); })
                .val([name] { return name; });
        } else {
            m.info("Weapon in Hand", "Hold a firearm (or a knife, a bat...) to customize it here.", [] { return i18n::tr("None"); });
        }
        for (uint32_t w : weapons::carriedList(me))
            if (customizable(w) && w != h) gunRow(m, w, i18n::tr("Carried"));
        m.link("Every Weapon", g_allMenu, "Every weapon with parts or finishes (85). Ones you don't have can be "
                                          "given from there.")
            .val([] { return util::fmt("%zu", std::size(kWmWeapons)); });
        m.action("Search Weapons", "Find a weapon that takes parts by typing its name, and open its page here.", [] { search::openIn("Customize Weapons"); })
            .val([] { return std::string("/"); });
        m.link("Saved Weapons", g_setupsMenu, "Up to 200 weapons saved exactly (parts, finishes, unique variant). "
               "Enter puts one back, giving it first if needed.").val([] {
            loadSaved();
            return util::fmt("%d", usedSlots());
        });
        gunplayRows(m);
    };
    search::addSource("Customize Weapons", [](ui::Menu& m, const std::string& q) {
        const std::string l = util::lower(util::trim(q));
        if (l.empty()) return;
        std::vector<std::pair<std::string, uint32_t>> hits;
        for (const WmWeapon& g : kWmWeapons) {
            const std::string nm = weapons::label(g.weapon);
            if (!nm.empty() && util::lower(nm).find(l) != std::string::npos) hits.push_back({nm, g.weapon});
        }
        std::sort(hits.begin(), hits.end());
        for (const auto& h : hits) gunRow(m, h.second, "");
    }, {}, false);  // Everything already lists these weapons (as Weapons): only through Look In or Search Weapons
    ui::get(g_allMenu).rebuild = [](ui::Menu& m) {
        std::vector<std::pair<std::string, uint32_t>> all;
        for (const WmWeapon& g : kWmWeapons) all.push_back({weapons::label(g.weapon), g.weapon});
        std::sort(all.begin(), all.end());
        for (const auto& [name, w] : all)
            if (!name.empty()) gunRow(m, w, "");
    };
    ui::get(g_setupsMenu).rebuild = [](ui::Menu& m) {
        loadSaved();
        m.action("Save Weapon in Hand...", "Saves the weapon in your hands exactly as it is (parts, finishes, unique "
                 "variant) in the first free slot.", [] {
            const uint32_t w = held(game::me());
            if (!customizable(w)) return util::notify("Hold the weapon you want to save first");
            const int slot = freeSlot();
            if (slot < 0) return util::notify(g_wCount < kWMax ? "Every slot is used: Add More Slots, or Save Weapon in Hand As... over one"
                                                               : "All 200 slots are used: Save Weapon in Hand As... over one");
            ui::textInput("Name this weapon:", weapons::label(w), [slot, w](const std::string& s) { saveWeaponInto(slot, w, s); });
        });
        m.link("Save Weapon in Hand As...", g_saveAsPage, "Into a slot you pick, replacing what's there.");
        for (int i = 0; i < g_wCount; ++i)
            if (!g_saved[size_t(i)].empty()) savedRow(m, i);
        m.info("Free Slots", "Saved weapons are kept in KastCity\\weapons_saved.ini.",
               [] { return util::fmt("%d / %d", g_wCount - std::min(g_wCount, usedSlots()), g_wCount); });
        if (g_wCount < kWMax)
            m.action("Add More Slots", util::fmt(i18n::tr("10 more weapon slots (%d now, up to %d).").c_str(), g_wCount, kWMax), [] {
                g_wCount = std::min(kWMax, g_wCount + 10);
                storeSaved();
                ui::refresh();
            });
    };
    ui::get(g_saveAsPage).rebuild = [](ui::Menu& m) {
        loadSaved();
        for (int i = 0; i < g_wCount; ++i) {
            const Saved& sv = g_saved[size_t(i)];
            m.action(sv.empty() ? util::fmt(i18n::tr("%d. (empty)").c_str(), i + 1) : util::fmt("%d. %s", i + 1, sv.name.c_str()),
                     sv.empty() ? i18n::tr("Saves the weapon in your hands here.") : i18n::tr("Replaces this one with the weapon in your hands."), [i] {
                const uint32_t w = held(game::me());
                if (!customizable(w)) return util::notify("Hold the weapon you want to save first");
                const std::string def = g_saved[size_t(i)].empty() ? weapons::label(w) : g_saved[size_t(i)].name;
                ui::textInput("Name this weapon:", def, [i, w](const std::string& s) {
                    saveWeaponInto(i, w, s);
                    ui::pop();
                });
            });
        }
    };
    ui::get(g_savedPage).rebuild = [](ui::Menu& m) {
        loadSaved();
        if (g_savedSel < 0 || g_savedSel >= kWMax || g_saved[size_t(g_savedSel)].empty()) return;
        const Saved& sv = g_saved[size_t(g_savedSel)];
        m.title = sv.name;
        m.action("Put It On", "Equips the weapon exactly as saved: parts, finishes and unique variant (given first "
                              "if needed).",
                 [] { putOnJob(g_savedSel); });
        m.action("Overwrite With It As It Is Now", "Saves this weapon again as you have it now.", [] {
            const Saved& cur = g_saved[size_t(g_savedSel)];
            saveWeaponInto(g_savedSel, cur.kit.weapon, cur.name);
        });
        const uint32_t w = sv.kit.weapon;
        m.link("Customize It", g_gunMenu, "Its page in Customize Weapons.", [w] { g_weapon = w; g_pick.clear(); });
        m.action("Rename...", "Give it a new name.", [] {
            ui::textInput("New name:", g_saved[size_t(g_savedSel)].name, [](const std::string& s) {
                const std::string n = cleanSaveName(s);
                if (n.empty() || g_savedSel < 0 || g_saved[size_t(g_savedSel)].empty()) return;
                g_saved[size_t(g_savedSel)].name = n;
                storeSaved();
                ui::refresh();
            });
        });
        m.action("Delete", "Press twice to empty this slot.", [] {
            const double t = util::now();
            if (t > g_wDeleteArmed) { g_wDeleteArmed = t + 3.0; return util::notify("Press Delete again to confirm"); }
            g_wDeleteArmed = 0;
            const std::string n = g_saved[size_t(g_savedSel)].name;
            g_saved[size_t(g_savedSel)] = Saved{};
            g_savedSel = -1;
            storeSaved();
            util::notify("Deleted \"%s\"", n.c_str());
            ui::pop();
        });
        // what's on it, slot by slot
        const WmWeapon* g = findGun(w);
        if (g && sv.kit.base && sv.kit.base != g->basePart)
            m.info("Unique Variant", "", [b = sv.kit.base, n = std::string(i18n::nameHash("weapon", sv.kit.base, ""))] {
                return n.empty() ? util::fmt("%08X", b) : n;
            });
        for (const auto& [slot, part] : sv.kit.slots) {
            if (!g || !part) continue;
            for (uint16_t i = 0; i < g->count; ++i) {
                const WmSlot& s = kWmSlots[g->first + i];
                if (s.slot != slot) continue;
                const Choices c = choicesOf(s);
                std::string name;
                for (size_t k = 0; k < c.hash.size(); ++k)
                    if (c.hash[k] == part) name = c.name[k];
                const std::string label = s.finish ? i18n::tr(kindPart(s.kind, true)) + " " + i18n::tr(kindPart(s.kind, false))
                                                   : i18n::tr(kindPart(s.kind, false));
                m.info(label, "", [name] { return name; });
            }
        }
    };
    // Favorites: = on a saved weapon puts it on Favorites > Saved Weapons.
    favorites::addKind("weapon_setup", "Saved Weapons", "Your favorite saved weapons: Enter puts one on, exactly as saved.",
                       [](ui::Menu& m, const std::string& id) {
        loadSaved();
        const int i = atoi(id.c_str()) - 1;
        if (i < 0 || i >= kWMax || g_saved[size_t(i)].empty()) return false;
        savedRow(m, i);
        return true;
    });
    return g_menu;
}
}  // namespace wmods

// === KastCity Unit: aimassist ===
namespace aimassist {
namespace {
using engine::Handle;
using engine::Vec3;
namespace eng = engine;

enum Mode { kOff, kBullet, kDirect };
enum Part { kHead, kChest, kNeck, kPelvis, kAutoPart };
enum Filter { kHostile, kHostileLawGangs, kAll };
enum Priority { kCrosshair, kClosest, kThreat };

constexpr int kMaxCandidates = 64, kMaxProbes = 4, kMaxInFlight = 16;
constexpr float kHeadUp = 0.62f, kNeckUp = 0.46f, kChestUp = 0.22f, kPelvisUp = -0.02f;
constexpr float kStickyBonus = 0.015f;
constexpr double kScanEvery = 0.25, kSelectEvery = 1.0 / 30.0, kShotGap = 0.05, kBulletCheck = 0.15, kForgetRejected = 5.0;

int g_mode = kOff, g_part = kHead, g_filter = kHostileLawGangs, g_priority = kCrosshair;
int g_fov = 12, g_maxDist = 100, g_damage = 100;
bool g_los = true, g_showFov = true, g_showLock = true, g_aimOnly = false;

struct Candidate {
    Handle ped;
    uint64_t model = 0;
    bool lawOrGang = false;
};
struct Lock {
    Handle ped;
    uint64_t model = 0;
    bool lawOrGang = false;
    bool inVehicle = false;
    bool chestFallback = false;
    Vec3 aim;
    float sx = 0, sy = 0, distance = 0, radius = 0;
    bool hostile = false;
};
struct Shot {
    Handle target;
    uint32_t weapon = 0;
    int hpBefore = 0, damage = 0;
    Vec3 dir;
    double due = 0;
};

std::vector<Candidate> g_candidates;
std::vector<Handle> g_rejected;
Lock g_lock;
std::vector<Shot> g_inFlight;
double g_nextScan = 0, g_nextSelect = 0, g_nextShot = 0, g_nextMissLog = 0, g_nextFallbackLog = 0, g_forgetAt = 0;
uint32_t g_weapon = 0;
bool g_armed = false, g_probeWarned = false, g_logged = false;

void clearTracking() {
    g_lock = {};
    g_inFlight.clear();
    g_candidates.clear();
    g_rejected.clear();
    g_nextScan = g_nextSelect = g_nextShot = 0;
    g_armed = false;
    g_weapon = 0;
}

bool lawOrGangCategory(const std::string& c) {
    for (const char* k : {"Police & Law", "SWAT & Tactical", "Military & Coast Guard", "Security & Guards", "Gangs",
                          "Criminals & Prisoners"})
        if (c == k) return true;
    return false;
}

float partOffset(int part, bool inVeh) {
    switch (part) {
    case kChest:  return inVeh ? 0.15f : kChestUp;
    case kNeck:   return inVeh ? 0.34f : kNeckUp;
    case kPelvis: return inVeh ? -0.05f : kPelvisUp;
    case kHead:
    case kAutoPart:
    default:      return inVeh ? 0.45f : kHeadUp;
    }
}

void scan(double now, Handle me) {
    g_weapon = eng::weapon::held(me);
    g_armed = eng::weapon::isGun(g_weapon);
    std::vector<Candidate> prev;
    prev.swap(g_candidates);
    if (!g_armed) return;
    if (now >= g_forgetAt) {
        g_rejected.clear();
        g_forgetAt = now + kForgetRejected;
    }
    const Handle story = eng::world::storyCharacter();
    const Vec3 origin = eng::entity::position(me);
    const float reach = float(g_maxDist) + 15.f;
    auto add = [&](const Handle& p, bool inReach) {
        if (int(g_candidates.size()) >= kMaxCandidates || !p.valid() || p == me || p == story) return;
        for (const Candidate& c : g_candidates)
            if (c.ped == p) return;
        for (const Handle& r : g_rejected)
            if (r == p) return;
        if (!inReach && (!eng::entity::exists(p) || eng::dist(eng::entity::position(p), origin) > reach)) return;
        if (eng::entity::isDead(p) || eng::ped::isKilled(p)) return;
        for (const Candidate& c : prev)
            if (c.ped == p) {
                g_candidates.push_back(c);
                return;
            }
        Candidate c{p, eng::entity::model(p), false};
        const models::Model* m = models::find(models::PEDS, c.model);
        if (!eng::ped::isHuman(p) || (m && m->category.rfind("Animals", 0) == 0)) {
            if (g_rejected.size() < 128) g_rejected.push_back(p);
            return;
        }
        c.lawOrGang = m && lawOrGangCategory(m->category);
        g_candidates.push_back(c);
    };
    const std::vector<Handle> around = eng::world::nearbyPeds(float(g_maxDist), kMaxCandidates);
    for (const Handle& p : around) add(p, true);
    if (around.size() >= 12)
        for (size_t i = around.size() - 4; i < around.size() && int(g_candidates.size()) < kMaxCandidates; ++i)
            for (const Handle& p : eng::world::pedsNear(around[i], 16)) add(p, false);
}

bool visiblePoint(Handle ped, Vec3 aim, Vec3 cam, Handle ignore) {
    Vec3 at;
    Handle hit;
    switch (eng::world::probe(cam, aim, ignore, &at, &hit)) {
    case eng::world::Probe::Clear:
        return true;
    case eng::world::Probe::Hit:
        return hit == ped || eng::dist(at, aim) <= 0.65f ||
               (hit.valid() && eng::ped::inAnyVehicle(ped) && eng::ped::vehicleUsing(ped) == hit);
    default:
        if (!g_probeWarned) {
            g_probeWarned = true;
            util::log("aim assist: the game gave no line-of-sight answer; targets aren't checked for walls");
        }
        return true;
    }
}

Lock select(Handle me, Vec3 cam) {
    if (!g_armed || g_candidates.empty()) return {};
    const Vec3 origin = eng::entity::position(me);
    const float aspect = ui::winAspect(), maxRadius = float(g_fov) * 0.01f;
    Lock in[kMaxCandidates];
    int n = 0;
    for (const Candidate& c : g_candidates) {
        Vec3 base = eng::entity::position(c.ped);
        const float d = eng::dist(base, origin);
        if (!(d <= float(g_maxDist))) continue;
        const bool inVeh = eng::ped::inAnyVehicle(c.ped);
        Vec3 pos = base;
        pos.z += partOffset(g_part, inVeh);
        float sx, sy;
        if (!eng::screen::project(pos, &sx, &sy)) continue;
        const float dx = (sx - 0.5f) * aspect, dy = sy - 0.5f, r = std::sqrt(dx * dx + dy * dy);
        if (!(r <= maxRadius)) continue;
        const bool hostile = eng::ped::inCombatWith(c.ped, me);
        in[n++] = {c.ped, c.model, c.lawOrGang, inVeh, false, pos, sx, sy, d, r, hostile};
    }
    std::sort(in, in + n, [](const Lock& a, const Lock& b) {
        if (g_priority == kThreat && a.hostile != b.hostile) return a.hostile;
        if (g_priority == kClosest) {
            const float da = a.ped == g_lock.ped ? a.distance - 2.5f : a.distance;
            const float db = b.ped == g_lock.ped ? b.distance - 2.5f : b.distance;
            if (da != db) return da < db;
        }
        const float ra = a.ped == g_lock.ped ? a.radius - kStickyBonus : a.radius;
        const float rb = b.ped == g_lock.ped ? b.radius - kStickyBonus : b.radius;
        if (ra != rb) return ra < rb;
        return a.ped == g_lock.ped && b.ped != g_lock.ped;
    });
    const Handle myVeh = eng::ped::inAnyVehicle(me) ? eng::world::playerVehicle() : Handle{};
    const Handle ignore = myVeh.valid() ? myVeh : me;
    int probes = 0;
    for (int i = 0; i < n; ++i) {
        Lock t = in[i];
        if (!eng::entity::exists(t.ped) || eng::entity::isDead(t.ped) || eng::ped::isKilled(t.ped) ||
            bodyguards::isBodyguard(t.ped))
            continue;
        if (myVeh.valid() && t.inVehicle && eng::ped::vehicleUsing(t.ped) == myVeh) continue;
        const bool byType = g_filter == kAll || (g_filter == kHostileLawGangs && t.lawOrGang);
        if (!byType && !t.hostile) continue;
        if (g_los) {
            if (probes++ >= kMaxProbes) break;
            if (!visiblePoint(t.ped, t.aim, cam, ignore)) {
                if (g_part == kAutoPart) {
                    Vec3 chest = eng::entity::position(t.ped);
                    chest.z += partOffset(kChest, t.inVehicle);
                    float cx, cy;
                    if (eng::screen::project(chest, &cx, &cy)) {
                        const float cdx = (cx - 0.5f) * aspect, cdy = cy - 0.5f;
                        const float cr = std::sqrt(cdx * cdx + cdy * cdy);
                        if (cr <= maxRadius && probes < kMaxProbes && (++probes, visiblePoint(t.ped, chest, cam, ignore))) {
                            t.aim = chest;
                            t.sx = cx;
                            t.sy = cy;
                            t.radius = cr;
                            t.chestFallback = true;
                            return t;
                        }
                    }
                }
                continue;
            }
        }
        return t;
    }
    return {};
}

bool follow(Handle me) {
    if (!eng::entity::exists(g_lock.ped) || eng::entity::isDead(g_lock.ped) || eng::ped::isKilled(g_lock.ped))
        return false;
    Vec3 pos = eng::entity::position(g_lock.ped);
    const float d = eng::dist(pos, eng::entity::position(me));
    if (!(d <= float(g_maxDist))) return false;
    const int effPart = (g_part == kAutoPart && g_lock.chestFallback) ? kChest : g_part;
    pos.z += partOffset(effPart, g_lock.inVehicle);
    float sx, sy;
    if (!eng::screen::project(pos, &sx, &sy)) return false;
    const float dx = (sx - 0.5f) * ui::winAspect(), dy = sy - 0.5f, r = std::sqrt(dx * dx + dy * dy);
    if (!(r <= float(g_fov) * 0.01f)) return false;
    g_lock.aim = pos;
    g_lock.sx = sx;
    g_lock.sy = sy;
    g_lock.distance = d;
    g_lock.radius = r;
    return true;
}

void hit(Handle me, const Shot& s, int hp, bool fallback) {
    const int next = hp > s.damage ? hp - s.damage : 0;
    eng::entity::setHealthBy(s.target, next, me);
    if (next == 0) {
        eng::entity::push(s.target, Vec3{s.dir.x * 6.f, s.dir.y * 6.f, s.dir.z * 2.f + 1.5f});
        if (g_lock.ped == s.target) g_lock = {};
    }
    if (!fallback) return;
    for (Shot& o : g_inFlight)
        if (o.target == s.target) o.hpBefore -= hp - next;
    const double now = util::now();
    if (now >= g_nextFallbackLog) {
        g_nextFallbackLog = now + 5.0;
        util::log("aim assist: a bullet (weapon %08X) didn't hurt its target; %d health taken instead (%d -> %d)",
                  s.weapon, hp - next, hp, next);
    }
}

void settle(double now, Handle me) {
    for (size_t i = 0; i < g_inFlight.size();) {
        if (now < g_inFlight[i].due) {
            ++i;
            continue;
        }
        const Shot s = g_inFlight[i];
        g_inFlight.erase(g_inFlight.begin() + long(i));
        if (!eng::entity::exists(s.target) || eng::entity::isDead(s.target)) continue;
        const int hp = eng::entity::health(s.target);
        if (hp < s.hpBefore) continue;
        hit(me, s, hp, true);
    }
}

void fire(double now, Handle me, Vec3 cam) {
    g_nextShot = now + kShotGap;
    if (!g_lock.ped.valid()) {
        if (now >= g_nextMissLog) {
            g_nextMissLog = now + 10.0;
            util::log("aim assist: a shot with nobody locked (%d people around, filter %d, circle %d%%, line of sight %s)",
                      int(g_candidates.size()), g_filter, g_fov, g_los ? "on" : "off");
        }
        return;
    }
    const Vec3 to = g_lock.aim;
    const float len = eng::dist(cam, to);
    Vec3 dir{0, 1, 0};
    if (len > 0.001f && std::isfinite(len)) dir = Vec3{(to.x - cam.x) / len, (to.y - cam.y) / len, (to.z - cam.z) / len};
    const bool headHit = (g_part == kHead) || (g_part == kAutoPart && !g_lock.chestFallback);
    const int dmg = headHit ? g_damage * 2 : (g_part == kNeck ? (g_damage * 3) / 2 : g_damage);
    const Shot s{g_lock.ped, g_weapon, eng::entity::health(g_lock.ped), dmg, dir, now + kBulletCheck};
    if (!g_logged) {
        g_logged = true;
        util::log("aim assist: first shot this session (%s, weapon %08X, %.0f m)",
                  g_mode == kDirect ? "direct hit" : "bullet", g_weapon, g_lock.distance);
    }
    if (g_mode == kDirect) {
        hit(me, s, s.hpBefore, false);
        return;
    }
    const Vec3 from{to.x - dir.x * 0.60f, to.y - dir.y * 0.60f, to.z - dir.z * 0.60f};
    const Vec3 through{to.x + dir.x * 1.20f, to.y + dir.y * 1.20f, to.z + dir.z * 1.20f};
    eng::weapon::fireBullet(from, through, s.damage, g_weapon, me);
    if (int(g_inFlight.size()) < kMaxInFlight) g_inFlight.push_back(s);
}

void dot(float x, float y, float w, float h, uint32_t colour) { ui::rect(x - w * 0.5f, y - h * 0.5f, w, h, colour); }

void drawRing(float aspect) {
    constexpr float kTau = 6.2831853f;
    const float radius = float(g_fov) * 0.01f;
    const float size = std::max(ui::PY(1.5f), 0.0018f);
    const int segments = std::clamp(int(kTau * radius / (2.5f * size)), 36, 108);
    const uint32_t acc = ui::accent();
    const uint32_t colour = g_lock.ped.valid() ? ((acc & 0xFFFFFF00u) | 0xB8u) : 0xE2E8F060u;
    const float step = kTau / float(segments), c = std::cos(step), s = std::sin(step);
    float x = radius, y = 0;
    for (int i = 0; i < segments; ++i) {
        dot(0.5f + x / aspect, 0.5f + y, size / aspect, size, colour);
        const float nx = x * c - y * s;
        y = x * s + y * c;
        x = nx;
    }
}

void drawLock(float aspect) {
    const float x = g_lock.sx, y = g_lock.sy;
    const float half = std::max(ui::PY(5.f), 0.0055f), corner = half * 0.65f;
    const float stroke = std::max(ui::PY(1.2f), 0.0014f);
    const uint32_t acc = ui::accent();
    const uint32_t lineCol = (acc & 0xFFFFFF00u) | 0x70u;
    const uint32_t boxCol = (acc & 0xFFFFFF00u) | 0xE8u;
    if (g_lock.radius > half * 1.5f) {
        const float end = 1.f - half * 1.5f / g_lock.radius;
        for (int i = 1; i <= 12; ++i) {
            const float t = end * float(i) / 13.f;
            dot(0.5f + (x - 0.5f) * t, 0.5f + (y - 0.5f) * t, stroke / aspect, stroke, lineCol);
        }
    }
    const float l = x - half / aspect, r = x + half / aspect, t = y - half, b = y + half;
    const float cx = corner / aspect, sx = stroke / aspect;
    // Four crisp corner brackets + center dot
    ui::rect(l, t, cx, stroke, boxCol);
    ui::rect(l, t, sx, corner, boxCol);
    ui::rect(r - cx, t, cx, stroke, boxCol);
    ui::rect(r - sx, t, sx, corner, boxCol);
    ui::rect(l, b - stroke, cx, stroke, boxCol);
    ui::rect(l, b - corner, sx, corner, boxCol);
    ui::rect(r - cx, b - stroke, cx, stroke, boxCol);
    ui::rect(r - sx, b - corner, sx, corner, boxCol);
    dot(x, y, stroke * 1.6f / aspect, stroke * 1.6f, boxCol);
}

bool paused() { return freecam::active() || noclip::active() || spooner::active(); }
}  // namespace

int buildMenu() {
    const int id = ui::create("Aim Assist");
    ui::get(id).newIn = "0.12.1";
    ui::get(id)
        .list("Mode", &g_mode, {"Off", "Silent Aim (Bullet)", "Silent Aim (Direct Hit)"},
              "Your shots hit the person nearest the crosshair inside the circle. Bullet fires a real bullet at "
              "them; Direct Hit takes the damage straight off.",
              [] { clearTracking(); })
        .list("Aim Part", &g_part, {"Head", "Chest", "Neck", "Pelvis", "Auto (Head/Chest)"},
              "Where the shots go. Head shots deal double damage; Neck deals 1.5x; Auto picks Head when visible and falls back to Chest.")
        .list("Target Filter", &g_filter, {"Hostile Only", "Hostile, Police & Gangs", "All Living Peds"},
              "Who can be locked: people fighting you; also police, SWAT, soldiers, guards, gangs and criminals; or "
              "anyone. Never you, your bodyguards, anyone in your vehicle or animals.")
        .list("Target Priority", &g_priority, {"Crosshair", "Closest", "Threat"},
              "How targets inside the circle are ranked: nearest your crosshair, physically closest, or enemies fighting you first.")
        .integer("FOV Radius", &g_fov, 3, 35, 1, "%d%%", "The circle around your crosshair, as a share of the screen's height.")
        .integer("Max Distance", &g_maxDist, 20, 300, 10, "%d m", "The farthest a target can be from you.")
        .integer("Damage", &g_damage, 20, 500, 20, "%d",
                 "Each shot's damage to the chest: the bullet's in Bullet mode, the health taken in Direct Hit mode.")
        .toggle("Line-of-Sight Check", &g_los, "Only people you can see: the nearest targets inside the circle are checked for walls.")
        .toggle("Only While Aiming", &g_aimOnly, "Only lock targets and show the circle while aiming or firing.")
        .toggle("Show FOV Circle", &g_showFov, "The circle around your crosshair, while you hold a gun.")
        .toggle("Show Lock Indicator", &g_showLock, "Corner brackets on the aim point and a dotted line to it.")
        .info("Locked Target", "Who your shots go to now, and how far away.", [] {
            if (!g_lock.ped.valid()) return i18n::tr("None");
            const std::string name = peds::nameOf(g_lock.model);
            return util::fmt(i18n::tr("%.0f m  %s").c_str(), g_lock.distance, name.c_str());
        });
    return id;
}

void tick(double now) {
    if (g_mode == kOff) return;
    const Handle me = eng::world::player();
    if (paused() || !eng::entity::exists(me) || eng::entity::isDead(me)) {
        if (!g_candidates.empty() || g_lock.ped.valid() || !g_inFlight.empty()) clearTracking();
        return;
    }
    settle(now, me);
    if (now >= g_nextScan) {
        scan(now, me);
        g_nextScan = now + kScanEvery;
    }
    if (!g_armed) {
        g_lock = {};
        return;
    }
    const bool shot = !ui::isOpen() && now >= g_nextShot && eng::world::playerShooting();
    if (g_aimOnly && !shot && !eng::world::playerAiming()) {
        g_lock = {};
        return;
    }
    if (!shot && !g_showFov && !g_showLock) {
        g_lock = {};
        return;
    }
    if (shot || now >= g_nextSelect) {
        const Vec3 cam = eng::screen::gameplayCameraPosition();
        g_lock = select(me, cam);
        g_nextSelect = now + kSelectEvery;
        if (shot) fire(now, me, cam);
    } else if (g_lock.ped.valid() && !follow(me)) {
        g_lock = {};
        g_nextSelect = 0;
    }
}

void draw() {
    if (g_mode == kOff || !g_armed || ui::hidden() || paused()) return;
    if (g_aimOnly && !eng::world::playerAiming() && !eng::world::playerShooting()) return;
    const float aspect = ui::winAspect();
    if (g_showFov) drawRing(aspect);
    if (g_showLock && g_lock.ped.valid()) drawLock(aspect);
}

void off() {
    g_mode = kOff;
    clearTracking();
}

void testSet(int mode, int part, int filter, int fov, int maxDist, int damage, bool los) {
    g_mode = mode;
    g_part = part;
    g_filter = filter;
    g_fov = fov;
    g_maxDist = maxDist;
    g_damage = damage;
    g_los = los;
    clearTracking();
}
uint64_t testLocked() { return g_lock.ped.a; }
int testInFlight() { return int(g_inFlight.size()); }
}  // namespace aimassist

// === KastCity Unit: items ===
namespace items {
namespace {
#include "items_catalog.inc"

constexpr int kCatCount = int(sizeof(kItemCats) / sizeof(kItemCats[0]));
constexpr size_t kItemCount = sizeof(kItems) / sizeof(kItems[0]);
constexpr uint64_t kCollCategory = 0xE5A161098DA2AD0Dull;   // _COLLECTABLE_GET_CATEGORY(item) -> its category, 0 unknown
constexpr uint64_t kCollFound = 0xB2C37E9607C2C225ull;      // _COLLECTABLE_GET_NUM_FOUND(item)
constexpr uint64_t kCollAddFound = 0x0C793668C159D1A9ull;   // _COLLECTABLE_INCREMENT_NUM_FOUND(item, n)
constexpr uint64_t kCountWithItem = 0x0368842118780FA2ull;  // _INVENTORY_GET_INVENTORY_ITEM_COUNT_WITH_ITEMID(inv, item, bool) -> quantity
constexpr double kHaveFresh = 1.5;                          // seconds a count of your inventory is kept
constexpr size_t kSearchMost = 200, kSearchAllMost = 60;

int catIndex(const char* name) {
    for (int i = 0; i < kCatCount; ++i)
        if (!strcmp(kItemCats[i], name)) return i;
    return -1;
}
const int kCatStory = catIndex("Story Items"), kCatHunting = catIndex("Hunting & Wildlife"),
          kCatHidden = catIndex("Hidden & Unused");
bool expCat(int c) { return c == kCatStory || c == kCatHunting || c == kCatHidden; }

// What each category is (its link's description), by its name in items_catalog.inc.
const char* catDesc(int c) {
    static const struct { const char* cat; const char* desc; } kDesc[] = {
        {"STAKS Cards", "Every STAKS trading card (sports stars, comics, celebrities...), by who's on it, in each of "
                        "its colors."},
        {"Treasures & Relics", "Treasures to find: relics, doubloons, meteorites, the pocket watch and the rest."},
        {"Magazines & Comics", "Magazines and comics, issue by issue."},
        {"Books & Movies", "Books to read and the movies."},
        {"Notes, Photos & Letters", "Notes, letters, photos, maps, logbooks and clipboards found around the world."},
        {"Memberships & Passes", "Gym and club memberships, passes, tickets, waivers and cards."},
        {"Valuables & Watches", "Watches, rings, necklaces, chains, phones and data to sell."},
        {"Story Items", "Items missions hand you. Outside their mission they may do nothing or confuse it: save "
                        "first."},
        {"Food & Drink", "Food, drinks and snacks."},
        {"Health & Boosts", "Health kits, adrenaline, smokes and the other boosts."},
        {"Tools & Lures", "Lockpicks, jammers, the Key Cloner, the parachute, fishing lures and the other tools."},
        {"Contraband & Cash", "Drugs, marked bills, bags of cash and gold."},
        {"Hunting & Wildlife", "Hunted animals, Ruined, Good or Pristine, as hunting gives them, to sell."},
        {"Supplies & Salvage", "Paint, fuel, car batteries and other supplies."},
        {"Hidden & Unused", "In the game's files with no name of their own: they may do nothing."},
    };
    for (const auto& d : kDesc)
        if (!strcmp(d.cat, kItemCats[c])) return d.desc;
    return "";
}

std::string catName(int c) { return i18n::name("category", kItemCats[c], kItemCats[c]); }
std::string shownName(const CatItem& it) { return i18n::nameHash("item", it.hash, it.name); }
std::string groupName(int g) { return i18n::name("item_group", kItemGroups[g], kItemGroups[g]); }
const CatItem* findItem(uint32_t h) {
    for (const CatItem& it : kItems)
        if (it.hash == h) return &it;
    return nullptr;
}

bool g_missingOnly = false, g_markFound = true;
int g_amount = 1;
int g_cat = 0, g_group = 0;
int g_main = -1, g_catPage = -1, g_groupPage = -1, g_resultsPage = -1;
std::string g_query;
std::vector<const CatItem*> g_results;

// ---- what you have ------------------------------------------------------------------------------------------------
// How many you have: the game's own quantity (_INVENTORY_GET_INVENTORY_ITEM_COUNT_WITH_ITEMID, the item's quantity
// in the whole inventory: a stack counts as many as it holds), else the records under your character (inv::counts).
std::unordered_map<uint32_t, int> g_have;
double g_haveAt = -1e9;
bool g_haveOk = false;
int g_invId = -1;
int quantity(int invId, uint32_t h) {
    if (invId == -1 || !game::nativeOk(kCountWithItem)) return -1;
    const long long q = vh::invoke<long long>(kCountWithItem, invId, h, FALSE);
    return q < 0 ? 0 : int(std::min<long long>(q, 999999));
}
void refreshHave(bool force = false) {
    const double now = util::now();
    if (!force && now - g_haveAt < kHaveFresh) return;
    g_haveAt = now;
    g_invId = wardrobe::inventoryOf(game::me());
    g_haveOk = inv::counts(game::me(), &g_have);
}
int have(uint32_t h) {
    const int q = g_haveOk ? quantity(g_invId, h) : -1;
    if (q >= 0) return q;
    const auto it = g_have.find(h);
    return it == g_have.end() ? 0 : it->second;
}

// ---- the game's collection ----------------------------------------------------------------------------------------
bool collOk() { return game::nativeOk(kCollCategory) && game::nativeOk(kCollFound) && game::nativeOk(kCollAddFound); }
std::unordered_map<uint32_t, uint32_t> g_collCat;  // item -> its collectable category (0: the registry doesn't know it)
uint32_t collCategory(uint32_t h) {
    const auto it = g_collCat.find(h);
    if (it != g_collCat.end()) return it->second;
    const uint32_t c = collOk() ? vh::invoke<uint32_t>(kCollCategory, h) : 0;
    g_collCat[h] = c;
    return c;
}
int collFound(uint32_t h) { return collCategory(h) ? vh::invoke<int>(kCollFound, h) : 0; }
// Marked found once: never counted up past 1 by KastCity. True if it counts as found now.
bool markFound(uint32_t h) {
    if (!collCategory(h)) return false;
    if (collFound(h) > 0) return true;
    vh::invoke<void>(kCollAddFound, h, 1);
    const int n = collFound(h);
    util::log("items: %08X marked found in the collection (category %08X): %d", h, collCategory(h), n);
    return n > 0;
}
bool missing(const CatItem& it) { return have(it.hash) == 0 && collFound(it.hash) == 0; }

std::string haveText(uint32_t h) {
    const int n = have(h);
    std::string s = n > 1 ? util::fmt(i18n::tr("Have x%d").c_str(), n) : n ? i18n::tr("Have") : std::string();
    if (collFound(h) > 0) s += (s.empty() ? "" : ", ") + i18n::tr("Found");
    return s;
}

// ---- giving ---------------------------------------------------------------------------------------------------------
// Worker fiber. The game's own purchase transaction, without a price (wallet::addItems, from ReSerendipity's #223 as
// Gamen0ut's #236 uses it for the consumables in the same pockets slot): a transaction, one change per item in the slot
// the game finds for it, one commit. Read in game_scarlett_master.exe 1.0.2.1 (research/items/CATALOG.md):
// VI_GIVE_ITEM_TO_PED_ASYNC only reaches the weapon inventory (its submit, 0x2EE4C60, is the weapon inventory's), so anything else is
// accepted (status 5) and dropped; it stays as the last try (weapon parts, tools). The result is the game's own quantity.
const char* addItemsResult(int r) {
    switch (r) {
        case 0: return "committed";
        case 1: return "inventory not ready";
        case 2: return "no transaction";
        case 3: return "nothing to commit (no slot for it)";
        case 4: return "fault";
        case -1: return "not usable on this build";
        case -2: return "no inventory query";
        case -3: return "not in this build";
        default: return "?";
    }
}
int anywhere(int invId, const uint64_t root[2], uint32_t h, inv::Found* where = nullptr) {
    inv::Found f;
    int n = 0;
    inv::findUnder(invId, root, h, &f, 0, &n);
    if (where) *where = f;
    return n;
}
std::string giveNow(uint32_t h, int amount, bool mark) {
    const Ped p = game::me();
    // -1 is "no inventory"; a story character's id can be any other value, negative ones too (Jason's is 0xC0000003).
    const int invId = wardrobe::inventoryOf(p);
    if (invId == -1) return i18n::tr("Only Jason and Lucia keep items: be one of them (Model Changer > Restore Original Character)");
    const CatItem* it = findItem(h);
    const std::string nm = it ? shownName(*it) : util::fmt("0x%08X", h);
    amount = std::max(1, amount);
    uint64_t root[2] = {};
    const bool haveRoot = inv::rootOf(invId, root);
    // How many there are: the game's quantity, else the records.
    auto howMany = [&]() { const int q = quantity(invId, h); return q >= 0 ? q : haveRoot ? anywhere(invId, root, h) : 0; };
    const int had = howMany();
    const int foundBefore = collFound(h);
    int now = had;
    const char* how = nullptr;
    std::string why;
    bool anyTaken = false;
    auto waitFor = [&]() {
        for (int frame = 0; frame < 45; frame += 5) {
            now = howMany();
            if (now > had) return true;
            for (int w = 0; w < 5; ++w) WAIT(0);
        }
        return false;
    };
    // The purchase transaction: `amount` changes of one each, in one commit.
    std::vector<uint32_t> batch(size_t(std::min(amount, 25)), h);
    int kept = 0, refused = 0;
    const int r = wallet::addItems(p, batch.data(), int(batch.size()), &kept, &refused);
    util::log("items: add %08X x%d through the game's transaction: %s (%d in, %d without a slot)", h, amount,
              addItemsResult(r), kept, refused);
    if (r == 0) {
        anyTaken = true;
        if (waitFor()) how = "transaction";
    } else if (r == -3 && simGive) {  // the simulator: no game to call
        anyTaken = simGive(h, amount, &why);
        if (anyTaken && waitFor()) how = "transaction";
    } else if (r != -3 && r != -1) {
        why = addItemsResult(r);
    }
    if (!how && !(r == -3 && simGive)) {  // the weapon inventory's give: weapon parts and tools land through it
        const uint64_t none[2] = {0, 0};
        const bool taken = vspawn::giveQuantity(p, none, h, amount, 1, &why);
        util::log("items: give %08X x%d (weapon inventory): %s", h, amount, taken ? "taken" : why.c_str());
        anyTaken = anyTaken || taken;
        if (taken && waitFor()) how = "weapon inventory";
    }
    refreshHave(true);
    const int foundAfter = collFound(h);
    inv::Found at;
    if (haveRoot && now > had) anywhere(invId, root, h, &at);
    util::log("items: give %08X x%d: have %d -> %d%s; collection %08X found %d -> %d; under %08X in slot %08X", h, amount, had,
              now, how ? util::fmt(" (landed: %s)", how).c_str() : " (landed nowhere)", collCategory(h), foundBefore, foundAfter,
              at.parentItem, at.slot);
    if (!anyTaken)
        return util::fmt(i18n::tr("The game didn't take %s (%s)").c_str(), nm.c_str(), why.empty() ? "?" : why.c_str());
    std::string msg;
    if (now > had) msg = util::fmt(i18n::tr("%s: in your inventory").c_str(), nm.c_str());
    else if (foundAfter > foundBefore) return util::fmt(i18n::tr("%s: the game counted it as found in its collection (it keeps no item for it)").c_str(), nm.c_str());
    else return util::fmt(i18n::tr("%s: the game took it but it isn't in your inventory (the log says more)").c_str(), nm.c_str());
    if (mark && collCategory(h)) {
        if (markFound(h)) msg += i18n::tr(", and found in the game's collection");
        else msg += i18n::tr(" (the game's collection didn't count it)");
    }
    return msg;
}
void giveJob(uint32_t h, std::string nm) {
    const int amount = g_amount;
    const bool mark = g_markFound;
    jobs::post(util::fmt("Giving %s", nm.c_str()).c_str(), [h, amount, mark] {
        util::notify("%s", giveNow(h, amount, mark).c_str());
        ui::refresh();  // Have, and Missing Only's rows
    });
}

// ---- rows -------------------------------------------------------------------------------------------------------------
std::string rowDesc(const CatItem& it) {
    std::string d = *it.desc ? i18n::nameHash("item_desc", it.hash, it.desc) : std::string();
    const int c = it.cat;
    const char* note = c == kCatStory ? "A mission item: outside its mission it may do nothing or confuse it (save "
                                        "first)."
                     : c == kCatHidden ? "In the game's files with no name of its own: it may do nothing."
                     : c == kCatHunting ? "A hunted animal, as hunting gives it (not checked in game)."
                                        : nullptr;
    if (note) d += (d.empty() ? "" : " ") + i18n::tr(note);
    if (d.empty()) d = i18n::tr("Into your inventory.");
    return d + util::fmt(" (0x%08X)", it.hash);
}
void itemRow(ui::Menu& m, const CatItem& it) {
    const uint32_t h = it.hash;
    const std::string nm = shownName(it);
    m.action(nm, rowDesc(it), [h, nm] { giveJob(h, nm); }).val([h] { return haveText(h); }).thing("item", util::fmt("%08X", h));
    if (expCat(it.cat)) m.exp();
}
// Items of a category in a group (0: none), as listed; Missing Only filtered.
struct Tally { int total = 0, mine = 0, shown = 0; };
Tally tally(int cat) {
    Tally t;
    for (const CatItem& it : kItems) {
        if (it.cat != cat) continue;
        ++t.total;
        const bool miss = missing(it);
        t.mine += !miss;
        t.shown += !g_missingOnly || miss;
    }
    return t;
}

void buildCategory(ui::Menu& m) {
    if (g_cat < 0 || g_cat >= kCatCount) return;
    refreshHave();
    m.title = catName(g_cat);
    int lastGroup = -1;
    for (size_t i = 0; i < kItemCount; ++i) {
        const CatItem& it = kItems[i];
        if (it.cat != g_cat) continue;
        if (!it.group) {
            if (!g_missingOnly || missing(it)) itemRow(m, it);
            continue;
        }
        if (it.group == lastGroup) continue;  // a group's items are next to each other (the list is sorted so)
        lastGroup = it.group;
        const int g = it.group;
        Tally t;
        std::string names;
        int listed = 0;
        for (size_t j = i; j < kItemCount && kItems[j].group == g && kItems[j].cat == g_cat; ++j) {
            const bool miss = missing(kItems[j]);
            ++t.total;
            t.mine += !miss;
            t.shown += !g_missingOnly || miss;
            if (listed < 4) names += (names.empty() ? "" : ", ") + shownName(kItems[j]), ++listed;  // a few, then a count
        }
        if (t.total > listed) names += util::fmt(i18n::tr(" and %d more").c_str(), t.total - listed);
        if (!t.shown) continue;
        if (t.total == 1) { itemRow(m, it); continue; }
        const std::string v = util::fmt("%d / %d", t.mine, t.total);
        m.link(groupName(g), g_groupPage, names, [g] { g_group = g; }).val([v] { return v; });
        if (expCat(g_cat)) m.exp();
    }
    if (m.items.empty()) m.info("Nothing Missing", g_missingOnly ? "You have everything here (Missing Only is on)." : "");
}
void buildGroup(ui::Menu& m) {
    refreshHave();
    m.title = groupName(g_group);
    for (const CatItem& it : kItems)
        if (it.group == g_group && it.cat == g_cat && (!g_missingOnly || missing(it))) itemRow(m, it);
    if (m.items.empty()) m.info("Nothing Missing", "You have every one of these (Missing Only is on).");
}

// Every word in the item's name (in your language or English) or its group's. The names, lowercased, are kept per
// language (built on the first search, again after a language change), so typing doesn't redo 1,627 of them a key.
std::vector<std::string> g_haystack;
std::string g_haystackLang;
bool matches(const CatItem& it, const std::vector<std::string>& words) {
    if (words.empty()) return false;
    if (g_haystack.empty() || g_haystackLang != i18n::language()) {
        g_haystackLang = i18n::language();
        g_haystack.clear();
        g_haystack.reserve(kItemCount);
        for (const CatItem& x : kItems) {
            std::string h = util::lower(shownName(x)) + "\n" + util::lower(x.name);
            if (x.group) h += "\n" + util::lower(groupName(x.group)) + "\n" + util::lower(kItemGroups[x.group]);
            g_haystack.push_back(std::move(h));
        }
    }
    const std::string& h = g_haystack[size_t(&it - kItems)];
    for (const std::string& w : words)
        if (h.find(w) == std::string::npos) return false;
    return true;
}
std::vector<std::string> wordsOf(const std::string& text) {
    std::vector<std::string> w;
    for (const std::string& t : util::split(util::lower(util::trim(text)), ' '))
        if (!t.empty()) w.push_back(t);
    return w;
}
void runSearch() {
    g_results.clear();
    const std::vector<std::string> words = wordsOf(g_query);
    for (const CatItem& it : kItems)
        if (matches(it, words) && g_results.size() < kSearchMost) g_results.push_back(&it);
}
void buildResults(ui::Menu& m) {
    refreshHave();
    m.title = g_query.empty() ? i18n::tr("Search Results") : g_query;
    for (const CatItem* it : g_results)
        if (!g_missingOnly || missing(*it)) itemRow(m, *it);
    if (m.items.empty()) m.info("No results", g_results.empty() ? "Nothing by that name: try part of it (\"gold\", \"issue\", \"doubloon\")."
                                                                 : "You have all of them (Missing Only is on).");
}

void buildMain(ui::Menu& m) {
    refreshHave();
    m.action("Search Items", "Find any item as you type; part of a name is enough (\"doubloon\", \"issue\").", [] {
        ui::textInput(i18n::tr("Item name:"), g_query, [](const std::string& typed) {
            g_query = util::trim(typed);
            if (g_query.empty()) return;
            runSearch();
            ui::push(g_resultsPage);
        });
    }).val([] { return g_query; });
    m.toggle("Missing Only", &g_missingOnly, "Show only what you don't have and the game hasn't counted as found: "
             "what you missed.", [] { ui::refresh(); });
    m.integer("Amount", &g_amount, 1, 20, 1, "%d", "How many of each to give (food, drinks and other things that stack).");
    m.toggle("Mark Found in Collection", &g_markFound, "Also marks what you get as found in the game's collection, "
             "once, as picking it up would. Unlocks nothing else.").exp();
    for (int c = 0; c < kCatCount; ++c) {
        const Tally t = tally(c);
        const std::string v = util::fmt("%d / %d", t.mine, t.total);
        m.link(catName(c), g_catPage, catDesc(c), [c] { g_cat = c; }).val([v] { return v; });
        if (expCat(c)) m.exp();
    }
    m.link("Unique Weapon Variants", weapons::variantsMenu(), "The 130 one-of-a-kind weapons: shop exclusives, story "
           "signatures and ones named for who carries them.");
    m.action("Register What I Have", "Marks everything you carry that the collection hasn't counted yet as found. "
             "Gives and unlocks nothing.", [] {
        refreshHave(true);
        int n = 0, known = 0;
        for (const CatItem& it : kItems) {
            if (!have(it.hash) || !collCategory(it.hash)) continue;
            ++known;
            if (collFound(it.hash) == 0 && markFound(it.hash)) ++n;
        }
        util::log("items: register: %d of %d tracked items you have counted now", n, known);
        if (!collOk()) util::notify("This game build has no collection to register in");
        else if (!known) util::notify("Nothing you have is tracked by the game's collection");
        else util::notify("Registered %d (%d you have are tracked)", n, known);
        ui::refresh();
    }).exp();
    m.info("Items", "Every kind of item Jason and Lucia can keep, from the game's catalog. Have: how many you carry "
           "now.", [] { return util::fmt("%zu", kItemCount); });
    if (!g_haveOk) m.info("Your Inventory", "Can't be read: only Jason and Lucia keep items.", [] { return i18n::tr("none"); });
}
}  // namespace

std::function<bool(uint32_t, int, std::string*)> simGive;
const int& testAmount() { return g_amount; }

int buildMenu() {
    favorites::addKind("item", "Items", "Your favorite items: Enter adds one to your inventory (the Amount set in Item Spawner).",
                       [](ui::Menu& m, const std::string& id) {
        const CatItem* it = findItem(uint32_t(strtoul(id.c_str(), nullptr, 16)));
        if (!it) return false;
        itemRow(m, *it);
        return true;
    });
    g_main = ui::create("Item Spawner", "item_spawner");
    g_catPage = ui::create("Items", "item_category");
    g_groupPage = ui::create("Items", "item_group");
    g_resultsPage = ui::create("Search Results", "item_results");
    ui::get(g_main).rebuild = buildMain;
    ui::get(g_catPage).rebuild = buildCategory;
    ui::get(g_groupPage).rebuild = buildGroup;
    ui::get(g_resultsPage).rebuild = buildResults;
    search::addSource("Items", [](ui::Menu& m, const std::string& q) {
        const std::vector<std::string> words = wordsOf(q);
        if (words.empty()) return;
        refreshHave();
        size_t n = 0;
        for (const CatItem& it : kItems) {
            if (!matches(it, words)) continue;
            if (++n > kSearchAllMost) break;
            itemRow(m, it);
        }
    }, [](const std::string& q) {
        g_query = util::trim(q);
        runSearch();
        ui::push(g_resultsPage);
    });
    return g_main;
}

// ---- Spawn by Hash ----------------------------------------------------------------------------------------------------
bool known(uint32_t h) { return findItem(h) != nullptr; }
std::string label(uint32_t h) {
    const CatItem* it = findItem(h);
    return it ? shownName(*it) : std::string();
}
std::string detail(uint32_t h) {
    const CatItem* it = findItem(h);
    if (!it) return std::string();
    return it->group ? catName(it->cat) + ", " + groupName(it->group) : catName(it->cat);
}
void giveMe(uint32_t h) {
    const std::string nm = label(h).empty() ? util::fmt("0x%08X", h) : label(h);
    giveJob(h, nm);
}
std::vector<std::pair<uint32_t, std::string>> findItems(const std::string& text, size_t most) {
    std::vector<std::pair<uint32_t, std::string>> out;
    const std::vector<std::string> words = wordsOf(text);
    for (const CatItem& it : kItems) {
        if (out.size() >= most) break;
        if (matches(it, words)) out.emplace_back(it.hash, shownName(it));
    }
    return out;
}

// ---- lab --------------------------------------------------------------------------------------------------------------
// lab items: what the game's collection says about every item (tracked or not, its category, found), and your
// inventory's records against the inventory's own count native, for the log (research/items/CATALOG.md).
std::string scanLab() {
    refreshHave(true);
    int nodes = 0;
    std::unordered_map<uint32_t, int> c;
    inv::counts(game::me(), &c, &nodes);
    const int invId = wardrobe::inventoryOf(game::me());
    std::map<uint32_t, int> cats;
    int tracked = 0, found = 0, mine = 0;
    std::string ex;
    for (const CatItem& it : kItems) {
        const uint32_t cat = collCategory(it.hash);
        const int f = cat ? collFound(it.hash) : 0;
        const int n = have(it.hash);
        const auto rec = g_have.find(it.hash);
        const int records = rec == g_have.end() ? 0 : rec->second;
        if (cat) { ++tracked; ++cats[cat]; }
        found += f > 0;
        if (n) {
            ++mine;
            const int native = quantity(invId, it.hash);
            util::log("items: have %08X %s: quantity %d, records %d, collection %08X found %d", it.hash, it.name, native, records, cat, f);
        } else if (cat && tracked <= 40) {
            util::log("items: tracked %08X %s: category %08X, sub %08X, found %d", it.hash, it.name, cat,
                      vh::invoke<uint32_t>(0x99A897B09FAD4B21ull, it.hash), f);
        }
        if (cat && ex.size() < 300) ex += util::fmt(" %s", it.name);
    }
    std::string catText;
    for (const auto& [k, v] : cats) catText += util::fmt(" %08X:%d", k, v);
    util::log("items: collection natives %s; %d of %zu items tracked (%s), %d found; you have %d; %d records read",
              collOk() ? "present" : "missing", tracked, kItemCount, catText.c_str(), found, mine, nodes);
    return util::fmt("items: %zu in the list; the collection tracks %d (%d found); you have %d (%d records read).%s", kItemCount,
                     tracked, found, mine, nodes, tracked ? (" e.g." + ex).c_str() : "");
}
std::string giveLab(uint32_t h, bool mark) { return giveNow(h, 1, mark); }
}  // namespace items

// === KastCity Unit: inventory ===
namespace inv {
namespace {
constexpr uint64_t kGuidFromItem = 0xE7A37576779202C1ull;  // INVENTORY_GET_GUID_FROM_ITEMID(inv, parent*, item, slot, out*)
constexpr uint64_t kGetItem = 0x3B546F7668FF1710ull;       // INVENTORY_GET_INVENTORY_ITEM(inv, guid*, out*, BOOL)
constexpr uint64_t kGetChild = 0xD4C7C4BB3265B7A0ull;      // _INVENTORY_GET_INVENTORY_ITEM_CHILD(inv, guid*, index, out*)
constexpr uint32_t kCharacterItem = 0x4F31C2D3u;
}  // namespace

bool recOf(int inv, const uint64_t guid[2], PartRec* r) {
    alignas(16) uint64_t g[4] = {guid[0], guid[1], 0, 0};
    *r = PartRec{};
    return vh::invoke<BOOL>(kGetItem, inv, g, r->b, FALSE) != FALSE;
}
bool childOf(int inv, const uint64_t guid[2], uint32_t i, PartRec* r) {
    alignas(16) uint64_t g[4] = {guid[0], guid[1], 0, 0};
    *r = PartRec{};
    return vh::invoke<BOOL>(kGetChild, inv, g, int(i), r->b) != FALSE;
}
// The root, climbed to from an item every story inventory has: the wardrobe (0x350BCC77 in 0x3DABBFA7, wardrobe.cpp's
// start, found in game), else the wallet (0x7C407083 in 0xF8248DC6: not found on the 15 Dec test).
bool rootOf(int inv, uint64_t root[2]) {
    alignas(16) uint64_t zero[4] = {}, g[4] = {};
    if (!vh::invoke<BOOL>(kGuidFromItem, inv, zero, 0x350BCC77u, 0x3DABBFA7u, g) &&
        !vh::invoke<BOOL>(kGuidFromItem, inv, zero, 0x7C407083u, 0xF8248DC6u, g)) {
        util::log("inventory %d: neither the wardrobe nor the wallet found", inv);
        return false;
    }
    PartRec r;
    for (int up = 0; up < 16 && recOf(inv, g, &r); ++up) {
        if (!(r.u32(0x14) | r.u32(0x18) | r.u32(0x1C) | r.u32(0x20))) break;
        memcpy(g, r.b + 0x14, 16);
    }
    root[0] = g[0], root[1] = g[1];
    return true;
}
// The character node of the ped you are: the one whose slot wardrobe::load reports (Jason and Lucia each have one).
bool characterNode(const Ped& p, int inv, uint64_t out[2]) {
    uint64_t root[2];
    if (!rootOf(inv, root)) return false;
    wardrobe::Contents c;
    std::string why;
    const uint32_t want = wardrobe::load(p, &c, &why) ? c.characterSlot : 0;
    PartRec r;
    if (!recOf(inv, root, &r)) return false;
    bool any = false;
    for (uint32_t i = 0; i < r.kids(); ++i) {
        PartRec k;
        if (!childOf(inv, root, i, &k) || k.item() != kCharacterItem) continue;
        if (!any || k.slot() == want) { memcpy(out, k.b, 16); any = true; }
        if (k.slot() == want) return true;
    }
    return any;
}
// Depth first under `from` for `item`; `slot` 0 any slot. *count: how many there are.
bool findUnder(int inv, const uint64_t from[2], uint32_t item, Found* out, uint32_t slot, int* count) {
    struct Node { uint64_t g[2]; uint32_t item; int depth; };
    PartRec fr;
    if (!recOf(inv, from, &fr)) return false;
    std::vector<Node> stack{{{from[0], from[1]}, fr.item(), 0}};
    int visited = 0, n = 0;
    while (!stack.empty() && visited < 30000) {
        const Node nd = stack.back();
        stack.pop_back();
        PartRec cur;
        if (!recOf(inv, nd.g, &cur)) continue;
        for (uint32_t i = 0; i < cur.kids(); ++i) {
            PartRec c;
            if (!childOf(inv, nd.g, i, &c)) continue;
            ++visited;
            if (c.item() == item && (!slot || c.slot() == slot)) {
                if (n++ == 0) {
                    memcpy(out->guid, c.b, 16);
                    out->slot = c.slot();
                    out->parentItem = nd.item;
                    out->worn = c.b[0x28] != 0;
                }
                if (!count) return true;
            }
            if (c.kids() && nd.depth < 8) {
                Node k;
                memcpy(k.g, c.b, 16);
                k.item = c.item();
                k.depth = nd.depth + 1;
                stack.push_back(k);
            }
        }
    }
    if (count) *count = n;
    return n > 0;
}
// An item of the ped you are, anywhere under their character node.
bool findMine(const Ped& p, int inv, uint32_t item, Found* out) {
    uint64_t ch[2];
    return characterNode(p, inv, ch) && findUnder(inv, ch, item, out);
}


// carry, their pockets, their weapons and parts), and the inventory's top level (memberships and passes, shared by
// both), but not the other character's things, the wardrobe or the vehicles' branches (thousands of records: the
// cash of every stash). One pass; the caller keeps the answer for a moment.
bool counts(const Ped& p, std::unordered_map<uint32_t, int>* out, int* nodes) {
    out->clear();
    if (nodes) *nodes = 0;
    const int inv = wardrobe::inventoryOf(p);
    if (inv == -1) return false;  // -1: no inventory (an id can be negative: Jason's was)
    uint64_t root[2], ch[2];
    if (!rootOf(inv, root) || !characterNode(p, inv, ch)) return false;
    PartRec r;
    if (!recOf(inv, root, &r)) return false;
    int n = 0;
    for (uint32_t i = 0; i < r.kids(); ++i) {  // the top level: one deep
        PartRec k;
        if (!childOf(inv, root, i, &k)) continue;
        ++n;
        if (k.item() != kCharacterItem) ++(*out)[k.item()];
    }
    struct Node { uint64_t g[2]; int depth; };
    std::vector<Node> stack{{{ch[0], ch[1]}, 0}};
    while (!stack.empty() && n < 30000) {
        const Node nd = stack.back();
        stack.pop_back();
        PartRec cur;
        if (!recOf(inv, nd.g, &cur)) continue;
        for (uint32_t i = 0; i < cur.kids(); ++i) {
            PartRec c;
            if (!childOf(inv, nd.g, i, &c)) continue;
            ++n;
            ++(*out)[c.item()];
            if (c.kids() && nd.depth < 8) {
                Node k;
                memcpy(k.g, c.b, 16);
                k.depth = nd.depth + 1;
                stack.push_back(k);
            }
        }
    }
    if (nodes) *nodes = n;
    return true;
}

}  // namespace inv
