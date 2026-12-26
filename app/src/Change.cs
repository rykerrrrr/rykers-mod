// Files into a folder: all of them or none. The same way, the same notes and the same folder as pack\files\common.ps1, so the app and the .cmd files understand each other.
// Every new file is first put beside its place under another name, so a full disk shows before anything is changed. Then they change places by renaming, which needs no
// room and can be taken back. What was there before is kept in <backup>\files, and what was done in <backup>\changes.txt:
//   mods=<folder>, what=<words>, state=going | in | nothing changed | put back, then a line for each file: hash now|hash before|name ("-": no such file)
// As long as files change places, the same note also lies in the folder itself (rykers-unfinished.txt): Documents can move meanwhile, as when OneDrive takes it over.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;

sealed class Item { public string Rel, From, Hash; }  // From empty: take it out. Hash: what it has to be, as the owner signed it

sealed class Change {
    public const string New = ".rykers-new", Old = ".rykers-old";
    public const string PutIn = "before Rykers Mod", PutBack = "before putting back", Fixing = "before a fix", Second = "before taking out a second copy", TakingOut = "before taking Rykers Mod out", Own = "before bringing your own things along", Renewing = "before renewing the folder of the mod";
    public sealed class Line { public string Now, Was, Rel; }
    public const string Beside = "rykers-unfinished.txt";
    public string Folder, Mods = "", What = "", State = ""; public List<Line> Lines = new List<Line>();

    // A note that can't be read just now (OneDrive, a scanner) or is damaged is no reason to stop working: it is left out, and Unread tells
    static bool InBackups(Place p, string s) {  // one folder right in our backups (not another place, not a link)
        if (!Folder_(s)) return false;
        try {
            string full = Path.GetFullPath(s).TrimEnd('\\'), root = Path.GetFullPath(p.Backups).TrimEnd('\\');
            return string.Equals(Path.GetDirectoryName(full), root, StringComparison.OrdinalIgnoreCase) && !Files.PathHasLink(full);
        } catch (ArgumentException) { return false; } catch (NotSupportedException) { return false; } catch (PathTooLongException) { return false; }
    }
    static bool BackupFolder(Place p, string s) { return InBackups(p, s) && Directory.Exists(s); }
    static Change Read(Place p, string folder, string file = null) {
        if (folder != "" && !InBackups(p, folder)) return null;
        file = file ?? Path.Combine(folder, "changes.txt"); string[] all = null;
        try { if (Files.PathHasLink(file)) return null; } catch (ArgumentException) { return null; } catch (NotSupportedException) { return null; } catch (PathTooLongException) { return null; }
        try { if (!File.Exists(file)) return null; all = File.ReadAllLines(file); } catch (IOException) { return null; } catch (UnauthorizedAccessException) { return null; }
        var c = new Change { Folder = folder };
        foreach (string l in all) {
            Match m = Regex.Match(l, @"^([0-9A-F]+|-)\|([0-9A-F]+|-)\|(.+)$");
            if (m.Success) { if (Files.SafeName(m.Groups[3].Value)) c.Lines.Add(new Line { Now = m.Groups[1].Value, Was = m.Groups[2].Value, Rel = m.Groups[3].Value }); }
            else if (l.StartsWith("mods=")) c.Mods = l.Substring(5);
            else if (l.StartsWith("what=")) c.What = l.Substring(5);
            else if (l.StartsWith("state=")) c.State = l.Substring(6);
            else if (l.StartsWith("note=") && InBackups(p, l.Substring(5))) c.Folder = l.Substring(5);
        }
        return Folder_(c.Mods) && c.State != "" ? c : null;
    }
    public static bool Folder_(string s) { try { return s != "" && Path.IsPathRooted(s) && Path.GetFullPath(s) != ""; } catch (ArgumentException) { return false; } catch (NotSupportedException) { return false; } catch (PathTooLongException) { return false; } }  // could this be the name of a folder at all?
    public static bool KeepOut(string rel) { return Regex.IsMatch(rel, @"\A(Kerosene\.asi|ViceHook\.dll|Kerosene\\.*)\z", RegexOptions.IgnoreCase); }  // the same as $KeepOut: Kerosene and ViceHook are never put in, changed or taken out
    public static List<string> Unread(Place p) {  // our folders whose note can't be read or is damaged
        var l = new List<string>(); foreach (string d in Kept(p)) { string f = Path.Combine(d, "changes.txt"); try { if (Files.PathHasLink(f)) continue; using (new FileStream(f, FileMode.Open, FileAccess.Read, FileShare.ReadWrite)) { } if (Read(p, d) == null) l.Add(d); } catch (FileNotFoundException) { } catch (DirectoryNotFoundException) { } catch (IOException) { l.Add(d); } catch (UnauthorizedAccessException) { l.Add(d); } }
        return l;
    }
    static IEnumerable<string> Kept(Place p) { try { return Directory.Exists(p.Backups) && !Files.PathHasLink(p.Backups) ? Directory.GetDirectories(p.Backups).Where(x => !Files.PathHasLink(x)).OrderByDescending(x => Path.GetFileName(x), StringComparer.OrdinalIgnoreCase).ToArray() : new string[0]; } catch (IOException) { return new string[0]; } catch (UnauthorizedAccessException) { return new string[0]; } }
    // The note beside the files. It counts only while the one in Documents says the same or is gone: that one is the last to be written
    static Change Local(Place p, string mods) {
        if (Files.PathLink(mods, Beside)) return null;
        Change l = Read(p, "", Path.Combine(mods, Beside)); if (l == null || l.State != "going" || !BackupFolder(p, l.Folder)) return null; l.Mods = Full(mods);
        Change d = Read(p, l.Folder); return d != null && d.State != "going" ? null : l;
    }
    void Write() {
        string file = Path.Combine(Folder, "changes.txt"); if (!Directory.Exists(Folder)) return;  // Documents moved meanwhile: there is nothing to keep up to date any more
        Write(file, "");
    }
    void Write(string file, string more) {
        if (Files.PathHasLink(file) || Files.PathHasLink(file + ".new")) throw new Stop("There is a link in the way of " + Path.GetFileName(file) + ", so I stopped. Nothing was changed. Take that link away and try again.");
        byte[] b = new UTF8Encoding(false).GetBytes(string.Join("\r\n", new[] { "mods=" + Mods, "what=" + What, "state=" + State }.Concat(more == "" ? new string[0] : new[] { more }).Concat(Lines.Select(f => f.Now + "|" + f.Was + "|" + f.Rel))) + "\r\n");
        for (int i = 1; ; ++i) {  // a few times: OneDrive or a virus scanner may be reading the one from a moment ago
            try {
                Trap.Step();
                using (var s = new FileStream(file + ".new", FileMode.Create, FileAccess.Write, FileShare.None)) { s.Write(b, 0, b.Length); s.Flush(true); }
                Trap.Step();
                if (File.Exists(file)) File.Replace(file + ".new", file, null); else File.Move(file + ".new", file);
                Trap.Step();
                return;
            } catch (IOException e) { if (i >= 10 || Say.Full(e)) throw; } catch (UnauthorizedAccessException) { if (i >= 10) throw; }
            System.Threading.Thread.Sleep(300);
        }
    }
    public static List<Change> All(Place p) {  // everything that was ever done, the newest first
        return Kept(p).Select(d => Read(p, d)).Where(c => c != null).ToList();
    }
    public static List<Change> Before(Place p, string mods) { mods = Full(mods); return All(p).Where(c => string.Equals(c.Mods, mods, StringComparison.OrdinalIgnoreCase)).ToList(); }
    public static string Full(string dir) { return Path.GetFullPath(dir).TrimEnd('\\'); }

    void Undo() {  // after a mistake halfway, or when the PC went off halfway: exactly as before
        if (Files.PathHasLink(Folder)) throw new Stop("There is a link in the way of " + Path.GetFileName(Folder) + ", so I stopped. Nothing was changed. Take that link away and try again.");
        foreach (Line f in Lines) {
            if (KeepOut(f.Rel)) continue;  // Kerosene and ViceHook are never changed, not even by an old note
            if (Files.PathLink(Mods, f.Rel)) throw new Stop("There is a link in the way of " + f.Rel + ", so I stopped. Nothing was changed. Take that link away and try again.");
            string at = Path.Combine(Mods, f.Rel);
            if (File.Exists(at + Old)) { Files.Remove(at); Files.Move(at + Old, at); }
            else if (f.Was == Files.None && File.Exists(at) && Files.Hash(at) == f.Now) Files.Remove(at);
            Files.TryRemove(at + New);  // does no harm, and Repair tries again
        }
        State = "nothing changed"; Write(); if (!Files.PathLink(Mods, Beside)) Files.TryRemove(Path.Combine(Mods, Beside));
    }
    // The last time didn't get to its end. True: an install or update was undone here, so the version before it is back already
    public static bool Repair(Place p, string mods, Action<string> say) {
        if (Files.PathHasLink(p.Backups)) throw new Stop("There is a link in the way of " + Path.GetFileName(p.Backups) + ", so I stopped. Nothing was changed. Take that link away and try again.");
        if (Files.PathHasLink(Path.Combine(mods, Beside))) throw new Stop("There is a link in the way of " + Beside + ", so I stopped. Nothing was changed. Take that link away and try again.");
        bool right = false; var all = Before(p, mods); Change here = Local(p, mods); if (here != null && !all.Any(c => c.State == "going" && c.Folder.Equals(here.Folder, StringComparison.OrdinalIgnoreCase))) all.Insert(0, here);
        foreach (Change c in all) {
            if (c.State != "going") continue;
            if (c.Lines.Any(f => MapMaker.In(f.Rel))) MapMaker.Stop(p, c.Mods);
            p.Log.Add("The last time was cut off halfway. Putting back what was there before."); c.Undo(); say("The last time was cut off halfway. That is put right now."); p.Log.Good("That is put right.", c.Lines.Select(f => "as before " + Path.Combine(c.Mods, f.Rel)));
            if (c.What != PutBack && c.What != Fixing && c.What != Second && c.What != Own) right = true;
        }
        if (Local(p, mods) == null) {
            if (!Files.PathLink(mods, Beside)) Files.TryRemove(Path.Combine(mods, Beside));
            if (!Files.PathLink(mods, Beside + ".new")) Files.TryRemove(Path.Combine(mods, Beside + ".new"));
        }
        foreach (Change c in all) foreach (Line f in c.Lines) {  // only tidying: what can't be deleted now may stay until the next time
            if (KeepOut(f.Rel) || Files.PathLink(c.Mods, f.Rel)) continue;
            string at = Path.Combine(c.Mods, f.Rel);
            if (File.Exists(at + New)) Files.TryRemove(at + New);
            if (c.State == "in" && File.Exists(at + Old)) Files.TryRemove(at + Old);
        }
        return right;
    }
    public static bool IsCut(Place p, string mods) { return Before(p, mods).Any(c => c.State == "going") || Local(p, mods) != null; }
    // Folders where only our own set-aside files were left behind: harmless, and tidied by the next Install, Fix or Remove
    public static List<string> Untidy(Place p) { return All(p).Where(c => c.State == "in" && Directory.Exists(c.Mods) && (File.Exists(Path.Combine(c.Mods, Beside)) || c.Lines.Any(l => File.Exists(Path.Combine(c.Mods, l.Rel) + Old)))).Select(c => Full(c.Mods)).Distinct(StringComparer.OrdinalIgnoreCase).ToList(); }
    // Every folder where something was cut off, also one that isn't the mods folder now: where a second copy lay, or the runner that was used before
    public static List<string> Cut(Place p) { return All(p).Where(c => c.State == "going" && Directory.Exists(c.Mods)).Select(c => Full(c.Mods)).Concat(new[] { Full(Path.Combine(p.Release, "mods")), Full(Path.Combine(p.OldBuild, "mods")) }.Where(d => Local(p, d) != null)).Distinct(StringComparer.OrdinalIgnoreCase).ToList(); }

    // What a plan would do, before anything is done: files added, replaced, taken out
    public static int[] Count(IEnumerable<Item> plan, string mods) {
        int[] n = new int[3]; var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (Item i in plan) { if (KeepOut(i.Rel) || !seen.Add(i.Rel)) continue; string was = Files.HashOrNone(Path.Combine(mods, i.Rel)); if (string.IsNullOrEmpty(i.From)) { if (was != Files.None) ++n[2]; } else if (was == Files.None) ++n[0]; else if (was != i.Hash) ++n[1]; }
        return n;
    }
    public static string Words(int add, int replace, int remove) { return N(add) + " added, " + replace + " replaced, " + remove + " taken out"; }
    static string N(int n) { return n == 1 ? "1 file" : n + " files"; }
    // Everything else in the folder, by name, size and time: to be able to say that it wasn't touched, and mean it
    static Dictionary<string, string> Others(string mods, IEnumerable<string> ours) {
        var t = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase); if (!Directory.Exists(mods)) return t;
        try {
        var not = new HashSet<string>(ours, StringComparer.OrdinalIgnoreCase);
        foreach (string at in Files.All(mods)) { var f = new FileInfo(at); string rel = at.Substring(mods.Length + 1); if (!not.Contains(rel) && !rel.EndsWith(New) && !rel.EndsWith(Old) && !rel.StartsWith(Beside, StringComparison.OrdinalIgnoreCase)) t[rel] = f.Length + " " + f.LastWriteTimeUtc.Ticks; }
        return t;
        } catch (IOException) { return null; } catch (UnauthorizedAccessException) { return null; }  // a folder I may not read: then I don't claim anything about it
    }
    // How many files changed. `last`: looked at just before the files change places, to stop if the game was started meanwhile
    public static int Apply(Place p, IEnumerable<Item> plan, string mods, string what, Action last, Action<double> progress) {
        mods = Full(mods);
        if (Files.PathHasLink(p.Backups)) throw new Stop("There is a link in the way of " + Path.GetFileName(p.Backups) + ", so I stopped. Nothing was changed. Take that link away and try again.");
        if (Files.PathLink(mods, Beside) || Files.PathLink(mods, Beside + ".new")) throw new Stop("There is a link in the way of " + Beside + ", so I stopped. Nothing was changed. Take that link away and try again.");
        var c = new Change { Mods = mods, What = what, State = "going" }; var from = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase); long bytes = 0, old = 0;
        foreach (Item i in plan) {
            if (!Files.SafeName(i.Rel)) throw new Stop("There is a name in these files that I don't trust, so I stopped. Nothing was changed.");
            if (KeepOut(i.Rel)) continue;  // Kerosene and ViceHook are never put in, changed or taken out
            if (from.ContainsKey(i.Rel)) continue;
            if (Files.PathLink(mods, i.Rel)) throw new Stop("There is a link in the way of " + i.Rel + ", so I stopped. Nothing was changed. Take that link away and try again.");
            string at = Path.Combine(mods, i.Rel), was = Files.HashOrNone(at), now = string.IsNullOrEmpty(i.From) ? Files.None : i.Hash;
            if (now == was) continue;
            c.Lines.Add(new Line { Now = now, Was = was, Rel = i.Rel }); from[i.Rel] = i.From;
            if (now != Files.None) bytes += new FileInfo(i.From).Length;
            if (was != Files.None) old += new FileInfo(at).Length;
        }
        if (c.Lines.Count == 0) return 0;
        if (c.Lines.Any(f => MapMaker.In(f.Rel))) MapMaker.Stop(p, mods);
        var data = p.DataPlaces(); foreach (string d in c.Lines.Select(f => Path.GetDirectoryName(Path.Combine(mods, f.Rel))).Concat(new[] { p.Backups }).Distinct(StringComparer.OrdinalIgnoreCase)) if (Files.InSaves(data, d)) throw new Stop("The folder " + Path.GetFileName(d) + " is a link that leads into your saves, so I put nothing there. Nothing was changed. Take that link away and try again.");
        int added = c.Lines.Count(f => f.Was == Files.None), removed = c.Lines.Count(f => f.Now == Files.None), replaced = c.Lines.Count - added - removed; var others = Others(mods, c.Lines.Select(f => f.Rel));
        Func<Line, string> did = f => (f.Was == Files.None ? "added " : f.Now == Files.None ? "took out " : "replaced ") + Path.Combine(mods, f.Rel);
        Files.Room(p, mods, bytes); Files.Room(p, p.Backups, bytes + old);
        foreach (Line f in c.Lines)  // none from another time may lie there: undoing would take it for the one from now
            try { Files.Remove(Path.Combine(mods, f.Rel) + Old); } catch (Exception e) { if (Say.Full(e)) throw; throw new Stop(f.Rel + Old + " is left from last time and can't be deleted: another program is using it. Nothing was changed. Close the game and try again."); }
        c.Folder = Files.Stamp(p.Backups, what);
        Directory.CreateDirectory(mods); Directory.CreateDirectory(Path.Combine(c.Folder, "files"));
        foreach (Line f in c.Lines) {
            if (f.Was == Files.None) continue;
            string keep = Path.Combine(c.Folder, "files", f.Rel); Directory.CreateDirectory(Path.GetDirectoryName(keep));
            Files.Copy(Path.Combine(mods, f.Rel), keep);
            if (Files.Hash(keep) != f.Was) throw new Stop("The old " + f.Rel + " couldn't be kept, so I stopped here. Nothing was changed.");
        }
        c.Write();
        if (replaced + removed > 0) p.Log.More("Kept a copy of " + N(replaced + removed) + " that will change, so this can be undone.", c.Lines.Where(f => f.Was != Files.None).Select(f => "added " + Path.Combine(c.Folder, "files", f.Rel)));
        try {
            c.Write(Path.Combine(mods, Beside), "note=" + c.Folder); int k = 0;
            foreach (Line f in c.Lines) {
                if (f.Now == Files.None) continue;
                string at = Path.Combine(mods, f.Rel); Directory.CreateDirectory(Path.GetDirectoryName(at));
                Files.Remove(at + New); Files.Copy(from[f.Rel], at + New);
                if (Files.Hash(at + New) != f.Now) throw new Stop(f.Rel + " wasn't copied properly.");
                if (progress != null) progress((double)++k / c.Lines.Count);
            }
            if (last != null) last();
            foreach (Line f in c.Lines) {
                string at = Path.Combine(mods, f.Rel);
                if (c.Lines.Count <= 15) p.Log.Add((f.Was == Files.None ? "Adding " : f.Now == Files.None ? "Taking out " : "Replacing ") + f.Rel + (f.Was == Files.None ? " to " : f.Now == Files.None ? " of " : " in ") + mods + ".");
                try { if (f.Was != Files.None) Files.Move(at, at + Old); if (f.Now != Files.None) Files.Move(at + New, at); }
                catch (Exception e) { if (Say.Full(e)) throw; throw new Stop(f.Rel + " can't be changed. Is the game, or another program, still using it?"); }
            }
            foreach (Line f in c.Lines) if (Files.HashOrNone(Path.Combine(mods, f.Rel)) != f.Now) throw new Stop(f.Rel + " isn't what it should be.");
            var then = others == null ? null : Others(mods, c.Lines.Select(f => f.Rel));
            c.State = "in";  // first this, then the old ones beside the new go: cut off in between, nothing is half
            c.Write(); if (!Files.PathLink(mods, Beside)) Files.TryRemove(Path.Combine(mods, Beside));
            p.Log.Good("Done and checked: " + Words(added, replaced, removed) + ". " + (then == null || others.Count == 0 ? "" : Files.Same(others, then) ? "None of your " + others.Count + " other files there was touched." : "Another program changed other files there meanwhile."), c.Lines.Select(did));
        } catch (Exception e) {
            string why = Say.Why(e); p.Log.Bad("That didn't work: " + why, new[] { e.GetType().Name + ": " + e.Message });
            // with the files back, a note that can't be written changes nothing: undoing the same once more does no harm
            try { c.Undo(); } catch (Exception) { if (c.State != "nothing changed") throw new Stop(why + "\nNot everything could be put back. Close the game and press Fix: it puts that right first."); }
            bool back = c.Lines.All(f => Files.TryHash(Path.Combine(mods, f.Rel)) == f.Was); if (back) p.Log.Good("Checked: everything is as it was before."); else p.Log.Bad("Not every file is as it was before. Press Fix.");
            throw new Stop(e is Stop ? ((Stop)e).Code : 1, why + (back ? "\nEverything is as it was before." : "\nNot everything could be put back. Close the game and press Fix."));
        }
        foreach (Line f in c.Lines) Files.TryRemove(Path.Combine(mods, f.Rel) + Old);
        return c.Lines.Count;
    }

    // What Go back would undo: everything down to the last time a version went in or out, in one go, else it would be a mixture. Fixes in between belong to that version
    public static List<Change> BackTo(Place p, string mods) {
        var all = Before(p, mods).Where(c => c.State == "in" && c.What != PutBack && c.What != Renewing && c.What != Own).ToList(); int k = all.FindIndex(c => c.What != Fixing && c.What != Second);
        if (k < 0) return null;
        Line code = Code(all[k]);
        if (code != null && code.Was == Files.None) return null;  // the mod wasn't there before that: this would be Remove
        // The notes are in the order of their dates. With one missing, or a clock that was wrong for a while, going back would make a mixture or go too far
        if (Unread(p).Any(d => string.Compare(Path.GetFileName(d), Path.GetFileName(all[k].Folder), StringComparison.OrdinalIgnoreCase) >= 0)) return null;
        string now = Files.TryHash(Path.Combine(mods, "Sandbox.asi")); Line top = all.Select(Code).FirstOrDefault(f => f != null); if (top != null && now != Files.None && top.Now != now && all.Select(Code).Any(f => f != null && f.Now == now)) return null;
        return all.Take(k + 1).ToList();
    }
    static Line Code(Change c) { return c.Lines.FirstOrDefault(f => f.Rel.Equals("Sandbox.asi", StringComparison.OrdinalIgnoreCase)); }
    // `theirs`: what the player made or changed under one of our names. That stays
    public static int GoBack(Place p, string mods, Action last, Func<string, bool> theirs) {
        var undo = BackTo(p, mods);
        if (undo == null) throw new Stop("There is no update to undo.");
        var plan = new Dictionary<string, Item>(StringComparer.OrdinalIgnoreCase);
        foreach (Change c in undo) foreach (Line f in c.Lines) {  // from the newest down: for a file in more than one of them the oldest counts
            if (KeepOut(f.Rel)) continue;  // Kerosene and ViceHook are never taken out or changed
            plan[f.Rel] = new Item { Rel = f.Rel, Hash = f.Was, From = f.Was == Files.None ? "" : Path.Combine(c.Folder, "files", f.Rel) };
        }
        foreach (Item i in plan.Values) if (i.From != "" && Files.HashOrNone(i.From) != i.Hash) throw new Stop("The kept " + i.Rel + " was changed or is gone, so I stopped here. Nothing was changed.");
        // Strange program files that Fix or Install took out of the mounter's Python stay out, else no map could be made after going back
        var took = new HashSet<string>(undo.SelectMany(c => c.Lines).Where(f => f.Now == Files.None && Looker.Python(f.Rel)).Select(f => f.Rel), StringComparer.OrdinalIgnoreCase); Item its; string list = Looker.PythonAt + "files.txt";
        if (took.Count > 0) { var listed = Looker.PythonFiles(plan.TryGetValue(list, out its) ? its.From : Path.Combine(mods, list)); if (listed != null) foreach (string rel in took) if (!rel.Equals(list, StringComparison.OrdinalIgnoreCase) && !listed.Contains(rel)) plan.Remove(rel); }
        int n = Apply(p, plan.Values.Where(i => !theirs(i.Rel)).ToList(), mods, PutBack, last, null);
        foreach (Change c in undo) { c.State = "put back"; try { c.Write(); } catch (IOException) { } catch (UnauthorizedAccessException) { } }
        return n;
    }
}

// An error in words for the user
// The map maker (Rykers\mounter) goes on by itself after the game is closed, for minutes, out of the very files that change here. Its programs would stay in the folder under another
// name, and a map would be made half by the old version and half by the new one. Only the programs of that one folder are stopped. The map it was at is made anew the next time
static class MapMaker {
    public static bool In(string rel) { return rel.StartsWith(@"Rykers\mounter\", StringComparison.OrdinalIgnoreCase); }
    static List<Process> Running(string mods) {
        var l = new List<Process>(); string at = Path.Combine(mods, Looker.PythonAt.TrimEnd('\\'));
        foreach (Process x in Process.GetProcessesByName("python")) {
            if (Ours(x, at)) l.Add(x); else x.Dispose();
        }
        return l;
    }
    internal static Func<Process, string> FileOf = x => x.MainModule.FileName;  // the tests put another here
    static bool Ours(Process x, string at) {
        for (int i = 0; ; ++i) {
            try { return Files.SameFolder(Path.GetDirectoryName(FileOf(x)), at); }
            catch (System.ComponentModel.Win32Exception) { return false; } catch (InvalidOperationException) { return false; } catch (IOException) { return false; } catch (UnauthorizedAccessException) { return false; }  // somebody else's, or it has just ended
            catch (NullReferenceException) { if (i >= 5) return false; System.Threading.Thread.Sleep(100); }  // it starts or ends right now: Windows names no file of it yet, and .NET stumbles over that
        }
    }
    public static void Stop(Place p, string mods) {
        bool said = false;
        for (int i = 0; ; ++i) {
            List<Process> l = Running(mods); if (l.Count == 0) return;
            if (!said) { said = true; p.Log.Add("The map maker is still at work. I stop it. It makes that map the next time you play."); }
            foreach (Process x in l) { try { x.Kill(); x.WaitForExit(1000); } catch (System.ComponentModel.Win32Exception) { } catch (InvalidOperationException) { } x.Dispose(); }
            if (i >= 10) throw new Stop("The map maker is still at work, and Windows doesn't let me stop it. Nothing was changed. Start your PC again, then try again.");
            System.Threading.Thread.Sleep(200);
        }
    }
}
static class Say {
    public static bool Full(Exception e) { int h = e.HResult & 0xFFFF; return e is IOException && (h == 112 || h == 39); }
    public static string Why(Exception e) {
        if (e is Stop) return e.Message;
        if (Full(e)) return "The disk is full. Make some room and try again.";
        if (e is PathTooLongException || e is DirectoryNotFoundException || e is IOException && (e.HResult & 0xFFFF) == 206) return "A folder's name is too long for Windows, or a folder is gone. Move the unzipped download to a short place, such as C:\\Rykers Mod, and try again.";
        if (e is UnauthorizedAccessException) return "Windows didn't let me write there. If Windows Security showed a message, its Protection history says why.";
        if (e is IOException && ((e.HResult & 0xFFFF) == 32 || (e.HResult & 0xFFFF) == 33)) return "Another program is using a file I need. Close the game and other programs and try again.";
        return "Something went wrong that I didn't expect (" + e.GetType().Name + ").";
    }
}
