// KastCity Module: kc_pets_waves.cpp
#include "kastcity.h"
#include <algorithm>
#include <cmath>
#include <vector>
#include <cstdlib>

// === KastCity Unit: pets ===
namespace pets {
namespace {
enum Species { SP_DOG = 0, SP_CAT = 1, SP_GATOR = 2 };

struct BreedDef {
    Species species;
    uint64_t hash;
    const char* name;
};

const BreedDef kBreeds[] = {
    // Dogs
    {SP_DOG, 0x1CFE14F55D98CE23ull, "German Shepherd (M)"},
    {SP_DOG, 0xCBA22053E601503Aull, "German Shepherd (F)"},
    {SP_DOG, 0xA4042CEBCB47589Eull, "German Shepherd (Stray)"},
    {SP_DOG, 0x3CD15BC7AE86F886ull, "Rottweiler (M)"},
    {SP_DOG, 0x3B7318464FD78059ull, "Rottweiler (F)"},
    {SP_DOG, 0xD067B5F0EDEAFCCFull, "Rottweiler (Stray)"},
    {SP_DOG, 0x72FA12A8666EFEF6ull, "Doberman Pinscher (M)"},
    {SP_DOG, 0x0D218D6D1BC9A48Eull, "Doberman Pinscher (F)"},
    {SP_DOG, 0x93E7B25792C942F7ull, "American Pit Bull (M)"},
    {SP_DOG, 0x21C22A21438D2714ull, "American Pit Bull (F)"},
    {SP_DOG, 0xE502DFE97EC6494Eull, "American Pit Bull (Stray)"},
    {SP_DOG, 0x9358E3A84ADD3C63ull, "Belgian Malinois (M)"},
    {SP_DOG, 0xF3928FEB8B3A9E6Aull, "Belgian Malinois (F)"},
    {SP_DOG, 0x90672F82474E460Full, "Labrador Retriever (M)"},
    {SP_DOG, 0xAC8542F2AC438A96ull, "Labrador Retriever (Stray F)"},
    {SP_DOG, 0xC9B1F3598F911CB1ull, "Labrador Retriever (Stray M)"},
    {SP_DOG, 0xDD858E36C43748F1ull, "Boxer (M)"},
    {SP_DOG, 0x696AD784718503C1ull, "Boxer (F)"},
    {SP_DOG, 0x9957513219147E9Cull, "Boxer (Stray)"},
    {SP_DOG, 0xC968E5447A26CB76ull, "French Bulldog (M)"},
    {SP_DOG, 0x524F727E17D9E3DAull, "French Bulldog (F)"},
    {SP_DOG, 0xBF0968D0E726B44Cull, "French Bulldog (Stray)"},
    {SP_DOG, 0xDBBA7C3D07B76953ull, "Border Collie (M)"},
    {SP_DOG, 0x4FE7CCDEF490A242ull, "Border Collie (F)"},
    {SP_DOG, 0x3F6AC9CC05284F83ull, "Border Collie (Stray)"},
    {SP_DOG, 0x7B17DF6E9F694C8Full, "Australian Shepherd"},
    {SP_DOG, 0xED4418E4994E2A59ull, "Carolina Dog"},
    {SP_DOG, 0x757D29DD008C9A10ull, "Catahoula Cur (M)"},
    {SP_DOG, 0x69B3CE595C36A94Full, "Catahoula Cur (F)"},
    {SP_DOG, 0xF214BEDDCCA5D317ull, "American Foxhound (M)"},
    {SP_DOG, 0x530119CE2C8C2C7Bull, "American Foxhound (F)"},
    {SP_DOG, 0x86F582C846A9860Eull, "Standard Poodle (M)"},
    {SP_DOG, 0xA09E694941B76EC4ull, "Standard Poodle (F)"},
    {SP_DOG, 0xEB46F3055CFCD3B6ull, "Maltese (M)"},
    {SP_DOG, 0x28AA5A0B4023564Aull, "Maltese (F)"},
    {SP_DOG, 0x4CEF56F74A60D46Aull, "Chihuahua (M)"},
    {SP_DOG, 0x1FC105F712AC5FFEull, "Chihuahua (F)"},
    {SP_DOG, 0xA4BC403328D25299ull, "Yorkshire Terrier (M)"},
    {SP_DOG, 0x8948195E4814E12Eull, "Yorkshire Terrier (F)"},
    // Cats
    {SP_CAT, 0x4E96EEC008E84A97ull, "Domestic Cat"},
    {SP_CAT, 0xE69175F200B551C1ull, "American Shorthair"},
    {SP_CAT, 0x9F0F8BC9AA7474B5ull, "Feral Cat"},
    // Alligators
    {SP_GATOR, 0xE16499EB1B7A6734ull, "Alligator"},
    {SP_GATOR, 0xD824844D21A18524ull, "American Alligator 1"},
    {SP_GATOR, 0x2BAC3FDB15AB81A9ull, "American Alligator 2"},
    {SP_GATOR, 0xCC163C23E5B4C53Aull, "American Alligator 3"},
    {SP_GATOR, 0x3B07B997653A57C7ull, "Legendary Alligator"},
};

enum PetMode { MODE_FOLLOW = 0, MODE_STAY = 1, MODE_CARRY = 2 };

Ped g_pet;
int g_blip = 0;
bool g_blipPinned = true;
bool g_spawning = false;
int g_breedIdx = 0;
int g_mode = MODE_FOLLOW;
bool g_invincible = true;
bool g_guard = true;
bool g_rideAlong = true;
bool g_showBlip = true;
bool g_inVeh = false;
double g_nextTick = 0.0;

void removeBlip() {
    if (g_blip) {
        engine::blips::remove(g_blip);
        g_blip = 0;
    }
}

void updateBlip() {
    if (!g_showBlip || !game::exists(g_pet)) {
        removeBlip();
        return;
    }
    if (!engine::blips::available()) return;
    const Vector3 c = game::coords(g_pet);
    if (g_blip == 0) {
        const uint32_t style = util::joaat("blip_style_companion");
        const uint32_t icon = util::joaat("blip_npc");
        int b = engine::blips::addAt({c.x, c.y, c.z}, style);
        if (!b) return;
        engine::blips::setIcon(b, icon);
        g_blipPinned = true;
        if (!engine::blips::attach(b, toHandle(g_pet))) {
            if (!engine::blips::exists(b)) {
                b = engine::blips::addAt({c.x, c.y, c.z}, style);
                if (b) engine::blips::setIcon(b, icon);
            }
            g_blipPinned = false;
        }
        g_blip = b;
    } else if (!g_blipPinned && engine::blips::exists(g_blip)) {
        engine::blips::moveTo(g_blip, {c.x, c.y, c.z});
    }
}

void setupPetFlags(const Ped& p) {
    if (!game::exists(p)) return;
    ENTITY::SET_ENTITY_INVINCIBLE(p, g_invincible ? TRUE : FALSE);
    PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, TRUE);
    PED::SET_PED_FLEE_ATTRIBUTES(p, 0, FALSE);
    PED::SET_PED_COMBAT_ATTRIBUTES(p, 46, TRUE);
    PED::SET_PED_COMBAT_ATTRIBUTES(p, 5, TRUE);
    const Hash meGrp = PED::GET_PED_RELATIONSHIP_GROUP_HASH(game::me());
    if (meGrp) PED::SET_PED_RELATIONSHIP_GROUP_HASH(p, meGrp);
}

void detachIfCarried() {
    if (!game::exists(g_pet)) return;
    if (ENTITY::IS_ENTITY_ATTACHED(g_pet)) {
        ENTITY::DETACH_ENTITY(g_pet, TRUE, TRUE);
    }
    g_inVeh = false;
}

void applyMode() {
    if (!game::exists(g_pet)) return;
    const Ped me = game::me();
    if (!game::exists(me)) return;
    if (g_mode == MODE_CARRY) {
        g_inVeh = false;
        TASK::CLEAR_PED_TASKS_IMMEDIATELY(g_pet, FALSE, FALSE);
        const bool isGator = kBreeds[g_breedIdx].species == SP_GATOR;
        const Vector3 off = isGator ? game::vec(0.15f, 0.55f, 0.22f) : game::vec(0.16f, 0.42f, 0.25f);
        ENTITY::ATTACH_ENTITY_TO_ENTITY(g_pet, me, 0, off, game::vec(0.f, 0.f, 90.f), FALSE, FALSE, FALSE, FALSE, 2);
        TASK::TASK_STAND_STILL(g_pet, -1);
    } else if (g_mode == MODE_STAY) {
        detachIfCarried();
        TASK::TASK_STAND_STILL(g_pet, -1);
    } else {
        detachIfCarried();
        TASK::TASK_GO_TO_ENTITY(g_pet, me, -1, 2.2f, 2.5f);
    }
}

void summonPet() {
    if (g_spawning) return;
    g_spawning = true;
    const int idx = std::max(0, std::min(g_breedIdx, int(sizeof(kBreeds) / sizeof(kBreeds[0])) - 1));
    const BreedDef bd = kBreeds[idx];

    if (game::exists(g_pet)) {
        detachIfCarried();
        removeBlip();
        Entity e = g_pet;
        game::deleteEntity(e);
        g_pet = Ped{};
    }

    const bool posted = jobs::post("Summoning pet", [bd] {
        struct Done { ~Done() { g_spawning = false; } } done;
        const Ped me = game::me();
        if (!game::exists(me)) return;
        const Vector3 c = game::coords(me);
        const float h = ENTITY::GET_ENTITY_HEADING(me) * 0.017453292f;
        Vector3 pos = game::vec(c.x - std::sin(h) * 2.0f, c.y + std::cos(h) * 2.0f, c.z + 0.5f);
        float gz = pos.z;
        if (game::groundZ(pos, &gz)) pos.z = gz + 0.25f;

        Ped p;
        if (!game::createPed(bd.hash, pos, ENTITY::GET_ENTITY_HEADING(me), &p)) {
            util::notify(i18n::tr("Could not spawn %s (model unavailable).").c_str(), i18n::tr(bd.name).c_str());
            return;
        }
        g_pet = p;
        g_mode = MODE_FOLLOW;
        setupPetFlags(g_pet);
        applyMode();
        util::notify(i18n::tr("%s joined you!").c_str(), i18n::tr(bd.name).c_str());
    });
    if (!posted) g_spawning = false;
}

void callHere() {
    if (!game::exists(g_pet)) {
        summonPet();
        return;
    }
    const Ped me = game::me();
    if (!game::exists(me)) return;
    detachIfCarried();
    const Vector3 c = game::coords(me);
    const float h = ENTITY::GET_ENTITY_HEADING(me) * 0.017453292f;
    Vector3 pos = game::vec(c.x - std::sin(h) * 1.8f, c.y + std::cos(h) * 1.8f, c.z + 0.4f);
    float gz = pos.z;
    if (game::groundZ(pos, &gz)) pos.z = gz + 0.2f;
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(g_pet, pos, FALSE, FALSE, FALSE, -1.0f);
    g_mode = MODE_FOLLOW;
    applyMode();
    util::toast("%s", i18n::tr("Pet called to your side").c_str());
}

void healAndPet() {
    if (!game::exists(g_pet)) return;
    const int mx = ENTITY::GET_ENTITY_MAX_HEALTH(g_pet, FALSE);
    if (mx > 0) ENTITY::SET_ENTITY_HEALTH(g_pet, mx, Entity{}, FALSE, FALSE);
    util::toast("%s", i18n::tr("Pet fed & healed!").c_str());
}

Ped findHostileThreat(const Ped& me) {
    const Vector3 mc = game::coords(me);
    Ped best;
    float bestD = 26.f;
    for (const Ped& other : game::nearbyPeds(26.f, 24)) {
        if (!game::exists(other) || other == me || other == g_pet || bodyguards::isBodyguard(other)) continue;
        if (PED::IS_PED_DEAD_OR_DYING(other, TRUE)) continue;
        if (PED::IS_PED_IN_COMBAT(other, me)) {
            const float d = game::dist(game::coords(other), mc);
            if (d < bestD) {
                bestD = d;
                best = other;
            }
        }
    }
    return best;
}
}  // namespace

void stop() {
    if (!game::exists(g_pet) && !g_blip) return;
    detachIfCarried();
    removeBlip();
    if (game::exists(g_pet)) {
        Entity e = g_pet;
        game::deleteEntity(e);
        g_pet = Ped{};
    }
    g_mode = MODE_FOLLOW;
}

int buildMenu() {
    static int id = -1;
    if (id >= 0) return id;
    id = ui::create("Pet Companion", "pets");
    std::vector<std::string> names;
    for (const BreedDef& b : kBreeds) names.push_back(b.name);

    ui::get(id)
        .action("Summon / Adopt Pet", "Spawns the selected dog, cat, or alligator beside you.", [] { summonPet(); })
        .list("Breed", &g_breedIdx, names, "Choose from 47 verified GTA VI dogs, cats, and alligators.")
        .list("Command", &g_mode, {"Follow Me", "Sit / Stay", "Hold in Arms"},
              "Follows you around, stays put, or rides in your arms.", [] { applyMode(); })
        .action("Call Here", "Whistles your pet back to your side immediately.", [] { callHere(); })
        .action("Feed & Heal", "Restores your pet's full health.", [] { healAndPet(); })
        .action("Dismiss Pet", "Sends your current pet away.", [] {
            stop();
            util::toast("%s", i18n::tr("Pet dismissed").c_str());
        })
        .toggle("Invincible Pet", &g_invincible, "Prevents your pet from taking damage.",
                [] { if (game::exists(g_pet)) ENTITY::SET_ENTITY_INVINCIBLE(g_pet, g_invincible ? TRUE : FALSE); })
        .toggle("Guard Mode", &g_guard, "Your pet automatically attacks enemies fighting you.")
        .toggle("Ride in Vehicle", &g_rideAlong, "Dogs and cats ride along with you when you enter a vehicle.")
        .toggle("Radar Blip", &g_showBlip, "Shows your pet's teal companion icon on the minimap.");
    return id;
}

void tick(double now) {
    if (!game::exists(g_pet)) {
        if (g_blip) removeBlip();
        return;
    }
    const Ped me = game::me();
    if (!game::exists(me)) return;
    if (PED::IS_PED_DEAD_OR_DYING(g_pet, TRUE)) {
        removeBlip();
        return;
    }

    updateBlip();
    if (now < g_nextTick) return;
    g_nextTick = now + 0.5;

    setupPetFlags(g_pet);

    if (g_mode == MODE_CARRY) {
        if (!ENTITY::IS_ENTITY_ATTACHED_TO_ENTITY(g_pet, me)) applyMode();
        return;
    }

    // Vehicle ride-along for dogs and cats
    const bool playerInVeh = PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE) != FALSE;
    const Vehicle veh = game::vehicle();
    if (g_rideAlong && playerInVeh && game::exists(veh) && kBreeds[g_breedIdx].species != SP_GATOR) {
        if (!g_inVeh) {
            TASK::CLEAR_PED_TASKS_IMMEDIATELY(g_pet, FALSE, FALSE);
            PED::SET_PED_INTO_VEHICLE(g_pet, veh, 0);
            if (!PED::IS_PED_IN_ANY_VEHICLE(g_pet, FALSE, FALSE, FALSE)) {
                ENTITY::ATTACH_ENTITY_TO_ENTITY(g_pet, veh, 0, game::vec(0.28f, 0.10f, 0.48f),
                                                game::vec(0.f, 0.f, 0.f), FALSE, FALSE, FALSE, FALSE, 2);
            }
            g_inVeh = true;
        }
        return;
    } else if (g_inVeh) {
        detachIfCarried();
        callHere();
        return;
    }

    if (g_mode == MODE_STAY) return;

    // Guard mode: defend player against active attackers
    if (g_guard) {
        const Ped threat = findHostileThreat(me);
        if (game::exists(threat)) {
            if (!PED::IS_PED_IN_COMBAT(g_pet, threat)) {
                PED::REGISTER_TARGET(g_pet, threat, FALSE);
                TASK::TASK_COMBAT_PED(g_pet, threat, 0, 0, 16, 0);
            }
            return;
        }
    }

    // Follow player or teleport if > 45m away
    const float d = game::dist(game::coords(g_pet), game::coords(me));
    if (d > 45.f) {
        callHere();
    } else if (d > 3.5f) {
        TASK::TASK_GO_TO_ENTITY(g_pet, me, -1, 2.2f, 2.6f);
    }
}
}  // namespace pets

// === KastCity Unit: waves ===
namespace waves {
namespace {
namespace cb = engine::combat;

struct ArenaDef {
    const char* name;
    const char* locId;  // locations.txt id, or nullptr for current position
};

const ArenaDef kArenas[] = {
    {"Allied Crystal Stadium", "L932"},
    {"Kelly County Airfield", "L1542"},
    {"Mariana County Airfield", "L1568"},
    {"Beach Party Site", "L5223"},
    {"Current Location", nullptr},
};

// Verified GTA VI 1.0.2.1 weapon hashes (data/weapons.txt)
constexpr uint32_t kWeapKnife = 0x4969611Cu;    // Combat Knife
constexpr uint32_t kWeapPistol = 0x5875B5DCu;   // Klose K17 (verified GTA VI 1.0.2.1)
constexpr uint32_t kWeapSmg = 0x9B877501u;      // Vom Feuer VF5 SMG (verified GTA VI 1.0.2.1)
constexpr uint32_t kWeapRifle = 0x298D4E30u;    // Duke 556 Rifle (verified GTA VI 1.0.2.1)
constexpr uint32_t kWeapRpg = 0x1FEF3CBDu;      // Hauners H-AT RPG
constexpr uint32_t kWeapSticky = 0x25EAE03Cu;   // Sticky Bomb (verified GTA VI 1.0.2.1)

// Criminal profile temperament natives (criminal.cpp)
constexpr uint64_t kGetScore = 0xDBC5FD94E329B1B7ull;
constexpr uint64_t kSetScore = 0x4FA3A918D3A62600ull;
constexpr uint64_t kGetCond = 0x8E7E5529D775CC9Full;
constexpr uint64_t kSetCond = 0xB99BA0E3611EFFBBull;
constexpr uint32_t kCharKey[2] = {0x257E5BACu, 0x2FE5AF54u};  // jason, lucia

const cb::Style& rushAndFight() {
    static const cb::Style s = [] {
        using F = cb::Flag;
        using V = cb::Float;
        cb::Style st;
        st.ability = cb::Ability::Professional;
        st.movement = cb::Movement::WillAdvance;
        st.range = cb::Range::VeryFar;
        st.targetLoss = cb::TargetLoss::NeverLoseTarget;
        st.on = {F::AlwaysFight, F::DisableFleeFromCombat, F::CanCharge, F::CanChaseTargetOnFoot,
                 F::CanFightArmedPedsWhenNotArmed, F::DisableBulletReactions, F::DisablePinnedDown,
                 F::DisableSeekDueToLineOfSight, F::PermitChargeBeyondDefensiveArea};
        st.off = {F::AlwaysFlee, F::CanBeOverwhelmed, F::FleeIfVehicleDamaged, F::FleeWhilstInVehicle,
                  F::IntimidatedWhenDisarmed, F::QuitWhenTargetFleesInteractionFight, F::CanArrest};
        st.floats = {{V::ChanceOfLastManFleeFromCombat, 0.f}, {V::BulletReactionChance, 0.f},
                     {V::MinimumDistanceToTarget, 0.f}, {V::MaxShootingDistance, 140.f}};
        return st;
    }();
    return s;
}

std::vector<uint64_t> collectPedKeys(int kind, bool /*forceTactical*/) {
    std::vector<uint64_t> keys;
    const auto& list = models::list(models::PEDS);
    for (int pass = 0; pass < 2 && keys.empty(); ++pass) {
        for (const models::Model& m : list) {
            if (pass == 0 && m.state != 1) continue;
            if (pass == 1 && m.state == -1) continue;
            if (m.category != "Gangs") continue;
            if (kind == 1 && m.name.rfind("g_m_", 0) != 0) continue;  // Male gangs
            if (kind == 2 && m.name.rfind("g_f_", 0) != 0) continue;  // Female gangs
            keys.push_back(m.key);
        }
    }
    return keys;
}

struct WaveEnemy {
    Ped ped;
    int blip = 0;
    bool pinned = true;
    bool boss = false;
    double taskedAt = 0.0;
};

bool g_active = false;
bool g_spawning = false;
int g_arena = 0;
int g_enemyKind = 0;   // 0 Mixed, 1 Street/Gangs, 2 Police & Tactical
int g_weaponMode = 0;  // 0 Progressive, 1 Melee Rush, 2 Armed
int g_difficulty = 1;  // 0 Easy, 1 Normal, 2 Hard
int g_startCount = 6;
int g_perWave = 3;
bool g_radarBlips = true;
bool g_waveRewards = true;
bool g_bossWaves = true;
bool g_specialWaves = true;
bool g_killstreak = true;
bool g_arenaBoundary = true;

int g_wave = 0;
int g_kills = 0;
int g_streak = 0;
int g_lastHp = -1;
int g_bestWave = 0;
int g_bestKills = 0;
bool g_recordsLoaded = false;

double g_nextWaveAt = 0.0;
double g_nextTaskAt = 0.0;
double g_nextAmmoAt = 0.0;
double g_adrenalineUntil = 0.0;
int g_savedMaxWanted = -1;
bool g_savedCrimValid = false;
float g_savedCrimScore[2] = {};
int g_savedCrimCond[2] = {};
Vector3 g_center{};
Vector3 g_arenaCenter{};
bool g_hasArenaCenter = false;
std::vector<WaveEnemy> g_enemies;
std::vector<Ped> g_deadBodies;
std::vector<Vehicle> g_vehicles;

// Cached preloaded ped models so wave 2+ spawns near-instantly
int g_cachedKind = -1;
std::vector<uint64_t> g_cachedModels;

std::wstring settingsPath() { return util::dataDir() + L"settings.ini"; }

void loadRecords() {
    if (g_recordsLoaded) return;
    g_recordsLoaded = true;
    util::Ini ini;
    if (ini.load(settingsPath())) {
        g_bestWave = std::max(0, ini.geti("wave_best_wave", 0));
        g_bestKills = std::max(0, ini.geti("wave_best_kills", 0));
    }
}

void saveRecordsIfBetter() {
    loadRecords();
    if (g_wave <= g_bestWave && g_kills <= g_bestKills) return;
    g_bestWave = std::max(g_bestWave, g_wave);
    g_bestKills = std::max(g_bestKills, g_kills);
    util::Ini ini;
    ini.load(settingsPath());
    ini.seti("wave_best_wave", g_bestWave);
    ini.seti("wave_best_kills", g_bestKills);
    ini.saveSoon(settingsPath(), "# KastCity settings");
}

bool crimNativesOk() {
    static const bool ok = game::nativeOk(kGetScore) && game::nativeOk(kSetScore) &&
                           game::nativeOk(kGetCond) && game::nativeOk(kSetCond);
    return ok;
}

void snapshotCriminal() {
    if (!crimNativesOk()) return;
    for (int i = 0; i < 2; ++i) {
        g_savedCrimScore[i] = vh::invoke<float>(kGetScore, kCharKey[i]);
        g_savedCrimCond[i] = vh::invoke<int>(kGetCond, kCharKey[i]);
    }
    g_savedCrimValid = true;
}

void restoreCriminal() {
    if (!g_savedCrimValid || !crimNativesOk()) return;
    for (int i = 0; i < 2; ++i) {
        vh::invoke<void>(kSetScore, kCharKey[i], g_savedCrimScore[i]);
        vh::invoke<void>(kSetCond, kCharKey[i], g_savedCrimCond[i]);
    }
}

void suppressWanted(const Ped& me) {
    if (!game::exists(me)) return;
    if (g_savedMaxWanted < 0) {
        g_savedMaxWanted = PLAYER::GET_MAX_WANTED_LEVEL();
    }
    PLAYER::SET_MAX_WANTED_LEVEL(0);
    PLAYER::CLEAR_PLAYER_WANTED_LEVEL(me);
    PLAYER::_SET_DISABLE_PLAYER_WANTED_LEVEL(me, TRUE);
}

void restoreWanted() {
    if (g_savedMaxWanted < 0) return;
    const Ped me = game::me();
    if (game::exists(me)) PLAYER::_SET_DISABLE_PLAYER_WANTED_LEVEL(me, FALSE);
    if (g_savedMaxWanted > 0) PLAYER::SET_MAX_WANTED_LEVEL(std::min(g_savedMaxWanted, 5));
    g_savedMaxWanted = -1;
}

void refillReserveAmmo(const Ped& me) {
    alignas(16) uint64_t out[2] = {};
    vh::invoke<uint64_t>(0x465FE2ABC5781BB4ull, me, out, 0, FALSE);  // GET_CURRENT_PED_WEAPON
    const uint32_t w = uint32_t(out[0]);
    if (!w || w == 0xA2719263u) return;
    const Hash grp = WEAPON::GET_WEAPONTYPE_GROUP(w);
    if (grp == util::joaat("GROUP_HEAVY") || grp == util::joaat("GROUP_THROWN") ||
        w == kWeapRpg || w == 0xFFE8A461u) {
        return;  // never grant infinite ammo to RPGs/launchers/throwables
    }
    const uint32_t ammo = WEAPON::GET_PED_AMMO_TYPE_FROM_WEAPON(me, w);
    if (!ammo) return;
    int mx = 0;
    vh::invoke<uint64_t>(0x85DF36CC23E9EDD3ull, me, &mx, w);  // GET_MAX_AMMO
    if (mx <= 0) mx = 9999;
    WEAPON::SET_PED_AMMO_BY_TYPE(me, ammo, mx, 0);  // reserve ammo only; reload stays enabled
}

uint64_t pickRandomVehicleKey() {
    std::vector<uint64_t> pool;
    for (const models::Model& m : models::list(models::VEHICLES)) {
        if (m.state == 1 && m.category != "Boats" && m.category != "Helicopters" &&
            m.category != "Planes" && m.category != "Trains" && m.category != "Trailers") {
            pool.push_back(m.key);
        }
    }
    if (!pool.empty()) return pool[size_t(rand()) % pool.size()];
    return 0;
}

void applyDifficulty() {
    if (g_difficulty == 0) {       // Easy
        g_startCount = 4;
        g_perWave = 2;
    } else if (g_difficulty == 1) { // Normal
        g_startCount = 6;
        g_perWave = 3;
    } else {                        // Hard
        g_startCount = 8;
        g_perWave = 4;
    }
}

int maxEnemiesForDifficulty() {
    return g_difficulty == 0 ? 16 : (g_difficulty == 1 ? 24 : 30);
}

void clearDeadBodies() {
    for (Ped& dp : g_deadBodies) {
        if (game::exists(dp)) {
            Entity ent = dp;
            game::deleteEntity(ent);
        }
    }
    g_deadBodies.clear();
}

uint32_t weaponForWave(int wave) {
    if (g_weaponMode == 1) return (wave % 2 == 0) ? kWeapKnife : 0u;  // Melee Rush (knife / fists)
    if (g_weaponMode == 2) {
        static const uint32_t kArmed[] = {kWeapPistol, kWeapSmg, kWeapRifle};
        return kArmed[rand() % 3];
    }
    if (g_difficulty == 0) {  // Easy: slower weapon escalation
        if (wave <= 2) return kWeapPistol;
        if (wave <= 4) return kWeapSmg;
        return kWeapRifle;
    }
    if (g_difficulty == 2) {  // Hard: SMG Wave 1, Rifle Wave 2+
        if (wave <= 1) return kWeapSmg;
        return kWeapRifle;
    }
    if (wave <= 1) return kWeapPistol;
    if (wave == 2) return kWeapSmg;
    return kWeapRifle;
}

void removeEnemyBlip(WaveEnemy& e) {
    if (e.blip) {
        engine::blips::remove(e.blip);
        e.blip = 0;
    }
}

void updateEnemyBlip(WaveEnemy& e) {
    if (!g_radarBlips) {
        removeEnemyBlip(e);
        return;
    }
    if (!engine::blips::available() || !game::exists(e.ped)) return;
    const Vector3 c = game::coords(e.ped);
    if (e.blip == 0) {
        const uint32_t style = util::joaat(e.boss ? "blip_style_objective" : "blip_style_heat_vehicle");
        const uint32_t icon = util::joaat(e.boss ? "blip_emoji_skull" : "blip_npc");
        int b = engine::blips::addAt({c.x, c.y, c.z}, style);
        if (!b) return;
        engine::blips::setIcon(b, icon);
        if (e.boss) engine::blips::setScale(b, 1.35f);
        e.pinned = true;
        if (!engine::blips::attach(b, toHandle(e.ped))) {
            if (!engine::blips::exists(b)) {
                b = engine::blips::addAt({c.x, c.y, c.z}, style);
                if (b) {
                    engine::blips::setIcon(b, icon);
                    if (e.boss) engine::blips::setScale(b, 1.35f);
                }
            }
            e.pinned = false;
        }
        e.blip = b;
    } else if (!e.pinned && engine::blips::exists(e.blip)) {
        engine::blips::moveTo(e.blip, {c.x, c.y, c.z});
    }
}

void clearEnemies() {
    for (WaveEnemy& e : g_enemies) {
        removeEnemyBlip(e);
        if (game::exists(e.ped)) {
            Entity ent = e.ped;
            game::deleteEntity(ent);
        }
    }
    g_enemies.clear();
    for (Vehicle& v : g_vehicles) {
        if (game::exists(v) && v != game::vehicle()) {
            Entity ent = v;
            game::deleteEntity(ent);
        }
    }
    g_vehicles.clear();
    clearDeadBodies();
}

void setupCombat(const Ped& p, const Ped& target) {
    if (!game::exists(p) || PED::IS_PED_DEAD_OR_DYING(p, TRUE)) return;
    PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, TRUE);
    PED::SET_PED_KEEP_TASK(p, TRUE);
    PED::SET_PED_FLEE_ATTRIBUTES(p, 0, FALSE);
    if (game::exists(target)) {
        PED::REMOVE_PED_DEFENSIVE_AREA(p, FALSE);
        PED::REGISTER_TARGET(p, target, FALSE);
        TASK::TASK_COMBAT_PED(p, target, 0, 0, 0, 0);
    }
}

void equipEnemyWeapon(const Ped& p, uint32_t weap) {
    if (weap == 0) {
        const uint32_t fists = WEAPON::_GET_DEFAULT_UNARMED_WEAPON_HASH(p);
        if (fists) WEAPON::SET_CURRENT_PED_WEAPON(p, fists, TRUE, 0, FALSE, FALSE, 0);
        return;
    }
    if (weapons::giveTo(p, weap)) {
        WEAPON::SET_CURRENT_PED_WEAPON(p, weap, TRUE, 0, FALSE, FALSE, 0);
    }
}

void grantWaveReward(int waveNum) {
    if (!g_waveRewards) return;
    const Ped me = game::me();
    if (game::exists(me)) {
        const int maxHp = ENTITY::GET_ENTITY_MAX_HEALTH(me, FALSE);
        if (maxHp > 0) ENTITY::SET_ENTITY_HEALTH(me, maxHp, Entity{}, FALSE, FALSE);
    }
    if (waveNum == 1) {
        weapons::giveMe(kWeapPistol);
        util::toast("%s", i18n::tr("Wave 1 Reward: Pistol & Full Health!").c_str());
    } else if (waveNum == 2) {
        weapons::giveMe(kWeapSmg);
        util::toast("%s", i18n::tr("Wave 2 Reward: SMG & Full Health!").c_str());
    } else if (waveNum == 3) {
        weapons::giveMe(kWeapRifle);
        util::toast("%s", i18n::tr("Wave 3 Reward: Carbine Rifle & Full Health!").c_str());
    } else {
        util::toast("%s", i18n::tr("Wave Reward: Health Restored!").c_str());
    }
}

void dropBossRpg() {
    jobs::post("Mini-Boss RPG Drop", [] {
        const Ped me = game::me();
        if (!game::exists(me)) return;
        const uint32_t preAmmo = WEAPON::GET_PED_AMMO_TYPE_FROM_WEAPON(me, kWeapRpg);
        const int prev = preAmmo ? std::max(0, WEAPON::GET_PED_AMMO_BY_TYPE(me, preAmmo)) : 0;
        if (weapons::giveTo(me, kWeapRpg)) {
            const uint32_t at = WEAPON::GET_PED_AMMO_TYPE_FROM_WEAPON(me, kWeapRpg);
            if (at) WEAPON::SET_PED_AMMO_BY_TYPE(me, at, std::min(6, prev + 3), 0);
            util::toast("%s", i18n::tr("Mini-Boss defeated! +3 RPG rockets dropped!").c_str());
        }
    });
}

void giveVehicleWaveSticky() {
    if (!g_waveRewards) return;
    jobs::post("Vehicle Wave Sticky Bombs", [] {
        const Ped me = game::me();
        if (!game::exists(me)) return;
        const uint32_t preAmmo = WEAPON::GET_PED_AMMO_TYPE_FROM_WEAPON(me, kWeapSticky);
        const int prev = preAmmo ? std::max(0, WEAPON::GET_PED_AMMO_BY_TYPE(me, preAmmo)) : 0;
        if (weapons::giveTo(me, kWeapSticky)) {
            const uint32_t at = WEAPON::GET_PED_AMMO_TYPE_FROM_WEAPON(me, kWeapSticky);
            if (at) WEAPON::SET_PED_AMMO_BY_TYPE(me, at, std::min(6, prev + 3), 0);
            util::toast("%s", i18n::tr("Vehicle Wave! +3 Sticky Bombs granted!").c_str());
        }
    });
}

void spawnWave(int waveNum) {
    if (g_spawning || !g_active) return;
    g_spawning = true;
    const bool hasBoss = g_bossWaves && (waveNum % 5 == 0);
    const bool isFrenzy = g_specialWaves && !hasBoss && (waveNum % 3 == 0);
    const bool isVehWave = g_specialWaves && !hasBoss && !isFrenzy && (waveNum % 4 == 0);
    const int count = std::min(maxEnemiesForDifficulty(), g_startCount + (waveNum - 1) * g_perWave + (isFrenzy ? 2 : 0));

    const Vector3 anchor = game::exists(game::me()) ? game::coords(game::me()) : g_center;
    if (!g_hasArenaCenter) {
        g_arenaCenter = anchor;
        g_hasArenaCenter = true;
    }
    const uint32_t weap = isFrenzy ? kWeapKnife : weaponForWave(waveNum);

    grantWaveReward(waveNum);
    if (isVehWave) giveVehicleWaveSticky();

    const bool posted = jobs::post("Spawning wave", [waveNum, count, hasBoss, isFrenzy, isVehWave, anchor, weap] {
        struct Done { ~Done() { g_spawning = false; } } done;
        if (!g_active) return;
        const Ped me = game::me();
        const Vector3 liveAnchor = game::exists(me) ? game::coords(me) : anchor;

        // Preload at most 2 models (cached across waves) for fast simultaneous spawning
        if (g_cachedKind != g_enemyKind || g_cachedModels.empty()) {
            g_cachedModels.clear();
            std::vector<uint64_t> pool = collectPedKeys(g_enemyKind, false);
            for (size_t i = pool.size(); i > 1; --i) std::swap(pool[i - 1], pool[size_t(rand()) % i]);
            for (uint64_t k : pool) {
                if (g_cachedModels.size() >= 2) break;
                if (game::loadModel(k, 1500)) g_cachedModels.push_back(k);
            }
            if (g_cachedModels.empty()) {
                const uint64_t fallback = game::originalCharacter();
                if (fallback && game::loadModel(fallback, 1500)) g_cachedModels.push_back(fallback);
            }
            g_cachedKind = g_enemyKind;
        }
        util::log("waves: spawning wave %d (target=%d, cachedModels=%zu)", waveNum, count, g_cachedModels.size());

        std::vector<WaveEnemy> spawned;
        for (int i = 0; i < count && g_active && !g_cachedModels.empty(); ++i) {
            const float ang = (6.283185f * float(i)) / float(std::max(1, count)) + float(rand() % 30 - 15) * 0.01f;
            const float dist = 16.f + float(rand() % 8);
            Vector3 pos = game::vec(liveAnchor.x + std::cos(ang) * dist, liveAnchor.y + std::sin(ang) * dist, liveAnchor.z + 1.0f);
            float gz = pos.z;
            if (game::groundZ(pos, &gz)) pos.z = gz + 0.3f;
            else pos.z = liveAnchor.z + 0.3f;

            Ped p;
            const uint64_t key = g_cachedModels[size_t(i) % g_cachedModels.size()];
            if (!game::createPed(key, pos, ang * 57.29578f + 180.f, &p)) continue;
            equipEnemyWeapon(p, weap);
            if (isFrenzy) PED::SET_PED_MOVE_RATE_OVERRIDE(p, 1.35f);
            setupCombat(p, me);
            WaveEnemy we;
            we.ped = p;
            spawned.push_back(we);
        }

        if (isVehWave && g_active && !g_cachedModels.empty()) {
            const uint64_t vkey = pickRandomVehicleKey();
            if (vkey) {
                const float ang = float(rand() % 360) * 0.0174533f;
                Vector3 vpos = game::vec(liveAnchor.x + std::cos(ang) * 28.f, liveAnchor.y + std::sin(ang) * 28.f, liveAnchor.z + 1.0f);
                float gz = vpos.z;
                if (game::groundZ(vpos, &gz)) vpos.z = gz + 0.5f;
                Vehicle v;
                if (game::createVehicle(vkey, vpos, ang * 57.29578f + 180.f, &v)) {
                    g_vehicles.push_back(v);
                    for (int seat = -1; seat <= 0 && g_active; ++seat) {
                        Ped vp;
                        const uint64_t pk = g_cachedModels[0];
                        if (game::createPed(pk, vpos, 0.f, &vp)) {
                            PED::SET_PED_INTO_VEHICLE(vp, v, seat);
                            equipEnemyWeapon(vp, kWeapSmg);
                            setupCombat(vp, me);
                            if (seat == -1) TASK::TASK_VEHICLE_CHASE(vp, me, 0);
                            WaveEnemy we;
                            we.ped = vp;
                            spawned.push_back(we);
                        }
                    }
                }
            }
        }

        if (hasBoss && g_active && !g_cachedModels.empty()) {
            const float ang = float(rand() % 360) * 0.0174533f;
            Vector3 pos = game::vec(liveAnchor.x + std::cos(ang) * 20.f, liveAnchor.y + std::sin(ang) * 20.f, liveAnchor.z + 1.0f);
            float gz = pos.z;
            if (game::groundZ(pos, &gz)) pos.z = gz + 0.3f;
            else pos.z = liveAnchor.z + 0.3f;

            Ped bossPed;
            if (game::createPed(g_cachedModels[0], pos, ang * 57.29578f + 180.f, &bossPed)) {
                ENTITY::SET_ENTITY_MAX_HEALTH(bossPed, 1500);
                ENTITY::SET_ENTITY_HEALTH(bossPed, 1500, Entity{}, FALSE, FALSE);
                equipEnemyWeapon(bossPed, kWeapRifle);
                setupCombat(bossPed, me);
                WaveEnemy we;
                we.ped = bossPed;
                we.boss = true;
                spawned.push_back(we);
            }
        }

        if (spawned.empty()) {
            util::log("waves: wave %d spawned 0 enemies, stopping survival", waveNum);
            g_active = false;
            g_wave = 0;
            g_nextWaveAt = 0.0;
            restoreCriminal();
            restoreWanted();
            util::notify("%s", i18n::tr("Wave Survival: Could not spawn enemies (see ViceHook.log).").c_str());
            return;
        }
        util::log("waves: wave %d spawned %zu enemies", waveNum, spawned.size());
        for (const WaveEnemy& we : spawned) g_enemies.push_back(we);
        if (hasBoss)
            util::toast(i18n::tr("Boss Wave %d started (%d enemies + Mini-Boss)!").c_str(), waveNum, std::max(0, int(spawned.size()) - 1));
        else if (isFrenzy)
            util::toast(i18n::tr("Frenzy Wave %d! Fast melee rushers incoming (%d)!").c_str(), waveNum, int(spawned.size()));
        else if (isVehWave)
            util::toast(i18n::tr("Reinforcement Wave %d! Enemy vehicle squad incoming!").c_str(), waveNum);
        else
            util::toast(i18n::tr("Wave %d started (%d enemies)!").c_str(), waveNum, int(spawned.size()));
    });
    if (!posted) g_spawning = false;
}

void startSurvival() {
    loadRecords();
    clearEnemies();
    snapshotCriminal();
    g_active = true;
    g_wave = 1;
    g_kills = 0;
    g_streak = 0;
    g_lastHp = -1;
    g_adrenalineUntil = 0.0;
    g_hasArenaCenter = false;
    g_nextWaveAt = 0.0;
    g_nextTaskAt = 0.0;
    g_nextAmmoAt = 0.0;
    suppressWanted(game::me());

    const ArenaDef& a = kArenas[std::max(0, std::min(g_arena, int(sizeof(kArenas) / sizeof(kArenas[0])) - 1))];
    if (a.locId) {
        locations::teleportTo(a.locId);
        util::notify(i18n::tr("Teleported to %s — Wave 1 incoming!").c_str(), i18n::tr(a.name).c_str());
        g_nextWaveAt = util::now() + 2.5;
        g_wave = 0;
    } else {
        g_center = game::coords(game::me());
        g_arenaCenter = g_center;
        g_hasArenaCenter = true;
        util::notify("%s", i18n::tr("Wave Survival started here!").c_str());
        spawnWave(1);
    }
}
}  // namespace

void stop() {
    if (!g_active && g_enemies.empty() && g_vehicles.empty()) return;
    saveRecordsIfBetter();
    g_active = false;
    g_wave = 0;
    g_nextWaveAt = 0.0;
    if (g_adrenalineUntil > 0.0) {
        MISC::SET_TIME_SCALE(1.0f);
        g_adrenalineUntil = 0.0;
    }
    g_hasArenaCenter = false;
    restoreCriminal();
    g_savedCrimValid = false;
    restoreWanted();
    clearEnemies();
    util::toast("%s", i18n::tr("Wave Survival stopped").c_str());
}

int buildMenu() {
    loadRecords();
    static int id = -1;
    if (id >= 0) return id;
    id = ui::create("Wave Survival", "waves");
    std::vector<std::string> arenaNames;
    for (const ArenaDef& a : kArenas) arenaNames.push_back(a.name);

    ui::get(id)
        .action("Start Wave Survival",
                "Teleports you to the selected arena and spawns escalating waves of enemies that rush you.",
                [] { startSurvival(); })
        .action("Stop & Clear", "Ends Wave Survival and removes all spawned wave enemies.", [] { stop(); })
        .action("Call Backup (2 Guards)", "Spawns 2 armed bodyguards to fight alongside you.",
                [] { bodyguards::spawnSquad(2); })
        .info("Best Record", "Highest wave and kill count reached in Wave Survival.", [] {
            loadRecords();
            return util::fmt(i18n::tr("Wave %d (%d kills)").c_str(), g_bestWave, g_bestKills);
        })
        .list("Difficulty", &g_difficulty, {"Easy", "Normal", "Hard"},
              "Automatically sets starting enemies, per-wave scaling, max cap, and enemy weapon speed.",
              [] { applyDifficulty(); ui::refresh(); })
        .list("Arena", &g_arena, arenaNames, "Where Wave Survival takes place when started.")
        .list("Enemy Type", &g_enemyKind, {"All Gangs", "Male Gangs", "Female Gangs"},
              "Which ped models spawn in waves.")
        .list("Weapon Mode", &g_weaponMode, {"Progressive", "Melee Rush", "Armed"},
              "Progressive starts with melee/pistols and scales to rifles; Melee Rush spawns fist/knife rushers.")
        .toggle("Radar Blips", &g_radarBlips, "Shows all wave enemies on the minimap/radar (Mini-Boss shown with a skull).")
        .toggle("Wave Rewards", &g_waveRewards, "Grants starter Pistol on Wave 1, SMG on Wave 2, Carbine on Wave 3, and restores health each wave.")
        .toggle("Mini-Boss Waves", &g_bossWaves, "Every 5th wave spawns a tough Mini-Boss with extra health and a heavy rifle (drops +3 RPG rockets).")
        .toggle("Special Waves", &g_specialWaves, "Adds fast melee Frenzy waves (every 3rd wave) and Vehicle Reinforcement waves (every 4th wave).")
        .toggle("Killstreak Bonus", &g_killstreak, "Every 10 kills without taking damage triggers a health boost and 3s adrenaline slow-motion.")
        .toggle("Arena Boundary", &g_arenaBoundary, "Shows a HUD warning if you wander more than 110 m away from the arena center.")
        .integer("Starting Enemies", &g_startCount, 3, 16, 1, "%d", "Number of enemies in Wave 1.")
        .integer("Extra Per Wave", &g_perWave, 1, 8, 1, "%d", "How many extra enemies are added each wave.");
    return id;
}

void tick(double now) {
    if (!g_active) return;
    const Ped me = game::me();
    if (!game::exists(me)) return;
    if (PED::IS_PED_DEAD_OR_DYING(me, TRUE)) {
        const int finalWave = std::max(1, g_wave);
        const int finalKills = g_kills;
        g_wave = finalWave;
        stop();
        util::notify(i18n::tr("You died on Wave %d (%d kills)").c_str(), finalWave, finalKills);
        return;
    }

    // Track damage for killstreak reset & expire adrenaline slow-mo
    const int hp = ENTITY::GET_ENTITY_HEALTH(me);
    if (g_lastHp >= 0 && hp < g_lastHp) g_streak = 0;
    g_lastHp = hp;
    if (g_adrenalineUntil > 0.0 && now >= g_adrenalineUntil) {
        g_adrenalineUntil = 0.0;
        MISC::SET_TIME_SCALE(1.0f);
    }

    // Keep wanted level cleared, criminal profile protected, and reserve ammo unlimited (reload stays active)
    if (now >= g_nextAmmoAt) {
        g_nextAmmoAt = now + 0.25;
        suppressWanted(me);
        restoreCriminal();
        refillReserveAmmo(me);
    }

    // Remove dead enemies, clean up their radar blips, count kills, trigger killstreaks & boss RPG drops
    for (size_t i = 0; i < g_enemies.size();) {
        WaveEnemy& e = g_enemies[i];
        if (!game::exists(e.ped) || PED::IS_PED_DEAD_OR_DYING(e.ped, TRUE) || ENTITY::GET_ENTITY_HEALTH(e.ped) <= 0) {
            if (game::exists(e.ped)) {
                g_deadBodies.push_back(e.ped);
                ++g_kills;
                ++g_streak;
                if (e.boss) dropBossRpg();
                if (g_killstreak && g_streak > 0 && (g_streak % 10 == 0)) {
                    const int maxHp = ENTITY::GET_ENTITY_MAX_HEALTH(me, FALSE);
                    if (maxHp > 0) {
                        const int healed = std::min(maxHp, hp + std::max(1, (maxHp - hp) / 2));
                        ENTITY::SET_ENTITY_HEALTH(me, healed, Entity{}, FALSE, FALSE);
                        g_lastHp = healed;
                    }
                    g_adrenalineUntil = now + 3.0;
                    MISC::SET_TIME_SCALE(0.55f);
                    util::toast(i18n::tr("Killstreak %d! Adrenaline Rush & Heal!").c_str(), g_streak);
                }
            }
            removeEnemyBlip(e);
            g_enemies.erase(g_enemies.begin() + long(i));
        } else {
            updateEnemyBlip(e);
            ++i;
        }
    }

    // Keep all living enemies rushing & fighting the player without resetting their aim every second
    // (IS_PED_IN_COMBAT reads 0 in GTA VI 1.0.2.1 even while shooting; see bodyguards.cpp)
    if (now >= g_nextTaskAt && !g_enemies.empty()) {
        g_nextTaskAt = now + 0.5;
        for (WaveEnemy& e : g_enemies) {
            if (PED::IS_PED_IN_ANY_VEHICLE(e.ped, FALSE, FALSE, FALSE)) continue;
            if (e.taskedAt == 0.0 || (now - e.taskedAt >= 8.0 && !PED::IS_PED_SHOOTING(e.ped) && !PED::IS_PED_IN_MELEE_COMBAT(e.ped))) {
                setupCombat(e.ped, me);
                e.taskedAt = now;
            }
        }
    }

    // Advance to next wave when current wave is cleared (or launch Wave 1 after arena teleport)
    if (!g_spawning && !jobs::busy() && g_enemies.empty()) {
        if (g_nextWaveAt <= 0.0) {
            saveRecordsIfBetter();
            clearDeadBodies();
            for (size_t vi = 0; vi < g_vehicles.size();) {
                if (game::exists(g_vehicles[vi]) && g_vehicles[vi] != game::vehicle()) {
                    Entity ent = g_vehicles[vi];
                    game::deleteEntity(ent);
                }
                g_vehicles.erase(g_vehicles.begin() + long(vi));
            }
            g_nextWaveAt = now + 3.5;
            if (g_wave >= 1) util::toast(i18n::tr("Wave %d cleared! Next wave in 3.5s...").c_str(), g_wave);
        } else if (now >= g_nextWaveAt) {
            g_nextWaveAt = 0.0;
            ++g_wave;
            spawnWave(g_wave);
        }
    }
}

void drawHud() {
    if (!g_active || ui::hidden() || !game::exists(game::me())) return;
    const float w = ui::PX(340.f), h = ui::PY(28.f);
    const float x = 0.5f - w * 0.5f, y = ui::PY(18.f);
    ui::rect(x, y, w, h, 0x0F1115D8);
    ui::rect(x, y, ui::PX(3.f), h, ui::accent());
    std::string msg = g_wave == 0
        ? i18n::tr("Wave Survival: Preparing arena...")
        : util::fmt(i18n::tr("Wave %d  •  Enemies: %d  •  Kills: %d").c_str(), g_wave, int(g_enemies.size()), g_kills);
    ui::text(msg, x + w * 0.5f, y + h * 0.5f, 0.0135f, 0xF1F5F9FF, 1);

    if (g_arenaBoundary && g_hasArenaCenter && g_wave >= 1) {
        const float d = game::dist(game::coords(game::me()), g_arenaCenter);
        if (d > 110.f) {
            const float wy = y + h + ui::PY(6.f);
            ui::rect(x, wy, w, ui::PY(24.f), 0x7F1D1DE0);
            ui::text(util::fmt(i18n::tr("Return to the arena! (%dm away)").c_str(), int(d)),
                     x + w * 0.5f, wy + ui::PY(12.f), 0.0125f, 0xFEE2E2FF, 1);
        }
    }
}
}  // namespace waves
