// Storm | GPL-3.0
// Uses Scan's eval file, features and rounding. Table order follows scan/eval.cpp.
#pragma once
#include "position.hpp"
#include "weightfile.hpp"
#include <fstream>
#include <immintrin.h>

namespace storm::patterns {
struct alignas(32) Chunk {
    int idx[8];
};

alignas(64) inline Chunk lanes[5][1024];
alignas(64) inline uint32_t meta[5][1024];
inline vector<uint32_t> weights;
inline int material[2], balance[2];

struct Pair {
    int mid, end;
};

inline Pair kingWeights[55];

// Match the classical king features. Men still use the packed AVX2 lanes.
inline void kings(const Pos& p, int& mg, int& eg, int nwk, int nbk) {
    auto add = [&](int i, int n) {
        mg += kingWeights[i].mid * n;
        eg += kingWeights[i].end * n;
    };
    add(1, (nwk != 0) - (nbk != 0));
    add(2, max(nwk - 1, 0) - max(nbk - 1, 0));
    Bit empty = p.empty();
    int safe = 0, denied = 0;
    for (Side side : {White, Black}) {
        if (!p.king(side))
            continue;
        int sign = side == White ? 1 : -1;
        uint64 men = p.man(side_opp(side)), e = empty;
        uint64 attacks = ((men >> J1) & (e << J1)) | ((men << J1) & (e >> J1)) |
                         ((men >> I1) & (e << I1)) | ((men << I1) & (e >> I1));
        for (Square sq : p.king(side)) {
            add(3 + square_dense(side == White ? sq : square_opp(sq)), sign);
            uint64 moves = bit::king_moves(sq, empty) & empty;
            safe += sign * __builtin_popcountll(moves & ~attacks);
            denied += sign * __builtin_popcountll(moves & attacks);
        }
    }
    add(53, safe);
    add(54, denied);
}

inline void init() {
    constexpr int N = 531441;
    ifstream f(STORM_WEIGHT_FILE, ios::binary);
    auto word = [&]() {
        int a = f.get(), b = f.get();
        if (b < 0)
            throw runtime_error("Short eval file");
        return int(int16_t((a << 8) + b));
    };
    for (int i = 0; i < 56; i++)
        for (int k = 0; k < 2; k++) {
            int w = word();
            if (i == 0)
                material[k] = w;
            if (i == 55)
                balance[k] = w;
            else
                (k ? kingWeights[i].end : kingWeights[i].mid) = w;
        }
    weights.resize(4 * N);
    for (auto& slot : weights) {
        int mg = word(), eg = word();
        // Each pattern is used four times with either sign in the sum.
        // 8 * 4095 fits the signed low half. Add material after unpacking.
        if (abs(mg) > 4095 || abs(eg) > 4095)
            throw runtime_error("Pattern outside packed range");
        slot = (uint32_t(mg) << 16) + uint32_t(eg);
    }
    for (int g = 0; g < 5; g++)
        for (int n = 0; n < 1024; n++) {
            int skew = 0, tempo = 0, count = 0;
            for (int i = 0; i < 10; i++)
                if ((n >> i) & 1) {
                    int file = i % 5 * 2 + (i < 5);
                    skew += file * 2 - 9;
                    tempo += 2 * g + (i >= 5);
                    ++count;
                }
            meta[g][n] = uint32_t(count + (tempo << 8) + ((skew + 32) << 20));
            for (int col = 0; col < 4; col++) {
                int lo = (n >> col) & 3, hi = (n >> (col + 5)) & 3;
                int t = (lo & 1) * 27 + (lo >> 1) * 9 + (hi & 1) * 3 + (hi >> 1);
                int b = (lo & 1) + (lo >> 1) * 3 + (hi & 1) * 9 + (hi >> 1) * 27;
                lanes[g][n].idx[col] = t * (g == 0 ? 6561 : g == 1 ? 81 : g == 2 ? 1 : 0);
                lanes[g][n].idx[4 + col] = b * (g == 2 ? 1 : g == 3 ? 81 : g == 4 ? 6561 : 0);
            }
        }
}

inline int score(const Pos& p) {
    uint64 w = p.wm(), b = p.bm();
    __m256i value = _mm256_setzero_si256();
    uint32_t mw = 0, mb = 0;
#pragma GCC unroll 5
    for (int k = 0; k < 5; k++) {
        auto x = _pext_u64(w >> (13 * k), 0x7df);
        auto y = _pext_u64(b >> (13 * k), 0x7df);
        mw += meta[k][x];
        mb += meta[k][y];
        auto W = _mm256_load_si256(reinterpret_cast<const __m256i*>(&lanes[k][x]));
        auto B = _mm256_load_si256(reinterpret_cast<const __m256i*>(&lanes[k][y]));
        value = _mm256_add_epi32(value, _mm256_sub_epi32(B, W));
    }
    alignas(32) int offsets[8];
    _mm256_store_si256(reinterpret_cast<__m256i*>(offsets), value);
    auto t = weights.data() + 265720;
    uint32_t sum = t[offsets[0]] - t[-offsets[7]] + t[531441 + offsets[1]] -
                   t[531441 - offsets[6]] + t[1062882 + offsets[2]] - t[1062882 - offsets[5]] +
                   t[1594323 + offsets[3]] - t[1594323 - offsets[4]];
    int nw = mw & 255, nb = mb & 255, skew = abs(int(mw >> 20) - 160) - abs(int(mb >> 20) - 160);
    int tempo = int(mw >> 8 & 4095) + 9 * nb - int(mb >> 8 & 4095);
    int mg = int16_t((sum + 32768) >> 16) + material[0] * (nw - nb) + balance[0] * skew;
    int eg = int16_t(sum) + material[1] * (nw - nb) + balance[1] * skew;
    if (p.king()) {
        int wk = bit::count(p.wk()), bk = bit::count(p.bk());
        kings(p, mg, eg, wk, bk);
        int v = ml::div_round(mg * tempo + eg * (300 - tempo), 3000);
        if ((v > 0 && bk) || (v < 0 && wk)) {
            if ((v > 0 ? nw + wk : nb + bk) <= 3)
                v /= 8;
            else if (wk == bk && abs(nw - nb) <= 1)
                v /= 2;
        }
        return clamp(p.turn() == White ? v : -v, -8000, 8000);
    }
    int v = ml::div_round(mg * tempo + eg * (300 - tempo), 3000);
    return clamp(p.turn() == White ? v : -v, -8000, 8000);
}
} // namespace storm::patterns
