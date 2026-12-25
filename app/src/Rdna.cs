// Vodka-RDNA: another Vodka, made for AMD Radeon cards, but people with NVIDIA ones use it as well: it says nothing about the card. A program of its own, also called vodka.exe, with its own version numbers, mods, saves and cache. READ in Americas Launcher 3.4.7 to 3.5.8, where all of
// them do the same: it is built in sources\vodka-rdna below the folder for runners, and started with its mods, saves and cache in Roaming\app.vglalala.vodka-rdna, unless the player's launch options
// name other folders. The launcher puts some mods there and others beside its vodka.exe: both are read. Only looks, never changes anything.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text.RegularExpressions;

static class Rdna {
    public const string Id = "vodka-rdna", Name = "Vodka-RDNA";
    static string Text(string f) { try { return File.ReadAllText(f); } catch (IOException) { return ""; } catch (UnauthorizedAccessException) { return ""; } }
    static bool Runner(string dir) { return dir != null && (File.Exists(Path.Combine(dir, "vodka.exe")) || File.Exists(Path.Combine(dir, "larp.exe"))); }
    public static string Source(Place p) { return Path.Combine(p.Runners, @"sources\" + Id); }
    public static string Release(Place p) { return Path.Combine(Source(p), @"target\release"); }
    // The folder of the vodka.exe that Americas Launcher starts as Vodka-RDNA: the player's own copy linked there, a release in use, or the one it built. Null: there is none
    public static string Folder(Place p) {
        if (!Directory.Exists(p.Launcher)) return null;
        string json = p.Settings, own = Work.Json(Regex.Match(json, "\"LinkedRunners\"\\s*:\\s*(\\{[^{}]*\\})").Groups[1].Value, Id);
        if (Change.Folder_(own) && File.Exists(own) && Runner(Path.GetDirectoryName(own))) return Change.Full(Path.GetDirectoryName(own));
        string got = Path.Combine(p.Runners, @"releases\" + Id), note = Text(Path.Combine(got, ".al-release.txt"));
        if (Runner(got) && note != "" && !Regex.IsMatch(note, @"^\s*active\s*=\s*0\s*$", RegexOptions.Multiline)) return Change.Full(got);
        string other = Text(Path.Combine(Source(p), ".al-exe.txt")).Trim();  // the build called it something else
        if (other != "" && other.IndexOfAny(Path.GetInvalidPathChars()) < 0 && !Path.IsPathRooted(other) && !other.Contains("..")) { string at = Path.GetDirectoryName(Path.Combine(Source(p), other)); if (Runner(at)) return Change.Full(at); }
        return Runner(Release(p)) ? Change.Full(Release(p)) : null;
    }
    // Every mods folder it reads, in its order: what the launcher tells it, then the one beside vodka.exe
    public static List<string> Folders(Place p) {
        var l = new List<string>(); string at = Folder(p), set; if (at == null) return l;
        if (!SavePlaces.Options(p, Id).TryGetValue("LARP_MODS_DIR", out set) || set.Trim() == "") l.Add(Path.Combine(p.Rdna, "mods")); else if (Change.Folder_(set)) l.Add(Change.Full(set));
        l.Add(Path.Combine(at, "mods")); return l;
    }
    static bool Whole(string mods) { return File.Exists(Path.Combine(mods, "ViceHook.dll")) && File.Exists(Path.Combine(mods, "Kerosene.asi")); }
    // Where the mod belongs: beside ViceHook, because that is what loads it. No ViceHook yet: beside vodka.exe, where Kerosene's own installer puts it, and which is read whoever starts it
    public static string Mods(Place p) {
        List<string> l = Folders(p); if (l.Count == 0) return null; string beside = l[l.Count - 1], told = l[0]; if (l.Count == 1 || Files.SameFolder(beside, told)) return beside;
        if (Whole(beside)) return !Whole(told) || File.Exists(Path.Combine(Path.GetDirectoryName(beside), "xinput1_4.dll")) ? beside : told;  // Kerosene's loader starts the one beside vodka.exe first
        return Whole(told) || File.Exists(Path.Combine(told, "ViceHook.dll")) && !File.Exists(Path.Combine(beside, "ViceHook.dll")) ? told : beside;
    }
    public static bool Has(Place p, string mods) { return mods != null && Folders(p).Any(d => Files.SameFolder(d, mods)); }
    // Is the vodka.exe in this folder that one? Where it lies says it, or its own launcher beside it. A copy that says nothing passes for an ordinary Vodka of an untested version
    public static bool Is(Place p, string dir) {
        if (dir == null) return false; string at = Folder(p); if (at != null && Files.SameFolder(at, dir)) return true;
        if (dir.Split('\\', '/').Any(x => Regex.IsMatch(x, @"(^|[^a-z])rdna", RegexOptions.IgnoreCase))) return true;
        string own = Path.Combine(dir, "vodka-launcher.exe");
        try { if (File.Exists(own)) { FileVersionInfo v = FileVersionInfo.GetVersionInfo(own); return new[] { v.ProductName, v.FileDescription, v.InternalName, v.OriginalFilename }.Any(x => (x ?? "").IndexOf("rdna", StringComparison.OrdinalIgnoreCase) >= 0); } } catch (IOException) { }
        return false;
    }
}

// What the map drawer (RykersMapDraw.dll) wrote about itself the last time the game ran: the last line "STATE ..." of its log. Older ones have only the line "OFF for this run: this is Vodka ..."
sealed class Drawer {
    public bool On, OldVodka, Stopped, Careful; public int Untested;  // OldVodka: off, because it doesn't fit this Vodka. Stopped: off since the game stopped with it on this Vodka. Careful: a Vodka that it wasn't tested with, and it doesn't say how that ended. Untested: 1 this Vodka, 2 an AMD card
    public static Drawer Last(string mods, string exe) {  // nothing if it never ran, or if the Vodka or the drawer is newer than what it wrote
        if (mods == null || exe == null) return null; string log = Path.Combine(mods, "RykersMapDraw.log"), dll = Path.Combine(mods, "RykersMapDraw.dll");
        try {
            if (!File.Exists(log) || !File.Exists(dll) || File.GetLastWriteTimeUtc(log) < File.GetLastWriteTimeUtc(exe) || File.GetLastWriteTimeUtc(log) < File.GetLastWriteTimeUtc(dll)) return null;
            string t; using (var s = new FileStream(log, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete)) { byte[] b = new byte[(int)Math.Min(s.Length, 4 << 20)]; int n = s.Read(b, 0, b.Length); t = System.Text.Encoding.UTF8.GetString(b, 0, n); }
            Match m = Regex.Matches(t, @"\bSTATE (?:(on) vodka=\S+ untested=([0-3])|(off) why=(\w+))").Cast<Match>().LastOrDefault();
            if (m == null) return t.Contains("OFF for this run: this is Vodka ") ? new Drawer { OldVodka = true } : t.Contains(": every step is checked first, as only ") ? new Drawer { Careful = true } : null;
            return new Drawer { On = m.Groups[1].Success, OldVodka = m.Groups[4].Value == "vodka", Stopped = m.Groups[4].Value == "stopped", Untested = m.Groups[1].Success ? int.Parse(m.Groups[2].Value) : 0 };
        } catch (IOException) { return null; } catch (UnauthorizedAccessException) { return null; }
    }
}
