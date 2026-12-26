// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The mixer for a map's own sounds, without the game and without a sound card, so test\life.cpp can run it alone. mapsounds.h plays what it makes.
// It reads only the wav files the converter put in the player's mesh folder (16 bit, one or two channels), never a file of the game's.
// 44100 Hz stereo, blocks of 1024. A file of up to 10 s is held in memory, a longer one is read while it plays. 32 voices are heard at once, the loudest.
#pragma once
#include <share.h>
#include <windows.h>
#include <algorithm>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#include "mapjson.h"
#include "mounted_core.h"

namespace mmix {
using mcore::V;
constexpr int kRate = 44100, kBlock = 1024, kHeard = 32, kMostVoices = 256;
constexpr size_t kWindow = 65536;  // samples of a long file held at once
constexpr uint64_t kMostHeld = 128ull << 20;

struct Clip {
    int rate = 0, ch = 0;
    int64_t frames = 0, loopAt = 0, dataAt = 0;
    std::vector<int16_t> all;  // empty: read while it plays
    std::wstring path;
    uint64_t used = 0;
};
inline const char* readWav(const std::wstring& path, Clip* c, int holdSeconds = 10) {  // null: good
    FILE* f = nullptr;
    f = _wfsopen(path.c_str(), L"rb", _SH_DENYNO);  // shared: two things may play one file, and a virus scanner may be at it
    if (!f) return "it can't be opened";
    struct Shut { FILE* f; ~Shut() { fclose(f); } } shut{f};
    _fseeki64(f, 0, SEEK_END);
    const int64_t size = _ftelli64(f);
    _fseeki64(f, 0, SEEK_SET);
    uint8_t h[12];
    if (fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) return "it isn't a wav";
    auto u32 = [](const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; };
    int64_t bytes = 0;
    *c = Clip{};
    c->path = path;
    for (int n = 0; n < 64; ++n) {
        const int64_t at = _ftelli64(f);
        if (at + 8 > size || fread(h, 1, 8, f) != 8) break;
        const int64_t len = u32(h + 4), next = at + 8 + len + (len & 1);
        uint8_t b[64] = {};
        if (!memcmp(h, "fmt ", 4)) {
            if (len < 16 || fread(b, 1, 16, f) != 16) return "its format can't be read";
            const int kind = b[0] | b[1] << 8, bits = b[14] | b[15] << 8;
            c->ch = b[2] | b[3] << 8, c->rate = int(u32(b + 4));
            if (kind != 1 || bits != 16 || c->ch < 1 || c->ch > 2 || c->rate < 4000 || c->rate > 96000) return "it isn't 16 bit PCM with one or two channels";
        } else if (!memcmp(h, "data", 4)) c->dataAt = at + 8, bytes = std::min(len, size - at - 8);
        else if (!memcmp(h, "cue ", 4) && len >= 28 && fread(b, 1, 28, f) == 28 && u32(b)) c->loopAt = u32(b + 24);
        else if (!memcmp(h, "smpl", 4) && len >= 60 && fread(b, 1, 60, f) == 60 && u32(b + 28)) c->loopAt = u32(b + 44);
        if (next <= at || _fseeki64(f, next, SEEK_SET)) break;
    }
    if (!c->ch || !c->dataAt) return "it has no sound in it";
    c->frames = bytes / (2 * c->ch);
    if (c->frames < 1) return "it is empty";
    if (c->loopAt < 0 || c->loopAt >= c->frames) c->loopAt = 0;
    if (c->frames > int64_t(c->rate) * holdSeconds) return nullptr;
    c->all.resize(size_t(c->frames) * c->ch);
    if (_fseeki64(f, c->dataAt, SEEK_SET) || fread(c->all.data(), 2, c->all.size(), f) != c->all.size()) return "it ends too early";
    return nullptr;
}
struct Voice {
    uint32_t id = 0;       // 0: free
    int owner = 0;         // whose it is (an entity, or a soundscape's part)
    std::shared_ptr<Clip> clip;
    std::wstring path;
    bool loop = false, everywhere = false, ending = false, fresh = true, bad = false, first = false;
    V at;
    float vol = 1, pitch = 1, full = 2, far_ = 50, fade = 1, fadeTo = 1, fadeStep = 0;  // full: metres at full volume
    float l = 0, r = 0, toL = 0, toR = 0;
    double pos = 0;
    std::vector<int16_t> win;  // a long file's piece
    int64_t winAt = -1;
    FILE* f = nullptr;
};
struct Ear { V at, right; };
class Mixer {
public:
    ~Mixer() { clear(); }
    float master = 1;
    bool hold = false;  // the game stands still
    int errors = 0;
    std::string lastError;
    // Starts a sound; its number. Its file is read by the thread that mixes, never by the game's
    uint32_t play(int owner, const std::wstring& path, bool loop, float vol, float pitch, V at, bool everywhere, float full, float far_, float fadeIn = 0, bool first = false) {  // first: heard even when 32 louder ones play (your own feet)
        std::lock_guard<std::mutex> k(m_);
        size_t n = 0;
        while (n < v_.size() && v_[n].id) ++n;
        if (n == v_.size()) { if (v_.size() >= size_t(kMostVoices)) return 0; v_.emplace_back(); }
        Voice& v = v_[n];
        v = Voice{};
        v.id = ++no_ ? no_ : ++no_, v.owner = owner, v.path = path, v.loop = loop, v.first = first, v.vol = clamp(vol, 0, 1), v.pitch = clamp(pitch, .1f, 4), v.at = at, v.everywhere = everywhere, v.full = std::max(.1f, full), v.far_ = std::max(1.f, far_);
        if (fadeIn > 0) v.fade = 0, v.fadeStep = 1 / fadeIn;
        return v.id;
    }
    void stop(uint32_t id, float fadeOut = .05f) { each([&](Voice& v) { if (v.id == id) out(v, fadeOut); }); }
    void stopOwner(int owner, float fadeOut = .05f) { each([&](Voice& v) { if (v.owner == owner) out(v, fadeOut); }); }
    void move(int owner, V at) { each([&](Voice& v) { if (v.owner == owner) v.at = at; }); }
    void volume(int owner, float x) { each([&](Voice& v) { if (v.owner == owner) v.vol = clamp(x, 0, 1); }); }
    void pitch(int owner, float x) { each([&](Voice& v) { if (v.owner == owner) v.pitch = clamp(x, .1f, 4); }); }
    void listen(const Ear& e) { std::lock_guard<std::mutex> k(m_); ear_ = e; }
    void clear() {
        std::lock_guard<std::mutex> k(m_);
        for (Voice& v : v_) drop(v);
        clips_.clear(), held_ = 0;
    }
    int playing(int owner = -1) { int n = 0; each([&](Voice& v) { n += owner == -1 || v.owner == owner; }); return n; }
    // One block for the sound card. false: nothing plays
    bool block(int16_t* out) {
        memset(out, 0, sizeof(int16_t) * kBlock * 2);
        load();
        std::lock_guard<std::mutex> k(m_);
        if (hold) return !v_.empty();
        int n = 0;
        std::vector<std::pair<float, Voice*>> by;
        for (Voice& v : v_) {
            if (!v.id) continue;
            if (v.bad) { drop(v); continue; }
            if (!v.clip) { ++n; continue; }
            aim(v);
            by.push_back({std::max(v.toL, v.toR) + (v.first ? 4 : 0), &v}), ++n;
        }
        if (by.size() > size_t(kHeard)) {
            std::nth_element(by.begin(), by.begin() + kHeard, by.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
            for (size_t i = kHeard; i < by.size(); ++i) by[i].second->toL = by[i].second->toR = 0;
        }
        std::fill(mix_, mix_ + kBlock * 2, 0.f);
        for (const auto& p : by) add(*p.second);
        for (int i = 0; i < kBlock * 2; ++i) out[i] = int16_t(tanhf(mix_[i] * master) * 32000);
        return n != 0;
    }
private:
    std::mutex m_;
    std::vector<Voice> v_;
    std::unordered_map<std::wstring, std::shared_ptr<Clip>> clips_;
    uint64_t held_ = 0, tick_ = 0;
    uint32_t no_ = 0;
    Ear ear_;
    float mix_[kBlock * 2];
    static float clamp(float v, float lo, float hi) { return v == v ? std::max(lo, std::min(hi, v)) : lo; }
    template <class F> void each(F f) { std::lock_guard<std::mutex> k(m_); for (Voice& v : v_) if (v.id && !v.ending) f(v); }
    static void out(Voice& v, float s) { v.ending = true, v.fadeTo = 0, v.fadeStep = 1 / std::max(.01f, s); }
    static void drop(Voice& v) { if (v.f) fclose(v.f); v = Voice{}; }
    void load() {  // outside the lock: the game's thread never waits for the disk
        std::vector<std::pair<uint32_t, std::wstring>> want;
        {
            std::lock_guard<std::mutex> k(m_);
            for (Voice& v : v_) {
                if (!v.id || v.clip || v.bad) continue;
                const auto it = clips_.find(v.path);
                if (it != clips_.end()) v.clip = it->second, v.clip->used = ++tick_;
                else if (want.size() < 4) want.push_back({v.id, v.path});
            }
        }
        for (const auto& w : want) {
            auto c = std::make_shared<Clip>();
            const char* why = readWav(w.second, c.get());
            std::lock_guard<std::mutex> k(m_);
            for (Voice& v : v_) if (v.id && v.path == w.second && !v.clip) { if (why) v.bad = true; else v.clip = c; }
            if (why) { ++errors, lastError = why; continue; }
            c->used = ++tick_, held_ += c->all.size() * 2, clips_[w.second] = c;
            while (held_ > kMostHeld && clips_.size() > 1) {  // the one not used the longest, unless it plays
                auto old = clips_.end();
                for (auto it = clips_.begin(); it != clips_.end(); ++it) if (it->second.use_count() == 1 && (old == clips_.end() || it->second->used < old->second->used)) old = it;
                if (old == clips_.end()) break;
                held_ -= old->second->all.size() * 2, clips_.erase(old);
            }
        }
    }
    void aim(Voice& v) {
        float g = v.vol, side = 0;
        if (!v.everywhere) {
            const V d = v.at - ear_.at;
            const float far_ = mcore::len(d);
            g *= far_ <= v.full ? 1 : v.full / far_;
            if (far_ > v.far_ * .8f) g *= clamp((v.far_ - far_) / (v.far_ * .2f), 0, 1);  // gone at its edge, without a step
            if (far_ > .3f) side = clamp(mcore::dot(d, ear_.right) / far_, -1, 1) * std::min(1.f, far_ / 2);
        }
        v.toL = g * sqrtf(.5f * (1 - side * .85f)), v.toR = g * sqrtf(.5f * (1 + side * .85f));
        if (v.everywhere) v.toL = v.toR = g;
        if (v.fresh) v.l = v.toL, v.r = v.toR, v.fresh = false;
    }
    const int16_t* frame(Voice& v, int64_t i) {
        const Clip& c = *v.clip;
        if (!c.all.empty()) return &c.all[size_t(i) * c.ch];
        const int64_t per = int64_t(kWindow) / c.ch;
        if (v.winAt < 0 || i < v.winAt || i >= v.winAt + int64_t(v.win.size()) / c.ch) {
            if (!v.f) v.f = _wfsopen(c.path.c_str(), L"rb", _SH_DENYNO);
            const int64_t from = i, n = std::min(per, c.frames - from);
            v.win.assign(size_t(n) * c.ch, 0), v.winAt = from;
            if (v.f && !_fseeki64(v.f, c.dataAt + from * 2 * c.ch, SEEK_SET)) (void)!fread(v.win.data(), 2, v.win.size(), v.f);
        }
        return &v.win[size_t(i - v.winAt) * c.ch];
    }
    void add(Voice& v) {
        const Clip& c = *v.clip;
        const double step = double(c.rate) / kRate * v.pitch;
        const float ease = 1.f / (.05f * kRate), df = v.fadeStep / kRate;  // 50 ms: nothing clicks
        const bool quiet = v.toL + v.toR < 1e-4f && v.l + v.r < 1e-4f;
        for (int i = 0; i < kBlock; ++i) {
            if (v.pos >= double(c.frames)) {
                if (!v.loop) return drop(v);
                v.pos = double(c.loopAt) + fmod(v.pos - double(c.frames), double(std::max<int64_t>(1, c.frames - c.loopAt)));
            }
            if (df > 0) {
                v.fade += v.fadeTo > v.fade ? df : -df;
                if (v.fadeTo <= 0 && v.fade <= 0) return drop(v);
                if (v.fadeTo >= 1 && v.fade >= 1) v.fade = 1, v.fadeStep = 0;
                v.fade = clamp(v.fade, 0, 1);
            }
            v.l += (v.toL - v.l) * ease, v.r += (v.toR - v.r) * ease;
            if (!quiet) {
                const int64_t a = int64_t(v.pos), b = a + 1 < c.frames ? a + 1 : v.loop ? c.loopAt : a;
                const float t = float(v.pos - double(a));
                const int16_t* p = frame(v, a);
                const float l0 = p[0], r0 = p[c.ch - 1];
                if (b != a) p = frame(v, b);
                const float l = l0 + (p[0] - l0) * t, r = r0 + (p[c.ch - 1] - r0) * t, g = v.fade / 32768;
                mix_[i * 2] += l * v.l * g, mix_[i * 2 + 1] += r * v.r * g;
            }
            v.pos += step;
        }
    }
};
// ---- <map>.sounds.json: which file a name of the map's means, and its soundscapes ----
struct Sound { std::vector<std::string> files; float vol[2] = {1, 1}, pitch[2] = {1, 1}, full = 2, far_ = 50; bool loop = false; };
inline bool heardAll(const Sound& s) { return s.full >= 2000; }  // no fall-off in its script (songs): the same everywhere on the map, whatever the thing's radius says
struct Part { Sound s; std::string name; float every[2] = {0, 0}; int place = -1; bool anywhere = false; };  // place: the scape's position number; anywhere: round you
struct Scape { std::vector<Part> loops, randoms; std::vector<std::pair<std::string, float>> inside; };       // inside: another scape, that loud
struct Book {
    std::unordered_map<std::string, Sound> sounds;
    std::unordered_map<std::string, Scape> scapes;
    static std::string low(std::string t) { for (char& c : t) c = c >= 'A' && c <= 'Z' ? char(c + 32) : c == '\\' ? '/' : c; return t; }
    static bool fileOk(const std::string& n) {  // a name in the sound folder and nothing else
        if (n.size() < 5 || n.size() > 80 || low(n.substr(n.size() - 4)) != ".wav") return false;
        return std::all_of(n.begin(), n.end(), [](char c) { return isalnum(uint8_t(c)) || c == '_' || c == '-' || c == '.'; }) && n.find("..") == std::string::npos;
    }
    static void range(const mjson::Value* v, float to[2], float by, float lo, float hi) {  // a number or two
        if (!v) return;
        const bool two = v->is(mjson::ARR) && v->arr.size() >= 2;
        if (!two && !v->is(mjson::NUM) && !(v->is(mjson::ARR) && v->arr.size() == 1)) return;
        const mjson::Value& a = v->is(mjson::ARR) ? v->arr[0] : *v;
        to[0] = std::max(lo, std::min(hi, float(a.num * by))), to[1] = two ? std::max(to[0], std::min(hi, float(v->arr[1].num * by))) : to[0];
    }
    static Sound sound(const mjson::Value& j) {
        Sound s;
        if (const mjson::Value* f = j.get("files")) for (const mjson::Value& n : f->arr) if (n.is(mjson::STR) && fileOk(n.str) && s.files.size() < 64) s.files.push_back(n.str);
        range(j.get("vol"), s.vol, 1, 0, 1), range(j.get("pitch"), s.pitch, .01f, .1f, 4);
        s.full = j.f("full", 2) <= 0 ? 2000.f : std::max(.1f, j.f("full", 2)), s.far_ = s.full >= 2000 ? 2500.f : std::max(1.f, std::min(2000.f, j.f("far", 50))), s.loop = j.i("loop") != 0;
        return s;
    }
    static Part part(const mjson::Value& j) {
        Part p;
        p.s = sound(j), p.name = low(j.s("sound"));
        if (const mjson::Value* w = j.get("pos")) {
            if (w->is(mjson::NUM)) {
                if (w->num < 0) p.anywhere = true;
                else if (w->num <= 100000.0) {
                    const int at = int(w->num);
                    if (double(at) == w->num) p.place = at;
                }
            } else if (w->is(mjson::STR)) p.anywhere = true;
        }
        range(j.get("time"), p.every, 1, .1f, 3600);
        return p;
    }
    std::string load(const std::string& text) {
        mjson::Value v;
        if (const char* why = mjson::open(text, "RYKERS SOUNDS", &v)) return why;
        if (const mjson::Value* l = v.get("sounds")) for (const auto& p : l->obj) { Sound s = sound(p.second); if (!s.files.empty()) sounds[low(p.first)] = std::move(s); }
        if (const mjson::Value* l = v.get("scapes"))
            for (const auto& p : l->obj) {
                Scape s;
                if (const mjson::Value* a = p.second.get("loops")) for (const auto& j : a->arr) if (s.loops.size() < 32) s.loops.push_back(part(j));
                if (const mjson::Value* a = p.second.get("randoms")) for (const auto& j : a->arr) if (s.randoms.size() < 32) s.randoms.push_back(part(j));
                if (const mjson::Value* a = p.second.get("scapes")) for (const auto& j : a->arr) if (s.inside.size() < 16) s.inside.push_back({low(j.is(mjson::STR) ? j.str : j.s("name")), j.f("vol", 1)});
                scapes[low(p.first)] = std::move(s);
            }
        return "";
    }
    const Sound* find(const std::string& name) const { const auto i = sounds.find(low(name)); return i == sounds.end() ? nullptr : &i->second; }
};
// What a soundscape plays now: its loops, those of the ones inside it, and the ones that come now and then
struct Playing { Part p; float loud = 1; double next = 0; };
inline void gather(const Book& b, const std::string& name, float loud, std::vector<Playing>* loops, std::vector<Playing>* randoms, int deep = 0) {
    const auto i = b.scapes.find(Book::low(name));
    if (i == b.scapes.end() || deep > 6 || loops->size() + randoms->size() > 64) return;
    const auto take = [&](const Part& p, std::vector<Playing>* to) {
        Playing x;
        x.p = p, x.loud = loud;
        if (x.p.s.files.empty()) if (const Sound* s = b.find(p.name)) x.p.s.files = s->files, x.p.s.full = s->full, x.p.s.far_ = s->far_;
        if (!x.p.s.files.empty()) to->push_back(x);
    };
    for (const Part& p : i->second.loops) take(p, loops);
    for (const Part& p : i->second.randoms) take(p, randoms);
    for (const auto& k : i->second.inside) gather(b, k.first, loud * k.second, loops, randoms, deep + 1);
}
}  // namespace mmix
