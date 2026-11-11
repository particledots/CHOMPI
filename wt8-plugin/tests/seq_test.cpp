// Headless timing tests for StepSequencer (no JUCE, no audio).  Run: ./seq_test
#include "StepSequencer.h"
#include "RingLayout.h"
#include "direction_golden.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <random>
#include <string>
#include <vector>

struct Ev { long long pos; bool on; int note; int vel = 0; };
static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { ++failures; printf("  FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void fill(StepSequencer& s, std::initializer_list<int> notes) // -1 = rest
{
    s.clear();
    for (int n : notes) { if (n < 0) s.addRest(); else s.recordNote(n, 100); }
}

// Runs `total` samples in blocks; host ppq advances with the (fixed) tempo unless `jumps` says otherwise.
static std::vector<Ev> run(StepSequencer& s, SeqSettings st, double bpm, double sr, int block, long long total,
                           bool follow, double startPpq = 0.0, std::vector<std::pair<long long, double>> jumps = {})
{
    std::vector<Ev> evs; static SeqEvent buf[1024];
    double ppq = startPpq; const double pps = bpm / 60.0 / sr;
    st.followHost = follow;
    for (long long t = 0; t < total; t += block)
    {
        const int n = (int) std::min<long long>(block, total - t);
        for (auto& j : jumps) if (j.first == t) ppq = j.second;
        SeqHostInfo h; h.hostPlaying = true; h.havePpq = true; h.ppq = ppq; h.bpm = bpm;
        const int c = s.process(sr, n, h, st, buf, 1024);
        for (int i = 0; i < c; ++i) evs.push_back({t + buf[i].offset, buf[i].on, buf[i].note, buf[i].vel});
        ppq += n * pps;
    }
    return evs;
}
static bool near(long long a, long long b, long long tol = 1) { return std::llabs(a - b) <= tol; }

int main()
{
    const double sr = 48000, bpm = 120; // 1 quarter note = 24000 samples
    SeqSettings st; st.play = true; st.division = 2; st.gate = 0.5f; // 1/16 = 6000 samples

    printf("T1 free-run timing, pattern C E rest G, 1/16, gate 50%%\n");
    {
        StepSequencer s; fill(s, {60, 64, -1, 67});
        auto e = run(s, st, bpm, sr, 512, 48000, false);
        std::vector<Ev> ons, offs; for (auto& x : e) (x.on ? ons : offs).push_back(x);
        const long long expPos[] = {0, 6000, 18000, 24000, 30000, 42000};
        const int expNote[] = {60, 64, 67, 60, 64, 67};
        CHECK(ons.size() == 6, "expected 6 note-ons, got %zu", ons.size());
        for (size_t i = 0; i < ons.size() && i < 6; ++i)
            CHECK(near(ons[i].pos, expPos[i]) && ons[i].note == expNote[i], "on %zu at %lld note %d (want %lld note %d)", i, ons[i].pos, ons[i].note, expPos[i], expNote[i]);
        for (size_t i = 0; i < offs.size() && i < ons.size(); ++i)
            CHECK(near(offs[i].pos, ons[i].pos + 3000), "off %zu at %lld (want %lld)", i, offs[i].pos, ons[i].pos + 3000);
    }

    printf("T2 same events at block sizes 64 / 512 / 997 / 4096\n");
    {
        StepSequencer a, b, c, d; fill(a, {60, 64, -1, 67}); fill(b, {60, 64, -1, 67}); fill(c, {60, 64, -1, 67}); fill(d, {60, 64, -1, 67});
        auto ea = run(a, st, bpm, sr, 64, 96000, false), eb = run(b, st, bpm, sr, 512, 96000, false);
        auto ec = run(c, st, bpm, sr, 997, 96000, false), ed = run(d, st, bpm, sr, 4096, 96000, false);
        CHECK(ea.size() == eb.size() && ea.size() == ec.size() && ea.size() == ed.size(), "event counts differ %zu %zu %zu %zu", ea.size(), eb.size(), ec.size(), ed.size());
        for (size_t i = 0; i < ea.size() && i < eb.size() && i < ec.size() && i < ed.size(); ++i)
            CHECK(near(ea[i].pos, eb[i].pos) && near(ea[i].pos, ec[i].pos) && near(ea[i].pos, ed[i].pos) && ea[i].on == eb[i].on && ea[i].note == ec[i].note,
                  "event %zu differs: %lld %lld %lld %lld", i, ea[i].pos, eb[i].pos, ec[i].pos, ed[i].pos);
    }

    printf("T3 triplet 1/16T = 4000 samples at 120 bpm\n");
    {
        StepSequencer s; fill(s, {60, 62, 64}); SeqSettings t3 = st; t3.division = 6;
        auto e = run(s, t3, bpm, sr, 300, 24000, false);
        long long last = -1; int ons = 0;
        for (auto& x : e) if (x.on) { if (last >= 0) CHECK(near(x.pos - last, 4000), "spacing %lld", x.pos - last); last = x.pos; ++ons; }
        CHECK(ons == 6, "expected 6 ons in 1 beat of triplets, got %d", ons);
    }

    printf("T4 follow Logic: start mid-step at 3.3 quarters, 1/8 steps\n");
    {
        StepSequencer s; fill(s, {60, 62, 64, 65}); SeqSettings t4 = st; t4.division = 1; t4.play = false;
        auto e = run(s, t4, bpm, sr, 512, 24000, true, 3.3);
        CHECK(!e.empty() && e[0].on, "no first note");
        if (!e.empty()) CHECK(near(e[0].pos, 4800) && e[0].note == 65, "first on at %lld note %d (want 4800, note 65 = step 4 of 4)", e[0].pos, e[0].note);
    }

    printf("T5 follow Logic: loop jump back to bar start releases and restarts\n");
    {
        StepSequencer s; fill(s, {60, 62, 64, 65}); SeqSettings t5 = st; t5.division = 1; t5.play = false; t5.gate = 1.f;
        auto e = run(s, t5, bpm, sr, 512, 36000, true, 0.0, {{12288, 0.0}});
        bool found = false;
        for (size_t i = 0; i + 1 < e.size(); ++i)
            if (e[i].pos == 12288 && !e[i].on && e[i + 1].pos == 12288 && e[i + 1].on && e[i + 1].note == 60) found = true;
        CHECK(found, "expected off then on(60) at sample 12288 after the jump");
    }

    printf("T6 gate 100%% is legato: off and next on land on the same sample\n");
    {
        StepSequencer s; fill(s, {60, 62}); SeqSettings t6 = st; t6.gate = 1.f;
        auto e = run(s, t6, bpm, sr, 512, 24000, false);
        for (size_t i = 1; i + 1 < e.size(); ++i)
            if (!e[i].on) CHECK(e[i + 1].on && e[i].pos == e[i + 1].pos, "off at %lld not paired with on", e[i].pos);
    }

    printf("T7 record armed / stopped transport / mute silence the sequence and release a held note\n");
    {
        StepSequencer s; fill(s, {60, 62}); SeqEvent buf[64]; SeqHostInfo h; h.hostPlaying = true; h.havePpq = true; h.bpm = bpm;
        SeqSettings t7 = st; t7.gate = 1.f;
        int c = s.process(sr, 512, h, t7, buf, 64); CHECK(c == 1 && buf[0].on, "should start a note");
        t7.recording = true; c = s.process(sr, 512, h, t7, buf, 64);
        CHECK(c == 1 && !buf[0].on && buf[0].offset == 0, "recording should release the held note");
        t7.recording = false; c = s.process(sr, 512, h, t7, buf, 64); CHECK(c >= 1 && buf[0].on, "should resume from step 1");
        t7.mute = true; c = s.process(sr, 512, h, t7, buf, 64); CHECK(c == 1 && !buf[0].on, "mute should release the note");
        c = s.process(sr, 6000, h, t7, buf, 64); bool anyOn = false; for (int i = 0; i < c; ++i) anyOn |= buf[i].on; CHECK(!anyOn, "muted sequence should make no notes");
        SeqSettings f = st; f.followHost = true; f.mute = false; f.gate = 1.f; h.ppq = 0.0; s.resetTransport();
        c = s.process(sr, 512, h, f, buf, 64); CHECK(c == 1 && buf[0].on, "follow mode starts a note when host plays");
        h.hostPlaying = false; c = s.process(sr, 512, h, f, buf, 64); CHECK(c == 1 && !buf[0].on, "host stop should release the note");
    }

    printf("T8 recording steps, 32 step cap, save/restore, editing\n");
    {
        StepSequencer s; for (int i = 0; i < 40; ++i) s.recordNote(40 + i, 90);
        CHECK(s.length() == 32, "length %d", s.length());
        s.clear(); s.recordNote(60, 100); s.addRest(); s.recordNote(67, 80);
        const std::string text = s.serialize(); CHECK(text == "60:100,r,67:80", "serialized '%s'", text.c_str());
        StepSequencer r; r.deserialize(text); CHECK(r.serialize() == text, "round trip failed");
        r.setNote(2, 70); r.toggleRest(1); r.toggleRest(4); r.deleteLast();
        SeqStep st32[32]; int len, idx; r.snapshot(st32, len, idx);
        CHECK(len == 4 && st32[2].note == 70 && !st32[1].rest, "editing result len %d note %d", len, st32[2].note);
        r.deserialize("garbage,,xyz"); CHECK(r.length() == 3, "tolerant parse, length %d", r.length());
    }

    // ================================ v0.4: loop length, direction, probability, seed ================================
    auto onNotes = [](const std::vector<Ev>& e, size_t maxCount = 100000) {
        std::vector<int> v; for (auto& x : e) if (x.on && v.size() < maxCount) v.push_back(x.note); return v;
    };
    auto sameEvents = [](const std::vector<Ev>& a, const std::vector<Ev>& b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i) if (a[i].pos != b[i].pos || a[i].on != b[i].on || a[i].note != b[i].note) return false;
        return true;
    };
    auto countOn = [](const std::vector<Ev>& e, int note = -1) { int n = 0; for (auto& x : e) if (x.on && (note < 0 || x.note == note)) ++n; return n; };
    const long long step16 = 6000; // one 1/16 step at 120 bpm / 48 kHz

    printf("T9 stepIndexFor: all four directions, loop of 1 and 2, negative step counters\n");
    {
        const int fw[] = {0, 1, 2, 3, 0, 1, 2, 3}, bw[] = {3, 2, 1, 0, 3, 2, 1, 0};
        const int pn[] = {0, 1, 2, 3, 2, 1, 0, 1, 2, 3}, pr[] = {0, 1, 2, 3, 3, 2, 1, 0, 0, 1, 2, 3};
        for (int k = 0; k < 8; ++k) CHECK(StepSequencer::stepIndexFor(k, 4, 0, false, 1) == fw[k] && StepSequencer::stepIndexFor(k, 4, 1, false, 1) == bw[k], "fwd/back k=%d", k);
        for (int k = 0; k < 10; ++k) CHECK(StepSequencer::stepIndexFor(k, 4, 2, false, 1) == pn[k], "pendulum k=%d got %d want %d", k, StepSequencer::stepIndexFor(k, 4, 2, false, 1), pn[k]);
        for (int k = 0; k < 12; ++k) CHECK(StepSequencer::stepIndexFor(k, 4, 2, true, 1) == pr[k], "pendulum+ends k=%d got %d want %d", k, StepSequencer::stepIndexFor(k, 4, 2, true, 1), pr[k]);
        CHECK(StepSequencer::stepIndexFor(-1, 4, 0, false, 1) == 3 && StepSequencer::stepIndexFor(-1, 4, 1, false, 1) == 0, "negative k fwd/back");
        for (long long k = -20; k < 20; ++k)
            for (int d = 0; d < 4; ++d)
            {
                CHECK(StepSequencer::stepIndexFor(k, 1, d, d == 2, 5) == 0, "loop of 1 must always give step 0");
                const int a = StepSequencer::stepIndexFor(k, 2, d, false, 5), b = StepSequencer::stepIndexFor(k, 7, d, true, 5);
                CHECK(a >= 0 && a < 2 && b >= 0 && b < 7, "index out of range (k=%lld dir=%d)", k, d);
            }
    }

    printf("T10 directions through the sequencer, pattern C D E F, 1/16\n");
    {
        const std::vector<int> fwd = {60,62,64,65,60,62,64,65,60,62,64,65}, bwd = {65,64,62,60,65,64,62,60,65,64,62,60},
                               pen = {60,62,64,65,64,62,60,62,64,65,64,62}, penR = {60,62,64,65,65,64,62,60,60,62,64,65};
        const int dirs[4] = {0, 1, 2, 2}; const bool rep[4] = {false, false, false, true}; const std::vector<int>* want[4] = {&fwd, &bwd, &pen, &penR};
        for (int t = 0; t < 4; ++t)
        {
            StepSequencer s; fill(s, {60, 62, 64, 65}); SeqSettings d = st; d.direction = dirs[t]; d.pendRepeat = rep[t];
            const auto got = onNotes(run(s, d, bpm, sr, 512, 12 * step16, false));
            CHECK(got == *want[t], "direction %d repeat=%d played the wrong order (%zu notes)", dirs[t], (int) rep[t], got.size());
        }
    }

    printf("T11 loop length: first N steps only, clamped to the pattern, 0 = all\n");
    {
        StepSequencer s; fill(s, {60, 61, 62, 63, 64, 65, 66, 67}); SeqSettings d = st;
        d.loopLen = 3; auto g = onNotes(run(s, d, bpm, sr, 512, 7 * step16, false));
        CHECK(g == std::vector<int>({60, 61, 62, 60, 61, 62, 60}), "loop 3 forward");
        d.direction = 1; StepSequencer b; fill(b, {60, 61, 62, 63, 64, 65, 66, 67}); g = onNotes(run(b, d, bpm, sr, 512, 4 * step16, false));
        CHECK(g == std::vector<int>({62, 61, 60, 62}), "loop 3 backward");
        StepSequencer c; fill(c, {60, 62, 64, 65}); d = st; d.loopLen = 12; g = onNotes(run(c, d, bpm, sr, 512, 5 * step16, false));
        CHECK(g == std::vector<int>({60, 62, 64, 65, 60}), "loop longer than the pattern uses the whole pattern");
        StepSequencer z; fill(z, {60, 61, 62, 63, 64, 65, 66, 67}); d = st; d.loopLen = 0; g = onNotes(run(z, d, bpm, sr, 512, 9 * step16, false));
        CHECK(g == std::vector<int>({60, 61, 62, 63, 64, 65, 66, 67, 60}), "loop 0 = whole pattern");
        StepSequencer p; fill(p, {60, 61, 62, 63, 64, 65, 66, 67}); d = st; d.loopLen = 4; d.direction = 2; g = onNotes(run(p, d, bpm, sr, 512, 8 * step16, false));
        CHECK(g == std::vector<int>({60, 61, 62, 63, 62, 61, 60, 61}), "pendulum inside a loop of 4");
    }

    printf("T12 probability: global, per step, rests, missed roll acts like a rest\n");
    {
        { StepSequencer s; fill(s, {60, 62, 64, 65}); SeqSettings d = st; d.prob = 0.f; d.seed = 3;
          CHECK(run(s, d, bpm, sr, 512, 64 * step16, false).empty(), "global 0% must make no events at all"); }
        { StepSequencer s; fill(s, {60, 62, 64, 65}); SeqSettings d = st; d.prob = 1.f; d.seed = 3;
          CHECK(countOn(run(s, d, bpm, sr, 512, 64 * step16, false)) == 64, "100% x 100% must play every step"); }
        { StepSequencer s; fill(s, {60, 62, 64, 65}); SeqSettings d = st; d.prob = 0.5f; d.seed = 3;
          const int n = countOn(run(s, d, bpm, sr, 4096, 2000 * step16, false));
          CHECK(n > 900 && n < 1100, "global 50%% over 2000 steps played %d (want about 1000)", n); }
        { StepSequencer s; fill(s, {60, 62, 64, 65}); s.setProb(1, 0); s.setProb(2, 50); SeqSettings d = st; d.seed = 5;
          const auto e = run(s, d, bpm, sr, 512, 800 * step16, false);
          CHECK(countOn(e, 62) == 0, "0%% step must never play");
          CHECK(countOn(e, 60) == 200 && countOn(e, 65) == 200, "100%% steps must always play (%d, %d)", countOn(e, 60), countOn(e, 65));
          const int m = countOn(e, 64); CHECK(m > 70 && m < 130, "50%% step played %d of 200", m); }
        { StepSequencer s; fill(s, {60, 62, 64, 65}); s.setProb(0, 50); SeqSettings d = st; d.prob = 0.5f; d.seed = 5; // 50% x 50% = 25%
          const int n = countOn(run(s, d, bpm, sr, 4096, 4000 * step16, false), 60);
          CHECK(n > 190 && n < 310, "step 50%% x global 50%% played %d of 1000 (want about 250)", n); }
        { StepSequencer s; fill(s, {60, 62}); s.setProb(1, 0); SeqSettings d = st; d.gate = 1.f; // missed step: previous note still ends on time
          const auto e = run(s, d, bpm, sr, 512, 6 * step16, false);
          bool ok = !e.empty(); int ons = 0;
          for (size_t i = 0; i < e.size(); ++i) { if (e[i].on) { ++ons; ok = ok && e[i].note == 60; } else ok = ok && i > 0 && e[i - 1].on && near(e[i].pos, e[i - 1].pos + step16); }
          CHECK(ok && ons == 3, "missed step should just end the previous note (ons=%d)", ons); }
        { StepSequencer s; fill(s, {60, -1, 62}); SeqSettings d = st; d.seed = 2;
          CHECK(countOn(run(s, d, bpm, sr, 512, 30 * step16, false)) == 20, "rests stay rests"); }
    }

    printf("T13 seed: fixed = repeatable at any block size, off = new choices each start\n");
    {
        SeqSettings d = st; d.prob = 0.5f; d.direction = 3; d.seed = 11; d.gate = 0.5f;
        auto mk = [&](StepSequencer& q) { fill(q, {60, 62, 64, 65, 67, 69}); q.setProb(1, 60); };
        StepSequencer a, b, c; mk(a); mk(b); mk(c);
        const auto ea = run(a, d, bpm, sr, 64, 400 * step16, false), eb = run(b, d, bpm, sr, 997, 400 * step16, false), ec = run(c, d, bpm, sr, 4096, 400 * step16, false);
        CHECK(!ea.empty() && sameEvents(ea, eb) && sameEvents(ea, ec), "fixed seed gave different events at different block sizes (%zu %zu %zu)", ea.size(), eb.size(), ec.size());
        StepSequencer o; mk(o); SeqSettings d2 = d; d2.seed = 12;
        CHECK(!sameEvents(ea, run(o, d2, bpm, sr, 512, 400 * step16, false)), "seed 11 and seed 12 should differ");
        StepSequencer p, q; mk(p); mk(q); SeqSettings d0 = d; d0.seed = 0;
        const auto e1 = run(p, d0, bpm, sr, 512, 400 * step16, false);
        CHECK(!sameEvents(e1, run(q, d0, bpm, sr, 512, 400 * step16, false)), "seed off: two fresh sequencers should differ");
        p.resetTransport();
        CHECK(!sameEvents(e1, run(p, d0, bpm, sr, 512, 400 * step16, false)), "seed off: stopping and starting again should re-roll");
        // Logic sync: a cycle jump re-rolls with seed off, repeats exactly with a fixed seed. 8 quarters = 32 steps, jump back at t = 192000
        const long long pass = 192000;
        for (int fixedSeed = 0; fixedSeed < 2; ++fixedSeed)
        {
            StepSequencer l; fill(l, {60, 62, 64, 65}); SeqSettings f = st; f.prob = 0.5f; f.seed = fixedSeed ? 4 : 0;
            const auto e = run(l, f, bpm, sr, 512, 2 * pass, true, 0.0, {{pass, 0.0}});
            std::vector<Ev> p1, p2; for (auto& x : e) (x.pos < pass ? p1 : p2).push_back({x.pos < pass ? x.pos : x.pos - pass, x.on, x.note});
            const bool same = p1.size() == p2.size() && sameEvents(p1, p2);
            CHECK(fixedSeed ? same : !same, "Logic cycle pass with seed %s: passes %s", fixedSeed ? "fixed" : "off", same ? "identical" : "differ");
        }
    }

    printf("T14 Logic sync is bar-locked: a pendulum / random / probability pattern depends only on the host position\n");
    {
        SeqSettings d = st; d.followHost = true; d.play = false; d.direction = 2; d.pendRepeat = true; d.prob = 0.6f; d.seed = 9; d.loopLen = 5;
        StepSequencer a, b; fill(a, {60, 62, 64, 65, 67, 69, 71}); fill(b, {60, 62, 64, 65, 67, 69, 71});
        const auto full = run(a, d, bpm, sr, 512, 16 * 24000, true, 0.0);
        const auto late = run(b, d, bpm, sr, 700, 12 * 24000, true, 4.0); // starts 4 quarters (96000 samples) in
        std::vector<Ev> ref; for (auto& x : full) if (x.pos >= 96000) ref.push_back({x.pos - 96000, x.on, x.note});
        CHECK(!ref.empty() && sameEvents(ref, late), "starting at bar 2 should reproduce the same events (%zu vs %zu)", ref.size(), late.size());
        d.direction = 3; StepSequencer c, e2; fill(c, {60, 62, 64, 65, 67, 69, 71}); fill(e2, {60, 62, 64, 65, 67, 69, 71});
        const auto fullR = run(c, d, bpm, sr, 512, 16 * 24000, true, 0.0), lateR = run(e2, d, bpm, sr, 333, 12 * 24000, true, 4.0);
        std::vector<Ev> refR; for (auto& x : fullR) if (x.pos >= 96000) refR.push_back({x.pos - 96000, x.on, x.note});
        CHECK(!refR.empty() && sameEvents(refR, lateR), "random direction must also depend only on the host position");
    }

    printf("T15 per-step probability: save format, old (v0.3) patterns, clamping, editing\n");
    {
        StepSequencer s; s.recordNote(60, 100); s.setProb(0, 75); s.addRest(); s.recordNote(67, 80); s.setProb(2, 0);
        CHECK(s.serialize() == "60:100:75,r,67:80:0", "serialized '%s'", s.serialize().c_str());
        StepSequencer r; r.deserialize("60:100:75,r:50,67:80"); CHECK(r.serialize() == "60:100:75,r:50,67:80", "round trip '%s'", r.serialize().c_str());
        r.setProb(1, 20); CHECK(r.serialize() == "60:100:75,r:50,67:80", "setProb on a rest must be ignored, got '%s'", r.serialize().c_str());
        StepSequencer old; old.deserialize("60:100,r,67:80,64");
        SeqStep stp[32]; int len, idx; old.snapshot(stp, len, idx);
        CHECK(len == 4 && stp[0].prob == 100 && stp[1].prob == 100 && stp[2].prob == 100 && stp[3].prob == 100, "v0.3 pattern should load at 100%%");
        CHECK(old.serialize() == "60:100,r,67:80,64:100", "v0.3 pattern re-saves unchanged apart from filling in a velocity, got '%s'", old.serialize().c_str());
        StepSequencer cl; cl.deserialize("60:100:250,61:100:-5"); cl.snapshot(stp, len, idx);
        CHECK(stp[0].prob == 100 && stp[1].prob == 0, "probabilities clamp to 0..100 (%d, %d)", stp[0].prob, stp[1].prob);
        StepSequencer t; t.recordNote(60, 100); t.setProb(0, 40); t.toggleRest(0); t.toggleRest(0); t.snapshot(stp, len, idx);
        CHECK(!stp[0].rest && stp[0].prob == 40, "toggling rest and back keeps the probability");
        t.setProb(0, 500); t.snapshot(stp, len, idx); CHECK(stp[0].prob == 100, "setProb clamps high");
        t.setProb(0, -9); t.snapshot(stp, len, idx); CHECK(stp[0].prob == 0, "setProb clamps low");
        t.setProb(5, 10); t.deleteLast(); t.recordNote(61, 90); t.snapshot(stp, len, idx); CHECK(stp[0].prob == 100, "a fresh step starts at 100%%");
    }

    // ================================ v0.5: scale quantizing and transpose ================================
    const int kC = 0, kD = 2, kCMaj = 0, kCMajPent = 16, kChromatic = 27, kAeolian = 5;

    printf("T16 scale table and helpers: 28 scales, snapping (ties go down), editing steps, transpose then quantize\n");
    {
        CHECK(StepSequencer::kNumScales == 28, "28 scales");
        CHECK(std::string(StepSequencer::scaleName(0)) == "Major (Ionian)" && std::string(StepSequencer::scaleName(5)) == "Aeolian (Natural Minor)"
              && std::string(StepSequencer::scaleName(12)) == "Double Harmonic (Byzantine)" && std::string(StepSequencer::scaleName(27)) == "Chromatic", "scale names");
        // C major
        for (int n : {60, 62, 64, 65, 67, 69, 71, 72}) CHECK(StepSequencer::inScale(n, kC, kCMaj), "%d is in C major", n);
        for (int n : {61, 63, 66, 68, 70}) CHECK(!StepSequencer::inScale(n, kC, kCMaj), "%d is not in C major", n);
        // snapping: between two tones goes DOWN, otherwise to the nearest
        const struct { int in, out; } cmaj[] = {{60, 60}, {61, 60}, {63, 62}, {66, 65}, {68, 67}, {70, 69}};
        for (auto& c : cmaj) CHECK(StepSequencer::quantizeNote(c.in, kC, kCMaj) == c.out, "C major: %d -> %d (got %d)", c.in, c.out, StepSequencer::quantizeNote(c.in, kC, kCMaj));
        CHECK(StepSequencer::quantizeNote(65, kC, kCMajPent) == 64 && StepSequencer::quantizeNote(66, kC, kCMajPent) == 67, "C major pentatonic: 65 -> 64, 66 -> 67 (nearest, not always down)");
        CHECK(StepSequencer::quantizeNote(60, kD, kCMaj) == 59 && StepSequencer::quantizeNote(61, kD, kCMaj) == 61, "D major: 60 -> 59 (tie goes down), 61 is already in the scale");
        CHECK(StepSequencer::quantizeNote(0, 1, kCMajPent) == 1 && StepSequencer::quantizeNote(127, kC, kCMaj) == 127 && StepSequencer::quantizeNote(126, kC, kCMaj) == 125, "keyboard ends");
        CHECK(StepSequencer::quantizeNote(61, kC, -1) == 61 && StepSequencer::quantizeNote(61, kC, kChromatic) == 61, "scale off and Chromatic leave notes alone");
        CHECK(StepSequencer::quantizeNote(200, kC, -1) == 127 && StepSequencer::quantizeNote(-5, kC, -1) == 0, "out-of-range notes are clamped");
        // exhaustive: every scale x root x note must land on a scale tone that no other tone beats (ties down)
        int bad = 0;
        for (int sc = 0; sc < StepSequencer::kNumScales; ++sc)
            for (int rt = 0; rt < 12; ++rt)
                for (int n = 0; n < 128; ++n)
                {
                    int best = -1, bestDist = 1000;
                    for (int m = 0; m < 128; ++m)
                        if (StepSequencer::inScale(m, rt, sc) && (std::abs(m - n) < bestDist)) { bestDist = std::abs(m - n); best = m; } // first hit wins = lowest on a tie
                    if (StepSequencer::quantizeNote(n, rt, sc) != best) ++bad;
                }
        CHECK(bad == 0, "exhaustive snap check failed %d times", bad);
        // editing steps
        CHECK(StepSequencer::scaleStep(60, 1, kC, kCMaj) == 62 && StepSequencer::scaleStep(60, -1, kC, kCMaj) == 59, "scale step from 60");
        CHECK(StepSequencer::scaleStep(61, 1, kC, kCMaj) == 62 && StepSequencer::scaleStep(61, -1, kC, kCMaj) == 60, "scale step from a note outside the scale");
        CHECK(StepSequencer::scaleStep(127, 1, kC, kCMaj) == 127 && StepSequencer::scaleStep(0, -1, kC, kCMaj) == 0, "scale step stays put at the ends");
        CHECK(StepSequencer::scaleStep(60, 1, kC, -1) == 61 && StepSequencer::scaleStep(60, -1, kC, -1) == 59 && StepSequencer::scaleStep(127, 1, kC, -1) == 127, "scale off = semitone steps");
        // playedNote: transpose first, then snap
        CHECK(StepSequencer::playedNote(60, 0, kC, kCMaj) == 60 && StepSequencer::playedNote(60, 2, kC, kCMaj) == 62 && StepSequencer::playedNote(60, 1, kC, kCMaj) == 60, "playedNote in C major");
        CHECK(StepSequencer::playedNote(60, 7, kC, -1) == 67 && StepSequencer::playedNote(60, -12, kC, -1) == 48, "transpose without a scale is a plain shift");
        CHECK(StepSequencer::playedNote(120, 20, kC, -1) == 127 && StepSequencer::playedNote(5, -20, kC, -1) == 0, "transposed notes are kept inside 0..127");
        CHECK(StepSequencer::playedNote(57, 0, 9, kAeolian) == 57 && StepSequencer::playedNote(58, 0, 9, kAeolian) == 57, "A natural minor");
    }

    printf("T17 the sequencer plays transposed / quantized notes and leaves the stored pattern alone\n");
    {
        StepSequencer s; fill(s, {60, 62, 64, 65}); const std::string before = s.serialize();
        SeqSettings d = st; d.gate = 0.5f;
        auto play = [&](int scale, int root, int transpose) {
            StepSequencer q; fill(q, {60, 62, 64, 65}); SeqSettings x = d; x.scale = scale; x.root = root; x.transpose = transpose;
            return run(q, x, bpm, sr, 512, 4 * step16, false);
        };
        CHECK(onNotes(play(-1, 0, 0)) == std::vector<int>({60, 62, 64, 65}), "defaults play the pattern as recorded");
        CHECK(onNotes(play(kCMaj, kC, 0)) == std::vector<int>({60, 62, 64, 65}), "a pattern already in the scale is untouched");
        CHECK(onNotes(play(-1, 0, 3)) == std::vector<int>({63, 65, 67, 68}), "transpose +3, no scale");
        CHECK(onNotes(play(kCMaj, kC, 1)) == std::vector<int>({60, 62, 65, 65}), "transpose +1 then C major: 61->60, 63->62, 65, 66->65");
        CHECK(onNotes(play(kCMaj, kC, 2)) == std::vector<int>({62, 64, 65, 67}), "transpose +2 then C major: 62, 64, 66->65, 67");
        CHECK(onNotes(play(kCMaj, kC, -12)) == std::vector<int>({48, 50, 52, 53}), "transpose -12 (an octave down)");
        CHECK(onNotes(play(kCMajPent, kC, 0)) == std::vector<int>({60, 62, 64, 64}), "C major pentatonic: F (65) snaps down to E (64)");
        // every note-off carries the note that actually sounded
        const auto e = play(kCMaj, kC, 1); bool offsMatch = true; int last = -1;
        for (auto& x : e) { if (x.on) last = x.note; else offsMatch = offsMatch && x.note == last; }
        CHECK(offsMatch && !e.empty(), "note-offs use the transposed/quantized note");
        // nothing above touched the stored pattern
        CHECK(s.serialize() == before, "stored pattern unchanged");
        // same events at any block size, and relative to the host position in Logic sync
        SeqSettings x = d; x.scale = kAeolian; x.root = 9; x.transpose = 5; x.direction = 2;
        StepSequencer a, b, c; fill(a, {57, 60, 62, 64, 67}); fill(b, {57, 60, 62, 64, 67}); fill(c, {57, 60, 62, 64, 67});
        const auto ea = run(a, x, bpm, sr, 64, 30 * step16, false), eb = run(b, x, bpm, sr, 997, 30 * step16, false);
        CHECK(!ea.empty() && sameEvents(ea, eb), "block-size independence with scale + transpose");
        x.followHost = true; x.play = false;
        const auto fullL = run(a, x, bpm, sr, 512, 8 * 24000, true, 0.0), lateL = run(c, x, bpm, sr, 333, 4 * 24000, true, 4.0);
        std::vector<Ev> refL; for (auto& y : fullL) if (y.pos >= 96000) refL.push_back({y.pos - 96000, y.on, y.note});
        CHECK(!refL.empty() && sameEvents(refL, lateL), "Logic sync still depends only on the host position with scale + transpose");
    }

    printf("T18 changing transpose / scale while a note sounds: the note that is held is the one that gets released\n");
    {
        StepSequencer s; fill(s, {60, 62}); SeqEvent buf[64]; SeqHostInfo h; h.hostPlaying = true; h.havePpq = true; h.bpm = bpm;
        SeqSettings d = st; d.gate = 1.f; // legato: a note ends exactly when the next starts
        int c = s.process(sr, 3000, h, d, buf, 64);
        CHECK(c == 1 && buf[0].on && buf[0].note == 60, "step 1 sounds 60");
        d.transpose = 5; d.scale = kCMaj; // changed mid-note: nothing happens until the next step
        c = s.process(sr, 3000, h, d, buf, 64);
        CHECK(c == 0, "no event until the next step boundary (got %d)", c);
        c = s.process(sr, 3000, h, d, buf, 64);
        CHECK(c == 2 && !buf[0].on && buf[0].note == 60 && buf[1].on && buf[1].note == 67, "off for the note that was sounding (60), then on 62+5=67");
        d.transpose = 0; d.scale = -1; s.resetTransport();
        c = s.process(sr, 3000, h, d, buf, 64); CHECK(c >= 1 && buf[c - 1].on && buf[c - 1].note == 60, "back to the stored pattern after resetting");
    }

    printf("T19 isRunning(): follows PLAY / host transport, empty pattern and record\n");
    {
        StepSequencer s; SeqEvent buf[64]; SeqHostInfo h; h.hostPlaying = true; h.havePpq = true; h.bpm = bpm; SeqSettings d = st;
        CHECK(!s.isRunning(), "idle at the start");
        s.process(sr, 512, h, d, buf, 64); CHECK(!s.isRunning(), "an empty pattern never runs");
        fill(s, {60, 62});
        s.process(sr, 512, h, d, buf, 64); CHECK(s.isRunning(), "PLAY with a pattern runs");
        SeqSettings m = d; m.mute = true; s.process(sr, 512, h, m, buf, 64); CHECK(s.isRunning(), "mute keeps it running (it only silences the notes)");
        SeqSettings r = d; r.recording = true; s.process(sr, 512, h, r, buf, 64); CHECK(!s.isRunning(), "record armed: not running");
        s.process(sr, 512, h, d, buf, 64); CHECK(s.isRunning(), "running again");
        SeqSettings stop = d; stop.play = false; s.process(sr, 512, h, stop, buf, 64); CHECK(!s.isRunning(), "PLAY off: not running");
        SeqSettings f = d; f.followHost = true; f.play = false; h.hostPlaying = false; s.process(sr, 512, h, f, buf, 64); CHECK(!s.isRunning(), "Logic sync, host stopped");
        h.hostPlaying = true; s.process(sr, 512, h, f, buf, 64); CHECK(s.isRunning(), "Logic sync, host playing");
    }


    // ================================ v0.6: per-step expression, swing ================================
    auto sameNear = [](const std::vector<Ev>& a, const std::vector<Ev>& b, long long tol = 1) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i)
            if (std::llabs(a[i].pos - b[i].pos) > tol || a[i].on != b[i].on || a[i].note != b[i].note || a[i].vel != b[i].vel) return false;
        return true;
    };
    auto posOf = [](const std::vector<Ev>& e, bool on) { std::vector<long long> v; for (auto& x : e) if (x.on == on) v.push_back(x.pos); return v; };
    auto nearVec = [](const std::vector<long long>& got, const std::vector<long long>& want, long long tol = 1) {
        if (got.size() != want.size()) return false;
        for (size_t i = 0; i < got.size(); ++i) if (std::llabs(got[i] - want[i]) > tol) return false;
        return true;
    };
    auto velsOf = [](const std::vector<Ev>& e) { std::vector<int> v; for (auto& x : e) if (x.on) v.push_back(x.vel); return v; };
    auto offsMatchOns = [](const std::vector<Ev>& e) { bool ok = !e.empty(); int last = -1; for (auto& x : e) { if (x.on) last = x.note; else ok = ok && x.note == last; } return ok; };

    printf("T20 v0.6 per-step values: save format, rests keep them, old patterns, clamping, editing, condition list\n");
    {
        StepSequencer s; s.recordNote(60, 100);
        CHECK(s.serialize() == "60:100", "untouched step saves as before ('%s')", s.serialize().c_str());
        s.setRatchet(0, 3); s.setStepGate(0, 50); s.toggleAccent(0); s.setOctChance(0, 30); s.setCondition(0, 2, 3);
        CHECK(s.serialize() == "60:100:x3:g50:a:o30:c2/3", "serialized '%s'", s.serialize().c_str());
        s.setProb(0, 75);
        CHECK(s.serialize() == "60:100:75:x3:g50:a:o30:c2/3", "with probability '%s'", s.serialize().c_str());
        StepSequencer r; r.deserialize(s.serialize()); CHECK(r.serialize() == s.serialize(), "round trip '%s'", r.serialize().c_str());
        SeqStep stp[32]; int len, idx; r.snapshot(stp, len, idx);
        CHECK(len == 1 && stp[0].note == 60 && stp[0].vel == 100 && stp[0].prob == 75 && stp[0].ratchet == 3 && stp[0].gate == 50 && stp[0].accent
              && stp[0].octChance == 30 && stp[0].condA == 2 && stp[0].condB == 3, "all fields restored");
        s.toggleRest(0);
        CHECK(s.serialize() == "r:75:x3:g50:a:o30:c2/3", "a rest keeps its values ('%s')", s.serialize().c_str());
        StepSequencer r2; r2.deserialize(s.serialize()); CHECK(r2.serialize() == s.serialize(), "rest with values round trip");
        s.toggleRest(0); CHECK(s.serialize() == "60:100:75:x3:g50:a:o30:c2/3", "note -> rest -> note keeps the values");
        StepSequencer q; q.recordNote(60, 100); q.addRest(); q.recordNote(64, 100);
        q.setRatchet(1, 4); q.setStepGate(1, 50); q.toggleAccent(1); q.setOctChance(1, 50); q.setCondition(1, 2, 4); // on a rest
        q.setRatchet(7, 4); q.setStepGate(-1, 50); q.toggleAccent(99); q.setOctChance(40, 50); q.setCondition(-3, 2, 4); // out of range
        CHECK(q.serialize() == "60:100,r,64:100", "setters ignore rests and out-of-range steps ('%s')", q.serialize().c_str());
        StepSequencer c;
        c.deserialize("60:100:x99,61:100:g2,62:100:g0,63:100:o250,64:100:c9/3,65:100:c2/20,66:100:c0/0,67:100:z7:x2,68:100:x");
        CHECK(c.serialize() == "60:100:x8,61:100:g5,62:100,63:100:o100,64:100:c3/3,65:100:c2/8,66:100,67:100:x2,68:100", "clamping on load: '%s'", c.serialize().c_str());
        StepSequencer v; v.deserialize("60:100:75,r:50,67:80,64"); // patterns from v0.3 / v0.4 / v0.5 have none of the new fields
        v.snapshot(stp, len, idx);
        bool plain = len == 4; for (int i = 0; i < 4; ++i) plain = plain && stp[i].ratchet == 1 && stp[i].gate == 0 && !stp[i].accent && stp[i].octChance == 0 && stp[i].condA == 1 && stp[i].condB == 1;
        CHECK(plain && v.serialize() == "60:100:75,r:50,67:80,64:100", "old patterns load with neutral v0.6 values ('%s')", v.serialize().c_str());
        StepSequencer t; t.recordNote(60, 100); t.setRatchet(0, 5); t.setStepGate(0, 2); t.deleteLast(); t.recordNote(61, 90); t.snapshot(stp, len, idx);
        CHECK(stp[0].ratchet == 1 && stp[0].gate == 0, "a fresh step starts neutral");
        t.setRatchet(0, 99); t.snapshot(stp, len, idx); CHECK(stp[0].ratchet == 8, "setRatchet clamps high");
        t.setRatchet(0, -2); t.snapshot(stp, len, idx); CHECK(stp[0].ratchet == 1, "setRatchet clamps low");
        t.setStepGate(0, 3); t.snapshot(stp, len, idx); CHECK(stp[0].gate == 5, "a step gate below 5 becomes 5");
        t.setStepGate(0, 0); t.snapshot(stp, len, idx); CHECK(stp[0].gate == 0, "0 = follow the GATE knob");

        const int expA[] = {1, 1, 2, 1, 2, 3, 1, 2, 3, 4}, expB[] = {1, 2, 2, 3, 3, 3, 4, 4, 4, 4};
        for (int i = 0; i < 10; ++i) { int a, b; StepSequencer::conditionFromIndex(i, a, b); CHECK(a == expA[i] && b == expB[i], "condition %d is %d:%d, got %d:%d", i, expA[i], expB[i], a, b); }
        { int a, b; StepSequencer::conditionFromIndex(35, a, b); CHECK(a == 8 && b == 8, "last condition 8:8");
          StepSequencer::conditionFromIndex(28, a, b); CHECK(a == 1 && b == 8, "condition 28 is 1:8");
          StepSequencer::conditionFromIndex(-4, a, b); CHECK(a == 1 && b == 1, "below the list = always");
          StepSequencer::conditionFromIndex(99, a, b); CHECK(a == 8 && b == 8, "above the list = last"); }
        for (int i = 0; i < StepSequencer::kNumConditions; ++i)
        { int a, b; StepSequencer::conditionFromIndex(i, a, b); CHECK(a >= 1 && a <= b && b <= 8 && StepSequencer::conditionToIndex(a, b) == i, "condition index %d round trip", i); }
        CHECK(StepSequencer::kNumConditions == 36 && StepSequencer::conditionToIndex(5, 3) == StepSequencer::conditionToIndex(3, 3) && StepSequencer::conditionToIndex(1, 1) == 0, "index helpers clamp");
        CHECK(StepSequencer::passIndex(-1, 4, 0, false) == -1 && StepSequencer::passIndex(-4, 4, 0, false) == -1 && StepSequencer::passIndex(-5, 4, 0, false) == -2
              && StepSequencer::passIndex(0, 4, 0, false) == 0 && StepSequencer::passIndex(3, 4, 1, false) == 0 && StepSequencer::passIndex(4, 4, 3, false) == 1, "pass index (forward/backward/random, negative counters)");
        CHECK(StepSequencer::passIndex(5, 4, 2, false) == 0 && StepSequencer::passIndex(6, 4, 2, false) == 1 && StepSequencer::passIndex(7, 4, 2, true) == 0
              && StepSequencer::passIndex(8, 4, 2, true) == 1 && StepSequencer::passIndex(5, 1, 2, false) == 5 && StepSequencer::passIndex(3, 2, 2, false) == 1, "pass index (pendulum periods 2N-2 and 2N)");
        CHECK(StepSequencer::conditionPasses(1, 3, 0) && StepSequencer::conditionPasses(1, 3, 3) && StepSequencer::conditionPasses(2, 3, 1) && StepSequencer::conditionPasses(3, 3, 2)
              && !StepSequencer::conditionPasses(1, 3, 1) && !StepSequencer::conditionPasses(2, 3, 0) && StepSequencer::conditionPasses(1, 1, 7) && StepSequencer::conditionPasses(1, 3, -3)
              && StepSequencer::conditionPasses(2, 3, -2), "condition logic");
        CHECK(StepSequencer::octaveShift(0, 0.9) == 12 && StepSequencer::octaveShift(1, 0.1) == -12 && StepSequencer::octaveShift(2, 0.2) == 12 && StepSequencer::octaveShift(2, 0.7) == -12
              && StepSequencer::octaveShift(3, 0.5) == 24 && StepSequencer::octaveShift(4, 0.5) == -24 && StepSequencer::octaveShift(5, 0.1) == 24 && StepSequencer::octaveShift(5, 0.9) == -24
              && std::string(StepSequencer::octModeName(0)) == "Up 1 octave" && std::string(StepSequencer::octModeName(5)) == "Up or down 2 octaves", "octave shift modes");
    }

    printf("T21 ratchets: repeat spacing and gates, block-size independence, cancelled by mute / record / stop, with swing\n");
    {
        SeqSettings d = st; // 1/16 = 6000 samples, gate 50 %
        { StepSequencer a; fill(a, {60}); a.setRatchet(0, 3);
          const auto e = run(a, d, bpm, sr, 512, 2 * step16, false);
          CHECK(nearVec(posOf(e, true), {0, 2000, 4000, 6000, 8000, 10000}), "ratchet 3: note-ons every 2000 samples");
          CHECK(nearVec(posOf(e, false), {1000, 3000, 5000, 7000, 9000, 11000}), "ratchet 3: each repeat is gated to 50 %% of its own length");
          CHECK(offsMatchOns(e), "note-offs carry the note that sounded"); }
        { StepSequencer a; fill(a, {60}); a.setRatchet(0, 8);
          const auto e = run(a, d, bpm, sr, 512, step16, false);
          CHECK(countOn(e) == 8 && nearVec(posOf(e, true), {0, 750, 1500, 2250, 3000, 3750, 4500, 5250}), "ratchet 8: eight repeats 750 samples apart"); }
        { SeqSettings leg = d; leg.gate = 1.f; StepSequencer a; fill(a, {60}); a.setRatchet(0, 3);
          const auto e = run(a, leg, bpm, sr, 512, 2 * step16, false);
          CHECK(nearVec(posOf(e, true), {0, 2000, 4000, 6000, 8000, 10000}) && nearVec(posOf(e, false), {2000, 4000, 6000, 8000, 10000}), "legato ratchet: each repeat ends exactly where the next begins");
          bool paired = true; for (size_t i = 0; i + 1 < e.size(); ++i) if (!e[i].on) paired = paired && e[i + 1].on && e[i].pos == e[i + 1].pos;
          CHECK(paired, "legato ratchet: off and next on on the same sample"); }
        { // a mixed pattern gives the same events at any block size, including blocks that cut a ratchet in half
          auto mk = [&](StepSequencer& q) { fill(q, {60, 62, -1, 65, 67, 69}); q.setRatchet(0, 3); q.setRatchet(1, 2); q.setRatchet(3, 4); q.setRatchet(5, 8); q.setStepGate(3, 90); };
          StepSequencer r0; mk(r0); const auto ref = run(r0, d, bpm, sr, 512, 24 * step16, false);
          for (int bs : {64, 997, 1500, 4096, 24000})
          { StepSequencer q; mk(q); const auto e = run(q, d, bpm, sr, bs, 24 * step16, false); CHECK(!ref.empty() && sameNear(ref, e), "ratchets at block size %d differ (%zu vs %zu events)", bs, ref.size(), e.size()); } }
        { StepSequencer a; fill(a, {60}); a.setRatchet(0, 4); a.setProb(0, 0);
          CHECK(run(a, d, bpm, sr, 512, 8 * step16, false).empty(), "a step that misses its roll makes no repeats either"); }
        { StepSequencer q; fill(q, {60}); q.setRatchet(0, 4); SeqEvent buf[64]; SeqHostInfo h; h.hostPlaying = true; h.havePpq = true; h.bpm = bpm;
          SeqSettings m = d; int c = q.process(sr, 2000, h, m, buf, 64); // on@0 off@750 on@1500
          CHECK(c == 3 && buf[0].on && !buf[1].on && buf[2].on && buf[2].offset == 1500, "start of a ratcheted step (%d events)", c);
          m.mute = true; c = q.process(sr, 6000, h, m, buf, 64);
          CHECK(c == 1 && !buf[0].on && buf[0].offset == 0, "MUTE releases the sounding repeat and cancels the rest of the ratchet (%d events)", c);
          StepSequencer q2; fill(q2, {60}); q2.setRatchet(0, 4); c = q2.process(sr, 2000, h, d, buf, 64); SeqSettings rc = d; rc.recording = true;
          c = q2.process(sr, 6000, h, rc, buf, 64); CHECK(c == 1 && !buf[0].on, "record armed cancels the ratchet (%d events)", c);
          StepSequencer q3; fill(q3, {60}); q3.setRatchet(0, 4); c = q3.process(sr, 2000, h, d, buf, 64); SeqSettings sp = d; sp.play = false;
          c = q3.process(sr, 6000, h, sp, buf, 64); CHECK(c == 1 && !buf[0].on, "stopping cancels the ratchet (%d events)", c);
          StepSequencer q4; fill(q4, {60}); q4.setRatchet(0, 4); c = q4.process(sr, 2000, h, d, buf, 64); q4.resetTransport();
          c = q4.process(sr, 1000, h, d, buf, 64); int ons = 0; for (int i = 0; i < c; ++i) ons += buf[i].on; CHECK(ons == 1 && buf[0].offset == 0, "after a transport reset the pattern starts again at step 1 (%d ons)", ons); }
        { // with swing: a step lasts until the next one starts, and its repeats are spread over that time
          SeqSettings w = d; w.swing = 50.f + 50.f / 3.f; StepSequencer a; fill(a, {60, 62}); a.setRatchet(0, 2);
          const auto e = run(a, w, bpm, sr, 512, 16000, false);
          CHECK(nearVec(posOf(e, true), {0, 4000, 8000, 12000}) && nearVec(posOf(e, false), {2000, 6000, 10000, 14000}), "ratchet inside a swung step (step 1 starts at 8000)");
          CHECK(onNotes(e) == std::vector<int>({60, 60, 62, 60}), "ratchet repeats keep the step's note"); }
    }

    printf("T22 swing: odd steps start late (50 %% straight, 66.7 %% triplet, 75 %% dotted), every step plays once, block-size independent, bar-locked\n");
    {
        auto pat = [&](StepSequencer& q) { fill(q, {60, 62, 64, 65}); };
        SeqSettings d = st;
        { StepSequencer a, b; pat(a); pat(b); SeqSettings w = d; w.swing = 50.f;
          CHECK(sameEvents(run(a, d, bpm, sr, 512, 16 * step16, false), run(b, w, bpm, sr, 512, 16 * step16, false)), "swing 50 %% = no swing"); }
        { StepSequencer a; pat(a); SeqSettings w = d; w.swing = 50.f + 50.f / 3.f;
          const auto e = run(a, w, bpm, sr, 512, 8 * step16, false);
          CHECK(nearVec(posOf(e, true), {0, 8000, 12000, 20000, 24000, 32000, 36000, 44000}), "66.7 %%: odd steps 2000 samples late");
          CHECK(nearVec(posOf(e, false), {4000, 10000, 16000, 22000, 28000, 34000, 40000, 46000}), "gate 50 %% of each step's real length (8000 for even steps, 4000 for odd)");
          CHECK(onNotes(e) == std::vector<int>({60, 62, 64, 65, 60, 62, 64, 65}), "swing keeps the order"); }
        { StepSequencer a; pat(a); SeqSettings w = d; w.swing = 75.f;
          CHECK(nearVec(posOf(run(a, w, bpm, sr, 512, 4 * step16, false), true), {0, 9000, 12000, 21000}), "75 %%: odd steps 3000 samples (half a step) late"); }
        { StepSequencer a; pat(a); SeqSettings w = d; w.swing = 99.f; // out of range is limited to 75
          CHECK(nearVec(posOf(run(a, w, bpm, sr, 512, 2 * step16, false), true), {0, 9000}), "swing above 75 %% is limited to 75 %%"); }
        { StepSequencer a; pat(a); SeqSettings w = d; w.swing = 66.f; w.gate = 1.f; // legato: each note runs into the next
          const auto e = run(a, w, bpm, sr, 512, 8 * step16, false); bool paired = true;
          for (size_t i = 0; i + 1 < e.size(); ++i) if (!e[i].on) paired = paired && e[i + 1].on && e[i].pos == e[i + 1].pos;
          CHECK(paired && countOn(e) == 8, "legato with swing: still off-then-on on the same sample"); }
        { SeqSettings w = d; w.swing = 62.f; w.division = 6; // triplet steps too
          StepSequencer r0; pat(r0); const auto ref = run(r0, w, bpm, sr, 512, 96000, false);
          CHECK(countOn(ref) == 24, "1/16T at 120 bpm: 24 steps in 96000 samples, each exactly once (%d)", countOn(ref));
          for (int bs : {64, 333, 997, 4096}) { StepSequencer q; pat(q); const auto e = run(q, w, bpm, sr, bs, 96000, false); CHECK(sameNear(ref, e), "swing at block size %d differs", bs); } }
        { // every step plays exactly once even when a delayed step lands in a later block than its nominal time
          SeqSettings w = d; w.swing = 75.f; StepSequencer q; fill(q, {60}); const auto e = run(q, w, bpm, sr, 3001, 64 * step16, false);
          CHECK(countOn(e) == 64, "64 steps at 75 %% swing in odd-sized blocks: %d note-ons", countOn(e)); }
        { // Logic sync: starting part-way through the delayed region still plays the step that is waiting
          SeqSettings w = d; w.followHost = true; w.play = false; w.swing = 50.f + 50.f / 3.f; StepSequencer q; pat(q);
          const auto e = run(q, w, bpm, sr, 512, 12000, true, 0.26); // step 1 is nominally at 0.25 quarter notes, really at 0.3333
          CHECK(!e.empty() && e[0].on && e[0].note == 62 && near(e[0].pos, 1760, 2), "first note is the waiting step 2 at ~1760 (got note %d at %lld)", e.empty() ? -1 : e[0].note, e.empty() ? -1 : e[0].pos);
          StepSequencer a, b; pat(a); pat(b);
          const auto full = run(a, w, bpm, sr, 512, 16 * 24000, true, 0.0), late = run(b, w, bpm, sr, 700, 12 * 24000, true, 4.0);
          std::vector<Ev> ref; for (auto& x : full) if (x.pos >= 96000) ref.push_back({x.pos - 96000, x.on, x.note, x.vel});
          CHECK(!ref.empty() && sameNear(ref, late), "Logic sync with swing depends only on the host position (%zu vs %zu events)", ref.size(), late.size()); }
    }

    printf("T23 per-step gate: its own length, 100 = legato, 0 = follow the GATE knob\n");
    {
        StepSequencer a; fill(a, {60, 62, 64}); a.setStepGate(1, 100); a.setStepGate(2, 25);
        auto e = run(a, st, bpm, sr, 512, 3 * step16, false);
        CHECK(nearVec(posOf(e, true), {0, 6000, 12000}) && nearVec(posOf(e, false), {3000, 12000, 13500}), "knob 50 %%, step 2 legato, step 3 at 25 %% (offs at 3000, 12000, 13500)");
        StepSequencer b; fill(b, {60, 62, 64}); b.setStepGate(2, 25);
        CHECK(nearVec(posOf(run(b, st, bpm, sr, 512, 3 * step16, false), false), {3000, 9000, 13500}), "step 2 follows the GATE knob again once its own gate is cleared");
        StepSequencer c; fill(c, {60, 62}); c.setStepGate(0, 80); SeqSettings g = st; g.gate = 0.2f;
        CHECK(nearVec(posOf(run(c, g, bpm, sr, 512, 2 * step16, false), false), {4800, 7200}), "a step's gate can be longer than the knob (80 %% vs 20 %%)");
    }

    printf("T24 accent: velocity boost by the ACCENT amount, capped at 127, all ratchet repeats\n");
    {
        StepSequencer a; a.recordNote(60, 64); a.recordNote(62, 64); a.toggleAccent(1);
        SeqSettings d = st; d.accent = 0.3f;
        CHECK(velsOf(run(a, d, bpm, sr, 512, 4 * step16, false)) == std::vector<int>({64, 102, 64, 102}), "64 + 0.3 x 127 = 102 on the accented step only");
        d.accent = 0.f; CHECK(velsOf(run(a, d, bpm, sr, 512, 2 * step16, false)) == std::vector<int>({64, 64}), "accent amount 0 = no change");
        d.accent = 0.5f; CHECK(velsOf(run(a, d, bpm, sr, 512, 2 * step16, false)) == std::vector<int>({64, 127}), "capped at 127");
        d.accent = 5.f; CHECK(velsOf(run(a, d, bpm, sr, 512, 2 * step16, false)) == std::vector<int>({64, 127}), "amount above 1 is limited to 1");
        a.toggleAccent(1); d.accent = 0.3f; CHECK(velsOf(run(a, d, bpm, sr, 512, 2 * step16, false)) == std::vector<int>({64, 64}), "accent can be toggled off again");
        StepSequencer r; r.recordNote(60, 64); r.toggleAccent(0); r.setRatchet(0, 3);
        CHECK(velsOf(run(r, d, bpm, sr, 512, step16, false)) == std::vector<int>({102, 102, 102}), "every repeat of an accented ratchet is accented");
    }

    printf("T25 octave jump: chance per step, direction modes, seeds, interplay with transpose / scale / clamping\n");
    {
        SeqSettings d = st; d.seed = 7;
        auto playOne = [&](int note, int chance, SeqSettings x, int steps) {
            StepSequencer q; q.recordNote(note, 100); q.setOctChance(0, chance); return run(q, x, bpm, sr, 4096, (long long) steps * step16, false);
        };
        CHECK(onNotes(playOne(60, 0, d, 50)) == std::vector<int>(50, 60), "chance 0: never jumps");
        { const int modes[] = {0, 1, 3, 4}, want[] = {72, 48, 84, 36};
          for (int i = 0; i < 4; ++i) { SeqSettings x = d; x.octMode = modes[i]; CHECK(onNotes(playOne(60, 100, x, 20)) == std::vector<int>(20, want[i]), "mode %d at chance 100 -> %d", modes[i], want[i]); } }
        { SeqSettings x = d; x.octMode = 2; const auto n = onNotes(playOne(60, 100, x, 1000)); int up = 0, dn = 0, other = 0;
          for (int v : n) { if (v == 72) ++up; else if (v == 48) ++dn; else ++other; }
          CHECK(other == 0 && up > 420 && up < 580 && dn > 420 && dn < 580, "up-or-down mode: %d up, %d down, %d other of 1000", up, dn, other); }
        { SeqSettings x = d; x.octMode = 5; const auto n = onNotes(playOne(60, 100, x, 400)); int up = 0, dn = 0, other = 0;
          for (int v : n) { if (v == 84) ++up; else if (v == 36) ++dn; else ++other; }
          CHECK(other == 0 && up > 150 && dn > 150, "up-or-down 2 octaves: %d up, %d down, %d other", up, dn, other); }
        { SeqSettings x = d; x.octMode = 0; const auto n = onNotes(playOne(60, 40, x, 2000)); int jumped = 0; for (int v : n) jumped += v == 72;
          CHECK(jumped > 700 && jumped < 900 && (int) n.size() == 2000, "chance 40 %%: %d of 2000 jumped", jumped); }
        { SeqSettings x = d; x.octMode = 0; const auto e = playOne(60, 50, x, 40); CHECK(offsMatchOns(e), "note-offs use the note that sounded (octave-jumped)"); }
        // the same choices every time with a fixed seed (any block size), different with another seed
        { SeqSettings x = d; x.octMode = 2; auto mk = [&](StepSequencer& q) { fill(q, {60, 62, 64, 65}); for (int i = 0; i < 4; ++i) q.setOctChance(i, 50); };
          StepSequencer a, b, c; mk(a); mk(b); mk(c); SeqSettings y = x; y.seed = 8;
          const auto ea = run(a, x, bpm, sr, 64, 400 * step16, false), eb = run(b, x, bpm, sr, 997, 400 * step16, false), ec = run(c, y, bpm, sr, 512, 400 * step16, false);
          CHECK(sameNear(ea, eb) && !sameNear(ea, ec), "fixed seed repeats the octave choices at any block size; another seed differs"); }
        // the octave jump leaves the pitch class alone, so a scale still fits; transpose is added; the keyboard ends clamp
        { SeqSettings x = d; x.octMode = 0; x.scale = kCMaj; x.root = kC;
          CHECK(onNotes(playOne(61, 100, x, 3)) == std::vector<int>(3, 72), "stored 61 + octave up in C major -> 72 (61 snaps to 60)"); }
        { SeqSettings x = d; x.octMode = 0; x.transpose = 2; CHECK(onNotes(playOne(60, 100, x, 3)) == std::vector<int>(3, 74), "transpose +2 and an octave up = 74"); }
        { SeqSettings x = d; x.octMode = 3; CHECK(onNotes(playOne(120, 100, x, 3)) == std::vector<int>(3, 127), "stored 120 + 2 octaves is kept at 127");
          x.octMode = 4; CHECK(onNotes(playOne(10, 100, x, 3)) == std::vector<int>(3, 0), "stored 10 - 2 octaves is kept at 0"); }
        { StepSequencer s; fill(s, {60, 62}); s.setOctChance(0, 100); const std::string before = s.serialize();
          SeqSettings x = d; run(s, x, bpm, sr, 512, 8 * step16, false);
          CHECK(s.serialize() == before, "playing does not change the stored pattern"); }
    }

    printf("T26 trigger conditions: pass a of every b, loop / pendulum passes, a step that is not due acts like a rest, bar-locked\n");
    {
        SeqSettings d = st;
        const long long pass4 = 4 * step16;
        { StepSequencer a; fill(a, {60, 62, 64, 65}); a.setCondition(0, 1, 3);
          const auto e = run(a, d, bpm, sr, 512, 12 * pass4, false);
          std::vector<long long> p60; for (auto& x : e) if (x.on && x.note == 60) p60.push_back(x.pos);
          CHECK(nearVec(p60, {0, 3 * pass4, 6 * pass4, 9 * pass4}), "1 of 3: plays on passes 1, 4, 7, 10 (%zu plays)", p60.size());
          CHECK(countOn(e, 62) == 12 && countOn(e, 64) == 12 && countOn(e, 65) == 12, "steps without a condition play every pass"); }
        { StepSequencer a; fill(a, {60, 62, 64, 65}); a.setCondition(0, 2, 3);
          std::vector<long long> p60; for (auto& x : run(a, d, bpm, sr, 512, 12 * pass4, false)) if (x.on && x.note == 60) p60.push_back(x.pos);
          CHECK(nearVec(p60, {pass4, 4 * pass4, 7 * pass4, 10 * pass4}), "2 of 3: passes 2, 5, 8, 11"); }
        { StepSequencer a; fill(a, {60, 62, 64, 65}); a.setCondition(0, 3, 3);
          std::vector<long long> p60; for (auto& x : run(a, d, bpm, sr, 512, 12 * pass4, false)) if (x.on && x.note == 60) p60.push_back(x.pos);
          CHECK(nearVec(p60, {2 * pass4, 5 * pass4, 8 * pass4, 11 * pass4}), "3 of 3: passes 3, 6, 9, 12"); }
        { StepSequencer a; fill(a, {60, 62, 64, 65}); a.setCondition(1, 2, 2); a.setCondition(2, 1, 2); // 62 on odd passes, 64 on even
          const auto e = run(a, d, bpm, sr, 512, 8 * pass4, false);
          CHECK(countOn(e, 62) == 4 && countOn(e, 64) == 4 && countOn(e, 60) == 8, "alternating steps 1:2 / 2:2"); }
        { StepSequencer a; fill(a, {60, 62}); a.setCondition(1, 2, 2); SeqSettings g = d; g.gate = 1.f; // pass 1: step 2 is not due
          const auto e = run(a, g, bpm, sr, 512, 2 * 2 * step16, false);
          CHECK(onNotes(e) == std::vector<int>({60, 60, 62}) && nearVec(posOf(e, false), {6000, 18000}), "a step that is not due is a rest: the previous note still ends on time"); }
        { StepSequencer a; fill(a, {60, 62, 64, 65}); a.setCondition(0, 1, 2); SeqSettings l = d; l.loopLen = 2; // passes of 2 steps
          std::vector<long long> p60; for (auto& x : run(a, l, bpm, sr, 512, 8 * 2 * step16, false)) if (x.on && x.note == 60) p60.push_back(x.pos);
          CHECK(nearVec(p60, {0, 4 * step16, 8 * step16, 12 * step16}), "loop of 2: a pass is 2 steps, so 1 of 2 plays every second trip"); }
        { StepSequencer a; fill(a, {60, 62, 64, 65}); a.setCondition(3, 1, 2); SeqSettings p = d; p.direction = 2; // pendulum, a pass = 6 steps; step 4 is the turning point
          std::vector<long long> p65; for (auto& x : run(a, p, bpm, sr, 512, 24 * step16, false)) if (x.on && x.note == 65) p65.push_back(x.pos);
          CHECK(nearVec(p65, {3 * step16, 15 * step16}), "pendulum: passes of 6 steps (the turning point is in steps 4, 10, 16, 22 and only the 1st and 3rd pass play it)"); }
        { StepSequencer a; fill(a, {60, 62, 64, 65}); a.setCondition(3, 1, 2); SeqSettings p = d; p.direction = 2; p.pendRepeat = true; // ends repeated: a pass = 8 steps, step 4 plays twice per pass
          const auto e = run(a, p, bpm, sr, 512, 32 * step16, false);
          CHECK(countOn(e, 65) == 4, "pendulum with the ends repeated: passes of 8 steps (%d plays of the end step in 4 passes, want 4: 2 per due pass)", countOn(e, 65)); }
        { // a condition together with probability: only the due passes roll
          StepSequencer a; fill(a, {60, 62, 64, 65}); a.setCondition(0, 1, 2); a.setProb(0, 50); SeqSettings x = d; x.seed = 3;
          const int n = countOn(run(a, x, bpm, sr, 4096, 1600 * step16, false), 60);
          CHECK(n > 70 && n < 130, "1 of 2 with 50 %%: %d plays in 400 passes (want about 100)", n); }
        { // bar-locked in Logic sync, and every cycle jump starts the pass count again
          SeqSettings x = d; x.followHost = true; x.play = false; x.direction = 2; x.pendRepeat = true; x.loopLen = 5;
          auto mk = [&](StepSequencer& q) { fill(q, {60, 62, 64, 65, 67, 69, 71}); q.setCondition(0, 2, 3); q.setCondition(2, 1, 4); q.setCondition(4, 3, 3); };
          StepSequencer a, b; mk(a); mk(b);
          const auto full = run(a, x, bpm, sr, 512, 16 * 24000, true, 0.0), late = run(b, x, bpm, sr, 700, 12 * 24000, true, 4.0);
          std::vector<Ev> ref; for (auto& y : full) if (y.pos >= 96000) ref.push_back({y.pos - 96000, y.on, y.note, y.vel});
          CHECK(!ref.empty() && sameNear(ref, late), "conditions depend only on the host position");
          const long long cyc = 192000; StepSequencer c; mk(c);
          const auto e = run(c, x, bpm, sr, 512, 2 * cyc, true, 0.0, {{cyc, 0.0}});
          std::vector<Ev> p1, p2; for (auto& y : e) (y.pos < cyc ? p1 : p2).push_back({y.pos < cyc ? y.pos : y.pos - cyc, y.on, y.note, y.vel});
          CHECK(!p1.empty() && sameNear(p1, p2), "a Logic cycle jump restarts the pass count: every cycle plays the same (%zu vs %zu events)", p1.size(), p2.size()); }
    }

    printf("T27 everything at once: notes always alternate on/off (no stuck notes), the event buffer is never full\n");
    {
        std::mt19937 rng(12345);
        auto rnd = [&](int lo, int hi) { return lo + (int) (rng() % (unsigned) (hi - lo + 1)); };
        int worstEvents = 0; long long totalOns = 0; bool allOk = true;
        for (int trial = 0; trial < 60; ++trial)
        {
            StepSequencer q; const int len = rnd(1, 12);
            for (int i = 0; i < len; ++i)
            {
                if (rnd(0, 5) == 0) q.addRest(); else q.recordNote(rnd(30, 100), rnd(20, 120));
                if (rnd(0, 1)) q.setRatchet(i, rnd(1, 8));
                if (rnd(0, 2) == 0) q.setStepGate(i, rnd(0, 100));
                if (rnd(0, 2) == 0) q.toggleAccent(i);
                if (rnd(0, 2) == 0) q.setOctChance(i, rnd(0, 100));
                if (rnd(0, 2) == 0) q.setCondition(i, rnd(1, 8), rnd(1, 8));
                if (rnd(0, 2) == 0) q.setProb(i, rnd(0, 100));
            }
            SeqSettings x; x.play = true; x.division = rnd(0, 7); x.gate = 0.05f + (float) rnd(0, 95) / 100.f; x.loopLen = rnd(0, 6); x.direction = rnd(0, 10);
            x.pendRepeat = rnd(0, 1); x.prob = (float) rnd(50, 100) / 100.f; x.seed = rnd(0, 3); x.swing = 50.f + (float) rnd(0, 25);
            x.accent = (float) rnd(0, 100) / 100.f; x.octMode = rnd(0, 5); x.scale = rnd(-1, 27); x.root = rnd(0, 11); x.transpose = rnd(-12, 12);
            const double tempo = rnd(0, 1) ? 300.0 : 90.0; const int bs = rnd(0, 1) ? 8192 : rnd(64, 1500);
            // run, then stop the transport: everything must be released
            std::vector<SeqEvent> all; static SeqEvent buf[2048]; SeqHostInfo h; h.hostPlaying = true; h.havePpq = true; h.bpm = tempo;
            for (long long t = 0; t < 96000; t += bs)
            {
                const int n = (int) std::min<long long>(bs, 96000 - t);
                const int c = q.process(sr, n, h, x, buf, 2048); worstEvents = std::max(worstEvents, c); if (c >= 2048) allOk = false;
                for (int i = 0; i < c; ++i) all.push_back(buf[i]);
            }
            SeqSettings stop = x; stop.play = false; const int c = q.process(sr, 512, h, stop, buf, 2048);
            for (int i = 0; i < c; ++i) all.push_back(buf[i]);
            bool sounding = false; int soundingNote = -1; int lastOffset = -1;
            for (auto& ev : all)
            {
                if (ev.on) { if (sounding) allOk = false; sounding = true; soundingNote = ev.note; ++totalOns; allOk = allOk && ev.vel >= 1 && ev.vel <= 127 && ev.note >= 0 && ev.note <= 127; }
                else { if (!sounding || ev.note != soundingNote) allOk = false; sounding = false; }
            }
            (void) lastOffset;
            if (sounding) allOk = false;
            if (!allOk) { printf("  (trial %d failed: division %d bs %d tempo %.0f)\n", trial, x.division, bs, tempo); break; }
        }
        { // the worst case a host could send: very fast tempo, huge block, smallest step, 8 repeats. The plugin keeps room for 2048 events per block.
          StepSequencer q; fill(q, {60, 62, 64}); for (int i = 0; i < 3; ++i) q.setRatchet(i, 8);
          SeqSettings x; x.play = true; x.division = 7; x.gate = 0.5f;
          static SeqEvent buf[2048]; SeqHostInfo h; h.hostPlaying = true; h.havePpq = true; h.bpm = 990.0;
          int worst = 0; bool ok = true;
          for (int blk = 0; blk < 12; ++blk) { const int c = q.process(sr, 8192, h, x, buf, 2048); worst = std::max(worst, c); ok = ok && c < 2048; for (int i = 0; i + 1 < c; ++i) ok = ok && buf[i].on != buf[i + 1].on; }
          printf("  (worst case: %d events in one block)\n", worst);
          CHECK(ok && worst > 64, "990 bpm, 1/32T, 8 repeats, 8192-sample blocks: at most %d events per block, far above the old 64-event buffer, still below 2048", worst); }
        CHECK(allOk, "60 random patterns / settings: on and off strictly alternate with matching notes, nothing left sounding, buffer never full");
        printf("  (%lld note-ons in total, at most %d events in one block)\n", totalOns, worstEvents);
    }

    // ---- v0.7 ring views: which ring / slot shows which step (display mapping only, JUCE-free) ----
    {
        printf("T28 2 RINGS layout: every step has its own slot, 1-9 + 26-32 on the left ring, 10-25 on the right, neighbours stay neighbours\n");
        bool distinct = true, roundTrip = true, inverseOk = true;
        int seen[2][RingLayout::kSlots] = {};
        for (int st = 0; st < RingLayout::kSteps; ++st)
        {
            int ring = -1, slot = -1; RingLayout::twoRingsSlot(st, ring, slot);
            if (ring < 0 || ring > 1 || slot < 0 || slot >= RingLayout::kSlots) { distinct = false; continue; }
            if (++seen[ring][slot] > 1) distinct = false;
            if (RingLayout::twoRingsStep(ring, slot) != st) roundTrip = false;
        }
        for (int r = 0; r < 2; ++r) for (int k = 0; k < RingLayout::kSlots; ++k)
        { int ring2 = -1, slot2 = -1; const int st = RingLayout::twoRingsStep(r, k); RingLayout::twoRingsSlot(st, ring2, slot2); if (st < 0 || st > 31 || ring2 != r || slot2 != k) inverseOk = false; }
        CHECK(distinct, "all 32 steps land on distinct slots (16 per ring)");
        CHECK(roundTrip && inverseOk, "step -> slot -> step and slot -> step -> slot both give back what they started with");
        int ringOf[32], slotOf[32];
        for (int st = 0; st < 32; ++st) RingLayout::twoRingsSlot(st, ringOf[st], slotOf[st]);
        bool leftOk = true, rightOk = true;
        for (int st = 0; st < 32; ++st) { const bool left = st <= 8 || st >= 25; if ((ringOf[st] == 0) != left) leftOk = false; if ((ringOf[st] == 1) != (st >= 9 && st <= 24)) rightOk = false; }
        CHECK(leftOk && rightOk, "steps 1-9 and 26-32 are on the left ring, steps 10-25 on the right ring");
        // the order along the path: the next step is the next slot clockwise on the same ring, except at the two hops
        int hops = 0; bool stepsOk = true;
        for (int st = 0; st < 32; ++st)
        {
            const int nx = (st + 1) % 32;
            if (ringOf[st] == ringOf[nx]) { if (slotOf[nx] != (slotOf[st] + 1) % RingLayout::kSlots) stepsOk = false; }
            else { ++hops; if (!(st == 8 || st == 24)) stepsOk = false; }
        }
        CHECK(stepsOk && hops == 2, "consecutive steps are clockwise neighbours on one ring; the only hops between rings are step 9 -> 10 and 25 -> 26 (found %d hops)", hops);
        CHECK(ringOf[0] == 0 && slotOf[0] == 12 && ringOf[8] == 0 && slotOf[8] == 4 && ringOf[9] == 1 && slotOf[9] == 12 &&
              ringOf[24] == 1 && slotOf[24] == 11 && ringOf[25] == 0 && slotOf[25] == 5 && ringOf[31] == 0 && slotOf[31] == 11,
              "step 1 at the left ring's 9 o'clock, step 9 at its 3 o'clock, step 10 at the right ring's 9 o'clock, step 25 at its 8 o'clock, step 26 at the left ring's 4 o'clock, step 32 at its 8 o'clock");
        int r1 = -1, s1 = -1; RingLayout::twoRingsSlot(-5, r1, s1); int r2 = -1, s2 = -1; RingLayout::twoRingsSlot(99, r2, s2);
        CHECK(r1 == ringOf[0] && s1 == slotOf[0] && r2 == ringOf[31] && s2 == slotOf[31], "a step outside 1..32 is clamped");
        CHECK(RingLayout::singleRingStep(0, 0) == 0 && RingLayout::singleRingStep(15, 0) == 15 && RingLayout::singleRingStep(0, 1) == 16 && RingLayout::singleRingStep(15, 1) == 31,
              "single ring: page 1 shows steps 1-16, page 2 steps 17-32");
    }

    printf("T29 pattern slots (v0.8): swapping the pattern while playing + restart(): new pattern from step 1, no stuck note, empty pattern is silent\n");
    {
        // the first run ends at sample 20000: step 4 (65) started at 18000 and its gate (3000 samples) is still open
        StepSequencer s; fill(s, {60, 62, 64, 65});
        auto before = run(s, st, bpm, sr, 512, 20000, false);
        int open = 0; for (auto& e : before) open += e.on ? 1 : -1;
        CHECK(open == 1 && before.back().on && before.back().note == 65, "set-up: note 65 is sounding when the pattern is swapped (open=%d)", open);
        s.deserialize("72:100,r,76:100"); s.restart();
        auto after = run(s, st, bpm, sr, 512, 30000, false);
        CHECK(after.size() >= 4, "events after the swap: %zu", after.size());
        if (after.size() >= 4)
        {
            CHECK(!after[0].on && after[0].note == 65 && after[0].pos == 0, "the sounding note is released at the swap (pos %lld note %d on=%d)", after[0].pos, after[0].note, (int) after[0].on);
            CHECK(after[1].on && after[1].note == 72 && after[1].pos == 0, "the new pattern starts at step 1 straight away (pos %lld note %d)", after[1].pos, after[1].note);
        }
        std::vector<Ev> ons; for (auto& e : after) if (e.on) ons.push_back(e);
        CHECK(ons.size() >= 2 && ons[1].note == 76 && near(ons[1].pos, 12000), "then the rest and step 3 (note 76 at 12000, got %lld)", ons.size() >= 2 ? ons[1].pos : -1LL);
        int bal = 1; bool alt = true; for (auto& e : after) { bal += e.on ? 1 : -1; if (bal < 0 || bal > 1) alt = false; }
        CHECK(alt, "notes after the swap alternate on / off");

        // an empty slot: swapping to nothing releases the note and plays nothing
        StepSequencer z; fill(z, {60, 62, 64, 65});
        run(z, st, bpm, sr, 512, 20000, false);
        z.deserialize(""); z.restart();
        auto none = run(z, st, bpm, sr, 512, 24000, false);
        CHECK(none.size() == 1 && !none[0].on && none[0].note == 65, "an empty pattern: only the note-off of the sounding note (%zu events)", none.size());
        CHECK(z.length() == 0, "empty pattern has length 0");

        // swap with a different length while Logic sync is running: still position-locked, no stuck note
        StepSequencer l; fill(l, {60, 62, 64, 65});
        auto a = run(l, st, bpm, sr, 512, 20000, true);
        l.deserialize("67,69,71,72,74,76,77"); l.restart();
        auto b = run(l, st, bpm, sr, 512, 40000, true, 20000.0 / 24000.0 * 1.0);
        int bal2 = 0; bool alt2 = true;
        for (auto& e : a) bal2 += e.on ? 1 : -1;
        for (auto& e : b) { bal2 += e.on ? 1 : -1; if (bal2 < 0 || bal2 > 1) alt2 = false; }
        CHECK(alt2, "Logic sync: swapping to a 7-step pattern keeps notes alternating on / off");
    }

    // ================================ v0.13: STEP 1 (RETRIG) and loop-end pattern switching ================================
    auto onsOf = [](const std::vector<Ev>& e, long long from, long long to) { // note-ons in [from, to), shifted so `from` is 0
        std::vector<Ev> v; for (auto& x : e) if (x.on && x.pos >= from && x.pos < to) v.push_back({x.pos - from, true, x.note, x.vel}); return v;
    };
    auto sameOns = [](const std::vector<Ev>& a, const std::vector<Ev>& b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i) if (!near(a[i].pos, b[i].pos) || a[i].note != b[i].note || a[i].vel != b[i].vel) return false;
        return true;
    };
    auto sameEv = [](const std::vector<Ev>& a, const std::vector<Ev>& b) { // same events, positions within 1 sample (block boundaries can round differently)
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i) if (!near(a[i].pos, b[i].pos) || a[i].on != b[i].on || a[i].note != b[i].note) return false;
        return true;
    };
    auto balanced = [](const std::vector<Ev>& e) { // notes strictly alternate on / off, never two sounding at once
        int bal = 0; for (auto& x : e) { bal += x.on ? 1 : -1; if (bal < 0 || bal > 1) return false; } return true;
    };
    auto cat = [](std::vector<Ev> a, const std::vector<Ev>& b, long long offset) { for (auto x : b) { x.pos += offset; a.push_back(x); } return a; };

    printf("T30 STEP 1 (v0.13): the sounding step plays out, step 1 comes on the next step start, everything counts from there\n");
    {
        const long long reqAt = 13000; // inside step 3 (it started at 12000, gate 50 % = until 15000); the next step would start at 18000
        const long long T = 18000;

        // the sounding note is not cut
        {
            StepSequencer s; fill(s, {60, 62, 64, 65});
            auto p1 = run(s, st, bpm, sr, 512, reqAt, false);
            s.requestStep1();
            auto p2 = run(s, st, bpm, sr, 512, 30000, false);
            CHECK(!p1.empty() && p1.back().on && p1.back().note == 64, "set-up: note 64 sounds when STEP 1 is pressed");
            CHECK(p2.size() > 2 && !p2[0].on && p2[0].note == 64 && near(p2[0].pos, 2000), "the sounding note ends through its own gate (+2000), not at the press (got pos %lld)", p2.empty() ? -1LL : p2[0].pos);
            CHECK(p2.size() > 2 && p2[1].on && p2[1].note == 60 && near(p2[1].pos, T - reqAt), "step 1 (60) comes on at the next step start (+5000), got note %d at %lld", p2.size() > 1 ? p2[1].note : -1, p2.size() > 1 ? p2[1].pos : -1LL);
            auto ons = onsOf(p2, 0, 1LL << 40);
            CHECK(ons.size() >= 4 && ons[0].note == 60 && ons[1].note == 62 && ons[2].note == 64 && ons[3].note == 65, "...then 62, 64, 65 in order");
            CHECK(balanced(cat(p1, p2, reqAt)), "no stuck or doubled note");
        }
        // pressed exactly on a step start: that step is step 1
        {
            StepSequencer s; fill(s, {60, 62, 64, 65});
            run(s, st, bpm, sr, 512, 18000, false);
            s.requestStep1();
            auto p2 = run(s, st, bpm, sr, 512, 8000, false);
            auto ons = onsOf(p2, 0, 1LL << 40);
            CHECK(ons.size() >= 2 && ons[0].note == 60 && near(ons[0].pos, 0) && ons[1].note == 62 && near(ons[1].pos, 6000), "pressed on a step start: step 1 plays on that very step");
        }
        // a ratcheted step finishes its repeats; step 1 follows on the grid
        {
            StepSequencer s; fill(s, {60, 62, 64, 65}); s.setRatchet(2, 4); // step 3: repeats every 1500 samples from 12000
            run(s, st, bpm, sr, 512, reqAt, false);
            s.requestStep1();
            auto p2 = run(s, st, bpm, sr, 512, 10000, false);
            auto ons = onsOf(p2, 0, 1LL << 40);
            CHECK(ons.size() >= 4 && ons[0].note == 64 && near(ons[0].pos, 500) && ons[1].note == 64 && near(ons[1].pos, 2000) && ons[2].note == 64 && near(ons[2].pos, 3500)
                  && ons[3].note == 60 && near(ons[3].pos, 5000), "the three repeats still to come play out (+500 +2000 +3500), then step 1 at +5000");
        }
        // pressing it twice is the same as once
        {
            StepSequencer a, b; fill(a, {60, 62, 64, 65}); fill(b, {60, 62, 64, 65});
            run(a, st, bpm, sr, 512, reqAt, false); run(b, st, bpm, sr, 512, reqAt, false);
            a.requestStep1(); b.requestStep1(); b.requestStep1();
            CHECK(sameEv(run(a, st, bpm, sr, 512, 40000, false), run(b, st, bpm, sr, 512, 40000, false)), "pressed twice = pressed once");
        }
        // from the step-1 boundary on, the run is exactly a fresh start: every direction, loop length, probability, conditions, ratchets, octave jumps
        for (int dir = 0; dir < StepSequencer::kNumDirections; ++dir)
            for (int rep = 0; rep < (dir == 2 ? 2 : 1); ++rep)
                for (int loopLen : {0, 4})
                {
                    auto build = [](StepSequencer& s) {
                        fill(s, {60, 62, -1, 65, 67, 69});
                        s.setRatchet(1, 2); s.setStepGate(3, 100); s.setCondition(4, 1, 2); s.setCondition(5, 2, 3); s.setProb(0, 80); s.setOctChance(3, 50);
                    };
                    SeqSettings c = st; c.direction = dir; c.pendRepeat = rep == 1; c.loopLen = loopLen; c.seed = 7; c.prob = 0.8f;
                    const long long total = 200000;
                    StepSequencer a; build(a);
                    auto a1 = run(a, c, bpm, sr, 512, reqAt, false); a.requestStep1();
                    auto a2 = run(a, c, bpm, sr, 512, total, false);
                    StepSequencer f; build(f); auto fr = run(f, c, bpm, sr, 512, total, false);
                    const bool same = sameOns(onsOf(a2, T - reqAt, 1LL << 40), onsOf(fr, 0, total - (T - reqAt)));
                    CHECK(same, "STEP 1 = fresh start from the next step: direction %d%s, loop %d", dir, rep ? " (ends x2)" : "", loopLen);
                    CHECK(balanced(cat(a1, a2, reqAt)), "notes alternate: direction %d%s, loop %d", dir, rep ? " (ends x2)" : "", loopLen);
                }
        // SEED off, random direction: valid notes only, nothing stuck, and the first step after the press is a step of the pattern
        {
            SeqSettings c = st; c.direction = 3; c.seed = 0;
            StepSequencer a; fill(a, {60, 62, 64, 65});
            auto a1 = run(a, c, bpm, sr, 512, reqAt, false); a.requestStep1(); auto a2 = run(a, c, bpm, sr, 512, 60000, false);
            bool valid = true; for (auto& x : a2) if (x.on && (x.note < 60 || x.note > 65 || x.note == 61 || x.note == 63)) valid = false;
            CHECK(valid && balanced(cat(a1, a2, reqAt)), "random direction with SEED off: only pattern notes, no stuck note");
        }
        // swing: the grid does not move, step 1 lands where the next step would have
        {
            SeqSettings w = st; w.swing = 66.7f;
            StepSequencer base; fill(base, {60, 62, 64, 65}); auto b = run(base, w, bpm, sr, 512, 60000, false);
            StepSequencer s; fill(s, {60, 62, 64, 65});
            auto s1 = run(s, w, bpm, sr, 512, reqAt, false); s.requestStep1(); auto s2 = run(s, w, bpm, sr, 512, 60000 - reqAt, false);
            long long nextBase = -1; for (auto& x : b) if (x.on && x.pos >= reqAt) { nextBase = x.pos; break; }
            long long firstSeq = -1; int firstNote = -1; for (auto& x : s2) if (x.on) { firstSeq = x.pos + reqAt; firstNote = x.note; break; }
            CHECK(nextBase > 0 && near(firstSeq, nextBase) && firstNote == 60, "with swing: step 1 lands on the next step start of the unchanged grid (%lld vs %lld, note %d)", firstSeq, nextBase, firstNote);
            CHECK(balanced(cat(s1, s2, reqAt)), "with swing: notes alternate");
        }
        // block size does not matter
        {
            std::vector<Ev> ref;
            for (int blk : {512, 64, 997, 4096})
            {
                StepSequencer s; fill(s, {60, 62, -1, 65}); s.setRatchet(3, 3);
                auto p1 = run(s, st, bpm, sr, blk, reqAt, false); s.requestStep1(); auto p2 = run(s, st, bpm, sr, blk, 60000, false);
                auto all = cat(p1, p2, reqAt);
                if (ref.empty()) ref = all; else CHECK(sameEv(ref, all), "same events at block size %d", blk);
            }
        }
        // Logic sync: STEP 1 does nothing (the bar decides)
        {
            StepSequencer a, b; fill(a, {60, 62, 64, 65}); fill(b, {60, 62, 64, 65});
            const double ppqReq = (double) reqAt / 24000.0;
            auto a1 = run(a, st, bpm, sr, 512, reqAt, true); a.requestStep1(); auto a2 = run(a, st, bpm, sr, 512, 40000, true, ppqReq);
            auto b1 = run(b, st, bpm, sr, 512, reqAt, true); auto b2 = run(b, st, bpm, sr, 512, 40000, true, ppqReq);
            CHECK(sameEv(cat(a1, a2, reqAt), cat(b1, b2, reqAt)), "Logic sync: STEP 1 is ignored");
            // ...and the request is not kept for later: back in Free sync nothing is waiting
            SeqSettings fr = st; StepSequencer c, d; fill(c, {60, 62, 64, 65}); fill(d, {60, 62, 64, 65});
            run(c, st, bpm, sr, 512, 3000, true); c.requestStep1(); run(c, st, bpm, sr, 512, 3000, true, 3000.0 / 24000.0);
            c.resetTransport(); // (the host stopped)
            CHECK(sameEv(run(c, fr, bpm, sr, 512, 40000, false), run(d, fr, bpm, sr, 512, 40000, false)), "a request ignored in Logic sync does not wait for the next Free run");
        }
        // not running: a request never waits around for a later start
        {
            SeqSettings off = st; off.play = false;
            StepSequencer a, b, c; fill(a, {60, 62, 64, 65}); fill(b, {60, 62, 64, 65}); fill(c, {60, 62, 64, 65});
            a.requestStep1(); // stopped, nothing has been processed since
            auto ea = run(a, st, bpm, sr, 512, 40000, false);
            b.requestStep1(); run(b, off, bpm, sr, 512, 3000, false); // stopped, one block goes by
            auto eb = run(b, st, bpm, sr, 512, 40000, false);
            auto ec = run(c, st, bpm, sr, 512, 40000, false);
            CHECK(sameEv(ea, ec) && sameEv(eb, ec), "a request made while stopped does not change the next start (plays from step 1 as always)");
        }
    }

    printf("T31 loop-end pattern switching (v0.13): the queued pattern starts on its step 1 when the pass through the loop ends\n");
    {
        const long long queueAt = 13000; // inside step 3 of the first pass
        auto text = [&](std::initializer_list<int> notes, auto&& edit) { StepSequencer t; fill(t, notes); edit(t); return t.serialize(); };
        const std::string A = text({60, 62, 64, 65, 67, 69}, [](StepSequencer&) {});
        const std::string B = text({72, 74, 76, 77, 79, 81, 83}, [](StepSequencer& t) { t.setRatchet(2, 2); t.setCondition(1, 2, 2); t.setStepGate(3, 100); t.setProb(5, 70); t.setOctChance(4, 50); });
        auto load = [](StepSequencer& s, const std::string& t) { s.deserialize(t); };

        // where the first pass ends, and that the switch happens exactly there, for every direction and loop length
        struct Case { int dir; bool rep; int loopLen; long long end; const char* name; };
        const Case cases[] = {
            {0, false, 4, 4 * 6000, "forward, loop 4"},     {0, false, 0, 6 * 6000, "forward, whole pattern"},
            {1, false, 4, 4 * 6000, "backward, loop 4"},    {2, false, 4, 6 * 6000, "pendulum, loop 4 (6 steps per pass)"},
            {2, true, 4, 8 * 6000, "pendulum ends x2, loop 4 (8 steps per pass)"}, {3, false, 4, 4 * 6000, "random, loop 4"},
            {3, false, 0, 6 * 6000, "random, whole pattern"}, {0, false, 1, 6000, "forward, loop 1 (every step ends a pass)"},
        };
        for (const auto& cs : cases)
        {
            SeqSettings c = st; c.direction = cs.dir; c.pendRepeat = cs.rep; c.loopLen = cs.loopLen; c.seed = 11; c.prob = 0.85f;
            const long long total = 220000;
            // with a loop of 1 the first pass boundary after the queue is the very next step
            const long long expectEnd = cs.loopLen == 1 ? 18000 : cs.end;
            StepSequencer a; load(a, A);
            auto p1 = run(a, c, bpm, sr, 512, queueAt, false);
            CHECK(a.queueSwitch(B, 5) && a.queuedSlot() == 5, "queued (%s)", cs.name);
            auto p2 = run(a, c, bpm, sr, 512, total - queueAt, false);
            auto all = cat(p1, p2, queueAt);
            StepSequencer f; load(f, B); auto fr = run(f, c, bpm, sr, 512, total, false);
            const bool same = sameOns(onsOf(all, expectEnd, total), onsOf(fr, 0, total - expectEnd));
            CHECK(same, "%s: from the loop end (%lld) the queued pattern plays exactly like a fresh start of that pattern", cs.name, expectEnd);
            // up to the loop end: the old pattern, untouched
            StepSequencer base; load(base, A); auto br = run(base, c, bpm, sr, 512, total, false);
            CHECK(sameOns(onsOf(all, 0, expectEnd), onsOf(br, 0, expectEnd)), "%s: until the loop end the old pattern plays on", cs.name);
            CHECK(balanced(all), "%s: notes alternate on / off", cs.name);
            std::string live, out; int slot = -1;
            const bool got = a.takeSwitch(&live, out, slot, false);
            CHECK(got && slot == 5 && out == A && live == B && a.queuedSlot() == -1 && !a.switchPending(), "%s: the swap is reported once: old pattern, new slot, live pattern", cs.name);
            CHECK(!a.takeSwitch(&live, out, slot, false), "%s: ...and not a second time", cs.name);
        }

        // block size does not matter
        {
            std::vector<Ev> ref; SeqSettings c = st; c.loopLen = 4; c.seed = 3;
            for (int blk : {512, 64, 997, 4096})
            {
                StepSequencer a; load(a, A);
                auto p1 = run(a, c, bpm, sr, blk, queueAt, false); a.queueSwitch(B, 2); auto p2 = run(a, c, bpm, sr, blk, 90000, false);
                auto all = cat(p1, p2, queueAt);
                if (ref.empty()) ref = all; else CHECK(sameEv(ref, all), "loop-end switch: same events at block size %d", blk);
            }
        }

        // the new pattern's conditions count from its own first pass (B's step 2 is "2 of 2": silent on pass 1, plays on pass 2)
        {
            SeqSettings c = st; c.loopLen = 4; c.seed = 3;
            StepSequencer a; load(a, A);
            auto p1 = run(a, c, bpm, sr, 512, queueAt, false); a.queueSwitch(B, 2); auto p2 = run(a, c, bpm, sr, 512, 200000, false);
            auto ons = onsOf(cat(p1, p2, queueAt), 24000, 1LL << 40);
            int first74 = -1, second74 = -1; long long pos1 = 0, pos2 = 0;
            for (auto& x : ons) if (x.note == 74) { if (first74 < 0) { first74 = 1; pos1 = x.pos; } else if (second74 < 0) { second74 = 1; pos2 = x.pos; } }
            CHECK(first74 > 0 && near(pos1, 30000), "B's 2-of-2 step stays silent in B's first pass and first plays in its second, at +30000 (got +%lld)", pos1);
        }

        // Logic sync: same loop end; and a relocate puts the pattern back on the bar
        {
            SeqSettings c = st; c.loopLen = 4; c.seed = 3;
            StepSequencer a; load(a, A);
            const double ppqQ = (double) queueAt / 24000.0;
            auto p1 = run(a, c, bpm, sr, 512, queueAt, true); a.queueSwitch(B, 2);
            auto p2 = run(a, c, bpm, sr, 512, 60000, true, ppqQ);
            StepSequencer f; load(f, B); auto fr = run(f, c, bpm, sr, 512, 60000, true);
            auto all = cat(p1, p2, queueAt);
            CHECK(sameOns(onsOf(all, 24000, 60000), onsOf(fr, 0, 60000 - 24000)), "Logic sync: the queued pattern starts on its step 1 at the loop end");
            CHECK(balanced(all), "Logic sync: notes alternate");
            // the host jumps back to ppq 0.25 (= step 2 of the bar) 47104 samples into the second run: the pattern is bar-locked again, so step 2 of B sounds
            const std::string B2 = text({72, 74, 76, 77, 79, 81, 83}, [](StepSequencer&) {}); // (no conditions, so step 2 sounds at once)
            StepSequencer g; load(g, A);
            auto g1 = run(g, c, bpm, sr, 512, queueAt, true); g.queueSwitch(B2, 2);
            auto g2 = run(g, c, bpm, sr, 512, 70000, true, ppqQ, {{47104, 0.25}}); // (47104 = 92 blocks of 512)
            auto after = onsOf(g2, 47104, 1LL << 40);
            CHECK(after.size() >= 2 && after[0].note == 74 && near(after[0].pos, 0) && after[1].note == 76, "Logic sync: after a relocate the pattern follows the bar position again (step 2 of B, then step 3), got note %d", after.empty() ? -1 : after[0].note);
            CHECK(balanced(cat(g1, g2, queueAt)), "Logic sync with a relocate: notes alternate");
        }

        // nothing is playing: the swap happens at once, in the next block
        {
            SeqSettings off = st; off.play = false;
            StepSequencer a; load(a, A); a.queueSwitch(B, 4);
            SeqEvent buf[8]; SeqHostInfo h; h.bpm = bpm;
            a.process(sr, 512, h, off, buf, 8);
            std::string live, outg; int slot = -1;
            CHECK(a.takeSwitch(&live, outg, slot, false) && slot == 4 && outg == A && live == B, "stopped: a queued pattern is swapped in at once");
            StepSequencer r; load(r, A); r.queueSwitch(B, 4); SeqSettings rec = st; rec.recording = true;
            r.process(sr, 512, h, rec, buf, 8);
            CHECK(r.takeSwitch(&live, outg, slot, false) && slot == 4, "record armed: swapped in at once as well");
        }

        // an empty queued pattern: the old note is released at the loop end, then silence, nothing stuck
        {
            SeqSettings c = st; c.loopLen = 4;
            StepSequencer a; load(a, A);
            auto p1 = run(a, c, bpm, sr, 512, queueAt, false); a.queueSwitch(std::string(), 7); auto p2 = run(a, c, bpm, sr, 512, 80000, false);
            auto all = cat(p1, p2, queueAt);
            bool lateOn = false; for (auto& x : all) if (x.on && x.pos >= 24000) lateOn = true;
            CHECK(!lateOn && balanced(all) && (all.empty() || !all.back().on), "an empty queued slot: silence from the loop end on, no stuck note");
            std::string live, outg; int slot = -1;
            CHECK(a.takeSwitch(&live, outg, slot, false) && slot == 7 && live.empty() && outg == A, "...and it is reported (slot 8, empty live pattern)");
        }

        // replacing, cancelling, refreshing the waiting copy, and the refusal while a swap is uncollected
        {
            SeqSettings c = st; c.loopLen = 4;
            const std::string C = text({50, 52, 54, 55}, [](StepSequencer&) {});
            { StepSequencer a; load(a, A); run(a, c, bpm, sr, 512, queueAt, false); a.queueSwitch(B, 5); a.queueSwitch(C, 6);
              auto p = run(a, c, bpm, sr, 512, 40000, false); std::string live, outg; int slot = -1;
              auto ons = onsOf(p, 24000 - queueAt, 1LL << 40);
              CHECK(!ons.empty() && ons[0].note == 50 && a.takeSwitch(&live, outg, slot, false) && slot == 6 && live == C, "a second click replaces the queued slot (C plays, slot 7)"); }
            { StepSequencer a, b; load(a, A); load(b, A);
              auto a1 = run(a, c, bpm, sr, 512, queueAt, false); a.queueSwitch(B, 5); a.cancelQueuedSwitch();
              auto b1 = run(b, c, bpm, sr, 512, queueAt, false);
              auto a2 = run(a, c, bpm, sr, 512, 60000, false), b2 = run(b, c, bpm, sr, 512, 60000, false);
              std::string live, outg; int slot = -1;
              CHECK(a.queuedSlot() == -1 && sameEv(a2, b2) && !a.takeSwitch(&live, outg, slot, false), "cancelled: nothing changes"); }
            { StepSequencer a; load(a, A); run(a, c, bpm, sr, 512, queueAt, false); a.queueSwitch(B, 5);
              CHECK(!a.replaceQueued(9, C) && a.replaceQueued(5, C), "replaceQueued only refreshes the slot that is waiting");
              auto p = run(a, c, bpm, sr, 512, 40000, false); auto ons = onsOf(p, 24000 - queueAt, 1LL << 40);
              CHECK(!ons.empty() && ons[0].note == 50, "...and the refreshed copy is the one that plays");
              CHECK(!a.queueSwitch(B, 3), "a new queue is refused while the last swap has not been collected");
              std::string live, outg; int slot = -1; a.takeSwitch(&live, outg, slot, false);
              CHECK(a.queueSwitch(B, 3) && a.queuedSlot() == 3, "...and accepted after it was collected");
              CHECK(!a.takeSwitch(&live, outg, slot, true) && a.queuedSlot() == -1, "takeSwitch(cancel) drops a waiting queue"); }
        }

        // STEP 1 and a queued switch together: the press makes the next step the start of a new pass, so the queued pattern comes in there
        {
            SeqSettings c = st; c.loopLen = 4; c.seed = 3;
            StepSequencer a; load(a, A);
            auto p1 = run(a, c, bpm, sr, 512, queueAt, false); a.queueSwitch(B, 5); a.requestStep1();
            auto p2 = run(a, c, bpm, sr, 512, 60000, false);
            StepSequencer f; load(f, B); auto fr = run(f, c, bpm, sr, 512, 60000, false);
            auto all = cat(p1, p2, queueAt);
            CHECK(sameOns(onsOf(all, 18000, 60000), onsOf(fr, 0, 60000 - 18000)), "STEP 1 + a queued switch: the queued pattern starts on the step after the press");
        }

        // after STEP 1 the loop end is counted from the press, not from the start of the run: with a loop of 4, STEP 1 comes on at 18000
        // (step 4 of the old count), so the pass that began there ends at 18000 + 4 steps = 42000 (not at 48000, the next multiple of 4 counted from PLAY)
        {
            SeqSettings d = st; d.loopLen = 4; d.seed = 3;
            StepSequencer b2; load(b2, A);
            run(b2, d, bpm, sr, 512, 13000, false); b2.requestStep1();
            run(b2, d, bpm, sr, 512, 7000, false); b2.queueSwitch(B, 5); // now at 20000, inside the step that started at 18000
            auto q3 = run(b2, d, bpm, sr, 512, 60000, false);            // 20000 .. 80000
            auto ons2 = onsOf(q3, 42000 - 20000, 1LL << 40);
            bool noneBefore = true; for (auto& x : onsOf(q3, 0, 42000 - 20000)) if (x.note >= 72) noneBefore = false;
            CHECK(noneBefore && !ons2.empty() && ons2[0].note == 72 && near(ons2[0].pos, 0), "STEP 1 at 18000, loop 4: the queued pattern comes in at 42000 (counted from the press), not at 48000 (counted from PLAY)");
        }

        // Logic sync, relocate: the pattern is bar-locked again, and its pass count starts over (B's 2-of-2 step is silent in the first pass after the jump)
        {
            SeqSettings c = st; c.loopLen = 4; c.seed = 3;
            StepSequencer a; load(a, A);
            const double ppqQ = (double) queueAt / 24000.0;
            run(a, c, bpm, sr, 512, queueAt, true); a.queueSwitch(B, 2);
            auto g2 = run(a, c, bpm, sr, 512, 70000, true, ppqQ, {{47104, 0.0}}); // jump back to the top of the bar
            auto after = onsOf(g2, 47104, 47104 + 20000);
            CHECK(after.size() >= 3 && after[0].note == 72 && near(after[0].pos, 0) && after[1].note == 76, "Logic sync, jump to the top: B's 2-of-2 step (74) is silent in the first pass after the jump (got %d, %d)", after.size() > 1 ? after[0].note : -1, after.size() > 1 ? after[1].note : -1);
        }

        // fuzz: random settings, random block sizes, random STEP 1 / queue / cancel / stop events, both sync modes: notes always alternate,
        // nothing is left sounding after a stop, and every reported swap hands back what was live
        {
            std::mt19937 rng(20261009);
            auto rnd = [&](int n) { return (int) (rng() % (unsigned) n); };
            int swaps = 0, runs = 0;
            for (int iter = 0; iter < 120; ++iter)
            {
                StepSequencer s;
                std::string live0; { StepSequencer t; for (int i = 0, n = 1 + rnd(12); i < n; ++i) { if (rnd(5) == 0) t.addRest(); else t.recordNote(40 + rnd(40), 100); } live0 = t.serialize(); }
                s.deserialize(live0);
                SeqSettings c = st; c.direction = rnd(11); c.pendRepeat = rnd(2); c.loopLen = rnd(7); c.division = rnd(8); c.swing = 50.f + rnd(26); c.seed = rnd(2) ? rnd(9) : 0;
                c.gate = 0.1f + 0.1f * rnd(10); c.prob = 0.5f + 0.1f * rnd(6);
                const bool follow = rnd(3) == 0;
                std::vector<Ev> all; long long t = 0; double ppq = 0; std::string expectLive = live0; bool stopped = false;
                for (int step = 0; step < 40; ++step)
                {
                    const int blk = 1 + rnd(3000);
                    switch (rnd(8))
                    {
                        case 0: s.requestStep1(); break;
                        case 1: { StepSequencer t2; for (int i = 0, n = rnd(10); i < n; ++i) { if (rnd(4) == 0) t2.addRest(); else t2.recordNote(40 + rnd(40), 100); } s.queueSwitch(t2.serialize(), rnd(16)); break; }
                        case 2: s.cancelQueuedSwitch(); break;
                        case 3: stopped = !stopped; break;
                        default: break;
                    }
                    SeqSettings cc = c; if (stopped) { cc.play = false; }
                    auto e = run(s, cc, bpm, sr, 512, blk, follow && !stopped, ppq);
                    // `run` starts the host position at `ppq`; keep it moving so Logic-sync runs are continuous
                    ppq += blk * (bpm / 60.0 / sr);
                    all = cat(all, e, t); t += blk;
                    std::string lv, outg; int slot = -1;
                    if (s.takeSwitch(&lv, outg, slot, false)) { ++swaps; CHECK(outg == expectLive, "fuzz: a reported swap hands back the pattern that was live"); expectLive = lv; }
                    else CHECK(lv == expectLive, "fuzz: the live pattern is unchanged when no swap is reported");
                }
                ++runs;
                int bal = 0; bool okAlt = true; for (auto& x : all) { bal += x.on ? 1 : -1; if (bal < 0 || bal > 1) okAlt = false; }
                CHECK(okAlt, "fuzz run %d: notes alternate on / off", iter);
                // a final stop releases whatever still sounds
                SeqSettings off = c; off.play = false; off.followHost = false; SeqEvent buf[16]; SeqHostInfo h; h.bpm = bpm;
                const int nEv = s.process(sr, 512, h, off, buf, 16); for (int i = 0; i < nEv; ++i) bal += buf[i].on ? 1 : -1;
                CHECK(bal == 0, "fuzz run %d: nothing is left sounding after a stop (balance %d)", iter, bal);
            }
            printf("  (fuzz: %d runs, %d queued swaps carried out)\n", runs, swaps);
            CHECK(swaps > 20, "fuzz: queued swaps were actually exercised (%d)", swaps);
        }
    }

    // ---- T32 (v0.14): RANDOM fills the pattern with random notes and rests ----
    {
        printf("T32 random pattern (v0.14): length, range, scale tones, rest chance, repeatability, the rest of the step stays neutral\n");
        const double sr = 48000, bpm = 120;
        StepSequencer s;
        // length / range / chromatic
        int notes = s.randomize(12, 60, 84, 25, -1, 0, 1234);
        { SeqStep st[StepSequencer::kMaxSteps]; int len, pi; s.snapshot(st, len, pi);
          CHECK(len == 12, "the pattern has the asked length (%d)", len);
          int n = 0; bool inRange = true, neutral = true;
          for (int i = 0; i < len; ++i) if (!st[i].rest) { ++n; if (st[i].note < 60 || st[i].note > 84) inRange = false;
              if (st[i].prob != 100 || st[i].ratchet != 1 || st[i].gate != 0 || st[i].accent || st[i].octChance != 0 || st[i].condB != 1 || st[i].vel != 100) neutral = false; }
          CHECK(n == notes && n >= 1, "the returned note count matches (%d / %d)", n, notes);
          CHECK(inRange, "every note lies in C3..C5 (60..84)");
          CHECK(neutral, "probability, ratchet, gate, accent, octave and condition are left neutral, velocity 100"); }
        // steps past the new length are empty, an older longer pattern is replaced
        fill(s, {60,62,64,65,67,69,71,72,74,76,77,79,81,83,84,86,88,89,91,93});
        s.randomize(6, 60, 84, 25, -1, 0, 5);
        { SeqStep st[StepSequencer::kMaxSteps]; int len, pi; s.snapshot(st, len, pi);
          CHECK(len == 6, "a longer pattern is replaced by the shorter random one (len %d)", len);
          bool clean = true; for (int i = 6; i < StepSequencer::kMaxSteps; ++i) if (!st[i].rest) clean = false;
          CHECK(clean, "nothing is left of the old steps beyond the new length"); }
        // lengths are clamped
        s.randomize(0, 60, 84, 25, -1, 0, 1); CHECK(s.length() == 1, "0 steps asks for 1");
        s.randomize(99, 60, 84, 25, -1, 0, 1); CHECK(s.length() == StepSequencer::kMaxSteps, "99 steps is clamped to 32");
        // scale tones only (every scale, several roots, many seeds)
        bool allInScale = true; int checked = 0;
        for (int scale = 0; scale < StepSequencer::kNumScales; ++scale)
            for (int root : {0, 3, 7, 11})
                for (uint64_t seed = 1; seed <= 6; ++seed)
                {
                    s.randomize(32, 60, 84, 25, scale, root, seed * 7919 + (uint64_t) scale);
                    SeqStep st[StepSequencer::kMaxSteps]; int len, pi; s.snapshot(st, len, pi);
                    for (int i = 0; i < len; ++i) if (!st[i].rest) { ++checked; if (!StepSequencer::inScale(st[i].note, root, scale) || st[i].note < 60 || st[i].note > 84) allInScale = false; }
                }
        CHECK(allInScale && checked > 1000, "with a scale set every note is a tone of it and inside the range (%d notes checked)", checked);
        // the notes spread over the whole range and the scale is not collapsed onto a few tones
        { std::vector<int> seen(128, 0); for (uint64_t seed = 1; seed <= 200; ++seed) { s.randomize(32, 60, 84, 0, -1, 0, seed); SeqStep st[32]; int len, pi; s.snapshot(st, len, pi); for (int i = 0; i < len; ++i) seen[st[i].note]++; }
          int distinct = 0; for (int n = 60; n <= 84; ++n) if (seen[n] > 0) ++distinct;
          CHECK(distinct == 25, "chromatic: all 25 notes of the range come up (%d)", distinct); }
        { std::vector<int> seen(128, 0); for (uint64_t seed = 1; seed <= 200; ++seed) { s.randomize(32, 60, 84, 0, 0 /* first scale */, 0, seed); SeqStep st[32]; int len, pi; s.snapshot(st, len, pi); for (int i = 0; i < len; ++i) seen[st[i].note]++; }
          int distinct = 0; for (int n = 60; n <= 84; ++n) if (seen[n] > 0) ++distinct; int expect = 0; for (int n = 60; n <= 84; ++n) if (StepSequencer::inScale(n, 0, 0)) ++expect;
          CHECK(distinct == expect, "with a scale every tone of the range comes up (%d of %d)", distinct, expect); }
        // rest chance: a per-step chance, so the count varies but averages near the percentage; 0 = no rests, 100 = one note (the guaranteed one)
        { long long rests = 0, total = 0; std::vector<int> positions(32, 0); int differentCounts = 0, prevRests = -1;
          for (uint64_t seed = 1; seed <= 400; ++seed) { s.randomize(32, 60, 84, 25, -1, 0, seed); SeqStep st[32]; int len, pi; s.snapshot(st, len, pi); int r = 0; for (int i = 0; i < len; ++i) if (st[i].rest) { ++r; positions[i]++; } rests += r; total += len; if (r != prevRests) ++differentCounts; prevRests = r; }
          const double frac = (double) rests / (double) total;
          CHECK(frac > 0.22 && frac < 0.28, "about 25 %% of the steps are rests (%.3f)", frac);
          CHECK(differentCounts > 50, "the number of rests differs from press to press (%d changes in 400)", differentCounts);
          int minPos = 1 << 30, maxPos = 0; for (int p : positions) { minPos = std::min(minPos, p); maxPos = std::max(maxPos, p); }
          CHECK(minPos > 40 && maxPos < 160, "rests fall on every step position, not on a fixed pattern (%d..%d of 400)", minPos, maxPos); }
        s.randomize(16, 60, 84, 0, -1, 0, 9);  { SeqStep st[32]; int len, pi; s.snapshot(st, len, pi); bool none = true; for (int i = 0; i < len; ++i) if (st[i].rest) none = false; CHECK(none, "0 %% rests: every step is a note"); }
        notes = s.randomize(16, 60, 84, 100, -1, 0, 9); CHECK(notes == 1, "100 %% rests still leaves one note (%d)", notes);
        { SeqStep st[32]; int len, pi; s.snapshot(st, len, pi); int n = 0; for (int i = 0; i < len; ++i) if (!st[i].rest) ++n; CHECK(n == 1, "...and the pattern holds exactly that one note"); }
        // repeatability
        s.randomize(16, 60, 84, 25, 2, 5, 777); const std::string a = s.serialize();
        s.randomize(16, 60, 84, 25, 2, 5, 777); CHECK(s.serialize() == a, "the same seed gives the same pattern");
        s.randomize(16, 60, 84, 25, 2, 5, 778); CHECK(s.serialize() != a, "another seed gives another pattern");
        // the notes do not depend on where the rests fall (same seed, different rest chance, same note at every step that is a note in both)
        { StepSequencer x, y; x.randomize(32, 60, 84, 10, -1, 0, 42); y.randomize(32, 60, 84, 60, -1, 0, 42); SeqStep sx[32], sy[32]; int lx, ly, p; x.snapshot(sx, lx, p); y.snapshot(sy, ly, p);
          bool same = true; for (int i = 0; i < 32; ++i) if (!sx[i].rest && !sy[i].rest && sx[i].note != sy[i].note) same = false; CHECK(same, "the note drawn for a step does not depend on the rest chance"); }
        // saving: the random pattern survives serialize / deserialize unchanged
        { StepSequencer x; x.randomize(20, 48, 72, 30, 5, 2, 31337); StepSequencer y; y.deserialize(x.serialize()); CHECK(y.serialize() == x.serialize() && y.length() == 20, "a random pattern saves and loads unchanged"); }
        // it plays: on / off alternate, a note is heard, nothing stays on after a stop, and replacing the pattern while it sounds leaves nothing stuck
        { StepSequencer x; SeqSettings st; st.play = true; st.division = 2; st.gate = 0.5f; st.scale = 0; st.root = 0;
          x.randomize(8, 60, 84, 25, 0, 0, 99);
          auto e = run(x, st, bpm, sr, 512, 96000, false);
          int bal = 0; bool okAlt = !e.empty(), inScaleOk = true; for (auto& v : e) { bal += v.on ? 1 : -1; if (bal < 0 || bal > 1) okAlt = false; if (v.on && !StepSequencer::inScale(v.note, 0, 0)) inScaleOk = false; }
          CHECK(okAlt, "a random pattern plays: notes alternate on / off");
          CHECK(inScaleOk, "...and every sounding note is in the scale");
          // replace while playing, several times, then stop
          int total = bal;
          for (int rep = 0; rep < 20; ++rep)
          {
              x.randomize(1 + rep % 12, 60, 84, 25, -1, 0, 1000 + rep);
              auto e2 = run(x, st, bpm, sr, 256, 3000 + 700 * rep, false);
              for (auto& v : e2) { total += v.on ? 1 : -1; CHECK(total >= 0 && total <= 1, "replacing the pattern while it plays: notes still alternate (balance %d)", total); if (total < 0 || total > 1) break; }
          }
          SeqSettings off = st; off.play = false; SeqEvent buf[16]; SeqHostInfo h; h.bpm = bpm;
          const int nEv = x.process(sr, 512, h, off, buf, 16); for (int i = 0; i < nEv; ++i) total += buf[i].on ? 1 : -1;
          CHECK(total == 0, "nothing is left sounding after a stop (%d)", total); }
    }

    // ---- T33 (v0.16): slot chaining ----
    {
        printf("T33 slot chaining (v0.16): N passes per slot, then the next slot that holds a pattern, wrapping round\n");
        const double sr = 48000, bpm = 120;
        SeqSettings st; st.play = true; st.division = 2; st.gate = 0.5f; // 1/16 = 6000 samples per step
        const long long step = 6000;
        auto pat = [](std::initializer_list<int> notes) { StepSequencer t; fill(t, notes); return t.serialize(); };
        const std::string A = pat({60, 62, 64, 65, 67, 69}), B = pat({72, 74, 76, 77, 79, 81, 83}), C = pat({50, 52, 54});
        auto setup = [&](StepSequencer& q, const std::string& live, std::initializer_list<std::pair<int, std::string>> others, int liveSlot, bool chainOn) {
            q.deserialize(live);
            std::string texts[16]; for (auto& o : others) texts[o.first] = o.second;
            q.setChainBank(texts, liveSlot); q.setChain(chainOn);
        };
        // the events a chain should make: each segment is a fresh run of that pattern for `passes` passes (a pass = `period` steps)
        struct Seg { const std::string* pat; int passes; };
        auto expected = [&](const SeqSettings& c, const std::vector<Seg>& plan, long long total) {
            std::vector<Ev> out; long long at = 0;
            for (size_t i = 0; at < total; i = (i + 1) % plan.size())
            {
                StepSequencer f; f.deserialize(*plan[i].pat);
                const int len = f.length(); const int loop = c.loopLen <= 0 ? len : std::max(1, std::min(c.loopLen, len));
                const long long dur = plan[i].passes * StepSequencer::passPeriod(loop, c.direction, c.pendRepeat) * step;
                auto r = run(f, c, bpm, sr, 512, dur, false);
                for (auto& x : r) if (x.on) out.push_back({x.pos + at, true, x.note, x.vel});
                at += dur;
            }
            return out;
        };
        auto onsBefore = [](const std::vector<Ev>& e, long long to) { std::vector<Ev> v; for (auto& x : e) if (x.on && x.pos < to) v.push_back(x); return v; };
        auto samePos = [](const std::vector<Ev>& a, const std::vector<Ev>& b) {
            if (a.size() != b.size()) return false;
            for (size_t i = 0; i < a.size(); ++i) if (std::llabs(a[i].pos - b[i].pos) > 1 || a[i].note != b[i].note) return false;
            return true;
        };
        auto balancedEv = [](const std::vector<Ev>& e) { int bal = 0; for (auto& x : e) { bal += x.on ? 1 : -1; if (bal < 0 || bal > 1) return false; } return true; };

        // the basic walk: slot 1 (A) x2, slot 2 (B) x1, slot 5 (C) x3, then round again; slots 3 and 4 are empty and skipped
        {
            SeqSettings c = st; c.seed = 5;
            const long long total = (12 + 7 + 9) * step * 3;
            StepSequencer a; setup(a, A, {{1, B}, {4, C}}, 0, true); a.setChainRepeat(0, 2); a.setChainRepeat(1, 1); a.setChainRepeat(4, 3);
            auto all = run(a, c, bpm, sr, 512, total + 500, false); // (a little past the last pass start, so the swap back to A has happened)
            CHECK(samePos(onsBefore(all, total), onsBefore(expected(c, {{&A, 2}, {&B, 1}, {&C, 3}}, total), total)), "A x2, B x1, C x3, then A again: the notes are those of a fresh run of each pattern, to the sample");
            CHECK(balancedEv(all), "chain: notes alternate on / off");
            std::string live, texts[16]; int slot = -1;
            const bool got = a.takeSwitchAll(&live, texts, slot, false);
            CHECK(got && slot == 0 && live == A, "after 3 whole cycles slot 1 is live again (slot %d)", slot);
            CHECK(texts[1] == B && texts[4] == C && texts[0].empty() && texts[2].empty() && texts[3].empty(), "the other slots come back with their own patterns");
            CHECK(!a.takeSwitchAll(&live, texts, slot, false), "...and the swap is reported once");
            // stopped in the middle of C
            StepSequencer m; setup(m, A, {{1, B}, {4, C}}, 0, true); m.setChainRepeat(0, 2); m.setChainRepeat(1, 1); m.setChainRepeat(4, 3);
            run(m, c, bpm, sr, 512, (12 + 7) * step + 3000, false);
            CHECK(m.chainLiveSlot() == 4 && m.takeSwitchAll(&live, texts, slot, false) && slot == 4 && live == C && texts[0] == A && texts[1] == B, "in the middle of C's first pass slot 5 is live, A and B are back in the bank");
        }

        // every direction, loop 4, probability and a fixed seed: still exactly a fresh run of each pattern
        {
            struct Case { int dir; bool rep; const char* name; };
            for (const Case cs : {Case{0, false, "forward"}, Case{1, false, "backward"}, Case{2, false, "pendulum"}, Case{2, true, "pendulum ends x2"}, Case{3, false, "random"}})
            {
                SeqSettings c = st; c.direction = cs.dir; c.pendRepeat = cs.rep; c.loopLen = 4; c.seed = 7; c.prob = 0.85f;
                const long long total = 600000;
                StepSequencer a; setup(a, A, {{3, B}, {9, C}}, 0, true); a.setChainRepeat(0, 3); a.setChainRepeat(3, 2); a.setChainRepeat(9, 1);
                auto all = run(a, c, bpm, sr, 512, total, false);
                CHECK(samePos(onsBefore(all, total), onsBefore(expected(c, {{&A, 3}, {&B, 2}, {&C, 1}}, total), total)), "%s, loop 4: A x3, B x2, C x1 play exactly like fresh runs", cs.name);
                CHECK(balancedEv(all), "%s: notes alternate", cs.name);
            }
            // block size does not matter
            std::vector<Ev> ref; SeqSettings c = st; c.loopLen = 4; c.seed = 3; c.swing = 60.f;
            for (int blk : {512, 64, 997, 4096})
            {
                StepSequencer a; setup(a, A, {{1, B}, {2, C}}, 0, true); a.setChainRepeat(0, 2); a.setChainRepeat(1, 2);
                auto all = run(a, c, bpm, sr, blk, 300000, false);
                if (ref.empty()) ref = all; else CHECK(sameEv(ref, all), "chain: same events at block size %d", blk);
            }
        }

        // CHAIN off (the default): nothing ever moves; with only one slot filled, CHAIN on changes nothing either
        {
            SeqSettings c = st; c.seed = 5;
            StepSequencer base; base.deserialize(A); auto br = run(base, c, bpm, sr, 512, 400000, false);
            StepSequencer off; setup(off, A, {{1, B}}, 0, false); auto fr = run(off, c, bpm, sr, 512, 400000, false);
            CHECK(sameEv(br, fr) && !off.switchPending() && off.chainLiveSlot() == 0, "CHAIN off: the live pattern just loops, whatever the bank holds");
            StepSequencer one; setup(one, A, {}, 0, true); one.setChainRepeat(0, 2); auto orr = run(one, c, bpm, sr, 512, 400000, false);
            CHECK(sameEv(br, orr) && !one.switchPending(), "CHAIN on with a single filled slot: it keeps looping, nothing is swapped");
            // an empty live pattern does not run at all; the chain does nothing
            StepSequencer emp; setup(emp, std::string(), {{1, B}}, 0, true); auto er = run(emp, c, bpm, sr, 512, 100000, false);
            CHECK(er.empty() && !emp.switchPending(), "an empty live slot is silent and the chain does not start it");
        }

        // switched on in the middle of a pass: counting starts at the next pass start, so A (count 2) plays 3 passes in all
        {
            SeqSettings c = st; c.seed = 5;
            StepSequencer a; setup(a, A, {{1, B}}, 0, false); a.setChainRepeat(0, 2); a.setChainRepeat(1, 1);
            auto p1 = run(a, c, bpm, sr, 512, 13000, false); a.setChain(true);
            auto p2 = run(a, c, bpm, sr, 512, 200000 - 13000, false);
            auto all = cat(p1, p2, 13000);
            auto ons = onsBefore(all, 200000);
            // B starts after 3 passes of A = 18 steps
            long long firstB = -1; for (auto& x : ons) if (x.note >= 72) { firstB = x.pos; break; }
            CHECK(near(firstB, 18 * step), "CHAIN switched on inside A's first pass: A plays 3 passes in all, B starts at %lld (got %lld)", 18 * step, firstB);
        }

        // holdChain: no advance while the hold is on; it catches up at the next pass start after the release
        {
            SeqSettings c = st; c.seed = 5;
            StepSequencer a; setup(a, A, {{1, B}}, 0, true); a.setChainRepeat(0, 1); a.setChainRepeat(1, 1);
            a.holdChain(true);
            auto p1 = run(a, c, bpm, sr, 512, 5 * 6 * step + 1000, false); // five whole passes and a bit
            CHECK(!a.switchPending() && a.chainLiveSlot() == 0, "hold on: the chain does not advance, however many passes end");
            bool anyB = false; for (auto& x : p1) if (x.on && x.note >= 72) anyB = true;
            CHECK(!anyB, "...and only A is heard");
            a.holdChain(false);
            auto p2 = run(a, c, bpm, sr, 512, 40000, false);
            long long firstB = -1; for (auto& x : p2) if (x.on && x.note >= 72) { firstB = x.pos; break; }
            const long long expectAt = 6 * step * 6 - (5 * 6 * step + 1000); // the 6th pass start after the release
            CHECK(near(firstB, expectAt), "hold released: B starts at the next pass start (%lld), got %lld", expectAt, firstB);
        }

        // a queued switch (AT LOOP END) wins over the chain at the same pass start, and the chain counts the new pattern from there
        {
            SeqSettings c = st; c.seed = 5;
            const long long total = 600000;
            StepSequencer a; setup(a, A, {{1, B}, {2, C}}, 0, true); a.setChainRepeat(0, 5); a.setChainRepeat(1, 2); a.setChainRepeat(2, 2);
            auto p1 = run(a, c, bpm, sr, 512, 85000, false); // (inside A's third pass: two passes have been counted)
            CHECK(a.queueSwitch(C, 2), "set-up: queue slot 3 (C) inside A's third pass");
            auto p2 = run(a, c, bpm, sr, 512, total - 85000, false);
            auto all = cat(p1, p2, 85000);
            // A plays 3 passes (the third ends at 108000 and the queue wins), then C x2 (its own count, from zero), then the chain goes on from
            // slot 3 to the next filled slot after it: A x5, B x2, C x2, ...
            std::vector<Ev> want; long long at = 0;
            auto add = [&](const std::string& pt, int passes) { StepSequencer f; f.deserialize(pt); auto r = run(f, c, bpm, sr, 512, passes * f.length() * step, false); for (auto& x : r) if (x.on) want.push_back({x.pos + at, true, x.note, 0}); at += passes * f.length() * step; };
            add(A, 3); add(C, 2);
            while (at < total) { add(A, 5); add(B, 2); add(C, 2); }
            CHECK(samePos(onsBefore(all, total), onsBefore(want, total)), "queue + chain: A x3, the queued C x2 (counted from zero, not from A's count), then A x5, B x2, C x2, ...");
        }

        // CHAIN switched off and on again: the count starts over at the next pass start
        {
            SeqSettings c = st; c.seed = 5;
            StepSequencer a; setup(a, A, {{1, B}}, 0, true); a.setChainRepeat(0, 2); a.setChainRepeat(1, 2);
            auto p1 = run(a, c, bpm, sr, 512, 40000, false); a.setChain(false);
            auto p2 = run(a, c, bpm, sr, 512, 40000, false); a.setChain(true);
            auto p3 = run(a, c, bpm, sr, 512, 200000, false);
            auto all = cat(cat(p1, p2, 40000), p3, 80000);
            long long firstB = -1; for (auto& x : all) if (x.on && x.note >= 72) { firstB = x.pos; break; }
            CHECK(near(firstB, 180000), "off for a pass and on again at 80000 (inside a pass): the count restarts at the next pass start (108000), so B comes in at 180000 (got %lld)", firstB);
        }

        // STEP 1 (RETRIG) and restart() (an immediate slot switch) start the pattern over, and the chain counts its passes from there
        {
            SeqSettings c = st; c.seed = 5;
            StepSequencer a; setup(a, A, {{1, B}}, 0, true); a.setChainRepeat(0, 2); a.setChainRepeat(1, 2);
            auto p1 = run(a, c, bpm, sr, 500, 40000, false); // one pass has ended (36000): the count is 1
            a.requestStep1(); // acts at the next step start (42000)
            auto p2 = run(a, c, bpm, sr, 500, 200000, false);
            auto all = cat(p1, p2, 40000);
            long long firstB = -1; for (auto& x : all) if (x.on && x.note >= 72) { firstB = x.pos; break; }
            CHECK(near(firstB, 42000 + 2 * 6 * step), "STEP 1 at 42000: A plays 2 passes counted from there, B comes in at %lld (got %lld)", 42000 + 2 * 6 * step, firstB);
            StepSequencer r; setup(r, A, {{1, B}}, 0, true); r.setChainRepeat(0, 2); r.setChainRepeat(1, 2);
            auto q1 = run(r, c, bpm, sr, 500, 40000, false);
            r.restart(); // what an immediate slot switch does
            auto q2 = run(r, c, bpm, sr, 500, 200000, false);
            auto all2 = cat(q1, q2, 40000);
            long long firstB2 = -1; for (auto& x : all2) if (x.on && x.note >= 72) { firstB2 = x.pos; break; }
            CHECK(near(firstB2, 40000 + 2 * 6 * step), "restart() at 40000: the pattern starts over and A plays 2 passes from there, B comes in at %lld (got %lld)", 40000 + 2 * 6 * step, firstB2);
        }

        // Logic sync: the same chain; and a Logic cycle (the host jumps back to the top every 4 beats) keeps the count, so every cycle is the same
        {
            SeqSettings c = st; c.loopLen = 4; c.seed = 3;
            const long long cyc = 96000; // 4 beats
            StepSequencer a; setup(a, A, {{1, B}}, 0, true); a.setChainRepeat(0, 2); a.setChainRepeat(1, 2);
            auto e = run(a, c, bpm, sr, 500, 2 * cyc, true, 0.0, {{cyc, 0.0}});
            auto c1 = onsBefore(e, cyc); std::vector<Ev> c2; for (auto& x : e) if (x.on && x.pos >= cyc) c2.push_back({x.pos - cyc, true, x.note, x.vel});
            CHECK(!c1.empty() && samePos(c1, c2), "Logic sync, a 4-beat cycle that is 4 passes long (A x2, B x2): the second cycle is exactly like the first (the chain count survives the jump)");
            CHECK(samePos(c1, onsBefore(expected(c, {{&A, 2}, {&B, 2}}, cyc), cyc)), "...and the first cycle is A x2 then B x2");
            // the same chain in Free sync from step 1 is the same notes as Logic sync from bar 1
            StepSequencer f; setup(f, A, {{1, B}}, 0, true); f.setChainRepeat(0, 2); f.setChainRepeat(1, 2);
            auto fr = run(f, c, bpm, sr, 500, cyc, false);
            CHECK(samePos(onsBefore(fr, cyc), c1), "Logic sync from the top of the bar plays the same chain as Free sync");
        }

        // fuzz: random settings, block sizes and events (bank changes, slot switches, CHAIN on / off, counts, STEP 1, queue, cancel, stop), both
        // sync modes. Notes always alternate, nothing sounds after a stop, and the patterns are only ever moved between slots: after every
        // collection the 16 slot texts are the same multiset as the model's
        {
            std::mt19937 rng(20261010);
            auto rnd = [&](int n) { return (int) (rng() % (unsigned) n); };
            auto randPat = [&]() { if (rnd(4) == 0) return std::string(); StepSequencer t; for (int i = 0, n = 1 + rnd(12); i < n; ++i) { if (rnd(5) == 0) t.addRest(); else t.recordNote(30 + rnd(50), 100); } return t.serialize(); };
            int runs = 0, chainSwaps = 0, collects = 0;
            for (int iter = 0; iter < 150; ++iter)
            {
                StepSequencer s;
                std::vector<std::string> model(16); for (auto& m : model) m = randPat();
                if (model[0].empty()) model[0] = pat({60, 62});
                int cur = 0; s.deserialize(model[0]); { std::string tx[16]; for (int i = 0; i < 16; ++i) tx[i] = model[i]; s.setChainBank(tx, cur); }
                for (int i = 0; i < 16; ++i) s.setChainRepeat(i, 1 + rnd(4));
                s.setChain(rnd(4) != 0);
                SeqSettings c = st; c.direction = rnd(11); c.pendRepeat = rnd(2); c.loopLen = rnd(7); c.division = rnd(8); c.swing = 50.f + rnd(26); c.seed = rnd(2) ? rnd(9) : 0;
                c.gate = 0.1f + 0.1f * rnd(10); c.prob = 0.5f + 0.1f * rnd(6);
                const bool follow = rnd(3) == 0;
                std::vector<Ev> all; long long t = 0; double ppq = 0; bool stopped = false;
                auto sortedAll = [](std::vector<std::string> v) { std::sort(v.begin(), v.end()); return v; };
                // collect what the audio thread did: patterns must only have moved
                auto collect = [&]() {
                    std::string lv, tx[16]; int ns = cur;
                    const bool sw = s.takeSwitchAll(&lv, tx, ns, false);
                    if (sw)
                    {
                        std::vector<std::string> now(16); for (int i = 0; i < 16; ++i) now[i] = tx[i]; now[ns] = lv;
                        CHECK(sortedAll(now) == sortedAll(model), "fuzz %d: after swaps the 16 patterns are the same set as before (nothing lost or duplicated)", iter);
                        model = now; cur = ns; ++collects;
                    }
                    else CHECK(lv == model[cur], "fuzz %d: no swap reported, the live pattern is unchanged", iter);
                    return sw;
                };
                for (int stepNo = 0; stepNo < 40; ++stepNo)
                {
                    const int blk = 1 + rnd(4000);
                    switch (rnd(12))
                    {
                        case 0: // a change of the bank, the way the processor does it: hold, collect, change, push, release
                        {
                            s.holdChain(true); collect();
                            const int j = rnd(16);
                            if (j != cur) { model[j] = randPat(); s.replaceQueued(j, model[j]); }
                            std::string tx[16]; for (int i = 0; i < 16; ++i) tx[i] = model[i]; s.setChainBank(tx, cur);
                            s.holdChain(false); break;
                        }
                        case 1: // selecting a slot at once (selectPatternSlot)
                        {
                            s.holdChain(true); collect();
                            const int j = rnd(16); std::string lv; { std::string tx[16]; int ns = cur; s.takeSwitchAll(&lv, tx, ns, true); }
                            model[cur] = lv;
                            if (j != cur) { cur = j; s.deserialize(model[j]); s.restart(); }
                            std::string tx[16]; for (int i = 0; i < 16; ++i) tx[i] = model[i]; s.setChainBank(tx, cur);
                            s.holdChain(false); break;
                        }
                        case 2: s.setChain(rnd(2) != 0); break;
                        case 3: s.setChainRepeat(rnd(16), 1 + rnd(5)); break;
                        case 4: s.requestStep1(); break;
                        case 5: { s.holdChain(true); collect(); const int j = rnd(16); if (j != cur && s.queueSwitch(model[j], j)) {} s.holdChain(false); break; }
                        case 6: s.cancelQueuedSwitch(); break;
                        case 7: stopped = !stopped; break;
                        default: break;
                    }
                    SeqSettings cc = c; if (stopped) cc.play = false;
                    auto e = run(s, cc, bpm, sr, 512, blk, follow && !stopped, ppq);
                    ppq += blk * (bpm / 60.0 / sr);
                    all = cat(all, e, t); t += blk;
                    if (s.switchPending()) { const int before = cur; collect(); if (cur != before) ++chainSwaps; }
                }
                ++runs;
                int bal = 0; bool okAlt = true; for (auto& x : all) { bal += x.on ? 1 : -1; if (bal < 0 || bal > 1) okAlt = false; }
                CHECK(okAlt, "chain fuzz run %d: notes alternate on / off", iter);
                SeqSettings off = c; off.play = false; off.followHost = false; SeqEvent buf[16]; SeqHostInfo h; h.bpm = bpm;
                const int nEv = s.process(sr, 512, h, off, buf, 16); for (int i = 0; i < nEv; ++i) bal += buf[i].on ? 1 : -1;
                CHECK(bal == 0, "chain fuzz run %d: nothing is left sounding after a stop (balance %d)", iter, bal);
            }
            printf("  (fuzz: %d runs, %d collections, %d slot changes seen)\n", runs, collects, chainSwaps);
            CHECK(collects > 100, "chain fuzz: swaps were actually exercised (%d)", collects);
        }
    }

    printf("T34 new step orders (v0.29): drunk walk, random no-repeat, chance mix\n");
    {
        auto idxOf = [](long long k, int L, int dir, uint32_t seed, const ChanceSettings* ch) { return StepSequencer::stepIndexFor(k, L, dir, false, 1, seed, ch); };
        // (a) the same steps as the recorded output of Unofficial Dub Stab Plaits, for the same SEED and loop length (data only, see direction_golden.h)
        int cases = 0; long compared = 0;
        for (const auto& g : kDirectionGolden)
        {
            ChanceSettings ch; for (int q = 0; q < 6; ++q) ch.weight[q] = g.w[q]; ch.runMin = g.runMin; ch.runMax = g.runMax;
            const int N = (int) std::string(g.steps).size(); int bad = 0, first = -1;
            for (int n = 0; n < N; ++n)
            {
                const char c = g.steps[n]; const int want = c <= '9' ? c - '0' : 10 + (c - 'a');
                if (idxOf(n, g.loop, g.dir, (uint32_t) g.seed, &ch) != want) { if (!bad) first = n; ++bad; }
            }
            CHECK(bad == 0, "golden: direction %d seed %d loop %d: %d of %d steps differ (first at %d)", g.dir, g.seed, g.loop, bad, N, first);
            ++cases; compared += N;
        }
        printf("  (golden: %d cases, %ld steps compared)\n", cases, compared);
        CHECK(cases >= 70, "golden data present (%d cases)", cases);

        // (b) random no-repeat: every round of L steps visits every step exactly once
        for (int L = 2; L <= 32; ++L)
            for (uint32_t seed = 1; seed <= 12; ++seed)
                for (int round = 0; round < 12; ++round)
                {
                    unsigned long long seen = 0;
                    for (int j = 0; j < L; ++j) seen |= 1ULL << idxOf((long long) round * L + j, L, 9, seed, nullptr);
                    CHECK(seen == ((1ULL << L) - 1), "no-repeat: round %d (loop %d seed %u) does not visit every step once", round, L, seed);
                }
        // (c) drunk walk: inside a 256-step stretch every move is one step left, one right or stay
        for (int L : {3, 8, 16, 32})
            for (uint32_t seed : {1u, 2u, 50u, 99u})
                for (long long n = 1; n < 700; ++n)
                {
                    if (n % 256 == 0) continue; // a new stretch starts from a fresh position
                    const int d = (idxOf(n, L, 8, seed, nullptr) - idxOf(n - 1, L, 8, seed, nullptr) + L) % L;
                    CHECK(d == 0 || d == 1 || d == L - 1, "drunk: jump of %d at step %lld (loop %d seed %u)", d, n, L, seed);
                }
        // (d) chance mix with a single weighted order plays only that order
        {
            ChanceSettings f; for (int& w : f.weight) w = 0; f.weight[ChanceSettings::Forward] = 100;
            ChanceSettings b = f; b.weight[0] = 0; b.weight[ChanceSettings::Backward] = 70;
            ChanceSettings none; for (int& w : none.weight) w = 0; // no weights at all: forward
            for (long long n = 1; n < 255; ++n)
            {
                CHECK(idxOf(n, 11, 10, 3, &f) == (idxOf(n - 1, 11, 10, 3, &f) + 1) % 11, "chance: forward-only run broke at step %lld", n);
                CHECK(idxOf(n, 11, 10, 3, &b) == (idxOf(n - 1, 11, 10, 3, &b) + 10) % 11, "chance: backward-only run broke at step %lld", n);
                CHECK(idxOf(n, 11, 10, 3, &none) == (idxOf(n - 1, 11, 10, 3, &none) + 1) % 11, "chance: all weights 0 must play forward (step %lld)", n);
            }
        }
        // (e) always inside the loop, a negative counter counts as 0, loop of 1 is step 0, the older orders are not touched by the new arguments
        {
            const ChanceSettings ch;
            for (int dir = 8; dir <= 10; ++dir)
            {
                for (int L : {1, 2, 5, 32}) for (long long n = -3; n < 300; ++n) { const int s = idxOf(n, L, dir, 9, &ch); CHECK(s >= 0 && s < L, "order %d out of range", dir); }
                CHECK(idxOf(-7, 12, dir, 4, &ch) == idxOf(0, 12, dir, 4, &ch), "order %d: negative counter must count as 0", dir);
                CHECK(idxOf(5, 1, dir, 4, &ch) == 0, "order %d: loop of 1", dir);
            }
            for (long long k = -9; k < 60; ++k) for (int d = 0; d < 4; ++d)
                CHECK(StepSequencer::stepIndexFor(k, 9, d, d == 2, 12345) == StepSequencer::stepIndexFor(k, 9, d, d == 2, 12345, 77, &ch), "older order %d changed by the new arguments", d);
            CHECK(StepSequencer::kNumDirections == 11 && std::string(StepSequencer::directionName(3)) == "Random" && std::string(StepSequencer::directionName(8)) == "Drunk walk" && std::string(StepSequencer::directionName(10)) == "Chance mix", "direction list");
            for (int L : {1, 2, 9, 32}) for (int d = 4; d <= 10; ++d)
                CHECK(StepSequencer::passPeriod(L, d, true) == L && StepSequencer::passIndex(3LL * L, L, d, true) == 3 && StepSequencer::passIndex(3LL * L + L - 1, L, d, true) == 3, "a pass of every order added since v0.29 is the loop length");
        }
        // (f) through the sequencer: the notes are the orders' steps, whatever the block size, and a given SEED plays the same notes in every Logic cycle pass
        {
            std::vector<int> pat; for (int i = 0; i < 32; ++i) pat.push_back(60 + i);
            for (int dir = 8; dir <= 10; ++dir)
                for (int L : {7, 16, 32})
                {
                    SeqSettings d = st; d.direction = dir; d.seed = 5; d.loopLen = L; d.chance.weight[3] = 30; d.chance.weight[5] = 30;
                    StepSequencer a, b; fill(a, {}); a.clear(); for (int n : pat) a.recordNote(n, 100); b.clear(); for (int n : pat) b.recordNote(n, 100);
                    const long long steps = 300;
                    const auto na = onNotes(run(a, d, bpm, sr, 512, steps * step16, false));
                    const auto nb = onNotes(run(b, d, bpm, sr, 77, steps * step16, false));
                    CHECK(na == nb, "order %d loop %d: block size changes the notes", dir, L);
                    bool match = (long long) na.size() == steps;
                    for (long long n = 0; n < steps && match; ++n) match = na[(size_t) n] == 60 + idxOf(n, L, dir, 5, &d.chance);
                    CHECK(match, "order %d loop %d: the sequencer does not play the order's steps (%zu notes)", dir, L, na.size());
                }
            // Logic cycle: pass 1, jump back to the bar start, pass 2. SEED 5 = the same notes both times; SEED off = fresh notes each pass.
            for (int dir = 8; dir <= 10; ++dir)
            {
                const int L = 32; const long long pass = 32 * step16; // 32 steps = 8 quarter notes = 2 bars at 4/4
                SeqSettings d = st; d.direction = dir; d.loopLen = L; d.seed = 5;
                StepSequencer a; a.clear(); for (int n : pat) a.recordNote(n, 100);
                const auto all = onNotes(run(a, d, bpm, sr, 500, 2 * pass, true, 0.0, {{pass, 0.0}}));
                const std::vector<int> p1(all.begin(), all.begin() + 32), p2(all.begin() + 32, all.end());
                CHECK(all.size() == 64 && p1 == p2, "order %d: SEED 5 must play the same notes in every pass of a Logic cycle", dir);
                d.seed = 0; StepSequencer z; z.clear(); for (int n : pat) z.recordNote(n, 100);
                const auto fresh = onNotes(run(z, d, bpm, sr, 500, 2 * pass, true, 0.0, {{pass, 0.0}}));
                CHECK(fresh.size() == 64 && std::vector<int>(fresh.begin(), fresh.begin() + 32) != std::vector<int>(fresh.begin() + 32, fresh.end()), "order %d: SEED off must give fresh notes each pass", dir);
            }
        }
    }

    // ================================ v0.30: Converge, Diverge, Converge & Diverge, Page Jump; the re-ordered Order menu ================================
    printf("T35 Order menu of 11 (v0.30): Converge, Diverge, Converge & Diverge, Page Jump; the old orders keep their sound\n");
    {
        auto at = [](long long k, int L, int dir, uint32_t seed = 5) { return StepSequencer::stepIndexFor(k, L, dir, false, 1, seed, nullptr); };
        auto seqOf = [&](int L, int dir, long long from, long long count, uint32_t seed = 5) { std::string r; for (long long k = from; k < from + count; ++k) r += (r.empty() ? "" : " ") + std::to_string(at(k, L, dir, seed) + 1); return r; };
        // (a) the sequences from the brief (steps numbered from 1)
        CHECK(seqOf(8, 4, 0, 8) == "1 8 2 7 3 6 4 5", "converge, 8: %s", seqOf(8, 4, 0, 8).c_str());
        CHECK(seqOf(5, 4, 0, 5) == "1 5 2 4 3", "converge, 5: %s", seqOf(5, 4, 0, 5).c_str());
        CHECK(seqOf(4, 4, 0, 4) == "1 4 2 3", "converge, 4");
        CHECK(seqOf(8, 5, 0, 8) == "5 4 6 3 7 2 8 1", "diverge, 8: %s", seqOf(8, 5, 0, 8).c_str());
        CHECK(seqOf(5, 5, 0, 5) == "3 4 2 5 1", "diverge, 5: %s", seqOf(5, 5, 0, 5).c_str());
        CHECK(seqOf(4, 5, 0, 4) == "3 2 4 1", "diverge, 4 (the converge pass 1 4 2 3 backwards): %s", seqOf(4, 5, 0, 4).c_str());
        CHECK(seqOf(4, 6, 0, 12) == "1 4 2 3 3 2 4 1 1 4 2 3", "converge & diverge, 4: %s", seqOf(4, 6, 0, 12).c_str());
        CHECK(seqOf(8, 6, 0, 16) == "1 8 2 7 3 6 4 5 5 4 6 3 7 2 8 1", "converge & diverge, 8: %s", seqOf(8, 6, 0, 16).c_str());
        CHECK(seqOf(5, 6, 0, 10) == "1 5 2 4 3 3 4 2 5 1", "converge & diverge, 5: %s", seqOf(5, 6, 0, 10).c_str());
        // diverge really is converge played backwards
        for (int L = 1; L <= 32; ++L) for (int m = 0; m < L; ++m) CHECK(at(m, L, 5) == at(L - 1 - m, L, 4), "diverge is converge backwards (loop %d)", L);
        // (b) inside 1..L for every loop length, every order, negative counters (count-in before bar 1) and large ones; seeds 1..99
        for (int dir = 0; dir < StepSequencer::kNumDirections; ++dir)
            for (int L = 1; L <= 32; ++L)
                for (uint32_t seed : {1u, 5u, 99u})
                    for (long long k : {-1000LL, -257LL, -33LL, -32LL, -17LL, -9LL, -8LL, -7LL, -2LL, -1LL, 0LL, 1LL, 7LL, 8LL, 31LL, 32LL, 33LL, 255LL, 256LL, 257LL, 100000LL, 1000001LL})
                    {
                        const int v = StepSequencer::stepIndexFor(k, L, dir, (k & 1) != 0, 99, seed, nullptr);
                        CHECK(v >= 0 && v < L, "order %d loop %d seed %u k=%lld gave %d (outside 0..L-1)", dir, L, seed, k, v);
                    }
        for (int dir = 0; dir < StepSequencer::kNumDirections; ++dir) // (every counter in a stretch, negative too)
            for (int L : {2, 3, 7, 8, 9, 15, 16, 17, 24, 25, 31, 32})
                for (long long k = -150; k < 150; ++k) { const int v = at(k, L, dir, 7); CHECK(v >= 0 && v < L, "order %d loop %d k=%lld outside 0..L-1", dir, L, k); }
        // (c) Converge, Diverge and Converge & Diverge visit every step exactly once per pass, from any starting counter (also before bar 1)
        for (int dir = 4; dir <= 6; ++dir)
            for (int L = 1; L <= 32; ++L)
                for (long long start : {-96LL, -64LL, -32LL, -L * 1LL, 0LL, 32LL, 5LL * L})
                {
                    // a pass starts at every multiple of L
                    const long long from = (start >= 0 ? start : start) - (((start % L) + L) % L);
                    unsigned long long seen = 0;
                    for (int j = 0; j < L; ++j) seen |= 1ULL << at(from + j, L, dir);
                    CHECK(seen == ((1ULL << L) - 1), "order %d loop %d: the pass at %lld does not visit every step once", dir, L, from);
                }
        // (d) Converge & Diverge: odd passes are the even passes backwards, and passes before bar 1 follow the same rhythm (pass -1 is a diverge pass)
        for (int L : {4, 5, 8, 13, 32})
            for (long long pass = -4; pass < 4; ++pass)
                for (int m = 0; m < L; ++m)
                    CHECK(at(pass * L + m, L, 6) == ((pass % 2 == 0) ? at(m, L, 4) : at(m, L, 5)), "converge & diverge: pass %lld step %d (loop %d)", pass, m, L);
        // (e) Page Jump
        for (int L : {1, 5, 8}) for (long long k = -40; k < 80; ++k) CHECK(at(k, L, 7) == (int) (((k % L) + L) % L), "page jump with a loop of %d (one page) plays forwards (k=%lld)", L, k);
        for (int L : {9, 12, 16, 17, 20, 24, 25, 32})
            for (uint32_t seed : {1u, 2u, 77u})
                for (long long visit = -6; visit < 60; ++visit)
                {
                    const int pages = (L + 7) / 8;
                    const int first = at(visit * 8, L, 7, seed);
                    CHECK(first % 8 == 0 && first / 8 < pages, "page jump loop %d: a page must start on a multiple of 8 and exist (visit %lld got %d)", L, visit, first);
                    const int start = first, plen = std::min(8, L - start);
                    for (int o = 0; o < 8; ++o) CHECK(at(visit * 8 + o, L, 7, seed) == start + o % plen, "page jump loop %d visit %lld offset %d: a page plays forwards (round within its own length if short)", L, visit, o);
                }
        { // all pages come up, the same page can come up twice in a row, and the same seed gives the same jumps
            bool seenPage[4] = {false, false, false, false}, repeat = false; int prev = -1;
            for (long long v = 0; v < 400; ++v) { const int pg = at(v * 8, 32, 7, 3) / 8; seenPage[pg] = true; if (pg == prev) repeat = true; prev = pg; }
            CHECK(seenPage[0] && seenPage[1] && seenPage[2] && seenPage[3], "page jump: every page of a 32-step loop is chosen sometimes");
            CHECK(repeat, "page jump: the same page can be picked again");
            bool same = true, differ = false;
            for (long long v = 0; v < 100; ++v) { same = same && at(v * 8, 32, 7, 3) == at(v * 8, 32, 7, 3); differ = differ || at(v * 8, 32, 7, 3) != at(v * 8, 32, 7, 4); }
            CHECK(same && differ, "page jump: a seed repeats exactly, another seed jumps differently");
            CHECK(at(0, 20, 7, 9) % 8 == 0 && at(8, 20, 7, 9) % 8 == 0, "page jump starts on a page boundary");
        }
        // (f) the four new orders through the sequencer: the notes are those steps, whatever the block size; Logic sync and a count-in agree
        {
            std::vector<int> pat; for (int i = 0; i < 32; ++i) pat.push_back(60 + i);
            for (int dir = 4; dir <= 7; ++dir)
                for (int L : {4, 5, 8, 20})
                {
                    SeqSettings d = st; d.direction = dir; d.seed = 5; d.loopLen = L;
                    StepSequencer a, b; a.clear(); b.clear(); for (int n : pat) { a.recordNote(n, 100); b.recordNote(n, 100); }
                    const long long steps = 100;
                    const auto na = onNotes(run(a, d, bpm, sr, 512, steps * step16, false));
                    const auto nb = onNotes(run(b, d, bpm, sr, 77, steps * step16, false));
                    CHECK(na == nb, "order %d loop %d: block size changes the notes", dir, L);
                    bool match = (long long) na.size() == steps;
                    for (long long n = 0; n < steps && match; ++n) match = na[(size_t) n] == 60 + at(n, L, dir, 5);
                    CHECK(match, "order %d loop %d: the sequencer does not play the order's steps (%zu notes)", dir, L, na.size());
                }
        }
        // (g) the older orders are exactly what they were: indexes 0-3 unchanged, the Unofficial-Dub-Stab orders moved 4,5,6 -> 8,9,10 (golden data above is run under the new numbers)
        CHECK(StepSequencer::directionFromPreV30(0) == 0 && StepSequencer::directionFromPreV30(1) == 1 && StepSequencer::directionFromPreV30(2) == 2 && StepSequencer::directionFromPreV30(3) == 3
              && StepSequencer::directionFromPreV30(4) == 8 && StepSequencer::directionFromPreV30(5) == 9 && StepSequencer::directionFromPreV30(6) == 10, "old menu position -> new menu position");
        { const char* want[11] = {"Forward", "Reverse", "Pendulum", "Random", "Converge", "Diverge", "Converge & Diverge", "Page Jump", "Drunk walk", "Random no-repeat", "Chance mix"};
          for (int i = 0; i < 11; ++i) CHECK(std::string(StepSequencer::directionName(i)) == want[i], "menu item %d is %s", i, want[i]); }
        // reverse still is the old backward
        for (long long k = -20; k < 40; ++k) CHECK(at(k, 7, 1) == 6 - (int) (((k % 7) + 7) % 7), "reverse = the old backward order");
    }

    printf(failures ? "FAIL (%d)\n" : "PASS\n", failures);
    return failures ? 1 : 0;
}
