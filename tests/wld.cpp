// Storm | GPL-3.0
// Compare simultaneous cache probes and replacements with serial WLD lookups.
#include "egdb/egdb_intl.h"
#include <cstdint>
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace egdb_interface;

namespace {
struct Probe {
    EGDB_POSITION pos{};
    int turn;
    int expected;
};

struct Counts {
    unsigned hits = 0;
    unsigned misses = 0;
    unsigned errors = 0;
};

uint64_t square(int index) {
    return UINT64_C(1) << (index + index / 10);
}

// The driver uses one padding bit after each row pair. Reject jumps by
// either side so that the test never asks for omitted capture positions.
bool quiet(const EGDB_POSITION& p) {
    constexpr uint64_t board = 1023ULL * (1ULL + (1ULL << 11) + (1ULL << 22) +
                                        (1ULL << 33) + (1ULL << 44));
    const uint64_t empty = board & ~(p.white | p.black);
    for (int step : {5, 6}) {
        const uint64_t blackTargets = ((p.black << step) & (empty >> step)) |
                                      ((p.black >> step) & (empty << step));
        const uint64_t whiteTargets = ((p.white << step) & (empty >> step)) |
                                      ((p.white >> step) & (empty << step));
        if ((blackTargets & p.white) || (whiteTargets & p.black))
            return false;
    }
    return true;
}

std::vector<Probe> sample(EGDB_DRIVER* driver) {
    std::mt19937 random(417305);
    std::vector<Probe> probes;
    unsigned cold = 0;
    while (probes.size() < 28000) {
        Probe probe{};
        auto& p = probe.pos;
        // Cover different files, including asymmetric material in both colors.
        const int black = 3 + probes.size() % 3;
        for (int i = 0; i < 8; ++i) {
            uint64_t bit;
            do {
                bit = square(5 + random() % 40);
            } while (bit & (p.white | p.black));
            (i < black ? p.black : p.white) |= bit;
        }
        if (!quiet(p))
            continue;
        probe.turn = (random() & 1) ? EGDB_WHITE : EGDB_BLACK;
        const int before = egdb_lookup(driver, &p, probe.turn, 1);
        probe.expected = egdb_lookup(driver, &p, probe.turn, 0);
        if (probe.expected < EGDB_WIN || probe.expected > EGDB_DRAW)
            throw std::runtime_error("Missing serial result. Check the installed eight-piece tables.");
        if (before == EGDB_NOT_IN_CACHE)
            ++cold;
        else if (before != probe.expected)
            throw std::runtime_error("Cache-only lookup disagreed with the serial lookup.");
        if (egdb_lookup(driver, &p, probe.turn, 1) != probe.expected)
            throw std::runtime_error("A loaded block was not immediately readable.");
        probes.push_back(probe);
    }
    if (!cold)
        throw std::runtime_error("No cold blocks were tested.");
    return probes;
}
} // namespace

int main(int argc, char** argv) try {
    std::string path = "data/wld";
    std::ifstream config("data/wld-path.txt");
    if (argc == 2)
        path = argv[1];
    else if (argc != 1)
        throw std::runtime_error("Usage: wld-test [WLD directory]");
    else if (config && (!std::getline(config, path) || path.empty()))
        throw std::runtime_error("Empty WLD path");

    std::unique_ptr<EGDB_DRIVER, decltype(&egdb_close)> driver(
        egdb_open("maxpieces=8", 96, path.c_str(), nullptr), egdb_close);
    if (!driver || egdb_get_type(driver.get()) != EGDB_WLD_TUN_V2)
        throw std::runtime_error("This test requires a complete WLD v2 installation.");
    const auto probes = sample(driver.get());
    constexpr unsigned threads = 16;
    constexpr unsigned requests = 30000;
    Counts counts[threads]{};
    std::vector<std::thread> workers;
    egdb_reset_stats(driver.get());
    for (unsigned i = 0; i < threads; ++i) {
        workers.emplace_back([&, i] {
            std::mt19937 random(27521 + i);
            Counts local;
            for (unsigned j = 0; j < requests; ++j) {
                const auto& q = probes[random() % probes.size()];
                const bool cached = j % 16 != 0;
                const int result = egdb_lookup(driver.get(), &q.pos, q.turn, cached);
                if (cached && result == EGDB_NOT_IN_CACHE)
                    ++local.misses;
                else if (result != q.expected)
                    ++local.errors;
                else if (cached)
                    ++local.hits;
            }
            counts[i] = local;
        });
    }
    for (auto& thread : workers)
        thread.join();
    Counts total;
    for (const auto& worker : counts) {
        total.hits += worker.hits;
        total.misses += worker.misses;
        total.errors += worker.errors;
    }
    const auto stats = *egdb_get_stats(driver.get());
    std::cout << stats.db_requests << " requests, " << stats.lru_cache_loads << " loads, "
              << total.hits << " cache-only hits, " << total.misses << " misses, "
              << total.errors << " mismatches\n";
    if (!stats.lru_cache_loads || !stats.lru_cache_hits || !total.hits || !total.misses ||
        total.errors || stats.db_requests != threads * requests ||
        stats.db_returns + total.misses != stats.db_requests)
        throw std::runtime_error("Cache contents or lookup statistics disagree.");

    // Reading the same totals twice must not count a worker twice.
    const auto again = *egdb_get_stats(driver.get());
    if (again.db_requests != stats.db_requests || again.db_returns != stats.db_returns ||
        again.autoload_hits != stats.autoload_hits || again.lru_cache_hits != stats.lru_cache_hits ||
        again.lru_cache_loads != stats.lru_cache_loads)
        throw std::runtime_error("Repeated read changed the lookup totals.");

    egdb_reset_stats(driver.get());
    const auto empty = *egdb_get_stats(driver.get());
    if (empty.db_requests || empty.db_returns || empty.lru_cache_loads || empty.lru_cache_hits ||
        empty.db_not_present_requests || empty.autoload_hits)
        throw std::runtime_error("Reset left stale counts.");

    const auto& first = probes.front();
    if (egdb_lookup(driver.get(), &first.pos, first.turn, 0) != first.expected)
        throw std::runtime_error("Reset changed a lookup result.");
    const auto fresh = *egdb_get_stats(driver.get());
    if (fresh.db_requests != 1 || fresh.db_returns != 1)
        throw std::runtime_error("Reset failed to start a new count.");
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
