// Storm | GPL-3.0
#pragma once
#include <fstream>
#include "position.hpp"

namespace storm {
struct Repertoire {
    // Each row in data/repertoire is an opening study. Only our own
    // recommendations are retained. The opponent's moves are never played
    // for them. Every lookup matches the complete board and side to move.
    struct Suggestion {
        Pos p;
        Move move;
    };

    using Study = vector<Suggestion>;
    vector<Study> pool[2];
    Study prepared[2];
    int game = -1;
    int pick = 0;
    bool pressure = true;
    bool challenges = true;

    void load() {
        read("data/repertoire");
        read("data/prepared");
    }

    void read(const char* path) {
        ifstream in(path);
        string row;
        while (getline(in, row)) {
            istringstream line(row);
            string color, token;
            if (!(line >> color) || color[0] == '#')
                continue;
            if (color != "W" && color != "B" && color != "W9" && color != "B9")
                throw runtime_error("Bad repertoire color");
            Side side = color[0] == 'W' ? White : Black;
            Pos p = pos::Start;
            Study study;
            while (line >> token) {
                auto m = legal(p, token);
                if (p.turn() == side)
                    study.push_back({p, m});
                p = p.succ(m);
            }
            if (color.size() == 2)
                prepared[side].insert(prepared[side].end(), study.begin(), study.end());
            else if (!study.empty())
                pool[side].push_back(study);
        }
    }

    Move lookup(const Pos& p) const {
        if (!pressure || p.king() || pos::size(p) < 22)
            return move::None;
        auto& rows = pool[p.turn()];
        if (pick == 9)
            for (auto& rec : prepared[p.turn()])
                if (rec.p == p)
                    return rec.move;
        if (rows.empty())
            return move::None;
        // In paired matches give the two colours one new study per pair.
        int idx = pick ? pick - 1 : max(0, game) / 2;
        for (int i = 0; i < int(rows.size()); ++i)
            for (auto& rec : rows[(idx + i) % rows.size()])
                if (rec.p == p && rec.p.turn() == p.turn())
                    return rec.move;
        return move::None;
    }
};

inline Repertoire repertoire;
}
