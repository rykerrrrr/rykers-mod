// Updates of our own mod, from one address. The website and the network are trusted with nothing: see Signed.cs. No names, numbers or cookies are sent.
//   <address>/rykers-update.json          the signed update list
//   <address>/rykers-tested.json          the signed list of tested versions
//   <address>/rykers-files-<version>.zip  the whole download of that version, its size and SHA-256 are in the update list
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Net;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;

sealed class Offer {  // what the signed update list says
    public const string Kind = "update list", First = "rykers-mod-update 2"; public const long Most = 600L << 20;
    public Version Version, Minimum; public long Size, Unpacked; public string Sha; public List<string> Notes = new List<string>();
    public static Offer Read(byte[] b, Place p, IEdition edition) {
        string[] l = Signed.Read(b, Kind, p.Key);
        if (l == null) throw new Stop("This update is NOT signed by the maker of Rykers Mod, so I won't touch it. Nothing changed. Please tell us: Report a bug.");
        var o = new Offer { Version = Signed.Number(Signed.Value(l, "version")), Minimum = Signed.Number(Signed.Value(l, "minimum")), Sha = Signed.Value(l, "sha256") };
        if (l[0] != First || o.Version == null || o.Minimum == null || !Regex.IsMatch(o.Sha, @"\A[0-9A-F]{64}\z") || !long.TryParse(Signed.Value(l, "size"), out o.Size) || !long.TryParse(Signed.Value(l, "unpacked"), out o.Unpacked))
            throw new Stop("This update is made for a newer app than yours. Get the whole download from the page where you got this one.");
        if (Signed.Value(l, "edition") != edition.Name) throw new Stop("This update belongs to another edition of the app, so I leave it alone.");
        if (o.Size < 1 || o.Size > Most || o.Unpacked < 1 || o.Unpacked > Most) throw new Stop("This update is bigger than it can be. Please tell us: Report a bug.");
        o.Notes = Signed.Values(l, "note").Select(x => new string(x.Where(c => !char.IsControl(c)).ToArray())).Select(x => x.Length > 200 ? x.Substring(0, 200) + "..." : x).Take(14).ToList();
        return o;
    }
}

sealed class Web {
    readonly Place p; readonly IEdition edition; readonly CancellationToken stop;
    public int Wait = 15;  // seconds without an answer
    HttpWebRequest asked;
    public Web(Place place, IEdition ed, CancellationToken cancel) {
        p = place; edition = ed; stop = cancel;
        if (!Allowed(p.Site)) throw new Stop("That isn't an address I may ask.");
        ServicePointManager.SecurityProtocol = SecurityProtocolType.Tls12;
    }
    static bool Allowed(string url) {
#if TEST
        if (Regex.IsMatch(url, @"\Ahttp://127\.0\.0\.1(:\d+)?(/|\z)")) return true;
#endif
        return Regex.IsMatch(url, @"\Ahttps://[\w.-]+(:\d+)?(/\S*)?\z");
    }
    HttpWebResponse Open(string name) {  // the answer, or nothing if the file isn't there
        string url = p.Site.TrimEnd('/') + "/" + name;
        for (int hop = 0; hop < 6; ++hop) {
            if (!Allowed(url)) throw new Stop("The website sent me somewhere I don't go. Try again later.");
            var q = asked = (HttpWebRequest)WebRequest.Create(url);
            q.Proxy = null; q.AllowAutoRedirect = false; q.KeepAlive = false; q.Timeout = q.ReadWriteTimeout = Wait * 1000; q.UserAgent = "RykersMod";
            HttpWebResponse r;
            using (stop.Register(() => q.Abort())) try { r = (HttpWebResponse)q.GetResponse(); } catch (WebException e) {  // Stop doesn't wait for a silent website
                if (stop.IsCancellationRequested) { if (e.Response != null) e.Response.Close(); throw Stopped(); }
                var x = e.Response as HttpWebResponse;
                if (x != null) { int n = (int)x.StatusCode; x.Close(); if (n == 404) return null; throw new Stop("The website has trouble right now (number " + n + "). Try again later."); }
                if (e.Status == WebExceptionStatus.Timeout) throw new Stop("The website didn't answer within " + Wait + " seconds. Try again later.");
                if (e.Status == WebExceptionStatus.TrustFailure || e.Status == WebExceptionStatus.SecureChannelFailure) throw new Stop("The website couldn't prove that it is the right one, so I stopped. Are the date and time of this PC right? Does the wifi ask you to log in first?");
                throw new Stop("The website can't be reached. Is this PC on the internet? If it is, try again later.");
            }
            int code = (int)r.StatusCode;
            if (code == 200) return r;
            string to = r.Headers["Location"]; r.Close();
            Uri next;
            if (code < 301 || code > 308 || to == null || !Uri.TryCreate(new Uri(url), to, out next)) throw new Stop("The website gave a strange answer (number " + code + "). Try again later.");
            url = next.AbsoluteUri;
        }
        throw new Stop("The website sends me round in circles. Try again later.");
    }
    static Stop Stopped() { return new Stop("Stopped. Nothing was changed."); }
    int Fill(Stream s, byte[] b, int n, Stopwatch clock, double limit) {  // fills the first n bytes, fewer only at the end
        int k = 0;
        while (k < n) {
            if (stop.IsCancellationRequested) throw Stopped();
            if (clock.Elapsed.TotalSeconds > limit) throw new Stop("The website is far too slow right now. Try again later.");
            int r;
            try { using (stop.Register(() => asked.Abort())) r = s.Read(b, k, n - k); } catch (Exception) { if (stop.IsCancellationRequested) throw Stopped(); throw new Stop("The connection to the website broke off. Nothing was changed. Try again."); }
            if (r <= 0) break;
            k += r;
        }
        return k;
    }
    byte[] Small(string name) {
        HttpWebResponse r = Open(name);
        if (r == null) return null;
        using (r) {
            byte[] b = new byte[(64 << 10) + 1]; int n = Fill(r.GetResponseStream(), b, b.Length, Stopwatch.StartNew(), Wait);
            if (n == b.Length) throw new Stop("What the website sent is no update list. Try again later.");
            Array.Resize(ref b, n); return b;
        }
    }
    public Offer Look() {  // the newest version there; nothing if there is no list
        try { Tested.Keep(p, Small("rykers-tested.json")); } catch (Stop) { }  // that one is only advice
        byte[] b = Small("rykers-update.json");
        return b == null ? null : Offer.Read(b, p, edition);
    }
    public Pack Fetch(Offer o, string work, Action<double> progress) {  // the new version, unpacked and checked, in a folder of its own
        Files.Room(p, work, o.Size + o.Unpacked); Directory.CreateDirectory(work);
        string wrong = "The download was damaged or not ours, so I deleted it. Nothing changed. Try again. If it happens again, tell us: Report a bug.";
        // open and locked from the check to the unpacking: nobody can swap it in between
        using (var file = new FileStream(Path.Combine(work, "update.zip"), FileMode.CreateNew, FileAccess.ReadWrite, FileShare.None)) {
            HttpWebResponse r = Open("rykers-files-" + o.Version + ".zip");
            if (r == null) throw new Stop("The update is on the list, but its files are not on the website. Try again later.");
            using (r) using (var sha = SHA256.Create()) {
                Stream s = r.GetResponseStream(); byte[] b = new byte[1 << 20]; long left = o.Size; var clock = Stopwatch.StartNew(); double limit = Math.Max(3600, o.Size / 10240.0);
                while (left > 0) {  // so much and not a byte more, whatever the website says about the length
                    int want = (int)Math.Min(left, b.Length), n = Fill(s, b, want, clock, limit);
                    if (n < want) throw new Stop("The download broke off. Nothing was changed. Try again.");
                    file.Write(b, 0, n); sha.TransformBlock(b, 0, n, null, 0); left -= n; progress(1 - (double)left / o.Size);
                }
                if (Fill(s, b, 1, clock, limit) != 0) throw new Stop(wrong);
                sha.TransformFinalBlock(b, 0, 0);
                if (Files.Hex(sha.Hash) != o.Sha) throw new Stop(wrong);
            }
            Unpack(file, Path.Combine(work, "new"), o.Unpacked);
        }
        string[] tops = Directory.GetFileSystemEntries(Path.Combine(work, "new"));
        if (tops.Length != 1 || !Directory.Exists(tops[0])) throw new Stop("This update isn't whole, so I deleted it. Nothing changed. Please tell us: Report a bug.");
        Pack k = Pack.Open(tops[0], p.Key, edition).Check(true);
        if (k.Trouble != null) throw new Stop("This update isn't whole, so I deleted it. Nothing changed. Please tell us: Report a bug.");
        if (k.Version != o.Version) throw new Stop("This update isn't the version it says it is, so I deleted it. Nothing changed. Please tell us: Report a bug.");
        return k;
    }
    public static void Unpack(Stream from, string to, long bytes) {  // nothing outside of `to`, and exactly as much as the owner signed
        const string bad = "There is something wrong in the files of this update, so I deleted it. Nothing changed. Please tell us: Report a bug.";
        from.Position = 0; string root = Path.GetFullPath(to).TrimEnd('\\') + "\\"; byte[] b = new byte[1 << 20]; Directory.CreateDirectory(root);
        try {
            using (var z = new ZipArchive(from, ZipArchiveMode.Read, true)) {
                if (z.Entries.Count > 20000) throw new Stop(bad);
                foreach (ZipArchiveEntry e in z.Entries) {
                    string rel = e.FullName.Replace('/', '\\'); bool dir = rel.EndsWith("\\"); if (dir) rel = rel.Substring(0, rel.Length - 1);
                    if (!Files.SafeName(rel)) throw new Stop(bad);
                    string at = Path.GetFullPath(root + rel);
                    if (!at.StartsWith(root, StringComparison.OrdinalIgnoreCase)) throw new Stop(bad);
                    Directory.CreateDirectory(dir ? at : Path.GetDirectoryName(at));
                    if (dir) continue;
                    using (Stream i = e.Open()) using (var o = new FileStream(at, FileMode.CreateNew, FileAccess.Write, FileShare.None)) {
                        int n; while ((n = i.Read(b, 0, b.Length)) > 0) { bytes -= n; if (bytes < 0) throw new Stop(bad); o.Write(b, 0, n); }
                    }
                }
            }
        } catch (InvalidDataException) { throw new Stop(bad); } catch (IOException e) { if (Say.Full(e)) throw; throw new Stop(bad); }
        if (bytes != 0) throw new Stop(bad);
    }
}
