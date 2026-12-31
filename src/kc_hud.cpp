// KastCity - menu engine: theme, drawing, navigation, input, text entry.
//
// Input comes from ViceHook's keyboard handler, not GetAsyncKeyState: while a plugin blocks the game's
// input, ViceHook's GetAsyncKeyState hook answers "nothing pressed" to every caller except ViceHook
// itself (vicehook/src/input.cpp), plugins included. The handler is fed from the real key state, only
// while the game window has focus, once per game frame.
//
//
// page (Search All), and kept from everything else while open (the game window's key messages too); rows named by where
// they are (RowRef, each page's chain of links) for Favorites and Search All; / and = as the menu's keys.
#include "kastcity.h"
#include "kc_services.h"
#include "phone.h"
#include <atomic>
#include <cctype>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <initializer_list>
#include <iterator>
#include <sstream>

#include <deque>
#include <fstream>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <mutex>

namespace ui {

Settings settings;

// ---------------------------------------------------------------------------------------------
//  Theme
// ---------------------------------------------------------------------------------------------
namespace {
constexpr uint32_t WithA(uint32_t c, uint32_t a) { return (c & 0xFFFFFF00u) | (a & 0xFFu); }

uint32_t LerpColor(uint32_t a, uint32_t b, float t) {
    uint32_t out = 0;
    for (int sh = 0; sh <= 24; sh += 8) {
        float ca = float((a >> sh) & 0xFF), cb = float((b >> sh) & 0xFF);
        out |= uint32_t(ca + (cb - ca) * t + 0.5f) << sh;
    }
    return out;
}

using Accent = kc::Palette;
const Accent kAccents[] = {
    kc::kPalettes[0], kc::kPalettes[1], kc::kPalettes[2],
    kc::kPalettes[3], kc::kPalettes[4], kc::kPalettes[5],
};

// Everything a theme file (KastCity\themes\*.ini) can set. X(variable, default, key in the theme file).
// The built-in themes use these defaults; a custom theme starts from them and overrides what it lists.
#define KASTCITY_THEME_COLORS(X) \
    X(BannerTop, 0x2A1450FF, "banner_top") X(BannerBottom, 0x0F0A1CFF, "banner_bottom") \
    X(TitleBar, 0x0A0713F5, "title_bar") X(CrumbBar, 0x140E22F0, "breadcrumb") X(Panel, 0x0E0A17E0, "panel") \
    X(RowStripe, 0xFFFFFF07, "row_stripe") X(DescBg, 0x0A0712F0, "description") X(FooterBg, 0x07050DF5, "footer") \
    X(Track, 0xFFFFFF16, "scrollbar") X(Text, 0xE9E4F5FF, "text") X(TextSel, 0xFFFFFFFF, "text_selected") \
    X(TextDim, 0xA59CBDFF, "text_dim") X(TextMuted, 0x6E6585FF, "text_muted") X(Shadow, 0x000000B0, "text_shadow") \
    X(On, 0x3CF5BEFF, "toggle_on") X(Off, 0x857C99FF, "toggle_off") X(TrackOff, 0x2C2639FF, "toggle_track") \
    X(Exp, 0xFFB547FF, "badge_exp") X(NA, 0x7A7290FF, "badge_na") X(Border, 0x00000000, "border_color") \
    X(New, 0x00000000, "badge_new") /* 0: the theme's accent */ \
    X(Sel, 0x00000000, "selection_color") X(Glow, 0x00000000, "glow_color")
#define KASTCITY_THEME_SIZES(X) \
    X(BannerH, 0.088f, "banner_height") X(TitleH, 0.036f, "title_height") X(CrumbH, 0.024f, "breadcrumb_height") \
    X(RowH, 0.0335f, "row_height") X(PadX, 0.012f, "padding") X(FooterRowH, 0.021f, "footer_row_height") \
    X(TextTitle, 0.022f, "text_title") X(TextRow, 0.0180f, "text_row") X(TextDesc, 0.0150f, "text_description") \
    X(TextSmall, 0.0135f, "text_small") X(TextFooter, 0.0125f, "text_footer") X(BorderPx, 0.f, "border_width") \
    X(GlowPx, 0.f, "glow_size")
namespace th {
#define X(v, d, k) uint32_t v = d;
KASTCITY_THEME_COLORS(X)
#undef X
#define X(v, d, k) float v = d;
KASTCITY_THEME_SIZES(X)
#undef X
int MaxVisible = 16;
constexpr float SliderBoxW = 0.076f, ListBoxW = 0.104f;
constexpr float TitleAspect = 1024.0f / 128.0f;   // KastCity\titles\*.png canvas
// Segoe UI (ViceHook's overlay font): baseline 1.079 em below the box top, cap height 0.70 em.
constexpr float CapCentre = 0.74f;
}  // namespace th
}  // namespace

const char* const kAccentNames[] = {"KastCity Cyber", "Vice Violet", "Neon Pulse", "Ocean Drive", "Sunset Gold", "Emerald VIP"};
const int kAccentCount = 6;

// ---- custom themes: KastCity\themes\*.ini (see themes\README.txt) ----
namespace {
struct CustomTheme { std::string file, name; };  // file: "x.ini" in themes\, or "<addon id>/x.ini" in the addon's own themes folder
std::vector<CustomTheme> g_custom;
int g_applied = -1;                 // settings.accent the th:: values were last built for
std::string g_appliedFile;
FILETIME g_appliedTime{};
double g_nextWatch = 0;
uint32_t g_acc = 0, g_acc2 = 0;
struct ThemeLook {
    bool snow = false, candy = false, stripes = true, bannerLines = true, site = true, version = true,
         pageTitles = true, selBar = true;
    int logo = -1, banner = -1, background = -1, selection = -1, description = -1, footer = -1;
    float logoAspect = 1.f, logoScale = 1.f, bannerAlpha = 1.f, backgroundAlpha = 1.f, selectionAlpha = 1.f;
};
ThemeLook g_look;
std::map<std::string, int> g_texCache;
std::wstring themesDir() { return util::dataDir() + L"themes\\"; }
// Where a theme file (and the images next to it) lives.
std::wstring themeDirOf(const std::string& file) {
    const size_t s = file.find('/');
    return s == std::string::npos ? themesDir() : util::dataDir() + L"addons\\" + util::toWide(file.substr(0, s)) + L"\\themes\\";
}
std::wstring themePathOf(const std::string& file) {
    const size_t s = file.find('/');
    return themeDirOf(file) + util::toWide(s == std::string::npos ? file : file.substr(s + 1));
}
std::wstring g_imageDir;  // the applied theme's folder: its images are found there

bool parseColor(std::string v, uint32_t* out) {
    v = util::trim(v);
    if (v.empty()) return false;
    if (v[0] == '#') {
        v = v.substr(1);
        if (v.size() != 6 && v.size() != 8) return false;
        for (char c : v) if (!isxdigit(uint8_t(c))) return false;
        uint32_t x = uint32_t(strtoul(v.c_str(), nullptr, 16));
        *out = v.size() == 6 ? (x << 8 | 0xFF) : x;
        return true;
    }
    int c[4] = {0, 0, 0, 255}, n = 0;  // r, g, b[, a]
    for (const std::string& part : util::split(v, ','))
        if (n < 4) c[n++] = std::max(0, std::min(255, atoi(util::trim(part).c_str())));
    if (n < 3) return false;
    *out = uint32_t(c[0]) << 24 | uint32_t(c[1]) << 16 | uint32_t(c[2]) << 8 | uint32_t(c[3]);
    return true;
}
float pngAspect(const std::wstring& path) {
    unsigned char h[24] = {};
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) return 0.f;
    fread(h, 1, sizeof(h), f);
    fclose(f);
    auto be = [&](int o) { return float(uint32_t(h[o]) << 24 | uint32_t(h[o + 1]) << 16 | uint32_t(h[o + 2]) << 8 | h[o + 3]); };
    return be(20) > 0.f ? be(16) / be(20) : 0.f;
}
int themeImage(const util::Ini& ini, const char* key, float* aspect = nullptr) {
    std::string v = util::trim(ini.get(key));
    if (v.empty()) return -1;
    std::wstring path = (g_imageDir.empty() ? themesDir() : g_imageDir) + util::toWide(v);
    if (aspect) *aspect = pngAspect(path);
    auto it = g_texCache.find(util::toUtf8(path));
    if (it != g_texCache.end()) return it->second;
    int t = util::fileExists(path) ? createTexture(util::toUtf8(path).c_str()) : -1;
    if (t < 0) util::log("theme: image %s not found or not a PNG", v.c_str());
    g_texCache[util::toUtf8(path)] = t;
    return t;
}
bool fileTime(const std::wstring& p, FILETIME* t) {
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &d)) return false;
    *t = d.ftLastWriteTime;
    return true;
}

// Build th:: and the accents for settings.accent: a built-in theme, or a file in themes\.
void applyTheme() {
    const int idx = settings.accent;
#define X(v, d, k) th::v = d;
    KASTCITY_THEME_COLORS(X)
    KASTCITY_THEME_SIZES(X)
#undef X
    th::MaxVisible = 16;
    g_look = ThemeLook{};
    g_appliedFile.clear();
    g_applied = idx;
    if (idx < kAccentCount) {
        const Accent& a = kAccents[std::max(0, idx)];
        g_acc = a.primary;
        g_acc2 = a.secondary;
        return;
    }
    if (idx - kAccentCount >= int(g_custom.size())) {  // the file went away
        settings.accent = g_applied = 0;
        g_acc = kAccents[0].primary;
        g_acc2 = kAccents[0].secondary;
        return;
    }
    const CustomTheme& ct = g_custom[size_t(idx - kAccentCount)];
    const std::wstring path = themePathOf(ct.file);
    g_imageDir = themeDirOf(ct.file);
    util::Ini ini;
    ini.load(path);
    g_appliedFile = ct.file;
    fileTime(path, &g_appliedTime);
    // base: a built-in theme to start from (its accents; Christmas also brings snow and the candy cane)
    int base = 0;
    const std::string b = util::lower(util::trim(ini.get("base")));
    for (int i = 0; i < kAccentCount; ++i)
        if (!b.empty() && util::lower(kAccents[i].name).find(b) == 0) base = i;
    g_acc = kAccents[base].primary;
    g_acc2 = kAccents[base].secondary;
    parseColor(ini.get("accent"), &g_acc);
    parseColor(ini.get("accent2"), &g_acc2);
#define X(v, d, k) parseColor(ini.get(k), &th::v);
    KASTCITY_THEME_COLORS(X)
#undef X
    const float textScale = std::max(0.5f, std::min(2.f, ini.getf("text_scale", 1.f)));
    const float sizeScale = std::max(0.5f, std::min(2.f, ini.getf("size_scale", 1.f)));
#define X(v, d, k) th::v = std::max(0.f, std::min(0.3f, ini.getf(k, th::v)));
    KASTCITY_THEME_SIZES(X)
#undef X
    for (float* t : {&th::TextTitle, &th::TextRow, &th::TextDesc, &th::TextSmall, &th::TextFooter}) *t *= textScale;
    for (float* t : {&th::BannerH, &th::TitleH, &th::CrumbH, &th::RowH, &th::FooterRowH}) *t *= sizeScale;
    th::MaxVisible = std::max(4, std::min(20, ini.geti("rows_visible", th::MaxVisible)));
    auto flag = [&](const char* k, bool* v) { *v = ini.geti(k, *v ? 1 : 0) != 0; };
    flag("snow", &g_look.snow);
    flag("candy_cane", &g_look.candy);
    flag("row_stripes", &g_look.stripes);
    flag("banner_lines", &g_look.bannerLines);
    flag("show_site", &g_look.site);
    flag("show_version", &g_look.version);
    flag("page_title_images", &g_look.pageTitles);
    flag("selection_bar", &g_look.selBar);
    g_look.logo = themeImage(ini, "logo_image", &g_look.logoAspect);
    g_look.banner = themeImage(ini, "banner_image");
    g_look.background = themeImage(ini, "background_image");
    g_look.selection = themeImage(ini, "selection_image");
    g_look.description = themeImage(ini, "description_image");
    g_look.footer = themeImage(ini, "footer_image");
    g_look.logoScale = std::max(0.2f, std::min(1.5f, ini.getf("logo_scale", 1.f)));
    g_look.bannerAlpha = std::max(0.f, std::min(1.f, ini.getf("banner_image_opacity", 1.f)));
    g_look.backgroundAlpha = std::max(0.f, std::min(1.f, ini.getf("background_image_opacity", 1.f)));
    g_look.selectionAlpha = std::max(0.f, std::min(1.f, ini.getf("selection_image_opacity", 1.f)));
    // Opening the menu re-reads the theme (reloadThemes): only a different file, or the same file saved again, is news.
    static std::string s_loggedFile;
    static FILETIME s_loggedTime{};
    if (s_loggedFile != ct.file || CompareFileTime(&s_loggedTime, &g_appliedTime) != 0) {
        s_loggedFile = ct.file;
        s_loggedTime = g_appliedTime;
        util::log("theme: %s (%s) applied", ct.name.c_str(), ct.file.c_str());
    }
}
void ensureTheme() {
    if (g_applied != settings.accent) applyTheme();
}
void watchTheme() {  // drawMenu only
    // Live editing: save the theme file and it's re-read within a second.
    const double now = util::now();
    if (g_appliedFile.empty() || now < g_nextWatch) return;
    g_nextWatch = now + 1.0;
    FILETIME t;
    if (fileTime(themePathOf(g_appliedFile), &t) && CompareFileTime(&t, &g_appliedTime) != 0) {
        g_texCache.clear();  // images may have changed too (the old textures stay with ViceHook)
        applyTheme();
    }
}
}  // namespace

std::vector<std::string> themeNames() {
    std::vector<std::string> v(kAccentNames, kAccentNames + kAccentCount);
    for (const CustomTheme& t : g_custom) v.push_back(t.name);
    return v;
}
int themeCount() { return kAccentCount + int(g_custom.size()); }
std::string themeFile(int idx) { return idx >= kAccentCount && idx < themeCount() ? g_custom[size_t(idx - kAccentCount)].file : ""; }
int themeByFile(const std::string& file) {
    for (size_t i = 0; i < g_custom.size(); ++i)
        if (util::lower(g_custom[i].file) == util::lower(file)) return kAccentCount + int(i);
    return -1;
}
static void refreshThemeLists(const std::vector<std::string>& names);
int reloadThemes() {
    const std::string keep = themeFile(settings.accent);
    std::vector<CustomTheme> found;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((themesDir() + L"*.ini").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            CustomTheme t;
            t.file = util::toUtf8(fd.cFileName);
            util::Ini ini;
            ini.load(themesDir() + fd.cFileName);
            t.name = util::trim(ini.get("name"));
            if (t.name.empty()) t.name = t.file.substr(0, t.file.size() - 4);
            found.push_back(t);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    // Themes of addons: "<addon name>: <name>", and never replacing a built-in or another theme.
    for (const auto& src : addons::themeSources()) {
        const std::wstring dir = util::dataDir() + L"addons\\" + util::toWide(src.first) + L"\\themes\\";
        WIN32_FIND_DATAW ad;
        HANDLE ah = FindFirstFileW((dir + L"*.ini").c_str(), &ad);
        if (ah == INVALID_HANDLE_VALUE) continue;
        int n = 0;
        do {
            if ((ad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || ++n > 50) continue;
            CustomTheme t;
            t.file = src.first + "/" + util::toUtf8(ad.cFileName);
            util::Ini ini;
            ini.load(dir + ad.cFileName);
            std::string nm = util::trim(ini.get("name"));
            if (nm.empty()) nm = util::toUtf8(ad.cFileName).substr(0, util::toUtf8(ad.cFileName).size() - 4);
            t.name = src.second + ": " + nm;
            found.push_back(t);
        } while (FindNextFileW(ah, &ad));
        FindClose(ah);
    }
    std::sort(found.begin(), found.end(), [](const CustomTheme& a, const CustomTheme& b) { return util::lower(a.name) < util::lower(b.name); });
    g_custom = found;
    // Keep the selected custom theme selected (its index can move); a deleted one falls back to Vice Violet.
    if (!keep.empty()) {
        const int i = themeByFile(keep);
        settings.accent = i >= 0 ? i : 0;
    }
    settings.accent = std::max(0, std::min(settings.accent, themeCount() - 1));
    g_applied = -1;  // re-read the selected file (images stay cached by path: no new textures)
    // The theme pickers (every list row bound to settings.accent) get the new names.
    refreshThemeLists(themeNames());
    return int(g_custom.size());
}
uint32_t accent() { ensureTheme(); return g_acc; }
uint32_t accent2() { ensureTheme(); return g_acc2; }
// theme changes.
const PanelLook& panelLook() {
    ensureTheme();
    static PanelLook l;
    static int s_for = -2;
    static std::string s_file;
    if (s_for != g_applied || s_file != g_appliedFile) {
        s_for = g_applied;
        s_file = g_appliedFile;
        l.titleBar = th::TitleBar, l.crumbBar = th::CrumbBar, l.panel = th::Panel, l.stripe = th::RowStripe;
        l.descBg = th::DescBg, l.footerBg = th::FooterBg, l.track = th::Track, l.text = th::Text, l.textSel = th::TextSel;
        l.textDim = th::TextDim, l.textMuted = th::TextMuted, l.sel = th::Sel ? th::Sel : g_acc, l.shadow = th::Shadow;
        l.titleH = th::TitleH, l.crumbH = th::CrumbH, l.rowH = th::RowH, l.padX = th::PadX, l.footerRowH = th::FooterRowH;
        l.textTitle = th::TextTitle, l.textRow = th::TextRow, l.textDesc = th::TextDesc, l.textSmall = th::TextSmall;
        l.textFooter = th::TextFooter;
    }
    return l;
}

// ---------------------------------------------------------------------------------------------
//  Menu model
// ---------------------------------------------------------------------------------------------
namespace {
std::deque<Menu> g_menus;  // deque: references stay valid while menus are created during building
// some other way (an action that pushes a page), so where it is isn't known.
using Chain = std::shared_ptr<const std::vector<std::string>>;
struct Frame { int menu; int sel; int top; Chain chain; };
std::vector<Frame> g_nav;
std::vector<uint32_t> g_builtAt;  // per page: the frame its rows were last built by findRef (one build per page a frame)
uint32_t g_frameNo = 1;
std::vector<int> g_building;      // pages whose rebuild() is running now (never built again from inside it)
bool g_open = false, g_blockLinger = false;
float g_fade = 0.f, g_hl = 0.f;
bool g_snap = true;

void clampScroll(Frame& f, int n) {
    int vis = std::min(n, th::MaxVisible);
    if (n <= 0) { f.sel = f.top = 0; return; }
    f.sel = std::max(0, std::min(f.sel, n - 1));
    if (f.sel < f.top) f.top = f.sel;
    if (f.sel >= f.top + vis) f.top = f.sel - vis + 1;
    f.top = std::max(0, std::min(f.top, n - vis));
}
}  // namespace

int create(const char* title, const char* image) {
    g_menus.emplace_back();
    g_menus.back().title = title ? title : "";
    g_menus.back().image = image ? image : "";
    return int(g_menus.size() - 1);
}
Menu& get(int id) { return g_menus[size_t(id)]; }
int menuCount() { return int(g_menus.size()); }
static void refreshThemeLists(const std::vector<std::string>& names) {
    for (Menu& m : g_menus)
        for (Item& it : m.items)
            if (it.i == &settings.accent) it.opts = names;
}
int currentMenu() { return g_nav.empty() ? -1 : g_nav.back().menu; }
std::string pageName(int id) {
    if (id < 0 || id >= int(g_menus.size())) return std::string();
    const Menu& m = g_menus[size_t(id)];
    return m.image.empty() ? m.title : m.image;
}

static Item& addItem(Menu& m, Type t, std::string label, std::string desc) {
    m.items.emplace_back();
    Item& it = m.items.back();
    it.type = t;
    it.key = label;
    it.label = i18n::tr(label);
    it.desc = i18n::tr(desc);
    return it;
}
Menu& Menu::action(std::string l, std::string d, std::function<void()> fn) {
    addItem(*this, Type::Action, std::move(l), std::move(d)).fn = std::move(fn);
    return *this;
}
Menu& Menu::toggle(std::string l, bool* v, std::string d, std::function<void()> c) {
    Item& it = addItem(*this, Type::Toggle, std::move(l), std::move(d));
    it.b = v; it.fn = std::move(c);
    return *this;
}
Menu& Menu::integer(std::string l, int* v, int mn, int mx, int step, const char* f, std::string d, std::function<void()> c) {
    Item& it = addItem(*this, Type::Int, std::move(l), std::move(d));
    it.i = v; it.imin = mn; it.imax = mx; it.istep = step; it.fmt = f; it.fn = std::move(c);
    return *this;
}
Menu& Menu::real(std::string l, float* v, float mn, float mx, float step, const char* f, std::string d, std::function<void()> c) {
    Item& it = addItem(*this, Type::Float, std::move(l), std::move(d));
    it.f = v; it.fmin = mn; it.fmax = mx; it.fstep = step; it.fmt = f; it.fn = std::move(c);
    return *this;
}
Menu& Menu::list(std::string l, int* idx, std::vector<std::string> o, std::string d, std::function<void()> c) {
    Item& it = addItem(*this, Type::List, std::move(l), std::move(d));
    it.i = idx; it.opts = std::move(o); it.fn = std::move(c);
    return *this;
}
Menu& Menu::link(std::string l, int target, std::string d, std::function<void()> before) {
    Item& it = addItem(*this, Type::Link, std::move(l), std::move(d));
    it.target = target; it.fn = std::move(before);
    return *this;
}
Menu& Menu::info(std::string l, std::string d, std::function<std::string()> v) {
    addItem(*this, Type::Info, std::move(l), std::move(d)).value = std::move(v);
    return *this;
}
Menu& Menu::exp() { if (!items.empty()) items.back().badge = Badge::Exp; return *this; }
Menu& Menu::na() { if (!items.empty()) items.back().badge = Badge::NA; return *this; }
Menu& Menu::val(std::function<std::string()> v) { if (!items.empty()) items.back().value = std::move(v); return *this; }
Menu& Menu::noWrap() { if (!items.empty()) items.back().wrap = false; return *this; }
Menu& Menu::onEnter(std::function<void()> fn) { if (!items.empty()) items.back().enter = std::move(fn); return *this; }
Menu& Menu::noSave() { if (!items.empty()) items.back().remember = false; return *this; }
Menu& Menu::quietRestore() { if (!items.empty()) items.back().quiet = true; return *this; }
Menu& Menu::keyNames() { if (!items.empty()) items.back().rawOpts = true; return *this; }
Menu& Menu::saveAs(std::string key) { if (!items.empty()) items.back().key = std::move(key); return *this; }
Menu& Menu::markNew(const char* version) { if (!items.empty()) items.back().newIn = version; return *this; }
Menu& Menu::rememberUnder(const char* page) { if (!items.empty()) items.back().rememberAs = page; return *this; }
Menu& Menu::thing(const char* kind, std::string id) {
    if (!items.empty()) items.back().thing = std::make_shared<const Thing>(Thing{kind, std::move(id)});
    return *this;
}

// until you've seen it: resting on it for 0.6 s, or using it. A page new in this version (Menu::newIn) shows the pill on
// the rows that link to it, until you open it; its own rows aren't tagged. A link to a page with something new in it
// further down shows only a small dot, so the pages above stay quiet. Tags of an older version never show: nothing to
// clean up at the next release. Seen ones are kept in settings.ini (new_seen=<version>:<ids>); Settings > NEW Tags
// switches them all off.
namespace {
std::unordered_set<uint32_t> g_seenNew;
bool g_newDirty = false;          // seen something: settings.ini is written when the menu closes, or a few seconds on
double g_newSavedAt = 0;
int g_dwellMenu = -1, g_dwellSel = -1;
double g_dwellSince = 0;
int g_newGen = 0;                 // bumped when what's seen changes: the page dots are worked out again
std::vector<int8_t> g_pageNew;    // per page: 1 something unseen in it or under it, 0 nothing (-1 not worked out)
int g_pageNewGen = -1;
double g_pageNewAt = -1;
constexpr double kNewDwell = 0.6;

// tags of the feature release before it (and what you've seen of them) and its own new rows get one too. versionNow()
const std::string& versionNow() {
    static const std::string v = [] {
        const std::string s = KASTCITY_VERSION_STRING;  // "0.11.1-alpha"
        const size_t dot = s.find('.', s.find('.') + 1);
        return (dot == std::string::npos ? s.substr(0, s.find('-')) : s.substr(0, dot)) + ".0";
    }();
    return v;
}
int seriesPatch(const char* v) {
    if (!v) return -1;
    const std::string& base = versionNow();
    const size_t n = base.size() - 1;  // "0.11."
    if (strncmp(v, base.c_str(), n) != 0) return -1;
    char* end = nullptr;
    const long p = strtol(v + n, &end, 10);
    if (end == v + n || *end || p < 0 || p > KASTCITY_VERSION_PATCH || p > 63) return -1;
    return int(p);
}
uint64_t g_allSeenPatches = 0;  // bit k: Mark All as Seen covered version <series>.k (worked out when what's seen is set)
bool thisVersion(const char* v) {
    const int p = seriesPatch(v);
    return p >= 0 && !((g_allSeenPatches >> p) & 1);
}
uint32_t fnv32(const std::string& s) {
    uint32_t h = 2166136261u;
    for (unsigned char c : s) { h ^= c; h *= 16777619u; }
    return h;
}
uint32_t rowId(int menu, const Item& it) { return fnv32(pageName(menu) + "|" + (it.key.empty() ? it.label : it.key)); }
uint32_t pageId(int menu) { return fnv32("page|" + pageName(menu)); }
// release's own new rows still get their tags.
uint32_t allSeenId(int patch) {
    const std::string& base = versionNow();
    return fnv32("all|" + base.substr(0, base.size() - 1) + std::to_string(patch));
}
void workOutAllSeen() {
    g_allSeenPatches = 0;
    for (int k = 0; k <= KASTCITY_VERSION_PATCH && k < 64; ++k)
        if (g_seenNew.count(allSeenId(k))) g_allSeenPatches |= uint64_t(1) << k;
}
bool tagsOn() { return settings.newTags; }
bool pageIsNew(int menu) {  // the page itself, not opened yet
    return tagsOn() && thisVersion(g_menus[size_t(menu)].newIn) && !g_seenNew.count(pageId(menu));
}
bool rowIsNew(int menu, const Item& it) { return tagsOn() && thisVersion(it.newIn) && !g_seenNew.count(rowId(menu, it)); }
void seeNew(uint32_t id) {
    if (g_seenNew.insert(id).second) { g_newDirty = true; ++g_newGen; }
}
// Something unseen on this page or on a page it links to (worked out for every page at once, a depth-first walk).
bool pageHasNewInside(int menu) {
    const double now = util::now();
    if (g_pageNewGen != g_newGen || g_pageNew.size() != g_menus.size() || now - g_pageNewAt > 2.0) {  // dynamic pages change
        g_pageNew.assign(g_menus.size(), -1);
        g_pageNewGen = g_newGen;
        g_pageNewAt = now;
    }
    int8_t& c = g_pageNew[size_t(menu)];
    if (c >= 0) return c != 0;
    c = 0;  // a page linking back to one being worked out counts it as nothing (no loops)
    bool found = false;
    const Menu& m = g_menus[size_t(menu)];
    for (const Item& it : m.items) {
        if (found) break;
        if (rowIsNew(menu, it)) { found = true; break; }
        if (it.type == Type::Link && it.target >= 0 && it.target < int(g_menus.size()) &&
            (pageIsNew(it.target) || pageHasNewInside(it.target))) { found = true; break; }
    }
    g_pageNew[size_t(menu)] = found ? 1 : 0;
    return found;
}
}  // namespace

// Simulator only: does a link to this page show the NEW dot (something unseen on it or further in)?
bool testPageDot(int menu) { return menu >= 0 && menu < menuCount() && tagsOn() && pageHasNewInside(menu); }
int testPageByTitle(const char* title) {
    for (int i = 0; i < menuCount(); ++i)
        if (g_menus[size_t(i)].title == title) return i;
    return -1;
}
namespace { std::string valueText(const Item& it); }  // Rendering, below
// Simulator only: the value a row shows, in the current language (key: the row's English label); "" if no such row.
std::string testRowValue(int menu, const char* key) {
    if (menu < 0 || menu >= menuCount()) return "";
    for (const Item& it : g_menus[size_t(menu)].items)
        if (it.key == key) return valueText(it);
    return "";
}

std::string testTextValue();
std::string testCurrentTitle() { return g_nav.empty() ? std::string() : g_menus[size_t(g_nav.back().menu)].title; }
std::string testSelectedLabel() {
    if (g_nav.empty()) return "";
    const Frame& f = g_nav.back();
    const std::vector<Item>& items = g_menus[size_t(f.menu)].items;
    return f.sel >= 0 && f.sel < int(items.size()) ? items[size_t(f.sel)].label : std::string();
}
int testRowToggle(int menu, const char* key) {  // a switch's value (1 / 0), -1 if no such switch
    if (menu < 0 || menu >= menuCount()) return -1;
    for (const Item& it : g_menus[size_t(menu)].items)
        if (it.key == key && it.type == Type::Toggle && it.b) return *it.b ? 1 : 0;
    return -1;
}
std::vector<std::string> testRowLabels() {
    std::vector<std::string> out;
    if (g_nav.empty()) return out;
    for (const Item& it : g_menus[size_t(g_nav.back().menu)].items) out.push_back(it.label);
    return out;
}

std::string seenNewList() {
    std::string out = versionNow() + ":";
    bool first = true;
    for (uint32_t id : g_seenNew) { out += (first ? "" : ",") + util::fmt("%08x", id); first = false; }
    return out;
}
void setSeenNewList(const std::string& list) {
    g_seenNew.clear();
    g_allSeenPatches = 0;
    const size_t colon = list.find(':');
    if (colon == std::string::npos || list.substr(0, colon) != versionNow()) return;  // another version's: none seen
    size_t p = colon + 1;
    while (p < list.size()) {
        size_t e = list.find(',', p);
        if (e == std::string::npos) e = list.size();
        if (e > p) g_seenNew.insert(uint32_t(strtoul(list.substr(p, e - p).c_str(), nullptr, 16)));
        p = e + 1;
    }
    workOutAllSeen();
    ++g_newGen;
}
void markAllNewSeen() {
    for (int id = 0; id < int(g_menus.size()); ++id) {
        if (thisVersion(g_menus[size_t(id)].newIn)) g_seenNew.insert(pageId(id));
        for (const Item& it : g_menus[size_t(id)].items)
            if (thisVersion(it.newIn)) g_seenNew.insert(rowId(id, it));
    }
    for (int k = 0; k <= KASTCITY_VERSION_PATCH && k < 64; ++k) g_seenNew.insert(allSeenId(k));
    workOutAllSeen();
    g_newDirty = true;
    ++g_newGen;
}
// A row used (changed, pressed) is seen too.
static void usedNew(const Item& it) {
    if (!it.newIn || g_nav.empty()) return;
    const int menu = g_nav.back().menu;
    const std::vector<Item>& items = g_menus[size_t(menu)].items;
    if (&it >= items.data() && &it < items.data() + items.size() && thisVersion(it.newIn)) seeNew(rowId(menu, it));
}
// Every frame: resting on a NEW row sees it; what's seen is written to settings.ini when the menu closes (or every 5 s).
static void newTick(double now) {
    if (g_open && !g_nav.empty()) {
        const Frame& f = g_nav.back();
        const std::vector<Item>& items = g_menus[size_t(f.menu)].items;
        if (f.sel >= 0 && f.sel < int(items.size())) {
            if (f.menu != g_dwellMenu || f.sel != g_dwellSel) {
                g_dwellMenu = f.menu, g_dwellSel = f.sel, g_dwellSince = now;
            } else if (now - g_dwellSince >= kNewDwell && rowIsNew(f.menu, items[size_t(f.sel)])) {
                seeNew(rowId(f.menu, items[size_t(f.sel)]));
            }
        }
    }
    if (g_newDirty && (!g_open || now - g_newSavedAt > 5.0)) {
        g_newDirty = false;
        g_newSavedAt = now;
        settingsm::save();
    }
}
int unseenNewCount() {
    // Settings' NEW count shows every frame its row does: worked out again when something is seen, or once a second
    static int n = 0, gen = -1;
    static bool tags = false;
    static size_t pages = 0;
    static double at = -1;
    const double now = util::now();
    if (gen == g_newGen && tags == tagsOn() && pages == g_menus.size() && at >= 0 && now - at < 1.0) return n;
    gen = g_newGen;
    tags = tagsOn();
    pages = g_menus.size();
    at = now;
    n = 0;
    for (int id = 0; id < int(g_menus.size()); ++id) {
        if (pageIsNew(id)) ++n;
        for (const Item& it : g_menus[size_t(id)].items) n += rowIsNew(id, it);
    }
    return n;
}
Menu& Menu::right(std::function<void()> fn, std::string hint) {
    if (!items.empty()) items.back().onRight = std::move(fn), items.back().rightHint = std::move(hint);
    return *this;
}

static void runRebuild(int id) {
    Menu& m = get(id);
    if (m.rebuild) {
        g_building.push_back(id);
        m.items.clear();
        auto build = m.rebuild;  // a copy: a page may replace its own rebuild
        build(m);
        g_building.pop_back();
        remember::pageBuilt(id);  // the first build of a dynamic page gives its rows' defaults
    }
}
void rebuildMenu(int id) { if (id >= 0 && id < menuCount()) runRebuild(id); }

// `id` (the selected row first; a copy of a link goes by its original). Unknown when the page shown has no chain or no
// link to it (an action opened it).
static Chain g_pushChain;  // set just before a push that knows its chain (Favorites, Search All, goToRef)
static Chain chainFor(int id) {
    if (g_pushChain) {
        Chain c = std::move(g_pushChain);
        g_pushChain = nullptr;
        return c;
    }
    if (g_nav.empty()) return id == 0 ? std::make_shared<const std::vector<std::string>>() : nullptr;
    const Frame& top = g_nav.back();
    const std::vector<Item>& items = g_menus[size_t(top.menu)].items;
    int found = -1;
    if (top.sel >= 0 && top.sel < int(items.size()) && items[size_t(top.sel)].type == Type::Link && items[size_t(top.sel)].target == id)
        found = top.sel;
    for (int i = 0; found < 0 && i < int(items.size()); ++i)
        if (items[size_t(i)].type == Type::Link && items[size_t(i)].target == id) found = i;
    if (found < 0) return nullptr;
    const Item& link = items[size_t(found)];
    if (link.ref) {
        if (!link.ref->chainKnown) return nullptr;
        auto c = std::make_shared<std::vector<std::string>>(link.ref->chain);
        c->push_back(link.ref->key);
        return c;
    }
    if (!top.chain) return nullptr;
    auto c = std::make_shared<std::vector<std::string>>(*top.chain);
    c->push_back(link.key);
    return c;
}

void push(int id) {
    if (id < 0 || id >= int(g_menus.size())) return;
    if (thisVersion(g_menus[size_t(id)].newIn)) seeNew(pageId(id));  // a new page, opened: its NEW tag has done its job
    Chain chain = chainFor(id);
    runRebuild(id);
    g_nav.push_back({id, 0, 0, std::move(chain)});
    g_snap = true;
}
void pop() {
    if (g_nav.size() > 1) {
        g_nav.pop_back();
        runRebuild(g_nav.back().menu);
        clampScroll(g_nav.back(), int(get(g_nav.back().menu).items.size()));
        g_snap = true;
        kc::sfx::play(kc::sfx::Sound::Back, settings.uiSounds);
    } else {
        close();
    }
}
void refresh() {
    if (g_nav.empty()) return;
    runRebuild(g_nav.back().menu);
    clampScroll(g_nav.back(), int(get(g_nav.back().menu).items.size()));
}
namespace {
int g_startupMenu = -1;
}  // namespace
void setStartupMenu(int id) { g_startupMenu = id; }
void goHome() {
    g_nav.clear();
    push(0);
}
void open() {
    if (g_nav.empty()) push((g_startupMenu >= 0 && remember::hasPendingBackup()) ? g_startupMenu : 0);
    else refresh();
    g_open = true;
    static double s_lastThemeScan = -1e9;
    const double nowT = util::now();
    if (nowT - s_lastThemeScan > 30.0) {
        s_lastThemeScan = nowT;
        reloadThemes();  // throttled so F4 open has zero disk I/O hitch
    }
    g_snap = true;
    kc::sfx::play(kc::sfx::Sound::Open, settings.uiSounds);
}
namespace {
std::function<void(int, int)> g_pick;  // pickRow (Key Bindings): the next Enter / A on a row picks it instead of running it
}  // namespace
void close() {
    if (g_open) kc::sfx::play(kc::sfx::Sound::Close, settings.uiSounds);
    g_open = false;
    g_blockLinger = true;
    if (g_pick) {
        g_pick = nullptr;
        util::notify("Key binding cancelled");
    }
}
bool isOpen() { return g_open; }
bool hidden() { return settings.cleanMode && !g_open; }

// ---------------------------------------------------------------------------------------------
//  Input
// ---------------------------------------------------------------------------------------------
namespace {
bool g_down[256];
int g_presses[256];       // presses since last frame (a tap shorter than a frame still counts)
bool g_pressedNow[256];   // this frame's view
int g_pressMods[256];     // the modifiers held when each key was last pressed (kModCtrl | kModAlt | kModShift)
int g_capturedMods = 0;   // the modifiers held with the key a capture got (captureAnyKey)
double g_keepAllUntil = 0;  // every key kept from the game until then: Esc that ended a capture (no pause menu)
int modsFrom(BOOL alt) {
    int m = 0;
    if (g_down[VK_CONTROL] || g_down[VK_LCONTROL] || g_down[VK_RCONTROL]) m |= kModCtrl;
    if (alt || g_down[VK_MENU] || g_down[VK_LMENU] || g_down[VK_RMENU]) m |= kModAlt;
    if (g_down[VK_SHIFT] || g_down[VK_LSHIFT] || g_down[VK_RSHIFT]) m |= kModShift;
    return m;
}
bool isModifier(int vk) {
    return vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL || vk == VK_MENU || vk == VK_LMENU ||
           vk == VK_RMENU || vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT;
}
bool g_usingPad = false;
DWORD g_pollPressAt[256] = {};      // when the direct pad poll counted a press (GetTickCount)
DWORD g_handlerPressAt[256] = {};   // when ViceHook's keyboard handler counted one

enum Btn { B_UP, B_DOWN, B_LEFT, B_RIGHT, B_SELECT, B_BACK, B_TOGGLE, B_COUNT };
struct BtnState { bool down = false, pressed = false, fired = false; double downAt = 0, nextAt = 0; };
BtnState g_btn[B_COUNT];
bool g_btnSwallow[B_COUNT];  // held when a text box closed: no press or repeat until it's let go (0.13.0)
constexpr double kRepeatDelay = 0.32, kRepeatRate = 0.075, kRepeatFast = 0.030, kFastAfter = 1.2;

bool isPadKey(int vk) { return vk >= VK_GAMEPAD_A && vk <= VK_GAMEPAD_RIGHT_THUMBSTICK_LEFT; }

// lose a key's release (Shift with a numpad key and NumLock on, #260; numpad 6 on rxsvid's PC, #252), and then it reads
// that key as held, for every program, until it's pressed and let go again: the menu moved or switched a row every
// frame, by itself. Two rules, for the keys the menu moves with:
//   - a key already held when the menu opens isn't the menu's until it's let go (a menu opened with a key stuck down
//     works as usual: #252);
//   - a key that has repeated for kRepeatMost isn't the menu's until it's let go either, and the same goes for a text
//     box's repeat (#260). Nobody holds a menu key that long on purpose: the long lists have page steps and Search.
// A keyboard key that's still read as held a few seconds on is named in a notification, once: pressing it and letting
// go frees it.
constexpr double kRepeatMost = 8.0, kStaleSay = 3.0;
bool g_keyStale[256];      // read as held, but not the menu's until it's let go
double g_staleAt[256];     // since when
bool g_staleSaid[256];     // named in a notification (once a session per key)
bool g_menuWasOpen = false;
void markStale(int vk, double now, bool sayNow) {
    if (vk <= 0 || vk >= 256 || g_keyStale[vk]) return;
    g_keyStale[vk] = true;
    g_staleAt[vk] = sayNow ? now - kStaleSay : now;
}
// The menu keys held when it opens, the pad's too (the Left of RB + Left): not the menu's until they're let go.
const int kMenuNavKeys[] = {VK_UP,      VK_NUMPAD8, VK_DOWN,    VK_NUMPAD2, VK_LEFT,    VK_NUMPAD4, VK_RIGHT,
                            VK_NUMPAD6, VK_RETURN,  VK_NUMPAD5, VK_BACK,    VK_NUMPAD0, VK_OEM_MINUS,
                            VK_GAMEPAD_DPAD_UP, VK_GAMEPAD_DPAD_DOWN, VK_GAMEPAD_DPAD_LEFT, VK_GAMEPAD_DPAD_RIGHT,
                            VK_GAMEPAD_A, VK_GAMEPAD_B};
// The keyboard keys of each menu button (B_UP to B_BACK), for the repeat limit.
const int kBtnKeys[][3] = {{VK_UP, VK_NUMPAD8, 0}, {VK_DOWN, VK_NUMPAD2, 0}, {VK_LEFT, VK_NUMPAD4, 0},
                           {VK_RIGHT, VK_NUMPAD6, 0}, {VK_RETURN, VK_NUMPAD5, 0}, {VK_BACK, VK_NUMPAD0, VK_OEM_MINUS}};
static_assert(std::size(kBtnKeys) == B_TOGGLE, "one row of keys per menu button up to B_TOGGLE");
// A key's name as printed on it, for the notification (the hotkeys' names leave out the menu's own keys). Not
// translated: it's what the key says.
std::string stuckKeyName(int vk) {
    switch (vk) {
    case VK_UP: return "Up";
    case VK_DOWN: return "Down";
    case VK_LEFT: return "Left";
    case VK_RIGHT: return "Right";
    case VK_RETURN: return "Enter";
    case VK_BACK: return "Backspace";
    case VK_OEM_MINUS: return "-";
    default: break;
    }
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return "Num " + std::to_string(vk - VK_NUMPAD0);
    return util::fmt("0x%02X", vk);  // a text box's repeat: KastCity's hotkey names come first (below)
}
}  // namespace

// ---- hotkeys ----------------------------------------------------------------------------------
namespace {
struct KeyName { int vk; const char* name; };
// uses (` console, Insert reload: reservedKey says so, and Insert is free once the reload has another key), no letters
// or digits the game is played with.
const KeyName kKeyNames[] = {
    {VK_INSERT, "Insert"},  // 0.11.0: free once ViceHook's plugin reload has another key (Settings > Hotkeys)
    {VK_F1, "F1"}, {VK_F2, "F2"}, {VK_F3, "F3"}, {VK_F4, "F4"}, {VK_F5, "F5"}, {VK_F6, "F6"}, {VK_F7, "F7"},
    {VK_F8, "F8"}, {VK_F9, "F9"}, {VK_F10, "F10"}, {VK_F11, "F11"}, {VK_F12, "F12"}, {VK_HOME, "Home"},
    {VK_END, "End"}, {VK_PRIOR, "Page Up"}, {VK_NEXT, "Page Down"}, {VK_DELETE, "Delete"}, {VK_MULTIPLY, "Num *"},
    {VK_DIVIDE, "Num /"}, {VK_SUBTRACT, "Num -"}, {VK_ADD, "Num +"}, {VK_SCROLL, "Scroll Lock"}, {VK_PAUSE, "Pause"},
    // Num . and punctuation. They also reach the game: picking one the game uses is up to you.
    {VK_NUMPAD9, "Num 9"}, {VK_DECIMAL, "Num ."},
    {'B', "B"}, {'C', "C"}, {'E', "E"}, {'F', "F"}, {'G', "G"}, {'H', "H"}, {'I', "I"}, {'J', "J"}, {'K', "K"},
    {'L', "L"}, {'M', "M"}, {'N', "N"}, {'O', "O"}, {'P', "P"}, {'Q', "Q"}, {'R', "R"}, {'T', "T"}, {'U', "U"},
    {'V', "V"}, {'X', "X"}, {'Y', "Y"}, {'Z', "Z"},
    {'0', "0"}, {'1', "1"}, {'2', "2"}, {'3', "3"}, {'4', "4"}, {'5', "5"}, {'6', "6"}, {'7', "7"}, {'8', "8"}, {'9', "9"},
    {VK_OEM_1, ";"}, {VK_OEM_7, "'"}, {VK_OEM_COMMA, ","}, {VK_OEM_PERIOD, "."}, {VK_OEM_2, "/"}, {VK_OEM_4, "["},
    {VK_OEM_6, "]"}, {VK_OEM_PLUS, "="},  // not -: the menu's other Back key (0.11.0)
};
const char* const kHotkeyLabels[] = {"Open / Close Menu", "Clean Recording Mode", "Ghost Observer", "Noclip",
                                     "Teleport to Waypoint", "Undo Last Teleport", "Auto Drive to Waypoint", "Vehicle Jump",
                                     "Restore Original Character", "Spooner Mode", "Reload Plugins", "Search All",
                                     "Favorites", "Add / Remove Favorite"};
const char* const kHotkeyIni[] = {"menu_key", "clean_key", "ghost_key", "noclip_key", "waypoint_key",
                                  "undo_teleport_key", "auto_drive_key", "vehicle_jump_key", "restore_character_key",
                                  "spooner_key", "reload_plugins_key", "search_key", "favorites_key", "favorite_row_key"};  // reload_plugins_key isn't written: ViceHook keeps its key (ViceHook.ini)
const int kAutoVictory[] = {VK_F4, VK_F8, VK_END, VK_F11, 0, 0, 0, 0, 0, VK_F6, 0, 0, 0, VK_OEM_PLUS};
const int kAutoDarner[] = {VK_F6, VK_F10, VK_END, VK_F11, 0, 0, 0, 0, 0, VK_F12, 0, 0, 0, VK_OEM_PLUS};
// mouse-and-keyboard mode), F7 (its first-person view, since 4.3), F9 (its performance panel) and F10 (its settings
// menu); GIMZZY's build F2 (lets the mouse go). Read in larp-amd's source, 2026-12-06 (crates/larp-hle/src/modules/
// brake, commit eca5641) and F8 (vehicle camera auto-center, 4494143) in gameinput/mouse.rs on 2026-12-06, and its
// forks (LarpCity, MiniXS, Vodka, bandaid) have them too: KastCity's menu on F5 flipped force on-foot with every
// opening, so W and S stopped driving after an odd number (#43, #39). So under larp the menu is F4, clean recording F3,
// Ghost Observer F1, and F5 and F8 are larp's. Applies to larp, GIMZZY's build, larp-amd, LarpCity and bandaid.
const int kAutoLarp[] = {VK_F4, VK_F3, VK_F1, VK_F11, 0, 0, 0, 0, 0, VK_HOME, 0, 0, 0, VK_OEM_PLUS};
// Nerr (larp one folder down, runtime\bin\larp.exe beside "Nerr Launcher.exe") keeps F1 to F4 (settings, FPS advisor,
// performance and pipeline panels), F7 (Menyoo) and F9 (the mouse) itself, so larp's F4 / F3 / F1 can't be its keys:
// larp.exe, 2026-12-10), clean recording F8, Ghost Observer Home.
const int kAutoNerr[] = {VK_F5, VK_F8, VK_HOME, VK_F11, 0, 0, 0, 0, 0, VK_END, 0, 0, 0, VK_OEM_PLUS};
// MiniXS (Androtim/MiniXS, read 2026-12-10: crates/larp-hle/src/modules/gameinput.rs, gameinput/mouse.rs) uses F1 and
// F10 (its menu), F3 (its performance panel), F5 (force on-foot), F6 (mouse capture), F7 (first person), F8 (vehicle
// camera auto-center) and F12 (screenshots); F9 it leaves to PresentMon.
const int kAutoMiniXS[] = {VK_F4, VK_F2, VK_HOME, VK_F11, 0, 0, 0, 0, 0, VK_END, 0, 0, 0, VK_OEM_PLUS};
// keys (F5 force on-foot, F7 first person, F8 vehicle camera auto-center, F9 its performance HUD, F10 its settings
// panel) plus Shift+F9, Shift+F10 and Ctrl+F12 (a bug bundle). Read in v0.6.3's larp.exe and README, 2026-12-17.
// larp's keys but First Person on End, so Ctrl+F12 never toggles it (and hotkeyPressed ignores Ctrl+F12 there).
const int kAutoLmb[] = {VK_F4, VK_F3, VK_F1, VK_F11, 0, 0, 0, 0, 0, VK_HOME, 0, 0, 0, VK_OEM_PLUS};
// Suspect Classic (DKSus17/Suspect, larp-based): F3 is benchmark comparison and F5-F10 are emulator hotkeys (F10 menu).
const int kAutoSuspectClassic[] = {VK_F4, VK_F2, VK_F1, VK_F11, 0, 0, 0, 0, 0, VK_HOME, 0, 0, 0, VK_OEM_PLUS};
// Vodka (skuza's fork of larp) uses F5 (force on-foot), F6 (cursor lock), F7 (first person), F8 (vehicle camera
// auto-center), F9 (performance HUD) and F10 (settings menu), plus [ and ] for aim sensitivity and Alt+Enter. Read in
// Vodka's source, 2026-12-09 (crates/larp-hle/src/modules/gameinput.rs, gameinput/mnk.rs, settings/menu.rs).
// Its default bindings.ini has no F1-F4, F11 or F12.
const int kAutoVodka[] = {VK_F4, VK_F3, VK_F2, VK_F11, 0, 0, 0, 0, 0, VK_F1, 0, 0, 0, VK_OEM_PLUS};
// larp's mods.rs, LARP_* switches and Vodka's live hotkeys). Read in v10.0's engine and HOW-TO-PLAY.txt, 2026-12-17:
// F5 on-foot mode, F6 cursor lock, F7 first person, F8 vehicle camera auto-center, F9 performance HUD, F10 its settings
// menu, F11 borderless full screen, [ and ] aim sensitivity. Vodka's keys but F11, so Noclip goes to Home. worldsmith,
// which SHADDER ships switched on in engine\mods, has F5, F6 and F8 (none of these).
const int kAutoShadder[] = {VK_F4, VK_F3, VK_F2, VK_HOME, 0, 0, 0, 0, 0, VK_F1, 0, 0, 0, VK_OEM_PLUS};
// Gamen0ut's #72: its F3 under larp is larp's clean recording key now, and larp has no F key left) and Restore Original
// entering a camera mode is harmless, and its key is one no emulator uses and no other automatic hotkey has): a stray press would move you, take the
// wheel or end your model, so they're off until you pick a key for them (Settings > Hotkeys; Auto Drive's, Vehicle
// Jump's and Restore Original Character's also on their own pages).
static_assert(std::size(kHotkeyLabels) == size_t(Hotkey::Count) && std::size(kHotkeyIni) == size_t(Hotkey::Count) &&
                  std::size(kAutoVictory) == size_t(Hotkey::Count) && std::size(kAutoDarner) == size_t(Hotkey::Count) &&
                  std::size(kAutoLarp) == size_t(Hotkey::Count) && std::size(kAutoNerr) == size_t(Hotkey::Count) &&
                  std::size(kAutoMiniXS) == size_t(Hotkey::Count) && std::size(kAutoVodka) == size_t(Hotkey::Count) &&
                  std::size(kAutoShadder) == size_t(Hotkey::Count) && std::size(kAutoLmb) == size_t(Hotkey::Count) &&
                  std::size(kAutoSuspectClassic) == size_t(Hotkey::Count),
              "every hotkey table has one entry per ui::Hotkey");
static_assert(size_t(Hotkey::Count) <= sizeof(Settings::keys) / sizeof(int), "Settings::keys holds every hotkey");
// Where an automatic hotkey goes when its key is taken (by a key you picked for another hotkey): the first free one.
const int kSpare[] = {VK_F4, VK_F5, VK_F12, VK_F11, VK_F8, VK_F3, VK_F6, VK_END, VK_F10, VK_F1, VK_F2,
                      VK_HOME, VK_PRIOR, VK_NEXT, VK_DELETE, VK_PAUSE, VK_SCROLL};

std::function<void(int)> g_captureDone;
bool g_capturing = false;
bool g_captureAny = false;  // captureAnyKey: bindKeyName's keys count too, with their modifiers
int g_captured = -1;        // set by the keyboard handler, handed to g_captureDone on the UI fiber
double g_captureSince = 0;
int g_swallowUp = 0;        // the captured key: its release is not a press for the menu
// a capture began or ended, which are ignored until they're let go (the A that pressed the row, the combo just picked).
WORD g_padNow = 0, g_padPrev = 0, g_padSwallow = 0;
WORD g_capFirst = 0;        // capturing: the first pad button held (a combo is it and the next one pressed)
bool g_capLone = false;     // capturing: a single button was pressed and let go (the row says to hold it)
constexpr WORD kMenuPadAuto = 0x0200 | 0x0004;  // RB + d-pad left
constexpr WORD kPadNav = 0x0001 | 0x0002 | 0x0004 | 0x0008 | 0x1000 | 0x2000;  // what the open menu moves with
}  // namespace

// The program the game runs in: its file name (no folder), and the folder it is in (ending in a slash).
static void programPath(std::wstring& folder, std::wstring& name) {
    std::wstring path(32768, L'\0');  // long paths too: a cut-off path would name the wrong program
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));
    if (length == 0 || length >= path.size()) return;
    path.resize(length);
    const size_t slash = path.find_last_of(L"\\/");
    folder = slash == std::wstring::npos ? std::wstring() : path.substr(0, slash + 1);
    name = path.substr(slash == std::wstring::npos ? 0 : slash + 1);
}
// MiniXS: a fork of larp (MiniXS.exe, beside the game's own files; its mods in %LOCALAPPDATA%\larp\mods). Its
// settings are larp's (LARP_* variables, F7 its first-person view, F10 its menu) plus F1 for the same menu and F3 for
// its performance panel (read in its settings.ini, 2026-12-10).
bool underMiniXS() {
    static const bool detected = [] {
        std::wstring folder, name;
        programPath(folder, name);
        return _wcsnicmp(name.c_str(), L"minixs", 6) == 0;
    }();
    return detected;
}
// bandaid (dasidk/bandaid): a fork of larp built from source, bandaid.exe in its target\release folder. Its keys are
// larp's (LARP_* switches, F10 its settings menu and the mouse release, F9 its performance panel, F7 its optional
// first-person view; read in its README, 2026-12-10).
static bool underBandaid() {
    static const bool detected = [] {
        std::wstring folder, name;
        programPath(folder, name);
        return _wcsnicmp(name.c_str(), L"bandaid", 7) == 0;
    }();
    return detected;
}
// Nerr: larp.exe in Nerr-Windows-x64\runtime\bin, with "Nerr Launcher.exe" two folders up.
static bool underNerr() {
    static const bool detected = [] {
        std::wstring folder, name;
        programPath(folder, name);
        if (folder.empty() || _wcsnicmp(name.c_str(), L"larp", 4) != 0) return false;
        const DWORD a = GetFileAttributesW((folder + L"..\\..\\Nerr Launcher.exe").c_str());
        return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
    }();
    return detected;
}
// ("# larp-more-better") one folder up.
static bool underLarpMoreBetter() {
    static const bool detected = [] {
        std::wstring folder, name;
        programPath(folder, name);
        if (folder.empty() || _wcsnicmp(name.c_str(), L"larp", 4) != 0) return false;
        for (const wchar_t* file : {L"..\\BUILD.txt", L"..\\README.md"}) {
            char head[24] = {};
            FILE* f = _wfopen((folder + file).c_str(), L"rb");
            if (!f) continue;
            const size_t n = fread(head, 1, sizeof head - 1, f);
            fclose(f);
            const char* h = head;
            if (n >= 2 && h[0] == '#' && h[1] == ' ') h += 2;
            if (strncmp(h, "larp-more-better", 16) == 0) return true;
        }
        return false;
    }();
    return detected;
}
static bool hasFileBeside(const std::wstring& folder, const wchar_t* rel) {
    if (folder.empty()) return false;
    const DWORD a = GetFileAttributesW((folder + rel).c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
static bool containsAsciiCI(const std::wstring& hay, const wchar_t* needle) {
    std::wstring h = hay;
    for (wchar_t& c : h) c = towlower(c);
    return h.find(needle) != std::wstring::npos;
}
// Tequila (recompdev/tequila): VODKA-based port (tequila*.exe, or larp*.exe with tequila-launcher.exe beside it).
static bool underTequila() {
    static const bool detected = [] {
        std::wstring folder, name;
        programPath(folder, name);
        if (name.empty()) return false;
        if (_wcsnicmp(name.c_str(), L"tequila", 7) == 0) return true;
        if (_wcsnicmp(name.c_str(), L"larp", 4) == 0 && hasFileBeside(folder, L"tequila-launcher.exe")) return true;
        return false;
    }();
    return detected;
}
// Suspect (DKSus17/Suspect): dual-engine port (suspect-classic.exe / suspect-native.exe / VIctory-Suspect*.exe).
static bool underSuspect() {
    static const bool detected = [] {
        std::wstring folder, name;
        programPath(folder, name);
        if (name.empty()) return false;
        return _wcsnicmp(name.c_str(), L"suspect", 7) == 0 || _wcsnicmp(name.c_str(), L"victory-suspect", 15) == 0;
    }();
    return detected;
}
static bool underSuspectNative() {
    static const bool detected = [] {
        if (!underSuspect()) return false;
        std::wstring folder, name;
        programPath(folder, name);
        return containsAsciiCI(name, L"native");
    }();
    return detected;
}
static bool underSuspectClassic() { return underSuspect() && !underSuspectNative(); }

// The layer, by the name of the program the game runs in: vodka*.exe (Vodka / Vodka Continued), tequila*.exe (Tequila),
// darner*.exe / suspect-native*.exe (Darner), suspect-classic*.exe / larp*.exe / minixs*.exe / bandaid*.exe (Larp),
// shadder*.exe (Shadder), else VIctory.
Layer layer() {
    static const Layer detected = [] {
        std::wstring folder, nameBuf;
        programPath(folder, nameBuf);
        if (nameBuf.empty()) return Layer::Victory;
        const wchar_t* name = nameBuf.c_str();
        if (_wcsnicmp(name, L"vodka", 5) == 0) return Layer::Vodka;
        if (_wcsnicmp(name, L"tequila", 7) == 0) return Layer::Vodka;
        if (_wcsnicmp(name, L"shadder", 7) == 0) return Layer::Shadder;  // shadder-v10-engine.exe (0.13.1)
        if (_wcsnicmp(name, L"darner", 6) == 0) return Layer::Darner;
        if (_wcsnicmp(name, L"suspect", 7) == 0 || _wcsnicmp(name, L"victory-suspect", 15) == 0) {
            return containsAsciiCI(nameBuf, L"native") ? Layer::Darner : Layer::Larp;
        }
        if (_wcsnicmp(name, L"minixs", 6) == 0) return Layer::Larp;
        if (_wcsnicmp(name, L"bandaid", 7) == 0) return Layer::Larp;
        if (_wcsnicmp(name, L"larp", 4) == 0) {
            if (hasFileBeside(folder, L"vodka-launcher.exe") || hasFileBeside(folder, L"tequila-launcher.exe"))
                return Layer::Vodka;
            return Layer::Larp;
        }
        return Layer::Victory;
    }();
    return detected;
}
bool underDarner() { return layer() == Layer::Darner; }
// to everything here but its name, which its README beside vodka.exe gives ("# vodka-rdna").
static bool underVodkaRdna() {
    static const bool detected = [] {
        if (layer() != Layer::Vodka) return false;
        std::wstring folder, name;
        programPath(folder, name);
        char head[16] = {};
        FILE* f = _wfopen((folder + L"README.md").c_str(), L"rb");
        if (!f) return false;
        const size_t n = fread(head, 1, sizeof head - 1, f);
        fclose(f);
        return n >= 12 && strncmp(head, "# vodka-rdna", 12) == 0;
    }();
    return detected;
}
// Vodka Continued (ClemEsBot1/vodka-continued): detected via executable/folder name or README/marker beside or one folder up.
static bool underVodkaContinued() {
    static const bool detected = [] {
        if (layer() != Layer::Vodka || underTequila()) return false;
        std::wstring folder, name;
        programPath(folder, name);
        if (containsAsciiCI(name, L"vodka-continued") || containsAsciiCI(folder, L"vodka-continued")) return true;
        for (const wchar_t* marker : {L"vodka-continued.exe", L"..\\vodka-continued.exe",
                                      L"vodka-continued-launcher.exe", L"..\\vodka-continued-launcher.exe"}) {
            if (hasFileBeside(folder, marker)) return true;
        }
        for (const wchar_t* doc : {L"README.md", L"..\\README.md", L"CHANGELOG.md", L"..\\CHANGELOG.md"}) {
            FILE* f = _wfopen((folder + doc).c_str(), L"rb");
            if (!f) continue;
            char buf[512] = {};
            const size_t n = fread(buf, 1, sizeof buf - 1, f);
            fclose(f);
            std::string s(buf, n);
            for (char& c : s) c = char(tolower(static_cast<unsigned char>(c)));
            if (s.find("vodka-continued") != std::string::npos || s.find("vodka continued") != std::string::npos)
                return true;
        }
        return false;
    }();
    return detected;
}
const char* layerName() {
    switch (layer()) {
        case Layer::Darner: return underSuspectNative() ? "Suspect Native (darner)" : "darner";
        case Layer::Larp: return underSuspectClassic() ? "Suspect Classic (larp)" : underMiniXS() ? "MiniXS (larp)"
                               : underBandaid() ? "bandaid (larp)" : underNerr() ? "Nerr (larp)"
                               : underLarpMoreBetter() ? "larp-more-better (larp)" : "larp (CNF)";
        case Layer::Vodka: return underTequila() ? "Tequila (Vodka)" : underVodkaContinued() ? "Vodka Continued (Vodka)"
                                : underVodkaRdna() ? "vodka-rdna (Vodka)" : "Vodka";
        case Layer::Shadder: return "SHADDER (larp)";
        default: return "VIctory";
    }
}
std::string keyName(int vk) {
    for (const KeyName& k : kKeyNames) if (k.vk == vk) return k.name;
    return "";
}
int keyFromName(const std::string& name) {
    const std::string n = util::lower(util::trim(name));
    if (n.size() > 2 && n[0] == '0' && n[1] == 'x') {
        const int vk = int(strtol(n.c_str(), nullptr, 16));
        return keyName(vk).empty() ? 0 : vk;
    }
    for (const KeyName& k : kKeyNames) if (util::lower(k.name) == n) return k.vk;
    return 0;
}
bool reservedKey(int vk, std::string* who) {
    if (layer() == Layer::Vodka && vk >= VK_F5 && vk <= VK_F10) {
        static const char* const actions[] = {
            "Vodka's Force On-Foot toggle", "Vodka's cursor lock", "Vodka's first-person view",
            "Vodka's vehicle camera auto-center", "Vodka's performance HUD", "Vodka's settings menu",
        };
        if (who) *who = actions[vk - VK_F5];
        return true;
    }
    if (layer() == Layer::Vodka && (vk == VK_OEM_4 || vk == VK_OEM_6)) {  // 0.11.0: [ and ] can be hotkeys, not under Vodka
        if (who) *who = "Vodka's aim sensitivity";
        return true;
    }
    if (layer() == Layer::Shadder && ((vk >= VK_F5 && vk <= VK_F11) || vk == VK_OEM_4 || vk == VK_OEM_6)) {  // 0.13.1
        static const char* const actions[] = {
            "SHADDER's on-foot mode", "SHADDER's cursor lock", "SHADDER's first-person view",
            "SHADDER's vehicle camera auto-center", "SHADDER's performance HUD", "SHADDER's settings menu",
            "SHADDER's borderless full screen",
        };
        if (who) *who = vk >= VK_F5 && vk <= VK_F11 ? actions[vk - VK_F5] : "SHADDER's aim sensitivity";
        return true;
    }
    if (underDarner() && (vk == VK_F1 || vk == VK_F2 || vk == VK_F3 || vk == VK_F7 || vk == VK_F8)) {
        if (who) *who = vk == VK_F1 ? "darner's settings menu" : vk == VK_F2 ? "darner's what-limits-fps line"
                      : vk == VK_F3 ? "darner's stats panel" : vk == VK_F7 ? "darner's hard GPU flush" : "darner's soft GPU flush";
        return true;
    }
    if (layer() == Layer::Larp) {
        struct Taken { int vk; const char* who; };
        static const Taken kLarp[] = {
            {VK_F2, "the mouse release in GIMZZY's larp"}, {VK_F5, "larp's force on-foot toggle"},
            {VK_F6, "larp's mouse release"}, {VK_F7, "larp's first-person view"},
            {VK_F8, "larp's vehicle camera auto-center"}, {VK_F9, "larp's performance panel"},
            {VK_F10, "larp's settings menu"}, {0, nullptr}};
        static const Taken kNerr[] = {
            {VK_F1, "Nerr's settings"}, {VK_F2, "Nerr's FPS advisor"}, {VK_F3, "Nerr's performance panel"},
            {VK_F4, "Nerr's pipeline panel"}, {VK_F6, "larp's mouse release"}, {VK_F7, "Nerr's Menyoo"},
            {VK_F9, "Nerr's mouse release"}, {VK_F10, "larp's settings menu"}, {0, nullptr}};
        static const Taken kMiniXS[] = {
            {VK_F1, "MiniXS's settings menu"}, {VK_F3, "MiniXS's performance panel"},
            {VK_F5, "MiniXS's force on-foot toggle"}, {VK_F6, "MiniXS's mouse capture"},
            {VK_F7, "MiniXS's first-person view"}, {VK_F8, "MiniXS's vehicle camera auto-center"},
            {VK_F10, "MiniXS's settings menu"}, {VK_F12, "MiniXS's screenshot"}, {0, nullptr}};
        static const Taken kSuspectClassic[] = {
            {VK_F3, "Suspect's benchmark comparison"}, {VK_F5, "Suspect's force on-foot toggle"},
            {VK_F6, "Suspect's cursor lock"}, {VK_F7, "Suspect's first-person view"},
            {VK_F8, "Suspect's vehicle camera auto-center"}, {VK_F9, "Suspect's performance HUD"},
            {VK_F10, "Suspect's settings menu"}, {0, nullptr}};
        const Taken* t = underSuspectClassic() ? kSuspectClassic : underMiniXS() ? kMiniXS : underNerr() ? kNerr : kLarp;
        for (; t->vk; ++t)
            if (t->vk == vk) {
                if (who) *who = t->who;
                return true;
            }
    }
    if (vk > 0 && vk == vhKey(0)) {
        if (who) *who = "ViceHook's console";
        return true;
    }
    if (vk > 0 && vk == vhKey(1)) {
        if (who) *who = "ViceHook's plugin reload (Settings > Hotkeys > Reload Plugins)";
        return true;
    }
    return false;
}

// older ViceHook.dll, or another one, has ` and Insert for good.
namespace {
struct VhKeys {
    int (*get)(int) = nullptr;
    BOOL (*set)(int, int) = nullptr;
    void (*reload)() = nullptr;
};
const VhKeys& vhKeys() {
    static const VhKeys k = [] {
        VhKeys r;
        if (HMODULE vh = GetModuleHandleW(L"ViceHook.dll")) {
            r.get = reinterpret_cast<int (*)(int)>(reinterpret_cast<void*>(GetProcAddress(vh, "getHookKey")));
            r.set = reinterpret_cast<BOOL (*)(int, int)>(reinterpret_cast<void*>(GetProcAddress(vh, "setHookKey")));
            r.reload = reinterpret_cast<void (*)()>(reinterpret_cast<void*>(GetProcAddress(vh, "requestPluginReload")));
        }
        if (!r.get || !r.set) r.get = nullptr, r.set = nullptr;
        return r;
    }();
    return k;
}
}  // namespace
int vhKey(int which) {
    if (which < 0 || which > 1) return 0;
    if (const auto get = vhKeys().get) {
        const int vk = get(which);
        return vk > 0 && vk < 256 ? vk : 0;
    }
    return which == 0 ? VK_OEM_3 : VK_INSERT;
}
bool vhKeysChangeable() { return vhKeys().set != nullptr; }
bool vhSetKey(int which, int vk) {
    if (!vhKeys().set || which < 0 || which > 1) return false;
    if (vhKeys().set(which, vk) == FALSE) return false;
    if (vk && vk < 256 && g_swallowUp == vk) g_swallowUp = 0;  // ViceHook takes its release now: nothing left to swallow
    return true;
}
bool vhReloadable() { return vhKeys().reload != nullptr; }
bool vhReload() {
    if (!vhKeys().reload) return false;
    vhKeys().reload();
    return true;
}
// A key you picked that KastCity keeps: one it can use, and not one the emulator has (it would do both).
static bool pickedKey(int vk) { return vk && !keyName(vk).empty() && !reservedKey(vk, nullptr); }
int autoHotkey(Hotkey h) {
    switch (layer()) {
        case Layer::Darner: return kAutoDarner[int(h)];
        case Layer::Larp: return (underSuspectClassic() ? kAutoSuspectClassic : underMiniXS() ? kAutoMiniXS
                                      : underNerr() ? kAutoNerr : underLarpMoreBetter() ? kAutoLmb : kAutoLarp)[int(h)];
        case Layer::Vodka: return kAutoVodka[int(h)];
        case Layer::Shadder: return kAutoShadder[int(h)];
        default: return kAutoVictory[int(h)];
    }
}
// The key in effect: the one you picked, else this emulator's automatic one, else (when a key you picked for
// another hotkey, or an automatic one before it, has that) the first spare nobody has. Two hotkeys never share a key.
int hotkey(Hotkey h) {
    if (h == Hotkey::ReloadPlugins) return vhKey(1);  // ViceHook's own key (Insert unless changed), 0 for none
    const int i = int(h);
    if (settings.keys[i] < 0) return 0;  // no key (0.11.0: Esc on its row)
    if (pickedKey(settings.keys[i])) return settings.keys[i];
    int used[int(Hotkey::Count)] = {}, n = 0;
    for (int j = 0; j < int(Hotkey::Count); ++j)
        if (j != i && j != int(Hotkey::ReloadPlugins) && pickedKey(settings.keys[j])) used[n++] = settings.keys[j];
    for (int j = 0; j < i; ++j)
        if (!pickedKey(settings.keys[j])) used[n++] = hotkey(Hotkey(j));
    const auto free = [&](int vk) {
        for (int k = 0; k < n; ++k) if (used[k] == vk) return false;
        return !reservedKey(vk, nullptr);
    };
    const int a = autoHotkey(h);
    if (!a || free(a)) return a;  // 0: no automatic key (Teleport to Waypoint, Undo Last Teleport, Auto Drive), none picked
    for (int vk : kSpare) if (free(vk)) return vk;
    return a;
}
const char* hotkeyLabel(Hotkey h) { return kHotkeyLabels[int(h)]; }
const char* hotkeyIniKey(Hotkey h) { return kHotkeyIni[int(h)]; }
void captureKey(std::function<void(int)> done) {
    g_captureAny = false;
    g_capturedMods = 0;
    g_captureDone = std::move(done);
    g_captured = -1;
    g_capFirst = 0;
    g_capLone = false;
    g_padSwallow |= g_padNow;  // the A that pressed the row isn't the first button of a combo
    g_captureSince = util::now();
    g_capturing = true;
}
bool capturingKey() { return g_capturing; }
void captureAnyKey(std::function<void(int)> done) {
    captureKey(std::move(done));
    g_captureAny = true;
}

// use. Not the menu's own (arrows, Enter, Backspace, -, numpad 0 2 4 5 6 8), Esc (the game's pause menu; it clears a key
// being picked), the modifiers, or ViceHook's console key (`).
std::string bindKeyName(int vk) {
    std::string n = keyName(vk);
    if (!n.empty()) return n;
    switch (vk) {
    case 'W': return "W";
    case 'A': return "A";
    case 'S': return "S";
    case 'D': return "D";
    case VK_SPACE: return "Space";
    case VK_TAB: return "Tab";
    case VK_NUMPAD1: return "Num 1";
    case VK_NUMPAD3: return "Num 3";
    case VK_NUMPAD7: return "Num 7";
    }
    return "";
}
int bindKeyFromName(const std::string& name) {
    const std::string n = util::lower(util::trim(name));
    if (n.empty()) return 0;
    if (n.size() > 2 && n[0] == '0' && n[1] == 'x') {
        const int vk = int(strtol(n.c_str(), nullptr, 16));
        return bindKeyName(vk).empty() ? 0 : vk;
    }
    for (int vk = 1; vk < 256; ++vk) {
        const std::string k = bindKeyName(vk);
        if (!k.empty() && util::lower(k) == n) return vk;
    }
    return 0;
}

void pickRow(std::function<void(int, int)> done) { g_pick = std::move(done); }
bool pickingRow() { return bool(g_pick); }
void cancelPick() { g_pick = nullptr; }

namespace {
struct PadButton { WORD bit; const char* ini; const char* xbox; const char* ps; const char* nin; };
// In the order a combo is named: the button you hold first (shoulders, triggers), then the one you press. Nintendo
// labels by position, as the menu's own (the bottom button is B there, as A is on Xbox).
const PadButton kPadButtons[] = {
    {0x0100, "LB", "LB", "L1", "L"},       {0x0200, "RB", "RB", "R1", "R"},       {kPadLT, "LT", "LT", "L2", "ZL"},
    {kPadRT, "RT", "RT", "R2", "ZR"},       {0x0040, "LS", "LS", "L3", "L Stick"}, {0x0080, "RS", "RS", "R3", "R Stick"},
    {0x0020, "View", "View", "Share", "-"}, {0x0010, "Menu", "Menu", "Options", "+"},
    {0x1000, "A", "A", "Cross", "B"},       {0x2000, "B", "B", "Circle", "A"},     {0x4000, "X", "X", "Square", "Y"},
    {0x8000, "Y", "Y", "Triangle", "X"},    {0x0001, "Up", "Up", "Up", "Up"},      {0x0002, "Down", "Down", "Down", "Down"},
    {0x0004, "Left", "Left", "Left", "Left"}, {0x0008, "Right", "Right", "Right", "Right"},
};
int bitCount(int m) { int n = 0; for (; m; m &= m - 1) ++n; return n; }
bool validCombo(int c) { return c > 0 && c <= 0xFFFF && bitCount(c) == 2; }
WORD g_comboFresh = 0;  // 0.13.0: the combos whose two buttons went down within the window, this frame (padGuard)
bool comboPressed(int c) {
    const WORD live = WORD(g_padNow & ~g_padSwallow);
    if (!validCombo(c) || (live & c) != c || (g_padPrev & c) == c) return false;
    // A combo is two buttons pressed together, not one held for gameplay and another pressed later (R1 held in cover,
    // then Left): the second has to come within the window of the first.
    return settings.padWindow <= 0 || (g_comboFresh & c) == c;
}
}  // namespace
int padCombo(Hotkey h) {
    const int c = settings.pads[int(h)];
    if (validCombo(c)) return c;
    return h == Hotkey::Menu ? kMenuPadAuto : 0;
}
std::string padComboName(int combo, bool forIni) {
    if (!validCombo(combo)) return std::string();
    const int fam = util::padFamily();
    std::string out;
    for (const PadButton& b : kPadButtons) {
        if (!(combo & b.bit)) continue;
        if (!out.empty()) out += forIni ? "+" : " + ";
        out += forIni ? b.ini : fam == 1 ? b.ps : fam == 2 ? b.nin : b.xbox;
    }
    return out;
}
std::string padButtonName(int bit) {  // 0.12.0: one button, in the labels of the pad in use ("A", "Cross", "RB")
    const int fam = util::padFamily();
    for (const PadButton& b : kPadButtons)
        if (b.bit == bit) return fam == 1 ? b.ps : fam == 2 ? b.nin : b.xbox;
    return std::string();
}
int padComboFromName(const std::string& s) {
    int c = 0;
    size_t at = 0;
    const std::string n = util::lower(util::trim(s));
    while (at <= n.size()) {
        size_t plus = n.find('+', at);
        if (plus == std::string::npos) plus = n.size();
        const std::string part = util::trim(n.substr(at, plus - at));
        int bit = 0;
        for (const PadButton& b : kPadButtons) if (util::lower(b.ini) == part) bit = b.bit;
        if (!bit || (c & bit)) return 0;
        c |= bit;
        at = plus + 1;
    }
    return validCombo(c) ? c : 0;
}
bool reservedPad(int combo, std::string* who) {
    if (combo == (0x0200 | 0x0008)) {  // RB + d-pad right
        if (who) *who = "ViceMenu's menu";
        return true;
    }
    return false;
}
bool captureLonePad() { return g_capturing && g_capLone; }
bool padComboHeld(int combo) { return validCombo(combo) && (WORD(g_padNow & ~g_padSwallow) & combo) == combo; }
bool padComboPressed(int combo) { return !textInputActive() && !g_capturing && comboPressed(combo); }
// A hotkey's key, or its pad combo, went down this frame. A combo with a button the open menu moves with (the d-pad, A,
// B) waits until the menu is closed, so it never moves the menu as well.
bool hotkeyPressed(Hotkey h) {
    if (textInputActive() || g_capturing || phone::isTyping()) return false;
    if (h != Hotkey::ReloadPlugins && keyPressed(hotkey(h))) {  // ViceHook runs its own reload key
        if (!(hotkey(h) == VK_F12 && (keyMods(VK_F12) & kModCtrl) && underLarpMoreBetter())) return true;
    }
    const int c = padCombo(h);
    if (!c || (isOpen() && (c & kPadNav))) return false;
    return comboPressed(c);
}

// Keyboard handler (script thread). While a key is being captured, key presses go to the capture, not the menu.
void onKeyboard(DWORD key, WORD, BYTE, BOOL, BOOL alt, BOOL wasDown, BOOL isUp) {
    if (key >= 256) return;
    if (g_capturing && !isUp) {
        if (isPadKey(int(key)) || isModifier(int(key))) {  // pad buttons: held, for a combo (when only this handler sees
            g_down[key] = true;                          // the pad), never a press; Ctrl / Alt / Shift: held for Alt+E
            return;
        }
        if (wasDown || g_captured >= 0) return;  // auto-repeat (the Enter that started it); one key per capture
        // - or Num 0 (the menu's Back keys): cancelled, nothing changes.
        if (key == VK_ESCAPE) {
            g_captured = kCaptureClear;
            g_swallowUp = int(key);
            g_down[key] = true;
        } else if (key == VK_BACK || key == VK_OEM_MINUS || key == VK_NUMPAD0) {
            g_captured = 0;
            g_swallowUp = int(key);
        } else if (!(g_captureAny ? bindKeyName(int(key)) : keyName(int(key))).empty()) {
            g_captured = int(key), g_swallowUp = int(key);
            g_capturedMods = g_captureAny ? modsFrom(alt) : 0;
        }
        return;  // a key that can't be a hotkey: keep waiting, and don't let it move the menu
    }
    if (isUp && int(key) == g_swallowUp) {
        g_swallowUp = 0;
        g_down[key] = false;
        return;
    }
    g_down[key] = !isUp;
    if (isUp) g_keyStale[key] = false;  // let go: the menu's again
    if (!isUp) {
        if (isPadKey(int(key))) {
            const DWORD t = GetTickCount();
            if (t - g_pollPressAt[key] < 300) return;  // the poll already counted this press
            g_handlerPressAt[key] = t;
        }
        ++g_presses[key];
        g_pressMods[key] = modsFrom(alt);
        g_usingPad = isPadKey(int(key));
    }
}

// UI fiber, each frame: finish a capture.
static void captureTick(double now) {
    if (!g_capturing) return;
    // The pad: hold one button and press another. A single button let go on its own isn't a hotkey (B: cancel).
    if (g_captured < 0) {
        const WORD live = WORD(g_padNow & ~g_padSwallow), fresh = WORD(live & ~g_padPrev);
        auto lowest = [](WORD m) { return WORD(m & (~m + 1)); };
        if (!g_capFirst && fresh) {
            g_capFirst = lowest(fresh);
            const WORD more = WORD(fresh & ~g_capFirst);
            if (more) g_captured = kPadCaptured | g_capFirst | lowest(more);  // two pressed at once
        } else if (g_capFirst && (live & g_capFirst) && (fresh & ~g_capFirst)) {
            g_captured = kPadCaptured | g_capFirst | lowest(WORD(fresh & ~g_capFirst));
        } else if (g_capFirst && !(live & g_capFirst)) {
            if (g_capFirst == 0x2000 && !live) g_captured = 0;  // B alone: cancel
            else g_capLone = true;
            g_capFirst = 0;
        }
    }
    int got = g_captured;
    if (got < 0 && now - g_captureSince > 10.0) got = 0;  // nothing pressed: give up
    if (got < 0) return;
    g_capturing = false;
    g_captured = -1;
    g_capFirst = 0;
    g_capLone = false;
    g_padSwallow |= g_padNow;  // the buttons of the combo (or the B) don't reach the menu as they're let go
    if (got == kCaptureClear) g_keepAllUntil = now + 0.5;  // Esc: kept from the game (its pause menu) a moment longer
    auto done = std::move(g_captureDone);
    g_captureDone = nullptr;
    if (done) done(got);
}

bool keyDown(int vk) { return vk > 0 && vk < 256 && g_down[vk]; }
bool keyPressed(int vk) { return vk > 0 && vk < 256 && g_pressedNow[vk]; }
int keyMods(int vk) { return vk > 0 && vk < 256 ? g_pressMods[vk] : 0; }
int modsNow() { return modsFrom(FALSE); }
int capturedMods() { return g_capturedMods; }
std::string modsName(int mods) {
    std::string s;
    if (mods & kModCtrl) s += "Ctrl+";
    if (mods & kModAlt) s += "Alt+";
    if (mods & kModShift) s += "Shift+";
    return s;
}

// the window it picked as the game's has focus; under some larp builds in full screen that check fails (reported:
// the pad wouldn't open the menu), so the buttons the menu uses are also taken from getPadState / XInput here.
// Both routes set the same keys, so a press seen by both is still one press. Only while a window of this process
// gameInView) while another program is in front but the game is in plain view, nothing of that program over it:
// Discord on the other monitor. ViceHook keeps the menu shown then. The keyboard still needs the game in front: keys
// are typed into the program in front.
static bool gameInFront() {
    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    if (fg) GetWindowThreadProcessId(fg, &pid);
    return fg && pid == GetCurrentProcessId();
}
static bool padReachesMenu() {
    if (gameInFront()) return true;
    using InView = BOOL (*)();
    static const InView inView = [] {
        HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
        return vh ? reinterpret_cast<InView>(reinterpret_cast<void*>(GetProcAddress(vh, "gameInView"))) : nullptr;
    }();
    return inView && inView() != FALSE;
}

// pads), the triggers as LT / RT (on past half way, off under a quarter, so a resting finger doesn't flicker), and,
// when padState has no pad at all, the pad buttons ViceHook passed to the keyboard handler.
static WORD padBits(const util::Pad& pad, bool any) {
    static bool lt = false, rt = false;
    lt = pad.leftTrigger > (lt ? 64 : 128);
    rt = pad.rightTrigger > (rt ? 64 : 128);
    WORD b = WORD((any ? pad.buttons : 0) & ~(kPadLT | kPadRT));
    if (lt) b |= kPadLT;
    if (rt) b |= kPadRT;
    if (!any) {
        static const struct { int vk; WORD bit; } kKeys[] = {
            {VK_GAMEPAD_A, 0x1000}, {VK_GAMEPAD_B, 0x2000}, {VK_GAMEPAD_X, 0x4000}, {VK_GAMEPAD_Y, 0x8000},
            {VK_GAMEPAD_LEFT_SHOULDER, 0x0100}, {VK_GAMEPAD_RIGHT_SHOULDER, 0x0200}, {VK_GAMEPAD_LEFT_TRIGGER, kPadLT},
            {VK_GAMEPAD_RIGHT_TRIGGER, kPadRT}, {VK_GAMEPAD_DPAD_UP, 0x0001}, {VK_GAMEPAD_DPAD_DOWN, 0x0002},
            {VK_GAMEPAD_DPAD_LEFT, 0x0004}, {VK_GAMEPAD_DPAD_RIGHT, 0x0008}, {VK_GAMEPAD_MENU, 0x0010},
            {VK_GAMEPAD_VIEW, 0x0020}, {VK_GAMEPAD_LEFT_THUMBSTICK_BUTTON, 0x0040}, {VK_GAMEPAD_RIGHT_THUMBSTICK_BUTTON, 0x0080}};
        for (const auto& k : kKeys) if (g_down[k.vk]) b |= k.bit;
    }
    return b;
}

// cover). Now the buttons of every pad combo set (the menu's and the hotkeys') are kept from the game's pad reading
// (pads::guardPad) the moment they go down, and either:
//   - the other button of a combo follows within the window (pad_combo_window, 150 ms): a combo; the game never gets
//     either button, until both are let go;
//   - the window passes with it still held: it's the game's; handed on from then while it's held;
//   - it's let go first (a tap): handed on to the game as a tap of the same length (60 ms at least), just later.
// So a combo is two buttons pressed together, and the buttons on their own still do in the game what they did, up to
// the window late. With the window at 0, or where the game's pad reading has no filter, nothing is kept (as before).
// pause menu, map, settings or photo mode stopped KastCity's frames, they stayed kept: RB and d-pad Left (B with
// LB + B) did nothing there, and neither did the keys the layer turns into them. The game's filter now lets go by
// itself 250 ms after KastCity's last frame (pads::guardPad). And a guarded button the layer hands the game that
// KastCity's own pad reading doesn't have (larp's stand-in pad from the keyboard, or a pad KastCity can't read) is
// handed on as soon as it's clearly not the pad's (layerOnly below): only a pad KastCity reads makes a combo.
namespace {
enum : uint8_t { kGIdle, kGPending, kGPassed, kGChord };
struct GuardBit { uint8_t state = kGIdle; double since = 0, replayUntil = 0; };
GuardBit g_guard[16];
bool g_guardOn = false;
// (KastCity's pad hasn't had the button for kLayerQuiet), and stops counting the moment KastCity's pad has it (the
// layer saw that pad first): after kLayerFrames frames and kLayerSecs it's handed on while held; let go sooner, it's
// handed on as a tap, as a pad's tap is.
struct LayerBit { int frames = 0; double since = 0, padAt = -1e9, replayUntil = 0; bool passed = false; };
LayerBit g_layerOnly[16];
WORD g_layerPrev = 0;
constexpr int kLayerFrames = 3;
constexpr double kLayerSecs = 0.05, kLayerQuiet = 0.1;
void layerOnly(WORD all, WORD down, double now) {
    uint32_t got = 0;
    const bool have = pads::layerButtons(&got);
    const WORD layer = have ? WORD(got) : 0, rose = WORD(layer & ~g_layerPrev);
    g_layerPrev = layer;
    for (int x = 0; x < 16; ++x) {
        const WORD bit = WORD(1u << x);
        LayerBit& lb = g_layerOnly[x];
        if (!(all & bit) || !have) { lb = LayerBit{}; continue; }
        if (down & bit) {  // KastCity's pad has it: the guard's own (and a press the layer saw first isn't the keyboard's)
            lb.padAt = now, lb.frames = 0, lb.passed = false;
            continue;
        }
        if (!(layer & bit)) {
            if (lb.frames && !lb.passed) lb.replayUntil = now + std::max(now - lb.since, 0.06);  // a tap
            lb.frames = 0, lb.passed = false;
            continue;
        }
        if (!lb.frames) {
            if (!(rose & bit) || now - lb.padAt < kLayerQuiet) continue;  // held over from the pad (a combo let go)
            lb.since = now;
        }
        ++lb.frames;
        if (lb.frames >= kLayerFrames && now - lb.since >= kLayerSecs) lb.passed = true;
    }
}
void layerOnlyReset() {
    for (LayerBit& lb : g_layerOnly) lb = LayerBit{};
    g_layerPrev = 0;
}
void padGuard(bool reading, double now) {
    g_comboFresh = 0;
    const double win = settings.padWindow / 1000.0;
    int combos[int(Hotkey::Count) + 64];
    int n = 0;
    WORD all = 0;
    for (int h = 0; h < int(Hotkey::Count); ++h) {
        const int c = padCombo(Hotkey(h));
        if (validCombo(c)) combos[n++] = c;
    }
    n += keybinds::padCombos(combos + n, 64);  // Key Bindings' pad combos too
    {
        int k = 0;
        for (int i = 0; i < n; ++i)
            if (validCombo(combos[i])) combos[k++] = combos[i], all |= WORD(combos[i]);
        n = k;
    }
    const WORD down = g_padNow, prev = g_padPrev, fresh = WORD(down & ~prev);
    for (int x = 0; x < 16; ++x) {
        const WORD bit = WORD(1u << x);
        GuardBit& gb = g_guard[x];
        if (!(all & bit)) { gb = GuardBit{}; continue; }
        if (fresh & bit) {
            bool chord = false;
            for (int i = 0; i < n; ++i) {
                if (!(combos[i] & bit)) continue;
                const WORD other = WORD(combos[i] & ~bit);
                int y = 0;
                while (y < 15 && !(other & (1u << y))) ++y;
                const bool otherNew = (fresh & other) != 0;
                const bool otherWaiting = (down & other) && g_guard[y].state == kGPending && now - g_guard[y].since <= win;
                if (otherNew || otherWaiting || g_guard[y].state == kGChord) {
                    if (otherNew || otherWaiting) g_comboFresh |= WORD(combos[i]);
                    g_guard[y].state = kGChord;
                    chord = true;
                }
            }
            gb.state = chord ? kGChord : kGPending;
            gb.since = now;
            continue;
        }
        if (!(down & bit)) {
            if (gb.state == kGPending) gb.replayUntil = now + std::max(now - gb.since, 0.06);  // a tap: the game gets it now
            gb.state = kGIdle;
        } else if (gb.state == kGPending && now - gb.since > win) {
            gb.state = kGPassed;
        }
    }
    // with it (LB + RB, L3 + R3, a trigger): that's the game's own two-button press, so the game gets it now, not up
    // to the window late or after the other button (Focus wouldn't start).
    if (const WORD freshAny = WORD(fresh & ~g_padSwallow)) {
        for (int x = 0; x < 16; ++x) {
            GuardBit& gb = g_guard[x];
            if (gb.state != kGPending) continue;
            const WORD bit = WORD(1u << x);
            WORD partners = 0;
            for (int i = 0; i < n; ++i)
                if (combos[i] & bit) partners |= WORD(combos[i] & ~bit);
            if (freshAny & WORD(~(bit | partners))) gb.state = kGPassed;
        }
    }
    if (win <= 0 || !reading || !all) {  // no guard: the game reads the buttons as it always did
        if (g_guardOn) pads::guardPad(0, 0, 0), g_guardOn = false;
        layerOnlyReset();
        return;
    }
    layerOnly(all, down, now);
    WORD pass = 0;
    double passFor = 0;
    for (int x = 0; x < 16; ++x) {
        const GuardBit& gb = g_guard[x];
        const LayerBit& lb = g_layerOnly[x];
        if (gb.state == kGPassed || lb.passed) pass |= WORD(1u << x), passFor = std::max(passFor, 0.15);
        else if (gb.replayUntil > now) pass |= WORD(1u << x), passFor = std::max(passFor, gb.replayUntil - now);
        else if (lb.replayUntil > now) pass |= WORD(1u << x), passFor = std::max(passFor, lb.replayUntil - now);
    }
    if (isOpen()) pass &= WORD(~kPadNav);  // the open menu's own buttons stay the menu's
    const WORD hide = WORD(all & ~(kPadLT | kPadRT));  // the triggers are analog to the game: never kept
    g_guardOn = pads::guardPad(hide, pass, uint32_t(passFor * 1000.0 + 0.5)) || g_guardOn;
}
}  // namespace

static void pollPad() {
    static const struct { WORD bit; int vk; } kMap[] = {
        {0x0001, VK_GAMEPAD_DPAD_UP}, {0x0002, VK_GAMEPAD_DPAD_DOWN}, {0x0004, VK_GAMEPAD_DPAD_LEFT},
        {0x0008, VK_GAMEPAD_DPAD_RIGHT}, {0x0200, VK_GAMEPAD_RIGHT_SHOULDER}, {0x1000, VK_GAMEPAD_A},
        {0x2000, VK_GAMEPAD_B},
    };
    static WORD s_last = 0;
    util::Pad pad{};
    const bool front = padReachesMenu();
    const bool any = util::padState(&pad) && front;
    g_padPrev = g_padNow;
    g_padNow = front ? padBits(pad, any) : 0;
    g_padSwallow &= g_padNow;  // a swallowed button counts again once it's been let go
    padGuard(front && any, util::now());
    const WORD now = (any && !g_capturing) ? WORD(pad.buttons & ~g_padSwallow) : 0;
    for (const auto& m : kMap) {
        const bool was = (s_last & m.bit) != 0, is = (now & m.bit) != 0;
        if (is && !was) {
            g_down[m.vk] = true;
            const DWORD t = GetTickCount();
            if (t - g_handlerPressAt[m.vk] >= 300) {  // not already counted by the handler: one press, one step
                ++g_presses[m.vk];
                g_usingPad = true;
                g_pollPressAt[m.vk] = t;
            }
        } else if (!is && was) g_down[m.vk] = false;
    }
    s_last = now;
}

// ViceHook's overlay window ("ViceHookOverlay", this process), kept once found and checked with IsWindow; while there is
static HWND overlayWindow(double now) {
    static HWND s_found = nullptr;
    static double s_lookedAt = -1e9;
    if (s_found && IsWindow(s_found)) return s_found;
    s_found = nullptr;
    if (now - s_lookedAt < 1.0) return nullptr;
    s_lookedAt = now;
    struct Find { HWND hwnd; } f{nullptr};
    EnumWindows([](HWND h, LPARAM p) -> BOOL {
        DWORD wp = 0;
        GetWindowThreadProcessId(h, &wp);
        wchar_t cls[32] = {};
        if (wp == GetCurrentProcessId() && GetClassNameW(h, cls, 32) && wcscmp(cls, L"ViceHookOverlay") == 0) {
            reinterpret_cast<Find*>(p)->hwnd = h;
            return FALSE;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&f));
    return s_found = f.hwnd;
}

// only while it was in front, so under larp's full screen (a borderless window) the menu could stay hidden; the new
// build covers whichever game window is in front and logs it ("overlay: ..." lines). If the menu is open, the game is
// in front, and the overlay still isn't showing, say why in the log (once per open): which window was in front,
// whether it fills the screen, and which window the overlay covers.
static void overlayWatch(double now, bool open) {
    static double s_hiddenSince = 0;
    static bool s_logged = false;
    if (!open) { s_hiddenSince = 0; s_logged = false; return; }
    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    if (fg) GetWindowThreadProcessId(fg, &pid);
    if (!fg || pid != GetCurrentProcessId()) { s_hiddenSince = 0; return; }
    // on the game's script thread): looked for again at most once a second while it isn't there.
    struct Find { HWND hwnd; } f{overlayWindow(now)};
    if (f.hwnd && IsWindowVisible(f.hwnd)) { s_hiddenSince = 0; return; }
    if (!s_hiddenSince) s_hiddenSince = now;
    if (s_logged || now - s_hiddenSince < 2.0) return;
    s_logged = true;
    RECT wr{}, mr{};
    GetWindowRect(fg, &wr);
    MONITORINFO mi{sizeof mi};
    if (GetMonitorInfoW(MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST), &mi)) mr = mi.rcMonitor;
    wchar_t cls[64] = {};
    GetClassNameW(fg, cls, 64);
    const bool fills = wr.left <= mr.left && wr.top <= mr.top && wr.right >= mr.right && wr.bottom >= mr.bottom;
    HWND owner = f.hwnd ? GetWindow(f.hwnd, GW_OWNER) : nullptr;
    util::log("menu open but ViceHook's overlay isn't showing: game window %p (class %ls, %ldx%ld%s, style 0x%08lX), "
              "overlay %s, drawn over window %p%s. Use the ViceHook.dll from the latest KastCity download (its log has "
              "an \"overlay: ready\" line); with it, the overlay: lines above say why the menu is hidden.",
              (void*)fg, cls, wr.right - wr.left, wr.bottom - wr.top, fills ? ", fills the screen" : "",
              (unsigned long)GetWindowLongW(fg, GWL_STYLE), f.hwnd ? "exists" : "not created", (void*)owner,
              owner && owner != fg ? " (not the window in front: ViceHook picked another window)" : "");
}

static void updateInput(double now) {
    overlayWatch(now, isOpen());
    pollPad();
    for (int k = 0; k < 256; ++k) {
        g_pressedNow[k] = g_presses[k] > 0;
        g_presses[k] = 0;
    }
    const bool openNow = isOpen();
    if (openNow && !g_menuWasOpen)
        for (int vk : kMenuNavKeys)
            if (g_down[vk] && !g_pressedNow[vk]) markStale(vk, now, false);
    g_menuWasOpen = openNow;
    for (int k = 0; k < 256; ++k) {
        if (!g_keyStale[k]) continue;
        if (!g_down[k]) { g_keyStale[k] = false; continue; }
        if (!isPadKey(k) && !g_staleSaid[k] && now - g_staleAt[k] >= kStaleSay) {
            g_staleSaid[k] = true;
            std::string name = keyName(k);
            if (name.empty()) name = stuckKeyName(k);
            util::notify(i18n::tr("%s reads as held, so the menu leaves it alone. If you aren't pressing it, Windows "
                                  "missed its release: press %s and let go once.").c_str(), name.c_str(), name.c_str());
        }
    }
    auto live = [](int vk) { return !g_keyStale[vk]; };
    // The menu's pad combo (RB + d-pad left until you pick another): while its other button is held, a menu button in
    // it is the combo, not a step (RB + Left closes the menu without moving a value first).
    const int menuPad = padCombo(Hotkey::Menu);
    const WORD livePad = WORD(g_padNow & ~g_padSwallow);
    auto navPad = [&](int vk, WORD bit) -> std::pair<bool, bool> {
        if ((menuPad & bit) && (livePad & (menuPad & ~bit))) return {false, false};
        return {g_down[vk] && live(vk), g_pressedNow[vk] && live(vk)};
    };
    auto raw = [&](int b) -> std::pair<bool, bool> {  // {held, pressed this frame}
        auto any = [&](std::initializer_list<int> vks, int padVk, WORD padBit) {
            bool h = false, p = false;
            for (int vk : vks) { h = h || (g_down[vk] && live(vk)); p = p || (g_pressedNow[vk] && live(vk)); }
            const auto pd = navPad(padVk, padBit);
            return std::make_pair(h || pd.first, p || pd.second);
        };
        switch (b) {
        case B_UP:     return any({VK_UP, VK_NUMPAD8}, VK_GAMEPAD_DPAD_UP, 0x0001);
        case B_DOWN:   return any({VK_DOWN, VK_NUMPAD2}, VK_GAMEPAD_DPAD_DOWN, 0x0002);
        case B_LEFT:   return any({VK_LEFT, VK_NUMPAD4}, VK_GAMEPAD_DPAD_LEFT, 0x0004);
        case B_RIGHT:  return any({VK_RIGHT, VK_NUMPAD6}, VK_GAMEPAD_DPAD_RIGHT, 0x0008);
        case B_SELECT: return any({VK_RETURN, VK_NUMPAD5}, VK_GAMEPAD_A, 0x1000);
        case B_BACK:   return any({VK_BACK, VK_NUMPAD0, VK_OEM_MINUS}, VK_GAMEPAD_B, 0x2000);
        case B_TOGGLE: {
            // The menu hotkey, or its pad combo (RB + d-pad LEFT unless you picked another; ViceMenu uses RB + d-pad right).
            const bool pad = !g_capturing && padComboHeld(menuPad);
            const bool padP = !g_capturing && comboPressed(menuPad);
            const int key = hotkey(Hotkey::Menu);
            const bool kb = !textInputActive();  // a letter or digit menu key while you type a name is text, not the menu
            return {(kb && g_down[key]) || pad, (kb && g_pressedNow[key]) || padP};
        }
        }
        return {false, false};
    };
    for (int b = 0; b < B_COUNT; ++b) {
        auto [held, pressed] = raw(b);
        BtnState& s = g_btn[b];
        if (g_btnSwallow[b]) {  // the Backspace (Enter...) that was typing: not the menu's, even held
            if (held) { s.pressed = s.fired = false; s.down = held; continue; }
            g_btnSwallow[b] = false;
        }
        s.pressed = pressed;
        s.fired = false;
        if (pressed) {
            s.downAt = now;
            s.nextAt = now + kRepeatDelay;
            s.fired = true;
        } else if (held && s.down && now >= s.nextAt) {
            bool stuck = false;  // 0.13.1: repeating for kRepeatMost: its keyboard keys aren't the menu's till let go
            if (b < B_TOGGLE && now - s.downAt > kRepeatMost)
                for (int vk : kBtnKeys[b])
                    if (vk && g_down[vk] && live(vk)) markStale(vk, now, true), stuck = true;
            if (stuck) {
                held = raw(b).first;  // a pad button held as well still counts
                s.downAt = s.nextAt = now + kRepeatDelay;
            } else {
                s.nextAt = now + ((now - s.downAt) > kFastAfter ? kRepeatFast : kRepeatRate);
                s.fired = true;  // one step per frame at most: holding never skips a row
            }
        }
        s.down = held;
    }
}

static bool anyMenuKeyHeld() {
    for (const BtnState& s : g_btn)
        if (s.down) return true;
    return false;
}

// ---------------------------------------------------------------------------------------------
//  Text entry
// ---------------------------------------------------------------------------------------------
namespace {
// nothing else hearing the keys while you type.
// ViceHook calls the keyboard handler once per key transition (never for Windows' auto-repeat), so a held key repeats
// here: after kRepeatDelay, every kRepeatRate (Windows' defaults are about 0.5 s and 30 a second).
constexpr double kRepeatDelayText = 0.42, kRepeatRateText = 0.033;
constexpr size_t kTextMax = 40;  // characters (not bytes) a text box takes, typed or pasted

struct TextEntry {
    bool active = false, live = false;
    bool all = false;            // Ctrl+A: everything selected (the next character, paste or delete replaces it)
    std::string prompt, value;   // value: UTF-8
    size_t caret = 0;            // byte offset, on a character boundary
    std::function<void(const std::string&)> done;  // a text box: Enter
    std::function<void(const std::string&)> onChange;  // live
    std::function<void()> onEnter, onEnd;              // live
    int repVk = 0;               // the key that repeats while held (the last one pressed), 0 none
    double repNext = 0;
    double repSince = 0;         // 0.13.1: when it was pressed (a repeat stops after kRepeatMost: a stuck key, #260)
} g_text;
// Keys held when a text box closed: kept from the game (and the key messages from the game window) until let go, so the
// Enter or Esc that closed it, or a held Backspace, doesn't reach it (Esc is the game's pause menu).
bool g_typedHeld[256];
bool g_typedLinger = false;

using KeyTextFn = int (*)(DWORD, char*, int);
KeyTextFn keyTextFn() {  // ViceHook's keyToText (newer than 0.9.1; KastCity's ViceHook has it), else null
    static const KeyTextFn fn = [] {
        HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
        return vh ? reinterpret_cast<KeyTextFn>(reinterpret_cast<void*>(GetProcAddress(vh, "keyToText"))) : nullptr;
    }();
    return fn;
}

char charFor(int vk, bool shift) {
    if (vk >= 'A' && vk <= 'Z') return shift ? char(vk) : char(vk + 32);
    if (vk >= '0' && vk <= '9' && !shift) return char(vk);
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return char('0' + vk - VK_NUMPAD0);
    switch (vk) {
    case VK_SPACE: return ' ';
    case VK_OEM_MINUS: return shift ? '_' : '-';
    case VK_SUBTRACT: return '-';
    case VK_ADD: return '+';
    case VK_MULTIPLY: return '*';
    case VK_DIVIDE: return '/';
    case VK_OEM_PERIOD: case VK_DECIMAL: return shift ? '>' : '.';
    case VK_OEM_COMMA: return shift ? '<' : ',';
    case VK_OEM_PLUS: return shift ? '+' : '=';
    case VK_OEM_2: return shift ? '?' : '/';
    case VK_OEM_1: return shift ? ':' : ';';
    case VK_OEM_7: return shift ? '"' : '\'';
    case VK_OEM_4: return shift ? '{' : '[';
    case VK_OEM_6: return shift ? '}' : ']';
    case '1': return '!';
    case '2': return '@';
    case '3': return '#';
    case '4': return '$';
    case '5': return '%';
    case '7': return '&';
    case '8': return '*';
    case '9': return '(';
    case '0': return ')';
    }
    return 0;
}

// UTF-8 steps: the start of the character before / after byte i.
size_t cpPrev(const std::string& s, size_t i) {
    if (i == 0) return 0;
    --i;
    while (i > 0 && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) --i;
    return i;
}
size_t cpNext(const std::string& s, size_t i) {
    if (i >= s.size()) return s.size();
    ++i;
    while (i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) ++i;
    return i;
}
size_t cpCount(const std::string& s) {
    size_t n = 0;
    for (unsigned char c : s) n += (c & 0xC0) != 0x80;
    return n;
}
bool wordChar(const std::string& s, size_t i) {  // letters, digits, _ and anything not ASCII are a word's
    const unsigned char c = static_cast<unsigned char>(s[i]);
    return c >= 0x80 || std::isalnum(c) || c == '_';
}
// Ctrl+Left / Ctrl+Backspace: back over spaces and punctuation, then over the word.
size_t wordLeft(const std::string& s, size_t i) {
    while (i > 0 && !wordChar(s, cpPrev(s, i))) i = cpPrev(s, i);
    while (i > 0 && wordChar(s, cpPrev(s, i))) i = cpPrev(s, i);
    return i;
}
size_t wordRight(const std::string& s, size_t i) {
    while (i < s.size() && wordChar(s, i)) i = cpNext(s, i);
    while (i < s.size() && !wordChar(s, i)) i = cpNext(s, i);
    return i;
}

// The clipboard's text for a text box: its first line (tabs as spaces, other control characters left out), spaces at
// the ends trimmed. Empty when the clipboard has no text.
std::string clipboardLine() {
    std::string out;
#ifdef _WIN32
    if (!OpenClipboard(nullptr)) return out;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        if (const wchar_t* w = static_cast<const wchar_t*>(GlobalLock(h))) {
            std::wstring line;
            for (size_t i = 0; w[i] && w[i] != L'\r' && w[i] != L'\n' && i < 4096; ++i)
                if (w[i] == L'\t') line += L' ';
                else if (w[i] >= 32 && w[i] != 127) line += w[i];
            out = util::toUtf8(line);
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
#endif
    return util::trim(out);
}
void clipboardSet(const std::string& text) {
#ifdef _WIN32
    if (text.empty() || !OpenClipboard(nullptr)) return;
    EmptyClipboard();
    const std::wstring w = util::toWide(text);
    if (HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (w.size() + 1) * sizeof(wchar_t))) {
        if (void* p = GlobalLock(g)) {
            memcpy(p, w.c_str(), (w.size() + 1) * sizeof(wchar_t));
            GlobalUnlock(g);
            if (!SetClipboardData(CF_UNICODETEXT, g)) GlobalFree(g);
        } else {
            GlobalFree(g);
        }
    }
    CloseClipboard();
#endif
}

// Puts text in at the caret (in place of everything after Ctrl+A), as much as fits in kTextMax characters.
bool insertText(std::string t, bool sayCut) {
    if (g_text.all) {
        g_text.value.clear();
        g_text.caret = 0;
        g_text.all = false;
    }
    const size_t have = cpCount(g_text.value), room = have < kTextMax ? kTextMax - have : 0;
    if (cpCount(t) > room) {
        size_t cut = 0;
        for (size_t k = 0; k < room; ++k) cut = cpNext(t, cut);
        t.resize(cut);
        if (sayCut) util::notify("Text cut to %d characters", int(kTextMax));
    }
    if (t.empty()) return false;
    g_text.value.insert(g_text.caret, t);
    g_text.caret += t.size();
    return true;
}
bool eraseRange(size_t from, size_t to) {
    if (from >= to || to > g_text.value.size()) return false;
    g_text.value.erase(from, to - from);
    g_text.caret = from;
    return true;
}
bool clearAll() {
    g_text.all = false;
    if (g_text.value.empty()) return false;
    g_text.value.clear();
    g_text.caret = 0;
    return true;
}

// Ends the typing (no callback here): what's held now is kept from the game until it's let go.
void endTyping() {
    g_text.active = false;
    g_text.live = false;
    g_text.repVk = 0;
    for (int k = 0; k < 256; ++k) g_typedHeld[k] = g_down[k];
    for (int b = 0; b < B_COUNT; ++b) g_btnSwallow[b] = g_btn[b].down;
    g_typedLinger = true;
}

// The keys that repeat while held: not Enter or Esc, the modifiers, pad buttons, or the Ctrl shortcuts but Backspace /
// Delete / the arrows.
bool repeatable(int vk, bool ctrl) {
    if (vk == VK_RETURN || vk == VK_ESCAPE || vk == VK_TAB || isModifier(vk) || isPadKey(vk)) return false;
    if (ctrl) return vk == VK_BACK || vk == VK_DELETE || vk == VK_LEFT || vk == VK_RIGHT;
    return true;
}

enum class KeyResult { None, Changed, Done, Cancel, Leave };

// One key (a press, or a repeat of the held one) in the text box.
KeyResult textKey(int vk, bool repeat, bool shift, bool ctrl, bool alt) {
    std::string& v = g_text.value;
    size_t& c = g_text.caret;
    if (c > v.size()) c = v.size();
    if (vk == VK_RETURN || vk == VK_GAMEPAD_A) return KeyResult::Done;
    if (vk == VK_ESCAPE || vk == VK_GAMEPAD_B) return KeyResult::Cancel;
    switch (vk) {
    case VK_BACK:
        if (g_text.all) return clearAll() ? KeyResult::Changed : KeyResult::None;
        if (v.empty() || c == 0) return g_text.live && v.empty() && !repeat ? KeyResult::Leave : KeyResult::None;
        return eraseRange(ctrl ? wordLeft(v, c) : cpPrev(v, c), c) ? KeyResult::Changed : KeyResult::None;
    case VK_DELETE:
        if (g_text.all) return clearAll() ? KeyResult::Changed : KeyResult::None;
        return eraseRange(c, ctrl ? wordRight(v, c) : cpNext(v, c)) ? KeyResult::Changed : KeyResult::None;
    case VK_LEFT:
        if (g_text.all) { g_text.all = false; c = 0; return KeyResult::None; }
        c = ctrl ? wordLeft(v, c) : cpPrev(v, c);
        return KeyResult::None;
    case VK_RIGHT:
        if (g_text.all) { g_text.all = false; c = v.size(); return KeyResult::None; }
        c = ctrl ? wordRight(v, c) : cpNext(v, c);
        return KeyResult::None;
    case VK_HOME: g_text.all = false; c = 0; return KeyResult::None;
    case VK_END: g_text.all = false; c = v.size(); return KeyResult::None;
    case VK_UP: case VK_DOWN: case VK_PRIOR: case VK_NEXT:
        return KeyResult::None;  // live: they move through the page (tick); a text box: nothing
    default: break;
    }
    if (isPadKey(vk) || isModifier(vk)) return KeyResult::None;
    if (ctrl && !alt) {  // shortcuts (Ctrl+Alt is AltGr: a character on many layouts)
        switch (vk) {
        case 'A': g_text.all = !v.empty(); return KeyResult::None;
        case 'C': clipboardSet(v); return KeyResult::None;
        case 'X': clipboardSet(v); return clearAll() ? KeyResult::Changed : KeyResult::None;
        case 'V': return insertText(clipboardLine(), true) ? KeyResult::Changed : KeyResult::None;
        default: return KeyResult::None;  // other Ctrl+letters type nothing (Ctrl+A isn't an "a")
        }
    }
    std::string t;
    if (KeyTextFn fn = keyTextFn()) {
        char buf[16] = {};
        const int n = fn(DWORD(vk), buf, int(sizeof buf));
        if (n > 0 && n < int(sizeof buf)) t.assign(buf, size_t(n));
        for (unsigned char ch : t)
            if (ch < 0x20 || ch == 0x7F) { t.clear(); break; }  // a control character: not text
    } else if (const char ch = charFor(vk, shift)) {
        t.assign(1, ch);
    }
    if (t.empty()) return KeyResult::None;
    return insertText(t, false) ? KeyResult::Changed : KeyResult::None;
}

// A frame of typing: every key pressed since the last frame, then the held key's repeats.
void textInputFrame(double now) {
    if (!g_text.active) return;
    const bool shift = g_down[VK_SHIFT] || g_down[VK_LSHIFT] || g_down[VK_RSHIFT];
    const bool ctrl = g_down[VK_CONTROL] || g_down[VK_LCONTROL] || g_down[VK_RCONTROL];
    const bool alt = g_down[VK_MENU] || g_down[VK_LMENU] || g_down[VK_RMENU];
    bool changed = false;
    KeyResult end = KeyResult::None;
    auto handle = [&](int vk, bool repeat) {
        const KeyResult r = textKey(vk, repeat, shift, ctrl, alt);
        if (r == KeyResult::Changed) changed = true;
        else if (r != KeyResult::None) end = r;
    };
    for (int vk = 1; vk < 256 && end == KeyResult::None; ++vk) {
        if (!g_pressedNow[vk]) continue;
        handle(vk, false);
        if (repeatable(vk, ctrl)) {
            g_text.repVk = vk;
            g_text.repNext = now + kRepeatDelayText;
            g_text.repSince = now;
        }
    }
    // The held key repeats (one that was let go stops; a press of it this frame has just been handled).
    const int rv = g_text.repVk;
    if (end == KeyResult::None && rv) {
        if (!g_down[rv] || !repeatable(rv, ctrl) || g_keyStale[rv]) {
            g_text.repVk = 0;
        } else if (now - g_text.repSince > kRepeatMost) {
            markStale(rv, now, true);  // 0.13.1: no key is held to type for this long (#260)
            g_text.repVk = 0;
        } else if (!g_pressedNow[rv]) {
            if (g_text.repNext < now - 0.25) g_text.repNext = now;  // a long frame: no burst
            for (int k = 0; k < 3 && now >= g_text.repNext && end == KeyResult::None; ++k) {
                handle(rv, true);
                g_text.repNext += kRepeatRateText;
            }
        }
    }
    if (changed && g_text.live && g_text.onChange) {
        auto cb = g_text.onChange;  // a copy: it may start another text box
        cb(g_text.value);
    }
    if (end == KeyResult::None) return;
    if (g_text.live) {
        auto cb = end == KeyResult::Done ? g_text.onEnter : g_text.onEnd;
        endTyping();
        if (cb) cb();
        return;
    }
    if (end == KeyResult::Done) {
        std::string v = util::trim(g_text.value);
        auto cb = std::move(g_text.done);
        endTyping();
        if (cb) cb(v);
    } else if (end == KeyResult::Cancel) {
        endTyping();
    }
}

// ---- the game window's key messages, while typing ------------------------------------------------------------------
// The game gets no key while you type (pads::block, every way it reads the keyboard). Another mod that reads the key
// messages of the game window itself, as overlay menus do (MFG Unlocker's Backspace), still got them. While a text box is
// open a forwarder in front of the window's procedure keeps the keyboard messages (key presses, characters, keyboard raw
// input) from everything behind it, and afterwards the releases of the keys it kept. A release of a key pressed before
// the typing passes, so nothing sticks. As the Spooner's forwarder: a few bytes of code in memory of its own, never
// freed, that call guardProc while it's set and otherwise pass every message straight on; DllMain's detach clears it.
#if defined(_WIN32) && defined(_MSC_VER)
std::atomic<int> g_guardMode{0};     // 0 off, 1 typing: keep the keys, 2 typing ended: only the releases of kept keys
std::atomic<bool> g_guardAte[256];   // keys whose press message was kept (their release and repeats are kept too)
std::atomic<bool> g_guardAteRaw[256];  // the same for keyboard raw input (a window may get only that)
struct GuardFwd {
    volatile uint64_t fn;     // guardProc, or 0
    uint64_t orig;            // the procedure it was put in front of
    uint64_t callWindowProc;  // user32!CallWindowProcW
    uint64_t pad;
    uint8_t code[64];
};
std::vector<std::pair<HWND, GuardFwd*>> g_guards;
const wchar_t kGuardProp[] = L"KastCity.TextGuard.WndProcForwarder.1";

GuardFwd* guardOf(HWND h) {
    for (auto& g : g_guards) if (g.first == h) return g.second;
    return nullptr;
}
// The window's thread (not the script thread): only the atomics and the window's own property are read here.
LRESULT CALLBACK guardProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    GuardFwd* f = static_cast<GuardFwd*>(GetPropW(h, kGuardProp));
    const int mode = g_guardMode.load(std::memory_order_relaxed);
    const int vk = int(wp & 0xFF);
    switch (m) {
    case WM_KEYDOWN: case WM_SYSKEYDOWN:
        if (m == WM_SYSKEYDOWN && wp == VK_F4) break;  // Alt+F4 still closes the game
        if (mode == 1) { g_guardAte[vk] = true; return 0; }
        if (mode == 2 && g_guardAte[vk].load()) return 0;  // a kept key's auto-repeat
        break;
    case WM_KEYUP: case WM_SYSKEYUP:
        if (g_guardAte[vk].exchange(false)) return 0;
        break;
    case WM_CHAR: case WM_SYSCHAR: case WM_DEADCHAR: case WM_SYSDEADCHAR: case WM_UNICHAR:
        if (mode != 0) return 0;
        break;
    case WM_INPUT:
        if (mode != 0) {
            RAWINPUT ri;
            UINT size = sizeof ri;
            if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_INPUT, &ri, &size, sizeof(RAWINPUTHEADER)) != UINT(-1) &&
                ri.header.dwType == RIM_TYPEKEYBOARD) {
                const int rvk = ri.data.keyboard.VKey & 0xFF;
                const bool up = (ri.data.keyboard.Flags & RI_KEY_BREAK) != 0;
                // A press while typing, a kept key's repeat and its release: to Windows only (it frees the input).
                bool keep = false;
                if (up) keep = g_guardAteRaw[rvk].exchange(false);
                else if (mode == 1) keep = true, g_guardAteRaw[rvk] = true;
                else keep = g_guardAteRaw[rvk].load();
                if (keep) return DefWindowProcW(h, m, wp, lp);
            }
        }
        break;
    default: break;
    }
    return f ? CallWindowProcW(reinterpret_cast<WNDPROC>(f->orig), h, m, wp, lp) : DefWindowProcW(h, m, wp, lp);
}
void guardPut64(uint8_t*& p, uint64_t v) { memcpy(p, &v, 8); p += 8; }
void guardPut(uint8_t*& p, std::initializer_list<uint8_t> b) { for (uint8_t x : b) *p++ = x; }
GuardFwd* makeGuard() {
    auto* f = static_cast<GuardFwd*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!f) return nullptr;
    f->fn = 0;
    f->callWindowProc = reinterpret_cast<uint64_t>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "CallWindowProcW"));
    uint8_t* p = f->code;
    guardPut(p, {0x48, 0xA1}); guardPut64(p, reinterpret_cast<uint64_t>(&f->fn));             // mov rax, [fn]
    guardPut(p, {0x48, 0x85, 0xC0});                                                     // test rax, rax
    guardPut(p, {0x74, 0x02});                                                           // jz +2
    guardPut(p, {0xFF, 0xE0});                                                           // jmp rax (same arguments)
    guardPut(p, {0x48, 0x83, 0xEC, 0x38});                                               // sub rsp, 38h
    guardPut(p, {0x4C, 0x89, 0x4C, 0x24, 0x20});                                         // mov [rsp+20h], r9 (lParam, 5th)
    guardPut(p, {0x4D, 0x89, 0xC1});                                                     // mov r9, r8 (wParam)
    guardPut(p, {0x49, 0x89, 0xD0});                                                     // mov r8, rdx (message)
    guardPut(p, {0x48, 0x89, 0xCA});                                                     // mov rdx, rcx (window)
    guardPut(p, {0x48, 0xA1}); guardPut64(p, reinterpret_cast<uint64_t>(&f->orig));           // mov rax, [orig]
    guardPut(p, {0x48, 0x89, 0xC1});                                                     // mov rcx, rax
    guardPut(p, {0x48, 0xA1}); guardPut64(p, reinterpret_cast<uint64_t>(&f->callWindowProc)); // mov rax, [CallWindowProcW]
    guardPut(p, {0xFF, 0xD0});                                                           // call rax
    guardPut(p, {0x48, 0x83, 0xC4, 0x38});                                               // add rsp, 38h
    guardPut(p, {0xC3});                                                                 // ret
    FlushInstructionCache(GetCurrentProcess(), f, 4096);
    return f;
}
// The window the keys go to: the focused window of the game's window in front (this process only).
HWND keyWindow() {
    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    const DWORD tid = fg ? GetWindowThreadProcessId(fg, &pid) : 0;
    if (!fg || pid != GetCurrentProcessId()) return nullptr;
    GUITHREADINFO gi{};
    gi.cbSize = sizeof gi;
    if (GetGUIThreadInfo(tid, &gi) && gi.hwndFocus) {
        DWORD fp = 0;
        GetWindowThreadProcessId(gi.hwndFocus, &fp);
        if (fp == GetCurrentProcessId()) return gi.hwndFocus;
    }
    return fg;
}
void guardAttach(HWND w) {
    if (!w || guardOf(w)) return;
    GuardFwd* f = static_cast<GuardFwd*>(GetPropW(w, kGuardProp));  // a forwarder from an earlier load
    if (!f) {
        f = makeGuard();
        if (!f || !f->callWindowProc) return;
        const LONG_PTR was = SetWindowLongPtrW(w, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(f->code));
        if (!was) return;  // the code page stays unused: harmless
        f->orig = static_cast<uint64_t>(was);
        SetPropW(w, kGuardProp, f);
        util::log("text input: key messages of window %p kept from the game and other mods while typing", (void*)w);
    }
    g_guards.push_back({w, f});
    InterlockedExchange64(reinterpret_cast<volatile LONG64*>(&f->fn), reinterpret_cast<LONG64>(&guardProc));
}
// Every frame: typing (keep the keys), or not (only the releases of kept keys, until they're all let go).
void typingGuard(bool typing) {
    if (typing) {
        guardAttach(keyWindow());
        g_guardMode = 1;
        return;
    }
    if (g_guardMode.load() == 0) return;
    for (int k = 0; k < 256; ++k)  // a key let go whose release message never came (the game lost the focus)
        if (!g_down[k] && (g_guardAte[k].load() || g_guardAteRaw[k].load())) g_guardAte[k] = false, g_guardAteRaw[k] = false;
    bool any = false;
    for (int k = 0; k < 256 && !any; ++k) any = g_guardAte[k].load() || g_guardAteRaw[k].load();
    g_guardMode = any ? 2 : 0;
}
void guardShutdown() {
    g_guardMode = 0;
    for (auto& g : g_guards) InterlockedExchange64(reinterpret_cast<volatile LONG64*>(&g.second->fn), 0);
    g_guards.clear();
}
#else
void typingGuard(bool) {}
void guardShutdown() {}
#endif
}  // namespace

void textInput(const std::string& prompt, const std::string& initial, std::function<void(const std::string&)> done) {
    g_text = TextEntry{};
    g_text.active = true;
    g_text.prompt = i18n::tr(prompt);
    g_text.value = initial;
    g_text.caret = initial.size();
    g_text.done = std::move(done);
}
void textInputLive(const std::string& initial, std::function<void(const std::string&)> onChange, std::function<void()> onEnter,
                   std::function<void()> onEnd) {
    g_text = TextEntry{};
    g_text.active = g_text.live = true;
    g_text.value = initial;
    g_text.caret = initial.size();
    g_text.onChange = std::move(onChange);
    g_text.onEnter = std::move(onEnter);
    g_text.onEnd = std::move(onEnd);
}
bool textInputActive() { return g_text.active; }
std::string testTextValue() { return g_text.value; }
bool textInputLiveActive() { return g_text.active && g_text.live; }
void textInputStop() { if (g_text.active) endTyping(); }
void shutdownInput() { guardShutdown(); }

// ---------------------------------------------------------------------------------------------
//  Drawing primitives
// ---------------------------------------------------------------------------------------------
namespace {
float g_winW = 1920.f, g_winH = 1080.f, g_alpha = 1.f;
float g_menuBottom = 0.f;  // where the open menu ends on screen (0.13.1: notifications keep clear of it)

// the process that isn't a console or the overlay (ViceHook's findGameWindow). Before, this read whichever window of
// the game was in front, so with ViceHook's console or a dialog in front the menu's pixel snapping was off and its
// colour bands showed seams (the banner looked striped and see-through until the game was in front again).
HWND gameWindow() {
    static HWND s_game = nullptr;
    static int s_check = 0;
    if (s_game && IsWindow(s_game) && IsWindowVisible(s_game) && ++s_check < 20) return s_game;  // re-found every 10 s
    s_check = 0;
    struct Best { HWND hwnd; long area; } best{nullptr, 0};
    EnumWindows([](HWND h, LPARAM lp) -> BOOL {
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (pid != GetCurrentProcessId() || !IsWindowVisible(h)) return TRUE;
        wchar_t cls[64] = {};
        GetClassNameW(h, cls, 64);
        if (wcscmp(cls, L"ConsoleWindowClass") == 0 || wcscmp(cls, L"ViceHookOverlay") == 0) return TRUE;
        RECT r{};
        GetClientRect(h, &r);
        const long area = long(r.right - r.left) * long(r.bottom - r.top);
        Best* b = reinterpret_cast<Best*>(lp);
        if (area > b->area) *b = {h, area};
        return TRUE;
    }, reinterpret_cast<LPARAM>(&best));
    if (best.hwnd) return s_game = best.hwnd;
    HWND fg = GetForegroundWindow();  // none found (never seen): the game's window in front, as before
    DWORD pid = 0;
    if (fg) GetWindowThreadProcessId(fg, &pid);
    return s_game = (fg && pid == GetCurrentProcessId()) ? fg : nullptr;
}
void updateWindowMetrics() {
    HWND game = gameWindow();
    RECT rc;
    if (game && GetClientRect(game, &rc)) {
        float w = float(rc.right - rc.left), h = float(rc.bottom - rc.top);
        if (w > 64.f && h > 64.f) { g_winW = w; g_winH = h; }  // a minimized window (0 x 0) keeps the last size
    }
}
uint32_t Faded(uint32_t c) {
    uint32_t a = uint32_t(float(c & 0xFFu) * g_alpha + 0.5f);
    return (c & 0xFFFFFF00u) | std::min(a, 255u);
}
float SnapX(float x) { return std::round(x * g_winW) / g_winW; }
float SnapY(float y) { return std::round(y * g_winH) / g_winH; }
}  // namespace

float PX(float px) { return px / g_winW; }
float PY(float py) { return py / g_winH; }
float winAspect() { return g_winW / g_winH; }

namespace {
bool g_drew = false;  // rect or text drew this frame (wine::frame: Gamescope, #38)
}
bool takeDrew() {
    const bool d = g_drew;
    g_drew = false;
    return d;
}

void rect(float x, float y, float w, float h, uint32_t c) {
    c = Faded(c);
    if ((c & 0xFFu) == 0) return;
    g_drew = true;
    float x0 = SnapX(x), y0 = SnapY(y), x1 = SnapX(x + w), y1 = SnapY(y + h);
    if (x1 <= x0) x1 = x0 + PX(1);
    if (y1 <= y0) y1 = y0 + PY(1);
    drawRect(x0, y0, x1 - x0, y1 - y0, c);
}

void text(const std::string& s, float x, float cy, float size, uint32_t c, int align) {
    c = Faded(c);
    if ((c & 0xFFu) == 0 || s.empty()) return;
    g_drew = true;
    drawText(s.c_str(), x, cy - size * (th::CapCentre - settings.textNudge), size, c, align);
}

namespace {
// Pricedown only has Latin glyphs.  UTF-8 text is rendered by ViceHook's normal
// font instead, so translated headings remain visible when a non-English locale
// is selected (and this also handles future locales without special casing them).
bool hasNonAscii(const std::string& s) {
    for (unsigned char c : s)
        if (c >= 0x80) return true;
    return false;
}

void textShadow(const std::string& s, float x, float cy, float size, uint32_t c, int align) {
    text(s, x + PX(1), cy + PY(1), size, th::Shadow, align);
    text(s, x, cy, size, c, align);
}
// Bands a gradient needs: one per ~3 levels of the largest channel change (a flat colour is one rect).
int gradSteps(uint32_t a, uint32_t b, int px, int cap) {
    int d = 0;
    for (int sh = 0; sh < 32; sh += 8) d = std::max(d, std::abs(int((a >> sh) & 0xFF) - int((b >> sh) & 0xFF)));
    return std::max(1, std::min({px, cap, (d + 2) / 3}));
}
void vgrad(float x, float y, float w, float h, uint32_t top, uint32_t bot) {
    int p0 = int(std::round(y * g_winH)), p1 = int(std::round((y + h) * g_winH));
    int rows = std::max(1, p1 - p0), steps = gradSteps(top, bot, rows, 10);
    const bool solid = (Faded(top) & 0xFFu) == 0xFFu && (Faded(bot) & 0xFFu) == 0xFFu;
    for (int i = 0; i < steps; ++i) {
        int a = p0 + rows * i / steps, b = p0 + rows * (i + 1) / steps;
        // Each band but the last reaches one pixel into the next when both are opaque: their shared edge then never
        // shows the game through it (Direct2D smooths an edge that isn't on a whole pixel, as when the window's
        // size changed a moment ago or a scaler draws the game bigger).
        const int over = (i + 1 < steps && solid) ? 1 : 0;
        rect(x, a / g_winH, w, (b - a + over) / g_winH, LerpColor(top, bot, (i + 0.5f) / steps));
    }
}
void hgrad(float x, float y, float w, float h, uint32_t l, uint32_t r) {
    int p0 = int(std::round(x * g_winW)), p1 = int(std::round((x + w) * g_winW));
    int cols = std::max(1, p1 - p0), steps = gradSteps(l, r, cols, 12);
    const bool solid = (Faded(l) & 0xFFu) == 0xFFu && (Faded(r) & 0xFFu) == 0xFFu;
    for (int i = 0; i < steps; ++i) {
        int a = p0 + cols * i / steps, b = p0 + cols * (i + 1) / steps;
        const int over = (i + 1 < steps && solid) ? 1 : 0;  // as vgrad: no seam between bands
        rect(a / g_winW, y, (b - a + over) / g_winW, h, LerpColor(l, r, (i + 0.5f) / steps));
    }
}
// Selawik (Microsoft's open font made to Segoe UI's metrics; Semibold two thirds of the way from Regular to Bold),
// checked against the game's own rendering: every row label of the Player page came out at 24.7-25.4 px per em, within
// 1.5%. The single average used before (0.56 em) put a NEW dot on the last letter of "Movement" (10% short) and far
// after "Health & Abilities" (24% long), and wrapped descriptions a fifth early.
const float kAdvance[95] = {
    0.275f, 0.313f, 0.459f, 0.592f, 0.563f, 0.851f, 0.833f, 0.272f, 0.347f, 0.347f, 0.442f, 0.699f,
    0.253f, 0.403f, 0.253f, 0.425f, 0.563f, 0.563f, 0.563f, 0.563f, 0.563f, 0.563f, 0.563f, 0.563f,
    0.563f, 0.563f, 0.253f, 0.253f, 0.699f, 0.699f, 0.699f, 0.441f, 0.954f, 0.684f, 0.618f, 0.622f,
    0.725f, 0.523f, 0.509f, 0.703f, 0.747f, 0.300f, 0.416f, 0.626f, 0.498f, 0.937f, 0.776f, 0.757f,
    0.596f, 0.757f, 0.635f, 0.551f, 0.565f, 0.711f, 0.652f, 0.981f, 0.633f, 0.589f, 0.595f, 0.347f,
    0.417f, 0.347f, 0.699f, 0.415f, 0.299f, 0.528f, 0.609f, 0.474f, 0.609f, 0.535f, 0.360f, 0.609f,
    0.590f, 0.270f, 0.270f, 0.538f, 0.270f, 0.898f, 0.592f, 0.603f, 0.609f, 0.609f, 0.381f, 0.435f,
    0.372f, 0.592f, 0.521f, 0.772f, 0.521f, 0.520f, 0.470f, 0.347f, 0.297f, 0.347f, 0.699f,
};
// Next code point of s from i (advances i); a broken sequence is its first byte.
uint32_t nextCp(const std::string& s, size_t& i) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    uint32_t cp = c;
    size_t n = 1;
    if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) { cp = (c & 0x1F) << 6 | (static_cast<unsigned char>(s[i + 1]) & 0x3F); n = 2; }
    else if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) {
        cp = (c & 0x0F) << 12 | (static_cast<unsigned char>(s[i + 1]) & 0x3F) << 6 |
             (static_cast<unsigned char>(s[i + 2]) & 0x3F); n = 3;
    } else if ((c & 0xF8) == 0xF0 && i + 3 < s.size()) {
        cp = (c & 0x07) << 18 | (static_cast<unsigned char>(s[i + 1]) & 0x3F) << 12 |
             (static_cast<unsigned char>(s[i + 2]) & 0x3F) << 6 | (static_cast<unsigned char>(s[i + 3]) & 0x3F); n = 4;
    }
    i += n;
    return cp;
}
bool wideCp(uint32_t cp) { return cp >= 0x1100 && (cp <= 0x115F || cp >= 0x2E80); }  // CJK, Hangul, fullwidth: 1 em
float advanceEm(uint32_t cp) {
    if (cp >= 32 && cp <= 126) return kAdvance[cp - 32];
    if (wideCp(cp)) return 1.0f;
    switch (cp) {
        case 0x2026: return 0.852f;  // ...
        case 0x2014: return 1.0f;
        case 0x2013: return 0.5f;
        case 0x203A: case 0x2039: return 0.335f;
        case 0x00B0: return 0.379f;
        case 0x00A0: return 0.275f;
        default: return 0.567f;     // the average of Latin-1 and Latin Extended-A
    }
}
float emWidth(const std::string& s) {
    float em = 0.f;
    for (size_t i = 0; i < s.size();) em += advanceEm(nextCp(s, i));
    return em;
}
float utf8Units(const std::string& s) {  // 2 for a wide (CJK) character, else 1: where a line may break
    float units = 0.f;
    for (size_t i = 0; i < s.size();) units += wideCp(nextCp(s, i)) ? 2.f : 1.f;
    return units;
}
// 2% over the font's advances: the ink of a last letter and ClearType can reach a little past its advance.
float estW(const std::string& s, float size) { return emWidth(s) * 1.02f * size * (g_winH / g_winW); }
std::string fit(const std::string& s, float maxW, float size) {
    if (estW(s, size) <= maxW) return s;
    const float perEm = 1.02f * size * (g_winH / g_winW);
    const float room = std::max(0.f, maxW - estW("...", size));
    float used = 0.f;
    size_t end = 0;
    for (size_t i = 0; i < s.size();) {
        const float w = advanceEm(nextCp(s, i)) * perEm;
        if (used + w > room) break;
        used += w;
        end = i;
    }
    return end ? s.substr(0, end) + "..." : std::string("...");
}
// Breaks at spaces, and between the characters of wide (CJK) text, which has no spaces; a run of narrow text too
// long for a line on its own (a long word, a path) is cut by character instead of ending in "...".
std::vector<std::string> wrap(const std::string& s, float maxW, float size, size_t maxLines) {
    std::vector<std::string> lines;
    std::string cur;
    bool overflow = false;
    auto u8len = [](unsigned char c) -> size_t { return (c & 0x80) == 0 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : 4; };
    // One piece onto the current line, or a new line; false once maxLines are full (the rest is dropped).
    auto place = [&](const std::string& piece, bool space) {
        if (overflow) return false;
        const std::string trial = cur.empty() ? piece : cur + (space ? " " : "") + piece;
        if (cur.empty() || estW(trial, size) <= maxW) { cur = trial; return true; }
        lines.push_back(cur);
        cur = piece;
        if (lines.size() == maxLines) overflow = true;
        return !overflow;
    };
    auto placeRun = [&](const std::string& run, bool space) {  // narrow text: whole if it fits a line, else by character
        if (estW(run, size) <= maxW) return place(run, space);
        for (size_t i = 0; i < run.size();) {
            const size_t n = std::min(u8len(static_cast<unsigned char>(run[i])), run.size() - i);
            if (!place(run.substr(i, n), space && i == 0)) return false;
            i += n;
        }
        return true;
    };
    for (const std::string& w : util::split(s, ' ')) {
        if (w.empty()) continue;
        bool space = true;  // a space before this word's first piece
        std::string run;
        for (size_t i = 0; i < w.size() && !overflow;) {
            const size_t n = std::min(u8len(static_cast<unsigned char>(w[i])), w.size() - i);
            const std::string ch = w.substr(i, n);
            i += n;
            if (utf8Units(ch) < 2.f) { run += ch; continue; }
            if (!run.empty()) { placeRun(run, space); space = false; run.clear(); }
            place(ch, space);
            space = false;
        }
        if (!run.empty()) placeRun(run, space);
        if (overflow) break;
    }
    if (!overflow && !cur.empty()) lines.push_back(cur);
    if (overflow && !lines.empty()) lines.back() = fit(lines.back() + " ...", maxW, size);
    for (auto& l : lines) l = fit(l, maxW, size);
    return lines;
}

// ---- textures ----
int loadTexture(const std::string& rel) {
    std::wstring w = util::dataDir() + util::toWide(rel);
    if (util::fileExists(w)) {
        int t = createTexture(util::toUtf8(w).c_str());
        if (t >= 0) return t;
    }
    return -1;
}
int g_logo = -2;
float g_logoAspect = 1.f;
int logoTex() {
    if (g_logo == -2) {
        g_logo = loadTexture("banner.png");
        unsigned char hdr[24] = {};
        if (FILE* f = _wfopen((util::dataDir() + L"banner.png").c_str(), L"rb")) {
            fread(hdr, 1, sizeof(hdr), f);
            fclose(f);
        }
        auto be32 = [&](int o) { return float(uint32_t(hdr[o]) << 24 | uint32_t(hdr[o + 1]) << 16 | uint32_t(hdr[o + 2]) << 8 | hdr[o + 3]); };
        const float pw = be32(16), ph = be32(20);  // PNG IHDR
        if (pw > 0.f && ph > 0.f) g_logoAspect = pw / ph;
        else g_logo = -1;
        util::log(g_logo >= 0 ? "banner.png loaded" : "KastCity\\banner.png not found: drawing the wordmark");
    }
    return g_logo;
}
int titleTex(Menu& m) {
    if (m.tex == -2) m.tex = m.image.empty() ? -1 : loadTexture("titles\\" + m.image + ".png");
    return m.tex;
}

// ---- Pricedown headings: one PNG per character from KastCity\pricedown (tools\make_pricedown_glyphs.py) ----
namespace pd {
enum Set { White, Gold };
struct Glyph { float adv = 0.f, width = 0.f; int tex[2] = {-1, -1}; };
Glyph g_glyphs[128];
std::map<int, float> g_kern;  // (a << 8 | b) -> adjust
float g_cap = 1.f, g_pad = 0.f, g_height = 1.f, g_baseline = 0.f;
int g_state = 0;  // 0 not loaded, 1 ready, -1 missing

bool ready() {
    if (!settings.pricedown) return false;
    if (g_state) return g_state > 0;
    g_state = -1;
    std::string text;  // util::readLines, not ifstream(wstring): that constructor is MSVC-only and breaks the simulator
    for (const std::string& l : util::readLines(util::dataDir() + L"pricedown\\metrics.txt")) text += l + "\n";
    std::istringstream in(text);
    std::string kind;
    int glyphs = 0;
    while (in >> kind) {
        if (kind == "font") {
            in >> g_cap >> g_pad >> g_height >> g_baseline;
        } else if (kind == "c") {
            int code; float adv, width;
            in >> code >> adv >> width;
            if (code < 32 || code > 126) continue;
            Glyph& g = g_glyphs[code];
            g.adv = adv; g.width = width;
            if (code == 32) continue;
            for (int s = 0; s < 2; ++s)
                g.tex[s] = loadTexture(util::fmt("pricedown\\%c_%03d.png", s ? 'g' : 'w', code));
            if (g.tex[0] >= 0 && g.tex[1] >= 0) ++glyphs;
        } else if (kind == "k") {
            int a, b; float k;
            in >> a >> b >> k;
            g_kern[a << 8 | b] = k;
        } else {
            std::getline(in, kind);
        }
    }
    if (glyphs >= 90) g_state = 1;
    else util::log("KastCity\\pricedown\\ letters missing: headings use the overlay font");
    return g_state > 0;
}

float kern(unsigned char a, unsigned char b) {
    auto it = g_kern.find(int(a) << 8 | int(b));
    return it == g_kern.end() ? 0.f : it->second;
}

// Width of s in screen units when its capitals are capH (screen-height units) tall. track: extra space between
float width(const std::string& s, float capH, float track = 0.f) {
    const float sx = capH / g_cap * (g_winH / g_winW);
    float px = 0.f;
    for (size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = (unsigned char)s[i];
        if (c >= 32 && c <= 126)
            px += g_glyphs[c].adv + (i + 1 < s.size() ? kern(c, (unsigned char)s[i + 1]) + (c == ' ' ? 0.f : track * g_cap) : 0.f);
    }
    return px * sx;
}

// Draws s with its capitals centred on cy; align 0 left, 1 centre, 2 right.
void draw(const std::string& s, float x, float cy, float capH, Set set, float opacity, int align, float track = 0.f) {
    const float sy = capH / g_cap, sx = sy * (g_winH / g_winW);
    float pen = x - (align == 1 ? width(s, capH, track) * 0.5f : align == 2 ? width(s, capH, track) : 0.f);
    const float top = SnapY(cy - (g_baseline - g_cap * 0.5f) * sy);
    for (size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = (unsigned char)s[i];
        if (c < 32 || c > 126) continue;
        const Glyph& g = g_glyphs[c];
        if (g.tex[set] >= 0) drawImage(g.tex[set], pen - g_pad * sx, top, g.width * sx, g_height * sy, opacity * g_alpha);
        pen += (g.adv + (i + 1 < s.size() ? kern(c, (unsigned char)s[i + 1]) + (c == ' ' ? 0.f : track * g_cap) : 0.f)) * sx;
    }
}
}  // namespace pd
}  // namespace
float textWidth(const std::string& s, float size) { return estW(s, size); }
std::string fitText(const std::string& s, float maxW, float size) { return fit(s, maxW, size); }

// ViceHook's own notification is a fixed box a third of the screen wide with the text on one line, so a long notice ran
// out of its box and off the screen. KastCity's are wrapped to fit (up to four lines, then "..."), drawn like the menu's
// description panel with the theme's accent (amber for a warning), stacked bottom-left in the menu's column (beside an
// open menu that reaches down to them), the newest at the bottom. A notice shows for 4.5 s plus a little per letter (at
// most 10 s), counted only while the game can be seen, and fades. The same notice again while it's shown is counted
// ("x2") instead of stacked. Warnings and errors (util::isWarning) show only with Settings > Appearance > Warning &
// Error Notifications on; ViceHook.log has every one either way.
namespace {
struct Toast { std::string text; bool warn = false; int count = 1; double born = 0, shown = 0, life = 0; };
std::mutex g_toastLock;
std::vector<Toast> g_toastList;  // oldest first
constexpr size_t kToastsKept = 12, kToastsShown = 4;
constexpr double kToastFade = 0.35;
double toastLife(const std::string& t) { return std::min(10.0, 4.5 + 0.035 * double(t.size())); }
}  // namespace
void notice(const std::string& text, bool warn) {
#ifndef _WIN32
    showNotification(text.c_str());  // the simulator's record of every notice (its tests read them, shown or not)
#endif
    if (text.empty() || (warn && !settings.warnings)) return;
    std::lock_guard<std::mutex> lock(g_toastLock);
    for (Toast& t : g_toastList)
        if (t.text == text) {  // the same notice again: counted, and shown afresh
            ++t.count;
            t.shown = 0;
            t.life = toastLife(text);
            return;
        }
    Toast t;
    t.text = text;
    t.warn = warn;
    t.life = toastLife(text);
    g_toastList.push_back(std::move(t));
    if (g_toastList.size() > kToastsKept) g_toastList.erase(g_toastList.begin());
}
void testWarnings(bool on) { settings.warnings = on; std::lock_guard<std::mutex> lock(g_toastLock); g_toastList.clear(); }
std::vector<std::string> testToasts() {
    std::lock_guard<std::mutex> lock(g_toastLock);
    std::vector<std::string> out;
    for (const Toast& t : g_toastList) out.push_back(t.text);
    return out;
}
namespace {
void drawToasts(double dt) {
    std::lock_guard<std::mutex> lock(g_toastLock);
    if (g_toastList.empty()) return;
    const bool seen = padReachesMenu();  // the game in front, or in plain view behind another program
    // Only the newest few are shown; their time runs while the game can be seen. Older ones wait their turn.
    const size_t first = g_toastList.size() > kToastsShown ? g_toastList.size() - kToastsShown : 0;
    for (size_t i = first; i < g_toastList.size(); ++i)
        if (seen) g_toastList[i].shown += dt;
    g_toastList.erase(std::remove_if(g_toastList.begin(), g_toastList.end(), [](const Toast& t) { return t.shown >= t.life; }),
                      g_toastList.end());
    if (g_toastList.empty() || settings.cleanMode) return;
    ensureTheme();
    const float size = th::TextDesc * 1.06f, lineH = size * 1.42f, padY = size * 0.55f, padX = th::PadX;
    const float w = std::max(0.20f, std::min(0.34f, settings.width * 1.2f));
    float x = settings.x;
    const float bottom = 0.955f;
    // Laid out from the newest up; beside the menu when it's open and they would reach it.
    struct Laid { const Toast* t; std::vector<std::string> lines; float h; };
    std::vector<Laid> laid;
    float total = 0.f;
    const size_t from = g_toastList.size() > kToastsShown ? g_toastList.size() - kToastsShown : 0;
    for (size_t i = g_toastList.size(); i-- > from;) {
        const Toast& t = g_toastList[i];
        const std::string shownText = t.count > 1 ? t.text + util::fmt("  (x%d)", t.count) : t.text;
        Laid l{&t, wrap(shownText, w - padX * 2.f - PX(4), size, 4), 0.f};
        if (l.lines.empty()) l.lines.push_back(shownText);
        l.h = padY * 2.f + lineH * float(l.lines.size());
        total += l.h + PY(6);
        laid.push_back(std::move(l));
    }
    if (g_fade > 0.05f && bottom - total < g_menuBottom + PY(8) && x < settings.x + settings.width) x = settings.x + settings.width + PX(14);
    const float keepAlpha = g_alpha;
    const uint32_t acc = accent();
    float y = bottom;
    for (const Laid& l : laid) {
        const Toast& t = *l.t;
        const double left = t.life - t.shown;
        const float in = float(std::min(1.0, (t.shown + 0.0001) / 0.18));  // a quick fade in
        g_alpha = std::min(in, float(std::min(1.0, left / kToastFade)));
        y -= l.h;
        rect(x, y, w, l.h, th::DescBg);
        rect(x, y, PX(3), l.h, t.warn ? th::Exp : acc);
        float ty = y + padY + lineH * 0.5f;
        for (const std::string& line : l.lines) {
            text(line, x + padX, ty, size, th::Text, 0);
            ty += lineH;
        }
        y -= PY(6);
    }
    g_alpha = keepAlpha;
}
}  // namespace
void panelHGrad(float x, float y, float w, float h, uint32_t l, uint32_t r) { hgrad(x, y, w, h, l, r); }
void panelVGrad(float x, float y, float w, float h, uint32_t top, uint32_t bot) { vgrad(x, y, w, h, top, bot); }

// ---------------------------------------------------------------------------------------------
//  Item behaviour
// ---------------------------------------------------------------------------------------------
namespace {
bool gateExperimental(const Item& it) {
    if (it.badge == Badge::NA) {
        util::notify("%s: not available in this game build", it.label.c_str());
        return false;
    }
    if (it.badge == Badge::Exp && !settings.experimental) {
        util::notify("Experimental options are off (Settings > Experimental Options)");
        return false;
    }
    return true;
}

void adjust(Item& it, int dir) {
    usedNew(it);
    if (!gateExperimental(it)) return;
    bool changed = false;
    switch (it.type) {
    case Type::Toggle: *it.b = !*it.b; changed = true; break;
    case Type::Int: {
        int v = std::max(it.imin, std::min(it.imax, *it.i + dir * it.istep));
        changed = v != *it.i;
        *it.i = v;
        break;
    }
    case Type::Float: {
        float k = std::round((*it.f - it.fmin) / it.fstep) + float(dir);
        float v = it.fmin + k * it.fstep;
        if (v >= it.fmax - it.fstep * 0.01f) v = it.fmax;
        if (v <= it.fmin + it.fstep * 0.01f) v = it.fmin;
        changed = std::fabs(v - *it.f) > 1e-6f;
        *it.f = v;
        break;
    }
    case Type::List: {
        int n = int(it.opts.size());
        if (n > 0) {
            const int next = it.wrap ? ((*it.i + dir) % n + n) % n : std::max(0, std::min(n - 1, *it.i + dir));
            changed = next != *it.i;
            *it.i = next;
        }
        break;
    }
    default: break;
    }
    if (changed) {
        if (it.type == Type::Toggle)
            kc::sfx::play((it.b && *it.b) ? kc::sfx::Sound::Select : kc::sfx::Sound::Off, settings.uiSounds);
        else
            kc::sfx::play(kc::sfx::Sound::Nav, settings.uiSounds);
    }
    const bool remembered = it.remember;  // read first: the handler may rebuild the page and replace this item
    if (changed && it.fn) {
        auto action = it.fn;  // a copy: an onChange that refreshes the page (Show Rejected Models) replaces this item
        action();
    }
    if (changed && remembered) remember::changed();  // written within a second (any other change is found by polling)
}

void activate(Item& it) {
    usedNew(it);
    switch (it.type) {
    case Type::Action:
        if (gateExperimental(it) && it.fn) {
            kc::sfx::play(kc::sfx::Sound::Select, settings.uiSounds);
            auto action = it.fn;  // a copy: the action may rebuild the menu, which replaces this item (woxa99, #20)
            action();
        }
        break;
    case Type::Toggle:
        adjust(it, +1);  // plays Select / Off inside adjust() without double-firing
        break;
    case Type::List:
        if (it.enter && gateExperimental(it)) {
            kc::sfx::play(kc::sfx::Sound::Select, settings.uiSounds);
            auto action = it.enter;  // a copy, as for actions
            action();
        }
        break;
    case Type::Link:
        if (it.badge == Badge::NA) { gateExperimental(it); break; }
        kc::sfx::play(kc::sfx::Sound::Select, settings.uiSounds);
        if (it.fn) it.fn();
        push(it.target);
        break;
    case Type::Info:
        if (it.badge == Badge::NA) gateExperimental(it);
        break;
    default: break;
    }
}

void pickDone(int menu, int index) {
    auto done = std::move(g_pick);
    g_pick = nullptr;
    const Item& it = get(menu).items[size_t(index)];
    if (it.ref) {
        int at = -1;
        const int page = findRef(*it.ref, &at, nullptr);
        if (page < 0 || at < 0) {
            util::notify("Open that row's own page and pick it there");
            g_pick = std::move(done);  // still picking
            return;
        }
        menu = page, index = at;
    }
    done(menu, index);
}
bool menuKey(int vk1, int vk2) {
    return (g_pressedNow[vk1] && !hotkeyUsesKey(vk1)) || (g_pressedNow[vk2] && !hotkeyUsesKey(vk2));
}

void navigate() {
    if (g_nav.empty()) return;
    if (!g_pick && !g_capturing && menuKey(VK_OEM_2, VK_DIVIDE)) {  // / : Search All, typing
        search::open(true);
        return;
    }
    // = (Add / Remove Favorite in Settings > Hotkeys, or its pad combo; Num + too): this row (a page's link: the page)
    if (!g_pick && !g_capturing && (hotkeyPressed(Hotkey::FavoriteRow) || menuKey(VK_ADD, VK_ADD))) {
        if (g_down[VK_SHIFT] || g_down[VK_LSHIFT] || g_down[VK_RSHIFT]) favorites::toggleCurrentPage();  // Shift+= : this page
        else favorites::toggleSelected();
        return;
    }
    Frame& f = g_nav.back();
    std::vector<Item>& items = get(f.menu).items;
    const int n = int(items.size());
    // Shift+Up / Shift+Down on a page that can be reordered (Favorites): the row moves.
    const bool shift = g_down[VK_SHIFT] || g_down[VK_LSHIFT] || g_down[VK_RSHIFT];
    if (n > 0 && shift && get(f.menu).reorder && (g_btn[B_UP].fired || g_btn[B_DOWN].fired)) {
        const int to = f.sel + (g_btn[B_UP].fired ? -1 : 1);
        auto reorder = get(f.menu).reorder;  // a copy: it rebuilds the page
        if (to >= 0 && to < n && reorder(f.sel, to)) {
            Frame& now = g_nav.back();
            now.sel = to;
            clampScroll(now, int(get(now.menu).items.size()));
        }
        return;
    }
    if (n > 0) {
        const int prevSel = f.sel;
        if (g_btn[B_UP].fired) {
            if (f.sel > 0) f.sel--;
            else if (g_btn[B_UP].pressed) { f.sel = n - 1; g_snap = true; }
        }
        if (g_btn[B_DOWN].fired) {
            if (f.sel < n - 1) f.sel++;
            else if (g_btn[B_DOWN].pressed) { f.sel = 0; g_snap = true; }
        }
        if (f.sel != prevSel) kc::sfx::play(kc::sfx::Sound::Nav, settings.uiSounds);
        clampScroll(f, n);
        Item& it = items[size_t(f.sel)];
        // A row with a second action (Menu::right): one press of Right runs it, held Right doesn't repeat it, and Right
        // doesn't page that row's list.
        if (g_pick && it.type == Type::Link && g_btn[B_RIGHT].pressed && !g_btn[B_SELECT].pressed) {
            kc::sfx::play(kc::sfx::Sound::Select, settings.uiSounds);
            pickDone(f.menu, f.sel);
            return;
        }
        if (it.onRight && g_btn[B_RIGHT].pressed && !g_btn[B_SELECT].pressed) {
            if (gateExperimental(it)) {
                kc::sfx::play(kc::sfx::Sound::Select, settings.uiSounds);
                auto action = it.onRight;  // a copy: the action may rebuild the menu, which replaces this item
                action();
            }
            return;
        }
        if (it.adjustable()) {
            // One of the two: an adjustment may refresh the page, and `it` is gone after that.
            if (g_btn[B_LEFT].fired) { adjust(it, -1); return; }
            if (g_btn[B_RIGHT].fired) { adjust(it, +1); return; }
        } else if (n > th::MaxVisible) {
            // Long lists: Left / Right jump a page.
            int page = th::MaxVisible - 1;
            const int beforePg = f.sel;
            if (g_btn[B_LEFT].fired) { f.sel = std::max(0, f.sel - page); g_snap = true; }
            if (!it.onRight && g_btn[B_RIGHT].fired) { f.sel = std::min(n - 1, f.sel + page); g_snap = true; }
            if (f.sel != beforePg) kc::sfx::play(kc::sfx::Sound::Nav, settings.uiSounds);
            clampScroll(f, n);
        }
        if (g_btn[B_SELECT].pressed && g_pick && items[size_t(f.sel)].type != Type::Link) {
            pickDone(f.menu, f.sel);  // Key Bindings: this row is the one to bind, not to run
            return;
        }
        if (g_btn[B_SELECT].pressed) { activate(items[size_t(f.sel)]); return; }  // may push / pop
    }
    if (g_btn[B_BACK].pressed) pop();
}
std::string valueText(const Item& it);  // Rendering, below

}  // namespace

// a list steps to its next option (or does what Enter does on it), a number steps up (back to its lowest past its
// highest), a link opens the menu on its page. Info rows can't be run. Something the row starts that needs the menu (a
// name to type, a key to press, a page it opens) opens the menu.
bool runnable(const Item& it) { return it.type != Type::Info; }
bool runRow(int menu, int index) {
    if (menu < 0 || menu >= menuCount()) return false;
    std::vector<Item>& items = get(menu).items;
    if (index < 0 || index >= int(items.size())) return false;
    Item& it = items[size_t(index)];
    if (!runnable(it)) return false;
    const std::string label = it.label, key = it.key;
    const size_t navBefore = g_nav.size();
    // The value after a change, read from the row as it is then (a change can rebuild its page).
    auto valueNow = [&]() -> std::string {
        std::vector<Item>& now = get(menu).items;
        if (index >= int(now.size()) || now[size_t(index)].key != key) return std::string();
        const Item& r = now[size_t(index)];
        if (r.type == Type::Toggle) return i18n::tr(*r.b ? "on" : "off");
        return valueText(r);
    };
    auto say = [&] {
        const std::string v = valueNow();
        if (!v.empty()) util::notify("%s: %s", label.c_str(), v.c_str());
    };
    switch (it.type) {
    case Type::Action: activate(it); break;
    case Type::Toggle:
        if (!gateExperimental(it)) break;
        adjust(it, +1);  // may rebuild the page: `it` may be gone after this
        say();
        break;
    case Type::List: {
        if (it.enter) { activate(it); break; }
        if (!gateExperimental(it)) break;
        const int n = int(it.opts.size());
        if (n <= 0) break;
        adjust(it, !it.wrap && *it.i >= n - 1 ? -(n - 1) : +1);  // a list that stops at its ends: back to the first
        say();
        break;
    }
    case Type::Int: {
        if (!gateExperimental(it)) break;
        const int step = std::max(1, it.istep);
        adjust(it, *it.i + step > it.imax ? -((it.imax - it.imin) / step + 1) : +1);
        say();
        break;
    }
    case Type::Float: {
        if (!gateExperimental(it)) break;
        const float step = it.fstep > 0 ? it.fstep : 1.f;
        const int k = int(std::round((*it.f - it.fmin) / step));
        adjust(it, *it.f >= it.fmax - step * 0.01f ? -(k + 1) : +1);
        say();
        break;
    }
    case Type::Link: {
        if (it.badge == Badge::NA) { gateExperimental(it); break; }
        const int target = it.target;
        if (target < 0 || target >= menuCount()) return false;
        if (it.fn) { auto before = it.fn; before(); }
        if (!g_open) open();
        if (currentMenu() != target) push(target);
        break;
    }
    default: return false;
    }
    // A row that asks for a name or a key (the menu opens on the row), or opens a page of its own (on that page).
    const bool opened = g_nav.size() > navBefore;  // the row pushed a page
    if (!g_open && (textInputActive() || g_capturing || g_pick || opened)) {
        if (!opened && currentMenu() != menu) push(menu);
        if (g_nav.empty()) push(0);
        if (currentMenu() == menu && index < int(get(menu).items.size())) {
            g_nav.back().sel = index;
            clampScroll(g_nav.back(), int(get(menu).items.size()));
        }
        g_open = true;
        g_snap = true;
    }
    return true;
}

namespace {
// A key as kept in settings.ini may have had | = and line ends made spaces (Favorites, Key Bindings): equal then too.
bool sameKey(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        const char x = a[i], y = b[i];
        if (x == y) continue;
        const bool xs = x == '|' || x == '=' || x == '\n' || x == '\r', ys = y == '|' || y == '=' || y == '\n' || y == '\r';
        if (!((xs && y == ' ') || (ys && x == ' '))) return false;
    }
    return true;
}
int linkByKey(const std::vector<Item>& items, const std::string& key) {
    for (size_t i = 0; i < items.size(); ++i)
        if (items[i].type == Type::Link && sameKey(items[i].key, key)) return int(i);
    return -1;
}
int rowByKey(const std::vector<Item>& items, const std::string& key) {
    for (size_t i = 0; i < items.size(); ++i)
        if (sameKey(items[i].key, key)) return int(i);
    return -1;
}
// Builds a dynamic page's rows now, once a frame (findRef of many rows on one page builds it once).
void buildOnce(int id) {
    Menu& m = get(id);
    if (!m.rebuild || std::find(g_building.begin(), g_building.end(), id) != g_building.end()) return;
    if (g_builtAt.size() < g_menus.size()) g_builtAt.resize(g_menus.size(), 0);
    if (g_builtAt[size_t(id)] == g_frameNo) return;
    g_builtAt[size_t(id)] = g_frameNo;
    runRebuild(id);
}
// A page by its name (a reference without a chain): a page built once first, then one built when opened.
int pageByName(const std::string& name) {
    for (int pass = 0; pass < 2; ++pass)
        for (int id = 0; id < int(g_menus.size()); ++id)
            if (bool(g_menus[size_t(id)].rebuild) == (pass == 1) && (sameKey(pageName(id), name) || sameKey(g_menus[size_t(id)].title, name)))
                return id;
    return -1;
}
}  // namespace

namespace {
std::map<std::string, std::function<bool(const std::string&, Card*)>> g_cardFill;
struct CardShown { std::string key; int tex = -1; double since = 0; };
CardShown g_cardShown;
}  // namespace
void cardFor(const char* kind, std::function<bool(const std::string& id, Card* out)> fill) { g_cardFill[kind] = std::move(fill); }

int selected() {
    if (g_nav.empty()) return -1;
    const Frame& f = g_nav.back();
    return f.sel >= 0 && f.sel < int(get(f.menu).items.size()) ? f.sel : -1;
}
void select(int index) {
    if (g_nav.empty()) return;
    Frame& f = g_nav.back();
    const int n = int(get(f.menu).items.size());
    if (n <= 0) return;
    f.sel = std::max(0, std::min(n - 1, index));
    clampScroll(f, n);
    g_snap = true;
}
// reach its parent, the parent's name and the link's key. False on the Main Menu, or when how it was reached isn't known.
bool currentPageRef(RowRef* out) {
    if (g_nav.empty()) return false;
    const Frame& f = g_nav.back();
    if (!f.chain || f.chain->empty()) return false;
    int page = 0;  // the parent: follow the links but the last (by their targets: nothing runs, nothing is built)
    for (size_t i = 0; i + 1 < f.chain->size(); ++i) {
        const int li = linkByKey(get(page).items, (*f.chain)[i]);
        if (li < 0) return false;
        page = get(page).items[size_t(li)].target;
        if (page < 0 || page >= int(g_menus.size())) return false;
    }
    RowRef r;
    r.chain.assign(f.chain->begin(), f.chain->end() - 1);
    r.page = pageName(page);
    r.key = f.chain->back();
    *out = std::move(r);
    return true;
}
bool currentRef(RowRef* out) {
    const int sel = selected();
    if (sel < 0) return false;
    const Frame& f = g_nav.back();
    const Menu& m = get(f.menu);
    const Item& it = m.items[size_t(sel)];
    if (it.ref) {
        *out = *it.ref;
        return true;
    }
    if (m.copies || it.key.empty()) return false;  // a page's own rows of Favorites / Search All
    RowRef r;
    r.page = pageName(f.menu);
    r.key = it.key;
    if (f.chain) r.chain = *f.chain;
    else r.chainKnown = false;
    *out = std::move(r);
    return true;
}
int findRef(const RowRef& r, int* index, bool* live, bool* setupOut) {
    if (index) *index = -1;
    if (live) *live = false;
    if (setupOut) *setupOut = false;
    if (r.key.empty()) return -1;
    int page = -1;
    bool setup = false;  // a link on the way sets something up first (a category): the rows behind it need it
    if (r.chainKnown) {
        page = 0;
        for (const std::string& k : r.chain) {
            if (!setup) buildOnce(page);  // rows that depend only on the game's state: built afresh
            const std::vector<Item>& items = get(page).items;
            const int li = linkByKey(items, k);
            if (li < 0) return -1;
            const Item& link = items[size_t(li)];
            if (link.fn) setup = true;
            page = link.target;
            if (page < 0 || page >= int(g_menus.size())) return -1;
        }
        if (!setup) buildOnce(page);
    } else {
        page = pageByName(r.page);
        if (page < 0) return -1;
        setup = true;  // opened by an action: what it set up isn't known
    }
    const int i = rowByKey(get(page).items, r.key);
    if (index) *index = i;
    if (live) *live = i >= 0 && !setup;
    if (setupOut) *setupOut = setup;
    return page;
}
bool goToRef(const RowRef& r, bool run) {
    if (!g_open) open();
    textInputStop();
    g_nav.clear();
    push(0);
    if (r.chainKnown) {
        for (const std::string& k : r.chain) {
            Frame& f = g_nav.back();
            std::vector<Item>& items = get(f.menu).items;
            const int li = linkByKey(items, k);
            if (li < 0) return false;
            f.sel = li;
            clampScroll(f, int(items.size()));
            Item& link = items[size_t(li)];
            const int target = link.target;
            if (link.badge == Badge::NA || !gateExperimental(link)) return false;
            activate(link);  // what the link sets up, then its page
            if (g_nav.back().menu != target) return false;
        }
    } else {
        const int page = pageByName(r.page);
        if (page < 0) return false;
        if (page != 0) push(page);
    }
    Frame& f = g_nav.back();
    std::vector<Item>& items = get(f.menu).items;
    const int i = rowByKey(items, r.key);
    if (i < 0) return false;
    f.sel = i;
    clampScroll(f, int(items.size()));
    g_snap = true;
    if (run) activate(items[size_t(i)]);
    return true;
}
bool runItem(Item& it) {
    if (it.type == Type::Info && it.badge != Badge::NA) return false;
    activate(it);
    return true;
}
bool hotkeyUsesKey(int vk) {
    if (vk <= 0 || vk >= 256) return false;
    for (int j = 0; j < int(Hotkey::Count); ++j)
        if (hotkey(Hotkey(j)) == vk) return true;
    return false;
}

namespace {

// ---------------------------------------------------------------------------------------------
//  Rendering
// ---------------------------------------------------------------------------------------------
std::string valueText(const Item& it) {
    switch (it.type) {
    case Type::Int: return util::fmt(it.fmt ? it.fmt : "%d", *it.i);
    case Type::Float: return util::fmt(it.fmt ? it.fmt : "%.2f", *it.f);
    case Type::List: {
        if (it.opts.empty()) return "-";
        const std::string& o = it.opts[size_t(*it.i) % it.opts.size()];
        return it.rawOpts && o != "None" ? o : i18n::tr(o);
    }
    default: return it.value ? it.value() : std::string();
    }
}
float fraction(const Item& it) {
    if (it.type == Type::Int && it.imax > it.imin) return float(*it.i - it.imin) / float(it.imax - it.imin);
    if (it.type == Type::Float && it.fmax > it.fmin) return (*it.f - it.fmin) / (it.fmax - it.fmin);
    return 0.f;
}

void badge(const char* txt, float right, float cy, uint32_t col, uint32_t textCol = 0) {
    float w = estW(txt, th::TextSmall) + PX(10), h = PY(16);
    rect(right - w, cy - h * 0.5f, w, h, WithA(col, 0x30));
    rect(right - w, cy - h * 0.5f, PX(2), h, col);
    text(txt, right - w * 0.5f + PX(1), cy, th::TextSmall - 0.001f, textCol ? textCol : col, 1);
}

// Draws the right side of a row; returns where the label must end.
float drawValue(const Item& it, float right, float rowY, float cy, bool sel) {
    const uint32_t acc = accent();
    float end = right;
    if (it.badge == Badge::NA) {
        const std::string na = i18n::tr("N/A");
        badge(na.c_str(), right, cy, th::NA);
        return right - std::max(PX(52), estW(na, th::TextSmall) + PX(18));  // a longer translation (N/D, Н/Д...)
    }
    switch (it.type) {
    case Type::Toggle: {
        bool on = it.b ? *it.b : false;
        float tw = PX(30), tht = PY(14), tx = right - tw, ty = cy - tht * 0.5f;
        rect(tx, ty, tw, tht, on ? WithA(th::On, 0x48) : th::TrackOff);
        rect(tx, ty, tw, PY(1), on ? WithA(th::On, 0x90) : 0xFFFFFF18);
        float kw = PX(12), kh = PY(10);
        rect(on ? tx + tw - kw - PX(2) : tx + PX(2), cy - kh * 0.5f, kw, kh, on ? th::On : th::Off);
        const std::string state = i18n::tr(on ? "ON" : "OFF");
        text(state, tx - PX(8), cy, th::TextSmall, on ? th::On : th::Off, 2);
        end = tx - PX(8) - estW(state, th::TextSmall) - PX(8);
        break;
    }
    case Type::Int:
    case Type::Float: {
        float bw = th::SliderBoxW, bx = right - bw, t = fraction(it);
        uint32_t chev = sel ? acc : th::TextMuted;
        text("<", bx, cy, th::TextRow, t <= 0.0001f ? WithA(chev, 0x40) : chev, 0);
        text(">", right, cy, th::TextRow, t >= 0.9999f ? WithA(chev, 0x40) : chev, 2);
        text(valueText(it), bx + bw * 0.5f, cy, th::TextRow, sel ? th::TextSel : th::Text, 1);
        float barX = bx + PX(14), barW = bw - PX(28), barY = rowY + th::RowH - PY(5);
        rect(barX, barY, barW, PY(2), th::Track);
        rect(barX, barY, std::max(PX(2), barW * t), PY(2), sel ? acc : WithA(acc, 0x70));
        end = bx - PX(8);
        break;
    }
    case Type::List: {
        float bw = th::ListBoxW, bx = right - bw;
        uint32_t chev = sel ? acc : th::TextMuted;
        text("<", bx, cy, th::TextRow, chev, 0);
        text(">", right, cy, th::TextRow, chev, 2);
        text(fit(valueText(it), bw - PX(30), th::TextRow), bx + bw * 0.5f, cy, th::TextRow, sel ? th::TextSel : th::Text, 1);
        end = bx - PX(8);
        break;
    }
    case Type::Link: {
        text(">", right, cy, th::TextRow, sel ? acc : th::TextMuted, 2);
        end = right - PX(18);
        std::string v = it.value ? it.value() : std::string();
        if (!v.empty()) {
            text(v, end, cy, th::TextSmall, th::TextMuted, 2);
            end -= estW(v, th::TextSmall) + PX(8);
        }
        break;
    }
    case Type::Action:
    case Type::Info: {
        std::string v = it.value ? it.value() : std::string();
        if (!v.empty()) {
            v = fit(v, th::ListBoxW + PX(20), th::TextSmall);
            text(v, right, cy, th::TextSmall, it.type == Type::Info ? th::TextDim : th::TextMuted, 2);
            end = right - estW(v, th::TextSmall) - PX(8);
        }
        break;
    }
    }
    if (it.badge == Badge::Exp) {
        const std::string exp = i18n::tr("EXP");
        badge(exp.c_str(), end, cy, th::Exp);
        end -= std::max(PX(44), estW(exp, th::TextSmall) + PX(18));  // a longer translation (DENEYSEL), PR #51
    }
    return end;
}

std::string breadcrumb(float maxW) {
    std::vector<std::string> parts;
    for (size_t i = 0; i < g_nav.size(); ++i)
        parts.push_back(i == 0 ? i18n::tr("HOME") : i18n::heading(get(g_nav[i].menu).title));
    auto join = [&](size_t from) {
        std::string s = from > 0 ? "... > " : "";
        for (size_t i = from; i < parts.size(); ++i) s += (i > from ? "  >  " : "") + parts[i];
        return s;
    };
    size_t first = 0;
    std::string s = join(first);
    while (first + 1 < parts.size() && estW(s, th::TextSmall) > maxW) s = join(++first);
    return fit(s, maxW, th::TextSmall);
}

void footerCell(const char* t, float x, float w, float cy, bool active) {
    text(t, x + w * 0.5f, cy, th::TextFooter, active ? th::TextDim : WithA(th::TextMuted, 0x70), 1);
}

void searchIcon(float x, float cy, float sizePx, uint32_t col) {
    struct Px { int dx, dy, run; float a; };
    static std::map<int, std::vector<Px>> cache;
    const int S = std::max(8, int(sizePx));
    std::vector<Px>& px = cache[S];
    if (px.empty()) {
        const float c = S * 0.41f, ro = S * 0.36f, t = std::max(1.6f, S * 0.125f), ri = ro - t;
        const float hx0 = c + ro * 0.62f, hx1 = S - 1.0f, hr = t * 0.62f;  // the handle, along the diagonal
        auto inside = [&](float sx, float sy) {
            const float d = std::hypot(sx - c, sy - c);
            if (d >= ri && d <= ro) return true;
            // distance to the segment (hx0, hx0) - (hx1, hx1)
            const float k = std::max(0.f, std::min(1.f, ((sx - hx0) + (sy - hx0)) / (2.f * (hx1 - hx0))));
            const float qx = hx0 + k * (hx1 - hx0), qy = qx;
            return std::hypot(sx - qx, sy - qy) <= hr;
        };
        for (int j = 0; j < S; ++j) {
            for (int i = 0; i < S; ++i) {
                int hit = 0;
                for (int sj = 0; sj < 4; ++sj)
                    for (int si = 0; si < 4; ++si) hit += inside(i + (si + 0.5f) / 4.f, j + (sj + 0.5f) / 4.f);
                if (hit < 1) continue;
                const float a = hit / 16.f;
                if (a >= 0.95f && !px.empty() && px.back().dy == j && px.back().a >= 0.95f && px.back().dx + px.back().run == i)
                    ++px.back().run;
                else
                    px.push_back({i, j, 1, a});
            }
        }
    }
    const float ox = SnapX(x), oy = SnapY(cy - PY(S * 0.5f));
    const uint32_t a0 = col & 0xFFu;
    for (const Px& p : px)
        rect(ox + PX(float(p.dx)), oy + PY(float(p.dy)), PX(float(p.run)), PY(1), WithA(col, uint32_t(a0 * std::min(1.f, p.a) + 0.5f)));
}

void textWithCaret(const std::string& v, size_t caret, bool all, bool caretOn, float x, float cy, float maxW, float size,
                   uint32_t col, uint32_t selCol) {
    caret = std::min(caret, v.size());
    size_t from = 0;  // the first character shown: enough cut from the front for the caret to fit
    while (from < caret && estW(v.substr(from, caret - from), size) > maxW - PX(6)) from = cpNext(v, from);
    const std::string shown = fit(v.substr(from), maxW, size);
    if (all && !v.empty()) rect(x - PX(2), cy - size * 0.62f, std::min(maxW, estW(shown, size)) + PX(4), size * 1.24f, selCol);
    text(shown, x, cy, size, col, 0);
    if (caretOn && !all) {
        const float cx = x + estW(v.substr(from, caret - from), size);
        rect(cx, cy - size * 0.55f, PX(2), size * 1.1f, col);
    }
}

// menu's title bar, to its right (left when the menu sits at the screen's right edge): the picture edge to edge, the
// accent line across its top and bottom, small tags in its top left corner (the first in the accent colour), and the
// name big along its bottom over a dark fade, in Pricedown like the page titles, with a short accent stroke under it.
// A new picture rises into place and fades in; while one decodes, a shimmer runs across the card.
void drawCard(Menu& m, const Frame& f, float x, float w, float menuTop) {
    const Item* it = f.sel >= 0 && f.sel < int(m.items.size()) ? &m.items[size_t(f.sel)] : nullptr;
    auto fill = it && it->thing ? g_cardFill.find(it->thing->kind) : g_cardFill.end();
    Card c;
    if (fill == g_cardFill.end() || !fill->second(it->thing->id, &c)) { g_cardShown = CardShown{}; return; }
    if (c.title.empty()) c.title = it->label;
    const std::string key = it->thing->kind + "|" + it->thing->id;
    if (c.loading && g_cardShown.key == key && g_cardShown.tex >= 0) c.tex = g_cardShown.tex;  // keep it while it reloads
    if (key != g_cardShown.key) g_cardShown = CardShown{key, c.tex, util::now()};
    else if (c.tex != g_cardShown.tex) g_cardShown.tex = c.tex, g_cardShown.since = util::now();
    const float in = std::min(1.f, float(util::now() - g_cardShown.since) / 0.20f);
    const float ease = 1.f - (1.f - in) * (1.f - in) * (1.f - in);  // ease-out cubic
    const float menuAlpha = g_alpha;
    g_alpha = menuAlpha * (0.25f + 0.75f * ease);
    const uint32_t acc = accent(), acc2 = accent2();
    const float cw = std::min(PX(380.f), w * 1.04f), gap = PX(14.f + th::BorderPx);
    float cx = x + w + gap;
    if (cx + cw > 0.995f) cx = x - gap - cw;
    cx = SnapX(cx);
    const float ch = cw / std::clamp(c.aspect, 0.5f, 4.f) * (g_winW / g_winH);
    const float top = SnapY(menuTop + th::BannerH + PY(6.f * (1.f - ease)));
    const float padX = PX(14), padY = PY(12);
    // glow (the theme's), then the picture or what stands in for it
    if (th::GlowPx > 0.f && (th::Glow & 0xFF)) {
        const uint32_t ga = th::Glow & 0xFF;
        for (int k = 4; k >= 1; --k) {
            const float g = PX(th::GlowPx * float(k) / 4.f), gy = PY(th::GlowPx * float(k) / 4.f);
            rect(cx - g, top - gy, cw + g * 2.f, ch + gy * 2.f, WithA(th::Glow, uint32_t(ga * g_alpha / 5.f)));
        }
    }
    rect(cx - PX(1), top - PY(1), cw + PX(2), ch + PY(2), WithA(0x000000FF, uint32_t(0x60 * g_alpha)));  // a soft edge
    if (c.tex >= 0) {
        drawImage(c.tex, cx, top, cw, ch, g_alpha);
    } else {
        vgrad(cx, top, cw, ch, th::TitleBar, th::Panel);
        if (c.loading) {  // a band of light sweeping across while it decodes (a few milliseconds)
            const float t = float(std::fmod(util::now(), 1.1) / 1.1), bw = cw * 0.35f, bx = cx - bw + (cw + bw) * t;
            const float l = std::max(cx, bx), r = std::min(cx + cw, bx + bw);
            if (r > l) hgrad(l, top, r - l, ch, WithA(acc, 0x00), WithA(acc, 0x26));
        } else if (!c.note.empty()) {
            text(fit(c.note, cw - padX * 2.f, th::TextSmall), cx + cw * 0.5f, top + ch * 0.42f, th::TextSmall, th::TextDim, 1);
        }
    }
    // the dark fade the name sits on, over the lower half
    const float fadeH = ch * 0.58f;
    vgrad(cx, top + ch - fadeH, cw, fadeH, 0x06040C00, 0x06040CF0);
    // accent lines, top and bottom
    hgrad(cx, top, cw, PY(2), acc, acc2);
    hgrad(cx, top + ch - PY(2), cw, PY(2), acc2, acc);
    // tags, top left: small pills (the first one filled with the accent)
    {
        const float th_ = PY(19), size = th::TextSmall * 0.92f, py = top + padY;
        float px = cx + padX;
        for (size_t i = 0; i < c.tags.size(); ++i) {
            if (c.tags[i].empty()) continue;
            const std::string tag = fit(c.tags[i], cw * 0.45f, size);
            const float tw = estW(tag, size) + PX(16);
            if (px + tw > cx + cw - padX) break;
            if (i == 0) {
                hgrad(px, py, tw, th_, WithA(acc, 0xEE), WithA(acc2, 0xEE));
                text(tag, px + tw * 0.5f, py + th_ * 0.5f, size, 0xFFFFFFFF, 1);
            } else {
                rect(px, py, tw, th_, 0x06040CB8);
                rect(px, py, PX(2), th_, WithA(acc2, 0xD0));
                text(tag, px + tw * 0.5f + PX(1), py + th_ * 0.5f, size, th::TextDim, 1);
            }
            px += tw + PX(6);
        }
    }
    // the name, big, along the bottom, sliding in from the left with the fade-in. Pricedown, its letters spaced
    // apart a little (its outlines touch at this size); one line when it fits at a good size, else two lines split
    // at the space that balances them best, else smaller. Always inside the card.
    {
        const float slide = PX(10.f * (1.f - ease));
        const float room = cw - padX * 2.f - PX(4);
        const float base = top + ch - padY - PY(6);  // the stroke under the name sits here
        const std::string head = i18n::heading(c.title);
        if (settings.pricedown && pd::ready() && !hasNonAscii(head)) {
            constexpr float kTrack = 0.10f;  // a tenth of the capital height between letters
            const float want = std::min(ch * 0.15f, PY(38)), least = want * 0.62f;
            std::vector<std::string> lines{head};
            float cap = want;
            if (pd::width(head, cap, kTrack) > room) {
                const float one = want * room / pd::width(head, want, kTrack);
                // two lines at the space that makes the longer of them shortest
                size_t best = std::string::npos;
                float bestW = 1e9f;
                for (size_t sp = head.find(' '); sp != std::string::npos; sp = head.find(' ', sp + 1)) {
                    const float wl = std::max(pd::width(head.substr(0, sp), want, kTrack), pd::width(head.substr(sp + 1), want, kTrack));
                    if (wl < bestW) bestW = wl, best = sp;
                }
                const float two = best == std::string::npos ? 0.f : std::min(want * 0.82f, want * room / bestW);
                if (one >= least || two <= one) {
                    cap = one;
                } else {
                    lines = {head.substr(0, best), head.substr(best + 1)};
                    cap = two;
                }
            }
            const float lineH = cap * 1.32f;
            float cy = base - PY(9) - cap * 0.5f - lineH * float(lines.size() - 1);
            for (const std::string& l : lines) {
                pd::draw(l, cx + padX + slide, cy, cap, pd::White, 1.f, 0, kTrack);
                cy += lineH;
            }
        } else {
            const float size = std::min(th::TextTitle * 1.35f, ch * 0.15f);
            textShadow(fit(c.title, room, size), cx + padX + slide, base - PY(9) - size * 0.55f, size, th::TextSel, 0);
        }
        hgrad(cx + padX + slide, base, PX(44), PY(3), acc, acc2);
    }
    if (th::BorderPx > 0.f && (th::Border & 0xFF)) {
        const float bx = PX(th::BorderPx), by = PY(th::BorderPx);
        const uint32_t bc = WithA(th::Border, uint32_t(float(th::Border & 0xFF) * g_alpha));
        rect(cx - bx, top - by, cw + bx * 2.f, by, bc);
        rect(cx - bx, top + ch, cw + bx * 2.f, by, bc);
        rect(cx - bx, top, bx, ch, bc);
        rect(cx + cw, top, bx, ch, bc);
    }
    g_alpha = menuAlpha;
}

}  // namespace

// =========================================================================================
// KastCity Custom Minimalist In-Game Dual-Panel HUD (KastCity Core)
// =========================================================================================
namespace {
float g_hlLeft = 0.f;
bool g_snapLeft = true;

namespace dg {
uint32_t BgPanel    = 0x090D16E6;
uint32_t BgHeader   = 0x0E1525F0;
uint32_t BgFooter   = 0x090D16E6;
uint32_t BgDesc     = 0x060911CC;
uint32_t Border     = 0x38BDF855;
uint32_t DescBorder = 0xFFFFFF22;
uint32_t Divider    = 0xFFFFFF18;
uint32_t Accent     = 0x38BDF8FF;
uint32_t RowSelBg   = 0x38BDF82C;
uint32_t TextMain   = 0xE6EDF7FF;
uint32_t TextSel    = 0xFFFFFFFF;
uint32_t TextDim    = 0x9AA8BCFF;
uint32_t TextMuted  = 0x7D8DA3FF;
uint32_t TrackOff   = 0x1B2538FF;
uint32_t BgSidebar  = 0x0D111AF2;
uint32_t BgCard     = 0x141926EB;
uint32_t CardBorder = 0xFFFFFF16;
uint32_t RowDiv     = 0xFFFFFF10;
float    LeftDimAlpha = 0.86f;
constexpr uint32_t KnobOff = 0x64748BFF;
constexpr uint32_t ActiveGreen = 0x22C55EFF;

void syncFromTheme() {
    Accent = g_acc ? g_acc : 0x38BDF8FF;
    switch (settings.uiStyle) {
    case 1:  // Vice Neon (Miami night glass)
        BgPanel      = 0x10081ACC;
        BgHeader     = 0x180D28D8;
        BgFooter     = 0x10081ACC;
        BgDesc       = 0x0D0716C2;
        Border       = WithA(Accent, 0x6E);
        DescBorder   = WithA(Accent, 0x38);
        Divider      = WithA(Accent, 0x28);
        RowSelBg     = WithA(Accent, 0x32);
        TextMain     = 0xF3ECF9FF;
        TextSel      = 0xFFFFFFFF;
        TextDim      = 0xB8A6CEFF;
        TextMuted    = 0x9480ADFF;
        TrackOff     = 0x26173AFF;
        BgSidebar    = 0x130B20D2;
        BgCard       = 0x1D132CC4;
        CardBorder   = WithA(Accent, 0x28);
        RowDiv       = 0xFFFFFF12;
        LeftDimAlpha = 0.88f;
        break;
    case 2:  // Saf OLED Siyah (Ultra high contrast)
        BgPanel      = 0x050609DC;
        BgHeader     = 0x0A0C12E4;
        BgFooter     = 0x050609DC;
        BgDesc       = 0x080A0FD2;
        Border       = 0xFFFFFF2A;
        DescBorder   = 0xFFFFFF1E;
        Divider      = 0xFFFFFF16;
        RowSelBg     = WithA(Accent, 0x28);
        TextMain     = 0xECEFF4FF;
        TextSel      = 0xFFFFFFFF;
        TextDim      = 0x9DA7B8FF;
        TextMuted    = 0x7A8494FF;
        TrackOff     = 0x171B24FF;
        BgSidebar    = 0x06070BE0;
        BgCard       = 0x10131BD4;
        CardBorder   = 0xFFFFFF18;
        RowDiv       = 0xFFFFFF10;
        LeftDimAlpha = 0.88f;
        break;
    case 3:  // Klasik Seffaf (KastCity v1.0.0)
        BgPanel      = 0x080C12C2;
        BgHeader     = 0x080C12C2;
        BgFooter     = 0x080C12C2;
        BgDesc       = 0x05080D88;
        Border       = WithA(Accent, 0x40);
        DescBorder   = 0xFFFFFF1F;
        Divider      = 0xFFFFFF14;
        RowSelBg     = WithA(Accent, 0x24);
        TextMain     = 0xE2E8F0FF;
        TextSel      = 0xFFFFFFFF;
        TextDim      = 0x8E9BAEFF;
        TextMuted    = 0x8E9BAEFF;
        TrackOff     = 0x1E293BFF;
        BgSidebar    = 0x080C12AC;
        BgCard       = 0x0E1422A8;
        CardBorder   = 0xFFFFFF18;
        RowDiv       = 0xFFFFFF10;
        LeftDimAlpha = 0.68f;
        break;
    default:  // 0: Obsidyen Cam (Yeni Varsayilan)
        BgPanel      = 0x0B0C14C8;
        BgHeader     = 0x11131FD2;
        BgFooter     = 0x0B0C14C8;
        BgDesc       = 0x141724C0;
        Border       = 0xFFFFFF1E;
        DescBorder   = 0xFFFFFF18;
        Divider      = 0xFFFFFF14;
        RowSelBg     = WithA(Accent, 0x2E);
        TextMain     = 0xE8ECF4FF;
        TextSel      = 0xFFFFFFFF;
        TextDim      = 0x9AA3B5FF;
        TextMuted    = 0x788296FF;
        TrackOff     = 0x2A2F3FFF;
        BgSidebar    = 0x10121CD0;
        BgCard       = 0x181B28C0;
        CardBorder   = 0xFFFFFF14;
        RowDiv       = 0xFFFFFF10;
        LeftDimAlpha = 0.86f;
        break;
    }
}
}  // namespace dg

void drawBorder1px(float x, float y, float w, float h, uint32_t col) {
    const float bx = PX(1.f), by = PY(1.f);
    rect(x, y, w, by, col);
    rect(x, y + h - by, w, by, col);
    rect(x, y + by, bx, std::max(0.f, h - by * 2.f), col);
    rect(x + w - bx, y + by, bx, std::max(0.f, h - by * 2.f), col);
}

void roundedRectCorners(float x, float y, float w, float h, float rTL, float rTR, float rBR, float rBL, uint32_t col) {
    col = Faded(col);
    if ((col & 0xFFu) == 0 || w <= 0.f || h <= 0.f) return;
    g_drew = true;
    const float maxR = std::min(w * g_winW, h * g_winH) * 0.5f;
    rTL = std::clamp(rTL, 0.f, maxR);
    rTR = std::clamp(rTR, 0.f, maxR);
    rBR = std::clamp(rBR, 0.f, maxR);
    rBL = std::clamp(rBL, 0.f, maxR);
    if (rTL <= 0.5f && rTR <= 0.5f && rBR <= 0.5f && rBL <= 0.5f) {
        drawRect(x, y, w, h, col);
        return;
    }
    constexpr int kSeg = 6;  // 6 segments per rounded corner -> <= 28 vertices (drawPoly max is 64)
    constexpr float kPiHalf = 1.57079632679f;
    float pts[64 * 2];
    int n = 0;
    auto pushPt = [&](float px, float py) {
        if (n < 64) { pts[n * 2] = px; pts[n * 2 + 1] = py; ++n; }
    };
    auto addArc = [&](float cx, float cy, float rPx, float a0, float a1) {
        if (rPx <= 0.5f) { pushPt(cx, cy); return; }
        const float rx = PX(rPx), ry = PY(rPx);
        for (int i = 0; i <= kSeg; ++i) {
            const float a = a0 + (a1 - a0) * (float(i) / float(kSeg));
            pushPt(cx + std::cos(a) * rx, cy + std::sin(a) * ry);
        }
    };
    // Clockwise: Top-Left -> Top-Right -> Bottom-Right -> Bottom-Left
    addArc(x + PX(rTL), y + PY(rTL), rTL, kPiHalf * 2.f, kPiHalf * 3.f);
    addArc(x + w - PX(rTR), y + PY(rTR), rTR, kPiHalf * 3.f, kPiHalf * 4.f);
    addArc(x + w - PX(rBR), y + h - PY(rBR), rBR, 0.f, kPiHalf);
    addArc(x + PX(rBL), y + h - PY(rBL), rBL, kPiHalf, kPiHalf * 2.f);
    if (n >= 3) drawPoly(pts, n, col);
}

void roundedRect(float x, float y, float w, float h, float rPx, uint32_t col) {
    roundedRectCorners(x, y, w, h, rPx, rPx, rPx, rPx, col);
}

void drawCircle(float cx, float cy, float rPx, uint32_t col) {
    col = Faded(col);
    if ((col & 0xFFu) == 0 || rPx <= 0.2f) return;
    g_drew = true;
    constexpr int kN = 20;
    constexpr float kTwoPi = 6.28318530718f;
    float pts[kN * 2];
    const float rx = PX(rPx), ry = PY(rPx);
    for (int i = 0; i < kN; ++i) {
        const float a = kTwoPi * (float(i) / float(kN));
        pts[i * 2] = cx + std::cos(a) * rx;
        pts[i * 2 + 1] = cy + std::sin(a) * ry;
    }
    drawPoly(pts, kN, col);
}

void roundedBorder(float x, float y, float w, float h, float rPx, uint32_t col) {
    col = Faded(col);
    if ((col & 0xFFu) == 0 || w <= 0.f || h <= 0.f) return;
    g_drew = true;
    const float maxR = std::min(w * g_winW, h * g_winH) * 0.5f;
    const float r = std::clamp(rPx, 0.f, maxR);
    if (r <= 0.5f) { drawBorder1px(x, y, w, h, col); return; }
    constexpr int kSeg = 5;
    constexpr float kPiHalf = 1.57079632679f;
    float pts[48 * 2];
    int n = 0;
    auto pushPt = [&](float px, float py) {
        if (n < 48) { pts[n * 2] = px; pts[n * 2 + 1] = py; ++n; }
    };
    const float rx = PX(r), ry = PY(r);
    auto addArc = [&](float cx, float cy, float a0, float a1) {
        for (int i = 0; i <= kSeg; ++i) {
            const float a = a0 + (a1 - a0) * (float(i) / float(kSeg));
            pushPt(cx + std::cos(a) * rx, cy + std::sin(a) * ry);
        }
    };
    addArc(x + rx, y + ry, kPiHalf * 2.f, kPiHalf * 3.f);
    addArc(x + w - rx, y + ry, kPiHalf * 3.f, kPiHalf * 4.f);
    addArc(x + w - rx, y + h - ry, 0.f, kPiHalf);
    addArc(x + rx, y + h - ry, kPiHalf, kPiHalf * 2.f);
    const float lw = PY(1.0f);
    for (int i = 0; i < n; ++i) {
        const int j = (i + 1) % n;
        drawLine(pts[i * 2], pts[i * 2 + 1], pts[j * 2], pts[j * 2 + 1], lw, col);
    }
}

void drawSelectionCapsule(float x, float y, float w, float h, uint32_t acc) {
    if (settings.uiStyle == 3) {
        rect(x + PX(10.f), y + h, std::max(0.f, w - PX(20.f)), PY(1.5f), WithA(acc, 0x48));
        rect(x + PX(18.f), y + h + PY(1.5f), std::max(0.f, w - PX(36.f)), PY(1.5f), WithA(acc, 0x22));
        roundedRect(x, y, w, h, 6.f, WithA(acc, 0x24));
        roundedBorder(x, y, w, h, 6.f, acc);
        return;
    }
    roundedRect(x, y, w, h, 6.f, dg::RowSelBg);
    roundedBorder(x, y, w, h, 6.f, WithA(acc, 0x90));
    // Crisp 3px left accent indicator pill
    roundedRect(x + PX(2.f), y + PY(4.f), PX(3.f), std::max(PY(6.f), h - PY(8.f)), 1.5f, acc);
}

int catIconTex(const std::string& key, bool sel) {
    static std::unordered_map<std::string, int> cacheSel, cacheDim;
    auto& cache = sel ? cacheSel : cacheDim;
    auto it = cache.find(key);
    if (it != cache.end()) return it->second;
    const char* name = nullptr;
    if (key == "Player") name = "player";
    else if (key == "Weapons") name = "weapons";
    else if (key == "Vehicle") name = "vehicle";
    else if (key == "Teleport") name = "teleport";
    else if (key == "Spawner") name = "spawner";
    else if (key == "World") name = "world";
    else if (key == "NPC Inspector") name = "npc";
    else if (key == "Visuals") name = "visuals";
    else if (key == "Creator & Freecam") name = "creator";
    else if (key == "Sandbox Toys" || key == "Sandbox") name = "sandbox";
    else if (key == "Spooner") name = "spooner";
    else if (key == "Mission") name = "mission";
    else if (key == "Addons") name = "addons";
    else if (key == "Performans" || key == "Performance") name = "performance";
    else if (key == "Settings") name = "settings";
    else if (key == "Favorites") name = "favorites";
    else if (key == "Search All") name = "favorites";
    else { cache[key] = -1; return -1; }
    std::string file = std::string("icons\\") + name + (sel ? "_sel.png" : "_dim.png");
    int t = loadTexture(file);
    cache[key] = t;
    return t;
}

int catIconWhiteTex(const std::string& key) {
    static std::unordered_map<std::string, int> cache;
    auto it = cache.find(key);
    if (it != cache.end()) return it->second;
    const char* name = nullptr;
    if (key == "Player") name = "player";
    else if (key == "Weapons") name = "weapons";
    else if (key == "Vehicle") name = "vehicle";
    else if (key == "Teleport") name = "teleport";
    else if (key == "Spawner") name = "spawner";
    else if (key == "World") name = "world";
    else if (key == "NPC Inspector") name = "npc";
    else if (key == "Visuals") name = "visuals";
    else if (key == "Creator & Freecam") name = "creator";
    else if (key == "Sandbox Toys" || key == "Sandbox") name = "sandbox";
    else if (key == "Spooner") name = "spooner";
    else if (key == "Mission") name = "mission";
    else if (key == "Addons") name = "addons";
    else if (key == "Performans" || key == "Performance") name = "performance";
    else if (key == "Settings") name = "settings";
    else if (key == "Favorites") name = "favorites";
    else if (key == "Search All") name = "favorites";
    else { cache[key] = -1; return -1; }
    int t = loadTexture(std::string("icons\\") + name + "_wht.png");
    if (t < 0) t = catIconTex(key, true);
    cache[key] = t;
    return t;
}

std::string upperHud(const std::string& s) {
    static std::unordered_map<std::string, std::string> s_upperCache;
    auto itC = s_upperCache.find(s);
    if (itC != s_upperCache.end()) return itC->second;
    std::string out;
    out.reserve(s.size() + 4);
    for (size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) {
            out += char(c == 'i' ? 'I' : std::toupper(c));
            ++i;
        } else if (i + 1 < s.size() && c == 0xC3) {
            unsigned char n = static_cast<unsigned char>(s[i + 1]);
            if (n == 0xA7) { out += "\xC3\x87"; i += 2; }       // ç -> Ç
            else if (n == 0xB6) { out += "\xC3\x96"; i += 2; }  // ö -> Ö
            else if (n == 0xBC) { out += "\xC3\x9C"; i += 2; }  // ü -> Ü
            else { out += s[i]; out += s[i + 1]; i += 2; }
        } else if (i + 1 < s.size() && c == 0xC4) {
            unsigned char n = static_cast<unsigned char>(s[i + 1]);
            if (n == 0x9F) { out += "\xC4\x9E"; i += 2; }       // ğ -> Ğ
            else if (n == 0xB1) { out += 'I'; i += 2; }         // ı -> I
            else if (n == 0xB0) { out += "\xC4\xB0"; i += 2; }  // İ -> İ
            else { out += s[i]; out += s[i + 1]; i += 2; }
        } else if (i + 1 < s.size() && c == 0xC5) {
            unsigned char n = static_cast<unsigned char>(s[i + 1]);
            if (n == 0x9F) { out += "\xC5\x9E"; i += 2; }       // ş -> Ş
            else { out += s[i]; out += s[i + 1]; i += 2; }
        } else {
            out += s[i++];
        }
    }
    if (s_upperCache.size() < 512) s_upperCache.emplace(s, out);
    return out;
}

void drawHudHeader(float x, float y, float w, float headerH, float padX) {
    const float hcy = y + headerH * 0.5f;
    const float titleSize = 0.023f;
    text("KASTCITY", x + padX, hcy, titleSize, dg::TextSel, 0);
    const float dotX = x + padX + estW("KASTCITY", titleSize) + PX(8.f);
    roundedRect(dotX, hcy - PY(3.5f), PX(7.f), PY(7.f), 3.5f, dg::ActiveGreen);
    text("v" KASTCITY_VERSION_STRING, x + w - padX, hcy, th::TextFooter, dg::TextDim, 2);
}

kc::Telemetry g_hudTel{};
double g_hudTelNext = 0.0;
float g_hudFps = 60.f;
float g_subSlide = 1.f;
int g_lastRightMenu = -1;

void sampleLiveTelemetry(double now) {
    if (now < g_hudTelNext) return;
    g_hudTelNext = now + 0.15;
    g_hudTel = kc::sampleTelemetry();
}

void drawLiveStatusStrip(float x, float y, float w, float h, float padX) {
    (void)padX;
    const float bx = x + PX(10.f), bw = w - PX(20.f);
    const float by = y + PY(1.f), bh = h - PY(4.f);
    const float cy = by + bh * 0.5f;
    roundedRect(bx, by, bw, bh, 4.f, 0x05080DC8);
    drawBorder1px(bx, by, bw, bh, 0xFFFFFF18);

    // Left: HP micro-bar + percentage
    const int hpPct = std::clamp((g_hudTel.health * 100) / std::max(1, g_hudTel.maxHealth), 0, 100);
    const uint32_t hpCol = hpPct >= 60 ? 0x22C55EFF : hpPct >= 30 ? 0xFFB547FF : 0xFF4D6AFF;
    const float barX = bx + PX(7.f), barW = PX(28.f), barH = PY(4.f);
    rect(barX, cy - barH * 0.5f, barW, barH, 0xFFFFFF1C);
    rect(barX, cy - barH * 0.5f, std::max(PX(2.f), barW * (float(hpPct) / 100.f)), barH, hpCol);
    text(util::fmt("HP %d%%", hpPct), barX + barW + PX(5.f), cy, 0.0114f, dg::TextMain, 0);

    // Center: Vehicle speed / Wanted stars / On foot
    std::string mid;
    uint32_t midCol = dg::TextDim;
    if (g_hudTel.inVehicle) {
        mid = util::fmt("%d KM/H", g_hudTel.speedKmh);
        midCol = dg::Accent;
    } else if (g_hudTel.wanted > 0) {
        mid = util::fmt("* %d", g_hudTel.wanted);
        midCol = 0xFFB547FF;
    } else {
        mid = i18n::tr("ON FOOT");
        if (mid == "ON FOOT") mid = "YAYA";
    }
    text(mid, bx + bw * 0.48f, cy, 0.0114f, midCol, 1);

    // Right: Game clock (FPS/VRAM/REC live cleanly in the dedicated top-right overlay)
    text(util::fmt("%02d:%02d", g_hudTel.clockHour, g_hudTel.clockMinute), bx + bw - PX(8.f), cy, 0.0114f, dg::TextDim, 2);
}

// 6-Slot Customizable Quick Action Radial Wheel (Hold K)
bool g_wheelOpen = false;
int  g_wheelSel = -1;
float g_wheelFade = 0.f;

static constexpr int kWheelActionCount = 12;
static const char* kWheelActionLabels[kWheelActionCount] = {
    "Tamir & Yıka",
    "Full Recovery",
    "Aranmayı Sil",
    "Vale Çağır",
    "Düzelt / Boost",
    "Ölümsüzlük",
    "Serbest Uçuş",
    "Serbest Kamera",
    "Waypoint TP",
    "Trafiği Temizle",
    "Yakıt Doldur",
    "Uzak Temizlik"
};

bool isWheelActionActive(int actionId) {
    switch (actionId) {
    case 5: return player::state().god;
    case 6: return noclip::active();
    case 7: return freecam::active();
    default: return false;
    }
}

void runQuickWheelAction(int slot) {
    if (slot < 0 || slot >= 6) return;
    int aid = settings.wheelSlots[slot];
    if (aid < 0 || aid >= kWheelActionCount) aid = slot;
    kc::sfx::play(kc::sfx::Sound::Select, settings.uiSounds);
    switch (aid) {
    case 0: {
        Vehicle v = kc::vehicle::current();
        if (kc::vehicle::repair(v)) {
            kc::vehicle::clean(v);
            util::notify("Hızlı Çark: Araç onarıldı ve yıkandı");
        } else {
            util::notify("Hızlı Çark: Araçta değilsin");
        }
        break;
    }
    case 1:
        kc::player::fullRecovery();
        util::notify("Hızlı Çark: Full Recovery uygulandı");
        break;
    case 2:
        kc::player::clearWanted();
        util::notify("Hızlı Çark: Aranma temizlendi");
        break;
    case 3:
        kc::vehicle::callValet();
        break;
    case 4: {
        Vehicle v = kc::vehicle::current();
        if (game::exists(v)) {
            if (ENTITY::GET_ENTITY_SPEED(v) > 3.0f) {
                kc::vehicle::boost(v, 22.0f);
                util::notify("Hızlı Çark: Turbo Boost!");
            } else {
                kc::vehicle::flip(v);
                util::notify("Hızlı Çark: Araç düzeltildi");
            }
        } else {
            util::notify("Hızlı Çark: Araçta değilsin");
        }
        break;
    }
    case 5: {
        auto before = player::state();
        player::state().god = !before.god;
        if (!player::state().god) player::applyOffs(before);
        util::notify("Hızlı Çark: Ölümsüzlük %s", player::state().god ? "AÇIK" : "KAPALI");
        break;
    }
    case 6: {
        const bool next = !noclip::active();
        noclip::setActive(next);
        util::notify("Hızlı Çark: Serbest Uçuş %s", next ? "AÇIK" : "KAPALI");
        break;
    }
    case 7: {
        const bool next = !freecam::active();
        freecam::setActive(next);
        util::notify("Hızlı Çark: Serbest Kamera %s", next ? "AÇIK" : "KAPALI");
        break;
    }
    case 8:
        if (!bookmarks::toWaypoint()) {
            util::notify("Hızlı Çark: Haritada işaretli Waypoint yok");
        }
        break;
    case 9: {
        const int n = kc::vehicle::clearNearbyTraffic(75.0f, 40);
        util::notify("Hızlı Çark: %d araç temizlendi", n);
        break;
    }
    case 10: {
        Vehicle v = kc::vehicle::current();
        if (game::exists(v)) {
            if (vfuel::refuel(v)) util::notify("Hızlı Çark: Yakıt deposu dolduruldu");
            else util::notify("Hızlı Çark: Bu araçta yakıt desteği yok");
        } else {
            util::notify("Hızlı Çark: Araçta değilsin");
        }
        break;
    }
    case 11:
        kc::perf::triggerManualCleanup();
        break;
    default: break;
    }
}

void drawPerfOverlay(double now) {
    if (!settings.perfOverlay || settings.cleanMode) return;

    static double s_nextAt = 0.0;
    static int    s_lastProf = -1;
    static std::string s_fpsTxt;
    static std::string s_vramTxt;
    static std::string s_profTxt;
    static uint32_t s_vramCol = 0xE9E4F5FF;
    static uint32_t s_profCol = 0xA59CBDFF;

    if (now >= s_nextAt || s_lastProf != settings.perfVramProfile || s_fpsTxt.empty()) {
        s_nextAt = now + 1.5;
        s_lastProf = settings.perfVramProfile;

        const float fps = std::clamp(g_hudFps, 1.f, 999.f);
        const float ms  = 1000.f / fps;
        s_fpsTxt = util::fmt("%.0f FPS • %.1f ms", fps, ms);

        const kc::perf::VramSnapshot snap = kc::perf::snapshot(false);
        if (snap.valid) {
            s_vramTxt = util::fmt("VRAM %.1f/%.1f GB (%%%.0f)",
                                  snap.usedMb / 1024.0, snap.budgetMb / 1024.0, snap.usagePct);
            if (snap.usagePct >= 84.f) s_vramCol = 0xFF4D6AFF;
            else if (snap.usagePct >= 74.f) s_vramCol = 0xFFB547FF;
            else s_vramCol = 0x3CF5BEFF;
        } else {
            s_vramTxt = "VRAM --";
            s_vramCol = 0xA59CBDFF;
        }

        const int p = std::clamp(settings.perfVramProfile, 0, 2);
        if (p == 1) {
            s_profTxt = snap.guardActive ? "AKILLI • AKTİF" : "AKILLI";
            s_profCol = snap.guardActive ? 0xFFB547FF : 0x3CF5BEFF;
        } else if (p == 2) {
            s_profTxt = snap.guardActive ? "6 GB • AKTİF" : "6 GB";
            s_profCol = snap.guardActive ? 0xFFB547FF : 0x3CF5BEFF;
        } else {
            s_profTxt = "KAPALI";
            s_profCol = 0x857C99FF;
        }
    }

    ensureTheme();
    dg::syncFromTheme();
    g_alpha = 1.f;

    const float sz = 0.0124f;
    const float sepW = PX(14.f);
    const float wFps  = estW(s_fpsTxt, sz);
    const float wVram = estW(s_vramTxt, sz);
    const float wProf = estW(s_profTxt, sz);
    const float padX  = PX(11.f);
    const float pillW = padX * 2.f + PX(4.f) + wFps + sepW + wVram + sepW + wProf;
    const float pillH = PY(26.f);
    const float px    = 1.f - PX(14.f) - pillW;
    const float py    = PY(14.f);
    const float cy    = py + pillH * 0.5f;

    roundedRect(px, py, pillW, pillH, 6.f, 0x070B12DC);
    drawBorder1px(px, py, pillW, pillH, 0xFFFFFF22);
    rect(px + PX(2.f), py + PY(5.f), PX(2.5f), pillH - PY(10.f), dg::Accent);

    float tx = px + padX + PX(3.f);
    text(s_fpsTxt, tx, cy, sz, dg::TextSel, 0);
    tx += wFps + sepW * 0.5f;
    rect(tx, py + PY(7.f), PX(1.f), pillH - PY(14.f), 0xFFFFFF24);
    tx += sepW * 0.5f;
    text(s_vramTxt, tx, cy, sz, s_vramCol, 0);
    tx += wVram + sepW * 0.5f;
    rect(tx, py + PY(7.f), PX(1.f), pillH - PY(14.f), 0xFFFFFF24);
    tx += sepW * 0.5f;
    text(s_profTxt, tx, cy, sz, s_profCol, 0);
}

void tickAndDrawQuickWheel(float dt, bool focused) {
    const bool canOpen = focused && settings.quickWheel && !g_open && !g_text.active && !g_capturing && !phone::isTyping();
    const bool kDown = canOpen && ((GetAsyncKeyState('K') & 0x8000) != 0);

    if (kDown && !g_wheelOpen) {
        g_wheelOpen = true;
        g_wheelSel = -1;
        kc::sfx::play(kc::sfx::Sound::Open, settings.uiSounds);
        HWND gw = gameWindow();
        RECT cr{};
        if (gw && GetClientRect(gw, &cr)) {
            POINT cPt{cr.right / 2, cr.bottom / 2};
            ClientToScreen(gw, &cPt);
            ClipCursor(nullptr);
            SetCursorPos(cPt.x, cPt.y);
        }
    } else if (!kDown && g_wheelOpen) {
        const int chosen = g_wheelSel;
        g_wheelOpen = false;
        g_wheelSel = -1;
        if (chosen >= 0 && chosen < 6 && focused) runQuickWheelAction(chosen);
        else kc::sfx::play(kc::sfx::Sound::Close, settings.uiSounds);
    }

    const float tgt = g_wheelOpen ? 1.f : 0.f;
    g_wheelFade = g_wheelFade < tgt ? std::min(tgt, g_wheelFade + dt / 0.09f)
                                    : std::max(tgt, g_wheelFade - dt / 0.09f);
    if (g_wheelFade <= 0.005f) return;

    if (g_wheelOpen) {
        ClipCursor(nullptr);
        HWND gw = gameWindow();
        POINT pt{};
        RECT cr{};
        if (gw && GetCursorPos(&pt) && ScreenToClient(gw, &pt) && GetClientRect(gw, &cr) && cr.right > 32 && cr.bottom > 32) {
            const float dx = float(pt.x - cr.right / 2);
            const float dy = float(pt.y - cr.bottom / 2);
            const float dist = std::sqrt(dx * dx + dy * dy);
            int nextSel = -1;
            if (dist >= 34.f) {
                // Angle: 0 = top (12 o'clock), clockwise in [0, 2*pi)
                constexpr float kPi = 3.14159265f;
                float ang = std::atan2(dx, -dy);
                if (ang < 0.f) ang += 2.f * kPi;
                nextSel = int(std::floor((ang + kPi / 6.f) / (kPi / 3.f))) % 6;
            }
            if (nextSel != g_wheelSel) {
                g_wheelSel = nextSel;
                if (nextSel >= 0) kc::sfx::play(kc::sfx::Sound::Nav, settings.uiSounds);
            }
        }
    }

    ensureTheme();
    dg::syncFromTheme();
    const float ease = 1.f - (1.f - g_wheelFade) * (1.f - g_wheelFade);
    g_alpha = ease;

    auto slotAction = [](int i) -> int {
        int a = settings.wheelSlots[i];
        return (a >= 0 && a < kWheelActionCount) ? a : i;
    };

    const float cx = 0.5f, cy = 0.5f;
    const float hubW = PX(158.f), hubH = PY(44.f);
    roundedRect(cx - hubW * 0.5f, cy - hubH * 0.5f, hubW, hubH, 8.f, 0x070B12E8);
    drawBorder1px(cx - hubW * 0.5f, cy - hubH * 0.5f, hubW, hubH, dg::Accent);
    const char* hubTxt = (g_wheelSel >= 0 && g_wheelSel < 6) ? kWheelActionLabels[slotAction(g_wheelSel)] : "KASTCITY";
    text(hubTxt, cx, cy, 0.0132f, (g_wheelSel >= 0) ? dg::Accent : dg::TextSel, 1);

    constexpr float kTwoPi = 6.2831853f;
    const float radPx = 158.f * (0.88f + 0.12f * ease);
    const float cardW = PX(144.f), cardH = PY(36.f);
    for (int i = 0; i < 6; ++i) {
        const int aid = slotAction(i);
        const bool active = isWheelActionActive(aid);
        const float ang = float(i) * (kTwoPi / 6.f);
        const float sx = cx + PX(std::sin(ang) * radPx);
        const float sy = cy - PY(std::cos(ang) * radPx);
        const bool sel = (i == g_wheelSel);
        const uint32_t bg = sel ? WithA(dg::Accent, 0x3C) : (active ? 0x0B241BE6 : 0x080D16E2);
        const uint32_t brd = sel ? dg::Accent : (active ? 0x22C55EC0 : 0xFFFFFF28);
        roundedRect(sx - cardW * 0.5f, sy - cardH * 0.5f, cardW, cardH, 7.f, bg);
        drawBorder1px(sx - cardW * 0.5f, sy - cardH * 0.5f, cardW, cardH, brd);
        if (active) {
            std::string lbl = std::string(kWheelActionLabels[aid]) + " •";
            text(lbl.c_str(), sx, sy, 0.0128f, sel ? dg::TextSel : 0x4ADE80FF, 1);
        } else {
            text(kWheelActionLabels[aid], sx, sy, 0.0128f, sel ? dg::TextSel : dg::TextMain, 1);
        }
    }
    g_alpha = 1.f;
}

struct PanelHit {
    bool valid = false;
    float x = 0.f, y = 0.f, w = 0.f, h = 0.f, listY = 0.f, rowH = 0.f;
    int vis = 0, top = 0, total = 0;
    std::vector<float> rowYs;
};
PanelHit g_hitLeft, g_hitRight, g_hitClassic;

int hitTestRow(const PanelHit& ph, float mx, float my) {
    if (!ph.valid || ph.vis <= 0 || ph.total <= 0 || ph.rowH <= 1e-6f) return -1;
    if (mx < ph.x || mx > ph.x + ph.w) return -1;
    if (!ph.rowYs.empty()) {
        for (size_t i = 0; i < ph.rowYs.size(); ++i) {
            if (my >= ph.rowYs[i] && my < ph.rowYs[i] + ph.rowH) {
                const int idx = ph.top + int(i);
                return (idx >= 0 && idx < ph.total) ? idx : -1;
            }
        }
        return -1;
    }
    const float relY = my - ph.listY;
    if (relY < 0.f || relY >= float(ph.vis) * ph.rowH) return -1;
    const int idx = ph.top + int(relY / ph.rowH);
    return (idx >= 0 && idx < ph.total) ? idx : -1;
}

bool hitTestPanel(const PanelHit& ph, float mx, float my) {
    return ph.valid && mx >= ph.x && mx <= ph.x + ph.w && my >= ph.y && my <= ph.y + ph.h;
}

void tickMenuMouse() {
    static POINT s_lastPt{-9999, -9999};
    static bool s_prevL = false, s_prevR = false, s_prevM = false;

    const bool lNow = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    const bool rNow = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
    const bool mNow = (GetAsyncKeyState(VK_MBUTTON) & 0x8000) != 0;
    const bool lClick = lNow && !s_prevL;
    const bool rClick = rNow && !s_prevR;
    const bool mClick = mNow && !s_prevM;
    s_prevL = lNow;
    s_prevR = rNow;
    s_prevM = mNow;

    if (!g_open || g_text.active || g_capturing || g_nav.empty()) return;

    HWND gw = gameWindow();
    if (!gw || GetForegroundWindow() != gw) return;

    // If cursor is clipped to a tiny 1x1 box (game camera look mode), never interfere
    RECT clip{};
    if (GetClipCursor(&clip) && (clip.right - clip.left <= 8) && (clip.bottom - clip.top <= 8)) return;

    POINT pt{};
    RECT cr{};
    if (!GetCursorPos(&pt)) return;
    if (phone::isPointOverPhone(pt)) return;
    if (!ScreenToClient(gw, &pt) || !GetClientRect(gw, &cr)) return;
    if (cr.right <= 32 || cr.bottom <= 32) return;

    const bool moved = (pt.x != s_lastPt.x || pt.y != s_lastPt.y);
    s_lastPt = pt;
    if (!moved && !lClick && !rClick && !mClick) return;

    const float mx = float(pt.x) / float(cr.right);
    const float my = float(pt.y) / float(cr.bottom);

    auto runRowClick = [&](Frame& f, const PanelHit& ph, int idx) {
        Menu& m = get(f.menu);
        if (idx < 0 || idx >= int(m.items.size())) return;
        f.sel = idx;
        clampScroll(f, int(m.items.size()));
        Item& it = m.items[size_t(idx)];
        if (it.adjustable()) {
            const float ctrlLeft = ph.x + ph.w - PX(144.f);
            const float ctrlMid  = ph.x + ph.w - PX(74.f);
            if (mx >= ctrlLeft && mx < ctrlMid) { adjust(it, -1); return; }
            adjust(it, +1);
            return;
        }
        activate(it);
    };

    if (settings.layout == 2) {
        if (rClick && hitTestPanel(g_hitClassic, mx, my)) { pop(); return; }
        const int idx = hitTestRow(g_hitClassic, mx, my);
        if (idx >= 0) {
            Frame& f = g_nav.back();
            Menu& m = get(f.menu);
            if (idx < int(m.items.size()) && runnable(m.items[size_t(idx)])) {
                if (moved && f.sel != idx) { f.sel = idx; g_snap = true; kc::sfx::play(kc::sfx::Sound::Nav, settings.uiSounds); }
                if (mClick) { f.sel = idx; kc::sfx::play(kc::sfx::Sound::Select, settings.uiSounds); favorites::toggleSelected(); return; }
                if (lClick) runRowClick(f, g_hitClassic, idx);
            }
        }
        return;
    }

    const bool inAny = hitTestPanel(g_hitLeft, mx, my) || hitTestPanel(g_hitRight, mx, my);
    if (rClick && inAny) { pop(); return; }

    if (g_nav.size() >= 2) {
        const int rIdx = hitTestRow(g_hitRight, mx, my);
        if (rIdx >= 0) {
            Frame& fR = g_nav.back();
            Menu& mR = get(fR.menu);
            if (rIdx < int(mR.items.size()) && runnable(mR.items[size_t(rIdx)])) {
                if (moved && fR.sel != rIdx) { fR.sel = rIdx; g_snap = true; kc::sfx::play(kc::sfx::Sound::Nav, settings.uiSounds); }
                if (mClick) { fR.sel = rIdx; kc::sfx::play(kc::sfx::Sound::Select, settings.uiSounds); favorites::toggleSelected(); return; }
                if (lClick) runRowClick(fR, g_hitRight, rIdx);
            }
            return;
        }
        const int lIdx = hitTestRow(g_hitLeft, mx, my);
        if (lIdx >= 0 && lClick) {
            g_nav.resize(1);
            Frame& fL = g_nav[0];
            Menu& mL = get(fL.menu);
            if (lIdx < int(mL.items.size())) {
                fL.sel = lIdx;
                clampScroll(fL, int(mL.items.size()));
                g_snap = g_snapLeft = true;
                activate(mL.items[size_t(lIdx)]);
            }
            return;
        }
    } else {
        const int lIdx = hitTestRow(g_hitLeft, mx, my);
        if (lIdx >= 0) {
            Frame& fL = g_nav[0];
            Menu& mL = get(fL.menu);
            if (lIdx < int(mL.items.size()) && runnable(mL.items[size_t(lIdx)])) {
                if (moved && fL.sel != lIdx) { fL.sel = lIdx; g_snap = g_snapLeft = true; kc::sfx::play(kc::sfx::Sound::Nav, settings.uiSounds); }
                if (mClick) { fL.sel = lIdx; kc::sfx::play(kc::sfx::Sound::Select, settings.uiSounds); favorites::toggleSelected(); return; }
                if (lClick) runRowClick(fL, g_hitLeft, lIdx);
            }
            return;
        }
        // Unified Studio live-preview click: clicking a previewed right-pane row enters that category and activates it
        if (settings.layout == 0 && lClick) {
            const int rIdx = hitTestRow(g_hitRight, mx, my);
            if (rIdx >= 0) {
                Frame& fL = g_nav[0];
                Menu& mL = get(fL.menu);
                if (fL.sel >= 0 && fL.sel < int(mL.items.size())) {
                    activate(mL.items[size_t(fL.sel)]);
                    if (g_nav.size() >= 2) {
                        Frame& fR = g_nav.back();
                        Menu& mR = get(fR.menu);
                        if (rIdx < int(mR.items.size()) && runnable(mR.items[size_t(rIdx)])) {
                            runRowClick(fR, g_hitRight, rIdx);
                        }
                    }
                }
            }
        }
    }
}

float drawHudValue(const Item& it, float right, float rowY, float rowH, float cy, bool sel) {
    (void)rowY; (void)rowH;
    const uint32_t acc = dg::Accent;
    float end = right;
    if (it.badge == Badge::NA) {
        const std::string na = i18n::tr("N/A");
        badge(na.c_str(), right, cy, th::NA);
        return right - std::max(PX(52), estW(na, th::TextSmall) + PX(18));
    }
    switch (it.type) {
    case Type::Toggle: {
        const bool on = it.b ? *it.b : false;
        const float tw = PX(36.f), tht = PY(17.f), tx = right - tw, ty = cy - tht * 0.5f;
        const uint32_t onCol = (settings.uiStyle == 3) ? acc : dg::ActiveGreen;
        roundedRect(tx, ty, tw, tht, 6.f, on ? WithA(onCol, 0x45) : dg::TrackOff);
        roundedBorder(tx, ty, tw, tht, 6.f, on ? WithA(onCol, 0xE8) : 0xFFFFFF26);
        const float kw = PX(12.f), kh = PY(11.f);
        const float kx = on ? (tx + tw - kw - PX(3.f)) : (tx + PX(3.f));
        roundedRect(kx, cy - kh * 0.5f, kw, kh, 4.f, on ? onCol : dg::KnobOff);
        end = tx - PX(10.f);
        break;
    }
    case Type::Int:
    case Type::Float: {
        const float bw = PX(112.f), bx = right - bw, t = std::clamp(fraction(it), 0.f, 1.f);
        const std::string val = valueText(it);
        const float valW = estW(val, th::TextSmall);
        const float barY = cy + PY(5.f), barH = PY(4.f);
        text(val, right, cy - PY(6.f), th::TextSmall, sel ? dg::TextSel : dg::TextDim, 2);
        roundedRect(bx, barY, bw, barH, 2.f, 0xFFFFFF1C);
        const float fillW = std::max(PX(2.f), bw * t);
        roundedRect(bx, barY, fillW, barH, 2.f, sel ? acc : WithA(acc, 0x90));
        const float thumbW = PX(6.f), thumbH = PY(10.f);
        const float thumbX = std::clamp(bx + bw * t - thumbW * 0.5f, bx, bx + bw - thumbW);
        roundedRect(thumbX, barY + barH * 0.5f - thumbH * 0.5f, thumbW, thumbH, 2.f, sel ? dg::TextSel : acc);
        end = std::min(bx, right - valW) - PX(10.f);
        break;
    }
    case Type::List: {
        const float bw = PX(130.f), bx = right - bw;
        const uint32_t chev = sel ? acc : dg::TextMuted;
        text("<", bx, cy, th::TextRow, chev, 0);
        text(">", right, cy, th::TextRow, chev, 2);
        text(fit(valueText(it), bw - PX(28.f), th::TextSmall), bx + bw * 0.5f, cy, th::TextSmall, sel ? dg::TextSel : dg::TextMain, 1);
        end = bx - PX(8.f);
        break;
    }
    case Type::Link: {
        text(">", right, cy, th::TextRow, sel ? acc : dg::TextMuted, 2);
        end = right - PX(18.f);
        std::string v = it.value ? it.value() : std::string();
        if (!v.empty()) {
            text(v, end, cy, th::TextSmall, dg::TextMuted, 2);
            end -= estW(v, th::TextSmall) + PX(8.f);
        }
        break;
    }
    case Type::Action:
    case Type::Info: {
        std::string v = it.value ? it.value() : std::string();
        if (!v.empty()) {
            v = fit(v, PX(130.f), th::TextSmall);
            text(v, right, cy, th::TextSmall, it.type == Type::Info ? dg::TextDim : dg::TextMuted, 2);
            end = right - estW(v, th::TextSmall) - PX(8.f);
        }
        break;
    }
    }
    if (it.badge == Badge::Exp) {
        const std::string exp = i18n::tr("EXP");
        badge(exp.c_str(), end, cy, th::Exp);
        end -= std::max(PX(44), estW(exp, th::TextSmall) + PX(18));
    }
    return end;
}

std::string subBreadcrumb(float maxW) {
    if (g_nav.size() <= 1) return "";
    std::vector<std::string> parts;
    for (size_t i = 1; i < g_nav.size(); ++i)
        parts.push_back(i18n::tr(get(g_nav[i].menu).title));
    auto join = [&](size_t from) {
        std::string s = from > 0 ? "... > " : "";
        for (size_t i = from; i < parts.size(); ++i) s += (i > from ? " > " : "") + parts[i];
        return s;
    };
    size_t first = 0;
    std::string s = join(first);
    while (first + 1 < parts.size() && estW(s, th::TextSmall) > maxW) s = join(++first);
    return fit(s, maxW, th::TextSmall);
}

float fitFontSize(const std::string& s, float maxW, float baseSize, float minScale = 0.78f) {
    const float w = estW(s, baseSize);
    if (w <= maxW || w <= 1e-6f) return baseSize;
    return std::max(baseSize * minScale, baseSize * (maxW / w));
}

float descBoxHeight(float w, const Item* cur) {
    std::string desc = cur ? cur->desc : i18n::tr("Nothing here yet.");
    if (cur && tagsOn() && thisVersion(cur->newIn)) desc = util::fmt(i18n::tr("New in %s.").c_str(), cur->newIn) + " " + desc;
    if (cur && cur->badge == Badge::Exp)
        desc += settings.experimental ? "  [" + i18n::tr("EXP") + "]" : "  [" + i18n::tr("EXP: locked") + "]";
    if (jobs::busy()) desc = i18n::tr("Working: ") + i18n::tr(jobs::current()) + "...  " + desc;
    const float descSize = 0.0135f, lineH = descSize * 1.35f;
    const std::vector<std::string> lines = wrap(desc, w - PX(36.f), descSize, 5);
    return PY(12.f) + lineH * float(std::max<size_t>(lines.size(), 1));
}

void drawCompactFooterAndDesc(float x, float y, float w, const Item* cur) {
    std::string desc = cur ? cur->desc : i18n::tr("Nothing here yet.");
    if (cur && tagsOn() && thisVersion(cur->newIn)) desc = util::fmt(i18n::tr("New in %s.").c_str(), cur->newIn) + " " + desc;
    if (cur && cur->badge == Badge::Exp)
        desc += settings.experimental ? "  [" + i18n::tr("EXP") + "]" : "  [" + i18n::tr("EXP: locked") + "]";
    if (jobs::busy()) desc = i18n::tr("Working: ") + i18n::tr(jobs::current()) + "...  " + desc;

    const float boxX = x + PX(10.f);
    const float boxW = w - PX(20.f);
    const float descSize = 0.0135f;
    const float lineH = descSize * 1.35f;
    const std::vector<std::string> lines = wrap(desc, boxW - PX(16.f), descSize, 5);
    const float boxH = PY(12.f) + lineH * float(std::max<size_t>(lines.size(), 1));

    y += PY(6.f);
    roundedRect(boxX, y, boxW, boxH, 6.f, dg::BgDesc);
    roundedBorder(boxX, y, boxW, boxH, 6.f, dg::DescBorder);
    if (settings.uiStyle != 3) {
        roundedRect(boxX + PX(2.f), y + PY(5.f), PX(2.5f), std::max(PY(8.f), boxH - PY(10.f)), 1.5f, WithA(dg::Accent, 0xC0));
    }
    for (size_t i = 0; i < lines.size(); ++i)
        text(lines[i], boxX + PX(10.f), y + PY(6.f) + lineH * (float(i) + 0.5f), descSize, dg::TextDim, 0);
    y += boxH + PY(6.f);

    if (settings.showHints) {
        const float fh = PY(26.f);
        const char* hint = g_usingPad
            ? "[D-Pad] Gezin  \xE2\x80\xA2  [\xE2\x86\x90\xE2\x86\x92] Ayarla  \xE2\x80\xA2  [A] Se\xC3\xA7  \xE2\x80\xA2  [B] Geri"
            : "[Sol T\xC4\xB1k] Se\xC3\xA7  \xE2\x80\xA2  [Sa\xC4\x9F T\xC4\xB1k] Geri  \xE2\x80\xA2  [Orta T\xC4\xB1k] Favori  \xE2\x80\xA2  \xE2\x86\x91\xE2\x86\x93\xE2\x86\x90\xE2\x86\x92";
        const float maxFW = w - PX(20.f);
        const float fSize = fitFontSize(hint, maxFW, 0.0120f, 0.72f);
        text(fit(hint, maxFW, fSize), x + w * 0.5f, y + fh * 0.5f, fSize, dg::TextMuted, 1);
    }
}

void drawLiveSearchBox(float x, float y, float w, float h) {
    roundedRect(x, y, w, h, 5.f, 0x101827F0);
    roundedBorder(x, y, w, h, 5.f, dg::Accent);
    const std::string val = g_text.value;
    const size_t caretPos = std::min(g_text.caret, val.size());
    const std::string shown = val.empty() ? i18n::tr("Type to search...") : val;
    const uint32_t tc = val.empty() ? dg::TextMuted : dg::TextSel;
    text(fit(shown, w - PX(16.f), th::TextSmall), x + PX(8.f), y + h * 0.5f, th::TextSmall, tc, 0);
    if (g_text.all && !val.empty()) {
        const float selW = std::min(w - PX(16.f), estW(val, th::TextSmall) + PX(4.f));
        rect(x + PX(6.f), y + PY(4.f), selW, h - PY(8.f), WithA(dg::Accent, 0x35));
    }
    if (std::fmod(util::now(), 1.0) < 0.55) {
        const std::string before = val.substr(0, caretPos);
        const float cx = std::min(x + w - PX(8.f), x + PX(8.f) + estW(before, th::TextSmall));
        rect(cx, y + PY(5.f), PX(1.5f), h - PY(10.f), dg::Accent);
    }
}

void drawModalTextBox(float panelX, float panelW, float yTop) {
    const float bw = panelW - PX(24.f), bh = PY(84.f), bx = panelX + PX(12.f), by = yTop + PY(56.f);
    roundedRect(bx, by, bw, bh, 6.f, 0x080C12FA);
    roundedBorder(bx, by, bw, bh, 6.f, dg::Accent);
    text(fit(g_text.prompt, bw - PX(24.f), th::TextSmall), bx + PX(12.f), by + PY(18.f), th::TextSmall, dg::TextDim, 0);
    const float inX = bx + PX(12.f), inY = by + PY(32.f), inW = bw - PX(24.f), inH = PY(28.f);
    rect(inX, inY, inW, inH, 0x1E293BFF);
    const std::string val = g_text.value;
    const size_t caretPos = std::min(g_text.caret, val.size());
    const float textX = inX + PX(8.f), maxTextW = inW - PX(16.f);
    if (g_text.all && !val.empty()) {
        const float selW = std::min(maxTextW, estW(val, th::TextRow) + PX(4.f));
        rect(textX - PX(2.f), inY + PY(4.f), selW, inH - PY(8.f), WithA(dg::Accent, 0x40));
    }
    text(fit(val, maxTextW, th::TextRow), textX, inY + inH * 0.5f, th::TextRow, dg::TextSel, 0);
    if (std::fmod(util::now(), 1.0) < 0.55) {
        const std::string before = val.substr(0, caretPos);
        const float cx = std::min(inX + inW - PX(8.f), textX + estW(before, th::TextRow));
        rect(cx, inY + PY(5.f), PX(1.5f), inH - PY(10.f), dg::Accent);
    }
    text(i18n::tr("Type, Enter to save, Esc to cancel"), bx + bw - PX(12.f), by + PY(74.f), th::TextFooter, dg::TextMuted, 2);
}

void drawClassicMenu() {
    if (g_nav.empty()) return;
    const float ease = 1.f - (1.f - g_fade) * (1.f - g_fade);
    g_alpha = ease;

    const float yTop = settings.y;
    const float w = PX(420.f);
    const float x = (settings.menuSide == 1)
        ? (1.f - settings.x - w + (1.f - ease) * 0.015f)
        : (settings.x - (1.f - ease) * 0.015f);
    const float padX = PX(12.f);
    const float rowH = PY(32.f);

    Frame& f = g_nav.back();
    Menu& m = get(f.menu);
    const bool inSub = (g_nav.size() >= 2);
    const int n = int(m.items.size());
    const int maxVis = th::MaxVisible;
    const int vis = std::min(n, maxVis);
    clampScroll(f, n);

    const bool liveSearch = g_text.active && g_text.live && inSub;
    const Item* cur = (n > 0 && f.sel >= 0 && f.sel < n) ? &m.items[size_t(f.sel)] : nullptr;
    const float headerH = PY(42.f), statusH = PY(24.f), subH = PY(24.f), searchH = liveSearch ? PY(32.f) : 0.f;
    const float listH = float(std::max(vis, 1)) * rowH;
    const float descTotalH = PY(12.f) + descBoxHeight(w, cur) + (settings.showHints ? PY(26.f) : 0.f);
    const float totalH = headerH + statusH + subH + searchH + listH + descTotalH;

    roundedRect(x, yTop, w, totalH, 8.f, dg::BgPanel);
    if (settings.uiStyle != 3) {
        roundedRect(x + PX(1.f), yTop + PY(1.f), w - PX(2.f), headerH + statusH, 7.f, dg::BgHeader);
        rect(x + PX(16.f), yTop + PY(1.f), std::max(0.f, w - PX(32.f)), PY(2.f), dg::Accent);
        rect(x + PX(10.f), yTop + headerH + statusH + subH - PY(1.f), w - PX(20.f), PY(1.f), dg::Divider);
    }

    float y = yTop;
    drawHudHeader(x, y, w, headerH, padX);
    y += headerH;
    drawLiveStatusStrip(x, y, w, statusH, padX);
    y += statusH;

    const std::string baseTitle = inSub ? upperHud(i18n::tr(m.title)) : upperHud(i18n::tr("MAIN MENU"));
    std::string subStr = util::fmt("%s [%d/%d]", baseTitle.c_str(), n > 0 ? f.sel + 1 : 0, n);
    if (!m.filter.empty()) subStr += " [" + m.filter + "]";
    text(fit(subStr, w - padX * 2.f, th::TextSmall), x + padX, y + subH * 0.5f, th::TextSmall, dg::TextDim, 0);
    y += subH;

    if (liveSearch) {
        drawLiveSearchBox(x + PX(10.f), y + PY(2.f), w - PX(20.f), PY(26.f));
        y += searchH;
    }

    g_hitClassic = {true, x, yTop, w, totalH, y, rowH, vis, f.top, n};
    g_hitLeft.valid = g_hitRight.valid = false;
    if (n == 0) {
        text(i18n::tr(m.filter.empty() ? "(empty)" : "(no matches)"), x + w * 0.5f, y + rowH * 0.5f, th::TextRow, dg::TextMuted, 1);
    } else {
        const float hlC = std::clamp(g_hl, 0.f, float(std::max(0, vis - 1)));
        const float hy = y + hlC * rowH + PY(1.5f);
        drawSelectionCapsule(x + PX(8.f), hy, w - PX(16.f), rowH - PY(3.f), dg::Accent);

        const bool scroll = n > maxVis;
        const float right = x + w - padX - (scroll ? PX(8.f) : 0.f);
        for (int i = 0; i < vis; ++i) {
            const int idx = f.top + i;
            if (idx < 0 || idx >= n) break;
            const Item& it = m.items[size_t(idx)];
            const bool sel = (idx == f.sel);
            const float rowY = y + float(i) * rowH;
            const float cy = rowY + rowH * 0.5f;
            float lx = x + padX + PX(4.f);
            float end = right;
            if (!inSub) {
                int icon = catIconTex(it.key, sel);
                if (icon >= 0) {
                    const float iw = PX(16.f), ih = PY(16.f);
                    drawImage(icon, lx, cy - ih * 0.5f, iw, ih, g_alpha);
                    lx += iw + PX(8.f);
                }
            } else {
                end = drawHudValue(it, right, rowY, rowH, cy, sel);
            }
            uint32_t col = it.badge == Badge::NA ? dg::TextMuted : sel ? dg::TextSel : dg::TextMain;
            if (it.type == Type::Info && !sel) col = dg::TextDim;
            const bool linkTarget = it.type == Type::Link && it.target >= 0 && it.target < int(g_menus.size());
            const bool pill = inSub && (rowIsNew(f.menu, it) || (linkTarget && pageIsNew(it.target)));
            const bool dot = !pill && linkTarget && tagsOn() && (pageIsNew(it.target) || pageHasNewInside(it.target));
            const std::string newTxt = pill ? i18n::tr("NEW") : std::string();
            const float tagW = pill ? estW(newTxt, th::TextSmall) + PX(16.f) : dot ? PX(11.f) : 0.f;
            const float rowSz = fitFontSize(it.label, std::max(PX(40.f), end - lx - tagW), 0.0160f, 0.84f);
            const std::string shown = fit(it.label, end - lx - tagW, rowSz);
            text(shown, lx, cy, rowSz, col, 0);
            const float after = lx + estW(shown, rowSz) + PX(6.f);
            if (pill) badge(newTxt.c_str(), after + estW(newTxt, th::TextSmall) + PX(10.f), cy, dg::Accent, sel ? dg::TextSel : 0);
            else if (dot) rect(after, cy - PY(2.5f), PX(5.f), PY(5.f), dg::Accent);
        }
        if (scroll) {
            const float tx = x + w - PX(6.f), ty = y + PY(4.f), tH = listH - PY(8.f);
            const float thumbH = std::max(PY(16.f), tH * float(vis) / float(n));
            const float thumbY = ty + (tH - thumbH) * float(f.top) / float(std::max(1, n - vis));
            rect(tx, ty, PX(2.f), tH, 0xFFFFFF18);
            rect(tx, thumbY, PX(2.f), thumbH, dg::Accent);
        }
    }
    y += listH;

    drawCompactFooterAndDesc(x, y, w, cur);
    roundedBorder(x, yTop, w, totalH, 8.f, dg::Border);

    if (inSub && !(g_text.active && !g_text.live)) drawCard(m, f, x, w, yTop);

    if (g_text.active && !g_text.live) {
        drawModalTextBox(x, w, yTop);
    }
    g_alpha = 1.f;
}

// =========================================================================================
// UNIFIED STUDIO LAYOUT (100% original KastCity MIT grouped-card Settings-style window)
// =========================================================================================
uint32_t studioCatColor(const std::string& key) {
    if (key == "Favorites") return 0xF59E0BFF;          // Warm Amber
    if (key == "Search All") return 0x818CF8FF;         // Soft Indigo
    if (key == "Player") return 0x7C6FF7FF;             // Royal Violet
    if (key == "Vehicle") return 0x10B981FF;            // Emerald
    if (key == "Weapons") return 0xF97316FF;            // Coral Orange
    if (key == "World") return 0xF59E0BFF;              // Golden Amber
    if (key == "Teleport") return 0x0EA5E9FF;           // Sky Blue
    if (key == "Spawner") return 0x06B6D4FF;            // Cyan Teal
    if (key == "NPC Inspector") return 0xC084FCFF;      // Orchid
    if (key == "Mission") return 0x3B82F6FF;            // Cobalt Blue
    if (key == "Visuals") return 0xF43F5EFF;            // Rose Pink
    if (key == "Creator & Freecam") return 0xEC4899FF;  // Magenta
    if (key == "Spooner") return 0xEAB308FF;            // Gold
    if (key == "Sandbox Toys" || key == "Sandbox") return 0x14B8A6FF; // Teal
    if (key == "Performans" || key == "Performance") return 0x22C55EFF; // Lime Green
    if (key == "Settings") return 0x64748BFF;           // Slate
    if (key == "Addons") return 0xA855F7FF;             // Purple
    if (key.find("Phone") != std::string::npos || key.find("Telefon") != std::string::npos) return 0x38BDF8FF;
    return dg::Accent;
}

void drawStudioBadge(float x, float y, float szPx, float rPx, const std::string& key, const std::string& label, bool active) {
    const float bw = PX(szPx), bh = PY(szPx);
    const uint32_t bgCol = studioCatColor(key);
    roundedRect(x, y, bw, bh, rPx, active ? bgCol : WithA(bgCol, 0xE0));
    // Subtle top sheen
    roundedRect(x + PX(1.f), y + PY(1.f), bw - PX(2.f), bh * 0.42f, std::max(1.f, rPx - 1.f), 0xFFFFFF18);
    int icon = catIconWhiteTex(key);
    if (icon >= 0) {
        const float pad = szPx * 0.20f;
        const float iw = PX(szPx - pad * 2.f), ih = PY(szPx - pad * 2.f);
        drawImage(icon, x + (bw - iw) * 0.5f, y + (bh - ih) * 0.5f, iw, ih, g_alpha);
    } else if (!label.empty()) {
        std::string init(1, char(std::toupper(static_cast<unsigned char>(label[0]))));
        text(init, x + bw * 0.5f, y + bh * 0.5f, szPx >= 28.f ? 0.017f : 0.0125f, 0xFFFFFFFF, 1);
    }
}

int studioGroupKind(const Item& it) {
    if (it.type == Type::Link) return 0;
    if (it.type == Type::Toggle || it.type == Type::Int || it.type == Type::Float || it.type == Type::List) return 1;
    return 2;
}

float drawStudioValue(const Item& it, float right, float cy, bool sel) {
    const uint32_t acc = dg::Accent;
    float end = right;
    if (it.badge == Badge::NA) {
        const std::string na = i18n::tr("N/A");
        badge(na.c_str(), right, cy, th::NA);
        return right - std::max(PX(50.f), estW(na, th::TextSmall) + PX(16.f));
    }
    switch (it.type) {
    case Type::Toggle: {
        const bool on = it.b ? *it.b : false;
        const float tw = PX(38.f), tht = PY(20.f);
        const float tx = right - tw, ty = cy - tht * 0.5f;
        const uint32_t onCol = (settings.uiStyle == 3) ? acc : dg::ActiveGreen;
        roundedRect(tx, ty, tw, tht, 10.f, on ? onCol : 0x2D3345FF);
        roundedBorder(tx, ty, tw, tht, 10.f, on ? WithA(onCol, 0xFF) : 0xFFFFFF18);
        const float kr = 7.f;
        const float kcx = on ? (tx + tw - PX(kr + 3.f)) : (tx + PX(kr + 3.f));
        drawCircle(kcx, cy, kr, 0xFFFFFFFF);
        end = tx - PX(10.f);
        break;
    }
    case Type::Int:
    case Type::Float: {
        const float bw = PX(106.f), bx = right - bw, t = std::clamp(fraction(it), 0.f, 1.f);
        const std::string val = valueText(it);
        const float valW = estW(val, th::TextSmall);
        const float barY = cy + PY(5.f), barH = PY(4.f);
        text(val, right, cy - PY(6.f), th::TextSmall, sel ? dg::TextSel : dg::TextDim, 2);
        roundedRect(bx, barY, bw, barH, 2.f, 0xFFFFFF20);
        const float fillW = std::max(PX(3.f), bw * t);
        roundedRect(bx, barY, fillW, barH, 2.f, sel ? acc : WithA(acc, 0xB8));
        const float kd = 10.f;
        const float thumbX = std::clamp(bx + bw * t - PX(kd * 0.5f), bx, bx + bw - PX(kd));
        roundedRect(thumbX, barY + barH * 0.5f - PY(kd * 0.5f), PX(kd), PY(kd), 5.f, 0xFFFFFFFF);
        end = std::min(bx, right - valW) - PX(10.f);
        break;
    }
    case Type::List: {
        const float bw = PX(132.f), bx = right - bw;
        const uint32_t chev = sel ? acc : dg::TextMuted;
        text("<", bx, cy, th::TextRow, chev, 0);
        text(">", right, cy, th::TextRow, chev, 2);
        text(fit(valueText(it), bw - PX(26.f), th::TextSmall), bx + bw * 0.5f, cy, th::TextSmall, sel ? dg::TextSel : dg::TextMain, 1);
        end = bx - PX(8.f);
        break;
    }
    case Type::Link: {
        text(">", right, cy, 0.0155f, sel ? dg::TextSel : dg::TextMuted, 2);
        end = right - PX(16.f);
        std::string v = it.value ? it.value() : std::string();
        if (v.empty() && it.target >= 0 && it.target < int(g_menus.size()) && !g_menus[size_t(it.target)].items.empty()) {
            v = util::fmt("%zu", g_menus[size_t(it.target)].items.size());
        }
        if (!v.empty()) {
            text(v, end, cy, th::TextSmall, dg::TextMuted, 2);
            end -= estW(v, th::TextSmall) + PX(8.f);
        }
        break;
    }
    case Type::Action:
    case Type::Info: {
        std::string v = it.value ? it.value() : std::string();
        if (!v.empty()) {
            v = fit(v, PX(134.f), th::TextSmall);
            text(v, right, cy, th::TextSmall, it.type == Type::Info ? dg::TextDim : dg::TextMuted, 2);
            end = right - estW(v, th::TextSmall) - PX(8.f);
        }
        break;
    }
    }
    if (it.badge == Badge::Exp) {
        const std::string exp = i18n::tr("EXP");
        badge(exp.c_str(), end, cy, th::Exp);
        end -= std::max(PX(42.f), estW(exp, th::TextSmall) + PX(16.f));
    }
    return end;
}

float drawKeycapPill(float x, float cy, const char* keyTxt, const char* actTxt) {
    const float sz = 0.0112f;
    const float kw = estW(keyTxt, sz) + PX(12.f);
    const float kh = PY(17.f);
    roundedRect(x, cy - kh * 0.5f, kw, kh, 4.f, 0xFFFFFF18);
    roundedBorder(x, cy - kh * 0.5f, kw, kh, 4.f, 0xFFFFFF26);
    text(keyTxt, x + kw * 0.5f, cy, sz, dg::TextMain, 1);
    float nx = x + kw + PX(5.f);
    text(actTxt, nx, cy, sz, dg::TextMuted, 0);
    return nx + estW(actTxt, sz) + PX(14.f);
}

void drawUnifiedStudio() {
    if (g_nav.empty()) return;
    const float ease = 1.f - (1.f - g_fade) * (1.f - g_fade);
    g_alpha = ease;

    const float yTop = settings.y;
    const float wLeft = PX(228.f);
    const float wRight = PX(432.f);
    const float wWin = wLeft + wRight;
    const float xWin = (settings.menuSide == 1)
        ? (1.f - settings.x - wWin + (1.f - ease) * 0.014f)
        : (settings.x - (1.f - ease) * 0.014f);
    const float xRight = xWin + wLeft;

    const bool rightActive = (g_nav.size() >= 2);
    Frame& fLeft = g_nav[0];
    Menu& mLeft = get(fLeft.menu);
    const int nLeft = int(mLeft.items.size());
    const int maxVisLeft = th::MaxVisible;
    const int visLeft = std::min(nLeft, maxVisLeft);
    clampScroll(fLeft, nLeft);
    const Item* curL = (nLeft > 0 && fLeft.sel >= 0 && fLeft.sel < nLeft) ? &mLeft.items[size_t(fLeft.sel)] : nullptr;

    // Determine right pane menu (active submenu OR live preview of highlighted left category)
    int rightMenuId = -1;
    bool isPreview = false;
    if (rightActive) {
        rightMenuId = g_nav.back().menu;
    } else if (curL && curL->type == Type::Link && curL->target >= 0 && curL->target < int(g_menus.size())) {
        rightMenuId = curL->target;
        isPreview = true;
        static int s_lastPreviewId = -1;
        if (s_lastPreviewId != rightMenuId) {
            s_lastPreviewId = rightMenuId;
            if (g_menus[size_t(rightMenuId)].items.empty() && g_menus[size_t(rightMenuId)].rebuild) {
                runRebuild(rightMenuId);
            }
        }
    }

    Menu* mRight = (rightMenuId >= 0 && rightMenuId < int(g_menus.size())) ? &get(rightMenuId) : nullptr;
    const int nRight = mRight ? int(mRight->items.size()) : 0;
    const bool liveSearch = rightActive && g_text.active && g_text.live;
    const float rowHL = PY(31.f);
    const float rowHR = PY(32.f);
    const float cardGap = PY(8.f);

    int rSel = -1;
    if (rightActive && mRight && nRight > 0) {
        g_nav.back().sel = std::clamp(g_nav.back().sel, 0, nRight - 1);
        rSel = g_nav.back().sel;
    }

    // Bottom info card height (computed first so right-pane row count fits inside fixed totalH)
    const Item* infoItem = (rightActive && mRight && rSel >= 0 && rSel < nRight) ? &mRight->items[size_t(rSel)] : curL;
    std::string infoTitle = infoItem ? infoItem->label : (mRight ? i18n::tr(mRight->title) : std::string("KastCity"));
    std::string infoSub;
    if (!rightActive && mRight && nRight > 0) infoSub = util::fmt("%d se\xC3\xA7" "enek", nRight);
    else if (rightActive && nRight > 0) infoSub = util::fmt("%d / %d", rSel + 1, nRight);

    std::string infoDesc = infoItem ? infoItem->desc : i18n::tr("Nothing here yet.");
    if (infoItem && tagsOn() && thisVersion(infoItem->newIn))
        infoDesc = util::fmt(i18n::tr("New in %s.").c_str(), infoItem->newIn) + " " + infoDesc;
    if (infoItem && infoItem->badge == Badge::Exp)
        infoDesc += settings.experimental ? "  [" + i18n::tr("EXP") + "]" : "  [" + i18n::tr("EXP: locked") + "]";
    if (jobs::busy()) infoDesc = i18n::tr("Working: ") + i18n::tr(jobs::current()) + "...  " + infoDesc;

    const float descSz = 0.0128f, descLineH = descSz * 1.35f;
    const float infoCardW = wRight - PX(28.f);
    const std::vector<std::string> descLines = wrap(infoDesc, infoCardW - PX(24.f), descSz, 3);
    const float infoCardH = PY(44.f) + descLineH * float(std::max<size_t>(descLines.size(), 1)) + PY(8.f);

    // Lock unified window height to the left sidebar height so switching categories never jumps the window
    const float leftHeaderH = PY(50.f);
    const float leftNeedH = leftHeaderH + float(std::max(visLeft, 1)) * rowHL + PY(14.f);
    const float rightHeaderH = PY(50.f);
    const float searchH = liveSearch ? PY(34.f) : 0.f;
    const float hintsH = settings.showHints ? PY(28.f) : PY(8.f);
    const float totalH = leftNeedH;
    const float availRightH = std::max(rowHR, totalH - rightHeaderH - searchH - PY(10.f) - PY(12.f) - infoCardH - hintsH - PY(6.f));

    // Dynamically compute how many right-pane rows (including cardGap transitions) fit in availRightH
    auto fitRightCount = [&](int startIdx) -> int {
        if (!mRight || nRight <= 0 || startIdx >= nRight) return 0;
        float used = 0.f;
        int cnt = 0;
        int prevKind = -1;
        while (startIdx + cnt < nRight && cnt < th::MaxVisible) {
            const int kind = studioGroupKind(mRight->items[size_t(startIdx + cnt)]);
            const float add = rowHR + ((cnt > 0 && kind != prevKind) ? cardGap : 0.f);
            if (cnt > 0 && used + add > availRightH + 0.0005f) break;
            used += add;
            prevKind = kind;
            ++cnt;
        }
        return std::max(1, cnt);
    };

    int rTop = 0;
    if (rightActive && mRight && nRight > 0) {
        rTop = std::clamp(g_nav.back().top, 0, nRight - 1);
        if (rSel < rTop) rTop = rSel;
        while (rTop < rSel && rTop + fitRightCount(rTop) <= rSel) ++rTop;
        while (rTop > 0 && (rTop - 1) + fitRightCount(rTop - 1) >= nRight) --rTop;
        g_nav.back().top = rTop;
    }
    const int visRight = (mRight && nRight > 0) ? fitRightCount(rTop) : 0;

    // Precompute grouped card layout for visible right-pane rows
    struct CardSpan { int start; int count; float y; float h; };
    std::vector<CardSpan> cards;
    std::vector<float> rightRowYs;
    float rightCardsH = rowHR;
    if (mRight && visRight > 0) {
        float curY = 0.f;
        int i = 0;
        while (i < visRight) {
            const int idx0 = rTop + i;
            if (idx0 < 0 || idx0 >= nRight) break;
            const int kind = studioGroupKind(mRight->items[size_t(idx0)]);
            int j = i + 1;
            while (j < visRight && (rTop + j) < nRight && studioGroupKind(mRight->items[size_t(rTop + j)]) == kind) ++j;
            const int cnt = j - i;
            const float ch = float(cnt) * rowHR;
            cards.push_back({i, cnt, curY, ch});
            for (int k = 0; k < cnt; ++k) rightRowYs.push_back(curY + float(k) * rowHR);
            curY += ch;
            if (j < visRight) curY += cardGap;
            i = j;
        }
        rightCardsH = std::max(rowHR, curY);
    }

    // -----------------------------------------------------------------------------------------
    // 1. UNIFIED OUTER WINDOW SHELL
    // -----------------------------------------------------------------------------------------
    // Seamless split shell: left sidebar rounds only left corners, right pane rounds only right corners (zero alpha overlap!)
    roundedRectCorners(xWin, yTop, wLeft, totalH, 12.f, 0.f, 0.f, 12.f, dg::BgSidebar);
    roundedRectCorners(xRight, yTop, wRight, totalH, 0.f, 12.f, 12.f, 0.f, dg::BgPanel);
    // Crisp 1px vertical hairline divider
    rect(xRight, yTop + PY(1.f), PX(1.f), totalH - PY(2.f), 0xFFFFFF14);

    // -----------------------------------------------------------------------------------------
    // 2. LEFT SIDEBAR (KastCity Logo + Colorful Rounded-Square Icon Badges)
    // -----------------------------------------------------------------------------------------
    const float padL = PX(12.f);
    {
        const float hcy = yTop + leftHeaderH * 0.5f;
        // Brand "K" rounded-square emblem
        const float emSz = 26.f;
        roundedRect(xWin + padL, hcy - PY(emSz * 0.5f), PX(emSz), PY(emSz), 7.f, dg::Accent);
        roundedRect(xWin + padL + PX(1.f), hcy - PY(emSz * 0.5f) + PY(1.f), PX(emSz - 2.f), PY(emSz * 0.42f), 6.f, 0xFFFFFF24);
        text("K", xWin + padL + PX(emSz * 0.5f), hcy, 0.0175f, 0xFFFFFFFF, 1);
        text("KASTCITY", xWin + padL + PX(emSz + 9.f), hcy - PY(2.f), 0.0205f, dg::TextSel, 0);
        text("v" KASTCITY_VERSION_STRING, xWin + wLeft - padL, hcy, 0.0110f, dg::TextMuted, 2);
        rect(xWin + padL, yTop + leftHeaderH - PY(1.f), wLeft - padL * 2.f, PY(1.f), 0xFFFFFF12);
    }

    const float listYL = yTop + leftHeaderH + PY(6.f);
    g_hitClassic.valid = false;
    g_hitLeft = {true, xWin, yTop, wLeft, totalH, listYL, rowHL, visLeft, fLeft.top, nLeft, {}};

    if (nLeft == 0) {
        text(i18n::tr("(empty)"), xWin + wLeft * 0.5f, listYL + rowHL * 0.5f, th::TextRow, dg::TextMuted, 1);
    } else {
        const float hlLC = std::clamp(g_hlLeft, 0.f, float(std::max(0, visLeft - 1)));
        const float hy = listYL + hlLC * rowHL + PY(1.5f);
        const float pillX = xWin + PX(8.f), pillW = wLeft - PX(16.f), pillH = rowHL - PY(3.f);
        roundedRect(pillX, hy, pillW, pillH, 8.f, rightActive ? WithA(dg::Accent, 0x1E) : WithA(dg::Accent, 0x34));
        roundedRect(pillX + PX(2.f), hy + PY(6.f), PX(3.f), std::max(PY(6.f), pillH - PY(12.f)), 1.5f, rightActive ? WithA(dg::Accent, 0x80) : dg::Accent);

        const float rightL = xWin + wLeft - PX(12.f) - (nLeft > maxVisLeft ? PX(5.f) : 0.f);
        for (int i = 0; i < visLeft; ++i) {
            const int idx = fLeft.top + i;
            if (idx < 0 || idx >= nLeft) break;
            const Item& it = mLeft.items[size_t(idx)];
            const bool sel = (idx == fLeft.sel);
            const float rowY = listYL + float(i) * rowHL;
            const float cy = rowY + rowHL * 0.5f;
            const float bx = xWin + PX(16.f);
            drawStudioBadge(bx, cy - PY(11.f), 22.f, 6.f, it.key, it.label, sel);
            const float tx = bx + PX(30.f);
            float end = rightL;
            const bool linkTarget = it.type == Type::Link && it.target >= 0 && it.target < int(g_menus.size());
            const bool dot = linkTarget && tagsOn() && (pageIsNew(it.target) || pageHasNewInside(it.target));
            const float tagW = dot ? PX(9.f) : 0.f;
            const float rowSz = fitFontSize(it.label, std::max(PX(40.f), end - tx - tagW), 0.0150f, 0.84f);
            const std::string shown = fit(it.label, end - tx - tagW, rowSz);
            text(shown, tx, cy, rowSz, sel ? dg::TextSel : dg::TextMain, 0);
            if (dot) roundedRect(tx + estW(shown, rowSz) + PX(5.f), cy - PY(2.5f), PX(5.f), PY(5.f), 2.5f, dg::Accent);
        }
        if (nLeft > maxVisLeft) {
            const float sx = xWin + wLeft - PX(5.f), sy = listYL + PY(4.f), sH = float(visLeft) * rowHL - PY(8.f);
            const float thumbH = std::max(PY(18.f), sH * float(visLeft) / float(nLeft));
            const float thumbY = sy + (sH - thumbH) * float(fLeft.top) / float(std::max(1, nLeft - visLeft));
            roundedRect(sx, sy, PX(2.5f), sH, 1.2f, 0xFFFFFF12);
            roundedRect(sx, thumbY, PX(2.5f), thumbH, 1.2f, WithA(dg::Accent, 0xB8));
        }
    }

    // -----------------------------------------------------------------------------------------
    // 3. RIGHT CONTENT PANE (Large Title + Grouped Cards + Bottom Summary Card + Keycap Hints)
    // -----------------------------------------------------------------------------------------
    const float padR = PX(14.f);
    {
        const float hcy = yTop + rightHeaderH * 0.5f;
        std::string titleStr = mRight ? i18n::tr(mRight->title) : (curL ? curL->label : std::string("KastCity"));
        if (g_nav.size() > 2) titleStr = subBreadcrumb(wRight - padR * 2.f - PX(135.f));
        if (mRight && !mRight->filter.empty()) titleStr += " [" + mRight->filter + "]";
        const float titleSz = (g_nav.size() > 2) ? 0.0145f : 0.0225f;
        text(fit(titleStr, wRight - padR * 2.f - PX(132.f), titleSz), xRight + padR, hcy, titleSz, dg::TextSel, 0);

        // Compact live telemetry pill on top-right
        const int hpPct = std::clamp((g_hudTel.health * 100) / std::max(1, g_hudTel.maxHealth), 0, 100);
        std::string telTxt = g_hudTel.inVehicle
            ? util::fmt("HP %d%% \xE2\x80\xA2 %d KM/H", hpPct, g_hudTel.speedKmh)
            : util::fmt("HP %d%% \xE2\x80\xA2 %02d:%02d", hpPct, g_hudTel.clockHour, g_hudTel.clockMinute);
        const float telSz = 0.0110f;
        const float telW = estW(telTxt, telSz) + PX(16.f);
        const float telH = PY(20.f);
        const float telX = xRight + wRight - padR - telW;
        roundedRect(telX, hcy - telH * 0.5f, telW, telH, 6.f, 0xFFFFFF0E);
        roundedBorder(telX, hcy - telH * 0.5f, telW, telH, 6.f, 0xFFFFFF18);
        text(telTxt, telX + telW * 0.5f, hcy, telSz, dg::TextDim, 1);

        rect(xRight + padR, yTop + rightHeaderH - PY(1.f), wRight - padR * 2.f, PY(1.f), 0xFFFFFF12);
    }

    float yR = yTop + rightHeaderH + PY(10.f);
    if (liveSearch) {
        drawLiveSearchBox(xRight + padR, yR, wRight - padR * 2.f, PY(28.f));
        yR += searchH;
    }

    const bool scrollR = (mRight && nRight > visRight);
    const float cardX = xRight + padR;
    const float cardW = wRight - padR * 2.f - (scrollR ? PX(8.f) : 0.f);

    std::vector<float> absRowYs;
    absRowYs.reserve(rightRowYs.size());
    for (float ry : rightRowYs) absRowYs.push_back(yR + ry);
    g_hitRight = {mRight != nullptr, cardX, yTop, wRight - padR, totalH, yR, rowHR, visRight, rTop, nRight, std::move(absRowYs)};

    if (!mRight && curL && curL->type == Type::Action) {
        // Direct action selected in left sidebar (e.g. 2D Telefon): draw a sleek action card instead of "(boş)"
        const std::vector<std::string> actDesc = wrap(curL->desc, cardW - PX(28.f), 0.0138f, 4);
        const float actLineH = 0.0138f * 1.40f;
        const float actH = PY(74.f) + actLineH * float(std::max<size_t>(actDesc.size(), 1)) + PY(18.f);
        roundedRect(cardX, yR, cardW, actH, 10.f, dg::BgCard);
        roundedBorder(cardX, yR, cardW, actH, 10.f, dg::CardBorder);
        drawStudioBadge(cardX + PX(14.f), yR + PY(14.f), 36.f, 9.f, curL->key, curL->label, true);
        const float ax = cardX + PX(62.f);
        text(fit(curL->label, cardW - PX(76.f), 0.0175f), ax, yR + PY(24.f), 0.0175f, dg::TextSel, 0);
        const std::string promptTxt = g_usingPad ? "A\xC3\xA7mak i\xC3\xA7in A'ya bas\xC4\xB1n" : "A\xC3\xA7mak i\xC3\xA7in Enter'a bas\xC4\xB1n";
        const float pillSz = 0.0120f;
        const float pillW = estW(promptTxt, pillSz) + PX(16.f);
        const float pillH = PY(20.f);
        roundedRect(ax, yR + PY(37.f), pillW, pillH, 6.f, WithA(dg::Accent, 0x2A));
        roundedBorder(ax, yR + PY(37.f), pillW, pillH, 6.f, WithA(dg::Accent, 0x70));
        text(promptTxt, ax + pillW * 0.5f, yR + PY(37.f) + pillH * 0.5f, pillSz, dg::TextSel, 1);
        rect(cardX + PX(14.f), yR + PY(66.f), cardW - PX(28.f), PY(1.f), dg::RowDiv);
        for (size_t i = 0; i < actDesc.size(); ++i) {
            text(actDesc[i], cardX + PX(14.f), yR + PY(76.f) + actLineH * (float(i) + 0.5f), 0.0138f, dg::TextDim, 0);
        }
    } else if (!mRight || nRight == 0) {
        roundedRect(cardX, yR, cardW, rowHR * 1.4f, 10.f, dg::BgCard);
        roundedBorder(cardX, yR, cardW, rowHR * 1.4f, 10.f, dg::CardBorder);
        const std::string emptyMsg = (mRight && !mRight->filter.empty()) ? i18n::tr("(no matches)") : i18n::tr("(empty)");
        text(emptyMsg, cardX + cardW * 0.5f, yR + rowHR * 0.7f, th::TextRow, dg::TextMuted, 1);
    } else {
        const float prevAlpha = g_alpha;
        if (isPreview) g_alpha = ease * 0.90f;

        // Draw each grouped rounded card background & row hairlines
        for (const CardSpan& cs : cards) {
            const float cy0 = yR + cs.y;
            roundedRect(cardX, cy0, cardW, cs.h, 10.f, dg::BgCard);
            roundedBorder(cardX, cy0, cardW, cs.h, 10.f, dg::CardBorder);
            for (int k = 1; k < cs.count; ++k) {
                rect(cardX + PX(14.f), cy0 + float(k) * rowHR, cardW - PX(28.f), PY(1.f), dg::RowDiv);
            }
        }

        // Active row highlight inside its card (when right pane has focus)
        if (rightActive && rSel >= rTop && rSel < rTop + visRight) {
            const int visIdx = rSel - rTop;
            if (visIdx >= 0 && visIdx < int(rightRowYs.size())) {
                const float hy = yR + rightRowYs[size_t(visIdx)] + PY(2.f);
                roundedRect(cardX + PX(4.f), hy, cardW - PX(8.f), rowHR - PY(4.f), 7.f, WithA(dg::Accent, 0x30));
            }
        }

        // Draw rows
        const float rowPadX = PX(14.f);
        for (int i = 0; i < visRight; ++i) {
            const int idx = rTop + i;
            if (idx < 0 || idx >= nRight || i >= int(rightRowYs.size())) break;
            const Item& it = mRight->items[size_t(idx)];
            const bool sel = (rightActive && idx == rSel);
            const float rowY = yR + rightRowYs[size_t(i)];
            const float cy = rowY + rowHR * 0.5f;
            const float lx = cardX + rowPadX;
            const float rx = cardX + cardW - rowPadX;
            const float end = drawStudioValue(it, rx, cy, sel);

            uint32_t col = it.badge == Badge::NA ? dg::TextMuted : sel ? dg::TextSel : dg::TextMain;
            if (it.type == Type::Info && !sel) col = dg::TextDim;

            const bool linkTarget = it.type == Type::Link && it.target >= 0 && it.target < int(g_menus.size());
            const bool pill = rowIsNew(rightMenuId, it) || (linkTarget && pageIsNew(it.target));
            const bool dot = !pill && linkTarget && tagsOn() && pageHasNewInside(it.target);
            const std::string newTxt = pill ? i18n::tr("NEW") : std::string();
            const float tagW = pill ? estW(newTxt, th::TextSmall) + PX(16.f) : dot ? PX(10.f) : 0.f;
            const float rowSz = fitFontSize(it.label, std::max(PX(40.f), end - lx - tagW), 0.0155f, 0.84f);
            const std::string shown = fit(it.label, end - lx - tagW, rowSz);
            text(shown, lx, cy, rowSz, col, 0);
            const float after = lx + estW(shown, rowSz) + PX(6.f);
            if (pill) badge(newTxt.c_str(), after + estW(newTxt, th::TextSmall) + PX(10.f), cy, dg::Accent, sel ? dg::TextSel : 0);
            else if (dot) roundedRect(after, cy - PY(2.5f), PX(5.f), PY(5.f), 2.5f, dg::Accent);
        }

        if (scrollR) {
            const float sx = xRight + wRight - PX(8.f), sy = yR + PY(4.f), sH = std::max(PY(24.f), rightCardsH - PY(8.f));
            const float thumbH = std::max(PY(20.f), sH * float(visRight) / float(nRight));
            const float thumbY = sy + (sH - thumbH) * float(rTop) / float(std::max(1, nRight - visRight));
            roundedRect(sx, sy, PX(3.f), sH, 1.5f, 0xFFFFFF14);
            roundedRect(sx, thumbY, PX(3.f), thumbH, 1.5f, WithA(dg::Accent, 0xC8));
        }
        g_alpha = prevAlpha;
    }

    // -----------------------------------------------------------------------------------------
    // 4. BOTTOM SUMMARY CARD & KEYCAP HINTS
    // -----------------------------------------------------------------------------------------
    const float infoY = yTop + totalH - hintsH - infoCardH - PY(6.f);
    roundedRect(cardX, infoY, infoCardW, infoCardH, 10.f, dg::BgCard);
    roundedBorder(cardX, infoY, infoCardW, infoCardH, 10.f, dg::CardBorder);

    const std::string badgeKey = curL ? curL->key : std::string("Settings");
    const std::string badgeLbl = curL ? curL->label : std::string("K");
    drawStudioBadge(cardX + PX(12.f), infoY + PY(10.f), 32.f, 8.f, badgeKey, badgeLbl, true);

    const float itx = cardX + PX(54.f);
    const float itMaxW = infoCardW - PX(66.f);
    text(fit(infoTitle, itMaxW, 0.0155f), itx, infoY + PY(18.f), 0.0155f, dg::TextSel, 0);
    if (!infoSub.empty()) {
        text(infoSub, itx, infoY + PY(33.f), 0.0118f, dg::TextMuted, 0);
    }
    for (size_t i = 0; i < descLines.size(); ++i) {
        text(descLines[i], cardX + PX(12.f), infoY + PY(48.f) + descLineH * (float(i) + 0.5f), descSz, dg::TextDim, 0);
    }

    if (settings.showHints) {
        const float hcy = yTop + totalH - hintsH * 0.5f - PY(2.f);
        float kx = cardX + PX(2.f);
        if (g_usingPad) {
            kx = drawKeycapPill(kx, hcy, "A", "Se\xC3\xA7");
            kx = drawKeycapPill(kx, hcy, "B", "Geri");
            drawKeycapPill(kx, hcy, "D-Pad", "Gezin");
        } else {
            kx = drawKeycapPill(kx, hcy, "Enter", "Se\xC3\xA7");
            kx = drawKeycapPill(kx, hcy, "Backspace", "Geri");
            drawKeycapPill(kx, hcy, "\xE2\x86\x90/\xE2\x86\x92", "Ayarla");
        }
    }

    // Outer unified border
    roundedBorder(xWin, yTop, wWin, totalH, 12.f, dg::Border);

    // Preview card (e.g. TTPF vehicle photo) to the right of the unified window
    if (rightActive && mRight && !(g_text.active && !g_text.live)) {
        drawCard(*mRight, g_nav.back(), xWin, wWin, yTop);
    }

    // Modal text entry overlay
    if (g_text.active && !g_text.live) {
        drawModalTextBox(xRight, wRight, yTop);
    }
    g_alpha = 1.f;
}
}  // namespace

void drawMenu() {
    if (g_nav.empty()) return;
    ensureTheme();
    watchTheme();
    dg::syncFromTheme();
    if (settings.layout == 2) { drawClassicMenu(); return; }
    if (settings.layout == 0) { drawUnifiedStudio(); return; }
    const float ease = 1.f - (1.f - g_fade) * (1.f - g_fade);

    // -----------------------------------------------------------------------------------------
    // 1. LEFT FLOATING STUDIO PANEL (Unified Studio visual language, independent floating panel)
    // -----------------------------------------------------------------------------------------
    const float yTop = settings.y;
    const float wLeft = PX(260.f);
    const float wRight = PX(432.f);
    const float panelGap = PX(10.f);
    const float xLeft = (settings.menuSide == 1)
        ? (1.f - settings.x - wLeft + (1.f - ease) * 0.014f)
        : (settings.x - (1.f - ease) * 0.014f);
    const float padL = PX(12.f);
    const float rowHL = PY(31.f);
    const float rowHR = PY(32.f);
    const float cardGap = PY(8.f);

    const bool rightOpen = (g_nav.size() >= 2);
    g_alpha = ease * (rightOpen ? dg::LeftDimAlpha : 1.0f);

    Frame& fLeft = g_nav[0];
    Menu& mLeft = get(fLeft.menu);
    const int nLeft = int(mLeft.items.size());
    const int maxVisLeft = th::MaxVisible;
    const int visLeft = std::min(nLeft, maxVisLeft);
    clampScroll(fLeft, nLeft);

    const Item* curL = (nLeft > 0 && fLeft.sel >= 0 && fLeft.sel < nLeft) ? &mLeft.items[size_t(fLeft.sel)] : nullptr;
    const float leftHeaderH = PY(50.f);
    const float listHL = float(std::max(visLeft, 1)) * rowHL;
    const float descSz = 0.0124f, descLineH = descSz * 1.35f;
    const float hintsH = settings.showHints ? PY(28.f) : PY(8.f);

    std::string leftDesc = curL ? curL->desc : i18n::tr("Nothing here yet.");
    if (curL && tagsOn() && thisVersion(curL->newIn))
        leftDesc = util::fmt(i18n::tr("New in %s.").c_str(), curL->newIn) + " " + leftDesc;
    const float leftCardW = wLeft - padL * 2.f;
    const std::vector<std::string> leftDescLines = wrap(leftDesc, leftCardW - PX(20.f), descSz, 3);
    const float leftInfoH = PY(12.f) + descLineH * float(std::max<size_t>(leftDescLines.size(), 1)) + PY(10.f);
    const float leftBaseH = leftHeaderH + PY(6.f) + listHL + PY(12.f);
    const float totalHL = rightOpen ? leftBaseH : (leftBaseH + leftInfoH + hintsH + PY(4.f));

    roundedRect(xLeft, yTop, wLeft, totalHL, 12.f, dg::BgSidebar);
    {
        const float hcy = yTop + leftHeaderH * 0.5f;
        const float emSz = 26.f;
        roundedRect(xLeft + padL, hcy - PY(emSz * 0.5f), PX(emSz), PY(emSz), 7.f, dg::Accent);
        roundedRect(xLeft + padL + PX(1.f), hcy - PY(emSz * 0.5f) + PY(1.f), PX(emSz - 2.f), PY(emSz * 0.42f), 6.f, 0xFFFFFF24);
        text("K", xLeft + padL + PX(emSz * 0.5f), hcy, 0.0175f, 0xFFFFFFFF, 1);
        text("KASTCITY", xLeft + padL + PX(emSz + 9.f), hcy - PY(2.f), 0.0205f, dg::TextSel, 0);
        text("v" KASTCITY_VERSION_STRING, xLeft + wLeft - padL, hcy, 0.0110f, dg::TextMuted, 2);
        rect(xLeft + padL, yTop + leftHeaderH - PY(1.f), wLeft - padL * 2.f, PY(1.f), 0xFFFFFF12);
    }

    const float listYL = yTop + leftHeaderH + PY(6.f);
    g_hitClassic.valid = false;
    g_hitLeft = {true, xLeft, yTop, wLeft, totalHL, listYL, rowHL, visLeft, fLeft.top, nLeft, {}};
    g_hitRight.valid = false;

    if (nLeft == 0) {
        text(i18n::tr("(empty)"), xLeft + wLeft * 0.5f, listYL + rowHL * 0.5f, th::TextRow, dg::TextMuted, 1);
    } else {
        const float hlLC = std::clamp(g_hlLeft, 0.f, float(std::max(0, visLeft - 1)));
        const float hy = listYL + hlLC * rowHL + PY(1.5f);
        const float pillX = xLeft + PX(8.f), pillW = wLeft - PX(16.f), pillH = rowHL - PY(3.f);
        roundedRect(pillX, hy, pillW, pillH, 8.f, rightOpen ? WithA(dg::Accent, 0x1E) : WithA(dg::Accent, 0x34));
        roundedRect(pillX + PX(2.f), hy + PY(6.f), PX(3.f), std::max(PY(6.f), pillH - PY(12.f)), 1.5f, rightOpen ? WithA(dg::Accent, 0x80) : dg::Accent);

        const float rightL = xLeft + wLeft - PX(12.f) - (nLeft > maxVisLeft ? PX(5.f) : 0.f);
        for (int i = 0; i < visLeft; ++i) {
            const int idx = fLeft.top + i;
            if (idx < 0 || idx >= nLeft) break;
            const Item& it = mLeft.items[size_t(idx)];
            const bool sel = (idx == fLeft.sel);
            const float rowY = listYL + float(i) * rowHL;
            const float cy = rowY + rowHL * 0.5f;
            const float bx = xLeft + PX(16.f);
            drawStudioBadge(bx, cy - PY(11.f), 22.f, 6.f, it.key, it.label, sel);
            const float tx = bx + PX(30.f);
            float end = rightL;
            if (it.badge == Badge::Exp) {
                const std::string exp = i18n::tr("EXP");
                badge(exp.c_str(), end, cy, th::Exp);
                end -= std::max(PX(44), estW(exp, th::TextSmall) + PX(18));
            }
            const bool linkTarget = it.type == Type::Link && it.target >= 0 && it.target < int(g_menus.size());
            const bool dot = linkTarget && tagsOn() && (pageIsNew(it.target) || pageHasNewInside(it.target));
            const float tagW = dot ? PX(9.f) : 0.f;
            const float rowSz = fitFontSize(it.label, std::max(PX(40.f), end - tx - tagW), 0.0150f, 0.84f);
            const std::string shown = fit(it.label, end - tx - tagW, rowSz);
            text(shown, tx, cy, rowSz, sel ? dg::TextSel : dg::TextMain, 0);
            if (dot) roundedRect(tx + estW(shown, rowSz) + PX(5.f), cy - PY(2.5f), PX(5.f), PY(5.f), 2.5f, dg::Accent);
        }
        if (nLeft > maxVisLeft) {
            const float sx = xLeft + wLeft - PX(5.f), sy = listYL + PY(4.f), sH = listHL - PY(8.f);
            const float thumbH = std::max(PY(18.f), sH * float(visLeft) / float(nLeft));
            const float thumbY = sy + (sH - thumbH) * float(fLeft.top) / float(std::max(1, nLeft - visLeft));
            roundedRect(sx, sy, PX(2.5f), sH, 1.2f, 0xFFFFFF12);
            roundedRect(sx, thumbY, PX(2.5f), thumbH, 1.2f, WithA(dg::Accent, 0xB8));
        }
    }

    if (!rightOpen) {
        const float infoYL = yTop + totalHL - hintsH - leftInfoH - PY(4.f);
        roundedRect(xLeft + padL, infoYL, leftCardW, leftInfoH, 10.f, dg::BgCard);
        roundedBorder(xLeft + padL, infoYL, leftCardW, leftInfoH, 10.f, dg::CardBorder);
        for (size_t i = 0; i < leftDescLines.size(); ++i) {
            text(leftDescLines[i], xLeft + padL + PX(10.f), infoYL + PY(10.f) + descLineH * (float(i) + 0.5f), descSz, dg::TextDim, 0);
        }
        if (settings.showHints) {
            const float hcy = yTop + totalHL - hintsH * 0.5f - PY(2.f);
            float kx = xLeft + padL + PX(2.f);
            if (g_usingPad) {
                kx = drawKeycapPill(kx, hcy, "A", "Se\xC3\xA7");
                drawKeycapPill(kx, hcy, "B", "Kapat");
            } else {
                kx = drawKeycapPill(kx, hcy, "Enter", "Se\xC3\xA7");
                drawKeycapPill(kx, hcy, "Backspace", "Kapat");
            }
        }
    }
    roundedBorder(xLeft, yTop, wLeft, totalHL, 12.f, dg::Border);

    // -----------------------------------------------------------------------------------------
    // 2. RIGHT FLOATING STUDIO SUBMENU PANEL (Opens beside left panel with Unified Studio UI)
    // -----------------------------------------------------------------------------------------
    if (rightOpen) {
        const float subEase = 1.f - (1.f - g_subSlide) * (1.f - g_subSlide) * (1.f - g_subSlide);
        g_alpha = ease * (0.25f + 0.75f * subEase);
        const float xRight = (settings.menuSide == 1)
            ? (xLeft - wRight - panelGap - (1.f - subEase) * PX(16.f))
            : (xLeft + wLeft + panelGap + (1.f - subEase) * PX(16.f));

        Frame& fRight = g_nav.back();
        Menu& mRight = get(fRight.menu);
        const int nRight = int(mRight.items.size());
        const bool liveSearch = g_text.active && g_text.live;
        const float rightHeaderH = PY(50.f);
        const float searchH = liveSearch ? PY(34.f) : 0.f;
        const float padR = PX(14.f);

        int rSel = -1;
        if (nRight > 0) {
            fRight.sel = std::clamp(fRight.sel, 0, nRight - 1);
            rSel = fRight.sel;
        }
        const Item* curR = (nRight > 0 && rSel >= 0 && rSel < nRight) ? &mRight.items[size_t(rSel)] : nullptr;

        std::string infoTitle = curR ? curR->label : i18n::tr(mRight.title);
        std::string infoSub = (nRight > 0) ? util::fmt("%d / %d", rSel + 1, nRight) : std::string();
        std::string infoDesc = curR ? curR->desc : i18n::tr("Nothing here yet.");
        if (curR && tagsOn() && thisVersion(curR->newIn))
            infoDesc = util::fmt(i18n::tr("New in %s.").c_str(), curR->newIn) + " " + infoDesc;
        if (curR && curR->badge == Badge::Exp)
            infoDesc += settings.experimental ? "  [" + i18n::tr("EXP") + "]" : "  [" + i18n::tr("EXP: locked") + "]";
        if (jobs::busy()) infoDesc = i18n::tr("Working: ") + i18n::tr(jobs::current()) + "...  " + infoDesc;

        const float rDescSz = 0.0128f, rDescLineH = rDescSz * 1.35f;
        const float infoCardW = wRight - padR * 2.f;
        const std::vector<std::string> rDescLines = wrap(infoDesc, infoCardW - PX(24.f), rDescSz, 3);
        const float infoCardH = PY(44.f) + rDescLineH * float(std::max<size_t>(rDescLines.size(), 1)) + PY(8.f);

        // Keep right floating panel matched to left panel height so layout stays balanced
        const float totalHR = leftBaseH;
        const float availRightH = std::max(rowHR, totalHR - rightHeaderH - searchH - PY(10.f) - PY(12.f) - infoCardH - hintsH - PY(6.f));

        auto fitRightCount = [&](int startIdx) -> int {
            if (nRight <= 0 || startIdx >= nRight) return 0;
            float used = 0.f;
            int cnt = 0;
            int prevKind = -1;
            while (startIdx + cnt < nRight && cnt < th::MaxVisible) {
                const int kind = studioGroupKind(mRight.items[size_t(startIdx + cnt)]);
                const float add = rowHR + ((cnt > 0 && kind != prevKind) ? cardGap : 0.f);
                if (cnt > 0 && used + add > availRightH + 0.0005f) break;
                used += add;
                prevKind = kind;
                ++cnt;
            }
            return std::max(1, cnt);
        };

        int rTop = 0;
        if (nRight > 0) {
            rTop = std::clamp(fRight.top, 0, nRight - 1);
            if (rSel < rTop) rTop = rSel;
            while (rTop < rSel && rTop + fitRightCount(rTop) <= rSel) ++rTop;
            while (rTop > 0 && (rTop - 1) + fitRightCount(rTop - 1) >= nRight) --rTop;
            fRight.top = rTop;
        }
        const int visRight = (nRight > 0) ? fitRightCount(rTop) : 0;

        struct CardSpan { int start; int count; float y; float h; };
        std::vector<CardSpan> cards;
        std::vector<float> rightRowYs;
        float rightCardsH = rowHR;
        if (visRight > 0) {
            float curY = 0.f;
            int i = 0;
            while (i < visRight) {
                const int idx0 = rTop + i;
                if (idx0 < 0 || idx0 >= nRight) break;
                const int kind = studioGroupKind(mRight.items[size_t(idx0)]);
                int j = i + 1;
                while (j < visRight && (rTop + j) < nRight && studioGroupKind(mRight.items[size_t(rTop + j)]) == kind) ++j;
                const int cnt = j - i;
                const float ch = float(cnt) * rowHR;
                cards.push_back({i, cnt, curY, ch});
                for (int k = 0; k < cnt; ++k) rightRowYs.push_back(curY + float(k) * rowHR);
                curY += ch;
                if (j < visRight) curY += cardGap;
                i = j;
            }
            rightCardsH = std::max(rowHR, curY);
        }

        roundedRect(xRight, yTop, wRight, totalHR, 12.f, dg::BgPanel);

        // Header: Large title + top-right HP / Clock telemetry pill
        {
            const float hcy = yTop + rightHeaderH * 0.5f;
            std::string titleStr = i18n::tr(mRight.title);
            if (g_nav.size() > 2) titleStr = subBreadcrumb(wRight - padR * 2.f - PX(135.f));
            if (!mRight.filter.empty()) titleStr += " [" + mRight.filter + "]";
            const float titleSz = (g_nav.size() > 2) ? 0.0145f : 0.0225f;
            text(fit(titleStr, wRight - padR * 2.f - PX(132.f), titleSz), xRight + padR, hcy, titleSz, dg::TextSel, 0);

            const int hpPct = std::clamp((g_hudTel.health * 100) / std::max(1, g_hudTel.maxHealth), 0, 100);
            std::string telTxt = g_hudTel.inVehicle
                ? util::fmt("HP %d%% \xE2\x80\xA2 %d KM/H", hpPct, g_hudTel.speedKmh)
                : util::fmt("HP %d%% \xE2\x80\xA2 %02d:%02d", hpPct, g_hudTel.clockHour, g_hudTel.clockMinute);
            const float telSz = 0.0110f;
            const float telW = estW(telTxt, telSz) + PX(16.f);
            const float telH = PY(20.f);
            const float telX = xRight + wRight - padR - telW;
            roundedRect(telX, hcy - telH * 0.5f, telW, telH, 6.f, 0xFFFFFF0E);
            roundedBorder(telX, hcy - telH * 0.5f, telW, telH, 6.f, 0xFFFFFF18);
            text(telTxt, telX + telW * 0.5f, hcy, telSz, dg::TextDim, 1);

            rect(xRight + padR, yTop + rightHeaderH - PY(1.f), wRight - padR * 2.f, PY(1.f), 0xFFFFFF12);
        }

        float yR = yTop + rightHeaderH + PY(10.f);
        if (liveSearch) {
            drawLiveSearchBox(xRight + padR, yR, wRight - padR * 2.f, PY(28.f));
            yR += searchH;
        }

        const bool scrollR = (nRight > visRight);
        const float cardX = xRight + padR;
        const float cardW = wRight - padR * 2.f - (scrollR ? PX(8.f) : 0.f);

        std::vector<float> absRowYs;
        absRowYs.reserve(rightRowYs.size());
        for (float ry : rightRowYs) absRowYs.push_back(yR + ry);
        g_hitRight = {true, cardX, yTop, wRight - padR, totalHR, yR, rowHR, visRight, rTop, nRight, std::move(absRowYs)};

        if (nRight == 0) {
            roundedRect(cardX, yR, cardW, rowHR * 1.4f, 10.f, dg::BgCard);
            roundedBorder(cardX, yR, cardW, rowHR * 1.4f, 10.f, dg::CardBorder);
            text(i18n::tr(mRight.filter.empty() ? "(empty)" : "(no matches)"), cardX + cardW * 0.5f, yR + rowHR * 0.7f, th::TextRow, dg::TextMuted, 1);
        } else {
            for (const CardSpan& cs : cards) {
                const float cy0 = yR + cs.y;
                roundedRect(cardX, cy0, cardW, cs.h, 10.f, dg::BgCard);
                roundedBorder(cardX, cy0, cardW, cs.h, 10.f, dg::CardBorder);
                for (int k = 1; k < cs.count; ++k) {
                    rect(cardX + PX(14.f), cy0 + float(k) * rowHR, cardW - PX(28.f), PY(1.f), dg::RowDiv);
                }
            }

            if (rSel >= rTop && rSel < rTop + visRight) {
                const int visIdx = rSel - rTop;
                if (visIdx >= 0 && visIdx < int(rightRowYs.size())) {
                    const float hy = yR + rightRowYs[size_t(visIdx)] + PY(2.f);
                    roundedRect(cardX + PX(4.f), hy, cardW - PX(8.f), rowHR - PY(4.f), 7.f, WithA(dg::Accent, 0x30));
                }
            }

            const float rowPadX = PX(14.f);
            for (int i = 0; i < visRight; ++i) {
                const int idx = rTop + i;
                if (idx < 0 || idx >= nRight || i >= int(rightRowYs.size())) break;
                const Item& it = mRight.items[size_t(idx)];
                const bool sel = (idx == rSel);
                const float rowY = yR + rightRowYs[size_t(i)];
                const float cy = rowY + rowHR * 0.5f;
                const float lx = cardX + rowPadX;
                const float rx = cardX + cardW - rowPadX;
                const float end = drawStudioValue(it, rx, cy, sel);

                uint32_t col = it.badge == Badge::NA ? dg::TextMuted : sel ? dg::TextSel : dg::TextMain;
                if (it.type == Type::Info && !sel) col = dg::TextDim;

                const bool linkTarget = it.type == Type::Link && it.target >= 0 && it.target < int(g_menus.size());
                const bool pill = rowIsNew(fRight.menu, it) || (linkTarget && pageIsNew(it.target));
                const bool dot = !pill && linkTarget && tagsOn() && pageHasNewInside(it.target);
                const std::string newTxt = pill ? i18n::tr("NEW") : std::string();
                const float tagW = pill ? estW(newTxt, th::TextSmall) + PX(16.f) : dot ? PX(10.f) : 0.f;
                const float rowSz = fitFontSize(it.label, std::max(PX(40.f), end - lx - tagW), 0.0155f, 0.84f);
                const std::string shown = fit(it.label, end - lx - tagW, rowSz);
                text(shown, lx, cy, rowSz, col, 0);
                const float after = lx + estW(shown, rowSz) + PX(6.f);
                if (pill) badge(newTxt.c_str(), after + estW(newTxt, th::TextSmall) + PX(10.f), cy, dg::Accent, sel ? dg::TextSel : 0);
                else if (dot) roundedRect(after, cy - PY(2.5f), PX(5.f), PY(5.f), 2.5f, dg::Accent);
            }

            if (scrollR) {
                const float sx = xRight + wRight - PX(8.f), sy = yR + PY(4.f), sH = std::max(PY(24.f), rightCardsH - PY(8.f));
                const float thumbH = std::max(PY(20.f), sH * float(visRight) / float(nRight));
                const float thumbY = sy + (sH - thumbH) * float(rTop) / float(std::max(1, nRight - visRight));
                roundedRect(sx, sy, PX(3.f), sH, 1.5f, 0xFFFFFF14);
                roundedRect(sx, thumbY, PX(3.f), thumbH, 1.5f, WithA(dg::Accent, 0xC8));
            }
        }

        // Bottom summary card & keycap hints on right floating panel
        const float infoY = yTop + totalHR - hintsH - infoCardH - PY(6.f);
        roundedRect(cardX, infoY, infoCardW, infoCardH, 10.f, dg::BgCard);
        roundedBorder(cardX, infoY, infoCardW, infoCardH, 10.f, dg::CardBorder);

        const std::string badgeKey = curL ? curL->key : std::string("Settings");
        const std::string badgeLbl = curL ? curL->label : std::string("K");
        drawStudioBadge(cardX + PX(12.f), infoY + PY(10.f), 32.f, 8.f, badgeKey, badgeLbl, true);

        const float itx = cardX + PX(54.f);
        const float itMaxW = infoCardW - PX(66.f);
        text(fit(infoTitle, itMaxW, 0.0155f), itx, infoY + PY(18.f), 0.0155f, dg::TextSel, 0);
        if (!infoSub.empty()) {
            text(infoSub, itx, infoY + PY(33.f), 0.0118f, dg::TextMuted, 0);
        }
        for (size_t i = 0; i < rDescLines.size(); ++i) {
            text(rDescLines[i], cardX + PX(12.f), infoY + PY(48.f) + rDescLineH * (float(i) + 0.5f), rDescSz, dg::TextDim, 0);
        }

        if (settings.showHints) {
            const float hcy = yTop + totalHR - hintsH * 0.5f - PY(2.f);
            float kx = cardX + PX(2.f);
            if (g_usingPad) {
                kx = drawKeycapPill(kx, hcy, "A", "Se\xC3\xA7");
                kx = drawKeycapPill(kx, hcy, "B", "Geri");
                drawKeycapPill(kx, hcy, "D-Pad", "Gezin");
            } else {
                kx = drawKeycapPill(kx, hcy, "Enter", "Se\xC3\xA7");
                kx = drawKeycapPill(kx, hcy, "Backspace", "Geri");
                drawKeycapPill(kx, hcy, "\xE2\x86\x90/\xE2\x86\x92", "Ayarla");
            }
        }

        roundedBorder(xRight, yTop, wRight, totalHR, 12.f, dg::Border);
        if (!(g_text.active && !g_text.live)) drawCard(mRight, fRight, xRight, wRight, yTop);
    }

    // -----------------------------------------------------------------------------------------
    // 3. MODAL TEXT ENTRY OVERLAY (on active panel)
    // -----------------------------------------------------------------------------------------
    if (g_text.active && !g_text.live) {
        g_alpha = ease;
        const float txPanel = rightOpen
            ? ((settings.menuSide == 1) ? (xLeft - wRight - panelGap) : (xLeft + wLeft + panelGap))
            : xLeft;
        const float twPanel = rightOpen ? wRight : wLeft;
        drawModalTextBox(txPanel, twPanel, yTop);
    }
    g_alpha = 1.f;
}
namespace {

}  // namespace

// ---------------------------------------------------------------------------------------------
//  Frame
// ---------------------------------------------------------------------------------------------
// ---- Hide From Capture -------------------------------------------------------------------------
namespace {
bool g_capWant = false;
int g_capState = 0;
double g_capNext = 0;
void displayCaptureTick(double now) {
    if (now < g_capNext) return;
    g_capNext = now + 2.0;
    // window on the desktop every 2 s on the game's script thread for everyone). Off, it never shows the overlay to
    // capture on its own either: ViceHook 0.3.4 keeps it out of a scaler's capture (Lossless Scaling, Magpie, #61), and
    // putting it back would show the menu twice again.
    if (!g_capWant && g_capState == 0) return;
#ifdef _WIN32
    const DWORD kExclude = 0x00000011;  // WDA_EXCLUDEFROMCAPTURE (Windows 10 2004+)
    HWND w = overlayWindow(now);
    if (!w) { if (!g_capWant) g_capState = 0; return; }  // no overlay yet (nothing drawn so far): looked at again once it's there
    DWORD cur = 0;
    GetWindowDisplayAffinity(w, &cur);
    const DWORD want = g_capWant ? kExclude : 0;  // 0: WDA_NONE
    if (cur == want) { g_capState = g_capWant ? 1 : 0; return; }
    if (SetWindowDisplayAffinity(w, want)) {
        g_capState = g_capWant ? 1 : 0;
        util::log("capture: overlay %s screen capture", g_capWant ? "hidden from" : "visible to");
    } else if (g_capWant) {
        if (g_capState != -1) util::log("capture: Windows refused to hide the overlay from capture (error %lu)", GetLastError());
        g_capState = -1;
    }
#else
    g_capState = 0;
#endif
}
}  // namespace

void hideFromCapture(bool on) {
    g_capWant = on;
    g_capNext = 0;
    displayCaptureTick(util::now());
}
int captureState() { return g_capState; }

// left too, so with both loaded one press opens both menus. Said once ever (settings.ini worldsmith_note), and only while
// KastCity's menu combo is still the automatic one; looked at every 5 s, as worldsmith may load after KastCity.
static void worldsmithNoteTick(double now) {
    static bool done = false;
    static double next = 0;
    if (done || now < next) return;
    next = now + 5.0;
    if (!GetModuleHandleW(L"worldsmith.dll")) return;
    done = true;
    if (padCombo(Hotkey::Menu) != kMenuPadAuto) return;  // a combo of your own: nothing shared
    util::log("worldsmith.dll is loaded: it opens its menu on RB + d-pad left too (and F8). KastCity's pad combo can be "
              "changed in Settings > Hotkeys%s", layer() == Layer::Shadder ? "; SHADDER: Launcher > Mods > Trainer Mod "
              "Menu switches worldsmith off" : "");
    const std::wstring file = util::dataDir() + L"settings.ini";
    util::Ini ini;
    ini.load(file);
    if (ini.geti("worldsmith_note", 0) != 0) return;
    ini.seti("worldsmith_note", 1);
    ini.save(file, nullptr);
    util::notify("%s", (layer() == Layer::Shadder
        ? i18n::tr("SHADDER's built-in trainer (worldsmith) also opens on RB + d-pad left. Switch it off in SHADDER's "
                   "Launcher > Mods > Trainer Mod Menu, or give KastCity another combo in Settings > Hotkeys.")
        : i18n::tr("worldsmith is loaded too and also opens on RB + d-pad left. Give KastCity another combo in "
                   "Settings > Hotkeys, or worldsmith another in its own settings.")).c_str());
}

void tick(double now, float dt) {
    ++g_frameNo;
    worldsmithNoteTick(now);
    displayCaptureTick(now);
    updateInput(now);
    captureTick(now);

    if (g_text.active && g_text.live && (!g_open || g_nav.empty() || !get(g_nav.back().menu).search))
        textInputStop();  // a live text box belongs to its page: the menu closed or moved on
    if (g_text.active) {
        const bool live = g_text.live;  // Search All
        // Live (Search All): Up / Down (the arrows, the d-pad; not Num 8 / 2, which type) and Page Up / Down move through
        // the page while you type; the menu key (when it types nothing) closes the menu.
        if (live && !g_nav.empty()) {
            Frame& f = g_nav.back();
            const int n = int(get(f.menu).items.size());
            int step = 0;
            if (g_btn[B_UP].fired && !g_down[VK_NUMPAD8]) step = -1;
            if (g_btn[B_DOWN].fired && !g_down[VK_NUMPAD2]) step = +1;
            if (g_pressedNow[VK_PRIOR]) step = -(th::MaxVisible - 1);
            if (g_pressedNow[VK_NEXT]) step = th::MaxVisible - 1;
            if (step && n > 0) {
                const int prevSel = f.sel;
                f.sel = std::max(0, std::min(n - 1, f.sel + step));
                clampScroll(f, n);
                if (f.sel != prevSel) kc::sfx::play(kc::sfx::Sound::Nav, settings.uiSounds);
            }
            const int mk = hotkey(Hotkey::Menu);
            if ((mk > 0 && mk < 256 && g_pressedNow[mk] && !charFor(mk, false) && !(mk >= 'A' && mk <= 'Z')) ||
                g_btn[B_TOGGLE].pressed) {
                textInputStop();
                close();
            }
        }
        if (g_text.active) textInputFrame(now);
        pads::block(VH_BLOCK_KEYBOARD | VH_BLOCK_PAD_NAV);  // typing: every key
    } else {
        if (!phone::isTyping()) {
            if (g_btn[B_TOGGLE].pressed) { if (g_open) close(); else open(); }
            else if (g_open) { navigate(); tickMenuMouse(); }
        }
        newTick(now);
        if (g_swallowUp == VK_ESCAPE && g_down[VK_ESCAPE]) g_keepAllUntil = std::max(g_keepAllUntil, now + 0.25);
        if (g_typedLinger) {
            bool any = false;
            for (int k = 0; k < 256; ++k) {
                if (g_typedHeld[k] && !g_down[k]) g_typedHeld[k] = false;
                any = any || g_typedHeld[k];
            }
            if (!any) {
                g_typedLinger = false;
                g_keepAllUntil = std::max(g_keepAllUntil, now + 0.15);
            }
        }
        const bool keepAll = g_capturing || now < g_keepAllUntil || g_typedLinger;
        if (g_open || keepAll || (g_blockLinger && anyMenuKeyHeld())) {
            // Only the menu's own keys (WASD still walks and drives), every key while a hotkey is being set; the pad's
            // d-pad, A and B whichever way the layer reads the pad (pads.cpp).
            pads::block((keepAll ? VH_BLOCK_KEYBOARD : pads::kBlockMenuKeys) | VH_BLOCK_PAD_NAV);
        } else {
            g_blockLinger = false;
        }
    }
    typingGuard(g_text.active);

    // Smoothed live FPS (zero extra native cost)
    if (dt > 0.0005f && dt < 0.5f) {
        const float instFps = 1.f / dt;
        g_hudFps += (instFps - g_hudFps) * std::min(1.f, dt * 8.f);
    }

    // Animation
    float target = g_open ? 1.f : 0.f, step = dt / 0.11f;
    g_fade = g_fade < target ? std::min(target, g_fade + step) : std::max(target, g_fade - step);
    if (g_nav.size() >= 2) {
        const int curRight = g_nav.back().menu;
        if (curRight != g_lastRightMenu) { g_lastRightMenu = curRight; g_subSlide = 0.f; }
        g_subSlide = std::min(1.f, g_subSlide + dt / 0.11f);
    } else {
        g_lastRightMenu = -1;
        g_subSlide = 0.f;
    }
    if (!g_nav.empty()) {
        Frame& f = g_nav.back();
        const int nCur = int(get(f.menu).items.size());
        const int visCur = std::max(1, std::min(nCur, th::MaxVisible));
        clampScroll(f, nCur);
        float hlT = std::clamp(float(f.sel - f.top), 0.f, float(visCur - 1));
        if (g_snap || g_hl > float(visCur - 1) || g_hl < 0.f) { g_hl = hlT; g_snap = false; }
        else g_hl += (hlT - g_hl) * (1.f - std::exp(-dt * 48.f));
        if (std::fabs(hlT - g_hl) < 0.002f) g_hl = hlT;
        Frame& fL = g_nav[0];
        const int nL = int(get(fL.menu).items.size());
        const int visL = std::max(1, std::min(nL, th::MaxVisible));
        clampScroll(fL, nL);
        float hlL = std::clamp(float(fL.sel - fL.top), 0.f, float(visL - 1));
        if (g_snapLeft || g_hlLeft > float(visL - 1) || g_hlLeft < 0.f) { g_hlLeft = hlL; g_snapLeft = false; }
        else g_hlLeft += (hlL - g_hlLeft) * (1.f - std::exp(-dt * 45.f));
        if (std::fabs(hlL - g_hlLeft) < 0.008f) g_hlLeft = hlL;
        if (g_nav.size() == 1) g_hlLeft = g_hl;
    }
    auto isGameOrOverlayFocused = []() -> bool {
        HWND gw = gameWindow();
        HWND fg = GetForegroundWindow();
        if (!gw || !fg || IsIconic(gw)) return false;
        if (fg == gw) return true;
        DWORD fgPid = 0, gwPid = 0;
        GetWindowThreadProcessId(fg, &fgPid);
        GetWindowThreadProcessId(gw, &gwPid);
        if (fgPid == gwPid) return true;
        HWND root = GetAncestor(fg, GA_ROOTOWNER);
        if (root) {
            DWORD rPid = 0;
            GetWindowThreadProcessId(root, &rPid);
            if (rPid == gwPid) return true;
        }
        return false;
    };

    static double nextMetrics = 0;
    if (now >= nextMetrics) { updateWindowMetrics(); nextMetrics = now + 0.5; }
    const bool focused = isGameOrOverlayFocused();
    if (focused && g_fade > 0.001f) { sampleLiveTelemetry(now); drawMenu(); }
    else { g_hitLeft.valid = g_hitRight.valid = g_hitClassic.valid = false; }
    if (focused) {
        drawPerfOverlay(now);
        tickAndDrawQuickWheel(dt, focused);
        drawToasts(dt);  // 0.13.1: KastCity's own notifications (only while game is focused)
    } else {
        tickAndDrawQuickWheel(dt, false);
    }
}

}  // namespace ui
