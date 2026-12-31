// KastCity Module: kc_vehicles.cpp
#include "kastcity.h"
#include "phone.h"
#include "kc_services.h"
#include <map>
#include <algorithm>
#include <cstring>
#include <iterator>
#include <cstdlib>
#include <unordered_map>
#include "core.h"

namespace tires {

constexpr uint32_t kSets = 0x90C4FF07u, kSetsRear = 0x113E14BBu;  // joaat("tyre_presets"), joaat("tyre_presets_rear")
constexpr uint32_t kModel = 0x85BE39BEu;                          // joaat("tyres"): the tire itself
constexpr int kCount = 20;                                        // the tire numbers the game's tire natives know (0 to 19)

// Never offered on a page: each of these alone leaves a car without wheels, without tires, or with ones that don't fit.
inline bool neverOffered(uint32_t slot) {
    switch (slot) {
        case 0x975AC445u:  // wheels: a wheel's position part ("Wheel 38")
        case 0xBCBDA116u:  // tyre_remove: hides tires
        case kModel:
        case 0xCDAD26D9u:  // tyres_rear
        case 0xFD903EB7u:  // a set's three sizes
        case 0x142F3ECCu:
        case 0x9FF02482u: return true;
        default: return false;
    }
}
// Offered only as far as the game lists parts for the vehicle, never from the whole game's list: most go with one tire only.
inline bool pieceOfSet(uint32_t slot) {
    switch (slot) {
        case 0x17937B6Au:  // tyres_wall
        case 0x892F1B11u:  // tyres_tread
        case 0xE8CB93EDu:  // tyres_wall_rear
        case 0xFB87B9B9u: return true;  // tyres_tread_rear
        default: return false;
    }
}
// Slots of a wheel that aren't in the Mod Shop's Wheels & Tires group (vehicle_parts.txt doesn't name them).
inline bool wheelPart(uint32_t slot) {
    switch (slot) {
        case 0x5FBD8E4Du:  // rims
        case 0xCD3C05E8u:  // rims_rear
        case 0xBB36E0EEu:  // rims_front
        case 0xF55A8915u:  // whole wheels of some models
        case kSets:
        case kSetsRear: return true;
        default: return neverOffered(slot) || pieceOfSet(slot);
    }
}

// What a tire is made for. A car's tires go on any car, truck or buggy; the others only show on their own kind.
enum class Kind { Unknown, Road, Bicycle, Motorbike, Aircraft };
inline Kind kindOf(uint32_t model) {
    switch (model) {
        case 0: return Kind::Unknown;
        case 0x13AA41EDu: case 0x6D37131Eu: case 0xE75EF7AFu: case 0x35864086u: case 0xB3445731u: return Kind::Bicycle;
        case 0x33BC8B03u: case 0x63F59C43u: case 0x9FDFDD32u: case 0xD2D6D515u: return Kind::Motorbike;
        case 0xCB364A52u: case 0x8CC24139u: return Kind::Aircraft;
        default: return Kind::Road;
    }
}
// tyre_drift_002: it shares a size with 37 of the game's 588 rims only (every other tire here: with 525 or more), so on nearly
// every car there's nothing to show.
constexpr uint32_t kFewRims = 0x4046E992u;
// A set whose tire is `model` on a vehicle that came with `own` (0: not known, then every one but the one above).
inline bool suits(uint32_t model, uint32_t own) {
    if (model == kFewRims) return own == model;
    const Kind a = kindOf(model), b = kindOf(own);
    return a == Kind::Unknown || b == Kind::Unknown || a == b;
}

// The tires to repair once new parts are on: all of them after a change to the wheels (new tires are whole), else only the
// ones that burst with the change. Bits by tire number.
inline uint32_t toRepair(bool wheelsChanged, uint32_t burstBefore, uint32_t burstNow) {
    return wheelsChanged ? (1u << kCount) - 1 : burstNow & ~burstBefore;
}

}  // namespace tires

#include "engine.h"

// === KastCity Unit: vehicles ===
namespace vehicles {
namespace {
// ---- spawner state ----
bool g_spawnInside = true, g_despawnPrev = true, g_showRejected = false;
int g_place = 0;        // 0 Beside You (KastCity's own clearance search), 1 On the Road (the game's road nodes, EXP)
int g_limit = 20;       // Despawn Previous off: the most spawned vehicles kept (the oldest goes first)
Vehicle g_last;
std::vector<Vehicle> g_spawned;  // what this spawner made that may still exist, oldest first
int g_catMenu = -1, g_searchMenu = -1, g_versionsMenu = -1;
uint64_t g_versionsKey = 0;  // the model the Versions page lists
int g_cat = 0;
std::string g_lastName;
double g_nextPrune = 0;

// Spawn requests wait here for the worker. One job takes them all, in order; with Despawn Previous on only the
// newest is kept, so a second click while the first car is still coming makes one car, not two.
struct Request {
    uint64_t key;
    std::string label;
    std::string setup;                           // vehicles.txt's 4th column (vpresets)
    std::function<void(const Vehicle&)> then;    // run on the new vehicle after its version (Saved Vehicles, 0.11.1)
};

struct Version { Vehicle v; uint32_t preset; };
std::vector<Version> g_versions;
std::map<uint64_t, int> g_presetTurn;  // model key ^ row name -> the next of the row's presets
std::string g_versionText;           // the Vehicle rows' value
uint32_t presetOf(const Vehicle& v) {
    for (const Version& x : g_versions) if (x.v == v) return x.preset;
    return 0;
}
void rememberPreset(const Vehicle& v, uint32_t preset) {
    g_versions.erase(std::remove_if(g_versions.begin(), g_versions.end(), [&](const Version& x) { return x.v == v || !game::exists(x.v); }),
                     g_versions.end());
    if (preset) g_versions.push_back({v, preset});
}

std::vector<Request> g_requests;
bool g_spawnJob = false;

// ---- options state ----
bool g_god = false, g_autoRepair = false;
int g_power = 0;       // index into kPower
int g_topSpeed = 0;    // percent added (MODIFY_VEHICLE_TOP_SPEED)
double g_nextSlow = 0;
const float kPower[] = {1.0f, 1.5f, 2.0f, 3.0f, 5.0f, 10.0f, 25.0f, 50.0f};
const char* const kPowerNames[] = {"x1 (stock)", "x1.5", "x2", "x3", "x5", "x10", "x25", "x50"};
float g_grip = 1.0f;   // Grip (0.11.0): 1 = stock
int g_brake = 0;       // Brake Power (0.11.1): index into kBrakeNames
const char* const kBrakeNames[] = {"Stock", "2x", "3x", "5x", "10x", "Instant"};
constexpr float kBrakeMult[] = {1.f, 2.f, 3.f, 5.f, 10.f, 0.f};
int g_brakeMs = -1;    // the game timer at the last Brake Power frame
int g_gripMs = -1;
bool g_cruise = false, g_drift = false;
float g_cruiseSpeed = 0.f;
float g_driftForce = 3.0f;
float g_driftAssist = 1.5f;
int g_driftMs = -1;     // the game timer at the last Grip frame (-1: none yet)
float g_vjumpHeight = 3.0f;  // Vehicle Jump (0.11.0), metres

bool shown(const models::Model& m) { return m.state >= 0 || g_showRejected; }

// gravity amount (only SET_VEHICLE_GRAVITY on / off and the world's SET_GRAVITY_LEVEL), so KastCity adds a downforce:
// each frame the car you drive is on the ground, it's pushed along its own down axis (into the road, on a slope or a
// banked turn too) by (Grip - 1) x g of extra speed per second, like heavier gravity. It builds with speed (full from
// 20 m/s, about 72 km/h) as a car's aero does, so a standing car doesn't sink into its suspension.
// APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS, an impulse relative to the mass (#71: one of 3 on a standing Gauntlet gave it
// 2.0 m/s at once, 2026-12-10), so the same Grip feels the same on a bike and a truck. Nothing is pushed:
// - in the air (jumps fall as usual), in water, or tipped past about 70 degrees (upside down its own "down" is up:
//   it would lift the car off its roof);
// - while the game's own clock stands (GET_GAME_TIMER; in GTA V it stops in the pause menu): #71 used the wall clock,
//   so pushes could pile up on a paused car and land all at once; a jump of over 0.25 s (a load) pushes nothing;
// - unless you're the driver, and not in Noclip or a teleport;
// - on boats, aircraft and trains / trailers (a plane held to the runway can't take off): roadVehicle().
constexpr float kGripFull = 20.f;      // m/s: the downforce is full from this speed
constexpr float kGripMinSpeed = 1.f;   // m/s: slower, nothing (k^2 is under 0.3% there anyway)
constexpr float kGripUpright = 0.35f;  // GET_ENTITY_UPRIGHT_VALUE below this (about 70 degrees over): nothing
// A vehicle that drives on the ground: not a boat, an aircraft or a train / trailer (Grip and Vehicle Jump leave those
// alone). By the game's own categories, and by name for the aircraft filed under Emergency & Military, which #71 and #72
// let through (the Lazer jet held to the runway or hopping): Cargobob, Crake, Lazer, Police Maverick, Valkyrie; Buzzard
// and Maverick are also listed as Police & Service. A model not in vehicles.txt counts unless the game says it's a boat.
bool roadVehicle(uint64_t key) {
    static uint64_t s_key = 0;
    static bool s_ok = false;
    if (key == s_key) return s_ok;
    s_key = key;
    const models::Model* m = models::find(models::VEHICLES, key);
    const std::string c = m ? m->category : std::string(), name = m ? m->name : std::string();
    // Aircraft and a boat in the mixed categories (and two helicopters also listed as Police & Service).
    static const char* const kNotCars[] = {"buzzard", "cargobob", "crake", "lazer", "maverick", "polmav", "valkyrie", "coastguard"};
    bool named = false;
    for (const char* a : kNotCars) named = named || name == a;
    const bool boat = game::modelIsBoat(key) || c == "Boats";
    s_ok = key && !boat && !named && c != "Helicopters" && c != "Planes" && c != "Trailers & Trains";
    util::log("vehicle %s (%s): %s", m ? m->name.c_str() : util::fmt("0x%016llX", (unsigned long long)key).c_str(),
              c.empty() ? "not in the list" : c.c_str(), s_ok ? "a road vehicle" : "a boat, aircraft or trailer: no Grip or Vehicle Jump");
    return s_ok;
}
void downforce(const Vehicle& v) {
    const float grip = std::max(1.f, std::min(5.f, g_grip));
    if (grip <= 1.01f) { g_gripMs = -1; return; }
    const int ms = MISC::GET_GAME_TIMER();
    const int step = g_gripMs < 0 ? 0 : ms - g_gripMs;
    g_gripMs = ms;
    if (step <= 0 || step > 250) return;  // paused (the timer stood), or the first frame after a pause / load
    const Ped me = game::me();
    if (VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, -1) != me || noclip::active() || teleport::busy()) return;
    const float k = std::min(1.f, ENTITY::GET_ENTITY_SPEED(v) / kGripFull);
    if (k * kGripFull < kGripMinSpeed) return;
    if (ENTITY::IS_ENTITY_IN_AIR(v) || ENTITY::GET_ENTITY_UPRIGHT_VALUE(v) < kGripUpright || ENTITY::IS_ENTITY_IN_WATER(v)) return;
    if (!roadVehicle(game::modelOf(v))) return;
    const float dt = std::min(0.1f, float(step) / 1000.f);
    const float dv = (grip - 1.f) * 9.81f * k * k * dt;
    ENTITY::APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS(v, 1, game::vec(0.f, 0.f, -dv), FALSE, TRUE, TRUE, FALSE);
}

// KastCity takes away (Power - 1) x 8 m/s of speed per second more, on top of the car's own brakes (about 8 m/s per second
// from speed on a car); Instant stops it dead. Braking = the pad's left trigger past a quarter, or S, while the car rolls
// forward faster than 1 m/s: at a standstill or rolling back the same input reverses, and that's left alone. The
// driver only, on the ground, not in water, Noclip or a teleport, not while a text box takes the keys, and
// not on boats, aircraft or trailers (roadVehicle). Only the ground speed changes: a car braking downhill still falls.
constexpr float kStockBrake = 8.f;  // m/s per second, a car's own brakes near full speed
void brakes(const Vehicle& v) {
    if (!g_brake) { g_brakeMs = -1; return; }
    const int ms = MISC::GET_GAME_TIMER();
    const int step = g_brakeMs < 0 ? 0 : ms - g_brakeMs;
    g_brakeMs = ms;
    if (step <= 0 || step > 250) return;  // paused, or the first frame after a pause / load
    if (ui::textInputActive()) return;  // a text box has the keys (the menu leaves W and S to the driver: 0.10.2)
    if (VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, -1) != game::me() || noclip::active() || teleport::busy()) return;
    util::Pad pad{};
    const bool braking = (util::padState(&pad) && pad.leftTrigger > 64) || ui::keyDown('S');
    if (!braking) return;
    if (ENTITY::IS_ENTITY_IN_AIR(v) || ENTITY::IS_ENTITY_IN_WATER(v) || !roadVehicle(game::modelOf(v))) return;
    const Vector3 vel = vh::invoke<Vector3>(0x95BE623A0D24F67Eull, v, FALSE);  // GET_ENTITY_SPEED_VECTOR, world space
    const Vector3 fwd = ENTITY::GET_ENTITY_FORWARD_VECTOR(v);
    const float ahead = vel.x * fwd.x + vel.y * fwd.y;
    const float ground = std::sqrt(vel.x * vel.x + vel.y * vel.y);
    if (ahead < 1.f || ground < 1.f) return;
    float keep = 0.f;  // Instant: no ground speed left
    if (kBrakeMult[g_brake] > 0.f) {
        const float dv = (kBrakeMult[g_brake] - 1.f) * kStockBrake * std::min(0.1f, float(step) / 1000.f);
        keep = std::max(0.f, ground - dv) / ground;
    }
    ENTITY::SET_ENTITY_VELOCITY(v, game::vec(vel.x * keep, vel.y * keep, vel.z));
}

// undid what a preset had fitted to it. Now it repairs only a car with damage: engine, body or tank below full, or a
// tyre burst.
// where it touches, so it was "damaged" again half a second after every repair, and each repair resets the car (the
// driver's hand and phone jumped twice a second). A scrape like that (every health 975 or more, no tyre burst) on a car
// that isn't moving waits until it moves or the damage grows; real damage is still fixed at once.
bool damaged(const Vehicle& v) {
    const float worst = std::min({VEHICLE::GET_VEHICLE_ENGINE_HEALTH(v), VEHICLE::GET_VEHICLE_BODY_HEALTH(v),
                                  VEHICLE::GET_VEHICLE_PETROL_TANK_HEALTH(v)});
    for (int t = 0; t < 8; ++t)
        if (VEHICLE::IS_VEHICLE_TYRE_BURST(v, t, FALSE)) return true;
    if (!(worst < 999.f)) return false;
    return worst < 975.f || ENTITY::GET_ENTITY_SPEED(v) > 1.f;
}

// straight up, keeping its speed: a kick of sqrt(2 g h) m/s, h the height asked, in world up (a car on a slope still
// goes up), as an impulse relative to the mass, so the height is the same on a bike and a truck.
// Changes from #72:
// - the game doesn't take all of a kick from a car on its springs (#71/#72's own reading: 3 on a standing Gauntlet gave
//   2.0 m/s), so a 3 m jump would have been about 1.3 m. For a quarter second after the kick KastCity reads the climb
//   and adds what's missing from a clean jump (the kick less g t), from the moment the kick shows (a frame late) and at
//   most half a kick more, so a stuck or blocked car can't be fired off; the log says how high it went;
//   F key left): binding it is what switches it on, as for Auto Drive's key, so #72's on/off row is gone;
// - the driver only (#72 hopped the car you sat in as a passenger), not in Noclip, a teleport or water, and not on the
//   aircraft filed under Emergency & Military (roadVehicle);
// - why it didn't jump is said (from the menu, or for the key when it isn't the air or the one-second wait).
struct VJump {
    bool on = false, rose = false;
    Vehicle v;
    double t0 = 0, next = 0;
    float want = 0, height = 0, z0 = 0, top = 0, added = 0;
    int frames = 0;
};
VJump g_vj;
constexpr float kG = 9.81f;
constexpr double kVJumpCooldown = 1.0;  // s between two jumps
constexpr double kVJumpTopUp = 0.25;    // s after the kick: the climb is topped up
constexpr double kVJumpTrack = 6.0;     // s: the jump is followed at most this long (for the log)
enum class VJumpNo { Ok, Wait, Air, Other };
VJumpNo vehicleJump(double now, std::string* why) {
    const Vehicle v = game::vehicle();
    auto no = [&](const char* text) { if (why) *why = i18n::tr(text); return VJumpNo::Other; };
    if (!v.valid()) return no("Vehicle Jump: get in a vehicle first");
    if (VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, -1) != game::me()) return no("Vehicle Jump: only the driver can jump it");
    if (noclip::active() || teleport::busy()) return no("Vehicle Jump: not in Noclip or during a teleport");
    if (!roadVehicle(game::modelOf(v))) return no("Vehicle Jump: not on boats, aircraft or trailers");
    if (now < g_vj.next) return VJumpNo::Wait;
    if (ENTITY::IS_ENTITY_IN_AIR(v)) return VJumpNo::Air;
    if (ENTITY::IS_ENTITY_IN_WATER(v)) return no("Vehicle Jump: not in water");
    VJump j;
    j.on = true;
    j.v = v;
    j.t0 = now;
    j.next = now + kVJumpCooldown;
    j.height = std::max(1.f, std::min(10.f, g_vjumpHeight));
    j.want = std::sqrt(2.f * kG * j.height);
    j.z0 = game::coords(v).z;
    g_vj = j;
    ENTITY::APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS(v, 1, game::vec(0.f, 0.f, j.want), FALSE, FALSE, TRUE, FALSE);
    return VJumpNo::Ok;
}
void vjumpEnd(const char* how) {
    VJump& j = g_vj;
    if (!j.on) return;
    j.on = false;
    util::log("vjump: %.1f m asked, rose %.1f m (kick %.2f m/s, %.2f m/s added after it; %s)", j.height, j.top, j.want,
              j.added, how);
}
void vjumpTick(double now) {
    VJump& j = g_vj;
    if (!j.on) return;
    if (!game::exists(j.v) || game::vehicle() != j.v) return vjumpEnd("you left the vehicle");
    if (noclip::active() || teleport::busy()) return vjumpEnd("Noclip or a teleport took over");
    const double t = now - j.t0;
    ++j.frames;
    const Vector3 vel = vh::invoke<Vector3>(0x95BE623A0D24F67Eull, j.v, FALSE);  // GET_ENTITY_SPEED_VECTOR, world space
    j.top = std::max(j.top, game::coords(j.v).z - j.z0);
    if (vel.z > 0.2f * j.want) j.rose = true;  // the kick shows
    if (t <= kVJumpTopUp && j.rose) {
        const float missing = (j.want - kG * float(t)) - vel.z;
        const float room = 0.5f * j.want - j.added;
        if (missing > 0.25f && room > 0.f) {
            const float add = std::min(missing, room);
            ENTITY::APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS(j.v, 1, game::vec(0.f, 0.f, add), FALSE, FALSE, TRUE, FALSE);
            j.added += add;
        }
    }
    if (t > kVJumpTopUp && (!j.rose || vel.z < 0.f)) return vjumpEnd(j.rose ? "at the top" : "it didn't leave the ground");
    if (t > kVJumpTrack) vjumpEnd("still going up after 6 s");
}

std::string modelDesc(const models::Model& m) {
    const char* st = m.state > 0 ? "accepted by the game" : m.state < 0 ? "REJECTED by this game build" : "not checked yet";
    const std::string category = i18n::name("category", m.category, m.category);
    const std::string status = i18n::tr(st);
    return util::fmt("%s  |  model \"%s\", key 0x%016llX, %s.", category.c_str(), m.name.c_str(),
                     (unsigned long long)m.key, status.c_str());
}

// ---- where a new vehicle goes ----------------------------------------------------------------------------------
//  * the new car was made 5 m ahead of *you*: sitting in your last car, that's inside its bonnet;
//  * the old car was meant to go first, but getting you out of it takes the game more than a frame, so it was still
//  * the car you sit in kept rolling while the game made the new one, into the new one's spot.
// So: every spot is checked against the footprints (the game's model dimensions) of everything still there, right
// before the vehicle is made; the car you're in is held still meanwhile and only deleted once you're in the new one;
// the height comes from the model's own size and the ground there; and a vehicle that sinks through the ground in its
// first half second is put back.
constexpr uint64_t kGetModelDimensions = 0x2FAB58182347222Aull;
constexpr float kGap = 1.2f;  // clear space kept between two vehicles' boxes

struct Footprint { float halfLen = 2.6f, halfWid = 1.15f, bottom = 1.0f; };  // bottom: origin height above the model's lowest point
struct Box { float x, y, z, heading, halfLen, halfWid; };
struct Spot { Vector3 pos; float heading = 0.f; float ground = 0.f; bool level = false; };

// GET_MODEL_DIMENSIONS (corroborated in the NativeDB, not verified): two vectors, read into 32-byte buffers so either
// vector layout fits. Anything implausible keeps the defaults (a typical car, its origin 1 m above its wheels' base:
// spawned a little high rather than in the ground). Cached per model.
Footprint footprint(uint64_t key) {
    static std::vector<std::pair<uint64_t, Footprint>> cache;
    static int reported = 0;
    for (const auto& c : cache)
        if (c.first == key) return c.second;
    Footprint f;
    alignas(16) float mn[8] = {}, mx[8] = {};
    if (key && game::nativeOk(kGetModelDimensions))
        vh::invoke<void>(kGetModelDimensions, key, reinterpret_cast<Any>(mn), reinterpret_cast<Any>(mx));
    const float w = mx[0] - mn[0], l = mx[1] - mn[1], h = mx[2] - mn[2];
    const bool ok = std::isfinite(w) && std::isfinite(l) && std::isfinite(h) && w > 0.3f && w < 15.f && l > 0.5f && l < 40.f &&
                    h > 0.3f && h < 25.f && mn[2] < 0.f && mn[2] > -6.f;
    if (ok) {
        f.halfWid = std::max(std::fabs(mn[0]), std::fabs(mx[0]));
        f.halfLen = std::max(std::fabs(mn[1]), std::fabs(mx[1]));
        f.bottom = -mn[2];
    }
    if (reported < 3) {  // enough to see in ViceHook.log whether the game answers
        ++reported;
        util::log("spawn: model 0x%016llX is %.1f x %.1f m, origin %.2f m above its base (%s)", (unsigned long long)key,
                  f.halfLen * 2, f.halfWid * 2, f.bottom, ok ? "the game's dimensions" : "no dimensions from the game: a typical car's");
    }
    if (cache.size() < 256) cache.emplace_back(key, f);
    return f;
}

Box boxOf(const Vehicle& v) {
    const Vector3 p = game::coords(v);
    const Footprint f = footprint(game::modelOf(v));
    return Box{p.x, p.y, p.z, game::heading(v), f.halfLen, f.halfWid};
}

// Two boxes on the ground plane (separating axes), `gap` metres apart at least; boxes on another level don't touch.
bool overlap(const Box& a, const Box& b, float gap) {
    if (std::fabs(a.z - b.z) > 3.5f) return false;
    const float dx = b.x - a.x, dy = b.y - a.y;
    const float reach = std::hypot(a.halfLen, a.halfWid) + std::hypot(b.halfLen, b.halfWid) + gap;
    if (dx * dx + dy * dy > reach * reach) return false;
    const float axes[4][2] = {{-std::sin(a.heading), std::cos(a.heading)}, {std::cos(a.heading), std::sin(a.heading)},
                              {-std::sin(b.heading), std::cos(b.heading)}, {std::cos(b.heading), std::sin(b.heading)}};
    auto radius = [](const Box& o, const float* u) {
        const float fx = -std::sin(o.heading), fy = std::cos(o.heading);
        return o.halfLen * std::fabs(fx * u[0] + fy * u[1]) + o.halfWid * std::fabs(fy * u[0] - fx * u[1]);
    };
    for (const auto& u : axes)
        if (std::fabs(dx * u[0] + dy * u[1]) > radius(a, u) + radius(b, u) + gap) return false;
    return true;
}

bool ours(const Vehicle& v) {
    if (!v.valid()) return false;
    for (const Vehicle& o : g_spawned)
        if (o == v) return true;
    return false;
}

void prune() {
    g_spawned.erase(std::remove_if(g_spawned.begin(), g_spawned.end(), [](const Vehicle& v) { return !game::exists(v); }),
                    g_spawned.end());
    if (!game::exists(g_last)) g_last = Vehicle{};
}

// Everything a new vehicle must keep clear of, as it is right now: the vehicles around you (traffic, parked cars,
// the one you're in, every one this spawner made that still exists) and you.
std::vector<Box> obstacles() {
    std::vector<Vehicle> vs = game::nearbyVehicles(60.f, 64);
    Vehicle mine = game::vehicle();
    if (mine.valid()) vs.push_back(mine);
    for (const Vehicle& v : g_spawned) vs.push_back(v);
    std::vector<Box> out;
    for (size_t i = 0; i < vs.size(); ++i) {
        bool dup = false;
        for (size_t j = 0; j < i && !dup; ++j) dup = vs[j] == vs[i];
        if (dup || !game::exists(vs[i])) continue;
        out.push_back(boxOf(vs[i]));
    }
    Ped me = game::me();
    if (!mine.valid() && game::exists(me)) {
        const Vector3 p = game::coords(me);
        out.push_back(Box{p.x, p.y, p.z, 0.f, 0.6f, 0.6f});
    }
    return out;
}

bool clear(const Box& b, const std::vector<Box>& obs) {
    for (const Box& o : obs)
        if (overlap(b, o, kGap)) return false;
    return true;
}

// The game's road nodes (EXP: GET_CLOSEST_VEHICLE_NODE_WITH_HEADING is corroborated, not verified). Slots along the
// nearest roads ahead of you, nose to tail, facing the way the road runs (z: the road). Empty when the game gives
// nothing sensible.
constexpr uint64_t kClosestNode = 0x34DBCCABDC3002B3ull;
std::vector<Spot> roadSlots(const Vector3& from, float heading, const Footprint& fp) {
    std::vector<Spot> out;
    if (!game::nativeOk(kClosestNode)) return out;
    std::vector<Spot> nodes;
    const float fx = -std::sin(heading), fy = std::cos(heading);
    for (float ahead : {8.f, 18.f, 0.f, 30.f}) {
        alignas(16) float pos[8] = {};
        alignas(16) float hdg[4] = {};
        const Vector3 probe = game::vec(from.x + fx * ahead, from.y + fy * ahead, from.z);
        if (!PATHFIND::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING(probe, reinterpret_cast<Any>(pos), reinterpret_cast<Any>(hdg), 1, 3.0f, FALSE))
            continue;
        float h = hdg[0];
        if (!std::isfinite(pos[0]) || !std::isfinite(pos[1]) || !std::isfinite(pos[2]) || !std::isfinite(h)) continue;
        if (std::fabs(h) > 6.3f) h *= 0.0174533f;  // degrees, as in GTA V
        const float d = std::hypot(pos[0] - from.x, pos[1] - from.y);
        if (d > 40.f || std::fabs(pos[2] - from.z) > 8.f) continue;
        bool dup = false;
        for (const Spot& n : nodes) dup = dup || std::hypot(n.pos.x - pos[0], n.pos.y - pos[1]) < 3.f;
        if (!dup) nodes.push_back(Spot{game::vec(pos[0], pos[1], pos[2]), h, pos[2], true});
    }
    const float step = fp.halfLen * 2.f + kGap + 0.5f;
    for (const Spot& n : nodes) {
        const float rx = -std::sin(n.heading), ry = std::cos(n.heading);
        for (int k : {0, 1, -1, 2, -2, 3, -3}) {
            const float x = n.pos.x + rx * step * k, y = n.pos.y + ry * step * k;
            float gz = n.ground;
            const bool level = game::groundZ(game::vec(x, y, 0.f), &gz) && std::fabs(gz - n.ground) < 2.f;
            out.push_back(Spot{game::vec(x, y, (level ? gz : n.ground) + fp.bottom + 0.35f), n.heading, level ? gz : n.ground, true});
        }
    }
    return out;
}

// A clear spot near you for a vehicle of footprint `fp`. Beside You: a row just past your front, then beside you,
// then further rows ahead and behind, side by side like a car park, all facing your way (`sideFirst`: beside you
// before ahead of you, for when you're moving). On the Road: the road slots first. Its height: the ground there plus
// the model's own base height, when that ground is on your level. False when nothing nearby is clear: a crowded spot
// makes nothing rather than an overlap.
bool findSpot(const Footprint& fp, bool sideFirst, Spot* out) {
    Ped me = game::me();
    if (!game::exists(me)) return false;
    const Vehicle mine = game::vehicle();
    const Entity ref = mine.valid() ? mine : me;
    const Vector3 rp = game::coords(ref);
    const float rh = game::heading(ref);
    const Footprint rf = mine.valid() ? footprint(game::modelOf(mine)) : Footprint{0.5f, 0.5f, 1.0f};
    const std::vector<Box> obs = obstacles();

    // The ground under you: the probe answers the highest surface (a bridge above you counts), so only one that's
    // just under you is believed; else your own height says where it is.
    float baseZ = rp.z - rf.bottom;
    { float gz; if (game::groundZ(rp, &gz) && gz <= rp.z + 0.5f && gz > rp.z - rf.bottom - 3.f) baseZ = gz; }

    if (g_place == 1 && ui::settings.experimental) {
        for (const Spot& s : roadSlots(rp, rh, fp)) {
            if (clear(Box{s.pos.x, s.pos.y, s.ground + fp.bottom, s.heading, fp.halfLen, fp.halfWid}, obs)) {
                *out = s;
                util::log("spawn: on the road, %.1f m from you", std::hypot(s.pos.x - rp.x, s.pos.y - rp.y));
                return true;
            }
        }
        util::log("spawn: no clear road slot nearby (or no road node from the game): placing it beside you");
    }

    const float fx = -std::sin(rh), fy = std::cos(rh), rx = std::cos(rh), ry = std::sin(rh);
    const float ahead = rf.halfLen + kGap + 0.8f + fp.halfLen;  // the first row: just past your front
    const float rowStep = fp.halfLen * 2.f + kGap + 0.8f;
    const float side = fp.halfWid * 2.f + kGap + 0.6f;
    const float beside = rf.halfWid + kGap + 0.6f + fp.halfWid;
    std::vector<std::pair<float, float>> local;  // (right, forward) from you
    if (sideFirst) { local.push_back({beside, 0.f}); local.push_back({-beside, 0.f}); }
    for (int row = 0; row < 3; ++row) {
        const float f = ahead + rowStep * row;
        local.push_back({0.f, f});
        for (int k = 1; k <= 3; ++k) { local.push_back({side * k, f}); local.push_back({-side * k, f}); }
        if (row == 0 && !sideFirst) { local.push_back({beside, 0.f}); local.push_back({-beside, 0.f}); }
    }
    for (int k = 0; k <= 2; ++k) {
        const float b = -(rf.halfLen + kGap + 0.8f + fp.halfLen);
        local.push_back({side * k, b});
        if (k) local.push_back({-side * k, b});
    }
    // 0 level ground, 1 no ground found there, 2 ground well below you (a drop: it lands); ground well above you
    // (a hillside, a wall, a roof over a tunnel) is never used: that's where a car ends up inside something.
    int bestRank = 3;
    for (const auto& l : local) {
        const float x = rp.x + rx * l.first + fx * l.second, y = rp.y + ry * l.first + fy * l.second;
        float gz = 0.f;
        const bool found = game::groundZ(game::vec(x, y, 0.f), &gz);
        if (found && gz > baseZ + 2.5f) continue;
        const int rank = !found ? 1 : gz > baseZ - 2.5f ? 0 : 2;
        if (rank >= bestRank) continue;
        const float ground = rank == 0 ? gz : baseZ;
        if (!clear(Box{x, y, ground + fp.bottom, rh, fp.halfLen, fp.halfWid}, obs)) continue;
        *out = Spot{game::vec(x, y, ground + fp.bottom + 0.35f), rh, ground, rank == 0};
        bestRank = rank;
        if (rank == 0) break;
    }
    return bestRank < 3;
}

// Deletes vehicles this spawner made, never one you sit in (that one is returned, with any that wouldn't go).
std::vector<Vehicle> removeNow(const std::vector<Vehicle>& which) {
    std::vector<Vehicle> left, tried;
    const Vehicle cur = game::vehicle();
    for (Vehicle v : which) {
        if (!game::exists(v)) continue;
        if (v == cur) { left.push_back(v); continue; }
        Vehicle d = v;
        game::deleteEntity(d);
        tried.push_back(v);
    }
    if (tried.empty()) return left;
    WAIT(0);  // the physics world lets go of the deleted bodies before anything takes their place
    for (Vehicle v : tried) {
        if (!game::exists(v)) continue;
        Vehicle d = v;  // once more, then it stays (and counts as an obstacle)
        if (!game::deleteEntity(d)) left.push_back(v);
    }
    return left;
}

// Vehicles just made, watched by tick for their first second.
struct Watch { Vehicle v; Spot spot; std::string label; double until; };
std::vector<Watch> g_watch;

std::string variantId(const std::string& model, const vpresets::Setup& s) {
    if (!s.preset && s.presets.empty()) return {};
    std::string out = model + "|";
    if (s.preset) return out + util::fmt("0x%08X", s.preset);
    for (size_t i = 0; i < s.presets.size(); ++i)
        out += util::fmt(i ? ",0x%08X" : "0x%08X", s.presets[i]);
    return out;
}

std::string variantName(const std::string& model, const vpresets::Setup& s, const std::string& fallback) {
    const std::string id = variantId(model, s);
    return id.empty() ? fallback : i18n::name("vehicle_variant", id, fallback);
}

// The worker: one request.
//  Despawn Previous on: every vehicle this spawner made goes, so only one exists. The ones you aren't in go before
//  the new one is made; the one you're in stays put (held still) until you're in the new one, then goes at once.
//  Sitting in it, you're always moved into the new one (Spawn Inside or not), as that car is going away.
//  Off: up to the Spawn Limit (the oldest go first, never the one you're in), each in its own clear spot.
// Puts the requested version on a new car: a captured car's exact preset (the one of its kit's presets that gives its
// parts), or the next of a row's presets (Police Lowline: its six). Returns the label to show. Worker fiber.
std::string applySetup(const Vehicle& v, uint64_t key, const std::string& text, const std::string& label) {
    const vpresets::Setup s = vpresets::decode(text);
    if (s.empty() || !game::exists(v)) return label;
    for (int i = 0; i < 3 && game::exists(v); ++i) WAIT(0);  // its parts are set up in its first frames
    const std::string stableName = s.name.empty() ? label : s.name;
    const std::string shown = s.name.empty() ? label : (label != s.name ? label : s.name);
    uint32_t preset = s.preset;
    if (!preset && !s.items.empty()) preset = vpresets::matchParts(v, s.presets, s.items);
    if (!preset && !s.presets.empty()) {  // the next one each spawn: they differ by department and livery
        int& turn = g_presetTurn[key ^ util::joaat(stableName.c_str())];
        preset = s.presets[size_t(turn % int(s.presets.size()))];
        ++turn;
    }
    if (preset && vpresets::applyKeepingBody(v, preset)) rememberPreset(v, preset);
    util::log("spawn \"%s\": preset 0x%08X, kit now 0x%08X, %zu parts", shown.c_str(), preset, vpresets::kitOf(v), vpresets::items(v).size());
    return shown;
}

void spawnNow(uint64_t key, const std::string& label0, const std::string& setup, const std::function<void(const Vehicle&)>& then) {
    std::string label = label0;
    Ped p = game::me();
    if (!p.valid()) return;
    const bool isVehicle = game::modelIsVehicle(key), valid = game::modelValid(key);
    util::log("spawn \"%s\": key 0x%016llX, IS_MODEL_VALID %d, IS_MODEL_A_VEHICLE %d", label.c_str(),
              (unsigned long long)key, valid, isVehicle);
    if (!valid && !isVehicle) {
        util::notify("\"%s\" isn't a model in this game build (key 0x%016llX)", label.c_str(), (unsigned long long)key);
        return;
    }
    // Stream the model in first, as ViceHook's own spawn test does (spawnlab.cpp): its in-game spawns used
    // models that were already loaded, and the SDK's spawnVehicle doesn't request one itself. Before anything is
    // deleted, so nothing is gone while it loads.
    const bool loaded = game::loadModel(key, 5000);
    util::log("spawn \"%s\": model loaded %d", label.c_str(), loaded);
    prune();
    const Footprint fp = footprint(key);
    const Vehicle cur = game::vehicle();
    const bool inOld = g_despawnPrev && ours(cur);  // the car you sit in is one that has to go
    const bool seat = g_spawnInside || inOld;
    const float speed = cur.valid() ? ENTITY::GET_ENTITY_SPEED(cur) : 0.f;

    // 1. Room first: spawned vehicles you aren't in.
    int removed = 0;
    {
        std::vector<Vehicle> drop;
        if (g_despawnPrev) {
            drop = g_spawned;
        } else if (int(g_spawned.size()) >= g_limit) {  // the oldest ones you aren't sitting in
            size_t keep = g_spawned.size();
            for (const Vehicle& v : g_spawned)
                if (int(keep) >= g_limit && v != cur) { drop.push_back(v); --keep; }
        }
        const std::vector<Vehicle> left = removeNow(drop);
        g_spawned.erase(std::remove_if(g_spawned.begin(), g_spawned.end(), [&](const Vehicle& v) {
            const bool gone = std::find(drop.begin(), drop.end(), v) != drop.end() && std::find(left.begin(), left.end(), v) == left.end();
            removed += gone ? 1 : 0;
            return gone;
        }), g_spawned.end());
    }

    // 2. The car you're in holds still while the new one is made, so it can't roll into the new one's spot.
    const bool held = cur.valid() && game::exists(cur);
    if (held) ENTITY::FREEZE_ENTITY_POSITION(cur, TRUE);
    auto release = [&] { if (held && game::exists(cur)) ENTITY::FREEZE_ENTITY_POSITION(cur, FALSE); };

    // 3. A spot clear of everything there now (your car included), then the vehicle.
    Spot spot;
    if (!findSpot(fp, cur.valid() && speed > 3.f && !seat, &spot)) {
        release();
        game::releaseModel(key);
        util::notify("No clear spot near you for %s: move somewhere more open", label.c_str());
        return;
    }
    Vehicle v;
    bool ok = game::createVehicle(key, spot.pos, spot.heading, &v);
    if (!ok && !vspawn::lastTimedOut()) {  // 0.13.1: never again while the game is still making the first
        util::log("spawn \"%s\": first attempt failed, retrying once", label.c_str());
        WAIT(250);
        game::loadModel(key, 2000);
        ok = game::createVehicle(key, spot.pos, spot.heading, &v);
    }
    game::releaseModel(key);
    if (!ok) {
        release();
        util::notify("Couldn't spawn %s (ViceHook.log has the reason)", label.c_str());
        return;
    }
    g_spawned.push_back(v);
    if (!setup.empty()) label = applySetup(v, key, setup, label);
    // frames (vtrackers::tick); a plain spawn may be put on a tracker-free preset, a police / captured version keeps its own.
    if (vtrackers::enabled()) vtrackers::watch(v, !setup.empty(), label);
    // the Key Cloner.
    if (vnokey::enabled()) vnokey::watch(v);
    if (then) then(v);  // Saved Vehicles: every part put back (waits frames: this is the worker)
    g_last = v;
    g_lastName = label;

    // 4. Into the new one, then the old one you were in goes (held still until then).
    if (seat) {
        PED::SET_PED_INTO_VEHICLE(game::me(), v, -1);
        for (int i = 0; i < 20 && game::vehicle() != v; ++i) WAIT(0);
    }
    bool oldGone = false;
    if (inOld && game::exists(cur) && game::vehicle() != cur) {
        Vehicle d = cur;
        oldGone = game::deleteEntity(d);
        if (oldGone) g_spawned.erase(std::remove(g_spawned.begin(), g_spawned.end(), cur), g_spawned.end());
        removed += oldGone ? 1 : 0;
    }
    if (!oldGone) release();
    if (seat && game::vehicle() == v && speed > 2.f) VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, speed, FALSE);
    util::log("spawn \"%s\": made at (%.1f, %.1f, %.1f) heading %.2f, ground %s %.1f, %d earlier removed%s, %s", label.c_str(),
              spot.pos.x, spot.pos.y, spot.pos.z, spot.heading, spot.level ? "found at" : "assumed at", spot.ground, removed,
              inOld && !oldGone ? " (the one you were in stayed: you're still in it)" : "",
              seat ? (game::vehicle() == v ? "you're in it" : "you didn't get in") : "you stay where you are");
    util::notify("Spawned %s", label.c_str());

    // 5. Its first second is watched (vehicles::tick): one that sinks through the ground is put back.
    g_watch.push_back({v, spot, label, util::now() + 1.0});
}

// label: what to show (the typed text for typed spawns, the pretty name for list entries).
void spawn(uint64_t key, const std::string& label, const std::string& setup = std::string(),
           std::function<void(const Vehicle&)> then = {}) {
    if (g_despawnPrev) g_requests.clear();  // one at a time: the newest request replaces one still waiting
    if (g_requests.size() >= 8) return util::notify("Still spawning: wait for the vehicles already on their way");
    g_requests.push_back({key, label, setup, std::move(then)});
    if (g_spawnJob) return;  // the job that's queued or running takes this one too
    g_spawnJob = jobs::post("Spawning a vehicle", [] {
        while (!g_requests.empty()) {
            const Request r = g_requests.front();
            g_requests.erase(g_requests.begin());
            spawnNow(r.key, r.label, r.setup, r.then);
        }
        g_spawnJob = false;
    });
    if (!g_spawnJob) g_requests.clear();
}

// were in). The game won't delete a vehicle someone still sits in, and CLEAR_PED_TASKS_IMMEDIATELY doesn't always get you
// out in the same frame: everyone is taken out first (you're put beside it if you're still in), then the delete is tried
// for up to a second. A job: it waits for the game between tries.
void deleteVehicleJob(Vehicle v, std::string name) {
    if (!game::exists(v)) return util::notify("Nothing to delete");
    jobs::post(i18n::tr("Deleting a vehicle").c_str(), [v, name]() mutable {
        if (!game::exists(v)) return prune();  // gone already (deleted, or the game took it) while the job waited
        const Ped me = game::me();
        bool wasIn = false;
        for (int seat = -1; seat < 8; ++seat) {
            const Ped p = VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, seat);
            if (!game::exists(p)) continue;
            wasIn = wasIn || p == me;
            TASK::CLEAR_PED_TASKS_IMMEDIATELY(p, FALSE, FALSE);
        }
        if (wasIn) {
            WAIT(0);
            if (game::vehicle() == v) game::teleport(me, game::offset(v, -2.5f, 0.f, 0.f));
            WAIT(150);
        }
        int tries = 0;
        bool gone = false;
        while (!gone && tries < 10) {
            ++tries;
            gone = game::deleteEntity(v);
            if (!gone) WAIT(100);
        }
        prune();
        if (gone) {
            if (tries > 1) util::log("vehicles: %s deleted on try %d", name.c_str(), tries);
            return util::notify("Deleted %s", name.c_str());
        }
        int occupied = 0;
        for (int seat = -1; seat < 8; ++seat) occupied += game::exists(VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, seat)) ? 1 : 0;
        util::log("vehicles: %s still exists after %d tries (%d seat(s) taken, you %s in it)", name.c_str(), tries, occupied,
                  game::vehicle() == v ? "still" : "not");
        util::notify("Couldn't delete %s", name.c_str());
    });
}

void deleteAllSpawned() {
    prune();
    int n = 0;
    for (Vehicle v : g_spawned) {
        if (game::vehicle() == v) TASK::CLEAR_PED_TASKS_IMMEDIATELY(game::me(), FALSE, FALSE);
        if (game::deleteEntity(v)) ++n;
    }
    prune();
    if (!n) util::notify("Nothing to delete");
    else util::notify(n == 1 ? "Deleted %d spawned vehicle" : "Deleted %d spawned vehicles", n);
}

// Puts the model of the vehicle you're in, with its exact key and version, in vehicles_captured.txt under "Captured".
void captureCurrent() {
    Vehicle v = game::vehicle();
    if (!v.valid()) return util::notify("Get in the vehicle you want to add first");
    const uint64_t key = game::modelOf(v);
    const models::Model* known = models::find(models::VEHICLES, key);
    const std::string name = known ? known->name : util::fmt("0x%016llX", (unsigned long long)key);
    // livery), so the key alone gave the plain car back. Its kit's presets and its parts are saved with it, under a
    // name you give it; spawned again, the preset that gives those parts is applied.
    vpresets::Setup s;
    s.preset = presetOf(v);              // a preset KastCity put on it, if it did
    s.presets = vpresets::possible(v);   // else the one of its kit's presets that gives its parts, found when spawned
    s.items = vpresets::items(v);
    util::log("capture %s: kit 0x%08X, %zu parts, %zu presets, preset 0x%08X", name.c_str(), vpresets::kitOf(v), s.items.size(),
              s.presets.size(), s.preset);
    const std::string shown = known ? models::vehicleName(*known) : name;
    ui::textInput(i18n::tr("Name it (e.g. Police Lowline):"), shown, [s, key, name, shown](const std::string& typed) {
        vpresets::Setup c = s;
        c.name = util::trim(typed).empty() ? shown : util::trim(typed);
        const std::string setup = vpresets::encode(c);
        const std::string line = util::fmt("Captured|%s|0x%016llX|%s\n", name.c_str(), (unsigned long long)key, setup.c_str());
        const std::wstring path = util::dataDir() + L"vehicles_captured.txt";  // its own file: an update's vehicles.txt replaces the old one
        FILE* f = _wfopen(path.c_str(), L"ab");
        if (!f) return util::notify(i18n::tr("Couldn't open vehicles_captured.txt to add it").c_str());
        fwrite(line.data(), 1, line.size(), f);
        fclose(f);
        models::load();
        util::log("captured vehicle model %s (0x%016llX): %s", name.c_str(), (unsigned long long)key, setup.c_str());
        util::notify(i18n::tr(c.empty() ? "Added %s under Captured (its version couldn't be read: it spawns as the plain car)"
                                        : "Added %s under Captured").c_str(), c.name.c_str());
        ui::refresh();
    });
}

void addModelItems(ui::Menu& menu, const std::vector<int>& idx, const std::string& filter) {
    auto& all = models::list(models::VEHICLES);
    std::string f = util::lower(filter);
    std::vector<std::string> seen;
    for (int i : idx) {
        const models::Model& m = all[size_t(i)];
        if (!shown(m)) continue;
        if (!f.empty() && util::lower(m.name).find(f) == std::string::npos &&
            util::lower(models::prettyName(m.name)).find(f) == std::string::npos &&
            util::lower(models::vehicleName(m)).find(f) == std::string::npos)
            continue;
        const std::string id = util::fmt("%016llX|", (unsigned long long)m.key) + m.setup;
        if (std::find(seen.begin(), seen.end(), id) != seen.end()) continue;
        seen.push_back(id);
        uint64_t key = m.key;
        std::string pretty = models::vehicleName(m);
        const std::string setup = m.setup;
        if (!setup.empty()) {  // a version: its name ("Police Lowline")
            const vpresets::Setup s = vpresets::decode(setup);
            pretty = !s.name.empty() && m.category != "Captured" ? variantName(m.name, s, s.name) : s.name.empty() ? util::fmt("%s (captured version)", pretty.c_str()) : s.name;
        }
        menu.action(pretty, modelDesc(m) + "  " + i18n::tr("Right: every version of it."), [key, pretty, setup] { spawn(key, pretty, setup); })
            .right([key] {
                g_versionsKey = key;
                ui::push(g_versionsMenu);
            }, "Versions")
            .thing("vehicle", id);
        if (m.state < 0) menu.na();
    }
}

int visibleCount(const models::Category& c) {
    auto& all = models::list(models::VEHICLES);
    int n = 0;
    for (int i : c.items) n += shown(all[size_t(i)]) ? 1 : 0;
    return n;
}

void searchPrompt(int menuId) {
    ui::textInput("Search vehicles (part of a name):", ui::get(menuId).filter, [menuId](const std::string& s) {
        ui::get(menuId).filter = s;
        ui::refresh();
    });
}

// ---- options helpers ----
void repair(Vehicle v) {
    VEHICLE::SET_VEHICLE_FIXED(v);
    VEHICLE::SET_VEHICLE_ENGINE_HEALTH(v, 1000.f);
    VEHICLE::SET_VEHICLE_BODY_HEALTH(v, 1000.f);
    VEHICLE::SET_VEHICLE_PETROL_TANK_HEALTH(v, 1000.f);
    VEHICLE::SET_VEHICLE_DIRT_LEVEL(v, 0.f);
}
Vehicle needVehicle() {
    Vehicle v = game::vehicle();
    if (!v.valid()) util::notify("Get in a vehicle first");
    return v;
}

// Vehicle Modifications > Next / Previous Preset: the presets of the car's current kit, in turn (a plain Lowline's 4 paint
// and trim presets; a police Lowline's 6 police liveries).
void cycleVersion(int dir) {
    Vehicle v = needVehicle();
    if (!v.valid()) return;
    if (!vpresets::supported()) return util::notify(i18n::tr("Presets need natives this game build doesn't have").c_str());
    const std::vector<uint32_t> list = vpresets::possible(v);
    const models::Model* m = models::find(models::VEHICLES, game::modelOf(v));
    const std::string name = m ? models::vehicleName(*m) : i18n::tr("This vehicle");
    if (list.empty()) {
        g_versionText.clear();
        return util::notify(i18n::tr("%s: the game lists no presets for it").c_str(), name.c_str());
    }
    const uint32_t cur = presetOf(v);
    int idx = -1;
    for (size_t i = 0; i < list.size(); ++i) if (list[i] == cur) idx = int(i);
    const int n = int(list.size());
    idx = idx < 0 ? (dir > 0 ? 0 : n - 1) : (idx + dir + n) % n;
    const uint32_t p = list[size_t(idx)];
    if (vpresets::bodyless(p)) jobs::post("Applying a preset", [v, p] { vpresets::applyKeepingBody(v, p); });  // waits frames
    else vpresets::apply(v, p);
    rememberPreset(v, p);
    if (vtrackers::enabled() && vtrackers::presetHasTracker(list[size_t(idx)])) vtrackers::watch(v, true, name);  // keep the look, lose the tracker
    g_versionText = util::fmt("%d of %d", idx + 1, n);
    util::log("presets: %s preset 0x%08X (%d of %d)", name.c_str(), list[size_t(idx)], idx + 1, n);
    util::notify(i18n::tr("%s: preset %s").c_str(), name.c_str(), g_versionText.c_str());
}
}  // namespace

void spawnKey(uint64_t key, const std::string& label) { spawn(key, label); }

void spawnWith(uint64_t key, const std::string& label, const std::string& setup, std::function<void(const Vehicle&)> then) {
    spawn(key, label, setup, std::move(then));
}
uint32_t presetOf(const Vehicle& v) {
    for (const Version& x : g_versions) if (x.v == v) return x.preset;
    return 0;
}

std::string placementProbe(const std::string& model) {
    const std::string name = util::trim(model).empty() ? "cheetah2" : util::trim(model);
    const bool hex = name.size() > 2 && name[0] == '0' && (name[1] == 'x' || name[1] == 'X');
    const uint64_t key = hex ? strtoull(name.c_str() + 2, nullptr, 16) : util::modelKey(name);
    const Footprint fp = footprint(key);
    std::string out = util::fmt("vplace %s: %.2f x %.2f m", name.c_str(), fp.halfLen * 2, fp.halfWid * 2);
    const Vector3 at = game::coords(game::mover());
    alignas(16) float pos[8] = {};
    alignas(16) float hdg[4] = {};
    const bool node = game::nativeOk(kClosestNode) &&
                      PATHFIND::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING(at, reinterpret_cast<Any>(pos), reinterpret_cast<Any>(hdg), 1, 3.0f, FALSE);
    out += util::fmt("; road node %s (%.1f, %.1f, %.1f) heading %.3f, %.1f m away", node ? "found" : "none", pos[0], pos[1], pos[2], hdg[0],
                     std::hypot(pos[0] - at.x, pos[1] - at.y));
    out += util::fmt("; %zu obstacles", obstacles().size());
    Spot s;
    if (findSpot(fp, false, &s))
        out += util::fmt("; spot (%.1f, %.1f, %.1f) heading %.3f, %.1f m from you", s.pos.x, s.pos.y, s.pos.z, s.heading,
                         std::hypot(s.pos.x - at.x, s.pos.y - at.y));
    else
        out += "; no clear spot";
    return out;
}

float baseHeight(const Entity& v) { return footprint(game::modelOf(v)).bottom; }

int buildSpawner() {
    int id = ui::create("Vehicle Spawner", "vehicle_spawner");
    g_catMenu = ui::create("Category", "vehicle_category");
    g_searchMenu = ui::create("Search Vehicles", "vehicle_search");
    vpreview::init();  // the selected vehicle's picture beside the menu (0.13.0)
    // Favorites > Vehicles: Enter spawns it as from its category, Right lists every version of it.
    favorites::addKind("vehicle", "Vehicles", "Your favorite vehicles and versions: Enter spawns one, Right lists its versions.",
                       [](ui::Menu& m, const std::string& id) {
        const size_t bar = id.find('|');
        if (bar == std::string::npos) return false;
        const uint64_t key = strtoull(id.substr(0, bar).c_str(), nullptr, 16);
        const std::string setup = id.substr(bar + 1);
        auto& all = models::list(models::VEHICLES);
        for (size_t i = 0; i < all.size(); ++i) {
            if (all[i].key != key || all[i].setup != setup) continue;
            const bool rej = g_showRejected;
            g_showRejected = true;  // a favorite stays listed (grayed if the game rejects it)
            const size_t before = m.items.size();
            addModelItems(m, std::vector<int>{int(i)}, "");
            g_showRejected = rej;
            return m.items.size() == before + 1;
        }
        return false;
    });
    search::addSource("Vehicles", [](ui::Menu& m, const std::string& q) {
        std::vector<int> all(models::list(models::VEHICLES).size());
        for (size_t i = 0; i < all.size(); ++i) all[i] = int(i);
        addModelItems(m, all, q);
    }, [](const std::string& q) {
        ui::get(g_searchMenu).filter = q;
        ui::push(g_searchMenu);
    });

    ui::get(g_catMenu).rebuild = [](ui::Menu& m) {
        auto& cats = models::categories(models::VEHICLES);
        if (g_cat < 0 || g_cat >= int(cats.size())) return;
        m.title = i18n::name("category", cats[size_t(g_cat)].name, cats[size_t(g_cat)].name);
        m.action(util::fmt("Search in %s", i18n::tr(m.title).c_str()), "Filter this category by name.", [] { searchPrompt(ui::currentMenu()); });
        if (!m.filter.empty()) m.action("Clear Search", "Show the whole category again.", [] { ui::get(ui::currentMenu()).filter.clear(); ui::refresh(); });
        addModelItems(m, cats[size_t(g_cat)].items, m.filter);
    };
    ui::get(g_searchMenu).rebuild = [](ui::Menu& m) {
        m.action("Search...", "Type part of a model name, e.g. \"dom\" for every Dominator.", [] { searchPrompt(g_searchMenu); })
            .val([] { return ui::get(g_searchMenu).filter.empty() ? i18n::tr("(type)") : "\"" + ui::get(g_searchMenu).filter + "\""; });
        if (ui::get(g_searchMenu).filter.empty()) return;
        std::vector<int> all(models::list(models::VEHICLES).size());
        for (size_t i = 0; i < all.size(); ++i) all[i] = int(i);
        addModelItems(m, all, m.filter);
    };

    // kit is a version the game sells (Police Lowline, Stanier G2 Taxi...); its presets differ by paint, trim, livery or
    // department. Reached with Right on any vehicle in the lists.
    g_versionsMenu = ui::create("Versions", "vehicle_spawner");
    ui::get(g_versionsMenu).remember = false;
    ui::get(g_versionsMenu).rebuild = [](ui::Menu& m) {
        const models::Model* mm = models::find(models::VEHICLES, g_versionsKey);
        if (!mm) { m.info("No vehicle", "Press Right on a vehicle in the Spawner's lists."); return; }
        const std::string title = models::vehicleName(g_versionsKey).empty() ? models::vehicleName(*mm) : models::vehicleName(g_versionsKey);
        m.title = title;
        const uint64_t key = g_versionsKey;
        const std::string modelName = mm->name;
        m.action(util::fmt(i18n::tr("%s (as the game makes it)").c_str(), title.c_str()), "The plain vehicle: the game picks its "
                 "paint and trim.", [key, title] { spawn(key, title); });
        const std::vector<vshop::Kit>& kits = vshop::kitsOf(modelName);
        int total = 0;
        for (size_t k = 0; k < kits.size(); ++k) {
            const vshop::Kit& kit = kits[k];
            if (kit.presets.empty()) continue;
            std::string name = kit.name.empty() ? util::fmt(i18n::tr("%s (Version %d)").c_str(), title.c_str(), int(k) + 1) : kit.name;
            if (k > 0 && name == title) name = util::fmt(i18n::tr("%s (Version %d)").c_str(), title.c_str(), int(k) + 1);
            for (size_t p = 0; p < kit.presets.size(); ++p) {
                const std::string label = kit.presets.size() == 1 ? name : util::fmt("%s %d", name.c_str(), int(p) + 1);
                const std::string setup = vpresets::encode([&] { vpresets::Setup s; s.name = label; s.preset = kit.presets[p]; return s; }());
                m.action(label, util::fmt(i18n::tr("Preset %d of %d on this version's kit (%08X): the game's own paint, trim, livery and "
                         "parts for it.").c_str(), int(p) + 1, int(kit.presets.size()), kit.kit), [key, label, setup] { spawn(key, label, setup); });
                ++total;
            }
        }
        if (!total) m.info("No presets", "The game files list no presets for this vehicle: it has only the plain version.");
    };

    ui::get(id).rebuild = [](ui::Menu& m) {
        m.toggle("Spawn Inside", &g_spawnInside, "Puts you in the driver's seat as soon as it spawns. Off: it "
                 "appears in the nearest clear spot ahead.")
            .toggle("Despawn Previous", &g_despawnPrev, "One spawned vehicle at a time: the last one is deleted when "
                    "you spawn another (you're moved over if you're in it). Off: they stay, up to the Spawn Limit.")
            .list("Placement", &g_place, {"Beside You", "On the Road"},
                  "Beside You: the nearest clear spot ahead or around you. On the Road (EXP): lined up on the "
                  "nearest road, facing traffic.")
            .toggle(i18n::tr("No Trackers"), &vtrackers::enabled(), i18n::tr("Spawned vehicles come without a "
                    "tracker. If one won't come off, you get a tracker-free version (paint may differ). Remove "
                    "Tracker does it for the car you're in."))
            .saveAs("No Trackers")
            .toggle("No Key Needed", &vnokey::enabled(), "Spawned vehicles start without the Key Cloner, at any "
                    "point in the story: no \"Clone Key\", the engine just starts.")
            .integer("Spawn Limit", &g_limit, 2, 50, 1, "%d", "With Despawn Previous off: how many spawned vehicles "
                     "are kept. The oldest goes first (never the one you're in).")
            .action("Delete Last Spawned", "Remove the last vehicle you spawned.", [] { deleteVehicleJob(g_last, g_lastName); })
            .val([] { return game::exists(g_last) ? g_lastName : std::string(); })
            .action("Delete All Spawned", "Remove every vehicle this spawner made that's still in the world.", [] { deleteAllSpawned(); })
            .val([] { return g_spawned.empty() ? std::string() : util::fmt("%zu", g_spawned.size()); })
            .link("Search All Vehicles", g_searchMenu, "Find any vehicle by name.")

            .action("Spawn by Model Name...",
                    "Type a model name exactly as in the game files (e.g. banshee), or a 64-bit key (0x...).", [] {
                ui::textInput("Model name or 0x key:", "", [](const std::string& typed) {
                    std::string s = util::trim(typed);
                    if (s.empty()) return;
                    bool hex = s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X');
                    spawn(hex ? strtoull(s.c_str() + 2, nullptr, 16) : util::modelKey(s), s);  // label: exactly as typed
                });
            })
            .action(i18n::tr("Add Current Vehicle to List"), i18n::tr("Sit in any vehicle (a police car, a mission "
                    "car...) and press this: its model and version are saved under Captured with your name, so you "
                    "can spawn it any time."), [] { captureCurrent(); });
        auto& cats = models::categories(models::VEHICLES);
        for (size_t c = 0; c < cats.size(); ++c) {
            int n = visibleCount(cats[c]);
            if (n == 0) continue;
            int ci = int(c);
            m.link(i18n::name("category", cats[c].name, cats[c].name), g_catMenu, util::fmt("%d vehicles. Select one to spawn it.", n), [ci] {
                 g_cat = ci;
                 ui::get(g_catMenu).filter.clear();
             })
                .val([n] { return util::fmt("%d", n); });
        }
        m.action("Vale Çağır (Son Aracını Getir)", "Son bindiğin aracı onarıp temizleyerek hemen yol kenarına getirir.", [] { kc::vehicle::callValet(); });
    m.toggle("Vehicle Pictures", vpreview::enabled(), "Shows the selected vehicle's own picture from the game in "
                 "a card beside the menu. Read from the game's files; nothing downloaded. Same as Settings > "
                 "Appearance > Picture Previews.", [] { settingsm::save(); })
            .noSave()
            .markNew("0.13.0");
        m.toggle("Show Rejected Models", &g_showRejected, "Also list names the game rejected (for research: they can't spawn).", [] { ui::refresh(); })
            .info("Models Checked", "Vehicles are checked in the background against the running game.",
                  [] { return util::fmt("%d / %zu", models::checked(models::VEHICLES), models::list(models::VEHICLES).size()); });
    };
    return id;
}

int buildOptions() {
    // thing: Auto Drive, what a mod shop changes (Vehicle Modifications: paint, presets, the tracker, nitrous), how it
    // drives (Performance), Vehicle Jump, keeping it in one piece, fuel and keys, the Speedometer. The pages split off
    // keep their rows' remembered values under vehicle_options.
    int id = ui::create("Vehicle", "vehicle_options");
    const int speedo = speedometer::buildMenu();
    const int shop = vshop::buildMenu();
    const int wheels = vshop::wheelsMenu();
    const int saved = vsaved::buildMenu();
    const int autoDrive = vautodrive::buildMenu();
    const int perfM = ui::create("Performance", "vehicle_performance");
    const int jumpM = ui::create("Vehicle Jump", "vehicle_jump");
    const int protM = ui::create("Protection & Repair", "vehicle_protection");
    const int fuelM = ui::create("Fuel & Keys", "vehicle_fuel");
    for (int sub : {perfM, jumpM, protM, fuelM}) ui::get(sub).rememberAs = "vehicle_options";
    const int mods = vcustom::buildMenu([](ui::Menu& m) {
        m
        .action(i18n::tr("Next Preset"), i18n::tr("Puts the game's next preset on your car: paint and trim, or "
                "department and livery on police cars. Add Current Vehicle to List keeps the one you like."), [] { cycleVersion(+1); })
        .val([] { return g_versionText; })
        .action(i18n::tr("Previous Preset"), i18n::tr("The one before."), [] { cycleVersion(-1); })
        .action(i18n::tr("Remove Tracker"), i18n::tr("Takes the tracker off the car you're in (spawned, stolen or "
                "owned) and checks it. Its look doesn't change."), [] {
            Vehicle v = needVehicle();
            if (v.valid()) vtrackers::watch(v, true, std::string(), true);
        })
        .val([] {
            static double s_next = 0;
            static Vehicle s_v;
            static std::string s_text;
            const double now = util::now();
            const Vehicle v = game::vehicle();
            if (now >= s_next || v != s_v) { s_next = now + 0.5; s_v = v; s_text = vtrackers::status(v); }
            return s_text;
        })
        .action("Police Siren", "Gives your car or bike a police siren and lights; the horn turns it on and off. The "
                "first use each session takes a few seconds. Build 1.0.2.1 only.", [] {
            Vehicle v = needVehicle();
            if (v.valid()) siren::add(v);
        })
        .markNew("0.11.0");  // works in game (2026-12-11): no EXP
    });
    std::vector<std::string> powers(std::begin(kPowerNames), std::end(kPowerNames));
    ui::get(id)
        .action("Instant Repair", "Fix engine, body and fuel tank, and wash it.", [] {
            Vehicle v = needVehicle();
            if (v.valid()) { repair(v); util::notify("Vehicle repaired"); }
        })
        .action("Flip Upright", "Puts the vehicle back on its wheels.", [] {
            Vehicle v = needVehicle();
            if (!v.valid()) return;
            Vector3 r = ENTITY::GET_ENTITY_ROTATION(v, 2);
            ENTITY::SET_ENTITY_ROTATION(v, game::vec(0, 0, r.z), 2, TRUE);
        })
        .link("Mod Shop", shop, "Every slot and part the game lists for the vehicle you're in: engine, brakes, body "
              "kit, rims, liveries, lights... Full Upgrade, Random Look and Back to Stock too.")
        .markNew("0.11.1")
        .link("Wheels & Tires", wheels, "Rims, tires, wheel size, width, camber, ride height, tire grip and more; "
              "Bulletproof Tires.")
        .markNew("0.11.1")
        .link("Saved Vehicles", saved, "Save the vehicle you're in exactly as it is (paint, parts, wheels...) and "
              "spawn it again any time. 10 slots, up to 200.")
        .val([] { return vsaved::usedText(); })
        .markNew("0.11.1")
        .link("Auto Drive", autoDrive, "Your vehicle drives itself to the waypoint, a saved spot or a named place, "
              "or cruises around.")
        .val([] { return vautodrive::active() ? i18n::tr("Driving") : std::string(); })
        .link("Vehicle Modifications", mods, "Custom paint in any color, the game's presets (police and taxi "
              "versions too), the tracker, a police siren and nitrous.")
        .link("Performance", perfM, "Engine power, top speed, grip, Max Performance, a speed boost and a dead stop.")
        .link("Vehicle Jump", jumpM, "The vehicle you drive hops 1-10 m on a key you pick, the same height on a bike or a truck.")
        .link("Protection & Repair", protM, "Indestructible, kept repaired, and fixed tyres.")
        .val([] { return g_god ? i18n::tr("Indestructible") : std::string(); })
        .link("Fuel & Keys", fuelM, "Refuel, Infinite Fuel, and starting any car without the Key Cloner.")
        .link("Speedometer", speedo, "Your vehicle's speed on screen: units, position, peak speed and an accuracy check.")
        .val([] { return i18n::tr(speedometer::enabled() ? "On" : "Off"); })
        .action("Delete Current Vehicle", "Removes the vehicle you're in (you're put on foot first).", [] {
            Vehicle v = needVehicle();
            if (!v.valid()) return;
            const models::Model* m = models::find(models::VEHICLES, game::modelOf(v));
            deleteVehicleJob(v, m ? models::vehicleName(*m) : i18n::tr("the vehicle"));
        });
    ui::get(perfM)
        .list("Engine Power", &g_power, powers, "Engine power multiplier, held every frame while you drive.", [] {
            Vehicle v = game::vehicle();
            if (g_power == 0 && v.valid()) VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(v, 1.0f);
        })
        .integer("Top Speed Boost", &g_topSpeed, 0, 100, 5, "+%d%%",
                 "Raises top speed by this percentage in every vehicle you drive.", [] {
            Vehicle v = game::vehicle();
            if (v.valid()) VEHICLE::MODIFY_VEHICLE_TOP_SPEED(v, float(g_topSpeed));
        })
        .list("Brake Power", &g_brake, std::vector<std::string>(std::begin(kBrakeNames), std::end(kBrakeNames)),
              "Stronger brakes for the vehicle you drive: 2x to 10x, or Instant (a dead stop). Reversing isn't "
              "affected. Not on boats, aircraft or trailers.")
        .markNew("0.11.1")
        .real("Grip", &g_grip, 1.0f, 5.0f, 0.5f, "%.1fx", "Presses the vehicle you drive onto the road for more grip "
              "and less rolling over, growing with speed. 1x is stock, 3x works well. Not on boats or aircraft.")
        .markNew("0.11.0")
        .action("Max Performance", "Engine x5, +40% top speed, indestructible, repaired.", [] {
            Vehicle v = needVehicle();
            if (!v.valid()) return;
            g_power = 4;
            g_topSpeed = 40;
            g_god = true;
            repair(v);
            VEHICLE::MODIFY_VEHICLE_TOP_SPEED(v, 40.f);
            util::notify("Max performance");
        })
        .action("Speed Boost", "Adds 15 m/s in the direction you're facing.", [] {
            Vehicle v = needVehicle();
            if (v.valid()) VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, ENTITY::GET_ENTITY_SPEED(v) + 15.f, FALSE);
        })
        .action("Stop", "Brings the vehicle to a dead stop.", [] {
            Vehicle v = needVehicle();
            if (v.valid()) VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, 0.f, FALSE);
        })
        .toggle("Cruise Control", &g_cruise, "Holds your current vehicle speed until you press brake (S) or handbrake (Space).", [] {
            const Vehicle v = game::vehicle();
            g_cruiseSpeed = (g_cruise && game::exists(v)) ? ENTITY::GET_ENTITY_SPEED(v) : 0.f;
        })
        .toggle("Drift Mode", &g_drift, "Reduces rear tyre grip and adds controllable rear slide.", [] {
            const Vehicle v = game::vehicle();
            if (!g_drift && game::exists(v)) VEHICLE::SET_VEHICLE_FRICTION_OVERRIDE(v, 1.0f);
        })
        .real("Drift Slide Force", &g_driftForce, 0.5f, 12.0f, 0.5f, "%.1f",
              "How strongly the rear slides out while steering (lower = more control, less spin).")
        .real("Drift Speed Assist", &g_driftAssist, 0.0f, 5.0f, 0.5f, "%.1f",
              "Forward push during a drift so the car keeps moving through turns.");
    ui::get(jumpM)
        .action("Vehicle Jump", "The vehicle you drive hops up to Vehicle Jump Height, keeping its speed. Once a "
                "second, from the ground. Set Vehicle Jump Key to use it while driving.", [] {
            std::string why;
            if (vehicleJump(util::now(), &why) == VJumpNo::Other) util::notify("%s", why.c_str());
        })
        .markNew("0.11.0")
        .real("Vehicle Jump Height", &g_vjumpHeight, 1.0f, 10.0f, 0.5f, "%.1f m", "How high Vehicle Jump lifts the vehicle, in "
              "metres (3 m clears a car).")
        .markNew("0.11.0")
        .action("Vehicle Jump Key", "The key that makes your vehicle hop. Press this, then a key, or hold one pad "
                "button and press another. Esc: no key. Right clears it.",
                [] { settingsm::rebindHotkey(ui::Hotkey::VehicleJump); })
        .val([] { return settingsm::hotkeyValue(ui::Hotkey::VehicleJump); })
        .right([] { settingsm::clearHotkey(ui::Hotkey::VehicleJump); }, "Clear Hotkey")
        .markNew("0.11.0");
    ui::get(protM)
        .toggle("Indestructible", &g_god, "Your vehicle can't be damaged and its tyres can't burst.", [] {
            Vehicle v = game::vehicle();
            if (!g_god && v.valid()) {
                ENTITY::SET_ENTITY_INVINCIBLE(v, FALSE);
                VEHICLE::SET_VEHICLE_CAN_BE_VISIBLY_DAMAGED(v, TRUE);
                VEHICLE::SET_VEHICLE_TYRES_CAN_BURST(v, TRUE);
            }
        })
        .toggle("Auto Repair", &g_autoRepair, "Repairs the vehicle you're in as soon as it takes damage. An "
                "undamaged car is left alone.")
        .action("Fix Tyres", "Repair every tyre.", [] {
            Vehicle v = needVehicle();
            if (v.valid()) for (int t = 0; t < tires::kCount; ++t) VEHICLE::SET_VEHICLE_TYRE_FIXED(v, t);
        });
    ui::get(fuelM)
        .action("Refuel", "Fills the tank of the vehicle you're in. Value: the fuel in it now, as the game counts it.", [] {
            Vehicle v = needVehicle();
            if (!v.valid()) return;
            if (!vfuel::refuel(v)) return util::notify("Refuel needs a native this game build doesn't have");
            util::notify("Refuelled");
        })
        .val([] {
            static double s_next = 0;
            static Vehicle s_v;
            static std::string s_text;
            const double now = util::now();
            const Vehicle v = game::vehicle();
            if (now >= s_next || v != s_v) { s_next = now + 0.5; s_v = v; s_text = vfuel::status(v); }
            return s_text;
        })
        .toggle("Infinite Fuel", &vfuel::infinite(), "Keeps the tank full in any vehicle you get into. Off: it burns "
                "fuel again.")
        .action("Unlock (No Key)", "Unlocks the car you're in and clears its immobilizer, so you can start it "
                "without the Key Cloner. Any car, any point in the story.", [] {
            Vehicle v = needVehicle();
            if (!v.valid()) return;
            if (!vnokey::supported()) return util::notify("Unlock needs natives this game build doesn't have");
            vnokey::unlock(v);
            util::notify("Unlocked: no key needed");
        });
    return id;
}

void tick(double now) {
    vtrackers::tick(now);
    vnokey::tick(now);
    vfuel::tick(now);
    vautodrive::tick(now);
    vcustom::tick(now);
    vshop::tick(now);
    {
        const Vehicle cv = game::vehicle();
        static Vehicle s_driftCar;
        if (!g_drift || (s_driftCar.valid() && s_driftCar != cv)) {
            if (s_driftCar.valid() && game::exists(s_driftCar))
                VEHICLE::SET_VEHICLE_FRICTION_OVERRIDE(s_driftCar, 1.0f);
            s_driftCar = {};
        }
        if (g_drift && game::exists(cv) && roadVehicle(game::modelOf(cv)) &&
            VEHICLE::IS_VEHICLE_ON_ALL_WHEELS(cv) && !ENTITY::IS_ENTITY_IN_AIR(cv)) {
            VEHICLE::SET_VEHICLE_FRICTION_OVERRIDE(cv, 0.10f);
            s_driftCar = cv;
            const int tMs = MISC::GET_GAME_TIMER();
            float dt = (g_driftMs >= 0 && tMs > g_driftMs) ? float(tMs - g_driftMs) / 1000.f : 0.f;
            g_driftMs = tMs;
            if (dt > 0.f && dt <= 0.1f) {
                const float spd = ENTITY::GET_ENTITY_SPEED(cv);
                if (spd > 4.0f) {
                    float steer = 0.f;
                    if (ui::keyDown('A')) steer -= 1.f;
                    if (ui::keyDown('D')) steer += 1.f;
                    util::Pad pad{};
                    if (steer == 0.f && util::padState(&pad)) {
                        float lx = float(pad.lx) / 32768.f;
                        if (std::fabs(lx) > 0.15f) steer = lx;
                    }
                    if (std::fabs(steer) > 0.05f) {
                        const float k = std::min(1.2f, spd / 18.f);
                        const float kick = -steer * g_driftForce * k * dt;
                        ENTITY::APPLY_FORCE_TO_ENTITY(cv, 1, game::vec(kick, g_driftAssist * k * dt, 0.f),
                                                      game::vec(0.f, -1.0f, 0.f), 0, TRUE, TRUE, TRUE, FALSE, TRUE);
                    }
                }
            }
        } else {
            g_driftMs = -1;
        }
        if (g_cruise && game::exists(cv) && VEHICLE::IS_VEHICLE_ON_ALL_WHEELS(cv)) {
            if (!phone::isTyping() && (ui::keyDown('S') || ui::keyDown(VK_SPACE))) {
                g_cruise = false;
                util::notify("Cruise Control off");
            } else {
                if (g_cruiseSpeed < 1.f) g_cruiseSpeed = ENTITY::GET_ENTITY_SPEED(cv);
                if (g_cruiseSpeed >= 1.f) VEHICLE::SET_VEHICLE_FORWARD_SPEED(cv, g_cruiseSpeed, TRUE);
            }
        } else if (!g_cruise) {
            g_cruiseSpeed = 0.f;
        }
    }
    // A vehicle that sinks through the ground in its first second is put back where it was made, once.
    for (size_t i = 0; i < g_watch.size();) {
        Watch& w = g_watch[i];
        bool done = now > w.until || !game::exists(w.v);
        if (!done) {
            const Vector3 at = game::coords(w.v);
            if (at.z < w.spot.ground - 3.f) {
                game::teleport(w.v, w.spot.pos);
                ENTITY::SET_ENTITY_VELOCITY(w.v, game::vec(0.f, 0.f, 0.f));
                util::log("spawn \"%s\": it sank to z %.1f (ground %.1f): put back at %.1f", w.label.c_str(), at.z, w.spot.ground, w.spot.pos.z);
                done = true;
            }
        }
        if (done) g_watch.erase(g_watch.begin() + long(i));
        else ++i;
    }
    if (now >= g_nextPrune && !g_spawnJob) {  // vehicles the game or Clear Area removed (not while a spawn runs)
        g_nextPrune = now + 2.0;
        prune();
    }
    vjumpTick(now);
    if (ui::hotkeyPressed(ui::Hotkey::VehicleJump)) {
        std::string why;
        if (vehicleJump(now, &why) == VJumpNo::Other) util::notify("%s", why.c_str());
    }
    Vehicle v = game::vehicle();
    if (!v.valid()) { g_gripMs = g_brakeMs = -1; return; }
    if (g_power > 0) VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(v, kPower[g_power]);
    downforce(v);
    brakes(v);
    if (now < g_nextSlow) return;
    g_nextSlow = now + 0.5;
    if (g_god) {
        ENTITY::SET_ENTITY_INVINCIBLE(v, TRUE);
        VEHICLE::SET_VEHICLE_CAN_BE_VISIBLY_DAMAGED(v, FALSE);
        VEHICLE::SET_VEHICLE_TYRES_CAN_BURST(v, FALSE);
    }
    if (g_autoRepair && damaged(v)) repair(v);
    static Vehicle s_topApplied;
    static int s_topVal = 0;
    if (s_topApplied != v || s_topVal != g_topSpeed) {
        if (g_topSpeed > 0 || (s_topApplied == v && s_topVal != 0)) {
            VEHICLE::MODIFY_VEHICLE_TOP_SPEED(v, float(g_topSpeed));
        }
        s_topApplied = v;
        s_topVal = g_topSpeed;
    }
}

void applyUpgradeBoost(Vehicle v) {
    if (!game::exists(v)) return;
    if (g_power < 3) g_power = 3;         // at least 3x engine power
    if (g_topSpeed < 30) g_topSpeed = 30; // at least +30% top speed
    VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(v, kPower[g_power]);
    VEHICLE::MODIFY_VEHICLE_TOP_SPEED(v, float(g_topSpeed));
    repair(v);
}
}  // namespace vehicles

// === KastCity Unit: fuel ===
namespace vfuel {
namespace {
constexpr uint64_t kSetLevel = 0x27AF2B2CB362AC7Bull;
constexpr uint64_t kSetMinimum = 0x6B5AE56CDDA2D72Aull;
constexpr uint64_t kRead = 0x9D3825FF88C2ACF0ull;
constexpr double kCheckEvery = 0.5, kReassertEvery = 5.0;

bool g_infinite = false;
Vehicle g_held;           // the vehicle whose minimum KastCity raised
double g_next = 0, g_reassert = 0;

void setMinimum(const Vehicle& v, float fraction) {
    if (game::exists(v) && game::nativeOk(kSetMinimum)) vh::invoke<void>(kSetMinimum, v, fraction);
}
}  // namespace

bool supported() { return game::nativeOk(kSetLevel) && game::nativeOk(kSetMinimum); }

bool read(const Vehicle& v, float* capacity, float* level) {
    if (!game::exists(v) || !game::nativeOk(kRead)) return false;
    alignas(16) float cap[4] = {}, lvl[4] = {};
    vh::invoke<void>(kRead, v, cap, lvl);
    if (capacity) *capacity = cap[0];
    if (level) *level = lvl[0];
    return cap[0] > 0.f && lvl[0] >= 0.f;
}

std::string status(const Vehicle& v) {
    float cap = 0, lvl = 0;
    if (!read(v, &cap, &lvl)) return game::exists(v) ? std::string("?") : std::string();
    const int pct = int(lvl / cap * 100.f + 0.5f);
    return util::fmt("%d%%", pct < 0 ? 0 : pct > 100 ? 100 : pct);
}

bool refuel(const Vehicle& v) {
    if (!game::exists(v) || !game::nativeOk(kSetLevel)) return false;
    vh::invoke<void>(kSetLevel, v, 1.0f);
    return true;
}

bool& infinite() { return g_infinite; }

void tick(double now) {
    if ((!g_infinite && !g_held.valid()) || now < g_next) return;  // off, and nothing to put back: no work
    g_next = now + kCheckEvery;
    const Vehicle v = game::vehicle();
    if (g_held.valid() && (!g_infinite || g_held != v)) {  // turned off, or you left that car: it burns fuel again
        setMinimum(g_held, 0.f);
        g_held = Vehicle();
    }
    if (!g_infinite || !v.valid() || !supported()) return;
    if (g_held != v || now >= g_reassert) {  // a new car at once; the same one again now and then, in case the game reset it
        setMinimum(v, 1.0f);
        if (g_held != v) util::log("fuel: infinite fuel on the vehicle you're in");
        g_held = v;
        g_reassert = now + kReassertEvery;
    }
}

}  // namespace vfuel

// === KastCity Unit: siren ===
namespace siren {

#if defined(_WIN32) && defined(_MSC_VER)
namespace {
constexpr uint32_t kParts[] = {0x4FD248B1u, 0xE98F6CA0u, 0xECEABCD5u, 0x8B99F1D5u};
constexpr int kCount = int(sizeof kParts / sizeof kParts[0]);
constexpr uint32_t kHashOff = 0x20;
constexpr uint64_t kTagAt8 = 0xFFFF;  // the low 16 bits of +0x08 of every item definition seen (the rest varies)
constexpr size_t kChunk = 0x10000, kPerFrame = size_t(8) << 20;
constexpr uintptr_t kNear = uintptr_t(128) << 20;  // read this far around the car's own definitions first
constexpr size_t kMaxBlock = size_t(4) << 30;
constexpr uint64_t kImageSize = 0x0B06D000;  // 1.0.2.1's image (vehmods.cpp checks it)

uint64_t g_defs[kCount] = {};
uint64_t g_imageLo = 0, g_imageHi = 0;  // the game's image: a definition's type points into it
bool g_busy = false;

// ---- guarded memory access. No C++ objects live in this function (SEH rules). ---------------------------------------
bool guardedCopy(void* dst, uintptr_t src, size_t n) {
    __try {
        memcpy(dst, reinterpret_cast<const void*>(src), n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int indexOf(uint32_t hash) {
    for (int i = 0; i < kCount; ++i) if (kParts[i] == hash) return i;
    return -1;
}

bool knownType(uint64_t t) { return t >= g_imageLo && t < g_imageHi; }

// def is still part `i`'s definition: a type in the game's image, the tag and the hash.
bool isDef(uint64_t def, int i) {
    uint64_t head[2] = {};
    uint32_t hash = 0;
    return def && guardedCopy(head, def, sizeof head) && guardedCopy(&hash, def + kHashOff, 4) && knownType(head[0]) &&
           (head[1] & 0xFFFF) == kTagAt8 && hash == kParts[i];
}

bool haveAll() {
    for (int i = 0; i < kCount; ++i) if (!isDef(g_defs[i], i)) return false;
    return true;
}

// The catalog way: an entry per item definition. Trusted when the catalog's entry for one of the car's own parts is the
// definition the car holds (so its entries are the definitions addPart takes), and each found one checks out.
bool fromCatalog(const std::vector<vmods::Part>& car) {
    if (car.empty()) return false;
    const uint32_t probe = car.front().hash;
    uint32_t hashes[kCount + 1];
    for (int i = 0; i < kCount; ++i) hashes[i] = kParts[i];
    hashes[kCount] = probe;
    uint64_t found[kCount + 1] = {};
    if (!vmods::findItems(hashes, kCount + 1, found)) {
        util::log("siren: the item catalog couldn't be read");
        return false;
    }
    if (found[kCount] != car.front().def) {
        util::log("siren: the catalog's %08X is %llX, the car's %llX: not the definitions, searching", probe,
                  (unsigned long long)found[kCount], (unsigned long long)car.front().def);
        return false;
    }
    for (int i = 0; i < kCount; ++i)
        if (!isDef(found[i], i)) {
            util::log("siren: %08X isn't in the catalog as a definition (%llX)", kParts[i], (unsigned long long)found[i]);
            return false;
        }
    for (int i = 0; i < kCount; ++i) g_defs[i] = found[i];
    return true;
}

// Looks for the four in [lo, hi), committed readable memory only. Worker fiber: waits a frame every 8 MB.
void scanRange(uintptr_t lo, uintptr_t hi, std::vector<uint8_t>& buf, size_t& frame, size_t& total) {
    const DWORD readable = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE |
                           PAGE_EXECUTE_WRITECOPY;
    const uintptr_t own = reinterpret_cast<uintptr_t>(buf.data());
    uintptr_t at = lo;
    MEMORY_BASIC_INFORMATION mi{};
    while (at < hi && !haveAll() && VirtualQuery(reinterpret_cast<const void*>(at), &mi, sizeof mi)) {
        const uintptr_t rb = reinterpret_cast<uintptr_t>(mi.BaseAddress), re = std::min<uintptr_t>(rb + mi.RegionSize, hi);
        if (re <= at) break;
        const bool ok = mi.State == MEM_COMMIT && (mi.Protect & readable) && !(mi.Protect & (PAGE_GUARD | PAGE_NOACCESS));
        for (uintptr_t p = ok ? (at & ~uintptr_t(15)) : re; p < re; p += kChunk) {
            const size_t len = size_t(std::min<uintptr_t>(kChunk, re - p));
            // Not our own copy of what we just read: it holds the definitions too, and changes with the next chunk
            // (reading it made #70's first scan keep addresses inside the buffer and find nothing).
            if (p < own + kChunk && p + len > own) continue;
            if (!guardedCopy(buf.data(), p, len)) continue;
            for (size_t o = 0; o + kHashOff + 4 <= len; o += 16) {
                uint32_t hash;
                memcpy(&hash, &buf[o + kHashOff], 4);
                const int i = indexOf(hash);
                if (i < 0) continue;
                uint64_t tag;
                memcpy(&tag, &buf[o + 8], 8);
                if ((tag & 0xFFFF) != kTagAt8) continue;
                uint64_t type;
                memcpy(&type, &buf[o], 8);
                if (knownType(type) && !isDef(g_defs[i], i)) g_defs[i] = p + o;
            }
            frame += len;
            total += len;
            if (frame >= kPerFrame) { frame = 0; WAIT(0); }
        }
        at = re;
    }
}

// #70's way: near the car's own definitions first, then the rest of the blocks they sit in.
void scan(const std::vector<vmods::Part>& car) {
    std::vector<uint8_t> buf(kChunk);
    size_t frame = 0, total = 0;
    uintptr_t lo = UINTPTR_MAX, hi = 0;
    std::vector<std::pair<uintptr_t, uintptr_t>> blocks;  // the allocations the car's definitions sit in
    for (const auto& f : car) {
        lo = std::min<uintptr_t>(lo, f.def);
        hi = std::max<uintptr_t>(hi, f.def);
        MEMORY_BASIC_INFORMATION mi{};
        if (blocks.size() >= 4 || !VirtualQuery(reinterpret_cast<const void*>(f.def), &mi, sizeof mi)) continue;
        const uintptr_t ab = reinterpret_cast<uintptr_t>(mi.AllocationBase);
        bool seen = false;
        for (const auto& b : blocks) seen = seen || b.first == ab;
        if (!seen) blocks.push_back({ab, ab + kMaxBlock});
    }
    if (hi) scanRange(lo > kNear ? lo - kNear : 0x10000, hi + kNear, buf, frame, total);
    const size_t nearMb = total >> 20;
    for (const auto& b : blocks) if (!haveAll()) scanRange(b.first, b.second, buf, frame, total);
    util::log("siren: %d block(s), %llu MB read (%llu MB near the car's parts)", int(blocks.size()),
              (unsigned long long)(total >> 20), (unsigned long long)nearMb);
}

bool readCar(const Vehicle& v, vmods::Info* in, std::vector<vmods::Part>* parts) {
    return game::exists(v) && vmods::inspect(v, in) && in->compC1E && vmods::parts(*in, parts);
}

void addTo(Vehicle v) {
    vmods::Info in;
    std::vector<vmods::Part> now;
    if (!readCar(v, &in, &now)) return util::notify("Police Siren: can't read this vehicle's parts");
    if (!g_imageLo) {
        g_imageLo = reinterpret_cast<uint64_t>(getGameBase());
        uint64_t sz = kImageSize;
        if (g_imageLo) {
            uint32_t pe = 0, liveSz = 0;
            std::memcpy(&pe, reinterpret_cast<const void*>(g_imageLo + 0x3C), 4);
            if (pe >= 0x40 && pe <= 0x1000) {
                std::memcpy(&liveSz, reinterpret_cast<const void*>(g_imageLo + pe + 0x18 + 0x38), 4);
                if (liveSz >= kImageSize) sz = liveSz;
            }
        }
        g_imageHi = g_imageLo + sz;
    }
    if (!haveAll()) {
        const double t0 = util::now();
        const bool catalog = fromCatalog(now);
        if (!catalog) {
            if (now.empty()) return util::notify("Police Siren: can't read this vehicle's parts");
            scan(now);
        }
        util::log("siren: definitions %s in %.1f s (%s)", haveAll() ? "found" : "NOT found", util::now() - t0,
                  catalog ? "the item catalog" : "a memory search");
        if (!haveAll()) return util::notify("Police Siren: the game's siren parts weren't found");
        // The search waited frames: the car may be gone, or its parts changed. Read it again.
        if (!readCar(v, &in, &now)) return util::notify("Police Siren: the vehicle is gone");
    }
    int added = 0, had = 0;
    for (int i = 0; i < kCount; ++i) {
        bool has = false;
        for (const auto& f : now) has = has || f.hash == kParts[i];
        if (has) { ++had; continue; }
        if (!vmods::addPart(in, g_defs[i])) {
            util::log("siren: the game refused %08X after %d added", kParts[i], added);
            return util::notify(i18n::tr("Police Siren: the game refused a part (%d of 4 on)").c_str(), had + added);
        }
        ++added;
    }
    util::log("siren: %d part(s) added, %d already on", added, had);
    util::notify(added ? "Police siren added: the horn turns it on and off" : "This vehicle already has a siren: use the horn");
}
}  // namespace

bool supported() { return getGameVersion() == KASTCITY_GAME_BUILD; }

void add(const Vehicle& v) {
    if (!supported()) return util::notify("Police Siren: needs game build 1.0.2.1");
    if (g_busy) return util::notify("Police Siren: a moment, still adding");
    g_busy = true;
    if (!jobs::post("police siren", [v] { addTo(v); g_busy = false; })) g_busy = false;
}

#else  // the simulator, and builds that aren't MSVC: no game memory to read
bool supported() { return false; }
void add(const Vehicle&) { util::notify("Police Siren: needs game build 1.0.2.1"); }
#endif

}  // namespace siren

// === KastCity Unit: trackers ===
namespace vtrackers {
namespace {
#include "tracker_presets.inc"

constexpr uint64_t kRemovePart = 0xBAF45734DD937C4Eull;   // (vehicle, item): the game scripts take trackers off with it
constexpr uint32_t kSlot = 0x8C570222u;                    // joaat("tracker"): the slot, and a name the scripts pass too
// basic_tracker, integrated_tracker, advanced_tracker, military_tracker, and the fifth VISE lists (name unknown)
constexpr uint32_t kItems[] = {0x8BC8BE8Du, 0x3A402C7Eu, 0xBCD8A25Fu, 0x6CFDDD3Eu, 0x2147F71Cu};

bool isTrackerItem(uint32_t h) { return std::find(std::begin(kItems), std::end(kItems), h) != std::end(kItems); }
bool inSorted(const uint32_t* b, const uint32_t* e, uint32_t h) { return std::binary_search(b, e, h); }
bool trackerPreset(uint32_t p) { return inSorted(std::begin(kTrackerPresets), std::end(kTrackerPresets), p); }
bool cleanPreset(uint32_t p) { return inSorted(std::begin(kCleanPresets), std::end(kCleanPresets), p); }

struct Job {
    Vehicle v;
    bool fixed = false;     // a police / captured version: never change its preset
    bool loud = false;      // say how it went (Vehicle Modifications > Remove Tracker)
    std::string label;
    int step = 0;           // 0 look, 1 look after taking it off, 2 late look
    double at = 0;          // when the next step runs
    int removes = 0, swaps = 0, late = 0;
    bool sawInItems = false;  // the tracker showed in the car's mod items: gone from them after a removal counts as off
    bool told = false;        // loud: said once
};
std::vector<Job> g_jobs;
bool g_on = true;

std::string nameOf(const Vehicle& v) {  // the model name (joaat'd for kModelClean)
    const models::Model* m = models::find(models::VEHICLES, game::modelOf(v));
    return m ? m->name : util::fmt("0x%016llX", (unsigned long long)game::modelOf(v));
}
std::string prettyOf(const Vehicle& v) {
    const models::Model* m = models::find(models::VEHICLES, game::modelOf(v));
    return m ? models::vehicleName(*m) : i18n::tr("this vehicle");
}

void removeAll(const Vehicle& v, uint32_t seen) {
    if (!game::exists(v) || !game::nativeOk(kRemovePart)) return;
    if (seen && !isTrackerItem(seen) && seen != kSlot) vh::invoke<void>(kRemovePart, v, uint64_t(seen));  // what the slot held
    for (uint32_t item : kItems) vh::invoke<void>(kRemovePart, v, uint64_t(item));
    vh::invoke<void>(kRemovePart, v, uint64_t(kSlot));
}

// A tracker-free preset for this car: one of its own kit's (keeps its look closest), else any of its model's. Never
// one the game draws without a body (vpresets::bodyless) for a plain car.
uint32_t cleanFor(const Vehicle& v, uint32_t salt) {
    std::vector<uint32_t> c;
    for (uint32_t p : vpresets::possible(v)) if (cleanPreset(p) && !vpresets::bodyless(p)) c.push_back(p);
    if (c.empty()) {
        const uint32_t m = util::joaat(nameOf(v).c_str());
        for (const ModelPreset& mp : kModelClean) if (mp.model == m && !vpresets::bodyless(mp.preset)) c.push_back(mp.preset);
    }
    return c.empty() ? 0 : c[salt % c.size()];
}

bool kitMayTrack(const Vehicle& v) {
    for (uint32_t p : vpresets::possible(v)) if (trackerPreset(p)) return true;
    return false;
}

void finish(const Job& j, const char* how) {
    util::log("trackers: %s (%s): %s", j.label.c_str(), nameOf(j.v).c_str(), how);
}
}  // namespace

Look look(const Vehicle& v) {
    Look r;
    if (!game::exists(v)) return r;
    vmods::Info info;
    uint32_t item = 0;
    if (vmods::inspect(v, &info) && vmods::slot(info, kSlot, &item) && item != kSlot) {
        r.known = true;
        r.item = item;
    }
    if (!r.item)
        for (uint32_t i : vpresets::items(v))
            if (isTrackerItem(i)) { r.known = true; r.item = i; r.fromItems = true; break; }
    return r;
}

void watch(const Vehicle& v, bool fixedVersion, const std::string& label, bool loud) {
    if (!game::exists(v) || (!g_on && !loud)) return;
    g_jobs.erase(std::remove_if(g_jobs.begin(), g_jobs.end(), [&](const Job& j) { return j.v == v; }), g_jobs.end());
    Job j;
    j.v = v;
    j.fixed = fixedVersion;
    j.loud = loud;
    j.label = label.empty() ? prettyOf(v) : label;
    j.at = util::now() + (loud ? 0.0 : 0.1);  // a new car's parts are set up in its first frames
    g_jobs.push_back(j);
}

bool& enabled() { return g_on; }

void tick(double now) {
    for (size_t i = 0; i < g_jobs.size();) {
        Job& j = g_jobs[i];
        bool done = !game::exists(j.v);
        if (!done && now >= j.at) {
            Look l = look(j.v);
            if (l.fromItems) j.sawInItems = true;
            // Seen in its mod items before, and not there now after a removal: off (the slot reader may not work here).
            if (!l.known && j.sawInItems && j.step != 0) l.known = true;
            const bool tracked = l.item != 0;
            if (j.step == 0 || j.step == 2) {  // a look before anything was done, or a late look
                if (l.known && !tracked) {
                    if (j.step == 0 && j.loud && !j.told) util::notify("%s has no tracker", j.label.c_str());
                    j.told = true;
                    if (j.late < 2) {
                        j.at = now + (j.late++ ? 3.5 : 1.5);
                        j.step = 2;
                    } else {
                        finish(j, j.removes ? "tracker off, still off 5 s later" : "no tracker");
                        done = true;
                    }
                } else if (!l.known && j.step == 0 && !j.loud && !kitMayTrack(j.v)) {
                    // The slot can't be read, and no preset of its kit has a tracker: nothing to take off.
                    finish(j, "no preset of its kit has a tracker");
                    done = true;
                } else if (j.removes >= 4) {
                    finish(j, util::fmt("the game keeps putting tracker 0x%08X back", l.item).c_str());
                    done = true;
                } else {
                    if (tracked) util::log("trackers: %s: tracker 0x%08X fitted%s", j.label.c_str(), l.item, j.step == 2 ? " again" : "");
                    removeAll(j.v, l.item);
                    ++j.removes;
                    j.step = 1;
                    j.at = now + 0.25;
                }
            } else {  // step 1: after a removal (and maybe a preset change)
                if (l.known && !tracked) {
                    if (j.loud && !j.told) util::notify(j.swaps ? "Tracker removed from %s (now on a tracker-free preset)" : "Tracker removed from %s", j.label.c_str());
                    j.told = true;
                    util::log("trackers: %s: tracker off%s", j.label.c_str(), j.swaps ? " (tracker-free preset)" : "");
                    j.step = 2;   // late looks at +1.5 s and +5 s
                    j.late = 1;
                    j.at = now + 1.5;
                } else if (!j.fixed && j.swaps == 0 && (tracked || kitMayTrack(j.v))) {
                    // Still on, or no way to tell on a kit that has tracked presets: a tracker-free preset of its model.
                    const uint32_t p = cleanFor(j.v, uint32_t(j.v.a ^ (j.v.a >> 32)));
                    ++j.swaps;
                    if (p && vpresets::apply(j.v, p)) {
                        util::log("trackers: %s: %s, tracker-free preset 0x%08X put on", j.label.c_str(),
                                  tracked ? "the remove call left it on" : "the slot can't be read here", p);
                        removeAll(j.v, 0);
                        j.at = now + 0.25;
                    } else {
                        util::log("trackers: %s: every preset of %s has a tracker; only the remove call is left", j.label.c_str(), nameOf(j.v).c_str());
                        j.at = now;  // look again next frame
                    }
                } else if (tracked && j.removes < 3) {
                    removeAll(j.v, l.item);
                    ++j.removes;
                    j.at = now + 0.5;
                } else {
                    if (tracked) {
                        finish(j, util::fmt("tracker 0x%08X stays on after %d tries%s", l.item, j.removes,
                                            isTrackerItem(l.item) ? "" : " (not a known tracker item: the slot reader may be off)").c_str());
                        if (isTrackerItem(l.item) || j.loud) util::notify("Couldn't remove the tracker from %s (the game refused)", j.label.c_str());
                    } else {
                        finish(j, j.swaps ? "on a tracker-free preset (the slot can't be read to confirm)"
                                          : "remove call made (the slot can't be read to confirm)");
                        if (j.loud) util::notify("Remove Tracker done on %s (this game build can't confirm it)", j.label.c_str());
                    }
                    done = true;
                }
            }
        }
        if (done) g_jobs.erase(g_jobs.begin() + long(i));
        else ++i;
    }
}

std::string status(const Vehicle& v) {
    if (!game::exists(v)) return std::string();
    const Look l = look(v);
    if (!l.known) return "?";
    return l.item ? "Fitted" : "None";
}

bool presetHasTracker(uint32_t preset) { return trackerPreset(preset); }

}  // namespace vtrackers

// === KastCity Unit: vehpresets ===
namespace vpresets {
namespace {
constexpr uint64_t kPossible = 0xC16C62D9131B10A7ull;
constexpr uint64_t kApply = 0x6641A3E95C5A9BCFull;
constexpr uint64_t kItemsOn = 0xA94B764BC661FD57ull;
constexpr uint32_t kBodyless[] = {0x526BC3A0u, 0x6459677Bu, 0x691E2C3Bu};  // sorted (binary search)
// What each of them must keep: the parts of the model's plain kit that its police kit doesn't have at all (each kit's
// item list in vehicleinfo.zmt, research/vehicles/NOTES.md). Everything else the preset takes off (the plain livery
// and trim: D7D5E0F2 C4DEF766 4C36BF72 on a Stockade) is meant to go, and putting it back gave a Gruppe Sechs van.
// Stockade: its plain kit DE7B4163 has 11 items the police kit 9E5792E8 lacks; a spawned Stockade carries D4F4F125,
// the body. Tempesta: of the four parts that brought its body back in game, 5CB36189 and F4594156 are plain-kit
// parts (the police kit BADBDC96 has 7 items, none of them); EBB4160E and 0F25DCF9 aren't kit parts.
struct Keep { uint32_t preset; uint32_t items[11]; };
constexpr Keep kKeep[] = {
    {0x526BC3A0u, {0xD4F4F125u, 0x88201601u, 0xF4E59FE4u, 0x44FD5428u, 0x41158B4Cu, 0x720D918Du, 0xF53E76ADu, 0xBE101AADu,
                   0xE2FFD230u, 0x004DED54u, 0x7633AF9Du}},
    {0x6459677Bu, {0xD4F4F125u, 0x88201601u, 0xF4E59FE4u, 0x44FD5428u, 0x41158B4Cu, 0x720D918Du, 0xF53E76ADu, 0xBE101AADu,
                   0xE2FFD230u, 0x004DED54u, 0x7633AF9Du}},
    {0x691E2C3Bu, {0x5CB36189u, 0xF4594156u}},
};
bool keeps(uint32_t preset, uint32_t item) {
    for (const Keep& k : kKeep)
        if (k.preset == preset)
            for (uint32_t i : k.items) if (i && i == item) return true;
    return false;
}

bool readablePtr(uint64_t p, size_t n) {
    if (p < 0x10000 || p + n < p) return false;
#ifdef _WIN32
    MEMORY_BASIC_INFORMATION mi;
    for (uint64_t q = p & ~0xFFFull; q < p + n; q += 0x1000)
        if (!VirtualQuery(reinterpret_cast<void*>(q), &mi, sizeof(mi)) || mi.State != MEM_COMMIT ||
            (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(mi.Protect & 0xEE))
            return false;
#endif
    return true;
}

// The game's managed array of 32-bit hashes (seen in game: 4-byte elements from +0x28, the count at +0x10).
std::vector<uint32_t> readHashes(uint64_t arr) {
    std::vector<uint32_t> out;
    if (!readablePtr(arr, 0x28)) return out;
    const uint64_t count = reinterpret_cast<const uint64_t*>(arr)[2];
    if (count == 0 || count > 1024 || !readablePtr(arr + 0x28, size_t(count) * 4)) return out;
    const uint32_t* d = reinterpret_cast<const uint32_t*>(arr + 0x28);
    for (uint64_t i = 0; i < count; ++i)
        if (d[i]) out.push_back(d[i]);
    return out;
}

std::vector<uint32_t> arrayCall(uint64_t native, const Vehicle& v) {
    if (!game::exists(v) || !game::nativeOk(native)) return {};
    alignas(16) uint64_t buf[8] = {};
    vh::invoke<void>(native, v, reinterpret_cast<Any>(buf));
    return readHashes(buf[0]);
}

bool sameSet(std::vector<uint32_t> a, std::vector<uint32_t> b) {
    std::sort(a.begin(), a.end());
    std::sort(b.begin(), b.end());
    return a == b;
}
}  // namespace

bool supported() { return game::nativeOk(kPossible) && game::nativeOk(kApply); }

bool bodyless(uint32_t preset) { return std::binary_search(std::begin(kBodyless), std::end(kBodyless), preset); }

std::vector<uint32_t> possible(const Vehicle& v) { return arrayCall(kPossible, v); }

std::vector<uint32_t> items(const Vehicle& v) { return arrayCall(kItemsOn, v); }

bool apply(const Vehicle& v, uint32_t preset) {
    if (!game::exists(v) || !preset || !game::nativeOk(kApply)) return false;
    vh::invoke<void>(kApply, v, uint64_t(preset));
    return true;
}

bool applyKeepingBody(const Vehicle& v, uint32_t preset) {
    if (!bodyless(preset)) return apply(v, preset);
    // The game's own list (vmods::parts) holds every item of the car, paint and livery included (a Stockade has ~110).
    // Only the parts in kKeep go back (the body): put back more and the plain livery returns (a Gruppe Sechs van).
    vmods::Info in;
    std::vector<vmods::Part> before, now;
    const std::vector<uint32_t> modsBefore = items(v);
    const bool readable = vmods::inspect(v, &in) && vmods::parts(in, &before) && !before.empty();
    if (!apply(v, preset)) return false;
    if (!readable) {
        util::log("presets: 0x%08X applied; this build can't read the car's parts, so its body can't be put back", preset);
        return true;
    }
    auto has = [](const std::vector<vmods::Part>& l, uint32_t h) {
        for (const vmods::Part& p : l) if (p.hash == h) return true;
        return false;
    };
    auto list = [](const std::vector<uint32_t>& l) {
        std::string s;
        for (uint32_t h : l) s += util::fmt(" %08X", h);
        return s.empty() ? std::string(" none") : s;
    };
    // The game swaps the parts over the next frames: wait until the list changes (at most ~1 s).
    bool changed = false;
    for (int f = 0; f < 30 && game::exists(v); ++f) {
        WAIT(0);
        if (!vmods::inspect(v, &in) || !vmods::parts(in, &now)) continue;
        for (const vmods::Part& p : before) changed = changed || !has(now, p.hash);
        for (const vmods::Part& p : now) changed = changed || !has(before, p.hash);
        if (changed) break;
    }
    if (!changed) {
        util::log("presets: 0x%08X: the parts didn't change (%zu), nothing to put back", preset, before.size());
        return true;
    }
    std::vector<uint32_t> back;
    for (const vmods::Part& p : before)
        if (!has(now, p.hash) && keeps(preset, p.hash) && vmods::addPart(in, p.def))
            back.push_back(p.hash);
    for (int f = 0; f < 5 && game::exists(v); ++f) WAIT(0);
    util::log("presets: 0x%08X keeps the body: mod items before%s | put back%s | now%s (%zu -> %zu items in all)", preset,
              list(modsBefore).c_str(), list(back).c_str(), list(items(v)).c_str(), before.size(), now.size());
    return true;
}

uint32_t kitOf(const Vehicle& v) {
    vmods::Info info;
    return vmods::inspect(v, &info) ? vmods::kit(info) : 0;
}

uint32_t matchParts(const Vehicle& v, const std::vector<uint32_t>& candidates, const std::vector<uint32_t>& parts) {
    for (uint32_t p : candidates) {
        if (!apply(v, p)) continue;
        if (sameSet(items(v), parts)) return p;
    }
    return 0;
}

// "name=Police Lowline;preset=0x..;presets=0x..,0x..;items=0x..,0x.." (vehicles.txt's 4th column) and back.
std::string encode(const Setup& s) {
    std::string out;
    auto sep = [&] { if (!out.empty()) out += ";"; };
    auto list = [&](const char* key, const std::vector<uint32_t>& v) {
        if (v.empty()) return;
        sep();
        out += key;
        for (size_t i = 0; i < v.size(); ++i) out += util::fmt(i ? ",0x%08X" : "0x%08X", v[i]);
    };
    if (!s.name.empty()) {
        std::string n = s.name;
        for (char& c : n) if (c == ';' || c == '|' || c == '=') c = ' ';
        out += "name=" + util::trim(n);
    }
    if (s.preset) { sep(); out += util::fmt("preset=0x%08X", s.preset); }
    list("presets=", s.presets);
    list("items=", s.items);
    return out;
}

Setup decode(const std::string& text) {
    Setup s;
    auto list = [](const std::string& val, std::vector<uint32_t>* v) {
        for (const std::string& it : util::split(val, ','))
            if (uint32_t h = uint32_t(strtoull(util::trim(it).c_str(), nullptr, 0))) v->push_back(h);
    };
    for (const std::string& part : util::split(text, ';')) {
        const std::string p = util::trim(part);
        const size_t eq = p.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = util::lower(util::trim(p.substr(0, eq))), val = util::trim(p.substr(eq + 1));
        if (k == "preset") s.preset = uint32_t(strtoull(val.c_str(), nullptr, 0));
        else if (k == "name") s.name = val;
        else if (k == "presets") list(val, &s.presets);
        else if (k == "items") list(val, &s.items);
    }
    return s;
}
}  // namespace vpresets

// === KastCity Unit: vehcustom ===
namespace vcustom {
namespace {
constexpr uint64_t kGetSlot = 0x5F92584040AFFA8Bull;
constexpr uint64_t kFit = 0xF8D9720AB9633C40ull;
constexpr uint64_t kRemove = 0xBAF45734DD937C4Eull;
constexpr uint64_t kHasNitrous = 0xCAC43A3DF62352DDull;
constexpr uint64_t kNitrousActive = 0x6A3A984C13B3B0E7ull;
constexpr uint64_t kSetNitrousLevel = 0xF8608BD96BB7A1E7ull;
constexpr uint64_t kNitrousCapacity = 0x20040CD6E8318D64ull;

constexpr uint32_t kSlotBoost = 0xCF237743u;
constexpr uint32_t kNitrousBasic = 0x587B20F4u;
constexpr uint32_t kSlotPrimary = 0xFDB508CBu;
constexpr uint32_t kSlotSecondary = 0x96853611u;
constexpr uint32_t kSlotSecondaryAlt = 0x32A87BF6u;
constexpr uint32_t kSlotThird = 0x5A3D8325u;
constexpr uint32_t kPaintSlots[] = {kSlotPrimary, kSlotSecondary, kSlotThird, kSlotSecondaryAlt};

struct Preset { const char* name; int r, g, b; };
constexpr Preset kPresets[] = {
    {"Crimson Red", 200, 20, 20},   {"Blaze Orange", 245, 100, 15}, {"Race Yellow", 245, 205, 25},
    {"Lime Green", 110, 225, 40},   {"Racing Green", 15, 95, 40},   {"Electric Cyan", 25, 205, 235},
    {"Ultra Blue", 20, 75, 225},    {"Royal Purple", 125, 35, 200}, {"Hot Pink", 245, 55, 155},
    {"Pure White", 240, 240, 240},  {"Metallic Silver", 165, 170, 178}, {"Graphite", 48, 52, 58},
    {"Midnight Black", 12, 12, 14},
};

int g_rgb[6] = {200, 20, 20, 12, 12, 14};  // primary R G B, secondary R G B
int g_preset = 0;
bool g_live = true;
bool g_unlimited = false;

// The car's own paint, the first time KastCity changes it (one car at a time: the last one painted).
struct Original { Vehicle v; uint32_t items[4] = {}; bool known[4] = {}; };
Original g_original;

// A fit to check a moment later: it should show in its slot.
struct Check { Vehicle v; uint32_t slot = 0, item = 0; double at = 0; const char* what = ""; };
Check g_check;
bool g_saidNoTake = false;

// Unlimited Nitrous: what KastCity gave the car it holds full, to take back when it stops.
Vehicle g_nitroCar;
bool g_nitroFitted = false;     // KastCity fitted the part (the car had none)
bool g_nitroOverridden = false; // KastCity gave it a capacity of its own
double g_nitroFitAt = 0, g_nextNitro = 0;

bool natives() { return game::nativeOk(kGetSlot) && game::nativeOk(kFit) && game::nativeOk(kRemove); }
bool nitrousNatives() { return game::nativeOk(kHasNitrous) && game::nativeOk(kSetNitrousLevel); }

// The item in a slot: the game's own reader first (vmods), else the native. Its result cell keeps the argument when it
// can't answer (research session 3): that's "unknown", not an item. -1: unknown.
int64_t readSlot(const Vehicle& v, uint32_t slot) {
    vmods::Info in;
    uint32_t item = 0;
    if (vmods::inspect(Entity(v), &in) && vmods::slot(in, slot, &item)) return item;
    if (!game::nativeOk(kGetSlot)) return -1;
    const uint32_t r = vh::invoke<uint32_t>(kGetSlot, v, uint64_t(slot));
    return r == slot ? -1 : int64_t(r);
}
void fit(const Vehicle& v, uint32_t item) { vh::invoke<void>(kFit, v, uint64_t(item), uint64_t(0)); }
void remove(const Vehicle& v, uint32_t item) { vh::invoke<void>(kRemove, v, uint64_t(item)); }

// Puts item in slot the way the mod shop does: what's there off first, then the new one on; then checks it.
void put(const Vehicle& v, uint32_t slot, uint32_t item, const char* what) {
    const int64_t cur = readSlot(v, slot);
    if (cur == int64_t(item)) return;
    if (cur > 0) remove(v, uint32_t(cur));
    fit(v, item);
    g_check = {v, slot, item, util::now() + 0.4, what};
}

Vehicle inVehicle() {
    const Vehicle v = game::vehicle();
    if (!game::exists(v)) {
        util::notify("Get in a vehicle first");
        return Vehicle{};
    }
    if (!natives()) {
        util::notify("This game build doesn't have the mod item natives");
        return Vehicle{};
    }
    return v;
}

void remember(const Vehicle& v) {
    if (g_original.v == v) return;
    g_original = Original{};
    g_original.v = v;
    for (size_t i = 0; i < std::size(kPaintSlots); ++i) {
        const int64_t it = readSlot(v, kPaintSlots[i]);
        g_original.known[i] = it >= 0;
        g_original.items[i] = it > 0 ? uint32_t(it) : 0;
    }
}

// The nearest paint for a slot, the secondary falling back to the other secondary slot.
const vmods::PaintItem* paintFor(uint32_t slot, int r, int g, int b) {
    const vmods::PaintItem* p = vmods::nearestPaint(slot, r, g, b);
    if (!p && slot == kSlotSecondary) p = vmods::nearestPaint(kSlotSecondaryAlt, r, g, b);
    return p;
}

bool paintSlot(const Vehicle& v, bool primary, const char* what) {
    const int* c = g_rgb + (primary ? 0 : 3);
    const vmods::PaintItem* p = paintFor(primary ? kSlotPrimary : kSlotSecondary, c[0], c[1], c[2]);
    if (!p) return false;
    remember(v);
    put(v, p->slot, p->item, what);
    util::log("vehicle mods: %s %d,%d,%d -> item %08X in %08X (%u,%u,%u)", what, c[0], c[1], c[2], p->item, p->slot, p->r, p->g, p->b);
    return true;
}

void paint(bool primary, bool secondary, bool loud) {
    const Vehicle v = inVehicle();
    if (!v.valid()) return;
    if (vmods::paints().empty()) return util::notify("The game's paint catalog can't be read on this build (see the log)");
    const bool a = primary && paintSlot(v, true, "primary");
    const bool b = secondary && paintSlot(v, false, "secondary");
    if (!loud) return;
    if (a && b) util::notify("Paint on");
    else if (a || b) util::notify(primary && secondary ? "Paint on (no matching paint for the other colour)" : "Paint on");
    else util::notify("No paint in the game's catalog for that slot");
}

void live(bool primary) {
    if (g_live && game::exists(game::vehicle())) paint(primary, !primary, false);
}

std::string nitrousState() {
    const Vehicle v = game::vehicle();
    if (!game::exists(v)) return std::string();
    if (!nitrousNatives()) return std::string("?");
    if (game::nativeOk(kNitrousActive) && vh::invoke<bool>(kNitrousActive, v)) return i18n::tr("Firing");
    return i18n::tr(vh::invoke<bool>(kHasNitrous, v) ? "Fitted" : "None");
}

// Takes back what Unlimited Nitrous gave a car.
void releaseNitro() {
    if (g_nitroCar.valid() && game::exists(g_nitroCar)) {
        if (g_nitroOverridden && game::nativeOk(kNitrousCapacity)) vh::invoke<void>(kNitrousCapacity, g_nitroCar, 0.0f);
        if (g_nitroFitted && natives() && readSlot(g_nitroCar, kSlotBoost) == int64_t(kNitrousBasic)) remove(g_nitroCar, kNitrousBasic);
    }
    g_nitroCar = Vehicle{};
    g_nitroFitted = g_nitroOverridden = false;
}

void tickNitro(double now) {
    if (!g_unlimited) {
        if (g_nitroCar.valid()) releaseNitro();
        return;
    }
    if (now < g_nextNitro || !nitrousNatives()) return;
    g_nextNitro = now + 0.25;
    const Vehicle v = game::vehicle();
    if (v != g_nitroCar) {
        releaseNitro();
        if (!game::exists(v)) return;
        g_nitroCar = v;
        g_nitroFitAt = 0;
    }
    if (!vh::invoke<bool>(kHasNitrous, v)) {
        if (!g_nitroFitted && !g_nitroOverridden && natives() && readSlot(v, kSlotBoost) <= 0) {
            fit(v, kNitrousBasic);  // the shop's part: the game's own nitrous, with its sound and its bar
            g_nitroFitted = true;
            g_nitroFitAt = now;
            util::log("vehicle mods: Unlimited Nitrous: fitted nitrous to a car that had none");
            return;
        }
        if (!g_nitroOverridden && game::nativeOk(kNitrousCapacity) && (!g_nitroFitted || now - g_nitroFitAt > 1.0)) {
            vh::invoke<void>(kNitrousCapacity, v, 100.0f);  // the part didn't take: a capacity of its own
            g_nitroOverridden = true;
            util::log("vehicle mods: Unlimited Nitrous: no nitrous part took: gave the car a capacity of its own");
        }
    }
    vh::invoke<void>(kSetNitrousLevel, v, 1.0f);
}
}  // namespace

// Built once, linked from Vehicle.
int buildMenu(const std::function<void(ui::Menu&)>& afterPaint) {
    static int s_id = -1;
    if (s_id >= 0) return s_id;
    // keep their remembered values under vehicle_mods), the game's presets and the tracker (afterPaint: vehicles.cpp),
    // nitrous and parts.
    const int id = s_id = ui::create("Vehicle Modifications", "vehicle_mods");
    const int paintM = ui::create("Paint", "vehicle_paint");
    ui::get(paintM).rememberAs = "vehicle_mods";
    std::vector<std::string> presets;
    for (const Preset& p : kPresets) presets.emplace_back(p.name);
    ui::get(paintM)
        .list("Paint Colour", &g_preset, presets,
              "Paints your vehicle with the game's closest paint to this color, at once. Also sets the Primary "
              "sliders.", [] {
            const Preset& p = kPresets[size_t(g_preset) % std::size(kPresets)];
            g_rgb[0] = p.r, g_rgb[1] = p.g, g_rgb[2] = p.b;
            paint(true, false, false);
        })
        .quietRestore()  // the colours come back, but nothing is painted by itself at a start (Remember Options)
        .toggle("Live Paint", &g_live, "On: color changes below go on the car at once. Off: pick colors, then Apply "
                "Paint.")
        .integer("Primary Red", &g_rgb[0], 0, 255, 5, "%d", "The primary colour's red.", [] { live(true); })
        .quietRestore()
        .integer("Primary Green", &g_rgb[1], 0, 255, 5, "%d", "The primary colour's green.", [] { live(true); })
        .quietRestore()
        .integer("Primary Blue", &g_rgb[2], 0, 255, 5, "%d", "The primary colour's blue.", [] { live(true); })
        .quietRestore()
        .integer("Secondary Red", &g_rgb[3], 0, 255, 5, "%d", "The secondary colour's red.", [] { live(false); })
        .quietRestore()
        .integer("Secondary Green", &g_rgb[4], 0, 255, 5, "%d", "The secondary colour's green.", [] { live(false); })
        .quietRestore()
        .integer("Secondary Blue", &g_rgb[5], 0, 255, 5, "%d", "The secondary colour's blue.", [] { live(false); })
        .quietRestore()
        .action("Apply Paint", "Puts both colors on your vehicle, each matched to the closest of the game's ~4,000 "
                "paints, as the mod shop would.", [] { paint(true, true, true); })
        .action("Secondary Same As Primary", "Copies the primary colour to the secondary, and paints it.", [] {
            g_rgb[3] = g_rgb[0], g_rgb[4] = g_rgb[1], g_rgb[5] = g_rgb[2];
            paint(false, true, true);
        })
        .action("Restore Original Paint", "Puts back the paint your last painted vehicle had before KastCity changed "
                "it.", [] {
            const Vehicle v = inVehicle();
            if (!v.valid()) return;
            if (g_original.v != v) return util::notify("KastCity hasn't painted this vehicle");
            for (size_t i = 0; i < std::size(kPaintSlots); ++i) {
                if (!g_original.known[i]) continue;
                const int64_t cur = readSlot(v, kPaintSlots[i]);
                if (cur == int64_t(g_original.items[i])) continue;
                if (cur > 0) remove(v, uint32_t(cur));
                if (g_original.items[i]) fit(v, g_original.items[i]);
            }
            util::notify("Original paint back on");
        })
        .info("Paint Catalog", "The game's own paints KastCity can match a colour to (read once from the game, 1.0.2.1 only).",
              [] {
            const size_t n = vmods::paints().size();
            return n ? util::fmt(i18n::tr("%zu paints").c_str(), n) : i18n::tr("not readable");
        });
    ui::get(id).link("Paint", paintM, "Custom primary and secondary paint in any color, live as you change it. 13 "
                     "presets and Restore Original Paint.");
    if (afterPaint) afterPaint(ui::get(id));
    ui::get(id)
        .action("Nitrous", "Fits or removes basic nitrous on your vehicle. Fire it while accelerating: L3 on a pad, "
                "the horn key on keyboard.", [] {
            const Vehicle v = inVehicle();
            if (!v.valid()) return;
            const int64_t cur = readSlot(v, kSlotBoost);
            if (cur > 0) {
                remove(v, uint32_t(cur));
                if (g_nitroCar == v) g_nitroFitted = false;  // yours now: Unlimited doesn't take it again
                util::notify("Nitrous off");
            } else {
                put(v, kSlotBoost, kNitrousBasic, "nitrous");
                if (g_nitroCar == v) g_nitroFitted = false;
                util::notify("Nitrous fitted");
            }
        })
        .val(nitrousState)
        .toggle("Unlimited Nitrous", &g_unlimited, "Keeps your vehicle's nitrous full in any vehicle you get into. "
                "Cars without nitrous get it while this is on.",
                [] {
            if (g_unlimited && !nitrousNatives()) {
                g_unlimited = false;
                util::notify("Unlimited Nitrous needs natives this game build doesn't have");
            }
        })
        .exp()
        .action("Refill Nitrous", "Fills the nitrous of the vehicle you're in once.", [] {
            const Vehicle v = game::vehicle();
            if (!game::exists(v)) return util::notify("Get in a vehicle first");
            if (!nitrousNatives()) return util::notify("Refill needs natives this game build doesn't have");
            if (!vh::invoke<bool>(kHasNitrous, v)) return util::notify("This vehicle has no nitrous: fit it first");
            vh::invoke<void>(kSetNitrousLevel, v, 1.0f);
            util::notify("Nitrous refilled");
        })
        .exp();
    return id;
}

void tick(double now) {
    if (g_check.at && now >= g_check.at) {
        const Check c = g_check;
        g_check = Check{};
        if (game::exists(c.v)) {
            const int64_t got = readSlot(c.v, c.slot);
            if (got >= 0 && got != int64_t(c.item)) {
                util::log("vehicle mods: %s: item %08X didn't show in slot %08X (it holds %08llX): this vehicle may have "
                          "no mod component", c.what, c.item, c.slot, (unsigned long long)got);
                if (!g_saidNoTake) {
                    g_saidNoTake = true;
                    util::notify("The game didn't take the %s on this vehicle (some vehicles can't be modded)", i18n::tr(c.what).c_str());
                }
            }
        }
    }
    tickNitro(now);
}

}  // namespace vcustom

// === KastCity Unit: vehsaved ===
namespace vsaved {
namespace {
constexpr int kStartSlots = 10, kMaxSlots = 200;
constexpr const char* kHeader =
    "# KastCity saved vehicles (Vehicle > Saved Vehicles): slot.N = name|model|key|kit|preset|dirt|slot:part,...|part,...\n"
    "# Hashes in hex. An empty slot is slot:0. count = how many slots the page shows (10 to 200).\n";

std::wstring path() { return util::dataDir() + L"vehicles_saved.ini"; }

struct Saved {
    std::string name, model;
    uint64_t key = 0;
    uint32_t kit = 0, preset = 0;
    float dirt = -1.f;
    std::vector<std::pair<uint32_t, uint32_t>> slots;  // slot, part (0: empty)
    std::vector<uint32_t> parts;                       // every part fitted
    bool empty() const { return !key; }
};

int g_count = 0;
int slots() {
    if (!g_count) {
        util::Ini ini;
        ini.load(path());
        g_count = std::max(kStartSlots, std::min(kMaxSlots, ini.geti("count", kStartSlots)));
    }
    return g_count;
}

std::string clean(std::string s) {
    for (char& c : s) if (c == '|' || c == '\r' || c == '\n') c = ' ';
    return util::trim(s);
}

std::string encode(const Saved& s) {
    std::string sl, pa;
    for (const auto& kv : s.slots) sl += util::fmt(sl.empty() ? "%X:%X" : ",%X:%X", kv.first, kv.second);
    for (uint32_t p : s.parts) pa += util::fmt(pa.empty() ? "%X" : ",%X", p);
    return util::fmt("%s|%s|%016llX|%08X|%08X|%.2f|", clean(s.name).c_str(), s.model.c_str(), (unsigned long long)s.key, s.kit,
                     s.preset, s.dirt) + sl + "|" + pa;
}

Saved decode(const std::string& line) {
    Saved s;
    const std::vector<std::string> f = util::split(line, '|');
    if (f.size() < 3) return s;
    s.name = util::trim(f[0]);
    s.model = util::trim(f[1]);
    s.key = strtoull(util::trim(f[2]).c_str(), nullptr, 16);
    if (f.size() > 3) s.kit = uint32_t(strtoul(f[3].c_str(), nullptr, 16));
    if (f.size() > 4) s.preset = uint32_t(strtoul(f[4].c_str(), nullptr, 16));
    if (f.size() > 5) s.dirt = float(atof(f[5].c_str()));
    if (f.size() > 6)
        for (const std::string& kv : util::split(f[6], ',')) {
            const size_t c = kv.find(':');
            if (c == std::string::npos) continue;
            const uint32_t slot = uint32_t(strtoul(kv.substr(0, c).c_str(), nullptr, 16));
            if (slot) s.slots.emplace_back(slot, uint32_t(strtoul(kv.substr(c + 1).c_str(), nullptr, 16)));
        }
    if (f.size() > 7)
        for (const std::string& h : util::split(f[7], ','))
            if (const uint32_t p = uint32_t(strtoul(h.c_str(), nullptr, 16))) s.parts.push_back(p);
    return s;
}

Saved read(int slot) {
    util::Ini ini;
    ini.load(path());
    const std::string v = ini.get(util::fmt("slot.%d", slot));
    return v.empty() ? Saved{} : decode(v);
}

int g_used = -1;  // slots in use, read again after a write (the Vehicle page shows it every frame)
int used() {
    if (g_used >= 0) return g_used;
    util::Ini ini;
    ini.load(path());
    int n = 0;
    for (int i = 1, most = slots(); i <= most; ++i) n += ini.get(util::fmt("slot.%d", i)).empty() ? 0 : 1;
    return g_used = n;
}

// What the vehicle you're in is, every part of it.
bool capture(const Vehicle& v, Saved* out, std::string* why) {
    *out = Saved{};
    out->key = game::modelOf(v);
    const models::Model* m = models::find(models::VEHICLES, out->key);
    out->model = m ? m->name : util::fmt("0x%016llX", (unsigned long long)out->key);
    out->name = m ? models::vehicleName(*m) : out->model;
    out->preset = vehicles::presetOf(v);
    out->dirt = -1.f;  // no dirt getter in this build: the dirt slot (if the car has one) is saved with the others
    vmods::Info in;
    std::vector<uint32_t> list;
    const bool fromGame = vmods::inspect(Entity(v), &in) && in.ecs && vmods::slotList(in, &list) && !list.empty();
    if (fromGame) out->kit = vmods::kit(in);
    if (!fromGame) list = vshop::knownSlots();
    for (uint32_t s : list) {
        const int64_t item = vshop::readSlot(v, s);
        if (item < 0) continue;            // unknown: not kept
        if (item == 0 && !fromGame) continue;  // off the game's list, an empty slot may not be a slot of this car at all
        out->slots.emplace_back(s, uint32_t(item));
    }
    std::vector<vmods::Part> parts;
    if (vmods::inspect(Entity(v), &in) && vmods::parts(in, &parts))
        for (const vmods::Part& p : parts) out->parts.push_back(p.hash);
    if (out->slots.empty() && out->parts.empty() && !out->preset) {
        *why = i18n::tr("its parts can't be read on this game build: only the model is saved");
    }
    util::log("saved vehicles: %s (%s): kit %08X, preset %08X, %zu slots (%s), %zu parts, dirt %.2f", out->name.c_str(),
              out->model.c_str(), out->kit, out->preset, out->slots.size(), fromGame ? "the game's list" : "every known slot",
              out->parts.size(), out->dirt);
    return true;
}

bool write(int slot, const Saved& s) {
    util::Ini ini;
    ini.load(path());
    ini.set(util::fmt("slot.%d", slot), s.empty() ? std::string() : encode(s));
    if (ini.geti("count", 0) != slots()) ini.seti("count", slots());
    g_used = -1;
    return ini.save(path(), kHeader);
}

void saveInto(int slot, bool askName) {
    const Vehicle v = game::vehicle();
    if (!game::exists(v)) return util::notify("Get in the vehicle you want to save first");
    if (slot <= 0) {
        for (int i = 1, most = slots(); i <= most && slot <= 0; ++i)
            if (read(i).empty()) slot = i;
        if (slot <= 0) return util::notify("All %d slots are full: replace one, delete one, or Add More Slots", slots());
    }
    Saved s;
    std::string why;
    capture(v, &s, &why);
    auto finish = [slot, why](Saved s) {
        if (!write(slot, s)) return util::notify("Couldn't write vehicles_saved.ini");
        if (!why.empty()) util::notify("Saved %s in slot %d (%s)", s.name.c_str(), slot, why.c_str());
        else util::notify(i18n::tr("Saved %s in slot %d: %zu parts, 1:1").c_str(), s.name.c_str(), slot, s.parts.size());
        ui::refresh();
    };
    if (!askName) return finish(s);
    ui::textInput(i18n::tr("Name it:"), s.name, [s, finish](const std::string& typed) {
        Saved c = s;
        if (!util::trim(typed).empty()) c.name = util::trim(typed);
        finish(c);
    });
}

// Puts a saved vehicle's version and parts on a car of its model. Worker fiber: waits frames between the steps.
void restore(const Vehicle& v, const Saved& s) {
    if (!game::exists(v)) return;
    for (int i = 0; i < 3 && game::exists(v); ++i) WAIT(0);
    // 1. The kit: its preset, else the first preset of the saved kit, when the car isn't on that kit already.
    vmods::Info in;
    uint32_t kitNow = vmods::inspect(Entity(v), &in) ? vmods::kit(in) : 0;
    uint32_t preset = s.preset;
    if (!preset && s.kit && kitNow && kitNow != s.kit)
        for (const vshop::Kit& k : vshop::kitsOf(s.model))
            if (k.kit == s.kit && !k.presets.empty()) preset = k.presets.front();
    if (preset && vpresets::supported()) {
        vpresets::applyKeepingBody(v, preset);
        for (int i = 0; i < 5 && game::exists(v); ++i) WAIT(0);
        vshop::forgetCar();
    }
    if (!game::exists(v)) return;
    // 2. Every slot as it was (the checks count them: vshop::tick).
    vshop::beginBatch(s.name);
    for (const auto& kv : s.slots)
        if (vshop::readSlot(v, kv.first) != int64_t(kv.second)) vshop::fit(v, kv.first, kv.second, false);
    vshop::endBatch();
    // 3. Parts outside the slots (a police light bar): the game's add.
    std::vector<vmods::Part> now;
    int loose = 0;
    if (vmods::inspect(Entity(v), &in) && vmods::parts(in, &now)) {
        std::vector<uint32_t> missing;
        for (uint32_t p : s.parts) {
            bool on = false;
            for (const vmods::Part& q : now) on = on || q.hash == p;
            for (const auto& kv : s.slots) on = on || kv.second == p;  // a slot's part: step 2 has it
            if (!on) missing.push_back(p);
        }
        if (!missing.empty()) {
            std::vector<uint64_t> defs(missing.size());
            vmods::findItems(missing.data(), int(missing.size()), defs.data());
            for (uint64_t d : defs) loose += d && vmods::addPart(in, d) ? 1 : 0;
        }
    }
    if (s.dirt >= 0.f) VEHICLE::SET_VEHICLE_DIRT_LEVEL(v, s.dirt);
    util::log("saved vehicles: %s back: preset %08X (kit was %08X, saved %08X), %zu slots, %d loose parts added", s.name.c_str(),
              preset, kitNow, s.kit, s.slots.size(), loose);
}

void spawnSlot(int slot) {
    const Saved s = read(slot);
    if (s.empty()) return util::notify("Slot %d is empty", slot);
    // Always a version (a name at least): No Trackers then keeps its look and never swaps in a tracker-free preset.
    vehicles::spawnWith(s.key, s.name, vpresets::encode([&] { vpresets::Setup x; x.name = s.name; x.preset = s.preset; return x; }()),
                        [s](const Vehicle& v) {
                            Saved c = s;
                            c.preset = 0;  // the Spawner put it on already
                            restore(v, c);
                        });
}

void putOnCurrent(int slot) {
    const Saved s = read(slot);
    if (s.empty()) return util::notify("Slot %d is empty", slot);
    const Vehicle v = game::vehicle();
    if (!game::exists(v)) return util::notify("Get in a vehicle first");
    if (game::modelOf(v) != s.key) return util::notify("%s is another model: spawn it instead", s.name.c_str());
    jobs::post(i18n::tr("Putting a saved vehicle's parts on").c_str(), [v, s] { restore(v, s); });
}

std::string describe(const Saved& s) {
    return util::fmt(i18n::tr("%s: %zu slots and %zu parts saved 1:1. Select to spawn it; Right: put it on the vehicle you're in "
                              "(same model).").c_str(), s.model.c_str(), s.slots.size(), s.parts.size());
}

int g_page = -1, g_saveAs = -1, g_rename = -1, g_delete = -1;

void buildPage(ui::Menu& m) {
    m.action("Save Current Vehicle", util::fmt(i18n::tr("Saves the vehicle you're in exactly as it is (paint, parts, "
             "wheels...) in the first free slot of %d. You name it.").c_str(), slots()),
             [] { saveInto(0, true); });
    m.link("Save Current As...", g_saveAs, "Saves the vehicle you're in into a slot you pick, replacing what's there.");
    util::Ini ini;
    ini.load(path());
    int n = 0;
    for (int i = 1, most = slots(); i <= most; ++i) {
        const std::string v = ini.get(util::fmt("slot.%d", i));
        if (v.empty()) continue;
        ++n;
        const Saved s = decode(v);
        m.action(util::fmt("%d. %s", i, s.name.c_str()), describe(s), [i] { spawnSlot(i); })
            .right([i] { putOnCurrent(i); }, "Put On This Vehicle");
    }
    if (!n) m.info("No Saved Vehicles", "Sit in a vehicle and press Save Current Vehicle: everything on it is saved 1:1.");
    m.link("Rename a Slot...", g_rename, "Gives a saved vehicle a new name.")
        .link("Delete a Slot...", g_delete, "Empties a slot.")
        .info("Slots Used", "Saved vehicles are kept between game sessions (KastCity\\vehicles_saved.ini).",
              [n] { return util::fmt("%d / %d", n, slots()); });
    if (slots() < kMaxSlots)
        m.action("Add More Slots", util::fmt(i18n::tr("10 more Saved Vehicle slots (%d now, up to %d).").c_str(), slots(), kMaxSlots), [] {
            util::Ini ini;
            ini.load(path());
            g_count = std::min(kMaxSlots, slots() + 10);
            ini.seti("count", g_count);
            ini.save(path(), kHeader);
            util::notify(i18n::tr("%d Saved Vehicle slots").c_str(), g_count);
            ui::refresh();
        });
}

// Save Current As / Rename / Delete: every slot, with what's in it.
void buildPicker(ui::Menu& m, int kind) {
    util::Ini ini;
    ini.load(path());
    for (int i = 1, most = slots(); i <= most; ++i) {
        const std::string v = ini.get(util::fmt("slot.%d", i));
        const Saved s = v.empty() ? Saved{} : decode(v);
        if (kind != 0 && s.empty()) continue;
        const std::string label = s.empty() ? util::fmt(i18n::tr("%d. (empty)").c_str(), i) : util::fmt("%d. %s", i, s.name.c_str());
        if (kind == 0)
            m.action(label, s.empty() ? i18n::tr("Saves the vehicle you're in here.") : i18n::tr("Replaces this one with the vehicle you're in."),
                     [i] { saveInto(i, true); ui::pop(); });
        else if (kind == 1)
            m.action(label, "Type a new name.", [i, s] {
                ui::textInput(i18n::tr("New name:"), s.name, [i](const std::string& typed) {
                    Saved c = read(i);
                    if (c.empty() || util::trim(typed).empty()) return;
                    c.name = util::trim(typed);
                    write(i, c);
                    ui::refresh();
                });
            });
        else
            m.action(label, "Empties this slot.", [i, s] {
                if (!write(i, Saved{})) return util::notify("Couldn't write vehicles_saved.ini");
                util::notify("Deleted %s from slot %d", s.name.c_str(), i);
                ui::refresh();
            });
    }
    if (kind != 0 && m.items.empty()) m.info("No Saved Vehicles", "");
}
}  // namespace

std::string usedText() {
    const int n = used();
    return n ? util::fmt("%d / %d", n, slots()) : std::string();
}

int buildMenu() {
    if (g_page >= 0) return g_page;
    g_page = ui::create("Saved Vehicles", "vehicle_saved");
    g_saveAs = ui::create("Save Current As...", "vehicle_saved");
    g_rename = ui::create("Rename a Slot...", "vehicle_saved");
    g_delete = ui::create("Delete a Slot...", "vehicle_saved");
    for (int id : {g_page, g_saveAs, g_rename, g_delete}) ui::get(id).remember = false;
    ui::get(g_page).rebuild = buildPage;
    ui::get(g_saveAs).rebuild = [](ui::Menu& m) { buildPicker(m, 0); };
    ui::get(g_rename).rebuild = [](ui::Menu& m) { buildPicker(m, 1); };
    ui::get(g_delete).rebuild = [](ui::Menu& m) { buildPicker(m, 2); };
    return g_page;
}


std::vector<Entry> list() {
    std::vector<Entry> out;
    util::Ini ini;
    ini.load(path());
    for (int i = 1, most = slots(); i <= most; ++i) {
        const std::string v = ini.get(util::fmt("slot.%d", i));
        if (v.empty()) continue;
        const Saved s = decode(v);
        if (s.empty()) continue;
        Entry e;
        e.name = s.name;
        e.key = s.key;
        e.setup = s.model;
        out.push_back(std::move(e));
    }
    return out;
}

bool saveCurrent(const std::string& label) {
    const Vehicle v = game::vehicle();
    if (!game::exists(v)) return false;
    int slot = 0;
    for (int i = 1, most = slots(); i <= most && slot <= 0; ++i)
        if (read(i).empty()) slot = i;
    if (slot <= 0) return false;
    Saved s;
    std::string why;
    capture(v, &s, &why);
    const std::string nm = util::trim(label);
    if (!nm.empty()) s.name = nm;
    if (!write(slot, s)) return false;
    ui::refresh();
    return true;
}

bool spawnIndex(int index) {
    if (index < 0) return false;
    util::Ini ini;
    ini.load(path());
    int cur = 0;
    for (int i = 1, most = slots(); i <= most; ++i) {
        const std::string v = ini.get(util::fmt("slot.%d", i));
        if (v.empty()) continue;
        if (cur == index) {
            spawnSlot(i);
            return true;
        }
        ++cur;
    }
    return false;
}

bool removeIndex(int index) {
    if (index < 0) return false;
    util::Ini ini;
    ini.load(path());
    int cur = 0;
    for (int i = 1, most = slots(); i <= most; ++i) {
        const std::string v = ini.get(util::fmt("slot.%d", i));
        if (v.empty()) continue;
        if (cur == index) {
            if (!write(i, Saved{})) return false;
            ui::refresh();
            return true;
        }
        ++cur;
    }
    return false;
}

}  // namespace vsaved

// === KastCity Unit: vehmods ===
namespace vmods {

#if defined(_WIN32) && defined(_MSC_VER)
namespace {
constexpr uint32_t kImageSize = 0x0B06D000u;
constexpr uint64_t kEntityResolveRva = 0x007BA630;  // entity* (const guid16*)
constexpr uint64_t kVehicleResolveRva = 0x00D35050; // CVehicle* (const guid16*)
constexpr uint64_t kModCompRva = 0x04E681D0;        // CVehicleModComponent* (uint32 ecs handle), the one VISE reads through
constexpr uint64_t kModCompC1ERva = 0x04E68150;     // the same component through the ECS accessor
constexpr uint64_t kPartGetRva = 0x01244DC0;        // void (uint32* out, uint32 ecs handle, uint32 slot hash)
// flag, bool). Applying a preset calls it for each new part (0x03815BE0, flag as given, then 1); it has no kit check,
// unlike the fit native. If the item is waiting to be taken off, adding it keeps it. Its first bytes are checked.
constexpr uint64_t kAddPartRva = 0x03D1E560;
const uint8_t kAddPartSig[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53,
                               0x48, 0x81, 0xEC, 0x58, 0x04, 0x00, 0x00, 0x48, 0x89, 0xCE};
using AddPartFn = void(__fastcall*)(uint64_t comp, uint64_t def, uint32_t flag, uint8_t b);
// g_ModItemCatalog (+0x14 count, +0x18 u32 offsets into the item database) and g_ItemDatabaseBase. An entry is a mod
// item when its +0x19 byte is 1; +0x20 its hash; a paint when its meta (+0x10, slot hash at +0x0C) names a paint slot,
// or one of its traits (+0x50 table, ids from +0x71 x4, +0x2C total, +0x70 first) is 0x03, the paint trait.
constexpr uint64_t kItemDatabaseBaseRva = 0x0AB83EC0;
constexpr uint64_t kModItemCatalogRva = 0x0AB83EB8;
constexpr uint64_t kModItemSlotNative = 0xAC7E989CA0303B7Aull;   // (item) -> slot hash
constexpr uint64_t kPaintRgbNative = 0xCC9674C536710C5Cull;      // (item, int* r, int* g, int* b) -> bool
constexpr uint32_t kTraitPaint = 0x03u;
constexpr size_t kMaxPaintCandidates = 65536;

using ResolveFn = uint64_t(__fastcall*)(const void*);
using CompFn = uint64_t(__fastcall*)(uint32_t);
using PartGetFn = void(__fastcall*)(uint32_t*, uint32_t, uint32_t);

uint64_t g_base = 0;
int g_state = 0;

bool pointerLike(uint64_t p) { return p >= 0x10000ull && (p >> 47) == 0; }

bool readable(uint64_t p, size_t n) {
    if (p < 0x10000 || p + n < p) return false;
    MEMORY_BASIC_INFORMATION mi;
    for (uint64_t q = p & ~0xFFFull; q < p + n; q += 0x1000)
        if (!VirtualQuery(reinterpret_cast<void*>(q), &mi, sizeof(mi)) || mi.State != MEM_COMMIT ||
            (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(mi.Protect & 0xEE))
            return false;
    return true;
}
bool peek(uint64_t p, void* out, size_t n) {
    if (!readable(p, n)) return false;
    memcpy(out, reinterpret_cast<const void*>(p), n);
    return true;
}
bool executable(uint64_t rva) {
    MEMORY_BASIC_INFORMATION mi;
    return VirtualQuery(reinterpret_cast<void*>(g_base + rva), &mi, sizeof(mi)) && mi.State == MEM_COMMIT &&
           (mi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
}

bool check() {
    if (g_state) return g_state > 0;
    g_state = -1;
    g_base = reinterpret_cast<uint64_t>(getGameBase());
    uint32_t pe = 0, stamp = 0, size = 0;
    if (!g_base || !peek(g_base + 0x3C, &pe, 4) || pe < 0x40 || pe > 0x1000 || !peek(g_base + pe + 8, &stamp, 4) ||
        !peek(g_base + pe + 0x18 + 0x38, &size, 4))
        return false;
    if (stamp != KASTCITY_GAME_BUILD || size < kImageSize) return false;
    for (uint64_t rva : {kEntityResolveRva, kVehicleResolveRva, kModCompRva, kModCompC1ERva, kPartGetRva})
        if (!executable(rva)) return false;
    g_state = 1;
    return true;
}

uint64_t guardedResolve(uint64_t rva, uint64_t a, uint64_t b) {
    alignas(16) uint64_t guid[2] = {a, b};
    __try {
        return reinterpret_cast<ResolveFn>(g_base + rva)(guid);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}
uint64_t guardedComp(uint64_t rva, uint32_t ecs) {
    __try {
        return reinterpret_cast<CompFn>(g_base + rva)(ecs);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}
bool guardedPartGet(uint32_t ecs, uint32_t slot, uint32_t* out) {
    *out = 0;
    __try {
        reinterpret_cast<PartGetFn>(g_base + kPartGetRva)(out, ecs, slot);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *out = 0;
        return false;
    }
}
}  // namespace

bool inspect(const Entity& veh, Info* out) {
    *out = Info{};
    if (!check()) return false;
    out->entity = guardedResolve(kEntityResolveRva, veh.a, veh.b);
    out->vehicle = guardedResolve(kVehicleResolveRva, veh.a, veh.b);
    const uint64_t at = out->vehicle ? out->vehicle : out->entity;
    uint32_t ecs = 0;
    if (at && peek(at + 0x9C, &ecs, 4)) out->ecs = ecs;
    if (out->ecs) {
        out->comp = guardedComp(kModCompRva, out->ecs);
        out->compC1E = guardedComp(kModCompC1ERva, out->ecs);
    }
    return true;
}

bool slot(const Info& info, uint32_t slotHash, uint32_t* out) {
    *out = 0;
    if (!check() || !info.ecs || !info.comp) return false;
    return guardedPartGet(info.ecs, slotHash, out);
}

// The mod kit the car was made with (CVehicleModComponent +0x2E0, fittedModKitHash: VISE player-swap-and-mods doc).
// A police car's parts belong to its kit, so a copy needs the kit before the parts.
uint32_t kit(const Info& info) {
    const uint64_t c = info.compC1E ? info.compC1E : info.comp;
    uint32_t k = 0;
    if (!check() || !c || !peek(c + 0x2E0, &k, 4)) return 0;
    return k;
}

namespace {
// Police Siren (#70): peek's VirtualQuery per pointer costs about 3 ms a call under larp, so a car's 145 parts took a
// second that way; heap pointers the game's own component holds are read directly, a fault ending the read.
int guardedParts(uint64_t comp, uint64_t* defs, uint32_t* hashes, int cap) {
    __try {
        const uint32_t n = *reinterpret_cast<const uint32_t*>(comp + 0x304);
        const uint64_t arr = *reinterpret_cast<const uint64_t*>(comp + 0x308);
        if (n > uint32_t(cap) || (n && !pointerLike(arr))) return -1;
        for (uint32_t i = 0; i < n; ++i) {
            const uint64_t d = reinterpret_cast<const uint64_t*>(arr)[i];
            if (!pointerLike(d)) return -1;
            defs[i] = d;
            hashes[i] = *reinterpret_cast<const uint32_t*>(d + 0x20);
        }
        return int(n);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

// Every catalog entry is one of the game's item definitions (+0x19 is 1 for a mod item, +0x20 its hash): the address
// of the one with each hash, or 0.
bool guardedFindItems(const uint32_t* hashes, int n, uint64_t* out) {
    __try {
        const uint64_t cat = *reinterpret_cast<const uint64_t*>(g_base + kModItemCatalogRva);
        const uint64_t db = *reinterpret_cast<const uint64_t*>(g_base + kItemDatabaseBaseRva);
        if (!pointerLike(cat) || !pointerLike(db)) return false;
        const uint32_t count = *reinterpret_cast<const uint32_t*>(cat + 0x14);
        const uint64_t offsetsAt = *reinterpret_cast<const uint64_t*>(cat + 0x18);
        if (count == 0 || count > 262144 || !pointerLike(offsetsAt)) return false;
        const auto* offsets = reinterpret_cast<const uint32_t*>(offsetsAt);
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t off = offsets[i];
            if (!off) continue;
            const auto* e = reinterpret_cast<const uint8_t*>(db + off);
            if (e[0x19] != 1) continue;
            const uint32_t h = *reinterpret_cast<const uint32_t*>(e + 0x20);
            for (int k = 0; k < n; ++k) if (h == hashes[k] && !out[k]) out[k] = db + off;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
}  // namespace

// The parts fitted now: CVehicleModComponent +0x304 count, +0x308 array of item defs, each def's hash at +0x20 (the
// layout the game's apply-preset routine 0x03815BE0 walks).
bool parts(const Info& info, std::vector<Part>* out) {
    out->clear();
    if (!check() || !info.compC1E) return false;
    constexpr int kCap = 1024;
    std::vector<uint64_t> defs(kCap);
    std::vector<uint32_t> hashes(kCap);
    const int n = guardedParts(info.compC1E, defs.data(), hashes.data(), kCap);
    if (n < 0) return false;
    for (int i = 0; i < n; ++i) out->push_back({defs[size_t(i)], hashes[size_t(i)]});
    return true;
}

bool findItems(const uint32_t* hashes, int n, uint64_t* out) {
    for (int k = 0; k < n; ++k) out[k] = 0;
    return check() && guardedFindItems(hashes, n, out);
}

bool addPart(const Info& info, uint64_t def) {
    static int s_sig = 0;  // 0 unchecked, 1 matches, -1 doesn't
    if (!check() || !info.compC1E || !def) return false;
    if (!s_sig) {
        uint8_t got[sizeof kAddPartSig] = {};
        s_sig = peek(g_base + kAddPartRva, got, sizeof got) && memcmp(got, kAddPartSig, sizeof got) == 0 ? 1 : -1;
        if (s_sig < 0) util::log("vmods: the game's add-part routine isn't where 1.0.2.1 has it: parts can't be put back");
    }
    if (s_sig < 0) return false;
    __try {
        reinterpret_cast<AddPartFn>(g_base + kAddPartRva)(info.compC1E, def, 0, 1);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        s_sig = -1;  // never again this session
        util::log("vmods: the game's add-part routine faulted: switched off for this session");
        return false;
    }
}

// the game lists them for the car's ECS id, slot by slot, into { u32 capacity; u32 count; u32* data }, the data freed
// with the game's own free. Build 1.0.2.1 only, every call under SEH.
namespace {
constexpr uint64_t kSlotListRva = 0x03816DB0;   // (u32 ecs, List* out): the car's slots
constexpr uint64_t kSlotPartsRva = 0x03817190;  // (u32 ecs, u32 slot, List* out): the parts for a slot
constexpr uint64_t kListFreeRva = 0x04D9C130;   // (void* data)
struct GameList { uint32_t capacity, count; uint64_t data, spare[2]; };
using SlotListFn = void(__fastcall*)(uint32_t, GameList*);
using SlotPartsFn = void(__fastcall*)(uint32_t, uint32_t, GameList*);
using ListFreeFn = void(__fastcall*)(uint64_t);
int g_listOk = 0;  // 0 unchecked, 1 usable, -1 not (off build, or a fault: never again this session)

bool listOk() {
    if (!g_listOk) g_listOk = check() && executable(kSlotListRva) && executable(kSlotPartsRva) && executable(kListFreeRva) ? 1 : -1;
    return g_listOk > 0;
}

// -1: the call faulted. Otherwise the count (at most cap copied).
int guardedList(uint32_t ecs, uint32_t slotHash, bool slots, uint32_t* out, int cap) {
    GameList l = {};
    __try {
        if (slots) reinterpret_cast<SlotListFn>(g_base + kSlotListRva)(ecs, &l);
        else reinterpret_cast<SlotPartsFn>(g_base + kSlotPartsRva)(ecs, slotHash, &l);
        int n = 0;
        if (l.count && pointerLike(l.data)) {
            n = int(l.count < uint32_t(cap) ? l.count : uint32_t(cap));
            for (int i = 0; i < n; ++i) out[i] = reinterpret_cast<const uint32_t*>(l.data)[i];
        }
        if (l.data) reinterpret_cast<ListFreeFn>(g_base + kListFreeRva)(l.data);
        return n;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

bool readList(const Info& info, uint32_t slotHash, bool slots, std::vector<uint32_t>* out) {
    out->clear();
    if (!info.ecs || !listOk()) return false;
    constexpr int kCap = 512;
    uint32_t buf[kCap];
    const int n = guardedList(info.ecs, slotHash, slots, buf, kCap);
    if (n < 0) {
        g_listOk = -1;
        util::log("vmods: the game's part list faulted: switched off for this session");
        return false;
    }
    out->assign(buf, buf + n);
    return true;
}
}  // namespace

bool slotList(const Info& info, std::vector<uint32_t>* out) { return readList(info, 0, true, out); }
bool slotParts(const Info& info, uint32_t slotHash, std::vector<uint32_t>* out) { return readList(info, slotHash, false, out); }

// names (+0x10 meta, slot hash at +0x0C; the paint catalog checks it against the game's own slot native). One guarded pass,
// no C++ objects inside __try.
namespace {
int guardedCatalog(CatalogItem* out, int cap, uint32_t* total) {
    *total = 0;
    __try {
        const uint64_t cat = *reinterpret_cast<const uint64_t*>(g_base + kModItemCatalogRva);
        const uint64_t db = *reinterpret_cast<const uint64_t*>(g_base + kItemDatabaseBaseRva);
        if (!pointerLike(cat) || !pointerLike(db)) return -1;
        const uint32_t count = *reinterpret_cast<const uint32_t*>(cat + 0x14);
        const uint64_t offsetsAt = *reinterpret_cast<const uint64_t*>(cat + 0x18);
        *total = count;
        if (count == 0 || count > 262144 || !pointerLike(offsetsAt)) return -1;
        const auto* offsets = reinterpret_cast<const uint32_t*>(offsetsAt);
        int n = 0;
        for (uint32_t i = 0; i < count && n < cap; ++i) {
            const uint32_t off = offsets[i];
            if (!off) continue;
            const auto* e = reinterpret_cast<const uint8_t*>(db + off);
            if (e[0x19] != 1) continue;  // not a mod item
            const uint32_t hash = *reinterpret_cast<const uint32_t*>(e + 0x20);
            if (!hash) continue;
            const uint64_t meta = *reinterpret_cast<const uint64_t*>(e + 0x10);
            out[n].hash = hash;
            out[n].def = db + off;
            out[n].slot = pointerLike(meta) ? *reinterpret_cast<const uint32_t*>(meta + 0x0C) : 0;
            ++n;
        }
        return n;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}
}  // namespace

bool catalog(std::vector<CatalogItem>* out) {
    out->clear();
    if (!check()) return false;
    constexpr int kCap = 131072;
    std::vector<CatalogItem> buf(kCap);
    uint32_t total = 0;
    const int n = guardedCatalog(buf.data(), kCap, &total);
    if (n < 0) {
        util::log("vmods: the mod item catalog couldn't be read (%u entries)", total);
        return false;
    }
    out->assign(buf.begin(), buf.begin() + n);
    util::log("vmods: mod item catalog: %u entries, %d mod items%s", total, n, n >= kCap ? " (the list was full: some are missing)" : "");
    return true;
}

namespace {
bool paintSlot(uint32_t s) { return s == 0xFDB508CBu || s == 0x96853611u || s == 0x5A3D8325u || s == 0x32A87BF6u; }
uint8_t toByte(int32_t v) { return uint8_t(v < 0 ? 0 : v > 255 ? 255 : v); }

// Walks the catalog under SEH (no C++ objects here: __try can't unwind them). The item hashes that are paints go to
// out (at most cap); *total is the catalog's size. False: the catalog couldn't be read.
bool guardedPaintHashes(uint32_t* out, size_t cap, size_t* found, uint32_t* total) {
    *found = 0;
    *total = 0;
    __try {
        const uint64_t cat = *reinterpret_cast<const uint64_t*>(g_base + kModItemCatalogRva);
        const uint64_t db = *reinterpret_cast<const uint64_t*>(g_base + kItemDatabaseBaseRva);
        if (!pointerLike(cat) || !pointerLike(db)) return false;
        const uint32_t count = *reinterpret_cast<const uint32_t*>(cat + 0x14);
        const uint64_t offsetsAt = *reinterpret_cast<const uint64_t*>(cat + 0x18);
        *total = count;
        if (count == 0 || count > 262144 || !pointerLike(offsetsAt)) return false;
        const auto* offsets = reinterpret_cast<const uint32_t*>(offsetsAt);
        for (uint32_t i = 0; i < count && *found < cap; ++i) {
            const uint32_t off = offsets[i];
            if (!off) continue;
            const auto* e = reinterpret_cast<const uint8_t*>(db + off);
            if (e[0x19] != 1) continue;  // not a mod item
            const uint32_t hash = *reinterpret_cast<const uint32_t*>(e + 0x20);
            if (!hash) continue;
            bool paint = false;
            const uint64_t meta = *reinterpret_cast<const uint64_t*>(e + 0x10);
            if (pointerLike(meta)) paint = paintSlot(*reinterpret_cast<const uint32_t*>(meta + 0x0C));
            if (!paint) {
                const uint32_t all = *reinterpret_cast<const uint32_t*>(e + 0x2C);
                const uint32_t first = e[0x70];
                const uint64_t traits = *reinterpret_cast<const uint64_t*>(e + 0x50);
                if (pointerLike(traits) && all > first && all - first <= 64) {
                    const auto* ids = reinterpret_cast<const uint32_t*>(traits + uint32_t(e[0x71]) * 4u);
                    for (uint32_t j = 0; j < all - first && !paint; ++j) paint = ids[j] == kTraitPaint;
                }
            }
            if (paint) out[(*found)++] = hash;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
}  // namespace

// Read once (a second or so of native calls the first time: ~4,000 paints in 1.0.2.1), on the UI fiber. A catalog that
// can't be read is tried again at most twice, then left empty for the session (the menu says so).
const std::vector<PaintItem>& paints() {
    static std::vector<PaintItem> list;
    static int tries = 0;
    static bool done = false;
    if (done || tries >= 3 || !check()) return list;
    ++tries;
    std::vector<uint32_t> hashes(kMaxPaintCandidates);
    size_t found = 0;
    uint32_t total = 0;
    if (!guardedPaintHashes(hashes.data(), hashes.size(), &found, &total) || total == 0) {
        util::log("vmods: the paint catalog couldn't be read (try %d of 3: %u entries, %zu paints)", tries, total, found);
        return list;
    }
    done = true;
    if (!nativeExists(kPaintRgbNative) || !nativeExists(kModItemSlotNative)) {
        util::log("vmods: the paint natives aren't in this game: no paint catalog");
        return list;
    }
    size_t perSlot[4] = {};
    list.reserve(found);
    for (size_t i = 0; i < found; ++i) {
        const uint32_t h = hashes[i];
        alignas(16) int32_t r = 0, g = 0, b = 0;
        nativeInit(kPaintRgbNative);
        nativePush64(h);
        nativePush64(reinterpret_cast<uint64_t>(&r));
        nativePush64(reinterpret_cast<uint64_t>(&g));
        nativePush64(reinterpret_cast<uint64_t>(&b));
        if ((nativeCall()[0] & 0xFF) == 0) continue;  // no colour: not a purchasable paint
        nativeInit(kModItemSlotNative);
        nativePush64(h);
        const uint32_t slot = uint32_t(nativeCall()[0]);
        if (!paintSlot(slot)) continue;
        list.push_back({h, slot, toByte(r), toByte(g), toByte(b)});
        ++perSlot[slot == 0xFDB508CBu ? 0 : slot == 0x96853611u ? 1 : slot == 0x5A3D8325u ? 2 : 3];
    }
    util::log("vmods: paint catalog: %u mod catalog entries, %zu paint items, %zu with a colour (primary %zu, secondary %zu, "
              "third %zu, 0x32A87BF6 %zu)%s", total, found, list.size(), perSlot[0], perSlot[1], perSlot[2], perSlot[3],
              found >= kMaxPaintCandidates ? " (the candidate list was full: some may be missing)" : "");
    return list;
}

bool itemColour(uint32_t item, uint8_t* r, uint8_t* g, uint8_t* b) {
    if (!item || !nativeExists(kPaintRgbNative)) return false;
    alignas(16) int32_t cr = 0, cg = 0, cb = 0;
    nativeInit(kPaintRgbNative);
    nativePush64(item);
    nativePush64(reinterpret_cast<uint64_t>(&cr));
    nativePush64(reinterpret_cast<uint64_t>(&cg));
    nativePush64(reinterpret_cast<uint64_t>(&cb));
    if ((nativeCall()[0] & 0xFF) == 0) return false;
    *r = toByte(cr), *g = toByte(cg), *b = toByte(cb);
    return true;
}

const PaintItem* nearestPaint(uint32_t slotHash, int r, int g, int b) {
    const PaintItem* best = nullptr;
    int64_t bestDist = INT64_MAX;
    for (const PaintItem& p : paints()) {
        if (p.slot != slotHash) continue;
        const int64_t dr = int64_t(p.r) - r, dg = int64_t(p.g) - g, db = int64_t(p.b) - b;
        const int64_t d = dr * dr + dg * dg + db * db;
        if (d < bestDist) {
            bestDist = d;
            best = &p;
            if (!d) break;
        }
    }
    return best;
}

#else  // the simulator, and builds that aren't MSVC: nothing, unless a simulator test turns its stand-in on (sim())
struct SimMods {
    bool on = false;
    uint32_t kit = 0;
    std::map<uint32_t, std::vector<uint32_t>> slots;
    void (*add)(uint64_t car, uint32_t item) = nullptr;
    std::vector<uint32_t> (*fitted)(uint64_t car) = nullptr;
    std::vector<CatalogItem> catalog;
};
SimMods& sim() {
    static SimMods s;
    return s;
}
void simReset(bool on, uint32_t kit) {
    sim() = SimMods{};
    sim().on = on;
    sim().kit = kit;
}
void simSlot(uint32_t slot, const std::vector<uint32_t>& parts) { sim().slots[slot] = parts; }
bool simListed(uint32_t item) {
    for (const auto& kv : sim().slots)
        if (std::find(kv.second.begin(), kv.second.end(), item) != kv.second.end()) return true;
    return false;
}
void simCatalogItem(uint32_t hash, uint32_t slot) { sim().catalog.push_back({hash, slot, hash}); }
void simHooks(void (*add)(uint64_t, uint32_t), std::vector<uint32_t> (*fitted)(uint64_t)) {
    sim().add = add;
    sim().fitted = fitted;
}
bool inspect(const Entity& e, Info* out) {
    *out = Info{};
    if (!sim().on) return false;
    out->entity = e.a;
    out->ecs = 1;
    out->compC1E = e.a;  // the car, for parts() and addPart()
    return true;
}
bool slot(const Info&, uint32_t, uint32_t* out) {  // the slot reader: the simulator answers the native instead
    *out = 0;
    return false;
}
uint32_t kit(const Info&) { return sim().on ? sim().kit : 0; }
bool parts(const Info& info, std::vector<Part>* out) {
    out->clear();
    if (!sim().on || !sim().fitted) return false;
    for (uint32_t h : sim().fitted(info.compC1E)) out->push_back({h, h});
    return true;
}
bool addPart(const Info& info, uint64_t def) {
    if (!sim().on || !sim().add || !def) return false;
    sim().add(info.compC1E, uint32_t(def));
    return true;
}
bool slotList(const Info&, std::vector<uint32_t>* out) {
    out->clear();
    if (!sim().on) return false;
    for (const auto& kv : sim().slots) out->push_back(kv.first);
    return true;
}
bool slotParts(const Info&, uint32_t s, std::vector<uint32_t>* out) {
    out->clear();
    if (!sim().on) return false;
    const auto it = sim().slots.find(s);
    if (it != sim().slots.end()) *out = it->second;
    return true;
}
bool findItems(const uint32_t* hashes, int n, uint64_t* out) {  // the simulator's definitions are the hashes themselves
    for (int k = 0; k < n; ++k) out[k] = sim().on ? hashes[k] : 0;
    return sim().on;
}
bool catalog(std::vector<CatalogItem>* out) {
    *out = sim().catalog;
    return sim().on;
}
const std::vector<PaintItem>& paints() {
    static const std::vector<PaintItem> none;
    return none;
}
const PaintItem* nearestPaint(uint32_t, int, int, int) { return nullptr; }
bool itemColour(uint32_t, uint8_t*, uint8_t*, uint8_t*) { return false; }
#endif

}  // namespace vmods

// === KastCity Unit: vehshop ===
namespace vshop {
namespace {
constexpr uint64_t kGetSlot = 0x5F92584040AFFA8Bull;
constexpr uint64_t kFit = 0xF8D9720AB9633C40ull;
constexpr uint64_t kRemove = 0xBAF45734DD937C4Eull;
constexpr uint64_t kItemSlot = 0xAC7E989CA0303B7Aull;  // (item) -> the slot it goes in

// ---- data\vehicle_parts.txt -------------------------------------------------------------------------------------
struct SlotInfo { uint32_t hash = 0; std::string group, name; };
std::vector<SlotInfo> g_slots;                       // in the Mod Shop's order
std::unordered_map<uint32_t, size_t> g_slotIndex;    // hash -> g_slots
std::unordered_map<uint32_t, std::string> g_parts;   // item hash -> English name
std::map<std::string, std::vector<Kit>> g_kits;      // model -> its kits, its own first
bool g_loaded = false;
bool g_missing = false;  // data\vehicle_parts.txt isn't there (KastCity.asi copied without its data folder)

const char* const kGroups[] = {"Performance", "Body", "Wheels & Tires", "Paint & Wraps", "Lights", "Windows & Interior",
                               "Police & Emergency", "Plates", "Advanced"};
constexpr int kGroupCount = int(sizeof(kGroups) / sizeof(kGroups[0]));
constexpr int kWheels = 2, kAdvanced = 8;
constexpr uint32_t kWheelsSlot = 0x975AC445u;  // joaat("wheels"): wheel position part, not rims
constexpr uint32_t kRimsSlot   = 0x5FBD8E4Du;  // joaat("rims"): rim styles

void load() {
    if (g_loaded) return;
    g_loaded = true;
    const std::wstring path = util::dataDir() + L"vehicle_parts.txt";
    const std::vector<std::string> lines = util::readLines(path);
    for (const std::string& l : lines) {
        if (l.size() < 3 || l[1] != '|') continue;
        const std::vector<std::string> p = util::split(l, '|');
        if (l[0] == 'P' && p.size() >= 3) {
            g_parts[uint32_t(strtoul(p[1].c_str(), nullptr, 16))] = p[2];
        } else if (l[0] == 'S' && p.size() >= 4) {
            SlotInfo s;
            s.hash = uint32_t(strtoul(p[1].c_str(), nullptr, 16));
            s.group = p[2];
            s.name = p[3];
            if (!g_slotIndex.count(s.hash)) {
                g_slotIndex[s.hash] = g_slots.size();
                g_slots.push_back(s);
            }
        } else if (l[0] == 'K' && p.size() >= 4) {
            Kit k;
            k.kit = uint32_t(strtoul(p[2].c_str(), nullptr, 16));
            k.name = p[3];
            if (p.size() >= 5)
                for (const std::string& h : util::split(p[4], ','))
                    if (const uint32_t v = uint32_t(strtoul(util::trim(h).c_str(), nullptr, 16))) k.presets.push_back(v);
            g_kits[p[1]].push_back(k);
        }
    }
    // Separate wheel position slot (0x975AC445) from rims slot (0x5FBD8E4D) so Rims appears cleanly in Wheels & Tires
    if (const auto it = g_slotIndex.find(kWheelsSlot); it != g_slotIndex.end()) g_slots[it->second].name = "Wheels";
    if (!g_slotIndex.count(kRimsSlot)) {
        size_t at = g_slots.size();
        if (const auto it = g_slotIndex.find(kWheelsSlot); it != g_slotIndex.end()) at = it->second;
        g_slots.insert(g_slots.begin() + long(at), SlotInfo{kRimsSlot, "Wheels & Tires", "Rims"});
        g_slotIndex.clear();
        for (size_t i = 0; i < g_slots.size(); ++i) g_slotIndex[g_slots[i].hash] = i;
    }
    util::log("mod shop: %s: %zu slots, %zu part names, %zu models' kits", util::toUtf8(path).c_str(), g_slots.size(),
              g_parts.size(), g_kits.size());
    if (g_slots.empty()) {
        g_missing = true;
        util::notify("KastCity\\vehicle_parts.txt is missing: copy KastCity's whole data folder, not only KastCity.asi "
                     "(the Mod Shop can't name or group anything without it)");
    }
}

int groupOf(uint32_t slot) {
    load();
    const auto it = g_slotIndex.find(slot);
    if (it == g_slotIndex.end()) return kAdvanced;
    for (int g = 0; g < kGroupCount; ++g)
        if (g_slots[it->second].group == kGroups[g]) return g;
    return kAdvanced;
}

// ---- reading and fitting ------------------------------------------------------------------------------------------
bool natives() { return game::nativeOk(kGetSlot) && game::nativeOk(kFit) && game::nativeOk(kRemove); }
void nativeFit(const Vehicle& v, uint32_t item) { vh::invoke<void>(kFit, v, uint64_t(item), uint64_t(0)); }
void nativeRemove(const Vehicle& v, uint32_t item) { vh::invoke<void>(kRemove, v, uint64_t(item)); }

struct PartApi {
    BOOL (*add)(Vehicle, uint32_t) = nullptr;
    BOOL (*remove)(Vehicle, uint32_t) = nullptr;
    int (*fits)(Vehicle, uint32_t) = nullptr;
};
const PartApi& api() {
    static PartApi a;
    static bool done = false;
    if (!done) {
        done = true;
        if (HMODULE vh = GetModuleHandleA("ViceHook.dll")) {
            a.add = reinterpret_cast<BOOL (*)(Vehicle, uint32_t)>(reinterpret_cast<void*>(GetProcAddress(vh, "addVehiclePart")));
            a.remove = reinterpret_cast<BOOL (*)(Vehicle, uint32_t)>(reinterpret_cast<void*>(GetProcAddress(vh, "removeVehiclePart")));
            a.fits = reinterpret_cast<int (*)(Vehicle, uint32_t)>(reinterpret_cast<void*>(GetProcAddress(vh, "vehicleModFits")));
        }
        util::log("mod shop: ViceHook part API %s (fits=%s)", a.add && a.remove ? "active" : "unavailable", a.fits ? "yes" : "no");
    }
    return a;
}
bool partFitsCar(const Vehicle& v, uint32_t item) {
    if (!item || !game::exists(v)) return false;
    const PartApi& a = api();
    if (!a.fits) return true;
    return a.fits(v, item) != 0;  // 1=fits, -1=unknown (allow), 0=other model only (filter out!)
}
bool apiParts() { const PartApi& a = api(); return a.add && a.remove; }

// Repair wheel/tire disc-scraping & burst state after wheel/part changes settle (Kerosene 0.15.6 #363)
struct WheelCheck { Vehicle v; double at = 0; bool all = false; uint32_t burst = 0; int looks = 0; };
std::vector<WheelCheck> g_wheelChecks;
bool ofWheel(uint32_t slot) { return tires::wheelPart(slot) || groupOf(slot) == kWheels; }
uint32_t burstTires(const Vehicle& v) {
    uint32_t out = 0;
    if (game::exists(v))
        for (int t = 0; t < tires::kCount; ++t)
            if (VEHICLE::IS_VEHICLE_TYRE_BURST(v, t, FALSE)) out |= 1u << t;
    return out;
}
void partsChange(const Vehicle& v, bool wheels) {
    for (WheelCheck& c : g_wheelChecks) {
        if (c.v != v) continue;
        c.all = c.all || wheels;
        c.at = util::now() + 0.6;
        c.looks = 0;
        return;
    }
    g_wheelChecks.push_back({v, util::now() + 0.6, wheels, burstTires(v), 0});
}
void repairWheels(double now) {
    for (size_t i = 0; i < g_wheelChecks.size();) {
        WheelCheck& c = g_wheelChecks[i];
        if (now < c.at) { ++i; continue; }
        if (!game::exists(c.v)) {
            g_wheelChecks.erase(g_wheelChecks.begin() + long(i));
            continue;
        }
        const uint32_t fix = tires::toRepair(c.all, c.burst, burstTires(c.v));
        for (int t = 0; t < tires::kCount; ++t)
            if ((fix >> t) & 1u) VEHICLE::SET_VEHICLE_TYRE_FIXED(c.v, t);
        if (++c.looks >= 2) {
            g_wheelChecks.erase(g_wheelChecks.begin() + long(i));
        } else {
            c.at = now + 0.6;
            ++i;
        }
    }
}

// The car's mod component, found once a second at most: finding it reads memory with VirtualQuery, about 3 ms a call under
// larp (research/vehicles/NOTES.md), and a group page reads every slot of the car.
struct InfoCache { Vehicle v; vmods::Info in; bool ok = false; double at = 0; };
InfoCache g_info;
const vmods::Info* infoOf(const Vehicle& v) {
    const double now = util::now();
    if (g_info.v != v || now >= g_info.at) {
        g_info.v = v;
        g_info.at = now + 1.0;
        g_info.ok = game::exists(v) && vmods::inspect(Entity(v), &g_info.in) && g_info.in.ecs;
    }
    return g_info.ok ? &g_info.in : nullptr;
}

bool gameAdd(const Vehicle& v, uint32_t item) {
    const vmods::Info* info = infoOf(v);
    if (!info || !info->compC1E) return false;
    const vmods::Info& in = *info;
    uint64_t def = 0;
    if (!vmods::findItems(&item, 1, &def) || !def) return false;
    return vmods::addPart(in, def);
}

// The parts KastCity changed on a car, as they were before (Back to Stock). The last six cars.
struct Stock { Vehicle v; std::map<uint32_t, uint32_t> items; };
std::vector<Stock> g_stock;
Stock* stockOf(const Vehicle& v, bool make) {
    for (Stock& s : g_stock)
        if (s.v == v) return &s;
    if (!make) return nullptr;
    if (g_stock.size() >= 6) g_stock.erase(g_stock.begin());
    g_stock.push_back({v, {}});
    return &g_stock.back();
}
void rememberStock(const Vehicle& v, uint32_t slot, int64_t cur) {
    if (cur < 0) return;  // unknown: nothing to put back
    Stock* s = stockOf(v, true);
    if (!s->items.count(slot)) s->items[slot] = uint32_t(cur);
}

// Fits waiting for their check, and batches (Full Upgrade, a saved vehicle) that say how many took when all are checked.
struct Pending { Vehicle v; uint32_t slot = 0, item = 0; double at = 0; bool added = false; int batch = 0; std::vector<uint32_t> alts; };
struct Batch { int id = 0; std::string what; int total = 0, done = 0, took = 0; };
std::vector<Pending> g_pending;
std::vector<Batch> g_batches;
int g_nextBatch = 1, g_openBatch = 0;
bool g_saidRefused = false;

void finish(int batch, bool took) {
    if (!batch) return;
    for (size_t i = 0; i < g_batches.size(); ++i) {
        Batch& b = g_batches[i];
        if (b.id != batch) continue;
        ++b.done;
        b.took += took ? 1 : 0;
        if (b.done >= b.total) {
            util::log("mod shop: %s: %d of %d parts in their slots", b.what.c_str(), b.took, b.total);
            util::notify(i18n::tr("%s: %d of %d parts on").c_str(), b.what.c_str(), b.took, b.total);
            g_batches.erase(g_batches.begin() + long(i));
        }
        return;
    }
}

// ---- the car's slots and parts ------------------------------------------------------------------------------------
// Read for the car you're in when a page opens (the game's own lists, vmods); empty off build 1.0.2.1.
struct Car {
    Vehicle v;
    uint64_t model = 0;
    bool readable = false;
    std::vector<uint32_t> slots;
    std::map<uint32_t, std::vector<uint32_t>> parts;
};
Car g_car;
const Car& car(bool fresh) {
    const Vehicle v = game::vehicle();
    if (!fresh && v == g_car.v && game::exists(v)) return g_car;
    g_car = Car{};
    g_car.v = v;
    if (!game::exists(v)) return g_car;
    g_car.model = game::modelOf(v);
    const vmods::Info* in = infoOf(v);
    if (!in || !vmods::slotList(*in, &g_car.slots)) return g_car;
    g_car.readable = true;
    for (uint32_t s : g_car.slots) vmods::slotParts(*in, s, &g_car.parts[s]);
    // What the game listed, once per car (ViceHook.log): every slot, how many parts, and the part in it.
    static Vehicle s_logged;
    if (s_logged != v) {
        s_logged = v;
        size_t withParts = 0, total = 0;
        std::string line;
        for (uint32_t s : g_car.slots) {
            const size_t n = g_car.parts[s].size();
            withParts += n ? 1 : 0;
            total += n;
            line += util::fmt(" %s=%zu", slotName(s).c_str(), n);
        }
        util::log("mod shop: %s: %zu slots, %zu with parts listed, %zu parts:%s", models::vehicleName(g_car.model).c_str(),
                  g_car.slots.size(), withParts, total, line.c_str());
    }
    return g_car;
}
const std::vector<uint32_t>& listed(uint32_t slot) {
    static const std::vector<uint32_t> none;
    const auto it = g_car.parts.find(slot);
    return it == g_car.parts.end() ? none : it->second;
}
bool hasSlot(uint32_t slot) { return std::find(g_car.slots.begin(), g_car.slots.end(), slot) != g_car.slots.end(); }

// Parts for This Vehicle: its model's parts across all its kits (data\vehicle_model_parts.txt), by the slot the game
// says each goes in. Read for one model at a time.
uint64_t g_mpModel = 0;
std::map<uint32_t, std::vector<uint32_t>> g_modelParts;
const std::vector<uint32_t>& modelParts(uint32_t slot) {
    static const std::vector<uint32_t> none;
    if (g_mpModel != g_car.model) {
        g_mpModel = g_car.model;
        g_modelParts.clear();
        const models::Model* m = models::find(models::VEHICLES, g_car.model);
        if (m && game::nativeOk(kItemSlot)) {
            const std::string prefix = util::lower(m->name) + "|";
            for (const std::string& l : util::readLines(util::dataDir() + L"vehicle_model_parts.txt")) {
                if (l.compare(0, prefix.size(), prefix) != 0) continue;
                int n = 0;
                for (const std::string& h : util::split(l.substr(prefix.size()), ',')) {
                    const uint32_t item = uint32_t(strtoul(h.c_str(), nullptr, 16));
                    if (!item) continue;
                    const uint32_t s = vh::invoke<uint32_t>(kItemSlot, uint64_t(item));
                    if (s && s != item) g_modelParts[s].push_back(item), ++n;
                }
                util::log("mod shop: %s: %d parts of its kits in %zu slots", m->name.c_str(), n, g_modelParts.size());
                break;
            }
        }
    }
    const auto it = g_modelParts.find(slot);
    return it == g_modelParts.end() ? none : it->second;
}

// Every Part in the Game: the catalog by slot. The slot each item's meta names is used when the game's own slot native
// agrees with it on a sample; otherwise the native is asked for every item, a thousand a frame (vshop::tick).
std::vector<vmods::CatalogItem> g_catalog;
std::unordered_map<uint32_t, std::vector<uint32_t>> g_bySlot;
int g_catalogState = 0;  // 0 not read, 1 reading by native, 2 ready, -1 unreadable
size_t g_classifyAt = 0;
void readCatalog() {
    if (g_catalogState) return;
    if (!vmods::catalog(&g_catalog) || g_catalog.empty()) {
        g_catalogState = -1;
        return;
    }
    int sample = 0, agree = 0;
    if (game::nativeOk(kItemSlot))
        for (size_t i = 0; i < g_catalog.size() && sample < 64; i += std::max<size_t>(1, g_catalog.size() / 64)) {
            if (!g_catalog[i].slot) continue;
            ++sample;
            agree += vh::invoke<uint32_t>(kItemSlot, uint64_t(g_catalog[i].hash)) == g_catalog[i].slot ? 1 : 0;
        }
    const bool trustMeta = sample >= 8 && agree * 10 >= sample * 9;
    util::log("mod shop: catalog %zu mod items; the meta's slot agrees with the game's on %d of %d: %s", g_catalog.size(), agree,
              sample, trustMeta ? "used as it is" : "every item asked instead");
    if (trustMeta || !game::nativeOk(kItemSlot)) {
        for (const vmods::CatalogItem& c : g_catalog)
            if (c.slot) g_bySlot[c.slot].push_back(c.hash);
        g_catalogState = 2;
    } else {
        g_catalogState = 1;
        g_classifyAt = 0;
    }
}

// ---- names --------------------------------------------------------------------------------------------------------
// A colour in words, from the RGB the game gives a paint: hue, and dark / light / pale, or a grey by its lightness.
std::string colourWords(int r, int g, int b) {
    const float R = r / 255.f, G = g / 255.f, B = b / 255.f;
    const float mx = std::max(R, std::max(G, B)), mn = std::min(R, std::min(G, B)), l = (mx + mn) / 2.f, d = mx - mn;
    const float s = d < 1e-4f ? 0.f : d / (1.f - std::fabs(2.f * l - 1.f));
    if (s < 0.12f || d < 0.06f) {
        if (l < 0.08f) return i18n::tr("Black");
        if (l > 0.92f) return i18n::tr("White");
        if (l < 0.3f) return i18n::tr("Dark Grey");
        if (l > 0.62f) return i18n::tr("Silver");
        return i18n::tr("Grey");
    }
    float h = 0.f;
    if (mx == R) h = std::fmod((G - B) / d, 6.f);
    else if (mx == G) h = (B - R) / d + 2.f;
    else h = (R - G) / d + 4.f;
    h *= 60.f;
    if (h < 0.f) h += 360.f;
    static const struct { float to; const char* name; } kHues[] = {
        {12, "Red"}, {40, "Orange"}, {52, "Gold"}, {68, "Yellow"}, {90, "Lime"}, {150, "Green"}, {175, "Teal"}, {195, "Cyan"},
        {215, "Sky Blue"}, {245, "Blue"}, {270, "Indigo"}, {290, "Purple"}, {320, "Magenta"}, {345, "Pink"}, {361, "Red"}};
    const char* hue = "Red";
    for (const auto& k : kHues) if (h < k.to) { hue = k.name; break; }
    // The whole name is one text ("Dark Red", "Muted Light Blue"), so each language words it its own way (the order of
    // the words, agreement) and "Light" here never shares a translation with the weather's "Light".
    std::string name = hue;
    if (name == "Orange" && l < 0.35f) name = "Brown";
    else if (name == "Red" && l > 0.7f) name = "Pink";
    else if (l < 0.35f) name = "Dark " + name;
    else if (l > 0.75f) name = "Pale " + name;
    else if (l > 0.6f) name = "Light " + name;
    if (s < 0.3f && l >= 0.35f && l <= 0.75f) name = "Muted " + name;
    return i18n::tr(name);
}

// The colour the game gives an item, asked once (-1: none: it isn't a colour).
std::unordered_map<uint32_t, int32_t> g_colours;
int32_t colourOf(uint32_t item) {
    const auto it = g_colours.find(item);
    if (it != g_colours.end()) return it->second;
    uint8_t r = 0, g = 0, b = 0;
    const int32_t c = vmods::itemColour(item, &r, &g, &b) ? int32_t((r << 16) | (g << 8) | b) : -1;
    g_colours[item] = c;
    return c;
}

bool named(uint32_t item) {
    load();
    return g_parts.count(item) > 0;
}

// What a part is called on a page: the game's name (a paint with its colour: "Jade #2E8B57"); a colour the game has no
// name for by its colour ("Dark Red #8B1E1E"); a part of the model's own with no name in the game's files by its slot and
// place ("Spoiler 3 (factory)", *unnamed counts them on the page; without it "Factory part").
std::string label(uint32_t slot, uint32_t item, int* unnamed) {
    if (!item) return i18n::tr("None");
    const int32_t c = colourOf(item);
    const std::string hex = c >= 0 ? util::fmt(" #%06X", unsigned(c)) : std::string();
    if (named(item)) return partName(item) + hex;
    if (c >= 0) return colourWords((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF) + hex;
    if (!unnamed) return i18n::tr("Factory part");
    return util::fmt(i18n::tr("%s %d (factory)").c_str(), slotName(slot).c_str(), ++*unnamed);
}
std::string itemName(uint32_t item) { return label(0, item, nullptr); }

// What a page shows: the car you're in, its name.
std::string carName() {
    const std::string n = models::vehicleName(g_car.model);
    return n.empty() ? util::fmt("0x%016llX", (unsigned long long)g_car.model) : n;
}

// The item in the open slot page's slot, read at most every 0.3 s (each read walks the game's mod component).
uint32_t g_slot = 0;  // the slot page's slot
struct Cur { Vehicle v; uint32_t slot = 0; int64_t item = -1; double at = 0; };
Cur g_cur;
int64_t current(uint32_t slot) {
    const double now = util::now();
    const Vehicle v = game::vehicle();
    if (g_cur.v != v || g_cur.slot != slot || now >= g_cur.at) g_cur = {v, slot, game::exists(v) ? readSlot(v, slot) : -1, now + 0.3};
    return g_cur.item;
}

// ---- Full Upgrade, Back to Stock, Random Look --------------------------------------------------------------------------
// Performance slots Full Upgrade fills: not nitrous (a button to fire), weight, drivetrain or pro builds (whole looks).
bool upgradeSlot(uint32_t slot) {
    // Skip visual/stance-changing slots (Suspension lift kits, hood Air Intakes/blowers, Race Prep) + Nitrous/Weight/Drivetrain/Pro Builds
    static const uint32_t skip[] = {
        util::joaat("boost"), util::joaat("weight"), util::joaat("drive"), util::joaat("probuild_presets"),
        0xE6DE018Fu,  // Suspension (avoids monster-truck Lift Kits)
        0xBA5DEDEEu,  // Air Intakes (avoids giant hood blowers / bug catchers)
        0x8A4A3454u,  // Race Prep (avoids stripped/rollcage visual changes)
        0x3850B474u   // Performance Exhaust (avoids exterior exhaust tip changes)
    };
    for (uint32_t s : skip) if (s == slot) return false;
    return groupOf(slot) == 0;
}
bool visualOutlierPart(const std::string& lowerName) {
    for (const char* bad : {"lift", "blower", "bug catcher", "butterfly", "scoop"})
        if (lowerName.find(bad) != std::string::npos) return true;
    return false;
}
// The best of a slot's parts: the highest "Stage N" / "Level N" / "N" in its name, else the last non-outlier part.
uint32_t best(const std::vector<uint32_t>& parts) {
    uint32_t pick = 0;
    int top = -1;
    for (uint32_t p : parts) {
        const std::string n = util::lower(partName(p));
        if (visualOutlierPart(n)) continue;
        if (!pick) pick = p;
        int rank = -1;
        for (const char* w : {"stage ", "level ", "tier "}) {
            const size_t at = n.find(w);
            if (at != std::string::npos) rank = atoi(n.c_str() + at + strlen(w));
        }
        if (rank > top) { top = rank; pick = p; }
        else if (top < 0) pick = p;
    }
    return pick ? pick : (parts.empty() ? 0 : parts.back());
}

Vehicle needCar() {
    const Vehicle v = game::vehicle();
    if (!game::exists(v)) { util::notify("Get in a vehicle first"); return Vehicle{}; }
    if (!natives()) { util::notify("This game build doesn't have the mod item natives"); return Vehicle{}; }
    return v;
}

void fullUpgrade() {
    const Vehicle v = needCar();
    if (!v.valid()) return;
    const Car& c = car(true);
    int n = 0;
    if (c.readable) {
        beginBatch(i18n::tr("Full Upgrade"));
        for (uint32_t s : c.slots) {
            if (!upgradeSlot(s) || listed(s).empty()) continue;
            std::vector<uint32_t> compat;
            for (uint32_t p : listed(s)) if (partFitsCar(v, p)) compat.push_back(p);
            if (compat.empty()) continue;
            const uint32_t item = best(compat);
            if (!item || readSlot(v, s) == int64_t(item)) continue;
            fit(v, s, item, false);
            ++n;
        }
        endBatch();
    }
    // Always apply tangible engine power, top speed boost & full repair so Full Upgrade is immediately felt!
    vehicles::applyUpgradeBoost(v);
    if (n > 0) util::notify("Tam Yükseltme: %d parça takıldı + Motor & Hız güçlendirildi", n);
    else util::notify("Tam Yükseltme: Motor güçlendirildi (+30%% hız) ve araç onarıldı");
}

void backToStock() {
    const Vehicle v = needCar();
    if (!v.valid()) return;
    Stock* s = stockOf(v, false);
    if (!s || s->items.empty()) return util::notify("KastCity hasn't changed this vehicle's parts");
    const std::map<uint32_t, uint32_t> items = s->items;
    partsChange(v, true);
    beginBatch(i18n::tr("Back to Stock"));
    int n = 0;
    for (const auto& kv : items)
        if (readSlot(v, kv.first) != int64_t(kv.second)) { fit(v, kv.first, kv.second, true); ++n; }
    endBatch();
    if (!n) util::notify("Already on its own parts");
}

// A random part in every slot of the looks (body, rims, tires, livery, lights): the performance and the sizes stay.
void randomLook() {
    const Vehicle v = needCar();
    if (!v.valid()) return;
    const Car& c = car(true);
    if (!c.readable) return util::notify("The parts list can't be read on this game build (1.0.2.1 only)");
    static const uint32_t looks[] = {kRimsSlot, util::joaat("tyre_presets"), util::joaat("livery"),
                                     util::joaat("livery_layer_2"), util::joaat("tyres_sidewall_sticker")};
    static bool s_seeded = false;
    if (!s_seeded) { s_seeded = true; srand(unsigned(GetTickCount())); }
    beginBatch(i18n::tr("Random Look"));
    for (uint32_t s : c.slots) {
        if (s == kWheelsSlot || tires::neverOffered(s)) continue;
        const int g = groupOf(s);
        bool pick = g == 1 || g == 4;
        for (uint32_t l : looks) pick = pick || l == s;
        const std::vector<uint32_t>& parts = listed(s);
        if (!pick || parts.size() < 2) continue;
        fit(v, s, parts[size_t(rand()) % parts.size()], false);
    }
    endBatch();
}

// ---- pages -----------------------------------------------------------------------------------------------------------
int g_root = -1, g_groupPage = -1, g_slotPage = -1, g_moreParts = -1, g_everyPart = -1, g_wheels = -1;
int g_group = 0;
bool g_everything = false;  // Show Every Slot: slots this car doesn't list too, and Every Part in the Game
bool g_bulletproof = false;

std::string countText(size_t n) { return n ? util::fmt("%zu", n) : std::string(); }

int g_unnamedOnPage = 0;  // the unnamed parts numbered on the page being built
void partRow(ui::Menu& m, uint32_t slot, uint32_t item, bool anyPart, const char* desc) {
    m.action(label(slot, item, &g_unnamedOnPage), desc, [slot, item, anyPart] {
         const Vehicle v = needCar();
         if (v.valid()) fit(v, slot, item, anyPart);
     })
        .val([slot, item] {
            const int64_t cur = current(slot);
            if (cur == int64_t(item)) return i18n::tr("Fitted");
            if (!g_everything && cur > 0 && named(item) && named(uint32_t(cur)) &&
                util::lower(partName(uint32_t(cur))) == util::lower(partName(item)))
                return i18n::tr("Fitted");
            return std::string();
        });
}

void buildSlot(ui::Menu& m) {
    load();
    g_unnamedOnPage = 0;
    const Car& c = car(false);
    m.title = slotName(g_slot);
    if (!game::exists(c.v)) { m.info("Get in a vehicle", "The parts listed are the ones the vehicle you're in accepts."); return; }
    const std::vector<uint32_t>& parts = listed(g_slot);
    const bool wheelSlot = (g_slot == kWheelsSlot || g_slot == kRimsSlot);
    if (Stock* s = stockOf(c.v, false))
        if (s->items.count(g_slot)) {
            const uint32_t own = s->items[g_slot];
            if (own || !wheelSlot)
                m.action(util::fmt(i18n::tr("Stock: %s").c_str(), itemName(own).c_str()), "What this vehicle had in this slot before "
                         "KastCity changed it.", [own] {
                    const Vehicle v = needCar();
                    if (v.valid()) fit(v, g_slot, own, true);
                });
        }
    if (!wheelSlot)
        m.action("Remove", "Takes the part in this slot off. Some slots need a part, so the game may put "
                 "one back.", [] {
             const Vehicle v = needCar();
             if (v.valid()) fit(v, g_slot, 0, false);
         })
            .val([] { return current(g_slot) == 0 ? i18n::tr("Empty") : std::string(); });
    // Named parts first (in the game's order), then colours, then the model's own parts with no name in the game's files.
    std::vector<uint32_t> order = parts;
    std::stable_sort(order.begin(), order.end(), [](uint32_t a, uint32_t b) {
        auto rank = [](uint32_t i) { return named(i) ? 0 : colourOf(i) >= 0 ? 1 : 2; };
        return rank(a) < rank(b);
    });
    if (!g_everything) {
        bool hasNamed = false;
        for (uint32_t item : order) if (named(item) && partFitsCar(c.v, item)) { hasNamed = true; break; }
        std::vector<uint32_t> deduped;
        std::vector<std::string> seenNames;
        for (uint32_t item : order) {
            if (!partFitsCar(c.v, item)) continue;  // skip parts made for other models that do nothing
            if (hasNamed && !named(item) && colourOf(item) < 0) continue;  // skip unnamed factory clutter when real named parts exist
            if (named(item)) {
                const std::string key = util::lower(partName(item));
                if (std::find(seenNames.begin(), seenNames.end(), key) != seenNames.end()) continue;
                seenNames.push_back(key);
            }
            deduped.push_back(item);
        }
        order.swap(deduped);
    }
    for (uint32_t item : order) partRow(m, g_slot, item, false, "A part the game lists for this vehicle. On at once, as in a mod shop.");
    size_t more = 0;
    for (uint32_t item : modelParts(g_slot)) more += std::find(parts.begin(), parts.end(), item) == parts.end() ? 1 : 0;
    if (parts.empty()) {
        if (g_everything) {
            for (uint32_t item : modelParts(g_slot))
                partRow(m, g_slot, item, true, "A part of one of this model's other versions. Put on with the game's own add routine.");
            if (!more) {
                readCatalog();
                const auto it = g_bySlot.find(g_slot);
                if (g_catalogState == 2 && it != g_bySlot.end() && !it->second.empty()) {
                    std::vector<std::pair<std::string, uint32_t>> rows;
                    for (uint32_t item : it->second) rows.emplace_back(itemName(item), item);
                    std::sort(rows.begin(), rows.end());
                    for (size_t i = 0; i < rows.size() && i < 300; ++i)
                        partRow(m, g_slot, rows[i].second, true, "A part from the game's catalog. Put on with the game's own add routine.");
                } else {
                    m.info("No parts listed", c.readable ? "The game lists no part for this slot on this vehicle." :
                           "The parts list is read from the game: build 1.0.2.1 only.");
                }
            }
            more = 0;
        } else {
            m.info("No parts listed", c.readable ? "The game lists no part for this slot on this vehicle." :
                   "The parts list is read from the game: build 1.0.2.1 only.");
        }
    }
    if (g_everything && more)
        m.link("Parts for This Vehicle", g_moreParts, "Parts made for this model that its kit doesn't sell here: from its "
               "police, taxi, service and special versions (light bars, bumpers, liveries...). Put on with the game's own "
               "add routine.")
            .val([more] { return countText(more); })
            .exp();
    if (g_everything)
        m.link("Every Part in the Game", g_everyPart, "Every part the game has for this slot, from every vehicle. Parts made for "
               "another model may not show on this one, or sit in the wrong place. Search to narrow the list.",
               [] { ui::get(g_everyPart).filter.clear(); })
            .exp();
}

void buildMoreParts(ui::Menu& m) {
    g_unnamedOnPage = 0;
    const Car& c = car(false);
    m.title = slotName(g_slot);
    if (!game::exists(c.v)) { m.info("Get in a vehicle", ""); return; }
    const std::vector<uint32_t>& parts = listed(g_slot);
    for (uint32_t item : modelParts(g_slot))
        if (std::find(parts.begin(), parts.end(), item) == parts.end())
            partRow(m, g_slot, item, true, "A part of one of this model's other versions. Put on with the game's own add routine.");
}

void buildEveryPart(ui::Menu& m) {
    g_unnamedOnPage = 0;
    const Car& c = car(false);
    m.title = slotName(g_slot);
    m.action("Search...", "Type part of a name (\"carbon\", \"stage\", \"drift\").", [] {
         ui::textInput(i18n::tr("Search parts:"), ui::get(g_everyPart).filter, [](const std::string& s) {
             ui::get(g_everyPart).filter = util::trim(s);
             ui::refresh();
         });
     })
        .val([] { return ui::get(g_everyPart).filter.empty() ? i18n::tr("(type)") : "\"" + ui::get(g_everyPart).filter + "\""; });
    if (!game::exists(c.v)) { m.info("Get in a vehicle", ""); return; }
    readCatalog();
    if (g_catalogState < 0) { m.info("Catalog", "The game's mod item catalog is read from memory: build 1.0.2.1 only.", [] { return i18n::tr("unavailable"); }); return; }
    if (g_catalogState == 1) {
        m.info("Reading the game's catalog...", "Once, a moment the first time.",
               [] { return util::fmt("%zu%%", g_catalog.empty() ? size_t(0) : g_classifyAt * 100 / g_catalog.size()); });
        return;
    }
    const auto it = g_bySlot.find(g_slot);
    if (it == g_bySlot.end() || it->second.empty()) { m.info("No parts", "The game's catalog has no part for this slot."); return; }
    const std::string f = util::lower(m.filter);
    std::vector<std::pair<std::string, uint32_t>> rows;
    for (uint32_t item : it->second) {
        const std::string n = itemName(item);
        if (!f.empty() && util::lower(n).find(f) == std::string::npos) continue;
        rows.emplace_back(n, item);
    }
    std::sort(rows.begin(), rows.end());
    constexpr size_t kMax = 800;
    m.info("Parts", "In this slot, in the whole game (named ones first by name).", [n = rows.size()] { return util::fmt("%zu", n); });
    for (size_t i = 0; i < rows.size() && i < kMax; ++i)
        partRow(m, g_slot, rows[i].second, true, "A part from the game's catalog. Put on with the game's own add routine.");
    if (rows.size() > kMax) m.info("More", "Search to narrow the list.", [n = rows.size() - kMax] { return util::fmt("+%zu", n); });
}

// A group's slots: only slots with actual listed parts for this vehicle (unless Show Every Slot is on).
bool corePerformanceSlot(uint32_t s) {
    static const uint32_t core[] = {
        0x1324C9DAu,  // Engine
        0x3A25339Au,  // Brakes
        0x03BC4FB4u,  // Transmission
        0xE6DE018Fu,  // Suspension
        0xFB1F80FFu,  // Engine Tune
        0xDA2AA669u,  // Induction
        0xBA5DEDEEu,  // Air Intakes
        0xCF237743u   // Nitrous / Boost
    };
    for (uint32_t c : core) if (c == s) return true;
    return false;
}

std::vector<uint32_t> groupSlots(int g) {
    std::vector<uint32_t> out;
    load();
    if (g == kAdvanced && !g_everything) return out;
    for (const SlotInfo& s : g_slots) {
        if (groupOf(s.hash) != g) continue;
        if (tires::neverOffered(s.hash) || (tires::pieceOfSet(s.hash) && listed(s.hash).empty())) continue;
        if (g == 0 && !g_everything && !corePerformanceSlot(s.hash)) continue;
        if (g_everything) {
            out.push_back(s.hash);
        } else if (hasSlot(s.hash)) {
            const auto& lst = listed(s.hash);
            size_t usable = 0;
            for (uint32_t item : lst) if (partFitsCar(g_car.v, item)) ++usable;
            if (usable >= 2) out.push_back(s.hash);
        }
    }
    if (g_everything && g == kAdvanced) {
        for (uint32_t s : g_car.slots)
            if (!g_slotIndex.count(s) && !tires::neverOffered(s) && !tires::pieceOfSet(s)) out.push_back(s);
    }
    return out;
}

void slotLinks(ui::Menu& m, std::vector<uint32_t> slots) {
    // Slots with parts the game lists first (in the Mod Shop's order), the rest after them.
    std::stable_sort(slots.begin(), slots.end(), [](uint32_t a, uint32_t b) { return !listed(a).empty() && listed(b).empty(); });
    for (uint32_t s : slots) {
        const int64_t cur = readSlot(g_car.v, s);
        const size_t n = listed(s).size();
        std::string desc = hasSlot(s) ? util::fmt(i18n::tr("%zu parts listed for this vehicle.").c_str(), n)
                                      : i18n::tr("This vehicle doesn't list this slot: parts may go on without "
                                                 "showing.");
        m.link(slotName(s), g_slotPage, desc, [s] { g_slot = s; })
            .val([cur, n] { return cur > 0 ? itemName(uint32_t(cur)) : (n > 0 ? util::fmt("%zu", n) : std::string()); });
        if (!hasSlot(s)) m.exp();
    }
}

void buildGroup(ui::Menu& m) {
    const Car& c = car(true);
    m.title = kGroups[g_group];
    if (!game::exists(c.v)) { m.info("Get in a vehicle", "The Mod Shop shows the vehicle you're in."); return; }
    const std::vector<uint32_t> slots = groupSlots(g_group);
    if (slots.empty()) m.info("Nothing here", "This vehicle has no slot of this kind (Show Every Slot lists the ones it doesn't have).");
    slotLinks(m, slots);
}

void buildWheels(ui::Menu& m) {
    const Car& c = car(true);
    if (!game::exists(c.v)) { m.info("Get in a vehicle", "Rims, tires, sizes, camber and stance of the vehicle you're in."); return; }
    m.info(carName(), c.readable ? "The vehicle you're in." : "The parts list is read from the game: build 1.0.2.1 only.");
    slotLinks(m, groupSlots(kWheels));
    m.toggle("Bulletproof Tires", &g_bulletproof, "Your vehicle's tires can't burst (any vehicle you get into while "
             "this is on).", [] {
         const Vehicle v = game::vehicle();
         if (!g_bulletproof && game::exists(v)) VEHICLE::SET_VEHICLE_TYRES_CAN_BURST(v, TRUE);
     })
        .action("Fix Tires", "Repairs every tire.", [] {
            const Vehicle v = game::vehicle();
            if (!game::exists(v)) return util::notify("Get in a vehicle first");
            for (int t = 0; t < tires::kCount; ++t) VEHICLE::SET_VEHICLE_TYRE_FIXED(v, t);
            util::notify("Tires fixed");
        })
        .toggle("Show Every Slot", &g_everything, "Also the wheel and tire slots this vehicle doesn't list, and "
                "Every Part in the Game. These skip the shop's check, so some may not show.", [] { ui::refresh(); })
        .exp();
}

void buildRoot(ui::Menu& m) {
    load();
    const Car& c = car(true);
    if (!game::exists(c.v)) {
        m.info("Get in a vehicle", "The Mod Shop changes the vehicle you're in: get in one to see its slots and "
               "parts.");
        return;
    }
    if (g_missing)
        m.info("vehicle_parts.txt is missing", "Copy KastCity's whole data folder into mods\\KastCity (not only "
               "KastCity.asi). Without it the Mod Shop can't name or group parts.");
    m.info(carName(), c.readable ? util::fmt(i18n::tr("%zu slots read from the game.").c_str(), c.slots.size())
                                 : i18n::tr("The parts list is read from the game: build 1.0.2.1 only."));
    m.action("Full Upgrade", "The best engine, brakes, gearbox, suspension and intake the game lists for this "
             "vehicle. Its looks stay the same.", [] { fullUpgrade(); })
        .action("Back to Stock", "Puts back every part KastCity changed on this vehicle (the last six vehicles you changed).",
                [] { backToStock(); })
        .action("Random Look", "A random part in every body, rim, tire, livery and light slot. Press again for "
                "another; Back to Stock undoes it.", [] { randomLook(); });
    for (int g = 0; g < kGroupCount; ++g) {
        if (g == kAdvanced && !g_everything) continue;
        const size_t n = groupSlots(g).size();
        if (!n && !g_everything) continue;
        if (g == kWheels) {
            m.link(kGroups[g], g_wheels, "Rims, tires, wheel size, width, camber, ride height, tire grip, brakes and "
                   "more; Bulletproof Tires.")
                .val([n] { return countText(n); });
            continue;
        }
        m.link(kGroups[g], g_groupPage, util::fmt(i18n::tr("%zu slots on this vehicle.").c_str(), n), [g] { g_group = g; })
            .val([n] { return countText(n); });
        if (g == 0) m.exp();
    }
    m.toggle("Show Every Slot", &g_everything, "Also the slots this vehicle doesn't list, so any part can go on any "
             "car. These skip the shop's check, so some may not show.", [] { ui::refresh(); })
        .exp();
}
}  // namespace

// ---- shared ---------------------------------------------------------------------------------------------------------
std::string slotName(uint32_t slot) {
    load();
    const auto it = g_slotIndex.find(slot);
    return it == g_slotIndex.end() ? util::fmt(i18n::tr("Slot %08X").c_str(), slot) : i18n::tr(g_slots[it->second].name);
}

std::string partName(uint32_t item) {
    load();
    const auto it = g_parts.find(item);
    return it == g_parts.end() ? util::fmt(i18n::tr("Part %08X").c_str(), item) : it->second;
}

const std::vector<Kit>& kitsOf(const std::string& model) {
    static const std::vector<Kit> none;
    load();
    const auto it = g_kits.find(util::lower(model));
    return it == g_kits.end() ? none : it->second;
}

std::vector<uint32_t> knownSlots() {
    load();
    std::vector<uint32_t> out;
    for (const SlotInfo& s : g_slots) out.push_back(s.hash);
    return out;
}

int64_t readSlot(const Vehicle& v, uint32_t slot) {
    uint32_t item = 0;
    if (const vmods::Info* in = infoOf(v))
        if (vmods::slot(*in, slot, &item)) return item;
    if (!game::nativeOk(kGetSlot)) return -1;
    const uint32_t r = vh::invoke<uint32_t>(kGetSlot, v, uint64_t(slot));
    return r == slot ? -1 : int64_t(r);
}

void forgetCar() { g_info = InfoCache{}; }

void beginBatch(const std::string& what) { g_batches.push_back({g_openBatch = g_nextBatch++, what, 0, 0, 0}); }
void endBatch() {
    for (size_t i = 0; i < g_batches.size(); ++i)
        if (g_batches[i].id == g_openBatch && g_batches[i].total == 0) g_batches.erase(g_batches.begin() + long(i));
    g_openBatch = 0;
}

void fit(const Vehicle& v, uint32_t slot, uint32_t item, bool anyPart) {
    if (!game::exists(v)) return;
    if (!item && (slot == kRimsSlot || slot == kWheelsSlot)) return;  // never strip wheels off
    const int64_t cur = readSlot(v, slot);
    if (cur == int64_t(item)) return;
    rememberStock(v, slot, cur);
    partsChange(v, ofWheel(slot));
    bool added = false;
    const char* how = "removed";
    if (apiParts()) {
        if (item) {
            added = api().add(v, item) != FALSE;
            how = added ? "ViceHook add" : "fit native";
            if (!added) {
                if (anyPart) added = gameAdd(v, item);
                if (!added) nativeFit(v, item);
            }
        } else if (cur > 0) {
            if (!api().remove(v, uint32_t(cur))) nativeRemove(v, uint32_t(cur));
            how = "ViceHook remove";
        }
    } else {
        if (cur > 0) nativeRemove(v, uint32_t(cur));
        if (item) {
            if (anyPart) added = gameAdd(v, item);
            if (!added) nativeFit(v, item);
            how = added ? "the game's add" : "fit native";
        }
    }
    util::log("mod shop: %s %s: %08llX -> %08X (%s)", slotName(slot).c_str(), item ? partName(item).c_str() : "off",
              (unsigned long long)(cur < 0 ? 0 : cur), item, how);
    std::vector<uint32_t> alts;
    if (item && !anyPart && vshop::named(item) && g_car.v == v) {
        const std::string want = util::lower(partName(item));
        for (uint32_t cand : listed(slot)) {
            if (cand != item && vshop::named(cand) && util::lower(partName(cand)) == want) alts.push_back(cand);
        }
    }
    g_pending.push_back({v, slot, item, util::now() + 0.4, added || !item, g_openBatch, std::move(alts)});
    for (Batch& b : g_batches) if (b.id == g_openBatch) ++b.total;
    if (g_cur.v == v && g_cur.slot == slot) g_cur.at = 0;  // the page reads it again
    g_info.at = 0;
}

int buildMenu() {
    if (g_root >= 0) return g_root;
    g_root = ui::create("Mod Shop", "vehicle_shop");
    g_groupPage = ui::create("Mod Shop", "vehicle_shop");
    g_slotPage = ui::create("Slot", "vehicle_shop");
    g_moreParts = ui::create("Parts for This Vehicle", "vehicle_shop");
    g_everyPart = ui::create("Every Part in the Game", "vehicle_shop");
    g_wheels = ui::create("Wheels & Tires", "vehicle_wheels");
    for (int id : {g_root, g_groupPage, g_slotPage, g_moreParts, g_everyPart}) ui::get(id).remember = false;
    ui::get(g_wheels).rememberAs = "vehicle_shop";
    ui::get(g_root).rebuild = buildRoot;
    ui::get(g_groupPage).rebuild = buildGroup;
    ui::get(g_slotPage).rebuild = buildSlot;
    ui::get(g_moreParts).rebuild = buildMoreParts;
    ui::get(g_everyPart).rebuild = buildEveryPart;
    ui::get(g_wheels).rebuild = buildWheels;
    return g_root;
}

int wheelsMenu() {
    buildMenu();
    return g_wheels;
}

void tick(double now) {
    if (g_catalogState == 1) {  // the catalog by the game's slot native, a thousand a frame
        for (int k = 0; k < 1000 && g_classifyAt < g_catalog.size(); ++k, ++g_classifyAt) {
            const uint32_t h = g_catalog[g_classifyAt].hash;
            const uint32_t s = vh::invoke<uint32_t>(kItemSlot, uint64_t(h));
            if (s && s != h) g_bySlot[s].push_back(h);
        }
        if (g_classifyAt >= g_catalog.size()) {
            g_catalogState = 2;
            util::log("mod shop: catalog read by the slot native: %zu slots", g_bySlot.size());
            if (ui::isOpen() && ui::currentMenu() == g_everyPart) ui::refresh();
        }
    }
    for (size_t i = 0; i < g_pending.size();) {
        Pending& p = g_pending[i];
        if (now < p.at) { ++i; continue; }
        if (!game::exists(p.v)) {
            finish(p.batch, false);
            g_pending.erase(g_pending.begin() + long(i));
            continue;
        }
        const int64_t got = readSlot(p.v, p.slot);
        const bool took = p.item ? got == int64_t(p.item) : got <= 0;
        if (!took && p.item && !p.added && gameAdd(p.v, p.item)) {  // the native refused it: the game's add, once
            util::log("mod shop: %s: %08X wasn't taken by the fit native (the slot holds %08llX): the game's add instead",
                      slotName(p.slot).c_str(), p.item, (unsigned long long)got);
            p.added = true;
            p.at = now + 0.4;
            ++i;
            continue;
        }
        if (!took && !p.alts.empty()) {
            const uint32_t nextItem = p.alts.front();
            p.alts.erase(p.alts.begin());
            p.item = nextItem;
            p.added = false;
            nativeFit(p.v, nextItem);
            p.at = now + 0.4;
            ++i;
            continue;
        }
        if (!took) {
            util::log("mod shop: %s: %s (%08X) didn't show in its slot (it holds %08llX)", slotName(p.slot).c_str(),
                      partName(p.item).c_str(), p.item, (unsigned long long)got);
            if (!p.batch && !g_saidRefused) {
                g_saidRefused = true;  // once a session: the log has every one
                util::notify("The game didn't take %s on this vehicle (some parts and vehicles can't be changed)", partName(p.item).c_str());
            }
        }
        finish(p.batch, took);
        g_pending.erase(g_pending.begin() + long(i));
        if (ui::isOpen()) g_cur.at = 0;
    }
    repairWheels(now);
    // Bulletproof Tires, on whatever you drive (twice a second).
    static double s_next = 0;
    if (g_bulletproof && now >= s_next) {
        s_next = now + 0.5;
        const Vehicle v = game::vehicle();
        if (game::exists(v)) VEHICLE::SET_VEHICLE_TYRES_CAN_BURST(v, FALSE);
    }
}

uint32_t slotOf(uint32_t item) {
    if (!item || !game::nativeOk(kItemSlot)) return 0;
    return vh::invoke<uint32_t>(kItemSlot, uint64_t(item));
}
bool named(uint32_t item) {
    load();
    return g_parts.count(item) > 0;
}
int fitByHash(uint32_t item) {
    const uint32_t slot = slotOf(item);
    if (!slot) return 0;
    const Vehicle v = game::vehicle();
    if (!game::exists(v)) return -1;
    fit(v, slot, item, true);
    return 1;
}
std::vector<std::pair<uint32_t, std::string>> findParts(const std::string& text, size_t most) {
    load();
    std::vector<std::pair<uint32_t, std::string>> out;
    std::vector<std::string> words;
    for (const std::string& w : util::split(util::lower(util::trim(text)), ' ')) if (!w.empty()) words.push_back(w);
    if (words.empty()) return out;
    for (const auto& [item, name] : g_parts) {
        const std::string l = util::lower(name);
        bool all = true;
        for (const std::string& w : words) if (l.find(w) == std::string::npos) { all = false; break; }
        if (all) out.emplace_back(item, name);
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
    if (out.size() > most) out.resize(most);
    return out;
}
}  // namespace vshop

// === KastCity Unit: autodrive ===
namespace vautodrive {
namespace {
// GTA V driving-style flags (the task's int). Unverified in GTA VI: if a style misbehaves, the log line says which.
// GTA V's bits used here: 256 go off-road when avoiding, 512 drive into oncoming traffic, 262144 use shortcut links,
// 2097152 use switched-off nodes (dirt tracks, closed roads), 4194304 prefer a navmesh route (across open ground).
struct Style { const char* name; int flags; float aggression; bool road; };
const Style kStyles[] = {
    {"Calm (obeys traffic)", 786603, 0.0f, true},                        // stops at lights, keeps to its lane
    {"Fast (avoids traffic)", 786468, 0.5f, true},                       // overtakes and goes round traffic, ignores lights
    {"Aggressive (rushed)", 1074528293 | 256 | 512 | 2097152, 1.0f, true},  // as fast as it can, cuts through, dirt tracks too
    {"Off-Road (shortest way)", 786468 | 256 | 512 | 2097152 | 4194304, 1.0f, false},  // straight at it, across fields
};
constexpr int kStyleCount = int(sizeof kStyles / sizeof *kStyles);
constexpr float kArrive = 15.f;      // metres (flat) from the destination: you're there (cars, boats)
constexpr float kArriveAir = 60.f;   // aircraft: close enough to land / hand back
constexpr float kSlowDown = 80.f;    // the last stretch: no faster than kSlowKmh
constexpr int kSlowKmh = 40;
constexpr int kPlaneMinKmh = 250;    // below this a plane stalls
constexpr float kRetarget = 25.f;    // the waypoint moved this far: go to the new one
constexpr float kSnapMax = 120.f;    // a road node further than this from the target isn't used
constexpr double kCheckEvery = 0.25;
constexpr double kGrace = 1.0;       // driving keys are ignored this long after the start (the key that started it)
// Standing still this long while far away: back up, then the task again. Calm waits at red lights and in traffic, so it
// gets much longer (4 s backed it up at every light in the first test).
constexpr double kStuckAfter = 8.0;
constexpr double kStuckAfterCalm = 25.0;
constexpr double kReverseFor = 1.5;
constexpr double kQueueMax = 45.0;  // behind another vehicle: waited this long, the task is given again (no reversing)
constexpr int kMaxRetries = 5;
constexpr double kLandFor = 40.0;    // a helicopter gets this long to land

constexpr uint64_t kClosestNode = 0x34DBCCABDC3002B3ull;
constexpr uint64_t kDriverAbility = 0xFBD03A3C4E6A0057ull;
constexpr uint64_t kDriverAggression = 0x35EFB1C358CE09F7ull;
constexpr uint64_t kWander = 0x62CC82FFB7FEBD6Aull;
constexpr uint64_t kBoatMission = 0xED8319C0EA379FECull;
constexpr uint64_t kHeliMission = 0x785D414B252FD61Eull;
constexpr uint64_t kPlaneMission = 0xAB17C477DC8FC32Eull;
constexpr int kMissionGoto = 4, kMissionLand = 20;  // GTA V's eVehicleMission

enum class Kind { Car, Boat, Heli, Plane };
enum class Target { Waypoint, Fixed, Wander };
enum class Phase { Off, Driving, Reversing, Stopping, Landing };

Phase g_phase = Phase::Off;
Kind g_kind = Kind::Car;
Target g_target = Target::Waypoint;
std::string g_label;                       // the place's name (Fixed)
int g_speedKmh = 90;
int g_style = 0;
int g_savedSpeed = -1, g_savedStyle = -1;  // what settings.ini has
bool g_loaded = false;
bool g_slow = false;                       // on the last stretch (cruise speed lowered)
Vehicle g_car;
Vector3 g_wp{};                            // the target: the waypoint or the place
Vector3 g_dest{};                          // where the task goes: the road node nearest it (cars), else the target
double g_next = 0, g_since = 0, g_stillSince = -1, g_phaseUntil = 0;
int g_retries = 0;
std::string g_query;                       // Drive to a Place: what you typed
int g_savedMenu = -1, g_placesMenu = -1;

std::wstring iniPath() { return util::dataDir() + L"settings.ini"; }

void loadSettings() {
    if (g_loaded) return;
    g_loaded = true;
    util::Ini ini;
    if (ini.load(iniPath())) {
        g_speedKmh = std::max(30, std::min(200, ini.geti("auto_drive_speed", g_speedKmh)));
        g_style = std::max(0, std::min(kStyleCount - 1, ini.geti("auto_drive_style", g_style)));
    }
    g_savedSpeed = g_speedKmh;
    g_savedStyle = g_style;
}

void saveSettings() {
    if (g_speedKmh == g_savedSpeed && g_style == g_savedStyle) return;
    util::Ini ini;
    ini.load(iniPath());  // keep everything else
    ini.seti("auto_drive_speed", g_speedKmh);
    ini.seti("auto_drive_style", g_style);
    if (ini.save(iniPath(), "# KastCity settings (written by the menu; safe to edit while the game is closed)\n")) {
        g_savedSpeed = g_speedKmh;
        g_savedStyle = g_style;
        settingsm::save();  // puts settings.ini's own header back (it keeps the auto_drive_* keys)
    }
}

const Style& style() { return kStyles[std::max(0, std::min(g_style, kStyleCount - 1))]; }

float flatDist(Vector3 a, Vector3 b) {
    const float dx = a.x - b.x, dy = a.y - b.y;
    return std::sqrt(dx * dx + dy * dy);
}

bool driving(const Ped& me, const Vehicle& v) {
    return game::exists(v) && VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, -1) == me;
}

bool waypointNow(Vector3* out) {
    if (!HUD::IS_WAYPOINT_ACTIVE()) return false;
    *out = MAP::_GET_WAYPOINT_COORDS();
    return std::isfinite(out->x) && std::isfinite(out->y);
}

// What the vehicle is, from KastCity's model list (its category) and the game's boat check.
Kind kindOf(const Vehicle& v) {
    const uint64_t key = game::modelOf(v);
    if (const models::Model* m = models::find(models::VEHICLES, key)) {
        if (m->category == "Helicopters") return Kind::Heli;
        if (m->category == "Planes") return Kind::Plane;
        if (m->category == "Boats") return Kind::Boat;
    }
    if (game::modelIsBoat(key)) return Kind::Boat;
    return Kind::Car;
}

const char* kindName(Kind k) {
    switch (k) {
        case Kind::Boat: return "Boat";
        case Kind::Heli: return "Helicopter";
        case Kind::Plane: return "Plane";
        default: return "Car";
    }
}

bool air() { return g_kind == Kind::Heli || g_kind == Kind::Plane; }

// The road node nearest the target (the drive task keeps to roads: a point off them it can't reach). The waypoint's
// height is often 0 (the map has none), so the probe tries it at the car's height too.
Vector3 roadNear(const Vector3& wp, float carZ) {
    if (!game::nativeOk(kClosestNode)) return wp;
    Vector3 best = wp;
    float bestD = kSnapMax;
    for (float z : {wp.z, carZ}) {
        alignas(16) float pos[8] = {};
        alignas(16) float hdg[4] = {};
        const Vector3 probe = game::vec(wp.x, wp.y, z);
        if (!PATHFIND::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING(probe, reinterpret_cast<Any>(pos), reinterpret_cast<Any>(hdg), 1, 3.0f, FALSE))
            continue;
        if (!std::isfinite(pos[0]) || !std::isfinite(pos[1]) || !std::isfinite(pos[2])) continue;
        const Vector3 node = game::vec(pos[0], pos[1], pos[2]);
        const float d = flatDist(node, wp);
        if (d < bestD) bestD = d, best = node;
    }
    return best;
}

float cruise() {
    int kmh = g_slow ? std::min(g_speedKmh, kSlowKmh) : g_speedKmh;
    if (g_kind == Kind::Plane) kmh = std::max(kmh, kPlaneMinKmh);
    return float(kmh) / 3.6f;
}

float arriveAt() { return air() ? kArriveAir : kArrive; }

void giveTask(const Ped& me, const Vehicle& v) {
    const Style& s = style();
    const float speed = cruise();
    const Vector3 zero{};
    if (game::nativeOk(kDriverAbility)) PED::SET_DRIVER_ABILITY(me, 1.0f);
    if (game::nativeOk(kDriverAggression)) PED::SET_DRIVER_AGGRESSIVENESS(me, s.aggression);
    if (air() || g_kind == Kind::Boat) VEHICLE::SET_VEHICLE_ENGINE_ON(v, TRUE, TRUE, FALSE);
    if (g_target == Target::Wander) {
        TASK::TASK_VEHICLE_DRIVE_WANDER(me, v, speed, Hash(s.flags), FALSE);
        TASK::SET_DRIVE_TASK_CRUISE_SPEED(me, speed);
        util::log("autodrive: cruising around at %.0f km/h, style %s (%d)", speed * 3.6f, s.name, s.flags);
        return;
    }
    switch (g_kind) {
        case Kind::Boat:
            TASK::TASK_BOAT_MISSION(me, v, Entity(), Entity(), g_dest, kMissionGoto, speed, Hash(s.flags), arriveAt() * 0.5f, 0);
            break;
        case Kind::Heli:
            // GTA V: mission, speed, radius, heading (-1: any), max height, min height, slow-down distance / flags.
            TASK::TASK_HELI_MISSION(me, v, Entity(), Entity(), g_dest, kMissionGoto, speed, 20.f, -1.f, 150, 40.f, 0, zero, zero);
            break;
        case Kind::Plane:
            TASK::TASK_PLANE_MISSION(me, v, Entity(), Entity(), game::vec(g_dest.x, g_dest.y, g_dest.z + 150.f), kMissionGoto, speed,
                                     50.f, -1.f, 300, zero, zero);
            break;
        default:
            TASK::TASK_VEHICLE_DRIVE_TO_COORD(me, v, g_dest, speed, 1, 0, s.flags, kArrive * 0.5f, -1.f);
            TASK::SET_DRIVE_TASK_DRIVING_STYLE(me, Hash(s.flags));
            TASK::SET_DRIVE_TASK_CRUISE_SPEED(me, speed);
            break;
    }
    util::log("autodrive: %s to %.0f, %.0f, %.0f (target %.0f, %.0f) at %.0f km/h, style %s (%d)", kindName(g_kind), g_dest.x, g_dest.y,
              g_dest.z, g_wp.x, g_wp.y, speed * 3.6f, s.name, s.flags);
}

void setTarget(const Vector3& wp, const Vector3& carAt) {
    g_wp = wp;
    g_dest = g_kind == Kind::Car && style().road ? roadNear(wp, carAt.z) : wp;
    g_slow = false;
}

void end(const char* why) {
    if (g_phase == Phase::Off) return;
    g_phase = Phase::Off;
    const Ped me = game::me();
    if (game::exists(me)) TASK::CLEAR_PED_TASKS(me, FALSE, FALSE);  // not _IMMEDIATELY: that would pull you out of the seat
    g_car = Vehicle();
    if (why && *why) util::notify(why);
}

// Another vehicle within 4.5 m of this point (the spot just ahead of or behind the car).
bool vehicleNear(const Vector3& p) {
    for (const Vehicle& o : game::nearbyVehicles(25.f, 24))
        if (game::dist(game::coords(o), p) < 4.5f) return true;
    return false;
}

// You're driving: a driving key, or on a pad the left stick or either trigger.
bool driveKeyDown() {
    static const int keys[] = {'W', 'A', 'S', 'D', VK_SPACE, VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT};
    for (int k : keys) if (ui::keyDown(k)) return true;
    util::Pad pad{};
    if (util::padState(&pad)) {
        constexpr int kStick = 16000, kTrigger = 60;  // well past the dead zone: a resting stick or finger isn't driving
        if (std::abs(int(pad.lx)) > kStick || std::abs(int(pad.ly)) > kStick || pad.leftTrigger > kTrigger || pad.rightTrigger > kTrigger)
            return true;
    }
    return false;
}

// Speed or style changed in the menu: at once while driving.
void applyChange() {
    saveSettings();
    if (g_phase != Phase::Driving) return;
    const Ped me = game::me();
    const Vehicle v = game::vehicle();
    if (!game::exists(me) || !driving(me, v)) return;
    giveTask(me, v);
}

// Every start goes through here: the checks, then the task.
void begin(Target t, const Vector3& to, const std::string& label) {
    loadSettings();
    const Ped me = game::me();
    const Vehicle v = game::vehicle();
    if (!v.valid() || !driving(me, v)) return util::notify("Get in the driver's seat first");
    g_kind = kindOf(v);
    if (t == Target::Wander && g_kind != Kind::Car) return util::notify("Cruise Around works in cars only");
    if (g_kind == Kind::Heli && !game::nativeOk(kHeliMission)) return util::notify("%s: not available in this game build", i18n::tr(kindName(g_kind)).c_str());
    if (g_kind == Kind::Plane && !game::nativeOk(kPlaneMission)) return util::notify("%s: not available in this game build", i18n::tr(kindName(g_kind)).c_str());
    if (g_kind == Kind::Boat && !game::nativeOk(kBoatMission)) return util::notify("%s: not available in this game build", i18n::tr(kindName(g_kind)).c_str());
    if (t == Target::Wander && !game::nativeOk(kWander)) return util::notify("%s: not available in this game build", i18n::tr("Cruise Around").c_str());
    const Vector3 at = game::coords(v);
    if (t != Target::Wander && flatDist(at, to) < arriveAt()) return util::notify("You're already there");
    if (active()) TASK::CLEAR_PED_TASKS(me, FALSE, FALSE);
    g_target = t;
    g_label = label;
    if (t != Target::Wander) setTarget(to, at);
    g_car = v;
    g_phase = Phase::Driving;
    g_since = util::now();
    g_next = 0;
    g_stillSince = -1;
    g_retries = 0;
    giveTask(me, v);
    std::string key = ui::keyName(ui::hotkey(ui::Hotkey::AutoDrive));
    if (key.empty()) key = i18n::tr("Stop Auto Drive");  // no hotkey picked
    if (t == Target::Wander)
        util::notify("Cruise Around: on (%d km/h). A driving key or %s takes over", g_speedKmh, key.c_str());
    else
        util::notify("Auto Drive: on the way (%d km/h, %.1f km). A driving key or %s takes over", int(cruise() * 3.6f + 0.5f),
                     flatDist(at, g_dest) / 1000.f, key.c_str());
}

// Where you are: the vehicle you're in, else you.
Vector3 here() {
    const Vehicle v = game::vehicle();
    return v.valid() ? game::coords(v) : game::coords(game::me());
}

// Aircraft at the end: a helicopter lands, a plane is handed back to you in the air.
void arrive(const Ped& me, const Vehicle& v, double now) {
    if (g_kind == Kind::Heli) {
        TASK::TASK_HELI_MISSION(me, v, Entity(), Entity(), g_dest, kMissionLand, 10.f, 10.f, -1.f, 0, 0.f, 0, Vector3{}, Vector3{});
        g_phase = Phase::Landing;
        g_phaseUntil = now + kLandFor;
        util::notify("Auto Drive: landing");
        return;
    }
    if (g_kind == Kind::Plane) return end("Auto Drive: you're there: take the controls");
    TASK::CLEAR_PED_TASKS(me, FALSE, FALSE);
    g_phase = Phase::Stopping;
    g_phaseUntil = now + 4.0;
}
}  // namespace

bool active() { return g_phase != Phase::Off; }

void start() {
    Vector3 wp;
    if (!waypointNow(&wp)) return util::notify("No waypoint set: put one on the map first");
    begin(Target::Waypoint, wp, "");
}

void stop() { end("Auto Drive stopped"); }
void reset() { end(""); }  // Turn Everything Off, Unload: quietly

void toggle() {
    if (active()) stop();
    else start();
}

void tick(double now) {
    loadSettings();
    if (ui::hotkeyPressed(ui::Hotkey::AutoDrive)) toggle();
    if (g_phase == Phase::Off) return;
    // Your own keys take over at once (every frame, not only on the checks below), unless the menu has them.
    if (now - g_since > kGrace && !ui::isOpen() && driveKeyDown()) return end("Auto Drive off: you're driving");
    if (now < g_next) return;
    g_next = now + (g_phase == Phase::Driving || g_phase == Phase::Landing ? kCheckEvery : 0.1);

    const Ped me = game::me();
    if (!game::exists(me) || PED::IS_PED_DEAD_OR_DYING(me, TRUE)) return end("");
    const Vehicle v = game::vehicle();
    if (v != g_car || !driving(me, v)) return end("Auto Drive off: you left the driver's seat");
    const float speed = ENTITY::GET_ENTITY_SPEED(v);

    if (g_phase == Phase::Stopping) {  // rolling to a stop at the end
        if (speed < 1.0f || now > g_phaseUntil) {
            VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, 0.f, FALSE);
            if (g_label.empty()) return end("Auto Drive: you've arrived");
            end("");
            return util::notify("Auto Drive: you've arrived at %s", g_label.c_str());
        }
        VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, speed * 0.75f, FALSE);
        return;
    }
    if (g_phase == Phase::Landing) {  // a helicopter setting down
        if ((ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(v, TRUE) < 2.f && speed < 1.f) || now > g_phaseUntil)
            return end("Auto Drive: you've arrived");
        return;
    }
    if (g_phase == Phase::Reversing) {  // backing out of where it got stuck
        if (now < g_phaseUntil && !vehicleNear(game::offset(v, 0.f, -5.5f, 0.f))) {
            VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, -4.f, FALSE);
            return;
        }
        VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, 0.f, FALSE);
        g_phase = Phase::Driving;
        g_stillSince = -1;
        giveTask(me, v);
        return;
    }

    const Vector3 at = game::coords(v);
    if (g_target == Target::Waypoint) {
        Vector3 wp;
        if (!waypointNow(&wp)) {
            // The game clears a waypoint you reach: near the end that's an arrival, not a waypoint taken away.
            if (std::min(flatDist(at, g_dest), flatDist(at, g_wp)) < kSlowDown) return arrive(me, v, now);
            return end("Auto Drive off: the waypoint was removed");
        }
        if (flatDist(wp, g_wp) > kRetarget) {  // a new waypoint: go there instead
            setTarget(wp, at);
            g_retries = 0;
            g_stillSince = -1;
            giveTask(me, v);
            util::notify("Auto Drive: new waypoint");
            return;
        }
    }
    if (g_target != Target::Wander) {
        const float left = std::min(flatDist(at, g_dest), flatDist(at, g_wp));
        if (left < arriveAt()) return arrive(me, v, now);
        if (!air() && !g_slow && left < kSlowDown && g_speedKmh > kSlowKmh) {  // the last stretch
            g_slow = true;
            TASK::SET_DRIVE_TASK_CRUISE_SPEED(me, cruise());
        }
    }
    // Standing still. Waiting behind another vehicle (a red light, a queue) isn't stuck: the timer only runs with nothing
    // just ahead, and then it backs up only when nothing is just behind (it backed into the car behind at red lights in
    // testing); otherwise it only gives the task again. After kMaxRetries in a row, give up. Aircraft: the task again.
    if (speed < 0.5f) {
        const bool ahead = !air() && vehicleNear(game::offset(v, 0.f, 6.5f, 0.f));
        if (g_stillSince < 0 || (ahead && now - g_stillSince < kQueueMax)) {
            if (g_stillSince < 0) g_stillSince = now;
            if (ahead) return;
        }
        const double wait = air() ? kStuckAfter * 2 : ahead ? kQueueMax : g_style == 0 ? kStuckAfterCalm : kStuckAfter;
        if (now - g_stillSince > wait) {
            if (++g_retries > kMaxRetries) return end("Auto Drive off: the car isn't moving (no road route?)");
            const bool behind = !air() && vehicleNear(game::offset(v, 0.f, -6.5f, 0.f));
            util::log("autodrive: standing still for %.0f s (%s ahead, %s behind), trying again (%d)", now - g_stillSince,
                      ahead ? "a vehicle" : "nothing", behind ? "a vehicle" : "nothing", g_retries);
            if (air() || ahead || behind) {
                g_stillSince = now;
                giveTask(me, v);
            } else {
                TASK::CLEAR_PED_TASKS(me, FALSE, FALSE);
                g_phase = Phase::Reversing;
                g_phaseUntil = now + kReverseFor;
            }
        }
    } else {
        g_stillSince = -1;
        if (speed > 5.f) g_retries = 0;
    }
}

int buildMenu() {
    loadSettings();
    std::vector<std::string> styles;
    for (const Style& s : kStyles) styles.push_back(s.name);
    const int id = ui::create("Auto Drive", "auto_drive");
    ui::get(id).newIn = "0.11.0";  // NEW on the Auto Drive link until it's opened
    g_savedMenu = ui::create("Drive to Saved Location", "auto_drive_saved");
    g_placesMenu = ui::create("Drive to a Place", "auto_drive_places");

    ui::get(g_savedMenu).rebuild = [](ui::Menu& m) {
        const auto marks = bookmarks::list();
        if (marks.empty()) {
            m.info("Nothing here yet.", "Save a spot in Teleport > Saved Locations first.");
            return;
        }
        for (const auto& p : marks)
            m.action(p.name, "Drive there by itself.", [p] { begin(Target::Fixed, p.pos, p.name); })
                .val([p] { return util::fmt("%.1f km", flatDist(here(), p.pos) / 1000.f); });  // live, while you drive
    };
    ui::get(g_placesMenu).rebuild = [](ui::Menu& m) {
        const Vehicle v = game::vehicle();
        const Vector3 at = v.valid() ? game::coords(v) : game::coords(game::me());
        m.action("Search...", "Type part of a name, street or area, e.g. \"ocean beach\" or \"gas\".", [] {
            ui::textInput("Search locations (name, street or area):", g_query, [](const std::string& s) {
                g_query = s;
                ui::refresh();
            });
        }).val([] { return g_query.empty() ? i18n::tr("Nearest to You") : g_query; });
        const auto places = locations::find(g_query, at, 40);
        if (places.empty()) m.info("No matches", "Nothing in locations.txt matches that.");
        for (const auto& p : places)
            m.action(p.name, "Drive there by itself.", [p] { begin(Target::Fixed, p.pos, p.name); })
                .val([p] { return util::fmt("%.1f km", flatDist(here(), p.pos) / 1000.f); });
    };

    ui::get(id)
        .action("Drive to Waypoint", "Your vehicle drives itself to the map waypoint and stops there. Set a "
                "waypoint, sit in the driver's seat, then press. Steer or brake to take over.",
                [] { start(); })
        .val([] {
            if (!active()) return i18n::tr("Off");
            if (g_target == Target::Wander) return i18n::tr("Cruising");
            const Vehicle v = game::vehicle();
            if (!v.valid()) return i18n::tr("Driving");
            return i18n::tr("Driving") + util::fmt(" (%.1f km)", flatDist(game::coords(v), g_dest) / 1000.f);
        })
        .link("Drive to Saved Location", g_savedMenu, "Your saved locations (bookmarks): pick one and it drives there.")
        .link("Drive to a Place", g_placesMenu, "The 1,400+ named places: nearest first, or search by name, street or area.")
        .action("Cruise Around", "No destination: the car wanders the city on the roads until you take the wheel. "
                "Good for filming. Cars only.", [] { begin(Target::Wander, Vector3{}, ""); })
        .action("Stop Auto Drive", "Gives the wheel back to you.", [] { stop(); })
        .integer("Auto Drive Speed", &g_speedKmh, 30, 200, 10, "%d km/h", "The speed Auto Drive keeps (it slows for "
                 "corners and the end). Changes at once and is remembered.", [] { applyChange(); })
        .list("Driving Style", &g_style, styles, "Calm obeys traffic rules, Fast weaves and runs red lights, "
              "Aggressive goes flat out, Off-Road cuts across fields. Changes at once.", [] { applyChange(); })
        .info("Vehicle Type", "What Auto Drive treats your vehicle as: Car, Boat, Helicopter (lands at the end) or "
              "Plane (hands you control at the end).", [] {
            const Vehicle v = game::vehicle();
            return v.valid() ? i18n::tr(kindName(kindOf(v))) : std::string("-");
        })
        .action("Hotkey", "Starts or stops Auto Drive. Press this, then a key, or hold one pad button and press "
                "another. Esc: no key. Right clears it.",
                [] { settingsm::rebindHotkey(ui::Hotkey::AutoDrive); })
        .val([] { return settingsm::hotkeyValue(ui::Hotkey::AutoDrive); })
        .right([] { settingsm::clearHotkey(ui::Hotkey::AutoDrive); }, "Clear Hotkey");
    return id;
}

}  // namespace vautodrive

// === KastCity Unit: speedometer ===
namespace speedometer {
namespace {
namespace ent = engine::entity;

enum Units { MPH, KMH, MPS, UNIT_COUNT };
const char* const kUnitNames[] = {"mph", "km/h", "m/s"};
const char* const kUnitLabels[] = {"MPH", "KM/H", "M/S"};
const float kPerMps[] = {2.2369363f, 3.6f, 1.0f};  // display units per m/s (exact: 1 mph = 0.44704 m/s)

enum Place { BOTTOM_RIGHT, BOTTOM_CENTRE, TOP_RIGHT, PLACE_COUNT };
const char* const kPlaceNames[] = {"Bottom Right", "Bottom Centre", "Top Right"};

// ---- settings (settings.ini: speedo_on, speedo_units, speedo_pos) ----
bool g_on = false;
int g_units = MPH;
int g_place = BOTTOM_RIGHT;

// ---- per frame ----
constexpr float kSmooth = 0.12f;      // display time constant, seconds
constexpr double kWindow = 0.5;       // position check window, seconds
constexpr float kMaxSane = 500.f;     // m/s; anything above (or NaN) is not a real speed
constexpr float kTeleport = 250.f;    // m/s between two frames: a teleport, not driving
engine::Handle g_veh;                 // the vehicle being measured
bool g_have = false;                  // in a vehicle this frame (draw() shows the panel)
double g_last = 0;
float g_shown = 0, g_peak = 0;        // m/s
float g_game = 0;                     // the game's speed this frame, m/s (-1: not a usable number)

struct Sample { double t; engine::Vec3 p; float s; };
Sample g_ring[128];
int g_head = 0, g_count = 0;
float g_measured = -1, g_gameAvg = -1;  // over the window; -1 until there's half a second of samples

bool g_fromPos = false, g_loggedFallback = false;
double g_badSince = 0;
double g_checkTime = 0, g_sumGame = 0, g_sumPos = 0;
bool g_loggedCheck = false;

std::wstring iniPath() { return util::dataDir() + L"settings.ini"; }
void save() {
    util::Ini ini;
    ini.load(iniPath());  // keep everything else in settings.ini
    ini.seti("speedo_on", g_on);
    ini.set("speedo_units", kUnitNames[g_units]);
    ini.seti("speedo_pos", g_place);
    ini.save(iniPath(), nullptr);
}

std::string vehicleName(const engine::Handle& v) {
    const uint64_t key = ent::model(v);
    const models::Model* m = models::find(models::VEHICLES, key);
    return m ? models::vehicleName(*m) : util::fmt("0x%016llX", (unsigned long long)key);
}

void resetVehicle(const engine::Handle& v) {
    g_veh = v;
    g_count = 0;
    g_shown = g_peak = 0;
    g_measured = g_gameAvg = -1;
    g_fromPos = g_loggedFallback = false;
    g_badSince = 0;
    g_checkTime = g_sumGame = g_sumPos = 0;
    g_loggedCheck = false;
}

// The half-second position window: measured speed (straight-line distance / time) and the game's average
// speed over the same samples, so acceleration doesn't make them disagree.
void sample(double now, const engine::Vec3& p, float s) {
    if (g_count > 0) {
        const Sample& prev = g_ring[(g_head + 127) % 128];
        const double fdt = now - prev.t;
        if (fdt > 0 && engine::dist(p, prev.p) / fdt > kTeleport) g_count = 0;
    }
    g_ring[g_head] = Sample{now, p, s};
    g_head = (g_head + 1) % 128;
    if (g_count < 128) ++g_count;
    // Drop samples older than the window, keeping the newest one that's just outside it.
    while (g_count > 2 && now - g_ring[(g_head - g_count + 1 + 256) % 128].t >= kWindow) --g_count;
    const Sample& first = g_ring[(g_head - g_count + 256) % 128];
    const double span = now - first.t;
    if (g_count < 2 || span < kWindow * 0.6) {
        g_measured = g_gameAvg = -1;
        return;
    }
    g_measured = float(engine::dist(p, first.p) / span);
    double sum = 0;
    int n = 0;
    for (int i = 0; i < g_count; ++i) {
        const float v = g_ring[(g_head - g_count + i + 256) % 128].s;
        if (v >= 0) { sum += v; ++n; }
    }
    g_gameAvg = n ? float(sum / n) : -1;
}

std::string inUnits(float mps) { return util::fmt(g_units == MPS ? "%.1f" : "%.0f", mps * kPerMps[g_units]); }

std::string checkText() {
    if (!g_on) return "speedometer off";
    if (!g_have) return "get in a vehicle";
    if (g_measured < 3.f || g_gameAvg < 0) return "drive above 10 km/h";
    const float f = kPerMps[g_units];
    return util::fmt("game %.1f / moved %.1f %s (%.0f%%)", g_gameAvg * f, g_measured * f, i18n::tr(kUnitNames[g_units]).c_str(),
                     g_measured > 0 ? 100.f * g_gameAvg / g_measured : 0.f);
}
}  // namespace

bool enabled() { return g_on; }

void load() {
    util::Ini ini;
    if (!ini.load(iniPath())) return;
    g_on = ini.geti("speedo_on", g_on) != 0;
    const std::string u = util::lower(util::trim(ini.get("speedo_units", kUnitNames[g_units])));
    for (int i = 0; i < UNIT_COUNT; ++i)
        if (u == kUnitNames[i]) g_units = i;
    g_place = std::max(0, std::min(PLACE_COUNT - 1, ini.geti("speedo_pos", g_place)));
}

int buildMenu() {
    const int id = ui::create("Speedometer", "speedometer");
    ui::get(id)
        .toggle("Show Speedometer", &g_on, "Your vehicle's speed on screen while you drive. Saved automatically.", [] {
            if (!g_on) g_have = false;
            save();
        })
        .list("Units", &g_units, std::vector<std::string>(kUnitNames, kUnitNames + UNIT_COUNT),
              "Miles per hour, kilometres per hour or metres per second.", [] { save(); })
        .list("Position", &g_place, std::vector<std::string>(kPlaceNames, kPlaceNames + PLACE_COUNT),
              "Where the speedometer sits on screen.", [] { save(); })
        .info("Peak Speed", "The highest speed in the vehicle you're in. Starts again when you change vehicles.",
              [] { return g_have ? inUnits(g_peak) + " " + i18n::tr(kUnitNames[g_units]) : std::string("-"); })
        .action("Reset Peak Speed", "Start the peak again, e.g. before testing a top speed change.", [] {
            g_peak = 0;
            util::notify("Peak speed reset");
        })
        .info("Speed Check",
              "The game's speed beside the speed measured from how far you actually moved. They match within a few "
              "percent on a straight road.",
              [] { return i18n::tr(checkText()); });
    return id;
}

void tick(double now) {
    const double dt = g_last > 0 ? std::min(0.25, std::max(0.0, now - g_last)) : 0.0;
    g_last = now;
    g_have = false;
    if (!g_on) return;  // nothing is read from the game while it's off
    const engine::Handle v = engine::world::playerVehicle();
    if (!v.valid() || !ent::exists(v)) return;
    if (v != g_veh) resetVehicle(v);
    g_have = true;

    const float raw = ent::speed(v);
    const bool usable = std::isfinite(raw) && raw >= 0.f && raw < kMaxSane;
    g_game = usable ? raw : -1.f;
    sample(now, ent::position(v), g_game);

    // A game speed of 0 (or garbage) for a second while the vehicle is plainly moving: show the measured one.
    if (!usable || (raw < 0.5f && g_measured > 3.f)) {
        if (g_badSince == 0) g_badSince = now;
        if (now - g_badSince > 1.0) g_fromPos = true;
    } else {
        g_badSince = 0;
        g_fromPos = false;
    }
    if (g_fromPos && !g_loggedFallback) {
        g_loggedFallback = true;
        util::log("speedometer: the game's speed reads %.2f while %s moves at %.2f m/s; showing the measured speed",
                  raw, vehicleName(v).c_str(), g_measured);
    }
    const float speed = g_fromPos ? std::max(0.f, g_measured) : (usable ? raw : 0.f);

    if (dt <= 0) g_shown = speed;
    else g_shown += (speed - g_shown) * (1.f - std::exp(-float(dt) / kSmooth));
    if (g_shown < 0.05f) g_shown = 0;
    g_peak = std::max(g_peak, g_shown);

    // One averaged comparison per vehicle in ViceHook.log: 3 s of driving above ~30 km/h.
    if (!g_loggedCheck && !g_fromPos && g_measured > 8.f && g_gameAvg > 8.f) {
        g_sumGame += g_gameAvg * dt;
        g_sumPos += g_measured * dt;
        g_checkTime += dt;
        if (g_checkTime >= 3.0) {
            g_loggedCheck = true;
            util::log("speedometer check (%s): game speed %.2f m/s, measured from position %.2f m/s, ratio %.3f",
                      vehicleName(v).c_str(), g_sumGame / g_checkTime, g_sumPos / g_checkTime,
                      g_sumPos > 0 ? g_sumGame / g_sumPos : 0.0);
        }
    }
}

void draw() {
    if (!g_on || !g_have || ui::hidden()) return;
    // Everything in fractions of the window height (W() turns a height fraction into a width), so the panel
    // keeps its shape and scale at any resolution.
    const float aspect = ui::winAspect();
    auto W = [aspect](float f) { return f / aspect; };
    const float h = 0.074f, w = W(0.170f);
    float x = 1.f - w - W(0.030f), y = 0.925f - h;
    if (g_place == BOTTOM_CENTRE) { x = 0.5f - w * 0.5f; y = 0.940f - h; }
    if (g_place == TOP_RIGHT) y = 0.050f;

    ui::rect(x, y, w, h, 0x0A0713C8);
    ui::rect(x, y, w, ui::PY(2), ui::accent());

    const float big = 0.044f, cy = y + 0.033f, xr = x + w * 0.60f;
    // and a speed that changed every frame repainted it every frame while you drove. Ten a second still reads as live.
    static double s_at = -1;
    static std::string num, peak;
    const double now = util::now();
    if (now - s_at >= 0.1 || now < s_at) {
        s_at = now;
        num = util::fmt("%d", int(g_shown * kPerMps[g_units] + 0.5f));
        peak = util::fmt("PEAK %s", inUnits(g_peak).c_str());
    }
    ui::text(num, xr + ui::PX(1), cy + ui::PY(1), big, 0x000000B0, 2);
    ui::text(num, xr, cy, big, 0xFFFFFFFF, 2);
    // Unit label sits on the number's baseline.
    ui::text(i18n::tr(kUnitLabels[g_units]), xr + W(0.008f), y + 0.0437f, 0.0135f, ui::accent2(), 0);
    ui::text(peak, x + W(0.012f), y + 0.062f, 0.0125f, 0xA59CBDFF, 0);
}

}  // namespace speedometer
