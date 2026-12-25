// What the owner signed. Every list is {"rykers":"<kind>","text":"<base64>","signature":"<base64>"}, RSA 3072 with SHA-256 over the text itself, and the text begins with
// what it is. Nothing that comes from a download is unpacked, copied or believed before its hash is in such a list.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;

static class Signed {
    public const int Most = 8 << 20;
    static bool Fits(byte[] text, byte[] signature, string key) {
        try {
            using (var rsa = new RSACryptoServiceProvider()) {
                rsa.PersistKeyInCsp = false; rsa.ImportParameters(new RSAParameters { Modulus = Convert.FromBase64String(key), Exponent = new byte[] { 1, 0, 1 } });
                return rsa.KeySize == 3072 && rsa.VerifyData(text, "SHA256", signature);
            }
        } catch (CryptographicException) { return false; } catch (FormatException) { return false; }
    }
    public static string[] Read(byte[] b, string kind, string key) {  // the lines of the text; nothing if it isn't such a list or isn't signed by the owner
        if (b == null || b.Length > Most) return null;
        string s = Encoding.ASCII.GetString(b), a = "{\"rykers\":\"" + kind + "\",\"text\":\"", m = "\",\"signature\":\"";
        int i = s.IndexOf(m, StringComparison.Ordinal);
        if (!s.StartsWith(a, StringComparison.Ordinal) || i < a.Length || !s.TrimEnd().EndsWith("\"}", StringComparison.Ordinal)) return null;
        try {
            byte[] text = Convert.FromBase64String(s.Substring(a.Length, i - a.Length)); string sign = s.Substring(i + m.Length).TrimEnd(); 
            if (!Fits(text, Convert.FromBase64String(sign.Substring(0, sign.Length - 2)), key)) return null;
            string t = new UTF8Encoding(false, true).GetString(text);
            return t.EndsWith("\n") ? t.Substring(0, t.Length - 1).Split('\n') : null;
        } catch (FormatException) { return null; } catch (ArgumentException) { return null; }
    }
    public static byte[] File(string file) { try { return System.IO.File.Exists(file) && new FileInfo(file).Length <= Most ? System.IO.File.ReadAllBytes(file) : null; } catch (IOException) { return null; } catch (UnauthorizedAccessException) { return null; } }
    public static string Value(string[] lines, string name) { return (lines.FirstOrDefault(l => l.StartsWith(name + "=", StringComparison.Ordinal)) ?? "").Substring(Math.Min(name.Length + 1, (lines.FirstOrDefault(l => l.StartsWith(name + "=", StringComparison.Ordinal)) ?? "").Length)); }
    public static IEnumerable<string> Values(string[] lines, string name) { return lines.Where(l => l.StartsWith(name + "=", StringComparison.Ordinal)).Select(l => l.Substring(name.Length + 1)); }
    public static Version Number(string s) { return Regex.IsMatch(s ?? "", @"\A\d{1,4}\.\d{1,4}\.\d{1,4}\z") ? new Version(s) : null; }
    public static Version Installed(string mods) {  // what is in a mods folder; nothing if the mod isn't there, 0.0.0 for one from before it had a number
        if (mods == null || !System.IO.File.Exists(Path.Combine(mods, "Sandbox.asi"))) return null;
        try { return Number(System.IO.File.ReadAllText(Path.Combine(mods, @"Rykers\version.txt")).Trim()) ?? new Version(0, 0, 0); } catch (IOException) { return new Version(0, 0, 0); } catch (UnauthorizedAccessException) { return new Version(0, 0, 0); }
    }
}

// The runner, ViceHook and Kerosene versions this mod was tried with. A later list has a higher number; an older one is never taken again
sealed class Tested {
    public const string Kind = "tested list", First = "rykers-mod-tested 1";
    public int Serial = -1; public List<string> Runners = new List<string>(), Rdna = new List<string>(), Maps = new List<string>(), MapsRdna = new List<string>();  // Rdna: versions of Vodka-RDNA, which counts by itself. Maps: with which of them maps were seen, "*" when the map drawer tries every one
    public Dictionary<string, string> ViceHook = new Dictionary<string, string>(), Kerosene = new Dictionary<string, string>();
    static Tested Read(byte[] b, string key) {
        string[] l = Signed.Read(b, Kind, key); int n;
        if (l == null || l[0] != First || !int.TryParse(Signed.Value(l, "serial"), out n)) return null;
        var t = new Tested { Serial = n, Runners = Signed.Values(l, "runner").ToList(), Rdna = Signed.Values(l, "rdna").ToList(), Maps = Signed.Values(l, "maps").ToList(), MapsRdna = Signed.Values(l, "mapsrdna").ToList() }; if (t.Maps.Count == 0) t.Maps = t.Runners;  // a list from before had no such line
        foreach (string x in Signed.Values(l, "vicehook")) t.ViceHook[x.Split(' ')[0]] = x.Substring(x.IndexOf(' ') + 1);
        foreach (string x in Signed.Values(l, "kerosene")) t.Kerosene[x.Split(' ')[0]] = x.Substring(x.IndexOf(' ') + 1);
        return t;
    }
    public static Tested Newest(Place p) {  // the one in the download, or a later one that came with a look for updates
        Tested a = Read(Signed.File(Path.Combine(p.Pack, @"files\tested.signed")), p.Key), b = Read(Signed.File(Path.Combine(p.Own, "tested.signed")), p.Key);
        return a == null || b != null && b.Serial > a.Serial ? b : a;
    }
    public static void Keep(Place p, byte[] b) {
        Tested t = Read(b, p.Key), have = Newest(p);
        if (t == null || have != null && t.Serial <= have.Serial) return;
        try { Directory.CreateDirectory(p.Own); System.IO.File.WriteAllBytes(Path.Combine(p.Own, "tested.signed"), b); p.Log.More("Got a newer list of tested versions.", new[] { "wrote " + Path.Combine(p.Own, "tested.signed") }); } catch (IOException) { } catch (UnauthorizedAccessException) { }
    }
}

// The unzipped download: what is in it, and whether it is whole
sealed class Pack {
    public const string Kind = "pack list", First = "rykers-mod-pack 1", PutName = "PUT THESE IN YOUR MODS FOLDER", Put = @"files\" + PutName,
        App = "START HERE - Install Rykers Mod";  // the one thing in the unzipped folder that says START HERE. Everything else is in files\, so a new player has nothing to choose
    public const string Later = "Rykers Mod";  // what the app calls that file once the mod is in, because it is also how the game is started (Work.Rename). It goes by these two names and no other
    public const string PutBack = "Put me back in my folder, or make a shortcut to me there.";  // for the app's file, moved out of that folder alone
    public bool Moved;     // Alone, and this very file was in a whole folder on this PC before (Looker.Here)
    public string Called;  // which of the two this folder has now, byte for byte as signed; nothing if neither
    public string Root, Trouble; public bool Alone; public Version Version;  // Alone: the app was started without its download, as from inside the zip
    public Dictionary<string, string> Mod = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);    // name in the mods folder -> hash
    public Dictionary<string, string> Rest = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);   // the other files of the download -> hash
    public HashSet<string> Older = new HashSet<string>();                                                          // hashes of files of ours from before

    public static Pack Open(string root, string key, IEdition edition) {
        var k = new Pack { Root = root }; string file = Path.Combine(root, @"files\pack.signed");
        if (!System.IO.File.Exists(file) && !Directory.Exists(Path.Combine(root, Put))) { k.Alone = true; k.Trouble = "The mod's own files aren't beside this app. Unzip the whole download first (right-click it, Extract All), then double-click " + App + " in the new folder."; return k; }
        string[] l = Signed.Read(Signed.File(file), Kind, key);
        if (l == null || l[0] != First || Signed.Number(Signed.Value(l, "version")) == null) { k.Trouble = "This download isn't whole, or it isn't from the maker of Rykers Mod. Get it again from the page where you got it."; return k; }
        if (Signed.Value(l, "edition") != edition.Name) { k.Trouble = "This download belongs to another edition of the app. Get it again from the page where you got it."; return k; }
        k.Version = Signed.Number(Signed.Value(l, "version"));
        foreach (string x in Signed.Values(l, "older")) k.Older.Add(x);
        foreach (string x in Signed.Values(l, "file")) {
            Match m = Regex.Match(x, @"\A([0-9A-F]{64}) (.+)\z");
            if (!m.Success || !Files.SafeName(m.Groups[2].Value)) { k.Trouble = "There is a name in this download that I don't trust. Get it again from the page where you got it."; return k; }
            string rel = m.Groups[2].Value;
            if (!rel.StartsWith(Put + "\\", StringComparison.OrdinalIgnoreCase)) { k.Rest[rel] = m.Groups[1].Value; continue; }
            rel = rel.Substring(Put.Length + 1);
            if (!edition.MayCarry(rel)) { k.Trouble = "This download holds a file that has no place in it (" + rel + "), so I don't use it. Please tell us: Report a bug."; return k; }
            k.Mod[rel] = m.Groups[1].Value;
        }
        if (!k.Mod.ContainsKey("Sandbox.asi") || !k.Mod.ContainsKey(@"Rykers\version.txt")) k.Trouble = "This download isn't whole. Get it again from the page where you got it.";
        return k;
    }
    public string At(string rel) { return Path.Combine(Root, Put, rel); }
    // The app's names under which this folder holds the very file the maker signed. The signed list always calls it START HERE
    public List<string> Apps() { string h; return new[] { Later, App }.Where(n => Rest.TryGetValue(App + ".exe", out h) && Files.TryHash(Path.Combine(Root, n + ".exe")) == h).ToList(); }
    public static bool IsApp(string rel) { return rel.Equals(App + ".exe", StringComparison.OrdinalIgnoreCase); }
    public string Found(string rel) { return Path.Combine(Root, IsApp(rel) && !System.IO.File.Exists(Path.Combine(Root, rel)) ? Later + ".exe" : rel); }  // where a file of the list is; its hash is still to be looked at
    public Pack Check(bool all) {  // reads every file. `all`: also those that don't go into the mods folder
        Called = Apps().FirstOrDefault(); if (Trouble != null) return this;
        int bad = Mod.Count(f => Files.TryHash(At(f.Key)) != f.Value) + (all ? Rest.Count(f => Files.TryHash(Found(f.Key)) != f.Value) : 0);
        if (bad > 0 && Mod.Keys.Any(f => At(f).Length > 259 && !System.IO.File.Exists(At(f)))) Trouble = "The folder of this download has a name that is too long for Windows. Move the unzipped folder to a short place, such as C:\\Rykers Mod, and start the app there.";
        else if (bad > 0) Trouble = (bad == 1 ? "One file of this download is missing or damaged." : bad + " files of this download are missing or damaged.") + " Unzip the download again, or get it again from the page where you got it.";
        else if (Signed.Number(System.IO.File.ReadAllText(At(@"Rykers\version.txt")).Trim()) != Version) Trouble = "This download isn't sure which version it is. Please tell us: Report a bug.";
        return this;
    }
}
