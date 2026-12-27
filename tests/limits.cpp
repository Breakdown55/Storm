// Storm | GPL-3.0
#include "search.hpp"
#include <iostream>

static void require(bool ok, const char* message) {
    if (!ok)
        throw std::runtime_error(message);
}

static void check_move_time() {
    storm::Limits limits;
    limits.seconds = 0.100;
    require(limits.searchTime(12) == limits.seconds, "Game clock changed");
    limits.fixedMoveTime = true;
    auto check = [&](double requested, int margin, double expected) {
        limits.seconds = requested;
        require(std::abs(limits.searchTime(margin) - expected) < 1e-10, "Wrong search time");
        require(limits.seconds == requested, "Requested time changed");
    };
    check(0.100, 0, 0.100);
    check(0.100, 12, 0.088);
    check(0.250, 12, 0.238);
    check(0.500, 12, 0.488);
    check(0.020, 12, 0.017);
    check(0.001, 12, 0.001);
    check(1.000, 1000, 0.850);
    limits.analyze = true;
    check(0.100, 12, 0.100);
}

static void check_new_game() {
    Cache tt;
    tt.resize(16);
    constexpr uint64 key = 3;
    tt.save(key, 4, 30, -8996, 4095, Exact);
    auto hit = tt.get(key, 7);
    require(hit.move == 4095 && hit.depth == 30 && hit.value == -8993 && hit.bound == Exact,
            "Incorrect packed data");
    tt.clear();
    require(tt.get(key, 4).bound == Miss, "Prior game entry reused");
    tt.save(key, 2, 1, -12, 137, Lower);
    hit = tt.get(key, 2);
    require(hit.move == 137 && hit.value == -12 && hit.depth == 1 && hit.bound == Lower,
            "Prior game blocked replacement");
    tt.age = 255;
    tt.save(key, 0, 15, 50, 1, Upper);
    tt.age = 0;
    tt.save(key, 0, 2, 41, 2, Exact);
    require(tt.get(key, 0).value == 41, "Age rollover blocked replacement");

    // Leave an entry untouched in a different cluster for a full cycle.
    tt.save(0, 0, 1, 81, 1, Exact);
    for (uint64 i = 0; i < (uint64(1) << (64 - Cache::GameShift)); ++i) {
        tt.clear();
        require(tt.get(0, 0).bound == Miss, "Generation wrap revived a stale position");
        require(tt.get(key, 0).bound == Miss, "New game retained a move");
        tt.save(key, 0, 90, 8988, 4095, Exact);
        require(tt.get(key, 0).value == 8988, "Missing current entry");
    }
}

int main() try {
    check_move_time();
    check_new_game();
    std::cout << "Time budgets, cache fields and game resets passed.\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
