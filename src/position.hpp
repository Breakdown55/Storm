// Storm | GPL-3.0
// The rules and the search use the same linked game history.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <sstream>
#include <vector>
#include <stdexcept>
#include "bb_base.hpp"
#include "bb_index.hpp"
#include "bb_comp.hpp"
#include "book.hpp"
#include "eval.hpp"
#include "fen.hpp"
#include "gen.hpp"
#include "hash.hpp"
#include "list.hpp"
#include "move.hpp"
#include "pos.hpp"
#include "var.hpp"
#include "util.hpp"
#include "hub.hpp"
#include "thread.hpp"
using namespace std;

struct State {
    Pos p;
    const State* parent = nullptr;
    int quiet = 0;   // king-only plies since the last conversion
    int left = 1000; // FMJD 6.3 and 6.4, even if a conversion intervenes

    explicit State(const Pos& start) : p(start) {
        limit();
    }

    State(const State& prev, Move m) : p(prev.p.succ(m)), parent(&prev) {
        if (!move::is_conversion(m, prev.p))
            quiet = prev.quiet + 1;
        left = prev.left < 1000 ? prev.left - 1 : 1000;
        limit();
    }

    void limit() {
        if (!p.king() || pos::size(p) > 4)
            return;
        for (auto side : {White, Black}) {
            if (!p.king(side) || bit::count(p.side(side)) != 1)
                continue;
            Side other = side_opp(side);
            if (!p.king(other))
                continue;
            // FMJD Annex 1 (2024), 6.3. The lone king must be the
            // only occupant of the long diagonal for the shorter clock.
            static const Bit diagonal = [] {
                Bit b;
                for (int n : {5, 10, 14, 19, 23, 28, 32, 37, 41, 46})
                    bit::set(b, square_from_std(n));
                return b;
            }();
            bool owns = (p.all() & diagonal) == p.side(side);
            left = min(left, bit::count(p.side(other)) == 3 && !owns ? 32 : 10);
        }
    }

    bool repetition(int count = 3) const {
        if (quiet < 4)
            return false;
        const State* s = this;
        for (int n = 2; n <= quiet; n += 2) {
            s = s->parent->parent;
            if (n >= 4 && s->p == p && --count == 1)
                return true;
        }
        return false;
    }

    string result() const {
        if (pos::is_end(p))
            return p.turn() == White ? "black" : "white";
        if (repetition())
            return "repetition";
        if (quiet >= 50)
            return "25-move";
        if (left <= 0)
            return "material-limit";
        return "playing";
    }

    uint64 key() const {
        // Include the remaining draw budget near an actual deadline.
        uint64 k = uint64(::hash::key(p));
        if (left < 1000 || quiet > 20)
            k ^= 0x9e3779b97f4a7c15ULL * min(50 - quiet, left);
        return k;
    }
};

inline Move legal(const Pos& p, const string& token) {
    List list;
    gen_moves(list, p);
    Move found = move::None;
    for (Move m : list) {
        string full = move::to_hub(m, p);
        if (full == token)
            return m;
        auto x = full.find('x');
        if (x != string::npos && full.substr(0, full.find('x', x + 1)) == token) {
            if (found != move::None)
                throw runtime_error("Ambiguous capture. Include captured squares.");
            found = m;
        }
    }
    if (found == move::None)
        throw runtime_error("Illegal move");
    return found;
}

inline uint64 perft(const Pos& p, int d) {
    if (!d)
        return 1;
    List list;
    gen_moves(list, p);
    if (d == 1)
        return list.size();
    uint64 n = 0;
    for (Move m : list)
        n += perft(p.succ(m), d - 1);
    return n;
}

// Reconstruct one legal landing sequence from a Hub move for PDN and the board.
// Victims stay occupied until the very last jump. Men never fly mid-capture.
inline bool route(const Pos& p, Square start, Square at, Square target, Bit victims, string& out) {
    if (!victims)
        return at == target;
    bool king = p.is_piece(start, King);
    auto occupied = bit::remove(p.all(), start);
    for (int inc : {-7, -6, 6, 7}) {
        int i = int(at) + inc;
        auto valid = [](int j) {
            return j >= 0 && j < 63 && (uint64(bit::Squares) >> j & 1);
        };
        if (king)
            while (valid(i) && !bit::has(occupied, Square(i)))
                i += inc;
        if (!valid(i) || !bit::has(victims, Square(i)))
            continue;
        Bit rest = bit::remove(victims, Square(i));
        for (int j = i + inc; valid(j) && !bit::has(occupied, Square(j)); j += inc) {
            string suffix;
            if (route(p, start, Square(j), target, rest, suffix)) {
                out = "x" + square_to_string(Square(j)) + suffix;
                return true;
            }
            if (!king)
                break;
        }
    }
    return false;
}

inline string path_of(const Pos& p, Move m) {
    if (!move::is_capture(m, p))
        return move::to_hub(m, p);
    string s;
    Square from = move::from(m, p);
    if (!route(p, from, from, move::to(m, p), move::captured(m, p), s))
        throw runtime_error("No legal jump sequence");
    return square_to_string(from) + s;
}
