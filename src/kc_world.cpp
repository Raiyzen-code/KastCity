// KastCity Module: kc_world.cpp
#include "kastcity.h"
#include "version.h"
#include <algorithm>
#include <chrono>

// === KastCity Unit: world ===
namespace world {
namespace {
// ---- world ----
bool g_freeze = false, g_riot = false, g_riotPlayer = false, g_flee = false, g_noCops = false, g_keepClear = false;
bool g_spareMission = true;
int g_traffic = 4, g_peds = 4, g_gravity = 0, g_clearR = 1, g_clearWhat = 0;
const float kDensity[] = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f};
const char* const kDensityNames[] = {"None", "x0.25", "x0.5", "x0.75", "Normal", "x1.5", "x2"};
const float kClearR[] = {25.f, 50.f, 100.f, 250.f};
const char* const kClearNames[] = {"25 m", "50 m", "100 m", "250 m"};
const char* const kClearWhatNames[] = {"Everything", "Peds", "Vehicles"};
const char* const kGravity[] = {"Normal", "Low", "Very Low", "None"};
// CLEAR_AREA takes (position, radius, flags) as in RDR2, whose known flag names include PROJECTILES 0x1,
// visible in game. 0x0B5C0583 is the value gta6master (MIT) passes, taken from a reference trainer; it carries
// the ambient population and projectile bits. Not yet confirmed in game here: the sweep below does the work
// either way, with the deletion KastCity's spawner already uses (tested).
constexpr int kClearAreaFlags = 0x0B5C0583;
std::vector<Entity> g_frozen;
std::vector<Ped> g_rioters;
double g_nextFreeze = 0, g_nextRiot = 0, g_nextKeepClear = 0;
bool g_noTrains = false;  // Traffic Density None switched the game's random trains and boats off (#52)

// ---- what is around you ----
// GTA VI's nearby lists are short (yours holds about 16 entries), so a wide area is found the way Visuals finds it:
// your list, then the lists of up to `hops` peds found, then the people in the vehicles found. Every entry is
// checked to exist and to be within r of you.
struct Area {
    std::vector<Ped> peds;
    std::vector<Vehicle> vehs;
};

template <typename T>
void addOnce(std::vector<T>& v, const T& e, size_t cap) {
    if (!e.valid() || v.size() >= cap) return;
    for (const T& o : v)
        if (o == e) return;
    v.push_back(e);
}

int hopsFor(float r) { return r <= 30.f ? 4 : r <= 60.f ? 10 : r <= 120.f ? 20 : 40; }

Area gather(float r, size_t cap, int hops) {
    Area a;
    const Ped me = game::me();
    if (!game::exists(me)) return a;
    const Vector3 c = game::coords(me);
    const Vehicle mine = game::vehicle();
    auto within = [&](const Entity& e) { return game::exists(e) && game::dist(game::coords(e), c) <= r; };
    auto addPed = [&](const Ped& p) {
        if (p.valid() && p != me && within(p) && !PED::IS_PED_A_PLAYER(p)) addOnce(a.peds, p, cap);
    };
    auto addVeh = [&](const Vehicle& v) {
        if (v.valid() && v != mine && within(v)) addOnce(a.vehs, v, cap);
    };
    for (const Ped& p : game::nearbyPeds(r, int(cap))) addOnce(a.peds, p, cap);
    for (const Vehicle& v : game::nearbyVehicles(r, int(cap))) addOnce(a.vehs, v, cap);
    for (size_t i = 0; i < a.peds.size() && hops > 0 && a.peds.size() < cap; ++i, --hops) {
        const Ped src = a.peds[i];
        if (!game::exists(src)) continue;
        for (const Ped& p : game::pedsNear(src, 64)) addPed(p);
        for (const Vehicle& v : game::vehiclesNear(src, 32)) addVeh(v);
    }
    // Drivers and passengers: the nearby lists don't always carry the people in vehicles (seats -1..2, as Visuals).
    for (const Vehicle& v : a.vehs)
        for (int seat = -1; seat < 3; ++seat) addPed(VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, seat));
    return a;
}

bool inVehicle(const Ped& p, const Vehicle& v) {
    if (!p.valid() || !game::exists(v)) return false;
    for (int seat = -1; seat < 3; ++seat)
        if (Entity(VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, seat)) == p) return true;
    return false;
}

// Left alone by Clear Area, Freeze and Riot: you, your story character while you are another ped (hidden under
// you), your bodyguards and anyone riding with you.
bool yours(const Ped& p, const Vehicle& mine) {
    return p == game::me() || p == game::basePed() || PED::IS_PED_A_PLAYER(p) || bodyguards::isBodyguard(p) ||
           (mine.valid() && inVehicle(p, mine));
}

// A story mission's own character or vehicle. IS_ENTITY_A_MISSION_ENTITY can't tell: in game (2026-12-06) it was
// true for all 18 ordinary peds and vehicles around you, so GTA VI's ambient population is script-owned, and the
// game's CLEAR_AREA spared them all too. The population type tells: GTA V's ePopulationType has 7 = mission and
// 1-5 = the random kinds (permanent, parked, patrol, scenario, ambient). What KastCity spawned is never one.
constexpr uint32_t kPopMission = 7;
bool storyMission(const Entity& e) {
    return g_spareMission && !game::spawnedByKastCity(e) && ENTITY::GET_ENTITY_POPULATION_TYPE(e) == kPopMission;
}

// For the log: how many of each population type, and how many say "mission entity" (one line per Clear Area).
std::string census(const std::vector<Entity>& all) {
    int types[16] = {}, other = 0, mission = 0, ours = 0;
    for (const Entity& e : all) {
        if (!game::exists(e)) continue;
        const uint32_t t = ENTITY::GET_ENTITY_POPULATION_TYPE(e);
        if (t < 16) ++types[t]; else ++other;
        mission += ENTITY::IS_ENTITY_A_MISSION_ENTITY(e) ? 1 : 0;
        ours += game::spawnedByKastCity(e) ? 1 : 0;
    }
    std::string s = "population types";
    for (int t = 0; t < 16; ++t)
        if (types[t]) s += util::fmt(" %d:%d", t, types[t]);
    if (other) s += util::fmt(" other:%d", other);
    return s + util::fmt(", mission-entity flag %d, KastCity's %d", mission, ours);
}

// ---- Clear Area ----
// Kept: you and yours (above), your current and last vehicle and, with Spare Story Missions on, a story mission's
// own peds and vehicles (storyMission). What you spawned with KastCity goes too. A vehicle carrying a kept ped is
// kept with it.
struct Cleared {
    int peds = 0, vehs = 0, kept = 0;
};

// takes your cars; the game's own CLEAR_AREA isn't used; and when only people are swept, the drivers and passengers of
// traffic stay (a car left without its driver would stand in the road).
Cleared clearArea(float r, int what, int hops, bool log = false, bool sweep = false) {
    Cleared out;
    const Ped me = game::me();
    if (!game::exists(me)) return out;
    const Vector3 c = game::coords(me);
    const Vehicle mine = game::vehicle();
    const Vehicle last = PLAYER::GET_PLAYERS_LAST_VEHICLE();
    const bool peds = what != 2, vehs = what != 1;
    // Found before the game's own clear, so what it removes is counted too.
    Area a = gather(r, 400, hops);
    if (log) {
        std::vector<Entity> all(a.peds.begin(), a.peds.end());
        all.insert(all.end(), a.vehs.begin(), a.vehs.end());
        util::log("world: clear %.0f m found %d peds, %d vehicles; %s", r, int(a.peds.size()), int(a.vehs.size()), census(all).c_str());
    }

    if (what == 0 && ui::settings.experimental && !sweep) {
        MISC::CLEAR_AREA(c, r, kClearAreaFlags);
        FIRE::STOP_FIRE_IN_RANGE(c, r);
        GRAPHICS::REMOVE_DECALS_IN_RANGE(c, r);
    }

    auto keptPed = [&](const Ped& p) { return yours(p, mine) || storyMission(p) || (sweep && game::spawnedByKastCity(p)); };
    std::vector<Vehicle> keptVehs;
    for (Vehicle v : a.vehs) {
        if (!game::exists(v)) continue;
        bool keep = v == mine || v == last || storyMission(v) || (sweep && (game::spawnedByKastCity(v) || !vehs));
        for (int seat = -1; seat < 3 && !keep; ++seat) {
            const Ped occ = VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, seat);
            keep = occ.valid() && game::exists(occ) && keptPed(occ);
        }
        if (keep) keptVehs.push_back(v);
    }
    auto inKeptVehicle = [&](const Ped& p) {
        for (const Vehicle& v : keptVehs)
            if (inVehicle(p, v)) return true;
        return false;
    };

    if (peds)
        for (Ped p : a.peds) {
            if (!game::exists(p)) { ++out.peds; continue; }  // the game's clear took it
            if (keptPed(p) || inKeptVehicle(p)) { ++out.kept; continue; }
            if (game::deleteEntity(p)) ++out.peds;
        }
    if (vehs)
        for (Vehicle v : a.vehs) {
            if (!game::exists(v)) { ++out.vehs; continue; }
            if (std::find(keptVehs.begin(), keptVehs.end(), v) != keptVehs.end()) { ++out.kept; continue; }
            // Its driver and passengers go with it (none of them is kept, or the vehicle would be), so nobody is
            // left standing in the road.
            for (int seat = -1; seat < 3; ++seat) {
                Ped occ = VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, seat);
                if (occ.valid() && game::exists(occ) && !PED::IS_PED_A_PLAYER(occ)) game::deleteEntity(occ);
            }
            if (game::deleteEntity(v)) ++out.vehs;
        }
    g_frozen.erase(std::remove_if(g_frozen.begin(), g_frozen.end(), [](const Entity& e) { return !game::exists(e); }), g_frozen.end());
    g_rioters.erase(std::remove_if(g_rioters.begin(), g_rioters.end(), [](const Ped& e) { return !game::exists(e); }), g_rioters.end());
    return out;
}

void clearNow() {
    const Cleared c = clearArea(kClearR[g_clearR], g_clearWhat, hopsFor(kClearR[g_clearR]), true);
    std::string kept = c.kept ? util::fmt(", kept %d (yours or story mission)", c.kept) : std::string();
    if (g_clearWhat == 1) util::notify("Cleared %s: %d peds%s", i18n::tr(kClearNames[g_clearR]).c_str(), c.peds, kept.c_str());
    else if (g_clearWhat == 2) util::notify("Cleared %s: %d vehicles%s", i18n::tr(kClearNames[g_clearR]).c_str(), c.vehs, kept.c_str());
    else util::notify("Cleared %s: %d peds, %d vehicles%s", i18n::tr(kClearNames[g_clearR]).c_str(), c.peds, c.vehs, kept.c_str());
    if (c.peds + c.vehs == 0 && c.kept > 0 && g_spareMission)
        util::notify("Everything here counts as a story mission's: switch off Spare Story Missions to clear it");
    util::log("world: clear %s (%s): %d peds, %d vehicles removed, %d kept, game clear %s", kClearNames[g_clearR],
              kClearWhatNames[g_clearWhat], c.peds, c.vehs, c.kept,
              g_clearWhat == 0 && ui::settings.experimental ? "on" : "off");
}

// SET_MINIMAP_FOW_REVEAL_COORDINATE(point, map) looks `map` up in the fog manager's table and does nothing for a hash
// table holds a single fog map, 0x36548962 (its name isn't known). Reveals on it clear the pause map's fog (checked in
// game, points 20-25 m apart, then the whole map). The cleared fog is kept in the save; the game's only way back,
// RESET_MINIMAP_FOW, fogs the whole map again, explored parts included: so the row asks for a second press.
// Every kFowStep metres over the map's extent, on the worker fiber, a few milliseconds of calls a frame (about 420,000
// points: a time budget instead of #48's fixed 500 a frame, so it's as quick as the frame rate allows without a stutter).
constexpr uint32_t kFogMap = 0x36548962u;
constexpr float kFowStep = 25.f;
// The map's extent: the 1,414 places in locations.txt span x -9832..3147, y -8000..8929; with a margin.
constexpr float kMapX0 = -10500.f, kMapX1 = 3800.f, kMapY0 = -8700.f, kMapY1 = 9600.f;
constexpr double kFrameBudget = 0.004, kConfirmWithin = 4.0;
bool g_revealing = false;
double g_revealAsked = -100;

void revealMap() {
    if (!game::nativeOk(0xA99134918CCB7BFDull)) return util::notify("Reveal Map: this game build doesn't have the native it needs");
    if (g_revealing) return util::notify("Already revealing the map: give it a few seconds");
    const double t = util::now();
    if (t - g_revealAsked > kConfirmWithin) {
        g_revealAsked = t;
        return util::notify("Press Reveal Map again to clear the fog from the whole map. It can't be undone");
    }
    g_revealAsked = -100;
    g_revealing = true;
    util::notify("Revealing the map...");
    jobs::post("Revealing the map", [] {
        const double started = util::now();
        int sent = 0, frames = 0;
        double sliceEnd = util::now() + kFrameBudget;
        for (float y = kMapY0; y <= kMapY1; y += kFowStep)
            for (float x = kMapX0; x <= kMapX1; x += kFowStep) {
                HUD::SET_MINIMAP_FOW_REVEAL_COORDINATE(game::vec(x, y, 0.f), kFogMap);
                if ((++sent & 63) == 0 && util::now() >= sliceEnd) {  // the clock is read every 64 calls
                    WAIT(0);
                    ++frames;
                    sliceEnd = util::now() + kFrameBudget;
                }
            }
        MAP::_SET_MINIMAP_FOW_SHOULD_UPDATE(TRUE, kFogMap);
        util::log("world: reveal map: %d points over %.0f x %.0f m in %.1f s (%d frames)", sent, kMapX1 - kMapX0, kMapY1 - kMapY0,
                  util::now() - started, frames);
        util::notify("Map revealed: open the pause map");
        g_revealing = false;
    });
}

// ---- time & weather ----
float g_speed = 1.0f;
int g_speedPreset = 0;
const float kSpeeds[] = {1.0f, 0.5f, 0.25f, 0.1f};
const char* const kSpeedNames[] = {"1.0x (normal)", "0.5x", "0.25x", "0.1x"};
int g_hour = 12, g_minute = 0;
bool g_clockFrozen = false;

// ---- mission ----
double g_failArmed = 0;

void unfreezeAll() {
    for (Entity& e : g_frozen)
        if (game::exists(e)) ENTITY::FREEZE_ENTITY_POSITION(e, FALSE);
    g_frozen.clear();
}

void stopRiot() {
    for (Ped& p : g_rioters)
        if (game::exists(p)) {
            PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, FALSE);
            TASK::CLEAR_PED_TASKS(p, FALSE, FALSE);
        }
    g_rioters.clear();
}

template <typename T>
std::vector<std::string> names(const T& arr) { return std::vector<std::string>(std::begin(arr), std::end(arr)); }
}  // namespace

bool clockFrozen() { return g_clockFrozen; }
void setClockFrozen(bool on) { g_clockFrozen = on; CLOCK::PAUSE_CLOCK(on ? TRUE : FALSE, FALSE); }

void reset() {
    unfreezeAll();
    stopRiot();
    g_freeze = g_riot = g_flee = g_keepClear = false;
    g_traffic = g_peds = 4;  // the density natives are per frame: not calling them hands density back to the game
    if (g_noTrains) { VEHICLE::SET_RANDOM_TRAINS(TRUE); VEHICLE::SET_RANDOM_BOATS(TRUE); g_noTrains = false; }  // Unload too
    if (g_noCops) { g_noCops = false; PED::SET_CREATE_RANDOM_COPS(TRUE); }
    if (g_gravity != 0) { g_gravity = 0; MISC::SET_GRAVITY_LEVEL(0); }
    if (std::fabs(g_speed - 1.f) > 0.001f) { g_speed = 1.f; MISC::SET_TIME_SCALE(1.0f); }
    weather::reset();
}

// settings on one page, the population on another (their remembered values stay under "world").
int buildWorld(int timeM) {
    int id = ui::create("World", "world");
    const int clearM = ui::create("Clear Area", "world_clear");
    const int popM = ui::create("Traffic & Peds", "world_population");
    ui::get(clearM).rememberAs = "world";
    ui::get(popM).rememberAs = "world";
    ui::get(clearM)
        .action("Clear Area",
                "Removes nearby peds and vehicles, including ones you spawned. Keeps you, your guards, passengers "
                "and your vehicles. Set densities to None to keep it empty.",
                [] { clearNow(); })
        .list("Clear Radius", &g_clearR, names(kClearNames), "How far around you Clear Area and Keep Area Clear reach.")
        .list("Clear What", &g_clearWhat, names(kClearWhatNames),
              "Everything: peds and vehicles (with Experimental Options, fires and debris too). Peds: people only. "
              "Vehicles: vehicles and the people in them.")
        .toggle("Keep Area Clear", &g_keepClear,
                "Clears the area again every 1.5 s while you move (same radius and keeps as Clear Area), silently.")
        .noSave()  // it keeps deleting the people and cars around you: never on by itself at a start (Remember Options)
        .toggle("Spare Story Missions", &g_spareMission,
                "Leaves a story mission's own characters and vehicles alone, so Clear Area can't break the mission.")
        .exp();
    ui::get(popM)
        .list("Traffic Density", &g_traffic, names(kDensityNames),
              "How many new cars the game makes. Cars already there stay (use Clear Area). None also removes traffic "
              "within 100 m every second, never your own.")
        .exp()
        .list("Pedestrian Density", &g_peds, names(kDensityNames),
              "How many new people the game makes. People already there stay (use Clear Area). None also removes "
              "people within 100 m every second, never your own.")
        .exp()
        .toggle("Peds Flee From You", &g_flee, "Every ambient ped runs from you (held every frame).")
        .exp()
        .toggle("No Random Police", &g_noCops,
                "No ambient police are created (patrols). Police sent after a wanted level still come.",
                [] { PED::SET_CREATE_RANDOM_COPS(g_noCops ? FALSE : TRUE); })
        .exp();
    ui::get(id)
        .link("Time & Weather", timeM, "Slow motion, the time of day, every weather type of the game, rain, wind and snow.")
        .link("Clear Area", clearM, "Remove the peds and vehicles around you, how far and which, or keep the area clear.")
        .toggle("Freeze Traffic & Peds", &g_freeze,
                "Freezes every ped and vehicle within 80 m (rechecked every second). Off unfreezes them. Never your "
                "guards or passengers.",
                [] { if (!g_freeze) unfreezeAll(); })
        .noSave()  // Freeze Traffic and Riot Mode never start by themselves (Remember Options)
        .toggle("Riot Mode", &g_riot,
                "Arms the peds around you and sets them on each other (not your guards). Off: they calm down.",
                [] { if (!g_riot) stopRiot(); })
        .noSave()
        .toggle("Riot Includes You", &g_riotPlayer, "Rioters may target you too.")
        .link("Traffic & Peds", popM, "How many cars and people the game creates, peds fleeing from you, no random police.")
        .list("Gravity", &g_gravity, names(kGravity), "World gravity level. Turn Everything Off sets it back to Normal.",
              [] { MISC::SET_GRAVITY_LEVEL(g_gravity); })
        .exp()
        .action("Reveal Map",
                "Clears the fog from the whole pause map. Press twice: it's saved with your game and can't be "
                "undone.",
                [] { revealMap(); });
    return id;
}

// Lab: `area R [FLAGS]` runs only the game's CLEAR_AREA with those flags (default KastCity's) and logs how many of
// the peds and vehicles within R it removed, to settle which flags do what in game.
void labArea(float r, uint32_t flags) {
    const Ped me = game::me();
    if (!game::exists(me)) return util::log("lab: area: no player");
    Area a = gather(r, 400, hopsFor(r));
    std::vector<Entity> all(a.peds.begin(), a.peds.end());
    all.insert(all.end(), a.vehs.begin(), a.vehs.end());
    util::log("lab: area %.0f: %s", r, census(all).c_str());
    MISC::CLEAR_AREA(game::coords(me), r, int(flags));
    int peds = 0, vehs = 0;
    for (const Ped& p : a.peds) peds += !game::exists(p);
    for (const Vehicle& v : a.vehs) vehs += !game::exists(v);
    util::log("lab: area %.0f flags 0x%08X: %d of %d peds, %d of %d vehicles gone", r, flags, peds, int(a.peds.size()), vehs,
              int(a.vehs.size()));
}

int buildTime() {
    int id = ui::create("Time & Weather", "time_weather");
    ui::get(id)
        .list("Slow Motion Preset", &g_speedPreset, names(kSpeedNames), "Game speed presets.", [] { g_speed = kSpeeds[g_speedPreset]; })
        .noSave()  // the game speed and the clock always start as the game has them (Remember Options)
        .real("Game Speed", &g_speed, 0.1f, 1.0f, 0.05f, "%.2fx", "Fine control of game speed (MISC::SET_TIME_SCALE, held every frame).")
        .noSave()
        .integer("Time of Day", &g_hour, 0, 23, 1, "%02d:00", "Scrub the clock: the game follows as you scroll.",
                 [] { CLOCK::SET_CLOCK_TIME(g_hour, g_minute, 0, FALSE); })
        .noSave()
        .integer("Minute", &g_minute, 0, 55, 5, ":%02d", "Fine-tune the minute.", [] { CLOCK::SET_CLOCK_TIME(g_hour, g_minute, 0, FALSE); })
        .noSave()
        .action("Morning 07:00", "", [] { g_hour = 7; g_minute = 0; CLOCK::SET_CLOCK_TIME(7, 0, 0, FALSE); })
        .action("Noon 12:00", "", [] { g_hour = 12; g_minute = 0; CLOCK::SET_CLOCK_TIME(12, 0, 0, FALSE); })
        .action("Sunset 19:00", "", [] { g_hour = 19; g_minute = 0; CLOCK::SET_CLOCK_TIME(19, 0, 0, FALSE); })
        .action("Midnight 00:00", "", [] { g_hour = 0; g_minute = 0; CLOCK::SET_CLOCK_TIME(0, 0, 0, FALSE); })
        .toggle("Freeze Clock", &g_clockFrozen, "Stops time from passing.", [] { CLOCK::PAUSE_CLOCK(g_clockFrozen ? TRUE : FALSE, FALSE); })
        .noSave();
    weather::addItems(id);
    weatherfix::addItems(id);  // 0.13.0: the game's own weather, unstuck on 1.0.2.1
    return id;
}

int buildMission() {
    int id = ui::create("Mission", "mission");
    ui::get(id)
        .action("Force Mission Fail (Wasted)",
                "Fails the active mission the game's way: you get wasted (God Mode turns off first) and get the "
                "retry / skip screen. Press twice.",
                [] {
                    double t = util::now();
                    if (t > g_failArmed) {
                        g_failArmed = t + 3.0;
                        return util::notify("Press Force Mission Fail again within 3 s to confirm");
                    }
                    g_failArmed = 0;
                    player::State before = player::state();
                    player::state().god = false;
                    player::applyOffs(before);
                    ENTITY::SET_ENTITY_HEALTH(game::me(), 0, Entity{}, FALSE, FALSE);
                }).exp()
        .action("Abort Mission Directly",
                "Not possible yet: no native to end a mission has been found. Force Mission Fail works instead.", {}).na()
        .action("Skip to Next Checkpoint", "Not possible yet: no checkpoint native in this build.", {}).na();
    return id;
}

void tick(double now) {
    Ped me = game::me();
    if (!me.valid()) return;
    // Every frame. SET_TIME_SCALE is held while slowed (as ViceMenu does) and set back to 1.0 once.
    static bool s_slowed = false;
    if (std::fabs(g_speed - 1.f) > 0.001f) { MISC::SET_TIME_SCALE(g_speed); s_slowed = true; }
    else if (s_slowed) { MISC::SET_TIME_SCALE(1.0f); s_slowed = false; }

    if (g_traffic != 4) {
        VEHICLE::SET_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[g_traffic]);
        VEHICLE::SET_RANDOM_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[g_traffic]);
        VEHICLE::SET_PARKED_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[g_traffic]);
    }
    if (g_peds != 4) {
        PED::SET_PED_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[g_peds]);
        PED::SET_SCENARIO_PED_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[g_peds]);
        PED::_SET_AMBIENT_PED_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[g_peds]);  // as gta6master holds it too
    }
    if (g_flee) PLAYER::SET_ALL_RANDOM_PEDS_FLEE_THIS_FRAME(me);
    static double s_nextCops = 0;  // a switch, not a per-frame native: held every 0.75 s in case a script turns it back
    if (g_noCops && now >= s_nextCops) { s_nextCops = now + 0.75; PED::SET_CREATE_RANDOM_COPS(FALSE); }
    if (g_keepClear && now >= g_nextKeepClear) {
        g_nextKeepClear = now + 1.5;
        clearArea(kClearR[g_clearR], g_clearWhat, std::max(2, hopsFor(kClearR[g_clearR]) / 2));  // lighter: it repeats
    }

    // called in, and plugin scripts run on about a third of the game's frames (20 ticks a second at 60 fps), so the game
    // kept creating traffic and people on the others. None also switches off the game's random trains and boats, shrinks
    // the range ambient cars are made in, and every second removes the traffic or people that still appeared within 100 m
    // (never you, your cars, bodyguards, story-mission characters or anything KastCity spawned). One sweep for both, and
    // none while Keep Area Clear does the same.
    const bool noTraffic = g_traffic == 0;
    if (noTraffic != g_noTrains) {
        VEHICLE::SET_RANDOM_TRAINS(noTraffic ? FALSE : TRUE);
        VEHICLE::SET_RANDOM_BOATS(noTraffic ? FALSE : TRUE);
        g_noTrains = noTraffic;
    }
    if (noTraffic) VEHICLE::SET_AMBIENT_VEHICLE_RANGE_MULTIPLIER_THIS_FRAME(0.f);
    static double s_nextSweep = 0;
    if ((g_traffic == 0 || g_peds == 0) && !g_keepClear && now >= s_nextSweep) {
        s_nextSweep = now + 1.0;
        clearArea(100.f, g_traffic == 0 && g_peds == 0 ? 0 : g_traffic == 0 ? 2 : 1, 2, false, true);
    }

    weather::tick(now);
    weatherfix::tick(now);

    // Freeze traffic & peds: once a second, freeze whatever is new around you.
    if (g_freeze && now >= g_nextFreeze) {
        g_nextFreeze = now + 1.0;
        auto add = [](const Entity& e) {
            for (const Entity& f : g_frozen) if (f == e) return;
            ENTITY::FREEZE_ENTITY_POSITION(e, TRUE);
            g_frozen.push_back(e);
        };
        const Area a = gather(80.f, 96, 8);
        const Vehicle mine = game::vehicle();
        for (const Ped& p : a.peds)
            if (!yours(p, mine) && !PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE)) add(p);
        for (const Vehicle& v : a.vehs) {
            bool carriesYours = false;
            for (int seat = -1; seat < 3 && !carriesYours; ++seat) {
                const Ped occ = VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, seat);
                carriesYours = occ.valid() && game::exists(occ) && yours(occ, mine);
            }
            if (!carriesYours) add(v);
        }
        g_frozen.erase(std::remove_if(g_frozen.begin(), g_frozen.end(), [](const Entity& e) { return !game::exists(e); }), g_frozen.end());
    }
    // Riot: every 2 s, arm new peds and point each idle one at a random neighbour.
    if (g_riot && now >= g_nextRiot) {
        g_nextRiot = now + 2.0;
        std::vector<Ped> crowd;
        const Vehicle mine = game::vehicle();
        for (const Ped& p : gather(60.f, 32, 6).peds)
            if (crowd.size() < 24 && !yours(p, mine)) crowd.push_back(p);
        for (size_t i = 0; i < crowd.size(); ++i) {
            Ped p = crowd[i];
            if (PED::IS_PED_DEAD_OR_DYING(p, TRUE)) continue;
            bool known = false;
            for (const Ped& r : g_rioters) known = known || r == p;
            if (!known) {
                game::giveWeaponSet(p, int(i % 3));
                PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, TRUE);
                g_rioters.push_back(p);
            }
            Ped target;
            if (g_riotPlayer && rand() % 4 == 0) target = me;
            else if (crowd.size() > 1) target = crowd[(i + 1 + size_t(rand()) % (crowd.size() - 1)) % crowd.size()];
            if (target.valid() && target != p && !PED::IS_PED_IN_COMBAT(p, target)) TASK::TASK_COMBAT_PED(p, target, 0, 0, 0, 0);
        }
        g_rioters.erase(std::remove_if(g_rioters.begin(), g_rioters.end(), [](const Ped& e) { return !game::exists(e); }), g_rioters.end());
    }
}

}  // namespace world

// === KastCity Unit: weather ===
namespace weather {
namespace {

struct Type { const char* id; const char* label; int group; };
#include "weather_types.inc"   // kTypes: every weather type of the game

const int kTypeCount = int(sizeof(kTypes) / sizeof(kTypes[0]));
const char* const kGroupNames[] = {"", "Classic", "Winter", "Spring", "Summer", "Autumn", "Mission Weather"};
const char* const kGroupDesc[] = {
    "",
    "The older weather types the game still has (GTA V style), Sandstorm among them.",
    "The winter versions of the weathers, as the game uses them in winter.",
    "The spring versions of the weathers.",
    "The summer versions of the weathers.",
    "The autumn versions of the weathers.",
    "Weathers made for single story missions.",
};

const char* const kRainNames[] = {"Weather Decides", "None", "Drizzle", "Light Rain", "Rain", "Heavy Rain"};
const char* const kRainMods[] = {nullptr, "w_mod_precip_0", "w_mod_precip_100_drizzle", "w_mod_precip_40_rain",
                                 "w_mod_precip_100_rain", "w_mod_precip_100_heavyrain"};
const char* const kWindNames[] = {"Weather Decides", "Calm", "Breeze", "Windy", "Strong", "Gale"};
const float kWind[] = {-1.0f, 0.0f, 3.0f, 6.0f, 9.0f, 12.0f};

// and ground snow under Snow and Snow Day) is built into lab builds only (build.bat lab, which defines KASTCITY_LAB),
// until it's seen working in game: in Vodka and in darner (15 Dec) every setting was right and nothing lay on the
// level (snow on cars, specks on the grass). KASTCITY_SNOW_GROUND builds it in without the lab (the simulator).
#if defined(KASTCITY_LAB) || defined(KASTCITY_SNOW_GROUND)
constexpr bool kGroundBuiltIn = true;
#else
constexpr bool kGroundBuiltIn = false;
#endif

// Snow: the weather it sits on (it needs one that precipitates), the hail module's strength, the wind, the snow level
struct SnowLevel { const char* name; const char* weather; float hail; float wind; float level; int ground; };
const SnowLevel kSnowLevels[] = {
    {"Off", nullptr, 0.f, -1.f, -0.01f, 0},
    {"Flurries", "am_drizzle", 0.6f, -1.f, 0.4f, 1},
    {"Light", "am_drizzle", 1.0f, -1.f, 0.6f, 2},
    {"Medium", "am_rain", 1.0f, -1.f, 0.8f, 2},
    {"Heavy", "am_heavyrain", 1.0f, -1.f, 1.0f, 3},
    {"Blizzard", "am_heavyrain", 1.0f, 12.f, 1.0f, 3},
    {"Whiteout", "am_heavyrain", 1.0f, 12.f, 1.0f, 4},  // 0.13.0, lab builds: the most of everything (last: left out)
};
const int kSnowCount = int(sizeof kSnowLevels / sizeof kSnowLevels[0]) - (kGroundBuiltIn ? 0 : 1);

std::vector<int> g_main;  // kTypes index of each row of the Weather list
int g_sel = 0;            // the Weather list's position
int g_cur = -1;           // kTypes index in force (any group), -1: the game's own
int g_rain = 0, g_wind = 0, g_snow = 0;  // g_snow: the snow level in force (0 off)
int g_snowSel = 0;        // the Snow list's position
int g_beforeSnow = -1;    // the weather before Snow took over
bool g_keep = false;      // Keep This Weather
uint32_t g_hash = 0;      // what we asked for
uint32_t g_seen = 0;      // the type the game reports for it
uint32_t g_gameHash = 0;  // the game's own weather when KastCity first took over (it's in the cycle)
double g_check = 0;
int g_reapplied = 0;

// Our script timecycle modifier: its hash, strength and the index the game gave it.
uint32_t g_tcHash = 0;
float g_tcStrength = 1.f;
int g_tcIndex = -1;
double g_tcCheck = 0;
int g_tcReapplied = 0;

constexpr uint64_t kSetWeather = 0x01F6A4A5A6E8B0E5ull;
constexpr uint64_t kFrozen = 0x247EEB5028B53208ull;
constexpr uint64_t kForced = 0x0A2C87B322A9F541ull;
constexpr uint64_t kTcTransition = 0x0B7E27F3006D85F6ull;  // SET_TRANSITION_TIMECYCLE_MODIFIER(hash, seconds)

uint32_t forcedPersist() {
    if (!game::nativeOk(kForced)) return 0;
    uint32_t persist = 0, other = 0;
    vh::invoke<void>(kForced, &persist, &other);
    return persist;
}

void force(bool clouds) {
    if (!game::nativeOk(kSetWeather)) return;
    vh::invoke<void>(kSetWeather, g_hash, 1, 1, 0, 0.0f, clouds ? 2 : 0, 0);  // now, persistent; 2: clouds too
}

void setFrozen(bool on) {
    if (game::nativeOk(kFrozen)) vh::invoke<void>(kFrozen, on ? 1 : 0);
}

// ---- the script timecycle modifier (Rain, Snow) ----
void tcApply(float seconds) {
    if (!g_tcHash || !game::nativeOk(kTcTransition)) return;
    vh::invoke<void>(kTcTransition, g_tcHash, seconds);
    GRAPHICS::SET_TIMECYCLE_MODIFIER_STRENGTH(g_tcStrength);
    g_tcIndex = GRAPHICS::GET_TIMECYCLE_MODIFIER_INDEX();
}

void tcSet(const char* name, float strength) {
    g_tcHash = util::joaat(name);
    g_tcStrength = strength;
    g_tcReapplied = 0;
    tcApply(1.0f);
    g_tcCheck = util::now() + 2.0;
    util::log("weather: timecycle module %s (0x%08X) at %.2f, index %d", name, g_tcHash, strength, g_tcIndex);
}

void tcClear() {
    if (!g_tcHash) return;
    // Only ours: another script's modifier (a mission's) is left alone.
    if (GRAPHICS::GET_TIMECYCLE_MODIFIER_INDEX() == g_tcIndex) GRAPHICS::CLEAR_TIMECYCLE_MODIFIER();
    g_tcHash = 0;
    g_tcIndex = -1;
}

// ---- the snow level ----
// Worked out every frame in 0x1F6D020 as `override >= 0 ? override : blend(prev.Snow, next.Snow)`, the override being
// a float at 0xAB46408 that the game starts at -0.01 and never changes, and no native sets. It puts snow on cars and
// specks on grass. KastCity writes it only on 1.0.2.1, after checking the code that reads it.
constexpr uint32_t kSnowReaderRva = 0x01F6D020;   // sub rsp,28h; vmovss xmm0,[rip+08BD93DCh] (-> 0xAB46408)
constexpr uint32_t kSnowOverrideRva = 0x0AB46408;
const uint8_t kSnowReader[] = {0x48, 0x83, 0xEC, 0x28, 0xC5, 0xFA, 0x10, 0x05, 0xDC, 0x93, 0xBD, 0x08};
int g_snowState = 0;  // 0 unchecked, 1 ok, -1 not this build
float* g_snowLevel = nullptr;

// The game's weather type table (read by the hash lookup at 0x1CD5210), for the lab's `wdump`: count at 0xAB45E80,
// array at 0xAB45EB8, 0x38 bytes each: +0x00 name hash, +0x28 the type's data. Remap table: count 0xAB45ED4, pairs
// {from, to} at 0xAB45ED8.
constexpr uint32_t kTypeCountRva = 0x0AB45E80, kTypeArrayRva = 0x0AB45EB8;
constexpr uint32_t kRemapCountRva = 0x0AB45ED4, kRemapArrayRva = 0x0AB45ED8;

bool snowOk() {
    if (g_snowState) return g_snowState > 0;
    g_snowState = -1;
    const uint8_t* base = static_cast<const uint8_t*>(getGameBase());
    if (!base) return false;
    MEMORY_BASIC_INFORMATION mi;
    uint32_t pe = 0, stamp = 0;
    if (!VirtualQuery(base, &mi, sizeof mi) || mi.State != MEM_COMMIT) return false;
    memcpy(&pe, base + 0x3C, 4);
    if (pe < 0x40 || pe > 0x1000) return false;
    memcpy(&stamp, base + pe + 8, 4);
    if (stamp != KASTCITY_GAME_BUILD) { util::log("weather: snow level off: game build %u isn't 1.0.2.1", stamp); return false; }
    if (!VirtualQuery(base + kSnowReaderRva, &mi, sizeof mi) || mi.State != MEM_COMMIT ||
        memcmp(base + kSnowReaderRva, kSnowReader, sizeof kSnowReader) != 0) {
        util::log("weather: snow level off: the snow code isn't where 1.0.2.1 has it");
        return false;
    }
    if (!VirtualQuery(base + kSnowOverrideRva, &mi, sizeof mi) || mi.State != MEM_COMMIT ||
        !(mi.Protect & 0xCC)) {  // PAGE_READWRITE, _WRITECOPY, _EXECUTE_READWRITE, _EXECUTE_WRITECOPY
        util::log("weather: snow level off: its value isn't writable (protect 0x%X)", unsigned(mi.Protect));
        return false;
    }
    g_snowLevel = reinterpret_cast<float*>(const_cast<uint8_t*>(base) + kSnowOverrideRva);
    g_snowState = 1;
    util::log("weather: snow level ready (override now %.2f)", *g_snowLevel);
    return true;
}

bool readMem(uint64_t p, void* out, size_t n) {
    if (p < 0x10000) return false;
    MEMORY_BASIC_INFORMATION mi;
    for (uint64_t q = p & ~0xFFFull; q < p + n; q += 0x1000)
        if (!VirtualQuery(reinterpret_cast<void*>(q), &mi, sizeof mi) || mi.State != MEM_COMMIT ||
            (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(mi.Protect & 0xEE))
            return false;
    memcpy(out, reinterpret_cast<const void*>(p), n);
    return true;
}

bool setSnowLevel(float v) {
    if (!snowOk()) return false;
    *g_snowLevel = v;
    util::log("weather: snow level %.2f (game snow level %.2f)", v, MISC::GET_SNOW_LEVEL());
    return true;
}

// The game has a whole renderer for snow lying on the ground, unused (read in 1.0.2.1, research/weather/SNOW-NOTES.md):
// one object, made at boot (0x5778780 -> 0x5780C90), its pointer at image+0x92E32C8 (0x850 bytes):
//   +0x220 the coverage type, as Red Dead Redemption 2's: 0 primary, 1 secondary (both "secondary_coverage"),
//          2 xmas ("xmas_coverage"), 3 xmas secondary. Only 0 is ever set (0x5780FF0); nothing in this build sets 2.
//   +0x228 CFallenSnowData (common:/data/effects/fallensnow.xml): +0x228 Enabled, +0x230 its eight items (0x40 bytes:
//          SnowIntensity, SnowWrap, ... SnowFadeStart +0x1C, SnowFadeEnd +0x20, ... Threshold +0x2C, NoiseOff +0x30,
//          Season +0x34, Channel +0x38), +0x238 their count.
//   +0x2A0, +0x2A8, +0x2B0 the GPU constant buffers made from the items once, at boot (0x5782540): winter, spring and
//          the third set. The draw (0x3A07860) binds +0x2A0 (types 0, 1) or +0x2B0 (types 2, 3), and +0x2A8.
// Whether it draws at all (0xF6D430): the winter items' furthest fade (210 m) has to be over a limit (0xF6D4E0): 512 m
// for types 0 and 1, so the ground never gets snow there; 0 for the xmas types. That is the switch: type 2 draws
// everywhere, with the third set's thin look (threshold 0.7). Snow on the Ground sets type 2 and points the buffers it
// binds at winter's full cover (Covered and up), and gives the items winter's values pushed out (they're read live for
// the draw's limit and for where feet and wheels sink in). Everything is put back when it's off.
// The second gate (first in-game test, 15 Dec: only grass and verges got speckled white): each frame 0x3A07860 works
// out how much snow has built up from the air temperature at the camera (0x506F480: the timecycle's temperature plus the
// area's), full at 2.5 C or colder, none from 4 C (+0x814 / +0x818), into the per-frame block (0x91651D0); that and
// +0x808 pick the draw with the built-up layer (0x3A083DC). In Leonida it's never cold, so it's always 0. +0x810 set
// skips the temperature (the factor is 1): Snow on the Ground sets +0x810 and +0x808, and puts them back after.
struct FallenItem {
    float intensity, wrap, specInt, roughness, bumpScale, sharpness, normalBlend, fadeStart, fadeEnd, noise1, noise2,
        threshold;
    int32_t noiseOff, season, channel;
    float extra;
};
static_assert(sizeof(FallenItem) == 0x40, "CFallenSnowData item");

struct Ground { const char* name; float level; float wrap; float fadeStart, fadeEnd; bool solid; bool winterLook; };
const Ground kGround[] = {
    {"None", -0.01f, 0.f, 0.f, 0.f, false, false},
    {"Light", 0.5f, 0.f, 0.f, 0.f, false, false},             // the xmas coverage with its own thin look
    {"Covered", 0.85f, 0.7f, 600.f, 800.f, false, true},      // winter's full cover
    {"Deep", 1.0f, 1.0f, 1500.f, 2000.f, true, true},
    {"Extreme", 1.0f, 1.0f, 8000.f, 10000.f, true, true},
};
const int kGroundCount = int(sizeof kGround / sizeof kGround[0]);
const char* const kGroundPicks[] = {"Follow the Snow", "None", "Light", "Covered", "Deep", "Extreme"};

constexpr uint32_t kSnowObjRva = 0x092E32C8;   // the fallen snow renderer (set at 0x57787A5)
constexpr int kTypeOff = 0x220, kEnabledOff = 0x228, kItemsOff = 0x230, kCountOff = 0x238, kBufOff = 0x2A0;
// The third gate (in-game tests in Vodka and darner, 15 Dec: type 2, built up, every setting right, and still nothing on
// the ground): the coverage texture, which says where snow lies. The draw (0x3A07D10) binds the xmas coverage, a texture
// pointer at image+0x9165038 that the streamer fills from asset 0xD90A0D368B5154D6 only while it's empty (0xF6D36C), or
// when there's none the engine's default, image+0xA958670: the 1x1 opaque black made at boot (0x5BFE430, 0xFF000000).
// That asset isn't in 1.0.2.1, so the coverage is black and no snow lies anywhere. Snow on the Ground puts the engine's
// 1x1 white (image+0x9DD6F30, made beside it: 0x5BFE957) in the slot: snow everywhere the shader draws. Only the type's
// set-up (0x3A07550) clears the slot; it's put back when Snow on the Ground is off.
constexpr uint32_t kCoverRva = 0x09165038, kWhiteTexRva = 0x09DD6F30;
struct CodeSig { uint32_t rva; uint8_t n; uint8_t b[24]; };
const CodeSig kSnowCode[] = {
    {0x057787A5, 7, {0x48, 0x89, 0x35, 0x1C, 0xAB, 0xB6, 0x03}},                    // mov [0x92E32C8], rsi
    {0x05780CC4, 7, {0x0F, 0xB7, 0x86, 0x38, 0x02, 0x00, 0x00}},                    // movzx eax, word [rsi+238h]
    {0x05780CD4, 7, {0x48, 0x8B, 0x8E, 0x30, 0x02, 0x00, 0x00}},                    // mov rcx, [rsi+230h]
    {0x03A07AEE, 6, {0x8B, 0x8E, 0x20, 0x02, 0x00, 0x00}},                          // mov ecx, [rsi+220h]
    {0x03A07B06, 8, {0x48, 0x8B, 0x84, 0x06, 0xA0, 0x02, 0x00, 0x00}},              // mov rax, [rsi+rax+2A0h]
    {0x03A07B58, 7, {0x48, 0x8B, 0x86, 0xA8, 0x02, 0x00, 0x00}},                    // mov rax, [rsi+2A8h]
    {0x00F6D5CF, 13, {0x8B, 0x8E, 0x20, 0x02, 0x00, 0x00, 0xC5, 0xF8, 0x28, 0xF0, 0x83, 0xF9, 0x03}},
    {0x05780FF0, 17, {0x83, 0xB9, 0x20, 0x02, 0x00, 0x00, 0x00, 0xC7, 0x81, 0x20, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}},
    {0x03A07550, 11, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x40, 0xC5, 0xF8, 0x57, 0xC0}},  // coverage type set up
    // mov rax, [0x9165038]; test rax, rax; jne; mov rax, [0xA958670]: the coverage texture, the black default without
    {0x03A07D10, 19, {0x48, 0x8B, 0x05, 0x21, 0xD3, 0x75, 0x05, 0x48, 0x85, 0xC0, 0x75, 0x07, 0x48, 0x8B, 0x05, 0x4D, 0x09, 0xF5, 0x06}},
    {0x00F6D36C, 8, {0x48, 0x83, 0x3D, 0xC4, 0x7C, 0x1F, 0x08, 0x00}},              // cmp [0x9165038], 0: fills an empty slot only
    {0x05BFE93D, 10, {0x48, 0xB9, 0xB0, 0x57, 0xFC, 0xD6, 0x0A, 0xB0, 0x74, 0xEF}},  // movabs rcx, the 1x1 white's name
    {0x05BFE957, 7, {0x48, 0x89, 0x05, 0xD2, 0x85, 0x1D, 0x04}},                    // mov [0x9DD6F30], rax: the 1x1 white
};

uint8_t* g_snowObj = nullptr;       // the renderer, once checked
FallenItem* g_fallen = nullptr;     // its eight items
FallenItem g_fallenOrig[8];         // as the game had them
uint64_t g_bufOrig[3] = {};         // its three constant buffers
int32_t g_typeOrig = 0;
uint8_t g_flagsOrig[2] = {};        // +0x808 (the built-up layer) and +0x810 (no temperature) as the game had them
bool g_fallenChanged = false;
int g_fallenState = 0;              // 0 not looked, 1 ready, -1 not this build / not made yet
std::string g_fallenWhy;
int g_groundSel = 0;                // the Snow on the Ground list: 0 follow the snow, else kGround index + 1
int g_groundNow = 0;                // kGround index in force
bool g_winterHeld = false;          // the season held at winter (renderer not usable)
float g_levelNow = -0.01f, g_levelTarget = -0.01f;  // the snow level, eased towards its target
double g_groundCheck = 0;
void* g_testSnowObj = nullptr;      // the simulator's renderer (testFallen)
uint8_t* g_testImage = nullptr;     // the simulator's image (testSnowImage): the coverage slot and the white texture
uint64_t g_coverOrig = 0;           // the coverage slot as the game had it
bool g_coverSet = false;            // the 1x1 white is in it

bool fallenShape(const FallenItem* it) {
    for (int i = 0; i < 8; ++i) {
        const FallenItem& f = it[i];
        if (f.channel != (i & 1) || f.season < 0 || f.season > 3 || f.season != it[i & ~1].season) return false;
        if (!(f.fadeStart > 0.f && f.fadeEnd >= f.fadeStart && f.fadeEnd < 1e6f) || !(f.intensity >= 0.f && f.intensity <= 10.f))
            return false;
    }
    return it[0].season == 0;
}

template <class T> T objAt(int off) { T v; memcpy(&v, g_snowObj + off, sizeof v); return v; }
template <class T> void objSet(int off, T v) { memcpy(g_snowObj + off, &v, sizeof v); }

// The coverage texture: the engine's 1x1 white while there's snow on the ground, the game's own (black) after.
void coverApply(bool on) {
    uint8_t* base = g_testImage ? g_testImage : g_testSnowObj ? nullptr : static_cast<uint8_t*>(getGameBase());
    if (!base) return;
    const uint64_t slot = reinterpret_cast<uint64_t>(base) + kCoverRva;
    uint64_t cur = 0, white = 0;
    if (!readMem(slot, &cur, 8)) return;
    if (!on) {
        if (g_coverSet && readMem(reinterpret_cast<uint64_t>(base) + kWhiteTexRva, &white, 8) && cur == white)
            memcpy(reinterpret_cast<void*>(slot), &g_coverOrig, 8);
        g_coverSet = false;
        return;
    }
    if (!readMem(reinterpret_cast<uint64_t>(base) + kWhiteTexRva, &white, 8) || !white || cur == white) return;
    if (!g_coverSet) util::log("weather: snow on the ground: coverage texture %llX -> the 1x1 white %llX", (unsigned long long)cur,
                               (unsigned long long)white);
    g_coverOrig = cur;  // the game's (0: none streamed, the black default drawn), or what its set-up left
    memcpy(reinterpret_cast<void*>(slot), &white, 8);
    g_coverSet = true;
}

// The renderer, checked: the build, the code that sets and reads each field, then the object itself.
bool fallenReady() {
    if (g_fallenState) return g_fallenState > 0;
    if (g_testSnowObj) {
        g_snowObj = static_cast<uint8_t*>(g_testSnowObj);
    } else {
        if (!snowOk()) { g_fallenState = -1; g_fallenWhy = "1.0.2.1 only"; return false; }
        const uint8_t* base = static_cast<const uint8_t*>(getGameBase());
        for (const CodeSig& c : kSnowCode) {
            uint8_t got[24] = {};
            if (!readMem(reinterpret_cast<uint64_t>(base) + c.rva, got, c.n) || memcmp(got, c.b, c.n) != 0) {
                g_fallenState = -1;
                g_fallenWhy = "the snow renderer's code isn't where 1.0.2.1 has it";
                util::log("weather: snow on the ground off: code at 0x%X differs", c.rva);
                return false;
            }
        }
        uint64_t obj = 0;
        if (!readMem(reinterpret_cast<uint64_t>(base) + kSnowObjRva, &obj, 8) || !obj) {
            g_fallenWhy = "the snow renderer isn't made yet";  // looked at again next time
            return false;
        }
        uint8_t probe[0x2C0];
        if (!readMem(obj, probe, sizeof probe)) { g_fallenWhy = "the snow renderer can't be read"; return false; }
        g_snowObj = reinterpret_cast<uint8_t*>(obj);
    }
    const uint64_t items = objAt<uint64_t>(kItemsOff);
    const uint16_t count = objAt<uint16_t>(kCountOff);
    FallenItem probe[8];
    if (count != 8 || !readMem(items, probe, sizeof probe) || !fallenShape(probe) || !objAt<uint64_t>(kBufOff) ||
        !objAt<uint64_t>(kBufOff + 8) || !objAt<uint64_t>(kBufOff + 16)) {
        g_fallenState = -1;
        g_fallenWhy = "the snow renderer isn't as 1.0.2.1 makes it";
        util::log("weather: snow on the ground off: renderer at %p: %u items at 0x%llX, buffers %llX %llX %llX", g_snowObj, count,
                  (unsigned long long)items, (unsigned long long)objAt<uint64_t>(kBufOff), (unsigned long long)objAt<uint64_t>(kBufOff + 8),
                  (unsigned long long)objAt<uint64_t>(kBufOff + 16));
        g_snowObj = nullptr;
        return false;
    }
    g_fallen = reinterpret_cast<FallenItem*>(items);
    memcpy(g_fallenOrig, g_fallen, sizeof g_fallenOrig);
    for (int i = 0; i < 3; ++i) g_bufOrig[i] = objAt<uint64_t>(kBufOff + 8 * i);
    g_typeOrig = objAt<int32_t>(kTypeOff);
    g_flagsOrig[0] = objAt<uint8_t>(0x808);
    g_flagsOrig[1] = objAt<uint8_t>(0x810);
    g_fallenState = 1;
    util::log("weather: snow on the ground: renderer at %p (coverage type %d, enabled %u, items at %p, buffers %llX %llX %llX)",
              g_snowObj, g_typeOrig, unsigned(objAt<uint8_t>(kEnabledOff)), (void*)g_fallen, (unsigned long long)g_bufOrig[0],
              (unsigned long long)g_bufOrig[1], (unsigned long long)g_bufOrig[2]);
    return true;
}

// The look for one strength (0 none: the game's own, put back).
void fallenApply(int g) {
    if (g_fallenState != 1) return;
    if (!fallenShape(g_fallen)) {  // the renderer was remade (a reload): check it again next time
        util::log("weather: snow on the ground: the renderer changed; checking again");
        g_fallenState = 0;
        g_fallenChanged = false;
        return;
    }
    if (g <= 0) {
        if (g_fallenChanged) {
            memcpy(g_fallen, g_fallenOrig, sizeof g_fallenOrig);
            for (int i = 0; i < 3; ++i) objSet<uint64_t>(kBufOff + 8 * i, g_bufOrig[i]);
            objSet<int32_t>(kTypeOff, g_typeOrig);
            objSet<uint8_t>(0x808, g_flagsOrig[0]);
            objSet<uint8_t>(0x810, g_flagsOrig[1]);
            coverApply(false);
        }
        g_fallenChanged = false;
        return;
    }
    const Ground& k = kGround[g];
    for (int i = 0; i < 8; ++i) {
        FallenItem v = g_fallenOrig[i & 1];  // winter, terrain or props
        v.season = g_fallenOrig[i].season;
        v.channel = g_fallenOrig[i].channel;
        v.extra = g_fallenOrig[i].extra;
        if (k.wrap > 0.f) {
            v.wrap = std::max(v.wrap, k.wrap);
            v.threshold = 0.f;
            v.intensity = std::max(v.intensity, 1.f);
        }
        if (k.fadeEnd > 0.f) {
            v.fadeStart = std::max(v.fadeStart, k.fadeStart);
            v.fadeEnd = std::max(v.fadeEnd, k.fadeEnd);
        }
        if (k.solid) v.noiseOff = 1;
        if (memcmp(&g_fallen[i], &v, sizeof v) != 0) g_fallen[i] = v;
    }
    // The buffers the draw binds: winter's full cover for Covered and up, the game's own (the xmas look) for Light.
    for (int i = 0; i < 3; ++i) {
        const uint64_t want = k.winterLook ? g_bufOrig[0] : g_bufOrig[i];
        if (objAt<uint64_t>(kBufOff + 8 * i) != want) objSet<uint64_t>(kBufOff + 8 * i, want);
    }
    if (objAt<int32_t>(kTypeOff) != 2) objSet<int32_t>(kTypeOff, 2);  // xmas coverage: drawn everywhere
    if (objAt<uint8_t>(0x810) != 1) objSet<uint8_t>(0x810, 1);        // built up whatever the temperature
    if (objAt<uint8_t>(0x808) != 1) objSet<uint8_t>(0x808, 1);        // and drawn with the built-up layer
    coverApply(true);                                                   // and lying everywhere (the coverage white)
    g_fallenChanged = true;
}

std::string nameOf(uint32_t h) {
    if (!h) return "-";
    for (const Type& t : kTypes)
        if (util::joaat(t.id) == h) return t.group >= 2 ? std::string(t.label) + " (" + kGroupNames[t.group] + ")" : t.label;
    char buf[16];
    snprintf(buf, sizeof buf, "0x%08X", h);
    return buf;
}

std::string displayNameOf(uint32_t h) {
    if (!h) return "-";
    for (const Type& t : kTypes)
        if (util::joaat(t.id) == h) {
            std::string out = i18n::tr(t.label);
            if (t.group >= 2) out += " (" + i18n::tr(kGroupNames[t.group]) + ")";
            return out;
        }
    char buf[16];
    snprintf(buf, sizeof buf, "0x%08X", h);
    return buf;
}

int indexOf(const char* id) {
    for (int i = 0; i < kTypeCount; ++i)
        if (!strcmp(kTypes[i].id, id)) return i;
    return -1;
}
}  // namespace

void apply(int i) {
    if (i < 0 || i >= kTypeCount) return;
    const uint32_t before = MISC::GET_NEXT_WEATHER_TYPE_HASH_NAME();
    if (g_cur < 0) g_gameHash = before;  // the game's own weather, to hand back to later
    g_cur = i;
    g_hash = util::joaat(kTypes[i].id);
    g_seen = 0;
    g_reapplied = 0;
    force(true);
    if (g_keep) setFrozen(true);
    const uint32_t prev = MISC::GET_PREV_WEATHER_TYPE_HASH_NAME(), next = MISC::GET_NEXT_WEATHER_TYPE_HASH_NAME();
    if (prev == next && next) g_seen = next;
    const bool refused = next != g_hash && next == before && prev == before;
    util::log("weather: %s (%s 0x%08X): game now 0x%08X -> 0x%08X%s", kTypes[i].label, kTypes[i].id, g_hash, prev, next,
              next == g_hash ? "" : refused ? " (NOT TAKEN: not a loaded weather type)" : " (remapped)");
    if (refused) {
        const std::string msg = util::fmt(i18n::tr("%s isn't a weather this game has loaded").c_str(), displayNameOf(g_hash).c_str());
        util::notify("%s", msg.c_str());
    }
    for (size_t r = 0; r < g_main.size(); ++r)
        if (g_main[r] == i) g_sel = int(r);
    g_check = util::now() + 0.5;
    if (g_tcHash) tcApply(0.5f);  // a weather change can drop the script modifier
}

// The weather back to the game's (not rain, wind or snow).
void releaseWeather() {
    g_keep = false;
    g_cur = -1;
    setFrozen(false);
    MISC::CLEAR_OVERRIDE_WEATHER();
    MISC::CLEAR_WEATHER_TYPE_PERSIST();
    // A forced weather that isn't in the cycle stays persistent after the clear (the cycle stays stopped). Setting a
    // weather that is in the cycle the cycle's way (now, not persistent) ends it: the game's own weather from before
    // KastCity took over, or else the one the clear moved to.
    for (uint32_t h : {g_gameHash, MISC::GET_NEXT_WEATHER_TYPE_HASH_NAME()}) {
        if (!forcedPersist()) break;
        if (h && game::nativeOk(kSetWeather)) vh::invoke<void>(kSetWeather, h, 1, 0, 0, 0.0f, 0, 0);
    }
    if (forcedPersist()) {  // still: a random weather of the cycle, then that one the cycle's way
        MISC::SET_RANDOM_WEATHER_TYPE(FALSE, FALSE);
        const uint32_t h = MISC::GET_NEXT_WEATHER_TYPE_HASH_NAME();
        if (h && game::nativeOk(kSetWeather)) vh::invoke<void>(kSetWeather, h, 1, 0, 0, 0.0f, 0, 0);
    }
    g_gameHash = 0;
}

// Snow on the Ground: what Snow and the list ask for, the snow level eased to it (tick), the look of the game's own
// fallen snow, and winter held where the look can't be set.
int groundWanted() {
    if (!kGroundBuiltIn) return 0;
    return g_groundSel > 0 ? std::min(g_groundSel - 1, kGroundCount - 1) : kSnowLevels[g_snow].ground;
}

void groundUpdate() {
    if (!kGroundBuiltIn) {  // a release build: the snow level as 0.12.1 set it, at once
        g_groundNow = 0;
        g_levelNow = g_levelTarget = kSnowLevels[g_snow].level;
        setSnowLevel(g_levelNow);
        return;
    }
    const int g = groundWanted();
    if (g > 0) fallenReady();
    if (g != g_groundNow) util::log("weather: snow on the ground: %s -> %s (renderer %s)", kGround[g_groundNow].name, kGround[g].name,
                                    g_fallenState == 1 ? "ready" : g_fallenState < 0 ? g_fallenWhy.c_str() : "not made yet");
    g_groundNow = g;
    g_levelTarget = kGround[g].level;
    if (g <= 0 && g_levelNow >= 0.f) { g_levelNow = -0.01f; setSnowLevel(-0.01f); }
    fallenApply(g);
    const bool hold = g > 0 && g_fallenState == -1;
    if (hold != g_winterHeld) {
        g_winterHeld = hold;
        weatherfix::holdSeason(hold ? 0 : -1);
    }
}

void snowOff() {
    g_snowSel = 0;
    if (!g_snow) return;
    g_snow = 0;
    groundUpdate();
    tcClear();
    if (g_wind) { g_wind = 0; MISC::SET_WIND_SPEED(-1.0f); }
    if (g_beforeSnow >= 0) apply(g_beforeSnow);
    else releaseWeather();
    g_beforeSnow = -1;
}

void snowOn(int level) {
    if (level <= 0 || level >= kSnowCount) return snowOff();
    const SnowLevel& s = kSnowLevels[level];
    if (!g_snow) g_beforeSnow = g_cur;
    if (g_rain) g_rain = 0;  // one script modifier: the snow's
    g_snow = g_snowSel = level;
    const int w = indexOf(s.weather);
    if (w >= 0 && g_cur != w) apply(w);
    tcSet("w_mod_misc_hail", s.hail);
    groundUpdate();
    if (!snowOk()) util::log("weather: snow without the snow level (not 1.0.2.1)");
    if (s.wind >= 0.f) { g_wind = 5; MISC::SET_WIND_SPEED(s.wind); }
    else if (g_wind == 5) { g_wind = 0; MISC::SET_WIND_SPEED(-1.0f); }
}

void setRain(int i) {
    if (i < 0 || i >= int(sizeof kRainMods / sizeof kRainMods[0])) return;
    if (g_snow) snowOff();
    g_rain = i;
    if (kRainMods[i]) tcSet(kRainMods[i], 1.f);
    else tcClear();
}

void backToNormal() {
    if (g_snow) snowOff();
    if (g_groundSel || g_groundNow) { g_groundSel = 0; groundUpdate(); }
    tcClear();
    releaseWeather();
    g_rain = g_wind = 0;
    MISC::SET_RAIN(-1.0f);  // up to 0.9.1 the Rain list set this; hand it back too
    MISC::SET_WIND_SPEED(-1.0f);
    util::log("weather: back to the game's (persistent now 0x%08X, next 0x%08X)", forcedPersist(),
              MISC::GET_NEXT_WEATHER_TYPE_HASH_NAME());
}

bool applyName(const std::string& name) {
    for (int i = 0; i < kTypeCount; ++i)
        if (util::lower(name) == kTypes[i].id || util::lower(name) == util::lower(kTypes[i].label)) { apply(i); return true; }
    util::log("weather: no weather type \"%s\"", name.c_str());
    return false;
}

void logState(const char* tag) {
    uint32_t persist = 0, other = 0;
    if (game::nativeOk(kForced)) vh::invoke<void>(kForced, &persist, &other);
    util::log("weather %s: 0x%08X -> 0x%08X (%s), persistent 0x%08X, other 0x%08X, wind %.1f, snow %.2f (override %.2f), "
              "timecycle modifier %d (ours %d)", tag,
              MISC::GET_PREV_WEATHER_TYPE_HASH_NAME(), MISC::GET_NEXT_WEATHER_TYPE_HASH_NAME(),
              nameOf(MISC::GET_NEXT_WEATHER_TYPE_HASH_NAME()).c_str(), persist, other, MISC::GET_WIND_SPEED(),
              MISC::GET_SNOW_LEVEL(), snowOk() ? *g_snowLevel : -99.f, GRAPHICS::GET_TIMECYCLE_MODIFIER_INDEX(), g_tcIndex);
}

void snowLevelLab(float v) { setSnowLevel(v); }

void snowLab(float v) {
    if (v < 0.f) return snowOff();
    int best = 1;
    auto lv = [](int i) { return kGroundBuiltIn ? kGround[kSnowLevels[i].ground].level : kSnowLevels[i].level; };
    for (int i = 1; i < kSnowCount; ++i)
        if (std::fabs(lv(i) - v) < std::fabs(lv(best) - v)) best = i;
    snowOn(best);
}

// Lab `wdump`: the weather types the running game has loaded, the remap table, and the data of the weather now
// shown as floats, to match against weather.xml's <WeatherTypeDatas>.
void dumpTypes() {
    if (!snowOk()) return util::log("weather dump: not on 1.0.2.1");
    const uint64_t base = reinterpret_cast<uint64_t>(getGameBase());
    uint32_t count = 0, rcount = 0;
    uint64_t arr = 0, rarr = 0;
    if (!readMem(base + kTypeCountRva, &count, 4) || !readMem(base + kTypeArrayRva, &arr, 8) || count > 1000)
        return util::log("weather dump: type table unreadable (count %u)", count);
    readMem(base + kRemapCountRva, &rcount, 4);
    readMem(base + kRemapArrayRva, &rarr, 8);
    util::log("weather dump: %u types at 0x%llX, %u remaps", count, (unsigned long long)arr, rcount);
    for (uint32_t i = 0; i < rcount && i < 64; ++i) {
        uint32_t pair[2] = {};
        if (readMem(rarr + i * 8ull, pair, 8)) util::log("weather dump: remap %s -> %s", nameOf(pair[0]).c_str(), nameOf(pair[1]).c_str());
    }
    const uint32_t shown = MISC::GET_NEXT_WEATHER_TYPE_HASH_NAME();
    std::string line;
    for (uint32_t i = 0; i < count; ++i) {
        uint8_t e[0x38] = {};
        if (!readMem(arr + i * 0x38ull, e, sizeof e)) break;
        uint32_t h;
        uint64_t dat;
        memcpy(&h, e, 4);
        memcpy(&dat, e + 0x28, 8);
        line += util::fmt("%u:%s ", i, nameOf(h).c_str());
        if (line.size() > 400) { util::log("weather dump: types %s", line.c_str()); line.clear(); }
        if (h == shown) {
            float f[128] = {};
            if (!readMem(dat, f, sizeof f)) { util::log("weather dump: %s data unreadable", nameOf(h).c_str()); continue; }
            for (int k = 0; k < 128; k += 16) {
                std::string row;
                for (int j = k; j < k + 16; ++j) row += util::fmt(" %g", f[j]);
                util::log("weather dump: %s data +0x%03X:%s", nameOf(h).c_str(), k * 4, row.c_str());
            }
        }
    }
    if (!line.empty()) util::log("weather dump: types %s", line.c_str());
}

bool owned() { return g_cur >= 0 || g_keep || g_snow; }

void reset() {
    if (g_cur >= 0 || g_keep || g_rain || g_wind || g_snow || g_tcHash || g_groundSel || g_groundNow) backToNormal();
}

void fallenLab() {
    fallenReady();
    if (g_fallenState != 1) return util::log("weather lab: snow renderer not ready (%s)", g_fallenWhy.c_str());
    const char* const seasons[] = {"winter", "spring", "third", "fall"};
    for (int i = 0; i < 8; ++i) {
        const FallenItem& f = g_fallen[i];
        util::log("weather lab: fallen %d (%s %s): intensity %.2f wrap %.2f spec %.2f rough %.2f bump %.3f sharp %.3f nblend %.3f "
                  "fade %.0f-%.0f noise %.0f/%.0f threshold %.2f noiseOff %d extra %.2f", i, seasons[f.season & 3],
                  f.channel ? "props" : "terrain", f.intensity, f.wrap, f.specInt, f.roughness, f.bumpScale, f.sharpness, f.normalBlend,
                  f.fadeStart, f.fadeEnd, f.noise1, f.noise2, f.threshold, f.noiseOff, f.extra);
    }
    float limits[2];
    memcpy(limits, g_snowObj + 0x3E8, 8);
    util::log("weather lab: renderer %p: coverage type %d (game's %d), enabled %u, draw limit %.1f / stream limit %.1f, buffers "
              "%llX %llX %llX (game's %llX %llX %llX), flags 808-811 %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X, txd %llX",
              g_snowObj, objAt<int32_t>(kTypeOff), g_typeOrig, unsigned(objAt<uint8_t>(kEnabledOff)), limits[0], limits[1],
              (unsigned long long)objAt<uint64_t>(kBufOff), (unsigned long long)objAt<uint64_t>(kBufOff + 8),
              (unsigned long long)objAt<uint64_t>(kBufOff + 16), (unsigned long long)g_bufOrig[0], (unsigned long long)g_bufOrig[1],
              (unsigned long long)g_bufOrig[2], g_snowObj[0x808], g_snowObj[0x809], g_snowObj[0x80A], g_snowObj[0x80B], g_snowObj[0x80C],
              g_snowObj[0x80D], g_snowObj[0x80E], g_snowObj[0x80F], g_snowObj[0x810], g_snowObj[0x811], (unsigned long long)objAt<uint64_t>(0x840));
    const uint8_t* base = static_cast<const uint8_t*>(getGameBase());
    float frame[36] = {};
    if (base && readMem(reinterpret_cast<uint64_t>(base) + 0x091651B8, frame, sizeof frame))
        util::log("weather lab: per-frame block: %.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f", frame[0], frame[1], frame[2],
                  frame[3], frame[4], frame[5], frame[6], frame[7], frame[8], frame[9]);
    uint64_t cover[3] = {};
    if (base && readMem(reinterpret_cast<uint64_t>(base) + kCoverRva, &cover[0], 8) &&
        readMem(reinterpret_cast<uint64_t>(base) + kWhiteTexRva, &cover[1], 8) && readMem(reinterpret_cast<uint64_t>(base) + 0x0A958670, &cover[2], 8))
        util::log("weather lab: coverage texture %llX (the 1x1 white %llX, the black default %llX; game's %llX, ours %s)",
                  (unsigned long long)cover[0], (unsigned long long)cover[1], (unsigned long long)cover[2], (unsigned long long)g_coverOrig,
                  g_coverSet ? "in" : "not in");
    util::log("weather lab: snow level %.2f (target %.2f), game snow level %.2f, season %s", g_levelNow, g_levelTarget,
              MISC::GET_SNOW_LEVEL(), g_winterHeld ? "held at winter" : "the game's");
}

void fallenSetLab(const std::string& which, const std::string& field, float v) {
    fallenReady();
    if (g_fallenState != 1) return util::log("weather lab: wfset: snow renderer not ready (%s)", g_fallenWhy.c_str());
    if (field == "type") {  // wfset - type N [reinit]: the coverage type; `wfset reinit type N` also runs the game's set-up
        objSet<int32_t>(kTypeOff, int32_t(v));
        g_fallenChanged = true;
#if defined(_WIN32) && defined(_MSC_VER)
        if (which == "reinit" && !g_testSnowObj) {  // the game's own set-up for the type (0x3A07550): textures, streaming
            using Fn = void(__fastcall*)(void*);
            reinterpret_cast<Fn>(static_cast<uint8_t*>(getGameBase()) + 0x03A07550)(g_snowObj);
        }
#endif
        return util::log("weather lab: coverage type %d%s", int32_t(v), which == "reinit" ? " (set up by the game)" : "");
    }
    if (field == "byte" || field == "float") {  // wfset OFFSET byte|float VALUE: one field of the renderer (hex offset)
        const int off = int(strtol(which.c_str(), nullptr, 16));
        if (off < 0 || off > 0x84C) return util::log("weather lab: wfset: offset 0..84C");
        if (field == "byte") objSet<uint8_t>(off, uint8_t(v));
        else objSet<float>(off, v);
        g_fallenChanged = true;
        return util::log("weather lab: renderer +0x%X = %g", off, v);
    }
    if (field == "buf") {  // wfset SLOT buf FROM: the draw's buffer SLOT (0..2) made the game's buffer FROM (0..2)
        const int slot = atoi(which.c_str()), from = int(v);
        if (slot < 0 || slot > 2 || from < 0 || from > 2) return util::log("weather lab: wfset: slot and buffer 0..2");
        objSet<uint64_t>(kBufOff + 8 * slot, g_bufOrig[from]);
        g_fallenChanged = true;
        return util::log("weather lab: buffer slot %d = the game's buffer %d", slot, from);
    }
    static const char* const names[] = {"intensity", "wrap", "spec", "rough", "bump", "sharp", "nblend", "fadestart", "fadeend",
                                        "noise1", "noise2", "threshold", "noiseoff"};
    int f = -1;
    for (int i = 0; i < 13; ++i) if (field == names[i]) f = i;
    if (f < 0) return util::log("weather lab: wfset: no field %s", field.c_str());
    for (int i = 0; i < 8; ++i) {
        if (which != "all" && atoi(which.c_str()) != i) continue;
        if (f == 12) g_fallen[i].noiseOff = int32_t(v);
        else reinterpret_cast<float*>(&g_fallen[i])[f] = v;
    }
    g_fallenChanged = true;
    util::log("weather lab: fallen %s %s = %.3f", which.c_str(), field.c_str(), v);
}

void groundLab(int g) {
    g_groundSel = g <= 0 ? 1 : std::min(g, kGroundCount - 1) + 1;
    groundUpdate();
}

// Simulator only: a renderer standing in for the game's (its eight items, three buffers, coverage type).
void testFallen(void* obj) {
    g_testSnowObj = obj;
    g_snowObj = nullptr;
    g_fallen = nullptr;
    g_fallenState = 0;
}
void testSnowImage(void* image) { g_testImage = static_cast<uint8_t*>(image); g_coverSet = false; }
int testGroundState() { return g_fallenState; }
float testSnowLevelNow() { return g_levelNow; }

// DllMain detach: the game's own fallen snow look and snow level back (memory only, no natives).
void shutdown() {
    if (g_fallenChanged && g_fallenState == 1 && g_snowObj && fallenShape(g_fallen)) {
        memcpy(g_fallen, g_fallenOrig, sizeof g_fallenOrig);
        for (int i = 0; i < 3; ++i) objSet<uint64_t>(kBufOff + 8 * i, g_bufOrig[i]);
        objSet<int32_t>(kTypeOff, g_typeOrig);
        objSet<uint8_t>(0x808, g_flagsOrig[0]);
        objSet<uint8_t>(0x810, g_flagsOrig[1]);
        coverApply(false);
    }
    g_fallenChanged = false;
    if (g_snowState > 0 && g_snowLevel && g_levelNow >= 0.f) *g_snowLevel = -0.01f;
}

void addItems(int menu) {
    // The other groups' submenus first (ui::create can move the menus).
    int sub[7] = {};
    for (int g = 1; g <= 6; ++g) {
        sub[g] = ui::create(kGroupNames[g]);
        for (int i = 0; i < kTypeCount; ++i) {
            if (kTypes[i].group != g) continue;
            const std::string desc = util::fmt(i18n::tr("%s weather (%s).").c_str(), i18n::tr(kGroupNames[g]).c_str(), kTypes[i].id);
            ui::get(sub[g]).action(kTypes[i].label, desc,
                                   [i] { apply(i); })
                .val([i] { return g_cur == i ? i18n::tr("On") : std::string(); });
        }
    }
    const int more = ui::create("More Weather Types");
    for (int g = 1; g <= 6; ++g) ui::get(more).link(kGroupNames[g], sub[g], kGroupDesc[g]);

    std::vector<std::string> names, snowNames;
    g_main.clear();
    for (int i = 0; i < kTypeCount; ++i)
        if (kTypes[i].group == 0) { g_main.push_back(i); names.push_back(kTypes[i].label); }
    for (int i = 0; i < kSnowCount; ++i) snowNames.push_back(kSnowLevels[i].name);  // Whiteout in lab builds only
    ui::get(menu)
        .list("Weather", &g_sel, names, "Sets the weather at once, clouds and all, and it stays: the weather cycle waits.",
              [] { if (g_sel >= 0 && g_sel < int(g_main.size())) apply(g_main[size_t(g_sel)]); })
        .quietRestore()  // the pick comes back; Keep This Weather (if it was on) puts it on again (Remember Options)
        .link("More Weather Types", more, "Every other weather type of the game: classic, seasonal and mission weathers.")
        .toggle("Keep This Weather", &g_keep,
                "Also stops the game's weather updates, and puts the weather back at once if a mission or script "
                "changes it.",
                [] {
                    setFrozen(g_keep);
                    if (g_keep && g_cur < 0) apply(g_main.empty() ? 0 : g_main[size_t(g_sel)]);
                })
        .list("Rain", &g_rain, std::vector<std::string>(std::begin(kRainNames), std::end(kRainNames)),
              "Rain on top of any weather. Weather Decides hands it back. Rain and Snow take turns.",
              [] { setRain(g_rain); })
        .exp()
        .list("Wind", &g_wind, std::vector<std::string>(std::begin(kWindNames), std::end(kWindNames)),
              "Wind speed: trees, flags, waves. Weather Decides hands it back.",
              [] { MISC::SET_WIND_SPEED(kWind[g_wind]); });
    ui::Menu& m = ui::get(menu);
    if (!kGroundBuiltIn) {  // a release build: Snow and Snow Day as 0.12.1 had them
        m.list("Snow", &g_snowSel, snowNames,
               "GTA VI has no falling snow, so this uses its hail effect (white flakes) on a rainy sky, with snow on "
               "cars and grass. Off restores the weather.",
               [] { if (g_snowSel) snowOn(g_snowSel); else snowOff(); })
            .exp()
            .action("Snow Day", "Heavy snow, straight away.", [] { snowOn(4); })
            .exp();
    } else {
    m.list("Snow", &g_snowSel, snowNames,
              "Falling snow (the game's white hail flakes) on a snowy sky, with snow on the ground and cars. "
              "Whiteout adds a gale. Off restores the weather.",
              [] { if (g_snowSel) snowOn(g_snowSel); else snowOff(); })
        .exp()
        .list("Snow on the Ground", &g_groundSel, std::vector<std::string>(std::begin(kGroundPicks), std::end(kGroundPicks)),
              "The game's snow cover on the ground, roofs, trees and cars. Follow the Snow matches the Snow row; "
              "Deep and Extreme reach farther. Builds up over a few seconds.",
              [] { groundUpdate(); })
        .exp()
        .markNew("0.13.0")
        .action("Snow Day", "Heavy snow, straight away, deep on the ground.", [] { snowOn(4); })
        .exp()
        .action("White Christmas", "A blanket of snow on everything to the horizon under light flurries.", [] {
            g_groundSel = 5;  // Extreme
            snowOn(1);
        })
        .exp()
        .markNew("0.13.0")
        .info("Snow Cover Settings", "Whether KastCity has found the game's snow cover settings (looked for the "
              "first time snow settles).", [] {
            if (g_fallenState == 0 && g_groundNow <= 0) return i18n::tr("Not looked for yet");
            fallenReady();
            if (g_fallenState == 1) return i18n::tr(g_fallenChanged ? "Found: snow cover on" : "Found");
            if (g_fallenState < 0) return snowOk() ? i18n::tr("Not found: winter season used") : i18n::tr("1.0.2.1 only");
            return i18n::tr("Not made yet");
        });
    }
    m.action("Lightning Strike", "A lightning flash and thunder, now.", [] { MISC::FORCE_LIGHTNING_FLASH(); })
        .action("Back to Normal Weather", "Hands the weather, rain, wind and snow back to the game.", [] { backToNormal(); })
        .info("Current Weather", "What the game shows now (previous -> next while it changes).", [] {
            const uint32_t prev = MISC::GET_PREV_WEATHER_TYPE_HASH_NAME(), next = MISC::GET_NEXT_WEATHER_TYPE_HASH_NAME();
            return prev == next ? displayNameOf(next) : displayNameOf(prev) + " -> " + displayNameOf(next);
        });
}

// World tick, every frame. Twice a second while Keep This Weather is on (two native reads), and every 2 s while a
// Rain or Snow module is ours (one read): each puts back what the game or a script took away.
void tick(double now) {
    // Snow on the Ground: the search's result, the snow level eased to its target (it builds up), the look kept.
    static double s_last = now;
    const double dt = std::min(0.25, std::max(0.0, now - s_last));
    s_last = now;
    if (g_groundNow > 0 && g_fallenState == 0 && now >= g_groundCheck) groundUpdate();  // the renderer made since
    if (g_groundNow > 0 && snowOk() && g_levelNow != g_levelTarget) {
        if (g_levelNow < 0.f) g_levelNow = 0.f;
        g_levelNow = std::min(g_levelTarget, g_levelNow + float(dt) * 0.12f);  // about 8 s to cover the ground
        if (g_levelNow > g_levelTarget) g_levelNow = g_levelTarget;
        *g_snowLevel = g_levelNow;
    }
    if (g_groundNow > 0 && now >= g_groundCheck) {
        g_groundCheck = now + 3.0;
        if (g_fallenState == 1) fallenApply(g_groundNow);           // kept (a load can put the game's type back)
        if (snowOk() && *g_snowLevel != g_levelNow) *g_snowLevel = g_levelNow;
        if (g_winterHeld) weatherfix::holdSeason(0);                // a loaded save put another season back
    }
    if (g_tcHash && now >= g_tcCheck) {
        g_tcCheck = now + 2.0;
        const int idx = GRAPHICS::GET_TIMECYCLE_MODIFIER_INDEX();
        if (idx != g_tcIndex) {
            tcApply(0.5f);
            if (++g_tcReapplied <= 10 || g_tcReapplied % 100 == 0)
                util::log("weather: timecycle module 0x%08X put back (was index %d, now %d)", g_tcHash, idx, g_tcIndex);
        }
    }
    if (g_cur < 0 || !g_keep || now < g_check) return;
    g_check = now + 0.5;
    const uint32_t prev = MISC::GET_PREV_WEATHER_TYPE_HASH_NAME(), next = MISC::GET_NEXT_WEATHER_TYPE_HASH_NAME();
    if (!g_seen && prev == next && next) g_seen = next;
    const uint32_t want = g_seen ? g_seen : g_hash;
    if (prev == want && next == want) return;
    force(false);
    setFrozen(true);
    if (++g_reapplied <= 20 || g_reapplied % 100 == 0)
        util::log("weather: kept %s: the game had 0x%08X -> 0x%08X, put back (%d)", kTypes[g_cur].label, prev, next, g_reapplied);
}
}  // namespace weather

// === KastCity Unit: weatherfix ===
namespace weatherfix {
namespace {

// ---- the game's weather state (Xbox 1.0.2.1), each address checked against the instruction that uses it ----
constexpr uint32_t kForced = 0x0AB461CC;        // i32: the forced (persistent) weather type, -1 none
constexpr uint32_t kFrozen = 0x0AB461D0;        // u8: _SET_WEATHER_TYPE_FROZEN
constexpr uint32_t kOver = 0x0AB461B0;          // i32: the type of a timed change in progress, -1 none
constexpr uint32_t kStayAfter = 0x0AB461C5;     // u8: the timed change becomes the forced weather when it ends
constexpr uint32_t kReleasing = 0x0AB461C6;     // u8: a release back to the cycle in progress
constexpr uint32_t kHold = 0x0AB461C8;          // i32: hold the slot until (game seconds since 1970), 0 none
constexpr uint32_t kScripted = 0x0AB461E8;      // i32: a scripted weather change in progress, -1 none
constexpr uint32_t kOverride = 0x0AB46418;      // i32: SET_OVERRIDE_WEATHER, -1 none
constexpr uint32_t kDayOffset = 0x0AB46140;     // i32: the schedule's day offset
constexpr uint32_t kTimeOffset = 0x0AB46144;    // f32: the schedule's time-of-day offset (a fraction of a day)
constexpr uint32_t kSets = 0x0AB46538;          // ptr: the seasons, 0x18 bytes each (+0 name hash, +8 parts, +0x10 count)
constexpr uint32_t kSetCount = 0x0AB46540;      // u16
constexpr uint32_t kActiveSet = 0x0AB46548;     // u32: the season now (0 winter .. 3 autumn)
constexpr uint32_t kActiveCycle = 0x0AB4654C;   // u32: its part (0 early, 1 late); parts are 0x28 bytes (+0 name hash)
constexpr uint32_t kCondSlots = 0x09DF7A28;     // u32: the story condition set's slot count (a power of two)
constexpr uint32_t kCondTable = 0x09DF7A30;     // ptr: its slots, 12 bytes each, +0 the condition's hash (0 empty)
constexpr uint32_t kActivity = 0x09E40E38;      // u8: set by native 0x37A6A63FE57FA549 (an activity or mission)
constexpr uint32_t kMission = 0x098F84A8;       // u8: SET_MISSION_FLAG / GET_MISSION_FLAG
constexpr uint32_t kAtmosMgr = 0x0856E340;      // ptr: the atmosphere presets (+4: how many are active)

struct Ref { uint32_t insn; uint8_t dispAt, len; uint32_t target; };
const Ref kRefs[] = {
    {0x02370F62, 2, 7, kFrozen},  {0x02370F9B, 2, 7, kForced},     {0x02370FA8, 2, 6, kActiveSet},
    {0x02370FAE, 3, 7, kSets},    {0x02370FB5, 2, 6, kActiveCycle}, {0x02371055, 2, 10, kHold},
    {0x02371079, 2, 6, kOverride}, {0x02370976, 2, 6, kScripted},   {0x02370ECF, 2, 6, kOver},
    {0x02370EEC, 3, 7, kStayAfter}, {0x02370E28, 2, 7, kReleasing}, {0x023710A9, 2, 6, kDayOffset},
    {0x023710C3, 4, 8, kTimeOffset}, {0x02370891, 4, 8, kSetCount}, {0x000FCE84, 3, 7, kCondSlots},
    {0x000FCE93, 3, 7, kCondTable}, {0x03E95DE0, 2, 6, kActivity},  {0x03EB0740, 2, 6, kMission},
    {0x017F9695, 3, 7, kAtmosMgr},
};

// SET_WEATHER_TYPE's timed change: `mov ecx,eax; mov r8b,1; call 0x2370EB0`, the script's "stay" in ebx (mov ebx,r8d).
constexpr uint32_t kPatchRva = 0x03E95141;
const uint8_t kPatchOld[] = {0x41, 0xB0, 0x01};  // mov r8b, 1
const uint8_t kPatchNew[] = {0x41, 0x88, 0xD8};  // mov r8b, bl
constexpr uint32_t kStayArgRva = 0x03E950FF;     // 44 89 C3: mov ebx, r8d
constexpr uint32_t kTimedCallRva = 0x03E95144;   // E8 -> 0x2370EB0
constexpr uint32_t kTimedChangeRva = 0x02370EB0;

constexpr uint64_t kSetSeason = 0xA1AFF1EBFAAD1345ull;    // (season name hash, part name hash) -> 0x2370890
constexpr uint64_t kSetWeather = 0x01F6A4A5A6E8B0E5ull;
constexpr uint64_t kFreeze = 0x247EEB5028B53208ull;
constexpr uint64_t kClockEpoch = 0xED1BC94D87027417ull;   // VI_GET_CLOCK_EPOCH_SECONDS: the clock, seconds since 1970

// The story conditions that start each season (VI-Patch, lowbit, larp-weather-fix), latest first. Rank = season * 2 + part.
struct Stage { uint32_t cond; int rank; };
const Stage kStages[] = {{0x98175B29u, 6}, {0x47B03A5Cu, 4}, {0x35C1167Eu, 3}, {0x63F7F2EBu, 2}, {0x01612DBBu, 1}};
const char* const kRankNames[] = {"Early Winter", "Late Winter", "Early Spring", "Late Spring",
                                  "Early Summer", "Late Summer", "Early Autumn", "Late Autumn"};
const char* const kSeasonPicks[] = {"Follow the Story", "Early Winter", "Late Winter", "Early Spring", "Late Spring",
                                    "Early Summer", "Late Summer", "Early Autumn", "Late Autumn"};

constexpr double kAfterMission = 20.0, kAfterLoad = 30.0, kAnyTime = 180.0, kRecent = 600.0;

int g_state = 0;  // 0 unchecked, 1 ready, -1 not available (g_why)
std::string g_why;
uint8_t* g_base = nullptr;
void* g_testBase = nullptr;  // the simulator's stand-in for the game (testUseImage)
bool g_on = false, g_letGo = true, g_timedFix = true;
int g_seasonPick = 0;
bool g_patched = false;    // our three bytes are in
bool g_patchSeen = false;  // the bytes were already mov r8b,bl (another weather fix)
bool g_patchFail = false;  // the bytes couldn't go in: not tried again each pass (it logged and checked every half second)
double g_holdLog = -1e9;

double g_next = 0, g_readyAt = 0;
double g_missionEnd = -1e9, g_loadEnd = -1e9;
bool g_wasBusy = false, g_wasFaded = false;
int64_t g_lastEpoch = 0;
double g_epochChanged = -1e9;
double g_held = 0;           // seconds a leftover lock has stood in free roam (the clock running)
uint64_t g_heldKey = ~0ull;  // the lock it was (forced type, frozen, override)
int g_seasons = 0, g_releases = 0, g_holds = 0;
std::string g_last;  // the last thing the fix did, for the menu
double g_lastAt = 0;
double g_nextSeason = 0;  // the next season try
double g_lastTick = 0;
double g_setTimes[8] = {};  // when the last eight seasons were set (a season set reloads the weather: never in a loop)
int g_setCount = 0;
double g_setPause = 0;
int g_slowLogs = 0;
int g_holdRank = -1, g_holdPrev = -1;  // a season KastCity's snow holds (winter), and the one before it

template <class T> T rd(uint32_t rva) { T v; memcpy(&v, g_base + rva, sizeof v); return v; }
template <class T> void wr(uint32_t rva, T v) { memcpy(g_base + rva, &v, sizeof v); }

// and the story's condition table is read up to five times a pass; under Wine that costs milliseconds each time. The
// pages the game's own tables sit on don't come and go, so a page found readable is trusted for 2 seconds.
bool readable(uint64_t p, size_t n) {
    if (p < 0x10000) return false;
    static uint64_t s_page[8];
    static double s_until[8];
    static int s_next = 0;
    const double now = util::now();
    MEMORY_BASIC_INFORMATION mi;
    for (uint64_t q = p & ~0xFFFull; q < p + n; q += 0x1000) {
        bool known = false;
        for (int i = 0; i < 8 && !known; ++i) known = s_page[i] == q && now < s_until[i];
        if (known) continue;
        if (!VirtualQuery(reinterpret_cast<void*>(q), &mi, sizeof mi) || mi.State != MEM_COMMIT ||
            (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(mi.Protect & 0xEE))
            return false;
        s_page[s_next] = q;
        s_until[s_next] = now + 2.0;
        s_next = (s_next + 1) & 7;
    }
    return true;
}

bool readAt(uint64_t p, void* out, size_t n) {
    if (!readable(p, n)) return false;
    memcpy(out, reinterpret_cast<const void*>(p), n);
    return true;
}

bool writeCode(uint32_t rva, const uint8_t* bytes, size_t n) {
    void* at = g_base + rva;
#if defined(_WIN32) && defined(_MSC_VER)
    DWORD old = 0;
    if (!VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old)) return false;
    bool ok = true;
    __try {
        memcpy(at, bytes, n);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ok = false;
    }
    DWORD tmp = 0;
    VirtualProtect(at, n, old, &tmp);
    FlushInstructionCache(GetCurrentProcess(), at, n);
    return ok;
#else
    memcpy(at, bytes, n);
    return true;
#endif
}

// Every address above checked in the running game: the build, then each instruction that uses one.
bool ready() {
    if (g_state) return g_state > 0;
    g_state = -1;
    g_base = static_cast<uint8_t*>(g_testBase ? g_testBase : getGameBase());
    if (!g_base || !readable(reinterpret_cast<uint64_t>(g_base), 0x400)) { g_why = "the game isn't found"; return false; }
    uint32_t pe = 0, stamp = 0;
    memcpy(&pe, g_base + 0x3C, 4);
    if (pe < 0x40 || pe > 0x1000) { g_why = "the game isn't found"; return false; }
    memcpy(&stamp, g_base + pe + 8, 4);
    if (stamp != KASTCITY_GAME_BUILD) {
        g_why = "only for " KASTCITY_GAME_BUILD_STR " (Rockstar fixed the weather in 1.0.2.2)";
        util::log("weather fix: off: game build %u isn't %s", stamp, KASTCITY_GAME_BUILD_STR);
        return false;
    }
    for (const Ref& r : kRefs) {
        int32_t disp = 0;
        if (!readable(reinterpret_cast<uint64_t>(g_base) + r.insn, r.len) ||
            !readable(reinterpret_cast<uint64_t>(g_base) + r.target, 8)) {
            g_why = "the weather code isn't where 1.0.2.1 has it";
            util::log("weather fix: off: 0x%X or 0x%X unreadable", r.insn, r.target);
            return false;
        }
        memcpy(&disp, g_base + r.insn + r.dispAt, 4);
        if (uint32_t(int64_t(r.insn) + r.len + disp) != r.target) {
            g_why = "the weather code isn't where 1.0.2.1 has it";
            util::log("weather fix: off: the instruction at 0x%X points at 0x%llX, not 0x%X", r.insn,
                      (unsigned long long)(int64_t(r.insn) + r.len + disp), r.target);
            return false;
        }
    }
    if (!game::nativeOk(kSetSeason) || !game::nativeOk(kSetWeather) || !game::nativeOk(kClockEpoch)) {
        g_why = "a weather native is missing";
        util::log("weather fix: off: native missing (season %d, weather %d, clock %d)", game::nativeOk(kSetSeason) ? 1 : 0,
                  game::nativeOk(kSetWeather) ? 1 : 0, game::nativeOk(kClockEpoch) ? 1 : 0);
        return false;
    }
    g_state = 1;
    util::log("weather fix: ready on %s (season %u part %u, forced %d, frozen %u, timed %d, hold %d)",
              KASTCITY_GAME_BUILD_STR, rd<uint32_t>(kActiveSet), rd<uint32_t>(kActiveCycle), rd<int32_t>(kForced),
              unsigned(rd<uint8_t>(kFrozen)), rd<int32_t>(kOver), rd<int32_t>(kHold));
    return true;
}

// ---- Timed Weather Ends Properly: the three bytes ----
bool patchContextOk() {
    static const uint8_t stay[] = {0x44, 0x89, 0xC3};
    int32_t rel = 0;
    if (!readable(reinterpret_cast<uint64_t>(g_base) + kStayArgRva, 0x50)) return false;
    memcpy(&rel, g_base + kTimedCallRva + 1, 4);
    return memcmp(g_base + kStayArgRva, stay, 3) == 0 && g_base[kPatchRva - 2] == 0x89 && g_base[kPatchRva - 1] == 0xC1 &&
           g_base[kTimedCallRva] == 0xE8 && uint32_t(int64_t(kTimedCallRva) + 5 + rel) == kTimedChangeRva;
}

void setPatch(bool on) {
    if (g_state <= 0) return;
    if (on && !g_patched) {
        if (!patchContextOk()) { g_patchFail = true; util::log("weather fix: timed weather left as it is: the code around it isn't 1.0.2.1's"); return; }
        if (memcmp(g_base + kPatchRva, kPatchNew, 3) == 0) {
            if (!g_patchSeen) util::log("weather fix: timed weather is already fixed (another weather fix is on)");
            g_patchSeen = true;
            return;
        }
        if (memcmp(g_base + kPatchRva, kPatchOld, 3) != 0) { g_patchFail = true; util::log("weather fix: timed weather: unexpected bytes, left alone"); return; }
        g_patched = writeCode(kPatchRva, kPatchNew, 3);
        if (!g_patched) g_patchFail = true;
        util::log("weather fix: timed weather now ends as the script asked (%s)", g_patched ? "patched" : "FAILED");
    } else if (!on && g_patched) {
        if (memcmp(g_base + kPatchRva, kPatchNew, 3) == 0) writeCode(kPatchRva, kPatchOld, 3);
        g_patched = false;
        util::log("weather fix: timed weather back as the game has it");
    }
}

// ---- the story's season ----
int condState(uint32_t h) {  // 1 set, 0 not, -1 unreadable
    const uint32_t slots = rd<uint32_t>(kCondSlots);
    const uint64_t table = rd<uint64_t>(kCondTable);
    if (!slots) return 0;
    if (slots & (slots - 1) || slots > (1u << 22)) return -1;
    const uint32_t mask = slots - 1;
    for (uint32_t i = h & mask, n = 0; n < slots; ++n, i = (i + 1) & mask) {
        uint32_t e = 0;
        if (!readAt(table + uint64_t(i) * 12, &e, 4)) return -1;  // only the slots looked at, not the whole table
        if (e == h) return 1;
        if (!e) return 0;
    }
    return 0;
}

int storyRankNow() {
    for (const Stage& s : kStages) {
        const int st = condState(s.cond);
        if (st < 0) return -1;
        if (st) return s.rank;
    }
    return 0;
}

// The story changes slowly: read it again at most every 5 seconds (the menu's row asks every frame).
int g_story = -1;
double g_storyAt = -1e9;
int storyRank() {
    const double now = util::now();
    if (now - g_storyAt >= 5.0 || now < g_storyAt) { g_story = storyRankNow(); g_storyAt = now; }
    return g_story;
}

int seasonRank() {
    const uint32_t s = rd<uint32_t>(kActiveSet), c = rd<uint32_t>(kActiveCycle);
    return s < 4 && c < 2 ? int(s * 2 + c) : -1;
}

// The season's and its part's name hashes, from the game's own tables.
bool rankHashes(int rank, uint32_t* set, uint32_t* cycle) {
    const uint16_t count = rd<uint16_t>(kSetCount);
    const uint64_t sets = rd<uint64_t>(kSets);
    if (rank < 0 || rank > 7 || count < 4 || count > 16) return false;
    uint8_t e[0x18];
    if (!readAt(sets + uint64_t(rank / 2) * 0x18, e, sizeof e)) return false;
    uint64_t parts = 0;
    uint16_t n = 0;
    memcpy(set, e, 4);
    memcpy(&parts, e + 8, 8);
    memcpy(&n, e + 0x10, 2);
    if (n < 2 || n > 16 || !readAt(parts + uint64_t(rank % 2) * 0x28, cycle, 4)) return false;
    return *set && *cycle;
}

bool setSeason(int rank, const char* why, bool counted = true) {
    uint32_t set = 0, cycle = 0;
    const int before = seasonRank();
    if (!rankHashes(rank, &set, &cycle)) { util::log("weather fix: no season %d in the game's tables", rank); return false; }
    vh::invoke<void>(kSetSeason, set, cycle);
    const int after = seasonRank();
    util::log("weather fix: season %s -> %s (%s; 0x%08X / 0x%08X)%s", before >= 0 ? kRankNames[before] : "?",
              after >= 0 ? kRankNames[after] : "?", why, set, cycle, after == rank ? "" : " NOT TAKEN");
    if (after != rank) return false;
    if (!counted) return true;
    ++g_seasons;
    g_last = util::fmt(i18n::tr("Season set to %s").c_str(), i18n::tr(kRankNames[rank]).c_str());
    g_lastAt = util::now();
    return true;
}

// ---- free roam and the locks ----
bool busy() {  // a mission, an activity, or an atmosphere preset of one
    if (rd<uint8_t>(kMission) || rd<uint8_t>(kActivity)) return true;
    const uint64_t mgr = rd<uint64_t>(kAtmosMgr);
    uint32_t presets = 0;
    return mgr && readAt(mgr + 4, &presets, 4) && presets > 0 && presets < 1000;
}

int64_t shiftedNow(int64_t epoch) {
    return epoch + int64_t(rd<int32_t>(kDayOffset)) * 86400 + int64_t(rd<float>(kTimeOffset) * 86400.f);
}

uint64_t lockKey() {
    const int32_t forced = rd<int32_t>(kForced), over = rd<int32_t>(kOverride);
    const bool frozen = rd<uint8_t>(kFrozen) != 0;
    if (forced < 0 && over < 0 && !frozen) return 0;
    return (uint64_t(uint32_t(forced)) << 32) ^ (uint64_t(uint32_t(over)) << 1) ^ (frozen ? 1 : 0) ^ 0x8000000000000000ull;
}

// Hands the weather back to the cycle the game's own way. Only what is still held is touched.
void letGo(const char* why) {
    const int32_t forced0 = rd<int32_t>(kForced), override0 = rd<int32_t>(kOverride);
    const bool frozen0 = rd<uint8_t>(kFrozen) != 0;
    if (frozen0) vh::invoke<void>(kFreeze, 0);
    if (override0 >= 0) MISC::CLEAR_OVERRIDE_WEATHER();
    if (rd<int32_t>(kOver) != -1 && rd<uint8_t>(kStayAfter)) wr<uint8_t>(kStayAfter, 0);  // a change in progress ends free
    if (rd<int32_t>(kForced) >= 0) MISC::CLEAR_WEATHER_TYPE_PERSIST();  // back into the cycle at that weather, or a cycle weather
    // Still forced with no change under way: the weather isn't in this season's days. The one shown now, set the
    // cycle's way (now, not kept), ends it once it's a weather of the cycle.
    if (rd<int32_t>(kForced) >= 0 && rd<int32_t>(kOver) == -1) {
        const uint32_t h = MISC::GET_NEXT_WEATHER_TYPE_HASH_NAME();
        if (h) vh::invoke<void>(kSetWeather, h, 1, 0, 0, 0.0f, 0, 0);
    }
    const int32_t forced1 = rd<int32_t>(kForced);
    util::log("weather fix: let go of %s weather (%s): forced %d -> %d, override %d -> %d, frozen %d -> %u, timed change %d",
              forced0 >= 0 || override0 >= 0 || frozen0 ? "a stuck" : "no", why, forced0, forced1, override0,
              rd<int32_t>(kOverride), frozen0 ? 1 : 0, unsigned(rd<uint8_t>(kFrozen)), rd<int32_t>(kOver));
    ++g_releases;
    g_last = i18n::tr("Let go of a stuck weather");
    g_lastAt = util::now();
    g_held = 0;
    g_heldKey = ~0ull;
}

std::string ago(double t) {
    const int s = int(util::now() - t);
    return s < 60 ? util::fmt(i18n::tr("%d s ago").c_str(), s) : util::fmt(i18n::tr("%d min ago").c_str(), s / 60);
}

// ---- the menu's status rows ----
std::string statusText() {
    if (!g_on) return i18n::tr("Off");
    if (!ready()) return i18n::tr("Not available");
    if (busy()) return i18n::tr("Waiting: a mission or activity has the weather");
    if (rd<int32_t>(kScripted) != -1) return i18n::tr("Waiting: a scripted weather change");
    if (g_holdRank >= 0) return i18n::tr("Waiting: Snow on the Ground holds winter");
    if (weather::owned()) return i18n::tr("Waiting: your Time & Weather settings are in force");
    return i18n::tr("Working");
}

std::string lockText() {
    if (!ready()) return "-";
    const int32_t forced = rd<int32_t>(kForced), over = rd<int32_t>(kOverride), timed = rd<int32_t>(kOver);
    const bool frozen = rd<uint8_t>(kFrozen) != 0;
    if (weather::owned() && (forced >= 0 || frozen)) return i18n::tr("KastCity's weather");
    if (forced < 0 && over < 0 && !frozen) return timed != -1 ? i18n::tr("Changing") : i18n::tr("None: following the season");
    if (!g_on || !g_letGo || g_held <= 0) return i18n::tr("Held by a script");
    return util::fmt(i18n::tr("Held by a script for %d s").c_str(), int(g_held));
}
}  // namespace

bool on() { return g_on; }

void addItems(int timeMenu) {
    const int id = ui::create("Fix Game Weather", "weather_fix");
    ui::get(id)
        .toggle("Fix Game Weather", &g_on,
                "The game's weather is stuck on 1.0.2.1: always winter, and mission weather lingers for hours. This "
                "moves the season with your story and frees stuck weather, in free roam only.",
                [] {
                    if (g_on && !ready()) {
                        util::notify("Fix Game Weather isn't available: %s", i18n::tr(g_why.c_str()).c_str());
                        g_on = false;
                        return;
                    }
                    g_readyAt = util::now() + 5.0;
                    g_storyAt = -1e9;
                    g_lastTick = 0;
                    g_patchFail = false;
                    setPatch(g_on && g_timedFix);
                    g_held = 0;
                    g_heldKey = ~0ull;
                    util::log("weather fix: %s", g_on ? "on" : "off");
                })
        .exp()
        .list("Season", &g_seasonPick, std::vector<std::string>(std::begin(kSeasonPicks), std::end(kSeasonPicks)),
              "Follow the Story moves the season to where your story is (saves start in early winter). Or pick a "
              "season and keep it. Summer and autumn bring the most rain.",
              [] { g_nextSeason = util::now() + 1.0; })  // once you stop scrolling, not each season on the way
        .toggle("Let Go of Stuck Weather", &g_letGo,
                "Weather a mission left forced goes back to the normal cycle in free roam (20 s after a mission, 30 "
                "s after loading, 3 min otherwise). Never during missions.")
        .toggle("Timed Weather Ends Properly", &g_timedFix,
                "Timed weather a script sets ends when it should instead of staying for good (a 3-byte fix, undone "
                "when this is off).",
                [] { g_patchFail = false; setPatch(g_on && g_timedFix); })
        .action("Let Go of Stuck Weather Now", "Hands a forced weather back to the weather cycle now (not during a mission).",
                [] {
                    if (!ready()) return util::notify("Fix Game Weather isn't available: %s", i18n::tr(g_why.c_str()).c_str());
                    if (busy()) return util::notify("A mission or activity has the weather: try again in free roam");
                    if (weather::owned()) return util::notify("Your Time & Weather settings have the weather: use Back to Normal Weather there");
                    if (!lockKey()) return util::notify("The weather isn't stuck: it follows the season");
                    letGo("asked for");
                    util::notify("Weather handed back to the weather cycle");
                })
        .info("Status", "What the fix is doing now.", [] { return statusText(); })
        .info("Season Now", "The game's season now.", [] {
            const int r = ready() ? seasonRank() : -1;
            return r >= 0 ? i18n::tr(kRankNames[r]) : std::string("-");
        })
        .info("Story Season", "Where your story is: the season it should be.", [] {
            const int r = ready() ? storyRank() : -1;
            return r >= 0 ? i18n::tr(kRankNames[r]) : std::string("-");
        })
        .info("Weather Lock", "Whether a script holds the weather now.", [] { return lockText(); })
        .info("Fixed This Session", "What the fix has done since the game started, and the last thing.", [] {
            std::string s = util::fmt(i18n::tr("%d season changes, %d weathers let go, %d holds cleared").c_str(), g_seasons, g_releases, g_holds);
            if (!g_last.empty()) s += " (" + g_last + ", " + ago(g_lastAt) + ")";
            return s;
        });
    ui::get(timeMenu)
        .link("Fix Game Weather", id,
              "The game's weather is stuck on 1.0.2.1: always winter, and mission weather never leaves. Fix it, pick "
              "a season, see what it's doing.")
        .val([] { return i18n::tr(g_on ? "On" : "Off"); })
        .exp()
        .markNew("0.13.0");
}

void tickWork(double now, double dt);

// Once a second (it was twice a second): a pass is a few reads of the game's memory and three natives, timed, and
// logged when one is slow so a report says what it cost.
void tick(double now) {
    if (!g_on || now < g_next) return;
    g_next = now + 1.0;
    const double dt = g_lastTick > 0 && now > g_lastTick ? (now - g_lastTick < 2.0 ? now - g_lastTick : 2.0) : 1.0;
    g_lastTick = now;
    const auto t0 = std::chrono::steady_clock::now();
    tickWork(now, dt);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (ms > 3.0 && g_slowLogs < 5) {
        ++g_slowLogs;
        util::log("weather fix: a pass took %.1f ms (%d of 5 logged)", ms, g_slowLogs);
    }
}

void tickWork(double now, double dt) {
    if (!ready()) { g_on = false; return; }
    if (g_timedFix != g_patched && !g_patchSeen && !(g_timedFix && g_patchFail)) setPatch(g_timedFix);

    // What's going on: a mission, a loading screen, the clock.
    const bool isBusy = busy();
    if (g_wasBusy && !isBusy) g_missionEnd = now;
    g_wasBusy = isBusy;
    const bool faded = CAM::IS_SCREEN_FADED_OUT() || STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS();
    if (g_wasFaded && !faded) g_loadEnd = now;
    g_wasFaded = faded;
    const int64_t epoch = vh::invoke<int>(kClockEpoch);
    if (epoch != g_lastEpoch) { g_lastEpoch = epoch; g_epochChanged = now; }
    const bool clockRuns = now - g_epochChanged < 5.0;
    if (now < g_readyAt || faded || isBusy) { g_held = 0; return; }
    const bool scripted = rd<int32_t>(kScripted) != -1;
    const bool timed = rd<int32_t>(kOver) != -1 || rd<uint8_t>(kReleasing);
    const bool ours = weather::owned();

    // A hold more than a day ahead (worked out without the offsets) or already past.
    const int32_t hold = rd<int32_t>(kHold);
    if (hold > 0 && !scripted && !timed && epoch > 0) {
        const int64_t t = shiftedNow(epoch);
        if (hold < t || hold > t + 86400) {
            wr<int32_t>(kHold, 0);
            ++g_holds;
            if (now - g_holdLog >= 60.0) { g_holdLog = now; util::log("weather fix: cleared a weather hold %+lld s from now", (long long)(int64_t(hold) - t)); }
        }
    }

    // The season: the story's, forward only, or the one picked. At most one try every 10 s (a save can put another back).
    const int season = seasonRank();
    const uint64_t key = lockKey();
    const bool lockedByScript = key && !ours;
    if (season >= 0 && !scripted && !timed && !lockedByScript && now >= g_nextSeason && g_holdRank < 0) {
        int want = -1;
        if (g_seasonPick > 0) want = g_seasonPick - 1;
        else {
            const int story = storyRank();
            if (story > season) want = story;
        }
        if (want >= 0 && want != season) {
            g_nextSeason = now + 10.0;
            // Something that keeps putting the season back (a save, another mod) would have the weather reloaded every
            // ten seconds: after eight in ten minutes the fix stops for ten minutes.
            const bool loop = g_setCount >= 8 && now - g_setTimes[g_setCount & 7] < 600.0;
            if (loop) {
                g_setPause = now + 600.0;
                g_nextSeason = g_setPause;
                util::log("weather fix: the season was set 8 times in 10 minutes and keeps changing back: waiting 10 minutes");
                g_setCount = 0;
            } else {
                g_setTimes[g_setCount & 7] = now;
                ++g_setCount;
                setSeason(want, g_seasonPick > 0 ? "picked" : "as the story stands");
            }
        }
    }

    // A lock left behind: let go of it after a while in free roam, with the clock running.
    if (!g_letGo || !lockedByScript || scripted || timed) {
        g_held = 0;
        g_heldKey = ~0ull;
        return;
    }
    if (key != g_heldKey) { g_heldKey = key; g_held = 0; }
    if (clockRuns) g_held += dt;
    const double target = now - g_missionEnd < kRecent ? kAfterMission : now - g_loadEnd < kRecent ? kAfterLoad : kAnyTime;
    if (g_held >= target) letGo(now - g_missionEnd < kRecent ? "after a mission" : now - g_loadEnd < kRecent ? "after loading" : "left behind");
}

// winter (rank 0) while snow lies there, and hands back the season before when it's off (if it's still winter then).
// Works with Fix Game Weather off too; the story's season waits meanwhile.
void holdSeason(int rank) {
    if (rank < 0) {
        if (g_holdRank >= 0 && g_state > 0 && seasonRank() == g_holdRank && g_holdPrev >= 0 && g_holdPrev != g_holdRank)
            setSeason(g_holdPrev, "snow on the ground off", false);
        g_holdRank = g_holdPrev = -1;
        return;
    }
    if (!ready()) return;
    if (g_holdRank < 0) {
        g_holdPrev = seasonRank();
        g_holdRank = rank;
    }
    if (seasonRank() != rank) setSeason(rank, "snow on the ground", false);
}

void letGoNow() {
    if (!ready()) return util::log("weather fix: not available (%s)", g_why.c_str());
    letGo("lab");
}

void logState() {
    if (!ready()) return util::log("weather fix state: not available (%s)", g_why.c_str());
    const int64_t epoch = vh::invoke<int>(kClockEpoch);
    const int sr = seasonRank(), st = storyRank();
    std::string conds;
    for (const Stage& s : kStages) conds += util::fmt(" %08X=%d", s.cond, condState(s.cond));
    util::log("weather fix state: on %d, season %s (%u/%u), story %s, conditions%s", g_on ? 1 : 0, sr >= 0 ? kRankNames[sr] : "?",
              rd<uint32_t>(kActiveSet), rd<uint32_t>(kActiveCycle), st >= 0 ? kRankNames[st] : "?", conds.c_str());
    util::log("weather fix state: forced %d, frozen %u, override %d, timed %d (stays %u, releasing %u), scripted %d, hold %d "
              "(now %lld, shifted %lld, day offset %d, time offset %.3f), mission %u, activity %u, busy %d, ours %d, patch %s, "
              "held %.1f s", rd<int32_t>(kForced), unsigned(rd<uint8_t>(kFrozen)), rd<int32_t>(kOverride), rd<int32_t>(kOver),
              unsigned(rd<uint8_t>(kStayAfter)), unsigned(rd<uint8_t>(kReleasing)), rd<int32_t>(kScripted), rd<int32_t>(kHold),
              (long long)epoch, (long long)shiftedNow(epoch), rd<int32_t>(kDayOffset), rd<float>(kTimeOffset),
              unsigned(rd<uint8_t>(kMission)), unsigned(rd<uint8_t>(kActivity)), busy() ? 1 : 0, weather::owned() ? 1 : 0,
              g_patched ? "ours" : g_patchSeen ? "another's" : memcmp(g_base + kPatchRva, kPatchOld, 3) == 0 ? "off" : "unknown",
              g_held);
    for (int r = 0; r < 8; ++r) {
        uint32_t set = 0, cycle = 0;
        if (rankHashes(r, &set, &cycle)) util::log("weather fix state: %s = 0x%08X / 0x%08X", kRankNames[r], set, cycle);
    }
}

// Simulator only: a stand-in for the game's image (the addresses above filled in), checked afresh.
void testUseImage(void* base) {
    g_testBase = base;
    g_state = 0;
    g_patched = g_patchSeen = g_patchFail = false;
}
int missionNow() {
    if (!ready()) return -1;
    return rd<uint8_t>(kMission) || rd<uint8_t>(kActivity) ? 1 : 0;
}

// DllMain detach: the three bytes back (no natives).
void shutdown() {
    if (g_patched && g_base && memcmp(g_base + kPatchRva, kPatchNew, 3) == 0) writeCode(kPatchRva, kPatchOld, 3);
    g_patched = false;
}
}  // namespace weatherfix
