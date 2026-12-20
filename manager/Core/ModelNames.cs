using System.IO;
using System.Reflection;
using System.Text;

namespace Modesty6Manager.Core;

/// Turns the model keys Modesty6.ini stores (outfit.<16 hex>) back into NPC type names.
/// A GTA VI model key is the low 64 bits of MurmurHash3 x64 128 (seed 0) of the lowercase name.
public static class ModelNames
{
    static Dictionary<ulong, string> _names;

    public static string Name(ulong key)
    {
        _names ??= Load();
        return _names.TryGetValue(key, out var n) ? n : key.ToString("X16");
    }

    static Dictionary<ulong, string> Load()
    {
        var d = new Dictionary<ulong, string>();
        try
        {
            using var s = Assembly.GetExecutingAssembly().GetManifestResourceStream("peds.txt");
            if (s == null) return d;
            using var r = new StreamReader(s);
            string line;
            while ((line = r.ReadLine()) != null)
            {
                var t = line.Trim();
                if (t.Length == 0 || t[0] == '#') continue;
                var p = t.Split('|');
                if (p.Length < 2) continue;
                var name = p[1].Trim().ToLowerInvariant();
                d[Key(name)] = name;
            }
        }
        catch { }
        return d;
    }

    public static ulong Key(string name) => Murmur3x64Low(Encoding.ASCII.GetBytes(name.ToLowerInvariant()));

    static ulong Rotl(ulong x, int r) => (x << r) | (x >> (64 - r));
    static ulong Fmix(ulong k)
    {
        k ^= k >> 33; k *= 0xff51afd7ed558ccdUL; k ^= k >> 33; k *= 0xc4ceb9fe1a85ec53UL; k ^= k >> 33;
        return k;
    }

    static ulong Murmur3x64Low(byte[] data)
    {
        const ulong c1 = 0x87c37b91114253d5UL, c2 = 0x4cf5ad432745937fUL;
        ulong h1 = 0, h2 = 0;
        int len = data.Length, nblocks = len / 16;
        for (int i = 0; i < nblocks; i++)
        {
            ulong k1 = BitConverter.ToUInt64(data, i * 16), k2 = BitConverter.ToUInt64(data, i * 16 + 8);
            k1 *= c1; k1 = Rotl(k1, 31); k1 *= c2; h1 ^= k1;
            h1 = Rotl(h1, 27); h1 += h2; h1 = h1 * 5 + 0x52dce729;
            k2 *= c2; k2 = Rotl(k2, 33); k2 *= c1; h2 ^= k2;
            h2 = Rotl(h2, 31); h2 += h1; h2 = h2 * 5 + 0x38495ab5;
        }
        ulong t1 = 0, t2 = 0;
        int tail = nblocks * 16, rem = len & 15;
        for (int i = rem - 1; i >= 8; i--) t2 ^= (ulong)data[tail + i] << ((i - 8) * 8);
        if (rem > 8) { t2 *= c2; t2 = Rotl(t2, 33); t2 *= c1; h2 ^= t2; }
        for (int i = Math.Min(rem, 8) - 1; i >= 0; i--) t1 ^= (ulong)data[tail + i] << (i * 8);
        if (rem > 0) { t1 *= c1; t1 = Rotl(t1, 31); t1 *= c2; h1 ^= t1; }
        h1 ^= (ulong)len; h2 ^= (ulong)len;
        h1 += h2; h2 += h1;
        h1 = Fmix(h1); h2 = Fmix(h2);
        h1 += h2;
        return h1;
    }
}
