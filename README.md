# Storm

Storm is a 10×10 international draughts engine based on [Scan 3.1](https://github.com/rhalbersma/scan). It searches possible continuations in parallel and looks further ahead when a reply is forced. It scores positions based on material, king mobility and piece formations, with formation weights trained on 1.75 million self-play positions. With eight or fewer pieces left, Storm can look up exact wins, draws and losses in endgame tables.

## Storm 1.0 results

Storm played both colors of 79 openings in each match. Both engines used 16 threads.

| Opponent | Time per move | Wins | Draws | Losses | Points | Games |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| [Scan 3.1](https://github.com/rhalbersma/scan) | 100 ms | 6 | 152 | 0 | 164–152 | [PDN](results/1.0/scan-100.pdn) |
| [Kingsrow 1.63][kr] | 100 ms | 9 | 148 | 1 | 166–150 | [PDN](results/1.0/kingsrow-100.pdn) |
| [Kingsrow 1.63][kr] | 250 ms | 2 | 155 | 1 | 159–157 | [PDN](results/1.0/kingsrow-250.pdn) |
| [Kingsrow 1.63][kr] | 500 ms | 0 | 158 | 0 | 158–158 | [PDN](results/1.0/kingsrow-500.pdn) |
| **Total** | | **17** | **613** | **2** | **647–617** | **632** |

[Build and play](BUILD.md) · [Match conditions](results/README.md) · [Kingsrow endgame driver](https://github.com/eygilbert/egdb_intl) · [Credits](NOTICE.md)

[kr]: https://edgilbert.org/InternationalDraughts/download_links.htm
