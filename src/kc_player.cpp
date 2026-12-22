// KastCity Module: kc_player.cpp
#include "kastcity.h"
#include <cmath>
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>
#include <cstddef>
#include "training_data.h"
#include <charconv>

// === KastCity Unit: player ===
namespace player {
namespace {
State S;
double g_nextSlow = 0;

// The two natives are PLAYER natives: in GTA V they take the player's index, while the NativeDB lists an entity, and
// KastCity passed your ped, so the game may well have ignored the call (GET_PLAYER_WANTED_LEVEL is the same: it works
// only with the index, engine_vicehook.cpp). Both forms are sent now; the wrong one names no player or ped and does
// nothing. And a person already fighting you when it goes on (or who starts anyway) is made to stop: whoever is in
// combat with you nearby has its tasks cleared and you taken off its list of targets, twice a second.
void setIgnore(uint64_t native, const Ped& p, bool on) {
    vh::invoke<void>(native, p, on ? TRUE : FALSE);              // as before: your ped
    vh::invoke<void>(native, game::player(), on ? TRUE : FALSE);  // the player's index, as GTA V's
}
constexpr uint64_t kEveryoneIgnore = 0x76DA47ADCB9CF589ull, kPoliceIgnore = 0x3CDC5451252F7504ull;
int g_calmed = 0;
void stopFights(const Ped& me, bool policeOnly) {
    for (const Ped& q : game::nearbyPeds(120.f, 48)) {
        if (!PED::IS_PED_IN_COMBAT(q, me) || bodyguards::isBodyguard(q)) continue;
        if (policeOnly && PED::GET_PED_RELATIONSHIP_GROUP_HASH(q) != util::joaat("COP")) continue;
        PED::_REMOVE_TARGET(q, me);
        TASK::CLEAR_PED_TASKS(q, FALSE, FALSE);
        if (g_calmed++ == 0) util::log("player: %s: a ped fighting you was told to stop (logged once a session)",
                                       policeOnly ? "Police Ignore You" : "Everyone Ignores You");
    }
}
double g_lastTick = 0;  // Run Speed frame time
int g_savedMaxWanted = -1;

void fillVitals(const Ped& p) {
    for (int i = 0; i < 6; ++i) {  // the six per-ped vitals {current, max}; 1 is the armour (a max only with a vest on)
        float mx = PED::VI_GET_PED_VITAL_MAX(p, i);
        if (mx > 0) PED::VI_SET_PED_VITAL(p, mx, i);
    }
}

void heal() {
    Ped p = game::me();
    ENTITY::SET_ENTITY_HEALTH(p, ENTITY::GET_ENTITY_MAX_HEALTH(p, FALSE), Entity{}, FALSE, FALSE);
    fillVitals(p);
}

// Regeneration: KastCity tops the health up itself, 1.5 s after the last hit (as the game's own regeneration waits),
// then 4% of max health every half second: empty to full in about 13 s, never while dead or dying. Only natives Heal
// and the rest of KastCity already use. #68 also set the game's health recharge multipliers (the GTA V-era player one
// and a per-ped one) to 8x every half second: the player one did nothing in game (2026-12-09) and the per-ped one is a
// third-party name nobody has checked, so they're left out.
constexpr double kRegenDelay = 1.5, kRegenStep = 0.5;
constexpr int kRegenParts = 25;  // 1/25 of max health a step
Ped g_regenPed;                  // whose health was read last (a switch of character starts over)
int g_regenHp = 0;
double g_regenAt = 0, g_nextRegen = 0;

void regenTick(const Ped& p, double now) {
    if (now < g_nextRegen) return;
    g_nextRegen = now + kRegenStep;
    const int hp = ENTITY::GET_ENTITY_HEALTH(p), max = ENTITY::GET_ENTITY_MAX_HEALTH(p, FALSE);
    if (p != g_regenPed) { g_regenPed = p; g_regenHp = hp; }
    if (hp < g_regenHp) g_regenAt = now + kRegenDelay;  // hit since the last step: wait first
    g_regenHp = hp;
    if (hp <= 0 || max <= 0 || hp >= max || now < g_regenAt || PED::IS_PED_DEAD_OR_DYING(p, TRUE)) return;
    const int next = std::min(max, hp + std::max(1, max / kRegenParts));
    ENTITY::SET_ENTITY_HEALTH(p, next, Entity{}, FALSE, FALSE);  // as Heal does
    g_regenHp = next;
}

// Armour Vest: the armour is vital 1, which has a max only once the game gives the ped armour. Checked in game (Vodka,
// 2026-12-10, as Jason): no vitals at all before, the profile alone changed nothing, the vest gave vital 1 150 / 150.
// In three steps, so it works for whoever you are:
//   1. The player's armour profile, set on you (an unnamed native with joaat("standard_player_armour"), as worldsmith by
//      worldsmithh does it; #68): if that alone gives vital 1 a max, any ped has armour at once.
//   2. Otherwise a vest: the Wardrobe's Body Armor (Black: male 63EEBFA8, female AA9DECEF). Jason or Lucia (the
//      Wardrobe's own test, by the character's name) get it through their wardrobe; anyone else (a model you became)
//      on their live look, the way the NPC pages dress a ped.
//   3. Once vital 1 has a max: the profile again, and the vitals filled.
// asked the inventory of the player ped itself, which isn't the ped the Wardrobe dresses (Jason's persistent
// character): it said "no wardrobe" to Jason. #68 reported the armour with 0x6FC6758E4241EB7C, which the NativeDB names
// GET_PED_TO_PLAYER_WEAPON_DAMAGE_MODIFIER: the vital is read instead.
constexpr int kArmourVital = 1;
constexpr uint32_t kVestMale = 0x63EEBFA8u, kVestFemale = 0xAA9DECEFu;
constexpr double kProfileWait = 0.75;  // after the profile alone
constexpr double kVestWait = 15.0;     // the Wardrobe dresses in a queued job that can take a while
enum class Vest { Idle, Profile, Wearing };
Vest g_vest = Vest::Idle;
double g_vestUntil = 0, g_vestNext = 0;
Ped g_vestPed;

float armourMax(const Ped& p) { return PED::VI_GET_PED_VITAL_MAX(p, kArmourVital); }
void armourProfile(const Ped& p) { PED::_0x3A50383585BB93AA(p, int(util::joaat("standard_player_armour"))); }
void logVitals(const char* when, const Ped& p) {
    std::string v;
    for (int i = 0; i < 6; ++i) v += util::fmt(" %d:%.0f/%.0f", i, PED::VI_GET_PED_VITAL(p, i), PED::VI_GET_PED_VITAL_MAX(p, i));
    util::log("armour: %s, vitals%s", when, v.c_str());
}
void armourOn(const Ped& p, const char* how) {
    armourProfile(p);
    fillVitals(p);
    logVitals(how, p);
    util::notify("Armour on: %.0f / %.0f", PED::VI_GET_PED_VITAL(p, kArmourVital), armourMax(p));
}
std::string armourText() {
    const Ped p = game::me();
    if (!p.valid() || !game::exists(p)) return "-";
    if (g_vest != Vest::Idle) return "...";
    const float mx = armourMax(p);
    if (!(mx > 0)) return i18n::tr("none");
    return util::fmt("%.0f / %.0f", PED::VI_GET_PED_VITAL(p, kArmourVital), mx);
}
void armourVest() {
    const Ped p = game::me();
    if (!p.valid() || !game::exists(p) || PED::IS_PED_DEAD_OR_DYING(p, TRUE)) return util::notify("No player character right now");
    if (g_vest != Vest::Idle) return util::notify("The vest is on its way, a moment");
    if (armourMax(p) > 0) {  // armour already: a refill
        armourProfile(p);
        fillVitals(p);
        return util::notify("Armour refilled: %.0f / %.0f", PED::VI_GET_PED_VITAL(p, kArmourVital), armourMax(p));
    }
    logVitals("before", p);
    armourProfile(p);  // step 1
    g_vestPed = p;
    g_vest = Vest::Profile;
    g_vestUntil = util::now() + kProfileWait;
    g_vestNext = 0;
}
void vestTick(const Ped& p, double now) {
    if (g_vest == Vest::Idle || now < g_vestNext) return;
    g_vestNext = now + 0.25;
    if (p != g_vestPed || !game::exists(p)) { g_vest = Vest::Idle; return; }  // switched character: that request is over
    if (armourMax(p) > 0) {
        armourOn(p, g_vest == Vest::Profile ? "the profile gave armour" : "the vest gave armour");
        g_vest = Vest::Idle;
        return;
    }
    if (now < g_vestUntil) return;
    if (g_vest == Vest::Profile) {  // step 2: a vest
        logVitals("after the profile", p);
        const uint32_t vest = PED::IS_PED_MALE(p) ? kVestMale : kVestFemale;
        if (wardrobe::isStoryCharacter(p)) wardrobe::testWear(vest);  // Jason or Lucia: their wardrobe
        else wardrobe::wearOn(p, vest);                               // anyone else: their live look
        g_vest = Vest::Wearing;
        g_vestUntil = now + kVestWait;
        return;
    }
    g_vest = Vest::Idle;
    logVitals("no armour after the vest", p);
    util::notify("No armour: the vest didn't give any within 15 s (ViceHook.log has the vitals: please send it)");
}

// under the 6-star threshold (17011), so a raise to 6 stopped at 5. When the game gives the 6th star itself, a script calls
// SET_MAX_WANTED_LEVEL(6) and _SET_MAX_WANTED_LEVEL_2(20000) (traced in game: the "_2" native sets the score cap, not a
// level), so level 6 makes the same two calls; any lower level puts the 5-star cap back. Checked in game (larp): from 0
// stars, 6 stars on the HUD. research/wanted/NOTES.md.
constexpr int kSixStarScoreCap = 20000;
bool g_sixCap = false;          // the cap is at 6 (Set Wanted Level 6)
bool g_lockWanted = false;      // Lock Wanted Level
int g_lockedWanted = 0;
double g_nextWantedLock = 0;

void sixCapOff() {
    if (!g_sixCap) return;
    g_sixCap = false;
    if (!S.neverWanted) PLAYER::SET_MAX_WANTED_LEVEL(5);
}
void setWanted(int level) {
    Ped p = game::me();
    level = std::max(0, std::min(6, level));
    PLAYER::CLEAR_PLAYER_WANTED_LEVEL(p);
    if (level == 6) {
        PLAYER::SET_MAX_WANTED_LEVEL(6);
        PLAYER::_SET_MAX_WANTED_LEVEL_2(kSixStarScoreCap);
        g_sixCap = true;
    } else {
        sixCapOff();
    }
    if (level > 0) PLAYER::VI_RAISE_PLAYER_WANTED_LEVEL(p, level);  // only raises, hence the clear first
}

void neverWantedChanged() {
    Ped p = game::me();
    if (S.neverWanted) {
        g_sixCap = false;
        g_savedMaxWanted = PLAYER::GET_MAX_WANTED_LEVEL();
        PLAYER::SET_MAX_WANTED_LEVEL(0);
        PLAYER::CLEAR_PLAYER_WANTED_LEVEL(p);
    } else {
        PLAYER::_SET_DISABLE_PLAYER_WANTED_LEVEL(p, FALSE);
        PLAYER::SET_MAX_WANTED_LEVEL(g_savedMaxWanted > 0 ? std::min(g_savedMaxWanted, 5) : 5);  // a 6 left by a 6-star chase: back to 5
    }
}

// don't come back. Mid-chase CLEAR_PLAYER_WANTED_LEVEL alone only came down to 5: the police still had the crime; Never
// Wanted on and off got to 0 (research/wanted/NOTES.md). So the stars are held at 0 the way Never Wanted holds them (the
// cap at 0, cleared every frame) for a moment, then the cap goes back; a level that comes back is held once more, then
// said. The heat after a chase (the red stars under the minimap) is the Heat page's: every police record's heat level to 0
// (heat.cpp, checked in game, #62 and #114). #85 cleared it with worldsmith's calls (incident, law records, the five
// kinds of heat, criminal status, police reports); #62's notes found that whole sequence changes nothing on 1.0.2.1, and
// none of those calls is made when the game ends a heat itself, so they're left out.
constexpr double kStarsHold = 1.0;   // seconds the cap stays at 0
constexpr double kStarsWatch = 1.5;  // seconds the level is watched after the cap is back
int g_holdCap = -1;                  // the cap to put back while the stars are held (-1: not holding)
int g_clearRun = 0;                  // bumped by Turn Everything Off / Unload: a press in progress stops there
void stopClearWanted(const Ped& p) {  // Turn Everything Off, Unload: the cap back now, and the press stops
    ++g_clearRun;
    if (g_holdCap < 0) return;
    if (!S.neverWanted) {  // Never Wanted switched on meanwhile keeps its own cap of 0
        PLAYER::_SET_DISABLE_PLAYER_WANTED_LEVEL(p, FALSE);
        PLAYER::SET_MAX_WANTED_LEVEL(g_holdCap);
    }
    g_holdCap = -1;
}
// Worker fiber: the stars to 0 and kept there. The level left at the end (0: cleared).
int dropStars(const Ped& p, int run) {
    if (S.neverWanted) return 0;  // its tick holds them at 0 already
    const int cap = PLAYER::GET_MAX_WANTED_LEVEL();
    for (int round = 0; round < 2 && run == g_clearRun; ++round) {
        g_holdCap = cap > 0 ? std::min(cap, 5) : 5;  // sixCapOff ran first: a 6 is never put back
        PLAYER::SET_MAX_WANTED_LEVEL(0);
        PLAYER::_SET_DISABLE_PLAYER_WANTED_LEVEL(p, TRUE);
        for (const double until = util::now() + kStarsHold; util::now() < until && game::exists(p) && g_holdCap >= 0;) {
            PLAYER::CLEAR_PLAYER_WANTED_LEVEL(p);
            WAIT(0);
        }
        if (run != g_clearRun) break;  // Turn Everything Off put the cap back already
        PLAYER::_SET_DISABLE_PLAYER_WANTED_LEVEL(p, FALSE);
        if (!S.neverWanted) PLAYER::SET_MAX_WANTED_LEVEL(g_holdCap);
        g_holdCap = -1;
        int lv = 0;
        for (const double until = util::now() + kStarsWatch; util::now() < until && game::exists(p);) {
            if ((lv = PLAYER::GET_PLAYER_WANTED_LEVEL(p)) > 0 || S.neverWanted) break;
            WAIT(100);
        }
        if (lv == 0 || S.neverWanted) return 0;
        util::log("player: Clear Wanted Level: the stars came back at %d after round %d", lv, round + 1);
    }
    return PLAYER::GET_PLAYER_WANTED_LEVEL(p);
}
void clearWanted() {
    sixCapOff();
    if (g_lockWanted) g_lockedWanted = 0;
    jobs::post("Clearing your wanted level", [] {
        const Ped p = game::me();
        if (!game::exists(p)) return;
        const int before = PLAYER::GET_PLAYER_WANTED_LEVEL(p);
        const int run = g_clearRun;
        const int left = dropStars(p, run);
        if (run != g_clearRun) return util::log("player: Clear Wanted Level stopped (Turn Everything Off or Unload)");
        int top = 0;
        int heat = heat::clearNow(&top);
        if (heat == 0 && before > 0 && left == 0) {  // the search may start as the stars go: once more, a moment later
            WAIT(1500);
            heat = heat::clearNow(&top);
        }
        util::log("player: Clear Wanted Level: stars %d -> %d, %d heat record(s) cleared (heat level %d)", before, left, heat, top);
        if (left > 0)
            return util::notify("The stars came back at %d: the police still have the crime. Never Wanted ends it for good", left);
        if (heat > 0 && before == 0)  // only the heat was left: the Heat page's own words
            util::notify(heat == 1 ? "Heat cleared (%d police record, heat level %d)" : "Heat cleared (%d police records, heat level %d)", heat, top);
        else if (heat > 0)
            util::notify(heat == 1 ? "Wanted level and heat cleared (%d police record, heat level %d)"
                                   : "Wanted level and heat cleared (%d police records, heat level %d)", heat, top);
        else if (heat < 0) util::notify("Wanted level cleared (clearing the heat needs game build 1.0.2.1)");
        else if (before > 0) util::notify("Wanted level cleared");
        else util::notify("No wanted level or heat to clear");
    });
}

// Lock Wanted Level: the level is set back within a second when it moves. Never Wanted wins over it.
void wantedLockTick(const Ped& p, double now) {
    if (!g_lockWanted || S.neverWanted || now < g_nextWantedLock) return;
    g_nextWantedLock = now + 1.0;
    const int lv = PLAYER::GET_PLAYER_WANTED_LEVEL(p);
    if (lv != g_lockedWanted) {
        util::log("player: wanted level %d while locked: back to %d", lv, g_lockedWanted);
        setWanted(g_lockedWanted);
    }
}
std::string wantedText() {
    static double s_next = 0;
    static std::string s_text;
    const double t = util::now();
    if (t < s_next) return s_text;
    s_next = t + 0.5;
    if (S.neverWanted) return s_text = i18n::tr("never");
    const int lv = PLAYER::GET_PLAYER_WANTED_LEVEL(game::me());
    return s_text = util::fmt(i18n::tr(lv == 1 ? "%d star" : "%d stars").c_str(), lv) + (g_lockWanted ? " " + i18n::tr("(locked)") : std::string());
}
}  // namespace

// Run Speed. GTA VI moves a ped on foot by its animation (root motion), so the speed can't simply be set:
//   - SET_PED_MOVE_RATE_OVERRIDE plays the legs faster, but its handler drops any rate above 1.15;
//   - SET_ENTITY_VELOCITY is overwritten by the animation the next frame, and warping the ped every frame stops it.
// What does move a ped on the ground is a relative force of type 1, every frame (measured in game 2026-12-02: sprint
// 7.0 m/s -> 7.5 at 0.6, 7.8 at 1.0, 8.0-8.4 at 1.5). The animation resets the velocity every frame, so on the ground
// was capped at 1.5, which is why Run Speed only gave +15-20%. Now a controller finds the force that holds mult x the
// normal speed, up to 5x:
//   - feed-forward from the measured 0.8 m/s per unit, plus an integral term that corrects for slopes, surfaces, the
//     frame rate and whatever the measurement got wrong; it ramps in over 0.3 s, so you speed up instead of jumping;
//   - the push follows the way you're actually moving (strafing while aiming too), not just where you face;
//   - only on foot, on the ground, walking, running or sprinting, and only while you move at least half the normal
//     speed: pushing into a wall or a car does nothing, so you can't be squeezed through it;
//   - in the air the animation stops resetting the velocity, so a push there would add up frame after frame (a type-0
//     push of 3.0 once flung the player 230 m). So there's no push in the air, and for 0.6 s after the last push any
//     speed above what you had on the ground is taken off (SET_ENTITY_VELOCITY works in the air), in case the game
//     says "in the air" a frame late. A jump off a fast run keeps your run speed (at most the target) and never gains on it.
namespace {
constexpr float kPerUnit = 0.8f;    // m/s of extra speed per unit of force, on the ground (measured)
constexpr float kMaxForce = 70.f;   // enough for 5x sprint even if the push turns out half as strong as measured
constexpr float kIntegral = 2.5f;   // integral gain: about 0.5 s to correct a steady error
constexpr float kRampTime = 0.3f;
struct Boost {
    Ped ped;
    float integ = 0.f, ramp = 0.f;
    float groundSpeed = 0.f;      // speed to keep in a jump: the last on-ground speed, never above the target
    float sincePush = 99.f;       // seconds since the last push
    bool told = false;            // logged this time in the air
};
Boost g_boost;

void boostIdle(Boost& b) { b.integ = 0.f; b.ramp = 0.f; }
}  // namespace

void runBoost(const Ped& p, float mult, float dt) {
    Boost& b = g_boost;
    if (p != b.ped) { b = Boost{}; b.ped = p; }
    dt = std::max(0.f, std::min(0.1f, dt));
    b.sincePush += dt;
    PED::SET_PED_MOVE_RATE_OVERRIDE(p, std::min(mult, 1.15f));
    const Vector3 v = vh::invoke<Vector3>(0x95BE623A0D24F67Eull, p, FALSE);  // GET_ENTITY_SPEED_VECTOR, world space (the SDK types its first argument wrong)
    const float hs = std::sqrt(v.x * v.x + v.y * v.y);
    const bool air = ENTITY::IS_ENTITY_IN_AIR(p) || PED::IS_PED_FALLING(p) || PED::IS_PED_JUMPING(p);
    if (air || !PED::IS_PED_ON_FOOT(p) || PED::IS_PED_RAGDOLL(p) || PED::IS_PED_SWIMMING(p) || PED::IS_PED_CLIMBING(p) ||
        PED::IS_PED_VAULTING(p) || PED::IS_PED_DIVING(p) || TASK::IS_PED_GETTING_UP(p) || noclip::active()) {
        boostIdle(b);
        // Just left the ground after a push: take off anything above the speed you had on the ground.
        if (air && b.sincePush < 0.6f && hs > b.groundSpeed + 0.5f && hs > 0.1f) {
            const float k = b.groundSpeed / hs;
            ENTITY::SET_ENTITY_VELOCITY(p, game::vec(v.x * k, v.y * k, v.z));
            if (!b.told) util::log("run speed: in the air at %.1f m/s, held to the %.1f m/s you had on the ground", hs, b.groundSpeed);
            b.told = true;
        }
        return;
    }
    b.told = false;
    b.groundSpeed = hs;  // not boosting: whatever you had (lowered below once a target is known)
    const float base = TASK::IS_PED_SPRINTING(p) ? 7.0f : TASK::IS_PED_RUNNING(p) ? 4.5f : TASK::IS_PED_WALKING(p) ? 1.6f : 0.f;
    if (mult <= 1.001f || base <= 0.f || hs < 0.5f * base) { boostIdle(b); return; }  // standing, stopping, or blocked
    const float target = base * mult;
    // The frame you leave the ground can still read as "on the ground" and carry a push; keeping the target here, not
    // that frame's speed, means the push it got is taken back too.
    b.groundSpeed = std::min(hs, target);
    const float ff = (target - base) / kPerUnit;
    b.integ = std::max(-ff, std::min(kMaxForce, b.integ + kIntegral * (target - hs) * dt / kPerUnit));
    b.ramp = std::min(1.f, b.ramp + dt / kRampTime);
    // Faster than asked (downhill) lowers the integral term, down to no push at all. No hard cut-off: switching the push off
    // and on whenever you pass the target makes it flip between full and none every frame.
    const float force = std::max(0.f, std::min(kMaxForce, (ff + b.integ) * b.ramp));
    if (force <= 0.f) return;
    // The push goes the way you're moving, in your own frame (x right, y forward): the force call measured above is relative.
    const Vector3 fw = ENTITY::GET_ENTITY_FORWARD_VECTOR(p);
    const float lx = (v.x * fw.y - v.y * fw.x) / hs, ly = (v.x * fw.x + v.y * fw.y) / hs;
    ENTITY::APPLY_FORCE_TO_ENTITY(p, 1, game::vec(lx * force, ly * force, 0.f), game::vec(0, 0, 0), 0, TRUE, TRUE, TRUE, FALSE, TRUE);
    b.sincePush = 0.f;
}

// The story wallet is inventory item 7C407083 in slot F8248DC6 of your story character; the record's quantity (+0x30) is the
// cash on the HUD (2480 -> 2447 when 33 was spent, 2026-12). This read is for the display; wallet.cpp changes it (research\cash\NOTES.md).
bool walletRecord(uint64_t guid[2], uint32_t* qty) {
    constexpr uint32_t kWalletItem = 0x7C407083u, kWalletSlot = 0xF8248DC6u;
    const int inv = vh::invoke<int>(0x5C09919CEC2DCB5Dull, game::basePed());  // _INVENTORY_GET_INVENTORY_ID_FROM_PED
    if (inv == -1) return false;
    alignas(16) uint64_t zero[8] = {}, g[8] = {}, d[16] = {};
    if (!vh::invoke<BOOL>(0xE7A37576779202C1ull, inv, zero, kWalletItem, kWalletSlot, g)) return false;  // INVENTORY_GET_GUID_FROM_ITEMID
    if (!vh::invoke<BOOL>(0x3B546F7668FF1710ull, inv, g, d, FALSE)) return false;                        // INVENTORY_GET_INVENTORY_ITEM
    guid[0] = g[0];
    guid[1] = g[1];
    memcpy(qty, reinterpret_cast<const uint8_t*>(d) + 0x30, 4);
    return true;
}

namespace {
// Player > Cash: "$12,345", refreshed at most twice a second while the row is on screen.
std::string cashText() {
    static double s_next = 0;
    static Ped s_who;
    static std::string s_text;
    const double t = util::now();
    const Ped who = game::me();
    if (t < s_next && who == s_who) return s_text;  // at once after a character change
    s_next = t + 0.5;
    s_who = who;
    uint64_t g[2] = {};
    uint32_t q = 0;
    int64_t own = 0;
    const wallet::Result r = wallet::creditSupported() ? wallet::cashOf(who, &own) : wallet::Result::Unsupported;
    if (r == wallet::Result::Ok) q = uint32_t(own);
    else if (r == wallet::Result::NoOwnWallet) return s_text = i18n::tr("no wallet");
    else if (!walletRecord(g, &q)) return s_text = i18n::tr("n/a");
    std::string digits = std::to_string(q), out;
    for (size_t i = 0; i < digits.size(); ++i) {
        if (i && (digits.size() - i) % 3 == 0) out += ',';
        out += digits[i];
    }
    return s_text = "$" + out;
}
}  // namespace

namespace {
int g_cashIdx = 3;  // $10,000
const int64_t kCashSteps[] = {1000, 2500, 5000, 10000, 15000, 20000};
std::string money(int64_t v) {
    std::string d = std::to_string(v), out;
    for (size_t i = 0; i < d.size(); ++i) {
        if (i && (d.size() - i) % 3 == 0) out += ',';
        out += d[i];
    }
    return "$" + out;
}
std::vector<std::string> cashLabels() {
    std::vector<std::string> v;
    for (int64_t a : kCashSteps) v.push_back(money(a));
    return v;
}
bool g_lockCash = false, g_lockBuck = false, g_refilling = false, g_buckRefilling = false;
int64_t g_lockedCash = -1, g_lockedBuck = -1;
double g_nextMoneyLock = 0, g_nextBuckRefill = 0;
bool g_buckBusy = false;  // Add / Set BuckMe queued or running: more presses wait for it instead of paying in twice
int64_t walletNow() {  // your story character's wallet, -1 when it can't be read (or holds no cash item)
    uint64_t g[2] = {};
    uint32_t q = 0;
    return walletRecord(g, &q) ? int64_t(q) : -1;
}
int64_t buckNow() {
    int64_t all[4] = {};
    return wallet::balances(all) == wallet::Result::Ok ? all[1] : -1;
}
// After Add / Set Cash: Lock Cash keeps the new amount.
void noteCashChanged() {
    if (!g_lockCash) return;
    const int64_t c = walletNow();
    if (c >= 1) g_lockedCash = c;
}
int g_buckIdx = 4;  // $100,000
const int64_t kBuckSteps[] = {1000, 5000, 15000, 50000, 100000, 500000, 1000000, 10000000, 100000000, 999999999};
std::vector<std::string> buckLabels() {
    std::vector<std::string> v;
    for (int64_t a : kBuckSteps) v.push_back(money(a));
    return v;
}
// Player > BuckMe: your bank balance as the game counts it (every bank account), at most once a second while on screen.
std::string buckText() {
    static double s_next = 0;
    static std::string s_text;
    const double t = util::now();
    if (t < s_next) return s_text;
    s_next = t + 1.0;
    int64_t all[4] = {};
    return s_text = wallet::balances(all) == wallet::Result::Ok ? money(all[1]) : i18n::tr("n/a");
}
// withdrawn and moved to family savings (realKarasu's #98, with Storm's #125). A job: it waits for the game to book it. Set
// only raises the balance to the amount (the game takes money out only through a spend or a transfer).
void buckChange(bool absolute) {
    const int64_t amount = kBuckSteps[std::max(0, std::min(g_buckIdx, int(sizeof kBuckSteps / sizeof *kBuckSteps) - 1))];
    if (g_buckBusy) return util::toast("BuckMe is being paid in...");
    g_buckBusy = true;
    const bool posted = jobs::post("Paying into BuckMe", [amount, absolute] {
        struct Done { ~Done() { g_buckBusy = false; } } done;
        int64_t before = 0, after = 0;
        const wallet::Result r = absolute ? wallet::topUpBank(amount, &before, &after) : wallet::creditBank(amount, &before, &after);
        if (r == wallet::Result::AtLimit) return util::notify("BuckMe is already at %s", money(wallet::kBuckMeCap).c_str());
        if (r == wallet::Result::Ok && absolute && after == before)
            return util::notify("BuckMe is already at %s", money(after).c_str());
        if (r != wallet::Result::Ok) return util::notify("BuckMe not changed: %s", i18n::tr(wallet::text(r)).c_str());
        if (g_lockBuck) g_lockedBuck = std::max(g_lockedBuck, after);
        util::notify("BuckMe %s -> %s. The game's bank screens show it once you open them", money(before).c_str(), money(after).c_str());
        const int64_t wanted = absolute ? std::min(amount, wallet::kBuckMeCap) : std::min(before + amount, wallet::kBuckMeCap);
        if (after < wanted) util::notify("That's all BuckMe holds for now: the game's limit for it grows with the story");
    });
    if (!posted) g_buckBusy = false;
}
// and for an NPC or model you play as that has a wallet of its own. Where that can't run, the wallet's own change.
void cashChange(bool absolute);
void addCash() {
    const int64_t amount = kCashSteps[std::max(0, std::min(g_cashIdx, int(sizeof kCashSteps / sizeof *kCashSteps) - 1))];
    if (!wallet::creditSupported()) return cashChange(false);
    const Ped who = game::me();
    jobs::post("Adding cash", [who, amount] {
        int64_t before = 0, after = 0;
        const wallet::Result r = wallet::credit(who, amount, &before, &after);
        if (r == wallet::Result::Ok) {
            noteCashChanged();
            util::notify("Cash %s -> %s. The game shows it after your next purchase or shop visit", money(before).c_str(), money(after).c_str());
            if (after < before + amount) util::notify("The wallet holds at most %s; bigger purchases come out of your BuckMe account", money(wallet::kWalletCap).c_str());
        } else if (r == wallet::Result::AtLimit) {
            util::notify("The wallet is already at %s, the most it holds", money(wallet::kWalletCap).c_str());
        } else {
            util::notify("Cash not changed: %s", i18n::tr(wallet::text(r)).c_str());
        }
    });
}
void cashChange(bool absolute) {
    const int64_t amount = kCashSteps[std::max(0, std::min(g_cashIdx, int(sizeof kCashSteps / sizeof *kCashSteps) - 1))];
    int64_t before = 0, after = 0;
    const wallet::Result r = absolute ? wallet::set(amount, &before, &after) : wallet::add(amount, &before, &after);
    if (r == wallet::Result::Ok) {
        util::notify("Cash %s -> %s. The game shows it after your next purchase or shop visit", money(before).c_str(), money(after).c_str());
        if (after < before + amount && !absolute) util::notify("The wallet holds at most %s; bigger purchases come out of your BuckMe account", money(wallet::kWalletCap).c_str());
    }
    else util::notify("Cash not changed: %s", i18n::tr(wallet::text(r)).c_str());
    if (r == wallet::Result::Ok) noteCashChanged();
}

// after spending). Cash: your story character's wallet is set back to the locked amount every 2 s (spending and earning are
// both undone); an emptied wallet is paid back in (Add Cash's way) while you're your story character. BuckMe: topped back up
// when it drops (a higher balance stays). Add / Set change the amounts they keep.
void moneyLockTick(double now) {
    if ((!g_lockCash && !g_lockBuck) || now < g_nextMoneyLock) return;
    g_nextMoneyLock = now + 2.0;
    if (!wallet::supported()) return;
    // Cash: only while you're your story character. Its wallet is what's read, and the wallet's set call writes to the
    // character you control, so as an NPC the lock waits (and picks up again when you're back).
    if (g_lockCash && g_lockedCash >= 1 && !game::transformed()) {
        const int64_t c = walletNow();
        if (c >= 1 && c != g_lockedCash) {
            util::log("player: cash %lld while locked: back to %lld", (long long)c, (long long)g_lockedCash);
            wallet::set(g_lockedCash);
        } else if (c < 1 && !g_refilling && wallet::creditSupported()) {
            g_refilling = true;  // spent to $0: the cash item is gone, so it's paid back in (a job: it waits for the game)
            const Ped who = game::me();
            const int64_t want = g_lockedCash;
            if (!jobs::post("Refilling locked cash", [who, want] {
                    int64_t before = 0, after = 0;
                    const wallet::Result r = wallet::credit(who, want, &before, &after);
                    util::log("player: locked cash was empty: paid %lld back in (%s)", (long long)want, wallet::text(r));
                    g_refilling = false;
                }))
                g_refilling = false;
        }
    }
    // bank transactions), as a job, one at a time; after a refill that didn't take, it waits 10 s before trying again, so a
    // payment the game books late is never paid twice. Only as your story character (its account is the one read).
    if (g_lockBuck && g_lockedBuck >= 0 && !g_buckRefilling && !g_buckBusy && now >= g_nextBuckRefill && !game::transformed() &&
        wallet::bankCreditSupported()) {
        const int64_t b = buckNow();
        if (b >= 0 && b < g_lockedBuck) {
            g_buckRefilling = jobs::post("Refilling locked BuckMe", [] {
                struct Done { ~Done() { g_buckRefilling = false; } } done;
                const int64_t b2 = buckNow();
                if (!g_lockBuck || b2 < 0 || b2 >= g_lockedBuck) return;
                int64_t after = b2;
                const wallet::Result r = wallet::creditBank(g_lockedBuck - b2, nullptr, &after);
                util::log("player: BuckMe %lld while locked on %lld: now %lld (%s)", (long long)b2, (long long)g_lockedBuck, (long long)after, wallet::text(r));
                if (r == wallet::Result::AccountFull || (r == wallet::Result::Ok && after < g_lockedBuck))
                    g_lockedBuck = after;  // no more than the account holds now
                if (r != wallet::Result::Ok) g_nextBuckRefill = util::now() + 10.0;
            });
        }
    }
}

// motorcycle or bicycle even with No Ragdoll on (being knocked off a vehicle isn't a ragdoll). SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE
// with GTA V's values, checked in game on 1.0.2.1 by both (Vodka): 1 never, 0 the game's default (#161 read the handler,
// RVA 0x4BF8DA0: the two-cell ped and an int mode). Bodyguards already use 1 (resistKnockdown). Held every frame while
// you ride, as rider or passenger, since getting on a bike or a mission may set it back; given back (0) once when you get
// off, switch character, or switch it off. Nothing else is touched: no reseating, teleport, task or velocity.
// Changes from #161 on merge: whether a vehicle is a bike by KastCity's list is worked out once per vehicle (it was a
// search of the list every frame in a car); a bike listed under another category (a police motorcycle) counts too.
constexpr int kKnockOffDefault = 0, kKnockOffNever = 1;
Ped g_protectedRider;
Vehicle g_bikeVeh;           // the last vehicle looked up in KastCity's list...
bool g_bikeVehIs = false;    // ...and whether it's listed as a motorcycle or bicycle

bool ejectionSupported() {
    static const bool ok = getGameVersion() == KASTCITY_GAME_BUILD && game::nativeOk(0xE4B883B7859ACA96ull);
    return ok;
}
// A model KastCity lists under Motorcycles & Bicycles (any listing of it: a model can be under several categories).
bool bikeModel(uint64_t key) {
    for (const models::Model& m : models::list(models::VEHICLES))
        if (m.key == key && m.category == "Motorcycles & Bicycles") return true;
    return false;
}
bool ridingBike(const Ped& p) {
    // The game's own answer first (IS_PED_ON_ANY_BIKE, inferred in the NativeDB), then the model, for a seat it doesn't count.
    if (game::nativeOk(0x94C74948338D2A83ull) && PED::IS_PED_ON_ANY_BIKE(p)) return true;
    const Vehicle v = PED::GET_VEHICLE_PED_IS_USING(p, FALSE);
    if (!v.valid()) return false;
    if (v != g_bikeVeh) {
        g_bikeVeh = v;
        g_bikeVehIs = bikeModel(game::modelOf(v));
    }
    return g_bikeVehIs;
}
// rider: the ped to hold on (none: nobody). The one held before gets the game's default back once.
void protectRider(const Ped& rider) {
    if (rider != g_protectedRider) {
        if (g_protectedRider.valid() && game::exists(g_protectedRider)) PED::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(g_protectedRider, kKnockOffDefault);
        g_protectedRider = rider;
    }
    if (rider.valid()) PED::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(rider, kKnockOffNever);
}

// No Ragdoll. SET_PED_CAN_RAGDOLL alone, re-applied every half second, didn't keep you on your feet: at six stars
// explosions still knocked the player down, then the slow get-up, with God Mode and No Ragdoll both on. So it's held
// every frame, and the player's bumps and every cause the ragdoll blocking flags name are blocked too (tried in game
// on 2026-12-07 under larp: 40 bursts of explosions within 20 m at six stars, never a ragdoll or a get-up).
// The flags are GTA V's eRagdollBlockingFlags (bodyguards' resistKnockdown uses 1 | 16: bullet impacts, bumps):
// every cause but RBF_ALLOW_BLOCK_DEAD_PED (1 << 12).
constexpr int kRagdollBlock = 0x3FFFF & ~(1 << 12);

// High-fall recovery while No Ragdoll is on: RAGE's high-fall task normally exits on landing by switching to
// NM ragdoll. When ragdoll is blocked every frame, a ped landing from a high fall can stay stuck in the
// mid-air flailing loop on the ground until No Ragdoll is toggled off — and in build 1.0.2.1 IS_PED_FALLING
// and IS_PED_FALLING_OVER both read false throughout (tested in game on 2026-12-08: 30.4 m and 44.6 m drops).
// Track high airborne drops via IS_ENTITY_IN_AIR and clear the stuck fall task right after touchdown (plus a
// stationary-in-air fallback if IS_ENTITY_IN_AIR stays set after landing on a ledge or prop).
// Never while a KastCity teleport runs (it holds you in the air while the ground loads, then drops you) or across a
// jump of more than kTeleportStep in one frame (the game's or a mission's teleport, not a fall). 1.0.2.1 has no
// cutscene or player-control native, so a mission's own scripted drop of 3.5 m or more is stood up too: this only
// runs while No Ragdoll is on. A character switch gives the ped left behind its ragdoll back (letGo).
double g_highLandAt = 0;
double g_airStuckSince = 0;
double g_fallClearUntil = 0;
float g_airPeakZ = 0.f;
float g_airAnchorZ = 0.f;
float g_prevAirZ = 0.f;
bool g_wasInAir = false;
float g_lastZ = 0.f;      // the last height seen, to tell a teleport from a fall
bool g_haveLastZ = false;
Ped g_heldPed;            // the ped No Ragdoll is held on (a character switch moves it)

// More than this between two frames is a teleport (ours, the game's or a mission's), not a fall: even at 15 fps a
// falling ped covers about 4 m a frame.
constexpr float kTeleportStep = 15.f;

void resetFallTrack() {
    g_highLandAt = 0;
    g_airStuckSince = 0;
    g_wasInAir = false;
    g_haveLastZ = false;
}

void holdUp(const Ped& p) {
    PED::SET_PED_CAN_RAGDOLL(p, FALSE);
    PED::SET_PED_CAN_RAGDOLL_FROM_PLAYER_IMPACT(p, FALSE);
    PED::SET_RAGDOLL_BLOCKING_FLAGS(p, kRagdollBlock);
}

// No Ragdoll off for a ped: what holdUp set, undone.
void letGo(const Ped& p) {
    PED::SET_PED_CAN_RAGDOLL(p, TRUE);
    PED::SET_PED_CAN_RAGDOLL_FROM_PLAYER_IMPACT(p, TRUE);
    PED::CLEAR_RAGDOLL_BLOCKING_FLAGS(p, Hash(kRagdollBlock));
}

void recoverStuckFall(const Ped& p, double now) {
    if (!PED::IS_PED_ON_FOOT(p) || ENTITY::IS_ENTITY_DEAD(p) || S.freeze || noclip::active() ||
        ENTITY::IS_ENTITY_IN_WATER(p) || PED::IS_PED_SWIMMING(p) || PED::IS_PED_DIVING(p) ||
        PED::IS_PED_CLIMBING(p) || PED::IS_PED_VAULTING(p) || PED::IS_PED_IN_PARACHUTE_FREE_FALL(p) || teleport::busy()) {
        resetFallTrack();  // teleport::busy: a teleport holds you in the air while the ground loads, then drops you
        return;
    }
    const bool inAir = ENTITY::IS_ENTITY_IN_AIR(p) != FALSE;
    const float z = game::coords(p).z;
    if (g_haveLastZ && std::fabs(z - g_lastZ) > kTeleportStep) resetFallTrack();  // moved, not fell: start over
    g_lastZ = z;
    g_haveLastZ = true;
    bool recover = false;

    if (inAir) {
        if (!g_wasInAir) {
            // Preserve the earlier peak if the ped bounces briefly right after a high landing.
            if (g_highLandAt == 0.0 || z > g_airPeakZ) g_airPeakZ = z;
            g_wasInAir = true;
            g_highLandAt = 0.0;
            g_airStuckSince = 0.0;
            g_prevAirZ = z;
            g_airAnchorZ = z;
        } else {
            if (z > g_airPeakZ) g_airPeakZ = z;
            const float stepDz = std::fabs(z - g_prevAirZ);
            g_prevAirZ = z;
            if (g_airPeakZ - z >= 3.5f) {
                if (g_airStuckSince == 0.0) {
                    if (stepDz < 0.03f) {
                        g_airStuckSince = now;
                        g_airAnchorZ = z;
                    }
                } else if (std::fabs(z - g_airAnchorZ) > 0.25f) {
                    g_airStuckSince = 0.0;
                } else if (now >= g_fallClearUntil && now - g_airStuckSince >= 0.25) {
                    recover = true;
                }
            }
        }
    } else if (g_wasInAir) {
        g_wasInAir = false;
        g_airStuckSince = 0.0;
        if (g_airPeakZ - z >= 3.5f) g_highLandAt = now;
    }

    if (!recover && g_highLandAt > 0.0 && !inAir && now >= g_fallClearUntil && now - g_highLandAt >= 0.10)
        recover = true;

    if (!recover) return;
    TASK::CLEAR_PED_TASKS_IMMEDIATELY(p, FALSE, FALSE);
    ENTITY::SET_ENTITY_VELOCITY(p, game::vec(0.f, 0.f, 0.f));
    resetFallTrack();
    g_fallClearUntil = now + 0.35;
}
}  // namespace

State& state() { return S; }

// and KastCity shapes it (all of it found in game on 1.0.2.1 under larp, 2026-12-10, from per-frame logs):
//   - take-off: once the jump has left the ground, the upward speed is set to what reaches the height asked (v = sqrt(2 g h))
//     for the first 0.12 s in the air; Jump Forward sets as much speed forward, the way you're running or facing (45 degrees);
//   - the flight: a moment in, the game ignores SET_ENTITY_VELOCITY, pulls a jumping ped down about 3x normal gravity (a
//     "15 m" jump topped out at 6 m), cuts the climb when it switches to falling (about 1 s in) and brakes the run. A push
//     (APPLY_FORCE_TO_ENTITY, world directions) still works, so each frame KastCity pushes what's missing from the flight it
//     wants: normal gravity up and down, and the take-off speed along the ground. Measured: a push of 1 adds about 0.2 m/s
//     in a frame; gains of 2 / 4 (cap 25) swung the speed between +24 and -26 m/s, 0.3 / 0.5 (cap 4) was steady but too
//     weak, 0.8 / 2 (4 along the ground), cap 20 holds the run (26-28 of 31 m/s at 45 degrees) and gets near the height
//     (20 m: about 17; 50 m: about 38, the cut at the top costs the rest). The game's reading flips by about 3 m/s every
//     other frame, so two frames are averaged;
//   - a wall: six frames in a row covering under a third of the distance asked, and the push along the ground stops (a
//     high enough jump lets the game climb it instead);
//   - the landing: falling faster than 15 m/s, the last few metres are slowed to 12 m/s, and on touchdown from 3.5 m or
//     more the game's high-fall tasks are cleared at once (it ragdolled from 19 m up even with ragdoll blocked), the way No
//     Ragdoll's high-fall recovery does it (lemonteaau, #16).
// From the take-off until a second after landing you can't be hurt and don't ragdoll; what God Mode / No Ragdoll keep on
// their own is left as they want it.
// Changes from #67 (its tuning, measured in game, is untouched): a jump ends at once when Noclip, Freeze Player, a
// vehicle, a teleport or death takes over mid-air (it went on pushing); after the touchdown nothing pushes again, so a
// bounce can't resume the flight's push (whose climb term, a second in, pulls hard down); and while no jump is on, one
// native a frame (IS_PED_JUMPING) instead of three.
namespace {
constexpr float kGravity = 9.81f;
constexpr float kLiftTime = 0.12f;
constexpr float kSafeFall = 15.f, kLandSpeed = 12.f;  // m/s
// The in-air push: per m/s missing (P), per m/s x s (I), its cap (see above).
constexpr float kPushP = 0.8f, kPushI = 2.0f, kPushMax = 20.f;
constexpr float kPushIGround = 4.0f;  // along the ground (2.0 kept the run at 75%)
struct Jump {
    Ped ped;
    bool active = false, lifted = false;
    float inAir = 0.f, landed = 0.f;
    float hx = 0.f, hy = 0.f;  // the speed along the ground to keep in the flight
    bool carry = false;
    int blocked = 0;           // frames in a row that covered much less than asked
    Vector3 last{};            // where the last frame was
    float topZ = 0.f;          // the highest point of the jump
    float up = 0.f, flight = 0.f;  // the take-off's upward speed, and the time since (the flight is computed from them)
    float ix = 0.f, iy = 0.f, iz = 0.f;  // the push's integral terms
    Vector3 prevV{};                     // last frame's reading (two are averaged)
    bool havePrev = false;
    float dx = 0.f, dy = 0.f;  // Jump Forward: the way you're heading at the take-off (unit)
    bool touched = false;      // back on the ground once: from then on only the landing's protection, no push
    bool readyAgain = false;   // on the ground after it and no longer jumping: the next jump is a new super jump
    bool blasted = false;      // Explosive Landing (0.12.1): this landing's blast went off (once, whatever the frame time)
};
Jump g_jump;

void jumpProtect(const Ped& p, bool on) {
    if (on) {
        ENTITY::SET_ENTITY_INVINCIBLE(p, TRUE);
        ENTITY::SET_ENTITY_CAN_BE_DAMAGED(p, FALSE);
        holdUp(p);
        return;
    }
    if (!S.god) { ENTITY::SET_ENTITY_INVINCIBLE(p, FALSE); ENTITY::SET_ENTITY_CAN_BE_DAMAGED(p, TRUE); }
    if (!S.noRagdoll) letGo(p);
}

void jumpEnd() {
    if (g_jump.active && g_jump.ped.valid() && game::exists(g_jump.ped)) jumpProtect(g_jump.ped, false);
    g_jump.active = g_jump.lifted = false;
}

// Something else has the ped mid-jump: Noclip, Freeze Player, a vehicle, a teleport, or it's down.
bool jumpTakenOver(const Ped& p) {
    return noclip::active() || S.freeze || teleport::busy() || !PED::IS_PED_ON_FOOT(p) || PED::IS_PED_DEAD_OR_DYING(p, TRUE);
}

// A jump leaving the ground: the way you're heading, and the protection on.
void jumpStart(Jump& j, const Ped& p) {
    j.active = true;
    j.lifted = false;
    j.inAir = j.landed = 0.f;
    j.hx = j.hy = 0.f;
    j.carry = false;
    j.blocked = 0;
    j.touched = j.readyAgain = j.blasted = false;
    {  // the way you're heading: where you're moving, or where you face when standing
        const Vector3 v0 = vh::invoke<Vector3>(0x95BE623A0D24F67Eull, p, FALSE);
        const float h0 = std::hypot(v0.x, v0.y);
        const Vector3 fw = ENTITY::GET_ENTITY_FORWARD_VECTOR(p);
        const float hf = std::max(0.001f, std::hypot(fw.x, fw.y));
        j.dx = h0 > 1.f ? v0.x / h0 : fw.x / hf;
        j.dy = h0 > 1.f ? v0.y / h0 : fw.y / hf;
    }
    j.last = game::coords(p);
    j.topZ = j.last.z;
    jumpProtect(p, true);
}

// blast at your feet, bigger with the Jump Height setting (2 m: a small one; from 8 m a ring of smaller ones around it, 3
// to 8 of them, 2.5 to 7.5 m out). You're still under the jump's protection then (can't be hurt, can't ragdoll, for a
// second after landing), so only what's around you takes it. Type 0 is the blast Explosive Rounds use; the ring is silent
// and doesn't shake the camera again. Changed from #138: the main blast goes off at your feet (the ped's origin is about
// a metre above them), not on the first surface the game finds from 1 km up, which under a roof, a bridge or a tree was
// the roof over you; a ring blast takes the ground under its spot only near your feet's height (else your feet's height).
constexpr float kFeet = 1.0f;  // the ped's origin over the soles (1.03 m standing, lab sbxtest jump)
int landingBlast(const Vector3& at, float height) {
    const float h = std::max(2.f, std::min(50.f, height)), feet = at.z - kFeet;
    const float scale = 0.5f + h / 10.f, shake = std::min(3.f, 0.5f + h / 20.f);
    FIRE::ADD_EXPLOSION(game::vec(at.x, at.y, feet), 0, scale, TRUE, FALSE, shake);
    const int ring = h >= 8.f ? std::min(8, 3 + int(h / 10.f)) : 0;
    const float r = 1.5f + h * 0.12f;
    for (int i = 0; i < ring; ++i) {
        const float a = 6.2831853f * float(i) / float(ring), x = at.x + r * std::cos(a), y = at.y + r * std::sin(a);
        float gz = 0.f;
        const float z = game::groundZ(game::vec(x, y, at.z), &gz) && gz > feet - 3.f && gz < feet + 1.5f ? gz : feet;
        FIRE::ADD_EXPLOSION(game::vec(x, y, z), 0, scale * 0.6f, FALSE, FALSE, 0.f);
    }
    util::log("super jump: explosive landing, %d blast(s), size %.1f, ring %.1f m", 1 + ring, scale, ring ? r : 0.f);
    return 1 + ring;
}

void superJump(const Ped& p, float height, float dt) {
    Jump& j = g_jump;
    if (p != j.ped) { jumpEnd(); j = Jump{}; j.ped = p; }
    dt = std::max(0.f, std::min(0.1f, dt));
    if (!j.active) {  // one native a frame until a jump starts
        if (!PED::IS_PED_JUMPING(p) || !PED::IS_PED_ON_FOOT(p) || PED::IS_PED_SWIMMING(p) || PED::IS_PED_CLIMBING(p) ||
            PED::IS_PED_RAGDOLL(p) || noclip::active() || S.freeze || teleport::busy())
            return;
        jumpStart(j, p);
    }
    if (jumpTakenOver(p)) { jumpEnd(); return; }
    const bool air = ENTITY::IS_ENTITY_IN_AIR(p) || PED::IS_PED_FALLING(p);
    holdUp(p);  // every frame of the jump: the landing mustn't knock you down
    if (!j.lifted) {
        if (!air) {
            if (!PED::IS_PED_JUMPING(p)) jumpEnd();  // the jump never left the ground (blocked, cancelled)
            return;
        }
        j.inAir += dt;
        const Vector3 v = vh::invoke<Vector3>(0x95BE623A0D24F67Eull, p, FALSE);  // GET_ENTITY_SPEED_VECTOR, world space
        const float up = std::sqrt(2.f * kGravity * std::max(1.f, height));
        if (S.jumpForward) {  // 45 degrees: as fast forward as up, the way you were heading
            j.hx = j.dx * up;
            j.hy = j.dy * up;
            ENTITY::SET_ENTITY_VELOCITY(p, game::vec(j.hx, j.hy, std::max(v.z, up)));
        } else {
            if (v.z < up) ENTITY::SET_ENTITY_VELOCITY(p, game::vec(v.x, v.y, up));
            if (std::hypot(v.x, v.y) > std::hypot(j.hx, j.hy)) j.hx = v.x, j.hy = v.y;  // the take-off's speed along the ground
        }
        if (j.inAir >= kLiftTime) {
            j.lifted = true;
            j.carry = std::hypot(j.hx, j.hy) > 0.5f;
            j.up = up;
            j.flight = 0.f;
            j.ix = j.iy = j.iz = 0.f;
            j.havePrev = false;
        }
        return;
    }
    const Vector3 at = game::coords(p);
    if (air && !j.touched) {
        j.landed = 0.f;
        j.topZ = std::max(j.topZ, at.z);
        Vector3 v = vh::invoke<Vector3>(0x95BE623A0D24F67Eull, p, FALSE);
        j.flight += dt;
        if (j.carry) {
            const float want = std::hypot(j.hx, j.hy) * dt, moved = std::hypot(at.x - j.last.x, at.y - j.last.y);
            j.blocked = (want > 0.02f && moved < want / 3.f) ? j.blocked + 1 : 0;
            if (j.blocked >= 6) j.carry = false;  // against a wall: let it be
        }
        // The push: what's missing from the flight KastCity wants, in world directions; the integral terms carry the steady
        // part (the game's extra gravity and braking), all capped. Up and down always, along the ground while moving freely.
        Vector3 m = v;
        if (j.havePrev) { m.x = 0.5f * (v.x + j.prevV.x); m.y = 0.5f * (v.y + j.prevV.y); m.z = 0.5f * (v.z + j.prevV.z); }
        j.prevV = v;
        j.havePrev = true;
        const float ex = j.carry ? j.hx - m.x : 0.f, ey = j.carry ? j.hy - m.y : 0.f;
        const float ez = v.z < -kSafeFall ? 0.f : (j.up - kGravity * j.flight) - m.z;
        auto clampPush = [](float x) { return std::max(-kPushMax, std::min(kPushMax, x)); };
        j.ix = j.carry ? clampPush(j.ix + ex * dt) : 0.f;
        j.iy = j.carry ? clampPush(j.iy + ey * dt) : 0.f;
        j.iz = clampPush(j.iz + ez * dt);
        const float fx = clampPush(kPushP * ex + kPushIGround * j.ix), fy = clampPush(kPushP * ey + kPushIGround * j.iy);
        const float fz = clampPush(kPushP * ez + kPushI * j.iz);
        ENTITY::APPLY_FORCE_TO_ENTITY(p, 1, game::vec(fx, fy, fz), game::vec(0, 0, 0), 0, FALSE, TRUE, TRUE, FALSE, TRUE);
        bool set = false;
        if (v.z < -kSafeFall) {
            float gz = 0.f;
            if (game::groundZ(at, &gz) && at.z - gz < std::max(4.f, -v.z * 0.25f) && at.z > gz - 1.f) { v.z = -kLandSpeed; set = true; }
        }
        if (set) ENTITY::SET_ENTITY_VELOCITY(p, game::vec(v.x, v.y, v.z));
        j.last = at;
        return;
    }
    j.last = at;
    if (air) return;  // a bounce after the touchdown: still protected, nothing pushed
    j.touched = true;
    // Jumping again within the landing's second: a new super jump (#67 kept the old one, so it was a plain jump). Only
    // once the game has stopped calling it a jump on the ground, so one long jump can't take off twice.
    if (!PED::IS_PED_JUMPING(p)) j.readyAgain = true;
    else if (j.readyAgain) { jumpStart(j, p); return; }
    // The first frame on the ground after a fall of 1.5 m or more (not a hop onto a ledge): the blast, once a landing.
    if (!j.blasted && j.landed == 0.f && S.explosiveLanding && j.topZ - at.z >= 1.5f) {
        j.blasted = true;
        landingBlast(at, height);
    }
    if (j.landed == 0.f && j.topZ - at.z >= 3.5f) {  // touchdown from high up: no high-fall flailing, no ragdoll
        TASK::CLEAR_PED_TASKS_IMMEDIATELY(p, FALSE, FALSE);
        ENTITY::SET_ENTITY_VELOCITY(p, game::vec(0.f, 0.f, 0.f));
        j.topZ = at.z;
    }
    j.landed += dt;
    if (j.landed >= 1.0f) jumpEnd();  // a second on the ground: the landing is over
}
}  // namespace


void applyOffs(const State& b) {
    if (b.noVehicleEjection && !S.noVehicleEjection) protectRider(Ped{});  // whoever was held: the game's default again
    Ped p = game::me();
    if (!p.valid()) return;
    if (b.god && !S.god) { ENTITY::SET_ENTITY_INVINCIBLE(p, FALSE); ENTITY::SET_ENTITY_CAN_BE_DAMAGED(p, TRUE); }
    if (b.superJump && !S.superJump) jumpEnd();
    if (b.invisible && !S.invisible) ENTITY::SET_ENTITY_VISIBLE(p, TRUE);
    if (b.freeze && !S.freeze) ENTITY::FREEZE_ENTITY_POSITION(p, FALSE);
    if (b.policeIgnore && !S.policeIgnore) setIgnore(kPoliceIgnore, p, false);
    if (b.everyoneIgnore && !S.everyoneIgnore) setIgnore(kEveryoneIgnore, p, false);
    if (b.noRagdoll && !S.noRagdoll) {
        letGo(p);
        if (g_heldPed.valid() && g_heldPed != p && game::exists(g_heldPed)) letGo(g_heldPed);
        g_heldPed = Ped{};
        resetFallTrack();
    }
    if (b.neverWanted != S.neverWanted) neverWantedChanged();
    if (std::fabs(b.runSpeed - 1.f) > 0.001f && std::fabs(S.runSpeed - 1.f) <= 0.001f) PED::SET_PED_MOVE_RATE_OVERRIDE(p, 1.0f);
    g_nextSlow = 0;  // apply the "on" side at once
}

void reset() {
    trainingMenu::reset();
    stopClearWanted(game::me());  // a Clear Wanted Level in progress
    State before = S;
    S = State{};
    applyOffs(before);
}

// setter. Nothing is patched; a character whose Focus is off (locked by the story, or a ped without one) is left alone.
namespace {
constexpr int kFocusSlot = 0;
constexpr float kFocusCharge = 100.f;  // the game caps each charge (about 7 at Focus level 1, where 13 is full)
bool focusNatives() {
    static const bool ok = game::nativeOk(0xA062B76B21937A68ull) && game::nativeOk(0x8C63A2329E25363Cull) &&
                           game::nativeOk(0xCB46515410D66217ull);  // IS_SPECIAL_ABILITY_ENABLED, VI_CHARGE_..., VI_GET_..._AMOUNT
    return ok;
}
bool focusOn(const Ped& p) { return focusNatives() && game::exists(p) && PLAYER::IS_SPECIAL_ABILITY_ENABLED(p, kFocusSlot); }
float focusAmount(const Ped& p) { return PLAYER::VI_GET_PLAYER_SPECIAL_ABILITY_AMOUNT(p, kFocusSlot); }
// Full: charged until a charge adds nothing (each one is capped, and a higher Focus level holds more).
bool refillFocus() {
    const Ped p = game::me();
    if (!focusOn(p)) return false;
    float was = focusAmount(p);
    for (int i = 0; i < 12; ++i) {
        PLAYER::VI_CHARGE_SPECIAL_ABILITY(p, kFocusSlot, kFocusCharge, TRUE, FALSE);
        const float now = focusAmount(p);
        if (now <= was + 0.01f) break;
        was = now;
    }
    return true;
}
std::string focusText() {
    static double s_next = 0;
    static std::string s_text;
    const double t = util::now();
    if (t < s_next) return s_text;
    s_next = t + 0.5;
    const Ped p = game::me();
    if (!focusNatives() || !game::exists(p)) return s_text = "";
    if (!PLAYER::IS_SPECIAL_ABILITY_ENABLED(p, kFocusSlot)) return s_text = i18n::tr("off");
    return s_text = util::fmt("%.1f", focusAmount(p));
}
double g_nextFocus = 0;
}  // namespace

// Model all make. Worker fiber.
int swapTo(int want, std::string* why) {
    std::string w;
    if (!why) why = &w;
    if (game::transformed()) {  // a model or an NPC: your story character first (the game still takes you for them)
        util::log("swap to %s: you're a model or an NPC: back to your story character first", want ? "Jason" : "Lucia");
        if (!game::restoreOriginal(why)) {
            if (why->empty()) *why = i18n::tr("the game didn't hand control back");
            return -1;
        }
        if (game::lead() == want) return 1;
    }
    const int l = game::lead();
    if (l < 0) {
        *why = i18n::tr("you aren't Jason or Lucia right now");
        return -1;
    }
    if (l == want) return 0;
    const bool undo = game::swappedFrom() == want;  // Match Body had swapped you away from them: this swaps back
    const bool ok = undo ? game::swapBack(why) > 0 : game::switchLead(want == 1, why);
    if (!ok && why->empty()) *why = i18n::tr("the game didn't switch");
    return ok ? 1 : -1;
}
void swapNotify(int want, int r, const std::string& why) {
    const char* to = want ? "Jason" : "Lucia";
    if (r < 0)
        return util::notify(i18n::tr("Couldn't swap to %s: %s. Try on foot, outside a vehicle or mission").c_str(), i18n::tr(to).c_str(),
                            why.empty() ? i18n::tr("the game didn't switch").c_str() : why.c_str());
    if (r == 0) return util::notify(i18n::tr("You're already %s").c_str(), i18n::tr(to).c_str());
    util::notify(i18n::tr("You're %s now. A save keeps you as %s: swap back first if this part of the story is %s's").c_str(),
                 i18n::tr(to).c_str(), i18n::tr(to).c_str(), i18n::tr(want ? "Lucia" : "Jason").c_str());
}

namespace {
// at a time: more presses while it runs wait for it. When Match Body had swapped you, this is the swap back, and it's
// forgotten (game::swapBack).
bool g_swapping = false;
void swapCharacter() {
    if (g_swapping) return util::toast("%s", i18n::tr("Swapping character...").c_str());
    // character, then the swap to the other one.
    const bool model = game::transformed();
    if (game::lead() < 0 && !model) return util::notify("%s", i18n::tr("Swap Character works as Jason or Lucia").c_str());
    g_swapping = true;
    util::toast("%s", i18n::tr("Swapping character...").c_str());
    const bool posted = jobs::post("Swapping character", [model] {
        struct Done { ~Done() { g_swapping = false; } } done;
        std::string why;
        if (model && !game::restoreOriginal(&why)) {
            if (why.empty()) why = i18n::tr("the game didn't hand control back");
            util::notify(i18n::tr("Couldn't swap: the way back from the model didn't work: %s").c_str(), why.c_str());
            return ui::refresh();
        }
        const int now = game::lead();
        if (now < 0) {
            util::notify("%s", i18n::tr("Swap Character works as Jason or Lucia").c_str());
            return ui::refresh();
        }
        const int r = swapTo(1 - now, &why);
        swapNotify(1 - now, r, why);
        ui::refresh();
    });
    if (!posted) g_swapping = false;
}
}  // namespace
void testSwap() { swapCharacter(); }  // the simulator: Swap Character, as the row does

int buildMenu(int wardrobeM, int modelChangerM, int animsM) {
    int id = ui::create("Player", "player");
    // Each toggle remembers the state before the change so applyOffs() can undo exactly that.
    auto changed = [](bool State::*flag) {
        return [flag] { State b = S; b.*flag = !(S.*flag); applyOffs(b); };
    };
    // grouped by what they're for: the wanted level, health and abilities, movement, looks (Wardrobe, Model Changer,
    // Animations, now under Player), first person, money and the story. Pages split off this one keep their rows'
    // remembered values under "player" (Menu::rememberAs), so nothing saved before is lost.
    const int cashM = ui::create("Cash & Bank");
    const int wantedM = ui::create("Wanted Level", "wanted");
    const int heatM = ui::create("Heat", "heat");
    const int abilitiesM = ui::create("Health & Abilities", "player_abilities");
    const int movementM = ui::create("Movement", "player_movement");
    const int storyM = ui::create("Jason & Lucia", "jason_lucia");
    for (int sub : {abilitiesM, movementM, storyM}) ui::get(sub).rememberAs = "player";
    ui::get(heatM).newIn = "0.11.0";  // NEW on the Heat link until it's opened
    ui::get(heatM).remember = false;  // a heat doesn't outlive the session: its switches never come back (Remember Options)
    const int criminalM = criminal::buildMenu();
    const int relationM = relation::buildMenu();
    ui::get(id)
        .toggle("God Mode", &S.god, "You can't be hurt or killed. Reapplied every half second, since game scripts "
                                    "reset it.",
                changed(&State::god))
        .action("Heal & Restore Vitals", "Full health and all six vitals (armour too, while you wear a vest).", [] { heal(); util::notify("Healed"); })
        .link("Wanted Level", wantedM, "Clear it, set it from 0 to 6 stars, lock it, Never Wanted, the police ignoring you, or "
              "clear the heat.")
        .val(wantedText)
        .link("Health & Abilities", abilitiesM, "Fast health regeneration, armour, No Ragdoll, unlimited stamina and "
              "Focus, invisibility, and being ignored.")
        .link("Movement", movementM, "Noclip, Run Speed up to 5x, Super Jump up to 50 m, and Freeze Player.")
        .action("Full Recovery", "Refills health and armour to max and clears any wanted level in one click.", [] {
            Ped p = game::me();
            if (!game::exists(p)) return;
            ENTITY::SET_ENTITY_HEALTH(p, ENTITY::GET_ENTITY_MAX_HEALTH(p, FALSE), Entity{}, FALSE, FALSE);
            PLAYER::CLEAR_PLAYER_WANTED_LEVEL(p);
            util::notify("Health, armour and wanted level recovered");
        })
        .link("Wardrobe", wardrobeM, "Your clothes, hair, tattoos and accessories from the game's whole catalog, "
              "plus Jason's and Lucia's Body Shape.")
        .link("Model Changer", modelChangerM, "Become any ped: story characters, police, gangs, animals; the person you face; "
              "your Saved NPCs and looks.")
        .link("Animations", animsM, "Every scenario animation (dance, smoke, sit, lean, workout...), on you or the "
              "peds around you.")
        .link("Cash & Bank", cashM, "Your wallet and your BuckMe bank balance: see them, add to them, set the wallet.")
        .link("Jason & Lucia", storyM, "Criminal Profile, training levels, relationship, and bringing the other "
              "character to you.");
    // ---- Health & Abilities ----
    ui::get(abilitiesM)
        .toggle("Fast Health Regeneration", &S.regen, "Your health refills fast on its own: from empty to full in "
                "about 13 s, starting 1.5 s after the last hit.")
        .markNew("0.11.0")
        .action("Armour Vest", "Gives you armour and fills it, whoever you play. Already armoured: tops it up.", [] { armourVest(); })
        .markNew("0.11.0")
        .info("Armour", "Your armour now, and the most it holds: \"none\" without armour.", armourText)
        .markNew("0.11.0")
        .toggle("No Ragdoll", &S.noRagdoll, "You don't fall over when hit, explosions included.", changed(&State::noRagdoll))
        .toggle("No Vehicle Ejection", &S.noVehicleEjection,
                "Stay on motorcycles and bicycles in a crash. You can still get off normally.",
                changed(&State::noVehicleEjection))
        .markNew("0.12.1");
    if (!ejectionSupported()) ui::get(abilitiesM).na();
    ui::get(abilitiesM)
        .toggle("Unlimited Stamina", &S.stamina, "Sprint forever.")
        .toggle("Unlimited Focus", &S.focus, "The Focus (aim slow motion) meter never runs out. Works once the story "
                "unlocks Focus for your character.")
        .action("Refill Focus", "Fills the Focus meter now. The value is the meter as the game counts it (13 is full "
                "at Focus level 1).", [] {
            util::notify(refillFocus() ? "Focus refilled" : "No Focus to refill: this character's Focus is off");
        })
        .val(focusText)
        .toggle("Invisible", &S.invisible, "Hides your character.", changed(&State::invisible))
        .toggle("Everyone Ignores You", &S.everyoneIgnore, "No ped reacts to you.", changed(&State::everyoneIgnore));
    // ---- Movement ----
    noclip::toggleRow(ui::get(movementM));
    ui::get(movementM)
        .real("Run Speed", &S.runSpeed, 1.0f, 5.0f, 0.25f, "%.2fx", "How fast you move on foot, up to 5x (2x is a "
                                                                    "fast sprint, 5x keeps up with traffic). Jumps "
                                                                    "keep your speed but don't add to it.",
              [] { if (std::fabs(S.runSpeed - 1.f) <= 0.001f) PED::SET_PED_MOVE_RATE_OVERRIDE(game::me(), 1.0f); })
        .toggle("Super Jump", &S.superJump, "Jump to the height set below and keep your run. You can't be hurt by "
                "the jump or the landing.", changed(&State::superJump))
        .markNew("0.11.0")
        .real("Jump Height", &S.jumpHeight, 2.0f, 50.0f, 1.0f, "%.0f m", "How high a super jump goes, in metres (a "
              "normal jump is under 1 m, 10 m clears a house). Above 20 m the game cuts the top off.")
        .markNew("0.11.0")
        .toggle("Jump Forward (45\xC2\xB0)", &S.jumpForward, "Super jumps go forward at 45° the way you're moving, "
                "landing about four times the jump height away.")
        .markNew("0.11.0")
        .toggle("Explosive Landing", &S.explosiveLanding, "Super jump landings explode at your feet, bigger the "
                "higher you jump. You're safe; what's around you isn't.")
        .markNew("0.12.1")
        .toggle("Freeze Player", &S.freeze, "Locks your character in place.", changed(&State::freeze))
        .noSave();  // never frozen by itself at a game start (Remember Options)
    // ---- Jason & Lucia ----
    const int trainingM = trainingMenu::buildMenu();
    ui::get(storyM)
        .link("Criminal Profile", criminalM, "Jason's and Lucia's criminal profile, from Professional to "
              "Irredeemable: set it, fine-tune it, or lock it.")
        .link("Training Levels", trainingM, "Adjust strength, cardio, focus and progress for each character.")
        .markNew("0.12.0")
        .link("Relationship", relationM, "Jason and Lucia's relationship, 0 to 100: see it, set it past what the "
              "story allows, or lock it.")
        .val([] {
            static double s_next = 0;
            static std::string s_text;
            const double t = util::now();
            if (t >= s_next) {
                s_next = t + 1.0;
                const float v = relation::current();
                s_text = v >= 0.f && v <= 100.f ? util::fmt("%.0f", v) : std::string();
            }
            return s_text;
        })
        .action("Bring Other Protagonist", "Moves the other story character in front of you.", [] {
            Ped o = PLAYER::VI_GET_SECONDARY_PLAYER_PED();
            if (!game::exists(o)) return util::notify("The other character is not available");
            game::teleport(o, game::offset(game::me(), 0, 2.5f, 0));
            util::notify("Brought the other character");
        })
        // a player Match Body swapped and who saved then loaded as the other lead and had nothing that swapped back
        // (Bring Other Protagonist only moves them, and Lucia counts as "your own character" for Restore).
        .action("Swap Character", "Swap to the other character where you stand, like the game's own swap. A save "
                "keeps whoever you play, so swap back first if needed.",
                [] { swapCharacter(); })
        .val([] {
            const int l = game::lead();
            return l < 0 ? std::string("-") : i18n::tr(l ? "to Lucia" : "to Jason");
        })
        .markNew("0.12.0");
    // ---- Cash & Bank page ----
    ui::get(wantedM)
        .info("Wanted Level", "Your wanted level now.", wantedText)
        .toggle("Never Wanted", &S.neverWanted, "Keeps your wanted level at zero and the cap at 0 stars. Wins over Lock Wanted Level.",
                changed(&State::neverWanted))
        .toggle("Police Ignore You", &S.policeIgnore, "Police won't react to you.", changed(&State::policeIgnore))
        .rememberUnder("player")  // on the Player page before 0.11.0: its remembered value comes back here
        .action("Clear Wanted Level", "Clears your wanted level and the heat after it, so the police don't come "
                "back. Also puts the 5-star cap back after 6 stars.", clearWanted)
        .integer("Stars", &S.wanted, 0, 6, 1, "%d", "Pick a level, then Set Wanted Level. 6 is the sixth star, above "
                 "the game's usual cap.")
        .action("Set Wanted Level", "Clears, then raises your wanted level to the stars above.", [] {
            if (S.neverWanted) return util::notify("Never Wanted is on: turn it off first");
            setWanted(S.wanted);
            if (g_lockWanted) g_lockedWanted = S.wanted;
            util::notify(S.wanted == 1 ? "Wanted level %d star" : "Wanted level %d stars", S.wanted);  // the game applies it a moment later
        })
        .toggle("Lock Wanted Level", &g_lockWanted, "Keeps your wanted level where it is: stars you'd gain or lose "
                "are set back within a second. Never Wanted overrides it.", [] {
            if (!g_lockWanted) return;
            g_lockedWanted = PLAYER::GET_PLAYER_WANTED_LEVEL(game::me());
            util::notify("Wanted level locked on %d", g_lockedWanted);
        })
        .link("Heat", heatM, "The police search after a chase and what they know about you: clear it, or turn off "
              "the clothing, appearance and vehicle icons.")
        .val(heat::levelText);
    ui::get(heatM)
        .info("Heat Level", "The red heat stars KastCity found. \"-\": no heat (or not looked for yet); \"...\": "
              "still looking.", heat::levelText)
        .action("Clear Heat", "Ends the police search after a chase at once. The first time takes a few seconds "
                "while KastCity finds the police records.",
                [] { heat::clearHeat(); })
        .action("Clear Identification", "The police forget your clothing, appearance and vehicle while the search "
                "goes on. The weapon icon still shows while you're armed.", [] { heat::clearIdentification(); })
        .toggle("Clothing Icon", heat::outfitIcon(), "Off: the police forget your clothes and the icon goes. On: "
                "they remember again. This heat only.", [] { heat::iconsChanged(); })
        .toggle("Appearance Icon", heat::faceIcon(), "Off: the police forget your hair, face, hat and glasses and "
                "the icon goes. On: they remember again. This heat only.", [] { heat::iconsChanged(); })
        .toggle("Vehicle Icon", heat::carIcon(), "Off: the police forget the vehicle they saw you in and the icon "
                "goes. On: they remember again. This heat only.", [] { heat::iconsChanged(); });
    ui::get(cashM)
        .info("Cash", "Your character's cash as the game reports it, updated twice a second. Add Cash and Set Cash "
              "below change it.", cashText)
        .list("Cash Amount", &g_cashIdx, cashLabels(), "The amount Add Cash adds or Set Cash sets. Pocket cash caps "
                                                       "at $20,000; above that, shops refuse your purchases.");
    {
        std::string why;
        const bool ok = wallet::supported(&why);
        const char* tail = "The game's own cash display updates after your next purchase or when you open a shop. "
                           "Pocket cash caps at $20,000. Build 1.0.2.1 only.";
        const bool pays = ok && wallet::creditSupported();
        ui::get(cashM)
            .action("Add Cash", !ok ? util::fmt("Not available: %s.", i18n::tr(why).c_str())
                                    : pays ? i18n::tr("Pays the Cash Amount to your character the way the game pays "
                                                      "you. Works from $0, and for any ped with a wallet.") + " " + i18n::tr(tail)
                                           : i18n::tr("Adds the Cash Amount to your wallet (it needs at least $1 in it first).") + " " + i18n::tr(tail),
                    [] { addCash(); });
        if (ok) ui::get(cashM).exp(); else ui::get(cashM).na();
        ui::get(cashM)
            .action("Set Cash", ok ? i18n::tr("Sets your wallet to exactly the Cash Amount. An empty wallet ($0) "
                                              "can't be set: use Add Cash first.") + " " + i18n::tr(tail) : util::fmt("Not available: %s.", i18n::tr(why).c_str()), [] { cashChange(true); });
        if (ok) ui::get(cashM).exp(); else ui::get(cashM).na();
        ui::get(cashM).toggle("Lock Cash", &g_lockCash, "Keeps your wallet at what it holds now: money spent comes "
                              "back, money picked up goes. Add Cash and Set Cash change the amount kept.", [] {
            if (!g_lockCash) return;
            g_lockedCash = walletNow();
            if (g_lockedCash < 1) { g_lockCash = false; return util::notify("Cash can't be locked now (it can't be read, or it's empty: Add Cash first)"); }
            util::notify("Cash locked on %s", money(g_lockedCash).c_str());
        });
        if (ok) ui::get(cashM).exp(); else ui::get(cashM).na();
        // are N/A rather than writing the number, which the game wouldn't let you spend and which blocks the bank until a reload.
        std::string buckWhy;
        const bool buckOk = wallet::bankCreditSupported(&buckWhy);
        const char* buckTail = "Booked as a deposit, so you can spend it, withdraw it and move it to savings. Bank "
                               "screens update when you open them. Build 1.0.2.1 only.";
        ui::get(cashM)
            .info("BuckMe", "Your bank balance as the game counts it (BuckMe plus savings), updated every second.", buckText).exp()
            .list("BuckMe Amount", &g_buckIdx, buckLabels(), "The amount Add BuckMe adds to your BuckMe balance.").exp()
            .action("Add BuckMe", buckOk ? i18n::tr("Pays the BuckMe Amount into your story character's BuckMe account.") + " " + i18n::tr(buckTail)
                                         : util::fmt("Not available: %s.", i18n::tr(buckWhy).c_str()), [] { buckChange(false); });
        if (buckOk) ui::get(cashM).exp(); else ui::get(cashM).na();
        ui::get(cashM).toggle("Lock BuckMe", &g_lockBuck, "Keeps your BuckMe balance from going down: what you spend "
                              "is put back. Money you earn stays.", [] {
            if (!g_lockBuck) return;
            g_lockedBuck = buckNow();
            if (g_lockedBuck < 0) { g_lockBuck = false; return util::notify("BuckMe can't be locked now (it can't be read)"); }
            util::notify("BuckMe locked on %s", money(g_lockedBuck).c_str());
        });
        if (buckOk) ui::get(cashM).exp(); else ui::get(cashM).na();
        ui::get(cashM)
            .action("Set BuckMe", buckOk ? i18n::tr("Raises your BuckMe balance to the BuckMe Amount. It never "
                                                    "lowers it.") + " " + i18n::tr(buckTail)
                                         : util::fmt("Not available: %s.", i18n::tr(buckWhy).c_str()), [] { buckChange(true); });
        if (buckOk) ui::get(cashM).exp(); else ui::get(cashM).na();
    }
    return id;
}

void tick(double now) {
    Ped p = game::me();
    if (S.noVehicleEjection && ejectionSupported()) protectRider(p.valid() && ridingBike(p) ? p : Ped{});
    if (!p.valid()) return;
    wantedLockTick(p, now);
    moneyLockTick(now);
    S.runSpeed = std::max(1.0f, std::min(5.0f, S.runSpeed));
    const float dt = g_lastTick > 0 ? float(now - g_lastTick) : 0.f;
    g_lastTick = now;
    if (std::fabs(S.runSpeed - 1.f) > 0.001f) runBoost(p, S.runSpeed, dt);
    S.jumpHeight = std::max(2.0f, std::min(50.0f, S.jumpHeight));
    if (S.superJump) superJump(p, S.jumpHeight, dt);
    else if (g_jump.active) jumpEnd();
    if (S.neverWanted) {
        PLAYER::CLEAR_PLAYER_WANTED_LEVEL(p);
        PLAYER::_SET_DISABLE_PLAYER_WANTED_LEVEL(p, TRUE);
    }
    if (S.noRagdoll) {
        if (p != g_heldPed) {  // switched character or became another ped: the one left behind can fall again
            if (g_heldPed.valid() && game::exists(g_heldPed)) letGo(g_heldPed);
            g_heldPed = p;
            resetFallTrack();
        }
        holdUp(p);  // every frame: see holdUp
        recoverStuckFall(p, now);
    }
    if (S.regen) regenTick(p, now);
    vestTick(p, now);
    if (S.focus && now >= g_nextFocus) {  // a quarter second: Focus drains while you aim, a capped charge keeps it topped up
        g_nextFocus = now + 0.25;
        if (focusOn(p)) PLAYER::VI_CHARGE_SPECIAL_ABILITY(p, kFocusSlot, kFocusCharge, TRUE, FALSE);
    }
    if (now < g_nextSlow) return;
    g_nextSlow = now + 0.5;
    if (S.god) { ENTITY::SET_ENTITY_INVINCIBLE(p, TRUE); ENTITY::SET_ENTITY_CAN_BE_DAMAGED(p, FALSE); }
    if (S.invisible) ENTITY::SET_ENTITY_VISIBLE(p, FALSE);
    if (S.freeze) ENTITY::FREEZE_ENTITY_POSITION(p, TRUE);
    if (S.policeIgnore) setIgnore(kPoliceIgnore, p, true);
    if (S.everyoneIgnore) setIgnore(kEveryoneIgnore, p, true);
    if (S.everyoneIgnore || S.policeIgnore) stopFights(p, !S.everyoneIgnore);
    if (S.neverWanted) PLAYER::SET_MAX_WANTED_LEVEL(0);
    if (S.stamina) PED::_RESTORE_PED_STAMINA(p, 100.f);
}

}  // namespace player

// === KastCity Unit: asplayer ===
namespace asplayer {
namespace {

bool g_enabled = true;
bool g_copyFlags = false;

struct BorrowedOwn {
    Ped ped;
    uint32_t group = 0;
    uint32_t home = 0;
    int maxHealth = 0;
    int health = 0;
};
std::vector<BorrowedOwn> g_own;

}  // namespace

Snapshot capture(const Ped& you) {
    Snapshot s;
    if (!game::exists(you)) return s;
    s.valid = true;
    s.from = you;
    s.group = PED::GET_PED_RELATIONSHIP_GROUP_HASH(you);
    s.home = PED::GET_PED_RELATIONSHIP_GROUP_DEFAULT_HASH(you);
    s.maxHealth = ENTITY::GET_ENTITY_MAX_HEALTH(you, FALSE);
    s.health = ENTITY::GET_ENTITY_HEALTH(you);
    s.weapons = weapons::carriedList(you);
    return s;
}

void keepOwn(const Ped& p) {
    if (!game::exists(p)) return;
    for (const BorrowedOwn& o : g_own) {
        if (o.ped == p) return;
    }
    BorrowedOwn o;
    o.ped = p;
    o.group = PED::GET_PED_RELATIONSHIP_GROUP_HASH(p);
    o.home = PED::GET_PED_RELATIONSHIP_GROUP_DEFAULT_HASH(p);
    o.maxHealth = ENTITY::GET_ENTITY_MAX_HEALTH(p, FALSE);
    o.health = ENTITY::GET_ENTITY_HEALTH(p);
    g_own.push_back(std::move(o));
}

void apply(const Ped& np, const Snapshot& s, bool borrowed, bool animal) {
    if (!g_enabled || !s.valid || !game::exists(np)) return;
    if (s.group) PED::SET_PED_RELATIONSHIP_GROUP_HASH(np, s.group);
    if (s.home) PED::SET_PED_RELATIONSHIP_GROUP_DEFAULT_HASH(np, s.home);
    if (s.maxHealth > 0) {
        ENTITY::SET_ENTITY_MAX_HEALTH(np, s.maxHealth);
        ENTITY::SET_ENTITY_HEALTH(np, s.health > 0 ? s.health : s.maxHealth, np, FALSE, FALSE);
    }
    if (!animal && !borrowed) {
        for (uint32_t w : s.weapons) {
            if (w) weapons::giveTo(np, w);
        }
    }
    (void)g_copyFlags;
}

void release(const Ped& p) {
    for (size_t i = 0; i < g_own.size(); ++i) {
        if (g_own[i].ped == p) {
            if (game::exists(p)) {
                if (g_own[i].group) PED::SET_PED_RELATIONSHIP_GROUP_HASH(p, g_own[i].group);
                if (g_own[i].home) PED::SET_PED_RELATIONSHIP_GROUP_DEFAULT_HASH(p, g_own[i].home);
                if (g_own[i].maxHealth > 0) {
                    ENTITY::SET_ENTITY_MAX_HEALTH(p, g_own[i].maxHealth);
                    ENTITY::SET_ENTITY_HEALTH(p, g_own[i].health > 0 ? g_own[i].health : g_own[i].maxHealth, p, FALSE, FALSE);
                }
            }
            g_own.erase(g_own.begin() + long(i));
            return;
        }
    }
}

std::string compare() {
    Ped p = game::me();
    if (!game::exists(p)) return "No active player ped";
    return util::fmt("Group 0x%08X | HP %d/%d | Weapons %zu",
                     PED::GET_PED_RELATIONSHIP_GROUP_HASH(p),
                     ENTITY::GET_ENTITY_HEALTH(p),
                     ENTITY::GET_ENTITY_MAX_HEALTH(p, FALSE),
                     weapons::carriedList(p).size());
}

bool* enabled() { return &g_enabled; }
bool* copyFlags() { return &g_copyFlags; }

}  // namespace asplayer

// === KastCity Unit: criminal ===
namespace criminal {
namespace {
constexpr uint64_t kGetScore = 0xDBC5FD94E329B1B7ull;
constexpr uint64_t kSetScore = 0x4FA3A918D3A62600ull;
constexpr uint64_t kGetProfile = 0x6FD083FFCF8D1155ull;
constexpr uint64_t kGetCondition = 0x8E7E5529D775CC9Full;
constexpr uint64_t kSetCondition = 0xB99BA0E3611EFFBBull;

constexpr uint32_t kKey[2] = {0x257E5BACu, 0x2FE5AF54u};  // joaat("jason"), joaat("lucia")
const char* const kWho[2] = {"Jason", "Lucia"};
// The menu's order, best first; Irredeemable (last) is the condition, not a score.
const char* const kNames[5] = {"Professional", "Hardened", "Violent", "Psycho", "Irredeemable"};
constexpr float kScoreOf[4] = {0.f, -26.f, -56.f, -85.f};
constexpr int kProfileValue[4] = {7, 5, 4, 2};
constexpr int kIrredeemable = 4;          // its place in kNames
constexpr int kIrredeemableCondition = 3;
constexpr float kMinScore = -100.f, kMaxScore = 10.f;
constexpr double kLockEvery = 1.0;

struct Character {
    int pick = 0;          // the Profile list's position (Enter applies it)
    float score = 0;       // the Score row
    bool lock = false;
    float lockScore = 0;   // what Lock keeps
    int lockCondition = 0;
};
Character g[2];
double g_nextLock = 0;

float clampScore(float v) { return v < kMinScore ? kMinScore : v > kMaxScore ? kMaxScore : v; }
float score(int who) { return vh::invoke<float>(kGetScore, kKey[who]); }
int condition(int who) { return vh::invoke<int>(kGetCondition, kKey[who]); }
void setScore(int who, float v) { vh::invoke<void>(kSetScore, kKey[who], clampScore(v)); }
void setCondition(int who, int c) { vh::invoke<void>(kSetCondition, kKey[who], c); }
std::string nameOf(int index) { return i18n::tr(kNames[index]); }
std::string whoName(int who) { return i18n::tr(kWho[who]); }  // shown: translated (Jason -> 杰森); the log keeps English

// The profile as the menu lists it (0-4): from the game's own profile, else from the score's band.
int pickOf(int who) {
    if (condition(who) == kIrredeemableCondition) return kIrredeemable;
    const int v = vh::invoke<int>(kGetProfile, kKey[who]);
    for (int i = 0; i < 4; ++i)
        if (kProfileValue[i] == v) return i;
    const float s = score(who);
    return s > -11.f ? 0 : s > -41.f ? 1 : s > -71.f ? 2 : 3;
}

// Lock keeps what the character has now (after a change from here, that change).
void relock(int who) {
    if (!g[who].lock) return;
    g[who].lockScore = score(who);
    g[who].lockCondition = condition(who);
}

void applyProfile(int who, int index) {
    if (!supported()) return util::notify("Criminal Profile needs natives this game build doesn't have");
    if (index == kIrredeemable) {
        setCondition(who, kIrredeemableCondition);
    } else {
        if (condition(who) != 0) setCondition(who, 0);  // Irredeemable (or a cracked Psycho) first goes
        setScore(who, kScoreOf[index]);
    }
    relock(who);
    const int now = pickOf(who);
    g[who].score = score(who);
    util::log("criminal: %s -> %s: reads %s, score %.1f, condition %d", kWho[who], kNames[index], kNames[now], g[who].score, condition(who));
    if (now == index) util::notify("%s is now %s", whoName(who).c_str(), nameOf(index).c_str());
    else util::notify("%s's profile didn't change (the game reports %s)", whoName(who).c_str(), nameOf(now).c_str());
}

void applyScore(int who) {
    if (!supported()) return;
    if (condition(who) == kIrredeemableCondition) setCondition(who, 0);  // a score is a profile: Irredeemable goes
    setScore(who, g[who].score);
    relock(who);
    g[who].pick = pickOf(who);
}

std::string nowText(int who) {
    static double next[2] = {0, 0};
    static std::string text[2];
    const double t = util::now();
    if (t < next[who]) return text[who];
    next[who] = t + 0.5;
    if (!supported()) return text[who] = "";
    const float s = score(who);
    if (!std::isfinite(s)) return text[who] = "?";
    return text[who] = util::fmt("%s (%.0f)", nameOf(pickOf(who)).c_str(), s);
}
}  // namespace

bool supported() {
    static const bool ok = game::nativeOk(kGetScore) && game::nativeOk(kSetScore) && game::nativeOk(kGetProfile) &&
                           game::nativeOk(kGetCondition) && game::nativeOk(kSetCondition);
    return ok;
}

std::string current(int who) { return who == 0 || who == 1 ? nowText(who) : std::string(); }

void tick(double now) {
    if (now < g_nextLock || (!g[0].lock && !g[1].lock)) return;
    g_nextLock = now + kLockEvery;
    if (!supported()) return;
    // Lock: the game moves the score as you play (violence toward Psycho, clean jobs toward Professional), and its own
    // scripts can set the condition; a locked character is put back within a second when either moves.
    for (int who = 0; who < 2; ++who) {
        if (!g[who].lock) continue;
        const int c = condition(who);
        if (c != g[who].lockCondition) {
            util::log("criminal: %s's condition went %d while locked: back to %d", kWho[who], c, g[who].lockCondition);
            setCondition(who, g[who].lockCondition);
        }
        const float s = score(who);
        if (std::isfinite(s) && std::fabs(s - g[who].lockScore) >= 0.5f) {
            util::log("criminal: %s's score went %.1f while locked: back to %.1f", kWho[who], s, g[who].lockScore);
            setScore(who, g[who].lockScore);
        }
    }
}

int buildMenu() {
    const int id = ui::create("Criminal Profile", "criminal_profile");
    ui::get(id).rebuild = [](ui::Menu& m) {
        const bool ok = supported();
        const std::vector<std::string> names(std::begin(kNames), std::end(kNames));
        for (int who = 0; who < 2; ++who) {
            if (ok) {  // the rows start on what the game has now
                g[who].pick = pickOf(who);
                const float s = score(who);
                if (std::isfinite(s)) g[who].score = clampScore(std::round(s));
            }
            const std::string wn = whoName(who);
            const char* w = wn.c_str();
            m.info(util::fmt(i18n::tr("%s Now").c_str(), w), i18n::tr("This character's profile right now and its "
                   "score (-100 Psycho to +10 Professional)."), [who] { return nowText(who); });
            if (!ok) m.na();
            m.list(util::fmt(i18n::tr("%s's Profile").c_str(), w), &g[who].pick, names,
                   util::fmt(i18n::tr("Pick a profile and press Enter: %s gets it at once, in the pause menu too. "
                             "Irredeemable is set the same way, and picking another removes it.").c_str(), w))
                .noWrap()
                .onEnter([who] { applyProfile(who, g[who].pick); })
                .noSave();  // the game's own progress: never set back at a start (Remember Options)
            if (!ok) m.na();
            m.real(util::fmt(i18n::tr("%s's Score").c_str(), w), &g[who].score, kMinScore, kMaxScore, 1.f, "%.0f",
                   i18n::tr("The exact score: above -11 Professional, -41 to -11 Hardened, -71 to -41 Violent, below "
                            "-71 Psycho."), [who] { applyScore(who); })
                .noSave();
            if (!ok) m.na();
            m.toggle(util::fmt(i18n::tr("Lock %s's Profile").c_str(), w), &g[who].lock,
                     util::fmt(i18n::tr("Keeps %s's profile and score where they are, undoing the game's changes "
                               "within a second. Off: it changes as you play.").c_str(), w),
                     [who] {
                         if (!g[who].lock) return;
                         if (!supported()) { g[who].lock = false; return; }
                         g[who].lockScore = score(who);
                         g[who].lockCondition = condition(who);
                         util::notify("%s's profile locked on %s", whoName(who).c_str(), nameOf(pickOf(who)).c_str());
                     })
                .saveAs(std::string("Lock ") + kWho[who] + "'s Profile");  // English, whatever the menu's language
            if (!ok) m.na();
        }
    };
    return id;
}

}  // namespace criminal

// === KastCity Unit: heat ===
namespace heat {
namespace {
constexpr uint32_t kTiers[6] = {0xDCE6E966u, 0xB846A9F9u, 0x79899614u, 0x622EEB4Eu, 0x5D81EFFBu, 0x9326A70Cu};
constexpr uint32_t kTierTag = 0x6B1418B5u;              // the dword after the tier
constexpr size_t kPairOff = 0xC0, kTierOff = 0xD0, kRecordSize = 0xD8;
constexpr size_t kFaceFrom = 0x10, kFaceTo = 0x30;      // hair, face, hat, glasses: the appearance icon
constexpr size_t kOutfitFrom = 0x30, kOutfitTo = 0x3C;  // shirt, trousers: the clothing icon
constexpr size_t kCarFrom = 0x70, kCarTo = 0x78;        // the vehicle model the police saw, and a hash after it
#if defined(_WIN32) && defined(_MSC_VER)
constexpr uintptr_t kScanFrom = 0x10000, kScanTo = 0x200000000ull;  // below 8 GB: where every record seen was
#else
constexpr uintptr_t kScanFrom = 0x10000, kScanTo = ~uintptr_t(0);    // simulator: its test memory, wherever it is
#endif
constexpr size_t kChunk = 0x10000;                      // searched in one guarded call
constexpr double kBudget = 0.004;                       // seconds of each frame the search may use
constexpr int kMaxRecords = 32, kMaxHits = 64;

bool isTier(uint32_t v) {
    for (uint32_t t : kTiers) if (t == v) return true;
    return false;
}
int tierOf(uint32_t v) {
    for (int i = 0; i < 6; ++i) if (kTiers[i] == v) return i + 1;
    return 0;
}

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
bool swap32(uintptr_t at, uint32_t want, uint32_t put) {  // writes put only if at still holds want (atomic)
    __try {
        return uint32_t(InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(at), LONG(put), LONG(want))) == want;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
// Offsets (8-byte steps) in [p, p + len) where a heat tier is followed by its tag; -1 if the memory faulted.
int scanChunk(uintptr_t p, size_t len, uint32_t* hits, int maxHits) {
    int n = 0;
    __try {
        const uint32_t* d = reinterpret_cast<const uint32_t*>(p);
        for (size_t i = 0; i + 1 < len / 4 && n < maxHits; i += 2)
            if (d[i + 1] == kTierTag && isTier(d[i])) hits[n++] = uint32_t(i * 4);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
    return n;
}
// The region holding at: its end, and whether it's writable private memory to search.
bool region(uintptr_t at, uintptr_t* end, bool* search) {
    MEMORY_BASIC_INFORMATION mi{};
    if (!VirtualQuery(reinterpret_cast<const void*>(at), &mi, sizeof mi)) return false;
    *end = reinterpret_cast<uintptr_t>(mi.BaseAddress) + mi.RegionSize;
    *search = mi.State == MEM_COMMIT && mi.Type == MEM_PRIVATE && (mi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE)) &&
              !(mi.Protect & (PAGE_GUARD | PAGE_NOACCESS));
    return *end > at;
}
#else
// Simulator: plain access, and only the memory a test hands in (setTestMemory) is searched.
std::vector<std::pair<uintptr_t, uintptr_t>> g_testMemory;
bool peek(uintptr_t src, void* dst, size_t n) { memcpy(dst, reinterpret_cast<const void*>(src), n); return true; }
bool swap32(uintptr_t at, uint32_t want, uint32_t put) {
    return __sync_bool_compare_and_swap(reinterpret_cast<volatile uint32_t*>(at), want, put);
}
int scanChunk(uintptr_t p, size_t len, uint32_t* hits, int maxHits) {
    int n = 0;
    const uint32_t* d = reinterpret_cast<const uint32_t*>(p);
    for (size_t i = 0; i + 1 < len / 4 && n < maxHits; i += 2)
        if (d[i + 1] == kTierTag && isTier(d[i])) hits[n++] = uint32_t(i * 4);
    return n;
}
bool region(uintptr_t at, uintptr_t* end, bool* search) {
    uintptr_t next = 0;
    for (auto& r : g_testMemory) {
        if (at >= r.first && at < r.second) { *end = r.second; *search = true; return true; }
        if (r.first > at && (!next || r.first < next)) next = r.first;
    }
    if (!next) return false;
    *end = next;
    *search = false;
    return true;
}
#endif

bool isRecord(uintptr_t r, uint32_t* tier = nullptr) {
    uint8_t b[kRecordSize];
    if (r < kScanFrom || !peek(r, b, sizeof b)) return false;
    uint32_t head[2], pair[2], t = 0, tag = 0;
    memcpy(head, b, 8);
    memcpy(pair, b + kPairOff, 8);
    memcpy(&t, b + kTierOff, 4);
    memcpy(&tag, b + kTierOff + 4, 4);
    if (head[1] != 1 || head[0] == 0 || head[0] > 255 || pair[1] == 0 || pair[1] > pair[0] || pair[0] > 255 ||
        tag != kTierTag || !isTier(t))
        return false;
    if (tier) *tier = t;
    return true;
}
int level(uintptr_t r) {
    uint32_t t = 0;
    return isRecord(r, &t) ? tierOf(t) : 0;
}

// The police records with a heat tier now, not in skip. Worker fiber: about kBudget of each frame.
int find(uintptr_t* out, int max) {
    const double t0 = util::now();
    double slice = t0;
    size_t searched = 0;
    int candidates = 0, n = 0;
    uint32_t hits[kMaxHits];
    uintptr_t at = kScanFrom, end = 0;
    bool search = false;
    while (at < kScanTo && n < max && region(at, &end, &search)) {
        for (uintptr_t p = search ? at : end; p < end && p < kScanTo && n < max; p += kChunk) {
            const size_t len = size_t(std::min<uintptr_t>(kChunk, end - p));
            const int h = scanChunk(p, len, hits, kMaxHits);
            searched += len;
            for (int k = 0; k < h && n < max; ++k) {
                ++candidates;
                if (p + hits[k] < kTierOff) continue;
                const uintptr_t r = p + hits[k] - kTierOff;
                if (isRecord(r) && std::find(out, out + n, r) == out + n) out[n++] = r;
            }
            if (util::now() - slice >= kBudget) {
                WAIT(0);
                slice = util::now();
            }
        }
        at = end;
    }
    util::log("heat: searched %zu MB in %.1f s: %d candidate(s), %d police record(s)", searched >> 20, util::now() - t0,
              candidates, n);
    return n;
}

// ---- the records found last, kept while they're still records with a heat tier ------------------------------------
// A part of the description hidden (an icon switched off) is saved per record, and written back when it's switched on.
struct Part {
    size_t from, to;
    uint32_t saved[8];
    bool hidden;
};
struct Rec {
    uintptr_t at;
    Part face{kFaceFrom, kFaceTo, {}, false}, outfit{kOutfitFrom, kOutfitTo, {}, false}, car{kCarFrom, kCarTo, {}, false};
};
std::vector<Rec> g_recs;
bool g_outfitIcon = true, g_faceIcon = true, g_carIcon = true;
bool g_busy = false, g_iconsPending = false;
double g_nextCheck = 0;

// Drops the records that are gone or cleared. When the heat has ended (records known, none left) and it isn't the
// player's own switch being applied, the icons are the game's again: every switch back on, for the next heat.
void forgetGone(bool heatEnded = true) {
    if (g_recs.empty()) return;
    g_recs.erase(std::remove_if(g_recs.begin(), g_recs.end(), [](const Rec& r) { return level(r.at) == 0; }), g_recs.end());
    if (g_recs.empty() && heatEnded) g_outfitIcon = g_faceIcon = g_carIcon = true;
}

void hide(uintptr_t r, Part& p) {
    if (p.hidden) return;
    uint32_t cur[8] = {};
    const size_t n = (p.to - p.from) / 4;
    if (!peek(r + p.from, cur, n * 4)) return;
    for (size_t k = 0; k < n; ++k) p.saved[k] = cur[k] && swap32(r + p.from + 4 * k, cur[k], 0) ? cur[k] : 0;
    p.hidden = true;
}

void show(uintptr_t r, Part& p) {
    if (!p.hidden) return;
    for (size_t k = 0; k < (p.to - p.from) / 4; ++k)
        if (p.saved[k]) swap32(r + p.from + 4 * k, 0, p.saved[k]);  // only where it's still erased
    p.hidden = false;
}

// Makes every known record match the switches. Each record is checked again first: one whose heat ended is dropped,
// never written (the game may have reused its memory).
void applyIcons() {
    forgetGone(false);
    for (Rec& r : g_recs) {
        if (!isRecord(r.at)) continue;
        if (g_faceIcon) show(r.at, r.face); else hide(r.at, r.face);
        if (g_outfitIcon) show(r.at, r.outfit); else hide(r.at, r.outfit);
        if (g_carIcon) show(r.at, r.car); else hide(r.at, r.car);
    }
}

const char* onOff(bool on) { return on ? "on" : "off"; }
void notifyIcons() {
    const int n = int(g_recs.size());
    util::notify(n == 1 ? "Clothing icon %s, appearance icon %s, vehicle icon %s (%d police record)"
                        : "Clothing icon %s, appearance icon %s, vehicle icon %s (%d police records)",
                 i18n::tr(onOff(g_outfitIcon)).c_str(), i18n::tr(onOff(g_faceIcon)).c_str(), i18n::tr(onOff(g_carIcon)).c_str(), n);
}

bool supported() {
    if (getGameVersion() == KASTCITY_GAME_BUILD) return true;
    util::notify("Heat: needs game build 1.0.2.1");
    return false;
}

bool start(const char* label, std::function<void()> fn) {
    if (g_busy) { util::notify("Heat: still looking for the police records, a moment"); return false; }
    g_busy = true;
    if (!jobs::post(label, [fn] {
            fn();
            g_busy = false;
            if (g_iconsPending) {  // a switch flipped during the search: applied now, to the records found
                g_iconsPending = false;
                applyIcons();
                if (!g_recs.empty()) notifyIcons();
            }
        })) {
        g_busy = false;
        return false;
    }
    return true;
}

// The switches to the records: at once when they're known, otherwise after a search.
void icons(const char* label) {
    if (!supported()) { g_outfitIcon = g_faceIcon = g_carIcon = true; return; }
    if (g_busy) { g_iconsPending = true; return; }  // applied when the search ends
    forgetGone(false);
    if (!g_recs.empty()) {
        applyIcons();
        notifyIcons();
        return;
    }
    start(label, [] {
        uintptr_t found[kMaxRecords];
        const int n = find(found, kMaxRecords);
        for (int i = 0; i < n; ++i) g_recs.push_back(Rec{found[i]});
        if (g_recs.empty()) {
            g_outfitIcon = g_faceIcon = g_carIcon = true;
            g_iconsPending = false;
            util::notify("No heat: the icons only show while the police are searching");
            return;
        }
        g_iconsPending = false;  // the switches as they are now, including any flipped during the search
        applyIcons();
        notifyIcons();
    });
}
}  // namespace

// Worker fiber: every record's heat level to 0, the known ones at once (the game ends the heat as soon as they're 0), then
// any others the search finds. How many were cleared; *top the highest heat level among them. -1: not game build 1.0.2.1.
int clearNow(int* top) {
    *top = 0;
    if (getGameVersion() != KASTCITY_GAME_BUILD) return -1;
    const bool wasBusy = g_busy;  // the UI fiber leaves the records alone while it's set (tick)
    g_busy = true;
    int cleared = 0;
    auto clear = [&](uintptr_t r) {
        uint32_t tier = 0;
        if (isRecord(r, &tier) && swap32(r + kTierOff, tier, 0)) { ++cleared; *top = std::max(*top, tierOf(tier)); }
    };
    for (const Rec& r : g_recs) clear(r.at);
    uintptr_t found[kMaxRecords];
    const int n = find(found, kMaxRecords);
    for (int i = 0; i < n; ++i) clear(found[i]);
    forgetGone();
    g_busy = wasBusy;
    util::log("heat: %d record(s) cleared (highest heat level %d)", cleared, *top);
    return cleared;
}

void clearHeat() {
    if (!supported()) return;
    start("Clearing the heat", [] {
        int top = 0;
        const int cleared = clearNow(&top);
        if (cleared) util::notify(cleared == 1 ? "Heat cleared (%d police record, heat level %d)" : "Heat cleared (%d police records, heat level %d)", cleared, top);
        else util::notify("No heat to clear");
    });
}

void clearIdentification() {
    g_outfitIcon = g_faceIcon = g_carIcon = false;
    icons("Clearing your identification");
}

std::string levelText() {
    if (g_busy) return "...";
    int h = 0;
    for (const Rec& r : g_recs) h = std::max(h, level(r.at));
    return h ? util::fmt("%d", h) : std::string("-");
}

bool* outfitIcon() { return &g_outfitIcon; }
bool* faceIcon() { return &g_faceIcon; }
bool* carIcon() { return &g_carIcon; }
void iconsChanged() { icons("Looking for the police records"); }

void tick(double now) {  // UI fiber: once a second, drops the records the game has ended
    if (now < g_nextCheck || g_busy || g_recs.empty()) return;
    g_nextCheck = now + 1.0;
    forgetGone();
}

#if !(defined(_WIN32) && defined(_MSC_VER))
void setTestMemory(const void* p, size_t n) {  // simulator only: the memory the search goes through
    g_testMemory.clear();
    if (p && n) g_testMemory.push_back({reinterpret_cast<uintptr_t>(p), reinterpret_cast<uintptr_t>(p) + n});
}
#endif

}  // namespace heat

// === KastCity Unit: wallet ===
namespace wallet {

const char* text(Result r) {
    switch (r) {
        case Result::Ok: return "ok";
        case Result::Unsupported: return "not available on this game build";
        case Result::NoPlayer: return "no player character right now";
        case Result::NotReady: return "the inventory isn't ready yet";
        case Result::NoCashItem: return "no cash item in your wallet (it's empty at $0): use Add Cash first, it works from $0";
        case Result::Invalid: return "that amount can't be applied (it has to leave at least $1)";
        case Result::AtLimit: return "already full (the wallet holds at most $20,000)";
        case Result::Faulted: return "the game code faulted; cash editing is off until you restart";
        case Result::NoOwnWallet: return "this character has no wallet of its own";
        case Result::Refused: return "the game didn't take the payment";
        case Result::Unconfirmed: return "the game took the payment, but the balance didn't go up in time";
        case Result::AccountFull: return "the account is full for now (the game's limit for it grows with the story)";
        case Result::WouldLower: return "BuckMe only goes up from here: the game takes money out of it when you spend or transfer it";
    }
    return "?";
}

#if defined(_WIN32) && defined(_MSC_VER)
namespace {
constexpr uint32_t kImageSize = 0x0B06D000u;
constexpr uint32_t kMoneyItem = 0x7C407083u;      // joaat("currency_cash"): the item's type
constexpr uint32_t kBucketHash[3] = {0x96F2DE61u, 0x545AA73Au, 0xA1768710u};  // wallet, bank, stash (VISE's PATHSET_PLAYER_CURRENCY[_BANK|_STASH])
constexpr uint64_t kQtyOff = 0x18, kDefOff = 0x38, kDefHashOff = 0x08;  // item: int64 quantity, -> definition, whose +8 is the type
constexpr uint64_t kInfoRva = 0x0AB56E38;         // the local player's physical entity; +0x9C is its ped handle
constexpr uint64_t kPedHandleOff = 0x9C;
constexpr uint64_t kEntityFromHandleRva = 0x050AB0D0;  // entity* (uint32 handle)
constexpr uint64_t kBankRva = 0x00B7C910, kStashRva = 0x00B7C990, kCashRva = 0x00B7C9E0, kTotalRva = 0x00B7CA30;  // int64 ()
constexpr uint64_t kReadyRva = 0x00129270;        // uint32 (uint32 ped[+0x0C], uint64 ped[+0x10]): the inventory is usable
constexpr uint64_t kCurrencyDefRva = 0x03338D40;  // void* (uint32 currency hash)
constexpr uint64_t kForEachRva = 0x02EB7360;      // void (ped, currency definition, callback*)
constexpr uint64_t kItemLookupRva = 0x02EB6CA0;   // item* (items, uint16 count, uint32 type, uint32 variant)
constexpr uint64_t kCopy16Rva = 0x008D04C0, kNoopRva = 0x00004380;  // the game's in-place callback copy / destroy
constexpr uint64_t kHudRva = 0x00B7CA60;          // void (int64 total, cash, stash, bank): the HUD's "wallet updated"
constexpr int64_t kMaxCash = 2000000000LL;        // clear of any 32-bit arithmetic on the HUD side

struct Sig { uint32_t rva; uint8_t b[12]; };
const Sig kSigs[] = {
    {uint32_t(kHudRva), {0x48, 0x83, 0xEC, 0x48, 0x48, 0x8D, 0x44, 0x24, 0x40, 0x4C, 0x8D, 0x5C}},
    {uint32_t(kBankRva), {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0x1D, 0xA5, 0xFD, 0x09, 0x48}},
    {uint32_t(kStashRva), {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0x9D, 0xA4, 0xFD, 0x09, 0x48}},
    {uint32_t(kCashRva), {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0x4D, 0xA4, 0xFD, 0x09, 0x48}},
    {uint32_t(kTotalRva), {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0xFD, 0xA3, 0xFD, 0x09, 0x48}},
    {uint32_t(kReadyRva), {0x48, 0x89, 0xD0, 0x48, 0x85, 0xD2, 0x74, 0x0A, 0x89, 0xCA, 0x48, 0x89}},
    {uint32_t(kCurrencyDefRva), {0x56, 0x48, 0x8B, 0x05, 0x58, 0xE8, 0x87, 0x07, 0x48, 0x85, 0xC0, 0x74}},
    {uint32_t(kForEachRva), {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0xF8, 0x00, 0x00, 0x00}},
    {uint32_t(kItemLookupRva), {0x56, 0x57, 0x66, 0x85, 0xD2, 0x74, 0x6D, 0x0F, 0xB7, 0xD2, 0xC1, 0xE2}},
    {uint32_t(kCopy16Rva), {0x48, 0x85, 0xC9, 0x74, 0x08, 0xC5, 0xF8, 0x10, 0x02, 0xC5, 0xF8, 0x11}},
    {uint32_t(kNoopRva), {0xC3, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC}},
    {uint32_t(kEntityFromHandleRva), {0x48, 0x83, 0xEC, 0x28, 0xE8, 0x17, 0x00, 0x00, 0x00, 0x48, 0x85, 0xC0}},
};

// inventory through its transaction query; the game creates the cash item when there is none) is worldsmith's (worldsmithh
// code is KastCity's own. Checked separately from the wallet above: off on its own if any of these bytes differ.
constexpr uint64_t kPedEntityRva = 0x0526E340;      // entity* (const 16-byte ped reference*)
constexpr uint64_t kInventoryCashRva = 0x00B7CA10;  // int64 (inventory*): the cash it holds, 0 without a cash item
constexpr uint64_t kPayRva = 0x011FC930;            // void (query*, uint32* transaction, uint32 item, int64 amount, uint32 reason, const uint8* flags)
constexpr uint64_t kNoTransactionRva = 0x0AB3CD80;  // uint32: the transaction id the game uses for "none"
constexpr uint64_t kQueryOff = 0x198;               // inventory -> its transaction query
constexpr uint32_t kPayReason = 0xBC9403C8u;        // the reason the game files a cash credit under
const Sig kPaySigs[] = {
    {uint32_t(kPedEntityRva), {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, 0x86, 0x8F, 0x1C, 0xFB, 0x48, 0x85}},
    {uint32_t(kInventoryCashRva), {0x48, 0x85, 0xC9, 0x74, 0x10, 0xBA, 0x83, 0x70, 0x40, 0x7C, 0x41, 0xB8}},
    {uint32_t(kPayRva), {0x4D, 0x85, 0xC9, 0x0F, 0x8F, 0xA7, 0x7E, 0xCC, 0x01, 0x8B, 0x05, 0x41}},
};
using PedEntityFn = uint64_t(__fastcall*)(const Ped* ref);
using InventoryCashFn = int64_t(__fastcall*)(uint64_t inventory);
using PayFn = void(__fastcall*)(uint64_t query, uint32_t* transaction, uint32_t item, int64_t amount, uint32_t reason, const uint8_t* flags);

// the steps it takes itself (0x02EC47E0), with the bank's currency definition given to the slot search, so the game books the
// money as a deposit: it can be spent, withdrawn and moved to family savings. Writing the account's number instead (what Add
// bank transaction until a reload (KastCity-VN's notes, 2026-12-09), and since the account limit rose with the story the
// transaction's fourth argument, a zeroed change buffer, the slot list checked). Checked separately, like the block above.
constexpr uint64_t kNewTransactionRva = 0x02EC2410;  // tx* (query*, uint32 reason, uint8 flags)
constexpr uint64_t kFindSlotsRva = 0x008F8C70;       // uint8 (query*, uint32 item, int64 amount, SlotList*, definition*, null): each slot and what fits in it
constexpr uint64_t kMakeChangeRva = 0x02EBA520;      // void (out change, uint32 item, int64 amount, slot*, uint32 slot id, uint8, uint32 reason, const uint8 id[16], uint64, uint8)
constexpr uint64_t kAddChangeRva = 0x015A4F20;       // void (tx*, change*, uint8 flags)
constexpr uint64_t kFreeChangeRva = 0x00BFE920;      // void (change*)
constexpr uint64_t kCommitRva = 0x00DAABA0;          // void (query*, uint32* transaction, tx**): the game owns the tx from here
constexpr uint64_t kFreeRva = 0x04D9C130;            // void (void*)
constexpr uint64_t kNoItemIdRva = 0x0ABB6900;        // 16 bytes: the instance id the game uses for "a new one"
constexpr uint64_t kTxChangesOff = 0x16C;            // tx -> uint32 how many changes it holds
const Sig kBankPaySigs[] = {
    {uint32_t(kNewTransactionRva), {0x48, 0x83, 0xEC, 0x28, 0x89, 0xD0, 0x48, 0x8D, 0x54, 0x24, 0x27, 0x44}},
    {uint32_t(kFindSlotsRva), {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81}},
    {uint32_t(kMakeChangeRva), {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0x48}},
    {uint32_t(kAddChangeRva), {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0x18, 0x02, 0x00, 0x00}},
    {uint32_t(kFreeChangeRva), {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48}},
    {uint32_t(kCommitRva), {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xD6, 0x49, 0x8B}},
    {uint32_t(kFreeRva), {0xE9, 0x1B, 0x00, 0x00, 0x00, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC}},
};
constexpr uint32_t kSlotSize = 0x38;
// The list the slot search fills: it starts on its own four slots and moves to the game's heap when there are more.
struct alignas(16) SlotList {
    uint32_t capacity, count;
    uint8_t* data;
    uint8_t own[4 * kSlotSize];
};
static_assert(offsetof(SlotList, data) == 0x08 && offsetof(SlotList, own) == 0x10, "slot list layout");
using NewTransactionFn = uint64_t(__fastcall*)(uint64_t query, uint32_t reason, uint8_t flags, uint32_t zero);  // #125: r9 is passed (0)
using FindSlotsFn = uint8_t(__fastcall*)(uint64_t query, uint32_t item, int64_t amount, SlotList* out, void* definition, void* snapshot);
using MakeChangeFn = void(__fastcall*)(void* change, uint32_t item, int64_t amount, const uint8_t* slot, uint32_t slotId, uint8_t, uint32_t reason,
                                       const uint8_t* id, uint64_t, uint8_t);
using AddChangeFn = void(__fastcall*)(uint64_t tx, void* change, uint8_t flags);
using FreeChangeFn = void(__fastcall*)(void* change);
using CommitFn = void(__fastcall*)(uint64_t query, uint32_t* transaction, uint64_t* tx);
using FreeFn = void(__fastcall*)(void* p);
using DeleteTransactionFn = void(__fastcall*)(uint64_t tx, uint32_t freeIt);

// A character's own inventory, as the game files it.
struct Purse {
    uint64_t inventory = 0, storage = 0, query = 0;
    uint32_t id = 0;
    bool same(const Purse& o) const { return inventory == o.inventory || (query && query == o.query) || (id == o.id && storage == o.storage); }
};

using BalanceFn = int64_t(__fastcall*)();
using ReadyFn = uint32_t(__fastcall*)(uint32_t id, uint64_t storage);
using CurrencyDefFn = void*(__fastcall*)(uint32_t hash);
using ForEachFn = void(__fastcall*)(uint64_t owner, void* definition, void* callback);
using ItemLookupFn = uint64_t(__fastcall*)(uint64_t items, uint16_t count, uint32_t type, uint32_t variant);
using HudFn = void(__fastcall*)(int64_t total, int64_t cash, int64_t stash, int64_t bank);
using EntityFn = uint64_t(__fastcall*)(uint32_t handle);

// The game's in-place callback object: a 0x50-byte buffer whose payload starts at the first 16-byte boundary,
// then invoke / copy / destroy pointers. invoke(payload, element, variant) returns nonzero to keep going.
struct alignas(16) Callback {
    void* payload[10];
    void* invoke;
    void* copy;
    void* destroy;
};
static_assert(offsetof(Callback, invoke) == 0x50, "callback layout");
static_assert(offsetof(Callback, destroy) == 0x60, "callback layout");

struct Scan {
    ItemLookupFn lookup;
    uint32_t count;
    uint64_t items[8];
};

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
    if (p < 0x10000 || p + n < p) return false;
    MEMORY_BASIC_INFORMATION mi;
    for (uint64_t q = p & ~0xFFFull; q < p + n; q += 0x1000)
        if (!VirtualQuery(reinterpret_cast<void*>(q), &mi, sizeof(mi)) || mi.State != MEM_COMMIT ||
            (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(mi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)))
            return false;
    return true;
}
bool peek(uint64_t p, void* out, size_t n) {
    if (!readable(p, n)) return false;
    memcpy(out, reinterpret_cast<const void*>(p), n);
    return true;
}

// Is this the build the addresses are for, and does every function start with the bytes recorded for it?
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
    if (stamp != KASTCITY_GAME_BUILD || size != kImageSize) {
        g_why = util::fmt("needs game build 1.0.2.1 (this one is %08X)", stamp);
        return false;
    }
    for (const Sig& s : kSigs) {
        uint8_t now[12] = {};
        if (!peek(g_base + s.rva, now, 12) || memcmp(now, s.b, 12) != 0) {
            g_why = util::fmt("the game's code at %08X isn't the expected one", s.rva);
            util::log("wallet: locked: the bytes at RVA %08X don't match", s.rva);
            return false;
        }
    }
    g_state = 1;
    util::log("wallet: bound (image %llX)", static_cast<unsigned long long>(g_base));
    return true;
}

// ---- guarded calls into the game. No C++ objects live in these functions (SEH rules). ---------------------
bool guardedBalance(uint64_t rva, int64_t* out) {
    __try {
        *out = reinterpret_cast<BalanceFn>(g_base + rva)();
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool guardedHud(int64_t total, int64_t cash, int64_t stash, int64_t bank) {
    __try {
        reinterpret_cast<HudFn>(g_base + kHudRva)(total, cash, stash, bank);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool guardedPed(uint64_t* out) {
    *out = 0;
    __try {
        const uint64_t info = *reinterpret_cast<const uint64_t*>(g_base + kInfoRva);
        if (!info) return false;
        const uint32_t handle = *reinterpret_cast<const uint32_t*>(info + kPedHandleOff);
        if (!handle) return false;
        *out = reinterpret_cast<EntityFn>(g_base + kEntityFromHandleRva)(handle);
        return *out != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *out = 0;
        return false;
    }
}

uint32_t __fastcall collectItem(void* payload, uint64_t element, uint32_t variant) {
    Scan* scan = *static_cast<Scan**>(payload);
    const uint64_t list = *reinterpret_cast<const uint64_t*>(element + 0x08);
    const uint16_t count = *reinterpret_cast<const uint16_t*>(element + 0x10);
    const uint64_t item = scan->lookup(list, count, kMoneyItem, variant);
    if (item && scan->count < 8) scan->items[scan->count++] = item;
    return 1;
}

// 0 ok, 1 inventory not ready, 2 currency unknown, 3 fault.
int guardedCollect(uint64_t ped, uint32_t bucketHash, Scan* scan) {
    __try {
        const uint32_t id = *reinterpret_cast<const uint32_t*>(ped + 0x0C);
        const uint64_t storage = *reinterpret_cast<const uint64_t*>(ped + 0x10);
        if (!reinterpret_cast<ReadyFn>(g_base + kReadyRva)(id, storage)) return 1;
        void* def = reinterpret_cast<CurrencyDefFn>(g_base + kCurrencyDefRva)(bucketHash);
        if (!def) return 2;
        Callback cb{};
        cb.payload[0] = scan;
        cb.invoke = reinterpret_cast<void*>(&collectItem);
        cb.copy = reinterpret_cast<void*>(g_base + kCopy16Rva);
        cb.destroy = reinterpret_cast<void*>(g_base + kNoopRva);
        reinterpret_cast<ForEachFn>(g_base + kForEachRva)(ped, def, &cb);
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 3;
    }
}

bool guardedWrite64(uint64_t address, int64_t value) {
    __try {
        *reinterpret_cast<volatile int64_t*>(address) = value;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The inventory of any ped, from its reference: the game's entity for it, that entity's handle, the inventory filed under it.
bool guardedPurse(const Ped& who, Purse* out) {
    *out = Purse{};
    alignas(16) const Ped ref = who;
    __try {
        const uint64_t entity = reinterpret_cast<PedEntityFn>(g_base + kPedEntityRva)(&ref);
        if (!entity) return true;  // no entity: no purse (not a fault)
        const uint32_t handle = *reinterpret_cast<const uint32_t*>(entity + kPedHandleOff);
        if (!handle) return true;
        const uint64_t inv = reinterpret_cast<EntityFn>(g_base + kEntityFromHandleRva)(handle);
        if (!inv) return true;
        out->inventory = inv;
        out->id = *reinterpret_cast<const uint32_t*>(inv + 0x0C);
        out->storage = *reinterpret_cast<const uint64_t*>(inv + 0x10);
        out->query = *reinterpret_cast<const uint64_t*>(inv + kQueryOff);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *out = Purse{};
        return false;
    }
}
bool guardedInventoryCash(uint64_t inventory, int64_t* out) {
    __try {
        *out = reinterpret_cast<InventoryCashFn>(g_base + kInventoryCashRva)(inventory);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
// 0 taken, 1 inventory not ready, 2 refused (no transaction made), 3 fault.
int guardedPay(const Purse& p, int64_t amount) {
    __try {
        if (!reinterpret_cast<ReadyFn>(g_base + kReadyRva)(p.id, p.storage)) return 1;
        const uint32_t none = *reinterpret_cast<const uint32_t*>(g_base + kNoTransactionRva);
        uint32_t transaction = none;
        const uint8_t flags = 0;
        reinterpret_cast<PayFn>(g_base + kPayRva)(p.query, &transaction, kMoneyItem, amount, kPayReason, &flags);
        return transaction != none ? 0 : 2;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 3;
    }
}

// The same for BuckMe. *fits: how much of `amount` the account has room for (that's what is paid in). 4 = full.
int guardedBankPay(const Purse& p, int64_t amount, int64_t* fits) {
    *fits = 0;
    __try {
        if (!reinterpret_cast<ReadyFn>(g_base + kReadyRva)(p.id, p.storage)) return 1;
        void* def = reinterpret_cast<CurrencyDefFn>(g_base + kCurrencyDefRva)(kBucketHash[int(Bucket::Bank)]);
        if (!def) return 2;
        const uint32_t none = *reinterpret_cast<const uint32_t*>(g_base + kNoTransactionRva);
        uint32_t transaction = none;
        uint64_t tx = reinterpret_cast<NewTransactionFn>(g_base + kNewTransactionRva)(p.query, kPayReason, 0, 0);
        if (!tx) return 2;
        SlotList slots;
        slots.capacity = 4;
        slots.count = 0;
        slots.data = slots.own;
        const bool found = reinterpret_cast<FindSlotsFn>(g_base + kFindSlotsRva)(p.query, kMoneyItem, amount, &slots, def, nullptr) != 0;
        for (uint32_t k = 0; found && slots.data && k < slots.count && k < 64; ++k) {
            const uint8_t* slot = slots.data + k * kSlotSize;
            const uint32_t slotId = *reinterpret_cast<const uint32_t*>(slot + 0x30);
            const int64_t part = *reinterpret_cast<const int64_t*>(slot + 0x20);
            if (!slotId || !*reinterpret_cast<const uint64_t*>(slot) || !*reinterpret_cast<const uint64_t*>(slot + 8) || part <= 0) continue;
            alignas(16) uint8_t change[0x200] = {};  // the change record the game fills; zeroed first, as #125 does
            alignas(16) uint8_t id[16];
            memcpy(id, reinterpret_cast<const void*>(g_base + kNoItemIdRva), 16);
            reinterpret_cast<MakeChangeFn>(g_base + kMakeChangeRva)(change, kMoneyItem, part, slot, slotId, 0, kPayReason, id, 0, 1);
            reinterpret_cast<AddChangeFn>(g_base + kAddChangeRva)(tx, change, 0);
            reinterpret_cast<FreeChangeFn>(g_base + kFreeChangeRva)(change);
            *fits += part;
        }
        if (*reinterpret_cast<const uint32_t*>(tx + kTxChangesOff))
            reinterpret_cast<CommitFn>(g_base + kCommitRva)(p.query, &transaction, &tx);
        else
            (*reinterpret_cast<DeleteTransactionFn**>(tx))[3](tx, 1);
        if (slots.data && slots.data != slots.own) reinterpret_cast<FreeFn>(g_base + kFreeRva)(slots.data);
        if (transaction != none) return 0;
        return found && slots.count && !*fits ? 4 : 2;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 3;
    }
}

Result faulted(const char* where) {
    g_faulted = true;
    util::log("wallet: %s faulted; cash editing is off for this session", where);
    return Result::Faulted;
}

// Add `v` to a bucket (absolute = false) or make it exactly `v` (absolute = true). `before` / `after` are what the game's own getter
// reports (cash for the wallet, bank for BuckMe, whose total counts every bank stack); the wallet is held to kWalletCap, bank to kBuckMeCap.
Result apply(Bucket bucket, bool absolute, int64_t v, int64_t* beforeOut, int64_t* afterOut) {
    if (g_faulted) return Result::Faulted;
    if (!check()) return Result::Unsupported;
    if (v < 1) return Result::Invalid;  // never ask for 0: the game may delete an emptied item, and then there is nothing left to change
    const bool isWallet = bucket == Bucket::Wallet;
    const int64_t limit = isWallet ? kWalletCap : kBuckMeCap;
    if (v > limit && absolute) v = limit;

    uint64_t ped = 0;
    if (!guardedPed(&ped)) return Result::NoPlayer;
    Scan scan{};
    scan.lookup = reinterpret_cast<ItemLookupFn>(g_base + kItemLookupRva);
    const int walked = guardedCollect(ped, kBucketHash[int(bucket)], &scan);
    if (walked == 3) return faulted("the inventory walk");
    if (walked != 0) return Result::NotReady;
    if (scan.count == 0) return Result::NoCashItem;

    // Every stack must be what we think it is before a byte is written.
    int64_t q[8] = {};
    for (uint32_t k = 0; k < scan.count; ++k) {
        uint64_t def = 0;
        uint32_t type = 0;
        if (!peek(scan.items[k] + kDefOff, &def, 8) || !def || !peek(def + kDefHashOff, &type, 4) || type != kMoneyItem ||
            !peek(scan.items[k] + kQtyOff, &q[k], 8) || q[k] < 0 || q[k] > 1000000000000LL) {
            util::log("wallet: blocked: a cash item failed its checks (type %08X)", type);
            return Result::Invalid;
        }
    }
    int64_t qty = q[0], sum = 0;
    for (uint32_t k = 0; k < scan.count; ++k) sum += q[k];
    // What the bucket holds now, as the game counts it: the game's own getter for the wallet and for bank (it sums every stack,
    // and for bank also counts a little the stacks don't hold), so "set" ends with the game showing exactly the amount.
    int64_t now = qty, extra = 0;
    if (isWallet && !guardedBalance(kCashRva, &now)) return faulted("the balance getter");
    if (!isWallet && bucket == Bucket::Bank) {
        if (!guardedBalance(kBankRva, &now)) return faulted("the balance getter");
        extra = now - sum;  // not in any stack; left alone
    }
    if (beforeOut) *beforeOut = now;

    if (!absolute && now >= limit) return Result::AtLimit;
    int64_t target = absolute ? v : now + v;
    if (target > limit) target = limit;
    // Change the first stack by the difference. Bank (BuckMe plus any savings stack): when "set" is below what the other stacks
    // hold, they are lowered too (each keeps at least 1) so the total the game shows is the amount.
    int64_t nq[8] = {};
    for (uint32_t k = 0; k < scan.count; ++k) nq[k] = q[k];
    int64_t delta = target - now;
    if (delta >= 0 || isWallet) {
        nq[0] = qty + delta;
        if (nq[0] < 1) return Result::Invalid;  // would empty the stack (the game may delete it) or take away more than it holds
    } else {
        int64_t cut = -delta;
        for (int k = int(scan.count) - 1; k >= 0 && cut > 0; --k) {
            const int64_t take = std::min(nq[k] - 1, cut);
            if (take > 0) { nq[k] -= take; cut -= take; }
        }
        if (cut > 0) return Result::Invalid;
    }
    for (uint32_t k = 0; k < scan.count; ++k) {
        if (nq[k] == q[k]) continue;
        if (!writable(scan.items[k] + kQtyOff, 8) || !guardedWrite64(scan.items[k] + kQtyOff, nq[k])) return faulted("the balance write");
    }
    const int64_t newQty = nq[0];

    int64_t after = newQty, cash = -1, bank = 0, stash = 0, total = 0;
    bool hud = false;
    if (guardedBalance(kCashRva, &cash) && guardedBalance(kBankRva, &bank) && guardedBalance(kStashRva, &stash) &&
        guardedBalance(kTotalRva, &total)) {
        if (isWallet) after = cash;
        else if (bucket == Bucket::Bank) after = bank;
        // The "wallet updated" message is only posted for the wallet. After a bank change the screens showed about double the
        // balance (2026-12-05) while the game's getters read it right; the message is the suspect, so the bank is left to the game.
        if (isWallet) hud = guardedHud(total, cash, stash, bank);
    }
    if (afterOut) *afterOut = after;
    std::string stacks;  // every stack of this container, first one is the one changed (BuckMe is the first Bank stack)
    for (uint32_t i = 0; i < scan.count; ++i) {
        int64_t sq = -1;
        peek(scan.items[i] + kQtyOff, &sq, 8);
        stacks += (i ? "," : "") + std::to_string(sq);
    }
    util::log("wallet: %s %s %lld: %u item(s) [%s], stack %lld -> %lld; game cash %lld bank %lld stash %lld total %lld; HUD message %s",
              isWallet ? "wallet" : (bucket == Bucket::Bank ? "bank" : "stash"), absolute ? "set" : "add", static_cast<long long>(v), scan.count,
              stacks.c_str(), static_cast<long long>(qty), static_cast<long long>(newQty), static_cast<long long>(cash), static_cast<long long>(bank),
              static_cast<long long>(stash), static_cast<long long>(total), hud ? "posted" : "not posted");
    if ((isWallet || bucket == Bucket::Bank) && after != target) util::log("wallet: the game reports %lld, not the %lld that was written", static_cast<long long>(after), static_cast<long long>(target));
    return Result::Ok;
}
}  // namespace

bool supported(std::string* why) {
    if (g_faulted) {
        if (why) *why = "switched off after a fault";
        return false;
    }
    const bool ok = check();
    if (!ok && why) *why = g_why;
    return ok;
}

Result read(int64_t* cash) {
    if (g_faulted) return Result::Faulted;
    if (!check()) return Result::Unsupported;
    int64_t v = 0;
    uint64_t ped = 0;
    if (!guardedPed(&ped)) return Result::NoPlayer;
    if (!guardedBalance(kCashRva, &v)) return faulted("the balance getter");
    if (cash) *cash = v;
    return Result::Ok;
}

Result readBucket(Bucket bucket, int64_t* quantity, int* stacks) {
    if (g_faulted) return Result::Faulted;
    if (!check()) return Result::Unsupported;
    uint64_t ped = 0;
    if (!guardedPed(&ped)) return Result::NoPlayer;
    Scan scan{};
    scan.lookup = reinterpret_cast<ItemLookupFn>(g_base + kItemLookupRva);
    const int walked = guardedCollect(ped, kBucketHash[int(bucket)], &scan);
    if (walked == 3) return faulted("the inventory walk");
    if (walked != 0) return Result::NotReady;
    if (stacks) *stacks = static_cast<int>(scan.count);
    if (scan.count == 0) return Result::NoCashItem;
    uint64_t def = 0;
    uint32_t type = 0;
    int64_t qty = 0;
    if (!peek(scan.items[0] + kDefOff, &def, 8) || !def || !peek(def + kDefHashOff, &type, 4) || type != kMoneyItem ||
        !peek(scan.items[0] + kQtyOff, &qty, 8) || qty < 0)
        return Result::Invalid;
    if (quantity) *quantity = qty;
    return Result::Ok;
}

Result balances(int64_t out[4]) {
    if (g_faulted) return Result::Faulted;
    if (!check()) return Result::Unsupported;
    static const uint64_t kRvas[4] = {kCashRva, kBankRva, kStashRva, kTotalRva};
    for (int i = 0; i < 4; ++i) {
        out[i] = 0;
        if (!guardedBalance(kRvas[i], &out[i])) return faulted("the balance getter");
    }
    return Result::Ok;
}

Result add(int64_t amount, int64_t* before, int64_t* after, Bucket bucket) { return apply(bucket, false, amount, before, after); }
Result set(int64_t value, int64_t* before, int64_t* after, Bucket bucket) { return apply(bucket, true, value, before, after); }

namespace {
int g_payState = 0;  // 0 not checked, 1 usable, -1 not usable
// The purse of the ped you control, when it's a wallet of its own: an NPC or model you play as that resolves to no inventory, or
// to your hidden story character's, has none (paying it would pay someone else, or nobody).
Result ownPurse(const Ped& who, Purse* out) {
    if (!game::exists(who) || who != game::me()) return Result::NoPlayer;
    if (!guardedPurse(who, out)) return faulted("finding the character's inventory");
    if (!out->inventory || !readable(out->query, 8)) return Result::NoOwnWallet;
    const Ped story = game::basePed();
    if (story != who && game::exists(story)) {
        Purse theirs;
        if (!guardedPurse(story, &theirs)) return faulted("finding the story character's inventory");
        if (theirs.inventory && out->same(theirs)) return Result::NoOwnWallet;
    }
    return Result::Ok;
}
}  // namespace

bool creditSupported(std::string* why) {
    if (!supported(why)) return false;
    if (!g_payState) {
        g_payState = 1;
        for (const Sig& s : kPaySigs) {
            uint8_t now[12] = {};
            if (!peek(g_base + s.rva, now, 12) || memcmp(now, s.b, 12) != 0) {
                util::log("wallet: paying a character is off: the bytes at RVA %08X don't match", s.rva);
                g_payState = -1;
                break;
            }
        }
    }
    if (g_payState < 0 && why) *why = "the game's payment code isn't the expected one";
    return g_payState > 0;
}

Result cashOf(const Ped& who, int64_t* cash) {
    if (g_faulted) return Result::Faulted;
    if (!creditSupported()) return Result::Unsupported;
    Purse p;
    const Result r = ownPurse(who, &p);
    if (r != Result::Ok) return r;
    int64_t v = 0;
    if (!guardedInventoryCash(p.inventory, &v)) return faulted("the character's cash getter");
    if (v < 0 || v > kMaxCash) return Result::Invalid;
    if (cash) *cash = v;
    return Result::Ok;
}

Result credit(const Ped& who, int64_t amount, int64_t* beforeOut, int64_t* afterOut) {
    if (g_faulted) return Result::Faulted;
    if (!creditSupported()) return Result::Unsupported;
    if (amount < 1) return Result::Invalid;
    Purse p;
    Result r = ownPurse(who, &p);
    if (r != Result::Ok) return r;
    int64_t before = 0;
    if (!guardedInventoryCash(p.inventory, &before)) return faulted("the character's cash getter");
    if (before < 0 || before > kMaxCash) return Result::Invalid;
    if (beforeOut) *beforeOut = before;
    if (afterOut) *afterOut = before;
    if (before >= kWalletCap) return Result::AtLimit;
    const int64_t pay = std::min(amount, kWalletCap - before);
    const int paid = guardedPay(p, pay);
    if (paid == 3) return faulted("the payment call");
    if (paid == 1) return Result::NotReady;
    if (paid == 2) return Result::Refused;
    // The game books it on its own time: wait up to 1.5 s for this same inventory's cash to go up.
    for (int i = 0; i < 15; ++i) {
        WAIT(100);
        Purse now;
        int64_t v = 0;
        if (game::me() != who || !guardedPurse(who, &now) || now.inventory != p.inventory) return Result::Unconfirmed;
        if (!guardedInventoryCash(now.inventory, &v)) return faulted("the character's cash getter");
        if (v > before && v <= kMaxCash) {
            if (afterOut) *afterOut = v;
            // Your story character: the HUD's "wallet updated" message, as after a change through the wallet above.
            int64_t cash = 0, bank = 0, stash = 0, total = 0;
            const bool story = who == game::basePed();
            const bool hud = story && guardedBalance(kCashRva, &cash) && guardedBalance(kBankRva, &bank) &&
                             guardedBalance(kStashRva, &stash) && guardedBalance(kTotalRva, &total) && guardedHud(total, cash, stash, bank);
            util::log("wallet: paid %lld to %s: %lld -> %lld after %d ms; HUD message %s", static_cast<long long>(pay),
                      story ? "your story character" : "the character you control", static_cast<long long>(before), static_cast<long long>(v),
                      (i + 1) * 100, hud ? "posted" : "not posted");
            return Result::Ok;
        }
    }
    util::log("wallet: paid %lld, but the cash stayed at %lld", static_cast<long long>(pay), static_cast<long long>(before));
    return Result::Unconfirmed;
}

bool bankCreditSupported(std::string* why) {
    if (!creditSupported(why)) return false;
    static int s_state = 0;  // 0 not checked, 1 usable, -1 not usable
    if (!s_state) {
        s_state = 1;
        for (const Sig& s : kBankPaySigs) {
            uint8_t now[12] = {};
            if (!peek(g_base + s.rva, now, 12) || memcmp(now, s.b, 12) != 0) {
                util::log("wallet: paying into BuckMe is off: the bytes at RVA %08X don't match", s.rva);
                s_state = -1;
                break;
            }
        }
    }
    if (s_state < 0 && why) *why = "the game's payment code isn't the expected one";
    return s_state > 0;
}

namespace {
// Your story character's inventory: the one the game's own bank getter reads.
Result storyPurse(Purse* out) {
    if (g_faulted) return Result::Faulted;
    if (!bankCreditSupported()) return Result::Unsupported;
    if (game::transformed()) return Result::NoOwnWallet;
    uint64_t inv = 0;
    if (!guardedPed(&inv)) return Result::NoPlayer;
    out->inventory = inv;
    if (!peek(inv + 0x0C, &out->id, 4) || !peek(inv + 0x10, &out->storage, 8) || !peek(inv + kQueryOff, &out->query, 8) || !readable(out->query, 8))
        return Result::NotReady;
    return Result::Ok;
}
}  // namespace

Result creditBank(int64_t amount, int64_t* beforeOut, int64_t* afterOut) {
    if (amount < 1) return Result::Invalid;
    Purse p;
    const Result r = storyPurse(&p);
    if (r != Result::Ok) return r;
    int64_t before = 0, fits = 0;
    if (!guardedBalance(kBankRva, &before)) return faulted("the balance getter");
    if (beforeOut) *beforeOut = before;
    if (afterOut) *afterOut = before;
    if (before >= kBuckMeCap) return Result::AtLimit;
    const int64_t pay = std::min(amount, kBuckMeCap - before);  // never past KastCity's own cap; the game's account limit applies too
    const int paid = guardedBankPay(p, pay, &fits);
    util::log("wallet: BuckMe %lld: paying in %lld, the account takes %lld: %s", static_cast<long long>(before), static_cast<long long>(pay),
              static_cast<long long>(fits), paid == 0 ? "taken" : paid == 1 ? "not ready" : paid == 2 ? "refused" : paid == 3 ? "fault" : "full");
    if (paid == 3) return faulted("the BuckMe payment");
    if (paid == 1) return Result::NotReady;
    if (paid == 2) return Result::Refused;
    if (paid == 4) return Result::AccountFull;
    for (int i = 0; i < 30; ++i) {  // booked on the game's own time, as in credit() (up to 3 s: the bank can be slower than the wallet)
        WAIT(100);
        int64_t v = 0;
        if (!guardedBalance(kBankRva, &v)) return faulted("the balance getter");
        if (v > before) {
            if (afterOut) *afterOut = v;
            util::log("wallet: BuckMe %lld -> %lld after %d ms", static_cast<long long>(before), static_cast<long long>(v), (i + 1) * 100);
            return Result::Ok;
        }
    }
    util::log("wallet: BuckMe stayed at %lld", static_cast<long long>(before));
    return Result::Unconfirmed;
}

// takes money out of the account only through a spend or a transfer, and writing the number by hand (#98's way down, to $1
// before paying the rest in) is what makes the game refuse bank transactions until a reload. An account an older KastCity
// filled by hand is put right by loading the save again, so nothing here needs to repair it.
Result topUpBank(int64_t target, int64_t* beforeOut, int64_t* afterOut) {
    Purse p;
    const Result r = storyPurse(&p);
    if (r != Result::Ok) return r;
    int64_t before = 0;
    if (!guardedBalance(kBankRva, &before)) return faulted("the balance getter");
    if (beforeOut) *beforeOut = before;
    if (afterOut) *afterOut = before;
    if (target < 1) return Result::Invalid;
    target = std::min(target, kBuckMeCap);
    if (target == before) return Result::Ok;
    if (target < before) return Result::WouldLower;
    return creditBank(target - before, nullptr, afterOut);
}

// ---- Items through the game's own transaction builder ----------------------------------------------------------------
// A shop purchase is a transaction: research/cash/NOTES.md traced one debiting the wallet and adding a worn wardrobe
// builder with the items as its changes and no cash change, so pieces come in the way the game books a purchase instead
// of through VI_GIVE_ITEM_TO_PED_ASYNC, which the game answers "status 5" and then drops (100 pieces over 50 tops and 35
// categories, 2026-12-15: none kept, the inventory tree unchanged). One transaction holds the whole batch, committed
// once: 25 pieces in one commit, so a bad batch costs 25, not 6,000.
// 0 committed, 1 inventory not ready, 2 no transaction, 3 nothing to commit, 4 fault; -1/-2 not usable / no query.
int addItems(const Ped& who, const uint32_t* items, int count, int* kept, int* refused) {
    if (kept) *kept = 0;
    if (refused) *refused = 0;
    if (g_faulted) return -1;
    if (!check()) return -1;  // the build check, the same one the cash rows run
    Purse p;
    if (!guardedPurse(who, &p) || !p.query) return -2;
    __try {
        if (!reinterpret_cast<ReadyFn>(g_base + kReadyRva)(p.id, p.storage)) return 1;
        const uint32_t none = *reinterpret_cast<const uint32_t*>(g_base + kNoTransactionRva);
        uint32_t transaction = none;
        uint64_t tx = reinterpret_cast<NewTransactionFn>(g_base + kNewTransactionRva)(p.query, kPayReason, 0, 0);
        if (!tx) return 2;
        int added = 0, missed = 0;
        for (int i = 0; i < count; ++i) {
            const uint32_t item = items[i];
            SlotList slots;
            slots.capacity = 4;
            slots.count = 0;
            slots.data = slots.own;
            const bool found =
                reinterpret_cast<FindSlotsFn>(g_base + kFindSlotsRva)(p.query, item, 1, &slots, nullptr, nullptr) != 0;
            alignas(16) uint8_t slotCopy[kSlotSize] = {};
            uint32_t slotId = 0;
            for (uint32_t k = 0; found && slots.data && k < slots.count && k < 8; ++k) {
                const uint8_t* slot = slots.data + k * kSlotSize;
                const uint32_t id = *reinterpret_cast<const uint32_t*>(slot + 0x30);
                if (!id || !*reinterpret_cast<const uint64_t*>(slot) || !*reinterpret_cast<const uint64_t*>(slot + 8))
                    continue;
                memcpy(slotCopy, slot, kSlotSize);
                slotId = id;
                break;
            }
            if (slots.data && slots.data != slots.own) reinterpret_cast<FreeFn>(g_base + kFreeRva)(slots.data);
            if (!slotId) {
                ++missed;
                continue;
            }
            alignas(16) uint8_t change[0x200] = {};
            alignas(16) uint8_t id[16];
            memcpy(id, reinterpret_cast<const void*>(g_base + kNoItemIdRva), 16);
            reinterpret_cast<MakeChangeFn>(g_base + kMakeChangeRva)(change, item, 1, slotCopy, slotId, 0, kPayReason, id,
                                                                   0, 1);
            reinterpret_cast<AddChangeFn>(g_base + kAddChangeRva)(tx, change, 0);
            reinterpret_cast<FreeChangeFn>(g_base + kFreeChangeRva)(change);
            ++added;
        }
        if (*reinterpret_cast<const uint32_t*>(tx + kTxChangesOff))
            reinterpret_cast<CommitFn>(g_base + kCommitRva)(p.query, &transaction, &tx);
        else
            (*reinterpret_cast<DeleteTransactionFn**>(tx))[3](tx, 1);
        if (kept) *kept = added;
        if (refused) *refused = missed;
        return transaction != none ? 0 : 3;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 4;
    }
}

// A GUID as the inventory records hold it and as the slot search writes its owners: the same four 32-bit words, each
// 64-bit half with its two words the other way round (in game, 16 Dec: the Duke 1922 asked for as 0000000080000000
// E7577BA440D8AFD4 was offered as 8000000000000000 40D8AFD4E7577BA4).
static uint64_t swapWords(uint64_t v) { return (v << 32) | (v >> 32); }
int addItemTo(const Ped& who, uint32_t item, const uint64_t parent[2], uint32_t slotType, int* offered) {
    if (offered) *offered = 0;
    if (g_faulted) return -1;
    if (!check()) return -1;
    Purse p;
    if (!guardedPurse(who, &p) || !p.query) return -2;
    __try {
        if (!reinterpret_cast<ReadyFn>(g_base + kReadyRva)(p.id, p.storage)) return 1;
        const uint32_t none = *reinterpret_cast<const uint32_t*>(g_base + kNoTransactionRva);
        uint32_t transaction = none;
        SlotList slots;
        slots.capacity = 4;
        slots.count = 0;
        slots.data = slots.own;
        const bool found = reinterpret_cast<FindSlotsFn>(g_base + kFindSlotsRva)(p.query, item, 1, &slots, nullptr, nullptr) != 0;
        // Each slot entry: +0x00 the owner's GUID (16 bytes, the callback at 0x02EB8120 copies it there), +0x20 how many
        // fit, +0x30 the slot's type.
        // Only the owner asked for (its GUID with the words of each half swapped, as the search writes it): a part
        // booked into another owner's slot of the same type (the gun's own, or the unfitted standard base part's) is
        // kept but never seen on the gun (in game, 16 Dec).
        const uint64_t want[2] = {swapWords(parent[0]), swapWords(parent[1])};
        alignas(16) uint8_t slotCopy[kSlotSize] = {};
        uint32_t slotId = 0;
        int64_t slotFits = 0;
        int seen = 0;
        for (uint32_t k = 0; found && slots.data && k < slots.count && k < 256; ++k) {
            const uint8_t* slot = slots.data + k * kSlotSize;
            uint64_t owner[2];
            memcpy(owner, slot, 16);
            const uint32_t id = *reinterpret_cast<const uint32_t*>(slot + 0x30);
            const int64_t fits = *reinterpret_cast<const int64_t*>(slot + 0x20);
            ++seen;
            const bool mine = (owner[0] == want[0] && owner[1] == want[1]) || (owner[0] == parent[0] && owner[1] == parent[1]);
            util::log("wallet: slot %u for %08X: owner %016llX%016llX type %08X fits %lld%s", k, item, (unsigned long long)owner[0],
                      (unsigned long long)owner[1], id, (long long)fits, mine ? " (the one asked for)" : "");
            if (!id || (slotType && id != slotType)) continue;
            if (slotId || !mine) continue;
            memcpy(slotCopy, slot, kSlotSize);
            slotId = id;
            slotFits = fits;
        }
        if (slots.data && slots.data != slots.own) reinterpret_cast<FreeFn>(g_base + kFreeRva)(slots.data);
        if (offered) *offered = seen;
        if (!slotId) {
            util::log("wallet: %08X: %016llX%016llX has no slot %08X for it", item, (unsigned long long)want[0],
                      (unsigned long long)want[1], slotType);
            return 5;
        }
        // Its slot is full (a part already in it): a purchase can't book a second one there; the add request can (6).
        if (slotFits <= 0) return 6;
        uint64_t tx = reinterpret_cast<NewTransactionFn>(g_base + kNewTransactionRva)(p.query, kPayReason, 0, 0);
        if (!tx) return 2;
        alignas(16) uint8_t change[0x200] = {};
        alignas(16) uint8_t id[16];
        memcpy(id, reinterpret_cast<const void*>(g_base + kNoItemIdRva), 16);
        reinterpret_cast<MakeChangeFn>(g_base + kMakeChangeRva)(change, item, 1, slotCopy, slotId, 0, kPayReason, id, 0, 1);
        reinterpret_cast<AddChangeFn>(g_base + kAddChangeRva)(tx, change, 0);
        reinterpret_cast<FreeChangeFn>(g_base + kFreeChangeRva)(change);
        if (*reinterpret_cast<const uint32_t*>(tx + kTxChangesOff))
            reinterpret_cast<CommitFn>(g_base + kCommitRva)(p.query, &transaction, &tx);
        else
            (*reinterpret_cast<DeleteTransactionFn**>(tx))[3](tx, 1);
        return transaction != none ? 0 : 3;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 4;
    }
}

int slotOwners(const Ped& who, uint32_t item, uint32_t slotType, SlotOwner* out, int max) {
    if (g_faulted || !check()) return -1;
    Purse p;
    if (!guardedPurse(who, &p) || !p.query) return -1;
    int n = 0;
    __try {
        if (!reinterpret_cast<ReadyFn>(g_base + kReadyRva)(p.id, p.storage)) return -1;
        SlotList slots;
        slots.capacity = 4;
        slots.count = 0;
        slots.data = slots.own;
        const bool found = reinterpret_cast<FindSlotsFn>(g_base + kFindSlotsRva)(p.query, item, 1, &slots, nullptr, nullptr) != 0;
        for (uint32_t k = 0; found && slots.data && k < slots.count && k < 256 && n < max; ++k) {
            const uint8_t* slot = slots.data + k * kSlotSize;
            const uint32_t id = *reinterpret_cast<const uint32_t*>(slot + 0x30);
            if (!id || (slotType && id != slotType)) continue;
            uint64_t owner[2];
            memcpy(owner, slot, 16);
            out[n].guid[0] = swapWords(owner[0]);
            out[n].guid[1] = swapWords(owner[1]);
            out[n].slot = id;
            out[n].fits = *reinterpret_cast<const int64_t*>(slot + 0x20);
            ++n;
        }
        if (slots.data && slots.data != slots.own) reinterpret_cast<FreeFn>(g_base + kFreeRva)(slots.data);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
    return n;
}

// The build's add-item request takes a parent GUID and a slot; the engine builds and submits its own inventory
// transaction (its usual item and destination checks). Every RVA is checked against the game's bytes first; the
// inventory's mutex is held around it, as the engine does. Used where the slot search offers no slot of the gun's own.
namespace {
struct AddRequestFields {
    uint32_t reason = 0xE4DF46D5u;  // joaat("default")
    uint32_t reserved[6] = {};
    uint32_t item = 0;
    int32_t quantity = 0;
    uint32_t parent[4] = {};
    uint32_t slot = 0;
    uint32_t flags = 0;
    uint32_t options = 0;
    uintptr_t additionalData = 0;  // at 0x40: options ends at 0x40, already 8-aligned (no padding before it)
};
static_assert(offsetof(AddRequestFields, quantity) == 0x20 && offsetof(AddRequestFields, parent) == 0x24 &&
              offsetof(AddRequestFields, slot) == 0x34 && offsetof(AddRequestFields, additionalData) == 0x40, "the add request's layout");
constexpr uint64_t kAddManager = 0x0A922BD8, kAddMutex = 0x0AAD44E0, kAddLock = 0x00004B40, kAddUnlock = 0x04D9DAB0;
constexpr uint64_t kAddFind = 0x00B44D50, kAddConstruct = 0x05A76220, kAddFill = 0x03EA46A0, kAddValidate = 0x03EA4B70;
constexpr uint64_t kAddThread = 0x055DB994, kAddSubmit = 0x0583D700, kAddSubmitImpl = 0x01B111B0, kAddDestroy = 0x00BFE920;
const Sig kAddSigs[] = {
    {uint32_t(kAddFind), {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8D, 0xB1, 0x00, 0x78}},
    {uint32_t(kAddConstruct), {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC}},
    {uint32_t(kAddFill), {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x50, 0x8B, 0x01, 0x48, 0x8D, 0x5C}},
    {uint32_t(kAddValidate), {0x48, 0x83, 0xEC, 0x28, 0x89, 0xCA, 0xB1, 0x01, 0xE8, 0xA3, 0x13, 0x01}},
    {uint32_t(kAddThread), {0x45, 0x33, 0xC0, 0x33, 0xC9, 0x41, 0x8D, 0x50, 0x02, 0xE9, 0x52, 0x1B}},
    {uint32_t(kAddSubmit), {0xE9, 0xAB, 0x3A, 0x2D, 0xFC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC}},
    {uint32_t(kAddSubmitImpl), {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0x18, 0x02, 0x00, 0x00}},
    {uint32_t(kAddDestroy), {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48}},
    {uint32_t(kAddLock), {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28}},
    {uint32_t(kAddUnlock), {0x48, 0x8B, 0x01, 0xFF, 0x49, 0x10, 0x75, 0x2A, 0x49, 0xB8, 0x00, 0x00}},
};
int g_addChecked = 0;  // 0 not yet, 1 matches, -1 doesn't
bool addSigsOk() {
    if (g_addChecked) return g_addChecked > 0;
    g_addChecked = -1;
    if (!g_base || getGameVersion() != KASTCITY_GAME_BUILD) return false;
    for (const Sig& s : kAddSigs)
        if (memcmp(reinterpret_cast<const void*>(g_base + s.rva), s.b, sizeof(s.b)) != 0) {
            util::log("wallet: addItemAt off: the bytes at RVA %08X don't match", s.rva);
            return false;
        }
    g_addChecked = 1;
    return true;
}
int guardedAddAt(int invId, uint32_t item, const uint64_t parent[2], uint32_t slot, int quantity) {
    __try {
        void* const mutex = reinterpret_cast<void*>(g_base + kAddMutex);
        reinterpret_cast<void (*)(void*)>(g_base + kAddLock)(mutex);
        int r = 1;
        __try {
            void* const manager = *reinterpret_cast<void* const*>(g_base + kAddManager);
            void* const inventory = manager ? reinterpret_cast<void* (*)(void*, int)>(g_base + kAddFind)(manager, invId) : nullptr;
            if (!inventory) {
                r = -1;
            } else {
                AddRequestFields f;
                memcpy(f.parent, parent, 16);
                f.item = item;
                f.quantity = quantity;
                f.slot = slot;
                if (reinterpret_cast<bool (*)(uint32_t)>(g_base + kAddValidate)(f.reason)) {
                    alignas(16) uint8_t request[0x200] = {};
                    reinterpret_cast<void (*)(void*)>(g_base + kAddConstruct)(request);
                    reinterpret_cast<void (*)(const AddRequestFields*, void*)>(g_base + kAddFill)(&f, request);
                    reinterpret_cast<void (*)()>(g_base + kAddThread)();  // the layer's title thread context (idempotent)
                    const uint32_t none = *reinterpret_cast<const uint32_t*>(g_base + kNoTransactionRva);
                    uint32_t id = none;
                    reinterpret_cast<void (*)(void*, uint32_t*, const void*, bool)>(g_base + kAddSubmit)(inventory, &id, request, false);
                    reinterpret_cast<void (*)(void*)>(g_base + kAddDestroy)(request);
                    r = id == none ? 1 : 0;
                }
            }
        } __finally {
            reinterpret_cast<void (*)(void*)>(g_base + kAddUnlock)(mutex);
        }
        return r;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 4;
    }
}
}  // namespace
int addItemAt(const Ped& who, uint32_t item, const uint64_t parent[2], uint32_t slot, int quantity) {
    if (g_faulted || !check() || !addSigsOk()) return -1;
    const int inv = INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED(who);
    if (inv == 0 || inv == -1) return -1;
    const int r = guardedAddAt(inv, item, parent, slot, quantity);
    util::log("wallet: addItemAt %08X x%d into slot %08X under %016llX%016llX: %s", item, quantity, slot,
              (unsigned long long)parent[0], (unsigned long long)parent[1], r == 0 ? "queued" : r == 1 ? "refused" : r == 4 ? "fault" : "unavailable");
    return r;
}

#else  // the simulator, and builds that aren't MSVC: nothing to call
bool supported(std::string* why) {
    if (why) *why = "needs the MSVC build on Windows";
    return false;
}
Result readBucket(Bucket, int64_t*, int*) { return Result::Unsupported; }
Result balances(int64_t*) { return Result::Unsupported; }
Result read(int64_t*) { return Result::Unsupported; }
Result add(int64_t, int64_t*, int64_t*, Bucket) { return Result::Unsupported; }
Result set(int64_t, int64_t*, int64_t*, Bucket) { return Result::Unsupported; }
bool creditSupported(std::string* why) { return supported(why); }
Result cashOf(const Ped&, int64_t*) { return Result::Unsupported; }
Result credit(const Ped&, int64_t, int64_t*, int64_t*) { return Result::Unsupported; }
bool bankCreditSupported(std::string* why) { return supported(why); }
Result creditBank(int64_t, int64_t*, int64_t*) { return Result::Unsupported; }
Result topUpBank(int64_t, int64_t*, int64_t*) { return Result::Unsupported; }
int addItems(const Ped&, const uint32_t*, int, int*, int*) { return -3; }
int addItemTo(const Ped&, uint32_t, const uint64_t*, uint32_t, int* offered) { if (offered) *offered = 0; return -3; }
int addItemAt(const Ped&, uint32_t, const uint64_t*, uint32_t, int) { return -3; }
int slotOwners(const Ped&, uint32_t, uint32_t, SlotOwner*, int) { return -1; }
#endif

}  // namespace wallet

// === KastCity Unit: animations ===
namespace anims {
namespace {
struct AnimEntry { uint32_t hash; uint8_t group; const char* name; };
#include "animations_data.inc"
const int kCount = int(sizeof(kAnims) / sizeof(kAnims[0]));
const int kGroupCount = int(sizeof(kGroups) / sizeof(kGroups[0]));

int g_groupMenu = -1, g_group = 0, g_searchMenu = -1;
int g_target = 0;   // 0 you, 1 nearest ped, 2 everyone nearby
int g_method = 0;   // 0 in place, 1 at your position
bool g_enter = true;
uint32_t g_last = 0;
std::string g_lastName;
const std::vector<std::string> kTargets = {"You", "Nearest Ped", "Everyone Nearby"};
const std::vector<std::string> kMethods = {"In Place", "At Your Position"};

void playOn(const Ped& p, uint32_t h) {
    if (!game::exists(p)) return;
    TASK::CLEAR_PED_TASKS(p, TRUE, FALSE);
    if (g_method == 0) {
        TASK::TASK_START_SCENARIO_IN_PLACE_HASH(p, h, -1, g_enter ? TRUE : FALSE, 0, -1.0f, FALSE);
    } else {
        Vector3 c = game::coords(p);
        TASK::TASK_START_SCENARIO_AT_POSITION(p, h, c, game::heading(p), -1, FALSE, TRUE, 0, -1.0f, FALSE);
    }
}

std::vector<Ped> targets() {
    std::vector<Ped> out;
    Ped me = game::me();
    if (g_target == 0) out.push_back(me);
    else {
        std::vector<Ped> around = game::nearbyPeds(25.f, 32);
        for (const Ped& p : around) {
            if (p == me || !PED::IS_PED_HUMAN(p)) continue;
            out.push_back(p);
            if (g_target == 1) break;
        }
        if (out.empty()) util::notify("No peds nearby");
    }
    return out;
}

void play(uint32_t h, const std::string& name) {
    g_last = h;
    g_lastName = name;
    for (const Ped& p : targets()) playOn(p, h);
}

void stop() {
    Ped me = game::me();
    if (g_target == 0) TASK::CLEAR_PED_TASKS(me, TRUE, FALSE);
    else
        for (const Ped& p : game::nearbyPeds(25.f, 32))
            if (p != me) TASK::CLEAR_PED_TASKS(p, TRUE, FALSE);
}

// and the rest the names are translated, and a search in that language found nothing).
bool matches(const AnimEntry& a, const std::string& f) {
    if (f.empty()) return true;
    auto has = [&f](const std::string& s) { return util::lower(s).find(f) != std::string::npos; };
    const char* g = kGroups[a.group];
    return has(a.name) || has(g) || has(i18n::nameHash("animation", a.hash, a.name)) || has(i18n::name("category", g, g));
}

void addItems(ui::Menu& m, int group, const std::string& filter) {
    const std::string f = util::lower(filter);
    for (int i = 0; i < kCount; ++i) {
        const AnimEntry& a = kAnims[i];
        if (group >= 0 && a.group != group) continue;
        if (!matches(a, f)) continue;
        const uint32_t h = a.hash;
        const std::string name = i18n::nameHash("animation", a.hash, a.name);
        const std::string group = i18n::name("category", kGroups[a.group], kGroups[a.group]);
        m.action(name, util::fmt("%s. Scenario 0x%08X.", group.c_str(), h), [h, name] { play(h, name); })
            .val([h] { return h == g_last ? i18n::tr("Playing") : std::string(); })
            .thing("animation", util::fmt("%08X", h));
    }
}

void search(int menuId) {
    ui::textInput("Search animations (e.g. dance, smoke, sit, phone):", ui::get(menuId).filter, [menuId](const std::string& s) {
        ui::get(menuId).filter = s;
        ui::refresh();
    });
}
}  // namespace

// Simulator only: how many animations a search finds.
int testSearchCount(const char* q) {
    const std::string f = util::lower(q);
    int n = 0;
    for (int i = 0; i < kCount; ++i) n += matches(kAnims[i], f) ? 1 : 0;
    return n;
}

int buildMenu() {
    int id = ui::create("Animations", "animations");
    favorites::addKind("animation", "Animations", "Your favorite animations: Enter plays one.", [](ui::Menu& m, const std::string& id) {
        const uint32_t h = uint32_t(strtoul(id.c_str(), nullptr, 16));
        for (int i = 0; i < kCount; ++i)
            if (kAnims[i].hash == h) {
                const size_t before = m.items.size();
                addItems(m, kAnims[i].group, "");  // its group's rows; keep only this one
                for (size_t k = before; k < m.items.size(); ++k)
                    if (m.items[k].thing && m.items[k].thing->id == id) {
                        ui::Item keep = m.items[k];
                        m.items.resize(before);
                        m.items.push_back(std::move(keep));
                        return true;
                    }
                m.items.resize(before);
                return false;
            }
        return false;
    });
    g_groupMenu = ui::create("Animations", "anim_group");
    g_searchMenu = ui::create("Search Animations", "anim_search");
    search::addSource("Animations", [](ui::Menu& m, const std::string& q) { addItems(m, -1, q); }, [](const std::string& q) {
        ui::get(g_searchMenu).filter = q;
        ui::push(g_searchMenu);
    });

    ui::get(id).rebuild = [](ui::Menu& m) {
        m.action("Stop Animation", "End the current animation (on whoever \"Play On\" points at).", [] { stop(); });
        m.list("Play On", &g_target, kTargets, "Who plays the animation you pick.");
        m.list("Method", &g_method, kMethods, "In place plays where they stand; At Your Position anchors the scenario there.");
        m.toggle("Enter Animation", &g_enter, "Play the scenario's intro (sitting down, lighting up...) instead of snapping into it.");
        m.action("Replay Last", "Play the last animation again.", [] {
            if (!g_last) return util::notify("Nothing played yet");
            play(g_last, g_lastName);
        }).val([] { return g_lastName.empty() ? std::string("-") : g_lastName; });
        m.action("Random Animation", "Something different every time (people animations only).", [] {
            int tries = 0, i;
            do { i = rand() % kCount; } while (std::string(kGroups[kAnims[i].group]) == "Animals" && ++tries < 50);
            const std::string name = i18n::nameHash("animation", kAnims[i].hash, kAnims[i].name);
            play(kAnims[i].hash, name);
            util::notify("%s", name.c_str());
        });
        m.link("Search All Animations", g_searchMenu, "Find an animation by name: dance, smoke, sit, lean, phone, workout...");
        for (int g = 0; g < kGroupCount; ++g) {
            int n = 0;
            for (int i = 0; i < kCount; ++i) n += kAnims[i].group == g;
            if (!n) continue;
            const int gi = g;
            m.link(kGroups[g], g_groupMenu, util::fmt("%d animations.", n), [gi] { g_group = gi; ui::get(g_groupMenu).filter.clear(); })
                .val([n] { return util::fmt("%d", n); });
        }
        m.info("Animations", "Scenario animation sets in the game's data (people and animals).", [] { return util::fmt("%d", kCount); });
    };
    ui::get(g_groupMenu).rebuild = [](ui::Menu& m) {
        if (g_group < 0 || g_group >= kGroupCount) return;
        m.title = i18n::name("category", kGroups[g_group], kGroups[g_group]);
        m.action("Stop Animation", "End the current animation.", [] { stop(); });
        m.action(util::fmt("Search in %s", i18n::tr(m.title).c_str()), "Filter by name.", [] { search(ui::currentMenu()); });
        if (!m.filter.empty()) m.action("Clear Search", "Show the whole group.", [] { ui::get(ui::currentMenu()).filter.clear(); ui::refresh(); });
        addItems(m, g_group, m.filter);
    };
    ui::get(g_searchMenu).rebuild = [](ui::Menu& m) {
        m.action("Search...", "Type part of a name.", [] { search(g_searchMenu); })
            .val([] { return ui::get(g_searchMenu).filter.empty() ? i18n::tr("(type)") : "\"" + ui::get(g_searchMenu).filter + "\""; });
        m.action("Stop Animation", "End the current animation.", [] { stop(); });
        if (ui::get(g_searchMenu).filter.empty()) return;
        addItems(m, -1, m.filter);
    };
    return id;
}

}  // namespace anims

// === KastCity Unit: training_menu ===
namespace trainingMenu {
namespace {
struct Setting {
    bool locked = false;
    training::Value target{};
    int level = 1, sessions = 0;
};
Setting settings[2][3];
bool g_lockNutrition[2] = {false, false};
int g_targetWeight[2] = {1, 1};
int g_expMuscle[2] = {40, 40};
int g_expWeight[2] = {40, 40};
constexpr training::Skill skills[] = {training::Strength, training::Cardio, training::Focus};
constexpr const char *levelLabels[] = {"Strength Level", "Cardio Level", "Focus Level"};
constexpr const char *pointLabels[] = {"Strength Points", "Cardio Points", "Focus Points"};
constexpr const char *lockLabels[] = {"Lock Current Strength", "Lock Current Cardio", "Lock Current Focus"};
constexpr const char *names[] = {"Jason", "Lucia"};
int root = -1, pages[] = {-1, -1};
unsigned located = 0;
bool loaded = false;
double nextCheck = 0;
constexpr double kReadoutEvery = 0.5;  // the Health & Fitness rows read the game at most this often
struct Readout {
    double at = -1;
    training::Fitness fitness;
    int health = -1, maxHealth = -1;  // the live ped's, for the lead you're playing
} readouts[2];

std::wstring path() { return util::dataDir() + L"training.ini"; }
std::string prefix(int who, training::Skill skill) {
    return std::string(who ? "lucia." : "jason.") + (skill == training::Strength ? "strength."
                                                     : skill == training::Cardio ? "cardio."
                                                                                 : "focus.");
}
void save() {
    util::Ini ini;
    for (int who = 0; who < 2; ++who) {
        if (g_lockNutrition[who] && (located & (1u << who))) {
            int wg = 1; float wc = 0.f;
            if (training::readWeight(who, wg, wc) && (wg != g_targetWeight[who] || wc != 0.0f))
                training::writeWeight(who, g_targetWeight[who]);
        }
    }
    for (int who = 0; who < 2; ++who)
        for (auto skill : skills) {
            const auto &s = settings[who][skill];
            if (!s.locked)
                continue;
            const auto k = prefix(who, skill);
            ini.seti(k + "level", s.target.level);
            ini.seti(k + "points", s.target.points);
            ini.seti(k + "sessions", s.target.sessions);
        }
    if (!ini.save(path(), "# KastCity training locks\n"))
        util::notify("Training locks could not be saved.");
}
bool wholeNumber(const std::string &text, int &value) {
    auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size() && value >= 0;
}
void load() {
    if (loaded)
        return;
    loaded = true;
    util::Ini ini;
    if (!ini.load(path()))
        return;
    for (int who = 0; who < 2; ++who) {
        if (g_lockNutrition[who] && (located & (1u << who))) {
            int wg = 1; float wc = 0.f;
            if (training::readWeight(who, wg, wc) && (wg != g_targetWeight[who] || wc != 0.0f))
                training::writeWeight(who, g_targetWeight[who]);
        }
    }
    for (int who = 0; who < 2; ++who)
        for (auto skill : skills) {
            const auto k = prefix(who, skill);
            training::Value value;
            if (wholeNumber(ini.get(k + "level"), value.level) && wholeNumber(ini.get(k + "points"), value.points) &&
                wholeNumber(ini.get(k + "sessions"), value.sessions) && training::allowed(who, skill, value)) {
                settings[who][skill].locked = true;
                settings[who][skill].target = value;
            }
        }
}
bool onPage() {
    if (!ui::isOpen())
        return false;
    const int id = ui::currentMenu();
    return id == root || id == pages[0] || id == pages[1];
}
bool anyLocked() {
    for (const auto &character : settings)
        for (const auto &setting : character)
            if (setting.locked)
                return true;
    return false;
}
void unavailable() {
    util::notify("Training data is not ready.");
    ui::refresh();
}
void change(int who, training::Skill skill, bool levelChanged) {
    auto &s = settings[who][skill];
    training::Value v;
    if (!training::read(who, skill, v))
        return unavailable();
    if (levelChanged && v.level != s.level - 1)
        v = {s.level - 1, 0, 0};
    else if (!levelChanged)
        v.sessions = s.sessions;
    if (!training::write(who, skill, v))
        return unavailable();
    if (s.locked) {
        s.target = v;
        save();
    }
    readouts[who].at = -1;
    ui::refresh();
}
void toggle(int who, training::Skill skill) {
    auto &s = settings[who][skill];
    if (s.locked && !training::read(who, skill, s.target)) {
        s.locked = false;
        return unavailable();
    }
    save();
    ui::refresh();
}
void editPoints(int who, training::Skill skill) {
    training::Value initial;
    if (!training::read(who, skill, initial))
        return unavailable();
    ui::textInput(i18n::tr(pointLabels[skill]), std::to_string(initial.points), [who, skill, initial](const std::string &raw) {
        const std::string text = util::trim(raw);
        int points = 0;
        if (!wholeNumber(text, points))
            return util::notify("Enter a non-negative whole number.");
        training::Value v;
        if (!training::read(who, skill, v) || v.level != initial.level)
            return unavailable();
        v.points = points;
        if (!training::write(who, skill, v))
            return unavailable();
        auto &s = settings[who][skill];
        if (s.locked) {
            s.target = v;
            save();
        }
        ui::refresh();
    });
}
// Who the player is now, in this file's numbering (0 Jason, 1 Lucia), -1 neither (a model, an NPC).
int playingAs() {
    const int lead = game::lead();  // 1 Jason, 0 Lucia, -1 neither: another model or an NPC is never a lead's ped
    return lead == 1 ? 0 : lead == 0 ? 1 : -1;
}
const Readout &readout(int who) {
    Readout &r = readouts[who];
    const double now = util::now();
    if (r.at >= 0 && now - r.at < kReadoutEvery)
        return r;
    r = Readout{};
    r.at = now;
    training::fitness(who, r.fitness);
    if (playingAs() == who) {
        const Ped p = game::me();
        if (p.valid() && game::exists(p)) {
            r.health = ENTITY::GET_ENTITY_HEALTH(p);
            r.maxHealth = ENTITY::GET_ENTITY_MAX_HEALTH(p, FALSE);
        }
    }
    return r;
}
std::string number(int v) { return v >= 0 ? std::to_string(v) : std::string("-"); }
std::string levels(int who) {
    training::Value str, card, focus;
    if (!(located & (1u << who)) || !training::read(who, training::Strength, str) ||
        !training::read(who, training::Cardio, card) || !training::read(who, training::Focus, focus))
        return std::string();
    return util::fmt("%d / %d / %d", str.level + 1, card.level + 1, focus.level + 1);
}
void healthRows(ui::Menu &m, int who) {
    m.info("Max Health", "Your character's max health. Each strength level adds 10, like the game's workouts.",
           [who] { return number(readout(who).fitness.maxHealth); })
        .info("Max Stamina", "The character's maximum stamina. Each cardio level adds 10, as the game's own workouts do.",
              [who] { return number(readout(who).fitness.maxStamina); })
        .info("Muscle / Weight", "The body the game shows for this character's strength and weight (0 to 100).", [who] {
            const auto &f = readout(who).fitness;
            return number(f.muscle) + " / " + number(f.weight);
        });
    if (playingAs() == who)
        m.info("Health", "Your health right now, and the most it can be.", [who] {
            const auto &r = readout(who);
            return r.health >= 0 && r.maxHealth > 0 ? util::fmt("%d / %d", r.health, r.maxHealth) : std::string("-");
        });
}
// Max Out Training: every skill at its highest regular level (4 in the Fitness app), its progress at zero. A level
// already above that (Lucia's special strength) stays.
void maxOut(int who) {
    int changed = 0;
    bool failed = false;
    for (auto skill : skills) {
        training::Value v;
        if (!training::read(who, skill, v)) {
            failed = true;
            break;
        }
        if (v.level >= training::kTopRegular)
            continue;
        v = {training::kTopRegular, 0, 0};
        if (!training::write(who, skill, v)) {
            failed = true;
            break;
        }
        ++changed;
        auto &s = settings[who][skill];
        if (s.locked)
            s.target = v;  // a lock holds what Max Out set
    }
    if (changed && anyLocked())
        save();
    readouts[who].at = -1;
    if (failed)
        return unavailable();
    util::notify(changed ? "%s: strength, cardio and focus at level 4" : "%s: training is already at the top",
                 i18n::tr(names[who]).c_str());
    ui::refresh();
}
void addSkill(ui::Menu &m, int who, training::Skill skill, training::Value current) {
    auto &s = settings[who][skill];
    s.level = current.level + 1;
    s.sessions = current.sessions;
    m.integer(levelLabels[skill], &s.level, 1, training::highest(who, skill) + 1, 1, "%d",
              "Set the training level. Changing level starts its workout progress at zero.", [=] { change(who, skill, true); });
    if (skill != training::Focus)
        m.integer(skill == training::Strength ? "Strength Workouts" : "Cardio Workouts", &s.sessions, 0, 3, 1, "%d",
                  "Completed workouts within this level. Adjust these without changing level.", [=] { change(who, skill, false); });
    m.action(pointLabels[skill], "Points earned in this level. Enter a whole number. The game decides when you level up.",
             [=] { editPoints(who, skill); })
        .val([=] {
            training::Value v;
            return training::read(who, skill, v) ? std::to_string(v.points) : std::string();
        })
        .toggle(lockLabels[skill], &s.locked,
                "Keep the current level and progress between sessions. Changing a value here updates what's kept.",
                [=] { toggle(who, skill); });
}
} // namespace

int buildMenu() {
    load();
    root = ui::create("Training Levels", "training_levels");
    for (int who = 0; who < 2; ++who) {
        pages[who] = ui::create(names[who], who ? "training_lucia" : "training_jason");
        auto &page = ui::get(pages[who]);
        page.remember = false;
        page.rebuild = [who](ui::Menu &m) {
            training::Value str, card, focus;
            if ((located & (1u << who)) && training::read(who, training::Strength, str) &&
                training::read(who, training::Cardio, card) && training::read(who, training::Focus, focus)) {
                addSkill(m, who, training::Strength, str);
                addSkill(m, who, training::Cardio, card);
                addSkill(m, who, training::Focus, focus);
                m.action("Max Out Training", "Strength, cardio and focus to level 4, the highest workouts give. Max "
                         "health and stamina rise with them.", [who] { maxOut(who); });
            } else {
                m.info("Training data is not ready.", getGameVersion() != KASTCITY_GAME_BUILD
                                                          ? "Training levels require GTA VI game build 1.0.2.1."
                                                          : "Training controls appear when the game loads this character's data.");
                // A stored lock must always be possible to turn off, including on an unsupported build.
                for (auto skill : skills) {
                    auto &s = settings[who][skill];
                    if (s.locked)
                        m.toggle(lockLabels[skill], &s.locked, "Turn off this saved lock.", [=] { toggle(who, skill); });
                }
            }
            m.toggle("No Hunger / Lock Nutrition", &g_lockNutrition[who],
                     "Keeps this character's nutrition balanced and locks body weight grade so they don't become hungry or lose weight.",
                     [who] {
                         if (g_lockNutrition[who] && (located & (1u << who))) training::writeWeight(who, g_targetWeight[who]);
                     })
                .list("Target Weight Grade", &g_targetWeight[who], {"Lean", "Balanced", "Heavy", "Max"},
                      "The weight grade held when Lock Nutrition is enabled (Balanced = 1).",
                      [who] {
                          if (g_lockNutrition[who] && (located & (1u << who))) training::writeWeight(who, g_targetWeight[who]);
                      });
            m.integer("Live Muscle (0-100)", &g_expMuscle[who], 0, 100, 5, "%d",
                      "Experimental: sets the character's muscle attribute directly (even below 40).").exp()
                .integer("Live Weight (0-100)", &g_expWeight[who], 0, 100, 5, "%d",
                         "Experimental: sets the character's weight attribute directly (0 to 100).").exp()
                .action("Apply Live Muscle / Weight",
                        "Experimental: writes Live Muscle and Live Weight to the character and live ped immediately.",
                        [who] {
                            if (training::setMuscleWeight(who, g_expMuscle[who], g_expWeight[who])) {
                                util::notify("Applied Muscle %d / Weight %d", g_expMuscle[who], g_expWeight[who]);
                                ui::refresh();
                            } else {
                                util::notify("Could not apply live muscle/weight now");
                            }
                        }).exp();
            healthRows(m, who);
            m.info("Updating body appearance",
                   "After changing strength, save once and reload that same save to refresh the visible body.");
        };
    }
    ui::get(root).remember = false;
    ui::get(root)
        .link("Jason", pages[0], "Set this character's strength, cardio and focus, or hold the values they have now.")
        .val([] { return levels(0); })
        .link("Lucia", pages[1], "Set this character's strength, cardio and focus, or hold the values they have now.")
        .val([] { return levels(1); });
    return root;
}
void tick(double now) {
    if (!loaded || now < nextCheck)
        return;
    // A character switch with a page open: the live Health row follows whoever you are now.
    static int s_playing = -2;
    const int playingNow = onPage() ? playingAs() : -2;
    if (playingNow != s_playing) {
        if (playingNow != -2 && s_playing != -2)
            ui::refresh();
        s_playing = playingNow;
    }
    unsigned wanted = 0;
    for (int who = 0; who < 2; ++who) {
        if (onPage() && (ui::currentMenu() == root || ui::currentMenu() == pages[who]))
            wanted |= 1u << who;
        if (g_lockNutrition[who]) wanted |= 1u << who;
        for (auto skill : skills)
            if (settings[who][skill].locked)
                wanted |= 1u << who;
    }
    if (!wanted) {
        // Nothing to show or hold: no search (it reads up to 64 MiB of the game). What was found is checked again,
        // cheaply, the next time a page opens or a lock goes on.
        nextCheck = now + 0.1;
        return;
    }
    const unsigned wasReady = located;
    located = training::ready(now, wanted);
    nextCheck = now + ((wanted & ~located) ? 0.03 : 0.75);
    if (wasReady != located)
        util::log("training: available characters: Jason=%d Lucia=%d", int(located & 1u), int((located >> 1) & 1u));
    if (wasReady != located && onPage())
        ui::refresh();
    if (!located)
        return;
    for (int who = 0; who < 2; ++who) {
        if (g_lockNutrition[who] && (located & (1u << who))) {
            int wg = 1; float wc = 0.f;
            if (training::readWeight(who, wg, wc) && (wg != g_targetWeight[who] || wc != 0.0f))
                training::writeWeight(who, g_targetWeight[who]);
        }
    }
    for (int who = 0; who < 2; ++who)
        for (auto skill : skills) {
            auto &s = settings[who][skill];
            const bool showing = onPage() && ui::currentMenu() == pages[who];
            if (!s.locked && !showing)
                continue;
            training::Value v;
            if (!training::read(who, skill, v))
                continue;
            if (s.locked && !(v == s.target) && training::write(who, skill, s.target))
                v = s.target;
            if (showing) {
                s.level = v.level + 1;
                s.sessions = v.sessions;
            }
        }
}
void reset() {
    const bool hadLocks = anyLocked();
    for (auto &character : settings)
        for (auto &setting : character)
            setting.locked = false;
    if (hadLocks)
        save();
    located = 0;
    nextCheck = 0;
    training::forgetLocation();
}
} // namespace trainingMenu
