# Storm

Storm is a 10×10 international draughts engine based on [Scan 3.1](https://github.com/rhalbersma/scan). It reads formations through eight overlapping 12-square patterns. Storm’s pattern weights were tuned on 1,749,106 self-play positions by comparing each static evaluation with a deeper search. With 16 threads, Storm assigns four to search promising sacrificial combinations three plies deeper.

## Storm 1.0 results

Each engine played both colors of 79 openings at each time control.

| Opponent | Time per move | Wins | Draws | Losses | Points | Games |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| [Kingsrow 1.63][kr] | 100 ms | 5 | 152 | 1 | 162–154 | [PDN](results/1.0/kingsrow-100-5.pdn) |
| [Kingsrow 1.63][kr] | 250 ms | 1 | 157 | 0 | 159–157 | [PDN](results/1.0/kingsrow-250-5.pdn) |
| [Kingsrow 1.63][kr] | 500 ms | 0 | 156 | 2 | 156–160 | [PDN](results/1.0/kingsrow-500-5.pdn) |
| **Kingsrow total** | | **6** | **465** | **3** | **477–471** | **474** |
| [Scan 3.1](https://github.com/rhalbersma/scan) | 100 ms | 6 | 152 | 0 | 164–152 | [PDN](results/1.0/scan-100.pdn) |

[Build and play](BUILD.md) · [Match conditions](results/README.md) · [Kingsrow endgame driver](https://github.com/eygilbert/egdb_intl) · [Credits](NOTICE.md)

[kr]: https://edgilbert.org/InternationalDraughts/download_links.htm
