using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Text.RegularExpressions;

namespace Modesty6Manager.Core;

public record ModFile(string Name, string FullPath, bool Enabled, string Kind)
{
    public string Status => Enabled ? "On" : "Off";
}

/// Puts Modesty 6 (baked into this exe) and ViceHook into a mods folder, and reads what's there.
public static class Installer
{
    public const string ViceHookRepo = "0x000NULL/vicehook";
    /// The ViceHook its author tested on VODKA with every check passing (0.26.0 crashed at start under VODKA 0.8.1).
    public const string RecommendedViceHook = "v0.20.0";

    static readonly string[] DataFiles = { "peds.txt", "vehicles.txt", "locations.txt", "objects.txt" };

    /// True only when the game really has the mod files open (a launcher or a leftover process doesn't count).
    public static bool FilesInUse(string mods)
    {
        if (string.IsNullOrEmpty(mods)) return false;
        foreach (var name in new[] { "Modesty6.asi", "ViceHook.dll", "vicerpf_mods.dll" })
        {
            var f = Path.Combine(mods, name);
            if (!File.Exists(f)) continue;
            try { using var s = new FileStream(f, FileMode.Open, FileAccess.ReadWrite, FileShare.None); }
            catch (IOException) { return true; }
            catch (UnauthorizedAccessException) { }
        }
        return false;
    }
    /// The game itself is running (for soft warnings only).
    public static bool GameRunning() =>
        Process.GetProcesses().Any(p =>
        {
            try { return p.ProcessName.StartsWith("game_scarlett", StringComparison.OrdinalIgnoreCase); }
            catch { return false; }
        });

    static Stream Embedded(string name) => Assembly.GetExecutingAssembly().GetManifestResourceStream(name);

    // ---- Modesty 6 ----
    public static string ModVersionInstalled(string mods)
    {
        var asi = Path.Combine(mods, "Modesty6.asi");
        if (!File.Exists(asi)) return null;
        // The mod says which version it is itself, so one copied in by hand is read right too. Before 6.17 there's only version.txt.
        try
        {
            var data = File.ReadAllBytes(asi);
            var at = data.AsSpan().IndexOf("M6_VERSION_TAG="u8);
            if (at >= 0)
            {
                var from = at + 15;
                var n = data.AsSpan(from, Math.Min(24, data.Length - from)).IndexOf((byte)';');
                if (n > 0) return System.Text.Encoding.ASCII.GetString(data, from, n);
            }
        }
        catch { }
        var v = Path.Combine(mods, "Modesty6", "version.txt");
        return File.Exists(v) ? File.ReadAllText(v).Trim() : "unknown";
    }
    public static string ModVersionBundled => Updater.Current.ToString(3);

    public static void InstallMod(string mods)
    {
        Directory.CreateDirectory(mods);
        var data = Path.Combine(mods, "Modesty6");
        Directory.CreateDirectory(data);
        using (var src = Embedded("Modesty6.asi"))
        {
            if (src == null) throw new IOException("this Manager has no Modesty6.asi inside (broken build)");
            var target = Path.Combine(mods, "Modesty6.asi");
            var tmp = target + ".new";
            using (var fs = File.Create(tmp)) src.CopyTo(fs);
            if (File.Exists(target)) File.Delete(target);  // fails while the game has it open
            File.Move(tmp, target);
        }
        foreach (var f in DataFiles)
        {
            using var src = Embedded(f);
            if (src == null) continue;
            using var fs = File.Create(Path.Combine(data, f));
            src.CopyTo(fs);
        }
        File.WriteAllText(Path.Combine(data, "version.txt"), ModVersionBundled);
        var ini = Path.Combine(mods, "Modesty6.ini");
        if (!File.Exists(ini))
        {
            var i = new Ini(ini);
            i.Set("modesty.on", true);
            i.Set("modesty.auto", true);
            i.Set("modesty.player", true);
            i.Save();
        }
    }

    public static void UninstallMod(string mods, bool settingsToo)
    {
        var asi = Path.Combine(mods, "Modesty6.asi");
        if (File.Exists(asi)) File.Delete(asi);
        var off = Path.Combine(mods, "_disabled", "Modesty6.asi");
        if (File.Exists(off)) File.Delete(off);
        var data = Path.Combine(mods, "Modesty6");
        if (Directory.Exists(data)) Directory.Delete(data, true);
        if (settingsToo)
            foreach (var f in new[] { "Modesty6.ini", "Modesty6.log" })
                if (File.Exists(Path.Combine(mods, f))) File.Delete(Path.Combine(mods, f));
    }

    // ---- ViceHook ----
    public static string ViceHookVersion(string mods)
    {
        var dll = Path.Combine(mods, "ViceHook.dll");
        if (!File.Exists(dll)) return null;
        try
        {
            var fv = FileVersionInfo.GetVersionInfo(dll);
            if (!string.IsNullOrWhiteSpace(fv.ProductVersion)) return fv.ProductVersion.Split('+')[0].Trim();
            if (!string.IsNullOrWhiteSpace(fv.FileVersion)) return fv.FileVersion.Trim();
        }
        catch { }
        try
        {
            var log = Path.Combine(mods, "ViceHook.log");
            if (File.Exists(log))
            {
                var m = Regex.Match(File.ReadLines(log).FirstOrDefault() ?? "", @"ViceHook (\d+\.\d+\.\d+)");
                if (m.Success) return m.Groups[1].Value;
            }
        }
        catch { }
        return "installed";
    }

    /// ViceHook 0.20.0 (MIT, Ethan Aldrich, github.com/0x000NULL/vicehook) ships inside this exe, so no download is needed.
    public const string BundledViceHook = "0.20.0";
    const string BundledViceHookSha = "f16a03e7bd13735acb4af59456485b8a8000900180034a5053b4ad982c46e681";

    /// Old (before 0.10, e.g. 0.3.2 from other mods) or known-bad on VODKA 0.8.1 (0.26.x crashes at start).
    public static bool ViceHookNeedsReplacing(string version)
    {
        if (version == null) return true;
        if (!Version.TryParse(version.Split(' ')[0], out var v)) return false;  // unknown build: leave it
        return v < new Version(0, 10) || (v.Major == 0 && v.Minor == 26);
    }

    /// Puts the bundled ViceHook.dll in (the old one goes to mods\_backup). Works even while a launcher holds the old file:
    /// a loaded DLL can't be overwritten but can be renamed.
    public static string InstallBundledViceHook(string mods)
    {
        Directory.CreateDirectory(mods);
        byte[] dll;
        using (var s = Assembly.GetExecutingAssembly().GetManifestResourceStream("ViceHook.dll")!)
        using (var m = new MemoryStream()) { s.CopyTo(m); dll = m.ToArray(); }
        if (Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(dll)).ToLowerInvariant() != BundledViceHookSha)
            throw new IOException("the ViceHook inside the Manager is damaged; download the Manager again");
        var target = Path.Combine(mods, "ViceHook.dll");
        if (File.Exists(target))
        {
            var backup = Path.Combine(mods, "_backup");
            Directory.CreateDirectory(backup);
            var old = $"ViceHook-{(ViceHookVersion(mods) ?? "old").Replace(' ', '_')}-{DateTime.Now:yyyyMMdd-HHmmss}.dll";
            File.Move(target, Path.Combine(backup, old));
        }
        File.WriteAllBytes(target, dll);
        return BundledViceHook;
    }

    /// Mission skip and replay need ViceHook 0.10 or newer.
    public static bool ViceHookHasMissions(string version) =>
        version != null && Version.TryParse(version.Split(' ')[0], out var v) && v >= new Version(0, 10);

    /// Downloads ViceHook (the recommended release, or the latest) from its official GitHub and puts ViceHook.dll in.
    /// The old one is kept in mods\_backup.
    public static async Task<string> InstallViceHookAsync(string mods, bool latest, IProgress<double> pct)
    {
        var rel = await GitHub.ReleaseAsync(ViceHookRepo, latest ? null : RecommendedViceHook)
                  ?? throw new IOException("couldn't reach ViceHook's GitHub releases");
        var asset = rel.Assets.FirstOrDefault(a => a.Name.EndsWith("windows-x64.zip", StringComparison.OrdinalIgnoreCase))
                    ?? rel.Assets.FirstOrDefault(a => a.Name.EndsWith(".zip", StringComparison.OrdinalIgnoreCase) && !a.Name.Contains("loader", StringComparison.OrdinalIgnoreCase))
                    ?? throw new IOException($"ViceHook {rel.Tag} has no Windows zip");
        var zip = Path.Combine(Path.GetTempPath(), asset.Name);
        await GitHub.DownloadAsync(asset.Url, zip, pct);
        using (var z = ZipFile.OpenRead(zip))
        {
            var entry = z.Entries.FirstOrDefault(e => e.FullName.Replace('\\', '/').EndsWith("bin/ViceHook.dll", StringComparison.OrdinalIgnoreCase))
                        ?? z.Entries.FirstOrDefault(e => e.Name.Equals("ViceHook.dll", StringComparison.OrdinalIgnoreCase))
                        ?? throw new IOException("the ViceHook zip has no ViceHook.dll");
            var target = Path.Combine(mods, "ViceHook.dll");
            if (File.Exists(target))
            {
                var backup = Path.Combine(mods, "_backup");
                Directory.CreateDirectory(backup);
                File.Copy(target, Path.Combine(backup, $"ViceHook-{(ViceHookVersion(mods) ?? "old").Replace(' ', '_')}-{DateTime.Now:yyyyMMdd-HHmmss}.dll"), true);
            }
            entry.ExtractToFile(target + ".new", true);
            if (File.Exists(target)) File.Delete(target);
            File.Move(target + ".new", target);
        }
        try { File.Delete(zip); } catch { }
        return rel.Tag;
    }

    /// Puts the newest ViceHook from mods\_backup back.
    public static string RestoreViceHook(string mods)
    {
        var backup = Path.Combine(mods, "_backup");
        if (!Directory.Exists(backup)) return null;
        var last = new DirectoryInfo(backup).GetFiles("ViceHook-*.dll").OrderByDescending(f => f.LastWriteTime).FirstOrDefault();
        if (last == null) return null;
        File.Copy(last.FullName, Path.Combine(mods, "ViceHook.dll"), true);
        return last.Name;
    }

    // ---- other mods in the folder ----
    public static List<ModFile> ListMods(string mods)
    {
        var list = new List<ModFile>();
        void Scan(string dir, bool on)
        {
            if (!Directory.Exists(dir)) return;
            foreach (var f in Directory.GetFiles(dir))
            {
                var ext = Path.GetExtension(f).ToLowerInvariant();
                if (ext != ".asi" && ext != ".dll" && ext != ".lua") continue;
                var name = Path.GetFileName(f);
                var kind = name.Equals("ViceHook.dll", StringComparison.OrdinalIgnoreCase) ? "Script hook"
                         : name.Equals("vicerpf_mods.dll", StringComparison.OrdinalIgnoreCase) ? "File mod loader"
                         : name.Equals("Modesty6.asi", StringComparison.OrdinalIgnoreCase) ? "Modesty 6"
                         : ext == ".asi" ? "Plugin" : ext == ".lua" ? "Lua mod" : "Library";
                list.Add(new ModFile(name, f, on, kind));
            }
        }
        Scan(mods, true);
        Scan(Path.Combine(mods, "_disabled"), false);
        return list.OrderBy(m => m.Kind == "Modesty 6" ? 0 : m.Kind == "Script hook" ? 1 : 2).ThenBy(m => m.Name).ToList();
    }

    public static void Toggle(string mods, ModFile m)
    {
        var dest = m.Enabled ? Path.Combine(mods, "_disabled", m.Name) : Path.Combine(mods, m.Name);
        Directory.CreateDirectory(Path.GetDirectoryName(dest));
        if (File.Exists(dest)) File.Delete(dest);
        File.Move(m.FullPath, dest);
    }

    public static bool ModLoaderPresent(string mods) => File.Exists(Path.Combine(mods, "vicerpf_mods.dll"));
}
