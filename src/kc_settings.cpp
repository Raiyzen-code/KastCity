// KastCity Module: kc_settings.cpp
#include "kastcity.h"
#include "kc_services.h"
#include "phone.h"
#include <set>
#include <chrono>
#include <cctype>

// === KastCity Unit: reset ===
#ifndef MOVEFILE_COPY_ALLOWED
#define MOVEFILE_COPY_ALLOWED 0x2
#endif


#include <ctime>

namespace resetkero {
namespace {
constexpr double kConfirm = 5.0;  // seconds to press a reset again
const wchar_t* const kSettingsFiles[] = {L"settings.ini", L"training.ini", L"bodyshape.ini"};

int g_armed = -1;           // which action was pressed once (0 everything, 1 settings, 2 characters)
double g_armedAt = 0;
bool g_busy = false;        // a reset is running
std::string g_lastBackup;   // this session's backup folder, for the page

// A second press within kConfirm of the first runs it; the first says what will happen.
bool confirmed(int which, const char* what) {
    const double now = util::now();
    if (g_armed == which && now - g_armedAt <= kConfirm) {
        g_armed = -1;
        return true;
    }
    g_armed = which;
    g_armedAt = now;
    util::notify("%s", i18n::tr(what).c_str());
    return false;
}

std::wstring stamp() {
    const std::time_t t = std::time(nullptr);
    char b[32] = "reset";
    if (const std::tm* lt = std::localtime(&t)) std::strftime(b, sizeof b, "reset-%Y%m%d-%H%M%S", lt);
    return util::toWide(b);
}

// UI fiber: switch every effect off, the way Turn Everything Off does, plus what only a reset undoes.
void effectsOff() {
    freecam::ghost(false);
    freecam::setActive(false);
    noclip::off();
    spooner::off();
    player::reset();
    world::reset();
    sandbox::reset();
    waves::stop();
    pets::stop();
    visuals::reset();
    npc::reset();
    vautodrive::reset();
    kc::perf::shutdown(false);
    addons::event(KASTCITY_EVENT_EFFECTS_OFF);
}

// UI fiber: the settings files moved aside and KastCity reloaded. False when nothing could be moved.
bool settingsNow() {
    effectsOff();
    bodyshape::off();       // the character's own body back while the module still knows what it wrote
    trainingMenu::reset();  // the locks off (it saves training.ini, held below)
    if (ui::vhKeysChangeable() && ui::vhKey(1) != VK_INSERT) ui::vhSetKey(1, VK_INSERT);  // ViceHook's reload key, as shipped
    const std::wstring dir = util::dataDir();
    std::vector<std::wstring> files;
    for (const wchar_t* f : kSettingsFiles) files.push_back(dir + f);
    const bool reloads = ui::vhReloadable();
    // Until the reload (or, without one, until the game restarts) nothing may write them again.
    util::holdFiles(files, reloads ? 120.0 : 1e12);
    const std::wstring backup = dir + L"backup\\" + stamp() + L"\\";
    CreateDirectoryW((dir + L"backup").c_str(), nullptr);
    CreateDirectoryW(backup.substr(0, backup.size() - 1).c_str(), nullptr);
    int moved = 0, missing = 0;
    for (size_t i = 0; i < files.size(); ++i) {
        if (!util::fileExists(files[i])) { ++missing; continue; }
        if (MoveFileExW(files[i].c_str(), (backup + kSettingsFiles[i]).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) ++moved;
        else util::log("reset: could not move %s aside", util::toUtf8(files[i]).c_str());
    }
    g_lastBackup = "KastCity\\backup\\" + util::toUtf8(backup.substr(dir.size() + 7, backup.size() - dir.size() - 8));
    util::log("reset: settings back to defaults: %d file%s moved to %s (%d not there)%s", moved, moved == 1 ? "" : "s", g_lastBackup.c_str(), missing,
              reloads ? ", reloading KastCity" : ", this ViceHook can't reload plugins: at the next game start");
    if (moved + missing < int(files.size())) {
        util::notify(i18n::tr("Reset KastCity: a settings file couldn't be moved aside (see ViceHook.log)").c_str());
        return false;
    }
    if (reloads) {
        util::notify(i18n::tr("KastCity's settings are back to their defaults (the old ones are in %s). Reloading KastCity...").c_str(),
                     g_lastBackup.c_str());
        phone::shutdown(false);
        kc::perf::shutdown(false);
        addons::shutdown();
        ui::vhReload();
    } else {
        util::notify(i18n::tr("KastCity's settings are back to their defaults (the old ones are in %s). Restart the game to finish: until then nothing is saved").c_str(),
                     g_lastBackup.c_str());
    }
    return true;
}

// Worker fiber: Jason and Lucia back as they were before KastCity. How many were restored.
int charactersNow() {
    wardrobe::stayUndressedOff("you reset your characters");
    const bool dressed = wardrobe::dressFromWardrobe(false);
    util::log("reset: wardrobe restored=%d", dressed ? 1 : 0);
    return dressed ? 1 : 0;
}

// UI fiber, then a job: the characters, then (everything) the settings back on the UI fiber.
void characters(bool thenSettings) {
    if (g_busy) return util::toast("%s", i18n::tr("Reset KastCity is already running").c_str());
    g_busy = true;
    bodyshape::resetAll();  // their own body back, and nothing held any more
    trainingMenu::reset();
    const bool posted = jobs::post(i18n::tr("Resetting your characters").c_str(), [thenSettings] {
        const int n = charactersNow();
        if (n) util::notify("%s", i18n::tr("Reset KastCity: your character is back as they were. Save the game so it sticks").c_str());
        else util::notify("%s", i18n::tr("Reset KastCity: body shape and training locks reset").c_str());
        if (thenSettings) settingsNow();
        g_busy = false;
    });
    if (!posted) {
        g_busy = false;
        util::notify("%s", i18n::tr("Reset KastCity: busy, try again in a moment").c_str());
    }
}
}  // namespace

int buildMenu() {
    static int id = -1;
    if (id >= 0) return id;
    id = ui::create("Reset KastCity", "reset_kastcity");
    ui::get(id).remember = false;
    ui::get(id).rebuild = [](ui::Menu& m) {
        m.action("Reset Everything", "Every setting back to default, and Jason and Lucia back as they were before "
                 "KastCity. Settings are backed up first; your saves stay. Press twice.", [] {
            if (confirmed(0, "Press Reset Everything again within 5 s: every setting back to its default and your characters back as they were"))
                characters(true);
        });
        m.action("Reset Settings to Defaults", "Every option, hotkey, key binding, the menu's look and Body Shape "
                 "back to how KastCity comes. Old settings are backed up and KastCity reloads. Press twice.", [] {
            if (!confirmed(1, "Press Reset Settings to Defaults again within 5 s: your current settings are backed up first")) return;
            if (g_busy) return util::toast("%s", i18n::tr("Reset KastCity is already running").c_str());
            settingsNow();
        });
        m.action("Reset Characters to Original", "Jason and Lucia back as they were before KastCity: no model or "
                 "look, Body Shape off, restored from their first good point. Settings stay. Press twice.", [] {
            if (confirmed(2, "Press Reset Characters to Original again within 5 s: Jason and Lucia go back to their first good look"))
                characters(false);
        });
        m.info("What Stays", "Your saved outfits, NPCs, vehicles, places, loadouts and looks always stay. Game "
               "progress (cash, training, story) is never set back.",
               [] { return g_lastBackup.empty() ? std::string() : g_lastBackup; });
    };
    return id;
}

#if !(defined(_WIN32) && defined(_MSC_VER))
void testArmReset() { g_armed = -1; g_armedAt = 0; g_busy = false; g_lastBackup.clear(); }
#endif
}  // namespace resetkero

// === KastCity Unit: settings ===
extern bool g_unloaded;  // main.cpp

namespace settingsm {
namespace {
std::wstring path() { return util::dataDir() + L"settings.ini"; }
int g_waiting = -1;  // the hotkey waiting for a key press (Settings > Hotkeys), or -1
int g_languageChoice = 0;

struct NativeCheck { const char* feature; const char* name; uint64_t id; };
// The natives each feature group stands on, checked with nativeExists in the running game.
const NativeCheck kChecks[] = {
    {"Spawner", "spawnVehicle (ViceHook)", 0},
    {"Spawner", "IS_MODEL_A_VEHICLE", 0xD21824F5CAB09D98ull},
    {"Spawner", "SET_PED_INTO_VEHICLE", 0x61E3F9C208A4F29Dull},
    {"Spawner", "DELETE_VEHICLE", 0x73B58F071DF56F62ull},
    {"Vehicle", "SET_VEHICLE_FIXED", 0x562E51A9867EED7Dull},
    {"Vehicle", "SET_VEHICLE_CHEAT_POWER_INCREASE", 0xAD41E5E73182066Bull},
    {"Vehicle", "MODIFY_VEHICLE_TOP_SPEED", 0x8B353295CA526C73ull},
    {"Vehicle", "GET_ENTITY_SPEED (speedometer)", 0x5ACC207E04945AEFull},
    {"Model", "SET_PLAYER_MODEL", 0x895CEAF912BFC7FFull},
    {"Model", "IS_MODEL_A_PED", 0x292E82253C0F6216ull},
    {"Story", "_CREATE_PERSISTENT_CHARACTER", 0x9A7C26AEB0891C98ull},
    {"NPC", "GET_PED_NEARBY_PEDS", 0x8173B594DC070A03ull},
    {"NPC", "GET_CLOSEST_PED", 0x58807E9B3CC54789ull},
    {"NPC", "GET_SCREEN_COORD_FROM_WORLD_COORD", 0x3374F13934AF2850ull},
    {"NPC", "TASK_COMBAT_PED", 0xF8453B7B0E991B7Bull},
    {"NPC", "TASK_FLEE_PED", 0x9202831602BAE8A5ull},
    {"NPC", "_GIVE_WEAPON_COLLECTION_TO_PED", 0x338DA2FB7665FB50ull},
    {"Weapons", "VI_GIVE_ITEM_TO_PED_ASYNC", 0xF6B90B9A3B4F8493ull},
    {"Weapons", "IS_PED_CARRYING_WEAPON (loadouts)", 0x2BD74AAD0D65E791ull},
    {"Weapons", "_REMOVE_PED_WEAPONS_OF_TYPE (loadouts)", 0xEA2BB98924C11E6Cull},
    {"Freecam", "CREATE_CAMERA", 0x15B993B9A8320786ull},
    {"Freecam", "RENDER_SCRIPT_CAMS", 0x1B6BD1B0CCD7EE98ull},
    {"World", "SET_TIME_SCALE", 0xAF7AB7A9697D509Full},
    {"World", "SET_WEATHER_TYPE", 0x01F6A4A5A6E8B0E5ull},
    {"World", "_SET_WEATHER_TYPE_FROZEN (Keep This Weather)", 0x247EEB5028B53208ull},
    {"World", "_GET_FORCED_WEATHER", 0x0A2C87B322A9F541ull},
    {"World", "CLEAR_AREA", 0x15882A4EC477D569ull},
};
}  // namespace

// settings.ini's name for a hotkey's pad combo: menu_key -> menu_pad.
static std::string padIniKey(ui::Hotkey h) {
    std::string k = ui::hotkeyIniKey(h);
    if (k.size() > 4 && k.compare(k.size() - 4, 4, "_key") == 0) k.resize(k.size() - 4);
    return k + "_pad";
}

// d-pad left included: pick another for the menu first).
static void bindPad(ui::Hotkey h, int combo) {
    std::string who;
    const std::string name = ui::padComboName(combo);
    if (ui::reservedPad(combo, &who)) {
        util::notify("%s is %s: pick another pair", name.c_str(), i18n::tr(who).c_str());
        return ui::refresh();
    }
    for (int j = 0; j < int(ui::Hotkey::Count); ++j) {
        if (j == int(h) || ui::padCombo(ui::Hotkey(j)) != combo) continue;
        util::notify("%s is already %s: change that one first", name.c_str(), i18n::tr(ui::hotkeyLabel(ui::Hotkey(j))).c_str());
        return ui::refresh();
    }
    if (keybinds::padUsed(combo, &who)) {  // a key binding's (0.11.0)
        util::notify("%s: change that key binding first", who.c_str());
        return ui::refresh();
    }
    ui::settings.pads[int(h)] = combo;
    save();
    if (combo & (0x0001 | 0x0002 | 0x0004 | 0x0008 | 0x1000 | 0x2000)) {
        if (h == ui::Hotkey::Menu)
            util::notify("%s: %s on a pad", i18n::tr(ui::hotkeyLabel(h)).c_str(), name.c_str());
        else  // a combo with a button the open menu moves with: it runs with the menu closed
            util::notify("%s: %s on a pad (with the menu closed)", i18n::tr(ui::hotkeyLabel(h)).c_str(), name.c_str());
    } else {
        util::notify("%s: %s on a pad", i18n::tr(ui::hotkeyLabel(h)).c_str(), name.c_str());
    }
    ui::refresh();
}

// setHookKey. Asked for on Discord: OptiScaler's overlay is on Insert too, so opening it reloaded every plugin.
static void rebindReload(int vk) {
    const ui::Hotkey h = ui::Hotkey::ReloadPlugins;
    const int now = ui::vhKey(1);
    if (!ui::vhKeysChangeable()) {
        util::notify("This ViceHook.dll keeps Insert for Reload Plugins: install KastCity 0.11.0's ViceHook.dll (update.bat)");
        return ui::refresh();
    }
    if (vk == ui::kCaptureClear) vk = 0;  // Esc: no key
    if (vk == now) {
        util::notify("%s unchanged", i18n::tr(ui::hotkeyLabel(h)).c_str());
        return ui::refresh();
    }
    std::string who;
    if (vk) {
        if (ui::reservedKey(vk, &who)) {
            util::notify("%s is %s: pick another key", ui::keyName(vk).c_str(), i18n::tr(who).c_str());
            return ui::refresh();
        }
        for (int j = 0; j < int(ui::Hotkey::Count); ++j) {
            if (j == int(h) || ui::hotkey(ui::Hotkey(j)) != vk) continue;
            if (ui::settings.keys[j] > 0) {  // picked: change that one first; automatic: it moves to a spare key
                util::notify("%s is already %s: change that one first", ui::keyName(vk).c_str(), i18n::tr(ui::hotkeyLabel(ui::Hotkey(j))).c_str());
                return ui::refresh();
            }
        }
        if (keybinds::keyUsed(vk, -1, &who)) {
            util::notify("%s: change that key binding first", who.c_str());
            return ui::refresh();
        }
    }
    if (!ui::vhSetKey(1, vk)) {
        util::notify("ViceHook didn't take %s for Reload Plugins", vk ? ui::keyName(vk).c_str() : i18n::tr("no key").c_str());
        return ui::refresh();
    }
    util::log("hotkeys: ViceHook's plugin reload: %s -> %s", now ? ui::keyName(now).c_str() : "none",
              vk ? ui::keyName(vk).c_str() : "none");
    if (vk)
        util::notify("%s: %s (kept in ViceHook.ini)", i18n::tr(ui::hotkeyLabel(h)).c_str(), ui::keyName(vk).c_str());
    else
        util::notify("%s: no key (the console's reload command and a pad combo still work)", i18n::tr(ui::hotkeyLabel(h)).c_str());
    ui::refresh();
}

// to automatic); Backspace, - or B alone: cancelled. Two hotkeys can't share a key or a combo, nor a hotkey and a key
// binding. Also for the pages of the features a hotkey runs (Vehicle > Auto Drive, Vehicle Jump). From akarakalp's #92
void rebindHotkey(ui::Hotkey h) {
    g_waiting = int(h);
    ui::refresh();
    ui::captureKey([h](int vk) {
        g_waiting = -1;
        if (!vk) {
            util::notify("%s unchanged", i18n::tr(ui::hotkeyLabel(h)).c_str());
            return ui::refresh();
        }
        if (vk & ui::kPadCaptured) return bindPad(h, vk & 0xFFFF);
        if (h == ui::Hotkey::ReloadPlugins) return rebindReload(vk);
        if (vk == ui::kCaptureClear) {  // Esc: no key; the menu can't be without one, so its goes back to automatic
            ui::settings.keys[int(h)] = h == ui::Hotkey::Menu ? 0 : -1;
            save();
            if (h == ui::Hotkey::Menu)
                util::notify("%s: back to %s (the menu always has a key)", i18n::tr(ui::hotkeyLabel(h)).c_str(), ui::keyName(ui::hotkey(h)).c_str());
            else
                util::notify("%s: no key", i18n::tr(ui::hotkeyLabel(h)).c_str());
            return ui::refresh();
        }
        std::string who;
        if (ui::reservedKey(vk, &who)) {
            util::notify("%s is %s: pick another key", ui::keyName(vk).c_str(), i18n::tr(who).c_str());
            return ui::refresh();
        }
        if (keybinds::keyUsed(vk, -1, &who)) {  // a key binding's, with or without Ctrl / Alt / Shift (0.11.0)
            util::notify("%s: change that key binding first", who.c_str());
            return ui::refresh();
        }
        // A key you picked for another hotkey: change that one first. One an automatic hotkey has: that one moves to a
        // spare key.
        int moved = -1;
        for (int j = 0; j < int(ui::Hotkey::Count); ++j) {
            if (j == int(h) || ui::hotkey(ui::Hotkey(j)) != vk) continue;
            if (ui::settings.keys[j] > 0) {
                util::notify("%s is already %s: change that one first", ui::keyName(vk).c_str(), i18n::tr(ui::hotkeyLabel(ui::Hotkey(j))).c_str());
                return ui::refresh();
            }
            moved = j;
        }
        ui::settings.keys[int(h)] = vk;
        save();
        if (moved >= 0)
            util::notify("%s: %s (%s moves to %s)", i18n::tr(ui::hotkeyLabel(h)).c_str(), ui::keyName(vk).c_str(),
                         i18n::tr(ui::hotkeyLabel(ui::Hotkey(moved))).c_str(), ui::keyName(ui::hotkey(ui::Hotkey(moved))).c_str());
        else
            util::notify("%s: %s", i18n::tr(ui::hotkeyLabel(h)).c_str(), ui::keyName(vk).c_str());
        ui::refresh();
    });
}

// Its key and its pad combo, short enough for the row: "F11", "F4 (auto) / RB+Left", "- / LB+Down", "-".
std::string hotkeyValue(ui::Hotkey h) {
    if (g_waiting == int(h) && ui::capturingKey())
        return i18n::tr(ui::captureLonePad() ? "Hold one, press another" : "Key or 2 pad buttons...");
    const std::string name = ui::keyName(ui::hotkey(h));
    const bool own = ui::settings.keys[int(h)] > 0 || h == ui::Hotkey::ReloadPlugins;  // ViceHook's key isn't "auto"
    std::string out = name.empty() ? std::string("-") : own ? name : util::fmt("%s (auto)", name.c_str());
    const int combo = ui::padCombo(h);
    if (combo) {
        std::string pad = ui::padComboName(combo);
        for (size_t at; (at = pad.find(" + ")) != std::string::npos;) pad.replace(at, 3, "+");
        out += " / " + pad;
    }
    return out;
}

// Right on a hotkey's row: its key back to automatic (none for the hotkeys without one), and no pad combo (the menu's
// back to RB + d-pad left).
void clearHotkey(ui::Hotkey h) {
    if (h == ui::Hotkey::ReloadPlugins && ui::vhKeysChangeable() && ui::vhKey(1) != VK_INSERT) {
        // ViceHook's key back to Insert, unless a hotkey or a key binding has Insert now.
        std::string who;
        bool taken = keybinds::keyUsed(VK_INSERT, -1, &who);
        for (int j = 0; j < int(ui::Hotkey::Count) && !taken; ++j)
            if (j != int(h) && ui::hotkey(ui::Hotkey(j)) == VK_INSERT)
                taken = true, who = util::fmt("Insert is the %s hotkey", i18n::tr(ui::hotkeyLabel(ui::Hotkey(j))).c_str());
        if (taken)
            util::notify("%s: Reload Plugins keeps its key", who.c_str());
        else
            ui::vhSetKey(1, VK_INSERT);
    }
    ui::settings.keys[int(h)] = 0;
    ui::settings.pads[int(h)] = 0;
    save();
    const std::string v = hotkeyValue(h);
    util::notify("%s cleared: %s", i18n::tr(ui::hotkeyLabel(h)).c_str(), v == "-" ? i18n::tr("no key").c_str() : v.c_str());
    ui::refresh();
}

// A key or a pad combo a hotkey has (ViceHook's reload key too, as Reload Plugins): who names it. For Key Bindings
void hotkeyRow(ui::Menu& m, ui::Hotkey h, const char* label) {
    m.action(label, util::fmt(i18n::tr("The %s hotkey. Press this, then a key, or hold one pad button and press "
                                       "another. Esc: no key. Right: back to automatic.").c_str(), i18n::tr(ui::hotkeyLabel(h)).c_str()),
             [h] { rebindHotkey(h); })
        .val([h] { return hotkeyValue(h); })
        .right([h] { clearHotkey(h); }, "Clear Hotkey")
        .noSave();
}

bool hotkeyUses(int vk, std::string* who) {
    if (vk <= 0) return false;
    for (int j = 0; j < int(ui::Hotkey::Count); ++j)
        if (j != int(ui::Hotkey::FavoriteRow) && ui::hotkey(ui::Hotkey(j)) == vk) {  // (that one works only in the open menu)
            if (who) *who = util::fmt("%s is the %s hotkey", ui::keyName(vk).c_str(), i18n::tr(ui::hotkeyLabel(ui::Hotkey(j))).c_str());
            return true;
        }
    return false;
}
bool hotkeyUsesPad(int combo, std::string* who) {
    std::string w;
    if (ui::reservedPad(combo, &w)) {
        if (who) *who = util::fmt("%s is %s", ui::padComboName(combo).c_str(), i18n::tr(w).c_str());
        return true;
    }
    for (int j = 0; j < int(ui::Hotkey::Count); ++j)
        if (ui::padCombo(ui::Hotkey(j)) == combo) {
            if (who) *who = util::fmt("%s is the %s hotkey", ui::padComboName(combo).c_str(), i18n::tr(ui::hotkeyLabel(ui::Hotkey(j))).c_str());
            return true;
        }
    return false;
}

void load() {
    util::Ini ini;
    ini.load(path());
    i18n::setLanguage(ini.get("language", "tr-TR"));
    ui::Settings& s = ui::settings;
    s.language = i18n::language();
    s.x = std::max(0.f, std::min(0.75f, ini.getf("menu_x", s.x)));
    s.y = std::max(0.f, std::min(0.40f, ini.getf("menu_y", s.y)));
    s.width = std::max(0.20f, std::min(0.34f, ini.getf("menu_width", s.width)));
    s.layout = std::clamp(ini.geti("menu_layout", s.layout), 0, 2);
    s.uiStyle = std::clamp(ini.geti("ui_style", s.uiStyle), 0, 3);
    s.menuSide = std::clamp(ini.geti("menu_side", s.menuSide), 0, 1);
    ui::reloadThemes();
    s.accent = std::max(0, std::min(ui::themeCount() - 1, ini.geti("accent", s.accent)));
    if (int t = ui::themeByFile(ini.get("theme_file")); t >= 0) s.accent = t;  // custom themes are kept by file name
    s.showLogo = ini.geti("show_logo", s.showLogo) != 0;
    s.showHints = ini.geti("show_hints", s.showHints) != 0;
    s.uiSounds = ini.geti("ui_sounds", s.uiSounds) != 0;
    s.quickWheel = ini.geti("quick_wheel", s.quickWheel) != 0;
    for (int i = 0; i < 6; ++i) {
        const int v = ini.geti(util::fmt("wheel_slot_%d", i), s.wheelSlots[i]);
        s.wheelSlots[i] = (v >= 0 && v < 12) ? v : i;
    }
    // Performance ("Sweet Spot"): strictly opt-in, defaults OFF / Game Default
    s.perfEcoQosIo       = ini.geti("perf_ecoqos_io", 0) != 0;
    s.perfVramProfile    = std::clamp(ini.geti("perf_vram_profile", 0), 0, 2);
    s.perfTrafficDensity = std::clamp(ini.geti("perf_traffic_density", 4), 0, 4);
    s.perfPedDensity     = std::clamp(ini.geti("perf_ped_density", 4), 0, 4);
    s.perfOverlay        = ini.geti("perf_overlay", 0) != 0;
    s.perfNotify         = ini.geti("perf_notify", 0) != 0;
    s.warnings = ini.geti("warning_notifications", s.warnings) != 0;  // 0.13.1
    s.pictures = ini.geti("picture_previews", s.pictures) != 0;
    s.padWindow = std::clamp(ini.geti("pad_combo_window", s.padWindow), 0, 400);
    s.pricedown = ini.geti("pricedown_headings", s.pricedown) != 0;
    s.textNudge = std::max(-0.3f, std::min(0.3f, ini.getf("text_nudge", s.textNudge)));
    s.experimental = ini.geti("experimental", s.experimental) != 0;
    s.newTags = ini.geti("new_tags", s.newTags) != 0;
    ui::setSeenNewList(ini.get("new_seen"));
    for (int i = 0; i < int(ui::Hotkey::Count); ++i) {
        const ui::Hotkey h = ui::Hotkey(i);
        if (h == ui::Hotkey::ReloadPlugins) continue;  // ViceHook's key, kept in ViceHook.ini
        const std::string v = util::lower(util::trim(ini.get(ui::hotkeyIniKey(h), "auto")));
        if (v == "none" && h != ui::Hotkey::Menu) {  // 0.11.0: no key (Esc on its row); the menu always has one
            s.keys[i] = -1;
            continue;
        }
        s.keys[i] = (v.empty() || v == "auto") ? 0 : ui::keyFromName(v);
        if (!s.keys[i] && !v.empty() && v != "auto")
            util::log("settings: %s = %s is not a key KastCity can use; using %s", ui::hotkeyIniKey(h), v.c_str(),
                      ui::keyName(ui::autoHotkey(h)).c_str());
    }
    for (int i = 0; i < int(ui::Hotkey::Count); ++i) {  // pad combos (0.11.0): two buttons, RB+Left; none / auto: 0
        const ui::Hotkey h = ui::Hotkey(i);
        const std::string v = util::lower(util::trim(ini.get(padIniKey(h).c_str(), "none")));
        s.pads[i] = (v.empty() || v == "none" || v == "auto") ? 0 : ui::padComboFromName(v);
        if (s.pads[i] && ui::reservedPad(s.pads[i], nullptr)) s.pads[i] = 0;
        if (!s.pads[i] && !v.empty() && v != "none" && v != "auto")
            util::log("settings: %s = %s is not two pad buttons KastCity knows; none", padIniKey(h).c_str(), v.c_str());
    }
    for (int i = 0; i < int(ui::Hotkey::Count); ++i)  // two hotkeys on one combo (an edited file): the later one gives way
        for (int j = 0; j < i; ++j)
            if (s.pads[i] && ui::padCombo(ui::Hotkey(j)) == s.pads[i]) {
                util::log("settings: %s = %s is %s's too; none", padIniKey(ui::Hotkey(i)).c_str(),
                          ui::padComboName(s.pads[i], true).c_str(), ui::hotkeyLabel(ui::Hotkey(j)));
                s.pads[i] = 0;
            }
    // automatic, said once. After every key is read, so the key named is the one in effect.
    for (int i = 0; i < int(ui::Hotkey::Count); ++i) {
        const ui::Hotkey h = ui::Hotkey(i);
        std::string who;
        if (s.keys[i] <= 0 || !ui::reservedKey(s.keys[i], &who)) continue;
        const std::string was = ui::keyName(s.keys[i]);
        s.keys[i] = 0;
        util::log("settings: %s = %s is %s; using %s instead", ui::hotkeyIniKey(h), was.c_str(), who.c_str(),
                  ui::keyName(ui::hotkey(h)).c_str());
        util::toast("%s: %s is %s, so it's %s now", i18n::tr(ui::hotkeyLabel(h)).c_str(), was.c_str(), i18n::tr(who).c_str(), ui::keyName(ui::hotkey(h)).c_str());
    }
    addons::readSettings(ini);
    // Clean recording mode always starts off, so a fresh game never hides the menu's notifications.
}

void save() {
    util::Ini ini;
    ini.load(path());  // keep keys other modules store here (freecam_cam_hash)
    const ui::Settings& s = ui::settings;
    ini.setf("menu_x", s.x);
    ini.setf("menu_y", s.y);
    ini.setf("menu_width", s.width);
    ini.seti("menu_layout", s.layout);
    ini.seti("ui_style", std::clamp(s.uiStyle, 0, 3));
    ini.seti("menu_side", std::clamp(s.menuSide, 0, 1));
    ini.seti("accent", s.accent);
    ini.set("theme_file", ui::themeFile(s.accent));
    ini.seti("show_logo", s.showLogo);
    ini.seti("show_hints", s.showHints);
    ini.seti("ui_sounds", s.uiSounds);
    ini.seti("quick_wheel", s.quickWheel);
    for (int i = 0; i < 6; ++i) {
        ini.seti(util::fmt("wheel_slot_%d", i), s.wheelSlots[i]);
    }
    ini.seti("perf_ecoqos_io", s.perfEcoQosIo ? 1 : 0);
    ini.seti("perf_vram_profile", std::clamp(s.perfVramProfile, 0, 2));
    ini.seti("perf_traffic_density", std::clamp(s.perfTrafficDensity, 0, 4));
    ini.seti("perf_ped_density", std::clamp(s.perfPedDensity, 0, 4));
    ini.seti("perf_overlay", s.perfOverlay ? 1 : 0);
    ini.seti("perf_notify", s.perfNotify ? 1 : 0);
    ini.seti("warning_notifications", s.warnings);
    ini.seti("picture_previews", s.pictures);
    ini.seti("pad_combo_window", s.padWindow);
    ini.seti("pricedown_headings", s.pricedown);
    ini.set("language", s.language.empty() ? "tr-TR" : s.language);
    ini.setf("text_nudge", s.textNudge);
    ini.seti("experimental", s.experimental);
    ini.seti("new_tags", s.newTags);
    ini.set("new_seen", ui::seenNewList());
    for (int i = 0; i < int(ui::Hotkey::Count); ++i) {
        if (i != int(ui::Hotkey::ReloadPlugins))  // ViceHook keeps that key (ViceHook.ini [keys] reload_key)
            ini.set(ui::hotkeyIniKey(ui::Hotkey(i)), s.keys[i] > 0 ? ui::keyName(s.keys[i]) : std::string(s.keys[i] < 0 ? "none" : "auto"));
        ini.set(padIniKey(ui::Hotkey(i)).c_str(), s.pads[i] ? ui::padComboName(s.pads[i], true) : std::string(i ? "none" : "auto"));
    }
    addons::writeSettings(ini);
    ini.saveSoon(path(), "# KastCity settings (written by the menu; safe to edit while the game is closed)\n"
                         "# Hotkeys (menu_key, clean_key, ghost_key, noclip_key, first_person_key, waypoint_key, undo_teleport_key,\n"
                         "# auto_drive_key, vehicle_jump_key, restore_character_key, spooner_key, search_key, favorites_key,\n"
                         "# favorite_row_key: the open menu's Add / Remove Favorite key, = unless changed):\n"
                         "# F1-F12, B-Z (not W/A/S/D), 0-9, Home, End,\n"
                         "# Page Up, Page Down, Delete, Insert (once ViceHook's plugin reload has another key), Num 9, Num *, Num /,\n"
                         "# Num -, Num +, Num ., Scroll Lock, Pause, ; ' , . / [ ] =, none (no key; not for menu_key),\n"
                         "# or auto (F4/F8/End/F11; F6/F10/End/F11 under darner;\n"
                         "# F4/F3/F1/F11/F12 under larp (End for First Person under larp-more-better); F5/F8/Home/F11/F12 under\n"
                         "# Nerr; F4/F2/Home/F11/End under MiniXS;\n"
                         "# F4/F3/F2/F11/F12 under Vodka; F4/F3/F2/Home/F12 under SHADDER). Not the emulator's own keys: darner\n"
                         "# F1-F3/F7/F8, larp F2/F5-F10, Nerr F1-F4/F6/F7/F9/F10, MiniXS F1/F3/F5-F8/F10/F12, Vodka F5-F10,\n"
                         "# SHADDER F5-F11.\n"
                         "# Pad combos (menu_pad, clean_pad, ...: two buttons held together): two of A B X Y LB RB LT RT LS RS\n"
                         "# View Menu Up Down Left Right, as RB+Left; none (menu_pad: auto, RB+Left). Not RB+Right (ViceMenu's).\n"
                         "# Reload Plugins: its key is ViceHook's own (ViceHook.ini beside ViceHook.dll: [keys] reload_key=Insert, or\n"
                         "# none); reload_plugins_pad is KastCity's.\n"
                         "# Key Bindings: keybind.N=<[Ctrl+][Alt+][Shift+]key, or none>|<pad combo, or none>|<when: 0 always, 1 on\n"
                         "# foot, 2 in a vehicle>|<keep from game: 0/1>|<page>|<row> (the page and row by their English names).\n");
}

int buildMenu() {
    // rarely needed on Advanced (addon settings, diagnostics, reloading, unloading). Clean Recording Mode moved to
    // Creator & Freecam.
    int id = ui::create("Settings", "menu_settings");
    ui::get(id).remember = false;  // saved by settingsm::save itself
    const int appearanceM = ui::create("Appearance", "menu_appearance");
    const int wheelM = ui::create("Hızlı Aksiyon Çarkı (K)", "menu_quick_wheel");
    ui::get(wheelM).remember = false;
    const int advancedM = ui::create("Advanced", "menu_advanced");
    ui::get(appearanceM).remember = false;
    ui::get(advancedM).remember = false;
    int diag = ui::create("Diagnostics", "diagnostics");
    int about = ui::create("About", "about");
    ui::get(about).noSearch = true;  // 0.13.1: Search All's results were landing people on About's rows
    int keysM = ui::create("Hotkeys", "hotkeys");
    const int bindM = keybinds::buildMenu();  // Key Bindings (0.11.0, Gamen0ut's #109)
    std::vector<std::string> accents = ui::themeNames();
    ui::Settings& s = ui::settings;
    g_languageChoice = i18n::languageIndex(s.language);
    auto persist = [] { save(); };

    // fine adjustment and the reset.
    ui::get(appearanceM)
        .real("Position X", &s.x, 0.0f, 0.75f, 0.005f, "%.3f", "Horizontal position (0 = left edge). Saved automatically.", persist)
        .real("Position Y", &s.y, 0.0f, 0.40f, 0.005f, "%.3f", "Vertical position (0 = top edge).", persist)
        .real("Menu Width", &s.width, 0.20f, 0.34f, 0.005f, "%.3f", "Width as a fraction of the screen.", persist)
        .list("Menu Layout", &s.layout, {"Birleşik Stüdyo", "İkili Panel", "Klasik Tek Sütun"}, "Birleşik Stüdyo (kart tabanlı modern tek pencere), İkili Panel veya Klasik Tek Sütun düzeni arasında geçiş yap.", persist)
        .list("Panel Stili", &s.uiStyle, {"Obsidyen Cam", "Vice Neon", "Saf OLED Siyah", "Klasik Şeffaf"}, "Menü cam opaklığı, kenarlık parlaklığı ve vurgu stilini değiştirir.", persist)
        .list("Menü Konumu", &s.menuSide, {"Sol Taraf", "Sağ Taraf"}, "Menünün ekranın solunda mı yoksa sağında mı açılacağını seç.", persist)
        .list("Accent Color", &s.accent, accents, "The accent color for the selection bar and sliders. Custom themes: put a .ini file in KastCity\\themes (see its README).", persist)
        .action("Reload Themes", "Re-scan KastCity\\themes for theme files (also done every time the menu opens).", [] {
            int n = ui::reloadThemes();
            util::notify("%d custom theme%s found", n, i18n::plural(n));
        })
        .toggle("Picture Previews", &s.pictures, "Shows the selected vehicle's picture from the game in a card "
                "beside the menu. Off: no card, and nothing is read from the game's files.", persist)
        .markNew("0.13.0")
        .toggle("Show Logo Banner", &s.showLogo, "The KastCity banner (KastCity\\banner.png) in the header, or the drawn wordmark.", persist)
        .toggle("Pricedown Headings", &s.pricedown, "Page titles in the GTA Pricedown font. Off: the overlay's Segoe UI.", persist)
        .toggle("Footer Key Hints", &s.showHints, "Show the controls under the menu.", persist)
        .toggle("Modern UI Ses Paketi", &s.uiSounds, "Menü ve telefon açılış/gezinme/seçimlerinde hafif modern arayüz tıklama sesleri çalar.", persist)
        .toggle("Warning & Error Notifications", &s.warnings, "Notifications that say why something didn't work or what to "
                "watch out for. Off: only confirmations show, and ViceHook.log keeps every message.", persist)
        .markNew("0.13.1")
        .toggle("NEW Tags", &s.newTags, "A small NEW tag on what's new in this version until you've seen it, and a "
                "dot on pages that lead to something new.", persist)
        .action("Mark All as Seen", "Takes every NEW tag of this version away at once.", [] {
            ui::markAllNewSeen();
            save();
            util::notify("Every NEW tag marked as seen");
        })
        .val([] { const int n = ui::unseenNewCount(); return n ? util::fmt("%d", n) : std::string(); })
        .real("Text Vertical Nudge", &s.textNudge, -0.30f, 0.30f, 0.02f, "%+.2f", "Raise or lower text inside its rows if it sits off-centre on your setup.", persist)
        .action("Reset UI", "Default position, size and colours.", [] {
            ui::Settings keep = ui::settings;
            ui::settings = ui::Settings{};
            ui::settings.language = keep.language;
            ui::settings.experimental = keep.experimental;
            ui::settings.quickWheel = keep.quickWheel;
            for (int i = 0; i < 6; ++i) ui::settings.wheelSlots[i] = keep.wheelSlots[i];
            ui::settings.perfEcoQosIo = keep.perfEcoQosIo;
            ui::settings.perfVramProfile = keep.perfVramProfile;
            ui::settings.perfTrafficDensity = keep.perfTrafficDensity;
            ui::settings.perfPedDensity = keep.perfPedDensity;
            ui::settings.perfOverlay = keep.perfOverlay;
            ui::settings.perfNotify = keep.perfNotify;
            for (int i = 0; i < int(ui::Hotkey::Count); ++i) {  // Hotkeys has its own reset: keys and pad combos stay
                ui::settings.keys[i] = keep.keys[i];
                ui::settings.pads[i] = keep.pads[i];
            }
            ui::settings.newTags = keep.newTags;
            save();
            util::notify("Menu UI reset");
        });
    ui::get(advancedM)
        .link("Addon Settings", addons::settingsMenu(), "Switch addons on and off, rescan for new ones, their limits.")
        .link("Diagnostics", diag, "What this game build supports, checked live.")
        .action("Reload Data Files", "Re-read vehicles.txt, peds.txt, bookmarks.txt and locations.txt from the KastCity folder.", [] {
            models::load();
            bookmarks::load();
            locations::load();
            util::notify("Data files reloaded");
            addons::event(KASTCITY_EVENT_DATA_RELOADED);
        })
        .action("Unload KastCity", "Turns everything off and ignores the menu key until the game restarts (or ViceHook's Insert reload).", [] {
            freecam::ghost(false);
            freecam::setActive(false);
            noclip::off();
            player::reset();
            world::reset();
            visuals::reset();
            npc::reset();
            vautodrive::reset();
            spooner::off();
            sandbox::reset();
            waves::stop();
            pets::stop();
            bodyshape::off();
            phone::shutdown(false);
            kc::perf::shutdown(false);
            addons::shutdown();
            ui::close();
            g_unloaded = true;
            util::notify("KastCity unloaded");
        });
    // sessions and Experimental Options, then the ways out (Turn Everything Off, Reset KastCity), and what's rarely
    // needed (Advanced, About). NEW Tags moved to Appearance, with the rest of what the menu shows.
    static const std::vector<std::string> wheelActions = {
        "Tamir & Yıka", "Full Recovery", "Aranmayı Sil", "Vale Çağır",
        "Düzelt / Boost", "Ölümsüzlük", "Serbest Uçuş",
        "Serbest Kamera", "Waypoint TP", "Trafiği Temizle", "Yakıt Doldur", "Uzak Sahipsiz Temizle"
    };
    ui::get(wheelM)
        .toggle("Hızlı Aksiyon Çarkı (K Basılı Tut)", &s.quickWheel,
                "K tuşuna basılı tutarak 6 özelleştirilebilir hızlı aksiyon çarkını açar.", persist)
        .list("Slot 1 - Üst (Saat 12)", &s.wheelSlots[0], wheelActions, "Çarkın en üstündeki aksiyonu seçer.", persist)
        .list("Slot 2 - Sağ Üst (Saat 2)", &s.wheelSlots[1], wheelActions, "Çarkın sağ üstündeki aksiyonu seçer.", persist)
        .list("Slot 3 - Sağ Alt (Saat 4)", &s.wheelSlots[2], wheelActions, "Çarkın sağ altındaki aksiyonu seçer.", persist)
        .list("Slot 4 - Alt (Saat 6)", &s.wheelSlots[3], wheelActions, "Çarkın en altındaki aksiyonu seçer.", persist)
        .list("Slot 5 - Sol Alt (Saat 8)", &s.wheelSlots[4], wheelActions, "Çarkın sol altındaki aksiyonu seçer.", persist)
        .list("Slot 6 - Sol Üst (Saat 10)", &s.wheelSlots[5], wheelActions, "Çarkın sol üstündeki aksiyonu seçer.", persist)
        .action("Varsayılan Slotlara Sıfırla", "6 slotu fabrika ayarlarına döndürür.", [] {
            for (int i = 0; i < 6; ++i) ui::settings.wheelSlots[i] = i;
            save();
            util::notify("Hızlı Çark slotları varsayılana sıfırlandı");
        });

    ui::get(id)
        .link("Appearance", appearanceM, "Theme, menu position and width, picture previews, banner, heading font, "
              "key hints and NEW tags.")
        .link("Hızlı Aksiyon Çarkı (K)", wheelM, "K tuşuyla açılan 6 slotlu hızlı çarkı aç/kapat ve her slota 12 aksiyondan istediğini ata.")
        .link("Hotkeys", keysM, "Keys and pad combos for the menu, clean recording, Ghost Observer, Noclip, First "
              "Person, teleports, Auto Drive and more. Press one, then the new key or buttons.")
        .link("Key Bindings", bindM, "Run any menu row with the menu closed, from a key, a combo like Alt+E, or two "
              "pad buttons. Add Binding, pick the row, press Enter, then the key.")
        .markNew("0.11.0")
        .list("Language", &g_languageChoice, i18n::languages(), "Saved to settings.ini; reload the plugin for the new language to take effect.", [] {
            ui::settings.language = i18n::languageCode(g_languageChoice);
            save();
            util::notify("Language saved: %s. Reload KastCity to apply it.", ui::settings.language.c_str());
        })
        .toggle("Remember Options", &remember::enabled(),
                "Every switch, number and list you set comes back next time you play. A few, like Noclip and the "
                "freezes, always start off. Off: nothing comes back.",
                [] {
                    remember::setEnabled(remember::enabled());
                    util::notify(remember::enabled() ? "Remember Options on: what you have set comes back next time"
                                                     : "Remember Options off: your options start as usual next time");
                })
        .markNew("0.11.0")
        .list("Başlangıç Modu", &remember::startupMode(), {"Her Zaman Sor (Yedek)", "Otomatik Yükle", "Her Zaman Sıfırdan"},
              "Oyun açıldığında önceki oturumdan yedeklenen ayarların nasıl ele alınacağını belirler.",
              [] { remember::setStartupMode(remember::startupMode()); })
        .action("Forget Remembered Options", "Clears every remembered option. What's on now stays on until you close "
                "the game.", [] {
            remember::forget();
            util::notify("Remembered options forgotten");
        })
        .val([] { return util::fmt("%d", remember::count()); })
        .toggle("Experimental Options", &s.experimental,
                "EXP options use natives whose GTA VI arguments aren't confirmed in game yet. Off: they're locked.", persist)
        .action("Turn Everything Off", "Turns off every KastCity effect: player, world, visuals, NPCs, freecam, "
                                       "noclip, Spooner Mode and the Sandbox.", [] {
            freecam::ghost(false);
            freecam::setActive(false);
            noclip::off();
            player::reset();
            world::reset();
            visuals::reset();
            npc::reset();
            vautodrive::reset();
            spooner::off();
            sandbox::reset();
            waves::stop();
            pets::stop();
            ui::settings.perfEcoQosIo = false;
            ui::settings.perfVramProfile = 0;
            ui::settings.perfTrafficDensity = 4;
            ui::settings.perfPedDensity = 4;
            ui::settings.perfOverlay = false;
            kc::perf::syncSystemSettings();
            util::notify("All KastCity effects off");
            addons::event(KASTCITY_EVENT_EFFECTS_OFF);
        })
        .link("Reset KastCity", resetkero::buildMenu(), "Every setting back to default, and Jason and Lucia back to "
              "how they were before KastCity, together or separately. Your saves stay.")
        .markNew("0.12.0")
        .link("Advanced", advancedM, "Updates, addon settings, diagnostics, reloading the data files, unloading KastCity.")
        .link("About", about, "Version, credits and licences.");

    // Hotkeys: press a row, then the new key (Esc: no key; Backspace cancels). Two hotkeys can't share a key.
    // then comes from its rows and what you've seen of them; it used to come from a version stamped on the page while it
    {
        ui::Menu& m = ui::get(keysM);
        // reload last. Each says what it does first.
        using H = ui::Hotkey;
        static const std::pair<H, const char*> kOrder[] = {
            {H::Menu, "Opens and closes the menu."},
            {H::Search, "Opens the menu on Search All, typing."},
            {H::Favorites, "Opens the menu on Favorites (again: closes it)."},
            {H::FavoriteRow, "With the menu open: adds the selected row to Favorites or removes it (Shift: the page "
                             "you're on). = by default; a pad combo works too."},
            {H::Noclip, "Noclip on and off."},
            {H::Spooner, "Spooner Mode on and off."},
            {H::Ghost, "Ghost Observer on and off."},
            {H::CleanMode, "Clean Recording Mode on and off: nothing KastCity draws shows while the menu is closed."},
            {H::Waypoint, "Teleports you to the waypoint."},
            {H::UndoTeleport, "Takes you back to where you were before the last teleport."},
            {H::AutoDrive, "Auto Drive to the waypoint, on and off."},
            {H::VehicleJump, "Your vehicle hops."},
            {H::RestoreCharacter, "Back to Jason or Lucia as they were (Restore Original Character)."},
            {H::ReloadPlugins, ""},
        };
        static_assert(std::size(kOrder) == size_t(H::Count), "every hotkey on the page");
        for (const auto& [h, what] : kOrder) {
            if (h == ui::Hotkey::ReloadPlugins) {  // ViceHook's own key (0.11.0)
                m.action(ui::hotkeyLabel(h),
                         "ViceHook's key that reloads every plugin (Insert by default). Press this, then the new "
                         "key; Esc: no key (for OptiScaler, which uses Insert). Right: back to Insert.",
                         [h] { rebindHotkey(h); })
                    .val([h] { return hotkeyValue(h); })
                    .right([h] { clearHotkey(h); }, "Back to Insert")
                    .markNew("0.11.0");
                continue;
            }
            m.action(ui::hotkeyLabel(h),
                     i18n::tr(what) + " " + i18n::tr("Press this, then a key (Esc: none), or hold one pad button and press another."),
                     [h] { rebindHotkey(h); })
                .val([h] { return hotkeyValue(h); })
                .right([h] { clearHotkey(h); }, "Clear Hotkey");
            if (h == ui::Hotkey::Waypoint || h == ui::Hotkey::UndoTeleport || h == ui::Hotkey::AutoDrive ||
                h == ui::Hotkey::VehicleJump || h == ui::Hotkey::RestoreCharacter)
                m.markNew("0.11.0");
            if (h == ui::Hotkey::Spooner) m.markNew("0.12.0");  // Kyuhl's #106
            if (h == ui::Hotkey::Search || h == ui::Hotkey::Favorites || h == ui::Hotkey::FavoriteRow) m.markNew("0.13.0");
        }
        m.integer("Pad Combo Window", &ui::settings.padWindow, 0, 400, 10, "%d ms",
                  "How close together a pad combo's two buttons must be pressed. Until then neither reaches the "
                  "game, so RB + Left won't take cover. 0: the game gets every button at once.", [] { save(); })
            .noSave()
            .markNew("0.13.0");
        m.action("Reset Hotkeys", "Back to the automatic keys for your emulator (menu, clean recording, Ghost "
                 "Observer, Noclip, Spooner). Other hotkeys and pad combos are cleared, except the "
                 "menu's.", [] {
                for (int& k : ui::settings.keys) k = 0;
                for (int& k : ui::settings.pads) k = 0;
                save();
                util::notify("Hotkeys reset: %s / %s / %s / %s", ui::keyName(ui::hotkey(ui::Hotkey::Menu)).c_str(),
                             ui::keyName(ui::hotkey(ui::Hotkey::CleanMode)).c_str(), ui::keyName(ui::hotkey(ui::Hotkey::Ghost)).c_str(),
                             ui::keyName(ui::hotkey(ui::Hotkey::Noclip)).c_str());
                ui::refresh();
            })
            .info("Pad", "Any hotkey can be a pad combo: on its row, hold one button and press another (Xbox, "
                  "PlayStation and Switch pads). The menu's is RB + d-pad left.",
                  [] { return ui::padComboName(ui::padCombo(ui::Hotkey::Menu)); })
            .markNew("0.11.0")
            .info("Emulator", "Sets the automatic keys. Keys an emulator uses itself can't be hotkeys (darner F1-F3, "
                  "F7, F8; larp and Vodka F5-F10; Nerr F1-F4, F6, F7, F9, F10; MiniXS F1, F3, F5-F8, F10, F12).",
                  [] { return std::string(ui::layerName()); });
    };

    ui::get(diag).rebuild = [](ui::Menu& m) {
        m.info("KastCity", "Plugin version.", [] { return std::string("v" KASTCITY_VERSION_STRING); })
            .info("Game Build", "KastCity was built and checked against " KASTCITY_GAME_BUILD_STR ".", [] {
                uint32_t v = getGameVersion();
                return v == KASTCITY_GAME_BUILD ? std::string(KASTCITY_GAME_BUILD_STR " (OK)") : util::fmt("%u (untested)", v);
            })
            .info("ViceHook", "Hook version.", [] {
                uint32_t v = getHookVersion();
                return util::fmt("%u.%u.%u", (v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF);
            })
            .info("One Copy Check", "Only one copy of KastCity runs: any other copy in the mods folder waits, so "
                  "nothing happens twice.", [] { return instance::status(); })
            .info("Spawning", "Whether the game script KastCity runs in can create vehicles, peds and objects: yes, lent (a "
                  "script program it imports lends its own for each create, 0.13.1) or NO (spawning and model changes fail here).", [] {
                static double at = -10;
                static std::string text;
                if (util::now() - at > 5) { at = util::now(); text = vspawn::status(); }
                return text;
            })
            .info("Vehicle Models", "Accepted by the game / checked / listed. A model the game doesn't accept isn't in this "
                  "game build: it can't be spawned or become (the same for everyone).", [] {
                return util::fmt("%d / %d / %zu", models::accepted(models::VEHICLES), models::checked(models::VEHICLES), models::list(models::VEHICLES).size());
            })
            .info("Ped Models", "Accepted by the game / checked / listed. A model the game doesn't accept isn't in this game "
                  "build: it can't be spawned or become (the same for everyone).", [] {
                return util::fmt("%d / %d / %zu", models::accepted(models::PEDS), models::checked(models::PEDS), models::list(models::PEDS).size());
            })
            .info("Camera Rotation Units", "Learned in game from the gameplay camera.", [] { return i18n::tr(game::rotIsDegrees() ? "degrees" : "radians"); })
            .info("Background Job", "", [] { return jobs::busy() ? i18n::tr(jobs::current()) : i18n::tr("idle"); })
            .info("Weapon Carry Classes", "Loadouts sort weapons into long guns, handguns and melee by the class the "
                  "game itself uses (build 1.0.2.1).", [] {
                std::string why;
                return carry::supported(&why) ? i18n::tr("read from the game") : util::fmt("by weapon group (%s)", i18n::tr(why).c_str());
            });
        for (const NativeCheck& c : kChecks) {
            bool ok = c.id == 0 || game::nativeOk(c.id);
            m.info(util::fmt("%s: %s", i18n::tr(c.feature).c_str(), c.name), ok ? "Bound in this game build." : "NOT found in this game build: the feature can't work.",
                   [ok] { return i18n::tr(ok ? "bound" : "MISSING"); });
            if (!ok) m.na();
        }
    };

    // docs/CREDITS.md and the changelog.
    ui::get(about)
        .info("KastCity Trainer", "v" KASTCITY_VERSION_STRING " (" KASTCITY_GAME_BUILD_STR " için)")
        .info("Ana Özellikler", "Oyuncu, Silahlar, Araç & Modifiye Dükkânı, Işınlanma, Oluşturucu, Dünya, NPC, Görseller, Sandbox Araçları, Dalga Modu ve Evcil Hayvan Yoldaşı.")
        .info("Türkçe & Mod Düzenlemeleri", "Tam Türkçe arayüz, akıllı başlangıç yedekleme sistemi, sadeleştirilmiş Modifiye Dükkânı ve yeni eğlence modları.")
        .info("Çevrimdışı Kullanım", "Yalnızca hikâye / çevrimdışı mod içindir. Çevrimiçi oyunlara dokunmaz.")
        .info("Altyapı ve Lisans", "ViceHook & open-source KastCity tabanı üzerine inşa edilmiştir (MIT / zlib / GPL uyumlu bileşenler).");
    return id;
}

}  // namespace settingsm

// === KastCity Unit: keybinds ===
namespace keybinds {
namespace {
constexpr const char* kPrefix = "keybind.";
constexpr int kMax = 30;
enum When { Always, OnFoot, InVehicle, WhenCount };
const char* const kWhenNames[] = {"Always", "On Foot", "In a Vehicle"};

struct Binding {
    int vk = 0;     // 0: no key
    int mods = 0;   // ui::kModCtrl | kModAlt | kModShift: held with the key
    int pad = 0;    // two pad buttons (ui::padComboName); 0: none
    int when = Always;
    bool keep = true;
    std::string page, row, title;  // ui::pageName of its page, the row's English label, the page's English title
};
std::vector<Binding> g_binds;
int g_menu = -1, g_editMenu = -1;
int g_edit = -1;          // the binding its page shows
int g_waitRow = -1;       // a key is being captured: 0 for the Key row (or a new binding), 1 for the Pad Combo row
bool g_keepWarned = false;

std::wstring path() { return util::dataDir() + L"settings.ini"; }
bool valid(int i) { return i >= 0 && i < int(g_binds.size()); }

std::string keyText(const Binding& b) { return b.vk ? ui::modsName(b.mods) + ui::bindKeyName(b.vk) : std::string(); }
std::string padText(const Binding& b) { return b.pad ? ui::padComboName(b.pad) : std::string(); }
// "Alt+E / RB + Y", "Alt+E", "RB + Y", "-"
std::string inputText(const Binding& b) {
    const std::string k = keyText(b), p = padText(b);
    if (!k.empty() && !p.empty()) return k + " / " + p;
    if (!k.empty()) return k;
    return p.empty() ? std::string("-") : p;
}
std::string describe(const Binding& b) {
    return i18n::tr(b.title.empty() ? b.page : b.title) + " > " + i18n::tr(b.row);
}

// "Ctrl+Alt+E" -> mods and key ("Num +" is a key of its own: only the known prefixes are modifiers).
void parseKey(const std::string& text, int* mods, int* vk) {
    std::string t = util::trim(text);
    *mods = 0;
    *vk = 0;
    if (util::lower(t) == "none" || t.empty()) return;
    static const std::pair<const char*, int> kPre[] = {{"ctrl+", ui::kModCtrl}, {"alt+", ui::kModAlt}, {"shift+", ui::kModShift}};
    for (bool more = true; more;) {
        more = false;
        const std::string low = util::lower(t);
        for (const auto& p : kPre) {
            const size_t n = strlen(p.first);
            if (low.size() > n && low.compare(0, n, p.first) == 0) {
                *mods |= p.second;
                t = t.substr(n);
                more = true;
                break;
            }
        }
    }
    *vk = ui::bindKeyFromName(t);
    if (!*vk) *mods = 0;
}
std::vector<std::string> modNames() {
    std::vector<std::string> v;
    for (int m = 0; m < 8; ++m) {
        const std::string n = ui::modsName(m);
        v.push_back(n.empty() ? "None" : n.substr(0, n.size() - 1));
    }
    return v;
}

std::string clean(std::string s) {
    for (char& c : s)
        if (c == '|' || c == '=' || c == '\n' || c == '\r') c = ' ';
    return s;
}

void save() {
    util::Ini ini;
    ini.load(path());
    std::vector<std::pair<std::string, std::string>> kept;
    for (auto& kv : ini.kv)
        if (kv.first.rfind(kPrefix, 0) != 0) kept.push_back(kv);
    ini.kv = std::move(kept);
    for (size_t i = 0; i < g_binds.size(); ++i) {
        const Binding& b = g_binds[i];
        ini.set(kPrefix + std::to_string(i + 1),
                (b.vk ? keyText(b) : std::string("none")) + "|" + (b.pad ? ui::padComboName(b.pad, true) : std::string("none")) +
                    "|" + std::to_string(b.when) + "|" + (b.keep ? "1" : "0") + "|" + clean(b.page) + "|" + clean(b.row) +
                    "|" + clean(b.title));
    }
    ini.save(path(), "# KastCity settings (written by the menu; safe to edit while the game is closed)\n");
    settingsm::save();  // rewrites the file with its full header, keeping the keybind.* keys (it keeps keys it doesn't own)
}

// The page and row of a binding now: (page id, row index), or (-1, -1). Pages that build their rows when opened are
// built first, so the row is current (and there at all).
std::pair<int, int> locate(const Binding& b) {
    for (int pass = 0; pass < 2; ++pass) {
        for (int id = 0; id < ui::menuCount(); ++id) {
            ui::Menu& m = ui::get(id);
            if (ui::pageName(id) != b.page && m.title != b.page) continue;
            if (bool(m.rebuild) != (pass == 1)) continue;
            if (pass == 1) ui::rebuildMenu(id);
            for (size_t i = 0; i < m.items.size(); ++i)
                if (m.items[i].key == b.row) return {id, int(i)};
        }
    }
    return {-1, -1};
}

// A key a binding can't use: the emulator's or ViceHook's (reservedKey), a hotkey's (with any modifiers: the hotkey would
// run too), another binding's with the same modifiers (`except`: the one being changed), or W, A, S or D alone (you walk
// and drive with them).
bool keyTaken(int vk, int mods, int except, std::string* why) {
    std::string who;
    if (ui::reservedKey(vk, &who)) {
        *why = util::fmt(i18n::tr("%s is %s").c_str(), ui::bindKeyName(vk).c_str(), i18n::tr(who).c_str());
        return true;
    }
    if (settingsm::hotkeyUses(vk, why)) return true;
    for (size_t i = 0; i < g_binds.size(); ++i)
        if (int(i) != except && g_binds[i].vk == vk && g_binds[i].mods == mods) {
            *why = util::fmt(i18n::tr("%s already runs %s").c_str(), keyText(g_binds[i]).c_str(), describe(g_binds[i]).c_str());
            return true;
        }
    if (!mods && (vk == 'W' || vk == 'A' || vk == 'S' || vk == 'D')) {
        *why = util::fmt(i18n::tr("%s alone walks and drives: hold Ctrl, Alt or Shift with it").c_str(), ui::bindKeyName(vk).c_str());
        return true;
    }
    return false;
}
bool padTaken(int combo, int except, std::string* why) {
    if (settingsm::hotkeyUsesPad(combo, why)) return true;
    for (size_t i = 0; i < g_binds.size(); ++i)
        if (int(i) != except && g_binds[i].pad == combo) {
            *why = util::fmt(i18n::tr("%s already runs %s").c_str(), padText(g_binds[i]).c_str(), describe(g_binds[i]).c_str());
            return true;
        }
    return false;
}

// Captures a key or two pad buttons for binding `index` (-1: the new binding `fresh`), then saves it. `row`: 0 the Key
// row, 1 the Pad Combo row (what Esc clears). Esc on a new binding, Backspace or B alone: nothing changes.
void askKey(int index, int row, Binding fresh) {
    g_waitRow = row;
    g_edit = index;
    util::notify("Press the key for %s (Ctrl, Alt or Shift too), or hold one pad button and press another. Esc: no key, "
                 "Backspace: cancel",
                 describe(index < 0 ? fresh : g_binds[size_t(index)]).c_str());
    ui::captureAnyKey([index, row, fresh](int got) mutable {
        g_waitRow = -1;
        if (index >= 0 && !valid(index)) return ui::refresh();  // deleted meanwhile
        if (!got || (got == ui::kCaptureClear && index < 0)) {
            util::notify(index < 0 ? "Key binding cancelled" : "Key binding unchanged");
            return ui::refresh();
        }
        Binding& b = index < 0 ? fresh : g_binds[size_t(index)];
        std::string why;
        if (got == ui::kCaptureClear) {  // Esc: this row's input goes
            if (row == 1) b.pad = 0;
            else b.vk = 0, b.mods = 0;
            save();
            util::notify(b.vk || b.pad ? "%s: now %s" : "%s: no key or pad combo (it does nothing until you give it one)",
                         describe(b).c_str(), inputText(b).c_str());
            return ui::refresh();
        }
        if (got & ui::kPadCaptured) {
            const int combo = got & 0xFFFF;
            if (padTaken(combo, index, &why)) {
                util::notify("%s: pick another", why.c_str());
                return ui::refresh();
            }
            b.pad = combo;
        } else {
            const int mods = ui::capturedMods();
            if (keyTaken(got, mods, index, &why)) {
                util::notify("%s: pick another key", why.c_str());
                return ui::refresh();
            }
            b.vk = got;
            b.mods = mods;
        }
        if (index < 0) {
            g_binds.push_back(fresh);
            g_edit = int(g_binds.size()) - 1;
        }
        save();
        const Binding& s = g_binds[size_t(g_edit)];
        util::log("keybinds: %s runs %s (%s|%s)", inputText(s).c_str(), describe(s).c_str(), s.page.c_str(), s.row.c_str());
        util::notify("%s now runs %s", inputText(s).c_str(), describe(s).c_str());
        ui::refresh();
    });
    ui::refresh();
}

void startAdd() {
    if (int(g_binds.size()) >= kMax) return util::notify("At most %d key bindings: delete one first", kMax);
    util::notify("Go to the row you want, on any page, and press Enter (Right on a link binds its page)");
    ui::pickRow([](int menu, int index) {
        const ui::Menu& m = ui::get(menu);
        if (index < 0 || index >= int(m.items.size())) return;
        const ui::Item& it = m.items[size_t(index)];
        if (menu == g_menu || menu == g_editMenu) return util::notify("Key Bindings' own rows can't be bound");
        if (!ui::runnable(it) || it.key.empty())
            return util::notify("%s can't be bound: it only shows something", it.label.c_str());
        if (it.badge == ui::Badge::NA) return util::notify("%s: not available in this game build", it.label.c_str());
        Binding b;
        b.page = ui::pageName(menu);
        b.title = m.title;
        b.row = it.key;
        ui::push(g_menu);
        askKey(-1, 0, b);
    });
    ui::pop();  // back where you came from, to go and find the row
}

bool inVehicle() { return game::vehicle().valid(); }
}  // namespace

bool keyUsed(int vk, int mods, std::string* who) {
    if (vk <= 0) return false;
    for (const Binding& b : g_binds)
        if (b.vk == vk && (mods < 0 || b.mods == mods)) {
            if (who) *who = util::fmt(i18n::tr("%s runs %s").c_str(), keyText(b).c_str(), describe(b).c_str());
            return true;
        }
    return false;
}
int padCombos(int* out, int max) {
    int n = 0;
    for (const Binding& b : g_binds)
        if (b.pad && n < max) out[n++] = b.pad;
    return n;
}
bool padUsed(int combo, std::string* who) {
    if (combo <= 0) return false;
    for (const Binding& b : g_binds)
        if (b.pad == combo) {
            if (who) *who = util::fmt(i18n::tr("%s runs %s").c_str(), padText(b).c_str(), describe(b).c_str());
            return true;
        }
    return false;
}

void load() {
    util::Ini ini;
    ini.load(path());
    g_binds.clear();
    for (const auto& kv : ini.kv) {
        if (kv.first.rfind(kPrefix, 0) != 0) continue;
        const std::vector<std::string> f = util::split(kv.second, '|');
        Binding b;
        size_t at = 0;
        if (f.size() == 5) {  // #109's: key|when|keep|page title|row
            parseKey(f[0], &b.mods, &b.vk);
            at = 1;
            b.title = util::trim(f[3]);
            b.page = b.title;
        } else if (f.size() >= 6) {  // key|pad|when|keep|page|row[|page title]
            parseKey(f[0], &b.mods, &b.vk);
            const std::string p = util::lower(util::trim(f[1]));
            b.pad = p.empty() || p == "none" ? 0 : ui::padComboFromName(p);
            at = 2;
            b.page = util::trim(f[4]);
            b.title = f.size() >= 7 ? util::trim(f[6]) : b.page;
        } else {
            util::log("keybinds: %s = %s isn't a key binding; skipped", kv.first.c_str(), kv.second.c_str());
            continue;
        }
        b.when = std::max(0, std::min(int(WhenCount) - 1, atoi(f[at].c_str())));
        b.keep = util::trim(f[at + 1]) != "0";
        b.row = util::trim(f[f.size() == 5 ? 4 : 5]);
        if (b.page.empty() || b.row.empty()) continue;
        if (int(g_binds.size()) >= kMax) {
            util::log("keybinds: more than %d bindings in settings.ini; the rest are skipped", kMax);
            break;
        }
        // A key or combo something else took since (an edited file, ViceHook's reload moved onto it): this binding
        // gives it up, said once, so the two never both run.
        std::string why;
        if (b.vk && keyTaken(b.vk, b.mods, int(g_binds.size()), &why)) {
            util::log("keybinds: %s: %s; the binding keeps no key", kv.first.c_str(), why.c_str());
            util::toast("Key binding %s: %s", describe(b).c_str(), why.c_str());
            b.vk = b.mods = 0;
        }
        if (b.pad && padTaken(b.pad, int(g_binds.size()), &why)) {
            util::log("keybinds: %s: %s; the binding keeps no pad combo", kv.first.c_str(), why.c_str());
            b.pad = 0;
        }
        g_binds.push_back(b);
    }
    if (!g_binds.empty()) util::log("keybinds: %zu binding(s) loaded", g_binds.size());
}

int buildMenu() {
    g_menu = ui::create("Key Bindings", "key_bindings");
    g_editMenu = ui::create("Key Binding", "key_binding");
    ui::get(g_menu).remember = false;  // saved by save() itself
    ui::get(g_editMenu).remember = false;
    ui::get(g_menu).newIn = "0.11.0";

    ui::get(g_menu).rebuild = [](ui::Menu& m) {
        m.action("Add Binding",
                 "Put any menu row on a key, a combo like Alt+E, or two pad buttons. Press this, pick the row "
                 "(Enter), then press the key. With the menu closed it does what Enter does there.",
                 [] { startAdd(); })
            .val([] {
                if (ui::pickingRow()) return i18n::tr("Pick a row...");
                if (g_waitRow >= 0 && g_edit < 0 && ui::capturingKey()) return i18n::tr("Key or 2 pad buttons...");
                return util::fmt("%zu / %d", g_binds.size(), kMax);
            });
        for (size_t i = 0; i < g_binds.size(); ++i) {
            const Binding& b = g_binds[i];
            m.link(inputText(b) + "  " + describe(b), g_editMenu,
                   "Change its key or pad combo, when it works, whether the game still gets the key, or delete it.",
                   [i] { g_edit = int(i); })
                .saveAs("binding " + std::to_string(i + 1))
                .val([i] { return valid(int(i)) ? i18n::tr(kWhenNames[g_binds[i].when]) : std::string(); });
        }
        if (g_binds.empty()) m.info("No key bindings yet", "Add Binding above.");
        m.info("How They Run", "Works with the menu closed: an action runs, a switch flips, a list or number steps "
               "on, a link opens its page. A key already used by a hotkey, the emulator or ViceHook can't be used.");
    };

    ui::get(g_editMenu).rebuild = [](ui::Menu& m) {
        if (!valid(g_edit)) {
            m.info("No key binding", "Go back and pick one.");
            return;
        }
        Binding& b = g_binds[size_t(g_edit)];
        static int when = 0, mods = 0;
        static bool keep = true;
        when = b.when;
        keep = b.keep;
        mods = b.mods;
        m.info("Runs", "The row this binding runs, and its page.", [] { return valid(g_edit) ? describe(g_binds[size_t(g_edit)]) : std::string(); });
        m.action("Key", "Press this, then the key, holding Ctrl, Alt or Shift for a combination (Alt+E). Esc: no "
                 "key. Right clears it.",
                 [] { if (valid(g_edit)) askKey(g_edit, 0, Binding()); })
            .val([] {
                if (g_waitRow == 0 && ui::capturingKey()) return i18n::tr("Key or 2 pad buttons...");
                if (!valid(g_edit)) return std::string();
                const std::string k = keyText(g_binds[size_t(g_edit)]);
                return k.empty() ? std::string("-") : k;
            })
            .right([] {
                if (!valid(g_edit)) return;
                Binding& x = g_binds[size_t(g_edit)];
                x.vk = x.mods = 0;
                save();
                util::notify("%s: no key", describe(x).c_str());
                ui::refresh();
            }, "Clear Key");
        m.list("Modifier", &mods, modNames(),
               "Keys held with it. E and Alt+E can run different rows; E alone still works while Shift is held to "
               "sprint.",
               [] {
                   if (!valid(g_edit)) return;
                   Binding& x = g_binds[size_t(g_edit)];
                   std::string why;
                   if (x.vk && keyTaken(x.vk, mods, g_edit, &why)) {
                       util::notify("%s: pick another", why.c_str());
                       mods = x.mods;
                       return;
                   }
                   x.mods = x.vk ? mods : 0;
                   if (!x.vk) mods = 0;
                   save();
               })
            .noWrap();
        m.action("Pad Combo", "Press this, then hold one pad button and press another (B alone cancels). Esc: no "
                 "combo. Right clears it. The two buttons don't reach the game.",
                 [] { if (valid(g_edit)) askKey(g_edit, 1, Binding()); })
            .val([] {
                if (g_waitRow == 1 && ui::capturingKey())
                    return i18n::tr(ui::captureLonePad() ? "Hold one, press another" : "Key or 2 pad buttons...");
                if (!valid(g_edit)) return std::string();
                const std::string p = padText(g_binds[size_t(g_edit)]);
                return p.empty() ? std::string("-") : p;
            })
            .right([] {
                if (!valid(g_edit)) return;
                Binding& x = g_binds[size_t(g_edit)];
                x.pad = 0;
                save();
                util::notify("%s: no pad combo", describe(x).c_str());
                ui::refresh();
            }, "Clear Pad Combo");
        m.list("When", &when, {kWhenNames[0], kWhenNames[1], kWhenNames[2]},
               "Always, only on foot, or only in a vehicle. Lets one key do two things: E runs your row in a vehicle "
               "and stays the game's E on foot.",
               [] {
                   if (!valid(g_edit)) return;
                   g_binds[size_t(g_edit)].when = when;
                   save();
               });
        m.toggle("Keep From Game", &keep,
                 "On: the game doesn't get the key while the binding can run, so it only runs your row. Needs the "
                 "layer's keyboard filter; without one the game always gets it.",
                 [] {
                     if (!valid(g_edit)) return;
                     g_binds[size_t(g_edit)].keep = keep;
                     save();
                 });
        m.action("Try It", "Runs the row now, as the binding would.", [] {
            if (!valid(g_edit)) return;
            const Binding b = g_binds[size_t(g_edit)];
            const auto at = locate(b);
            if (at.first < 0 || !ui::runRow(at.first, at.second))
                util::notify("%s isn't in the menu now", describe(b).c_str());
        });
        m.action("Delete Binding", "Removes this key binding.", [] {
            if (!valid(g_edit)) return;
            util::notify("%s no longer bound (%s)", describe(g_binds[size_t(g_edit)]).c_str(), inputText(g_binds[size_t(g_edit)]).c_str());
            g_binds.erase(g_binds.begin() + g_edit);
            g_edit = -1;
            save();
            ui::pop();
        });
    };
    return g_menu;
}

void tick(double) {
    if (g_binds.empty() || ui::isOpen() || ui::textInputActive() || ui::capturingKey() || ui::pickingRow()) return;
    bool anyWhen = false;
    for (const Binding& b : g_binds) anyWhen = anyWhen || b.when != Always;
    const bool vehicle = anyWhen && inVehicle();
    const int modsNow = ui::modsNow();
    auto canRun = [&](const Binding& b) { return !((b.when == OnFoot && vehicle) || (b.when == InVehicle && !vehicle)); };
    for (const Binding& b : g_binds) {
        // Keep From Game: a plain key whenever the binding can run, a combination while its modifiers are held.
        if (!b.vk || !b.keep || !canRun(b) || (b.mods != 0 && modsNow != b.mods)) continue;
        if (!pads::blockKey(b.vk) && !g_keepWarned) {
            g_keepWarned = true;
            util::log("keybinds: no keyboard filter in this layer: Keep From Game can't keep %s from the game",
                      ui::bindKeyName(b.vk).c_str());
        }
    }
    // One row a frame (a row can rebuild pages). A key pressed with exactly a binding's modifiers runs that binding; a
    // key with no binding for the modifiers held runs its plain binding (E while Shift is held to sprint), so Alt+E and E
    // stay two bindings.
    int run = -1;
    for (size_t i = 0; i < g_binds.size() && run < 0; ++i) {
        const Binding& b = g_binds[i];
        if (!canRun(b)) continue;
        if ((b.vk && ui::keyPressed(b.vk) && ui::keyMods(b.vk) == b.mods) || (b.pad && ui::padComboPressed(b.pad))) run = int(i);
    }
    for (size_t i = 0; i < g_binds.size() && run < 0; ++i) {
        const Binding& b = g_binds[i];
        if (!canRun(b) || !b.vk || b.mods || !ui::keyPressed(b.vk)) continue;
        const int held = ui::keyMods(b.vk);
        bool other = false;  // a binding for exactly the modifiers held (not runnable now): that press is its, not this one's
        for (const Binding& o : g_binds) other = other || (o.vk == b.vk && o.mods == held);
        if (!other) run = int(i);
    }
    if (run < 0) return;
    const Binding b = g_binds[size_t(run)];  // a copy: running the row can change the bindings
    const auto at = locate(b);
    util::log("keybinds: %s -> %s%s", inputText(b).c_str(), describe(b).c_str(), at.first < 0 ? " (not in the menu now)" : "");
    if (at.first < 0) return util::notify("%s: %s isn't in the menu now", inputText(b).c_str(), describe(b).c_str());
    ui::runRow(at.first, at.second);
}

}  // namespace keybinds

// === KastCity Unit: favorites ===
namespace favorites {
namespace {
constexpr const char* kPrefix = "favorite.";

struct Fav {
    ui::RowRef ref;
    std::string name;   // your own name for it (Rename), "" for the row's own
    std::string label;  // the row's name when it was added: shown when it can't be found now
};
std::vector<Fav> g_favs;
struct ThingFav { std::string kind, id, name; };
std::vector<ThingFav> g_things;
struct Kind {
    std::string kind, title, desc;
    std::function<bool(ui::Menu&, const std::string&)> row;
};
std::vector<Kind> g_kinds;
int g_kindMenu = -1, g_kindShown = -1;
constexpr const char* kThingPrefix = "favthing.";
const Kind* kindOf(const std::string& k) {
    for (const Kind& x : g_kinds)
        if (x.kind == k) return &x;
    return nullptr;
}
int thingIndex(const std::string& kind, const std::string& id) {
    for (size_t i = 0; i < g_things.size(); ++i)
        if (g_things[i].kind == kind && g_things[i].id == id) return int(i);
    return -1;
}
int thingCount(const std::string& kind) {
    int n = 0;
    for (const ThingFav& t : g_things) n += t.kind == kind;
    return n;
}
std::set<std::string> g_marks;  // "<page>|<row>" of each, for the menu's marks
int g_menu = -1, g_orgMenu = -1, g_itemMenu = -1;
int g_edit = -1;                // the favorite Organize's own page shows
double g_clearAskedAt = -1;     // Remove All: pressed once at this time (a second press within 3 s removes them)

std::wstring path() { return util::dataDir() + L"settings.ini"; }
std::string clean(std::string s) {
    for (char& c : s)
        if (c == '|' || c == '=' || c == '\n' || c == '\r') c = ' ';
    return s;
}
// A reference as it's kept (the separators settings.ini can't hold taken out), so a kept one and a row's compare equal.
ui::RowRef kept(ui::RowRef r) {
    r.page = clean(r.page);
    r.key = clean(r.key);
    for (std::string& k : r.chain) k = clean(k);
    return r;
}
std::string markOf(const std::string& page, const std::string& key) { return page + "|" + key; }
void remark() {
    g_marks.clear();
    for (const Fav& f : g_favs) g_marks.insert(markOf(f.ref.page, f.ref.key));
}
int indexOf(const ui::RowRef& r) {
    const ui::RowRef k = kept(r);
    for (size_t i = 0; i < g_favs.size(); ++i)
        if (g_favs[i].ref == k) return int(i);
    return -1;
}

void save() {
    util::Ini ini;
    ini.load(path());
    std::vector<std::pair<std::string, std::string>> others;
    for (auto& kv : ini.kv)
        if (kv.first.rfind(kPrefix, 0) != 0 && kv.first.rfind(kThingPrefix, 0) != 0) others.push_back(kv);
    ini.kv = std::move(others);
    for (size_t i = 0; i < g_favs.size(); ++i) {
        const Fav& f = g_favs[i];
        std::string v = f.ref.page + "|" + f.ref.key + "|" + (f.ref.chainKnown ? "1" : "0") + "|" + clean(f.name) + "|" + clean(f.label);
        for (const std::string& k : f.ref.chain) v += "|" + k;
        ini.set(kPrefix + std::to_string(i + 1), v);
    }
    for (size_t i = 0; i < g_things.size(); ++i) {
        const ThingFav& t = g_things[i];
        ini.set(kThingPrefix + std::to_string(i + 1), clean(t.kind) + "|" + clean(t.id) + "|" + clean(t.name));
    }
    ini.saveSoon(path(), "# KastCity settings (written by the menu; safe to edit while the game is closed)\n");
    settingsm::save();  // its own header back; it keeps the favorite.* keys (it keeps keys it doesn't own)
    remark();
}

void load() {
    util::Ini ini;
    ini.load(path());
    std::vector<std::pair<int, Fav>> found;
    for (const auto& kv : ini.kv) {
        if (kv.first.rfind(kPrefix, 0) != 0) continue;
        const int n = atoi(kv.first.c_str() + strlen(kPrefix));
        const std::vector<std::string> p = util::split(kv.second, '|');
        if (n <= 0 || p.size() < 5 || p[0].empty() || p[1].empty()) {
            util::log("favorites: %s = %s isn't a favorite KastCity can read: left out", kv.first.c_str(), kv.second.c_str());
            continue;
        }
        Fav f;
        f.ref.page = p[0];
        f.ref.key = p[1];
        f.ref.chainKnown = p[2] != "0";
        f.name = util::trim(p[3]);
        f.label = p[4];
        for (size_t i = 5; i < p.size(); ++i) f.ref.chain.push_back(p[i]);
        found.push_back({n, std::move(f)});
    }
    std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    g_favs.clear();
    for (auto& kv : found) {
        if (int(g_favs.size()) >= kMax) {
            util::log("favorites: more than %d in settings.ini: the rest are left out", kMax);
            break;
        }
        if (indexOf(kv.second.ref) < 0) g_favs.push_back(std::move(kv.second));
    }
    std::vector<std::pair<int, ThingFav>> things;
    for (const auto& kv : ini.kv) {
        if (kv.first.rfind(kThingPrefix, 0) != 0) continue;
        const int n = atoi(kv.first.c_str() + strlen(kThingPrefix));
        const std::vector<std::string> p = util::split(kv.second, '|');
        if (n <= 0 || p.size() < 3 || p[0].empty() || p[1].empty()) continue;
        things.push_back({n, ThingFav{p[0], p[1], p[2]}});
    }
    std::stable_sort(things.begin(), things.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    g_things.clear();
    for (auto& kv : things)
        if (thingIndex(kv.second.kind, kv.second.id) < 0 && thingCount(kv.second.kind) < kThingMax) g_things.push_back(std::move(kv.second));
    remark();
    util::log("favorites: %d rows and pages, %d things", int(g_favs.size()), int(g_things.size()));
}

// "Player > Movement": the links pressed to reach the row's page, by the names the menu shows them by.
std::string pathOf(const ui::RowRef& r) {
    if (!r.chainKnown) {
        for (int id = 0; id < ui::menuCount(); ++id)
            if (ui::pageName(id) == r.page) return i18n::tr(ui::get(id).title);
        return r.page;
    }
    std::string out;
    int page = 0;
    for (const std::string& k : r.chain) {
        const ui::Item* link = nullptr;
        if (page >= 0 && page < ui::menuCount())
            for (const ui::Item& it : ui::get(page).items)
                if (it.type == ui::Type::Link && it.key == k) { link = &it; break; }
        out += (out.empty() ? "" : " > ") + (link ? link->label : i18n::tr(k));
        page = link ? link->target : -1;
    }
    return out.empty() ? i18n::tr("Main Menu") : out;
}

std::string shownName(const Fav& f, const ui::Item* row) {
    if (!f.name.empty()) return f.name;
    return row ? row->label : i18n::tr(f.label);
}

void goTo(const ui::RowRef& r) {
    if (!ui::goToRef(r, false)) util::notify("Couldn't find it in the menu: it may not be there now");
}

void add(const ui::RowRef& r, const std::string& label, bool page) {
    const std::string shown = i18n::tr(label);
    if (indexOf(r) >= 0) return util::notify("Already in Favorites: %s", shown.c_str());
    if (int(g_favs.size()) >= kMax)
        return util::notify("Favorites is full (%d): take one off first (= on it)", kMax);
    Fav f;
    f.ref = kept(r);
    f.label = label;
    g_favs.push_back(std::move(f));
    save();
    if (page) util::notify("Added the page %s to Favorites (%d / %d)", shown.c_str(), int(g_favs.size()), kMax);
    else util::notify("Added to Favorites (%d / %d): %s", int(g_favs.size()), kMax, shown.c_str());
}
void toggleThing(const ui::Thing& t, const std::string& label) {
    const Kind* k = kindOf(t.kind);
    const std::string kindName = k ? i18n::tr(k->title) : t.kind;
    const int i = thingIndex(t.kind, t.id);
    if (i >= 0) {
        g_things.erase(g_things.begin() + i);
        save();
        util::notify("Removed from Favorites > %s: %s", kindName.c_str(), label.c_str());
        return;
    }
    if (thingCount(t.kind) >= kThingMax)
        return util::notify("Favorites > %s is full (%d): take one off first (= on it)", kindName.c_str(), kThingMax);
    g_things.push_back(ThingFav{t.kind, t.id, label});
    save();
    util::notify("Added to Favorites > %s (%d): %s", kindName.c_str(), thingCount(t.kind), label.c_str());
}
// The favorite rows that are switches (live, on their pages now) turned on or off at once, through their own change code.
int setAllSwitches(bool on) {
    int changed = 0;
    for (const Fav& f : g_favs) {
        int at = -1;
        bool live = false;
        const int page = ui::findRef(f.ref, &at, &live);
        if (page < 0 || at < 0 || !live) continue;
        ui::Item& it = ui::get(page).items[size_t(at)];
        if (it.type != ui::Type::Toggle || !it.b || it.badge == ui::Badge::NA) continue;
        if (it.badge == ui::Badge::Exp && !ui::settings.experimental) continue;
        if (*it.b == on) continue;
        *it.b = on;
        if (it.fn) it.fn();
        ++changed;
    }
    return changed;
}
int switchCount() {
    int n = 0;
    for (const Fav& f : g_favs) {
        int at = -1;
        bool live = false;
        const int page = ui::findRef(f.ref, &at, &live);
        n += page >= 0 && at >= 0 && live && ui::get(page).items[size_t(at)].type == ui::Type::Toggle;
    }
    return n;
}

// What a row is, for Organize Favorites.
const char* kindOf(const ui::Item* row) {
    if (!row) return "Not found";
    switch (row->type) {
    case ui::Type::Link: return "Page";
    case ui::Type::Toggle: return "Switch";
    case ui::Type::Int: case ui::Type::Float: return "Number";
    case ui::Type::List: return "List";
    case ui::Type::Info: return "Info";
    default: return "Action";
    }
}
void remove(int i) {
    if (i < 0 || i >= int(g_favs.size())) return;
    const std::string name = g_favs[size_t(i)].name.empty() ? i18n::tr(g_favs[size_t(i)].label) : g_favs[size_t(i)].name;
    g_favs.erase(g_favs.begin() + i);
    save();
    util::notify("Removed from Favorites: %s", name.c_str());
}
bool move(int from, int to) {
    if (from < 0 || to < 0 || from >= int(g_favs.size()) || to >= int(g_favs.size()) || from == to) return false;
    Fav f = std::move(g_favs[size_t(from)]);
    g_favs.erase(g_favs.begin() + from);
    g_favs.insert(g_favs.begin() + to, std::move(f));
    save();
    return true;
}

// The row's English label (its key) for the current page's selected row, translated, as the name it was added under.
std::string selectedLabel() {
    const int sel = ui::selected();
    if (sel < 0) return std::string();
    const ui::Item& it = ui::get(ui::currentMenu()).items[size_t(sel)];
    return it.ref ? it.ref->key : it.key;
}

void buildFavorites(ui::Menu& m) {
    if (g_favs.empty() && g_things.empty()) {
        m.info("No favorites yet", "Press = on any row to add it here, or Shift+= to add the page you're on (up to "
               "50). = on a vehicle, ped, weapon, item, place or animation adds that thing to its own list.");
    }
    for (size_t i = 0; i < g_favs.size(); ++i) {
        const Fav& f = g_favs[i];
        auto ref = std::make_shared<const ui::RowRef>(f.ref);
        int at = -1;
        bool live = false, setup = false;
        const int page = ui::findRef(f.ref, &at, &live, &setup);
        const ui::Item* row = page >= 0 && at >= 0 ? &ui::get(page).items[size_t(at)] : nullptr;
        const std::string path = pathOf(f.ref);
        const std::string where = row && row->type == ui::Type::Link ? util::fmt(i18n::tr("A page, in %s.").c_str(), path.c_str())
                                                                     : util::fmt(i18n::tr("In %s.").c_str(), path.c_str());
        const std::string name = shownName(f, row);
        if (row && live) {  // the row itself, working here
            ui::Item copy = *row;
            copy.ref = ref;
            copy.label = name;
            copy.desc = where + " " + row->desc;
            copy.newIn = nullptr;
            copy.remember = false;
            if (!copy.adjustable() && !copy.onRight) {
                copy.onRight = [r = f.ref] { goTo(r); };
                copy.rightHint = "Go To";
            }
            m.items.push_back(std::move(copy));
            continue;
        }
        if (page >= 0 && (row || setup)) {
            // Behind a link that sets something up (a category): Enter goes there as you would and does what Enter does.
            m.items.emplace_back();
            ui::Item& it = m.items.back();
            it.type = ui::Type::Action;
            it.label = name;
            it.key = f.ref.key;
            it.desc = where + " " + i18n::tr("Enter goes there and uses it; Right only goes there.") + (row ? " " + row->desc : "");
            it.fn = [r = f.ref] {
                if (!ui::goToRef(r, true)) util::notify("Couldn't find it in the menu: it may not be there now");
            };
            it.onRight = [r = f.ref] { goTo(r); };
            it.rightHint = "Go To";
            it.value = [] { return i18n::tr("Go"); };
            it.ref = ref;
            it.remember = false;
            continue;
        }
        m.items.emplace_back();  // gone: listed until it's taken off
        ui::Item& it = m.items.back();
        it.type = ui::Type::Info;
        it.label = name;
        it.key = f.ref.key;
        it.desc = where + " " + i18n::tr("Not in the menu now (a saved item deleted, or a row of another version). = takes it off.");
        it.value = [] { return i18n::tr("Not found"); };
        it.ref = ref;
        it.remember = false;
    }
    // Things, a page for each kind that has any.
    for (size_t k = 0; k < g_kinds.size(); ++k) {
        const int n = thingCount(g_kinds[k].kind);
        if (!n) continue;
        const int idx = int(k);
        m.link(i18n::tr(g_kinds[k].title), g_kindMenu, g_kinds[k].desc, [idx] { g_kindShown = idx; })
            .val([n] { return util::fmt("%d", n); });
    }
    if (switchCount() > 1) {
        m.action("All Switches On", "Turns on every switch in Favorites (EXP ones only with Experimental Features "
                 "on).", [] {
            const int n = setAllSwitches(true);
            util::notify(n ? "Turned on %d switches" : "Every favorite switch is on already", n);
            ui::refresh();
        });
        m.action("All Switches Off", "Turns every switch on Favorites off.", [] {
            const int n = setAllSwitches(false);
            util::notify(n ? "Turned off %d switches" : "Every favorite switch is off already", n);
            ui::refresh();
        });
    }
    m.action("Add Favorite...", "Go to any row and press Enter to add it (Right on a page's row adds the page). "
             "Quicker: = on any row, Shift+= for the page you're on.", [] {
        if (int(g_favs.size()) >= kMax) return util::notify("Favorites is full (%d): take one off first (= on it)", kMax);
        util::notify("Go to the row and press Enter (Right on a page's row adds the page)");
        ui::pickRow([](int, int) {
            ui::RowRef r;
            if (!ui::currentRef(&r)) return util::notify("That row can't be a favorite");
            const ui::Item& it = ui::get(ui::currentMenu()).items[size_t(ui::selected())];
            add(r, selectedLabel(), it.type == ui::Type::Link);
        });
        ui::pop();
    })
        .val([] { return util::fmt("%d / %d", int(g_favs.size()), kMax); });
    m.link("Organize Favorites", g_orgMenu, "Move them, give one a name of your own, take one or all off.");
    settingsm::hotkeyRow(m, ui::Hotkey::Favorites, "Favorites Hotkey");
    settingsm::hotkeyRow(m, ui::Hotkey::FavoriteRow, "Add / Remove Favorite Key");
    settingsm::hotkeyRow(m, ui::Hotkey::Search, "Search All Hotkey");
}

// One kind's things, each made by its module's own row code (works as on its own page). = on one takes it off;
// Shift+Up / Shift+Down move it.
std::vector<int> kindRows;  // g_things indexes of the page shown, in order
void buildKind(ui::Menu& m) {
    kindRows.clear();
    if (g_kindShown < 0 || g_kindShown >= int(g_kinds.size())) return;
    const Kind& k = g_kinds[size_t(g_kindShown)];
    m.title = i18n::tr(k.title);
    for (size_t i = 0; i < g_things.size(); ++i) {
        const ThingFav& t = g_things[i];
        if (t.kind != k.kind) continue;
        kindRows.push_back(int(i));
        const size_t before = m.items.size();
        if (!k.row || !k.row(m, t.id) || m.items.size() != before + 1) {
            m.items.resize(before);
            m.info(t.name, "Not in the game or the lists now. = takes it off.", [] { return i18n::tr("Not found"); });
            m.items.back().thing = std::make_shared<const ui::Thing>(ui::Thing{t.kind, t.id});
        }
        m.items.back().remember = false;
        m.items.back().newIn = nullptr;
    }
    if (kindRows.empty()) m.info("None left", "= on one of them anywhere in the menu adds it again.");
    else
        m.action(util::fmt(i18n::tr("Remove All %s").c_str(), i18n::tr(k.title).c_str()), "Press twice to take every one of these off.", [] {
            if (g_kindShown < 0 || g_kindShown >= int(g_kinds.size())) return;
            const std::string kind = g_kinds[size_t(g_kindShown)].kind;
            const double now = util::now();
            if (g_clearAskedAt < 0 || now - g_clearAskedAt > 3.0) {
                g_clearAskedAt = now;
                return util::notify("Press it again to take all %d off", thingCount(kind));
            }
            g_clearAskedAt = -1;
            g_things.erase(std::remove_if(g_things.begin(), g_things.end(), [&](const ThingFav& t) { return t.kind == kind; }), g_things.end());
            save();
            ui::pop();
        });
}
bool moveThing(int from, int to) {
    if (from < 0 || to < 0 || from >= int(kindRows.size()) || to >= int(kindRows.size()) || from == to) return false;
    const int a = kindRows[size_t(from)], b = kindRows[size_t(to)];
    std::swap(g_things[size_t(a)], g_things[size_t(b)]);
    save();
    return true;
}

void buildOrganize(ui::Menu& m) {
    if (g_favs.empty()) m.info("No favorites yet", "Press = on any row of any page to add it.");
    for (size_t i = 0; i < g_favs.size(); ++i) {
        const Fav& f = g_favs[i];
        int at = -1;
        const int page = ui::findRef(f.ref, &at, nullptr);
        const ui::Item* row = page >= 0 && at >= 0 ? &ui::get(page).items[size_t(at)] : nullptr;
        const std::string name = util::fmt("%d. %s", int(i) + 1, shownName(f, row).c_str());
        m.link(name, g_itemMenu, util::fmt(i18n::tr("In %s. Move it, rename it or take it off. Shift+Up / Shift+Down moves it here too.").c_str(),
                                           pathOf(f.ref).c_str()),
               [i] { g_edit = int(i); })
            .val([k = kindOf(row)] { return i18n::tr(k); });
        m.items.back().label = name;
    }
    if (!g_favs.empty())
        m.action("Remove All Favorites", "Press twice to take every favorite off.", [] {
            const double now = util::now();
            if (g_clearAskedAt < 0 || now - g_clearAskedAt > 3.0) {
                g_clearAskedAt = now;
                return util::notify("Press Remove All Favorites again to take all %d off", int(g_favs.size()));
            }
            g_clearAskedAt = -1;
            const int n = int(g_favs.size());
            g_favs.clear();
            save();
            util::notify("Removed all %d favorites", n);
            ui::refresh();
        });
}

void buildItem(ui::Menu& m) {
    if (g_edit < 0 || g_edit >= int(g_favs.size())) {
        m.info("Gone", "That favorite isn't there any more.");
        return;
    }
    const Fav& f = g_favs[size_t(g_edit)];
    int at = -1;
    const int page = ui::findRef(f.ref, &at, nullptr);
    const ui::Item* row = page >= 0 && at >= 0 ? &ui::get(page).items[size_t(at)] : nullptr;
    m.title = shownName(f, row);
    m.info("Where", "The page it's on, as you reach it from the Main Menu.", [r = f.ref] { return pathOf(r); });
    m.action("Go To", "The menu goes to it: its page, the row selected.", [r = f.ref] { goTo(r); });
    m.action("Move Up", "One place up in Favorites.", [] {
        if (move(g_edit, g_edit - 1)) --g_edit, ui::refresh();
    });
    m.action("Move Down", "One place down in Favorites.", [] {
        if (move(g_edit, g_edit + 1)) ++g_edit, ui::refresh();
    });
    m.action("Move to Top", "First in Favorites.", [] {
        if (move(g_edit, 0)) g_edit = 0, ui::refresh();
    });
    m.action("Rename...", "A name of your own for it, shown on Favorites.", [] {
        if (g_edit < 0 || g_edit >= int(g_favs.size())) return;
        ui::textInput("Name for this favorite:", g_favs[size_t(g_edit)].name, [](const std::string& s) {
            if (g_edit < 0 || g_edit >= int(g_favs.size())) return;
            g_favs[size_t(g_edit)].name = s;
            save();
            ui::refresh();
        });
    })
        .val([] { return g_edit >= 0 && g_edit < int(g_favs.size()) && !g_favs[size_t(g_edit)].name.empty() ? g_favs[size_t(g_edit)].name
                                                                                                         : std::string(); });
    if (!f.name.empty())
        m.action("Use Its Own Name", "Back to the row's own name.", [] {
            if (g_edit < 0 || g_edit >= int(g_favs.size())) return;
            g_favs[size_t(g_edit)].name.clear();
            save();
            ui::refresh();
        });
    m.action("Remove from Favorites", "Takes it off Favorites (the row itself stays where it is).", [] {
        remove(g_edit);
        g_edit = -1;
        ui::pop();
    });
}
}  // namespace

int count() { return int(g_favs.size()); }
int thingTotal() { return int(g_things.size()); }
void addKind(const char* kind, const char* title, const char* desc, std::function<bool(ui::Menu&, const std::string&)> row) {
    for (Kind& k : g_kinds)
        if (k.kind == kind) { k.row = std::move(row); return; }
    g_kinds.push_back(Kind{kind, title, desc, std::move(row)});
}
bool has(const ui::RowRef& r) { return indexOf(r) >= 0; }

bool marked(int menu, const ui::Item& it) {
    if (menu == g_menu || menu == g_orgMenu || menu == g_itemMenu || menu == g_kindMenu) return false;  // Favorites: every row is one
    if (it.thing) return thingIndex(it.thing->kind, it.thing->id) >= 0;
    if (g_marks.empty()) return false;
    if (it.ref) return g_marks.count(markOf(clean(it.ref->page), clean(it.ref->key))) != 0;
    if (it.key.empty() || ui::get(menu).copies) return false;
    return g_marks.count(markOf(clean(ui::pageName(menu)), clean(it.key))) != 0;
}

void toggleSelected() {
    const int cur = ui::currentMenu();
    if (cur == g_orgMenu || cur == g_itemMenu) return;
    const int sel = ui::selected();
    if (sel >= 0 && sel < int(ui::get(cur).items.size())) {
        const ui::Item& it = ui::get(cur).items[size_t(sel)];
        if (it.thing && kindOf(it.thing->kind)) {  // a vehicle, a weapon, an item...: the thing itself
            toggleThing(*it.thing, it.label);
            if (cur == g_kindMenu || cur == g_menu) ui::refresh();
            return;
        }
    }
    ui::RowRef r;
    if (!ui::currentRef(&r)) return util::notify("This row can't be a favorite");
    const int i = indexOf(r);
    if (i >= 0) {
        remove(i);
        if (cur == g_menu) ui::refresh();
        return;
    }
    const ui::Item& it = ui::get(cur).items[size_t(sel)];
    add(r, it.ref ? it.ref->key : it.key, it.type == ui::Type::Link);
}

void toggleCurrentPage() {
    const int cur = ui::currentMenu();
    if (cur < 0) return;
    if (ui::get(cur).copies) return util::notify("This page can't be a favorite");
    ui::RowRef r;
    if (!ui::currentPageRef(&r)) {
        if (cur == 0) return util::notify("The Main Menu is always there: open a page and press Shift+= on it");
        return util::notify("Add this page with = on the row that opens it");
    }
    const int i = indexOf(r);
    if (i >= 0) return remove(i);
    add(r, r.key, true);
}

bool pageIsFavorite() {
    if (g_favs.empty() || !ui::isOpen()) return false;
    const int cur = ui::currentMenu();
    if (cur < 0 || ui::get(cur).copies) return false;
    ui::RowRef r;
    return ui::currentPageRef(&r) && indexOf(r) >= 0;
}

void open() {
    if (!ui::isOpen()) ui::open();
    ui::textInputStop();
    if (ui::currentMenu() != g_menu) ui::push(g_menu);
}

void tick(double) {
    if (!ui::hotkeyPressed(ui::Hotkey::Favorites)) return;
    if (ui::isOpen() && ui::currentMenu() == g_menu) ui::close();  // its hotkey again: closed
    else open();
}

int buildMenu() {
    load();
    g_menu = ui::create("Favorites", "favorites");
    g_orgMenu = ui::create("Organize Favorites", "favorites_organize");
    g_itemMenu = ui::create("Favorite", "favorites_item");
    g_kindMenu = ui::create("Favorites", "favorites_kind");
    for (int id : {g_menu, g_orgMenu, g_itemMenu, g_kindMenu}) {
        ui::get(id).remember = false;
        ui::get(id).copies = true;  // its rows are favorites (copies) or its own: never favorited or searched themselves
    }
    ui::get(g_menu).rebuild = buildFavorites;
    ui::get(g_orgMenu).rebuild = buildOrganize;
    ui::get(g_itemMenu).rebuild = buildItem;
    ui::get(g_kindMenu).rebuild = buildKind;
    ui::get(g_kindMenu).reorder = [](int from, int to) {
        if (!moveThing(from, to)) return false;
        ui::refresh();
        return true;
    };
    auto reorder = [](int from, int to) {
        if (from >= int(g_favs.size()) || to >= int(g_favs.size()) || !move(from, to)) return false;
        ui::refresh();
        return true;
    };
    ui::get(g_menu).reorder = reorder;
    ui::get(g_orgMenu).reorder = reorder;
    return g_menu;
}

}  // namespace favorites

// === KastCity Unit: search ===
namespace search {
namespace {
constexpr int kPerSource = 15;      // things of one kind shown (the rest: its own search)
constexpr int kMaxRows = 60;        // menu rows shown
constexpr double kIndexAge = 30.0;  // seconds an index is used before it's made again
constexpr int kRecent = 8;
constexpr int kMaxEntries = 20000;

struct Source {
    std::string name;
    std::function<void(ui::Menu&, const std::string&)> rows;
    std::function<void(const std::string&)> full;
    bool inEverything = true;  // false: only through Look In (a narrower view of things another source lists)
};
std::vector<Source> g_sources;

struct Entry {
    int page = -1, chain = -1;   // where the row is: its page, and the links to it (g_chains)
    std::string key, label;      // the row's English label and its name as shown
    std::string lowLabel, lowKey, lowDesc;
    ui::Type type = ui::Type::Action;
    bool live = false;           // nothing on the way sets something up: it can work right here
};
std::vector<std::vector<std::string>> g_chains;  // link keys from the Main Menu
std::vector<std::string> g_paths, g_lowPaths;     // "Player > Movement", per chain
std::vector<Entry> g_index;
double g_indexedAt = -1;
int g_indexedPages = 0, g_indexedMenus = -1;

int g_menu = -1;
std::string g_query;
int g_lookIn = 0;                // 0 everything, 1 the menu's rows, 2.. a source
std::vector<std::string> g_recent;
bool g_wantTyping = false;
int g_firstResult = -1;          // the first result's row on the page (selected as you type)

std::string lower(const std::string& s) {
    return searchtext::fold(s);
}
std::vector<std::string> words(const std::string& q) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : lower(q)) {
        if (c == ' ' || c == '\t') {
            if (!cur.empty()) out.push_back(cur), cur.clear();
        } else {
            cur += c;
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

// ---- the index -----------------------------------------------------------------------------------------------------
void buildIndex() {
    const auto t0 = std::chrono::steady_clock::now();
    g_index.clear();
    g_chains.assign(1, {});
    g_paths.assign(1, std::string());
    g_lowPaths.assign(1, std::string());
    const int pages = ui::menuCount();
    std::vector<char> seen(size_t(pages), 0);
    struct Q { int page, chain; bool setup; };
    std::vector<Q> queue{{0, 0, false}};
    seen[0] = 1;
    int walked = 0;
    for (size_t qi = 0; qi < queue.size() && int(g_index.size()) < kMaxEntries; ++qi) {
        const Q q = queue[qi];
        ui::Menu& m = ui::get(q.page);
        if (m.copies) continue;  // Favorites, Search All: copies of other pages' rows
        if (m.noSearch) continue;  // About: credits and versions, nothing to change (0.13.1)
        if (m.rebuild) {
            if (q.setup) continue;  // its rows depend on what a link set up: not searched (its link is)
            ui::rebuildMenu(q.page);  // as when you open it
        }
        ++walked;
        const size_t n = m.items.size();
        for (size_t i = 0; i < n; ++i) {
            const ui::Item& it = ui::get(q.page).items[i];  // read again each time: nothing below rebuilds this page
            if (it.label.empty() || it.key.empty()) continue;
            if (it.type == ui::Type::Link && it.target == g_menu) continue;  // Search All itself
            Entry e;
            e.page = q.page;
            e.chain = q.chain;
            e.key = it.key;
            e.label = it.label;
            e.lowLabel = lower(it.label);
            e.lowKey = lower(it.key);
            e.lowDesc = lower(it.desc);
            e.type = it.type;
            e.live = !q.setup;
            g_index.push_back(std::move(e));
            if (it.type != ui::Type::Link || it.target < 0 || it.target >= pages || seen[size_t(it.target)]) continue;
            const bool setup = q.setup || bool(it.fn);
            if (setup && ui::get(it.target).rebuild) continue;  // a category's page: what it shows depends on the link
            seen[size_t(it.target)] = 1;
            std::vector<std::string> chain = g_chains[size_t(q.chain)];
            chain.push_back(it.key);
            g_chains.push_back(std::move(chain));
            const std::string& up = g_paths[size_t(q.chain)];
            g_paths.push_back(up.empty() ? it.label : up + " > " + it.label);
            g_lowPaths.push_back(lower(g_paths.back()));
            queue.push_back({it.target, int(g_chains.size()) - 1, setup});
        }
    }
    g_indexedAt = util::now();
    g_indexedPages = walked;
    g_indexedMenus = pages;
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    util::log("search: %d rows on %d pages indexed in %.1f ms", int(g_index.size()), walked, ms);
}
bool indexStale() {
    return g_indexedAt < 0 || util::now() - g_indexedAt > kIndexAge || g_indexedMenus != ui::menuCount();
}

// How well an entry matches every word (0: not every word is in it). The name first, the English name, the pages on
// the way, then (words of three letters or more) the description.
int score(const Entry& e, const std::vector<std::string>& ws, const std::string& whole) {
    int total = 0;
    const std::string& path = g_lowPaths[size_t(e.chain)];
    for (const std::string& w : ws) {
        int s = 0;
        const size_t at = e.lowLabel.find(w);
        if (at == 0) s = 100;
        else if (at != std::string::npos && !std::isalnum(static_cast<unsigned char>(e.lowLabel[at - 1]))) s = 80;
        else if (at != std::string::npos) s = 45;
        else if (e.lowKey.find(w) != std::string::npos) s = e.lowKey.rfind(w, 0) == 0 ? 40 : 30;
        else if (path.find(w) != std::string::npos) s = 35;  // it's on that page: "repair vehicle" is Vehicle's Instant Repair
        else if (w.size() >= 3 && e.lowDesc.find(w) != std::string::npos) s = 3;  // only mentioned: a weak sign
        if (!s) return 0;
        total += s;
    }
    if (e.lowLabel == whole || e.lowKey == whole) total += 160;
    else if (e.lowLabel.rfind(whole, 0) == 0 || e.lowKey.rfind(whole, 0) == 0) total += 60;
    if (e.type == ui::Type::Link) total += 3;
    if (e.type == ui::Type::Info) total -= 20;
    if (!e.live) total -= 4;
    return std::max(total, 1);
}

ui::RowRef refOf(const Entry& e) {
    ui::RowRef r;
    r.chain = g_chains[size_t(e.chain)];
    r.page = ui::pageName(e.page);
    r.key = e.key;
    return r;
}

void addRecent(const std::string& q) {
    const std::string t = util::trim(q);
    if (t.empty()) return;
    g_recent.erase(std::remove(g_recent.begin(), g_recent.end(), t), g_recent.end());
    g_recent.insert(g_recent.begin(), t);
    if (int(g_recent.size()) > kRecent) g_recent.resize(size_t(kRecent));
    util::Ini ini;
    ini.load(util::dataDir() + L"settings.ini");
    std::string v;
    for (const std::string& r : g_recent) {
        std::string c = r;
        for (char& ch : c)
            if (ch == '|' || ch == '=' || ch == '\n' || ch == '\r') ch = ' ';
        v += (v.empty() ? "" : "|") + c;
    }
    ini.set("search_recent", v);
    ini.saveSoon(util::dataDir() + L"settings.ini", "# KastCity settings (written by the menu; safe to edit while the game is closed)\n");
    settingsm::save();
}

void startTyping();

// ---- the page ------------------------------------------------------------------------------------------------------
void addMenuResults(ui::Menu& m, const std::vector<std::string>& ws, const std::string& whole) {
    std::vector<std::pair<int, int>> hits;  // score, entry
    for (size_t i = 0; i < g_index.size(); ++i)
        if (const int s = score(g_index[i], ws, whole)) hits.push_back({s, int(i)});
    std::stable_sort(hits.begin(), hits.end(), [](const auto& a, const auto& b) {
        if (a.first != b.first) return a.first > b.first;
        return g_index[size_t(a.second)].label.size() < g_index[size_t(b.second)].label.size();
    });
    if (g_lookIn == 1 && hits.empty())
        m.info("No matches", "Nothing in the menu has that name. Fewer letters, or another word?");
    int shown = 0;
    for (const auto& h : hits) {
        if (shown >= kMaxRows) break;
        const Entry& e = g_index[size_t(h.second)];
        const ui::RowRef r = refOf(e);
        auto ref = std::make_shared<const ui::RowRef>(r);
        const std::string& path = g_paths[size_t(e.chain)];
        const std::string where = path.empty() ? i18n::tr("On the Main Menu.") : util::fmt(i18n::tr("In %s.").c_str(), path.c_str());
        int at = -1;
        bool live = false;
        const int page = e.live ? ui::findRef(r, &at, &live) : -1;
        if (page >= 0 && at >= 0 && live) {  // the row itself, working here
            ui::Item copy = ui::get(page).items[size_t(at)];
            copy.ref = ref;
            copy.desc = where + " " + copy.desc;
            copy.newIn = nullptr;
            copy.remember = false;
            if (!copy.adjustable()) {
                if (!copy.value && !path.empty()) copy.value = [path] { return path; };
                if (!copy.onRight) {
                    copy.onRight = [r] { if (!ui::goToRef(r, false)) util::notify("Couldn't find it in the menu: it may not be there now"); };
                    copy.rightHint = "Go To";
                }
            }
            m.items.push_back(std::move(copy));
        } else if (!e.live) {  // behind a link that sets something up: there, as you would go
            m.items.emplace_back();
            ui::Item& it = m.items.back();
            it.type = ui::Type::Action;
            it.label = e.label;
            it.key = e.key;
            it.desc = where + " " + i18n::tr("Enter goes there (Right too).");
            it.fn = [r] { if (!ui::goToRef(r, false)) util::notify("Couldn't find it in the menu: it may not be there now"); };
            it.onRight = it.fn;
            it.rightHint = "Go To";
            it.value = [path] { return path; };
            it.ref = ref;
            it.remember = false;
        } else {
            continue;  // gone since the index was made
        }
        ++shown;
    }
    if (int(hits.size()) > shown && shown >= kMaxRows)
        m.info("More", "Type more of the name to narrow it down.", [n = int(hits.size()) - shown] { return util::fmt("+%d", n); });
}

void addSourceResults(ui::Menu& m, size_t si, const std::string& q, bool only) {
    const Source& src = g_sources[si];
    ui::Menu rows;
    src.rows(rows, q);
    if (rows.items.empty()) {
        if (only) m.info("No matches", util::fmt(i18n::tr("No %s by that name.").c_str(), i18n::tr(src.name).c_str()));
        return;
    }
    const int n = int(rows.items.size());
    m.info(src.name, util::fmt(i18n::tr("%s found by that name.").c_str(), i18n::tr(src.name).c_str()),
           [n] { return util::fmt("%d", n); });
    const int most = only ? kMaxRows : kPerSource;
    for (int i = 0; i < n && i < most; ++i) {
        ui::Item it = rows.items[size_t(i)];
        it.desc = i18n::tr(src.name) + ". " + it.desc;
        it.remember = false;
        it.newIn = nullptr;
        m.items.push_back(std::move(it));
    }
    if (n > most && src.full)
        m.action(util::fmt(i18n::tr("All %d %s...").c_str(), n, i18n::tr(src.name).c_str()), "Opens its own search with this text.",
                 [si, q] { g_sources[si].full(q); });
}

void buildPage(ui::Menu& m) {
    m.action("Type to Search", "Type an option, page, vehicle, ped, animation or place. Up / Down move through "
             "results, Enter uses one, Esc stops typing. / starts a search anywhere.", [] { startTyping(); })
        .val([] { return ui::textInputLiveActive() ? i18n::tr("typing") : std::string("/"); });
    std::vector<std::string> look = {"Everything", "Menu Options"};
    for (const Source& s : g_sources) look.push_back(s.name);
    if (g_lookIn >= int(look.size())) g_lookIn = 0;
    m.list("Look In", &g_lookIn, look, "Everything, only the menu's own options and pages, or one kind of thing.", [] {
        ui::refresh();
    });
    g_firstResult = int(m.items.size());
    const std::string q = util::trim(g_query);
    if (q.empty()) {  // the last searches, and a tip
        for (const std::string& r : g_recent) {
            m.action(r, "A search you made. Enter searches it again.", [r] {
                g_query = r;
                ui::refresh();
                ui::select(g_firstResult);
            }).val([] { return i18n::tr("Recent"); });
            m.items.back().label = r;  // as typed, not translated
        }
        m.info("Tip", "Try god, teleport, weather, infernus, shark, dance or airport. = on a result adds it to Favorites.");
        return;
    }
    if (indexStale() && g_index.empty()) {
        m.info("Indexing the menu...", "A moment: every page of the menu is being read.");
        return;
    }
    const std::vector<std::string> ws = words(q);
    const std::string whole = lower(q);
    const size_t before = m.items.size();
    if (g_lookIn <= 1) addMenuResults(m, ws, whole);
    if (q.size() >= 2 || g_lookIn >= 2) {
        if (g_lookIn == 0) {
            for (size_t i = 0; i < g_sources.size(); ++i)
                if (g_sources[i].inEverything) addSourceResults(m, i, q, false);
        } else if (g_lookIn >= 2 && size_t(g_lookIn - 2) < g_sources.size()) {
            addSourceResults(m, size_t(g_lookIn - 2), q, true);
        }
    }
    if (m.items.size() == before)
        m.info("No matches", "Nothing has that name. Fewer letters, or another word? Look In: Everything searches the most.");
    // the first row you'd use: past the sources' headers
    g_firstResult = int(before);
    for (size_t i = before; i < m.items.size(); ++i)
        if (m.items[i].type != ui::Type::Info) { g_firstResult = int(i); break; }
}

void onChange(const std::string& q) {
    g_query = q;
    if (ui::currentMenu() != g_menu) return;
    ui::refresh();
    ui::select(g_firstResult);
}
void onEnter() {
    if (ui::currentMenu() != g_menu) return;
    const int sel = ui::selected();
    ui::Menu& m = ui::get(g_menu);
    if (sel < 0 || sel < g_firstResult || sel >= int(m.items.size())) return;
    if (!util::trim(g_query).empty()) addRecent(g_query);
    ui::Item& it = m.items[size_t(sel)];
    ui::runItem(it);  // may rebuild this page (a switch's change refreshes it): `it` isn't used after this
}
void onEnd() { addRecent(g_query); }  // Esc (or Backspace with nothing left): what was typed is a search made

void startTyping() {
    if (ui::currentMenu() != g_menu) return;
    ui::textInputLive(g_query, onChange, onEnter, onEnd);
}
}  // namespace

void addSource(const char* name, std::function<void(ui::Menu&, const std::string&)> rows, std::function<void(const std::string&)> full,
               bool inEverything) {
    g_sources.push_back({name, std::move(rows), std::move(full), inEverything});
}

bool onPage() { return ui::isOpen() && g_menu >= 0 && ui::currentMenu() == g_menu; }
void invalidate() { g_indexedAt = -1; }
void beginTyping() { g_wantTyping = true; }

void open(bool typing) {
    if (!ui::isOpen()) ui::open();
    if (ui::currentMenu() != g_menu) {
        ui::textInputStop();
        ui::push(g_menu);
    }
    if (typing) g_wantTyping = true;
}

void openIn(const char* source) {
    for (size_t i = 0; i < g_sources.size(); ++i)
        if (g_sources[i].name == source) g_lookIn = int(i) + 2;
    g_query.clear();
    open(true);
    ui::refresh();
}

void tick(double) {
    static bool wasOn = false;
    if (ui::hotkeyPressed(ui::Hotkey::Search)) {
        if (onPage() && !ui::textInputActive()) ui::close();  // its hotkey again: closed
        else open(true);
    }
    if (!onPage()) {
        g_wantTyping = false;
        wasOn = false;
        return;
    }
    const bool arrived = !wasOn;
    wasOn = true;
    // Indexed when you arrive (if the last index is old) or while there's none: here, between the frames' menu work,
    // never inside a row's code. Not again while you stay, so the results don't shift under you.
    if ((arrived && indexStale()) || g_index.empty()) {
        buildIndex();
        if (!util::trim(g_query).empty()) {
            const int sel = ui::selected();
            ui::refresh();
            if (sel >= 0) ui::select(sel);
        }
    }
    if (g_wantTyping && !ui::textInputActive()) {
        g_wantTyping = false;
        startTyping();
        if (!util::trim(g_query).empty()) ui::select(g_firstResult);
    }
}

int buildMenu() {
    // Look In's order: the kinds looked for most first (the modules add theirs as their menus are built).
    static const char* const kOrder[] = {"Vehicles", "Peds", "Weapons", "Locations", "Animations"};
    auto rank = [](const Source& s) {
        for (int i = 0; i < 5; ++i) if (s.name == kOrder[i]) return i;
        return 5;
    };
    std::stable_sort(g_sources.begin(), g_sources.end(), [&](const Source& a, const Source& b) { return rank(a) < rank(b); });
    g_menu = ui::create("Search All", "search_all");
    ui::Menu& m = ui::get(g_menu);
    m.remember = false;
    m.copies = true;
    m.search = &g_query;
    m.rebuild = buildPage;
    util::Ini ini;
    ini.load(util::dataDir() + L"settings.ini");
    for (const std::string& r : util::split(ini.get("search_recent"), '|'))
        if (!util::trim(r).empty() && int(g_recent.size()) < kRecent) g_recent.push_back(util::trim(r));
    return g_menu;
}

}  // namespace search

// === KastCity Unit: addons ===
extern bool g_unloaded;  // main.cpp: Unload KastCity was used (nothing new is started after that)

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <deque>
#include <memory>
#include <type_traits>

namespace addons {
namespace {
// Settings kept in settings.ini (the Addon Settings page).
struct Config {
    bool enabled = true;
    int jobCap = 8;                 // pending jobs per addon
    int faultLimit = 3;             // faults inside faultWindow seconds that switch an addon off
    int faultWindow = 30;
    int slowMs = 5;                 // a callback slower than this is logged (0: never)
    int maxItems = 128;             // items shown at once on one page
    int maxPages = 32;              // pages per addon
    int maxSubs = 32;               // event subscriptions per addon
    int notifyMs = 400;             // least time between two notifications of one addon
    int logLines = 40;              // log lines per 10 s per addon
    int maxEvents = 64;             // events waiting for the UI fiber
    int maxData = 2000;             // vehicles, peds and scenarios one addon may add, each
    int maxSpawns = 64;             // (API 1.2) entities one addon's spawn calls may have alive at once
    bool saveValues = true;         // remember the values of items an addon asked to be saved
    std::vector<std::string> off;   // ids the user switched off
} g_cfg;

bool contains(const std::vector<std::string>& v, const std::string& s) { return std::find(v.begin(), v.end(), s) != v.end(); }

// Active: running. Disabled: switched off (by the user, or all addons are). Gone: its module was unloaded.
// Rejected: init failed. Faulted: switched off after repeated faults. Replaced: switched off and on again, a newer record took its place.
enum class State { Active, Gone, Rejected, Disabled, Replaced, Faulted };
enum class Kind { Action, Toggle, Int, Float, List, Link, Info, Header, Text };

struct AItem {
    Kind kind = Kind::Action;
    std::string label, desc, fmt;
    std::vector<std::string> opts;
    bool b = false;
    int i = 0, imin = 0, imax = 0, istep = 1;
    float f = 0, fmin = 0, fmax = 0, fstep = 0.1f;
    int badge = KASTCITY_BADGE_NONE;
    bool removed = false;
    bool hidden = false;
    KeroMenu target = 0;
    KeroActionFn onAction = nullptr;
    KeroToggleFn onToggle = nullptr;
    KeroIntFn onInt = nullptr;
    KeroFloatFn onFloat = nullptr;
    KeroTextFn onText = nullptr;
    KeroStringFn onString = nullptr;
    std::string text, prompt;  // Text items: the value and what the prompt asks
    bool saved = false;        // item_set_saved: the value is kept in the addon's values.ini
    std::string saveKey;
    void* user = nullptr;
};

constexpr size_t kMaxSlots = 4096;  // items added to one page since it was last cleared (removed ones keep their slot)

struct AMenu {
    int ui = -1;  // id in ui::
    std::string title;
    std::deque<std::unique_ptr<AItem>> items;     // a slot number is the position + 1
    std::deque<std::unique_ptr<AItem>> graveyard; // cleared items, kept until the end of the frame (the ui may still point at them)
    uint8_t gen = 0;                              // bumped by menu_clear: older handles stop working
    int live = 0;                                 // items not removed (what the Max Items Per Page limit counts)
    bool visible = true;
};

// A KeroItem: page (7 bits), generation (8 bits), slot (17 bits).
KeroItem makeHandle(KeroMenu menu, uint8_t gen, uint32_t slot) { return (menu << 25) | (uint32_t(gen) << 17) | slot; }

struct Subscription {
    int32_t handle;
    uint32_t type;
    KeroEventFn fn;
    void* user;
};

struct Addon {
    Addon(const Module& m, const KastCityAddonInfoV1& i) : mod(m), info(i), on(!contains(g_cfg.off, i.id)) {}
    Module mod;
    KastCityAddonInfoV1 info;
    KastCityApiV1 api{};
    State state = State::Active;
    bool on = true;  // the user's switch for this addon
    std::deque<AMenu> menus;  // KeroMenu is the index + 1
    KeroTickFn tick = nullptr;
    void* tickUser = nullptr;
    int pendingJobs = 0;
    std::vector<int> dirty;   // menus to rebuild at the end of the frame
    std::vector<double> faults;  // times of the latest faults
    std::string lastError;
    double lastSlowLog = -1e9;
    std::vector<Subscription> subs;
    int32_t nextSub = 0;
    double notifyAt = -1e9;               // last notification, for the rate limit
    double logWindow = -1e9;              // start of the current 10 s window of log lines
    int logCount = 0, logDropped = 0;
    std::vector<std::string> limitsSaid;  // limits already logged for this addon (once each)
    std::vector<std::string> data[4];     // lines added by add_data / add_location: vehicles, peds, scenarios, locations
    bool feeds = false;                   // it adds to KastCity's lists (files or add_data): they are reloaded when it comes or goes
    int nextLoc = 1;
    util::Ini values;                     // saved values (values.ini in the addon's data folder)
    bool valuesLoaded = false, valuesDirty = false;
    double valuesAt = -1e9;               // last write
    std::vector<KeroItem> restore;        // items whose saved value is to be handed to the addon on the next tick
    std::vector<Entity> spawned;          // (API 1.2) made by its spawn calls; pruned of what is gone when it's at the limit
};

// An event waiting to be delivered on the UI fiber (spawns and model changes happen on the worker fiber).
struct Pending {
    uint32_t type;
    double time;
    std::vector<uint8_t> data;
    const Addon* except = nullptr;  // (API 1.2) not told: its own spawn call made this entity, and it has the handle
};

// (API 1.2) The addon whose job is running on the worker fiber, while that job's code runs. guarded() clears it around
// every other call into an addon (a tick, a row, an event on the UI fiber while the job waits) and puts it back after,
// so the spawn calls, which wait, work only from inside the calling addon's own job. On Windows the job's fiber is
Addon* g_jobAddon = nullptr;
#ifdef _WIN32
void* g_jobFiber = nullptr;
#endif
std::vector<Pending> g_pending;
bool g_menuWasOpen = false;
bool g_cleanWas = false;
bool g_dataDirty = false;  // an addon came or went: its vehicles, peds and scenarios are reloaded at the end of the frame

std::deque<std::unique_ptr<Addon>> g_addons;
int g_pageId = -1;
bool g_pageDirty = false;  // the Addons page lists something that changed

void fault(Addon& a, const char* what, unsigned code);
void slow(Addon& a, const char* what, double seconds);

#ifdef _WIN32
unsigned sehCall(void (*fn)(void*), void* arg) {
    unsigned code = 0;
    __try {
        fn(arg);
    } __except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
        return code ? code : 1;
    }
    return 0;
}
#endif
template <class F> void thunk(void* p) { (*static_cast<F*>(p))(); }

// Every call into an addon goes through here: a fault (access violation, thrown exception...) is caught and counted,
// and a slow call is logged. Returns false after a fault.
template <class F> bool guarded(Addon* a, const char* what, F&& f) {
    using Fn = std::remove_reference_t<F>;
    const double t0 = util::now();
    unsigned code = 0;
    Addon* const job = g_jobAddon;  // a job sets it inside f; every other call runs with none
    g_jobAddon = nullptr;
#ifdef _WIN32
    code = sehCall(thunk<Fn>, &f);
#else
    try { f(); } catch (...) { code = 1; }
#endif
    g_jobAddon = job;
    if (a) {
        if (code) fault(*a, what, code);
        else slow(*a, what, util::now() - t0);
    }
    return code == 0;
}

Addon* byContext(void* ctx) {
    for (auto& a : g_addons)
        if (a.get() == ctx && a->state == State::Active) return a.get();
    return nullptr;
}

std::string clip(const char* s, size_t chars) {
    std::string out;
    for (; s && *s; ++s)
        if (static_cast<unsigned char>(*s) >= 0x20 && *s != 0x7F) out += *s;
    return util::utf8Prefix(out, chars);
}

// A printf format for one number: exactly one conversion from `allowed` (flags, then a width and a precision of at
// most two digits each), with any text and %% around it; otherwise the default. Kept short: it is printed every frame
// (and passed through the translation lookup of util::fmt, whose translations are checked against the English).
std::string safeFmt(const char* f, const char* allowed, const char* def) {
    if (!f) return def;
    const std::string s = f;
    if (s.size() > 32) return def;
    auto digit = [](char c) { return c >= '0' && c <= '9'; };
    int conversions = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        if (static_cast<unsigned char>(s[i]) < 0x20) return def;
        if (s[i] != '%') continue;
        if (i + 1 < s.size() && s[i + 1] == '%') { ++i; continue; }  // a literal percent sign
        size_t q = i + 1;
        while (q < s.size() && strchr("-+ 0#", s[q])) ++q;
        size_t d = q;
        while (q < s.size() && digit(s[q])) ++q;
        if (q - d > 2) return def;
        if (q < s.size() && s[q] == '.') {
            d = ++q;
            while (q < s.size() && digit(s[q])) ++q;
            if (q - d > 2) return def;
        }
        if (q >= s.size() || !strchr(allowed, s[q]) || ++conversions > 1) return def;
        i = q;
    }
    return conversions == 1 ? s : def;
}

bool validId(const char* id) {
    if (!id || !*id) return false;
    for (const char* p = id; *p; ++p)
        if (!isalnum(static_cast<unsigned char>(*p)) && *p != '.' && *p != '_' && *p != '-') return false;
    // The id names a folder: no "..", and no leading or trailing dot.
    return id[0] != '.' && id[strlen(id) - 1] != '.' && !strstr(id, "..");
}

// An addon hit one of the user's limits: said once in the log, so the author can find out why.
void limitReached(Addon& a, const char* what) {
    if (contains(a.limitsSaid, what)) return;
    a.limitsSaid.push_back(what);
    util::log("addon %s: the limit for %s is reached (Settings > Advanced > Addon Settings > Limits)", a.info.id, what);
}

AMenu* menuOf(Addon& a, KeroMenu m) { return m >= 1 && m <= a.menus.size() ? &a.menus[m - 1] : nullptr; }

AItem* itemOf(Addon& a, KeroItem h, int* menuIndex = nullptr) {
    const uint32_t mi = (h >> 25), gen = (h >> 17) & 0xFF, ii = (h & 0x1FFFF);
    if (!mi || !ii || mi > a.menus.size() || gen != a.menus[mi - 1].gen || ii > a.menus[mi - 1].items.size()) return nullptr;
    AItem& it = *a.menus[mi - 1].items[ii - 1];
    if (it.removed) return nullptr;
    if (menuIndex) *menuIndex = int(mi - 1);
    return &it;
}

// ---- saved values ----------------------------------------------------------------------------------------
std::wstring addonDirW(const Addon& a) {
    std::wstring d = util::dataDir() + L"addons\\";
    for (const char* c = a.info.id; *c; ++c) d += wchar_t(*c);  // ids are plain ASCII (validId)
    return d + L"\\";
}

std::string valueText(const AItem& it) {
    switch (it.kind) {
    case Kind::Toggle: return it.b ? "1" : "0";
    case Kind::Int: case Kind::List: return std::to_string(it.i);
    case Kind::Float: return util::fmt("%.6g", double(it.f));
    case Kind::Text: return it.text;
    default: return "";
    }
}

// Sets the item to a saved value (clamped like any value). False if it can't be read.
bool applyValue(AItem& it, const std::string& v) {
    switch (it.kind) {
    case Kind::Toggle: it.b = v == "1"; return true;
    case Kind::Int: it.i = std::min(std::max(int(strtol(v.c_str(), nullptr, 10)), it.imin), it.imax); return true;
    case Kind::List: it.i = std::min(std::max(int(strtol(v.c_str(), nullptr, 10)), 0), int(it.opts.size()) - 1); return true;
    case Kind::Float: {
        const float f = strtof(v.c_str(), nullptr);
        if (!std::isfinite(f)) return false;
        it.f = std::min(std::max(f, it.fmin), it.fmax);
        return true;
    }
    case Kind::Text: it.text = clip(v.c_str(), KASTCITY_MAX_TEXT); return true;
    default: return false;
    }
}

// A saved item changed: remember it (written a moment later, in addons::tick).
void noteChange(Addon& a, const AItem& it) {
    if (!it.saved || !g_cfg.saveValues) return;
    a.values.set(it.saveKey, valueText(it));
    a.valuesDirty = true;
}

void flushValues(Addon& a) {
    if (!a.valuesDirty) return;
    a.valuesDirty = false;
    a.valuesAt = util::now();
    CreateDirectoryW((util::dataDir() + L"addons\\").c_str(), nullptr);
    CreateDirectoryW(addonDirW(a).c_str(), nullptr);
    if (!a.values.save(addonDirW(a) + L"values.ini", "# KastCity: values this addon asked to keep (page/label = value)\n"))
        util::log("addon %s: could not write values.ini", a.info.id);
}

void markDirty(Addon& a, int menuIndex) {
    if (std::find(a.dirty.begin(), a.dirty.end(), menuIndex) == a.dirty.end()) a.dirty.push_back(menuIndex);
}

// Does the addon's data folder hold lists or themes for KastCity? (Only then are the lists reloaded when it starts.)
bool hasDataFiles(const Addon& a) {
    static const wchar_t* const kFiles[] = {L"vehicles.txt", L"peds.txt", L"scenarios.txt", L"locations.txt"};
    const std::wstring dir = addonDirW(a);
    for (const wchar_t* f : kFiles)
        if (util::fileExists(dir + f)) return true;
#ifdef _WIN32
    const DWORD at = GetFileAttributesW((dir + L"themes").c_str());
    return at != INVALID_FILE_ATTRIBUTES && (at & FILE_ATTRIBUTE_DIRECTORY);
#else
    return false;
#endif
}

// The addon stops being called; its pages say so the next time they are drawn.
void retire(Addon& a, State to) {
    flushValues(a);
    a.state = to;
    // Its vehicles, peds, scenarios, places and themes go: a full reload, so only when it had some.
    if (a.feeds || hasDataFiles(a)) g_dataDirty = true;
    a.tick = nullptr;
    a.subs.clear();
    for (size_t i = 0; i < a.menus.size(); ++i) markDirty(a, int(i));
    g_pageDirty = true;
}

std::string faultText(unsigned code) {
#ifdef _WIN32
    return code == 0xC0000005u ? "access violation" : util::fmt("exception 0x%08X", code);
#else
    return util::fmt("exception %u", code);
#endif
}

void fault(Addon& a, const char* what, unsigned code) {
    const double now = util::now();
    a.faults.erase(std::remove_if(a.faults.begin(), a.faults.end(), [&](double t) { return now - t > g_cfg.faultWindow; }), a.faults.end());
    a.faults.push_back(now);
    a.lastError = util::fmt("%s: %s", what, i18n::tr(faultText(code)).c_str());
    util::log("addon %s faulted in %s (%s), %d in the last %d s", a.info.id, what, faultText(code).c_str(), int(a.faults.size()), g_cfg.faultWindow);
    if (a.state != State::Active || int(a.faults.size()) < g_cfg.faultLimit) return;
    // Off and saved as off, so it stays off until the user switches it back on.
    a.on = false;
    if (!contains(g_cfg.off, a.info.id)) g_cfg.off.push_back(a.info.id);
    retire(a, State::Faulted);
    settingsm::save();
    util::notify("Addon %s switched off after %d faults (Settings > Advanced > Addon Settings)", a.info.name, int(a.faults.size()));
}

void slow(Addon& a, const char* what, double seconds) {
    if (g_cfg.slowMs <= 0 || seconds * 1000.0 < g_cfg.slowMs) return;
    if (!strcmp(what, "job")) return;  // a job runs on the worker and may WAIT: its time is the game's, not a stall (0.12.1)
    const double now = util::now();
    if (now - a.lastSlowLog < 10.0) return;  // not more than a line per 10 s
    a.lastSlowLog = now;
    util::log("addon %s: %s took %.1f ms (limit %d ms)", a.info.id, what, seconds * 1000.0, g_cfg.slowMs);
}

void rebuild(Addon* a, int mi, ui::Menu& m) {
    if (a->state != State::Active) {
        m.info(a->state == State::Disabled ? "This addon is switched off" : a->state == State::Faulted ? "This addon was switched off after repeated faults" : a->state == State::Rejected ? "This addon failed to start" : "This addon is no longer loaded",
               "Switch it on in Settings > Advanced > Addon Settings.");
        return;
    }
    // An item's function runs only while the addon does: a row may still be on screen for the rest of the frame in
    // which the addon was switched off, faulted or found unloaded.
    auto live = [a] { return a->state == State::Active; };
    const auto& items = a->menus[mi].items;
    for (size_t slot = 0; slot < items.size(); ++slot) {
        AItem& it = *items[slot];
        if (it.removed || it.hidden) continue;
        AItem* p = &it;  // owned by a unique_ptr: stays put until the page is cleared (and then until the frame ends)
        switch (it.kind) {
        case Kind::Action:
            m.action(it.label, it.desc, [a, p, live] { if (live()) guarded(a, "action", [&] { if (p->onAction) p->onAction(p->user); }); });
            break;
        case Kind::Toggle:
            m.toggle(it.label, &p->b, it.desc, [a, p, live] {
                if (!live()) return;
                noteChange(*a, *p);
                guarded(a, "toggle", [&] { if (p->onToggle) p->onToggle(p->user, p->b ? 1 : 0); });
            });
            break;
        case Kind::Int:
            m.integer(it.label, &p->i, it.imin, it.imax, it.istep, p->fmt.c_str(), it.desc, [a, p, live] {
                if (!live()) return;
                noteChange(*a, *p);
                guarded(a, "int", [&] { if (p->onInt) p->onInt(p->user, p->i); });
            });
            break;
        case Kind::Float:
            m.real(it.label, &p->f, it.fmin, it.fmax, it.fstep, p->fmt.c_str(), it.desc, [a, p, live] {
                if (!live()) return;
                noteChange(*a, *p);
                guarded(a, "float", [&] { if (p->onFloat) p->onFloat(p->user, p->f); });
            });
            break;
        case Kind::List:
            m.list(it.label, &p->i, it.opts, it.desc, [a, p, live] {
                if (!live()) return;
                noteChange(*a, *p);
                guarded(a, "list", [&] { if (p->onInt) p->onInt(p->user, p->i); });
            });
            break;
        case Kind::Link: {
            AMenu* t = menuOf(*a, it.target);
            if (t && t->visible) m.link(it.label, t->ui, it.desc);
            break;
        }
        case Kind::Text: {
            // By slot number (a deque's elements aren't contiguous, so no pointer arithmetic on them).
            const KeroItem h = makeHandle(KeroMenu(mi + 1), a->menus[mi].gen, uint32_t(slot) + 1);
            m.action(it.label, it.desc, [a, h, live] {
                AItem* q = live() ? itemOf(*a, h) : nullptr;
                if (!q) return;
                ui::textInput(q->prompt.empty() ? q->label : q->prompt, q->text, [a, h](const std::string& v) {
                    AItem* r = a->state == State::Active ? itemOf(*a, h) : nullptr;
                    if (!r) return;
                    r->text = clip(v.c_str(), KASTCITY_MAX_TEXT);
                    noteChange(*a, *r);
                    markDirty(*a, int((h >> 25) - 1));
                    guarded(a, "text", [&] { if (r->onString) r->onString(r->user, r->text.c_str()); });
                });
            }).val([p] { return p->text.empty() ? i18n::tr("(empty)") : p->text; });
            break;
        }
        case Kind::Header:  // a heading, or a plain line when the label is empty
            m.info(it.label.empty() ? std::string("--------") : "---- " + it.label + " ----", it.desc, [] { return std::string(); });
            break;
        case Kind::Info:
            m.info(it.label, it.desc, [a, p, live] {
                char buf[KASTCITY_MAX_TEXT + 1] = {};
                if (!p->onText || !live()) return std::string();
                guarded(a, "info", [&] { p->onText(p->user, buf, KASTCITY_MAX_TEXT); });
                buf[KASTCITY_MAX_TEXT] = 0;
                return clip(buf, KASTCITY_MAX_TEXT);
            });
            break;
        }
        if (it.badge == KASTCITY_BADGE_EXP) m.exp();
        else if (it.badge == KASTCITY_BADGE_NA) m.na();
    }
}

KeroItem addItem(void* ctx, KeroMenu menu, Kind kind, const char* label, const char* desc, AItem** out) {
    Addon* a = byContext(ctx);
    AMenu* m = a ? menuOf(*a, menu) : nullptr;
    if (!m || !label || m->items.size() >= kMaxSlots) return 0;  // label may be empty (a separator)
    if (m->live >= g_cfg.maxItems) {
        limitReached(*a, "items per page");
        return 0;
    }
    m->items.push_back(std::make_unique<AItem>());
    ++m->live;
    AItem& it = *m->items.back();
    it.kind = kind;
    it.label = clip(label, KASTCITY_MAX_LABEL);
    it.desc = clip(desc, KASTCITY_MAX_DESCRIPTION);
    *out = &it;
    markDirty(*a, int(menu - 1));
    return makeHandle(menu, m->gen, uint32_t(m->items.size()));
}

// ---- the API table ---------------------------------------------------------------------------------------
int32_t KASTCITY_CALL api_register_tick(void* ctx, KeroTickFn fn, void* user) {
    Addon* a = byContext(ctx);
    if (!a) return KASTCITY_NOT_ACTIVE;
    a->tick = fn;
    a->tickUser = user;
    return KASTCITY_OK;
}

int32_t KASTCITY_CALL api_unregister_addon(void* ctx) {
    Addon* a = byContext(ctx);
    if (!a) return KASTCITY_NOT_ACTIVE;
    retire(*a, State::Gone);
    util::log("addon %s: unregistered", a->info.id);
    return KASTCITY_OK;
}

int32_t KASTCITY_CALL api_post_job(void* ctx, const char* label, KeroJobFn fn, void* user) {
    Addon* a = byContext(ctx);
    if (!a) return KASTCITY_NOT_ACTIVE;
    if (!fn) return KASTCITY_BAD_ARG;
    // Addons together leave 8 of the worker's 32 places to KastCity, so a busy addon never makes a spawn say "Busy".
    if (a->pendingJobs >= g_cfg.jobCap || jobs::queued() >= 24) return KASTCITY_QUEUE_FULL;
    ++a->pendingJobs;
    const std::string name = clip(label, 40);
    const bool queued = jobs::post(name.empty() ? a->info.name : name.c_str(), [a, fn, user] {
        --a->pendingJobs;
        if (a->state != State::Active) return;
        guarded(a, "job", [&] {
            g_jobAddon = a;  // the spawn calls are allowed from here on (guarded puts the old value back after)
#ifdef _WIN32
            g_jobFiber = GetCurrentFiber();
#endif
            fn(user);
        });
    });
    if (!queued) --a->pendingJobs;
    return queued ? KASTCITY_OK : KASTCITY_QUEUE_FULL;
}

KeroMenu KASTCITY_CALL api_menu_create(void* ctx, const char* title) {
    Addon* a = byContext(ctx);
    if (!a || !title) return 0;
    if (a->menus.size() >= size_t(g_cfg.maxPages)) {
        limitReached(*a, "pages");
        return 0;
    }
    const int mi = int(a->menus.size());
    a->menus.emplace_back();
    a->menus.back().title = clip(title, KASTCITY_MAX_LABEL);
    a->menus.back().ui = ui::create(a->menus.back().title.c_str());
    ui::get(a->menus.back().ui).rebuild = [a, mi](ui::Menu& m) { rebuild(a, mi, m); };
    ui::get(a->menus.back().ui).remember = false;  // an addon keeps its own values (Save Addon Values)
    return KeroMenu(mi + 1);
}

int32_t KASTCITY_CALL api_menu_set_visible(void* ctx, KeroMenu menu, int32_t visible) {
    Addon* a = byContext(ctx);
    AMenu* m = a ? menuOf(*a, menu) : nullptr;
    if (!m) return KASTCITY_BAD_HANDLE;
    m->visible = visible != 0;
    for (size_t i = 0; i < a->menus.size(); ++i) markDirty(*a, int(i));
    return KASTCITY_OK;
}

KeroItem KASTCITY_CALL api_add_action(void* ctx, KeroMenu menu, const char* label, const char* desc, KeroActionFn fn, void* user) {
    AItem* it;
    const KeroItem h = addItem(ctx, menu, Kind::Action, label, desc, &it);
    if (h) { it->onAction = fn; it->user = user; }
    return h;
}

KeroItem KASTCITY_CALL api_add_toggle(void* ctx, KeroMenu menu, const char* label, const char* desc, int32_t initial,
                                      KeroToggleFn fn, void* user) {
    AItem* it;
    const KeroItem h = addItem(ctx, menu, Kind::Toggle, label, desc, &it);
    if (h) { it->b = initial != 0; it->onToggle = fn; it->user = user; }
    return h;
}

KeroItem KASTCITY_CALL api_add_int(void* ctx, KeroMenu menu, const char* label, const char* desc, int32_t initial, int32_t mn,
                                   int32_t mx, int32_t step, const char* fmt, KeroIntFn fn, void* user) {
    if (mn > mx) return 0;
    AItem* it;
    const KeroItem h = addItem(ctx, menu, Kind::Int, label, desc, &it);
    if (!h) return 0;
    it->imin = mn; it->imax = mx; it->istep = step > 0 ? step : 1;
    it->i = std::min(std::max(initial, mn), mx);
    it->fmt = safeFmt(fmt, "di", "%d");
    it->onInt = fn; it->user = user;
    return h;
}

KeroItem KASTCITY_CALL api_add_float(void* ctx, KeroMenu menu, const char* label, const char* desc, float initial, float mn,
                                     float mx, float step, const char* fmt, KeroFloatFn fn, void* user) {
    if (!(mn <= mx)) return 0;
    AItem* it;
    const KeroItem h = addItem(ctx, menu, Kind::Float, label, desc, &it);
    if (!h) return 0;
    it->fmin = mn; it->fmax = mx; it->fstep = step > 0 ? step : 0.1f;
    it->f = std::min(std::max(initial, mn), mx);
    it->fmt = safeFmt(fmt, "fFgGeE", "%.2f");
    it->onFloat = fn; it->user = user;
    return h;
}

KeroItem KASTCITY_CALL api_add_list(void* ctx, KeroMenu menu, const char* label, const char* desc, const char* const* options,
                                    uint32_t count, int32_t initial, KeroIntFn fn, void* user) {
    if (!options || !count || count > uint32_t(KASTCITY_MAX_OPTIONS)) return 0;
    AItem* it;
    const KeroItem h = addItem(ctx, menu, Kind::List, label, desc, &it);
    if (!h) return 0;
    for (uint32_t k = 0; k < count; ++k) it->opts.push_back(clip(options[k], KASTCITY_MAX_OPTION));
    it->i = std::min(std::max(initial, 0), int(count) - 1);
    it->onInt = fn; it->user = user;
    return h;
}

KeroItem KASTCITY_CALL api_add_link(void* ctx, KeroMenu menu, const char* label, const char* desc, KeroMenu target) {
    Addon* a = byContext(ctx);
    if (!a || !menuOf(*a, target)) return 0;
    AItem* it;
    const KeroItem h = addItem(ctx, menu, Kind::Link, label, desc, &it);
    if (h) it->target = target;
    return h;
}

KeroItem KASTCITY_CALL api_add_text_input(void* ctx, KeroMenu menu, const char* label, const char* desc, const char* prompt,
                                          const char* initial, KeroStringFn fn, void* user) {
    AItem* it;
    const KeroItem h = addItem(ctx, menu, Kind::Text, label, desc, &it);
    if (!h) return 0;
    it->prompt = clip(prompt, KASTCITY_MAX_LABEL);
    it->text = clip(initial, KASTCITY_MAX_TEXT);
    it->onString = fn; it->user = user;
    return h;
}

int32_t KASTCITY_CALL api_item_set_text(void* ctx, KeroItem h, const char* text) {
    Addon* a = byContext(ctx);
    int mi;
    AItem* it = a && text ? itemOf(*a, h, &mi) : nullptr;
    if (!it || it->kind != Kind::Text) return KASTCITY_BAD_HANDLE;
    it->text = clip(text, KASTCITY_MAX_TEXT);
    noteChange(*a, *it);
    markDirty(*a, mi);
    return KASTCITY_OK;
}

// Keep this item's value between sessions (see the header). The saved value, if any, replaces the one it was created with
// and is handed to the addon's callback on the next tick.
int32_t KASTCITY_CALL api_item_set_saved(void* ctx, KeroItem h, int32_t saved) {
    Addon* a = byContext(ctx);
    int mi;
    AItem* it = a ? itemOf(*a, h, &mi) : nullptr;
    if (!it || it->kind == Kind::Action || it->kind == Kind::Link || it->kind == Kind::Info || it->kind == Kind::Header) return KASTCITY_BAD_HANDLE;
    if (!saved || !g_cfg.saveValues) {
        it->saved = false;
        return KASTCITY_OK;
    }
    std::string key = a->menus[mi].title + "/" + it->label;
    for (char& c : key)
        if (c == '=' || c == '\n' || c == '\r') c = '_';
    if (key[0] == '#' || key[0] == ';' || key[0] == '[') key[0] = '_';
    it->saved = true;
    it->saveKey = key;
    if (!a->valuesLoaded) {
        a->valuesLoaded = true;
        a->values.load(addonDirW(*a) + L"values.ini");
    }
    for (const auto& kv : a->values.kv) {
        if (kv.first != key) continue;
        const std::string before = valueText(*it);
        if (applyValue(*it, kv.second) && valueText(*it) != before) {
            a->restore.push_back(h);
            markDirty(*a, mi);
        }
        break;
    }
    return KASTCITY_OK;
}

KeroItem KASTCITY_CALL api_add_header(void* ctx, KeroMenu menu, const char* label) {
    AItem* it;
    return addItem(ctx, menu, Kind::Header, label ? label : "", "", &it);
}

KeroItem KASTCITY_CALL api_add_info(void* ctx, KeroMenu menu, const char* label, const char* desc, KeroTextFn fn, void* user) {
    AItem* it;
    const KeroItem h = addItem(ctx, menu, Kind::Info, label, desc, &it);
    if (h) { it->onText = fn; it->user = user; }
    return h;
}

int32_t KASTCITY_CALL api_item_set_label(void* ctx, KeroItem h, const char* label) {
    Addon* a = byContext(ctx);
    int mi;
    AItem* it = a && label ? itemOf(*a, h, &mi) : nullptr;
    if (!it) return KASTCITY_BAD_HANDLE;
    it->label = clip(label, KASTCITY_MAX_LABEL);
    markDirty(*a, mi);
    return KASTCITY_OK;
}

int32_t KASTCITY_CALL api_item_set_badge(void* ctx, KeroItem h, int32_t badge) {
    Addon* a = byContext(ctx);
    int mi;
    AItem* it = a ? itemOf(*a, h, &mi) : nullptr;
    if (!it || badge < KASTCITY_BADGE_NONE || badge > KASTCITY_BADGE_NA) return KASTCITY_BAD_HANDLE;
    it->badge = badge;
    markDirty(*a, mi);
    return KASTCITY_OK;
}

int32_t KASTCITY_CALL api_item_set_toggle(void* ctx, KeroItem h, int32_t v) {
    Addon* a = byContext(ctx);
    AItem* it = a ? itemOf(*a, h) : nullptr;
    if (!it || it->kind != Kind::Toggle) return KASTCITY_BAD_HANDLE;
    it->b = v != 0;
    noteChange(*a, *it);
    return KASTCITY_OK;
}

int32_t KASTCITY_CALL api_item_set_int(void* ctx, KeroItem h, int32_t v) {
    Addon* a = byContext(ctx);
    AItem* it = a ? itemOf(*a, h) : nullptr;
    if (!it || it->kind != Kind::Int) return KASTCITY_BAD_HANDLE;
    it->i = std::min(std::max(v, it->imin), it->imax);
    noteChange(*a, *it);
    return KASTCITY_OK;
}

int32_t KASTCITY_CALL api_item_set_float(void* ctx, KeroItem h, float v) {
    Addon* a = byContext(ctx);
    AItem* it = a ? itemOf(*a, h) : nullptr;
    if (!it || it->kind != Kind::Float) return KASTCITY_BAD_HANDLE;
    it->f = std::min(std::max(v, it->fmin), it->fmax);
    noteChange(*a, *it);
    return KASTCITY_OK;
}

int32_t KASTCITY_CALL api_item_set_list(void* ctx, KeroItem h, int32_t index) {
    Addon* a = byContext(ctx);
    AItem* it = a ? itemOf(*a, h) : nullptr;
    if (!it || it->kind != Kind::List) return KASTCITY_BAD_HANDLE;
    it->i = std::min(std::max(index, 0), int(it->opts.size()) - 1);
    noteChange(*a, *it);
    return KASTCITY_OK;
}

int32_t KASTCITY_CALL api_item_remove(void* ctx, KeroItem h) {
    Addon* a = byContext(ctx);
    int mi;
    AItem* it = a ? itemOf(*a, h, &mi) : nullptr;
    if (!it) return KASTCITY_BAD_HANDLE;
    it->removed = true;
    --a->menus[size_t(mi)].live;
    markDirty(*a, mi);
    return KASTCITY_OK;
}

int32_t KASTCITY_CALL api_item_set_visible(void* ctx, KeroItem h, int32_t visible) {
    Addon* a = byContext(ctx);
    int mi;
    AItem* it = a ? itemOf(*a, h, &mi) : nullptr;
    if (!it) return KASTCITY_BAD_HANDLE;
    it->hidden = visible == 0;
    markDirty(*a, mi);
    return KASTCITY_OK;
}

int32_t KASTCITY_CALL api_item_set_description(void* ctx, KeroItem h, const char* text) {
    Addon* a = byContext(ctx);
    int mi;
    AItem* it = a && text ? itemOf(*a, h, &mi) : nullptr;
    if (!it) return KASTCITY_BAD_HANDLE;
    it->desc = clip(text, KASTCITY_MAX_DESCRIPTION);
    markDirty(*a, mi);
    return KASTCITY_OK;
}

// Removes every item of a page at once (the handles of the old items stop working). The items are freed at the end of the frame.
int32_t KASTCITY_CALL api_menu_clear(void* ctx, KeroMenu menu) {
    Addon* a = byContext(ctx);
    AMenu* m = a ? menuOf(*a, menu) : nullptr;
    if (!m) return KASTCITY_BAD_HANDLE;
    for (auto& it : m->items) m->graveyard.push_back(std::move(it));
    m->items.clear();
    m->live = 0;
    ++m->gen;
    markDirty(*a, int(menu - 1));
    return KASTCITY_OK;
}

// <mods>\KastCity\addons\<id>\ (made if missing), UTF-8, with the closing backslash.
int32_t KASTCITY_CALL api_get_data_dir(void* ctx, char* out, uint32_t capacity) {
    Addon* a = byContext(ctx);
    if (!a) return KASTCITY_NOT_ACTIVE;
    if (!out || !capacity) return KASTCITY_BAD_ARG;
    std::wstring dir = util::dataDir() + L"addons\\";
    CreateDirectoryW(dir.c_str(), nullptr);
    for (const char* c = a->info.id; *c; ++c) dir += wchar_t(*c);  // ids are plain ASCII (validId)
    dir += L"\\";
    CreateDirectoryW(dir.c_str(), nullptr);
    const std::string path = util::toUtf8(dir);
    if (path.size() + 1 > capacity) {
        out[0] = 0;
        return KASTCITY_LIMIT;
    }
    memcpy(out, path.c_str(), path.size() + 1);
    return KASTCITY_OK;
}

bool plainText(const char* s, size_t max) {
    if (!s || !*s || strlen(s) > max) return false;
    for (const unsigned char* c = reinterpret_cast<const unsigned char*>(s); *c; ++c)
        if (*c < 32 || *c == '|' || *c == 127) return false;
    return true;
}

int32_t KASTCITY_CALL api_add_data(void* ctx, int32_t kind, const char* category, const char* name, uint64_t key) {
    Addon* a = byContext(ctx);
    if (!a) return KASTCITY_NOT_ACTIVE;
    if (kind < 0 || kind > 2 || !plainText(name, 64) || (category && *category && !plainText(category, 48))) return KASTCITY_BAD_ARG;
    auto& v = a->data[kind];
    if (int(v.size()) >= g_cfg.maxData) {
        limitReached(*a, "vehicles, peds or scenarios added");
        return KASTCITY_LIMIT;
    }
    std::string line;
    if (kind == 2) line = util::fmt("%s|0x%X", name, unsigned(key ? key : util::joaat(name)));
    else line = util::fmt("%s|%s|0x%016llX", category && *category ? category : "Other", name, (unsigned long long)(key ? key : util::modelKey(name)));
    v.push_back(line);
    a->feeds = true;
    g_dataDirty = true;
    return KASTCITY_OK;
}

int32_t KASTCITY_CALL api_add_location(void* ctx, const char* name, float x, float y, float z, const char* region, const char* district, const char* category) {
    Addon* a = byContext(ctx);
    if (!a) return KASTCITY_NOT_ACTIVE;
    auto optional = [](const char* s) { return !s || !*s || plainText(s, 48); };
    if (!plainText(name, 64) || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) || !optional(region) || !optional(district) || !optional(category)) return KASTCITY_BAD_ARG;
    if (int(a->data[3].size()) >= g_cfg.maxData) {
        limitReached(*a, "locations added");
        return KASTCITY_LIMIT;
    }
    a->data[3].push_back(util::fmt("%d|%.2f|%.2f|%.2f|%s|%s|%s||%s|", a->nextLoc++, x, y, z, region ? region : "", district ? district : "", category ? category : "", name));
    a->feeds = true;
    g_dataDirty = true;
    return KASTCITY_OK;
}

uint32_t KASTCITY_CALL api_get_state(void* ctx) {
    if (!byContext(ctx)) return 0;
    return (ui::isOpen() ? KASTCITY_STATE_MENU_OPEN : 0) | (ui::settings.cleanMode ? KASTCITY_STATE_CLEAN_MODE : 0) |
           (ui::captureState() == 1 ? KASTCITY_STATE_HIDDEN_FROM_CAPTURE : 0);
}

void KASTCITY_CALL api_notify(void* ctx, const char* text) {
    Addon* a = byContext(ctx);
    if (!a || !text) return;
    const double now = util::now();
    if (now - a->notifyAt < g_cfg.notifyMs / 1000.0) return;  // a message at most every notifyMs per addon
    a->notifyAt = now;
    util::notify("%s", clip(text, 120).c_str());
}

void KASTCITY_CALL api_log(void* ctx, int32_t level, const char* text) {
    Addon* a = byContext(ctx);
    static const char* const tag[] = {"", " warning", " error"};
    if (!a || !text) return;
    const double now = util::now();
    if (now - a->logWindow >= 10.0) {  // at most logLines lines per 10 s per addon
        if (a->logDropped) util::log("addon %s: %d log lines dropped", a->info.id, a->logDropped);
        a->logWindow = now;
        a->logCount = a->logDropped = 0;
    }
    if (a->logCount >= g_cfg.logLines) { ++a->logDropped; return; }
    ++a->logCount;
    util::log("addon %s%s: %s", a->info.id, tag[std::min(std::max(level, 0), 2)], clip(text, 400).c_str());
}

int32_t KASTCITY_CALL api_subscribe(void* ctx, uint32_t type, KeroEventFn fn, void* user) {
    Addon* a = byContext(ctx);
    if (!a || !fn || type < KASTCITY_EVENT_MENU_OPENED || type > KASTCITY_EVENT_CLEAN_MODE_CHANGED) return 0;
    if (a->subs.size() >= size_t(g_cfg.maxSubs)) {
        limitReached(*a, "event subscriptions");
        return 0;
    }
    a->subs.push_back({++a->nextSub, type, fn, user});
    return a->nextSub;
}

int32_t KASTCITY_CALL api_unsubscribe(void* ctx, int32_t handle) {
    Addon* a = byContext(ctx);
    if (!a) return KASTCITY_NOT_ACTIVE;
    for (size_t i = 0; i < a->subs.size(); ++i)
        if (a->subs[i].handle == handle) {
            a->subs.erase(a->subs.begin() + long(i));
            return KASTCITY_OK;
        }
    return KASTCITY_BAD_HANDLE;
}

// KastCity's own creation path (game::createVehicle / createPed / createObject, KastCity's slot first, then ViceHook's
// spawn*), done the way its own spawners do it: model checked and loaded, made, once more after 250 ms if the game
// refused, the model released, then a mission entity facing `heading`. #102 called the create alone: without the model
// requested first, a model not already in memory was left to the create's own wait (the Vehicle Spawner loads first
// for that reason, vehicles.cpp), a refused create wasn't retried, a ped faced its spawn heading only by chance, and the
// model was never released.
bool inOwnJob(const Addon* a) {
    if (!a || g_jobAddon != a) return false;
#ifdef _WIN32
    if (GetCurrentFiber() != g_jobFiber) return false;
#endif
    return true;
}
bool sane(float v, float lim) { return std::isfinite(v) && std::fabs(v) <= lim; }
const char* kindName(int kind) { return kind == KASTCITY_ENTITY_VEHICLE ? "vehicle" : kind == KASTCITY_ENTITY_PED ? "ped" : "object"; }
// What the game says the key is now. Some ped models are only known once they've been requested (peds.cpp checks
// after loading for that reason), so a -1 before loading is not the last word.
int gameKindOf(uint64_t key) {
    if (!key) return -1;
    if (game::modelIsVehicle(key)) return KASTCITY_ENTITY_VEHICLE;
    if (game::modelIsPed(key)) return KASTCITY_ENTITY_PED;
    return game::modelValid(key) ? KASTCITY_ENTITY_OBJECT : -1;
}
// KastCity's own lists first (a model they list and the game hasn't rejected), then the game.
int modelKindOf(uint64_t key) {
    if (!key) return -1;
    if (const models::Model* m = models::find(models::VEHICLES, key); m && m->state >= 0) return KASTCITY_ENTITY_VEHICLE;
    if (const models::Model* m = models::find(models::PEDS, key); m && m->state >= 0) return KASTCITY_ENTITY_PED;
    return gameKindOf(key);
}
// An addon's spawns still alive (what Max Spawned Entities counts): the gone ones dropped.
int aliveSpawns(Addon& a) {
    a.spawned.erase(std::remove_if(a.spawned.begin(), a.spawned.end(), [](const Entity& e) { return !game::exists(e); }), a.spawned.end());
    return int(a.spawned.size());
}

int32_t spawn(void* ctx, int kind, uint64_t key, float x, float y, float z, float heading, uint64_t out[2]) {
    if (out) out[0] = out[1] = 0;
    Addon* a = byContext(ctx);
    if (!a) return KASTCITY_NOT_ACTIVE;
    if (!inOwnJob(a)) return KASTCITY_NOT_IN_JOB;
    if (!out || !key || !sane(x, 1e5f) || !sane(y, 1e5f) || !sane(z, 1e5f) || !sane(heading, 1e4f)) return KASTCITY_BAD_ARG;
    const char* what = kindName(kind);
    auto wrongKind = [&](int is) {
        util::log("addon %s: spawn_%s 0x%016llX: %s", a->info.id, what, (unsigned long long)key,
                  is < 0 ? "not a model in this game build" : util::fmt("a %s model, not a %s", kindName(is), what).c_str());
        return KASTCITY_BAD_ARG;
    };
    const int known = modelKindOf(key);
    if (known >= 0 && known != kind) return wrongKind(known);  // another kind for sure: refused before anything loads
    if (int(a->spawned.size()) >= g_cfg.maxSpawns && aliveSpawns(*a) >= g_cfg.maxSpawns) {
        limitReached(*a, "spawned entities");
        return KASTCITY_LIMIT;
    }
    const Vector3 at = game::vec(x, y, z);
    if (!game::loadModel(key, 6000)) util::log("addon %s: spawn_%s 0x%016llX not loaded after 6 s, creating anyway", a->info.id, what, (unsigned long long)key);
    if (const int is = gameKindOf(key); is != kind) {  // what the game says once it's requested
        game::releaseModel(key);
        return wrongKind(is);
    }
    Entity e;
    auto make = [&] {
        Vehicle v;
        Ped p;
        Object o;
        const bool ok = kind == KASTCITY_ENTITY_VEHICLE ? game::createVehicle(key, at, heading, &v)
                        : kind == KASTCITY_ENTITY_PED   ? game::createPed(key, at, heading, &p)
                                                        : game::createObject(key, at, &o);
        e = kind == KASTCITY_ENTITY_VEHICLE ? Entity(v) : kind == KASTCITY_ENTITY_PED ? Entity(p) : Entity(o);
        return ok && game::exists(e);
    };
    bool ok = make();
    if (!ok) {
        WAIT(250);
        game::loadModel(key, 2000);
        ok = make();
    }
    game::releaseModel(key);
    if (!ok) {
        util::log("addon %s: spawn_%s 0x%016llX failed (the game didn't make it)", a->info.id, what, (unsigned long long)key);
        return KASTCITY_ERROR;
    }
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);  // the addon's to keep or delete: the game doesn't despawn it
    if (kind != KASTCITY_ENTITY_VEHICLE) ENTITY::SET_ENTITY_HEADING(e, heading);  // the vehicle create takes it; peds and objects keep theirs
    // The event about it goes to every other addon, not this one (it has the handle; no loop of spawns answering spawns).
    for (Pending& p : g_pending)
        if (p.type == KASTCITY_EVENT_ENTITY_SPAWNED && p.data.size() == sizeof(KeroEntitySpawnedV1)) {
            const KeroEntitySpawnedV1* d = reinterpret_cast<const KeroEntitySpawnedV1*>(p.data.data());
            if (d->entity[0] == e.a && d->entity[1] == e.b) p.except = a;
        }
    a->spawned.push_back(e);  // counted while it exists, even if the addon is switched off meanwhile
    out[0] = e.a;
    out[1] = e.b;
    return KASTCITY_OK;
}

int32_t KASTCITY_CALL api_spawn_vehicle(void* ctx, uint64_t key, float x, float y, float z, float heading, uint64_t out[2]) {
    return spawn(ctx, KASTCITY_ENTITY_VEHICLE, key, x, y, z, heading, out);
}
int32_t KASTCITY_CALL api_spawn_ped(void* ctx, uint64_t key, float x, float y, float z, float heading, uint64_t out[2]) {
    return spawn(ctx, KASTCITY_ENTITY_PED, key, x, y, z, heading, out);
}
int32_t KASTCITY_CALL api_spawn_object(void* ctx, uint64_t key, float x, float y, float z, float heading, uint64_t out[2]) {
    return spawn(ctx, KASTCITY_ENTITY_OBJECT, key, x, y, z, heading, out);
}

// Only what this addon's spawn calls made: an addon can't delete the player, story peds or KastCity's own spawns this way.
int32_t KASTCITY_CALL api_delete_spawned(void* ctx, const uint64_t h[2]) {
    Addon* a = byContext(ctx);
    if (!a) return KASTCITY_NOT_ACTIVE;
    if (!h || (!h[0] && !h[1])) return KASTCITY_BAD_ARG;
    Entity e;
    e.a = h[0];
    e.b = h[1];
    const auto it = std::find(a->spawned.begin(), a->spawned.end(), e);
    if (it == a->spawned.end()) return KASTCITY_BAD_HANDLE;
    if (!game::exists(e) || game::deleteEntity(e)) {
        a->spawned.erase(std::find(a->spawned.begin(), a->spawned.end(), Entity{h[0], h[1]}));
        return KASTCITY_OK;
    }
    return KASTCITY_ERROR;
}

// The key KastCity's lists have for the name (a 0xKEY column wins), else the name hashed as the game hashes model names.
uint64_t KASTCITY_CALL api_model_key(void* ctx, const char* name) {
    if (!byContext(ctx) || !name) return 0;
    const std::string n = util::trim(clip(name, 64));
    if (n.empty() || strlen(name) > 64) return 0;
    for (models::Kind k : {models::VEHICLES, models::PEDS})
        for (const models::Model& m : models::list(k))
            if (m.name.size() == n.size() && util::lower(m.name) == util::lower(n)) return m.key;
    return util::modelKey(n);
}

int32_t KASTCITY_CALL api_model_kind(void* ctx, uint64_t key) {
    if (!byContext(ctx)) return -1;
    return modelKindOf(key);
}

int32_t KASTCITY_CALL api_get_player_position(void* ctx, float out[4]) {
    if (!byContext(ctx)) return KASTCITY_NOT_ACTIVE;
    if (!out) return KASTCITY_BAD_ARG;
    const Ped me = game::me();
    if (!game::exists(me)) {
        out[0] = out[1] = out[2] = out[3] = 0.f;
        return KASTCITY_ERROR;
    }
    const Vector3 p = game::coords(me);
    out[0] = p.x;
    out[1] = p.y;
    out[2] = p.z;
    out[3] = game::heading(me);
    return KASTCITY_OK;
}

void fillApi(Addon& a) {
    KastCityApiV1& t = a.api;
    t = KastCityApiV1{};
    t.size = sizeof(t);
    t.abi_major = KASTCITY_ADDON_ABI_MAJOR;
    t.abi_minor = KASTCITY_ADDON_ABI_MINOR;
    t.init_reason = KASTCITY_INIT_FIRST_START;
    t.kastcity_major = KASTCITY_VERSION_MAJOR;
    t.kastcity_minor = KASTCITY_VERSION_MINOR;
    t.kastcity_patch = KASTCITY_VERSION_PATCH;
    t.game_build = getGameVersion();
    t.kastcity_version = KASTCITY_VERSION_STRING;
    t.context = &a;
    t.register_tick = api_register_tick;
    t.unregister_addon = api_unregister_addon;
    t.post_job = api_post_job;
    t.menu_create = api_menu_create;
    t.menu_set_visible = api_menu_set_visible;
    t.add_action = api_add_action;
    t.add_toggle = api_add_toggle;
    t.add_int = api_add_int;
    t.add_float = api_add_float;
    t.add_list = api_add_list;
    t.add_link = api_add_link;
    t.add_info = api_add_info;
    t.item_set_label = api_item_set_label;
    t.item_set_badge = api_item_set_badge;
    t.item_set_toggle = api_item_set_toggle;
    t.item_set_int = api_item_set_int;
    t.item_set_float = api_item_set_float;
    t.item_set_list = api_item_set_list;
    t.item_remove = api_item_remove;
    t.notify = api_notify;
    t.log = api_log;
    t.subscribe = api_subscribe;
    t.unsubscribe = api_unsubscribe;
    t.menu_clear = api_menu_clear;
    t.item_set_visible = api_item_set_visible;
    t.item_set_description = api_item_set_description;
    t.get_data_dir = api_get_data_dir;
    t.get_state = api_get_state;
    t.add_data = api_add_data;
    t.add_location = api_add_location;
    t.add_header = api_add_header;
    t.add_text_input = api_add_text_input;
    t.item_set_text = api_item_set_text;
    t.item_set_saved = api_item_set_saved;
    t.spawn_vehicle = api_spawn_vehicle;
    t.spawn_ped = api_spawn_ped;
    t.spawn_object = api_spawn_object;
    t.delete_spawned = api_delete_spawned;
    t.model_key = api_model_key;
    t.model_kind = api_model_kind;
    t.get_player_position = api_get_player_position;
}

bool lowerLess(const std::string& x, const std::string& y) {
    return std::lexicographical_compare(x.begin(), x.end(), y.begin(), y.end(),
                                        [](char p, char q) { return tolower(static_cast<unsigned char>(p)) < tolower(static_cast<unsigned char>(q)); });
}

// The addons to list: alphabetical, the ones that are not running last.
std::vector<Addon*> listed() {
    std::vector<Addon*> list;
    for (auto& a : g_addons)
        if (a->state != State::Replaced) list.push_back(a.get());
    std::sort(list.begin(), list.end(), [](Addon* x, Addon* y) {
        if ((x->state == State::Active) != (y->state == State::Active)) return x->state == State::Active;
        return lowerLess(x->info.name, y->info.name);
    });
    return list;
}

const char* stateText(const Addon& a) {
    switch (a.state) {
    case State::Active: return "Active";
    case State::Disabled: return "Off";
    case State::Faulted: return "Faulted";
    case State::Rejected: return "Failed";
    default: return "Gone";
    }
}

// An addon record whose module could still be loaded (everything but Gone and Replaced).
bool notRunningButKnown(const Addon& a) { return a.state != State::Gone && a.state != State::Replaced; }

// ---- starting and stopping one addon -------------------------------------------------------------------------
bool activate(Addon& a, uint32_t reason) {
    a.state = State::Active;
    a.api.init_reason = reason;
    int32_t r = KASTCITY_ERROR;
    const bool ok = guarded(&a, "init", [&] { r = a.mod.init(&a.api); });
    if (!ok || r != KASTCITY_OK) {
        if (ok) a.lastError = util::fmt("init returned %d", int(r));
        if (a.state == State::Active) retire(a, State::Rejected);
        util::log("addon %s: kastcity_addon_init %s, so it is switched off", a.info.id, ok ? util::fmt("returned %d", int(r)).c_str() : "faulted");
        return false;
    }
    util::log("addon %s %s (%s): loaded, %d page(s)", a.info.id, a.info.version, a.mod.file.c_str(), int(a.menus.size()));
    g_pageDirty = true;
    if (!a.feeds && hasDataFiles(a)) a.feeds = true;
    if (a.feeds) g_dataDirty = true;  // its lists are read now; an addon without any doesn't restart the model checks
    return true;
}

void deactivate(Addon& a) {
    if (a.mod.shutdown) guarded(&a, "shutdown", [&] { a.mod.shutdown(); });
    retire(a, State::Disabled);
    util::log("addon %s: switched off", a.info.id);
}

// Switched on again: a fresh record runs init again, so pages from the earlier run can never come back.
void reactivate(Addon& old) {
    auto n = std::make_unique<Addon>(old.mod, old.info);
    fillApi(*n);
    n->spawned = std::move(old.spawned);  // its spawns still alive keep counting (and can still be deleted) after a restart
    Addon* p = n.get();
    g_addons.push_back(std::move(n));
    old.state = State::Replaced;
    g_pageDirty = true;
    activate(*p, KASTCITY_INIT_REENABLED);
}

void setOn(Addon& a, bool on) {
    a.on = on;
    const auto it = std::find(g_cfg.off.begin(), g_cfg.off.end(), a.info.id);
    if (on && it != g_cfg.off.end()) g_cfg.off.erase(it);
    if (!on && it == g_cfg.off.end()) g_cfg.off.push_back(a.info.id);
    if (!on && a.state == State::Active) deactivate(a);
    else if (on && (a.state == State::Disabled || a.state == State::Faulted || a.state == State::Rejected) && g_cfg.enabled) reactivate(a);
    settingsm::save();
}

void setMaster() {
    for (size_t i = 0; i < g_addons.size(); ++i) {
        Addon& a = *g_addons[i];
        if (!g_cfg.enabled && a.state == State::Active) deactivate(a);
        else if (g_cfg.enabled && a.state == State::Disabled && a.on) reactivate(a);
    }
    settingsm::save();
    g_pageDirty = true;
}

// ---- the pages -----------------------------------------------------------------------------------------------
int g_settingsId = -1, g_limitsId = -1;

// the main menu shows Addons only while there's an addon (known()), so it fits on one screen for everyone else.
void rebuildPage(ui::Menu& m) {
    const std::vector<Addon*> list = listed();
    if (list.empty()) {
        m.info("No addons loaded", "Plugins that use KastCity's addon API show up here a minute or two after the "
               "game starts. Rescan Addons looks again.");
        return;
    }
    for (Addon* a : list) {
        if (a->state != State::Active || a->menus.empty() || !a->menus[0].visible) {
            m.info(a->info.name, a->state == State::Active ? "This addon has no pages to show."
                                                           : "This addon is not running: Settings > Advanced > Addon Settings switches it on and says why.")
                .val([a] { return a->state == State::Active ? std::string(a->info.version) : i18n::tr(a->state == State::Disabled ? "off" : a->state == State::Faulted ? "faulted" : a->state == State::Rejected ? "failed" : "gone"); });
            continue;
        }
        m.link(a->info.name, a->menus[0].ui, util::fmt("%s %s (%s)", a->info.name, a->info.version, a->info.id))
            .val([a] { return std::string(a->info.version); });
    }
}

void rebuildLimits(ui::Menu& m) {
    auto save = [] { settingsm::save(); };
    m.integer("Max Pending Jobs", &g_cfg.jobCap, 1, 16, 1, "%d", "Jobs one addon may have waiting for the worker. Above that it is told the queue is full.", save);
    m.integer("Max Items Per Page", &g_cfg.maxItems, 8, 512, 8, "%d", "Items one addon page shows at once. Removed items don't count.", save);
    m.integer("Max Pages Per Addon", &g_cfg.maxPages, 1, 64, 1, "%d", "Pages (menus) one addon may create.", save);
    m.integer("Max Event Subscriptions", &g_cfg.maxSubs, 1, 128, 1, "%d", "Events one addon may subscribe to at once.", save);
    m.integer("Max Queued Events", &g_cfg.maxEvents, 16, 512, 16, "%d", "Events waiting to be delivered on the next frame; more are dropped.", save);
    m.integer("Notification Interval", &g_cfg.notifyMs, 0, 5000, 50, "%d ms", "The least time between two notifications of one addon (0: no limit).", save);
    m.integer("Max Data Entries", &g_cfg.maxData, 100, 10000, 100, "%d", "Vehicles, peds and scenarios one addon may add, each.", save);
    m.integer("Max Spawned Entities", &g_cfg.maxSpawns, 1, 512, 1, "%d", "How many vehicles, peds and objects one "
                                                                         "addon can have spawned at once. Past this, "
                                                                         "its spawns are refused.", save);
    m.integer("Log Lines Per 10 s", &g_cfg.logLines, 5, 500, 5, "%d", "How many log lines one addon may write in 10 seconds.", save);
}

void rebuildSettings(ui::Menu& m) {
    m.toggle("Addons Enabled", &g_cfg.enabled, "Master switch. Off: every addon is stopped and none is started.", [] { setMaster(); });
    m.toggle("Save Addon Values", &g_cfg.saveValues, "Keep the values an addon saves and give them back next time. "
                                                     "Off: it starts from its own defaults.", [] { settingsm::save(); });
    m.action("Rescan Addons", "Look for new addons now. KastCity also checks on its own after the game starts, then "
                              "every 2 minutes.", [] {
        const size_t before = g_addons.size();
        instance::rescan();
        util::notify("Rescan done: %d new addon(s)", int(g_addons.size() - before));
    });
    m.link("Limits", g_limitsId, "How much one addon may use: items, pages, jobs, events, messages.");
    m.integer("Fault Limit", &g_cfg.faultLimit, 1, 10, 1, "%d", "Faults (crashes) inside the window that switch an addon off.", [] { settingsm::save(); });
    m.integer("Fault Window", &g_cfg.faultWindow, 5, 120, 5, "%d s", "How many seconds the faults are counted over.", [] { settingsm::save(); });
    m.integer("Slow Callback Warning", &g_cfg.slowMs, 0, 50, 1, "%d ms", "Log an addon call that takes longer than this (0 is off). It is never stopped.", [] { settingsm::save(); });
    for (Addon* a : listed()) {
        m.toggle(a->info.name, &a->on, util::fmt("%s %s (%s)", a->info.version, a->info.id, a->mod.file.c_str()), [a] { setOn(*a, a->on); });
        m.info("    Status", "", [a] { return i18n::tr(stateText(*a)); });
        if (!a->lastError.empty()) m.info("    Last error", "The latest fault of this addon.", [a] { return a->lastError; });
    }
}
}  // namespace

int settingsMenu() { return g_settingsId; }
int known() { return int(listed().size()); }

int buildMenu() {
    g_pageId = ui::create("Addons", "addons");
    g_settingsId = ui::create("Addon Settings", "addon_settings");
    g_limitsId = ui::create("Addon Limits", "addon_limits");
    ui::get(g_pageId).remember = false;      // each addon's switch is saved by the addon code (settings.ini)
    ui::get(g_settingsId).remember = false;  // saved in settings.ini by the addon code itself
    ui::get(g_limitsId).remember = false;
    ui::get(g_pageId).rebuild = rebuildPage;
    ui::get(g_settingsId).rebuild = rebuildSettings;
    ui::get(g_limitsId).rebuild = rebuildLimits;
    return g_pageId;
}

void readSettings(const util::Ini& ini) {
    g_cfg.enabled = ini.geti("addons_enabled", 1) != 0;
    g_cfg.jobCap = std::min(16, std::max(1, ini.geti("addon_job_cap", 8)));
    g_cfg.faultLimit = std::min(10, std::max(1, ini.geti("addon_fault_limit", 3)));
    g_cfg.faultWindow = std::min(120, std::max(5, ini.geti("addon_fault_window", 30)));
    g_cfg.slowMs = std::min(50, std::max(0, ini.geti("addon_slow_ms", 5)));
    g_cfg.maxItems = std::min(512, std::max(8, ini.geti("addon_max_items", 128)));
    g_cfg.maxPages = std::min(64, std::max(1, ini.geti("addon_max_pages", 32)));
    g_cfg.maxSubs = std::min(128, std::max(1, ini.geti("addon_max_subscriptions", 32)));
    g_cfg.maxEvents = std::min(512, std::max(16, ini.geti("addon_max_events", 64)));
    g_cfg.notifyMs = std::min(5000, std::max(0, ini.geti("addon_notify_ms", 400)));
    g_cfg.logLines = std::min(500, std::max(5, ini.geti("addon_log_lines", 40)));
    g_cfg.maxData = std::min(10000, std::max(100, ini.geti("addon_max_data", 2000)));
    g_cfg.maxSpawns = std::min(512, std::max(1, ini.geti("addon_max_spawns", 64)));
    g_cfg.saveValues = ini.geti("addon_save_values", 1) != 0;
    g_cfg.off.clear();
    const std::string list = ini.get("addon_disabled", "");
    for (size_t i = 0; i < list.size();) {
        size_t j = list.find(',', i);
        if (j == std::string::npos) j = list.size();
        const std::string id = util::trim(list.substr(i, j - i));
        if (!id.empty()) g_cfg.off.push_back(id);
        i = j + 1;
    }
}

void writeSettings(util::Ini& ini) {
    ini.seti("addons_enabled", g_cfg.enabled);
    ini.seti("addon_job_cap", g_cfg.jobCap);
    ini.seti("addon_fault_limit", g_cfg.faultLimit);
    ini.seti("addon_fault_window", g_cfg.faultWindow);
    ini.seti("addon_slow_ms", g_cfg.slowMs);
    ini.seti("addon_max_items", g_cfg.maxItems);
    ini.seti("addon_max_pages", g_cfg.maxPages);
    ini.seti("addon_max_subscriptions", g_cfg.maxSubs);
    ini.seti("addon_max_events", g_cfg.maxEvents);
    ini.seti("addon_notify_ms", g_cfg.notifyMs);
    ini.seti("addon_log_lines", g_cfg.logLines);
    ini.seti("addon_max_data", g_cfg.maxData);
    ini.seti("addon_max_spawns", g_cfg.maxSpawns);
    ini.seti("addon_save_values", g_cfg.saveValues ? 1 : 0);
    std::string list;
    for (const std::string& id : g_cfg.off) list += (list.empty() ? "" : ",") + id;
    ini.set("addon_disabled", list);
}

bool load(const Module& mod) {
    if (g_unloaded) return false;  // Unload KastCity: nothing new starts
    KastCityAddonInfoV1 info{};
    info.size = sizeof(info);
    int32_t r = KASTCITY_ERROR;
    guarded(nullptr, "info", [&] { r = mod.info ? mod.info(&info) : KASTCITY_ERROR; });
    info.id[KASTCITY_MAX_ID] = 0;
    info.name[KASTCITY_MAX_LABEL] = 0;
    info.version[32] = 0;
    if (r != KASTCITY_OK || !validId(info.id)) {
        util::log("addon %s: rejected (kastcity_addon_info failed or gave no valid id)", mod.file.c_str());
        return false;
    }
    if (info.abi_major != KASTCITY_ADDON_ABI_MAJOR || info.abi_minor > KASTCITY_ADDON_ABI_MINOR) {
        util::log("addon %s: rejected (built for addon API %u.%u, this KastCity has %u.%u)", info.id, info.abi_major, info.abi_minor,
                  KASTCITY_ADDON_ABI_MAJOR, KASTCITY_ADDON_ABI_MINOR);
        return false;
    }
    for (auto& o : g_addons)
        if (notRunningButKnown(*o) && strcmp(o->info.id, info.id) == 0) {  // a faulted or failed one too: switching it on would run both
            util::log("addon %s (%s): rejected, another loaded addon already uses this id", info.id, mod.file.c_str());
            return false;
        }
    snprintf(info.name, sizeof info.name, "%s", clip(info.name, KASTCITY_MAX_LABEL).empty() ? info.id : clip(info.name, KASTCITY_MAX_LABEL).c_str());
    auto a = std::make_unique<Addon>(mod, info);
    fillApi(*a);
    Addon* p = a.get();
    g_addons.push_back(std::move(a));
    g_pageDirty = true;
    if (!g_cfg.enabled || !p->on) {
        p->state = State::Disabled;
        util::log("addon %s %s (%s): found, switched off", p->info.id, p->info.version, mod.file.c_str());
        return true;
    }
    const bool ok = activate(*p, KASTCITY_INIT_FIRST_START);
    if (ok) util::toast("Addon loaded: %s", p->info.name);
    return ok;
}

// Does any running addon want events of this type? (Most spawns and teleports have no listener: nothing is queued.)
static bool wanted(uint32_t type) {
    for (const auto& a : g_addons)
        if (a->state == State::Active)
            for (const Subscription& s : a->subs)
                if (s.type == type) return true;
    return false;
}

static void emit(uint32_t type, const void* data, size_t size) {
    if (!wanted(type)) return;
    if (g_pending.size() >= size_t(g_cfg.maxEvents)) return;  // nobody is listening fast enough: drop rather than grow
    Pending e{type, util::now(), {}};
    if (data) e.data.assign(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + size);
    g_pending.push_back(std::move(e));
}

void entitySpawned(int kind, uint64_t model, const Entity& e) {
    KeroEntitySpawnedV1 d{};
    d.kind = uint32_t(kind);
    d.model = model;
    d.entity[0] = e.a;
    d.entity[1] = e.b;
    emit(KASTCITY_EVENT_ENTITY_SPAWNED, &d, sizeof d);
}

// The lines an addon adds to the vehicle, ped, scenario or location list (kind 0 to 3): its files, then its add_data calls.
std::vector<std::string> dataLines(int kind) {
    static const wchar_t* const files[4] = {L"vehicles.txt", L"peds.txt", L"scenarios.txt", L"locations.txt"};
    std::vector<std::string> out;
    if (kind < 0 || kind > 3) return out;
    for (const auto& a : g_addons) {
        if (a->state != State::Active) continue;
        std::wstring dir = util::dataDir() + L"addons\\";
        for (const char* c = a->info.id; *c; ++c) dir += wchar_t(*c);
        std::vector<std::string> mine = util::readLines(dir + L"\\" + files[kind]);
        for (const std::string& l : a->data[kind]) mine.push_back(l);
        int n = 0;
        for (const std::string& raw : mine) {
            std::string l = util::trim(raw);
            if (l.empty() || l[0] == '#') continue;
            if (++n > g_cfg.maxData) { util::log("addon %s: more than %d lines of %ls, the rest is ignored", a->info.id, g_cfg.maxData, files[kind]); break; }
            if (kind == 2) { out.push_back(l); continue; }
            std::vector<std::string> p = util::split(l, '|');
            if (kind == 3) {  // id | x | y | z | region | district | category | flags | name | area
                if (p.size() < 9 || util::trim(p[0]).empty()) continue;
                p[0] = std::string(a->info.id) + ":" + util::trim(p[0]);
                p[6] = std::string(a->info.name) + ": " + (util::trim(p[6]).empty() ? "Other" : util::trim(p[6]));
                std::string joined;
                for (size_t i = 0; i < p.size(); ++i) joined += (i ? "|" : "") + p[i];
                out.push_back(joined);
                continue;
            }
            std::string cat = p.size() > 1 ? util::trim(p[0]) : "Other", rest = p.size() > 1 ? p[1] : p[0];
            if (p.size() > 2) rest += "|" + p[2];  // the optional 0xKEY; a 4th column (a vehicle setup) is not taken from addons
            if (cat.empty()) cat = "Other";
            out.push_back(std::string(a->info.name) + ": " + cat + "|" + rest);
        }
    }
    return out;
}

std::vector<std::pair<std::string, std::string>> themeSources() {
    std::vector<std::pair<std::string, std::string>> out;
    for (const auto& a : g_addons)
        if (a->state == State::Active) out.emplace_back(a->info.id, a->info.name);
    return out;
}

void event(uint32_t type) { emit(type, nullptr, 0); }

void teleported(Vector3 at, bool water) {
    KeroTeleportedV1 d{at.x, at.y, at.z, water ? 1u : 0u};
    emit(KASTCITY_EVENT_TELEPORTED, &d, sizeof d);
}

void playerModelChanged(uint64_t from, uint64_t to) {
    KeroModelChangedV1 d{from, to};
    emit(KASTCITY_EVENT_PLAYER_MODEL_CHANGED, &d, sizeof d);
}

namespace {
// Delivered in the order of the Addons page, each addon only what it subscribed to.
void deliver() {
    if (g_pending.empty()) return;
    std::vector<Pending> events;
    events.swap(g_pending);
    const std::vector<Addon*> order = listed();  // once per frame, not once per event
    for (const Pending& p : events) {
        KeroEventV1 ev{sizeof(KeroEventV1), p.type, p.time, p.data.empty() ? nullptr : p.data.data(), uint32_t(p.data.size())};
        for (Addon* a : order) {
            if (a->state != State::Active || a == p.except) continue;
            const std::vector<Subscription> subs = a->subs;  // an addon may unsubscribe from inside its callback
            for (const Subscription& s : subs)
                if (s.type == p.type && a->state == State::Active) guarded(a, "event", [&] { s.fn(s.user, &ev); });
        }
    }
}
}  // namespace

#ifdef _WIN32
// Is the addon's DLL still loaded? (Checked once a second, so a call into freed memory is rare.)
static bool moduleLoaded(const Addon& a) {
    HMODULE h = nullptr;
    return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                              reinterpret_cast<LPCWSTR>(reinterpret_cast<uintptr_t>(a.mod.init)), &h) &&
           reinterpret_cast<uint64_t>(h) == a.mod.base;
}
#endif

void tick(double now, float dt) {
#ifdef _WIN32
    static double nextLoadedCheck = 0;
    if (now >= nextLoadedCheck) {
        nextLoadedCheck = now + 1.0;
        for (auto& a : g_addons)
            if (notRunningButKnown(*a) && !moduleLoaded(*a)) {
                retire(*a, State::Gone);
                util::log("addon %s: its module was unloaded", a->info.id);
            }
    }
#else
    (void)now;
#endif
    const bool open = ui::isOpen();
    if (open != g_menuWasOpen) {
        g_menuWasOpen = open;
        emit(open ? KASTCITY_EVENT_MENU_OPENED : KASTCITY_EVENT_MENU_CLOSED, nullptr, 0);
    }
    if (ui::settings.cleanMode != g_cleanWas) {
        g_cleanWas = ui::settings.cleanMode;
        KeroCleanModeV1 d{g_cleanWas ? 1u : 0u};
        emit(KASTCITY_EVENT_CLEAN_MODE_CHANGED, &d, sizeof d);
    }
    deliver();
    for (size_t i = 0; i < g_addons.size(); ++i) {
        Addon& a = *g_addons[i];
        if (a.state == State::Active && !a.restore.empty()) {  // saved values go back to the addon, outside its init
            std::vector<KeroItem> todo;
            todo.swap(a.restore);
            for (KeroItem h : todo) {
                AItem* it = itemOf(a, h);
                if (!it) continue;
                guarded(&a, "restore", [&] {
                    if (it->kind == Kind::Toggle && it->onToggle) it->onToggle(it->user, it->b ? 1 : 0);
                    else if ((it->kind == Kind::Int || it->kind == Kind::List) && it->onInt) it->onInt(it->user, it->i);
                    else if (it->kind == Kind::Float && it->onFloat) it->onFloat(it->user, it->f);
                    else if (it->kind == Kind::Text && it->onString) it->onString(it->user, it->text.c_str());
                });
            }
        }
        if (a.valuesDirty && now - a.valuesAt >= 2.0) flushValues(a);
        if (a.state == State::Active && a.tick) guarded(&a, "tick", [&] { a.tick(a.tickUser, double(dt)); });
        // Menus changed this frame are rebuilt here, never from inside the item that changed them.
        for (int mi : a.dirty)
            if (mi < int(a.menus.size()) && ui::currentMenu() == a.menus[mi].ui) ui::refresh();
        a.dirty.clear();
    }
    if (g_pageDirty && (ui::currentMenu() == g_pageId || ui::currentMenu() == g_settingsId)) ui::refresh();
    g_pageDirty = false;
    if (g_dataDirty) {
        g_dataDirty = false;
        models::load();
        locations::load();
        ui::reloadThemes();
        npc::reloadScenarios();
        ui::refresh();
    }
    // Cleared items go now: the menu that showed them has been rebuilt, and a page further back is rebuilt when it is entered again.
    for (auto& a : g_addons)
        for (AMenu& m : a->menus) m.graveyard.clear();
}

void reap(const std::vector<uint64_t>& present) {
    for (auto& a : g_addons) {
        if (!notRunningButKnown(*a)) continue;
        if (std::find(present.begin(), present.end(), a->mod.base) != present.end()) continue;
        retire(*a, State::Gone);
        util::log("addon %s: its module is gone", a->info.id);
    }
}

void shutdown() {
    for (auto& a : g_addons) {
        if (a->state != State::Active) continue;
        if (a->mod.shutdown) guarded(a.get(), "shutdown", [&] { a->mod.shutdown(); });
        retire(*a, State::Gone);
    }
}

#ifdef _WIN32
void found(HMODULE m, const std::wstring& path) {
    auto init = reinterpret_cast<KastCityAddonInitFn>(GetProcAddress(m, "kastcity_addon_init"));
    if (!init) return;
    const size_t s = path.find_last_of(L"\\/");
    Module mod;
    mod.file = util::toUtf8(s == std::wstring::npos ? path : path.substr(s + 1));
    mod.info = reinterpret_cast<KastCityAddonInfoFn>(GetProcAddress(m, "kastcity_addon_info"));
    mod.init = init;
    mod.shutdown = reinterpret_cast<KastCityAddonShutdownFn>(GetProcAddress(m, "kastcity_addon_shutdown"));
    mod.base = reinterpret_cast<uint64_t>(m);
    if (!mod.info) {
        util::log("addon %s: exports kastcity_addon_init but not kastcity_addon_info, so it is ignored", mod.file.c_str());
        return;
    }
    load(mod);
}
#endif
}  // namespace addons

// === KastCity Unit: performance menu ("Sweet Spot", 100% Opt-In) ===
namespace kc {
namespace perf {

int buildMenu() {
    static int id = -1;
    if (id >= 0) return id;
    id = ui::create("Performans", "performance");
    ui::get(id).remember = false;  // persisted directly by settingsm::save()

    ui::Settings& s = ui::settings;
    auto persist = [] { settingsm::save(); };

    ui::get(id)
        .toggle("EcoQoS Kapat + Yüksek I/O Önceliği", &s.perfEcoQosIo,
                "ProcessPowerThrottling (EcoQoS) kısmasını kapatır, PriorityBoost ve akış I/O önceliğini açar. "
                "Intel hibrit, AMD X3D, Reflex ve DLSS-G ile çakışmaz; kapatıldığında temizce eski haline döner.",
                [] {
                    kc::perf::syncSystemSettings();
                    settingsm::save();
                    util::notify("EcoQoS Kapat + Yüksek I/O: %s", ui::settings.perfEcoQosIo ? "AÇIK" : "KAPALI");
                })
        .list("Canlı VRAM Koruma Profili", &s.perfVramProfile,
              {"Kapalı", "Akıllı (Otomatik)", "Düşük VRAM (6 GB)"},
              "DXGI canlı VRAM bütçe yüzdesine göre çalışır. Kapalı: müdahale yok. Akıllı: %84 üstünde devreye girer (%78 altında geri çekilir). "
              "Düşük VRAM (6 GB): %74 eşiğinde erken koruma sağlar (%68 altında geri çekilir).",
              [] {
                  settingsm::save();
                  static const char* const kNames[3] = {"Kapalı", "Akıllı (Otomatik)", "Düşük VRAM (6 GB)"};
                  util::notify("VRAM Koruma Profili: %s", kNames[std::clamp(ui::settings.perfVramProfile, 0, 2)]);
              })
        .list("Trafik Yoğunluğu", &s.perfTrafficDensity,
              {"%25", "%40", "%60", "%80", "%100 (Oyun Varsayılanı)"},
              "%100 seçiliyken oyuna hiçbir native çağrısı yapılmaz. Altına indirildiğinde araç yoğunluğunu hafifçe azaltır.",
              persist)
        .list("Yaya Yoğunluğu", &s.perfPedDensity,
              {"%25", "%40", "%60", "%80", "%100 (Oyun Varsayılanı)"},
              "%100 seçiliyken oyuna hiçbir native çağrısı yapılmaz. Altına indirildiğinde yaya yoğunluğunu hafifçe azaltır.",
              persist)
        .action("Uzak Sahipsiz Araç/Ped Temizle",
                "100m+ uzaklıkta, görüş açısı dışındaki boş/sahipsiz ortam araç ve yayalarını kare başına 2 varlıkla takılmasız temizler. "
                "Aracına, son aracına, spawn ettiklerine, görev varlıklarına ve dolu araçlara asla dokunmaz.",
                [] { kc::perf::triggerManualCleanup(); })
        .toggle("Sağ Üst FPS / VRAM Sayacı", &s.perfOverlay,
                "Sağ üst köşede 1.5 saniyede bir güncellenen hafif FPS, ms, VRAM ve profil sayacı gösterir. Clean Mode açıkken otomatik gizlenir.",
                persist)
        .toggle("Performans Bildirimleri", &s.perfNotify,
                "Kapalıyken otomatik VRAM koruma ve temizlik işlemleri ekranda bildirim spami yapmaz (manuel butonlar her zaman bildirim verir).",
                persist)
        .action("VRAM & Sistem Durumu",
                "Canlı yerel VRAM, paylaşımlı VRAM, aktif koruma profili ve EcoQoS/I/O durumunu tek bildirimde gösterir.",
                [] { kc::perf::showSystemStatus(); })
        .action("Hafif Mod Ön Ayarı Uygula (Düşük Sistem)",
                "Tek tıkla EcoQoS/I/O = AÇIK, Profil = Düşük VRAM (6 GB), Trafik & Yaya = %60 ayarlarını uygular ve kaydeder.",
                [] { kc::perf::applyLowSpecPreset(); })
        .action("Tüm Performans Ayarlarını Kapat / Sıfırla",
                "Tüm Performans ayarlarını güvenli KAPALI / %100 varsayılanına döndürür ve settings.ini'ye kaydeder.",
                [] { kc::perf::resetAllSettings(); });

    return id;
}

}  // namespace perf
}  // namespace kc
