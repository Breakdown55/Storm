# Match conditions

Each series starts from all 79 standard two-ply openings after excluding two immediate material losses. The engines play each opening once with each color. A win requires a played-out win on the board. Draws include repetition and positions confirmed drawn by a six-piece referee. All results in the main table are from Storm's side.

The Kingsrow matches use one board at a time. Both engines get 16 threads, 256 MiB of database cache and eight-piece WLD tables. [Kingsrow 1.63](https://edgilbert.org/InternationalDraughts/download_links.htm) uses its best opening book setting and 1 GiB of hash. Storm used 128 MiB of hash in the latest series and 1 GiB in earlier series. Pondering is off. Both engines receive the same time target per move. Actual response times vary and the harness does not award wins on time.

The runner checks searches on four control positions. If the measured median speed in the first 72 plies drops below 22 million nodes per second for Storm or 8 million for Kingsrow, the entire opening pair is replayed with identical settings. Node counts are specific to each engine. Replacement games use the original schedule slots. All moves were independently replayed before publication.

## Latest Kingsrow series

Storm reserved 12 ms per move. Storm finished ahead on six openings, level on 70 and behind on three.

The medians below include communication time for moves with a choice and a positive search depth.

| Target | Storm | Kingsrow | Storm over target |
| ---: | ---: | ---: | ---: |
| 100 ms | 88.8 ms | 86.4 ms | 0 of 6,429 |
| 250 ms | 238.8 ms | 219.3 ms | 0 of 6,114 |
| 500 ms | 488.8 ms | 431.7 ms | 1 of 6,452 |

All 474 games passed the speed checks. Independent replay verified 53,790 half-moves. All 17,648 positive-node Kingsrow searches matched the engine logs. A fresh table lookup confirmed each of the 462 endgame draws. The other three draws ended by repetition.

## Previous Kingsrow series

Storm reserved 12 ms per move. Median response times include communication time for moves with a positive search depth.

| Budget | Storm | Kingsrow | Storm over budget |
| ---: | ---: | ---: | ---: |
| 100 ms | 88.9 ms | 86.4 ms | 1 of 6,650 |
| 250 ms | 238.9 ms | 217.5 ms | 1 of 6,411 |
| 500 ms | 488.9 ms | 437.8 ms | 1 of 6,256 |

Two pairs needed replays at 250 ms. All four original games and their replacements drew. The 100 and 500 ms series needed no replacements. Across all three clocks, Storm led on four openings, tied on 69 and trailed on six.

## Kingsrow game archive

Each link gives Storm's wins, draws and losses and opens the 158 games in PDN format. A dash marks a series that did not finish or was not played.

| Storm 1.0 series | 100 ms | 250 ms | 500 ms |
| --- | --- | --- | --- |
| 5 | [5–152–1](1.0/kingsrow-100-5.pdn) | [1–157–0](1.0/kingsrow-250-5.pdn) | [0–156–2](1.0/kingsrow-500-5.pdn) |
| 4 | [4–152–2](1.0/kingsrow-100-4.pdn) | [0–155–3](1.0/kingsrow-250-4.pdn) | [1–154–3](1.0/kingsrow-500-4.pdn) |
| 3 | [8–150–0](1.0/kingsrow-100-3.pdn) | [3–154–1](1.0/kingsrow-250-3.pdn) | — |
| 2 | [1–157–0](1.0/kingsrow-100-2.pdn) | [3–153–2](1.0/kingsrow-250-2.pdn) | — |
| 1 | [9–148–1](1.0/kingsrow-100.pdn) | [2–155–1](1.0/kingsrow-250.pdn) | [0–158–0](1.0/kingsrow-500.pdn) |

The initial 100 ms run finished 10–147–1 before two pairs were replayed. All four replacements drew. Median response times were 101 ms for Storm and 88.1 ms for Kingsrow. At 500 ms one pair needed replacement and both games drew again.

## Scan

The [Scan 3.1](https://github.com/rhalbersma/scan) series used the same 79 openings, 16 threads and 1 GiB of hash on both sides, with matching six-piece tables. Both engines used their books with a zero margin. Median response time was 101 ms for both. Scan ran slowly in the final pair, which ended in two draws. Storm won twice as White and four times as Black. A win scores two points and a draw scores one.
