// The public edition: our own mod files and nothing else.
using System;
using System.Collections.Generic;
using System.Linq;

static class Editions { public static IEdition Mine() { return new PublicEdition(); } }

sealed class PublicEdition : IEdition {
    static readonly string[] Code = { "Sandbox.asi", "SandboxSaves.dll", "SandboxInput.dll", "RykersOutfits.asi", "RykersMapDraw.dll", "Fursuit.asi", "FursuitTextures.dll" };  // the last two: from before 0.10.0, never in a new pack (its check sees to that)
    static readonly string[] Data = { ".txt", ".png", ".jpg", ".json", ".lua", ".wav", ".ogg", ".mp3", ".ini", ".suit", ".look", ".md" };
    public string Name { get { return "public"; } }
    public string Title { get { return "Early Access Alpha"; } }
    public bool MayCarry(string rel) {  // a list of what may, not of what may not: anything new has to be put here on purpose
        if (Code.Contains(rel, StringComparer.OrdinalIgnoreCase)) return true;
        if (Looker.Python(rel)) return Looker.PythonKind(rel);  // the small Python that runs them, as python.org and numpy made it
        if (rel.EndsWith(".py", StringComparison.OrdinalIgnoreCase)) return rel.StartsWith(@"Rykers\mounter\", StringComparison.OrdinalIgnoreCase);  // the map mounter's scripts
        return (rel.StartsWith(@"Rykers\", StringComparison.OrdinalIgnoreCase) || rel.StartsWith(@"Suits\", StringComparison.OrdinalIgnoreCase)) && Data.Contains(System.IO.Path.GetExtension(rel).ToLowerInvariant());
    }
    public void Look(Place p, Status s) { }
    public bool Fix(Place p, Problem what, Job job) { return false; }
    public IEnumerable<string> Help { get { yield break; } }
}
