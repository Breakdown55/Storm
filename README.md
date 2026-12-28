# Storm

Storm is a 10×10 international draughts engine based on [Scan 3.1](https://github.com/rhalbersma/scan). It searches possible continuations in parallel and looks further ahead when a reply is forced. It scores positions based on material, king mobility and piece formations, with formation weights trained on 1.75 million self-play positions. Storm has access to endgame tables with eight or fewer pieces left.

## Storm 1.0 results

Storm played both colors of 79 openings at each time control. Both engines used 16 threads and eight-piece endgame tables.

| Opponent | Time per move | Wins | Draws | Losses | Points | Games |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| [Kingsrow 1.63][kr] | 100 ms | 4 | 152 | 2 | 160–156 | [PDN](results/1.0/kingsrow-100-4.pdn) |
| [Kingsrow 1.63][kr] | 250 ms | 0 | 155 | 3 | 155–161 | [PDN](results/1.0/kingsrow-250-4.pdn) |
| [Kingsrow 1.63][kr] | 500 ms | 1 | 154 | 3 | 156–160 | [PDN](results/1.0/kingsrow-500-4.pdn) |
| **Total** | | **5** | **461** | **8** | **471–477** | **474** |

In an earlier [100 ms match](results/1.0/scan-100.pdn) against [Scan 3.1](https://github.com/rhalbersma/scan), Storm won 6 games, drew 152 and lost none.

[Build and play](BUILD.md) · [Match conditions](results/README.md) · [Kingsrow endgame driver](https://github.com/eygilbert/egdb_intl) · [Credits](NOTICE.md)

[kr]: https://edgilbert.org/InternationalDraughts/download_links.htm
