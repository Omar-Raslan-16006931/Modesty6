// Modesty 6 — Missions: skip missions on offer, skip missions that start by themselves, replay (jump to) a mission.
// Included by modesty6_menu.cpp inside namespace m6.
//
// Uses ViceHook's story flow commands (ViceHook 0.10.0 and later, game build 1.0.2.1; docs/CONSOLE.md "The flow
// commands", github.com/0x000NULL/vicehook, MIT). The mission list is ViceHook's menu/storylist.h (generated from the
// GTA VI save editor's story flow). Found with GetProcAddress: on an older ViceHook these pages say so.
//   pass NODE : a mission on offer counts as completed (only an idle offer: never one in progress);
//   arm NODE  : a mission that starts by itself is passed the moment it comes on;
//   jump NODE : the game's own flow jump to that mission, inside a replay that pauses saving (see below).

typedef int(__cdecl* FlowRunFn)(const char*, char*, int);
typedef int(__cdecl* FlowNodesFn)(uint32_t*, int);
typedef bool(__cdecl* StoryKnownFn)();
FlowRunFn g_flowRun = nullptr;
FlowNodesFn g_flowNodes = nullptr;
StoryKnownFn g_storyKnown = nullptr;

void storyInit(HMODULE vh) {
    if (!vh) return;
    g_flowRun = reinterpret_cast<FlowRunFn>(reinterpret_cast<void*>(GetProcAddress(vh, "flowRun")));
    g_flowNodes = reinterpret_cast<FlowNodesFn>(reinterpret_cast<void*>(GetProcAddress(vh, "getFlowActiveNodes")));
    g_storyKnown = reinterpret_cast<StoryKnownFn>(reinterpret_cast<void*>(GetProcAddress(vh, "gameStoryKnown")));
    logLine("missions: flowRun %s, active nodes %s", g_flowRun ? "yes" : "no", g_flowNodes ? "yes" : "no");
}
bool storyReady(bool say) {
    if (!g_flowRun || !g_flowNodes) { if (say) notify("Missions need a newer ViceHook.dll (0.10 or later)"); return false; }
    if (g_storyKnown && !g_storyKnown()) { if (say) notify("Missions work on game build 1.0.2.1 only"); return false; }
    return true;
}
std::string flow(const std::string& line) {
    static char out[16384];
    out[0] = 0;
    if (!g_flowRun) return "";
    g_flowRun(line.c_str(), out, int(sizeof out));
    logLine("flow %s -> %s", line.c_str(), out);
    return out;
}
// The flow's answer: the most useful line as a message (its first lines name the program and runner).
void sayFlow(const std::string& text, const std::string& fallback) {
    std::string best;
    for (const std::string& l : split(text, '\n')) {
        const std::string t = trim(l);
        if (t.empty()) continue;
        best = t;  // the last line is the outcome
    }
    notify(best.empty() ? fallback : best);
}
std::string missionName(const StoryMission& m) {
    char b[160];
    snprintf(b, sizeof b, "Ch %d: %s", m.chapter, *m.title ? m.title : (*m.id ? m.id : "Unnamed"));
    return b;
}
void passMission(const StoryMission& m) {
    if (!storyReady(true)) return;
    char l[40];
    snprintf(l, sizeof l, "pass 0x%08X", m.node);
    sayFlow(flow(l), "Skipped " + missionName(m));
}
void armMission(const StoryMission& m) {
    if (!storyReady(true)) return;
    char l[40];
    snprintf(l, sizeof l, "arm 0x%08X", m.node);
    sayFlow(flow(l), "Will skip " + missionName(m));
}
// Replay, the GTA V way: your story save is never touched.
//   1. your save files are copied to a backup folder (Modesty6-save-backups beside the layer's data folder);
//   2. the game's saving is paused for the whole replay (ViceHook's holdGameSaves, every frame), so the flow jump's
//      money, texts and unlocks are never written;
//   3. the story jumps to the mission (the game's own flow jump);
//   4. when the mission is over (its story node done) or you pick End Replay, held saves are thrown away and the game
//      asks you to load your save: you're back exactly where you were.
typedef uint32_t(__cdecl* HoldSavesFn)(DWORD);
typedef void(__cdecl* DropSavesFn)(uint32_t);
HoldSavesFn g_holdSaves = nullptr;
DropSavesFn g_dropSaves = nullptr;
bool g_replaying = false;
bool g_newSaveMode = false;  // Set Story Progress: autosave paused until "Done Saving"
const StoryMission* g_replayMission = nullptr;
bool g_replayNodeSeen = false;
double g_replayStarted = 0, g_replayNodeGoneAt = 0;
std::string g_replayBackup;

void replayInit(HMODULE vh) {
    if (!vh) return;
    g_holdSaves = reinterpret_cast<HoldSavesFn>(reinterpret_cast<void*>(GetProcAddress(vh, "holdGameSaves")));
    g_dropSaves = reinterpret_cast<DropSavesFn>(reinterpret_cast<void*>(GetProcAddress(vh, "dropHeldSaves")));
}
std::string envStr(const char* n) { char b[MAX_PATH] = ""; DWORD k = GetEnvironmentVariableA(n, b, MAX_PATH); return k && k < MAX_PATH ? b : ""; }
bool dirExists(const std::string& d) { DWORD a = GetFileAttributesA(d.c_str()); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }
// The layer's data folder: LARP_DATA_DIR, a data folder beside the layer (portable), else %LOCALAPPDATA%\larp\data.
std::string layerDataDir() {
    std::string d = envStr("LARP_DATA_DIR");
    if (!d.empty() && dirExists(d)) return d;
    std::string up = g_dir;  // ...\mods\ -> ...\data
    if (!up.empty() && (up.back() == '\\' || up.back() == '/')) up.pop_back();
    const size_t sl = up.find_last_of("\\/");
    if (sl != std::string::npos && dirExists(up.substr(0, sl) + "\\data")) return up.substr(0, sl) + "\\data";
    d = envStr("APPDATA") + "\\app.skuza.vodka\\data";  // VODKA's launcher keeps saves here
    if (dirExists(d)) return d;
    d = envStr("LOCALAPPDATA") + "\\larp\\data";
    return dirExists(d) ? d : "";
}
void makeDirs(const std::string& d) {  // every missing folder on the way
    for (size_t i = 3; i <= d.size(); ++i)
        if (i == d.size() || d[i] == '\\' || d[i] == '/') CreateDirectoryA(d.substr(0, i).c_str(), nullptr);
}
int copyTree(const std::string& from, const std::string& to) {
    makeDirs(to);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((from + "\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    int n = 0;
    do {
        const std::string nm = fd.cFileName;
        if (nm == "." || nm == "..") continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) n += copyTree(from + "\\" + nm, to + "\\" + nm);
        else if (CopyFileA((from + "\\" + nm).c_str(), (to + "\\" + nm).c_str(), FALSE)) ++n;
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return n;
}
// Copies every folder of the data folder with "save" in its name. Returns where, or "" when nothing was found.
std::string backupSaves() {
    const std::string data = layerDataDir();
    if (data.empty()) return "";
    SYSTEMTIME t;
    GetLocalTime(&t);
    char stamp[32];
    snprintf(stamp, sizeof stamp, "%04d%02d%02d-%02d%02d%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    const std::string root = data + "\\..\\Modesty6-save-backups";
    CreateDirectoryA(root.c_str(), nullptr);
    const std::string dest = root + "\\" + stamp;
    int files = 0;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((data + "\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return "";
    do {
        std::string nm = fd.cFileName, low = nm;
        for (char& c : low) c = char(tolower(uint8_t(c)));
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || nm == "." || nm == "..") continue;
        if (low.find("save") != std::string::npos || low.find("user") != std::string::npos)
            files += copyTree(data + "\\" + nm, dest + "\\" + nm);
        else if (dirExists(data + "\\" + nm + "\\saves"))  // VODKA: data\<title id>\saves
            files += copyTree(data + "\\" + nm + "\\saves", dest + "\\" + nm + "\\saves");
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    logLine("replay: %d save files backed up to %s", files, dest.c_str());
    return files ? dest : "";
}
bool nodeActive(uint32_t node) {
    static uint32_t ids[5000];
    const int n = g_flowNodes ? g_flowNodes(ids, 5000) : -1;
    for (int i = 0; i < n; ++i) if (ids[i] == node) return true;
    return false;
}
void endReplay(const char* why) {
    if (!g_replaying) return;
    g_replaying = false;
    if (g_dropSaves) g_dropSaves(0xFFFFFFFFu);  // nothing from the replay gets written
    logLine("replay: ended (%s)", why);
    notify(std::string("Replay over (") + why + ")");
    notify("Load your last save to go back to your story");
    flash("REPLAY OVER - LOAD YOUR SAVE");
}
// Every frame: keep saving paused, and end the replay when the mission's story node has come and gone.
void tickReplay() {
    if (g_newSaveMode && g_holdSaves) g_holdSaves(2500);  // autosave can't overwrite your old saves
    if (!g_replaying) return;
    if (g_holdSaves) g_holdSaves(2500);
    if (!g_replayMission || g_now - g_replayStarted < 8.0) return;
    static double checkAt = 0;
    if (g_now < checkAt) return;
    checkAt = g_now + 1.0;
    const bool on = nodeActive(g_replayMission->node);
    if (on) { g_replayNodeSeen = true; g_replayNodeGoneAt = 0; return; }
    if (!g_replayNodeSeen) return;
    if (!g_replayNodeGoneAt) g_replayNodeGoneAt = g_now;
    else if (g_now - g_replayNodeGoneAt > 6.0) endReplay("mission finished");
}
uint32_t g_replayPending = 0;
// Set Story Progress -> a NEW save: the story jumps, autosaves are paused (so your current saves stay as they are),
// and you save the new progress yourself into an empty slot (pause menu saves still work). "Done" turns autosave back on.
uint32_t g_setPending = 0;
double g_setAskedAt = 0;
void endNewSaveMode() {
    if (!g_newSaveMode) return;
    g_newSaveMode = false;
    logLine("story: new-save mode off, autosave back on");
    notify("Autosave is back on");
}
void setStoryTo(const StoryMission& m) {
    if (!storyReady(true)) return;
    if (!g_holdSaves) { notify("Needs ViceHook 0.9.1 or newer (it pauses autosave)"); return; }
    if (g_replaying) { notify("A replay is running: End Replay first"); return; }
    if (g_setPending != m.node || g_now - g_setAskedAt > 5.0) {
        g_setPending = m.node;
        g_setAskedAt = g_now;
        notify("Press again: you get a NEW save at " + missionName(m));
        return;
    }
    g_setPending = 0;
    const std::string b = backupSaves();
    g_newSaveMode = true;
    g_holdSaves(2500);
    char l[64];
    snprintf(l, sizeof l, "jump 0x%08X", m.node);
    sayFlow(flow(l), "Story moved to " + missionName(m));
    notify("Now SAVE it: Pause -> Save Game -> pick an EMPTY slot");
    notify("Then this menu -> Missions -> Done Saving");
    flash("SAVE TO AN EMPTY SLOT");
    logLine("story: new save at %s (backup %s)", missionName(m).c_str(), b.c_str());
}
double g_jumpAskedAt = 0;
void jumpMission(const StoryMission& m) {
    if (!storyReady(true)) return;
    if (!g_holdSaves || !g_dropSaves) { notify("Replay needs ViceHook 0.9.1 or newer (it pauses saving)"); return; }
    if (g_replaying) { notify("A replay is running: End Replay first"); return; }
    if (g_replayPending != m.node || g_now - g_jumpAskedAt > 5.0) {
        g_replayPending = m.node;
        g_jumpAskedAt = g_now;
        notify("Press again to replay " + missionName(m));
        return;
    }
    g_replayPending = 0;
    g_replayBackup = backupSaves();
    notify(g_replayBackup.empty() ? "Couldn't find your saves to back up: saving is paused anyway" : "Your saves are backed up");
    g_replaying = true;
    g_replayMission = &m;
    g_replayNodeSeen = false;
    g_replayNodeGoneAt = 0;
    g_replayStarted = g_now;
    g_holdSaves(2500);
    char l[64];
    snprintf(l, sizeof l, "jump 0x%08X", m.node);
    sayFlow(flow(l), "Replaying " + missionName(m) + "...");
    notify("REPLAY: saving is paused until it's over");
    logLine("replay: started %s", missionName(m).c_str());
}

int g_offerPage = -1;
void buildOffers() {
    Page& p = g_pages[g_offerPage];
    p.items.clear();
    p.sel = p.scroll = 0;
    if (!storyReady(false)) {
        Item it; it.kind = Kind::Info; it.label = "Needs a newer ViceHook.dll"; it.desc = "Update ViceHook (0.10 or later) to skip missions.";
        p.items.push_back(it);
        return;
    }
    static uint32_t ids[5000];
    const int n = g_flowNodes(ids, 5000);
    int shown = 0;
    if (n > 0) {
        for (const StoryMission& m : kStory) {
            bool on = false;
            for (int i = 0; i < n && !on; ++i) on = ids[i] == m.node;
            if (!on) continue;
            const StoryMission* mp = &m;
            Item it; it.kind = Kind::Action; it.label = "Skip: " + missionName(m);
            it.desc = "Counts this mission as completed. Only for a mission on offer, never one you're playing. Save first!";
            it.fn = [mp] { passMission(*mp); buildOffers(); };
            p.items.push_back(it);
            ++shown;
        }
    }
    if (!shown) {
        Item it; it.kind = Kind::Info; it.label = n < 0 ? "The story didn't answer (try again)" : "No mission on offer right now";
        it.info = [] { return std::string(); };
        p.items.push_back(it);
    }
}

// The game's own Replay button on the recap page (pause menu, Progress, Missions). Rockstar left the button's slot and its
// texts in the game but no code that starts a replay. The rebuilt data.rpf of "Mission Replay" fills the slot: the button
// sends the mission's id on the script event channel PROGRESS_MENU, which no game script reads. This is the reader.
// Scripts stand still while the pause menu is open, so the event is read the moment the menu is closed.
const StoryMission* g_recapPick = nullptr;  // waiting for your yes
double g_recapAt = 0;
bool g_recapYesWas = true, g_recapNoWas = true;
void tickRecapButton() {
    static const uint32_t kChannel = joaat("PROGRESS_MENU");
    for (int i = 0; i < 16; ++i) {
        alignas(16) uint32_t msg[64] = {};
        if (!vh::invoke<BOOL>(0x9C0D08DD9812A586ull, kChannel)) break;                             // EVENTS_UI_IS_PENDING
        const BOOL got = vh::invoke<BOOL>(0x0D8086C86FDC8EFCull, kChannel, static_cast<void*>(msg));  // EVENTS_UI_PEEK_MESSAGE
        vh::invoke<void>(0x0B7137C67175DC96ull, kChannel);                                         // EVENTS_UI_POP_MESSAGE
        logLine("recap: event %d: %08X %08X %08X %08X %08X %08X %08X %08X", int(got), msg[0], msg[1], msg[2], msg[3], msg[4], msg[5], msg[6], msg[7]);
        if (!got) continue;
        for (const StoryMission& m : kStory) {
            if (!*m.id) continue;
            const uint32_t h = joaat(m.id);
            bool hit = false;
            for (int k = 0; k < 16 && !hit; ++k) hit = msg[k] == h;
            if (!hit) continue;
            g_recapPick = &m;
            g_recapAt = g_now;
            g_recapYesWas = g_recapNoWas = true;  // a key still down from the menu doesn't count
            logLine("recap: Replay pressed for %s (%s)", m.id, m.title);
            break;
        }
    }
    if (!g_recapPick) return;
    if (g_replaying) { notify("A replay is running: End Replay first"); g_recapPick = nullptr; return; }
    const bool front = gameInFront() && !g_open;
    const bool yes = front && ((GetAsyncKeyState(VK_RETURN) & 0x8000) || (g_getPad && padHeld(PAD_A)));
    const bool no = front && ((GetAsyncKeyState(VK_BACK) & 0x8000) || (g_getPad && padHeld(PAD_B)));
    const bool yesHit = yes && !g_recapYesWas, noHit = no && !g_recapNoWas;
    g_recapYesWas = yes;
    g_recapNoWas = no;
    if (noHit || g_now - g_recapAt > 20.0) { notify("Replay cancelled"); g_recapPick = nullptr; return; }
    if (!yesHit) return;
    const StoryMission& m = *g_recapPick;
    g_recapPick = nullptr;
    // A node that doesn't exist: nothing can be passed, but the answer says when a mission holds the story flow.
    if (storyReady(true) && flow("pass 0x00000001").find("runner is paused") != std::string::npos) {
        notify("You're in a mission: finish or quit it, then replay");
        return;
    }
    g_replayPending = m.node;  // your yes here is the second press
    g_jumpAskedAt = g_now;
    jumpMission(m);
}
