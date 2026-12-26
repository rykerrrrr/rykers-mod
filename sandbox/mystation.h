// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Ryker's Station: the player's own music files, as one more station. Included by stations.h, inside its namespace.
//
// The files lie in Rykers\Ryker's Station (mp3, m4a, wav, flac: whatever Windows' Media Foundation reads; it is loaded at run time, so the mod
// starts without it too). They are played in a fixed order on the shared clock: sorted by a hash of the file name, each as long as Windows
// says it is, round and round. So a friend with the same files hears the same bar at the same moment, and nothing has to be sent but one
// byte worked out of the names' hashes, the sizes and the lengths (setByte). Never the music, never a file name.
// One thread reads the list and decodes; only the next few seconds are ever in memory (kKeep).
namespace own {
constexpr int kKeep = kRate * 4, kAhead = kRate * 3, kMost = 400;
constexpr float kLoud = .6f;
struct Song { uint64_t name = 0, size = 0, stamp = 0; uint32_t tenths = 0, wishes = 0; std::wstring file; bool bad = false; };
// What the player wished for, in their words. A file counts for one if its title, its artist or its name holds the key: small and capital
// letters, spaces and signs don't matter. Only for the note in the folder (wishes.txt); never sent.
struct Wish { const char* show; const char* key; const char* or_; };
const Wish kWishes[] = {  // the first twelve are on one station of the game, then five, two and two
    {"Run Away With Me (Carly Rae Jepsen)", "runawaywithme", nullptr}, {"DARE (Gorillaz)", "gorillaz", "dare"}, {"Wanderlust (The Weeknd)", "wanderlust", "weeknd"},
    {"Electric Feel (MGMT)", "electricfeel", nullptr}, {"Crazy For You (Lana Del Rey)", "crazyforyou", nullptr}, {"Around the World (Daft Punk)", "aroundtheworld", nullptr},
    {"Pumped Up Kicks (Foster the People)", "pumpedupkicks", nullptr}, {"Mine O' Mine (Aluna & Jayda G)", "mineomine", nullptr}, {"Girls (TSHA & Rose Gray)", "girls", nullptr},
    {"Bulletproof (La Roux)", "bulletproof", nullptr}, {"Adventure of a Lifetime (Coldplay)", "adventureofalifetime", "coldplay"}, {"People Watching (Sam Fender)", "peoplewatching", nullptr},
    {"Stranger (Stephen Stills)", "stranger", nullptr}, {"Love Is a Long Road (Tom Petty)", "longroad", nullptr}, {"Money For Nothing (Dire Straits)", "moneyfornothing", nullptr},
    {"Rock the Casbah (The Clash)", "casbah", nullptr}, {"Lawyers, Guns and Money (Warren Zevon)", "lawyers", nullptr}, {"In the Air Tonight (Phil Collins)", "intheairtonight", nullptr},
    {"Drive (The Cars)", "drive", nullptr}, {"Steppin' Out (Joe Jackson)", "steppinout", "steppingout"}, {"Just Like Heaven (The Cure)", "justlikeheaven", nullptr}};
static_assert(sizeof kWishes / sizeof kWishes[0] <= 32, "one bit each");
std::string plain(const wchar_t* s) {  // letters and digits only, small
    std::string o;
    for (; s && *s; ++s) if (*s < 128 && isalnum(int(*s))) o += char(tolower(int(*s)));
    return o;
}
uint32_t wishesIn(const std::string& words) {
    uint32_t bits = 0;
    for (size_t i = 0; i < std::size(kWishes); ++i)
        if (words.find(kWishes[i].key) != std::string::npos || (kWishes[i].or_ && words.find(kWishes[i].or_) != std::string::npos)) bits |= 1u << i;
    return bits;
}
std::mutex g_list, g_ringLock;
std::vector<Song> g_songs;           // sorted by name; under g_list
std::atomic<uint32_t> g_id{0};       // 0: nothing to play
std::atomic<int> g_count{0}, g_skipped{0};
std::atomic<bool> g_listed{false};   // the folder was read once: only then does g_id 0 mean that there is nothing
std::atomic<int64_t> g_need{0};
std::atomic<ULONGLONG> g_asked{0}, g_alive{0};
std::atomic<bool> g_go{false}, g_race{false}, g_raceTest{false};  // g_raceTest: the tests say so
std::atomic<bool> g_game{false}, g_proven{false};  // gamesongs.h: the game's own songs may be tried here; they are proven to work
constexpr int kGameSong = 201;  // in the files byte: 201 and on say which wished song a game plays, below is setByte
Worker g_worker;
std::wstring g_dir;
std::mutex g_titleLock;
std::string g_title = "Ryker's Station";  // under g_titleLock: read by the worker thread, drawn by the game thread
int16_t g_ring[kKeep * 2];
int64_t g_lo = 0, g_hi = 0;          // the frames in the ring; under g_ringLock

uint64_t nameHash(const wchar_t* s) {  // small and capital letters count the same
    uint64_t h = 1469598103934665603ull;
    for (; *s; ++s) h = (h ^ uint64_t(towlower(*s))) * 1099511628211ull;
    return h;
}
bool music(const wchar_t* name) {
    const wchar_t* dot = wcsrchr(name, L'.');
    if (!dot) return false;
    for (const wchar_t* e : {L".mp3", L".m4a", L".wav", L".flac"}) if (!_wcsicmp(dot, e)) return true;
    return false;
}

// ---- Media Foundation, found at run time ----
struct Mf {
    HRESULT(WINAPI* startup)(ULONG, DWORD) = nullptr;
    HRESULT(WINAPI* shutdown)() = nullptr;
    HRESULT(WINAPI* type)(IMFMediaType**) = nullptr;
    HRESULT(WINAPI* reader)(LPCWSTR, IMFAttributes*, IMFSourceReader**) = nullptr;
    bool ok = false;
} g_mf;
bool mfStart() {
    const HMODULE a = LoadLibraryW(L"mfplat.dll"), b = LoadLibraryW(L"mfreadwrite.dll");
    if (!a || !b) return false;
    g_mf.startup = reinterpret_cast<HRESULT(WINAPI*)(ULONG, DWORD)>(GetProcAddress(a, "MFStartup"));
    g_mf.shutdown = reinterpret_cast<HRESULT(WINAPI*)()>(GetProcAddress(a, "MFShutdown"));
    g_mf.type = reinterpret_cast<HRESULT(WINAPI*)(IMFMediaType**)>(GetProcAddress(a, "MFCreateMediaType"));
    g_mf.reader = reinterpret_cast<HRESULT(WINAPI*)(LPCWSTR, IMFAttributes*, IMFSourceReader**)>(GetProcAddress(b, "MFCreateSourceReaderFromURL"));
    if (!g_mf.startup || !g_mf.shutdown || !g_mf.type || !g_mf.reader) return false;
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    return g_mf.ok = SUCCEEDED(g_mf.startup(MF_VERSION, MFSTARTUP_LITE));
}
constexpr DWORD kAudio = DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
struct Open {  // one file being read
    IMFSourceReader* r = nullptr;
    uint32_t rate = 0, channels = 0, bytes = 0;
    int64_t length = 0;  // 100 ns
    void close() { if (r) r->Release(); r = nullptr; }
    bool open(const std::wstring& path) {
        close();
        if (!g_mf.ok || FAILED(g_mf.reader(path.c_str(), nullptr, &r)) || !r) return r = nullptr, false;
        r->SetStreamSelection(DWORD(MF_SOURCE_READER_ALL_STREAMS), FALSE);
        r->SetStreamSelection(kAudio, TRUE);
        bool set = false;
        for (int full = 1; full >= 0 && !set; --full) {  // first asked for as we play it; if Windows won't convert, as it comes
            IMFMediaType* t = nullptr;
            if (FAILED(g_mf.type(&t)) || !t) break;
            t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            t->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
            if (full) {
                t->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2), t->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, kRate), t->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
                t->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4), t->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, kRate * 4), t->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, 1);
            }
            set = SUCCEEDED(r->SetCurrentMediaType(kAudio, nullptr, t));
            t->Release();
        }
        IMFMediaType* is = nullptr;
        if (!set || FAILED(r->GetCurrentMediaType(kAudio, &is)) || !is) return close(), false;
        UINT32 bits = 0;
        is->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate), is->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels), is->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &bits);
        is->Release();
        bytes = bits / 8;
        PROPVARIANT v;
        PropVariantInit(&v);
        length = SUCCEEDED(r->GetPresentationAttribute(DWORD(MF_SOURCE_READER_MEDIASOURCE), MF_PD_DURATION, &v)) && v.vt == VT_UI8 ? int64_t(v.uhVal.QuadPart) : 0;
        PropVariantClear(&v);
        if (rate < 8000 || rate > 192000 || !channels || channels > 8 || !bytes || bytes > 4 || length <= 0) return close(), false;
        return true;
    }
    std::string tags() {  // title and artist as the file says them, if it does
        static const PROPERTYKEY kTitle = {{0xF29F85E0, 0x4FF9, 0x1068, {0xAB, 0x91, 0x08, 0x00, 0x2B, 0x27, 0xB3, 0xD9}}, 2}, kArtist = {{0x56A3372E, 0xCE9C, 0x11D2, {0x9F, 0x0E, 0x00, 0x60, 0x97, 0xC6, 0x86, 0xF6}}, 2};
        std::string all;
        IPropertyStore* ps = nullptr;
        if (!r || FAILED(r->GetServiceForStream(DWORD(MF_SOURCE_READER_MEDIASOURCE), MF_PROPERTY_HANDLER_SERVICE, __uuidof(IPropertyStore), reinterpret_cast<void**>(&ps))) || !ps) return all;
        for (const PROPERTYKEY* k : {&kTitle, &kArtist}) {
            PROPVARIANT v;
            PropVariantInit(&v);
            if (SUCCEEDED(ps->GetValue(*k, &v))) {
                if (v.vt == VT_LPWSTR) all += plain(v.pwszVal) + " ";
                if (v.vt == (VT_VECTOR | VT_LPWSTR)) for (ULONG i = 0; i < v.calpwstr.cElems; ++i) all += plain(v.calpwstr.pElems[i]) + " ";
            }
            PropVariantClear(&v);
        }
        ps->Release();
        return all;
    }
    bool seek(int64_t to) {
        PROPVARIANT v;
        PropVariantInit(&v);
        v.vt = VT_I8, v.hVal.QuadPart = to;
        return SUCCEEDED(r->SetCurrentPosition(GUID_NULL, v));
    }
    // The next piece as 16 bit stereo at the file's own rate. False: the end, or it broke
    bool read(std::vector<int16_t>* out, int64_t* at) {
        for (int tries = 0; tries < 50; ++tries) {
            DWORD flags = 0;
            LONGLONG ts = 0;
            IMFSample* s = nullptr;
            if (FAILED(r->ReadSample(kAudio, 0, nullptr, &flags, &ts, &s))) return false;
            if (flags & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED)) { if (s) s->Release(); return false; }
            if (!s) continue;
            IMFMediaBuffer* b = nullptr;
            BYTE* p = nullptr;
            DWORD n = 0;
            const bool got = SUCCEEDED(s->ConvertToContiguousBuffer(&b)) && b && SUCCEEDED(b->Lock(&p, nullptr, &n));
            if (got) {
                const size_t frames = n / (bytes * channels);
                out->resize(frames * 2);
                auto one = [&](size_t f, uint32_t c) {
                    const BYTE* q = p + (f * channels + c) * bytes;
                    return bytes == 1 ? int16_t((int(q[0]) - 128) << 8) : int16_t(q[bytes - 2] | q[bytes - 1] << 8);  // the two top bytes
                };
                for (size_t f = 0; f < frames; ++f) (*out)[f * 2] = one(f, 0), (*out)[f * 2 + 1] = one(f, channels > 1 ? 1 : 0);
                b->Unlock();
                *at = ts;
            }
            if (b) b->Release();
            s->Release();
            if (got && !out->empty()) return true;
            if (!got) return false;
        }
        return false;
    }
};

// ---- The list ----
uint8_t setByte() { const uint32_t id = g_id; return id ? uint8_t(id % 200 + 1) : 0; }  // what friends compare; 0: no station here
void readTitle() {
    char b[80] = "";
    FILE* f = nullptr;
    if (_wfopen_s(&f, (g_dir + L"station.txt").c_str(), L"rb") || !f) return;
    if (fgets(b, sizeof b, f)) {
        std::string s;
        for (const char* c = b; *c && s.size() < 31; ++c) if (*c >= 32 && *c < 127) s += *c;
        while (!s.empty() && s.back() == ' ') s.pop_back();
        while (!s.empty() && s.front() == ' ') s.erase(0, 1);
        if (!s.empty()) {
            std::lock_guard<std::mutex> lock(g_titleLock);
            if (g_title != s) g_title = s;
        }
    }
    fclose(f);
}
void firstFiles() {  // the folder, the name and the note, where they aren't yet
    CreateDirectoryW(g_dir.substr(0, g_dir.find_last_of(L'\\', g_dir.size() - 2)).c_str(), nullptr);
    CreateDirectoryW(g_dir.c_str(), nullptr);
    FILE* f = nullptr;
    const std::wstring name = g_dir + L"station.txt", now = name + L".new";
    if (GetFileAttributesW(name.c_str()) == INVALID_FILE_ATTRIBUTES && !_wfopen_s(&f, now.c_str(), L"wb") && f) {  // beside it first: a full disk leaves none, not an empty one
        const bool whole = fputs("Ryker's Station\r\n", f) >= 0;
        if (fclose(f) || !whole || !MoveFileExW(now.c_str(), name.c_str(), MOVEFILE_WRITE_THROUGH)) DeleteFileW(now.c_str());
    }
    if (!_wfopen_s(&f, (g_dir + L"READ ME.txt").c_str(), L"wb") && f) {  // ours: written anew at every start
        fputs("RYKER'S STATION\r\n"
              "===============\r\n\r\n"
              "A station of your own in sandbox mode: the full stop key in a car.\r\n"
              "It can play two things.\r\n\r\n"
              "1. THE GAME'S OWN SONGS, in a car\r\n"
              "Turn the car's own radio on, on the station that has the songs you want, then choose\r\n"
              "Ryker's Station with the full stop key. The first time, the mod tries out for some seconds\r\n"
              "whether it can do this in your game, and tells you if it can't.\r\n"
              "The game doesn't tell the mod the names of its songs. So teach it once: when a wished song\r\n"
              "plays on the car's radio, press Q, Options, Ryker's Station, and click \"Playing Now: ...\" with\r\n"
              "its name. \"Next Song On The Car Radio\" lets the radio run on to the next song, to go through\r\n"
              "a station quickly. What it has learned is kept in Rykers\\station-songs.txt.\r\n"
              "From then on Ryker's Station lets that radio station run ahead, song by song, until one of\r\n"
              "your wished songs comes, lets it play to its end, and looks for the next. While it looks you\r\n"
              "hear short bits of other songs. It only knows the songs of the station the car's radio is on:\r\n"
              "the mod can't turn the car's radio to another station, you do that as always.\r\n"
              "Nothing in the game is changed for good; the radio station is only further on in its programme.\r\n\r\n"
              "2. YOUR OWN MUSIC FILES, in cars with the game's radio off. On radios you spawn too, if you turn on\r\n"
              "Options, Rykers Mod Radio And TV: it is the sixth station there.\r\n"
              "Put music files that you own in this folder: mp3, m4a, wav or flac. A few seconds later they\r\n"
              "play on the station, one after the other, always in the same order, like a real station:\r\n"
              "you tune in somewhere in the middle of a song.\r\n\r\n"
              "The name on the list is the first line of station.txt. Change it as you like.\r\n"
              "wishes.txt shows which of the wished songs are in this folder as files.\r\n\r\n"
              "WITH FRIENDS\r\n"
              "Nothing in this folder is ever sent to anybody. Not the music, not the names of the files.\r\n"
              "A friend who puts the very same files in their own folder hears the same song at the same\r\n"
              "moment as you. A friend who has other files, or none, reads \"your friend's own station\"\r\n"
              "and hears nothing from that radio." RACE_TEXT(" (In a race they hear Howl FM instead.)") "\r\n"
              "To find out whether you both have the same files, the games compare one small number that is\r\n"
              "worked out from the files' names, sizes and lengths. Nobody can tell from it what you have.\r\n"
              "With the game's own songs, only which of the wished songs plays is told to friends in your car;\r\n"
              "their own game plays it for them if it has learned that song and its radio is on that station.\r\n\r\n"
              "A file that can't be played is left out. No folders inside this one, please.\r\n", f);
        fclose(f);
    }
}
void look() {  // what is in the folder now
    struct Seen { std::wstring file; uint64_t size, stamp; };
    std::vector<Seen> now;
    WIN32_FIND_DATAW d;
    const HANDLE h = FindFirstFileW((g_dir + L"*").c_str(), &d);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && music(d.cFileName) && int(now.size()) < kMost)
                now.push_back({d.cFileName, uint64_t(d.nFileSizeHigh) << 32 | d.nFileSizeLow, uint64_t(d.ftLastWriteTime.dwHighDateTime) << 32 | d.ftLastWriteTime.dwLowDateTime});
        } while (FindNextFileW(h, &d));
        FindClose(h);
    }
    static std::vector<Song> known;  // with those that can't be played, so they are tried once only
    bool same = now.size() == known.size();
    for (size_t i = 0; same && i < now.size(); ++i) {
        same = false;
        for (const Song& k : known) same |= k.file == now[i].file && k.size == now[i].size && k.stamp == now[i].stamp;
    }
    readTitle();
    if (same) { g_listed = true; return; }
    std::vector<Song> all;
    int bad = 0;
    for (const Seen& s : now) {
        if (!g_go) return;  // the add-on goes, and the game waits for us (end)
        Song is;
        bool had = false;
        for (const Song& k : known) if (k.file == s.file && k.size == s.size && k.stamp == s.stamp) is = k, had = true;
        if (!had) {
            is.file = s.file, is.size = s.size, is.stamp = s.stamp, is.name = nameHash(s.file.c_str());
            Open o;
            if (s.size && o.open(g_dir + s.file)) is.tenths = uint32_t(std::min<int64_t>(o.length / 1000000, 36000 * 4)), is.wishes = wishesIn(o.tags() + plain(s.file.substr(0, s.file.find_last_of(L'.')).c_str()));
            o.close();
            is.bad = is.tenths < 10;  // under a second: not a song
            if (is.bad) logf("Ryker's Station: one file can't be played and is left out (%d so far)", ++g_skipped);
        }
        bad += is.bad;
        all.push_back(is);
    }
    known = all;
    all.erase(std::remove_if(all.begin(), all.end(), [](const Song& s) { return s.bad; }), all.end());
    std::sort(all.begin(), all.end(), [](const Song& a, const Song& b) { return a.name != b.name ? a.name < b.name : a.size < b.size; });
    uint64_t id = 0, tenths = 0;
    for (const Song& s : all) id = mix(id ^ s.name) * 31ull + mix(s.size * 2654435761ull + s.tenths), tenths += s.tenths;
    {
        std::lock_guard<std::mutex> l(g_list);
        g_songs = all;
    }
    uint32_t have = 0;
    for (const Song& s : all) have |= s.wishes;
    FILE* note = nullptr;
    if (!_wfopen_s(&note, (g_dir + L"wishes.txt").c_str(), L"wb") && note) {  // which wishes the folder covers; the mod writes this anew, changing it does nothing
        fputs("THE SONGS WISHED FOR ON RYKER'S STATION\r\n\r\n", note);
        for (size_t i = 0; i < std::size(kWishes); ++i) fprintf(note, "%s  %s\r\n", have >> i & 1 ? "in the folder" : "not yet      ", kWishes[i].show);
        fputs("\r\n\"In the folder\" goes by the title and the artist written in a file, or by the file's name.\r\nCapital letters, spaces and signs don't matter. Any other music you put in plays as well.\r\n", note);
        fclose(note);
    }
    const uint32_t is = all.empty() ? 0 : std::max<uint32_t>(1, mix(id));
    int wished = 0;
    for (size_t i = 0; i < std::size(kWishes); ++i) wished += have >> i & 1;
    if (is != g_id) logf("Ryker's Station: %d songs, %d minutes, %d of the %d wished ones%s", int(all.size()), int(tenths / 600), wished, int(std::size(kWishes)), bad ? ", some files left out" : "");
    g_count = int(all.size());
    g_id = is;
    g_listed = true;
}
// Which song a moment of the shared clock falls in, and where in it. False: no songs
bool songAt(const std::vector<Song>& songs, int64_t frame, int* which, int64_t* from, int64_t* frames) {
    int64_t all = 0;
    for (const Song& s : songs) all += int64_t(s.tenths) * (kRate / 10);
    if (all <= 0) return false;
    const int64_t in = ((frame % all) + all) % all;
    int64_t at = 0;
    for (size_t i = 0; i < songs.size(); ++i) {
        const int64_t n = int64_t(songs[i].tenths) * (kRate / 10);
        if (in < at + n) { *which = int(i), *from = frame - (in - at), *frames = n; return true; }
        at += n;
    }
    return false;
}

// ---- Decoding ----
void put(const int16_t* stereo, int64_t n) {  // on at the end of the ring; null: quiet
    std::lock_guard<std::mutex> l(g_ringLock);
    for (int64_t i = 0; i < n; ++i) {
        const int64_t k = (g_hi + i) % kKeep;
        g_ring[k * 2] = stereo ? stereo[i * 2] : 0, g_ring[k * 2 + 1] = stereo ? stereo[i * 2 + 1] : 0;
    }
    g_hi += n;
    g_lo = std::max(g_lo, g_hi - kKeep);
}
void work() {
    mfStart();
    firstFiles();
    Open o;
    std::vector<Song> songs;
    std::vector<int16_t> got, out;
    uint32_t id = 0;
    int which = -1;
    int64_t from = 0, frames = 0, src = 0;  // the song being read: where it began on the clock, how long, and how far the file is read (in its own frames)
    int16_t before[2] = {};
    bool dead = false;
    ULONGLONG nextLook = 0;
    while (g_go) {
        const ULONGLONG t = GetTickCount64();
        if (t - g_alive < 6000 && t >= nextLook) nextLook = t + 3000, look();
        if (t - g_asked > 1500 || !g_id) {  // nobody listens
            o.close(), which = -1;
            { std::lock_guard<std::mutex> l(g_ringLock); g_lo = g_hi = 0; }
            Sleep(60);
            continue;
        }
        const int64_t need = g_need;
        int64_t hi;
        { std::lock_guard<std::mutex> l(g_ringLock); hi = g_hi; }
        if (id != g_id || need > hi || need < hi - kKeep) {  // other songs, a jump of the clock, or just tuned in
            { std::lock_guard<std::mutex> l(g_list); songs = g_songs; }
            id = g_id;
            hi = need;
            { std::lock_guard<std::mutex> l(g_ringLock); g_lo = g_hi = hi; }
            o.close(), which = -1;
        }
        if (hi - need > kAhead) { Sleep(15); continue; }
        int w;
        int64_t f, n;
        if (!songAt(songs, hi, &w, &f, &n)) { Sleep(60); continue; }
        if (w != which || f != from) {  // the next song, or the first: from where the clock is in it
            which = w, from = f, frames = n;
            dead = !o.open(g_dir + songs[size_t(w)].file);
            const int64_t in = hi - from;
            if (!dead && in > kRate / 20) dead = !o.seek(in * 10000000 / kRate);
            src = -1, before[0] = before[1] = 0;
            if (dead) logf("Ryker's Station: one song won't open now; quiet for as long as it lasts");
        }
        const int64_t left = from + frames - hi;
        if (dead) { put(nullptr, std::min<int64_t>(left, kRate / 4)); continue; }
        int64_t ts = 0;
        if (!o.read(&got, &ts)) { dead = true; continue; }  // its end came early: quiet up to the next
        const int64_t count = int64_t(got.size() / 2);
        if (src < 0) src = ts > 0 ? (ts * int64_t(o.rate) + 5000000) / 10000000 : (hi - from) * int64_t(o.rate) / kRate;
        // frame k of the song lies at k * rate / kRate of the file
        out.clear();
        for (int64_t k = hi - from + int64_t(out.size() / 2); k < frames; ++k) {
            const int64_t num = k * int64_t(o.rate), i = num / kRate, part = num % kRate;
            if (i < src - 1) { out.push_back(0), out.push_back(0); continue; }  // before what was read (the seek came out later): quiet
            if (i + (part ? 1 : 0) >= src + count) break;             // needs the next piece
            for (int c = 0; c < 2; ++c) {
                const int a = i < src ? before[c] : got[size_t(i - src) * 2 + c], b = part ? got[size_t(i + 1 - src) * 2 + c] : a;
                out.push_back(int16_t(a + (b - a) * part / kRate));
            }
        }
        if (count) before[0] = got[size_t(count - 1) * 2], before[1] = got[size_t(count - 1) * 2 + 1];
        src += count;
        if (!out.empty()) put(out.data(), std::min<int64_t>(int64_t(out.size() / 2), left));
    }
    o.close();
    if (g_mf.ok) g_mf.shutdown();
}
// What the mixer asks for: one block from this moment of the clock. Quiet where nothing is decoded yet
void fetch(int64_t from, float* left, float* right) {
    g_need = from, g_asked = GetTickCount64();
    std::lock_guard<std::mutex> l(g_ringLock);
    for (int i = 0; i < kBlock; ++i) {
        const int64_t f = from + i;
        if (f < g_lo || f >= g_hi) { left[i] = right[i] = 0; continue; }
        const int64_t k = f % kKeep;
        left[i] = g_ring[k * 2] / 32768.f * kLoud, right[i] = g_ring[k * 2 + 1] / 32768.f * kLoud;
    }
}
void begin(const std::wstring& dir) {  // again and again while sandbox mode is on
    g_alive = GetTickCount64();
    if (g_worker.joinable()) return;
    g_dir = dir;
    g_go = true;
    g_worker = Worker(work);
}
void end() {
    g_go = false;
    if (g_worker.joinable()) g_worker.join();
}
}  // namespace own

// ---- For the dial ----
bool mine() { return own::g_id != 0 || own::g_game; }                 // this game has songs for it: files, or the game's own (gamesongs.h)
int count() { return mine() ? int(kStations) : int(kStations) - 1; }  // the stations on the dial here
int next(int on) { return on >= count() ? 1 : on + 1; }
int nextOwn(int on) { const int n = own::g_id ? int(kStations) : int(kStations) - 1; return on >= n ? 1 : on + 1; }  // for a radio that isn't a car's: files only
int rykersStation() { return own::g_id != 0 || own::g_proven ? int(RYKER) : int(HOWL); }  // for whoever wants it on from the start: never a quiet car, and the game's songs are never tried by itself
void raceOn(bool on) { own::g_race = on || own::g_raceTest; }                            // in a race, a friend's station we don't have plays Howl FM here
// What this game plays for a radio on `station` of somebody whose files are `set` (setByte)
int heard(int station, int set) { return station != RYKER ? station : set && set == own::setByte() ? int(RYKER) : own::g_race ? int(HOWL) : 0; }
const char* shown(int station, int set) {
    if (station != RYKER) return kNames[station];
    if (set >= own::kGameSong && set < own::kGameSong + int(std::size(own::kWishes))) {
        static char b[100];
        snprintf(b, sizeof b, "Friend's radio: %s", own::kWishes[set - own::kGameSong].show);
        return b;
    }
    if (set == own::setByte() && (set || !own::g_listed)) {
        static thread_local char title[32];
        std::lock_guard<std::mutex> lock(own::g_titleLock);
        snprintf(title, sizeof title, "%s", own::g_title.c_str());
        return title;
    }
    return own::g_race ? RACE_TEXT("Howl FM (your friend's own station)") : "Your friend's own station";
}
