// ReportMaker.cs: makes the text of a public bug report or idea, and the address of a new GitHub issue with it filled in. No window in here (ReportWindow.cs).
// Issues are public for everyone, so the text is short and made of known things only: versions, Windows, graphics card, memory, addons, the moments marked in the
// game with kind and words, the mod's last errors, the last crash line. Nothing here talks to the internet. What is opened is only read, and only the files
// named in Facts and FullLog; the one file written into the mods folder is Rykers\reports-sent.txt, and only when the player says "I posted it".
// Plain C# 5 and .NET Framework, so the compiler that is part of Windows builds it: in the app, and in the script for who has no app (make-script.ps1).
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;

namespace RykersReport {

public sealed class Where {  // where things are on this PC, and what the app knows already. What is null is looked up in the logs, or left out
    public string Mods, Larp, Launcher, Desktop, Edition = "public";
    public string[] Data;                   // more folders where the runner keeps its data, and so its crash logs
    public string Mod, Hook, Menu, Runner;  // versions
    public string Called = "Vodka";  // or Vodka-RDNA
    public string[] AppErrors;              // the app's own last lines that didn't work, such as a failed install
    public static Where Real(string mods) {  // Launcher stays empty: the app knows its folder and says it, and the script goes without that log
        string local = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), larp = Path.Combine(local, "larp");
        return new Where { Larp = larp, Data = new[] { Path.Combine(local, @"vodka\data") }, Mods = string.IsNullOrEmpty(mods) ? Path.Combine(larp, "mods") : mods, Desktop = Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory) };
    }
}

// ---- Taking out what is nobody's business ----
// Three ways: Log for a whole log, Public for a line of a log in an issue, Words for what the player typed or changed (attack-public-report.ps1 tries all three)
public sealed class Cleaner {
    const RegexOptions I = RegexOptions.IgnoreCase | RegexOptions.CultureInvariant, M = RegexOptions.Multiline, C = RegexOptions.CultureInvariant;
    public const string Left = "[a line was left out here]", LeftWords = "[some words were left out here]";
    // Always a secret, wherever it stands: passwords, and keys that are known by their form
    const string Sure = @"pass\s*(?:word|wd|phrase|code)|passwd|\bpwd\b|passwort|kennwort|contrase|\bsenha\b|mot\s+de\s+passe|\b(?:pass|pw|psk)\s*[:=]\s*\S|\b(?:pin|otp|2fa|mfa)\b\s*(?:[:=]|is\b|code\b)*\s*\d{4}|BEGIN [A-Z ]*PRIVATE|\bgh[oprsu]_\w|github_pat_|\bglpat-\w|\b(?:npm|hf)_\w{10}|\b[prs]k_(?:live|test)_|\bsk-[\w-]{8}|\bxox[a-z]-|\bA[KS]IA[0-9A-Z]{12}|\bAIza[\w-]{20}|\beyJ[\w-]{6}|\b\d{8,10}:AA[\w-]{20}|\b[\w-]{20,30}\.[\w-]{5,7}\.[\w-]{25}|authori[sz]ation\s*:|\bbearer\s+\S{8}";
    // A line of a log with one of these goes, whole. Any word that ends in "key" counts, but for a few plain ones
    static readonly Regex Secret = new Regex(Sure + @"|\b(?!(?:hot|mon|tur|don|jer|whis|hoc)key\b)\w{2,}key\b|\b\w+[ _-]key\s*[:=]\s*\S{6}|\b\w{3,}\s+key\s+(?:is\s+)?(?=\S{6})\S*\d|\b(?:api|private|product|licen[cs]e|access|auth|encryption|signing|session)[ _-]?key|secret|token|credential|authori[sz]ation|\bbearer\b|cookie|(?:join|invite|login|access|verification|room|lobby|party|friend)\s*codes?\b|serial\s*(?:number|no)\b", I);
    // What the player types is only taken out where a value follows: "the secret door is gone" stays, "the secret is abc" goes
    static readonly Regex Told = new Regex(Sure + @"|\b(?!(?:hot|mon|tur|don|jer|whis|hoc)key\b)\w{2,}key\s*(?:[:=]|is\b|\s(?=\S*\d))\s*\S{4}|\b\w+[ _-]key\s*[:=]\s*\S{6}|\b\w{3,}\s+key\s+(?:is\s+)?(?=\S{6})\S*\d|\b(?:api|private|product|licen[cs]e|access|auth|encryption|signing|session|activation|cd|steam)[ _-]?key\s*(?:[:=]|is\b)?\s*\S{6}|(?:secrets?|tokens?|credentials?|cookies?|key)[""']?\s*(?:[:=]\s*\S{3}|(?:is|was)\s+(?=\S*\d)\S{4}|\s(?=\S*\d)(?=\S*[A-Z])\S{6})|(?:join|invite|login|access|verification|room|lobby|party)\s*codes?\b\s*(?:[:=]|is\b|was\b)?\s*\w{4}|(?<!\b(?:error|exit|status|stop|crash|fault|exception|result|return|source|zip)\s*)\bcode\s*[:=]\s*\S{4}", I);
    static readonly Regex Story = new Regex(@"^(\s*(?:Current script program|Currently running script threads|Current Mission Name|Current Mission Stage|Last Mission Name|Current SRL Name|Current SRL State|Current AnimScene)\s*:|\s*- \(\d+\))(.*)$", M);
    // Words that are a name of nobody, though Windows' user or the PC may be called so. Without this "Windows 11" would come out as "[name] 11", which tells the name
    static readonly HashSet<string> Nobody = new HashSet<string>(("user users admin administrator owner gamer gaming player default windows win test tester testing home game games guest name line steam desktop laptop notebook computer my new main office work family local public system server host this media tower house rykers ryker mod mods vodka kerosene vicehook nvidia geforce " +
        "graphics amd radeon intel ryzen memory edition sandbox crash error errors menu tools looks saves saving addons other version build driver code key folder email link address number friend left out here was could hold secret app marked moment spawning story last bug idea fun find known not the and from for with alpha beta workgroup pcs llc inc ltd gmbh").Split(' '), StringComparer.OrdinalIgnoreCase);
    readonly List<KeyValuePair<Regex, string>> names = new List<KeyValuePair<Regex, string>>(); List<string> others = new List<string>();
    public Cleaner(IEnumerable<KeyValuePair<string, string>> own = null) {
        foreach (var x in (own ?? OwnNames()).Where(x => x.Key != null && x.Key.Trim().Length >= 2).Select(x => new KeyValuePair<string, string>(Even(x.Key.Trim()), x.Value)).GroupBy(x => x.Key, StringComparer.OrdinalIgnoreCase).Select(g => g.First()).OrderByDescending(x => x.Key.Length)) names.Add(new KeyValuePair<Regex, string>(Name(x.Key), x.Value));
    }
    // A name of six letters or more is found anywhere, and spelled out with a sign between its letters. A shorter one could be a part of a plain word (Mark in "marked"), so it has to begin and end like a word, or likeThis
    static Regex Name(string s) {
        const string before = @"(?:(?<![\p{L}])|(?<=\p{Ll})(?=\p{Lu}))", after = @"(?:(?![\p{L}])|(?<=\p{Ll})(?=\p{Lu}))"; string e = Regex.Escape(s), any = "(?i:" + e + ")";
        if (s.Length < 3) return new Regex(@"(?<![\p{L}\p{N}])" + any + @"(?![\p{L}\p{N}])", C);
        if (s.Length < 6) return new Regex(before + any + (s.Length > 3 ? "(?:(?i:s|s?pc|laptop|gaming|mods?|games?)(?!" + @"\p{L})|" + after + ")" : after), C);
        return new Regex(any + (s.All(char.IsLetterOrDigit) ? "|" + before + "(?i:" + string.Join("[ ._-]?", s.Select(c => c.ToString())) + ")" + after : ""), C);
    }
    [DllImport("netapi32", CharSet = CharSet.Unicode)] static extern int NetUserGetInfo(string server, string user, int level, out IntPtr buf);
    [DllImport("netapi32")] static extern int NetApiBufferFree(IntPtr buf);
    static IEnumerable<KeyValuePair<string, string>> OwnNames() {  // of this PC and its player; the full name too, which Windows keeps apart
        string full = ""; IntPtr b; if (NetUserGetInfo(null, Environment.UserName, 10, out b) == 0) try { full = Marshal.PtrToStringUni(Marshal.ReadIntPtr(b, 3 * IntPtr.Size)); } finally { NetApiBufferFree(b); }
        return Own(Environment.UserName, Path.GetFileName(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile)), full, Environment.MachineName, Environment.UserDomainName);
    }
    static string Bare(string s) { return new string(s.Normalize(NormalizationForm.FormD).Where(c => char.GetUnicodeCategory(c) != UnicodeCategory.NonSpacingMark).ToArray()).Normalize(NormalizationForm.FormC); }
    public static List<KeyValuePair<string, string>> Own(string user, string profile, string full, string pc, string domain) {  // each name whole, in its parts, and without its accents
        var l = new List<KeyValuePair<string, string>>(); Action<string, string> one = (n, s) => { if (!Nobody.Contains(n)) l.Add(new KeyValuePair<string, string>(n, s)); };
        Action<string, string> add = (n, s) => { if (string.IsNullOrEmpty(n)) return; foreach (string x in new[] { n, Bare(n) }) { one(x, s); foreach (string w in Regex.Split(x, @"[^\p{L}\p{N}]+")) if (w.Length >= 3 && !Regex.IsMatch(w, @"^\d{1,4}$")) one(w, s); } };
        add(user, "[name]"); add(profile, "[name]"); add(full, "[name]"); add(pc, "[pc]"); add(domain, "[pc]"); return l;
    }
    static string R(string s, string what, string by, RegexOptions o = I) { return Regex.Replace(s, what, by, o); }
    const string Unseen = "\u00AD\u034F\u115F\u1160\u17B4\u17B5\u180E\u2800\u3164\uFFA0\uFE00\uFE01\uFE02\uFE03\uFE04\uFE05\uFE06\uFE07\uFE08\uFE09\uFE0A\uFE0B\uFE0C\uFE0D\uFE0E";  // .NET calls these letters or dashes, but nobody sees them
    static string Even(string s) {  // one way to write each letter, and nothing that can't be seen: control signs, letters that turn the direction, halves of a letter
        var b = new StringBuilder(s.Length);
        for (int i = 0; i < s.Length; i++) {
            char c = s[i];
            if (char.IsHighSurrogate(c) && i + 1 < s.Length && char.IsLowSurrogate(s[i + 1])) { UnicodeCategory p = CharUnicodeInfo.GetUnicodeCategory(s, i++); if (p != UnicodeCategory.Format && p != UnicodeCategory.PrivateUse && (c < '\uDB40' || c > '\uDB43')) b.Append(c).Append(s[i]); continue; }  // DB40: letters nobody sees
            if (char.IsSurrogate(c)) continue;
            if (Unseen.IndexOf(c) >= 0) continue; UnicodeCategory u = char.GetUnicodeCategory(c);
            if (c == '\n' || c == '\t') b.Append(c); else if (u == UnicodeCategory.LineSeparator || u == UnicodeCategory.ParagraphSeparator) b.Append('\n');
            else if (u != UnicodeCategory.Control && u != UnicodeCategory.Format && u != UnicodeCategory.OtherNotAssigned && u != UnicodeCategory.PrivateUse) b.Append(c);
        }
        return b.ToString().Normalize(NormalizationForm.FormKC);
    }
    // Signs written the way a link (%40) or a web page (&commat; &#64;) writes them become the signs, so that they hide nothing
    static readonly string[] Signs = { "commat", "@", "num", "#", "ast", "", "grave", "'", "lpar", "(", "rpar", ")", "lbrack", "[", "lsqb", "[", "rbrack", "]", "rsqb", "]", "sol", "/", "bsol", "\\", "colon", ":", "period", ".", "lowbar", "_", "vert", "/", "verbar", "/", "dollar", "$", "percnt", "%", "equals", "=", "nbsp", " ", "Tab", " ", "NewLine", " " };
    static string Plain(string t) {
        for (int k = 0; k < 3; k++) {
            string was = t; t = R(t, "%25(?=[0-9A-F]{2})", "%");
            t = Regex.Replace(t, "(?:%[0-9A-F]{2})+", m => { var b = new byte[m.Length / 3]; for (int i = 0; i < b.Length; i++) b[i] = Convert.ToByte(m.Value.Substring(3 * i + 1, 2), 16); string s = Encoding.UTF8.GetString(b); return s.IndexOf('\uFFFD') >= 0 ? m.Value : R(s, @"[\x00-\x1f\x7f]", " "); }, I);
            t = Regex.Replace(t, @"&(#\d{1,7}|#x[0-9A-F]{1,6}|[A-Z][A-Z0-9]{1,30});", m => {
                string n = m.Groups[1].Value; int at = Array.IndexOf(Signs, n), c; if (at >= 0 && at % 2 == 0) return Signs[at + 1];
                if (n[0] != '#') { string s = System.Net.WebUtility.HtmlDecode(m.Value); return s == m.Value ? "& " + n + ";" : s; }
                bool hex = n[1] == 'x' || n[1] == 'X'; c = int.Parse(n.Substring(hex ? 2 : 1), hex ? NumberStyles.HexNumber : NumberStyles.None, CultureInfo.InvariantCulture); return c < 32 || c > 0x10FFFF || c >= 0xD800 && c < 0xE000 ? " " : char.ConvertFromUtf32(c); }, I);
            if (t == was) break; t = Even(t);
        }
        return t;
    }
    public void Learn(string log) { others = others.Concat(Others(Even(log))).Distinct().OrderByDescending(x => x.Length).ToList(); }  // names one line gives away are taken out of every other line too
    static IEnumerable<string> Others(string t) {  // names friends gave themselves, as the mod's messages show them
        const string said = "(?:says|told): ";
        string[] pats = { said + "(.{1,16}?) (?:joined|left|lost the connection|is back|isn't answering|is here|has picked you up|got you|saved a dupe|gives you a dupe|invites you to|can't be moved just now|doesn't want to be picked up|has hold of that|has to get up first|is in noclip|is carrying you)",
            said + @"You're playing with (.{1,16}?)\s*$", said + "Your .{1,40} isn't quite the same as (.{1,16}?)'s:", "Join (.{1,16}?) At ", @"Options > Places > Join (.{1,16}?)\s*$", said + ".{1,80} by (.{1,16}?): right click puts it down", said + "You (?:weren't|couldn't be) put next to (.{1,16}?): " };
        var l = pats.SelectMany(x => Regex.Matches(t, x, M).Cast<Match>().Select(m => m.Groups[1].Value)).Concat(Regex.Matches(t, said + @"Not ready: (.{1,200}?)\. Click Start The Race", M).Cast<Match>().SelectMany(m => m.Groups[1].Value.Split(new[] { ", " }, StringSplitOptions.None)));
        return l.Select(x => x.Trim()).Where(x => x != "" && !Regex.IsMatch(x, @"^(Player \d+|Driver \d+|A friend|The host|Your friend.s game|Somebody|You|\[.*\])$", I)).Distinct().OrderByDescending(x => x.Length).ToList();
    }
    static bool Version(string before) { return Regex.IsMatch(before, @"(\b(series|version|ver\.?|build|vodka|kerosene|vicehook|fursuit|driver)\s*|\bv)$", I); }
    // Folders. In a log a path goes to the end of its line, because folders have spaces in their names; only a program or a log keeps its own name. In what
    // somebody typed the sentence goes on after it, so there it ends with the word after the last slash, and the words after that which begin with a big letter
    const string Way = @"(?:(?:\bfile:/+)?(?:[a-z]:\\|(?<![a-z])[a-z]:/|(?<![a-z])[a-z]:(?=[\w.-]+(?: [\w.-]+)?\\))|(?<!\S)~[\\/]|\$?\bHOME/|%\w+%[\\/]|\\\\|(?<![\w/])/(?:mnt|media|volumes|users|home)/|[\\/](?:users|home)[\\/]|\bUsers\\|\bUsers/(?=[^\s/]+/)|\b(?:OneDrive|Dropbox|Google Drive|iCloud ?Drive)\s*(?=[\\/(]|- ))";
    static string Folders(string t, bool typed) {
        if (!typed) return Regex.Replace(t, Way + @"[^\r\n""]*", m => { Match last = Regex.Match(m.Value, @"[\\/]([\w.-]+\.(?:asi|dll|exe|log|ini))\b([^\\/]*)$", I); return last.Success ? "[folder]/" + last.Groups[1].Value + last.Groups[2].Value : "[folder]"; }, I);
        t = Regex.Replace(t, Way + @"(?:[^\\/\r\n""]*[\\/])*[^\s\\/""]*(?-i:(?: (?:-|\p{Lu}[^\s\\/""]*|\d+(?!\S)))*)", "[folder]", I);
        return R(t, @"(?<![^\s\[\]])[^\s\[\]]*\\[^\s\[\]]*(?: [^\s\[\]]*\\[^\s\[\]]*)*", "[folder]");
    }
    string Core(string t, bool typed) {
        t = Plain(t);
        t = R(t, @"-----BEGIN [^\n]*(?:\n[A-Z0-9+/=]{1,100}(?=\n|$))*(?:\n-----END[^\n]*)?", Left);
        var done = new Dictionary<string, string>(); return string.Join("\n", t.Split('\n').Select(x => { string r; if (!done.TryGetValue(x, out r)) done[x] = r = Line(x, typed); return r; }));
    }
    string Line(string t, bool typed) {  // one line at a time: no rule reaches into the next one, and a log with a hundred thousand lines stays quick
        if (t.Trim() == "") return t;
        t = Regex.Replace(t, @"[\x21-\x7e]{300,}", "[code]");  // no word is that long, and the rules below would take minutes for it
        if (typed) t = string.Join(" ", Regex.Split(t, @"(?<=[.!?])\s+").Select(y => Told.IsMatch(y) ? LeftWords : y));  // only the sentence with it
        else if (t.Length > 4000) return "[a very long line was left out here]"; else if (Secret.IsMatch(t)) return Left;
        t = Story.Replace(t, m => m.Groups[1].Value + Regex.Replace(m.Groups[2].Value, @"\(name hidden\)|(?<![0-9A-Za-z_])(?!0x)[A-Za-z_][A-Za-z0-9_.]{2,}", "(name hidden)"));  // the story's scripts and missions: the numbers stay, words go
        // files of the player's own: a picture, a film, a song, a document
        const string own = @"\.(?:jpe?g|png|gif|webp|heic|bmp|mp4|mkv|avi|mov|webm|mp3|wav|ogg|flac|m4a|docx?|xlsx?|pdf|pptx?|zip|rar|7z)\b";
        t = R(t, @"""[^""\n]{1,200}" + own + "\"", "[file]"); t = R(t, (typed ? @"(?<![^\s""'()\[\]:;,\\/])[^\s""'()\[\]:;,\\/]+" : @"(?<![^""'()\[\]:;,\\/\n])[^""'()\[\]:;,\\/\n]+") + own, typed ? "[file]" : " [file]");
        t = Folders(t, typed);
        t = R(t, @"(?:""[^""\n]{1,64}""|(?<![\p{L}\p{N}._%+'-])[\p{L}\p{N}._%+'-]+)\s*(?:@|\(at\)|[\[({]\s*(?:at|@|\(at\))\s*[\])}])\s*(?:[\p{L}\p{N}-]+(?:\.[\p{L}\p{N}-]+)*(?:\.|\s*[\[({]\s*dot\s*[\])}]\s*|\s+dot\s+)\p{L}{2,}(?:\.\p{L}{2,})*|\[[^\]\n]*\])", "[email]");
        t = R(t, @"(?<![\p{L}\p{N}._%+-])[\p{L}\p{N}._%+-]+@[\p{L}\p{N}][\p{L}\p{N}.-]*", "[email]");
        t = R(t, @"(?<![\w.+-])[\w.+-]+(?:\s+dot\s+[\w+-]+){0,8}\s+at\s+[\w-]+(?:\s+dot\s+[\w-]+){1,8}|(?<![\w.+-])[\w.+-]+\s+at\s+(?:g(?:oogle)?mail|outlook|hotmail|yahoo|icloud|proton(?:mail)?|gmx)\b(?:\.\w+)*", "[email]");
        t = R(t, @"\b[a-z][a-z0-9+.-]{1,15}:/{2,}\S+|(?<![\w:/])//+[\w.-]+\S*|\bwww\.\S+|(?<!\S)\S*\bipv6-literal\b\S*|(?<![\p{L}\p{N}-]\.?)(?:[\p{L}\p{N}-]+\.)+(?:com|net|org|gg|io|me|tv|ly|app|dev|xyz|de|uk|fr|nl|eu|ru|info|biz|co|ca|ch|pl|se|cz|jp|cn|br|au|nz|top|site|online|store|shop|cloud|club|pro|cc|ws|example|local|lan|internal|box|team|social)\b(?:[/:]\S*)?|(?<![\w-]\.?)(?:[\w-]+\.)+[a-z]{2,8}/(?=\w)\S+", "[link]");
        t = R(t, @"(?<![\w.])@[A-Z][\w-]{2,}", "[name]");
        // What a label says it is
        t = R(t, @"\b(gamer\s?tag|psn(?: id)?|user\s?names?|nick\s?names?|user|login|account(?: name)?|profile(?: name)?|display ?name|discord(?: name| tag)?|full ?name|ssid|(?:logged|signed) (?:in|on) as)(\s*[:=]\s*|(?<=as)\s+)(?![\s\[]|(?:none|null|failed|missing|ok|unknown|yes|no|true|false|\d{1,3})\b)[^\n,;""]+", "$1$2[name]");
        if (typed) t = R(t, @"\b(steam|epic|xbox|insta(?:gram)?|twitter|telegram|signal|snap(?:chat)?|twitch|facebook|tiktok|youtube)(\s*[:=]\s*|\s+is\s+(?=\S*[\d_.]\w))(?![\s\[])\S+", "$1$2[name]");
        t = R(t, @"\b(gamer\s?tag|psn(?: id)?|user\s?name|nick\s?name|my (?:real |full |last |first )?name|discord(?: name| tag)?)(\s+is\s+|'s\s+)(?![\s\[])[^\n,;.""]{1,40}", "$1$2[name]");
        t = R(t, @"\b(gamer\s?tag|psn|discord)(\s+)(?=[\w.#-]*(?:[\d_#]|(?-i:\p{Ll}\p{Lu})))[\w.#-]+", "$1$2[name]");
        t = R(t, @"\b(host ?name|computer ?name|pc ?name)(\s*[:=]\s*|\s+is\s+|\s+)(?!is\b)(?=\S*[-\d]|(?<=[:=]\s*)\S)[^\s\[,;]+", "$1$2[pc]");
        t = R(t, @"\b(serial(?: ?number| ?no\.?)?|s/n|hwid|imei|(?:machine|device|product) ?id)(\s*[:=]\s*|\s+is\s+|\s+)(?=[\w-]*\d)[\w-]{4,}", "$1$2[id]");
        t = R(t, @"\b(xuid|steam ?id\w{0,2}|steam friend code|friend code|(?:rockstar|social ?club|epic|xbox|account|user|player|profile|discord) ?id)(\s*[:=]\s*|\s+is\s+|\s+)(?=[\w:-]*\d)[\w:-]{4,}", "$1$2[id]");
        t = R(t, @"\b(id\W{1,3})\d{7,}\b", "$1[id]"); t = R(t, @"\bSTEAM_\d:\d:\d+|\[[A-Z]:\d:\d{3,}(?::\d+)?\]", "[id]");
        t = Regex.Replace(t, @"(?<!\b(?:error|exit|status|stop|crash|fault|exception|result|return|source|zip)\s*)\b(codes?)((?:\s*[:=]\s*|\s+(?:is|was)\s+|\s+)['""(]?)(?!0x)(?=[A-Z-]*\d)[A-Z0-9][A-Z0-9-]{3,}", "$1$2[code]", I);
        t = R(t, @"\b((?:[Ll]obby|[Pp]arty|[Rr]oom|[Ii]nvite)(?:\s*[:=]\s*|\s+))(?=[A-Z-]*\d)(?=[\d-]*[A-Z])[A-Z0-9-]{4,}\b", "$1[code]", C);
        t = R(t, @"\bryk(?:ers)?-(?!mod\b|logs\b|test\b)[A-Z0-9][A-Z0-9-]{2,}|\bryk(?: +(?=[A-Z]*\d)[A-Z0-9]{4}\b){2,}", "[code]");
        t = Regex.Replace(t, @"(?<![A-Za-z0-9_])(?!larp_|vodka_|rykers_|kerosene_|vice_|vicehook_|gm_|rp_|ttt_|ph_|surf_|d[123]_|ep[12]_)[A-Za-z][A-Za-z0-9]*(?:_[A-Za-z0-9]+)+", m => names.Any(n => n.Key.IsMatch(m.Value)) ? "[name]" : "(name hidden)", I);  // and every other name_of_this_kind of the game; gm_ and the like are places players name in a report
        int f = 0;
        foreach (string o in others) { string by = "[friend " + ++f + "]", e = Regex.Escape(o); t = o.Length >= 3 ? R(t, "(?<![A-Za-z0-9])" + e + "(?![A-Za-z0-9])", by) : Regex.Replace(t, "((?:says|told): |Join |by )" + e + "(?=[ :])", "$1" + by, M); }
        foreach (var x in names) t = x.Key.Replace(t, x.Value);
        t = R(t, @"(?<![\w.])[\w.]{2,32}#\d{4}\b", "[name]");  // Discord's old names
        t = R(t, @"\b(?:DESKTOP|LAPTOP|WIN)-[A-Z0-9]{6,15}\b|\b\w+-(?:PC|LAPTOP|DESKTOP|NAS)\b", "[pc]", C);  // what Windows calls a PC by itself
        t = R(t, @"\bS-1-\d{1,2}(?:-\d+){2,}", "[id]");
        t = R(t, @"\b[0-9A-F]{8}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{12}\b", "[id]");
        t = R(t, @"(?<![0-9A-F:-])(?:[0-9A-F]{2}[:-]){5}[0-9A-F]{2}(?![0-9A-F:-])|(?<![\w.])[0-9A-F]{4}\.[0-9A-F]{4}\.[0-9A-F]{4}(?![\w.])|(?<=\bmac(?: address)?\W{1,3})[0-9A-F]{12}\b", "[id]");
        string all = t; const string dot = @"(?:\.|\s*\[\.\]\s*|\s*\(\.\)\s*|\s+\.\s+)";
        t = Regex.Replace(t, @"(?<![\d.])(\d{1,3})" + dot + @"(\d{1,3})" + dot + @"(\d{1,3})" + dot + @"(\d{1,3})(?!\d|\.\d)", m => {  // "server 1.2.3.4" is an address, "version 1.2.3.4" isn't; but no version of ours begins with 50 or more
            int[] n = Enumerable.Range(1, 4).Select(k => int.Parse(m.Groups[k].Value)).ToArray();
            return n.Any(x => x > 255) || m.Value == "127.0.0.1" || m.Value == "0.0.0.0" || n[0] < 50 && Version(all.Substring(Math.Max(0, m.Index - 14), Math.Min(14, m.Index))) ? m.Value : "[address]"; });
        t = Regex.Replace(t, @"(?<!\d)(?:\d{1,3}-){3}\d{1,3}(?![\d-])", m => m.Value.Count(char.IsDigit) >= 7 && m.Value.Split('-').All(x => int.Parse(x) < 256) ? "[address]" : m.Value);
        t = R(t, @"(?<=\bip\b\W{1,3})\d{1,3}(?:[, ]\d{1,3}){3}\b", "[address]");
        t = Regex.Replace(t, @"(?<![0-9A-Za-z_:.])(?:[0-9A-Fa-f]{0,4}:){2,8}[0-9A-Fa-f]{0,5}(?![0-9A-Za-z_:])", m => {
            int parts = m.Value.Split(':').Length, digits = m.Value.Count(Uri.IsHexDigit);
            return digits >= 3 && (m.Value.Contains("::") || parts >= 6 || parts >= 4 && Regex.IsMatch(m.Value, "[A-Fa-f]")) ? "[address]" : m.Value; });
        // Codes by their form: long ones, and groups of letters and numbers as on a card with a game's code
        t = R(t, @"(?<![0-9A-F])[0-9A-F]{32,}(?![0-9A-F])|(?<![0-9A-Z])(?=[0-9A-F]*[A-F])(?=[0-9A-F]*\d)[0-9A-F]{16,}(?![0-9A-Z])", "[code]");
        t = R(t, @"(?<![A-Z0-9+/_-])(?=[A-Z0-9+/_-]*\d)(?=[A-Z0-9+/_-]*[A-Z])[A-Z0-9+/_-]{40,}={0,2}", "[code]");
        t = R(t, @"(?<![A-Za-z0-9])(?=[A-Za-z]*\d)(?=[A-Z0-9]*[a-z])(?=[a-z0-9]*[A-Z])[A-Za-z0-9]{20,}|(?<![A-Za-z0-9])(?!0X)(?=[A-Z]*\d)(?=\d*[A-Z])[A-Z0-9]{10,}(?![a-z])|(?<![\w-])(?=[A-Z0-9-]*(?:[A-Z]\d|\d[A-Z]|\d-[A-Z]|[A-Z]-\d))(?:[A-Z0-9]{4}(?:-[A-Z0-9]{4})+|[A-Z0-9]{5}(?:-[A-Z0-9]{5})+)(?![\w-])", "[code]", C);
        // Numbers: a telephone, a card, a bank account
        t = R(t, @"\+\d[\d ()./-]{7,}\d|(?<![\w.-])(?:\(\d{3}\)|\d{3})[ .-]{1,2}\d{3}[ .-]\d{4}(?!\w|[.-]\d)|(?<![\w.-])0\d{2,4}[ /-]\d{5,9}(?!\w)|(?<=\b(?:tel|phone|mobile|whatsapp)\W{1,3})\+?\d[\d ()./-]{5,}\d|(?<![\w.-])\d{4}(?:([ -])\d{4}\1\d{4}\1\d{1,4}|[ -]\d{6}[ -]\d{5})(?!\w)|(?<![\w-])\d{3}-\d{2}-\d{4}(?![\w-])", "[number]");
        if (typed) t = Regex.Replace(t, @"(?<![\w.:-])0\d{2,4}(?:[ /-]\d{2,8}){1,3}(?![\w-])|(?<![\w.:-])0\d{9,12}(?![\w-])", m => m.Value.Count(char.IsDigit) >= 9 ? "[number]" : m.Value);
        t = R(t, @"\b[A-Z]{2}\d{2}(?: ?[A-Z0-9]{4}){3,7}(?: ?[A-Z0-9]{1,3})?\b", "[number]", C);
        t = R(t, @"(?<![\w.])\d{15,20}(?![\w.])", "[id]");  // accounts
        return !typed && Secret.IsMatch(t) ? Left : t;  // the last look
    }
    // Logs, for the file on the Desktop; doing it twice changes nothing more
    // The save lock says only the end of a long folder, "...ustermann\AppData": half a name is a name as well, and no rule knows it
    public string Log(string t) { return Core(Regex.Replace(Even(Regex.Replace(t.Replace("\r\n", "\n").Replace('\r', '\n'), @"\x1b\[[0-9;?]*[ -/]*[@-~]", "")), @"\.\.\.[^\\\n]{1,64}(?=\\)", "..."), false); }  // first the colours of the launcher's log
    // What goes into an issue: the same, and nothing that GitHub or a chat would act on: @name calls people, #1 links, ` ends a block. No folder but in brackets
    public string Public(string t) { return Issue(t, false); }
    public string Words(string t) { return Issue(t, true); }
    string Issue(string t, bool typed) {
        t = Even((t ?? "").Replace("\r\n", "\n").Replace('\r', '\n'));
        for (int k = 0; k < 4; k++) { string was = t; t = Once(t, typed); if (t == was) break; }  // what is taken out can bring two halves of something together
        return t;
    }
    string Once(string t, bool typed) {
        t = Plain(t);  // first the signs of its writing, or they'd cut a secret in two
        t = t.Replace('`', '\''); t = R(t, @"<([^<>\n]*)>", "($1)"); t = R(t, @"^([ \d.)+-]*)>+", "$1)", I | M).Replace('<', '(').Replace("*", "").Replace("|", "/").Replace("\t", " "); t = R(t, "~{2,}", ""); t = R(t, @"\$(?!\d)", "");
        t = Core(t, typed);
        t = R(t, @"(?<![^\s\[\]])[^\s\[\]]*\\[^\s\[\]]*", "[folder]");
        t = R(t, @"(?<![\w.])@[\w-][\w./-]*", "[name]"); t = t.Replace("@", "(at)");
        t = R(t, @"\bGH-(?=\d)", "GH "); t = R(t, @"\s?#+(?=\w)", " nr "); t = t.Replace("#", "");
        t = R(t, @"^[ ]*(?:[-=_][ ]*)+$", "", I | M);
        t = R(t, @"[ ]{2,}", " "); t = R(t, @"\n{3,}", "\n\n"); t = t.Replace("](", "] (").Replace("]:", "] :");
        return string.Join("\n", t.Split('\n').Select(x => x.Trim())).Trim();
    }
    public static bool Took(string clean) { return Regex.IsMatch(clean, @"\[(?:name|pc|org|code|email|link|id|address|folder|file|number|key|friend \d+|a line .*?|a very .*?|some words .*?)\]"); }
}

public sealed class Mark { public string Stamp, Kind, Note, Mode; public bool Idea; public int Stars; }  // one line of Rykers\bug-marks.txt (bugmark.h, feedback.h)

// ---- What goes in ----
public sealed class Facts {
    public readonly Where At; public readonly Cleaner Clean;
    public string Mod = "", Hook = "", Menu = "", Runner = "", Gpu = "", Crash = ""; public List<string> About = new List<string>(), Errors = new List<string>(), FromApp = new List<string>(); public List<Mark> Marks = new List<Mark>();
    public const int MostMarks = 10, MostErrors = 5;
    static readonly string[] Kinds = { "Crash or freeze", "Spawning", "Tools", "Looks or graphics", "Saves", "Menu", "Other", "I wish...", "This was fun", "Too hard to find", "Something else" };
    static readonly string[] Modes = { "sandbox, saving for real", "sandbox", "story", "waiting for the story save", "switching" };

    public static string In(string dir, string file) { return string.IsNullOrEmpty(dir) ? "" : Path.Combine(dir, file); }  // no folder: no file, never one of where we happen to run
    public static string Tail(string file, long most) {  // the last part, from a whole line on; the game may still be writing it. Nothing there or not to be read: ""
        try {
            using (var s = new FileStream(file, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete)) {
                long from = Math.Max(0, s.Length - most); s.Seek(from, SeekOrigin.Begin); var b = new byte[Math.Min(most, s.Length)]; int k = 0, r;
                while (k < b.Length && (r = s.Read(b, k, b.Length - k)) > 0) k += r;
                string t = new UTF8Encoding(false, false).GetString(b, 0, k).TrimStart('\uFEFF'); int cut = from > 0 ? t.IndexOf('\n') : -1; return from > 0 && cut < 0 ? "" : t.Substring(cut + 1);
            }
        } catch (IOException) { return ""; } catch (UnauthorizedAccessException) { return ""; } catch (ArgumentException) { return ""; } catch (NotSupportedException) { return ""; }
    }
    static string Start(string file) { try { using (var s = new FileStream(file, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete)) { var b = new byte[65536]; int k = s.Read(b, 0, b.Length); return Encoding.UTF8.GetString(b, 0, k); } } catch (IOException) { return ""; } catch (UnauthorizedAccessException) { return ""; } catch (ArgumentException) { return ""; } }
    static string Last(string t, string pat) { Match m = Regex.Match(t, pat, RegexOptions.RightToLeft | RegexOptions.CultureInvariant); return m.Success ? m.Groups[1].Value : ""; }
    static string[] Files(string dir, string what) { try { return Directory.Exists(dir) ? Directory.GetFiles(dir, what) : new string[0]; } catch (IOException) { return new string[0]; } catch (UnauthorizedAccessException) { return new string[0]; } }
    static string[] Dirs(string dir) { try { return Directory.Exists(dir) ? Directory.GetDirectories(dir) : new string[0]; } catch (IOException) { return new string[0]; } catch (UnauthorizedAccessException) { return new string[0]; } }
    static string Number(string s) { Match m = Regex.Match(s ?? "", @"\d{1,4}(?:\.\d{1,5}){1,3}(?:-(?:alpha|beta|rc)[.\d]*)?"); return m.Success ? m.Value : ""; }  // a version, nothing else around it
    static string First(params string[] l) { return l.FirstOrDefault(x => !string.IsNullOrEmpty(x)) ?? ""; }

    public Facts(Where at, Cleaner cleaner = null) {
        At = at; Clean = cleaner ?? new Cleaner();
        string vice = In(at.Mods, "ViceHook.log"), head = Start(vice), log = Tail(vice, 2 << 20); Clean.Learn(log);
        Mod = First(Number(at.Mod), Number(Tail(In(at.Mods, @"Rykers\version.txt"), 200)), Last(log, @"Rykers Mod (\d[\w.-]{0,20})"));
        Hook = First(Number(at.Hook), Last(head, @"\] ViceHook (\d+\.\d+\.\d+)")); Menu = First(Number(at.Menu), Last(log, @"\[Kerosene\] v(\d[\w.-]{0,20}) ready"), Last(head, @"\[Kerosene\] v(\d[\w.-]{0,20}) ready"));
        Runner = First(Number(at.Runner), Last(log, @"Rykers Mod [\w.-]{1,20}, Vodka v?(\d[\w.-]{0,20})"), Last(head, @"Rykers Mod [\w.-]{1,20}, Vodka v?(\d[\w.-]{0,20})"));
        Machine m = Machine.Read(); Gpu = Clean.Public(m.Gpu);
        Func<string, string> or = s => s == "" ? "not known" : s;
        About.Add("Rykers Mod " + or(Mod) + ", " + (at.Edition ?? "public") + " edition");
        About.Add("ViceHook " + or(Hook) + ", Kerosene " + or(Menu) + ", " + at.Called + " " + or(Runner)); About.Add(Clean.Public(m.Windows));
        About.Add("Graphics: " + or(Gpu)); About.Add("Memory: " + or(m.Memory));
        // Addons that are on: what the mod said when it read them the last time
        List<string> on = new List<string>(), read = null;
        foreach (Match x in Regex.Matches(log, @"addons: (?:(loaded) ([a-z0-9_-]{1,32}) ([\w.-]{1,20}) \(|\d+ loaded, \d+ refused)")) { if (x.Groups[1].Success) on.Add(x.Groups[2].Value + " " + x.Groups[3].Value); else { read = on; on = new List<string>(); } }
        read = read ?? on;
        if (read.Count > 0) About.Add("Addons on: " + string.Join(", ", read.Take(12).Select(x => Clean.Public(x))) + (read.Count > 12 ? " and " + (read.Count - 12) + " more" : "")); else About.Add("Addons on: none that I know of");
        ReadMarks(); ReadErrors(log); ReadCrash();
        foreach (string x in (at.AppErrors ?? new string[0]).Reverse().Take(3).Reverse()) { string c = Cut(Clean.Public(x), 200); if (c != "" && !c.Contains(Cleaner.Left)) FromApp.Add(c); }
    }
    public static string Cut(string s, int most) { if (s.Length <= most) return s; int n = most - 3; if (char.IsHighSurrogate(s[n - 1])) n--; return s.Substring(0, n) + "..."; }

    void ReadMarks() {
        var sent = new HashSet<string>(Receipt.Read(At.Mods)); string since = DateTime.Now.AddDays(-7).ToString("yyyy-MM-dd HH:mm:ss", CultureInfo.InvariantCulture);
        foreach (string l in Tail(In(At.Mods, @"Rykers\bug-marks.txt"), 64 << 10).Split('\n').Select(x => x.TrimEnd())) {
            Match m = Regex.Match(l, @"^(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d) (.*)$"); if (!m.Success || string.CompareOrdinal(m.Groups[1].Value, since) < 0) continue;
            string all = m.Groups[2].Value; int at = all.IndexOf(", note: ", StringComparison.Ordinal); string note = at < 0 ? "" : all.Substring(at + 8), before = at < 0 ? all : all.Substring(0, at);
            var k = new Mark { Stamp = m.Groups[1].Value, Idea = before.StartsWith("idea,", StringComparison.Ordinal), Note = Cut(Clean.Words(note), 160) }; Match st = Regex.Match(before, @", ([1-5]) of 5 stars"); if (st.Success) k.Stars = st.Groups[1].Value[0] - '0';
            k.Kind = Kinds.FirstOrDefault(x => Regex.IsMatch(before, "kind: " + Regex.Escape(x) + "(?:,|$)")) ?? ""; k.Mode = k.Idea ? "" : Modes.FirstOrDefault(x => before.StartsWith(x, StringComparison.Ordinal)) ?? "";
            Marks.Add(k);
        }
        Marks = Marks.Skip(Math.Max(0, Marks.Count - MostMarks)).Where(x => !sent.Contains(x.Stamp)).ToList();  // feedback.h counts the same way
    }
    void ReadErrors(string vice) {  // our own lines only, and of those only ones in which nothing had to be hidden
        var bad = new Regex(@"\b(?:errors?|fail(?:ed|s|ure)?|couldn't|can't be|refused|exception|broken|damaged|crash(?:ed)?|gave up|wrong|not loaded)\b", RegexOptions.IgnoreCase);
        var skip = new Regex(@"\b(?:says|told): |bugmark: |\b0 (?:errors?|failed|refused|couldn't)|\bfriend", RegexOptions.IgnoreCase);
        Func<string, bool, int, List<string>> newest = (t, ours, most) => {  // from the end, so a huge log costs nothing
            var l = new List<string>(); string[] all = t.Split('\n');
            for (int i = all.Length - 1, tried = 0; i >= 0 && l.Count < most && tried < 300; i--) {
                string x = all[i]; if (x.Length > 1000 || !ours && !Regex.IsMatch(x, @"\blocal\.ryker\.\w+") || !bad.IsMatch(x) || skip.IsMatch(x)) continue;
                tried++; string c = Clean.Public(Regex.Replace(x.Trim(), @"^(?:\[[^\]]{1,40}\]\s*)*(?:addon local\.ryker\.\w+[^:]{0,40}:\s*)?", "")); if (c == "" || Cleaner.Took(c)) continue;
                c = Cut(c, 160); if (!l.Contains(c)) l.Insert(0, c);
            }
            return l; };
        foreach (string f in Files(At.Mods, "*.log").Where(x => Regex.IsMatch(Path.GetFileName(x), @"^(Sandbox(Saves|Input)?|Fursuit)\.log$", RegexOptions.IgnoreCase)).OrderBy(x => x)) if (Errors.Count < 2) Errors.AddRange(newest(Tail(f, 64 << 10), true, 1));
        Errors.AddRange(newest(vice, false, MostErrors - Errors.Count));
    }
    static readonly Regex Fault = new Regex(@"unix time (\d{9,11})|unhandled exception (0x[0-9a-fA-F]{1,16})(?: at ([\w.-]{1,64})\+(0x[0-9a-fA-F]{1,16}))?");
    // The runner's folders of a game, in every place where it may keep its data: larp\data, and beside the Vodka that Americas Launcher downloads
    static IEnumerable<string> DataOf(Where at) { return new[] { In(at.Larp, "data") }.Concat(at.Data ?? new string[0]).Where(d => !string.IsNullOrEmpty(d)).Select(d => d.TrimEnd('\\')).Distinct(StringComparer.OrdinalIgnoreCase).SelectMany(d => Dirs(d)); }
    void ReadCrash() {  // only the number and the place in the program; never a line as it is
        DateTime? note = CrashAt(At); if (note == null || note < DateTime.Now.AddDays(-7)) return;
        string what = "", when = ""; DateTime newest = DateTime.MinValue;
        foreach (string d in DataOf(At)) {
            string f = Path.Combine(d, "crashes.log"); if (!File.Exists(f) || File.GetLastWriteTime(f) < newest) continue; string unix = "";
            foreach (Match m in Fault.Matches(Tail(f, 256 << 10))) {
                if (m.Groups[1].Success) { unix = m.Groups[1].Value; continue; }
                string module = Regex.Replace(m.Groups[3].Value, @"^larp-image-[0-9a-f]+\.dll$", "the game"); what = m.Groups[2].Value + (module == "" ? "" : " at " + module + "+" + m.Groups[4].Value); newest = File.GetLastWriteTime(f);
                when = unix == "" ? "" : new DateTime(1970, 1, 1, 0, 0, 0, DateTimeKind.Utc).AddSeconds(long.Parse(unix)).ToLocalTime().ToString("MM-dd HH:mm", CultureInfo.InvariantCulture); unix = "";
            }
        }
        Crash = Clean.Public(what == "" ? "the game wrote a crash note, " + note.Value.ToString("MM-dd HH:mm", CultureInfo.InvariantCulture) : (when == "" ? "" : when + ", ") + what);
    }
    public static DateTime? CrashAt(Where at) {  // when the game last wrote down a crash; for the app's "Report a bug" after one. Quick: only looks at dates
        DateTime? last = null;
        foreach (string d in DataOf(at)) foreach (string f in Files(d, "crashes.log").Concat(Files(Path.Combine(d, "temp"), "*.crash.log"))) try { DateTime t = File.GetLastWriteTime(f); if (last == null || t > last) last = t; } catch (IOException) { } catch (UnauthorizedAccessException) { }
        return last;
    }

    public List<Mark> Of(bool idea) { return Marks.Where(x => x.Idea == idea).ToList(); }
    public static string Line(Mark m) { return "- " + m.Stamp.Substring(5) + " " + (m.Kind == "" ? "a moment" : m.Kind) + (m.Mode == "" ? "" : ", " + m.Mode) + (m.Stars > 0 ? ", " + m.Stars + " of 5 stars" : "") + (m.Note == "" ? "" : ": " + m.Note); }
    public string Text(bool idea) {  // the second box of the window: plain lines, cleaned already
        var l = new List<string>(); List<Mark> marks = Of(idea);
        if (idea) { l.Add(About[0]); if (marks.Count > 0) l.Add("Ideas kept in the game:"); l.AddRange(marks.Select(Line)); return string.Join("\n", l); }
        l.AddRange(About); if (Crash != "") l.Add("Last crash: " + Crash);
        if (marks.Count > 0) { l.Add("Marked in the game:"); l.AddRange(marks.Select(Line)); }
        if (FromApp.Count > 0) { l.Add("From the app:"); l.AddRange(FromApp.Select(x => "- " + x)); }
        if (Errors.Count > 0) { l.Add("Last errors of the mod:"); l.AddRange(Errors.Select(x => "- " + x)); }
        return string.Join("\n", l);
    }
    public string Kind(bool idea, string report) { Mark m = Of(idea).LastOrDefault(x => x.Kind != "" && report.Contains(Line(x))); return !idea && FromApp.Any(x => report.Contains(x)) ? "Install or uninstall" : m != null ? m.Kind : ""; }

    // ---- The whole log, cleaned, for a file on the Desktop. Only when the player ticks it ----
    public string FullLog() { return FullLog(Text(false)); }
    public string FullLog(string report) {  // report: as it stands in the window, so that a line the player deleted there isn't in the file either
        var b = new StringBuilder("RYKERS MOD LOG, cleaned. Whoever gets this file can read all of it. On GitHub that is everyone.\n\n" + report + "\n"); var l = new List<KeyValuePair<string, string>>();
        foreach (string f in Files(At.Mods, "*.log").Where(x => Regex.IsMatch(Path.GetFileName(x), @"^(ViceHook|ViceConsole|Sandbox(Saves|Input)?|Fursuit|Kerosene)\.log$", RegexOptions.IgnoreCase)).OrderBy(x => x)) l.Add(new KeyValuePair<string, string>(Path.GetFileName(f), Tail(f, Path.GetFileName(f).Equals("ViceHook.log", StringComparison.OrdinalIgnoreCase) ? 700 << 10 : 100 << 10)));
        foreach (string d in DataOf(At)) l.Add(new KeyValuePair<string, string>("crashes.log of the game", Tail(Path.Combine(d, "crashes.log"), 40 << 10)));
        l.Add(new KeyValuePair<string, string>("game.log of the launcher", Tail(In(At.Launcher, @"logs\game.log"), 200 << 10)));
        string raw = string.Join("\n", l.Where(x => x.Value.Trim() != "").Select(x => "\n==== " + x.Key + " ====\n" + x.Value.TrimEnd()));  // together, so that a name one log gives away is known in all of them
        return b.Append(Clean.Log(raw)).Append("\n").ToString();
    }
    public string SaveLog() { return SaveLog(Text(false)); }
    public string SaveLog(string report) {  // the file's path
        if (string.IsNullOrEmpty(At.Desktop) || !Directory.Exists(At.Desktop)) throw new IOException("no Desktop"); string f = Path.Combine(At.Desktop, "Rykers Mod log " + DateTime.Now.ToString("yyyy-MM-dd HHmmss", CultureInfo.InvariantCulture) + ".txt");
        File.WriteAllText(f, FullLog(report).Replace("\n", "\r\n"), new UTF8Encoding(true)); return f;
    }
}

public static class Receipt {  // Rykers\reports-sent.txt: the times of the marks that were posted, for My Reports in the game. Nothing else
    static string At(string mods) { return Facts.In(mods, @"Rykers\reports-sent.txt"); }
    public static string[] Read(string mods) { return Facts.Tail(At(mods), 64 << 10).Split('\n').Select(x => x.Trim()).Where(x => Regex.IsMatch(x, @"^\d{4}-\d\d-\d\d \d\d:\d\d:\d\d$")).ToArray(); }
    public static bool Write(string mods, IEnumerable<string> stamps) {
        string f = At(mods); if (f == "") return false; string[] l = Read(mods).Concat(stamps).Distinct().ToArray(); if (!Directory.Exists(Path.GetDirectoryName(f))) return false;
        try { File.WriteAllLines(f + ".new", l.Skip(Math.Max(0, l.Length - 200)), new UTF8Encoding(false)); if (File.Exists(f)) File.Replace(f + ".new", f, null); else File.Move(f + ".new", f); return true; } catch (IOException) { return false; } catch (UnauthorizedAccessException) { return false; }
    }
}

// ---- The issue ----
public sealed class Issue {  // Title, Words and Report as they stand in the window, cleaned
    public const string New = "https://github.com/rykerrrrr/rykers-mod/issues/new";
    public const int Most = 2000;  // letters in the address. GitHub takes about 8000, but Windows hands a browser no more than 2083
    public const string NoRoom = "(Not all of it fitted here. The whole text is on your clipboard: press Ctrl+A in this box, then Ctrl+V.)";
    public bool Idea, Cut; public string Title, Words, Report, Address;  // Cut: not all of it is in the address, so Whole() belongs on the clipboard
    public string Whole() { return Title + "\n\n" + (Words == "" ? "" : Words + "\n\n") + Report + "\n"; }
    static string Enc(string s) {
        var b = new StringBuilder();
        for (int i = 0; i < s.Length; i++) { char c = s[i]; if (c < 128 && (char.IsLetterOrDigit(c) || "-._~,:;()/!".IndexOf(c) >= 0)) b.Append(c); else if (c == ' ') b.Append('+'); else { int n = char.IsHighSurrogate(c) && i + 1 < s.Length ? 2 : 1; b.Append(Uri.EscapeDataString(s.Substring(i, n))); i += n - 1; } }
        return b.ToString();
    }
    static string Fit(string s, int room) {  // as much of its beginning as fits, up to a whole word or line
        if (Enc(s).Length <= room) return s; int a = 0, z = s.Length; while (a < z) { int mid = (a + z + 1) / 2; if (Enc(Whole_(s, mid)).Length <= room) a = mid; else z = mid - 1; }
        string t = Whole_(s, a); int at = t.LastIndexOfAny(new[] { '\n', ' ' }); return at > t.Length / 2 ? t.Substring(0, at) : t;
    }
    static string Whole_(string s, int n) { return s.Substring(0, n > 0 && n < s.Length && char.IsHighSurrogate(s[n - 1]) ? n - 1 : n); }
    public Issue(Facts f, bool idea, string words, string report) {
        Idea = idea; Words = f.Clean.Words(words); Report = f.Clean.Words(report); string kind = f.Kind(idea, Report);
        string first = Words.Split('\n')[0]; if (first == "") { Mark m = f.Of(idea).LastOrDefault(x => x.Note != ""); if (m != null && Report.Contains(m.Note)) first = m.Note; }
        Title = (idea ? "[Idea] " : "[Bug] ") + Facts.Cut((kind == "" ? "" : kind.TrimEnd('.') + ": ") + (first == "" ? (idea ? "from the game" : "from the app") : first), 70);
        string a = New + "?template=" + (idea ? "idea.yml" : "bug.yml") + "&title=" + Enc(Title); Action<string, string> put = (k, v) => { if (v != "") a += "&" + k + "=" + Enc(v); };
        string[] id = "kind mod-version vodka-version gpu".Split(' ');  // one text: apart they lie in the exe right behind the address, and it reads like a link to a runner
        put(id[0], kind); put(id[1], f.Mod); if (!idea) { put(id[2], f.Runner); if (Report.Contains(f.Gpu)) put(id[3], f.Gpu); }  // deleted in the window: not in the address either
        int room = Most - a.Length - "&what=&report=".Length; string w = Words, r = Report;
        if (Enc(w).Length + Enc(r).Length > room) {
            Cut = true; room -= Enc("\n" + NoRoom).Length; w = Fit(w, Math.Max(0, Math.Max(room - Enc(r).Length, room / 2))); r = Fit(r, Math.Max(0, room - Enc(w).Length)); int line = r.LastIndexOf('\n'); if (r.Length < Report.Length && line > 0) r = r.Substring(0, line); r += "\n" + NoRoom;
        }
        put("what", w); put("report", r); Address = a;
    }
}

// ---- This PC: Windows, graphics card, memory ----
public sealed class Machine {
    public string Windows = "", Gpu = "", Memory = "";
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)] struct Card { public int Size; [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string Name; [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)] public string Text; public int Flags; [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)] public string Id; [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)] public string Key; }
    [DllImport("user32", CharSet = CharSet.Unicode)] static extern bool EnumDisplayDevices(string device, int n, ref Card card, int flags);
    [DllImport("kernel32")] static extern bool GetPhysicallyInstalledSystemMemory(out long kb);
    static object Reg(string key, string name) { try { return Microsoft.Win32.Registry.GetValue(@"HKEY_LOCAL_MACHINE\" + key, name, null); } catch (IOException) { return null; } catch (UnauthorizedAccessException) { return null; } catch (System.Security.SecurityException) { return null; } }
    public static Machine Read() {
        var m = new Machine(); const string nt = @"SOFTWARE\Microsoft\Windows NT\CurrentVersion"; int build; int.TryParse("" + Reg(nt, "CurrentBuildNumber"), out build);
        m.Windows = "Windows " + (build >= 22000 ? "11" : build >= 10240 ? "10" : "" + Environment.OSVersion.Version) + " " + Reg(nt, "DisplayVersion") + ", build " + build + "." + Reg(nt, "UBR") + (Environment.Is64BitOperatingSystem ? ", 64 bit" : "");
        var cards = new List<string>();
        for (int i = 0; i < 32; i++) {  // the cards that are in now, with a screen first; not every one that ever was
            var c = new Card { Size = Marshal.SizeOf(typeof(Card)) }; if (!EnumDisplayDevices(null, i, ref c, 0)) break; if ((c.Flags & 8) != 0 || string.IsNullOrEmpty(c.Text)) continue;  // 8: only pretends to be one
            string key = (c.Key ?? "").Replace(@"\Registry\Machine\", ""), s = c.Text.Trim(); object v = Reg(key, "DriverVersion"), mem = Reg(key, "HardwareInformation.qwMemorySize");
            if (v != null) s += ", driver " + v; if (mem is long && (long)mem > 0) s += ", " + Math.Round((long)mem / 1073741824.0) + " GB"; if (cards.Contains(s)) continue; if ((c.Flags & 4) != 0) cards.Insert(0, s); else cards.Add(s);
        }
        m.Gpu = string.Join(" / ", cards.Take(3)); long kb; try { if (GetPhysicallyInstalledSystemMemory(out kb)) m.Memory = Math.Round(kb / 1048576.0) + " GB"; } catch (EntryPointNotFoundException) { }
        return m;
    }
}
}
