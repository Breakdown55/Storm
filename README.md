# Storm

Storm is a 10×10 international draughts engine based on [Scan 3.1](https://github.com/rhalbersma/scan). It searches possible continuations in parallel and looks further ahead when a reply is forced. It scores positions based on material, king mobility and piece formations, with formation weights trained on 1.75 million self-play positions. Storm has access to endgame tables with eight or fewer pieces left.

## Storm 1.0 results

Storm (`bce2079`) played both colors of 79 openings at each time control. Both engines used 16 threads and eight-piece endgame tables.

| Opponent | Time per move | Wins | Draws | Losses | Points | Games |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| [Kingsrow 1.63][kr] | 100 ms | 5 | 152 | 1 | 162–154 | [PDN](results/1.0/kingsrow-100-5.pdn) |
| [Kingsrow 1.63][kr] | 250 ms | 1 | 157 | 0 | 159–157 | [PDN](results/1.0/kingsrow-250-5.pdn) |
| [Kingsrow 1.63][kr] | 500 ms | 0 | 156 | 2 | 156–160 | [PDN](results/1.0/kingsrow-500-5.pdn) |
| **Total** | | **6** | **465** | **3** | **477–471** | **474** |

Storm scored 50.32%. Only nine games were decisive, too few to establish a clear advantage.

In an earlier [100 ms match](results/1.0/scan-100.pdn) against [Scan 3.1](https://github.com/rhalbersma/scan), Storm won 6 games, drew 152 and lost none.

[Build and play](BUILD.md) · [Match conditions](results/README.md) · [Kingsrow endgame driver](https://github.com/eygilbert/egdb_intl) · [Credits](NOTICE.md)

[kr]: https://edgilbert.org/InternationalDraughts/download_links.htm
