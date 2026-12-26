# Match conditions

Each series starts from all 79 standard two-ply openings after excluding two immediate material losses. The engines play each opening once with each color. A win requires a played-out win on the board. Draws include repetition and positions confirmed drawn by a six-piece referee. All results in the main table are from Storm's side.

The Kingsrow matches use one board at a time. Both engines get 16 threads, 1 GiB of hash, 256 MiB of database cache and eight-piece WLD tables. Pondering is off. Kingsrow uses its best opening book setting. The two engines get the same requested move time. They may finish early and the harness does not award wins on time. At 100 ms the median response times for searched moves, including transport, were 101 ms for Storm and 88.1 ms for Kingsrow.

The Kingsrow runner checks searches on four control positions. If the measured median speed in the first 72 plies drops below 22 million nodes per second for Storm or 8 million for Kingsrow, the entire opening pair is replayed with identical settings. Node counts are specific to each engine. The initial 100 ms run finished 10–147–1. Two pairs needed replays and all four replacement games drew. No pair needed replacement at 250 ms.

At 500 ms, one pair needed replacement. Both original games and both replays drew. The game files contain only engine names, game numbers, clock settings, moves and results. Replacement games use the original schedule slots. All moves were independently replayed before publication. The small number of decisive games limits conclusions, especially at longer clocks.

The [Scan 3.1](https://github.com/rhalbersma/scan) series used the same 79 openings, 16 threads and 1 GiB of hash on both sides, with matching six-piece tables. Both engines used their books with a zero margin. Median response time was 101 ms for both. Scan ran slowly in the final pair, which ended in two draws. Storm won twice as White and four times as Black. A win scores two points and a draw scores one.
