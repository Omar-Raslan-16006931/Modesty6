// Modesty 6 — a standalone story-mode mod menu for GTA VI (ViceHook plugin, .asi).
// Own menu, own key (F4, or RB + d-pad right on a pad), Vice City look. Story mode only.
//
// Pages: Player, Superpowers, Vehicles (every model in Kerosene\vehicles.txt), Weapons, Teleport (waypoint and every
// place in Kerosene\locations.txt), World (time, weather, gravity, game speed), Settings.
//
// Built only on what ViceHook 0.3.2 exports (scriptRegister, scriptWait, keyboardHandlerRegister, nativeInit/Push/Call,
// drawRect, drawText, getPadState, blockGameInput, spawnVehicle), so it runs on old and new ViceHook builds alike.
// Game facts (velocity in the air, the type-1 push on the ground, radians, the nearby-entity array, the weather call,
// the weapon loadouts, model keys) come from Kerosene's notes and code (MIT, github.com/ACDevkit/Kerosene).
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#ifdef M6_SIM  // the stand-in game used for testing: keys come from the test
static short g_simKeys[256];
extern "C" __declspec(dllexport) void m6sim_key(int vk, int down) { g_simKeys[vk & 255] = short(down ? 0x8000 : 0); }
static short simKeyState(int vk) { return g_simKeys[vk & 255]; }
#define GetAsyncKeyState simKeyState
static unsigned long long g_simClock = 100000;
static int g_simAll = -1;
extern "C" __declspec(dllexport) void m6sim_step(int ms, int all) { g_simClock += ms; if (all) g_simAll = 0; }
static unsigned long long simClock() { return g_simClock; }
#define GetTickCount64 simClock
#endif

#include "natives.h"
#include "storylist.h"

#ifndef M6_VERSION
#define M6_VERSION "6.10.1"
#endif

namespace m6 {

// =====================================================================================================================
// Basics
// =====================================================================================================================
HMODULE g_module = nullptr;
std::string g_dir;  // the mods folder, with a trailing backslash
double g_now = 0;

double now() { return double(GetTickCount64()) / 1000.0; }

Vector3 vec(float x, float y, float z) { return Vector3{x, y, z, 0.f}; }
float dot(Vector3 a, Vector3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float len(Vector3 a) { return std::sqrt(dot(a, a)); }
Vector3 norm(Vector3 v) { const float l = len(v); return l > 1e-5f ? vec(v.x / l, v.y / l, v.z / l) : vec(0, 1, 0); }
Vector3 sub(Vector3 a, Vector3 b) { return vec(a.x - b.x, a.y - b.y, a.z - b.z); }

Ped me() { return PLAYER::PLAYER_PED_ID(); }
bool exists(const Entity& e) { return e.valid() && ENTITY::DOES_ENTITY_EXIST(e); }
Vector3 pos(const Entity& e) { return ENTITY::GET_ENTITY_COORDS(e, FALSE); }
Vector3 velocity(const Entity& e) { return vh::invoke<Vector3>(0x95BE623A0D24F67Eull, e, FALSE); }  // GET_ENTITY_SPEED_VECTOR
bool inVehicle(const Ped& p) { return PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE) != FALSE; }
Vehicle myVehicle() { const Ped p = me(); return inVehicle(p) ? PED::GET_VEHICLE_PED_IS_USING(p, FALSE) : Vehicle{}; }
bool inAir(const Ped& p) { return ENTITY::IS_ENTITY_IN_AIR(p) || PED::IS_PED_FALLING(p); }

uint32_t joaat(const char* s) {
    uint32_t h = 0;
    for (; *s; ++s) {
        h += uint8_t(*s >= 'A' && *s <= 'Z' ? *s + 32 : *s);
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    h += h << 15;
    return h;
}

// GTA VI model keys: the low 64 bits of MurmurHash3_x64_128 (seed 0) of the lower-case name.
uint64_t rotl64(uint64_t x, int r) { return (x << r) | (x >> (64 - r)); }
uint64_t fmix64(uint64_t k) {
    k ^= k >> 33; k *= 0xff51afd7ed558ccdull; k ^= k >> 33; k *= 0xc4ceb9fe1a85ec53ull; k ^= k >> 33;
    return k;
}
uint64_t modelKey(const std::string& nameIn) {
    std::string s = nameIn;
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = char(c + 32);
    const uint8_t* data = reinterpret_cast<const uint8_t*>(s.data());
    const size_t n = s.size(), nblocks = n / 16;
    uint64_t h1 = 0, h2 = 0;
    const uint64_t c1 = 0x87c37b91114253d5ull, c2 = 0x4cf5ad432745937full;
    for (size_t i = 0; i < nblocks; ++i) {
        uint64_t k1, k2;
        memcpy(&k1, data + i * 16, 8);
        memcpy(&k2, data + i * 16 + 8, 8);
        k1 *= c1; k1 = rotl64(k1, 31); k1 *= c2; h1 ^= k1;
        h1 = rotl64(h1, 27); h1 += h2; h1 = h1 * 5 + 0x52dce729;
        k2 *= c2; k2 = rotl64(k2, 33); k2 *= c1; h2 ^= k2;
        h2 = rotl64(h2, 31); h2 += h1; h2 = h2 * 5 + 0x38495ab5;
    }
    const uint8_t* tail = data + nblocks * 16;
    uint64_t k1 = 0, k2 = 0;
    switch (n & 15) {
    case 15: k2 ^= uint64_t(tail[14]) << 48; [[fallthrough]];
    case 14: k2 ^= uint64_t(tail[13]) << 40; [[fallthrough]];
    case 13: k2 ^= uint64_t(tail[12]) << 32; [[fallthrough]];
    case 12: k2 ^= uint64_t(tail[11]) << 24; [[fallthrough]];
    case 11: k2 ^= uint64_t(tail[10]) << 16; [[fallthrough]];
    case 10: k2 ^= uint64_t(tail[9]) << 8; [[fallthrough]];
    case 9: k2 ^= uint64_t(tail[8]); k2 *= c2; k2 = rotl64(k2, 33); k2 *= c1; h2 ^= k2; [[fallthrough]];
    case 8: k1 ^= uint64_t(tail[7]) << 56; [[fallthrough]];
    case 7: k1 ^= uint64_t(tail[6]) << 48; [[fallthrough]];
    case 6: k1 ^= uint64_t(tail[5]) << 40; [[fallthrough]];
    case 5: k1 ^= uint64_t(tail[4]) << 32; [[fallthrough]];
    case 4: k1 ^= uint64_t(tail[3]) << 24; [[fallthrough]];
    case 3: k1 ^= uint64_t(tail[2]) << 16; [[fallthrough]];
    case 2: k1 ^= uint64_t(tail[1]) << 8; [[fallthrough]];
    case 1: k1 ^= uint64_t(tail[0]); k1 *= c1; k1 = rotl64(k1, 31); k1 *= c2; h1 ^= k1;
    }
    h1 ^= uint64_t(n); h2 ^= uint64_t(n);
    h1 += h2; h2 += h1;
    h1 = fmix64(h1); h2 = fmix64(h2);
    h1 += h2;
    return h1;
}

void logLine(const char* fmt, ...) {
    static FILE* f = nullptr;
    if (!f) {
        f = fopen((g_dir + "Modesty6.log").c_str(), "w");
        if (!f) return;
    }
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    fprintf(f, "[%9.2f] %s\n", now(), buf);
    fflush(f);
}

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    size_t start = 0;
    for (size_t i = 0; i <= s.size(); ++i)
        if (i == s.size() || s[i] == sep) { out.push_back(s.substr(start, i - start)); start = i + 1; }
    return out;
}

// =====================================================================================================================
// Theme (the Meerab Vice City colours)
// =====================================================================================================================
namespace col {
constexpr uint32_t pink = 0xFF7A3CFF, gold = 0xFFC94AFF, mint = 0x3CE0A0FF, violet = 0xC0504DFF;
constexpr uint32_t text = 0xF4EFFBFF, dim = 0xB9AFCEFF, muted = 0x7A7094FF;
constexpr uint32_t panel = 0x090612EA, stripe = 0xFFFFFF06, title = 0x0C0818F6, desc = 0x0B0716F4, footer = 0x07040EF8;
constexpr uint32_t trackOff = 0x28203AFF;
}
uint32_t withAlpha(uint32_t c, float a) { return (c & 0xFFFFFF00u) | (uint32_t(std::max(0.f, std::min(1.f, a)) * float(c & 0xFF)) & 0xFF); }
uint32_t mix(uint32_t a, uint32_t b, float t) {
    auto ch = [&](int s) { return uint32_t(float((a >> s) & 0xFF) * (1 - t) + float((b >> s) & 0xFF) * t) & 0xFF; };
    return (ch(24) << 24) | (ch(16) << 16) | (ch(8) << 8) | ch(0);
}

// =====================================================================================================================
// Input: keyboard (ViceHook's handler) and pad
// =====================================================================================================================
CRITICAL_SECTION g_keyLock;
std::deque<int> g_keyQueue;   // presses (with typing repeats) for the menu
volatile bool g_down[256];    // held now
volatile LONG g_tapsE = 0;    // short presses of E not used yet

void onKeyboard(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL, BOOL isUpNow) {
    if (key >= 256) return;
    if (key == 'E') {  // a tap of E is a Mk2 rocket; holding E stays the game's (switch character)
        static ULONGLONG since = 0;
        if (!isUpNow && !g_down[key]) since = GetTickCount64();
        else if (isUpNow && g_down[key] && GetTickCount64() - since < 280) InterlockedIncrement(&g_tapsE);
    }
    g_down[key] = !isUpNow;
    if (!isUpNow) {
        EnterCriticalSection(&g_keyLock);
        if (g_keyQueue.size() < 64) g_keyQueue.push_back(int(key));
        LeaveCriticalSection(&g_keyLock);
    }
}
bool keyDown(int vk) { return vk > 0 && vk < 256 && g_down[vk]; }

typedef BOOL(__cdecl* GetPadFn)(VhPad*);
typedef void(__cdecl* BlockKeyFn)(int);
GetPadFn g_getPad = nullptr;
BlockKeyFn g_blockKey = nullptr;
VhPad g_pad{}, g_padPrev{};
bool padHeld(WORD b) { return (g_pad.buttons & b) != 0; }
bool padPressed(WORD b) { return (g_pad.buttons & b) && !(g_padPrev.buttons & b); }
enum : WORD { PAD_UP = 0x0001, PAD_DOWN = 0x0002, PAD_LEFT = 0x0004, PAD_RIGHT = 0x0008, PAD_RB = 0x0200, PAD_A = 0x1000, PAD_B = 0x2000, PAD_X = 0x4000 };

// Keys the player can pick for powers.
const std::vector<std::string> kKeyNames = {"X", "Z", "G", "B", "Caps Lock", "J", "K", "L", "N", "Mouse 4", "Mouse 5", "Off"};
const int kKeyVk[] = {'X', 'Z', 'G', 'B', VK_CAPITAL, 'J', 'K', 'L', 'N', VK_XBUTTON1, VK_XBUTTON2, 0};
// Not F5 to F10: VODKA has those (F6 locks and unlocks the mouse cursor, which is where the stray cursor came from).
const std::vector<std::string> kOpenKeyNames = {"F4", "F2", "F3", "F11", "Home", "End", "Num *"};
const int kOpenKeyVk[] = {VK_F4, VK_F2, VK_F3, VK_F11, VK_HOME, VK_END, VK_MULTIPLY};
bool layerKey(int vk) { return vk >= VK_F5 && vk <= VK_F10; }

bool g_powerKeyWas[256];
bool g_powerKeysOk = false;
int customVk(const char* key, int fallback);  // "<key>.vk" in Modesty6.ini (any key, set in the Manager) wins
bool powerKeyPressed(int idx, const char* key = nullptr) {
    const int def = kKeyVk[std::max(0, std::min(int(kKeyNames.size()) - 1, idx))];
    const int vk = key ? customVk(key, def) : def;
    if (vk <= 0 || vk >= 256) return false;
    const bool d = g_powerKeysOk && ((GetAsyncKeyState(vk) & 0x8000) != 0 || keyDown(vk));
    const bool was = g_powerKeyWas[vk];
    g_powerKeyWas[vk] = d;
    return d && !was;
}
bool gameInFront() {
#ifdef M6_SIM
    return true;
#endif
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}

// =====================================================================================================================
// Toasts (corner messages in the theme)
// =====================================================================================================================
struct Toast { std::string text; double at; };
std::deque<Toast> g_toasts;
void notify(const std::string& t) {
    g_toasts.push_back({t, g_now});
    while (g_toasts.size() > 4) g_toasts.pop_front();
    logLine("%s", t.c_str());
}

// =====================================================================================================================
// Settings file (Modesty6.ini next to the .asi)
// =====================================================================================================================
std::map<std::string, std::string> g_ini;
bool g_iniDirty = false;
double g_iniSaveAt = 0;
void iniLoad() {
    FILE* f = fopen((g_dir + "Modesty6.ini").c_str(), "r");
    if (!f) return;
    char line[512];
    while (fgets(line, sizeof line, f)) {
        std::string s = trim(line);
        if (s.empty() || s[0] == '#' || s[0] == ';' || s[0] == '[') continue;
        const size_t eq = s.find('=');
        if (eq != std::string::npos) g_ini[trim(s.substr(0, eq))] = trim(s.substr(eq + 1));
    }
    fclose(f);
    g_ini.erase("menu.key");  // before 6.17: an index into another list, F6 by default
    for (const char* k : {"menu.vk", "studio.vk"}) {
        auto it = g_ini.find(k);
        if (it != g_ini.end() && layerKey(atoi(it->second.c_str()))) g_ini.erase(it);
    }
}
void iniSave() {
    FILE* f = fopen((g_dir + "Modesty6.ini").c_str(), "w");
    if (!f) return;
    fprintf(f, "# Modesty 6 settings (saved by the menu)\n[Modesty6]\n");
    for (auto& kv : g_ini) fprintf(f, "%s=%s\n", kv.first.c_str(), kv.second.c_str());
    fclose(f);
    g_iniDirty = false;
}
void iniSet(const std::string& k, const std::string& v) { g_ini[k] = v; g_iniDirty = true; g_iniSaveAt = g_now + 1.0; }
int customVk(const char* key, int fallback) {
    auto it = g_ini.find(std::string(key) + ".vk");
    if (it == g_ini.end()) return fallback;
    const int v = atoi(it->second.c_str());
    return v > 0 && v < 256 ? v : fallback;
}
// A key picked in the in-game menu replaces a custom one from the Manager.
void dropCustom(const char* key) { if (g_ini.erase(std::string(key) + ".vk")) { g_iniDirty = true; g_iniSaveAt = g_now + 1.0; } }

// =====================================================================================================================
// Menu engine
// =====================================================================================================================
enum class Kind { Action, Toggle, Int, Float, List, Link, Info, Header };
struct Item {
    Kind kind = Kind::Action;
    std::string label, desc;
    bool* b = nullptr;
    int* i = nullptr;
    float* f = nullptr;
    int imin = 0, imax = 0, istep = 1;
    float fmin = 0, fmax = 0, fstep = 0.1f;
    std::string fmt;
    std::vector<std::string> opts;
    int target = -1;
    std::function<void()> fn;              // Action, or "changed" for values
    std::function<std::string()> info;     // right-hand text for Info / Link
    std::string save;                      // key in Modesty6.ini, or empty
};
struct Page {
    std::string title;
    std::vector<Item> items;
    int sel = 0, scroll = 0;
};
std::vector<Page> g_pages;
std::vector<int> g_stack;
bool g_open = false;
float g_selAnim = 0;  // eased selection row
double g_openedAt = 0;

int newPage(const std::string& title) { g_pages.push_back(Page{title, {}, 0, 0}); return int(g_pages.size()) - 1; }
Item& add(int page, Item it) { g_pages[page].items.push_back(std::move(it)); return g_pages[page].items.back(); }

void loadSaved(Item& it) {
    if (it.save.empty()) return;
    auto f = g_ini.find(it.save);
    if (f == g_ini.end()) return;
    const std::string& v = f->second;
    if (it.kind == Kind::Toggle && it.b) *it.b = v == "1";
    if ((it.kind == Kind::Int || it.kind == Kind::List) && it.i) *it.i = atoi(v.c_str());
    if (it.kind == Kind::Float && it.f) *it.f = float(atof(v.c_str()));
    if (it.kind == Kind::Int && it.i) *it.i = std::max(it.imin, std::min(it.imax, *it.i));
    if (it.kind == Kind::List && it.i) *it.i = std::max(0, std::min(int(it.opts.size()) - 1, *it.i));
    if (it.kind == Kind::Float && it.f) *it.f = std::max(it.fmin, std::min(it.fmax, *it.f));
}
void storeSaved(const Item& it) {
    if (it.save.empty()) return;
    char v[64] = "";
    if (it.kind == Kind::Toggle && it.b) snprintf(v, sizeof v, "%d", *it.b ? 1 : 0);
    if ((it.kind == Kind::Int || it.kind == Kind::List) && it.i) snprintf(v, sizeof v, "%d", *it.i);
    if (it.kind == Kind::Float && it.f) snprintf(v, sizeof v, "%g", *it.f);
    iniSet(it.save, v);
}

// Builders
Item& action(int p, const std::string& l, const std::string& d, std::function<void()> fn) {
    Item it; it.kind = Kind::Action; it.label = l; it.desc = d; it.fn = std::move(fn); return add(p, std::move(it));
}
Item& toggle(int p, const std::string& l, const std::string& d, bool* b, std::function<void()> fn = nullptr, const std::string& save = "") {
    Item it; it.kind = Kind::Toggle; it.label = l; it.desc = d; it.b = b; it.fn = std::move(fn); it.save = save;
    loadSaved(it); return add(p, std::move(it));
}
Item& integer(int p, const std::string& l, const std::string& d, int* v, int mn, int mx, int st, const std::string& fmt,
              std::function<void()> fn = nullptr, const std::string& save = "") {
    Item it; it.kind = Kind::Int; it.label = l; it.desc = d; it.i = v; it.imin = mn; it.imax = mx; it.istep = st; it.fmt = fmt;
    it.fn = std::move(fn); it.save = save; loadSaved(it); return add(p, std::move(it));
}
Item& real(int p, const std::string& l, const std::string& d, float* v, float mn, float mx, float st, const std::string& fmt,
           std::function<void()> fn = nullptr, const std::string& save = "") {
    Item it; it.kind = Kind::Float; it.label = l; it.desc = d; it.f = v; it.fmin = mn; it.fmax = mx; it.fstep = st; it.fmt = fmt;
    it.fn = std::move(fn); it.save = save; loadSaved(it); return add(p, std::move(it));
}
Item& list(int p, const std::string& l, const std::string& d, int* v, std::vector<std::string> opts,
           std::function<void()> fn = nullptr, const std::string& save = "") {
    Item it; it.kind = Kind::List; it.label = l; it.desc = d; it.i = v; it.opts = std::move(opts); it.fn = std::move(fn);
    it.save = save; loadSaved(it); return add(p, std::move(it));
}
Item& link(int p, const std::string& l, const std::string& d, int target, std::function<std::string()> info = nullptr) {
    Item it; it.kind = Kind::Link; it.label = l; it.desc = d; it.target = target; it.info = std::move(info); return add(p, std::move(it));
}
Item& infoRow(int p, const std::string& l, const std::string& d, std::function<std::string()> info) {
    Item it; it.kind = Kind::Info; it.label = l; it.desc = d; it.info = std::move(info); return add(p, std::move(it));
}
Item& header(int p, const std::string& l) { Item it; it.kind = Kind::Header; it.label = l; return add(p, std::move(it)); }

bool selectable(const Item& it) { return it.kind != Kind::Header && it.kind != Kind::Info; }

std::string valueText(const Item& it) {
    char buf[96] = "";
    switch (it.kind) {
    case Kind::Int: snprintf(buf, sizeof buf, it.fmt.empty() ? "%d" : it.fmt.c_str(), *it.i); return buf;
    case Kind::Float: snprintf(buf, sizeof buf, it.fmt.empty() ? "%.1f" : it.fmt.c_str(), *it.f); return buf;
    case Kind::List: return it.opts.empty() ? "" : it.opts[std::max(0, std::min(int(it.opts.size()) - 1, *it.i))];
    case Kind::Info: case Kind::Link: return it.info ? it.info() : "";
    default: return "";
    }
}

// ---- layout ----
int g_side = 0;          // 0 left, 1 right
float g_menuScale = 1.f; // Settings > Menu Size
constexpr int kRowsVisible = 12;

void fixSelection(Page& pg, int dir) {
    const int n = int(pg.items.size());
    if (!n) return;
    for (int tries = 0; tries < n && !selectable(pg.items[pg.sel]); ++tries) pg.sel = (pg.sel + dir + n) % n;
}
void openPage(int idx) {
    g_stack.push_back(idx);
    Page& pg = g_pages[idx];
    if (pg.sel >= int(pg.items.size())) pg.sel = 0;
    fixSelection(pg, 1);
    g_selAnim = float(pg.sel - pg.scroll);
}
void back() {
    if (g_stack.size() > 1) { g_stack.pop_back(); g_selAnim = float(g_pages[g_stack.back()].sel - g_pages[g_stack.back()].scroll); }
    else g_open = false;
}
void move(int dir) {
    Page& pg = g_pages[g_stack.back()];
    const int n = int(pg.items.size());
    if (!n) return;
    pg.sel = (pg.sel + dir + n) % n;
    fixSelection(pg, dir);
}
void change(int dir) {
    Page& pg = g_pages[g_stack.back()];
    if (pg.items.empty()) return;
    Item& it = pg.items[pg.sel];
    bool changed = false;
    if (it.kind == Kind::Int) { int v = *it.i + dir * it.istep; v = v > it.imax ? it.imin : v < it.imin ? it.imax : v; *it.i = v; changed = true; }
    if (it.kind == Kind::Float) { float v = *it.f + float(dir) * it.fstep; v = std::max(it.fmin, std::min(it.fmax, v)); v = std::round(v / it.fstep) * it.fstep; *it.f = v; changed = true; }
    if (it.kind == Kind::List && !it.opts.empty()) { const int n = int(it.opts.size()); *it.i = (*it.i + dir + n) % n; changed = true; }
    if (it.kind == Kind::Toggle) { *it.b = !*it.b; changed = true; }
    if (changed) { storeSaved(it); if (it.fn) it.fn(); }
}
void activate() {
    Page& pg = g_pages[g_stack.back()];
    if (pg.items.empty()) return;
    Item& it = pg.items[pg.sel];
    switch (it.kind) {
    case Kind::Action: if (it.fn) it.fn(); break;
    case Kind::Toggle: *it.b = !*it.b; storeSaved(it); if (it.fn) it.fn(); break;
    case Kind::Link: if (it.target >= 0) openPage(it.target); break;
    case Kind::Int: case Kind::Float: case Kind::List: change(1); break;
    default: break;
    }
}

// ---- drawing ----
void text(const std::string& s, float x, float y, float size, uint32_t c, int align, bool shadow = false) {
    if (shadow) drawText(s.c_str(), x + 0.0011f, y + 0.0016f, size, withAlpha(0x000000FF, float(c & 0xFF) / 255.f * 0.8f), align);
    drawText(s.c_str(), x, y, size, c, align);
}
std::vector<std::string> wrap(const std::string& s, size_t width, size_t maxLines) {
    std::vector<std::string> lines;
    std::string cur;
    for (const std::string& w : split(s, ' ')) {
        if (!cur.empty() && cur.size() + 1 + w.size() > width) { lines.push_back(cur); cur.clear(); if (lines.size() >= maxLines) break; }
        cur += (cur.empty() ? "" : " ") + w;
    }
    if (lines.size() < maxLines && !cur.empty()) lines.push_back(cur);
    else if (lines.size() >= maxLines && !cur.empty() && !lines.empty()) lines.back() += "...";
    return lines;
}

void drawMenu(float dt) {
    Page& pg = g_pages[g_stack.back()];
    const float s = g_menuScale;
    const float w = 0.235f * s, rowH = 0.0335f * s, pad = 0.010f * s;
    const float x = g_side == 0 ? 0.03f : 1.f - 0.03f - w;
    float y = 0.07f;
    const float openT = float(std::min(1.0, (g_now - g_openedAt) / 0.18));
    const float slide = (1.f - openT) * (1.f - openT) * 0.03f * (g_side == 0 ? -1.f : 1.f);
    const float xs = x + slide;

    // Banner: a Vice City sunset (amber -> red -> deep purple), smooth
    const float bh = 0.095f * s;
    const int strips = 16;
    for (int k = 0; k < strips; ++k) {
        const float t = float(k) / float(strips - 1);
        const uint32_t c = t < 0.5f ? mix(0xFFB23CFF, 0xE8364FFF, t * 2.f) : mix(0xE8364FFF, 0x2A1458FF, (t - 0.5f) * 2.f);
        drawRect(xs, y + bh * float(k) / strips, w, bh / strips + 0.0008f, withAlpha(c, openT));
    }
    drawRect(xs, y + bh - 0.003f * s, w, 0.003f * s, withAlpha(col::gold, openT));
    text("MODESTY 6", xs + w * 0.5f, y + bh * 0.16f, 0.040f * s, withAlpha(0xFFFFFFFF, openT), 1, true);
    text("VICE CITY EDITION", xs + w * 0.5f, y + bh * 0.62f, 0.0135f * s, withAlpha(col::gold, openT), 1);
    y += bh;

    // Title bar: page name and position
    const float th = 0.032f * s;
    drawRect(xs, y, w, th, withAlpha(col::title, openT));
    std::string title = pg.title;
    for (char& c : title) c = char(toupper(uint8_t(c)));
    text(title, xs + pad, y + th * 0.20f, 0.0155f * s, withAlpha(col::pink, openT), 0);
    int nsel = 0, pos1 = 0;
    for (int k = 0; k < int(pg.items.size()); ++k) if (selectable(pg.items[k])) { ++nsel; if (k <= pg.sel) ++pos1; }
    char cnt[32];
    snprintf(cnt, sizeof cnt, "%d / %d", pos1, nsel);
    text(cnt, xs + w - pad, y + th * 0.22f, 0.0135f * s, withAlpha(col::dim, openT), 2);
    y += th;

    // Rows
    const int n = int(pg.items.size());
    if (pg.sel < pg.scroll) pg.scroll = pg.sel;
    if (pg.sel >= pg.scroll + kRowsVisible) pg.scroll = pg.sel - kRowsVisible + 1;
    pg.scroll = std::max(0, std::min(pg.scroll, std::max(0, n - kRowsVisible)));
    const int shown = std::min(kRowsVisible, n);
    drawRect(xs, y, w, rowH * float(std::max(1, shown)), withAlpha(col::panel, openT));
    const float target = float(pg.sel - pg.scroll);
    g_selAnim += (target - g_selAnim) * std::min(1.f, dt * 18.f);
    if (n && selectable(pg.items[pg.sel])) {
        const float sy = y + g_selAnim * rowH;
        drawRect(xs, sy, w, rowH, withAlpha(0xFF7A3C40, openT));
        drawRect(xs, sy, 0.0035f * s, rowH, withAlpha(col::gold, openT));
    }
    for (int r = 0; r < shown; ++r) {
        const int k = pg.scroll + r;
        const Item& it = pg.items[k];
        const float ry = y + rowH * r, ty = ry + rowH * 0.20f;
        const bool sel = k == pg.sel;
        if (r % 2 == 1) drawRect(xs, ry, w, rowH, withAlpha(col::stripe, openT));
        if (it.kind == Kind::Header) {
            drawRect(xs + pad, ry + rowH * 0.5f, w - 2 * pad, 0.0012f, withAlpha(col::muted, openT));
            if (!it.label.empty()) {
                std::string h = it.label;
                for (char& c : h) c = char(toupper(uint8_t(c)));
                drawRect(xs + w * 0.5f - 0.0042f * float(h.size()) * s - 0.006f, ry + rowH * 0.18f, 0.0084f * float(h.size()) * s + 0.012f, rowH * 0.64f, withAlpha(col::panel, openT));
                text(h, xs + w * 0.5f, ty + 0.001f, 0.0125f * s, withAlpha(col::gold, openT), 1, false);
            }
            continue;
        }
        const uint32_t tc = withAlpha(sel ? 0xFFFFFFFF : (it.kind == Kind::Info ? col::dim : col::text), openT);
        text(it.label, xs + pad + (sel ? 0.004f : 0.f), ty, 0.0165f * s, tc, 0);
        const float rx = xs + w - pad;
        switch (it.kind) {
        case Kind::Toggle: {
            const float tw = 0.022f * s, thh = rowH * 0.46f, tx = rx - tw, tyy = ry + (rowH - thh) * 0.5f;
            drawRect(tx, tyy, tw, thh, withAlpha(*it.b ? 0x3CE0A055 : col::trackOff, openT));
            const float kx = *it.b ? tx + tw - thh : tx;
            drawRect(kx, tyy, thh, thh, withAlpha(*it.b ? col::mint : col::muted, openT));
            break;
        }
        case Kind::Int: case Kind::Float: case Kind::List: {
            const std::string v = valueText(it);
            text(sel ? "<  " + v + "  >" : v, rx, ty, 0.0155f * s, withAlpha(sel ? col::gold : col::dim, openT), 2);
            break;
        }
        case Kind::Link: {
            const std::string v = valueText(it);
            text(v.empty() ? ">" : v + "  >", rx, ty, 0.0155f * s, withAlpha(sel ? col::pink : col::muted, openT), 2);
            break;
        }
        case Kind::Info: text(valueText(it), rx, ty, 0.0155f * s, withAlpha(col::mint, openT), 2); break;
        default: break;
        }
    }
    // scrollbar
    if (n > kRowsVisible) {
        const float bhh = rowH * kRowsVisible, frac = float(kRowsVisible) / float(n);
        const float by = y + bhh * float(pg.scroll) / float(n);
        drawRect(xs + w - 0.0025f * s, y, 0.0025f * s, bhh, withAlpha(0xFFFFFF1A, openT));
        drawRect(xs + w - 0.0025f * s, by, 0.0025f * s, bhh * frac, withAlpha(col::pink, openT));
    }
    y += rowH * float(std::max(1, shown));

    // Description
    if (n && !pg.items[pg.sel].desc.empty()) {
        const std::vector<std::string> lines = wrap(pg.items[pg.sel].desc, size_t(52), 3);
        const float lh = 0.019f * s, dh = 0.012f * s + lh * float(lines.size());
        y += 0.005f;
        drawRect(xs, y, w, dh, withAlpha(col::desc, openT));
        drawRect(xs, y, w, 0.0015f, withAlpha(col::pink, openT * 0.8f));
        for (size_t l = 0; l < lines.size(); ++l) text(lines[l], xs + pad, y + 0.006f * s + lh * float(l), 0.0135f * s, withAlpha(col::dim, openT), 0, false);
        y += dh;
    }
    // Footer
    const float fh = 0.024f * s;
    drawRect(xs, y, w, fh, withAlpha(col::footer, openT));
    text("Arrows / Numpad  -  Enter select  -  Backspace back", xs + w * 0.5f, y + fh * 0.18f, 0.0115f * s, withAlpha(col::muted, openT), 1, false);
}

// =====================================================================================================================
// Features
// =====================================================================================================================
// ---- Player ----
bool s_god = false, s_invisible = false, s_neverWanted = false, s_noRagdoll = false, s_infAmmo = false;
int s_wanted = 0;
double g_playerNext = 0;
bool g_godOwned = false;

// ---- Superpowers ----
bool s_flight = false, s_speed = false, s_jump = false, s_strength = false, s_iron = false, s_hud = true, s_boom = true;
float s_flySpeed = 25.f, s_speedMult = 2.5f, s_jumpPower = 18.f, s_power = 60.f, s_slowmoSpeed = 0.3f;
int k_fly = 11, k_push = 11, k_wave = 11, k_bolt = 11, k_time = 11;  // no keys unless picked in the menu
bool g_flying = false, g_slowmo = false, g_jumpWas = false, g_jumpPending = false, g_meleeWas = false;
Vector3 g_flyVel{};
double g_protectUntil = 0, g_jumpAt = 0, g_meleeHitAt = -1, g_ironNext = 0;
bool g_invOwned = false, g_ragOwned = false;
const char* g_flash = nullptr;
double g_flashAt = -100;
void flash(const char* t) { g_flash = t; g_flashAt = g_now; }

// ---- Vehicles ----
bool s_spawnInside = true, s_vehGod = false, s_autoFix = false;
int k_boost = 11;  // none unless picked
float s_boostSpeed = 50.f;
double g_vehNext = 0;

// ---- World ----
int s_hour = 12, s_weather = 0, s_gravity = 0, s_gameSpeed = 0;
bool s_freezeClock = false, s_keepWeather = false;
double g_weatherNext = 0;
const std::vector<std::string> kWeatherIds = {"am_sunny", "am_clear", "am_scattered_clouds", "am_clouds", "am_overcast", "am_haze",
    "am_misty", "am_fog", "am_seafog", "am_drizzle", "am_rain", "am_heavyrain", "am_thunder", "am_thunder_lightning", "am_thunder_storm",
    "am_tropical_storm", "am_hurricane", "sandstorm"};
const std::vector<std::string> kWeatherNames = {"Sunny", "Clear", "Scattered Clouds", "Cloudy", "Overcast", "Haze", "Misty", "Fog",
    "Sea Fog", "Drizzle", "Rain", "Heavy Rain", "Thunder", "Thunder & Lightning", "Thunderstorm", "Tropical Storm", "Hurricane", "Sandstorm"};
const std::vector<std::string> kGravityNames = {"Normal", "Low", "Very Low", "Zero"};
const std::vector<std::string> kGameSpeedNames = {"Normal", "x0.75", "x0.5", "x0.25"};
const float kGameSpeeds[] = {1.f, 0.75f, 0.5f, 0.25f};

// ---- Settings ----
int s_openKey = 0;

// Camera rotation units (GTA VI: radians on most builds), learned like Kerosene does.
int g_units = 0, g_degVotes = 0, g_radVotes = 0;
Vector3 dirFrom(Vector3 rot, bool degrees) {
    const float k = degrees ? 0.01745329252f : 1.0f;
    const float px = rot.x * k, yz = rot.z * k;
    return vec(-std::sin(yz) * std::cos(px), std::cos(yz) * std::cos(px), std::sin(px));
}
void learnUnits() {
    if (g_units != 0 || !CAM::IS_GAMEPLAY_CAM_RENDERING()) return;
    const Ped p = me();
    if (!p.valid()) return;
    const Vector3 cam = CAM::GET_GAMEPLAY_CAM_COORD(), rot = CAM::GET_GAMEPLAY_CAM_ROT(2);
    Vector3 t = pos(p);
    t.z += 0.4f;
    const Vector3 d = norm(sub(t, cam));
    const float dd = dot(dirFrom(rot, true), d), dr = dot(dirFrom(rot, false), d);
    if (std::fabs(dd - dr) < 0.4f) return;
    if (dd > 0.8f && dd > dr) ++g_degVotes;
    if (dr > 0.8f && dr > dd) ++g_radVotes;
    if (g_degVotes >= 12 && g_degVotes > g_radVotes * 4) { g_units = 1; logLine("camera rotations are degrees"); }
    if (g_radVotes >= 12 && g_radVotes > g_degVotes * 4) { g_units = 2; logLine("camera rotations are radians"); }
}
Vector3 camRot() { return CAM::GET_GAMEPLAY_CAM_ROT(2); }
Vector3 camForward() { return dirFrom(camRot(), g_units == 1); }
float camYawRad() { const float z = camRot().z; return g_units == 1 ? z * 0.01745329252f : z; }

// ---- nearby entities (the game's own managed array, as Kerosene reads it) ----
bool readablePtr(uint64_t p, size_t n) {
    if (p < 0x10000 || p + n < p) return false;
    MEMORY_BASIC_INFORMATION mi;
    for (uint64_t q = p & ~0xFFFull; q < p + n; q += 0x1000)
        if (!VirtualQuery(reinterpret_cast<void*>(q), &mi, sizeof(mi)) || mi.State != MEM_COMMIT ||
            (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(mi.Protect & 0xEE))
            return false;
    return true;
}
template <typename Fill>
void scanManaged(Fill fill, std::vector<Entity>& out, size_t max) {
    alignas(16) uint64_t buf[8] = {};
    fill(reinterpret_cast<Any>(buf));
    const uint64_t arr = buf[0];
    if (!readablePtr(arr, 0x30)) return;
    const uint64_t* q = reinterpret_cast<const uint64_t*>(arr);
    const uint64_t count = q[2];
    if (count == 0 || count > 512 || !readablePtr(arr + 0x28, size_t(count) * 16)) return;
    for (uint64_t i = 0; i < count && out.size() < max; ++i) {
        Entity e;
        e.a = q[5 + i * 2];
        e.b = q[6 + i * 2];
        if (e.valid()) out.push_back(e);
    }
}
struct Near { Entity e; Vector3 at; float d; };
std::vector<Near> around(Vector3 c, float radius) {
    std::vector<Entity> raw;
    const Ped self = me();
    scanManaged([&](Any b) { PED::GET_PED_NEARBY_PEDS(self, b, -1); }, raw, 48);
    scanManaged([&](Any b) { PED::GET_PED_NEARBY_VEHICLES(self, b); }, raw, 80);
    const Vehicle mine = myVehicle();
    std::vector<Near> out;
    for (const Entity& e : raw) {
        if (e == self || e == mine || !ENTITY::DOES_ENTITY_EXIST(e)) continue;
        if (ENTITY::IS_ENTITY_A_PED(e) && PED::IS_PED_A_PLAYER(e)) continue;
        bool dup = false;
        for (const Near& n : out) if (n.e == e) { dup = true; break; }
        if (dup) continue;
        const Vector3 p = pos(e);
        const float d = len(sub(p, c));
        if (d <= radius) out.push_back({e, p, d});
    }
    return out;
}
void push(const Entity& e, float fx, float fy, float fz) {
    ENTITY::APPLY_FORCE_TO_ENTITY(e, 1, vec(fx, fy, fz), vec(0, 0, 0), 0, FALSE, TRUE, TRUE, FALSE, TRUE);
}
void pushAway(const Near& n, Vector3 c, float radius, float strength, float up) {
    float dx = n.at.x - c.x, dy = n.at.y - c.y;
    const float l = std::sqrt(dx * dx + dy * dy);
    if (l < 0.05f) { dx = 0.f; dy = 1.f; } else { dx /= l; dy /= l; }
    const float k = strength * (1.f - 0.5f * std::min(1.f, n.d / std::max(radius, 0.1f)));
    push(n.e, dx * k, dy * k, k * up);
}

// ---- protection (invincible + no ragdoll) for jumps, landings and blasts ----
void protect(double seconds) {
    const Ped p = me();
    if (!p.valid()) return;
    g_protectUntil = std::max(g_protectUntil, g_now + seconds);
    ENTITY::SET_ENTITY_INVINCIBLE(p, TRUE);
    PED::SET_PED_CAN_RAGDOLL(p, FALSE);
    g_invOwned = g_ragOwned = true;
}
void releaseProtection() {
    const Ped p = me();
    if (p.valid()) {
        if (g_invOwned && !s_god) ENTITY::SET_ENTITY_INVINCIBLE(p, FALSE);
        if (g_ragOwned && !s_noRagdoll) PED::SET_PED_CAN_RAGDOLL(p, TRUE);
    }
    g_invOwned = g_ragOwned = false;
}

// What the hero you play adds to the powers (extras.inc)
namespace fun { bool post(std::function<void()> f, size_t most); bool heroStrong(); bool heroJumps(); bool heroFlies(); float heroSpeed(); float flyMul(); void off(); }
bool heroStrong() { return fun::heroStrong(); }
bool heroJumps() { return fun::heroJumps(); }
bool heroFlies() { return fun::heroFlies(); }
float heroSpeed() { return fun::heroSpeed(); }
float heroFlyMul() { return fun::flyMul(); }

// ---- Flight ----
void startFlying() {
    const Ped p = me();
    if (!p.valid() || inVehicle(p) || ENTITY::IS_ENTITY_DEAD(p)) return;
    g_flying = true;
    g_flyVel = vec(0, 0, 0);
    ENTITY::SET_ENTITY_HAS_GRAVITY(p, FALSE);
    protect(1.0);
    if (!inAir(p)) {  // on the ground the walk animation owns the velocity: lift off first
        const Vector3 at = pos(p);
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, vec(at.x, at.y, at.z + 1.5f), FALSE, FALSE, FALSE, -1.0f);
        g_flyVel = vec(0, 0, 4.f);
    }
    flash("UP, UP AND AWAY");
}
void stopFlying() {
    if (!g_flying) return;
    g_flying = false;
    const Ped p = me();
    if (p.valid()) { ENTITY::SET_ENTITY_HAS_GRAVITY(p, TRUE); protect(4.0); }
}
void tickFlight(const Ped& p, float dt) {
    if (!g_flying) return;
    if (!(s_flight || heroFlies()) || inVehicle(p) || ENTITY::IS_ENTITY_DEAD(p)) { stopFlying(); return; }
    ENTITY::SET_ENTITY_HAS_GRAVITY(p, FALSE);
    PED::SET_PED_CAN_RAGDOLL(p, FALSE);
    g_protectUntil = std::max(g_protectUntil, g_now + 0.5);
    const bool keys = g_powerKeysOk;
    auto k = [&](int vk) { return keys && ((GetAsyncKeyState(vk) & 0x8000) || keyDown(vk)); };
    const Vector3 f = camForward();
    const float yaw = camYawRad();
    const Vector3 right = vec(std::cos(yaw), std::sin(yaw), 0.f);
    float fw = (k('W') ? 1.f : 0.f) - (k('S') ? 1.f : 0.f);
    float rt = (k('D') ? 1.f : 0.f) - (k('A') ? 1.f : 0.f);
    float up = (k(VK_SPACE) ? 1.f : 0.f) - (k(VK_CONTROL) ? 1.f : 0.f);
    if (g_pad.thumbLY || g_pad.thumbLX) {  // a pad: left stick moves, A up, B down, RB fast
        const float ly = float(g_pad.thumbLY) / 32767.f, lx = float(g_pad.thumbLX) / 32767.f;
        if (std::fabs(ly) > 0.2f) fw = ly;
        if (std::fabs(lx) > 0.2f) rt = lx;
    }
    if (!g_open && g_getPad) { if (padHeld(PAD_A)) up = 1.f; if (padHeld(PAD_B)) up = -1.f; }
    const float sp = s_flySpeed * heroFlyMul() * ((k(VK_SHIFT) || (!g_open && padHeld(PAD_RB))) ? 3.f : 1.f);
    const Vector3 target = vec((f.x * fw + right.x * rt) * sp, (f.y * fw + right.y * rt) * sp, (f.z * fw) * sp + up * sp * 0.7f);
    const float kk = std::min(1.f, dt * 3.5f);
    g_flyVel = vec(g_flyVel.x + (target.x - g_flyVel.x) * kk, g_flyVel.y + (target.y - g_flyVel.y) * kk, g_flyVel.z + (target.z - g_flyVel.z) * kk);
    ENTITY::SET_ENTITY_VELOCITY(p, g_flyVel);
    if (g_units != 0) ENTITY::SET_ENTITY_HEADING(p, yaw);
}

// ---- Super Speed (Kerosene's run-speed controller, trimmed) ----
struct Boost { Ped ped; float integ = 0, ramp = 0, ground = 0, since = 99; };
Boost g_boost;
bool g_rateSet = false;
void tickSpeed(const Ped& p, float dt) {
    Boost& b = g_boost;
    const float mult = std::max(s_speed ? s_speedMult : 0.f, heroSpeed());
    if (mult <= 0.f || g_flying) {
        if (g_rateSet) PED::SET_PED_MOVE_RATE_OVERRIDE(p, 1.0f);
        g_rateSet = false;
        b.integ = b.ramp = 0;
        return;
    }
    g_rateSet = true;
    if (p != b.ped) { b = Boost{}; b.ped = p; }
    dt = std::max(0.f, std::min(0.1f, dt));
    b.since += dt;
    PED::SET_PED_MOVE_RATE_OVERRIDE(p, 1.15f);
    const Vector3 v = velocity(p);
    const float hs = std::sqrt(v.x * v.x + v.y * v.y);
    const bool air = inAir(p) || PED::IS_PED_JUMPING(p);
    if (air || !PED::IS_PED_ON_FOOT(p) || PED::IS_PED_RAGDOLL(p) || PED::IS_PED_SWIMMING(p) || PED::IS_PED_CLIMBING(p)) {
        b.integ = b.ramp = 0;
        if (air && !g_jumpPending && b.since < 0.6f && hs > b.ground + 0.5f && hs > 0.1f && g_now - g_jumpAt > 1.0) {
            const float k = b.ground / hs;
            ENTITY::SET_ENTITY_VELOCITY(p, vec(v.x * k, v.y * k, v.z));
        }
        return;
    }
    const float base = TASK::IS_PED_SPRINTING(p) ? 7.0f : TASK::IS_PED_RUNNING(p) ? 4.5f : TASK::IS_PED_WALKING(p) ? 1.6f : 0.f;
    if (base <= 0.f || hs < 0.5f * base) { b.integ = b.ramp = 0; b.ground = hs; return; }
    const float target = base * mult;
    b.ground = std::min(hs, target);
    const float ff = (target - base) / 0.8f;
    b.integ = std::max(-ff, std::min(70.f, b.integ + 2.5f * (target - hs) * dt / 0.8f));
    b.ramp = std::min(1.f, b.ramp + dt / 0.3f);
    const float force = std::max(0.f, std::min(70.f, (ff + b.integ) * b.ramp));
    if (force <= 0.f) return;
    const Vector3 fwv = ENTITY::GET_ENTITY_FORWARD_VECTOR(p);
    const float lx = (v.x * fwv.y - v.y * fwv.x) / hs, ly = (v.x * fwv.x + v.y * fwv.y) / hs;
    ENTITY::APPLY_FORCE_TO_ENTITY(p, 1, vec(lx * force, ly * force, 0.f), vec(0, 0, 0), 0, TRUE, TRUE, TRUE, FALSE, TRUE);
    b.since = 0;
}

// ---- Super Jump ----
void tickJump(const Ped& p) {
    const bool j = PED::IS_PED_JUMPING(p) != FALSE;
    if ((s_jump || heroJumps()) && !g_flying && j && !g_jumpWas && PED::IS_PED_ON_FOOT(p)) { g_jumpPending = true; g_jumpAt = g_now; protect(1.5); }
    g_jumpWas = j;
    if (!g_jumpPending) return;
    if (g_now - g_jumpAt > 0.8) { g_jumpPending = false; return; }
    if (ENTITY::IS_ENTITY_IN_AIR(p)) {
        const Vector3 v = velocity(p);
        const float h = 1.0f + s_jumpPower / 40.f;
        ENTITY::SET_ENTITY_VELOCITY(p, vec(v.x * h, v.y * h, s_jumpPower));
        g_jumpPending = false;
        protect(2.0 + s_jumpPower / 8.0);
    }
}

// ---- combat powers ----
void forcePush() {
    const Ped p = me();
    if (!p.valid()) return;
    const Vector3 c = pos(p), f = camForward();
    int hit = 0;
    for (const Near& n : around(c, 30.f)) {
        const Vector3 d = norm(sub(n.at, c));
        if (dot(d, f) < 0.55f) continue;
        const float k = s_power * (1.f - 0.5f * std::min(1.f, n.d / 30.f));
        push(n.e, d.x * k, d.y * k, k * 0.3f + std::max(0.f, d.z) * k);
        ++hit;
    }
    flash(hit ? "FORCE PUSH" : "FORCE PUSH - NOTHING THERE");
}
void shockwave() {
    const Ped p = me();
    if (!p.valid()) return;
    const Vector3 c = pos(p);
    for (const Near& n : around(c, 15.f)) pushAway(n, c, 15.f, s_power * 0.8f, 0.35f);
    if (s_boom) { protect(1.5); FIRE::ADD_EXPLOSION(vec(c.x, c.y, c.z - 6.f), 2, 0.5f, TRUE, TRUE, 1.0f); }
    flash("SHOCKWAVE");
}
void lightning() {
    const Ped p = me();
    if (!p.valid()) return;
    const Vector3 c = pos(p), f = camForward();
    float hx = f.x, hy = f.y;
    const float hl = std::sqrt(hx * hx + hy * hy);
    if (hl < 0.05f) { hx = 0; hy = 1; } else { hx /= hl; hy /= hl; }
    const Vector3 at = vec(c.x + hx * 25.f, c.y + hy * 25.f, c.z);
    MISC::_FORCE_LIGHTNING_FLASH_AT_COORDS(at);
    MISC::FORCE_LIGHTNING_FLASH();
    FIRE::ADD_EXPLOSION(at, 0, 1.0f, TRUE, FALSE, 0.6f);
    for (const Near& n : around(at, 8.f)) pushAway(n, at, 8.f, s_power, 0.5f);
    flash("LIGHTNING STRIKE");
}
void applyTimeScale() {
    MISC::SET_TIME_SCALE(g_slowmo ? s_slowmoSpeed : kGameSpeeds[std::max(0, std::min(3, s_gameSpeed))]);
}
void setSlowmo(bool on) { g_slowmo = on; applyTimeScale(); flash(on ? "BULLET TIME" : "BULLET TIME OFF"); }
void tickStrength(const Ped& p) {
    const bool m = PED::IS_PED_RUNNING_MELEE_TASK(p) != FALSE;
    if ((s_strength || heroStrong()) && m && !g_meleeWas) g_meleeHitAt = g_now + 0.25;
    g_meleeWas = m;
    if (g_meleeHitAt < 0 || g_now < g_meleeHitAt) return;
    g_meleeHitAt = -1;
    const Vector3 c = pos(p), f = ENTITY::GET_ENTITY_FORWARD_VECTOR(p);
    std::vector<Near> lst = around(c, 3.0f);
    const Near* best = nullptr;
    for (const Near& n : lst) {
        if (dot(norm(sub(n.at, c)), f) < 0.3f) continue;
        if (!best || n.d < best->d) best = &n;
    }
    if (!best) return;
    const Vector3 d = norm(sub(best->at, c));
    const float k = s_power * 1.5f;
    push(best->e, d.x * k, d.y * k, k * 0.45f);
    flash("SUPER PUNCH");
}

#include "modesty_core.inc"
#include "outfits.inc"
#include "story.inc"

// ---- Player actions ----
void heal() {
    const Ped p = me();
    if (!exists(p)) return;
    ENTITY::SET_ENTITY_HEALTH(p, ENTITY::GET_ENTITY_MAX_HEALTH(p, FALSE), Entity{}, FALSE, FALSE);
    notify("Healed");
}
void setWanted(int level) {
    const Ped p = me();
    level = std::max(0, std::min(5, level));
    PLAYER::CLEAR_PLAYER_WANTED_LEVEL(p);
    if (level > 0) PLAYER::VI_RAISE_PLAYER_WANTED_LEVEL(p, level);  // it only raises: hence the clear first
}
void neverWantedChanged() {
    const Ped p = me();
    if (s_neverWanted) { PLAYER::SET_MAX_WANTED_LEVEL(0); PLAYER::CLEAR_PLAYER_WANTED_LEVEL(p); }
    else { PLAYER::_SET_DISABLE_PLAYER_WANTED_LEVEL(p, FALSE); PLAYER::SET_MAX_WANTED_LEVEL(5); }
}
void tickPlayer(const Ped& p) {
    if (g_now < g_playerNext) return;
    g_playerNext = g_now + 0.5;  // re-applied twice a second: the game's scripts reset these
    if (s_god || s_iron) { ENTITY::SET_ENTITY_INVINCIBLE(p, TRUE); g_godOwned = true; }
    else if (g_godOwned && g_now >= g_protectUntil && !g_flying) { ENTITY::SET_ENTITY_INVINCIBLE(p, FALSE); g_godOwned = false; }
    if (s_noRagdoll || s_iron) PED::SET_PED_CAN_RAGDOLL(p, FALSE);
    if (s_invisible) ENTITY::SET_ENTITY_VISIBLE(p, FALSE);
    if (s_neverWanted && PLAYER::GET_PLAYER_WANTED_LEVEL(p) > 0) { PLAYER::SET_MAX_WANTED_LEVEL(0); PLAYER::CLEAR_PLAYER_WANTED_LEVEL(p); }
    if (s_infAmmo) WEAPON::SET_PED_INFINITE_AMMO_CLIP(p, TRUE);
}

// ---- Vehicles ----
struct VehEntry { std::string cat, label; uint64_t key; };
std::vector<VehEntry> g_vehicles;
std::string prettyName(const std::string& model) {
    std::string s = model;
    bool up = true;
    for (char& c : s) { if (c == '_') { c = ' '; up = true; continue; } if (up && c >= 'a' && c <= 'z') c = char(c - 32); up = false; }
    return s;
}
void loadVehicles() {
    FILE* f = fopen((g_dir + "Modesty6\\vehicles.txt").c_str(), "r");
    if (!f) f = fopen((g_dir + "Kerosene\\vehicles.txt").c_str(), "r");
    if (!f) f = fopen((g_dir + "Modesty6\\vehicles.txt").c_str(), "r");
    if (!f) { logLine("no vehicles.txt found"); return; }
    char line[1024];
    while (fgets(line, sizeof line, f)) {
        std::string s = trim(line);
        if (s.empty() || s[0] == '#') continue;
        std::vector<std::string> p = split(s, '|');
        if (p.size() < 2) continue;
        VehEntry e{trim(p[0]), prettyName(trim(p[1])), 0};
        if (p.size() >= 3 && p[2].rfind("0x", 0) == 0) e.key = strtoull(p[2].c_str() + 2, nullptr, 16);
        if (p.size() >= 4) for (const std::string& kv : split(p[3], ';')) if (kv.rfind("name=", 0) == 0) e.label = kv.substr(5);
        if (!e.key) e.key = modelKey(trim(p[1]));
        g_vehicles.push_back(e);
    }
    fclose(f);
    logLine("vehicles: %d", int(g_vehicles.size()));
}
Vehicle g_lastSpawned;
void spawnCar(const VehEntry& e) {
    const Ped p = me();
    if (!exists(p)) return;
    const Vector3 at = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(p, vec(0.f, 5.f, 0.5f));
    const float heading = ENTITY::GET_ENTITY_HEADING(p);
    Vehicle v{};
    if (!spawnVehicle(e.key, at, heading, &v) || !v.valid()) { notify("Couldn't spawn " + e.label); return; }
    ENTITY::SET_ENTITY_VISIBLE(v, TRUE);
    if (s_spawnInside) PED::SET_PED_INTO_VEHICLE(p, v, -1);
    if (s_vehGod) ENTITY::SET_ENTITY_INVINCIBLE(v, TRUE);
    g_lastSpawned = v;
    notify("Spawned " + e.label);
}
// ---- Oppressor Mk2 (a converted model in mods\loose\modesty6-mk2, made on the player's own PC from their own GTA V) ----
// The model takes the place of the Pulsebike's, so any Pulsebike is a Mk2 while those files are there. Here: hover, boost, rockets,
// with the fighter jet's own engine effects and rockets.
const char* const kMk2Model = "pulsebike";
bool mk2Installed() { return GetFileAttributesA((g_dir + "loose\\modesty6-mk2\\stream\\pulsebike_hi.zft").c_str()) != INVALID_FILE_ATTRIBUTES; }
struct Mk2 {
    Vehicle v;
    bool on = false, boost = false;
    Vector3 vel{};
    float yaw = 0, turn = 0, yawRate = 0, roll = 0, pitch = 0, thrust = 0, boostGlow = 0;
    double checkAt = 0, fireAt = 0, lockFrom = 0, wheelsAt = 0, lockAt = 0, bornAt = 0;
    int side = 0, wheelTries = 0;
    Vehicle lock;
    float step = 0.03f;  // the time between ticks, evened out
    int burner = 0, exhaust = 0, tips[2] = {0, 0};  // the running effects (0: none)
    double fxAt = 0;
    int sets = 0, ticks = 0;  // for the log
    float offSum = 0;
    bool told = false;
} g_mk2;
typedef void (*DrawPolyFn)(const float*, int, uint32_t);
typedef void (*DrawLineFn)(float, float, float, float, float, uint32_t);
typedef int (*GetPartsFn)(Vehicle, uint32_t*, int);
typedef BOOL (*RemovePartFn)(Vehicle, uint32_t);
DrawPolyFn g_drawPoly = nullptr;
DrawLineFn g_drawLine = nullptr;
GetPartsFn g_getParts = nullptr;
RemovePartFn g_removePart = nullptr;
void mk2Functions() {
    static bool done = false;
    if (done) return;
    done = true;
    HMODULE h = GetModuleHandleW(L"ViceHook.dll");
    if (!h) return;
    g_drawPoly = reinterpret_cast<DrawPolyFn>(reinterpret_cast<void*>(GetProcAddress(h, "drawPoly")));
    g_drawLine = reinterpret_cast<DrawLineFn>(reinterpret_cast<void*>(GetProcAddress(h, "drawLine")));
    g_getParts = reinterpret_cast<GetPartsFn>(reinterpret_cast<void*>(GetProcAddress(h, "getVehicleParts")));
    g_removePart = reinterpret_cast<RemovePartFn>(reinterpret_cast<void*>(GetProcAddress(h, "removeVehiclePart")));
}
// The game's own particle effects. The two that start one have no name in ViceHook's list; the arguments are those the game's scripts
// pass (story000: 0x5841BD5608DDAE5F(effect, entity, offset, rotation, scale, 0, 0, 0, 1, 0)).
int startFx(Hash effect, Entity on, Vector3 offset, Vector3 rot, float scale) {
    GRAPHICS::USE_PARTICLE_FX_ASSET(int(joaat("veh_core")));
    return vh::invoke<int>(0x5841BD5608DDAE5Full, effect, on, offset, rot, scale, 0.f, 0.f, 0.f, TRUE, 0);
}
void stopFx(int& fx) {
    if (fx && GRAPHICS::DOES_PARTICLE_FX_LOOPED_EXIST(fx)) GRAPHICS::STOP_PARTICLE_FX_LOOPED(fx, FALSE);
    fx = 0;
}
void mk2StopFx() { stopFx(g_mk2.burner); stopFx(g_mk2.exhaust); stopFx(g_mk2.tips[0]); stopFx(g_mk2.tips[1]); }
// What the Lazer's entry in the game's vfxvehicleinfo names: the afterburner with its "throttle", the jet exhaust, the wingtip trails.
void mk2Fx(Vehicle v, float speed) {
    static int say = 3;
    const bool look = g_now >= g_mk2.fxAt;
    if (look) {
        g_mk2.fxAt = g_now + 0.5;
        const Hash core = joaat("veh_core");
        if (!STREAMING::HAS_NAMED_PTFX_ASSET_LOADED(core)) STREAMING::REQUEST_NAMED_PTFX_ASSET(core);
    }
    auto keep = [&](int& fx, bool want, const char* name, Vector3 at, float scale) {
        if (!want) { stopFx(fx); return; }
        if (!look || (fx && GRAPHICS::DOES_PARTICLE_FX_LOOPED_EXIST(fx))) return;
        fx = startFx(joaat(name), v, at, vec(0, 0, 0), scale);
        if (say > 0) { --say; logLine("mk2: %s started: %d, running %s", name, fx, fx && GRAPHICS::DOES_PARTICLE_FX_LOOPED_EXIST(fx) ? "yes" : "no"); }
    };
    const Vector3 nozzle = vec(0.f, -1.05f, -0.215f);  // just inside the model's pipe: it ends at y -1.14 and is 0.23 m wide
    const float throttle = std::min(1.f, 0.2f + g_mk2.thrust * 0.4f + g_mk2.boostGlow * 0.4f);  // never out: a weak flame at idle
    keep(g_mk2.exhaust, true, "veh_plane_exhaust_jet", nozzle, 0.3f);
    keep(g_mk2.burner, true, "veh_plane_afterburner", nozzle, 0.29f);
    if (g_mk2.burner) {
        GRAPHICS::SET_PARTICLE_FX_LOOPED_EVOLUTION(g_mk2.burner, int(joaat("throttle")), throttle, TRUE);
        GRAPHICS::SET_PARTICLE_FX_LOOPED_SCALE(g_mk2.burner, 0.23f + 0.06f * std::min(1.f, g_mk2.thrust) + 0.04f * g_mk2.boostGlow);
    }
    const bool fast = speed > (g_mk2.tips[0] ? 45.f : 55.f);
    keep(g_mk2.tips[0], fast, "veh_plane_wingtip", vec(-0.6f, -0.9f, 0.05f), 0.5f);
    keep(g_mk2.tips[1], fast, "veh_plane_wingtip", vec(0.6f, -0.9f, 0.05f), 0.5f);
}

// The bike it is built on has wheels; the Mk2 has none.
void mk2Wheels(Vehicle v) {
    if (!g_getParts || !g_removePart || g_mk2.wheelTries >= 4 || g_now < g_mk2.wheelsAt) return;
    g_mk2.wheelsAt = g_now + 0.4;
    ++g_mk2.wheelTries;
    static std::set<uint32_t> wheels;
    if (wheels.empty()) {
        char n[64];
        for (const char* kind : {"street", "custom", "sports", "classic", "offroad", "bicycle"})
            for (int i = 1; i <= 12; ++i) { snprintf(n, sizeof n, "rim_motorbike_%s_%03d", kind, i); wheels.insert(joaat(n)); }
        for (const char* t : {"tyre_motorbike_%03d", "tyre_motorbike_american_%03d", "tyre_motorbike_offroad_%03d", "tyre_motorbike_street_%03d", "tyre_motorbike_sports_%03d"})
            for (int i = 1; i <= 12; ++i) { snprintf(n, sizeof n, t, i); wheels.insert(joaat(n)); }
    }
    uint32_t parts[256];
    const int n = std::min(256, g_getParts(v, parts, 256));
    int seen = 0, off = 0;
    std::string list;
    for (int i = 0; i < n; ++i) {
        char b[12];
        snprintf(b, sizeof b, " %08X", parts[i]);
        list += b;
        if (wheels.count(parts[i])) { ++seen; if (g_removePart(v, parts[i])) ++off; }
    }
    logLine("mk2: try %d: %d parts, %d of them wheels, %d taken off", g_mk2.wheelTries, n, seen, off);
    if (g_mk2.wheelTries == 1) for (size_t i = 0; i < list.size(); i += 400) logLine("mk2: parts%s", list.substr(i, 400).c_str());
    if (n >= 0 && seen == 0) g_mk2.wheelTries = 4;
}

void mk2Release() {
    if (!g_mk2.on) return;
    g_mk2.on = false;
    mk2StopFx();
    const Vehicle v = g_mk2.v;
    if (exists(v)) {
        VEHICLE::SET_VEHICLE_GRAVITY(v, TRUE);
        const float h = ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(v, FALSE);
        if (h < 3.5f) {  // parked standing on its fins: it has no wheels to stand on
            const Vector3 at = pos(v);
            const float unit = g_units == 1 ? 57.2957795f : 1.f;
            ENTITY::SET_ENTITY_VELOCITY(v, vec(0, 0, 0));
            ENTITY::SET_ENTITY_ROTATION(v, vec(0, 0, g_mk2.yaw * unit), 2, TRUE);
            ENTITY::SET_ENTITY_COORDS_NO_OFFSET(v, vec(at.x, at.y, at.z - h + 0.62f), FALSE, FALSE, FALSE, -1.0f);
            ENTITY::FREEZE_ENTITY_POSITION(v, TRUE);
        }
    }
    const Ped p = me();
    if (p.valid()) PED::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(p, 0);
    protect(4.0);
}
void spawnMk2() {
    if (!mk2Installed()) { notify("Mk2 model files are missing (mods\\loose\\modesty6-mk2)"); return; }
    const VehEntry e{"", "Oppressor Mk2", modelKey(kMk2Model)};
    fun::post([e] { spawnCar(e); }, 200);
}
float wrapPi(float a) { a = std::fmod(a, 6.2831853f); return a > 3.14159265f ? a - 6.2831853f : a < -3.14159265f ? a + 6.2831853f : a; }

// The fighter jet's (lazer's) own rocket: its launchers use the weapon vehicle_weapon_missile_turret with the setup 0x750A50D2,
// the one that loads w_ammo_jet_rocket_01 (weapon_metadata.rpf, vehicleweapons).
constexpr Hash kJetLauncher = 0x750A50D2;
const Hash kJetRocketIds[] = {kJetLauncher, 0x45EAE10D, 0x2EC9D476};
struct JetRocket { bool on = false, seen = false; double at = 0; Vehicle target; Hash id = 0; float pace = 0; Vector3 way{}; bool clear = false; } g_jet;
bool findJetRocket(const Ped& p, Vector3* where, Entity* what) {
    for (Hash id : kJetRocketIds) {
        if (g_jet.id && id != g_jet.id) continue;
        alignas(16) float c[8] = {};
        alignas(16) Entity e[2] = {};
        if (!MISC::GET_PROJECTILE_OF_PROJECTILE_TYPE_WITHIN_DISTANCE(p, id, 400.f, reinterpret_cast<Any>(c), reinterpret_cast<Any>(e), FALSE, FALSE)) continue;
        *where = vec(c[0], c[1], c[2]);
        *what = e[0];
        if (!g_jet.id) { g_jet.id = id; logLine("mk2: the jet's rocket flies (type %08X, entity %s)", unsigned(id), e[0].valid() ? "yes" : "no"); }
        return true;
    }
    return false;
}
void fireMk2(const Ped& p, Vehicle v, const Vector3& from, const Vector3& to, Vehicle target) {
    // the same arguments the game's own scripts pass
    MISC::SHOOT_SINGLE_BULLET_BETWEEN_COORDS_IGNORE_ENTITY_NEW(from, to, 100, TRUE, kJetLauncher, p, TRUE, -1.0f, v, TRUE, TRUE, FALSE, Entity{});
    static bool told = false;
    if (!told) { told = true; logLine("mk2: first shot of the jet's launcher (%08X)", unsigned(kJetLauncher)); }
    g_jet.on = true; g_jet.seen = false; g_jet.clear = false; g_jet.at = g_now; g_jet.target = target;
}
void guideJetRocket(const Ped& p) {
    if (!g_jet.on) return;
    Vector3 at;
    Entity e;
    if (findJetRocket(p, &at, &e)) {
        g_jet.seen = true;
        if (e.valid() && exists(e)) {
            const Vehicle mine = myVehicle();
            if (!g_jet.clear && mine.valid()) { g_jet.clear = true; ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(e, mine, FALSE); ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(mine, e, FALSE); }
            const Vector3 go = velocity(e);
            const float sp = std::max(len(go), g_jet.pace);  // always faster than the bike was
            Vector3 d = len(go) > 15.f ? norm(go) : g_jet.way;
            if (g_jet.target.valid() && exists(g_jet.target)) {  // and bent towards the locked vehicle
                const Vector3 to = norm(sub(pos(g_jet.target), at));
                if (dot(to, d) > 0.f) d = norm(vec(d.x + (to.x - d.x) * 0.5f, d.y + (to.y - d.y) * 0.5f, d.z + (to.z - d.z) * 0.5f));
            }
            ENTITY::SET_ENTITY_VELOCITY(e, vec(d.x * sp, d.y * sp, d.z * sp));
        }
        if (g_now - g_jet.at > 8.0) g_jet.on = false;
        return;
    }
    if (g_jet.seen || g_now - g_jet.at > 0.6) g_jet.on = false;
}
bool onScreen(Vector3 w, float* x, float* y) {
    alignas(16) float sx[4] = {-1, 0, 0, 0}, sy[4] = {-1, 0, 0, 0};
    if (!GRAPHICS::GET_SCREEN_COORD_FROM_WORLD_COORD(w, reinterpret_cast<Any>(sx), reinterpret_cast<Any>(sy))) return false;
    *x = sx[0]; *y = sy[0];
    return std::isfinite(*x) && std::isfinite(*y) && *x > 0.f && *x < 1.f && *y > 0.f && *y < 1.f;
}
// The sight: an open square in the middle of the screen. With a vehicle near it, a second one closes in on that vehicle (locking), then
// turns into a red diamond on it (locked) with the distance. aiming 0..1: how far the lock has got.
constexpr double kLockTime = 0.7;
void mk2Sight(bool have, Vector3 target, float dist, float aiming, float ready) {
    if (!g_drawLine || g_open) return;
    const float a = 0.5625f;  // 16:9: x is wider than y
    auto line = [&](float x0, float y0, float x1, float y1, float w, uint32_t c) {
        g_drawLine(x0, y0, x1, y1, w + 0.0022f, (c & 0xFFu) / 3u);  // a dark edge, to be read against the sky
        g_drawLine(x0, y0, x1, y1, w, c);
    };
    auto square = [&](float x, float y, float h, float corner, float w, uint32_t c) {  // only its corners: corner 0..1 of a half side
        for (int sx = -1; sx <= 1; sx += 2) for (int sy = -1; sy <= 1; sy += 2) {
            line(x + sx * h * a, y + sy * h, x + sx * h * a * (1.f - corner), y + sy * h, w, c);
            line(x + sx * h * a, y + sy * h, x + sx * h * a, y + sy * h * (1.f - corner), w, c);
        }
    };
    const uint32_t white = 0xF2F6FFE0u, amber = 0xFFC247F0u, red = 0xFF3B30FFu;
    const bool locked = have && aiming >= 1.f;
    const uint32_t c = locked ? red : white;
    square(0.5f, 0.5f, 0.030f, 0.45f, 0.0022f, c);
    line(0.5f - 0.0016f * a, 0.5f, 0.5f + 0.0016f * a, 0.5f, 0.0030f, c);
    if (ready < 1.f) line(0.5f - 0.030f * a, 0.538f, 0.5f + (-0.030f + 0.060f * ready) * a, 0.538f, 0.0022f, amber);  // reloading
    float x, y;
    if (!have || !onScreen(target, &x, &y)) return;
    char t[40];
    if (!locked) {
        const float e = aiming * aiming * (3.f - 2.f * aiming), h = 0.075f - 0.045f * e;
        square(0.5f + (x - 0.5f) * e, 0.5f + (y - 0.5f) * e, h, 0.35f, 0.0022f, amber);
        drawText("LOCKING", x, y + 0.040f, 0.015f, amber, 1);
        return;
    }
    const float d = 0.024f;
    line(x, y - d, x + d * a, y, 0.0028f, red); line(x + d * a, y, x, y + d, 0.0028f, red);
    line(x, y + d, x - d * a, y, 0.0028f, red); line(x - d * a, y, x, y - d, 0.0028f, red);
    square(x, y, 0.034f, 0.3f, 0.0022f, red);
    snprintf(t, sizeof t, "LOCKED  %.0f m", dist);
    drawText(t, x, y + 0.042f, 0.016f, red, 1);
}

void tickMk2(const Ped& p, float dt) {
    mk2Functions();
    const Vehicle v = myVehicle();
    if (g_mk2.on && (!v.valid() || !(v == g_mk2.v) || ENTITY::IS_ENTITY_DEAD(p))) mk2Release();
    if (!v.valid()) return;
    if (!g_mk2.on) {
        if (g_now < g_mk2.checkAt) return;
        g_mk2.checkAt = g_now + 0.25;
        if (g_units == 0 || !mk2Installed() || vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, v) != modelKey(kMk2Model)) return;
        const Vector3 f = ENTITY::GET_ENTITY_FORWARD_VECTOR(v);
        ENTITY::FREEZE_ENTITY_POSITION(v, FALSE);
        g_mk2 = Mk2{};
        g_mk2.on = true;
        g_mk2.v = v;
        g_mk2.vel = velocity(v);
        g_mk2.yaw = std::atan2(-f.x, f.y);
        g_mk2.bornAt = g_now;
        VEHICLE::SET_VEHICLE_ENGINE_ON(v, TRUE, TRUE, FALSE);
        PED::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(p, 1);
        logLine("mk2: flying");
        notify("Mk2: W/S fly, A/D turn, SPACE climb, CTRL down, SHIFT boost, tap E rocket");
    }
    mk2Wheels(v);
    // the ticks come unevenly (and about 12 a second at a low frame rate): turn by an evened time, or the turning jerks
    g_mk2.step += (dt - g_mk2.step) * 0.15f;
    dt = g_mk2.step;
    const bool keys = g_powerKeysOk;
    auto k = [&](int vk) { return keys && ((GetAsyncKeyState(vk) & 0x8000) || keyDown(vk)); };
    float fw = (k('W') ? 1.f : 0.f) - (k('S') ? 0.6f : 0.f), turn = (k('A') ? 1.f : 0.f) - (k('D') ? 1.f : 0.f);
    float up = (k(VK_SPACE) ? 1.f : 0.f) - (k(VK_CONTROL) ? 1.f : 0.f);
    bool boost = k(VK_SHIFT), fire = InterlockedExchange(&g_tapsE, 0) > 0 && keys;
    if (!g_open && g_getPad) {  // left stick flies and turns, A up, X down, LB boost, RB rockets
        auto curve = [](float x) { const float a = std::max(0.f, (std::fabs(x) - 0.15f) / 0.85f); return (x < 0 ? -1.f : 1.f) * a * (0.4f + 0.6f * a); };
        const float ly = curve(float(g_pad.thumbLY) / 32767.f), lx = curve(float(g_pad.thumbLX) / 32767.f);
        if (ly != 0.f) fw = ly;
        if (lx != 0.f) turn = -lx;
        if (padHeld(PAD_A)) up = 1.f;
        if (padHeld(PAD_X)) up = -1.f;
        boost |= padHeld(0x0100);
        fire |= padPressed(PAD_RB);
    }
    if (boost && fw < 0.2f) fw = 1.f;
    // The Pulsebike's engine under it heard W too and screamed at full revs with no wheels to turn, and its steering pulled against ours: the
    // flying keys are kept from the game, and the engine gets a third of the throttle, for its sound.
    if (g_blockKey && !g_open && keys) for (int vk : {int('W'), int('A'), int('S'), int('D'), VK_SPACE, VK_CONTROL, VK_LCONTROL, VK_SHIFT, VK_LSHIFT}) g_blockKey(vk);
    PAD::SET_CONTROL_VALUE_NEXT_FRAME(0, joaat("INPUT_VEH_ACCELERATE"), 0.12f + 0.2f * g_mk2.thrust);
    g_mk2.boost = boost;
    auto ease = [&](float& x, float to, float rate) { x += (to - x) * (1.f - std::exp(-rate * dt)); };
    // the throttle spools up and down like a jet's, it isn't on or off
    ease(g_mk2.thrust, std::max(0.f, fw), fw > g_mk2.thrust ? 1.8f : 1.3f);
    ease(g_mk2.boostGlow, boost ? 1.f : 0.f, boost ? 3.f : 1.8f);
    Vector3& c = g_mk2.vel;
    const float going = std::sqrt(c.x * c.x + c.y * c.y);
    ease(g_mk2.turn, turn, turn != 0.f ? 5.f : 6.f);  // the stick itself eases, then the bike follows it
    ease(g_mk2.yawRate, g_mk2.turn * (1.5f - 0.7f * std::min(1.f, going / 70.f)), 4.f);
    // The steering has a heading of its own, which the speed follows and the bike is held to. Spinning the bike alone isn't enough: at speed
    // the game's bike physics turns the nose back to where it is going (0.3 of the spin or less came out).
    g_mk2.yaw = wrapPi(g_mk2.yaw + g_mk2.yawRate * dt);
    const Vector3 f = vec(-std::sin(g_mk2.yaw), std::cos(g_mk2.yaw), 0.f);
    const float h = ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(v, FALSE);
    // thrust against drag: the top speed comes from the two, 42 m/s and 90 with the afterburner
    const Vector3 right = vec(f.y, -f.x, 0.f);
    float along = c.x * f.x + c.y * f.y, aside = c.x * right.x + c.y * right.y;
    const float drag = 0.75f, top = 42.f + 48.f * g_mk2.boostGlow;
    const float push = fw < 0.f ? (along > 1.f ? fw * 45.f : fw * 14.f) : g_mk2.thrust * top * drag;
    along += (push - along * drag) * dt;
    if (fw == 0.f && g_mk2.thrust < 0.05f && std::fabs(along) < 0.4f) along = 0.f;
    ease(aside, 0.f, 3.5f);
    const float floorAt = 1.2f;
    float wantZ = up * (14.f + 10.f * g_mk2.boostGlow);
    if (h < floorAt) wantZ = std::max(wantZ, (floorAt - h) * 4.f);
    ease(c.z, wantZ, h < floorAt ? 5.f : 2.2f);
    c.x = f.x * along + right.x * aside;
    c.y = f.y * along + right.y * aside;
    const Vector3 real = velocity(v);
    if (g_now - g_mk2.bornAt > 1.0 && len(c) > 20.f && len(real) < len(c) * 0.25f) {  // hit something: lose the speed, over a few ticks
        c.x += (real.x - c.x) * 0.35f; c.y += (real.y - c.y) * 0.35f; c.z += (real.z - c.z) * 0.35f;
    }
    ease(g_mk2.roll, -g_mk2.yawRate * (0.10f + 0.36f * std::min(1.f, going / 35.f)), 3.f);
    ease(g_mk2.pitch, std::max(-0.4f, std::min(0.4f, c.z / 45.f)) - 0.05f * g_mk2.thrust, 2.5f);
    const float unit = g_units == 1 ? 57.2957795f : 1.f;
    VEHICLE::SET_VEHICLE_GRAVITY(v, FALSE);
    // Set outright only as far as the physics didn't get it there by itself: what it did right isn't jumped.
    const Vector3 nf = ENTITY::GET_ENTITY_FORWARD_VECTOR(v);
    const Vector3 nr = sub(ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(v, vec(1.f, 0.f, 0.f)), pos(v));
    const float yawOff = wrapPi(g_mk2.yaw - std::atan2(-nf.x, nf.y));
    const float pitchOff = g_mk2.pitch - std::asin(std::max(-1.f, std::min(1.f, nf.z)));
    const float rollOff = g_mk2.roll + std::asin(std::max(-1.f, std::min(1.f, nr.z)));
    const float worst = std::max(std::fabs(yawOff), std::max(std::fabs(pitchOff), std::fabs(rollOff)));
    if (worst > 0.012f) { ENTITY::SET_ENTITY_ROTATION(v, vec(g_mk2.pitch * unit, g_mk2.roll * unit, g_mk2.yaw * unit), 2, TRUE); ++g_mk2.sets; }
    ++g_mk2.ticks;
    g_mk2.offSum += std::fabs(yawOff);
    ENTITY::SET_ENTITY_ANGULAR_VELOCITY(v, vec(0.f, 0.f, g_mk2.yawRate));
    if (!g_mk2.told && g_now - g_mk2.bornAt > 25.0) {
        g_mk2.told = true;
        logLine("mk2: flight: %.0f ms a tick, angle set on %d of %d ticks, heading off by %.3f on average, speed asked %.1f real %.1f", dt * 1000.f, g_mk2.sets, g_mk2.ticks, g_mk2.offSum / float(g_mk2.ticks), len(c), len(real));
    }
    ENTITY::SET_ENTITY_VELOCITY(v, c);
    mk2Fx(v, going);
    // rockets: two launchers, homing on the vehicle nearest to where you look
    const Vector3 cam = camForward(), here = pos(v);
    if (g_mk2.lock.valid()) {  // keep the one being locked while it stays near the sight
        const bool there = exists(g_mk2.lock);
        const Vector3 to = there ? sub(pos(g_mk2.lock), here) : Vector3{};
        if (!there || len(to) > 220.f || dot(norm(to), cam) < 0.88f) g_mk2.lock = Vehicle{};
    }
    if (!g_mk2.lock.valid() && g_now >= g_mk2.lockAt) {
        g_mk2.lockAt = g_now + 0.4;
        float best = 0.95f;
        for (const Near& n : around(here, 180.f)) {
            if (n.d < 10.f || !ENTITY::IS_ENTITY_A_VEHICLE(n.e)) continue;
            const float d = dot(norm(sub(n.at, here)), cam);
            if (d > best) { best = d; g_mk2.lock = n.e; g_mk2.lockFrom = g_now; }
        }
    }
    // where the middle of the screen points at
    const Vector3 eye = CAM::GET_GAMEPLAY_CAM_COORD();
    Vector3 aimAt = vec(eye.x + cam.x * 400.f, eye.y + cam.y * 400.f, eye.z + cam.z * 400.f);
    const float skip = len(sub(here, eye)) + 3.f;
    {
        alignas(16) uint64_t hit[4] = {}, where[4] = {}, normal[4] = {}, ent[4] = {};
        const int test = SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(vec(eye.x + cam.x * skip, eye.y + cam.y * skip, eye.z + cam.z * skip), aimAt, 511, v, 7);
        SHAPETEST::GET_SHAPE_TEST_RESULT(test, reinterpret_cast<Any>(hit), reinterpret_cast<Any>(where), reinterpret_cast<Any>(normal), reinterpret_cast<Any>(ent), FALSE);
        if (uint32_t(hit[0]) == 1) {
            const float* w = reinterpret_cast<const float*>(where);
            const Vector3 q = vec(w[0], w[1], w[2]);
            if (std::isfinite(q.x) && std::isfinite(q.y) && std::isfinite(q.z) && len(sub(q, eye)) < 420.f) aimAt = q;
        }
    }
    const bool have = g_mk2.lock.valid();
    const float aiming = have ? float(std::min(1.0, (g_now - g_mk2.lockFrom) / kLockTime)) : 0.f;
    const bool locked = have && aiming >= 1.f;
    const Vector3 lockPos = have ? pos(g_mk2.lock) : Vector3{};
    mk2Sight(have, lockPos, len(sub(lockPos, here)), aiming, std::max(0.f, std::min(1.f, 1.f - float(g_mk2.fireAt - g_now) / 0.6f)));
    if (fire && g_now >= g_mk2.fireAt) {
        g_mk2.fireAt = g_now + 0.6;
        g_mk2.side ^= 1;
        // The rocket starts slower than a boosting bike, which then ran into it: start it as far ahead as the bike gets in a quarter of a
        // second (less with something close in front), and speedRocket keeps it faster than the bike.
        const Vector3 nose = ENTITY::GET_ENTITY_FORWARD_VECTOR(v);
        const float ahead = std::max(3.f, std::min(4.f + going * 0.25f, len(sub(aimAt, here)) * 0.5f));
        const Vector3 from = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(v, vec(g_mk2.side ? 0.45f : -0.45f, ahead, -0.15f));
        const bool front = dot(cam, nose) > 0.3f;
        const Vector3 to = !front ? vec(from.x + nose.x * 300.f, from.y + nose.y * 300.f, from.z + nose.z * 300.f) : locked ? lockPos : aimAt;
        const Vehicle target = locked && front ? g_mk2.lock : Vehicle{};
        g_jet.pace = going + 70.f;
        g_jet.way = norm(sub(to, from));
        fireMk2(p, v, from, to, target);
    }
    guideJetRocket(p);
}
void repairVehicle() {
    const Vehicle v = myVehicle();
    if (!v.valid()) { notify("Get in a vehicle first"); return; }
    VEHICLE::SET_VEHICLE_FIXED(v);
    notify("Vehicle repaired");
}
void flipVehicle() {
    const Vehicle v = myVehicle();
    if (!v.valid()) { notify("Get in a vehicle first"); return; }
    const Vector3 r = ENTITY::GET_ENTITY_ROTATION(v, 2);
    ENTITY::SET_ENTITY_ROTATION(v, vec(0, 0, r.z), 2, TRUE);
}
void boostVehicle() {
    const Vehicle v = myVehicle();
    if (!v.valid()) return;
    VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, std::max(ENTITY::GET_ENTITY_SPEED(v), 0.f) + s_boostSpeed * 0.5f, FALSE);
    flash("NITRO");
}
void tickVehicle() {
    if (g_now < g_vehNext) return;
    g_vehNext = g_now + 0.5;
    const Vehicle v = myVehicle();
    if (!v.valid()) return;
    if (s_vehGod) ENTITY::SET_ENTITY_INVINCIBLE(v, TRUE);
    if (s_autoFix) VEHICLE::SET_VEHICLE_FIXED(v);
}

// ---- Weapons ----
void giveLoadout(int i) {
    static const char* const kSets[] = {"LOADOUT_CHEAT_BASIC_WEAPONS", "LOADOUT_CHEAT_GUNSLINGER_WEAPONS", "LOADOUT_CHEAT_HEAVY_WEAPONS", "LOADOUT_CHEAT_STEALTH_WEAPONS"};
    const Ped p = me();
    if (!exists(p)) return;
    WEAPON::_GIVE_WEAPON_COLLECTION_TO_PED(p, joaat(kSets[i]), joaat("loadout"));
    notify("Weapons given");
}

// ---- Teleport ----
bool groundZ(float x, float y, float* z) {
    alignas(16) float found[4] = {};
    alignas(16) float normal[4] = {};
    if (!MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(vec(x, y, 1000.f), reinterpret_cast<Any>(found), reinterpret_cast<Any>(normal))) return false;
    *z = found[0];
    return std::isfinite(*z);
}
struct TpJob { bool on = false; Entity e; float x = 0, y = 0, lift = 1.f; double until = 0, nextTry = 0; } g_tp;
void teleportTo(float x, float y, float z) {
    const Ped p = me();
    if (!exists(p)) return;
    const Vehicle v = myVehicle();
    const Entity e = v.valid() ? v : p;
    const float lift = v.valid() ? 1.5f : 1.0f;
    if (z != 0.f) {
        STREAMING::REQUEST_COLLISION_AT_COORD(vec(x, y, z));
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(e, vec(x, y, z + lift), FALSE, FALSE, FALSE, -1.0f);
        return;
    }
    // Unknown height: held high up while the ground there loads (checked every few frames, nothing waits)
    ENTITY::FREEZE_ENTITY_POSITION(e, TRUE);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(e, vec(x, y, 400.f), FALSE, FALSE, FALSE, -1.0f);
    g_tp = TpJob{true, e, x, y, lift, g_now + 4.0, g_now + 0.1};
}
void tickTeleport() {
    if (!g_tp.on || g_now < g_tp.nextTry) return;
    g_tp.nextTry = g_now + 0.1;
    STREAMING::REQUEST_COLLISION_AT_COORD(vec(g_tp.x, g_tp.y, 50.f));
    float gz = 0.f;
    const bool found = groundZ(g_tp.x, g_tp.y, &gz);
    if (!found && g_now < g_tp.until) return;
    g_tp.on = false;
    if (!exists(g_tp.e)) return;
    if (found) ENTITY::SET_ENTITY_COORDS_NO_OFFSET(g_tp.e, vec(g_tp.x, g_tp.y, gz + g_tp.lift), FALSE, FALSE, FALSE, -1.0f);
    else { ENTITY::SET_ENTITY_COORDS_NO_OFFSET(g_tp.e, vec(g_tp.x, g_tp.y, 150.f), FALSE, FALSE, FALSE, -1.0f); protect(12.0); }
    ENTITY::FREEZE_ENTITY_POSITION(g_tp.e, FALSE);
    ENTITY::SET_ENTITY_VELOCITY(g_tp.e, vec(0, 0, 0));
}
// Auto teleport: a new waypoint on the map takes you there.
bool s_autoTp = false;
double g_autoTpNext = 0;
Vector3 g_lastWaypoint{};
bool g_hadWaypoint = false;
void tickAutoTp() {
    if (!s_autoTp || g_now < g_autoTpNext) return;
    g_autoTpNext = g_now + 0.5;
    if (!HUD::IS_WAYPOINT_ACTIVE()) { g_hadWaypoint = false; return; }
    const Vector3 w = MAP::_GET_WAYPOINT_COORDS();
    if (g_hadWaypoint && std::fabs(w.x - g_lastWaypoint.x) < 2.f && std::fabs(w.y - g_lastWaypoint.y) < 2.f) return;
    g_lastWaypoint = w;
    g_hadWaypoint = true;
    teleportTo(w.x, w.y, 0.f);
    notify("Teleported to waypoint");
}
void teleportWaypoint() {
    if (!HUD::IS_WAYPOINT_ACTIVE()) { notify("Set a waypoint on the map first"); return; }
    const Vector3 w = MAP::_GET_WAYPOINT_COORDS();
    g_lastWaypoint = w;
    g_hadWaypoint = true;
    teleportTo(w.x, w.y, 0.f);
    notify("Teleported to waypoint");
}
void teleportForward() {
    const Ped p = me();
    if (!exists(p)) return;
    const Vector3 f = camForward();
    const Vector3 c = pos(p);
    const Vehicle v = myVehicle();
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(v.valid() ? v : p, vec(c.x + f.x * 10.f, c.y + f.y * 10.f, c.z + std::max(0.f, f.z * 10.f)), FALSE, FALSE, FALSE, -1.0f);
}
struct Place { std::string region, category, name; float x, y, z; };
std::vector<Place> g_places;
void loadPlaces() {
    FILE* f = fopen((g_dir + "Modesty6\\locations.txt").c_str(), "r");
    if (!f) f = fopen((g_dir + "Kerosene\\locations.txt").c_str(), "r");
    if (!f) f = fopen((g_dir + "Modesty6\\locations.txt").c_str(), "r");
    if (!f) { logLine("no locations.txt found"); return; }
    char line[1024];
    while (fgets(line, sizeof line, f)) {
        std::string s = trim(line);
        if (s.empty() || s[0] == '#') continue;
        std::vector<std::string> p = split(s, '|');
        if (p.size() < 9) continue;
        std::string name = trim(p[8]);
        if (name.size() >= 2 && name.front() == '"' && name.back() == '"') name = name.substr(1, name.size() - 2);
        const std::string flags = p[7];
        if (flags.find("demolished") != std::string::npos) continue;
        g_places.push_back({trim(p[4]), trim(p[6]), name, float(atof(p[1].c_str())), float(atof(p[2].c_str())), float(atof(p[3].c_str()))});
    }
    fclose(f);
    logLine("places: %d", int(g_places.size()));
}

// ---- World ----
void applyWeather() {
    vh::invoke<void>(0x01F6A4A5A6E8B0E5ull, joaat(kWeatherIds[s_weather].c_str()), 1, 1, 0, 0.0f, 2, 0);  // now, persistent, clouds too
}
void tickWorld() {
    if (s_keepWeather && g_now >= g_weatherNext) { g_weatherNext = g_now + 10.0; applyWeather(); }
}

#include "catalog.h"
}  // namespace m6
namespace m6 {
#include "extras.inc"

// ---- everything off ----
void allOff() {
    fun::off();
    stopFlying();
    g_slowmo = false;
    s_flight = s_speed = s_jump = s_strength = s_iron = false;
    s_god = s_invisible = s_noRagdoll = s_infAmmo = s_vehGod = s_autoFix = false;
    s_gameSpeed = 0;
    applyTimeScale();
    const Ped p = me();
    if (exists(p)) {
        PED::SET_PED_MOVE_RATE_OVERRIDE(p, 1.0f);
        ENTITY::SET_ENTITY_VISIBLE(p, TRUE);
        WEAPON::SET_PED_INFINITE_AMMO_CLIP(p, FALSE);
    }
    releaseProtection();
    if (exists(p)) { ENTITY::SET_ENTITY_INVINCIBLE(p, FALSE); PED::SET_PED_CAN_RAGDOLL(p, TRUE); }
    g_godOwned = false;
    for (const char* k : {"player.god", "player.invisible", "player.noragdoll", "weapons.infammo", "powers.flight", "powers.speed",
                          "powers.jump", "powers.strength", "powers.iron", "veh.god", "veh.autofix"})
        iniSet(k, "0");
    notify("Everything off");
}

// =====================================================================================================================
// HUD (active powers) and toasts
// =====================================================================================================================
void drawHud() {
    // toasts, bottom left above the map
    float ty = 0.62f;
    for (auto it = g_toasts.begin(); it != g_toasts.end();) {
        const double age = g_now - it->at;
        if (age > 4.0) { it = g_toasts.erase(it); continue; }
        const float a = float(std::min(1.0, std::min(age / 0.15, (4.0 - age) / 0.4)));
        drawRect(0.015f, ty, 0.20f, 0.03f, withAlpha(col::panel, a));
        drawRect(0.015f, ty, 0.003f, 0.03f, withAlpha(col::pink, a));
        text(it->text, 0.024f, ty + 0.006f, 0.0145f, withAlpha(col::text, a), 0);
        ty -= 0.036f;
        ++it;
    }
    if (g_flash && g_now - g_flashAt < 1.6) {
        const float a = float(std::max(0.0, 1.0 - (g_now - g_flashAt) / 1.6));
        text(g_flash, 0.5f, 0.78f, 0.030f, withAlpha(col::pink, a), 1);
    }
    drawStudio();
    if (g_recapPick && !g_open) {  // Replay was picked on the recap page
        const std::string t = "Replay \"" + std::string(*g_recapPick->title ? g_recapPick->title : g_recapPick->id) + "\"?";
        drawRect(0.34f, 0.70f, 0.32f, 0.115f, col::panel);
        drawRect(0.34f, 0.70f, 0.32f, 0.003f, col::pink);
        text(t.c_str(), 0.5f, 0.716f, 0.024f, col::gold, 1);
        text("ENTER / A  start        BACKSPACE / B  cancel", 0.5f, 0.752f, 0.016f, col::text, 1);
        text("Not during a mission. Your saves are backed up, saving is paused.", 0.5f, 0.782f, 0.0135f, col::dim, 1);
    }
    fun::drawInfo();
    if ((!s_hud && !g_replaying && !g_newSaveMode) || g_open) return;
    const char* rows[12];
    uint32_t cols[12];
    int n = 0;
    auto addr = [&](bool on, const char* t, uint32_t c) { if (on && n < 12) { rows[n] = t; cols[n] = c; ++n; } };
    addr(g_replaying, "REPLAY - SAVING PAUSED", col::gold);
    addr(g_newSaveMode, "NEW SAVE - SAVE TO AN EMPTY SLOT", col::gold);
    std::string gun = "GUN: " + fun::kGuns[size_t(fun::s_gun)];
    addr(fun::s_gun > 0, gun.c_str(), col::gold);
    addr(fun::s_auto, "CHAOS MODE", col::pink);
    addr(g_flying, "FLYING", col::mint);
    addr(s_flight && !g_flying, "FLIGHT READY", col::dim);
    addr(s_speed, "SUPER SPEED", col::pink);
    addr(s_jump, "SUPER JUMP", col::pink);
    addr(s_strength, "SUPER STRENGTH", col::pink);
    addr(s_iron, "IRON BODY", col::gold);
    addr(g_slowmo, "BULLET TIME", col::gold);
    addr(s_god, "INVINCIBILITY", col::violet);
    addr(s_invisible, "INVISIBLE", col::violet);
    addr(s_neverWanted, "NEVER WANTED", col::violet);
    if (!n) return;
    const float x = 0.835f, w = 0.15f, rowH = 0.024f;
    float y = 0.30f;
    drawRect(x, y, w, 0.030f + rowH * n, col::panel);
    drawRect(x, y, 0.003f, 0.030f + rowH * n, col::pink);
    text("MODESTY 6", x + 0.010f, y + 0.005f, 0.015f, col::gold, 0);
    y += 0.028f;
    for (int i = 0; i < n; ++i, y += rowH) {
        drawRect(x + 0.010f, y + 0.008f, 0.005f, 0.008f, cols[i]);
        text(rows[i], x + 0.020f, y + 0.002f, 0.0135f, col::text, 0);
    }
}

// =====================================================================================================================
// Pages
// =====================================================================================================================
int g_home = -1;
void buildMenu() {
    g_pages.clear();
    g_home = newPage("Main Menu");
    const int player = newPage("Player"), powers = newPage("Superpowers"), vehicles = newPage("Vehicles"),
              weapons = newPage("Weapons"), teleport = newPage("Teleport"), world = newPage("World"), settings = newPage("Settings");

    const int modesty = newPage("Modesty"), missions = newPage("Missions");
    link(g_home, "Modesty", "Covers everyone in swimwear, underwear or nothing with a random outfit. On by default.", modesty, [] { return modestyStatus(); });
    link(g_home, "Teleport", "Waypoint, auto teleport, 1400+ places.", teleport, [] { return std::string(s_autoTp ? "AUTO" : ""); });
    link(g_home, "Missions", "Skip missions, auto-skip, mission replay.", missions);
    link(g_home, "Player", "Invincibility, invisible, wanted level, health.", player);
    link(g_home, "Vehicles", "Spawn any vehicle, repair, flip, nitro.", vehicles);
    link(g_home, "Weapons", "Weapon packs and infinite ammo.", weapons);
    link(g_home, "World", "Time, weather, gravity, game speed.", world);
    link(g_home, "Superpowers", "Fly, super speed, super jump, force push, lightning.", powers);
    link(g_home, "Settings", "Menu key, side, size.", settings);
    header(g_home, "");
    action(g_home, "Turn Cheats Off", "Switches off every cheat and power (Modesty stays on).", allOff);

    // Modesty
    toggle(modesty, "Modesty", "No nudity, no bikinis, no underwear. The SAME NPC stays (same AI, spot, dialogue, dancing): a whole covered outfit goes on, nobody is hidden or swapped.", &s_modesty, [] { if (!s_modesty) modestyOff(); }, "modesty.on");
    action(modesty, "Outfit Studio", "Walk up to an NPC: Left/Right pick a look, Up/Down borrow a dressed NPC's outfit, Enter saves it for every NPC of that type.", [] { g_open = false; studioOpen(); });
    toggle(modesty, "Auto-Dress Revealing NPCs", "NPC types with nothing saved get a dressed NPC's outfit (same gender and body type) automatically.", &s_autoForced, nullptr, "modesty.auto");
    toggle(modesty, "Random Outfits for Everyone", "Not only revealing NPCs: everybody on the street gets a random outfit. Costs some FPS.", &s_mixAll, nullptr, "modesty.mixall");
    action(modesty, "New Outfits Now", "Everyone who was dressed by the mod gets a different outfit.", [] { g_given.clear(); g_dressing.clear(); notify("New outfits for everyone"); });
    toggle(modesty, "Dress Jason & Lucia", "Your character gets a shirt and pants from their own wardrobe when they show skin.", &s_modestyPlayer, nullptr, "modesty.player");
    list(modesty, "Range", "How far around you. Near is the lightest.", &s_modestyRange, {"Near", "Normal", "Far"}, nullptr, "modesty.range");
    header(modesty, "Status");
    infoRow(modesty, "Outfits Put On", "Whole outfits put on NPCs since the game started.", [] { char b[16]; snprintf(b, sizeof b, "%d", g_outfitsOn); return std::string(b); });
    infoRow(modesty, "Around You", "NPCs with an outfit to wear near you.", [] { char b[16]; snprintf(b, sizeof b, "%d", int(g_dressing.size())); return std::string(b); });
    infoRow(modesty, "Saved Outfits", "NPC types you saved in the Outfit Studio.", [] { int n = 0; for (auto& kv : g_ini) n += kv.first.rfind("outfit.", 0) == 0; char b[16]; snprintf(b, sizeof b, "%d", n); return std::string(b); });

    // Missions
    g_offerPage = newPage("Missions on Offer");
    const int arm = newPage("Auto-Skip"), replay = newPage("Mission Replay");
    infoRow(missions, "Status", "", [] { return std::string(storyReady(false) ? "Ready" : "Needs newer ViceHook"); });
    action(missions, "Skip a Mission on Offer", "Missions you can start now: pick one and it counts as done.", [] { buildOffers(); openPage(g_offerPage); });
    link(missions, "Auto-Skip", "Missions that start by themselves: they're skipped the moment they begin.", arm);
    action(missions, "Clear Auto-Skips", "Forget every auto-skip you picked.", [] { if (storyReady(true)) sayFlow(flow("arm clear"), "Auto-skips cleared"); });
    link(missions, "Mission Replay", "Play a mission again, GTA V style: your saves are backed up and saving is paused; when it's over you load your save and you're back.", replay);
    action(missions, "End Replay", "Stop the replay now: nothing from it gets saved, then load your last save.", [] { if (g_replaying) endReplay("you ended it"); else notify("No replay running"); });
    header(missions, "Read This");
    infoRow(missions, "Skips are for real", "Skips change your save. Replays don't. To change story progress use the Manager: Saves -> Change story.", [] { return std::string(); });
    infoRow(missions, "Never skip a mission you're in", "Skip only from free roam.", [] { return std::string(); });
    {
        std::map<int, int> chArm, chReplay;
        std::set<std::string> seen;
        for (const StoryMission& m : kStory) {
            if (!*m.title) continue;
            const StoryMission* mp = &m;
            if (m.selfStart) {
                if (!chArm.count(m.chapter)) { chArm[m.chapter] = newPage("Chapter " + std::to_string(m.chapter)); link(arm, "Chapter " + std::to_string(m.chapter), "", chArm[m.chapter]); }
                action(chArm[m.chapter], m.title, "Skipped the moment it starts.", [mp] { armMission(*mp); });
            }
            if (std::string(m.kind) == "Story" && seen.insert(m.title).second) {
                if (!chReplay.count(m.chapter)) { chReplay[m.chapter] = newPage("Chapter " + std::to_string(m.chapter)); link(replay, "Chapter " + std::to_string(m.chapter), "", chReplay[m.chapter]); }
                action(chReplay[m.chapter], m.title, "Press twice to replay this mission. Your saves are backed up and saving is paused until it's over.", [mp] { jumpMission(*mp); });
            }
        }
    }

    // Player
    header(player, "Cheats");
    toggle(player, "Invincibility", "Nothing can hurt you.", &s_god, nullptr, "player.god");
    toggle(player, "Invisible", "Nobody can see you.", &s_invisible, [] { if (!s_invisible) ENTITY::SET_ENTITY_VISIBLE(me(), TRUE); }, "player.invisible");
    toggle(player, "No Ragdoll", "You never fall over.", &s_noRagdoll, [] { if (!s_noRagdoll && !s_iron) PED::SET_PED_CAN_RAGDOLL(me(), TRUE); }, "player.noragdoll");
    header(player, "Police");
    toggle(player, "Never Wanted", "The police never come after you.", &s_neverWanted, neverWantedChanged, "player.neverwanted");
    action(player, "Clear Wanted Level", "Lose every star now.", [] { setWanted(0); notify("Wanted level cleared"); });
    integer(player, "Wanted Level", "Pick stars, then press Enter to set them.", &s_wanted, 0, 5, 1, "%d stars", [] { setWanted(s_wanted); });
    infoRow(player, "Stars Now", "", [] { char b[16]; snprintf(b, sizeof b, "%d", PLAYER::GET_PLAYER_WANTED_LEVEL(me())); return std::string(b); });
    header(player, "Health");
    action(player, "Heal", "Health back to full.", heal);

    // Superpowers
    const int fly = newPage("Flight"), move = newPage("Speed & Jump"), fight = newPage("Combat Powers"), body = newPage("Body & Time");
    link(powers, "Flight", "Fly like Superman.", fly, [] { return std::string(g_flying ? "FLYING" : s_flight ? "ON" : ""); });
    link(powers, "Speed & Jump", "Run like a speedster, jump over buildings.", move);
    link(powers, "Combat Powers", "Super strength, force push, shockwave, lightning.", fight);
    link(powers, "Body & Time", "Iron body and bullet time.", body);

    toggle(fly, "Superman Flight", "Press the Flight Key to take off and land. W/S forward/back where you look, A/D sideways, Space up, Ctrl down, Shift 3x speed. Pad: left stick, A up, B down, RB fast.", &s_flight, [] { if (!s_flight) stopFlying(); }, "powers.flight");
    list(fly, "Flight Key", "The key that takes off and lands.", &k_fly, kKeyNames, [] { dropCustom("keys.fly"); }, "keys.fly");
    real(fly, "Flight Speed", "Normal flying speed (Shift: 3x).", &s_flySpeed, 5.f, 80.f, 5.f, "%.0f m/s", nullptr, "powers.flyspeed");
    action(fly, "Take Off / Land Now", "Same as the Flight Key.", [] { if (!s_flight) { s_flight = true; iniSet("powers.flight", "1"); } g_flying ? stopFlying() : startFlying(); });

    toggle(move, "Super Speed", "Walk, run and sprint much faster.", &s_speed, nullptr, "powers.speed");
    real(move, "Speed", "How many times your normal speed.", &s_speedMult, 1.5f, 5.f, 0.5f, "x%.1f", nullptr, "powers.speedmult");
    toggle(move, "Super Jump", "Every jump goes way higher. No fall damage.", &s_jump, nullptr, "powers.jump");
    real(move, "Jump Power", "How hard you jump (18 is about 16 m high).", &s_jumpPower, 8.f, 45.f, 1.f, "%.0f", nullptr, "powers.jumppower");

    toggle(fight, "Super Strength", "Your punches throw people and cars down the street.", &s_strength, nullptr, "powers.strength");
    real(fight, "Power Strength", "How hard every combat power throws.", &s_power, 10.f, 150.f, 5.f, "%.0f", nullptr, "powers.power");
    header(fight, "Keys");
    list(fight, "Force Push Key", "Throws everything in front of you (30 m).", &k_push, kKeyNames, [] { dropCustom("keys.push"); }, "keys.push");
    list(fight, "Shockwave Key", "Throws everything around you (15 m).", &k_wave, kKeyNames, [] { dropCustom("keys.wave"); }, "keys.wave");
    list(fight, "Lightning Key", "Lightning strikes 25 m in front of you.", &k_bolt, kKeyNames, [] { dropCustom("keys.bolt"); }, "keys.bolt");
    toggle(fight, "Shockwave Boom", "The shockwave also makes a blast (well under you).", &s_boom, nullptr, "powers.boom");
    header(fight, "Use Now");
    action(fight, "Force Push", "Throw everything in front of you.", forcePush);
    action(fight, "Shockwave", "Throw everything around you.", shockwave);
    action(fight, "Lightning Strike", "Call lightning 25 m ahead.", lightning);

    toggle(body, "Iron Body", "Bullets, falls and explosions do nothing, and you never fall over.", &s_iron, nullptr, "powers.iron");
    list(body, "Bullet Time Key", "Slows the whole world down (press again for normal).", &k_time, kKeyNames, [] { dropCustom("keys.time"); }, "keys.time");
    real(body, "Bullet Time Speed", "How fast the world runs in bullet time.", &s_slowmoSpeed, 0.1f, 0.8f, 0.05f, "x%.2f", [] { if (g_slowmo) applyTimeScale(); }, "powers.slowmo");
    action(body, "Bullet Time On / Off", "Same as the key.", [] { setSlowmo(!g_slowmo); });

    // Vehicles
    const int spawn = newPage("Spawn Vehicle");
    link(vehicles, "Spawn Vehicle", "Every vehicle in the game, by category.", spawn, [] { char b[16]; snprintf(b, sizeof b, "%d", int(g_vehicles.size())); return std::string(b); });
    toggle(vehicles, "Spawn Inside", "Put you in the driver's seat of what you spawn.", &s_spawnInside, nullptr, "veh.inside");
    action(vehicles, "Oppressor Mk2", "Flying rocket bike. W/S fly, A/D turn, Space up, Ctrl down, Shift boost, E rockets. Pad: left stick, A up, X down, LB boost, RB rockets.", spawnMk2);
    header(vehicles, "Your Vehicle");
    action(vehicles, "Repair", "Fixes the vehicle you're in.", repairVehicle);
    action(vehicles, "Flip Upright", "Puts it back on its wheels.", flipVehicle);
    toggle(vehicles, "Indestructible", "Your vehicle can't be damaged.", &s_vehGod, nullptr, "veh.god");
    toggle(vehicles, "Auto Repair", "Fixes your vehicle all the time.", &s_autoFix, nullptr, "veh.autofix");
    header(vehicles, "Nitro");
    list(vehicles, "Nitro Key", "Press it while driving for a burst of speed.", &k_boost, kKeyNames, [] { dropCustom("keys.boost"); }, "keys.boost");
    real(vehicles, "Nitro Power", "How big the burst is.", &s_boostSpeed, 10.f, 150.f, 10.f, "%.0f", nullptr, "veh.boost");
    {
        std::map<std::string, int> cats;
        std::vector<std::string> order;
        for (size_t i = 0; i < g_vehicles.size(); ++i) {
            const std::string& c = g_vehicles[i].cat;
            if (!cats.count(c)) { cats[c] = newPage(c); order.push_back(c); }
            const VehEntry* e = &g_vehicles[i];
            action(cats[c], e->label, "Spawn it in front of you.", [e] { const VehEntry x = *e; fun::post([x] { spawnCar(x); }); });
        }
        for (const std::string& c : order) {
            char b[16];
            snprintf(b, sizeof b, "%d", int(g_pages[cats[c]].items.size()));
            const std::string cnt = b;
            link(spawn, c, "", cats[c], [cnt] { return cnt; });
        }
        if (order.empty()) infoRow(spawn, "No vehicle list found", "Needs Modesty6\\vehicles.txt in the mods folder (the Manager installs it).", [] { return std::string(); });
    }

    // Weapons
    header(weapons, "Loadouts");
    action(weapons, "Basic Weapons", "The game's basic weapon set.", [] { giveLoadout(0); });
    action(weapons, "Gunslinger Weapons", "Pistols and revolvers.", [] { giveLoadout(1); });
    action(weapons, "Heavy Weapons", "The big guns.", [] { giveLoadout(2); });
    action(weapons, "Stealth Weapons", "Quiet weapons.", [] { giveLoadout(3); });
    header(weapons, "Ammo");
    toggle(weapons, "Infinite Ammo", "Never reload, never run out.", &s_infAmmo, [] { if (!s_infAmmo) WEAPON::SET_PED_INFINITE_AMMO_CLIP(me(), FALSE); }, "weapons.infammo");
    action(weapons, "Refill Ammo", "Fills the weapon in your hands.", [] { WEAPON::_REFILL_AMMO_IN_CURRENT_PED_WEAPON(me()); notify("Ammo refilled"); });

    // Teleport
    const int places = newPage("Places");
    toggle(teleport, "Auto Teleport to Waypoint", "Set a waypoint on the map and you're taken there right away.", &s_autoTp, [] { g_hadWaypoint = HUD::IS_WAYPOINT_ACTIVE(); if (g_hadWaypoint) g_lastWaypoint = MAP::_GET_WAYPOINT_COORDS(); }, "tp.auto");
    action(teleport, "To Waypoint", "Goes to the marker you set on the map.", teleportWaypoint);
    action(teleport, "10 m Forward", "A short hop where you look.", teleportForward);
    link(teleport, "Places", "Landmarks, shops, beaches and more across Leonida.", places, [] { char b[16]; snprintf(b, sizeof b, "%d", int(g_places.size())); return std::string(b); });
    {
        std::map<std::string, int> regions;
        std::map<std::string, int> cats;  // "region|category"
        std::vector<std::string> regionOrder;
        for (size_t i = 0; i < g_places.size(); ++i) {
            const Place* pl = &g_places[i];
            if (!regions.count(pl->region)) { regions[pl->region] = newPage(pl->region); regionOrder.push_back(pl->region); }
            const std::string key = pl->region + "|" + pl->category;
            if (!cats.count(key)) {
                cats[key] = newPage(pl->category.empty() ? "Other" : pl->category);
                link(regions[pl->region], pl->category.empty() ? "Other" : pl->category, "", cats[key]);
            }
            action(cats[key], pl->name, "Teleport here.", [pl] { teleportTo(pl->x, pl->y, pl->z); notify("Teleported: " + pl->name); });
        }
        for (const std::string& r : regionOrder) link(places, r, "", regions[r]);
        if (regionOrder.empty()) infoRow(places, "No place list found", "Needs Modesty6\\locations.txt in the mods folder (the Manager installs it).", [] { return std::string(); });
    }

    // World
    header(world, "Time");
    integer(world, "Hour", "Changes the time of day.", &s_hour, 0, 23, 1, "%02d:00", [] { CLOCK::SET_CLOCK_TIME(s_hour, 0, 0, FALSE); });
    toggle(world, "Freeze Time", "Time stops passing.", &s_freezeClock, [] { CLOCK::PAUSE_CLOCK(s_freezeClock ? TRUE : FALSE, FALSE); });
    action(world, "Morning", "07:00", [] { s_hour = 7; CLOCK::SET_CLOCK_TIME(7, 0, 0, FALSE); });
    action(world, "Sunset", "19:00, golden Vice City hour.", [] { s_hour = 19; CLOCK::SET_CLOCK_TIME(19, 0, 0, FALSE); });
    action(world, "Midnight", "00:00", [] { s_hour = 0; CLOCK::SET_CLOCK_TIME(0, 0, 0, FALSE); });
    header(world, "Weather");
    list(world, "Weather", "Pick one; it changes right away.", &s_weather, kWeatherNames, [] { applyWeather(); });
    toggle(world, "Keep This Weather", "Holds the weather you picked.", &s_keepWeather);
    action(world, "Normal Weather", "Hands the weather back to the game.", [] { s_keepWeather = false; MISC::CLEAR_WEATHER_TYPE_PERSIST(); notify("Weather back to normal"); });
    header(world, "Physics");
    list(world, "Gravity", "Moon jumps and floating cars.", &s_gravity, kGravityNames, [] { MISC::SET_GRAVITY_LEVEL(s_gravity); });
    list(world, "Game Speed", "Slows the whole game down.", &s_gameSpeed, kGameSpeedNames, applyTimeScale);

    fun::build(g_home, player, vehicles, weapons, world);
    {   // the main page in the order people look for things
        static const char* const order[] = {"Modesty", "Heroes", "Crazy Guns", "Spawner", "Chaos", "Vehicles", "Weapons", "Player", "Superpowers", "Teleport", "World", "Missions", "Settings"};
        auto place = [&](const Item& it) { for (int i = 0; i < int(sizeof order / sizeof order[0]); ++i) if (it.label == order[i]) return i; return 99; };
        std::vector<Item>& l = g_pages[g_home].items;
        std::stable_sort(l.begin(), l.end(), [&](const Item& a, const Item& b) { return place(a) < place(b); });
    }

    // Settings
    list(settings, "Open Key", "The key that opens and closes Modesty 6 (pad: RB + d-pad right).", &s_openKey, kOpenKeyNames, [] { dropCustom("menu"); }, "menu.openkey");
    list(settings, "Menu Position", "Left or right side of the screen.", &g_side, {"Left", "Right"}, nullptr, "menu.side");
    {
        static int sizeIdx = 1;
        static const float kSizes[] = {0.85f, 1.0f, 1.15f, 1.3f};
        list(settings, "Menu Size", "How big the menu is.", &sizeIdx, {"Small", "Normal", "Large", "Huge"}, [] { g_menuScale = kSizes[sizeIdx]; }, "menu.size");
        g_menuScale = kSizes[std::max(0, std::min(3, sizeIdx))];
    }
    toggle(settings, "Powers HUD", "The small Modesty 6 panel on the right with what's on.", &s_hud, nullptr, "menu.hud");
    header(settings, "About");
    infoRow(settings, "Version", "", [] { return std::string(M6_VERSION); });
    infoRow(settings, "Made by", "", [] { return std::string("Omar Raslan"); });
}

#ifdef M6_SIM
extern "C" __declspec(dllexport) void m6sim_hero(int h) { fun::s_hero = h; }
#endif
// =====================================================================================================================
// The script
// =====================================================================================================================
void handleMenuInput() {
    // keyboard
    std::deque<int> keys;
    EnterCriticalSection(&g_keyLock);
    keys.swap(g_keyQueue);
    LeaveCriticalSection(&g_keyLock);
    const int openVk = customVk("menu", kOpenKeyVk[std::max(0, std::min(int(kOpenKeyNames.size()) - 1, s_openKey))]);
    for (int k : keys) {
        if (k == openVk) {
            if (g_open) g_open = false;
            else { g_open = true; g_openedAt = g_now; if (g_stack.empty()) openPage(g_home); }
            continue;
        }
        if (!g_open) { studioKey(k); continue; }
        switch (k) {
        case VK_UP: case VK_NUMPAD8: move(-1); break;
        case VK_DOWN: case VK_NUMPAD2: move(1); break;
        case VK_LEFT: case VK_NUMPAD4: change(-1); break;
        case VK_RIGHT: case VK_NUMPAD6: change(1); break;
        case VK_RETURN: case VK_NUMPAD5: activate(); break;
        case VK_BACK: case VK_NUMPAD0: back(); break;
        case VK_PRIOR: for (int i = 0; i < kRowsVisible; ++i) move(-1); break;
        case VK_NEXT: for (int i = 0; i < kRowsVisible; ++i) move(1); break;
        default: break;
        }
    }
    // pad
    if (!g_getPad) return;
    g_padPrev = g_pad;
    if (!g_getPad(&g_pad)) g_pad = VhPad{};
    if (padHeld(PAD_RB) && padPressed(PAD_RIGHT)) {
        g_open = !g_open;
        if (g_open) { g_openedAt = g_now; if (g_stack.empty()) openPage(g_home); }
        return;
    }
    if (!g_open) return;
    static double repeatAt = 0;
    static WORD heldDir = 0;
    const WORD dirs = g_pad.buttons & (PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT);
    auto fire = [&](WORD d) {
        if (d & PAD_UP) move(-1);
        else if (d & PAD_DOWN) move(1);
        else if (d & PAD_LEFT) change(-1);
        else if (d & PAD_RIGHT) change(1);
    };
    if (dirs && dirs != heldDir) { fire(dirs); repeatAt = g_now + 0.35; }
    else if (dirs && g_now >= repeatAt) { fire(dirs); repeatAt = g_now + 0.07; }
    heldDir = dirs;
    if (padPressed(PAD_A)) activate();
    if (padPressed(PAD_B)) back();
}

void blockMenuKeys() {
    if (g_studio && !g_open) { blockGameInput(3u); return; }
    if (!g_open) return;
    if (g_blockKey) {  // newer ViceHook: only the menu's own keys
        for (int k : {VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_RETURN, VK_BACK, VK_NUMPAD0, VK_NUMPAD2, VK_NUMPAD4, VK_NUMPAD5, VK_NUMPAD6, VK_NUMPAD8, VK_PRIOR, VK_NEXT})
            g_blockKey(k);
        blockGameInput(2u);
    } else {
        blockGameInput(3u);  // this ViceHook can't pick keys: the whole keyboard and the pad's d-pad, A, B while the menu is open
    }
}

const char kVersionTag[] = "M6_VERSION_TAG=" M6_VERSION ";";  // the Manager reads the version out of the file
void scriptMain() {
    logLine("Modesty 6 %s started", strchr(kVersionTag, '=') + 1);
    HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
    if (vh) {
        g_getPad = reinterpret_cast<GetPadFn>(reinterpret_cast<void*>(GetProcAddress(vh, "getPadState")));
        g_blockKey = reinterpret_cast<BlockKeyFn>(reinterpret_cast<void*>(GetProcAddress(vh, "blockGameKey")));
    }
    storyInit(vh);
    replayInit(vh);
    iniLoad();
    loadVehicles();
    loadPlaces();
    buildMenu();
    fun::startWorker();
    game::check();
    if (game::state < 0) notify("Modesty: " + game::why);
    notify(g_ini.count("menu.vk") ? std::string("Modesty 6 ready - press your menu key") : "Modesty 6 ready - press " + kOpenKeyNames[std::max(0, std::min(int(kOpenKeyNames.size()) - 1, s_openKey))]);
    double last = now();
    while (true) {
        const double t = now();
        const float dt = float(std::min(0.1, t - last));
        last = t;
        g_now = t;

        handleMenuInput();
#ifdef M6_SIM
        if (g_simAll >= 0) {  // every row of every page, once each way (long lists: the first few)
            static size_t pg = 0, it = 0;
            if (pg < g_pages.size()) {
                if (it < g_pages[pg].items.size() && it < 60) {
                    Item i = g_pages[pg].items[it];
                    valueText(i);
                    if (i.b) { *i.b = !*i.b; }
                    if (i.i) *i.i = std::min(*i.i + 1, i.kind == Kind::List ? int(i.opts.size()) - 1 : i.imax);
                    if (i.fn) { logLine("sim: %s / %s", g_pages[pg].title.c_str(), i.label.c_str()); i.fn(); }
                    ++it;
                } else { ++pg; it = 0; }
            } else { logLine("sim: all rows done"); g_simAll = -1; }
        }
#endif
        blockMenuKeys();
        learnUnits();
        g_powerKeysOk = !g_open && gameInFront();

        const Ped p = me();
        if (p.valid() && ENTITY::DOES_ENTITY_EXIST(p)) {
            if (powerKeyPressed(k_fly, "keys.fly") && s_flight) { if (g_flying) stopFlying(); else startFlying(); }
            if (powerKeyPressed(k_push, "keys.push")) forcePush();
            if (powerKeyPressed(k_wave, "keys.wave")) shockwave();
            if (powerKeyPressed(k_bolt, "keys.bolt")) lightning();
            if (powerKeyPressed(k_time, "keys.time")) setSlowmo(!g_slowmo);
            if (powerKeyPressed(k_boost, "keys.boost") && inVehicle(p)) boostVehicle();
            tickFlight(p, dt);
            tickMk2(p, dt);
            tickSpeed(p, dt);
            tickJump(p);
            tickStrength(p);
            tickPlayer(p);
            tickVehicle();
            tickWorld();
            tickModestyV6();
            tickRecapButton();
            tickReplay();
            fun::tick(p, dt);
            tickTeleport();
            tickAutoTp();
            if ((g_invOwned || g_ragOwned) && !s_iron && !g_flying && g_now >= g_protectUntil && !inAir(p)) releaseProtection();
        }
        if (g_open) drawMenu(dt);
        drawHud();
        if (g_iniDirty && g_now >= g_iniSaveAt) iniSave();
        scriptWait(0);
    }
}

}  // namespace m6

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    switch (reason) {
    case DLL_PROCESS_ATTACH: {
        m6::g_module = module;
        DisableThreadLibraryCalls(module);
        InitializeCriticalSection(&m6::g_keyLock);
        char path[MAX_PATH] = "";
        GetModuleFileNameA(module, path, MAX_PATH);
        m6::g_dir = path;
        const size_t slash = m6::g_dir.find_last_of("\\/");
        m6::g_dir = slash == std::string::npos ? std::string() : m6::g_dir.substr(0, slash + 1);
        scriptRegister(module, m6::scriptMain);
        keyboardHandlerRegister(m6::onKeyboard);
        break;
    }
    case DLL_PROCESS_DETACH:
        keyboardHandlerUnregister(m6::onKeyboard);
        scriptUnregister(module);
        if (m6::g_iniDirty) m6::iniSave();
        break;
    }
    return TRUE;
}
