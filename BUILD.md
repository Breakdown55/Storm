# Build and play

Storm targets 64-bit Windows and an x86-64-v3 CPU with AVX2 and BMI2. Install MinGW-w64 GCC with C++17 and POSIX threads, put `g++` on PATH, and use PowerShell in the repository root. The optional Windows Forms board uses the .NET Framework 4.8 C# compiler.

```powershell
./build.ps1
./Storm.exe perft 7
./Storm.exe best 1 start 4
./PlayStorm.exe
```

Use `./build.ps1 -EngineOnly` to skip the desktop board or `-BoardOnly` to rebuild just the interface. Close Storm before rebuilding. Keep both executables next to the `data` directory. To run the smoke tests with Python 3, use `python tests/smoke.py`.

### Optional profile-guided build

Run `./build.ps1 -EngineOnly -PGO` to let GCC optimize the engine using search profiles. The script builds an instrumented engine, searches the included study positions with the book and tablebases off, then rebuilds `Storm.exe` using the measured execution counts. Each run keeps its own counters in a separate directory under `build`. The evaluation weights stay unchanged.

This option was tested with MinGW-w64 GCC 15.2. It improved throughput in local 16-thread tests and was slightly slower with one thread. Search depth and playing strength can vary. Run `./build.ps1 -EngineOnly` without the switch to return to the standard build.

## Playing

You start as White. Drag a piece to a highlighted square or click the piece and then its destination. If several capture routes finish on that square, choose one from the menu.

Right-click to mark a square or right-drag to draw an arrow. Hold Shift for red or Ctrl for blue. Repeat a mark to remove it or press Escape to clear the board markings.

**Play** starts a game in the chosen mode. **Analysis** lets you play both sides from the current position. **Back to play** resumes the original mode at the position on screen. Use the arrow keys to review moves. Playing from an earlier position replaces the rest of the game. **Tools** includes engine settings, FEN import and PDN export.

## Command line and Hub

Use `Storm.exe best [seconds] [FEN or start] [threads]` for a single analysis or `Storm.exe hub` for a text session. Wait for `wait` after `hub`, `ready` after `init`, and `done` after `go`. Search scores favor the player to move when positive.

```text
hub
set-param name=threads value=4
set-param name=tt-size value=22
set-param name=bb-size value=0
init
new-game
pos start moves="33-29 18-22"
level move-time=0.25
go analyze
quit
```

`go analyze` bypasses opening suggestions. Use `go think` for game play. The default evaluator uses the fitted formation tables. The optional neural blend is disabled in the reported matches.

For `go think` with `level move-time`, Storm reserves 12 ms by default for stopping workers and returning the move. A 100 ms request gives the search 88 ms. The reserve is capped at 15% of the request, with at least 1 ms left to search. You can change it between moves with `set-param name=move-overhead value=12` (0–1000 ms, zero disables it). Analysis and game clocks are unaffected.

To test the time budgets and cache resets, run these commands from the repository root.

```powershell
g++ -std=c++17 -O2 -march=x86-64-v3 -pthread -DSTORM -DMAP_TABLES -Isrc -Isrc/scan tests/limits.cpp -o limits-test.exe
./limits-test.exe
```

## Optional endgames

No database downloads are needed for normal play. If you already have the standard Scan bitbases, put their numbered folders under `data/bb` through size six. For seven- or eight-piece play, also supply the matching Kingsrow WLD v2 files in `data/wld`, or put the path to their folder on the first line of an untracked `data/wld-path.txt`. Use a complete installation only. Storm uses the six-piece set for smaller positions.

The desktop board detects the local tables on startup. In Hub mode set `bb-size` to the installed limit before `init`. For an extended database, `egdb-cache` controls its cache in MiB. The command-line `best` mode uses up to six pieces.

To check the lookup index against a sequential decode of your installed two- through six-piece bitbases, run these commands from the repository root.

```powershell
g++ -std=c++17 -O3 -DMAP_TABLES -Isrc/scan tests/bitbase.cpp src/scan/bb_comp.cpp src/scan/libmy.cpp -o bitbase-test.exe
./bitbase-test.exe data/bb
```

Run `python tests/smoke.py --endgames 7` or `python tests/smoke.py --endgames 8` to check that Storm finds winning promotions and avoids repeating a position. These optional tests use your installed tables. To test a separate installation, add `--engine` followed by the path to its executable.

With a complete eight-piece WLD v2 installation, you can also stress-test the shared cache. The test compares 480,000 lookups from 16 threads against serial results for 28,000 positions. Run it after building the engine.

```powershell
$objects = Get-ChildItem -File -Path 'build/*.o' |
    Where-Object { $_.Name -match '^(egdb|engine|builddb|Huffman|Re-pair)-' } |
    ForEach-Object { $_.FullName }
g++ -std=c++17 -O3 -march=x86-64-v3 -pthread -Isrc/egdb-intl -static tests/wld.cpp @objects -o wld-test.exe
./wld-test.exe
```

The test uses the same local table location as Storm. You can also pass a WLD directory as its first argument. It reads the tables without modifying them.
