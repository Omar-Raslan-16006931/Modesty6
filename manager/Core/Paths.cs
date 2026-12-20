using System.IO;

namespace Modesty6Manager.Core;

/// Where the layers keep their mods folder.
public record ModsFolder(string Layer, string Path)
{
    public override string ToString() => $"{Layer}  —  {Path}";
}

public static class Paths
{
    static string Local => Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);

    public static string AppData
    {
        get
        {
            var d = System.IO.Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "Modesty6Manager");
            Directory.CreateDirectory(d);
            return d;
        }
    }

    /// Every mods folder found on this PC, most likely first.
    public static List<ModsFolder> FindModsFolders()
    {
        var found = new List<ModsFolder>();
        void Add(string layer, string path)
        {
            if (string.IsNullOrWhiteSpace(path)) return;
            try
            {
                var full = System.IO.Path.GetFullPath(path);
                var parent = Directory.GetParent(full)?.FullName;
                if (!Directory.Exists(full) && (parent == null || !Directory.Exists(parent))) return;
                if (found.Any(f => string.Equals(f.Path, full, StringComparison.OrdinalIgnoreCase))) return;
                found.Add(new ModsFolder(layer, full));
            }
            catch { }
        }
        Add("VODKA", Environment.GetEnvironmentVariable("LARP_MODS_DIR"));
        Add("VODKA", System.IO.Path.Combine(Local, "VODKA", "mods"));
        Add("larp", System.IO.Path.Combine(Local, "larp", "mods"));
        var victoryHome = Environment.GetEnvironmentVariable("VICTORY_HOME");
        if (!string.IsNullOrEmpty(victoryHome)) Add("VIctory", System.IO.Path.Combine(victoryHome, "mods"));
        Add("VIctory", System.IO.Path.Combine(Local, "victory", "mods"));
        var darnerHome = Environment.GetEnvironmentVariable("DARNER_HOME");
        if (!string.IsNullOrEmpty(darnerHome)) Add("darner", System.IO.Path.Combine(darnerHome, "mods"));
        Add("darner", System.IO.Path.Combine(Local, "darner", "mods"));
        return found;
    }

    /// The layer's launcher next to the mods folder (VODKA's launcher, larp.exe...), or null.
    public static string FindLauncher(string modsFolder)
    {
        try
        {
            var dir = Directory.GetParent(modsFolder)?.FullName;
            if (dir == null) return null;
            foreach (var name in new[] { "vodka-launcher.exe", "vodka.exe", "larp.exe", "victory.exe", "darner.exe" })
            {
                var p = System.IO.Path.Combine(dir, name);
                if (File.Exists(p)) return p;
            }
        }
        catch { }
        return null;
    }
}
