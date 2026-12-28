# Credits and licenses

Storm 1.0 is distributed under the [GNU General Public License, version 3](LICENSE), without warranty. The sources were modified for this release in December 2026.

## Scan

Scan 3.1 Copyright (C) 2015-2019 Fabien Letouzey.
This program is distributed under the GNU General Public License version 3.

Storm is a modified version of Scan 3.1. The [Scan mirror](https://github.com/rhalbersma/scan) provides background on the original project. Storm uses Scan's move generation, board representation, opening book, evaluation features and bitbase support. The modifications include search and ordering, parallel worker coordination, memory-mapped bitbases, move-list bounds checks, the Hub interface, a desktop board and adjusted evaluation weights. The opening studies, self-play corrections and optional network are part of this project.

## Kingsrow endgame driver

The files in [src/egdb-intl](src/egdb-intl) are adapted from [egdb_intl](https://github.com/eygilbert/egdb_intl). Storm's WLD v2 driver uses separate locks for groups of cache slots and a second-chance replacement policy.

Original work Copyright (C) 2007-2026 Ed Gilbert

Linux port Copyright (C) 2016 Rein Halbersma and Ed Gilbert

Distributed under the [Boost Software License, version 1.0](src/egdb-intl/LICENSE_1_0.txt). The [Re-Pair header](src/egdb-intl/Re-pair/repair.h) carries its own license notice. The Kingsrow engine and its database files are distributed separately by their author.
