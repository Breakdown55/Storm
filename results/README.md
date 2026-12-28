# Match conditions

Each series starts from all 79 standard two-ply openings after excluding two immediate material losses. The engines play each opening once with each color. A win requires a played-out win on the board. Draws include repetition and positions confirmed drawn by a six-piece referee. All results in the main table are from Storm's side.

The Kingsrow matches use one board at a time. Both engines get 16 threads, 1 GiB of hash, 256 MiB of database cache and eight-piece WLD tables. Pondering is off. [Kingsrow 1.63](https://edgilbert.org/InternationalDraughts/download_links.htm) uses its best opening book setting. Both engines get the same requested move time. They may finish early and the harness does not award wins on time.

The runner checks searches on four control positions. If the measured median speed in the first 72 plies drops below 22 million nodes per second for Storm or 8 million for Kingsrow, the entire opening pair is replayed with identical settings. Node counts are specific to each engine. Replacement games use the original schedule slots. All moves were independently replayed before publication.

## Latest Kingsrow series

Storm 1.0 at commit `f00eec8` reserved 12 ms from each fixed move budget. The times below are median responses including transport for moves with a reported search depth above zero. The last column counts Storm responses over the requested time.

| Budget | Storm | Kingsrow | Storm over budget |
| ---: | ---: | ---: | ---: |
| 100 ms | 88.9 ms | 86.4 ms | 1 of 6,650 |
| 250 ms | 238.9 ms | 217.5 ms | 1 of 6,411 |
| 500 ms | 488.9 ms | 437.8 ms | 1 of 6,256 |

Two pairs needed replays at 250 ms. All four original games and their replacements drew. The 100 and 500 ms series needed no replacements. Across all three clocks, Storm led on four openings, tied on 69 and trailed on six. Only 13 of 474 games were decisive.

## Kingsrow game archive

Each link gives Storm's wins, draws and losses and opens the 158 games in PDN format. A dash marks a series that did not finish or was not played.

| Storm 1.0 | 100 ms | 250 ms | 500 ms |
| --- | --- | --- | --- |
| `f00eec8` | [4–152–2](1.0/kingsrow-100-4.pdn) | [0–155–3](1.0/kingsrow-250-4.pdn) | [1–154–3](1.0/kingsrow-500-4.pdn) |
| `2cebd02` | [8–150–0](1.0/kingsrow-100-3.pdn) | [3–154–1](1.0/kingsrow-250-3.pdn) | — |
| `133a320` | [1–157–0](1.0/kingsrow-100-2.pdn) | [3–153–2](1.0/kingsrow-250-2.pdn) | — |
| Initial series | [9–148–1](1.0/kingsrow-100.pdn) | [2–155–1](1.0/kingsrow-250.pdn) | [0–158–0](1.0/kingsrow-500.pdn) |

The initial 100 ms run finished 10–147–1 before two pairs were replayed. All four replacements drew. Median response times were 101 ms for Storm and 88.1 ms for Kingsrow. At 500 ms one pair needed replacement and both games drew again.

## Scan

The [Scan 3.1](https://github.com/rhalbersma/scan) series used the same 79 openings, 16 threads and 1 GiB of hash on both sides, with matching six-piece tables. Both engines used their books with a zero margin. Median response time was 101 ms for both. Scan ran slowly in the final pair, which ended in two draws. Storm won twice as White and four times as Black. A win scores two points and a draw scores one.
