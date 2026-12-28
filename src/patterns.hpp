// Storm | GPL-3.0
// Uses Scan's eval file, features and rounding. Table order follows scan/eval.cpp.
#pragma once
#include "position.hpp"
#include "weightfile.hpp"
#include <fstream>
#include <immintrin.h>

namespace storm::patterns {
struct Chunk {
    int8_t digit[8];
};

// Four columns in each orientation. The same 8 KiB table serves all five row pairs.
alignas(64) inline Chunk lanes[1024];
alignas(64) inline uint32_t meta[5][1024];
static_assert(sizeof(Chunk) == 8);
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
            if (g != 0)
                continue;
            for (int col = 0; col < 4; col++) {
                int lo = (n >> col) & 3, hi = (n >> (col + 5)) & 3;
                int t = (lo & 1) * 27 + (lo >> 1) * 9 + (hi & 1) * 3 + (hi >> 1);
                int b = (lo & 1) + (lo >> 1) * 3 + (hi & 1) * 9 + (hi >> 1) * 27;
                lanes[n].digit[col] = int8_t(t);
                lanes[n].digit[7 - col] = int8_t(-b);
            }
        }
}

inline int score(const Pos& p) {
    uint64 w = p.wm(), b = p.bm();
    uint32_t mw = 0, mb = 0;
    // Each row pair contributes a base-81 digit in [-40, 40]. Combine
    // the two least significant digits in 16 bits (maximum 81*40 + 40).
    // Add the outer digit in 32 bits to get the full pattern offset.
    const __m128i innerScale = _mm_set1_epi16((1 << 8) | 81);
    const __m128i outerScale = _mm_set1_epi32((1 << 16) | 6561);
    auto rowPair = [&](int k) {
        auto x = _pext_u64(w, 0x7dfULL << (13 * k));
        auto y = _pext_u64(b, 0x7dfULL << (13 * k));
        mw += meta[k][x];
        mb += meta[k][y];
        auto W = _mm_loadl_epi64(reinterpret_cast<const __m128i*>(&lanes[x]));
        auto B = _mm_loadl_epi64(reinterpret_cast<const __m128i*>(&lanes[y]));
        return _mm_sub_epi8(B, W);
    };
    auto middle = _mm_blend_epi32(rowPair(1), rowPair(3), 2);
    auto inner = _mm_maddubs_epi16(innerScale, _mm_unpacklo_epi8(middle, rowPair(2)));
    auto outer = _mm_cvtepi8_epi16(_mm_blend_epi32(rowPair(0), rowPair(4), 2));
    auto top = _mm_madd_epi16(_mm_unpacklo_epi16(outer, inner), outerScale);
    auto bottom = _mm_madd_epi16(_mm_unpackhi_epi16(outer, inner), outerScale);

    // Mirroring and negating the bottom digits in the lookup table makes
    // both orientations use the same four nonnegative absolute indices.
    const __m128i bias = _mm_setr_epi32(265720, 797161, 1328602, 1860043);
    const auto t = weights.data();
    auto total = [&](const __m128i offsets) {
        auto idx = _mm_add_epi32(offsets, bias);
        return t[uint32_t(_mm_extract_epi32(idx, 0))] + t[uint32_t(_mm_extract_epi32(idx, 1))] +
               t[uint32_t(_mm_extract_epi32(idx, 2))] + t[uint32_t(_mm_extract_epi32(idx, 3))];
    };
    uint32_t sum = total(top) - total(bottom);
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
