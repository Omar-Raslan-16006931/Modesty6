// Modesty 6 — the modesty engine: every revealing NPC (bikini, underwear, bra, naked) is dressed in place.
// Included by modesty6_menu.cpp inside namespace m6.
//
// How it works (the game's own clothing code, found and documented by Kerosene, MIT, github.com/ACDevkit/Kerosene:
// metaped.cpp and looks.cpp; checked there against the 1.0.2.1 executable):
//   * a ped's look is a list of MetaPed components, each with a category (tshirts, pants, bras, swimsuit...): read
//     straight from memory (CPed -> +0x9C ECS handle -> MetaPed object -> +0x160 count, +0x168 blocks of 3 entries,
//     entry +0 the definition, definition +0x54 the category, +0x50 the item);
//   * a piece goes on any ped: the game's own item key (0x01A67930), its files asked for (0x007A0E80) and waited for
//     (0x019E4DD0), then the game's script command _0x33E80177B03DA5B6 equips it;
//   * the look is then built again as a whole so the body under new clothes is hidden (the game's outfit collection +
//     0x01AD8A60 / 0x027993D0, completion 0x0384FD20);
//   * last resort: one of the model's own looks put on whole (0x000BF810, 0x05B56080, 0x02778940, 0x019E4E60 mode 2).
// The same NPC stays: its AI, mission role and personality don't change, only its clothes. Nothing is despawned.
//
// Speed: the ped list is refreshed once a second; each frame reads at most a few peds (a few dozen pointer reads each,
// the memory checks cached); a ped found clean is looked at again only every few seconds (to catch a cutscene or a
// script undressing it); at most two peds are being dressed at a time.

// =====================================================================================================================
// A fault guard without MSVC's __try: a vectored handler puts the thread back where the guard started.
// =====================================================================================================================
struct Guard {
    CONTEXT ctx;
    volatile LONG faulted;
};
static thread_local Guard* t_guard = nullptr;
volatile LONG g_faults = 0;

LONG CALLBACK guardHandler(EXCEPTION_POINTERS* ep) {
    Guard* g = t_guard;
    if (!g) return EXCEPTION_CONTINUE_SEARCH;
    const DWORD c = ep->ExceptionRecord->ExceptionCode;
    if (c != EXCEPTION_ACCESS_VIOLATION && c != EXCEPTION_ILLEGAL_INSTRUCTION && c != EXCEPTION_PRIV_INSTRUCTION &&
        c != EXCEPTION_INT_DIVIDE_BY_ZERO && c != EXCEPTION_DATATYPE_MISALIGNMENT && c != EXCEPTION_ARRAY_BOUNDS_EXCEEDED)
        return EXCEPTION_CONTINUE_SEARCH;
    g->faulted = 1;
    t_guard = nullptr;
    InterlockedIncrement(&g_faults);
    *ep->ContextRecord = g->ctx;  // back to the guard, which now sees faulted
    return EXCEPTION_CONTINUE_EXECUTION;
}
void installGuard() {
    static bool done = false;
    if (!done) { AddVectoredExceptionHandler(1, guardHandler); done = true; }
}
// Runs f; false if it faulted. f must not own objects with destructors (they would be skipped on a fault).
template <typename F>
__attribute__((noinline)) bool guarded(F&& f) {
    alignas(16) Guard g;
    g.faulted = 0;
    Guard* volatile prev = t_guard;
    RtlCaptureContext(&g.ctx);
    if (g.faulted) { t_guard = prev; return false; }
    t_guard = &g;
    f();
    t_guard = prev;
    return true;
}

// =====================================================================================================================
// The game's routines (1.0.2.1)
// =====================================================================================================================
namespace game {
constexpr uint32_t kBuild = 1794606036u, kImageSize = 0x0B06D000u;
constexpr uint64_t kResolveRva = 0x0526E340, kMetaRva = 0x00FE83B0, kKeyRva = 0x01A67930, kResidentRva = 0x019E4DD0,
                   kRequestRva = 0x007A0E80, kModelRva = 0x000BF810, kLookRva = 0x05B56080, kRecordRva = 0x02778940,
                   kDressRva = 0x019E4E60, kAttachRva = 0x01AD8A60, kBuildRva = 0x027993D0, kBuiltRva = 0x0384FD20,
                   kCopy20Rva = 0x02FA9450, kFailedRva = 0x02799220, kCopy4Rva = 0x013B41F0, kNopRva = 0x00004380,
                   kPedPoolRva = 0x0ABB6918;
constexpr uint32_t kEcsOff = 0x9C, kCountOff = 0x160, kBlocksOff = 0x168, kEntrySize = 0x28, kCatOff = 0x54,
                   kModelInfoOff = 0x20, kGenderOff = 0x264, kGenderOther = 0xF6A70676u, kFiledOff = 0x21C, kStampOff = 0x3D8,
                   kNoModel = 0x3FFFFF, kMaxComponents = 512;
constexpr uint64_t kWearNative = 0x33E80177B03DA5B6ull;
constexpr uint64_t kCollectionNew = 0xF3C87E2F9F2FF6B1ull, kCollectionCopyPed = 0x01905CE10F8F2159ull, kCollectionFree = 0x8D7FC24751107432ull;
constexpr uint64_t kGetEntityModel = 0x6DEF2C9A2589560Cull;

const uint8_t kResolveSig[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8};
const uint8_t kMetaSig[] = {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00};
const uint8_t kKeySig[] = {0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x44, 0x89, 0xC0, 0x44, 0x89, 0xC5, 0x89, 0x11, 0x44, 0x89, 0x49, 0x04, 0x66, 0xC7, 0x41, 0x09};
const uint8_t kResidentSig[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x89, 0xCE, 0x48, 0x8D, 0x7C, 0x24, 0x20};
const uint8_t kRequestSig[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x78, 0x4C, 0x89, 0xC8, 0x4C, 0x8B, 0x8C, 0x24, 0xB8, 0x00, 0x00, 0x00, 0x48, 0x89, 0xCF};
const uint8_t kModelSig[] = {0x56, 0x57, 0x55, 0x53, 0x48, 0x85, 0xC9, 0x74, 0x4B, 0x44, 0x8B, 0x15};
const uint8_t kLookSig[] = {0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x89, 0xCE, 0xC7, 0x41, 0x08, 0x00, 0x00, 0x03, 0xFF};
const uint8_t kRecordSig[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8D, 0x74, 0x24, 0x28, 0x48, 0x89, 0xCA};
const uint8_t kDressSig[] = {0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0x90, 0x00, 0x00, 0x00, 0x48, 0x8B, 0xB4, 0x24, 0xD8, 0x00, 0x00, 0x00};
const uint8_t kAttachSig[] = {0x41, 0xB0, 0x02, 0xE9, 0xA8, 0x03, 0x00, 0x00};
const uint8_t kBuildSig[] = {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0x98, 0x00, 0x00, 0x00, 0x89, 0xCE};
const uint8_t kBuiltSig[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x78, 0x44, 0x8B, 0x01, 0x49, 0x81, 0xF8, 0xFF, 0xFF, 0x01, 0x00};
const uint8_t kCopy20Sig[] = {0x48, 0x85, 0xC9, 0x74, 0x0E, 0x8B, 0x02, 0x89, 0x01};
const uint8_t kFailedSig[] = {0x8B, 0x09, 0xE9, 0x99, 0x92, 0xFD, 0xFF};
const uint8_t kCopy4Sig[] = {0x48, 0x85, 0xC9, 0x74, 0x04, 0x8B, 0x02, 0x89, 0x01, 0xC3};

struct Delegate { const void* ctx; uint64_t invoke, copy, destroy; };
#pragma pack(push, 4)
struct BuiltCtx { uint32_t pedHandle, inv; uint8_t flag, pad[3]; uint32_t ref[2]; };
#pragma pack(pop)
static_assert(sizeof(BuiltCtx) == 0x14, "0x02FA9450 copies 0x14 bytes");
using ResolveFn = uint64_t (*)(const void*);
using MetaFn = uint64_t (*)(uint32_t);
using KeyFn = uint8_t* (*)(uint8_t*, uint32_t, uint32_t, uint32_t);
using ResidentFn = uint8_t (*)(const uint8_t*);
using RequestFn = void* (*)(uint8_t*, const uint8_t*, uint32_t, const float*, const Delegate*, const Delegate*);
using ModelFn = uint64_t (*)(uint64_t, uint32_t*, uint8_t);
using LookFn = uint8_t* (*)(uint8_t*, uint32_t, uint32_t);
using RecordFn = uint64_t (*)(const uint8_t*);
using DressFn = uint8_t (*)(uint64_t, const uint8_t*, uint8_t, uint64_t, const Delegate*, const Delegate*);
using AttachFn = uint8_t (*)(uint64_t, uint32_t);
using BuildFn = uint8_t (*)(uint32_t, uint8_t, const Delegate*, const Delegate*);

uint64_t base = 0;
int state = 0;          // 0 unchecked, 1 ready, -1 unavailable
bool canLooks = false, canRebuild = false;
std::string why;

// Memory checks, with the regions already found readable kept (one VirtualQuery covers a whole region).
uint64_t rlo[64], rhi[64];
int rn = 0;
bool readable(uint64_t p, size_t n) {
    if (p < 0x10000 || p + n < p) return false;
    for (uint64_t q = p & ~0xFFFull; q < p + n; q += 0x1000) {
        bool known = false;
        for (int i = 0; i < rn && !known; ++i) known = q >= rlo[i] && q < rhi[i];
        if (known) continue;
        MEMORY_BASIC_INFORMATION mi;
        if (!VirtualQuery(reinterpret_cast<void*>(q), &mi, sizeof(mi)) || mi.State != MEM_COMMIT ||
            (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(mi.Protect & 0xEE))
            return false;
        const int slot = rn < 64 ? rn++ : int((q >> 12) % 64);
        rlo[slot] = reinterpret_cast<uint64_t>(mi.BaseAddress);
        rhi[slot] = rlo[slot] + mi.RegionSize;
    }
    return true;
}
void forgetRegions() { rn = 0; }
template <typename T> bool rd(uint64_t p, T* out) {
    if (!readable(p, sizeof(T))) return false;
    memcpy(out, reinterpret_cast<const void*>(p), sizeof(T));
    return true;
}

// A routine's first bytes, or a layer's detour (jmp + nops) over its start with the rest matching (Vodka does this).
bool sig(const char* name, uint64_t rva, const uint8_t* s, size_t n) {
    if (!readable(base + rva, n)) { logLine("modesty: %s unreadable", name); return false; }
    const uint8_t* p = reinterpret_cast<const uint8_t*>(base + rva);
    if (memcmp(p, s, n) == 0) return true;
    if (p[0] == 0xE9 || (p[0] == 0xFF && p[1] == 0x25)) {
        for (size_t pre = 5; pre + 4 <= n; ++pre) {
            bool nops = true;
            for (size_t i = 5; i < pre; ++i) nops = nops && p[i] == 0x90;
            if (nops && memcmp(p + pre, s + pre, n - pre) == 0) { logLine("modesty: %s detoured by the layer, accepted", name); return true; }
        }
    }
    logLine("modesty: %s at +0x%llX differs: %02X %02X %02X %02X", name, (unsigned long long)rva, p[0], p[1], p[2], p[3]);
    return false;
}

bool check() {
    if (state) return state > 0;
    state = -1;
    base = reinterpret_cast<uint64_t>(getGameBase());
    uint32_t pe = 0, stamp = 0, size = 0;
    if (!base || !rd(base + 0x3C, &pe) || pe < 0x40 || pe > 0x1000) { why = "game image not found"; return false; }
    rd(base + pe + 8, &stamp);
    rd(base + pe + 0x18 + 0x38, &size);
    if (stamp != kBuild || size != kImageSize) { why = "needs game build 1.0.2.1"; logLine("modesty: build %u size %X", stamp, size); return false; }
    const bool core = sig("resolve", kResolveRva, kResolveSig, sizeof kResolveSig) & sig("meta", kMetaRva, kMetaSig, sizeof kMetaSig) &
                      sig("key", kKeyRva, kKeySig, sizeof kKeySig) & sig("resident", kResidentRva, kResidentSig, sizeof kResidentSig) &
                      sig("request", kRequestRva, kRequestSig, sizeof kRequestSig) && nativeExists(kWearNative);
    if (!core) { why = "the game's clothing code isn't where 1.0.2.1 has it"; return false; }
    canLooks = sig("model", kModelRva, kModelSig, sizeof kModelSig) & sig("look", kLookRva, kLookSig, sizeof kLookSig) &
               sig("record", kRecordRva, kRecordSig, sizeof kRecordSig) & sig("dress", kDressRva, kDressSig, sizeof kDressSig);
    canRebuild = sig("attach", kAttachRva, kAttachSig, sizeof kAttachSig) & sig("build", kBuildRva, kBuildSig, sizeof kBuildSig) &
                 sig("built", kBuiltRva, kBuiltSig, sizeof kBuiltSig) & sig("copy20", kCopy20Rva, kCopy20Sig, sizeof kCopy20Sig) &
                 sig("failed", kFailedRva, kFailedSig, sizeof kFailedSig) & sig("copy4", kCopy4Rva, kCopy4Sig, sizeof kCopy4Sig) &&
                 readable(base + kPedPoolRva, 8) && nativeExists(kCollectionNew) && nativeExists(kCollectionCopyPed);
    logLine("modesty: ready (whole looks %s, rebuild %s)", canLooks ? "yes" : "no", canRebuild ? "yes" : "no");
    state = 1;
    installGuard();
    return true;
}

uint64_t resolve(const Entity& e) {
    if (!e.valid()) return 0;
    alignas(16) uint64_t ref[2] = {e.a, e.b};
    uint64_t r = 0;
    if (!guarded([&] { r = reinterpret_cast<ResolveFn>(base + kResolveRva)(ref); })) return 0;
    return r;
}
uint64_t metaOf(uint64_t ped) {
    uint32_t ecs = 0;
    if (!ped || !rd(ped + kEcsOff, &ecs) || !ecs) return 0;
    uint64_t m = 0;
    if (!guarded([&] { m = reinterpret_cast<MetaFn>(base + kMetaRva)(ecs); })) return 0;
    return m;
}
// The categories of everything the ped wears; -1 when unreadable.
int categories(uint64_t meta, uint32_t* out, int max) {
    uint32_t count = 0;
    if (!rd(meta + kCountOff, &count) || count > kMaxComponents) { forgetRegions(); return -1; }
    int n = 0;
    for (uint32_t i = 0; i < count && n < max; ++i) {
        uint64_t block = 0, def = 0;
        uint32_t cat = 0;
        if (!rd(meta + kBlocksOff + uint64_t(i / 3) * 8, &block) || !rd(block + uint64_t(i % 3) * kEntrySize, &def) ||
            !rd(def + kCatOff, &cat)) { forgetRegions(); return -1; }
        out[n++] = cat;
    }
    return n;
}
// The gender the game builds this ped's item keys with (0 / 1), -1 unknown.
int gender(uint64_t ped) {
    uint64_t mi = 0;
    uint32_t h = 0;
    if (!rd(ped + kModelInfoOff, &mi) || !rd(mi + kGenderOff, &h)) return -1;
    return h != 0 && h != kGenderOther ? 1 : 0;
}
// A piece's key for a body of that gender; false when the game has no such piece for it.
bool itemKey(uint32_t item, int g, uint8_t* key16) {
    memset(key16, 0, 16);
    if (!guarded([&] { reinterpret_cast<KeyFn>(base + kKeyRva)(key16, item, uint32_t(g), 0); })) return false;
    uint32_t got = 0;
    memcpy(&got, key16, 4);
    key16[10] = 0x0F;  // every LOD
    return got == item;
}
int resident(const uint8_t* key16) {
    uint8_t r = 0;
    if (!guarded([&] { r = reinterpret_cast<ResidentFn>(base + kResidentRva)(key16); })) return -1;
    return r ? 1 : 0;
}
bool request(const uint8_t* key16) {
    alignas(16) uint8_t out[16] = {};
    alignas(16) float pos[4] = {};
    alignas(16) Delegate none[2] = {};
    if (!guarded([&] { reinterpret_cast<RequestFn>(base + kRequestRva)(out, key16, 0, pos, &none[0], &none[1]); })) return false;
    return memcmp(out, key16, 12) == 0;
}
bool wear(const Entity& e, const uint8_t* key16) {
    uint64_t lo = 0;
    uint32_t hi = 0;
    memcpy(&lo, key16, 8);
    memcpy(&hi, key16 + 8, 4);
    return vh::invoke<BOOL>(kWearNative, e, lo, hi, TRUE) != FALSE;
}
// The ped's look built again as a whole (hides the body under the new clothes).
bool rebuild(const Entity& e, uint64_t ped) {
    if (!canRebuild) return false;
    uint64_t pool = 0, pbase = 0, flags = 0;
    uint32_t psize = 0;
    if (!rd(base + kPedPoolRva, &pool) || !pool || !rd(pool, &pbase) || !rd(pool + 8, &psize) || !rd(pool + 0x28, &flags) ||
        !pbase || !psize || !flags || ped < pbase) return false;
    const uint32_t idx = uint32_t((ped - pbase) / psize) & 0x1FFFF;
    uint32_t fl = 0;
    if (!rd(flags + uint64_t(idx) * 4, &fl)) return false;
    const uint32_t handle = (fl & 0xFFFE0000u) | idx;
    const uint32_t inv = uint32_t(vh::invoke<int>(kCollectionNew));
    if (!inv || (inv & 0xFFFF) == 0xFFFF) return false;
    if (!vh::invoke<BOOL>(kCollectionCopyPed, e, int(inv))) { vh::invoke<void>(kCollectionFree, int(inv)); return false; }
    uint8_t ok = 0;
    if (!guarded([&] { ok = reinterpret_cast<AttachFn>(base + kAttachRva)(ped, inv); }) || !ok) { vh::invoke<void>(kCollectionFree, int(inv)); return false; }
    alignas(16) BuiltCtx built{handle, inv, 0, {0, 0, 0}, {0u, 0u}};
    alignas(16) uint32_t failedCtx = inv;
    alignas(16) Delegate onBuilt{&built, base + kBuiltRva, base + kCopy20Rva, base + kNopRva};
    alignas(16) Delegate onFailed{&failedCtx, base + kFailedRva, base + kCopy4Rva, base + kNopRva};
    if (!guarded([&] { ok = reinterpret_cast<BuildFn>(base + kBuildRva)(inv, 1, &onBuilt, &onFailed); })) return false;
    return ok != 0;
}
// The model's own looks: number of the model, and look i as a key (id 0: no such look).
bool modelNumber(const Entity& e, uint64_t ped, uint32_t* number) {
    if (!canLooks) return false;
    const uint64_t key = vh::invoke<uint64_t>(kGetEntityModel, e);
    uint64_t info = 0, rec = 0;
    uint32_t n = kNoModel;
    if (!rd(ped + kModelInfoOff, &info)) return false;
    if (!guarded([&] { rec = reinterpret_cast<ModelFn>(base + kModelRva)(key, &n, 1); })) return false;
    n &= kNoModel;
    uint32_t filed = 0;
    if (!rec || n == kNoModel || rec != info || !rd(rec + kFiledOff, &filed) || !filed) return false;
    *number = n;
    return true;
}
bool lookKey(uint32_t number, int index, uint8_t* key16) {
    memset(key16, 0, 16);
    if (!guarded([&] { reinterpret_cast<LookFn>(base + kLookRva)(key16, number, uint32_t(index)); })) return false;
    uint32_t id = 0;
    memcpy(&id, key16, 4);
    return id != 0;
}
// 1 on, 0 not yet, -1 failed.
int dressLook(uint64_t ped, const uint8_t* key16) {
    uint64_t record = 0;
    if (!guarded([&] { record = reinterpret_cast<RecordFn>(base + kRecordRva)(key16); })) return -1;
    uint64_t stamp = 0;
    if (!record || !rd(record + kStampOff, &stamp)) return 0;
    alignas(16) Delegate none[2] = {};
    uint8_t r = 0;
    if (!guarded([&] { r = reinterpret_cast<DressFn>(base + kDressRva)(ped, key16, 2, stamp, &none[0], &none[1]); })) return -1;
    return r ? 1 : 0;
}
}  // namespace game


// =====================================================================================================================
// What a ped wears (v3: only a ped that SHOWS something is touched; anything unknown counts as clothes)
// =====================================================================================================================
constexpr uint32_t kTopCats[] = {
    0x1B3E549Cu, 0xD0C4E8D3u, 0xC4F25EB5u, 0xB7174333u, 0x2530336Du, 0x1D36A415u, 0x3F50F104u, 0xCDC8E407u, 0xC18815D6u,
    0x690FFEE0u, 0x2CAA4535u, 0x332E92D8u, 0x70D4BE6Au, 0x0818A780u, 0x7C3C43E7u, 0xB82D0DBAu, 0xAD664D61u, 0x53D302D9u,
    0xE06D30CEu, 0xECE2D351u, 0x9DEBFCC2u, 0xF8BB65BEu, 0xD61925EEu, 0x67C09EC8u,
    0x485EE834u, 0x52B16A2Eu, 0x995B4F19u, 0xAC641C9Au, 0x69BE105Fu, 0x58FED40Cu,  // vests, gilets
};
constexpr uint32_t kBottomCats[] = {
    0x1D4C528Au, 0xC9A23663u, 0xAED56539u, 0x917311A8u, 0x49C12CE0u, 0xF5D208E9u, 0xA0E3AB7Fu, 0xDAB87ACEu, 0xFC364CF7u,
    0x8E88BCDEu, 0xF31023B4u, 0xD8814344u,
};
constexpr uint32_t kBothCats[] = {0xE067789Fu, 0xF6DA9DB6u, 0x98647411u, 0x596DBAB8u, 0xF6D4976Du};  // dress, costume, cycling
constexpr uint32_t kRevealTop[] = {0xA997270Cu, 0x05028601u, 0xF8B760F6u, 0xB26E035Du, 0x156C4292u, 0x8BE5B104u, 0x1FA32872u, 0x12E116B2u, 0xDBF778A1u};
constexpr uint32_t kRevealBottom[] = {0x768BC00Au, 0x3E3E663Eu, 0xC78A7E1Bu, 0xB26E035Du, 0x156C4292u, 0x8BE5B104u, 0x1FA32872u, 0x12E116B2u, 0xDBF778A1u};
constexpr uint32_t kBaseCats[] = {0x34596CE1u, 0x4E347DC1u, 0xB094E700u, 0x6EDE472Eu, 0x05DCC7A8u, 0x121D2B2Bu};
// Not clothes: the body, the head, hair, shoes, socks, gloves and accessories (they don't cover anything).
constexpr uint32_t kNotClothes[] = {
    0x3817131Du, 0x44925BFDu, 0xCFDFF07Du, 0x4B894C48u, 0x71D870ADu, 0xA684DF51u, 0xAC82AD6Bu, 0x20AAFA4Du, 0x5E03C64Bu,
    0x378AD10Cu, 0xC43CD230u, 0x61326BC9u, 0xEA24B45Eu, 0x87BBF6B1u, 0x53A7715Fu, 0x96EDAE5Cu, 0x5CA211D2u, 0xC348277Eu,
    0xDE72533Bu, 0x9FA9B61Du, 0xDD786BF7u, 0xF87BA513u, 0xEE602204u, 0x123AA1ABu, 0xB7F3ECA1u, 0xC97C0C01u, 0x2F8556CDu,
    0x38B84C7Du, 0xCDECC238u, 0x3C31D8BFu, 0x2B7F9BC8u, 0x7C50AD43u, 0xBC5D1108u, 0x83A664E7u, 0xBB5A1E47u, 0x83BC550Au,
    0x9F7CE58Fu, 0x8CBFFD53u, 0x424F80A0u, 0x864B03AEu, 0x7C3689DCu, 0xDCEE8C18u, 0x44D2709Fu, 0xB84DB493u, 0x85DC8364u,
    0xD7C6BADDu, 0xC694E875u, 0xF861E7CAu, 0x777EC6EFu, 0x2393DFC8u, 0xABDEF141u, 0x7B420F92u, 0x0F8C1911u, 0x6034E61Eu,
    0xEABE0032u, 0xBF41715Du, 0x8947A41Cu,
    0x9925C067u, 0x1D79B81Cu, 0xF9C3EB12u, 0x119F1244u, 0xFC12C26Eu, 0x6AA98185u, 0x7505EF42u, 0xAD29236Eu, 0xD06BD5B2u,
    0xD49A5421u, 0xBE054C73u, 0x1C1DD8CEu, 0x7A4CDFC3u, 0xBD36AE49u, 0x3599A872u, 0xBCC9A791u, 0xC721C2ABu, 0x29972BF5u,
    0xCDD4AEB5u, 0x1B59D99Eu, 0x589AD0AEu, 0x83258230u, 0x515C25F5u, 0xD252B18Fu, 0xB8F8D0AEu, 0x2406AF37u, 0x5519B61Au,
    0x5FC29285u, 0xFE75E818u, 0xE55253E8u, 0x284F1925u, 0xC9789984u, 0x357638EAu, 0x7939AA29u, 0x804BC50Du, 0x7B434C9Au,
    0xE42FA6F7u, 0x7FE84E9Eu, 0xFA35111Fu, 0x5B72184Au, 0x1B2AE76Cu, 0x0F334493u, 0x4835F342u, 0x3F7F3587u, 0x35BC0933u,
    0x3ABFC3EEu, 0xF833735Au, 0xF463F569u, 0x3620668Eu, 0x5374A87Eu, 0x98C1C4CEu, 0xAE0CADF3u, 0x2BBA24D3u, 0x71C2EC23u,
    0x041E206Du, 0x877A2CF7u, 0x81332D8Cu, 0x507C807Du, 0x76F0E272u, 0x35C97FE3u, 0x1D59E7C9u, 0x9BD332FBu, 0x2BEF17A5u,
    0x3EFBF17Au, 0xE193801Eu, 0xF6C29CF8u, 0x423D8367u, 0xECA1A362u, 0x95C392B3u, 0x813B3D06u, 0xA0D27180u, 0x874E227Fu,
    0x1C25FCFFu, 0x8D150D40u, 0xB699A081u, 0x5FA93914u, 0xB57E3AA1u, 0x9B20585Au, 0x6A3525F3u, 0xBC87A0F7u, 0xF8F6EA7Du,
    0xB6AA477Fu, 0x36F78B53u, 0x198C9A6Eu, 0xBB96160Du, 0x1ED4D745u, 0x75060BEDu, 0x9899D996u, 0xA478703Eu, 0x6D7004FEu,
    0x3E433B5Fu, 0xEF9F3DC2u, 0x46B0D46Fu, 0x25EDE02Au, 0xBF718B3Au, 0xD2F55047u, 0x398A31B5u,
};
template <size_t N> bool inSet(const uint32_t (&s)[N], uint32_t c) { for (uint32_t x : s) if (x == c) return true; return false; }

struct Verdict { bool readable = false, naked = false, revealing = false, shirtless = false, base = false; uint32_t sig = 0; };
Verdict judge(const uint32_t* cats, int n) {
    Verdict v;
    v.readable = n >= 0;
    bool top = false, bottom = false, anyClothes = false, revTop = false, revBottom = false;
    uint32_t sig = 2166136261u;
    for (int i = 0; i < n; ++i) {
        const uint32_t c = cats[i];
        sig = (sig ^ c) * 16777619u;
        const bool rt = inSet(kRevealTop, c), rb = inSet(kRevealBottom, c);
        revTop |= rt;
        revBottom |= rb;
        if (inSet(kBaseCats, c)) { v.base = true; continue; }
        if (rt || rb || inSet(kNotClothes, c)) continue;
        anyClothes = true;
        if (inSet(kTopCats, c)) top = true;
        else if (inSet(kBottomCats, c)) bottom = true;
        else top = bottom = true;  // a dress, a costume, or a clothing type nobody has named yet: covers
    }
    v.sig = sig ^ uint32_t(n);
    v.naked = v.base && !anyClothes;                           // a body and nothing on it (or only underwear / swimwear)
    v.revealing = (revTop && !top) || (revBottom && !bottom);  // bikini, bra, underwear, lingerie showing
    v.shirtless = v.base && !top && bottom && !revTop;         // pants but no shirt
    return v;
}

// =====================================================================================================================
// The watcher (v4, the way the GTA V ModestyMod works): by MODEL. GTA VI's ped model names say what they wear
// (a_f_y_aa_touristsexy_swim_..., ..._nudist_nude_..., s_f_x_pg_stripclubdancers_00...). Such a ped is:
//   * on the street (the game's own random population): swapped for a clothed NPC of the same gender, on the same spot;
//   * a mission, story or cutscene ped (can't be removed without breaking things): hidden;
// and anyone whose clothes list shows underwear or swimwear is treated the same. Jason and Lucia get clothes from their
// own wardrobe (pieces made for their bodies), rebuilt so nothing shows through.
// =====================================================================================================================
bool s_modesty = true;        // the main switch
bool s_modestyPlayer = true;  // Jason and Lucia
bool s_modestyMen = true;     // swim-shorts men count too
int s_modestyRange = 1;       // 0 near, 1 normal, 2 far
const float kRanges[] = {40.f, 70.f, 110.f};
int g_playerDressed = 0;

// ---- the model list (from Kerosene\peds.txt, plus Modesty6.ini models.extra / models.allow) ----
const char* const kRevealWords[] = {"_swim_", "_nude_", "nudist", "beachpop", "beachwear", "revealing", "sexy", "stripclubdancers",
    "stripclubdelights", "bikini", "dancernine1nine", "naked", "bar_dancer", "lucky_the_dancer", "_beach_", "beachparty", "mudpark",
    "promotergirl", "watersports", "swinger"};
const char* const kRevealWordsFemale[] = {"nightlife", "_party_", "clubh_f", "mudparkparty", "partyredneck", "stripclub", "_pg_", "bartendergeneral"};
std::map<uint64_t, std::string> g_modelName;   // every ped model in the list
std::map<uint64_t, bool> g_revealing;          // model -> revealing (true) / clothed (false)
std::vector<uint64_t> g_clothedF, g_clothedM;  // street models in normal clothes, to swap in
std::vector<uint64_t> g_moreF, g_moreM;        // and the rest of the dressed people: shops, offices, events, missions, gangs
// Names of dressed people whose outfit would still look wrong on a passer-by.
const char* const kNotStreet[] = {"activewear", "beach", "sport", "fitness", "gym", "scuba", "swim", "surf", "diver", "diving", "wetsuit", "costume", "mascot", "mannequin",
    "prisoner", "inmate", "police", "swat", "army", "military", "firefighter", "paramedic", "surgeon", "patient", "hazmat", "junkie", "homeless", "corpse", "dead", "mime", "clown",
    "lifeguard", "yoga", "cyclist", "wrestl", "boxer", "shower", "robe", "towel", "underwear", "pajama", "pyjama", "sleep", "pool", "sauna", "massage", "spa_", "child", "kid"};
std::vector<std::string> splitList(const std::string& s) {
    std::vector<std::string> out;
    for (std::string t : split(s, ',')) { t = trim(t); for (char& c : t) c = char(tolower(uint8_t(c))); if (!t.empty()) out.push_back(t); }
    return out;
}
bool femaleName(const std::string& n) { return n.rfind("a_f_", 0) == 0 || n.rfind("s_f_", 0) == 0 || n.find("_f_") != std::string::npos; }
bool revealingName(const std::string& n) {
    for (const char* w : kRevealWords) if (n.find(w) != std::string::npos) return true;
    if (femaleName(n)) for (const char* w : kRevealWordsFemale) if (n.find(w) != std::string::npos) return true;
    return false;
}
void loadModels() {
    FILE* f = fopen((g_dir + "Modesty6\\peds.txt").c_str(), "r");
    if (!f) f = fopen((g_dir + "Kerosene\\peds.txt").c_str(), "r");
    std::vector<std::string> extra = splitList(g_ini.count("models.extra") ? g_ini["models.extra"] : "");
    // story characters with revealing scenes the clothes check can't read (Raina in Safe Word / Dirty Work): always dressed.
    // models.allow in the ini turns one off.
    for (const char* n : {"cs_raina_koleva"}) if (std::find(extra.begin(), extra.end(), n) == extra.end()) extra.push_back(n);
    const std::vector<std::string> allow = splitList(g_ini.count("models.allow") ? g_ini["models.allow"] : "");
    auto has = [](const std::vector<std::string>& v, const std::string& n) { return std::find(v.begin(), v.end(), n) != v.end(); };
    int nReveal = 0;
    if (f) {
        char line[512];
        while (fgets(line, sizeof line, f)) {
            std::string l = trim(line);
            if (l.empty() || l[0] == '#') continue;
            std::vector<std::string> p = split(l, '|');
            if (p.size() < 2) continue;
            const std::string cat = trim(p[0]);
            std::string name = trim(p[1]);
            for (char& c : name) c = char(tolower(uint8_t(c)));
            if (cat.rfind("Animals", 0) == 0) continue;
            const uint64_t key = (p.size() >= 3 && p[2].rfind("0x", 0) == 0) ? strtoull(p[2].c_str() + 2, nullptr, 16) : modelKey(name);
            g_modelName[key] = name;
            const bool rev = !has(allow, name) && (has(extra, name) || revealingName(name));
            g_revealing[key] = rev;
            nReveal += rev;
            if (rev) continue;
            bool street = true;
            for (const char* w : kNotStreet) if (name.find(w) != std::string::npos) { street = false; break; }
            if (!street) continue;
            if (cat == "Ambient Female" || cat == "Ambient Male") (cat == "Ambient Female" ? g_clothedF : g_clothedM).push_back(key);
            else if (cat == "Shops & Retail" || cat == "Service & Workers" || cat == "Food & Drink" || cat == "Tattoo & Salons" || cat == "Drivers & Transport" || cat == "Trades & Labor" ||
                     cat == "Random Events" || cat == "Gangs" || cat == "Story Missions" || cat == "Mission & Other" || cat == "Exploration & Secrets") {
                if (femaleName(name)) g_moreF.push_back(key);
                else if (name.find("_m_") != std::string::npos) g_moreM.push_back(key);
            }
        }
        fclose(f);
    }
    for (const std::string& n : extra) { const uint64_t k = modelKey(n); if (!g_modelName.count(k)) { g_modelName[k] = n; g_revealing[k] = true; ++nReveal; } }
    logLine("modesty: %d ped models, %d revealing, dressed people to borrow from: women %d + %d, men %d + %d", int(g_modelName.size()), nReveal, int(g_clothedF.size()), int(g_moreF.size()), int(g_clothedM.size()), int(g_moreM.size()));
}
std::string modelHex(uint64_t m) { char b[24]; snprintf(b, sizeof b, "%016llX", (unsigned long long)m); return b; }
std::string nameOf(uint64_t model) { auto it = g_modelName.find(model); return it != g_modelName.end() ? it->second : modelHex(model); }

// ---- the clothes of a normal NPC, learned once per model (v5: the same NPC is only re-dressed, never replaced) ----
// A donor (a street NPC model in casual clothes, same gender and body type) is made once, hidden far under you; the
// keys of its top, bottom and shoes are read off it, then it's deleted. Those pieces are NPC clothes, made for NPC
// bodies, so they fit; they're kept in Modesty6.ini (donor.<model>=...) and never learned again.
namespace game {
constexpr uint64_t kTakeOffNative = 0xD91AA37E72B91618ull;  // (Ped, item): one piece off
constexpr uint32_t kItemOff = 0x50, kRecordOff = 0x08;
struct Piece { uint32_t item = 0, cat = 0; uint64_t lo = 0; uint32_t hi = 0; bool key = false; };
// Every piece the ped wears: item, category and (when the game's record holds one) its 12-byte key.
int pieces(uint64_t meta, Piece* out, int max) {
    uint32_t count = 0;
    if (!rd(meta + kCountOff, &count) || count > kMaxComponents) { forgetRegions(); return -1; }
    int n = 0;
    for (uint32_t i = 0; i < count && n < max; ++i) {
        uint64_t block = 0, def = 0, rec = 0;
        if (!rd(meta + kBlocksOff + uint64_t(i / 3) * 8, &block)) { forgetRegions(); return -1; }
        const uint64_t entry = block + uint64_t(i % 3) * kEntrySize;
        if (!rd(entry, &def) || !rd(entry + kRecordOff, &rec)) { forgetRegions(); return -1; }
        Piece pc;
        if (!rd(def + kItemOff, &pc.item) || !rd(def + kCatOff, &pc.cat)) { forgetRegions(); return -1; }
        if (pc.item && readable(rec, 0x20 + 12)) {
            for (uint32_t o = 0; o <= 0x20; o += 4) {  // the key: its item first and the 0xFF that ends every key
                const uint8_t* k = reinterpret_cast<const uint8_t*>(rec + o);
                uint32_t item = 0;
                memcpy(&item, k, 4);
                if (item != pc.item || k[11] != 0xFF) continue;
                memcpy(&pc.lo, k, 8);
                memcpy(&pc.hi, k + 8, 4);
                pc.key = true;
                break;
            }
        }
        out[n++] = pc;
    }
    return n;
}
void takeOff(const Entity& e, uint32_t item) { vh::invoke<void>(kTakeOffNative, e, item); }
// The model's own look 0 asked for: streams and registers the model's kit, so its pieces can show on another ped.
void pinModel(uint64_t modelKey) {
    if (!canLooks) return;
    uint32_t n = kNoModel;
    uint64_t rec = 0;
    if (!guarded([&] { rec = reinterpret_cast<ModelFn>(base + kModelRva)(modelKey, &n, 1); }) || !rec) return;
    n &= kNoModel;
    if (n == kNoModel) return;
    alignas(16) uint8_t key[16];
    if (lookKey(n, 0, key)) request(key);
}
}  // namespace game

constexpr uint32_t kShoeCats[] = {0xD7C6BADDu, 0xC694E875u, 0xF861E7CAu, 0x777EC6EFu, 0x2393DFC8u, 0xABDEF141u};
struct DonorPiece { uint64_t lo; uint32_t hi; uint32_t cat; uint32_t item; };
struct Donor { uint64_t model = 0; std::vector<DonorPiece> pieces; bool ready = false, failed = false; };
std::map<uint64_t, Donor> g_donors;  // by donor model

std::string bodyType(const std::string& n) {
    for (const char* t : {"xxl", "athletic", "muscular", "slim"}) if (n.find(t) != std::string::npos) return t;
    return "mixed";
}
// The donor for a revealing model: same gender, same body type when there is one, picked the same way every time.
uint64_t donorFor(uint64_t model) {
    const std::string name = nameOf(model);
    const bool female = femaleName(name);
    std::vector<uint64_t>& pool = female ? g_clothedF : g_clothedM;
    if (pool.empty()) return 0;
    const std::string type = bodyType(name);
    std::vector<uint64_t> same;
    for (uint64_t k : pool) if (bodyType(nameOf(k)) == type) same.push_back(k);
    std::vector<uint64_t>& from = same.empty() ? pool : same;
    for (size_t t = 0; t < from.size(); ++t) {
        const uint64_t k = from[size_t((model + t) % from.size())];
        auto it = g_donors.find(k);
        if (it != g_donors.end() && it->second.failed) continue;
        return k;
    }
    return 0;
}
bool loadDonor(Donor& d) {
    auto f = g_ini.find("donor." + modelHex(d.model));
    if (f == g_ini.end()) return false;
    for (const std::string& part : split(f->second, ',')) {
        std::vector<std::string> v = split(part, ':');
        if (v.size() < 4) continue;
        d.pieces.push_back({strtoull(v[0].c_str(), nullptr, 16), uint32_t(strtoul(v[1].c_str(), nullptr, 16)), uint32_t(strtoul(v[2].c_str(), nullptr, 16)), uint32_t(strtoul(v[3].c_str(), nullptr, 16))});
    }
    d.ready = !d.pieces.empty();
    return d.ready;
}
void saveDonor(const Donor& d) {
    std::string v;
    for (const DonorPiece& p : d.pieces) {
        char b[64];
        snprintf(b, sizeof b, "%s%llX:%X:%X:%X", v.empty() ? "" : ",", (unsigned long long)p.lo, p.hi, p.cat, p.item);
        v += b;
    }
    iniSet("donor." + modelHex(d.model), v);
}

// Learning one donor at a time: spawn hidden, wait for its look to be built, read its clothes, delete it.
struct Learn { bool on = false; uint64_t model = 0; Ped ped; double readAt = 0, until = 0; } g_learn;
void tickLearn() {
    if (!g_learn.on || g_now < g_learn.readAt) return;
    Donor& d = g_donors[g_learn.model];
    const uint64_t ped = game::resolve(g_learn.ped);
    const uint64_t meta = ped ? game::metaOf(ped) : 0;
    game::Piece pcs[160];
    const int n = meta ? game::pieces(meta, pcs, 160) : -1;
    bool top = false, bottom = false;
    std::vector<DonorPiece> got;
    for (int i = 0; i < n; ++i) {
        const game::Piece& p = pcs[i];
        if (!p.key) continue;
        const bool t = inSet(kTopCats, p.cat), b = inSet(kBottomCats, p.cat), both = inSet(kBothCats, p.cat), shoe = inSet(kShoeCats, p.cat);
        if (!(t || b || both || shoe)) continue;
        top |= t || both;
        bottom |= b || both;
        got.push_back({p.lo, p.hi, p.cat, p.item});
    }
    if ((!top || !bottom) && g_now < g_learn.until) { g_learn.readAt = g_now + 0.3; return; }  // its look isn't built yet
    if (top && bottom) {
        d.pieces = got;
        d.ready = true;
        saveDonor(d);
        logLine("modesty: learned the clothes of %s (%d pieces)", nameOf(d.model).c_str(), int(got.size()));
    } else {
        d.failed = true;
        logLine("modesty: %s has no top and bottom to lend (%d pieces read)", nameOf(d.model).c_str(), n);
    }
    if (ENTITY::DOES_ENTITY_EXIST(g_learn.ped)) {
        ENTITY::SET_ENTITY_AS_MISSION_ENTITY(g_learn.ped, TRUE, TRUE);
        Entity ref = g_learn.ped;
        PED::DELETE_PED(reinterpret_cast<Any>(&ref));
        if (ENTITY::DOES_ENTITY_EXIST(g_learn.ped)) { ref = g_learn.ped; ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&ref)); }
    }
    g_learn.on = false;
}
// The donor's clothes, if known; starts learning them otherwise (false until they're there).
Donor* donorReady(uint64_t donorModel) {
    Donor& d = g_donors[donorModel];
    d.model = donorModel;
    if (d.ready || d.failed) return d.ready ? &d : nullptr;
    if (loadDonor(d)) return &d;
    if (g_learn.on) return nullptr;
    if (!vh::invoke<BOOL>(0x292E82253C0F6216ull, donorModel)) { d.failed = true; return nullptr; }  // IS_MODEL_A_PED
    const Vector3 c = pos(me());
    Ped p{};
    if (!spawnPed(donorModel, vec(c.x, c.y, c.z - 40.f), 0.f, &p) || !p.valid()) { d.failed = true; return nullptr; }
    ENTITY::SET_ENTITY_VISIBLE(p, FALSE);
    ENTITY::FREEZE_ENTITY_POSITION(p, TRUE);
    ENTITY::SET_ENTITY_COLLISION(p, FALSE, FALSE, FALSE);
    ENTITY::SET_ENTITY_INVINCIBLE(p, TRUE);
    g_learn = Learn{true, donorModel, p, g_now + 0.8, g_now + 6.0};
    return nullptr;
}

// ---- per ped ----
enum class Step { Check, Wait, Loading, Worn, Strip, Rebuilt, Done, Gave };
struct Watch {
    Entity e;
    uint64_t model = 0, donor = 0;
    Step step = Step::Check;
    double next = 0, seen = 0, deadline = 0, askAt = 0;
    bool hiddenByUs = false;
    int tries = 0;
};
std::vector<Watch> g_watch;
size_t g_cursor = 0;
double g_listAt = 0, g_logAt = 0;
std::set<uint64_t> g_loggedModels;
int g_dressed = 0;

void setHidden(Watch& w, bool hide) {
    if (!ENTITY::DOES_ENTITY_EXIST(w.e)) return;
    ENTITY::SET_ENTITY_VISIBLE(w.e, hide ? FALSE : TRUE);
    w.hiddenByUs = hide;
}
// What the ped shows, read from its clothes list (underwear or swimwear with nothing over it, or nothing at all).
bool showsSkin(const Entity& e, bool* readOk) {
    *readOk = false;
    const uint64_t ped = game::resolve(e);
    const uint64_t meta = ped ? game::metaOf(ped) : 0;
    if (!meta) return false;
    uint32_t cats[160];
    const int n = game::categories(meta, cats, 160);
    if (n < 0) return false;
    *readOk = true;
    const Verdict v = judge(cats, n);
    return v.naked || v.revealing;
}
bool isRevealing(const Entity& e, uint64_t model) {
    auto it = g_revealing.find(model);
    bool rev = it != g_revealing.end() && it->second;
    const std::string n = nameOf(model);
    if (rev && !s_modestyMen && !femaleName(n) && n.find("_nude_") == std::string::npos && n.find("nudist") == std::string::npos) rev = false;
    if (!rev) { bool ok = false; rev = showsSkin(e, &ok); }
    return rev;
}
// The ped's clothes now: has a top and a bottom of the donor's on it.
bool wearsDonor(const Entity& e, const Donor& d) {
    const uint64_t ped = game::resolve(e);
    const uint64_t meta = ped ? game::metaOf(ped) : 0;
    game::Piece pcs[160];
    const int n = meta ? game::pieces(meta, pcs, 160) : -1;
    bool top = false, bottom = false;
    for (int i = 0; i < n; ++i)
        for (const DonorPiece& dp : d.pieces)
            if (pcs[i].item == dp.item) { top |= inSet(kTopCats, dp.cat) || inSet(kBothCats, dp.cat); bottom |= inSet(kBottomCats, dp.cat) || inSet(kBothCats, dp.cat); }
    return top && bottom;
}

void refreshList() {
    std::vector<Entity> raw;
    const Ped self = me();
    scanManaged([&](Any b) { PED::GET_PED_NEARBY_PEDS(self, b, -1); }, raw, 64);
    const Vector3 c = pos(self);
    const float range = kRanges[std::max(0, std::min(2, s_modestyRange))];
    for (const Entity& e : raw) {
        if (e == self || e == g_learn.ped || !ENTITY::DOES_ENTITY_EXIST(e) || !ENTITY::IS_ENTITY_A_PED(e) || PED::IS_PED_A_PLAYER(e)) continue;
        if (len(sub(pos(e), c)) > range) continue;
        bool known = false;
        for (Watch& w : g_watch) if (w.e == e) { w.seen = g_now; known = true; break; }
        if (known) continue;
        Watch w;
        w.e = e;
        w.seen = g_now;
        w.next = g_now;
        w.model = vh::invoke<uint64_t>(game::kGetEntityModel, e);
        g_watch.push_back(w);
    }
    for (size_t i = 0; i < g_watch.size();) {
        if (g_now - g_watch[i].seen > 5.0 || !ENTITY::DOES_ENTITY_EXIST(g_watch[i].e)) { g_watch[i] = g_watch.back(); g_watch.pop_back(); }
        else ++i;
    }
}

void stepWatch(Watch& w) {
    switch (w.step) {
    case Step::Check: {
        const bool rev = isRevealing(w.e, w.model);
        if (!g_loggedModels.count(w.model) && g_loggedModels.size() < 400) {
            g_loggedModels.insert(w.model);
            logLine("modesty: %s pop %u -> %s", nameOf(w.model).c_str(), unsigned(ENTITY::GET_ENTITY_POPULATION_TYPE(w.e)), rev ? "dress" : "ok");
        }
        if (!rev) { if (w.hiddenByUs) setHidden(w, false); w.next = g_now + 3.0; return; }
        setHidden(w, true);  // not seen until dressed
        w.donor = donorFor(w.model);
        if (!w.donor) { w.step = Step::Gave; w.next = g_now + 2.0; return; }
        w.step = Step::Wait;
        w.next = g_now;
        return;
    }
    case Step::Wait: {  // the donor's clothes known?
        setHidden(w, true);
        Donor* d = donorReady(w.donor);
        if (!d) {
            if (g_donors[w.donor].failed) { w.donor = donorFor(w.model); if (!w.donor) w.step = Step::Gave; }
            w.next = g_now + 0.3;
            return;
        }
        game::pinModel(w.donor);
        for (const DonorPiece& p : d->pieces) { alignas(16) uint8_t k[16] = {}; memcpy(k, &p.lo, 8); memcpy(k + 8, &p.hi, 4); game::request(k); }
        w.step = Step::Loading;
        w.deadline = g_now + 8.0;
        w.askAt = g_now + 1.0;
        w.next = g_now + 0.1;
        return;
    }
    case Step::Loading: {
        setHidden(w, true);
        Donor& d = g_donors[w.donor];
        bool all = true;
        for (const DonorPiece& p : d.pieces) { alignas(16) uint8_t k[16] = {}; memcpy(k, &p.lo, 8); memcpy(k + 8, &p.hi, 4); if (game::resident(k) != 1) { all = false; break; } }
        if (!all && g_now < w.deadline) {
            if (g_now > w.askAt) { game::pinModel(w.donor); for (const DonorPiece& p : d.pieces) { alignas(16) uint8_t k[16] = {}; memcpy(k, &p.lo, 8); memcpy(k + 8, &p.hi, 4); game::request(k); } w.askAt = g_now + 1.0; }
            w.next = g_now + 0.1;
            return;
        }
        for (const DonorPiece& p : d.pieces) { alignas(16) uint8_t k[16] = {}; memcpy(k, &p.lo, 8); memcpy(k + 8, &p.hi, 4); game::wear(w.e, k); }
        w.step = Step::Worn;
        w.next = g_now + 0.3;
        return;
    }
    case Step::Worn: {
        setHidden(w, true);
        if (!wearsDonor(w.e, g_donors[w.donor])) {
            if (++w.tries < 3) { w.step = Step::Wait; w.next = g_now + 0.5; return; }
            g_donors[w.donor].failed = true;  // these pieces don't go on: another donor next time
            g_ini.erase("donor." + modelHex(w.donor));
            w.tries = 0;
            w.step = Step::Check;
            w.next = g_now + 0.5;
            logLine("modesty: %s's clothes wouldn't go on %s", nameOf(w.donor).c_str(), nameOf(w.model).c_str());
            return;
        }
        // the underwear / swimwear / lingerie under it off, so nothing shows through
        const uint64_t ped = game::resolve(w.e);
        const uint64_t meta = ped ? game::metaOf(ped) : 0;
        game::Piece pcs[160];
        const int n = meta ? game::pieces(meta, pcs, 160) : -1;
        for (int i = 0; i < n; ++i) if (inSet(kRevealTop, pcs[i].cat) || inSet(kRevealBottom, pcs[i].cat)) game::takeOff(w.e, pcs[i].item);
        w.step = Step::Strip;
        w.next = g_now + 0.2;
        return;
    }
    case Step::Strip: {
        const uint64_t ped = game::resolve(w.e);
        if (ped) game::rebuild(w.e, ped);  // built again as a whole: the body under the new clothes is hidden
        w.step = Step::Rebuilt;
        w.next = g_now + 0.7;
        return;
    }
    case Step::Rebuilt: {
        if (!wearsDonor(w.e, g_donors[w.donor])) { w.step = Step::Wait; w.next = g_now + 0.3; return; }  // the rebuild lost them: again
        setHidden(w, false);
        ++g_dressed;
        w.step = Step::Done;
        w.next = g_now + 2.0;
        return;
    }
    case Step::Done: {  // stays dressed? (a cutscene or the game can dress it again)
        if (!wearsDonor(w.e, g_donors[w.donor])) { setHidden(w, true); w.step = Step::Wait; w.next = g_now; return; }
        w.next = g_now + 2.0;
        return;
    }
    case Step::Gave: {  // no clothes to give: stays hidden
        setHidden(w, true);
        w.next = g_now + 2.0;
        return;
    }
    }
}
// ---- Jason and Lucia: wardrobe pieces made for their bodies ----
const uint32_t kLuciaTops[] = {0xAC992416u, 0x9ADB809Bu, 0xFF56C990u};
const uint32_t kLuciaBottoms[] = {0x0527B547u, 0xA27BB336u, 0x81B80FB2u};
const uint32_t kJasonTops[] = {0x79534065u, 0x7291D2F9u, 0xD180F357u};
const uint32_t kJasonBottoms[] = {0x918988BBu, 0x22E2568Eu, 0x4F39C878u};
struct PlayerJob { int step = 0; double next = 0, deadline = 0; uint8_t top[16], bottom[16]; bool wantTop = false, wantBottom = false; int tries = 0; } g_pj;
void tickPlayerModesty() {
    if (!s_modestyPlayer || !game::check() || g_now < g_pj.next) return;
    const Ped p = me();
    const uint64_t ped = game::resolve(p);
    if (!ped) { g_pj.next = g_now + 2.0; return; }
    if (g_pj.step == 0) {
        const uint64_t meta = game::metaOf(ped);
        uint32_t cats[160];
        const int n = meta ? game::categories(meta, cats, 160) : -1;
        if (n < 0) { g_pj.next = g_now + 2.0; return; }
        bool top = false, bottom = false, revTop = false, revBottom = false;
        for (int i = 0; i < n; ++i) {
            const uint32_t c = cats[i];
            if (inSet(kTopCats, c)) top = true;
            if (inSet(kBottomCats, c)) bottom = true;
            if (inSet(kBothCats, c)) top = bottom = true;
            revTop |= inSet(kRevealTop, c);
            revBottom |= inSet(kRevealBottom, c);
        }
        static double loggedAt = -100;
        if (g_now - loggedAt > 30) {
            loggedAt = g_now;
            std::string l;
            for (int i = 0; i < n && i < 40; ++i) { char b[12]; snprintf(b, sizeof b, " %08X", cats[i]); l += b; }
            logLine("modesty: your character wears%s (top %d bottom %d)", l.c_str(), top, bottom);
        }
        const Verdict v = judge(cats, n);
        const bool shows = v.naked || v.revealing || (revTop && !top) || (revBottom && !bottom);
        g_pj.wantTop = shows && !top;
        g_pj.wantBottom = shows && !bottom;
        if ((!g_pj.wantTop && !g_pj.wantBottom) || g_pj.tries >= 3) { g_pj.next = g_now + 2.0; if (top && bottom) g_pj.tries = 0; return; }
        const int g = game::gender(ped);
        uint8_t probe[16];
        const bool female = g >= 0 && game::itemKey(kLuciaTops[0], g, probe);
        const int k = g_pj.tries % 3;
        bool ok = g >= 0;
        if (ok && g_pj.wantTop) ok = game::itemKey((female ? kLuciaTops : kJasonTops)[k], g, g_pj.top) && game::request(g_pj.top);
        if (ok && g_pj.wantBottom) ok = game::itemKey((female ? kLuciaBottoms : kJasonBottoms)[k], g, g_pj.bottom) && game::request(g_pj.bottom);
        ++g_pj.tries;
        if (!ok) { g_pj.next = g_now + 2.0; return; }
        g_pj.step = 1;
        g_pj.deadline = g_now + 8.0;
        g_pj.next = g_now + 0.25;
        return;
    }
    if (g_pj.step == 1) {
        const bool tIn = !g_pj.wantTop || game::resident(g_pj.top) == 1, bIn = !g_pj.wantBottom || game::resident(g_pj.bottom) == 1;
        if (tIn && bIn) {
            if (g_pj.wantTop) game::wear(p, g_pj.top);
            if (g_pj.wantBottom) game::wear(p, g_pj.bottom);
            g_pj.step = 2;
            g_pj.next = g_now + 0.4;
            return;
        }
        if (g_now > g_pj.deadline) { g_pj.step = 0; g_pj.next = g_now + 2.0; return; }
        g_pj.next = g_now + 0.25;
        return;
    }
    if (g_pj.step == 2) {
        game::rebuild(p, ped);  // the body is hidden under the new clothes
        ++g_playerDressed;
        g_pj.step = 0;
        g_pj.next = g_now + 3.0;
    }
}

// Learns a few common donors at start (one at a time, hidden), so the first NPCs are dressed fast.
void prewarmDonors() {
    for (size_t i = 0; i < g_clothedF.size() && i < 2; ++i) { Donor& d = g_donors[g_clothedF[i]]; d.model = g_clothedF[i]; loadDonor(d); }
    for (size_t i = 0; i < g_clothedM.size() && i < 2; ++i) { Donor& d = g_donors[g_clothedM[i]]; d.model = g_clothedM[i]; loadDonor(d); }
}

void modestyOff() {
    for (Watch& w : g_watch) if (w.hiddenByUs) setHidden(w, false);
    g_watch.clear();
}
void tickModesty() {
    if (!s_modesty || !game::check()) return;
    if (g_modelName.empty()) { loadModels(); prewarmDonors(); }
    if (g_now >= g_listAt) { g_listAt = g_now + 0.5; refreshList(); }
    tickLearn();
    tickPlayerModesty();
    if (g_now >= g_logAt) { g_logAt = g_now + 20.0; logLine("modesty: watching %d, dressed %d", int(g_watch.size()), g_dressed); }
    if (g_watch.empty()) return;
    int budget = 6;
    for (size_t k = 0; k < g_watch.size() && budget > 0; ++k) {
        g_cursor = (g_cursor + 1) % g_watch.size();
        Watch& w = g_watch[g_cursor];
        if (g_now < w.next) continue;
        stepWatch(w);
        --budget;
    }
}
std::string modestyStatus() { return s_modesty ? "ON" : "OFF"; }
