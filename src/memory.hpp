// Storm | GPL-3.0
#pragma once
#include <atomic>
#include <limits>
#include <memory>
#include "position.hpp"

// Each line holds four replaceable entries. Two atomic words per entry:
// XOR the payload into the key so a torn concurrent read behaves as a miss.
enum Bound { Miss, Lower, Upper, Exact };

struct Hit {
    int move = 0, value = 0, depth = 0;
    Bound bound = Miss;

    bool cuts(int lo, int hi) const {
        return bound == Exact || (bound == Lower && value >= hi) || (bound == Upper && value <= lo);
    }
};

struct Cache {
    struct Entry {
        atomic<uint64> tag{0}, bits{0};
    };

    struct alignas(64) Cluster {
        Entry slot[4];
    };

    unique_ptr<Cluster[]> data;
    uint64 mask = 0;
    int age = 0;
    // Bits 0..45 hold the score, move, depth, bound and age. The high
    // 18 bits identify the game. Zero is reserved for empty entries.
    static constexpr unsigned GameShift = 46;
    uint64 generation = 1;

    void resize(int entries) {
        mask = entries / 4 - 1;
        data.reset();
        data.reset(new Cluster[mask + 1]);
    }

    void clear() {
        // Hub sends new-game between searches, when no workers are active.
        // Only touch every entry when a generation would be reused.
        if (++generation < (uint64(1) << (64 - GameShift)))
            return;
        for (uint64 i = 0; i <= mask; ++i)
            for (auto& e : data[i].slot)
                e.bits.store(0, memory_order_relaxed);
        generation = 1;
    }

    Hit get(uint64 key, int ply) const {
        for (auto& e : data[key & mask].slot) {
            auto b = e.bits.load(memory_order_relaxed);
            if ((b >> GameShift) != generation || (e.tag.load(memory_order_relaxed) ^ b) != key)
                continue;
            int v = int16(b & 65535);
            if (abs(v) > 8000)
                v += v < 0 ? ply : -ply;
            return {int(b >> 16 & 4095), v, int(b >> 28 & 255), Bound(b >> 36 & 3)};
        }
        return {};
    }

    void save(uint64 k, int ply, int d, int v, int m, Bound bound) {
        Entry* dest = nullptr;
        int worst = 100000;
        for (auto& e : data[k & mask].slot) {
            auto b = e.bits.load(memory_order_relaxed);
            if ((b >> GameShift) != generation) {
                dest = &e;
                break;
            }
            int depth = int(b >> 28 & 255);
            int elapsed = (age - int((b >> 38) & 255)) & 255;
            if ((e.tag.load(memory_order_relaxed) ^ b) == k) {
                if (!elapsed && d + (bound == Exact ? 2 : 0) < depth)
                    return;
                if (!m)
                    m = int(b >> 16 & 4095);
                dest = &e;
                break;
            }
            int quality = depth - 6 * elapsed + 2 * ((b >> 36 & 3) == Exact);
            if (quality < worst) {
                worst = quality;
                dest = &e;
            }
        }
        if (abs(v) > 8000)
            v += v < 0 ? -ply : ply;
        uint64 word = uint16(v) | (uint64(m) << 16) | (uint64(d) << 28) | (uint64(bound) << 36) |
                      (uint64(age) << 38) | (generation << GameShift);
        dest->bits.store(word, memory_order_relaxed);
        dest->tag.store(k ^ word, memory_order_relaxed);
    }
};

inline Cache cache;

// Separate history by colour, and learn which landing is a good reply to
// the last opposing landing. Use full moves for killer and reply identity.
struct Ordering {
    int16 global[2][4096]{};
    int16 follow[2][64][64]{};
    Move killer[128][2]{}, counter[2][4096]{};

    static void update(int16& h, int bonus) {
        h += bonus - h * abs(bonus) / 8192;
    }

    void reward(const Pos& p, Move m, int prev, int bonus) {
        int code = move::index(m, p), side = p.turn();
        update(global[side][code], bonus);
        if (prev)
            update(follow[side][prev & 63][code & 63], bonus);
    }

    // On a first-move cutoff the list is still unsorted. Reward the move
    // itself and penalize only the moves already searched before it.
    void record(const Pos& p, Move m, const List& moves, int earlier, int prev, int d, int ply) {
        int b = min(1850, 60 + 18 * d * d);
        reward(p, m, prev, b);
        for (int j = 0; j < earlier; j++)
            reward(p, moves[j], prev, -b * 2 / 3);
        if (killer[ply][0] != m) {
            killer[ply][1] = killer[ply][0];
            killer[ply][0] = m;
        }
        if (prev)
            counter[p.turn()][prev] = m;
    }

    // Snapshot scores before searching any child. The first move wins ties,
    // just as it does in the stable sort if the search needs a second move.
    int first(const Pos& p, List& moves, int tt, int prev, int ply) {
        if (moves.size() < 2)
            return 0;
        int best = numeric_limits<int16>::min();
        int firstIndex = 0;
        int side = p.turn();
        for (int i = 0; i < moves.size(); ++i) {
            Move m = moves[i];
            int code = move::index(m, p);
            int score = global[side][code] + follow[side][prev & 63][code & 63] / 2;
            score += m == killer[ply][0] ? 2400 : m == killer[ply][1] ? 1100 : 0;
            score += m == counter[side][prev] ? 2000 : 0;
            score += move::is_promotion(m, p) ? 950 : 0;
            if (code == tt)
                score = 31000;
            moves.set_score(i, score);
            if (score > best) {
                best = score;
                firstIndex = i;
            }
        }
        return firstIndex;
    }
};
