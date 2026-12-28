// Storm | GPL-3.0
// Built on Scan 3.1 by Fabien Letouzey. See NOTICE.md and LICENSE.
#include <map>
#include <filesystem>

#include "search.hpp"
#include "identity.hpp"

using namespace storm;

static constexpr char version[] = "1.0";

static bool ready = false;
static deque<State> game;
static Limits limits;
using Fields = map<string, string>;

void init() {
    if (ready)
        return;

    if (net::percent)
        net::load();

    if (var::Book) {
        book::init();
        repertoire.load();
        load_defence("data/defence16");
        load_defence("data/defence17");
        experience.read("data/experience18");
        defence23.read("data/defence23", 20);
        pressure26.read("data/pressure26", 28);
        studies35.read("data/studies35", 16);
        initiative37.read("data/initiative37", 28);
        defence40.read("data/defence40", 20);
        defence40.read("data/centre-studies", 20);
        defence40.read("data/position-studies", 20);
    }

    if (var::BB)
        bb::init();
    extended::init();

    if (net::percent < 100) {
        eval_init();
        patterns::init();
    }

    cache.resize(var::TT_Size);
    ready = true;
}

void describe() {
    const State& s = game.back();
    auto& p = s.p;
    string r = s.result();
    string msg = "state pos=" + pos_hub(p) + " fen=" + pos_fen(p) + " status=" + r +
                 " quiet=" + to_string(s.quiet) + " remaining=" + to_string(s.left);

    if (ready && bb::pos_is_load(p) && r == "playing")
        msg += " wdl=" + to_string(bb::value_nega(bb::probe(p), White));
    if (ready && extended::driver && r == "playing" && pos::size(p) <= extended::pieces) {
        int v = extended::query(p, false);
        if (v != bb::Unknown)
            msg += " egdb=" + to_string(bb::value_nega(v, White));
        if (!bb::pos_is_load(p)) {
            int w = extended::resolve(p);
            if (w != bb::Unknown)
                msg += " wdl=" + to_string(bb::value_nega(w, White));
        }
    }
    if (ready && net::percent < 100) {
        int compact = patterns::score(p);
        if (compact != eval(p))
            throw runtime_error("Mismatch in position evaluation");
        msg += " classic=" + to_string(compact);
    }
    if (ready && net::percent)
        msg += " nn=" + to_string(net::score(p));

    string moves, paths;
    if (r == "playing") {
        List list;
        gen_moves(list, p);
        for (auto m : list) {
            if (!moves.empty()) {
                moves += ' ';
                paths += ' ';
            }
            moves += move::to_hub(m, p);
            paths += path_of(p, m);
        }
    }

    hub::add_pair(msg, "legal", moves);
    hub::add_pair(msg, "paths", paths);
    hub::write(msg);
}

void position(Fields f) {
    Pos p = pos::Start;
    if (f.count("pos"))
        p = pos_from_hub(f["pos"]);
    if (f.count("fen"))
        p = pos_from_fen(f["fen"]);
    if (bit::count(p.white()) > 20 || bit::count(p.black()) > 20)
        throw Bad_Input();

    deque<State> next;
    next.emplace_back(p);
    istringstream in(f["moves"]);
    string token;
    while (in >> token) {
        auto& s = next.back();
        if (s.result() != "playing")
            throw runtime_error("Game already ended");
        next.emplace_back(s, legal(s.p, token));
    }
    game.swap(next);
    limits = Limits{};
}

void option(string name, string value) {
    if (name == "move-overhead") {
        moveOverheadMs = clamp(stoi(value), 0, 1000);
        return;
    }
    if (name == "challenges") {
        if (value != "true" && value != "false")
            throw Bad_Input();
        repertoire.challenges = value == "true";
        return;
    }
    if (name == "pressure") {
        if (value != "true" && value != "false")
            throw Bad_Input();
        repertoire.pressure = value == "true";
        return;
    }
    if (name == "study") {
        repertoire.pick = clamp(stoi(value), 0, 64);
        return;
    }
    if (ready && name != "threads" && name != "book-margin" && name != "book-ply")
        throw runtime_error("Set memory and book options before init");
    if (name == "tactical") {
        if (value != "true" && value != "false")
            throw Bad_Input();
        tactical = value == "true";
        return;
    } else if (name == "neural") {
        net::percent = clamp(stoi(value), 0, 100);
        return;
    } else if (name == "book") {
        if (value != "true" && value != "false")
            throw Bad_Input();
    } else if (name == "variant") {
        if (value != "normal")
            throw Bad_Input();
    } else if (name == "ponder") {
        if (value != "false")
            throw Bad_Input();
    } else {
        int n = stoi(value);
        if (name == "threads")
            n = clamp(n, 1, 16);
        else if (name == "tt-size")
            n = clamp(n, 16, 26);
        else if (name == "bb-size") {
            extended::pieces = clamp(n, 0, 8);
            n = min(6, extended::pieces);
        } else if (name == "egdb-cache") {
            extended::cacheMB = clamp(n, 64, 2048);
            return;
        } else if (name == "book-ply")
            n = clamp(n, 0, 20);
        else if (name == "book-margin")
            n = clamp(n, 0, 100);
        else
            throw Bad_Input();
        value = to_string(n);
    }
    var::set(name, value);
    var::update();
}

void level(Fields& f) {
    if (f.count("depth"))
        limits.depth = clamp(stoi(f["depth"]), 1, 90);
    if (f.count("nodes"))
        limits.nodes = stoull(f["nodes"]);
    if (f.count("move-time")) {
        limits.seconds = max(0.001, stod(f["move-time"]));
        limits.fixedMoveTime = true;
    }
    if (f.count("time")) {
        limits.fixedMoveTime = false;
        double time = max(0., stod(f["time"]));
        double inc = f.count("inc") ? max(0., stod(f["inc"])) : 0.;
        int count = f.count("moves") ? stoi(f["moves"]) : 0;
        double expected = clamp(10. + 20. * pos::tempo(game.back().p) / 300., 10., 30.);
        if (count > 0)
            expected = min(expected, double(count));
        limits.soft = time / expected + inc * 0.83;
        limits.seconds = max(0.001, min(time * 0.94 - 0.025, limits.soft * 3.2));
    }
}

void protocol(const string& line) {
    hub::Scanner sc(line);
    string c = sc.get_command();
    Fields f;
    while (!sc.eos()) {
        auto kv = sc.get_pair();
        f[kv.name] = kv.value;
    }

    if (c == "quit") {
        extended::close();
        exit(0);
    } else if (c == "hub") {
        hub::write(storm::hub_id(version));
        hub::write("param name=neural value=" + to_string(net::percent) +
                   " type=int min=0 max=100");
        hub::write("param name=tactical value=" + string(tactical ? "true" : "false") +
                   " type=bool");
        hub::write("param name=pressure value=true type=bool");
        hub::write("param name=challenges value=true type=bool");
        hub::write("param name=study value=0 type=int min=0 max=64");
        hub::write("param name=move-overhead value=" + to_string(moveOverheadMs) +
                   " type=int min=0 max=1000");
        hub::write("param name=variant value=normal type=enum values=normal");
        hub::write("param name=book value=" + var::get("book") + " type=bool");
        hub::write("param name=book-ply value=" + var::get("book-ply") + " type=int min=0 max=20");
        hub::write("param name=book-margin value=" + var::get("book-margin") +
                   " type=int min=0 max=100");
        hub::write("param name=threads value=" + var::get("threads") + " type=int min=1 max=16");
        hub::write("param name=tt-size value=" + var::get("tt-size") + " type=int min=16 max=26");
        hub::write("param name=bb-size value=" + var::get("bb-size") + " type=int min=0 max=8");
        hub::write("param name=egdb-cache value=192 type=int min=64 max=2048");
        hub::write("wait");
    } else if (c == "init") {
        init();
        hub::write("ready");
    } else if (c == "ping")
        hub::write("pong");
    else if (c == "set-param")
        option(f["name"], f["value"]);
    else if (c == "new-game") {
        ++repertoire.game;
        if (ready)
            cache.clear();
        position({});
    } else if (c == "pos")
        position(f);
    else if (c == "state")
        describe();
    else if (c == "level")
        level(f);
    else if (c == "perft")
        hub::write("nodes " + to_string(perft(game.back().p, clamp(stoi(f["depth"]), 0, 12))));
    else if (c == "go") {
        init();
        limits.analyze = f.count("analyze");
        auto r = choose(game.back(), limits);
        limits = Limits{};
        hub::write(r.move == move::None ? "done"
                                        : "done move=" + move::to_hub(r.move, game.back().p));
    } else if (c != "stop")
        throw Bad_Input();
}

int main(int argc, char** argv) try {
    namespace fs = std::filesystem;

    auto dir = fs::absolute(fs::path(argv[0])).parent_path();
    if (fs::is_directory(dir / "data"))
        fs::current_path(dir);

    net::percent = 0;
    bit::init();
    ::hash::init();
    pos::init();
    var::init();
    bb::index_init();
    bb::comp_init();
    ml::rand_init();

    var::set("book-margin", "0");
    var::set("threads", "6");
    var::set("bb-size", fs::is_directory("data/bb/6") ? "6" : "0");
    var::update();

    game.emplace_back(pos::Start);
    string mode = argc > 1 ? argv[1] : "hub";

    if (mode == "perft") {
        auto p = argc > 3 ? pos_from_fen(argv[3]) : pos::Start;
        for (int d = 1; d <= clamp(argc > 2 ? stoi(argv[2]) : 8, 1, 12); ++d)
            cout << d << " " << perft(p, d) << endl;
    } else if (mode == "best") {
        if (argc > 3 && string(argv[3]) != "start")
            position({{"fen", argv[3]}});
        if (argc > 4)
            option("threads", argv[4]);

        limits.seconds = argc > 2 ? max(0.001, stod(argv[2])) : 3.;
        limits.interactive = false;
        limits.analyze = true;

        init();
        auto r = choose(game.back(), limits);

        cout << "Best move "
             << (r.move == move::None ? game.back().result() : path_of(game.back().p, r.move))
             << endl;
    } else if (mode == "hub") {
        listen_input();

        for (;;) {
            auto line = hub::read();

            try {
                protocol(line);
            } catch (const runtime_error& e) {
                hub::error(e.what());
            } catch (const exception&) {
                hub::error("Invalid position, option or command");
            }
        }
    } else
        throw runtime_error(storm::usage());

    return 0;
} catch (const exception& e) {
    cerr << storm::name << ": " << e.what() << endl;
    return 1;
}
