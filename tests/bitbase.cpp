// Storm | GPL-3.0
// Check the fast index against a sequential decode of the installed bitbases.
#include "bb_comp.hpp"
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace fs = std::filesystem;

static uint64 choose(int n, int k) {
    uint64 result = 1;
    for (int i = 1; i <= k; ++i)
        result = result * (n - i + 1) / i;
    return result;
}

static uint64 verify(const fs::path& path) {
    // File names give the counts of white men, black men, white kings and black kings.
    const auto id = path.filename().string();
    const int w = id[0] - '0', b = id[1] - '0', wk = id[2] - '0', bk = id[3] - '0';
    const uint64 size = choose(45, w) * choose(45, b) * choose(50 - w - b, wk)
                        * choose(50 - w - b - wk, bk);
    if (size == 0 || size > UINT32_MAX)
        throw std::runtime_error("Unexpected size for " + id);

    bb::Index_ table;
    table.load(path.string(), bb::Index(size));
    std::array<uint32, 256> length{};
    for (int byte = 0; byte < 255; ++byte)
        length[byte] = uint32(std::lround(std::pow(1.2, byte / 3)));

    std::ifstream input(path, std::ios::binary);
    std::vector<uint8> bytes(256 * 1024);
    uint64 pos = 0, checks = 0;
    while (input.read(reinterpret_cast<char*>(bytes.data()), bytes.size()) || input.gcount()) {
        for (size_t i = 0; i < size_t(input.gcount()); ++i) {
            const auto byte = bytes[i];
            if (!length[byte])
                continue;
            const uint64 end = pos + length[byte];
            if (end > size)
                throw std::runtime_error("Run past end of " + id);
            auto check = [&](uint64 at) {
                if (table[bb::Index(at)] != byte % 3)
                    throw std::runtime_error(id + " mismatch at " + std::to_string(at));
                ++checks;
            };

            // Check both sides of compressed block and uncompressed page boundaries.
            if (i % 256 == 0 || i % 256 == 255 || end == size) {
                check(pos);
                check(end - 1);
            }
            for (uint64 page = (pos + 65535) / 65536 * 65536; page < end; page += 65536) {
                check(page);
                if (page > pos)
                    check(page - 1);
            }
            if (end % 65536 == 0)
                check(end - 1);
            pos = end;
        }
    }
    if (pos != size || input.bad())
        throw std::runtime_error("Incomplete table " + id);
    return checks;
}

int main(int argc, char** argv) try {
    const fs::path root = argc > 1 ? argv[1] : "data/bb";
    bb::comp_init();
    uint64 checks = 0;
    unsigned files = 0;
    for (int pieces = 2; pieces <= 6; ++pieces) {
        const auto folder = root / std::to_string(pieces);
        if (!fs::is_directory(folder))
            continue;
        for (const auto& item : fs::directory_iterator(folder)) {
            const auto id = item.path().filename().string();
            if (!item.is_regular_file() || id.size() != 4 ||
                id.find_first_not_of("0123456") != std::string::npos)
                continue;
            if (id[0] + id[1] + id[2] + id[3] - 4 * '0' != pieces)
                throw std::runtime_error("Unexpected material count in " + id);
            checks += verify(item.path());
            ++files;
        }
    }
    if (!files)
        throw std::runtime_error("No bitbase files found");
    std::cout << checks << " comparisons passed across " << files << " files.\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
