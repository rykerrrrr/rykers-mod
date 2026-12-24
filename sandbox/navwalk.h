// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// navwalk.h: people who follow the walk mesh (nav.h). No game call: tick() gets where everybody is and says what each should do; navgta.h turns
// that into tasks, test\walk.cpp into a pretend game.
//   Orders: stay, go there, follow someone, wander, attack, flee.
//   Stuck: no nearer to the corner for 1.5 s -> another path; again -> the area is avoided; the third time -> put on the next corner.
//   Falling: under the mesh, or falling for 1.5 s -> put back where they last stood; twice in 6 s at one spot -> on to the next corner, that area avoided.
//   Drops are walked off; jumps and ladders are a glide along a line, worked out here (GTA's own ladder task needs GTA's own ladder).
//   At most `ordersPerFrame` new tasks a frame: a burst of tasks is known to crash the game (LEARNED-FROM-SIXM.md 4.9: 6 for city people).
#pragma once
#include "nav.h"

namespace navwalk {
using nav::P;
enum Order : uint8_t { STAY, GO, FOLLOW, WANDER, ATTACK, FLEE };
enum Do : uint8_t { NOTHING, WALK_TO, STAND, FIGHT, GLIDE, PLACE };  // GLIDE: put exactly there this tick, gravity off; PLACE: put there once
struct Cmd { Do what = NOTHING; P to; uint8_t gait = 1; };            // gait: 1 walk, 2 run, 3 sprint
struct Seen { P at; float vz = 0; bool limp = false, dead = false; };  // feet
struct World {  // what the caller knows
    virtual bool clear(P a, P b) = 0;       // nothing of the map between two points
    virtual ~World() {}
};
struct Config { int most = 16, ordersPerFrame = 6; float shootFrom = 25, followGap = 2.2f; };

struct Person {
    bool on = false;
    Order order = STAY;
    P aim;             // GO: where to; FOLLOW, ATTACK, FLEE: where that one is now (kept fresh by the caller)
    bool aimAlive = true;
    // inside
    uint32_t ask = 0;
    nav::Path path;
    size_t next = 0;
    P asked, last, best, fellAt;
    float bestD = 1e9f, nearerAt = 0, askedAt = -9, restTill = 0, fellTime = -99, airSince = -1, glide = -1, glideLen = 0;
    int stuck = 0;
    P from, to;
    bool stands = false, arrived = false, haveLast = false, lost = false;
    Do said = NOTHING;
    P saidTo;
    uint8_t saidGait = 0, pace = 1;
    // counts
    int repaths = 0, placed = 0;
};

class Group {
public:
    Config cfg;
    nav::Doors doors;
    std::vector<Person> men;
    nav::Crowd crowd;
    void start(nav::Mesh* m) { m_ = m, men.assign(size_t(cfg.most), Person{}), crowd.clear(), avoided_.clear(), turn_ = 0; }
    int add(Order o, P aim) {  // -1: full
        for (size_t i = 0; i < men.size(); ++i)
            if (!men[i].on) { men[i] = Person{}, men[i].on = true, tell(int(i), o, aim); return int(i); }
        return -1;
    }
    void drop(int i) { if (men[i].ask) crowd.drop(men[i].ask); men[i] = Person{}; }
    void tell(int i, Order o, P aim) {
        Person& p = men[i];
        if (p.ask) crowd.drop(p.ask), p.ask = 0;
        p.order = o, p.aim = aim, p.aimAlive = true, p.path.at.clear(), p.next = 0, p.askedAt = -9, p.restTill = 0, p.arrived = p.lost = false, p.stuck = 0, p.said = NOTHING;
    }
    size_t avoided() const { return avoided_.size(); }
    // One frame. seen and out: one per person, in men's order
    void tick(float now, const Seen* seen, Cmd* out, World& w) {
        if (!m_) return;
        crowd.frame(*m_, doors);
        orders_ = 0;
        const size_t n = men.size();
        ++turn_;
        for (size_t k = 0; k < n; ++k) {  // another one first each frame, so the order limit starves nobody
            const size_t i = (k + turn_) % n;
            out[i] = Cmd{};
            if (men[i].on) one(men[i], now, seen[i], out[i], w);
        }
    }

private:
    nav::Mesh* m_ = nullptr;
    std::vector<uint32_t> avoided_;
    size_t turn_ = 0;
    int orders_ = 0;
    uint32_t rnd_ = 2463534242u;
    uint32_t rnd() { rnd_ ^= rnd_ << 13, rnd_ ^= rnd_ >> 17, rnd_ ^= rnd_ << 5; return rnd_; }

    void say(Person& p, Cmd& c, Do what, P to, uint8_t gait, bool again = false) {  // a task only when it changes, and only so many a frame
        if (!again && p.said == what && (what == STAND || what == FIGHT || (nav::dist(p.saidTo, to) < .3f && p.saidGait == gait))) return;
        if (orders_ >= cfg.ordersPerFrame) return;
        ++orders_, c.what = what, c.to = to, c.gait = gait, p.said = what, p.saidTo = to, p.saidGait = gait;
    }
    void avoid(P at) {  // the area there costs more from now on (A_AVOID); at most 256 a visit
        const uint32_t a = m_->nearest(at, 1, nullptr, 2, 1);
        if (a != nav::kNone && !(m_->areas[a].flags & nav::A_AVOID) && avoided_.size() < 256) m_->areas[a].flags |= nav::A_AVOID, avoided_.push_back(a);
    }
    void place(Person& p, Cmd& c, P to) {  // never held back by the limit: it isn't a task
        c.what = PLACE, c.to = to, p.said = NOTHING, ++p.placed, p.last = to, p.airSince = -1, p.bestD = 1e9f;
    }
    void request(Person& p, float now, P from, P to) {
        if (p.ask) crowd.drop(p.ask);
        p.ask = crowd.ask(from, to, {}), p.asked = to, p.askedAt = now;
    }
    bool spot(P from, float least, float most, const P* awayFrom, P* out) {  // a place on the same island; awayFrom: the farthest of 24 from it
        const uint32_t a = m_->nearest(from, 2);
        if (a == nav::kNone) return false;
        float best = -1;
        for (int t = 0; t < 24; ++t) {
            const float ang = float(rnd() % 6283) / 1000, r = least + (most - least) * float(rnd() % 1000) / 1000;
            P q;
            const uint32_t b = m_->nearest(nav::pt(from.x + cosf(ang) * r, from.y + sinf(ang) * r, from.z), 3, &q, 6, 6);
            if (b == nav::kNone || m_->areas[b].island != m_->areas[a].island || (m_->areas[b].flags & nav::A_AVOID)) continue;
            if (!awayFrom) return *out = q, true;
            const float d = nav::dist(q, *awayFrom);
            if (d > best) best = d, *out = q;
        }
        return best > (awayFrom ? nav::dist(from, *awayFrom) : 0);
    }

    void one(Person& p, float now, const Seen& s, Cmd& c, World& w) {
        if (s.dead) return;
        if (p.glide >= 0) return gliding(p, now, s, c);
        P on;
        const uint32_t area = m_->nearest(s.at, .8f, &on, 1.f, .6f);
        if (s.limp) { p.said = NOTHING, p.bestD = 1e9f, p.nearerAt = now, p.airSince = -1; if (!p.haveLast || s.at.z > p.last.z - 6) return; }  // on the ground from a hit: nothing until up
        // Falling
        const bool air = area == nav::kNone && s.vz < -2.f;
        if (!air) p.airSince = -1;
        else if (p.airSince < 0) p.airSince = now;
        if (p.haveLast && ((air && now - p.airSince > 1.5f) || s.at.z < p.last.z - 6)) {
            const bool same = now - p.fellTime < 6 && nav::dist(p.last, p.fellAt) < 2;
            p.fellTime = now, p.fellAt = p.last;
            if (same) {
                avoid(p.last);
                P q = p.last;
                if (p.next < p.path.at.size()) q = p.path.at[p.next].at; else spot(p.last, 3, 10, nullptr, &q);
                return place(p, c, q);
            }
            return place(p, c, p.last);
        }
        if (area != nav::kNone && fabsf(s.vz) < 1.5f) p.last = on, p.haveLast = true;
        // What the order wants now
        bool move = false;
        P goal = p.aim;
        uint8_t gait = 1;
        const float d = nav::dist(s.at, p.aim);
        switch (p.order) {
            case STAY: break;
            case GO: move = !p.arrived, gait = d > 15 ? 2 : 1; break;
            case FOLLOW: move = d > cfg.followGap + (p.stands ? 1.2f : 0), gait = p.pace = d > (p.pace == 3 ? 9 : 14) ? 3 : d > (p.pace >= 2 ? 3.5f : 6) ? 2 : 1; break;  // faster and slower at different distances, or it flips every frame
            case ATTACK:
                if (!p.aimAlive) break;
                if (d < cfg.shootFrom && w.clear(s.at + nav::pt(0, 0, 1.5f), p.aim + nav::pt(0, 0, 1.2f))) { p.path.at.clear(), p.stands = true; return say(p, c, FIGHT, p.aim, 1); }
                move = true, gait = 2;
                break;
            case WANDER:
            case FLEE: {
                const bool flee = p.order == FLEE;
                if (flee && d > 60) break;
                gait = flee ? 3 : 1, move = now >= p.restTill;
                if (move && p.path.at.empty() && !p.ask && !spot(s.at, flee ? 15.f : 5.f, flee ? 40.f : 25.f, flee ? &p.aim : nullptr, &goal)) p.restTill = now + 1, move = false;
                break;
            }
        }
        if (!move) { p.stands = true, p.path.at.clear(), p.bestD = 1e9f; if (p.ask) crowd.drop(p.ask), p.ask = 0; return say(p, c, STAND, s.at, 1); }
        p.stands = false;
        // A path
        const bool picks = p.order == WANDER || p.order == FLEE, far_ = !picks && nav::dist(goal, p.asked) > std::max(1.f, d * .15f);
        if (!p.ask && now - p.askedAt > (p.lost ? 2.f : .6f) && (p.path.at.empty() || far_)) request(p, now, area == nav::kNone && p.haveLast ? p.last : s.at, goal);
        if (p.ask) {
            nav::Path q;
            const nav::Crowd::Got g = crowd.poll(p.ask, &q);
            if (g == nav::Crowd::READY && !q.at.empty()) p.path = std::move(q), p.next = 0, p.ask = 0, p.bestD = 1e9f, p.nearerAt = now, p.lost = false;
            else if (g != nav::Crowd::WAITING) p.ask = 0, p.lost = true, p.restTill = now + 1;
        }
        if (p.path.at.empty()) return say(p, c, STAND, s.at, 1);
        // Along it
        nav::Corner k = p.path.at[p.next];
        const float left = nav::flat(k.at - s.at), high = fabsf(k.at.z - s.at.z);
        const bool lastOne = p.next + 1 >= p.path.at.size();
        bool there = left < .3f;
        if (!there && left < .9f && !lastOne && k.kind == nav::WALK && area != nav::kNone) there = nav::straight(*m_, area, s.at, p.path.at[p.next + 1].at, nullptr, 40);  // early only where the short cut is clear
        if (there && high < 1.2f) {
            const uint8_t kind = k.kind;
            p.bestD = 1e9f, p.nearerAt = now, p.stuck = 0;
            if (lastOne) {
                p.path.at.clear(), p.next = 0, p.arrived = true;
                if (p.order == WANDER) p.restTill = now + 1 + float(rnd() % 4000) / 1000;
                return say(p, c, STAND, s.at, 1);
            }
            k = p.path.at[++p.next];
            if (kind == nav::JUMP || kind == nav::LADDER_UP || kind == nav::LADDER_DOWN) {
                p.from = s.at, p.to = k.at, p.glide = now, p.glideLen = kind == nav::JUMP ? .6f : std::max(.5f, nav::dist(s.at, k.at) / 1.6f), p.saidGait = kind;
                return gliding(p, now, s, c);
            }
        }
        // Nearer?
        const float dist = nav::flat(k.at - s.at);
        if (dist < p.bestD - .2f) p.bestD = dist, p.nearerAt = now;
        else if (now - p.nearerAt > 1.5f) {
            p.nearerAt = now, p.bestD = 1e9f, p.said = NOTHING, ++p.repaths;
            if (++p.stuck >= 3) { p.stuck = 0; return place(p, c, k.at); }
            if (p.stuck == 2) avoid(s.at);
            request(p, now, s.at, picks ? p.path.at.back().at : goal);
        }
        say(p, c, WALK_TO, k.at, gait);
    }
    void gliding(Person& p, float now, const Seen&, Cmd& c) {
        const float t = std::min(1.f, (now - p.glide) / p.glideLen);
        P at = p.from + (p.to - p.from) * t;
        if (p.saidGait == nav::JUMP) at.z = p.from.z + (p.to.z - p.from.z) * std::min(1.f, t * 1.6f) + .35f * sinf(t * 3.14159f);  // up first, then over
        else if (p.to.z > p.from.z) { const float up = std::min(1.f, t * 1.15f), over = std::max(0.f, (t - .85f) / .15f); at = nav::pt(p.from.x + (p.to.x - p.from.x) * over, p.from.y + (p.to.y - p.from.y) * over, p.from.z + (p.to.z - p.from.z) * up); }
        else { const float over = std::min(1.f, t / .15f), down = std::max(0.f, (t - .1f) / .9f); at = nav::pt(p.from.x + (p.to.x - p.from.x) * over, p.from.y + (p.to.y - p.from.y) * over, p.from.z + (p.to.z - p.from.z) * down); }
        c.what = GLIDE, c.to = at;
        if (t >= 1) p.glide = -1, p.said = NOTHING, p.last = p.to, p.haveLast = true, p.bestD = 1e9f, p.nearerAt = now, c.what = PLACE, c.to = p.to;
    }
};
}  // namespace navwalk
