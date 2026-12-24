// Modesty 6 v6 — outfits the way the GTA V ModestyMod does it (looks-only mode + Outfit Studio).
// Included by modesty6_menu.cpp inside namespace m6, after modesty_core.inc.
//
//   * Every NPC MODEL has looks (whole outfits) the game made for it. A look is put on whole with the game's own
//     routine (game::dressLook, mode 2), so the body and the clothes come as one set and fit.
//   * Outfit Studio: walk up to an NPC, pick a covered look, Enter saves it for that model. Every NPC of that
//     model wears it from then on, cutscenes too. Up/Down also lets you take a look from another, dressed NPC type
//     (the "forced clothes" idea), for models that only have swimwear or nothing.
//   * Revealing models with nothing saved get a dressed NPC's look automatically (same gender and body type).
//   * Nobody is hidden, deleted or swapped: the same NPC keeps its AI, spot, animations and dialogue.

namespace game {
// The model's number in the game's model table (needed for its looks). Streams the model's kit when asked.
bool numberOf(uint64_t modelKey, uint32_t* out) {
    if (!canLooks || !modelKey) return false;
    uint32_t n = kNoModel;
    uint64_t rec = 0;
    if (!guarded([&] { rec = reinterpret_cast<ModelFn>(base + kModelRva)(modelKey, &n, 1); }) || !rec) return false;
    n &= kNoModel;
    if (n == kNoModel) return false;
    *out = n;
    return true;
}
}  // namespace game

struct OutfitRule { uint64_t src = 0; int look = 0; };
bool parseRule(const std::string& v, OutfitRule* r) {
    const size_t c = v.find(':');
    if (c == std::string::npos) return false;
    r->src = strtoull(v.substr(0, c).c_str(), nullptr, 16);
    r->look = atoi(v.c_str() + c + 1);
    return r->src != 0 && r->look >= 0;
}
bool savedRule(uint64_t model, OutfitRule* r) {
    auto it = g_ini.find("outfit." + modelHex(model));
    return it != g_ini.end() && parseRule(it->second, r);
}

bool s_autoForced = true;  // revealing models with no saved outfit get a dressed NPC's look
std::map<uint64_t, int> g_autoFails;  // donor model -> times its look wouldn't go on; left out after 3
bool donorBad(uint64_t k) { auto it = g_autoFails.find(k); return it != g_autoFails.end() && it->second >= 3; }

// Mixes a ped handle into a number: each NPC gets its own pick, the same one while it lives.
uint64_t pedSeed(const Entity& e) {
    uint64_t x = e.a * 0x9E3779B97F4A7C15ull ^ (e.b + 0x632BE59BD9B4E019ull);
    x ^= x >> 31; x *= 0xBF58476D1CE4E5B9ull; x ^= x >> 29;
    return x;
}

// A dressed street model of the same gender and a similar body: a different one for each NPC (variety).
std::map<uint64_t, bool> g_modelFemale;  // story characters (cs_..., ig_...): the name doesn't say, the game does
// The last ones handed out: not used again until many others were, so a beach full of people is a crowd, not one outfit.
std::deque<uint64_t> g_recentSrc;
std::set<std::pair<uint64_t, int>> g_badLook;  // looks that turned out to show skin
uint64_t randomBits() { return (uint64_t(rand()) << 45) ^ (uint64_t(rand()) << 30) ^ (uint64_t(rand()) << 15) ^ uint64_t(rand()); }
uint64_t forcedSource(uint64_t model) {
    const std::string name = nameOf(model);
    auto gf = g_modelFemale.find(model);
    const bool female = femaleName(name) || (gf != g_modelFemale.end() && gf->second);
    const std::string type = bodyType(name);
    const bool old = name.find("_o_") != std::string::npos;
    const std::vector<uint64_t>* pools[2] = {female ? &g_clothedF : &g_clothedM, female ? &g_moreF : &g_moreM};
    if (rand() % 100 < 45) std::swap(pools[0], pools[1]);
    std::vector<uint64_t> ok;
    for (int pass = 0; pass < 2; ++pass) {      // 0: nobody seen lately, 1: anyone
        for (const std::vector<uint64_t>* pool : pools) {
            ok.clear();
            for (uint64_t k : *pool) {
                if (donorBad(k)) continue;
                auto rv = g_revealing.find(k);
                if (rv != g_revealing.end() && rv->second) continue;  // its own clothes turned out to be revealing
                const std::string n = nameOf(k);
                if (bodyType(n) == "xxl" && type != "xxl") continue;   // nobody gets a bigger body than they had
                if (!old && n.find("_o_") != std::string::npos) continue;  // or ages 40 years
                if (!pass && std::find(g_recentSrc.begin(), g_recentSrc.end(), k) != g_recentSrc.end()) continue;
                ok.push_back(k);
            }
            if (!ok.empty()) {
                const uint64_t pick = ok[size_t(randomBits() % ok.size())];
                g_recentSrc.push_back(pick);
                while (g_recentSrc.size() > 60) g_recentSrc.pop_front();
                return pick;
            }
        }
    }
    return 0;
}

std::map<uint64_t, int> g_lookCount;  // donor model -> how many whole looks it has
int lookCountOf(uint64_t model);
int pickLook(uint64_t src) {
    const int n = lookCountOf(src);
    if (n <= 1) return 0;
    int l = int(randomBits() % uint64_t(n));
    for (int t = 0; t < n && g_badLook.count({src, l}); ++t) l = (l + 1) % n;
    return l;
}
// What each NPC got: the same one keeps the same outfit when you walk away and come back.
std::map<uint64_t, std::pair<uint64_t, int>> g_given;
bool s_mixAll = false;  // everybody on the street gets a random outfit

// ---- putting a look on a ped (non-blocking: asked for, then tried each tick until the game has it) ----
struct Dressing {
    Entity e;
    uint64_t model = 0, src = 0;
    int look = 0;
    alignas(16) uint8_t key[16] = {};
    int state = 0;        // 0 start, 1 waiting for the look's files, 2 on, -1 failed
    double until = 0, recheck = 0, seen = 0;
    uint32_t sig = 0;     // what the ped wore right after: if it changes (a cutscene, a script), the look goes on again
    bool auto_ = false;
    int tries = 0;
};
std::vector<Dressing> g_dressing;
std::set<uint64_t> g_seenModels;
int g_outfitsOn = 0;

// Every ped the game has (cutscene actors too), from ViceHook 0.14+'s worldGetAll; looked up at run time so an older
// ViceHook still loads the mod (then only the peds near the player are seen).
typedef int (*WorldGetAllFn)(int, Entity*, int);
WorldGetAllFn worldGetAllFn() {
    static bool looked = false;
    static WorldGetAllFn f = nullptr;
    if (!looked) { looked = true; HMODULE h = GetModuleHandleA("ViceHook.dll"); if (h) f = (WorldGetAllFn)GetProcAddress(h, "worldGetAll"); }
    return f;
}
bool pedVerdict(const Entity& e, Verdict* out);
struct EntLess { bool operator()(const Entity& x, const Entity& y) const { return x.a != y.a ? x.a < y.a : x.b < y.b; } };
std::map<Entity, double, EntLess> g_judgeAt;  // per ped: when to look at its clothes again (any NPC can undress, a cutscene, a script)
int g_caught = 0;

uint32_t clothesSig(const Entity& e) {
    const uint64_t ped = game::resolve(e);
    const uint64_t meta = ped ? game::metaOf(ped) : 0;
    uint32_t cats[200];
    const int n = meta ? game::categories(meta, cats, 200) : -1;
    if (n < 0) return 0;
    uint32_t s = 2166136261u;
    for (int i = 0; i < n; ++i) s = (s ^ cats[i]) * 16777619u;
    return s ^ uint32_t(n);
}

void autoOutfit(Dressing& d, bool another = false) {
    const uint64_t id = pedSeed(d.e);
    auto it = g_given.find(id);
    if (it != g_given.end() && !another) { d.src = it->second.first; d.look = it->second.second; return; }
    d.src = forcedSource(d.model);
    d.look = d.src ? pickLook(d.src) : 0;
    if (g_given.size() > 4000) g_given.clear();
    g_given[id] = {d.src, d.look};
}

bool startDress(Dressing& d) {
    uint32_t number = 0;
    if (!game::numberOf(d.src, &number) || !game::lookKey(number, d.look, d.key)) return false;
    game::request(d.key);
    d.state = 1;
    d.until = g_now + 6.0;
    return true;
}
// 1 on, 0 still going, -1 failed.
int stepDress(Dressing& d) {
    if (!ENTITY::DOES_ENTITY_EXIST(d.e)) return -1;
    if (d.state == 0 && !startDress(d)) return -1;
    if (d.state != 1) return d.state == 2 ? 1 : -1;
    const uint64_t ped = game::resolve(d.e);
    if (!ped) return -1;
    const int r = game::dressLook(ped, d.key);
    if (r > 0) { d.state = 2; d.sig = 0; d.recheck = g_now + 0.8; return 1; }
    if (r < 0 || g_now > d.until) return -1;
    game::request(d.key);
    return 0;
}

// ---- Outfit Studio ----
bool g_studio = false;
Entity g_stPed;
uint64_t g_stModel = 0;
std::vector<uint64_t> g_stSources;  // [0] the NPC's own model, then dressed models to borrow from
int g_stSrc = 0, g_stLook = 0, g_stLooks = 0;
Dressing g_stDress;
std::string g_stStatus;

int countLooks(uint64_t model);
int lookCountOf(uint64_t model) {
    auto it = g_lookCount.find(model);
    if (it != g_lookCount.end()) return it->second;
    return g_lookCount[model] = countLooks(model);
}
int countLooks(uint64_t model) {
    uint32_t number = 0;
    if (!game::numberOf(model, &number)) return 0;
    alignas(16) uint8_t k[16];
    int n = 0;
    while (n < 64 && game::lookKey(number, n, k)) ++n;
    return n;
}
void studioApply() {
    if (!g_stPed.valid() || g_stSources.empty()) return;
    const uint64_t src = g_stSources[size_t(g_stSrc)];
    g_stLooks = countLooks(src);
    if (g_stLooks <= 0) { g_stStatus = "this NPC type has no looks to pick"; return; }
    g_stLook = ((g_stLook % g_stLooks) + g_stLooks) % g_stLooks;
    g_stDress = Dressing{};
    g_stDress.e = g_stPed;
    g_stDress.model = g_stModel;
    g_stDress.src = src;
    g_stDress.look = g_stLook;
    g_stStatus = "putting it on...";
}
bool studioPick(int skip) {
    const Ped self = me();
    const Vector3 c = pos(self);
    std::vector<std::pair<float, Entity>> peds;
    for (const Near& n : around(c, 15.f))
        if (ENTITY::IS_ENTITY_A_PED(n.e) && !PED::IS_PED_A_PLAYER(n.e)) peds.push_back({n.d, n.e});
    if (peds.empty()) return false;
    std::sort(peds.begin(), peds.end(), [](const std::pair<float, Entity>& a, const std::pair<float, Entity>& b) { return a.first < b.first; });
    size_t i = 0;
    if (skip) { for (size_t k = 0; k < peds.size(); ++k) if (peds[k].second == g_stPed) { i = (k + 1) % peds.size(); break; } }
    g_stPed = peds[i].second;
    g_stModel = vh::invoke<uint64_t>(game::kGetEntityModel, g_stPed);
    g_stSources.clear();
    g_stSources.push_back(g_stModel);
    const std::string name = nameOf(g_stModel);
    std::vector<uint64_t> pool = femaleName(name) ? g_clothedF : g_clothedM;
    { const std::vector<uint64_t>& more = femaleName(name) ? g_moreF : g_moreM; pool.insert(pool.end(), more.begin(), more.end()); }
    const std::string type = bodyType(name);
    for (uint64_t k : pool) if (bodyType(nameOf(k)) == type) g_stSources.push_back(k);
    for (uint64_t k : pool) if (bodyType(nameOf(k)) != type) g_stSources.push_back(k);
    g_stSrc = 0;
    g_stLook = 0;
    OutfitRule r;
    if (savedRule(g_stModel, &r)) {
        for (size_t k = 0; k < g_stSources.size(); ++k) if (g_stSources[k] == r.src) { g_stSrc = int(k); break; }
        g_stLook = r.look;
    }
    g_stLooks = countLooks(g_stSources[size_t(g_stSrc)]);
    g_stDress = Dressing{};
    g_stDress.state = 2;  // nothing to do until a key is pressed
    g_stStatus = savedRule(g_stModel, &r) ? "saved outfit shown" : "pick a covered look";
    if (savedRule(g_stModel, &r)) studioApply();
    return true;
}
void studioOpen() {
    if (!game::check() || !game::canLooks) { notify("Outfit Studio: " + (game::why.empty() ? std::string("looks unavailable") : game::why)); return; }
    if (g_modelName.empty()) loadModels();
    if (!studioPick(0)) { notify("Outfit Studio: walk up to an NPC first"); return; }
    g_studio = true;
}
void studioClose() { g_studio = false; g_stPed = Entity{}; }
// Keys while the studio is open (the menu is closed). True when the key was used.
bool studioKey(int k) {
    const int studioVk = customVk("studio", 0);  // off until a key is picked in the Manager
    if (studioVk && k == studioVk) { if (g_studio) studioClose(); else studioOpen(); return true; }
    if (!g_studio) return false;
    switch (k) {
    case VK_LEFT: case VK_NUMPAD4: --g_stLook; studioApply(); return true;
    case VK_RIGHT: case VK_NUMPAD6: ++g_stLook; studioApply(); return true;
    case VK_UP: case VK_NUMPAD8:
        g_stSrc = (g_stSrc + int(g_stSources.size()) - 1) % std::max(1, int(g_stSources.size())); g_stLook = 0; studioApply(); return true;
    case VK_DOWN: case VK_NUMPAD2:
        g_stSrc = (g_stSrc + 1) % std::max(1, int(g_stSources.size())); g_stLook = 0; studioApply(); return true;
    case VK_RETURN: case VK_NUMPAD5:
        if (g_stSources.empty()) return true;
        iniSet("outfit." + modelHex(g_stModel), modelHex(g_stSources[size_t(g_stSrc)]) + ":" + std::to_string(g_stLook));
        for (Dressing& d : g_dressing) if (d.model == g_stModel) d.state = -2;  // every NPC of this model gets it again
        g_stStatus = "SAVED for every " + nameOf(g_stModel);
        notify("Outfit saved");
        logLine("outfits: saved %s -> %s look %d", nameOf(g_stModel).c_str(), nameOf(g_stSources[size_t(g_stSrc)]).c_str(), g_stLook);
        return true;
    case VK_DELETE: case VK_NUMPAD3:
        g_ini.erase("outfit." + modelHex(g_stModel));
        g_iniDirty = true; g_iniSaveAt = g_now + 1.0;
        g_stStatus = "saved outfit removed";
        return true;
    case VK_TAB: studioPick(1); return true;
    case VK_BACK: case VK_ESCAPE: studioClose(); return true;
    default: return false;
    }
}
void tickStudio() {
    if (!g_studio) return;
    if (!g_stPed.valid() || !ENTITY::DOES_ENTITY_EXIST(g_stPed) || len(sub(pos(g_stPed), pos(me()))) > 40.f) {
        studioClose(); notify("Outfit Studio closed (NPC gone)"); return;
    }
    if (g_stDress.e.valid() && g_stDress.state < 2 && g_stDress.state != -1) {
        const int r = stepDress(g_stDress);
        if (r > 0) g_stStatus = "look on - Enter saves it";
        else if (r < 0) { g_stDress.state = -1; g_stStatus = "that look wouldn't go on, try another"; }
    }
}
void drawStudio() {
    if (!g_studio) return;
    // a marker over the NPC
    Vector3 head = pos(g_stPed);
    head.z += 1.15f;
    alignas(16) float sx = 0, sy = 0;
    if (GRAPHICS::GET_SCREEN_COORD_FROM_WORLD_COORD(head, reinterpret_cast<Any>(&sx), reinterpret_cast<Any>(&sy)) && sx > 0 && sx < 1 && sy > 0 && sy < 1)
        text("V", sx, sy - 0.03f, 0.030f, col::gold, 1, true);
    const float x = 0.015f, w = 0.30f, y = 0.22f, rowH = 0.026f;
    const int rows = 7;
    drawRect(x, y, w, 0.034f + rowH * rows, col::panel);
    drawRect(x, y, 0.003f, 0.034f + rowH * rows, col::pink);
    text("OUTFIT STUDIO", x + 0.012f, y + 0.007f, 0.017f, col::gold, 0);
    float ty = y + 0.034f;
    auto row = [&](const std::string& t, uint32_t c) { text(t, x + 0.012f, ty, 0.0135f, c, 0); ty += rowH; };
    row("NPC: " + nameOf(g_stModel), col::text);
    const uint64_t src = g_stSources.empty() ? 0 : g_stSources[size_t(g_stSrc)];
    row("Outfit from: " + (src == g_stModel ? std::string("its own looks") : nameOf(src)), col::dim);
    row("Look " + std::to_string(g_stLook + 1) + " of " + std::to_string(std::max(0, g_stLooks)), col::text);
    row(g_stStatus, col::mint);
    row("Left/Right look   Up/Down borrow from another NPC", col::muted);
    row("Enter SAVE for this model   Delete remove   Tab next NPC", col::muted);
    row("Studio key or Backspace close", col::muted);
}

// ---- the engine: every NPC nearby whose model has an outfit gets it ----
double g_outfitScanAt = 0;
std::vector<Entity> g_plOthers;  // Jason/Lucia peds that aren't the player (cutscene doubles), found by the scan
void tickPlayerLooks();

void tickOutfits() {
    if (g_now >= g_outfitScanAt) {
        g_outfitScanAt = g_now + 0.25;
        g_plOthers.clear();
        std::vector<Entity> raw;
        const Ped self = me();
        if (WorldGetAllFn all = worldGetAllFn()) {
            raw.resize(512);
            static int fails = 0;  // ViceHook before 0.21 or so can't read the ped list under VODKA 0.8.1: stop asking (it logs each time)
            const int n = fails < 3 ? all(0 /* VH_WORLD_PEDS */, raw.data(), 512) : -1;
            if (n < 0 && fails < 3 && ++fails == 3) logLine("outfits: this ViceHook can't list every ped here, only those near you are checked");
            if (n >= 0) raw.resize(std::min(n, 512)); else raw.clear();
        }
        if (raw.empty()) scanManaged([&](Any b) { PED::GET_PED_NEARBY_PEDS(self, b, -1); }, raw, 64);
        const Vector3 c = pos(self), cam = CAM::GET_FINAL_RENDERED_CAM_COORD();
        const float range = kRanges[std::max(0, std::min(2, s_modestyRange))];
        int judges = 48;  // clothes checks per scan (cheap memory reads), so a crowd can't cost FPS
        if (g_judgeAt.size() > 3000) g_judgeAt.clear();
        for (const Entity& e : raw) {
            if (e == self || (g_studio && e == g_stPed) || !ENTITY::DOES_ENTITY_EXIST(e) || !ENTITY::IS_ENTITY_A_PED(e) || PED::IS_PED_A_PLAYER(e)) continue;
            const Vector3 p = pos(e);
            if (std::min(len(sub(p, c)), len(sub(p, cam))) > range) continue;  // near the player or near the camera (cutscenes)
            Dressing* found = nullptr;
            for (Dressing& d : g_dressing) if (d.e == e) { found = &d; break; }
            if (found) { found->seen = g_now; continue; }
            const uint64_t model = vh::invoke<uint64_t>(game::kGetEntityModel, e);
            if (nameOf(model).rfind("player_", 0) == 0) { if (g_plOthers.size() < 8) g_plOthers.push_back(e); continue; }  // Jason/Lucia: see tickPlayerLooks
            if (!g_modelFemale.count(model)) {
                const std::string nm = nameOf(model);
                g_modelFemale[model] = femaleName(nm) || (nm.find("_m_") == std::string::npos && !PED::IS_PED_MALE(e));
            }
            OutfitRule r;
            Dressing d;
            d.e = e;
            d.model = model;
            d.seen = g_now;
            if (!g_seenModels.count(model) && g_seenModels.size() < 600) {  // what each NPC type wears, once, for tuning
                g_seenModels.insert(model);
                const uint64_t ped = game::resolve(e);
                const uint64_t meta = ped ? game::metaOf(ped) : 0;
                uint32_t cats[64];
                const int n = meta ? game::categories(meta, cats, 64) : -1;
                const Verdict v = judge(cats, n);
                std::string list;
                for (int i = 0; i < n; ++i) { char b[12]; snprintf(b, sizeof b, " %08X", cats[i]); list += b; }
                const bool byName = g_revealing.count(model) && g_revealing[model];
                logLine("seen: %s name:%s clothes:%s%s", nameOf(model).c_str(), byName ? "revealing" : "ok",
                        v.revealing || v.naked ? "revealing" : "ok", list.c_str());
                if (!byName && (v.revealing || v.naked)) g_revealing[model] = true;  // the clothes give it away
            }
            if (savedRule(model, &r)) { d.src = r.src; d.look = r.look; }
            else if (s_autoForced && g_revealing.count(model) && g_revealing[model]) {
                autoOutfit(d);
                d.auto_ = true;
                if (!d.src) continue;
            } else if (s_autoForced && s_mixAll && (nameOf(model).rfind("a_", 0) == 0)) {
                autoOutfit(d);
                d.auto_ = true;
                if (!d.src) continue;
            } else {
                // a type that's usually dressed: still look at this one's clothes now and then (a cutscene can undress anyone)
                if (!s_autoForced || judges <= 0) continue;
                auto it = g_judgeAt.find(e);
                if (it != g_judgeAt.end() && g_now < it->second) continue;
                g_judgeAt[e] = g_now + 0.75;
                --judges;
                const uint64_t ped = game::resolve(e);
                const uint64_t meta = ped ? game::metaOf(ped) : 0;
                uint32_t cats[64];
                const int n = meta ? game::categories(meta, cats, 64) : -1;
                if (n < 0) continue;
                const Verdict v = judge(cats, n);
                if (nameOf(model).rfind("cs_", 0) == 0) {  // story characters: log what they wear when it changes (to learn new clothing types)
                    static std::map<uint64_t, uint32_t> last;
                    if (last[model] != v.sig && last.size() < 400) {
                        last[model] = v.sig;
                        std::string list;
                        for (int i = 0; i < n; ++i) { char b[12]; snprintf(b, sizeof b, " %08X", cats[i]); list += b; }
                        logLine("clothes: %s%s%s", nameOf(model).c_str(), v.naked || v.revealing ? " (revealing)" : "", list.c_str());
                    }
                }
                if (!(v.naked || v.revealing)) continue;
                if (!s_modestyMen && nameOf(model).find("_m_") != std::string::npos && !v.naked) continue;
                autoOutfit(d);
                d.auto_ = true;
                if (!d.src) continue;
                ++g_caught;
                logLine("outfits: %s is undressed (cutscene or script), dressing", nameOf(model).c_str());
            }
            g_dressing.push_back(d);
        }
        for (size_t i = 0; i < g_dressing.size();) {
            if (g_now - g_dressing[i].seen > 5.0 || !ENTITY::DOES_ENTITY_EXIST(g_dressing[i].e)) { g_dressing[i] = g_dressing.back(); g_dressing.pop_back(); }
            else ++i;
        }
    }
    int budget = 3;
    for (Dressing& d : g_dressing) {
        if (budget <= 0) break;
        if (d.state == -2) {  // the rule changed: start over with the saved one
            OutfitRule r;
            if (savedRule(d.model, &r)) { d.src = r.src; d.look = r.look; d.auto_ = false; }
            d.state = 0;
        }
        if (d.state == 2) {  // on: catch a cutscene or a script changing the clothes back
            if (g_now < d.recheck) continue;
            d.recheck = g_now + 0.75;
            const uint32_t s = clothesSig(d.e);
            if (!d.sig) {
                d.sig = s;
                Verdict v;
                if (d.auto_ && d.tries < 8 && pedVerdict(d.e, &v) && (v.naked || v.revealing)) {  // that one shows skin too: never again, and another
                    g_badLook.insert({d.src, d.look});
                    logLine("outfits: %s look %d shows skin, picking another", nameOf(d.src).c_str(), d.look);
                    ++d.tries;
                    autoOutfit(d, true);
                    d.state = d.src ? 0 : -1;
                    d.sig = 0;
                }
            }
            else if (s && s != d.sig) { d.state = 0; logLine("outfits: %s changed clothes, dressing again", nameOf(d.model).c_str()); }
            continue;
        }
        if (d.state == -1) {
            if (d.auto_ && g_now >= d.recheck) {  // try the next dressed NPC type once in a while
                if (d.look == 0) ++g_autoFails[d.src];  // a whole donor counts as failing only on its first look
                ++d.tries;
                autoOutfit(d, true);
                if (d.tries >= 2) d.look = 0;
                d.state = d.src ? 0 : -1;
                d.recheck = g_now + 2.0;
            }
            continue;
        }
        --budget;
        const int r = stepDress(d);
        if (r > 0) {
            ++g_outfitsOn;
            static std::set<uint64_t> logged;
            if (logged.insert(d.model).second && logged.size() < 300)
                logLine("outfits: %s now wears %s look %d%s", nameOf(d.model).c_str(), nameOf(d.src).c_str(), d.look, d.auto_ ? " (auto)" : "");
        } else if (r < 0) {
            d.state = -1;
            d.recheck = g_now + 2.0;
            logLine("outfits: %s: %s look %d wouldn't go on", nameOf(d.model).c_str(), nameOf(d.src).c_str(), d.look);
        }
    }
}

void tickModestyV6() {
    tickStudio();
    if (!s_modesty || !game::check()) return;
    if (g_modelName.empty()) loadModels();
    tickOutfits();
    if (s_modestyPlayer) tickPlayerLooks();  // replaces the older piece-by-piece tickPlayerModesty
}


// ---- Jason and Lucia (showers, swimwear, scenes): their OWN clothes go back on ----
// Not a borrowed outfit: the player model's own whole looks, the first one that covers, remembered per model.
struct PlayerDress { Dressing d; bool active = false, on = false; int look = 0, tries = 0; double next = 0, onAt = 0; };
std::map<Entity, PlayerDress, EntLess> g_plDress;
std::map<uint64_t, int> g_plGoodLook;

bool pedVerdict(const Entity& e, Verdict* out) {
    const uint64_t ped = game::resolve(e);
    const uint64_t meta = ped ? game::metaOf(ped) : 0;
    uint32_t cats[64];
    const int n = meta ? game::categories(meta, cats, 64) : -1;
    if (n < 0) return false;
    *out = judge(cats, n);
    return true;
}

void tickPlayerLooks() {
    if (!s_modesty) return;
    std::vector<Entity> list;
    const Ped self = me();
    if (ENTITY::DOES_ENTITY_EXIST(self)) list.push_back(self);
    for (const Entity& e : g_plOthers) if (e != self) list.push_back(e);
    if (g_plDress.size() > 32) g_plDress.clear();
    for (const Entity& e : list) {
        PlayerDress& p = g_plDress[e];
        if (g_now < p.next) continue;
        p.next = g_now + 0.25;
        if (p.active) {  // putting the look on
            const int r = stepDress(p.d);
            if (r == 0) continue;
            p.active = false;
            if (r < 0) { p.look++; p.next = g_now + 1.0; continue; }
            p.on = true; p.onAt = g_now;
            continue;
        }
        Verdict v;
        if (!pedVerdict(e, &v)) continue;
        const uint64_t model = vh::invoke<uint64_t>(game::kGetEntityModel, e);
        if (!(v.naked || v.revealing)) {
            if (p.on) { g_plGoodLook[model] = p.look; p.on = false; p.tries = 0; }
            continue;
        }
        if (p.on && g_now - p.onAt < 0.6) continue;  // give the look a moment
        if (p.on) {                                    // dressed, still showing: that look doesn't cover, or a scene undressed them again
            if (++p.tries >= 2) { p.look++; p.tries = 0; }
            p.on = false;
            p.next = g_now + 0.5;
            continue;
        }
        const int looks = lookCountOf(model);
        if (looks <= 0) { p.next = g_now + 5.0; continue; }
        if (!p.tries && g_plGoodLook.count(model)) p.look = g_plGoodLook[model];
        p.look %= looks;
        p.d = Dressing();
        p.d.e = e; p.d.model = model; p.d.src = model; p.d.look = p.look;
        p.active = true;
        logLine("player: %s is undressed, putting look %d of their own back on", nameOf(model).c_str(), p.look);
    }
}
