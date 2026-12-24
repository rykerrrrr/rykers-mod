// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// What breaks on a map, and into what (r10\breaks\FORMAT.md, made by breaks.py out of the player's own game). Included by mapcore.h inside class World, so it runs
// without the game too. A thing's health is in the map's list ("brk"), not in its key values; without one Source never breaks it either, and it stays solid.
// Broken: its part is hidden and no longer solid in the same tick, OnBreak goes out, its sound plays, and its own pieces fly. A piece is one of a fixed pool of
// things at the end of the list (C_PIECE), so the stand-ins of maploose.h can have it like any loose thing; without one it falls, tumbles and lies down here.
public:
    std::vector<Kind> kinds;
    std::vector<Chunk> chunks;
    std::unordered_map<std::string, Surf> surfs;
    bool debris = true;                                // its pieces are drawn. Off: things break all the same, nothing flies
    bool breaksOn = true;                              // Things Break. Off: as before there was breaking: only the map's own breakables go when they are shot, and what the map itself breaks
    int broke = 0, flew = 0, booms = 0;                // so far
    static constexpr int kMostPieces = 100;            // the oldest goes for a new one
    static constexpr float kBoomGap = .15f;            // seconds between two blasts of the map: a row of barrels goes one after the other, not in one frame
    static constexpr float kLand = 3;                  // m/s a hit has to have before it hurts (Source: about 4)
    enum How { H_BULLET, H_CLUB, H_BLAST, H_LOGIC };
    struct Ram { V mid, half, ax[3], v; float kg = 1; };   // something that drives or flies: its box, its own axes, its speed
    struct Rammed { int broke = 0, pushed = 0, stands = 0; float kg = 0; };  // stands: met, and still a wall; kg: what it has to take along

    // From the middle of what comes, is there a wall of the map or a shut door before it? What will give way itself doesn't count
    bool behind(const Ram& r, const Xf& m, V lo, V hi, int i, int self) {
        const V q = m.back(r.mid), d = m.to(v3(std::max(lo.x, std::min(hi.x, q.x)), std::max(lo.y, std::min(hi.y, q.y)), std::max(lo.z, std::min(hi.z, q.z)))) - r.mid;
        const float l = mcore::len(d);
        if (l < .3f) return false;
        const V to = r.mid + d * (1 - .1f / l);
        if (!h_->clear(r.mid, to)) return true;
        const int p = h_->partBetween(r.mid, to), k = p > 0 && size_t(p) < whose_.size() ? whose_[size_t(p)] : kNobody;
        return p && (k == kNobody || (k != i && k != self && !(e[size_t(k)].spent || e[size_t(k)].c == C_PHYS || canHurt(e[size_t(k)]))));
    }
    const std::vector<int>& walls() const { return walls_; }  // what can break, and every loose thing
    V about(int i) { const Ent& x = e[size_t(i)]; return base_.empty() || !base_.count(i) ? x.pos + x.gone : posOf(i); }  // where it is, quickly; a template's may be made elsewhere
    int firstPiece() const { return pool_; }
    int piecesNow() const { int n = 0; if (pool_ >= 0) for (size_t i = size_t(pool_); i < e.size(); ++i) n += !e[i].dead; return n; }
    static bool canHurt(const Ent& x) { return !x.spent && !x.dead && !x.hidden && x.health > 0 && (x.c == C_BREAK || x.c == C_PHYS || x.c == C_PROP); }
    float kgOf(int i) const {
        const Ent& x = e[size_t(i)];
        if (x.mass > 0) return x.mass;
        const V d = x.hi - x.lo;
        return std::max(2.f, std::min(60.f, d.x * d.y * d.z * 300));
    }
    // Its box in its own axes, and where that is now
    bool ownBox(int i, Xf* m, V* lo, V* hi) {
        const Ent& x = e[size_t(i)];
        *m = at(i);
        if (x.hi.x > x.lo.x) {
            if (x.c != C_PIECE) { Xf own = x.rot; own.t = x.pos, *m = *m * own; }
            return *lo = x.lo, *hi = x.hi, true;
        }
        return x.part && h_->bounds(x.part, lo, hi);
    }
    // The way of a moving box and a thing's box: do they meet within `ahead` seconds (or did just now)? n: the side it is met on (the axis that closed last)
    static bool meets(const Ram& r, const Xf& m, V lo, V hi, float ahead, V* n) {
        const V b[3] = {m.turn(v3(1, 0, 0)), m.turn(v3(0, 1, 0)), m.turn(v3(0, 0, 1))}, d = m.to((lo + hi) * .5f) - r.mid, h = (hi - lo) * .5f;
        const float A[3] = {r.half.x, r.half.y, r.half.z}, B[3] = {h.x, h.y, h.z};
        float in = -1e9f, out = 1e9f;
        const auto axis = [&](V a, bool side) {
            const float l = mcore::len(a);
            if (l < .01f) return true;
            a = a * (1 / l);
            float reach = 0;
            for (int k = 0; k < 3; ++k) reach += A[k] * fabsf(mcore::dot(r.ax[k], a)) + B[k] * fabsf(mcore::dot(b[k], a));
            const float gap = mcore::dot(d, a), v = mcore::dot(r.v, a);
            if (fabsf(v) < 1e-3f) return fabsf(gap) <= reach;
            float p = (gap - reach) / v, q = (gap + reach) / v;
            if (p > q) std::swap(p, q);
            if (p > in) { in = p; if (side) *n = a; }
            out = std::min(out, q);
            return in <= out;
        };
        for (int k = 0; k < 3; ++k) if (!axis(r.ax[k], true) || !axis(b[k], true)) return false;
        for (int k = 0; k < 9; ++k) if (!axis(mcore::cross(r.ax[k / 3], b[k % 3]), false)) return false;
        return in <= ahead && out >= 0;
    }
    // A car, or something thrown, before it is there: what gives way breaks or is pushed on, so it never stops at a slab that is about to go. self: the thing it is
    Rammed ram(const Ram& r, float ahead, int act, int self = kNobody) {
        Rammed o;
        const float fast = mcore::len(r.v), size_ = mcore::len(r.half);
        if (fast < .5f) return o;
        for (const int i : walls_) {
            Ent& x = e[size_t(i)];
            if (i == self || x.hidden || x.dead || x.spent || x.nosolid || (self != kNobody && x.parent == self) || (x.parent < 0 && mcore::len(about(i) - r.mid) > x.reach + size_ + fast * ahead + .5f)) continue;
            Xf m;
            V lo, hi, n;
            if (!ownBox(i, &m, &lo, &hi) || !meets(r, m, lo, hi, ahead, &n) || behind(r, m, lo, hi, i, self)) continue;
            if (x.c == C_BREAK && x.flags & 2 && self == kNobody && fast * .3937f >= x.health) { destroy(i, act, r.v), ++o.broke, o.kg += kgOf(i); continue; }  // Break on Touch (GUESS, SDK memory: inches a second / 100 against its health)
            const float in = fabsf(mcore::dot(r.v, n));  // how fast it comes at that side: along a fence is no hit
            const V flat = v3(r.v.x, r.v.y, 0);
            freed(x, "forcetoenablemotion", in * 39.37f * r.kg);
            if (in > kLand && x.crash && canHurt(x) && now >= x.bumpAt) {
                x.bumpAt = now + .4;
                hit(i, (in - kLand) * 20 * std::min(1.f, r.kg / 60), act, H_CLUB, r.v);
                if (x.spent) { ++o.broke, o.kg += kgOf(i); continue; }
            }
            const float kg = kgOf(i);
            if (x.c == C_PHYS && looseOn && !(x.flags & 8 && !x.on) && r.kg > kg * .3f && mayMove(i)) {  // too tough or not to be broken: it goes along
                if (x.body) { ++o.pushed; continue; }  // the game's own bodies see to it
                const V to = flat * (r.kg / (r.kg + kg) * 1.05f);
                const bool first = x.pass <= now;
                if (first) o.kg += kg, ++o.pushed;
                wake(i, V());
                if (!x.awake) { ++o.stands; continue; }
                x.pass = now + .35;
                if (mcore::dot(x.speed, flat) < mcore::dot(to, flat)) x.speed = v3(to.x, to.y, std::max(x.speed.z, first ? std::min(2.f, in * .12f) : -9.f)), x.turning = first ? roll(-120, 120) : x.turning, x.still = 0;
                continue;
            }
            if (in > 1 && !x.nosolid) ++o.stands;
        }
        return o;
    }
    void punch(V from, V dir, float reach, float damage) {  // a fist, a bat
        float d = reach;
        const int i = aimed(from, dir, reach, [](const Ent& x) { return x.part && (canHurt(x) || x.c == C_PHYS); }, &d);
        if (i == kNobody || !h_->clear(from, from + dir * std::max(0.f, d - .1f))) return;
        if (e[size_t(i)].c == C_PHYS) wake(i, dir * (30 / (20 + kgOf(i))) + v3(0, 0, .3f));
        if (canHurt(e[size_t(i)])) hit(i, damage, kYou, H_CLUB, dir * 2);
    }
    void bang(int i, float damage, V v) {  // caught in a blast
        Ent& x = e[size_t(i)];
        wake(i, v);
        if (!canHurt(x)) return;
        if (const Kind* k = kindOf(x); k && k->late) return ignite(i);  // it only catches fire, and goes a little later
        hit(i, damage, kYou, H_BLAST, v);
    }
    void landed(int i, float by) {  // it came down or hit something so hard: its sound
        const Ent& x = e[size_t(i)];
        if (by < 1.5f || now < landAt_ || mcore::len(posOf(i) - you.mid) > 30) return;
        const auto s = surfs.find(x.c == C_PIECE ? chunks[size_t(x.piece)].surf : x.surf);
        if (s == surfs.end()) return;
        const std::string& name = by > 3.5f && !s->second.hard.empty() ? s->second.hard : s->second.soft;
        if (!name.empty()) landAt_ = now + .07, h_->sound(i, S_PLAY, name, 1);
    }
    void pieceGone(int i) { Ent& x = e[size_t(i)]; sleep(i), x.dead = x.hidden = true; }

private:
    std::vector<int> walls_, burning_, whose_;  // whose_: by part
    int pool_ = -1;
    bool table_ = false;  // the file says what breaks
    double landAt_ = 0, boomAt_ = 0, crackAt_ = 0;
    uint32_t born_ = 0;
    struct Boom { V at; float damage, radius; int ent; };
    std::vector<Boom> booms_;

    const Kind* kindOf(const Ent& x) const { return x.kind >= 0 && size_t(x.kind) < kinds.size() ? &kinds[size_t(x.kind)] : nullptr; }
    static bool fine(float v) { return mcore::fin(v); }
    void readBreaks(const mjson::Value& v) {
        const mjson::Value* b = v.get("breaks");
        if (!b || !b->is(mjson::OBJ) || b->i("version") != 1) return;
        table_ = true;
        if (const mjson::Value* l = b->get("pieces"))
            for (const mjson::Value& j : l->arr) {
                Chunk c;
                c.part = j.i("part"), c.skin = std::max(0, std::min(255, j.i("skin"))), c.kg = std::max(.05f, std::min(5000.f, j.f("kg", 1))), c.surf = low(j.s("surf"));
                if (c.part < 0 || c.part > kMostPart || !vec(j.get("lo"), &c.lo) || !vec(j.get("hi"), &c.hi) || !(c.hi.x > c.lo.x && c.hi.y > c.lo.y && c.hi.z > c.lo.z)) c.part = 0;
                chunks.push_back(c);
            }
        const auto known = [&](double n) { return n >= 0 && n < double(chunks.size()); };
        if (const mjson::Value* l = b->get("kinds"))
            for (const mjson::Value& j : l->arr) {
                Kind k;
                k.surf = low(j.s("surf")), k.snd = low(j.s("snd")), k.life = std::max(0.f, j.f("life")), k.fire = j.i("fire"), k.late = j.i("late") != 0, k.touchy = j.i("touchy") != 0;
                if (const mjson::Value* h = j.get("hurt")) for (size_t n = 0; n < 3 && n < h->arr.size(); ++n) k.hurt[n] = std::max(0.f, std::min(100.f, float(h->arr[n].num)));
                if (const mjson::Value* h = j.get("blast")) if (h->arr.size() == 2) k.blast = std::max(0.f, std::min(2000.f, float(h->arr[0].num))), k.radius = std::max(0.f, std::min(40.f, float(h->arr[1].num)));
                if (const mjson::Value* p = j.get("pieces"))
                    for (const mjson::Value& q : p->arr) {
                        if (q.arr.size() != 6 || !known(q.arr[0].num) || k.pieces.size() >= size_t(kMostPieces)) continue;
                        const Spot s{int(q.arr[0].num), v3(float(q.arr[1].num), float(q.arr[2].num), float(q.arr[3].num)), std::max(0.f, float(q.arr[4].num)), std::max(0.f, std::min(30.f, float(q.arr[5].num)))};
                        if (mcore::fin(s.at) && mcore::len(s.at) < 50 && fine(s.fade) && fine(s.burst)) k.pieces.push_back(s);
                    }
                if (const mjson::Value* a = j.get("any")) {
                    if (const mjson::Value* of = a->get("of")) for (const mjson::Value& q : of->arr) if (known(q.num) && k.any.size() < 256) k.any.push_back(int(q.num));
                    k.count = std::max(0, std::min(30, a->i("n")));
                }
                kinds.push_back(std::move(k));
            }
        if (const mjson::Value* s = b->get("surfs")) for (const auto& p : s->obj) if (p.second.is(mjson::OBJ)) surfs[low(p.first)] = {low(p.second.s("hard")), low(p.second.s("soft"))};
    }
    void readBrk(const mjson::Value& j, Ent* x) {
        const mjson::Value* b = j.get("brk");
        if (!b || !b->is(mjson::OBJ)) return;
        x->kind = b->i("kind", -1), x->hp = std::max(0.f, std::min(1e6f, b->f("hp")));
        if (const mjson::Value* c = b->get("crash")) x->crash = c->num != 0;
    }
    void whole(Ent& x) const { if (table_ && (x.c == C_BREAK || x.c == C_PHYS || x.c == C_PROP)) x.health = x.kind >= 0 ? x.hp : 0; }  // also when a template makes it anew
    void breakBegin() {
        for (Ent& x : e) whole(x);
        for (size_t i = 0; i < e.size(); ++i) {
            Ent& x = e[i];
            if (x.part && whose_.size() <= size_t(x.part)) whose_.resize(size_t(x.part) + 1, kNobody);
            if (x.part) whose_[size_t(x.part)] = int(i);
            if (!x.part || !(x.c == C_PHYS || ((x.c == C_BREAK || x.c == C_PROP) && (x.kind >= 0 || x.health > 0)))) continue;
            walls_.push_back(int(i));
            Xf m;
            V lo, hi;
            if (ownBox(int(i), &m, &lo, &hi)) for (int k = 0; k < 8; ++k) x.reach = std::max(x.reach, mcore::len(m.to(v3(k & 1 ? hi.x : lo.x, k & 2 ? hi.y : lo.y, k & 4 ? hi.z : lo.z)) - about(int(i))));
        }
        if (chunks.empty() || kinds.empty()) return;
        pool_ = int(e.size());
        Ent p;
        p.cls = "piece", p.c = C_PIECE, p.dead = p.hidden = true;
        e.resize(e.size() + size_t(kMostPieces), p);
    }

    // ---- Hurt, burning, gone ----
    void freed(Ent& x, const char* key, float by) {  // the map holds it in place till something hits it hard enough (Source: inches a second by kilograms, or damage)
        if (x.c != C_PHYS || !(x.flags & 8) || x.on) return;
        if (const float least = x.num(key); least > 0 && by >= least) x.on = true, x.flags &= ~8u;
    }
    void hit(int i, float by, int act, How how = H_LOGIC, V push = V()) {
        Ent& x = e[size_t(i)];
        if (x.dead || x.spent || (!breaksOn && how != H_LOGIC && x.c != C_BREAK)) return;
        const Kind* k = kindOf(x);
        if (k && how != H_LOGIC) by *= k->hurt[how];
        if (how != H_LOGIC && by < x.num("minhealthdmg")) return;  // the map maker's own: smaller hits do nothing
        if (by == 0) return;
        freed(x, "damagetoenablemotion", by);
        x.health -= by;
        fire(i, "onhealthchanged", act, std::to_string(x.health));
        if (x.health <= 0) return destroy(i, act, push);
        if (k && k->fire == 2 && x.health <= x.hp * .5f) ignite(i);
    }
    void ignite(int i) {
        Ent& x = e[size_t(i)];
        if (x.burnt > 0 || x.spent) return;
        x.burnt = now + roll(1, 2.5f), burning_.push_back(i);
        note(x, "burns"), h_->burn(middleNow(i));
    }
    V middleNow(int i) { Xf m; V lo, hi; return ownBox(i, &m, &lo, &hi) ? m.to((lo + hi) * .5f) : posOf(i); }
    void destroy(int i, int act, V push = V()) {
        Ent& x = e[size_t(i)];
        if (x.spent) return;
        const Kind* k = kindOf(x);
        x.spent = x.hidden = x.nosolid = true, x.burnt = 0, x.until = now + .1, ++broke;
        note(x, "breaks"), fire(i, "onbreak", act);
        if (k) {
            const V mid = middleNow(i);
            if (!k->snd.empty() && now >= crackAt_) crackAt_ = now + .03, h_->sound(i, S_PLAY, k->snd, 1);
            if (debris && pool_ >= 0) burst(i, *k, mid, push);
            if (k->blast > 0 && booms_.size() < 256) booms_.push_back({mid, k->blast, k->radius, i});
        }
        if (x.c == C_PHYS) sleep(i);
        for (size_t n = 0; n < e.size(); ++n) if (e[n].parent == i && !e[n].dead) kill(int(n), true);  // as Source: what hangs on it goes too
    }
    void breaking() {  // every tick: what burns goes in its time; the blasts one after the other
        for (size_t n = burning_.size(); n-- > 0;) {
            const int i = burning_[n];
            const Ent& x = e[size_t(i)];
            if (x.burnt > 0 && !x.dead && now < x.burnt) continue;
            burning_.erase(burning_.begin() + long(n));
            if (x.burnt > 0 && !x.dead) destroy(i, kYou);
        }
        if (booms_.empty() || now < boomAt_) return;
        const Boom b = booms_.front();
        booms_.erase(booms_.begin()), boomAt_ = now + kBoomGap, ++booms;
        h_->boom(b.at, b.damage, b.radius);
        for (const int i : walls_) {
            Ent& x = e[size_t(i)];
            Xf m;
            V lo, hi;
            if (i == b.ent || x.hidden || x.dead || mcore::len(about(i) - b.at) > b.radius + x.reach + 20 || !ownBox(i, &m, &lo, &hi)) continue;
            const V q = m.back(b.at), near_ = m.to(v3(std::max(lo.x, std::min(hi.x, q.x)), std::max(lo.y, std::min(hi.y, q.y)), std::max(lo.z, std::min(hi.z, q.z)))), d = near_ - b.at;
            const float l = mcore::len(d), by = b.damage * (1 - l / std::max(.1f, b.radius));
            if (by < 1 || (l > .2f && !h_->clear(b.at, b.at + d * (1 - .1f / l)))) continue;
            const float go = std::min(9.f, by * .12f) * std::min(1.f, 40 / kgOf(i));
            bang(i, by, mcore::unit(middleNow(i) - b.at, v3(0, 0, 1)) * go + v3(0, 0, go * .5f));
        }
    }

    // ---- The pieces ----
    void burst(int i, const Kind& k, V mid, V push) {
        Ent& x = e[size_t(i)];
        Xf own = x.rot;
        own.t = x.pos;
        const Xf m = at(i) * own;
        const float l = mcore::len(push);
        if (l > 25) push = push * (25 / l);
        for (const Spot& s : k.pieces) fly(s.chunk, m * slid(s.at), mid, s.burst, x.speed, push, s.fade > 0 ? s.fade : 45);
        if (k.any.empty()) return;
        Xf b;
        V lo, hi;
        if (!ownBox(i, &b, &lo, &hi)) return;
        for (int n = 0; n < k.count; ++n) {
            const Chunk& c = chunks[size_t(k.any[size_t(roll(0, float(k.any.size()) - .001f))])];
            Xf t = turnAbout(V(), v3(roll(-1, 1), roll(-1, 1), roll(-1, 1) + .001f), roll(0, 360));
            t.t = b.to(v3(roll(lo.x, hi.x), roll(lo.y, hi.y), roll(lo.z, hi.z))) - t.turn((c.lo + c.hi) * .5f);
            fly(int(&c - &chunks[0]), t, mid, 2.54f, x.speed, push, k.life > 0 ? k.life : roll(5, 10));
        }
    }
    void fly(int chunk, const Xf& m, V mid, float out, V has, V push, float life) {
        const Chunk& c = chunks[size_t(chunk)];
        if (!c.part) return;  // this map's glb has no such mesh
        int to = kNobody;
        for (int n = pool_; n < int(e.size()); ++n) {
            if (e[size_t(n)].dead) { to = n; break; }
            if (to == kNobody || e[size_t(n)].born < e[size_t(to)].born) to = n;
        }
        pieceGone(to);
        Ent& x = e[size_t(to)];
        x.dead = x.hidden = x.tried = x.tilted = false, x.over = 0, x.piece = chunk, x.part = 0, x.lo = c.lo, x.hi = c.hi, x.mass = c.kg, x.born = ++born_, x.size = 1, x.until = now + life, x.still = 0;
        const V at_ = m.to((c.lo + c.hi) * .5f);
        const V v = has + push * roll(.35f, .8f) + mcore::unit(at_ - mid, v3(0, 0, 1)) * out + v3(roll(-.5f, .5f), roll(-.5f, .5f), roll(.2f, 1.2f) + mcore::len(push) * .06f);
        x.awake = true, ++flying_, ++flew;
        setPose(to, m, v), x.speed = v;
        const float wild = std::min(400.f, 60 + mcore::len(v) * 30) / std::max(.6f, mcore::len(c.hi - c.lo));
        x.spin = v3(roll(-wild, wild), roll(-wild, wild), roll(-wild, wild));
    }
    void pieceTick(int i, float dt) {
        Ent& x = e[size_t(i)];
        const float left = float(x.until - now);
        if (left <= 0) return pieceGone(i);
        x.size = std::min(1.f, left);  // it can't fade (the drawer has no glass for it): it shrinks away in its last second
        if (!x.awake && x.over) {  // what it lies on moves, breaks or is taken away: up again
            const Ent* on_ = size_t(x.over) < whose_.size() && whose_[size_t(x.over)] != kNobody ? &e[size_t(whose_[size_t(x.over)])] : nullptr;
            if (!on_ || on_->hidden || on_->dead || on_->nosolid || on_->awake || on_->pass > now || moves(whose_[size_t(x.over)])) x.awake = true, ++flying_, x.still = 0, x.over = 0;
        }
        if (x.body || !x.awake) { x.moving = x.body || left < 1; return; }
        V lo, hi, g;
        if (!boxOf(i, &lo, &hi)) return pieceGone(i);
        const V c = (lo + hi) * .5f, flat = v3(x.speed.x, x.speed.y, 0);
        const float go = mcore::len(flat) * dt;
        x.speed.z -= kFall * dt;
        const V ahead_ = c + mcore::unit(flat) * (go + .08f);
        if (go > .02f && (!h_->clear(c, ahead_) || h_->partBetween(c, ahead_))) x.speed.x *= -.25f, x.speed.y *= -.25f, x.spin = x.spin * .5f;  // a wall
        V by = x.speed * dt;
        if (const V up_ = c + v3(0, 0, by.z + .05f); by.z > 0 && (!h_->clear(c, up_) || h_->partBetween(c, up_))) by.z = 0, x.speed.z = 0;  // a ceiling
        if (const V to = v3(c.x + by.x, c.y + by.y, c.z); go > 1e-4f && !h_->clear(c, to)) by.x = by.y = 0, x.speed.x = x.speed.y = 0;  // a corner: it stays
        const float fall = std::max(0.f, -by.z);
        const V foot = v3(c.x + by.x, c.y + by.y, lo.z);
        const float up = std::max(.3f, std::min(.6f, c.z - lo.z));
        V g2;
        bool on = h_->ground(foot, up, fall + .03f, &g);
        x.over = h_->partBelow(foot, up, fall + .03f, &g2);  // a lift, a bridge, a crate
        if (x.over && (!on || g2.z > g.z - .005f)) on = true, g = g2;
        else x.over = 0;
        V turn = x.spin * dt;
        if (on) {
            const float hard = -x.speed.z, slow = std::max(0.f, 1 - 5 * dt);
            by.z = g.z - lo.z, x.speed.z = hard > 2.5f ? hard * .25f : 0, x.speed.x *= slow, x.speed.y *= slow;
            if (hard > 2.5f) landed(i, hard), x.spin = x.spin * .6f;
            else {  // it lies down on its flat side
                const V d = x.hi - x.lo;
                V a = at(i).turn(d.x <= d.y && d.x <= d.z ? v3(1, 0, 0) : d.y <= d.z ? v3(0, 1, 0) : v3(0, 0, 1));
                if (a.z < 0) a = a * -1;
                const V ax = mcore::cross(a, v3(0, 0, 1));
                const float s = mcore::len(ax), deg = atan2f(s, a.z) / kDeg;
                x.spin = x.spin * slow;
                turn = s > 1e-4f ? ax * (std::min(deg, std::min(deg * 7, 200.f) * dt) / s) : V();
                x.still = deg < 1.5f && mcore::len(x.speed) < .15f ? x.still + dt : 0;
            }
        }
        const float deg = mcore::len(turn);
        Xf m = at(i);
        if (deg > 1e-4f) m = turnAbout(c, turn, deg) * m;
        const V v = x.speed;
        setPose(i, slid(by) * m, v), x.moving = true;
        if (x.still > .25f) sleep(i), x.moving = false;
        else if (x.gone.z < -400) pieceGone(i);
    }
    int flying_ = 0;
