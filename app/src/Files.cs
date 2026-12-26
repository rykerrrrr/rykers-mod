// Files: hashes, careful copies, and the saves. Saves are only ever read and copied here, never changed, moved or deleted.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using Microsoft.Win32.SafeHandles;

static class Files {
    public const string None = "-", Empty = "E3B0C44298FC1C149AFBF4C8996FB92427AE41E4649B934CA495991B7852B855";  // the hash of a file with nothing in it: such a file is nobody's in particular
    public static string Hash(string file) { using (var s = new FileStream(file, FileMode.Open, FileAccess.Read, FileShare.Read)) return Hash(s); }
    public static string Hash(Stream s) { using (var h = SHA256.Create()) return Hex(h.ComputeHash(s)); }
    public static string Hex(byte[] b) { return BitConverter.ToString(b).Replace("-", ""); }
    public static string HashOrNone(string file) { return File.Exists(file) ? Hash(file) : None; }
    public static string TryHash(string file) { try { return HashOrNone(file); } catch (IOException) { return "?"; } catch (UnauthorizedAccessException) { return "?"; } }

    // Byte by byte and not with File.Copy: that would bring Windows' "downloaded" mark along. On the disk for good before anything relies on it
    public static void Copy(string from, string to) {
        Trap.Step();
        using (var a = new FileStream(from, FileMode.Open, FileAccess.Read, FileShare.Read, 1 << 16))
        using (var b = new FileStream(to, FileMode.CreateNew, FileAccess.Write, FileShare.None, 1 << 16)) { a.CopyTo(b, 1 << 16); b.Flush(true); }
        Trap.Step();
    }
    public static void Move(string from, string to) { Trap.Step(); File.Move(from, to); }
    public static void Remove(string file) {  // one of ours. Read only came along from a pack that was marked so, and Windows doesn't delete such a file
        if (!File.Exists(file)) return;
        Trap.Step();
        if ((File.GetAttributes(file) & FileAttributes.ReadOnly) != 0) File.SetAttributes(file, FileAttributes.Normal);
        File.Delete(file);
    }
    public static void TryRemove(string file) { try { Remove(file); } catch (IOException) { } catch (UnauthorizedAccessException) { } }
    public static void TryRemoveFolder(string dir) { try { if (Directory.Exists(dir)) Directory.Delete(dir, true); } catch (IOException) { } catch (UnauthorizedAccessException) { } }

    public static Dictionary<string, string> Tale(string dir) {  // every file below it with its contents' hash
        dir = Path.GetFullPath(dir).TrimEnd('\\');
        var t = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        foreach (string f in All(dir)) t[f.Substring(dir.Length + 1)] = Hash(f);
        return t;
    }
    // Every file below a folder. A link to another folder isn't followed: it leads to somebody else's files, or round in circles
    public static IEnumerable<string> All(string dir) { foreach (string f in Directory.GetFiles(dir)) yield return f; foreach (string d in Directory.GetDirectories(dir)) if (!IsLink(d)) foreach (string f in All(d)) yield return f; }
    // Every folder below one, without going through a link
    public static IEnumerable<string> Dirs(string dir) { foreach (string d in Directory.GetDirectories(dir)) { if (IsLink(d)) continue; yield return d; foreach (string x in Dirs(d)) yield return x; } }
    // A link at any part of a full path, from the drive or share down to it
    public static bool PathHasLink(string path) {
        string full = Path.GetFullPath(path), root = Path.GetPathRoot(full);
        if (string.IsNullOrEmpty(root)) return true;
        if (IsLink(root)) return true;
        string at = root;
        foreach (string part in full.Substring(root.Length).Split(new[] { '\\', '/' }, StringSplitOptions.RemoveEmptyEntries)) { at = Path.Combine(at, part); if (IsLink(at)) return true; }
        return false;
    }
    // A link on the way from root to rel: a junction or symbolic link at any part of the path
    public static bool PathLink(string root, string rel) {
        if (PathHasLink(root)) return true;
        string at = Path.GetFullPath(root).TrimEnd('\\');
        foreach (string part in rel.Split(new[] { '\\', '/' }, StringSplitOptions.RemoveEmptyEntries)) { at = Path.Combine(at, part); if (IsLink(at)) return true; }
        return false;
    }
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode, Pack = 4)] struct Found { public uint Attributes; public long A, B, C; public uint High, Low, Tag, R1; [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 260)] public string Name; [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 14)] public string Short; }
    [DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)] static extern IntPtr FindFirstFileW(string f, out Found d);
    [DllImport("kernel32")] static extern bool FindClose(IntPtr h);
    public static bool IsLink(string dir) {  // a folder that is really another one (mklink). OneDrive's folders carry the same attribute, but are real: only the tag tells
        uint a = GetFileAttributesW(dir); if (a == 0xFFFFFFFF || (a & 0x400) == 0) return false;
        Found d; IntPtr h = FindFirstFileW(dir.TrimEnd('\\'), out d); if (h == new IntPtr(-1)) return false; FindClose(h); return d.Tag == 0xA0000003 || d.Tag == 0xA000000C;
    }
    [DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)] static extern SafeFileHandle CreateFileW(string f, uint access, int share, IntPtr s, int how, int flags, IntPtr t);
    [DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)] static extern uint GetFinalPathNameByHandleW(SafeFileHandle h, StringBuilder b, uint n, uint flags);
    public static string Real(string path) {  // where it really is, with every link on the way followed. What isn't there yet is added as it is written
        path = Path.GetFullPath(path).TrimEnd('\\'); string at = path, rest = "";
        while (at != null && !Directory.Exists(at + "\\")) { rest = "\\" + Path.GetFileName(at) + rest; at = Path.GetDirectoryName(at); }
        if (at == null) return path;
        using (SafeFileHandle h = CreateFileW(at + "\\", 0, 7, IntPtr.Zero, 3, 0x02000000, IntPtr.Zero)) {
            var b = new StringBuilder(4096); uint n = h.IsInvalid ? 0 : GetFinalPathNameByHandleW(h, b, 4096, 0); if (n == 0 || n >= 4096) return path;
            string r = b.ToString(); r = r.StartsWith(@"\\?\UNC\") ? @"\\" + r.Substring(8) : r.StartsWith(@"\\?\") ? r.Substring(4) : r; return r.TrimEnd('\\') + rest;
        }
    }
    public static bool SameFolder(string a, string b) { return string.Equals(Path.GetFullPath(a).TrimEnd('\\'), Path.GetFullPath(b).TrimEnd('\\'), StringComparison.OrdinalIgnoreCase) || string.Equals(Real(a), Real(b), StringComparison.OrdinalIgnoreCase); }
    public static bool Inside(string dir, string of) { return (Real(dir) + "\\").StartsWith(Real(of) + "\\", StringComparison.OrdinalIgnoreCase); }
    public static bool InSaves(Place p, string dir) { return InSaves(p.DataPlaces(), dir); }
    public static bool InSaves(IList<string> data, string dir) { return data.Any(d => Directory.Exists(d) && Inside(dir, d)); }
    public static bool Same(Dictionary<string, string> a, Dictionary<string, string> b) { string v; return a.Count == b.Count && a.All(x => b.TryGetValue(x.Key, out v) && v == x.Value); }
    public static void Room(Place p, string dir, long bytes) {  // with some to spare: the game and Windows need room as well
        string root = Path.GetPathRoot(Path.GetFullPath(dir));
        if (root.Length < 2 || root[1] != ':') return;
        if (new DriveInfo(root).AvailableFreeSpace < bytes + p.Spare) throw new Stop(string.Format("There isn't enough room on drive {0} Nothing was changed. Make some room ({1:n0} MB) and try again.", root.TrimEnd('\\'), (bytes + p.Spare) / 1048576.0));
    }
    public static bool CanWrite(string dir) {  // tried out, because what Windows says about rights isn't the whole truth. The file is gone again at once
        while (dir != null && !Directory.Exists(dir)) dir = Path.GetDirectoryName(dir);
        if (dir == null) return false;
        try { using (new FileStream(Path.Combine(dir, "r" + Guid.NewGuid().ToString("N").Substring(0, 8) + ".tmp"), FileMode.CreateNew, FileAccess.Write, FileShare.None, 8, FileOptions.DeleteOnClose)) return true; }
        catch (IOException) { return false; } catch (UnauthorizedAccessException) { return false; }
    }
    // Windows marks what comes from the internet, and Explorer's unzipping hands the mark on
    [DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)] static extern uint GetFileAttributesW(string f);
    [DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)] static extern bool DeleteFileW(string f);
    public static bool Marked(string file) { return File.Exists(file) && GetFileAttributesW(file + ":Zone.Identifier") != 0xFFFFFFFF; }
    public static bool Unmark(string file) {
        if ((File.GetAttributes(file) & FileAttributes.ReadOnly) != 0) File.SetAttributes(file, FileAttributes.Normal);
        return DeleteFileW(file + ":Zone.Identifier");
    }
    // A name inside a pack or an update that stays inside its folder: no .., no drive, no server, no stream, no names that Windows reads differently
    public static bool SafeName(string rel) {
        if (string.IsNullOrEmpty(rel) || rel.Length > 200) return false;
        foreach (string part in rel.Split('\\')) {
            if (part == "" || part.Any(c => c < 32 || "<>:\"/|?*".IndexOf(c) >= 0) || part.EndsWith(".") || part.EndsWith(" ")) return false;
            string stem = part.Split('.')[0].TrimEnd().ToUpperInvariant();
            if (new[] { "CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$" }.Contains(stem) || stem.Length == 4 && (stem.StartsWith("COM") || stem.StartsWith("LPT")) && !char.IsLetter(stem[3])) return false;
        }
        return true;
    }
    public const string Clock = "yyyy-MM-dd HHmmss";
    public static DateTime Stamped(string dir) {  // when a folder of ours was made, by its name (same year range as common.ps1)
        string n = Path.GetFileName(dir); DateTime t;
        if (n.Length < 17 || !DateTime.TryParseExact(n.Substring(0, 17), Clock, System.Globalization.CultureInfo.InvariantCulture, System.Globalization.DateTimeStyles.None, out t)) return DateTime.MinValue;
        return t.Year > 1 && t.Year < 9000 ? t : DateTime.MinValue;
    }
    // A new folder's name. The names say in which order things were done, so each is later than all before it, also when the clock was put back (as in autumn)
    public static string Stamp(string parent, string what) {
        DateTime t = DateTime.Now, last = Directory.Exists(parent) ? Directory.GetDirectories(parent).Select(Stamped).Where(x => x.Year < 9000).DefaultIfEmpty(DateTime.MinValue).Max() : DateTime.MinValue;  // nobody's clock was ever there: such a name says nothing
        if (t.AddTicks(-(t.Ticks % TimeSpan.TicksPerSecond)) <= last) t = last.AddSeconds(1);
        return Path.Combine(parent, t.ToString(Clock, System.Globalization.CultureInfo.InvariantCulture) + " " + what);
    }
}

// Tests make the app stop dead, or the disk "full", at any step. In the real app these lines aren't there at all
static class Trap {
#if TEST
    [ThreadStatic] public static int DieAt, FullAt, Count; [ThreadStatic] public static Action<int> Hook = null;
#endif
    [Conditional("TEST")] public static void Step() {
#if TEST
        ++Count;
        if (Hook != null) Hook(Count);
        if (Count == DieAt) { Process.GetCurrentProcess().Kill(); System.Threading.Thread.Sleep(60000); }
        if (Count == FullAt) throw new IOException("There is not enough space on the disk.", unchecked((int)0x80070070));
#endif
    }
}

sealed class Saves {
    public const string Note = "rykers-backup.txt", HalfNote = "rykers-backup.half", HalfMark = "rykers-backup=half", Half = " (not finished)", OldHalf = ", not finished";  // the note is in every copy that is whole: the same one, line for line, as the pack's own scripts write and look for
    public const string First = "before Rykers Mod";                            // the copy GO BACK.cmd offers
    readonly Place p; readonly Dictionary<string, string> copied = new Dictionary<string, string>();  // where they are -> where their copy is
    readonly Dictionary<string, string> rels = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);  // where they are -> their folder in a copy
    public Saves(Place place) { p = place; }
    static string[] In(string data) { return Directory.Exists(data) ? Directory.GetDirectories(data).Select(d => Path.Combine(d, "saves")).Where(d => Directory.Exists(d) && Files.All(d).Any()).ToArray() : new string[0]; }
    // Of every place where a runner on this PC keeps saves. Which vodka.exe somebody starts next can't be known, so all of them are copied. The same names as the pack's scripts give them
    public string[] Folders() {
        var l = new List<string>(); var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase); rels.Clear();
        foreach (string data in p.DataPlaces()) foreach (string src in In(data)) {
            if (!seen.Add(Files.Real(src))) continue;
            string rel = Path.GetFileName(Path.GetDirectoryName(src)) + "\\saves"; if (rels.ContainsValue(rel)) rel = "other place " + (l.Count + 1) + "\\" + rel;
            rels[src] = rel; l.Add(src);
        }
        return l.ToArray();
    }
    public bool Elsewhere() { var data = p.DataPlaces(); return !In(data[0]).Any() && data.Skip(1).Any(d => In(d).Any()); }  // none where the runner looks now, but some in another place
    static int Count(string[] folders) { return folders.Sum(d => Files.All(d).Count()); }
    public int Count() { return Count(Folders()); }
    string Id(string src) { return rels[src]; }
    static bool Links(string dir) { return Directory.GetDirectories(dir).Any(d => Files.IsLink(d) || Links(d)); }

    // GO BACK.cmd puts saves back by renaming two folders. If the PC went off just between the two, there is no folder "saves": the game would begin without a story. The scripts put that right, I only read
    public bool CutOff() { return p.DataPlaces().Where(Directory.Exists).SelectMany(Directory.GetDirectories).Any(d => Directory.Exists(Path.Combine(d, "saves" + Change.New)) && !Directory.Exists(Path.Combine(d, "saves")) && Directory.GetDirectories(d, "saves old *").Length > 0); }
    public int Copy(string why, bool always = false) {  // all of them to Documents, read back and compared. How many files; 0: there are none
        if (CutOff()) throw new Stop("Putting your saves back was cut off halfway. They are not lost, but the game wouldn't find them now. In your download, open the folder If the app does not work and start COPY MY SAVES NOW: it puts that right. Then try again. Nothing was changed.");
        string[] from = Folders();
        if (from.Length == 0) return 0;
        if (Files.InSaves(p, p.SaveCopies)) throw new Stop("The folder Documents, GTA6 save backups is a link that leads to your saves themselves, so a copy there would be no copy. Nothing was changed. Take that link away and try again.");
        var is_ = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase); long bytes = 0;
        foreach (string src in from) { foreach (var f in Files.Tale(src)) { is_[Id(src) + "\\" + f.Key] = f.Value; bytes += new FileInfo(Path.Combine(src, f.Key)).Length; } if (Links(src)) p.Log.Add("There is a link to another folder in your saves. What is behind it isn't copied, and I don't go there."); }
        CleanHalf();
        string have = always ? null : Whole().FirstOrDefault(d => (why != First || d.EndsWith(" " + First)) && Files.Same(Read(d), is_));
        if (have != null && Files.Same(Without(Files.Tale(have)), is_)) {  // nothing was played since: one more of the same would only fill the disk
            foreach (string src in from) copied[src] = Path.Combine(have, Id(src));
            p.Log.Good("Your saves are the same as in the copy you have already. Checked: all " + is_.Count + " files of that copy are whole.", new[] { "looked at " + have }); return is_.Count;
        }
        string to = Files.Stamp(p.SaveCopies, why), half = to + Half; var list = new List<string>();
        p.Log.Add("Copying your saves first (" + is_.Count + " files). They are only read."); Files.Room(p, half, bytes);
        Directory.CreateDirectory(half);
        byte[] mark = new UTF8Encoding(false).GetBytes(HalfMark);
        using (var s = new FileStream(Path.Combine(half, HalfNote), FileMode.CreateNew, FileAccess.Write, FileShare.None)) { s.Write(mark, 0, mark.Length); s.Flush(true); }
        foreach (string root in from) foreach (string f in Of(is_, root).Keys.Select(k => Id(root) + "\\" + k)) { string src = Path.Combine(root, f.Substring(Id(root).Length + 1)), at = Path.Combine(half, f); Directory.CreateDirectory(Path.GetDirectoryName(at)); Files.Copy(src, at); File.SetLastWriteTimeUtc(at, File.GetLastWriteTimeUtc(src)); list.Add("added " + Path.Combine(to, f)); }
        if (!Files.Same(is_, Without(Files.Tale(half))) || from.Any(src => !Files.Same(Of(is_, src), Files.Tale(src)))) throw new Stop("The copy of your saves isn't complete, so I stopped here. Nothing was changed. Close the game and try again.");
        // only now it gets its note and its name: cut off before this, it never looks like a good one
        byte[] note = new UTF8Encoding(false).GetBytes(string.Join("\r\n", new[] { "rykers-backup=1", "why=" + why }.Concat(from.Where(src => !src.Equals(Path.Combine(p.Larp, "data", Id(src)), StringComparison.OrdinalIgnoreCase)).Select(src => "from=" + Id(src) + "|" + src)).Concat(is_.OrderBy(f => f.Key, StringComparer.OrdinalIgnoreCase).Select(f => f.Value + "|" + f.Key))) + "\r\n");
        Trap.Step(); using (var s = new FileStream(Path.Combine(half, Note), FileMode.CreateNew, FileAccess.Write, FileShare.None)) { s.Write(note, 0, note.Length); s.Flush(true); } list.Add("added " + Path.Combine(to, Note));
        for (int i = 1; ; ++i) { try { Trap.Step(); Directory.Move(half, to); break; } catch (IOException) { if (i >= 10) throw; } catch (UnauthorizedAccessException) { if (i >= 10) throw; } System.Threading.Thread.Sleep(300); }  // a scanner may still be reading it
        foreach (string src in from) copied[src] = Path.Combine(to, Id(src));
        Files.TryRemove(Path.Combine(to, HalfNote));  // its mark goes: only a half copy that never got its name keeps it
        CleanHalf();  // our own marked, from a time that was cut off. A whole one is there now
        p.Log.Good("Checked: all " + is_.Count + " copies are the same as your saves.", list);
        return is_.Count;
    }
    Dictionary<string, string> Of(Dictionary<string, string> all, string src) { string a = Id(src) + "\\"; return all.Where(f => f.Key.StartsWith(a, StringComparison.OrdinalIgnoreCase)).ToDictionary(f => f.Key.Substring(a.Length), f => f.Value, StringComparer.OrdinalIgnoreCase); }
    static Dictionary<string, string> Without(Dictionary<string, string> t) { t.Remove(Note); t.Remove(HalfNote); return t; }
    static bool HalfName(string dir) {  // a half name: stamped, with one of the two exact endings the app and scripts give it
        if (Files.Stamped(dir) == DateTime.MinValue) return false;
        string n = Path.GetFileName(dir), stem;
        if (n.EndsWith(Half, StringComparison.OrdinalIgnoreCase)) stem = n.Substring(0, n.Length - Half.Length);
        else if (n.EndsWith(OldHalf, StringComparison.OrdinalIgnoreCase)) stem = n.Substring(0, n.Length - OldHalf.Length);
        else return false;
        return stem.Length >= 17 && (stem.Length == 17 || stem[17] == ' ');
    }
    static bool MarkedHalf(string dir) {  // a half copy we made: its mark inside, a plain file, not a link
        try {
            string m = Path.Combine(dir, HalfNote);
            if (!File.Exists(m) || Files.IsLink(dir) || Files.IsLink(m) || new FileInfo(m).Length > 64) return false;
            return File.ReadAllText(m).Trim() == HalfMark;
        } catch (IOException) { return false; } catch (UnauthorizedAccessException) { return false; }
    }
    void CleanHalf() {  // only our marked half copies; an old one without the mark is left alone
        try { if (Directory.Exists(p.SaveCopies)) foreach (string d in Directory.GetDirectories(p.SaveCopies)) if (HalfName(d) && MarkedHalf(d)) Files.TryRemoveFolder(d); } catch (IOException) { } catch (UnauthorizedAccessException) { }
    }
    static Dictionary<string, string> Read(string copy) {  // what a copy's note says is in it
        var t = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        try { foreach (string l in File.ReadAllLines(Path.Combine(copy, Note)).Skip(2)) { int i = l.IndexOf('|'); if (i == 64 && !l.StartsWith("from=")) t[l.Substring(65)] = l.Substring(0, 64); } } catch (IOException) { } catch (UnauthorizedAccessException) { }
        return t;
    }
    public List<string> Whole() {  // the copies that got to their end, the newest first
        try { return Directory.Exists(p.SaveCopies) ? Directory.GetDirectories(p.SaveCopies).Where(d => Files.Stamped(d) != DateTime.MinValue && !HalfName(d) && File.Exists(Path.Combine(d, Note))).OrderByDescending(d => Path.GetFileName(d), StringComparer.OrdinalIgnoreCase).ToList() : new List<string>(); }
        catch (IOException) { return new List<string>(); } catch (UnauthorizedAccessException) { return new List<string>(); }
    }
    public const string Moved = " But look at this: your saves changed while I was at work. The game or another program wrote there, not I. The copy from before is in Documents, GTA6 save backups.";
    public bool Untouched() {  // once more at the end: what is there now against the copy from the beginning
        foreach (var c in copied) if (!Files.Same(Files.Tale(c.Key), Files.Tale(c.Value))) { p.Log.Bad("Your saves are no longer what they were a moment ago: the game or another program wrote there. The copy from before is in Documents, GTA6 save backups."); return false; }
        if (copied.Count > 0) p.Log.Good("Checked once more: your saves are what they were."); return true;
    }
    public DateTime? Last() { return Whole().Select(d => (DateTime?)Files.Stamped(d)).FirstOrDefault(); }  // when the newest whole copy was made, by its name
}
