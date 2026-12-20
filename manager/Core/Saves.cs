using System.IO;
using System.Text;

namespace Modesty6Manager.Core;

public record SaveBackup(string Name, string Path, DateTime When, int Files)
{
    public string Label => $"{When:yyyy-MM-dd  HH:mm:ss}   ({Files} files)";
}

/// One story save slot (a GDK container: SARC0000~&lt;fnv64 of the name&gt;\vN\{0,1,manifest}).
public record SaveSlot(string Name, string Dir, string VersionDir, string Mission, DateTime When)
{
    public int Number => int.TryParse(Name.Length > 4 ? Name[4..] : "", out var n) ? n : -1;
    public string Title => Number == 15 ? "Autosave" : $"Slot {Number + 1}";
    public string Detail => $"{(string.IsNullOrEmpty(Mission) ? "Story save" : Mission)}  ·  {When:yyyy-MM-dd HH:mm}";
}

/// Save folders of the layer: backups, slots, duplicating a slot.
public static class Saves
{
    /// The layer's data folder: LARP_DATA_DIR, a data folder beside the layer, VODKA's %APPDATA%\app.skuza.vodka\data,
    /// else %LOCALAPPDATA%\larp\data.
    public static string DataDir(string modsFolder)
    {
        var env = Environment.GetEnvironmentVariable("LARP_DATA_DIR");
        if (!string.IsNullOrEmpty(env) && Directory.Exists(env)) return env;
        try
        {
            var beside = Path.Combine(Directory.GetParent(modsFolder)!.FullName, "data");
            if (Directory.Exists(beside)) return beside;
        }
        catch { }
        var vodka = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "app.skuza.vodka", "data");
        if (Directory.Exists(vodka)) return vodka;
        var local = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "larp", "data");
        return Directory.Exists(local) ? local : null;
    }

    /// Folders to back up, relative to the data folder: "...save..." folders, or &lt;title id&gt;\saves (VODKA).
    static IEnumerable<string> SaveFolders(string data)
    {
        foreach (var d in Directory.GetDirectories(data))
        {
            var n = Path.GetFileName(d);
            var low = n.ToLowerInvariant();
            if (low.Contains("save") || low.Contains("user")) yield return n;
            else if (Directory.Exists(Path.Combine(d, "saves"))) yield return Path.Combine(n, "saves");
        }
    }

    public static string BackupRoot(string data) => Path.GetFullPath(Path.Combine(data, "..", "Modesty6-save-backups"));

    public static List<SaveBackup> List(string data)
    {
        var root = data == null ? null : BackupRoot(data);
        if (root == null || !Directory.Exists(root)) return new();
        return new DirectoryInfo(root).GetDirectories()
            .Select(d => new SaveBackup(d.Name, d.FullName, d.CreationTime, d.EnumerateFiles("*", SearchOption.AllDirectories).Count()))
            .Where(b => b.Files > 0)
            .OrderByDescending(b => b.When).ToList();
    }

    static int CopyTree(string from, string to)
    {
        Directory.CreateDirectory(to);
        int n = 0;
        foreach (var f in Directory.GetFiles(from)) { File.Copy(f, Path.Combine(to, Path.GetFileName(f)), true); n++; }
        foreach (var d in Directory.GetDirectories(from)) n += CopyTree(d, Path.Combine(to, Path.GetFileName(d)));
        return n;
    }

    public static SaveBackup BackupNow(string data)
    {
        var dest = Path.Combine(BackupRoot(data), DateTime.Now.ToString("yyyyMMdd-HHmmss"));
        int n = 0;
        foreach (var rel in SaveFolders(data)) n += CopyTree(Path.Combine(data, rel), Path.Combine(dest, rel));
        if (n == 0) { if (Directory.Exists(dest)) Directory.Delete(dest, true); throw new IOException("no save folders found in " + data); }
        return new SaveBackup(Path.GetFileName(dest), dest, DateTime.Now, n);
    }

    /// Puts a backup back (the current saves are backed up first).
    public static void Restore(string data, SaveBackup b)
    {
        BackupNow(data);
        foreach (var d in Directory.GetDirectories(b.Path))
            CopyTree(d, Path.Combine(data, Path.GetFileName(d)));
    }

    // ---------------------------------------------------------------- slots
    /// Folder holding the SARC#### containers (data\&lt;title&gt;\saves\&lt;user&gt;\&lt;container set&gt;), or null.
    public static string SlotsDir(string data)
    {
        if (data == null) return null;
        try
        {
            foreach (var title in Directory.GetDirectories(data))
            {
                var saves = Path.Combine(title, "saves");
                if (!Directory.Exists(saves)) continue;
                foreach (var user in Directory.GetDirectories(saves))
                {
                    if (Path.GetFileName(user).Contains("backup", StringComparison.OrdinalIgnoreCase)) continue;
                    foreach (var set in Directory.GetDirectories(user))
                        if (Directory.GetDirectories(set, "SARC*~*").Length > 0) return set;
                }
            }
        }
        catch { }
        return null;
    }

    static string LatestVersion(string container) =>
        Directory.GetDirectories(container, "v*")
            .Select(d => (d, n: int.TryParse(Path.GetFileName(d)[1..], out var x) ? x : -1))
            .Where(t => t.n >= 0 && File.Exists(Path.Combine(t.d, "0")))
            .OrderByDescending(t => t.n).Select(t => t.d).FirstOrDefault();

    /// The mission name the game writes into the save header (UTF-16).
    static string MissionName(string versionDir)
    {
        try
        {
            var b = File.ReadAllBytes(Path.Combine(versionDir, "1"));
            for (int i = 0; i + 8 < b.Length; i += 2)
            {
                var sb = new StringBuilder();
                int j = i;
                while (j + 1 < b.Length && b[j + 1] == 0 && b[j] >= 0x20 && b[j] < 0x7F) { sb.Append((char)b[j]); j += 2; }
                if (sb.Length >= 4) return sb.ToString();
            }
        }
        catch { }
        return "";
    }

    public static List<SaveSlot> Slots(string data)
    {
        var dir = SlotsDir(data);
        if (dir == null) return new();
        var list = new List<SaveSlot>();
        foreach (var c in Directory.GetDirectories(dir, "SARC*~*"))
        {
            var name = Path.GetFileName(c).Split('~')[0];
            var v = LatestVersion(c);
            if (v == null) continue;
            list.Add(new SaveSlot(name, c, v, MissionName(v), File.GetLastWriteTime(Path.Combine(v, "0"))));
        }
        return list.OrderBy(s => s.Number == 15 ? -1 : s.Number).ToList();
    }

    /// The container folder suffix: FNV-1a 64 of the container name.
    public static string Fnv64(string s)
    {
        ulong h = 0xcbf29ce484222325;
        foreach (var c in Encoding.ASCII.GetBytes(s)) { h ^= c; h *= 0x100000001b3; }
        return h.ToString("x16");
    }

    static string FreeSlot(string dir)
    {
        var used = Directory.GetDirectories(dir, "SARC*~*").Select(d => Path.GetFileName(d).Split('~')[0]).ToHashSet(StringComparer.OrdinalIgnoreCase);
        for (int i = 0; i < 15; i++) { var n = $"SARC{i:D4}"; if (!used.Contains(n)) return n; }
        throw new IOException("every save slot is full: delete one in the game first");
    }

    static void FixManifest(string dest, string fromName, string target)
    {
        // the manifest names the container: SARC#### -> the new name (same length)
        var man = Path.Combine(dest, "manifest");
        if (!File.Exists(man)) return;
        var b = File.ReadAllBytes(man);
        var a = Encoding.ASCII.GetBytes(fromName);
        var t = Encoding.ASCII.GetBytes(target);
        for (int i = 0; i + a.Length <= b.Length; i++)
            if (b.AsSpan(i, a.Length).SequenceEqual(a)) t.CopyTo(b, i);
        File.WriteAllBytes(man, b);
    }

    /// Copies a slot into the first free slot (Slot 1..15). Returns the new slot's name.
    public static string Duplicate(string data, SaveSlot from)
    {
        var dir = SlotsDir(data) ?? throw new IOException("no saves found");
        var target = FreeSlot(dir);
        var dest = Path.Combine(dir, $"{target}~{Fnv64(target)}", "v1");
        CopyTree(from.VersionDir, dest);
        FixManifest(dest, from.Name, target);
        return target;
    }

    /// Writes an edited story save (blobs 0 and 1) into the first free slot, with the source slot's manifest. Returns the slot name.
    public static string WriteNew(string data, SaveSlot from, byte[] b0, byte[] b1)
    {
        var dir = SlotsDir(data) ?? throw new IOException("no saves found");
        var target = FreeSlot(dir);
        var dest = Path.Combine(dir, $"{target}~{Fnv64(target)}", "v1");
        Directory.CreateDirectory(dest);
        File.WriteAllBytes(Path.Combine(dest, "0"), b0);
        File.WriteAllBytes(Path.Combine(dest, "1"), b1);
        var man = Path.Combine(from.VersionDir, "manifest");
        if (File.Exists(man)) { File.Copy(man, Path.Combine(dest, "manifest"), true); FixManifest(dest, from.Name, target); }
        return target;
    }

    // ---------------------------------------------------------------- Mission Replay
    static string M6Local => Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Modesty6");
    const string ReplayMark = "modesty6-replay.txt";

    /// The newest version folder (with blobs 0 and 1) of every SARC container under root.
    static IEnumerable<string> StoryVersions(string root)
    {
        if (root == null || !Directory.Exists(root)) yield break;
        IEnumerable<string> cs;
        try { cs = Directory.EnumerateDirectories(root, "SARC*~*", SearchOption.AllDirectories).ToList(); } catch { yield break; }
        foreach (var c in cs) { var v = LatestVersion(c); if (v != null) yield return v; }
    }

    /// A save made in the Prologue (a new game's first autosave): the base every replay starts from. Copied to
    /// %LOCALAPPDATA%\Modesty6\base the first time it's found, so later changes to the saves can't lose it.
    public static SaveSlot ReplayBase(string data)
    {
        var dir = Path.Combine(M6Local, "base");
        var name = File.Exists(Path.Combine(dir, "name.txt")) ? File.ReadAllText(Path.Combine(dir, "name.txt")).Trim() : "SARC0015";
        if (File.Exists(Path.Combine(dir, "0")) && File.Exists(Path.Combine(dir, "1")))
            return new SaveSlot(name, dir, dir, MissionName(dir), File.GetLastWriteTime(Path.Combine(dir, "0")));
        if (data == null) return null;
        var found = StoryVersions(data).Concat(StoryVersions(BackupRoot(data)))
            .FirstOrDefault(v => MissionName(v).Contains("Prologue", StringComparison.OrdinalIgnoreCase));
        if (found == null) return null;
        Directory.CreateDirectory(dir);
        foreach (var f in new[] { "0", "1", "manifest" })
            if (File.Exists(Path.Combine(found, f))) File.Copy(Path.Combine(found, f), Path.Combine(dir, f), true);
        name = Path.GetFileName(Path.GetDirectoryName(found)!).Split('~')[0];
        File.WriteAllText(Path.Combine(dir, "name.txt"), name);
        return new SaveSlot(name, dir, dir, MissionName(dir), File.GetLastWriteTime(Path.Combine(dir, "0")));
    }

    /// Writes the replay save into the replay slot (the one marked by us, else the first free one) as a new version.
    public static string WriteReplay(string data, SaveSlot from, byte[] b0, byte[] b1)
    {
        var dir = SlotsDir(data) ?? throw new IOException("no saves found");
        var cont = Directory.GetDirectories(dir, "SARC*~*").FirstOrDefault(c => File.Exists(Path.Combine(c, ReplayMark)));
        string target;
        if (cont == null) { target = FreeSlot(dir); cont = Path.Combine(dir, $"{target}~{Fnv64(target)}"); }
        else target = Path.GetFileName(cont).Split('~')[0];
        Directory.CreateDirectory(cont);
        int v = Directory.GetDirectories(cont, "v*").Select(d => int.TryParse(Path.GetFileName(d)[1..], out var x) ? x : 0).DefaultIfEmpty(0).Max() + 1;
        var dest = Path.Combine(cont, "v" + v);
        Directory.CreateDirectory(dest);
        File.WriteAllBytes(Path.Combine(dest, "0"), b0);
        File.WriteAllBytes(Path.Combine(dest, "1"), b1);
        var man = Path.Combine(from.VersionDir, "manifest");
        if (File.Exists(man)) { File.Copy(man, Path.Combine(dest, "manifest"), true); FixManifest(dest, from.Name, target); }
        File.WriteAllText(Path.Combine(cont, ReplayMark), "Modesty 6 Mission Replay slot");
        return target;
    }

    static string ReturnDir => Path.Combine(M6Local, "return");
    public static bool ReturnPending => Directory.Exists(ReturnDir) && Directory.GetDirectories(ReturnDir, "SARC0015~*").Length > 0;

    /// Keeps the autosave (SARC0015) before a replay, since the game autosaves over it while you replay.
    /// Only once: a second replay keeps the copy from before the first.
    public static void KeepAutosave(string data)
    {
        if (ReturnPending) return;
        var dir = SlotsDir(data); if (dir == null) return;
        var auto = Directory.GetDirectories(dir, "SARC0015~*").FirstOrDefault(); if (auto == null) return;
        CopyTree(auto, Path.Combine(ReturnDir, Path.GetFileName(auto)));
    }

    /// Back to my game: puts the kept autosave back.
    public static void RestoreAutosave(string data)
    {
        var dir = SlotsDir(data) ?? throw new IOException("no saves found");
        var kept = Directory.GetDirectories(ReturnDir, "SARC0015~*").FirstOrDefault() ?? throw new IOException("nothing to go back to");
        var live = Path.Combine(dir, Path.GetFileName(kept));
        if (Directory.Exists(live)) Directory.Delete(live, true);
        CopyTree(kept, live);
        Directory.Delete(ReturnDir, true);
    }

    /// Save Garage on this PC (to edit money, cars, outfits...), or null.
    public static string FindSaveGarage()
    {
        var local = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
        var pf = Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles);
        foreach (var root in new[] { Path.Combine(local, "Programs", "SaveGarage"), Path.Combine(local, "Programs", "Save Garage"),
                                     Path.Combine(pf, "SaveGarage"), Path.Combine(pf, "Save Garage"), Path.Combine(local, "SaveGarage", "desktop") })
        {
            try
            {
                if (!Directory.Exists(root)) continue;
                var exe = Directory.GetFiles(root, "*.exe", SearchOption.AllDirectories)
                    .FirstOrDefault(f => Path.GetFileName(f).Contains("garage", StringComparison.OrdinalIgnoreCase) && !Path.GetFileName(f).Contains("unins", StringComparison.OrdinalIgnoreCase));
                if (exe != null) return exe;
            }
            catch { }
        }
        return null;
    }
}
