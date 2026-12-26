// Install, Update, Fix, Remove, Go back and Play. The order is always the same: wait until the game is closed, put right what was cut off, copy the saves and check the copy,
// change files (all or none), compare the saves once more.
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;

// How a piece of work talks to who started it: the window, or a script
sealed class Job {
    public Action<string> Say = s => { }; public Action<double> Progress = x => { }; public Action<string> Waiting = s => { };  // Waiting(null): it goes on
    public Func<bool> NoSaves = () => false;      // there are no saves to copy: go on all the same?
    public bool Renamed;                          // the app's file got its later name just now
    public bool Warn, Bad;                        // it worked, but there is something to look at; it is no good news
    public int WaitSeconds = -1;                  // for the game to be closed. -1: until it is
    public CancellationTokenSource Cancel = new CancellationTokenSource();
}

sealed class Work {
    readonly Place p; readonly IEdition edition; readonly Memory memory; readonly Log log; readonly Job job; public readonly Looker Looker; public Job Talk { get { return job; } }
    public Work(Place place, IEdition ed, Memory m, Log l, Job j) { p = place; edition = ed; memory = m; log = l; job = j; Looker = new Looker(p, ed, m) { Unsure = () => HowToStart().Unsure }; p.Americas = AmericasVersion; }

    void Tell(string s) { job.Say(s); log.Add(s); }
    T Alone<T>(string what, Func<T> body) {  // one at a time, also beside CHECK FOR UPDATES.cmd, which holds the same name
        bool mine = false;
        using (var m = new Mutex(false, p.Lock)) try {
            try { mine = m.WaitOne(700); } catch (AbandonedMutexException) { mine = true; }
            if (!mine) throw new Stop(3, "Another install or update of Rykers Mod is at work, in another window. Wait until it is done. Nothing was changed.");
            log.Add(what + " begins.");
            T r = body(); if (r is string) log.Good(r as string); return r;
        } catch (Exception e) {
            string why = global::Say.Why(e); log.Bad(why.EndsWith(".") ? what + ": " + why : why, e is Stop ? null : new[] { e.GetType().Name + ": " + e.Message }); if (e is Stop) throw; throw new Stop(why);
        } finally { if (mine) m.ReleaseMutex(); }
    }
    void Will(IEnumerable<Item> plan, string mods) {  // before anything is touched: what is going to happen
        int saves = new Saves(p).Count(); int[] n = Change.Count(plan, mods); var l = new List<string>();
        for (int i = 0; i < 3; ++i) if (n[i] > 0) l.Add(new[] { "add ", "replace ", "take out " }[i] + n[i] + (n[i] == 1 ? " file" : " files"));
        if (l.Count > 0) Tell("I will " + (saves > 0 ? "make sure your saves are copied (" + saves + " files), then " : "") + string.Join(", ", l) + " in your mods folder. Nothing else there is touched."); else Tell("Your mods folder is as it should be already.");
    }
    void Closed() {  // waits for the game and for the launcher's build, and goes on by itself
        var clock = Stopwatch.StartNew(); bool said = false;
        for (;;) {
            bool game = Looker.GameRuns(), build = !game && Looker.Building();
            if (!game && !build) { if (said) { job.Waiting(null); Thread.Sleep(p.Tick); if (Looker.GameRuns()) continue; } return; }
            string why = game ? "The game is running. Save and close it, and I go on by myself." : "Your launcher is still updating Vodka. When it is done, I go on by myself.";
            if (job.WaitSeconds >= 0 && clock.Elapsed.TotalSeconds >= job.WaitSeconds) throw new Stop(3, game ? "The game is running. Nothing was changed. Save, close it, then try again." : "Your launcher is still updating Vodka. Nothing was changed. Try again when it is done.");
            if (!said) { log.Add(why); job.Waiting(why); said = true; }
            if (job.Cancel.Token.WaitHandle.WaitOne(p.Tick)) throw new Stop("Stopped. Nothing was changed.");
        }
    }
    void Last() { if (Looker.GameRuns()) throw new Stop(3, "The game was started meanwhile. Close it and try again."); if (job.Cancel.IsCancellationRequested) throw new Stop("Stopped."); }
    Saves CopySaves(string why, bool ask = false) {
        job.Say("Copying your saves..."); var s = new Saves(p); int n = s.Copy(why);
        if (n > 0) job.Say("Your saves are copied and checked (" + n + " files).");
        else if (ask && !job.NoSaves()) throw new Stop(5, "I found no saves, so I stopped. Nothing was changed.");
        return s;
    }
    const string NoExe = "I can't find vodka.exe, so I don't know where your game looks for mods. Press Find vodka.exe and pick the one you play with.";
    string Mods(bool to = false) {  // to: the mod is to go in there
        Looker.MustKnow(); bool moved; string m = Looker.FindMods(out moved);
        if (m == null && Directory.Exists(p.Launcher) && Path.Combine(p.Release, "vodka.exe").Length > 259) throw new Stop("The folder that Vodka is in has a name that is too long for Windows, so I can't look into it. Nothing was changed. Move Vodka to a short place, such as C:\\Vodka, then press Find vodka.exe.");
        if (m == null) throw new Stop(5, "I can't find the mods folder. Press Find vodka.exe and show me where it is.");
        if (to && memory["mods"] == "" && Looker.RunnerExe(m) == null) throw new Stop(5, NoExe + " Nothing was changed.");
        if (!Files.CanWrite(m)) throw m.Length > 235 ? new Stop("The name of the mods folder is too long for Windows, so I can't write there. Nothing was changed. Move Vodka to a short place, such as C:\\Vodka, and try again.") : new Stop("Windows doesn't let me write in the mods folder. Nothing was changed. Press Find vodka.exe and pick one outside of Program Files, or ask who looks after this PC.");
        return m;
    }
    void Whole() { Change.Repair(p, p.Pack, job.Say); }  // also tidies: this app's own old exe can only go once it has ended

    // ---- Install, and a newer version over an older one ----
    IEnumerable<Item> Plan(Pack k, string mods, HashSet<string> known) {
        foreach (var f in k.Mod) if (!Looker.Theirs(mods, f.Key, f.Value, known)) yield return new Item { Rel = f.Key, From = k.At(f.Key), Hash = f.Value };
        // a program file of ours that this version doesn't have any more would still be loaded
        foreach (Change c in Change.Before(p, mods)) if (c.State == "in") foreach (Change.Line l in c.Lines)
            if (l.Now != Files.None && !k.Mod.ContainsKey(l.Rel) && !l.Rel.Contains("\\") && (l.Rel.EndsWith(".asi", StringComparison.OrdinalIgnoreCase) || l.Rel.EndsWith(".dll", StringComparison.OrdinalIgnoreCase)) && edition.MayCarry(l.Rel) && !Looker.Gone.Contains(l.Rel, StringComparer.OrdinalIgnoreCase) && Files.HashOrNone(Path.Combine(mods, l.Rel)) == l.Now) yield return new Item { Rel = l.Rel, From = "" };
        // pictures of the menu that we put in and that this version doesn't have any more. One the player's own PC made or changed has another hash, and stays
        var pictures = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (Change c in Change.Before(p, mods)) if (c.State == "in") foreach (Change.Line l in c.Lines)
            if (l.Now != Files.None && l.Rel.StartsWith(@"Rykers\icons\", StringComparison.OrdinalIgnoreCase) && !k.Mod.ContainsKey(l.Rel) && !pictures.Contains(l.Rel) && Files.HashOrNone(Path.Combine(mods, l.Rel)) == l.Now) { pictures.Add(l.Rel); yield return new Item { Rel = l.Rel, From = "" }; }
        // the same as files\install.ps1 (Get-Outdated): however the older version was put in, by a script or by hand
        foreach (string rel in Looker.Gone) { string at = Path.Combine(mods, rel); if (!k.Mod.ContainsKey(rel) && File.Exists(at) && Looker.Ours(at, known)) yield return new Item { Rel = rel, From = "" }; }
        string mounter = Path.Combine(mods, @"Rykers\mounter");
        if (Directory.Exists(mounter) && !Files.IsLink(mounter) && !Files.PathLink(mods, @"Rykers\mounter")) foreach (string f in Files.All(mounter)) { if (!f.EndsWith(".py", StringComparison.OrdinalIgnoreCase)) continue; string rel = f.Substring(mods.TrimEnd('\\').Length + 1); if (!k.Mod.ContainsKey(rel) && !Looker.Python(rel)) yield return new Item { Rel = rel, From = "" }; }
        foreach (string rel in Looker.StrangeIn(mods, k)) yield return new Item { Rel = rel, From = "" };
    }
    // What is there now under these names and isn't as we made it: edited, damaged, or another mod's. A copy is always kept, and the player is told
    string Kept(IEnumerable<Item> plan, string mods, HashSet<string> known) {
        var l = plan.Where(i => !i.Rel.Equals(@"Rykers\version.txt", StringComparison.OrdinalIgnoreCase)).Where(i => { string at = Path.Combine(mods, i.Rel), h = Files.TryHash(at); return h != Files.None && h != i.Hash && !known.Contains(h) && !Looker.Ours(at, known); }).Select(i => i.Rel).ToList(); return Kept(l);
    }
    static string Kept(List<string> l) { return l.Count == 0 ? "" : " " + string.Join(", ", l.Take(3)) + (l.Count > 3 ? " and " + (l.Count - 3) + " more weren't" : l.Count == 1 ? " wasn't" : " weren't") + " as we made " + (l.Count == 1 ? "it" : "them") + ". A copy of what was there is in Documents, GTA6 mod backups."; }
    string Look_(Saves s) { if (s.Untouched()) return ""; job.Warn = true; return Saves.Moved; }
    void Elsewhere(string mods, Fixed r) {  // cut off in another folder: where a second copy lay, or the runner that was used before
        foreach (string d in Change.Untidy(p)) if (!Files.SameFolder(d, mods) && !Files.SameFolder(d, p.Pack)) try { Change.Repair(p, d, x => { }); } catch (IOException) { } catch (UnauthorizedAccessException) { }
        foreach (string d in Change.Cut(p)) {
            if (Files.SameFolder(d, mods) || Files.SameFolder(d, p.Pack)) continue;
            try { Change.Repair(p, d, x => { }); if (r != null) r.Done.Add("A copy of the mod in another folder was left half changed. That is put right."); } catch (IOException e) { log.Bad("A folder that was left half changed can't be put right now. " + global::Say.Why(e)); } catch (UnauthorizedAccessException e) { log.Bad("A folder that was left half changed can't be put right now. " + global::Say.Why(e)); }
        }
    }
    string kept = "";
    // The files of a version, and the old copies that go. Announces them, copies the saves, puts all in
    int PutIn(Pack k, string mods, bool ask) {
        HashSet<string> known = Looker.KnownOf(k); string link = Looker.Linked(mods, k, known); if (link != null) throw new Stop(link + " Nothing was changed.");
        Status now = Looker.Look(null); List<Item> plan = now.Doubles.Select(d => new Item { Rel = d, From = "" }).Concat(Plan(k, mods, known)).ToList();
        List<Looker.Mine> own = OwnThings(now, mods, k, known); plan.RemoveAll(i => own.Any(o => o.Item.Rel.Equals(i.Rel, StringComparison.OrdinalIgnoreCase)));
        Will(plan, mods); Saves s = CopySaves(Saves.First, ask); BringAlong(own, mods); Tell("Putting in version " + k.Version + "."); kept = bring + Kept(plan, mods, known); Looker.Remember(k);
        int n = Change.Apply(p, plan, mods, Change.PutIn, Last, job.Progress); Version high = Signed.Number(memory["version"]); if (high == null || high < k.Version) memory["version"] = "" + k.Version;
        kept += Look_(s); return n;
    }
    // What the player made in a folder that the mod used before (Looker.Bring) is copied to where the mod is now. The first ones stay where they are
    string bring = "";
    List<Looker.Mine> OwnThings(Status s, string mods, Pack k, HashSet<string> known) { return s.Have == null || Looker.Americas(mods) ? Looker.Bring(mods, k, known, s.Have != null) : new List<Looker.Mine>(); }
    void BringAlong(List<Looker.Mine> own, string mods) {
        bring = ""; if (own.Count == 0) return;
        Tell("Your own things (builds, favorites, addons, suits) come along: " + own.Count + (own.Count == 1 ? " file." : " files.") + " They also stay where they are."); Change.Apply(p, own.Select(x => x.Item).ToList(), mods, Change.Own, Last, null);
        List<Looker.Mine> two = own.Where(x => x.Renamed).ToList(); if (two.Count == 0) return;
        bring = " " + string.Join(", ", two.Take(3).Select(x => Path.GetFileName(x.Was) + " is called " + x.Item.Rel.Substring(x.Item.Rel.IndexOf('\\') + 1) + " here")) + (two.Count > 3 ? " and " + (two.Count - 3) + " more have a new name" : "") + ", because there was another one of that name. Both are kept."
            + (two.Any(x => x.Was.Equals(@"Rykers\favorites.txt", StringComparison.OrdinalIgnoreCase)) ? " The menu goes on with the favorites that were here." : "");
        log.More("Two of one name: both are kept.", two.Select(x => "added " + Path.Combine(mods, x.Item.Rel) + ", from " + x.Item.From));
    }
    static string Need(string mods) { return string.Join(" and ", new[] { "ViceHook.dll", "Kerosene.asi" }.Where(f => !File.Exists(Path.Combine(mods, f))).Select(f => Path.GetFileNameWithoutExtension(f))); }  // what the mod can't do without, and can't bring
    string Needs(string mods) {
        string s = Need(mods); return Looker.RunnerExe(mods) == null ? NoExe : s == "" ? Looker.Look(null).Dead ? Looker.DeadText : "Press Play." : "It still needs " + s + ". " + Kerosene(mods, s.Contains(" and "));
    }
    string Kerosene(string mods, bool both) { Status now = Looker.Look(null); return Looker.Get_(now.ByLauncher, both, now.Rdna ? Path.GetDirectoryName(Looker.RunnerExe(mods)) : null); }
    public string Install() {
        return Alone("Install", () => {
            Closed(); Whole(); Pack k = Looker.Here().Check(false); if (k.Trouble != null) throw new Stop(k.Trouble);
            string mods = Mods(true); Change.Repair(p, mods, job.Say); Elsewhere(mods, null);
            Version have = Signed.Installed(mods);
            if (have != null && have > k.Version) throw new Stop("This download (" + k.Version + ") is older than the mod that is installed (" + have + "). Nothing was changed. Use the newest download.");
            Status now = Looker.Look(null); int n = PutIn(k, mods, true); TakeOutStrays(now); Remember(mods); if (now.Strays.Count > 0) kept += " A copy of the mod in another folder is taken out. It is kept in Documents, GTA6 mod backups."; Rename();
            return (n == 0 ? "Version " + k.Version + " was installed already. Nothing had to be changed." : "Rykers Mod " + k.Version + " is installed. " + Needs(mods)) + kept;
        });
    }
    // The mod is in, so from now on this app is how the game is started, and its file says so: START HERE becomes Rykers Mod. Windows lets a running program change its name.
    // Only the very file the maker signed. A file that has the later name already is left alone, but for one: this app itself from an older version, as after a newer download was unzipped
    // over the old folder. Else the player would go on opening the old one. Where Windows says no, the old name stays, and everything works under it as well
    void Rename() {
        string from = Path.Combine(p.Pack, Pack.App + ".exe"), to = Path.Combine(p.Pack, Pack.Later + ".exe"), aside = to + Change.Old;
        try {
            if (Change.IsCut(p, p.Pack)) return;  // Fix first puts that right
            foreach (string f in new[] { from, to }) Files.TryRemove(f + Change.Old);  // the app from before its Update, once that has ended
            Pack k = Pack.Open(p.Pack, p.Key, edition); if (k.Trouble != null) return; Looker.RememberApp(k); List<string> apps = k.Apps(); if (!apps.Contains(Pack.App) || apps.Contains(Pack.Later)) return;
            bool was = File.Exists(to);
            if (was && !Looker.OlderApp(k, to)) { log.Add(Looker.NewerApp(k, to) ? "The " + Pack.Later + " in this folder is newer than " + Pack.App + ", so I leave it." : "There is another file called " + Pack.Later + " in this folder. I leave it, and this app's file keeps its name."); return; }
            if (was) Files.Move(to, aside);  // also while it runs
            try { Files.Move(from, to); } catch (Exception) { if (was) Files.Move(aside, to); throw; }
            job.Renamed = true; log.More(was ? "The older " + Pack.Later + " in this folder is replaced by the one from version " + k.Version + "." : "This app's file is called " + Pack.Later + " now, because it also starts your game.", new[] { "took out " + from, (was ? "replaced " : "added ") + to });
            Files.TryRemove(aside);  // still open in another window: it goes the next time
        } catch (Exception) { log.Add("This app's file keeps the name it has."); }  // whatever it was: a name is no reason to call an install that worked a failure
    }
    void Remember(string mods) { if (!Looker.FoundByItself(mods)) memory["mods"] = mods; }

    // ---- Update ----
    public Offer LookForUpdate() { return new Web(p, edition, job.Cancel.Token).Look(); }  // from what the maker signed only
    public const string NoAddress = "Updates come from the page where you got this download. Get the newest one there, unzip it, and start the app in it.";
    public string Update() {
        return Alone("Update", () => {
            Pack here = Looker.Here().Check(false); bool moved; string at = Looker.FindMods(out moved); Version have = Signed.Installed(at);
            if (at != null && have == null && !Change.IsCut(p, at)) throw new Stop("Rykers Mod isn't installed yet. Press Install first.");
            if (p.Site == "") { if (here.Trouble == null && have != null && here.Version > have) return null; if (at == null) throw new Stop(5, "I can't find the mods folder. Press Find vodka.exe and show me where it is."); return NoAddress; }
            Tell("Asking " + new Uri(p.Site).Host + " for a newer version. Nothing about you or this PC is sent."); Offer o = LookForUpdate();
            bool localNewer = here.Trouble == null && have != null && here.Version != null && here.Version > have;
            if (o == null || have != null && o.Version <= have) { if (localNewer) return null; if (have != null) Rename(); return "You have the newest version (" + have + ")."; }
            if (localNewer && here.Version >= o.Version) return null;  // the download here is as new as or newer than the website's: install it instead of fetching an older one
            if (have == new Version(0, 0, 0)) {  // the note of the version is damaged or was never there. An old update, signed long ago, must not pass for a new one
                Version high = Signed.Number(memory["version"]); if (here.Trouble == null && (high == null || here.Version > high)) high = here.Version;
                if (high != null && o.Version <= high) throw new Stop("The website has version " + o.Version + ", and you had " + high + " already, so I leave it. Nothing was changed. Press Fix to put your version right.");
            }
            if (have != null && have < o.Minimum) throw new Stop("From your version this one can't go in by itself. Get the whole download from the page where you got this one.");
            Closed(); Whole(); string mods = Mods(true); Change.Repair(p, mods, job.Say);
            foreach (string old in Directory.Exists(p.Temp) ? Directory.GetDirectories(p.Temp, "rykers-update-*") : new string[0]) Files.TryRemoveFolder(old);
            string work = Path.Combine(p.Temp, "rykers-update-" + Guid.NewGuid().ToString("N").Substring(0, 12));
            try {
                Tell("Downloading version " + o.Version + " (" + (o.Size / 1048576.0).ToString("n1", System.Globalization.CultureInfo.InvariantCulture) + " MB).");
                Pack k = new Web(p, edition, job.Cancel.Token).Fetch(o, work, job.Progress); log.Good("Checked: the download is, byte for byte, what the maker signed.");
                Closed(); PutIn(k, mods, true); Remember(mods);
                if (Signed.Installed(mods) != o.Version) throw new Stop("The new version went in, but the mods folder doesn't say so. Please tell us: Report a bug.");
                string folder = "";
                try { Tell("Renewing the folder this app is in."); Renew(k); } catch (Exception e) { log.Bad("The folder this app is in couldn't be renewed. " + global::Say.Why(e)); folder = here.Moved ? " But I'm not in my folder, so I couldn't renew it. " + Pack.PutBack + " And get the whole new download before you press Fix." : " The folder you started this app from couldn't be renewed: get the whole new download before you press Fix."; }
                Rename(); return "Version " + o.Version + " is installed. " + Needs(mods) + kept + folder;
            } finally { Files.TryRemoveFolder(work); }
        }) ?? Install();
    }
    void Renew(Pack k) {  // the folder this app came in, so Fix has the right files from now on. This running exe can change its name, so it can be renewed too
        Pack old = Pack.Open(p.Pack, p.Key, edition);
        if (old.Version == null) throw new Stop("This isn't the folder of a download.");  // the exe alone on somebody's desktop: no files are strewn there
        if (!Files.CanWrite(p.Pack)) throw new Stop("It can't be written to.");
        List<string> apps = old.Apps(); if (!apps.Contains(Pack.Later) && Looker.OlderApp(k, Path.Combine(p.Pack, Pack.Later + ".exe"))) apps.Insert(0, Pack.Later);  // also an older one of ours, that the folder's own list doesn't name any more
        if (apps.Count == 0 || File.Exists(Path.Combine(p.Pack, Pack.App + ".exe"))) apps = apps.Union(new[] { Pack.App }).ToList();  // the app is renewed under the name it has here
        var plan = k.Mod.Select(f => new Item { Rel = Pack.Put + "\\" + f.Key, From = k.At(f.Key), Hash = f.Value }).Concat(k.Rest.SelectMany(f => (Pack.IsApp(f.Key) ? apps.Select(a => a + ".exe") : new[] { f.Key }).Select(rel => new Item { Rel = rel, From = k.Found(f.Key), Hash = f.Value }))).OrderBy(i => i.Rel.EndsWith(".exe", StringComparison.OrdinalIgnoreCase)).ToList();  // this app itself last
        foreach (string f in new[] { @"files\pack.signed", @"files\tested.signed" }) if (File.Exists(Path.Combine(k.Root, f))) plan.Insert(0, new Item { Rel = f, From = Path.Combine(k.Root, f), Hash = Files.Hash(Path.Combine(k.Root, f)) });
        Change.Apply(p, plan, p.Pack, Change.Renewing, null, null);
    }

    // ---- Fix ----
    // What the mod wrote for itself while it ran, and can write again: the map drawer's log and marks, and where a map's lamps are out of sight. Only plain files with our names, never through a link
    static string Temp(string mods) {
#if TEST
        return Path.Combine(mods, "temp");  // never this PC's own
#else
        return Path.GetTempPath();
#endif
    }
    // Maps rest for some starts, because the game stopped early (the map drawer's own note, "wait 5 0 0"): the player asks for them, so that note goes. It is left alone while nothing rests: it also says what ran well here.
    // What the drawer noted of a Vodka it wasn't tested with stays too: the button in the game is for that
    static bool Rested(string mods) {
        var all = new[] { mods, Temp(mods) }.Select(d => Path.Combine(d, "RykersMapDraw.start")).ToList(); bool rests = false, gone = true;
        foreach (string f in all) try { rests |= File.Exists(f) && !Files.IsLink(f) && new FileInfo(f).Length < 4096 && Regex.IsMatch(File.ReadAllText(f), @"^RykersMapDraw [\d.]+\r?\n(?:.*\n)*?wait (?:\d+ )*[1-9]"); } catch (IOException) { } catch (UnauthorizedAccessException) { }
        if (!rests) return false;
        foreach (string f in all) try { if (File.Exists(f) && !Files.IsLink(f)) { File.SetAttributes(f, FileAttributes.Normal); File.Delete(f); } } catch (IOException) { gone = false; } catch (UnauthorizedAccessException) { gone = false; }
        return gone;
    }
    static void Notes(string mods) {
        string temp = Temp(mods);
        var all = new List<string>(); foreach (string end in new[] { "log", "1.log", "2.log", "drawing", "start", "other.drawing", "other.start" }) foreach (string d in new[] { mods, temp }) all.Add(Path.Combine(d, "RykersMapDraw." + end));
        string lamps = Path.Combine(mods, @"Rykers\maplamps"); try { if (Directory.Exists(lamps) && !Files.IsLink(Path.Combine(mods, "Rykers")) && !Files.IsLink(lamps)) all.AddRange(Directory.GetFiles(lamps, "*.txt").Where(f => { string l = File.ReadLines(f).FirstOrDefault(); return l != null && l.StartsWith("RYKERS LAMPS "); })); } catch (IOException) { } catch (UnauthorizedAccessException) { }
        foreach (string f in all) try { if (File.Exists(f) && !Files.IsLink(f)) { File.SetAttributes(f, FileAttributes.Normal); File.Delete(f); } } catch (IOException) { } catch (UnauthorizedAccessException) { }
    }
    void TakeOutStrays(Status s) {
        foreach (Stray x in s.Strays) {
            log.Add("Taking out a copy of the mod in another folder: " + x.Folder); Change.Apply(p, x.Files.Select(f => new Item { Rel = f, From = "" }).ToList(), x.Folder, Change.Second, Last, null);
        }
    }
    public sealed class Fixed { public List<string> Done = new List<string>(), Left = new List<string>(); public bool Launcher, Dead, OnlyNew; public string Need = ""; }  // OnlyNew: our files are fine, but something of others isn't tested yet
    public Fixed Fix() {
        return Alone("Fix", () => {
            var r = new Fixed(); Closed();
            if (Change.IsCut(p, p.Pack)) { Change.Repair(p, p.Pack, job.Say); r.Done.Add("I finished tidying this app's own folder."); } else Change.Repair(p, p.Pack, x => { });
            string mods = Mods();
            if (Change.IsCut(p, mods)) { Change.Repair(p, mods, job.Say); r.Done.Add("What was cut off halfway is put right."); }
            else Change.Repair(p, mods, x => { });
            Elsewhere(mods, r);
            Status s = Looker.Look(null); bool canPut = s.Pack.Trouble == null && !s.Has("link") && !(s.Have != null && s.Pack.Version < s.Have);
            bool put = canPut && (s.Broken.Count > 0 || s.Has("wrong")), any = put || s.Doubles.Count > 0 || s.Strange.Count > 0 || s.Strays.Count > 0 && s.Have != null || s.Marked.Count > 0 || s.Has("own");
            if (any) {
                var plan = s.Doubles.Concat(s.Strange).Select(d => new Item { Rel = d, From = "" }).ToList();
                if (put && s.Have != null && s.Pack.Version == s.Have) plan.AddRange(s.Broken.Select(f => new Item { Rel = f, From = s.Pack.At(f), Hash = s.Pack.Mod[f] }));
                Saves saves = null; if (put && plan.All(i => i.From == "")) PutIn(s.Pack, mods, false); else { if (plan.Count > 0) Will(plan, mods); saves = CopySaves("before a fix"); }
                if (saves == null) { r.Done.Add("Rykers Mod " + s.Pack.Version + " is in the right folder now." + kept); Remember(mods); }
                else if (plan.Count > 0) {
                    string was = Kept(plan, mods, Looker.KnownOf(s.Pack)); Change.Apply(p, plan, mods, Change.Fixing, Last, job.Progress);
                    int back = plan.Count(i => i.From != ""); if (back > 0) r.Done.Add(back == 1 ? "One file of the mod is put back." : back + " files of the mod are put back.");
                    if (s.Strange.Count > 0) r.Done.Add((s.Strange.Count == 1 ? "A strange program file is" : s.Strange.Count + " strange program files are") + " taken out. " + (s.Strange.Count == 1 ? "It is" : "They are") + " kept in Documents, GTA6 mod backups.");
                    if (s.Doubles.Count > 0) r.Done.Add(s.Doubles.Count == 1 ? "An old copy of the mod is taken out." : s.Doubles.Count + " old copies of the mod are taken out."); if (was != "") r.Done.Add(was.Trim());
                }
                if (saves != null && s.Has("own")) { List<Looker.Mine> own = Looker.Left(s, Looker.KnownOf(s.Pack)); BringAlong(own, mods); if (own.Count > 0) r.Done.Add("What you made in the folder from before is here now as well: " + own.Count + (own.Count == 1 ? " file." : " files.") + bring); }
                if (s.Strays.Count > 0 && (s.Have != null || put)) { TakeOutStrays(s); r.Done.Add("The copy of the mod in another folder is taken out. It is kept in Documents, GTA6 mod backups."); }
                if (s.Marked.Count > 0) log.More("Taking Windows' \"downloaded\" mark off files that are, byte for byte, what the maker signed.", s.Marked.Select(f => "unmarked " + Path.Combine(mods, f)));
                int marked = s.Marked.Count(f => Files.Unmark(Path.Combine(mods, f)));  // only files that are, byte for byte, what the maker signed
                if (marked > 0) r.Done.Add("Windows won't block the mod's files any more.");
                if (saves != null) { string moved = Look_(saves); if (moved != "") r.Done.Add(moved.Trim()); }
            }
            if ((s.Have != null || put) && Rested(mods)) r.Done.Add("Maps were off because the game stopped early. They are back when you start the game.");
            Status after = Looker.Look(null);
            foreach (Problem x in after.Problems.Where(x => x.Mine).ToList()) if (edition.Fix(p, x, job)) r.Done.Add(x.Text);
            after = Looker.Look(null);
            r.Left.AddRange(after.Problems.Where(x => x.Id != "maps").Select(x => x.Text)); r.Dead = after.Has("missed") && after.Dead; r.Launcher = after.Has("parts") && after.ByLauncher || r.Dead; if (r.Launcher) r.Need = r.Dead ? "Kerosene" : Need(mods); r.OnlyNew = after.NotTested && r.Left.Count == 0;
            r.Left.AddRange(after.Problems.Where(x => x.Id == "maps").Select(x => x.Text));  // said, but nothing that a second Fix could put right
            if (after.NotTested) foreach (Row w in after.Rows.Where(w => w.Mark == Mark.Care && (w.Name == Row.Runner || w.Name == Row.Loader))) r.Left.Add(w.Text + " If the mod doesn't show up, look for a newer Rykers Mod.");
            if (after.Have != null) Rename();
            foreach (string x in r.Done) log.Good(x); foreach (string x in r.Left) log.Bad(x);
            if (r.Left.Count == 0) log.Good(r.Done.Count == 0 ? "Nothing is wrong." : "Fix is done. Nothing is wrong any more."); return r;
        });
    }

    // ---- Remove, and the version before ----
    public string Remove() {
        return Alone("Remove", () => {
            Closed(); Whole(); string mods = Mods(); Change.Repair(p, mods, job.Say); Elsewhere(mods, null);
            Status s = Looker.Look(null); HashSet<string> known = Looker.KnownOf(s.Pack);
            var rels = new HashSet<string>(s.Pack.Mod.Keys.Concat(Change.Before(p, mods).Where(c => c.What != Change.Own).SelectMany(c => c.Lines).Select(l => l.Rel)).Where(r => edition.MayCarry(r)), StringComparer.OrdinalIgnoreCase); rels.UnionWith(s.Doubles);
            string main = Path.Combine(mods, "Sandbox.asi"), note = Path.Combine(mods, @"Rykers\version.txt"); bool ours = File.Exists(main) && Looker.Ours(main, known), theirs = File.Exists(main) && !ours; if (theirs) rels.Remove("Sandbox.asi");  // anybody could have a file of that name
            if (ours || s.Have != null) rels.UnionWith(new[] { "SandboxSaves.dll", "SandboxInput.dll", "RykersOutfits.asi", "RykersMapDraw.dll", @"Rykers\version.txt" }.Concat(Looker.Gone).Concat(theirs ? new string[0] : new[] { "Sandbox.asi" }));
            // a program file goes by its name; anything else only if it is, byte for byte, one we put in: what the user made or changed stays
            var data = p.DataPlaces(); var plan = rels.Where(r => !Change.KeepOut(r)).Where(r => File.Exists(Path.Combine(mods, r)) && ((ours || s.Have != null) && !r.Contains("\\") || r.Equals(@"Rykers\version.txt", StringComparison.OrdinalIgnoreCase) && Signed.Number(File.ReadAllText(note).Trim()) != null || known.Contains(Files.TryHash(Path.Combine(mods, r))))).Where(r => !Files.InSaves(data, Path.GetDirectoryName(Path.Combine(mods, r))) && !Files.PathLink(mods, r)).Select(r => new Item { Rel = r, From = "" }).ToList(); string kept = Kept(plan, mods, known);
            Change first = null; foreach (Change c in Change.Before(p, mods)) if (first == null && c.State == "in" && c.What == Change.PutIn) foreach (Change.Line l in c.Lines) if (l.Rel.Equals("Sandbox.asi", StringComparison.OrdinalIgnoreCase) && l.Was != Files.None && !Looker.Ours(Path.Combine(c.Folder, "files", l.Rel), known) && File.Exists(Path.Combine(c.Folder, "files", l.Rel))) first = c;
            if (first != null) kept += " There was another Sandbox.asi before ours. It is kept in Documents, GTA6 mod backups, " + Path.GetFileName(first.Folder) + "."; if (theirs) kept += " The Sandbox.asi that is there now isn't ours, so I left it.";
            if (plan.Count > 0) Will(plan, mods); Saves saves = CopySaves("before taking Rykers Mod out"); job.Say("Taking the mod out..."); int n = Change.Apply(p, plan, mods, Change.TakingOut, Last, null);
            if (ours || s.Have != null) Notes(mods);
            TakeOutStrays(s); kept += Look_(saves);
            string tools = Path.Combine(mods, @"Rykers\mounter"); string[] below = Directory.Exists(tools) && !Files.IsLink(tools) && !Files.PathLink(mods, @"Rykers\mounter") ? Files.Dirs(tools).OrderByDescending(d => d.Length).Select(d => d.Substring(mods.TrimEnd('\\').Length + 1)).ToArray() : new string[0];  // the deepest first
            foreach (string d in below.Concat(new[] { @"Rykers\mounter", @"Rykers\icons", @"Rykers\maplamps", "Rykers", "Suits" })) try { string at = Path.Combine(mods, d); if (Directory.Exists(at) && !Files.IsLink(at) && !Files.PathLink(mods, d) && !Directory.EnumerateFileSystemEntries(at).Any()) Directory.Delete(at); } catch (IOException) { } catch (UnauthorizedAccessException) { }
            if (s.OtherMods != null && Signed.Installed(s.OtherMods) != null && Looker.Ours(Path.Combine(s.OtherMods, "Sandbox.asi"), known)) kept += " It is still in " + s.Other + ", which I left alone. To take it out there, press Use " + s.Other + ", then Remove.";
            if (n == 0) return "Rykers Mod wasn't installed. Nothing had to be changed." + kept;
            return "Rykers Mod is removed. Your saves are untouched" + (Directory.Exists(Path.Combine(mods, "Rykers")) ? ", and what you made yourself is still in mods\\Rykers." : ".") + kept;
        });
    }
    public string GoBack() {
        return Alone("Undo", () => {
            Closed(); Whole(); string mods = Mods();
            if (Change.Repair(p, mods, job.Say)) { Version v = Signed.Installed(mods); return v == null ? "Done: Rykers Mod is removed again, as it was before." : "Done: the version from before is installed again."; }  // that was the way back already. A second step would go one version too far
            if (Change.BackTo(p, mods) == null) throw new Stop("There is no update to undo, or my notes about it can't be read or don't fit together. Nothing was changed. For another version, get its download and press Install there.");
            HashSet<string> known = Looker.KnownOf(Pack.Open(p.Pack, p.Key, edition)); var own = new List<string>(); var other = new List<string>();
            Func<string, bool> theirs = rel => {  // a suit the player painted under one of our names stays, as it does in an update
                string h = Files.TryHash(Path.Combine(mods, rel)); if (h == Files.None || known.Contains(h) || rel.Equals(@"Rykers\version.txt", StringComparison.OrdinalIgnoreCase) || Looker.Ours(Path.Combine(mods, rel), known)) return false;
                bool suit = rel.EndsWith(".suit", StringComparison.OrdinalIgnoreCase); (suit ? own : other).Add(rel); return suit;
            };
            Saves s = CopySaves("before going back"); Tell("Putting the version from before back."); Change.GoBack(p, mods, Last, theirs); kept = (own.Count > 0 ? " Your own " + string.Join(", ", own.Select(x => Path.GetFileName(x))) + (own.Count == 1 ? " stays." : " stay.") : "") + Kept(other) + Look_(s);
            Version now = Signed.Installed(mods);
            return (now == null ? "Done: Rykers Mod is removed again, as it was before." : now == new Version(0, 0, 0) ? "Done: the version from before is installed again." : "Done: version " + now + " is installed again.") + kept;
        });
    }
    public string CopySavesNow() { return Alone("Copy saves", () => { int n = new Saves(p).Copy("by hand", true); return n == 0 ? "I found no saves." : "Your saves are copied and checked (" + n + " files)."; }); }

    // ---- Play ----
    public const string Starting = "Your game is starting", InLauncher = "Now press Play in your launcher", Yourself = "Now start the game the way you always do";  // what Play ends with: the heading of the page after it
    public sealed class Start { public string Exe, Title, Console, Folder; public SortedDictionary<string, string> Env; public string Unsure; }
    public Start HowToStart() {  // as pack\files\play.ps1 does it. Not sure of everything: the launcher starts it
        var s = new Start { Exe = Path.Combine(p.Release, "vodka.exe"), Folder = p.Release }; bool moved; string mods = Looker.FindMods(out moved), json = p.Settings;
        s.Title = Json(json, "GameExe"); if (s.Title == "") { string f = Json(json, "GameFolder"); if (f != "") s.Title = Path.Combine(f, "game_scarlett_master.exe"); }
        s.Console = Regex.IsMatch(json, "\"ConsoleMode\"\\s*:\\s*\\{[^}]*\"vodka\"\\s*:\\s*\"s\"") ? "series-s" : "series-x";
        if (Rdna.Has(p, mods)) { s.Unsure = "this is Vodka-RDNA, and only the launcher knows how it wants to be started"; return s; }
        if (mods == null || !Files.SameFolder(mods, p.LarpMods) && !Files.SameFolder(mods, Path.Combine(p.Release, "mods"))) { s.Unsure = "the mod is beside another vodka.exe"; return s; }
        if (!File.Exists(s.Exe)) { s.Unsure = "vodka.exe isn't where Americas Launcher puts it"; return s; }
        if (s.Title == "" || s.Title.Contains("\"") || !File.Exists(s.Title)) { s.Unsure = "I don't know where the game is"; return s; }
        s.Env = new SortedDictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        foreach (System.Collections.DictionaryEntry e in Environment.GetEnvironmentVariables()) if (!((string)e.Key).StartsWith("LARP_", StringComparison.OrdinalIgnoreCase)) s.Env[(string)e.Key] = (string)e.Value;
        s.Env["LARP_NO_MODS"] = "0"; s.Env["LARP_MODS_DIR"] = mods;
        if (new Saves(p).Elsewhere()) { s.Unsure = "your saves are in another place than the one the runner looks in now"; return s; }  // the launcher knows its own settings best
        foreach (string x in new[] { "data", "cache" }) { string at = SavePlaces.Find(p, s.Exe, x)[0]; if (!Files.SameFolder(at, Path.Combine(p.Larp, x))) s.Env["LARP_" + x.ToUpperInvariant() + "_DIR"] = at; }  // the saves and the cache the player's launcher uses
        foreach (var x in new[] { new[] { "LARP_MFG_UNLOCKER", @"mfg\MFGUnlocker.dll" }, new[] { "LARP_DLSS_PATH", "dlss" }, new[] { "LARP_STREAMLINE_DIR", "streamline" }, new[] { "LARP_FSR_PATH", "fsr" }, new[] { "LARP_XESS_PATH", "xess" } }) {
            string at = Path.Combine(p.Release, x[1]); if (File.Exists(at) || Directory.Exists(at)) s.Env[x[0]] = at;
        }
        foreach (string[] x in SavePlaces.Picture(p)) s.Env[x[0]] = x[1];
        return s;
    }
    internal static string Json(string s, string name) {  // one text out of the launcher's settings, by hand: this small, no library is needed
        Match m = Regex.Match(s, "\"" + name + "\"\\s*:\\s*\"((?:[^\"\\\\]|\\\\.)*)\"");
        return m.Success ? Regex.Replace(m.Groups[1].Value, @"\\(u([0-9A-Fa-f]{4})|.)", x => x.Groups[2].Success ? ((char)Convert.ToInt32(x.Groups[2].Value, 16)).ToString() : x.Groups[1].Value == "n" ? "\n" : x.Groups[1].Value == "t" ? "\t" : x.Groups[1].Value) : "";
    }
    public string Play() {
        return Alone("Play", () => {
            if (Looker.GameRuns()) throw new Stop(3, "The game is already running.");
            bool moved; string mods = Looker.FindMods(out moved);
            Looker.MustKnow(); if (mods != null && Change.IsCut(p, mods)) throw new Stop("The last install didn't finish. Press Fix first, then Play.");
            if (Signed.Installed(mods) == null) throw new Stop("Rykers Mod isn't installed yet. Press Install first.");
            if (Looker.RunnerExe(mods) == null) throw new Stop(5, NoExe);
            Start s = HowToStart(); if (s.Unsure != null && Looker.Missed(mods)) throw new Stop(5, Looker.DeadText);
            job.Say("Copying your saves..."); new Saves(p).Copy("before playing"); Rename();  // here too: whoever comes from 0.10.0 has the new app from its Update, still under the old name
            if (s.Unsure != null) { log.Add("The launcher has to start the game, because " + s.Unsure + "."); if (mods != null) StartWorkshop(mods, "-Game " + string.Join(",", p.Game)); return OpenLauncher() ? InLauncher : Yourself; }
            var picture = SavePlaces.Picture(p); if (picture.Count > 0) log.Add("With the picture you set in your launcher: " + string.Join(", ", picture.Select(x => x[2] + " " + x[1])) + ".");
            Tell("Starting the game."); int pid = Run(s); StartWorkshop(mods, "-Until " + pid); return Starting;
        });
    }
    // The game gets its own log file and no window of ours, so this app may be closed while it runs
    // The helper of the tab Workshop: plain PowerShell from this download, outside the game. It gets the addons picked there and ends with the game. Only the very file the
    // maker signed is started. Whatever goes wrong with it, the game runs all the same, and the tab says that there is no helper
    void StartWorkshop(string mods, string with) {
        const string rel = @"files\workshop-sync.ps1"; string file = Path.Combine(p.Pack, rel), want;
        try {
            Pack k = Pack.Open(p.Pack, p.Key, edition);
            if (k.Trouble != null || !k.Rest.TryGetValue(rel, out want)) { log.Add("The Workshop has no helper in this download, so nothing is downloaded there."); return; }
            if (Files.TryHash(file) != want) { log.Bad("The Workshop helper (" + rel + ") isn't the one of this download, so it isn't started. Unzip the download again."); return; }
            string logs = Path.Combine(p.Larp, "rykers-logs"), shell = Path.Combine(Environment.SystemDirectory, @"WindowsPowerShell\v1.0\powershell.exe"); Directory.CreateDirectory(logs);
            string words = "-NoProfile -ExecutionPolicy Bypass -File \"" + file + "\" -Mods \"" + mods.TrimEnd('\\') + "\" -Watch " + with;
#if TEST
            File.AppendAllText(Path.Combine(p.Own, "..", "..", "helper.txt"), words + "\r\n");
#else
            using (Process.Start(new ProcessStartInfo(shell, words) { UseShellExecute = false, CreateNoWindow = true, WorkingDirectory = logs })) { }
#endif
            log.Add("The Workshop helper runs with the game: it gets the addons you pick in the tab Workshop.");
        } catch (Exception e) { if (!(e is IOException || e is UnauthorizedAccessException || e is Win32Exception || e is InvalidOperationException)) throw; log.Bad("The Workshop helper couldn't start: " + e.Message); }
    }
    int Run(Start s) {
        string logs = Path.Combine(p.Larp, "rykers-logs"); Directory.CreateDirectory(logs);
        var inherit = new Native.Security { Length = Marshal.SizeOf(typeof(Native.Security)), Inherit = 1 }; var info = new Native.StartInfo(); info.Size = Marshal.SizeOf(typeof(Native.StartInfo)); info.Flags = 0x100;
        info.Out = Native.CreateFileW(Path.Combine(logs, "vodka.log"), 0x40000000, 3, ref inherit, 2, 0x80, IntPtr.Zero); info.Err = Native.CreateFileW(Path.Combine(logs, "vodka.log.err"), 0x40000000, 3, ref inherit, 2, 0x80, IntPtr.Zero);
        info.In = Native.CreateFileW("NUL", 0x80000000, 3, ref inherit, 3, 0x80, IntPtr.Zero);
        var env = new StringBuilder(); foreach (var e in s.Env) env.Append(e.Key).Append('=').Append(e.Value).Append('\0'); env.Append('\0');
        IntPtr block = Marshal.StringToHGlobalUni(env.ToString()); Native.ProcessInfo pi = new Native.ProcessInfo();
        try {
            var line = new StringBuilder("\"" + s.Exe + "\" run \"" + s.Title + "\" --execute --console " + s.Console);
            if (!Native.CreateProcessW(s.Exe, line, IntPtr.Zero, IntPtr.Zero, true, 0x08000400, block, s.Folder, ref info, out pi)) { int n = Marshal.GetLastWin32Error(); log.Bad("Windows didn't start it: " + new Win32Exception(n).Message); throw new Stop("Windows couldn't start the game (number " + n + "). Your saves are copied. Start it from your launcher: the mod is installed."); }
            return pi.Pid;
        } finally { Marshal.FreeHGlobal(block); foreach (IntPtr h in new[] { info.Out, info.Err, info.In, pi.Process, pi.Thread }) if (h != IntPtr.Zero && h != new IntPtr(-1)) Native.CloseHandle(h); }
    }

    // ---- The launcher that is on the PC already. Never downloaded, and no address of one is in here ----
    static bool LooksRight(string exe) { return exe != "" && exe.EndsWith(".exe", StringComparison.OrdinalIgnoreCase) && Path.GetFileName(exe).IndexOf("launcher", StringComparison.OrdinalIgnoreCase) >= 0 && File.Exists(exe); }
    // Which launcher belongs to this Vodka. What Americas Launcher starts is opened with that one: only it has the button for Kerosene, and its settings count. The vodka-launcher.exe that lies
    // beside every downloaded vodka.exe would be a dead end there. A Vodka of the player's own has just that one, and Americas Launcher would start another Vodka
    const int Any_ = 0, Americas_ = 1, Own_ = 2;
    int Kind(string mods, string exe) { return Looker.Americas(mods) ? Americas_ : mods != null && exe != null && !Files.SameFolder(Path.GetDirectoryName(exe), p.Release) ? Own_ : Any_; }
    static bool Fits(string exe, int kind) { string f = Path.GetFileName(exe); return kind == Any_ || (kind == Americas_ ? !f.Equals("vodka-launcher.exe", StringComparison.OrdinalIgnoreCase) : f.IndexOf("america", StringComparison.OrdinalIgnoreCase) < 0); }
    public string NotThis(string exe) {  // why the picked file can't be the launcher
        bool moved; string mods = Looker.FindMods(out moved); int kind = Kind(mods, Looker.RunnerExe(mods));
        return !LooksRight(exe) || Fits(exe, kind) ? "That doesn't look like a launcher." : kind == Americas_ ? "That is Vodka's own launcher. It has no button for Kerosene. Your Vodka comes from Americas Launcher: pick AmericasLauncher.exe." : "That is Americas Launcher. It starts another Vodka than the one you picked.";
    }
    public string FindLauncher() {
        bool moved; string mods = Looker.FindMods(out moved), exe = Looker.RunnerExe(mods); int kind = Kind(mods, exe);
        if (kind == Own_) { string own = Path.Combine(Path.GetDirectoryName(exe), "vodka-launcher.exe"); if (File.Exists(own)) return own; }
        return Launchers().FirstOrDefault(f => Fits(f, kind));
    }
    IEnumerable<string> Launchers() {  // every launcher that can be found: the one picked by hand, one that runs, and where shortcuts lead
        if (LooksRight(memory["launcher"])) yield return memory["launcher"];
#if !TEST
        foreach (Process x in Process.GetProcessesByName("AmericasLauncher")) { string at = null; using (x) try { at = x.MainModule.FileName; } catch (Win32Exception) { } catch (InvalidOperationException) { } catch (NullReferenceException) { } if (at != null && LooksRight(at)) yield return at; }
#endif
        foreach (string d in p.Links) {
            string[] l; try { l = Directory.Exists(d) ? Directory.GetFiles(d, "*.lnk", SearchOption.AllDirectories) : new string[0]; } catch (IOException) { continue; } catch (UnauthorizedAccessException) { continue; }
            foreach (string f in l.Where(f => Regex.IsMatch(Path.GetFileName(f), @"(americas?|vodka).*launcher", RegexOptions.IgnoreCase))) { string to = Target(f); if (LooksRight(to)) yield return to; }
        }
    }
    Version AmericasVersion() {  // of the Americas Launcher on this PC. Where it is, is looked up once in a while only: reading shortcuts takes long
#if TEST
        string said = Path.Combine(p.Own, "..", "..", "launcher-version.txt"); if (File.Exists(said)) return Version.Parse(File.ReadAllText(said));
#endif
        if (p.AmericasExe == null || !File.Exists(p.AmericasExe)) {
            p.AmericasExe = null; if (DateTime.UtcNow < p.AmericasNext) return null; p.AmericasNext = DateTime.UtcNow.AddSeconds(30);
            p.AmericasExe = Launchers().FirstOrDefault(f => Path.GetFileName(f).IndexOf("america", StringComparison.OrdinalIgnoreCase) >= 0); if (p.AmericasExe == null) return null;
        }
        try { FileVersionInfo v = FileVersionInfo.GetVersionInfo(p.AmericasExe); return v.FileMajorPart + v.FileMinorPart + v.FileBuildPart == 0 ? null : new Version(v.FileMajorPart, v.FileMinorPart, v.FileBuildPart); } catch (IOException) { return null; }
    }
    static string Target(string link) {  // where a shortcut leads
        try {
            Type t = Type.GetTypeFromProgID("WScript.Shell"); object shell = Activator.CreateInstance(t), l = t.InvokeMember("CreateShortcut", System.Reflection.BindingFlags.InvokeMethod, null, shell, new object[] { link });
            return l.GetType().InvokeMember("TargetPath", System.Reflection.BindingFlags.GetProperty, null, l, null) as string ?? "";
        } catch (Exception) { return ""; }
    }
    public bool OpenLauncher() { string exe = FindLauncher(); if (exe == null) return false; log.Add("Opening the launcher that is on this PC: " + Path.GetFileName(exe)); Shell.Open(p, exe); return true; }
}

static class Shell {  // opens a program or a folder. In the test app it only writes down what it would open
    public static void Open(Place p, string what) {
#if TEST
        File.AppendAllText(Path.Combine(p.Own, "..", "..", "opened.txt"), what + "\r\n");
        if (File.Exists(Path.Combine(p.Own, "..", "..", "start.txt")) && what.EndsWith(".exe") && what.IndexOf(@"\fake\", StringComparison.OrdinalIgnoreCase) >= 0) using (Process x = Process.Start(new ProcessStartInfo(what) { UseShellExecute = false, CreateNoWindow = true, WorkingDirectory = Path.GetDirectoryName(what) })) x.WaitForExit(10000);  // the tests' own stand-ins (Stand.cs)
#else
        using (Process.Start(new ProcessStartInfo(what) { UseShellExecute = true, WorkingDirectory = what.StartsWith("https://") || Directory.Exists(what) ? "" : Path.GetDirectoryName(what) })) { }
#endif
    }
}

static class Native {
    [StructLayout(LayoutKind.Sequential)] public struct Security { public int Length; public IntPtr Descriptor; public int Inherit; }
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)] public struct StartInfo { public int Size; public string R1, Desktop, Title; public int X, Y, W, H, Cx, Cy, Fill, Flags; public short Show, R2; public IntPtr R3, In, Out, Err; }
    [StructLayout(LayoutKind.Sequential)] public struct ProcessInfo { public IntPtr Process, Thread; public int Pid, Tid; }
    [DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)] public static extern IntPtr CreateFileW(string f, uint access, int share, ref Security s, int how, int flags, IntPtr t);
    [DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)] public static extern bool CreateProcessW(string exe, StringBuilder line, IntPtr a, IntPtr b, bool inherit, int flags, IntPtr env, string folder, ref StartInfo si, out ProcessInfo pi);
    [DllImport("kernel32")] public static extern bool CloseHandle(IntPtr h);
    delegate bool Each(IntPtr h, IntPtr with);
    [DllImport("user32")] static extern bool EnumWindows(Each each, IntPtr with);
    [DllImport("user32")] static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32")] static extern int GetWindowThreadProcessId(IntPtr h, out int id);
    [DllImport("user32", CharSet = CharSet.Unicode)] static extern int GetClassNameW(IntPtr h, StringBuilder s, int most);
    public static bool HasWindow(ICollection<int> ids) {  // one that can be seen, and isn't a console
        bool any = false; EnumWindows((h, with) => {
            int id; GetWindowThreadProcessId(h, out id); if (!ids.Contains(id) || !IsWindowVisible(h)) return true;
            var s = new StringBuilder(64); GetClassNameW(h, s, 64); any = s.ToString() != "ConsoleWindowClass" && s.ToString() != "PseudoConsoleWindow"; return !any;
        }, IntPtr.Zero); return any;
    }
    [DllImport("kernel32")] public static extern bool AttachConsole(int pid);
}
