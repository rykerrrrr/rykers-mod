// The seam between the public app and other editions. The core knows only this; which edition is in an exe is decided when it is built (build.ps1). See FRIENDS-SEAM.md.
using System.Collections.Generic;

interface IEdition {
    string Name { get; }                                 // has to be the "edition=" of the signed lists, so a pack or update of one edition never goes into the other
    string Title { get; }                                // small, beside the name of the mod
    bool MayCarry(string rel);                           // may a pack of this edition put this file in the mods folder?
    void Look(Place p, Status s);                        // more lines for the checklist, more problems. Reads only
    bool Fix(Place p, Problem what, Job job);            // puts right a problem that Look above added. False: it isn't one of them
    IEnumerable<string> Help { get; }                    // more lines for the Help page
}
