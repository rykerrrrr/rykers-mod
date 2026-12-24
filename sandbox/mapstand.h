// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The map's own people, standing on it (standcore.h), drawn by Vodka as meshes with moves (people_core.h). Included by mapents.h, inside namespace maplife.
// <map>.scenes.json and the models it names are made on the player's PC from their own games. No file, a file that is bad, a model that is missing, a Vodka or
// drawer that can't (PEOPLE_OK), or "Map's Own People" off: nobody is there, and everything else is as it was.
// - Only pictures: no person of GTA's, nothing to clean up, nothing saved or sent to friends, and you walk through them.
namespace stand {
constexpr float kFar = 90;
constexpr uint32_t kKey = 0x60800000u;
bool g_want = true;
struct S {
    std::map<std::string, bool> meshes;                    // asked for; true: can't be drawn
    std::unordered_map<int, float> down;                   // how far under them the floor is: once, for who stands still
    int drawn = 0;
    double at = 0;                                         // World::now of the last picture
} g_s;

mstand::Cast* cast() { return g.on && g_files && g_files->done && !g_files->still ? g_files->cast.get() : nullptr; }
bool can() { return meshdraw::there() && (vdb::get(meshdraw::g.b->header.vodka_flags) & peoplecore::PEOPLE_OK) != 0; }
bool there() { const mstand::Cast* c = cast(); return c && !c->people.empty() && can(); }
bool owns(int ent) { return g_want && there() && cast()->ents.count(ent) != 0; }

std::unique_ptr<mstand::Cast> read(const std::wstring& path, const std::wstring& dir, const mlife::World* w) {  // on the thread that reads the map's files
    std::string s;
    if (!hl2core::readSmall(path, &s, 16u << 20)) return nullptr;
    auto c = std::make_unique<mstand::Cast>();
    const std::string why = c->load(s);
    if (!why.empty()) return logf("map life: its people are left out: %s", why.c_str()), nullptr;
    std::vector<std::pair<std::string, std::string>> all;
    for (const auto& m : c->models) all.push_back({m.first, m.second.mesh});
    size_t bad = 0;
    for (const auto& m : all) {
        std::wstring f = dir + L"\\" + hl2core::widen(m.second.substr(0, m.second.size() - 4)) + L".people.txt";
        std::replace(f.begin(), f.end(), L'/', L'\\');
        s.clear();
        if (!hl2core::readSmall(f, &s, 1u << 20)) c->models.erase(m.first), ++bad;
        else bad += !c->kind(m.first, s);
    }
    c->join(w);
    if (bad) logf("map life: %zu of its people's models aren't there or are bad: left out", bad);
    return c;
}
void begin() {
    g_s = S{};
    if (const mstand::Cast* c = cast()) logf("map life: %zu people of the map's own, %zu models%s", c->people.size(), c->models.size(), can() ? "" : ": nobody is drawn, this drawer can't draw people");
}
void off() {
    for (const auto& m : g_s.meshes) maps::letGo(m.first);
    g_s = S{};
}
float dropOf(const mstand::Person& p, const mlife::World& w, const mcore::V& at) {  // not who rides on something
    if ((p.ent >= 0 && w.e[size_t(p.ent)].parent >= 0) || mfloor::g_step != mfloor::ON) return 0;
    const auto k = g_s.down.find(p.id);
    if (k != g_s.down.end()) return k->second;
    return g_s.down[p.id] = mstand::Cast::drop(g_host, p, at);
}
void draw(ULONGLONG t) {
    g_s.drawn = 0;
    mstand::Cast* const c = cast();
    mlife::World* const w = world();
    if (!g_want || !c || !w || !can() || !maps::g_here.on || g.mesh != maps::g_here.mesh) return;
    const float dt = float(w->now - g_s.at);
    g_s.at = w->now;
    struct Near { float d; mstand::Person* p; mcore::V at; float heading; };
    std::vector<Near> v;
    for (mstand::Person& p : c->people) {
        Near n{0, &p, {}, 0};
        if (!c->where(*w, p, &n.at, &n.heading)) continue;
        n.d = mcore::len(n.at - w->you.mid);
        if (n.d >= kFar) continue;
        if (std::any_of(v.begin(), v.end(), [&](const Near& o) { return mcore::len(o.at - n.at) < mstand::kSame; })) continue;  // the first of the file is the one you see
        mstand::Cast::look(p, n.at, &n.heading, w->you.feet, dt);
        v.push_back(n);
    }
    std::sort(v.begin(), v.end(), [](const Near& a, const Near& b) { return a.d < b.d; });
    for (const Near& n : v) {
        if (g_s.drawn >= int(peoplecore::kMost) || meshdraw::g.list.size() + 2 > vdb::kMaxItems) break;
        const mstand::Person& p = *n.p;
        const mstand::Model& m = c->models.at(p.model);
        const auto was = g_s.meshes.find(m.mesh);
        if (was != g_s.meshes.end() && was->second) continue;
        uint32_t err = 0;
        const meshdraw::State is = meshdraw::want(m.mesh, t, &err);
        g_s.meshes[m.mesh] = is == meshdraw::FAILED;
        if (is == meshdraw::FAILED) logf("map life: one of its people can't be drawn: %s", meshdraw::why(err));
        const vdb::MeshEntry* e = is == meshdraw::READY ? meshdraw::entry(m.mesh) : nullptr;
        if (!e) continue;
        peoplecore::Play play;
        play.now = p.move, play.t = mstand::Cast::time(p, w->now);
        uint32_t groups = 0;
        int body = p.body;
        for (size_t i = 0; i < m.kind.groups.size() && i < 6; ++i) groups = peoplecore::group(groups, int(i), body % m.kind.groups[i].choices), body /= m.kind.groups[i].choices;  // Source's one number for all of them
        const Vector3 at = toWorld(n.at - mcore::v3(0, 0, dropOf(p, *w, n.at)));
        const float feet[3] = {at.x, at.y, at.z};
        vdb::Item it[2];
        peoplecore::items(meshdraw::g.b->meshes, int(e - meshdraw::g.b->meshes), kKey | uint32_t(&p - c->people.data()), feet, n.heading * mlife::kDeg, 1, play, p.skin >= 0 && p.skin < m.kind.skins ? p.skin : 0, groups, 0xFFFFFFFFu, it);
        meshdraw::add(it[0]), meshdraw::add(it[1]);  // always side by side
        ++g_s.drawn;
    }
}
}  // namespace stand
