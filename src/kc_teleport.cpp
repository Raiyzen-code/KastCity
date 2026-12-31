// KastCity Module: kc_teleport.cpp
#include "kastcity.h"
#include "phone.h"
#include <map>
#include <cstring>

// === KastCity Unit: teleport ===
namespace teleport {
namespace {
// Where you're held while the collision streams in, and for how long at most. The game streams collision around
// the player, so the hold height has to be near the ground's own height range; a hill's collision reaches from its
// foot to its top, so any height in that range works.
struct Step { float h; int ms; };
constexpr Step kSteps[] = {{40.f, 1400}, {140.f, 700}, {8.f, 700}, {280.f, 600}, {450.f, 600}, {650.f, 600}, {850.f, 600}};
constexpr int kGroundBudgetMs = 10000;  // two laps of kSteps, roughly
constexpr int kSettleMinMs = 200;       // the ground answer has to stay the same this long
constexpr int kSettleMaxMs = 1500;      // ... and the game's "collision loaded" is waited for at most this long
constexpr int kExactMinMs = 250;
constexpr int kExactMaxMs = 3000;
constexpr double kWatchSecs = 2.5;

bool g_busy = false;
uint32_t g_gen = 0;  // one per landing: a rescue queued for an older one does nothing

struct Watch {
    bool on = false;
    Entity e;
    Vector3 at;           // where it was put
    float floor = 0.f;    // below this it has fallen through
    Vector3 home;         // where the teleport started (the last resort)
    float homeHeading = 0.f;
    std::string label;
    double until = 0;
    int rescues = 0;
};
Watch g_watch;

bool usable(const Entity& e) { return game::exists(e) && !ENTITY::IS_ENTITY_DEAD(e); }

// The mover's own freeze is ours while we hold it; afterwards it goes back to what the menu wants (Freeze Player)
// and noclip keeps its own (it freezes and places the entity every frame).
void hold(const Entity& e) {
    if (!noclip::active()) ENTITY::FREEZE_ENTITY_POSITION(e, TRUE);
}
void release(const Entity& e) {
    if (!game::exists(e) || noclip::active()) return;
    const bool keepFrozen = game::isPed(e) && e == game::me() && player::state().freeze;
    ENTITY::FREEZE_ENTITY_POSITION(e, keepFrozen ? TRUE : FALSE);
    ENTITY::SET_ENTITY_VELOCITY(e, game::vec(0.f, 0.f, 0.f));
}

// How high above the surface the entity's origin goes: a ped's root is about 1 m above its feet; a vehicle's origin is
// its model's own height above its wheels' base (vehicles.cpp reads it from the model, 1 m when the game won't say).
float lift(const Entity& e) {
    if (game::isPed(e)) return 1.0f;
    return vehicles::baseHeight(e) + 0.3f;
}

// The water surface at x, y above `ground`, if the game reports one there. The reference height is tried just above
// the ground and higher up (the native's height parameter decides which water body it looks at).
bool waterAt(float x, float y, float ground, float* out) {
    static const bool have = game::nativeOk(0x5D9D3FC0230C96F5ull);
    if (!have) return false;
    const float refs[] = {ground + 3.f, std::max(ground, 0.f) + 40.f};
    for (float ref : refs) {
        alignas(16) float h[4] = {};
        if (!WATER::GET_WATER_HEIGHT_NO_WAVES(game::vec(x, y, ref), reinterpret_cast<Any>(h))) continue;
        const float w = h[0];
        if (std::isfinite(w) && w > ground + 0.3f && w < ground + 80.f && w > -20.f && w < 300.f) {
            *out = w;
            return true;
        }
    }
    return false;
}

void request(float x, float y, float z) {
    STREAMING::REQUEST_COLLISION_AT_COORD(game::vec(x, y, z));
}

void face(const Entity& e, const Request& r) {
    if (r.heading) ENTITY::SET_ENTITY_HEADING(e, r.headingRad);
}

// Hold e at p until the collision there has loaded: the game says so, or the ground probe has answered for 0.6 s
// (the probe only answers where collision is loaded; it answers the highest surface, so an interior under a roof
// leans on the game's answer, and on the watch after it). Worker fiber.
bool holdUntilLoaded(const Entity& e, Vector3 p, int minMs, int maxMs, const Request* r, bool* gameSaid) {
    const double start = util::now();
    double probeSince = -1;
    hold(e);
    game::teleport(e, p);
    if (r) face(e, *r);
    for (;;) {
        if (!usable(e)) return false;
        const int t = int((util::now() - start) * 1000.0);
        request(p.x, p.y, p.z);
        game::teleport(e, p);  // the game can nudge a frozen ped; it stays exactly here
        float gz;
        if (game::groundZ(p, &gz)) { if (probeSince < 0) probeSince = util::now(); }
        else probeSince = -1;
        const bool loaded = ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(e) != FALSE;
        if (loaded && gameSaid) *gameSaid = true;
        const bool probeLong = probeSince >= 0 && util::now() - probeSince >= 0.6;
        if (t >= minMs && (loaded || probeLong)) return true;
        if (t >= maxMs) return false;
        WAIT(0);
    }
}

struct Landing { bool ok = false, water = false, seaLevel = false; float ground = 0.f, z = 0.f; int ms = 0; float heldAt = 0.f; bool gameSaid = false; };

// Find the ground under x, y with e held over it. Worker fiber.
Landing findGround(const Entity& e, float x, float y, float hint) {
    Landing L;
    const double start = util::now();
    std::vector<Step> steps(std::begin(kSteps), std::end(kSteps));
    if (hint > 1.f) steps.insert(steps.begin(), Step{hint + 30.f, 700});  // the place's own height (a waypoint's) first
    hold(e);
    float cand = 0.f;
    bool have = false;
    for (size_t lap = 0; !have; ++lap) {
        for (const Step& s : steps) {
            const double stepStart = util::now();
            const Vector3 at = game::vec(x, y, s.h);
            game::teleport(e, at);
            for (;;) {
                if (!usable(e)) return L;
                request(x, y, s.h);
                if (s.h > 60.f) request(x, y, 20.f);  // in case the game streams around requests too
                game::teleport(e, at);
                if (game::groundZ(at, &cand)) { have = true; L.heldAt = s.h; break; }
                if ((util::now() - stepStart) * 1000.0 >= s.ms || (util::now() - start) * 1000.0 >= kGroundBudgetMs) break;
                WAIT(0);
            }
            if (have || (util::now() - start) * 1000.0 >= kGroundBudgetMs) break;
        }
        if ((util::now() - start) * 1000.0 >= kGroundBudgetMs) break;
    }
    if (!have) {
        // Nothing solid streamed in: open sea with no bed, or off the map. Water still counts.
        float w;
        if (waterAt(x, y, -30.f, &w)) {
            L.ok = L.water = true;
            L.ground = -30.f;
            L.z = w;
        }
        L.ms = int((util::now() - start) * 1000.0);
        return L;
    }

    // Settle: held just above it while more detail streams in, until the answer stays put and the game says the
    // collision around you is loaded (or a moment has passed with the same answer).
    const float up = lift(e);
    double sameSince = util::now();
    const double settleStart = util::now();
    for (;;) {
        if (!usable(e)) return L;
        const Vector3 at = game::vec(x, y, cand + up);
        game::teleport(e, at);
        request(x, y, cand);
        float again;
        if (game::groundZ(at, &again) && std::fabs(again - cand) > 0.3f) {
            cand = again;  // more came in (a hilltop's detail, a roof): follow it
            sameSince = util::now();
        }
        const bool loaded = ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(e) != FALSE;
        if (loaded) L.gameSaid = true;
        const double same = (util::now() - sameSince) * 1000.0, total = (util::now() - settleStart) * 1000.0;
        if (same >= kSettleMinMs && (loaded || total >= 600.0)) break;
        if (total >= kSettleMaxMs) break;
        WAIT(0);
    }
    L.ok = true;
    L.ground = cand;
    L.z = cand;
    float w;
    if (waterAt(x, y, cand, &w)) { L.water = true; L.z = w; }
    else if (cand < -0.5f) { L.water = L.seaLevel = true; L.z = 0.f; }  // the sea bed: the surface is sea level
    L.ms = int((util::now() - start) * 1000.0);
    return L;
}

void goHome(const Entity& e, Vector3 home, float heading) {
    Request back;
    back.heading = true;
    back.headingRad = heading;
    holdUntilLoaded(e, home, kExactMinMs, kExactMaxMs, &back, nullptr);
    release(e);
}

void watch(const Entity& e, Vector3 at, float floor, Vector3 home, float homeHeading, const std::string& label) {
    g_watch.on = true;
    g_watch.e = e;
    g_watch.at = at;
    g_watch.floor = floor;
    g_watch.home = home;
    g_watch.homeHeading = homeHeading;
    g_watch.label = label;
    g_watch.until = util::now() + kWatchSecs;
    g_watch.rescues = 0;
}

}  // namespace

static Result landImpl(Request r);
Result land(Request r) {
    const Vector3 to = r.to;
    const Result out = landImpl(std::move(r));
    if (out.ok) addons::teleported(Vector3{to.x, to.y, out.z}, out.water);
    return out;
}
static Result landImpl(Request r) {
    struct Busy { Busy() { g_busy = true; ++g_gen; } ~Busy() { g_busy = false; } } busy;
    Result out;
    Entity e = game::mover();
    if (!usable(e)) { util::notify(i18n::tr("Can't teleport right now").c_str()); return out; }
    const Vector3 home = game::coords(e);
    const float homeHeading = game::heading(e);
    if (r.remember) bookmarks::rememberSpot();
    g_watch.on = false;
    const std::string label = r.label.empty() ? i18n::tr("there") : r.label;
    const float x = r.to.x, y = r.to.y;

    if (r.mode == Mode::Exact) {
        const double start = util::now();
        bool gameSaid = false;
        const bool loaded = holdUntilLoaded(e, r.to, kExactMinMs, kExactMaxMs, &r, &gameSaid);
        release(e);
        out.ms = int((util::now() - start) * 1000.0);
        util::log("teleport: %s: exact spot (%.1f, %.1f, %.1f), collision %s in %d ms", label.c_str(), x, y, r.to.z,
                  loaded ? (gameSaid ? "reported loaded" : "found by probe") : "not confirmed", out.ms);
        watch(e, r.to, r.to.z - 8.f, home, homeHeading, label);
        if (!r.quiet) util::notify("Teleported to %s", label.c_str());
        out.ok = true;
        out.ground = out.z = r.to.z;
        return out;
    }

    const Landing L = findGround(e, x, y, r.to.z);
    out.ms = L.ms;
    if (!usable(e)) return out;
    if (!L.ok) {
        util::log("teleport: %s: no ground at (%.1f, %.1f) after %d ms: back where you were", label.c_str(), x, y, L.ms);
        goHome(e, home, homeHeading);
        if (r.remember) bookmarks::forgetLastSpot();
        util::notify(i18n::tr("%s: the ground there didn't load (off the map?), so you're back where you were").c_str(), label.c_str());
        return out;
    }
    const float up = L.water && game::isPed(e) ? 0.5f : lift(e);
    const Vector3 at = game::vec(x, y, L.z + up);
    game::teleport(e, at);
    face(e, r);
    release(e);
    const std::string waterNote = !L.water ? std::string() : L.seaLevel ? std::string(", sea level") : util::fmt(", water %.1f", L.z);
    util::log("teleport: %s: (%.1f, %.1f) ground %.1f%s found in %d ms (held at %.0f m, collision %s), put at %.1f", label.c_str(), x, y,
              L.ground, waterNote.c_str(), L.ms, L.heldAt, L.gameSaid ? "reported loaded" : "found by probe", at.z);
    watch(e, at, (L.water ? std::min(L.ground, L.z) - 10.f : L.ground - 4.f), home, homeHeading, label);
    if (!r.quiet) util::notify(i18n::tr(L.water ? "Teleported to %s (in the water)" : "Teleported to %s").c_str(), label.c_str());
    out.ok = true;
    out.water = L.water;
    out.ground = L.ground;
    out.z = at.z;
    return out;
}

bool go(const Request& r) {
    if (freecam::active()) { util::notify("Turn the freecam off first"); return false; }
    if (g_busy) { util::notify(i18n::tr("Still teleporting").c_str()); return false; }
    g_busy = true;
    if (!jobs::post("Teleporting", [r] { land(r); g_busy = false; })) { g_busy = false; return false; }
    return true;
}

bool busy() { return g_busy; }

// UI fiber, every frame: the 2.5 s after a landing. Sinking through the ground puts you back on top, held until the
// collision is in (as a job); a third time, or if the job can't run, takes you back where you started.
void tick(double now) {
    if (!g_watch.on || g_busy) return;
    if (now > g_watch.until || !usable(g_watch.e) || noclip::active() || freecam::active()) { g_watch.on = false; return; }
    const Vector3 p = game::coords(g_watch.e);
    if (p.z >= g_watch.floor) return;
    const Watch w = g_watch;
    g_watch.on = false;
    g_busy = true;
    util::log("teleport: %s: sank to z %.1f (floor %.1f): %s", w.label.c_str(), p.z, w.floor, w.rescues < 2 ? "put back on top" : "going back");
    const uint32_t gen = g_gen;
    const bool posted = jobs::post("Teleporting", [w, gen] {
        if (gen != g_gen) { g_busy = false; return; }
        Watch again = w;
        if (w.rescues < 2) {
            holdUntilLoaded(w.e, w.at, 500, kExactMaxMs, nullptr, nullptr);
            release(w.e);
            again.rescues = w.rescues + 1;
            again.until = util::now() + kWatchSecs;
            g_watch = again;
            g_watch.on = true;
        } else {
            goHome(w.e, w.home, w.homeHeading);
            util::notify(i18n::tr("%s: the ground there wouldn't hold you, so you're back where you were").c_str(), w.label.c_str());
        }
        g_busy = false;
    });
    if (!posted) g_busy = false;
}

}  // namespace teleport

// === KastCity Unit: bookmarks ===
namespace bookmarks {
namespace {
struct Mark { std::string name; Vector3 pos; float heading; };
std::vector<Mark> g_marks;
int g_listMenu = -1, g_markMenu = -1, g_sel = -1;
double g_deleteArmed = 0;

// Undo Last Teleport: the spots you left, newest last.
struct Spot { Vector3 pos; float heading; };
std::vector<Spot> g_undo;
constexpr size_t kUndoDepth = 10;

std::wstring path() { return util::dataDir() + L"bookmarks.txt"; }

bool saveCurrent(const std::string& name);
void save() {
    std::string out = "# KastCity bookmarks: name|x|y|z|heading (radians). Edit freely while the game is closed.\n";
    for (const Mark& m : g_marks)
        out += util::fmt("%s|%.3f|%.3f|%.3f|%.4f\n", m.name.c_str(), m.pos.x, m.pos.y, m.pos.z, m.heading);
    if (!util::writeFile(path(), out)) util::notify("Couldn't save bookmarks.txt");
}

std::string clean(std::string s) {
    for (char& c : s) if (c == '|' || c == '\r' || c == '\n') c = ' ';
    s = util::trim(s);
    return s.empty() ? util::fmt("Spot %zu", g_marks.size() + 1) : s;
}

// A bookmark or typed coordinates with a height: that exact spot, held until its collision has loaded.
void teleportTo(Vector3 p, float heading, bool haveHeading, const std::string& label) {
    teleport::Request r;
    r.to = p;
    r.mode = teleport::Mode::Exact;
    r.label = label;
    r.heading = haveHeading;
    r.headingRad = heading;
    teleport::go(r);
}

// Back to the last spot you teleported from. It's a place you were standing, so it's put back exactly,
// held there until the ground around it has streamed in (no fall through unloaded collision).
void undoTeleport() {
    if (g_undo.empty()) return util::notify("No teleport to undo");
    if (teleport::busy()) return util::notify("Still teleporting");
    const Spot s = g_undo.back();
    teleport::Request r;
    r.to = s.pos;
    r.mode = teleport::Mode::Exact;
    r.heading = true;
    r.headingRad = s.heading;
    r.remember = false;
    r.quiet = true;
    g_undo.pop_back();
    if (!teleport::go(r)) { g_undo.push_back(s); return; }
    util::notify(g_undo.empty() ? "Back where you were" : "Back where you were (%zu more to undo)", g_undo.size());
}

// Waypoint: the ground under it (teleport.cpp). The waypoint's own height, when it has one, is tried first.
void waypoint() {
    if (!HUD::IS_WAYPOINT_ACTIVE()) return util::notify("No waypoint set");
    teleport::Request r;
    r.to = MAP::_GET_WAYPOINT_COORDS();
    r.mode = teleport::Mode::Ground;
    r.label = i18n::tr("the waypoint");
    teleport::go(r);
}

// "X Y Z" (or "X Y": find the ground). Returns 3 or 2 numbers read, 0 if neither.
int parseXYZ(const std::string& s, Vector3* out) {
    std::string t = s;
    for (char& c : t) if (c == ',' || c == ';') c = ' ';
    float x, y, z = 0.f;
    const int n = sscanf(t.c_str(), "%f %f %f", &x, &y, &z);
    if (n < 2 || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return 0;
    *out = game::vec(x, y, n == 3 ? z : 0.f);
    return n;
}
}  // namespace

void rememberSpot() {
    Entity e = game::mover();
    if (!game::exists(e)) return;
    g_undo.push_back({game::coords(e), game::heading(e)});
    if (g_undo.size() > kUndoDepth) g_undo.erase(g_undo.begin());
}

void undo() { undoTeleport(); }

void tickHotkeys() {
    if (ui::textInputActive() || ui::capturingKey()) return;
    if (ui::hotkeyPressed(ui::Hotkey::Waypoint)) waypoint();
    else if (ui::hotkeyPressed(ui::Hotkey::UndoTeleport)) undo();
}

bool toWaypoint() {
    if (!HUD::IS_WAYPOINT_ACTIVE()) return false;
    waypoint();
    return true;
}

std::vector<locations::Place> list() {
    std::vector<locations::Place> out;
    for (const Mark& m : g_marks) out.push_back({m.name, m.pos});
    return out;
}

void forgetLastSpot() {
    if (!g_undo.empty()) g_undo.pop_back();
}

bool saveCurrent(const std::string& name) {
    Entity e = game::mover();
    if (!game::exists(e)) return false;
    std::string nm = clean(name);
    if (nm.empty()) nm = util::fmt("Konum %zu", g_marks.size() + 1);
    g_marks.push_back({nm, game::coords(e), game::heading(e)});
    save();
    ui::refresh();
    return true;
}

void load() {
    g_marks.clear();
    for (const std::string& raw : util::readLines(path())) {
        std::string l = util::trim(raw);
        if (l.empty() || l[0] == '#') continue;
        std::vector<std::string> p = util::split(l, '|');
        if (p.size() < 4) continue;
        Mark m;
        m.name = util::trim(p[0]);
        m.pos = game::vec(strtof(p[1].c_str(), nullptr), strtof(p[2].c_str(), nullptr), strtof(p[3].c_str(), nullptr));
        m.heading = p.size() > 4 ? strtof(p[4].c_str(), nullptr) : 0.f;
        g_marks.push_back(m);
    }
    util::log("bookmarks: %zu loaded", g_marks.size());
}

// the waypoint and Undo first, the named places, your saved spots on a page of their own, coordinates.
int buildMenu() {
    const int teleportM = ui::create("Teleport", "teleport");
    g_listMenu = ui::create("Saved Locations", "saved_locations");
    g_markMenu = ui::create("Bookmark", "bookmark");

    ui::get(teleportM)
        .action("Teleport to Waypoint", "Puts you on the ground at the waypoint (or on the water) once it has loaded.", [] { waypoint(); })
        .action("Undo Last Teleport", "Go back to where you were before your last teleport. Press again to keep "
                "going back, up to 10 jumps.",
                [] { undoTeleport(); })
        .val([] {
            if (g_undo.empty()) return i18n::tr("none");
            const float d = game::dist(game::coords(game::mover()), g_undo.back().pos);
            return d < 1000.f ? util::fmt("%.0f m back", d) : util::fmt("%.1f km back", d / 1000.f);
        })
        .link("Locations", locations::menuId(), "1,400+ named places in Leonida: search, nearest, by region or category, interiors.")
        .link("Saved Locations", g_listMenu, "Your own saved spots, by name: save where you stand or where the "
              "freecam is, then go back to them.")
        .val([] { return g_marks.empty() ? std::string() : util::fmt("%zu", g_marks.size()); })
        .action("Go to Coordinates...", "Type X Y Z for an exact spot, or X Y to land on the ground there.", [] {
            ui::textInput("Coordinates X Y Z (or X Y):", "", [](const std::string& s) {
                Vector3 p;
                const int n = parseXYZ(s, &p);
                if (!n) return util::notify("Type two or three numbers, e.g. 120.5 -340 21");
                const std::string label = n == 3 ? util::fmt("%.0f, %.0f, %.0f", p.x, p.y, p.z) : util::fmt("%.0f, %.0f", p.x, p.y);
                if (n == 3) return teleportTo(p, 0.f, false, label);
                teleport::Request r;
                r.to = p;
                r.mode = teleport::Mode::Ground;
                r.label = label;
                teleport::go(r);
            });
        })
        .info("Current Position", "Where you are now.", [] {
            Vector3 p = game::coords(game::mover());
            return util::fmt("%.1f  %.1f  %.1f", p.x, p.y, p.z);
        });
    settingsm::hotkeyRow(ui::get(teleportM), ui::Hotkey::Waypoint, "Waypoint Hotkey");
    settingsm::hotkeyRow(ui::get(teleportM), ui::Hotkey::UndoTeleport, "Undo Teleport Hotkey");
    ui::get(g_listMenu).rebuild = [](ui::Menu& m) {
        m.action("Save Current Location...", "Name it, and it's saved to bookmarks.txt (vehicle position when driving).", [] {
             ui::textInput("Name this location:", util::fmt("Spot %zu", g_marks.size() + 1), [](const std::string& s) {
                 Entity e = game::mover();
                 g_marks.push_back({clean(s), game::coords(e), game::heading(e)});
                 save();
                 util::notify("Saved \"%s\"", g_marks.back().name.c_str());
                 ui::refresh();
             });
         })
            .action("Save Camera Location...", "Save where the freecam is (freecam must be on).", [] {
                Vector3 p;
                if (!freecam::position(&p)) return util::notify("Turn the freecam on first");
                ui::textInput("Name this camera spot:", util::fmt("Shot %zu", g_marks.size() + 1), [p](const std::string& s) {
                    g_marks.push_back({clean(s), p, 0.f});
                    save();
                    util::notify("Saved \"%s\"", g_marks.back().name.c_str());
                    ui::refresh();
                });
            });
        if (g_marks.empty())
            m.info("No saved locations yet", "Save Current Location above keeps where you stand; Save Camera Location where the "
                   "freecam is.");
        Vector3 here = game::coords(game::mover());
        for (size_t i = 0; i < g_marks.size(); ++i) {
            int idx = int(i);
            const Mark& mk = g_marks[i];
            float d = game::dist(here, mk.pos);
            m.link(mk.name, g_markMenu, util::fmt("%.1f, %.1f, %.1f", mk.pos.x, mk.pos.y, mk.pos.z), [idx] { g_sel = idx; })
                .val([d] { return d < 1000.f ? util::fmt("%.0f m", d) : util::fmt("%.1f km", d / 1000.f); });
        }
    };

    ui::get(g_markMenu).rebuild = [](ui::Menu& m) {
        if (g_sel < 0 || g_sel >= int(g_marks.size())) return;
        m.title = g_marks[size_t(g_sel)].name;
        m.action("Teleport Here", "Go to this bookmark (your vehicle comes with you).", [] {
             const Mark& mk = g_marks[size_t(g_sel)];
             teleportTo(mk.pos, mk.heading, true, mk.name);
         })
            .action("Rename...", "Give it a new name.", [] {
                ui::textInput("New name:", g_marks[size_t(g_sel)].name, [](const std::string& s) {
                    g_marks[size_t(g_sel)].name = clean(s);
                    save();
                    ui::refresh();
                });
            })
            .action("Overwrite With Current Position", "Replace its coordinates with where you are now.", [] {
                Entity e = game::mover();
                g_marks[size_t(g_sel)].pos = game::coords(e);
                g_marks[size_t(g_sel)].heading = game::heading(e);
                save();
                util::notify("Updated \"%s\"", g_marks[size_t(g_sel)].name.c_str());
            })
            .action("Delete", "Press twice to delete this bookmark.", [] {
                double t = util::now();
                if (t > g_deleteArmed) { g_deleteArmed = t + 3.0; return util::notify("Press Delete again to confirm"); }
                g_deleteArmed = 0;
                std::string n = g_marks[size_t(g_sel)].name;
                g_marks.erase(g_marks.begin() + g_sel);
                g_sel = -1;
                save();
                util::notify("Deleted \"%s\"", n.c_str());
                ui::pop();
            })
            .info("Coordinates", "", [] {
                if (g_marks.empty()) return std::string();
                const Mark& mk = g_marks[size_t(std::max(0, std::min(g_sel, int(g_marks.size()) - 1)))];
                return util::fmt("%.2f  %.2f  %.2f", mk.pos.x, mk.pos.y, mk.pos.z);
            });
    };
    return teleportM;
}

}  // namespace bookmarks

// === KastCity Unit: locations ===
namespace locations {
namespace {
struct Loc {
    std::string id, region, sub, cat, flags, name, area, key;  // key: lower-case name + area, for search
    float x = 0, y = 0, z = 0;                                 // as in the file
    bool fixed = false;                                        // exact spot from locations_fixes.txt
    float fx = 0, fy = 0, fz = 0;
};
std::vector<Loc> g_locs;
std::vector<std::string> g_regions, g_cats;
std::map<std::string, std::vector<std::string>> g_subs;
float g_a = 1.f, g_b = 0.f, g_tx = 0.f, g_ty = 0.f;  // map -> game: x' = a x - b y + tx, y' = b x + a y + ty
int g_calPoints = 0;
float g_calError = 0.f;  // mean distance of fixed places from the calibrated prediction
enum Kind { SUB, CAT, INTERIORS, SEARCH, NEAREST, RECENT };
Kind g_kind = SUB;
std::string g_region, g_sub, g_cat, g_search;
std::vector<int> g_recent;
int g_last = -1;
int g_root = -1, g_regionsMenu = -1, g_subMenu = -1, g_catsMenu = -1, g_list = -1;

std::wstring dataPath() { return util::dataDir() + L"locations.txt"; }
std::wstring fixesPath() { return util::dataDir() + L"locations_fixes.txt"; }
bool hasFlag(const Loc& l, const char* f) { return l.flags.find(f) != std::string::npos; }
std::string displayName(const Loc& l) { return i18n::name("location", l.id, l.name); }

Vector3 target(const Loc& l) {
    if (l.fixed) return game::vec(l.fx, l.fy, l.fz);
    return game::vec(g_a * l.x - g_b * l.y + g_tx, g_b * l.x + g_a * l.y + g_ty, l.z);
}

// Fit map -> game from the fixed places.
void calibrate() {
    g_a = 1.f; g_b = 0.f; g_tx = g_ty = 0.f; g_calError = 0.f;
    std::vector<const Loc*> pts;
    for (const Loc& l : g_locs) if (l.fixed) pts.push_back(&l);
    g_calPoints = int(pts.size());
    if (pts.empty()) return;
    double px = 0, py = 0, qx = 0, qy = 0;
    for (const Loc* l : pts) { px += l->x; py += l->y; qx += l->fx; qy += l->fy; }
    const double n = double(pts.size());
    px /= n; py /= n; qx /= n; qy /= n;
    double sxx = 0, sa = 0, sb = 0;
    for (const Loc* l : pts) {
        const double dx = l->x - px, dy = l->y - py, ex = l->fx - qx, ey = l->fy - qy;
        sxx += dx * dx + dy * dy;
        sa += dx * ex + dy * ey;
        sb += dx * ey - dy * ex;
    }
    double a = 1, b = 0;
    if (pts.size() >= 2 && sxx > 500.0 * 500.0) {  // spread enough to trust a scale / rotation
        a = sa / sxx;
        b = sb / sxx;
        const double s = std::sqrt(a * a + b * b);
        if (s < 0.8 || s > 1.25) { a = 1; b = 0; util::log("locations: fixes disagree on scale (%.2f): using a shift only", s); }
    }
    g_a = float(a); g_b = float(b);
    g_tx = float(qx - (a * px - b * py));
    g_ty = float(qy - (b * px + a * py));
    for (const Loc* l : pts) {
        const float x = g_a * l->x - g_b * l->y + g_tx, y = g_b * l->x + g_a * l->y + g_ty;
        g_calError += std::sqrt((x - l->fx) * (x - l->fx) + (y - l->fy) * (y - l->fy));
    }
    g_calError /= float(pts.size());
    util::log("locations: calibrated from %d fixes: scale %.4f, rotation %.3f deg, shift %.1f %.1f, mean error %.1f m",
              g_calPoints, std::sqrt(a * a + b * b), std::atan2(b, a) * 57.2958, g_tx, g_ty, g_calError);
}

void saveFixes() {
    std::string out = "# KastCity: exact spots you saved with Locations > Fix Last Location (id | x | y | z)\n";
    for (const Loc& l : g_locs)
        if (l.fixed) out += util::fmt("%s|%.2f|%.2f|%.2f\n", l.id.c_str(), l.fx, l.fy, l.fz);
    util::writeFile(fixesPath(), out);
}

void addRecent(int i) {
    g_recent.erase(std::remove(g_recent.begin(), g_recent.end(), i), g_recent.end());
    g_recent.insert(g_recent.begin(), i);
    if (g_recent.size() > 15) g_recent.resize(15);
}

bool go(int i) {
    if (i < 0 || i >= int(g_locs.size())) return false;
    const Loc& l = g_locs[size_t(i)];
    teleport::Request r;
    r.to = target(l);
    r.mode = (l.fixed || l.z > 1.f) ? teleport::Mode::Exact : teleport::Mode::Ground;  // a checked spot, or find the ground
    r.label = displayName(l);
    if (!teleport::go(r)) return false;
    g_last = i;
    addRecent(i);
    return true;
}

std::string describe(const Loc& l) {
    std::string s = l.area.empty() ? i18n::name("category", l.region, l.region) : i18n::name("location", l.area, l.area);
    s += "  |  " + i18n::name("category", l.cat, l.cat);
    if (l.fixed) s += i18n::tr("  |  Exact spot (checked in game).");
    else s += g_calPoints ? util::fmt("  |  Map position, calibrated from %d checked place%s.", g_calPoints, i18n::plural(g_calPoints))
                          : i18n::tr("  |  Approximate spot (Fix Last Location corrects it).");
    if (hasFlag(l, "enterable")) s += i18n::tr(" Has an interior (you may land on the roof).");
    if (hasFlag(l, "unconfirmed") || hasFlag(l, "may-not-exist")) s += i18n::tr(" Not confirmed by the mappers.");
    if (hasFlag(l, "closed")) s += i18n::tr(" Closed in game.");
    if (hasFlag(l, "demolished")) s += i18n::tr(" Demolished in game.");
    return s;
}

void addRow(ui::Menu& m, int i, const std::string& value) {
    const Loc& l = g_locs[size_t(i)];
    m.action(displayName(l), describe(l), [i] { go(i); }).thing("place", l.id);
    if (!value.empty()) m.val([value] { return value; });
}

void searchPrompt() {
    ui::textInput("Search locations (name, street or area):", g_search, [](const std::string& s) {
        g_search = util::trim(s);
        g_kind = SEARCH;
        ui::refresh();
    });
}

void rebuildList(ui::Menu& m) {
    std::vector<int> idx;
    std::string q = util::lower(g_search);
    switch (g_kind) {
    case SUB:
        m.title = i18n::name("category", g_sub, g_sub);
        for (size_t i = 0; i < g_locs.size(); ++i) if (g_locs[i].region == g_region && g_locs[i].sub == g_sub) idx.push_back(int(i));
        break;
    case CAT:
        m.title = i18n::name("category", g_cat, g_cat);
        for (size_t i = 0; i < g_locs.size(); ++i) if (g_locs[i].cat == g_cat) idx.push_back(int(i));
        break;
    case INTERIORS:
        m.title = i18n::tr("Interiors");
        for (size_t i = 0; i < g_locs.size(); ++i) if (hasFlag(g_locs[i], "enterable")) idx.push_back(int(i));
        break;
    case SEARCH:
        m.title = i18n::tr("Search Locations");
        m.action("Search...", "Type part of a name, street or area, e.g. \"ocean beach\" or \"gas\".", [] { searchPrompt(); })
            .val([] { return g_search.empty() ? i18n::tr("(type)") : "\"" + g_search + "\""; });
        if (q.empty()) return;
        for (size_t i = 0; i < g_locs.size(); ++i) if (g_locs[i].key.find(q) != std::string::npos) idx.push_back(int(i));
        if (idx.empty()) { m.info("No matches", "Nothing in locations.txt matches that."); return; }
        break;
    case NEAREST: {
        m.title = i18n::tr("Nearest to You");
        const Vector3 me = game::coords(game::mover());
        std::vector<std::pair<float, int>> d;
        d.reserve(g_locs.size());
        for (size_t i = 0; i < g_locs.size(); ++i) {
            const Vector3 t = target(g_locs[i]);
            d.push_back({std::sqrt((t.x - me.x) * (t.x - me.x) + (t.y - me.y) * (t.y - me.y)), int(i)});
        }
        std::partial_sort(d.begin(), d.begin() + std::min<size_t>(40, d.size()), d.end());
        for (size_t k = 0; k < std::min<size_t>(40, d.size()); ++k)
            addRow(m, d[k].second, d[k].first < 1000.f ? util::fmt("%.0f m", d[k].first) : util::fmt("%.1f km", d[k].first / 1000.f));
        return;
    }
    case RECENT:
        m.title = i18n::tr("Recent");
        if (g_recent.empty()) { m.info("Nothing yet", "Places you teleport to this session show up here."); return; }
        for (int i : g_recent) addRow(m, i, i18n::name("category", g_locs[size_t(i)].sub, g_locs[size_t(i)].sub));
        return;
    }
    std::sort(idx.begin(), idx.end(), [](int a, int b) { return util::lower(g_locs[size_t(a)].name) < util::lower(g_locs[size_t(b)].name); });
    for (int i : idx)
        addRow(m, i, g_kind == SUB ? std::string() : i18n::name("category", g_locs[size_t(i)].sub, g_locs[size_t(i)].sub));
}

int countIf(const std::function<bool(const Loc&)>& f) {
    int n = 0;
    for (const Loc& l : g_locs) n += f(l) ? 1 : 0;
    return n;
}
}  // namespace

void load() {
    g_locs.clear(); g_regions.clear(); g_cats.clear(); g_subs.clear();
    std::vector<std::string> lines = util::readLines(dataPath());
    for (const std::string& l : addons::dataLines(3)) lines.push_back(l);  // ids "<addon id>:<id>", categories "Addon: Category"
    for (const std::string& raw : lines) {
        const std::string line = util::trim(raw);
        if (line.empty() || line[0] == '#') continue;
        std::vector<std::string> p = util::split(line, '|');
        if (p.size() < 9) continue;
        Loc l;
        l.id = util::trim(p[0]);
        l.x = strtof(p[1].c_str(), nullptr);
        l.y = strtof(p[2].c_str(), nullptr);
        l.z = strtof(p[3].c_str(), nullptr);
        l.region = util::trim(p[4]);
        l.sub = util::trim(p[5]);
        l.cat = util::trim(p[6]);
        l.flags = util::trim(p[7]);
        l.name = util::trim(p[8]);
        l.area = p.size() > 9 ? util::trim(p[9]) : "";
        if (l.name.empty() || !std::isfinite(l.x) || !std::isfinite(l.y)) continue;
        if (l.region.empty()) l.region = "Other";
        if (l.sub.empty()) l.sub = l.region;
        if (l.cat.empty()) l.cat = "Businesses & Other";
        l.key = util::lower(l.name + " " + l.area + " " + l.sub + " " + l.cat);
        if (std::find(g_regions.begin(), g_regions.end(), l.region) == g_regions.end()) g_regions.push_back(l.region);
        auto& subs = g_subs[l.region];
        if (std::find(subs.begin(), subs.end(), l.sub) == subs.end()) subs.push_back(l.sub);
        if (std::find(g_cats.begin(), g_cats.end(), l.cat) == g_cats.end()) g_cats.push_back(l.cat);
        g_locs.push_back(l);
    }
    for (auto& kv : g_subs) std::sort(kv.second.begin(), kv.second.end());
    std::sort(g_cats.begin(), g_cats.end());
    for (const std::string& raw : util::readLines(fixesPath())) {
        std::vector<std::string> p = util::split(util::trim(raw), '|');
        if (p.size() < 4 || p[0].empty() || p[0][0] == '#') continue;
        for (Loc& l : g_locs)
            if (l.id == util::trim(p[0])) {
                l.fixed = true;
                l.fx = strtof(p[1].c_str(), nullptr);
                l.fy = strtof(p[2].c_str(), nullptr);
                l.fz = strtof(p[3].c_str(), nullptr);
            }
    }
    calibrate();
    g_recent.clear();
    g_last = -1;
    util::log("locations: %zu loaded, %zu regions, %zu categories, %d checked in game", g_locs.size(), g_regions.size(), g_cats.size(), g_calPoints);
}

int menuId() { return g_root; }

bool teleportTo(const std::string& idOrName) {
    const std::string q = util::lower(util::trim(idOrName));
    for (size_t i = 0; i < g_locs.size(); ++i)
        if (util::lower(g_locs[i].id) == q || util::lower(g_locs[i].name) == q) return go(int(i));
    util::log("locations: no place \"%s\"", idOrName.c_str());
    return false;
}

std::string check(const std::string& category, int first, int count) {
    const std::string c = util::lower(category);
    std::vector<int> idx;
    for (size_t i = 0; i < g_locs.size(); ++i)
        if (c.empty() || util::lower(g_locs[i].cat).find(c) != std::string::npos || util::lower(g_locs[i].id) == c) idx.push_back(int(i));
    int ok = 0, water = 0, failed = 0, sank = 0, done = 0;
    long totalMs = 0;
    int slowest = 0;
    std::string slowName;
    for (size_t k = size_t(std::max(0, first)); k < idx.size() && done < count; ++k, ++done) {
        const Loc& l = g_locs[size_t(idx[k])];
        teleport::Request r;
        r.to = target(l);
        r.mode = (l.fixed || l.z > 1.f) ? teleport::Mode::Exact : teleport::Mode::Ground;
        r.label = l.name;
        r.remember = false;
        r.quiet = true;
        const teleport::Result res = teleport::land(r);
        // stand there a moment: did it hold?
        const double until = util::now() + 1.5;
        float lowest = 1e9f;
        while (util::now() < until) {
            lowest = std::min(lowest, game::coords(game::mover()).z);
            WAIT(0);
        }
        const bool held = res.ok && lowest > (res.water ? res.z - 12.f : res.ground - 3.f);
        if (res.ok) totalMs += res.ms;
        if (res.ms > slowest) { slowest = res.ms; slowName = l.name; }
        ok += held ? 1 : 0;
        water += held && res.water ? 1 : 0;
        failed += res.ok ? 0 : 1;
        sank += res.ok && !held ? 1 : 0;
        util::log("tpcheck: %d/%zu %s %s (%s): %s, ground %.1f, %d ms, lowest z %.1f", int(k) + 1, idx.size(), l.id.c_str(), l.name.c_str(),
                  l.cat.c_str(), !res.ok ? "NO GROUND (sent back)" : !held ? "SANK" : res.water ? "ok, water" : "ok", res.ground, res.ms, lowest);
    }
    return util::fmt("tpcheck \"%s\": %d checked: %d landed (%d in water), %d no ground, %d sank; average %d ms, slowest %d ms (%s)",
                     category.c_str(), done, ok, water, failed, sank, ok ? int(totalMs / std::max(1, done - failed)) : 0, slowest, slowName.c_str());
}

std::vector<Place> find(const std::string& query, const Vector3& from, size_t max) {
    const std::string q = util::lower(util::trim(query));
    std::vector<std::pair<float, size_t>> hits;
    for (size_t i = 0; i < g_locs.size(); ++i) {
        if (!q.empty() && g_locs[i].key.find(q) == std::string::npos) continue;
        const Vector3 t = target(g_locs[i]);
        hits.push_back({std::hypot(t.x - from.x, t.y - from.y), i});
    }
    const size_t n = std::min(max, hits.size());  // only the nearest are needed: no full sort of 1,400
    std::partial_sort(hits.begin(), hits.begin() + n, hits.end());
    std::vector<Place> out;
    for (size_t k = 0; k < n; ++k) out.push_back({displayName(g_locs[hits[k].second]), target(g_locs[hits[k].second])});
    return out;
}

std::vector<std::string> ids(const std::string& category) {
    std::vector<std::string> out;
    const std::string c = util::lower(category);
    for (const Loc& l : g_locs)
        if (c.empty() || util::lower(l.cat).find(c) != std::string::npos) out.push_back(l.id);
    return out;
}

int buildMenu() {
    g_root = ui::create("Locations", "locations");
    favorites::addKind("place", "Places", "Your favorite places from Locations: Enter teleports you there.", [](ui::Menu& m, const std::string& id) {
        for (size_t i = 0; i < g_locs.size(); ++i)
            if (g_locs[i].id == id) { addRow(m, int(i), i18n::name("category", g_locs[i].sub, g_locs[i].sub)); return true; }
        return false;
    });
    g_regionsMenu = ui::create("By Region", "locations_region");
    g_subMenu = ui::create("Region", "locations_region");
    g_catsMenu = ui::create("By Category", "locations_category");
    g_list = ui::create("Locations", "locations");
    search::addSource("Locations", [](ui::Menu& m, const std::string& q) {
        const std::string l = util::lower(util::trim(q));
        if (l.empty()) return;
        std::vector<int> idx;
        for (size_t i = 0; i < g_locs.size(); ++i)
            if (g_locs[i].key.find(l) != std::string::npos) idx.push_back(int(i));
        std::sort(idx.begin(), idx.end(), [](int a, int b) { return util::lower(g_locs[size_t(a)].name) < util::lower(g_locs[size_t(b)].name); });
        for (int i : idx) addRow(m, i, i18n::name("category", g_locs[size_t(i)].sub, g_locs[size_t(i)].sub));
    }, [](const std::string& q) {
        g_search = util::trim(q);
        g_kind = SEARCH;
        ui::push(g_list);
    });
    ui::get(g_list).rebuild = rebuildList;

    ui::get(g_regionsMenu).rebuild = [](ui::Menu& m) {
        for (const std::string& r : g_regions) {
            const std::string reg = r;
            const int n = countIf([&](const Loc& l) { return l.region == reg; });
            m.link(i18n::name("category", r, r), g_subMenu, util::fmt("%d places, by district or town.", n), [reg] { g_region = reg; });
            m.val([n] { return std::to_string(n); });
        }
    };
    ui::get(g_subMenu).rebuild = [](ui::Menu& m) {
        m.title = i18n::name("category", g_region, g_region);
        for (const std::string& s : g_subs[g_region]) {
            const std::string sub = s;
            const std::string reg = g_region;
            const int n = countIf([&](const Loc& l) { return l.region == reg && l.sub == sub; });
            m.link(i18n::name("category", s, s), g_list, util::fmt("%d places in %s.", n, i18n::name("category", s, s).c_str()), [sub] { g_sub = sub; g_kind = SUB; });
            m.val([n] { return std::to_string(n); });
        }
    };
    ui::get(g_catsMenu).rebuild = [](ui::Menu& m) {
        for (const std::string& c : g_cats) {
            const std::string cat = c;
            const int n = countIf([&](const Loc& l) { return l.cat == cat; });
            m.link(i18n::name("category", c, c), g_list, util::fmt("%d places, A to Z.", n), [cat] { g_cat = cat; g_kind = CAT; });
            m.val([n] { return std::to_string(n); });
        }
    };
    ui::get(g_root).rebuild = [](ui::Menu& m) {
        m.link("Search All Locations", g_list, "Find any of them by name, street or area.", [] { g_kind = SEARCH; })
            .link("Nearest to You", g_list, "The 40 closest places, with distances.", [] { g_kind = NEAREST; })
            .link("Recent", g_list, "Where you've teleported this session.", [] { g_kind = RECENT; })
            .link("By Region", g_regionsMenu, "Vice City and Vice Beach by district, the towns, the counties, the keys.")
            .link("By Category", g_catsMenu, "Hotels, food, shops, gas stations, transport, landmarks and more.")
            .link("Interiors", g_list, "Buildings with an interior. You land at the building (often the roof) until its spot is fixed.",
                  [] { g_kind = INTERIORS; })
            .val([] {
                static int n = 0;
                static double at = -1;
                if (at < 0 || util::now() - at >= 1.0) {
                    n = countIf([](const Loc& l) { return l.flags.find("enterable") != std::string::npos; });
                    at = util::now();
                }
                return std::to_string(n);
            })
            .action("Fix Last Location",
                    "Landed in the wrong place? Go to the right spot and press this: it becomes that place's exact "
                    "spot and improves every other place too.", [] {
                if (g_last < 0) return util::notify("Teleport to a location first");
                Loc& l = g_locs[size_t(g_last)];
                const Vector3 here = game::coords(game::mover());
                const Vector3 was = target(l);
                const float off = std::sqrt((here.x - was.x) * (here.x - was.x) + (here.y - was.y) * (here.y - was.y));
                const std::string shown = displayName(l);
                if (off > 1500.f) return util::notify("You're %.1f km from %s: go there first", off / 1000.f, shown.c_str());
                l.fixed = true;
                l.fx = here.x; l.fy = here.y; l.fz = here.z;
                saveFixes();
                calibrate();
                util::notify("%s fixed (%.0f m from the map position). %d checked place%s now calibrate the rest.", shown.c_str(), off,
                             g_calPoints, i18n::plural(g_calPoints));
            })
            .val([] { return g_last >= 0 ? displayName(g_locs[size_t(g_last)]) : std::string(); })
            .action("Clear Fix for Last Location", "Back to its map position.", [] {
                if (g_last < 0 || !g_locs[size_t(g_last)].fixed) return util::notify("The last location has no fix");
                g_locs[size_t(g_last)].fixed = false;
                saveFixes();
                calibrate();
                util::notify("Fix cleared");
            })
            .info("Accuracy", "How many places were checked in game and the average error on the rest. Positions: "
                  "GTA VI Landmarks Data by gtadb.org (CC BY 4.0).", [] {
                return g_calPoints ? util::fmt("%d checked, ~%.0f m", g_calPoints, g_calError) : i18n::tr("map positions");
            })
            .action("Reload Locations", "Re-read locations.txt and locations_fixes.txt.", [] {
                load();
                util::notify("%zu locations loaded", g_locs.size());
            })
            .info("Total", "Every place in locations.txt.", [] { return std::to_string(g_locs.size()); });
    };
    return g_root;
}
}  // namespace locations

// === KastCity Unit: freecam ===
namespace freecam {
namespace {
enum Mode { OFF, SCRIPTCAM, NOCLIP };
Mode g_mode = OFF;
bool g_wantOn = false, g_ghost = false, g_verified = false;
int g_cam = -1;
size_t g_candidate = 0;
std::vector<uint32_t> g_hashes;
double g_verifyAt = 0;
Vector3 g_pos, g_start;
float g_yaw = 0, g_pitch = 0;  // degrees
float g_speed = 1.0f, g_fov = 60.f;
Vector3 g_lastGpRot;
bool g_haveGpRot = false;
player::State g_preGhost;
const wchar_t* kStateFile = L"state.ini";

float stick(SHORT v) {
    float f = float(v) / 32767.f;
    return std::fabs(f) < 0.18f ? 0.f : f;
}
float lookStick(SHORT v) {
    const float f = std::clamp(float(v) / 32767.f, -1.f, 1.f), a = std::fabs(f);
    if (a < 0.15f) return 0.f;
    const float k = (a - 0.15f) / 0.85f;
    return std::copysign(k * (0.35f + 0.65f * k * k), f);
}
bool g_ownRightStick = false;  // the right stick is the freecam's (the game doesn't get it: pads::keepCameraPad)

void saveState(bool on) {
    util::Ini ini;
    ini.load(util::dataDir() + kStateFile);
    ini.seti("freecam_active", on ? 1 : 0);
    ini.seti("freecam_mode", int(g_mode));
    ini.save(util::dataDir() + kStateFile, "# KastCity runtime state (used to recover after a hot reload)\n");
}

float toGame(float deg) { return game::rotIsDegrees() ? deg : deg * 0.01745329252f; }
float toDeg(float v) { return game::rotIsDegrees() ? v : v * 57.2957795f; }
float wrap180(float a) {
    while (a > 180.f) a -= 360.f;
    while (a < -180.f) a += 360.f;
    return a;
}

void applyCam() {
    if (g_mode != SCRIPTCAM || g_cam < 0) return;
    CAM::SET_CAM_COORD(g_cam, g_pos, FALSE);
    CAM::SET_CAM_ROT(g_cam, game::vec(toGame(g_pitch), 0.f, toGame(g_yaw)), 2, FALSE);
    CAM::SET_CAM_FOV(g_cam, g_fov);
}

void destroyCam() {
    if (g_cam >= 0) {
        CAM::SET_CAM_ACTIVE(g_cam, FALSE);
        CAM::DESTROY_CAM(g_cam, FALSE);
    }
    g_cam = -1;
    CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
}

bool tryCandidate() {
    while (g_candidate < g_hashes.size()) {
        uint32_t h = g_hashes[g_candidate++];
        int cam = CAM::CREATE_CAMERA(h, FALSE);
        if (cam < 0) continue;
        g_cam = cam;
        CAM::SET_CAM_ACTIVE(g_cam, TRUE);
        applyCam();
        CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
        g_verifyAt = util::now() + 0.4;
        g_verified = false;
        util::log("freecam: trying camera type 0x%08X (handle %d)", h, cam);
        return true;
    }
    return false;
}

void enterNoclip() {
    g_mode = NOCLIP;
    Ped p = game::me();
    g_pos = game::coords(p);
    ENTITY::SET_ENTITY_COLLISION(p, FALSE, FALSE, FALSE);
    util::notify("Freecam: using no-clip mode (the script camera didn't render). Your character returns on exit.");
}

void start() {
    Ped p = game::me();
    if (!p.valid()) return;
    g_start = game::coords(p);
    Vector3 gp = CAM::GET_GAMEPLAY_CAM_COORD(), gr = CAM::GET_GAMEPLAY_CAM_ROT(2);
    g_pos = gp;
    g_yaw = toDeg(gr.z);
    g_pitch = toDeg(gr.x);
    g_haveGpRot = false;
    g_hashes.clear();
    util::Ini ini;
    ini.load(util::dataDir() + L"settings.ini");
    uint32_t saved = uint32_t(strtoul(ini.get("freecam_cam_hash", "0").c_str(), nullptr, 0));
    if (saved) g_hashes.push_back(saved);
    for (const char* n : {"DEFAULT_SCRIPTED_CAMERA", "DEFAULT_SCRIPTED_FLY_CAMERA"}) {
        uint32_t h = util::joaat(n);
        if (std::find(g_hashes.begin(), g_hashes.end(), h) == g_hashes.end()) g_hashes.push_back(h);
    }
    g_candidate = 0;
    g_mode = SCRIPTCAM;
    if (!ui::settings.experimental || !game::nativeOk(0x15B993B9A8320786ull) || !tryCandidate()) enterNoclip();
    saveState(true);
}

void stop() {
    Ped p = game::me();
    if (g_mode == SCRIPTCAM) {
        destroyCam();
        STREAMING::CLEAR_FOCUS();
    } else if (g_mode == NOCLIP && p.valid()) {
        ENTITY::SET_ENTITY_COLLISION(p, TRUE, TRUE, FALSE);
        game::teleport(p, g_start);
    }
    if (p.valid()) {
        if (!player::state().freeze) ENTITY::FREEZE_ENTITY_POSITION(p, FALSE);
        if (!player::state().invisible) ENTITY::SET_ENTITY_VISIBLE(p, TRUE);
    }
    g_mode = OFF;
    saveState(false);
}

void move(float dt) {
    // Look: follow the gameplay camera's rotation changes (mouse / right stick), plus arrow keys.
    Vector3 gr = CAM::GET_GAMEPLAY_CAM_ROT(2);
    if (g_haveGpRot) {
        g_yaw += wrap180(toDeg(gr.z) - toDeg(g_lastGpRot.z));
        g_pitch += toDeg(gr.x) - toDeg(g_lastGpRot.x);
    }
    g_lastGpRot = gr;
    g_haveGpRot = true;
    if (!ui::isOpen() && !phone::isTyping()) {
        float turn = 90.f * dt;
        if (ui::keyDown(VK_LEFT)) g_yaw += turn;
        if (ui::keyDown(VK_RIGHT)) g_yaw -= turn;
        if (ui::keyDown(VK_UP)) g_pitch += turn;
        if (ui::keyDown(VK_DOWN)) g_pitch -= turn;
    }
    g_yaw = wrap180(g_yaw);
    g_pitch = std::max(-89.f, std::min(89.f, g_pitch));

    // Move
    float fwd = 0, side = 0, up = 0;
    bool typing = ui::textInputActive() || phone::isTyping();
    if (!typing) {
        fwd += (ui::keyDown('W') ? 1.f : 0.f) - (ui::keyDown('S') ? 1.f : 0.f);
        side += (ui::keyDown('D') ? 1.f : 0.f) - (ui::keyDown('A') ? 1.f : 0.f);
        up += ((ui::keyDown(VK_SPACE) || ui::keyDown('E')) ? 1.f : 0.f) - ((ui::keyDown(VK_CONTROL) || ui::keyDown('Q')) ? 1.f : 0.f);
        if (ui::keyDown('Z')) g_fov = std::max(10.f, g_fov - 40.f * dt);
        if (ui::keyDown('X')) g_fov = std::min(120.f, g_fov + 40.f * dt);
    }
    util::Pad pad;
    if (util::padState(&pad)) {
        fwd += stick(pad.ly);
        side += stick(pad.lx);
        up += float(pad.rightTrigger) / 255.f - float(pad.leftTrigger) / 255.f;
        if (g_ownRightStick) {  // turn faster the wider the view
            const float k = g_fov / 60.f;
            g_yaw = wrap180(g_yaw - lookStick(pad.rx) * 150.f * k * dt);
            g_pitch = std::max(-89.f, std::min(89.f, g_pitch + lookStick(pad.ry) * 100.f * k * dt));
        }
    }
    fwd = std::max(-1.f, std::min(1.f, fwd));
    side = std::max(-1.f, std::min(1.f, side));
    up = std::max(-1.f, std::min(1.f, up));
    float mult = (ui::keyDown(VK_SHIFT) ? 4.f : 1.f) * (ui::keyDown(VK_MENU) ? 0.25f : 1.f);
    float v = 10.f * g_speed * mult * dt;
    const float k = 0.01745329252f;
    Vector3 f = game::vec(-std::sin(g_yaw * k) * std::cos(g_pitch * k), std::cos(g_yaw * k) * std::cos(g_pitch * k), std::sin(g_pitch * k));
    Vector3 r = game::vec(std::cos(g_yaw * k), std::sin(g_yaw * k), 0.f);
    g_pos.x += (f.x * fwd + r.x * side) * v;
    g_pos.y += (f.y * fwd + r.y * side) * v;
    g_pos.z += (f.z * fwd + up) * v;
}
}  // namespace

bool active() { return g_mode != OFF; }
bool ghostOn() { return g_ghost; }
bool position(Vector3* out) {
    if (g_mode == OFF) return false;
    *out = g_mode == NOCLIP ? game::coords(game::me()) : g_pos;
    return true;
}

void setActive(bool on) { g_wantOn = on; }

void ghost(bool on) {
    if (on == g_ghost) return;
    player::State& s = player::state();
    if (on) {
        g_preGhost = s;
        s.freeze = s.invisible = s.everyoneIgnore = s.policeIgnore = true;
        g_ghost = true;
        g_wantOn = true;
        util::notify("Ghost Observer on: frozen, invisible, ignored, freecam");
    } else {
        player::State ghostState = s;
        s.freeze = g_preGhost.freeze;
        s.invisible = g_preGhost.invisible;
        s.everyoneIgnore = g_preGhost.everyoneIgnore;
        s.policeIgnore = g_preGhost.policeIgnore;
        player::applyOffs(ghostState);
        g_ghost = false;
        g_wantOn = false;
        util::notify("Ghost Observer off");
    }
}

void recoverAfterReload() {
    util::Ini ini;
    if (!ini.load(util::dataDir() + kStateFile) || ini.geti("freecam_active", 0) == 0) return;
    // The plugin was unloaded (hot reload or crash) while flying: give the player back a normal camera.
    CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
    STREAMING::CLEAR_FOCUS();
    Ped p = game::me();
    if (p.valid()) {
        ENTITY::SET_ENTITY_COLLISION(p, TRUE, TRUE, FALSE);
        ENTITY::FREEZE_ENTITY_POSITION(p, FALSE);
        ENTITY::SET_ENTITY_VISIBLE(p, TRUE);
    }
    saveState(false);
    util::log("recovered the camera after an unload during freecam");
}

int buildMenu() {
    int id = ui::create("Creator & Freecam", "creator_freecam");
    ui::get(id)
        .toggle("Ghost Observer Mode", &g_ghost,
                "One click: freeze + invisible + everyone and police ignore you + detached freecam. Hotkey: Settings > Hotkeys (End unless changed).",
                [] { bool want = g_ghost; g_ghost = !want; ghost(want); })
        .noSave()  // Ghost Observer and the freecam never come back by themselves (Remember Options)
        .toggle("Detached Freecam", &g_wantOn,
                "Fly the camera while your character stays put. WASD move, Space / Ctrl up and down, Shift fast, "
                "mouse look, Z / X zoom. Pad: sticks and triggers.")
        .noSave()
        .real("Flight Speed", &g_speed, 0.1f, 10.0f, 0.1f, "%.1fx", "Base speed 10 m/s times this. Hold to scroll fast.")
        .real("FOV", &g_fov, 10.f, 120.f, 1.f, "%.0f\xC2\xB0", "Freecam field of view (Z / X while flying).")
        .action("Move Player to Camera", "Teleport your character to where the camera is.", [] {
            Vector3 p;
            if (!position(&p)) return util::notify("Freecam is off");
            bool was = g_mode == NOCLIP;
            if (!was) bookmarks::rememberSpot();  // in no-clip your own spot is already the camera
            game::teleport(game::me(), p);
            if (was) g_start = p;  // no-clip returns you to the start on exit: make that here
            util::notify("Moved to the camera");
        })
        .info("Camera Mode", "Script camera (detached) or no-clip fallback.", [] {
            return i18n::tr(g_mode == OFF ? std::string("off") : g_mode == SCRIPTCAM ? (g_verified ? "script camera" : "checking...") : "no-clip");
        });
    return id;
}

void tick(double now, float dt) {
    // Hotkey (Settings > Hotkeys; End unless changed) toggles Ghost Observer.
    if (ui::hotkeyPressed(ui::Hotkey::Ghost)) ghost(!g_ghost);

    if (g_wantOn && g_mode == OFF) start();
    if (!g_wantOn && g_mode != OFF) stop();
    if (g_mode == OFF) return;

    Ped p = game::me();
    if (!p.valid()) return;
    pads::block(VH_BLOCK_KEYBOARD);  // WASD must not walk the character
    // no-clip fallback looks through the game's camera, so that keeps the right stick.
    pads::keepCameraPad(g_mode == SCRIPTCAM);
    g_ownRightStick = g_mode == SCRIPTCAM && pads::cameraPadKept();
    ENTITY::FREEZE_ENTITY_POSITION(p, TRUE);
    move(dt);

    if (g_mode == SCRIPTCAM) {
        applyCam();
        STREAMING::SET_FOCUS_POS_AND_VEL(g_pos, game::vec(0, 0, 0));  // stream the world around the camera
        if (!g_verified && now >= g_verifyAt) {
            Vector3 rc = CAM::GET_FINAL_RENDERED_CAM_COORD();
            if (CAM::IS_CAM_RENDERING(g_cam) || game::dist(rc, g_pos) < 2.0f) {
                g_verified = true;
                util::Ini ini;
                ini.load(util::dataDir() + L"settings.ini");
                ini.set("freecam_cam_hash", util::fmt("0x%08X", g_hashes[g_candidate - 1]));
                ini.save(util::dataDir() + L"settings.ini", nullptr);
                util::log("freecam: camera type 0x%08X renders", g_hashes[g_candidate - 1]);
            } else {
                CAM::SET_CAM_ACTIVE(g_cam, FALSE);
                CAM::DESTROY_CAM(g_cam, FALSE);
                g_cam = -1;
                if (!tryCandidate()) {
                    CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
                    STREAMING::CLEAR_FOCUS();
                    enterNoclip();
                    saveState(true);
                }
            }
        }
    } else {  // NOCLIP
        ENTITY::SET_ENTITY_VISIBLE(p, FALSE);
        ENTITY::SET_ENTITY_COLLISION(p, FALSE, FALSE, FALSE);
        game::teleport(p, g_pos);
    }
}

void drawHud() {
    if (g_mode == OFF || ui::hidden() || ui::isOpen()) return;
    std::string s = util::fmt("FREECAM %s   speed %.1fx   FOV %.0f   |   WASD move  Space/Ctrl up/down  Shift fast  Z/X zoom  %s exit ghost",
                              g_mode == NOCLIP ? i18n::tr("(no-clip)").c_str() : "", g_speed, g_fov, ui::keyName(ui::hotkey(ui::Hotkey::Ghost)).c_str());
    float w = float(util::utf8Len(s)) * 0.0125f * 0.56f / ui::winAspect() + ui::PX(24);
    ui::rect(0.5f - w * 0.5f, 0.955f, w, ui::PY(24), 0x0A0713B0);
    ui::rect(0.5f - w * 0.5f, 0.955f, w, ui::PY(2), ui::accent());
    ui::text(s, 0.5f, 0.955f + ui::PY(13), 0.0125f, 0xE9E4F5FF, 1);
}

}  // namespace freecam

// === KastCity Unit: noclip ===
namespace noclip {
namespace {
bool g_want = false;          // the toggle / hotkey
bool g_on = false;            // the effect is applied to g_ent
Entity g_ent;                 // what we fly: the vehicle you're using, or you
Ped g_ped;                    // you, when g_ent is a vehicle (made see-through too)
Vector3 g_pos, g_last;        // where we want it / where we last put it
float g_speed = 1.0f;         // times 10 m/s
int g_transp = 60;            // percent
bool g_loaded = false;
double g_nextAlpha = 0;
bool g_logged = false;
// After switching off: keep the last flown entities invincible until they land (or 8 s pass).
Entity g_landEnt;
Ped g_landPed;
double g_landUntil = 0;
const wchar_t* kStateFile = L"state.ini";

float stick(SHORT v) {
    float f = float(v) / 32767.f;
    return std::fabs(f) < 0.18f ? 0.f : f;
}

void loadPrefs() {
    if (g_loaded) return;
    g_loaded = true;
    util::Ini ini;
    ini.load(util::dataDir() + L"settings.ini");
    g_speed = std::max(0.1f, std::min(10.f, ini.getf("noclip_speed", g_speed)));
    g_transp = std::max(0, std::min(100, ini.geti("noclip_transparency", g_transp)));
}
void savePrefs() {
    util::Ini ini;
    ini.load(util::dataDir() + L"settings.ini");
    ini.setf("noclip_speed", g_speed);
    ini.seti("noclip_transparency", g_transp);
    ini.save(util::dataDir() + L"settings.ini", nullptr);
}
void saveState(bool on) {
    util::Ini ini;
    ini.load(util::dataDir() + kStateFile);
    ini.seti("noclip_active", on ? 1 : 0);
    ini.save(util::dataDir() + kStateFile, "# KastCity runtime state (used to recover after a hot reload)\n");
}

float toRad(float v) { return game::rotIsDegrees() ? v * 0.01745329252f : v; }

void setAlpha(const Entity& e) {
    if (!game::exists(e)) return;
    if (g_transp <= 0) ENTITY::RESET_ENTITY_ALPHA(e);
    else ENTITY::SET_ENTITY_ALPHA(e, int(255.f * (1.f - float(g_transp) / 100.f) + 0.5f), FALSE);
}

// Undo everything noclip did to one entity. `ped`: it's your character.
void release(const Entity& e, bool ped) {
    if (!game::exists(e)) return;
    ENTITY::RESET_ENTITY_ALPHA(e);
    ENTITY::SET_ENTITY_COLLISION(e, TRUE, TRUE, FALSE);
    if (!ped || !player::state().freeze) ENTITY::FREEZE_ENTITY_POSITION(e, FALSE);
    ENTITY::SET_ENTITY_VELOCITY(e, game::vec(0, 0, 0));
}

void grab(const Entity& e, const Ped& pedInside) {
    g_ent = e;
    g_ped = pedInside;
    g_pos = g_last = game::coords(e);
    ENTITY::SET_ENTITY_COLLISION(e, FALSE, FALSE, FALSE);
    ENTITY::FREEZE_ENTITY_POSITION(e, TRUE);
    ENTITY::SET_ENTITY_INVINCIBLE(e, TRUE);
    setAlpha(e);
    if (pedInside.valid()) {
        ENTITY::SET_ENTITY_INVINCIBLE(pedInside, TRUE);
        setAlpha(pedInside);
    }
    g_nextAlpha = util::now() + 0.5;
}

// Let go of the current entity; it keeps invincibility until it lands.
void letGo() {
    bool vehicle = g_ped.valid();
    release(g_ent, !vehicle);
    if (vehicle) ENTITY::RESET_ENTITY_ALPHA(g_ped);
    g_landEnt = g_ent;
    g_landPed = g_ped;
    g_landUntil = util::now() + 8.0;
    g_ent = Entity{};
    g_ped = Ped{};
}

void start() {
    Ped me = game::me();
    if (!me.valid()) return;
    loadPrefs();
    Vehicle v = game::vehicle();
    if (v.valid()) grab(v, me);
    else grab(me, Ped{});
    g_on = true;
    saveState(true);
}

void stop() {
    if (!g_on) return;
    letGo();
    g_on = false;
    saveState(false);
}

void endLanding(double now) {
    if (!g_landUntil) return;
    bool airborne = game::exists(g_landEnt) && ENTITY::IS_ENTITY_IN_AIR(g_landEnt);
    if (airborne && now < g_landUntil) return;
    // Back to normal damage. God Mode / Indestructible put theirs back on their next half-second tick.
    if (game::exists(g_landEnt) && !(g_landEnt == game::me() && player::state().god)) ENTITY::SET_ENTITY_INVINCIBLE(g_landEnt, FALSE);
    if (game::exists(g_landPed) && !player::state().god) ENTITY::SET_ENTITY_INVINCIBLE(g_landPed, FALSE);
    g_landEnt = Entity{};
    g_landPed = Ped{};
    g_landUntil = 0;
}

void fly(double now, float dt) {
    // Something else moved it (a teleport, a bookmark, a script): carry on from there.
    Vector3 at = game::coords(g_ent);
    if (game::dist(at, g_last) > 3.0f) g_pos = at;

    Vector3 gr = CAM::GET_GAMEPLAY_CAM_ROT(2);
    const float yaw = toRad(gr.z), pitch = toRad(gr.x);
    float fwd = 0, side = 0, up = 0;
    // The menu doesn't use these keys or the sticks, so you can fly with it open (not while typing in it).
    if (!ui::textInputActive() && !phone::isTyping()) {
        fwd += (ui::keyDown('W') ? 1.f : 0.f) - (ui::keyDown('S') ? 1.f : 0.f);
        side += (ui::keyDown('D') ? 1.f : 0.f) - (ui::keyDown('A') ? 1.f : 0.f);
        up += ((ui::keyDown(VK_SPACE) || ui::keyDown('E')) ? 1.f : 0.f) - ((ui::keyDown(VK_CONTROL) || ui::keyDown('Q')) ? 1.f : 0.f);
    }
    util::Pad pad;
    if (util::padState(&pad)) {
        fwd += stick(pad.ly);
        side += stick(pad.lx);
        up += float(pad.rightTrigger) / 255.f - float(pad.leftTrigger) / 255.f;
    }
    fwd = std::max(-1.f, std::min(1.f, fwd));
    side = std::max(-1.f, std::min(1.f, side));
    up = std::max(-1.f, std::min(1.f, up));
    const float mult = (ui::keyDown(VK_SHIFT) ? 4.f : 1.f) * (ui::keyDown(VK_MENU) ? 0.25f : 1.f);
    const float v = 10.f * g_speed * mult * dt;
    // Forward follows where the camera looks (pitch included), strafing stays level.
    const Vector3 f = game::vec(-std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), std::sin(pitch));
    const Vector3 r = game::vec(std::cos(yaw), std::sin(yaw), 0.f);
    g_pos.x += (f.x * fwd + r.x * side) * v;
    g_pos.y += (f.y * fwd + r.y * side) * v;
    g_pos.z += (f.z * fwd + up) * v;

    ENTITY::FREEZE_ENTITY_POSITION(g_ent, TRUE);
    ENTITY::SET_ENTITY_COLLISION(g_ent, FALSE, FALSE, FALSE);
    // SET_ENTITY_COORDS, as the freecam's no-clip fallback (tested in game); _NO_OFFSET didn't move you.
    game::teleport(g_ent, g_pos);
    ENTITY::SET_ENTITY_HEADING(g_ent, yaw);
    g_last = game::coords(g_ent);  // where the game says it is now, so a pivot offset isn't taken for a teleport
    if (!g_logged && (fwd != 0 || side != 0 || up != 0)) {  // once per session: does moving work?
        g_logged = true;
        util::log("noclip: moving: wanted %.1f %.1f %.1f, now at %.1f %.1f %.1f (was %.1f %.1f %.1f)", g_pos.x, g_pos.y,
                  g_pos.z, g_last.x, g_last.y, g_last.z, at.x, at.y, at.z);
    }
    if (now >= g_nextAlpha) {  // game scripts can reset these; cheap to put back twice a second
        g_nextAlpha = now + 0.5;
        setAlpha(g_ent);
        ENTITY::SET_ENTITY_INVINCIBLE(g_ent, TRUE);
        if (g_ped.valid()) {
            setAlpha(g_ped);
            ENTITY::SET_ENTITY_INVINCIBLE(g_ped, TRUE);
        }
    }
}
}  // namespace

bool active() { return g_on; }

void setActive(bool on) {
    if (on && freecam::active()) {
        g_want = false;
        return util::notify("Turn the freecam off first");
    }
    g_want = on;
}

void off() {
    g_want = false;
    stop();
}

void toggleRow(ui::Menu& m) {
    loadPrefs();
    m.toggle("Noclip", &g_want,
             "Fly through anything, on foot or in a vehicle. WASD moves where you look, Space / Ctrl up and down, "
             "Shift fast. Turn it off to drop where you are.",
             [] { setActive(g_want); })
        .noSave()  // never switched on by itself at a game start (Remember Options)
        .real("Noclip Speed", &g_speed, 0.1f, 10.0f, 0.1f, "%.1fx", "Base speed 10 m/s times this. Shift x4, Alt x0.25.", [] { savePrefs(); })
        .integer("Noclip Transparency", &g_transp, 0, 100, 10, "%d%%", "How see-through you and your vehicle are while flying. 0: solid.", [] {
            savePrefs();
            if (g_on) g_nextAlpha = 0;
        });
    settingsm::hotkeyRow(m, ui::Hotkey::Noclip, "Noclip Hotkey");
}

void tick(double now, float dt) {
    if (ui::hotkeyPressed(ui::Hotkey::Noclip)) {
        setActive(!g_want);
        if (!freecam::active()) util::notify(g_want ? "Noclip on" : "Noclip off");
    }
    if (g_want && freecam::active()) {  // the freecam (or Ghost Observer) took over
        g_want = false;
        util::notify("Noclip off: the freecam is on");
    }
    endLanding(now);
    if (g_want && !g_on) start();
    if (!g_want && g_on) stop();
    if (!g_on) return;

    Ped me = game::me();
    if (!me.valid()) return;
    if (ENTITY::IS_ENTITY_DEAD(me)) return off();
    // You got into or out of a vehicle (spawned inside one, switched character): fly the new one.
    Vehicle v = game::vehicle();
    Entity want = v.valid() ? v : me;
    if (want != g_ent || !game::exists(g_ent)) {
        letGo();
        if (v.valid()) grab(v, me);
        else grab(me, Ped{});
    }
    pads::block(VH_BLOCK_KEYBOARD | (ui::isOpen() ? VH_BLOCK_PAD_NAV : 0));  // WASD must not walk or drive
    fly(now, dt);
}

void drawHud() {
    if (!g_on || ui::hidden() || ui::isOpen()) return;
    std::string s = util::fmt("NOCLIP   speed %.1fx   |   WASD move  Space/Ctrl up/down  Shift fast  Alt slow  %s exit",
                              g_speed, ui::keyName(ui::hotkey(ui::Hotkey::Noclip)).c_str());
    float w = float(util::utf8Len(s)) * 0.0125f * 0.56f / ui::winAspect() + ui::PX(24);
    ui::rect(0.5f - w * 0.5f, 0.955f, w, ui::PY(24), 0x0A0713B0);
    ui::rect(0.5f - w * 0.5f, 0.955f, w, ui::PY(2), ui::accent());
    ui::text(s, 0.5f, 0.955f + ui::PY(13), 0.0125f, 0xE9E4F5FF, 1);
}

void recoverAfterReload() {
    util::Ini ini;
    if (!ini.load(util::dataDir() + kStateFile) || ini.geti("noclip_active", 0) == 0) return;
    // Unloaded (hot reload or crash) while flying: give back collision, movement and full opacity.
    Ped me = game::me();
    Vehicle v = game::vehicle();
    if (v.valid()) {
        release(v, false);
        ENTITY::SET_ENTITY_INVINCIBLE(v, FALSE);
    }
    if (me.valid()) {
        release(me, true);
        if (!player::state().god) ENTITY::SET_ENTITY_INVINCIBLE(me, FALSE);
    }
    saveState(false);
    util::log("recovered after an unload during noclip");
}
}  // namespace noclip
