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
    public Step Next; public string Head = "", Sub = "", Word = ""; public bool GameRuns, Building, Busy, Stuck, Tried, CanPlay, ByLauncher, NotTested, Cut, CanGoBack, Offline; public DateTime? Loading;  // Loading: the game runs but has no window yet, and since when
    public string Mods; public bool ModsReady; public Version Have; public Pack Pack; public Offer Offer; public DateTime? SavesAt;
    public string RunnerVersion = "", HookText = "", MenuText = "", TryKey = ""; public List<string> New = new List<string>();  // New: what wasn't tested
    public List<Row> Rows = new List<Row>(); public List<Problem> Problems = new List<Problem>();
    // for Fix
    public List<string> Broken = new List<string>(), Doubles = new List<string>(), Marked = new List<string>(), Strange = new List<string>(); public List<Stray> Strays = new List<Stray>();
    public const string MapsOff = " Maps are off with this Vodka, and Fix can't change that: only a newer Rykers Mod can.", MapsStopped = " Maps are off: the game stopped with them on this Vodka. Fix can't change that. A map's page in the game's tab Maps can try them once more.", MapsMaybe = " Maps may not work with this Vodka: they weren't tested with it.";
    public string NoMaps = "";  // one of the three above, as soon as it is known: from the list of tested versions, and from what the map drawer wrote the last time the game ran (Looker.Maps)
    public bool Rdna, Which, NoExe, Missed, Dead; public string Guess; public string Other, OtherMods;  // Rdna: the mod's Vodka is Vodka-RDNA. Other: the other one of the two, when both are on this PC. Which: the player has to say first which one they play with
    // NoExe: no vodka.exe is known, so nobody knows where the game looks. Guess: a folder that has one, from Kerosene's own note. Missed: Play here works, but Play in Americas Launcher starts the game without the mod. Dead: the same, and the launcher has to start it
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
        foreach (string d in new[] { p.Release, Rdna.Release(p) }) foreach (string n in new[] { ".cargo-lock", ".cargo-build-lock", ".cargo-artifact-lock" }) {
            string f = Path.Combine(d, n);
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
    bool Read(string mods) { return HasRunner(Same(mods, p.LarpMods) ? p.Release : Path.GetDirectoryName(mods)); }  // does a runner look there?
    static bool Same(string a, string b) { return Files.SameFolder(a, b); }  // two names can be one folder
    // The folder of the vodka.exe that Americas Launcher's Play starts: the player's own copy that is linked there, else the downloaded one (3.5.4 and newer), else the one it built.
    // Vodka reads "mods" beside itself with every launcher, and the launcher's Kerosene button puts Kerosene there. larp\mods is read only when the one who starts it says so: launchers up to 3.4.8, and our own Play
    string Started() { return Started(p); }
    static string Started(Place p) {
        string json = p.Settings, own = Work.Json(Regex.Match(json, "\"LinkedRunners\"\\s*:\\s*(\\{[^{}]*\\})").Groups[1].Value, "vodka"), got = Work.Json(json, "VodkaInstallDir");
        if (Change.Folder_(own) && File.Exists(own) && HasRunner(Path.GetDirectoryName(own))) return Path.GetDirectoryName(own);
        if (!Change.Folder_(got)) got = p.Vodka;
        string note = TryText(Path.Combine(got, ".al-release.txt"));  // the launcher's own: which of the two it starts when both are there
        if (HasRunner(got) && (!HasRunner(p.Release) || note != null && !Regex.IsMatch(note, @"^\s*active\s*=\s*0\s*$", RegexOptions.Multiline))) return got;
        return HasRunner(p.Release) ? p.Release : null;
    }
    string Built_ { get { return Path.Combine(p.Release, "mods"); } }
    public bool FoundByItself(string mods) { string at = Started(); return Same(mods, p.LarpMods) || Same(mods, Built_) || at != null && Same(mods, Path.Combine(at, "mods")) || Rdna.Has(p, mods); }  // such a folder isn't remembered: a newer launcher may start another vodka.exe
    // The folder of a vodka.exe that Americas Launcher starts: then that launcher's settings and buttons count, and not those of the vodka-launcher.exe that lies beside it in every download of Vodka
    public static bool Americas(Place p, string dir) { string at = dir == null || !Directory.Exists(p.Launcher) ? null : Started(p); return at != null && Same(at, dir); }
    public bool Americas(string mods) { return mods != null && Directory.Exists(p.Launcher) && FoundByItself(mods) && (HasRunner(p.Release) || !Same(mods, p.LarpMods) && !Same(mods, Built_)); }  // an old folder larp\mods without a vodka.exe that the launcher built is nobody's
    // Play in Americas Launcher 3.4.9 and newer tells the Vodka it built to read the mods beside it (READ: LARP_MODS_DIR in its LaunchService), so a Kerosene that is only in larp\mods isn't loaded there, and
    // neither is our mod. Our own Play names larp\mods, so it works. A version that isn't known counts as a newer one
    public bool Missed(string mods) {
        string at = mods == null || !Same(mods, p.LarpMods) || !Directory.Exists(p.Launcher) ? null : Started(), set; if (at == null || !Same(at, p.Release) || Same(mods, Built_)) return false;
        if (SavePlaces.Options(p).TryGetValue("LARP_MODS_DIR", out set) && Change.Folder_(set) && Same(set, mods)) return false;  // the player told the launcher that folder
        Version v = p.Americas(); if (v == null || v >= new Version(3, 4, 9)) return true;
        string root = Work.Json(p.Settings, "VodkaRoot"); return Change.Folder_(root) && !Same(Path.Combine(root, "mods"), mods);  // an older one names larp\mods, unless the player moved Vodka's own folder in it
    }
    public Func<string> Unsure = () => null;  // why our own Play can't start the game itself; nothing if it can (Work.HowToStart)
    public const string DeadText = "Your launcher has to start the game, and it doesn't look in the folder your Kerosene is in: the game would start without Rykers Mod. Press Open launcher and install Kerosene there. Then come back here: Fix does the rest.";
    static bool Whole(string mods) { return File.Exists(Path.Combine(mods, "ViceHook.dll")) && File.Exists(Path.Combine(mods, "Kerosene.asi")); }
    string Usual() {
        string at = Started(), beside = at == null ? null : Path.Combine(at, "mods"); bool larp = Get(p.LarpMods, "*").Any(IsCode);
        if (beside == null) return null;  // no vodka.exe where a launcher has it: larp\mods says nothing then, whatever is in it. The player has to show it
        if (!Same(at, p.Release)) return beside;
        // The one it built: larp\mods as long as that is where the player's mods are. With Kerosene in both, xinput1_4.dll beside vodka.exe starts the ViceHook beside it first, and the one in larp\mods stays off
        return Whole(beside) ? !Whole(p.LarpMods) || File.Exists(Path.Combine(at, "xinput1_4.dll")) ? beside : p.LarpMods : larp ? p.LarpMods : beside;
    }
    // Kerosene in a folder that this game doesn't read. Its installer notes each folder it put it into (layer|zip|folder|mods folder). Only looked at
    bool Elsewhere(string mods) {
        var l = new List<string> { p.LarpMods, Built_, Path.Combine(p.Release, @"deps\mods"), Path.Combine(p.Release, "deps"), p.Release, Path.Combine(p.OldBuild, "mods"), Path.Combine(p.Vodka, "mods"), Path.GetDirectoryName(mods) };
        l.AddRange(Noted());
        return l.Any(d => File.Exists(Path.Combine(d, "Kerosene.asi")) && !Same(d, mods));
    }
    IEnumerable<string> Noted() { return (TryText(Path.Combine(Path.GetDirectoryName(p.Larp), @"Kerosene\installs.txt")) ?? "").Split('\r', '\n').Select(x => x.Split('|')).Where(x => x.Length == 4 && Change.Folder_(x[3].Trim())).Select(x => x[3].Trim()); }
    // Every mods folder that Americas Launcher has or had, whichever of them it starts now
    List<string> Launchers_() {
        string got = Work.Json(p.Settings, "VodkaInstallDir"); var l = new List<string> { p.LarpMods, Built_, Path.Combine(p.OldBuild, "mods"), Path.Combine(p.Vodka, "mods") }; if (Change.Folder_(got)) l.Add(Path.Combine(got, "mods")); return l;
    }
    // Other Vodkas on this PC that have Kerosene, so the player may mean one of those. Known from Kerosene's own notes, from ours, and from the launcher. A folder that the launcher has left behind is none
    List<string> OtherVodkas(string mods) {
        string usual = Usual(); var old = Directory.Exists(p.Launcher) ? Launchers_() : new List<string>(); var l = new List<string>();
        foreach (string d in Noted().Concat(Change.All(p).Where(c => c.What == Change.PutIn).Select(c => c.Mods)).Where(d => HasRunner(Path.GetDirectoryName(d)) && !old.Any(o => Same(o, d))).Concat(usual == null ? new string[0] : new[] { usual })) if (Whole(d) && !Same(d, mods) && !l.Any(o => Same(o, d))) l.Add(Change.Full(d));
        return l;
    }
    // Which Vodka the player plays with, once they said so. The launcher's own is remembered as that and not as a folder: it may start another vodka.exe one day
    public void Pick(string mods) { if (Rdna.Has(p, mods)) { memory["mods"] = ""; memory["vodka"] = Amd; return; } string usual = Usual(); bool his = Americas(mods) && usual != null && Same(mods, usual); memory["mods"] = his ? "" : mods; memory["vodka"] = his ? "launcher" : ""; }
    const string Amd = "rdna";
    bool Picked(string mods) { return memory["vodka"] == Amd ? Rdna.Has(p, mods) : memory["vodka"] == "launcher" ? Americas(mods) && !Rdna.Has(p, mods) : memory["mods"] != "" && Same(memory["mods"], mods); }
    public static string Get_(bool launcher, bool both, string amds = null) { return amds != null ? "Get Kerosene's zip with larp in its name and unzip it. Then drag this folder onto install.bat in it: " + amds + ". ViceHook comes with it." : launcher ? "Get " + (both ? "them" : "it") + " in your launcher (look for Kerosene)." : "Get Kerosene's zip with larp in its name, unzip it and start install.bat in it. ViceHook comes with it."; }  // Vodka's own launcher has no Kerosene
    // Vodka and Vodka-RDNA can both be on a PC. They have nothing to do with each other: each has its own mods folder, and the mod goes only into the one the player plays with. Said once, and
    // remembered. Not said yet: the one the mod is in already counts for looking; if it is in both or in neither, nothing is put in or taken out before the player has said it (Which)
    public string FindMods(out bool moved) {
        string rdna = Rdna.Mods(p); if (rdna == null) return Ordinary(out moved);
        if (memory["vodka"] == Amd || memory["mods"] != "" && Rdna.Has(p, memory["mods"])) { moved = false; return Change.Full(rdna); }
        string usual = Ordinary(out moved); if (!There(usual)) { moved = false; return Change.Full(rdna); }
        return memory["vodka"] == "" && memory["mods"] == "" && HasMod(rdna) && !HasMod(usual) ? Change.Full(rdna) : usual;
    }
    static bool HasMod(string mods) { return File.Exists(Path.Combine(mods, "Sandbox.asi")) || File.Exists(Path.Combine(mods, @"Rykers\version.txt")); }
    bool There(string mods) { return mods != null && (HasRunner(Same(mods, p.LarpMods) ? null : Path.GetDirectoryName(mods)) || HasRunner(p.Release)); }  // an ordinary Vodka, and not only an old folder larp
    // The other one of the two, for a mods folder of the one; nothing if there is only one
    public string OtherOne(string mods) {
        string rdna = Rdna.Mods(p); if (rdna == null || mods == null) return null; if (!Rdna.Has(p, mods)) return rdna;
        bool moved; string usual = Ordinary(out moved); return There(usual) ? usual : null;
    }
    bool Which(string mods, string other) { return other != null && memory["vodka"] == "" && memory["mods"] == "" && HasMod(mods) == HasMod(other); }
    public const string WhichHead = "Which Vodka do you play with?", WhichText = "Vodka and Vodka-RDNA are both on this PC, and each has a mods folder of its own. Pick the one you start the game with. You can change that later.";
    public void MustKnow() {
        for (int i = 0; p.Settings == "" && p.Held; ++i) { if (i == 10) throw new Stop(3, "Another program keeps the settings of Americas Launcher, so I don't know which folder your game uses. Nothing was changed. Close Americas Launcher and try again."); Thread.Sleep(100); }  // else the mod could go into a folder from before
        bool moved; string mods = FindMods(out moved); if (Which(mods, OtherOne(mods))) throw new Stop(5, WhichHead + " " + WhichText + " Nothing was changed.");
    }
    string Ordinary(out bool moved) {  // nothing: the user has to point at it
        moved = false; string mine = memory["mods"];
        string usual = Usual();
        if (mine == "" && memory["vodka"] == "launcher" && usual != null && Directory.Exists(p.Launcher)) return Change.Full(usual);
        // One of the launcher's own folders, picked or remembered before the launcher began to start another vodka.exe: then the game doesn't look there any more
        if (mine != "" && !(usual != null && Directory.Exists(p.Launcher) && Same(mine, Path.Combine(p.Vodka, "mods")) && (Same(usual, p.LarpMods) || Same(usual, Built_))) && (usual == null || !Same(mine, p.LarpMods) && !Same(mine, Built_) || Same(usual, p.LarpMods) || Same(usual, Built_))) { if (Read(mine) || Directory.Exists(mine)) return Change.Full(mine); moved = true; }
        var maybe = new List<string>(); if (usual != null) maybe.Add(usual);
        List<string> his = usual != null && Directory.Exists(p.Launcher) ? Launchers_() : new List<string>();  // where the launcher had Vodka before: the mod is in there still, but the game doesn't start there any more
        foreach (Change c in Change.All(p)) if (c.What != Change.Renewing && c.What != Change.Second && c.Mods != "" && Path.IsPathRooted(c.Mods) && !Rdna.Has(p, c.Mods) && (usual == null || !FoundByItself(c.Mods) && !his.Any(d => Same(d, c.Mods)))) { if (Read(c.Mods)) maybe.Add(c.Mods); else if (c.State == "in" && !Directory.Exists(c.Mods) && Path.GetFileName(c.Mods).Equals("mods", StringComparison.OrdinalIgnoreCase)) moved = true; }
        string here = maybe.FirstOrDefault(m => File.Exists(Path.Combine(m, "Sandbox.asi"))) ?? maybe.FirstOrDefault();
        if (here != null) moved = false;
        else if (HasMod(p.LarpMods)) { moved = false; here = p.LarpMods; }  // 0.10.0 put the mod there, and no vodka.exe is known: it can be taken out, but not called ready (NoExe)
        return here == null ? null : Change.Full(here);
    }

    // ---- The runner ----
    public string RunnerExe(string mods) {
        if (Rdna.Has(p, mods)) { string at = Rdna.Folder(p); return Path.Combine(at, File.Exists(Path.Combine(at, "vodka.exe")) ? "vodka.exe" : "larp.exe"); }
        string dir = mods == null || Same(mods, p.LarpMods) ? p.Release : Path.GetDirectoryName(mods);  // never another one than the one beside the mods
        return HasRunner(dir) ? Path.Combine(dir, File.Exists(Path.Combine(dir, "vodka.exe")) ? "vodka.exe" : "larp.exe") : null;
    }
    string RunnerVersion(string exe) {  // the program itself doesn't say. Its own launcher beside it does, and so do the sources Americas Launcher builds it from
        if (exe == null) return "";
        string own = Path.Combine(Path.GetDirectoryName(exe), "vodka-launcher.exe");
        try { if (File.Exists(own)) { FileVersionInfo v = FileVersionInfo.GetVersionInfo(own); if (v.FileMajorPart + v.FileMinorPart + v.FileBuildPart > 0) return v.FileMajorPart + "." + v.FileMinorPart + "." + v.FileBuildPart; } } catch (IOException) { }
        Match tag = Regex.Match(TryText(Path.Combine(Path.GetDirectoryName(exe), ".al-release.txt")) ?? "", @"^\s*tag\s*=\s*v?(\d{1,4}\.\d{1,4}\.\d{1,4})\s*$", RegexOptions.Multiline); if (tag.Success) return tag.Groups[1].Value;  // what Americas Launcher downloaded
        string source = exe.StartsWith(p.Release + "\\", StringComparison.OrdinalIgnoreCase) ? p.Source : exe.StartsWith(Rdna.Release(p) + "\\", StringComparison.OrdinalIgnoreCase) ? Rdna.Source(p) : null; if (source == null) return "";
        try { Match m = Regex.Match(File.ReadAllText(Path.Combine(source, @"launcher\src-tauri\tauri.conf.json")), "\"version\"\\s*:\\s*\"([\\w.+-]{1,30})\""); if (m.Success) return m.Groups[1].Value; } catch (IOException) { } catch (UnauthorizedAccessException) { }
        return "";
    }

    // ---- Our files in places where they don't belong ----
    static bool IsCode(string f) { string e = Path.GetExtension(f).ToLowerInvariant(); return e == ".asi" || e == ".dll"; }
    static bool SaysRykers(string file) {  // Sandbox.asi and RykersOutfits.asi carry our name inside
        try { if (new FileInfo(file).Length > 64 << 20) return false; return Encoding.GetEncoding(28591).GetString(File.ReadAllBytes(file)).IndexOf("Rykers", StringComparison.Ordinal) >= 0; } catch (IOException) { return false; } catch (UnauthorizedAccessException) { return false; }
    }
    HashSet<string> Known(Pack k) {  // hashes of everything of ours: in this download, in earlier ones, and what was put in on this PC
        var h = new HashSet<string>(k.Mod.Where(f => edition.MayCarry(f.Key)).Select(f => f.Value).Concat(k.Older)); h.Remove(Files.Empty);
        foreach (Change c in Change.All(p)) if (c.What != Change.PutBack && c.What != Change.Renewing && c.What != Change.Own) foreach (Change.Line l in c.Lines) if (l.Now != Files.None && l.Now != Files.Empty && edition.MayCarry(l.Rel)) h.Add(l.Now);
        try { if (File.Exists(OursAt)) foreach (string l in File.ReadLines(OursAt)) if (Regex.IsMatch(l, "^[0-9A-F]{64}$")) h.Add(l); } catch (IOException) { } catch (UnauthorizedAccessException) { }
        return h;
    }
    // The hashes of what was put in, kept beside the settings as well: Documents can move (OneDrive), and then an older file of ours would pass for the player's own
    string OursAt { get { return Path.Combine(p.Own, "ours.txt"); } }
    public void Remember(Pack k) {
        try { var h = new HashSet<string>(File.Exists(OursAt) ? File.ReadLines(OursAt) : new string[0]); string[] add = k.Mod.Where(f => edition.MayCarry(f.Key) && f.Value != Files.Empty && !h.Contains(f.Value)).Select(f => f.Value).Distinct().ToArray(); if (add.Length > 0) { Directory.CreateDirectory(p.Own); File.AppendAllLines(OursAt, add); p.Log.More("I remember which files are from Rykers Mod.", new[] { "wrote " + OursAt }); } } catch (IOException) { } catch (UnauthorizedAccessException) { }
    }
    // Which files were this app on this PC, and in which version: written down only when a folder's signed list named them. So an older app of ours can be told from anybody else's
    // file, and from a newer one. Lines are only ever added: two windows can't lose each other's
    string AppsAt { get { return Path.Combine(p.Own, "apps.txt"); } }
    Version AppWas(string hash) {  // the highest version this file came with; nothing if I never saw it signed
        Version v = null; if (hash.Length != 64) return null;
        try { if (File.Exists(AppsAt)) foreach (string l in File.ReadLines(AppsAt)) if (l.StartsWith(hash + " ", StringComparison.Ordinal)) { Version x = Signed.Number(l.Substring(65).Trim()); if (x != null && (v == null || x > v)) v = x; } } catch (IOException) { } catch (UnauthorizedAccessException) { }
        return v;
    }
    public void RememberApp(Pack k) {
        string h; if (k.Version == null || k.Apps().Count == 0 || !k.Rest.TryGetValue(Pack.App + ".exe", out h)) return; Version was = AppWas(h); if (was != null && was >= k.Version) return;
        try { Directory.CreateDirectory(p.Own); File.AppendAllLines(AppsAt, new[] { h + " " + k.Version }); p.Log.More("I remember this app's own file, to know it again.", new[] { "wrote " + AppsAt }); } catch (IOException) { } catch (UnauthorizedAccessException) { }  // then the next signed list may know it (tools\older.txt)
    }
    // Is this file, for certain, this app from a version before k? What was seen here counts first: it also knows newer ones. Then the owner's signed list of older files
    public bool OlderApp(Pack k, string file) { string h = Files.TryHash(file); if (h.Length != 64 || h == Files.Empty) return false; Version was = AppWas(h); return was != null ? was < k.Version : k.Older.Contains(h); }
    public bool NewerApp(Pack k, string file) { Version was = AppWas(Files.TryHash(file)); return was != null && was > k.Version; }
    // The folder this app is in. Its file alone, as on the desktop: was it moved out of its folder, or started inside the zip? Then Windows runs it out of the temp folder
    public Pack Here() {
        Pack k = Pack.Open(p.Pack, p.Key, edition); if (!k.Alone || Files.Inside(p.Pack, p.Temp)) return k;
#if !TEST
        if (Files.Inside(p.Pack, Path.GetTempPath())) return k;
#endif
        k.Moved = new[] { Pack.Later, Pack.App }.Any(n => AppWas(Files.TryHash(Path.Combine(p.Pack, n + ".exe"))) != null);
        if (k.Moved) k.Trouble = "The mod's own files aren't beside this app. " + Pack.PutBack + " Is that folder gone? Unzip the whole download again.";
        return k;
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
        string beside = Path.GetDirectoryName(mods); bool amd = Rdna.Has(p, mods), alone = false; if (amd) { bool gone; alone = !There(Ordinary(out gone)); }  // Vodka-RDNA: a mod in the folders of an ordinary Vodka is that one's, and no second copy. Without such a Vodka it is only in the wrong place
        bool nobodys = Started() == null && !HasRunner(p.Release);  // no Vodka of a launcher: then larp\mods is read by nothing, and a mod in it is only left over
        var near = amd ? Rdna.Folders(p).Concat(new[] { Rdna.Folder(p), beside }).Concat(alone ? new[] { p.LarpMods } : new string[0]).Select(Change.Full).Where(d => !Files.IsLink(d)).ToList() : new[] { Path.Combine(p.Release, "mods"), p.Release, Path.Combine(p.OldBuild, "mods"), p.Larp, beside, Path.Combine(beside, "mods") }.Concat(FoundByItself(mods) || nobodys ? new[] { p.LarpMods } : new string[0]).Select(Change.Full).Where(d => !Files.IsLink(d)).ToList();  // larp\mods: where the mod was before a newer launcher
        var spots = new List<string>(near); foreach (string a in Dirs(mods)) { spots.Add(a); foreach (string b in Dirs(a)) { spots.Add(b); foreach (string c in Dirs(b)) { spots.Add(c); if (Path.GetFileName(c).Equals("files", StringComparison.OrdinalIgnoreCase)) spots.AddRange(Dirs(c)); } } }  // Extract All makes a folder of its own round ours, and ours has files\ in it
        var l = new List<Stray>();
        foreach (string s in spots.Select(Change.Full).Distinct(StringComparer.OrdinalIgnoreCase)) {
            if (Same(s, mods) || (s + "\\").StartsWith(p.Pack.TrimEnd('\\') + "\\", StringComparison.OrdinalIgnoreCase)) continue;  // the download this app runs from may lie anywhere
            string main = Path.Combine(s, "Sandbox.asi");
            if (!File.Exists(main) || !Ours(main, known)) continue;
            if (!near.Contains(s, StringComparer.OrdinalIgnoreCase) && !(Path.GetFileName(s).Equals(Pack.PutName, StringComparison.OrdinalIgnoreCase) && Code.All(n => !File.Exists(Path.Combine(s, n)) || known.Contains(Files.TryHash(Path.Combine(s, n)))))) { aside.Add(s.Substring(mods.Length + 1)); continue; }
            // the code beside it under our names goes along; data only if it is known to be ours, never what the user made
            var x = new Stray { Folder = s, Loads = amd && Rdna.Has(p, s) || Same(s, Path.Combine(p.Release, "mods")) || Same(s, Path.Combine(beside, "mods")) || Same(s, p.LarpMods) && Same(mods, Built_) };
            x.Files.AddRange(Code.Where(n => File.Exists(Path.Combine(s, n))));
            x.Files.AddRange(k.Mod.Keys.Where(r => !IsCode(r) && File.Exists(Path.Combine(s, r)) && known.Contains(Files.TryHash(Path.Combine(s, r)))));
            l.Add(x);
        }
        return l;
    }

    // ---- What the player made, in a folder that the mod used before (as after a newer Americas Launcher) ----
    static readonly Dictionary<string, string> hashes = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
    static string Quick(string f) {  // the hash, worked out once for as long as size and time stay the same: the window looks often, and a player's music can be large
        try { var i = new FileInfo(f); if (!i.Exists) return Files.None; string k = f + "|" + i.Length + "|" + i.LastWriteTimeUtc.Ticks, h; lock (hashes) if (hashes.TryGetValue(k, out h)) return h; h = Files.TryHash(f); if (h.Length == 64) lock (hashes) hashes[k] = h; return h; } catch (IOException) { return "?"; } catch (UnauthorizedAccessException) { return "?"; }
    }
    // What Fix has to bring although the mod is in its place already. Only into a folder that Americas Launcher starts: with a Vodka the player picked, both can be in use
    public List<Mine> Left(Status s, HashSet<string> known) { var l = s.Mods == null || s.Have == null || s.Pack.Trouble != null || s.Has("link") || !Americas(s.Mods) || s.Rdna ? new List<Mine>() : Bring(s.Mods, s.Pack, known, true); return l.Any(x => x.Made) ? l : new List<Mine>(); }
    static string Numbered(string rel, int n) {  // "Rykers\builds\My house.txt" -> "Rykers\builds\My house 2.txt", as the mod itself does it. A suit is only seen as suit1, suit2 and so on
        Match suit = Regex.Match(rel, @"^(Suits\\suit)\d+(\.suit)$", RegexOptions.IgnoreCase); if (suit.Success) return suit.Groups[1].Value + n + suit.Groups[2].Value;
        return Path.Combine(Path.GetDirectoryName(rel), Path.GetFileNameWithoutExtension(rel) + " " + n + Path.GetExtension(rel));
    }
    static string Unnumbered(string rel) { return Regex.Replace(Regex.Replace(rel, @"^(Suits\\suit)\d+(\.suit)$", "$1$2", RegexOptions.IgnoreCase), @" \d+(?=\\|\.[^\\.]*$|$)", "").ToLowerInvariant(); }
    static readonly string[] Made_ = { "mounter", "icons", "maplamps", "symbols" };  // folders in Rykers that are ours, or that the mod fills again by itself
    public sealed class Mine { public Item Item; public bool Made, Renamed; public string Was; }  // Made: by the player, and not only a setting or a note of the mod
    // Copies for this mods folder. Never a program, never over anything: what has a namesake here gets a number (keep both). What came along once, or was thrown away here (.old), doesn't come again.
    // have: the mod runs in this folder already, so its settings here are the newer ones
    public List<Mine> Bring(string mods, Pack k, HashSet<string> known, bool have) {
        var l = new List<Mine>(); var to = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase); var folders = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);  // to: what will lie here, by name
        try {
            var came = new HashSet<string>(Change.Before(p, mods).Where(c => c.What == Change.Own && c.State == "in").SelectMany(c => c.Lines).Select(x => x.Now + "|" + Unnumbered(x.Rel)));
            var near = new Dictionary<string, ILookup<string, string>>(StringComparer.OrdinalIgnoreCase); Func<string, string> here = rel => { string h; return to.TryGetValue(rel, out h) ? h : Quick(Path.Combine(mods, rel)); };
            var from = new List<string>(); bool amd = Rdna.Has(p, mods); foreach (string d in (amd && have ? new List<string>() : Launchers_()).Concat(amd || !have ? Rdna.Folders(p) : new List<string>()).Where(d => Directory.Exists(d) && !Files.IsLink(d) && !Same(d, mods))) if (!from.Any(x => Same(x, d))) from.Add(d);
            foreach (string old in from.OrderByDescending(d => Get(Path.Combine(d, "Rykers"), "*.txt").Select(f => File.GetLastWriteTimeUtc(f)).DefaultIfEmpty().Max())) {  // the one used last comes first
                var all = new List<string>(); foreach (string d in new[] { "Rykers", "Suits" }) { string at = Path.Combine(old, d); if (Directory.Exists(at) && !Files.IsLink(at) && !Same(at, Path.Combine(mods, d))) { all.AddRange(Directory.GetFiles(at)); foreach (string x in Dirs(at)) if (!Made_.Contains(Path.GetFileName(x), StringComparer.OrdinalIgnoreCase)) all.AddRange(Files.All(x)); } }
                string keep = Path.Combine(old, "RykersOutfits-keep.txt"); if (File.Exists(keep)) all.Add(keep); folders.Clear();
                Func<string, string> group = r => { string[] x = r.Split('\\'); return x.Length > 3 && x[0].Equals("Rykers", StringComparison.OrdinalIgnoreCase) ? string.Join("\\", x.Take(3)) : null; }; int cut = old.TrimEnd('\\').Length + 1;  // things in a folder of their own stay together
                var clash = new HashSet<string>(all.Select(f => f.Substring(cut)).Where(r => group(r) != null && Carries(r) && here(r) != Files.None && here(r) != Quick(Path.Combine(old, r))).Select(group), StringComparer.OrdinalIgnoreCase);
                foreach (string f in all) {
                    string rel = f.Substring(cut), h, top = group(rel); bool whole = top != null && clash.Contains(top); string[] part = rel.Split('\\'); bool suit = rel.EndsWith(".suit", StringComparison.OrdinalIgnoreCase);
                    if (f != keep && !Carries(rel) || !Files.SafeName(rel) || rel.Equals(@"Rykers\version.txt", StringComparison.OrdinalIgnoreCase)) continue;
                    if (k.Mod.ContainsKey(rel) && !suit || File.Exists(Path.Combine(mods, rel + ".old"))) continue;
                    bool made = part[0].Equals("Suits", StringComparison.OrdinalIgnoreCase) || part.Length > 2 && !part[1].Equals("workshop", StringComparison.OrdinalIgnoreCase) || new[] { @"Rykers\favorites.txt", @"Rykers\mydupes.txt", @"Rykers\workshop\wanted.txt" }.Contains(rel, StringComparer.OrdinalIgnoreCase);
                    string there = here(rel); if (there == "?" || there != Files.None && !made || (h = Quick(f)) == "?" || h == Files.None || known.Contains(h) || there == h && !whole || came.Contains(h + "|" + Unnumbered(rel))) continue;
                    if (made && !whole && there != h && Same_(near, mods, rel).Any(x => Quick(x) == h)) continue;  // it is here under another number already, as after going back and forth
                    string name = rel; bool ours = suit && k.Mod.ContainsKey(rel);
                    if (whole) {  // the folder gets the number
                        string as_; if (!folders.TryGetValue(top, out as_)) {
                            List<string> its = all.Select(x => x.Substring(cut)).Where(x => top.Equals(group(x), StringComparison.OrdinalIgnoreCase) && Carries(x)).ToList(); as_ = top;
                            for (int n = 2; as_ != null && (Any(Path.Combine(mods, as_)) || to.Keys.Any(x => x.StartsWith(as_ + "\\", StringComparison.OrdinalIgnoreCase))); ++n) { string at = as_; as_ = its.All(x => here(at + x.Substring(top.Length)) == Quick(Path.Combine(old, x))) ? null : top + " " + n; }  // nothing: the whole folder is here already, under that name
                            folders[top] = as_;
                        }
                        if (as_ == null) continue;
                        name = as_ + rel.Substring(top.Length);
                    } else if (there != Files.None || ours && have) {
                        if (Example(f)) continue;  // the mod's own starters: it writes them into every folder
                        int n = 2; for (; n < 1000; ++n) { name = Numbered(rel, n); if (k.Mod.ContainsKey(name)) continue; string x = here(name); if (x == h) { n = 1000; break; } if (x == Files.None) break; } if (n >= 1000) continue;
                    }
                    if (!Files.SafeName(name)) continue; to[name] = h; l.Add(new Mine { Item = new Item { Rel = name, From = f, Hash = h }, Made = made, Renamed = name != rel, Was = rel });
                }
            }
        } catch (IOException) { } catch (UnauthorizedAccessException) { }  // a folder I may not read: what is found so far
        return l;
    }
    static IEnumerable<string> Same_(Dictionary<string, ILookup<string, string>> near, string mods, string rel) {  // what lies in this mods folder under this name, with any number
        string dir = Path.GetDirectoryName(rel); ILookup<string, string> l; if (!near.TryGetValue(dir, out l)) near[dir] = l = Get(Path.Combine(mods, dir), "*").ToLookup(f => Unnumbered(Path.Combine(dir, Path.GetFileName(f)))); return l[Unnumbered(rel)];
    }
    bool Carries(string rel) { return edition.MayCarry(rel) || rel.StartsWith(@"Rykers\", StringComparison.OrdinalIgnoreCase) && new[] { ".m4a", ".flac" }.Contains(Path.GetExtension(rel).ToLowerInvariant()); }  // songs for the player's own station: no pack has such files
    static bool Any(string dir) { return Directory.Exists(dir) && (Files.IsLink(dir) || Files.All(dir).Any()); }  // empty folders are left over when something was cut off
    // The mod's starters as it writes them (0.10.0 and 0.10.1 alike): Cart, Hover Deck, Lamp Post, Ramp, Swing. Changed or saved over by the player, they are the player's. Another starter later: add its hash and keep these
    internal static readonly HashSet<string> Starters = new HashSet<string>(StringComparer.OrdinalIgnoreCase) { "99c16184843b815d59f5adf1d4bb4bcbee4ce648db838eef76d1c123f4cc3bfd", "9c8fd327190c8ff16499a131594690ff0c8553e813aa9010fd7526a1421082ed", "06b0e49fee334512a0aac87486c6665991190ca246afa8bbae2d351fc8f89442", "321a02b63c28e26497b43874ef170d0a1e2f5d1049a430f737a8b20cc78aa9a5", "1a11b68a400425451ab78344c2bd1d30364f383cd42140fef86436ba78b39349" };
    static bool Example(string f) { if (!Path.GetFileName(f).StartsWith("Example ", StringComparison.OrdinalIgnoreCase) || !File.Exists(f)) return false; try { return Starters.Contains(Files.Hash(f)); } catch (IOException) { return false; } catch (UnauthorizedAccessException) { return false; } }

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
        s.Pack = Here().Check(false);
        bool moved; string mods = s.Mods = FindMods(out moved);
        Tested t = Tested.Newest(p) ?? new Tested(); bool known = t.Serial >= 0;
        string exe = RunnerExe(mods); s.Rdna = exe != null && Rdna.Is(p, Path.GetDirectoryName(exe)); s.OtherMods = OtherOne(mods); s.Other = s.OtherMods == null ? null : Rdna.Has(p, mods) ? "Vodka" : Rdna.Name; s.Which = Which(mods, s.OtherMods);
        s.NoExe = exe == null; if (s.NoExe) s.Guess = Noted().Select(Path.GetDirectoryName).FirstOrDefault(d => HasRunner(d) && !Rdna.Is(p, d));
        s.ByLauncher = Americas(mods) && !s.Rdna;  // Americas Launcher has no button that puts Kerosene into Vodka-RDNA (READ, up to 3.5.8)
        s.Cut = mods != null && Change.IsCut(p, mods) || Change.IsCut(p, p.Pack);
        s.Have = Signed.Installed(mods);
        var saves = new Saves(p); s.SavesAt = saves.Last();
        HashSet<string> ours = Known(s.Pack); bool other = false;
        if (s.Have == new Version(0, 0, 0) && !Ours(Path.Combine(mods, "Sandbox.asi"), ours)) { s.Have = null; other = true; }  // another mod of that name
        // the note of the version is damaged, but the program itself is the one in this download
        if (s.Have == new Version(0, 0, 0) && s.Pack.Trouble == null && Files.TryHash(Path.Combine(mods, "Sandbox.asi")) == s.Pack.Mod["Sandbox.asi"]) s.Have = s.Pack.Version;

        // The runner
        s.RunnerVersion = RunnerVersion(exe);
        Row r = new Row { Name = Row.Runner }; string tried = t.Runners.Count > 0 ? " Tested: " + And(t.Runners) + "." : "";
        if (exe == null) {
            r.Mark = Mark.No; r.Text = "Not found. Press Find vodka.exe and show me where it is."; r.Button = "folder";
            if (mods != null) Add(s, "noexe", (s.Have == null ? "The folder for the mod is " : "Rykers Mod is in ") + (Same(mods, p.LarpMods) ? "the old folder larp\\mods" : "a mods folder") + ", and I see no vodka.exe that reads it. The game may start without the mod. Press Find vodka.exe and pick the one you play with.", false, "folder");
        }
        else if (s.Rdna) {
            string n = Rdna.Name + (s.RunnerVersion == "" ? "" : " " + s.RunnerVersion); bool did = known && s.RunnerVersion != "" && t.Rdna.Contains(s.RunnerVersion); r.Mark = did ? Mark.Yes : Mark.Care;
            r.Text = n + (did ? ", tested." : ". Rykers Mod wasn't tested with it yet."); if (!did) s.New.Add(n);
        }
        else if (s.RunnerVersion == "") { r.Mark = Mark.Care; r.Text = "Vodka is found, but it doesn't say which version it is." + tried; s.New.Add("This Vodka"); }
        else if (!known) { r.Mark = Mark.Care; r.Text = "Vodka " + s.RunnerVersion + ". The list of tested versions isn't here, so I can't tell if this one was tested."; s.New.Add("Vodka " + s.RunnerVersion); }
        else if (!t.Runners.Contains(s.RunnerVersion)) { r.Mark = Mark.Care; r.Text = "Vodka " + s.RunnerVersion + ", not tested with this mod yet." + tried; s.New.Add("Vodka " + s.RunnerVersion); }
        else { r.Mark = Mark.Yes; r.Text = "Vodka " + s.RunnerVersion + ", tested."; }
        string cards = exe == null ? "" : p.Cards();  // asked by the card itself: people with an NVIDIA one play with Vodka-RDNA too
        bool amdOnly = Regex.IsMatch(cards, @"\b(AMD|Radeon)\b", RegexOptions.IgnoreCase) && !Regex.IsMatch(cards, "NVIDIA|GeForce", RegexOptions.IgnoreCase);
        if (amdOnly) { r.Mark = Mark.Care; r.Text += " This PC has an AMD graphics card, and Rykers Mod wasn't tested with one yet."; s.New.Add("this AMD graphics card"); }
        s.NoMaps = exe == null ? "" : Maps(s, t, known, mods, exe, amdOnly); if (s.NoMaps != "") Add(s, "maps", s.NoMaps.Trim() + (s.NoMaps != Status.MapsMaybe ? " The rest of the mod doesn't need them." : ""), false);
        // Vodka and Vodka-RDNA both: which one it is, and that there is the other
        if (s.Other != null) {
            if (Picked(mods)) r.Text += " " + s.Other + " is on this PC too. If you play with that one, press Use " + s.Other + ".";
            else Add(s, "which", s.Which ? WhichHead + " " + WhichText : "Vodka and Vodka-RDNA are both on this PC. Rykers Mod is in " + (s.Rdna ? Rdna.Name : "Vodka") + ". Do you play with " + s.Other + "? Then press Use " + s.Other + ". If not, press Keep this Vodka.", false);
        }
        // More than one Vodka: say which one it is, and how to take the other
        List<string> others = mods == null || exe == null || s.Other != null ? new List<string>() : OtherVodkas(mods);
        if (others.Count > 0) {
            string which = Americas(mods) ? "the one that Americas Launcher starts, in " + Path.GetDirectoryName(mods) : "the one in " + Path.GetDirectoryName(mods), rest = And(others.Take(3).Select(d => (Americas(d) ? "the one that Americas Launcher starts, in " : "") + Path.GetDirectoryName(d)).ToList());
            r.Button = "folder"; if (Picked(mods)) r.Text += " This is " + which + ". Another one is " + (Americas(others[0]) ? "" : "in ") + rest + ".";
            else Add(s, "vodkas", "There " + (others.Count == 1 ? "are two Vodkas" : "are " + (others.Count + 1) + " Vodkas") + " on this PC. Rykers Mod goes into " + which + ". " + (others.Count == 1 ? "The other one has Kerosene" : "The others have Kerosene") + (Whole(mods) ? " as well: " : ": ") + rest + ". Do you play with " + (others.Count == 1 ? "that one" : "one of those") + "? Press Find vodka.exe and pick it. If not, press Keep this Vodka.", false, "folder");
        }
        s.Rows.Add(r);

        // ViceHook and Kerosene: never ours to put in or change
        Mark a, b; s.HookText = Part(mods, "ViceHook.dll", t.ViceHook, "ViceHook", out a); s.MenuText = Part(mods, "Kerosene.asi", t.Kerosene, "Kerosene", out b);
        r = new Row { Name = Row.Loader, Mark = a > b ? a : b, Text = s.HookText + ". " + s.MenuText + "." };
        if (mods == null) { r.Mark = Mark.Info; r.Text = "I look for ViceHook and Kerosene as soon as I know where vodka.exe is."; }
        else if (r.Mark == Mark.No) { r.Button = s.ByLauncher ? "launcher" : null; r.Text += s.ByLauncher ? " Your launcher puts them in." : " Kerosene's own install.bat puts them in."; }
        string drag = s.Rdna ? Path.GetDirectoryName(exe) : null;
        if (a == Mark.Care) s.New.Add("this ViceHook"); if (b == Mark.Care) s.New.Add("this Kerosene");
        s.NotTested = s.New.Count > 0; if (s.NotTested) { s.New[0] = char.ToUpperInvariant(s.New[0][0]) + s.New[0].Substring(1); s.TryKey = TryKey(exe, mods, s.RunnerVersion); s.Tried = s.TryKey != "" && memory["tried"] == s.TryKey; }
        s.Rows.Add(r);
        if (a != Mark.No && b != Mark.No && Missed(mods)) { s.Missed = true; s.Dead = Unsure() != null; }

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
        if (Left(s, ours).Count > 0) Add(s, "own", "Things you made with Rykers Mod (builds, favorites, addons, suits) are still in the folder from before. Fix copies them here, and nothing is written over.", true);
        if (s.Strays.Count > 0 && s.Have == null) Add(s, "wrong", "Rykers Mod is in a folder where the game doesn't look." + (canPut ? "" : cant), canPut);
        if (other) Add(s, "other", "There is a Sandbox.asi of another mod. Install puts ours in its place and keeps that one in Documents, GTA6 mod backups.", false);
        if (s.Marked.Count > 0) Add(s, "marked", "Windows could block " + (s.Marked.Count == 1 ? "one file" : s.Marked.Count + " files") + " of the mod, because " + (s.Marked.Count == 1 ? "it is" : "they are") + " marked as downloaded.", true);
        if (mods != null && (a == Mark.No || b == Mark.No)) Add(s, "parts", Missing(a, b) + (a == Mark.No && b == Mark.No ? " are" : " is") + " missing. " + (Elsewhere(mods) ? "There is a Kerosene on this PC, but in a folder that this game doesn't read. " : "") + Get_(s.ByLauncher, a == Mark.No && b == Mark.No, drag), false, s.ByLauncher ? "launcher" : null);
        foreach (string f in new[] { "ViceHook.dll", "Kerosene.asi" }) if (mods != null && Files.Marked(Path.Combine(mods, f))) Add(s, "theirmark", "Windows marks " + f + " as downloaded. If the game doesn't load it: right-click it, Properties, tick Unblock.", false);
        if (s.Missed && s.Have != null) Add(s, "missed", s.Dead ? DeadText : "Press Play here, not in Americas Launcher. " + (p.Americas() == null ? "Newer ones (3.4.9 and later) don't" : "Yours doesn't") + " look in the folder your Kerosene is in, so the game starts there without Rykers Mod. To make both work: press Open launcher and install Kerosene there. Then come back here and press Fix.", false, "launcher");
        if (s.Pack.Trouble != null) Add(s, "pack", s.Pack.Trouble, false);
        else if (older) Add(s, "older", "This download (" + s.Pack.Version + ") is older than the mod that is installed (" + s.Have + "). Use the app from the newest download.", false);
        if (Change.Unread(p).Count > 0) Add(s, "unread", "One of my notes in Documents, GTA6 mod backups can't be read. Playing, Install and Fix work without it. Only undoing an update may not be possible.", false);

        r = new Row { Name = "Rykers Mod" };
        if (s.Have == null) { r.Mark = Mark.Info; r.Text = "Not installed yet."; }
        else { r.Mark = s.Problems.Any(x => x.Mine && x.Id != "own") || s.Broken.Count > 0 ? Mark.Care : Mark.Yes; r.Text = (s.Have == new Version(0, 0, 0) ? "An early version is installed" : "Version " + s.Have + " is installed") + (r.Mark == Mark.Yes ? "." : ", but something is wrong with it."); }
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

    // Do maps work with this Vodka? What the drawer itself wrote counts first. Else the list: what isn't on it is off, for the drawer knows no other. Not sure: "may not", never that they work
    string Maps(Status s, Tested t, bool known, string mods, string exe, bool amd) {
        Drawer d = Drawer.Last(mods, exe); if (d != null && d.Stopped) return Status.MapsStopped; if (d != null && d.OldVodka) return Status.MapsOff; if (d != null && (d.On || d.Careful)) return d.On && d.Untested == 0 ? "" : Status.MapsMaybe;
        List<string> l = s.Rdna ? t.MapsRdna : t.Maps, tried = s.Rdna ? t.Rdna : t.Runners;
        return !known ? Status.MapsMaybe : l.Contains("*") ? !amd && tried.Contains(s.RunnerVersion) ? "" : Status.MapsMaybe : s.RunnerVersion == "" ? s.Rdna ? Status.MapsOff : Status.MapsMaybe : !l.Contains(s.RunnerVersion) ? Status.MapsOff : amd ? Status.MapsMaybe : "";
    }
    public const string Find = "Find vodka.exe";
    static void Where(Status s) { s.Head = "Where is your game?"; s.Sub = "Press the button and pick the file vodka.exe, the program that starts your GTA." + (s.Guess == null ? "" : " Is it the one in " + s.Guess + "?") + " Don't have Vodka? Then this mod can't run on this PC."; s.Word = Find; }
    static void Decide(Status s) {
        bool web = s.Offer != null && (s.Have == null || s.Offer.Version > s.Have) && (s.Pack.Version == null || s.Offer.Version > s.Pack.Version), pack = s.Pack.Trouble == null && s.Have != null && s.Pack.Version > s.Have;
        s.CanPlay = s.Have != null && !s.Cut && !s.GameRuns && !s.Busy && !s.NoExe && !s.Dead; bool parts = s.Has("parts");
        if (s.Which && s.Pack.Trouble == null) { s.Next = s.Have == null ? Step.Install : Step.Fix; s.Stuck = true; s.CanPlay = false; s.Head = WhichHead; s.Sub = WhichText; return; }
        if (s.Cut) { s.Next = Step.Fix; s.Head = "The last install didn't finish"; s.Sub = "Press Fix. Your game and your saves are fine."; }
        else if (s.Have == null && s.Has("wrong")) { s.Next = Step.Fix; s.Head = "The mod is in the wrong folder"; s.Sub = "Fix puts it where the game looks for it."; }
        else if (s.Have == null) {
            s.Next = Step.Install; s.Stuck = s.Pack.Trouble != null;
            if (s.Pack.Moved) { s.Head = "I'm not in my folder"; s.Sub = s.Pack.Trouble; }
            else if (s.Pack.Alone) { s.Head = "Unzip me first"; s.Sub = "Close this. Right-click the zip, Extract All, open the new folder and double-click " + Pack.App + "."; }
            else if (s.Stuck) { s.Head = "Something is wrong with this download"; s.Sub = s.Pack.Trouble; }
            else if (s.NoExe) Where(s);
            else if (parts) { s.Head = "Ready, but something else is missing"; s.Sub = s.Problems.First(x => x.Id == "parts").Text + " You can do that before or after you press Install."; }
            else { s.Head = "Ready to install"; s.Sub = "Your saves are copied first. Your game files are never changed." + s.NoMaps; }
        }
        else if (s.NoExe) { s.Next = Step.Fix; Where(s); }  // nothing is ready as long as nobody knows which vodka.exe reads it, and an update would go into the wrong folder too
        else if (pack || web) { s.Next = Step.Update; s.Head = "Version " + (web ? s.Offer.Version : s.Pack.Version) + " is ready"; s.Sub = "You have " + (s.Have == new Version(0, 0, 0) ? "an early version" : "" + s.Have) + ". Your saves are copied first."; }
        else if (s.Problems.Any(x => x.Mine)) { s.Next = Step.Fix; s.Head = "Something needs fixing"; s.Sub = "Press Fix. Your saves are copied first."; }
        else if (parts) { s.Next = Step.Fix; s.Head = "Something the mod needs is missing"; s.Sub = s.Problems.First(x => x.Id == "parts").Text; if (s.ByLauncher) s.Word = "Open launcher"; }
        else if (s.Broken.Count > 0 || s.Has("nowrite") || s.Has("link")) { s.Next = Step.Fix; s.Head = "Something needs fixing"; s.Sub = "The lines below say what to do."; }
        else if (s.Dead) { s.Next = Step.Fix; s.Head = "One more step in your launcher"; s.Sub = DeadText; s.Word = "Open launcher"; }
        else if (s.NotTested && !s.Tried) { s.Next = Step.Play; s.Head = (s.RunnerVersion != "" || s.Rdna) && s.New[0].StartsWith("Vodka") ? "Not tested with " + s.New[0] + " yet" : s.New[0].EndsWith("AMD graphics card") ? "Not tested with AMD cards yet" : "Not tested with this version yet"; s.Sub = "Look for a newer Rykers Mod. You can still try to play: your saves are copied first." + s.NoMaps; s.Word = "Try it anyway"; }
        else {
            int notes = s.Problems.Count(x => x.Id != "pack" && !(x.Id == "maps" && s.NotTested)) + (s.NotTested ? 1 : 0); s.Next = Step.Play; s.Head = "Ready to play" + (notes == 0 ? "" : notes == 1 ? ", with one note" : ", with " + notes + " notes");
            s.Sub = s.NotTested ? And(s.New) + (s.New.Count == 1 ? " isn't" : " aren't") + " tested yet, and you chose to try it. If the mod doesn't show up, look for a newer Rykers Mod." + s.NoMaps : notes == 0 ? "Everything is in its place." : s.Missed ? "Press Play here, not in Americas Launcher. See below why." : "You can play. See below for what is good to know.";
        }
        if (s.Word == "") s.Word = s.Next.ToString();
        if (s.Busy) { s.Stuck = true; s.Head = "Another window is at work"; s.Sub = "Rykers Mod is being installed or changed from another window. Wait until that is done: I look again by myself."; }
        if (s.Stuck || s.Word == Find) { }  // pointing at a file needs no waiting
        else if (s.GameRuns) { s.Sub = s.Next == Step.Play ? s.Loading != null ? "Don't close anything. For a minute or longer you may see nothing, or only black." : "Still black? Then it's loading: leave it open. Come back here when you have closed the game." : "The game is running. Press " + s.Word + ", and I start as soon as you close it."; if (s.Next == Step.Play) s.Head = s.Loading != null ? "Your game is still loading" : "You're playing"; }
        else if (s.Building && s.Next != Step.Play) s.Sub = "Your launcher is still updating Vodka. Press " + s.Word + ", and I start as soon as it is done.";
    }
}
