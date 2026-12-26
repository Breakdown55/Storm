// Storm | GPL-3.0
#pragma once
#include <map>
#include <fstream>
#include "position.hpp"

namespace storm {
class Experience {
    struct Entry {
        Move move;
        uint64 nodes;
    };

    std::map<std::string, Entry> entries;
    int minimum = 26;

  public:
    void read(const std::string& path, int minPieces = 26) {
        minimum = minPieces;
        std::ifstream input(path);
        if (!input)
            throw std::runtime_error("Missing " + path);
        std::string line;
        while (std::getline(input, line)) {
            if (line.empty() || line.front() == '#')
                continue;
            std::istringstream row(line);
            std::string board, token, trailing;
            int depth;
            long long nodes;
            if (!(row >> board >> token >> depth >> nodes) || (row >> trailing) ||
                board.size() != 51 || depth < 1 || depth > 90 || nodes <= 0)
                throw std::runtime_error("Invalid study in " + path);
            Pos p = pos_from_hub(board);
            if (pos_hub(p) != board || p.king() || pos::size(p) < minimum)
                throw std::runtime_error("Invalid opening board in " + path);
            Entry entry{legal(p, token), uint64(nodes)};
            if (!entries.emplace(board, entry).second)
                throw std::runtime_error("Duplicate experience in " + path);
        }
        if (entries.empty() || input.bad())
            throw std::runtime_error("Incomplete " + path);
    }

    const Entry* find(const Pos& p) const {
        if (p.king() || pos::size(p) < minimum)
            return nullptr;
        // Exact 50 squares, including the side to move. Never match an
        // opponent, a move sequence, an opening tag or a match number.
        auto it = entries.find(pos_hub(p));
        return it == entries.end() ? nullptr : &it->second;
    }
};

inline Experience experience;
inline Experience defence23;
inline Experience pressure26;
inline Experience studies35;
inline Experience initiative37;
inline Experience defence40;
} // namespace storm
