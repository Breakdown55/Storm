// Storm | GPL-3.0
#pragma once
#include <fstream>
#include <immintrin.h>
#include "patterns.hpp"

namespace storm::net {
constexpr int H = 96, P = 14, Q = 320;

struct alignas(32) Row {
    int16_t v[H];
};

struct Network {
    Row bias, in[P][64], out;
};

static_assert(sizeof(Network) == (64 * P + 2) * H * 2);
inline Network model;
// Four possible blocked/unsupported flag combinations per man. Fold these
// linear terms once at load time, before clipping the combined position.
inline Row manRow[2][64][4];
inline int percent = 0; // Offline sample generation uses the original teacher.

inline void load() {
    std::ifstream file("data/storm.nn", std::ios::binary);
    char header[8];
    if (!file.read(header, 8) || string(header, 8) != string("LYNET02\0", 8) ||
        !file.read(reinterpret_cast<char*>(&model), sizeof(model)) || file.peek() != EOF)
        throw runtime_error("Missing or invalid data/storm.nn");
    for (auto& plane : model.in)
        for (auto& row : plane)
            for (auto n : row.v)
                if (abs(int(n)) > 144)
                    throw runtime_error("Invalid neural feature weight");
    for (int j = 0; j < H; j++)
        if (abs(int(model.bias.v[j])) > Q || abs(int(model.out.v[j])) > 2048)
            throw runtime_error("Invalid neural output weight");
    for (int c = 0; c < 2; c++)
        for (int sq = 0; sq < 64; sq++)
            for (int flags = 0; flags < 4; flags++)
                for (int j = 0; j < H; j++)
                    manRow[c][sq][flags].v[j] = model.in[c][sq].v[j] +
                                                ((flags & 1) ? model.in[4 + c][sq].v[j] : 0) +
                                                ((flags & 2) ? model.in[8 + c][sq].v[j] : 0);
}

// Orient pieces to the player on move. The board is symmetric about bit 31.
inline uint64 flip(uint64 x) {
    x = __builtin_bswap64(x);
    x = ((x & 0x0f0f0f0f0f0f0f0fULL) << 4) | ((x >> 4) & 0x0f0f0f0f0f0f0f0fULL);
    x = ((x & 0x3333333333333333ULL) << 2) | ((x >> 2) & 0x3333333333333333ULL);
    return (x & 0x5555555555555555ULL) | ((x >> 2) & 0x2aaaaaaaaaaaaaaaULL);
}

inline uint64 mobility(uint64 pieces, uint64 space) {
    uint64 all = 0;
    for (Square sq : Bit(pieces))
        all |= uint64(bit::king_moves(sq, Bit(space)));
    return all & space;
}

inline int score(const Pos& p) {
    uint64 u = p.wm(), m = p.bm(), k = p.wk(), l = p.bk();
    if (p.turn() == Black) {
        u = flip(p.bm());
        m = flip(p.wm());
        k = flip(p.bk());
        l = flip(p.wk());
    }
    uint64 e = uint64(bit::Squares) ^ (u | m | k | l);
    uint64 w = e & 31, b = e & (31ULL << 58);
    for (int i = 0; i < 2; i++) {
        w |= e & ((w << 6) | (w << 7));
        b |= e & ((b >> 6) | (b >> 7));
    }
    // Blocked men cannot be runners. At most four features per occupied
    // square and two per empty square. Even 200 * 144 + Q fits i16.
    auto read = [](const int16_t* v) {
        return _mm256_load_si256(reinterpret_cast<const __m256i*>(v));
    };
    __m256i acc[H / 16];
    for (int i = 0; i < H / 16; i++)
        acc[i] = read(model.bias.v + i * 16);
    auto add = [&](const Row& row) {
        for (int i = 0; i < H / 16; i++)
            acc[i] = _mm256_add_epi16(acc[i], read(row.v + i * 16));
    };
    auto men = [&](int side, uint64 pieces, uint64 blocked, uint64 exposed) {
        for (; pieces; pieces &= pieces - 1) {
            int sq = __builtin_ctzll(pieces);
            int flags = ((blocked >> sq) & 1) | (((exposed >> sq) & 1) << 1);
            add(manRow[side][sq][flags]);
        }
    };
    men(0, u, ~((e << 6) | (e << 7)), ~((u >> 6) | (u >> 7)));
    men(1, m, ~((e >> 6) | (e >> 7)), ~((m << 6) | (m << 7)));
    auto plane = [&](int i, uint64 mask) {
        for (; mask; mask &= mask - 1)
            add(model.in[i][__builtin_ctzll(mask)]);
    };
    plane(6, u & ((m << 6) | (m << 7)));
    plane(7, m & ((u >> 6) | (u >> 7)));
    plane(10, u & ((w << 6) | (w << 7)));
    plane(11, m & ((b >> 6) | (b >> 7)));
    if (k) {
        plane(2, k);
        plane(12, mobility(k, e));
    }
    if (l) {
        plane(3, l);
        plane(13, mobility(l, e));
    }
    __m256i total = _mm256_setzero_si256();
    for (int j = 0; j < H; j += 16) {
        auto a = _mm256_max_epi16(acc[j / 16], _mm256_setzero_si256());
        a = _mm256_min_epi16(a, _mm256_set1_epi16(Q));
        total = _mm256_add_epi32(total, _mm256_madd_epi16(a, read(model.out.v + j)));
    }
    alignas(32) int lane[8];
    _mm256_store_si256(reinterpret_cast<__m256i*>(lane), total);
    int64_t sum = 0;
    for (int n : lane)
        sum += n;
    int base = 128 * (__builtin_popcountll(u) - __builtin_popcountll(m)) +
               340 * (__builtin_popcountll(k) - __builtin_popcountll(l));
    return clamp(base + int((sum * 100 + (sum < 0 ? -1 : 1) * (Q * 1024)) / (Q * 2048)), -7900,
                 7900);
}

inline int evaluate(const Pos& p) {
    if (!percent)
        return patterns::score(p);
    int v = score(p);
    if (percent == 100)
        return v;
    int q = (100 - percent) * patterns::score(p) + percent * v;
    return (q + (q < 0 ? -50 : 50)) / 100;
}
} // namespace storm::net
