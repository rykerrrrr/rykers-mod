// Where everything is on this PC. The real places are only in the real app; the test app has no way to them: it takes a made-up PC in one folder, or it stops.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.RegularExpressions;

sealed class Place {
    public string Larp;        // the runner's own folder: saves in data\, mods in mods\
    public string Docs;        // Documents: copies of the saves and of what was in the mods folder before
    public string Launcher;    // Americas Launcher's folder
    public string Vodka;       // where Americas Launcher 3.5.4 and newer puts the Vodka it downloads
    public string Rdna;        // where Vodka-RDNA keeps its mods, saves and cache (Rdna.cs)
    public Func<string> Cards = () => "";  // the names of the graphics cards in this PC
    public string Temp;
    public string Own;         // our log and the one or two things we remember
    public string Pack;        // the unzipped download this app came in
    public string[] Links;     // where shortcuts to a launcher may be. Only ever read
    public string[] Game;      // names of the game's program
    public string Key;         // the public half of the owner's key: checks updates, can't make them
    public string Site;        // where updates are. Empty: nowhere yet
    public string Page = "", Bugs = "";  // web pages for the player to open: the download, and where problems are reported. Empty: there is no button for it
    public long Spare = 200L << 20;  // room that has to stay free
    public string Lock = "RykersModUpdate";  // one piece of work at a time; CHECK FOR UPDATES.cmd holds the same name
    public Log Log;
    public int Tick = 1000;    // how often a wait looks again

    public string Backups { get { return Path.Combine(Docs, "GTA6 mod backups"); } }
    public string SaveCopies { get { return Path.Combine(Docs, "GTA6 save backups"); } }
    public string LarpMods { get { return Path.Combine(Larp, "mods"); } }
    public string SkuzaBase;   // where Vodka's own launcher keeps its settings, and as a rule the saves as well
    public Func<string> Exe;   // the runner's program, once somebody has looked for it
    public List<string> DataPlaces() { return SavePlaces.Find(this, Exe == null ? null : Exe(), "data"); }  // where saves can be on this PC; the first is the one the runner uses
    // The folder for runners: the launcher's own, unless the player moved it in the launcher, as to another disk (CustomRunnersDir. READ in 3.4.7 to 3.5.8, all the same: what it builds is in sources\ below that)
    public string Runners { get { string moved = Work.Json(Settings, "CustomRunnersDir"); return Change.Folder_(moved) ? Path.GetFullPath(moved) : Launcher; } }
    public string Source { get { return Path.Combine(Runners, @"sources\vodka"); } }
    public string Release { get { return Path.Combine(Source, @"target\release"); } }
    public string OldBuild { get { return Path.Combine(Launcher, @"sources\vodka\target\release"); } }  // where it built Vodka before that folder was moved
    // The launcher's config.json, read again only when it changed: this is asked often. A damaged one counts as the launcher itself takes it (READ: ConfigService.Load): then the copy from before its last save does
    string settings = ""; long settingsAt = -1; public bool Held;  // Held: it is there, but another program keeps it, and nothing of it is known yet
    public string Settings { get {
        string f = Path.Combine(Launcher, "config.json"), b = f + ".bak";
        try { long at = Stamp(f) * 31 ^ Stamp(b); if (at != settingsAt) { settings = Whole_(f) ?? Whole_(b) ?? ""; settingsAt = at; } Held = false; } catch (IOException) { Held = settingsAt == -1; } catch (UnauthorizedAccessException) { Held = settingsAt == -1; }
        return settings;
    } }
    static long Stamp(string f) { var i = new FileInfo(f); return i.Exists ? i.LastWriteTimeUtc.Ticks ^ i.Length : 0; }
    static string Whole_(string f) {  // nothing if it isn't there, or was cut off
        if (!File.Exists(f)) return null; string s; using (var r = new StreamReader(new FileStream(f, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete))) s = r.ReadToEnd().Trim(); if (s == "" || s[0] != '{') return null;
        int deep = 0, i = 0; bool text = false; for (; i < s.Length; ++i) { char c = s[i]; if (text) { if (c == '\\') ++i; else if (c == '"') text = false; } else if (c == '"') text = true; else if (c == '{') ++deep; else if (c == '}' && --deep == 0) break; } return i == s.Length - 1 ? s : null;
    }
    public Func<Version> Americas = () => null;  // the version of the Americas Launcher on this PC, once somebody has found it. Nothing: not known
    public string AmericasExe; public DateTime AmericasNext;  // where that is, and when to look for it again (Work.AmericasVersion)

#if !TEST
    public static Place Real() {
        string local = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
        string docs = Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments);  // nothing when its folder is gone, as after taking OneDrive away
        if (docs == "") docs = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), "Documents");
        Place p = new Place();
        p.Larp = Path.Combine(local, "larp"); p.Docs = docs; p.Launcher = Path.Combine(local, "AmericasLauncher"); p.Vodka = Path.Combine(local, "vodka"); p.Temp = Path.Combine(local, "Temp");
        p.SkuzaBase = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "app.skuza.vodka"); p.Rdna = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "app.vglalala.vodka-rdna"); string cards = null; p.Cards = () => cards ?? (cards = RykersReport.Machine.Read().Gpu); p.Own = Path.Combine(local, "Rykers Mod"); p.Pack = Path.GetDirectoryName(System.Reflection.Assembly.GetExecutingAssembly().Location);
        p.Links = new[] { Environment.SpecialFolder.Programs, Environment.SpecialFolder.CommonPrograms, Environment.SpecialFolder.DesktopDirectory }.Select(f => Environment.GetFolderPath(f)).Where(f => f != "").ToArray();
        p.Game = new[] { "vodka", "larp" }; p.Key = Built.Key; p.Site = Built.UpdateAddress; p.Page = Built.Page; p.Bugs = Built.Bugs; p.Log = new Log(p);
        return p;
    }
#else
    // A made-up PC: a folder below one named "fake" that holds FAKE-PC.txt. Anything else is refused, so a mistake can't reach the real one
    public static Place Fake(string root) {
        if (string.IsNullOrEmpty(root)) throw new Stop(99, "The test app only runs with --test-root <made-up PC>.");
        root = Path.GetFullPath(root).TrimEnd('\\');
        if (root.IndexOf(@"\fake\", StringComparison.OrdinalIgnoreCase) < 0 || !File.Exists(Path.Combine(root, "FAKE-PC.txt"))) throw new Stop(99, "That is no made-up PC.");
        Place p = new Place();
        p.Larp = Path.Combine(root, @"Local\larp"); p.Docs = Path.Combine(root, "Documents"); p.Launcher = Path.Combine(root, @"Local\AmericasLauncher"); p.Vodka = Path.Combine(root, @"Local\vodka"); p.Temp = Path.Combine(root, "Temp");
        p.SkuzaBase = Path.Combine(root, @"Roaming\app.skuza.vodka"); p.Rdna = Path.Combine(root, @"Roaming\app.vglalala.vodka-rdna"); p.Cards = () => { string f = Path.Combine(root, "cards.txt"); return File.Exists(f) ? File.ReadAllText(f) : ""; }; p.Own = Path.Combine(root, @"Local\Rykers Mod"); p.Pack = Path.Combine(root, "Pack"); p.Links = new[] { Path.Combine(root, "Links") };
        p.Game = new[] { "rykers-pretend-" + Files.Hash(new MemoryStream(System.Text.Encoding.UTF8.GetBytes(root.ToLowerInvariant()))).Substring(0, 8) }; p.Tick = 100; p.Lock += " " + root.Replace('\\', '/');
        string key = Path.Combine(root, "test-key.txt"), site = Path.Combine(root, "site.txt"), spare = Path.Combine(root, "spare.txt");
        p.Key = File.Exists(key) ? File.ReadAllText(key).Trim() : ""; p.Site = File.Exists(site) ? File.ReadAllText(site).Trim() : "";
        string pages = Path.Combine(root, "pages.txt"); if (File.Exists(pages)) { string[] l = File.ReadAllLines(pages); p.Page = l[0]; p.Bugs = l[1]; }
        if (File.Exists(spare)) p.Spare = long.Parse(File.ReadAllText(spare));
        p.Log = new Log(p); return p;
    }
#endif
}

// Something the user should read: plain words, and the number a script gets
sealed class Stop : Exception {
    public readonly int Code;  // 1 it didn't work, 2 wrong words on the command line, 3 the game or a build runs, 5 a person has to decide something
    public Stop(int code, string what) : base(what) { Code = code; }
    public Stop(string what) : this(1, what) { }
}

// What we remember: which mods folder and launcher the user picked, the highest version that was put in, which untested Vodka they chose to try, and whether log and video are off.
// A few lines of text, nothing else
sealed class Memory {
    readonly string file; readonly Log log; readonly bool blind; readonly Dictionary<string, string> all = new Dictionary<string, string>();  // blind: it is there, but can't be read, so it isn't written over either: the Vodka the player picked is in it
    public Memory(Place p) {
        file = Path.Combine(p.Own, "settings.txt"); log = p.Log;
        string[] lines = new string[0]; for (int i = 0; ; ++i) try { if (File.Exists(file)) lines = File.ReadAllLines(file); blind = false; break; } catch (IOException) { blind = true; if (i == 4) break; System.Threading.Thread.Sleep(60); } catch (UnauthorizedAccessException) { blind = true; break; }
        foreach (string l in lines) { int i = l.IndexOf('='); string k = i > 0 ? l.Substring(0, i) : "", v = l.Substring(i + 1); if (k != "" && (k != "mods" && k != "launcher" || Change.Folder_(v))) all[k] = v; }
    }
    public string this[string k] {
        get { string v; return all.TryGetValue(k, out v) ? v : ""; }
        set {
            if (this[k] == value) return;
            if (value == "") all.Remove(k); else all[k] = value; if (blind) return;
            try { Directory.CreateDirectory(Path.GetDirectoryName(file)); File.WriteAllLines(file, all.Select(x => x.Key + "=" + x.Value)); if (k == "mods" || k == "launcher") log.More(k == "mods" ? "I remember which mods folder you use." : "I remember where your launcher is.", new[] { "wrote " + file }); } catch (IOException) { } catch (UnauthorizedAccessException) { }  // then we ask again next time
        }
    }
}

// The log: every step in one plain sentence, and under it each file that was added, replaced or taken out. The window shows the same lines as the file holds.
// Nobody's name, folders or addresses get in, so it can be pasted into a bug report as it is
sealed class Entry { public DateTime At; public char Sign; public string Text; public string[] Details; }  // Sign: '.' begins or goes on, '+' done and checked, '-' it didn't work
sealed class Log {
    readonly Place p; readonly string file; readonly object gate = new object(); readonly string home = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
    public event Action<Entry> Added = e => { };
    public Log(Place place) { p = place; file = Path.Combine(p.Own, "log.txt"); }
    public string File_ { get { return file; } }
    static readonly string Name = @"(?:(?!\s[A-Za-z]:\\)[^\\/:*?""<>|\r\n])";
    public string Clean(string s) {
        s = Regex.Replace(s, @"\b[A-Za-z]:/(?!/)[^\r\n""<>|*?]*", m => m.Value.Replace('/', '\\'));  // folders written the other way round
        foreach (var x in new[] { new[] { p.Pack, "the download's folder" }, new[] { p.Rdna, "Vodka-RDNA's folder" }, new[] { p.LarpMods, "your mods folder" }, new[] { p.Larp, "your runner's folder" }, new[] { p.Launcher, "the launcher's folder" }, new[] { p.Vodka, "Vodka's folder" }, new[] { p.Own, "the app's own folder" }, new[] { p.Temp, "the temp folder" }, new[] { p.Docs, "Documents" } })
            if (!string.IsNullOrEmpty(x[0])) s = Regex.Replace(s, Regex.Escape(x[0]) + @"(?=\\|\W|$)", x[1], RegexOptions.IgnoreCase);
        if (home.Length > 3) s = Regex.Replace(s, Regex.Escape(home) + @"\\(?:" + Name + @"+\\)*(" + Name + "*)", @"your user folder\...\$1", RegexOptions.IgnoreCase);
        s = Regex.Replace(s, @"(?:\b[A-Za-z]:|\\)\\(?:" + Name + @"+\\)*(" + Name + "*)", @"another folder\...\$1");  // only the last name stays. Two in one line are two
        foreach (string n in new[] { Environment.UserName, Environment.MachineName }) if (n.Length > 2) s = Regex.Replace(s, @"(?<!\w)" + Regex.Escape(n) + @"(?!\w)", "<name>", RegexOptions.IgnoreCase);
        s = Regex.Replace(s, @"\bhttps?://\S+", "<address>");
        s = Regex.Replace(s, @"[\w.+-]+@[\w-]+\.[\w.-]+", "<mail>");
        return Regex.Replace(s, @"\b\d{1,3}(\.\d{1,3}){3}\b", "<address>");
    }
    public void Add(string s) { Write('.', s, null); }
    public void Good(string s, IEnumerable<string> details = null) { Write('+', s, details); }
    public void Bad(string s, IEnumerable<string> details = null) { Write('-', s, details); }
    public void More(string s, IEnumerable<string> details) { Write('.', s, details); }
    void Write(char sign, string s, IEnumerable<string> details) {
        var e = new Entry { At = DateTime.Now, Sign = sign, Text = Clean(s).Replace("\r", "").Replace("\n", " "), Details = (details ?? new string[0]).Select(Clean).ToArray() };
        lock (gate) try {
            Directory.CreateDirectory(p.Own);
            if (File.Exists(file) && new FileInfo(file).Length > 512 << 10) { string[] l = File.ReadAllLines(file); File.WriteAllLines(file, l.Skip(l.Length / 2)); }  // it never grows for good
            File.AppendAllLines(file, Lines(e, true, "yyyy-MM-dd HH:mm:ss"));
        } catch (IOException) { } catch (UnauthorizedAccessException) { }  // no log is no reason to stop
        Added(e);
    }
    public static IEnumerable<string> Lines(Entry e, bool details, string clock) {
        yield return e.At.ToString(clock, System.Globalization.CultureInfo.InvariantCulture) + (e.Sign == '+' ? "  \u2713  " : e.Sign == '-' ? "  \u2717  " : "  \u2022  ") + e.Text;
        if (details) foreach (string d in e.Details) yield return "        " + d;
    }
    public string[] Last(int n) { try { string[] l = File.ReadAllLines(file); return l.Skip(Math.Max(0, l.Length - n)).ToArray(); } catch (IOException) { return new string[0]; } catch (UnauthorizedAccessException) { return new string[0]; } }
}
