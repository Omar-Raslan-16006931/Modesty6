using System.IO;
using System.Reflection;
using System.Text.Json;
using Microsoft.Web.WebView2.Core;

namespace Modesty6Manager.Core;

public record StoryMission(string Node, string Title, int Chapter, string State)
{
    public bool Done => State == "done";
    public string Detail => State switch { "done" => "done · go back here", "on offer" => "next up", "cut off" => "not in your story", _ => "skip ahead" };
}
public record StoryList(string Label, List<(int N, string Title)> Chapters, List<StoryMission> Missions);
public record StoryResult(string How, string Label, byte[] B0, byte[] B1);

/// Runs the story engine (engine.html: gta6-save-editor's engine, MIT) in a hidden WebView2. Nothing leaves the PC.
public sealed class StoryEngine
{
    CoreWebView2Controller _ctl;
    CoreWebView2 Web => _ctl.CoreWebView2;
    string _dir;
    TaskCompletionSource<string> _wait;

    public static string Folder => Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Modesty6", "engine");

    public async Task StartAsync(IntPtr hwnd)
    {
        if (_ctl != null) return;
        _dir = Folder;
        Directory.CreateDirectory(_dir);
        using (var s = Assembly.GetExecutingAssembly().GetManifestResourceStream("engine.html")!)
        using (var f = File.Create(Path.Combine(_dir, "engine.html"))) s.CopyTo(f);
        var env = await CoreWebView2Environment.CreateAsync(null, Path.Combine(Path.GetDirectoryName(_dir)!, "webview"));
        _ctl = await env.CreateCoreWebView2ControllerAsync(hwnd);
        _ctl.IsVisible = false;
        Web.Settings.AreDevToolsEnabled = false;
        Web.Settings.AreDefaultContextMenusEnabled = false;
        Web.SetVirtualHostNameToFolderMapping("m6engine.local", _dir, CoreWebView2HostResourceAccessKind.Allow);
        Web.WebMessageReceived += (_, e) =>
        {
            string m; try { m = e.TryGetWebMessageAsString(); } catch { m = e.WebMessageAsJson; }
            _wait?.TrySetResult(m);
        };
        _wait = new TaskCompletionSource<string>();
        Web.Navigate("https://m6engine.local/engine.html");
        await Wait(TimeSpan.FromSeconds(60));
    }

    async Task<string> Wait(TimeSpan t)
    {
        var done = await Task.WhenAny(_wait.Task, Task.Delay(t));
        if (done != _wait.Task) throw new TimeoutException("the story engine didn't answer");
        return _wait.Task.Result;
    }

    async Task<JsonElement> Run(string versionDir, string op, string target)
    {
        File.Copy(Path.Combine(versionDir, "0"), Path.Combine(_dir, "in0"), true);
        File.Copy(Path.Combine(versionDir, "1"), Path.Combine(_dir, "in1"), true);
        _wait = new TaskCompletionSource<string>();
        await Web.ExecuteScriptAsync($"m6run({JsonSerializer.Serialize(op)}, {JsonSerializer.Serialize(target ?? "")})");
        var json = await Wait(TimeSpan.FromMinutes(3));
        var root = JsonDocument.Parse(json).RootElement;
        if (root.TryGetProperty("error", out var err)) throw new InvalidOperationException(err.GetString());
        return root;
    }

    public async Task<StoryList> ListAsync(string versionDir)
    {
        var r = await Run(versionDir, "list", null);
        var ch = r.GetProperty("chapters").EnumerateArray().Select(c => (c.GetProperty("n").GetInt32(), c.GetProperty("title").GetString())).ToList();
        var ms = r.GetProperty("missions").EnumerateArray().Select(m => new StoryMission(m.GetProperty("node").GetString(), m.GetProperty("title").GetString(),
            m.GetProperty("chapter").GetInt32(), m.GetProperty("state").GetString())).ToList();
        return new StoryList(r.GetProperty("label").GetString(), ch, ms);
    }

    /// target: a mission node, "chapter N" or "end"
    public async Task<StoryResult> MakeAsync(string versionDir, string target)
    {
        var r = await Run(versionDir, "make", target);
        return new StoryResult(r.GetProperty("how").GetString(), r.GetProperty("label").GetString(),
            Convert.FromBase64String(r.GetProperty("b0").GetString()), Convert.FromBase64String(r.GetProperty("b1").GetString()));
    }
}
