using System.Diagnostics;
using System.IO;
using System.Reflection;

namespace Modesty6Manager.Core;

/// Self-update from this project's GitHub Releases.
/// Windows lets a running .exe be renamed: it becomes .old, the new one takes its place, the app restarts,
/// and the .old one is deleted on the next start.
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

    public static void CleanupOldExe()
    {
        try
        {
            var old = ExePath + ".old";
            if (File.Exists(old)) File.Delete(old);
        }
        catch { }
    }

    /// The newer release, or null when up to date, offline or not set up.
    public static async Task<Release> CheckAsync()
    {
        if (string.IsNullOrEmpty(Repo) || !Repo.Contains('/')) return null;
        var rel = await GitHub.ReleaseAsync(Repo);
        if (rel == null) return null;
        if (GitHub.ParseTag(rel.Tag) <= Current) return null;
        return rel.Assets.Any(a => a.Name.Equals(AssetName, StringComparison.OrdinalIgnoreCase)) ? rel : null;
    }

    public static async Task ApplyAsync(Release rel, IProgress<double> pct = null)
    {
        var asset = rel.Assets.First(a => a.Name.Equals(AssetName, StringComparison.OrdinalIgnoreCase));
        var exe = ExePath;
        var fresh = exe + ".new";
        var old = exe + ".old";
        await GitHub.DownloadAsync(asset.Url, fresh, pct);
        if (new FileInfo(fresh).Length < 100_000) { File.Delete(fresh); throw new IOException("the download looks broken"); }
        if (File.Exists(old)) File.Delete(old);
        File.Move(exe, old);
        File.Move(fresh, exe);
        Process.Start(new ProcessStartInfo(exe) { UseShellExecute = true });
        System.Windows.Application.Current.Shutdown();
    }
}
