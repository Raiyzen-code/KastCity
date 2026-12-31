// KastCity - entry point. Two script fibers: the UI fiber (input, menu, per-frame features, HUD) never
// waits; the worker fiber (jobs.cpp) runs anything that has to wait for the game. Only one copy of KastCity runs a
// game (instance.cpp): any other copy's UI fiber waits in instance::waitForTurn and does nothing.
#include "kastcity.h"
#include "phone.h"
#include "kc_services.h"

#include <chrono>

HMODULE g_module = nullptr;
bool g_unloaded = false;

// The version, where update.bat and install.bat /list read it from KastCity.asi without loading it (older builds are
// read by their "v<version>" string). Kept in the file by the linker's /include below.
extern "C" {
extern const char kastcity_version_marker[];
const char kastcity_version_marker[] = "KASTCITY-VERSION:" KASTCITY_VERSION_STRING ":";
}
#ifdef _MSC_VER
#pragma comment(linker, "/include:kastcity_version_marker")
#endif

namespace {
// What each of KastCity's per-frame steps costs on the game's script thread, logged every 10 s (ViceHook.log, "perf:"):
// the whole frame's average and worst, and the five steps that took the most. Off: nothing is timed (one flag read a step).
namespace perf {
bool g_on = false;
struct Step { const char* name; double sum, worst; };
Step g_steps[64];
int g_count = 0;
double g_frameSum = 0, g_frameWorst = 0, g_since = -1;
int g_frames = 0;
std::chrono::steady_clock::time_point g_frameStart;
void addMs(const char* name, double ms) {
    for (int i = 0; i < g_count; ++i)
        if (g_steps[i].name == name) {
            g_steps[i].sum += ms;
            g_steps[i].worst = std::max(g_steps[i].worst, ms);
            return;
        }
    if (g_count < 64) g_steps[g_count++] = {name, ms, ms};
}
void add(const char* name, std::chrono::steady_clock::time_point t0) {
    addMs(name, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
}
void frameStart() { if (g_on) g_frameStart = std::chrono::steady_clock::now(); }
void frameEnd(double now) {
    if (!g_on) return;
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - g_frameStart).count();
    g_frameSum += ms;
    g_frameWorst = std::max(g_frameWorst, ms);
    ++g_frames;
    if (g_since < 0) g_since = now;
    if (now - g_since < 10.0 || g_frames == 0) return;
    Step top[5] = {};
    for (int i = 0; i < g_count; ++i) {
        Step s = g_steps[i];
        for (int k = 0; k < 5; ++k)
            if (!top[k].name || s.sum > top[k].sum) std::swap(s, top[k]);
    }
    std::string line;
    for (const Step& t : top)
        if (t.name) line += util::fmt("%s%s %.3f ms avg, %.2f worst", line.empty() ? "" : "; ", t.name, t.sum / g_frames, t.worst);
    util::log("perf: %d frames in %.0f s (%.1f a second): KastCity %.3f ms a frame on average, %.2f ms at worst. Most: %s", g_frames,
              now - g_since, g_frames / (now - g_since), g_frameSum / g_frames, g_frameWorst, line.c_str());
    g_count = 0;
    g_frameSum = g_frameWorst = 0;
    g_frames = 0;
    g_since = now;
}
}  // namespace perf
#define PERF(name, call) \
    do { \
        if (!perf::g_on) { call; break; } \
        const auto perfT0_ = std::chrono::steady_clock::now(); \
        call; \
        perf::add(name, perfT0_); \
    } while (0)

// you (Wardrobe, Model Changer and Animations too), Vehicle what's about the car you're in, Teleport every way to move
// yourself, Spawner every way to make someone or something appear, World the world (Time & Weather too). Each feature
// is in one place; Addons shows only while there's an addon.
void buildMenus() {
    const int home = ui::create("Main Menu", "main_menu");  // id 0: where the menu opens
    const int wardrobeM = wardrobe::buildMenu();
    const int animsM = anims::buildMenu();
    const int modelChangerM = peds::buildMenu();
    const int playerM = player::buildMenu(wardrobeM, modelChangerM, animsM);
    const int weaponsM = weapons::buildMenu();
    const int vehicleM = vehicles::buildOptions();
    const int locs = locations::buildMenu();
    const int teleportM = bookmarks::buildMenu();
    const int vspawner = vehicles::buildSpawner();
    const int guardsM = bodyguards::buildMenu();
    const int hashM = hashspawn::buildMenu();
    const int sandboxM = sandbox::buildMenu();
    const int spoonerM = spooner::buildMenu();
    const int spawnerM = ui::create("Spawner", "spawner");
    const int timeM = world::buildTime();
    const int worldM = world::buildWorld(timeM);
    const int npcM = npc::buildMenu();
    const int visualsM = visuals::buildMenu();
    const int creator = freecam::buildMenu();
    const int mission = world::buildMission();
    const int addonsM = addons::buildMenu();
    const int perfM = kc::perf::buildMenu();
    const int settingsM = settingsm::buildMenu();
    const int favoritesM = favorites::buildMenu();  // 0.13.0
    const int searchM = search::buildMenu();        // 0.13.0: last, so every page it searches exists
    (void)locs;

    ui::get(spawnerM)
        .link("Vehicle Spawner", vspawner, "Every vehicle by category, with police, coast guard, military and taxi "
              "versions. Spawn inside, no trackers, despawn the previous one.")
        .link("Ped Spawner", peds::spawnerMenu(), "Any ped in front of you: story characters, police, gangs, animals, by "
              "category or by name, and dressed as you like.")
        .link("Bodyguards", guardsM, "Armed guards that follow you, ride with you and fight anyone who comes for you.")
        .link("Pet Companion", pets::buildMenu(), "Adopt a dog, cat, or alligator that follows, guards, rides with you, or sits in your arms.")
        .link("Spawn by Hash", hashM, "Spawn anything by hash or name: vehicles, peds, objects, "
              "clothing, vehicle parts, weapons and presets. Ctrl+V pastes.",
              [] { hashspawn::preset(hashspawn::kAuto); })
        .markNew("0.12.0")
        .link("Item Spawner", items::buildMenu(), "Put any item in your inventory: STAKS cards, treasures, "
              "magazines, story items, food, tools and more. Missing Only shows what you missed.")
        .markNew("0.13.0");
    ui::get(creator)
        .toggle("Clean Recording Mode", &ui::settings.cleanMode,
                "For recording: while the menu is closed, KastCity draws nothing on screen. Hotkey in Settings > "
                "Hotkeys.")
        .noSave();  // always starts off, so a fresh game never hides the menu's notifications
    settingsm::hotkeyRow(ui::get(creator), ui::Hotkey::CleanMode, "Clean Recording Hotkey");
    settingsm::hotkeyRow(ui::get(creator), ui::Hotkey::Ghost, "Ghost Observer Hotkey");
    const int backupPromptM = ui::create("Önceki Ayarlar (Yedek)", "backup_prompt");
    ui::get(backupPromptM).remember = false;
    ui::get(backupPromptM).rebuild = [](ui::Menu& m) {
        const std::string promptDesc = util::fmt("Yedek Bulundu: Önceki oturumdan %d kayıtlı ayar var. Yüklemek ister misin?", remember::pendingCount());
        m.action(util::fmt("Evet, Ayarları Yükle (%d)", remember::pendingCount()),
                 promptDesc,
                 [] { remember::loadBackup(); ui::goHome(); })
            .action("Hayır, Sıfırdan Başla",
                    promptDesc,
                    [] { remember::startFresh(); ui::goHome(); });
    };
    ui::setStartupMenu(backupPromptM);

    ui::get(home).rebuild = [=](ui::Menu& m) {
        m.link("Search All", searchM, "Find anything as you type: every option and page, plus vehicles, peds, "
               "animations and places. Use a result there or press Right to go to it. / opens it anywhere.",
               [] { search::beginTyping(); })
            .markNew("0.13.0")
            .link("Favorites", favoritesM, "Your own shortlist of up to 50 rows and pages, plus favorite vehicles, "
                  "peds, weapons, items, places and animations. = adds or removes a row; Shift+= the page.")
            .val([] { return util::fmt("%d", favorites::count() + favorites::thingTotal()); })
            .markNew("0.13.0");
        m.link("Player", playerM, "God mode, health, wanted level, movement, clothes, becoming anyone, animations, "
               "cash, Jason and Lucia.")

            .link("Weapons", weaponsM, "Every weapon by name, loadouts, infinite ammo, explosive rounds and gun modes.")
            .link("Vehicle", vehicleM, "Repair and flip, Auto Drive, mods (paint, presets, siren, nitrous), "
                  "performance, grip, vehicle jump, fuel and the speedometer.")
            .link("Teleport", teleportM, "The waypoint, Undo Last Teleport, 1,400+ named places, your saved locations, coordinates.")
            .link("Spawner", spawnerM, "Vehicles, peds and bodyguards.")
            .link("World", worldM, "Time and weather, clear the area, freeze traffic, riot mode, traffic and peds, gravity, "
                  "reveal the map.")
            .link("NPC Inspector", npcM, "Director mode: scan, select and mark the peds around you, then command them, give them "
                  "weapons or dress them.")
            .link("Visuals", visualsM, "ESP for peds and vehicles, waypoint marker, crosshair, minimap blips, radar, "
                  "info panel, hide from capture.")
            .link("Creator & Freecam", creator, "Ghost Observer, detached freecam, clean recording mode.")
            .link("Spooner", spoonerM, "Place objects, vehicles and peds from a free camera: select, drag, turn, "
                  "edit and attach them. By Kyuhl (PR #106).")
            .link("Sandbox", sandboxM, "24 toys for the world: Tornado, Black Hole, Vehicle Gun, Super Punch, "
                  "Telekinesis, Meteor Shower and more. By Gamen0ut (PR #174).")

            .link("Mission", mission, "Force a mission fail.");
        m.action("2D Telefon (WebView2)", "Oyun içi WebView2 telefon tarayıcısını açar/kapatır (Kısayol: HOME).", [] {
            ui::close();
            phone::toggle();
        });
        m.link("Performans", perfM, "Tamamen elle açılan donanım dostu VRAM koruma, EcoQoS/I/O, yoğunluk ve uzak temizlik ayarları.");
        if (addons::known() > 0)
            m.link("Addons", addonsM, "Pages added by other plugins that use KastCity's addon API.");
        m.link("Settings", settingsM, "Appearance, language, hotkeys, Remember Options, NEW tags, experimental "
               "options, and turning everything off.");
    };
}

void uiMain() {
    // One UI per copy: a host that starts this script twice gets one menu, not two that both act on every key.
    static bool started = false;
    if (started) {
        util::log("UI script started a second time in this copy: the second one stops");
        return;
    }
    started = true;
    instance::waitForTurn();  // another copy of KastCity may already run this game: then nothing below runs
    srand(GetTickCount());
    settingsm::load();
    kc::perf::syncSystemSettings();
    {
        util::Ini ini;
        ini.load(util::dataDir() + L"settings.ini");
        perf::g_on = ini.geti("perf_log", 0) != 0;
        if (perf::g_on) {
            util::log("perf: perf_log=1: KastCity's per-frame steps are timed and logged every 10 s");
            // ViceHook 0.3.4 times its own share too (the overlay's repaints, keys and pads): one switch for both.
            if (HMODULE vh = GetModuleHandleW(L"ViceHook.dll"))
                if (auto on = reinterpret_cast<void (*)(BOOL)>(reinterpret_cast<void*>(GetProcAddress(vh, "setPerfLog"))))
                    on(TRUE);
        }
    }
    keybinds::load();
    remember::load();
    speedometer::load();
    visuals::load();
    models::load();
    bookmarks::load();
    locations::load();
    phone::init();
    buildMenus();
    remember::snapshotDefaults();  // every module has loaded its own settings: what the rows hold now is their default

    // One log line for the start (the notification says the same, so it isn't logged a second time).
    const uint32_t ver = getGameVersion();
    const std::string key = ui::keyName(ui::hotkey(ui::Hotkey::Menu));
    util::log("v%s ready (game %u, ViceHook %06X, %s): %s opens the menu", KASTCITY_VERSION_STRING, ver, getHookVersion(),
              ui::layerName(), key.c_str());
    if (ver != KASTCITY_GAME_BUILD)
        util::toast("KASTCITY v%s: test edilmemiş oyun sürümü %u (" KASTCITY_GAME_BUILD_STR " için)", KASTCITY_VERSION_STRING, ver);
    else
        util::toast("KASTCITY v%s hazır: %s menüyü açar (kol: %s)", KASTCITY_VERSION_STRING, key.c_str(),
                    ui::padComboName(ui::padCombo(ui::Hotkey::Menu)).c_str());

    bool recovered = false;
    double last = util::now();
    for (;;) {
        const double now = util::now();
        const float dt = float(std::min(0.1, std::max(0.0, now - last)));
        last = now;
        if (!instance::heartbeat(now)) {  // another copy took this game over: stand by until it's ours again
            instance::waitForTurn();
            last = util::now();
            continue;
        }
        if (!g_unloaded) {
            perf::frameStart();
            if (!recovered && game::me().valid()) {
                freecam::recoverAfterReload();
                noclip::recoverAfterReload();
    spooner::recoverAfterReload();
    sandbox::recoverAfterReload();
                recovered = true;
            }
            PERF("pads::tick", pads::tick());       // the pad reader's log lines; the game's GameInput filter (pads.cpp)
            PERF("ui::tick", ui::tick(now, dt));
            PERF("phone::tick", phone::tick());
            PERF("aimassist::tick", aimassist::tick(now));  // input first: features below read this frame's keys
            if (!phone::isTyping()) {
                if (ui::hotkeyPressed(ui::Hotkey::CleanMode)) {
                    ui::settings.cleanMode = !ui::settings.cleanMode;
                    if (!ui::settings.cleanMode) util::notify("Clean recording mode off");
                }
                if (ui::hotkeyPressed(ui::Hotkey::ReloadPlugins)) {
                    util::log("hotkeys: Reload Plugins (pad)");
                    if (ui::vhReloadable()) {
                        phone::shutdown(false);
                        kc::perf::shutdown(false);
                        addons::shutdown();
                        ui::vhReload();
                    } else {
                        util::notify("This ViceHook.dll can't reload on a pad combo: install KastCity 0.11.0's ViceHook.dll (update.bat)");
                    }
                }
                PERF("keybinds::tick", keybinds::tick(now));  // Key Bindings (0.11.0): after the menu, which had this frame's keys first
                PERF("search::tick", search::tick(now));      // Search All and Favorites' hotkeys (0.13.0)
                PERF("favorites::tick", favorites::tick(now));
                PERF("bookmarks::tickHotkeys", bookmarks::tickHotkeys());
            }

            PERF("models::validateSome", models::validateSome(40));
            PERF("game::learnRotationUnits", game::learnRotationUnits());
            PERF("game::trackAim", game::trackAim(now));
            PERF("player::tick", player::tick(now));
            PERF("failsafe::tick", failsafe::tick(now));
            PERF("criminal::tick", criminal::tick(now));
            PERF("trainingMenu::tick", trainingMenu::tick(now));
            PERF("relation::tick", relation::tick(now));
            PERF("heat::tick", heat::tick(now));
            PERF("remember::tick", remember::tick(now));
            PERF("weapons::tick", weapons::tick(now));
            PERF("vehicles::tick", vehicles::tick(now));
            PERF("wardrobe::tick", wardrobe::tick(now));
            PERF("teleport::tick", teleport::tick(now));
            PERF("speedometer::tick", speedometer::tick(now));
            PERF("visuals::tick", visuals::tick(now));
            PERF("aimassist::draw", aimassist::draw());
            PERF("peds::tick", peds::tick(now));
            PERF("wearlook::tick", wearlook::tick(now));  // Wear Their Look: the look put back when the game dresses Jason or Lucia again (0.11.0)
            PERF("game::transformTick", game::transformTick(now));
            PERF("npc::tick", npc::tick(now));
            PERF("bodyguards::tick", bodyguards::tick(now));
            PERF("kc::perf::tick", kc::perf::tick(now, dt));
            PERF("world::tick", world::tick(now));
            PERF("sandbox::tick", sandbox::tick(now));
            PERF("waves::tick", waves::tick(now));
            PERF("pets::tick", pets::tick(now));
            PERF("noclip::tick", noclip::tick(now, dt));
            PERF("animals::tick", animals::tick(now));
            PERF("freecam::tick", freecam::tick(now, dt));
            PERF("spooner::tick", spooner::tick(now, dt));
            PERF("vspawn::tickLate", vspawn::tickLate(now));  // 0.13.1: what a create given up on makes is removed  // Spooner (0.12.0, Kyuhl's #106): after the freecam

            PERF("bodyshape::tick", bodyshape::tick(now));
            PERF("addons::tick", addons::tick(now, dt));
            PERF("npc::drawHud", npc::drawHud());
            PERF("freecam::drawHud", freecam::drawHud());
            PERF("spooner::drawHud", spooner::drawHud());
            PERF("waves::drawHud", waves::drawHud());
            PERF("noclip::drawHud", noclip::drawHud());
            PERF("visuals::draw", visuals::draw());
            PERF("speedometer::draw", speedometer::draw());
            perf::frameEnd(now);
        }
        WAIT(0);
    }
}
}  // namespace

namespace perflog {
bool on() { return perf::g_on; }
void add(const char* name, double ms) { if (perf::g_on) perf::addMs(name, ms); }
}  // namespace perflog

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID reserved) {
    switch (reason) {
    case DLL_PROCESS_ATTACH:
        g_module = module;
        DisableThreadLibraryCalls(module);
        scriptRegister(module, uiMain);
        scriptRegister(module, jobs::workerMain);
        keyboardHandlerRegister(ui::onKeyboard);
        keyboardHandlerRegister(phone::onKeyboard);
        break;
    case DLL_PROCESS_DETACH:
        pads::shutdown();         // the game gets every pad button back; the HID reader ends (no natives)
        bodyshape::shutdown(reserved != nullptr);  // our pose callbacks off, once no game thread is inside them (no natives)
        spooner::shutdown();      // the game window's messages stop coming to this DLL (no natives)
        ui::shutdownInput();      // the same for the text boxes' key-message guard (0.13.0)
        weatherfix::shutdown();   // Fix Game Weather's three bytes back as the game has them (0.13.0)
        weather::shutdown();      // the game's own snow cover look and snow level back (0.13.0)
        wmods::shutdown();        // No Spread / No Recoil (Gamen0ut's #242): the game's values back (no natives)
        vpreview::shutdown();     // the vehicle pictures' thread stops (no natives)
        // DllMain always holds the OS Loader Lock (even on FreeLibrary/reload where reserved == nullptr):
        // never block on WaitForSingleObject, DXGI COM Release, or third-party addon callbacks here.
        // Clean blocking teardown runs on the script thread before ui::vhReload() and in Unload KastCity.
        kc::perf::shutdown(true);
        phone::shutdown(true);
        keyboardHandlerUnregister(phone::onKeyboard);

        keyboardHandlerUnregister(ui::onKeyboard);
        scriptUnregister(module);
        instance::release();      // a copy that waits can take the game over (no natives)
        break;
    }
    return TRUE;
}
