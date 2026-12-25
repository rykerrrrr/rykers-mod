// Where the runner on this PC keeps the saves. The usual place is larp\data, but a launcher, Windows' own settings or a folder "data" beside vodka.exe can name another one. Only read, ever.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.RegularExpressions;

static class SavePlaces {
    const string Str = "\"(?:[^\"\\\\]|\\\\.)*\"", Flat = "\\{(?:[^{}\"]|" + Str + ")*\\}";
    static string Text(string f) { try { return File.ReadAllText(f); } catch (IOException) { return ""; } catch (UnauthorizedAccessException) { return ""; } }
    public static SortedDictionary<string, string> Options(Place p, string id = "vodka") {  // what the player set for Vodka (or for Vodka-RDNA, which has its own) in Americas Launcher's launch options
        var d = new SortedDictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        Match v = Regex.Match(Text(Path.Combine(p.Launcher, "launch-options.json")), "\"" + id + "\"\\s*:\\s*(\\{(?:[^{}\"]|" + Str + "|" + Flat + ")*\\})"); if (!v.Success) return d;
        string env = Regex.Match(v.Groups[1].Value, "\"env\"\\s*:\\s*(" + Flat + ")").Groups[1].Value;
        foreach (Match m in Regex.Matches(env, "\"(LARP_[A-Z0-9_]+)\"\\s*:")) d[m.Groups[1].Value] = Work.Json(env, m.Groups[1].Value);
        return d;
    }
    // The picture the player set there: wide screen, resolution, window, HDR, frame rate. Without them Play gave a wide screen black bars left and right. Only these names, and only values Vodka
    // itself offers: whatever else is in that file (tuning, paths, words for the command line) stays out, and what can't be read is left out, so the game starts as it did before
    static readonly string[][] Looks = { new[] { "LARP_ULTRAWIDE", "[01]", "wide screen" }, new[] { "LARP_RESOLUTION", @"\d{3,5}x\d{3,5}", "resolution" }, new[] { "LARP_DISPLAY_MODE", "borderless|windowed", "window" }, new[] { "LARP_HDR", "on|off|[01]", "HDR" }, new[] { "LARP_HDR_PAPER_WHITE", @"\d{2,4}", "HDR brightness of the menus" }, new[] { "LARP_FRAME_RATE", @"\d{2,3}", "frame rate" } };
    public static List<string[]> Picture(Place p) {  // name, value, and the word for the log
        var options = Options(p); string v; return Looks.Where(x => options.TryGetValue(x[0], out v) && Regex.IsMatch(v.Trim(), @"\A(?:" + x[1] + @")\z", RegexOptions.IgnoreCase)).Select(x => new[] { x[0], options[x[0]].Trim(), x[2] }).ToList();
    }
    // Vodka has a launcher of its own as well, and every download of Vodka has it beside vodka.exe. What Americas Launcher starts goes by that one's settings (Find). Its settings lie beside it, or in Windows' Roaming folder. Nothing: this vodka.exe isn't one that it starts
    static string Skuza(Place p, string exe) {
        string dir = exe == null ? "" : Path.GetDirectoryName(exe); if (exe == null || !File.Exists(Path.Combine(dir, "vodka-launcher.exe"))) return null;
        return File.Exists(Path.Combine(dir, "launcher-config.json")) || File.Exists(Path.Combine(dir, "vodka-portable.txt")) ? dir : Rdna.Is(p, dir) ? p.Rdna : p.SkuzaBase;
    }
    static string SkuzaPath(string dir, string name) {
        if (dir == null) return ""; string x = Work.Json(Regex.Match(Text(Path.Combine(dir, "launcher-config.json")), "\"paths\"\\s*:\\s*(\\{(?:[^{}\"]|" + Str + ")*\\})").Groups[1].Value, name); return Change.Folder_(x) ? Change.Full(x) : "";
    }
    static bool Usable(string dir) {
#if TEST
        if (dir.IndexOf(@"\fake\", StringComparison.OrdinalIgnoreCase) < 0) return false;  // a test never looks at this PC's own saves
#endif
        try { for (string d = Files.Real(dir); d != null; d = Path.GetDirectoryName(d)) if (File.Exists(Path.Combine(d, ".larp-root"))) return false; } catch (IOException) { } return true;  // Vodka never uses a folder inside a copy of its source
    }
    // name: "data" or "cache". Every place where the runner could have it, in the order in which it looks. The first is the one it uses
    public static List<string> Find(Place p, string exe, string name) {
        string home = exe == null ? null : Path.GetDirectoryName(exe), amds = Rdna.Folder(p); bool amd = Rdna.Is(p, home), his = amds != null && home != null && Files.SameFolder(amds, home); var other = Options(p, Rdna.Id);  // amd: the one that is used is Vodka-RDNA. his: and Americas Launcher starts it
        var options = Options(p); string n = "LARP_" + name.ToUpperInvariant() + "_DIR", x, usual = amd ? Path.Combine(p.Rdna, name) : Path.Combine(p.Larp, name), beside = exe == null ? "" : Path.Combine(Path.GetDirectoryName(exe), name), own = Skuza(p, exe), skuza = exe != null && (his || Looker.Americas(p, home)) ? null : own, set = SkuzaPath(skuza, name + "Dir"), games = SkuzaPath(skuza, "gameDir"); var l = new List<string>();
        Action<string> add = d => { if (!string.IsNullOrEmpty(d) && Change.Folder_(d) && Usable(d)) l.Add(Change.Full(d)); };
        Action env = () => add(Environment.GetEnvironmentVariable(n)), americas = () => { if (options.TryGetValue(n, out x)) add(x); }, root = () => { string r = Work.Json(p.Settings, "VodkaRoot"); if (Change.Folder_(r)) add(Path.Combine(r, name)); }, near = () => { if (Directory.Exists(beside)) add(beside); }, rdna = () => { if (other.TryGetValue(n, out x)) add(x); add(Path.Combine(p.Rdna, name)); };
        if (his) rdna();  // the launcher tells it both folders outright
        else if (skuza != null) {  // its launcher says it outright, so Windows' own setting counts only as long as it has none
            add(set); if (set == "") { env(); if (name == "data" && games != "" && Directory.Exists(Path.Combine(games, name))) add(Path.Combine(games, name)); near(); add(Path.Combine(skuza, name)); }
        } else { americas(); env(); root(); near(); }
        if (l.Count == 0) l.Add(Change.Full(usual));
        env(); americas(); root(); near(); add(SkuzaPath(own, name + "Dir")); games = SkuzaPath(own, "gameDir"); if (name == "data" && games != "" && Directory.Exists(Path.Combine(games, name))) add(Path.Combine(games, name)); add(Path.Combine(p.SkuzaBase, name)); add(Path.Combine(p.Vodka, name)); rdna(); add(SkuzaPath(p.Rdna, name + "Dir")); if (amds != null && Directory.Exists(Path.Combine(amds, name))) add(Path.Combine(amds, name)); l.Add(Change.Full(usual)); l.Add(Change.Full(Path.Combine(p.Larp, name)));  // where it kept them before, or another launcher does
        return l.Distinct(StringComparer.OrdinalIgnoreCase).ToList();
    }
}
