// Rykers Mod.exe, in the download "START HERE - Install Rykers Mod.exe" until the mod is in: a window. With "--quiet" the same work without one, for tests and for people who like scripts:
//   Rykers Mod.exe install|update|fix|remove|goback|status --quiet [--mods <folder or vodka.exe>] [--wait <seconds>] [--yes]
//   --wait: how long to wait for the game to be closed (0 if not given)   --yes: go on when there are no saves to copy
// Numbers it ends with: 0 done, 1 it didn't work and nothing is half, 2 words I don't know, 3 the game or the launcher's build runs, 5 a person has to decide something
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.Versioning;
using System.Text;

[assembly: AssemblyTitle("Rykers Mod")]
[assembly: AssemblyProduct("Rykers Mod")]
[assembly: AssemblyDescription("Installs, updates, fixes and removes Rykers Mod")]
[assembly: AssemblyVersion(Built.Version + ".0")]
[assembly: AssemblyFileVersion(Built.Version + ".0")]
[assembly: TargetFramework(".NETFramework,Version=v4.8", FrameworkDisplayName = ".NET Framework 4.8")]

static class Program {
    static readonly string[] Actions = { "install", "update", "fix", "remove", "goback", "status" };
    [STAThread] static int Main(string[] args) {
        var a = new Queue<string>(args); string action = null, mods = null; bool quiet = false, yes = false, version = false; int wait = 0;
#if TEST
        string root = null; var rest = new List<string>();
#endif
        try {
            while (a.Count > 0) {
                string x = a.Dequeue();
                if (x == "--quiet") quiet = true;
                else if (x == "--yes") yes = true;
                else if (x == "--version") version = true;
                else if (x == "--mods" && a.Count > 0) mods = a.Dequeue();
                else if (x == "--wait" && a.Count > 0 && int.TryParse(a.Peek(), out wait) && wait >= 0) a.Dequeue();
#if TEST
                else if (x == "--test-root" && a.Count > 0) root = a.Dequeue();
                else if (x.StartsWith("--")) rest.Add(x + (a.Count > 0 && !a.Peek().StartsWith("--") ? "=" + a.Dequeue() : ""));
#endif
                else if (action == null && Actions.Contains(x)) action = x;
                else throw new Stop(2, "I don't know \"" + x + "\". Use: \"" + Pack.App + ".exe\" " + string.Join("|", Actions) + " --quiet [--mods <folder>] [--wait <seconds>] [--yes]");
            }
            IEdition edition = Editions.Mine();
            if (version) { Out("Rykers Mod app " + Built.Version + ", " + edition.Name + " edition, updates " + (Built.UpdateAddress == "" ? "from the page where you got it" : "by themselves") + "."); return 0; }
            if (quiet && action == null || !quiet && action != null) throw new Stop(2, "Say what to do and --quiet together, or nothing at all for the window.");
#if TEST
            Place p = Place.Fake(root);
            foreach (string r in rest) { if (r.StartsWith("--die-at=")) Trap.DieAt = int.Parse(r.Substring(9)); else if (r.StartsWith("--full-at=")) Trap.FullAt = int.Parse(r.Substring(10)); else if (r.StartsWith("--close-after=")) MainWindow.AutoClose = int.Parse(r.Substring(14)); else if (r.StartsWith("--movie")) MainWindow.Film = r == "--movie" ? 0 : int.Parse(r.Substring(8)); }
#else
            Place p = Place.Real();
#endif
            var memory = new Memory(p); var log = p.Log;
            if (mods != null) new Looker(p, edition, memory).Pick(Looker.FromPick(Full(mods)));
            if (!quiet) return MainWindow.Run(p, edition, memory, log);
            var job = new Job { Say = Out, Waiting = s => { if (s != null) Out(s); }, NoSaves = () => yes, WaitSeconds = wait };
            var work = new Work(p, edition, memory, log, job);
            if (action == "status") { Status s = work.Looker.Look(null); Out(Text(s)); return 0; }
            if (action == "fix") { Work.Fixed f = work.Fix(); foreach (string x in f.Done) Out(x); foreach (string x in f.Left) Out(x); if (f.Done.Count + f.Left.Count == 0) Out("Nothing is wrong."); return f.Left.Count > 0 ? 5 : 0; }
            Out(action == "install" ? work.Install() : action == "update" ? work.Update() : action == "remove" ? work.Remove() : work.GoBack());
            return 0;
        } catch (Stop e) { Out(e.Message); return e.Code; } catch (Exception e) { Out(Say.Why(e)); return 1; }  // a script always gets a number from the list above
    }
    static string Full(string s) { try { return Path.GetFullPath(s); } catch (ArgumentException) { } catch (NotSupportedException) { } catch (PathTooLongException) { } throw new Stop(2, "That can't be the name of a folder: \"" + s + "\""); }
    public static string Text(Status s) {
        var b = new StringBuilder("Next step: " + s.Next + ". " + s.Head + ". " + s.Sub);
        foreach (Row r in s.Rows) b.Append("\n" + (r.Mark == Mark.Yes ? "[yes] " : r.Mark == Mark.Care ? "[look] " : r.Mark == Mark.Info ? "[not yet] " : "[no] ") + r.Name + ": " + r.Text);
        foreach (Problem x in s.Problems) b.Append("\n- " + x.Text);
        return b.ToString();
    }
    static bool attached;
    static void Out(string s) {  // a program with a window has no console of its own; the one it was started from will do
        if (!attached) { attached = true; if (!Console.IsOutputRedirected) { Native.AttachConsole(-1); Console.SetOut(new StreamWriter(Console.OpenStandardOutput()) { AutoFlush = true }); } }
        try { Console.WriteLine(s.Replace("\n", Environment.NewLine)); } catch (IOException) { }
    }
}
