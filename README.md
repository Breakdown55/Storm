# Storm

A strong 10x10 international draughts engine. Based on [Scan 3.1](https://github.com/rhalbersma/scan), Storm uses bitboards to find legal moves, including flying king jumps and the longest mandatory capture sequences. Parallel search compares lines of play, sharing previously analyzed positions across threads. Storm evaluates formations with weights refined on 1.75 million self-play positions and can use endgame tables through eight pieces.

## Storm 1.0 results

Storm’s results against [Kingsrow International 1.63](https://edgilbert.org/InternationalDraughts/download_links.htm) use 79 openings with colors reversed, 16 threads per engine and eight-piece tables on both sides. Kingsrow’s author publishes the [endgame driver on GitHub](https://github.com/eygilbert/egdb_intl).

| Time per move | Wins | Draws | Losses | Points | Games |
| --- | ---: | ---: | ---: | ---: | --- |
| 100 ms | 9 | 148 | 1 | 166–150 | [PDN](results/1.0/kingsrow-100.pdn) |
| 250 ms | 2 | 155 | 1 | 159–157 | [PDN](results/1.0/kingsrow-250.pdn) |
| 500 ms | 0 | 158 | 0 | 158–158 | [PDN](results/1.0/kingsrow-500.pdn) |
| **Total** | **11** | **461** | **2** | **483–465** | **474** |

These matches used the 4.1 development build renamed Storm 1.0. Wins score two points and draws score one. [Match conditions](results/README.md) · [Build and play](BUILD.md) · [Credits and licenses](NOTICE.md)

## Rating context

[Lidraughts](https://lidraughts.org/faq) uses Glicko-2. In a snapshot of its [Blitz top 200](https://lidraughts.org/player/top/200/blitz), the four international grandmasters listed ranged from **2072 to 2363**. The [bot-test](https://lidraughts.org/@/bot-test) account showed **2553**, and [LiBot](https://lidraughts.org/@/Libot), a modified Scan 3.2, showed **2597** provisionally. These online Blitz ratings belong to that playing pool and cannot be inferred from the matches above.
