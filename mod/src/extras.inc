// Modesty 6 — Heroes, gun modes, spawner, chaos, vehicle, world and player extras. Included by modesty6_menu.cpp inside
// namespace m6, after everything it uses. The techniques that are not our own (impulse strengths, the ground slam, the
// gravity gun, the particle natives, the body size) come from Kerosene (MIT, github.com/ACDevkit/Kerosene) and ViceMenu (MIT,
// github.com/0x000NULL/vicehook), where they were checked in game on build 1.0.2.1.
namespace fun {

// ---------------------------------------------------------------------------------------------------------------------
// Worker: spawning waits a few frames, so it runs on a script thread of its own and the menu never stutters or closes
// ---------------------------------------------------------------------------------------------------------------------
typedef void (*AddThreadFn)(HMODULE, void (*)());
std::deque<std::function<void()>> g_jobs;
bool g_worker = false;
void workerMain() {
    g_worker = true;
    while (true) {
        if (!g_jobs.empty()) {
            const std::function<void()> f = std::move(g_jobs.front());
            g_jobs.pop_front();
            f();
        }
        scriptWait(0);
    }
}
void startWorker() {
    srand(unsigned(GetTickCount64() ^ (GetCurrentProcessId() * 2654435761u)));
    HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
    AddThreadFn add = vh ? reinterpret_cast<AddThreadFn>(reinterpret_cast<void*>(GetProcAddress(vh, "scriptRegisterAdditionalThread"))) : nullptr;
    if (add) add(g_module, workerMain);
    logLine("extras: worker %s", add ? "asked for" : "not available, spawns run in the menu's thread");
}
bool post(std::function<void()> f, size_t most) {
    if (!g_worker) { f(); return true; }
    if (g_jobs.size() >= most) return false;
    g_jobs.push_back(std::move(f));
    return true;
}

bool post(std::function<void()> f) { return post(std::move(f), 200); }

// ---------------------------------------------------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------------------------------------------------
Vector3 plus(Vector3 a, Vector3 b, float k = 1.f) { return vec(a.x + b.x * k, a.y + b.y * k, a.z + b.z * k); }
Vector3 times(Vector3 a, float k) { return vec(a.x * k, a.y * k, a.z * k); }
Vector3 flat(Vector3 a) { return norm(vec(a.x, a.y, 0.f)); }
float rnd(float a) { return (float(rand() % 2001) / 1000.f - 1.f) * a; }
bool isPed(const Entity& e) { return ENTITY::IS_ENTITY_A_PED(e) != FALSE; }
bool isCar(const Entity& e) { return ENTITY::IS_ENTITY_A_VEHICLE(e) != FALSE; }
void shake(float s) { CAM::SHAKE_GAMEPLAY_CAM(int(joaat("JOLT_SHAKE")), s); }
bool probe(Vector3 from, Vector3 to, const Entity& ignore, Vector3* at, Entity* what = nullptr) {
    const int h = SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(from, to, -1, ignore, 7);
    if (h <= 0) return false;
    alignas(16) uint64_t hit[2] = {}, end[2] = {}, normal[2] = {}, ent[2] = {};
    const uint32_t st = vh::invoke<uint32_t>(0xAEF704E212175383ull, h, hit, end, normal, ent, FALSE);
    if (st != 2 || !(hit[0] & 0xFF)) return false;
    memcpy(at, end, sizeof(Vector3));
    if (!std::isfinite(at->x) || !std::isfinite(at->y) || !std::isfinite(at->z)) return false;
    if (what) { what->a = ent[0]; what->b = ent[1]; }
    return true;
}
// What the middle of the screen is on.
bool look(float range, Vector3* at, Entity* what = nullptr) {
    const Vector3 c = CAM::GET_GAMEPLAY_CAM_COORD(), d = camForward();
    const Vehicle v = myVehicle();
    if (probe(c, plus(c, d, range), v.valid() ? v : me(), at, what)) return true;
    *at = plus(c, d, range);
    return false;
}
std::vector<Ped> g_team;
bool ours(const Entity& e) {
    for (const Ped& t : g_team) if (t == e) return true;
    return false;
}
// The ped or vehicle you look at: hit by the look itself, else the nearest one to the middle of the screen.
Entity target(float range, float cone = 0.96f) {
    Vector3 at;
    Entity e;
    look(range, &at, &e);
    if (e.valid() && exists(e) && e != me() && e != myVehicle() && (isPed(e) || isCar(e))) return e;
    const Vector3 c = CAM::GET_GAMEPLAY_CAM_COORD(), d = camForward();
    Entity best;
    float bd = cone;
    for (const Near& n : around(pos(me()), range)) {
        const float k = dot(norm(sub(n.at, c)), d);
        if (k > bd) { bd = k; best = n.e; }
    }
    return best;
}
void del(const Entity& e) {
    if (!exists(e) || e == myVehicle() || e == me()) return;
    alignas(16) Entity t = e;
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(t, TRUE, TRUE);
    ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&t));
}
// Everything spawned here, oldest first: past the limit the oldest goes, so the game never runs out of room.
std::deque<Entity> g_made;
int s_keep = 25;
void made(const Entity& e) {
    g_made.push_back(e);
    while (int(g_made.size()) > s_keep) {
        const Entity old = g_made.front();
        g_made.pop_front();
        if (old == myVehicle()) { g_made.push_back(old); break; }
        del(old);
    }
}
void clearMade() {
    int n = 0;
    for (const Entity& e : g_made) if (exists(e)) { del(e); ++n; }
    g_made.clear();
    g_team.clear();
    char b[48];
    snprintf(b, sizeof b, "Removed %d things you spawned", n);
    notify(b);
}

// ---- things pushed, floating or frozen for a while ----
struct Held { Entity e; double until; int kind; Vector3 v; };  // 0 frozen, 1 floating, 2 launched
std::vector<Held> g_held;
void letGo(Held& h) {
    if (!exists(h.e)) return;
    if (h.kind == 0) ENTITY::FREEZE_ENTITY_POSITION(h.e, FALSE);
    if (h.kind == 1) ENTITY::SET_ENTITY_HAS_GRAVITY(h.e, TRUE);
}
void hold(const Entity& e, int kind, double secs, Vector3 v = {}) {
    for (Held& h : g_held) if (h.e == e) {
        if (h.kind != kind) letGo(h);
        h.kind = kind; h.until = g_now + secs; h.v = v;
        if (kind == 0) ENTITY::FREEZE_ENTITY_POSITION(e, TRUE);
        if (kind == 1) ENTITY::SET_ENTITY_HAS_GRAVITY(e, FALSE);
        return;
    }
    if (g_held.size() > 60) return;
    if (kind != 0 && isPed(e)) PED::SET_PED_CAN_RAGDOLL(e, TRUE);
    if (kind == 0) { ENTITY::SET_ENTITY_VELOCITY(e, vec(0, 0, 0)); ENTITY::FREEZE_ENTITY_POSITION(e, TRUE); }
    else { ENTITY::FREEZE_ENTITY_POSITION(e, FALSE); ENTITY::SET_ENTITY_DYNAMIC(e, TRUE); }
    if (kind == 1) { ENTITY::SET_ENTITY_HAS_GRAVITY(e, FALSE); if (isPed(e)) push(e, 0, 0, 5.f); }
    g_held.push_back({e, g_now + secs, kind, v});
}
void tickHeld() {
    for (size_t i = 0; i < g_held.size();) {
        Held& h = g_held[i];
        if (!exists(h.e) || g_now > h.until) { letGo(h); g_held[i] = g_held.back(); g_held.pop_back(); continue; }
        if (h.kind != 0) ENTITY::SET_ENTITY_VELOCITY(h.e, h.v);
        ++i;
    }
}
void dropAllHeld() { for (Held& h : g_held) letGo(h); g_held.clear(); }
void launch(const Entity& e, Vector3 v, double secs = 0.25) { hold(e, 2, secs, v); }

// ---- the game's own particle effects ----
struct Fx { int h; double until; };
std::vector<Fx> g_fx;
bool fxReady(const char* asset) {
    const Hash a = joaat(asset);
    if (STREAMING::HAS_NAMED_PTFX_ASSET_LOADED(a)) { GRAPHICS::USE_PARTICLE_FX_ASSET(int(a)); return true; }
    STREAMING::REQUEST_NAMED_PTFX_ASSET(a);
    return false;
}
int fxAt(const char* name, Vector3 at, float scale, double secs, const char* asset = "core") {
    if (g_fx.size() > 48 || !fxReady(asset)) return 0;
    const int h = vh::invoke<int>(0x98DF1D7AC33CD18Cull, int(joaat(name)), at, Vector3{}, scale, FALSE, FALSE, FALSE, FALSE, 0);
    if (h > 0) g_fx.push_back({h, g_now + secs});
    return h;
}
int fxOn(const char* name, const Entity& e, Vector3 off, float scale, double secs, Vector3 rot = {}, const char* asset = "core") {
    if (g_fx.size() > 48 || !fxReady(asset)) return 0;
    const int h = vh::invoke<int>(0x5841BD5608DDAE5Full, int(joaat(name)), e, off, rot, scale, FALSE, FALSE, FALSE, FALSE, 0);
    if (h > 0) g_fx.push_back({h, g_now + secs});
    return h;
}
void fxStop(int& h) {
    if (h > 0) {
        if (GRAPHICS::DOES_PARTICLE_FX_LOOPED_EXIST(h)) GRAPHICS::STOP_PARTICLE_FX_LOOPED(h, FALSE);
        for (size_t i = 0; i < g_fx.size(); ++i) if (g_fx[i].h == h) { g_fx[i] = g_fx.back(); g_fx.pop_back(); break; }
    }
    h = 0;
}
bool fxLives(int h) { return h > 0 && GRAPHICS::DOES_PARTICLE_FX_LOOPED_EXIST(h); }
void tickFx() {
    for (size_t i = 0; i < g_fx.size();) {
        if (g_now < g_fx[i].until) { ++i; continue; }
        if (GRAPHICS::DOES_PARTICLE_FX_LOOPED_EXIST(g_fx[i].h)) GRAPHICS::STOP_PARTICLE_FX_LOOPED(g_fx[i].h, FALSE);
        g_fx[i] = g_fx.back();
        g_fx.pop_back();
    }
}
void boom(Vector3 at, int type = 0, float size = 1.f, float cam = 0.6f) { FIRE::ADD_EXPLOSION(at, type, size, TRUE, FALSE, cam); }
void burn(const Entity& e) {
    FIRE::START_ENTITY_FIRE(e, 1.f, 0, 0);
    fxOn("ent_amb_fire_torch", e, vec(0, 0, 0.2f), 2.f, 6.0);
}
void strike(Vector3 at) {
    MISC::_FORCE_LIGHTNING_FLASH_AT_COORDS(at);
    MISC::FORCE_LIGHTNING_FLASH();
    boom(at, 0, 1.f);
    fxAt("ent_amb_electric_crackle", at, 3.f, 1.5);
}

// ---- lines in the world (webs, beams), cut where they pass behind the camera ----
bool toView(Vector3 w, float* x, float* y, float* z) {
    const Vector3 d = sub(w, CAM::GET_GAMEPLAY_CAM_COORD()), f = camForward();
    const float yaw = camYawRad();
    const Vector3 r = vec(std::cos(yaw), std::sin(yaw), 0.f);
    const Vector3 u = vec(r.y * f.z, -r.x * f.z, r.x * f.y - r.y * f.x);
    *x = dot(d, r); *y = dot(d, u); *z = dot(d, f);
    return *z > 0.15f;
}
void line3(Vector3 a, Vector3 b, float width, uint32_t c) {
    if (!g_drawLine) return;
    float ax, ay, az, bx, by, bz;
    const bool fa = toView(a, &ax, &ay, &az), fb = toView(b, &bx, &by, &bz);
    if (!fa && !fb) return;
    if (!fa || !fb) {
        const float t = (0.15f - az) / (bz - az), cx = ax + (bx - ax) * t, cy = ay + (by - ay) * t;
        if (!fa) { ax = cx; ay = cy; az = 0.15f; } else { bx = cx; by = cy; bz = 0.15f; }
    }
    static float aspect = 16.f / 9.f;
    static double at = -9;
    if (g_now - at > 2.0) {
        at = g_now;
        RECT rc;
        if (GetClientRect(GetForegroundWindow(), &rc) && rc.bottom > 100) aspect = float(rc.right) / float(rc.bottom);
    }
    float fov = CAM::GET_GAMEPLAY_CAM_FOV();
    if (!(fov > 5.f && fov < 150.f)) fov = 50.f;
    const float t = std::tan(fov * 0.5f * 0.01745329f);
    g_drawLine(0.5f + ax / (az * t * aspect) * 0.5f, 0.5f - ay / (az * t) * 0.5f, 0.5f + bx / (bz * t * aspect) * 0.5f, 0.5f - by / (bz * t) * 0.5f, width, c);
}
struct Beam { Vector3 a, b; float w; uint32_t c; double until; };
std::vector<Beam> g_beams;
void beam(Vector3 a, Vector3 b, float w, uint32_t c, double secs) { if (g_beams.size() < 40) g_beams.push_back({a, b, w, c, g_now + secs}); }
void drawBeams() {
    for (size_t i = 0; i < g_beams.size();) {
        const Beam& b = g_beams[i];
        if (g_now > b.until) { g_beams[i] = g_beams.back(); g_beams.pop_back(); continue; }
        line3(b.a, b.b, b.w, b.c);
        ++i;
    }
}
Vector3 hand(const Ped& p, float side = 0.3f) { return ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(p, vec(side, 0.35f, 0.45f)); }
Vector3 eyes(const Ped& p, float side) { return ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(p, vec(side, 0.12f, 0.68f)); }

// ---------------------------------------------------------------------------------------------------------------------
// Models: vehicles (g_vehicles), people, animals, props
// ---------------------------------------------------------------------------------------------------------------------
struct Model { std::string cat, label; uint64_t key; };
std::vector<Model> g_people, g_animals, g_props;
std::vector<std::string> g_vehClasses = {"Anything"};
void loadModels(const char* file, bool peds) {
    FILE* f = fopen((g_dir + "Modesty6\\" + file).c_str(), "r");
    if (!f) f = fopen((g_dir + "Kerosene\\" + file).c_str(), "r");
    if (!f) { logLine("extras: no %s", file); return; }
    char line[1024];
    while (fgets(line, sizeof line, f)) {
        const std::string s = trim(line);
        if (s.empty() || s[0] == '#') continue;
        const std::vector<std::string> p = split(s, '|');
        if (p.size() < 2) continue;
        Model m{trim(p[0]), trim(p[1]), 0};
        std::string low = m.label;
        for (char& c : low) c = char(tolower(uint8_t(c)));
        if (p.size() >= 3 && p[2].rfind("0x", 0) == 0) m.key = strtoull(p[2].c_str() + 2, nullptr, 16);
        if (!m.key) m.key = modelKey(m.label.c_str());
        if (p.size() >= 4 && p[3].rfind("name=", 0) == 0) m.label = p[3].substr(5);
        else {
            for (const char* cut : {"prop_am_", "prop_", "prefab_am_", "cs_", "s_f_x_aa_", "s_m_x_aa_", "s_f_x_", "s_m_x_", "a_f_x_", "a_m_x_", "a_f_", "a_m_", "s_f_", "s_m_"})
                if (m.label.rfind(cut, 0) == 0) { m.label = m.label.substr(strlen(cut)); break; }
            m.label = prettyName(m.label);
        }
        if (!peds) { g_props.push_back(m); continue; }
        // this mod keeps people dressed: nobody whose model is about not being dressed
        bool no = m.cat.rfind("Nightlife", 0) == 0 || m.cat.rfind("Beach", 0) == 0 || m.cat.rfind("Player", 0) == 0 || m.cat.rfind("Mannequin", 0) == 0;
        for (const char* w : {"strip", "nude", "naked", "bikini", "topless", "swim"}) no = no || low.find(w) != std::string::npos;
        if (no) continue;
        if (m.cat.rfind("Animals", 0) == 0) { m.cat = m.cat.size() > 8 ? m.cat.substr(8) : m.cat; g_animals.push_back(m); }
        else g_people.push_back(m);
    }
    fclose(f);
}
const VehEntry* anyVehicle(int cls) {
    static const char* const no[] = {"Trailers & Trains", "Special Versions"};
    for (int tries = 0; tries < 200 && !g_vehicles.empty(); ++tries) {
        const VehEntry& e = g_vehicles[(size_t(rand()) * 32768u + size_t(rand())) % g_vehicles.size()];
        if (cls <= 0 ? (e.cat != no[0] && e.cat != no[1]) : e.cat == g_vehClasses[size_t(cls)]) return &e;
    }
    return nullptr;
}
const Model* anyOf(const std::vector<Model>& l) { return l.empty() ? nullptr : &l[(size_t(rand()) * 32768u + size_t(rand())) % l.size()]; }

const char* const kModes[] = {"Just There", "Friend", "Bodyguard", "Enemy", "Wander Off"};
int s_pedMode = 2, s_pedCount = 1, s_pedWeapon = 1;
const std::vector<std::string> kGuardWeapons = {"Nothing", "Pistol .50", "SMG", "Rifle", "Rocket Launcher", "Random"};
uint32_t groupWeapon(const char* g) {
    std::vector<uint32_t> l;
    for (const CatW& w : kCatWeapons) if (!strcmp(w.group, g)) l.push_back(w.key);
    return l.empty() ? 0x29EB8AE0u : l[size_t(rand()) % l.size()];
}
uint32_t guardWeapon() {
    switch (s_pedWeapon) {
    case 0: return 0;
    case 1: return 0x29EB8AE0u;
    case 2: return groupWeapon("SMGs");
    case 3: return groupWeapon("Assault rifles");
    case 4: return groupWeapon("Launchers");
    default: { static const char* const g[] = {"Pistols", "SMGs", "Shotguns", "Assault rifles", "Melee"}; return groupWeapon(g[rand() % 5]); }
    }
}
Entity myGroup() {
    const Ped p = me();
    Entity g = PED::GET_PED_GROUP_INDEX(p);
    if (!g.valid()) {
        g = PED::CREATE_GROUP(0);
        PED::SET_PED_AS_GROUP_LEADER(p, g, TRUE);
        PED::SET_GROUP_SEPARATION_RANGE(g, 999.f);
    }
    return g;
}
void attack(const Ped& a, const Ped& b) {
    PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(a, TRUE);
    PED::SET_PED_COMBAT_ATTRIBUTES(a, 46, TRUE);
    PED::SET_PED_COMBAT_ATTRIBUTES(a, 5, TRUE);
    TASK::TASK_COMBAT_PED(a, b, 0, 16, 0, 0);
}
void giveRole(const Ped& g, int mode, uint32_t weapon) {
    const Ped p = me();
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(g, TRUE, TRUE);
    if (weapon && (mode == 2 || mode == 3)) giveWeapon(g, weapon);
    if (!exists(g)) return;
    if (mode == 1 || mode == 2) {
        PED::SET_PED_AS_GROUP_MEMBER(g, myGroup());
        PED::SET_PED_RELATIONSHIP_GROUP_HASH(g, PED::GET_PED_RELATIONSHIP_GROUP_HASH(p));
        PED::SET_PED_KEEP_TASK(g, TRUE);
        if (mode == 2) { PED::SET_PED_COMBAT_ABILITY(g, 2); PED::SET_PED_ACCURACY(g, 70); }
        g_team.push_back(g);
    } else if (mode == 3) attack(g, p);
    else if (mode == 4) TASK::TASK_WANDER_STANDARD(g, 10.f, 10);
    else TASK::TASK_STAND_STILL(g, -1);
}
bool makePed(const Model& m, Vector3 at, float heading, Ped* out) {
    Ped g{};
    if (!spawnPed(m.key, at, heading, &g) || !g.valid()) return false;
    made(g);
    *out = g;
    return true;
}
void spawnPeople(const Model& m, int count, int mode) {
    const uint32_t w = guardWeapon();
    for (int i = 0; i < count; ++i)
        post([m, i, mode, w] {
            const Ped p = me();
            const float side = float(i % 5 - 2) * 1.4f, ahead = 3.f + float(i / 5) * 1.6f;
            Ped g;
            if (!makePed(m, ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(p, vec(i ? side : 0.f, ahead, 0.f)), ENTITY::GET_ENTITY_HEADING(p) + 180.f, &g)) {
                if (i == 0) notify("The game refused " + m.label);
                return;
            }
            giveRole(g, mode, w);
            if (i == 0) notify(m.label + ": " + kModes[mode]);
        });
}
void spawnProp(const Model& m, bool drop) {
    post([m, drop] {
        const Ped p = me();
        Object o{};
        const Vector3 at = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(p, vec(0.f, 5.f, drop ? 6.f : 0.f));
        if (!spawnObject(m.key, at, &o) || !o.valid()) { notify("The game refused " + m.label); return; }
        made(o);
        ENTITY::SET_ENTITY_HEADING(o, ENTITY::GET_ENTITY_HEADING(p));
        if (drop) { ENTITY::SET_ENTITY_DYNAMIC(o, TRUE); ENTITY::SET_ENTITY_HAS_GRAVITY(o, TRUE); push(o, 0, 0, -1.f); }
        else OBJECT::PLACE_OBJECT_ON_GROUND_PROPERLY(o, FALSE, FALSE);
        notify("Placed " + m.label);
    });
}
void carAt(const VehEntry& e, Vector3 at, float heading, Vector3 speed, bool explode = false) {
    post([e, at, heading, speed, explode] {
        Vehicle v{};
        if (!spawnVehicle(e.key, at, heading, &v) || !v.valid()) return;
        made(v);
        ENTITY::SET_ENTITY_VISIBLE(v, TRUE);
        if (len(speed) > 0.1f) launch(v, speed, 0.3);
        if (explode) VEHICLE::EXPLODE_VEHICLE(v, TRUE, FALSE, Entity{});
    }, 6);
}

// ---------------------------------------------------------------------------------------------------------------------
// Gun modes: what your bullets do
// ---------------------------------------------------------------------------------------------------------------------
const std::vector<std::string> kGuns = {"Normal", "Vehicle Gun", "People Gun", "Animal Gun", "Prop Gun", "Explosive", "Rockets", "Fire",
    "Lightning", "Gravity", "Freeze", "Push", "Pull", "Delete", "Teleport", "Black Hole", "Nuke", "Shockwave", "Car Bomb", "Bodyguard Gun", "Random Everything"};
int s_gun = 0, s_gunClass = 0;
bool s_gunFly = true;
float s_gunSpeed = 60.f, s_gunPower = 60.f;
double g_gunNext = 0;
void openHole(Vector3 at, double secs);
void nuke(Vector3 at) {
    protect(6.0);
    boom(at, 0, 5.f, 3.f);
    shake(2.f);
    for (int i = 0; i < 10; ++i) {
        const float a = float(i) * 0.628f;
        boom(plus(at, vec(std::cos(a) * 9.f, std::sin(a) * 9.f, 1.f)), 2, 3.f, 1.f);
    }
    for (const Near& n : around(at, 70.f)) { pushAway(n, at, 70.f, 60.f, 0.7f); if (isPed(n.e)) burn(n.e); }
    fxAt("ent_amb_fire_bonfire", at, 5.f, 10.0);
    flash("NUKE");
}
void gunShot(int mode) {
    const Ped p = me();
    Vector3 at;
    Entity e;
    const bool hit = look(200.f, &at, &e);
    const bool thing = e.valid() && exists(e) && (isPed(e) || isCar(e)) && e != p && e != myVehicle();
    if (!thing) e = Entity{};
    const Vector3 d = camForward(), from = plus(plus(pos(p), d, 4.5f), vec(0, 0, 1.f));
    const float heading = ENTITY::GET_ENTITY_HEADING(p);
    const Vector3 speed = times(d, s_gunSpeed);
    switch (mode) {
    case 1: if (const VehEntry* v = anyVehicle(s_gunClass)) s_gunFly || !hit ? carAt(*v, from, heading, speed) : carAt(*v, plus(at, vec(0, 0, 1.5f)), heading, Vector3{}); break;
    case 2: case 3: case 19: {
        const Model* m = anyOf(mode == 3 ? g_animals : g_people);
        if (!m) { notify("peds.txt is missing: reinstall from the Manager"); break; }
        const Model c = *m;
        const bool fly = s_gunFly && mode != 19;
        const Vector3 where = fly ? from : plus(at, vec(0, 0, 1.f));
        post([c, where, heading, speed, fly, mode] {
            Ped g;
            if (!makePed(c, where, heading, &g)) return;
            if (fly) { PED::SET_PED_CAN_RAGDOLL(g, TRUE); launch(g, speed, 0.6); }
            else if (mode == 19) giveRole(g, 2, guardWeapon());
        }, 5);
        break;
    }
    case 4: if (const Model* m = anyOf(g_props)) {
        const Model c = *m;
        post([c, from, speed] {
            Object o{};
            if (!spawnObject(c.key, from, &o) || !o.valid()) return;
            made(o);
            ENTITY::SET_ENTITY_DYNAMIC(o, TRUE);
            launch(o, speed, 0.4);
        }, 5);
        break;
    }
    break;
    case 5: boom(at, 2, 1.f); break;
    case 6: MISC::SHOOT_SINGLE_BULLET_BETWEEN_COORDS_IGNORE_ENTITY_NEW(from, at, 100, TRUE, kJetLauncher, p, TRUE, -1.0f, p, TRUE, TRUE, FALSE, Entity{}); break;
    case 7: if (e.valid()) burn(e); fxAt("ent_amb_fire_bonfire", at, 0.8f, 8.0); break;
    case 8: strike(at); break;
    case 9: if (e.valid()) hold(e, 1, 8.0, vec(0, 0, 1.6f)); break;
    case 10: if (e.valid()) hold(e, 0, 20.0); break;
    case 11: if (e.valid()) launch(e, plus(times(d, s_gunPower), vec(0, 0, s_gunPower * 0.25f)), 0.2); break;
    case 12: if (e.valid()) { const Vector3 b = norm(sub(pos(p), pos(e))); launch(e, plus(times(b, s_gunPower * 0.6f), vec(0, 0, 6.f)), 0.4); } break;
    case 13: if (e.valid()) del(e); break;
    case 14: if (hit) { const Vehicle v = myVehicle(); ENTITY::SET_ENTITY_COORDS_NO_OFFSET(v.valid() ? v : p, vec(at.x - d.x, at.y - d.y, at.z + 1.2f), FALSE, FALSE, FALSE, -1.0f); protect(2.0); } break;
    case 15: openHole(plus(at, vec(0, 0, 4.f)), 6.0); break;
    case 16: nuke(at); break;
    case 17: for (const Near& n : around(at, 12.f)) pushAway(n, at, 12.f, s_gunPower, 0.5f); shake(0.6f); fxAt("veh_air_downwash_dirt", at, 2.f, 1.0); break;
    case 18: if (const VehEntry* v = anyVehicle(s_gunClass)) carAt(*v, plus(at, vec(0, 0, 4.f)), heading, Vector3{}, true); break;
    default: break;
    }
}
void tickGun(const Ped& p) {
    if (!s_gun || g_now < g_gunNext || !PED::IS_PED_SHOOTING(p)) return;
    g_gunNext = g_now + (s_gun == 16 ? 1.5 : s_gun == 15 ? 1.0 : 0.15);
    gunShot(s_gun == 20 ? 1 + rand() % 19 : s_gun);
}

// ---------------------------------------------------------------------------------------------------------------------
// Heroes: pick one and E, Q, X, G are its powers (kept from the game while you're on foot)
// ---------------------------------------------------------------------------------------------------------------------
enum Hero { NOBODY, SPIDER, HULK, IRON, SUPER, FLASH, THOR, JEDI, RIDER, ICE, HERO_COUNT };
struct HeroInfo { const char* name; const char* desc; const char* keys[4]; };
const HeroInfo kHeroes[HERO_COUNT] = {
    {"Off", "Back to a normal person.", {"", "", "", ""}},
    {"Spider-Man", "Swing through the city, climb walls (hold Space at one), web people up.", {"Hold: web swing", "Zip to where you look", "Web someone / yank a car", "Web everyone near"}},
    {"Hulk", "Bigger, unstoppable, throws cars like toys. Huge jumps.", {"Thunder clap", "Smash the ground", "Grab / throw a car", "Rage roar"}},
    {"Iron Man", "Jet flight, repulsors, homing rockets.", {"Repulsor blast", "Rocket barrage", "Fly / land", "Hold: unibeam"}},
    {"Superman", "Fast flight, heat vision, freeze breath.", {"Hold: heat vision", "Freeze breath", "Fly / land", "Super clap"}},
    {"The Flash", "Runs faster than cars, throws lightning, slows time.", {"Throw lightning", "Dash 25 m", "Slow time on / off", "Speed tornado"}},
    {"Thor", "God of thunder.", {"Lightning where you look", "Thunderstorm", "Fly / land", "Hammer slam"}},
    {"Jedi", "Move anything with your mind.", {"Grab / throw", "Force push", "Lift everyone", "Choke who you look at"}},
    {"Ghost Rider", "On fire, and so is everyone you touch.", {"Fireball", "Ring of fire", "Hell bike", "Burn everyone near"}},
    {"Ice King", "Freeze the whole street.", {"Freeze who you look at", "Freeze wave", "Ice dash", "Shatter the frozen"}},
};
int s_hero = 0;
bool s_heroKeys = true;
const int kHeroVk[4] = {'E', 'Q', 'X', 'G'};
bool g_keyNow[4], g_keyWas[4];
bool pressed(int i) { return g_keyNow[i] && !g_keyWas[i]; }
double g_cool[4];
bool ready(int i, double wait) { if (g_now < g_cool[i]) return false; g_cool[i] = g_now + wait; return true; }

struct Web { bool on = false, zip = false; Vector3 at{}; float rope = 0; Vector3 v{}; double since = 0, until = 0; } g_web;
void webOff(const Ped& p, bool leap) {
    if (!g_web.on) return;
    g_web.on = false;
    ENTITY::SET_ENTITY_HAS_GRAVITY(p, TRUE);
    if (leap) {
        const Vector3 f = flat(camForward());
        ENTITY::SET_ENTITY_VELOCITY(p, vec(g_web.v.x + f.x * 5.f, g_web.v.y + f.y * 5.f, std::max(g_web.v.z, 0.f) + 8.f));
    }
    protect(6.0);
}
void webOn(const Ped& p, bool zip) {
    const Vector3 c = pos(p), f = camForward();
    Vector3 at;
    const bool hit = look(150.f, &at);
    if (zip && !hit) { flash("NOTHING TO ZIP TO"); return; }
    if (!zip && (!hit || at.z < c.z + 6.f || len(sub(at, c)) < 8.f)) {  // no building there: the web holds on to the sky, ahead and above
        const Vector3 h = flat(f);
        at = vec(c.x + h.x * 28.f, c.y + h.y * 28.f, c.z + 32.f);
    }
    g_web = Web{};
    g_web.on = true; g_web.zip = zip; g_web.at = at; g_web.since = g_now; g_web.until = g_now + (zip ? 5.0 : 20.0);
    g_web.rope = std::max(8.f, len(sub(at, c)) * 0.92f);
    g_web.v = velocity(p);
    if (!inAir(p)) {
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, vec(c.x, c.y, c.z + 1.4f), FALSE, FALSE, FALSE, -1.0f);
        const Vector3 h = flat(f);
        g_web.v = vec(h.x * 11.f, h.y * 11.f, 9.f);
    }
    ENTITY::SET_ENTITY_HAS_GRAVITY(p, FALSE);
    protect(3.0);
}
void tickSpider(const Ped& p, float dt, bool space) {
    if (pressed(0) && !g_web.on) webOn(p, false);
    if (pressed(1)) webOn(p, true);
    if (g_web.on) {
        const Vector3 c = pos(p);
        Vector3 d = sub(c, g_web.at);
        const float dist = len(d);
        const Vector3 real = velocity(p);
        if (g_now - g_web.since > 0.4 && len(g_web.v) > 10.f && len(real) < len(g_web.v) * 0.25f) g_web.v = times(real, 0.8f);  // ran into something
        if (g_web.zip) {
            if (dist < 3.f || g_now > g_web.until) { g_web.v = vec(0, 0, 3.f); webOff(p, true); }
            else g_web.v = times(d, -48.f / std::max(dist, 0.1f));
        } else {
            if (!g_keyNow[0] || g_now > g_web.until) webOff(p, true);
            else {
                const Vector3 f = flat(camForward());
                const bool w = keyDown('W') || (GetAsyncKeyState('W') & 0x8000), s = keyDown('S') || (GetAsyncKeyState('S') & 0x8000);
                const float drive = w ? 14.f : s ? -10.f : 5.f;
                g_web.v = plus(g_web.v, vec(f.x * drive, f.y * drive, -16.f), dt);
                g_web.rope = std::max(9.f, g_web.rope - 5.f * dt);
                if (dist > g_web.rope) {
                    d = times(d, 1.f / dist);
                    const float out = dot(g_web.v, d);
                    if (out > 0.f) g_web.v = plus(g_web.v, d, -out);
                    g_web.v = plus(g_web.v, d, -std::min(12.f, (dist - g_web.rope) * 3.f) * std::min(1.f, dt * 8.f) * 2.f);
                }
                const float sp = len(g_web.v);
                if (sp > 58.f) g_web.v = times(g_web.v, 58.f / sp);
            }
        }
        if (g_web.on) {
            ENTITY::SET_ENTITY_VELOCITY(p, g_web.v);
            const Vector3 h = hand(p);
            line3(h, g_web.at, 0.0030f, 0xFFFFFFE0u);
            line3(plus(h, vec(0.04f, 0, 0)), plus(g_web.at, vec(0.5f, 0.3f, 0)), 0.0012f, 0xE8F0FFA0u);
            if (g_units) { const Vector3 f = flat(g_web.v); (void)f; ENTITY::SET_ENTITY_HEADING(p, camYawRad()); }
        }
    } else if (space) {  // wall climbing
        const Vector3 c = pos(p), f = ENTITY::GET_ENTITY_FORWARD_VECTOR(p);
        Vector3 at;
        static double top = 0;
        if (probe(c, plus(c, f, 1.1f), p, &at)) {
            ENTITY::SET_ENTITY_VELOCITY(p, vec(f.x * 1.5f, f.y * 1.5f, 7.f));
            protect(3.0);
            top = g_now;
        } else if (g_now - top < 0.3) { ENTITY::SET_ENTITY_VELOCITY(p, vec(f.x * 5.f, f.y * 5.f, 6.f)); top = 0; }
    }
    if (pressed(2) && ready(2, 0.4)) {
        const Entity e = target(60.f);
        if (!e.valid()) { flash("NOBODY THERE"); return; }
        beam(hand(p), pos(e), 0.003f, 0xFFFFFFE0u, 0.35);
        if (isPed(e)) hold(e, 0, 12.0);
        else { const Vector3 b = norm(sub(pos(p), pos(e))); launch(e, plus(times(b, 24.f), vec(0, 0, 7.f)), 0.5); }
    }
    if (pressed(3) && ready(3, 2.0)) {
        for (const Near& n : around(pos(p), 18.f)) if (isPed(n.e) && !ours(n.e)) { hold(n.e, 0, 10.0); beam(hand(p), n.at, 0.002f, 0xFFFFFFC0u, 0.5); }
        flash("WEBBED");
    }
}

// Hulk: the game keeps "size - 1" in two spare corners of the ped's matrix and three copies (found by Kerosene's Body Shape)
bool g_sizeOn = false;
float g_ownSize = 0.f;
void bodySize(const Ped& p, float mul) {
    if (!game::check() || game::state < 0) return;  // another game build: the size isn't where we look
    const uint64_t a = game::resolve(p);
    if (!a) return;
    guarded([&] {
        const float* pm = reinterpret_cast<const float*>(a + 0x40);
        const uint64_t oa = *reinterpret_cast<const uint64_t*>(a + 0x28), ob = *reinterpret_cast<const uint64_t*>(a + 0x38);
        const uint64_t mats[4] = {a + 0x40, oa > 0x10000 ? oa + 0x160 : 0, oa > 0x10000 ? oa + 0x1E0 : 0, ob > 0x10000 ? ob + 0x50 : 0};
        if (g_ownSize == 0.f) g_ownSize = std::fabs(pm[7]) < 0.12f && std::fabs(pm[7] - pm[11]) < 1e-5f ? 1.f + pm[7] : -1.f;
        if (g_ownSize < 0.f) return;
        const float want = std::min(1.28f, g_ownSize * mul) - 1.f;
        for (uint64_t at : mats) {
            if (!at) continue;
            float* m = reinterpret_cast<float*>(at);
            if (!(std::fabs(m[7]) <= 0.3f) || std::fabs(m[7] - m[11]) > 1e-5f) continue;
            if (std::fabs(m[12] - pm[12]) > 1.f || std::fabs(m[13] - pm[13]) > 1.f || std::fabs(m[14] - pm[14]) > 1.f) continue;
            m[7] = m[11] = want;
        }
    });
}
bool s_giant = false;
void tickSize(const Ped& p) {
    static Ped who;
    if (p != who) { who = p; g_ownSize = 0.f; g_sizeOn = false; }
    const bool want = s_giant || s_hero == HULK;
    if (want) { bodySize(p, 1.28f); g_sizeOn = true; }
    else if (g_sizeOn) { bodySize(p, 1.f); g_sizeOn = false; }
}

// Leap up, come down like a truck
struct Slam { bool on = false; double at = 0; float r = 0, k = 0; bool ice = false; } g_slam;
void slam(const Ped& p, float radius, float strength) {
    if (g_slam.on) return;
    g_slam = Slam{true, g_now, radius, strength};
    protect(5.0);
    if (!inAir(p)) {
        const Vector3 c = pos(p);
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, vec(c.x, c.y, c.z + 1.2f), FALSE, FALSE, FALSE, -1.0f);
        ENTITY::SET_ENTITY_VELOCITY(p, vec(0, 0, 13.f));
    } else g_slam.at -= 0.55;
}
void tickSlam(const Ped& p, float dt) {
    if (!g_slam.on) return;
    const double t = g_now - g_slam.at;
    if (t < 0.55) return;
    const Vector3 c = pos(p);
    float gz = c.z - 100.f;
    Vector3 floor;
    if (probe(c, vec(c.x, c.y, c.z - 60.f), p, &floor)) gz = floor.z;
    if (c.z - gz < 1.35f || t > 5.0 || (t > 0.9 && !inAir(p))) {
        g_slam.on = false;
        ENTITY::SET_ENTITY_VELOCITY(p, vec(0, 0, 0));
        for (const Near& n : around(c, g_slam.r)) { pushAway(n, c, g_slam.r, g_slam.k, 0.6f); }
        FIRE::ADD_EXPLOSION(vec(c.x, c.y, c.z - 6.f), 2, 0.5f, TRUE, TRUE, 1.5f);
        fxAt("veh_air_downwash_dirt", vec(c.x, c.y, c.z - 0.9f), 4.f, 1.2);
        shake(1.5f);
        flash("SMASH");
        return;
    }
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, vec(c.x, c.y, std::max(gz + 1.f, c.z - 45.f * dt)), FALSE, FALSE, FALSE, -1.0f);
}

// Carry with the mind (or the Hulk's hands), throw where you look
Entity g_carry;
bool g_overhead = false;
double g_carryKick = 0;
void dropCarry() { if (exists(g_carry)) ENTITY::SET_ENTITY_HAS_GRAVITY(g_carry, TRUE); g_carry = Entity{}; }
void grabOrThrow(const Ped& p, bool overhead, float speed) {
    if (g_carry.valid()) {
        const Entity e = g_carry;
        dropCarry();
        if (exists(e)) launch(e, plus(times(camForward(), speed), vec(0, 0, 3.f)), 0.35);
        return;
    }
    Entity e = target(overhead ? 14.f : 60.f, overhead ? 0.80f : 0.95f);
    if (overhead && !e.valid()) { float best = 9.f; for (const Near& n : around(pos(p), 9.f)) if (n.d < best) { best = n.d; e = n.e; } }
    if (!e.valid()) { flash("NOTHING TO GRAB"); return; }
    if (isPed(e) && inVehicle(e)) { const Vehicle v = PED::GET_VEHICLE_PED_IS_USING(e, FALSE); if (exists(v)) e = v; }
    g_carry = e;
    g_overhead = overhead;
    if (isPed(e)) PED::SET_PED_CAN_RAGDOLL(e, TRUE);
    ENTITY::FREEZE_ENTITY_POSITION(e, FALSE);
    ENTITY::SET_ENTITY_DYNAMIC(e, TRUE);
    ENTITY::SET_ENTITY_HAS_GRAVITY(e, FALSE);
}
void tickCarry(const Ped& p) {
    if (!g_carry.valid()) return;
    if (!exists(g_carry)) { g_carry = Entity{}; return; }
    if (isPed(g_carry) && !PED::IS_PED_RAGDOLL(g_carry) && g_now - g_carryKick > 0.6) { push(g_carry, 0, 0, 5.f); g_carryKick = g_now; }
    const Vector3 c = pos(p);
    const Vector3 want = g_overhead ? vec(c.x, c.y, c.z + 2.8f) : plus(plus(c, camForward(), isCar(g_carry) ? 9.f : 5.f), vec(0, 0, 1.2f));
    Vector3 v = times(sub(want, pos(g_carry)), 7.f);
    const float l = len(v);
    if (l > 55.f) v = times(v, 55.f / l);
    ENTITY::SET_ENTITY_VELOCITY(g_carry, v);
}

int cone(const Ped& p, float range, float width, const std::function<void(const Near&)>& f) {
    const Vector3 c = pos(p), d = camForward();
    int n = 0;
    for (const Near& x : around(c, range)) if (dot(norm(sub(x.at, c)), d) > width && !ours(x.e)) { f(x); ++n; }
    return n;
}
void toggleFly(const Ped& p) { if (g_flying) stopFlying(); else if (!inVehicle(p)) startFlying(); }

int g_jets[2] = {0, 0}, g_headFire = 0;
double g_stormUntil = 0, g_stormNext = 0, g_beamHurt = 0, g_trailAt = 0;
int g_barrage = 0;
double g_barrageNext = 0;
std::vector<Entity> g_barrageAt;
double g_tornadoUntil = 0;
bool g_tornadoMe = false;

void clap(const Ped& p, float k) {
    const Vector3 c = pos(p);
    cone(p, 32.f, 0.45f, [&](const Near& n) { pushAway(n, c, 32.f, k, 0.35f); });
    shake(1.f);
    fxAt("veh_air_downwash_dirt", plus(c, flat(camForward()), 3.f), 3.f, 0.8);
}
void tickHero(const Ped& p, float dt, bool space) {
    const Vector3 c = pos(p);
    Vector3 at;
    Entity e;
    switch (s_hero) {
    case SPIDER: tickSpider(p, dt, space); break;
    case HULK:
        if (pressed(0) && ready(0, 0.8)) { clap(p, 55.f); flash("THUNDER CLAP"); }
        if (pressed(1)) slam(p, 24.f, 45.f);
        if (pressed(2)) grabOrThrow(p, true, 55.f);
        if (pressed(3) && ready(3, 2.0)) { for (const Near& n : around(c, 30.f)) pushAway(n, c, 30.f, 35.f, 0.5f); shake(2.f); flash("RAAARGH"); }
        break;
    case IRON:
        if (pressed(0) && ready(0, 0.3)) {
            look(200.f, &at, &e);
            beam(hand(p), at, 0.006f, 0x9FE8FFFFu, 0.18);
            boom(at, 0, 0.6f, 0.4f);
            for (const Near& n : around(at, 5.f)) pushAway(n, at, 5.f, 25.f, 0.4f);
        }
        if (pressed(1) && ready(1, 2.0)) {
            g_barrage = 5; g_barrageNext = g_now; g_barrageAt.clear();
            cone(p, 150.f, 0.75f, [&](const Near& n) { if (g_barrageAt.size() < 5) g_barrageAt.push_back(n.e); });
        }
        if (pressed(2)) toggleFly(p);
        if (g_keyNow[3]) {
            look(200.f, &at, &e);
            const Vector3 chest = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(p, vec(0, 0.3f, 0.35f));
            line3(chest, at, 0.014f, 0x7FD8FFB0u);
            line3(chest, at, 0.006f, 0xFFFFFFFFu);
            if (g_now >= g_beamHurt) { g_beamHurt = g_now + 0.18; boom(at, 0, 0.7f, 0.2f); }
        }
        break;
    case SUPER:
        if (g_keyNow[0]) {
            look(200.f, &at, &e);
            for (float s : {-0.035f, 0.035f}) { line3(eyes(p, s), at, 0.0055f, 0xFF2A10B0u); line3(eyes(p, s), at, 0.0022f, 0xFFD0B0FFu); }
            if (g_now >= g_beamHurt) {
                g_beamHurt = g_now + 0.3;
                if (e.valid() && exists(e) && (isPed(e) || isCar(e))) { if (isPed(e)) burn(e); else FIRE::START_ENTITY_FIRE(e, 1.f, 0, 0); }
                fxAt("ent_amb_fire_bonfire", at, 0.35f, 2.5);
            }
        }
        if (pressed(1) && ready(1, 1.5)) {
            const int n = cone(p, 28.f, 0.6f, [&](const Near& x) { hold(x.e, 0, 8.0); });
            fxAt("veh_air_downwash_dirt", plus(c, camForward(), 5.f), 2.5f, 1.0);
            flash(n ? "FROZEN" : "FREEZE BREATH");
        }
        if (pressed(2)) toggleFly(p);
        if (pressed(3) && ready(3, 1.0)) clap(p, 60.f);
        break;
    case FLASH:
        if (pressed(0) && ready(0, 0.5)) { look(150.f, &at, &e); beam(hand(p), at, 0.005f, 0xFFE24AFFu, 0.2); strike(at); for (const Near& n : around(at, 6.f)) pushAway(n, at, 6.f, 30.f, 0.4f); }
        if (pressed(1) && ready(1, 0.35)) {
            const Vector3 f = flat(camForward()), from = plus(c, vec(0, 0, 0.3f));
            float d = 25.f;
            if (probe(plus(from, f, 0.5f), plus(from, f, d), p, &at)) d = std::max(0.f, len(sub(at, from)) - 0.9f);
            const Vector3 to = plus(c, f, d);
            beam(from, plus(to, vec(0, 0, 0.3f)), 0.012f, 0xFFD23AA0u, 0.25);
            float gz = 0;
            ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, vec(to.x, to.y, groundZ(to.x, to.y, &gz) && std::fabs(gz - c.z) < 4.f ? gz + 1.f : c.z), FALSE, FALSE, FALSE, -1.0f);
            fxAt("ent_amb_electric_crackle", to, 1.5f, 0.6);
        }
        if (pressed(2)) setSlowmo(!g_slowmo);
        if (pressed(3)) { g_tornadoUntil = g_now + 8.0; g_tornadoMe = true; flash("SPEED TORNADO"); }
        break;
    case THOR:
        if (pressed(0) && ready(0, 0.35)) { look(200.f, &at, &e); strike(at); for (const Near& n : around(at, 9.f)) pushAway(n, at, 9.f, 35.f, 0.5f); }
        if (pressed(1)) { g_stormUntil = g_now + 7.0; flash("THUNDERSTORM"); }
        if (pressed(2)) toggleFly(p);
        if (pressed(3)) slam(p, 20.f, 40.f);
        break;
    case JEDI:
        if (pressed(0)) grabOrThrow(p, false, 60.f);
        if (pressed(1) && ready(1, 0.5)) clap(p, 50.f);
        if (pressed(2) && ready(2, 3.0)) { for (const Near& n : around(c, 28.f)) if (!ours(n.e)) hold(n.e, 1, 5.0, vec(rnd(0.6f), rnd(0.6f), 1.8f)); flash("LIFT"); }
        if (pressed(3) && ready(3, 1.0)) { const Entity v = target(40.f, 0.92f); if (v.valid()) { hold(v, 1, 4.0, vec(0, 0, 0.6f)); flash("CHOKE"); } }
        break;
    case RIDER:
        if (!fxLives(g_headFire)) g_headFire = fxOn("ent_amb_fire_torch", p, vec(0, 0, 0.68f), 1.2f, 1e9);
        if (pressed(0) && ready(0, 0.4)) { look(150.f, &at, &e); beam(hand(p), at, 0.008f, 0xFF7A1AC0u, 0.15); boom(at, 0, 1.f); fxAt("ent_amb_fire_bonfire", at, 1.2f, 7.0); for (const Near& n : around(at, 5.f)) if (isPed(n.e)) burn(n.e); }
        if (pressed(1) && ready(1, 3.0)) { for (int i = 0; i < 12; ++i) { const float a = float(i) * 0.5236f; fxAt("ent_amb_fire_bonfire", plus(c, vec(std::cos(a) * 6.f, std::sin(a) * 6.f, -0.9f)), 0.9f, 8.0); } for (const Near& n : around(c, 9.f)) if (isPed(n.e)) burn(n.e); }
        if (pressed(2) && ready(2, 2.0)) for (size_t i = 1; i < g_vehClasses.size(); ++i) if (g_vehClasses[i].rfind("Motorcycles", 0) == 0) {
            const VehEntry* v = nullptr;
            static const char* const slow[] = {"bmx", "cruiser", "scorcher", "bike", "scooter"};
            for (int t = 0; t < 30 && !v; ++t) { v = anyVehicle(int(i)); if (v) { std::string l = v->label; for (char& ch : l) ch = char(tolower(uint8_t(ch))); for (const char* s : slow) if (l.find(s) != std::string::npos) { v = nullptr; break; } } }
            if (v) { const VehEntry x = *v; post([x] { spawnCar(x); const Vehicle b = g_lastSpawned; if (exists(b)) { ENTITY::SET_ENTITY_INVINCIBLE(b, TRUE); fxOn("ent_amb_fire_torch", b, vec(0, 0.7f, -0.2f), 2.f, 60.0); fxOn("ent_amb_fire_torch", b, vec(0, -0.7f, -0.2f), 2.f, 60.0); } }); }
        }
        if (pressed(3) && ready(3, 2.0)) { for (const Near& n : around(c, 20.f)) if (isPed(n.e) && !ours(n.e)) burn(n.e); flash("BURN"); }
        if (g_now >= g_trailAt && len(velocity(p)) > 3.f) {
            g_trailAt = g_now + 0.45;
            fxAt("ent_amb_fire_bonfire", plus(c, vec(0, 0, -0.95f)), 0.45f, 4.0);
            for (const Near& n : around(c, 1.8f)) if (isPed(n.e) && !ours(n.e)) burn(n.e);
        }
        break;
    case ICE:
        if (pressed(0) && ready(0, 0.25)) { const Entity v = target(80.f); look(80.f, &at); beam(hand(p), v.valid() ? pos(v) : at, 0.007f, 0xA8ECFFE0u, 0.25); if (v.valid()) hold(v, 0, 15.0); }
        if (pressed(1) && ready(1, 2.0)) { int n = 0; for (const Near& x : around(c, 25.f)) if (!ours(x.e)) { hold(x.e, 0, 12.0); ++n; } flash(n ? "FREEZE" : "NOBODY TO FREEZE"); }
        if (pressed(2) && ready(2, 0.8)) { const Vector3 f = camForward(); ENTITY::SET_ENTITY_VELOCITY(p, vec(f.x * 30.f, f.y * 30.f, 5.f)); protect(2.0); }
        if (pressed(3)) {
            int n = 0;
            for (Held& h : g_held) if (h.kind == 0 && exists(h.e)) { const Vector3 q = pos(h.e); h.until = 0; launch(h.e, vec(rnd(20.f), rnd(20.f), 14.f), 0.2); boom(q, 0, 0.5f, 0.2f); if (++n >= 12) break; }
            flash(n ? "SHATTER" : "NOBODY'S FROZEN");
        }
        break;
    default: break;
    }
    if (g_barrage > 0 && g_now >= g_barrageNext) {
        g_barrageNext = g_now + 0.18;
        --g_barrage;
        look(250.f, &at);
        if (!g_barrageAt.empty()) { const Entity t = g_barrageAt[size_t(g_barrage) % g_barrageAt.size()]; if (exists(t)) at = pos(t); }
        const Vector3 from = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(p, vec(g_barrage % 2 ? 0.5f : -0.5f, 2.2f, 0.9f));
        MISC::SHOOT_SINGLE_BULLET_BETWEEN_COORDS_IGNORE_ENTITY_NEW(from, at, 100, TRUE, kJetLauncher, p, TRUE, -1.0f, p, TRUE, TRUE, FALSE, Entity{});
    }
    // Iron Man's boots
    const bool jets = s_hero == IRON && g_flying;
    for (int i = 0; i < 2; ++i) {
        if (!jets) { fxStop(g_jets[i]); continue; }
        if (!fxLives(g_jets[i])) g_jets[i] = fxOn("veh_plane_afterburner", p, vec(i ? 0.12f : -0.12f, -0.1f, -0.95f), 0.12f, 1e9, vec(g_units == 1 ? -90.f : -1.5708f, 0, 0), "veh_core");
        if (g_jets[i] > 0) GRAPHICS::SET_PARTICLE_FX_LOOPED_EVOLUTION(g_jets[i], int(joaat("throttle")), std::min(1.f, 0.35f + len(g_flyVel) / 60.f), TRUE);
    }
}
bool heroStrong() { return s_hero == HULK || s_hero == SUPER || s_hero == THOR || s_hero == IRON; }
bool heroJumps() { return s_hero == HULK || s_hero == SPIDER || s_hero == SUPER; }
bool heroFlies() { return s_hero == IRON || s_hero == SUPER || s_hero == THOR; }
float heroSpeed() { return s_hero == FLASH ? 6.f : s_hero == HULK || s_hero == SPIDER ? 1.8f : 0.f; }
float flyMul() { return s_hero == SUPER ? 2.f : s_hero == IRON ? 1.6f : 1.f; }
void setHero(int h) {
    const Ped p = me();
    if (g_web.on) webOff(p, false);
    dropCarry();
    g_slam.on = false;
    g_stormUntil = 0;
    fxStop(g_headFire); fxStop(g_jets[0]); fxStop(g_jets[1]);
    if (g_flying && !s_flight) stopFlying();
    if (s_hero == FLASH && g_slowmo) setSlowmo(false);
    s_hero = h;
    if (h) { flash(kHeroes[h].name); notify(std::string("You are ") + kHeroes[h].name + " (keys: E, Q, X, G)"); } else notify("Back to normal");
}
void heroes(const Ped& p, float dt) {
    const bool foot = !inVehicle(p) && !ENTITY::IS_ENTITY_DEAD(p);
    const bool live = s_hero && foot && g_powerKeysOk && !g_studio;
    if (!live && g_web.on) webOff(p, false);
    if (s_hero) {
        if (live && g_blockKey) for (int k : kHeroVk) g_blockKey(k);
        for (int i = 0; i < 4; ++i) { g_keyWas[i] = g_keyNow[i]; g_keyNow[i] = live && (GetAsyncKeyState(kHeroVk[i]) & 0x8000) != 0; }
        static double safe = 0;
        if (g_now >= safe) { safe = g_now + 0.5; protect(1.5); if (s_hero == RIDER) { FIRE::STOP_ENTITY_FIRE(p, FALSE, FALSE); } }
        if (foot) tickHero(p, dt, live && (GetAsyncKeyState(VK_SPACE) & 0x8000) != 0);
    }
    tickSlam(p, dt);
    tickCarry(p);
    tickSize(p);
    if (g_now < g_stormUntil && g_now >= g_stormNext) {
        g_stormNext = g_now + 0.35;
        const std::vector<Near> l = around(pos(p), 60.f);
        const Vector3 c = pos(p);
        const Vector3 at = !l.empty() && rand() % 3 ? l[size_t(rand()) % l.size()].at : vec(c.x + rnd(40.f), c.y + rnd(40.f), c.z);
        if (len(sub(at, c)) > 6.f) strike(at);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Chaos
// ---------------------------------------------------------------------------------------------------------------------
bool s_carRain, s_pedRain, s_animalRain, s_meteors, s_quake, s_riot, s_hate, s_flee, s_force, s_magnet, s_chain, s_lowGrav, s_bounce, s_tornado, s_disco, s_auto, s_storm, s_carnado, s_freezeAll;
int s_rainRate = 2, s_autoEvery = 20;
double g_rainNext = 0, g_meteorNext = 0, g_quakeNext = 0, g_quakeCam = 0, g_riotNext = 0, g_fieldNext = 0, g_chainNext = 0, g_autoNext = 0, g_bounceNext = 0, g_boltNext = 0;
struct Hole { bool on = false; Vector3 at{}; double until = 0; int fx[4] = {}; } g_hole;
void openHole(Vector3 at, double secs) {
    for (int& h : g_hole.fx) fxStop(h);
    g_hole = Hole{true, at, g_now + secs, {}};
    g_hole.fx[0] = fxAt("veh_engine_smoke_plane", at, 3.5f, secs);
    g_hole.fx[1] = fxAt("ent_amb_electric_crackle", at, 3.f, secs);
    g_hole.fx[2] = fxAt("ent_anm_electric_sparks_burst_loop", at, 2.5f, secs);
    g_hole.fx[3] = fxAt("ent_amb_electric_sparks_lrg", at, 2.f, secs);
}
void tickHole() {
    if (!g_hole.on) return;
    const Vector3 c = g_hole.at;
    if (g_now > g_hole.until) {
        g_hole.on = false;
        boom(c, 0, 3.f, 1.5f);
        for (const Near& n : around(c, 25.f)) pushAway(n, c, 25.f, 45.f, 0.5f);
        return;
    }
    static double next = 0;
    if (g_now < next) return;
    next = g_now + 0.08;
    for (const Near& n : around(c, 45.f)) {
        if (ours(n.e)) continue;
        if (isPed(n.e)) PED::SET_PED_CAN_RAGDOLL(n.e, TRUE);
        if (n.d < 2.5f && isPed(n.e)) { ENTITY::SET_ENTITY_HEALTH(n.e, 0, Entity{}, FALSE, FALSE); continue; }
        const Vector3 in = norm(sub(c, n.at));
        const Vector3 v = plus(times(in, 9.f + 10.f * (1.f - n.d / 45.f)), vec(-in.y * 8.f, in.x * 8.f, 0.f));
        if (isPed(n.e) && !PED::IS_PED_RAGDOLL(n.e)) push(n.e, 0, 0, 4.f);
        ENTITY::SET_ENTITY_VELOCITY(n.e, v);
    }
}
struct Tornado { bool on = false; Vector3 at{}; int fx[8] = {}; double next = 0; float dir = 0; } g_twister;
void tickTornado(const Ped& p, float dt) {
    const bool want = s_tornado || s_carnado || g_now < g_tornadoUntil;
    if (!want) {
        if (g_twister.on) { for (int& h : g_twister.fx) fxStop(h); g_twister.on = false; }
        return;
    }
    const Vector3 c = pos(p);
    if (!g_twister.on) {
        g_twister = Tornado{};
        g_twister.on = true;
        g_twister.at = plus(c, flat(camForward()), g_now < g_tornadoUntil ? 0.f : 35.f);
    }
    if (g_now < g_tornadoUntil && g_tornadoMe) g_twister.at = c;
    else {
        g_twister.dir += rnd(1.5f) * dt;
        Vector3 to = plus(vec(std::cos(g_twister.dir), std::sin(g_twister.dir), 0), flat(sub(c, g_twister.at)), len(sub(c, g_twister.at)) > 60.f ? 2.f : 0.f);
        g_twister.at = plus(g_twister.at, flat(to), 6.f * dt);
        float gz;
        if (groundZ(g_twister.at.x, g_twister.at.y, &gz) && std::fabs(gz - g_twister.at.z) < 40.f) g_twister.at.z = gz;
    }
    for (int i = 0; i < 8; ++i) {
        const float a = float(g_now) * 5.f + float(i) * 0.8f, h = float(i) * 5.f, r = 1.5f + float(i) * 1.6f;
        const Vector3 at = plus(g_twister.at, vec(std::cos(a) * r, std::sin(a) * r, h));
        if (!fxLives(g_twister.fx[i])) g_twister.fx[i] = fxAt(i ? "veh_engine_smoke_plane" : "veh_air_downwash_dirt", at, 2.f + float(i) * 0.5f, 1e9);
        else GRAPHICS::SET_PARTICLE_FX_LOOPED_OFFSETS(g_twister.fx[i], at, Vector3{});
    }
    if (g_now < g_twister.next) return;
    g_twister.next = g_now + 0.08;
    for (const Near& n : around(g_twister.at, 32.f)) {
        if (ours(n.e)) continue;
        const float dx = n.at.x - g_twister.at.x, dy = n.at.y - g_twister.at.y, r = std::max(0.5f, std::sqrt(dx * dx + dy * dy)), h = n.at.z - g_twister.at.z;
        if (isPed(n.e)) { PED::SET_PED_CAN_RAGDOLL(n.e, TRUE); if (!PED::IS_PED_RAGDOLL(n.e)) push(n.e, 0, 0, 5.f); }
        const float in = r > 9.f ? -7.f : 3.f;
        ENTITY::SET_ENTITY_VELOCITY(n.e, vec(-dy / r * 20.f + dx / r * in, dx / r * 20.f + dy / r * in, h > 35.f ? -4.f : 9.f));
    }
    static double feed = 0;
    if (s_carnado && g_now >= feed) { feed = g_now + 1.5; if (const VehEntry* v = anyVehicle(0)) carAt(*v, plus(g_twister.at, vec(rnd(10.f), rnd(10.f), 14.f)), rnd(180.f), vec(10, 0, 5)); }
}
void everyoneAttackMe() { const Ped p = me(); for (const Near& n : around(pos(p), 60.f)) if (isPed(n.e) && !ours(n.e)) attack(n.e, p); }
void allCars(const std::function<void(const Near&)>& f) { int n = 0; for (const Near& x : around(pos(me()), 90.f)) if (isCar(x.e)) { f(x); ++n; } if (!n) notify("No vehicles near you"); }
struct Surprise { const char* name; void (*fn)(); };
const Surprise kSurprises[] = {
    {"Every car jumps", [] { allCars([](const Near& n) { push(n.e, 0, 0, 14.f); }); }},
    {"Car avalanche", [] { const Vector3 c = pos(me()); for (int i = 0; i < 5; ++i) if (const VehEntry* v = anyVehicle(0)) carAt(*v, plus(c, vec(rnd(18.f), rnd(18.f), 25.f + float(i) * 4.f)), rnd(180.f), vec(0, 0, -5)); }},
    {"Everybody hates you", everyoneAttackMe},
    {"Zero gravity", [] { for (const Near& n : around(pos(me()), 50.f)) hold(n.e, 1, 7.0, vec(rnd(1.f), rnd(1.f), 2.f)); }},
    {"Everyone freezes", [] { for (const Near& n : around(pos(me()), 60.f)) hold(n.e, 0, 8.0); }},
    {"Black hole", [] { openHole(plus(plus(pos(me()), flat(camForward()), 28.f), vec(0, 0, 7.f)), 7.0); }},
    {"Tornado", [] { g_tornadoUntil = g_now + 15.0; g_tornadoMe = false; }},
    {"Lightning storm", [] { g_stormUntil = g_now + 8.0; }},
    {"Launch pad", [] { protect(10.0); const Vehicle v = myVehicle(); if (v.valid()) push(v, 0, 0, 30.f); else { const Ped p = me(); const Vector3 c = pos(p); ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, vec(c.x, c.y, c.z + 1.4f), FALSE, FALSE, FALSE, -1.0f); ENTITY::SET_ENTITY_VELOCITY(p, vec(0, 0, 35.f)); } }},
    {"Random weather", [] { s_weather = rand() % int(kWeatherIds.size()); applyWeather(); }},
    {"Random time", [] { CLOCK::SET_CLOCK_TIME(rand() % 24, 0, 0, FALSE); }},
    {"Animal stampede", [] { const Vector3 c = pos(me()), f = flat(camForward()); for (int i = 0; i < 5; ++i) if (const Model* m = anyOf(g_animals)) { const Model x = *m; const Vector3 at = plus(plus(c, f, 18.f), vec(rnd(6.f), rnd(6.f), 1.f)); post([x, at] { Ped g; if (makePed(x, at, 0, &g)) attack(g, me()); }, 12); } }},
    {"5 stars", [] { setWanted(5); }},
    {"New ride", [] { if (const VehEntry* v = anyVehicle(0)) { const VehEntry x = *v; post([x] { spawnCar(x); }); } }},
    {"Bullet time", [] { setSlowmo(true); }},
    {"Free bodyguards", [] { if (const Model* m = anyOf(g_people)) spawnPeople(*m, 3, 2); }},
    {"Everything explodes", [] { protect(4.0); int n = 0; allCars([&](const Near& x) { if (n++ < 8) VEHICLE::EXPLODE_VEHICLE(x.e, TRUE, FALSE, Entity{}); }); }},
    {"Drunk", [] { PED::_SET_PED_DRUNKNESS(me(), TRUE, 1.f); }},
};
void surprise() {
    const Surprise& s = kSurprises[size_t(rand()) % (sizeof kSurprises / sizeof kSurprises[0])];
    if (g_slowmo) setSlowmo(false);
    s.fn();
    notify(std::string("CHAOS: ") + s.name);
}
void tickChaos(const Ped& p, float dt) {
    const Vector3 c = pos(p);
    if ((s_carRain || s_pedRain || s_animalRain) && g_now >= g_rainNext) {
        static const double every[] = {4.0, 2.0, 1.0, 0.5};
        g_rainNext = g_now + every[std::max(0, std::min(3, s_rainRate))];
        const Vector3 at = plus(c, vec(rnd(30.f), rnd(30.f), 40.f));
        if (s_carRain) if (const VehEntry* v = anyVehicle(s_gunClass)) carAt(*v, at, rnd(180.f), vec(rnd(4.f), rnd(4.f), -12.f));
        for (int k = 0; k < 2; ++k) if (k ? s_animalRain : s_pedRain) if (const Model* m = anyOf(k ? g_animals : g_people)) {
            const Model x = *m;
            const Vector3 q = plus(at, vec(rnd(8.f), rnd(8.f), -10.f));
            post([x, q] { Ped g; if (makePed(x, q, rnd(180.f), &g)) { PED::SET_PED_CAN_RAGDOLL(g, TRUE); launch(g, vec(rnd(3.f), rnd(3.f), -10.f), 0.5); } }, 6);
        }
    }
    if (s_meteors && g_now >= g_meteorNext) {
        g_meteorNext = g_now + 0.9;
        Vector3 at = plus(c, vec(rnd(45.f), rnd(45.f), 0.f));
        if (len(sub(at, c)) > 9.f) {
            float gz;
            if (groundZ(at.x, at.y, &gz) && std::fabs(gz - c.z) < 30.f) at.z = gz;
            const Vector3 sky = plus(at, vec(rnd(25.f), rnd(25.f), 70.f));
            MISC::SHOOT_SINGLE_BULLET_BETWEEN_COORDS_IGNORE_ENTITY_NEW(sky, at, 100, TRUE, kJetLauncher, p, TRUE, -1.0f, p, TRUE, TRUE, FALSE, Entity{});
            fxAt("ent_amb_fire_bonfire", at, 1.5f, 6.0);
        }
    }
    if (s_quake) {
        if (g_now >= g_quakeCam) { g_quakeCam = g_now + 0.35 + (rand() % 30) / 100.0; shake(0.6f); }
        if (g_now >= g_quakeNext) {
            g_quakeNext = g_now + 0.15;
            for (const Near& n : around(c, 60.f)) {
                if (isPed(n.e)) { if (rand() % 40 == 0) { PED::SET_PED_CAN_RAGDOLL(n.e, TRUE); push(n.e, rnd(3.f), rnd(3.f), 4.f); } }
                else if (rand() % 3 == 0) push(n.e, rnd(1.4f), rnd(1.4f), 1.6f);
            }
        }
    }
    if ((s_riot || s_hate) && g_now >= g_riotNext) {
        g_riotNext = g_now + 2.0;
        std::vector<Ped> crowd;
        for (const Near& n : around(c, 60.f)) if (isPed(n.e) && !ours(n.e) && !PED::IS_PED_DEAD_OR_DYING(n.e, TRUE) && crowd.size() < 20) crowd.push_back(n.e);
        for (size_t i = 0; i < crowd.size(); ++i) {
            const Ped t = s_hate && (!s_riot || rand() % 3 == 0) ? p : crowd.size() > 1 ? crowd[(i + 1 + size_t(rand()) % (crowd.size() - 1)) % crowd.size()] : p;
            if (!PED::IS_PED_IN_COMBAT(crowd[i], Entity{})) attack(crowd[i], t);
        }
    }
    if (s_flee) PLAYER::SET_ALL_RANDOM_PEDS_FLEE_THIS_FRAME(p);
    if ((s_force || s_magnet) && g_now >= g_fieldNext) {
        g_fieldNext = g_now + 0.12;
        const float r = s_force ? 12.f : 45.f;
        const Vehicle mine = myVehicle();
        for (const Near& n : around(c, r)) {
            if (ours(n.e) || n.e == mine) continue;
            if (s_force) pushAway(n, c, r, 14.f, 0.4f);
            else if (isCar(n.e) && n.d > 6.f) { const Vector3 in = norm(sub(c, n.at)); ENTITY::SET_ENTITY_VELOCITY(n.e, plus(times(in, 14.f), vec(0, 0, 1.f))); }
        }
    }
    if (s_chain && g_now >= g_chainNext) {
        g_chainNext = g_now + 0.6;
        const std::vector<Near> l = around(c, 80.f);
        for (const Near& a : l) {
            if (!isCar(a.e) || !ENTITY::IS_ENTITY_DEAD(a.e)) continue;
            for (const Near& b : l) if (isCar(b.e) && !ENTITY::IS_ENTITY_DEAD(b.e) && len(sub(a.at, b.at)) < 9.f) { VEHICLE::EXPLODE_VEHICLE(b.e, TRUE, FALSE, Entity{}); break; }
        }
    }
    if ((s_bounce || s_lowGrav || s_freezeAll) && g_now >= g_bounceNext) {
        g_bounceNext = g_now + (s_bounce ? 1.2 : 0.4);
        for (const Near& n : around(c, 60.f)) {
            if (s_freezeAll) { if (!ours(n.e)) hold(n.e, 0, 1.0); continue; }
            if (!isCar(n.e)) continue;
            if (s_bounce) push(n.e, 0, 0, 6.f);
            else push(n.e, 0, 0, 2.6f);
        }
    }
    if (s_storm && g_now >= g_boltNext) { g_boltNext = g_now + 1.5; const Vector3 at = plus(c, vec(rnd(50.f), rnd(50.f), 0.f)); if (len(sub(at, c)) > 10.f) strike(at); }
    if (s_auto && g_now >= g_autoNext) { g_autoNext = g_now + s_autoEvery; surprise(); }
    tickTornado(p, dt);
    tickHole();
}

// ---------------------------------------------------------------------------------------------------------------------
// Vehicles
// ---------------------------------------------------------------------------------------------------------------------
bool s_carFly, s_rainbow, s_seatbelt, s_ram, s_carInvis, s_speedo, s_carTrail, s_autoDrive, s_grip;
int s_engine = 0, s_siren = 0;
const std::vector<std::string> kEngine = {"Normal", "x2", "x5", "x10", "x25", "x50"};
const float kEngineX[] = {1.f, 2.f, 5.f, 10.f, 25.f, 50.f};
Vehicle g_flown;
double g_paintNext = 0;
Vehicle needCar() { const Vehicle v = myVehicle(); if (!v.valid()) notify("Get in a vehicle first"); return v; }
void part(const Vehicle& v, uint32_t id) { vh::invoke<void>(0xF8D9720AB9633C40ull, v, int(id)); }
void randomLook(bool all) {
    const Vehicle v = needCar();
    if (!v.valid()) return;
    for (const CatL& l : kCatLooks) { if (!all && strncmp(l.name, "Paint", 5)) continue; part(v, l.ids[size_t(rand()) % size_t(l.count)]); }
    notify(all ? "New look" : "New paint");
}
void maxTune() {
    const Vehicle v = needCar();
    if (!v.valid()) return;
    for (const CatL& l : kCatPerf) part(v, l.ids[l.count - 1]);
    notify("Performance parts on");
}
void tickCars(const Ped& p) {
    const Vehicle v = myVehicle();
    if (g_flown.valid() && (!s_carFly || v != g_flown)) { if (exists(g_flown)) VEHICLE::SET_VEHICLE_GRAVITY(g_flown, TRUE); g_flown = Vehicle{}; }
    if (!v.valid()) return;
    const bool keys = g_powerKeysOk;
    auto k = [&](int c) { return keys && ((GetAsyncKeyState(c) & 0x8000) || keyDown(c)); };
    if (s_carFly && !g_mk2.on) {
        g_flown = v;
        VEHICLE::SET_VEHICLE_GRAVITY(v, FALSE);
        static Vector3 cur{};
        const Vector3 f = camForward();
        const float want = (k('W') ? 1.f : k('S') ? -0.5f : 0.f) * (k(VK_SHIFT) ? 95.f : 45.f), up = (k(VK_SPACE) ? 14.f : 0.f) - (k(VK_CONTROL) ? 14.f : 0.f);
        const Vector3 t = plus(times(f, want), vec(0, 0, up));
        cur = plus(cur, sub(t, cur), 0.12f);
        ENTITY::SET_ENTITY_VELOCITY(v, cur);
        const float unit = g_units == 1 ? 57.2957795f : 1.f;
        if (g_units && want != 0.f) ENTITY::SET_ENTITY_ROTATION(v, vec(std::asin(std::max(-0.9f, std::min(0.9f, f.z))) * unit, 0, camYawRad() * unit), 2, TRUE);
    }
    if (s_engine) VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(v, kEngineX[s_engine]);
    if (s_rainbow && g_now >= g_paintNext) {
        g_paintNext = g_now + 0.7;
        static int i = 0;
        ++i;
        part(v, kCatLooks[0].ids[i % kCatLooks[0].count]);
    }
    if (s_ram && len(velocity(v)) > 8.f) {
        static double next = 0;
        if (g_now >= next) {
            next = g_now + 0.1;
            const Vector3 c = pos(v), f = norm(velocity(v));
            for (const Near& n : around(c, 9.f)) if (n.e != v && dot(norm(sub(n.at, c)), f) > 0.4f) push(n.e, f.x * 25.f, f.y * 25.f, 12.f);
        }
    }
    if (s_grip && !inAir(p) && len(velocity(v)) > 10.f && !s_carFly) push(v, 0, 0, -0.35f);
    if (s_carTrail && len(velocity(v)) > 6.f && g_now >= g_trailAt) { g_trailAt = g_now + 0.2; fxAt("ent_amb_fire_bonfire", ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(v, vec(0, -2.8f, -0.4f)), 0.6f, 4.0); }
    static double slow = 0;
    if (g_now >= slow) {
        slow = g_now + 0.5;
        if (s_seatbelt && !g_mk2.on) PED::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(p, 1);
        if (s_carInvis) ENTITY::SET_ENTITY_VISIBLE(v, FALSE);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Player and world
// ---------------------------------------------------------------------------------------------------------------------
bool s_stamina, s_copsBlind, s_allBlind, s_fireproofTouch, s_noCops, s_thermal, s_night, s_coords, s_fps, s_clock, s_drunk;
int s_traffic = 2, s_crowd = 2, s_wind = 0, s_waves = 2, s_regen = 0, s_filter = 0;
const std::vector<std::string> kDensityNames = {"None", "Half", "Normal", "x2", "x3"};
const float kDensity[] = {0.f, 0.5f, 1.f, 2.f, 3.f};
const std::vector<std::string> kWindNames = {"Normal", "None", "Breeze", "Strong", "Hurricane"};
const float kWind[] = {-1.f, 0.f, 6.f, 14.f, 40.f};
const std::vector<std::string> kWaveNames = {"Flat", "Calm", "Normal", "Big", "Huge"};
const float kWaves[] = {0.f, 0.5f, 1.f, 3.f, 8.f};
const std::vector<std::string> kFilterNames = {"Off", "Black & White", "Security Camera", "Fuzzy Camera", "Old Arcade TV", "Party Mode", "Trippy", "Trippy 2", "Red Room", "Dream",
    "Flashback", "Night Vision", "Sniper Scope", "Drone Camera", "Mirror World", "High Contrast", "Cheat Look 1", "Cheat Look 2", "Cheat Look 3", "Cheat Look 4", "Cheat Look 5",
    "Cheat Look 6", "Cheat Look 7", "Cheat Look 8", "Photo Filter 1", "Photo Filter 2", "Photo Filter 3", "Photo Filter 4", "Super Vibrant", "Swamp Fever"};
const char* const kFilters[] = {"", "CAMERA_BW", "CAMERA_secuirity", "CAMERA_secuirity_FUZZ", "Overlay_ArcadeCabinetCRT", "PartyMode_01", "MKU_drugtrip", "MKU_drugtrip_animated", "MKU_drugtripRedroom", "Game_MeditationEndSuccess",
    "MissionFlashback", "EquipmentNightVision", "Equipment_ScopeSniper", "Equipment_DroneLens", "PhotoMode_TransformMirrorX", "Mode_HiContrast", "Cheat_Code_01", "Cheat_Code_02", "Cheat_Code_03", "Cheat_Code_04", "Cheat_Code_05",
    "Cheat_Code_08", "Cheat_Code_10", "Cheat_Code_13", "PhotoMode_FilterSpecial05", "PhotoMode_FilterSpecial07", "PhotoMode_FilterSpecial08", "PhotoMode_FilterSpecial10", "PhotoMode_VibrancyMax", "Mission_MisterMangrove"};
void applyFilter() {
    if (!s_filter) { GRAPHICS::CLEAR_TIMECYCLE_MODIFIER(); return; }
    GRAPHICS::SET_TRANSITION_TIMECYCLE_MODIFIER(int(joaat(kFilters[s_filter])), 0.f);
}
void addCash() {
    HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
    typedef BOOL (*Fn)();
    const Fn f = vh ? reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(vh, "addStoryCash"))) : nullptr;
    if (!f) { notify("Needs a newer ViceHook"); return; }
    post([f] { notify(f() ? "Cash added" : "The game's cash cheat didn't run (try again in free roam)"); });
}
void tickMisc(const Ped& p) {
    if (s_traffic != 2) {
        VEHICLE::SET_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[s_traffic]);
        VEHICLE::SET_RANDOM_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[s_traffic]);
        VEHICLE::SET_PARKED_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[s_traffic]);
    }
    if (s_crowd != 2) { PED::SET_PED_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[s_crowd]); PED::SET_SCENARIO_PED_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[s_crowd]); }
    static double next = 0;
    if (g_now < next) return;
    next = g_now + 0.5;
    if (s_stamina) PED::_RESTORE_PED_STAMINA(p, 100.f);
    if (s_copsBlind) PLAYER::SET_POLICE_IGNORE_PLAYER(p, TRUE);
    if (s_allBlind) PLAYER::SET_EVERYONE_IGNORE_PLAYER(p, TRUE);
    if (s_noCops) PED::SET_CREATE_RANDOM_COPS(FALSE);
    if (s_drunk) PED::_SET_PED_DRUNKNESS(p, TRUE, 1.f);
    if (s_fireproofTouch) for (const Near& n : around(pos(p), 2.f)) if (isPed(n.e) && !ours(n.e)) burn(n.e);
    if (s_regen) { const int h = ENTITY::GET_ENTITY_HEALTH(p), m = ENTITY::GET_ENTITY_MAX_HEALTH(p, FALSE); if (h > 0 && h < m) ENTITY::SET_ENTITY_HEALTH(p, std::min(m, h + (s_regen == 1 ? 3 : 15)), Entity{}, FALSE, FALSE); }
    g_team.erase(std::remove_if(g_team.begin(), g_team.end(), [](const Ped& g) { return !exists(g) || ENTITY::IS_ENTITY_DEAD(g); }), g_team.end());
}
void drawInfo() {
    drawBeams();
    float y = 0.955f;
    char b[96];
    const uint32_t c = 0xF4EFFBE0u;
    if (s_speedo) if (const Vehicle v = myVehicle(); v.valid()) { snprintf(b, sizeof b, "%.0f km/h", len(velocity(v)) * 3.6f); text(b, 0.5f, 0.90f, 0.034f, col::gold, 1, true); }
    if (s_coords) { const Vector3 q = pos(me()); snprintf(b, sizeof b, "X %.1f   Y %.1f   Z %.1f", q.x, q.y, q.z); text(b, 0.985f, y, 0.014f, c, 2, true); y -= 0.02f; }
    if (s_clock) { snprintf(b, sizeof b, "%02d:%02d", CLOCK::GET_CLOCK_HOURS(), CLOCK::GET_CLOCK_MINUTES()); text(b, 0.985f, y, 0.014f, c, 2, true); y -= 0.02f; }
    if (s_fps) {
        static double from = 0; static int n = 0, shown = 0;
        ++n;
        if (g_now - from >= 1.0) { shown = int(n / (g_now - from) + 0.5); n = 0; from = g_now; }
        snprintf(b, sizeof b, "%d FPS", shown); text(b, 0.985f, y, 0.014f, c, 2, true);
    }
    if (s_hero && s_heroKeys && !g_open && !inVehicle(me())) {
        const HeroInfo& h = kHeroes[s_hero];
        const float x = 0.835f, w = 0.15f;
        drawRect(x, 0.70f, w, 0.128f, col::panel);
        drawRect(x, 0.70f, w, 0.0025f, col::gold);
        std::string n = h.name;
        for (char& ch : n) ch = char(toupper(uint8_t(ch)));
        text(n, x + 0.010f, 0.708f, 0.0155f, col::gold, 0);
        static const char* const key[4] = {"E", "Q", "X", "G"};
        for (int i = 0; i < 4; ++i) {
            text(key[i], x + 0.010f, 0.735f + 0.022f * float(i), 0.0135f, col::pink, 0);
            text(h.keys[i], x + 0.024f, 0.735f + 0.022f * float(i), 0.0130f, col::text, 0);
        }
    }
}
void tick(const Ped& p, float dt) {
    mk2Functions();  // the line drawing comes with it
    tickHeld();
    tickFx();
    heroes(p, dt);
    tickGun(p);
    tickChaos(p, dt);
    tickCars(p);
    tickMisc(p);
}
void off() {
    if (s_hero) setHero(0);
    for (bool* b : {&s_carRain, &s_pedRain, &s_animalRain, &s_meteors, &s_quake, &s_riot, &s_hate, &s_flee, &s_force, &s_magnet, &s_chain, &s_lowGrav, &s_bounce, &s_tornado,
                    &s_auto, &s_storm, &s_carnado, &s_freezeAll, &s_carFly, &s_rainbow, &s_ram, &s_carInvis, &s_carTrail, &s_grip, &s_fireproofTouch, &s_drunk, &s_giant, &s_stamina})
        *b = false;
    g_tornadoUntil = g_stormUntil = 0;
    s_gun = s_engine = s_regen = 0;
    s_traffic = s_crowd = 2;
    if (s_filter) { s_filter = 0; applyFilter(); }
    if (s_copsBlind) { s_copsBlind = false; PLAYER::SET_POLICE_IGNORE_PLAYER(me(), FALSE); }
    if (s_allBlind) { s_allBlind = false; PLAYER::SET_EVERYONE_IGNORE_PLAYER(me(), FALSE); }
    PED::_SET_PED_DRUNKNESS(me(), FALSE, 0.f);
    dropAllHeld();
    for (Fx& f : g_fx) f.until = 0;
}

// ---------------------------------------------------------------------------------------------------------------------
// Pages
// ---------------------------------------------------------------------------------------------------------------------
std::string count(size_t n) { char b[16]; snprintf(b, sizeof b, "%d", int(n)); return b; }
void catalogPages(int page, const std::vector<Model>& l, const char* desc, std::function<void(const Model&)> use) {
    std::map<std::string, int> cats, sizes;
    for (const Model& m : l) {
        if (!cats.count(m.cat)) cats[m.cat] = newPage(m.cat);
        ++sizes[m.cat];
        const Model* mp = &m;
        action(cats[m.cat], m.label, desc, [mp, use] { use(*mp); });
    }
    for (auto& c : cats) { const std::string n = count(size_t(sizes[c.first])); link(page, c.first, "", c.second, [n] { return n; }); }
}
void build(int home, int player, int vehicles, int weapons, int world) {
    loadModels("peds.txt", true);
    loadModels("objects.txt", false);
    for (const VehEntry& e : g_vehicles) { const std::string c = e.cat; if (std::find(g_vehClasses.begin(), g_vehClasses.end(), c) == g_vehClasses.end()) g_vehClasses.push_back(c); }
    logLine("extras: %d people, %d animals, %d props, %d weapons", int(g_people.size()), int(g_animals.size()), int(g_props.size()), int(sizeof kCatWeapons / sizeof kCatWeapons[0]));

    const int hero = newPage("Heroes"), guns = newPage("Crazy Guns"), spawner = newPage("Spawner"), chaos = newPage("Chaos"), hud = newPage("Screen & Filters");
    link(home, "Heroes", "Spider-Man, Hulk, Iron Man, Superman, Flash, Thor, Jedi, Ghost Rider, Ice King.", hero, [] { return std::string(s_hero ? kHeroes[s_hero].name : ""); });
    link(home, "Crazy Guns", "Bullets that spawn random cars, people, animals, black holes, nukes...", guns, [] { return std::string(s_gun ? kGuns[size_t(s_gun)] : ""); });
    link(home, "Spawner", "People, bodyguards, enemies, animals, props, ramps.", spawner);
    link(home, "Chaos", "Car rain, tornado, meteors, riot, earthquake, chaos mode.", chaos);

    for (int i = 0; i < HERO_COUNT; ++i) action(hero, kHeroes[i].name, i ? std::string(kHeroes[i].desc) + " E: " + kHeroes[i].keys[0] + ". Q: " + kHeroes[i].keys[1] + ". X: " + kHeroes[i].keys[2] + ". G: " + kHeroes[i].keys[3] + "." : kHeroes[i].desc, [i] { setHero(i); });
    header(hero, "Options");
    toggle(hero, "Show the Keys", "A small list of the hero's powers on the right.", &s_heroKeys, nullptr, "hero.keys");
    toggle(hero, "Giant Body", "As big as the game's body allows (28% bigger).", &s_giant);
    action(hero, "Let Everything Go", "Unfreezes and drops whatever your powers hold.", [] { dropCarry(); dropAllHeld(); });

    list(guns, "Bullets", "What every shot does. Works with any gun.", &s_gun, kGuns);
    header(guns, "Vehicle Gun");
    list(guns, "Which Vehicles", "Anything is fully random.", &s_gunClass, g_vehClasses);
    toggle(guns, "Shoot Them Out", "On: they fly out of your gun. Off: they appear where the bullet lands.", &s_gunFly, nullptr, "gun.fly");
    real(guns, "Launch Speed", "How fast things fly out.", &s_gunSpeed, 10.f, 150.f, 10.f, "%.0f m/s", nullptr, "gun.speed");
    header(guns, "Power");
    real(guns, "Push / Pull Power", "For Push, Pull and Shockwave.", &s_gunPower, 10.f, 150.f, 10.f, "%.0f", nullptr, "gun.power");
    header(guns, "Pick One");
    for (size_t i = 0; i < kGuns.size(); ++i) action(guns, kGuns[i], "Use these bullets.", [i] { s_gun = int(i); notify("Bullets: " + kGuns[i]); });

    const int people = newPage("People"), animals = newPage("Animals"), props = newPage("Props"), army = newPage("Bodyguards");
    link(spawner, "People", "Everyone in the game, by kind.", people, [] { return count(g_people.size()); });
    link(spawner, "Animals", "Gators, sharks, birds, dogs...", animals, [] { return count(g_animals.size()); });
    link(spawner, "Props", "Furniture, crates, signs, everything.", props, [] { return count(g_props.size()); });
    link(spawner, "Bodyguards", "Your own crew.", army, [] { return count(g_team.size()); });
    header(spawner, "How They Come");
    list(spawner, "They Are", "What spawned people do.", &s_pedMode, std::vector<std::string>(std::begin(kModes), std::end(kModes)), nullptr, "spawn.mode");
    integer(spawner, "How Many", "At once.", &s_pedCount, 1, 10, 1, "%d", nullptr, "spawn.count");
    list(spawner, "Their Weapon", "For bodyguards and enemies.", &s_pedWeapon, kGuardWeapons, nullptr, "spawn.weapon");
    header(spawner, "Random");
    action(spawner, "Random Person", "Anyone.", [] { if (const Model* m = anyOf(g_people)) spawnPeople(*m, s_pedCount, s_pedMode); else notify("peds.txt is missing"); });
    action(spawner, "Random Animal", "Any animal.", [] { if (const Model* m = anyOf(g_animals)) spawnPeople(*m, s_pedCount, s_pedMode == 2 ? 0 : s_pedMode); });
    action(spawner, "Random Vehicle", "Any vehicle, you're in it if Spawn Inside is on.", [] { if (const VehEntry* v = anyVehicle(0)) { const VehEntry x = *v; post([x] { spawnCar(x); }); } });
    action(spawner, "Random Prop", "Any object.", [] { if (const Model* m = anyOf(g_props)) spawnProp(*m, false); });
    header(spawner, "Stunts");
    for (const auto& r : {std::pair<const char*, const char*>{"Small Ramp", "prop_am_racing_ramp_3x5_10deg_01a"}, {"Big Ramp", "prop_am_racing_ramp_papa_3x5_20deg_01a"}, {"Huge Ramp", "prop_am_racing_ramp_papa_3x5_30deg_01a"},
                          {"Vice City Ramp", "prop_am_racing_ramp_papa_vicecity_01a"}, {"Bike Ramp", "prop_am_bike_ramp_01a"}, {"Shipping Container", "prop_am_container_01a"}}) {
        const Model m{"", r.first, modelKey(r.second)};
        action(spawner, r.first, "Placed 5 m in front of you.", [m] { spawnProp(m, false); });
    }
    header(spawner, "Clean Up");
    integer(spawner, "Keep At Most", "The oldest spawned thing goes when there are more. Lower is better for FPS.", &s_keep, 5, 60, 5, "%d", nullptr, "spawn.keep");
    action(spawner, "Remove Everything I Spawned", "People, animals, vehicles and props.", clearMade);
    catalogPages(people, g_people, "Spawn (see They Are and How Many on the Spawner page).", [](const Model& m) { spawnPeople(m, s_pedCount, s_pedMode); });
    catalogPages(animals, g_animals, "Spawn it.", [](const Model& m) { spawnPeople(m, s_pedCount, s_pedMode == 2 ? 0 : s_pedMode); });
    catalogPages(props, g_props, "Place it in front of you.", [](const Model& m) { spawnProp(m, false); });

    const Model guard{"", "Bodyguard", modelKey("s_m_x_aa_privatesecurityhighend_00")};
    action(army, "Hire a Bodyguard", "High-end security, armed.", [guard] { spawnPeople(guard, 1, 2); });
    action(army, "Hire a Squad (5)", "Five of them.", [guard] { spawnPeople(guard, 5, 2); });
    list(army, "Their Weapon", "What the next ones carry.", &s_pedWeapon, kGuardWeapons);
    action(army, "Attack Who I Look At", "", [] { const Entity e = target(120.f, 0.93f); if (!e.valid() || !isPed(e)) { notify("Look at someone first"); return; } for (const Ped& g : g_team) if (exists(g)) attack(g, e); });
    action(army, "Attack Everyone", "", [] { std::vector<Ped> l; for (const Near& n : around(pos(me()), 60.f)) if (isPed(n.e) && !ours(n.e)) l.push_back(n.e); if (l.empty()) return; for (size_t i = 0; i < g_team.size(); ++i) if (exists(g_team[i])) attack(g_team[i], l[i % l.size()]); });
    action(army, "Bring Them Here", "", [] { const Ped p = me(); int i = 0; for (const Ped& g : g_team) if (exists(g)) ENTITY::SET_ENTITY_COORDS_NO_OFFSET(g, ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(p, vec(float(i++ % 5 - 2) * 1.3f, -2.f, 0.f)), FALSE, FALSE, FALSE, -1.0f); });
    action(army, "Follow Me", "", [] { for (const Ped& g : g_team) if (exists(g)) { TASK::CLEAR_PED_TASKS(g, TRUE, FALSE); PED::SET_PED_AS_GROUP_MEMBER(g, myGroup()); } });
    action(army, "Wait Here", "", [] { for (const Ped& g : g_team) if (exists(g)) TASK::TASK_STAND_STILL(g, -1); });
    toggle(army, "Never Mind: Unkillable", "Makes everyone you have now unkillable.", new bool(false), [] { for (const Ped& g : g_team) if (exists(g)) ENTITY::SET_ENTITY_INVINCIBLE(g, TRUE); });
    g_pages[army].items.back().label = "Make Them Unkillable";
    action(army, "Send Them Home", "", [] { for (const Ped& g : g_team) del(g); g_team.clear(); });

    action(chaos, "Surprise Me", "One random crazy thing, right now.", surprise);
    toggle(chaos, "Chaos Mode", "Something crazy happens by itself, again and again.", &s_auto, [] { g_autoNext = g_now + 2.0; });
    integer(chaos, "Chaos Every", "Seconds between surprises.", &s_autoEvery, 5, 120, 5, "%d s", nullptr, "chaos.every");
    header(chaos, "Rain");
    toggle(chaos, "Car Rain", "Random vehicles fall from the sky (Crazy Guns > Which Vehicles picks the kind).", &s_carRain);
    toggle(chaos, "People Rain", "Random people fall from the sky.", &s_pedRain);
    toggle(chaos, "Animal Rain", "Cats, dogs and gators.", &s_animalRain);
    toggle(chaos, "Meteor Shower", "Rockets from space.", &s_meteors);
    toggle(chaos, "Endless Lightning", "Strikes around you, never on you.", &s_storm);
    list(chaos, "How Hard It Rains", "Slower is better for FPS.", &s_rainRate, {"Slow", "Normal", "Heavy", "Insane"}, nullptr, "chaos.rain");
    header(chaos, "Disasters");
    toggle(chaos, "Tornado", "It wanders around you and picks up everything.", &s_tornado);
    toggle(chaos, "Car-nado", "A tornado that makes its own cars.", &s_carnado);
    action(chaos, "Black Hole", "Opens 30 m ahead, swallows, then blows up.", [] { openHole(plus(plus(pos(me()), flat(camForward()), 30.f), vec(0, 0, 8.f)), 9.0); });
    toggle(chaos, "Earthquake", "Cars hop, people fall over.", &s_quake);
    action(chaos, "Nuke Where I Look", "Big one. You're protected.", [] { Vector3 at; look(250.f, &at); nuke(at); });
    header(chaos, "People");
    toggle(chaos, "Riot", "Everybody fights everybody.", &s_riot);
    toggle(chaos, "Everyone Hates Me", "Everybody comes for you.", &s_hate);
    toggle(chaos, "Everyone Runs Away", "", &s_flee);
    toggle(chaos, "Freeze Everyone", "The whole street stands still, except you.", &s_freezeAll);
    action(chaos, "Everyone Floats", "10 seconds of no gravity.", [] { for (const Near& n : around(pos(me()), 55.f)) hold(n.e, 1, 10.0, vec(rnd(0.8f), rnd(0.8f), 1.6f)); });
    action(chaos, "Launch Everyone", "", [] { for (const Near& n : around(pos(me()), 55.f)) launch(n.e, vec(rnd(8.f), rnd(8.f), 30.f), 0.3); });
    header(chaos, "Cars Around You");
    action(chaos, "Blow Up Every Car", "The nearest 12.", [] { protect(4.0); int k = 0; allCars([&](const Near& n) { if (k++ < 12) VEHICLE::EXPLODE_VEHICLE(n.e, TRUE, FALSE, Entity{}); }); });
    action(chaos, "Launch Every Car", "", [] { allCars([](const Near& n) { launch(n.e, vec(rnd(6.f), rnd(6.f), 35.f), 0.3); }); });
    toggle(chaos, "Bouncy Cars", "Every car keeps hopping.", &s_bounce);
    toggle(chaos, "Moon Cars", "Cars barely touch the ground.", &s_lowGrav);
    toggle(chaos, "Car Magnet", "Every car is pulled to you.", &s_magnet);
    toggle(chaos, "Force Field", "Nothing gets near you.", &s_force);
    toggle(chaos, "Chain Explosions", "One wreck blows up the next car, and so on.", &s_chain);
    header(chaos, "Stop");
    action(chaos, "Stop All Chaos", "Switches all of this off.", [] { off(); notify("Everything calm again"); });

    // vehicles
    header(vehicles, "Crazy");
    action(vehicles, "Random Vehicle", "Any vehicle in the game.", [] { if (const VehEntry* v = anyVehicle(0)) { const VehEntry x = *v; post([x] { spawnCar(x); }); } });
    toggle(vehicles, "Flying Car", "W flies where you look, S back, Space up, Ctrl down, Shift fast.", &s_carFly);
    list(vehicles, "Engine Power", "x50 is silly.", &s_engine, kEngine, [] { const Vehicle v = myVehicle(); if (!s_engine && v.valid()) VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(v, 1.f); });
    toggle(vehicles, "Ram Mode", "Whatever you drive into flies away.", &s_ram);
    toggle(vehicles, "Super Grip", "Pushes the car onto the road.", &s_grip);
    toggle(vehicles, "Fire Trail", "Leaves fire behind you.", &s_carTrail);
    action(vehicles, "Jump", "The car hops.", [] { const Vehicle v = needCar(); if (v.valid()) push(v, 0, 0, 10.f); });
    action(vehicles, "Launch", "Straight up.", [] { const Vehicle v = needCar(); if (v.valid()) { protect(8.0); push(v, 0, 0, 40.f); } });
    action(vehicles, "Do a 360", "", [] { const Vehicle v = needCar(); if (v.valid()) { push(v, 0, 0, 6.f); ENTITY::SET_ENTITY_ANGULAR_VELOCITY(v, vec(0, 0, 9.f)); } });
    action(vehicles, "Barrel Roll", "", [] { const Vehicle v = needCar(); if (v.valid()) { const Vector3 f = ENTITY::GET_ENTITY_FORWARD_VECTOR(v); push(v, 0, 0, 11.f); ENTITY::SET_ENTITY_ANGULAR_VELOCITY(v, times(f, 7.f)); } });
    action(vehicles, "Eject", "Out of the roof.", [] { const Vehicle v = needCar(); if (!v.valid()) return; const Ped p = me(); protect(9.0); const Vector3 c = pos(v); TASK::CLEAR_PED_TASKS_IMMEDIATELY(p, FALSE, FALSE); ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, vec(c.x, c.y, c.z + 2.8f), FALSE, FALSE, FALSE, -1.0f); ENTITY::SET_ENTITY_VELOCITY(p, vec(0, 0, 28.f)); });
    action(vehicles, "Blow It Up", "", [] { const Vehicle v = needCar(); if (v.valid()) { protect(4.0); VEHICLE::EXPLODE_VEHICLE(v, TRUE, FALSE, Entity{}); } });
    header(vehicles, "Looks");
    action(vehicles, "Random Paint", "", [] { randomLook(false); });
    action(vehicles, "Random Everything", "Paint, tint, neon, wheels, rims.", [] { randomLook(true); });
    toggle(vehicles, "Rainbow Paint", "Keeps changing colour.", &s_rainbow);
    action(vehicles, "Max Performance Parts", "Engine, gearbox, brakes, suspension.", maxTune);
    toggle(vehicles, "Invisible Vehicle", "", &s_carInvis, [] { const Vehicle v = myVehicle(); if (!s_carInvis && v.valid()) ENTITY::SET_ENTITY_VISIBLE(v, TRUE); });
    {
        const int looks = newPage("Paint & Parts");
        link(vehicles, "Paint & Parts", "Pick each colour, tint, neon and wheel.", looks);
        static int pick[16] = {};
        int i = 0;
        auto row = [&](const CatL& l) {
            std::vector<std::string> o;
            for (int k = 1; k <= l.count; ++k) o.push_back(count(size_t(k)));
            const CatL* lp = &l;
            int* at = &pick[i++];
            list(looks, l.name, "Left / Right to try them.", at, o, [lp, at] { const Vehicle v = needCar(); if (v.valid()) part(v, lp->ids[*at]); });
        };
        for (const CatL& l : kCatLooks) row(l);
        header(looks, "Performance");
        for (const CatL& l : kCatPerf) row(l);
    }
    header(vehicles, "Driving");
    toggle(vehicles, "Speedometer", "", &s_speedo, nullptr, "veh.speedo");
    toggle(vehicles, "Seatbelt", "You never fall off or fly out.", &s_seatbelt, [] { if (!s_seatbelt) PED::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(me(), 0); }, "veh.seatbelt");
    action(vehicles, "Drive Me to the Waypoint", "", [] { const Vehicle v = needCar(); if (!v.valid()) return; if (!HUD::IS_WAYPOINT_ACTIVE()) { notify("Set a waypoint first"); return; } TASK::TASK_VEHICLE_DRIVE_TO_COORD(me(), v, MAP::_GET_WAYPOINT_COORDS(), 25.f, 0, 0, 0, 10.f, -1.f); notify("Driving you there"); });
    action(vehicles, "Just Drive Around", "", [] { const Vehicle v = needCar(); if (v.valid()) TASK::TASK_VEHICLE_DRIVE_WANDER(me(), v, 20.f, 786603, FALSE); });
    action(vehicles, "Take the Wheel Back", "Stops the auto driving.", [] { TASK::CLEAR_PED_TASKS(me(), TRUE, FALSE); });
    list(vehicles, "Siren", "", &s_siren, {"Off", "Lights", "Lights & Sound"}, [] { const Vehicle v = needCar(); if (v.valid()) { vh::invoke<void>(0x1B9107B9A2DDFF65ull, v, s_siren > 0 ? TRUE : FALSE); VEHICLE::SET_VEHICLE_HAS_MUTED_SIRENS(v, s_siren == 1); } });
    action(vehicles, "Open All Doors", "", [] { const Vehicle v = needCar(); if (v.valid()) for (int i = 0; i < 6; ++i) VEHICLE::SET_VEHICLE_DOOR_OPEN(v, i, FALSE, FALSE); });
    action(vehicles, "Close All Doors", "", [] { const Vehicle v = needCar(); if (v.valid()) VEHICLE::SET_VEHICLE_DOORS_SHUT(v, FALSE); });
    action(vehicles, "Stop Dead", "", [] { const Vehicle v = needCar(); if (v.valid()) ENTITY::SET_ENTITY_VELOCITY(v, vec(0, 0, 0)); });

    // weapons
    header(weapons, "Every Weapon");
    action(weapons, "Give Me Everything", "All weapons, one after the other (takes a moment).", [] {
        for (const CatW& w : kCatWeapons) { if (!strcmp(w.group, "Tools") || !strcmp(w.group, "Sports") || !strcmp(w.group, "Other")) continue; const uint32_t k = w.key; post([k] { giveWeapon(me(), k); }); }
        post([] { notify("You have everything now"); });
    });
    action(weapons, "Random Weapon", "", [] { const CatW& w = kCatWeapons[size_t(rand()) % (sizeof kCatWeapons / sizeof kCatWeapons[0])]; const CatW* wp = &w; post([wp] { if (giveWeapon(me(), wp->key)) notify(std::string("Got ") + wp->name); else notify("Already have it"); }); });
    {
        std::map<std::string, int> pages;
        std::vector<std::string> order;
        for (const CatW& w : kCatWeapons) {
            if (!pages.count(w.group)) { pages[w.group] = newPage(w.group); order.push_back(w.group); }
            const CatW* wp = &w;
            action(pages[w.group], w.name, "Give me this.", [wp] { post([wp] { notify(giveWeapon(me(), wp->key) ? std::string("Got ") + wp->name : std::string(wp->name) + ": you have it, or the game said no"); }); });
        }
        for (const std::string& g : order) link(weapons, g, "", pages[g]);
    }

    // player
    header(player, "More");
    action(player, "Add Cash", "Runs the game's own money cheat.", addCash);
    toggle(player, "Endless Stamina", "", &s_stamina, nullptr, "player.stamina");
    list(player, "Health Comes Back", "", &s_regen, {"Normal", "Fast", "Very Fast"}, nullptr, "player.regen");
    toggle(player, "Police Can't See Me", "", &s_copsBlind, [] { if (!s_copsBlind) PLAYER::SET_POLICE_IGNORE_PLAYER(me(), FALSE); });
    toggle(player, "Nobody Notices Me", "", &s_allBlind, [] { if (!s_allBlind) PLAYER::SET_EVERYONE_IGNORE_PLAYER(me(), FALSE); });
    toggle(player, "Burning Touch", "People you touch catch fire.", &s_fireproofTouch);
    toggle(player, "Drunk", "", &s_drunk, [] { if (!s_drunk) PED::_SET_PED_DRUNKNESS(me(), FALSE, 0.f); });
    toggle(player, "Giant Body", "28% bigger.", &s_giant);
    action(player, "Launch Me Up", "", [] { const Ped p = me(); const Vector3 c = pos(p); protect(10.0); ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, vec(c.x, c.y, c.z + 1.4f), FALSE, FALSE, FALSE, -1.0f); ENTITY::SET_ENTITY_VELOCITY(p, vec(0, 0, 40.f)); });
    action(player, "Fall From the Sky", "300 m up. You land safely.", [] { const Ped p = me(); const Vector3 c = pos(p); protect(25.0); ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, vec(c.x, c.y, c.z + 300.f), FALSE, FALSE, FALSE, -1.0f); });
    {
        const int scenes = newPage("Animations");
        link(player, "Animations", "Sit, lean, lie down, use props...", scenes);
        action(scenes, "Stop", "Back to normal.", [] { TASK::CLEAR_PED_TASKS(me(), TRUE, FALSE); });
        action(scenes, "Random Animation", "", [] { const CatS& s = kCatScenes[size_t(rand()) % (sizeof kCatScenes / sizeof kCatScenes[0])]; TASK::TASK_START_SCENARIO_IN_PLACE_HASH(me(), s.key, -1, TRUE, 0, ENTITY::GET_ENTITY_HEADING(me()), FALSE); notify(s.name); });
        std::map<std::string, int> pages;
        for (const CatS& s : kCatScenes) {
            if (!pages.count(s.group)) { pages[s.group] = newPage(s.group); link(scenes, s.group, "", pages[s.group]); }
            const uint32_t k = s.key;
            action(pages[s.group], s.name, "Do it now. Stop is on the page before.", [k] { TASK::TASK_START_SCENARIO_IN_PLACE_HASH(me(), k, -1, TRUE, 0, ENTITY::GET_ENTITY_HEADING(me()), FALSE); });
        }
    }

    // world
    header(world, "People & Traffic");
    list(world, "Traffic", "None is good for FPS.", &s_traffic, kDensityNames);
    list(world, "People", "None is good for FPS.", &s_crowd, kDensityNames);
    toggle(world, "No Police Around", "", &s_noCops, [] { if (!s_noCops) PED::SET_CREATE_RANDOM_COPS(TRUE); });
    action(world, "Clear the Street", "Removes people and cars within 60 m.", [] { MISC::CLEAR_AREA(pos(me()), 60.f, 0); });
    header(world, "Wind & Sea");
    list(world, "Wind", "", &s_wind, kWindNames, [] { MISC::SET_WIND_SPEED(kWind[s_wind]); });
    list(world, "Waves", "", &s_waves, kWaveNames, [] { MISC::WATER_OVERRIDE_SET_STRENGTH(kWaves[s_waves]); });
    action(world, "Lightning Flash", "", [] { MISC::FORCE_LIGHTNING_FLASH(); });
    link(world, "Screen & Filters", "Black and white, trippy, arcade, thermal...", hud);
    list(hud, "Filter", "Left / Right to try them.", &s_filter, kFilterNames, applyFilter);
    toggle(hud, "Thermal Vision", "", &s_thermal, [] { vh::invoke<void>(0xC9A1158E603136A2ull, s_thermal ? TRUE : FALSE); });
    header(hud, "On Screen");
    toggle(hud, "FPS", "", &s_fps, nullptr, "hud.fps");
    toggle(hud, "Clock", "The game's time.", &s_clock, nullptr, "hud.clock");
    toggle(hud, "Position", "", &s_coords, nullptr, "hud.coords");
    toggle(hud, "Speedometer", "", &s_speedo);
    header(hud, "Radio");
    action(hud, "Next Song", "", [] { AUDIO::SKIP_RADIO_FORWARD(); });
}
}  // namespace fun
