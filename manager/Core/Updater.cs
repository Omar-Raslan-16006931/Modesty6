using System.Diagnostics;
using System.IO;
using System.Reflection;

namespace Modesty6Manager.Core;

/// Self-update from this project's GitHub Releases.
/// Windows lets a running .exe be renamed: it becomes .old, the new one takes its place, the app restarts,
/// and the .old one is deleted on the next start.
public enum UpdateResult { Unknown, Latest, Newer }

public static class Updater
{
    public const string AssetName = "Modesty6Manager.exe";

    public static string Repo =>
        Assembly.GetExecutingAssembly().GetCustomAttributes<AssemblyMetadataAttribute>()
            .FirstOrDefault(a => a.Key == "UpdateRepo")?.Value ?? "";

    public static Version Current
    {
        get
        {
            var v = Assembly.GetExecutingAssembly().GetName().Version ?? new Version(0, 0);
            return new Version(v.Major, v.Minor, Math.Max(v.Build, 0));
        }
    }

    static string ExePath => Environment.ProcessPath!;

    /// The real exe name, even when this copy was renamed to *.old* while it ran.
    static string TargetExe
    {
        get
        {
            var p = ExePath;
            var i = p.IndexOf(".exe.old", StringComparison.OrdinalIgnoreCase);
            return i > 0 ? p[..(i + 4)] : p;
        }
    }

    /// Deletes leftovers from earlier updates; one that is still running stays (no error).
    public static void CleanupOldExe()
    {
        try
        {
            var target = TargetExe;
            foreach (var f in Directory.GetFiles(Path.GetDirectoryName(target)!, Path.GetFileName(target) + ".old*"))
            {
                if (string.Equals(f, ExePath, StringComparison.OrdinalIgnoreCase)) continue;
                try { File.Delete(f); } catch { }
            }
        }
        catch { }
    }

    /// Newer (with the release), Latest, or Unknown when GitHub can't be asked: never "up to date" on a failed check.
    public static async Task<(UpdateResult, Release)> CheckAsync()
    {
        if (string.IsNullOrEmpty(Repo) || !Repo.Contains('/')) return (UpdateResult.Unknown, null);
        var rel = await GitHub.ReleaseAsync(Repo) ?? await GitHub.LatestByPageAsync(Repo, AssetName);
        if (rel == null) return (UpdateResult.Unknown, null);
        if (GitHub.ParseTag(rel.Tag) <= Current) return (UpdateResult.Latest, null);
        // a release whose file isn't uploaded yet isn't one to offer
        return rel.Assets.Any(a => a.Name.Equals(AssetName, StringComparison.OrdinalIgnoreCase)) ? (UpdateResult.Newer, rel) : (UpdateResult.Latest, null);
    }

    public static async Task ApplyAsync(Release rel, IProgress<double> pct = null)
    {
        var asset = rel.Assets.First(a => a.Name.Equals(AssetName, StringComparison.OrdinalIgnoreCase));
        var exe = TargetExe;
        var fresh = exe + ".new";
        await GitHub.DownloadAsync(asset.Url, fresh, pct);
        if (new FileInfo(fresh).Length < 100_000) { File.Delete(fresh); throw new IOException("the download looks broken"); }
        // a running exe can be renamed but not deleted: move it aside under a name nothing else uses
        if (File.Exists(exe)) File.Move(exe, $"{exe}.old-{DateTime.Now:yyyyMMddHHmmss}");
        File.Move(fresh, exe);
        Process.Start(new ProcessStartInfo(exe) { UseShellExecute = true });
        System.Windows.Application.Current.Shutdown();
    }
}
