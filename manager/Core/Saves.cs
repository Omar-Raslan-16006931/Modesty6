using System.IO;

namespace Modesty6Manager.Core;

public record SaveBackup(string Name, string Path, DateTime When, int Files)
{
    public string Label => $"{When:yyyy-MM-dd  HH:mm:ss}   ({Files} files)";
}

/// Backups of the layer's save folders (the same place the mod's Mission Replay backs up to).
public static class Saves
{
    /// The layer's data folder: LARP_DATA_DIR, a data folder beside the layer (portable), else %LOCALAPPDATA%\larp\data.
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
        var local = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "larp", "data");
        return Directory.Exists(local) ? local : null;
    }

    static IEnumerable<string> SaveFolders(string data) =>
        Directory.GetDirectories(data).Where(d =>
        {
            var n = Path.GetFileName(d).ToLowerInvariant();
            return n.Contains("save") || n.Contains("user");
        });

    public static string BackupRoot(string data) => Path.GetFullPath(Path.Combine(data, "..", "Modesty6-save-backups"));

    public static List<SaveBackup> List(string data)
    {
        var root = data == null ? null : BackupRoot(data);
        if (root == null || !Directory.Exists(root)) return new();
        return new DirectoryInfo(root).GetDirectories()
            .Select(d => new SaveBackup(d.Name, d.FullName, d.CreationTime, d.EnumerateFiles("*", SearchOption.AllDirectories).Count()))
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
        foreach (var d in SaveFolders(data)) n += CopyTree(d, Path.Combine(dest, Path.GetFileName(d)));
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
}
