// Storm | GPL-3.0
// Turn a win/loss/draw result into moves that make progress.
#pragma once
#include <chrono>
#include "extended.hpp"

namespace storm::conversion {

// The extended tables sometimes store only one side to move. They can also
// omit positions with a pending threat. A missing child may be a winning
// promotion or an attack, even when a quiet king move is already labelled.
class WinProof {
    using Clock = chrono::steady_clock;
    enum class Result { Proven, Rejected, Unknown };

    Clock::time_point deadline;
    int remaining = 4096;

    bool expired() const {
        return remaining <= 0 || Clock::now() >= deadline;
    }

    // The attacker needs one winning continuation. All defensive replies
    // must preserve the win. Reject a path that revisits the same position
    // as a progress proof, without declaring it a draw in the game.
    Result solve(const State& s, bool attacker, int depth) {
        if (expired())
            return Result::Unknown;
        --remaining;
        const Pos& p = s.p;
        if (s.repetition(2) || (s.quiet >= 50 && !pos::is_end(p)))
            return Result::Rejected;

        int value = extended::resolve(p);
        if (value != bb::Unknown)
            return value == (attacker ? bb::Win : bb::Loss) ? Result::Proven : Result::Rejected;
        if (!depth)
            return Result::Unknown;

        List moves;
        gen_moves(moves, p);
        Result decisive = attacker ? Result::Proven : Result::Rejected;
        Result result = attacker ? Result::Rejected : Result::Proven;
        for (auto m : moves) {
            if (expired())
                return Result::Unknown;
            Result child = solve(State(s, m), !attacker, depth - 1);
            if (child == decisive)
                return child;
            if (child == Result::Unknown)
                result = child;
        }
        return result;
    }

  public:
    WinProof(Clock::time_point start, double seconds) {
        // Leave the rest of the clock for the conversion search. An open
        // analysis still has a fixed bound on the number of proof nodes.
        auto allowance = chrono::duration<double>(clamp(seconds * 0.22, 0.0, 1e6));
        deadline = start + chrono::duration_cast<Clock::duration>(allowance);
    }

    // Here the opponent is the attacker. A timeout or a single
    // unproved move keeps the original set of possible escapes.
    bool allLost(const State& s, const vector<Move>& candidates) {
        for (auto m : candidates) {
            if (solve(State(s, m), true, 3) != Result::Proven)
                return false;
        }
        return !candidates.empty();
    }

    // Try the inexpensive one-ply proofs first. Work on a copy so an
    // interrupted or inconclusive proof leaves the search fallback intact.
    vector<Move> collect(const State& s, vector<Move> candidates) {
        vector<Move> wins;
        for (int depth : {1, 3, 5}) {
            if (candidates.empty() || expired() || (depth == 5 && wins.size() > 1))
                break;
            vector<Move> pending;
            for (auto m : candidates) {
                if (expired())
                    return wins;
                Result result = solve(State(s, m), false, depth);
                if (result == Result::Proven)
                    wins.push_back(m);
                if (result == Result::Unknown)
                    pending.push_back(m);
            }
            candidates.swap(pending);
        }
        return wins;
    }
};

// A table position has no history. Inspect the opponent's immediate
// replies too, since a new position can give the defender a way back.
enum class Risk { Fresh, Repeat, Draw };

inline Risk risk(const State& s) {
    if (s.repetition() || (s.quiet >= 50 && !pos::is_end(s.p)))
        return Risk::Draw;
    return s.repetition(2) ? Risk::Repeat : Risk::Fresh;
}

inline Risk replyRisk(const State& s, Move m) {
    State child(s, m);
    if (child.quiet < 3)
        return Risk::Fresh;
    Risk worst = risk(child);
    List replies;
    gen_moves(replies, child.p);
    for (auto r : replies) {
        worst = max(worst, risk(State(child, r)));
        if (worst == Risk::Draw)
            break;
    }
    return worst;
}

// Only rank moves already known to win. Moving a man or capturing resets
// the 25-move clock. Otherwise keep the least repetitive winning moves.
inline void preferProgress(const State& s, vector<Move>& wins) {
    if (wins.size() < 2)
        return;
    vector<Move> preferred;
    for (auto m : wins)
        if (move::is_conversion(m, s.p))
            preferred.push_back(m);
    if (preferred.empty() && s.quiet >= 2) {
        Risk best = Risk::Draw;
        for (auto m : wins) {
            Risk current = replyRisk(s, m);
            if (current < best) {
                preferred.clear();
                best = current;
            }
            if (current == best)
                preferred.push_back(m);
        }
    }
    if (!preferred.empty())
        wins.swap(preferred);
}

} // namespace storm::conversion
