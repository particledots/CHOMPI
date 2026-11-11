#include "StepSequencer.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cctype>
#include <cstdlib>
#include <initializer_list>
#include <random>
#include <vector>

struct StepSequencer::Lock
{
    explicit Lock(std::atomic_flag& f) : f_(f) { while (f_.test_and_set(std::memory_order_acquire)) {} }
    ~Lock() { f_.clear(std::memory_order_release); }
    std::atomic_flag& f_;
};

namespace
{
// splitmix64 finaliser: a cheap, well-mixed 64-bit hash
uint64_t mix64(uint64_t x)
{
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

// Uniform [0, 1) from (key, stream, step counter). Stateless, so the result never depends on block size.
double unitRandom(uint64_t key, uint64_t stream, long long k)
{
    const uint64_t h = mix64(mix64(key ^ (stream * 0xd1342543de82ef95ULL)) ^ (uint64_t) k);
    return (double) (h >> 11) * (1.0 / 9007199254740992.0); // 53 bits
}

long long posMod(long long a, long long m) { return ((a % m) + m) % m; }

// The scale table: the same 28 scales, in the same order and with the same names, as the Logic Scripter scripts
// ("The Quartet"), so a scale number means the same thing in both. Each scale is a 12-bit mask of its pitch classes.
constexpr unsigned M(std::initializer_list<int> intervals)
{
    unsigned m = 0;
    for (int i : intervals) m |= 1u << i;
    return m;
}

struct ScaleDef { const char* name; unsigned mask; };
constexpr ScaleDef kScaleTable[StepSequencer::kNumScales] = {
    {"Major (Ionian)",             M({0, 2, 4, 5, 7, 9, 11})},
    {"Dorian",                     M({0, 2, 3, 5, 7, 9, 10})},
    {"Phrygian",                   M({0, 1, 3, 5, 7, 8, 10})},
    {"Lydian",                     M({0, 2, 4, 6, 7, 9, 11})},
    {"Mixolydian",                 M({0, 2, 4, 5, 7, 9, 10})},
    {"Aeolian (Natural Minor)",    M({0, 2, 3, 5, 7, 8, 10})},
    {"Locrian",                    M({0, 1, 3, 5, 6, 8, 10})},
    {"Harmonic Minor",             M({0, 2, 3, 5, 7, 8, 11})},
    {"Melodic Minor",              M({0, 2, 3, 5, 7, 9, 11})},
    {"Harmonic Major",             M({0, 2, 4, 5, 7, 8, 11})},
    {"Hungarian Minor",            M({0, 2, 3, 6, 7, 8, 11})},
    {"Phrygian Dominant",          M({0, 1, 4, 5, 7, 8, 10})},
    {"Double Harmonic (Byzantine)", M({0, 1, 4, 5, 7, 8, 11})},
    {"Neapolitan Minor",           M({0, 1, 3, 5, 7, 8, 11})},
    {"Neapolitan Major",           M({0, 1, 3, 5, 7, 9, 11})},
    {"Enigmatic",                  M({0, 1, 4, 6, 8, 10, 11})},
    {"Major Pentatonic",           M({0, 2, 4, 7, 9})},
    {"Minor Pentatonic",           M({0, 3, 5, 7, 10})},
    {"Blues",                      M({0, 3, 5, 6, 7, 10})},
    {"Hirajoshi",                  M({0, 2, 3, 7, 8})},
    {"In Sen",                     M({0, 1, 5, 7, 10})},
    {"Kumoi",                      M({0, 2, 3, 7, 9})},
    {"Iwato",                      M({0, 1, 5, 6, 10})},
    {"Whole Tone",                 M({0, 2, 4, 6, 8, 10})},
    {"Octatonic (Whole-Half)",     M({0, 2, 3, 5, 6, 8, 9, 11})},
    {"Octatonic (Half-Whole)",     M({0, 1, 3, 4, 6, 7, 9, 10})},
    {"Prometheus",                 M({0, 2, 4, 6, 9, 10})},
    {"Chromatic",                  M({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11})},
};
} // namespace

const char* StepSequencer::scaleName(int scale)
{
    return kScaleTable[std::max(0, std::min(kNumScales - 1, scale))].name;
}

bool StepSequencer::inScale(int note, int root, int scale)
{
    if (scale < 0 || scale >= kNumScales) return true;
    const int pc = (int) posMod((long long) note - root, 12);
    return (kScaleTable[scale].mask >> pc) & 1u;
}

int StepSequencer::quantizeNote(int note, int root, int scale)
{
    note = std::max(0, std::min(127, note));
    if (scale < 0 || scale >= kNumScales) return note;
    for (int d = 0; d <= 12; ++d)
    {
        const int lo = note - d; // checked first, so a note exactly between two tones snaps down
        if (lo >= 0 && inScale(lo, root, scale)) return lo;
        const int hi = note + d;
        if (hi <= 127 && inScale(hi, root, scale)) return hi;
    }
    return note;
}

int StepSequencer::scaleStep(int note, int dir, int root, int scale)
{
    note = std::max(0, std::min(127, note));
    if (dir == 0) return note;
    const int step = dir > 0 ? 1 : -1;
    if (scale < 0 || scale >= kNumScales) return std::max(0, std::min(127, note + step));
    for (int n = note + step; n >= 0 && n <= 127; n += step)
        if (inScale(n, root, scale)) return n;
    return note;
}

int StepSequencer::playedNote(int note, int transpose, int root, int scale)
{
    return quantizeNote(std::max(0, std::min(127, note + transpose)), root, scale);
}

const char* StepSequencer::octModeName(int mode)
{
    static const char* n[kNumOctModes] = {"Up 1 octave", "Down 1 octave", "Up or down 1 octave",
                                          "Up 2 octaves", "Down 2 octaves", "Up or down 2 octaves"};
    return n[std::max(0, std::min(kNumOctModes - 1, mode))];
}

int StepSequencer::octaveShift(int mode, double r)
{
    switch (std::max(0, std::min(kNumOctModes - 1, mode)))
    {
        case 0: return 12;
        case 1: return -12;
        case 2: return r < 0.5 ? 12 : -12;
        case 3: return 24;
        case 4: return -24;
        default: return r < 0.5 ? 24 : -24;
    }
}

// Condition list: index 0 = 1 of 1 (always); then for b = 2..8 the b entries "1 of b" .. "b of b". Entries of b start at b(b-1)/2.
void StepSequencer::conditionFromIndex(int index, int& a, int& b)
{
    index = std::max(0, std::min(kNumConditions - 1, index));
    if (index == 0) { a = 1; b = 1; return; }
    b = 2;
    while (b < 8 && index >= (b + 1) * b / 2) ++b;
    a = index - b * (b - 1) / 2 + 1;
}

int StepSequencer::conditionToIndex(int a, int b)
{
    b = std::max(1, std::min(8, b));
    a = std::max(1, std::min(b, a));
    return b == 1 ? 0 : b * (b - 1) / 2 + a - 1;
}

long long StepSequencer::passPeriod(int L, int direction, bool pendRepeat)
{
    long long period = std::max(1, L);
    if (direction == 2 && L > 1) period = pendRepeat ? 2LL * L : 2LL * L - 2;
    return period;
}

long long StepSequencer::passIndex(long long k, int L, int direction, bool pendRepeat)
{
    const long long period = passPeriod(L, direction, pendRepeat);
    return (k - posMod(k, period)) / period; // floor division, so counters before the start of the song stay consistent
}

bool StepSequencer::conditionPasses(int a, int b, long long pass)
{
    if (b <= 1) return true;
    b = std::min(8, b);
    a = std::max(1, std::min(b, a));
    return posMod(pass, b) == a - 1;
}

StepSequencer::StepSequencer()
{
    uint64_t seed = (uint64_t) std::chrono::steady_clock::now().time_since_epoch().count() ^ (uint64_t) (uintptr_t) this;
    try { std::random_device rd; seed ^= ((uint64_t) rd() << 32) ^ (uint64_t) rd(); } catch (...) {}
    rngState_ = mix64(seed) | 1ULL;
    runKey_ = mix64(rngState_ + 1);
    for (int& r : chainRep_) r = 1;
}

uint64_t StepSequencer::nextRandom()
{
    rngState_ ^= rngState_ << 13; // xorshift64
    rngState_ ^= rngState_ >> 7;
    rngState_ ^= rngState_ << 17;
    return mix64(rngState_);
}

const char* StepSequencer::directionName(int d)
{
    static const char* n[kNumDirections] = {"Forward", "Reverse", "Pendulum", "Random", "Converge", "Diverge", "Converge & Diverge", "Page Jump", "Drunk walk", "Random no-repeat", "Chance mix"};
    return n[std::max(0, std::min(kNumDirections - 1, d))];
}

int StepSequencer::directionFromPreV30(int d)
{
    return (d >= 4 && d <= 6) ? d + 4 : d;
}

// ---- v0.29: drunk walk, random no-repeat, chance mix ----
// These three step orders, and the small integer hash they use (a "lowbias32"-style mixer), were written by particledots for
// the plug-in "Unofficial Dub Stab Plaits" (MIT, (c) 2026 particledots) and are carried over here as their own code; they are not
// part of Narti Live's original DUB STAB PLAITS script, which only plays step n % length. For the same SEED (1..99) and loop
// length they give the same steps as that plug-in.
namespace
{
uint32_t mix32(uint32_t x)
{
    x ^= x >> 16; x *= 0x7feb352dU;
    x ^= x >> 15; x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}
uint32_t hash4(uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    uint32_t h = mix32(a + 0x9E3779B9U);
    h = mix32(h ^ (b + 0x85EBCA6BU));
    h = mix32(h ^ (c + 0xC2B2AE35U));
    return mix32(h ^ (d + 0x27D4EB2FU));
}
// v0.30 converge, one pass (the same function as in the Fractal-Garden engine): 1 8 2 7 3 6 4 5 for eight steps
int convergeAt(int m, int L) { return (m % 2 == 0) ? m / 2 : L - 1 - m / 2; }
constexpr long long kEpoch = 256; // drunk walk and chance mix restart from a fresh position every 256 steps, so any step can be found quickly
} // namespace

int StepSequencer::newOrderStep(long long n, int L, int direction, uint32_t seed, const ChanceSettings* chance)
{
    L = std::max(1, std::min(kMaxSteps, L));
    if (n < 0) n = 0;
    switch (direction)
    {
        case 9: // random no-repeat: every step once, in a new order each time round (the first step of a round can equal the last of the one before)
        {
            int perm[kMaxSteps];
            for (int i = 0; i < L; ++i) perm[i] = i;
            const uint32_t cycleLo = (uint32_t) ((n / L) & 0xffffffffLL);
            for (int i = L - 1; i > 0; --i)
            {
                const int j = (int) (hash4(seed, cycleLo, (uint32_t) i, 2) % (uint32_t) (i + 1));
                std::swap(perm[i], perm[j]);
            }
            return perm[n % L];
        }
        case 8: // drunk walk: each step moves one to the left (40 %), one to the right (40 %) or stays (20 %), round the loop
        {
            const uint32_t epoch = (uint32_t) ((n / kEpoch) & 0xffffffffLL);
            const int m = (int) (n % kEpoch);
            int c = (int) (hash4(seed, epoch, 0, 3) % (uint32_t) L);
            for (int i = 1; i <= m; ++i)
            {
                const uint32_t r = hash4(seed, epoch, (uint32_t) i, 4) % 10;
                c += r < 4 ? -1 : (r < 8 ? 1 : 0);
                c = ((c % L) + L) % L;
            }
            return c;
        }
        case 10: // chance mix: runs of random length, each in an order picked by the weights
        {
            const ChanceSettings defaults;
            const ChanceSettings& cs = chance != nullptr ? *chance : defaults;
            const uint32_t epoch = (uint32_t) ((n / kEpoch) & 0xffffffffLL);
            const int m = (int) (n % kEpoch);
            auto draw = [&](uint32_t k) { return hash4(seed, epoch, k, 5); };
            const int lo = std::max(1, std::min(cs.runMin, cs.runMax)), hi = std::max(cs.runMin, cs.runMax);
            uint32_t k = 0;
            int c = (int) (draw(k++) % (uint32_t) L), pdir = 1, mode = -1, remaining = 0;
            for (int i = 0; i <= m; ++i)
            {
                if (remaining <= 0)
                {
                    // pick the next order; the one just finished is left out unless it is the only one with a weight
                    int total = 0, others = 0;
                    for (int q = 0; q < ChanceSettings::kNumModes; ++q) { total += cs.weight[q]; if (q != mode) others += cs.weight[q]; }
                    const int usable = others > 0 ? others : total;
                    int pick = ChanceSettings::Forward;
                    if (usable > 0)
                    {
                        int r = (int) (draw(k++) % (uint32_t) usable);
                        for (int q = 0; q < ChanceSettings::kNumModes; ++q)
                        {
                            const int w = (others > 0 && q == mode) ? 0 : cs.weight[q];
                            if (r < w) { pick = q; break; }
                            r -= w;
                        }
                    }
                    mode = pick;
                    remaining = lo + (hi > lo ? (int) (draw(k++) % (uint32_t) (hi - lo + 1)) : 0);
                }
                if (i > 0)
                {
                    switch (mode)
                    {
                        case ChanceSettings::Backward: c = (c + L - 1) % L; break;
                        case ChanceSettings::Pendulum:
                            if (L > 1)
                            {
                                c += pdir;
                                if (c >= L) { c = L - 2; pdir = -1; }
                                else if (c < 0) { c = 1; pdir = 1; }
                            }
                            break;
                        case ChanceSettings::PingPong:
                            if (c + pdir >= L || c + pdir < 0) pdir = -pdir; else c += pdir;
                            break;
                        case ChanceSettings::Random: c = (int) (draw(k++) % (uint32_t) L); break;
                        case ChanceSettings::Drunk:
                        {
                            const uint32_t r = draw(k++) % 10;
                            c += r < 4 ? -1 : (r < 8 ? 1 : 0);
                            c = ((c % L) + L) % L;
                            break;
                        }
                        default: c = (c + 1) % L; break;
                    }
                }
                --remaining;
            }
            return c;
        }
        default:
            return (int) (n % L);
    }
}

int StepSequencer::stepIndexFor(long long k, int L, int direction, bool pendRepeat, uint64_t key, uint32_t orderSeed, const ChanceSettings* chance)
{
    if (L <= 1) return 0;
    switch (direction)
    {
        case 8: case 9: case 10: // v0.29 (numbered 4-6 until v0.30)
            return newOrderStep(k, L, direction, orderSeed, chance);
        case 4: // v0.30 converge: the outermost steps first, jumping back and forth towards the middle (1 8 2 7 3 6 4 5 for eight steps)
            return convergeAt((int) posMod(k, L), L);
        case 5: // v0.30 diverge: the converge pass played backwards, from the middle out (5 4 6 3 7 2 8 1)
            return convergeAt(L - 1 - (int) posMod(k, L), L);
        case 6: // v0.30 converge & diverge: one converge pass, then one diverge pass, and so on
        {
            const int m = (int) posMod(k, L);
            return (posMod((k - m) / L, 2) == 0) ? convergeAt(m, L) : convergeAt(L - 1 - m, L);
        }
        case 7: // v0.30 page jump: pages of eight steps; play a page forward, then jump to the start of a randomly chosen page (it may be the same one)
        {
            const int pages = (L + 7) / 8;
            if (pages <= 1) return (int) posMod(k, L);
            const long long visit = (k - posMod(k, 8)) / 8; // floor division: a count-in before bar 1 keeps working
            const int offset = (int) posMod(k, 8);
            const int page = (int) (hash4(orderSeed, (uint32_t) (visit & 0xffffffffLL), 0, 7) % (uint32_t) pages);
            const int start = page * 8;
            return start + offset % std::min(8, L - start); // the last page can be shorter than 8: it plays round within its own length
        }
        case 1: // backward
            return L - 1 - (int) posMod(k, L);
        case 2: // pendulum: 1-2-3-2-1-2-3...  or, with repeated ends, 1-2-3-3-2-1-1-2-3...
        {
            const long long period = pendRepeat ? 2LL * L : 2LL * L - 2;
            const long long n = posMod(k, period);
            if (n < L) return (int) n;
            return (int) (pendRepeat ? 2LL * L - 1 - n : 2LL * L - 2 - n);
        }
        case 3: // random (a step can come up twice in a row)
            return std::min(L - 1, (int) (unitRandom(key, 1, k) * L));
        default: // forward
            return (int) posMod(k, L);
    }
}

double StepSequencer::divisionQuarterNotes(int d)
{
    static const double v[kNumDivisions] = {1.0, 0.5, 0.25, 0.125, 2.0 / 3.0, 1.0 / 3.0, 1.0 / 6.0, 1.0 / 12.0};
    return v[std::max(0, std::min(kNumDivisions - 1, d))];
}

const char* StepSequencer::divisionName(int d)
{
    static const char* n[kNumDivisions] = {"1/4", "1/8", "1/16", "1/32", "1/4T", "1/8T", "1/16T", "1/32T"};
    return n[std::max(0, std::min(kNumDivisions - 1, d))];
}

// ------------------------------------------------------------------------------------------------
int StepSequencer::length() const
{
    Lock l(lock_);
    return len_;
}

void StepSequencer::snapshot(SeqStep* out, int& len, int& playingIdx) const
{
    Lock l(lock_);
    for (int i = 0; i < kMaxSteps; ++i) out[i] = steps_[i];
    len = len_;
    playingIdx = displayIdx_.load(std::memory_order_relaxed);
}

void StepSequencer::clear()
{
    Lock l(lock_);
    for (auto& s : steps_) s = SeqStep();
    len_ = 0;
    displayIdx_.store(-1, std::memory_order_relaxed);
}

void StepSequencer::deleteLast()
{
    Lock l(lock_);
    if (len_ > 0) steps_[--len_] = SeqStep();
}

void StepSequencer::addRest()
{
    Lock l(lock_);
    if (len_ < kMaxSteps) { steps_[len_] = SeqStep(); ++len_; }
}

void StepSequencer::setNote(int index, int note)
{
    Lock l(lock_);
    if (index < 0 || index >= len_) return;
    steps_[index].note = (uint8_t) std::max(0, std::min(127, note));
    lastNote_ = steps_[index].note;
}

void StepSequencer::setProb(int index, int percent)
{
    Lock l(lock_);
    if (index < 0 || index >= len_ || steps_[index].rest) return;
    steps_[index].prob = (uint8_t) std::max(0, std::min(100, percent));
}

void StepSequencer::setRatchet(int index, int repeats)
{
    Lock l(lock_);
    if (index < 0 || index >= len_ || steps_[index].rest) return;
    steps_[index].ratchet = (uint8_t) std::max(1, std::min(kMaxRatchet, repeats));
}

void StepSequencer::setStepGate(int index, int percent)
{
    Lock l(lock_);
    if (index < 0 || index >= len_ || steps_[index].rest) return;
    steps_[index].gate = percent <= 0 ? (uint8_t) 0 : (uint8_t) std::max(5, std::min(100, percent));
}

void StepSequencer::toggleAccent(int index)
{
    Lock l(lock_);
    if (index < 0 || index >= len_ || steps_[index].rest) return;
    steps_[index].accent = !steps_[index].accent;
}

void StepSequencer::setOctChance(int index, int percent)
{
    Lock l(lock_);
    if (index < 0 || index >= len_ || steps_[index].rest) return;
    steps_[index].octChance = (uint8_t) std::max(0, std::min(100, percent));
}

void StepSequencer::setCondition(int index, int a, int b)
{
    Lock l(lock_);
    if (index < 0 || index >= len_ || steps_[index].rest) return;
    b = std::max(1, std::min(8, b));
    steps_[index].condB = (uint8_t) b;
    steps_[index].condA = (uint8_t) std::max(1, std::min(b, a));
}

void StepSequencer::toggleRest(int index)
{
    Lock l(lock_);
    if (index < 0 || index >= kMaxSteps) return;
    while (len_ <= index) { steps_[len_] = SeqStep(); ++len_; } // extend with rests
    SeqStep& s = steps_[index];
    if (s.rest)
    {
        s.rest = false;
        if (s.note == 60 && lastNote_ != 60) s.note = (uint8_t) lastNote_;
        if (s.vel == 0) s.vel = 100;
    }
    else
    {
        s.rest = true;
    }
}

namespace
{
// v0.6 appends tagged fields after the numbers, only for values that are not the default, so a pattern that does not use
// them is saved exactly as in v0.5:  x<ratchet> g<gate %> a (accent) o<octave chance %> c<a>/<b>  e.g. "60:100:75:x3:g50:a:c2/3".
std::string stepTags(const SeqStep& s)
{
    std::string t;
    if (s.ratchet > 1) t += ":x" + std::to_string((int) s.ratchet);
    if (s.gate > 0) t += ":g" + std::to_string((int) s.gate);
    if (s.accent) t += ":a";
    if (s.octChance > 0) t += ":o" + std::to_string((int) s.octChance);
    if (s.condB > 1) t += ":c" + std::to_string((int) s.condA) + "/" + std::to_string((int) s.condB);
    return t;
}

void applyTag(SeqStep& s, const std::string& f)
{
    if (f.empty()) return;
    const char* v = f.c_str() + 1;
    int n = 0;
    switch (f[0])
    {
        case 'x': if (std::sscanf(v, "%d", &n) == 1) s.ratchet = (uint8_t) std::max(1, std::min(StepSequencer::kMaxRatchet, n)); break;
        case 'g': if (std::sscanf(v, "%d", &n) == 1) s.gate = n <= 0 ? (uint8_t) 0 : (uint8_t) std::max(5, std::min(100, n)); break;
        case 'a': s.accent = true; break;
        case 'o': if (std::sscanf(v, "%d", &n) == 1) s.octChance = (uint8_t) std::max(0, std::min(100, n)); break;
        case 'c':
        {
            int a = 1, b = 1;
            if (std::sscanf(v, "%d/%d", &a, &b) == 2)
            {
                b = std::max(1, std::min(8, b));
                s.condB = (uint8_t) b;
                s.condA = (uint8_t) std::max(1, std::min(b, a));
            }
            break;
        }
        default: break; // a tag from a later version: ignored
    }
}

// (v0.13: the text <-> steps conversion is a pair of plain functions, so a queued pattern can be parsed without the lock; the
// code itself is unchanged from v0.12.)
std::string serializeSteps(const SeqStep* steps, int len)
{
    std::string out;
    for (int i = 0; i < len; ++i)
    {
        // v0.3 format is "note:vel" or "r". v0.4 appends ":prob" (or "r:prob") only when the probability is not 100,
        // v0.6 appends tagged fields (see stepTags) only when they are not the default, so a pattern that does not
        // use them is saved exactly as before.
        if (i) out += ',';
        const bool hasProb = steps[i].prob != 100;
        if (steps[i].rest) out += hasProb ? "r:" + std::to_string((int) steps[i].prob) : std::string("r");
        else
        {
            out += std::to_string((int) steps[i].note) + ":" + std::to_string((int) steps[i].vel);
            if (hasProb) out += ":" + std::to_string((int) steps[i].prob);
        }
        out += stepTags(steps[i]);
    }
    return out;
}

void parseSteps(const std::string& text, SeqStep* steps_, int& len_)
{
    const int kMaxSteps = StepSequencer::kMaxSteps;
    for (int i = 0; i < kMaxSteps; ++i) steps_[i] = SeqStep();
    len_ = 0;
    size_t pos = 0;
    while (pos <= text.size() && len_ < kMaxSteps && !text.empty())
    {
        size_t end = text.find(',', pos);
        if (end == std::string::npos) end = text.size();
        const std::string tok = text.substr(pos, end - pos);

        // split the token at ':'. Field 0 is the note (or "r"); then up to two plain numbers (velocity, probability; a rest
        // has only the probability); anything that starts with a letter is a v0.6 tag.
        std::vector<std::string> fields;
        for (size_t a = 0; a <= tok.size();)
        {
            size_t b = tok.find(':', a);
            if (b == std::string::npos) b = tok.size();
            fields.push_back(tok.substr(a, b - a));
            a = b + 1;
        }

        SeqStep s;
        auto isTag = [](const std::string& f) { return !f.empty() && std::isalpha((unsigned char) f[0]); };
        if (!tok.empty() && tok[0] != 'r')
        {
            int note = 60;
            if (std::sscanf(fields[0].c_str(), "%d", &note) == 1)
            {
                s.note = (uint8_t) std::max(0, std::min(127, note));
                s.rest = false;
                int vel = 100, prob = 100, numbers = 0;
                for (size_t f = 1; f < fields.size(); ++f)
                {
                    if (isTag(fields[f])) { applyTag(s, fields[f]); continue; }
                    if (numbers == 0 && std::sscanf(fields[f].c_str(), "%d", &vel) == 1) ++numbers;
                    else if (numbers == 1 && std::sscanf(fields[f].c_str(), "%d", &prob) == 1) ++numbers;
                }
                s.vel = (uint8_t) std::max(1, std::min(127, vel));
                s.prob = (uint8_t) std::max(0, std::min(100, prob)); // stays 100 when the token has no probability field
            }
        }
        else if (!tok.empty())
        {
            for (size_t f = 1; f < fields.size(); ++f)
            {
                int prob = 100;
                if (isTag(fields[f])) applyTag(s, fields[f]);
                else if (std::sscanf(fields[f].c_str(), "%d", &prob) == 1) s.prob = (uint8_t) std::max(0, std::min(100, prob));
            }
        }
        steps_[len_++] = s;
        pos = end + 1;
    }
}
} // namespace

std::string StepSequencer::serialize() const
{
    Lock l(lock_);
    return serializeSteps(steps_, len_);
}

void StepSequencer::deserialize(const std::string& text)
{
    Lock l(lock_);
    parseSteps(text, steps_, len_);
    displayIdx_.store(-1, std::memory_order_relaxed);
}

// ---- v0.13 -----------------------------------------------------------------------------------------------------------------
bool StepSequencer::queueSwitch(const std::string& text, int slot)
{
    SeqStep tmp[kMaxSteps];
    int n = 0;
    parseSteps(text, tmp, n); // outside the lock: the audio thread should never wait for string work
    Lock l(lock_);
    if (switched_) return false;
    for (int i = 0; i < kMaxSteps; ++i) queued_[i] = tmp[i];
    queuedLen_ = n;
    queuedSlot_.store(slot, std::memory_order_relaxed);
    return true;
}

bool StepSequencer::replaceQueued(int slot, const std::string& text)
{
    SeqStep tmp[kMaxSteps];
    int n = 0;
    parseSteps(text, tmp, n);
    Lock l(lock_);
    if (queuedSlot_.load(std::memory_order_relaxed) != slot) return false;
    for (int i = 0; i < kMaxSteps; ++i) queued_[i] = tmp[i];
    queuedLen_ = n;
    return true;
}

void StepSequencer::cancelQueuedSwitch()
{
    Lock l(lock_);
    queuedSlot_.store(-1, std::memory_order_relaxed);
}

bool StepSequencer::takeSwitch(std::string* live, std::string& outgoing, int& newSlot, bool cancelQueue)
{
    Lock l(lock_);
    if (live) *live = serializeSteps(steps_, len_);
    const bool sw = switched_;
    if (sw)
    {
        outgoing = serializeSteps(outgoing_, outgoingLen_);
        newSlot = switchedSlot_;
        switched_ = false;
        switchedFlag_.store(false, std::memory_order_relaxed);
    }
    if (cancelQueue) queuedSlot_.store(-1, std::memory_order_relaxed);
    return sw;
}

// ---- v0.16 slot chaining -------------------------------------------------------------------------------------------------------
void StepSequencer::setChainRepeat(int slot, int passes)
{
    if (slot < 0 || slot >= kChainSlots) return;
    Lock l(lock_);
    chainRep_[slot] = std::max(1, std::min(kMaxRepeats, passes));
}

int StepSequencer::chainRepeat(int slot) const
{
    if (slot < 0 || slot >= kChainSlots) return 1;
    Lock l(lock_);
    return chainRep_[slot];
}

bool StepSequencer::setChainBank(const std::string* texts, int liveSlot)
{
    BankSlot tmp[kChainSlots];
    for (int i = 0; i < kChainSlots; ++i) parseSteps(texts[i], tmp[i].steps, tmp[i].len); // outside the lock, like queueSwitch
    Lock l(lock_);
    if (switched_) return false; // a queued switch has landed since the caller last looked: `liveSlot` is stale
    for (int i = 0; i < kChainSlots; ++i) bank_[i] = tmp[i];
    chainCur_ = std::max(0, std::min(kChainSlots - 1, liveSlot));
    return true;
}

bool StepSequencer::takeSwitchAll(std::string* live, std::string* slotTexts, int& newSlot, bool cancelQueue)
{
    Lock l(lock_);
    if (live) *live = serializeSteps(steps_, len_);
    const bool sw = switched_;
    if (sw)
    {
        for (int i = 0; i < kChainSlots; ++i) slotTexts[i] = i == chainCur_ ? std::string() : serializeSteps(bank_[i].steps, bank_[i].len);
        newSlot = chainCur_;
        switched_ = false;
        switchedFlag_.store(false, std::memory_order_relaxed);
    }
    if (cancelQueue) queuedSlot_.store(-1, std::memory_order_relaxed);
    return sw;
}

int StepSequencer::chainLiveSlot() const
{
    Lock l(lock_);
    return chainCur_;
}

// ------------------------------------------------------------------------------------------------
void StepSequencer::recordNote(int note, int velocity)
{
    Lock l(lock_);
    if (len_ >= kMaxSteps) return;
    SeqStep s;
    s.note = (uint8_t) std::max(0, std::min(127, note));
    s.vel = (uint8_t) std::max(1, std::min(127, velocity));
    s.rest = false;
    steps_[len_++] = s;
    lastNote_ = s.note;
}

int StepSequencer::randomize(int steps, int lowNote, int highNote, int restPercent, int scale, int root, uint64_t seed)
{
    steps = std::max(1, std::min(kMaxSteps, steps));
    lowNote = std::max(0, std::min(127, lowNote));
    highNote = std::max(lowNote, std::min(127, highNote));
    restPercent = std::max(0, std::min(100, restPercent));
    std::vector<int> pool; // the notes a step may take
    for (int n = lowNote; n <= highNote; ++n)
        if (scale < 0 || scale >= kNumScales || inScale(n, root, scale)) pool.push_back(n);
    if (pool.empty()) pool.push_back(lowNote);
    std::mt19937_64 rng(seed);
    SeqStep fresh[kMaxSteps];
    int notes = 0;
    for (int i = 0; i < steps; ++i)
    {
        const bool rest = (int) (rng() % 100) < restPercent;
        const int note = pool[(size_t) (rng() % pool.size())]; // (drawn for rests too, so the notes do not depend on where the rests fall)
        if (rest) continue; // a default step is a rest
        SeqStep st;
        st.note = (uint8_t) note; st.vel = 100; st.rest = false;
        fresh[i] = st; ++notes;
    }
    if (notes == 0) { fresh[0].note = (uint8_t) pool[(size_t) (rng() % pool.size())]; fresh[0].vel = 100; fresh[0].rest = false; notes = 1; }
    Lock l(lock_);
    for (int i = 0; i < kMaxSteps; ++i) steps_[i] = i < steps ? fresh[i] : SeqStep();
    len_ = steps;
    lastNote_ = steps_[0].rest ? lastNote_ : steps_[0].note;
    displayIdx_.store(-1, std::memory_order_relaxed);
    return notes;
}

void StepSequencer::restart()
{
    Lock l(lock_);
    wasRunning_ = false; // process() then starts over: Free sync from step 1 with a fresh random key
    displayIdx_.store(-1, std::memory_order_relaxed);
}

void StepSequencer::resetTransport()
{
    Lock l(lock_);
    wasRunning_ = false;
    // (A note that is sounding stays "held" on purpose: the next process() call releases it, running or not. Forgetting it here, as
    // v0.12 and earlier did, left the engine's voice without its note-off: loading a project while the sequence sounded gave a drone.)
    kOff_ = 0;
    step1Pending_.store(false, std::memory_order_relaxed);
    displayIdx_.store(-1, std::memory_order_relaxed);
    running_.store(false, std::memory_order_relaxed);
}

int StepSequencer::process(double sr, int numSamples, const SeqHostInfo& h, const SeqSettings& s,
                           SeqEvent* out, int maxOut)
{
    Lock l(lock_);
    int n = 0;
    auto emit = [&](int offset, bool on, int note, int vel) {
        if (n < maxOut) out[n++] = SeqEvent{std::max(0, std::min(numSamples > 0 ? numSamples - 1 : 0, offset)), on, note, vel};
    };
    auto releaseHeld = [&](int offset) {
        if (held_) { emit(offset, false, heldNote_, 0); held_ = false; }
        gateOffPpq_ = -1.0;
        ratNext_ = ratTotal_ = 0; // repeats of a ratcheted step that have not started yet are cancelled with its note
    };

    // v0.13: a pattern queued for the end of the loop is swapped in here, straight away, when the sequence is not running (stopped,
    // record armed, or an empty pattern): there is no loop end to wait for.
    auto swapInQueued = [&]() {
        const int q = queuedSlot_.load(std::memory_order_relaxed);
        if (q < 0) return;
        // (v0.16: the replaced pattern also goes back into the bank under its own slot, and the queued slot becomes the live one)
        for (int i = 0; i < kMaxSteps; ++i) { outgoing_[i] = steps_[i]; bank_[chainCur_].steps[i] = steps_[i]; steps_[i] = queued_[i]; }
        bank_[chainCur_].len = len_;
        chainCur_ = std::max(0, std::min(kChainSlots - 1, q));
        outgoingLen_ = len_; len_ = queuedLen_;
        switchedSlot_ = q; switched_ = true;
        switchedFlag_.store(true, std::memory_order_relaxed);
        queuedSlot_.store(-1, std::memory_order_relaxed);
        displayIdx_.store(-1, std::memory_order_relaxed);
    };

    // v0.16: the chain moves on to the next slot that holds a pattern (wrapping round); false = there is none, nothing changed
    auto chainAdvance = [&]() -> bool {
        for (int d = 1; d < kChainSlots; ++d)
        {
            const int j = (chainCur_ + d) % kChainSlots;
            if (bank_[j].len <= 0) continue;
            for (int i = 0; i < kMaxSteps; ++i) { outgoing_[i] = steps_[i]; bank_[chainCur_].steps[i] = steps_[i]; steps_[i] = bank_[j].steps[i]; }
            bank_[chainCur_].len = len_;
            outgoingLen_ = len_; len_ = bank_[j].len;
            chainCur_ = j;
            switchedSlot_ = j; switched_ = true;
            switchedFlag_.store(true, std::memory_order_relaxed);
            displayIdx_.store(-1, std::memory_order_relaxed);
            return true;
        }
        return false;
    };

    bool running = false;
    if (!s.recording && len_ > 0)
        running = s.followHost ? (h.hostPlaying && h.havePpq) : s.play;

    running_.store(running, std::memory_order_relaxed);
    if (!running)
    {
        releaseHeld(0);
        wasRunning_ = false;
        step1Pending_.store(false, std::memory_order_relaxed); // a STEP 1 request is for a sequence that is running now
        chainPass_ = -1; // (v0.16) the chain counts passes of a running sequence only
        swapInQueued();
        displayIdx_.store(-1, std::memory_order_relaxed);
        return n;
    }

    if (s.mute) releaseHeld(0); // muting silences a sounding note straight away

    const double bpm = h.bpm > 0.0 ? h.bpm : 120.0;
    const double pps = bpm / 60.0 / sr; // quarter notes per sample
    if (!wasRunning_) { releaseHeld(0); runKey_ = nextRandom(); kOff_ = 0; chainPass_ = -1; step1Pending_.store(false, std::memory_order_relaxed); } // SEED off: every start gets fresh random choices
    if (s.followHost) step1Pending_.store(false, std::memory_order_relaxed); // STEP 1 is a Free-sync control: in Logic sync the bar decides
    double ppq0;
    if (s.followHost)
    {
        ppq0 = h.ppq;
        if (wasRunning_ && std::fabs(ppq0 - expectedPpq_) > 0.02)
        {
            releaseHeld(0); // relocate / loop jump
            runKey_ = nextRandom(); // ...and so does every pass of a Logic cycle
            kOff_ = 0; // ...and the pattern is locked to the bar again
        }
    }
    else
    {
        if (!wasRunning_) freePpq_ = 0.0; // start straight on step 1
        ppq0 = freePpq_;
    }
    const double ppq1 = ppq0 + numSamples * pps;
    const double stepLen = divisionQuarterNotes(s.division);
    const double eps = 1e-7;
    auto toOffset = [&](double p) { return (int) std::lround((p - ppq0) / pps); };

    // v0.4: the loop covers the first `loopLen` steps (0 = all); direction and probability use the same random key
    auto loopFor = [&]() { return (s.loopLen <= 0) ? len_ : std::max(1, std::min(s.loopLen, len_)); };
    int loop = loopFor();
    uint64_t key = s.seed > 0 ? mix64((uint64_t) s.seed) : runKey_;
    const double globalProb = std::max(0.0, std::min(1.0, (double) s.prob));

    // v0.6 swing (MPC style): every second step (odd step counter) starts late. 50 % = straight, 66.7 % = a third of a
    // step late (triplet feel), 75 % = half a step late. A step lasts until the next one starts.
    const double swing = std::max(50.0, std::min(75.0, (double) s.swing));
    const double delay = (swing - 50.0) / 50.0 * stepLen;
    auto stepStart = [&](long long q) { return (double) q * stepLen + ((q & 1) ? delay : 0.0); };

    long long k = (long long) std::ceil((ppq0 - eps - delay) / stepLen); // first step that can start in this block
    while (stepStart(k) < ppq0 - eps) ++k; // (an even step before the block start belongs to the previous block)
    for (;;)
    {
        const double b = stepStart(k);
        const bool haveB = b < ppq1 - eps;
        const bool haveG = held_ && gateOffPpq_ >= 0.0 && gateOffPpq_ < ppq1 - eps;
        const double rAt = ratBase_ + (double) ratNext_ * ratSub_;
        const bool haveR = ratNext_ < ratTotal_ && rAt < ppq1 - eps;
        if (!haveB && !haveG && !haveR) break;

        // whichever comes first; at a tie the note-off goes before the next note-on
        if (haveG && (!haveB || gateOffPpq_ < b) && (!haveR || gateOffPpq_ <= rAt))
        {
            emit(toOffset(gateOffPpq_), false, heldNote_, 0);
            held_ = false;
            gateOffPpq_ = -1.0;
            continue;
        }

        if (haveR && (!haveB || rAt < b))
        {
            // v0.6 ratchet: the next repeat of the current step
            const int roff = toOffset(rAt);
            if (held_) { emit(roff, false, heldNote_, 0); held_ = false; }
            emit(roff, true, ratNote_, ratVel_);
            held_ = true;
            heldNote_ = ratNote_;
            gateOffPpq_ = ratGate_ < 0.999 ? rAt + ratGate_ * ratSub_ : -1.0;
            ++ratNext_;
            continue;
        }

        const int off = toOffset(b);
        if (held_) { emit(off, false, heldNote_, 0); held_ = false; }
        gateOffPpq_ = -1.0;
        ratNext_ = ratTotal_ = 0;
        // v0.13: what the pattern does from here on is counted from kk, the step counter relative to where the current pattern started
        // (kOff_ is 0 unless STEP 1 was pressed or a queued pattern was swapped in: then kk is 0 on this very step)
        if (!s.followHost && step1Pending_.exchange(false, std::memory_order_relaxed))
        {
            kOff_ = k; // STEP 1: this step is step 1 of a new run through the pattern
            chainPass_ = -1; // (v0.16) the chain counts again from this pass
            if (s.seed <= 0) { runKey_ = nextRandom(); key = runKey_; } // SEED off: fresh random choices, as when PLAY is pressed
        }
        if (posMod(k - kOff_, passPeriod(loop, s.direction, s.pendRepeat)) == 0) // a pass through the loop starts here (= the last one ended)
        {
            if (queuedSlot_.load(std::memory_order_relaxed) >= 0)
            {
                swapInQueued();
                kOff_ = k; // the queued pattern starts on its own first step
                loop = loopFor();
                chainPass_ = 0; // (v0.16) a queued switch wins over the chain; the chain counts the new pattern's passes from here
            }
            else if (!chainOn_.load(std::memory_order_relaxed))
                chainPass_ = -1; // CHAIN off: counting starts at the first pass start after it is switched on
            else
            {
                chainPass_ = chainPass_ < 0 ? 0 : chainPass_ + 1; // v0.16: the first start only begins the count; every later one ends a pass
                if (!chainHold_.load(std::memory_order_relaxed) && chainPass_ >= std::max(1, chainRep_[chainCur_]))
                {
                    if (chainAdvance()) { kOff_ = k; loop = loopFor(); } // the next slot starts on its own first step
                    chainPass_ = 0;
                }
            }
        }
        const long long kk = k - kOff_;
        // v0.29: the seed of the drunk / no-repeat / chance orders is the SEED knob itself (so a given SEED always walks the same way),
        // or, with SEED off, a number taken from this run's random key
        const uint32_t orderSeed = s.seed > 0 ? (uint32_t) s.seed : (uint32_t) (key ^ (key >> 32));
        const int idx = stepIndexFor(kk, loop, s.direction, s.pendRepeat, key, orderSeed, &s.chance);
        displayIdx_.store(idx, std::memory_order_relaxed);
        const SeqStep& st = steps_[idx];
        bool fire = !st.rest && !s.mute;
        if (fire && st.condB > 1) // v0.6 trigger condition ("pass a of every b"); a step that is not due behaves like a rest
            fire = conditionPasses(st.condA, st.condB, passIndex(kk, loop, s.direction, s.pendRepeat));
        if (fire)
        {
            const double p = (st.prob / 100.0) * globalProb;
            if (p < 1.0 - 1e-9) fire = unitRandom(key, 2, kk) < p; // a missed roll behaves like a rest
        }
        if (fire)
        {
            // v0.6 octave jump: its own roll (same key as the probability roll, different stream)
            int shift = 0;
            if (st.octChance > 0 && unitRandom(key, 3, kk) < st.octChance / 100.0)
                shift = octaveShift(s.octMode, unitRandom(key, 4, kk));
            // v0.5: the note that sounds is the stored note, transposed (and octave-jumped), then snapped to the scale
            const int played = playedNote(st.note, s.transpose + shift, s.root, s.scale);
            int vel = st.vel;
            if (st.accent) vel = std::min(127, vel + (int) std::lround(std::max(0.f, std::min(1.f, s.accent)) * 127.0));

            const double dur = delay == 0.0 ? stepLen : stepStart(k + 1) - b; // how long until the next step starts
            const int repeats = std::max(1, std::min(kMaxRatchet, (int) st.ratchet));
            const double sub = dur / repeats;
            const double gate = st.gate > 0 ? st.gate / 100.0 : (double) s.gate; // a step's own gate overrides the GATE knob
            emit(off, true, played, vel);
            held_ = true;
            heldNote_ = played;
            gateOffPpq_ = gate < 0.999 ? b + gate * sub : -1.0;
            if (repeats > 1)
            {
                ratBase_ = b; ratSub_ = sub; ratGate_ = gate;
                ratNext_ = 1; ratTotal_ = repeats; ratNote_ = played; ratVel_ = vel;
            }
        }
        ++k;
    }

    if (!s.followHost) freePpq_ = ppq1;
    expectedPpq_ = ppq1;
    wasRunning_ = true;
    return n;
}
