using System.IO;
using System.Text;

namespace Modesty6Manager.Core;

/// Modesty6.ini: "key=value" lines under [Modesty6], the format the mod reads and writes. Unknown lines are kept.
public class Ini
{
    readonly string _path;
    readonly List<string> _lines = new();

    public Ini(string path)
    {
        _path = path;
        if (File.Exists(path)) _lines.AddRange(File.ReadAllLines(path));
        if (!_lines.Any(l => l.Trim().StartsWith("["))) _lines.Insert(0, "[Modesty6]");
    }

    int Find(string key) =>
        _lines.FindIndex(l =>
        {
            var t = l.Trim();
            var eq = t.IndexOf('=');
            return eq > 0 && !t.StartsWith("#") && !t.StartsWith(";") && t[..eq].Trim().Equals(key, StringComparison.OrdinalIgnoreCase);
        });

    public string Get(string key, string def = null)
    {
        var i = Find(key);
        if (i < 0) return def;
        var t = _lines[i];
        return t[(t.IndexOf('=') + 1)..].Trim();
    }

    public bool GetBool(string key, bool def) => Get(key) is { } v ? v != "0" && !v.Equals("false", StringComparison.OrdinalIgnoreCase) : def;
    public int GetInt(string key, int def) => int.TryParse(Get(key), out var v) ? v : def;

    public void Set(string key, string value)
    {
        var i = Find(key);
        if (i >= 0) _lines[i] = $"{key}={value}";
        else _lines.Add($"{key}={value}");
    }
    public void Set(string key, bool value) => Set(key, value ? "1" : "0");
    public void Set(string key, int value) => Set(key, value.ToString());

    public void Remove(string key)
    {
        var i = Find(key);
        if (i >= 0) _lines.RemoveAt(i);
    }

    /// Every key starting with a prefix (e.g. "outfit.") with its value.
    public List<KeyValuePair<string, string>> WithPrefix(string prefix)
    {
        var list = new List<KeyValuePair<string, string>>();
        foreach (var l in _lines)
        {
            var t = l.Trim();
            var eq = t.IndexOf('=');
            if (eq <= 0) continue;
            var k = t[..eq].Trim();
            if (k.StartsWith(prefix, StringComparison.OrdinalIgnoreCase)) list.Add(new(k, t[(eq + 1)..].Trim()));
        }
        return list;
    }

    public void Save()
    {
        if (!_lines.Any(l => l.StartsWith("#"))) _lines.Insert(0, "# Modesty 6 settings (the in-game menu and the Manager both write this file)");
        File.WriteAllLines(_path, _lines, new UTF8Encoding(false));
    }
}
