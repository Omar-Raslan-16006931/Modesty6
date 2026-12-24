using System.IO;
using System.Net.Http;
using System.Net.Http.Headers;
using System.Text.Json;

namespace Modesty6Manager.Core;

public record ReleaseAsset(string Name, string Url, long Size);
public record Release(string Tag, string Name, List<ReleaseAsset> Assets, string PageUrl);

/// Minimal GitHub Releases client (public repos, no token).
public static class GitHub
{
    static readonly HttpClient Http = CreateClient();

    static HttpClient CreateClient()
    {
        var c = new HttpClient { Timeout = TimeSpan.FromMinutes(5) };
        c.DefaultRequestHeaders.UserAgent.Add(new ProductInfoHeaderValue("Modesty6Manager", "1.0"));
        c.DefaultRequestHeaders.Accept.Add(new MediaTypeWithQualityHeaderValue("application/vnd.github+json"));
        return c;
    }

    static Release Parse(JsonElement root)
    {
        var assets = new List<ReleaseAsset>();
        foreach (var a in root.GetProperty("assets").EnumerateArray())
            assets.Add(new ReleaseAsset(a.GetProperty("name").GetString(), a.GetProperty("browser_download_url").GetString(),
                                        a.TryGetProperty("size", out var s) ? s.GetInt64() : 0));
        return new Release(root.GetProperty("tag_name").GetString(),
                           root.TryGetProperty("name", out var n) ? n.GetString() : "",
                           assets,
                           root.TryGetProperty("html_url", out var h) ? h.GetString() : "");
    }

    /// The latest release, or the one with that tag; null when offline or not found.
    public static async Task<Release> ReleaseAsync(string repo, string tag = null)
    {
        try
        {
            var url = tag == null ? $"https://api.github.com/repos/{repo}/releases/latest"
                                  : $"https://api.github.com/repos/{repo}/releases/tags/{tag}";
            var json = await Http.GetStringAsync(url);
            using var doc = JsonDocument.Parse(json);
            return Parse(doc.RootElement);
        }
        catch
        {
            return null;
        }
    }

    /// The latest release without the API (it allows 60 questions an hour per address): the page's own redirect names the tag.
    public static async Task<Release> LatestByPageAsync(string repo, string asset)
    {
        try
        {
            using var resp = await Http.GetAsync($"https://github.com/{repo}/releases/latest", HttpCompletionOption.ResponseHeadersRead);
            var url = resp.RequestMessage?.RequestUri?.AbsoluteUri ?? "";
            var at = url.IndexOf("/releases/tag/", StringComparison.Ordinal);
            if (!resp.IsSuccessStatusCode || at < 0) return null;
            var tag = Uri.UnescapeDataString(url[(at + 14)..]);
            return new Release(tag, tag, new List<ReleaseAsset> { new(asset, $"https://github.com/{repo}/releases/download/{tag}/{asset}", 0) }, url);
        }
        catch { return null; }
    }

    /// Downloads a file; reports 0..1 progress when the server sends a size.
    public static async Task DownloadAsync(string url, string path, IProgress<double> progress = null)
    {
        using var resp = await Http.GetAsync(url, HttpCompletionOption.ResponseHeadersRead);
        resp.EnsureSuccessStatusCode();
        long total = resp.Content.Headers.ContentLength ?? -1;
        await using var src = await resp.Content.ReadAsStreamAsync();
        await using var fs = File.Create(path);
        var buf = new byte[81920];
        long done = 0;
        int n;
        while ((n = await src.ReadAsync(buf)) > 0)
        {
            await fs.WriteAsync(buf.AsMemory(0, n));
            done += n;
            if (total > 0) progress?.Report((double)done / total);
        }
        progress?.Report(1);
    }

    /// "v1.2.3" -> 1.2.3
    public static Version ParseTag(string tag)
    {
        var t = (tag ?? "").Trim().TrimStart('v', 'V');
        var dash = t.IndexOf('-');
        if (dash > 0) t = t[..dash];
        return Version.TryParse(t, out var v) ? v : new Version(0, 0);
    }
}
