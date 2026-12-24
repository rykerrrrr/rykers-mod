// How things are, in plain words, and the one next step. Only looks: nothing is changed here.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;

enum Step { Install, Update, Fix, Play }
enum Mark { Yes, Care, No, Info }  // Info: nothing wrong, just not yet
sealed class Row { public const string Runner = "Vodka (starts your game)", Loader = "Mod loader (ViceHook and Kerosene)"; public Mark Mark; public string Name, Text, Button; }     // Button: "launcher", "folder" or nothing
// Mine: Fix can put it right. Else Text says what to press
sealed class Problem { public string Id, Text; public bool Mine; public string Button; }

sealed class Status {
    public Step Next; public string Head = "", Sub = "", Word = ""; public bool GameRuns, Building, Busy, Stuck, Tried, CanPlay, NotTested, Cut, CanGoBack, Offline; public DateTime? Loading;  // Loading: the game runs but has no window yet, and since when
    public string Mods; public bool ModsReady; public Version Have; public Pack Pack; public Offer Offer; public DateTime? SavesAt;
    public string RunnerVersion = "", HookText = "", MenuText = "", TryKey = ""; public List<string> New = new List<string>();  // New: what wasn't tested
    public List<Row> Rows = new List<Row>(); public List<Problem> Problems = new List<Problem>();
    // for Fix
    public List<string> Broken = new List<string>(), Doubles = new List<string>(), Marked = new List<string>(), Strange = new List<string>(); public List<Stray> Strays = new List<Stray>();
    public string NoMaps { get { return New.Any(x => x.StartsWith("Vodka") || x.EndsWith("Vodka")) ? " Maps don't work with it yet." : ""; } }  // the map drawer knows only the versions that were tested, and draws nothing with another
    public bool Has(string id) { return Problems.Any(x => x.Id == id); }
}
sealed class Stray { public string Folder; public List<string> Files = new List<string>(); public bool Loads; }  // a second copy of the mod: where, and which files of it are ours

sealed class Looker {
    readonly Place p; readonly IEdition edition; readonly Memory memory;
    public Looker(Place place, IEdition ed, Memory m) { p = place; edition = ed; memory = m; p.Exe = () => { bool moved; return RunnerExe(FindMods(out moved)); }; }

#if TEST
    internal bool PlacesHave(string d) { return p.DataPlaces().Any(x => Files.SameFolder(x, d)); }
#endif
    public bool GameRuns() { return p.Game.Any(n => { Process[] l = Process.GetProcessesByName(n); foreach (Process x in l) x.Dispose(); return l.Length > 0; }); }
    // The runner is a program without a window at first, for a minute and more. Null: it has one, or no game runs. A console window doesn't count: it is there from the start
    public DateTime? Loading() {
        DateTime? since = null; var ids = new HashSet<int>();
        foreach (string n in p.Game) foreach (Process x in Process.GetProcessesByName(n)) using (x) try { ids.Add(x.Id); DateTime t = x.StartTime; if (since == null || t < since) since = t; } catch (InvalidOperationException) { } catch (System.ComponentModel.Win32Exception) { }
        return since != null && !Native.HasWindow(ids) ? since : null;
    }
    // The launcher builds the runner with cargo, which holds a lock on these files as long as it works. Trying the lock for a moment changes nothing
    public bool Building() {
        foreach (string n in new[] { ".cargo-lock", ".cargo-build-lock", ".cargo-artifact-lock" }) {
            string f = Path.Combine(p.Release, n);
            if (!File.Exists(f)) continue;
            try { using (var s = new FileStream(f, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete)) { s.Lock(0, 1); s.Unlock(0, 1); } } catch (IOException) { return true; } catch (UnauthorizedAccessException) { }
        }
        return false;
    }

    // ---- Where the mod belongs ----
    static bool HasRunner(string dir) { return dir != null && (File.Exists(Path.Combine(dir, "vodka.exe")) || File.Exists(Path.Combine(dir, "larp.exe"))); }
    public static string FromPick(string given) {  // what the user pointed at: a mods folder, the folder of vodka.exe, or vodka.exe itself
        if (File.Exists(given)) {
            if (!HasRunner(Path.GetDirectoryName(given))) throw new Stop(5, "That is not vodka.exe. Nothing was changed. Pick vodka.exe itself, not a shortcut to it.");
            return Path.Combine(Path.GetDirectoryName(given), "mods");
        }
        if (HasRunner(given)) return Path.Combine(given, "mods");
        if (Path.GetFileName(given.TrimEnd('\\')).Equals("mods", StringComparison.OrdinalIgnoreCase)) return Change.Full(given);
        if (Directory.Exists(Path.Combine(given, "mods"))) return Change.Full(Path.Combine(given, "mods"));
        throw new Stop(5, "I see no mods folder and no vodka.exe there. Nothing was changed. Pick the folder that vodka.exe is in.");
    }
    bool Read(string mods) { return Same(mods, p.LarpMods) ? Directory.Exists(p.Larp) : HasRunner(Path.GetDirectoryName(mods)); }  // does a runner look there?
    static bool Same(string a, string b) { return Files.SameFolder(a, b); }  // two names can be one folder
    public string FindMods(out bool moved) {  // nothing: the user has to point at it
        moved = false; string mine = memory["mods"];
        if (mine != "") { if (Read(mine) || Directory.Exists(mine)) return Change.Full(mine); moved = true; }
        var maybe = new List<string>();
        // Without Americas Launcher the runner looks for mods beside itself, so its own folder alone says nothing yet
        if (Directory.Exists(p.Larp) && (Directory.Exists(p.Launcher) || Directory.Exists(p.LarpMods))) maybe.Add(p.LarpMods);
        foreach (Change c in Change.All(p)) if (c.What != Change.Renewing && c.What != Change.Second && c.Mods != "" && Path.IsPathRooted(c.Mods)) { if (Read(c.Mods)) maybe.Add(c.Mods); else if (c.State == "in" && !Directory.Exists(c.Mods) && Path.GetFileName(c.Mods).Equals("mods", StringComparison.OrdinalIgnoreCase)) moved = true; }
        string here = maybe.FirstOrDefault(m => File.Exists(Path.Combine(m, "Sandbox.asi"))) ?? maybe.FirstOrDefault();
        if (here != null) moved = false;
        return here == null ? null : Change.Full(here);
    }

    // ---- The runner ----
    public string RunnerExe(string mods) {
        string[] dirs = { mods == null || Same(mods, p.LarpMods) ? null : Path.GetDirectoryName(mods), p.Release };
        return dirs.Where(HasRunner).Select(d => Path.Combine(d, File.Exists(Path.Combine(d, "vodka.exe")) ? "vodka.exe" : "larp.exe")).FirstOrDefault();
    }
    string RunnerVersion(string exe) {  // the program itself doesn't say. Its own launcher beside it does, and so do the sources Americas Launcher builds it from
        if (exe == null) return "";
        string own = Path.Combine(Path.GetDirectoryName(exe), "vodka-launcher.exe");
        try { if (File.Exists(own)) { FileVersionInfo v = FileVersionInfo.GetVersionInfo(own); if (v.FileMajorPart + v.FileMinorPart + v.FileBuildPart > 0) return v.FileMajorPart + "." + v.FileMinorPart + "." + v.FileBuildPart; } } catch (IOException) { }
        if (!exe.StartsWith(p.Release, StringComparison.OrdinalIgnoreCase)) return "";
        try { Match m = Regex.Match(File.ReadAllText(Path.Combine(p.Source, @"launcher\src-tauri\tauri.conf.json")), "\"version\"\\s*:\\s*\"([\\w.+-]{1,30})\""); if (m.Success) return m.Groups[1].Value; } catch (IOException) { } catch (UnauthorizedAccessException) { }
        return "";
    }

    // ---- Our files in places where they don't belong ----
    static bool IsCode(string f) { string e = Path.GetExtension(f).ToLowerInvariant(); return e == ".asi" || e == ".dll"; }
    static bool SaysRykers(string file) {  // Sandbox.asi and RykersOutfits.asi carry our name inside
        try { if (new FileInfo(file).Length > 64 << 20) return false; return Encoding.GetEncoding(28591).GetString(File.ReadAllBytes(file)).IndexOf("Rykers", StringComparison.Ordinal) >= 0; } catch (IOException) { return false; } catch (UnauthorizedAccessException) { return false; }
    }
    HashSet<string> Known(Pack k) {  // hashes of everything of ours: in this download, in earlier ones, and what was put in on this PC
        var h = new HashSet<string>(k.Mod.Where(f => edition.MayCarry(f.Key)).Select(f => f.Value).Concat(k.Older)); h.Remove(Files.Empty);
        foreach (Change c in Change.All(p)) if (c.What != Change.PutBack && c.What != Change.Renewing) foreach (Change.Line l in c.Lines) if (l.Now != Files.None && l.Now != Files.Empty && edition.MayCarry(l.Rel)) h.Add(l.Now);
        try { if (File.Exists(OursAt)) foreach (string l in File.ReadLines(OursAt)) if (Regex.IsMatch(l, "^[0-9A-F]{64}$")) h.Add(l); } catch (IOException) { } catch (UnauthorizedAccessException) { }
        return h;
    }
    // The hashes of what was put in, kept beside the settings as well: Documents can move (OneDrive), and then an older file of ours would pass for the player's own
    string OursAt { get { return Path.Combine(p.Own, "ours.txt"); } }
    public void Remember(Pack k) {
        try { var h = new HashSet<string>(File.Exists(OursAt) ? File.ReadLines(OursAt) : new string[0]); string[] add = k.Mod.Where(f => edition.MayCarry(f.Key) && f.Value != Files.Empty && !h.Contains(f.Value)).Select(f => f.Value).Distinct().ToArray(); if (add.Length > 0) { Directory.CreateDirectory(p.Own); File.AppendAllLines(OursAt, add); p.Log.More("I remember which files are from Rykers Mod.", new[] { "wrote " + OursAt }); } } catch (IOException) { } catch (UnauthorizedAccessException) { }
    }
    public bool Ours(string file, HashSet<string> known) { return known.Contains(Files.TryHash(file)) || SaysRykers(file); }
    static readonly string[] Names = { "Sandbox", "SandboxSaves", "SandboxInput", "RykersOutfits", "RykersMapDraw", "Fursuit", "FursuitTextures" }, Code = Names.Select(n => n + (n == "Sandbox" || n == "RykersOutfits" || n == "Fursuit" ? ".asi" : ".dll")).ToArray();
    public static readonly string[] Gone = { "Fursuit.asi", "FursuitTextures.dll" };  // of ours, from before 0.10.0: RykersOutfits.asi took their place, and two of them would both dress people
    // The map mounter's own Python. Sandbox compares every file there with what the maker packed and starts nothing if one is missing, changed, or strange and could be loaded
    public const string PythonAt = @"Rykers\mounter\python\"; static readonly string[] Loadable = { ".py", ".pyd", ".dll", ".exe", ".pth", "._pth" };
    public static bool Python(string rel) { return rel.StartsWith(PythonAt, StringComparison.OrdinalIgnoreCase); }
    public static bool PythonKind(string rel) {
        string f = Path.GetFileName(rel).ToLowerInvariant(), e = Path.GetExtension(f); bool top = rel.LastIndexOf('\\') == PythonAt.Length - 1;
        return e == ".exe" || e == ".zip" || e == "._pth" ? top && Regex.IsMatch(f, @"\Apython(\.exe|3\d+\.zip|3\d+\._pth)\z") : e == ".py" || e == ".pyd" || e == ".dll" || e == ".txt" || e == ".md" || f == "license";
    }
    public static HashSet<string> PythonFiles(string list) {  // what a version's files.txt names (lines: SHA-256, size, path), below the mods folder. No list: that version had no Python. Null: can't be read
        var names = new HashSet<string>(StringComparer.OrdinalIgnoreCase); if (list == "" || !File.Exists(list)) return names;
        try { string[] l = File.ReadAllLines(list); if (l.Length < 2 || !l[0].StartsWith("RYKERS PYTHON ")) return null; foreach (string x in l.Skip(1)) { string[] w = x.Split(new[] { ' ' }, 3); if (w.Length == 3) names.Add(PythonAt + w[2]); } return names; } catch (IOException) { return null; } catch (UnauthorizedAccessException) { return null; }
    }
    public static List<string> StrangeIn(string mods, Pack k) {  // names below the mods folder
        string at = Path.Combine(mods, PythonAt.TrimEnd('\\')); if (!Directory.Exists(at) || Files.IsLink(at)) return new List<string>();
        try { return Directory.GetFiles(at, "*", SearchOption.AllDirectories).Where(f => Loadable.Contains(Path.GetExtension(f).ToLowerInvariant())).Select(f => f.Substring(mods.TrimEnd('\\').Length + 1)).Where(r => !k.Mod.ContainsKey(r)).ToList(); } catch (IOException) { return new List<string>(); } catch (UnauthorizedAccessException) { return new List<string>(); }
    }
    static string[] Get(string dir, string what) { try { return Directory.Exists(dir) ? Directory.GetFiles(dir, what) : new string[0]; } catch (IOException) { return new string[0]; } catch (UnauthorizedAccessException) { return new string[0]; } }
    static string[] Dirs(string dir) { try { return Directory.Exists(dir) ? Directory.GetDirectories(dir).Where(d => !Files.IsLink(d)).ToArray() : new string[0]; } catch (IOException) { return new string[0]; } catch (UnauthorizedAccessException) { return new string[0]; } }
    List<string> FindDoubles(string mods, HashSet<string> known) {  // "Sandbox (1).asi", "Copy of Fursuit.asi": the runner would load those as well
        var l = new List<string>();
        foreach (string f in Get(mods, "*").Where(IsCode)) {
            string n = Path.GetFileNameWithoutExtension(f), stem = Regex.Replace(Regex.Replace(n, @"^(Copy of )", "", RegexOptions.IgnoreCase), @"( - .+|\s*\(\d+\)|[ _.-](old|before|backup|bak|copy|\d[\d.]*))+$", "", RegexOptions.IgnoreCase);
            if (n.Equals(stem, StringComparison.OrdinalIgnoreCase) && Names.Contains(n, StringComparer.OrdinalIgnoreCase)) continue;
            bool named = Names.Contains(stem, StringComparer.OrdinalIgnoreCase);
            if (known.Contains(Files.TryHash(f)) || named && (SaysRykers(f) || stem.Length > 7)) l.Add(Path.GetFileName(f));  // "Sandbox" alone could be anybody's
        }
        return l;
    }
    // Second copies. Only what lies where the runner may look, or is our own download as it was unzipped, one folder too deep. Any other copy inside the mods folder was put there by
    // somebody on purpose: it does no harm there, and it stays (`aside`). What is behind a link is never looked at
    List<Stray> FindStrays(string mods, Pack k, HashSet<string> known, List<string> aside) {
        string beside = Path.GetDirectoryName(mods); var near = new[] { Path.Combine(p.Release, "mods"), p.Release, p.Larp, beside, Path.Combine(beside, "mods") }.Select(Change.Full).Where(d => !Files.IsLink(d)).ToList();
        var spots = new List<string>(near); foreach (string a in Dirs(mods)) { spots.Add(a); foreach (string b in Dirs(a)) { spots.Add(b); foreach (string c in Dirs(b)) { spots.Add(c); if (Path.GetFileName(c).Equals("files", StringComparison.OrdinalIgnoreCase)) spots.AddRange(Dirs(c)); } } }  // Extract All makes a folder of its own round ours, and ours has files\ in it
        var l = new List<Stray>();
        foreach (string s in spots.Select(Change.Full).Distinct(StringComparer.OrdinalIgnoreCase)) {
            if (Same(s, mods) || (s + "\\").StartsWith(p.Pack.TrimEnd('\\') + "\\", StringComparison.OrdinalIgnoreCase)) continue;  // the download this app runs from may lie anywhere
            string main = Path.Combine(s, "Sandbox.asi");
            if (!File.Exists(main) || !Ours(main, known)) continue;
            if (!near.Contains(s, StringComparer.OrdinalIgnoreCase) && !(Path.GetFileName(s).Equals(Pack.PutName, StringComparison.OrdinalIgnoreCase) && Code.All(n => !File.Exists(Path.Combine(s, n)) || known.Contains(Files.TryHash(Path.Combine(s, n)))))) { aside.Add(s.Substring(mods.Length + 1)); continue; }
            // the code beside it under our names goes along; data only if it is known to be ours, never what the user made
            var x = new Stray { Folder = s, Loads = Same(s, Path.Combine(p.Release, "mods")) || Same(s, Path.Combine(beside, "mods")) };
            x.Files.AddRange(Code.Where(n => File.Exists(Path.Combine(s, n))));
            x.Files.AddRange(k.Mod.Keys.Where(r => !IsCode(r) && File.Exists(Path.Combine(s, r)) && known.Contains(Files.TryHash(Path.Combine(s, r)))));
            l.Add(x);
        }
        return l;
    }

    // Their own suit under one of our names, and the menu's own lists, stay theirs
    public bool Theirs(string mods, string rel, string hash, HashSet<string> known) {
        string at = Path.Combine(mods, rel);
        if (!File.Exists(at)) return false;
        if (rel.StartsWith(@"Kerosene\", StringComparison.OrdinalIgnoreCase)) return true;
        if (!rel.StartsWith(@"Suits\", StringComparison.OrdinalIgnoreCase) || !rel.EndsWith(".suit", StringComparison.OrdinalIgnoreCase)) return false;
        string h = Files.TryHash(at); return h != hash && !known.Contains(h);
    }
    public HashSet<string> KnownOf(Pack k) { return Known(k); }

    static string Part(string mods, string file, Dictionary<string, string> tested, string name, out Mark mark) {  // ViceHook or Kerosene
        string f = mods == null ? "" : Path.Combine(mods, file); mark = Mark.No;
        if (!File.Exists(f)) return name + " is missing";
        string h = Files.TryHash(f), v;
        if (h == "?") { mark = Mark.Care; return name + " can't be read just now"; }
        if (tested.Count == 0) { mark = Mark.Care; return name + " is there, but I have no list to check its version with"; }
        if (tested.TryGetValue(h, out v)) { mark = Mark.Yes; return name + " " + v; }
        mark = Mark.Care; return name + ": a version not tested yet";
    }
    static string When(DateTime t) { string h = t.ToString("HH:mm", System.Globalization.CultureInfo.InvariantCulture); return t.Date == DateTime.Today ? "today at " + h : t.Date == DateTime.Today.AddDays(-1) ? "yesterday at " + h : t.ToString("d MMMM yyyy", System.Globalization.CultureInfo.InvariantCulture) + " at " + h; }

    // A folder of ours inside the mods folder that is really a link to another place. That is fine for the mod's own things, but not if it leads into the saves, or if somebody's
    // own files there have our names
    public string Linked(string mods, Pack k, HashSet<string> known) {
        List<string> data = null;
        foreach (string d in k.Mod.Keys.Select(f => Path.GetDirectoryName(f)).Concat(new[] { "Rykers", "Suits" }).Where(d => d != "").Distinct(StringComparer.OrdinalIgnoreCase)) {
            string at = mods; bool link = false; foreach (string x in d.Split('\\')) { at = Path.Combine(at, x); link |= Files.IsLink(at); }
            if (!link) continue;
            if (Files.InSaves(data ?? (data = p.DataPlaces()), at)) return "mods\\" + d + " is a link that leads into your saves, so I put nothing there. Take that link away, then press Install or Fix.";
            if (d.StartsWith("Rykers", StringComparison.OrdinalIgnoreCase) && Signed.Number((TryText(Path.Combine(mods, @"Rykers\version.txt")) ?? "").Trim()) != null) continue;  // the mod's own folder, kept on another disk
            string f_ = k.Mod.Where(f => string.Equals(Path.GetDirectoryName(f.Key), d, StringComparison.OrdinalIgnoreCase) && File.Exists(Path.Combine(mods, f.Key)) && !Theirs(mods, f.Key, f.Value, known)).Where(f => { string h = Files.TryHash(Path.Combine(mods, f.Key)); return h != f.Value && !known.Contains(h); }).Select(f => f.Key).FirstOrDefault();
            if (f_ != null) return "mods\\" + d + " is a link to a folder of yours, and " + Path.GetFileName(f_) + " in it isn't from Rykers Mod. I leave your files alone. Take that link away, then press Install or Fix.";
        }
        return null;
    }
    public bool Busy() {  // another window of this app, or CHECK FOR UPDATES.cmd, is at work right now
        try { using (var m = new Mutex(false, p.Lock)) { bool mine; try { mine = m.WaitOne(0); } catch (AbandonedMutexException) { mine = true; } if (mine) m.ReleaseMutex(); return !mine; } } catch (UnauthorizedAccessException) { return false; }
    }
    static string And(IList<string> l) { return l.Count < 2 ? string.Concat(l) : string.Join(", ", l.Take(l.Count - 1)) + " and " + l[l.Count - 1]; }

    public Status Look(Offer offer) {
        var s = new Status { Offer = offer, GameRuns = GameRuns(), Loading = Loading(), Building = Building(), Busy = Busy(), Offline = p.Site == "" };
        s.Pack = Pack.Open(p.Pack, p.Key, edition).Check(false);
        bool moved; string mods = s.Mods = FindMods(out moved);
        Tested t = Tested.Newest(p) ?? new Tested(); bool known = t.Serial >= 0;
        s.Cut = mods != null && Change.IsCut(p, mods) || Change.IsCut(p, p.Pack);
        s.Have = Signed.Installed(mods);
        var saves = new Saves(p); s.SavesAt = saves.Last();
        HashSet<string> ours = Known(s.Pack); bool other = false;
        if (s.Have == new Version(0, 0, 0) && !Ours(Path.Combine(mods, "Sandbox.asi"), ours)) { s.Have = null; other = true; }  // another mod of that name
        // the note of the version is damaged, but the program itself is the one in this download
        if (s.Have == new Version(0, 0, 0) && s.Pack.Trouble == null && Files.TryHash(Path.Combine(mods, "Sandbox.asi")) == s.Pack.Mod["Sandbox.asi"]) s.Have = s.Pack.Version;

        // The runner
        string exe = RunnerExe(mods); s.RunnerVersion = RunnerVersion(exe);
        Row r = new Row { Name = Row.Runner }; string tried = t.Runners.Count > 0 ? " Tested: " + And(t.Runners) + "." : "";
        if (exe == null && mods == null) { r.Mark = Mark.No; r.Text = "Not found. Press Find vodka.exe and show me where it is."; r.Button = "folder"; }
        else if (exe == null) { r.Mark = Mark.Care; r.Text = "Its folder is there, but I can't find vodka.exe itself."; Add(s, "noexe", "I can't find vodka.exe itself, so I can't tell which version it is. Start the game the way you always do.", false); }
        else if (s.RunnerVersion == "") { r.Mark = Mark.Care; r.Text = "Vodka is found, but it doesn't say which version it is." + tried; s.New.Add("This Vodka"); }
        else if (!known) { r.Mark = Mark.Care; r.Text = "Vodka " + s.RunnerVersion + ". The list of tested versions isn't here, so I can't tell if this one was tested."; s.New.Add("Vodka " + s.RunnerVersion); }
        else if (!t.Runners.Contains(s.RunnerVersion)) { r.Mark = Mark.Care; r.Text = "Vodka " + s.RunnerVersion + ", not tested with this mod yet." + tried; s.New.Add("Vodka " + s.RunnerVersion); }
        else { r.Mark = Mark.Yes; r.Text = "Vodka " + s.RunnerVersion + ", tested."; }
        s.Rows.Add(r);

        // ViceHook and Kerosene: never ours to put in or change
        Mark a, b; s.HookText = Part(mods, "ViceHook.dll", t.ViceHook, "ViceHook", out a); s.MenuText = Part(mods, "Kerosene.asi", t.Kerosene, "Kerosene", out b);
        r = new Row { Name = Row.Loader, Mark = a > b ? a : b, Text = s.HookText + ". " + s.MenuText + "." };
        if (r.Mark == Mark.No) { r.Button = "launcher"; r.Text += " Your launcher puts them in."; }
        if (a == Mark.Care) s.New.Add("this ViceHook"); if (b == Mark.Care) s.New.Add("this Kerosene");
        s.NotTested = s.New.Count > 0; if (s.NotTested) { s.New[0] = char.ToUpperInvariant(s.New[0][0]) + s.New[0].Substring(1); s.TryKey = TryKey(exe, mods, s.RunnerVersion); s.Tried = s.TryKey != "" && memory["tried"] == s.TryKey; }
        s.Rows.Add(r);

        // Our mod
        bool older = s.Pack.Version != null && s.Have != null && s.Pack.Version < s.Have, same = s.Pack.Version != null && s.Have == s.Pack.Version;
        if (mods != null) {
            var aside = new List<string>(); s.Doubles = FindDoubles(mods, ours); s.Strays = FindStrays(mods, s.Pack, ours, aside);
            if (same && s.Pack.Trouble == null) s.Broken = s.Pack.Mod.Where(f => { string h = Files.TryHash(Path.Combine(mods, f.Key)); return h != f.Value && !Theirs(mods, f.Key, f.Value, ours); }).Select(f => f.Key).ToList();
            else if (s.Have != null) s.Broken = Change.Before(p, mods).Where(c => c.State == "in").SelectMany(c => c.Lines).GroupBy(l => l.Rel, StringComparer.OrdinalIgnoreCase).Select(g => g.First()).Where(l => IsCode(l.Rel) && edition.MayCarry(l.Rel) && l.Now != Files.None && Files.TryHash(Path.Combine(mods, l.Rel)) != l.Now).Select(l => l.Rel).ToList();
            // Broken without Sandbox.asi: the mod is in all the same, one file of it is gone
            if (s.Have == null && !other && File.Exists(Path.Combine(mods, @"Rykers\version.txt"))) { s.Have = Signed.Number((TryText(Path.Combine(mods, @"Rykers\version.txt")) ?? "").Trim()); if (s.Have != null) s.Broken = s.Pack.Mod.Where(f => Files.TryHash(Path.Combine(mods, f.Key)) != f.Value && !Theirs(mods, f.Key, f.Value, ours)).Select(f => f.Key).DefaultIfEmpty("Sandbox.asi").ToList(); older = s.Pack.Version != null && s.Have != null && s.Pack.Version < s.Have; }
            if (s.Have != null) s.Strays.RemoveAll(x => !x.Loads); else if (aside.Count > 0) Add(s, "aside", "There is a copy of Rykers Mod in mods\\" + aside[0] + (aside.Count > 1 ? " and " + (aside.Count - 1) + " more" : "") + ". The game doesn't look there. It is yours, so I leave it.", false);  // with the mod in its place, only a copy that the game would load as well does harm
            if (same && s.Pack.Trouble == null) s.Strange = StrangeIn(mods, s.Pack);
            s.Marked = s.Pack.Mod.Where(f => Files.Marked(Path.Combine(mods, f.Key)) && Files.TryHash(Path.Combine(mods, f.Key)) == f.Value).Select(f => f.Key).ToList();
            s.ModsReady = s.GameRuns || Files.CanWrite(mods);
            s.CanGoBack = Change.BackTo(p, mods) != null;
            string link = Linked(mods, s.Pack, ours); if (link != null) Add(s, "link", link, false);
        }
        bool canPut = s.Pack.Trouble == null && !older && !s.Has("link");
        if (s.Cut) Add(s, "cut", "The last install, update or fix didn't finish. Fix puts that right.", true);
        if (Change.Cut(p).Any(d => !Files.SameFolder(d, p.Pack) && (mods == null || !Files.SameFolder(d, mods)))) Add(s, "cutelse", "In another folder the last time didn't finish: a copy of the mod there is half changed. Fix puts that right.", true);
        if (moved) Add(s, "moved", "The mods folder isn't where it was. " + (mods == null ? "Press Find vodka.exe and show me where it is now." : "I found the one the game uses now."), false, mods == null ? "folder" : null);
        if (mods != null && !s.ModsReady) Add(s, "nowrite", "I can't write in the mods folder. Press Find vodka.exe and pick one outside of Program Files, or ask who looks after this PC.", false, "folder");
        int gone = s.Broken.Count(f => !File.Exists(Path.Combine(mods, f))), hurt = s.Broken.Count - gone; string cant = canPut || s.Has("link") ? "" : " Get the newest download and press Fix there.";
        if (s.Cut) gone = hurt = 0;  // that comes from it, and goes with it
        if (gone > 0) Add(s, "missing", (gone == 1 ? "One file of Rykers Mod is missing." : gone + " files of Rykers Mod are missing.") + cant, canPut);
        if (hurt > 0) Add(s, "changed", (hurt == 1 ? "One file of Rykers Mod was changed or damaged" : hurt + " files of Rykers Mod were changed or damaged") + ": " + string.Join(", ", s.Broken.Where(f => File.Exists(Path.Combine(mods, f))).Take(3)) + (hurt > 3 ? " and more." : ".") + (canPut ? " Fix puts ours back and keeps a copy of what is there now." : cant), canPut);
        if (s.Doubles.Count > 0) Add(s, "double", (s.Doubles.Count == 1 ? "An old copy of the mod is in the mods folder: " : "Old copies of the mod are in the mods folder: ") + string.Join(", ", s.Doubles.Take(3)) + (s.Doubles.Count > 3 ? " and more." : "."), true);
        if (s.Strange.Count > 0) Add(s, "strange", (s.Strange.Count == 1 ? "A strange program file is among the mod's own files: " : "Strange program files are among the mod's own files: ") + string.Join(", ", s.Strange.Take(3).Select(Path.GetFileName)) + (s.Strange.Count > 3 ? " and more." : ".") + " Maps can't be made with that. Fix takes it out and keeps a copy.", true);
        if (s.Strays.Count > 0 && s.Have != null) Add(s, "two", "There is a second copy of Rykers Mod in another folder.", true);
        if (s.Strays.Count > 0 && s.Have == null) Add(s, "wrong", "Rykers Mod is in a folder where the game doesn't look." + (canPut ? "" : cant), canPut);
        if (other) Add(s, "other", "There is a Sandbox.asi of another mod. Install puts ours in its place and keeps that one in Documents, GTA6 mod backups.", false);
        if (s.Marked.Count > 0) Add(s, "marked", "Windows could block " + (s.Marked.Count == 1 ? "one file" : s.Marked.Count + " files") + " of the mod, because " + (s.Marked.Count == 1 ? "it is" : "they are") + " marked as downloaded.", true);
        if (mods != null && (a == Mark.No || b == Mark.No)) Add(s, "parts", Missing(a, b) + (a == Mark.No && b == Mark.No ? " are" : " is") + " missing. Get " + (a == Mark.No && b == Mark.No ? "them" : "it") + " in your launcher (look for Kerosene).", false, "launcher");
        foreach (string f in new[] { "ViceHook.dll", "Kerosene.asi" }) if (mods != null && Files.Marked(Path.Combine(mods, f))) Add(s, "theirmark", "Windows marks " + f + " as downloaded. If the game doesn't load it: right-click it, Properties, tick Unblock.", false);
        if (s.Pack.Trouble != null) Add(s, "pack", s.Pack.Trouble, false);
        else if (older) Add(s, "older", "This download (" + s.Pack.Version + ") is older than the mod that is installed (" + s.Have + "). Use the app from the newest download.", false);
        if (Change.Unread(p).Count > 0) Add(s, "unread", "One of my notes in Documents, GTA6 mod backups can't be read. Playing, Install and Fix work without it. Only undoing an update may not be possible.", false);

        r = new Row { Name = "Rykers Mod" };
        if (s.Have == null) { r.Mark = Mark.Info; r.Text = "Not installed yet."; }
        else { r.Mark = s.Problems.Any(x => x.Mine) || s.Broken.Count > 0 ? Mark.Care : Mark.Yes; r.Text = (s.Have == new Version(0, 0, 0) ? "An early version is installed" : "Version " + s.Have + " is installed") + (r.Mark == Mark.Yes ? "." : ", but something is wrong with it."); }
        s.Rows.Add(r);
        int many = saves.Whole().Count;
        s.Rows.Add(s.SavesAt.HasValue ? new Row { Name = "Your saves", Mark = Mark.Yes, Text = "Copied " + When(s.SavesAt.Value) + "." + (many > Many ? " There are " + many + " backups. If you need the room, delete old ones by hand and keep the newest few." : "") } : new Row { Name = "Your saves", Mark = Mark.Info, Text = "Safe. I copy them before I change anything." });
        edition.Look(p, s);
        Decide(s);
        return s;
    }
    public const int Many = 40;
    static string Missing(Mark a, Mark b) { return a == Mark.No && b == Mark.No ? "ViceHook and Kerosene" : a == Mark.No ? "ViceHook" : "Kerosene"; }
    // Which Vodka, ViceHook and Kerosene are there, as one word: an untested one the player chose to try isn't asked about again until one of them changes
    static string TryKey(string exe, string mods, string version) {
        try { string s = version; foreach (string f in new[] { exe, mods == null ? null : Path.Combine(mods, "ViceHook.dll"), mods == null ? null : Path.Combine(mods, "Kerosene.asi") }) { var i = f == null ? null : new FileInfo(f); s += "|" + (i == null || !i.Exists ? "-" : i.Length + " " + i.LastWriteTimeUtc.Ticks); } return Files.Hash(new MemoryStream(Encoding.UTF8.GetBytes(s))); } catch (IOException) { return ""; } catch (UnauthorizedAccessException) { return ""; }
    }
    static string TryText(string f) { try { return File.ReadAllText(f); } catch (IOException) { return null; } catch (UnauthorizedAccessException) { return null; } }
    static void Add(Status s, string id, string text, bool mine, string button = null) { s.Problems.Add(new Problem { Id = id, Text = text, Mine = mine, Button = button }); }

    static void Decide(Status s) {
        bool web = s.Offer != null && (s.Have == null || s.Offer.Version > s.Have) && (s.Pack.Version == null || s.Offer.Version > s.Pack.Version), pack = s.Pack.Trouble == null && s.Have != null && s.Pack.Version > s.Have;
        s.CanPlay = s.Have != null && !s.Cut && !s.GameRuns && !s.Busy; bool parts = s.Has("parts");
        if (s.Cut) { s.Next = Step.Fix; s.Head = "The last install didn't finish"; s.Sub = "Press Fix. Your game and your saves are fine."; }
        else if (s.Have == null && s.Has("wrong")) { s.Next = Step.Fix; s.Head = "The mod is in the wrong folder"; s.Sub = "Fix puts it where the game looks for it."; }
        else if (s.Have == null) {
            s.Next = Step.Install; s.Stuck = s.Pack.Trouble != null;
            if (s.Pack.Alone) { s.Head = "Unzip me first"; s.Sub = "Close this. Right-click the zip, Extract All, open the new folder and double-click " + Pack.App + "."; }
            else if (s.Stuck) { s.Head = "Something is wrong with this download"; s.Sub = s.Pack.Trouble; }
            else if (s.Mods == null) { s.Head = "Where is your game?"; s.Sub = "Press the button and pick the file vodka.exe, the program that starts your GTA. Don't have Vodka? Then this mod can't run on this PC."; s.Word = "Find vodka.exe"; }
            else if (parts) { s.Head = "Ready, but something else is missing"; s.Sub = s.Problems.First(x => x.Id == "parts").Text + " You can do that before or after you press Install."; }
            else { s.Head = "Ready to install"; s.Sub = "Your saves are copied first. Your game files are never changed."; }
        }
        else if (pack || web) { s.Next = Step.Update; s.Head = "Version " + (web ? s.Offer.Version : s.Pack.Version) + " is ready"; s.Sub = "You have " + (s.Have == new Version(0, 0, 0) ? "an early version" : "" + s.Have) + ". Your saves are copied first."; }
        else if (s.Problems.Any(x => x.Mine)) { s.Next = Step.Fix; s.Head = "Something needs fixing"; s.Sub = "Press Fix. Your saves are copied first."; }
        else if (parts) { s.Next = Step.Fix; s.Head = "Something the mod needs is missing"; s.Sub = s.Problems.First(x => x.Id == "parts").Text; s.Word = "Open launcher"; }
        else if (s.Broken.Count > 0 || s.Has("nowrite") || s.Has("link")) { s.Next = Step.Fix; s.Head = "Something needs fixing"; s.Sub = "The lines below say what to do."; }
        else if (s.NotTested && !s.Tried) { s.Next = Step.Play; s.Head = s.RunnerVersion != "" && s.New[0].StartsWith("Vodka") ? "Not tested with " + s.New[0] + " yet" : "Not tested with this version yet"; s.Sub = "Look for a newer Rykers Mod. You can still try to play: your saves are copied first." + s.NoMaps; s.Word = "Try it anyway"; }
        else {
            int notes = s.Problems.Count(x => x.Id != "pack") + (s.NotTested ? 1 : 0); s.Next = Step.Play; s.Head = "Ready to play" + (notes == 0 ? "" : notes == 1 ? ", with one note" : ", with " + notes + " notes");
            s.Sub = s.NotTested ? And(s.New) + (s.New.Count == 1 ? " isn't" : " aren't") + " tested yet, and you chose to try it. If the mod doesn't show up, look for a newer Rykers Mod." + s.NoMaps : notes == 0 ? "Everything is in its place." : "You can play. See below for what is good to know.";
        }
        if (s.Word == "") s.Word = s.Next.ToString();
        if (s.Busy) { s.Stuck = true; s.Head = "Another window is at work"; s.Sub = "Rykers Mod is being installed or changed from another window. Wait until that is done: I look again by myself."; }
        if (s.Stuck) { }
        else if (s.GameRuns) { s.Sub = s.Next == Step.Play ? s.Loading != null ? "Don't close anything. For a minute or longer you may see nothing, or only black." : "Still black? Then it's loading: leave it open. Come back here when you have closed the game." : "The game is running. Press " + s.Word + ", and I start as soon as you close it."; if (s.Next == Step.Play) s.Head = s.Loading != null ? "Your game is still loading" : "You're playing"; }
        else if (s.Building && s.Next != Step.Play) s.Sub = "Your launcher is still updating Vodka. Press " + s.Word + ", and I start as soon as it is done.";
    }
}
