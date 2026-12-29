// Storm | GPL-3.0
#pragma once
#include <chrono>
#include <iomanip>
#include "memory.hpp"
#include "repertoire.hpp"
#include "neural.hpp"
#include "extended.hpp"
#include "conversion.hpp"
#include "experience.hpp"

namespace storm {
inline bool tactical = false;
// Only the last move of each line is a recommendation. The preceding
// moves describe a board position, regardless of how it was reached.
inline vector<Repertoire::Suggestion> defence;

inline void load_defence(const string& fileName) {
    ifstream file(fileName);
    if (!file)
        throw runtime_error("Missing " + fileName);
    string row;
    while (getline(file, row)) {
        istringstream line(row);
        string side, tok;
        if (!(line >> side) || side.front() == '#')
            continue;
        Pos p = pos::Start;
        Repertoire::Suggestion rec{p, move::None};
        while (line >> tok) {
            rec = {p, legal(p, tok)};
            p = p.succ(rec.move);
        }
        if (rec.move == move::None || side != (rec.p.turn() == White ? "W" : "B"))
            throw runtime_error("Bad opening study");
        for (const auto& old : defence)
            if (old.p == rec.p)
                throw runtime_error("Duplicate opening study in " + fileName);
        defence.push_back(rec);
    }
}

constexpr int WIN = 10000, TABLE = 9000, INF = 11000, MAXPLY = 110;

struct Stop {};

struct Limits {
    static constexpr uint64 Unlimited = uint64(1) << 60;
    int depth = 90;
    uint64 nodes = Unlimited;
    double seconds = 1e6, soft = 1e6;
    bool fixedMoveTime = false;
    bool interactive = true, analyze = false;

    // Reserve time for worker shutdown and Hub transport. Cap the reserve
    // for short searches. Opening lookups still use the full request.
    double searchTime(int overheadMs) const {
        if (analyze || !fixedMoveTime)
            return seconds;
        double reserve = min(overheadMs * 0.001, seconds * 0.15);
        return max(0.001, seconds - reserve);
    }
};

inline int moveOverheadMs = 12;

struct PV {
    int n = 0;
    Move line[MAXPLY + 1];

    void put(Move m, const PV& tail) {
        line[0] = m;
        n = 1 + tail.n;
        copy_n(tail.line, tail.n, line + 1);
    }

    string text(Pos p) const {
        string s;
        for (int i = 0; i < n; i++) {
            if (i)
                s += ' ';
            s += move::to_hub(line[i], p);
            p = p.succ(line[i]);
        }
        return s;
    }
};

struct Result {
    int depth = 0, score = 0;
    Move move = move::None;
    string line, source = "search";
    int bonus = 0;
    bool lower = false;
};

struct Team {
    chrono::steady_clock::time_point start = chrono::steady_clock::now();
    Limits limit;
    double stopAfter = 1e6;
    double readUntil = 1e6;
    atomic_flag diskBusy = ATOMIC_FLAG_INIT;
    atomic<bool> stop{false};
    atomic<uint64> nodes{0};
    atomic<uint64> unclaimed{0};
    int probeSize = 0;
    int extraSize = 0;
    atomic<uint64> extraHits{0};
    uint64 salt = 0;
    bool fight = false;
    Side us = White;
    uint8_t difficulty[4096]{};

    bool preferPressure() const {
        // Sprint uses a neutral evaluation, including exact table draws.
        // Leave the optional challenge mode's preferences available.
        return fight && repertoire.challenges;
    }

    int draw(const Pos& p) const {
        return !preferPressure() ? 0 : p.turn() == us ? -4 : 4;
    }

    int assess(const Pos& p, int v) const {
        if (!preferPressure())
            return v;
        // A small trade preference, neutral as material diminishes.
        int pressure = clamp((bit::count(p.man()) - 20) / 4, -3, 4);
        return clamp(v + (p.turn() == us ? pressure : -pressure), -8000, 8000);
    }

    vector<Move> roots;

    // A forced recapture may pull the only home guard away. Identify
    // those trades once, before the workers start. A voluntary departure
    // and a choice of captures are outside the scope of this extension.
    vector<pair<Move, int>> exposed;

    void findExposedTrades(const Pos& start) {
        if (start.king() || pos::size(start) <= 10 || pos::size(start) > 24 ||
            var::Variant != var::Normal)
            return;
        for (Move move : roots) {
            Pos p = start.succ(move);
            int mask = 0;
            for (int i = 0; i < 4 && !p.king() && pos::size(p) > 9; ++i) {
                List jumps;
                gen_captures(jumps, p);
                if (jumps.size() != 1)
                    break;
                Side side = p.turn();
                Bit home = p.man(side) & bit::rank(0, side);
                if ((home & uint64(jumps[0])) && bit::count(home) == 1)
                    mask |= 1 << side;
                p = p.succ(jumps[0]);
            }
            if (mask && !p.king() && bit::count(start.white()) - bit::count(p.white()) ==
                                        bit::count(start.black()) - bit::count(p.black()))
                exposed.emplace_back(move, mask);
        }
    }

    double elapsed() const {
        return chrono::duration<double>(chrono::steady_clock::now() - start).count();
    }

    void report(const Result& r) const {
        const double t = elapsed();
        ostringstream out;
        out << "info depth=" << r.depth << " score=" << fixed << setprecision(2) << r.score / 100.0
            << " nodes=" << nodes.load() << " time=" << setprecision(3) << t
            << " source=" << r.source << " pv=\"" << r.line << "\"";
        if (r.lower)
            out << " bound=lower";
        if (r.source == "search")
            out << " challenge=" << r.bonus;
        out << " tablehits=" << extraHits.load(memory_order_relaxed);
        hub::write(out.str());
    }
};

struct Worker {
    Team& team;
    int id;
    int exposed = 0;
    Ordering order;
    uint64 pending = 0;
    uint64 batch = 512;
    Result last, partial;
    Move rootBest = move::None;

    explicit Worker(Team& t, int i) : team(t), id(i) {
        if (!evalStorage[i])
            evalStorage[i] = make_unique<EvalSlot[]>(1 << cacheBits);
        scores = evalStorage[i].get();
    }

    // Keep the complete board so collisions never substitute another score.
    // This is static evaluation only. No search bounds, clocks, history,
    // draw preferences or mate distances are stored here.
    struct EvalSlot {
        uint64 white, black, kings;
        int v;
    };

    static constexpr int cacheBits = 15;
    // The Hub runs one search at a time, with an immutable network and
    // evaluation percentage. Only worker i accesses its own storage.
    static inline unique_ptr<EvalSlot[]> evalStorage[16];
    EvalSlot* scores;

    int assess(const Pos& p) {
        if (!net::percent && !p.king())
            return team.assess(p, patterns::score(p));
        const uint64 white = uint64(p.white()) | (uint64(p.turn()) << 63);
        const uint64 black = p.black(), kings = p.king();
        uint64 tag = white * 0x9e3779b97f4a7c15ULL ^ black * 0xd6e8feb86659fd93ULL ^
                     kings * 0x94d049bb133111ebULL;
        tag ^= tag >> 33;
        auto& slot = scores[(tag * 0xbf58476d1ce4e5b9ULL) >> (64 - cacheBits)];
        if (slot.white != white || slot.black != black || slot.kings != kings)
            slot = {white, black, kings, net::evaluate(p)};
        return team.assess(p, slot.v);
    }

    // For a fixed node budget, reserve disjoint blocks across workers.
    // Reporting a completed iteration does not grant a fresh block.
    void reserveBatch() {
        if (team.limit.nodes == Limits::Unlimited)
            return;
        uint64 left = team.unclaimed.load(memory_order_relaxed);
        do {
            if (!left)
                throw Stop{};
            batch = min<uint64>(512, left);
        } while (!team.unclaimed.compare_exchange_weak(left, left - batch, memory_order_relaxed));
    }

    void flush() {
        team.nodes.fetch_add(pending, memory_order_relaxed);
        if (team.limit.nodes != Limits::Unlimited)
            batch -= pending;
        pending = 0;
    }

    void tick() {
        if (++pending < batch)
            return;
        flush();
        if (id == 0 && team.limit.interactive && has_input()) {
            string cmd;
            if (peek_line(cmd) && cmd == "ping") {
                get_line(cmd);
                hub::write("pong");
            } else if (cmd == "stop" || cmd == "quit")
                team.stop = true;
        }
        if (team.stop.load(memory_order_relaxed) ||
            team.nodes.load(memory_order_relaxed) >= team.limit.nodes ||
            team.elapsed() >= team.stopAfter) {
            team.stop = true;
            throw Stop{};
        }
        reserveBatch();
    }

    int dbScore(const Pos& p, int ply) {
        int result = bb::value_nega(bb::probe(p), White);
        return result ? (TABLE - ply) * result : team.draw(p);
    }

    int extraScore(const Pos& p, int ply, bool cached) {
        // Workers keep searching if another one is fetching a cold block.
        // Don't start disk I/O close to a fixed move deadline. A missing
        // entry stays unknown and the normal search continues below.
        const bool timed = !cached && team.limit.fixedMoveTime && !team.limit.analyze;
        const bool reader = timed && team.elapsed() < team.readUntil &&
                            !team.diskBusy.test_and_set(memory_order_acquire);
        const int raw = extended::query(p, timed ? !reader : cached);
        if (reader)
            team.diskBusy.clear(memory_order_release);
        if (raw == bb::Unknown)
            return -INF;
        team.extraHits.fetch_add(1, memory_order_relaxed);
        return raw == bb::Draw ? team.draw(p) : bb::value_nega(raw, White) * (TABLE - ply);
    }

    static constexpr int diversionPly = 12, diversionSteps = 4;

    // Called only for a unique legal capture. The previous quiet move must
    // have offered the exact man now taken. A different man must gain a
    // first step previously covered by the departing guard.
    static int diversionDepth(const State& s, Move jump, const Pos& after) {
        const Pos& p = s.p;
        if (!s.parent || p.king() || after.king() || pos::size(p) > 20 ||
            var::Variant != var::Normal)
            return 0;
        const Pos& before = s.parent->p;
        const Side defender = p.turn(), runner = after.turn();
        const uint64 taken = uint64(jump) & p.side(runner);
        if (before.side(defender) != p.side(defender) || (taken & before.all()) ||
            ml::bit_count(taken) != 1)
            return 0;

        const auto advance = [runner](uint64 men) {
            return runner == White ? (men >> I1) | (men >> J1) : (men << I1) | (men << J1);
        };
        const auto guarded = [](uint64 men, uint64 empty) {
            return ((men << I1) & (empty >> I1)) | ((men >> I1) & (empty << I1)) |
                   ((men << J1) & (empty >> J1)) | ((men >> J1) & (empty << J1));
        };
        const uint64 guard = uint64(jump) & p.side(defender);
        uint64 steps = advance(after.man(runner)) & before.empty() &
                       guarded(guard, before.empty());
        if (!steps)
            return 0;
        const uint64 safe = after.empty() & ~guarded(after.man(defender), after.empty());
        steps &= safe;
        if (!steps || pos::is_capture(after))
            return 0;

        // Static path only. Search all legal replies for the actual score.
        // A depth floor covers the crown and one response at nominal depth.
        const uint64 crown = bit::rank(Rank_Size - 1, runner);
        for (int pushes = 1; steps && pushes <= diversionSteps; ++pushes) {
            if (steps & crown)
                return 2 * pushes;
            steps = advance(steps) & safe;
        }
        return 0;
    }

    // A quiet sacrifice can pull a new king off the promotion row.
    // Every legal jump must allow a legal recapture of that king.
    static bool trapsKing(const Pos& offered) {
        if (!pos::is_capture(offered))
            return false;
        List jumps;
        gen_captures(jumps, offered);
        for (Move jump : jumps) {
            Pos after = offered.succ(jump);
            Bit king = after.king(offered.turn());
            List replies;
            gen_captures(replies, after);
            if (none_of(replies.begin(), replies.end(), [&](Move reply) {
                    return move::captured(reply, after) & king;
                }))
                return false;
        }
        return true;
    }

    // Keep extra move lists off the recursive search stack.
    [[gnu::noinline]] static void addKingTraps(List& moves, const Pos& p) {
        List offers;
        gen_moves(offers, p);
        for (Move m : offers)
            if (!list::has(moves, m) && trapsKing(p.succ(m)))
                moves.add(m);
    }

    // Follow compulsory captures to quiet leaves. One extra full-width ply
    // when threatened, plus selective sacrificial pitches and crowning moves.
    template <bool Guard = false>
    int qsearch(const State& s, int a, int b, int ply, int distance, PV& pv) {
        tick();
        pv.n = 0;
        const Pos& p = s.p;
        if (!p.side(p.turn()))
            return ply - WIN;
        if (s.left <= 0 || s.quiet >= 50)
            return pos::is_end(p) ? ply - WIN : team.draw(p);
        if (ply >= MAXPLY)
            return assess(p);
        if (pos::size(p) <= team.probeSize)
            return dbScore(p, ply);
        if (pos::size(p) <= team.extraSize && pos::size(p) > 6) {
            int v = extraScore(p, ply, true);
            if (v != -INF)
                return v;
        }
        int best = -INF;
        List moves;
        gen_captures(moves, p);
        // A reduced offer can put the compulsory jump at the horizon.
        // Check before promotions and pitches are appended to an empty list.
        const bool checkDiversion = Guard && moves.size() == 1 && distance <= 1 &&
                                    ply && ply <= diversionPly && (exposed & (1 << p.turn()));
        if (!moves.size()) {
            if (!can_move(p, p.turn()))
                return ply - WIN;
            const bool danger = (!distance || (!p.king() && distance < 12)) && pos::is_threat(p);
            if (distance == 0 && danger)
                return pvs<Guard>(s, 1, a, b, ply, 0, pv, false);
            {
                best = assess(p);
                if (best >= b)
                    return best;
                a = max(best, a);
                if (distance < 5 && (p.man(p.turn()) & bit::rank(8, p.turn())))
                    gen_promotions(moves, p);
                if (!p.king()) {
                    if (!danger && distance < 12)
                        add_sacs(moves, p);
                } else if (b > a + 1 && s.parent && !s.parent->p.king()) {
                    // Check the first promotion when refining a score.
                    // Leave narrow cutoff searches on the regular path.
                    addKingTraps(moves, p);
                }
            }
        }
        for (auto m : moves) {
            PV child;
            State next(s, m);
            const int depth = checkDiversion ? diversionDepth(s, m, next.p) : 0;
            int v = depth ? -pvs<Guard>(next, depth, -b, -a, ply + 1, move::index(m, p), child)
                          : -qsearch<Guard>(next, -b, -a, ply + 1, distance + 1, child);
            if (v > best) {
                best = v;
                if (v > a && v < b)
                    pv.put(m, child);
                if (v >= b)
                    break;
                a = max(a, v);
            }
        }
        return best;
    }

    // Detect a series of offers followed by a large capture. This is only
    // an extension hint. Normal search must still establish the score.
    bool hasShot(const Pos& p, Side attacker, int offers, int balance, int remaining) {
        tick();
        if (p.king() || !remaining)
            return false;
        List list;
        gen_captures(list, p);
        if (p.turn() != attacker) {
            // The first offer can leave two equal-length captures.
            // Extend a possible shot after either response.
            // Verify the result with the real search.
            if (remaining == 10 && list.size() == 2) {
                constexpr bool requireBoth = false;
                for (auto m : list) {
                    int count = bit::count(move::captured(m, p));
                    bool shot =
                        hasShot(p.succ(m), attacker, offers, balance - count, remaining - 1);
                    if (shot != requireBoth)
                        return shot;
                }
                return requireBoth;
            }
            if (list.size() != 1)
                return false;
            int count = bit::count(move::captured(list[0], p));
            return hasShot(p.succ(list[0]), attacker, offers, balance - count, remaining - 1);
        }
        if (list.size()) {
            for (auto m : list) {
                int count = bit::count(move::captured(m, p));
                if (count >= 4 && balance + count >= 0)
                    return true;
                if (hasShot(p.succ(m), attacker, offers, balance + count, remaining - 1))
                    return true;
            }
        } else if (offers) {
            gen_moves(list, p);
            for (auto m : list) {
                auto q = p.succ(m);
                if (pos::is_capture(q) && hasShot(q, attacker, offers - 1, balance, remaining - 1))
                    return true;
            }
        }
        return false;
    }

    // A king can take different sets of pieces between the same two
    // squares. Cache a capture's one-based index in generator order.
    // Quiet moves keep their from/to code. A position cannot have both.
    static Move cachedMove(const Pos& p, const List& moves, int hint) {
        if (!moves.size() || !hint)
            return move::None;
        if (move::is_capture(moves[0], p))
            return hint <= moves.size() ? moves[hint - 1] : move::None;
        return list::find_index(moves, Move_Index(hint), p);
    }

    // Keep the original capture slots intact. A score below any legal
    // ordering score marks a capture already visited in this node.
    static int nextCapture(const List& moves) {
        int best = 0;
        for (int i = 1; i < moves.size(); ++i)
            if (moves.score(i) > moves.score(best))
                best = i;
        return best;
    }

    template <bool Guard = false>
    int pvs(const State& s, int d, int a, int b, int ply, int prev, PV& pv, bool pruning = true,
            Move exclude = move::None) {
        pv.n = 0;
        if (s.quiet >= 4 && s.repetition())
            return team.draw(s.p);
        if (d <= 0)
            return qsearch<Guard>(s, a, b, ply, 0, pv);
        tick();
        const Pos& p = s.p;
        if (!p.side(p.turn()))
            return ply - WIN;
        if (s.left <= 0 || s.quiet >= 50)
            return pos::is_end(p) ? ply - WIN : team.draw(p);
        if (ply >= MAXPLY)
            return assess(p);
        if (pos::size(p) <= team.probeSize)
            return dbScore(p, ply);
        if (ply && pos::size(p) <= team.extraSize && pos::size(p) > 6) {
            int v = extraScore(p, ply, ply > 2 && d < 6);
            if (v != -INF)
                return v;
        }
        int initial = a;
        bool wide = b > a + 1, root = ply == 0;
        // Men-only positions cannot repeat and have no draw clock.
        // Mix their bitboards directly to avoid six large table reads.
        uint64 key;
        if (!p.king() && s.left == 1000) {
            uint64 z = uint64(p.white()) * 0x9e3779b97f4a7c15ULL;
            uint64 y = uint64(p.black()) * 0xd6e8feb86659fd93ULL;
            z ^= ((y >> 29) | (y << 35)) ^ (uint64(p.turn()) * 0x94d049bb133111ebULL);
            z = (z ^ (z >> 31)) * 0xbf58476d1ce4e5b9ULL;
            key = (z ^ (z >> 30)) ^ team.salt;
        } else
            key = s.key() ^ team.salt;
        Hit h = exclude == move::None ? cache.get(key, ply) : Hit{};
        if (!root && h.depth >= d && (!wide || h.bound != Exact) && h.cuts(a, b))
            return h.value;
        if (!root && ((h.value > 8000 && h.value >= b && h.bound == Lower) ||
                      (h.value < -8000 && h.value <= a && h.bound == Upper)))
            return h.value;
        bool reuseExact = true;
        // Near the root, re-examine the expected reply at the current
        // window even when a worker finished an earlier selective line.
        reuseExact = ply >= 5 || h.depth >= d + 3;
        if (reuseExact && !root && wide && h.bound == Exact && h.depth >= d && h.move && !s.quiet) {
            // Reuse an already-completed PV subtree. Recover the reply for
            // display, checking it against the actual generated move list.
            List replies;
            gen_moves(replies, p);
            Move reply = cachedMove(p, replies, h.move);
            if (reply != move::None) {
                pv.line[0] = reply;
                pv.n = 1;
                return h.value;
            }
        }
        List moves;
        if (root) {
            for (auto m : team.roots)
                moves.add(m);
            // The root list may be restricted by table results. Use its
            // own ordering for the previous iteration's full capture.
            if (move::is_capture(moves[0], p))
                h.move = rootBest == move::None ? 0 : 1 + list::find(moves, rootBest);
            else if (rootBest != move::None)
                h.move = move::index(rootBest, p);
        } else {
            gen_moves(moves, p);
            if (!moves.size())
                return ply - WIN;
            if (ply + 2 - WIN >= b)
                return ply + 2 - WIN;
        }
        // Reduced verification search. Passing a turn is unsafe in draughts.
        if (pruning && !wide && d >= 3 && abs(b) < 7700 && exclude == move::None &&
            moves.size() > 1) {
            const int margin = 9 * d + 2, threshold = b + margin;
            if (!(h.bound == Upper && h.depth >= d * 2 / 5 && h.value < threshold)) {
                PV trial;
                int value = pvs<Guard>(s, d * 2 / 5, threshold - 1, threshold, ply, prev, trial, false);
                if (value >= threshold)
                    return min(7999, value - margin);
            }
        }
        const bool capture = move::is_capture(moves[0], p);
        int first = order.first(p, moves, capture ? -1 : h.move, prev, ply);
        if (capture && h.move && h.move <= moves.size())
            first = h.move - 1;
        int best = -INF, seen = 0, bestCode = 0;
        for (int i = 0; i < moves.size(); i++) {
            // A cutoff on the first move avoids sorting the rest.
            if (i == 1 && !capture)
                moves.sort();
            int slot = i == 0 ? first : i;
            if (capture && moves.size() > 1) {
                if (i)
                    slot = nextCapture(moves);
                moves.set_score(slot, -32767);
            }
            auto m = moves[slot];
            if (m == exclude)
                continue;
            int code = move::index(m, p);
            int cacheCode = capture ? slot + 1 : code;
            int extra = (moves.size() == 1);
            if (wide && !root && !seen && !extra && exclude == move::None && d >= 8 &&
                h.move == cacheCode && (h.bound == Lower || h.bound == Exact) && h.depth >= d - 3 &&
                abs(h.value) < 7700) {
                PV trial;
                int cut = h.value - 32;
                if (pvs<Guard>(s, (d - 1) / 2, cut - 1, cut, ply, prev, trial, false, m) < cut)
                    ++extra;
            }
            State child(s, m);
            if (Guard && root) {
                exposed = 0;
                for (const auto& trade : team.exposed)
                    if (trade.first == m)
                        exposed = trade.second;
            }
            // Search a potential breakthrough before reducing it. A man that
            // reaches the penultimate row cannot repeat that step.
            bool runner = tactical && !capture && !extra && !p.king() &&
                          (child.p.man(p.turn()) & bit::rank(8, p.turn()) & ~p.man(p.turn()));
            if (runner && !pos::is_capture(child.p) && d <= 7)
                extra = 1;
            // Allocate a subset of workers to combinations. Other workers
            // keep the standard depth progression and share the hash table.
            bool specialist = (id % 4 == 1);
            if (specialist && ply <= 5 && (wide || ply <= 3) && d >= 3 && !extra && !capture &&
                !p.king() && pos::is_capture(child.p) && hasShot(child.p, p.turn(), 2, 0, 10))
                extra = 4;
            int next = d - 1 + extra;
            // Use the same floor after a forced jump in the ordinary search.
            // A longer existing search keeps its depth without stacking bonuses.
            if (Guard && capture && moves.size() == 1 && !root && ply <= diversionPly &&
                next < 2 * diversionSteps && (exposed & (1 << p.turn())))
                next = max(next, diversionDepth(s, m, child.p));
            int reduction = 0;
            if (seen >= (wide ? 3 : 1) && d >= 2 && !capture && !move::is_promotion(m, p) &&
                !extra) {
                reduction = 1 + (!wide && seen >= 4) + (seen >= 6 && d >= 8 && !wide);
                int history = moves.score(i);
                if (history > 6200 && d >= 4 && reduction > 1)
                    --reduction;
                if (history < -5600 && d >= 5 && !wide && seen >= 3)
                    ++reduction;
                if (tactical) {
                    if (wide && d <= 2)
                        reduction = 0;
                    if (reduction >= 3 && pos::is_capture(child.p))
                        --reduction;
                    if (runner)
                        reduction = 0;
                } else if (reduction > 2 && pos::is_capture(child.p))
                    --reduction;
                // At narrow windows, spend one ply less on later quiet
                // moves unless history, a forced reply or a capture argues
                // for retaining depth. An alpha raise gets full depth below.
                if (!wide && seen >= 3 && d >= 4 && history < 3500 && !pos::is_capture(child.p))
                    ++reduction;
                reduction = clamp(reduction, 0, next);
            }
            PV sub;
            int val;
            // A small preference at the root only. Shift both bounds so a
            // quieter option still wins when it really scores better.
            int bonus = root ? team.difficulty[code] : 0;
            const int lo = a - bonus, hi = b - bonus;
            if (!seen)
                val = -pvs<Guard>(child, next, -hi, -lo, ply + 1, code, sub, pruning);
            else {
                val = -pvs<Guard>(child, next - reduction, -lo - 1, -lo, ply + 1, code, sub, pruning);
                if (val > lo && (reduction || (wide && val < hi)))
                    val = -pvs<Guard>(child, next, -hi, -lo, ply + 1, code, sub, pruning);
            }
            if (abs(val) < 7990)
                val += bonus;
            ++seen;
            if (val > best) {
                best = val;
                bestCode = cacheCode;
                if (root || (wide && val > a && val < b))
                    pv.put(m, sub);
                // If a new principal move has finished searching, keep it
                // even if the next root move hits the wall-clock limit.
                if (root && id == 0 && d > 1 && val > initial && val < b) {
                    partial = {d, val, m, pv.text(p), "search", bonus};
                } else if (root && id == 0 && val >= b) {
                    // A win can exceed the aspiration window before any move
                    // scores inside it. Keep that lower bound if the wider
                    // search is interrupted. Ordinary estimates must improve
                    // on a move already accepted at this depth.
                    if ((partial.depth == d && val > partial.score) ||
                        (partial.depth < d && val > 8000 && val > last.score))
                        partial = {d, val, m, pv.text(p), "search", bonus, true};
                }
                if (val >= b) {
                    if (!capture && !root && moves.size() > 1 && exclude == move::None)
                        order.record(p, m, moves, i, prev, d, ply);
                    break;
                }
                a = max(a, val);
            }
        }
        if (!root && exclude == move::None)
            cache.save(key, ply, d, best, best > initial ? bestCode : 0,
                       best >= b         ? Lower
                       : best <= initial ? Upper
                                         : Exact);
        return best;
    }

    // Estimate how many adequate defences each move leaves. Run once, before
    // helpers start. No bonus for a forced reply or for an obvious capture.
    void challenge(const State& s) {
        const double deadline = min(0.025, team.limit.seconds * 0.03);
        const int depth = team.limit.seconds >= 0.5 ? 4 : 3;
        uint8_t pref[4096]{};
        for (auto m : team.roots) {
            State reply(s, m);
            List replies;
            gen_moves(replies, reply.p);
            if (replies.size() < 4 || move::is_capture(replies[0], reply.p))
                continue;
            int scores[128], n = 0, lowest = INF;
            for (auto r : replies) {
                if (team.elapsed() >= deadline)
                    return;
                PV pv;
                int value = pvs(State(reply, r), depth, -65, 95, 2, move::index(r, reply.p), pv);
                scores[n++] = value;
                lowest = min(lowest, value);
            }
            if (lowest < -32 || lowest > 45)
                continue;
            int close = 0, safe = 0;
            for (int j = 0; j < n; j++) {
                close += scores[j] <= lowest + 10;
                safe += scores[j] <= lowest + 30;
            }
            int bonus = (close == 1   ? 3
                         : close == 2 ? 1
                                      : 0) +
                        (safe == 1      ? 3
                         : safe == 2    ? 2
                         : 2 * safe < n ? 1
                                        : 0);
            pref[move::index(m, s.p)] = uint8_t(bonus);
        }
        copy_n(pref, 4096, team.difficulty);
    }

    void run(const State& s) {
        rootBest = team.roots[id % team.roots.size()];
        try {
            reserveBatch();
            for (int d = 1; d <= team.limit.depth; d++) {
                if (team.stop)
                    break;
                if (id && d >= 4 && d < team.limit.depth && (d + id) % 4 == 0)
                    continue;
                PV pv;
                int delta = d < 5 || abs(last.score) > 7500 ? INF : 13;
                int lo = max(-INF, last.score - delta), hi = min(INF, last.score + delta);
                int value;
                for (;;) {
                    // Keep the common search free of diversion checks.
                    value = team.exposed.empty() ? pvs(s, d, lo, hi, 0, 0, pv)
                                                 : pvs<true>(s, d, lo, hi, 0, 0, pv);
                    if (pv.n && value > lo)
                        rootBest = pv.line[0];
                    if (value > lo && value < hi)
                        break;
                    delta *= 2;
                    if (value <= lo)
                        lo = max(-INF, value - delta);
                    if (value >= hi)
                        hi = min(INF, value + delta);
                }
                flush();
                bool stable = last.move == rootBest && abs(value - last.score) < 15;
                last = {d, value, rootBest, pv.text(s.p), "search"};
                last.bonus = team.difficulty[move::index(rootBest, s.p)];
                if (id == 0) {
                    team.report(last);
                    if (team.elapsed() >= team.limit.soft * (stable ? 0.8 : 1.35) ||
                        abs(value) >= WIN - MAXPLY)
                        break;
                }
            }
        } catch (const Stop&) {
            if (partial.depth > last.depth && partial.move != move::None)
                last = partial;
        }
        flush();
        // Other workers may still be using the last reserved batches.
        if (!id && team.unclaimed.load(memory_order_relaxed) != 0)
            team.stop = true;
    }
};

inline Result choose(const State& s, const Limits& limit) {
    Team team;
    team.limit = limit;
    team.stopAfter = limit.searchTime(moveOverheadMs);
    if (limit.fixedMoveTime && !limit.analyze)
        team.readUntil = team.stopAfter - min(0.025, team.stopAfter * 0.18);
    team.unclaimed.store(limit.nodes, memory_order_relaxed);
    auto& p = s.p;
    if (s.result() != "playing")
        return {};
    List moves;
    gen_moves(moves, p);
    // Table entries have no game history. Each king cycle takes at
    // least four plies, so a third occurrence needs at least eight.
    vector<Move> draws;
    if (s.quiet >= 7 || s.left <= 1) {
        for (auto m : moves) {
            State child(s, m);
            if ((child.quiet >= 50 || child.left <= 0 || child.repetition()) &&
                !pos::is_end(child.p))
                draws.push_back(m);
        }
    }
    auto endsDrawn = [&](Move m) {
        return find(draws.begin(), draws.end(), m) != draws.end();
    };
    team.probeSize = var::BB_Size;
    int table = bb::Unknown;
    team.us = p.turn();
    team.fight = repertoire.pressure && !limit.analyze && !bb::pos_is_load(p);
    // Position scores in practical play depend on our colour. Never reuse
    // them for the opposite colour or for objective analysis.
    if (team.fight)
        team.salt = team.us == White ? 0xb62830de4a79f0cbULL : 0x9bdb4c63766e5447ULL;
    if (bb::pos_is_load(p)) {
        table = bb::probe(p);
        // Keep WLD-optimal moves, then search for the fastest conversion.
        team.probeSize = pos::size(p) - 1;
        team.salt = 0x827ab9ec21f127c5ULL * pos::size(p);
        for (auto m : moves)
            if (bb::value_age(bb::probe(p.succ(m))) == table)
                team.roots.push_back(m);
    } else if (extended::driver) {
        team.extraSize = extended::pieces;
        if (pos::size(p) <= team.extraSize) {
            // A table result for the current size leaves conversion distance
            // unspecified. If every child is known, restrict root moves to
            // optimal ones and search for progress up to the next conversion.
            bool complete = true;
            int best = -2;
            vector<Move> unresolved;
            for (auto m : moves) {
                int child = extended::resolve(p.succ(m));
                if (child == bb::Unknown) {
                    complete = false;
                    unresolved.push_back(m);
                    continue;
                }
                int value = -bb::value_nega(child, White);
                if (value > best) {
                    best = value;
                    team.roots.clear();
                }
                if (value == best)
                    team.roots.push_back(m);
            }
            int parent = !complete && best < 1 ? extended::query(p, false) : bb::Unknown;
            // A table win doesn't say how to make progress. Check missing
            // alternatives before settling for the first labelled king move.
            if (!complete && p.king()) {
                bool knownWin = best == 1 || (parent == bb::Win && unresolved.size() > 1);
                bool threatened = parent == bb::Unknown && pos::is_threat(p) &&
                                  bit::count(p.side(p.turn())) > bit::count(p.side(side_opp(p.turn())));
                if (knownWin || threatened) {
                    conversion::WinProof proof(team.start, team.stopAfter);
                    auto wins = proof.collect(s, unresolved);
                    if (!wins.empty()) {
                        if (best < 1)
                            team.roots.clear();
                        best = 1;
                        team.roots.insert(team.roots.end(), wins.begin(), wins.end());
                    }
                }
            }
            // One-sided coverage can leave only immediate sacrifices
            // unlabelled. If the opponent can prove a win after every
            // missing child too, search all defenses for the longest hold.
            if (!complete && best < 0 && parent == bb::Unknown && p.king() &&
                bit::count(p.side(p.turn())) < bit::count(p.side(side_opp(p.turn())))) {
                conversion::WinProof proof(team.start, team.stopAfter);
                if (proof.allLost(s, unresolved))
                    parent = bb::Loss;
            }
            // If every labelled win ends immediately in a draw, the
            // parent win can no longer justify pruning unlabelled moves.
            if (!complete && best == 1 && !draws.empty() &&
                all_of(team.roots.begin(), team.roots.end(), endsDrawn)) {
                best = 0;
                parent = bb::Unknown;
                team.roots.resize(1);
            }
            // An excluded child does not invalidate other exact information.
            // A known draw with a proven drawing move is safe. If the result
            // requires a better move, it must be in the unresolved subset.
            if (!complete && best < 1) {
                if (parent == bb::Draw && best == 0)
                    complete = true;
                else if (parent == bb::Loss) {
                    team.roots.clear();
                    for (auto m : moves)
                        team.roots.push_back(m);
                    best = -1;
                    complete = true;
                } else {
                    if (parent == bb::Win || best < 0)
                        team.roots.clear();
                    team.roots.insert(team.roots.end(), unresolved.begin(), unresolved.end());
                    if ((parent == bb::Win || parent == bb::Draw) && unresolved.size() == 1) {
                        best = bb::value_nega(parent, White);
                        complete = true;
                    }
                }
            }
            if (best == 1 || complete) {
                if (best == 1)
                    conversion::preferProgress(s, team.roots);
                table = bb::value_from_nega(best);
                team.extraSize = pos::size(p) - 1;
                team.salt = 0x827ab9ec21f127c5ULL * pos::size(p);
                ++team.extraHits;
            }
        }
        if (team.roots.empty())
            for (auto m : moves)
                team.roots.push_back(m);
    } else
        for (auto m : moves)
            team.roots.push_back(m);
    if (team.roots.empty())
        throw runtime_error("Endgame table and legal moves disagree");
    auto instant = [&](Move m, int v, string why) {
        Result r{0, v, m, move::to_hub(m, p), why};
        team.report(r);
        return r;
    };
    if (!draws.empty()) {
        if (draws.size() == size_t(moves.size()) || table == bb::Loss)
            return instant(draws.front(), 0, "rule");
        if (table == bb::Win) {
            auto end = remove_if(team.roots.begin(), team.roots.end(), endsDrawn);
            if (end == team.roots.begin())
                return instant(draws.front(), 0, "rule");
            team.roots.erase(end, team.roots.end());
        } else if (table == bb::Unknown &&
                   none_of(team.roots.begin(), team.roots.end(), endsDrawn)) {
            // A partial table can exclude a nominal loss that draws now.
            team.roots.push_back(draws.front());
        }
    }
    int wdl = table == bb::Unknown ? 0 : TABLE * bb::value_nega(table, White);
    if (!limit.analyze && team.roots.size() == 1)
        return instant(team.roots[0], wdl, table == bb::Unknown ? "forced" : "table");
    if (table == bb::Draw && !limit.analyze && bb::pos_is_load(p)) {
        // Prefer moves with the fewest drawing replies.
        int minReplies = 100000;
        Move pick = team.roots[0];
        for (auto m : team.roots) {
            Pos q = p.succ(m);
            List replies;
            gen_moves(replies, q);
            int count = 0;
            for (auto r : replies)
                if (bb::probe(q.succ(r)) == bb::Draw)
                    count++;
            if (count < minReplies) {
                minReplies = count;
                pick = m;
            }
        }
        return instant(pick, 0, "table");
    }
    if (var::Book && !limit.analyze && draws.empty() &&
        table == bb::Unknown && !bb::pos_is_load(p)) {
        bool hint = false;
        // A deeper live search can override any of these offline studies.
        const auto* study = defence23.find(p);
        const char* studyName = "defence23";
        if (const auto* correction = defence40.find(p)) {
            study = correction;
            studyName = "defence40";
        }
        if (const auto* newer = studies35.find(p)) {
            study = newer;
            studyName = "studies35";
        }
        if (!study) {
            study = initiative37.find(p);
            studyName = "initiative37";
        }
        if (!study) {
            study = pressure26.find(p);
            studyName = "pressure26";
        }
        if (const auto* entry = study) {
            auto it = find(team.roots.begin(), team.roots.end(), entry->move);
            if (it != team.roots.end()) {
                if (limit.seconds <= 1.0 &&
                    entry->nodes >= 8000000.0 * limit.seconds * var::Threads)
                    return instant(entry->move, 0, studyName);
                rotate(team.roots.begin(), it, it + 1);
                hint = true;
            }
        }
        if (!hint)
            for (auto& rec : defence)
                if (rec.p == p && rec.p.turn() == p.turn() && list::has(moves, rec.move))
                    return instant(rec.move, 0, "repertoire");
        if (!hint)
            if (const auto* entry = experience.find(p)) {
                auto it = find(team.roots.begin(), team.roots.end(), entry->move);
                if (it != team.roots.end()) {
                    // Allow a larger live search to override stored analysis.
                    // A depth or node limit is never treated as a blitz clock.
                    if (limit.seconds <= 1.0 &&
                        entry->nodes >= 8000000.0 * limit.seconds * var::Threads)
                        return instant(entry->move, 0, "experience");
                    rotate(team.roots.begin(), it, it + 1);
                    hint = true;
                }
            }
        if (!hint) {
            Move studied = repertoire.lookup(p);
            if (studied != move::None && list::has(moves, studied))
                return instant(studied, 0, "repertoire");
            Move m;
            Score v;
            if (book::probe(p, Score(pos::stage(p) < var::Book_Ply ? var::Book_Margin : 0), m, v))
                return instant(m, v, "book");
        }
    }
    team.findExposedTrades(p);
    cache.age = (cache.age + 1) & 255;
    vector<unique_ptr<Worker>> workers;
    vector<thread> helpers;
    for (int i = 0; i < var::Threads; i++)
        workers.emplace_back(make_unique<Worker>(team, i));
    if (team.fight && repertoire.challenges && !p.king() && !pos::is_capture(p) &&
        team.roots.size() > 1 && limit.seconds >= 0.04 && limit.seconds < 1e6 &&
        limit.nodes == Limits::Unlimited) {
        try {
            workers[0]->challenge(s);
        } catch (const Stop&) {
        }
        workers[0]->flush();
    }
    for (int i = 1; i < var::Threads; i++)
        helpers.emplace_back(&Worker::run, workers[i].get(), cref(s));
    workers[0]->run(s);
    for (auto& t : helpers)
        t.join();
    // Vote among completed iterations. A deeper score and agreement from
    // independent search orders both count, with priority for proven wins.
    int top = -1;
    Result answer;
    for (auto& w : workers) {
        auto& r = w->last;
        if (!r.depth)
            continue;
        int votes = 4 * r.depth + (w->id == 0 ? 2 : 0);
        for (auto& u : workers)
            if (u->last.move == r.move)
                votes += 2;
        votes += r.score > 8000 ? 5000 + r.score : r.score < -8000 ? -1000 : 0;
        if (!answer.depth || votes > top) {
            answer = r;
            top = votes;
        }
    }
    if (!draws.empty() && table == bb::Unknown) {
        if (!answer.depth || answer.score < 0)
            return instant(draws.front(), 0, "rule");
        if (endsDrawn(answer.move))
            return instant(answer.move, 0, "rule");
    }
    if (!answer.depth)
        return instant(team.roots.front(), wdl, "fallback");
    if (table != bb::Unknown) {
        if (abs(answer.score) < WIN - MAXPLY)
            answer.score = wdl;
        answer.source = "table";
    }
    team.report(answer);
    return answer;
}
} // namespace storm
