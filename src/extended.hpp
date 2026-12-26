// Optional Kingsrow WLD v2 access. Storm, GPL-3.0.
// EGDB sources and license in egdb-intl. See NOTICE.md for details.
#pragma once
#include <immintrin.h>
#include "egdb-intl/egdb/egdb_intl.h"
#include "position.hpp"

namespace extended {
using namespace egdb_interface;
inline int pieces = 0, cacheMB = 192;
inline EGDB_DRIVER* driver = nullptr;
inline constexpr uint64 packedMask =
    1023ULL * (1ULL + (1ULL << 11) + (1ULL << 22) + (1ULL << 33) + (1ULL << 44));

inline uint64 pack(Bit b) {
    return _pdep_u64(_pext_u64(uint64(b), uint64(bit::Squares)), packedMask);
}

inline void init() {
    if (pieces <= 6)
        return;
    for (int s = 1; s <= 50; ++s)
        if (pack(bit::bit(square_from_std(s))) != (1ULL << (s - 1 + (s - 1) / 10)))
            throw runtime_error("Unexpected 10x10 square layout");
    string path = "data/wld";
    ifstream location("data/wld-path.txt");
    if (location && (!getline(location, path) || path.empty()))
        throw runtime_error("Empty WLD path");
    const string opts = "maxpieces=" + to_string(pieces);
    auto* db = egdb_open(opts.c_str(), cacheMB, path.c_str(), nullptr);
    if (!db)
        throw runtime_error("EGDB driver could not open the local WLD tables");
    int count = 0, side = 0;
    egdb_get_pieces(db, &count, &side);
    if (egdb_get_type(db) != EGDB_WLD_TUN_V2 || count != pieces || side < 5) {
        egdb_close(db);
        throw runtime_error("EGDB unexpected format or piece count " + to_string(count) + " / " +
                            to_string(side));
    }
    driver = db;
}

inline void close() {
    if (driver) {
        egdb_close(driver);
        driver = nullptr;
    }
}

// Unknown also covers cold pages for a cache-only request. Do not turn
// incomplete information into a draw or into a definitive bound.
inline int query(const Pos& p, bool cached) {
    const int n = pos::size(p);
    if (!driver || n > pieces || bit::count(p.white()) > 5 || bit::count(p.black()) > 5 ||
        pos::is_capture(p) || (n >= 7 && bit::count(p.king()) > 1 && pos::is_threat(p)))
        return bb::Unknown;
    EGDB_POSITION ep{pack(p.black()), pack(p.white()), pack(p.king())};
    const int value =
        egdb_lookup(driver, &ep, p.turn() == White ? EGDB_WHITE : EGDB_BLACK, cached ? 1 : 0);
    switch (value) {
        case EGDB_WIN:
            return bb::Win;
        case EGDB_DRAW:
            return bb::Draw;
        case EGDB_LOSS:
            return bb::Loss;
        default:
            return bb::Unknown;
    }
}

// At a game root, forced captures can lead to the complete six-piece
// database. A winning alternative is sufficient, other results require
// every branch to be known.
inline int resolve(const Pos& p) {
    if (bb::pos_is_load(p))
        return bb::probe(p);
    if (!driver || pos::size(p) > pieces)
        return bb::Unknown;
    if (!pos::is_capture(p))
        return query(p, false);
    List list;
    gen_captures(list, p);
    int best = bb::Loss;
    bool unknown = false;
    for (auto m : list) {
        int child = resolve(p.succ(m));
        if (child == bb::Loss)
            return bb::Win;
        if (child == bb::Draw)
            best = bb::Draw;
        if (child == bb::Unknown)
            unknown = true;
    }
    return unknown ? bb::Unknown : best;
}
}
